#include "leech/receiver.h"

#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <system_error>

#include "common/clock.h"
#include "common/reassembler.h"

Receiver::Receiver(Fd udp, in_addr host, Decoder& decoder, ControlChannel& control,
                   FrameMailbox& mailbox, AudioBuffer& audio, StreamCounters& counters,
                   Callbacks callbacks)
    : udp_(std::move(udp)),
      stop_(eventfd(0, EFD_CLOEXEC)),
      host_(host),
      decoder_(decoder),
      control_(control),
      mailbox_(mailbox),
      audio_(audio),
      counters_(counters),
      callbacks_(std::move(callbacks)) {
    if (!stop_) throw std::system_error(errno, std::generic_category(), "eventfd");
    thread_ = std::thread([this] {
        try {
            run();
        } catch (const std::exception& error) {
            callbacks_.on_fatal_error(error.what());
        }
    });
}

Receiver::~Receiver() {
    eventfd_write(stop_.get(), 1);
    thread_.join();
}

void Receiver::run() {
    proto::Reassembler reassembler;
    proto::KeyframeRequester requester(now_us());
    std::array<uint8_t, 2048> packet;

    const auto handle_packet = [&](size_t size) {
        counters_.bytes += size;
        if (audio_.push({packet.data(), size})) return;
        const auto* frame = reassembler.push({packet.data(), size}, now_us());
        counters_.lost = reassembler.lost_frames();
        counters_.skipped = reassembler.skipped_frames();
        if (!frame) return;

        AVFramePtr drm = decoder_.decode(frame->data);
        if (!drm) {
            decoder_.reset();
            reassembler.require_keyframe();
            return;
        }
        const FrameTiming timing{.captured_us = frame->capture_ts_us,
                                 .host_latency_us = frame->host_latency_us,
                                 .first_packet_us = frame->first_packet_us,
                                 .last_packet_us = frame->last_packet_us,
                                 .decoded_us = now_us()};
        if (mailbox_.publish({std::move(drm), timing})) callbacks_.on_frame();
    };

    for (;;) {
        std::array<pollfd, 2> fds{{{udp_.get(), POLLIN, 0}, {stop_.get(), POLLIN, 0}}};
        // Only a pending keyframe request needs a timeout, to repeat it.
        const int timeout_ms =
            reassembler.needs_keyframe() ? static_cast<int>(proto::KeyframeRequester::kRetryUs / 1000) : -1;
        if (poll(fds.data(), fds.size(), timeout_ms) < 0 && errno != EINTR) {
            throw std::system_error(errno, std::generic_category(), "poll");
        }
        if (fds[1].revents) return;

        for (;;) {
            sockaddr_in from{};
            socklen_t from_size = sizeof(from);
            const ssize_t n = recvfrom(udp_.get(), packet.data(), packet.size(), MSG_DONTWAIT,
                                       reinterpret_cast<sockaddr*>(&from), &from_size);
            if (n < 0) break;
            if (from.sin_addr.s_addr == host_.s_addr) handle_packet(static_cast<size_t>(n));

            if (requester.should_request(reassembler.needs_keyframe(), now_us())) {
                control_.send_empty(proto::MsgType::RequestIdr);
                ++counters_.idr_requests;
            }
        }
        if (requester.should_request(reassembler.needs_keyframe(), now_us())) {
            control_.send_empty(proto::MsgType::RequestIdr);
            ++counters_.idr_requests;
        }
    }
}
