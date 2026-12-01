"""Collect paired x86 measurements after the two earlier 24-hour runs finish."""

import argparse
from collections import defaultdict
import csv
from dataclasses import dataclass
from datetime import datetime, timezone
import hashlib
import io
import itertools
import json
from pathlib import Path
import platform
import random
import re
import statistics
import subprocess
import sys

from prepare import VARIANTS


METRICS = (
    "phase", "operations", "elapsed_ns", "checksum", "blocks", "p50_block_ns", "p95_block_ns",
    "p99_block_ns", "live_rows", "slots", "requested_live_bytes", "requested_peak_bytes",
    "allocation_calls",
)
PRIOR_AUDIT_FORMAT = "omp-index-prior-runs-v1"



@dataclass(frozen=True)
class Case:
    name: str
    rows: int
    pattern: str
    capacity: str = "reserve"
    slots: int = 0
    width: str = "word"

    def command(self, seed, erase):
        return [str(self.rows), str(seed), self.pattern, self.capacity, str(self.slots), self.width, erase]


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def archived_interruption(evidence_dir, kind, original):
    """Validate a coordinator-observed stop without fabricating a runner verdict."""
    snapshot_path = evidence_dir / "audit-snapshot.json"
    if not snapshot_path.is_file():
        raise ValueError(f"{kind} lacks a terminal verdict and a coordinator interruption snapshot")
    snapshot = read_json(snapshot_path)
    if snapshot.get("format") != PRIOR_AUDIT_FORMAT:
        raise ValueError("Invalid predecessor audit format")
    record_path = evidence_dir / f"{kind}-interrupted.json"
    launch_path = evidence_dir / f"{kind.split('-')[0]}-launch.json"
    required = [record_path, launch_path, *(evidence_dir / (kind + suffix)
                                            for suffix in (".log", "-pawn.log", "-rss.jsonl"))]
    if original is not None:
        required.append(evidence_dir / f"{kind}.json")
    digests = snapshot.get("files", {})
    if any(not path.is_file() or digests.get(path.name) != sha256(path) for path in required):
        raise ValueError(f"{kind} interruption evidence is missing or changed")

    record = read_json(record_path)
    launch = read_json(launch_path)
    process = snapshot.get("processes", {}).get(kind, {})
    if kind == "windows-x86":
        stopped = (process.get("pid") == launch.get("pid")
                   and process.get("temporary_server_running") is False)
    else:
        stopped = (process.get("container") == launch.get("container")
                   and process.get("state") in ("exited", "dead"))
    runtime = record.get("observed_runtime", {})
    checkpoint = record.get("last_workload_checkpoint", {})
    original_status = "running" if original is not None else None
    if (not stopped or process.get("running") is not False or record.get("process") != process
            or record.get("status") != "interrupted" or record.get("platform") != kind
            or record.get("observed_stopped_utc") != snapshot.get("observed_utc")
            or record.get("original_runner_status") != original_status
            or snapshot.get("continuity", {}).get(kind, {}).get("disposition") != "interrupted"
            or not 0 < checkpoint.get("elapsed_ms", 0) < 86400000 or checkpoint.get("operations", 0) <= 0
            or record.get("requested_seconds") != 86400 or launch.get("duration_seconds") != 86400
            or launch.get("platform") != kind or record.get("component_sha256") != launch.get("component_sha256")
            or not re.fullmatch(r"[a-f0-9]{64}", record.get("component_sha256", ""))
            or not re.fullmatch(r"[\d.]+", runtime.get("version", ""))
            or not re.fullmatch(r"[a-f0-9]{40}", runtime.get("source_commit", ""))):
        raise ValueError(f"{kind} has no supported interrupted disposition")
    return {
        "platform": kind, "status": "interrupted",
        "evidence_sha256": sha256(record_path), "audit_snapshot_sha256": sha256(snapshot_path),
        "component_sha256": record["component_sha256"], "runtime_sha256": None,
        "observed_runtime": runtime, "last_workload_checkpoint": checkpoint,
    }


