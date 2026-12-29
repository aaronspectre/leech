// Rebuilds video frames from UDP packets. See SPEC.md section 7.2.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "common/protocol.h"

namespace proto {

class Reassembler {
public:
    // Zeroed bytes after each frame's data, which bitstream readers may overread.
    static constexpr size_t kPadding = 64;

    struct Frame {
        std::span<const uint8_t> data;
        uint32_t frame_id;
        bool keyframe;
        uint64_t capture_ts_us;
        uint32_t host_latency_us;  // from the frame's first packet
        uint64_t first_packet_us;
        uint64_t last_packet_us;
    };

    // Takes one UDP datagram. Returns the frame it completed if that frame can
    // be decoded, valid until the next push(); otherwise nullptr.
    const Frame* push(std::span<const uint8_t> datagram, uint64_t now_us);

    // True while completed frames are being discarded for want of a keyframe.
    // Also true before the first one.
    bool needs_keyframe() const { return needs_keyframe_; }

    // For when the decoder lost its state.
    void require_keyframe() { needs_keyframe_ = true; }

    uint64_t lost_frames() const { return lost_; }        // never completed
    uint64_t skipped_frames() const { return skipped_; }  // completed, not decodable

private:
    struct Slot {
        bool active = false;
        uint32_t frame_id = 0;
        uint16_t packet_count = 0;
        uint16_t received = 0;
        size_t size = 0;
        uint32_t host_latency_us = 0;
        uint64_t first_packet_us = 0;
        std::vector<uint8_t> data;
        std::vector<bool> seen;
    };

    Slot* slot_for(const MediaHeader& header, uint64_t now_us);
    const Frame* complete(Slot& slot, const MediaHeader& header, uint64_t now_us);

    std::array<Slot, 4> slots_;
    Frame frame_{};
    bool started_ = false;
    bool needs_keyframe_ = true;
    uint32_t last_id_ = 0;  // newest completed frame, once started_
    uint64_t lost_ = 0;
    uint64_t skipped_ = 0;
};

// Decides when to send REQUEST_IDR: at once on a loss, then repeatedly while
// no keyframe arrives, since the request's answer can be lost too.
class KeyframeRequester {
public:
    static constexpr uint64_t kRetryUs = 100'000;

    // The host sends a keyframe on its own at stream start.
    explicit KeyframeRequester(uint64_t start_us) : last_us_(start_us) {}

    bool should_request(bool needs_keyframe, uint64_t now_us) {
        const bool newly_needed = needs_keyframe && !waiting_;
        waiting_ = needs_keyframe;
        if (!newly_needed && !(waiting_ && now_us - last_us_ >= kRetryUs)) return false;
        last_us_ = now_us;
        return true;
    }

private:
    bool waiting_ = true;
    uint64_t last_us_;
};

}  // namespace proto
