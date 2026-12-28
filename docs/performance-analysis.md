# Performance compared with ngspice 47

neospice is **about 2× faster than ngspice 47** on the project's paired
benchmark:

| ngspice 47 solver | Workloads accepted | Geometric-mean speedup | neospice faster |
|---|---:|---:|---:|
| Sparse (default) | 42 of 42 | **2.36×** | 40 |
| KLU (optional) | 38 of 42 | **1.71×** | 33 |

The [November 11, 2026 run](evidence/ieee-access/2026-11-11-benchmark/README.md)
measured commit `cf883ba` on an Apple M3 Ultra (macOS), with 30 measured pairs
and three warmups per workload. Every pair must match ngspice's output within
the documented thresholds; a failed pair disqualifies its workload. The four
workloads rejected under KLU are three noise analyses, which ngspice does not
support with KLU, and `op_ac_opa1632`, whose KLU output fails the checks.

The result describes this population and this machine. It does not establish a
universal speedup. Later engine work is not in these numbers.

## Where neospice is faster and slower

- **Large linear circuits** gain most: up to 25.6× on `dc_mesh_141` and 23.0×
  on `tran_rc_grid_48` against Sparse. AMD ordering gives the DC mesh gains, and
  cheaper refactorization the transient ones
  ([attribution runs](evidence/ieee-access/2026-11-03-speedup-attribution/README.md)).
  Against KLU the same two workloads give 1.3× and 3.3×.
- **Small circuits** (the divider, RC, RLC and pulse decks) run 1.8× to 6.3×
  faster.
- **Transistor-level transients** are close to parity: 1.03× to 1.23×, and
  0.997× on `tran_bsim4_inv_chain_32`.
- **Diode-RC grids** are the weak spot. `tran_diode_rc_grid_8` is 0.91× against
  Sparse, and four of the five losses to KLU are the 24- and 48-node AC and
  transient grids (0.48× to 0.87×).

## All workloads

Median **total** times against Sparse, in milliseconds: load, analysis and
cleanup. A ratio above 1 favors neospice.

| Workload | neospice (ms) | ngspice 47 (ms) | Ratio, Sparse | Ratio, KLU |
|---|---:|---:|---:|---:|
| `dc_ths4131` | 0.3625 | 0.5044 | 1.39× | 1.48× |
| `dc_divider` | 0.0375 | 0.0659 | 1.76× | 1.84× |
| `ac_ths4131_10` | 0.5941 | 0.7746 | 1.30× | 1.54× |
| `ac_ths4131_1000` | 22.4664 | 26.0308 | 1.16× | 1.64× |
| `ac_rc` | 0.0466 | 0.1229 | 2.64× | 2.84× |
| `tran_rc` | 0.3376 | 1.5919 | 4.72× | 4.80× |
| `tran_rlc` | 0.3879 | 1.8779 | 4.84× | 5.37× |
| `tran_pulse` | 0.1863 | 1.1675 | 6.27× | 6.49× |
| `noise_divider` | 0.0603 | 0.1388 | 2.30× | rejected |
| `sweep_divider` | 0.2536 | 0.9865 | 3.89× | 4.34× |
| `op_ac_ths4131` | 0.5956 | 0.8685 | 1.46× | 1.74× |
| `op_ac_opa1632` | 5.6977 | 7.1806 | 1.26× | rejected |
| `dc_mesh_10` | 0.3138 | 0.5964 | 1.90× | 2.00× |
| `dc_mesh_32` | 4.2298 | 18.6638 | 4.41× | 1.77× |
| `dc_mesh_71` | 26.5280 | 315.0584 | 11.88× | 1.57× |
| `dc_mesh_141` | 163.9446 | 4196.1089 | 25.59× | 1.26× |
| `dc_diode_ladder_100` | 0.4030 | 0.7279 | 1.81× | 1.93× |
| `dc_diode_ladder_1000` | 3.9523 | 6.8951 | 1.74× | 2.01× |
| `dc_diode_ladder_5000` | 20.7085 | 35.4290 | 1.71× | 1.97× |
| `dc_diode_ladder_20000` | 95.3141 | 160.1713 | 1.68× | 1.92× |
| `ac_rc_grid_8` | 0.5539 | 0.8717 | 1.57× | 1.72× |
| `tran_rc_grid_8` | 3.2222 | 6.2672 | 1.94× | 2.01× |
| `ac_rc_grid_24` | 10.2109 | 23.0142 | 2.25× | 1.16× |
| `tran_rc_grid_24` | 35.4275 | 280.2571 | 7.91× | 2.38× |
| `ac_rc_grid_48` | 76.6541 | 300.3661 | 3.92× | 1.01× |
| `tran_rc_grid_48` | 179.8434 | 4127.9519 | 22.95× | 3.26× |
| `noise_rc_grid_24` | 14.7900 | 26.7177 | 1.81× | rejected |
| `ac_diode_rc_grid_8` | 0.8649 | 1.2619 | 1.46× | 1.65× |
| `tran_diode_rc_grid_8` | 12.9956 | 11.8351 | 0.91× | 0.98× |
| `ac_diode_rc_grid_24` | 20.8455 | 33.3381 | 1.60× | 0.81× |
| `tran_diode_rc_grid_24` | 157.8047 | 375.6181 | 2.38× | 0.87× |
| `ac_diode_rc_grid_48` | 212.5069 | 399.0114 | 1.88× | 0.48× |
| `tran_diode_rc_grid_48` | 1005.8860 | 4728.3695 | 4.70× | 0.81× |
| `noise_diode_rc_grid_24` | 29.6907 | 40.5061 | 1.36× | rejected |
| `tran_bsim4_inv_chain_8` | 75.5881 | 78.1398 | 1.03× | 1.06× |
| `tran_bsim4_inv_chain_32` | 305.6855 | 304.8728 | 1.00× | 1.05× |
| `tran_bsim3_inv_chain_8` | 51.7948 | 57.0334 | 1.10× | 1.14× |
| `tran_bsim3_inv_chain_32` | 208.8477 | 216.6172 | 1.04× | 1.05× |
| `op_ac_bsim4_opamp` | 0.1513 | 0.3899 | 2.58× | 2.79× |
| `tran_bsim4_opamp` | 6.5795 | 7.8082 | 1.19× | 1.20× |
| `op_ac_bsim3_opamp` | 0.2231 | 0.8052 | 3.61× | 3.59× |
| `tran_bsim3_opamp` | 4.7589 | 5.8723 | 1.23× | 1.26× |

The headline is the geometric mean of the per-workload ratios, with equal weight
per workload. Each column uses only its accepted workloads. The
[evidence](evidence/ieee-access/2026-11-11-benchmark/README.md) has each phase's
medians and ranges, the manifest and the raw-sample hashes.

## Other recorded runs

These runs are on an Intel Core Ultra 9 285K (Linux) with the first 34 of the 42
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
