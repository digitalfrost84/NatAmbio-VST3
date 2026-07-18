#!/usr/bin/env python3
"""Strict differential tests against the separately compiled upstream oracle."""

from __future__ import annotations

import argparse
import json
import math
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import soundfile as sf


UPSTREAM_COMMIT = "6723da8807807aacc71b5d60610dc4f6b808a120"


@dataclass(frozen=True)
class Limits:
    rms: float
    peak: float
    correlation: float = 0.99999
    gain_db: float = 0.1


STRICT_LIMITS = Limits(rms=2.0e-6, peak=2.0e-5)


def run(command: list[str]) -> subprocess.CompletedProcess[str]:
    result = subprocess.run(command, text=True, capture_output=True, timeout=240)
    if result.returncode != 0:
        raise RuntimeError(
            f"Command failed ({result.returncode}): {' '.join(command)}\n"
            f"stdout:\n{result.stdout}\nstderr:\n{result.stderr}"
        )
    return result


def metrics(reference: np.ndarray, actual: np.ndarray) -> dict[str, float | int]:
    reference = np.asarray(reference, dtype=np.float64)
    actual = np.asarray(actual, dtype=np.float64)
    if reference.shape != actual.shape:
        return {
            "shape_match": 0,
            "reference_samples": int(reference.size),
            "actual_samples": int(actual.size),
            "rms_error": math.inf,
            "max_abs_error": math.inf,
            "correlation": -1.0,
            "gain_delta_db": math.inf,
            "nonfinite_samples": int(np.count_nonzero(~np.isfinite(actual))),
        }

    finite = np.isfinite(actual)
    clean = np.where(finite, actual, 0.0)
    error = reference - clean
    reference_rms = float(np.sqrt(np.mean(reference * reference)))
    actual_rms = float(np.sqrt(np.mean(clean * clean)))
    reference_std = float(np.std(reference))
    actual_std = float(np.std(clean))
    if reference_std < 1.0e-15 and actual_std < 1.0e-15:
        correlation = 1.0
    elif reference_std < 1.0e-15 or actual_std < 1.0e-15:
        correlation = 0.0
    else:
        correlation = float(np.corrcoef(reference.ravel(), clean.ravel())[0, 1])
    if reference_rms > 1.0e-15 and actual_rms > 1.0e-15:
        gain_delta = 20.0 * math.log10(actual_rms / reference_rms)
    elif reference_rms <= 1.0e-15 and actual_rms <= 1.0e-15:
        gain_delta = 0.0
    else:
        gain_delta = math.inf
    return {
        "shape_match": 1,
        "samples": int(reference.size),
        "rms_error": float(np.sqrt(np.mean(error * error))),
        "max_abs_error": float(np.max(np.abs(error))),
        "correlation": correlation,
        "gain_delta_db": gain_delta,
        "nonfinite_samples": int(np.count_nonzero(~finite)),
    }


def passes(measured: dict[str, float | int], limits: Limits = STRICT_LIMITS) -> bool:
    return bool(
        measured.get("shape_match") == 1
        and measured.get("nonfinite_samples") == 0
        and float(measured["rms_error"]) <= limits.rms
        and float(measured["max_abs_error"]) <= limits.peak
        and float(measured["correlation"]) >= limits.correlation
        and abs(float(measured["gain_delta_db"])) <= limits.gain_db
    )


def comparator_self_test() -> dict:
    rng = np.random.default_rng(0x4E4154)
    reference = rng.normal(0.0, 0.15, size=(4096, 2)).astype(np.float64)
    changed_tap = reference.copy()
    changed_tap[777, 0] += 1.0e-3
    clipped = np.clip(reference * 20.0, -2.0, 2.0)
    controls = {
        "identity": reference.copy(),
        "one_sample_shift": np.roll(reference, 1, axis=0),
        "channel_swap": reference[:, ::-1],
        "polarity": -reference,
        "gain_0_1_db": reference * (10.0 ** (0.1 / 20.0)),
        "clip_pm2": clipped,
        "modified_tap": changed_tap,
    }
    results = {}
    for name, candidate in controls.items():
        measured = metrics(reference, candidate)
        accepted = passes(measured)
        expected = name == "identity"
        results[name] = {
            "status": "PASS" if accepted == expected else "FAIL",
            "accepted": accepted,
            "expected_accepted": expected,
            "metrics": measured,
        }
    return {
        "status": "PASS" if all(v["status"] == "PASS" for v in results.values()) else "FAIL",
        "controls": results,
    }


