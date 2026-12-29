# LAN Game Streaming Tool - SPEC

Open-source (MIT), single-user tool. It streams a Windows gaming PC (**host**) to a Linux PC (**leech**) over wired LAN at the lowest latency and highest quality the hardware allows, and does nothing else.

This file is the source of truth for the implementation. Work through the milestones in section 12 in order. Each has acceptance criteria; do not start the next one until they pass.

---

## 1. Fixed facts

| | Host | Leech |
|---|---|---|
| OS | Windows 10/11 | Fedora Linux 44 Workstation (GNOME, Wayland) |
| GPU | AMD Radeon RX 9070 XT (encode via AMF) | Intel Core Ultra 7 265K integrated graphics (decode via VAAPI) |
| Other | - | ASUS PRIME Z890-P WIFI, 32 GB RAM |
| Display | 27", 2560x1440 | 27", 2560x1440 |
| Network | Wired Ethernet, same LAN | Wired Ethernet, same LAN |
| Input | Receives injected keys | Keyboard only, no gamepad |

Not known yet, so these must be runtime settings and never hard-coded: monitor refresh rate (stream FPS), NIC speed (1 or 2.5 GbE), VRR support, HDR support.

## 2. Goals and non-goals

**Goals, in priority order**

1. Lowest end-to-end latency.
2. Smooth frame pacing (no stutter, no queued frames).
3. Highest image quality the hardware allows.
4. Minimal resource use on both machines.

**Non-goals (do not build these)**

- GUI, settings screens, tray icons, installers, auto-update.
- Discovery, pairing, accounts, relay, NAT traversal, internet use.
- Encryption or authentication beyond the single-IP allowlist in section 7.
- Multiple clients, multiple monitors, resolution scaling.
- Gamepad, clipboard, file transfer, microphone, recording.
- Forward error correction or retransmission of video.
- HDR (the pipeline is SDR BT.709; keep 10-bit so HDR is possible later).

## 3. Architecture

```
HOST (Windows)                                   LEECH (Linux)

DXGI Desktop Duplication                         UDP receive
  -> GPU copy to pooled D3D11 texture              -> frame reassembly
  -> GPU colour conversion BGRA -> P010/NV12       -> libavcodec + VAAPI decode
  -> AMF encoder (AV1 or HEVC)                     -> DMA-BUF (no copy)
  -> packetize                                     -> EGL import, YUV->RGB shader
  -> UDP send  ================================>   -> present immediately

WASAPI loopback -> raw PCM -> UDP  ============>   ring buffer -> PipeWire

SendInput  <=================  TCP control  <====  SDL3 keyboard events
```

One TCP connection carries control and input. One UDP port carries video and audio.

## 4. Decisions already made

Treat these as settled. Change one only if a measurement from section 10 says so, and record the numbers.

| Area | Decision | Reason |
|---|---|---|
| Language | C++20 on both sides, CMake | D3D11, AMF, FFmpeg, SDL3 are native C/C++; one shared protocol header |
| Capture | DXGI Desktop Duplication | Low latency, frames arrive as D3D11 textures |
| Encoder API | AMF SDK called directly, no FFmpeg on the host | One less layer, full control of encoder settings |
| Codec | AV1; HEVC deferred to M7 | The leech cannot decode HEVC with Fedora's packages (section 14). M7 compares the two by measured latency |
| Pixel format | 4:2:0, 10-bit (8-bit selectable) | AMD hardware encoding has no 4:4:4 mode as far as is known |
| Resolution | Native 2560x1440, no scaling | Both monitors match |
| Rate control | CBR, 150 Mbps default | Bandwidth is free on LAN; sweep in M7 |
| Latency settings | Low-latency usage, no B-frames, no periodic keyframes | Each adds delay or bitrate spikes |
| Video transport | Raw UDP, no FEC | Wired LAN loss is near zero; request a keyframe on loss |
| Input transport | TCP with `TCP_NODELAY` | A lost key-up means a stuck key |
| Audio | Raw PCM, no codec | About 1.5 Mbps, lossless, zero codec delay |
| Input injection | `SendInput` with scancodes | No driver needed |
| Decode | libavcodec with VAAPI hwaccel | Rewriting it means writing a bitstream parser for no gain |
| Leech window | SDL3 first; raw Wayland only for direct scanout (M8) | SDL3 gets it working; raw Wayland is needed for scanout anyway |
| Audio I/O | WASAPI (host), PipeWire `pw_stream` (leech) | Native APIs, no wrapper libraries |
| Networking | Raw sockets | No networking library |

