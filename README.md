# omp-index

omp-index manages in-memory associations for open.mp. Direct registries map sparse signed IDs to nonnegative indices. Bidirectional registries also support inverse lookup and enforce one-to-one ownership of each index. Group registries index members by a signed equality key, with atomic moves and bounded pages. Conditional writes and atomic pair batches protect the component's index state during updates and reloads.

Version 2.0.0 is under development. See the [validation record](docs/omp-index-v2-validation.md) and the [storage selection and qualification protocol](docs/omp-index-v2-engine-qualification.md).

## Installation

Use a Windows x86 or Linux x86 build alongside the matching open.mp server. Place `Index.dll` on Windows or `Index.so` on Linux in `components/`, and add `omp_index.inc` to the Pawn include path. The server reports the component as `Index`. When upgrading, remove any previous omp-index or IndexWeaver binary from `components/`. These builds share the same open.mp UID, and the loader accepts one component per UID.

Compile the script with `#include <omp_index>`. Keep one handle array for each registry and check the returned `IDX_STATUS` before using any output.

```pawn
#include <open.mp>
#include <omp_index>

new g_ClanMembers[IDX_HANDLE_CELLS];

main() {}

public OnGameModeInit() {
	new IDX_STATUS:status = idx_group_create(g_ClanMembers);

	if (status != IDX_OK) {
		printf("[Index] Clan registry creation failed: %d", _:status);
		return 1;
	}

	// Associate account IDs with clan IDs.
	if (idx_group_set(g_ClanMembers, 101, 1) != IDX_OK ||
		idx_group_set(g_ClanMembers, 205, 1) != IDX_OK ||
		idx_group_set(g_ClanMembers, 308, 2) != IDX_OK) {
		print("[Index] Failed to register clan members.");
		return 1;
	}

	new clanid, members[8], written, total;

	if (idx_group_get_key(g_ClanMembers, 101, clanid) == IDX_OK &&
		idx_group_read(g_ClanMembers, clanid, 0, members, sizeof(members), written, total) == IDX_OK) {
		printf("[Index] Clan %d has %d members.", clanid, total);

		for (new i = 0; i < written; i++) {
			printf("[Index] Account ID: %d", members[i]);
		}
	} else {
		print("[Index] Failed to read clan members.");
	}

	return 1;
}

public OnGameModeExit() {
	new IDX_STATUS:status = idx_destroy(g_ClanMembers);

	if (status != IDX_OK) {
		printf("[Index] Clan registry destruction failed: %d", _:status);
	}

	return 1;
}
```

IDs and group keys may use every signed Pawn cell value. For direct and bidirectional registries, the stored index must be nonnegative. Check the result and the bounds of any Pawn array before indexing it. The script owns the lifetime and identifiers of players, vehicles and other entities, the synchronization with its arrays and database, and treatment of every status. A successful lookup gives the stored index and does not establish that an engine entity or external database row still exists.

The [examples](examples/) cover account ↔ player lookup, staged reloads and properties grouped by owner. For PostgreSQL or any other database, validate that IDs fit into a signed Pawn cell before using them as keys, and keep the application arrays synchronized with the successful registry update.

## Handles, failures and reloads

Give `idx_create` a zero-initialized result array or a stale handle. It refuses to replace a currently live handle and preserves the array on failure. A live token from another AMX returns `IDX_ERROR_WRONG_OWNER`. `idx_destroy` leaves the original three Pawn cells unchanged while invalidating every copy of the token. Keep handles inside one component lifetime and treat their contents as opaque.

Registries belong to the creating AMX. Unloading that script destroys its registries without further allocation. A surviving filterscript keeps its own registries across GMX. A reloaded main script receives a fresh owner attachment, even when the server reuses an AMX address. Main-thread calls are synchronous, and reserve, shrink, clear or table growth can cause noticeable work on a large record.

Build candidate data in a temporary registry. After checking each batch and any related Pawn state, swap the registry contents in one call and destroy the temporary handle to release the old data. Pair and memory budgets apply while both copies are live.

