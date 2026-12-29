#include "leech/stats.h"

#include <algorithm>
#include <format>

namespace {

// Formats p50/p99/max in milliseconds and empties the samples.
std::string summarize(std::vector<uint32_t>& samples) {
    if (samples.empty()) return "-";
    std::ranges::sort(samples);
    const auto at = [&](size_t percent) {
        return samples[(samples.size() - 1) * percent / 100] / 1000.0;
    };
    std::string text = std::format("{:.2f}/{:.2f}/{:.2f}", at(50), at(99), at(100));
    samples.clear();
    return text;
}

}  // namespace

void Stats::add(const FrameTiming& t, uint64_t swapped_us) {
    reassembly_.push_back(static_cast<uint32_t>(t.last_packet_us - t.first_packet_us));
    decode_.push_back(static_cast<uint32_t>(t.decoded_us - t.last_packet_us));
    render_.push_back(static_cast<uint32_t>(swapped_us - t.decoded_us));
    total_.push_back(static_cast<uint32_t>(swapped_us - t.first_packet_us));
}

std::string Stats::report(const StreamCounters& counters, uint64_t superseded,
                          const AudioBuffer::Status& audio, uint64_t now_us) {
    const uint64_t elapsed_us = now_us - interval_start_us_;
    if (elapsed_us < 1'000'000) return {};
    const double seconds = static_cast<double>(elapsed_us) / 1e6;
    const Totals now{counters.bytes, counters.lost, counters.skipped, counters.idr_requests,
                     superseded,     audio.lost,    audio.underruns};

    const double fps = static_cast<double>(total_.size()) / seconds;
    const double mbps = static_cast<double>(now.bytes - previous_.bytes) * 8 / 1e6 / seconds;
    const std::string line = std::format(
        "{:.1f} fps  {:.1f} Mbps  lost {}  skipped {}  superseded {}  idr {}  | ms p50/p99/max  "
        "reassembly {}  decode {}  render {}  total {}  | audio {:.1f} ms  lost {}  underruns {}",
        fps, mbps, now.lost - previous_.lost, now.skipped - previous_.skipped,
        now.superseded - previous_.superseded, now.idr_requests - previous_.idr_requests,
        summarize(reassembly_), summarize(decode_), summarize(render_), summarize(total_),
        audio.level_ms, now.audio_lost - previous_.audio_lost,
        now.audio_underruns - previous_.audio_underruns);

    previous_ = now;
    interval_start_us_ = now_us;
    return line;
}
