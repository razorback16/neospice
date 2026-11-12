# Final paired benchmark at the evidence tag

Status: **measured on 2026-11-11 at `ieee-access-evidence-2026-11-11`
(`cf883ba`), clean tree, on an Apple M3 Ultra (32 cores) running macOS.** This
is the final benchmark. The harness is `bench_comprehensive` built
from `cf883ba`. Each run recorded `complete=true` and `evidence_valid=true`.

## Results

The population has 42 workloads: the 34 release workloads plus 8 BSIM3/BSIM4
transistor-level workloads (see
[`docs/benchmark-methods.md`](../../../benchmark-methods.md)). Each run used 3
warmups and **30 measured pairs per workload**, with ngspice 47 on one thread.

| Column | Accepted | Equal-weight geometric mean of ngspice/neospice `total_us` medians | neospice lower median |
|---|---:|---:|---:|
| `sparse` (ngspice default Sparse) | 42 of 42 | **2.360008342609204** (**2.36×**) | 40 of 42 |
| `klu` (ngspice 47 built with KLU, `option klu`) | 38 of 42 | **1.709640751526149** (**1.71×**) | 33 of 38 |

Sparse losses (ratio below 1): `tran_diode_rc_grid_8` 0.911, `tran_bsim4_inv_chain_32` 0.997.

KLU losses: `tran_diode_rc_grid_8` 0.978, `ac_diode_rc_grid_24` 0.812, `tran_diode_rc_grid_24` 0.867, `ac_diode_rc_grid_48` 0.480, `tran_diode_rc_grid_48` 0.813.

KLU rejections. The harness counts a workload only if every pair passes the
numerical checks:

- `noise_divider`: ngspice 47 with KLU stops with "Noise simulation is not (yet) supported with 'option KLU'".
- `op_ac_opa1632`: the harness reported "Output validation failed: v(x1.53)" under KLU (maximum normalized error 5.68e+09). Under Sparse the same workload qualifies.
- `noise_rc_grid_24`: ngspice 47 with KLU stops with "Noise simulation is not (yet) supported with 'option KLU'".
- `noise_diode_rc_grid_24`: ngspice 47 with KLU stops with "Noise simulation is not (yet) supported with 'option KLU'".

The 2026-11-10 run at the previous tag (`52e7418`) measured 2.45× and 1.79×; see
[`../2026-11-10-benchmark/`](../2026-11-10-benchmark/). The drop comes from
neospice. Over the 42 Sparse workloads the geometric mean of the per-workload
ratio of this run's median `total_us` to the previous run's is 1.044 for
neospice and 1.004 for ngspice 47; for the 38 KLU workloads it is 1.030 and
0.985. The largest neospice increases are the noise grids
(`noise_rc_grid_24` 1.20, `noise_diode_rc_grid_24` 1.17) and the diode
ladders (1.10 to 1.13). Two commits cause it
([`slowdown-diagnosis/`](slowdown-diagnosis/README.md)):

- **Load time, `6705330`** (reads card names and nodes as 47's INPgetNetTok
  does). It copied every device card's tokens and looked up every token in
  the model table. neospice load rose 1 to 4 % on the seven smallest decks,
  7 to 10 % on nine ths4131 and BSIM decks, and 14 to 23 % on the other 26. `3783d5b`, after
  the tag, skips that work for cards whose tokens are one field each, with the
  same parse result. It removes most of the rise on the flat R/D decks and
  about half on the op-amp macromodels, whose E/F/G/H cards keep the old path.
- **Noise analysis time, `316eb90`** (writes the integrated-noise plot).
  neospice now integrates every noise generator at every frequency with 47's
  `Nintegrate`, as 47 does on every noise analysis (`resnoise.c`). The
  previous tag did not do this work, so its noise ratios compared neospice
  without the integration against 47 with it. This cost stays.

With the previous run's neospice load times and noise-analysis times
substituted, the geometric mean of the neospice ratio is 1.002 (Sparse) and
0.995 (KLU): load time and noise-analysis time account for the change.
`6705330` is about 85 % of the load rise on the diode ladder; the rest is
spread over other commits of the range. The numbers above are the
measurement at the tag and do not include `3783d5b`.

Each column's geometric mean uses only its accepted workloads, so the two
columns cover different populations (42 and 38). The per-workload ratios:

