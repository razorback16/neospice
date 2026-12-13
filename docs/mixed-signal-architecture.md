# Digital and Mixed-Signal Simulation Architecture

neospice runs circuits that contain XSPICE digital and real-valued code models
and PSpice `U` digital primitives in `.op`, `.dc`, AC, noise, transient, `.tf`
and `.sens` analyses. The behaviour is that of
ngspice 47, the sole reference: the same typed event values, the same
same-time order, the same event times, and analog waveforms within the
comparison tolerances. Source references below are relative to the pinned
ngspice 47 source (`third_party/ngspice47-reference/source/src`) unless they
start with `neo:` (this repository). [Capabilities](capabilities.md) lists what
is supported and refused.

```text
 Front ends       PSpice U translation              XSPICE A cards
                                  \                  /
 Elaboration      hierarchical A-port expansion, event nodes, auto-bridges
                                          |
 Event kernel     node types, per-driver values, output and instance
                  worklists, to_call, history, backup, accept
                                          |
 Model interface  one instance per model: event side + analog adapter
                                          |
 Analysis drivers EventOp | OPtran | transient | DC sweep | AC/noise OP
                                          |
 Output           EventResult (typed, per analysis) + analog results
```

A circuit takes this path only when its elaborated form has a reachable event
instance. A deck without one, including a deck that defines digital
subcircuits but never instantiates them, or one that uses only the analog
A-card models (`gain` and `summer` on the MIF adapter, `pwl` and `xfer`
lowered to analog devices), takes the analog path.

## Event kernel (`neo:src/event/`)

All kernel state belongs to one simulation run; the kernel has no global or
static state, so sweep workers can share a prepared netlist.

- **Node types.** Digital nodes carry a state (0, 1, U) and a strength (s, r,
  z, u). A node starts as `0u`. Resolution folds the drivers left to right
  through the 12x12 table in driver order (`xspice/idn/idndig.c:69-76,168-183`).
  Real nodes carry a double and int nodes an integer; both resolve by
  summing the drivers (`xspice/icm/xtraevt/real/udnfunc.c:103-108`,
  `int/udnfunc.c`). A real node that an analog card also uses gets the
  bridge that the `auto_bridge_real_*` variables name, and without one stops
  with 47's `Can not insert bridge for mixed-type node`, as in
  `evtcheck_nodes.c`. No ngspice 47 code model has an int port, and the
  parser rejects one with 47's message.
- **Per-driver values.** Each driver's value is stored apart from the resolved
  node value, because rollback restores both
  (`xspice/evt/evtnode_copy.c:141-157`).
- **Worklists.** The kernel keeps ngspice 47's separate ordered lists and does
  not sort events globally: a time-sorted event list per output and a
  `pending_index` list of outputs in the order their queues became pending
  (`xspice/evt/evtqueue.c:144-155`); a wake-up list per instance with its own
  pending list (`evtqueue.c:239-249`). Dequeue handles outputs first, then
  instance wake-ups (`evtdeque.c`); `to_call` takes wake-ups first, then node
  fan-out in the order the changed nodes were found (`evtiter.c:150-180`).
  Posting an event removes the pending events on that output at or after the
  new time.
- **Iteration.** `iterate()` reproduces EVTiter, with the per-call limit
  `maxevtiter` (default: number of outputs plus one). `maxopalter` defaults to
  the number of hybrid output ports plus one (`xspice/evt/evtinit.c:153-171,359-365`).
- **Rollback and accept.** `backup(t)` reproduces EVTbackup and `accept(t)`
  EVTaccept. Event times are compared exactly as doubles. The backup time uses
  the operation order of `spicelib/analysis/dctran.c:918-934`.
- **History.** Every node evaluation in transient appends an entry, even
  without a value change. Retention follows UIC, TSTART and the save flag
  (`evtiter.c:233-243`, `evtaccept.c:213-235`).

## Model interface

One model instance has an event side and, for hybrids, an analog adapter.

- The call context reproduces MIF: ANALOG and EVENT call types, an INIT flag,
  the internal STEP_PENDING mode that `EVTcall_hybrids` uses
  (`xspice/evt/evtcall_hybrids.c:78-80`), analysis type and initialization
  mode, `TIME` and `T(i)`, persistent instance variables, and separate analog
  and event state with the event-state-block rules of `xspice/cm/cmevt.c` and
  `evtload.c`.
- A wake-up request is rejected before the current event step, or at it during
  an EVENT call; an ANALOG call may request the current step
  (`xspice/cm/cmevt.c:243-255`).
- `MifAnalogLoad` reproduces `MIFload` for hybrids (`xspice/mif/mifload.c`):
  inputs from the last solution, the nominal call, the auto-partial
  perturbation pass, state copies, convergence limiting, branch and rhs
  stamping. A hybrid keeps its analog state in the circuit's state vectors
  through `Device::state_vars()`.
