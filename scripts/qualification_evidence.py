"""Validate measured continuity and exact inputs for the final workload."""

import json
import re
from statistics import median
import zipfile

from download_runtime import sha256
from package import verify_zip


MINIMUM_SECONDS = 86400
RSS_INTERVAL_SECONDS = 15
MAX_RSS_GAP_SECONDS = 45
MAX_TICK_GAP_MS = 5000
HEARTBEAT_JITTER_MS = 15000

PROFILE_LINE = re.compile(
    r"idx-qualification: begin profile=(\d+) pair_rows=(\d+) group_rows=(\d+) "
    r"tick_ms=(\d+) sample_ms=(\d+)\r?$", re.MULTILINE
)
PROFILE_FIELDS = ("profile", "pair_rows", "group_rows", "tick_ms", "sample_ms")
EXPECTED_PROFILE = (1, 16384, 32768, 100, 60000)
SAMPLE_FIELDS = ("elapsed_ms", "ticks", "operations", "moves", "reuses", "capacity",
                 "checks", "hot", "tick_ms", "gap_ms", "pairs_bytes", "groups_bytes")
SAMPLE_LINE = re.compile(
    r"idx-qualification: sample " + " ".join(rf"{field}=(\d+)" for field in SAMPLE_FIELDS) + r"\r?$",
    re.MULTILINE,
)
FINISH_LINE = re.compile(r"idx-runtime: soak complete seconds=(\d+) operations=(\d+)\r?$", re.MULTILINE)


def exact_package(package, stage, platform, expected_commit):
    verify_zip(package, platform)
    with zipfile.ZipFile(package) as archive:
        raw_manifest = archive.read("manifest.json")
    manifest = json.loads(raw_manifest)
    if (manifest.get("commit") != expected_commit
            or manifest.get("source_commit") != expected_commit
            or manifest.get("worktree_dirty") is not False):
        raise ValueError("Qualification requires a package stamped from the requested clean Git commit")
    staged_manifest = stage / "manifest.json"
    if not staged_manifest.is_file() or staged_manifest.read_bytes() != raw_manifest:
        raise ValueError("Staged manifest differs from the verified package")
    files = {file.relative_to(stage).as_posix(): file for file in stage.rglob("*") if file.is_file()}
    files.pop("manifest.json")
    if set(files) != set(manifest["files"]) or any(
        sha256(file) != manifest["files"][name] for name, file in files.items()
    ):
        raise ValueError("The staged payload differs from the verified package")
    return {
        "source_commit": expected_commit,
        "package_sha256": sha256(package),
        "manifest_sha256": sha256(staged_manifest),
        "build": {key: value for key, value in manifest.items() if key != "files"},
    }


def parse_records(marker, pattern, fields, output):
    records = [dict(zip(fields, map(int, match), strict=True)) for match in pattern.findall(output)]
    if not records or len(records) != output.count(marker):
        raise ValueError(f"Missing or malformed workload telemetry for {marker}")
    return records


def rss_summary(samples, process):
    observed = [sample for sample in samples if sample["bytes"] is not None and sample["bytes"] > 0]
    if len(observed) < 2:
        raise ValueError("Missing resident memory samples")
    gaps = {}
    for clock in ("monotonic", "epoch"):
        times = [process[f"{clock}_started_ns"], *(sample[f"{clock}_ns"] for sample in observed),
                 process[f"{clock}_ended_ns"]]
        intervals = [(right - left) / 1e9 for left, right in zip(times, times[1:])]
        if min(intervals) < 0 or max(intervals) > MAX_RSS_GAP_SECONDS:
            raise ValueError(f"{clock} RSS observation gap or clock discontinuity "
                             f"exceeds {MAX_RSS_GAP_SECONDS} seconds")
        gaps[clock] = round(max(intervals), 3)
    process_seconds = process["monotonic_elapsed_ns"] / 1e9
    values = [sample["bytes"] for sample in observed]
    starts = [sample["bytes"] for sample in observed if 60 <= sample["elapsed_seconds"] <= 360]
    tails = [sample["bytes"] for sample in observed if sample["elapsed_seconds"] >= process_seconds - 300]
    summary = {
        "observations": len(observed),
        "missing_samples": len(samples) - len(observed),
        "max_gap_seconds": gaps,
        "peak_bytes": max(values),
    }
    if starts and tails:
        summary["warm_median_bytes"] = median(starts)
        summary["tail_median_bytes"] = median(tails)
        summary["median_change_bytes"] = summary["tail_median_bytes"] - summary["warm_median_bytes"]
    return summary


