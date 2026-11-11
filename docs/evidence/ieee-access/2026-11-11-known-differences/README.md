# Known-difference probes at the evidence tag

Status: **measured on 2026-11-11 at `ieee-access-evidence-2026-11-11`
(`cf883ba`)** with the neospice build of the corpus run and the
checksum-pinned ngspice 47 CLI.

## What this is

The corpus runs only `.op` on vendor libraries. The probes cover the inputs it
does not reach: card forms, options, ngbehavior modes and analysis outputs
where neospice and ngspice 47 could differ. Each probe is one small deck in
[`tools/known_differences/decks/`](../../../../tools/known_differences/README.md).
`tools/known_differences/run_probes.py` runs both simulators on it and
classifies the outcome.

## Results

104 probes:

| Class | Meaning | Probes |
|---|---|---:|
| FIXED | Both run, and every listed signal agrees to 1e-6 relative | 56 |
| BOTH_REJECT | Both reject the deck | 14 |
| LENIENT | 47 rejects the deck, neospice runs it | 21 |
| NEO_FAILS | 47 runs the deck, neospice stops with an error that names the feature | 10 |
| 47_DEFECT | The results differ, and the probe cites a proven 47 defect | 3 |
| SILENT | Both run, a signal differs, and no defect is cited | **0** |

- **No probe differs silently.** Every difference is either an explicit
  neospice refusal (NEO_FAILS), an input 47 rejects (LENIENT) or a proven 47
  defect.
- The three 47 defects: `.ac` of a VSWITCH in-band divider (`vswitch-ac`),
  the PULSE corners a second `.tran` misses (`two-tran-breakpoints`), and a
  behavioural capacitor `{expr}` with `m=` (`cap-m-lowered`). Each cites the 47
  source lines. Whether neospice keeps its own result for these three is an
  author decision that is still open; until it is made, these are three
  differences, and "0 silent" depends on that classification.
- The ten refusals: `.control` blocks, TRNOISE and TRRANDOM sources, the
  LTspice `E ... table=(...)` form, L and LTRA with a TEMPER expression,
  HiSIM_HV `VERSION=1.2`, a B source using `hertz` in `.ac`, `.sens`, and
  `.param external=` used as a value.
- Every probe that is not FIXED or BOTH_REJECT is listed, with the reason, in
  [Known differences from ngspice 47](../../../source-compatibility.md#known-differences-from-ngspice-47).

## Reproduce

```sh
python3 tools/known_differences/run_probes.py \
  --neospice build/neospice \
  --ngspice third_party/ngspice47-reference/cli/bin/ngspice \
  --output OUT_DIR
```

## Files

- `results.json`: one entry per probe (id, mode, deck, both exit codes and
  messages, the compared signals, class).
