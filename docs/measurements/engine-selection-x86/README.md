# Controlled x86 storage comparison

**Selected engine for omp-index 2.0.0: the existing first-party `scalar75` table.** It uses scalar linear probing, a seven-bit fingerprint, full-key equality and backward-shift deletion, with a 75% load ceiling. The selected production table is the source identified below. Final adversarial audit, exact candidate freeze and continuous runtime qualification remain pending.

Measured source `1c2b1cb71964ecd984729ae887eb9005e7d32c42`. The production `src/core/flat_table.hpp` SHA-256 is `d7d2ca31978c5f2519826b0c27c47504333fdbfef3e1ca4b907922a296d0ae50`. Both builds started from the same Git archive with SHA-256 `ffa388bc3663d64e2f6fc58456222fd5eec9c0a69edfd821c9c10ed8189a0072`. [Reproduction guide](../../../benchmarks/engine_selection/README.md)

## Measurement conditions

On December 1, 2026 the coordinator ran Windows x86 Release on MSVC 19.52 and Linux x86 Release on GCC 13.3 in Docker/WSL2, serially on the same Intel Core i5-13420H host. The Windows child inherited affinity to logical CPU 9. The Linux container used vCPU 9. The three required five-second host samples were under 15% before each lane. Utilization sampling ended as each timed lane began.

Each lane exercised 15 workloads with seeds 2026 through 2030. The 75 case/seed pairs produced 3,300 raw phase rows and 621 paired summaries. All 12 normal and synthetic executables passed their checks on each lane. These checks cover a failed growth reservation, preservation of entries and capacity, reuse under a rejected-allocation budget, and deallocation. Every compared trace agreed on operation counts, checksums and live rows. Quoted changes pair each variant against `scalar75` under the same case and seed. Positive deltas mean higher time.

| Target      | Evidence                                                                                                                                                                       |
| ----------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| Windows x86 | [Metadata](windows-x86/metadata.json) · [Raw samples](windows-x86/raw.csv) · [Paired summaries](windows-x86/paired-summary.json) · [Idle samples](windows-x86-host-quiet.json) |
| Linux x86   | [Metadata](linux-x86/metadata.json) · [Raw samples](linux-x86/raw.csv) · [Paired summaries](linux-x86/paired-summary.json) · [Idle samples](linux-x86-host-quiet.json)         |

The coordinator recorded `complete` at 16:56:22 Bogotá time. [Terminal state](coordinator-state.json)

The metadata records compiler flags, generated header and executable digests, raw result hashes and the earlier interruptions. Block p99 is the 99th percentile of per-operation means within blocks of up to 128 table operations. The six-variant matrix times direct table calls. Earlier open.mp measurements used a one-millisecond timer for complete 4,096-input Pawn calls on the first-party backend under reserved workloads. The Windows and Linux pair-call p99 was 1 ms at that resolution. [Earlier native evidence](../groups-x86/README.md)

## Decision evidence

Each cell shows the median of 13 workload-level paired changes, in percent, with Windows first and Linux second. The workload-level changes each use the median of five matched seed ratios. The combinations include nine equal-row cases, two fixed-load cases and two growth cases. They carry equal weight and express table behavior across the matrix. The two forced-collision cases are evaluated separately.

| Variant            | Hit Win / Linux | Miss Win / Linux | Erase Win / Linux | Churn Win / Linux |
| ------------------ | --------------: | ---------------: | ----------------: | ----------------: |
| `scalar75`         |           0 / 0 |            0 / 0 |             0 / 0 |             0 / 0 |
| `scalar62`         |     −0.1 / −4.1 |      −3.3 / −6.9 |       −1.8 / −8.1 |       −0.7 / −4.2 |
| `scalar50`         |   −21.0 / −10.8 |    −39.7 / −39.0 |     −19.8 / −27.2 |     −40.9 / −38.2 |
| `scalar_distance4` |     +3.7 / +5.5 |     +9.1 / +12.3 |       +0.4 / −3.2 |      −8.9 / −11.2 |
| `robin8`           |   +28.8 / +34.7 |      −0.7 / −4.9 |       +2.9 / +3.6 |       −3.7 / −8.8 |
| `robin4`           |   +25.1 / +27.2 |      +0.1 / −2.1 |       −1.6 / −3.1 |       −1.3 / −3.6 |

