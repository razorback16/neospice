# Paired benchmark report: ngspice 47

Population: 42 declared workloads; 42 qualified.

Reference: default Sparse, one simulator thread. Separate populations and reference versions must not be pooled.

Qualification uses all attempted comparisons, including validation/warmup pairs. Invalid runs are rejected.

Timing table: equal paired samples and warmups, alternating engine order. Load/analysis/cleanup/total boundaries follow docs/benchmark-methods.md. Median and min–max are descriptive statistics, not confidence intervals. Ratios are reference median divided by neospice median; no aggregate speedup is computed.

Only accuracy-qualified cases receive timing rows. Min–max bars describe observed spread; they do not establish absence of contention or general scaling.

| Workload | Qualified | Maximum normalized error | Failure |
|---|---|---|---|
| dc_ths4131 | True | 0 |  |
| dc_divider | True | 0 |  |
| ac_ths4131_10 | True | 3.05937e-11 |  |
| ac_ths4131_1000 | True | 6.9913e-11 |  |
| ac_rc | True | 0 |  |
| tran_rc | True | 0 |  |
| tran_rlc | True | 7.47856e-12 |  |
| tran_pulse | True | 0 |  |
| noise_divider | True | 0 |  |
| sweep_divider | True | 0 |  |
| op_ac_ths4131 | True | 3.05937e-11 |  |
| op_ac_opa1632 | True | 7.02138e-05 |  |
| dc_mesh_10 | True | 0 |  |
| dc_mesh_32 | True | 8.66606e-14 |  |
| dc_mesh_71 | True | 8.98826e-13 |  |
| dc_mesh_141 | True | 2.8754e-12 |  |
| dc_diode_ladder_100 | True | 0 |  |
| dc_diode_ladder_1000 | True | 0 |  |
| dc_diode_ladder_5000 | True | 0 |  |
| dc_diode_ladder_20000 | True | 0 |  |
| ac_rc_grid_8 | True | 0 |  |
| tran_rc_grid_8 | True | 0 |  |
| ac_rc_grid_24 | True | 5.83602e-13 |  |
| tran_rc_grid_24 | True | 2.19191e-11 |  |
| ac_rc_grid_48 | True | 1.94029e-12 |  |
| tran_rc_grid_48 | True | 2.89891e-10 |  |
| noise_rc_grid_24 | True | 3.465e-13 |  |
| ac_diode_rc_grid_8 | True | 0 |  |
| tran_diode_rc_grid_8 | True | 0 |  |
| ac_diode_rc_grid_24 | True | 1.20874e-11 |  |
| tran_diode_rc_grid_24 | True | 7.00069e-13 |  |
| ac_diode_rc_grid_48 | True | 2.14155e-11 |  |
| tran_diode_rc_grid_48 | True | 2.65967e-12 |  |
| noise_diode_rc_grid_24 | True | 4.72777e-12 |  |
| tran_bsim4_inv_chain_8 | True | 0 |  |
| tran_bsim4_inv_chain_32 | True | 0 |  |
| tran_bsim3_inv_chain_8 | True | 0 |  |
| tran_bsim3_inv_chain_32 | True | 0 |  |
| op_ac_bsim4_opamp | True | 9.89716e-15 |  |
| tran_bsim4_opamp | True | 3.00485e-14 |  |
| op_ac_bsim3_opamp | True | 2.1519e-13 |  |
| tran_bsim3_opamp | True | 0 |  |
