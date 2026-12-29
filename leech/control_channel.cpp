#include "leech/control_channel.h"

#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <stdexcept>

#include "common/clock.h"

namespace {
constexpr uint64_t kPingIntervalUs = 1'000'000;
// A host that lost power never closes the connection, but stops answering.
constexpr uint64_t kSilenceLimitUs = 5'000'000;
}  // namespace

ControlChannel::ControlChannel(const sockaddr_in& host, const proto::Hello& hello)
    : socket_(tcp_connect(host)) {
    // Bounds the handshake only; afterwards the channel may be silent for long.
    timeval timeout{.tv_sec = 5, .tv_usec = 0};
    setsockopt(socket_.get(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    send_all(socket_, proto::encode(hello));
    const auto message = receive();
    const auto ack = message ? message->as<proto::HelloAck>() : std::nullopt;
    if (!ack) throw std::runtime_error("host refused the session (protocol version or settings)");
    stream_ = *ack;

    timeout = {};
    setsockopt(socket_.get(), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
}

ControlChannel::~ControlChannel() {
    send_empty(proto::MsgType::Bye);
    shutdown(socket_.get(), SHUT_RDWR);
    if (thread_.joinable()) thread_.join();
}

void ControlChannel::start(std::function<void(std::string)> on_closed) {
    thread_ = std::thread([this, on_closed = std::move(on_closed)] { on_closed(run()); });
}

void ControlChannel::send_bytes(std::span<const uint8_t> bytes) {
    const std::lock_guard lock(send_mutex_);
    send_all(socket_, bytes);
}

std::optional<int64_t> ControlChannel::clock_offset_us() const {
    const int64_t offset = clock_offset_us_;
    return offset == kUnknown ? std::nullopt : std::optional(offset);
}

std::string ControlChannel::run() {
    uint64_t next_ping = now_us();
    uint64_t last_heard = next_ping;
    for (;;) {
        while (const auto message = reader_.next()) {
            if (message->type == proto::MsgType::Bye) return "host ended the session";
            if (const auto pong = message->as<proto::Pong>()) {
                clock_.add(pong->leech_time_us, pong->host_time_us, last_heard);
                clock_offset_us_ = *clock_.offset_us();
            }
        }
        if (reader_.broken()) return "host sent invalid data";

        const uint64_t now = now_us();
        if (now - last_heard > kSilenceLimitUs) return "host stopped answering";
        if (now >= next_ping) {
            send(proto::Ping{.leech_time_us = now_us()});
            next_ping = now + kPingIntervalUs;
        }
        pollfd fd{socket_.get(), POLLIN, 0};
        const int timeout_ms = static_cast<int>((next_ping - now) / 1000 + 1);
        if (poll(&fd, 1, timeout_ms) == 1) {
            if (!read()) return "connection to host lost";
            last_heard = now_us();
        }
    }
}

// Blocks until there is something to read. Returns false once the connection is gone.
bool ControlChannel::read() {
    uint8_t bytes[512];
    ssize_t n;
    do {
        n = recv(socket_.get(), bytes, sizeof(bytes), 0);
    } while (n < 0 && errno == EINTR);
    if (n <= 0) return false;
    reader_.feed({bytes, static_cast<size_t>(n)});
    return true;
}

std::optional<proto::Message> ControlChannel::receive() {
    for (;;) {
        if (const auto message = reader_.next()) return message;
        if (reader_.broken() || !read()) return std::nullopt;
    }
}
