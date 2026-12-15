# Roadmap

Updated October 6, 2026. This roadmap separates delivered APIs from planned
extensions and research proposals. The [capabilities guide](capabilities.md)
describes supported behavior; the [support matrix](support-matrix.md) records
reference coverage. Release details are in [0.2.0 notes](release-0.2.md).

## Direction: one unified simulator

The long-term goal is one extensible engine for analog, digital, and mixed-signal
simulation. Easy C++ and Python APIs and parallel studies are central to that
goal. New simulation methods should share circuit data, device interfaces, and
results where their semantics permit. The current SPICE engine is the foundation.
PWL, digital events, and mixed-signal coordination are the next simulation domains
in the design proposals below.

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
- Done December 12, 2026 (branch `mixed-signal`, phase 2): digital `.op` in
  an event engine. PSpice `U` primitives are translated as ngspice 47 does,
  XSPICE `A` cards are parsed and bound with 47's grammar, and the digital
  code models and automatic bridges run for `.op`. ngspice 47's
  `inp_casefix` and UTF-8 check are ported. Against frozen ngspice 47 results
  for the 2,295 KiCad cases with digital devices, every fixture is an exact
  match or fails where 47 fails; none differs. The corpus scope now excludes
  only the 89 cases with PSpice digital interface devices (`DGTLNET=`).
- Done December 13, 2026 (branch `mixed-signal`, phase 3): digital and
  mixed-signal transient. The event phase, hybrid calls, step rejection with
  backup, breakpoints, OPtran and `d_osc` follow `dctran.c` and `optran.c`;
  `gain` and `summer` run as MIF devices. All 150 transient reference cases are
  exact matches against ngspice 47, as are 32 of the 35 dedicated fixtures and
  examples (the other 3 fail where 47 fails), and the kernel replays every
  transient golden exactly.
- Done December 13, 2026 (branch `mixed-signal`, phase 6): `.dc`, AC, noise,
  `.tf` and `.sens` of circuits with event instances; the code models
  `d_source`, `d_state`, `d_ram` (with 47's data-file lookup), `d_fdiv`,
  `d_lut`, `d_genlut`, `d_pwm`, `d_to_real`, `real_delay`, `real_gain` and
  `real_to_v` (34 event models); real and int event nodes; `eprint`
  (`--eprint`, API and Python); the `keepopinfo` operating-point plot of AC,
  noise and `.pz`. Against ngspice 47, the 241 event `.dc`, AC and noise cases
  (fixtures and the reference sets derived from the 150 transient parts) give
  105 exact matches, 132 reference defects, 3 failure parities and 1 excluded
  `hertz` case; the 211 transient cases, now with ten ngspice example decks,
  give 208 exact matches and 3 failure parities; none differs. Not
  implemented: `.control` and its outputs (`eprvcd`, `edisplay`, `esave`),
  `.pz` and `hertz` with event instances, `d_process`, `d_cosim`, family
  bridges; the XSPICE options (`ramptime`, `xtrtol` and the convergence ones)
  are not applied in decks without event instances.
- Follow-ups for `main` found on the mixed-signal branch (analog paths, not
  changed there):
  - the scale of an analog `.dc` plot is labelled `v1 sweep`; 47 writes
    `v(v-sweep)` (and `i(i-sweep)`, `temp-sweep`, `res-sweep`);
  - branch-current names in nested definitions: with `s2` defined inside
    `s1`, 47 writes `i(v.x1.v.x2.v1)` and neospice `i(v.x1.x2.v1)`;
  - the `--dump-stage expand` listing names: 47 lists `v.x1.x2.v1` for
    top-level definitions, neospice `v.x1.v.x2.v1`;
  - BSIM4 4.5.0 (BSIM4v5), which PSpice-mode level 8 models select; the two
    `pll` examples of the ngspice tree wait for it;
  - `.sens` of an analog-only deck with an XSPICE analog code model: 47 ends
    the process when a perturbed instance makes a branch equation in its
    second `DEVsetup` (`cktsens.c:493-498`); neospice applies that refusal
    only to circuits with event instances;
  - `.disto`, which neospice ignores;
  - `mc1496` (`MC1496.lib`), driven fixture of the KiCad corpus: pin 14,
    loaded only by 100 kΩ, is 1.82 µV in neospice and 3.9 nV in 47
    (`docs/evidence/corpus/2026-12-14-full-run-v2/`);
  - the analog OPtran's default step and final time, 1 ulp off 47's
    `100 * 1e-9` and `10 * 1e-6`
    (`docs/evidence/mixed-signal/optran-constants-analog-impact.json`).
  The naming and OPtran items are described in
  [source compatibility](source-compatibility.md), "Results differ: neospice
  deviations not yet fixed"; `.sens` and `.disto` in its section on `.tf`,
  `.sens`, `.pz` and `.disto`.

The [compatibility triage](corpus-mismatch-triage.md) and
[JOSS progress](joss-progress.md) retain the detailed findings. Publication
readiness additionally requires research-use evidence, attribution review,
final measurements, and author review; it is separate from shipping 0.2.0.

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
| Digital event simulation | Logic primitives, delayed events, and digital waveforms | `.op`, `.dc`, AC, noise, transient, `.tf` and `.sens` implemented with 34 event models (branch `mixed-signal`); `.control` outputs, `d_process` and `d_cosim` not implemented; [mixed-signal architecture](mixed-signal-architecture.md) |
| Mixed-signal coordination | Analog/digital boundary devices and synchronized simulation domains | Analog/digital and real/analog bridges and the SPICE-driven event coupling are implemented for every analysis but `.pz`; a general multi-domain scheduler is proposed; [unified architecture](unified-simulation-architecture.md) |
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
