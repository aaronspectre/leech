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

// A frame above this many packets (about 11 MB) is refused by both ends.
inline constexpr uint16_t kMaxPacketsPerFrame = 8192;

enum class Stream : uint8_t { Video = 1, Audio = 2 };
enum class Codec : uint8_t { Av1 = 1, Hevc = 2 };
// 5 ms of stereo in any wider format would not fit in one packet.
enum class SampleFormat : uint8_t { None = 0, S16 = 1 };

// Values are the ITU-T H.273 matrix coefficients codes.
enum class ColorMatrix : uint8_t { Bt709 = 1, Bt601 = 6, Bt2020 = 9 };

inline constexpr uint8_t kFlagKeyframe = 1u << 0;

// Audio is always interleaved stereo at this rate, one packet per 5 ms.
inline constexpr uint32_t kAudioRate = 48000;
inline constexpr uint8_t kAudioChannels = 2;
inline constexpr size_t kAudioFramesPerPacket = 240;

enum class MsgType : uint8_t {
    Hello = 1,
    HelloAck = 2,
    Key = 3,
    KeyReset = 4,
    RequestIdr = 5,
    Ping = 6,
    Pong = 7,
    Bye = 8,
};

#pragma pack(push, 1)
// Precedes every message on the control channel.
struct ControlHeader {
    MsgType type;
    uint16_t length;  // payload bytes that follow
};

struct Hello {
    static constexpr MsgType kType = MsgType::Hello;
    uint16_t version;
    Codec codec;
    uint8_t bit_depth;  // 8 or 10
    uint16_t fps;       // 0 = display refresh
    uint32_t bitrate_kbps;
    uint16_t udp_port;  // where the leech receives media
};

struct HelloAck {
    static constexpr MsgType kType = MsgType::HelloAck;
    Codec codec;
    uint8_t bit_depth;
    uint16_t width;
    uint16_t height;
    uint16_t fps;
    ColorMatrix matrix;
    uint8_t full_range;  // 0 = limited, 1 = full
    uint32_t audio_rate;
    uint8_t audio_channels;
    SampleFormat audio_format;  // None = no audio
};

struct Key {
    static constexpr MsgType kType = MsgType::Key;
    uint16_t usage;  // USB HID usage, page 0x07
    uint8_t down;
};

struct Ping {
    static constexpr MsgType kType = MsgType::Ping;
    uint64_t leech_time_us;
};

struct Pong {
    static constexpr MsgType kType = MsgType::Pong;
    uint64_t leech_time_us;  // echoed
    uint64_t host_time_us;
};

// Every packet of a frame except the last carries exactly kMaxMediaPayload
// bytes, so a packet's position in the frame follows from packet_index.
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

static_assert(sizeof(ControlHeader) == 3);
static_assert(sizeof(Hello) == 12);
static_assert(sizeof(HelloAck) == 16);
static_assert(sizeof(MediaHeader) == 24);

}  // namespace proto
