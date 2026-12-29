#include "leech/stats.h"

#include <algorithm>
#include <format>

namespace {

constexpr std::array<const char*, Report::kStages> kNames{"host",   "network", "reassembly",
                                                          "decode", "render",  "total"};

// Empties the samples.
std::optional<Report::Percentiles> summarize(std::vector<int64_t>& samples) {
    if (samples.empty()) return std::nullopt;
    std::ranges::sort(samples);
    const auto at = [&](size_t percent) {
        return static_cast<double>(samples[(samples.size() - 1) * percent / 100]) / 1000;
    };
    const Report::Percentiles result{at(50), at(99), at(100)};
    samples.clear();
    return result;
}

}  // namespace

std::string Report::line() const {
    std::string text = std::format("{:.1f} fps  {:.1f} Mbps  lost {}  skipped {}  superseded {}  idr {}  "
                                   "| ms p50/p99/max",
                                   fps, mbps, lost, skipped, superseded, idr_requests);
    for (size_t i = 0; i < kStages; ++i) {
        text += stages[i] ? std::format("  {} {:.2f}/{:.2f}/{:.2f}", kNames[i], stages[i]->p50,
                                        stages[i]->p99, stages[i]->max)
                          : std::format("  {} -", kNames[i]);
    }
    return text + std::format("  | audio {:.1f} ms  lost {}  underruns {}", audio_level_ms, audio_lost,
                              audio_underruns);
}

std::string Report::table() const {
    std::string text = std::format(
        "{:.1f} fps  {:.1f} Mbps\n"
        "lost {}  skipped {}\n"
        "superseded {}  idr {}\n\n"
        "{:<10}{:>7}{:>7}{:>7}\n",
        fps, mbps, lost, skipped, superseded, idr_requests, "ms", "p50", "p99", "max");
    for (size_t i = 0; i < kStages; ++i) {
        text += stages[i] ? std::format("{:<10}{:>7.2f}{:>7.2f}{:>7.2f}\n", kNames[i], stages[i]->p50,
                                        stages[i]->p99, stages[i]->max)
                          : std::format("{:<10}{:>7}{:>7}{:>7}\n", kNames[i], "-", "-", "-");
    }
    return text + std::format("\naudio {:.1f} ms\nlost {}  underruns {}", audio_level_ms, audio_lost,
                              audio_underruns);
}

void Stats::add(const FrameTiming& t, uint64_t swapped_us, std::optional<int64_t> clock_offset_us) {
    const auto add_sample = [this](Report::Stage stage, uint64_t from, uint64_t to) {
        samples_[stage].push_back(static_cast<int64_t>(to - from));
    };
    ++frames_;
    if (clock_offset_us) {
        const uint64_t captured = t.captured_us - static_cast<uint64_t>(*clock_offset_us);
        const uint64_t sent = captured + t.host_latency_us;
        add_sample(Report::Host, captured, sent);
        // Slightly below zero when the network is faster than the clocks are synchronized.
        add_sample(Report::Network, sent, t.first_packet_us);
        add_sample(Report::Total, captured, swapped_us);
    }
    add_sample(Report::Reassembly, t.first_packet_us, t.last_packet_us);
    add_sample(Report::Decode, t.last_packet_us, t.decoded_us);
    add_sample(Report::Render, t.decoded_us, swapped_us);
}

std::optional<Report> Stats::report(const StreamCounters& counters, uint64_t superseded,
                                    const AudioBuffer::Status& audio, uint64_t now_us) {
    const uint64_t elapsed_us = now_us - interval_start_us_;
    if (elapsed_us < 1'000'000) return std::nullopt;
    const double seconds = static_cast<double>(elapsed_us) / 1e6;
    const Totals now{counters.bytes, counters.lost, counters.skipped, counters.idr_requests,
                     superseded,     audio.lost,    audio.underruns};

    Report report;
    report.fps = static_cast<double>(frames_) / seconds;
    report.mbps = static_cast<double>(now.bytes - previous_.bytes) * 8 / 1e6 / seconds;
    report.lost = now.lost - previous_.lost;
    report.skipped = now.skipped - previous_.skipped;
    report.superseded = now.superseded - previous_.superseded;
    report.idr_requests = now.idr_requests - previous_.idr_requests;
    std::ranges::transform(samples_, report.stages.begin(), summarize);
    report.audio_level_ms = audio.level_ms;
    report.audio_lost = now.audio_lost - previous_.audio_lost;
    report.audio_underruns = now.audio_underruns - previous_.audio_underruns;

    previous_ = now;
    frames_ = 0;
    interval_start_us_ = now_us;
    return report;
}