def fixture(kind: str, frames: int, sample_rate: int) -> np.ndarray:
    time = np.arange(frames, dtype=np.float64) / sample_rate
    if kind == "impulse":
        data = np.zeros((frames, 2), dtype=np.float32)
        data[0, 0] = 0.5
        data[min(frames - 1, 257), 1] = -0.375
        return data
    if kind == "mono":
        tone = 0.2 * np.sin(2.0 * np.pi * 997.0 * time)
        return np.column_stack((tone, tone)).astype(np.float32)
    if kind == "antiphase":
        tone = 0.2 * np.sin(2.0 * np.pi * 431.0 * time)
        return np.column_stack((tone, -tone)).astype(np.float32)
    if kind == "near_isotropic":
        rng = np.random.default_rng(71237)
        left = rng.normal(0.0, 0.12, frames)
        right = rng.normal(0.0, 0.12, frames)
        right += left * 1.0e-10
        return np.column_stack((left, right)).astype(np.float32)
    if kind == "noise":
        rng = np.random.default_rng(3301)
        return rng.normal(0.0, 0.12, size=(frames, 2)).astype(np.float32)
    raise ValueError(f"Unknown fixture {kind}")


def compare_nae_case(oracle: Path, local: Path, root: Path, case: dict) -> dict:
    name = case["name"]
    block = case["block"]
    covsteps = case["covsteps"]
    gain_main_db = case.get("gain_main_db", 0.0)
    gain_amb_db = case.get("gain_amb_db", 0.0)
    sample_rate = case.get("sample_rate", 48000)
    frames = block * case.get("blocks", max(24, covsteps + 6))
    data = fixture(case["fixture"], frames, sample_rate)

    case_dir = root / name
    upstream_dir = case_dir / "upstream"
    local_dir = case_dir / "local"
    case_dir.mkdir(parents=True, exist_ok=True)
    raw_path = case_dir / "input.f32"
    wav_path = case_dir / "input.wav"
    data.tofile(raw_path)
    sf.write(wav_path, data, sample_rate, subtype="FLOAT")

    run([
        str(oracle), "--mode", "nae", "--input", str(raw_path),
        "--output", str(upstream_dir), "--sample-rate", str(sample_rate),
        "--block-size", str(block), "--covsteps", str(covsteps),
        "--gain-main-linear", repr(10.0 ** (gain_main_db / 20.0)),
        "--gain-amb-linear", repr(10.0 ** (gain_amb_db / 20.0)),
    ])
    run([
        str(local), "--input", str(wav_path), "--output", str(local_dir),
        "--sample-rate", str(sample_rate), "--block-size", str(block),
        "--process-block-size", str(block), "--nae-window", str(covsteps),
        "--nae-front", repr(gain_main_db), "--nae-amb", repr(gain_amb_db),
        "--no-xtc", "--output-trim", "0",
    ])

    upstream = np.fromfile(upstream_dir / "nae_out.f32", dtype=np.float32).reshape(-1, 2)
    local_data, local_rate = sf.read(local_dir / "nae_out.wav", dtype="float32", always_2d=True)
    if local_rate != sample_rate:
        raise RuntimeError(f"Local NAE output sample rate mismatch: {local_rate} != {sample_rate}")
    measured = metrics(upstream, local_data)
    return {
        "name": name,
        "stage": "nae_front",
        "status": "PASS" if passes(measured) else "FAIL",
        "parameters": case,
        "metrics": measured,
    }


def compare_xtc_case(oracle: Path, local: Path, root: Path, case: dict) -> dict:
    name = case["name"]
    case_dir = root / name
    upstream_dir = case_dir / "upstream"
    local_dir = case_dir / "local"
    case_dir.mkdir(parents=True, exist_ok=True)
    command_args = [
        "--output", str(upstream_dir),
        "--sample-rate", str(case["sample_rate"]),
        "--filter-len", str(case["filter_len"]),
        "--azimuth", str(case["azimuth"]),
        "--itd", str(case["itd"]),
        "--ild", str(case["ild"]),
        "--ild-alpha", str(case["ild_alpha"]),
    ]
    run([str(oracle), "--mode", "xtc", *command_args])
    local_args = command_args.copy()
    local_args[1] = str(local_dir)
    run([str(local), "--dump-xtc-filters", *local_args])

    channel_results = {}
    status = "PASS"
    for channel in ("direct", "cross"):
        upstream = np.fromfile(upstream_dir / f"xtc_{channel}.f64", dtype=np.float64).astype(np.float32)
        local_data, local_rate = sf.read(
            local_dir / f"xtc_{channel}.wav", dtype="float32", always_2d=False
        )
        if local_rate != case["sample_rate"]:
            raise RuntimeError(f"Local XTC output sample rate mismatch for {name}")
        measured = metrics(upstream, np.asarray(local_data, dtype=np.float32))
        channel_results[channel] = measured
        if not passes(measured):
            status = "FAIL"
    return {
        "name": name,
        "stage": "xtc_filter_generation",
        "status": status,
        "parameters": case,
        "channels": channel_results,
    }


