# openEDMFilter

Dual multimode filter effect plugin running at 2x oversampling. Pairs two 12 to 96 dB/oct filters with tempo-synced LFOs, sidechain-capable envelope followers, step and Euclidean modulators, four multi-bar Auto Sweep slots, and pre/post filter effects.

[Download latest release](https://github.com/alanmarcero/openEDMFilter/releases/latest) | [Install with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest) | [All plugins](https://alanmarcero.com/plugins)

![openEDMFilter](docs/screenshots/preview.png)

## Features and controls

openEDMFilter runs its filter, modulation, effects, and primary limiter stages at 2x oversampling through a linear-phase Kaiser-windowed halfband FIR oversampler followed by a host-rate true-peak guard, reporting 173 samples of latency. It supports mono and stereo main audio with an optional mono or stereo sidechain input bus.

| Section | Controls and behavior |
| --- | --- |
| Dual filters (A and B) | Serial or Parallel routing with A/B Blend (0% to 100%), per-filter Bypass, 8 modes (Low Pass, High Pass, Band Pass, Notch, All Pass, Low Shelf, High Shelf, Bell Cut), slopes of 12, 24, 48, or 96 dB/oct, Cutoff (20 Hz to 20 kHz), Resonance (0% to 100%), Width (0% to 100%), and Filter Inertia for click-free steep-slope sweeps |
| Auto Sweep and clock | Four independent slots (A to D) targeting Filter A, Filter B, Both A+B, or A/B Mirror over 1, 2, 4, 8, 16, 32, or 64 bars in Bar Window, Every Bar, Up & Down, or Bar + Macro modes. Interactive slope graph sets cutoff and resonance curves plus sweep-triggered bitcrush and beat-repeat glitch (start, end, slope, onset). Host clock sync or 40 to 240 BPM internal clock with Host, 2/4, 3/4, 5/4, 6/4, 6/8, 7/8, 9/8, or 12/8 time signatures |
| LFO and envelope followers | Per-filter LFO (Sine, Triangle, Saw Up, Saw Down, Square; 12 synced rates from 1/32 to 8 Bars including triplets; bipolar depth) and envelope follower listening to Main or Sidechain input (source frequency 20 Hz to 20 kHz, attack 0.1 to 200 ms, release 5 to 2000 ms, bipolar depth) |
| Modulation page | Cutoff FM up to audio rate (0.1 Hz to 2 kHz, 5 waveforms, targeting Filter A, Filter B, or Both); per-filter 16-step sequencer and Euclidean modulator (length 1 to 16, pulses 0 to 16, rotation 0 to 15, step rate 0.0625 to 4 beats, bipolar depth, drawable step bars); MIDI modulation (Velocity, Aftertouch, or CC 0-127); stereo channel modes (Linked, Left/Right, Mid/Side) with independent Right/Side modulation depth, phase offset, and cutoff offset (-6 to +6 octaves) |
| Pre/post effects and character | Input gain (-24 to +24 dB), Sub Preserve (20 to 250 Hz), ADAA Drive (Pre or Post) with Analog Drift, anti-aliased BitCrusher (200 Hz to 48 kHz, 1 to 16 bits, Pre or Post, optional Link A to follow Filter A modulation), 8-pole Hilbert Ring Modulator (1 Hz to 5 kHz, mix), and Stereo Spread (-100% to +100%) |
| Output and metering | Dry/Wet mix (0% to 100%), Output gain (-24 to +12 dB), stereo-linked lookahead Limiter with adjustable Ceiling (-24 to 0 dB), input/output peak meters, interactive filter response graph with draggable markers, and a live freezable spectrum analyzer |

Additional editor and session features:

- 96 read-only factory presets and 32 sweep-curve presets organized across seven dance styles (Uplifting, Rolling, Progressive, Psy, Tech, Bass & Breaks, and Classic).
- User presets save, rename, delete, search, and favorite under `~/Documents/Alan Marcero/openEDMFilter/Presets`.
- Undo and redo (Cmd/Ctrl+Z, Shift+Cmd/Ctrl+Z) plus A/B compare slots with copy actions.
- Right-click (or Alt-click) any parameter control to assign MIDI CC 0-127, open the Value submenu, or toggle Lock Param so the parameter stays unchanged across preset loads.
- Resizable editor window with session-saved dimensions and a beat-synced filter indicator.

## Screenshots

Modulation view (routing, FM, stereo channels, step/Euclidean sequencers, and MIDI modulation):

![openEDMFilter Modulation view](assets/native-advanced.png)

## Installation

Recommended: install and keep the plugin updated with [OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest).

Manual install (Windows x64):

1. Download `openEDMFilter-Windows.zip` from the [latest release](https://github.com/alanmarcero/openEDMFilter/releases/latest).
2. Extract the formats you use:
   - VST3: copy `openEDMFilter.vst3` to `C:\Program Files\Common Files\VST3`.
   - LV2: copy `openEDMFilter.lv2` to `C:\Program Files\Common Files\LV2`.
   - Standalone: run `openEDMFilter.exe` from any folder.
3. Rescan plugins in your DAW. Route a sidechain track in your host when setting either filter's envelope follower to Sidechain.

Standard plugin folders on other platforms (when using custom builds):

- macOS VST3: `~/Library/Audio/Plug-Ins/VST3` or `/Library/Audio/Plug-Ins/VST3`
- macOS AU: `~/Library/Audio/Plug-Ins/Components` or `/Library/Audio/Plug-Ins/Components`
- macOS LV2: `~/Library/Audio/Plug-Ins/LV2` or `/Library/Audio/Plug-Ins/LV2`
- Linux VST3 / LV2: `~/.vst3` and `~/.lv2`

## Formats and platforms

`CMakeLists.txt` defines the following JUCE plugin targets:

| Platform | Target formats |
| --- | --- |
| macOS | VST3, AU, LV2, Standalone |
| Windows | VST3, LV2, Standalone |
| Linux | VST3, LV2, Standalone |

Beta status: all plugins in this collection are in beta and may change substantially between releases. Prebuilt GitHub releases currently ship Windows x64 binaries (`openEDMFilter-Windows.zip` with VST3, LV2, and Standalone). Prebuilt macOS and Linux packages are not kept up to date yet; build from source on those platforms if needed.

## Build from source

Requirements: CMake 3.22 or newer, a C++20 compiler, and Git (CMake fetches JUCE 8.0.9 and Catch2 v3.9.1 automatically via `FetchContent`). On Linux, install the standard JUCE X11, ALSA, and FreeType development libraries.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build --output-on-failure
```

On Windows or other multi-config generators, pass `-C Release` to `ctest`:

```bash
ctest --test-dir build -C Release --output-on-failure
```

CMake options: `-DOEF_BUILD_PLUGIN=OFF` builds only the core DSP library and unit tests; `-DOEF_BUILD_TESTS=OFF` skips Catch2 and test targets.

## License

GNU Affero General Public License v3.0 (AGPL-3.0). See [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md). JUCE remains under its own license.
