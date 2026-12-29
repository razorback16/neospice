# Dedicated transient fixtures (task 3.2)

Every deck is an event circuit with a `.tran` (one with `.op` first) and is run with the
instrumented CLI of task 3.1, whose transient records (`set_break`, `clr_break`,
`temp_bkpt`, `perm_bkpt`, `trunc`) are part of the trace. Goldens are in `goldens/`,
produced by `tools/check_trace_build.py --text-goldens` (see below): per deck the trace
and history (`<id>.trace.jsonl.gz`, `<id>.history.jsonl.gz`), the normalized raw
(`<id>.raw`, absent when the run writes none), `<id>.stdout`, `<id>.stderr` and
`<id>.invocation.json` (arguments, exit status, `.spiceinit`, deck hash). All 35 decks
with goldens (25 fixtures, 10 examples) passed the identity check (patched CLI output equals unpatched,
and the unpatched CLI is repeatable).

Default invocation, used for every deck: `ngspice -n -D ngbehavior=psa -b in.cir -r op.raw`
(run in a fresh directory, deck copied to `in.cir`). Each deck states its purpose and
criterion in its header comment. `check_criteria.py` re-checks every criterion below
against the committed goldens (`python3 tran/check_criteria.py -v`); it needs no CLI.

Times are doubles in the trace; times quoted here are rounded. `U` is the unknown value.

## Fixtures

