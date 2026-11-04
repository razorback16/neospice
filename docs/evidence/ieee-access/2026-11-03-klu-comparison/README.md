# neospice compared with ngspice 47 using `option klu` (development run, archived)

Status: **development-only**. This directory archives a measurement made on
2026-10-26. It was not re-measured: the author decided against reruns on the
loaded machine. Do not cite it as a release benchmark. The release benchmark is
[2026-10-15-release-2](../../performance/2026-10-15-release-2/README.md)
(368e4eb, 2.03×, ngspice default Sparse).

## What was measured

The same 34-workload population as the release benchmark, run by the paired
in-process harness `tests/bench/bench_comprehensive`. ngspice 47 ran once with
`option klu` (run `klu`) and once with its default Sparse solver (run `sparse`).
Both runs used the same binary, back to back.

| Run | Samples / warmups | Accepted | geomean ngspice/neospice (total) | neospice wins |
|---|---|---:|---:|---:|
| `klu` | 10 / 2 | 30 of 34 | **1.38×** (1.3815) | 20 of 30 |
| `sparse` | 10 / 2 | 34 of 34 | 2.02× (2.0241) | 34 of 34 |

The `sparse` row is a same-binary control. It reproduces the release figure
(2.03×) to within 0.3%. This means that the KLU difference does not come from
the machine state or the build.

ngspice+KLU is faster on 10 workloads. They are all large-matrix workloads
(ratio ngspice/neospice): `dc_mesh_32` 0.97, `dc_mesh_71` 0.64, `dc_mesh_141`
0.45, `ac_rc_grid_24` 0.64, `ac_rc_grid_48` 0.33, `ac_diode_rc_grid_24` 0.63,
`ac_diode_rc_grid_48` 0.34, `tran_diode_rc_grid_8` 0.98,
`tran_diode_rc_grid_24` 0.45, `tran_diode_rc_grid_48` 0.26. See
`klu-medians.csv`.

Four workloads were rejected under KLU. The harness rule is that a workload
counts only if every pair passes the numerical checks. The reasons are in the
raw records and in `klu.log`:

- `noise_divider`, `noise_rc_grid_24`, `noise_diode_rc_grid_24`: ngspice 47
  stops with "Noise simulation is not (yet) supported with 'option KLU'".
- `op_ac_opa1632`: under KLU, ngspice converges to a different operating point.
  The worst signal is `v(x1.127)`, with a normalized error of 2.86. Under
  Sparse, the two engines agree.

## Revision and build

- Source: `main` at `b394d70`, built 2026-10-26 20:07 PDT. `b394d70` has no
  changes under `src/`, `include/`, `tests/`, `tools/` or `python/` relative to
  the release benchmark's `368e4eb`. Only documentation differs
  (`git diff --stat 368e4eb b394d70 -- src include tests tools python` is empty).
- One temporary harness line was added before the build and was reverted after
  it. In `tests/bench/paired_benchmark.hpp`, after the reference load:
  `if (std::getenv("BENCH_REF_KLU")) ng.command("option klu");`
  This changes only the ngspice solver option. Tolerances, workloads and
  neospice are unchanged.
- Build: CMake Release, `CMAKE_CXX_FLAGS=-g -fno-omit-frame-pointer`. This was
  the profiling build in that session.
- Reference: the checksum-pinned ngspice 47 shared library
  (`third_party/ngspice47-reference`, archive SHA-256 `894e6496…f675f`). The
  raw metadata records "ngspice-47" and `num_threads 1`.
- The post-benchmark AMD-LU work (`8914cf7`, `0245478`, `3fd9ca3`) is **not** in
  this measurement. Prototype numbers for that work against KLU exist only in
  the author's notes. They are not archived here.

## Commands (as run)

```sh
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 \
       SPICE_SCRIPTS=$PWD/third_party/ngspice47-reference/shared/share/ngspice/scripts
uptime
BENCH_REF_KLU=1 taskset -c 3 $B --warmup 2 --samples 10 --output e3/klu.jsonl > e3/klu.log 2>&1
uptime
taskset -c 3 $B --warmup 2 --samples 10 --output e3/sparse.jsonl > e3/sparse.log 2>&1
uptime
```

`$B` is the `bench_comprehensive` binary built as described above. Both runs
were pinned to core 3.

## Environment

The machine is a 24-core Intel Core Ultra 9 285K running Linux 6.17. It was
contended during the runs. The load averages (`run-uptime.txt`) were:

- KLU run: 5.98 at the start and 5.54 at the end.
- Sparse run: 5.54 at the start and 8.22 at the end.

There were 10 samples, not the 30 of the release protocol. Use these ratios
only for the qualitative conclusion: KLU removes most of the large-matrix
advantage, and neospice keeps its small-circuit advantage. Do not use them as
precise per-workload numbers.

## Files

- `summary.json`: per-run counts, geometric means, and the SHA-256 and size of
  each raw file.
- `klu-medians.csv`, `sparse-medians.csv`: per-workload medians for each
  timing phase and each engine.
- `klu-timings.jsonl.gz`, `sparse-timings.jsonl.gz`: every measured pair, with
  the timing fields only.
- `klu.log`, `sparse.log`: harness PASS/FAIL output.
- `run-uptime.txt`: the `uptime` lines and exit statuses.

The raw JSONL files (217 MB and 198 MB, with waveforms) are not copied. Their
hashes are in `summary.json`. They remain in the author's scratch space only.

To regenerate the summaries from the raw files:

```sh
python3 docs/evidence/ieee-access/scripts/summarize_paired_jsonl.py OUT \
    klu=klu.jsonl sparse=sparse.jsonl
```
