# omp-index 2.0.0 architecture and approved core API

The approved design combines the 20-native pair nucleus with four [group natives](omp-index-v2-api.md#group-natives). One registry manager owns handles, generations, resources and AMX lifetimes for every kind. The final storage choice remains open. See the [technical audit](omp-index-v2-audit.md) and the [implementation and validation record](omp-index-v2-validation.md).

## Scope and architecture

| Mechanism | Decision | Rationale |
| --- | --- | --- |
| Direct ID to index | Include | A sparse-ID map avoids scanning Pawn arrays. Multiple IDs may refer to the same index. One table covers the contract. |
| Bidirectional ID to index | Include | Native reverse lookup and conflict-safe updates remove the need to keep two Pawn tables in sync. A second table and atomic mutations earn their cost. |
| 1:N relations | Include | Maps a member to one group and provides ordered-by-current-position pages of its unordered bucket. [Group architecture](omp-index-v2-groups.md) |
| N:M relations | Defer | Dual adjacency multiplies memory and expands link, unlink, enumeration and transaction invariants. Practical workloads should determine whether both directions are needed. |
| Secondary equality indexes | Include | The group API indexes an attribute with one value per entity. The gamemode updates it when attributes change. |
| Ordered and range indexes | Defer | Range and ordered queries require a different cost model, deterministic tie behavior, and a bounded retrieval contract. Hash maps cannot fulfill that contract efficiently. |
| Composite keys | Defer | A future typed tuple can compare all fields for equality and use hashing for placement. Two-cell keys and tuples affect the ABI, memory and benchmark coverage. |
| Index-set intersection, union and difference | Defer | Useful once relation or secondary indexes exist. Result limits, order and per-tick cost need a common contract. |
| General traversal and export | Defer | Loading and hot replacement use batches plus swap. Export would add cursor lifetime, ordering and invalidation choices without an identified core use case. |
| BIGINT and text keys | Defer | They require independent Pawn encodings and limits. Keep signed 32-bit IDs end to end. A PostgreSQL BIGINT outside the cell range needs a caller-maintained surrogate until a wider key API is qualified. |

The engine takes fixed-width integers, exposes statuses, and builds independently of the SDK and AMX. Pair registries own a forward table and an optional inverse table. Group registries own a member-position map and a group map with packed buckets. The registry manager owns handles, allocation limits, slots and owners. The Pawn adapter validates native frames and AMX spans, binds them to the calling owner, and translates exceptions. The component owns the manager and its budget, loads startup configuration, registers natives, and handles AMX events and shutdown. The code layout uses `src/core/`, `src/pawn/`, a component entry point, `cmake/`, `include/`, and dedicated tests, examples and benchmark directories.

The execution model is synchronous and restricted to the open.mp server thread. Engine callers must serialize access. There are no callbacks into Pawn while a native operation is in progress. Capacity changes and large clears can still take linear time. The batch limit bounds input and scratch size, while a time budget measured on real x86 servers determines safe workload guidance.

The open.mp component name is `Index`. The CMake project and module target are `omp-index`, with a separate core target. The module sets `OUTPUT_NAME "Index"` and `PREFIX ""` to produce `Index.dll` on Windows and `Index.so` on Linux. The public file is `omp_index.inc`, the Pawn natives use the `idx_` prefix, and the C++ namespace is `omp_index`. The version is generated from the CMake project version. The include, version native, SDK metadata and package manifest report `2.0.0`. The proposal keeps UID `0x66A7B41CA0D8F3CF` as the identity of this component lineage. A clean installation replaces the old binary. In a migration test with both binaries present, the duplicate-UID behavior and resulting startup diagnostics must match the pinned loader. Supporting simultaneous installations would require a separate UID and its own qualification.

## Handles and ownership

Each Pawn call references a fixed three-cell array. The cells carry the one-based slot, the low word of the generation and the high word of the generation. Treat the generation words as raw unsigned 32-bit patterns. Slot zero and generation zero are invalid. A fresh slot starts at generation 1. Consumers validate slot range, live state, generation, and owner in that order. Creation refuses to overwrite an exact live token with `IDX_ERROR_CONFLICT` for the caller's token or `IDX_ERROR_WRONG_OWNER` for a foreign one. A zero, stale or malformed token can be replaced after every allocation succeeds. Destroy leaves the Pawn variable's contents intact, and all copies become stale.

| ABI option | Example layout with room for a 4,096-scale pool | Generation reuse per hot slot | Trade-off |
| --- | --- | --- | --- |
| One cell | 12 slot bits, 20 generation bits, with reserved invalid encodings | About 1 million cycles, or 17 minutes at 1,000 destroys/s | Simple scalar ABI, with exhaustion plausible for a long-running server. |
| Two cells | 12 slot bits, 52 generation bits | About 4.5 quadrillion cycles, or 143,000 years at 1,000 destroys/s | Viable. Packed fields couple capacity and generation width to the ABI. A fixed array still crosses AMX as one argument. |
| Three cells | One one-based slot cell and two generation cells | About 18.4 quintillion cycles, or 585 million years at 1,000 destroys/s | Proposed. Fixed array costs 12 bytes in Pawn and keeps both fields independently encoded. |

Use an intrusive free list in slot metadata and an intrusive live-slot list per owner. Free slots are reused before the pool grows. Creation searches the attached AMXs for the owner, then allocates a slot in amortized O(1) plus payload allocation and optional later table reservation. Resolution is O(1), and unlinking is allocation-free O(1) before destroying the payload. Each slot increments its generation on release. Releasing a live slot at generation `UINT64_MAX` permanently retires it. A retired slot counts against the physical pool limit. Resource exhaustion returns `IDX_ERROR_CAPACITY`. No slot is assigned or incremented during data operations. Retain only bounded metadata at the simultaneous-use high-water mark and, in the exceptional retirement path, any retired metadata up to the cap. Release registry table allocations on destruction. Keep generations across all script resets in a component lifetime. Handles are valid only within that lifetime and must not be persisted across a process restart or reused after component replacement.

An AMX load attaches a stable owner record after cleaning up any earlier binding at that address. The adapter maps the currently attached AMX to its owner, while slots hold owner identity. Script exit callbacks retain access until the unload event. Unload invalidates and frees all owned slots before removing that owner's entry. Reload attaches a fresh owner even when the runtime reuses the AMX address. Registration or owner attachment failure leaves the adapter without a live owner for that AMX and logs the failed load. Native dispatch then returns an error before engine access. A gamemode reload destroys the departing gamemode's records through its unload event. A filterscript that stays loaded across GMX keeps its records and handles, and remains responsible for entries that refer to gamemode entities. Shutdown and Pawn component detachment clear the remaining owners. Registry access after dispatch closes reports `IDX_ERROR_INTERNAL` and preserves outputs. There are no cross-AMX shared registries in 2.0.0. Generational handles validate identity and lifetime, and provide no cryptographic authentication.

## Storage and commit protocol

Keep a single production storage implementation private. The preferred candidate is a fixed-width flat table with inline key/value cells per occupied slot, separate occupancy metadata, lazy allocation, bounded load, mixed/seeded 32-bit hashing, and full key equality. Backward-shift deletion or an equivalently validated scheme must keep churn from accumulating tombstones. Lookup probes at most one full table cycle. Measure tiny-table initialization, long churn, locality, collisions, and rehash overlap before selecting the production table. A first-party table earns its maintenance cost only if an existing pinned container misses the required failure or cost envelope.

| Candidate | What to verify |
| --- | --- |
| Existing `robin_hood::unordered_flat_map` | Reproduce the 1.x baseline. Audit the pinned version's rehash failure behavior, collision overflow and allocator integration. The original upstream is archived. [Upstream source](https://github.com/martinus/robin-hood-hashing/tree/9145f963d80d6a02f0f96a47758050a89184a3ed) |
| `std::unordered_map` and historical `std::pmr::unordered_map` | Use the former as a node-table control and the latter as the exact historical baseline. Measure node allocation, fragmented workloads, and small-record overhead. Qualify allocation failures with checked iterators. [C++ unordered associative container requirements](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2023/n4950.pdf#page=907) |
| Maintained flat library | Evaluate a pinned release of `ankerl::unordered_dense` and review `boost::unordered_flat_map` if useful. Require allocator control, rollback evidence, full-key correctness, and allocation-free mutation after preparation. Treat bundled headers, dependencies, licensing and support as separate costs. [unordered_dense usage](https://github.com/martinus/unordered_dense/blob/main/doc/usage.md), [Boost flat-map contract](https://www.boost.org/doc/libs/latest/libs/unordered/doc/html/unordered/reference/unordered_flat_map.html) |
| Dense and paged storage | Compare density, locality, sparsity and x86 memory pressure. A dense array is especially useful as a control on bounded domains. Signed sparse IDs and inverse lookups can make pages expensive. |
| Ordered structures | Evaluate when the range contract is designed. Logarithmic point operations buy ordering, which the 2.0.0 core does not expose. |

For a single write, resolve the old pair and all semantic conflicts first, then acquire any capacity required by both directions. A bidirectional insertion writes both tables in an allocation-free commit. A remap replaces the old reverse entry after preflight. Reserve operations may leave one direction with a larger allocation if the other fails. Logical pairs remain unchanged. Shrink builds any needed replacements privately and publishes after both directions succeed. Clear and destroy require no allocation. Swap exchanges table payload and accounting, preserving handle, mode, ownership and slot generation. Backends must support allocator-compatible payload exchanges.

For batch writes, validate all modes against the **pre-operation** state. Build an O(k) transaction plan and deterministic sorted views by ID and, for bijections, by target index. Validate conflicts and capacity, then remove superseded reverse links, apply forward changes and add final reverse links without allocations, exceptions or callbacks. Existing pairs stay available through preflight. Erases commit only after all IDs have been resolved. No record-wide copy is needed for ordinary writes. With expected constant table probes, preparation is O(k log k), commit O(k), and table growth can add O(n) work per direction. Each k-row change either applies in full or leaves all pairs as they were.

## Resource accounting

| Startup limit | Proposed initial value | Semantics |
| --- | ---: | --- |
| Materialized slots | 1,024 | Bounds total slot metadata, including retired slots and the free list. |
| Live registries per AMX | 128 | Isolates a script's slot consumption. |
| Live pairs or memberships per registry | 1,048,576 | One charge per bidirectional pair or group membership. |
| Live pairs and memberships across the component | 2,097,152 | Checked before publication, including transient registries created for swap. |
| Rows per batch or group page | 4,096 | Bounds pair staging and group page copy. |
| Controlled requested memory | 128 MiB | Covers component-owned indexing allocations, retained capacities and transient rebuild/scratch requests. Old and new tables count while both are live. |

Validate startup limits, conversions and products against representable x86 sizes and the public signed cell fields. Treat reserved-but-unused slots as memory consumption. Registry capacity planning uses the target record limit. Logical pair quotas charge active rows, and allocation budgets charge requested block sizes even when little of a block contains live data. A quota rejection returns `IDX_ERROR_CAPACITY`, and an allocator failure under budget returns `IDX_ERROR_ALLOCATION`. Track owned allocation requests rather than predicting physical memory or claiming RSS. Undercounts such as allocator metadata, OS rounding, unrelated process allocations and uninstrumented runtime objects stay outside the budget and are measured separately when possible. Keep low-cost admin diagnostics for slot highs, failures, and limits. Per-registry Pawn statistics are owner-scoped. Configuration is read at startup, and no lookup-path logging is required.

## Public API

This section specifies the pair API. The [compatibility matrix](omp-index-v2-api.md) covers all 24 natives, versioned statistics and group operations.

Modes are `IDX_DIRECT = 0` and `IDX_BIJECTIVE = 1`. Write modes are `IDX_UPSERT = 0`, `IDX_INSERT_ONLY = 1` and `IDX_UPDATE_ONLY = 2`. Every native returns a tagged `IDX_STATUS` cell. IDs are signed int32 including negative IDs and both extremes. All index arguments use nonnegative int32 values and belong to the caller's domain. Output cells and arrays are unchanged on failure, except for the bulk writers' documented `failed_row`. Keep the active owner context for all registry operations.

| Value | Status | Meaning |
| ---: | --- | --- |
| 0 | `IDX_OK` | Operation completed. |
| -1 | `IDX_ERROR_INVALID_ARGUMENT` | Invalid arity, scalar, enum, AMX span or overlap. |
| -2 | `IDX_ERROR_INVALID_HANDLE` | Zero, invalid, free, retired or stale handle. |
| -3 | `IDX_ERROR_WRONG_OWNER` | The exact live handle belongs to a different AMX. |
| -4 | `IDX_ERROR_NOT_FOUND` | Requested ID or index is absent. |
| -5 | `IDX_ERROR_DUPLICATE_ID` | Insert-only found an existing ID, or a batch repeats an ID. |
| -6 | `IDX_ERROR_OCCUPIED_INDEX` | Another ID owns the target index in a bijection, or two rows claim it in a batch. |
| -7 | `IDX_ERROR_MODE` | The registry mode cannot support the operation, or swap modes differ. |
| -8 | `IDX_ERROR_CONFLICT` | Conditional mutation saw a different current index. |
| -9 | `IDX_ERROR_ALLOCATION` | An underlying allocation failed within configured limits. |
| -10 | `IDX_ERROR_CAPACITY` | A slot, pair, memory, batch, or output-capacity limit was reached. |
| -11 | `IDX_ERROR_INTERNAL` | Unexpected internal failure or unavailable owner attachment. |

The adapter validates the exact native frame and scalar forms, checks declared lengths and complete accessed AMX cell ranges, checks aliases, then resolves handles and validates modes before engine operations. Every writable span must be disjoint from the other writable spans and all accessed input spans, including the handle. Read-only spans may alias. Use offset and alignment checks with widened arithmetic, active static-or-heap and stack ranges, and the runtime AMX data base. Reject a negative length as an invalid argument and an accessed prefix longer than its declared capacity as a capacity error. The native cannot infer the source Pawn array's true object extent from its AMX address. A caller must supply truthful array capacities. A zero-row call still validates the handle, mode, nonnegative lengths, and any mandatory scalar output. It touches no batch array elements. Resolve and snapshot inputs before writing outputs. Catch exceptions at the AMX boundary, and ensure that every commit path has only guaranteed no-throw operations.

Proposed signatures. Field-index constants define the layouts for statistics and version arrays.

```pawn
native IDX_STATUS:idx_create(IDX_MODE:mode, handle[IDX_HANDLE_CELLS]);
native IDX_STATUS:idx_destroy(const handle[IDX_HANDLE_CELLS]);
native IDX_STATUS:idx_clear(const handle[IDX_HANDLE_CELLS]);
native IDX_STATUS:idx_reserve(const handle[IDX_HANDLE_CELLS], capacity);
native IDX_STATUS:idx_shrink(const handle[IDX_HANDLE_CELLS]);
native IDX_STATUS:idx_count(const handle[IDX_HANDLE_CELLS], &count);
native IDX_STATUS:idx_swap(const left[IDX_HANDLE_CELLS], const right[IDX_HANDLE_CELLS]);

native IDX_STATUS:idx_set(const handle[IDX_HANDLE_CELLS], id, index,
                         IDX_WRITE_MODE:mode = IDX_UPSERT);
native IDX_STATUS:idx_get(const handle[IDX_HANDLE_CELLS], id, &index);
native IDX_STATUS:idx_get_id(const handle[IDX_HANDLE_CELLS], index, &id);
native IDX_STATUS:idx_remove(const handle[IDX_HANDLE_CELLS], id);
native IDX_STATUS:idx_remove_index(const handle[IDX_HANDLE_CELLS], index);
native IDX_STATUS:idx_remove_if(const handle[IDX_HANDLE_CELLS], id, expected_index);
native IDX_STATUS:idx_compare_exchange(const handle[IDX_HANDLE_CELLS], id,
                                      expected_index, replacement_index);

native IDX_STATUS:idx_set_many(const handle[IDX_HANDLE_CELLS], count,
                             const ids[], ids_capacity, const indices[], indices_capacity,
                             &failed_row, IDX_WRITE_MODE:mode = IDX_UPSERT);
native IDX_STATUS:idx_get_many(const handle[IDX_HANDLE_CELLS], count,
                             const ids[], ids_capacity, indices[], indices_capacity,
                             IDX_STATUS:results[], results_capacity);
native IDX_STATUS:idx_get_ids_many(const handle[IDX_HANDLE_CELLS], count,
                                 const indices[], indices_capacity, ids[], ids_capacity,
                                 IDX_STATUS:results[], results_capacity);
native IDX_STATUS:idx_remove_many(const handle[IDX_HANDLE_CELLS], count,
                                const ids[], ids_capacity, &failed_row);

native IDX_STATUS:idx_get_stats(const handle[IDX_HANDLE_CELLS], stats[], stats_capacity);
native IDX_STATUS:idx_get_version(version[IDX_VERSION_CELLS]);
```

### Native-by-native rationale and contracts

All examples here are fragments. They assume live handles and buffers of the indicated sizes and must check the returned status. Unless specified, ownership, reference and limit failures follow the common contract. Expected O(1) for table access assumes qualified hash distribution. Growth can add O(n) work before publication.

| Native | Result, applicable modes and operation-specific failures | Cost and reason to expose it | Pawn use |
| --- | --- | --- | --- |
| `idx_create` | Both. Initializes an empty owned record in the requested mode. An exact live token is a conflict for this owner or a wrong-owner error for another. Failure preserves the output. | Amortized O(1) slot assignment with lazy tables. Establishes engine ownership. | `idx_create(IDX_BIJECTIVE, accounts)` |
| `idx_destroy` | Both. Releases the record and invalidates every token. A repeated destroy returns invalid handle. It leaves the handle array untouched. | Constant unlink plus payload destruction. Gives scripts deterministic release. | `idx_destroy(staging)` |
| `idx_clear` | Both. Removes all pairs and preserves handle and capacity, including for an empty registry. | Up to O(allocated slots). Reuses capacity across reloads without repeated Pawn calls. | `idx_clear(clans)` |
| `idx_reserve` | Both. Requests capacity for at least the stated pair count. Zero or a target below current capacity is a no-op. Failure can change capacity but preserves pairs. | O(1) when already sufficient, expected O(n) when rebuilding. Controls growth during loading. | `idx_reserve(staging, row_count)` |
| `idx_shrink` | Both. Releases excess table capacity when a smaller valid layout is available. Failure preserves the previous tables and pairs. | Expected O(n) and temporary memory up to the replacement table sizes. Enables explicit recovery after a large transient load. | `idx_shrink(properties)` |
| `idx_count` | Both. Writes the active pair count, zero for empty. | O(1). Simpler and cheaper to marshal than the statistics payload. | `idx_count(vehicles, used)` |
| `idx_swap` | Same owner and same mode. Swaps all pairs, capacities and payload bytes. Identical valid handle is a no-op. | O(1), no allocation. Publishes a complete staged record and keeps public handles stable. | `idx_swap(properties, staging)` |
| `idx_set` | Both. Upsert inserts or replaces, and an identical pair succeeds. Insert-only on an existing ID returns duplicate. Update-only on an absent ID returns not found. A bijection rejects a target held by another ID. | Expected amortized O(1). One path enforces three policies. | `idx_set(accounts, account_id, playerid, IDX_INSERT_ONLY)` |
| `idx_get` | Both. Writes the index on a hit. A miss returns not found and preserves the output. | Expected O(1). Direct lookup entry point. | `idx_get(clans, clan_id, clan_slot)` |
| `idx_get_id` | Bijection. Writes the ID on an index hit. A miss preserves the output. | Expected O(1). A scan or reverse map in Pawn costs more work. | `idx_get_id(accounts, playerid, account_id)` |
| `idx_remove` | Both. Removes the pair, including its inverse if present. Absence returns not found. | Expected O(1), allocation-free. Removes by ID in one transition. | `idx_remove(properties, property_id)` |
| `idx_remove_index` | Bijection. Removes by unique index, including the forward pair. Absence returns not found. | Expected O(1), allocation-free. Removes by the index already known to the caller. | `idx_remove_index(accounts, playerid)` |
| `idx_remove_if` | Both. Removes a matching expected pair. Absence returns not found and mismatch returns conflict. | Expected O(1), allocation-free. One transition checks and mutates engine state. | `idx_remove_if(accounts, account_id, previous_playerid)` |
| `idx_compare_exchange` | Both. Replaces a matching expected pair. An equal replacement succeeds. Absence, mismatch and occupied target have distinct statuses. | Expected amortized O(1). One operation guards an expected remap and preserves inverse integrity. | `idx_compare_exchange(vehicles, id, old_vehicleid, new_vehicleid)` |
| `idx_set_many` | Both. Atomic final-state insert/update with explicit duplicate and index conflicts. Runs one write mode for the entire batch. | Expected O(k log k) plus possible growth. Consolidates natively enforced writes and permits bijection cycles. | `idx_set_many(staging, n, ids, sizeof ids, slots, sizeof slots, failed)` |
| `idx_get_many` | Both. Whole call validates before outputs. One result per input, each hit writes an index, each miss preserves the value cell. Duplicates retain their input positions. | Expected O(k). One transition handles a bounded set of independent reads. | `idx_get_many(clans, n, ids, sizeof ids, slots, sizeof slots, states, sizeof states)` |
| `idx_get_ids_many` | Bijection. Same read contract with the roles reversed. Negative query index is an invalid call and all outputs stay intact. | Expected O(k). Covers native reverse batch lookups without exposing intermediate state. | `idx_get_ids_many(accounts, n, players, sizeof players, ids, sizeof ids, states, sizeof states)` |
| `idx_remove_many` | Both. Atomically removes exact IDs. Any missing or repeated ID fails the whole request. | Expected O(k log k), O(k) scratch, allocation-free commit. Validates every delete before mutation. | `idx_remove_many(vehicles, n, ids, sizeof ids, failed)` |
| `idx_get_stats` | Both. Writes the fixed-size v1 record described below after capacity and owner checks. | O(1). Provides memory and table diagnostics without reading table entries. | `idx_get_stats(vehicles, stats, sizeof stats)` |
| `idx_get_version` | Global constant. Writes major, minor and patch as three cells after output validation. | O(1). Identifies the loaded component version separately from the include version. | `idx_get_version(version)` |

For `idx_set_many`, reject repeated IDs and duplicate final indices in bidirectional mode. Movement into an occupied index is allowed when its current owner is in the same valid batch and relinquishes the index. Thus `A → 1, B → 2` can become `A → 2, B → 1` in one call. A target held by an unlisted or retaining owner is occupied. Forward-only batches may share target indices. For either batch writer, `failed_row` is zero-based for a row-attributable validation or conflict error and is `-1` on success. Report the earliest failing row in preflight when visiting rows in input order, checking row values, repetition, write mode or required presence, and target ownership in that order. A repeated ID or final index is attributed to the later row. Resolve existing owners against the proposed changes for the whole batch when checking ownership. Bad AMX memory, an invalid handle, or insufficient scratch or capacity leaves `failed_row` untouched. Batch readers return `IDX_OK` for a valid multi-read even when all rows miss. Only `IDX_OK` or `IDX_ERROR_NOT_FOUND` appear in result cells and only hits write value cells. Output slots and result cells beyond `count` stay untouched.

The v1 statistics payload uses seven cells. The first five hold the layout version, registry mode, active pair count, forward table slots and reverse table slots. The last two hold the low and high words of requested live table allocation bytes. Table slots describe allocated physical table positions, with zero reverse slots in direct mode. Report table capacity under the backend's load policy in documentation. Statistics exclude registry manager metadata and native scratch. Require capacity of at least `IDX_STATS_V1_CELLS` and write exactly that prefix, preserving subsequent cells.

Provide `idx_validate` as a Pawn stock delegating to `idx_count`, and `idx_error_string` as a Pawn stock mapping numeric statuses to text. `idx_insert` and `idx_update` delegate to `idx_set`. `idx_has` and `idx_has_index` are status-preserving Pawn stocks over the corresponding getters, writing a Boolean only on a hit or miss. A separate last-error state and a native shipping only labels are unnecessary. Expose no storage selection, cursors, or token construction helpers. A one-line conditional mutation guards the current mapped value. A duplicated external player or vehicle ID across sessions can still require a caller-controlled session token.

### Migration and application examples

| 1.x pattern | 2.0.0 use |
| --- | --- |
| Implicit category key | Own explicitly initialized registry arrays in each script. Use direct mode for independent categories and bijection where both directions are meaningful. Handle creation failures before loading rows. |
| `GetMapIndex` with `-1` as absence | Check `idx_get` for `IDX_OK`, then check the index against the target array's bounds and the entity's lifetime. Handle `IDX_ERROR_NOT_FOUND` separately. |
| Global clear/debug setting | Call `idx_clear` or `idx_destroy` on the script's records. Configure diagnostics at startup or use `idx_get_stats`. |
| Reload with clear then insert | Create temporary records, reserve, fill through bounded batches, validate the staged data, swap it into use, and destroy the temporary record holding the old state. Check that the simultaneous pair and memory budgets permit both payloads. |
| PostgreSQL entity rows | Pass a checked signed cell ID from the query result and a validated gamemode local index. A failed query or load leaves the active index and Pawn data in place. At publish time make the script's array switch and registry swap part of its own synchronous update sequence. |

Planned runnable fixtures cover account ID ↔ playerid, clan and property IDs → slots, persistent vehicle ID → vehicleid, bounded bulk load, validated swaps, conditional updates and disconnect cleanup. Pawn owns player, vehicle and database row lifetimes, its own array bounds and data, updates of derived indexes, and treatment of every returned status. Engine atomicity covers only engine state.

## Build and validation gates

Use target-based CMake and central FetchContent declarations patterned after `omp-mmdb`. Pin the SDK and each source dependency, audit nested projects and licenses, and support cached or prepopulated sources. Engine-only configuration builds and runs with no SDK, Pawn compiler or downloaded runtime. Pin test server archives by cryptographic hash and independently verify actual PE/ELF architecture. Use x86 Windows and Linux for component distribution and real open.mp validation, and x86/x64 where feasible for the standalone engine matrix. Debug compilers retain their checked-iterator settings. Generate draft packages and checksums in CI as artifacts for review.

| Gate | Evidence required before qualification |
| --- | --- |
| Build and dependency migration | Fresh Win32 and Linux x86 builds with empty build trees and the declared FetchContent pins. Verify the absence of repository submodules and source-tree `lib/`. Test SDK-free configuration, package install tree, version match, attribution and manifest hashes. |
| Logic and memory | Independent reference-model tests on both modes, capacity policies, all rollback boundaries and allocation sequence sweeps. Include repeat churn, near-overflow simulation, stale or altered tokens, double destroy, retired slots, owner-address reuse, adversarial hash distributions and all batch conflict classes. |
| Pawn boundary and runtime | Compile examples and integration fixtures with the pinned Pawn compiler. Run official native Windows and Linux x86 servers, check native registration, legitimate and invalid references and overlap, resource isolation, unload/reload, two GMX cycles with a surviving filterscript, stale rejection and clean shutdown. Preserve logs and exit markers. |
| Sanitizers, static analysis and fuzzing | Linux ASan, UBSan and leak detection, checked Debug on Windows, and bounded fuzzing of the core state machine and native span validation. TSan is relevant if a supported concurrent model is added. Preserve seeds and failure logs. |
| Performance and memory | Run equivalent operation traces against IndexWeaver 1.1.0, historical v2, candidate tables, and the new engine. With native integration, compare Pawn linear, direct array, binary and hash baselines. Record raw core, AMX transition control and server end-to-end data. Use 100 to 1,000,000 pairs plus larger feasible runs, dense/sparse/hit/miss/mutation/churn/bidirectional/batch/many-small/few-large/adversarial workloads. Use repeated seeded runs, p50/p95/p99, throughput, requested bytes, and isolated peak RSS, preserving full metadata and raw data. |
| Long-run qualification | Complete at least 24 continuous wall-clock hours of mixed workloads and lifecycle churn on each supported runtime platform. Record restarts, samples, exits, leaks and growth. An interrupted or accelerated run records separate evidence. |

Proposed performance review thresholds are to flag equivalent forward lookup median regressions greater than 20% versus 1.1.0 at 10k, 100k and 1m pairs, and to investigate p99 above 5 ms for a normal, already-reserved maximum batch on the qualified x86 hosts. Evaluate growth and shrink p99 separately. Use a comparison tolerance for host variation and record actual differences with confidence and workload context. Gate the backend on the stated transaction and allocator properties first. Shorter batches or narrower defaults may result from real-server latency tests before qualification. The stock Pawn array remains the expected lowest-overhead control for a bounded dense ID domain.

The [validation record](omp-index-v2-validation.md) distinguishes compiler checks of the include from runtime checks of native behavior and records the remaining qualification work.
