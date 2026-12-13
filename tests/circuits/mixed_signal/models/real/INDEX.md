# Real-node model fixtures (phase 6 task 6.9)

`d_to_real`, `real_gain`, `real_delay` and `real_to_v` (icm/xtraevt), plus the
bridging cases of plan decision D8. Deck list: `decks.ndjson`. Goldens in
`goldens/` from `tools/check_trace_build.py --deck-list decks.ndjson
--traces goldens --text-goldens goldens` (cold trace, history, raw, stdout,
stderr, invocation; `warm` variants for the `.dc` decks; `eprint` stdout for
every deck whose nodes are event nodes). All decks passed the identity gate.

Checked by `tools/compare_transient_reference.py --dir
tests/circuits/mixed_signal/models/real` (`.op`, `.tran`). The `.dc` and AC
decks are checked at the phase gate (event `.dc` and AC run after wave 4), and
so are the `eprint` texts (`--eprint` comes with task 6.12). Real values are
hex doubles in the trace and history records.

| Deck | Analysis | Behaviour covered |
|---|---|---|
| `d_to_real_op`, `d_to_real_unknown_op` | `.op` | null enable; ZERO/ONE/UNKNOWN (`(zero+one)/2`) |
| `d_to_real_dc` | `.dc` | enable from a second adc_bridge; all three states |
| `d_to_real_tran`, `d_to_real_one_zero_tran` | `.tran` | `OUTPUT_DELAY` only for `TIME > 0`; enable falling; high initial input |
| `real_gain_op`, `real_gain_dc` | `.op`, `.dc` | DC branch outputs `ic`; INIT queues at `delay` |
| `real_gain_tran` | `.tran` | offsets, gain, output delay |
| `real_delay_op`, `real_delay_dc`, `real_delay_tran` | `.op`, `.dc`, `.tran` | no output outside transient; output on a clock rise to ONE only |
| `real_to_v_op`, `real_to_v_dc` | `.op`, `.dc` | `in * gain` at TIME 0 |
| `real_to_v_tran` | `.tran` | ramp over `transition_time`, gain 1 (exact match) |
| `real_to_v_gain_tran` | `.tran` | ramp with gain 2: reference defect `real_to_v_gain` (see below) |
| `real_to_v_ramp_gain_tran` | `.tran` | evidence deck for the ramp formula: reference defect `real_to_v_gain` (see below) |
| `real_to_v_ac` | AC | the hybrid in AC (no `ac_gain`) |
| `real_to_v_order_tran` | `.tran` | real_to_v declared first, called last: slot 125 against adc_bridge 77, dac_bridge 78, d_osc 94 |
| `real_sum_tran` | `.tran` | a real node with two drivers: resolve sums |
| `real_bridge_var` | `.tran` | mixed real node with `auto_bridge_real_out` (`.spiceinit`, args without `-n`) |
| `real_bridge_fail` | `.tran` | no variable: `Can not insert bridge for mixed-type node r` (failure parity) |
| `io_types_tran`, `user_defined_nodes_tran` | `.tran` | the ngspice example decks (unchanged: both already carry a `.tran` card) |

Notes read from the goldens:

- Slot 125: in `real_to_v_order_tran` the `analog_call` sequence of the golden
  is `a1` (adc_bridge), `a4` (dac_bridge), `a3` (d_osc), `a0` (real_to_v),
  every iteration; neospice's trace has the same 2264 calls (name, instance,
  mode, time) in the same order.
- The `auto_bridge_real_*` list value contains spaces, which
  `compare_digital_reference.neospice_command` cannot pass on as `--set`
  (its pattern takes `\S+`); `real_bridge_var` is therefore covered by the
  unit test `RealBridge.MixedRealNodeWithVariableRuns` and by its golden.
- A real node's list is `auto_bridge_real_out` for a node driven by an event
  output (the `d_to_real` output); `auto_bridge_real_in` is for a node read by
  an event input.
- `real_to_v` ramp formula (`real_to_v/cfunc.mod:47-48`): `gain` multiplies
  only the interpolation term, a proven ngspice 47 defect that neospice does
  not copy ([evidence](../../../../../docs/evidence/mixed-signal/phase6-defects/README.md),
  item 6; minimal deck `analyses/defects/rtv_gain_const`). After every
  accepted step but the first, ngspice 47 calls each hybrid with an EVENT call
  (`dctran.c:801-814`, `evtcall_hybrids.c:78-79`; `real_to_v` is not
  irreversible, `evtload.c:148-155`), and the EVENT branch restarts the ramp
  with `v[0] = v[1] = in`. In `real_to_v_ramp_gain_tran` and
  `real_to_v_gain_tran` the input is 1.0 with `gain=2`: ngspice 47's output is
  2.0 at the first accepted points (1 ns, 2 ns) and 1.0 from the analog call
  at 4 ns on (`analog_call` of `a3`, `out` field). neospice multiplies the
  whole ramp value by `gain` and gives 2.0. Both decks compare as
  `reference_defect`, reason `real_to_v_gain`: the events are exact and the
  traces' `analog_call` records differ only in the outputs of `a3`, each
  replayed bit for bit with its program's formula (836 and 845 differing
  calls). `real_to_v_tran` (gain 1), `real_to_v_ac` (TIME 0 in AC) and the
  example decks (default gain 1) are not affected.
