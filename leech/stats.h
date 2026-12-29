// Latency measurement. T0-T7 are the points in SPEC.md section 10.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "leech/audio_buffer.h"

struct FrameTiming {
    uint64_t captured_us;      // T0, on the host's clock
    uint32_t host_latency_us;  // T0 until the first packet was sent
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

// What happened during one interval of about a second.
struct Report {
    // Each stage starts where the one before ends, so all but Total add up to Total.
    enum Stage { Host, Network, Reassembly, Decode, Render, Total, kStages };
    struct Percentiles {
        double p50, p99, max;  // milliseconds
    };

    double fps = 0;
    double mbps = 0;
    uint64_t lost = 0, skipped = 0, superseded = 0, idr_requests = 0;
    std::array<std::optional<Percentiles>, kStages> stages;  // empty: nothing measured
    double audio_level_ms = 0;
    uint64_t audio_lost = 0, audio_underruns = 0;

    std::string line() const;   // for stdout
    std::string table() const;  // for the overlay
};

class Stats {
public:
    explicit Stats(uint64_t start_us) : interval_start_us_(start_us) {}

    // clock_offset_us is host time minus leech time. Without it, the stages
    // that span both machines are left out.
    void add(const FrameTiming& timing, uint64_t swapped_us, std::optional<int64_t> clock_offset_us);

    // Once a second has passed, returns that interval's report and starts a new interval.
    std::optional<Report> report(const StreamCounters& counters, uint64_t superseded,
                                 const AudioBuffer::Status& audio, uint64_t now_us);

private:
    struct Totals {
        uint64_t bytes = 0, lost = 0, skipped = 0, idr_requests = 0, superseded = 0;
        uint64_t audio_lost = 0, audio_underruns = 0;
    };

    uint64_t interval_start_us_;
    Totals previous_;
    uint64_t frames_ = 0;
    std::array<std::vector<int64_t>, Report::kStages> samples_;
};
