"""Measure full-size Pawn batches inside the official x86 open.mp runtime."""

import argparse
import csv
import json
import math
import os
from pathlib import Path
import platform as host_platform
import re
import shutil
import statistics
import subprocess
import tempfile
import time

from openmp_integration import VERSION, loopback_port, sha256, unpack_verified
from package import PLATFORMS, require_x86


METHODS = (
    "clock_control", "get_many_hits", "get_many_mixed", "get_ids_many",
    "set_many_remap", "remove_many", "set_many_reinsert", "group_read_page",
)
RECORD = re.compile(r"idx-batch-bench: ([a-z_]+),([0-9]+),([0-9]+),([0-9]+),([0-9]+)")
FIELDS = ("method", "sample", "registry_rows", "batch_rows", "elapsed_ms")


def parse_measurements(log, samples):
    if log.count("idx-batch-bench: complete") != 1 or "idx-batch-bench: FAIL" in log:
        raise ValueError("The batch benchmark did not report successful completion")
    rows = [dict(zip(FIELDS, raw, strict=True)) for raw in RECORD.findall(log)]
    keys = {(sample, method) for sample in range(samples) for method in METHODS}
    for row in rows:
        key = (int(row["sample"]), row["method"])
        if key not in keys or int(row["registry_rows"]) != 65536 or int(row["batch_rows"]) != 4096:
            raise ValueError(f"Unexpected batch measurement {row}")
        keys.remove(key)
    if keys:
        raise ValueError("Missing batch measurements")
    return rows


def summarize(rows):
    result = {}
    for method in METHODS:
        timings = sorted(int(row["elapsed_ms"]) for row in rows if row["method"] == method)
        result[method] = {
            "sample_count": len(timings),
            "median_elapsed_ms": statistics.median(timings),
            "p99_elapsed_ms": timings[math.ceil(len(timings) * 0.99) - 1],
            "max_elapsed_ms": timings[-1],
            "zero_samples": timings.count(0),
        }
    return result


def run(args, platform, fixture, include):
    server_log = args.evidence / "pawn-batch.log"
    compiler_log = args.evidence / "pawn-batch.pawn.log"
    with tempfile.TemporaryDirectory(prefix="omp-index-batch-bench-") as dirname:
        server = unpack_verified(args.archive, platform, Path(dirname))
        root = server.parent
        for directory in ("gamemodes", "scriptfiles", "components"):
            (root / directory).mkdir(exist_ok=True)
        shutil.copy2(args.component, root / "components" / PLATFORMS[platform])
        result = subprocess.run([
            str(args.pawncc), str(fixture), f"-i{include}", "-d3", "-E+",
            f"-o{root / 'gamemodes/pawn_batch_p99.amx'}", f"IDX_BATCH_SAMPLES={args.samples}",
        ], cwd=root, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90, check=False)
        compiler_log.write_bytes(result.stdout)
        result.check_returncode()
        config = {
            "name": "omp-index isolated batch latency", "announce": False, "enable_query": False,
            "network": {"bind": "127.0.0.1", "port": loopback_port()},
            "artwork": {"enable": False}, "rcon": {"enable": False},
            "pawn": {"main_scripts": ["pawn_batch_p99 1"], "side_scripts": [], "legacy_plugins": []},
        }
        (root / "config.json").write_text(json.dumps(config), encoding="utf-8")
        started = time.monotonic()
        with server_log.open("wb") as out:
            result = subprocess.run(
                [str(server)], cwd=root, stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT,
                creationflags=subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS
                if os.name == "nt" else 0,
                timeout=args.timeout, check=False,
            )
        wall_seconds = time.monotonic() - started
        result.check_returncode()
    return parse_measurements(server_log.read_text(encoding="utf-8", errors="replace"), args.samples), wall_seconds


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for file in ("archive", "component", "pawncc", "evidence"):
        parser.add_argument(f"--{file}", type=Path, required=True)
    parser.add_argument("--samples", type=int, default=128)
    parser.add_argument("--timeout", type=float, default=45)
    args = parser.parse_args()
    if not 100 <= args.samples <= 512 or not 0 < args.timeout <= 120:
        parser.error("Use 100..512 samples and a timeout of at most 120 seconds")
    for file in ("archive", "component", "pawncc", "evidence"):
        setattr(args, file, getattr(args, file).resolve())
    args.evidence.mkdir(parents=True, exist_ok=True)
    platform = "windows-x86" if os.name == "nt" else "linux-x86"
    require_x86(args.component.read_bytes(), platform)
    project = Path(__file__).resolve().parents[1]
    fixture = project / "examples/benchmarks/pawn_batch_p99.pwn"
    include = project / "include"
    rows, elapsed = run(args, platform, fixture, include)
    output = args.evidence / "pawn-batch.csv"
    with output.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=FIELDS, lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    metadata = {
        "platform": platform, "host_os": host_platform.platform(),
        "runtime_version": VERSION, "runtime_sha256": sha256(args.archive),
        "component_sha256": sha256(args.component), "pawncc_sha256": sha256(args.pawncc),
        "script_sha256": sha256(fixture), "include_sha256": sha256(include / "omp_index.inc"),
        "csv_sha256": sha256(output), "timer": "Pawn GetTickCount, integer milliseconds",
        "windows_process_priority": "below_normal" if os.name == "nt" else None,
        "affinity": sorted(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else None,
        "wall_seconds": round(elapsed, 3), "summary": summarize(rows),
    }
    data = json.dumps(metadata, indent=2)
    (args.evidence / "pawn-batch.json").write_text(data + "\n", encoding="utf-8")
    print(data)


if __name__ == "__main__":
    main()
