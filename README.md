# neospice

[![CI](https://github.com/razorback16/neospice/actions/workflows/ci.yml/badge.svg)](https://github.com/razorback16/neospice/actions/workflows/ci.yml)
[![PyPI](https://img.shields.io/pypi/v/neospice.svg)](https://pypi.org/project/neospice/)

**A programmable SPICE engine for C++, Python, and your browser.**

[Open Circuit Lab](https://razorback16.github.io/neospice/) · [Documentation](docs/README.md) · [Roadmap](docs/ROADMAP.md)

neospice is an open-source C++20 circuit simulator based on Berkeley SPICE3 and
ngspice. Build circuits through simple APIs, run parallel studies, and use the
results in your design tools.

It runs **about 2× faster than ngspice 47** on our 42-workload paired benchmark
(2.36× geometric mean, and 1.71× against ngspice's optional KLU solver), with every
timed result checked against ngspice's output. [Benchmark details](#performance).

[Try Circuit Lab](https://razorback16.github.io/neospice/) to draw and simulate
circuits locally in your browser without installation.

## Project goals

Make circuit simulation easy to embed, automate, and extend.
The long-term goal is **one unified simulator for analog, digital, and
mixed-signal circuits**, with shared APIs and circuit data.

The SPICE engine provides the foundation for additional simulation methods,
device models, and interactive design tools.

## Current support

- **Analyses:** DC operating point and sweeps, transient, AC, noise, transfer
  function, sensitivity, pole-zero, Fourier/THD, and measurements. Transfer
  function, sensitivity, pole-zero and Fourier are implemented but not
  reference-verified per device.
- **Devices:** every device model of a default ngspice 47 build: passives,
  sources, switches, lossless, lossy and coupled transmission lines, diodes,
  BJTs (Gummel-Poon, VBIC, HICUM 2), JFETs, MESFETs and HFETs, MOS1/2/3/6/9,
  BSIM1 to BSIM4, SOI MOSFETs, HiSIM, and VDMOS. The `V` cells of the generated
  [support matrix](docs/support-matrix.md) (177 of 360 device/analysis cells)
  are reference-verified against ngspice 47.
- **Digital and mixed-signal:** XSPICE digital and analog code models,
  analog/digital bridges and PSpice `U` primitives with ngspice 47's event semantics
  ([details](docs/capabilities.md#digital-and-mixed-signal-simulation)).
- **Netlists:** parameters, expressions, functions, subcircuits, model libraries,
  waveforms, `.step`, `.measure`, and SPICE raw output.
- **Automation:** parallel sweeps, seeded Monte Carlo, DC adjoint gradients,
  linear AC gradients, and incremental DC/AC simulation.
- **Circuit Lab:** schematic editing with analog and digital parts, eighteen example
  circuits, waveform and logic plots, probes, parameter controls, saved projects,
  and CSV export.

See the [capabilities guide](docs/capabilities.md) for model and API details.

## Why choose neospice over ngspice?

neospice combines typed APIs, parallel studies, and browser simulation in one project.

| Area | neospice | ngspice |
|---|---|---|
| C++ and Python | Typed circuit objects, NumPy results, and gradient APIs | [Shared-library API](https://ngspice.sourceforge.io/shared.html) with callbacks and wrappers such as PySpice |
| Parallel studies | Built-in sweeps and seeded Monte Carlo through one API | [Multiple library instances](https://ngspice.sourceforge.io/parallel.html) managed by a host application |
| Interactive design | Circuit Lab runs locally in your browser | [CLI and control scripts](https://ngspice.sourceforge.io/ngspice-control-language-tutorial.html), plus external GUIs such as KiCad |
| Device extensions | Modular C++20 device interface | [Compiled Verilog-A models through OSDI](https://ngspice.sourceforge.io/osdi.html) |
| [Recorded benchmark](#performance) | **About 2× faster** (2.36× geometric mean across 42 workloads) | ngspice 47 reference timing |

## Performance

The [November 11, 2026 benchmark](docs/evidence/ieee-access/2026-11-11-benchmark/README.md)
ran 30 paired samples per workload at commit `cf883ba` on an Apple M3 Ultra.
Every timed run must match ngspice's output within the documented error thresholds.

| ngspice 47 solver | Workloads accepted | Geometric-mean speedup | neospice faster |
|---|---:|---:|---:|
| Sparse (default) | 42 of 42 | **2.36×** | 40 |
| KLU (optional) | 38 of 42 | **1.71×** | 33 |

neospice is slower on some circuits: against KLU, on diode-RC grids by up to
about a factor of two. See [performance analysis](docs/performance-analysis.md)
for every workload.

## Verification

Our verification harness compares neospice with **ngspice 47** at several levels:

- **Devices and circuits:** DC, sweeps, AC, transient waveforms, and noise, for
  the cells marked `V` in the [support matrix](docs/support-matrix.md).
- **Model libraries:** 34,907 generated KiCad operating-point cases, digital parts included,
  with results and diagnostics for each case. The [latest run](docs/kicad-experiment.md#recorded-experiments)
  has no unexplained mismatch; differences with a known reason and the 89 cases
  with PSpice digital interface devices are reported separately.
- **Browser:** Circuit Lab examples at their default settings and current probes.
- **Performance:** numerical checks for every measured pair.

Analytical tests provide independent checks. Regression tests preserve reproduced
failures and check fixes. See the [harness guide](docs/validation-methods.md#verification-harness)
and [support matrix](docs/support-matrix.md).

In the [recorded sanitizer run](docs/validation-methods.md#memory-checks),
all reported leaks came from ngspice library paths. The report attributed none to neospice.

## Use from Python

```sh
python -m pip install neospice
```

```python
import neospice as ns

circuit = ns.Circuit()
circuit.V("V1", "in", "0", 10.0)
circuit.R("R1", "in", "out", 1000.0)
circuit.R("R2", "out", "0", 1000.0)

result = ns.Simulator().run_dc(circuit)
print(result.voltage("out"))  # 5.0
```

The APIs also accept SPICE netlists. See the [API guide](docs/programmatic-hierarchy-api.md)
or the [C++ and CLI build guide](docs/building.md).

## Roadmap

Near-term work expands model coverage, improves speed, and develops the APIs
and Circuit Lab. The path toward a unified simulator adds piecewise-linear
simulation, multi-domain coordination, and Verilog-A models.
Further plans include streaming results, GPU support, and learned convergence
hints. See the [roadmap](docs/ROADMAP.md).

## Documentation and contributing

Read the [documentation](docs/README.md) and [contribution guide](CONTRIBUTING.md).
Contributions to models, APIs, tests, examples, and documentation are welcome.
Include a minimal netlist and reproduction steps with bug reports.

## License and credits

Original contributions use the [MIT license](LICENSE). Derived code retains
its upstream notices and terms. Credits include Berkeley SPICE3, ngspice,
Sparse 1.3 and SuiteSparse AMD. The binary wheels also bundle OpenBLAS, the
GCC runtime libraries and other native libraries; their licenses are in
[THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt).
See [CREDITS.md](CREDITS.md) and [NOTICE](NOTICE).
