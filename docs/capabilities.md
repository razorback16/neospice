# neospice capabilities

This guide covers the native engine and links to
workflow-specific API contracts. For installation, see [building](building.md).
For browser features, see [Circuit Lab](circuit-lab.md) and [WebAssembly](webassembly.md).

### Declared scope

The generated [support matrix](support-matrix.md) defines reference coverage:

- `V`: asserted comparisons with ngspice 47.
- `V*`: asserted comparisons at a relative tolerance above 1e-3, specified in the matrix.
- `X`: tested rejection of an unsupported combination.
- `~`: execution without a reference comparison.
- `-`: no test coverage.

Coverage applies to tested device/analysis pairs, not every parameter, geometry,
temperature or topology. Twelve device types have circuit-level tests but no
per-device row: R, C, L, V, I, E, G, F, H, S, W and lossless T. Their passive, source, dependent-source, switch and T-line features below are covered by circuit-level tests; there is no per-device matrix cell.

The matrix has no per-device reference cells for `.tf`, `.sens`, `.pz` or `.four`: they are implemented but not reference-verified per device.
Analytical tests cover those entry points. A separate circuit test compares
adjoint gradients with ngspice 47 `.sens`. It does not cover finite-difference
`run_sens()`. The lists below describe implementation, not reference coverage.

### Analysis entry points

- **DC Operating Point** (.op) and **DC Sweep** (.dc): one or two distinct voltage sources, current sources, resistors or `TEMP` (in °C), swept as ngspice 47 `dctrcurv.c` does. Reference-verified DC sweep cells exist for BJT, BSIM1, BSIM2, BSIM3, BSIM3v32, BSIM4, BSIM4v5, BSIM4v7, Diode, HFET2, HiSIM2, JFET, MES, MOS1/2/3/6, VBIC; the matrix has none for B, BSIMSOI, HFET1, HiSIM_HV, JFET2, K, MOS9 and O. The first one varies fastest. Invalid ranges fail. Failed sweeps throw. With `no_throw`, they return `status.converged=false` and only successful points.
- **Transient** (.tran) — adaptive timestepping with Trap/Gear-2/BE integration. The matrix has no reference-verified transient cell for HFET1, MOS2 and MOS9
- **AC Small-Signal** (.ac) — DEC/OCT/LIN frequency sweeps with G/C matrix caching. NQS-compatible via per-frequency device hooks
- **Noise** (.noise) — adjoint-method output/input-referred spectral density with correlated source support; the input source may be a V or an I source. Device noise sources are translated from the ngspice 47 `*noi.c` routines. Reference-verified noise cells exist only for BJT, BSIM3v32, BSIM4, BSIM4v5, Diode, HiSIM2, HiSIM_HV, JFET, MES, MOS1/2/3/9, VBIC and VDMOS. The matrix has none for B, BSIM3, BSIM4v7, BSIMSOI, HFET1/2, JFET2, K and O
- **Transfer Function** (.tf) — gain + input/output impedance. Solves on the factorization the operating point leaves, with only the diagonal conductance of its last Newton iteration as in tfanal.c (no gmin on node equations)
- **Sensitivity** (.sens): finite-difference DC derivatives for effective resistor resistance and independent-source DC values. Semiconductor model parameters and AC sensitivity are unsupported. Failed baselines or perturbations stop analysis. With `no_throw`, results contain failure status and completed entries only. Check `status.converged` before using them. Parameters restore after analysis, and the perturbed operating-point cache clears.
- **Pole-Zero** (.pz) — transfer function poles and zeros, as the finite roots of 47's functions Vi/Ii (poles of a voltage input), the determinant (poles of a current input) and Vo/Ii (zeros), found by generalized eigenvalues. The matrix is the AC stamp with an AC V source open (`vsrcpzld.c`). Not ported: the `*pzld.c` loads that differ from the AC load (ASRC, K)
- **Fourier** (.four) — harmonic decomposition + THD
- **Parameter Sweep** (.step) — nested sweeps of any parameter or temperature

### Device models

