# AI Vocal Mix — EC Audio

A vocal-focused AU/VST3 effect plugin with a dark, futuristic interface and a local prompt-to-mix assistant.

## Compatibility

- Minimum macOS: **12 Monterey**
- Universal 2: **Intel x86_64 + Apple Silicon arm64**
- Formats: **Audio Unit (AU) and VST3**
- CI build runner: **macos-15-intel**
- C++17 / JUCE 8.0.6

The CI runner builds both architectures from the Intel host. The plugin's deployment target remains macOS 12.0.

## Current implementation

- High-pass filtering, tone shaping, presence and air controls
- Vocal compression
- Reverb and delay
- Output control and bypass
- Prompt-driven local starting-point suggestions
- Parameter state saved with the DAW project

## About the AI assistant

The first version includes an offline prompt interpreter that maps common mix descriptions to safe starting values. It does **not** pretend to be a trained neural mixing model. A provider-backed language model can be added later through a separate control-side adapter; audio processing will remain local and real-time safe.

## Build locally

Install Xcode Command Line Tools and CMake 3.22+.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

CMake downloads JUCE 8.0.6 automatically. On macOS it configures Universal 2 and macOS 12.0 by default.

## GitHub Actions

Push to `main` or run **Actions → Build macOS Universal → Run workflow**. Successful builds publish an artifact containing AU and VST3 bundles.

## Notes

- Unsigned development builds may require the user to approve loading them in macOS / the DAW.
- Distribution outside development requires code signing and notarization.
- Plugin validation and listening tests are still required in a real DAW before release.

© EC Audio
