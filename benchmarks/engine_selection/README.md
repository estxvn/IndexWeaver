# Controlled storage selection on x86

This opt-in project builds six table variants in separate executables. It generates headers in the build tree from the existing scalar table. The component and Pawn API remain unchanged.

| Variant | Placement and lookup | Deletion | Maximum configured load |
| --- | --- | --- | --- |
| `scalar75` | Current scalar linear probe and seven-bit fingerprint. A miss ends at the first empty control byte. | Current backward shift computes each resident's home. | 75% |
| `scalar62` | Current scalar probe. | Current backward shift. | 62.5% |
| `scalar50` | Current scalar probe. | Current backward shift. | 50% |
| `scalar_distance4` | Scalar placement with four tag bits and four bits of saturated displacement. | Backward shift reuses exact displacement and recomputes a saturated displacement. | 75% |
| `robin8` | Robin Hood placement and eight bits of saturated displacement, with early-out when exact displacement proves absence. | Backward shift stops at an empty control or a resident at home. Saturated displacement is recomputed when moving entries. | 75% |
| `robin4` | Robin Hood placement with four tag bits and four bits of saturated displacement. An exact displacement can prove absence first. | The same Robin Hood backward shift. | 75% |

Zero always means empty. In the displacement variants, positive codes represent distance plus one, capped at the largest code. Full keys determine equality. An inexact code never produces an early-out. All candidates have one metadata byte per slot and the same allocator and slot allocation layout. The lower load ceilings can allocate larger slabs at the same row count because bounds are powers of two.

## Run

After both prior 24-hour processes end, keep the machine quiet and run the Linux and Windows lanes serially. Use the host coordinator to confirm process termination. The measurement script records both final verdicts or coordinator-archived interruption records with hashes of the raw evidence. An interruption allows measurement to proceed after both processes stop and gives no qualification credit.

~~~sh
cmake -S benchmarks/engine_selection -B BUILD -G Ninja -DCMAKE_CXX_FLAGS=-m32 \
  -DCMAKE_BUILD_TYPE=Release -DOMP_INDEX_ENGINE_SOURCE_COMMIT=FULL_SHA
cmake --build BUILD --config Release --parallel 2
python3 benchmarks/engine_selection/measure.py --build BUILD \
  --evidence-dir EARLIER_PAIR_EVIDENCE --output OUT
~~~

Use `-A Win32` and, if needed, `-DPython3_EXECUTABLE=PATH_TO_PYTHON` with MSVC. Release generator flags otherwise apply. To benchmark an immutable scalar source snapshot separately from the benchmark worktree, pass its root as `-DOMP_INDEX_ENGINE_REFERENCE_ROOT=PATH` and bind its full Git SHA. The output includes an allocator fault check for every normal and synthetic executable. Any correctness, allocation, or trace mismatch stops that lane.

Use a fresh output directory for each run. The typical matrix uses seeds 2026 through 2030, three equal-row counts from 10,000 to 1,000,000, dense, sparse, and aligned-stride integer distributions, a fixed 50% load and 262,144 slots, and a growth workload. The fixed-load and growth cases also use an inline three-cell value to represent the larger slot width of the x86 group directory. This measures locality with a wider record. It does not simulate group bucket management. Length 448 synthetic cases force distance saturation and wraparound using an artificial mixer compiled into separate executables. That mixer does not exercise the production hash on adversarial keys.

## Interpret the evidence

The matrix checks matched insert, hit, miss, update, churn and erase results for every subprocess and rotates candidate order by seed. Setup, checking full state between phases, and checksum calculation for the expected trace stay outside timing. Timed lookups check their returned values. Churn is one deletion plus one new insertion at steady live row count. The raw erase trace uses one table lookup, so this result alone does not quantify deletion in the registry wrapper. The scalar-only duplicate-probe control compares get-then-erase against a resolved erase that captures the same value. Both variants check the removed value. This isolates a possible duplicate lookup cost without changing the component.

- `raw.csv` has phase times, operation counts, checksums, requested live and peak bytes, slot counts, and allocation counts. The block percentiles are the per-operation averages within blocks of up to 128 operations.
- `paired-summary.json` reports the median of the candidate-to-reference changes, pairing by seed within each exact workload. Equal-row cases may use different physical load. Fixed-load cases keep both rows and slots equal.
- `metadata.json` records the source SHA, compiler, flags, generated-header and binary hashes, earlier verdict or interruption digests, and the status of the correctness checks.

Do not use a synthetic win or any one phase as the backend decision. Compare hits and misses, removal and churn on both x86 targets. Check requested memory, peak growth and allocator correctness before assessing a timing gain. Repeat the exact historical engine comparison separately to quantify IndexWeaver 1.1 regressions. A changed storage candidate still needs registry-level transaction tests and native runtime qualification on the resulting exact binary.
