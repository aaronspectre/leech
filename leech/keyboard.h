// Decides which key events go to the host. See SPEC.md section 9.5.
#pragma once

#include <SDL3/SDL_events.h>

#include <bitset>
#include <functional>

#include "common/protocol.h"

enum class Hotkey { None, Quit, ToggleStats, ToggleGrab };

class KeyForwarder {
public:
    struct Sink {
        std::function<void(const proto::Key&)> key;
        std::function<void()> reset;  // the host must release every key
    };

    explicit KeyForwarder(Sink sink) : sink_(std::move(sink)) {}

    // Forwards a key event, unless it completes a local hotkey, which is returned.
    Hotkey handle(const SDL_KeyboardEvent& event);

    // While inactive, only hotkeys are looked at. Starts active.
    void set_active(bool active);
    bool active() const { return active_; }

    // Call when the window loses the keyboard.
    void release_all();

private:
    // Usages 0x00-0xE7 are the whole keyboard page. SDL numbers other keys,
    // such as media keys it knows by other means, above that.
    static constexpr size_t kUsages = 0xE8;

    Sink sink_;
    bool active_ = true;
    std::bitset<kUsages> down_;  // as the host knows it
};
