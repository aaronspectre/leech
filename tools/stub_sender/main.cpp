// Stands in for the Windows host: streams a pre-encoded clip in a loop over
// the real protocol, so the leech can be developed without the host.

#include <arpa/inet.h>
#include <getopt.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/uio.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include "common/clock.h"
#include "common/control.h"
#include "common/log.h"
#include "common/packetizer.h"
#include "leech/net.h"
#include "tools/stub_sender/clip.h"

namespace {

constexpr const char* kUsage =
    "usage: stub_sender <clip.ivf|clip.hevc> [--leech-ip 127.0.0.1] [--port 47800]\n"
    "                   [--fps <n>] [--drop-every <n>]\n"
    "\n"
    "  --fps         frame rate if the leech asks for 0 (default: the clip's, or 60)\n"
    "  --drop-every  leave out every n-th packet, to test loss recovery\n";

struct Options {
    std::string clip;
    std::string leech_ip = "127.0.0.1";
    uint16_t port = proto::kDefaultPort;
    int fps = 0;
    uint64_t drop_every = 0;
};

class StubHost {
public:
    StubHost(const Options& options, Clip clip)
        : options_(options),
          clip_(std::move(clip)),
          leech_(resolve(options.leech_ip, 0)),
          listener_(tcp_listen(options.port)),
          udp_(udp_socket()),
          timer_(timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC)) {
        if (!timer_) throw std::system_error(errno, std::generic_category(), "timerfd_create");
        set_buffer_size(udp_, SO_SNDBUF, 4 << 20);
    }

    [[noreturn]] void run() {
        for (;;) {
            // poll() ignores negative descriptors, so no connection needs no special case.
            std::array<pollfd, 3> fds{{{listener_.get(), POLLIN, 0},
                                       {timer_.get(), POLLIN, 0},
                                       {connection_.get(), POLLIN, 0}}};
            if (poll(fds.data(), fds.size(), -1) < 0) {
                if (errno == EINTR) continue;
                throw std::system_error(errno, std::generic_category(), "poll");
            }
            if (fds[2].revents) read_control();
            if (fds[1].revents) {
                uint64_t ticks;
                if (read(timer_.get(), &ticks, sizeof(ticks)) == sizeof(ticks)) send_frame();
            }
            if (fds[0].revents) accept_leech();
        }
    }

private:
    void accept_leech() {
        sockaddr_in from{};
        socklen_t size = sizeof(from);
        Fd incoming(accept4(listener_.get(), reinterpret_cast<sockaddr*>(&from), &size, SOCK_CLOEXEC));
        if (!incoming || from.sin_addr.s_addr != leech_.sin_addr.s_addr) return;
        if (connection_) disconnect("replaced by a new connection");
        set_no_delay(incoming);
        connection_ = std::move(incoming);
        reader_ = {};
    }

    void disconnect(const char* reason) {
        log_line("leech gone: {}", reason);
        set_timer(0);
        connection_ = Fd();
    }

    void read_control() {
        uint8_t bytes[512];
        const ssize_t n = recv(connection_.get(), bytes, sizeof(bytes), 0);
        if (n < 0 && errno == EINTR) return;
        if (n <= 0) return disconnect("connection closed");
        reader_.feed({bytes, static_cast<size_t>(n)});
        while (const auto message = reader_.next()) {
            if (message->type == proto::MsgType::Bye) return disconnect("BYE");
            if (const auto hello = message->as<proto::Hello>()) {
                if (!start_stream(*hello)) {
                    send_all(connection_, proto::encode_empty(proto::MsgType::Bye));
                    return disconnect("refused");
                }
            } else if (const auto ping = message->as<proto::Ping>()) {
                send_all(connection_, proto::encode(proto::Pong{ping->leech_time_us, now_us()}));
            } else if (message->type == proto::MsgType::RequestIdr) {
                // The only way to get a keyframe out of a finished clip.
                log_line("keyframe requested, restarting the clip");
                next_ = 0;
            }
        }
        if (reader_.broken()) disconnect("invalid control data");
    }

