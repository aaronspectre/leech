// Framing for the TCP control channel. See SPEC.md section 7.1.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

#include "common/protocol.h"

namespace proto {

template <class T>
std::array<uint8_t, sizeof(ControlHeader) + sizeof(T)> encode(const T& payload) {
    std::array<uint8_t, sizeof(ControlHeader) + sizeof(T)> out;
    const ControlHeader header{T::kType, sizeof(T)};
    std::memcpy(out.data(), &header, sizeof(header));
    std::memcpy(out.data() + sizeof(header), &payload, sizeof(T));
    return out;
}

// For the message types that have no payload.
inline std::array<uint8_t, sizeof(ControlHeader)> encode_empty(MsgType type) {
    std::array<uint8_t, sizeof(ControlHeader)> out;
    const ControlHeader header{type, 0};
    std::memcpy(out.data(), &header, sizeof(header));
    return out;
}

struct Message {
    MsgType type;
    std::span<const uint8_t> payload;

    // Empty if this is another type of message or its size is wrong.
    template <class T>
    std::optional<T> as() const {
        if (type != T::kType || payload.size() != sizeof(T)) return std::nullopt;
        T value;
        std::memcpy(&value, payload.data(), sizeof(T));
        return value;
    }
};

// Splits a TCP byte stream into messages.
class ControlReader {
public:
    void feed(std::span<const uint8_t> bytes);

    // The next whole message, valid until the following feed().
    std::optional<Message> next();

    // True once the stream is not valid framing; the connection must be closed.
    bool broken() const { return broken_; }

private:
    std::vector<uint8_t> buffer_;
    size_t consumed_ = 0;
    bool broken_ = false;
};

}  // namespace proto
