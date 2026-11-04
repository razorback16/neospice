---
title: 'neospice: An embeddable C++20 circuit simulator with Python bindings and differential validation against ngspice'
tags:
  - C++
  - Python
  - circuit simulation
  - SPICE
  - scientific software
authors:
  - name: Subhagato Dutta
    orcid: 0009-0007-7724-8863
    affiliation: 1
affiliations:
  - name: Carnegie Mellon University
    index: 1
date: 3 November 2026
bibliography: paper.bib
---

<!-- WORKING DRAFT: author facts and research-use evidence are pending; not submission-ready.
See README.md for the evidence ledger and required replacements before submission.
Do not remove this notice until the readiness checklist is satisfied. -->

# Summary

Circuit simulation predicts the operating points, frequency response, switching
waveforms and noise of electronic circuits. SPICE-family simulators formulate a
netlist with modified nodal analysis [@ho1975mna] and solve it with Newton
iteration, sparse LU factorization and adaptive time integration
[@nagel1975spice2; @quarles1989].

neospice is an open-source circuit simulator implemented as a C++20 library,
with a command-line interface, Python bindings distributed on PyPI and a
WebAssembly build. It reads SPICE netlists or builds circuits through an API,
and returns typed results. Its core algorithms and many device models are
translated from Berkeley SPICE3 and ngspice, and ngspice 47 [@ngspice47] is its
only numerical reference. The contribution is the software: a library-first
engine; interfaces for parameter studies, gradients and incremental re-solves;
and reproducible infrastructure for comparing every result with ngspice. It
introduces no new SPICE algorithm or compact device model.

# Statement of need

The intended users are researchers who write programs around a circuit
simulator: characterization scripts, design-space and yield studies,
gradient-based tuning, and experiments with analysis or device code. From inside
a host application, these programs change component values, run many related
simulations, need derivatives and must detect failures. A returned array does
not prove that a simulation completed correctly, so unsuccessful and unsupported
simulations must be visible to the caller.

neospice provides these operations through C++ and Python interfaces to one
engine maintained in one repository. Its correctness claim is stated per device
and analysis and tested continuously against ngspice 47. Unsupported
combinations raise errors instead of returning results.

**Pending author evidence:** the final paper must describe an actual research
workflow, its scientific question and its use of these interfaces. The examples
and validation experiments below are demonstrations; they do not establish
external adoption or prior research use.

# State of the field

ngspice is the maintained open-source descendant of SPICE3. It has broad device
and analysis support [@ngspice47] and a shared-library interface for embedding
[@ngspice_shared]. Xyce is an independent C++ simulator from Sandia National
Laboratories designed for large parallel simulations [@xyce_users_guide; @xyce],
with a documented C interface and Python wrappers [@xyce_interface]. Gnucap is
an independent, non-SPICE-derived C++ simulator that supports a subset of
Verilog-A [@gnucap]. PySpice drives ngspice and Xyce from Python [@pyspice], and
Qucs-S is a graphical front end for ngspice, Xyce and other engines [@qucs_s].
Embedding and Python automation therefore already exist.

The case for a separate engine rather than an upstream contribution is that
neospice's workflows change engine internals. A sweep batch parses the netlist
once and gives each sample its own circuit. Adjoint gradients reuse the factored
operating-point Jacobian. Incremental re-solves keep a symbolic factorization
per circuit. Through ngspice's shared library, a host instead alters one loaded
circuit and reruns it [@ngspice_shared], or loads several library instances
itself [@ngspice_parallel]. The choice exchanges ngspice's maturity and breadth
for control of these internals, and it carries a permanent compatibility
obligation. neospice meets that obligation by matching ngspice 47, never by
redefining correct behavior. This justification does not show that ngspice is
inadequate for ordinary simulation; the final research workflow must show why
the trade-off was necessary.

# Software design

The parser and the programmatic API produce one circuit of device adapters.
Shared drivers for operating point, DC sweep, transient, AC, noise, transfer
function, sensitivity, pole-zero and Fourier analysis use common Newton,
convergence-aid and integration interfaces. Adapters for ngspice-derived models
expose setup, matrix loading, small-signal and noise operations.

The main trade-off favors compatibility over independent numerical choices.
Results depend on pivot order, convergence fallbacks and breakpoint handling, so
neospice follows ngspice's sequence where it changes results. For example, AC
analysis starts from the operating point's pivot order, and noise analysis
reuses one complex factorization for the gain and plain-transpose adjoint
solves. Solver selection is therefore a compatibility decision. The default is a
Markowitz LU derived from Sparse 1.3, the SPICE3 solver [@kundert_sparse]. After
the benchmark below, development added a port of SuiteSparse AMD ordering
[@amestoy1996amd; @amestoy2004amd837]. Circuits with at least 256 unknowns now
use an AMD-ordered LU for linear operating points, DC sweeps, transient
stepping, AC and noise; other analyses are unchanged. Nonlinear operating points
stay on the Markowitz path, because a different elimination order moved Newton
to another solution on a 257-unknown op-amp workload. neospice does not use KLU
[@davis2010klu], which ngspice offers as an option.

A second trade-off concerns studies. Each sample owns its circuit, models, state
and random seed. Results are then independent of worker count and scheduling,
but subcircuits are expanded again for every sample. On short op-amp solves,
this makes a single neospice worker slower than ngspice's in-session `alter`
loop.

# Functionality and scope

- **Analyses:** operating point, DC sweep, transient (trapezoidal, Gear and
  backward Euler), AC, noise, transfer function, sensitivity, pole-zero,
  Fourier/THD, `.step` and `.measure`.