def old_results(evidence_dir):
    results = []
    for kind in ("windows-x86", "linux-x86"):
        path = evidence_dir / f"{kind}.json"
        data = read_json(path) if path.is_file() else None
        if data is None or data.get("status") == "running":
            results.append(archived_interruption(evidence_dir, kind, data))
            continue
        outcome = data.get("status")
        if data.get("platform") != kind or data.get("requested_seconds") != 86400 or outcome not in ("passed", "failed"):
            raise ValueError(f"{path} is not a final 24-hour verdict")
        if outcome == "passed" and (
            data.get("workload", {}).get("elapsed_seconds", 0) < 86400 or data.get("server_exit_code") != 0
        ):
            raise ValueError(f"{path} does not justify its passing verdict")
        if outcome == "failed" and not data.get("error") and data.get("server_exit_code") in (None, 0):
            raise ValueError(f"{path} lacks evidence of its failure")
        for field in ("component_sha256", "runtime_sha256"):
            if not re.fullmatch(r"[a-f0-9]{64}", data.get(field, "")):
                raise ValueError(f"{path} has no verified {field}")
        results.append({
            "platform": kind,
            "status": outcome,
            "evidence_sha256": sha256(path),
            "component_sha256": data["component_sha256"],
            "runtime_sha256": data["runtime_sha256"],
        })
    return results


def cases_for(profile):
    if profile == "smoke":
        return [Case("equal-rows", 1000, "sparse"), Case("equal-load", 512, "dense", "fixed", 1024),
                Case("growth", 1000, "sparse", "grow", width="wide"),
                Case("synthetic", 448, "sparse", "fixed", 1024)]
    cases = [Case("equal-rows", rows, pattern) for rows, pattern in
             itertools.product((10000, 180000, 1000000), ("dense", "sparse", "stride"))]
    cases.extend(Case("equal-load", 131072, "sparse", "fixed", 262144, width) for width in ("word", "wide"))
    cases.extend(Case("growth", 180000, "sparse", "grow", width=width) for width in ("word", "wide"))
    cases.extend(Case("synthetic", 448, "sparse", "fixed", 1024, width) for width in ("word", "wide"))
    return cases


def executable(directory, variant, *, synthetic=False):
    suffix = "_synthetic" if synthetic else ""
    extension = ".exe" if sys.platform == "win32" else ""
    return directory / f"selection_{variant}{suffix}{extension}"


def benchmark(binary, case, seed, erase):
    run = subprocess.run([str(binary), *case.command(seed, erase)],
                         check=True, capture_output=True, encoding="utf-8", timeout=90)
    result = csv.DictReader(io.StringIO(run.stdout))
    rows = list(result)
    phases = ("insert", "hit", "miss", "update", "churn", "erase")
    if case.capacity != "grow":
        phases = ("reserve", *phases)
    if tuple(result.fieldnames or ()) != METRICS or tuple(row["phase"] for row in rows) != phases:
        raise ValueError(f"{binary.name} emitted an unexpected phase stream")
    if any(int(row["operations"]) <= 0 or int(row["elapsed_ns"]) <= 0 for row in rows):
        raise ValueError(f"{binary.name} emitted an invalid measurement")
    return rows


def compare_case(writer, tests, directory, case, seed, variants, erase_comparison):
    plan = [(variant, "raw") for variant in variants]
    if erase_comparison:
        plan.extend((("scalar75", "lookup-then-erase"), ("scalar75", "resolved")))
    random.Random(seed).shuffle(plan)
    checksum_reference = None
    for variant, erase in plan:
        binary = executable(directory, variant, synthetic=case.name == "synthetic")
        result = benchmark(binary, case, seed, erase)
        checksums = [(row["phase"], row["operations"], row["checksum"], row["live_rows"]) for row in result]
        if checksum_reference is None:
            checksum_reference = checksums
        elif checksums != checksum_reference:
            raise ValueError(f"Trace divergence in {case.name}, {variant}, seed {seed}")

        for row in result:
            record = {
                "test": case.name, "rows": case.rows, "pattern": case.pattern, "capacity": case.capacity,
                "fixed_slots": case.slots, "width": case.width, "seed": seed, "variant": variant,
                "erase_model": erase, **row,
            }
            writer.writerow(record)
            key = (case, row["phase"])
            tests[key][variant, erase, seed] = int(row["elapsed_ns"]) / int(row["operations"])