- Each code model is translated from its `cfunc.mod` and `ifspec.ifs`, keeping
  statement order and floating-point expressions; parameter defaults, limits
  and port rules come from the interface tables.

Models: 34 event models. Hybrids `adc_bridge`, `dac_bridge`, `bidi_bridge`,
`d_pwm` and `real_to_v`; combinational `d_buffer`, `d_inverter`, `d_and`,
`d_nand`, `d_or`, `d_nor`, `d_xor`, `d_xnor`; `d_tristate`, `d_pullup`,
`d_pulldown`, `d_open_c`, `d_open_e`; sequential `d_dff`, `d_jkff`, `d_tff`,
`d_srff`, `d_dlatch`, `d_srlatch`; the oscillators `d_osc` and `d_pwm` (they
set breakpoints); the table models `d_lut`, `d_genlut`, `d_fdiv`; the
file-backed `d_source`, `d_state` and `d_ram`; and the real-valued
`d_to_real`, `real_delay`, `real_gain` and `real_to_v`.

File-backed models open their data files through the run's file context
(`neo:src/event/run_files.hpp`), translated from `fopen_with_path`
(`xspice/icm/dlmain.c:487-552`): a relative path is tried beside the deck,
then in `NGSPICE_INPUT_DIR` (only when the run has a deck directory), then as
given, relative to the working directory; `d_source` adds its own
`NGSPICE_INPUT_DIR` retry. Text input through the API has no deck directory
unless `input_dir` gives one. `cm_cexit` ends the run with the messages
printed and exit status 1, as `controlled_exit` does.

## Analysis drivers

Each hook returns at once for a circuit without event instances. Each driver
makes the event calls of its ngspice 47 call site, in the same order.

| Analysis | Behaviour | Reference |
|---|---|---|
| `.op` | EventOp: INITJCT before each iteration, a full `CKTop` first and continued Newton afterwards; after each solve call the hybrids, count the alternation, stop when no output changed, fail with E_ITERLIM at `maxopalter`. | `xspice/evt/evtop.c`, `spicelib/analysis/dcop.c` |
| Transient start | EventOp; a positive `ramptime` sets a breakpoint first. | `dctran.c:217-242,609-613` |
| OPtran (in `CKTop`, on by default) | Analysis type stays DC under `.op`; model `TIME` stays 0; pending events drain up to each step; hybrids are called after each Newton solve; a retry backs up. | `optran.c`, `cktop.c:97` |
| Transient | Event phase before the Newton solve; no hybrid call on the first step; on later steps hybrid calls after the first successful truncation test; `backup` on every rejected step; `accept` after each step. | `dctran.c`, `evtcall_hybrids.c` |
| `.dc` | The step label is the inner sweep value. At the first point and at each restart of an inner sweep, EventOp; at other points one Newton solve from the predicted mode, the hybrid calls, and EventOp when Newton failed or an output changed; after the point the host time becomes the sweep value. `maxopalter` counts over the whole sweep. A failed point stops the sweep; its event history keeps the entries saved before it (`eprint` prints them). | `dctrcurv.c:167-174,291-380` |
| AC, noise | EventOp before the small-signal solve; a failed EventOp stops the analysis. The hybrids stamp `ac_gain`. | `acan.c:118-131`, `noisean.c:171-184` |
| `.tf`, `.sens` | `CKTop` alone, with the event state that EVTsetup left; no EventOp. | `tfanal.c:44-47`, `cktsens.c:174` |

Outside transient, `EVTcall_hybrids` calls every hybrid. ngspice 47 stops
after the first hybrid once `CKTtime`, which a sweep leaves at its last value,
passes a breakpoint that only transient sets; that is a proven defect and is
not copied, nor are the resistance-sweep and OPtran step labels and the
unchecked AC/noise operating point
([evidence](evidence/mixed-signal/phase6-defects/README.md)).

Breakpoints follow `cm.c:427-483`, `cktsetbk.c` and `dctran.c:482-485,551-561`.
Initialization follows EVTsetup (`evtsetup.c`). The options `maxopalter`,
`maxevtiter`, `noopalter`, `ramptime`, `convlimit`, `convstep`, `convabsstep`
and `autopartial`, and the variables `xtrtol` and `digital_delay_type`, apply
to circuits with event instances. `.options` lines and `set` variables both
reach them, as in ngspice 47's `cp_getvar`.

The kernel does not own a time loop; a continuous engine drives it through
next event time, run-to-horizon, hybrid calls, backup and accept. The SPICE
transient driver is the one engine that uses it.

