import csv
import itertools
import pathlib
import random
import statistics
import subprocess
import sys


output, *paths = sys.argv[1:]
if not paths or len(paths) % 3:
    raise SystemExit("usage: compare.py OUT.csv ARCH SCALAR.EXE CANDIDATE.EXE [ARCH ...]")
with pathlib.Path(output).open("w", encoding="utf-8", newline="") as stream:
    for architecture, scalar_path, candidate_path in zip(paths[::3], paths[1::3], paths[2::3]):
        candidates = (scalar_path, candidate_path)
        cases = list(itertools.product((10000, 100000, 1000000), ("dense", "sparse"), range(2026, 2033)))
        random.Random(9382).shuffle(cases)
        measurements = {}
        for rows, key_pattern, seed in cases:
            results = []
            order = [0, 1]
            random.Random(seed).shuffle(order)
            for version in order:
                result = subprocess.check_output(
                    (candidates[version], "flat", str(rows), str(seed), key_pattern, "reserve"),
                    text=True,
                )
                parsed = list(csv.DictReader(result.splitlines()))
                results.append((version, parsed))
            if [(r["phase"], r["checksum"]) for r in results[0][1]] != [
                (r["phase"], r["checksum"]) for r in results[1][1]
            ]:
                raise SystemExit("candidate checksum mismatch")
            for version, parsed in results:
                for row in parsed:
                    candidate = ("scalar", "candidate")[version]
                    if stream.tell() == 0:
                        writer = csv.DictWriter(stream, ("architecture", "probe", *row), lineterminator="\n")
                        writer.writeheader()
                    writer.writerow({"architecture": architecture, "probe": candidate, **row})
                    key = rows, key_pattern, row["phase"], candidate
                    measurements.setdefault(key, []).append(int(row["total_ns"]) / int(row["operations"]))
        print(architecture)
        for rows, pattern, phase in itertools.product((10000, 100000, 1000000),
            ("dense", "sparse"), ("hit", "miss", "update", "erase")):
            scalar, word = (statistics.median(measurements[rows, pattern, phase, candidate])
                            for candidate in ("scalar", "candidate"))
            print(f"{rows:7} {pattern:6} {phase:6} {scalar:6.2f} {word:6.2f} {(word/scalar-1)*100:+6.1f}%")