See the [24-native API and compatibility matrix](docs/omp-index-v2-api.md), the [pair transaction contracts](docs/omp-index-v2-design.md#public-api), and the [group registry architecture](docs/omp-index-v2-groups.md). The Pawn include also provides six stocks.

## Build and test

Use CMake 3.25 or newer and a C++20 compiler. FetchContent resolves pinned source commits. An engine-only build has no SDK or Pawn compiler dependency. Component builds target the official 32-bit open.mp runtime.

```sh
cmake -S . -B build-engine -DOMP_INDEX_BUILD_COMPONENT=OFF
cmake --build build-engine --config Debug
ctest --test-dir build-engine -C Debug --output-on-failure
```

```powershell
cmake -S . -B build-win32 -A Win32
cmake --build build-win32 --config Release
ctest --test-dir build-win32 -C Release --output-on-failure
cmake --install build-win32 --config Release --prefix stage-win32
```

```sh
cmake -S . -B build-linux-x86 -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32
cmake --build build-linux-x86 --parallel
ctest --test-dir build-linux-x86 --output-on-failure
cmake --install build-linux-x86 --prefix stage-linux-x86
```

The Linux component requires an x86-capable compiler, linker and system libraries. To run the local storage comparison, enable `OMP_INDEX_BUILD_BENCHMARKS`. Enable `OMP_INDEX_SANITIZERS` on supported Linux GCC or Clang configurations and `OMP_INDEX_BUILD_FUZZERS` for the Clang sanitizer fuzz build. Reuse a populated FetchContent build directory or supply complete source overrides, including each nested SDK dependency beneath the SDK source directory. The [dependency inventory](docs/omp-index-v2-audit.md#dependency-migration-proposal) records pins and attribution.

CTest lists independently runnable cases under the `index`, `groups`, `registry` and `pawn` labels. The test executables also accept one exact scenario name and run their entire group when called with no arguments. Checks stay active in Debug and Release.

```sh
ctest --test-dir build -C Release --show-only
ctest --test-dir build -C Release -R '^index\.transactions$' --output-on-failure --no-tests=error
ctest --test-dir build -C Release -L '^fault-injection$' --output-on-failure --no-tests=error
ctest --test-dir build -C Release -LE '^heavy$' --output-on-failure --no-tests=error
ctest --test-dir build -C Release -L '^heavy$' --output-on-failure --no-tests=error
```

The `heavy` tests exercise the full default staging limits in Release and RelWithDebInfo. The ordinary `stress` case runs a fixed operation count. The pinned Pawn headers enable mock-AMX tests on host builds with `OMP_INDEX_BUILD_PAWN_TESTS=ON`. Real lifecycle integration uses the x86 package, the pinned open.mp server and Pawn compiler, as described in the [qualification instructions](docs/omp-index-v2-qualification.md).

On Linux, use matching Clang, `llvm-profdata` and `llvm-cov` versions for source-based coverage. The script writes JSON, a text summary, HTML annotations and JUnit to the new output directory. Its source scope is the standalone core and Pawn adapter.

```sh
CC=clang-18 CXX=clang++-18 LLVM_COV=llvm-cov-18 LLVM_PROFDATA=llvm-profdata-18 \
  bash scripts/measure_coverage.sh build-coverage
```

## Startup configuration

All options use positive integer values under `omp_index` in the server configuration. Adjust the defaults to measured workloads on the target host.

| Option | Default | Meaning |
| --- | ---: | --- |
| `max_slots` | 1,024 | Maximum materialized slots, including retired slots. |
| `max_registries_per_amx` | 128 | Maximum live registry count for a single AMX. Must fit within `max_slots`. |
| `max_pairs_per_registry` | 1,048,576 | Maximum active pairs or memberships in a registry. Also caps pair reservation. |
| `max_total_pairs` | 2,097,152 | Maximum combined pairs and memberships, including staging registries. |
| `max_batch_rows` | 4,096 | Maximum rows per bulk native or group page. |
| `max_requested_bytes` | 134,217,728 | Maximum requested bytes tracked by the manager. Includes retained capacity and simultaneous scratch and replacement allocations. |

The memory budget covers slot metadata, owner contexts, registry objects and their live storage allocations. It also counts allocated-but-empty capacity and temporary buffers during reserve, shrink or bulk writes. Allocator metadata, native stack usage, runtime objects outside the controlled allocator and process RSS are measured separately. A reserve failure can leave additional table capacity available. It preserves the associations. Destroying a registry releases its storage and returns its slot to the free list. Slot storage is retained up to bounded high-water capacity until shutdown.

## Migration from IndexWeaver 1.x

Replace the old include and implicit integer categories with explicitly owned registries. Replace the `-1` miss convention with `IDX_ERROR_NOT_FOUND` and inspect other errors separately. Replace global category clearing with per-handle clear or destroy. Use the application lifecycle to manage other data that used to share a category or rely on a global GMX reset. The [technical audit](docs/omp-index-v2-audit.md) documents the older native sets and behavior.
