# VDMOS compatibility and known defects

The parser accepts three-terminal VDMOS cards such as
`M1 drain gate source POWER M=2`. It follows ngspice 47's `INP2M` rule that
model-name lookup begins after three terminals. Only VDMOS may omit the fourth
terminal. Four/five-terminal forms remain accepted, and six-terminal VDMOS
cards raise a parse error. MOSFET model references also resolve without
regard to case and use the declaration's shared model card.

The eight-cell `vdmos_terminal_forms.cir` regression checks N/P polarity,
three-terminal default and `M=2` instances, four/five-terminal controls,
mixed-case model references and whitespace around instance assignments.
It checks actual VDMOS device classes, all public operating-point observables
against ngspice 47, nonzero drain currents and the expected multiplier scaling.
The standard comparison tolerance is unchanged. The thermal terminals in these
controls are grounded.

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
| Noise | `vdmosnoi.c` from 47; compared with ngspice 47. |
| Temperature expressions | VDMOS `VTO`, `KP` and `BV` supported. Other runtime model-parameter updates fail explicitly. |
| Model scope | Global three-terminal binding and model/formal-node collisions have regressions. Ancestor-local scope remains unverified. |
| Thermal and instance options | [Self-heating](#self-heating) with `thermal`. `TEMP` and `DTEMP` match ngspice 47 (see below). `OFF` and `IC` reach the device through its parameter table; no regression shows a reference-visible effect. Operating-point queries remain open. |
| General transient behavior | Gate/body-diode charge and soft reverse recovery regressions match ngspice 47 (see [device equations](#device-equations)). |

## Instance options and PCHAN

Instance keywords go through the device's ngspice parameter table. A level whose
table lacks a keyword rejects it with "unknown parameter", as in 47 (BSIM3 has
no `DTEMP`, for example). `IC=VDS,VGS` maps to `ICVDS` and `ICVGS`. If both
`TEMP` and `DTEMP` are given, `DTEMP` is used with a warning.

As 47 `inp_vdmos_model` (`inpcom.c`) does, `PCHAN` on a VDMOS card selects a
P-channel device, and the `PCHAN`, `NCHAN`, `RON`, `VDS`, `QG` and `MFG`
annotations are dropped.

Tests: `VDMOSValidation.InstanceTemperatureMatchesNgspice47` (N and P channels,
`TEMP`, `DTEMP`, `TCVTH`, `MU`, reverse-biased body diode),
`VDMOSValidation.PchanFlagSelectsPChannelLikeNgspice47`,
`MOS1Validation.InstanceTemperatureMatchesNgspice47` and
`MOS1Validation.InstanceDtempOnBsim3RejectedLikeNgspice47`.

## Device equations

`tools/ngspice_migrate` generates the load, setup, temperature, AC and
parameter code from the pinned 47 source. Convergence, truncation and queries
follow `vdmosconv.c`, `vdmostrunc.c` and `vdmosask.c`.

- **Body diode.** Includes soft reverse recovery (`VP`, a `qp` internal node)
  and is evaluated in DC sweeps.
- **Capacitances.** `CGDMIN`, `CGDMAX` and `CGS` scale with `M`.
- **Temperature.** The threshold shift is `VTO + TCVTH*dT` for both polarities.
  The gate and source conductances are recomputed from the model resistances at
  each temperature.
- **Truncation** uses `qgs`, `qgd`, the diode charge and, with `VP`, the
  recovery charge.
- **Convergence.** The channel test uses the new solution and the body-diode
  test the previous iterate, as in 47.
- **Queries** are not rescaled by `M`.

| Test | Deck |
|---|---|
| `BodyDiodeForwardReverseNgspice47` (tol 1e-7) | `vdmos_body_diode_dc.cir` |
| `TemperatureBodyDiodeAndResistancesNgspice47` (tol 1e-7) | `vdmos_temperature_body_diode.cir` |
| `QuasiSaturationNgspice47` (tol 1e-7) | `vdmos_quasi_saturation.cir` |
| `TransientGateAndBodyDiodeChargeNgspice47` | `vdmos_transient_charge.cir` |
| `BodyDiodeSoftReverseRecoveryNgspice47` | `vdmos_soft_recovery_tran.cir` |
| `AcSmallSignalMatchesNgspice47` | `vdmos_nmos_ac.cir` |
| `AcCapacitancesAndBodyDiodeMatchNgspice47` | `vdmos_caps_ac.cir` |
| `NoiseMatchesNgspice47` (tol 1e-12) | `vdmos_nmos_noise.cir`, `noise47_vdmos_*.cir` |

Noise has the four generators of `vdmosnoi.c`: `RD` and `RS` thermal noise,
channel thermal noise (2/3 gm) and flicker noise (`KF`, `AF`). As in 47, they
use the circuit temperature, not the instance `TEMP` or `DTEMP`, and the body
diode, `RG` and `RB` add no noise.

## Generated internal observables

`is_internal_var` classifies `v(<inst>#gate)` and `v(<inst>#body_diode)` as
generated internals. neospice models these nodes but keeps them private.
The public signals in reduced `RG`/`RB` probes agree with ngspice 47.
No fixture or tolerance changes are required.

The [experiment](kicad-experiment.md#generated-internal-observables) documents the
reference option enumeration and filter boundary.
`VDMOSValidation.GeneratedInternalNodesAreModeledButPrivate` checks node allocation,
privacy and the reference's generated names.

## Self-heating

ngspice 47 solves the thermal network only when the instance carries the
`thermal` flag **and** the model gives `Rthjc` (`vdmosset.c:401`,
`vdmosload.c:87`). In every other case, including a five-terminal instance that
supplies Tj and Tcase without the flag, both thermal nodes are grounded.
neospice uses the same condition.

- **Nodes.** `M1 d g s tj tcase MODEL thermal`. The voltages of `tj` and `tcase`
  are temperatures in degrees Celsius. The first instance line with the flag
  needs five nodes; a later one may omit `tcase` or both, which are then private
  nodes. The flag takes no value: `thermal=1` is an error.
- **Network.** `Cthj` at `tj`, `Rthjc` from `tj` to `tcase`, `Rthca` from `tcase`
  to the device temperature. The power is that of the channel, `RD`, `RS`, `RB`
  and the body diode; ngspice 47 does not count `RG` and `RDS`.
- **AC, noise and `.tf`** use the derivatives of the DC equations with respect to
  the temperature. The change of the gate and junction charges with the
  temperature is not in the AC matrix, as in 47.
- **Private nodes.** ngspice publishes `v(<inst>#cktTemp)` and
  `v(<inst>#VdevTemp)`; neospice keeps these nodes private.
- Differences from 47 are in
  [source compatibility](source-compatibility.md#self-heating-of-the-vdmos-and-the-diode).

Tests: `tests/devices/self_heating` and
`VDMOSValidation.SelfHeatingRunsWithTheFlagAndRthjcOnly`.
