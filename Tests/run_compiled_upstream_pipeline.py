#!/usr/bin/env python3
"""End-to-end compiled-upstream NAE -> XTC differential render."""

from __future__ import annotations

import argparse
import json
import math
import tempfile
from pathlib import Path

import numpy as np
import soundfile as sf

from run_compiled_upstream_parity import Limits, fixture, metrics, passes, run


PIPELINE_LIMITS = Limits(rms=1.0e-5, peak=1.0e-4)


def convolve_truncated(signal: np.ndarray, kernel: np.ndarray, length: int) -> np.ndarray:
    convolution_length = len(signal) + len(kernel) - 1
    fft_size = 1 << (convolution_length - 1).bit_length()
    spectrum = np.fft.rfft(signal, fft_size) * np.fft.rfft(kernel, fft_size)
    return np.fft.irfft(spectrum, fft_size)[:length]


def case_matrix(tier: str) -> list[dict]:
    cases = [{
        "name": "pipeline_48k_256x5_4097_recommended",
        "sample_rate": 48000,
        "block": 256,
        "covsteps": 5,
        "filter_len": 4097,
        "azimuth": 27,
        "itd": 230,
        "ild": 18.0,
        "ild_alpha": 2.0,
    }]
    if tier == "full":
        cases.append({
            "name": "pipeline_44k1_256x8_3763",
            "sample_rate": 44100,
            "block": 256,
            "covsteps": 8,
            "filter_len": 3763,
            "azimuth": 20,
            "itd": 180,
            "ild": 10.0,
            "ild_alpha": 1.8,
        })
    return cases


def compare_case(oracle: Path, local: Path, root: Path, case: dict) -> dict:
    case_dir = root / case["name"]
    upstream_nae_dir = case_dir / "upstream-nae"
    upstream_xtc_dir = case_dir / "upstream-xtc"
    local_dir = case_dir / "local"
    case_dir.mkdir(parents=True, exist_ok=True)

    block = case["block"]
    sample_rate = case["sample_rate"]
    signal_frames = 32 * block
    required_frames = signal_frames + case["covsteps"] * block + case["filter_len"] - 1
    total_frames = int(math.ceil(required_frames / block) * block)
    input_data = np.zeros((total_frames, 2), dtype=np.float32)
    input_data[:signal_frames] = fixture("noise", signal_frames, sample_rate)
    raw_path = case_dir / "input.f32"
    wav_path = case_dir / "input.wav"
    input_data.tofile(raw_path)
    sf.write(wav_path, input_data, sample_rate, subtype="FLOAT")

    run([
        str(oracle), "--mode", "nae", "--input", str(raw_path),
        "--output", str(upstream_nae_dir), "--sample-rate", str(sample_rate),
        "--block-size", str(block), "--covsteps", str(case["covsteps"]),
        "--gain-main-linear", "1", "--gain-amb-linear", "1",
    ])
    run([
        str(oracle), "--mode", "xtc", "--output", str(upstream_xtc_dir),
        "--sample-rate", str(sample_rate), "--filter-len", str(case["filter_len"]),
        "--azimuth", str(case["azimuth"]), "--itd", str(case["itd"]),
        "--ild", str(case["ild"]), "--ild-alpha", str(case["ild_alpha"]),
    ])

    upstream_nae = np.fromfile(
        upstream_nae_dir / "nae_out.f32", dtype=np.float32
    ).reshape(-1, 2).astype(np.float64)
    direct = np.fromfile(upstream_xtc_dir / "xtc_direct.f64", dtype=np.float64)
    cross = np.fromfile(upstream_xtc_dir / "xtc_cross.f64", dtype=np.float64)
    synchronous = np.column_stack((
        convolve_truncated(upstream_nae[:, 0], direct, total_frames)
        + convolve_truncated(upstream_nae[:, 1], cross, total_frames),
        convolve_truncated(upstream_nae[:, 1], direct, total_frames)
        + convolve_truncated(upstream_nae[:, 0], cross, total_frames),
    )).astype(np.float32)

    # Upstream JACK copies the previously completed NAE block before signalling
    # the current input block. The local fixed-frame adapter intentionally has
    # the same one-block transport delay. This offset is contractual, not found
    # by cross-correlation.
    expected_host = np.zeros_like(synchronous)
    expected_host[block:] = synchronous[:-block]

    run([
        str(local), "--input", str(wav_path), "--output", str(local_dir),
        "--sample-rate", str(sample_rate), "--block-size", str(block),
        "--process-block-size", str(block), "--nae-window", str(case["covsteps"]),
        "--nae-front", "0", "--nae-amb", "0", "--output-trim", "0",
        "--filter-len", str(case["filter_len"]), "--azimuth", str(case["azimuth"]),
        "--itd", str(case["itd"]), "--ild", str(case["ild"]),
        "--ild-alpha", str(case["ild_alpha"]),
    ])
    local_output, local_rate = sf.read(
        local_dir / "host_final.wav", dtype="float32", always_2d=True
    )
    if local_rate != sample_rate:
        raise RuntimeError(f"Local pipeline sample rate mismatch: {local_rate} != {sample_rate}")

    measured = metrics(expected_host, local_output)
    return {
        "name": case["name"],
        "status": "PASS" if passes(measured, PIPELINE_LIMITS) else "FAIL",
        "parameters": case,
        "declared_transport_offset_samples": block,
        "comparison": "strict_index_aligned_no_automatic_lag_search",
        "metrics": measured,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--oracle", type=Path, required=True)
    parser.add_argument("--local", type=Path, required=True)
    parser.add_argument("--tier", choices=("smoke", "full"), default="smoke")
    parser.add_argument("--work-dir", type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    if not args.oracle.is_file() or not args.local.is_file():
        parser.error("oracle and local driver executables must exist")

    temporary = None
    if args.work_dir is None:
        temporary = tempfile.TemporaryDirectory(prefix="natambio-pipeline-")
        root = Path(temporary.name)
    else:
        root = args.work_dir
        root.mkdir(parents=True, exist_ok=True)

    results = [compare_case(args.oracle, args.local, root, case) for case in case_matrix(args.tier)]
    report = {
        "schema": 1,
        "tier": args.tier,
        "limits": PIPELINE_LIMITS.__dict__,
        "executed_cases": len(results),
        "failed_cases": sum(case["status"] != "PASS" for case in results),
        "cases": results,
    }
    report["status"] = "PASS" if results and report["failed_cases"] == 0 else "FAIL"
    text = json.dumps(report, indent=2, sort_keys=True)
    print(text)
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(text + "\n", encoding="utf-8")
    if temporary is not None:
        temporary.cleanup()
    return 0 if report["status"] == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
