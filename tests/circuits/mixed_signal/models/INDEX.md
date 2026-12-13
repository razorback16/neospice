# Code-model fixtures (task 2.7)

Decks written for the model-level replay tests (`tests/unit/test_event_models_*.cpp`,
`tests/framework/model_replay.{hpp,cpp}`) where the corpus has no ngspice 47 golden for
a branch of a translated model. Goldens are in `goldens/`, produced by
`tools/check_trace_build.py --text-goldens` as for the DC fixtures (identity check passed,
default invocation `ngspice -n -D ngbehavior=psa -b in.cir -r op.raw`).

| Deck | Purpose |
|---|---|
| open_e_basic | `d_open_e` (the corpus has no transient golden of it), plain and with `inertial_delay=true`, with `d_pulldown` and `d_pullup` on its output nodes |
| inertial_gates | `inertial_delay=true` on `d_buffer`, `d_inverter`, `d_and`, `d_nand`, `d_or`, `d_nor`, `d_xor`, `d_xnor`, `d_open_c`, `d_open_e` and five `d_tristate` instances; slow and fast pulse edges through the adc bridge's unknown band reach the normal, third-value and reverted inertial cases and the tristate state/strength combinations |
| seq_random | `d_dff`, `d_jkff`, `d_dlatch`, `d_srlatch` with distinct delays, NULL ports, inverted inputs and all three `ic` values under random pulse trains |
| inertial_random | `inertial_delay=true` on every gate model, `d_open_c`, `d_open_e` and `d_tristate` under random pulse trains |
| seq_unknown | the four sequential models under random three-level (0, 5, 2.5 V) stimulus so J, K, data, clock, enable, set and reset also sit in the adc unknown band; four instances of each model tie set and reset to one net (they change together), two instances per model start with set high and reset unknown (`ic=2`) and then raise reset (and the mirror image), and two `d_dlatch` instances run a set pulse, a data rise, a reset pulse and a data fall with the enable high |
| tff_srff_unknown | `d_tff` and `d_srff` under random three-level (0, 5, 2.5 V) stimulus (toggle, S, R, clock, set and reset also in the adc unknown band), distinct delays, NULL ports, inverted inputs and all three `ic` values; four instances of each model tie set and reset to one net, and two per model start with set high and reset unknown (`ic=2`) and then raise reset (and the mirror image) |
| tff_srff_directed | `d_tff` and `d_srff` under one scripted 10 ns step sequence (`TSR_SCRIPT` in `generate_coverage_decks.py`): every S/R pair and toggle value on a clock edge, the clock going unknown and back, set and reset changes with the other line low, high and unknown, the clock blocked by set, data changes alone, tied set and reset with an unknown output; `ic` 0, 1 and 2, NULL set and reset, and every instance also with `out` NULL and with `Nout` NULL. `sset` and `srst` go through an adc_bridge with `in_low = in_high` (no unknown band): a 0/5 V ramp through the 1.5..3.5 V band makes a falling set or reset read U first, so only these nets reach the set and reset releases that find the output still unknown |
| inertial_unknown | `d_and` and `d_nand` (2 to 4 inputs) and `d_tristate` with `inertial_delay=true` under fast three-level pulse trains (gaps shorter than the 1.5n..8n delays) |
| d_osc_basic | `d_osc` at a constant 0.5 V control with the default table: the defaults, `init_phase` 0, 90, -90 and 359, `duty_cycle` 0.1 and 0.9, and `init_phase=90 duty_cycle=0.75`, whose hypothetical previous transition falls on time 0, so the first event call takes the forced path (`cm_analog_set_temp_bkpt` before the last accepted time, output at once); the d_osc cards precede the adc and dac bridge cards, and the golden's load order is adc, dac, d_osc (DEVices slots 77, 78, 94) |
| d_osc_table | `d_osc` with a three-point table under a -1..3 V control ramp (control below and above the table: `get_period` slope continuation on both sides), the same table on a current input (`%i`), and two step-controlled instances whose transition is missed when the frequency rises a hundredfold |
| d_osc_forced | `d_osc` under a triangle control with 1 us steps: a missed transition with the first temporary breakpoint set (`temp_bkpt` `set`, then a `past_breakpoint` step), the first request before the last accepted time and the second at (T(1) + when) / 2 set, and the forced output with delay 0 |
| d_osc_bad_table | `d_osc` INIT messages: a non-increasing `cntl_array` and a size mismatch ("Badly-formed control table"; the instance never drives its output) and a zero frequency ("Error: frequency 0 is not positive, value replaced by 1e-16.") |
| d_osc_op | `.op` of `hybrid_models1_dc.deck` (`examples/xspice/original-examples`) with three more `d_osc` instances (only the `init_phase=359` output is driven at the operating point, to `0s`; the others are not changed and stay `0u`); matched by `EventModelsOsc.OpDeckMatchesNgspice47` and, through `tools/compare_digital_reference.py`'s `classify`, with status `exact_match` |


