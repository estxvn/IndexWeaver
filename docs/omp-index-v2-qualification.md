# Continuous qualification of the exact candidate

The [qualification workflow](../.github/workflows/qualify.yml) runs on the development branch and requires its checked-out SHA to match the supplied full candidate commit. It builds Windows x86 and Linux x86 from that checkout, packages each build, runs a short lifecycle test, and starts the 24-hour mixed workload on the verified package. The workflow has no publishing steps. Local qualification uses the same scripts.

## Final AWS production qualification

**VERIFIED / PRODUCTION READY** for the frozen Windows x86 and Linux x86 Release packages. The technical candidate is commit `991a25e04301bccdfe38fa2c3f91ae7810f483a6`, tree `21cff6249c749bfe4884f6c5bcda57b002d12948`, version 2.0.0 with the `scalar75` storage engine. The three later commits through `045649ba62bbf9b2103fc53b4c9bb146a937b989` change only `README.md`.

The `final-aws-01` lanes ran on separate AWS Lightsail guests with official open.mp `v1.6.7.3218`, the pinned Pawn toolchains, and the exact preserved archives. The workloads started on December 4, 2026 at 02:22:39 UTC (Windows) and 02:22:31 UTC (Linux).

| Platform    | Measured workload | Monotonic server span | Verified operations | Native and server exit | Local replay |
| ----------- | ----------------: | --------------------: | ------------------: | ---------------------- | ------------ |
| Windows x86 |      86,400.058 s |    86,429.061732400 s |         200,452,077 | 0 / 0                  | PASS         |
| Linux x86   |      86,400.040 s |    86,424.630964218 s |         200,462,445 | 0 / 0                  | PASS         |

The combined operation count was 400,914,522. Each lane completed 1,441 full reference-model checkpoints. The measured workloads shared about 86,392 seconds, at one-second UTC log resolution. The original parallel dispatch and per-platform 86,400-second gates passed. Both guest boot and workload process identities remained continuous. Maximum callback gaps were 452 ms on Windows and 147 ms on Linux. All original workload, lifecycle, RSS and guest checks passed. Local replay verified both 13-file inventories and matched both remote verdicts. The earlier preflights and interrupted laptop attempt retain their historical scope.

| Platform    | Exact Release ZIP SHA-256                                          | Executed component SHA-256                                         |
| ----------- | ------------------------------------------------------------------ | ------------------------------------------------------------------ |
| Windows x86 | `8930d063ce5db419f3ba551355caebf552bd66746d8cd57acaf8f0bd54474d03` | `cf163ba8ee164bccf721c5301570e5d5c9589af95eba5302dc33288ac65bc99b` |
| Linux x86   | `a54fba9fb5d930ffeb3db275f0df7b207cbb82cb1dd9aebf3e06b47df7f56707` | `f4dffdf4461032def9aef47444306aa06d6dc307ebcdb0da880dab76b5ec4ca7` |

The closure archive `omp-index-2.0.0-cierre-produccion-final-aws-01.zip` retains the original evidence, native supervisor records, local replay, package and runtime provenance, telemetry analysis, gate matrix and residual risks. The matching SHA-256 sidecar and extraction verification are stored with the archive. [Validation scope](omp-index-v2-validation.md#final-production-validation).

The frozen ZIPs retain the README and documentation from the technical candidate. The stable tag points to the later documentation commit. The ZIPs and their original manifests continue to identify the build as `991a25e04301bccdfe38fa2c3f91ae7810f483a6`. Use the [tagged documentation](https://github.com/estxvn/IndexWeaver/tree/v2.0.0) for the current installation and migration instructions.

## Bind the evidence to the candidate

Configure from the final clean Git checkout. Use Win32 on Windows or pass the supported `-m32` compiler and linker flags on Linux. Use a fresh output directory and pass `-DOMP_INDEX_SOURCE_COMMIT=<commit>`, where `<commit>` is the full output of `git rev-parse HEAD`. Build and install the Release configuration. The package builder checks that the stamped build matches the clean packaging checkout. Keep the ZIP and its SHA-256 sidecar next to each other and extract the ZIP into a separate stage.

For container builds, use a native Linux checkout. A Windows checkout mounted into Linux can appear dirty because of line-ending conversion. The configuration preflight accepted the exact clean revision on Windows and on a Linux-native clone. It rejected a mismatched revision on Linux.

Run the official pinned open.mp archive with the corresponding pinned Pawn compiler and candidate stage. The stage contains `components/Index.dll` on Windows or `components/Index.so` on Linux and `include/omp_index.inc` on both platforms. Use an evidence path distinct from all earlier results.

```sh
python scripts/openmp_integration.py \
  --archive OPENMP_ARCHIVE --stage EXTRACTED_VERIFIED_PACKAGE \
  --package CANDIDATE_ZIP --expected-commit FULL_COMMIT \
  --pawncc PINNED_PAWNCC --evidence QUALIFICATION_JSON \
  --duration 86400 --qualification
```

The runner first checks the package checksum, clean source stamp and manifest. It compares every staged file to its manifest digest, then verifies the runtime archive and copied component. The result includes package, component, official executable, Pawn compiler, AMX, exact runtime configuration and runner hashes. The build metadata records the configured dependency pins, source override flag and toolchain. The process uses a private temporary server directory bound only to loopback. The result file signals that the run has started while the server and RSS logs accumulate. The final verdict is written after server exit and evidence validation.

A positive `--duration` below 86,400 seconds exercises the fixture as a smoke test. Its status covers that smoke run. A request for at least 86,400 seconds requires the strict qualification inputs. The earlier pair-only results apply to their original binary hashes.

## Mixed workload

Preparation verifies lifecycle, two game mode resets, ownership and filterscript survival. The measured workload then keeps a 16,384-row bijection and a 32,768-member group registry alive. One group starts with 24,576 members. The remaining members populate 64 smaller groups. Timed callbacks update and read pair batches, erase and reinsert persistent records, move members between groups, page through groups, and recycle scratch slot handles across registry kinds. Periodic temporary records grow, reserve capacity, delete most rows, shrink, verify retained associations and release their allocations. Full pair and group model scans run at the start, at each minute heartbeat and at the end.

The results report workload progress, measured callback and callback-gap times, and sampled table bytes for the two persistent registries. The final result summarizes operation rates and process RSS before and after long-run accumulation. RSS measures the whole runtime process. The table-byte samples measure requested storage for the persistent registries, including their retained capacity.

## Continuity checks

The server workload's elapsed time and the host's monotonic process span must each reach the requested duration. The checker also requires model-consistent work counters, expected full validation checkpoints and equivalent process shutdown markers. Each heartbeat interval allows 15 seconds of scheduling jitter over its one-minute target. A measured gap above five seconds between workload callbacks fails the continuity check. RSS targets a sample every 15 seconds and allows up to 45 seconds between observed samples, including at the run boundaries. Both epoch and monotonic sample clocks are checked to expose sleep or clock discontinuities. These limits detect intervals without evidence while preserving ordinary scheduling jitter.

Use `python -m unittest discover -s scripts -p test_qualification_evidence.py` for lightweight evidence-validation checks. The tests exercise short-run rejection, missing heartbeats, stalled callbacks, gaps in RSS and wall clocks, and mismatched package inputs.