    bool start_stream(const proto::Hello& hello) {
        if (hello.version != proto::kVersion) {
            log_line("leech speaks protocol {}, not {}", uint16_t{hello.version}, proto::kVersion);
            return false;
        }
        if (hello.codec != clip_.codec || hello.bit_depth != clip_.bit_depth) {
            log_line("leech asked for another codec or bit depth; it gets the clip's");
        }
        const int fps = hello.fps      ? hello.fps
                        : options_.fps ? options_.fps
                        : clip_.fps    ? clip_.fps
                                       : 60;
        send_all(connection_, proto::encode(proto::HelloAck{
            .codec = clip_.codec,
            .bit_depth = static_cast<uint8_t>(clip_.bit_depth),
            .width = static_cast<uint16_t>(clip_.width),
            .height = static_cast<uint16_t>(clip_.height),
            .fps = static_cast<uint16_t>(fps),
            .matrix = clip_.matrix,
            .full_range = clip_.full_range,
            .audio_rate = 0,
            .audio_channels = 0,
            .audio_format = proto::SampleFormat::None,
        }));
        leech_.sin_port = htons(hello.udp_port);
        next_ = 0;
        frame_id_ = 0;
        set_timer(1'000'000'000 / fps);
        log_line("streaming at {} fps", fps);
        return true;
    }

    void set_timer(long interval_ns) {
        const timespec interval{interval_ns / 1'000'000'000, interval_ns % 1'000'000'000};
        const itimerspec spec{interval, interval};
        timerfd_settime(timer_.get(), 0, &spec, nullptr);
    }

    void send_frame() {
        const Clip::Frame& frame = clip_.frames[next_];
        next_ = (next_ + 1) % clip_.frames.size();
        const auto send = [&](const proto::MediaHeader& header, std::span<const uint8_t> payload) {
            if (options_.drop_every && ++packets_ % options_.drop_every == 0) return;
            iovec parts[2] = {
                {const_cast<proto::MediaHeader*>(&header), sizeof(header)},
                {const_cast<uint8_t*>(payload.data()), payload.size()},
            };
            msghdr message{};
            message.msg_name = &leech_;
            message.msg_namelen = sizeof(leech_);
            message.msg_iov = parts;
            message.msg_iovlen = 2;
            sendmsg(udp_.get(), &message, 0);  // a failed send is a lost packet
        };
        if (!proto::packetize_video(clip_.data(frame), frame_id_++, frame.keyframe, now_us(), send)) {
            log_line("frame of {} bytes is too big to send", frame.size);
        }
    }

    const Options options_;
    const Clip clip_;
    sockaddr_in leech_;
    Fd listener_;
    Fd udp_;
    Fd timer_;
    Fd connection_;
    proto::ControlReader reader_;
    size_t next_ = 0;
    uint32_t frame_id_ = 0;
    uint64_t packets_ = 0;
};

Options parse_options(int argc, char** argv) {
    static const option kLong[] = {
        {"leech-ip", required_argument, nullptr, 'l'},
        {"port", required_argument, nullptr, 'p'},
        {"fps", required_argument, nullptr, 'f'},
        {"drop-every", required_argument, nullptr, 'd'},
        {},
    };
    Options o;
    bool ok = true;
    for (int c; (c = getopt_long(argc, argv, "", kLong, nullptr)) != -1;) {
        switch (c) {
            case 'l': o.leech_ip = optarg; break;
            case 'p': o.port = static_cast<uint16_t>(std::atoi(optarg)); break;
            case 'f': o.fps = std::atoi(optarg); break;
            case 'd': o.drop_every = std::strtoull(optarg, nullptr, 10); break;
            default: ok = false;
        }
    }
    if (!ok || optind != argc - 1 || o.port == 0 || o.fps < 0 || o.fps > 1000) {
        std::fputs(kUsage, stderr);
        std::exit(2);
    }
    o.clip = argv[optind];
    return o;
}

}  // namespace

int main(int argc, char** argv) {
    const Options options = parse_options(argc, argv);
    try {
        Clip clip = load_clip(options.clip);
        log_line("{}: {} {}x{} {}-bit, {} frames; waiting for {} on port {}", options.clip,
                 clip.codec == proto::Codec::Av1 ? "AV1" : "HEVC", clip.width, clip.height,
                 clip.bit_depth, clip.frames.size(), options.leech_ip, options.port);
        StubHost(options, std::move(clip)).run();
    } catch (const std::exception& error) {
        log_line("{}", error.what());
        return 1;
    }
}
