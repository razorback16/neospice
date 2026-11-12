# Fixtures that neither engine runs, by cause

Status: **derived on 2026-11-12 from the final corpus run at
`ieee-access-evidence-2026-11-11` (`cf883ba`).** No simulator was run. The
input is the per-fixture run directory of the run archived in
[`../2026-11-11-corpus/`](../2026-11-11-corpus/README.md)
(`~/Codes/corpus/final-ieee-access-evidence-2026-11-11/cases` on `studio`).

## Method

1. `bothfail_scan.py` reads every `comparison.json` with status `BOTH_FAIL`.
   For each one it records the runner's failure class for both engines and the
   first error line of each engine's output. A line that starts with
   `Warning` is skipped when an error line exists. This raw output quotes
   vendor library text and is not committed, because the corpus is not
   redistributed. It is kept next to the run on `studio`
   (`~/Codes/corpus/final-ieee-access-evidence-2026-11-11/bothfail-raw.jsonl`).
2. `bothfail_classify.py` gives each fixture one cause family. The family is
   decided by the neospice error, because neospice names the construct that
   stops the deck. A timeout in either engine decides first. Then the file
   `transil_ST.lib` decides, then the regular expressions in the script, in
   order. ngspice 47 fails every one of these fixtures as well; the family
   does not claim that 47 fails for the same reason.

```sh
python3 bothfail_scan.py CASES_DIR bothfail-raw.jsonl
python3 bothfail_classify.py bothfail-raw.jsonl > summary.json
```

## Result

| Cause family | Primary fixtures | Libraries | Driven fixtures | Libraries |
|---|---:|---:|---:|---:|
| Constructs of other SPICE dialects (`dialect_syntax`): LTspice `Rser=`/`Rpar=` on C and L, expression syntax, `VALUE`/`gm` forms, POLY without parentheses, unknown functions, missing LTspice include files | 3,126 | 125 | 3,094 | 125 |
| Defective library structure (`library_structure`): unmatched `.subckt`/`.ends`, wrong port counts, unknown subcircuits, incomplete cards | 1,705 | 41 | 258 | 40 |
| Missing definitions (`missing_definition`): unknown models, undefined parameters, values that cannot be evaluated | 1,483 | 107 | 1,082 | 103 |
| Binary bytes at the top level of `transil_ST.lib` (`binary_library_text`) | 493 | 1 | 0 | 0 |
| Operating point fails (`operating_point`): no convergence, floating nodes, voltage-source loops | 98 | 34 | 104 | 33 |
| Reference or neospice timeout (`timeout`) | 31 | 11 | 21 | 12 |
| XSPICE `A` device that neospice refuses (`xspice_refused`) | 18 | 6 | 18 | 6 |
| Other parse errors (`other`) | 33 | 26 | 31 | 25 |
| **Total** | **6,987** | | **4,608** | |

The totals equal the BOTH_FAIL counts of the corpus run (C5 in
`paper/ieee-access/claims.md`).

## Reading the numbers

- 6,314 of the 6,987 primary fixtures (90 %) stop on input: another dialect's
  syntax, a broken library structure or a missing definition. In the driven
  variant, which extracts the device without the rest of the library, the
  structure family falls from 1,705 to 258. Most of the structural defects are
  elsewhere in the library file, not in the device.
- `transil_ST.lib` is the known difference listed in
  [`docs/source-compatibility.md`](../../../source-compatibility.md): neospice
  reads some binary lines as cards and the operating point then fails; 47
  rejects the file.
- The family is a classification of the first neospice error line. It is a
  coarse grouping for reporting, not a root-cause analysis of each fixture.

## Files

- `bothfail_scan.py`, `bothfail_classify.py`: the two scripts.
- `bothfail-families.jsonl.gz`: one record per BOTH_FAIL fixture (variant,
  library file, declaration name and kind, both failure classes, and the
  family). It has no error text.
- `summary.json`: the counts per family and variant, with one example fixture
  (file and name) each.