| Deck | Purpose | Criterion and the ngspice 47 outcome read from the golden |
|---|---|---|
| simultaneous_edges | two PULSE sources with identical edges through one `adc_bridge` into `d_and`, `d_xor` and a `d_dff` clock/data pair | reached: `node_eval` of `da` and `db` both change in one pass at one `evt_step` (about 11 ns); exit 0 |
| zero_delay_param | `d_buffer` with `rise_delay=0` (limit `[1e-12 -]`, `d_buffer/ifspec.ifs:45-46`) | not reached: ngspice 47 does not fail. It prints `Value 0 below limit 1e-12 for parameter 'rise_delay' of model 'buf1'.` to stderr, replaces the value by the limit (`xspice/mif/mifmpara.c:78-85`, `v = lower_limit`) and runs the transient; exit 0. The first `abuf` output posts with delay `0x1.19799812dea11p-40` = 1e-12. Only the warning is the golden's front-end behaviour |
| inertial_cancel | 2 ns glitches into an inertial `d_buffer` (`inertial_delay=true`, 10 ns delay) and a plain one | reached: the inertial instance `abi` has four `post_output` records with `src` `schedule` and `splice` true (the pending event replaced); the plain `abp` has none |
| contention | two `d_tristate` drivers (data 1 and 0) and a `d_pullup` on one node, enables at 10 ns and 30 ns, observed through `dac_bridge` | reached: node `bus` goes `1r`, `Uu`, `1s`, then `Us` (both enabled, strong unknown), then resolves to `0s` when the first driver releases; the cycle repeats |
| hysteresis | 0 to 3.3 V triangle, `adc_bridge` `in_low=1.0 in_high=2.3`, into `dac_bridge` with 5 ns ramps | reached: `din` goes `0s`, `Us`, `1s`, `Us`, `0s`, `Us`, `1s`, `Us`, `0s`; 8 `perm_bkpt` `set` records from the `dac_bridge` ramps |
| rejected_steps | diode clamp driven by a 1 ps edge timed 8 ps before an event pass of a `d_buffer`/`dac_bridge` chain | reached for `trunc_reject` and the backup: 15 `trunc_reject` outcomes, and one `backup` whose new time precedes a `post_output` posted in the rejected step (`EVTbackup_output_queue` removes events with posted time above the backup time, `xspice/evt/evtbackup.c:552-555`). Not reached: `nonconv` followed by recovery, see "Unreachable cases" |
| dac_ramp_breaks | `dac_bridge` (8 ns ramps) driven by a pulse train with 4 ns pulses | reached: 101 `perm_bkpt` `set` records and 88 `set_break` `insert` results (and `skip`, `now`, `append`; no `replace`) |
| osc_breakpoints | `d_osc`, control ramp 0 to 1 V at 500.5 ns raising the frequency 1 MHz to 200 MHz, `.tran 40n 900n` | reached: one `temp_bkpt` `set` and one `past_breakpoint` step outcome (a missed transition inside a step, `d_osc/cfunc.mod:158-165`) |
| osc_forced_zero_delay | `d_osc`, control ramp at 100 ns raising the frequency 1 MHz to 200 MHz | reached: `temp_bkpt` `before_accepted` (rc 1), then a `post_output` of `aosc` with delay `0x0p+0` at 107 ns (`d_osc/cfunc.mod:197-204`) |
| ramptime_short | `.options ramptime=20n`, `tstop` 200 ns, d_dff event circuit | reached: `set_break` `insert` at 20 ns before the first `op_begin` (`dctran.c:218-221`); 12 `tran_plan` records have `brk0` at the ramp time |
| ramptime_long | `.options ramptime=500n`, same circuit | reached: `set_break` `append` at 500 ns before the first `op_begin`; the ramp time is never `brk0` |
| feedback_divider | `d_dff` with `Nout` fed to `D`, clock pulse; ring of `d_nand` and two `d_inverter` enabled from an `adc_bridge` | reached: `dq` changes 30 times and ring node `dr3` 204 times; 1808 transient steps of which 877 are event passes (`tran_event`); no analog activity other than sources and bridges |
| ff_ic | `d_dff`, `d_jkff`, `d_srlatch`, `d_dlatch`, `d_tff`, `d_srff` with `ic=0,1,2`, 18 instances | reached: for every instance the `dc_output` records of the transient's initial operating point give out/Nout `0`/`1` (ic=0), `1`/`0` (ic=1), `U`/`U` (ic=2) at step 0. Retained history keeps one entry per node, so the first entry at step 0 survives only where the output never changed afterwards (ic=1 cases) |
| async_set_reset | set and reset rising at 20 ns on `d_dff`, `d_jkff`, `d_dlatch`, `d_srlatch`, `d_tff`, `d_srff` (`ic=2`) | reached: one pass with `ds` and `dr` both `1s` calls the instances in deck order `adff`, `ajk`, `adl`, `asl`, `atf`, `asf`; `d_dff` and `d_dlatch` post `Us` on out and Nout, the others post nothing. An earlier pass sees both inputs in the unknown band (`Us`, `Us`) |
| uic | `.tran 0.2n 80n uic` | reached: first raw point at 2 ps (no time-0 point), 469 points; the trace still has `op_begin` (EVTop runs with UIC); stdout carries the "Operating point simulation skipped" notice |
| tstart | `.tran 0.2n 80n 40n` | reached: first raw point at 40 ns, 233 points; no history entry in (0, tstart) |
| noopalter_delays | `.options noopalter`, inverter chain with 2 ns gate delays | reached: `iter_begin` with `anal` `TRAN` at time 0 (two passes) before the first `tran_event`; `op_alter` exit `noopalter` |
| op_then_tran | `.op` then `.tran` | reached: the trace holds `analysis` `dcop`, `op_begin`, `analysis` `tran`, `op_begin` in that order (two `EVTsetup` runs) |
| tmax_small | `.tran 20n 100n 0 0.5n` | reached: all 284 `tran_plan` deltas are at most 0.5 ns |
| tmax_large | `.tran 20n 100n 0 200n` | reached: 148 `tran_plan` records, largest delta 4.9 ns (bounded by events and breakpoints, not by TMAX), above the 0.5 ns clamp of tmax_small |
| gear_xtrtol | `.options method=gear xtrtol=3` | reached: stdout has `Override trtol to 3 for xspice 'A' devices` |
| bidi_tran | `bidi_bridge` bus with `dir` toggling every 50 ns; external source through 1k on the bus; `d_tristate` driver on the digital side | reached: `analog_call` records of the bridge with `dir` `0s` while the bridge drives the bus (output nonzero) and with `dir` `1s` while it only reads (output 0), plus `dir` `U` calls |
| timestep_too_small | a 30 V, 1 ps pulse across a diode (junction `exp` overflows at every step size) next to event gates | reached: 21 `nonconv`, one `delmin`, one `too_small` step outcome; stderr `doAnalyses: TRAN:  Timestep too small; time = 5.00061e-09, timestep = 1.25e-22: trouble with dcl-instance d1`; exit 1; no raw |
| op_failure | analog loop `y = -sign(x)` through equal resistors (no consistent solution) next to event gates | reached: stderr `Error: Finding the operating point for transient simulation failed` (`dctran.c:242-246`) after dynamic and true gmin stepping and source stepping fail; exit 1; no raw |
| vnam_input | `adc_bridge` whose only analog input is `%vnam v1` (the current of a voltage source, `mifsetup.c:368-377`; the instance makes no branch), into `dac_bridge` | reached: the `analog_call` inputs of `aadc` are i(v1), down to -2 mA, so `d` goes 0 and v(o) spans 0 to 1; exit 0 |

