# HICUM level 2 compatibility

`NPN` and `PNP` models with `LEVEL=8` use HICUM level 2 version 2.4.0, as in
ngspice 47. The device in `src/devices/hicum2` is a translation of ngspice 47
`src/spicelib/devices/hicum2`; see
[device migration](device-migration-status.md#hicum-level-2).

## Behaviour

- **Nodes.** Four or five: collector, base, emitter, substrate and the
  temperature rise in K. A missing substrate node is ground. A
  missing thermal node is internal. Without self-heating the device does not
  use the thermal node.
  Internal nodes are created for the resistances that are not zero, and three
  more with `FLNQS=1`.
- **Instance parameters.** `area`, `m`, `off`, `ic=VBE,VCE,VCS`, `temp` and
  `dt` (the temperature offset; there is no `dtemp`). Anything else is an
  error. The values of `ic` are node voltage differences, negative for a PNP
  device in forward operation.
- **Model parameters.** The parameters of ngspice 47 `HICUMmPTable`. An unknown name is
  ignored with a warning. `TYPE` is an error, as in ngspice 47. The `VERSION` text is
  not used: there is one implementation, and `FLCOMP` selects the older
  temperature equations. `TNOM` defaults to `.options tnom`.
- **Scaling.** `CSU`, `CSCP0`, `CJS0`, `ITSS` and `ISCS` do not scale with
  `area` and `m`, as in ngspice 47.
- **Queries.** `@q1[name]` gives the values of `hicum2ask.c`, except `vsc`. As
  in ngspice 47, `ib`, `ie`, `ibei` and `betadc` do not contain the
  recombination and tunnelling currents.
- **Self-heating.** `FLSH=1` uses the main power terms and `FLSH=2` all of them. It
  needs `RTH` greater than zero.
- **Analyses.** `.op`, `.dc`, `.tran`, AC, `.noise`, `.tf` and `.pz`.
- **Noise.** Thermal noise of the five resistances at the device temperature
  without the self-heating rise, seven shot noise sources and the flicker
  noise of the base-emitter current and of `RE`. `FLCONO` (correlated noise)
  is read and has no effect, as in ngspice 47.

## Defects of ngspice 47 that are not copied

Each has a test in `tests/devices/hicum2/test_hicum2_compare.cpp` that
compares neospice with an equivalent circuit in ngspice 47.

| Defect | ngspice 47 source | Test |
|---|---|---|
| **PNP.** The branch voltages are multiplied by the model type twice, and the currents, conductances and thermal stamps by it once or not at all. A PNP device sees reversed voltages and negative conductances, and a simple bias circuit does not converge. neospice PNP devices are the mirror image of NPN devices. | `hicumL2.cpp`, `hicum2acld.c`, `hicum2conv.c` | `PnpMirrorsNpnOfNgspice47` |
| **Transconductance at low current.** `calc_it_initial` gets `Q_0*Vbiei` as the derivative of `Q_0`. For the model of `examples/hicum2` at `VBE` = 0.6 V the AC transconductance is 1.6 % above the slope of the `.dc` curve. | `hicumL2.cpp` | `LowCurrentTransconductanceIsTheDcSlope` |
| **`ITSS` with `FLCOMP` below 2.3.** The saturation current is replaced by its temperature derivative. | `hicumL2temp.cpp` | `SubstrateTransferCurrentWithFlcomp22` |
| **Low temperature limit.** The exponent of the limiting function has a wrong sign and overflows, so there is no solution below -99 °C. | `hicumL2temp.cpp`, `clip_temperature` | `LowTemperatureLimit` |
| **Convergence test.** The voltage of `RE` has the wrong sign. With `FLSH=2` and `RE` greater than zero the test never passes and no operating point is found. | `hicum2conv.c` | `SelfHeatingWithEmitterResistance` |
| **Third `IC` value.** V(c)-V(s) is used as V(s)-V(c). | `hicumL2.cpp` | `CollectorSubstrateInitialCondition` |
| **`CRBI` in AC.** The two stamps of its temperature derivative have swapped signs (`FCRBI` greater than zero with self-heating). | `hicum2acld.c` | `CrbiTemperatureTermInAc` |
| **Queries.** `vbe`, `vbbp`, `vbc` and `vce` read the state vector at node numbers, `ib` and `betadc` leave out the peripheral base current, and the formula of `ft` differs from the comment above it. | `hicum2ask.c` | `InstanceQueries`, `TransitFrequencyQuery` |

The corrected transconductance changes the Newton path of a device at low
current, so an operating point can differ from ngspice 47 within the
convergence tolerance.

## Kept as in ngspice 47

- The internal base resistance has no derivative with respect to the
  base-emitter diode current (`FGEO`) and the base-collector charge. The operating
  point and the transient do not depend on it. The AC conductances do when the
  voltage across `RBI0` is large: with `RBI0=200`, self-heating and 0.88 V of
  base bias the AC transconductance is 18 % below the slope of the `.dc` curve,
  in both simulators.
- The predictor of the temperature rise at a new time point uses only the
  last value. It is only a starting value for Newton.

## Difference from ngspice 47

The tests run 21 parameter sets through six analyses, with several
temperatures, `area` and `m`. The largest differences, relative to the largest
value of the signal, are:

| Analysis | `RELTOL` | Largest difference |
|---|---|---|
| `.op` | 1e-6 | 1.4e-11 |
| `.dc` | 1e-7 | 6.2e-10 |
| `.ac` | 1e-6 | 1.2e-13 |
| `.noise` | 1e-6 | 1.6e-13 |
| `.tran` | 1e-6 | 5.5e-8; 1.8e-5 with `T0=0` |
| `.tran uic` | 1e-6 | 2.4e-7; 1.7e-6 with `T0=0` |

With `T0=0` the time points differ by up to 1e-15 s, which is the difference
in the currents. All of these come from the corrected transconductance: with
the expression of ngspice 47 in its place, the results are equal to 3e-15.

At the default `RELTOL` the small-signal results of a device at low current
differ by the 1 to 2 % of the transconductance defect.
