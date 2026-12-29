#include "leech/audio_buffer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "check.h"

namespace {

constexpr size_t kPacketFrames = proto::kAudioFramesPerPacket;

// Frame n of the test signal. Never silent, so silence can be told apart.
StereoFrame signal(uint64_t n) {
    return {static_cast<int16_t>(n % 30000 + 1), static_cast<int16_t>(-static_cast<int>(n % 30000) - 1)};
}

std::vector<uint8_t> packet(uint32_t id) {
    std::vector<StereoFrame> frames(kPacketFrames);
    for (size_t i = 0; i < frames.size(); ++i) frames[i] = signal(uint64_t{id} * kPacketFrames + i);
    const proto::MediaHeader header{
        .stream = static_cast<uint8_t>(proto::Stream::Audio), .flags = 0, .packet_index = 0,
        .packet_count = 1, .payload_len = static_cast<uint16_t>(frames.size() * sizeof(StereoFrame)),
        .frame_id = id, .host_latency_us = 0, .capture_ts_us = 0,
    };
    std::vector<uint8_t> bytes(sizeof(header) + header.payload_len);
    std::memcpy(bytes.data(), &header, sizeof(header));
    std::memcpy(bytes.data() + sizeof(header), frames.data(), header.payload_len);
    return bytes;
}

std::vector<StereoFrame> pull(AudioBuffer& buffer, size_t count) {
    std::vector<StereoFrame> out(count, StereoFrame{123, 123});
    buffer.pull(out);
    return out;
}

bool silent(const std::vector<StereoFrame>& frames) {
    return std::ranges::all_of(frames, [](StereoFrame f) { return f == StereoFrame{}; });
}

void starts_once_filled_and_plays_exactly() {
    AudioBuffer buffer;
    CHECK(silent(pull(buffer, 240)));
    uint32_t id = 0;
    CHECK(buffer.push(packet(id++)) && buffer.push(packet(id++)));
    CHECK(silent(pull(buffer, 240)));  // 10 ms is not enough yet
    uint64_t n = 0;
    for (int i = 0; i < 1000; ++i) {
        buffer.push(packet(id++));
        for (const StereoFrame frame : pull(buffer, 240)) CHECK(frame == signal(n++));
    }
    CHECK(buffer.status().underruns == 0 && buffer.status().lost == 0);
    CHECK(std::abs(buffer.status().level_ms - 15) < 0.1);
}

void lost_packet_becomes_silence() {
    AudioBuffer buffer;
    for (const uint32_t id : {0u, 1u, 3u, 3u, 2u, 4u}) buffer.push(packet(id));  // 2 comes too late
    CHECK(buffer.status().lost == 1);
    // Starting drops the oldest audio beyond 15 ms, here packets 0 and 1.
    CHECK(silent(pull(buffer, 240)));
    CHECK(pull(buffer, 240)[0] == signal(3 * 240));
    CHECK(pull(buffer, 240)[0] == signal(4 * 240));
}

void host_going_quiet_is_one_underrun() {
    AudioBuffer buffer;
    for (uint32_t id = 0; id < 3; ++id) buffer.push(packet(id));
    for (int i = 0; i < 100; ++i) pull(buffer, 240);
    CHECK(buffer.status().underruns == 1 && buffer.rate() == 1);
    for (uint32_t id = 3; id < 6; ++id) buffer.push(packet(id));
    CHECK(pull(buffer, 240)[0] == signal(3 * 240));
    CHECK(buffer.status().lost == 0);
}

void burst_after_a_stall_is_skipped() {
    AudioBuffer buffer;
    for (uint32_t id = 0; id < 3; ++id) buffer.push(packet(id));
    pull(buffer, 240);
    for (uint32_t id = 3; id < 30; ++id) buffer.push(packet(id));
    CHECK(pull(buffer, 240)[0] == signal(30 * 240 - 720));
}

void other_and_malformed_packets() {
    AudioBuffer buffer;
    auto video = packet(0);
    video[0] = static_cast<uint8_t>(proto::Stream::Video);
    CHECK(!buffer.push(video) && !buffer.push({}));
    auto truncated = packet(0);
    truncated.resize(truncated.size() - 1);
    for (int i = 0; i < 10; ++i) CHECK(buffer.push(truncated));
    CHECK(silent(pull(buffer, 240)));
}

// Thirty minutes with the host's audio clock off by ppm, packets up to 3 ms
// late, and the sound card asking for quantum frames at a time.
void drift(double ppm, size_t quantum) {
    AudioBuffer buffer;
    const double target_ms = std::max(720.0, static_cast<double>(quantum) + 480) / 48;
    const double packet_us = 5000 / (1 + ppm / 1e6);
    const double period_us = static_cast<double>(quantum) * 1e6 / 48000;
    uint32_t random = 1;
    const auto jitter_us = [&] {
        random = random * 1664525 + 1013904223;
        return static_cast<double>(random >> 16) / 65536 * 3000;
    };

    uint32_t id = 0;
    double arrival = jitter_us();
    double wanted = 0;  // fraction of a frame owed by the resampler
    double lowest = 1e9, highest = 0;
    for (double now = 0; now < 1800e6; now += period_us) {
        while (arrival <= now) {
            buffer.push(packet(id++));
            arrival = std::max(arrival, id * packet_us + jitter_us());
        }
        wanted += static_cast<double>(quantum) * buffer.rate();
        const auto whole = static_cast<size_t>(wanted);
        wanted -= static_cast<double>(whole);
        pull(buffer, whole);
        if (now > 60e6) {
            lowest = std::min(lowest, buffer.status().level_ms);
            highest = std::max(highest, buffer.status().level_ms);
        }
    }
    CHECK(buffer.status().underruns == 0 && buffer.status().lost == 0);
    CHECK(lowest > target_ms - 3 && highest < target_ms + 3);
}

}  // namespace

int main() {
    starts_once_filled_and_plays_exactly();
    lost_packet_becomes_silence();
    host_going_quiet_is_one_underrun();
    burst_after_a_stall_is_skipped();
    other_and_malformed_packets();
    for (const size_t quantum : {128u, 256u, 1024u}) {
        for (const double ppm : {-300.0, 0.0, 300.0}) drift(ppm, quantum);
    }
}
