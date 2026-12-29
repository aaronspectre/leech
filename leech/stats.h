// Latency measurement. T4-T7 are the points in SPEC.md section 10.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "leech/audio_buffer.h"

struct FrameTiming {
    uint64_t first_packet_us;  // T4
    uint64_t last_packet_us;   // T5
    uint64_t decoded_us;       // T6
};

// Running totals written by the network thread.
struct StreamCounters {
    std::atomic<uint64_t> bytes{0};
    std::atomic<uint64_t> lost{0};
    std::atomic<uint64_t> skipped{0};
    std::atomic<uint64_t> idr_requests{0};
};

class Stats {
public:
    explicit Stats(uint64_t start_us) : interval_start_us_(start_us) {}

    void add(const FrameTiming& timing, uint64_t swapped_us);

    // Once a second has passed, returns that interval's line and starts a new
    // interval; otherwise returns an empty string.
    std::string report(const StreamCounters& counters, uint64_t superseded,
                       const AudioBuffer::Status& audio, uint64_t now_us);

private:
    struct Totals {
        uint64_t bytes = 0, lost = 0, skipped = 0, idr_requests = 0, superseded = 0;
        uint64_t audio_lost = 0, audio_underruns = 0;
    };

    uint64_t interval_start_us_;
    Totals previous_;
    std::vector<uint32_t> reassembly_, decode_, render_, total_;
};
