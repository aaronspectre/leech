#include <SDL3/SDL.h>
#include <getopt.h>
#include <sys/socket.h>

#include <charconv>
#include <cstdio>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>

#include "common/clock.h"
#include "common/log.h"
#include "leech/audio_buffer.h"
#include "leech/audio_output.h"
#include "leech/control_channel.h"
#include "leech/decoder.h"
#include "leech/frame_mailbox.h"
#include "leech/keyboard.h"
#include "leech/overlay.h"
#include "leech/receiver.h"
#include "leech/renderer.h"
#include "leech/stats.h"

namespace {

constexpr const char* kUsage =
    "usage: leech --host <addr> [--port 47800] [--codec av1|hevc] [--bit-depth 10|8]\n"
    "             [--fps 0] [--bitrate-mbps 150] [--stats]\n"
    "\n"
    "--stats prints statistics once a second and starts with them on screen.\n"
    "\n"
    "All keys go to the host except Ctrl+Alt+Shift with:\n"
    "  Q  quit\n"
    "  S  show or hide statistics on screen\n"
    "  G  give the keyboard back to this machine, or take it again\n";

constexpr int kReceiveBuffer = 4 << 20;

struct Options {
    std::string host;
    uint16_t port = proto::kDefaultPort;
    proto::Codec codec = proto::Codec::Av1;
    uint8_t bit_depth = 10;
    uint16_t fps = 0;
    uint32_t bitrate_mbps = 150;
    bool stats = false;
};

template <class T>
bool parse_number(std::string_view text, T min, T max, T& out) {
    T value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) return false;
    if (value < min || value > max) return false;
    out = value;
    return true;
}

std::optional<Options> parse_options(int argc, char** argv) {
    static const option kLong[] = {
        {"host", required_argument, nullptr, 'h'},    {"port", required_argument, nullptr, 'p'},
        {"codec", required_argument, nullptr, 'c'},   {"bit-depth", required_argument, nullptr, 'd'},
        {"fps", required_argument, nullptr, 'f'},     {"bitrate-mbps", required_argument, nullptr, 'b'},
        {"stats", no_argument, nullptr, 's'},         {},
    };
    Options o;
    for (int c; (c = getopt_long(argc, argv, "", kLong, nullptr)) != -1;) {
        const std::string_view value = optarg ? optarg : "";
        bool ok = true;
        switch (c) {
            case 'h': o.host = value; break;
            case 'p': ok = parse_number<uint16_t>(value, 1, 65535, o.port); break;
            case 'c':
                ok = value == "av1" || value == "hevc";
                o.codec = value == "hevc" ? proto::Codec::Hevc : proto::Codec::Av1;
                break;
            case 'd': ok = parse_number<uint8_t>(value, 8, 10, o.bit_depth) && o.bit_depth != 9; break;
            case 'f': ok = parse_number<uint16_t>(value, 0, 1000, o.fps); break;
            case 'b': ok = parse_number<uint32_t>(value, 1, 10000, o.bitrate_mbps); break;
            case 's': o.stats = true; break;
            default: ok = false;
        }
        if (!ok) return std::nullopt;
    }
    if (o.host.empty() || optind != argc) return std::nullopt;
    return o;
}

[[noreturn]] void fail_sdl(const char* what) {
    throw std::runtime_error(std::string(what) + ": " + SDL_GetError());
}

struct Sdl {
    Sdl() {
        SDL_SetHint(SDL_HINT_VIDEO_FORCE_EGL, "1");
        // libdecor draws window borders, which fullscreen has none of, and loads GTK to do it.
        SDL_SetHint(SDL_HINT_VIDEO_WAYLAND_ALLOW_LIBDECOR, "0");
        // Otherwise SDL minimizes a grabbed fullscreen window on Alt+Tab.
        SDL_SetHint(SDL_HINT_ALLOW_ALT_TAB_WHILE_GRABBED, "0");
        if (!SDL_Init(SDL_INIT_VIDEO)) fail_sdl("cannot start SDL");
    }
    ~Sdl() { SDL_Quit(); }
};

// A fullscreen window with a current GLES3 context.
class Window {
public:
    Window() {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
        window_.reset(SDL_CreateWindow(
            "leech", 1280, 720,
            SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY));
        if (!window_) fail_sdl("cannot open a window");
        context_.reset(SDL_GL_CreateContext(window_.get()));
        if (!context_) fail_sdl("cannot create a GLES3 context");
        // Never wait for vblank: the compositor shows the newest frame.
        if (!SDL_GL_SetSwapInterval(0)) log_line("cannot disable vsync: {}", SDL_GetError());
        SDL_HideCursor();
    }

    // Takes system shortcuts such as Super and Alt+Tab away from the desktop.
    void grab_keyboard(bool grab) {
        if (!SDL_SetWindowKeyboardGrab(window_.get(), grab)) {
            log_line("cannot grab the keyboard: {}", SDL_GetError());
        }
    }

    void present(Renderer& renderer, Overlay* overlay) {
        int width = 0, height = 0;
        SDL_GetWindowSizeInPixels(window_.get(), &width, &height);
        renderer.draw(width, height);
        if (overlay) overlay->draw(width, height);
        SDL_GL_SwapWindow(window_.get());
    }

private:
    struct Destroy {
        void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
        void operator()(SDL_GLContext context) const { SDL_GL_DestroyContext(context); }
    };
    std::unique_ptr<SDL_Window, Destroy> window_;
    std::unique_ptr<SDL_GLContextState, Destroy> context_;
};

