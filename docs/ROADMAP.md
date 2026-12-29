# Roadmap

This roadmap separates delivered APIs from planned extensions and research
proposals. The [capabilities guide](capabilities.md) describes supported
behavior; the [support matrix](support-matrix.md) records reference coverage.
Release details are in [0.2.0 notes](release-0.2.md).

## Direction: one unified simulator

The long-term goal is one extensible engine for analog, digital, and mixed-signal
simulation. Easy C++ and Python APIs and parallel studies are central to that
goal. New simulation methods should share circuit data, device interfaces, and
results where their semantics permit. The SPICE engine is the foundation.
Digital and mixed-signal simulation with ngspice 47's XSPICE event semantics is
delivered. Piecewise-linear simulation is the next planned domain; a general
multi-domain scheduler and Verilog-A follow in the proposals below.

## Delivered

| Area | Current implementation | Guide |
|---|---|---|
| Native simulation | C++20 library and CLI; DC, transient, AC, noise, TF, sensitivity, pole-zero, Fourier, and measurements | [Capabilities](capabilities.md) |
| Python | nanobind bindings, NumPy results, convenience functions, typed circuit construction; release wheel targets for CPython 3.10–3.14 on Linux x86_64/ARM64 and macOS 14+ ARM64 | [Build and install](building.md) |
| Circuit API | Node/device handles, typed builders, introspection, file-based library inclusion and subcircuit instantiation | [Programmatic circuits](programmatic-hierarchy-api.md) |
| Parallel studies | Bounded worker pool, parameter/device/temperature overrides, seeded Gaussian/uniform Monte Carlo, correlation, and scalar statistics | [Parallel studies](parallel-studies.md) |
| Gradients | DC adjoint Jacobians for R/C/L and independent-source values; linear AC complex derivatives | [Adjoint gradients](adjoint-gradients.md) |
| Incremental simulation | Checked component-value updates, per-circuit symbolic caches, DC/AC re-solves, and reuse counters | [Incremental simulation](incremental-simulation.md) |
| Browser engine | Emscripten build, JavaScript API, TypeScript declarations, and Worker execution | [WebAssembly](webassembly.md) |
| Circuit Lab | Schematic and SPICE editors, nine examples, DC/AC/transient plots, probes, saved projects, and CSV export | [Circuit Lab](circuit-lab.md) |
| Digital and mixed-signal | XSPICE digital, real-valued and some analog code models, analog/digital bridges and PSpice `U` primitives in `.op`, `.dc`, AC, noise, transient, `.tf` and `.sens`; not implemented: `.control` outputs, `.pz` with code models, the remaining analog code models, `d_process`, `d_cosim`, family bridges | [Capabilities](capabilities.md#digital-and-mixed-signal-simulation) |

## Near-term priorities

### Numerical reliability and model coverage

- Extend the device/analysis/parameter coverage against ngspice 47, retaining
  original failing fixtures and comparison tolerances.
- Resolve the remaining model and [corpus](kicad-experiment.md) findings, and
  repeat the frozen corpus with each release candidate.
- Extend regression coverage for temperature, geometry, model options, noise,
  and transient behavior. Keep unsupported requests explicit.
- Prepare stable 1.0 APIs and reproducible release validation.

[JOSS progress](joss-progress.md) tracks publication work, which is separate
from product releases.

### Known analog differences to fix

These analog differences from ngspice 47 are open. Details are in
[source compatibility](source-compatibility.md#results-differ-neospice-deviations-not-yet-fixed)
and its section on
[`.tf`, `.sens`, `.pz` and `.disto`](source-compatibility.md#tf-sens-pz-and-disto-of-circuits-with-xspice-instances).

- **DC sweep scale label.** neospice labels the scale of an analog `.dc`
  plot `v1 sweep`; 47 writes `v(v-sweep)` (and `i(i-sweep)`, `temp-sweep`,
  `res-sweep`).
- **Branch-current names in nested definitions.** With `s2` defined inside
  `s1`, 47 writes `i(v.x1.v.x2.v1)` and neospice `i(v.x1.x2.v1)`.
- **`--dump-stage expand` names.** For top-level definitions 47 lists
  `v.x1.x2.v1` and neospice `v.x1.v.x2.v1`.
- **`.sens` with an XSPICE analog code model.** In an analog-only deck, 47
  ends the process when a perturbed instance makes a branch equation
  (`cktsens.c:493-498`). neospice refuses this only in circuits with event
  instances.
- **B sources that use `hertz`** in AC and noise. neospice refuses them; 47
  solves the operating point again at every frequency.
- **`.disto`.** neospice ignores the card.
- **Analog OPtran constants.** The default step and final time are 1 ulp off
  47's `100 * 1e-9` and `10 * 1e-6`
  ([impact](evidence/mixed-signal/optran-constants-analog-impact.json)).

### Measured performance

The [recorded benchmark](performance-analysis.md) measures 2.36× against ngspice
47 and 1.71× against ngspice 47 with KLU. Next steps:

- Repeat the paired benchmark for the release candidate. The recorded numbers
  are for `cf883ba`.
- Close the losses to KLU on diode-RC grids.
- Stamp devices directly into the sparse matrix instead of an intermediate matrix.
- Add a study mode that keeps the circuit between samples. Set-up per sample
  makes short op-amp studies slower than ngspice's `alter` loop
  ([results](parallel-studies.md#throughput-compared-with-ngspice-47)).

See [benchmark methods](benchmark-methods.md).

### Application and automation workflows

- Grow Circuit Lab's example library, schematic editing, and model-library
  workflows; expand browser and platform acceptance testing.
- Add streaming transient results, callbacks, and explicit stop/resume semantics.
- Extend circuit hierarchy construction with reusable in-memory subcircuit
  definitions and typed ports.
- Extend derivatives to nonlinear AC bias dependence, coupled inductors, and
  semiconductor model parameters with independent verification.
- Investigate partial restamping and transient state reuse for incremental
  simulation, with explicit invalidation and recovery contracts.

## Longer-term engineering and research

| Direction | Intended outcome | Status / design |
|---|---|---|
| More devices and analyses | Additional compact models such as BSIM-CMG and distortion analysis | Planned; [device integration](device-migration-status.md) |
| Piecewise-linear simulation | Switching-power transient engine, periodic operating point, and time-domain AC | Proposed; [PWL design](pwl-simulation-design.md) |
| Multi-domain coordination | A general scheduler for synchronized simulation domains, beyond the delivered SPICE-driven event coupling | Proposed; [unified architecture](unified-simulation-architecture.md) |
| Verilog-A | User-defined device models integrated with the device evaluation API | Proposed in the unified architecture |
| GPU acceleration | Device evaluation and sparse/batched solves for suitable large workloads | Research; crossover points must be measured |
| Learned convergence hints | Optional operating-point predictions with normal convergence checks and fallbacks | Research; [initial-guess proposal](ml-initial-guess.md) |

These proposals are design inputs, not shipped features or release commitments.
Priorities follow reproducible use cases and measured results. The existing
node-classification heuristic is implemented; the learned predictor is not.

## Contributing

See [CONTRIBUTING.md](../CONTRIBUTING.md). Changes should include a concrete
circuit or workflow, the applicable regression checks, and documentation of
public behavior. Keep the support matrix generated from tests and performance
claims linked to their experiment records.
