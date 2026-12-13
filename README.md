<div align="center">

<img src="Assets/icon.svg" alt="NatAmbio VST3" width="76" height="76">

# NatAmbio VST3

**Cross-platform VST3 port of Raul Fernández Ortega's NatAmbio — combining Natural Ambience Extraction (NAE) and Crosstalk Cancellation (XTC) in a single stereo plug-in.**

[![VST3 Build](https://github.com/digitalfrost84/NatAmbio-VST3/actions/workflows/vst3.yml/badge.svg)](https://github.com/digitalfrost84/NatAmbio-VST3/actions/workflows/vst3.yml)
[![Upstream Parity](https://github.com/digitalfrost84/NatAmbio-VST3/actions/workflows/upstream-parity.yml/badge.svg)](https://github.com/digitalfrost84/NatAmbio-VST3/actions/workflows/upstream-parity.yml)
[![Release](https://img.shields.io/github/v/release/digitalfrost84/NatAmbio-VST3?label=Release)](https://github.com/digitalfrost84/NatAmbio-VST3/releases/latest)
[![C++20](https://img.shields.io/badge/C%2B%2B-20%20%2F%20JUCE%208-00599C?logo=cplusplus&logoColor=white)](CMakeLists.txt)
[![License: GPLv3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)

[Screenshots](#screenshots) · [Features](#whats-in-here) · [Upstream Parity](#relation-to-upstream-natambio) · [Quick Start](#quick-start--tuning) · [Install](#install) · [Build & Test](#building--testing)

*Independent VST3 adaptation inspired by [raul-fernandez-ortega/natambio](https://github.com/raul-fernandez-ortega/natambio).*

</div>

---

## Screenshots

| Compact View — Essential Sound Controls | Expanded View — Telemetry, Trim & NAE PCA Field |
|---|---|
| ![NatAmbio VST3 compact editor view](Assets/Screenshots/natambio-vst3.png) | ![NatAmbio VST3 expanded view](Assets/Screenshots/natambio-expanded.png) |

NatAmbio opens in the compact view with just the sound controls. Clicking the chevron on the right edge expands the technical view: Output Trim, Bypass, live system readouts, and the [NAE PCA field](docs/VISUALIZATION.md).

---

## What's in here

- **Standalone C++20 DSP core** (no JUCE dependency): stereo NAE followed by
  XTC, with per-sample gain/balance smoothing and lock-free filter handoff.
- **JUCE 8 VST3 wrapper** for Windows, macOS, and Linux.
- **Asymmetric room tools** beyond basic stereo XTC: per-speaker `ASYM` XTC
  from upstream 1.1.2, plus pre-XTC **Front Balance** and **Ambience Balance**
  trims and a **SYM** A/B switch.
- **Optional live telemetry & PCA field** ([docs/VISUALIZATION.md](docs/VISUALIZATION.md)),
  including shared-memory telemetry on Windows for hosts that split audio and
  UI across processes.
- **Automated test suite** covering DSP safety, irregular host buffers, VST3
  contracts, and a separately compiled Linux oracle built from the upstream
  NatAmbio source.

## Relation to upstream NatAmbio

All of the core NAE and XTC math comes from the upstream
[NatAmbio repository](https://github.com/raul-fernandez-ortega/natambio). If
you want the theory and derivations, read Raul's docs there first.

- **NAE and parity baseline:** pinned to upstream commit
  [`6723da8807807aacc71b5d60610dc4f6b808a120`](https://github.com/raul-fernandez-ortega/natambio/commit/6723da8807807aacc71b5d60610dc4f6b808a120)
  ([src/nae.cpp](https://github.com/raul-fernandez-ortega/natambio/blob/6723da8807807aacc71b5d60610dc4f6b808a120/src/nae.cpp),
  [lib/xtc.c](https://github.com/raul-fernandez-ortega/natambio/blob/6723da8807807aacc71b5d60610dc4f6b808a120/lib/xtc.c),
  [lib/dsp.c](https://github.com/raul-fernandez-ortega/natambio/blob/6723da8807807aacc71b5d60610dc4f6b808a120/lib/dsp.c),
  [lib/binaural_cues.c](https://github.com/raul-fernandez-ortega/natambio/blob/6723da8807807aacc71b5d60610dc4f6b808a120/lib/binaural_cues.c)).
- **XTC filter design (upstream 1.1.2):** follows commit
  [`491606b`](https://github.com/raul-fernandez-ortega/natambio/commit/491606bd).
  The cancellation ladder is evaluated in the frequency domain at the exact,
  unrounded ITD, with upstream's 1.33 ms model delay reported to the host as
  plug-in latency. The older `XTC Algorithm` parameter is still kept in the
  parameter layout so saved presets load cleanly, but it no longer switches
  designs. Upstream's asymmetric XTC (`lib/xtc_asym.c`, separate left/right ITD
  and ILD) is exposed as **ASYM**.

### Extensions specific to NatAmbio VST3

A few controls here do not exist in upstream NatAmbio:

- **Front Balance (`FRONT BALANCE`) and Ambience Balance (`AMB BALANCE`):**
  Upstream `xtc_asym` includes a post-XTC channel gain (`b`) for overall
  speaker level balance, which a DAW or preamp can already handle in a plug-in
  chain. As a complementary option that works alongside **ASYM** (or on its
  own), NatAmbio VST3 adds separate pre-XTC trims for the extracted NAE
  **front** (principal) and **ambience** (secondary/side) components. Tilting
  them before XTC lets you nudge centre focus and ambience spread independently
  while leaving the XTC filters untouched. Both controls only attenuate
  the opposite side (never boost), step in `0.1 dB` increments (`±3.0 dB` for
  Front, `±6.0 dB` for Ambience), and at `C` (`0.0 dB`) are bit-identical to
  upstream NAE.
- **SYM compare (`SYM`):** Not the opposite of `ASYM` (turning `ASYM` off
  already gives you normal symmetric XTC), but a temporary A/B audition switch.
  While engaged, both speakers fall back to the gentler side's ILD/ITD (the
  larger attenuation) and both NAE balances centre in sync with the filter
  crossfade. None of your stored values change, and inactive sliders dim so you
  can see what is bypassed. It also works with `ASYM` off if you just want to
  A/B your balance trims against `C`.
- **Bass Rolloff (`BASS ROLLOFF`):** Sets the corner frequency below which XTC
  rolls off at 6 dB/octave. The default `200 Hz` matches upstream's fixed
  low-frequency cutoff.

## Quick start & tuning

Out of the box, NatAmbio is set up for a regular 60-degree stereo triangle
(`AZIMUTH 30°`, `ITD 260 µs`, `ILD GAIN -14.0 dB`) so it sounds natural without
heavy coloration. If you are running a closer
[Ambiophonics / PanAmbio](https://github.com/raul-fernandez-ortega/natambio/blob/main/docs/README.md#1-a-specific-loudspeaker-arrangement)
speaker pair (say, 40 degrees total between speakers), set **AZIMUTH** to the
half-angle (`20°`) and retune **ITD** and **ILD GAIN** from there.

If one side of the soundstage behaves worse than the other — common when one
speaker sits near a side wall and the other opens into the room — turn on
**ASYM** to split **ILD GAIN** and **ITD** into separate **L** and **R**
controls. Keep both **ITD** sliders equal if the speakers are placed
symmetrically. Remember that a **more negative `ILD GAIN`** (e.g. `-18 dB` vs.
`-14 dB`) means **gentler** cancellation, not stronger: back off cancellation
on the troublesome side so it doesn't overshoot and collapse, and push the
cleaner side harder if it has room to open up. If that shifts the phantom
centre, pull it back with a few tenths of a dB of **FRONT BALANCE**, use
**AMB BALANCE** sparingly at the end if needed, and toggle **SYM** to check
that it actually beats a plain symmetric setup.

See [docs/TUNING.md](docs/TUNING.md) for the full walkthrough, control table,
and details on Front/Ambience Balance and NAE Window Blocks.

## Install

Download the archive for your OS from the
[GitHub Releases page](https://github.com/digitalfrost84/NatAmbio-VST3/releases)
(Windows x64, Linux x86_64, or universal macOS arm64/x86_64), unzip it, and
copy the whole `NatAmbio.vst3` bundle into your VST3 folder:

- Windows (current user): `%LOCALAPPDATA%\Programs\Common\VST3`
- Windows (all users): `C:\Program Files\Common Files\VST3`
- Linux: `~/.vst3`
- macOS: `~/Library/Audio/Plug-Ins/VST3`

Rescan plug-ins in your DAW or host. NatAmbio needs a 64-bit host and a stereo
in/out bus.

> **macOS note:** The release bundle is ad-hoc signed, not notarized with a
> Developer ID. After checking `SHA256SUMS.txt`, remove the quarantine flag
> before loading it the first time:
> `xattr -dr com.apple.quarantine NatAmbio.vst3`

## Building & testing

You need CMake 3.24+, a C++20 compiler, Git, and the standard JUCE platform
dependencies. If there is no local `JUCE/` directory, CMake fetches JUCE 8.0.14
at a pinned commit automatically.

```sh
cmake --preset vst3
cmake --build --preset vst3
ctest --preset vst3
```

The built plug-in lands in:

```text
build/vst3/NatAmbio_artefacts/Release/VST3/NatAmbio.vst3
```

To build and test only the JUCE-free DSP core:

```sh
cmake --preset core
cmake --build --preset core
ctest --preset core
```

Platform build notes are in [docs/BUILDING.md](docs/BUILDING.md); the full test
list, compiled upstream parity oracle, and sanitizer setup are in
[docs/TESTING.md](docs/TESTING.md).

## Licence

The NatAmbio-derived DSP code is GPLv3. The VST3 wrapper links against JUCE 8
under AGPLv3, so distributing the combined open-source plug-in falls under
AGPLv3 unless you hold a JUCE commercial licence.

See [LICENSE](LICENSE), [LICENSES](LICENSES), and the font licences in
[Assets/Fonts](Assets/Fonts).