Reference implementations to consult when stuck: **Sunshine** (host) and **Moonlight** (client). They solve the same problem with the same APIs. Both are GPL-3.0 and this project is MIT: read them to understand an approach, never copy or translate their code.

## 5. Engineering rules

1. **Frames never leave the GPU.** On the host, a frame is in system RAM only once it is a compressed bitstream. On the leech, it is never in system RAM after decode. No readbacks, no `av_hwframe_transfer_data`, no software colour conversion.
2. **Threads block on events.** No sleep-polling loops and no busy-waiting. Use blocking calls, event handles, `eventfd`, condition variables.
3. **Never queue frames.** If a newer frame exists, the older one is not shown. Latest frame wins at every stage.
4. **Every stage is timestamped** from the first milestone that contains it (section 10).
5. **No new dependencies** beyond those listed here without a written reason in the commit message.
6. **Verify API names against the vendored headers and docs, not from memory.** Section 14 lists what is unverified.
7. **Handle device loss.** Desktop Duplication, the encoder and the decoder can all be lost at runtime; recover without restarting the process.
8. Keep platform-neutral code in `common/` and compile it for both targets.

## 6. Repository layout and build

```
/SPEC.md
/CMakeLists.txt
/CMakePresets.json          linux, windows-mingw
/cmake/mingw-w64.cmake      toolchain file
/common/                    protocol.h, packetizer, reassembler, clock, logging
/host/                      Windows only: capture, convert, encode, send, input, audio
/leech/                     Linux only: receive, decode, render, input, audio
/tools/stub_sender/         Linux: streams a pre-encoded file over the protocol
/tests/                     unit tests for common/
/third_party/amf/           vendored AMF headers (amf/public/include)
/third_party/ffmpeg/        build script for the minimal static FFmpeg (M8)
```

**Build machine:** everything is built on the Fedora leech.

- `linux` preset: native GCC or Clang. Builds `leech`, `stub_sender`, `tests`.
- `windows-mingw` preset: MinGW-w64 cross-compiler (Fedora package is probably `mingw64-gcc-c++`). Builds `host.exe`. Link statically (`-static`, static libstdc++ and winpthreads) so the result is one self-contained exe.
- AMF: vendor only the public headers from `GPUOpen-LibrariesAndSDKs/AMF`. Load the runtime the way FFmpeg does: `LoadLibraryW` on the AMF runtime DLL (installed with the AMD driver) and `GetProcAddress` for the init function. Both names are macros in `core/Factory.h`. Do not compile AMF's `public/common` helpers.
- Keep CMake toolchain-agnostic so the host can be built with MSVC on Windows if MinGW hits a wall.

**Leech dependencies (system packages for M0-M7):** SDL3, libva, libdrm, EGL/GLES3 (Mesa), PipeWire, FFmpeg dev packages (libavcodec, libavutil). Exact Fedora package names: check with `dnf`.

**The host cannot run on Linux.** Wine has no Desktop Duplication or AMF. Host code is compiled on Linux and tested only on the real Windows machine (section 11).

## 7. Protocol

All integers little-endian. Structs packed. Version the protocol with a single `u16` in HELLO and reject mismatches.

**Ports:** one number, default `47800`, used for both TCP (control) and UDP (media).