## Unreachable cases

- `nonconv` with recovery (part of `rejected_steps`). ngspice 47 raises the Newton iteration
  limit to at least 100 for every call (`maths/ni/niiter.c:38-39`: `if (maxIter < 100) maxIter = 100;`),
  so `.options itl4` below 100 has no effect (tried itl4 = 1, 2, 3; identical traces). A
  step fails with `nonconv` only when Newton does not settle within 100 iterations. Decks tried:
  diode clamps with 5 to 200 V, 1 ps edges, series resistance 0 to 1 ohm (only `trunc_reject`);
  tanh and piecewise-linear `B` loops (Newton settles, `trunc_reject` only); bang-bang
  `B` loops with an unstable fixed point and a gated loop (`nonconv`, then `delmin` and
  `too_small`, the step never recovers); a source directly across a diode: below about 18.4 V no
  `nonconv`, from 19 V `exp` overflows (`exp(v/vt) > exp(709)`) at every step size, `nonconv`
  then `too_small`. No deck produced `nonconv` followed by an accepted step. `nonconv` is
  recorded in `timestep_too_small` (21 outcomes, each with a `backup`). The 150-deck corpus
  has one such step (`tran_reference/goldens/74ALS642A_02af7764`).
- `zero_delay_param` front-end failure: see its row; ngspice 47 clamps a below-limit
  real parameter and warns.
- `timestep_too_small` and `op_failure` are reached, with analog stages, not with event models
  alone (the event models never produce an analog failure).

## Examples (`examples/`)

Copied unchanged from `$NGSPICE47_ROOT/source/examples/xspice` (file names kept). Goldens as
above, same invocation.

| Deck | Models | Golden |
|---|---|---|
| original-examples/digital_invert.deck | adc_bridge, d_inverter, d_nand, dac_bridge | exit 0, 217 steps |
| original-examples/digital_models1.deck | adc_bridge, d_buffer, d_inverter, d_and, d_nand, d_or, d_nor, d_xor, d_xnor | exit 0, 509 steps |
| original-examples/digital_models.deck | adc_bridge, d_nand | exit 0, 70 steps |
| original-examples/digital_models2.deck | adc_bridge, d_dff, d_jkff, d_tff, d_srff (`d_tff` and `d_srff` are committed) | exit 0, 721 steps |
| original-examples/hybrid_models1_transient.deck | adc_bridge, d_osc, dac_bridge | exit 0, 136 steps |
| original-examples/hybrid_models1_dc.deck | the same, `.op` | exit 0, no transient |
| original-examples/mixed_io_size.deck | adc_bridge, d_nand, d_inverter, dac_bridge, analog `summer` | exit 0, 207 steps |
| original-examples/mixed_ref.deck | adc_bridge, d_inverter, analog `gain` | exit 0, 107 steps |
| original-examples/bad_io_type.deck | dac_bridge, analog `gain` | error parity: exit 1, `Port type d is invalid`, `Error: circuit not parsed.`, no trace |
| pwm-osc/fmcw-dosc_short_tran.cir | d_osc (two), d_and, RC filter | `fmcw-dosc_short.cir` (below) without its `.control` block, so neospice, which has no control-script interpreter, runs it: the plain `.tran 10u 40m` card is the analysis, and batch mode with `-r` saves every node voltage and branch current, the vectors the `.control` run saved. CRLF line ends kept. Exit 0, 4336 steps. The raw file is byte-identical to the `.control` run's, and the trace equals the first of that run's two `tran` analyses up to the `history` record, except the nodes' `save` flags: batch mode with `-r` calls `EVTdiscard` (D5 of the phase 3 plan), so the `history` record keeps the last entry per node |
| pwm-osc/fmcw-dosc_short.cir | d_osc (two), d_and, RC filter | no golden. Copy of `pwm-osc/fmcw-dosc.cir` with `.tran 10u 1` replaced by `.tran 10u 40m` (CRLF line ends kept). Its `.control` block (`run`, `rusage`, `plot`, `linearize`, `fft`, `let`, `meas`) is not supported by neospice, so the deck stops with a front-end error. Under ngspice 47 the trace has two `tran` analyses (8672 steps). `fmcw-dosc_short_tran.cir` is the runnable equivalent. The original `fmcw-dosc.cir` is not run: its trace has 7.7 million records |

