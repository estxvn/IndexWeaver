"""Run the bounded one-to-many storage matrix in fresh processes."""

import argparse
import csv
import hashlib
import io
import itertools
import json
from pathlib import Path
import platform
import random
import subprocess


IMPLEMENTATIONS = ("flat", "heap", "inline")
SHAPES = ("singleton", "pairs", "hot", "skewed")
PHASES = ("insert", "find_member", "read_page", "move", "erase")


def trace(binary, implementation, shape, rows, seed):
    result = subprocess.run(
        [str(binary), implementation, shape, str(rows), str(seed)],
        capture_output=True, text=True, timeout=20, check=True,
    )
    result_rows = list(csv.DictReader(io.StringIO(result.stdout)))
    if tuple(row["phase"] for row in result_rows) != PHASES:
        raise ValueError("Missing or unexpected group benchmark phases")
    for row in result_rows:
        actual = (row["implementation"], row["shape"], int(row["rows"]), int(row["seed"]))
        if actual != (implementation, shape, rows, seed):
            raise ValueError(f"Unexpected benchmark identity {actual}")
    return result_rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--rows", nargs="+", type=int, default=[1000, 10000, 100000])
    parser.add_argument("--seeds", nargs="+", type=int, default=[2026, 2027, 2028])
    parser.add_argument("--toolchain", required=True)
    parser.add_argument("--notes", default="")
    args = parser.parse_args()
    if any(not 1 <= rows <= 1048576 for rows in args.rows) or any(
        not 0 <= seed < 2**32 for seed in args.seeds
    ):
        parser.error("Use 1..1048576 rows and unsigned 32-bit seeds")
    binary = args.binary.resolve()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    cases = list(itertools.product(args.rows, SHAPES, args.seeds))
    rng = random.Random(201437)
    rng.shuffle(cases)
    all_rows = []
    for rows, shape, seed in cases:
        order = list(IMPLEMENTATIONS)
        rng.shuffle(order)
        reference = None
        for implementation in order:
            observations = trace(binary, implementation, shape, rows, seed)
            check = tuple((row["phase"], row["checksum"], row["page_output_rows"]) for row in observations)
            if reference is None:
                reference = check
            elif check != reference:
                raise ValueError(f"Group trace differs for {implementation}, {shape}, {rows}, {seed}")
            all_rows.extend(observations)
    with args.output.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(all_rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(all_rows)
    meta = {
        "binary_sha256": hashlib.sha256(binary.read_bytes()).hexdigest(),
        "csv_sha256": hashlib.sha256(args.output.read_bytes()).hexdigest(),
        "platform": platform.platform(),
        "toolchain": args.toolchain,
        "rows": args.rows,
        "seeds": args.seeds,
        "cases": len(cases) * len(IMPLEMENTATIONS),
        "raw_observations": len(all_rows),
        "notes": args.notes,
    }
    args.output.with_suffix(".json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(meta, indent=2))


if __name__ == "__main__":
    main()
