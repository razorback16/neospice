# Final paired benchmark at the evidence tag

> Superseded by [`../2026-11-11-benchmark/`](../2026-11-11-benchmark/README.md), measured at the tag `ieee-access-evidence-2026-11-11`.

Status: **measured on 2026-11-10 at `ieee-access-evidence-2026-11-10`
(`52e7418`), clean tree, on an Apple M3 Ultra (32 cores) running macOS.** This
is the final benchmark. The harness is `bench_comprehensive` built
from `52e7418`. Each run recorded `complete=true` and `evidence_valid=true`.

## Results

The population has 42 workloads: the 34 release workloads plus 8 BSIM3/BSIM4
transistor-level workloads (see
[`docs/benchmark-methods.md`](../../../benchmark-methods.md)). Each run used 3
warmups and **30 measured pairs per workload**, with ngspice 47 on one thread.

| Column | Accepted | Equal-weight geometric mean of ngspice/neospice `total_us` medians | neospice lower median |
|---|---:|---:|---:|
| `sparse` (ngspice default Sparse) | 42 of 42 | **2.4549318464593326** (**2.45×**) | 41 of 42 |
| `klu` (ngspice 47 built with KLU, `option klu`) | 38 of 42 | **1.787194862799688** (**1.79×**) | 33 of 38 |

Sparse loss (ratio below 1): `tran_diode_rc_grid_8` 0.928.

KLU losses: `tran_diode_rc_grid_8` 0.973, `ac_diode_rc_grid_24` 0.829, `tran_diode_rc_grid_24` 0.888, `ac_diode_rc_grid_48` 0.484, `tran_diode_rc_grid_48` 0.823.

KLU rejections. The harness counts a workload only if every pair passes the
numerical checks:

- `noise_divider`: ngspice 47 with KLU stops with "Noise simulation is not (yet) supported with 'option KLU'".
- `op_ac_opa1632`: the harness reported "Output validation failed: v(x1.53)" under KLU (maximum normalized error 5.68e+09). Under Sparse the same workload qualifies.
- `noise_rc_grid_24`: ngspice 47 with KLU stops with "Noise simulation is not (yet) supported with 'option KLU'".
- `noise_diode_rc_grid_24`: ngspice 47 with KLU stops with "Noise simulation is not (yet) supported with 'option KLU'".

Each column's geometric mean uses only its accepted workloads, so the two
columns cover different populations (42 and 38). The per-workload ratios:

| Workload | Sparse: ngspice / neospice (total) | KLU: ngspice / neospice (total) |
|---|---:|---:|
| `dc_ths4131` | 1.485 | 1.570 |
| `dc_divider` | 1.778 | 1.883 |
| `ac_ths4131_10` | 1.354 | 1.621 |
| `ac_ths4131_1000` | 1.160 | 1.657 |
| `ac_rc` | 2.693 | 2.938 |
| `tran_rc` | 4.466 | 5.093 |
| `tran_rlc` | 4.675 | 5.808 |
| `tran_pulse` | 5.971 | 6.861 |
| `noise_divider` | 2.531 | rejected |
| `sweep_divider` | 3.982 | 4.124 |
| `op_ac_ths4131` | 1.511 | 1.853 |
| `op_ac_opa1632` | 1.304 | rejected |
| `dc_mesh_10` | 2.085 | 2.230 |
| `dc_mesh_32` | 4.838 | 1.937 |
| `dc_mesh_71` | 12.695 | 1.657 |
| `dc_mesh_141` | 26.790 | 1.307 |
| `dc_diode_ladder_100` | 1.985 | 2.266 |
| `dc_diode_ladder_1000` | 1.947 | 2.249 |
| `dc_diode_ladder_5000` | 1.923 | 2.213 |
| `dc_diode_ladder_20000` | 1.793 | 2.104 |
| `ac_rc_grid_8` | 1.653 | 1.849 |
| `tran_rc_grid_8` | 1.957 | 2.040 |
| `ac_rc_grid_24` | 2.319 | 1.209 |
| `tran_rc_grid_24` | 8.356 | 2.407 |
| `ac_rc_grid_48` | 4.015 | 1.029 |
| `tran_rc_grid_48` | 23.867 | 3.305 |
| `noise_rc_grid_24` | 2.152 | rejected |
| `ac_diode_rc_grid_8` | 1.560 | 1.838 |
| `tran_diode_rc_grid_8` | 0.928 | 0.973 |
| `ac_diode_rc_grid_24` | 1.637 | 0.829 |
| `tran_diode_rc_grid_24` | 2.478 | 0.888 |
| `ac_diode_rc_grid_48` | 1.880 | 0.484 |
| `tran_diode_rc_grid_48` | 4.833 | 0.823 |
| `noise_diode_rc_grid_24` | 1.600 | rejected |
| `tran_bsim4_inv_chain_8` | 1.021 | 1.052 |
| `tran_bsim4_inv_chain_32` | 1.006 | 1.012 |
| `tran_bsim3_inv_chain_8` | 1.093 | 1.135 |
| `tran_bsim3_inv_chain_32` | 1.035 | 1.052 |
| `op_ac_bsim4_opamp` | 2.792 | 3.129 |
| `tran_bsim4_opamp` | 1.181 | 1.217 |
| `op_ac_bsim3_opamp` | 3.677 | 3.920 |
| `tran_bsim3_opamp` | 1.226 | 1.282 |

