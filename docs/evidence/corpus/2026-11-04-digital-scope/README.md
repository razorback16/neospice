# Digital-primitive scope exclusion (2026-11-04)

**Decision.** neospice has no digital simulation engine, and no digital engine
is planned. On 2026-11-04 the author decided to take the fixtures that use
PSpice digital primitives out of the KiCad corpus tests. This directory makes
that a declared scope exclusion. It is not a silent deletion: the excluded
cases are listed, the criterion is static and versioned, and every summary
reports them as a separate count.

**Result.** 2,231 of the 34,908 declaration cases use PSpice digital
primitives. They are out of scope and excluded: 2,231 primary fixtures and
2,231 isolated-driven fixtures. Every excluded case has both variants. The
in-scope experiment has 32,677 cases and 62,897 fixture runs (32,677 primary
and 30,220 isolated driven).

## The criterion (`pspice-digital-primitives-v1`)

A fixture is out of scope when its expanded subcircuit hierarchy contains one
of these:

- A PSpice digital primitive. This is a `U` instance whose primitive keyword
  is in neospice's keyword set (`is_digital_primitive_card` in
  `src/parser/netlist_parser.cpp`, a7deb42).
- A PSpice digital interface device. This is an `N` or `O` instance with a
  `DGTLNET=` attribute.

The hierarchy is the deck, the files it includes and every subcircuit body
that a reachable `X` card names. A case is out of scope when any of its
planned fixtures is.

The test reads only the fixture netlist and the library text. It uses no
outcome from either simulator.

The implementation is `tools/digital_scope.py`. Its SHA-256 is
`b609be271c7fb568d3c38f1509644a8666d614120ba7fb0ff9dd6b937994e656`. The
module docstring gives the rules:

- comments, `+` continuations and `;` comments
- `.include` and `.lib` expansion, with every `.lib` read as `.inc`, as
  ngspice 47 does in `ngbehavior=psa`
- name resolution from the inner to the outer scope
- a definition that nothing instantiates does not count

**Not included.** XSPICE `A` instances with digital code models (`d_nand`,
`adc_bridge` and similar) are not in this criterion. 153 in-scope cases reach
one in both variants. All of them are in six `Digital Logic/` libraries:
`54hcxx` (38), `54ALS` (35), `54fxx` (27), `74fxx` (27), `54actxx` (14) and
`54hctxx` (12). They stay in the comparison accounting. In the 2026-10-28 run
they are primary 60 MISMATCH, 49 NEO_TRIVIAL and 44 NEO_ONLY, and driven 60
MISMATCH and 93 NEO_ONLY. neospice drops `A` cards without an error, so these
outcomes are a defect that stays visible, not an exclusion. The triage page
lists `54ALS.lib` and `54hcxx.lib` among the "unrowed analog" behavioral
macromodels. They are XSPICE digital devices. See "Open questions".

## The versioned experiment definition

`scope-digital-v1.json` (SHA-256 `ff8e9637...dcf75f8`) uses schema
`neospice-kicad-scope-v1`. It is an overlay on the frozen manifest
`c2c94732...2ea542` and names that manifest by hash. The manifest itself is
unchanged, and the original experiment can still be reproduced from it. The
overlay records:

- the criterion text and the implementation hash
- the 2,231 excluded case IDs
- for each excluded case, the first matching card (source file, line and
  card text)
- a diagnostic count of the XSPICE digital fixtures

Checkpoint 36 ran against manifest `b888f92e...`. That manifest has the same
34,908 case IDs and 67,359 fixture IDs (see
`../2026-11-04-ngonly-investigation/data/manifest-diff.json`), so the same
overlay applies to it. `recompute.py` checks the IDs again.

The tools:

- `kicad_experiment.py scope` writes the overlay.
- `kicad_experiment.py verify-scope` rescans the inputs. It rejects an
  overlay whose manifest hash, implementation hash or case list does not
  reproduce.
