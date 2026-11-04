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

In `SPA11N60CFD_L0`, source stepping diverges near source fraction 0.741497,
after 41 matching nonzero trial decisions. Failed-source iterates differ before
transient operating-point fallback. Diagnose the state transfer and resulting
stationary solution. A successful fallback alone does not prove a valid DC
solution or an independently checked KCL residual.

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
parameters were given, accepts `PERIM` and `OFF`, and rejects the unsupported
level 3 metal/poly capacitor geometry (`LM`, `LP`, `WM`, `WP`) and `THERMAL`.
The builder honors `area`, `pj`, `perim`, `w`, `l`, `m` and `off`.

Regressions:

- `InstanceGeometryOperatingPointNgspice47` runs
  `tests/circuits/diode_instance_geometry.cir` with the standard comparator
  (1e-3, floor 1e-9). Before the fix, it showed errors of 50%, 35%, 52% and
  11%. Now the worst error is 7.9e-7.
- `RegistryGeometryMatchesNetlistNgspice47`.
- `Level2ModelRejectedLikeNgspice47`.

### Pre-47 diode translation (open)

The diode adapter (`src/devices/dio/`) is a translation of pre-47 ngspice
sources. Measured by normalized line differences, `dioload.c` is 279 lines from
the ngspice 42 source and 654 lines from the ngspice 47 source. The setup,
temperature and noise files show the same pattern. ngspice 47 introduced
changes that this code lacks:

- A separate sidewall junction voltage with its own critical voltage and
  limiting.
- Per-use multiplication by `M` instead of folding `M` into area and
  perimeter in `diosetup.c`.
- A changed breakdown-current computation.
- Reverse-recovery and self-heating terms.

The measured effects are:

- With `M` not equal to 1, operating points differ from ngspice 47 by about
  0.7–2%. For example, with `ISR`, `M=2` and `M=3`, the area-scaled currents
  scale by `M` squared in neospice.
- A sidewall-dominated junction converges 2.5e-7 V away from ngspice 47
  (D5 in the geometry deck).

The remedy is to re-migrate the diode from the pinned 47 source with
`tools/ngspice_migrate` and the `dio` descriptor, not to patch individual
formulas. Until then, multiplicity `M` other than 1 and sidewall-dominated
diodes are not certified.

### Remaining

- The full supported option and temperature matrix needs review after the
  re-migration.

Keep original models, fixtures, and comparison tolerances during diagnosis.
[Recorded evidence](evidence/joss/2026-09-11-validation-29.json) identifies the
family run and regression inputs.
