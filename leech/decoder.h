// Hardware video decoding: libavcodec with VAAPI, output as DMA-BUFs.
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "common/protocol.h"

struct AVBufferRef;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;

struct AVFrameDeleter {
    void operator()(AVFrame* frame) const;
};
using AVFramePtr = std::unique_ptr<AVFrame, AVFrameDeleter>;

class Decoder {
public:
    // render_node: the DRM device to decode on, e.g. /dev/dri/renderD128.
    // Throws if it cannot decode this format in hardware.
    Decoder(proto::Codec codec, int bit_depth, const std::string& render_node);
    ~Decoder();
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    // Decodes one complete frame, which must be followed by zeroed padding
    // (Reassembler::kPadding). Returns once the GPU has finished, with an
    // AV_PIX_FMT_DRM_PRIME frame, or nullptr on an error. After an error the
    // decoder needs a reset() and a keyframe.
    AVFramePtr decode(std::span<const uint8_t> data);

    // Recreates the device and codec, e.g. after the GPU was reset.
    void reset();

private:
    void open();
    void close();

    const proto::Codec codec_;
    const int bit_depth_;
    const std::string render_node_;
    AVBufferRef* device_ = nullptr;
    AVCodecContext* context_ = nullptr;
    AVPacket* packet_ = nullptr;
};