Two device orders are kept: EVT registration order for event and hybrid calls,
and the ngspice device/model/instance order for analog setup and loading.
Neospice-only convergence aids stay after the reference cascade; for a circuit
with event instances a result that only such an aid produced is reported with a
status separate from a reference-compatible success.

## Elaboration

- Subcircuit expansion handles variable-length A connections, vectors, `~`
  inversion, port types, `NULL` and `%vnam` as `frontend/subckt.c:1258-1332`
  does, so each instance of a vendor part gets its own internal digital nets.
- The A-card parser follows the MIF grammar (`mif_inp2.c`) and binds each card
  to its `.model` (`mifgetmod.c`). A card that names a code model without a
  translation fails with an error that names it.
- Event nodes are named; an event node `0` is distinct from analog ground.
- Auto-bridging ports `xspice/evt/evtcheck_nodes.c`: direction inference,
  `vcc` lookup, generated `auto_dac`/`auto_adc` cards in 47's order, the
  `auto_bridge*` options, and the fatal error of `.probe alli` with event
  nodes. A family bridge (`bridge_<family>_*.subcir`) is not supported.

## PSpice U translation

The translator runs where ngspice 47 runs it, inside the PSpice compatibility
stage and before subcircuit extraction (`frontend/inpcompat.c:664-722`,
`frontend/udevices.c`). A subcircuit made only of `U` and `X` cards and
accepted timing models is rewritten to XSPICE `A` cards; one that is not is
left alone and fails only if used; a gate whose timing model is out of reach
is translated without it. Messages, the `ps_*` defaults and the delay rules
are ngspice 47's. `$d_hi` and `$d_lo` inputs follow 47 for compound gates and
`logicexp`; a plain gate with a literal `$d_hi` is connected to the same high
helper that compound gates use, which corrects a defect of 47 (a plain
`$d_hi` input reads `0u`); the translation text is still compared uncorrected.
The translator has no static state.

## Output

`EventResult` holds, per analysis and per event node, the retained values with
the typed value, its printed form, the op flag and the step. It reaches C++ as
`DCResult::events`, `DCSweepResult::events`, `ACResult::events`,
`NoiseResult::events` and `TransientResult::events`, Python as `events`, and
the CLI as `--events FILE` (one line per analysis). `format_eprint`
(`neo:src/event/eprint.hpp`) prints a result as 47's `eprint` does
(`evtprint.c`): CLI `--eprint NODES`, `Simulator::eprint`, Python
`Simulator.eprint`. `--event-trace FILE` writes the kernel trace in the
JSONL layout of the ngspice 47 instrumented build. The raw file lists the
analog columns in ngspice 47's order and spelling, including the bridge branch
currents that auto-bridging adds; 47 shortens their names at `#branch`, so two
DACs both appear as `i(auto_dac3)`. A purely digital `.op` writes a plot with
no variables.

## Verification

- Text goldens of the translation, the expanded deck and the auto-bridge deck
  from the ngspice 47 CLI.
- Event-trace and history goldens from an instrumented build of the 47 CLI
  (`docs/ngspice47-reference.md`), checked against the unpatched CLI for
  identical deterministic output. The kernel is replayed against every
  transient golden: the same calls in the same order give the same entries.
- `tools/compare_digital_reference.py` (`.op`, 4,768 case fixtures),
  `tools/compare_transient_reference.py` (211 transient cases and the phase 6
  model fixtures) and `tools/compare_analysis_reference.py` (241 `.dc`, AC
  and noise cases and the phase 6 model fixtures; the defect-free oracle of a
  `.dc` is the warm golden, a run after a `tran 1n 2n` in the same 47 process)
  classify every case as an exact match, an analog-step difference, a
  reference defect, an excluded interface case, front-end or analysis failure
  parity, or a mismatch. The gates have no mismatch
  ([evidence](evidence/mixed-signal/README.md)).
- Analog-only decks that succeed stay byte-identical to the frozen baseline
  (`scripts/analog-baseline-check.sh`).

## Not implemented

`.control` blocks and the event outputs that only they reach (`edisplay`,
`eprvcd`, `esave`), AC and noise with `hertz` in a circuit with event
instances (47 re-runs EventOp at every frequency), `.pz` of a circuit with
event instances, the code models `d_process` and `d_cosim`, family bridge
decks, and PSpice digital I/O interface devices (`N` and `O` cards with
`DGTLNET`; ngspice 47 has no implementation) are refused with
`UnsupportedInputError`. The XSPICE options `ramptime`, `xtrtol`,
`convlimit`, `convstep`, `convabsstep` and `autopartial` keep neospice's own
handling in a deck without a reachable event instance; ngspice 47 applies them
to every XSPICE device (`xtrtol` and `ramptime` are ignored here). This is a
known difference outside the event path.
