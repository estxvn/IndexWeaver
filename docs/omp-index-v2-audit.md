# IndexWeaver audit for omp-index 2.0.0

## Repository and version history

The canonical GitHub repository is `estxvn/IndexWeaver`. The inspected `main` points to `a24169b2f249222f6d459402d8af7f196d7403d9`. The published 1.x releases are `v1.0.0` (`35c910c7b3bc67022cdbc7a29a11873309de0155`) and `v1.1.0` (`a999225a94a96ad5f77e982d70dce48d83bdd77c`). The source, include and CMake files at `v1.1.0` match current `main`. Only the README and release workflow changed after the tag, so the frozen `a24169b` engine used by the historical benchmarks is a source-equivalent 1.1.0 storage baseline. [Repository](https://github.com/estxvn/IndexWeaver), [releases](https://github.com/estxvn/IndexWeaver/releases), [1.1.0 to main diff](https://github.com/estxvn/IndexWeaver/compare/a999225a94a96ad5f77e982d70dce48d83bdd77c...a24169b2f249222f6d459402d8af7f196d7403d9)

| Revision | Observed change |
| --- | --- |
| `857c2c4` | Initial nested Robin Hood flat maps, seven category operations, basic open.mp integration and storage tests. |
| `25ab328`, `b490151`, `acf200f` | Boolean contract cleanup, obsolete documented constant removed, registry optimizations and runtime debug controls. |
| `5577542`, `9ec8e33` | Hybrid dispatch with 64 direct category slots and a dynamic category map, plus a separate stress program. |
| `ae25bb9`, `520532c`, `473bc12`, `e94f880` | Win32 build guidance, CMake changes and initial Windows/Linux release automation. |
| `35c910c` (`v1.0.0`) | Nine registered natives, component lifecycle updates and stress refinements. |
| `e0f5dc0`, `1de1192`, `a999225` (`v1.1.0`) | Added per-category and total active-category counts and updated the public include and documentation. The direct storage engine did not change from 1.0.0. |
| `1f18972`, `a24169b` (`main`) | Revised release automation and README, including API/error guidance. |

### Current 1.1.0 source

- One component-owned `IndexRegistryStore` is available to every AMX through a global pointer. Category IDs are script-supplied nonnegative integers. The 0–63 path selects one of 64 preconstructed `robin_hood::unordered_flat_map<int,int>` objects. Higher categories require a second hash lookup. The fixed map objects only allocate their table storage on demand. [Store header](https://github.com/estxvn/IndexWeaver/blob/a24169b2f249222f6d459402d8af7f196d7403d9/src/mapper_store.hpp)
- IDs span the signed 32-bit cell range and indexes are nonnegative. `SetMapIndex` upserts and allows several IDs to share an index. `GetMapIndex` uses `-1` for misses. `HasMapIndex`, `RemoveMapIndex`, `ClearMapRegistry`, `ClearAllMapRegistries`, `ReserveMapRegistry`, `CountMapRegistry`, `CountAllMapRegistries`, `SetMapDebugLevel` and `GetMapDebugLevel` complete the 11-native API. Broad storage catches collapse assignment or reservation failures to `false`. Counts narrow to `int` in the adapter without an explicit range check. [Public include](https://github.com/estxvn/IndexWeaver/blob/a24169b2f249222f6d459402d8af7f196d7403d9/include/indexweaver.inc), [native adapter](https://github.com/estxvn/IndexWeaver/blob/a24169b2f249222f6d459402d8af7f196d7403d9/src/natives.cpp)
- Fast categories retain table capacity on removal and clear. A dynamic category's final removal erases its map, and clearing a dynamic category also erases the map even if it only reserved capacity. `ClearAllMapRegistries` clears every category and the fast categories retain capacity. Reservation accepts 1–10,000,000 associations per call. An existing empty fast category returns `false` from clear. [Store implementation](https://github.com/estxvn/IndexWeaver/blob/a24169b2f249222f6d459402d8af7f196d7403d9/src/mapper_store.cpp)
- No per-AMX lifecycle or handles exist. AMX unload is a no-op, a server reset clears all mappings and the component still reports version `1.0.0.0` with UID `0x66A7B41CA0D8F3CF`. CMake also reports `1.0.0` while Pawn declares `1.1.0`. [Component](https://github.com/estxvn/IndexWeaver/blob/a24169b2f249222f6d459402d8af7f196d7403d9/src/main.cpp), [CMake](https://github.com/estxvn/IndexWeaver/blob/a24169b2f249222f6d459402d8af7f196d7403d9/CMakeLists.txt)
- The repository has a storage unit test and a stress executable. Required mutations occur inside `assert` in the unit test, so `-DNDEBUG` removes the operations themselves. The release workflow recursively checks out submodules and builds Windows and Linux x86 Release with tests disabled by default. It has no CTest step and publishes loose binaries and the include on tags. The successful `v1.1.0` job is historical build evidence. [Unit test](https://github.com/estxvn/IndexWeaver/blob/a24169b2f249222f6d459402d8af7f196d7403d9/tests/test_store.cpp), [release workflow](https://github.com/estxvn/IndexWeaver/blob/a24169b2f249222f6d459402d8af7f196d7403d9/.github/workflows/release.yml), [1.1.0 run](https://github.com/estxvn/IndexWeaver/actions/runs/29550205846)

## Historical 2.0.0 PR

PR #1 is closed and unmerged. GitHub advertises `refs/pull/1/head` at `21a841e857f3ab6f1da2c13e99f6ea33eb07f249` and no `codex/indexweaver-2` branch. The PR commits API and reachable Git history enumerate the same 10 commits. Their merge base is the current `main` SHA, and the timeline shows 10 committed events followed by closure and deletion with no force-push event. The Actions run list exposed runs for those same SHAs, including two early runs at the first SHA. No additional 2.0 revisions surfaced in these public records. Unpublished or otherwise unreachable objects cannot be ruled out. [PR](https://github.com/estxvn/IndexWeaver/pull/1), [commit list](https://github.com/estxvn/IndexWeaver/pull/1/commits), [timeline API](https://api.github.com/repos/estxvn/IndexWeaver/issues/1/timeline)

| Revision | Change relevant to this redesign |
| --- | --- |
| `3666f96` | Introduced the independent PMR engine, owned handles, optional reverse indexes, checked Pawn bridge, tests, benchmarks and packaging. |
| `6cfefff` | Built empty replacement tables before swapping either table, removed the zero-byte assumption from the release-clear test, and updated CI actions. |
| `3d0e949` | Added pinned Linux and Windows open.mp x86 lifecycle smoke runs. |
| `9cdbe3c` | Added manager and native allocation-failure sweeps, including ownership and exception translation. |
| `c9eae01` | Added ten million modeled mixed operations and management-inclusive small-registry measurements. |
| `d2f0c20` | Preserved the first initialization error and released partially initialized example registries. |
| `75fd544` | Kept benchmark RSS counters 64-bit in x86 builds. |
| `183171f` | Made unsupported sanitizer options fail configuration and recorded checked-iterator evidence. |
| `2a5c4f9` | Verified x86 Debug CRT discovery and test executable start before CTest. |
| `21a841e` | Exercised surviving AMX reset, safe Pawn example reload and legacy release semantics, added real reverse benchmark rows and documented the MSVC Debug allocator failure. |

All ten `include/indexweaver.inc` versions have the same 22 native declaration lines. SHA-256 of UTF-8 declaration lines joined by LF with no trailing line feed is `6890561b09c6084ebd97db6ce4126c94a6f01ba5db32ae5e9b09464bee11c667`. The first nine revisions share include blob `fe1276a4c9ff04b17ba5499cdab52658a2c9e126`. The last changes the blob to `818d3a50f9f6287b72c209b0796bd2dee486639c` solely by documenting that legacy `ClearMapRegistry` destroys an existing empty category too. The C++ registration table at each of those revisions also contains the same 22 names as the include for that revision. [Historical include](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/include/indexweaver.inc), [include diff](https://github.com/estxvn/IndexWeaver/commit/21a841e857f3ab6f1da2c13e99f6ea33eb07f249), [registration table](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/src/natives.cpp#L108-L115)

The 13 handle natives are `Registry_Create`, `Registry_Destroy`, `Registry_Set`, `Registry_Insert`, `Registry_TryGetIndex`, `Registry_TryGetID`, `Registry_Has`, `Registry_Remove`, `Registry_Clear`, `Registry_Reserve`, `Registry_Count`, `Registry_GetStats` and `Registry_GetLastError`. The nine compatibility natives are `SetMapIndex`, `GetMapIndex`, `RemoveMapIndex`, `HasMapIndex`, `ClearMapRegistry`, `ClearAllMapRegistries`, `ReserveMapRegistry`, `CountMapRegistry` and `CountAllMapRegistries`. The legacy debug controls were removed. The last revision changes the observable semantics of legacy clear while keeping its signature. The new `idx_` proposal has a different contract and adds conditional, batch and swap operations. [Historical API](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/api.md)

### Engine, manager and adapter lessons

- `Registry` is SDK-independent and uses a mixed integer hash with `std::pmr::unordered_map`. Direct mode allocates one table and allows repeated index values. Bidirectional mode allocates a second table and rejects stealing an index. A new pair inserts forward first, then rolls it back if reverse insertion fails. Reassignment writes the new reverse entry before deleting the previous one and updating forward. Association contents survive allocation failure. Bucket counts and retained allocation may change on reserve or failed insertion. [Architecture](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/architecture.md), [engine code](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/src/registry.cpp)
- Owner resolution uses a handle-to-owner hash table. Successful creations increase a single positive signed 31-bit handle sequence, with zero invalid. After `2,147,483,647` creations, only a fresh component lifetime can recover. Reset or unload does not rewind it. Failed creation publishes and consumes no handle. Dead mappings and registry objects are released but manager hash buckets may remain. AMX unload scans every live registry, then drops the owner context. Repeated AMX load invalidates the old lifetime first. GMX invalidates data/handles for every script including surviving filterscripts, which can then create fresh handles in their surviving context. [Manager](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/src/manager.cpp), [lifecycle](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/architecture.md#lifecycle)
- The native bridge checks exact parameter sizes and scalar AMX references, rejects overlapping stats outputs, bounds sizes before narrowing to Pawn cells and maps exceptions to per-AMX errors. Associations are signed IDs to nonnegative indices. Engine and adapter assume serialized, main-thread operations. The new multi-cell handle and batch ABI will require whole-span validation and explicit alias rules. [Bridge](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/src/natives.cpp), [public contracts](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/api.md)

### Dependency inventory

| Dependency | 1.x pin | Historical 2.0 pin or disposition |
| --- | --- | --- |
| open.mp SDK | `473b732b2de159773b2e2908fd11aa99f07db284` | Same gitlink |
| open.mp compiler | `bca794a1bc17c6bcb60c1fd0360b4daaff63d50a` | Same gitlink |
| pawn-natives | `68f34b4dffdf5568e56437f8fdeec9408361373f` | Removed for explicit AMX registration |
| omp-stdlib | Absent | `17c1b0191195cb0b59a820135fbca622c84129dd` for examples and fixtures |
| SDK GLM | `bf71a834948186f4097caa076cd2663c69a10e1e` | Same transitive gitlink |
| SDK Robin Hood | `9145f963d80d6a02f0f96a47758050a89184a3ed` | Same SDK dependency and frozen comparison engine. The project upstream is archived. |
| SDK span-lite | `cbb9c3c5162a0d7018c7b3e053153a04d4fbbbb9` | Same transitive gitlink |
| SDK string-view-lite | `3d2a4a7ebcc5dbdd55bd00026075c574a13c861b` | Same transitive gitlink |

Both implementations store the top-level dependency graph as gitlinks under `lib/`. Historical 2.0 documents MIT SDK/Robin Hood, the selected MIT GLM option, Boost 1.0 for span-lite and string-view-lite, a CompuPhase zlib-style AMX license and MPL-2.0 for the development-only stdlib. The alternative SDK/compiler delivery with `FetchContent` must explicitly resolve or avoid the nested source gitlinks. [1.x gitlinks](https://github.com/estxvn/IndexWeaver/tree/a24169b2f249222f6d459402d8af7f196d7403d9/lib), [historical license notices](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/dependencies.md), [SDK gitlinks](https://github.com/openmultiplayer/open.mp-sdk/tree/473b732b2de159773b2e2908fd11aa99f07db284/lib), [Robin Hood upstream](https://github.com/martinus/robin-hood-hashing)

### Historical performance evidence

The recorded GCC 13.3/libstdc++ Linux x64 Release medians came from five independent processes per workload on an uncontrolled shared host. For 100,000 sparse IDs with randomized access, reservation is timed separately. The historical 2.0 forward hit is near the 1.1 fast-category result, while insertion, miss and removal are materially slower.

| Case | Insert ns | Hit ns | Miss ns | Update ns | Remove ns |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1.1 fast category | 24.07 | 18.11 | 9.95 | 19.74 | 16.21 |
| 1.1 dynamic category | 35.59 | 35.34 | 14.94 | 31.82 | 28.27 |
| Historical 2.0 forward | 71.02 | 20.21 | 29.53 | 18.26 | 57.74 |
| Historical 2.0 bidirectional | 188.35 | 29.59 | 39.20 | 307.33 | 168.72 |
| Raw Robin Hood | 22.26 | 18.31 | 9.95 | 17.43 | 16.00 |
| Raw standard map | 55.90 | 17.77 | 26.57 | 19.27 | 44.51 |

For one million associations, the instrumented PMR resource recorded 24,450,584 requested table bytes forward-only and 48,901,168 bidirectional. Separate timing used the default allocator. The resource excludes registry/manager objects, allocator headers and process overhead, and Robin Hood has no comparable requested-byte measure. The five randomized workloads' median process peak RSS sampled after insertion rose from 24,817,664 bytes for the 1.1 fast category to 46,428,160 bytes for historical 2.0 forward, about 1.87×. Raw Robin Hood and raw standard map recorded 24,821,760 and 46,395,392 bytes respectively. These RSS readings include the dataset, runtime and allocator behavior. [Storage methodology](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/benchmarks.md), [stored raw data and ranges](https://github.com/estxvn/IndexWeaver/tree/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/measurements/2026-10-15-linux-x64)

Many-small measurements at 1,000 registries of 10 mappings show 1.1/2.0 forward medians of 11.56/30.14 ns for hits and 26.77/77.95 ns for inserts. This second workload includes manager resolution for 2.0. The historical x64 data predate true reverse query rows added at the last commit. Equivalent reverse semantics, exact cross-container table memory, real native/AMX timing and Pawn comparisons need their own runs. [Many-small raw data and ranges](https://github.com/estxvn/IndexWeaver/tree/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/measurements/2026-10-15-many-small)

### Windows Debug and qualification status

The final historical check suite, Actions run `38840589037`, has seven passing jobs. It passed Linux x86 Debug and Release, Windows x86 Release, the combined sanitizer job, Pawn compilation and the Linux and Windows real-server lifecycle jobs. Windows x86 Debug built and passed CRT/test-process launch, then failed at CTest. Both real runtime jobs used the tested x86 Release component with open.mp `1.6.7.3218` (`3d20f3dc0e26917264cdc8585c65913e080a143c`). The engineering report records million-mapping stress and ten million modeled churn operations. The raw native Windows log covers component load, two GMX resets with a surviving filterscript, unload/reload isolation and clean exit. [Final CI](https://github.com/estxvn/IndexWeaver/actions/runs/38840589037), [Debug job](https://github.com/estxvn/IndexWeaver/actions/runs/38840589037/job/116779512168), [runtime log](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/validation/windows-x86-openmp-1.6.7.3218-review.txt)

Historical Windows Debug with MSVC 19.51.36248 and STL 14.51.36231 passed 3/5 locally. Engine core and manager allocation sweeps terminated. An isolated probe links no IndexWeaver code and constructs an empty `std::pmr::unordered_map` with an allocation budget of two. The installed STL's allocating `_Hash_vec` constructor is marked `noexcept` and allocates the checked-iterator proxy. An injected `std::bad_alloc` on that path consequently invokes `std::terminate` before any native or caller catch. The Release probe catches normal allocation failure. Inspection of the currently installed STL toolset and the Microsoft source revision confirmed that the same constructor still calls `_Alloc_proxy` under `noexcept`. Separately, an earlier Windows Release test wrongly assumed the empty map used zero allocated bytes. The correction checks the implementation's empty baseline, requires zero after destruction and constructs both replacement tables before either swap. This fixes the test and protects association contents from propagating allocation failure. Keep Debug checked iterators, fault sweeps and the isolated reproducer if evaluating this storage candidate again. [Engineering report](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/engineering-report.md#blocking-msvc-debug-allocator-behavior), [standalone probe](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/tests/stl_allocation_probe.cpp), [Microsoft source](https://github.com/microsoft/STL/blob/e1ed302683e5e822f663fbb0f44cee7e9ddc6af0/stl/inc/xhash), [portable clear fix](https://github.com/estxvn/IndexWeaver/commit/6cfefff4f7913f1ad89d596aabce239d85eb4234)

Historical gates still open at closure included green Windows Debug fault injection, a continuous real-server soak, broader server-version evidence, adversarial collision and precise cross-container allocation measurements, workload budgets for the storage regression, and a full stable-release qualification. Historical runs validate their own revisions. New-design builds, tests and benchmarks require fresh evidence. [Engineering report](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/docs/engineering-report.md)

### Reproduce the ref and API audit

Run these commands in a disposable clone without checking out the deleted development branch. `git fetch` below records the PR commit in `FETCH_HEAD`.

```powershell
git ls-remote https://github.com/estxvn/IndexWeaver.git
git fetch --no-tags origin refs/pull/1/head
git merge-base origin/main FETCH_HEAD
git log --reverse --format='%H %s' origin/main..FETCH_HEAD
foreach ($revision in (git rev-list --reverse origin/main..FETCH_HEAD)) {
    $file = "${revision}:include/indexweaver.inc"
    $lines = @(git show $file | Where-Object { $_ -match '^native\s' })
    $bytes = [Text.Encoding]::UTF8.GetBytes(($lines -join "`n"))
    $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
    $adapter = (git show "${revision}:src/natives.cpp") -join "`n"
    $declared = [regex]::Matches(($lines -join "`n"), '(?m)^native\s+(?:\w+:)?(\w+)\s*\(') |
        ForEach-Object { $_.Groups[1].Value }
    $registered = [regex]::Matches($adapter, 'N\("(\w+)"') |
        ForEach-Object { $_.Groups[1].Value }
    $differences = @(Compare-Object $declared $registered)
    '{0} {1} {2} {3} registration differences: {4}' -f $revision, $lines.Count,
        (git rev-parse $file), $digest, $differences.Count
}
```

## Ecosystem and open.mp audit

### Canonical references

| Reference | Verified revision | Practices relevant to omp-index |
| --- | --- | --- |
| `estxvn/omp-mmdb`, `main` | `3d88bad8fe8b499e5157e51f223f93eaaf7a7101` | Separates `core`, `store`, `pawn_bridge`, and `component`. Uses explicit status results, AMX lifetime attachment, a separate native boundary test and fuzz target, and verified package tests on both official x86 runtimes. The current revision is the merge of the FetchContent migration. [Source tree](https://github.com/estxvn/omp-mmdb/tree/3d88bad8fe8b499e5157e51f223f93eaaf7a7101) · [Migration PR](https://github.com/estxvn/omp-mmdb/pull/28) |
| `estxvn/omp-postgresql`, `master` | `4a7cdabd1487ab8c0dafdec10ea891f3612c2cf8` | Separates the engine, native boundary, component, configuration, and diagnostics. Its CI runs packaged x86 integration, separate host-core lanes, and verifies package provenance and artifacts. Its callback generations, reset-wide connection cleanup, threading, workers, network probes, and libpq packaging serve different workloads. [Source tree](https://github.com/estxvn/omp-postgresql/tree/4a7cdabd1487ab8c0dafdec10ea891f3612c2cf8) · [CI](https://github.com/estxvn/omp-postgresql/blob/4a7cdabd1487ab8c0dafdec10ea891f3612c2cf8/.github/workflows/ci.yml) |

Both the supplied PostgreSQL path and the current canonical path returned GitHub repository ID `1415992262`, `full_name` `estxvn/omp-postgresql`, and default branch `master` through the REST API. Git returned the same HEAD for both paths. [Supplied path metadata](https://api.github.com/repos/itskoleban/omp-postgresql) · [Canonical metadata](https://api.github.com/repos/estxvn/omp-postgresql)

### Dependency migration proposal

IndexWeaver 1.1.0 tracks `lib/sdk` (`473b732b2de159773b2e2908fd11aa99f07db284`), `lib/compiler` (`bca794a1bc17c6bcb60c1fd0360b4daaff63d50a`), and `lib/pawn-natives` (`68f34b4dffdf5568e56437f8fdeec9408361373f`) as gitlinks. Centralize the migration in `cmake/Dependencies.cmake`. Let an engine-only configuration avoid the SDK and compiler fetches entirely. The Pawn bridge can use `IPawnScript::Register` and the pinned AMX layout directly. This removes the `pawn-natives` dependency when the bridge has replaced its functionality. Keep the storage dependency decision independently reviewable. [Current dependency tree](https://github.com/estxvn/IndexWeaver/tree/a24169b2f249222f6d459402d8af7f196d7403d9/lib) · [SDK Pawn interface](https://github.com/openmultiplayer/open.mp-sdk/blob/08cc69a32d96c0eb8fe063d26c78259e54ca853f/include/Server/Components/Pawn/pawn.hpp#L325-L374)

| Source | Candidate pin | Consumption and attribution |
| --- | --- | --- |
| `openmultiplayer/open.mp-sdk` | `08cc69a32d96c0eb8fe063d26c78259e54ca853f` | Official server v1.6.7.3218 SDK gitlink and current omp-mmdb pin. Link `OMP-SDK` only from the component and stage `LICENSE.md`. [SDK](https://github.com/openmultiplayer/open.mp-sdk/tree/08cc69a32d96c0eb8fe063d26c78259e54ca853f) |
| `openmultiplayer/compiler` | `29f1a8c7fd2e01929807cd8c50353fbc93bbd651` | Both reference projects use this pin. Use the fetched `amx.h` with an explicit 32-bit cell configuration for the bridge and build `pawncc` separately for Pawn examples and runtime tests. The server release's VM compiler gitlink is `5904ab8eac2a24706f303422cf1c307b319f76f0`. A Git diff confirmed identical `source/amx/amx.h` and `source/amx/amx.c` at those two commits. Stage the compiler `license.txt`. [Compiler comparison](https://github.com/openmultiplayer/compiler/compare/5904ab8eac2a24706f303422cf1c307b319f76f0...29f1a8c7fd2e01929807cd8c50353fbc93bbd651) |
| `g-truc/glm` | `bf71a834948186f4097caa076cd2663c69a10e1e` | SDK `lib/glm`, include `copying.txt`. [SDK dependency declarations](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/cmake/Dependencies.cmake#L26-L44) |
| `martinus/robin-hood-hashing` | `9145f963d80d6a02f0f96a47758050a89184a3ed` | SDK `lib/robin-hood-hashing`, include `LICENSE`. The existing SDK pin resolves to the same Gitlink, making it suitable for a controlled 1.1.0 storage baseline. If the engine ultimately uses it, allow the engine's dependency configuration to fetch it without the SDK and deduplicate the fetch with the component build. [SDK layout](https://github.com/openmultiplayer/open.mp-sdk/tree/08cc69a32d96c0eb8fe063d26c78259e54ca853f/lib) |
| `martinmoene/span-lite` | `cbb9c3c5162a0d7018c7b3e053153a04d4fbbbb9` | SDK `lib/span-lite`, include `LICENSE.txt`. [SDK layout](https://github.com/openmultiplayer/open.mp-sdk/tree/08cc69a32d96c0eb8fe063d26c78259e54ca853f/lib) |
| `martinmoene/string-view-lite` | `3d2a4a7ebcc5dbdd55bd00026075c574a13c861b` | SDK `lib/string-view-lite`, include `LICENSE.txt`. [SDK layout](https://github.com/openmultiplayer/open.mp-sdk/tree/08cc69a32d96c0eb8fe063d26c78259e54ca853f/lib) |

Follow omp-mmdb's two-stage population. Fetch the pinned SDK sources with `GIT_SUBMODULES ""` and defer its CMake entry point. Fetch each SDK Gitlink as its own explicit pinned content entry beneath the SDK's downloaded source tree because the SDK CMake uses those relative paths. Then add the populated SDK and expose its target. Sources belong under the binary directory's `_deps` or a trusted cache. Document that a complete local SDK override includes the pinned nested paths. A clean online configuration establishes the cache before offline reuse. Configure and build from a fresh checkout, confirm there are no repository gitlinks or `.gitmodules`, and check license files and generated dependency provenance. If an engine dependency needs a different fetch layout, keep one pinned definition and validate the SDK's expected path in a clean build. [FetchContent implementation](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/cmake/Dependencies.cmake) · [SDK CMake](https://github.com/openmultiplayer/open.mp-sdk/blob/08cc69a32d96c0eb8fe063d26c78259e54ca853f/CMakeLists.txt) · [Reference packaging licenses](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/CMakeLists.txt#L192-L203)

### Component identity and Pawn lifecycle proposal

Keep UID `0x66A7B41CA0D8F3CF` for the rename because both released 1.x and historical 2.0.0 used it and the new component supersedes that lineage. The `omp-index` project builds the `Index` component as `Index.dll` or `Index.so` and exposes the `idx_` natives and version metadata through `omp_index.inc`. The open.mp loader keys the component table by UID and logs collisions. Upgrade by removing the old module before installing the new one. Validate the duplicate warning in disposable runtime tests and the normal single-module installation path. A new UID would permit coexistence and require a separate design decision. omp-mmdb preserved its UID across its own breaking rename to detect duplicates. [IndexWeaver 1.1.0 identity](https://github.com/estxvn/IndexWeaver/blob/a24169b2f249222f6d459402d8af7f196d7403d9/src/main.cpp#L44-L52) · [Historical 2.0.0 identity](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/src/main.cpp#L7-L18) · [Loader](https://github.com/openmultiplayer/open.mp/blob/3d20f3dc0e26917264cdc8585c65913e080a143c/Server/Source/core_impl.hpp#L1162-L1173) · [omp-mmdb identity](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/src/component.cpp#L8-L16)

- Subscribe to `PawnEventHandler` in `onInit`. In `onAmxLoad`, attach `(AMX*, owner incarnation)` and register a static native table before Pawn initialization. `AMX_ERR_NOTFOUND` during a component's table registration also means other components still have native entries to resolve. On a genuine attachment or registration error, roll back the ownership record and report once. `onAmxUnload` destroys that owner's registries without allocation, erases the AMX binding, and invalidates slot generations before the address can recur. `reloadfs` closes and opens the same `PawnScript`; `GetAMX()` returns its embedded `AMX`, making incarnation tracking essential. Use an owner-local list of live slots or equivalent so cleanup touches only that owner's state. [Load and initialization order](https://github.com/openmultiplayer/open.mp/blob/3d20f3dc0e26917264cdc8585c65913e080a143c/Server/Components/Pawn/Manager/Manager.cpp#L481-L524) · [Reload path](https://github.com/openmultiplayer/open.mp/blob/3d20f3dc0e26917264cdc8585c65913e080a143c/Server/Components/Pawn/Manager/Manager.cpp#L675-L713) · [Embedded AMX](https://github.com/openmultiplayer/open.mp/blob/3d20f3dc0e26917264cdc8585c65913e080a143c/Server/Components/Pawn/Script/Script.hpp#L122-L128)
- Bind resource lifetime to AMX unload events. A normal GMX runs exit callbacks, unloads the main AMX, then calls `resetAll()`. Side AMXs can receive `OnGameModeExit()` as part of GMX while remaining loaded. Leave the component's `reset()` as a no-op for active owners, matching omp-mmdb's lifetime model. A surviving filterscript keeps its registries and handles unless its code clears them. The new gamemode gets a fresh owner. Historical IndexWeaver 2.0.0 clears all registries and legacy bindings during `Manager::reset()`. PostgreSQL resets connection-related resources and refreshes script owner incarnations for its own lifecycle contract. [GMX unload and reset order](https://github.com/openmultiplayer/open.mp/blob/3d20f3dc0e26917264cdc8585c65913e080a143c/Server/Components/Pawn/Manager/Manager.cpp#L675-L752) · [Pawn component reset](https://github.com/openmultiplayer/open.mp/blob/3d20f3dc0e26917264cdc8585c65913e080a143c/Server/Components/Pawn/main.cpp#L315-L320) · [Historical manager](https://github.com/estxvn/IndexWeaver/blob/21a841e857f3ab6f1da2c13e99f6ea33eb07f249/src/manager.cpp#L4-L17) · [MMDB lifecycle](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/src/component.cpp#L20-L60) · [PostgreSQL reset](https://github.com/estxvn/omp-postgresql/blob/4a7cdabd1487ab8c0dafdec10ea891f3612c2cf8/src/component.cpp#L226-L244)
- Make teardown idempotent. Close native dispatch, unsubscribe while the Pawn dispatcher remains valid, destroy all owners and registries, and clear the component binding on `onFree(pawn)` or `free()`. Core notifies other components through `onFree` before freeing each component. Pawn's manager runs exit callbacks in its destructor, so process-shutdown callbacks can arrive after the index service has closed. Return a consistent unavailable status with output cells untouched. A normal script unload or GMX keeps the service usable throughout that script's exit callback and detaches it after the callback returns. [Core teardown](https://github.com/openmultiplayer/open.mp/blob/3d20f3dc0e26917264cdc8585c65913e080a143c/Server/Source/core_impl.hpp#L282-L293) · [Pawn shutdown callbacks](https://github.com/openmultiplayer/open.mp/blob/3d20f3dc0e26917264cdc8585c65913e080a143c/Server/Components/Pawn/Manager/Manager.cpp#L58-L76) · [Reference runtime assertions](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/scripts/openmp_integration.py#L273-L301)

### Pawn boundary proposal

An SDK `GetAddr()` lookup resolves one offset. Validate the full native frame first, including verifying that the argument block matches the pinned VM's active stack and expected arity before reading script parameters. Validate signed addresses, alignment, length arithmetic, the data segment or active stack interval, and the entire contiguous range before deriving any cell span. The free heap-to-stack gap and stack sentinel lie outside valid inputs. Handle the normal inline image and separately supplied data buffer according to the pinned VM layout. Construct checked half-open intervals for read and write arguments, reject unsupported overlap before engine mutation, and write only after validation and operation success unless the public contract declares a specific failure output. Never retain Pawn memory beyond a native call. Native entry points catch exceptions, map allocation failure consistently, and leave outputs untouched. [Pinned `amx_GetAddr`](https://github.com/openmultiplayer/compiler/blob/29f1a8c7fd2e01929807cd8c50353fbc93bbd651/source/amx/amx.c#L4154-L4174) · [Reference bridge](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/src/pawn_bridge.cpp#L10-L112)

AMX-native calls provide an address and scalar length but generally lack the declaration's array extent. The native can enforce the live VM span and a caller-declared capacity. Pawn helpers and examples should derive declared capacities with `sizeof` where possible. Verify address range rejection in synthetic boundary tests and real Pawn VM calls. Compile and run normal and error-path examples against the pinned compiler and runtime. [AMX data and function definitions](https://github.com/openmultiplayer/compiler/blob/29f1a8c7fd2e01929807cd8c50353fbc93bbd651/source/amx/amx.h#L320-L380)

### Runtime and qualification proposal

Official open.mp `v1.6.7.3218` resolves to `3d20f3dc0e26917264cdc8585c65913e080a143c`. The release lists only x86 archives for Windows and Linux. Both proposed archives were downloaded, passed SHA-256 verification, and were inspected without execution. The Windows PE header reports machine `0x014C` and the Linux ELF reports ELF32 and `EM_386`. Distribute only Windows and Linux x86 initially. Use x64 for independent engine tests and supported developer tooling. [Official release](https://github.com/openmultiplayer/open.mp/releases/tag/v1.6.7.3218) · [Asset metadata](https://api.github.com/repos/openmultiplayer/open.mp/releases/tags/v1.6.7.3218)

| Platform | Official asset | SHA-256 |
| --- | --- | --- |
| Windows x86 | `open.mp-win-x86.zip` | `db44b6cedc78e79fa4c7470ec81186ad9e880ad34529ae78fddfea70ec603223` |
| Linux x86 | `open.mp-linux-x86.tar.gz` | `0f7bfe70bb68ea780fe24a910b69412046e53d10feb65a9d4a9de8ff1f7f1329` |
| Linux x86 dynssl, optional | `open.mp-linux-x86-dynssl.tar.gz` | `4d963e0fa24938eae166d27205ef1858b71a74ec3bb71eb41a3a7ca65e93d8d8` (release metadata) |

- Gate Windows MSVC Debug/Release and Linux GCC or Clang Debug/Release on standalone engine and AMX boundary suites. Use Win32 and Linux multilib for component builds, and native x64 for engine-only coverage. Require native release packages to pass an official x86 server run on each OS. Preserve Debug checked iterators and failpoint coverage. Use Linux Clang ASan, UBSan, LSan, and deterministic fuzz smoke jobs where supported. The initial synchronous model has no component worker threads, leaving TSan outside the routine gate unless the execution model expands. [Reference test jobs](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/.github/workflows/tests.yml) · [Reference packaged runtime jobs](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/.github/workflows/build.yml)
- Verify artifact identity and provenance before boot. Compile all Pawn examples with the pinned 32-bit-cell compiler, boot an isolated gamemode with at least two side scripts, run positive and failure cases, exercise `loadfs`, `unloadfs`, `reloadfs`, `gmx`, and graceful shutdown. Record structured markers for distinct owners, stale handle rejection after actual slot reuse, ordinary exit access, retained filterscript state across GMX, and the shutdown status contract. Test clean-server installation of the extracted package and capture logs, test results, artifact hashes, dependency revisions, runtime SHA-256, and compiler/build metadata. [Reference runner](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/scripts/openmp_integration.py)
- Provide an explicit 24-hour qualification job with a Pawn-driven x86 workload, memory and operation samples, monotonic elapsed time, restart markers, server exit code, and durable raw evidence. Keep the workload portable between the official Windows and Linux runtimes. Use a runner capable of remaining active for the whole run. If hosted job duration is insufficient, use a suitable authorized self-hosted runner and retain the requirement as pending until evidence covers 24 hours continuously. Prepared infrastructure and shorter smoke tests remain separate from the qualification result. [Reference soak](https://github.com/estxvn/omp-mmdb/blob/3d88bad8fe8b499e5157e51f223f93eaaf7a7101/.github/workflows/soak.yml)

Repository identity, dependency Gitlinks, runtime asset hashes, and x86 machine types are verified source evidence. All proposed omp-index build, integration, sanitizer, benchmark, package, and soak checks remain pending implementation and execution.

## Checks performed during this review

| Check | Result | Observed evidence |
| --- | --- | --- |
| Public version and historical references | PASS | Compared all 16 main-line commits and the 10 reachable PR commits. The 1.1.0 engine matches the main snapshot, and all ten historical declaration and registration sets agree. |
| Official runtime archives | PASS | Verified the Windows and standard Linux asset digests and executable architecture. This check inspected the packages without starting a server. |
| 1.1.0-equivalent standalone engine on Windows x86 Debug | PASS | Built with MSVC 19.52.37029 and STL 14.52.37025 with assertions active. The PE machine was `0x014C`. The shipped engine test passed all six groups. |
| 1.1.0-equivalent standalone engine on Linux x86/x64 Debug | PASS | Built in an Ubuntu 24.04 container with GCC 13.3.0 and assertions active. Installed multilib in a disposable container for x86 and verified that binary as ELF32 i386. The shipped engine test passed all six groups on both architectures. |
| Historical Windows x86 Debug fault injection on CI | FAIL | Final historical CTest job failed in the core and manager allocation sweeps. This is evidence for the historical revision and toolchain. |
| Historical standalone probe on current Windows x86 Debug | BLOCKED | Compilation of the unmodified probe succeeded. Windows endpoint protection blocked process start, so no runtime outcome was observed. Source inspection confirmed that the installed STL still marks the allocating constructor `noexcept`. |
| Historical standalone probe on current Windows x86 Release | PASS | Allocation budgets 0 and 1 reached the caller's `std::bad_alloc` catch. Budgets 2 and 99 constructed the empty map. The checked-iterator Debug path has separate behavior. |
| Proposed Pawn native syntax | PASS | Built Pawn compiler 3.10.11 from `29f1a8c7fd2e01929807cd8c50353fbc93bbd651` for 32-bit cells. A scratch fixture containing all 20 proposed declarations and call sites compiled without warnings. The actual include and examples follow design approval. |
| New engine, adapter, real server tests, benchmarks and packaging | NOT RUN | The redesign is at the approval gate. |
| Continuous 24-hour qualification | PENDING | The design includes the runtime matrix, monitoring and raw evidence required after implementation. |

The local tests used an Intel Core i5-13420H host running Windows 11 26H2 build 26300.10075 and a Linux amd64 container. The original standalone storage test only requires two sources and the Robin Hood header. Use IndexWeaver source at the audited `main` SHA and the Robin Hood header at its exact SDK gitlink. The header SHA-256 is `96d1da494c0cafd7f83d4531ab517b0d043f0fe9328a9a89e6c096f1cf8f23cf`. The following commands assume a checkout root and `ROBIN_DIR` pointing to a directory containing that header. Use an installed multilib toolchain for the second Linux build. Run executables under their target environment.

```sh
g++ -std=c++20 -O0 -g -I"$ROBIN_DIR" tests/test_store.cpp src/mapper_store.cpp -o iw-unit64
./iw-unit64
g++ -m32 -std=c++20 -O0 -g -I"$ROBIN_DIR" tests/test_store.cpp src/mapper_store.cpp -o iw-unit32
file iw-unit32
./iw-unit32
```

```powershell
# Run in the Visual Studio x86 developer environment.
cl.exe /nologo /EHsc /std:c++20 /MDd /Od "/I$env:ROBIN_DIR" /Fe:iw-unit32.exe tests/test_store.cpp src/mapper_store.cpp
.\iw-unit32.exe

# Extract the historical tests/stl_allocation_probe.cpp and tests/diagnostics.hpp
# unchanged from the audited PR revision into an isolated work directory.
cl.exe /nologo /EHsc /std:c++20 /MTd /D_DEBUG /D_ITERATOR_DEBUG_LEVEL=2 /Fe:probe-debug.exe tests/stl_allocation_probe.cpp
cl.exe /nologo /EHsc /std:c++20 /MT /O2 /D_ITERATOR_DEBUG_LEVEL=0 /Fe:probe-release.exe tests/stl_allocation_probe.cpp
.\probe-debug.exe 2
.\probe-release.exe 0
.\probe-release.exe 2
```
