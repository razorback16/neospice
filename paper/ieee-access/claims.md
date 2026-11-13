# IEEE Access paper: claims ledger

This ledger lists every quantitative or novelty claim the paper makes or is
expected to make. Each claim maps to an evidence file in this repository.
Maintainer: agent I3 (2026-11-03); section 0 added 2026-11-11. Update this ledger whenever `main.tex` adds
or changes a number.

## Status definitions

- **citable**: archived in the repository, with the revision, the conditions
  and a reproduction recipe. The measurement also follows the project's rules:
  - a release-protocol benchmark; or
  - a correctness or count result, which does not depend on machine load; or
  - a large-effect ratio (≥ about 10×) from paired, interleaved, same-core runs,
    stated with the contended-machine caveat.
- **development-only**: archived in the repository with its provenance, but
  measured on a contended machine with few samples, from a working tree rather
  than an exact commit, or after the release benchmark without certification.
  The paper may mention it only as labelled development data, or should not
  use it at all.
- **missing**: no archived evidence in the repository. Do not use it in the
  paper until someone archives or reproduces it.

Revision terms used below:

- **R2**: the cited release benchmark revision, `368e4eb`.
- **HEAD**: local `main` at `3fd9ca3` (post-benchmark AMD-LU work; not pushed).

Evidence abbreviations:

- `E/` = `docs/evidence/`
- `IA/` = `docs/evidence/ieee-access/`
- `CO/` = `docs/evidence/corpus/`

## Summary

| Status | Count |
|---|---:|
| citable | 52 |
| citable after an author decision (C8, D1) | 2 |
| development-only | 13 |
| missing | 2 |
| superseded (do not cite) | 4 |

Section 0 holds the final evidence at the tag. Where a section 0 row
supersedes an older row (K1, K2, G1–G3, I1–I3, R1, N1), cite the section 0
row; the older row keeps its status for the record.

Several citable rows have a partial status: some of their sub-claims are not
citable. Those rows are G5 (times), I1 and I2 (ratios < 1.5× or < about 10×),
and N3 (unvalidated). The Status column gives the exact scope of each row.

## 0. Final evidence at the tag `ieee-access-evidence-2026-11-11` (`cf883ba`)

All rows in this section were measured on 2026-11-11 from the clean tree at
the tag, on an Apple M3 Ultra (32 cores, macOS). They supersede the rows they
name. The tag is local and not pushed. **The IEEE Access paper takes every
measurement from this section**: all its measured evidence comes from one tag.
It also cites static rows that do not depend on a revision of the engine: the
corpus size and scope (C1, C1s) and the feature and documentation rows (Y1–Y3,
W1, W2). Rows in sections 1–5 (for
example P1 and C2) stay in the ledger for the record and for the JOSS paper.

