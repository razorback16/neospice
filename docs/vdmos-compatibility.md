# VDMOS compatibility and known defects

The parser accepts three-terminal VDMOS cards such as
`M1 drain gate source POWER M=2`. It follows ngspice 47's `INP2M` rule that
model-name lookup begins after three terminals. Only VDMOS may omit the fourth
terminal. Four/five-terminal forms remain accepted, and six-terminal VDMOS
cards now raise a parse error. MOSFET model references also resolve without
regard to case and use the declaration's shared model card.

The eight-cell `vdmos_terminal_forms.cir` regression checks N/P polarity,
three-terminal default and `M=2` instances, four/five-terminal controls,
mixed-case model references and whitespace around instance assignments.
It checks actual VDMOS device classes, all public operating-point observables
against ngspice 47, nonzero drain currents and the expected multiplier scaling.
The standard comparison tolerance is unchanged. The thermal terminals in these
controls are grounded. They do not establish self-heating support.

All four primary/driven fixtures enclosing SGN20N40L and VT6K1 match the
reference. A separate device inspection confirms one VDMOS instance for
SGN20N40L and two for VT6K1 in both variants. These checks do not certify the models under
arbitrary bias, temperature or analysis settings.

## Model expressions, scope and ngspice 47 mobility reduction

Three-terminal cards resolve global model references during
subcircuit expansion. The six-cell regression covers global/local models,
nested use of a global model, local shadowing and a four-terminal control.
MOS expansion also preserves formal nodes whose names match global models.
Ancestor-local scope needs broader coverage.

Model-card parsing preserves braces, quotes, grouping and constant
parameters. Supported temperature expressions are evaluated before model setup
and again when circuit temperature changes. Cached device temperatures and
operating points are invalidated. Canonical `TEMPER` works in the default
dialect. `TEMP` is an alias only in PSpice compatibility mode. Unsupported
runtime updates raise an error rather than silently using a model default.
See [model-card compatibility](model-card-compatibility.md) for the exact scope.

VDMOS mobility reduction uses `1 + THETA * vdsat`, following the pinned
ngspice 47 `vdmosload.c`. An N/P regression checks saturation, triode and
reverse operation with a zero-THETA control.

All six stronger VT6K1 diagnostics match: drain voltage 2 V, gate voltages
0.7/1.5 V and circuit temperatures 0/27/60 °C. At 27 °C and gate voltage 0.7 V,
both simulators give approximately -2.274588 mA for the drain supply current.
The separate global-expression/literal controls and local/global scope probes
also match. These deliberately chosen diagnostics are not held out.

The repeated-temperature regression runs one loaded native circuit through
27 → 0 → 60 → 27 °C against fresh ngspice 47 references. It checks global/local
expressions, shared instances, N/P polarity, literal controls, changing `KP`
and a body-diode breakdown expression. These checks do not establish general
thermal or model-language compatibility.

| Area | Current status |
|---|---|
| DC and IV sweep | N/P operating points, N-channel sweep, terminal forms, scope, mobility reduction and the specified temperature-expression regressions pass. |
| AC | `vdmosacld.c` from 47; compared with ngspice 47. |
| Noise | Explicitly rejected with `SimulationError`. Tests include `no_throw`. |
| Temperature expressions | VDMOS `VTO`, `KP` and `BV` supported. Other runtime model-parameter updates fail explicitly. |
| Model scope | Global three-terminal binding and model/formal-node collisions have regressions. Ancestor-local scope remains unverified. |
| Thermal and instance options | The adapter is isothermal. `TEMP` and `DTEMP` match ngspice 47 (see below). `OFF` and `IC` now reach the device through its parameter table, but no DC or transient regression yet shows a reference-visible effect. Thermal behavior and operating-point queries remain open. |
| General transient behavior | Gate/body-diode charge and soft reverse recovery regressions match ngspice 47 (see the re-migration section). |

## Instance options, PCHAN and the pre-47 translation

