#include "common/protocol.h"

#include <array>
#include <cstring>

#include "check.h"

// Pins the byte layout: changing it means bumping proto::kVersion.
int main() {
    const proto::MediaHeader header{
        .stream = static_cast<uint8_t>(proto::Stream::Video),
        .flags = proto::kFlagKeyframe,
        .packet_index = 0x0203,
        .packet_count = 0x0405,
        .payload_len = 0x0607,
        .frame_id = 0x08090A0B,
        .host_latency_us = 0x0C0D0E0F,
        .capture_ts_us = 0x1011121314151617,
    };
    const std::array<uint8_t, 24> expected{
        0x01, 0x01, 0x03, 0x02, 0x05, 0x04, 0x07, 0x06, 0x0B, 0x0A, 0x09, 0x08,
        0x0F, 0x0E, 0x0D, 0x0C, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11, 0x10,
    };
    CHECK(std::memcmp(&header, expected.data(), expected.size()) == 0);
}