**Access control:** the host is started with `--leech-ip <addr>` and ignores TCP connections and UDP packets from any other address. There is no encryption. These ports must never be forwarded to the internet, because the control channel injects keystrokes.

### 7.1 Control channel (TCP, `TCP_NODELAY`)

Framing: `u8 type`, `u16 length`, then `length` bytes of payload.

| Type | Direction | Payload |
|---|---|---|
| `HELLO` | leech -> host | protocol version, codec (av1/hevc), bit depth (8/10), fps (0 = display refresh), bitrate in kbps, leech UDP port |
| `HELLO_ACK` | host -> leech | accepted codec, bit depth, width, height, fps, colour matrix and range, audio sample rate, channels, sample format |
| `KEY` | leech -> host | `u16` USB HID usage (page 0x07), `u8` down |
| `KEY_RESET` | leech -> host | none; host releases every key it holds down |
| `REQUEST_IDR` | leech -> host | none |
| `PING` | leech -> host | `u64` leech monotonic time in microseconds |
| `PONG` | host -> leech | echoed leech time, `u64` host monotonic time in microseconds |
| `BYE` | either | none |

Rules:

- All stream settings come from the leech in `HELLO`. The host is the authority and replies with what it actually set up.
- One leech at a time. A new connection replaces the old one.
- On TCP disconnect or `BYE`, the host stops streaming and releases all held keys.
- The leech sends `PING` once per second. Clock offset is taken from the sample with the lowest round-trip time among the last 8: `offset = host_time - (leech_send_time + rtt / 2)`. Older samples do not count because the clocks drift apart, by up to 0.1 ms per second.
- If nothing arrives from the host for 5 seconds, the leech ends the session. A host that lost power never closes the connection.

### 7.2 Media packets (UDP)

Header, 24 bytes, followed by up to 1400 bytes of payload:

```c
struct MediaHeader {
    uint8_t  stream;          // 1 = video, 2 = audio
    uint8_t  flags;           // bit 0: keyframe
    uint16_t packet_index;    // 0 .. packet_count - 1
    uint16_t packet_count;    // packets in this frame (audio: 1)
    uint16_t payload_len;
    uint32_t frame_id;        // +1 per video frame / per audio packet
    uint32_t host_latency_us; // capture -> handed to the socket (video only)
    uint64_t capture_ts_us;   // host monotonic clock at capture
};
```

Video rules:

- One encoded frame = one `frame_id`, split into `packet_count` packets, sent back to back. Every packet except the last carries exactly 1400 payload bytes.
- The leech reassembles by `frame_id`. A frame is complete when all packets have arrived.
- If a frame with a higher `frame_id` completes while an older one is still incomplete, the older one is lost: discard it, send `REQUEST_IDR`, and decode nothing until a keyframe arrives. Keep showing the last good frame.
- While no keyframe arrives, `REQUEST_IDR` is repeated every 100 ms, because the keyframe can be lost too.
- Duplicate and stale packets are dropped silently.

Audio rules:

- Raw PCM, 48 kHz, interleaved stereo, signed 16-bit, 5 ms (240 sample frames) per packet. A wider format would not fit in one packet, so the host converts from the 32-bit float that WASAPI delivers. `HELLO_ACK` says whether there is audio at all.
- A lost audio packet is replaced with silence. No retransmission.

## 8. Host (Windows)

**Command line:** `host.exe --leech-ip <addr> [--port 47800] [--monitor 0] [--log <path>]`. No config files.

### 8.1 Threads

1. **Capture + encode submit:** blocks in `AcquireNextFrame`.
2. **Encoder output + send:** blocks on encoder output (use the AMF query-timeout property instead of sleep-polling), packetizes, sends.
3. **Control:** blocks on TCP receive, injects input, handles `REQUEST_IDR` and `PING`.
4. **Audio:** blocks on the WASAPI event, sends PCM.

### 8.2 Capture

