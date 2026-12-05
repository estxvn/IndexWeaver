# omp-index 2.0.0 implementation and validation

omp-index 2.0.0 implements 24 natives and six Pawn stocks. Direct, bidirectional and group records share the same free list, 64-bit generations, owner lifecycle and component resource budget. See the [complete API and compatibility matrix](omp-index-v2-api.md), [group architecture](omp-index-v2-groups.md), [storage evaluation](omp-index-v2-storage.md) and [historical audit](omp-index-v2-audit.md).

## Final production validation

The exact `2.0.0` candidate at `991a25e04301bccdfe38fa2c3f91ae7810f483a6` passed the applicable production gates for the frozen Windows x86 and Linux x86 Release packages. The 24-hour lanes ran on native x86 open.mp `v1.6.7.3218` and passed independent replay. The [final AWS qualification record](omp-index-v2-qualification.md#final-aws-production-qualification) identifies the Git tree, package and component hashes, measured durations, operation counts and evidence archive.

The final matrix ties the unit, build, sanitizer, fuzz, allocation-failure, coverage, mutation, stress and CI records to the exact candidate. Earlier adversarial and controlled storage results apply where provenance establishes the matching production source, and retain their original execution boundaries. A focused exact-source Clang Static Analyzer run covered all five production translation units on Linux i386 Release. It reported an ownership-list alias diagnostic resolved against the registry invariants. The raw trace and disposition are preserved with the archived matrix. Deterministic ZIP generation was verified from identical staged contents. The qualified distribution scope is the two exact x86 packages.

The achieved result establishes technical eligibility for a separately authorized stable publication.

## Historical staged x86 validation

The following binary identities, status labels and results record the earlier stage before the final audit and freeze.

| Platform | Tested component SHA-256 | Verified development archive SHA-256 |
| --- | --- | --- |
| Windows x86 | `0651aec337cae0e716d87e4052e537a0864070da0eff37200ff5e49971e41fc2` | `2f69720093fe0c02cd85c2c766a3f74e9d21169a30b86aed1307c78966466e41` |
| Linux x86 | `3d6bc46041213c8eb1fc22bd31b96183f1f24c583c82339db9b966db3febe096` | `59b1b07ef094aff844fb03df4f6e1eb874c4f463be5e3fbb20c8ffd1eeb42625` |

The package verifier checks the v2.0.0 include metadata, binary architecture, install manifest, licenses and file digests before the runtime runner starts. The binaries identified above were built before the naming change and ran on official open.mp `1.6.7.3218`. Pawn 3.10.11 was built from `29f1a8c7fd2e01929807cd8c50353fbc93bbd651`. The compiler accepted the examples with warnings treated as errors. Runtime status and lifecycle checks provide separate execution evidence. [Host and pins](omp-index-v2-audit.md#runtime-and-qualification-proposal)

| Gate | Status | Evidence |
| --- | --- | --- |
| Windows x86 Debug | PASS | 5/5 with MSVC 19.52 and checked iterators. Includes group model, allocation, registry and Pawn boundary tests. [JUnit](measurements/runtime-groups-x86/windows-x86-debug.xml) |
| Windows x86 Release | PASS | 8/8, including all three full-size staging cases. [JUnit](measurements/runtime-groups-x86/windows-x86-release.xml) |
| Linux x86 Debug | PASS | Separate GCC 13.3 x86 Debug build passed 5/5. [JUnit](measurements/runtime-groups-x86/linux-x86-debug.xml) |
| Linux x86 Release | PASS | 8/8 under GCC 13.3, including all three full-size staging cases. [JUnit](measurements/runtime-groups-x86/linux-x86-release.xml) |
| ASan, UBSan and leak detection | PASS | Clang 18.1.3 ran all five Debug suites on Linux x64 with sanitizer errors fatal. [JUnit](measurements/runtime-groups-x86/linux-x64-sanitizers.xml) |
| Fuzzing and static analysis | PASS | 50,000 runs each of the pair-state, group-state and AMX-range fuzzers with seed 812833. Clang Static Analyzer completed on both engines, manager and Pawn bridge. [Pairs](measurements/runtime-groups-x86/fuzz-index.txt), [groups](measurements/runtime-groups-x86/fuzz-groups.txt), [AMX ranges](measurements/runtime-groups-x86/fuzz-amx.txt) |
| Reference model and allocation injection | PASS | Includes large and skewed groups, signed extrema, randomized movement, swap-removal position repair, pagination, collisions, mixed quotas, AMX reuse and insertion, movement and shrink failure points. Failed shrink preserves page order and retained capacity. |
| Packaged Win32 open.mp | PASS | Three successful group scenarios, two GMXs with a surviving filterscript, a filterscript reload, all exit markers and exit code 0. Six measured workload seconds, 28,800 operations. [Evidence](measurements/runtime-groups-x86/windows-x86-runtime.json) |
| Packaged Linux x86 open.mp | PASS | Same lifecycle markers and exit code 0. Six measured workload seconds, 28,320 operations. [Evidence](measurements/runtime-groups-x86/linux-x86-runtime.json) |
| Storage and maximum-size native batch comparisons | PASS | Historical and current pair engines on the same trace, two x86 group storage matrices, and 128 × 4,096 inputs per Pawn operation. Pair p99 registered 1 ms in both servers. Group pages crossed zero timer ticks at the one-millisecond resolution. [Group and native measurements](measurements/groups-x86/README.md), [historical pair comparison](omp-index-v2-storage.md#exact-historical-engine-trace-on-linux-x86) |
| Final backend selection | COMPLETE | The controlled Windows and Linux x86 comparison selected the first-party scalar 75% table. The recorded historical miss and remove regressions, native coverage and memory tradeoffs remain part of the decision. [Controlled results](measurements/engine-selection-x86/README.md) |
| Final adversarial audit and candidate freeze | PENDING | Review the selected implementation and validate any resulting fixes before building the final immutable packages. |
| Continuous 24-hour qualification of final exact binary | PENDING | Requires the completed final audit and candidate freeze. The recorded group binaries have short runtime evidence. |

## Default budget and lifecycle

Both platforms passed simultaneous staging of two 1,048,576-pair bijections. For group registries, two 1,048,576-member hot groups fit and swapped at about 76.55 MB peak requested. In the singleton shape an active registry reached 1,048,576 memberships. The temporary registry stopped at 786,432 because its next group table growth would exceed the shared 128 MiB budget. The rejected membership stayed absent and the active registry stayed complete. Steady logical room alone therefore does not predict whether simultaneous old and new allocations fit. [Windows stage counters](measurements/runtime-groups-x86/windows-x86-staged-budgets.txt), [Linux hot](measurements/runtime-groups-x86/linux-x86-staged-hot.txt), [Linux singletons](measurements/runtime-groups-x86/linux-x86-staged-singletons.txt)

The 1:N bucket compaction experiment populated 100,000 members, removed all but 256, then ran shrink. On both x86 targets live requested bytes dropped from 3,932,300 to 7,820 and the full retained group remained readable. [Shrink measurements and method](measurements/groups-x86/README.md)

The earlier pair-only runs started on November 30, 2026 at 20:29 Bogotá time. Both retained their original binaries during the 1:N implementation, so the earlier benchmark reports identify the shared-host condition. The December 1 status check found a host interruption and preserved the original logs and RSS samples. Neither run wrote a terminal verdict. [Earlier progress snapshot](measurements/runtime-groups-x86/earlier-pair-soak-progress.json), [interruption evidence](omp-index-v2-engine-qualification.md#interruption-of-the-earlier-pair-only-runs)

| Earlier candidate | Component SHA-256 | Status at this review |
| --- | --- | --- |
| Windows x86 pair-only | `2ab1bdc787dbeefec8b1eec96e55c1f5b4a5ea33a883080907bc3cc073fb6579` | Interrupted. Last workload heartbeat at 15 h 59 min. |
| Linux x86 pair-only | `77b1a7a5f633612a338e1af54359425e35522788dd340d00e978385619c1aac4` | Interrupted. Last workload heartbeat at 15 h 59 min. |

## Reproduce

The [README](../README.md#build-and-test) documents the build flags and CMake target options. Use the package and official archive with `scripts/openmp_integration.py`. It verifies actual group and pair native behavior, AMX isolation, preserved filterscript ownership, two GMXs, slot reuse and clean shutdown. The [continuous qualification instructions](omp-index-v2-qualification.md) give the exact commit, verified package and continuity parameters required for the final 24-hour runs on both native platforms.

Use `omp_index_stress --stage-fixture` for bidirectional staging and `omp_index_stress --group-stage hot` or `--group-stage singletons` for group staging. To reproduce the sanitizer and fuzz smoke, configure Clang with `OMP_INDEX_BUILD_COMPONENT=OFF`, `OMP_INDEX_BUILD_PAWN_TESTS=ON`, `OMP_INDEX_BUILD_FUZZERS=ON` and `OMP_INDEX_SANITIZERS=ON`. Run CTest with `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1` and `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`. Run `omp_index_fuzz`, `omp_index_groups_fuzz` and `omp_index_amx_fuzz` with `-runs=50000 -max_len=1024 -seed=812833`.

The [historical Windows Debug failure](omp-index-v2-audit.md#windows-debug-and-qualification-status) remains evidence about the older PMR implementation. The current Win32 Debug suites retain checked iterators. The [storage report](omp-index-v2-storage.md#allocation-and-integrity-checks) records the separate observed termination of the maintained dense-table control under injected constructor failure.
