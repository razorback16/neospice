# Vendor-library parse robustness: cases neospice simulates and ngspice 47 cannot

> Superseded by [`../2026-11-11-parse-robustness/`](../2026-11-11-parse-robustness/README.md), measured at the tag `ieee-access-evidence-2026-11-11`.

Status: **measured on 2026-11-10 from the final corpus run at
`ieee-access-evidence-2026-11-10` (`52e7418`).** The input is the run in
[`../2026-11-10-corpus/`](../2026-11-10-corpus/README.md). The classification
(`scripts/classify_parse_robustness.py`) is deterministic.

## Headline

> In **2,356** declaration cases from **17** vendor library files, ngspice 47
> aborts on the library as shipped, and neospice returns a non-trivial
> operating point. For every one of these cases, the device extracted with its
> dependency closure and driven by a 5 V / 1 kΩ stimulus **matches** ngspice 47
> under the corpus tolerance. **2,337** of them have no neospice warning about
> skipped, ignored or defaulted input in that extracted driven deck
> (`driven_clean`).

The checkpoint 36 figure was 1,854 cases from 17 libraries, 1,825 clean (see
[`../2026-11-03-parse-robustness/`](../2026-11-03-parse-robustness/README.md)).

## Classification

The runner's fixture statuses are used unchanged. Every case where neospice
succeeded and ngspice failed receives exactly one case-level class. The
checkpoint 36 columns are from
`../2026-11-03-parse-robustness/checkpoint36-summary.json`.

| Class | Rule | Cases | Libraries | Clean in isolated deck | Checkpoint 36 cases | Checkpoint 36 libraries | Checkpoint 36 clean |
|---|---|---:|---:|---:|---:|---:|---:|
| **A_validated** | primary NEO_ONLY, isolated driven MATCH | 2,356 | 17 | 2,337 | 1,854 | 17 | 1,825 |
| B_ng_fails_both | primary NEO_ONLY or NEO_TRIVIAL, driven NEO_ONLY (ngspice also fails on the extraction) | 1,486 | 84 | 1,473 | 6,040 | 266 | 2,311 |
| C_primary_only | primary NEO_ONLY, no driven variant (mostly `.model` cases) | 86 | 12 | 0 | 85 | 11 | 0 |
| D_disagree | primary NEO_ONLY, driven MISMATCH | 7 | 3 | 7 | 103 | 14 | 60 |
| E_other_neo | primary NEO_ONLY, driven NG_ONLY or BOTH_FAIL | 40 | 8 | 16 | 71 | 14 | 51 |
| T_trivial_valid | primary NEO_TRIVIAL, driven MATCH | 425 | 14 | 405 | 958 | 15 | 938 |
| T_trivial_other | primary NEO_TRIVIAL, other driven outcome | 15 | 3 | 5 | 110 | 10 | 22 |
| N_driven_only | only the driven variant is NEO_ONLY | 463 | 14 | 459 | 817 | 20 | 486 |
| X_timeout | ngspice's deciding failure was the timeout (120 s here, 10 s at checkpoint 36) | 295 | 10 | 294 | 59 | 8 | 59 |

**Excluded from every win count:** trivial undriven fixtures (T_*), reference
timeouts (X) and disagreements (D).

## Primary-deck warnings

In the primary (shipped-library) deck, 1,523 of the 2,356 A cases carry a
neospice warning about skipped, ignored or defaulted input. In 1,356 of the
1,523 the warning is the documented tolerance: neospice ignores unbuildable
text at the top level of a library file with a warning, where ngspice 47
aborts. The others warn that a repeated `.subckt` definition is ignored. 833 of
the 2,356 have a clean primary deck. In the isolated driven deck, which is the
one compared with ngspice, 2,337 are clean and 19 are not.

## X_timeout

`X_timeout` rose from 59 to 295 cases. In these cases ngspice 47 reached the
120 s limit: `fairchild_NMOS.lib` 237 and `siov.lib` 50, with 8 more spread
over other libraries. A timeout depends on the machine and its load. These
cases are excluded from "ngspice cannot".

## ngspice cause breakdown for class A

The cause is the classifier's category for the first ngspice error line of the
primary run. The failure class is the runner's.

| Cause (primary run) | Cases |
|---|---:|
| too_few_or_bad_parameters | 919 |
| utf8_or_binary_garbage | 568 |
| other | 540 |
| undefined_parameter_or_function | 272 |
| unknown_subckt_or_model | 29 |
| double_free_or_crash | 28 |

| ngspice failure class (primary run) | Cases |
|---|---:|
| process_error | 1,510 |
| parse_error | 818 |
| analysis_error | 28 |

## Per-library breakdown of class A

| Library | Cases | Clean in isolated deck | Primary deck has a neospice warning | ngspice cause (primary run, top 3) |
|---|---:|---:|---:|---|
| `anlg_dev.lib` | 548 | 539 | 9 | utf8_or_binary_garbage 548 |
| `zener.lib` | 425 | 425 | 425 | other 425 |
| `LTC_ampliop.lib` | 346 | 345 | 346 | too_few_or_bad_parameters 346 |
| `burr-brn.lib` | 271 | 271 | 0 | undefined_parameter_or_function 271 |
| `burrbn.lib` | 237 | 237 | 237 | too_few_or_bad_parameters 237 |
| `maxim.lib` | 154 | 154 | 154 | too_few_or_bad_parameters 154 |
| `Sborka.lib` | 130 | 122 | 130 | too_few_or_bad_parameters 130 |
| `elantec.lib` | 95 | 95 | 95 | other 95 |
| `m_opamp.lib` | 51 | 51 | 51 | too_few_or_bad_parameters 51 |
| `onsemi.lib` | 28 | 27 | 28 | unknown_subckt_or_model 28 |
| `smps_cb.lib` | 28 | 28 | 28 | double_free_or_crash 27, too_few_or_bad_parameters 1 |
| `Laser.lib` | 20 | 20 | 0 | utf8_or_binary_garbage 20 |
| `OpAmp_ST.lib` | 18 | 18 | 18 | other 18 |
| `scr.sub` | 2 | 2 | 0 | other 2 |
| `OP275.sub` | 1 | 1 | 1 | unknown_subckt_or_model 1 |
| `siov.lib` | 1 | 1 | 0 | double_free_or_crash 1 |
| `tswitch.cir` | 1 | 1 | 1 | undefined_parameter_or_function 1 |

Library line numbers refer to `third_party/KiCad-Spice-Library` at the pinned
commit `a8688952bcaab19f567bc4db237b60bde03ef310`.

## What is not claimed

- Class B (1,486 cases, 1,473 clean): ngspice 47 also fails on the
  extraction, so there is no reference value. These results are not validated.
- Class A validates the **device** through the driven extraction. It does not
  validate the undriven primary values.
- Matching ngspice's behaviour is the project policy. The abort is ngspice's
  behaviour, and neospice keeps going on top-level library defects by
  documented design. Present this as robustness to library defects, not as a
  numerical-accuracy claim.
- Class A is concentrated: see the per-library table. Report both the case
  count and the library count.
- The hand spot checks in `../2026-11-03-parse-robustness/` were made on the
  checkpoint 36 classification, not on this one.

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
- `classification.json.gz`: the per-case list (class, flags, ngspice first
  error line, fixture directories relative to the run directory).
