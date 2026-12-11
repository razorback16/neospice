---
title: 'neospice: A SPICE circuit simulator as a C++ and Python library for parameter studies, gradients and repeated solves'
tags:
  - C++
  - Python
  - circuit simulation
  - SPICE
  - sensitivity analysis
  - Monte Carlo
authors:
  - name: Subhagato Dutta
    orcid: 0009-0007-7724-8863
    affiliation: 1
affiliations:
  - name: Carnegie Mellon University, United States
    index: 1
date: 11 December 2026
bibliography: paper.bib
---

<!-- NOT READY TO SUBMIT while any "AUTHOR TO COMPLETE" marker remains.
Only the author can supply these facts. Evidence for every claim: README.md. -->

# Summary

Engineers and researchers test an electronic circuit in simulation before they
build it. The common language for this is SPICE: a text file, the netlist, lists
the components, and manufacturers publish models of their parts in the same
form. A simulator turns the netlist into a system of nonlinear differential
equations [@ho1975mna; @nagel1975spice2] and computes its steady state, its
response over time or frequency, and its noise.

`neospice` is an analog circuit simulator built as a library. A C++ or Python
program loads a netlist or builds a circuit through an API, runs it, changes
component values, runs it again, asks for derivatives, or distributes thousands
of variants over the processor cores. The same engine has a command-line program
and a WebAssembly build, which runs a schematic editor in the browser. It
includes the Berkeley device models that manufacturer libraries are written for,
from diodes and bipolar transistors to BSIM4 and BSIMSOI.

# Statement of need

Circuit simulation is increasingly a step inside a larger program. Yield
estimation, design-space exploration, gradient-based sizing and the generation
of training data each call a simulator thousands of times. The intended users
are researchers and engineers who write such programs around analog circuits, and
developers of simulation algorithms who need a compact engine to modify.

These users need several circuits alive in one process, results that do not
depend on how work is scheduled, repeated solves that keep what did not change,
derivatives whose cost does not grow with the number of parameters, and failures
that a program can detect. They also need the manufacturer models they already
have, which are written for SPICE and PSpice. `neospice` provides these together:

- `sweep` and `monte_carlo` parse a netlist once and run seeded batches on a
  worker pool. Results are bit-identical from 1 to 24 workers on one platform.
- `sensitivity` and `sensitivity_ac` return adjoint gradients
  [@director1969adjoint]: one transpose solve per output, and per frequency for
  linear AC circuits, for any number of component values.
- `re_solve` reuses the symbolic factorization after a component value changes.
- Every result carries a convergence status, and known unsupported devices and
  analyses raise errors.

# State of the field

ngspice [@ngspice47] is the maintained open-source descendant of SPICE3
[@quarles1989] and has broad device and analysis coverage. It can be embedded as a
shared library [@ngspice_shared], but it works through commands on one current
circuit, and its documented route to parallel simulation from a host program is
to load several copies of the library [@ngspice_parallel]. Xyce is designed for
large parallel simulations [@xyce_users_guide] and has a C interface and Python
wrappers [@xyce_interface]. Gnucap [@gnucap] and VACASK [@vacask] are
independent C++ simulators. VACASK uses compiled Verilog-A models and its own
input language. PySpice [@pyspice] and Qucs-S [@qucs_s] drive existing engines.

`neospice` is a separate engine because the features above belong to a
simulator's core and not to its interface. Circuits that own all their state,
factorizations that outlive an analysis, and access to the factored Jacobian for
adjoint solves conflict with a program organized around one global circuit.
Contributing them to ngspice would have meant restructuring it. The device models are a
different matter: they are mature and widely trusted, so `neospice` translates
them from the ngspice source and does not reinvent them. The cost of this choice
is a smaller feature set. `neospice` has no Verilog-A compiler and no digital
simulation yet, and users who need them should use the tools above.

# Software design

**Circuits own their state.** A `Circuit` holds its devices, model cards, solver
workspaces and random seed. After it is finalized its topology is fixed, and
only checked value updates are allowed. This makes circuits independent across
threads and makes reuse safe. The cost is memory and repeated work: each sample
of a study expands its subcircuits again. For short solves this cost can dominate: in an AC
study of an op-amp macromodel, 24 ngspice sessions that altered a loaded circuit
were faster than 24 `neospice` workers.

**The solver follows the physics.** A nonlinear circuit can have several valid
operating points, and the elimination order can decide which one Newton's method
finds. Operating points of nonlinear circuits therefore use the pivoting strategy
of SPICE3's Sparse 1.3 [@kundert_sparse]. Once the operating point is fixed, or
when the circuit is linear, systems of 256 or more unknowns use a fill-reducing
approximate minimum degree ordering [@amestoy1996amd; @amestoy2004amd837]. Large
circuits gain speed without a silent change of solution.

