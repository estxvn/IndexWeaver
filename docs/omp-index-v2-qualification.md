# Continuous qualification of the exact candidate

The [qualification workflow](../.github/workflows/qualify.yml) accepts the full audited candidate commit on the development branch. It builds Windows x86 and Linux x86 from that checkout, packages each build, runs a short lifecycle test, and starts the 24-hour mixed workload on the verified package. The workflow has no publishing steps. Local qualification uses the same scripts.

## Bind the evidence to the candidate

Configure from the final clean Git checkout. Use Win32 on Windows or pass the supported `-m32` compiler and linker flags on Linux. Use a fresh output directory and pass `-DOMP_INDEX_SOURCE_COMMIT=<commit>`, where `<commit>` is the full output of `git rev-parse HEAD`. Build and install the Release configuration. The package builder checks that the stamped build matches the clean packaging checkout. Keep the ZIP and its SHA-256 sidecar next to each other and extract the ZIP into a separate stage.

For container builds, use a native Linux checkout. A Windows checkout mounted into Linux can appear dirty because of line-ending conversion. The configuration preflight accepted the exact clean revision on Windows and on a Linux-native clone. It rejected a mismatched revision on Linux.

Run the official pinned open.mp archive with the corresponding pinned Pawn compiler and candidate stage. The stage contains `components/Index.dll` on Windows or `components/Index.so` on Linux and `include/omp_index.inc` on both platforms. Use an evidence path distinct from all earlier results.

~~~sh
python scripts/openmp_integration.py \
  --archive OPENMP_ARCHIVE --stage EXTRACTED_VERIFIED_PACKAGE \
  --package CANDIDATE_ZIP --expected-commit FULL_COMMIT \
  --pawncc PINNED_PAWNCC --evidence QUALIFICATION_JSON \
  --duration 86400 --qualification
~~~

The runner first checks the package checksum, clean source stamp and manifest. It compares every staged file to its manifest digest, then verifies the runtime archive and copied component. The result includes package, component, official executable, Pawn compiler, AMX, exact runtime configuration and runner hashes. The build metadata records the configured dependency pins, source override flag and toolchain. The process uses a private temporary server directory bound only to loopback. The result file signals that the run has started while the server and RSS logs accumulate. The final verdict is written after server exit and evidence validation.

A positive `--duration` below 86,400 seconds exercises the fixture as a smoke test. Its status covers that smoke run. A request for at least 86,400 seconds requires the strict qualification inputs. The earlier pair-only results apply to their original binary hashes.

## Mixed workload

Preparation verifies lifecycle, two game mode resets, ownership and filterscript survival. The measured workload then keeps a 16,384-row bijection and a 32,768-member group registry alive. One group starts with 24,576 members. The remaining members populate 64 smaller groups. Timed callbacks update and read pair batches, erase and reinsert persistent records, move members between groups, page through groups, and recycle scratch slot handles across registry kinds. Periodic temporary records grow, reserve capacity, delete most rows, shrink, verify retained associations and release their allocations. Full pair and group model scans run at the start, at each minute heartbeat and at the end.

The results report workload progress, measured callback and callback-gap times, and sampled table bytes for the two persistent registries. The final result summarizes operation rates and process RSS before and after long-run accumulation. RSS measures the whole runtime process. The table-byte samples measure requested storage for the persistent registries, including their retained capacity.

## Continuity checks

The server workload's elapsed time and the host's monotonic process span must each reach the requested duration. The checker also requires model-consistent work counters, expected full validation checkpoints and equivalent process shutdown markers. Each heartbeat interval allows 15 seconds of scheduling jitter over its one-minute target. A measured gap above five seconds between workload callbacks fails the continuity check. RSS targets a sample every 15 seconds and allows up to 45 seconds between observed samples, including at the run boundaries. Both epoch and monotonic sample clocks are checked to expose sleep or clock discontinuities. These limits detect intervals without evidence while preserving ordinary scheduling jitter.

Use `python -m unittest discover -s scripts -p test_qualification_evidence.py` for lightweight evidence-validation checks. The tests exercise short-run rejection, missing heartbeats, stalled callbacks, gaps in RSS and wall clocks, and mismatched package inputs.