def verify_workload(output, requested_seconds, result, qualification):
    if qualification and requested_seconds < MINIMUM_SECONDS:
        raise ValueError("Qualification requires at least 24 hours")
    profiles = parse_records("idx-qualification: begin", PROFILE_LINE, PROFILE_FIELDS, output)
    if len(profiles) != 1 or tuple(profiles[0].values()) != EXPECTED_PROFILE:
        raise ValueError("Unexpected qualification workload profile")
    profile = profiles[0]
    samples = parse_records("idx-qualification: sample", SAMPLE_LINE, SAMPLE_FIELDS, output)
    completions = parse_records("idx-runtime: soak complete", FINISH_LINE, ("seconds", "operations"), output)
    first, last = samples[0], samples[-1]
    if (len(samples) < 2 or first["elapsed_ms"] != 0 or first["ticks"] != 0
            or first["checks"] != 1 or len(completions) != 1
            or completions[0]["seconds"] != last["elapsed_ms"] // 1000
            or completions[0]["operations"] != last["operations"]
            or last["elapsed_ms"] < requested_seconds * 1000
            or result["process"]["monotonic_elapsed_ns"] < requested_seconds * 1_000_000_000
            or last["capacity"] < 1 or last["checks"] < 2):
        raise ValueError("Workload completion did not meet elapsed time or checkpoint criteria")

    rates = []
    for sample in samples:
        ticks = sample["ticks"]
        expected_capacity = ticks // 256 + (ticks > 0)
        expected_operations = (3 * 32 + 3 + 8 * 2 + 3 + 2 + 8 * 12) * ticks + (
            2 * (1024 + 992 + 32) + 11) * expected_capacity
        if (sample["moves"] != ticks * 8 or sample["reuses"] != ticks * 8
                or sample["capacity"] != expected_capacity or sample["operations"] != expected_operations
                or not 128 < sample["hot"] <= profile["group_rows"]
                or sample["pairs_bytes"] <= 0 or sample["groups_bytes"] <= 0
                or sample["gap_ms"] > MAX_TICK_GAP_MS):
            raise ValueError("A workload checkpoint disagrees with the model or callback continuity limits")
    for number, (previous, sample) in enumerate(zip(samples, samples[1:]), start=1):
        elapsed = sample["elapsed_ms"] - previous["elapsed_ms"]
        if not 0 < elapsed <= profile["sample_ms"] + HEARTBEAT_JITTER_MS:
            raise ValueError("Workload heartbeat coverage has a gap")
        if sample["checks"] != previous["checks"] + 1 or sample["ticks"] < previous["ticks"]:
            raise ValueError("Wrong workload integrity check or tick sequence")
        if elapsed >= MAX_TICK_GAP_MS and sample["ticks"] == previous["ticks"]:
            raise ValueError("No workload progress between heartbeats")
        if elapsed >= 1000 and number > 1:
            rates.append((sample["operations"] - previous["operations"]) * 1000 / elapsed)
    result["workload"] = {
        "elapsed_seconds": completions[0]["seconds"],
        "elapsed_ms": last["elapsed_ms"],
        "operations": last["operations"],
        "profile": profile,
        "samples": samples,
        "max_callback_gap_ms": max(sample["gap_ms"] for sample in samples),
        "max_timed_callback_ms": max(sample["tick_ms"] for sample in samples),
        "peak_sampled_pair_bytes": max(sample["pairs_bytes"] for sample in samples),
        "peak_sampled_group_bytes": max(sample["groups_bytes"] for sample in samples),
    }
    if rates:
        result["workload"]["steady_operation_rates_per_second"] = {
            "minimum": round(min(rates), 2),
            "median": round(median(rates), 2),
            "maximum": round(max(rates), 2),
            "first_three_median": round(median(rates[:3]), 2),
            "last_three_median": round(median(rates[-3:]), 2),
            "buckets": len(rates),
        }
    if qualification:
        result["memory"] = rss_summary(result["rss_samples"], result["process"])
