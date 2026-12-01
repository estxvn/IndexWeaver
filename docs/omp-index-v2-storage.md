# Storage candidates for omp-index 2.0.0

The approved index core currently exercises a first-party flat-table candidate. The final storage decision stays open until checked-allocation behavior and comparable x86 runtime performance support it. The public API and handle format carry no storage identity.

## Failure properties and integration cost

| Candidate | Allocation and integrity findings | Remaining cost |
| --- | --- | --- |
| Original Robin Hood flat map | The exact SDK pin uses its own C allocation and exposes no injectable PMR interface for the tracked byte budget. The implementation can report overflow when the probing metadata cannot represent the distribution. The pinned original is an exact raw table control. [Original header](https://github.com/martinus/robin-hood-hashing/blob/9145f963d80d6a02f0f96a47758050a89184a3ed/src/include/robin_hood.h) | Archived upstream, and adapting allocator accounting and transaction preparation would carry its own maintenance burden. |
| Historical PMR node map | A direct model with the historical 32-bit integer hash and PMR allocator retained logical data in the Linux allocation sweep. On Windows checked Debug the historical standalone reproducer reaches an allocating _Hash_vec constructor marked noexcept. The same source pattern is present in the installed STL 14.52 headers. [Historical CI job](https://github.com/estxvn/IndexWeaver/actions/runs/38840589037/job/116779512168), [MSVC STL source](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash) | The checked allocation path can terminate before the adapter has a chance to return an error. A node allocation per new association also complicates an allocation-free multi-table commit. |
| Maintained unordered_dense v5.3.3 | The pinned MIT implementation has separate packed values and an index. Its reserve and growth paths build a new bucket allocation before publishing the new index, and growth removes an appended value if bucket allocation fails. Linux allocation sweeps passed. Its default PMR values container is std::vector. Inspection shows the checked allocator-taking MSVC vector constructor can allocate a proxy while marked noexcept. [Pinned header](https://github.com/martinus/unordered_dense/blob/7c58a8b7a48e790fe72f6508eb3b46317cbba9d5/include/ankerl/unordered_dense.h), [MSVC vector source](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/vector) | Qualify an alternative values container or a toolchain strategy with intact checked iterators, and validate two-direction commit after reserve. The MSVC checked risk is a source finding for this candidate. |
| Boost.Unordered flat map | The maintained allocator-aware open-addressing table is a separate candidate. Its documented insertion threshold can decrease after erasure at high load. The batch remap algorithm would need verified headroom for reinsertions or a different preparation contract. [Boost flat-map reference](https://www.boost.org/doc/libs/latest/libs/unordered/doc/html/unordered/reference/unordered_flat_map.html), [rehash threshold](https://www.boost.org/doc/libs/latest/libs/unordered/doc/html/unordered/buckets.html) | Reviewed via the published contract. Local compilation, throughput, allocation injection and dependency overhead comparison remain pending. |
| First-party flat table candidate | One PMR allocation per table growth, nine requested bytes per physical slot on the qualified toolchains, up to 75% occupancy, byte fingerprints and backward-shift deletion. All key bits participate in equality. Allocation occurs in preflight and both phases can run with MSVC checked iterators. The core performs no allocations during commit, clear, or destruction. | The custom table owns correctness and performance maintenance. Some forward miss cases exceed the historical raw-table performance flag. The runtime and performance gates remain open. |

The candidate retains table slabs on clear and frees them on destruction. Shrink publishes both replacements only after all allocations succeed. A forward slab may remain larger after a failed reverse reservation. Table statistics reflect the live requested slab size, while the manager's budget also covers allocations simultaneously alive during rebuild and batch scratch. A one-million-scale bijection owns two tables. At 1,048,576 pairs those slabs request 36 MiB combined. Two such staged records request 72 MiB before owner metadata and scratch are added.

## Measurements

The [raw Linux x64 CSV](measurements/storage-linux-x64.csv) records 400 fresh benchmark processes and 2,200 phase rows. The matrix combines 100, 1,000, 10,000, 100,000 and 1,000,000 entries, dense and sparse IDs, reservation and growth, four table implementations, and shuffle seeds 2026 through 2030. A bijection or native call adds behavioral guarantees outside this point-operation trace. The archived Robin Hood map and the historical-style PMR node map here omit the old registry and Pawn bridges. The [historical audit](omp-index-v2-audit.md#historical-performance-evidence) links the exact historical source and results.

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

At one million rows, the first-party table used about 23% fewer requested bytes than the historical PMR model and had a 21.5 ns/op higher erase cost than its own miss cost. Its miss mean was about 1.79× the original Robin Hood result and explicitly exceeds the proposed 20% review threshold. Dense used about 36% fewer requested bytes than the first-party table at 100,000 rows and was faster across that recorded workload. The comparison motivates keeping both candidates open rather than freezing the source implementation as the production backend.

The CSV records phase elapsed time, requested live and peak bytes where available, and Linux process peak RSS including inputs and the allocator. Throughput is operations divided by phase elapsed seconds. The p50/p95/p99 fields refer to the average ns per operation within timed blocks of up to 16 or 256 operations. They show short-run variability and include timer overhead. Use the reported block count to assess whether a percentile is informative at small sizes. These fields are not individual-operation latencies, native transition measurements, or the maximum-batch time gate.

## Allocation and integrity checks

| Check | Result | Evidence |
| --- | --- | --- |
| First-party Linux x64 | PASS | GCC Release with strict warnings and checked libstdc++ with ASan, UBSan and leak detection. Covered forward and reverse contracts, remap cycles, transactional failures in both directions, failpoint sweeps, seeded reference-map comparison and sustained deletion from a wraparound collision cluster. |
| Historical-style PMR Linux x64 | PASS | 4,096 injection cases on insertion and reservation in the point harness. 1,030 returned allocation failure, 3,066 succeeded, and every case confirmed unchanged prior pairs and storage release. |
| unordered_dense Linux x64 | PASS | Same sweep as PMR. 1,029 returned allocation failure and 3,067 succeeded, with prior pairs and storage release verified. |
| Historical Windows x86 Debug | FAIL | Final archived CI failed checked allocation sweeps. The local follow-up of the unmodified historic standalone executable was blocked at launch by Windows endpoint protection during the audit. |
| Original Robin Hood precise requested bytes and equivalent failpoint sweeps | BLOCKED | The pinned table does not use the PMR resource used for comparison. |
| Dense checked MSVC qualification, Boost fault tests, x86 server-native timings and comparative long-run results | PENDING | Requires equivalent checked storage preparation and the corresponding runtime experiments. |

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