- `run_kicad_experiment.py` always evaluates the criterion before it runs any
  fixture. It does not execute excluded fixtures. It records them in
  `run.json` as `out_of_scope_fixtures` and `out_of_scope_by_variant`, never
  in `counts_by_variant`. When `--scope` is given, the file must reproduce.
- `compare_kicad_models.py` prints an `OUT_OF_SCOPE` line and saves the
  excluded tests under `out_of_scope`.
- `tools/tests/test_digital_scope.py` covers the criterion, the overlay and
  both tools.

## Recomputed archived results (`data/scoped-summary.json`)

No simulation was run. The counts come from the archived per-fixture outcomes,
with the 2,231 excluded cases removed. Primary and driven are never pooled.

### Checkpoint 36 (2026-09-11)

| Outcome | Primary | Driven |
|---|---:|---:|
| Match, non-trivial solution | 9,905 | 22,340 |
| Match, both solutions trivial | 10,018 | 0 |
| Mismatch | 866 | 781 |
| neospice only, non-trivial | 3,852 | 5,324 |
| neospice only, trivial | 3,809 | 0 |
| ngspice only | 224 | 493 |
| Both fail | 4,003 | 1,282 |
| **In scope** | **32,677** | **30,220** |
| Out of scope: digital primitives | 2,231 | 2,231 |
| Match among both-succeed | 95.8 % | 96.6 % |

Before the exclusion, checkpoint 36 classified the excluded fixtures as
follows. This is disclosure only.

| Variant | MATCH | MISMATCH | NEO_ONLY | NEO_TRIVIAL | BOTH_FAIL |
|---|---:|---:|---:|---:|---:|
| Primary | 104 | 407 | 327 | 1,292 | 101 |
| Driven | 107 | 491 | 1,578 | 0 | 55 |

103 of the 104 primary MATCHes had trivial solutions in both engines. The
both-trivial count is 10,121 in the summary, less these 103. Each
`comparison.json` read for this split was checked against the archived
artifact hash.

### The 2026-10-28 run (b394d70, 10 s timeout, `--jobs 8`, loaded host)

| Outcome | Primary | Driven |
|---|---:|---:|
| Match | 20,117 | 22,773 |
| Mismatch | 864 | 779 |
| neospice only, non-trivial | 3,856 | 5,339 |
| neospice only, trivial | 4,052 | 0 |
| ngspice only | 30 | 59 |
| Both fail | 3,758 | 1,270 |
| **In scope** | **32,677** | **30,220** |
| Out of scope: digital primitives | 2,231 | 2,231 |
| Match among both-succeed | 95.9 % | 96.7 % |

Before the exclusion, the 2026-10-28 run classified the excluded fixtures as
follows: primary NG_ONLY 511, BOTH_FAIL 1,198, NEO_TRIVIAL 458 and NEO_ONLY
64; driven NG_ONLY 598, BOTH_FAIL 1,111 and NEO_ONLY 522.

All 1,109 NG_ONLY fixtures from the digital rejection (511 primary and 598
driven) are out of scope. The in-scope NG_ONLY counts, 30 and 59, are exactly
the fixtures that were already NG_ONLY at checkpoint 36 (see the NG_ONLY
investigation). That investigation's later fixes (9ff1b2b, a07783f) were
measured by sweeps of neospice only, not by a corpus run. They would take
primary in-scope NG_ONLY from 30 to 23.

### Parse-robustness classification (`data/robustness-scoped.json`)

The checkpoint 36 robustness classes come from
`docs/evidence/ieee-access/2026-11-03-parse-robustness/`. None of the 1,854
validated cases (class A) is excluded. Under the scope:

- 7,661 primary fixtures succeed only in neospice. 3,809 of them (49.7 %) are
  trivial. Before the scope the counts were 9,280 and 5,101.
- 1,854 of 1,937 validatable cases (95.7 %) agree. Before the scope it was
  1,854 of 1,957. 20 class-D disagreements are excluded.