- Create the D3D11 device on the adapter that owns the target output (the 9070 XT). Desktop Duplication requires this, and it lets the encoder share the device.
- Use `IDXGIOutput5::DuplicateOutput1` with the supported format list; fall back to `DuplicateOutput`.
- A duplicated frame must be released before the next acquire, so copy it GPU-side (`CopyResource`) into a small texture pool and release immediately. This GPU copy is allowed; a CPU readback is not.
- The capture loop is driven by `AcquireNextFrame`. When the desktop has not changed, encode nothing and send nothing.
- Cap the rate at the negotiated FPS.
- On `DXGI_ERROR_ACCESS_LOST` (mode change, fullscreen switch, lock screen, UAC secure desktop): recreate the duplication and force a keyframe. On device removed: recreate the device, duplication, converter and encoder.
- The mouse cursor is not part of duplicated frames. Ignore it in M3-M7 (keyboard-only use). Compositing it belongs to the optional mouse work in M8.

### 8.3 Colour conversion

- BGRA -> P010 (10-bit) or NV12 (8-bit) on the GPU, using the AMF video converter component or a D3D11 video processor.
- BT.709. Signal the matrix and range in the bitstream and repeat them in `HELLO_ACK` so the leech shader matches exactly.

### 8.4 Encoder (AMF, AV1 and HEVC)

Initialise AMF on the same D3D11 device and feed it D3D11 surfaces directly. Settings, in words (take the exact property names from `components/VideoEncoderAV1.h` and `components/VideoEncoderHEVC.h`):

| Setting | Value |
|---|---|
| Usage | Low latency (try ultra-low-latency and low-latency-high-quality in M7) |
| Rate control | CBR, target = peak = negotiated bitrate |
| VBV buffer | About one frame (bitrate / fps) |
| GOP | Infinite; keyframes only on demand |
| B-frames | 0 |
| Quality preset | Quality |
| Pre-analysis | Off (measure in M7; it may add latency) |
| Filler data | Off |
| Bit depth | 10 or 8 as negotiated |

- Force a keyframe on the next submitted surface after `REQUEST_IDR`, after a new `HELLO`, and after any capture or device recovery.
- AV1 and HEVC share one code path behind a small interface so the codec is a runtime switch. Only AV1 is implemented until M7.

### 8.5 Sending

- Split each encoded frame into packets of at most 1400 payload bytes and send them back to back on one UDP socket.
- Large send buffer (`SO_SNDBUF`, several MB).

### 8.6 Keyboard injection

- Map USB HID usage -> Windows scancode (set 1) plus the extended-key flag with a static table.
- Inject with `SendInput`, `KEYEVENTF_SCANCODE` (and `KEYEVENTF_EXTENDEDKEY`, `KEYEVENTF_KEYUP` as needed).
- Track which keys are down. Release all of them on `KEY_RESET`, on disconnect, and on exit.
- Injection into elevated windows only works if `host.exe` itself runs elevated; the scheduled task in section 11 handles that.

### 8.7 Audio

- WASAPI shared-mode loopback on the default render device, event-driven, 48 kHz stereo.
- Send 5 ms packets as raw PCM.
- Loopback delivers nothing while the system is silent. Send nothing in that case; the leech fills silence.
- Follow default-device changes.

### 8.8 Process setup

- Raise process priority (`HIGH_PRIORITY_CLASS`) and GPU scheduling priority so encoding is not starved when a game holds the GPU at 99%.
- `timeBeginPeriod(1)` for the lifetime of the process.

## 9. Leech (Linux)

**Command line:** `leech --host <addr> [--port 47800] [--codec av1|hevc] [--bit-depth 10|8] [--fps 0] [--bitrate-mbps 150] [--stats]`. No config files.

### 9.1 Threads

1. **Network + decode:** blocks on UDP receive, reassembles, decodes, publishes the newest decoded frame, wakes the render thread.
2. **Main / render:** SDL3 events, keyboard forwarding, DMA-BUF import, draw, swap. Wakes on a new frame or an input event, never on a timer.
3. **Audio:** PipeWire process callback pulling from a lock-free ring buffer.
4. **Control:** TCP receive (`HELLO_ACK`, `PONG`).

