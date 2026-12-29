// The leech's end of the TCP control channel. See SPEC.md section 7.1.
#pragma once

#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "common/control.h"
#include "leech/net.h"

class ControlChannel {
public:
    // Connects, sends HELLO and waits for HELLO_ACK. Throws if the host refuses.
    ControlChannel(const sockaddr_in& host, const proto::Hello& hello);
    ~ControlChannel();

    const proto::HelloAck& stream() const { return stream_; }

    // Starts the receive thread. on_closed runs on it, once, if the host ends the session.
    void start(std::function<void(std::string reason)> on_closed);

    // Both are safe from any thread. A failure surfaces through on_closed.
    template <class T>
    void send(const T& payload) {
        send_bytes(proto::encode(payload));
    }
    void send_empty(proto::MsgType type) { send_bytes(proto::encode_empty(type)); }

private:
    void send_bytes(std::span<const uint8_t> bytes);
    void run(const std::function<void(std::string)>& on_closed);
    std::optional<proto::Message> receive();

    Fd socket_;
    std::mutex send_mutex_;
    proto::ControlReader reader_;
    proto::HelloAck stream_{};
    std::thread thread_;
};
