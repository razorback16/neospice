# Digital and Mixed-Signal Simulation Architecture

neospice simulates circuits that contain XSPICE digital and real-valued code
models and PSpice `U` digital primitives. It runs them in `.op`, `.dc`, AC,
noise, transient, `.tf` and `.sens`, and behaves as ngspice 47 does.
[Capabilities](capabilities.md) lists what is supported and what is refused.

ngspice paths below are relative to
`third_party/ngspice47-reference/source/src`; `src/` paths are this
repository's.

## Rules

- **Exact ngspice 47 event semantics.** Same typed values, same order of
  events at one time, same event times (compared exactly as doubles), and
  analog waveforms within the comparison tolerances.
- **One event kernel inside the analog time step.** The SPICE transient
  driver runs the event phase at each step, as `dctran.c` does. There are no
  separate solvers with interpolated boundaries.
- **Per-run state.** The kernel, the U translator and the trace writer have no
  global or static state. One kernel belongs to one run, so sweep workers can
  share a prepared netlist.
- **Proven 47 defects are not copied.** Each one is documented in
  [source compatibility](source-compatibility.md#results-differ-proven-ngspice-47-defects-not-copied)
  and [event `.dc`, AC and noise](source-compatibility.md#event-driven-dc-ac-and-noise).
- **Two device orders.** Event and hybrid calls use EVT registration order.
  Analog setup and load use ngspice's device, model and instance order.
- **neospice-only convergence aids come last.** They run after the reference
  cascade. In an event circuit, a result that only such an aid produced sets
  `SimStatus::neospice_only_aid`.
- **Event path only when needed.** A circuit takes it when its elaborated form
  has an event instance. A circuit with an analog code model on an `A` card
  takes only the transient and OPtran loops of that path, for the breakpoints
  the models set. Unused digital subcircuits, `E`/`G` TABLE and FREQ cards and
  PSpice switches stay on the analog path.

## Layers

```text
 Front ends       PSpice U translation              XSPICE A cards
                                  \                  /
 Elaboration      A-port expansion, event nodes, auto-bridges
                                          |
 Event kernel     node types, per-driver values, worklists, history,
                  backup, accept
                                          |
 Model interface  one instance per model: event side + analog adapter
                                          |
 Analysis drivers EventOp | OPtran | transient | DC sweep | AC/noise OP
                                          |
 Output           EventResult (typed, per analysis) + analog results
```

| Layer | Code |
|---|---|
| U translation | `src/parser/udevices/`, `src/parser/udevice_stage.hpp`, `src/parser/udevices_dhi_correction.hpp` |
| A cards | `src/parser/xspice_a_card.hpp`, `src/parser/subcircuit_expand.cpp` |
| Elaboration | `src/event/elaborate.hpp` |
| Kernel | `src/event/kernel.hpp`, `src/event/types.hpp` |
| Models | `src/event/model.hpp`, `src/event/mif_analog_load.hpp`, `src/event/models/`, `src/devices/xspice_hybrid/` |
| Model files | `src/event/run_files.hpp`, `src/event/cm_file.hpp` |
| Drivers | `src/event/event_op.hpp`, `src/core/dc.cpp`, `src/core/convergence.cpp` (OPtran), `src/core/transient_events.cpp`, `src/core/tran_event_hooks.hpp`, `src/core/dc_sweep_events.cpp`, `src/core/ac_events.cpp`, `src/core/tf.cpp`, `src/core/sens.cpp` |
| Output | `src/event/event_result.hpp`, `src/event/eprint.hpp`, `src/event/trace_writer.hpp` |

## Front ends

**PSpice U translation.** The translator runs where ngspice 47 runs it: inside
the PSpice compatibility stage, before subcircuit extraction
(`frontend/inpcompat.c:664-722`, `frontend/udevices.c`).

- A subcircuit made only of `U` and `X` cards and accepted timing models
  becomes XSPICE `A` cards.
- Any other subcircuit is left alone. It fails only if it is used.
- A gate whose timing model is out of reach is translated without it.
- Messages, the `ps_*` defaults and the delay rules are 47's.
- A plain gate with a literal `$d_hi` input is connected to the high helper
  that compound gates use. This corrects a 47 defect (47's plain `$d_hi`
  reads `0u`). The translation text is still compared uncorrected.

[Source compatibility](source-compatibility.md#pspice-u-devices) has the
`ngbehavior` modes, variables and limits.

**XSPICE A cards.** The parser follows the MIF grammar (`mif_inp2.c`) and binds
each card to its `.model` (`mifgetmod.c`). A card that names a code model
without a translation fails with an error that names the model.

## Elaboration

- Subcircuit expansion handles variable-length A connections, vectors, `~`
  inversion, port types, `NULL` and `%vnam` as `frontend/subckt.c:1258-1332`
  does. Each instance of a vendor part gets its own internal digital nets.
- Event nodes are named. An event node `0` is distinct from analog ground.
- Auto-bridging is translated from `xspice/evt/evtcheck_nodes.c`: direction
  inference, `vcc` lookup, generated `auto_dac`/`auto_adc`/`auto_bidi` cards
  in 47's order, the `auto_bridge*` variables, and the fatal error of
  `.probe alli` with event nodes. A real node that an analog card also uses
  gets the bridge that the `auto_bridge_real_*` variables name; without one
  it stops with 47's `Can not insert bridge for mixed-type node`.
- A family bridge (`bridge_<family>_*.subcir`) is expanded as a subcircuit
  before its cards are read.

## Event kernel

`EventKernel` holds what ngspice keeps in `ckt->evt` and `g_mif_info`.

- **Node types.** Digital nodes carry a state (0, 1, U) and a strength
  (s, r, z, u) and start as `0u`. Resolution folds the drivers left to right
  through the 12x12 table (`xspice/idn/idndig.c:69-76,168-183`). Real and
  int nodes sum their drivers (`xspice/icm/xtraevt/real/udnfunc.c:103-108`).
  No 47 code model has an int port, and the parser rejects one with 47's
  message.
- **Per-driver values.** Each driver's value is stored apart from the
  resolved node value, because rollback restores both
  (`xspice/evt/evtnode_copy.c:141-157`).
- **Worklists.** 47's separate ordered lists, with no global sort: a
  time-sorted event list per output, a pending list of outputs in the order
  they became pending (`xspice/evt/evtqueue.c:144-155`), and the same for
  instance wake-ups. Dequeue takes outputs, then wake-ups. `to_call` takes
  wake-ups, then node fan-out in the order the nodes changed
  (`evtiter.c:150-180`). A new event on an output removes that output's
  pending events at or after its time.
- **History.** In transient every node evaluation appends an entry, even
  without a value change. Retention follows UIC, TSTART and the save flag
  (`evtiter.c:233-243`, `evtaccept.c:213-235`).
- **Limits.** `maxevtiter` defaults to the number of outputs plus one,
  `maxopalter` to the number of hybrid outputs plus one (`evtinit.c:350-370`).

The kernel owns no time loop. The analysis drivers call its hooks at the
call sites of 47:

| Hook | ngspice 47 |
|---|---|
| `op_mark_first_call()` | EVTop first-call marking (`evtop.c:103-113`) |
| `iterate()` | EVTiter (`evtiter.c:84-296`) |
| `call_hybrids()` | EVTcall_hybrids (`evtcall_hybrids.c:62-86`) |
| `next_time()` | EVTnext_time (`evtnext_time.c:60-90`) |
| `dequeue(t)` | EVTdequeue (`evtdeque.c:71-84`) |
| `backup(t)` | EVTbackup (`evtbackup.c:92-116`); the backup time uses the operation order of `dctran.c:918-934` |
| `accept(t)` | EVTaccept (`evtaccept.c:63-284`) |
| `op_save(op, step)` | EVTop_save (`evtop.c:211-278`) |

## Model interface

A model instance has an event side and, for a hybrid, an analog adapter.

- The call context reproduces MIF: ANALOG and EVENT calls, the INIT flag,
  the internal STEP_PENDING call of `EVTcall_hybrids`, analysis type and
  initialization mode, `TIME` and `T(i)`, persistent instance variables, and
  separate analog and event state (`xspice/cm/cmevt.c`, `evtload.c`).
- A wake-up request before the current event step is rejected, and so is one
  at that step during an EVENT call. An ANALOG call may request the current
  step (`xspice/cm/cmevt.c:243-255`).
- `MifAnalogLoad` reproduces `MIFload` (`xspice/mif/mifload.c`), including
  the auto-partial pass and convergence limiting. A hybrid keeps its analog
  state in the circuit's state vectors.
- Each code model is translated from its `cfunc.mod` and `ifspec.ifs`,
  keeping statement order and floating-point expressions. Parameter
  defaults, limits and port rules come from the interface tables.

The 36 event models:

| Group | Models |
|---|---|
| Hybrids (analog and event ports) | `adc_bridge`, `dac_bridge`, `bidi_bridge`, `d_osc`, `d_pwm`, `real_to_v` |
| Gates | `d_buffer`, `d_inverter`, `d_and`, `d_nand`, `d_or`, `d_nor`, `d_xor`, `d_xnor`, `d_tristate`, `d_pullup`, `d_pulldown`, `d_open_c`, `d_open_e` |
| Sequential and memory | `d_dff`, `d_jkff`, `d_tff`, `d_srff`, `d_dlatch`, `d_srlatch`, `d_fdiv`, `d_ram` |
| Tables | `d_lut`, `d_genlut` |
| File input | `d_source`, `d_state` |
| External code | `d_process`, `d_cosim` |
| Real-valued | `d_to_real`, `real_delay`, `real_gain` (and the hybrid `real_to_v`) |

`dac_bridge`, `d_osc` and `d_pwm` set breakpoints (`cm.c:427-483`,
`cktsetbk.c`).

`d_source` and `d_state` find a relative file path as `fopen_with_path` does
(`xspice/icm/dlmain.c:487-552`): beside the deck, then in
`NGSPICE_INPUT_DIR` (only when the run has a deck directory), then as given.
`d_source` also retries `NGSPICE_INPUT_DIR` itself. API text input has a deck
directory only when the caller names one. `cm_cexit` prints its messages and
ends the run with exit status 1, as `controlled_exit` does.

`d_process` and `d_cosim` start code that the netlist names
(`src/event/external_code.hpp`). The caller must allow it: the parser refuses
the card otherwise, and the kernel's `external_code_allowed()` is checked again
in the INIT call. `d_cosim` runs its library only on accepted time steps. It
calls `cm_irreversible` (`cm.c:749-829`), which adds it to the hybrid table
behind the hybrids, so `call_hybrids` gives it a STEP_PENDING call; there it
replays its queued inputs, and it asks for a temporary breakpoint when the
library produced an output inside the step. `release_instances()` calls the
MIF_CB_DESTROY callback at the start of a job, at the end of every `Simulator`
analysis and when the circuit is destroyed; it ends the program or unloads the
library.

## Analysis drivers

Each driver makes the event calls of its ngspice 47 call site, in the same
order. A circuit without event instances skips them.

| Analysis | Behaviour | Reference |
|---|---|---|
| `.op` | EventOp: a full `CKTop` first, continued Newton afterwards. After each solve, call the hybrids and count the alternation. Stop when no output changed; fail with E_ITERLIM at `maxopalter`. | `xspice/evt/evtop.c`, `dcop.c` |
| Transient start | EventOp. A positive `ramptime` sets a breakpoint first. | `dctran.c:217-242,609-613` |
| OPtran (in `CKTop`, on by default) | Analysis type stays DC under `.op` and model `TIME` stays 0. Pending events drain up to each step; hybrids are called after each Newton solve; a retry backs up. | `optran.c`, `cktop.c:97` |
| Transient | Event phase before the Newton solve. No hybrid call on the first step; on later steps, hybrid calls after the first successful truncation test. `backup` on every rejected step, `accept` after each step. | `dctran.c`, `evtcall_hybrids.c` |
| `.dc` | EventOp at the first point and at each restart of an inner sweep. At other points: one Newton solve from the predicted mode, the hybrid calls, and EventOp if Newton failed or an output changed. The step label is the inner sweep value. `maxopalter` counts over the whole sweep. A failed point stops the sweep and keeps the history saved before it. | `dctrcurv.c:167-174,291-380` |
| AC, noise | EventOp before the small-signal solve; a failed EventOp stops the analysis. Hybrids stamp `ac_gain`. | `acan.c:118-131`, `noisean.c:171-184` |
| `.tf`, `.sens` | `CKTop` alone, with the event state that EVTsetup left; no EventOp. | `tfanal.c:44-47`, `cktsens.c:174` |

Four proven 47 defects on these paths are not copied: neospice calls every
hybrid outside transient, labels the entries of a resistance sweep and of an
OPtran sweep point with the sweep value, and stops AC and noise when EventOp
fails ([details](source-compatibility.md#event-driven-dc-ac-and-noise)).

The options `maxopalter`, `maxevtiter`, `noopalter`, `ramptime`, `convlimit`,
`convstep`, `convabsstep` and `autopartial`, and the variables `xtrtol` and
`digital_delay_type`, apply to circuits with event instances. `.options`
lines and `set` variables both reach them, as with 47's `cp_getvar`.

## Output

- `EventResult` holds, per analysis and per event node, the retained values:
  the typed value, its printed form, the op flag and the step.
- C++: `DCResult::events`, `DCSweepResult::events`, `ACResult::events`,
  `NoiseResult::events`, `TransientResult::events`. Python: `events`.
- CLI: `--events FILE` (one line per analysis), `--eprint NODES` (47's
  `eprint` text, `evtprint.c`; also `Simulator::eprint` and Python
  `Simulator.eprint`), `--event-trace FILE` (the kernel trace in the JSONL
  layout of the ngspice 47 instrumented build).
- The raw file lists analog columns in 47's order and spelling, including
  auto-bridge branch currents. 47 cuts these names at `#branch`, so two DACs
  can both appear as `i(auto_dac3)`. A purely digital `.op` writes a plot with
  no variables.

## Verification

- Text goldens from the ngspice 47 CLI for the U translation, the expanded
  deck and the auto-bridge deck.
- Event-trace and history goldens from an instrumented 47 build
  ([ngspice47-reference.md](ngspice47-reference.md)), checked against the
  unpatched CLI. The kernel is replayed against every transient golden: the
  same calls in the same order give the same entries.
- Three comparison tools classify each case as exact, proven 47 defect,
  excluded interface, failure parity (front end or analysis) or mismatch.
  For a `.dc` with a 47 defect, the oracle is the same deck run after
  `tran 1n 2n` in the same 47 process.

| Tool | Scope | Result |
|---|---|---|
| `tools/compare_digital_reference.py` | `.op` of the KiCad digital comparison, per variant | 2,215 exact, 49 front-end parity, 31 analysis parity, 0 mismatch ([phase 2 gate](evidence/mixed-signal/phase2-gate/)) |
| `tools/compare_transient_reference.py` | 214 transient cases | 211 exact, 3 failure parity, 0 mismatch ([phase 6 gate](evidence/mixed-signal/phase6-gate/)) |
| `tools/compare_analysis_reference.py` | 241 `.dc`, AC and noise cases | 105 exact, 132 proven 47 defect, 3 parity, 1 excluded, 0 mismatch ([phase 6 gate](evidence/mixed-signal/phase6-gate/)) |

- Analog-only decks that succeed stay byte-identical to the frozen baseline
  (`scripts/analog-baseline-check.sh`,
  [evidence](evidence/mixed-signal/README.md)).
- The full KiCad corpus run is in
  [kicad-experiment.md](kicad-experiment.md) and
  [its evidence](evidence/corpus/2026-12-14-full-run-v2/README.md).

## Not implemented

[Capabilities](capabilities.md) lists the refused inputs: `.control` event
outputs, `.pz` of an event circuit, family bridges and
PSpice digital I/O devices, among others.

One difference lies outside the event path. In a deck without an event
instance, `ramptime`, `xtrtol`, `convlimit`, `convstep` and `convabsstep` are
not applied. ngspice 47 applies them to every XSPICE device. `autopartial`
applies to `gain` and `summer`.
