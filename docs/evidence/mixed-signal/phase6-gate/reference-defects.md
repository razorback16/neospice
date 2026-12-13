# Phase 6 gate: reference defects

Every case of the phase 6 gate runs whose status is `reference_defect`: neospice
equals the defect-free oracle where the ngspice 47 golden shows a proven defect.
The proofs (source lines, reference output, gdb probes) are in
[phase6-defects/README.md](../phase6-defects/README.md) and in
[source compatibility](../../../source-compatibility.md), "Event-driven `.dc`, AC and noise".

## Reasons

| Reason | Defect |
|---|---|
| `hybrid_truncation` | D3: EVTcall_hybrids stops after the first hybrid outside transient (evtcall_hybrids.c:78-85); the cold golden has truncated `hybrids` records; neospice equals the valid warm golden |
| `res_sweep_label` | D4: 47 labels the event entries of a resistance sweep with the model `tce` (instance pointer cast, dctrcurv.c:321-333); neospice labels them with the resistance |
| `optran_label` | D4: 47 labels an OPtran sweep point with OPtran's final time; neospice with the sweep value |
| `unchecked_ac_op` | U3: 47 discards the failed event OP of AC/noise (acan.c:122-128,145-146; noisean.c:175-181,216) and exits 0; neospice stops with `AC/NOISE operating point failed` |
| `real_to_v_gain` | 47 multiplies only the ramp interpolation term by `gain` (real_to_v/cfunc.mod:47-48); events exact, only the real_to_v output differs, each call replayed bit for bit |

Two further proven 47 defects do not appear as a case status, because the
comparison does not read the affected bytes:

- The imaginary part of the frequency in 47's AC plot is uninitialized memory
  (`cktacdum.c:26,33`, `outitf.c:684-686`); neospice writes 0. The AC comparison
  reads the frequency as the real scale.
- Under `.options interp`, 47's binary transient raw file holds a row of stale
  values for every step it does not save, beyond its `No. Points`; neospice
  writes the saved points only. The `delta-sigma-1_tran` example drops the
  `.options interp` of its original for this reason; no gate deck uses it.

## Analysis sets

`tools/compare_analysis_reference.py`, 132 cases.

