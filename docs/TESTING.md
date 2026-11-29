# Testing NatAmbio VST3

NatAmbio's test suite mixes fast JUCE-free DSP checks, VST3 host/contract
probes, a separately compiled upstream oracle on Linux, sanitizer runs, and
platform lifecycle tests.

## Platform coverage

| Target | What gets tested |
| --- | --- |
| Windows x64 | Core DSP, VST3 contracts, editor smoke test, cross-process shared telemetry, and module unload ordering |
| Linux x86_64 | Core DSP, VST3 contracts, editor smoke test (via `xvfb-run`), upstream parity oracle, ASan, and UBSan |
| macOS arm64/x86_64 | Universal VST3 bundle, editor smoke test, host probes, ad-hoc signature check, native arm64, and Rosetta x86_64 |

Release binaries are built with portable CPU tuning (no `-march=native`) and
realtime diagnostics enabled.

## Running tests locally

JUCE-free DSP suite:

```sh
cmake --preset core
cmake --build --preset core
ctest --preset core
```

Full VST3 + editor suite:

```sh
cmake --preset vst3
cmake --build --preset vst3
ctest --preset vst3
```

On headless Linux, wrap `ctest` in `xvfb-run` so the editor smoke test has a
display:

```sh
xvfb-run -a ctest --test-dir build/vst3 -C Release --output-on-failure
```

To see every registered test in a given build, or rerun just one failure:

```sh
ctest --test-dir build/vst3 -C Release -N
ctest --test-dir build/vst3 -C Release --output-on-failure -R '<test-name>'
ctest --test-dir build/vst3 -C Release --output-on-failure --rerun-failed
```

## What the suite covers

| Area | Tests | What it checks |
| --- | --- | --- |
| DSP safety & core behaviour | `natambio_core_safety`, `xtc_process_reference`, `xtc_fractional_asym`, `nae_ambience_balance`, `sym_compare_sync`, `natambio_music_sanity` | Silence, DC, impulses, NaNs/Infs, denormals, odd block sizes, in-place buffers, fractional-ITD & asymmetric XTC invariants, pre-XTC Front/Ambience Balance, SYM compare filter/balance sync, latency, and finite output |
| Source parity | `nae_source_parity`, `xtc_source_parity` | NAE math, XTC filter generation across sample rates and FIR lengths, non-power-of-two FFTs |
| Metering & visualization | `live_stereo_meter`, `live_stereo_spectrum`, `peak_latch`, `ovr_meter_state`, `nae_pca_analysis`, `xtc_radar_geometry` | RMS, peak, correlation, 32-band M/S spectrum, PCA timing, XTC overlay geometry, smoothing, and hostile inputs |
| VST3 host contracts | `vst3_render_sanity`, `vst3_contract_probe`, `plugin_processor_contracts` | Discovery, plug-in ID, buses, latency reporting, split-editor state handoff, bypass, tail, automation, and rendering |
| Editor & telemetry ABI | `natambio_editor_smoke`, `natambio_telemetry_abi` | Compact/expanded layouts, parameter ranges, state reload, shared-memory struct layouts, and PCA presentation |
| Windows IPC & unload | `natambio_live_telemetry_ipc`, `natambio_vst3_unload_compliant`, `natambio_vst3_unload_broken_host`, `natambio_vst3_unload_off_thread_teardown` | Split-process telemetry, stale-writer lease and lock recovery, editor reopen, controller teardown, and hostile unload sequences |

## Shared telemetry on Windows

On Windows, split-process hosts (separate audio and GUI processes) exchange
telemetry through small versioned shared-memory mappings. Sequence locks keep
reads consistent, the audio instance owns the writer lease, stale writers time
out after three seconds, and the editor opens the view read-only. Other
platforms pass telemetry in-process. `natambio_telemetry_abi` checks the binary
layouts and `natambio_live_telemetry_ipc` exercises lease ownership, recovery,
and discovery.

## Compiled upstream parity oracle

The strictest numerical check compiles upstream NatAmbio directly at commit
`6723da8807807aacc71b5d60610dc4f6b808a120` alongside the local DSP — upstream's
C XTC code with FFTW3, and upstream's C++ NAE with a test-only synchronization
shim so scheduling is deterministic. Commit markers and normalized source hashes
are checked before building, and outputs are compared strictly sample-for-sample
with no lag alignment.

To run it on Linux:

```sh
NATAMBIO_PARITY_TIER=full bash Tools/configure-upstream-parity.sh
```

This registers:

- `upstream_parity_comparator_self_test`
- `compiled_upstream_parity`
- `compiled_upstream_pipeline_parity`

Upstream's XTC generator uses a 32-step cancellation ladder, so full parity
cases need enough FIR length to hold the furthest tap:

```text
filter_len > 31 * round(itd_us * 1e-6 * sample_rate)
```

Shorter truncated filters are tested in the regular local safety suite.

## Sanitizers & Steinberg tools

The manual upstream-parity workflow
([.github/workflows/upstream-parity.yml](https://github.com/digitalfrost84/NatAmbio-VST3/blob/main/.github/workflows/upstream-parity.yml))
also runs the portable core tests and compiled oracle under ASan and UBSan on
Linux.

Outside CTest, releases are checked with Steinberg's official VST3 Validator,
`VST3PluginTestHost` unit tests, and manual real-host runs (audio start/stop,
buffer-size changes, bypass and automation, state reload, editor reopen, and
clean unload).
