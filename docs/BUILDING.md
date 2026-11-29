# Building NatAmbio VST3

This repository builds a single plug-in format: **VST3**.

## Full VST3 build

```sh
cmake --preset vst3
cmake --build --preset vst3
ctest --preset vst3
```

If there is no local `JUCE/` checkout in the repo root, CMake fetches JUCE
8.0.14 at a pinned commit automatically.

The built bundle ends up at:

```text
build/vst3/NatAmbio_artefacts/Release/VST3/NatAmbio.vst3
```

## DSP core only (no JUCE)

If you only want to hack on NAE/XTC or run the core parity and safety tests,
you don't need JUCE or any GUI libraries:

```sh
cmake --preset core
cmake --build --preset core
ctest --preset core
```

## Legacy editor option

The Radar2 editor is built by default. The older legacy editor is still kept as
a compile-time fallback if you want it:

```sh
cmake --preset vst3 -DNATAMBIO_USE_LEGACY_EDITOR=ON
cmake --build --preset vst3
ctest --preset vst3
```

Both builds share the same plug-in ID and bundle name, so it's an either/or
build switch rather than two side-by-side plug-ins.

## Platform notes

- **Windows:** Visual Studio 2022 (or Build Tools 2022) with MSVC, or Ninja
  inside an MSVC developer shell.
- **macOS:** Xcode command-line tools. Release builds produce universal
  `arm64`/`x86_64` bundles targeting macOS 11+.
- **Linux:** Install the X11, font, OpenGL, ALSA, and optional JACK dev
  packages listed in
  [.github/workflows/vst3.yml](https://github.com/digitalfrost84/NatAmbio-VST3/blob/main/.github/workflows/vst3.yml).

Release presets disable `-march=native` so binaries run on any machine. If you
are benchmarking locally, turn on `NATAMBIO_ENABLE_NATIVE_OPTIMIZATIONS`.
