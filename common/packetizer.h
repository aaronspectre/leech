#pragma once

#include <algorithm>
#include <cstdint>
#include <span>

#include "common/clock.h"
#include "common/protocol.h"

namespace proto {

// Splits one encoded frame into packets and calls send(header, payload) for
// each, in order. Returns false, sending nothing, if the frame is empty or too big.
template <class Send>
bool packetize_video(std::span<const uint8_t> frame, uint32_t frame_id, bool keyframe,
                     uint64_t capture_ts_us, Send&& send) {
    const size_t count = (frame.size() + kMaxMediaPayload - 1) / kMaxMediaPayload;
    if (count == 0 || count > kMaxPacketsPerFrame) return false;

    for (size_t i = 0; i < count; ++i) {
        const size_t offset = i * kMaxMediaPayload;
        const auto payload = frame.subspan(offset, std::min(kMaxMediaPayload, frame.size() - offset));
        const MediaHeader header{
            .stream = static_cast<uint8_t>(Stream::Video),
            .flags = keyframe ? kFlagKeyframe : uint8_t{0},
            .packet_index = static_cast<uint16_t>(i),
            .packet_count = static_cast<uint16_t>(count),
            .payload_len = static_cast<uint16_t>(payload.size()),
            .frame_id = frame_id,
            .host_latency_us = static_cast<uint32_t>(now_us() - capture_ts_us),
            .capture_ts_us = capture_ts_us,
        };
        send(header, payload);
    }
    return true;
}

}  // namespace proto
