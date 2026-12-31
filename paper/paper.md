---
title: 'neospice: A SPICE circuit simulator as a C++ and Python library'
tags:
  - C++
  - Python
  - circuit simulation
  - SPICE
  - mixed-signal simulation
  - sensitivity analysis
  - Monte Carlo
authors:
  - name: Subhagato Dutta
    orcid: 0009-0007-7724-8863
    affiliation: 1
affiliations:
  - name: Independent Researcher (alumnus of Carnegie Mellon University), United States
    index: 1
date: 28 December 2026
bibliography: paper.bib
---

<!-- NOT READY TO SUBMIT while any "AUTHOR TO COMPLETE" marker remains.
Only the author can supply these facts. Evidence for every claim: README.md. -->

# Summary

Electronic circuits are tested in simulation before they are built. The common
language for this is SPICE: a text file, the netlist, lists the components of a
circuit, and manufacturers publish models of their parts in the same form. A
simulator turns the netlist into a system of nonlinear differential equations
[@ho1975mna; @nagel1975spice2] and computes how the circuit behaves.

`neospice` is a SPICE simulator in the form of a library, for programs that
simulate a circuit many times while they change it. A C++ or Python program loads
a netlist or builds a circuit in code, changes component values, computes
derivatives, runs thousands of variants in parallel and reads the results as
arrays. The engine handles analog, digital and mixed-signal circuits, from
simple filters to the transistor models used in chip design. It installs with
`pip`, has a command-line program and, compiled to WebAssembly, runs a schematic
editor in the browser.

# Statement of need

Circuit simulation is often one step inside a larger program. Such a program
estimates production yield, sizes a circuit with an optimizer or generates
training data, and it simulates almost the same circuit thousands of times. SPICE
programs grew from a different use: read one netlist, simulate it and write the
results. They can be scripted, but the program around them has to manage sessions or
processes, distribute the work and estimate derivatives by repeated simulation.

`neospice` is for researchers and engineers who write these programs, and for
developers of simulation methods who need an engine that is small enough to
change. The operations of such a loop are part of its interface:

```python
sim = neospice.Simulator()
circuit = sim.load("filter.cir")
for value in candidates:
    circuit.update_param("c1", value)
    response = sim.re_solve_ac(circuit, ACMode.DEC, 10, 1e5, 1e7)

gradient = sim.sensitivity_ac(circuit, ["v(out)"], ["l1", "c1"], [1e5, 1e6])
batch = neospice.monte_carlo("filter.cir", variations, n=10_000, seed=1)
```

Each pass through the loop reuses the matrix structure of the pass before. The
gradient comes from the adjoint method [@director1969adjoint]: one extra linear
solve per output and frequency, however many components there are. The samples of
a seeded batch run on all cores and are bit-identical for any number of threads
on one platform. Results and samples carry their convergence status or error, so
a program can detect a failed simulation.

# State of the field

ngspice [@ngspice47] is the maintained open-source descendant of Berkeley SPICE3
[@quarles1989] and covers a wide range of devices, analyses and netlist dialects. It
can be loaded as a shared library [@ngspice_shared], which takes commands for one
current circuit; to run circuits in parallel, a program loads several copies of the
library [@ngspice_parallel]. Xyce [@xyce_users_guide] targets very large circuits
on parallel computers. It offers adjoint sensitivities for DC, AC and
transient analysis and has C and Python interfaces [@xyce_interface]. Gnucap
[@gnucap] and VACASK [@vacask] are independent C++ simulators; VACASK builds on
compiled Verilog-A models and has its own input language. PySpice [@pyspice] and
Qucs-S [@qucs_s] are front ends to existing engines. circulax [@circulax] is
differentiable throughout because it is written in JAX. Its circuits and
components are defined in Python instead of SPICE netlists.

`neospice` combines two sides: it reads the SPICE and PSpice libraries that
manufacturers publish, and it gives a program direct control over circuits, solver
state and gradients. This control is a property of a simulator's core. It needs
circuits that own all their state and matrix factorizations that outlive an
analysis. ngspice is organized around global state, and adding this to it would have
meant restructuring it. Xyce is built on the Trilinos libraries for parallel
computers, which does not fit a small engine that installs with `pip` and runs in
a browser. The device models are a different matter. They are mature and trusted, so
`neospice` translates them from the ngspice source.

Other tools remain the better choice for some work. `neospice` cannot compile
Verilog-A models, which ngspice, Xyce and VACASK support, and it does not distribute
one large circuit over many processors. Its gradients cover the operating point
and linear AC circuits, with respect to component and source values. Transient
gradients and derivatives of transistor model parameters are not available.

# Software design

**A circuit owns its state.** A `Circuit` object holds its devices, models,
solver workspace and random seed. Its topology is fixed after loading, and
values change only through checked updates. Circuits can therefore run in
separate threads without locks, and a solver can keep what it computed. The
price is repeated setup: each sample of a batch expands its subcircuits again.
When a single solve is short, this can take longer than changing a value in one
circuit that is already loaded.

