# Vendor-library parse robustness: cases neospice simulates and ngspice 47 cannot

Status: **measured on 2026-11-11 from the final corpus run at
`ieee-access-evidence-2026-11-11` (`cf883ba`).** The input is the run in
[`../2026-11-11-corpus/`](../2026-11-11-corpus/README.md). The classification
(`scripts/classify_parse_robustness.py`) is deterministic.

## Headline

> In **2,362** declaration cases from **16** vendor library files, ngspice 47
> aborts on the library as shipped, and neospice returns a non-trivial
> operating point. For every one of these cases, the device extracted with its
> dependency closure and driven by a 5 V / 1 kΩ stimulus **matches** ngspice 47
> under the corpus tolerance. **2,343** of them have no neospice warning about
> skipped, ignored or defaulted input in that extracted driven deck
> (`driven_clean`).

The run at the previous tag gave 2,356 cases from 17 libraries, 2,337 clean
([`../2026-11-10-parse-robustness/`](../2026-11-10-parse-robustness/README.md)).
The seven cases of class D at that tag moved to class A: their driven fixtures
now match. `tswitch.cir` left class A: it contains a `.control` block, which
neospice now refuses.

## Classification

The runner's fixture statuses are used unchanged. Every case where neospice
succeeded and ngspice failed receives exactly one case-level class.

| Class | Rule | Cases | Libraries | Clean in isolated deck | 2026-11-10 cases | 2026-11-10 libraries | 2026-11-10 clean |
|---|---|---:|---:|---:|---:|---:|---:|
| **A_validated** | primary NEO_ONLY, isolated driven MATCH | 2,362 | 16 | 2,343 | 2,356 | 17 | 2,337 |
| B_ng_fails_both | primary NEO_ONLY or NEO_TRIVIAL, driven NEO_ONLY (ngspice also fails on the extraction) | 1,474 | 75 | 1,461 | 1,486 | 84 | 1,473 |
| C_primary_only | primary NEO_ONLY, no driven variant (mostly `.model` cases) | 83 | 9 | 0 | 86 | 12 | 0 |
| D_disagree | primary NEO_ONLY, driven MISMATCH | 0 | 0 | 0 | 7 | 3 | 7 |
| E_other_neo | primary NEO_ONLY, driven NG_ONLY or BOTH_FAIL | 41 | 8 | 17 | 40 | 8 | 16 |
| T_trivial_valid | primary NEO_TRIVIAL, driven MATCH | 424 | 14 | 405 | 425 | 14 | 405 |
| T_trivial_other | primary NEO_TRIVIAL, other driven outcome | 15 | 3 | 5 | 15 | 3 | 5 |
| N_driven_only | only the driven variant is NEO_ONLY | 463 | 14 | 462 | 463 | 14 | 459 |
| X_timeout | ngspice's deciding failure was the 120 s timeout | 290 | 5 | 289 | 295 | 10 | 294 |

**Excluded from every win count:** trivial undriven fixtures (T_*), reference
timeouts (X) and disagreements (D).

## Primary-deck warnings

In the primary (shipped-library) deck, 1,526 of the 2,362 A cases carry a
neospice warning about skipped, ignored or defaulted input. The documented
tolerance is that neospice ignores unbuildable text at the top level of a
library file with a warning, where ngspice 47 aborts. 836 of the 2,362 have a
clean primary deck. In the isolated driven deck, which is the one compared with
ngspice, 2,343 are clean and 19 are not.

## X_timeout

In these 290 cases ngspice 47 reached the 120 s limit: `fairchild_NMOS.lib`
237 and `siov.lib` 50, with 3 more in `Sborka.lib`, `laseries.lib` and
`zaseries.lib`. A timeout depends on the machine and its load. These cases are
excluded from "ngspice cannot".

## ngspice cause breakdown for class A

The cause is the classifier's category for the first ngspice error line of the
primary run. The failure class is the runner's.

| Cause (primary run) | Cases |
|---|---:|
| too_few_or_bad_parameters | 919 |
| utf8_or_binary_garbage | 571 |
| other | 544 |
| undefined_parameter_or_function | 271 |
| unknown_subckt_or_model | 29 |
| double_free_or_crash | 28 |

| ngspice failure class (primary run) | Cases |
|---|---:|
| process_error | 1,517 |
| parse_error | 817 |
| analysis_error | 28 |

## Per-library breakdown of class A

| Library | Cases | Clean in isolated deck | Primary deck has a neospice warning | ngspice cause (primary run) |
|---|---:|---:|---:|---|
| `anlg_dev.lib` | 551 | 542 | 9 | utf8_or_binary_garbage 551 |
| `zener.lib` | 425 | 425 | 425 | other 425 |
| `LTC_ampliop.lib` | 346 | 345 | 346 | too_few_or_bad_parameters 346 |
| `burr-brn.lib` | 271 | 271 | 0 | undefined_parameter_or_function 271 |
| `burrbn.lib` | 237 | 237 | 237 | too_few_or_bad_parameters 237 |
| `maxim.lib` | 154 | 154 | 154 | too_few_or_bad_parameters 154 |
| `Sborka.lib` | 130 | 122 | 130 | too_few_or_bad_parameters 130 |
| `elantec.lib` | 96 | 96 | 96 | other 96 |
| `m_opamp.lib` | 51 | 51 | 51 | too_few_or_bad_parameters 51 |
| `onsemi.lib` | 28 | 27 | 28 | unknown_subckt_or_model 28 |
| `smps_cb.lib` | 28 | 28 | 28 | double_free_or_crash 27, too_few_or_bad_parameters 1 |
| `OpAmp_ST.lib` | 21 | 21 | 21 | other 21 |
| `Laser.lib` | 20 | 20 | 0 | utf8_or_binary_garbage 20 |
| `scr.sub` | 2 | 2 | 0 | other 2 |
| `OP275.sub` | 1 | 1 | 1 | unknown_subckt_or_model 1 |
| `siov.lib` | 1 | 1 | 0 | double_free_or_crash 1 |

Library line numbers refer to `third_party/KiCad-Spice-Library` at the pinned
commit `a8688952bcaab19f567bc4db237b60bde03ef310`.

## What is not claimed

- Class B (1,474 cases, 1,461 clean): ngspice 47 also fails on the
  extraction, so there is no reference value. These results are not validated.
- Class A validates the **device** through the driven extraction. It does not
  validate the undriven primary values.
- Matching ngspice's behaviour is the project policy. The abort is ngspice's
  behaviour, and neospice keeps going on top-level library defects by
  documented design. Present this as robustness to library defects, not as a
  numerical-accuracy claim.
- Class A is concentrated: see the per-library table. Report both the case
  count and the library count.
- The hand spot checks in `../2026-11-03-parse-robustness/` were made on an
  earlier classification, not on this one.

## Reproduce

The per-fixture run directory of the final run is not copied. The
classification reads the run directory:

```sh
python3 docs/evidence/ieee-access/scripts/classify_parse_robustness.py RUN_DIR out.json
```

## Files

- `summary.json`: class counts, neospice flags, ngspice failure classes and
  causes, and library and declaration-kind breakdowns. Its `run_dir` field is
  the path on the measurement host.
- `classification.json.gz`: the classifier's full output, with the per-case
  list (class, flags, ngspice first error line, fixture directories relative
  to the run directory).
