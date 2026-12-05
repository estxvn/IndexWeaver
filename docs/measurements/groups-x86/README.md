# One-to-many storage and Pawn batch measurements

## Group storage comparison

The storage harness compares the component's flat member and group tables with two independent PMR node-table controls. Both controls store each member's key and position, move members between buckets, replace deleted positions with the last member, and implement the same bounded page behavior. Their buckets store every member in an allocated vector or keep two members inline and promote larger groups to a vector.

Each executable invocation builds and exercises one configuration. The workloads use signed sparse member IDs, shuffled insertion order, and singleton, pairs, one hot group, or skewed topology. Skew assigns seven eighths of the members to one group and the rest to singleton groups. Each run verifies all members and group pages after insertion and after moving every member to a new key. The matrix also compares lookup and page checksums across controls before retaining timings. Full-path verification is outside the measured phases.

The Linux matrix used GCC 13.3 and the Windows matrix used MSVC 19.52, both optimized x86 builds pinned to one CPU. Each covered 1,000, 10,000, and 100,000 members, three seeds, four topologies, and three layouts, for 108 processes and 540 measurements per matrix. The separate core qualification workloads remained active on the same host. The early and final Linux matrices use the same engine source and workload. The final benchmark executable also has a separate shrink case. Raw phase totals preserve the timing variation between these runs. [Linux x86 CSV](linux/groups.csv) and [metadata](linux/groups.json). [Early Linux CSV](linux/groups-early.csv) and [metadata](linux/groups-early.json). [Windows x86 CSV](windows/groups.csv) and [metadata](windows/groups.json). [Source hashes](linux/groups-source-sha.txt)

| Topology, 100,000 members | Layout     | Insert ns/member | Find ns/call | Read ns/page | Move ns/member | Requested bytes after insert | Insert allocations |
| ------------------------- | ---------- | ---------------: | -----------: | -----------: | -------------: | ---------------------------: | -----------------: |
| Singleton                 | Flat       |            181.9 |         14.3 |         25.4 |           99.9 |                    7,864,320 |                 32 |
| Singleton                 | Heap PMR   |            329.4 |         48.4 |         40.5 |          485.0 |                    5,783,464 |            300,028 |
| Singleton                 | Inline PMR |            308.9 |         38.9 |         22.9 |          352.2 |                    6,583,464 |            200,028 |
| Pairs                     | Flat       |            122.6 |         17.5 |         29.6 |          102.9 |                    5,636,096 |                 31 |
| Pairs                     | Heap PMR   |            238.8 |         41.2 |         95.0 |          687.4 |                    4,232,648 |            250,027 |
| Pairs                     | Inline PMR |            193.6 |         27.9 |         51.2 |          306.3 |                    4,432,648 |            150,027 |
| One hot group             | Flat       |             74.2 |         14.4 |        105.8 |           43.0 |                    3,932,300 |                 33 |
| One hot group             | Heap PMR   |             91.6 |         27.9 |         42.2 |           69.2 |                    2,816,096 |            100,034 |
| One hot group             | Inline PMR |             87.2 |         27.5 |         39.3 |           55.4 |                    2,816,108 |            100,034 |
| Skewed                    | Flat       |             96.1 |         18.4 |        108.0 |           62.3 |                    4,489,220 |                 45 |
| Skewed                    | Heap PMR   |            114.9 |         20.5 |         30.4 |          101.8 |                    3,249,056 |            125,044 |
| Skewed                    | Inline PMR |            112.6 |         23.4 |         38.0 |           87.3 |                    3,349,068 |            112,544 |

Timings are medians of three per-process phase means. Each page call requests up to 64 rows at offsets 0 through 2. Compare read timings within one topology because hot and skewed groups return more rows than singletons. Requested bytes and allocation calls cover the registry's memory resource. They exclude allocator metadata, independent verification structures, and executable RSS.

Inline PMR removes one allocation per singleton and two per pair group compared with heap PMR. Its larger descriptor increases requested bytes for those workloads. The candidate's compact descriptor uses the same union for two inline cells or the pointer to a heap page. At 100,000 singletons, flat storage made 32 allocation calls compared with hundreds of thousands in the PMR controls and moved members faster in both Linux matrices. It also retains more requested bytes than either control in these four workloads. Hot and skewed flat page timings crossed the PMR results between the two runs. A representative hot flat median was 29.2 ns per page in the early run and 105.8 ns in the final run. These results establish storage trade-offs without settling the final backend.

