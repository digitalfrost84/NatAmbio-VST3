# Testing NatAmbio VST3

NatAmbio combines portable DSP tests, VST3 contract tests, independently
compiled upstream comparisons, sanitizer runs, and real-host validation.

## Supported platforms

| Target | Automated coverage |
| --- | --- |
| Windows x64 | Core DSP, VST3, editor, cross-process telemetry, and module unload |
| Linux x86_64 | Core DSP, VST3, editor, JUCE host probes, upstream parity, ASan, and UBSan |
| macOS arm64/x86_64 | Universal VST3, editor, JUCE host probes, ad-hoc signature, native arm64, and Rosetta x86_64 |

The 2026.8.10 release provides Windows, Linux, and universal macOS archives.

Release binaries remain optimized while targeting portable CPUs rather than
the particular processor used by the build runner. Realtime diagnostics are
enabled.

## Local test commands

Run the JUCE-free DSP suite:

```sh
cmake --preset core
cmake --build --preset core
ctest --preset core
```

Run the complete VST3 suite:

```sh
cmake --preset vst3
cmake --build --preset vst3
ctest --preset vst3
```

Headless Linux systems require a display for editor tests:

```sh
xvfb-run -a ctest --test-dir build/vst3 -C Release --output-on-failure
```

The generated CTest inventory is authoritative for a particular build:

```sh
ctest --test-dir build/vst3 -C Release -N
ctest --test-dir build/vst3 -C Release --output-on-failure
```

## Test coverage

| Category | Representative tests | Coverage |
| --- | --- | --- |
| DSP safety and reference behavior | `natambio_core_safety`, `xtc_process_reference`, `natambio_music_sanity` | Silence, DC, impulses, extreme and non-finite values, denormals, irregular callbacks, in-place processing, smoothing, filter replacement, latency, and bounded output |
| Source-derived parity | `nae_source_parity`, `xtc_source_parity` | NAE arithmetic, XTC filter design, multiple sample rates and FIR lengths, and non-power-of-two transforms |
| Metering and visualization | `live_stereo_meter`, `live_stereo_spectrum`, `peak_latch`, `ovr_meter_state`, `nae_pca_analysis`, geometry tests | RMS, peak, correlation, spectrum, PCA presentation timing, configured XTC display geometry, smoothing, and hostile-value handling |
| VST3 contracts | `vst3_render_sanity`, `vst3_contract_probe`, `plugin_processor_contracts` | Discovery, identity, buses, inactive-state latency, separate-control editor state handoff, bypass, tail, automation, rendering, and finite output |
| Editor and telemetry | `natambio_editor_smoke`, `natambio_telemetry_abi` | Compact and expanded layouts, parameter ranges, state restoration, telemetry layouts, and PCA presentation |
| Windows lifecycle | `natambio_live_telemetry_ipc`, `natambio_vst3_unload_compliant`, `natambio_vst3_unload_broken_host`, `natambio_vst3_unload_off_thread_teardown` | Split-process telemetry, stale-writer recovery, editor reopen, controller teardown, and hostile unload ordering |

## Runtime telemetry

Editor telemetry includes block timing, peak and RMS levels, correlation, a
32-band Mid/Side spectrum, and the covariance/PCA state used by NAE. Telemetry
snapshots exclude raw audio and parameter state.

Windows can transport this data between split audio and editor processes using
small, versioned shared-memory mappings. Consistent reads use sequence counters;
the audio instance owns the writer lease, stale writers expire after three
seconds, and editor access is read-only. Other platforms use the in-process
path. `natambio_telemetry_abi` verifies the layouts, while
`natambio_live_telemetry_ipc` covers ownership, recovery, and discovery.

Focused failures can be rerun with standard CTest filtering:

```sh
ctest --test-dir build/vst3 -C Release --output-on-failure -R '<test-name>'
ctest --test-dir build/vst3 -C Release --output-on-failure --rerun-failed
```

## Compiled upstream comparison

The strongest numerical comparison compiles the pinned upstream NatAmbio
revision `6723da8807807aacc71b5d60610dc4f6b808a120` independently from the local
DSP. XTC uses the upstream C implementation and FFTW3 directly. NAE uses the
upstream C++ implementation with a generated test-only synchronization adapter
that preserves the arithmetic while making scheduling deterministic. Commit
markers and normalized source hashes are verified before the oracle is built.
Comparisons are strict and index-aligned rather than using an automatic lag
search.

Run the full comparison on Linux:

```sh
NATAMBIO_PARITY_TIER=full bash Tools/configure-upstream-parity.sh
```

The registered tests cover comparator negative controls, NAE and XTC stages,
and the complete NAE-to-XTC pipeline:

- `upstream_parity_comparator_self_test`
- `compiled_upstream_parity`
- `compiled_upstream_pipeline_parity`

The upstream XTC generator uses a 32-step cancellation ladder. Parity cases
retain its furthest initial tap and therefore satisfy:

```text
filter_len > 31 * round(itd_us * 1e-6 * sample_rate)
```

Shorter, truncated filters are covered by the local safety suite; full upstream
parity cases retain the complete cancellation ladder.

## Sanitizers

The manual compiled-parity workflow runs the portable core and upstream oracle
under AddressSanitizer and UndefinedBehaviorSanitizer on Linux. It includes the
hostile-signal, reference, metering, PCA, and geometry tests.

Platform-specific tests cover the JUCE editor, Windows shared-memory telemetry,
and Windows module-unload paths. Sanitizer flags and test selection are defined
in [the upstream-parity workflow](https://github.com/digitalfrost84/NatAmbio-VST3/blob/main/.github/workflows/upstream-parity.yml).

## Steinberg and real-host validation

NatAmbio is checked with the official Steinberg VST3 Validator and the plug-in
unit tests in `VST3PluginTestHost`. These checks supplement the repository's
automated CTest suite.

Real-host checks cover discovery, audio start and stop, changing callback sizes,
bypass and parameter automation, state reload, editor reopen, transport changes,
and clean unload.