| Category | Devices |
| --- | --- |
| Passives | R (TC1/TC2/TCE, model TNOM, AC resistance `AC=`, sheet resistance with W/L and model R, thermal/flicker noise from `resnoise.c` with `NOISY`/`NOISE`, `LF`/`WF`/`EF` and the W/L noise area), C (model CAP or CJ/CJSW geometry, model TNOM), L (model IND or turns `NT` with the solenoid geometry, model TNOM), K (mutual: M from the temperature-processed inductances, mutual flux and UIC IC= in the inductor flux state). See [native cards](source-compatibility.md#native-passive-source-and-switch-cards) |
| Sources | V, I (DC/PULSE/SIN/PWL/EXP/SFFM/AM/TRNOISE/TRRANDOM; bare `AC` is magnitude 1; I takes `M`). The random waveforms repeat with [`.options seed=`](source-compatibility.md#random-source-waveforms). EXTERNAL is refused with an error, as are the V port parameters PORTNUM, PWR and FREQ (RFSPICE ports). `-D ngbehavior=xs` reads the eighth PULSE value as a phase; modes hs, lt, ki, s3, eg and spe are refused (see [ngbehavior modes](source-compatibility.md#ngbehavior-modes)). See [source waveforms](source-compatibility.md#source-waveform-defaults-and-source-stepping) |
| Dependent | E (VCVS), G (VCCS), F (CCCS), H (CCVS), with linear/POLY(N)/TABLE forms. E/G TABLE is lowered to the ngspice 47 topology: a linear E/G, a B source and an XSPICE `pwl` A device. E/G `FREQ {expr} [=] [MAG\|DB\|RAD\|DEG\|R_I] table` (Touchstone converters) is lowered as `replace_freq` does: an XSPICE `xfer` A device (DC and transient gain `table[0].real`, AC gain interpolated from the table), with a B source when the expression is not a node or `v(node[,node])`. As in 47, `inp_fix_param_values` braces a parenthesised first row that follows `=` and numparam reduces it to one value, which leaves a badly formed table and a zero output |
| Behavioral | B (ASRC), expression derivatives, conditional `a ? b : c`, DDT, IDT, PWL, TABLE. `pwl()` outside its table extrapolates along the end segment and its derivative is that segment's slope, as `PTpwl` and `PTpwl_derivative` (`ptfuncs.c`) |
| Switches | S (voltage), W (current), with the 47 hysteresis state machines, step truncation and AC state, `ON`/`OFF` initial state, the `gmin` default off conductance and the `swnoise.c`/`cswnoise.c` thermal noise of the present state. A PSpice ISWITCH with `ION`/`IOFF` is the XSPICE `aswitch` that 47 translates it to. See [native cards](source-compatibility.md#native-passive-source-and-switch-cards) |
| Transmission lines | T (lossless, ngspice 47 TRA), O (LTRA: RC/RG/LC/RLC, `.options trytocompact`), U with a URC model (uniform RC line, built from resistors and capacitors or, with `ISPERL`, diodes as in ngspice 47; `L`, `N`), Y with a TXL model (single lossy line), P with a CPL model (1 to 8 coupled lossy lines). `.op`, `.dc`, `.tran` and `.tf` run Y and P lines; `.ac`, `.noise` and `.pz` refuse them, as 47 has no small-signal model |
| Diode/BJT | Diode (levels 1 and 3, self-heating with `thermal`), Gummel-Poon BJT, VBIC (levels 4/9), HICUM level 2 version 2.4.0 (level 8). See [VBIC scope](vbic-compatibility.md) and [HICUM scope](hicum2-compatibility.md). |
| JFET/MESFET/HFET | JFET, JFET2 (Parker-Skellern), MES, MESA, HFET1, HFET2. A Z card selects the device by `LEVEL`, as in ngspice 47: 1 (default) MES, 2–4 MESA, 5 HFET1, 6 HFET2 |
| MOS classics | MOS1, MOS2, MOS3, MOS6, MOS9 (levels 1/2/3/6/9). MOS6 (Sakurai-Newton n-th power law) has no AC or noise model in ngspice 47, so it adds nothing to an AC or noise matrix, as in 47; see [source compatibility](source-compatibility.md) |
| BSIM bulk | BSIM2 (level 5: Berkeley short-channel IGFET model 2; the temperature is the `TEMP` parameter of the model card, the circuit temperature changes nothing, as in 47; its noise has the BSIM1 defect, see [source compatibility](source-compatibility.md#bsim2); `IC=` on an element line is refused as in 47; `.disto` does not exist for it in 47), BSIM1 (level 4: Berkeley short-channel IGFET model, no temperature dependence, as in 47; its noise reads gm and cd where 47 reads state offsets, see [source compatibility](source-compatibility.md#bsim1); `IC=` on an element line is refused as in 47; `.disto` is not implemented), BSIM3v0 (levels 8 and 49 with VERSION 3.0*), BSIM3v1 (VERSION 3.1*), BSIM3v32 (VERSION 3.2*), BSIM3 (VERSION default or 3.3), BSIM4 (levels 14 and 54 with no VERSION, VERSION default or 4.8*, BSIM4.8.3: mobMod 0 to 6, KETAC, GIDLCLAMP, IDOVVDSC, the `mult_i`, `mult_q` and `mult_fn` instance multipliers, AC NQS and correlated gate noise), BSIM4v5 (levels 14 and 54 with VERSION 4.0 to 4.5, BSIM4.5.0, AC NQS), BSIM4v6 (levels 14 and 54 with VERSION 4.6, BSIM4.6.4, AC NQS), BSIM4v7 (levels 14 and 54 with VERSION 4.7, AC NQS and correlated gate noise; the gate noise has no reference-verified noise cell). The VERSION prefix selects the implementation as ngspice 47 `inpdomod.c` does. Any other VERSION text stops with 47's `Device type BSIM3 version X not available in this binary` (BSIM4 likewise). In PSpice mode (`ps`, `psa`) a `.model` NMOS/PMOS card with LEVEL=6 or 7 is read as LEVEL=8 VERSION=3.2.4 (BSIM3v32) and LEVEL=8 as LEVEL=14 VERSION=4.5.0, which is BSIM4v5 |
| MOS binning | An M card can name `nch` for BSIM3, BSIM4, HiSIM2 or HiSIM_HV models `nch.1`, `nch.2`, ... with `LMIN`, `LMAX`, `WMIN` and `WMAX`; `L` and `W` choose the model as in ngspice 47 ([rules](source-compatibility.md#binned-mos-models)) |
| SOI/HiSIM | SOI3 (STAG, level 60, six terminals: drain, front gate, source, back gate, body and thermal node; self-heating with up to five thermal time constants, or none with `RT=0`). B3SOIPD (level 57, BSIMPD 2.2.3), B3SOIFD (level 55, BSIMFD 2.1) and B3SOIDD (level 56, BSIMDD 2.1) with four to seven terminals (the fifth, sixth and seventh bind to the instance's body, temperature and body-contact nodes in the order 47's `b3soi*def.h` declares them, see [source compatibility](source-compatibility.md#b3soi-terminals-and-body-models)), self-heating with `shmod=1`, `ic` vectors of up to five values, AC and noise; no SOA check, as in 47. BSIMSOI (levels 10/58, four to seven terminals as 47's floating-body, body-tie and temperature-node forms, self-heating with `shmod=1`, the `tnodeout` flag), HiSIM2 2.8.0 (levels 61/68, depletion mode with `CODEP=1`, induced gate noise; HiSIM2 has a reference-verified noise cell, but the matrix does not isolate the induced gate noise term), HiSIM_HV 2.20 and HiSIM_HV 1.x (level 73; VERSION 2.0, 2.1, 2.2 or default selects 2.x, VERSION 1.1 or 1.2 selects 1.x as 47's `inpdomod.c` does; four to six terminals: substrate node, and the temperature node with `COSUBNODE=1`; self-heating, NQS). Any VERSION except default, 1.1, 1.2, 2.0, 2.1 and 2.2 stops with 47's `Device type HiSIMHV version X not available in this binary`. The stop happens only when an instance uses the model |

The table covers every device type of a default ngspice 47 build. Not implemented
are the CIDER devices (`NUMD`, `NBJT`, `NUMOS`), which that build leaves out, and
Verilog-A models (OSDI).

The lossless T line uses delayed-wave port equations with branch currents.
Without `UIC`, its history starts from the DC operating point. With `UIC`, it
uses `IC=` values, defaulting to zero. Tests cover DC, AC, delayed pulses,
reflections and explicit initial conditions.

[VDMOS](vdmos-compatibility.md) supports DC operating points, sweeps,
transient, AC and noise analysis, with self-heating (`thermal`).

### Digital and mixed-signal simulation

neospice simulates XSPICE digital and real-valued code models,
analog/digital bridges and PSpice `U` digital primitives, alone or with
analog devices. It reproduces ngspice 47's event behavior: the same event
values, order and times, and analog results within the comparison
tolerances. The design is in the
[mixed-signal architecture](mixed-signal-architecture.md). Where neospice
departs from 47 on purpose is listed in
[source compatibility](source-compatibility.md#known-differences-from-ngspice-47).

#### What runs

| Input | Support |
|---|---|
| XSPICE `A` cards | Read with 47's grammar (port lists, `[ ]` vectors, `~`, `%` port types, `null`) and bound to their `.model` card. Errors use 47's messages. |
| Digital code models (32) | `adc_bridge`, `dac_bridge`, `bidi_bridge`, `d_buffer`, `d_inverter`, `d_and`, `d_nand`, `d_or`, `d_nor`, `d_xor`, `d_xnor`, `d_tristate`, `d_pullup`, `d_pulldown`, `d_open_c`, `d_open_e`, `d_dff`, `d_jkff`, `d_tff`, `d_srff`, `d_dlatch`, `d_srlatch`, `d_osc`, `d_source`, `d_state`, `d_ram`, `d_fdiv`, `d_lut`, `d_genlut`, `d_pwm`; when the caller allows them, `d_process` and `d_cosim` (see [below](#programs-and-libraries-that-a-netlist-names)) |
| Real-valued code models (4) | `d_to_real`, `real_delay`, `real_gain`, `real_to_v` |
| Analog code models | `gain`, `summer`, `mult`, `divide`, `limit`, `climit`, `ilimit`, `hyst`, `slew`, `int`, `d_dt`, `pwl`, `multi_input_pwl`, `xfer` (table or Touchstone file), `s_xfer`, `sine`, `square`, `triangle`, `oneshot`, `delay`, `pwlts`, `filesource`, `ota`, `astate`, `aswitch`, `pswitch` and `spice2poly` with every port type their interface allows, in circuits with or without event instances |
| Analog part models | `capacitoric`, `inductoric`, `core`, `lcouple`, `cmeter`, `lmeter`, `memristor`, `potentiometer`, `seegen`, `sidiode` and `zener`, in circuits with or without event instances |
| Table and transmission-line models | `table2d` and `table3d` (data file read at the first call; looked up in the directory of the deck, then in `NGSPICE_INPUT_DIR`), and the microstrip and coupled-line models `mlin`, `tline`, `cpline`, `cpmlin` and `msopen`, in circuits with or without event instances. Defects of 47 that are not copied are in [Source compatibility](source-compatibility.md#xspice-table-and-transmission-line-models) |
| PSpice `U` primitives | In PSpice mode (`ps`, `psa`), translated to XSPICE `A` cards as 47 does; see [PSpice U devices](source-compatibility.md#pspice-u-devices). Outside PSpice mode they are refused. |
| Nodes shared by event and analog cards | 47's automatic bridge, with the same card names and order, `vcc` and `family` from the subcircuit parameters or the global `.param` (`vcc` else 3.3), family bridges from their `.subcir` file, and the `auto_bridge*` and `no_auto_bridge_family` variables |

These run in `.op`, `.dc`, AC, noise, `.tran`, `.tf` and `.sens`, as 47
runs them:

- `.dc` updates the event solution at every sweep point.
- AC and noise solve the event operating point first; the hybrid models
  (such as the bridges) add their `ac_gain` to the small-signal matrix.
- `.tf` and `.sens` solve the analog operating point without an event pass.
- `.tran` steps the analog and event solutions together, with step
  rejection and event backup, event breakpoints and OPtran.

Other points:

- Event nodes are digital or real. An event node named `0` is not analog
  ground. An `int` port stops with 47's `Port type int is invalid`; no 47
  code model has one.
- `d_source` and `d_state` look for a relative data-file path beside the
  deck, then in `NGSPICE_INPUT_DIR`. For netlist text, give the deck
  directory with `Simulator::parse_with_input_dir` (Python
  `Simulator.parse(text, input_dir=...)`).
- A model that ends the run (`cm_cexit`) prints 47's messages, and the CLI
  exits with status 1.
- The XSPICE options `maxopalter`, `maxevtiter`, `noopalter`, `ramptime`,
  `convlimit`, `convstep`, `convabsstep` and `autopartial`, and the
  variables `xtrtol` and `digital_delay_type`, apply to circuits with event
  instances or analog code models. `ramptime` also sets its breakpoint in
  every other transient.
- `.options` `rshunt` and `cshunt` add a resistor or a capacitor from each
  node to ground; `epsmin` limits the diode and VDMOS saturation current;
  `bypass` is ignored with a warning
  ([detail](source-compatibility.md#shunt-options-epsmin-ramptime-and-bypass)).

#### Not supported

These stop with `UnsupportedInputError` unless noted:

- `.control` blocks, and with them the event outputs that only they reach
  (`eprvcd` VCD files, `edisplay`, `esave`). Use `--events` or `--eprint`
  instead.
- `.pz` of a circuit with event instances or analog code models.
- AC and noise of a circuit with a `hertz`-dependent parameter (47 solves
  the operating point again at every frequency).
- `.disto` (distortion analysis).
- The incremental AC re-solve of a circuit with event instances.
- `.sens` of a circuit with event instances and an XSPICE instance that
  makes a branch equation (47 ends the process).
- The code models `d_process` and `d_cosim` without the caller's
  permission, and always on WebAssembly and Windows.
- PSpice digital interface devices, which 47 does not implement either: an
  `N` card with `DGTLNET=` stops with `UnsupportedInputError`; an `O` card
  with `DGTLNET=` is read as a lossy line and fails to parse.
- `.probe alli` with event nodes is a fatal error, as in 47.

#### Programs and libraries that a netlist names

`d_process` starts the program of its `process_file` and exchanges digital
values with it over two pipes. `d_cosim` loads the shared library of its
`simulation` parameter into the neospice process; ngspice's `vlnggen` script
and its Icarus Verilog and GHDL adapters build or load such libraries for
Verilog and VHDL blocks. A netlist with one of these models can run any code
with your rights, so neospice refuses both by default. To run a netlist that
you trust:

| Interface | Permission |
|---|---|
| CLI | `--allow-external-code` |
| C++ | `Simulator::set_allow_external_code(true)` before `load` or `parse` |
| Python | `Simulator.set_allow_external_code(True)` before `load` or `parse` |

Nothing in a netlist can give the permission. `src/event/cosim.h` declares the
interface of a `d_cosim` library; it is binary compatible with ngspice 47's
`ngspice/cosim.h`, so both simulators load the same file. Programs and
libraries end with each analysis, also after an error. The differences from
47 are in
[source compatibility](source-compatibility.md#d_process-and-d_cosim).

#### Reading event results

| Interface | Event results |
|---|---|
| CLI | `--events FILE`: one JSON line per analysis. `--eprint NODE[,NODE...]`: 47's `eprint` text for the last analysis with event results, byte for byte. `--event-trace FILE`: the kernel trace, in the JSONL layout of the instrumented ngspice 47 build. |
| C++ | `events` on `DCResult`, `DCSweepResult`, `ACResult`, `NoiseResult` and `TransientResult`; `operating_point_events(result)`, `transient_events(result)` and `analysis_events(result)` on a `SimulationResult`; `Simulator::eprint(result, nodes)` |
| Python | `events` on each analysis result; `SimulationResult.events` (operating point), `transient_events` and `analysis_events`; `EventResult.values()`, `node(name)`, `eprint(nodes)` and `to_json()`; `Simulator.eprint(result, nodes)` |

An event result lists every event node in 47's node order with its retained
values. Each value has the typed value, its printed form (`0s` to `Uu` for
digital: state `0`, `1` or `U`, strength `s`, `r`, `z` or `u`), the
operating-point flag and the step.

Analog results follow 47's vector list:

- `columns` lists the analog vectors in 47's equation order with their full
  names (`auto_dac3#branch_1_0`). Look up a bridge branch current by that
  name: `current("auto_dac3#branch_1_1")`.
- The raw file uses 47's order and labels. 47 shortens a name at `#branch`,
  so two DAC outputs both appear as `i(auto_dac3)`. A purely digital `.op`
  writes a plot with no variables.
- A circuit whose only code models are analog ones also gets 47's
  order and names: the output branch is `i(a1)`, and the current input of a
  `%i` or `%id` port is `v(a1#ibranch_0_0)`.

#### Known differences

- neospice does not copy the proven 47 defects on these paths: a plain
  PSpice gate with a literal `$D_HI` input, hybrid calls outside transient,
  the step labels of event results in a resistance sweep and after OPtran,
  AC and noise whose event operating point fails, a `uic` start with `.ic`
  that loads the event models twice, and the `real_to_v` ramp with `gain`
  other than 1. See
  [proven 47 defects](source-compatibility.md#results-differ-proven-ngspice-47-defects-not-copied).
- In a deck without event instances, the XSPICE options
  `xtrtol`, `convlimit`, `convstep` and `convabsstep` keep
  neospice's analog handling (`xtrtol` is ignored). 47
  applies them to every XSPICE device
  ([detail](source-compatibility.md#xspice-options-outside-event-circuits)).
- When an analysis fails, the CLI writes no raw file. 47 keeps the plot it
  was writing: a `.dc` that stops at `maxopalter` keeps its header with
  `No. Points: 0` and the rows it completed
  ([detail](source-compatibility.md#failed-analyses)).

#### Verification

Every case is compared with ngspice 47: every event node, value, strength
and step exactly, and analog values within the comparison tolerances. No
case differs.

| Comparison | Cases | Exact match | Other outcomes | Evidence |
|---|---:|---:|---|---|
| KiCad `.op` (`U` and `A` digital parts), per variant | 2,295 | 2,215 | 49 stop in the front end and 31 fail the analysis, where and as 47 does | [`.op` gate](evidence/mixed-signal/phase2-gate/) |
| Transient | 214 | 211 | 3 fail where 47 fails | [analysis gate](evidence/mixed-signal/phase6-gate/) |
| `.dc`, AC and noise | 241 | 105 | 132 give the defect-free result where 47 shows a proven defect; 3 fail where 47 fails; 1 excluded (`hertz`) | [analysis gate](evidence/mixed-signal/phase6-gate/) |

The 89 KiCad cases per variant that use PSpice digital interface devices are
out of scope and counted separately
([scope](evidence/corpus/2026-12-14-subckt-pins/README.md)). In the
[full KiCad corpus run](evidence/corpus/2026-12-14-full-run-v2/README.md)
against live ngspice 47, no digital fixture is a MISMATCH or NG_ONLY. The
[evidence index](evidence/mixed-signal/README.md) describes every gate.

### Convergence & Numerical Features

- **Operating-point recovery**: `.op`, DC sweep points, the transient operating point, `.tf`, `.pz`, AC and noise share one translation of the ngspice 47 CKTop sequence. That is Newton, dynamic and true gmin stepping, Gillespie source stepping and OPtran (with 47's CKTdelmin step floor and CKTtime held at its entry value), gated by `.options noopiter`, `gminsteps`, `srcsteps`, `gminfactor`, `gshunt` and `dyngmin` as in 47, and `.options noopac` skips the AC and noise operating point of a linear deck as in 47 (a failed operating point otherwise fails the analysis), with spice3 gmin and source stepping for counts above 1. neospice-only aids run only after that sequence has failed, starting from the solution, device states, solver matrix and integrator coefficients the reference stages left before OPtran. A successful fallback is not independent proof of a physical equilibrium.
- **Explicit integration method selection**: the transient driver retains the requested trapezoidal or Gear method, using backward Euler during startup and after breakpoints. It does not automatically switch to Gear when ringing appears.
- **Transient step control as ngspice 47 dctran.c**: breakpoints use the CKTsetBreak/CKTclrBreak table and are handled once per accepted point; a rejected or failed step retries with its reduced delta without being limited again, and its Newton iteration starts from the last iterate of the rejected attempt, not from the last accepted point; a step is accepted only when the truncation proposal exceeds 0.9*delta; Newton and truncation failures share the delmin rule that ends a run with "Timestep too small"; the run ends within 100 ULPs of the stop time and has no step-count limit
- **Device-level LTE** on charge/flux state variables (CKTtrunc; `.options newtrunc` is ignored as in the reference build)

### Netlist features

`.param` expressions (including `a ? b : c`), `.subckt`/`.ends`, `.include`/`.lib`, `.global`, `.ic`, `.nodeset`, `.options`, `.func`, `.if`/`.elseif`/`.else`/`.endif`, `.measure`, `.save`, `.step`, SPICE suffixes (k/m/u/n/p/f/T/G/meg/mil/a; a parameter named like a suffix does not replace it)

The front end reads a deck as ngspice 47 does. The points that matter most to a
user are:

| Topic | Behaviour |
|---|---|
| Names | Node, instance, model and parameter names are case-insensitive, and output vector names are lowercase. Result lookups accept any case ([detail](source-compatibility.md#letter-case)) |
| Encoding | The deck must be UTF-8 ([detail](source-compatibility.md#input-bytes)) |
| Parameter values | Substituted values keep 47's last bit ([detail](source-compatibility.md#parameter-values-written-back-into-cards)) |
| Conditional blocks | Evaluated per subcircuit instance ([detail](source-compatibility.md#conditional-blocks)) |
| Subcircuit parameters | An X card can also set a `.param` of the body by name ([detail](source-compatibility.md#subcircuit-parameters)) |
| Temperature | A `.param` that uses `temper` follows the temperature; PSpice mode predefines `temp`, `vt` and `gmin` ([detail](source-compatibility.md#temperature-dependent-parameters)) |
| Expression functions | `limit`, `pow`, `pwr` and `exp` follow 47's definition in each mode ([detail](source-compatibility.md#limit-pow-and-exp-in-behavioral-expressions)) |
| B sources | `tc1`, `tc2`, `temp`, `dtemp`, `m`, `reciproctc` and `reciprocm` ([detail](source-compatibility.md#b-source-instance-parameters)) |
| Behavioral R and C | `R={...}`, `C={...}` and `Q={...}` become 47's B-source networks ([detail](source-compatibility.md#behavioral-resistors-and-capacitors)) |
| Current probes | `I(name)` works for any device, not only V sources ([detail](source-compatibility.md#current-probes-of-other-devices)) |
| Errors | An unknown MOSFET key or a bad card is an error. A defective top-level line in an included file is ignored with a warning ([detail](source-compatibility.md#input-errors)) |

neospice does not execute ngspice `.control` … `.endc` scripts. ngspice 47
runs such a script in batch mode, and the script can change the circuit and
the output, so neospice refuses a deck that contains one
(`UnsupportedInputError`). Put the analyses on dot lines, such as `.tran`.

### Implementation features

- **Expression derivatives** in B-source expressions. Stateful functions such as DDT have separate history and derivative rules.
- **IDT()** function in B-sources (time integral with initial condition)
- **AC resistance** on resistors (`AC=`, as ngspice 47; it follows the temperature factor, `SCALE` and `M`)
- **AC G/C pre-caching** with NQS device hooks (matrices built once, per-frequency corrections via `ac_stamp_freq()`)

### C++ API

```cpp
neospice::Simulator sim;
auto ckt = sim.load("circuit.cir");   // or sim.parse(netlist_string)
auto result = sim.run(ckt);            // runs all analyses in the netlist
// Or individually: run_dc(), run_transient(), run_ac(), run_noise(), etc.
```

`run()` runs the analyses of a deck in the same order as one ngspice 47 job,
and carries the same state from one analysis to the next. The order is by
type: AC, DC sweep, `.op`, transient, `.pz`, `.tf`, noise, `.sens`, with the
last card of a type first.
`result.analysis` is the analysis that ran last, and `result.earlier_analyses`
holds the others in run order. The raw file has one plot for each AC, DC
sweep, `.op`, transient, `.pz`, `.tf` and noise analysis (noise adds an
integrated plot for a sweep), in run order, with 47's vector names. Under
`.options keepopinfo` AC, noise and `.pz` each write their operating point as
one more plot before their own, as 47 does (`ACResult`, `NoiseResult` and
`PZResult::keepopinfo_plot`). `.sens`
and what the raw plots of the other analyses cannot match are refused with
`UnsupportedInputError`. See
[source compatibility](source-compatibility.md#analysis-order-and-state-between-analyses).

A circuit with XSPICE event instances also returns event-node results; see
[reading event results](#reading-event-results).

Results expose named accessors such as `voltage("out")` and `current("v1")`,
plus typed-handle access. Waveform vectors use dense storage and Python NumPy
arrays. See [programmatic circuits](programmatic-hierarchy-api.md).

### Validation

[Validation methods](validation-methods.md) defines error formulas, required
signals, interpolation and thresholds. The [progress tracker](joss-progress.md)
records unresolved findings. Unsupported fixtures remain in
experiment accounting and cannot count as accuracy matches or performance samples.

VDMOS AC and noise run the ngspice 47 `vdmosacld.c` stamp and the
`vdmosnoi.c` sources.
`no_throw` handles numerical nonconvergence, not unsupported analyses.
Self-heating runs, as in ngspice 47, when the instance has the `thermal` flag
and the model gives `Rthjc` (VDMOS) or `RTH0` (diode). See
[self-heating](source-compatibility.md#self-heating-of-the-vdmos-and-the-diode).

### BJT and VBIC initialization

`OFF`, including mixed-case and numeric `off=1`/`off=0`, controls junction
initialization. It does not permanently disable a transistor. Parser and
registry values reach the BJT/VBIC adapters. Explicit ICs take precedence over
OFF during VBIC UIC initialization. See [VBIC scope](vbic-compatibility.md).
HICUM takes `IC=VBE,VCE,VCS`; see [HICUM scope](hicum2-compatibility.md).

### Transient behavior

Transient tests cover JFET2, MOS3, VBIC, RLC, T and LTRA fixtures against ngspice 47.
UIC loads prescribed state without a DC solve, retains the flag during time
stepping, and starts output at the first accepted step. As in ngspice 47
`CKTic`, each capacitor, diode and transistor IC that the card does not give
comes from the node `.ic` values, else the `.nodeset` values, before the
first load. Without UIC, the transient operating point holds each node `.ic`
value as an equation, as ngspice 47 `CKTload` does, so the other nodes and
the reactive-device history start from a consistent point. `.nodeset` values
are enforced during junction initialization of every operating point and DC
sweep point, and `.ic` wins on a node that has both
([detail](source-compatibility.md#nodeset-and-ic-cards)). Output interpolation changes sampling,
not the integration trajectory. A timestep that cannot advance reports failure.

[Validation methods](validation-methods.md) defines adaptive-grid comparison.
TLV3201 retains a [strict pointwise discrepancy](tlv3201-validation.md).
The driven CoolMOS operating points depend on the 47 device setup order
([diode and CoolMOS findings](diode-coolmos-investigation.md)).
The [RFF70N06 test](rff70n06-investigation.md) asserts that both engines fail
its fixture. It passes as a classification test, not as a numerical match.
The RFD8P06E_HA fixture of `harprmos.lib` is also a BOTH_FAIL case: 47 and
neospice both fail to find the operating point because of the hard
`pwr(...,9)` behavioral source, and neither parser ignores a keyword that
the other reads.

### Diode and other device behavior

- The diode is migrated from the pinned ngspice 47 source: multiplier `M`,
  separate sidewall junction (`RSW`), level 3 metal/poly capacitances,
  `TLEV=2` and soft reverse recovery (`VP`) match ngspice 47. neospice does
  not copy three proven ngspice 47 diode defects (RSW sidewall charge,
  sidewall `F1`, level 3 `M` applied twice). See
  [diode and CoolMOS findings](diode-coolmos-investigation.md).
- MES keeps `AREA` and `M` independent. Its noise includes series-resistance,
  channel thermal and flicker sources, evaluated as `mesnoise.c` does. Tests cover polarity, geometry,
  temperature and prior device-state offsets.
- AM sources and AC frequency grids follow ngspice 47.
  See [source compatibility](source-compatibility.md).
- LTRA AC uses complex propagation for LC, RC and RLC lines.
  RG uses frequency-independent distributed equations and honors `gmin`.
  Noise applies frequency-dependent updates to gain and adjoint solves.
  Tests cover external resistor noise, not intrinsic lossy-line thermal noise. The matrix has no reference-verified noise cell for O (LTRA).

- `.model` cards are read with the ngspice 47 `create_model` token walk for
  every UCB device. Instance parameters on the card, such as MOSFET `W`, `L`,
  `AD` and `NRD`, are defaults that the element line overrides, and integer,
  flag and `LEVEL` values convert as in 47. `.options scale` multiplies the geometry of resistor,
  capacitor, MOS and level 3 diode instances as in 47 (see
  [source compatibility](source-compatibility.md#option-scale)). `.options DEFW`, `DEFL`, `DEFAD`,
  `DEFAS` and `DEFM` set the MOS1/2/3/6/9 fallback geometry. An absent `W` or `L` on a BSIM3,
  BSIM4 (any version), BSIMSOI, HiSIM2 or HiSIM_HV instance stays ungiven, so the
  device setup default applies (5u and 5u; HiSIM_HV `L` 2u and `W` 5u) and
  `.options DEFW`/`DEFL` are not read, as in 47. See
  [model-card syntax](model-card-compatibility.md).

[Model-card compatibility](model-card-compatibility.md#model-expressions)
defines expression and option boundaries. A supported family does not imply
support for every model expression.

## Parallel parameter studies

Independent netlist jobs can run in a bounded worker pool through
`Simulator::run_sweep()` / Python `sweep()`. Seeded Monte Carlo supports Gaussian
and uniform top-level parameters, Gaussian correlation, and explicit scalar
statistics. Each deck needs one analysis. Nested `.step` is rejected. See
[parallel studies](parallel-studies.md) for the complete contract and limits.

## Gradients and incremental re-simulation

The [adjoint API](adjoint-gradients.md) returns DC Jacobians for nominal R/C/L
and independent-source DC values, and linear-circuit complex AC derivatives.
Nonlinear AC and semiconductor model-parameter differentiation are unsupported.
The existing `.sens` finite-difference interface remains unchanged.

[Incremental DC and AC](incremental-simulation.md) retain symbolic solver state
within one circuit, with checked value updates and cache counters.
AC recomputes all frequencies. Incremental transient resume is unavailable.

## Browser build

The [WebAssembly module](webassembly.md) exposes DC, AC, transient, supported
gradients and incremental updates through JavaScript/TypeScript. Its Worker
demo runs entirely locally. The initial browser interface excludes external
includes, `.step`, parallel studies and pole-zero. See its documented scope.