`mixed_io_size`, `mixed_ref` and `bad_io_type` also use the analog code models `summer` and `gain`. neospice builds them as MIF devices (`src/devices/xspice_analog`). `digital_models1`, `digital_models2` and the `hybrid_models1` decks use the nested-parenthesis `PWL( (t v) ... )` form.

### Phase 6 examples (`examples/`, deck list `examples/decks.ndjson`)

The decks that became runnable with the phase 6 models. Copied from
`$NGSPICE47_ROOT/source/examples/xspice`; a deck with a `.control` block is not run by neospice, so
its `_tran` variant replaces the block by the `.tran` card the block ran (the `fmcw-dosc_short_tran`
pattern); the original is not added. Data files and included files sit beside the decks (deck-list
`data_files`; `test/d_source-stimulus3.txt` keeps its relative path). Invocation as above; a deck
whose run needs more than 0.25 s of CPU would print the timer-driven `Reference value :` progress
line in ngspice's stdout and not be repeatable, so the `_tran` stop times are cut until the traced
run is short (about 150 000 trace records at most). Each deck with event nodes has an `eprint` list.
Goldens in `tran/goldens`. The two pll examples keep their decks and goldens but are listed in
`examples/excluded.ndjson` instead (see "Excluded from the plan's list"):
`tools/compare_transient_reference.py` does not run a deck named there.

| Deck | Models | Analysis | Source and changes |
|---|---|---|---|
| digital_models3.deck | adc_bridge, d_dlatch, d_srlatch, d_fdiv | `.tran .01s 8s` | `original-examples/digital_models3.deck`, unchanged |
| digital_models4.deck | adc_bridge, d_ram | `.tran .01s 8s` | `original-examples/digital_models4.deck`, unchanged. `d_ram` with `ic=0`, no file input (the `d_state` block is commented out in the deck) |
| io_types.deck | adc_bridge, d_nand, d_to_real, real_gain, real_to_v, analog `gain` | `.tran 1e-6 1e-4` | `original-examples/io_types.deck`, unchanged. Real nodes `real_node1`, `real_node2` |
| user_defined_nodes.deck | adc_bridge, d_nand, d_to_real, real_gain, real_to_v | `.tran 1e-6 1e-4` | `original-examples/user_defined_nodes.deck`, unchanged |
| delta-sigma-1_tran.cir | adc_bridge, d_buffer, d_fdiv, d_and, d_dff, dac_bridge, analog `gain` | `.tran 0.1u 20u` | `delta-sigma/delta-sigma-1.cir`; the control block ran `tran 0.1u 2m`. Includes `mod1-ct.cir`, `count-latch-dac.cir`. `.options interp` of the original is removed (a comment line in its place): with it, ngspice 47 writes a binary raw whose rows do not match its header, a proven defect (`docs/source-compatibility.md`, "Results differ: proven ngspice 47 defects, not copied") |
| pwm-sin_tran.cir | dac_bridge, d_pwm | `.tran 0.5u 500u uic` | `pwm-osc/pwm-sin.cir`; the control block ran `tran 0.5u 20m uic` |
| mult4bit_tran.cir | adc_bridge, dac_bridge, d_lut, d_genlut | `.tran 50us 1625us 25us` | `d_lut/mult4bit.spi`; the control block ran `tran 50us 12825us 25us`. The shortened run covers a = 0..15 and b = 0..1 |
| d_source_tran.cir | d_source (three instances, one with `./test/` path) | `.tran 100ps 30ns` | `d_source/d_source.cir`, control block replaced. Data: `d_source-stimulus.txt`, `d_source-stimulus2.txt`, `test/d_source-stimulus3.txt`. No analog node: the raw has the time vector only |
| PWMexample_tran.cir | d_source, dac_bridge | `.tran 1us 5m` | `d_source/PWMexample.net`; the control block ran `tran 1us 50m`. Data: `pwmexample_data.text` |
| state-machine_tran.cir | d_state, d_osc, d_pullup, d_pulldown, dac_bridge | `.tran 1us 10ms` | `state/state-machine.cir`, control block replaced. Data: `state.in` |

