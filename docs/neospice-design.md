# neospice architecture

This page describes the implemented engine. It has an analog core (modified
nodal analysis) and an event kernel for digital and mixed-signal circuits, behind
one circuit, analysis and result API. Planned simulation domains are in the
[roadmap](ROADMAP.md) and their design proposals.

## Interfaces and execution

The [public header](../include/neospice/neospice.hpp) exposes `Simulator`,
`Circuit`, analysis options, typed handles, results, and measurement helpers.
The [API implementation](../src/api/neospice.cpp) connects those types to the
parser and analysis drivers. The CLI, nanobind Python module, and WebAssembly
wrapper use this engine.

A circuit can come from a file, inline netlist, or typed builder calls.
The parser resolves parameters, models, includes, and subcircuits into a flat
circuit. `Circuit::include()` and `Circuit::X()` reuse the library/subcircuit
path for programmatic construction. Finalization establishes nodes, internal
variables, state offsets, and the matrix pattern. Topology is immutable after
finalization; supported value updates invalidate the relevant preparation.

Results expose named and handle-based access. Native result storage includes
dense arrays; Python exposes waveform vectors as NumPy arrays. Numerical
failures throw or return failed status under the documented `no_throw` mode.
Unsupported operations and invalid API inputs remain explicit errors.

## Devices and model ownership

The [Device interface](../src/devices/device.hpp) defines setup, matrix loading,
AC hooks, state handling, convergence, and noise contributions. The registry
selects implementations; CMake discovers device subdirectories. The circuit owns
model cards and device instances, including the state used by translated models.

Many compact models adapt Berkeley/ngspice C routines through C++ compatibility
shims. Shared constants, initialization helpers, model-card parsing, and the
migration generator keep that integration consistent. See
[device integration](device-migration-status.md) and [credits](../CREDITS.md).

## Numerical core

Modified nodal analysis produces the circuit equations. DC uses Newton iteration,
device limiting, and convergence checks. Operating-point recovery includes
gmin stepping, source stepping, transient operating point, and additional
continuation attempts. The [ngspice 47 guide](ngspice47-reference.md) describes
verified reference behavior.

Transient analysis uses adaptive steps with trapezoidal, Gear-2, and backward
Euler integration, device truncation, source breakpoints, and state rollback.
See [transient behavior](capabilities.md#transient-behavior).

AC caches frequency-independent conductance/capacitance stamps and applies
frequency-dependent device corrections at each frequency. Noise factors the
complex admittance matrix once per frequency, solves the forward excitation,
and reuses the factors for a plain-transpose adjoint solve.

The default solver is Sparse-derived `NeoSolver`. Circuits with at least 256
unknowns select `AmdLuSolver`, with an initial-factorization fallback, for
linear operating points, transient time-stepping, AC and noise; nonlinear
operating points stay on `NeoSolver`. Its ordering is a port of SuiteSparse
AMD that matches `amd_order`'s permutation. BTF helpers are not part of the
production solver pipeline. See [sparse solver details](sparse-lu/implementation-details.md).

`NeoSolver` picks the pivots of Sparse 1.3. From 100 unknowns, a real matrix is
ordered on compact arrays (`src/solver/order.cpp`): a row or column exchange swaps two
entries of a position table, and the linked lists are built again at the end. Smaller
and complex matrices use the linked lists. Later factorizations with the same pivots
run on a packed copy of the structure. All of them follow the operation order of
Sparse 1.3, so they give the same bits.

## Event kernel

Circuits with XSPICE digital or real-valued instances use an event kernel
translated from ngspice 47. It holds the event queues, node resolution and state,
and the analysis drivers call it around each operating point and transient step.
Bridges connect event nodes to the analog matrix. Circuits without event
instances do not enter it. See the
[mixed-signal architecture](mixed-signal-architecture.md).

## Threads in one simulation

`SimOptions::threads` allows several threads in one simulation, and results have the
same bits for any number. `ParallelLoad` evaluates the devices that report a
`parallel_load_cost()` in groups. Helper threads record the additions of a group in a
`StampLog`, and the calling thread applies the logs in load order. A translated load
function gets its instance as an argument, because linking the instance into the
shared model would be a data race. A device whose temperature routine must still run
makes the whole load use one thread. `ReplaySchedule` orders the columns of an AMD-LU
refactorization by subtrees of the elimination tree, and the columns above them wait
for the columns that they need. `FrequencySweep` runs the frequencies of an AC or noise
analysis. Each thread has a copy of the solver, and a frequency is valid only when all
frequencies before it kept the pivots. At the first one that did not, the calling thread
pivots as a serial sweep does, and the sweep goes on from there with new copies. All of
these use the `ThreadTeam` of the calling thread. See
[Threads in one simulation](parallel-studies.md#threads-in-one-simulation) for use and
measurements.

## Kept results of BSIM loads

BSIM3 (3.2 and 3.3) and BSIM4 loads keep two sets of results in the instance with the
inputs that they came from (`LoadMemo` in `src/devices/load_memo.hpp`): the static part
of the load, and the values that depend only on the bulk voltage. A load with the same
bits in every input takes them back. This happens often, because limiting and
convergence stop most transistors of a digital circuit at the same voltages. The
temperature routine, which follows every parameter change, clears both. Instances with
a non-quasi-static model always compute the static part. This is not the `bypass` of
Berkeley SPICE, which accepts inputs within a tolerance and changes the results.

## Repeated and parallel studies

[Parallel sweeps](parallel-studies.md) give each job its own parsed circuit,
models, state, and results in a bounded worker pool. Python releases the GIL
while native jobs run. Seeded Monte Carlo produces variations before execution
and preserves sample order.

[Adjoint gradients](adjoint-gradients.md) reuse a linearized system and solve
its transpose per requested output. Parameter derivatives come from supported
analytical stamps. The finite-difference `.sens` analysis remains a separate API.

[Incremental DC/AC](incremental-simulation.md) retain symbolic structure and
workspaces per circuit. Checked value updates invalidate bias and temperature
preparation, and failed solves discard affected cached factors. Ordinary
`run_dc()` and `run_ac()` keep their fresh-solver behavior.

## Browser application

The [WebAssembly target](webassembly.md) builds the engine with Emscripten and
exposes JavaScript/TypeScript APIs. [Circuit Lab](circuit-lab.md) is a React
application with schematic/netlist editing, generated decks, Worker execution,
and interactive plots. Circuit data and computation stay local to the browser.

## Verification and extension

Analytical tests, ngspice 47 comparisons, Python tests, browser checks, and
workflow-specific regressions cover different parts of the stack. The
[support matrix](support-matrix.md) records device/analysis evidence;
[validation methods](validation-methods.md) defines comparison semantics.

Use the [paired benchmark protocol](benchmark-methods.md) for performance
claims. Source-level caching or solver choices alone do not establish a speedup.
PWL, Verilog-A, GPU, and learned initial guesses remain
[future directions](ROADMAP.md#longer-term-engineering-and-research).
