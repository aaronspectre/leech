#include "leech/stats.h"

#include <cmath>

#include "check.h"

namespace {

bool near(double a, double b) { return std::abs(a - b) < 1e-6; }

constexpr int64_t kOffset = 3'600'000'000;  // host an hour ahead

// Captured at t on the leech's clock.
FrameTiming timing(uint64_t t) {
    return {.captured_us = t + kOffset,
            .host_latency_us = 4000,
            .first_packet_us = t + 4200,
            .last_packet_us = t + 5000,
            .decoded_us = t + 7000};
}

void stages_add_up() {
    Stats stats(0);
    StreamCounters counters;
    stats.add(timing(1000), 1000 + 7500, kOffset);
    CHECK(!stats.report(counters, 0, {}, 999'999));

    const auto report = stats.report(counters, 0, {}, 1'000'000);
    CHECK(report);
    const double expected[]{4, 0.2, 0.8, 2, 0.5, 7.5};
    for (size_t i = 0; i < Report::kStages; ++i) {
        CHECK(report->stages[i] && near(report->stages[i]->p50, expected[i]));
    }
    CHECK(near(report->fps, 1));
}

void without_clock_sync_only_local_stages() {
    Stats stats(0);
    stats.add(timing(1000), 9000, std::nullopt);
    const auto report = stats.report(StreamCounters{}, 0, {}, 1'000'000);
    CHECK(report && !report->stages[Report::Host] && !report->stages[Report::Network]);
    CHECK(!report->stages[Report::Total] && near(report->stages[Report::Decode]->p50, 2));
    CHECK(report->line().find("total -") != std::string::npos);
}

void percentiles_and_intervals() {
    Stats stats(0);
    StreamCounters counters;
    counters.lost = 3;
    counters.bytes = 1'000'000;
    for (uint64_t i = 1; i <= 101; ++i) {
        FrameTiming t = timing(0);
        stats.add(t, t.decoded_us + i * 1000, kOffset);
    }
    auto report = stats.report(counters, 5, {.level_ms = 15, .lost = 2, .underruns = 1}, 2'000'000);
    const auto render = report->stages[Report::Render];
    CHECK(near(render->p50, 51) && near(render->p99, 100) && near(render->max, 101));
    CHECK(near(report->fps, 50.5) && near(report->mbps, 4));
    CHECK(report->lost == 3 && report->superseded == 5 && report->audio_lost == 2);

    // The next interval reports only what is new.
    counters.lost = 4;
    report = stats.report(counters, 5, {.level_ms = 15, .lost = 2, .underruns = 1}, 3'000'000);
    CHECK(report->lost == 1 && report->superseded == 0 && report->audio_lost == 0 && near(report->fps, 0));
    CHECK(!report->stages[Report::Render]);
}

}  // namespace

int main() {
    stages_add_up();
    without_clock_sync_only_local_stages();
    percentiles_and_intervals();
}