Instance `TEMP`, `DTEMP` and `OFF` were silently dropped on every MOSFET level.
The parser now applies them through each device's translated ngspice
parameter table (`set_ucb_instance_param`). A level whose table lacks the
keyword is rejected, as in ngspice 47, which reports "unknown parameter". BSIM3
has no `DTEMP`, for example. For VDMOS, `IC=VDS,VGS` maps to `ICVDS`/`ICVGS`.
Before the fix, `DTEMP=50` left a VDMOS drain current at 0.4345 A where
ngspice 47 gives 0.2219 A. MOS1 `DTEMP=80` showed a 32% current error.

`vdmos_temp.cpp` was translated from a pre-47 source. Two differences from
the pinned `vdmostemp.c` are ported:

- The threshold shift is `VTO + TCVTH*dT` for both polarities. The pre-47
  source used `VTO - type*TCVTH*dT`.
- The gate and source conductances are recomputed from the model resistances
  at each temperature update. The pre-47 source rescaled the previous value,
  which compounded on repeated temperature changes.

ngspice 47 `inp_vdmos_model` (`inpcom.c`) rewrites
`.model X VDMOS(PCHAN ...)` to a P-channel card. neospice treated `PCHAN` as
an unknown parameter and simulated an N-channel device. Errors were 24–43%
on the regression deck. `to_vdmos_card` now follows the reference: `PCHAN`
selects P-channel, and the `PCHAN`, `NCHAN`, `RON`, `VDS`, `QG` and `MFG`
annotations are dropped. The frozen corpus has 467 VDMOS declarations with
`PCHAN`, mostly in `Transistor/FET/MOS.lib`.

Regressions:

- `VDMOSValidation.InstanceTemperatureMatchesNgspice47` covers N and P
  channels, `TEMP`, `DTEMP`, `TCVTH`, `MU` and a reverse-biased body diode.
- `VDMOSValidation.PchanFlagSelectsPChannelLikeNgspice47`.
- `MOS1Validation.InstanceTemperatureMatchesNgspice47` (exact).
- `MOS1Validation.InstanceDtempOnBsim3RejectedLikeNgspice47`.

## Re-migration from the pinned ngspice 47 source (2026-11-04)

A 2026-11-03 audit found that `vdmos_load.cpp`, `vdmos_setup.cpp`, the
parameter tables and the adapter's convergence, truncation and query code
were translated from a pre-47 ngspice. They are now regenerated with
`tools/ngspice_migrate` from `third_party/ngspice47-reference/source`, and the
adapter interfaces are kept. The divergences that were removed:

- **Physical constants.** `vdmos_shim.hpp` used the SPICE3 values
  `CONSTKoverQ = 8.6171e-5` and `CONSTboltz = 1.3806226e-23`. ngspice 47
  `const.h` uses `1.38064852e-23 / 1.6021766208e-19`. This was the cause of the
  2–4e-5 forward body-diode residual recorded earlier. A forward-biased body
  diode now matches ngspice 47 to 1e-16 relative.
- **Body diode.** The 47 diode has soft reverse recovery (`VP`, a `qp`
  internal node, 25 states), self-heating terms, and capacitance evaluation in
  `MODEDCTRANCURVE`. The generated node is `body_diode` (pre-47:
  `body diode`).
- **Capacitances.** `CGDMIN`, `CGDMAX` and `CGS` scale with `M`, and the
  thermal capacitance is `CTHJ·M/2`. The `MODEDCTRANCURVE` path skips
  integration.
- **Defaults.** `KP` is `15 + 5·type` (pre-47: `25 + 10·type`). `RTHCA` is 23
  (pre-47: 1000). If both `TEMP` and `DTEMP` are given, `DTEMP` is used and a
  warning is printed.
- **Matrix.** The `Gdp`/`Gsp` elements removed in 47 are gone.
- **Truncation** uses `qgs`, `qgd`, the diode charge and (with `VP`) the
  recovery charge. The pre-47 code also used the thermal charge.