// Lets other threads wake or stop the main loop.
class MainLoopSignals {
public:
    void wake() {
        SDL_Event event{};
        event.type = SDL_EVENT_USER;
        SDL_PushEvent(&event);
    }
    void stop(std::string reason) {
        {
            const std::lock_guard lock(mutex_);
            if (!stop_reason_) stop_reason_ = std::move(reason);
        }
        wake();
    }
    std::optional<std::string> stop_reason() {
        const std::lock_guard lock(mutex_);
        return stop_reason_;
    }

private:
    std::mutex mutex_;
    std::optional<std::string> stop_reason_;
};

// Audio is not worth ending the session for.
std::unique_ptr<AudioOutput> open_audio(const proto::HelloAck& stream, AudioBuffer& buffer) {
    if (stream.audio_format == proto::SampleFormat::None) return nullptr;
    if (stream.audio_format != proto::SampleFormat::S16 || stream.audio_rate != proto::kAudioRate ||
        stream.audio_channels != proto::kAudioChannels) {
        log_line("no sound: the host's audio format is not supported");
        return nullptr;
    }
    try {
        return std::make_unique<AudioOutput>(buffer);
    } catch (const std::exception& error) {
        log_line("no sound: {}", error.what());
        return nullptr;
    }
}

void run(const Options& options) {
    const sockaddr_in host = resolve(options.host, options.port);

    const Sdl sdl;
    Window window;
    Renderer renderer;
    Overlay overlay;

    // Bind before HELLO, so the first keyframe has somewhere to go.
    Fd udp = udp_socket();
    set_buffer_size(udp, SO_RCVBUF, kReceiveBuffer);
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(options.port);
    if (bind(udp.get(), reinterpret_cast<const sockaddr*>(&local), sizeof(local)) != 0) {
        throw std::runtime_error(std::format("UDP port {} is in use", options.port));
    }

    // Destroyed in reverse order: the threads go before what they use.
    MainLoopSignals signals;
    FrameMailbox mailbox;
    AudioBuffer audio;
    StreamCounters counters;
    ControlChannel control(host, {
        .version = proto::kVersion,
        .codec = options.codec,
        .bit_depth = options.bit_depth,
        .fps = options.fps,
        .bitrate_kbps = options.bitrate_mbps * 1000,
        .udp_port = options.port,
    });
    const proto::HelloAck stream = control.stream();
    log_line("stream: {} {}x{} {}-bit at {} fps", stream.codec == proto::Codec::Av1 ? "AV1" : "HEVC",
             uint16_t{stream.width}, uint16_t{stream.height}, stream.bit_depth, uint16_t{stream.fps});
    renderer.set_format(stream.bit_depth, stream.matrix, stream.full_range);

    Decoder decoder(stream.codec, stream.bit_depth, renderer.render_node());
    const auto audio_output = open_audio(stream, audio);
    control.start([&](std::string reason) { signals.stop(std::move(reason)); });
    Receiver receiver(std::move(udp), host.sin_addr, decoder, control, mailbox, audio, counters,
                      {.on_frame = [&] { signals.wake(); },
                       .on_fatal_error = [&](std::string reason) { signals.stop(std::move(reason)); }});

    KeyForwarder keyboard({.key = [&](const proto::Key& key) { control.send(key); },
                           .reset = [&] { control.send_empty(proto::MsgType::KeyReset); }});
    window.grab_keyboard(true);

    Stats stats(now_us());
    bool show_overlay = options.stats;
    for (;;) {
        SDL_Event event;
        if (!SDL_WaitEvent(&event)) fail_sdl("cannot wait for events");
        bool redraw = false;
        do {
            switch (event.type) {
                case SDL_EVENT_QUIT:
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED: return;
                case SDL_EVENT_WINDOW_EXPOSED:
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: redraw = true; break;
                case SDL_EVENT_WINDOW_FOCUS_LOST: keyboard.release_all(); break;
                case SDL_EVENT_KEY_DOWN:
                case SDL_EVENT_KEY_UP:
                    switch (keyboard.handle(event.key)) {
                        case Hotkey::Quit: return;
                        case Hotkey::ToggleStats:
                            show_overlay = !show_overlay;
                            redraw = true;
                            break;
                        case Hotkey::ToggleGrab:
                            keyboard.set_active(!keyboard.active());
                            window.grab_keyboard(keyboard.active());
                            break;
                        case Hotkey::None: break;
                    }
                    break;
            }
        } while (SDL_PollEvent(&event));
        if (const auto reason = signals.stop_reason()) throw std::runtime_error(*reason);

        std::optional<DecodedFrame> frame = mailbox.take();
        if (frame && !renderer.set_frame(std::move(frame->drm))) frame.reset();
        if (!frame && !redraw) continue;
        window.present(renderer, show_overlay ? &overlay : nullptr);

        if (frame) {
            const uint64_t swapped_us = now_us();
            stats.add(frame->timing, swapped_us, control.clock_offset_us());
            const auto report = stats.report(counters, mailbox.superseded(), audio.status(), swapped_us);
            if (report) overlay.set_text(report->table());
            if (report && options.stats) {
                std::puts(report->line().c_str());
                std::fflush(stdout);
            }
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    const auto options = parse_options(argc, argv);
    if (!options) {
        std::fputs(kUsage, stderr);
        return 2;
    }
    try {
        run(*options);
    } catch (const std::exception& error) {
        log_line("{}", error.what());
        return 1;
    }
}