**The order of elimination can change the answer.** A nonlinear circuit can have
several valid operating points, and the order in which the linear solver eliminates
unknowns can decide which one Newton's method finds. `neospice` therefore finds
operating points of nonlinear circuits with the pivoting strategy of SPICE3's Sparse 1.3
[@kundert_sparse], so that this choice follows SPICE. Once the operating point is known, or when the
circuit is linear, larger systems switch to a fill-reducing
ordering
[@amestoy1996amd; @amestoy2004amd837]. Large circuits gain
speed there with little risk of landing on a different solution.

**Device models are translated by a tool.** The tool converts the C code of an
ngspice device into a C++ class. In the 32 models that it can regenerate from
ngspice 47, 91% of the lines are its unchanged output. Each model can be traced
to its origin and updated with it, and a new device needs only a short
description and the parts that the tool cannot derive.

**ngspice serves as the test reference.** Continuous integration
builds a pinned ngspice 47 and compares operating points, sweeps, waveforms,
frequency responses and noise with it. A table generated from the tests lists
which device and analysis combinations are covered: 177 of 360. Analytical tests
check behavior without ngspice. The
transfer-function, pole-zero, Fourier and finite-difference sensitivity analyses
have no such test for each device.

A larger test uses real parts. The KiCad Spice Library [@kicad_spice_library]
collects model files from many manufacturers. For each of 34,818 model
declarations in it, a script writes a small test circuit, and both programs
compute the operating point. Subcircuit models are also extracted from their file
and driven by a source, because a part without a signal can agree trivially.
Both programs solve 25,784 of these driven circuits, and 25,776 agree within 0.1%
(plus 1 µV or 1 nA). Three of the other eight meet a known ngspice defect. In the
remaining five, ngspice's own result moves past the tolerance, or fails, when
component values change by one part in a million. Neither program solves 4,590
driven circuits, mostly because the files use other dialects or are incomplete.

# Research impact statement

**What it makes practical.** We measured version 0.3.0 against ngspice 47 on an
Apple M3 Ultra, with both programs running as libraries in one process
(\autoref{fig:measurements}). The scripts and raw data are in the repository
[@neospice_evidence].

- *Gradients.* For a filter with 201 components, all derivatives at 21
  frequencies take 0.69 ms. Finite differences in ngspice take 106 times as
  long. The results agree with ngspice's own sensitivity analysis to 2.3e-10.
- *Repeated solves.* After one resistor changes in a mesh of about 5,000
  nodes, the new solution takes 4.3 ms, 67 times faster than in ngspice. For
  a ladder of 1,000 diodes, which needs a new Newton iteration, `neospice` takes 13% longer.
- *Single simulations.* `neospice` is faster on all 42 benchmark circuits, by 1.05
  to 27 times and by 2.4 times in the geometric mean. With ngspice's optional KLU
  solver [@davis2010klu] the mean is 1.8 times on the 38 circuits that qualify,
  and `neospice` is slower on four of them, all grids of diodes and RC elements,
  by up to a factor of two.
- *Published libraries.* 1,795 parts of the KiCad library can be simulated from the
  file as shipped, where ngspice stops with an error. Each gives the same result
  in both programs once the part is extracted from the file.

![Speed of neospice 0.3.0 compared with ngspice 47. (a) Time to compute the
derivatives of a filter's output with respect to every component value. The
ngspice `.sens` command also computes derivatives that were not requested. (b) Ratio
of the median run times for 42 circuits, from 30 paired runs each.\label{fig:measurements}](figures/measurements.pdf)

**Reuse by other projects.** Two projects outside `neospice` build on its circuits.
The Circuit Reference Suite [@circuit_reference_suite], a collection for comparing
simulators such as ngspice, Xyce and VACASK, redistributes 209 `neospice`
netlists. RSpice [@rspice], a simulator written in Rust, recreates the workloads
of our benchmark in its own benchmark tool and uses them by default for paired
timing. Both reuse the circuits and not the engine.

**AUTHOR TO COMPLETE: research use of the engine.** *State one research or
engineering task in which the simulator was used, the analyses run, and the
result, with a citation if one exists.*

# AI usage disclosure

AI coding agents, OpenAI Codex and Anthropic Claude Code, wrote essentially all
of the software, including the translation tool, the engine core, the
hand-written parts of the device models, most tests and the documentation. They
also drafted this paper from the repository's records. The author set the goal,
chose the reference simulator and made the architecture decisions, and
spot-checked designs, key parts of the code and results. Correctness was checked
by the comparisons with ngspice 47 described above, by analytical tests, and by
fuzzing and sanitizer runs.

**AUTHOR TO COMPLETE:** *models and versions with periods of use; and the review
statement that JOSS requires, only as far as it is true.*

# Acknowledgements

`neospice` builds on the work of the Berkeley SPICE, ngspice, Sparse and
SuiteSparse authors and of the device-model developers credited in the
repository.

**AUTHOR TO COMPLETE:** *funding sources, or a statement that there were none.*

# References