def matrices(tier: str) -> tuple[list[dict], list[dict]]:
    nae = [
        {"name": "nae_impulse_256x5", "fixture": "impulse", "block": 256, "covsteps": 5},
        {"name": "nae_noise_256x5", "fixture": "noise", "block": 256, "covsteps": 5},
        {"name": "nae_near_isotropic", "fixture": "near_isotropic", "block": 256, "covsteps": 5},
    ]
    xtc = [
        {"name": "xtc_48k_4097_recommended", "sample_rate": 48000, "filter_len": 4097,
         "azimuth": 27, "itd": 230, "ild": 18.0, "ild_alpha": 2.0},
    ]
    if tier == "full":
        nae.extend([
            {"name": "nae_mono_64x1", "fixture": "mono", "block": 64, "covsteps": 1},
            {"name": "nae_antiphase_512x20", "fixture": "antiphase", "block": 512, "covsteps": 20},
            {"name": "nae_gain_minus12", "fixture": "noise", "block": 256, "covsteps": 5,
             "gain_main_db": -12.0, "gain_amb_db": -12.0},
            {"name": "nae_gain_plus6", "fixture": "noise", "block": 256, "covsteps": 5,
             "gain_main_db": 6.0, "gain_amb_db": 6.0},
        ])
        xtc.extend([
            {"name": "xtc_44k1_3763", "sample_rate": 44100, "filter_len": 3763,
             "azimuth": 27, "itd": 230, "ild": 18.0, "ild_alpha": 2.0},
            {"name": "xtc_88k2_7527_recommended", "sample_rate": 88200, "filter_len": 7527,
             "azimuth": 27, "itd": 230, "ild": 18.0, "ild_alpha": 2.0},
            {"name": "xtc_96k_8193_recommended", "sample_rate": 96000, "filter_len": 8193,
             "azimuth": 10, "itd": 80, "ild": 3.0, "ild_alpha": 1.0},
            {"name": "xtc_48k_4097", "sample_rate": 48000, "filter_len": 4097,
             "azimuth": 20, "itd": 180, "ild": 10.0, "ild_alpha": 1.8},
        ])
    return nae, xtc


def unsafe_domain_test(oracle: Path, root: Path) -> dict:
    output = root / "unsafe_xtc"
    result = subprocess.run([
        str(oracle), "--mode", "xtc", "--output", str(output),
        "--sample-rate", "48000", "--filter-len", "256", "--azimuth", "27",
        "--itd", "237", "--ild", "18", "--ild-alpha", "2",
    ], text=True, capture_output=True, timeout=30)
    refused = result.returncode != 0 and "Refusing undefined upstream XTC domain" in result.stderr
    return {
        "name": "upstream_unsafe_xtc_refused",
        "status": "PASS" if refused else "FAIL",
        "returncode": result.returncode,
        "stderr": result.stderr,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--oracle", type=Path)
    parser.add_argument("--local", type=Path)
    parser.add_argument("--tier", choices=("smoke", "full"), default="smoke")
    parser.add_argument("--work-dir", type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()

    self_test = comparator_self_test()
    if args.self_test:
        print(json.dumps(self_test, indent=2, sort_keys=True))
        return 0 if self_test["status"] == "PASS" else 1
    if args.oracle is None or args.local is None:
        parser.error("--oracle and --local are required unless --self-test is used")
    if not args.oracle.is_file() or not args.local.is_file():
        parser.error("oracle and local driver executables must exist")

    temporary = None
    if args.work_dir is None:
        temporary = tempfile.TemporaryDirectory(prefix="natambio-parity-")
        root = Path(temporary.name)
    else:
        root = args.work_dir
        root.mkdir(parents=True, exist_ok=True)

    nae_cases, xtc_cases = matrices(args.tier)
    results = [compare_nae_case(args.oracle, args.local, root, case) for case in nae_cases]
    results.extend(compare_xtc_case(args.oracle, args.local, root, case) for case in xtc_cases)
    results.append(unsafe_domain_test(args.oracle, root))
    report = {
        "schema": 1,
        "upstream_commit": UPSTREAM_COMMIT,
        "tier": args.tier,
        "comparison": "strict_index_aligned_no_automatic_lag_search",
        "limits": STRICT_LIMITS.__dict__,
        "comparator_self_test": self_test,
        "cases": results,
    }
    report["executed_cases"] = len(results)
    report["failed_cases"] = sum(case["status"] != "PASS" for case in results)
    report["status"] = "PASS" if (
        self_test["status"] == "PASS" and results and report["failed_cases"] == 0
    ) else "FAIL"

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