### 9.2 Receive

- Large receive buffer (`SO_RCVBUF`, several MB; needs `net.core.rmem_max` raised, see section 13).
- Reassembly as in section 7.2. Keep state for at most a few frames.

### 9.3 Decode

- libavcodec with a VAAPI hardware device on the Intel render node.
- Low-delay flags, one thread, `get_format` returning the VAAPI pixel format only. If hardware decode is unavailable, exit with a clear error; there is no software fallback.
- Each complete frame is passed as one packet. No parser and no libavformat.
- Map the decoded surface to DRM PRIME (`av_hwframe_map`) to obtain DMA-BUF file descriptors. No copy.

### 9.4 Render

- SDL3 fullscreen window on Wayland with an EGL / GLES3 context.
- Import each DMA-BUF plane as an EGLImage (`EGL_EXT_image_dma_buf_import`, with the modifiers extension) and bind as textures: R8 + GR88 for NV12, R16 + GR1616 for P010.
- Fragment shader converts YUV to RGB using the matrix and range from `HELLO_ACK`.
- Swap interval 0. On Wayland this behaves as a mailbox: the latest frame is shown at the next refresh and frames never queue.
- If several frames are decoded between two swaps, draw only the newest.
- Stats overlay (toggle with the hotkey below): a tiny built-in bitmap font, drawn into a small texture once a second and shown as one quad. No text library.

### 9.5 Keyboard

- `SDL_SetWindowKeyboardGrab` so system shortcuts (Super, Alt+Tab) reach the host. GNOME asks for permission once.
- SDL scancodes are already USB HID usages; send them unchanged in `KEY`. Ignore key-repeat events (the host generates its own repeats from a held key only if needed; do not forward repeats).
- Send `KEY_RESET` on focus loss and when the grab is released.
- Local hotkeys, never forwarded: `Ctrl+Alt+Shift+Q` quit, `Ctrl+Alt+Shift+S` stats overlay, `Ctrl+Alt+Shift+G` toggle grab. While the grab is off, no keys are forwarded.

### 9.6 Audio

- PipeWire `pw_stream`, 48 kHz stereo, small quantum.
- Ring buffer target of 15 ms, more if the audio graph runs with a large quantum. The two machines' audio clocks drift, so the leech steers PipeWire's adaptive resampler (`pw_stream_set_rate`) by the buffer level.

## 10. Instrumentation

Built in from the first milestone that contains each stage. This is how every tuning decision gets made.

Per-frame timestamps, all in microseconds on a monotonic clock:

| Point | Machine |
|---|---|
| T0 frame acquired from Desktop Duplication | host |
| T1 colour conversion done / submitted to encoder | host |
| T2 encoded bitstream received from encoder | host |
| T3 last packet handed to the socket | host |
| T4 first packet received | leech |
| T5 last packet received | leech |
| T6 decoded frame available | leech |
| T7 buffer swap returned | leech |

- T0 travels in `capture_ts_us`; `T3 - T0` travels in `host_latency_us`. The host logs T0-T3 itself.
- The leech converts host time with the `PING`/`PONG` offset and reports these stages, which add up to the total: host (T0 until the first packet is sent), network (until T4), reassembly (until T5, so it includes the time the host takes to send the rest), decode (until T6), render (until T7).
- Output: one stats line per second on stdout (p50, p99, max, frames, lost frames, IDR requests, bitrate) and the same numbers in the overlay. `--stats` turns on the stdout line and starts with the overlay shown.
- Targets to start from (replace with measured numbers): host capture-to-socket under 6 ms, leech first-packet-to-decoded under 5 ms, decoded-to-swap under 2 ms.
- Glass-to-glass check: show a millisecond counter on the host and photograph both monitors side by side with a fast shutter.