- **Convergence** follows `vdmosconv.c`. The channel test uses the new
  solution. The body-diode test uses the previous iterate, as in ngspice 47.
- **Operating-point queries** follow `vdmosask.c`: no `M` rescaling, and
  `qdio` is added.

`vdmos_temp.cpp` already matched the 47 algorithm. Only its comments differ.

New regressions, each failing on the pre-migration tree (relative error
before → after, against ngspice 47):

| Test | Deck | Before | After |
|---|---|---|---|
| `BodyDiodeForwardReverseNgspice47` (tol 1e-7) | `vdmos_body_diode_dc.cir` | 2.7e-5 | 1.1e-12 |
| `TemperatureBodyDiodeAndResistancesNgspice47` (tol 1e-7) | `vdmos_temperature_body_diode.cir` | 4.1e-5 | 1.1e-15 |
| `QuasiSaturationNgspice47` (tol 1e-7, guard) | `vdmos_quasi_saturation.cir` | passes | 1.1e-11 |
| `TransientGateAndBodyDiodeChargeNgspice47` | `vdmos_transient_charge.cir` | `i(vdd)` off by 61× tolerance | passes |
| `BodyDiodeSoftReverseRecoveryNgspice47` | `vdmos_soft_recovery_tran.cir` | `vp` unknown, `i(vb)` far off | passes |

AC runs `vdmosacld.c`, translated from 47 by the migrator. The
`AcSmallSignalMatchesNgspice47` and `AcCapacitancesAndBodyDiodeMatchNgspice47`
tests compare `vdmos_nmos_ac.cir` and `vdmos_caps_ac.cir` (gate and body-diode
capacitances, gate resistor) with ngspice 47. Noise analysis remains explicitly
rejected for VDMOS: `vdmosnoi.c` is not yet ported.

## Generated internal observables

`is_internal_var` classifies `v(<inst>#gate)` and `v(<inst>#body_diode)` as
generated internals. neospice models these nodes but keeps them private.
The public signals in reduced `RG`/`RB` probes agree with ngspice 47.
No fixture or tolerance changes are required.

The [experiment](kicad-experiment.md#generated-internal-observables) documents the
reference option enumeration and filter boundary.
`VDMOSValidation.GeneratedInternalNodesAreModeledButPrivate` checks node allocation,
privacy and the reference's generated names.

## Thermal VDMOS self-heating is rejected explicitly

ngspice 47 solves a VDMOS thermal network only when the instance carries the
`thermal` flag **and** the model gives `Rthjc` (`vdmosset.c:401`,
`vdmosload.c:87`). In every other case, including a five-terminal instance that
supplies Tj and Tcase without the flag, ngspice grounds both thermal nodes.

The parser reads `thermal` as an instance flag and rejects the self-heating
combination with an explicit error naming this document. The rejection mirrors
ngspice's activation condition exactly, so it is as narrow as possible: Tj/Tc
terminals without the flag, and the flag without `Rthjc`, both still run and
still agree with ngspice (both engines ground the thermal nodes).
`VDMOSValidation.SelfHeatingFailsExplicitlyAndOnlyThatForm` holds both halves,
checking first that the reference really does solve the rejected form.

ngspice creates `v(<inst>#cktTemp)` and `v(<inst>#VdevTemp)` for self-heating.
The corpus filter does not exclude these names. neospice does not model their
thermal network, so the private-node justification does not apply.

The exact 2,073-file frozen source inventory contains no `Rthjc` declaration
and no M card with `thermal`. No frozen fixture can activate self-heating.
The explicit rejection therefore changes no outcome in that population.

The flag survives subcircuit expansion:
`mos_terminal_count` (`subcircuit_expand.cpp:49`) treats `thermal` as a
node-list terminator. `tests/circuits/vdmos_thermal_selfheat_subckt.cir` wraps
the same instance in a `.subckt` and is rejected on the expanded name `x1.m1`,
so the boundary cannot silently drop the token and solve isothermally.

Implementing the thermal network remains open. Until then the boundary is a
refusal rather than a wrong number.
