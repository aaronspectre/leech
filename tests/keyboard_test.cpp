#include "leech/keyboard.h"

#include <string>
#include <utility>
#include <vector>

#include "check.h"

namespace {

struct Fixture {
    std::vector<std::string> sent;
    KeyForwarder keys{{.key = [this](const proto::Key& key) {
                           sent.push_back((key.down ? "+" : "-") + std::to_string(uint16_t{key.usage}));
                       },
                       .reset = [this] { sent.push_back("reset"); }}};

    Hotkey event(SDL_Scancode code, bool down, SDL_Keymod mod = SDL_KMOD_NONE, bool repeat = false) {
        SDL_KeyboardEvent e{};
        e.scancode = code;
        e.down = down;
        e.mod = mod;
        e.repeat = repeat;
        return keys.handle(e);
    }
    std::vector<std::string> take() { return std::exchange(sent, {}); }
};

using Sent = std::vector<std::string>;
constexpr SDL_Keymod kChord = SDL_KMOD_LCTRL | SDL_KMOD_LALT | SDL_KMOD_RSHIFT;

void forwards_usages_unchanged() {
    Fixture f;
    f.event(SDL_SCANCODE_A, true);
    f.event(SDL_SCANCODE_A, true, SDL_KMOD_NONE, true);  // repeat
    f.event(SDL_SCANCODE_A, false);
    f.event(SDL_SCANCODE_LGUI, true);
    f.event(SDL_SCANCODE_LGUI, false);
    f.event(SDL_SCANCODE_RGUI, true);
    CHECK((f.take() == Sent{"+4", "-4", "+227", "-227", "+231"}));
}

void ignores_keys_outside_the_hid_page() {
    Fixture f;
    f.event(SDL_SCANCODE_UNKNOWN, true);
    f.event(SDL_SCANCODE_MEDIA_PLAY, true);
    f.event(SDL_SCANCODE_MEDIA_PLAY, false);
    CHECK(f.take().empty());
}

void hotkeys_are_not_forwarded() {
    Fixture f;
    CHECK(f.event(SDL_SCANCODE_S, true, kChord) == Hotkey::ToggleStats);
    CHECK(f.event(SDL_SCANCODE_S, true, kChord, true) == Hotkey::None);  // held: once only
    CHECK(f.event(SDL_SCANCODE_S, false, kChord) == Hotkey::None);
    CHECK(f.event(SDL_SCANCODE_Q, true, kChord) == Hotkey::Quit);
    CHECK(f.event(SDL_SCANCODE_G, true, kChord) == Hotkey::ToggleGrab);
    CHECK(f.take().empty());
    // Not the full chord.
    CHECK(f.event(SDL_SCANCODE_Q, true, SDL_KMOD_LCTRL | SDL_KMOD_LALT) == Hotkey::None);
    CHECK((f.take() == Sent{"+20"}));
}

void releasing_the_grab_releases_keys() {
    Fixture f;
    f.event(SDL_SCANCODE_LCTRL, true);
    f.keys.set_active(false);
    f.event(SDL_SCANCODE_LCTRL, false);  // the host already released it
    f.event(SDL_SCANCODE_A, true);
    CHECK((f.take() == Sent{"+224", "reset"}));
    CHECK(f.event(SDL_SCANCODE_G, true, kChord) == Hotkey::ToggleGrab);  // the way back

    f.keys.set_active(true);
    f.event(SDL_SCANCODE_A, false);  // pressed while the grab was off
    f.event(SDL_SCANCODE_A, true);
    CHECK((f.take() == Sent{"+4"}));
}

void focus_loss_releases_keys() {
    Fixture f;
    f.event(SDL_SCANCODE_W, true);
    f.keys.release_all();
    f.event(SDL_SCANCODE_W, false);
    f.event(SDL_SCANCODE_W, true);
    CHECK((f.take() == Sent{"+26", "reset", "+26"}));
}

}  // namespace

int main() {
    forwards_usages_unchanged();
    ignores_keys_outside_the_hid_page();
    hotkeys_are_not_forwarded();
    releasing_the_grab_releases_keys();
    focus_loss_releases_keys();
}
