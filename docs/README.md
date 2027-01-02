# Documentation

Use neospice through [Circuit Lab](https://razorback16.github.io/neospice/),
Python, C++, the CLI, or JavaScript.

## Start here

| Task | Guide |
|---|---|
| Install, build, and test | [Building neospice](building.md) |
| Draw and simulate in the browser | [Circuit Lab](circuit-lab.md) |
| Build circuits in Python or C++ | [Programmatic circuits](programmatic-hierarchy-api.md) |
| Check analyses and models | [Capabilities](capabilities.md) · [Support matrix](support-matrix.md) |
| Read release changes | [Changelog](../CHANGELOG.md), [0.4 release](release-0.4.md), [0.3 releases](release-0.3.md), [0.2.0 release](release-0.2.md) |

## Simulation workflows

- [Parallel sweeps and Monte Carlo](parallel-studies.md)
- [Adjoint gradients](adjoint-gradients.md)
- [Incremental DC and AC simulation](incremental-simulation.md)
- [WebAssembly and JavaScript/TypeScript](webassembly.md)
- [Optimization example](../examples/optimization/adjoint_divider.py)
- [Filter design case study](../examples/filter_design/README.md): gradients, tuning and yield compared with ngspice 47

## Performance and compatibility

- [Performance compared with ngspice](performance-analysis.md)
- [Benchmark methods](benchmark-methods.md)
- [ngspice 47 setup](ngspice47-reference.md) and [validation methods](validation-methods.md)
- [Fuzzing the netlist front end](fuzzing.md)
- [Model cards](model-card-compatibility.md) and [sources and frequency grids](source-compatibility.md)
- [VBIC](vbic-compatibility.md), [HICUM](hicum2-compatibility.md) and [VDMOS](vdmos-compatibility.md) compatibility
- [KiCad corpus experiment](kicad-experiment.md): method and latest results
- Findings: [diode/CoolMOS](diode-coolmos-investigation.md),
  [RFF70N06](rff70n06-investigation.md), and [TLV3201](tlv3201-validation.md)

## Development and plans

- [Contributing](../CONTRIBUTING.md), [roadmap](ROADMAP.md), and [architecture](neospice-design.md)
- [Device integration](device-migration-status.md) and [sparse solver](sparse-lu/implementation-details.md)
- [Mixed-signal architecture](mixed-signal-architecture.md) (implemented)
- Design proposals: [PWL](pwl-simulation-design.md),
  [unified simulation](unified-simulation-architecture.md), and [learned initial guesses](ml-initial-guess.md)
- [PSpice language reference](pspice-model-language-specification.md)
- [Credits](../CREDITS.md), [NOTICE](../NOTICE), and [license](../LICENSE)

## Research and publication

The [paper guide](../paper/README.md), [JOSS goal](joss-readiness-goal.md),
[readiness status](joss-progress.md), and [requirements checklist](joss-requirements-checklist.md)
track publication work. Supporting records cover [attribution](joss-attribution-audit.md),
[author information](joss-author-information.md), [public history](joss-public-history.md),
and [simulator positioning](industry-comparison.md).

Dated experiment records are under `evidence/`: the
[digital and mixed-signal gates](evidence/mixed-signal/README.md), the
[paper evidence](evidence/ieee-access/README.md) and the
[KiCad corpus runs](kicad-experiment.md#recorded-experiments). Each applies to its
recorded inputs and revision.
