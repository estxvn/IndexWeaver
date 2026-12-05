# Pawn lookup measurements on open.mp x86

On November 30, 2026, the benchmark ran the Release development candidate on the Windows and Linux x86 archives of open.mp v1.6.7.3218. Each platform produced 210 validated samples covering 100, 1,000, 10,000 and 100,000 mappings. The Windows runs used MSVC 19.52 on Windows 11. The Linux runs used GCC 13.3 in Ubuntu 24.04 on WSL2. Both ran on the same Intel Core i5-13420H host. The [Windows metadata](windows/pawn-benchmark.json) and [Linux metadata](linux/pawn-benchmark.json) identify the tested candidate, compiler binaries and server archives by SHA-256.

## Method

Each sample processes 24,576 deterministic lookups through 12 passes of the same set of 2,048 queries. Every candidate receives the same 75% hit workload in each density. Dense keys start at zero and are consecutive. Sparse keys are spaced by 1,543. The Pawn direct array applies to the dense dataset. Pawn binary search uses sorted keys. The Pawn hash table uses linear probing at no more than 50% load. Linear search runs through 10,000 mappings. Native batch lookup uses 64 rows per call.

Each method is checked row by row before measurement, then checked by sample checksum. Each case has five samples with a rotated method order. The timer covers the Pawn loop, result handling and AMX transitions for native methods. Reserve, load, and validation run outside the timed interval. The measurement unit is a whole sample elapsed time in milliseconds from the Pawn clock. The full row-level samples are retained below. [Fixture and reproducible runner instructions](../../../examples/benchmarks/README.md)

## Observed timings

Values are medians in milliseconds for 24,576 queries. The dense Pawn array and dense point-native columns provide the direct comparison for bounded IDs. The remaining columns use the sparse dataset.

| Platform    | Mappings | Dense array | Dense point native | Sparse linear | Sparse binary | Sparse hash | Sparse point native | Sparse native batch |
| ----------- | -------: | ----------: | -----------------: | ------------: | ------------: | ----------: | ------------------: | ------------------: |
| Windows x86 |      100 |           3 |                  4 |            55 |            14 |           5 |                   4 |                   2 |
| Windows x86 |    1,000 |           8 |                 11 |           582 |            21 |           6 |                   5 |                   1 |
| Windows x86 |   10,000 |           3 |                  4 |         5,995 |            29 |           6 |                   5 |                   2 |
| Windows x86 |  100,000 |           3 |                  5 |             — |            35 |           6 |                   5 |                   2 |
| Linux x86   |      100 |           1 |                  2 |            29 |             8 |           3 |                   3 |                   1 |
| Linux x86   |    1,000 |           2 |                  2 |           271 |            12 |           3 |                   2 |                   1 |
| Linux x86   |   10,000 |           1 |                  3 |         2,649 |            15 |           3 |                   2 |                   1 |
| Linux x86   |  100,000 |           1 |                  3 |             — |            19 |           3 |                   2 |                   1 |

Dense Pawn array lookups had a lower or equal median than individual native lookups in all observed cases. The sparse native batch had the lowest median for these query streams. For example, at 10,000 sparse mappings, the Windows native point and batch samples ranged from 4 to 6 ms and 2 to 3 ms respectively. The Linux native point samples registered 2 ms and the batch ranged from 0 to 1 ms. Windows showed substantial shared-host variation at 1,000 mappings, including 511 to 1,659 ms for sparse linear search. These timings characterize an aggregate workload in one benchmark callback. Fine-grained latency, isolated AMX transition cost, and synchronous update or rehash stalls require dedicated workloads and finer instrumentation.

## Raw samples

| Platform    | 100 mappings                | 1,000 mappings               | 10,000 mappings               | 100,000 mappings               |
| ----------- | --------------------------- | ---------------------------- | ----------------------------- | ------------------------------ |
| Windows x86 | [CSV](windows/pawn-100.csv) | [CSV](windows/pawn-1000.csv) | [CSV](windows/pawn-10000.csv) | [CSV](windows/pawn-100000.csv) |
| Linux x86   | [CSV](linux/pawn-100.csv)   | [CSV](linux/pawn-1000.csv)   | [CSV](linux/pawn-10000.csv)   | [CSV](linux/pawn-100000.csv)   |
