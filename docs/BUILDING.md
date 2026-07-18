# Building NatAmbio VST3

The repository builds one plugin format: VST3.

## Standard build

```sh
cmake --preset vst3
cmake --build --preset vst3
ctest --preset vst3
```

JUCE 8.0.14 is fetched at a pinned commit unless a local `JUCE/` source tree
exists.

## Core-only build

The DSP core and its source/parity tests do not require JUCE:

```sh
cmake --preset core
cmake --build --preset core
ctest --preset core
```

## Optional legacy editor

The current Radar2 editor is the default. The restored legacy editor remains a
functional compile-time fallback and can be selected when configuring a VST3
build:

```sh
cmake --preset vst3 -DNATAMBIO_USE_LEGACY_EDITOR=ON
cmake --build --preset vst3
ctest --preset vst3
```

Both editors use the same plug-in identity and bundle name, so they are build
alternatives rather than separately installable plug-ins.

## Platform notes

- Windows: Visual Studio 2022 or Ninja with an MSVC environment.
- macOS: Xcode command-line tools; universal arm64/x86_64 builds are supported
  from source but are not distributed in the 2026.7.17 release.
- Linux: install the JUCE X11, font, OpenGL, ALSA, and optional JACK development
  packages listed in [the VST3 workflow](https://github.com/digitalfrost84/NatAmbio-VST3/blob/main/.github/workflows/vst3.yml).

Native CPU tuning is disabled for distributable binaries. Developers may enable
`NATAMBIO_ENABLE_NATIVE_OPTIMIZATIONS` for local benchmarks.
