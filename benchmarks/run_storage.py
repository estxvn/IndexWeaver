"""Run isolated point-operation benchmark processes and retain raw phase timings."""

import argparse
import csv
import itertools
from pathlib import Path
import random
import subprocess


BACKENDS = ("flat", "pmr", "robin", "dense")
PHASES = ("insert", "hit", "miss", "update", "erase")
FIELDS = (
    "backend", "rows", "seed", "key_distribution", "capacity_policy", "phase",
    "operations", "total_ns", "checksum", "block_count", "block_rows",
    "p50_block_ns_per_op", "p95_block_ns_per_op", "p99_block_ns_per_op",
    "requested_live", "requested_peak", "process_peak_rss",
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--rows", nargs="+", type=int,
                        default=[100, 1000, 10000, 100000, 1000000])
    parser.add_argument("--seeds", nargs="+", type=int,
                        default=[2026, 2027, 2028, 2029, 2030])
    parser.add_argument("--distributions", nargs="+", choices=("dense", "sparse"),
                        default=("dense", "sparse"))
    parser.add_argument("--policies", nargs="+", choices=("reserve", "grow"),
                        default=("reserve", "grow"))
    args = parser.parse_args()
    cases = list(itertools.product(args.rows, args.seeds, args.distributions, args.policies))
    random.Random(201437).shuffle(cases)
    binary = args.binary.resolve()
    args.output.parent.mkdir(parents=True, exist_ok=True)

    with args.output.open("w", newline="", encoding="utf-8") as output:
        writer = csv.DictWriter(output, fieldnames=FIELDS, lineterminator="\n")
        writer.writeheader()
        for rows, seed, distribution, policy in cases:
            order = list(BACKENDS)
            random.Random(seed).shuffle(order)
            for backend in order:
                command = [str(binary), backend, str(rows), str(seed), distribution, policy]
                result = subprocess.run(command, check=True, capture_output=True, text=True)
                reader = csv.DictReader(result.stdout.splitlines())
                measurements = list(reader)
                expected_phases = (("reserve",) if policy == "reserve" else ()) + PHASES
                case = (backend, str(rows), str(seed), distribution, policy)
                if (
                    tuple(reader.fieldnames or ()) != FIELDS
                    or tuple(row["phase"] for row in measurements) != expected_phases
                    or any(tuple(row[key] for key in FIELDS[:5]) != case for row in measurements)
                    or any(int(row["total_ns"]) <= 0 for row in measurements)
                ):
                    raise RuntimeError(f"unexpected benchmark output for {case}")
                writer.writerows(measurements)
            output.flush()


if __name__ == "__main__":
    main()
