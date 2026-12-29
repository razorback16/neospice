# Full KiCad corpus run with every ngspice 47 device model

Status: **measured on 2026-12-28 on branch `eval-speed` at `5c166a42`, clean
tree.** The run compares neospice with ngspice 47 on the whole frozen KiCad
corpus, at the operating point. It is not performance evidence.

## Results

Every in-scope fixture ran (67,179). 89 cases per variant use a PSpice digital
interface device and are out of scope.

| Outcome | Primary | Isolated driven |
|---|---:|---:|
| MATCH | 22,831 | 25,776 |
| KNOWN_DIFF | 3 | 8 |
| MISMATCH | 0 | 0 |
| NEO_ONLY | 2,946 | 1,987 |
| NEO_TRIVIAL | 1,143 | 0 |
| NG_ONLY | 0 | 0 |
| BOTH_FAIL | 7,895 | 4,590 |
| In scope | 34,818 | 32,361 |

A KNOWN_DIFF is a mismatch with a
[known reason](../../../kicad-experiment.md#known-differences). It counts as a
compared fixture that does not match:

| MATCH / compared | Primary | Isolated driven |
|---|---:|---:|
| All compared | 22,831 / 22,834 | 25,776 / 25,784 |
| Reference STABLE, outside the listed defect | 22,729 / 22,729 | 25,635 / 25,635 |
| Reference UNSTABLE | 96 / 96 | 135 / 140 |
| Listed defect (`pwrs`) | 6 / 9 | 6 / 9 |

## Known differences

| Reason | Fixtures |
|---|---|
| `defect:ngspice47-pwrs-negative-base` | `6146`, `6l6`, `6kg6` of `tube.lib`, both variants |
| `unstable-reference` | driven `irg4bc10ud_ir`, `irg4rc10ud_ir`, `irgbc30ud2_ir` of `irf.lib`, `sa12_am` of `apexpwm.lib`, `bfp740` of the Infineon RF transistor library |

For the last five, a change of the resistors or sources by 1e-6 moves ngspice
47's own result past the corpus tolerance, or makes it fail. The unperturbed
deck reproduced the reference for every UNSTABLE fixture (control run).

## Changes from the 2026-12-14 run

That run used a Linux x86_64 host. 64 fixtures changed:

- 17 MISMATCH or NG_ONLY fixtures now match; `sa12_am` driven moved from MATCH
  to KNOWN_DIFF.
- 15 NEO_ONLY fixtures now match, and 21 `siov.lib` varistors moved from MATCH
  to NEO_ONLY, because ngspice 47 succeeds or fails differently on this host.
- 7 fixtures moved to BOTH_FAIL (`el4332_el`, `ref1635`, `ad605an_ad`). neospice
  at `00be7119` fails them on this host as well.
- 3 BOTH_FAIL fixtures are now solved by neospice.

## Run

- `tools/run_kicad_experiment.py --jobs 22 --timeout 120` with
  `--scope docs/evidence/corpus/2026-12-14-subckt-pins/scope-digital-v2.json`;
  42 minutes.
- `tools/reference_stability.py` and `tools/parity_report.py --defects
  tools/ngspice47_corpus_defects.json` on the finished run.
- Reference: ngspice 47 from `ngspice-47.tar.gz` (SHA-256 `894e6496...`), built
  with `scripts/build-ngspice47-reference.sh`, C and C++ without FMA.
- Host: Apple M3 Ultra, macOS 27.0.1.

| File | Content |
|---|---|
| [`summary.json`](summary.json) | `run.json` without the case lists, plus timeout counts |
| [`parity.json`](parity.json) | the parity report |
| [`known-differences.tsv`](known-differences.tsv) | each KNOWN_DIFF with its reason |
| [`records.tsv.gz`](records.tsv.gz) | runner status and failure classes of every fixture |
| [`stability.tsv.gz`](stability.tsv.gz), [`stability-summary.json`](stability-summary.json) | reference stability of every fixture |
| [`transitions-vs-2026-12-14.tsv`](transitions-vs-2026-12-14.tsv) | every fixture whose status changed |
