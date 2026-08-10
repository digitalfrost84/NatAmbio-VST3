# NatAmbio VST3

NatAmbio VST3 is an independent, cross-platform VST3 adaptation of the NAE
(Natural Ambience Extraction) and XTC (crosstalk cancellation) DSP described and
implemented by Raul Fernández Ortega in
[NatAmbio](https://github.com/raul-fernandez-ortega/natambio).

<img src="Assets/Screenshots/natambio-vst3.png" alt="NatAmbio editor in its default collapsed view" width="480">

NatAmbio opens in this compact sound-control view. The centre chevron opens the
optional technical view with [the NAE PCA field](docs/VISUALIZATION.md), Output
Trim, Bypass, and live system readouts.

## What is included

- A JUCE-free stereo DSP core implementing NAE followed by XTC.
- A JUCE 8 VST3 wrapper for Windows, macOS, and Linux.
- Fixed and irregular callback-size tests.
- Source-derived parity tests and a separately compiled upstream oracle.
- Host-level VST3 render, latency, bypass, state, and automation tests.
- A compact plug-in interface with optional live level and NAE/PCA telemetry.
- An [NAE PCA field and XTC display](docs/VISUALIZATION.md) that separates measured
  audio telemetry from configured geometry.
- Optional Windows shared telemetry for split processor/editor instances.

## DSP provenance

The authoritative explanation and source of the algorithms is the upstream
[NatAmbio repository](https://github.com/raul-fernandez-ortega/natambio).
This port is pinned to commit
[`6723da8807807aacc71b5d60610dc4f6b808a120`](https://github.com/raul-fernandez-ortega/natambio/commit/6723da8807807aacc71b5d60610dc4f6b808a120).

- NAE source: [src/nae.cpp](https://github.com/raul-fernandez-ortega/natambio/blob/6723da8807807aacc71b5d60610dc4f6b808a120/src/nae.cpp)
- XTC source: [lib/xtc.c](https://github.com/raul-fernandez-ortega/natambio/blob/6723da8807807aacc71b5d60610dc4f6b808a120/lib/xtc.c)
- XTC DSP helpers: [lib/dsp.c](https://github.com/raul-fernandez-ortega/natambio/blob/6723da8807807aacc71b5d60610dc4f6b808a120/lib/dsp.c)
- Binaural cue model: [lib/binaural_cues.c](https://github.com/raul-fernandez-ortega/natambio/blob/6723da8807807aacc71b5d60610dc4f6b808a120/lib/binaural_cues.c)

The XTC implementation follows the corrected upstream double-precision and
oversampled minimum-phase design at the pinned revision. Bass Rolloff is a
NatAmbio VST3 extension. At its default 200 Hz setting, crosstalk cancellation
is progressively reduced below 200 Hz at 6 dB per octave, matching the original
NatAmbio low-frequency behavior.

## Factory settings and tuning

The factory settings provide a restrained, tonally neutral starting point for a
conventional 60-degree stereo triangle. For a dedicated
[Ambiophonics/PanAmbio](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/README.md#1-a-specific-loudspeaker-arrangement)
setup, bring the two speakers closer together than normal stereo—roughly 40
degrees between them is a useful starting point. Then set **AZIMUTH** to the
angle from straight ahead to either speaker (20 degrees for that 40-degree
example). XTC ILD Gain controls the central tradeoff between spatial widening
and tonal neutrality.

The [NatAmbio tuning guide](docs/TUNING.md) explains the controls, factory
values, and recommended adjustment order.

## Verification

Verification covers two release goals:

- **DSP fidelity:** with identical settings, NAE and XTC remain measurably
  aligned with the pinned upstream implementation.
- **Plug-in correctness:** the VST3 behaves safely and consistently across host
  block sizes, automation, state changes, bypass, reset, and supported
  platforms.

The main suite tests the DSP core and VST3 wrapper across signal, block-size,
state, automation, and lifecycle cases. A separately compiled Linux oracle
performs strict differential comparisons against the pinned upstream NAE/XTC
sources.

See [docs/TESTING.md](docs/TESTING.md) for the complete test inventory, exact
commands, supported platforms, sanitizer coverage, Steinberg checks, and
real-host validation.

```sh
cmake --preset core
cmake --build --preset core
ctest --preset core
```

## Install

The 2026.8.10 release provides Windows x64, Linux x86_64, and universal macOS
arm64/x86_64 archives. Download
the appropriate archive from the
[GitHub Releases page](https://github.com/digitalfrost84/NatAmbio-VST3/releases),
extract it, and copy the complete `NatAmbio.vst3` bundle to a VST3 plug-in
folder:

- Windows (current user): `%LOCALAPPDATA%\Programs\Common\VST3`
- Windows (all users): `C:\Program Files\Common Files\VST3`
- Linux (current user): `~/.vst3`
- macOS (current user): `~/Library/Audio/Plug-Ins/VST3`

Then rescan VST3 plug-ins in your host. NatAmbio requires a 64-bit host and a
stereo input/output bus. The macOS archive is ad-hoc signed, not Developer ID
signed or notarized. After verifying `SHA256SUMS.txt`, a quarantined download
may require `xattr -dr com.apple.quarantine NatAmbio.vst3` before first use.

## Build

Requirements:

- CMake 3.24 or newer
- A C++20 compiler
- Git
- Platform VST3 build dependencies required by JUCE

JUCE 8.0.14 is fetched at a pinned commit when a local `JUCE/` checkout is not
present.

```sh
cmake --preset vst3
cmake --build --preset vst3
ctest --preset vst3
```

The resulting bundle is under:

```text
build/vst3/NatAmbio_artefacts/Release/VST3/NatAmbio.vst3
```

See [docs/BUILDING.md](docs/BUILDING.md) for platform notes.

## Licence

The NatAmbio-derived DSP source is GPLv3. The open-source VST3 uses JUCE 8 under
AGPLv3, so distribution of the combined open-source plugin is subject to AGPLv3
unless the distributor has an appropriate JUCE commercial licence.

See [LICENSE](LICENSE), [LICENSES](LICENSES), and the font licence files in
[Assets/Fonts](Assets/Fonts).