## 11. Development loop

**On Linux only (no Windows needed):** `common/`, the unit tests, the whole leech, and `stub_sender`.

- `tools/make_test_clips.sh` makes the clips and `tools/simulate.sh` runs `stub_sender` and the leech together.
- `stub_sender` reads a pre-encoded AV1 clip (IVF container, trivial to parse) or HEVC clip (Annex B) and streams it over the real protocol at a fixed frame rate, including the control handshake.
- Make test clips at 2560x1440 with no frame reordering and a single keyframe at the start, using the system `ffmpeg` (the Intel iGPU can hardware-encode AV1, or use a software encoder).

**Host testing on the real Windows machine**, driven from Linux:

One-time setup by the user on Windows:

1. Enable the OpenSSH Server feature and allow key-based login from the leech.
2. Add an inbound Windows Firewall rule for the stream port (TCP and UDP), limited to the leech's IP.
3. Create a scheduled task that runs `host.exe` elevated in the logged-in desktop session (interactive only, highest privileges).

Then each iteration is: cross-compile, `scp` the exe, start and stop the scheduled task over `ssh` (`schtasks /Run`, `schtasks /End`), read the log file over `ssh`.

The scheduled task matters: a process started directly from an SSH session is not in the interactive desktop session and Desktop Duplication fails there.

**First check on the leech before anything else:** run `vainfo` and confirm that an AV1 Profile 0 decode entrypoint is listed. HEVC Main10 is needed only from M7 on; section 14 lists what it takes.

## 12. Milestones

**Order change, 2026-12-29:** no Windows machine is available for now, so M1, M2 and the leech's half of M4, M5 and M6 go ahead against `stub_sender`. The check this leaves open must pass before M3 starts:

- M0: `host.exe` runs on the Windows machine and prints the AMF runtime version.

M4, M5 and M6 are complete only once their host half exists and their own criteria pass.

**HEVC deferred, 2026-12-29:** M0 to M6 need AV1 only. HEVC comes in at M7, for the comparison there. The leech and `stub_sender` already have untested HEVC support, and the protocol keeps its codec field.

**M0 - Skeleton and toolchains**
- Repo layout, CMake presets, MinGW toolchain file, vendored AMF headers.
- Done when: `linux` preset builds a hello-world `leech`; `windows-mingw` preset builds a hello-world `host.exe` that runs on the Windows machine; `vainfo` check from section 11 passes.

**M1 - Common code**
- `protocol.h`, packetizer, reassembler, monotonic clock, logging, control-message framing.
- Done when: unit tests pass for in-order delivery, reordering, duplicates, a lost packet, a lost whole frame, and `frame_id` wrap.

**M2 - Leech video against the stub**
- `stub_sender`, UDP receive, VAAPI decode, DMA-BUF import, EGL render, fullscreen, per-second stats line (T4-T7).
- Done when: 1440p AV1 clips, 8-bit and 10-bit, play at their frame rate with correct colours; killing packets in the stub triggers `REQUEST_IDR` and recovery; code review confirms no CPU copy of frame data.

**M3 - Host capture and encode to file**
- Desktop Duplication, GPU copy, GPU colour conversion, AMF AV1, output written to an IVF file, T0-T2 logged.
- Done when: the recorded file plays correctly on the leech through `stub_sender`; access-lost recovery survives a resolution change and a UAC prompt; no CPU readback.

**M4 - End-to-end video**
- Control channel, `HELLO` negotiation, UDP sending, keyframe on demand, clock sync, full T0-T7 stats, stats overlay.
- Done when: the Windows desktop and a running game are visible on the leech at native resolution and negotiated FPS for 30 minutes without a stall; the stats show every stage.

**M5 - Keyboard**
- Grab, `KEY` / `KEY_RESET`, HID -> scancode table, `SendInput`, release-all handling, local hotkeys.
- Done when: every key on the keyboard arrives correctly, including modifiers, arrows, numpad and the Windows key; pulling the network cable or killing the leech leaves no key stuck on the host.

