// Checks colours, orientation and edges of the whole decode + draw path. The
// readback here is for the test only; the leech itself never does one.

#include <SDL3/SDL.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <vector>

#include "check.h"
#include "common/reassembler.h"
#include "leech/decoder.h"
#include "leech/overlay.h"
#include "leech/renderer.h"
#include "tools/stub_sender/clip.h"

namespace {

using Rgb = std::array<int, 3>;

constexpr int kWidth = 2560, kHeight = 1440;
constexpr int kTolerance = 3;

// Keep in step with make_bars.sh.
constexpr std::array<Rgb, 8> kBars{{{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255},
                                    {0, 0, 0}, {128, 128, 128}, {200, 100, 50}, {30, 180, 220}}};
constexpr Rgb kFloor{200, 100, 50};

bool matches(int x, int y, const Rgb& expected) {
    std::array<uint8_t, 4> pixel{};
    glReadPixels(x, kHeight - 1 - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
    for (int i = 0; i < 3; ++i) {
        if (std::abs(pixel[i] - expected[i]) > kTolerance) {
            std::fprintf(stderr, "(%d, %d): got %d %d %d, expected %d %d %d\n", x, y, pixel[0],
                         pixel[1], pixel[2], expected[0], expected[1], expected[2]);
            return false;
        }
    }
    return true;
}

[[noreturn]] void skip(const char* why) {
    std::fprintf(stderr, "skipped: %s\n", why);
    std::exit(77);
}

}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const Clip clip = load_clip(argv[1]);
    CHECK(clip.width == kWidth && clip.height == kHeight);

    SDL_SetHint(SDL_HINT_VIDEO_FORCE_EGL, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) skip(SDL_GetError());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_Window* window = SDL_CreateWindow("render_test", kWidth, kHeight, SDL_WINDOW_OPENGL);
    if (!window || !SDL_GL_CreateContext(window)) skip(SDL_GetError());

    std::optional<Renderer> renderer;
    std::optional<Decoder> decoder;
    try {
        renderer.emplace();
        decoder.emplace(clip.codec, clip.bit_depth, renderer->render_node());
    } catch (const std::exception& error) {
        skip(error.what());
    }
    renderer->set_format(clip.bit_depth, clip.matrix, clip.full_range);

    for (const Clip::Frame& frame : clip.frames) {
        const auto data = clip.data(frame);
        std::vector<uint8_t> padded(data.begin(), data.end());
        padded.resize(data.size() + proto::Reassembler::kPadding);
        AVFramePtr decoded = decoder->decode(std::span(padded).first(data.size()));
        CHECK(decoded);
        CHECK(renderer->set_frame(std::move(decoded)));
    }
    renderer->draw(kWidth, kHeight);

    // The overlay must not disturb the picture around it, now or in the next frame.
    Overlay overlay;
    overlay.set_text("L\n-");
    overlay.draw(kWidth, kHeight);
    // At 1440p a font pixel is 3x3; the panel starts 4 of them from the edges
    // and has 3 of padding. L is a vertical bar with a foot.
    const auto font_pixel = [](int x, int y) { return std::array{(4 + 3 + x) * 3 + 1, (4 + 3 + y) * 3 + 1}; };
    constexpr Rgb kInk{255, 255, 255}, kPanelOnRed{89, 0, 0};
    const auto check_ink = [&](int x, int y, const Rgb& expected) {
        const auto [px, py] = font_pixel(x, y);
        CHECK(matches(px, py, expected));
    };
    check_ink(0, 0, kInk);
    check_ink(4, 6, kInk);
    check_ink(4, 0, kPanelOnRed);
    check_ink(2, 9 + 3, kInk);
    check_ink(2, 9 + 2, kPanelOnRed);
    CHECK(matches(6, 6, kBars[0]));
    CHECK(matches(100, 40, kBars[0]));
    renderer->draw(kWidth, kHeight);

    bool ok = true;
    for (size_t bar = 0; bar < kBars.size(); ++bar) {
        const int left = static_cast<int>(bar) * 320;
        for (const int y : {0, 600, 1190}) {
            for (const int x : {left + 6, left + 160, left + 313}) ok &= matches(x, y, kBars[bar]);
        }
    }
    for (const int x : {0, 1280, kWidth - 1}) {
        for (const int y : {1250, kHeight - 1}) ok &= matches(x, y, kFloor);
    }
    CHECK(ok);
    CHECK(glGetError() == GL_NO_ERROR);
}
