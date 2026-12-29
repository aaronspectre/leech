# leech

Streams a Windows gaming PC (**host**) to a Linux PC (**leech**) over wired LAN, aiming for the lowest latency and highest quality the hardware allows.

**Status:** early development. The leech side works: video (AV1), sound and keyboard, tested against a stand-in for the host that streams a recorded clip. The real Windows host does not exist yet. The design and milestones are in [SPEC.md](SPEC.md).

> **Security:** there is no encryption and no authentication beyond an IP allowlist, and the control channel injects keystrokes into the host. Use it only on a LAN you trust, and never forward its ports to the internet.

## Hardware

Built for one setup: an AMD GPU on the host (AMF encoding) and an Intel GPU on the leech (VAAPI decoding). Other vendors are not supported.

## Building

Both programs are built on Linux. On Fedora:

```sh
sudo dnf install cmake gcc-c++ pkgconf SDL3-devel libva-devel libdrm-devel \
    mesa-libEGL-devel mesa-libGLES-devel libavcodec-free-devel libavutil-free-devel \
    pipewire-devel mingw64-gcc-c++ mingw64-winpthreads-static

# leech and tests
cmake --preset linux && cmake --build --preset linux && ctest --preset linux

# host.exe, cross-compiled
cmake --preset windows-mingw && cmake --build --preset windows-mingw
```

The results are `build/linux/leech/leech` and `build/windows-mingw/host/host.exe`. The host needs an AMD graphics driver installed on Windows.

To check that the leech can decode in hardware, install `libva-utils` and look for `VAProfileAV1Profile0 : VAEntrypointVLD` in the output of `vainfo`.

## Trying it without a host

```sh
tools/make_test_clips.sh clips          # needs ffmpeg with SVT-AV1
tools/simulate.sh clips/av1_10.ivf      # fullscreen; Ctrl+Alt+Shift+Q quits
```

It beeps once a second, shows latency figures on screen, and prints them along with every key the host would receive. Add `--drop-every 5000` to see it recover from packet loss.

While it runs, every key goes to the host, including Super and Alt+Tab. These stay local, all with Ctrl+Alt+Shift: **Q** quits, **S** shows or hides the statistics on screen, **G** gives the keyboard back to your desktop or takes it again.

## Contributing

Read SPEC.md first; its non-goals are deliberate. Sunshine and Moonlight solve the same problem but are GPL-3.0, so code copied or translated from them cannot be accepted here.

## License

[MIT](LICENSE). The AMF headers in `third_party/amf` are MIT-licensed by AMD.
