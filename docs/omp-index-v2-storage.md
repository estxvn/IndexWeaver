# Storage candidates for omp-index 2.0.0

The selected storage backend is the first-party `scalar75` flat table with a maximum load of 75%. The controlled comparison and accepted regressions are recorded with their source and executable digests. Production qualification applies to the frozen packages identified in the final record. The public API and handle format carry no storage identity. [Storage decision](measurements/engine-selection-x86/README.md) · [Final qualification](omp-index-v2-qualification.md#final-aws-production-qualification)

## Failure properties and integration cost

| Candidate | Allocation and integrity findings | Remaining cost |
| --- | --- | --- |
| Original Robin Hood flat map | The exact SDK pin uses its own C allocation and exposes no injectable PMR interface for the tracked byte budget. The implementation can report overflow when the probing metadata cannot represent the distribution. The pinned original is an exact raw table control. [Original header](https://github.com/martinus/robin-hood-hashing/blob/9145f963d80d6a02f0f96a47758050a89184a3ed/src/include/robin_hood.h) | Archived upstream, and adapting allocator accounting and transaction preparation would carry its own maintenance burden. |
| Historical PMR node map | A direct model with the historical 32-bit integer hash and PMR allocator retained logical data in the Linux allocation sweep. On Windows checked Debug the historical standalone reproducer reaches an allocating _Hash_vec constructor marked noexcept. The same source pattern is present in the installed STL 14.52 headers. [Historical CI job](https://github.com/estxvn/IndexWeaver/actions/runs/38840589037/job/116779512168), [MSVC STL source](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash) | The checked allocation path can terminate before the adapter has a chance to return an error. A node allocation per new association also complicates an allocation-free multi-table commit. |
| Maintained unordered_dense v5.3.3 | The pinned MIT implementation has separate packed values and an index. Its reserve and growth paths build a new bucket allocation before publishing the new index, and growth removes an appended value if bucket allocation fails. Linux allocation sweeps passed. Its default PMR values container is std::vector. A Win32 MSVC 19.52 checked Debug constructor probe terminated with zero allocations permitted. This matches the allocating checked-vector constructor marked noexcept. [Pinned header](https://github.com/martinus/unordered_dense/blob/7c58a8b7a48e790fe72f6508eb3b46317cbba9d5/include/ankerl/unordered_dense.h), [MSVC vector source](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/vector) | A values container or toolchain that can surface allocation failure with checked iterators intact still needs evaluation, together with a two-direction commit after reserve. |
| Boost.Unordered flat map | The maintained allocator-aware open-addressing table is a separate candidate. Its documented insertion threshold can decrease after erasure at high load. The batch remap algorithm would need verified headroom for reinsertions or a different preparation contract. [Boost flat-map reference](https://www.boost.org/doc/libs/latest/libs/unordered/doc/html/unordered/reference/unordered_flat_map.html), [rehash threshold](https://www.boost.org/doc/libs/latest/libs/unordered/doc/html/unordered/buckets.html) | Reviewed via the published contract. Local compilation, throughput, allocation injection and dependency overhead comparison remain pending. |
| First-party flat table | One PMR allocation per table growth, nine requested bytes per physical slot for pair payloads, up to 75% occupancy, byte fingerprints and backward-shift deletion. All key bits participate in equality. Allocation occurs in preflight and both phases can run with MSVC checked iterators. Commit, clear and destruction are allocation-free. | The custom table owns correctness and performance maintenance. Some forward miss cases exceed the historical raw-table performance flag. The production candidate retained this design. |

The candidate retains table slabs on clear and frees them on destruction. Shrink publishes both replacements only after all allocations succeed. A forward slab may remain larger after a failed reverse reservation. Table statistics reflect the live requested slab size, while the manager's budget also covers allocations simultaneously alive during rebuild and batch scratch. A one-million-scale bijection owns two tables. At 1,048,576 pairs those slabs request 36 MiB combined. Two such staged records request 72 MiB before owner metadata and scratch are added.

## Measurements

The [Linux x64 CSV](measurements/storage-linux-x64.csv) records 400 fresh benchmark processes and 2,200 phase rows. The [Windows x86 CSV](measurements/storage-windows-x86.csv) adds 240 processes and 1,320 phase rows using three of the same seeds. The matrix combines 100, 1,000, 10,000, 100,000 and 1,000,000 entries, dense and sparse IDs, reservation and growth, four table implementations, and shuffle seeds 2026 through 2030. Both traces measured the first-party table with fingerprints and in-place updates. The original Robin Hood and historical-style PMR wrappers are raw storage controls. Some update and removal call paths differ from the historical registries, and both omit the old registry and Pawn bridges. The [historical audit](omp-index-v2-audit.md#historical-performance-evidence) links the exact historical engines and results.

The run used an Intel Core i5-13420H, Ubuntu 24.04.5 in Docker Desktop/WSL2 kernel 6.18.58.1, and GCC 13.3.0 with C++20, -O3, -DNDEBUG and -flto. Other work on the host can affect timings. Each point workload uses validated hit and miss checksums with the same input order for all candidates on that host. The table below reports medians of five process-level means, in ns per operation, for sparse reserved workloads. The final column measures each map's live requested bytes after insertion, excluding object and allocator overhead and operation input.

| Rows | Candidate | Insert | Hit | Miss | Update | Erase | Requested bytes |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 10,000 | First-party | 16.44 | 9.05 | 14.97 | 10.02 | 18.92 | 147,456 |
| 10,000 | Historical PMR shape | 42.73 | 12.00 | 20.60 | 14.17 | 24.89 | 242,184 |
| 10,000 | Original Robin Hood | 16.14 | 12.64 | 5.17 | 12.87 | 10.38 | unavailable |
| 10,000 | unordered_dense | 9.81 | 4.03 | 3.34 | 3.83 | 5.20 | 170,112 |
| 100,000 | First-party | 16.34 | 7.02 | 10.53 | 9.93 | 13.59 | 2,359,296 |
| 100,000 | Historical PMR shape | 53.92 | 15.64 | 24.24 | 15.63 | 26.72 | 2,463,176 |
| 100,000 | Original Robin Hood | 20.18 | 17.78 | 8.77 | 18.81 | 14.69 | unavailable |
| 100,000 | unordered_dense | 10.09 | 5.38 | 4.74 | 5.39 | 6.34 | 1,520,896 |
| 1,000,000 | First-party | 23.03 | 20.54 | 16.09 | 25.46 | 37.60 | 18,874,368 |
| 1,000,000 | Historical PMR shape | 170.90 | 55.73 | 70.54 | 50.13 | 66.77 | 24,450,584 |
| 1,000,000 | Original Robin Hood | 27.08 | 24.79 | 9.00 | 26.56 | 26.59 | unavailable |
| 1,000,000 | unordered_dense | 36.04 | 20.30 | 16.75 | 19.98 | 22.78 | 19,534,336 |

At one million rows, the first-party table used about 23% fewer requested bytes than the historical PMR model and had a 21.5 ns/op higher erase cost than its own miss cost. Its miss mean was about 1.79× the original Robin Hood result and explicitly exceeds the proposed 20% review threshold. Dense used about 36% fewer requested bytes than the first-party table at 100,000 rows and was faster across that recorded workload. These observations motivated the subsequent exploration of probing and the checked-allocation comparison.

In the Windows x86 run, compiled with MSVC 19.52 using `/O2 /GL`, one million sparse reserved lookups had hit and miss medians of 22.01 and 21.32 ns for the first-party table, 30.77 and 11.57 ns for Robin Hood, 36.41 and 37.75 ns for historical-style PMR, and 33.74 and 31.24 ns for `unordered_dense`. Linux x64 and Windows x86 differ in toolchain, architecture and workload timings, so compare candidates within each run.

The CSV records phase elapsed time, requested live and peak bytes where available, and Linux process peak RSS including inputs and the allocator. Throughput is operations divided by phase elapsed seconds. The p50/p95/p99 fields refer to the average ns per operation within timed blocks of up to 16 or 256 operations. They show short-run variability and include timer overhead. Use the reported block count to assess whether a percentile is informative at small sizes. These fields are not individual-operation latencies, native transition measurements, or the maximum-batch time gate.

### Paired probe optimization

Three experiments kept the same flat storage layout, hash distribution, allocation budget and logical commit rules. The comparator alternated candidate order with the seed and verified identical phase checksums. Each platform and variant used 84 processes covering two builds, seven seeds, three table sizes from 10,000 to 1,000,000, and dense and sparse reserved inputs. Aggregate medians below are representative points from each run.

| Experiment | Observed gain | Observed cost | Decision |
| --- | --- | --- | --- |
| Scan tag and empty bytes in machine-word groups from the first slot | Linux x86 sparse misses at one million rows fell from 22.89 to 16.48 ns/op. | Linux x86 sparse hits rose from 35.71 to 64.97 ns/op. Linux x64 also regressed on large-table hits. | Retain as an experiment. |
| Scalar home-slot check followed by a grouped scan | Linux x86 at 100,000 sparse rows, misses fell from 11.13 to 9.65 ns/op while hits went from 8.02 to 7.86. | Windows x86 at one million dense rows, misses fell from 43.29 to 42.06 ns/op while hits rose from 50.37 to 65.41. | Keep the existing scalar probe for cross-platform use. |
| Scalar comparison of the fingerprint before the empty marker | Linux x64 hits at one million sparse rows fell from 20.73 to 18.11 ns/op. | Windows x86 10,000 dense misses rose from 37.18 to 43.35 ns/op. At one million sparse rows they changed from 48.84 to 49.44. | Keep the existing scalar probe. |

The two grouped versions passed the engine transaction, failpoint, reference-model and collision tests on Linux x86 and x64. The tests and trace checksums establish correctness within this coverage. The performance differences justify retaining the simpler probe for the current candidate. Group comparisons use GCC 13.3 on Ubuntu under WSL2 and MSVC 19.52 on Windows, with optimized 32-bit and 64-bit builds as indicated. Compare values within the same paired run because host load varied. [Raw grouped scan](measurements/probe-word-linux.csv), [raw hybrid scan on Linux](measurements/probe-hybrid-linux.csv), [raw hybrid scan on Windows](measurements/probe-hybrid-windows-x86.csv), [raw scalar comparison on Linux](measurements/probe-tagfirst-linux.csv), [raw scalar comparison on Windows](measurements/probe-tagfirst-windows-x86.csv)

### Exact historical engine trace on Linux x86

The new driver runs the frozen historical benchmark at `21a841e` with an adapter for the current pair engine. The same executable exercises the original v1 fast and dynamic categories, the actual historical PMR registry in both modes, and the current engine in both modes. All six configurations use the same insertion, hit, miss, update and removal trace. Both bijections also run inverse lookups. The historical v2 process emits a separate handle-churn measurement. The comparison excludes Pawn and uses the v1 fast path as the forward baseline. The trace ran 240 fresh processes and recorded 1,640 raw phase rows on GCC 13.3, Ubuntu/WSL2, CPU 9. The aggregate reports five repetitions of each fixed trace. [Raw measurements](measurements/history-engine-linux-x86.csv)

Median ns/op with one million shuffled sparse IDs, at reserved capacity.

| Engine | Insert | Hit | Miss | Update | Remove |
| --- | ---: | ---: | ---: | ---: | ---: |
| IndexWeaver 1.1 fast | 32.79 | 28.59 | 9.93 | 33.31 | 30.60 |
| IndexWeaver historical v2 direct | 129.84 | 37.12 | 57.71 | 41.02 | 96.01 |
| omp-index direct | 25.78 | 18.15 | 14.75 | 24.29 | 39.64 |
| IndexWeaver historical v2 bidirectional | 267.20 | 40.95 | 65.19 | 472.34 | 358.60 |
| omp-index bidirectional | 64.77 | 17.64 | 14.49 | 176.49 | 101.20 |

The forward miss remained about 49% slower than v1 at one million rows and about 160% slower at 10,000 (13.08 versus 5.03 ns/op). At 100,000 rows the difference was about 11% (10.15 versus 9.14 ns/op). The exact engine trace and raw-table controls motivated the subsequent controlled repeat. The scalar probe ends a miss at an empty slot. The archived Robin Hood implementation can also end a search when its probe metadata rules out the key. The measured benefit of scanning current control bytes in groups came with hit regressions and added hot-path complexity. The one-million direct process high-water RSS was about 26.7 MB for both v1 and omp-index and 28.1 MB for historical v2. These RSS values include runtime and input data. [Original probing implementation](https://github.com/martinus/robin-hood-hashing/blob/9145f963d80d6a02f0f96a47758050a89184a3ed/src/include/robin_hood.h)

Run `python3 benchmarks/run_history.py --history OLD_SOURCE --robin PINNED_HEADER_DIR --build SCRATCH --output history.csv --arch x86` with the pinned historical source extracted to `OLD_SOURCE`. The driver leaves that checkout intact. The recorded CSV SHA-256 is `bcdb69c878c43686c377d679551d65212e69d76f6ddb23564e60ed7dd25add94`.

## Allocation and integrity checks

| Check | Result | Evidence |
| --- | --- | --- |
| First-party Linux x64 | PASS | GCC Release with strict warnings and checked libstdc++ with ASan, UBSan and leak detection. Covered forward and reverse contracts, remap cycles, transactional failures in both directions, failpoint sweeps, seeded reference-map comparison and sustained deletion from a wraparound collision cluster. |
| Historical-style PMR Linux x64 | PASS | 4,096 injection cases on insertion and reservation in the point harness. 1,030 returned allocation failure, 3,066 succeeded, and every case confirmed unchanged prior pairs and storage release. |
| unordered_dense Linux x64 | PASS | Same sweep as PMR. 1,029 returned allocation failure and 3,067 succeeded, with prior pairs and storage release verified. |
| Historical Windows x86 Debug | FAIL | Final archived CI failed checked allocation sweeps. The local follow-up of the unmodified historic standalone executable was blocked at launch by Windows endpoint protection during the audit. |
| Original Robin Hood precise requested bytes and equivalent failpoint sweeps | BLOCKED | The pinned table does not use the PMR resource used for comparison. |
| Dense and PMR raw Win32 Release allocation sweeps | PASS | The PMR control returned 920 injected failures and 3,176 successes. Dense returned 1,036 failures and 3,060 successes. Prior pairs and allocation release were verified in each case. |
| Dense default PMR constructor, Win32 checked Debug | FAIL | Allocation budget 0 invoked `std::terminate` before the catch. Budgets 1, 2 and 99 succeeded. In Release all four budgets constructed an empty map. The subprocess reports termination with exit 86 and leaves checked iterators enabled. [Probe output](measurements/runtime-groups-x86/windows-x86-dense-constructor.txt) |
| Final backend selection | COMPLETE | The controlled x86 matrix selected the first-party scalar 75% table. The historical miss and removal regressions are documented. Existing server-native timing covers the first-party table. The final adversarial audit and qualification are separate gates. [Controlled decision](measurements/engine-selection-x86/README.md) · [Pawn measurements](measurements/pawn-x86/README.md) |

## Reproduce

The optional benchmark pins the exact SDK Robin Hood dependency and unordered_dense v5.3.3. Normal standalone engine tests remain dependency-free.

~~~
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release -DOMP_INDEX_BUILD_COMPONENT=OFF -DOMP_INDEX_BUILD_BENCHMARKS=ON -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON
cmake --build build-perf --target omp_index_storage_bench
python3 benchmarks/run_storage.py build-perf/omp_index_storage_bench storage.csv
build-perf/omp_index_storage_bench --faults pmr
build-perf/omp_index_storage_bench --faults dense
~~~

The Linux recorded executable hash is 0b60329c39f88e30476ba08fe7ead7362c4bf1dc244ba4ea849f884d84f8366c. The LF CSV SHA-256 is 3ad19a56117181099578c0b5ad608e836f2384041747ff449fe9b6fcb7356200. The allocator sweep CLI is a comparative control run for the candidates on Linux or the tested Release toolchain. The standalone core's checked-target allocation tests remain enabled.

To repeat the Windows constructor probe, configure the benchmark target as Win32 and build it in Debug and Release with the ordinary checked iterator settings. Run each executable in a separate process with `--probe-dense-ctor 0`, then with `1`, `2` and `99`. Capture process status independently.

To repeat a probe experiment, build the benchmark at `6232f4d`, apply one experiment patch with `git apply --unidiff-zero` in a disposable checkout at that commit, then build again with the same options and architecture. Run the comparator with the output CSV, architecture label, baseline executable and candidate executable. Each additional architecture uses the same three arguments. [Probe patches and comparator](../benchmarks/probes)