Windows x86 produced the same candidate byte totals and allocation counts. For 100,000 singletons the three layouts moved one member in 236.2 ns with flat storage, 642.8 ns with heap PMR, and 417.9 ns with inline PMR. Requested bytes were 7,864,320, 7,297,200, and 8,097,212 respectively. For one hot group, moving a member took 144.6, 144.3, and 141.6 ns respectively. Standard library control allocation sizes and timing vary across platforms.

### Shrink and staging

With 100,000 members in one group, removing all but 256 kept 3,932,300 requested bytes. Shrinking reduced that to 7,820 bytes, with a measured transient peak of 3,940,120 bytes. The measured call took 183,676 ns on Linux x86 and 733,700 ns on Windows x86. The harness checked every remaining member. These are two timed allocation-resource observations. [Linux shrink case](linux/shrink.csv), [Windows shrink case](windows/shrink.csv)

On x86, the candidate requests 13 bytes per member-table slot and 17 bytes per group-table slot. Two 1,048,576-member registries with one member per key project to 120 MiB of steady table storage, before manager metadata. With one record already full, growth of the staging record can overlap the old and replacement group tables. At the 786,433-member transition, the member-first preflight projects a 137 MiB total from the active tables, new stage member table, and overlapping stage group tables. The default 128 MiB cap can therefore refuse that transition while preserving both registries. This is a sizing estimate from the slot growth and allocator order. The benchmark uses bounded workloads and does not force memory pressure against the running qualification jobs.

### Reproduce the storage matrix

```sh
cmake -S . -B build-groups -DCMAKE_BUILD_TYPE=Release -DOMP_INDEX_BUILD_COMPONENT=OFF -DOMP_INDEX_BUILD_BENCHMARKS=ON
cmake --build build-groups --target omp_index_groups_bench
python3 benchmarks/run_groups.py build-groups/omp_index_groups_bench /tmp/groups.csv --toolchain 'compiler and flags'
build-groups/omp_index_groups_bench --shrink 100000 256 2026
```

Use a 32-bit toolchain for direct comparison with the captured x86 records. The PMR controls run in Release. They do not qualify the checked-iterator allocation path.

## Pawn p99 inside open.mp

The runner loads an extracted Release component into an isolated instance of official open.mp 1.6.7.3218. It compiles the fixture with pinned Pawn 3.10.11 and runs 128 timed samples per method. The pair registry holds 65,536 pre-reserved bijections. Each sample measures a full 4,096-row call for exact forward hits, a 75% hit mix, reverse hits, remapping to disjoint indices, removal, and reinsertion. It checks every read status and result outside the timed interval. Write outcomes, a remapped pair, and transition counts are also checked. In a separate workload inside the same server, the group registry holds 65,536 members in one bucket and each call returns 4,096 members from a changing page offset. The fixture checks the returned size, total, member IDs, and duplicate absence. The source and binary hashes appear in the metadata.

| Method                         | Windows x86 p99 / maximum | Linux x86 p99 / maximum |
| ------------------------------ | ------------------------: | ----------------------: |
| Clock control                  |                  0 / 0 ms |                0 / 0 ms |
| Forward hits                   |                  1 / 1 ms |                1 / 1 ms |
| Forward, mixed hits and misses |                  1 / 1 ms |                1 / 1 ms |
| Reverse hits                   |                  1 / 1 ms |                1 / 1 ms |
| Pair remap                     |                  1 / 2 ms |                1 / 1 ms |
| Pair removal                   |                  1 / 1 ms |                1 / 1 ms |
| Pair reinsertion               |                  1 / 1 ms |                1 / 1 ms |
| Group page                     |                  0 / 0 ms |                0 / 0 ms |

The p99 is the nearest rank of the raw integer millisecond readings from Pawn `GetTickCount`. Zero means the timed interval crossed no millisecond boundary. The runner does not estimate sub-millisecond durations or subtract a clock baseline. It measures the live AMX-to-native call along with the data operation. Windows used below-normal server process priority and Linux used one Docker CPU. The data cover an already-reserved script fixture alongside the separately running core qualification. Rehash-inclusive, oversubscribed, adversarial, and high-resolution p99 remain outside this run. [Windows raw CSV](windows/pawn-batch.csv) and [metadata](windows/pawn-batch.json). [Linux raw CSV](linux/pawn-batch.csv) and [metadata](linux/pawn-batch.json)

```sh
python3 scripts/openmp_batch_benchmark.py --archive /path/to/official-runtime \
  --component /path/to/extracted/components/Index.so --pawncc /path/to/pawncc \
  --evidence /tmp/omp-index-batch --samples 128
```
