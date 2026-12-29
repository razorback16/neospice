# Measurements of neospice 0.3.0 against ngspice 47

Status: **measured on 2026-12-28 at tag `v0.3.0` (`9b306f5`), clean tree, on an
Apple M3 Ultra (32 cores) running macOS.** Both programs run as libraries in one
process and their runs alternate. macOS background analysis used about two of the
32 cores (load average about 4).

## Single simulations

42 circuits, 3 warmups and 30 measured pairs each. Every pair must match ngspice's
output within the [documented thresholds](../../../benchmark-methods.md). The ratio is
the median ngspice time divided by the median neospice time, for load, analysis
and cleanup together.

| ngspice solver | Accepted | Geometric mean | neospice faster | Smallest ratio |
|---|---:|---:|---:|---|
| Sparse (default) | 42 of 42 | **2.40×** | 42 | 1.05× (`tran_diode_rc_grid_8`) |
| KLU | 38 of 42 | **1.76×** | 34 | 0.48× (`ac_diode_rc_grid_48`) |

With KLU, neospice is slower on `ac_diode_rc_grid_48` (0.48×),
`ac_diode_rc_grid_24` (0.81×), `tran_diode_rc_grid_48` (0.86×) and
`tran_diode_rc_grid_24` (0.96×). Four circuits are rejected: ngspice has no noise
analysis with KLU (three circuits), and its KLU output for `op_ac_opa1632` fails
the checks.

## Gradients

All derivatives of the output of an LC filter with respect to its components, at
21 frequencies. Medians of 31 runs, in ms.

| Components | neospice adjoint | ngspice finite differences | ngspice `.sens` |
|---:|---:|---:|---:|
| 1 | 0.014 | 0.082 | 1.28 |
| 5 | 0.022 | 0.242 | 2.91 |
| 20 | 0.063 | 1.34 | 11.7 |
| 50 | 0.146 | 5.52 | 35.5 |
| 100 | 0.311 | 19.1 | 95.4 |
| 201 | 0.690 | 73.0 | 289 |

At 201 components the ratios are 106× and 419×. `.sens` computes 3,979
derivatives, including those of parameters that were not requested. The
largest relative difference between the adjoint and `.sens` is 2.3e-10.

## Repeated solves

One component changes, then the circuit is solved again: `update_param` and
`re_solve` in neospice, `alter` and the analysis in ngspice. Medians of 21 runs.

| Circuit | neospice (ms) | ngspice (ms) | Ratio |
|---|---:|---:|---:|
| Resistor mesh, 1,024 nodes | 0.656 | 13.3 | 20× |
| Resistor mesh, 5,041 nodes | 4.28 | 288 | 67× |
| Diode ladder, 1,000 diodes | 1.18 | 1.04 | 0.89× |
| THS4131 op-amp, operating point | 0.0474 | 0.0898 | 1.9× |
| RC grid, 578 unknowns, 61 frequencies | 7.41 | 18.5 | 2.5× |
| THS4131 op-amp, 81 frequencies | 0.267 | 0.353 | 1.3× |

## Reproducibility

Four studies of 1,000 samples, each run twice with 1, 2, 4, 8, 16 and 24 workers.
All 12 batches of each study are bit-identical, and no sample failed.

## Translated device code

`scripts/translator_share.py` regenerates each device model from the ngspice 47
source. For 32 models, 271,309 of the 299,200 committed lines (**90.7 %**) are
unchanged tool output. The total counts every source file of a model, blank
lines excluded. HiSIM_HV 2 is left out, because its descriptor does not use ngspice
47's file names. `asrc` and `ltra` are manual translations.

## Files

- `benchmark-sparse/`, `benchmark-klu/`: results, per-circuit medians, every
  timed pair, and the run's manifest. The raw waveform logs are not copied;
  `raw-summary.json` has their SHA-256.
- `adjoint/`, `incremental/`, `reproducibility/`, `translator/`: results.
- `scripts/run_measurements.sh`: the driver. It uses `tools/run_paired_benchmark.py`,
  `docs/evidence/ieee-access/scripts/` and `neospice_study_repro` of the tag.
- `environment.txt` and `uptime.txt` in each folder: machine, compiler and load.
