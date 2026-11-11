# Reference stability and parity at the evidence tag

Status: **measured on 2026-11-11 from the final corpus run at
`ieee-access-evidence-2026-11-11` (`cf883ba`).** The input is the run in
[`../2026-11-11-corpus/`](../2026-11-11-corpus/README.md). No simulator option
of the corpus run was changed.

## Question

Is every MISMATCH a neospice error? A comparison against a reference is only
meaningful where the reference result is reproducible. This check reruns
ngspice 47 on slightly perturbed copies of each deck. Where 47's own answer
moves past the corpus tolerance, the reference is UNSTABLE, and a MISMATCH there
does not show which simulator is wrong.

## Method

1. `tools/reference_stability.py` reruns ngspice 47 (the same binary, startup
   file and options as the corpus run) on two perturbed copies of every fixture
   for which 47 produced an operating point. One copy scales every top-level
   resistor with a plain numeric value by 1 + 1e-6. The other scales every
   top-level independent source with a plain numeric DC value by 1 + 1e-6. A
   well-conditioned operating point moves by about 1e-6 relative, far inside the
   corpus tolerance of 1e-3. A fixture is **UNSTABLE** when either perturbed
   result disagrees with the unperturbed 47 result under the corpus comparison
   rule, or when 47 fails on a perturbed deck. Otherwise it is **STABLE**. The
   rule is applied to every fixture in the same way, whatever neospice
   returned.
2. `tools/parity_report.py` counts MATCH over compared fixtures. A compared
   fixture is MATCH or MISMATCH, or NG_ONLY that no static rejection criterion
   explains (such an NG_ONLY counts as a failure). It reports the count over all
   compared fixtures, over STABLE fixtures, over UNSTABLE fixtures, and, when it
   is given a defect list, over the fixtures of each proven ngspice 47 defect.
   Defect membership is static: a card reachable from the fixture matches the
   defect's pattern, whatever the outcome.
3. The defect list is `defects.json` (a copy of
   `tools/ngspice47_corpus_defects.json`). It has one entry: 47's PSpice-mode
   `pwrs` with a negative base. The citation in the file gives the 47 source
   lines and the PSpice definition.

## Results

| Variant | All compared | STABLE | STABLE, the `pwrs` defect excluded | UNSTABLE | `pwrs` defect fixtures |
|---|---:|---:|---:|---:|---:|
| primary | 20,938 / 20,941 | 20,842 / 20,845 | **20,836 / 20,836** | 96 / 96 | 6 / 9 |
| isolated driven | 23,541 / 23,558 | 23,415 / 23,418 | **23,409 / 23,409** | 126 / 140 | 6 / 9 |

As fractions: all compared 99.986 % (primary) and 99.928 % (driven); STABLE
99.986 % and 99.987 %; STABLE without the defect 100 % in both variants.

- **All 3 STABLE mismatches in each variant are the `tube.lib` devices 6l6,
  6146 and 6kg6.** All three call `pwrs` with a negative base. With 47's form of
  `pwrs` substituted, neospice reproduces 47 on these fixtures
  (`ParserPsaCompare.PwrsNegativeBaseIsPspiceNotNgspice47`).
- **NG_ONLY:** 60 primary and 61 driven fixtures, all explained: 120 by
  `xspice-code-models-v1` (XSPICE A devices) and 1 by
  `unimplemented-model-selection-v1` (`mch3383`, BSIM4 `VERSION=4.5.0`). No
  NG_ONLY fixture is unexplained, so none counts as a failure.
- **The UNSTABLE set has 236 fixtures** (96 primary and 140 driven compared).
  It is the same set as in the stability check at `83c3266`.

## The 14 UNSTABLE driven mismatches

This section is a diagnosis. It uses option changes only to diagnose and does
not change the corpus result.

- **Ten Fairchild thermal MOSFET models.** `fairch.lib` 7030blthm, 7030plthm,
  7030lthm, 6670althm, 832pthm and 8304pthm; `fairchild_NMOS.lib` 705thmal,
  706thmal, 7060lthm and 708thmal. The thermal network has `E_W ... 1meg` and
  `E_Pave {V(40,70)/(TIME+1n)}`. At the operating point the loop gain is about
  1e13, and the result is LU round-off amplified by about 1e15. The fixture
  drives pin 50 with 5 V through 1 kΩ and loads pins 40 and 100 with equal
  100 kΩ resistors, so KCL gives exactly v(net_100) = −v(net_40) = −5 V
  (v(net_40) = 5.000000000 V in both simulators).

  | Devices | ngspice 47 v(net_100) (relative error) | neospice v(net_100) (relative error) |
  |---|---:|---:|
  | 7030blthm, 7030plthm, 7030lthm, 6670althm | −4.98422 (3.2e-3) | −5.00379 (7.6e-4) |
  | 705thmal, 706thmal, 7060lthm, 708thmal | −4.99445 (1.1e-3) | −5.00601 (1.2e-3) |
  | 832pthm, 8304pthm | −4.93759 (1.2e-2) | −5.0000000 (2e-9) |

  With reltol 1e-6 or 1e-9 on both simulators, the values of the first two
  groups do not change on either side. For 832pthm and 8304pthm neospice moves
  to 47's value. Neither simulator's result is reproducible to the corpus
  tolerance on these decks.
- **`bfp740`** (Infineon RF transistor library). The compared current is near
  zero (1.48e-10 A against −1.05e-10 A). With reltol 1e-9 on both, both give
  −1.000455e-11 A.
- **Three `irf.lib` IGBTs** (irg4bc10ud, irg4rc10ud, irgbc30ud2). Seeding
  either simulator with the other's operating point through `.nodeset` makes it
  land on that point: both points are solutions of the deck.

The diagnosis was made on the run at `83c3266`. The corpus results of these 14
fixtures are the same at this tag.

## What is claimed

- On fixtures whose ngspice 47 reference is stable, and outside the one proven
  47 defect, neospice matches ngspice 47 on every compared fixture of the
  frozen KiCad corpus in both variants. The claim is limited to this corpus,
  the `.op` analysis and the corpus tolerance.
- The unexcluded figures (all compared, and STABLE with the defect included)
  are given beside it and must be reported with it.

## Not claimed

- Nothing about fixtures where neospice or 47 failed (NEO_ONLY, NEO_TRIVIAL,
  BOTH_FAIL). Those are covered by
  [`../2026-11-11-parse-robustness/`](../2026-11-11-parse-robustness/README.md)
  and by the input rules in
  [`docs/source-compatibility.md`](../../../source-compatibility.md).
- That an UNSTABLE MATCH is more than agreement on one of several possible
  results.

## Reproduce

```sh
python3 tools/reference_stability.py RUN_DIR --output REFSTAB_DIR \
  --ngspice third_party/ngspice47-reference/cli/bin/ngspice \
  --spinit third_party/ngspice47-reference/cli/share/ngspice/scripts/spinit --jobs 12
python3 tools/parity_report.py RUN_DIR --refstab REFSTAB_DIR \
  --corpus-root third_party/KiCad-Spice-Library/Models --output parity-no-defects.json
python3 tools/parity_report.py RUN_DIR --refstab REFSTAB_DIR \
  --defects tools/ngspice47_corpus_defects.json \
  --corpus-root third_party/KiCad-Spice-Library/Models --output parity-with-defects.json
```

## Files

- `refstab-summary.json`, `refstab-fixtures.jsonl.gz`: the stability check
  (counts, and the per-fixture state with each perturbation's result).
- `parity-no-defects.json`, `parity-with-defects.json`: parity reports without
  and with the defect list (`.log`: printed lines).
- `defects.json`: the defect list used.
