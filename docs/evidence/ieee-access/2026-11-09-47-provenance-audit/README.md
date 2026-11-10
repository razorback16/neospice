# ngspice 47 provenance audit and corpus failure root causes

Status: **development-only.** Measured on 2026-11-09 against the working tree
at `ce54724`. The source fixes this audit led to (batch A onward) are in later
commits. These files record why each fix was made. They are not a measurement
for the paper.

## Questions

1. Does every migrated device and analysis come from the checksum-pinned
   ngspice 47 source (`third_party/ngspice47-reference/source`)?
2. What root causes explain every non-matching fixture in the KiCad corpus
   trial run on `studio` (Mac Studio, M3 Ultra)?

## Files

| File | Content |
|---|---|
| `migrator-vs-committed.json` | Per device: the `ngspice_migrate` output from the 47 source (and from the v42 source, for comparison), and how many committed lines are unchanged tool output. Made by `scripts/migrator_diff.py`. |
| `audit.json` | Sonnet audit of 36 parts (devices, analyses, parser areas): each part's code compared with the 47 source. 2 agents per part (finder and verifier). Accepted findings and rejected findings with the reason. |
| `root-causes-1.json` | First root-cause pass over the 48 failure groups from the trial corpus run: Haiku fact sheets per group, Opus root causes per area. |
| `facts-supplement.json` | Fact sheets for the 9 groups that failed the Haiku schema, redone on Sonnet. |
| `codex-supp.json`, `opus-supp.json` | Independent second opinions (Codex, Opus) for the parser and input area. |
| `merged-root-causes.json` | Final reconciliation: 70 root causes. Each has its mechanism, evidence, fix plan, proof test and batch. |

## Results

**Migrator provenance.** On the 18 devices migrated with `ngspice_migrate`,
130,732 of 145,216 committed lines (90.0%) are unchanged tool output from the
47 source. Per device the range is 78.9% (jfet2) to 95.3% (bsimsoi). The other
lines are hand edits: stamping glue, fixes and tests. `asrc` and `ltra` were
migrated by hand, so the tool does not apply to them (rc=1, 0 lines).

**Audit.** 36 of 36 parts audited. The verifiers rejected 29 findings and
accepted 181. By severity: 85 change results, 90 are edge cases, 6 are
cosmetic. By kind: 76 mistranslations, 65 missing 47 features, 14 pre-47
logic, 12 explicitly unsupported features, 14 intentional differences.
The auditors marked 28 of the 181 `same_as_42`: the neospice code there
follows the v42 logic, not 47.

**Root causes.** The trial run (`--jobs 24 --timeout 120`, 62,897 fixtures) had
6,126 non-matching fixtures in 48 groups. All 6,126 are assigned to one of
70 root causes. None are unassigned.

| Batch | Content | Causes | Fixtures |
|---|---|---:|---:|
| A | Silent-wrong results and input handling | 22 | 2,908 |
| B | Expression and model-card semantics | 7 | 567 |
| C | Device re-migrations | 13 | 4 |
| D | Shared analysis control | 9 | 294 |
| E | Analysis rewrites | 5 | 0 |
| F | New capability (XSPICE, electrothermal) | 2 | 124 |
| G | No code change | 12 | 2,229 |

A fixture count can be small while the defect is broad. Batch C has 4 corpus
fixtures, but each cause is a translation difference that applies to every
use of the device.

## Caveats

- The trial run used a dirty tree and a new corpus freeze (manifest
  `19c52c74…`). That manifest differs from the archived September manifest
  (`b888f92e…`) only in the generator hashes of `compare_kicad_models.py` and
  `kicad_experiment.py`. Every source, case and fixture hash is the same.
- Agent findings are leads, not proof. Every fix made from them has to confirm
  the defect in the current code and add an ngspice 47 reference test.
- `scripts/migrator_diff.py` also reads `~/Codes/ngspice` (v42) for the
  comparison column. The 47 column needs only the pinned source.
