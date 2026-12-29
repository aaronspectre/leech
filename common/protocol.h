// Wire protocol shared by host and leech. See SPEC.md section 7.
#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>

namespace proto {

// Structs go on the wire as they are in memory.
static_assert(std::endian::native == std::endian::little);

inline constexpr uint16_t kVersion = 1;
inline constexpr uint16_t kDefaultPort = 47800;
inline constexpr size_t kMaxMediaPayload = 1400;

enum class Stream : uint8_t { Video = 1, Audio = 2 };

inline constexpr uint8_t kFlagKeyframe = 1u << 0;

#pragma pack(push, 1)
struct MediaHeader {
    uint8_t stream;            // Stream
    uint8_t flags;             // kFlag*
    uint16_t packet_index;     // 0 .. packet_count - 1
    uint16_t packet_count;     // packets in this frame (audio: 1)
    uint16_t payload_len;
    uint32_t frame_id;         // +1 per video frame / per audio packet
    uint32_t host_latency_us;  // capture -> handed to the socket (video only)
    uint64_t capture_ts_us;    // host monotonic clock at capture
};
#pragma pack(pop)

static_assert(sizeof(MediaHeader) == 24);

}  // namespace proto