| Workload | Sparse: ngspice / neospice (total) | KLU: ngspice / neospice (total) |
|---|---:|---:|
| `dc_ths4131` | 1.392 | 1.480 |
| `dc_divider` | 1.759 | 1.841 |
| `ac_ths4131_10` | 1.304 | 1.537 |
| `ac_ths4131_1000` | 1.159 | 1.639 |
| `ac_rc` | 2.636 | 2.844 |
| `tran_rc` | 4.716 | 4.795 |
| `tran_rlc` | 4.841 | 5.369 |
| `tran_pulse` | 6.268 | 6.492 |
| `noise_divider` | 2.303 | rejected |
| `sweep_divider` | 3.891 | 4.335 |
| `op_ac_ths4131` | 1.458 | 1.740 |
| `op_ac_opa1632` | 1.260 | rejected |
| `dc_mesh_10` | 1.901 | 2.002 |
| `dc_mesh_32` | 4.412 | 1.768 |
| `dc_mesh_71` | 11.876 | 1.573 |
| `dc_mesh_141` | 25.595 | 1.256 |
| `dc_diode_ladder_100` | 1.806 | 1.926 |
| `dc_diode_ladder_1000` | 1.745 | 2.006 |
| `dc_diode_ladder_5000` | 1.711 | 1.973 |
| `dc_diode_ladder_20000` | 1.680 | 1.921 |
| `ac_rc_grid_8` | 1.574 | 1.719 |
| `tran_rc_grid_8` | 1.945 | 2.010 |
| `ac_rc_grid_24` | 2.254 | 1.164 |
| `tran_rc_grid_24` | 7.911 | 2.384 |
| `ac_rc_grid_48` | 3.918 | 1.013 |
| `tran_rc_grid_48` | 22.953 | 3.256 |
| `noise_rc_grid_24` | 1.806 | rejected |
| `ac_diode_rc_grid_8` | 1.459 | 1.654 |
| `tran_diode_rc_grid_8` | 0.911 | 0.978 |
| `ac_diode_rc_grid_24` | 1.599 | 0.812 |
| `tran_diode_rc_grid_24` | 2.380 | 0.867 |
| `ac_diode_rc_grid_48` | 1.878 | 0.480 |
| `tran_diode_rc_grid_48` | 4.701 | 0.813 |
| `noise_diode_rc_grid_24` | 1.364 | rejected |
| `tran_bsim4_inv_chain_8` | 1.034 | 1.056 |
| `tran_bsim4_inv_chain_32` | 0.997 | 1.048 |
| `tran_bsim3_inv_chain_8` | 1.101 | 1.138 |
| `tran_bsim3_inv_chain_32` | 1.037 | 1.048 |
| `op_ac_bsim4_opamp` | 2.577 | 2.794 |
| `tran_bsim4_opamp` | 1.187 | 1.203 |
| `op_ac_bsim3_opamp` | 3.610 | 3.587 |
| `tran_bsim3_opamp` | 1.234 | 1.255 |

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
    path = Path("docs/evidence/ieee-access/2026-11-11-benchmark") / name / "timings.csv"
    with path.open() as stream:
        rows = [r for r in csv.DictReader(stream) if r["phase"] == "total_us"]
    ratios = [float(r["reference_over_neo"]) for r in rows]
    wins = sum(x > 1 for x in ratios)
    print(name, len(ratios), statistics.geometric_mean(ratios), wins)
```

The snippet prints `sparse 42 2.360008342609204 40` and
`klu 38 1.709640751526149 33`.

## Load

The driver waited for the one-minute load average to drop below 4.0 before
timing. The `uptime` lines before and after each step are in each
`uptime.txt`. The Sparse run started at a one-minute load of 3.22, with a five-minute load of 8.93. The KLU run
ended at a one-minute load of 1.12. Other interactive sessions were running on the machine, so the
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
  `tools/report_paired_benchmark.py` as of `cf883ba`. Only accepted
  workloads have timing rows.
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
| `sparse` | `30b77e90423dd3798a52981f569ebf87186d6e24983dfb669d4ba085264ea2fa` | 537,267,925 |
| `klu` | `f630e91961b65c0eded8e6eb56b075ff02817c2653b1fbd4588b9d5e587ab6c7` | 570,458,623 |

The binary SHA-256 of `bench_comprehensive` is
`d04b1ffbb913291e766c6aa0ab8bcbd7290b5d41195aa4402879ce6f2851bfce`.
