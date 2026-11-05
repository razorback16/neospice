# VBIC compatibility scope and remaining work

The VBIC device is a translation of ngspice 47 (`tools/ngspice_migrate` on
`vbicdefs.h`, `vbic.c`, `vbicmpar.c`, `vbicparam.c`, `vbicsetup.c`,
`vbictemp.c` and `vbicload.c`) with hand ports of `vbicacld.c`, `vbicconv.c`,
`vbictrunc.c`, `vbicask.c` and `vbicnoise.c` in `vbic_device.cpp`. It has four
or five terminals; the fifth is the thermal node. The following evidence
describes particular tested behaviors, not complete coverage of ngspice 47's
VBIC options. The overall device/analysis/option matrix for the paper remains
unfinished.

## ngspice 47 re-migration

The re-migration replaced a translation older than ngspice 42. It changed:

- **Load.** 47 always runs the electro-thermal kernel `vbic_4T_et_cf_fj`
  (`Vrth=0` without self-heating). The old isothermal kernel, its `ebbe`
  breakdown parameter and the separate `Itzf`/`Itzr` stamps are gone; the
  breakdown term is `exp(-VBBE/(NBBE*Vt))` and `Irci` includes the
  `gmin*Vbci` and `gmin*Vbcx` terms. The state vector has the 47 layout of 86
  entries, and `TD>0` uses 47's own excess-phase network (the earlier
  hand-added network followed the same equations).
- **Model parameters.** Resistances are clamped to `R_MIN` = 0.01 Ω (was
  0.1 Ω). TNOM defaults to 27 °C, as `vbicsetup.c` does; `.options tnom` does
  not apply to VBIC. The 47 aliases (`tref`, `v0`, `cbe0`, `cbc0`, `qc0`,
  `xv0`, `bvbe`, `bvbc`, `bvce`, `bvsub`, `selft`, the SOA limits) are
  accepted.
- **Instance parameters.** `area`, `off`, `icvbe`, `icvce`, `temp`, `dtemp`
  and `m` go through the 47 instance table (`VBICpTable`/`VBICparam`), after
  the `.model` instance defaults and before the leading unlabeled area, as
  INPdevParse does. Unknown keys, including the Gummel-Poon `areab`/`areac`,
  are errors. In PSpice-compatibility mode `T_ABS` becomes an instance `temp`
  default and `T_REL_GLOBAL`/`T_MEASURED` the model `dtemp`/`tnom`.
- **Q card.** As INP2Q does, nodes are read until a model name appears, up to
  five. A missing substrate or thermal node is ground. A fifth node is an
  error for a Gummel-Poon model ("too many nodes for this model type").
- **Convergence.** `vbicconv.c` is ported. It runs on the iterate the load
  used, like the BJT test.
- **AC.** All `vbicacld.c` stamps, including the `CBEO`/`CBCO` overlap
  charges between the external terminals, the excess-phase and the
  self-heating (thermal node and `CTH`) stamps.
- **Queries.** `vbicask.c`: the state values already include `AREA*M`, so no
  multiplier is applied. `ic`, `ib`, `ie` and `is` are the 47 sums, `beta`
  and `betad` are `ic/ib`, `p`/`power` is `|VBICpower|`, and `gm`, `go`,
  `gpi`, `gmu` and `gx` are the 47 derivatives. The old aliases `vbei`,
  `vbci`, `itzf`, `itzr`, `ibe` and so on are gone; ngspice 47 rejects them.
- **Noise.** `vbicnoise.c`: thermal sources at the instance temperature
  (`CKTtemp+dtemp`, or the instance `TEMP`), no extra `M`, and flicker
  `M*KF*|I/M|^AF/f^BF` on `Ibe` and `Ibep`.

### ngspice 47 noise defects that are not copied

Two `vbicnoise.c` defects are kept out of neospice, following the project
policy of not copying proven ngspice bugs:

1. The RBP thermal source is evaluated between `emitEI` and `emit`, the
   nodes of RE. `vbicload.c` and `vbicacld.c` stamp Rbp between `baseBP` and
   `collCX`, so neospice places the source there. With `RE=0` the misplaced
   source is shorted in ngspice 47 and has no effect.
2. The `VBICTOTNOIZ` density, which ngspice 47 adds to the output spectrum,
   omits the RS and ICCP sources. Its integrated noise includes them.
   neospice includes every source in both.

