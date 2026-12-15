# neospice capabilities

Updated October 6, 2026. This guide covers the native engine and links to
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

- **DC Operating Point** (.op) and **DC Sweep** (.dc): one or two distinct voltage sources, current sources, resistors or `TEMP` (in °C), swept as ngspice 47 `dctrcurv.c` does. Reference-verified DC sweep cells exist for BJT, BSIM3, BSIM3v32, BSIM4, BSIM4v7, Diode, HFET2, HiSIM2, JFET, MES, MOS1/2/3, VBIC; the matrix has none for B, BSIMSOI, HFET1, HiSIM_HV, JFET2, K, MOS9 and O. The first one varies fastest. Invalid ranges fail. Failed sweeps throw. With `no_throw`, they return `status.converged=false` and only successful points.
- **Transient** (.tran) — adaptive timestepping with Trap/Gear-2/BE integration. The matrix has no reference-verified transient cell for HFET1, MOS2 and MOS9
- **AC Small-Signal** (.ac) — DEC/OCT/LIN frequency sweeps with G/C matrix caching. NQS-compatible via per-frequency device hooks
- **Noise** (.noise) — adjoint-method output/input-referred spectral density with correlated source support; the input source may be a V or an I source. Device noise sources are translated from the ngspice 47 `*noi.c` routines. Reference-verified noise cells exist only for BJT, BSIM3v32, BSIM4, Diode, HiSIM2, HiSIM_HV, JFET, MES, MOS1/2/3/9 and VBIC. The matrix has none for B, BSIM3, BSIM4v7, BSIMSOI, HFET1/2, JFET2, K and O, and marks VDMOS noise `X` (rejected)
- **Transfer Function** (.tf) — gain + input/output impedance. Solves on the factorization the operating point leaves, with only the diagonal conductance of its last Newton iteration as in tfanal.c (no gmin on node equations)
- **Sensitivity** (.sens): finite-difference DC derivatives for effective resistor resistance and independent-source DC values. Semiconductor model parameters and AC sensitivity are unsupported. Failed baselines or perturbations stop analysis. With `no_throw`, results contain failure status and completed entries only. Check `status.converged` before using them. Parameters restore after analysis, and the perturbed operating-point cache clears.
- **Pole-Zero** (.pz) — transfer function poles and zeros, as the finite roots of 47's functions Vi/Ii (poles of a voltage input), the determinant (poles of a current input) and Vo/Ii (zeros), found by generalized eigenvalues. The matrix is the AC stamp with an AC V source open (`vsrcpzld.c`). Not ported: the `*pzld.c` loads that differ from the AC load (ASRC, K)
- **Fourier** (.four) — harmonic decomposition + THD
- **Parameter Sweep** (.step) — nested sweeps of any parameter or temperature

### Device models

