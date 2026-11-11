# Paired benchmark report: ngspice 47

Population: 42 declared workloads; 38 qualified.

Reference: default Sparse, one simulator thread. Separate populations and reference versions must not be pooled.

Qualification uses all attempted comparisons, including validation/warmup pairs. Invalid runs are rejected.

Timing table: equal paired samples and warmups, alternating engine order. Load/analysis/cleanup/total boundaries follow docs/benchmark-methods.md. Median and min–max are descriptive statistics, not confidence intervals. Ratios are reference median divided by neospice median; no aggregate speedup is computed.

Only accuracy-qualified cases receive timing rows. Min–max bars describe observed spread; they do not establish absence of contention or general scaling.

| Workload | Qualified | Maximum normalized error | Failure |
|---|---|---|---|
| dc_ths4131 | True | 7.89401e-10 |  |
| dc_divider | True | 0 |  |
| ac_ths4131_10 | True | 9.4918e-08 |  |
| ac_ths4131_1000 | True | 9.76729e-08 |  |
| ac_rc | True | 1.72966e-11 |  |
| tran_rc | True | 2.23909e-13 |  |
| tran_rlc | True | 6.69854e-12 |  |
| tran_pulse | True | 0 |  |
| noise_divider | False |  | ngspice noise v(out) v1 dec 10 1 1e9 failed (status 0): stdout Doing analysis at TEMP = 27.000000 and TNOM = 27.000000 stdout Using KLU as Direct Linear Solver stderr Error: Noise simulation is not (yet) supported with 'option KLU'. stderr Use 'option sparse' instead. stderr doAnalyses: operation not supported stderr noise simulation(s) aborted  |
| sweep_divider | True | 2.22045e-16 |  |
| op_ac_ths4131 | True | 9.4918e-08 |  |
| op_ac_opa1632 | False | 5.67626e+09 | Output validation failed: v(x1.53) |
| dc_mesh_10 | True | 8.48967e-15 |  |
| dc_mesh_32 | True | 2.01551e-13 |  |
| dc_mesh_71 | True | 5.2342e-13 |  |
| dc_mesh_141 | True | 2.55187e-12 |  |
| dc_diode_ladder_100 | True | 3.96985e-14 |  |
| dc_diode_ladder_1000 | True | 5.32024e-13 |  |
| dc_diode_ladder_5000 | True | 1.90202e-13 |  |
| dc_diode_ladder_20000 | True | 1.90202e-13 |  |
| ac_rc_grid_8 | True | 2.97376e-14 |  |
| tran_rc_grid_8 | True | 4.04419e-13 |  |
| ac_rc_grid_24 | True | 6.44738e-13 |  |
| tran_rc_grid_24 | True | 2.08231e-11 |  |
| ac_rc_grid_48 | True | 3.32346e-12 |  |
| tran_rc_grid_48 | True | 2.29014e-10 |  |
| noise_rc_grid_24 | False |  | ngspice noise v(out) v1 dec 10 1 1e6 failed (status 0): stdout Doing analysis at TEMP = 27.000000 and TNOM = 27.000000 stdout Using KLU as Direct Linear Solver stderr Note: v1: dc value used for op instead of transient time=0 value. stderr Error: Noise simulation is not (yet) supported with 'option KLU'. stderr Use 'option sparse' instead. stderr doAnalyses: operation not supported stderr noise simulation(s) aborted  |
| ac_diode_rc_grid_8 | True | 3.85046e-12 |  |
| tran_diode_rc_grid_8 | True | 1.14908e-10 |  |
| ac_diode_rc_grid_24 | True | 5.49671e-11 |  |
| tran_diode_rc_grid_24 | True | 1.73746e-09 |  |
| ac_diode_rc_grid_48 | True | 2.12449e-10 |  |
| tran_diode_rc_grid_48 | True | 4.42509e-08 |  |
| noise_diode_rc_grid_24 | False |  | ngspice noise v(out) v1 dec 10 1 1e6 failed (status 0): stdout Doing analysis at TEMP = 27.000000 and TNOM = 27.000000 stdout Using KLU as Direct Linear Solver stderr Note: v1: dc value used for op instead of transient time=0 value. stderr Error: Noise simulation is not (yet) supported with 'option KLU'. stderr Use 'option sparse' instead. stderr doAnalyses: operation not supported stderr noise simulation(s) aborted  |
| tran_bsim4_inv_chain_8 | True | 5.01222e-12 |  |
| tran_bsim4_inv_chain_32 | True | 5.30705e-12 |  |
| tran_bsim3_inv_chain_8 | True | 1.05349e-12 |  |
| tran_bsim3_inv_chain_32 | True | 1.05991e-12 |  |
| op_ac_bsim4_opamp | True | 1.18912e-12 |  |
| tran_bsim4_opamp | True | 4.02319e-14 |  |
| op_ac_bsim3_opamp | True | 4.69404e-13 |  |
| tran_bsim3_opamp | True | 2.23223e-14 |  |
