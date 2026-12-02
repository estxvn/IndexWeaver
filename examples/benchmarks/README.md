# Pawn lookup measurements

The benchmark runs a component package inside the official open.mp x86 distribution. It compares a bounded dense Pawn array, Pawn linear and binary search, a Pawn hash table with linear probing, individual calls to `idx_get`, and 64-row `idx_get_many` calls. Both workloads use a deterministic 75:25 hit-to-miss ratio and the same point-query sequence for every candidate. The dense dataset uses consecutive IDs. The sparse dataset uses arithmetic-spaced IDs and skips the direct-array control.

Each candidate must return the expected result for every query in a warm-up pass. The measured passes use the same generated batches, accumulate a checksum, and check that checksum after timing. Initialization, reservation, data loading, and warm-up stay outside the timed interval. Timings include the Pawn loops, mode dispatch, AMX transitions where present, and result handling. The native batch performs one transition per 64 query rows. Pawn's millisecond clock can report zero for a sufficiently short sample. Preserve those rows and increase the pass count to improve resolution when measuring dedicated workloads.

Build the x86 Release component and the pinned Pawn compiler for 32-bit cells. Fetch and verify the official runtime archive, then run the benchmark from the repository root.

```sh
python scripts/openmp_benchmark.py \
  --archive out/open.mp-linux-x86.tar.gz \
  --component build/Index.so \
  --pawncc build-pawn/pawncc \
  --evidence out/pawn-benchmark
```

On Linux, make the freshly built `libpawnc.so` available to `pawncc`, for example by adding its directory to `LD_LIBRARY_PATH`. Use the Windows ZIP, `Index.dll` and `pawncc.exe` on Windows.

By default, the driver repeats each case five times at 100, 1,000, 10,000 and 100,000 mappings. The fixture limits linear scanning to at most 10,000 mappings by default. Repeat `--size` for a size subset or tune the effort with `--passes`, `--repeats`, and `--linear-up-to`. The driver preserves raw CSVs, server logs, Pawn compiler logs, and metadata with artifact SHA-256 hashes. Use an isolated test server. The workload measures aggregate lookup time on the server thread, separately from timing individual-operation percentiles, storage allocation and growth, or full server tick latency.
