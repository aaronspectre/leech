#include "common/control.h"

namespace proto {

namespace {
// Far above any real message; stops a bad peer from growing the buffer.
constexpr size_t kMaxPayload = 1024;
}  // namespace

void ControlReader::feed(std::span<const uint8_t> bytes) {
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<ptrdiff_t>(consumed_));
    consumed_ = 0;
    buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
}

std::optional<Message> ControlReader::next() {
    const std::span<const uint8_t> pending = std::span(buffer_).subspan(consumed_);
    if (broken_ || pending.size() < sizeof(ControlHeader)) return std::nullopt;

    ControlHeader header;
    std::memcpy(&header, pending.data(), sizeof(header));
    const size_t length = header.length;
    if (length > kMaxPayload) {
        broken_ = true;
        return std::nullopt;
    }
    if (pending.size() < sizeof(header) + length) return std::nullopt;

    consumed_ += sizeof(header) + length;
    return Message{header.type, pending.subspan(sizeof(header), length)};
}

}  // namespace proto
