# `d_fdiv`, `d_lut`, `d_genlut`, `d_pwm` fixtures (task 6.8)

Decks for the model-level tests in `tests/unit/test_event_models_lut_pwm.cpp`. The decks are written by
`generate_decks.py` (fixed seeds; run it after editing). Goldens in `goldens/` come from
`tools/check_trace_build.py --deck-list decks.ndjson --text-goldens` (default invocation
`-n -D ngbehavior=psa -b in.cir -r op.raw`): per deck the trace, history, raw, stdout, stderr and
invocation, and, for every deck with an `eprint` list in `decks.ndjson`, the `eprint` stdout, stderr and
invocation. All 11 decks passed the identity gate.

| Deck | Model | Covers |
|---|---|---|
| d_fdiv_op | `d_fdiv` | `.op` (`cfunc.mod:186-201`): `div_factor` 1 with `i_count` 0 (output left unset), `i_count` equal to and above `div_factor` (zero equivalent), `i_count` inside and past `high_cycles`, `high_cycles` above `div_factor` |
| d_fdiv_tran | `d_fdiv` | `div_factor` 1 to 5, `high_cycles` below, at and above it, `i_count` 0 and `div_factor`-1, own rise and fall delays; a clock through the adc unknown band (an edge into ONE from UNKNOWN counts) and a three-level clock |
| d_lut_op | `d_lut` | `.op`: 1, 2, 3 and 8 inputs, a string shorter and longer than 2^n (the rest UNKNOWN, extra ignored), entries other than `0`/`1` (UNKNOWN), an input in the adc unknown band |
| d_lut_tran | `d_lut` | 1 to 4 and 8 input tables under three-level random stimulus, rise and fall delays, output going to and from UNKNOWN |
| d_genlut_op | `d_genlut` | `.op`: 1x1, 2x2, 3x3 tables, `z` entries (high impedance) and other entries (undetermined), a short table (second output undetermined), a long table, an unknown input |
| d_genlut_tran | `d_genlut` | `rise_delay`, `fall_delay`, `input_delay`, `input_load` vectors shorter than, equal to and longer than the port counts and absent (default 1e-9 delays), outputs that change in state, only in strength, or not at all |
| d_pwm_op | `d_pwm` | `.op`: `init_phase` -180, -90, 0, 90, 359, the default table (its duty cycles 0 and 1 give two messages per instance), a three-point table, a clamped duty cycle |
| d_pwm_tran | `d_pwm` | a control ramp across and beyond the table (slope continuation, duty clamped to 0.01..0.99), control steps that make the next transition due early (missed transitions: `temp_bkpt` records), `init_phase` -90 and -180, a constant control |
| d_pwm_bad_table | `d_pwm` | INIT messages: "Badly-formed control table" (non-increasing and size mismatch, the instance never drives its output), duty cycles 0 and 1 replaced by 0.01 and 0.99 |
| d_pwm_order | `d_pwm` | load order of the hybrids: cards in the reverse of slot order, golden `analog_call` order adc_bridge, dac_bridge, bidi_bridge, d_osc, d_pwm, each type's instances in reverse card order |
| d_pwm_ac | `d_pwm` | `.ac dec 5 1k 10meg` with the control input driven (no `AC_GAIN` entry, design D5) |

## Load slot of `d_pwm`

`d_pwm_order`'s golden gives `analog_call` order a7, a8 (adc_bridge, slot 77), a6 (dac_bridge, 78),
a5 (bidi_bridge, 79), a4, a3 (d_osc, 94), a2, a1 (d_pwm). The cards are in the reverse order, so the
order is the DEVices load order: `d_pwm` loads after `d_osc`. `modpath.lst` puts `d_pwm` at line 22
and `d_osc` at line 18, bidi_bridge at line 3; neospice's slots 79, 94 and 98 differ by the same
amounts (`src/core/circuit.cpp`). `EventModelsLutPwm.PwmSlotFromGoldenOrder` checks the golden order and
`EventModelsLutPwm.PwmLoadOrder` replays the whole deck, so slot 98 is confirmed.

## Checks

- Unit tests: `EventModelsLutPwm.*` (kernel replay of the six transient goldens, `.op` runs of the four
  `.op` goldens against the history, raw and message goldens).
- End to end: `tools/compare_transient_reference.py --cli build/neospice --dir
  tests/circuits/mixed_signal/models/lut_pwm`. The ten `.op` and `.tran` decks are `exact_match`
  (analog `ok`, 0 ULP) once the `eprint` goldens are left out; with them each is a `mismatch` with
  reason `eprint`, because neospice has no `--eprint` before task 6.12.
- AC is checked at the phase gate: `d_pwm_ac` has goldens only, since neospice runs event AC after
  wave 4 (it currently stops with an error).

## Regenerating

```
python3 generate_decks.py
python3 tools/check_trace_build.py \
  --reference-cli third_party/ngspice47-reference/cli/bin/ngspice \
  --trace-cli third_party/ngspice47-trace/cli/bin/ngspice \
  --work <scratch> --traces tests/circuits/mixed_signal/models/lut_pwm/goldens \
  --text-goldens tests/circuits/mixed_signal/models/lut_pwm/goldens \
  --deck-list tests/circuits/mixed_signal/models/lut_pwm/decks.ndjson
```
