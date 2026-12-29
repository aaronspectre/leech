#include "leech/decoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_vaapi.h>
#include <va/va.h>
}

#include <algorithm>
#include <stdexcept>
#include <vector>

#include "common/log.h"
#include "common/reassembler.h"

static_assert(proto::Reassembler::kPadding >= AV_INPUT_BUFFER_PADDING_SIZE);

namespace {

// Held outside the decoder: the newest frame waiting, the one on screen, and
// one being replaced.
constexpr int kFramesInUse = 3;

std::string av_error(int code) {
    char text[AV_ERROR_MAX_STRING_SIZE];
    av_strerror(code, text, sizeof(text));
    return text;
}

// avcodec_find_decoder() would prefer a software decoder such as libdav1d.
const AVCodec* find_vaapi_decoder(AVCodecID id) {
    void* iterator = nullptr;
    while (const AVCodec* codec = av_codec_iterate(&iterator)) {
        if (codec->id != id || !av_codec_is_decoder(codec)) continue;
        for (int i = 0; const AVCodecHWConfig* config = avcodec_get_hw_config(codec, i); ++i) {
            if (config->pix_fmt == AV_PIX_FMT_VAAPI &&
                (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)) {
                return codec;
            }
        }
    }
    return nullptr;
}

VADisplay va_display(const AVBufferRef* device) {
    const auto* context = reinterpret_cast<const AVHWDeviceContext*>(device->data);
    return static_cast<const AVVAAPIDeviceContext*>(context->hwctx)->display;
}

bool driver_can_decode(VADisplay display, VAProfile profile) {
    std::vector<VAEntrypoint> entrypoints(static_cast<size_t>(vaMaxNumEntrypoints(display)));
    int count = 0;
    if (vaQueryConfigEntrypoints(display, profile, entrypoints.data(), &count) != VA_STATUS_SUCCESS) {
        return false;
    }
    const auto end = entrypoints.begin() + count;
    return std::find(entrypoints.begin(), end, VAEntrypointVLD) != end;
}

AVPixelFormat vaapi_only(AVCodecContext*, const AVPixelFormat* formats) {
    for (; *formats != AV_PIX_FMT_NONE; ++formats) {
        if (*formats == AV_PIX_FMT_VAAPI) return *formats;
    }
    log_line("the stream cannot be decoded by VAAPI");
    return AV_PIX_FMT_NONE;
}

}  // namespace

void AVFrameDeleter::operator()(AVFrame* frame) const { av_frame_free(&frame); }

Decoder::Decoder(proto::Codec codec, int bit_depth, const std::string& render_node)
    : codec_(codec), bit_depth_(bit_depth), render_node_(render_node) {
    try {
        open();
    } catch (...) {
        close();
        throw;
    }
}

Decoder::~Decoder() { close(); }

void Decoder::reset() {
    close();
    open();
}

void Decoder::close() {
    avcodec_free_context(&context_);
    av_buffer_unref(&device_);
    av_packet_free(&packet_);
}

void Decoder::open() {
    const bool av1 = codec_ == proto::Codec::Av1;
    const char* name = av1 ? "AV1" : "HEVC";

    const AVCodec* codec = find_vaapi_decoder(av1 ? AV_CODEC_ID_AV1 : AV_CODEC_ID_HEVC);
    if (!codec) {
        throw std::runtime_error(std::format("this FFmpeg build has no VAAPI {} decoder", name));
    }
    if (const int error = av_hwdevice_ctx_create(&device_, AV_HWDEVICE_TYPE_VAAPI,
                                                 render_node_.c_str(), nullptr, 0)) {
        throw std::runtime_error(
            std::format("cannot open VAAPI on {}: {}", render_node_, av_error(error)));
    }
    const VAProfile profile = av1               ? VAProfileAV1Profile0
                              : bit_depth_ == 10 ? VAProfileHEVCMain10
                                                 : VAProfileHEVCMain;
    if (!driver_can_decode(va_display(device_), profile)) {
        throw std::runtime_error(
            std::format("the VAAPI driver on {} cannot decode {}-bit {}", render_node_, bit_depth_, name));
    }

    packet_ = av_packet_alloc();
    context_ = avcodec_alloc_context3(codec);
    if (!packet_ || !context_) throw std::bad_alloc();
    context_->hw_device_ctx = av_buffer_ref(device_);
    context_->get_format = vaapi_only;
    context_->thread_count = 1;
    context_->flags |= AV_CODEC_FLAG_LOW_DELAY;
    context_->extra_hw_frames = kFramesInUse;
    if (const int error = avcodec_open2(context_, codec, nullptr)) {
        throw std::runtime_error(std::format("cannot open the {} decoder: {}", name, av_error(error)));
    }
}

AVFramePtr Decoder::decode(std::span<const uint8_t> data) {
    packet_->data = const_cast<uint8_t*>(data.data());
    packet_->size = static_cast<int>(data.size());
    int error = avcodec_send_packet(context_, packet_);
    if (error) {
        log_line("decoder refused a frame: {}", av_error(error));
        return nullptr;
    }

    AVFramePtr surface(av_frame_alloc());
    AVFramePtr drm(av_frame_alloc());
    if (!surface || !drm) throw std::bad_alloc();
    error = avcodec_receive_frame(context_, surface.get());
    if (error) {
        log_line("decoder returned no frame: {}", av_error(error));
        return nullptr;
    }

    // Decoding is asynchronous; an exported DMA-BUF does not wait for it.
    const auto id = static_cast<VASurfaceID>(reinterpret_cast<uintptr_t>(surface->data[3]));
    if (const VAStatus status = vaSyncSurface(va_display(device_), id); status != VA_STATUS_SUCCESS) {
        log_line("decoding failed: {}", vaErrorStr(status));
        return nullptr;
    }

    drm->format = AV_PIX_FMT_DRM_PRIME;
    error = av_hwframe_map(drm.get(), surface.get(), AV_HWFRAME_MAP_READ | AV_HWFRAME_MAP_DIRECT);
    if (error) {
        log_line("cannot export a decoded frame: {}", av_error(error));
        return nullptr;
    }
    drm->width = surface->width;
    drm->height = surface->height;
    return drm;
}
