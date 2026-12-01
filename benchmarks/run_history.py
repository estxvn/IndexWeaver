"""Run the original, historical, and current pair engines on the exact historical trace."""

import argparse
import csv
import itertools
import os
from pathlib import Path
import random
import subprocess


ENGINES = ("v1fast", "v1slow", "v2", "v2reverse", "current", "currentreverse")


def compile_benchmark(args):
    project = Path(__file__).resolve().parents[1]
    history = args.history.resolve()
    build = args.build.resolve()
    build.mkdir(parents=True, exist_ok=True)
    original = (history / "benchmarks" / "benchmark.cpp").read_text(encoding="utf-8")
    replacements = (
        ('#include "registry.hpp"', '#include "registry.hpp"\n#include "history_adapter.hpp"'),
        ('if(name=="v2reverse") {', 'if(name=="v2reverse" || name=="currentreverse") {'),
        ('else if(name=="robin")',
         'else if(name=="current" || name=="currentreverse") {'
         'CurrentIndex r(name=="currentreverse");run(r,name,n,repeat,random);}\n'
         '    else if(name=="robin")'),
    )
    for anchor, new in replacements:
        if original.count(anchor) != 1:
            raise ValueError("Use the historical benchmark from commit 21a841e")
        original = original.replace(anchor, new)
    wrapper = build / "comparison.cpp"
    wrapper.write_text(original, encoding="utf-8")
    binary = build / "compare_engines"
    subprocess.run([
        args.cxx, "-m32" if args.arch == "x86" else "-m64", "-std=c++20",
        "-O3", "-DNDEBUG", "-flto", "-I", str(history / "src"),
        "-I", str(history / "benchmarks"), "-I", str(project / "src"),
        "-I", str(project / "benchmarks"), "-isystem", str(args.robin.resolve()),
        str(wrapper), str(history / "src" / "registry.cpp"),
        str(history / "src" / "manager.cpp"),
        str(history / "benchmarks" / "baseline" / "mapper_store.cpp"),
        str(project / "src" / "core" / "index.cpp"), "-o", str(binary),
    ], check=True)
    return binary


def measure(binary, args):
    args.output.parent.mkdir(parents=True, exist_ok=True)
    order = list(itertools.product(args.rows, range(args.repeats), (0, 1)))
    random.Random(214).shuffle(order)
    with args.output.open("w", encoding="utf-8", newline="") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow(("arch", "engine", "rows", "repeat", "pattern", "phase",
                         "mean_ns", "checksum", "requested_live", "rss_hwm"))
        for rows, repeat, shuffled in order:
            trace = list(ENGINES)
            random.Random(repeat).shuffle(trace)
            for engine in trace:
                output = subprocess.check_output([
                    str(binary), engine, str(rows), str(repeat), str(shuffled)
                ], text=True)
                records = list(csv.reader(output.splitlines()))
                if not records or any(len(record) != 9 or record[0] != engine for record in records):
                    raise RuntimeError(f"Unexpected output from {engine}")
                writer.writerows((args.arch, *record) for record in records)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--history", type=Path, required=True, help="Extracted source at 21a841e")
    parser.add_argument("--robin", type=Path, required=True, help="Directory with pinned robin_hood.h")
    parser.add_argument("--build", type=Path, required=True, help="Disposable generated-source directory")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--arch", choices=("x86", "x64"), default="x86")
    parser.add_argument("--cxx", default=os.environ.get("CXX", "g++"))
    parser.add_argument("--rows", type=int, nargs="+", default=(1000, 10000, 100000, 1000000))
    parser.add_argument("--repeats", type=int, default=5)
    args = parser.parse_args()
    if args.repeats <= 0 or any(not 1 <= rows <= 1000000 for rows in args.rows):
        parser.error("Use positive repetitions and 1 to 1,000,000 rows")
    measure(compile_benchmark(args), args)


if __name__ == "__main__":
    main()
