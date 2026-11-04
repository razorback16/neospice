# Fuzzing campaign of 2026-10-14: compact provenance archive (development-only)

Status: **development-only provenance**. The campaign itself is described in
[docs/fuzzing.md](../../../fuzzing.md). These files add the machine-readable
traces that support the counts in its table. They come from the campaign's
scratch directory (session `c39196e5…`, `scratchpad/fuzz/`, 370 MB) and were
archived on 2026-11-03.

## Files

- `campaign-log-final-status.txt`: the last libFuzzer status line of each
  `fuzz_parse` / `fuzz_op` round log.
- `finding-inputs-sha256.txt`: SHA-256, size and round/target directory of all
  36 crash and out-of-memory inputs (round 1: 23 `fuzz_parse` and 11
  `fuzz_op`; round 2: 2 `fuzz_op`). The inputs themselves are **not** copied.
  They are mutated derivatives of KiCad vendor-library seeds, and the vendor
  redistribution review is still open
  ([kicad-experiment](../../../kicad-experiment.md#reproduction-and-redistribution)).

## Consistency with docs/fuzzing.md

| Round | Code | `fuzz_parse` runs | `fuzz_op` runs | crashes (parse+op) | OOM | timeouts |
|---|---|---:|---:|---:|---:|---:|
| 1 | `906930c` | 720,452 | 119,520 | 22 + 11 = 33 | 1 | 17 + 70 = 87 |
| 2 | first fixes | 1,022,126 | 527,972 | 0 + 2 = 2 | 0 | 132 + 384 = 516 |
| 3 | `f33a3e5` | 205,109 | 68,311 | 0 | 0 | 49 + 49 = 98 |

Every number matches the table in `docs/fuzzing.md`. The 35 crash inputs and 1
OOM input give the 36 hashes. The documented reduction to **eight defects** is
not recorded in machine-readable form. It is documented by commit `f33a3e5`
("Fix defects found by fuzzing the netlist front end"), whose message lists
them, and by the regression tests that commit added. The ninth fix
(`.control` blocks) came from the filter-design example, not from the fuzzer.

The campaign ran on a contended development machine. The run counts and
crash counts do not depend on load. The timeout counts do: they used a 10 s
libFuzzer timeout and depend on throughput.
