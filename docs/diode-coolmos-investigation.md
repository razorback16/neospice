# Open diode and CoolMOS questions

The [capabilities guide](capabilities.md) describes implemented diode grading
and temperature behavior. The following questions remain unresolved against
ngspice 47.

## CoolMOS operating-point selection

The frozen family contains 241 declarations from
`uncategorized/Bordodynovs Electronics Lib/sub/CoolMOSsimp.lib`, with primary
and isolated/driven fixtures. Ten driven fixtures retained mismatches in the
recorded family evaluation. `spna2n80c2_l0` failed in the reference and cannot
count as an accuracy match. Use the [corpus triage](corpus-mismatch-triage.md)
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

### Exact `M=1` (resolved)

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

### Instance geometry and registry builder (fixed)

Three defects made instance geometry differ from ngspice 47:

- **Scale suffixes.** The netlist parser read instance values with `std::stod`,
  so `PJ=100u` became 100 and a bare area `1500m` became 1500.
- **Given flags.** Given flags were inferred from values. An explicit
  `AREA=1` or `PJ=0` was treated as not given, so the model's `AREA` or `PJ`
  replaced it. ngspice 47 `diosetup.c` uses the explicit instance value.
- **Ignored parameters.** `PERIM` (the ngspice 47 alias of `PJ`) and `OFF`
  were ignored.

The registry builder read only `TEMP` and `DTEMP`. Programmatic construction
therefore lost all geometry.

Model `LEVEL` was also never passed to the diode model. The generic
model-card conversion skips `level`. Level 3 W/L geometry and the level 3
breakdown-current scaling were therefore unreachable, and `LEVEL=2` was
accepted although ngspice 47 rejects it.

The parser now reads every value with the SPICE number parser, records which
parameters were given, accepts `PERIM` and `OFF`, and rejects `THERMAL`. Since
the ngspice 47 re-migration it also accepts the level 3 metal/poly capacitor
geometry (`LM`, `LP`, `WM`, `WP`). The builder honors `area`, `pj`, `perim`,
`w`, `l`, `m`, `lm`, `lp`, `wm`, `wp` and `off`.

Regressions:

- `InstanceGeometryOperatingPointNgspice47` runs
  `tests/circuits/diode_instance_geometry.cir` with the standard comparator
  (1e-3, floor 1e-9). Before the fix, it showed errors of 50%, 35%, 52% and
  11%. Now the worst error is 7.9e-7.
- `RegistryGeometryMatchesNetlistNgspice47`.
- `Level2ModelRejectedLikeNgspice47`.

### Re-migration from the pinned ngspice 47 source (2026-11-04)

The diode adapter (`src/devices/dio/`) was a translation of a much older
ngspice (5 states, no separate sidewall). Measured by normalized line
differences, `dioload.c` was 279 lines from the ngspice 42 source and 654 lines
from the pinned ngspice 47 source. Commit 1c395b0 regenerates `dio_def`,
`dio_load`, `dio_setup`, `dio_temp`, `dio_mpar`, `dio_param` and `dio_devsup`
with `tools/ngspice_migrate` from `third_party/ngspice47-reference/`. It also
ports the adapter's AC load, noise, truncation, convergence test and
operating-point queries from `dioacld.c`, `dionoise.c`, `diotrunc.c`,
`dioconv.c` and `dioask.c`. The adapter interfaces are unchanged.

Pre-47 divergences that the re-migration removed:

| Divergence | ngspice 47 behavior now reproduced |
| --- | --- |
| `M` folded into area and perimeter, then applied again | `M` scales each area/perimeter term once inside the device: `IS`, `JSW`, `ISR`, `IKF`/`IKR`/`IKP`, level 1 `IBV`, `RS`/`RSW` conductances and the capacitances. Operating-point queries are not rescaled by `M`. |
| One junction current | Separate sidewall current with its own emission coefficient (`NS`) and knee (`IKP`). `IKF` applies only to the bottom current. |
| No separate sidewall junction | `RSW` adds the `internal_sw` node, with its own critical voltage, limiting, charge and convergence test. |
| Old breakdown fit | Breakdown current is fitted from the total saturation current. |
| No `TLEV=2`, no level 3 overlap capacitances | `TLEV=2` (`GAP1`/`GAP2`) and level 3 metal/poly capacitances (`LM`/`LP`/`WM`/`WP`, `XOM`/`XOI`/`XM`/`XP`/`XW`). The parser accepts `LM`, `LP`, `WM` and `WP`. |
| No soft reverse recovery | `VP` with `TT` adds the private `qp` node (ngspice 47 prints it as `v(d1#qp)`). 22 states. |
| DC sweeps skipped capacitances | `MODEDCTRANCURVE` evaluates capacitances. |
| `EF`, `TIKF` and a model temperature were accepted | ngspice 47 has none of them. They now draw the same "unrecognized parameter" warning. |
| `IKF`/`IKR`/`IKP` below `epsmin` were used | They are disabled. |
| `TNOM` default applied late | `TNOM` defaults in setup. |
| PSpice `RS=0` forced 1e4 S | ngspice 47 adds a series resistance only when the `diode_rser` variable is set, which neospice never does. |
| `T_ABS`, `T_REL_GLOBAL`, `T_MEASURED` always applied | Only in PSpice compatibility mode, and only the first one found (`inpcompat.c`), as instance `temp`/`dtemp` defaults and model `tnom`. |
| SPICE3 physical constants | ngspice 47 `const.h` values (`CONSTboltz` 1.38064852e-23, `CHARGE` 1.6021766208e-19, `CONSTepsSiO2`). |

