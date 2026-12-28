# Changelog

Notable changes per release. Dates are year-month-day.

## Unreleased

Changes on `main` since 0.2.0.

### Added

- AMD-ordered sparse LU, selected for linear circuits, transient stepping, AC
  and noise at 256 or more unknowns, with a port of the SuiteSparse AMD ordering.
- VDMOS AC analysis. VDMOS noise is refused with an error.
- `.if`/`.elseif`/`.else`/`.endif` blocks and PSpice `OPTIONAL:` subcircuit nodes.
- Two fuzzing targets for the netlist front end.

### Changed

- Device models are migrated again from the ngspice 47 source, including the
  diode, BJT, VBIC, JFET, MOS, BSIM, BSIMSOI, HiSIM2 and VDMOS models.
- Operating-point recovery, transient step control, E/G `TABLE` and `FREQ`
  sources, and PSpice `VSWITCH` and `ISWITCH` models follow ngspice 47.
- Sweep samples share one parsed netlist.
- A defective line at the top level of a library file gives a warning when the
  simulated circuit does not need it.

### Fixed

- Unsupported input that was ignored is now refused with an error, for example
  `.control` blocks, unsupported model versions and unknown source parameters.
- The brackets of a PSpice substrate node (`Q1 c b e [sub] model`) are removed
  before subcircuit expansion and only in PSpice mode, as in ngspice 47.
- Eight defects found by fuzzing.

## 0.2.0 (2026-10-06)

Circuit Lab, parallel studies, adjoint gradients and incremental solves. See the
[0.2.0 release notes](docs/release-0.2.md).

## 0.1.0

First release on PyPI.