`VBICValidation.NoiseDefectsAreNotCopiedFromNgspice47` proves both. For each
defect it compares neospice on the original deck with ngspice 47 on an
equivalent deck that moves the resistance outside the model
(`vbic_noise_defect_rbp*.cir`, `vbic_noise_defect_rs*.cir`). It also checks
that ngspice 47 disagrees with itself between the two decks by more than 1%.
Decks used for direct noise comparison avoid both defects (`RE=0`, `RS=0`,
`ISP=0`).

## Junction initialization

The ordinary INITJCT branch in `vbic_load.cpp` follows the reference:
ngspice 47 initializes the intrinsic base–collector voltage to the negative of
the intrinsic base–emitter voltage, rather than zero. The external
base–collector junction remains at zero. Reference source:
`src/spicelib/devices/vbic/vbicload.c` in the checksum-pinned release.

`BJTParser.VbicCollectorJunctionInitializationNgspice47` examines device state
after exactly one device load. The UIC branch returns successfully without
a matrix solve. Ordinary initialization still attempts a Newton step. Its 16 combinations cover NPN/PNP,
levels 4/9, OFF on/off and explicit transient initial conditions on/off.
The four ordinary initialization cases fail before the correction and pass
afterward. OFF and explicit IC branches keep their reference behavior.
Explicit ICs take precedence over OFF during UIC initialization.

## Analysis evidence

The five existing `VBICValidation` comparisons cover NPN and PNP operating
points, a Gummel sweep, a small-signal amplifier and switching transient.
Their input circuits are in `tests/circuits/vbic_*.cir`. These original cases do not establish complete option coverage. The additional
delay cases below cover AC, transient and noise.

The re-migration added these ngspice 47 comparisons (standard comparator
tolerance unless stated):

| Test | Fixture | Before | After |
|---|---|---|---|
| `TemperatureMultiplierDcSweepMatchesNgspice47` | DC sweep with `.options tnom=50 temp=40`, instance `TEMP`, `DTEMP`, `AREA`, `M`, quasi-saturation and substrate bias | `i(vm1)` error 0.934 | 4.6e-4 |
| `OverlapCapacitanceAcMatchesNgspice47` | AC to 10 GHz with `CBEO`/`CBCO`, `M=2`, `DTEMP` | `v(col)` error 3.28 | 1.8e-10 |
| `TemperatureMultiplierTransientMatchesNgspice47` | switching transient, `TEMP=85`, `M=2` | `i(vcc)` error 92.1 | 1.5e-4 |
| `NoiseTemperatureMultiplierMatchesNgspice47` | noise, `TEMP=90`, `M=3`, flicker (relative 1e-3, floor 1e-30) | onoise error 86.2 | 8.4e-5 |
| `InstanceQueriesMatchNgspice47` | `.op` queries with `AREA=1.5`, `M=3`, `TEMP=70` (relative 1e-6) | `ic` 0.01316 vs 0.01941; `ib` missing | exact |
| `SelfHeatingFiveTerminalOperatingPointMatchesNgspice47` | five-terminal `RTH`/`CTH`, three biases, `M=2` | parse error | 2.3e-9 |
| `SelfHeatingFiveTerminalAcMatchesNgspice47` | five-terminal self-heating AC | parse error | 7.3e-10 |
| `QCardNodesAndInstanceTableFollowNgspice47` | five nodes on a BJT, `areab` on VBIC, `.model TEMP` default | accepted / ignored | 47 behavior |

The capacitance and charge queries (`cbe`, `cbc`, `qbe`, `qbc` and so on) are
not compared: ngspice 47 `dcop.c` reloads the devices with `MODEINITSMSIG`
before printing the operating point, and neospice's `.op` does not.

The switching test now uses the standard C++ comparator tolerance:
relative limit 1e-3 and denominator floor 1e-9. This replaces its old relative
limit 0.27 and floor 0.05. The fixture, requested analysis, reference options,
required public waveforms and comparison algorithm are unchanged. All 877
combined-grid points per signal pass. The worst normalized error is
8.651342538338568e-8 at the collector. Its maximum absolute error is
2.496429896137187e-8 V. These are measured errors for this fixture, not a
general accuracy guarantee or an interpolation-error bound.

## Excess-phase delay and UIC

Positive `TD` creates the two auxiliary unknowns `xf1` and `xf2` of
`vbicsetup.c`. The 47 load solves

```
TD * d(xf1)/dt + xf2 = Itzf
(TD/3) * d(xf2)/dt + xf2 - xf1 = 0
```

