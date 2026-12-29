// The leech's end of the TCP control channel. See SPEC.md section 7.1.
#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "common/clock_sync.h"
#include "common/control.h"
#include "leech/net.h"

class ControlChannel {
public:
    // Connects, sends HELLO and waits for HELLO_ACK. Throws if the host refuses.
    ControlChannel(const sockaddr_in& host, const proto::Hello& hello);
    ~ControlChannel();

    const proto::HelloAck& stream() const { return stream_; }

    // Starts the thread that receives and keeps the clocks in step. on_closed
    // runs on it, once, when the session is over, for whatever reason.
    void start(std::function<void(std::string reason)> on_closed);

    // Both are safe from any thread. A failure surfaces through on_closed.
    template <class T>
    void send(const T& payload) {
        send_bytes(proto::encode(payload));
    }
    void send_empty(proto::MsgType type) { send_bytes(proto::encode_empty(type)); }

    // Host time minus leech time. Safe from any thread; empty until known.
    std::optional<int64_t> clock_offset_us() const;

private:
    void send_bytes(std::span<const uint8_t> bytes);
    std::string run();  // returns why the session ended
    bool read();
    std::optional<proto::Message> receive();

    static constexpr int64_t kUnknown = INT64_MIN;

    Fd socket_;
    std::mutex send_mutex_;
    proto::ControlReader reader_;
    proto::HelloAck stream_{};
    ClockSync clock_;  // receive thread only
    std::atomic<int64_t> clock_offset_us_{kUnknown};
    std::thread thread_;
};
