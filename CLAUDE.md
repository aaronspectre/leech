# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

leech streams a Windows gaming PC (**host**, AMD, AMF encode) to a Linux PC (**leech**, Intel, VAAPI decode) over wired LAN. `SPEC.md` is the source of truth: read the relevant section before changing a component, and update it when a measurement or check proves it wrong.

**Current state:** M1 and M2 are done, and the leech's half of M4 (clock sync, overlay), M5 and M6 works, all tested against `stub_sender`. `host/` is still a stub and has never been run: running it on Windows is the last open check of M0 and the next step, before M3. HEVC is deferred to M7, so use AV1. Milestones go in order otherwise, each starting only when the previous one's "Done when" criteria pass. Update this paragraph when that changes.

## Commands

Everything is built on Linux; the host is cross-compiled with MinGW-w64.

```sh
cmake --preset linux && cmake --build --preset linux              # leech, stub_sender, tests
ctest --preset linux                                              # all tests
ctest --preset linux -R '^reassembler_test$'                      # one test
cmake --preset windows-mingw && cmake --build --preset windows-mingw   # host.exe
```

Output goes to `build/<preset>/`. There is no linter or formatter configured. System packages are listed in README.md.

To run the leech against a recorded clip:

```sh
tools/make_test_clips.sh clips 60 5                          # once; *.ivf is git-ignored
tools/simulate.sh --headless 8 clips/av1_10.ivf              # hidden display, 8 seconds
tools/simulate.sh --headless 8 clips/av1_10.ivf --drop-every 5000   # with packet loss
```

Use `--headless` for automated checks. Without it, `simulate.sh` takes over the user's screen, keyboard and speakers. `PORT`, `HZ` and `LEECH_ARGS` are environment overrides; set a different `PORT` to run several at once. Take latency numbers from a run that has the machine to itself.

Changes to `common/` must build under both presets, since it is compiled for both targets.

To add a test, create `tests/foo_test.cpp` with a `main()` that uses `CHECK` from `tests/check.h`, and add `leech_test(foo_test)` to `tests/CMakeLists.txt`. Do not use `assert`: the presets build with `NDEBUG`.

These tests use real system components, and are reported as skipped, not failed, where those are missing:

- `render_test_*` checks decoded colours on the GPU.
- `session_keys` and `session_audio` run the whole leech with a real mutter and PipeWire inside `tools/hidden_session/run.sh`, then compare the keys received and the sound recorded. Use that script to try anything else that needs a display or sound card without disturbing the user.

## Architecture

Two programs share one wire protocol, `common/protocol.h`. TCP carries control and input; UDP on the same port number carries video and audio.

- `host/` (Windows only): Desktop Duplication -> GPU colour conversion -> AMF encoder -> UDP. WASAPI loopback -> UDP. TCP -> `SendInput`.
- `leech/` (Linux only): UDP -> reassembly -> libavcodec/VAAPI -> DMA-BUF -> EGL -> swap. UDP -> `AudioBuffer` -> PipeWire. SDL3 keyboard -> `KeyForwarder` -> TCP.
- `common/`: platform-neutral code (protocol, packetizer, reassembler, clock, logging).
- `tools/stub_sender/`: plays the host's part of the protocol with a pre-encoded clip. It cannot encode, so it answers `REQUEST_IDR` by restarting the clip. Its clock is deliberately an hour ahead of the leech's, so any mistake in clock synchronization shows up as absurd latency.

Inside the leech, the network thread (`receiver.cpp`) reassembles and decodes, then publishes to `FrameMailbox`, which holds only the newest frame. The main thread (`main.cpp`) sleeps in `SDL_WaitEvent` until an SDL user event says the mailbox is no longer empty, then draws with `Renderer`. Decoding must happen on the GPU that draws the window, so `Decoder` gets its device path from `Renderer::render_node()`.

Audio packets arrive on the same socket, so the network thread also fills `AudioBuffer`; PipeWire's realtime thread drains it and must never lock, allocate or log. `AudioBuffer` and `KeyForwarder` hold the logic and know nothing of PipeWire or the window, which keeps them unit-testable.

The top-level `CMakeLists.txt` picks `host/` or `leech/` + `tests/` from the target platform.

Changing the layout or meaning of anything on the wire requires bumping `proto::kVersion`; mismatched versions are rejected in `HELLO`.

## Rules that shape the code

From SPEC section 5; these override convenience:

- Frames never leave the GPU: no readbacks, no `av_hwframe_transfer_data`, no software colour conversion.
- Threads block on events: no sleep-polling, no busy-waiting.
- Never queue frames: the newest frame wins at every stage.
- Every pipeline stage is timestamped (T0-T7, SPEC section 10) from the milestone that adds it.
- A new dependency needs a written reason in the commit message.
- Refresh rate, NIC speed, VRR and HDR support are runtime settings, never hard-coded.
- Check AMF property names against `third_party/amf/public/include`, not from memory. Those headers are vendored unmodified.

## Testing the host

The host needs real Windows with an AMD GPU; Wine has neither Desktop Duplication nor AMF, so on Linux it can only be compiled. Say so when a host change has not been run. A process started over SSH is outside the desktop session and Desktop Duplication fails there, so run it through the scheduled task in SPEC section 11.

## Open source constraints

- The project is MIT. Sunshine and Moonlight are the reference implementations but are GPL-3.0: read them for understanding, never copy or translate their code.
- Vendored code keeps its licence file and a README with the source and version.
