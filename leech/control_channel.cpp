#include "leech/control_channel.h"

#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <stdexcept>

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
    thread_ = std::thread([this, on_closed = std::move(on_closed)] { run(on_closed); });
}

void ControlChannel::send_empty(proto::MsgType type) {
    const std::lock_guard lock(send_mutex_);
    send_all(socket_, proto::encode_empty(type));
}

void ControlChannel::run(const std::function<void(std::string)>& on_closed) {
    while (const auto message = receive()) {
        if (message->type == proto::MsgType::Bye) {
            on_closed("host ended the session");
            return;
        }
    }
    on_closed("connection to host lost");
}

std::optional<proto::Message> ControlChannel::receive() {
    for (;;) {
        if (const auto message = reader_.next()) return message;
        if (reader_.broken()) return std::nullopt;
        uint8_t bytes[512];
        const ssize_t n = recv(socket_.get(), bytes, sizeof(bytes), 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return std::nullopt;
        reader_.feed({bytes, static_cast<size_t>(n)});
    }
}