- **Devices:** passives, independent, controlled and behavioral sources,
  switches, lossless and LTRA lines, diode, Gummel–Poon and VBIC bipolar
  transistors, JFETs, MESFET, HFETs, MOS levels 1/2/3/9, BSIM3, BSIM4, BSIMSOI,
  HiSIM2, HiSIM_HV, and VDMOS for DC only.
- **Studies:** a C++ worker pool runs sweeps and seeded Monte Carlo batches;
  Python calls release the interpreter lock.
- **Gradients:** DC adjoint sensitivities and, for linear circuits, complex AC
  gradients with respect to passive and source values use one transpose solve
  per output [@director1969adjoint].
- **Incremental simulation:** a circuit's DC and AC solvers reuse their symbolic
  factorization after component-value updates.
- **Browser:** the WebAssembly build and the Circuit Lab schematic editor
  simulate locally, without a server.

A support matrix generated from the test suite declares the scope. Of its 198
device–analysis cells, 66 are compared with ngspice 47, 13 of those at a
tolerance looser than 1e-3 relative. Three are exercised without a reference,
two are tested as explicit rejections and 127 have no coverage.
Transfer-function, sensitivity, pole-zero and Fourier analyses have analytical
tests but no per-device reference cells. Twelve primitive device types are
tested only inside circuits.

# Quality control

Continuous integration builds the checksum-pinned ngspice 47 from source. It
then requires the support matrix to match the tests and runs the C++ and Python
suites, failing if any required test is skipped. Reference comparisons reject
unsuccessful, empty, nonfinite and malformed results and require every public
signal that ngspice reports. Transient waveforms are compared on both adaptive
time grids, and AC comparisons use the full complex error. Project policy
forbids loosening a tolerance to hide a discrepancy.

A corpus experiment covers 34,908 model declarations from the KiCad Spice
Library [@kicad_spice_library] at a pinned commit. Fixtures are frozen with
content hashes before either simulator runs. Every case has a primary fixture,
and 32,451 subcircuits also have an isolated, driven variant: 67,359
operating-point runs, each retaining its outcome, including failures. In the
latest full run recorded in the repository (September 2026, before the current
revision), 20,027 of the 21,300 primary fixtures solved by both engines matched
within 1e-3 relative error plus 1 µV or 1 nA. The run's summary classifies
10,121 of those matches as trivial in both engines. Of the 23,719 driven
variants solved by both, 22,447 matched. Of 194 primary mismatches inside the triage's declared
scope, 181 match when driven. The corpus covers operating points only.

Two libFuzzer targets with address and undefined-behavior sanitizers exercise
the netlist front end. Their crash and memory-exhaustion inputs reduced to eight
defects. All are fixed, and tests or replayed fuzz inputs cover each fix. A
sanitizer run of 1,268 tests traced every reported leak to the ngspice reference
library; one undefined-behavior warning remains unexplained. Study batches are
bit-identical at 1, 2, 4, 8, 16 and 24 workers on one platform.

# Research impact statement

The release benchmark measured revision `368e4eb` against ngspice 47 with its
default Sparse solver and one simulator thread. Thirty alternating pairs per
workload were run on a 24-core Intel Core Ultra 9 285K with low background load.
Every timed pair had to match ngspice's output. The geometric-mean speedup was
2.03× over 34 workloads, from 1.01× to 13.9×. neospice had the lower median on
all 34, four of them by less than 5%. The AMD-ordered solver came later and is
not covered by this benchmark.

In a study benchmark at revision `906930c` with 10,000 samples, 24 neospice
workers were 1.6× and 5.3× faster than 24 ngspice sessions on operating-point
and transient studies. On an AC study they were 0.63×: neospice scaled 10.9× on
24 workers, against ngspice's 13.9×. A filter-design example tunes an LC ladder
from Python with adjoint AC gradients, which agree with ngspice's `.sens` to
9e-11 relative on the compared element. On a loaded host, the adjoint was
indicatively 161× faster than `.sens` at 201 parameters; `.sens` also
differentiates every instance parameter. Monte Carlo yield is 70.56% in both
engines on identical draws.

Limitations remain. neospice has no digital or event-driven simulation and no
Verilog-A. VDMOS AC and noise are rejected. AC gradients require linear
circuits. The DC convergence cascade has no time limit. The benchmark omits
ngspice's optional KLU solver; uncertified development measurements suggest that
KLU is faster on at least one large AC workload.

A longer system and evaluation paper on neospice, covering the solver design and
these measurements in detail, is in preparation for IEEE Access. This paper
describes the software package.

**Pending author evidence:** replace the demonstrations with the actual research
workflow and any resulting publication or external use. No outside user,
publication or completed human review is asserted by this draft.

# AI usage disclosure

The author reports using Codex and Claude Code during development. During the
JOSS preparation, Codex inspected implementation and reference source, edited
numerical and validation code, added tests, ran comparisons and drafted
documentation and the first version of this manuscript. A Claude Code agent
using Claude Opus 5.5 revised this manuscript and its bibliography from the
repository's evidence records. Automated checks include regression tests,
ngspice comparisons, fuzzing and sanitizer runs, with failures kept in the
repository. These checks do not substitute for human review.

**Pending author confirmation:** the tools, models and versions used throughout
development; the historical scope of assistance in code, documentation and text;
the human author's core design decisions; and the required assertion that the
human author reviewed, edited and validated all AI-assisted output and approved
the final software and manuscript.

# Acknowledgements

neospice builds on Berkeley SPICE3, ngspice, Sparse 1.3, SuiteSparse and the
original device-model authors, and its corpus uses the KiCad Spice Library.
Distribution notices and model attribution are kept in the repository.

**Pending author confirmation:** funding, sponsor involvement, conflicts of
interest, additional authors and individual contributions. An absence of these
has not been assumed.

# References
