// Estimates how far the host's monotonic clock is ahead of the leech's.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

class ClockSync {
public:
    // One PING / PONG exchange: sent and received on the leech's clock.
    void add(uint64_t sent_us, uint64_t host_us, uint64_t received_us) {
        const uint64_t rtt = received_us - sent_us;
        samples_[count_++ % samples_.size()] = {rtt, static_cast<int64_t>(host_us - (sent_us + rtt / 2))};
    }

    // Host time minus leech time. Empty before the first exchange.
    std::optional<int64_t> offset_us() const {
        if (count_ == 0) return std::nullopt;
        const auto end = samples_.begin() + static_cast<ptrdiff_t>(std::min(count_, samples_.size()));
        return std::min_element(samples_.begin(), end, [](const Sample& a, const Sample& b) {
                   return a.rtt < b.rtt;
               })->offset;
    }

private:
    struct Sample {
        uint64_t rtt;
        int64_t offset;
    };
    // The quickest exchange is the most accurate, but only recent ones count:
    // at 100 ppm of drift a sample is off by 0.1 ms after each second.
    std::array<Sample, 8> samples_{};
    size_t count_ = 0;
};
