# IEEE Access evidence for neospice 0.3.0

Results for `paper/ieee-access/` that are not in the
[0.3.0 benchmark set](../../joss/2026-12-28-v0.3.0/README.md) or in the
[corpus run](../../corpus/2026-12-28-full-run-models/README.md). Engine: tag `v0.3.0`.
Reference: ngspice 47. The row for each number is in
[`claims.md`](../../../../paper/ieee-access/claims.md).

| Directory | Content | Made with |
|---|---|---|
| `study/` | Time for 10,000-sample studies; Apple M3 Ultra, macOS. `study-24.json`: 1 and 24 workers. `study-8.json`: 8 workers. `profile-lt1001.txt`: where neospice spends the time in the LT1001 study | `tools/run_study_benchmark.py --samples 10000 --reps 5 --parallel 24`; `../scripts/study_parallel.py`; macOS `sample` |
| `incremental-klu/` | Repeated solves against ngspice with Sparse and with KLU; same host | `../scripts/incremental_resolve.py`, without and with `NGSPICE_KLU_DIR` |
| `operating-point/` | The two operating points of the `op_ac_opa1632` benchmark circuit. `sparse_from_klu` is the default ngspice solver started (`.nodeset`) from the KLU result | `klu.cir`, and the same file without `.options klu`; macOS and Linux |
| `parse-robustness/` | Cases that run only in neospice, classified by what the driven circuit shows. Class `A_validated` is used in the paper | the classifier of `../2026-11-11-parse-robustness/`, on the corpus run |
| `both-fail/` | Causes for the cases that neither simulator runs | `both-fail/bothfail_classify.py`, on the corpus run |
| `corpus-composition/` | Counts of files, declarations and circuits in the corpus manifest | read from the manifest of the corpus run |
| `known-differences/` | 104 probe circuits. Run on Linux, because the two random-source probes depend on the random generator of the GNU C library | `tools/known_differences/` |
| `mixed-signal/` | Comparison of circuits with digital parts, Linux | the comparison tools under `tools/` for operating point, transient, and DC/AC/noise, over all committed sets |
| `source-size/` | Non-blank source lines at the tag | `git ls-files` and a line count |

## Notes on the study times

- Use `study-8.json` for parallel comparisons. On this macOS host, ngspice transient runs
  slow down about tenfold when 16 or more run at once, also when their output is discarded
  (400 runs: 2.0 s alone, 2.7 s with 8 processes, 25.6 s with 16). The 24-process ngspice
  rows of the transient study in `study-24.json` show this effect and are not a baseline.
- In the LT1001 study, neospice 0.3.0 passes through every line of the 500 kB library for
  each sample (`has_string_params`, `dot_if_balance`, `random_seed_option`,
  `resolve_scale_option`, `wnflag_variable`), although the text is prepared only once.