def summary(tests, variants):
    output = []
    for (case, phase), values in sorted(tests.items(), key=lambda item: (repr(item[0][0]), item[0][1])):
        methods = [(variant, "raw", "raw") for variant in variants]
        if phase == "erase":
            methods.append(("scalar75", "resolved", "lookup-then-erase"))
        for variant, model, reference in methods:
            paired = [(time, values["scalar75", reference, seed]) for (name, erase, seed), time in values.items()
                      if name == variant and erase == model and ("scalar75", reference, seed) in values]
            if not paired:
                continue
            output.append({
                **vars(case), "phase": phase, "variant": variant, "erase_model": model,
                "reference_erase_model": reference, "pairs": len(paired),
                "median_ns_per_operation": statistics.median(time for time, _ in paired),
                "reference_median_ns_per_operation": statistics.median(base for _, base in paired),
                "median_paired_change_percent": statistics.median((time / base - 1) * 100 for time, base in paired),
            })
    return output


def now():
    return datetime.now(timezone.utc).isoformat()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--config", default="Release")
    parser.add_argument("--evidence-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--profile", choices=("smoke", "full"), default="full")
    parser.add_argument("--seeds", type=int, nargs="+", default=(2026, 2027, 2028, 2029, 2030))
    args = parser.parse_args()
    if len(set(args.seeds)) != len(args.seeds) or not all(0 <= seed <= 0xffffffff for seed in args.seeds):
        parser.error("Expected distinct unsigned 32-bit seeds")
    try:
        old = old_results(args.evidence_dir)
    except (OSError, ValueError) as error:
        parser.error(f"Earlier qualification prerequisites are missing or invalid: {error}")
    build_info = (args.build / f"build-info-{args.config}.txt").read_text(encoding="utf-8")
    if not re.search(r"(?m)^source_commit=[a-f0-9]{40}$", build_info):
        parser.error("Reconfigure with the exact source commit in OMP_INDEX_ENGINE_SOURCE_COMMIT")

    directory = (args.build / "bin" / args.config).resolve()
    variants = tuple(VARIANTS)
    binaries = [executable(directory, variant, synthetic=synthetic)
                for variant in variants for synthetic in (False, True)]
    manifest = args.output / "metadata.json"
    raw = args.output / "raw.csv"
    report = args.output / "paired-summary.json"
    if any(path.exists() for path in (manifest, raw, report)):
        parser.error("Use a fresh output directory to preserve earlier measurements")
    args.output.mkdir(parents=True, exist_ok=True)
    metadata = {
        "status": "running", "started_utc": now(),
        "platform": "windows-x86" if sys.platform == "win32" else "linux-x86",
        "host": platform.platform(), "build_info": build_info,
        "earlier_runs": old, "seeds": args.seeds, "profile": args.profile,
        "binaries": {path.name: sha256(path) for path in binaries},
        "headers": {variant: sha256(args.build / "generated" / variant / "core" / "flat_table.hpp")
                    for variant in variants},
        "verified": [],
    }
    manifest.write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    fields = ("test", "rows", "pattern", "capacity", "fixed_slots", "width", "seed", "variant",
              "erase_model", *METRICS)
    cases = list(itertools.product(cases_for(args.profile), args.seeds))
    random.Random(217726).shuffle(cases)
    tests = defaultdict(dict)
    try:
        for binary in binaries:
            result = subprocess.run([str(binary), "--check"], check=True, capture_output=True,
                                    encoding="utf-8", timeout=30)
            if result.stdout.strip() != "OK":
                raise ValueError(f"Incorrect fault check result for {binary.name}")
            metadata["verified"].append(binary.name)
        with raw.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=fields, lineterminator="\n")
            writer.writeheader()
            for case, seed in cases:
                erase_compare = case.name == "equal-rows" and case.pattern == "sparse"
                compare_case(writer, tests, directory, case, seed, variants, erase_compare)
                stream.flush()
        report.write_text(json.dumps(summary(tests, variants), indent=2) + "\n", encoding="utf-8")
        metadata.update(status="passed", raw_sha256=sha256(raw), summary_sha256=sha256(report),
                        paired_cases=len(cases))
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        metadata.update(status="failed", error=str(error))
        if isinstance(error, subprocess.CalledProcessError) and error.stderr:
            metadata["subprocess_stderr"] = error.stderr
        raise
    finally:
        metadata["finished_utc"] = now()
        manifest.write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