**M6 - Audio**
- WASAPI loopback, PCM packets, ring buffer, PipeWire output, drift correction.
- Done when: audio plays for 30 minutes with no growing delay, no crackle, and stays in sync with video.

**M7 - Tuning (measure, then decide)**
- Work through section 13 and record before / after numbers for each item in `TUNING.md`.
- Done when: default settings in the code are the measured best for this hardware.

**M8 - Optional, only if measurements justify it**
- Raw Wayland client with direct scanout: attach the decoded DMA-BUF as a `wl_buffer` (linux-dmabuf) on the fullscreen surface, presentation-time feedback for a true T7, tearing-control if the compositor offers it, keyboard-shortcuts-inhibit. Replaces SDL3 and the render pass.
- Minimal static FFmpeg: `--disable-everything`, only libavcodec + libavutil, AV1 and HEVC decoders with their VAAPI hwaccels, libdrm enabled. Removes the dependency on distro codec packaging.
- Mouse: relative motion and buttons over the control channel, cursor composited on the host.

## 13. Tuning checklist (M7)

- Bitrate sweep: 100, 150, 200, 250, 300 Mbps. Pick the lowest where the image is visually transparent; more only adds send time.
- AV1 vs HEVC: compare encode + decode latency at the chosen bitrate. First get HEVC decoding on the leech (section 14), check it with `stub_sender`, and add HEVC to the host encoder.
- 10-bit vs 8-bit: compare latency and visible banding.
- AMF usage modes and pre-analysis: latency vs quality.
- Stream FPS = monitor refresh rate.
- Game FPS capped at the stream FPS on the host, so the GPU keeps headroom for the encoder.
- Host process and GPU priority: confirm stutter under 99% GPU load is gone.
- VRR on the leech (GNOME display settings) if the monitor supports it.
- Socket buffers; raise `net.core.rmem_max` on the leech.
- Batch syscalls: UDP segmentation offload on Windows send, `recvmmsg` / UDP GRO on Linux receive.

## 14. Unverified assumptions - check before relying on them

- How the driver behaves with the chosen AMF property values. The names themselves are in the vendored v1.5.3 headers.
- That AMF hardware encoding is still 4:2:0 only on this driver. If 4:4:4 encode exists, raise it with the user; the Intel decoder supports HEVC 4:4:4.
- AMF bitrate ceiling for AV1 and HEVC at 1440p on this card.
- WASAPI loopback in event-driven mode on the installed Windows version.
- GNOME Shell's permission prompt for the keyboard grab. Mutter alone honours the grab for Super and Alt+Tab, and does not block at swap interval 0.
- The exact API for raising GPU scheduling priority.

**Checked on the leech, 2026-12-29:**

- The stock `libva-intel-media-driver` 26.3.5 lists AV1 Profile 0 decode but no HEVC profile at all. HEVC needs `intel-media-driver` from RPM Fusion.
- Fedora's `libavcodec-free` 8.1.4 has the native `av1` decoder that VAAPI hooks into, but is built without the `hevc` decoder. HEVC on the leech therefore also needs an FFmpeg build that has it (RPM Fusion's, or the minimal static one from M8).
- The AMF v1.5.3 headers used by the host (`core/Factory.h`, `components/VideoEncoderAV1.h`, `components/VideoEncoderHEVC.h`, `components/VideoConverter.h`) compile with MinGW-w64 GCC 16. They emit `-Woverloaded-virtual` warnings, so they are included as `SYSTEM`.
- The leech NIC is a 2.5 GbE Realtek RTL8125.

## 15. Known limitations (accepted)

- No 4:4:4 chroma: small coloured text is slightly softer than local.
- Some anti-cheat systems ignore or flag injected input.
- No mouse and no visible cursor until the optional M8 work.
- SDR only.
- No encryption: trusted wired LAN only.
