# Roadmap

Updated December 17, 2026. This roadmap separates delivered APIs from planned
extensions and research proposals. The [capabilities guide](capabilities.md)
describes supported behavior; the [support matrix](support-matrix.md) records
reference coverage. Release details are in [0.2.0 notes](release-0.2.md).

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
| Digital and mixed-signal | XSPICE digital and real-valued code models, analog/digital bridges and PSpice `U` primitives in `.op`, `.dc`, AC, noise, transient, `.tf` and `.sens`; not implemented: `.control` outputs, `.pz` with event instances, `d_process`, `d_cosim`, family bridges | [Capabilities](capabilities.md#digital-and-mixed-signal-simulation) |

## Near-term priorities

### Numerical reliability and model coverage

- Extend the device/analysis/parameter coverage against ngspice 47, retaining
  original failing fixtures and comparison tolerances.
- Resolve the remaining model and corpus findings, then repeat the frozen
  corpus with the final candidate and report every outcome.
- Extend regression coverage for temperature, geometry, model options, noise,
  and transient behavior. Keep unsupported requests explicit.
- Prepare stable 1.0 APIs and reproducible release validation.
- Done November 4, 2026: re-migrated the diode, VDMOS, JFET, MES, MOS1/2/3/9
  noise and models, BJT and VBIC from the pinned ngspice 47 source; ported the
  `dctrcurv.c` DC sweep loop; brought PULSE, SFFM, PWL, resistor, Z-card and
  integration-option handling to 47. Five proven ngspice 47 defects (three
  diode, two VBIC noise) are not copied. B-source `hertz` in AC and
  noise is refused (`UnsupportedInputError`) until a per-frequency
  operating-point re-solve exists.
- Done November 4, 2026: explained the NG_ONLY rise (no timeouts or
  regressions).

The [compatibility triage](corpus-mismatch-triage.md) and
[JOSS progress](joss-progress.md) retain the detailed findings. Publication
readiness additionally requires research-use evidence, attribution review,
final measurements, and author review; it is separate from shipping 0.2.0.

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
- **BSIM4 4.5.0 (BSIM4v5).** PSpice-mode level 8 models select it; the two
  `pll` examples of the ngspice tree need it.
- **`.sens` with an XSPICE analog code model.** In an analog-only deck, 47
  ends the process when a perturbed instance makes a branch equation
  (`cktsens.c:493-498`). neospice refuses this only in circuits with event
  instances.
- **`.disto`.** neospice ignores the card.
- **`mc1496` driven fixture** (`MC1496.lib`, KiCad corpus). Pin 14, loaded
  only by 100 kΩ, is 1.82 µV in neospice and 3.9 nV in 47
  ([corpus run](evidence/corpus/2026-12-14-full-run-v2/README.md)).
- **Analog OPtran constants.** The default step and final time are 1 ulp off
  47's `100 * 1e-9` and `10 * 1e-6`
  ([impact](evidence/mixed-signal/optran-constants-analog-impact.json)).

### Measured performance

- Done October 15, 2026: a 30-sample run on the 34-workload population at
  `368e4eb` measured 2.03× with neospice faster on all 34 workloads, keeping
  the raw-sample hash and numerical checks. Earlier runs: 1.95× at `b540d30`
  and 1.93× at `906930c`, each with 30 wins. Repeat it for the final release
  candidate.
- Done October 15, 2026: closed the four losses on diode RC grids
  (truncation-error store-forwarding stall, AC reuse of the operating-point
  pivot order, Newton bookkeeping). Next candidate: stamp devices directly
  into the sparse matrix instead of an intermediate matrix.
- Done October 14, 2026: parallel-study throughput against ngspice's in-session
  `alter` loop, with bit-identical reproducibility across worker counts.
  [Results](parallel-studies.md#throughput-compared-with-ngspice-47) show a
  per-sample re-setup cost that loses to `alter` on short op-amp solves.
  Add a resident-circuit study mode.
- Done November 3, 2026 (development measurements on a loaded host):
  incremental re-solve latency, adjoint scaling to 201 parameters, and the
  comparison with ngspice + KLU, archived under `docs/evidence/ieee-access/`.
  After the release benchmark, a SuiteSparse AMD port and AMD-ordered LU for
  transient and AC/noise solves target the large-matrix losses to KLU; repeat
  the release benchmark to certify them.

See [performance comparison](performance-analysis.md) and
[benchmark methods](benchmark-methods.md).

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