## Regenerating the goldens

```
python3 tools/check_trace_build.py \
  --reference-cli third_party/ngspice47-reference/cli/bin/ngspice \
  --trace-cli third_party/ngspice47-trace/cli/bin/ngspice \
  --work <scratch> --traces tests/circuits/mixed_signal/models/goldens \
  --text-goldens tests/circuits/mixed_signal/models/goldens \
  tests/circuits/mixed_signal/models/open_e_basic.cir \
  tests/circuits/mixed_signal/models/inertial_gates.cir \
  tests/circuits/mixed_signal/models/seq_random.cir \
  tests/circuits/mixed_signal/models/inertial_random.cir \
  tests/circuits/mixed_signal/models/seq_unknown.cir \
  tests/circuits/mixed_signal/models/inertial_unknown.cir \
  tests/circuits/mixed_signal/models/tff_srff_unknown.cir \
  tests/circuits/mixed_signal/models/tff_srff_directed.cir \
  tests/circuits/mixed_signal/models/d_osc_basic.cir \
  tests/circuits/mixed_signal/models/d_osc_table.cir \
  tests/circuits/mixed_signal/models/d_osc_forced.cir \
  tests/circuits/mixed_signal/models/d_osc_bad_table.cir \
  tests/circuits/mixed_signal/models/d_osc_op.cir
```

## Branches without a golden

gcov over the model replays (all `EventModels*` tests) leaves only branches of the
translated code that the ngspice 47 code cannot reach either, so no deck can cover them.

- `d_osc` (`EventModelsOsc` replays of the five `d_osc_*` goldens and `tran/osc_*`): every
  line but one and every branch but two (and the exception edges) are covered. The clamp
  `OUTPUT_DELAY < 0` (`d_osc.cpp` 246-247, `cfunc.mod` 202-203) is unreachable: with
  `TIME >= when` the forced path sets `when = TIME` (delay 0), otherwise `when > TIME`.
  The forced path with both temporary breakpoints refused (`d_osc.cpp` 227, `cfunc.mod`
  184-187) is not reached: the second request `(T(1) + when) / 2` lies after `T(1)` and
  not after `TIME`, so `cm.c:427-438` refuses it only when `when` is within
  `2 * CKTminBreak` of `T(1)` or the midpoint within `CKTminBreak` of a breakpoint or
  of `CKTtime`.

- `d_tff` and `d_srff`: every line is covered by `tff_srff_unknown` and
  `tff_srff_directed`; the only branches never taken are the implicit
  out-of-range exits of the `switch` statements on a `Digital_State_t` (no
  fourth value exists) and the exception edges.
- `d_dlatch`, data-change case with the enable high and the output equal to the new data
  (`cfunc.mod` lines 649-658, `d_dlatch.cpp` 487-492). With the enable high and neither
  set nor reset high, every path that leaves the latch in that condition stores the data
  as the output (set release at 372-396, reset release at 500-525, enable rise at 578-607, the
  DC initialisation at 289-300). An exhaustive search over the 165 reachable
  (data, enable, set, reset, output) states and all 81 input combinations never reaches the
  branch.
- `d_tristate` ordering cases (`d_tristate.cpp` 263-264, 278, 281-294, 336-341; `cfunc.mod`
  341-342, 359-373 and 414-420). The channel
  with the earlier `when` is `ctl1` (lines 202-210, computed before the channels are
  updated). A channel is `Idle` or `Normal` only when its `when` is not after `TIME`
  (lines 215 and 238) and `Same`, `Revert` or `Both` only when it is after `TIME` (lines
  224 and 249), so a pending channel is never earlier than an `Idle` or `Normal` one.
  `Same` with `Idle`, `Normal` or `Same` also fails the entry condition (line 170: at
  least one channel changes). Hence `ctl1` is never `Same` with `ctl2` other than
  `Revert` or `Both`, and never `Revert` or `Both` with `ctl2` `Idle` or `Normal`.

## Generators

`seq_unknown.cir` (kind `seq`), `inertial_unknown.cir` (`ine`),
`tff_srff_unknown.cir` (`tsr`) and `tff_srff_directed.cir` (`tsrd`) come from
`generate_coverage_decks.py <kind> <seed> <outdir>` (the seed is in each deck's
header); it also writes the replay test entries (`<kind>.cpp.txt`). `d_dlatch_reachability.py` is the
brute-force search behind the d_dlatch unreachable-branch claim above.
