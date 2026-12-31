# Claims ledger of the IEEE Access paper

Each row maps a statement in `main.tex` to its evidence. Update this file whenever a
number in the paper changes. Ledgers of earlier drafts are in the git history.

All measurements describe neospice 0.3.0 (tag `v0.3.0`) against ngspice 47. The corpus run
used commit `5c166a42`; its engine sources, command-line program, build file and
third-party code are identical to the tag.

- `V03/` = `docs/evidence/joss/2026-12-28-v0.3.0/`
- `DER/` = `docs/evidence/ieee-access/2026-12-31-v0.3.0/`
- `COR/` = `docs/evidence/corpus/2026-12-28-full-run-models/`

Hosts: times, the corpus and the studies on an Apple M3 Ultra (24 performance and 8
efficiency cores), macOS 27.0.1. The mixed-signal comparison, the probes and the second
host of R5 on x86-64 Linux.

## Section V: what a program gains

| Row | Statement | Value | Evidence |
|---|---|---|---|
| R1 | AC gradients of an LC ladder with 201 components, 21 frequencies, median of 31 runs | adjoint 0.690 ms; neospice finite differences 50.1 ms; ngspice finite differences 73.0 ms (106×); `.sens` 289 ms, which computes 3,979 derivatives; largest relative difference from `.sens` 2.3e-10 | `V03/adjoint/results.json` |
| R2 | One value changed and solved again, median of 21 runs, against ngspice `alter` with the default solver and with KLU | mesh 1,024 nodes 20× and 3.2×; mesh 5,041 nodes 67× and 3.3×; RC grid AC 2.5× and 0.96×; amplifier DC 1.9× and 2.4×; amplifier AC 1.3× and 1.9×; 1,000 diodes 0.90× and 1.7×. Largest mesh: fresh solve 13.4 ms, repeated 4.30 ms (3.1×). Linear circuits: repeated and fresh solves bit-identical | `DER/incremental-klu/sparse.json`, `klu.json`; same result in `V03/incremental/results.json` |
| R3 | 42 circuits against the default solver of ngspice, 30 pairs | geometric mean 2.40×; faster on 42 of 42; 1.05× to 27.25×; BSIM transient 1.05× to 1.30× | `V03/benchmark-sparse/summary.json` |
| R4 | The same circuits against ngspice with KLU | 38 accepted; geometric mean 1.76× (2.50× over the same circuits with the default solver); 34 faster; slower: `ac_diode_rc_grid_48` 0.48×, `ac_diode_rc_grid_24` 0.81×, `tran_diode_rc_grid_48` 0.86×, `tran_diode_rc_grid_24` 0.96×; `dc_mesh_141` 1.32× | `V03/benchmark-klu/summary.json` |
| R5 | `op_ac_opa1632` has two operating points, and ngspice with KLU finds the other one on the timing host | output 2.716 V with KLU, 0.050 V with the default solver; the default solver started from the KLU result stays at 2.716 V; KLU on x86-64 Linux gives 0.050 V. The circuit has 257 unknowns. Five other nonlinear circuits use the ordered solver: the AC, transient and noise runs of `diode_rc_grid_24` and the AC and transient runs of `diode_rc_grid_48` | `DER/operating-point/values.csv`; `docs/sparse-lu/implementation-details.md` |
| R6 | Parallel studies: throughput and reproducibility | 10,000 samples, median of 5 runs, neospice and ngspice `alter` sessions. One worker: transient 9.75 s and 52.3 s; AC 4.18 s and 3.68 s; DC with the 500 kB library 11.6 s and 0.487 s. Eight workers: 1.74 s and 8.31 s (4.8×); 0.677 s and 0.547 s (0.81×); 1.67 s and 0.128 s (0.077×). No failed samples; largest relative difference 1.0e-14. Reproducibility: 4 studies of 1,000 samples, 12 runs each at 1 to 24 workers, bit-identical | `DER/study/study-24.json` (one worker), `DER/study/study-8.json`, `DER/study/profile-lt1001.txt`; `V03/reproducibility/` |
| R7 | Parts that only neospice runs from the published file and whose driven circuit agrees with ngspice | 1,795 parts in 14 files; the five largest files hold 1,433 (80%); ngspice timeouts are not counted | `DER/parse-robustness/summary.json` |
| R8 | Proven defects of ngspice 47 | switch halfway between its states: −4.6e15 instead of 0.5; BSIM1/BSIM2 noise reads state-array offsets; hybrid code models are skipped in DC sweeps | `docs/source-compatibility.md`; `docs/evidence/mixed-signal/phase6-defects/`; `DER/known-differences/results.json` (`vswitch-ac`) |

