#include "leech/audio_buffer.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace {

constexpr size_t kCapacity = 16384;  // about 340 ms; a power of two

// Level to hold, measured just before a read: at least 15 ms, and always
// enough for the read itself plus two packets of jitter.
constexpr size_t kMinTarget = 720;
constexpr size_t kJitterMargin = 2 * proto::kAudioFramesPerPacket;

// Further above the target than this, skip ahead instead of catching up slowly.
constexpr size_t kMaxExcess = 1440;

// Correct a deviation over about 4 s, judged on a level smoothed over 0.5 s.
// Within 0.5 % the change in pitch is inaudible.
constexpr double kCorrectionFrames = 4.0 * proto::kAudioRate;
constexpr double kSmoothingFrames = 0.5 * proto::kAudioRate;
constexpr double kMaxCorrection = 0.005;

// A longer gap is not a lost packet but a stall; do not fill it with silence.
constexpr uint32_t kMaxConcealed = 4;

using Packet = std::array<StereoFrame, proto::kAudioFramesPerPacket>;

}  // namespace

AudioBuffer::AudioBuffer() : ring_(kCapacity) {}

bool AudioBuffer::push(std::span<const uint8_t> datagram) {
    if (datagram.empty() || datagram[0] != static_cast<uint8_t>(proto::Stream::Audio)) return false;
    Packet packet;
    proto::MediaHeader header;
    if (datagram.size() != sizeof(header) + sizeof(packet)) return true;
    std::memcpy(&header, datagram.data(), sizeof(header));
    std::memcpy(packet.data(), datagram.data() + sizeof(header), sizeof(packet));

    const uint32_t id = header.frame_id;
    if (started_) {
        const auto gap = static_cast<int32_t>(id - next_id_);
        if (gap < 0) return true;  // duplicate, or late and already replaced
        lost_ += static_cast<uint32_t>(gap);
        for (uint32_t i = 0; i < std::min(static_cast<uint32_t>(gap), kMaxConcealed); ++i) write(Packet{});
    }
    started_ = true;
    next_id_ = id + 1;
    write(packet);
    return true;
}

void AudioBuffer::write(std::span<const StereoFrame> frames) {
    const uint64_t written = written_.load(std::memory_order_relaxed);
    const uint64_t read = read_.load(std::memory_order_acquire);
    if (written - read + frames.size() > kCapacity) return;  // nobody is reading
    for (size_t i = 0; i < frames.size(); ++i) ring_[(written + i) % kCapacity] = frames[i];
    written_.store(written + frames.size(), std::memory_order_release);
}

void AudioBuffer::pull(std::span<StereoFrame> out) {
    uint64_t read = read_.load(std::memory_order_relaxed);
    size_t available = written_.load(std::memory_order_acquire) - read;
    const size_t target = std::max(kMinTarget, out.size() + kJitterMargin);

    const bool starting = !playing_ && available >= target;
    if (starting || available > target + kMaxExcess) {
        read += available - target;
        available = target;
        level_ = static_cast<double>(target);
        playing_ = true;
    }

    const size_t count = playing_ ? std::min(available, out.size()) : 0;
    for (size_t i = 0; i < count; ++i) out[i] = ring_[(read + i) % kCapacity];
    std::fill(out.begin() + static_cast<ptrdiff_t>(count), out.end(), StereoFrame{});
    read_.store(read + count, std::memory_order_release);

    if (playing_ && count < out.size()) {
        playing_ = false;  // refill to the target before playing again
        ++underruns_;
    }
    if (playing_) {
        const double weight = std::min(1.0, static_cast<double>(out.size()) / kSmoothingFrames);
        level_ += (static_cast<double>(available) - level_) * weight;
        const double error = level_ - static_cast<double>(target);
        rate_ = 1 + std::clamp(error / kCorrectionFrames, -kMaxCorrection, kMaxCorrection);
    } else {
        level_ = 0;
        rate_ = 1;
    }
    level_us_ = static_cast<uint32_t>(level_ * 1e6 / proto::kAudioRate);
}

AudioBuffer::Status AudioBuffer::status() const {
    return {.level_ms = level_us_ / 1000.0, .lost = lost_, .underruns = underruns_};
}
