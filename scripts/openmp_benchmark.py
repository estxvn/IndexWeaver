"""Compare Pawn lookups with omp-index inside the official x86 open.mp server."""

import argparse
import csv
import json
import os
from pathlib import Path
import platform as host_platform
import re
import shutil
import subprocess
import tempfile
import time

from openmp_integration import VERSION, loopback_port, sha256, unpack_verified
from package import PLATFORMS, require_x86


RECORD = re.compile(r"idx-bench: ([01]),([a-z_]+),([0-9]+),([0-9]+),([0-9]+),([0-9]+),([0-9]+)")
FIELDS = ("sparse", "method", "sample", "size", "queries", "elapsed_ms", "checksum")


def validated_rows(output, size, passes, batches, repeats, linear):
    if output.count("idx-bench: complete") != 1 or "idx-bench: FAIL" in output:
        raise ValueError("Benchmark completion marker missing or the workload reported failure")
    rows = [dict(zip(FIELDS, raw, strict=True)) for raw in RECORD.findall(output)]
    seen = set()
    checksums = {}
    expected = set()
    for sparse in ("0", "1"):
        methods = {"pawn_binary", "pawn_hash", "native_get", "native_get_many"}
        if sparse == "0":
            methods.add("pawn_array")
        if linear:
            methods.add("pawn_linear")
        expected.update((sparse, method, str(sample)) for method in methods for sample in range(repeats))
    for row in rows:
        key = (row["sparse"], row["method"], row["sample"])
        if (key not in expected or key in seen or int(row["size"]) != size or
                int(row["queries"]) != passes * batches * 64):
            raise ValueError(f"Unexpected benchmark row {row}")
        seen.add(key)
        if checksums.setdefault(row["sparse"], row["checksum"]) != row["checksum"]:
            raise ValueError(f"Non-equivalent lookup checksum in {row}")
    if seen != expected:
        raise ValueError("Missing benchmark samples")
    return rows


def run_size(args, platform, size):
    output = args.evidence / f"pawn-{size}"
    log = output.with_suffix(".log")
    linear = size <= args.linear_up_to
    with tempfile.TemporaryDirectory(prefix="omp-index-bench-") as dirname:
        server = unpack_verified(args.archive, platform, Path(dirname))
        root = server.parent
        for directory in ("gamemodes", "scriptfiles", "components"):
            (root / directory).mkdir(exist_ok=True)
        shutil.copy2(args.component, root / "components" / PLATFORMS[platform])
        package = Path(__file__).resolve().parents[1]
        compiler = subprocess.run([
            str(args.pawncc), str(package / "examples/benchmarks/pawn_lookup.pwn"),
            f"-i{package / 'include'}", "-d3", "-E+",
            f"-o{root / 'gamemodes/pawn_lookup.amx'}", f"IDX_BENCH_SIZE={size}",
            f"IDX_BENCH_PASSES={args.passes}", f"IDX_BENCH_BATCHES={args.batches}",
            f"IDX_BENCH_REPEATS={args.repeats}", f"IDX_BENCH_RUN_LINEAR={int(linear)}",
        ], cwd=root, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90, check=False)
        output.with_suffix(".pawn.log").write_bytes(compiler.stdout)
        compiler.check_returncode()
        config = {
            "name": "omp-index isolated Pawn benchmark", "announce": False, "enable_query": False,
            "network": {"bind": "127.0.0.1", "port": loopback_port()},
            "artwork": {"enable": False}, "rcon": {"enable": False},
            "pawn": {"main_scripts": ["pawn_lookup 1"], "side_scripts": [], "legacy_plugins": []},
        }
        (root / "config.json").write_text(json.dumps(config), encoding="utf-8")
        started = time.monotonic()
        with log.open("wb") as out:
            result = subprocess.run(
                [str(server)], cwd=root, stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT,
                creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
                timeout=args.timeout, check=False,
            )
        wall_seconds = time.monotonic() - started
        result.check_returncode()
    rows = validated_rows(log.read_text(encoding="utf-8", errors="replace"),
                          size, args.passes, args.batches, args.repeats, linear)
    with output.with_suffix(".csv").open("w", newline="", encoding="utf-8") as raw:
        writer = csv.DictWriter(raw, fieldnames=FIELDS)
        writer.writeheader()
        writer.writerows(rows)
    return {"size": size, "wall_seconds": round(wall_seconds, 3), "rows": len(rows), "linear": linear}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for file in ("archive", "component", "pawncc", "evidence"):
        parser.add_argument(f"--{file}", type=Path, required=True)
    parser.add_argument("--size", type=int, action="append")
    parser.add_argument("--passes", type=int, default=16)
    parser.add_argument("--batches", type=int, default=32)
    parser.add_argument("--repeats", type=int, default=5)
    parser.add_argument("--linear-up-to", type=int, default=10000)
    parser.add_argument("--timeout", type=float, default=120)
    args = parser.parse_args()
    sizes = args.size or [100, 1000, 10000, 100000]
    if (any(not 1 <= size <= 131072 for size in sizes) or
            not 1 <= args.passes <= 512 or not 1 <= args.batches <= 1024 or
            not 1 <= args.repeats <= 100 or args.timeout <= 0):
        parser.error("Choose size 1..131072, passes 1..512, batches 1..1024, repeats 1..100 and a positive timeout")
    for file in ("archive", "component", "pawncc", "evidence"):
        setattr(args, file, getattr(args, file).resolve())
    args.evidence.mkdir(parents=True, exist_ok=True)
    platform = "windows-x86" if os.name == "nt" else "linux-x86"
    require_x86(args.component.read_bytes(), platform)
    metadata = {
        "platform": platform, "host_os": host_platform.platform(), "host_processor": host_platform.processor(),
        "runtime_version": VERSION, "runtime_sha256": sha256(args.archive),
        "component_sha256": sha256(args.component), "pawncc_sha256": sha256(args.pawncc),
        "passes": args.passes, "batches_per_pass": args.batches, "rows_per_batch": 64,
        "repetitions": args.repeats, "hit_percent": 75, "runs": [],
    }
    try:
        for size in sizes:
            metadata["runs"].append(run_size(args, platform, size))
    finally:
        (args.evidence / "pawn-benchmark.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(metadata, indent=2))


if __name__ == "__main__":
    main()