- The two Robin Hood variants trade higher hit, insertion and update costs for small median miss and churn gains. At one million sparse rows, `robin8` increased paired miss time by 25.3% on Windows and 20.9% on Linux. Its block p99 miss cost increased by 57.9% and 23.0%, respectively. At equal load in the wide case, `robin4` produced a 10.0% miss improvement on Linux and a 0.5% increase on Windows. These results favor keeping the scalar fingerprint and placement.
- `scalar_distance4` reduced median churn time by 8.9% on Windows and 11.2% on Linux. The extra distance handling came with a recurring miss cost and limited change in erase. In the synthetic wide cluster, all three distance variants passed the integrity checks and incurred miss increases from 43% to 103% across both targets. The artificial same-home keys stress displacement saturation and wraparound. Ordinary workload timings are reported separately.
- The lower load ceilings improved misses by about 40% to 47% in the wide growth workload. They doubled retained table bytes from 4,456,448 to 8,912,896 and peak requested bytes from 6,684,672 to 13,369,344. The number of slab allocations increased from 16 to 17. Wide growth insertion time increased by 22% to 52%. At one million sparse rows all three scalar ceilings use the same 2,097,152 slots. Their paired miss differences span −0.6% to +3.1%. The improvement tracks the added capacity and carries a cost for transient allocation and staged swaps.
- The existing scalar table requests nine bytes per word-value slot and 17 bytes per wide-value slot on these builds. It accounts for one allocation per slab and keeps mutation after reservation allocation-free. Beyond the six variants, the archived Robin Hood map lacks the required injectable allocator, and checked Windows Debug exposed termination under allocation failure for the historical PMR map and the default maintained dense control. Boost.Unordered remains a contract-reviewed candidate with local allocation and transaction evidence pending. [External table evidence](../../omp-index-v2-storage.md#failure-properties-and-integration-cost)
- In the separate scalar erase control, reusing the resolved entry reduced median paired erase time by 24.5%, 23.3% and 16.7% on Windows at 10,000, 180,000 and 1,000,000 sparse rows. Linux reductions were 21.3%, 19.7% and 6.1%. The control isolates a second probe within table deletion. Registry and group integration, order of mutation and native performance would require separate validation. The selected implementation uses the existing erase path.

## Controlled repeat against IndexWeaver 1.1

After the six-variant matrix, the pinned Linux x86 container replayed the exact historical pair-registry trace using GCC 13.3 with `-m32 -O3 -DNDEBUG -flto`. Six configurations ran in the same executable, including the archived 1.1 fast path and the selected direct backend. The 240 processes produced 1,640 phase rows. The table shows median paired percent changes of the selected direct backend against 1.1 fast. Each case uses five repeat indices with the fixed historical trace and the recorded order. [Replayed trace and timings](historical-linux-x86.csv)

| Historical pattern |      Rows | Insert |    Hit |    Miss | Remove |
| ------------------ | --------: | -----: | -----: | ------: | -----: |
| Shuffled sparse    |     1,000 | +43.7% | −27.6% |  −39.2% | +77.8% |
| Shuffled sparse    |    10,000 | +24.7% | −32.6% | +132.2% | +81.5% |
| Shuffled sparse    |   100,000 | −16.1% | −68.1% |   +6.7% | −22.6% |
| Shuffled sparse    | 1,000,000 |  +4.9% | −34.4% |  +33.3% | +58.9% |
| Sequential         |     1,000 | +15.3% | −54.5% |  −44.4% | +76.3% |
| Sequential         |    10,000 | +11.8% | −35.2% | +173.7% | +73.2% |
| Sequential         |   100,000 |  −8.0% | −37.5% |  +22.5% |  +2.4% |
| Sequential         | 1,000,000 | +17.4% | −31.6% |  +56.2% | +48.5% |

The significant miss regressions are load- and distribution-dependent. In the shuffled 10,000-row case the separate measured medians are 13.55 ns for 1.1 and 26.97 ns for the selected backend. At one million rows the medians are 27.98 ns and 37.98 ns. The scalar table probes to a free slot on a miss. The archived implementation can also stop when its probe metadata rules out the key. The controlled comparison shows the cost of adding displacement metadata to the current layout in successful probes and synthesized clusters. This is consistent with retaining the simpler path and documenting the slower misses.

Removal includes identification of the prior association in the pair registry and backward shift in the table. The scalar shift computes resident home slots as needed. The separate one-probe control isolates the duplicate lookup portion. In shuffled workloads the largest repeatable remove deltas appeared at 1,000, 10,000 and one million rows. The one-million removal medians were 59.46 ns in 1.1 and 94.48 ns in the selected backend. The small shuffled insert regressions are also visible. Insertion at 1,000 rows was slower in all five repetitions, while the 10,000-row point crossed zero across repetitions. The cause of the insert difference remains unresolved at the registry level. The raw table improvements in the alternative variants came with the recurring successful lookup costs or extra memory documented above.

The history inputs are archive commit `21a841e857f3ab6f1da2c13e99f6ea33eb07f249` (ZIP SHA-256 `81abb891a4f51b47f66c69814a9ca07e05d97d91a7659889a8d1ec45e697eba8`) and the pinned Robin Hood header (SHA-256 `96d1da494c0cafd7f83d4531ab517b0d043f0fe9328a9a89e6c096f1cf8f23cf`). The output SHA-256 is `79c3001a88f7a6cd43fc73d02c6c40ab57265bc580a674f6bb52b59408caa090`. Container image `sha256:3fcc08789830dad3338c6381c951b917f352167be6b0f566a4826278958c632e`. The historical registry binary was temporary and its digest is unavailable. The controlled six-variant executables have individual digests in their platform metadata.

### Earlier pair-only sessions

Both original 24-hour sessions stopped at their 15 h 59 min workload checkpoints. The original coordinator stopped in `waiting_for_previous_runs`. The recovered coordinator observed both previous processes stopped, preserved their logs and created separate interruption records. None of these interruptions counts toward qualification. [Host events](../runtime-x86/pair-run-interruption-events.json) · [Archived evidence digests](earlier-pair-audit-snapshot.json) · [Windows interruption](windows-x86-interrupted.json) · [Linux interruption](linux-x86-interrupted.json)