**Models are translated, not rewritten.** A tool in the repository converts
ngspice's C device code to C++ device classes. For the 19 device types it
handles, 91% of the committed lines are its unchanged output, so each model can
be traced to its source and updated with it.

**Correctness is tested against an external reference.** Continuous integration
builds a pinned ngspice 47 and compares operating points, sweeps, waveforms,
frequency responses and noise with it. A support matrix generated from these
tests states which device and analysis combinations are verified (94 of 207) and
which are not. Transfer-function, pole-zero, Fourier and finite-difference
sensitivity analyses have no per-device reference tests.

# Research impact statement

**Reuse by other simulator projects.** Two projects outside `neospice` already
use its test and benchmark circuits. The Circuit Reference Suite
[@circuit_reference_suite], a collection for comparing circuit simulators under
equal conditions, redistributes 209 `neospice` netlists, credited and with file
hashes, and runs simulators such as ngspice, Xyce and VACASK on circuits from
its collection. RSpice [@rspice], a simulator written in Rust, has a benchmark
suite named `neospice` that regenerates the shapes of our 34-workload benchmark,
with a substitute for the op-amp models it cannot redistribute. It is the default
suite of RSpice's paired timing command, and two RSpice device tests take their
circuits from `neospice`. Both projects reuse the circuits and the workload
design; neither runs the `neospice` engine.

**AUTHOR TO COMPLETE: research use of the engine.** *State one research or
engineering task in which the simulator was used, the analyses run, and the
result, with a citation if one exists.*

**Measured benefit.** All figures below come from one tagged revision, with
scripts and raw data in the repository [@neospice_evidence], on an Apple M3 Ultra
and against ngspice 47.

- *Gradients.* For a filter with 201 component values, the adjoint AC gradient
  took 0.70 ms. Finite differences in ngspice took 105 times as long, and its
  `.sens` command, which also differentiates parameters that were not requested,
  413 times. The gradients agree with `.sens` to 2.3e-10.
- *Repeated solves.* After one resistor changes, re-solving resistor meshes of
  about 1,000 and 5,000 nodes is 21 and 70 times faster than `alter` and a rerun
  in ngspice. A diode ladder was slower (0.79 times).
- *Single simulations.* Over 42 paired workloads the geometric-mean speedup is
  2.36 over ngspice with its default solver; `neospice` was slower on two. With
  ngspice's optional KLU solver [@davis2010klu] the speedup is 1.71 over the 38
  workloads that qualified; `neospice` was slower on five, all grids of diodes
  and RC elements, by up to about a factor of two.
- *Manufacturer libraries.* We ran operating points for 32,677 model declarations
  from the KiCad Spice Library [@kicad_spice_library], leaving out those that
  need PSpice digital primitives. Where both simulators solved a library as
  shipped, they agreed within 0.1% (plus 1 µV or 1 nA) on 20,938 of 20,941 cases.
  Parts without a stimulus can agree trivially, so the subcircuits were also
  isolated and driven: 23,541 of 23,558 agreed. In 2,362 further cases ngspice
  stops on the library as shipped while `neospice` simulates the part, usually
  with a warning about the skipped text; each agrees with ngspice once isolated.
  Neither simulator runs 6,987 cases as shipped, chiefly because of other
  dialects, the library's structure or missing definitions.

The frozen corpus definition, the paired benchmark and the comparison harness are
reusable by other simulator developers, as the two projects above show for the
circuits.

# AI usage disclosure

AI coding agents, OpenAI Codex and Anthropic Claude Code, wrote essentially all
of the software, including the translation tool, the engine core, the
hand-written parts of the device models, most tests and the documentation. They
also drafted this paper from the repository's records. The author set the goal,
chose the reference simulator and made the architecture decisions, and
spot-checked designs, key parts of the code and results. Correctness was checked
by the tests and corpus comparisons against ngspice 47 described above, by
analytical tests, and by fuzzing and sanitizer runs.

**AUTHOR TO COMPLETE:** *models and versions with periods of use; and the review
statement that JOSS requires, only as far as it is true.*

# Acknowledgements

`neospice` builds on the work of the Berkeley SPICE, ngspice, Sparse and
SuiteSparse authors and of the device-model developers credited in the
repository.

**AUTHOR TO COMPLETE:** *funding sources, or a statement that there were none.*

# References
