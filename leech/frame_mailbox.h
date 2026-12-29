#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <utility>

#include "leech/decoder.h"
#include "leech/stats.h"

struct DecodedFrame {
    AVFramePtr drm;
    FrameTiming timing;
};

// Holds only the newest frame: publishing replaces one not yet taken.
class FrameMailbox {
public:
    // Returns true if the mailbox was empty, so the consumer needs waking.
    bool publish(DecodedFrame frame) {
        // A replaced frame is destroyed after the lock is released.
        std::optional<DecodedFrame> incoming(std::move(frame));
        const std::lock_guard lock(mutex_);
        slot_.swap(incoming);
        if (!incoming) return true;
        ++superseded_;
        return false;
    }

    std::optional<DecodedFrame> take() {
        const std::lock_guard lock(mutex_);
        return std::exchange(slot_, std::nullopt);
    }

    uint64_t superseded() const {
        const std::lock_guard lock(mutex_);
        return superseded_;
    }

private:
    mutable std::mutex mutex_;
    std::optional<DecodedFrame> slot_;
    uint64_t superseded_ = 0;
};