| Category | Devices |
| --- | --- |
| Passives | R (TC1/TC2/TCE, model TNOM, AC resistance `AC=`, sheet resistance with W/L and model R, thermal/flicker noise from `resnoise.c` with `NOISY`/`NOISE`, `LF`/`WF`/`EF` and the W/L noise area), C (model CAP or CJ/CJSW geometry, model TNOM), L (model IND or turns `NT` with the solenoid geometry, model TNOM), K (mutual: M from the temperature-processed inductances, mutual flux and UIC IC= in the inductor flux state). See [native cards](source-compatibility.md#native-passive-source-and-switch-cards) |
| Sources | V, I (DC/PULSE/SIN/PWL/EXP/SFFM/AM; bare `AC` is magnitude 1; I takes `M`). TRNOISE, TRRANDOM and EXTERNAL are refused with an error, as are the V port parameters PORTNUM, PWR and FREQ (RFSPICE ports). `-D ngbehavior=xs` reads the eighth PULSE value as a phase; modes hs, lt, ki, s3, eg and spe are refused (see [ngbehavior modes](source-compatibility.md#ngbehavior-modes)). See [source waveforms](source-compatibility.md#source-waveform-defaults-and-source-stepping) |
| Dependent | E (VCVS), G (VCCS), F (CCCS), H (CCVS), with linear/POLY(N)/TABLE forms. E/G TABLE is lowered to the ngspice 47 topology: a linear E/G, a B source and an XSPICE `pwl` A device. E/G `FREQ {expr} [=] [MAG\|DB\|RAD\|DEG\|R_I] table` (Touchstone converters) is lowered as `replace_freq` does: an XSPICE `xfer` A device (DC and transient gain `table[0].real`, AC gain interpolated from the table), with a B source when the expression is not a node or `v(node[,node])`. As in 47, `inp_fix_param_values` braces a parenthesised first row that follows `=` and numparam reduces it to one value, which leaves a badly formed table and a zero output |
| Behavioral | B (ASRC), expression derivatives, conditional `a ? b : c`, DDT, IDT, PWL, TABLE. `pwl()` outside its table extrapolates along the end segment and its derivative is that segment's slope, as `PTpwl` and `PTpwl_derivative` (`ptfuncs.c`) |
| Switches | S (voltage), W (current), with the 47 hysteresis state machines, step truncation and AC state, `ON`/`OFF` initial state, the `gmin` default off conductance and the `swnoise.c`/`cswnoise.c` thermal noise of the present state. A PSpice ISWITCH with `ION`/`IOFF` is the XSPICE `aswitch` that 47 translates it to. See [native cards](source-compatibility.md#native-passive-source-and-switch-cards) |
| Transmission lines | T (lossless, ngspice 47 TRA), O (LTRA: RC/RG/LC/RLC, `.options trytocompact`) |
| Diode/BJT | Diode, Gummel-Poon BJT, VBIC (levels 4/9). See [VBIC scope](vbic-compatibility.md). |
| JFET/MESFET/HFET | JFET, JFET2 (Parker-Skellern), MES, HFET1, HFET2. A Z card selects the device by `LEVEL`, as in ngspice 47: 1 (default) MES, 5 HFET1, 6 HFET2. Levels 2–4 (MESA) are not implemented and fail with an error |
| MOS classics | MOS1, MOS2, MOS3, MOS9 (levels 1/2/3/9) |
| BSIM bulk | BSIM3v32 (levels 8 and 49 with VERSION 3.2*), BSIM3 (VERSION default or 3.3), BSIM4 (levels 14 and 54 with no VERSION, VERSION default or 4.8*, BSIM4.8.3: mobMod 0 to 6, KETAC, GIDLCLAMP, IDOVVDSC, the `mult_i`, `mult_q` and `mult_fn` instance multipliers, AC NQS and correlated gate noise), BSIM4v7 (levels 14 and 54 with VERSION 4.7, AC NQS and correlated gate noise; the gate noise has no reference-verified noise cell). The VERSION prefix selects the implementation as ngspice 47 `inpdomod.c` does. A card that selects a device neospice lacks (VERSION 3.0 or 3.1, BSIM3v0 and BSIM3v1; VERSION 4.0 to 4.6, BSIM4v5 and BSIM4v6) stops with an `UnsupportedInputError` whose text starts `Unsupported model VERSION`, only when an instance uses the model. Any other VERSION text stops with 47's `Device type BSIM3 version X not available in this binary` (BSIM4 likewise). In PSpice mode (`ps`, `psa`) a `.model` NMOS/PMOS card with LEVEL=6 or 7 is read as LEVEL=8 VERSION=3.2.4 (BSIM3v32) and LEVEL=8 as LEVEL=14 VERSION=4.5.0, which is BSIM4v5 and refused as above |
| SOI/HiSIM | BSIMSOI (levels 10/58, four to seven terminals as 47's floating-body, body-tie and temperature-node forms, self-heating with `shmod=1`, the `tnodeout` flag), HiSIM2 2.8.0 (levels 61/68, depletion mode with `CODEP=1`, induced gate noise; HiSIM2 has a reference-verified noise cell, but the matrix does not isolate the induced gate noise term), HiSIM_HV 2.20 (level 73, five terminals with self-heating). A level-73 card whose `VERSION` starts with 1.1 or 1.2 selects HiSIM_HV 1.x (the ngspice 47 HiSIMHV1 model), which is not implemented: neospice stops with an `UnsupportedInputError` that names the version. Any other VERSION except default, 2.0, 2.1 and 2.2 stops with 47's `Device type HiSIMHV version X not available in this binary`. Both stops happen only when an instance uses the model |

The lossless T line uses delayed-wave port equations with branch currents.
Without `UIC`, its history starts from the DC operating point. With `UIC`, it
uses `IC=` values, defaulting to zero. Tests cover DC, AC, delayed pulses,
reflections and explicit initial conditions.

[VDMOS](vdmos-compatibility.md) supports DC operating points, sweeps,
transient and AC analysis. Noise and self-heating requests fail explicitly.

### Convergence & Numerical Features

- **Operating-point recovery**: `.op`, DC sweep points, the transient operating point, `.tf`, `.pz`, AC and noise share one translation of the ngspice 47 CKTop sequence. That is Newton, dynamic and true gmin stepping, Gillespie source stepping and OPtran (with 47's CKTdelmin step floor and CKTtime held at its entry value), gated by `.options noopiter`, `gminsteps`, `srcsteps`, `gminfactor`, `gshunt` and `dyngmin` as in 47, and `.options noopac` skips the AC and noise operating point of a linear deck as in 47 (a failed operating point otherwise fails the analysis), with spice3 gmin and source stepping for counts above 1. neospice-only aids run only after that sequence has failed, starting from the solution, device states, solver matrix and integrator coefficients the reference stages left before OPtran. A successful fallback is not independent proof of a physical equilibrium.
- **Explicit integration method selection**: the transient driver retains the requested trapezoidal or Gear method, using backward Euler during startup and after breakpoints. It does not automatically switch to Gear when ringing appears.
- **Transient step control as ngspice 47 dctran.c**: breakpoints use the CKTsetBreak/CKTclrBreak table and are handled once per accepted point; a rejected or failed step retries with its reduced delta without being limited again, and its Newton iteration starts from the last iterate of the rejected attempt, not from the last accepted point; a step is accepted only when the truncation proposal exceeds 0.9*delta; Newton and truncation failures share the delmin rule that ends a run with "Timestep too small"; the run ends within 100 ULPs of the stop time and has no step-count limit
- **Device-level LTE** on charge/flux state variables (CKTtrunc; `.options newtrunc` is ignored as in the reference build)

### Netlist Features

`.param` expressions (including `a ? b : c`), `.subckt`/`.ends`, `.include`/`.lib`, `.global`, `.ic`, `.nodeset`, `.options`, `.func`, `.measure`, `.save`, `.step`, SPICE suffixes (k/m/u/n/p/f/T/G/meg/mil/a; a parameter named like a suffix does not replace it)

Netlist text is lowercased line by line as ngspice 47 `inp_read` does, so
node, instance, model and parameter names are case-insensitive and every
output vector name is lowercase; `.include`/`.lib` lines keep their case.
Result lookups by name accept any case. The details and the remaining 47
exceptions are in `docs/source-compatibility.md` ("Letter case"). The deck
must be UTF-8 as in ngspice 47: a card with a malformed sequence stops the
run with 47's message and exit status, a micro sign reads as `u`, and other
bytes that are not printable become `_` (`docs/source-compatibility.md`,
"Input bytes").

A substituted parameter value is written into the card as numparam's `"% 23.15e"` text and read back with `INPevaluate`, an X-card value is bound as a number, and numparam literals are read with `sscanf` and the numparam unit factor, as in ngspice 47, so device values get 47's last bit (see `docs/source-compatibility.md`).

`.if(expr)` / `.elseif(expr)` / `.else` / `.endif` follow ngspice 47 numparam.
The condition is the text between the first `(` and the last `)` of the line.
Inside a subcircuit it is evaluated with each instance's parameters during
expansion, and the branches not taken are then removed from the flattened deck,
as `dotifeval`/`recifeval` (`inp.c`) do. A condition is true for every finite
nonzero value (recifeval tests `atoi()` of the substituted number). Nested
blocks are evaluated where they stand. `.param`, `.func` and `.global` lines are
read in every branch, because ngspice consumes them before the conditional pass;
for `.param` the last definition wins. A `.if` without parentheses, an undefined
parameter in a condition, and a control line outside any block are errors, as
in 47. A missing `.endif` prints the 47 mismatch message and leaves the rest of
the deck in the open branch. One difference remains: ngspice 47 also evaluates
brace expressions on top-level lines of a branch not taken, so an undefined
parameter there is fatal. neospice does not evaluate those lines. It also accepts
an undefined parameter on an active top-level line with a warning.
`ParserPsaCompare.TopLevelDotIfMatchesNgspice47`,
`ParserPsaCompare.SubcircuitDotIfPerInstanceMatchesNgspice47` and
`ParserPsaCompare.DotIfErrorsFollowNgspice47` cover these cases.

Subcircuit parameters follow ngspice 47 `inp_reorder_params_subckt`,
`inp_sort_params` and `inp_add_params_to_subckt`. Every `.param` card of a
subcircuit body is evaluated when the instance is entered, before any element
of the body, in dependency order. Only the last definition of a name is used;
an earlier one is dropped without being evaluated. The body parameters then
act as header parameters, so an X card can set one by name. A `{` written in
front of the first header parameter name, as in
`.SUBCKT MP58270 1 2 10 {N=1 DCR=.1M IC=0 }`, starts no expression: each
assignment is cut as `inp_fix_subckt` cuts it and named by the identifier
before its `=`, and the lone `}` after the last one is dropped. An X card written
the same way passes its values by name. One difference remains: 47 matches X
values to header names by the raw text before `=` (`{N` is not `N`), and
neospice matches by the identifier. `ParserPsaCompare.SubcktBodyParamsResolveBeforeElementsLikeNgspice47`
and `ParserPsaCompare.BraceLedSubcktParamNamesLikeNgspice47` cover these cases.

A card at the top level of an included file that cannot be built (vendor
prose without `*`, ASCII-art pin diagrams, DOS end-of-file bytes) is ignored
with a warning. ngspice 47 rejects the whole deck for such a line. The same
card in the deck itself or in an instantiated subcircuit is an error, as in 47.
See "Input errors" in docs/source-compatibility.md.

A `.param` whose value names `temper` becomes a function of the simulation
temperature, as ngspice 47 `inp_fix_temper_in_param` makes it one. Each
`.param` or `.func` that uses it on the lines of the same subcircuit body is
converted too, and each use is replaced by the expression. In PSpice
compatibility mode (`ps`, `psa`), `temp` (= `temper`), `vt`
(= `(temper+273.15)*8.6173303e-5`) and `gmin` (= `1e-12`) are predefined at the
top level. `temp` and `vt` are predefined again in every `.subckt`, as 47
`pspice_compat` does. B sources, E/G `value=` expressions and model parameters
then follow the temperature, including a `.dc temp` sweep, also on SW, CSW,
R, C and L model cards (see
[model expressions](model-card-compatibility.md#model-expressions)). A
temperature-dependent R or C value is lowered to a B source network, as
described below. A temperature-dependent L value still needs 47's L lowering,
which neospice does not have yet, so `temper` there evaluates to 0 with a
warning. As in 47, a function defined in one scope
is not visible as a parameter in another scope. `ParserPsaCompare.PspicePredefined*`
and `NgspiceCompareTest.TemperParametersBecomeFunctionsOfTemperature` cover
these cases.

3-argument `limit(x, a, b)` follows the ngspice 47 `pspice_compat` macro
`ternary_fcn(a > b, max(min(x, a), b), max(min(x, b), a))` in B sources, E/G
`value=` expressions and `.param` lines, so the bounds may come in either
order. Its derivative keeps the bound gradients and takes the second operand
on a min/max tie, as 47's parse-tree differentiation does. `pow()` follows
47's `PTpower` and `^`/`**` follow `PTpowerH`: a negative base gives
`pow(a, round(b))` for an integer exponent and 0 otherwise, and `pow(0, b)` is
0. Their derivatives follow the `PT_POWER` and `PTF_POW` branches of
`inpptree.c`. In `ps` mode `pwr(x, a)` is the 47 macro `pow(x, a)`; outside it
`pwr` is the signed `PTpwr`. `.param` and `{...}` values use numparam's own
function table (see [source compatibility](source-compatibility.md#numparam-functions-and-the-power-operator)):
there `pwr` is `pow(fabs(x), y)` outside `ps`, the macro `pow(x, a)` in `psa`,
and `^` is `pow(fabs(x), y)` outside the `lt` and `hs` modes. `ParserPsaCompare.Limit*`, `*Power*` and
`VaristorLimitBoundGradientMatchesNgspice47` cover these cases.

`exp()` in B sources and E/G `value=` expressions follows 47's `PTexp`: an
argument above 227.9559242 gives 1e99 in every mode, and in `ps` mode the
exponential continues linearly as `1202604.284*(u - 13)` above 14. The
derivative is the `PTF_EXP` tree, so in `ps` mode it is the constant
1202604.284 above 14. Constant folding uses the same function. `.param` `exp`
stays numparam's plain `exp`. `ParserPsaCompare.Exp*` and
`NgspiceCompareTest.AsrcExpCapAboveArgumentLimit` cover these cases.

MOSFET element-line keys all go through the level's ngspice 47 instance table (`INPdevParse`): `delvto`, `mulu0`, `nf`, `icvds` and so on take effect, and a key the table lacks fails with `unknown parameter (key)`.

B-source instance parameters follow ngspice 47 `asrc.c`: `tc1`, `tc2`,
`temp`, `dtemp`, `m`, `reciproctc` and `reciprocm`. The expression ends at the
first of these names followed by `=` (`inp_modify_exp`, `PTlex`). A later
`v=` or `i=` replaces the expression, and a word that is not a number is read
as the next parameter name, so `m=abc` fails with `unknown parameter (abc)`.
The output is scaled by `1 + tc1*d + tc2*d^2`, with `d` the instance
temperature minus 300.15 K (not TNOM). `reciproctc=1` inverts this factor.
Then it is multiplied by `m`, or divided by `m` when `reciprocm=1`. During
source stepping in the transient operating point the B source is scaled with
the independent sources, as in `asrcload.c`. In `.op` it is not scaled.
`AsrcFactorCompare.*` compares DC, AC and a transient operating point that
needs source stepping with ngspice 47.

Behavioral resistors and capacitors follow ngspice 47 `inp_compat`
(`inpcom.c:6822-6995`), which runs on every card before subcircuit
expansion. An R card whose text after the nodes names `v(`, `i(`, `temper`,
`hertz` or `time` becomes `bR n1 n2 i = v(n1, n2)/({eq}) reciproctc=1
reciprocm=0` with its `tc1`, `tc2` and `m`. With `noisy=1` (or `noise=1`) it
also gets 47's noise network `bR_1`, `rR_2` and `vR_3`. A C card holding `Q=`
is a charge: it becomes `gC n1 n2 C_int1 0 m`, `lC C_int1 0 1` and
`bC 0 C_int1 i = ({eq})`, so `i(lC)` is the charge and `v(C_int1)` its
derivative. A C card whose value names the same words is a capacitance: it
becomes `gC`, `rC`, `cC`, `vcurrmeasC`, `rCpar` and
`bC n1 n2 i = 1e6 * i(vcurrmeasC) * ({eq})` around `C_int1` and `C_int2`.
The generated devices and nodes appear in the results under 47's names. The
equation is the first `{...}` after the nodes. An unbraced value such as
`Q=(...)` gets its braces first (`inp_fix_param_values`), also when it is
written `Q = (...)` with white space around the `=` and inside the value
(`inp_remove_excess_ws` runs first, as in the GS61004B_L1V2 gate charge), and a card with no
`{...}` stops the run (`mal formed resistor instance`). One difference is
deliberate: for the capacitance form with `m` given, 47 prints the G gain
as `"%se9"` of the m text, which reads as `m` instead of `m*1e9` and almost
removes the capacitor. neospice uses `m*1e9`. A top-level B source, written or
generated, takes the top-level `.param` values for every identifier outside a
`v()`/`i()` probe, as `inp_bsource_compat` hands them to numparam.
`BehavioralPassiveCompare.*`, `ParserPsaCompare.ChargeCapacitorGanFet*`,
`ParserPsaCompare.ChargeCapacitorSpacedAssignment*` and
`InputErrorParity.MalformedBehavioralPassives` cover these cases.

`I(name)` of a device that is not a V source follows ngspice 47
`inp_meas_current` on every device card before subcircuit expansion. It
becomes `I(v_name)`, the device's first node `n1` becomes `n1_vmeas_<k>`, and
the 0 V source `v_name n1 n1_vmeas_<k> 0` follows the device card, so the
probe is the current into the first terminal of a diode, resistor, G source,
capacitor or any other device. The generated sources and nodes appear in the
results as they do in 47. A linear E or H (no `=` and no `POLY`) keeps its own
branch. The device is looked up on the level of the probe only: the top level,
or the body of the subcircuit that holds the probe. As in 47, a probe written
after a `,` is not converted, and a top-level `I(x1.r1)` names no source. Both
are rejected. `NgspiceCompareTest.CurrentProbe*` and
`InputErrorParity.MissingIncludeInSubcircuitWithCurrentProbe` cover these
cases.

neospice does not execute ngspice `.control` … `.endc` scripts. ngspice 47
runs such a script in batch mode, and the script can change the circuit and
the output, so neospice refuses a deck that contains one
(`UnsupportedInputError`). Put the analyses on dot lines, such as `.tran`.

### Implementation features

- **Expression derivatives** in B-source expressions. Stateful functions such as DDT have separate history and derivative rules.
- **IDT()** function in B-sources (time integral with initial condition)
- **AC resistance** on resistors (`AC=`, as ngspice 47; it follows the temperature factor, `SCALE` and `M`)
- **AC G/C pre-caching** with NQS device hooks (matrices built once, per-frequency corrections via `ac_stamp_freq()`)
- **3 LTE reference modes** (inspired by Xyce's NEWLTE)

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

For a circuit with XSPICE event instances, the `.op` result also carries the
event-node values (`DCResult::events`, or `operating_point_events(result)`;
Python `result.events`): every event node in ngspice 47's node order with its
retained values, each with the typed value, its printed form (`0s` .. `Uu`
for digital: state `0`/`1`/`U`, strength `s`/`r`/`z`/`u`), the op flag and
the step. `neospice deck.cir --events events.json` writes them as one JSON
line in the layout of the ngspice 47 event-trace history record.
`DCResult::columns` (Python `dc.columns`) lists the analog vectors of such an
`.op` in ngspice 47's equation order with their full vector names
(`auto_dac3#branch_1_0`); the map keys of hybrid branches use the full name
(`current("auto_dac3#branch_1_1")`). The raw file writes those columns in that
order with 47's labels, which shorten a name at `#branch`, so two DAC outputs
are both `i(auto_dac3)`; a purely digital `.op` writes a plot with no
variables. A circuit without event instances but with an XSPICE MIF code
model (`gain`, `summer`) carries the same column list in its `.op`, DC
sweep, AC and transient results (`columns`), and its raw files list them in
ngspice 47's order and spelling: the output branch as `i(a1)`, the current
input of a `%i` or `%id` port as `v(a1#ibranch_0_0)` (outitf.c labels a name
without `#branch` as a voltage). The DC sweep, AC and transient maps hold
those two vectors under the same names. Other analog-only circuits are
written as before.

Results expose named accessors such as `voltage("out")` and `current("v1")`,
plus typed-handle access. Waveform vectors use dense storage and Python NumPy
arrays. See [programmatic circuits](programmatic-hierarchy-api.md).

### Validation

[Validation methods](validation-methods.md) defines error formulas, required
signals, interpolation and thresholds. The [progress tracker](joss-progress.md)
records evidence and unresolved findings. Unsupported fixtures remain in
experiment accounting and cannot count as accuracy matches or performance samples.

VDMOS noise raises `SimulationError`, including with `no_throw`. VDMOS AC
runs the ngspice 47 `vdmosacld.c` stamp.
`no_throw` handles numerical nonconvergence, not unsupported analyses.
VDMOS self-heating requires an instance `thermal` flag and model `Rthjc` in
ngspice 47. neospice rejects that combination. Isothermal five-terminal forms
remain available. See [VDMOS scope](vdmos-compatibility.md).

In PSpice compatibility mode (`ps`, `psa`) the PSpice `U` digital
primitives are translated to XSPICE code models as ngspice 47 does, and the
analyses of the result run in the event engine (below); outside it
the parser rejects them by their keyword. PSpice digital interface devices
(`N` and `O` cards with `DGTLNET=`) are rejected. The design is in the
[mixed-signal architecture](mixed-signal-architecture.md).

In the KiCad corpus, 89 cases that use interface devices anywhere in their
expanded hierarchy are out of scope and excluded (criterion
`pspice-digital-interface-v2`, static, `tools/digital_scope.py`). Excluded
cases are reported as a separate count, never as a comparison outcome. The
2,142 cases with `U` primitives and the 153 cases with XSPICE digital `A`
devices are compared with frozen ngspice 47 results
(`tools/compare_digital_reference.py`: the analog columns within the DC
tolerances, every event node, value, strength and step exact). Per variant,
2,215 are exact matches, 49 stop in the front end where 47 stops with the
same message, 31 fail the analysis as 47 does, and none differ. See the
[scope evidence](evidence/corpus/2026-12-14-subckt-pins/README.md), the
[comparison](evidence/mixed-signal/phase2-gate/) and the
[corpus triage](corpus-mismatch-triage.md). The
[full corpus run under the v2 scope](evidence/corpus/2026-12-14-full-run-v2/README.md)
runs these cases against live ngspice 47 with the rest of the corpus: no
digital fixture is a MISMATCH or NG_ONLY, and 3,814 fixtures that the v1
scope excluded match.

The parser reads every XSPICE `A` card with the ngspice 47 MIF grammar
(`mif_inp2.c`: port lists, `[ ]` vectors, `~`, `%` port types, `null`) and
binds it to its `.model` card (`mifgetmod.c`: typed parameters, vectors,
defaults, limits). Grammar, port and parameter errors carry 47's messages; an
`A` device whose model has no `.model` card fails with "unable to find
definition of model". A direct `A` card of the analog `pwl` or `xfer` code
model with voltage ports (and current output for `xfer`) is simulated with
the device that the E/G TABLE and FREQ lowering uses; other port types, an
`xfer` Touchstone `file`, and direct `aswitch`, `pswitch` and `spice2poly`
cards stop with an error that names them.

The digital code models `adc_bridge`, `dac_bridge`, `bidi_bridge`,
`d_buffer`, `d_inverter`, `d_and`, `d_nand`, `d_or`, `d_nor`, `d_xor`,
`d_xnor`, `d_tristate`, `d_pullup`, `d_pulldown`, `d_open_c`, `d_open_e`,
`d_dff`, `d_jkff`, `d_tff`, `d_srff`, `d_dlatch`, `d_srlatch`, `d_osc`,
`d_source`, `d_state`, `d_ram`, `d_fdiv`, `d_lut`, `d_genlut` and `d_pwm`, and
the real-valued models `d_to_real`, `real_delay`, `real_gain` and
`real_to_v` (34 event models) run in the event engine
(`src/event/elaborate.hpp`) for `.op`, `.dc`, AC, noise, `.tran`, `.tf` and
`.sens`. Event nodes are digital or real; the int type is implemented, and an
`int` port is rejected with 47's `Port type int is invalid`, as in 47, where
no code model has one. `d_source` and `d_state` read their data files and
`d_ram` its `ic` as 47 does: a relative path is looked for beside the deck,
then in `NGSPICE_INPUT_DIR` (`Simulator::parse_with_input_dir`, Python
`Simulator.parse(text, input_dir=...)`, gives text input a deck directory);
a model that ends the run (`cm_cexit`) prints 47's messages and the CLI exits
with status 1. The analog code models `gain` and `summer` are MIF devices of
their own, and `pwl` and `xfer` are lowered as above. An event node "0" is distinct from
analog ground. A node that both event and analog cards use gets the automatic
bridge of ngspice 47 (`evtcheck_nodes.c`), with the same card names, order,
vcc (global `.param vcc`, else 3.3) and variables (`auto_bridge`,
`auto_bridge_<type>_<dir>`, `auto_bridge_parm_<type>`,
`no_auto_bridge_family`); `.probe alli` with event nodes is the fatal error
of 47. Two parts are missing: a family bridge
(`bridge_<family>_<type>_<dir>.subcir`, or any bridge deck that defines a
subcircuit) stops with an error, and the `vcc` and `family` parameters of
the subcircuits around a bridged node are not searched (the global `.param`
is). The XSPICE options `maxopalter`,
`maxevtiter`, `noopalter`, `ramptime`, `convlimit`, `convstep`,
`convabsstep`, `autopartial` and the variables `xtrtol` and
`digital_delay_type` apply to circuits with event instances; in a circuit
without them they are read and do nothing. When a factorization of a circuit
with event instances finds the matrix singular, neospice prints the warning of
ngspice 47 (`niiter.c`), `singular matrix:  check node <equation>`, at most
six times; analog-only circuits keep their own diagnostics.

**Event transient.** `.tran` of a circuit with event instances runs the
event phase, hybrid calls, rejected steps with backup, breakpoints (including
the `ramptime` breakpoint and the `dac_bridge` and `d_osc` ones) and OPtran as
`dctran.c` and `optran.c` do. `TransientResult::events` (Python
`result.events`; `SimulationResult.transient_events`) holds every event node
with its retained entries, `neospice deck.cir --events events.json` writes
them, and `--event-trace trace.jsonl` writes the kernel trace in the layout of
the ngspice 47 instrumented build. `TransientResult::columns` lists the analog
vectors in 47's order, as for `.op`. Against ngspice 47 transient goldens
([phase 6 gate](evidence/mixed-signal/phase6-gate/)): all 150 transient
reference cases and 42 of the 45 dedicated fixtures and examples (among them
ten example decks of the ngspice 47 tree) are exact matches (every event
entry, its order and the analog plots within tolerance; kernel replay of
every golden is exact), the other 3 stop where 47 stops (1 in the front end,
2 in the analysis), and none differs. The comparison also covers 4 trace
smoke decks and 12 model decks, all exact, and the 59 `.op` and `.tran` decks
of the phase 6 model fixtures: 51 exact, 2 reference defects (`real_to_v`
with `gain` other than 1, below), 6 failure parities.

**Event `.dc`, AC and noise.** A `.dc` sweep of a circuit with event
instances runs the XSPICE block of `DCtrCurv` at every point
(`dctrcurv.c:291-380`): `EVTop` at the first point and at each restart of an
inner sweep, otherwise a Newton solve, the hybrid calls and `EVTop` when an
output changed. AC and noise run `EVTop` before the small-signal solve, and
the hybrids stamp their `ac_gain`. Each analysis has its own `EventResult`
(`DCSweepResult`, `ACResult`, `NoiseResult::events`, Python `events`), and
`--events` writes one line per analysis. `.tf` and `.sens` run `CKTop`
without `EVTop`, as 47 does. `neospice deck.cir --eprint NODE[,NODE...]`
(C++ `Simulator::eprint`, Python `Simulator.eprint` and
`EventResult.eprint`) prints the text of 47's `eprint` for the last analysis
with event results, byte for byte. Four 47 defects on these paths are not
copied (see [source compatibility](source-compatibility.md#event-driven-dc-ac-and-noise)):
neospice calls every hybrid outside transient, labels the event entries of a
resistance sweep and of a sweep point that needed OPtran with the sweep
value, and stops AC and noise whose event operating point fails with `AC
operating point failed` / `NOISE operating point failed`. Against ngspice 47
goldens ([phase 6 gate](evidence/mixed-signal/phase6-gate/)): of the 241
analysis fixtures and derived reference cases (124 `.dc`, 50 AC and 20 noise
cases built from the transient reference parts), 105 are exact matches, 132
equal the defect-free oracle where the 47 golden shows one of the defects
above, 3 fail where 47 fails and 1 is an excluded interface case (`hertz`);
none differs. The `eprint` text of every compared case equals 47's.

**Refused.** `.pz` of a circuit with event instances, AC and noise of a
circuit with a `hertz`-dependent parameter (47 re-runs the operating point at
every frequency), the incremental AC re-solve of an event circuit, `.sens` of
an event circuit with an XSPICE instance that makes a branch equation (47
ends the process), VCD and the other `.control` outputs (`eprvcd`,
`edisplay`, `esave`), the code models `d_cosim` and `d_process`, a family
bridge deck, and the PSpice digital interface devices stop with
`UnsupportedInputError`. Any other code model stops with an error that
names it: a digital one after all cards are parsed, an analog one that
neospice does not implement at its card. `XspiceACard*`, `AutoBridge*`,
`EventOptions*`, `MixedSignalDc/DcFixture*` and `EventTransient*`, `TransientEventOutput*` and `TranReplay*` tests cover
these cases.

**Failed analyses.** The CLI writes no raw file when an analysis fails.
ngspice 47 in batch mode leaves the plot it was writing in its raw file: a
`.dc` sweep that stops at `maxopalter` (`iteration limit reached`) keeps its
header with `No. Points: 0` and the binary rows of the points it completed.
The comparison reads the header, so such a case is an analysis failure parity
(`dc_maxopalter` in `tests/circuits/mixed_signal/analyses/dc`); the completed
points are not in neospice's output.

**Known differences.** In a deck without a reachable event instance the XSPICE
options `ramptime`, `xtrtol`, `convlimit`, `convstep`, `convabsstep` and
`autopartial` keep neospice's own handling (`xtrtol` and `ramptime` are
ignored; `gain` and `summer` and the lowered `pwl`/`xfer` read the others as
before). ngspice 47 applies them to every XSPICE device. The analog OPtran
keeps its literal step and final time; see
[source compatibility](source-compatibility.md). A pre-existing ngspice 47
defect (a plain gate with a literal `$D_HI` input reads `0u`) is corrected in
neospice and recorded as a reference defect
([evidence](evidence/mixed-signal/d_hi-defect.md)). So is the ramp of
`real_to_v` with `gain` other than 1, where 47 multiplies only the
interpolation term by `gain`; neospice multiplies the ramp value
([evidence](evidence/mixed-signal/phase6-defects/README.md), item 6).

### BJT and VBIC initialization

`OFF`, including mixed-case and numeric `off=1`/`off=0`, controls junction
initialization. It does not permanently disable a transistor. Parser and
registry values reach the BJT/VBIC adapters. Explicit ICs take precedence over
OFF during VBIC UIC initialization. See [VBIC scope](vbic-compatibility.md).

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
sweep point, and `.ic` wins on a node that has both. The cards are read as
ngspice 47 `INPpas3` reads them, after every device card, including those of
subcircuit bodies ([source compatibility](source-compatibility.md#nodeset-and-ic-cards)). See
[the migration finding](device-migration-status.md). Output interpolation changes sampling,
not the integration trajectory. A timestep that cannot advance reports failure.

[Validation methods](validation-methods.md) defines adaptive-grid comparison.
TLV3201 retains a [strict pointwise discrepancy](tlv3201-validation.md).
The driven CoolMOS operating points depend on the 47 device setup order
([diode and CoolMOS findings](diode-coolmos-investigation.md)).
A nonlinear B source driven by a PULSE source differed from 47 at the first
step after a breakpoint (1e-4 to 1e-2 relative, up to about 6 uV) before the
transient loop was re-translated from `dctran.c`. A minimal deck is
`C1 b 0 1n` with `B1 b 0 i=1m*v(b)*v(b)` behind a pulse. Whether it still
reproduces has not been checked since that change.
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
  `DEFAS` and `DEFM` set the MOS1/2/3/9 fallback geometry. An absent `W` or `L` on a BSIM3,
  BSIM3v32, BSIM4, BSIM4v7, BSIMSOI, HiSIM2 or HiSIM_HV instance stays ungiven, so the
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
