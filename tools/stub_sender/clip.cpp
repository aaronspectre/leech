#include "tools/stub_sender/clip.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/pixdesc.h>
}

#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>

namespace {

struct ParserDeleter {
    void operator()(AVCodecParserContext* parser) const { av_parser_close(parser); }
    void operator()(AVCodecContext* context) const { avcodec_free_context(&context); }
};

uint32_t read_le32(const std::vector<uint8_t>& bytes, size_t offset) {
    uint32_t value;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

class Parser {
public:
    Parser(AVCodecID id, int flags) : parser_(av_parser_init(id)), context_(avcodec_alloc_context3(nullptr)) {
        if (!parser_ || !context_) throw std::runtime_error("this FFmpeg build has no parser for the clip");
        parser_->flags |= flags;
        context_->codec_id = id;
        context_->codec_type = AVMEDIA_TYPE_VIDEO;
    }

    // Returns how many bytes were used; frame_size is 0 until a frame ends.
    size_t parse(const uint8_t* data, size_t size, int& frame_size) {
        uint8_t* frame = nullptr;
        const int used = av_parser_parse2(parser_.get(), context_.get(), &frame, &frame_size, data,
                                          static_cast<int>(size), AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
        if (used < 0) throw std::runtime_error("the clip is not a valid stream");
        return static_cast<size_t>(used);
    }

    bool keyframe() const { return parser_->key_frame == 1; }

    void describe(Clip& clip) const {
        clip.width = parser_->width;
        clip.height = parser_->height;
        const AVPixFmtDescriptor* format = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(parser_->format));
        clip.bit_depth = format ? format->comp[0].depth : 0;
        if (context_->colorspace == AVCOL_SPC_SMPTE170M || context_->colorspace == AVCOL_SPC_BT470BG) {
            clip.matrix = proto::ColorMatrix::Bt601;
        } else if (context_->colorspace == AVCOL_SPC_BT2020_NCL) {
            clip.matrix = proto::ColorMatrix::Bt2020;
        }
        clip.full_range = context_->color_range == AVCOL_RANGE_JPEG;
    }

private:
    std::unique_ptr<AVCodecParserContext, ParserDeleter> parser_;
    std::unique_ptr<AVCodecContext, ParserDeleter> context_;
};

void split_ivf(Clip& clip, size_t file_size) {
    clip.codec = proto::Codec::Av1;
    if (file_size < 32 || std::memcmp(clip.bytes.data() + 8, "AV01", 4) != 0) {
        throw std::runtime_error("the IVF file is not AV1");
    }
    const uint32_t rate = read_le32(clip.bytes, 16);
    const uint32_t scale = read_le32(clip.bytes, 20);
    if (scale) clip.fps = static_cast<int>((rate + scale / 2) / scale);

    Parser parser(AV_CODEC_ID_AV1, PARSER_FLAG_COMPLETE_FRAMES);
    for (size_t offset = 32; offset + 12 <= file_size;) {
        const size_t size = read_le32(clip.bytes, offset);
        offset += 12;
        if (size > file_size - offset) break;  // truncated file
        int frame_size = 0;
        parser.parse(clip.bytes.data() + offset, size, frame_size);
        if (clip.frames.empty()) parser.describe(clip);
        clip.frames.push_back({offset, size, parser.keyframe()});
        offset += size;
    }
}

void split_annex_b(Clip& clip, size_t file_size) {
    clip.codec = proto::Codec::Hevc;
    Parser parser(AV_CODEC_ID_HEVC, 0);
    size_t frame_start = 0;
    const auto add_frame = [&](int size) {
        if (size <= 0) return;
        if (clip.frames.empty()) parser.describe(clip);
        clip.frames.push_back({frame_start, static_cast<size_t>(size), parser.keyframe()});
        frame_start += static_cast<size_t>(size);
    };
    int size = 0;
    for (size_t offset = 0; offset < file_size;) {
        offset += parser.parse(clip.bytes.data() + offset, file_size - offset, size);
        add_frame(size);
    }
    parser.parse(nullptr, 0, size);  // the last frame has no successor to end it
    add_frame(size);
}

}  // namespace

Clip load_clip(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open " + path);
    Clip clip;
    clip.bytes.assign(std::istreambuf_iterator<char>(file), {});
    const size_t file_size = clip.bytes.size();
    clip.bytes.resize(file_size + AV_INPUT_BUFFER_PADDING_SIZE);

    if (file_size >= 4 && std::memcmp(clip.bytes.data(), "DKIF", 4) == 0) {
        split_ivf(clip, file_size);
    } else {
        split_annex_b(clip, file_size);
    }
    if (clip.frames.empty() || clip.width == 0 || clip.bit_depth == 0) {
        throw std::runtime_error(path + " is neither AV1 in IVF nor an HEVC Annex B stream");
    }
    if (!clip.frames.front().keyframe) throw std::runtime_error("the clip does not start with a keyframe");
    return clip;
}
