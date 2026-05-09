# IQ Capture

A standalone Qt6 tool for **recording and replaying raw IQ baseband data**
from a TCI server (AetherSDR, ExpertSDR2, SunSDR, etc.).

Captures are written as standard interleaved-IQ stereo WAV files (L = I,
R = Q) so they're directly readable by SDR# / HDSDR / GNU Radio / `numpy`
without any conversion.  A sidecar `.json` file alongside each recording
holds the metadata that doesn't fit in the WAV header (centre frequency,
mode, antenna, callsign, timestamp, etc.).

## What this is for

The first reason this exists: feeding offline DSP experiments — wide-band
adaptive noise cancellation, machine-learning models, signal-detection
prototypes — without having to keep a live SDR session open while you
iterate.  Capture once, replay or analyse forever.

It's also a handy "save what I just heard" button for interesting on-air
events that you want to study or share later.

## Features (planned)

- Connect to any TCI WebSocket server — host + port, defaults to AetherSDR's
  `127.0.0.1:40001`
- Pick receiver / channel from the live device list
- Settable record duration (seconds) or free-run until manually stopped
- Stereo-IQ WAV output with sidecar JSON metadata
- Browseable file list of past recordings (filename, duration, freq, size)
- Replay: audio-out scrubbing for a quick listen, or export the file path
  for offline analysis tools

## Build

Requires Qt 6.2+ with the **WebSockets** and **Multimedia** modules,
CMake 3.20+, and a C++17 compiler.

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

On Windows: `.\build.bat` does the configure + build in one shot.

## Why standalone?

Same reasoning as TCI Monitor and ShackLog — a focused single-purpose
tool that stays useful regardless of which logger / SDR / controller is
in front of it.  Once IQ is captured to a file, it's a pure data artefact
detached from any particular live session.

## License

MIT.  See [LICENSE](LICENSE).

73 de G0JKN / W3.