## Summary calculation

Use the `total_us` rows of each `timings.csv`. For each workload, divide the
ngspice median by the neospice median. The equally weighted geometric mean of
those ratios is the figure above. It is not the ratio of summed times or a
prediction for an arbitrary circuit.

```python
import csv
import statistics
from pathlib import Path

for name in ("sparse", "klu"):
    path = Path("docs/evidence/ieee-access/2026-11-10-benchmark") / name / "timings.csv"
    with path.open() as stream:
        rows = [r for r in csv.DictReader(stream) if r["phase"] == "total_us"]
    ratios = [float(r["reference_over_neo"]) for r in rows]
    wins = sum(x > 1 for x in ratios)
    print(name, len(ratios), statistics.geometric_mean(ratios), wins)
```

The snippet prints `sparse 42 2.4549318464593326 41` and
`klu 38 1.787194862799688 33`.

## Load

The driver waited for the one-minute load average to drop below 4.0 before
timing. The `uptime` lines before and after each step are in each
`uptime.txt`. The Sparse run started at a one-minute load of 3.63. The KLU run
ended at 1.58. Other interactive sessions were running on the machine, so the
load was not zero. System observations do not prove that no other job
competed for the cores.

## Host comparison

This host (Apple M3 Ultra, macOS) is not the host of the October release
benchmark (Intel Core Ultra 9 285K, Linux, 34 workloads, 2.03×;
[`../../performance/2026-10-15-release-2/`](../../performance/2026-10-15-release-2/README.md)).
The workload set, the CPU, the operating system and the compiler differ, so
the numbers are not directly comparable.

## Files

Each of `sparse/` and `klu/` holds:

- `manifest.json`: commands, environment, inventories, system observations and
  artifact hashes.
- `summary.json`: all workload results and timing summaries (the harness's
  `summary.json`).
- `timings.csv`, `qualification.csv`, `report.md`, `timing-total.svg`,
  `qualification.svg`, `report-manifest.json`: output of
  `tools/report_paired_benchmark.py` as of `e655bda` (the tag's version
  checked every run against the Sparse solver and refused the KLU run; the
  fix reads the solver from the recorded command). Only accepted workloads
  have timing rows.
- `<name>-timings.jsonl.gz`, `<name>-medians.csv`: every measured pair with the
  timing fields only, and per-workload medians, from
  `scripts/summarize_paired_jsonl.py`.
- `raw-summary.json`: the output of `summarize_paired_jsonl.py` for this run,
  with the SHA-256 and size of the raw `pairs.jsonl`.
- `environment.txt`, `uptime.txt`, `runner.log`, `stdout.log` and
  `stderr.log`: host record, load lines and harness output. `runner.log` is
  empty.

The raw `pairs.jsonl` waveform logs are not copied:

| Column | SHA-256 | Bytes |
|---|---|---:|
| `sparse` | `357d9c60f9cd5bb135268f682166d758f33d5afd2f0f653c49264a9638684e44` | 537,488,433 |
| `klu` | `7b662542b728e9d75445ad7ceae37d11d11fe560e587432ed14a32323f2fe3c3` | 570,459,626 |

The binary SHA-256 of `bench_comprehensive` is
`ad890f54ba850f90c7c1c0c3ebfadab981057f14d78c22f88e964d0c68d4b7e2`.
