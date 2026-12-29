# Diode and CoolMOS findings

How the diode follows ngspice 47, the three 47 diode defects neospice does not
copy, and the open CoolMOS question.

## CoolMOS operating-point selection

The frozen family contains 241 declarations from
`uncategorized/Bordodynovs Electronics Lib/sub/CoolMOSsimp.lib`, with primary
and isolated/driven fixtures. Ten driven fixtures retained mismatches in the
recorded family evaluation. `spna2n80c2_l0` failed in the reference and cannot
count as an accuracy match. Use the [corpus triage](evidence/joss/2026-09-11-checkpoint36-triage.md)
and [frozen experiment](kicad-experiment.md) for the evaluation population.

The driven `SPA11N60CFD_L0`, `SPA20N60CFD_L0`, `SPI11N60CFD_L0`,
`SPI20N60CFD_L0`, `SPP11N60CFD_L0`, `SPP20N60CFD_L0`, `SPW20N60CFD_L0` and
`SPW35N60CFD_L0` fixtures reach their operating point through a
near-singular solve, where the Markowitz pivot tie-breaks pick the answer.
The tie-breaks follow the device setup order, because Sparse 1.3 numbers the
internal rows and columns in the first-touch order of the stamps. ngspice 47
sets up the LEVEL=3 power MOSFET as Mos3 at `DEVices` index 39, after the
LEVEL=1 auxiliary MOSFETs (Mos1, 37). With that order neospice repeats the 47
Sparse iterates exactly, and all eight fixtures match.
`ParserPsaCompare.CoolmosMos3LoadOrderMatchesNgspice47` checks a reduced
`SPI11N60CFD_L0` deck (`tests/circuits/coolmos_spi11n60cfd_mos3_order.cir`).

## Parameter coverage

### Exact `M=1`

ngspice 47 divides by `1-M` in the depletion charge (`dioload.c`) and in the
forward-region constant `F1` (`diotemp.c`), so `M=1` gives 0/0 for both. The
capacitances stay finite. The two engines agree in AC at reverse and forward
bias with zero difference (`DiodeValidation.GradingCoefficientOneACNgspice`,
`tests/circuits/diode_m1_ac.cir`). In transient, ngspice 47 aborts at the
initial time point ("Timestep too small; initial timepoint"). neospice also
reports non-convergence with finite outputs, not a waveform
(`GradingCoefficientOneTransientFailsInBothEngines`). The analytic `M=1`
limit is finite. This is an ngspice 47 limitation. neospice does not
substitute the limit, because no reference exists to validate it.

### Instance and model parameters

- Instance values use the SPICE number parser, so `PJ=100u` and `1500m` keep
  their suffixes. A given `AREA=1` or `PJ=0` overrides the model's value, as in
  `diosetup.c`.