- 4,508 cases from 253 libraries fail in ngspice even after extraction
  (class B). Before the scope it was 6,040. The 2,311 cases with a clean
  extraction (104 libraries) are all in scope. neospice skipped or defaulted
  input in 2,197 in-scope class-B cases, against 3,729 before. Every excluded
  class-B case had such a warning.

## Validation of the static scan

This check compares the scan with what neospice b394d70 reported in the
2026-10-28 run. It is a consistency check, not part of the criterion.

- Every fixture that neospice rejected with a digital-primitive or
  digital-interface error is flagged: 1,620 primary and 1,654 driven. No
  rejected fixture is missed.
- 611 primary and 577 driven fixtures are flagged without that error:
  - 522 in each variant name a digital subcircuit, but their generated `X`
    card has too few ports. The historical generator drops ports on `+`
    continuation lines. neospice warns "expects N port(s) but got M --
    skipping", drops the instance and solves an empty deck: 458
    NEO_TRIVIAL and 64 NEO_ONLY primary, and 522 NEO_ONLY driven. These
    results say nothing about the subcircuit, and the criterion
    deliberately does not check port counts.
  - 89 primary and 55 driven fail to parse before neospice reaches a digital
    card. Examples are `ATOD_*`/`IO_*` interface parameters and models.
- Four primary fixtures (`atod_std_ad`, `dtoa_std_ad` in `analog.lib`) name a
  subcircuit that is defined twice. Both definitions are digital, so the
  "follow every same-named definition" rule does not change any result.

## The triage table under the scope

`docs/evidence/joss/2026-09-11-checkpoint36-triage.md` put 441 primary mismatches in its "Digital"
class, using a library test. 407 of them are out of scope. The other 34 have
an analog hierarchy in a library that also contains digital models. A rerun of
the library test (`recompute.py`) puts 32 of them in `analog.lib` and 2 in
`Digio.lib`. The triage page said all 34 were in `analog.lib`. Their driven
variants are 8 MISMATCH and 26 NEO_ONLY.

The page's library classifier is not archived. Its per-library list (dig000
289, dig874 44, analog 32, cmos 31, dig652 22) is reproduced exactly. With
dig150 (9), ecl (6), dig250 (6) and Digio (2), it sums to 441. The recomputed
library test misses only the 9 `dig150.lib` fixtures, whose library defines
no PSpice digital `.model` card of the listed types. The page's other three
classes total 576 + 194 + 62 = 832. That equals the number of in-scope primary
mismatches whose library has no digital model. Under the scope there are 866
primary mismatches, and 832 + 34 = 866. `data/scoped-summary.json`
`triage_reconciliation` holds the cross-tabulation.

## Files

- `scope-digital-v1.json`: the versioned scope overlay.
- `data/scoped-summary.json`: the counts above, the input hashes, the
  validation and the triage reconciliation.
- `data/excluded-fixtures.csv.gz`: one row for each of the 4,462 excluded
  fixtures. Each row gives the matching card and the fixture's status in
  both archived runs. The status is disclosure only.
- `data/robustness-scoped.json`: the parse-robustness classes under the
  scope.
- `scripts/recompute.py`, `scripts/robustness_scope.py`,
  `scripts/recompute.sh`: the recomputation, in the form that ran.

Inputs that are not in the repository are identified by SHA-256 in
`data/scoped-summary.json`. These are the 99 MB manifest, the checkpoint 36
records, the 2026-10-28 ledger and the run trees (cases tree hash in
`../2026-11-04-ngonly-investigation/data/input-hashes.json`).

## Open questions

- XSPICE digital code models: 153 cases, in both variants. These are ngspice
  native digital devices. neospice drops `A` cards without an error, which is
  the same silent behavior that a7deb42 removed for `U` cards. Either reject
  them, as for PSpice primitives, and extend the scope with a new criterion
  version, or keep them in scope as defects. This exclusion does neither.
- Should neospice reject an `X` instance with the wrong port count instead of
  skipping it with a warning? The 1,044 out-of-scope fixtures above take that
  path, and ngspice 47 fails on every one of them. The in-scope corpus may
  contain more.
