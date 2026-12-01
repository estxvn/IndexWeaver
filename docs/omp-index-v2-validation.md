# omp-index 2.0.0 implementation and validation

The approved direct and bidirectional nucleus is implemented. The branch contains the 20 approved native entry points, their six Pawn stocks, a standalone C++ core, real open.mp integration fixtures, and candidate packaging. The [1:N and equality index proposal](omp-index-v2-groups-proposal.md) is ready for review. Its public API is still unassigned.

## Decisions after design approval

- The handle stores a one-based slot and a 64-bit generation. The manager reuses released slots through an intrusive free list before increasing the bounded slot pool. A slot retires at generation exhaustion. The tests simulate the actual integer boundary and verify that the retired slot never resolves again. A per-owner live list allows destroy, unload and close without acquiring new memory. The component detaches AMX ownership before reuse of the same address.
- `idx_create` reads the destination token first. An exact live handle owned by the caller returns `IDX_ERROR_CONFLICT`. A live handle belonging to another AMX returns `IDX_ERROR_WRONG_OWNER`. Zero, stale or malformed tokens may be replaced. Failure preserves the output cells. `idx_destroy` never writes the original argument, and the generation invalidates every copy. One component lifetime defines a handle's scope.
- Resource accounting covers the manager's requested bytes for slot storage, owner nodes, registry objects, table capacity, rebuild overlap and batch scratch. Those values exclude allocator overhead, AMX memory, the C++ stack, and unrelated allocations in the process. Pair limits charge each logical pair once and charge both active and temporary records while they coexist. Swap itself allocates nothing and keeps the owner's handles and generations. Reserve can enlarge one table before failing on the other. This changes retained capacity while keeping both association directions intact.
- The implementation uses a fixed-width first-party flat-table **candidate**. It requests nine bytes per physical slot, uses an occupancy byte and a mixed hash, and achieves allocation-free mutation after preflight. At the time of this review the engine choice remains open. The comparative benchmark covers the pinned original Robin Hood header, the historical PMR map shape, and pinned `ankerl::unordered_dense`. A faster or safer maintained backend can replace the candidate behind the same public contract. See the [original and historical end-to-end benchmarks](omp-index-v2-audit.md#historical-performance-evidence).

## Validation record

All new-component runtime tests use official open.mp `1.6.7.3218` and Pawn 3.10.11 built from `29f1a8c7fd2e01929807cd8c50353fbc93bbd651`. The build uses the SDK and dependency pins in `cmake/Dependencies.cmake`. See the [audit](omp-index-v2-audit.md#runtime-and-qualification-proposal) for the server archive hashes and machine types.

| Gate | Outcome | Evidence or follow-up |
| --- | --- | --- |
| Win32 Debug, checked iterators | PASS | Local MSVC 19.52.37029 and STL 14.52.37025, with the checked standard library and allocation tests active. The core, registry, stress and Pawn boundary suites passed. |
| Win32 Release | PASS | Core, registry, stress, Pawn boundary and staged budget suites passed. |
| Win64 standalone Release | PASS | Four core tests, including the staged budget, passed. The clean engine-only configuration created no FetchContent directory. |
| Linux x86 Debug and Release | PASS | GCC 13.3.0 compiled the component and the standalone tests. Debug passed core, registry, stress and Pawn boundary tests. Release also passed the staged-budget check. |
| Linux x64 ASan, UBSan and leak checks | PASS | Clang 18.1.3 on Ubuntu 24.04 ran the core, registry, stress and synthetic Pawn boundary tests. Leak detection and fail-on-error settings were active. |
| Reference models and injected failures | PASS | The tests cover randomized direct and inverse engine state, hash collisions and churn, failed publication, a partial reserve under a constrained byte budget, batch failures, AMX owner reuse and retirement at the 64-bit generation limit. |
| Core and AMX-range fuzz smoke | PASS | Clang libFuzzer executed 50,000 runs for each target using seed `812833` with sanitizers. The AMX range harness checks the generated span and frame validator against an independent cell-interval model. |
| Static analysis | PASS | Clang Static Analyzer completed on the engine, registry manager and native bridge with warnings treated as errors. |
| Pawn compilation | PASS | The pinned compiler built the implementation's public include, runtime fixtures and application example with warnings treated as errors. This gate covers compiler acceptance. The separate server gates establish behavior. |
| Packaged Win32 Release | PASS | x86 PE machine, version consistency, the archive hash and per-file manifest passed local verification. |
| Packaged Linux x86 Release | PASS | Clean FetchContent build, ELF32 i386 module, include/version consistency, archive digest and per-file manifest. The installed archive was then used in open.mp. |
| Official Win32 x86 open.mp | PASS | Three gamemode loads and exits, two GMX checks in an AMX that stayed loaded, filterscript reload with stale-token rejection, native dispatch and shutdown. A separate six-second run of the duplicate-UID probe completed 13,216 workload operations and confirmed the loader warning. [Evidence](measurements/runtime-x86/windows-duplicate-uid.json) |
| Official Linux x86 open.mp | PASS | Same lifecycle markers and operation counts as Win32 during a six-second measured workload, with no server restart during the measured portion. Extracting into an OS-native temporary directory resolved an initial pre-load abort described below. [Evidence](measurements/runtime-x86/linux-short-soak.json) |
| Stage and swap maximum default registries | PASS | Two simultaneous bidirectional registries with 1,048,576 rows each fit the 2,097,152-pair and 128 MiB defaults on the tested candidate. Linux x64 peak tracked requests were 75,596,288 bytes. Destroying the former payload reduced live tracked bytes to 37,749,136. Win32 also passed the default-budget stage test. |
| Standalone mixed stress smoke | PASS | Linux x64 ran 5,000,000 operations. The test tracks mixed writes, finds, erases, owner/address reuse, bounded slot storage and eventual release. It measured 262 ms and 148,072 peak requested bytes on this host. |
| Comparative storage and Pawn benchmark execution | PASS | Ran four storage controls, three paired probe experiments and 420 samples in the real x86 server. [Storage measurements](omp-index-v2-storage.md) and [Pawn measurements](measurements/pawn-x86/README.md) |
| Performance acceptance and backend selection | PENDING | Some forward miss workloads exceeded the review threshold. The grouped variants improved some Linux misses and regressed Windows hits. Maximum-batch native tail latency and isolated AMX transition comparisons remain pending. |
| Continuous x86 open.mp qualification | PENDING | Both 86,400-second runs were started locally for the existing scalar candidate. Each loaded the component, completed two GMX cycles and reloaded the filterscript before starting the measured workload. No 24-hour result is complete. |

The Linux short soak first failed before loading any component. The 32-bit runtime used `stat(2)` against a Windows-mounted directory with an inode above `UINT32_MAX`. The call returned `EOVERFLOW` and the following directory creation reported `EEXIST`. The runner now keeps server files in the OS-native temporary directory and writes evidence at the requested path. Both the failed run and the passing retry are retained. [Initial failure](measurements/runtime-x86/linux-bind-mount-abort.txt), [passing retry](measurements/runtime-x86/linux-short-soak.json)

The two continuous local runs launched on November 30, 2026 at 20:29 Bogotá time. The Windows run uses the official executable on Windows 11. The Linux run uses the official ELF32 executable in Ubuntu under Docker Desktop/WSL2. Both run on the same host with loopback-only servers. Runtime logs, incremental RSS samples and final JSON are written under `work/index-qualification` in the task workspace. A pass applies to the recorded component hash. Any backend change requires fresh qualification.

### Historical MSVC Debug investigation

The historical checked MSVC STL's allocator-taking `_Hash_vec` constructor allocated a checked-iterator proxy inside `noexcept`. At budget 2, the historical standalone probe terminated during construction of an empty PMR unordered map, before caller-level exception handling. The current host's STL 14.52 header still contains that pattern. Its checked vector allocator constructor has a similar allocation boundary, relevant when comparing candidate implementations that rely on checked STL containers with an injected allocator. The historical Debug executable remains blocked by Windows endpoint protection on this host, while its Release counterpart ran as documented in the audit. The current engine and manager route first-party table, scratch and slot allocations through raw, bounded storage backed by a checked memory-resource boundary. The new MSVC Debug suite keeps checked iterators and allocation injection enabled. A pass of the new suite does not change the outcome of the old suite. [Historical failing CTest](https://github.com/estxvn/IndexWeaver/actions/runs/38840589037/job/116779512168)

### Reproduce the checks

The [build instructions](../README.md#build-and-test) cover clean Win32 and Linux x86 release packages. After building the core and registering tests, run the default-budget and mixed stress scenarios directly for raw counters.

```sh
./build-engine/omp_index_stress --stage-fixture
./build-engine/omp_index_stress --iterations 5000000
```

For Clang x64 fuzz and sanitizers, configure with `OMP_INDEX_BUILD_COMPONENT=OFF`, `OMP_INDEX_BUILD_PAWN_TESTS=ON`, `OMP_INDEX_BUILD_FUZZERS=ON` and `OMP_INDEX_SANITIZERS=ON`. Run CTest with `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1` and `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`. Run `omp_index_fuzz -runs=50000 -max_len=1024 -seed=812833` and `omp_index_amx_fuzz -runs=50000 -max_len=32 -seed=812833`. The [CI workflow](../.github/workflows/ci.yml) mirrors these checks.

Use `scripts/openmp_integration.py` with the candidate install tree, verified runtime archive, pinned `pawncc` and a JSON evidence path. Use `--duration 86400` for qualification. The script records measured elapsed time, operations, process RSS samples, runtime/component/compiler hashes and server exit markers. The [continuous qualification workflow](../.github/workflows/qualify.yml) supplies those inputs to the two native platform lanes. No tag or publication workflow is configured for this branch.
