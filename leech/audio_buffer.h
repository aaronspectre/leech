// Jitter buffer between the network thread and the audio thread.
#pragma once

#include <atomic>
#include <cstdint>
#include <span>
#include <vector>

#include "common/protocol.h"

struct StereoFrame {
    int16_t left;
    int16_t right;
    bool operator==(const StereoFrame&) const = default;
};

// Lock-free for one writer and one reader. Aims to hold about 15 ms of audio.
// The two machines' clocks drift apart, so rate() tells the reader how much
// faster or slower to play to stay there.
class AudioBuffer {
public:
    struct Status {
        double level_ms = 0;
        uint64_t lost = 0;       // packets that never came, played as silence
        uint64_t underruns = 0;  // times it ran dry, also when the host goes quiet
    };

    AudioBuffer();

    // Writer. Returns false if the datagram is not an audio packet.
    bool push(std::span<const uint8_t> datagram);

    // Reader. Fills out with audio, or silence while there is not enough.
    void pull(std::span<StereoFrame> out);

    // Reader. Playback speed for the next period, close to 1.
    double rate() const { return rate_; }

    // Any thread.
    Status status() const;

private:
    void write(std::span<const StereoFrame> frames);

    std::vector<StereoFrame> ring_;
    // Frames ever written and read; the difference is the level.
    std::atomic<uint64_t> written_{0};
    std::atomic<uint64_t> read_{0};

    // Writer only.
    bool started_ = false;
    uint32_t next_id_ = 0;

    // Reader only.
    bool playing_ = false;
    double level_ = 0;  // smoothed, in frames
    double rate_ = 1;

    std::atomic<uint32_t> level_us_{0};
    std::atomic<uint64_t> lost_{0};
    std::atomic<uint64_t> underruns_{0};
};
