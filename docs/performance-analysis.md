# Performance compared with ngspice 47

neospice is **about 2× faster than ngspice 47** on the project's paired
benchmark:

| ngspice 47 solver | Workloads accepted | Geometric-mean speedup | neospice faster |
|---|---:|---:|---:|
| Sparse (default) | 42 of 42 | **2.40×** | 42 |
| KLU (optional) | 38 of 42 | **1.76×** | 34 |

The [December 28, 2026 run](evidence/joss/2026-12-28-v0.3.0/README.md) measured version
0.3.0 on an Apple M3 Ultra (macOS), with 30 measured pairs
and three warmups per workload. Every pair must match ngspice's output within
the documented thresholds; a failed pair disqualifies its workload. The four
workloads rejected under KLU are three noise analyses, which ngspice does not
support with KLU, and `op_ac_opa1632`, whose KLU output fails the checks.

The result describes this population and this machine. It does not establish a
universal speedup.

## Where neospice is faster and slower

- **Large linear circuits** gain most: 27× on `dc_mesh_141` and 24× on
  `tran_rc_grid_48` against Sparse. AMD ordering gives the DC mesh gains, and
  cheaper refactorization the transient ones
  ([attribution runs](evidence/ieee-access/2026-11-03-speedup-attribution/README.md)).
  Against KLU the same two workloads give 1.3× and 3.4×.
- **Small circuits** (the divider, RC, RLC and pulse decks) run 1.7× to 6.8×
  faster.
- **Transistor-level transients** gain least: 1.05× to 1.30×.
- **Diode-RC grids** are the weak spot against KLU: the 24- and 48-node AC and
  transient grids run at 0.48× to 0.96×.

## All workloads

Median **total** times against Sparse, in milliseconds: load, analysis and
cleanup. A ratio above 1 favors neospice.

| Workload | neospice (ms) | ngspice 47 (ms) | Ratio, Sparse | Ratio, KLU |
|---|---:|---:|---:|---:|
| `dc_ths4131` | 0.3980 | 0.5305 | 1.33× | 1.42× |
| `dc_divider` | 0.0385 | 0.0671 | 1.74× | 1.81× |
| `ac_ths4131_10` | 0.6398 | 0.8139 | 1.27× | 1.52× |
| `ac_ths4131_1000` | 22.6216 | 26.0750 | 1.15× | 1.65× |
| `ac_rc` | 0.0473 | 0.1231 | 2.60× | 2.81× |
| `tran_rc` | 0.3819 | 1.5766 | 4.13× | 5.06× |
| `tran_rlc` | 0.4003 | 1.8714 | 4.68× | 5.84× |
| `tran_pulse` | 0.1711 | 1.1597 | 6.78× | 7.18× |
| `noise_divider` | 0.0585 | 0.1377 | 2.35× | rejected |
| `sweep_divider` | 0.2162 | 0.9761 | 4.52× | 4.81× |
| `op_ac_ths4131` | 0.5992 | 0.8626 | 1.44× | 1.73× |
| `op_ac_opa1632` | 5.3965 | 7.1695 | 1.33× | rejected |
| `dc_mesh_10` | 0.3186 | 0.5867 | 1.84× | 1.97× |
| `dc_mesh_32` | 4.3239 | 18.6793 | 4.32× | 1.72× |
| `dc_mesh_71` | 26.4669 | 314.7734 | 11.89× | 1.55× |
| `dc_mesh_141` | 155.4323 | 4236.0770 | 27.25× | 1.32× |
| `dc_diode_ladder_100` | 0.3815 | 0.7055 | 1.85× | 2.07× |
| `dc_diode_ladder_1000` | 3.7506 | 6.8978 | 1.84× | 2.08× |
| `dc_diode_ladder_5000` | 20.0612 | 36.3710 | 1.81× | 2.05× |
| `dc_diode_ladder_20000` | 97.2359 | 159.4173 | 1.64× | 1.89× |
| `ac_rc_grid_8` | 0.5664 | 0.8528 | 1.51× | 1.69× |
| `tran_rc_grid_8` | 3.0841 | 6.2878 | 2.04× | 2.15× |
| `ac_rc_grid_24` | 10.3824 | 22.7351 | 2.19× | 1.14× |
| `tran_rc_grid_24` | 34.1017 | 281.0995 | 8.24× | 2.46× |
| `ac_rc_grid_48` | 74.6980 | 299.5400 | 4.01× | 1.00× |
| `tran_rc_grid_48` | 173.1273 | 4132.3778 | 23.87× | 3.36× |
| `noise_rc_grid_24` | 15.0379 | 26.6192 | 1.77× | rejected |
| `ac_diode_rc_grid_8` | 0.8480 | 1.2527 | 1.48× | 1.68× |
| `tran_diode_rc_grid_8` | 11.4276 | 11.9655 | 1.05× | 1.12× |
| `ac_diode_rc_grid_24` | 20.8213 | 33.3356 | 1.60× | 0.81× |
| `tran_diode_rc_grid_24` | 142.5194 | 385.6402 | 2.71× | 0.96× |
| `ac_diode_rc_grid_48` | 212.4890 | 396.9209 | 1.87× | 0.48× |
| `tran_diode_rc_grid_48` | 958.3269 | 4752.9917 | 4.96× | 0.86× |
| `noise_diode_rc_grid_24` | 29.6657 | 40.4817 | 1.36× | rejected |
| `tran_bsim4_inv_chain_8` | 71.9460 | 78.5356 | 1.09× | 1.11× |
| `tran_bsim4_inv_chain_32` | 290.5574 | 305.8523 | 1.05× | 1.09× |
| `tran_bsim3_inv_chain_8` | 50.9830 | 57.1346 | 1.12× | 1.17× |
| `tran_bsim3_inv_chain_32` | 202.5099 | 217.4284 | 1.07× | 1.09× |
| `op_ac_bsim4_opamp` | 0.1498 | 0.3893 | 2.60× | 2.85× |
| `tran_bsim4_opamp` | 6.3220 | 7.8033 | 1.23× | 1.27× |
| `op_ac_bsim3_opamp` | 0.2324 | 0.8341 | 3.59× | 3.47× |
| `tran_bsim3_opamp` | 4.5319 | 5.8734 | 1.30× | 1.37× |