## Section VI: how far the engine is verified

| Row | Statement | Value | Evidence |
|---|---|---|---|
| V1 | Device models and analyses with a reference test | 40 models; 177 of 200 combinations over operating point, DC sweep, transient, AC and noise | `docs/support-matrix.md` at `v0.3.0` |
| V2 | Lines that are unchanged output of the translation tool | 32 models; 271,309 of 299,200 lines (90.7%); 49.3% (HICUM) to 96.8% (BSIMSOI) | `V03/translator/results.json` |
| V3 | Circuits with digital parts | operating point 2,295 cases per variant: 2,215 same, 80 fail in both; transient 214: 211 same, 3 fail in both; DC, AC and noise 241: 105 same, 132 with a defect of ngspice, 3 fail in both, 1 refused | `DER/mixed-signal/` |
| V4 | Corpus composition | 34,907 declarations (32,456 subcircuits, 2,451 model cards) from 781 files; 32,450 driven circuits; 89 cases set aside in each variant | `DER/corpus-composition/summary.json`; `COR/summary.json` |
| V5 | Corpus results, primary and driven | both run 22,834 and 25,784; same 22,831 and 25,776; `pwrs` defect 3 and 3; unstable reference 0 and 5; only neospice 4,089 (1,143 of them with every node near 0 V) and 1,987; only ngspice 0 and 0; neither 7,895 and 4,590. Stable reference without `pwrs`: 22,729 of 22,729 and 25,635 of 25,635 | `COR/summary.json`, `COR/parity.json`, `COR/known-differences.tsv` |
| V6 | Causes where neither runs | structure 1,658 and 202; operating point fails 139 of 7,895 (1.8%) and 134 of 4,590 (2.9%) | `DER/both-fail/summary.json` |
| V7 | Probes | 104: 59 agree, 15 rejected by both, 20 rejected only by ngspice, 7 refused only by neospice, 3 proven ngspice defects, 0 unexplained | `DER/known-differences/results.json` |

## Statements without a measurement

| Row | Statement | Evidence |
|---|---|---|
| Y1 | One current circuit in ngspice; parallel runs use several library instances | ngspice 47 `src/frontend/circuits.c`; the ngspice pages for the shared library and for parallel simulation |
| Y2 | Table I, ngspice, Gnucap, VACASK, SpiceSharp, Qucs-S, PySpice, circulax, commercial tools | the cited project documentation and Bűrmen et al. 2024 |
| Y3 | Table I, Xyce: adjoint sensitivities for DC, AC and transient analysis | Xyce Users' Guide 7.10, section 7.10 |
| Y4 | Solver selection from 256 unknowns, fallback, pivot reuse | `docs/sparse-lu/implementation-details.md`; `include/core/` and `src/core/` |
| Y5 | Event kernel, bridges, `U` devices, external code only with permission | `docs/mixed-signal-architecture.md`; `docs/capabilities.md` |
| Y6 | Refused and ignored input | `docs/source-compatibility.md`; `docs/capabilities.md` |
| Y7 | The Python example of Fig. 2 | run with the published 0.3.0 wheel on 2026-12-31 |