| ID | Claim | Value | Evidence | Conditions | Status |
|---|---|---|---|---|---|
| B1 | Paired benchmark, ngspice 47 default Sparse | **2.36×** (2.360008342609204) equal-weight geomean of `total_us` medians, 42 of 42 workloads accepted; neospice lower median on 40 of 42 (losses `tran_diode_rc_grid_8` 0.911, `tran_bsim4_inv_chain_32` 0.997) | `IA/2026-11-11-benchmark/sparse/` | 30 pairs + 3 warmups per workload; the step began at a 1-min load of 3.22 (5-min 8.93) | **citable**. Different host and workload set from P1 (2.03×); do not compare the two directly. The previous tag measured 2.45×; the drop is a neospice slowdown (its medians rose 4.4 % geomean, 47's 0.4 %): load time from `6705330` (fixed after the tag in `3783d5b`) and noise analysis from `316eb90`, which now integrates noise per generator as 47 does. See `IA/2026-11-11-benchmark/slowdown-diagnosis/`. The citable figure stays the measurement at the tag. |
| B2 | Paired benchmark, ngspice 47 with `option klu` | **1.71×** (1.709640751526149) over the 38 accepted workloads; 33 of 38 wins. Losses are the diode RC grids: 0.48–0.98 | `IA/2026-11-11-benchmark/klu/` | same | **citable**. State that the population is 38, not 42. Supersedes K1. |
| B3 | KLU refusals | ngspice 47 with KLU refuses the 3 noise workloads; `op_ac_opa1632` fails output validation under KLU (normalized error 5.68e9) and qualifies under Sparse | same | deterministic | **citable**. Supersedes K2. |
| C5 | Corpus run at the tag | primary MATCH 20,938 / MISMATCH 3 / NEO_ONLY 3,542 / NEO_TRIVIAL 1,147 / NG_ONLY 60 / BOTH_FAIL 6,987; driven MATCH 23,541 / MISMATCH 17 / NEO_ONLY 1,993 / NG_ONLY 61 / BOTH_FAIL 4,608; 62,897 fixtures in scope, complete | `IA/2026-11-11-corpus/` | ngspice 47 CLI, `ngbehavior=psa`, 120 s timeout, 12 jobs; `.op` only | **citable**. Disclose the C1s scope exclusion. |
| C6 | Parity, unexcluded | MATCH / compared: primary **20,938 / 20,941** (99.986 %), driven **23,541 / 23,558** (99.928 %). Compared = MATCH + MISMATCH + any NG_ONLY no rejection criterion explains (none here) | `IA/2026-11-11-reference-stability/` (`parity-no-defects.json`) | corpus tolerance (reltol 1e-3, vntol 1e-6, abstol 1e-9) | **citable** |
| C7 | Reference stability | 236 compared fixtures (96 primary, 140 driven) have an UNSTABLE 47 reference: a 1e-6 scaling of the deck's resistors or sources moves 47's own result past the corpus tolerance. Parity there: primary 96 / 96, driven 126 / 140 | same (`refstab-*`) | 47 only; no option changed | **citable** |
| C8 | Parity on stable references, outside the proven 47 defect | primary **20,836 / 20,836**, driven **23,409 / 23,409**. The excluded defect is 47's PSpice-mode `pwrs` with a negative base (9 fixtures per variant, 6 match; the 3 that do not are the `tube.lib` 6l6, 6146, 6kg6) | same (`parity-with-defects.json`, `defects.json`) | as C6 | **citable only after the author confirms the `pwrs` exclusion**. Always report it with C6 and C7, never alone. Scope: this corpus, `.op`, the corpus tolerance. |
| C9 | The 14 unstable driven mismatches | 10 Fairchild thermal models (loop gain about 1e13): in 8 the values do not move with reltol 1e-6 or 1e-9 in either simulator; in 2 both reach the same value at tightened reltol. `bfp740`: near-zero node voltages; bit-identical in both at reltol 1e-9. 3 `irf.lib` IGBTs: each simulator lands on the other's point when seeded with it | `IA/2026-11-11-reference-stability/README.md` | tolerance runs at `83c3266`, cross-seed at `638a336`; corpus results identical at the tag | **citable** as an explanation, not as a parity figure (data in the directory) |
| C10 | NG_ONLY is fully explained | 121 fixtures: 120 XSPICE `A` devices (rejected explicitly), 1 BSIM4 `VERSION=4.5.0` (`mch3383`, rejected explicitly; it matched before the rejection on BSIM4 4.8.3) | `IA/2026-11-11-corpus/`, `IA/2026-11-11-reference-stability/` | static criteria | **citable**. Say that `mch3383` left MATCH through the new rejection. |
| D1 | Known-difference probes | 104 decks: 56 agree, 14 both reject, 21 only 47 rejects, 10 neospice refuses with a named error, 3 differ through a proven 47 defect, **0 differ silently** | `IA/2026-11-11-known-differences/`, `docs/source-compatibility.md` | deterministic | **citable only after the author confirms the three defect classifications** (`vswitch-ac`, `two-tran-breakpoints`, `cap-m-lowered`); until then say 3 differ and name them. |
| N1t | Parse robustness at the tag | **2,362** cases from **16** libraries; **2,343** clean in the isolated deck | `IA/2026-11-11-parse-robustness/` | as C5; trivial, timeout and disagreeing cases excluded | **citable**. Supersedes the N1 count; the N1 spot checks were made on the checkpoint 36 classification. The same README gives 1,526 of the 2,362 with a warning in the primary deck and 1,984 cases in the six largest libraries. The check validates the device through the driven fixture, not the undriven primary values. |
| G1t | Adjoint vs ngspice `.sens` at 201 parameters | `.sens`/adjoint **413×**; including the neospice parse **275×**; ng in-session FD/adjoint **105×**; agreement with `.sens` ≤ 2.3e-10 (per parameter column, relative to its largest magnitude over frequency). Medians at 1 and 201 parameters: adjoint 0.015 and 0.701 ms, `.sens` 1.303 and 289 ms; the circuit grows with the parameter count | `IA/2026-11-11-adjoint-scaling/` | paired, interleaved, 31 reps, 1-min load 1.1–1.3, not core-pinned | **citable**. Supersedes G1–G3. |
| I2t | Incremental re-solve vs ngspice `alter` + rerun | meshes **21×** (`dc_mesh_32`) and **70×** (`dc_mesh_71`); against a fresh neospice solve 2.6× / 3.3×. Diode ladder 0.79× (a loss) | `IA/2026-11-11-incremental-resolve/` | paired, interleaved, 21 reps | **citable** for the ≥ 10× ratios; the loss must be reported. Supersedes I1/I2. |
| I3t | Incremental results are exact | linear cases bit-identical to a fresh solve, within 7.7e-13 of ngspice; the op-amp DC and AC cases are within Newton tolerance of the fresh solve (not bit-identical) | same | load-independent | **citable**. Supersedes I3. |
| R1t | Study reproducibility | 12/12 batches bit-identical at 1–24 workers for 4 netlists; 0/1,000 standalone mismatches (3 netlists) | `IA/2026-11-11-study-reproducibility/` | correctness check | **citable**. Supersedes R1. |
| T1t | Test suite at the tag source | 1,932 of 1,932 tests pass against ngspice 47 (run on `a0767ba`; the two later commits change only docs and probe decks) | session log only | studio, macOS | development-only (no junit archived) |
| C11 | Fixtures that neither engine runs, by cause | primary 6,987: other-dialect syntax 3,126, library structure 1,705, missing definitions 1,483, binary bytes in `transil_ST.lib` 493, operating point fails 98, timeout 31, XSPICE refused 18, other 33. Driven 4,608: 3,094 / 258 / 1,082 / 0 / 104 / 21 / 18 / 31 | `IA/2026-11-11-both-fail/` (`summary.json`, scripts, `bothfail-families.jsonl.gz`) | derived 2026-11-12 from the tag run's per-fixture directories; family = first neospice error line | **citable** as a coarse grouping, not as per-fixture root causes |
| X1 | Reference defects recorded as proven | Five defects of ngspice 47 that neospice does not copy: diode sidewall charge, diode sidewall forward charge, diode level-3 double multiplier; VBIC RBP noise placement, VBIC density omits RS and ICCP. Each has the 47 source lines and a test on an equivalent input | `docs/source-compatibility.md` (Known differences from ngspice 47), `docs/vbic-compatibility.md`, `docs/device-migration-status.md` | static; tests at the tag | **citable** as recorded in the project documents. The five further differences (`pwrs`, switch `.ac` sign, second `.tran`, capacitor `m=`, BSIM4 check) are reported as differences until the author confirms them. |
| CC1 | Corpus composition | 34,908 cases in 782 of the 2,073 source files: 32,457 `.subckt` (2 to 25 ports) and 2,451 `.model` (1,157 D, 1,034 NPN/PNP, 140 NJF/PJF, 120 NMOS/PMOS); 21,017 cases in the 50 largest files | `IA/2026-11-11-corpus-composition/` (`summary.json`, script) | derived 2026-11-13 from the freeze manifest of the tag run (sha256 `19c52c74…`); static; covers all cases, including the 2,231 the digital scope excludes | **citable**. Cases are declarations, not distinct parts; do not infer device classes from port counts. |
| M1t | Support matrix at the tag | 23 device rows × 9 analyses = 207 cells: 94 `V`, 1 `X` (VDMOS noise), 112 `-`, no `V*` or `~`. All 94 `V` are in `dc_op`/`dc_sweep`/`transient`/`ac`/`noise` (115 cells); `tf`/`sens`/`pz`/`four` have none | `docs/support-matrix.md` at `cf883ba`; counted in `IA/2026-11-11-provenance/README.md` | static | **citable**. Supersedes the 80/198 design figure and the 3fd9ca3 count in the old draft. |
| P1t | Translator share at the tag | on the 19 devices `ngspice_migrate` migrates, **157,071 of 172,012** committed lines (**91.3 %**) are unchanged tool output from the 47 source; per device 79.5 % (`mos1`) to 96.9 % (`bsimsoi`); `asrc` and `ltra` hand-migrated | `IA/2026-11-11-provenance/` (`migrator-vs-committed.json`; script `IA/2026-11-09-47-provenance-audit/scripts/migrator_diff.py`) | static, run on the `cf883ba` tree on 2026-11-12; whitespace-collapsed, non-blank lines | **citable**. Supersedes the 11-09 figure (90.0 % of 145,216 on 18 devices). Do not cite the v42 column. |
| L1t | Source size at the tag | non-blank lines of `*.cpp *.hpp *.h *.c`: 223,020 in `src/` + `include/`; 194,892 in `src/devices/`; 28,128 elsewhere. P1t's unchanged output is about 70 % of the 223,020 | `IA/2026-11-11-provenance/line-counts.json` | static, same basis as P1t | **citable** |

## 1. Performance: release benchmark

| ID | Claim | Value | Evidence | Revision | Conditions | Status |
|---|---|---|---|---|---|---|
| P1 | Geometric-mean speedup over ngspice 47 (default Sparse) | **2.03×** (2.02990878), 34 workloads, equal weight | `E/performance/2026-10-15-release-2/` (`timings.csv`, `summary.json`, `manifest.json`) | R2, clean tree | 30 pairs + 3 warmups per workload, alternating order; 1-min load 2.7 → 2.1; resident inference server using under 1 core | **citable** |
| P2 | neospice has the lower median on every workload | 34/34. Range 1.01× (`ac_rc_grid_24`) to 13.9× (`dc_mesh_141`). Four workloads are under 1.05× | same | R2 | same; ngspice medians moved −8% to +5% between runs | **citable**. Say "in this run", not "always". |
| P3 | Phase split (load / analysis / cleanup) | Geomean ngspice/neo: load **1.80×** (0.99–2.72), analysis **1.98×** (0.92–14.96), cleanup 6.48×. The analysis phase is *slower* than ngspice on `ac_rc_grid_24` 0.92×, `ac_diode_rc_grid_24` 0.93× and `dc_diode_ladder_1000` 0.99×. Load is at parity (0.99–1.00) on the THS4131 AC workloads | `E/performance/2026-10-15-release-2/timings.csv` (computed in `IA/2026-11-03-speedup-attribution/README.md`) | R2 | same | **citable**. The earlier note "load uniformly 1.8–2× faster" is wrong; use the range. |
| P4 | Earlier release-protocol runs | 1.95× (`b540d30`), 1.93× (`906930c`), 30 wins each | `E/performance/2026-10-15-release/`, `E/performance/2026-10-14-release/` | as stated | same protocol | **citable** (history only) |
| P5 | Same-binary rerun on a loaded machine reproduces the ratio | Sparse control 2.024× against 2.030× | `IA/2026-11-03-klu-comparison/summary.json` (`sparse` run) | `b394d70` (src identical to R2) | 10 samples, load 5.5–8.2, core 3 | development-only |

## 2. Performance: attribution and the KLU comparison

| ID | Claim | Value | Evidence | Revision | Conditions | Status |
|---|---|---|---|---|---|---|
| A1 | The large DC mesh speedup comes from AMD ordering | Forced Markowitz: meshes 32/71/141 drop to 1.15/1.02/1.02× (from 2.33/5.69/18.6×) | `IA/2026-11-03-speedup-attribution/forced-solver-table.csv` | about R2 (working tree 2026-10-15 12:50; exact tree not recorded) | 10 samples (5 for mesh_141), 1 warmup, core 3, load 6.7 → 4.8 | development-only. The effect is large, but the revision is inexact. |
| A2 | Large linear transient: the two engines do the same number of factorizations, and each AMD-LU refactor is cheaper | 1,127 factorizations each. `spFactor` is 79.8% of ngspice cycles; `refactor_replay_` is 74.4% of neospice cycles | `IA/2026-11-03-speedup-attribution/gdb-factorization-counts-transcribed.txt`, `perf-profiles-transcribed.txt` | `b394d70` | perf on core 6; transcribed from the session log | development-only |
| A3 | Each AMD-LU refactor is about 5.7× cheaper than `spFactor` | 5.7× | none (author's notes) | – | – | **missing** |
| A4 | ngspice Sparse spends 92% of `dc_mesh_141` in reordering | 92% | none (the archived profile does not contain it) | – | – | **missing** |
| A5 | Small circuits win through ngspice frontend and per-step overhead | `tran_rc`: CKTload, CKTconvTest, CKTtrunc and CKTaccept dominate ngspice; `dc_divider`: ciprefix, tmalloc, cp_getvar | `IA/2026-11-03-speedup-attribution/perf-profiles-transcribed.txt` | `b394d70` | perf, contended machine | development-only (qualitative) |
| A6 | Nonlinear grids are factor-bound in both engines | `tran_diode_rc_grid_24`: `spFactor` 63%, `SparseMatrix::factor` 65% | same | `b394d70` | same | development-only |
| K1 | Against ngspice 47 with `option klu` | **1.38×** geomean (1.3815), 20 of 30 qualified wins. Losses are all large-matrix workloads: meshes 0.45–0.97, AC grids 0.33–0.64, `tran_diode_rc_grid_24/48` 0.45/0.26, `tran_diode_rc_grid_8` 0.98 | `IA/2026-11-03-klu-comparison/` | `b394d70` (= R2 source) + 1-line harness patch (`option klu`) | 10 samples, 2 warmups, core 3, load 5.5–6.0 | development-only. The user decided against a rerun. If cited, label it a 10-sample development run. Do not cite per-workload ratios near 1. |
| K2 | KLU refuses noise. Under KLU, `op_ac_opa1632` converges to a different operating point | 3 noise workloads rejected ("not (yet) supported with 'option KLU'"); `v(x1.127)` normalized error 2.86 | `IA/2026-11-03-klu-comparison/klu.log` and the README | same | same | **citable**. This is a deterministic behaviour, not a timing. |
| K3 | Post-benchmark AMD-LU closes most of the KLU gap | Analysis-phase ms: `tran_diode_rc_grid_48` 836 vs KLU 881; `ac_rc_grid_48` 55 vs 60; `ac_diode_rc_grid_48` 165 vs **82** (KLU still 2× faster); `noise_rc_grid_24` 7.5 (KLU refuses); `op_ac_opa1632` 3.2 → 3.6 (Sparse 5.8). Meshes 32/71/141: 3.9/42/363 → 1.6/12/94 ms; `tran_rc_grid_24/48` 68/614 → 28/161 ms | `IA/2026-11-03-amdlu-postbenchmark/` (`table.txt`) | working trees within minutes of `8914cf7` and `3fd9ca3` | 5–10 samples, load 2–11, core 3 | development-only. These are **analysis-phase** medians; `main.tex` must say so. |
| K4 | SuiteSparse AMD port gives the same permutation as libamd | 3,530 matrices | commit message of `8914cf7`; `docs/joss-attribution-audit.md` | `8914cf7` | no archived test log | development-only |

## 3. Adjoint sensitivities and the filter case study

| ID | Claim | Value | Evidence | Revision | Conditions | Status |
|---|---|---|---|---|---|---|
| G1 | Adjoint AC gradient cost against ngspice `.sens` as the parameter count grows | Analysis-only `.sens`/adjoint: 72× (1 param), 102× (5), 149× (20), 209× (50), 277× (100), **432× (201)**. Including the neospice parse: 22× to **288×** | `IA/2026-11-03-adjoint-scaling/results-pcore3.json`, README | HEAD (`3fd9ca3`). A NeoSolver-forced run gives the same result, so it does not depend on the AMD-LU commits | Paired, interleaved, one process, P-core 3, 31 reps, load about 21. E-core repeat within 25% | **citable** with the contended-machine caveat. Note that ngspice `.sens` computes about 20 sensitivities per element (3,979 vectors at 201). |
| G2 | Adjoint against same-work finite differences | ngspice in-session FD/adjoint: 7× (1) to **218× (201)**. neospice's own FD/adjoint: 1.5× to 74×. ngspice FD/neospice FD: 2.6–5.3× | same | HEAD | same | **citable** with caveat (≥ 7× ratios only) |
| G3 | Gradient agreement | adjoint vs ngspice `.sens` ≤ **2.3e-10** for every element; vs FD ≤ 1.2e-5 (forward-difference truncation); v(out) vs ngspice ≤ 3.6e-13 | same | HEAD | load-independent | **citable** |
| G4 | Earlier figure: 161× `.sens`/adjoint and 60× FD/adjoint at 201 params | 1.45 ms vs 234.1 ms | `examples/filter_design/results.json`, `README.md` | `906930c` | CLI wall time minus a start/parse baseline, load about 6, 5 reps | superseded by G1/G2 (different method). Do not put both in one table. If the paper keeps 161× as the conservative figure, say so and cite this file. `main.tex` currently quotes both. |
| G5 | Gauss–Newton tuning after rounding to E12 | RMS error 0.363 → 0.0773 dB; tuned values agree to 1.4e-8. Loop time neospice 1.9 ms vs ngspice 34 ms | `examples/filter_design/results.json` | `906930c` | load about 6 | Values: **citable**. Times: development-only (most of ngspice's time is 9 process starts). |
| G6 | Monte Carlo yield on identical draws | 70.56% in both engines; pass/fail agrees on 10,000/10,000; serial and 24-worker runs identical | same | `906930c` | load-independent | **citable** |
| G7 | Monte Carlo wall times | neo 0.32 / 0.051 s against ngspice 0.97 / 0.100 s (1 and 24 workers) | same | `906930c` | load about 6, 5 reps; 24-way ratio about 2× | development-only. The 24-way ratio is small and the machine was loaded. |

## 4. Parallel studies, reproducibility and incremental re-solve

| ID | Claim | Value | Evidence | Revision | Conditions | Status |
|---|---|---|---|---|---|---|
| S1 | Study throughput against ngspice's in-session `alter` loop at N = 10,000 | 24 workers vs 24 sessions: OP LT1001 **1.6×**, tran RC **5.3×**, AC THS4131 **0.63× (a loss)**. Serial: OP 0.68×, AC 0.83× | `E/performance/2026-10-14-study/study-10000.json`, `docs/parallel-studies.md` | `906930c` | 5 reps, load 1.1 → 3.4–4.8 | **citable** as archived. 1.6× is near the small-ratio limit, and the run is not at R2. The loss must be reported. |
| S2 | Against one ngspice process per sample | 245× (OP) | same | `906930c` | same | **citable**, but only against the process-per-sample baseline. Do not compare it with S1. |
| S3 | Study accuracy | Every sample within 4e-13 of the serial ngspice session; no failed samples | same | `906930c` | load-independent | **citable** |
| R1 | Bit-identical reproducibility across worker counts, and against standalone re-simulation | 12/12 batches bit-identical at 1–24 workers for 4 netlists (OP, AC, tran, `agauss`); 0/1,000 standalone mismatches (3 netlists) | `IA/2026-11-03-study-reproducibility/` | **HEAD**, reproduced 2026-11-03 | correctness check; one build, platform and standard library | **citable** (the 2026-10-14 run had no archived log; this run supplies one) |
| I1 | Incremental re-solve vs ordinary re-solve of the same circuit | Linear DC meshes 2.4× / 2.7×, op-amp OP 2.5×. Diode ladder 1.13× and AC 1.15–1.36× (do not cite) | `IA/2026-11-03-incremental-resolve/results-pcore3.json`, README | HEAD | paired, interleaved, core 3, 21 reps, load about 20 | **citable** for ≥ 2.4× ratios with caveat. Ratios < 1.5× are not citable. |
| I2 | Incremental re-solve vs ngspice `alter` + rerun in one session | meshes **14×** (1,024 nodes) and **101×** (5,041 nodes); op-amp DC 3.6×; AC RC grid 2.9×; op-amp AC 1.6×, diode ladder 1.6× | same | HEAD | same | **citable** for 14× / 101× with caveat. The mesh ratio mostly reflects AMD ordering: ngspice's own alter/reload ratio is only 1.03–1.3. 2.9× and 3.6×: development-only. 1.6×: not citable. |
| I3 | Incremental results are exact | Linear cases bit-identical to a fresh solve, and within 8.7e-14 / 7.7e-13 of ngspice. The op-amp is within 5.4e-11 (Newton tolerance; not always bit-identical to fresh) | same | HEAD | load-independent | **citable** |

## 5. Verification: corpus, parse robustness, fuzzing, tests

| ID | Claim | Value | Evidence | Revision | Conditions | Status |
|---|---|---|---|---|---|---|
| C1 | Frozen corpus size | 34,908 declaration cases, 67,359 fixtures (34,908 primary + 32,451 isolated/driven), 2,073 source files | `docs/kicad-experiment.md`; `E/joss/2026-09-11-checkpoint36-*` | checkpoint 36 | KiCad Spice Library `a8688952…` | **citable** |
| C1s | Declared scope: PSpice digital primitives out of scope | 2,231 cases excluded (2,231 primary + 2,231 driven fixtures); in scope 32,677 cases, 62,897 fixtures (32,677 primary + 30,220 driven). Criterion `pspice-digital-primitives-v1`, static, implementation `tools/digital_scope.py` sha256 `b609be27…` | `CO/2026-11-04-digital-scope/` (`scope-digital-v1.json`, `data/scoped-summary.json`) | manifest `c2c94732…` (case and fixture IDs identical to checkpoint 36's `b888f92e…`) | no simulator run; the scan flags every fixture neospice b394d70 rejected as digital | **citable**. Every corpus count below is in scope and must disclose the exclusion. |
| C2 | Corpus agreement (in scope) | Primary: MATCH 19,923 (61.0% of 32,677), conditional on both engines succeeding **95.8%** of 20,789. Driven: **96.6%** of 23,121 (MATCH 22,340 of 30,220). 10,018 primary matches are both-trivial. Unscoped values were 20,027 / 94.0% of 21,300 / 94.6% of 23,719 / 10,121 | `CO/2026-11-04-digital-scope/data/scoped-summary.json` (`checkpoint36`), from `E/joss/2026-09-11-checkpoint36-corpus-run47-records.json.gz` | checkpoint 36 working tree (2026-09-11; predates R2 by about 5 weeks) | ngspice 47 CLI, `ngbehavior=psa`, 10 s timeout, 8 jobs | **citable**, at checkpoint 36 and not at R2. Do not pool primary and driven fixtures. |
| C2s | Excluded fixtures' former classes (disclosure) | ck36 primary MATCH 104 (103 both-trivial), MISMATCH 407, NEO_ONLY 327, NEO_TRIVIAL 1,292, BOTH_FAIL 101; driven MATCH 107, MISMATCH 491, NEO_ONLY 1,578, BOTH_FAIL 55 | same | checkpoint 36 | – | **citable** as disclosure, never as outcomes |
| C3 | Corpus at the benchmark revision (in scope) | primary MATCH 20,117 / MISMATCH 864 / NEO_ONLY 3,856 / NEO_TRIVIAL 4,052 / NG_ONLY 30 / BOTH_FAIL 3,758; driven MATCH 22,773 / MISMATCH 779 / NEO_ONLY 5,339 / NG_ONLY 59 / BOTH_FAIL 1,270 | `IA/2026-11-03-corpus-amdlu-regression/summary.json`; `CO/2026-11-04-digital-scope/data/scoped-summary.json` (`run_2026_10_28`) | `b394d70` (scratch run) | loaded machine, 10 s timeout | development-only. The unscoped NG_ONLY rise from 224 to 541 is the digital rejection (triaged in `CO/2026-11-04-ngonly-investigation/`). In scope, NG_ONLY 30/59 equals the set that was already NG_ONLY at ck36. |
| C4 | AMD-LU changes no corpus result | 58,821 bit-identical; 3 fixtures differ by ≤ 8.2e-16; the 4 status changes are all 10 s ngspice timeouts | `IA/2026-11-03-corpus-amdlu-regression/` | `b394d70` vs about `3fd9ca3` (working tree 21:08, after the commit) | `.op` only, so it cannot gate the tran/AC changes | development-only |
| C5old | A release-quality corpus run at R2 or HEAD | – | none | – | – | superseded by C5 in section 0 |
| N1 | Parse robustness: ngspice 47 aborts on the shipped library, neospice simulates, and the isolated device matches ngspice | **1,854** cases from **17** libraries; **1,825** with no neospice skip/default warning in the isolated deck. About 17 distinct root defects, all outside the target declaration. 6 libraries hold 1,617 of the cases | `IA/2026-11-03-parse-robustness/` (`checkpoint36-summary.json`, classification `.json.gz`, script `IA/scripts/classify_parse_robustness.py`) | checkpoint 36 (identical counts in the `b394d70` dev run) | trivial undriven fixtures and reference timeouts excluded; seeded 20-case hand spot check, 20/20 valid | **citable** |
| N2 | Share of trivial fixtures, and agreement rate where validatable (in scope) | 7,661 in-scope primary neo-ok/ng-fail; 3,809 (50%) trivial; where validatable, 1,854/1,937 (**95.7%**) agree. Unscoped: 9,280; 5,101 (55%); 1,854/1,957 (94.7%) | same; `CO/2026-11-04-digital-scope/data/robustness-scoped.json` | checkpoint 36 | same | **citable** |
| N3 | Cases ngspice cannot simulate even after isolation (in scope) | 4,508 from 253 libraries (2,311 with no neospice skip/default warning; 104 libraries). Unscoped: 6,040 | same | checkpoint 36 | **no reference value**; 2,197 in-scope cases (3,729 unscoped) involve neospice skipping or defaulting input; one sample at 637 V | **citable only as an unvalidated count**. Do not present it as correct simulation. |
| N5 | XSPICE digital code models stay in scope | 153 in-scope cases (six `Digital Logic/` libraries) reach an XSPICE digital `A` device. At the time of this row neospice dropped it silently; it now rejects it (C10) | `CO/2026-11-04-digital-scope/README.md`, `scope-digital-v1.json` (`diagnostics`) | manifest `c2c94732…` | static scan | superseded by C10 (fixed: explicit rejection) |
| N4 | "Of 9,059 NEO_ONLY, 51% trivial, about 95% of the validatable rest genuine" | – | `results/compare_full_certified.json` era (June 2026 harness, ngspice-psa build, older revision) | June 2026 | not the ngspice 47 frozen experiment | superseded by N1/N2. Do not cite. |
| F1 | Fuzzing found defects | 35 crash + 1 OOM inputs reduce to **8 defects**, all fixed in `f33a3e5`. Rounds: 720,452/119,520, 1,022,126/527,972 and 205,109/68,311 runs; 33/2/0 crashes | `docs/fuzzing.md`, `IA/2026-11-03-fuzzing-archive/` (log status lines, 36 input hashes), commit `f33a3e5` | `906930c` → `f33a3e5` | Clang 18 ASan+UBSan, 12 fork workers | **citable**. The "8" is a manual reduction documented in the commit; the inputs are hashed only (vendor-derived). |
| F2 | HiSIM-HV transient was entirely broken (NQS-state out-of-bounds read) and is now bit-identical to ngspice on a test transient | – | `docs/fuzzing.md`, commit `f33a3e5`, its regression test | `f33a3e5` | – | **citable** |
| F3 | Open fuzz findings: superlinear nested-subckt expansion (8.6 KB → 38,771 devices in 12.8 s); unbounded DC convergence cascade | – | `docs/fuzzing.md` | `f33a3e5` | – | **citable** (as limitations) |
| T1 | Test suite at HEAD | 1,342 tests pass against ngspice 47 | commit message of `3fd9ca3` only | HEAD | no junit archived | development-only. Archive a ctest junit at HEAD to make it citable. |
| T2 | Sanitizer run | 1,268 tests; 19 leak-only failures, all allocated in ngspice `tmalloc`/`trealloc`; 0 memory errors; one unexplained UBSan null-store report | `E/joss/2026-09-17-checkpoint39-milestone3.json` (+ `.tar.gz`) | checkpoint 39 (`03685c1`) | GCC 14.2, RelWithDebInfo | **citable** (at checkpoint 39, not HEAD) |

## 6. Features (novelty, not numbers)

| ID | Claim | Evidence | Status |
|---|---|---|---|
| W1 | WebAssembly build with DC/AC/transient, adjoint gradients and value updates in the browser; Circuit Lab with schematic editing and 9 example circuits | `docs/webassembly.md`, `tests/wasm/smoke.mjs`, `tests/wasm/browser-smoke.mjs`, README | **citable** as a feature (source and tests). No archived test-run log; the Emscripten version (6.0.11) is documented. |
| W2 | WASM omits `.include`, parallel sweeps, Monte Carlo, pole-zero, noise and raw files | `docs/webassembly.md` | **citable** (limitation) |
| Y1 | Python API: NumPy results, `run_sweep` / `monte_carlo` with workers, `sensitivity` / `sensitivity_ac` (adjoint), incremental `update_param` + `re_solve` / `re_solve_ac`; wheels for CPython 3.10–3.14 | `python/bindings.cpp`, `python/neospice/__init__.py`, `tests/python/*`, `pyproject.toml`, `docs/building.md` | **citable** as a feature. This session exercised it (G1, I1). |
| Y2 | ngspice already has a shared-library API, `.sens` and multi-instance parallelism | `docs/industry-comparison.md`, README comparison table | **citable**. The paper must state this to scope the novelty claims. |
| Y3 | Table I of the paper: strengths and limits of ngspice, Xyce, Gnucap, VACASK, SpiceSharp, Qucs-S, PySpice, circulax and commercial tools | The cited documentation of each project: ngspice `shared.html` and `parallel.html`, `xyce.sandia.gov/about-xyce`, the SpiceSharp README, the SpiceSharpParser README, the Qucs-S home page, the circulax README, the Xyce Reference Guide 7.7 (SAND2023-05819: direct and adjoint sensitivities; section 6.1 on differences from PSpice; `.LIB` follows HSPICE), and Bűrmen et al. 2024 (DOI 10.33180/InfMIDEM2024.404) for Gnucap and VACASK (all read 2026-11-13); the ngspice 47 manual and the PySpice 1.5 overview | **citable** as documentation statements. No measurement was made against any simulator other than ngspice. |

## Superseded or contradicted figures in circulation

| Figure | Where | Replace with |
|---|---|---|
| "load phase uniformly 1.8–2× faster" | author notes | P3 (geomean 1.80×, range 0.99–2.72) |
| "9,059 NEO_ONLY …" | memory, June notes | N1/N2 |
| 161× at 201 params as *the* adjoint ratio | `examples/filter_design` | G1/G2 (432× analysis-only, 288× with parse, 218× vs same-work FD), or keep 161× labelled as the conservative earlier method |
| `dc_mesh_141` 22.8× | 2026-10-03 contended development run | 13.9× (R2) |

## Open items (missing evidence)

1. **A3, A4**: the per-refactor cost ratio (5.7×) and the mesh reorder share
   (92%). Either drop them from the paper or profile again. The machine is
   loaded, so profile only as qualitative support.
2. **C8, D1**: the author must confirm that the `pwrs` negative-base result
   and the three probe defects are treated as proven ngspice 47 defects
   before C8 and the "0 silent" part of D1 are cited.
3. **T1t**: archive a ctest junit at the tag (1,932 tests). This needs a full
   test build with the reference library.
4. A release-protocol benchmark of HEAD (AMD-LU work) does not exist, by the
   author's decision. K3 stays development-only.

## Evidence directories created on 2026-11-03

| Directory | What |
|---|---|
| `IA/2026-11-03-adjoint-scaling/` | G1–G3 (new measurement at HEAD) |
| `IA/2026-11-03-incremental-resolve/` | I1–I3 (new measurement at HEAD) |
| `IA/2026-11-03-study-reproducibility/` | R1 (reproduced at HEAD) |
| `IA/2026-11-03-parse-robustness/` | N1–N3 (derived from checkpoint 36 with an archived script) |
| `IA/2026-11-03-klu-comparison/` | K1, K2, P5 (archived from 2026-10-26 scratch) |
| `IA/2026-11-03-speedup-attribution/` | A1, A2, A5, A6, P3 (archived from 2026-10-26 scratch) |
| `IA/2026-11-03-amdlu-postbenchmark/` | K3 (archived from 2026-10-27 scratch) |
| `IA/2026-11-03-corpus-amdlu-regression/` | C3, C4 (compact summary of 2026-10-28 scratch runs) |
| `IA/2026-11-03-fuzzing-archive/` | F1 provenance (log status lines, input hashes) |
| `IA/scripts/` | `adjoint_scaling.py`, `incremental_resolve.py`, `ngshared.py`, `classify_parse_robustness.py`, `summarize_paired_jsonl.py`, `corpus_diff.py` |

## Evidence directories created on 2026-11-04

| Directory | What |
|---|---|
| `CO/2026-11-04-ngonly-investigation/` | C3 NG_ONLY triage |
| `CO/2026-11-04-digital-scope/` | C1s, C2, C2s, C3, N2, N3, N5 (scope overlay and recomputation; no simulation) |