Two transient-driver differences surfaced on the new decks and were fixed in
shared code:

- e7ba838: ngspice 47 `NIiter` raises any iteration budget below 100 to 100
  (`niiter.c:38`). The transient loop used `ITL4` (default 50) directly.
- c8ac60c: ngspice 47 `dctran.c` tries order 2 again on the first accepted
  point after a Newton-failure cut. neospice kept backward Euler for five
  points (a heuristic from 80ef22a).

Regressions in `tests/devices/dio/test_dio_validation.cpp` (standard comparator,
1e-3 relative with a 1e-9 floor). The "before" column is the comparator's
worst error with the pre-47 translation:

| Test | Deck | Before | After |
| --- | --- | --- | --- |
| `MultiplierDCNgspice47` | `diode_multiplier_dc.cir` | `i(v3)` 0.874 | passes |
| `MultiplierACNgspice47` | `diode_multiplier_ac.cir` | `v(af)` 2.07e-3 | passes |
| `MultiplierTransientNgspice47` | `diode_multiplier_tran.cir` | `i(v1)` 0.0983 | passes |
| `SidewallDominatedDCNgspice47` | `diode_sidewall_dominated.cir` | `i(v4)` 0.652 | passes |
| `SeparateSidewallACNgspice47` | `diode_sidewall_ac.cir` | `v(af)` 0.529 | passes |
| `SeparateSidewallTransientNgspice47` | `diode_sidewall_tran.cir` | `i(v1)` 2.9e6 | passes (bug-free equivalent, see below) |
| `MergedSidewallTransientNgspice47` | `diode_sidewall_merged_tran.cir` | `v(a)` 1.6e-3 after the re-migration (order cool-down) | passes (bug-free equivalent) |
| `LevelAreaPerimeterScalingACNgspice47` | `diode_level_geometry.cir` | parse error (`LM` rejected) | passes (bug-free equivalent) |
| `BreakdownAndTemperatureModelsNgspice47` | `diode_breakdown_temperature.cir` | `i(v5)` 0.184 | passes |
| `SoftReverseRecoveryTransientNgspice47` | `diode_soft_recovery_tran.cir` | `v(d1#qp)` inf (node missing) | passes |

`PspiceCompatRsZeroEquilibrium` now expects the ngspice 47 psa value
7.949695e-06 V (7.950208e-06 V without psa) to 1e-11 V. The old reference,
-1.00726e-06 V, came from the pre-47 forced 1e4 S conductance.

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
   `M=MJSW` and `FC=FCS`. This line is the same in ngspice 42. Proof: two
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

Corpus check (2026-11-04, ngspice 47, 60 s timeout on a loaded machine):
`tools/compare_kicad_models.py --category Diode` gives 852 MATCH and 360
BOTH_FAIL out of 1212 both before and after the re-migration, with no status
transitions. All 360 BOTH_FAIL rows are `zener.lib` subcircuits that use an
undefined model `DR`. The worst diff/tol over all compared signals fell from
0.0081 (`BAS516`) to 0. That tool skips `VDMOS` models (its `.model` pattern
reads `VDMOS(KP=...` as the type). A separate operating-point check of all
825 `MOS.lib` VDMOS models (on-state channel and forward body diode) matched
ngspice 47 before and after, with the worst diff/tol falling from 0.089 to
4.6e-11.

### Remaining

- ngspice 47 applies instance parameters given on a `.model` line as
  instance defaults (`inpgmod.c`). neospice supports this only for the
  PSpice `T_ABS`/`T_REL_GLOBAL` diode case.
- The full option and temperature matrix has the coverage listed in the
  [support matrix](support-matrix.md). Noise with `RSW` follows `dionoise.c`
  but has no dedicated reference deck.

Keep original models, fixtures, and comparison tolerances during diagnosis.
[Recorded evidence](evidence/joss/2026-09-11-validation-29.json) identifies the
family run and regression inputs.
