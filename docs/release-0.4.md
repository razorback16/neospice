# neospice 0.4

This beta release makes large circuits faster, on one core and on several.
Version 1.0 is reserved for stable APIs.

## Highlights

- **Several threads in one simulation:** `--threads` on the command line and
  `options.threads` in C++ and Python. Threads evaluate the devices, repeat the
  matrix factorization, and divide the frequencies of AC and noise analyses.
  Results have the same bits for any number of threads. The default is one
  thread. See
  [Threads in one simulation](parallel-studies.md#threads-in-one-simulation).
- **Faster large circuits on one core:** operating points of large nonlinear
  circuits, transient, AC and noise analyses of large grids, circuits with BSIM3
  and BSIM4 transistors, and the loading of large netlists. Results have the same
  bits as in 0.3.1.

The [changelog](../CHANGELOG.md) has the full list.

## Behavior to know when you upgrade

- Raw files have ngspice 47's names for the scale of a DC sweep: `v(v-sweep)`,
  `i(i-sweep)`, `temp-sweep` or `res-sweep`. In 0.3 it was the name of the source.
  `DCSweepResult::sweep_var` still has the name of the source.
- The current of a device in a nested call has ngspice 47's name in raw files and
  in the results of C++, Python and JavaScript. When the called `.subckt` is
  defined inside the caller, it is `i(v.x1.v.x2.v1)`. In 0.3 it was
  `i(v.x1.x2.v1)`. Names of calls to a `.subckt` of the top level are as before.
- A `.disto` card is an error. In 0.3 it was ignored without a message.

## Limits

- Threads help circuits with many devices or many unknowns. A small circuit runs
  on one thread, also when more are given.
- Not implemented: Verilog-A models, the CIDER devices, RF ports, `.control`
  scripts and `.disto`.
- The [support matrix](support-matrix.md) shows which device and analysis
  combinations are verified against ngspice 47. Passing tests do not certify other
  models, parameters or circuits.
