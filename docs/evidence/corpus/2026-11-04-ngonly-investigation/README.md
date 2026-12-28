# NG_ONLY growth from checkpoint 36 to the 2026-10-28 run

Question: the primary NG_ONLY count (ngspice 47 succeeds, neospice fails) went
from 224 at checkpoint 36 (2026-09-11) to 541 in the 2026-10-28 run of `main`
(b394d70). Is the growth caused by timeouts or machine load, by real neospice
regressions, or by something else?

**Answer: none of the 541 are timeouts or load, and none are numerical
regressions.** 511 are the deliberate rejection of PSpice digital primitives
added after checkpoint 36 in a7deb42 (2026-09-17, "reject PSpice digital
devices instead of dropping them silently"). The other 30 were already NG_ONLY
at checkpoint 36, with the same failure. 224 - 194 (fixed since, now MATCH) +
511 = 541.

## Inputs and their identity

Both runs used `tools/run_kicad_experiment.py` with the same source sha256,
`937202a3...`. Both ran over the same frozen corpus of 34,908 cases and 67,359
fixtures. All 67,359 fixture ids are identical in the two manifests, and a
fixture id is a hash of the fixture's asset bytes. The manifests differ in one
field only: the recorded `generator_sha256` of `compare_kicad_models.py`
(`ecb74bf8` before, `3a423472` after). The case and fixture records are the
same. See `data/manifest-diff.json`.

The two runs used different binary files of the same ngspice 47 build. Both
were built from the checksum-pinned `ngspice-47.tar.gz` (`894e6496...`).
Checkpoint 36 used `cc5f68e0...` at `/tmp/neospice-joss-ng47-cli`. The
2026-10-28 run used `260bf69f...` at `third_party/ngspice47-reference`. The
binaries differ only in their install prefix. In both runs, 45,731 fixtures
have a successful ngspice result, and every one of those results is
bit-identical between the runs (`data/reference-values-ck36-vs-1028.json`).
The reference failure classes are also identical, except for 5 fixtures from
the CLC409 family that hit the reference 10 s timeout under load in the
2026-10-28 run.

All hashes of inputs that are not copied here (run trees of about 1.1 GB, the
per-fixture ledgers and the binaries) are in `data/input-hashes.json`.

## Classification (`data/classification.csv.gz`, `data/classification-summary.json`)

The table has one row for every fixture whose status changed and for every
fixture that is NG_ONLY in either run: 4,242 rows. Each row gives both
statuses, both neospice and reference outcomes, the neospice message and the
cause. Each row also has the rerun outcome described in the next section.

| Transition | Primary | Driven | Cause |
|---|---:|---:|---|
| MISMATCH -> NG_ONLY | 407 | 491 | digital-primitive rejection (a7deb42) |
| MATCH -> NG_ONLY | 104 | 107 | digital-primitive rejection (a7deb42) |
| NG_ONLY -> NG_ONLY | 30 | 59 | unchanged since checkpoint 36 (see below) |
| NG_ONLY -> MATCH | 194 | 433 | parse fixes (temperature-dependent MOS3 parameters, 3-terminal M card, DIO parameter, unknown parameter) |
| NG_ONLY -> MISMATCH | 0 | 1 | MOS3 parse fix |
| NEO_ONLY -> BOTH_FAIL | 263 | 1056 | digital-primitive rejection |
| NEO_TRIVIAL -> BOTH_FAIL | 834 | 0 | digital-primitive rejection (including 34 "digital interface device") |
| BOTH_FAIL -> NEO_TRIVIAL / NEO_ONLY | 245 | 13 | parse fixes; ngspice still fails |
| MISMATCH -> NEO_ONLY / BOTH_FAIL | 2 | 3 | CLC409 reference 10 s timeout under load; these are MISMATCH at 120 s (each takes about 20-25 s) |

The digital fixtures that moved from MATCH to NG_ONLY were not real matches
before a7deb42. neospice dropped the digital cards and simulated the remaining
analog circuit, and the result agreed with ngspice by accident. See "Digital:
outside the claim, and silently wrong" in `docs/evidence/joss/2026-09-11-checkpoint36-triage.md`.

The 30 primary NG_ONLY fixtures that were already NG_ONLY at checkpoint 36
fail as follows:

- 15 do not converge at the DC operating point: `ad630`, `ad630a`, `ad630j`,
  `ssm2275`, `comp1442` and `comp1445` in three libraries, `lmx321` and
  `lmc8101`.
- 6 in `fairch.lib` fail with "temperature-dependent DIO parameter 'vj' not
  implemented".
- 1 (`nds0605`) fails with "Missing closing parenthesis". The vendor text is
  `VTO={-1.9{-0.0012*TEMP+1.03}}`. ngspice 47 reads this as VTO=-1.9.
- 1 (`TL072-R`) fails with "GAUSS requires 3 arguments".
- 6 in `OpAmp_BB` fail: 5 with "Unknown model 'PI'" and 1 with "Q card model
  name".
- 1 (`lm339_jim`) hits the neospice 10 s timeout.

The 59 driven fixtures that were already NG_ONLY fail as follows:

- 47 do not converge at the DC operating point. This includes 11 in
  `movs.lib`, plus `lt1806`, `lt1809`, `comp1444`, `div`, `boostcm` and
  `Sborka`.
- 6 fail with the DIO `vj` error.
- 2 fail with "Missing closing parenthesis".
- 1 fails with the GAUSS error.
- 1 (`tswitch`) fails with "Unknown parameter 'ron'".
- 2 time out (`lm339_jim`, `tsh70`).

## Rerun with current main and a long timeout (`data/rerun.jsonl.gz`, `data/rerun-provenance.json`)

The rerun covered 1,957 fixtures. It included every fixture that is NG_ONLY in
the 2026-10-28 run (541 primary and 657 driven) and every other status change.
It also included a random sample of 10 of the 294 fixtures where the reference
times out and neospice succeeds. The rerun used these settings:

- the neospice Release binary of main 15f1551 (sha256 `1b2e5413...`)
- ngspice 47 `260bf69f...`
- a 120 s timeout
- `--jobs 2`
- the `run_kicad_experiment.py` preflight, run and compare functions, called
  by `scripts/rerun_fixtures.py`

The wall time was 3,237 s. `uptime` gave a load average of 13.86 at the start
and 50.25 at the end. Other agents' builds shared the machine. The load is
sampled every 100 fixtures in `rerun-provenance.json`.

The results:

- All 541 primary fixtures are still NG_ONLY, with the same failure.
- 656 of the 657 driven fixtures are still NG_ONLY. `tsh70` (driven) is now
  MATCH on current main. A neospice change between b394d70 and 15f1551 fixed
  it, so it was not a timeout artifact.
- `lm339_jim` gets a neospice analysis_error after about 30 s. This is a real
  DC nonconvergence that the 10 s timeout hid.
- No fixture that was NG_ONLY in the 2026-10-28 run is a timeout artifact.

## neospice-only sweeps over all 67,359 retained decks

These sweeps ran each neospice binary over all 67,359 retained decks and
compared the results with the retained ngspice references
(`scripts/neo_sweep.py`, `scripts/compare_sweeps.py`).

- **b394d70 -> 15f1551** (`data/sweep-b394d70-vs-15f1551.json`):
  - `ts95x`, `ts97x` and `ts46x` moved from MISMATCH to MATCH.
  - `tsh70` (driven) moved from NG_ONLY to MATCH.
  - `clc409_cl` moved from BOTH_FAIL to NEO_ONLY.
  - `1_5ke200ca` (GenSemiTVS2) moved from NEO_ONLY to BOTH_FAIL with
    "unexpected token 'T'". ngspice 47 rejects the same line, so this change
    brings neospice into line with ngspice and is not a regression.
- **August revision 39bc809 on the 89 NG_ONLY fixtures that were already
  NG_ONLY at checkpoint 36** (`data/persist-39bc809.jsonl.gz`):
  - The fairch DIO `vj` fixtures (12) and the `nds0605` fixtures (3) matched
    ngspice in August.
  - neospice has rejected them since before checkpoint 36 (they are already
    NG_ONLY there). The cause is the stricter handling of temperature
    expressions in
    `supports_model_temperature_expression` in
    `src/devices/model_card_utils.hpp`, whose DIO allowlist is `is` and `bv`
    only.
  - This is diode-device territory, so it is reported here and not fixed.
- **15f1551 -> fixes on this branch** (`data/sweep-15f1551-vs-fix1.json`,
  binary `14185d23...`):
  - Primary: 3 fixtures moved from NG_ONLY to MATCH (`TL072-R`, `opa660x1`,
    `opa622x1`). 4 moved from NG_ONLY to MISMATCH (`opa623x1`, `opa623x2`,
    `opa660x2`, `opa622x2`).
  - Driven: `TL072-R` moved from NG_ONLY to MATCH. `Sborka lmc555` moved from
    MISMATCH to MATCH.
  - No fixture's status got worse. `el4332_el` went from analysis_error to a
    120 s timeout in the loaded sweep. A run of that deck alone gave the same
    analysis_error in about 75 s with both binaries, so the timeout was load.

## Fixes on this branch

- 068063c: `compare_kicad_models.py --timeout` (default 10 s). `run.json` now
  records `timeout_seconds` and `source_revisions`, which hold the git
  describe and clean state of the neospice and reference sources.
  `run_kicad_experiment.py` also records the source revisions.
- 9ff1b2b: GAUSS/AGAUSS now accept 1 and 2 arguments, as ngspice 47 numparam
  `formula()` does. The defaults are nominal 1 and variation 0. A variation
  or sigma of 0 or less returns the nominal value.
- a07783f: subcircuit `.model` lookup now follows ngspice 47 `subckt.c`. A
  nested subcircuit definition sees the models of its enclosing subcircuit. A
  top-level definition does not see its caller's models. Quoted `'expr'`
  values on subcircuit `.model` cards are converted to braces, as
  `inp_change_quotes()` does.

## Open items, not fixed here

- **DIO temperature expressions** (12 fixtures: 6 primary, 6 driven): diode
  territory. This is the `vj` allowlist described above.
- **nds0605**: ngspice 47 accepts the vendor typo `{-1.9{...}}` as -1.9. It
  is unclear whether neospice should copy this.
- **`tswitch`** (1 driven fixture): this is the only corpus asset that uses
  `.if/.else/.endif`, here inside a subcircuit that depends on a subcircuit
  parameter. neospice has no `.if` support. It used to fail on `'ron'` and
  now fails with "Voltage source loop", because both `Vsw` branches are
  emitted. Fixing it means implementing numparam `.if` for each instance.
- **DC nonconvergence** (15 primary, 47 driven, plus `lm339_jim`): these were
  unchanged from checkpoint 36 and were not bisected, because they are not
  regressions.
- **`opa623x1`**: the new MISMATCH has supply currents of order 1e10 A on both
  sides, so this undriven fixture is nonphysical. This is the BJT macromodel
  family.

## Full corpus rerun

This was not done. The estimate is about 11 h at `--jobs 2` and a 120 s
timeout: the sum of engine time is 41,605 s, plus 343 fixtures that time out.
This exceeds the 6 h budget.

## Reproduce

`scripts/` contains every script used, in the form that ran. The pipeline:

1. `extract_run.py`: build the per-fixture ledger from a run tree or the
   checkpoint 36 archive.
2. `join.py`, `classify.py`: join the ledgers and classify each fixture.
3. `manifest_diff.py`, `ref_values.py`: check that the inputs are the same.
4. `select_rerun.py`, `rerun_fixtures.py`, `rerun.sh`: the rerun.
5. `neo_sweep.py`, `compare_sweeps.py`: the neospice-only sweeps.
6. `hash_inputs.py`, `assemble.py`: build this directory.

The paths in the scripts point to the session scratch directory. The inputs
are identified by the hashes in `data/input-hashes.json`.
