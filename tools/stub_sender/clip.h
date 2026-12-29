#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "common/protocol.h"

// A pre-encoded video held in memory, split into frames.
struct Clip {
    struct Frame {
        size_t offset;
        size_t size;
        bool keyframe;
    };

    proto::Codec codec;
    int bit_depth = 0;
    int width = 0;
    int height = 0;
    int fps = 0;  // 0 if the file does not say
    proto::ColorMatrix matrix = proto::ColorMatrix::Bt709;
    bool full_range = false;
    std::vector<uint8_t> bytes;
    std::vector<Frame> frames;

    std::span<const uint8_t> data(const Frame& frame) const {
        return std::span(bytes).subspan(frame.offset, frame.size);
    }
};

// Reads AV1 in an IVF container or HEVC as an Annex B stream. Throws on failure.
Clip load_clip(const std::string& path);