- The element line accepts `AREA`, `PJ`/`PERIM`, `W`, `L`, `M`, `OFF`, `TEMP`,
  `DTEMP`, `IC` and the level 3 metal/poly geometry (`LM`, `LP`, `WM`, `WP`).
  The programmatic builder accepts the same geometry. `THERMAL` is a flag and takes
  no value ([self-heating](source-compatibility.md#self-heating-of-the-vdmos-and-the-diode)).
- Model `LEVEL` 1 and 3 are supported. `LEVEL=2` is rejected, as in 47.
- `EF` and `TIKF` are not 47 parameters and give the "unrecognized parameter"
  warning.

Tests: `InstanceGeometryOperatingPointNgspice47`,
`RegistryGeometryMatchesNetlistNgspice47`, `Level2ModelRejectedLikeNgspice47`.

### Device equations

`tools/ngspice_migrate` generates the setup, load, temperature and parameter
code in `src/devices/dio/` from the pinned 47 source. AC load, noise,
truncation, convergence and queries are ports of `dioacld.c`, `dionoise.c`,
`diotrunc.c`, `dioconv.c` and `dioask.c`. Points that differ from older ngspice
versions:

- `M` scales each area and perimeter term once. Operating-point queries are not
  rescaled by `M`.
- The sidewall has its own current, emission coefficient (`NS`) and knee
  (`IKP`). `RSW` gives it a separate internal node. `IKF` applies only to the
  bottom current.
- `TLEV=2` (`GAP1`/`GAP2`), the level 3 metal/poly capacitances and soft reverse
  recovery (`VP` with `TT`) are implemented.
- DC sweeps evaluate the capacitances.
- `IKF`, `IKR` and `IKP` below `epsmin` are disabled.
- PSpice mode applies `T_ABS`, `T_REL_GLOBAL` or `T_MEASURED`, the first one
  found, as `inpcompat.c` does.

`tests/devices/dio/test_dio_validation.cpp` compares DC, AC and transient decks
for each of these with ngspice 47.

### ngspice 47 diode defects (not copied)

ngspice 47 itself shows that three of its diode code paths are non-physical.
neospice keeps the physically correct form, with a comment at each site. Each
proof below uses only the pinned ngspice 47 binary.

1. **RSW sidewall charge stores a capacitance.** `dioload.c:596` writes
   `*(CKTstate0 + DIOcapChargeSW) = deplcapSW`, a capacitance, where the
   charge `deplchargeSW` belongs. The sidewall branch current then becomes
   d(C)/dt instead of dQ/dt. Proof: a sidewall-only diode (`CJO=0`,
   `CJSW=1p`, `VJSW=0.8`, `MJSW=0.33`) on a -5 V/us ramp. The analytic
   current is C(V)·dV/dt: 5.00 uA at 0 V and 2.60 uA at -5 V. The identical
   diode without `RSW` gives 5.00 uA and 2.60 uA. With `RSW=1e-3` ngspice 47
   gives 2.06 uA and 0.147 uA. The inconsistent charge and capacitance also slow
   Newton (55 iterations at some steps of `diode_sidewall_tran.cir`).
2. **Sidewall forward charge uses the bottom F1.** `dioload.c:559` builds
   the sidewall charge above `FCS*VJSW` from `DIOtF1`, the bottom-junction
   constant. The charge is discontinuous at `FCS*VJSW` unless `VJ=VJSW`,
   `M=MJSW` and `FC=FCS`. Proof: two
   diodes with `CJO=0` that differ only in the bottom `VJ` (1.0 against 0.4,
   which cannot matter when `CJO=0`), on a 0 to 0.4 V ramp. The `VJ=0.4`
   diode carries 0.40-0.85 uA. The `VJ=1.0` diode rings at ±70 uA from the
   first point past 0.2 V. neospice uses a sidewall `DIOtF1SW` computed
   from `VJSW`, `MJSW` and `FCS`.
3. **Level 3 W/L applies `M` twice.** `diosetup.c:336-337` includes `M` in
   the level 3 area and perimeter computed from `W`/`L`. `diotemp.c` (and
   the scaling in `diosetup.c`) multiply by `M` again, so currents and
   capacitances scale as M². Proof: at 0.6 V, one `M=2` instance draws
   5.872e-08 A. Two parallel `M=1` instances draw 2 × 1.468e-08 A.
   `@d[area]` also reports the doubled area. A level 1 diode with `M=2`
   draws exactly twice its `M=1` current. neospice applies `M` once.

The affected regression decks compare neospice on the original deck with
ngspice 47 on an equivalent deck that does not reach the defect:

- `diode_sidewall_tran_equiv.cir`: the bottom and sidewall junctions as
  two diodes.
- `diode_sidewall_merged_tran_equiv.cir`: the same two diodes behind one
  explicit `RS/(AREA*M)`, with a -1/GMIN resistor that cancels the second
  diode's GMIN.
- `diode_level_geometry_equiv.cir`: two `M=1` instances.

Each of these tests also asserts that ngspice 47 on the original deck still
differs from the equivalent. That assertion fails if ngspice fixes the
defect. The worst errors against the equivalents, on identical time grids,
are 1.8e-13 relative (`v(a)`, RSW) and 1.4e-8 (`v(a)`, merged). ngspice 47 on
the original RSW deck is 2.06 V away from its own equivalent.

Three analytic tests check the corrected behavior directly:

- `SeparateSidewallChargeCurrentIsCdVdt`
- `MergedSidewallChargeIgnoresBottomJunctionShape`
- `Level3WidthLengthMultiplierAppliedOnce`

### Remaining

- Noise with `RSW` follows `dionoise.c`
  but has no dedicated reference deck.

Keep original models, fixtures, and comparison tolerances during diagnosis.
[Recorded evidence](evidence/joss/2026-09-11-validation-29.json) identifies the
family run and regression inputs.