### Excluded from the plan's list

| Deck | Reason |
|---|---|
| various/ro_nand_digi.cir | the only analysis is `tran` inside `.control` (no `.tran` card) |
| pll/test-f-p-det.cir | `tran` only inside `.control`; also `.include`s `f-p-det-d-sub.cir` and `loop-filter-2.cir` (file input) |
| pll/test_vco.cir | `tran` only inside `.control`; `.include vco_sub_new.cir` |
| delta-sigma/count-latch-dac.cir | subcircuit definitions only; no circuit instance and no analysis |
| delta-sigma/mod1-ct.cir | one `.subckt mod1` only; no circuit instance and no analysis |
| pll-xspice-fstep_tran.cir (from `pll/pll-xspice-fstep.cir`) | deck and goldens kept, not gated (`examples/excluded.ndjson`): neospice stops at parse. In `ngbehavior=psa` ngspice 47 rewrites the level 8 models `n1` and `p1` as `level=14 version=4.5.0` (`frontend/inpcompat.c:757-807`), and neospice reports `model 'n1' VERSION=4.5.0 selects BSIM4v5 in ngspice 47, which neospice does not implement`. An analog model gap, fixed on `main`, not on this branch. Models: adc_bridge, d_inverter, d_osc, d_fdiv, d_and, d_dff, dac_bridge, BSIM4 transistors; `.tran 10n 0.5u 0 1n uic`, the first 0.5 us of the control block's 45 us run (two `alter`/`resume` frequency steps). Includes `vco_sub_new.cir`, `f-p-det-d-sub.cir`, `loop-filter-2.cir` |
| shared-pll-xspice_tran.cir (from `pll/shared-pll-xspice.cir`) | the same: deck and goldens kept, not gated, same parse stop. The original has no analysis; the card is that of `pll-xspice-fstep_tran` |

### Other `examples/xspice` decks

The rest of the directory, classified by the models each deck uses. Decks with no event
model (`original-examples/analog_models*`, `arbitrary_phase`, `bad_io`, `bad_name`, `bad_param*`,
`diffpair`, `dot_model_ref`, `initial_conditions`, `io_ordering`, `long_names`, `mixed_case`,
`param_defaults`, `param_types`, `parsing`, `polarity`, `rca3040`, `rtlinv`, `schmitt`, `spice3`,
`suffixes`, `supply_ramping`, `xspice`, `mosamp2`, `mosmem`; `delay/`, `noise/`, `table/`,
`transmission_lines/`; the other `various/` decks) are analog-only and outside the mixed-signal
transient scope.

| Deck | Models | Status |
|---|---|---|
| original-examples/mixed_mode.deck | adc_bridge, d_nand, d_dff, d_to_real, real_gain, real_delay, real_to_v, analog `limit` | excluded: the analog code model `limit` is not supported |
| various/xspice_c3.cir | adc_bridge, d_nand, d_dff, d_to_real, real_gain, real_delay, real_to_v, analog `limit` | excluded: `limit`; it also has a `.control` block |
| pll/f-p-det-d-sub.cir, pll/loop-filter*.cir, pll/vco_sub*.cir | d_and, d_dff, d_osc, bridges | subcircuit/include files, no analysis |
| delta-sigma/counter-test.cir, mod1-ct-test.cir | adc_bridge | control-only analysis, include the subcircuit files |
| d_process/*.cir | d_osc, d_and, d_process | excluded: `d_process` (external program); covered by `tests/unit/test_external_code.cpp` |
| ghdl/, icarus_verilog/, verilator/ | d_cosim | excluded: `d_cosim` needs the HDL tools; covered by `tests/unit/test_external_code.cpp` |
| filesource/ | analog `filesource` | excluded: file input, analog only |
| see/ | analog `seegen` model | excluded: analog code model, outside this phase |

## Regenerating the goldens

```
python3 tools/check_trace_build.py --deck-list <deck-list.jsonl> \
  --reference-cli third_party/ngspice47-reference/cli/bin/ngspice \
  --trace-cli third_party/ngspice47-trace/cli/bin/ngspice \
  --work <scratch> --traces tests/circuits/mixed_signal/tran/goldens \
  --text-goldens tests/circuits/mixed_signal/tran/goldens
```

A deck-list line is `{"id": <file stem>, "deck": <absolute path>}` for every `tran/*.cir` and
every file in `tran/examples/`.
