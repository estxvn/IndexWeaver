# Storage decision and qualification protocol

The 2.0.0 public surface is frozen at 24 natives and six Pawn stocks. The decision concerns an internal table shared by direct, bidirectional and group registries. The scalar table at commit `4e89a171ab4facf16f7a2a9b7ace3352a58c5552` served as the comparison reference. The status entries below record the earlier decision and protocol. [Historical comparisons](omp-index-v2-storage.md) · [Final production qualification](omp-index-v2-qualification.md#final-aws-production-qualification)

## Decision criteria

| Criterion                | Evidence                                                                                                                                                                                                                                                                                                                                                                                                                             |
| ------------------------ | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| Integrity and allocation | A proposed production implementation must support complete guarded commits after preflight, exact full-cell equality, safe collision termination, and correct probes after growth, backward movement, removal and shrink. Allocation failures must preserve the published relationships. Reused slots and AMX owners must preserve their existing guarantees. Use checked Windows Debug and Linux sanitizers on the integrated code. |
| Memory                   | Record live and peak requested bytes at equal row counts and physical load. Include rehash overlap, scratch and representative stage-and-swap budgets for pairs and groups. An improvement at lower physical load comes with its own byte cost.                                                                                                                                                                                      |
| Throughput and latency   | Use paired traces for each platform and seed. Compare hit, miss, replace, remove and steady churn, and identify whether a measured percentile describes one operation or an aggregate per block. Verify that a modification preserves the checked logical trace.                                                                                                                                                                     |
| Complexity               | Favor a change with a clear invariant, dependable exception boundaries and repeatable advantages across the relevant workloads. Retain the simpler scalar table when a faster miss comes with meaningful recurring hit, erase, memory or maintenance costs.                                                                                                                                                                          |

Report the median paired delta along with variation across seeds and operating systems. Investigate and record material regressions against IndexWeaver 1.1.0. The earlier 20% forward-lookup flag is a review signal. It expresses a workload that needs explanation and operational context. A difference near timer or host variation does not establish a meaningful advantage.

## Controlled comparison

Start the repeat after both Windows and Linux x86 pair-only processes stop. Preserve their logs and original verdicts. If the host interrupted either process before it wrote a verdict, archive its original evidence and the observed stop separately. Run Windows and Linux serially on the same host. Record the host idle samples, platform, CPU, compiler and optimization flags, source hashes, exact executable hashes and seed order. Isolate Linux processes on a specific CPU where supported. Each group of compared algorithms must see the same trace and reserve policy within the same run.

The bounded decision matrix starts with the scalar 75% reference, lower load limits, and distance-based early termination with both saturated displacement and a compact fingerprint/displacement representation. Use dense, sparse, clustered and churn workloads. Synthetic collision cases exercise the candidate's invariant and worst-case termination. They are a separate control from ordinary workload timing. Compare the old v1.1 engine with the chosen production candidate on the exact archived trace. Existing native p99 and group storage results remain usable for the binaries identified in those reports.

The recovered coordinator completed both controlled lanes and the Linux x86 historical comparison on December 1, 2026. The existing first-party `scalar75` table is selected. Its allocation boundaries and memory requirements held across the controlled checks. Alternatives with lower ceilings used more memory where they materially improved misses. The displacement variants raised successful probe cost and their faster misses depended on the workload. The decision accepts the documented historical miss and removal regressions and leaves the improved one-probe erase as a measured prototype. [Decision, raw results and provenance](measurements/engine-selection-x86/README.md)

Use one complete matrix and a focused repeat for any material ambiguity. After selection, evaluate the integrated table in both pair directions and with grouped payloads. A prototype result does not qualify a component binary.

The benchmark guide specifies traces, candidate representations and raw outputs. The local Windows coordinator waits for both processes to stop, archives the prior evidence and source, checks the host idle window, and builds and measures Windows x86 and Linux x86 serially. Its separate result directory records waiting, blocked and completed states. [Benchmark guide](../benchmarks/engine_selection/README.md) · [Coordinator](../scripts/run_controlled_storage.py)

## Adversarial audit of the selected source

Bind the final audit to the selected Git tree and its actual component entry points. The contract treats AMX-supplied offsets, handles, signed cells, capacities and write policy as untrusted inputs to the adapter. The VM instance and its documented memory layout come from the pinned runtime. Review handle generation and ownership before dereference, lookup and mutation before publication, and whole output spans before writing.

Trace common paths through `src/component.cpp`, `src/pawn`, the registry manager and the selected table. Verify startup and unload failure behavior, exact heap/stack span boundaries, arithmetic overflow, free-list links, generation retirement, logical and transient accounting, allocation injection, backward shifting, transaction rollback, grouping offsets and bounded pagination. Inspect mode and status precedence against the compatibility matrix. Use source-backed defensive regression assertions and independent reference models to resolve findings.

Run the Windows and Linux x86 Debug and Release suites, Linux sanitizer and fuzz suites, official-runtime integration, compatibility review and reproducible packaging. Record open items and evidence scope. The completed audit and each result need the selected source revision and applicable binary hashes.

### Preliminary source review

The independent review examined `4e89a171ab4facf16f7a2a9b7ace3352a58c5552` before selection. It traced allocation, AMX ownership and reference validation, transaction publication, group bucket lifetimes, page bounds and output preservation against the implementation and the pinned SDK.

| Observation                                                             | Evidence and disposition                                                                                                                                                                                                                                                                                      |
| ----------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| Configuration registration can allocate in the host                     | The component now contains configuration-default registration failures and reports the failure through the host logger. Startup still validates every configured limit before enabling native dispatch. Checked against the pinned server's configuration path and by Linux x86 component syntax compilation. |
| Pawn event registration can decline a handler or fail during allocation | The component publishes its subscription owner only after a successful registration and closes dispatch on failure. The fake-dispatcher regression covers rejection, allocation exception, first acceptance and repeated attachment. The Linux x86 Pawn boundary test passed.                                 |
| Unconditional deletion can probe the same table twice                   | The current pair path resolves the value before calling table erase. The group path also resolves the membership position before erase. Treat this separately from the hash table's backshift cost and compare a one-probe erase on the same reference layout before integration.                             |

This review substantiated the two startup failures. The final source audit still needs the selected table, the integrated regressions, and the final runtime evidence.

## Continuous runtime gate

Build clean platform packages from one exact commit and record component, compiler and release archive SHA-256 digests. Record server configuration, compiled AMX digests and runtime version. Boot isolated servers on Windows and Linux x86 using the official pinned open.mp assets.

The final workload exercises short-lived slots, persistent representative pair indexes, a large group, reassignments, mixed reads and writes, pagination, reserve and shrink. It records integrity checks, operation counts, throughput and timing intervals, resident memory samples and component-requested memory where exposed. The measured window must run continuously for at least 86,400 monotonic seconds on each platform and end with expected integrity and graceful shutdown markers. A short smoke run or an interrupted run records its actual coverage.

The six-second Linux x86 preflight used the earlier 1:N package with the new workload. It exercised 16,851 modeled operations, 472 cross-kind slot reuses, 472 movements and one capacity cycle. The verifier passed seven checks, including rejection of short qualification, missing measurements, stalled callbacks and package mismatch. See the [strict runner instructions](omp-index-v2-qualification.md) and the [preflight evidence](measurements/qualification-preflight/linux-x86-mixed-six-seconds.json).

| Evidence                                      | Current status                                                                                              |
| --------------------------------------------- | ----------------------------------------------------------------------------------------------------------- |
| Earlier pair-only continuous runs             | Interrupted at 15 hours and 59 minutes on both platforms. Original binaries and evidence retained.          |
| Controlled repeat and final backend selection | Complete. Windows and Linux x86 both passed the six-variant matrix. Selected the existing scalar 75% table. |
| Final adversarial audit                       | Pending comprehensive review of the selected implementation. Preliminary review evidence is recorded above. |
| Continuous run of the final exact binary      | Pending final audit, candidate freeze and audited package builds.                                           |

Passing the earlier pair-only or 1:N smoke runs qualifies only the measured aspects of those named revisions. Stable qualification requires the final audit and both final continuous runs.

### Interruption of the earlier pair-only runs

On December 1, 2026 the last Windows x86 workload heartbeat was recorded at 12:28:53 in Bogotá. It reports 57,540,046 ms and 128,725,408 operations. The last Linux x86 heartbeat at 12:28:47 reports 57,540,070 ms and 128,876,608 operations. Neither original run recorded a terminal workload marker, failure marker or verdict. Both RSS streams stopped before 12:29:28. The original component hashes still match their launch records.

The Windows System log records an initiated shutdown at 12:29:30 and suspension at 12:29:34. The host clock was synchronized again at 14:17:07. Docker recorded exit code 255 for the Linux container and reported no out-of-memory kill. The Windows exit code is unavailable. The event sequence links the interruption to host power state. It does not support an application failure diagnosis or a 24-hour pass. Use the workload and RSS elapsed values for the evidenced duration. [Host and container event record](measurements/runtime-x86/pair-run-interruption-events.json)

The original coordinator's only state was `waiting_for_previous_runs`. Its process no longer exists and its result directory contains no platform matrix, metadata or even a build directory.
