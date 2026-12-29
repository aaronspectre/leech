#include "leech/keyboard.h"

namespace {

Hotkey hotkey(const SDL_KeyboardEvent& event) {
    if (!(event.mod & SDL_KMOD_CTRL) || !(event.mod & SDL_KMOD_ALT) || !(event.mod & SDL_KMOD_SHIFT)) {
        return Hotkey::None;
    }
    switch (event.scancode) {
        case SDL_SCANCODE_Q: return Hotkey::Quit;
        case SDL_SCANCODE_S: return Hotkey::ToggleStats;
        case SDL_SCANCODE_G: return Hotkey::ToggleGrab;
        default: return Hotkey::None;
    }
}

}  // namespace

Hotkey KeyForwarder::handle(const SDL_KeyboardEvent& event) {
    if (event.repeat) return Hotkey::None;
    if (event.down) {
        if (const Hotkey local = hotkey(event); local != Hotkey::None) return local;
    }
    const auto usage = static_cast<size_t>(event.scancode);
    if (!active_ || usage == 0 || usage >= kUsages) return Hotkey::None;

    // Skips the release of a key whose press was not forwarded.
    if (down_[usage] == event.down) return Hotkey::None;
    down_[usage] = event.down;
    sink_.key({.usage = static_cast<uint16_t>(usage), .down = event.down});
    return Hotkey::None;
}

void KeyForwarder::set_active(bool active) {
    if (active_ && !active) release_all();
    active_ = active;
}

void KeyForwarder::release_all() {
    down_.reset();
    sink_.reset();
}