The delayed current drives the collector; intrinsic junction charges retain
undelayed transport. AC includes the auxiliary capacitances and the last
auxiliary conductances in state, as `vbicacld.c` does, and collector shot
noise uses the stored `Iciei`.

`vbic_delay_ac.cir`, `vbic_delay_transient.cir`, `vbic_delay_gear.cir` and
`vbic_delay_uic.cir` each include eight cells: NPN and PNP, levels 4/9, zero and
positive delay, shared model cards, NPN area/multiplicity variation and models
with intrinsic charge and series resistance. AC compares 81 frequencies from
1 kHz to 10 MHz and independently checks the simple-cell transfer function
`1 / (1 + s*TD + s*s*TD*TD/3)` at every frequency. Transient comparisons cover
6 microseconds, including source edges. Two further noise fixtures cover both
polarities. The PNP case exercises transient-assisted operating-point recovery.
All required public signals use the standard comparator tolerance and floor.

The UIC comparison exposed a core startup error. UIC now performs one initial
device load without a DC solve, retains its mode flag through time stepping,
and emits its first output after the first accepted step. An omitted capacitor
instance IC derives from the initial node voltages. The current-driven
capacitor regression has no DC equilibrium. It checks ngspice agreement, the
analytic voltage ramp, `.ic` precedence over `.nodeset` and repeated analyses.
Noise now calls the same operating-point implementation as `.op` and AC instead
of maintaining an incomplete fallback sequence.

## Option audit: known gaps

| Option or interface | Observed behavior and remaining work |
|---|---|
| `OFF`, `IC` during initialization | Tested as described above and in the [initialization contract](capabilities.md#bjt-and-vbic-initialization). |
| `TD=0` | Retained as controls in the frequency and transient delay regressions. |
| Positive `TD` | Implemented and exercised by the tests above. Coverage remains limited to the stated circuits and options. |
| Fifth thermal terminal | Accepted as in INP2Q. NPN operating point and AC are compared. A DC sweep of the self-heating deck differs from ngspice 47 by up to 1.3e-3 (normalized) on the thermal node. ngspice 47's own sweep differs from its `.op` at the same bias by 2e-3, so the sweep result depends on the Newton path. It should be rechecked once the DC sweep loop follows `dctrcurv.c`. |
| PNP self-heating | ngspice 47 reaches a thermal-runaway solution (about 7e5 K, 30 A) for a simple PNP with `RTH=1500` at `Veb=0.7 V`. neospice reproduces it exactly. The thermal-coupling stamps in `vbicload.c` do not apply the model `type`. This is not proven to be the cause and is not a regression test. |
| Levels 4 and 9 | Both dispatch to VBIC in ngspice 47 and are covered by the initialization regression. |
| Levels 12 and 13 | Rejected with a parse error. They are not VBIC levels accepted by the reference parser. |
| Capacitance/charge queries after `.op` | Zero in neospice until a small-signal load runs; see above. |
| `DEVlimitlog` | The once-only NaN message (a static flag in `devsup.c`) prints on every occurrence. |

## Evidence

[Checkpoint 32](evidence/joss/2026-09-11-validation-32.json) retains initialization
and option probes. [Checkpoint 33](evidence/joss/2026-09-11-validation-33.json)
retains delay, startup and noise validation. These records describe their dated
revisions. See [JOSS progress](joss-progress.md) for current publication work.

A [lexical corpus scan](evidence/joss/2026-09-11-checkpoint33-vbic-corpus-scope.json)
verifies all 2,073 pinned source-file hashes and finds three numeric level-4/9
NPN/PNP cards: BFP780 and two BFQ790 declarations, with TD values of 500 fs
and 1 fs. They are nested in three subcircuits. The frozen experiment has no
direct model fixture for those declarations. Each enclosing subcircuit has a
primary and driven fixture. The [binding diagnostic](evidence/joss/2026-09-11-checkpoint33-model-binding-audit.json)
found skipped Q devices caused by mixed model syntax. The corrected parser now
instantiates one VBIC device in each wrapper (74 states at the time; the 47 layout has 86).
The lexical scan itself does not resolve expressions
or aliases. See [model-card compatibility](model-card-compatibility.md) for the
regression and the explicit unsupported-level handling.

The query, multiplier, noise-temperature and thermal-terminal leads recorded
in these checkpoints are resolved by the ngspice 47 re-migration above.
General node-IC-to-semiconductor-junction initialization still needs
coverage.