| Case | Reason | Evidence |
|---|---|---|
| dc/dc_rsweep | `res_sweep_label` | 4 label(s) differ; first: node `d` point 0, 47 0x0p+0, sweep value 0x1.f4p+8 |
| dc_reference/54ALS03B_be86344e | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 3 event node(s), 1 plot(s) |
| dc_reference/54ALS04B_4760db7f | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/54ALS05A_b44ae4f7 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 3 event node(s), 1 plot(s) |
| dc_reference/54ALS09_ca5027fd | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 3 event node(s), 1 plot(s) |
| dc_reference/54ALS139_bbedf9fe | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/54ALS33A_52d8e5cb | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 1 event node(s), 0 plot(s) |
| dc_reference/54ALS37A_4021ddcc | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 3 event node(s), 1 plot(s) |
| dc_reference/54ALS38A_e1ac7eff | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 4 event node(s), 1 plot(s) |
| dc_reference/54HC139_b7a1e5a7 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/54HCT139_3e62a800 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/54act00_a6bc6d3c | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/54act109_c72a6b74 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/54act139_7fab1a6c | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/54act174_cad0f75f | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/54act74_fc466e38 | `hybrid_truncation` | truncated analyses 0:dc; 7 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/54hc03_a6b69036 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 3 event node(s), 1 plot(s) |
| dc_reference/54hc04_79a671af | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/54hc05_5ba2427f | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 3 event node(s), 1 plot(s) |
| dc_reference/54hc08_24f672b1 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/54hc125_a3cec391 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/54hc126_4e5dac5f | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/54hct00_9b064b7b | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/54hct02_5c333d32 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 1 event node(s), 0 plot(s) |
| dc_reference/54hct04_0b878ff3 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/54hct08_17c6be4c | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/54hct125_dba2c88e | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/54hct32_89e3967c | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 1 event node(s), 0 plot(s) |
| dc_reference/74107_2b0cf29b | `hybrid_truncation` | truncated analyses 0:dc; 7 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74110_b5de3d3a | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74196_96f1c121 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74290_a8328d6b | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74426_37d85a19 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/7473_666aec69 | `hybrid_truncation` | truncated analyses 0:dc; 7 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/7476_6ff14c1e | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/7483A_355e649d | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/7483A_ae06bab9 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/7490A_5b294b74 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/7490A_742704f6 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/7493A_62328079 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 4 event node(s), 0 plot(s) |
| dc_reference/7497_50d69979 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/7497_a6ff3f10 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74AC169_89c30977 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74ACT163_1928e096 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74ALS165_3da66754 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74ALS168B_1c590cc3 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74ALS169B_9e6c759f | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74ALS811_0f27cb9b | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 3 event node(s), 1 plot(s) |
| dc_reference/74AS160_12636f39 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74AS168_bcc7e8c2 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74AS760_48856f13 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74F163A_0ca8e300 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74F169_889095fd | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74F379_30642885 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74F385_cc310722 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74F583_ffb19fe6 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74F670_98799d5e | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74H51_1f6e7eae | `hybrid_truncation` | truncated analyses 0:dc; 7 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74H52_88faf60b | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74H73_27bea8e4 | `hybrid_truncation` | truncated analyses 0:dc; 7 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74HC4510_4a96e2b4 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74HC4516_045d43d0 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74HC4518_2fb31422 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 3 event node(s), 0 plot(s) |
| dc_reference/74HC4543_653716b2 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74HC583_95f78ead | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74HC670_f412ab8c | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74HC7002_077faaa0 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 1 event node(s), 0 plot(s) |
| dc_reference/74HC86_188fa87b | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/74HCT4510_c97750b1 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74HCT4516_b67f1612 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74HCT4518_3c2d56f4 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 3 event node(s), 0 plot(s) |
| dc_reference/74HCT4543_a52629d4 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74HCT583_b47f9f7c | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74HCT670_aac922eb | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74LS160A_06db6205 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74LS164_00a39bc9 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74LS169B_14ed0541 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74LS183_11405de5 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74LS196_b3a3ee7f | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74LS283_23238b5f | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74LS290_4ec0c6b4 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74LS295A_f3359da0 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74LS295B_e78d4542 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74LS382A_8ca1b9fc | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74LS56_86930113 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 4 event node(s), 0 plot(s) |
| dc_reference/74LS57_66edf5a2 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 3 event node(s), 0 plot(s) |
| dc_reference/74LS592_4341f6c4 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74LS670_944132aa | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74LS83A_04f75152 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74LS848_401b16e7 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74LS90_cf18a96e | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74S134_c5716168 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74S135_14892e5a | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74S162_390954bd | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74S163_409fca5c | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/74S168_362b8417 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74S196_8e903934 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74S373_22604585 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/74S381_a6dbb9c5 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/CD4013B_e0d27164 | `hybrid_truncation` | truncated analyses 0:dc; 7 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/CD4017B_a8c239e5 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 3 event node(s), 0 plot(s) |
| dc_reference/CD4024B_4dab0586 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 3 event node(s), 0 plot(s) |
| dc_reference/CD4031B_b2b6e480 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/CD4043B_5899b736 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/CD4044B_e83adc3e | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/CD4076B_071fae86 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 0 plot(s) |
| dc_reference/CD4081B_04c61b48 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/MC54F00_89aff6d0 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/MC54F02_30e13f22 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 1 event node(s), 0 plot(s) |
| dc_reference/MC54F04_ca0b1a69 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/MC54F08_9fe9dedd | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/MC54F109_c89107cd | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/MC54F139_697c449c | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/MC54F32_6b8b8933 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 1 event node(s), 0 plot(s) |
| dc_reference/MC54F86_c8b647f5 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/MC74F00_271db5b2 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/MC74F02_2282b3f3 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 1 event node(s), 0 plot(s) |
| dc_reference/MC74F04_b624b0b0 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/MC74F08_33fa4f5f | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| dc_reference/MC74F109_5d622c2c | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/MC74F139_d5bcc2f9 | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 5 event node(s), 1 plot(s) |
| dc_reference/MC74F32_d657b918 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 1 event node(s), 0 plot(s) |
| dc_reference/MC74F86_412840b2 | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| defects/ac_op_fail | `unchecked_ac_op` | ac: 47 event OP rc 103, exit 0; neospice `AC operating point failed` |
| defects/hybrid_trunc_dc_noise | `hybrid_truncation` | truncated analyses 0:dc,1:noise; 6 truncated `hybrids` records; cold differs from warm on 2 event node(s), 3 plot(s) |
| defects/hybrid_trunc_dc_op | `hybrid_truncation` | truncated analyses 0:dc,1:dcop; 6 truncated `hybrids` records; cold differs from warm on 2 event node(s), 2 plot(s) |
| defects/hybrid_trunc_pos | `hybrid_truncation` | truncated analyses 0:dc; 4 truncated `hybrids` records; cold differs from warm on 1 event node(s), 1 plot(s) |
| defects/noise_op_fail | `unchecked_ac_op` | noise: 47 event OP rc 103, exit 0; neospice `NOISE operating point failed` |
| defects/optran_label | `optran_label` | 2 label(s) differ; first: node `d1` point 0, 47 0x1.4f8b588e368fp-17, sweep value 0x0p+0 |
| defects/rsweep_label_default | `res_sweep_label` | 2 label(s) differ; first: node `d1` point 0, 47 0x0p+0, sweep value 0x1.f4p+8 |
| defects/rsweep_label_tce | `res_sweep_label` | 2 label(s) differ; first: node `d1` point 0, 47 0x1p-3, sweep value 0x1.f4p+8 |
| defects/rtv_gain_const | `real_to_v_gain` | 224 real_to_v analog calls differ, all explained by the ramp |

## Phase 6 model fixtures (.op, .dc, AC, .tran)

`tools/compare_analysis_reference.py`, 4 cases.

| Case | Reason | Evidence |
|---|---|---|
| real/d_to_real_dc | `hybrid_truncation` | truncated analyses 0:dc; 11 truncated `hybrids` records; cold differs from warm on 2 event node(s), 1 plot(s) |
| real/real_delay_dc | `hybrid_truncation` | truncated analyses 0:dc; 3 truncated `hybrids` records; cold differs from warm on 1 event node(s), 0 plot(s) |
| real/real_to_v_gain_tran | `real_to_v_gain` | 836 real_to_v analog calls differ, all explained by the ramp |
| real/real_to_v_ramp_gain_tran | `real_to_v_gain` | 845 real_to_v analog calls differ, all explained by the ramp |

## Phase 6 model fixtures (.op, .tran)

`tools/compare_transient_reference.py`, 2 cases.

| Case | Reason | Evidence |
|---|---|---|
| real/real_to_v_gain_tran | `real_to_v_gain` | 836 real_to_v analog calls differ, all explained by the ramp |
| real/real_to_v_ramp_gain_tran | `real_to_v_gain` | 845 real_to_v analog calls differ, all explained by the ramp |