The headline is the geometric mean of the per-workload ratios, with equal weight
per workload. Each column uses only its accepted workloads. The
[evidence](evidence/joss/2026-12-28-v0.3.0/README.md) has each phase's
medians and ranges, the manifest and the raw-sample hashes.

## Other recorded runs

The [November 11, 2026 run](evidence/ieee-access/2026-11-11-benchmark/README.md)
on the same machine measured `cf883ba`: 2.36× against Sparse and 1.71× against KLU.

The runs below are on an Intel Core Ultra 9 285K (Linux) with the first 34 of the 42
workloads. The host, compiler and population differ from the run above, so the
figures are not directly comparable.

| Run | Commit | Geometric mean, Sparse | neospice faster |
|---|---|---:|---:|
| [October 15, 2026](evidence/performance/2026-10-15-release-2/README.md) | `368e4eb` | 2.03× | 34 of 34 |
| [October 15, 2026](evidence/performance/2026-10-15-release/README.md) | `b540d30` | 1.95× | 30 of 34 |
| [October 14, 2026](evidence/performance/2026-10-14-release/README.md) | `906930c` | 1.93× | 30 of 34 |

Between the two October 15 runs ngspice's medians moved by −8% to +5% with its
code unchanged, so treat single-workload differences of that size as noise.

## Timing boundaries

| Phase | Included work |
|---|---|
| Load | Public loading, file reads, and include resolution |
| Analysis | Requested analyses, deferred setup, and owned output materialization |
| Cleanup | Circuit/reference-plot cleanup |
| Total | Contiguous interval containing those three phases |

Initialization is outside the timers. Returned output objects survive cleanup
for comparison. Their destruction is outside both engines' timers. Every pair
must pass status, signal, axis, and value checks. A failed pair disqualifies its
case. The analysis phase is not isolated factorization or Newton time.

## Reproduce

Follow [benchmark methods](benchmark-methods.md) to build the comprehensive
harness and run `tools/run_paired_benchmark.py`. Use
`tools/report_paired_benchmark.py` on the full raw output directory to generate
CSV, Markdown, and figures. Preserve the manifest and raw records with results.

See [architecture](neospice-design.md) for the current engine design.
