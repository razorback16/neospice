# Credits and Lineage

neospice is an independent C++20 reimplementation of SPICE that descends from
the UC Berkeley SPICE family. It is **not** original or from-scratch code: its
core algorithms — DC operating point, DC sweep, transient analysis (the
MODE / INITF state machine and LTE timestep control), AC, noise, transfer
function, pole-zero, sensitivity, and the Newton-Raphson convergence aids — and
many of its device models are translated from Berkeley SPICE3F5 and ngspice.

ngspice 47 is used as the reference implementation. neospice aims to match
ngspice's behavior; where results differ, neospice is assumed wrong until
proven otherwise.

For the authoritative, per-file copyright and license breakdown, see
[NOTICE](NOTICE).

## SPICE lineage

```
Nagel SPICE (1973)
  -> SPICE2 (1975)
    -> SPICE2G6 (1983, Fortran)
      -> SPICE3F5 (UC Berkeley, C)
        -> ngspice (maintained)
          -> neospice (C++ reimplementation)
```

## Licensing

The project's original contributions use the MIT License (see [LICENSE](LICENSE)).
Derived code retains the applicable upstream copyright notices and license
terms, including component-specific terms for compact-device models. See
[NOTICE](NOTICE) and the source headers. The project's MIT declaration does
not replace those terms. The [distribution attribution audit](docs/joss-attribution-audit.md)
tracks the remaining review of source and binary release contents.

## Historical references

- L. W. Nagel and D. O. Pederson, "SPICE," Memorandum No. ERL-M382,
  UC Berkeley, April 1973.
- L. W. Nagel, "SPICE2: A Computer Program to Simulate Semiconductor Circuits,"
  Memorandum No. ERL-M520, UC Berkeley, May 1975.
- SPICE2G6 (1983) and SPICE3F5 (UC Berkeley).

The Berkeley copyright preserved throughout the core engine is:

> Copyright 1990 Regents of the University of California. All rights reserved.

ngspice, the maintained SPICE3F5 descendant used as the reference
implementation, is credited to Paolo Nenzi, Holger Vogt, Dietmar Warning, and
the ngspice maintainers.

The random source waveforms (`src/devices/random_waveform.cpp`) follow ngspice's
transient noise code by Holger Vogt. Their FFT (`src/devices/green_fft.cpp`) is
translated from the public-domain library of John Green.

## Sparse solver lineage

The sparse solver stack (`src/solver/`, and `src/core/neo_solver.cpp`,
`amd.cpp`, `btf.cpp`, `matching.cpp`) has these sources:

- **Sparse 1.3** — `src/solver/` is a C++ translation of Sparse 1.3, and the
  NeoSolver adapter (`neo_solver.cpp`) drives it. The Sparse 1.3 copyright and
  permission notice is in each translated file and in [NOTICE](NOTICE).
  Credit to Kenneth S. Kundert and Alberto Sangiovanni-Vincentelli, "Sparse 1.3"
  (UC Berkeley), the sparse-matrix package used by SPICE3.
- **SuiteSparse AMD** — `amd.cpp` is a port of AMD by Timothy A. Davis,
  Patrick R. Amestoy and Iain S. Duff (BSD-3-Clause). It uses AMD's default
  controls and produces the same permutation as `amd_order`.
- **Block triangular form and maximum transversal** — `btf.cpp` and
  `matching.cpp` are independent implementations of Tarjan's strongly
  connected components algorithm and of breadth-first augmenting-path
  matching, under the neospice MIT License. They contain no SuiteSparse BTF
  code (BTF itself is LGPL-2.1-or-later). Background: Tarjan (SIAM J. Comput.,
  1972), Duff and Reid (ACM TOMS 4(2), 1978) and Duff (ACM TOMS 7(3), 1981).
  No production code path calls them; `tests/unit/test_btf.cpp` exercises
  `btf.cpp`.

See [NOTICE](NOTICE) for the full per-component copyright list.

## HICUM level 2

The HICUM level 2 model is by Michael Schroter. Its ngspice implementation,
which `src/devices/hicum2` translates, is by Dietmar Warning, Markus Müller and
Mario Krattenmacher. It uses the cppduals header by Michael Tesch
(`src/devices/hicum2/duals/dual`, MPL-2.0).

## Libraries linked into the native build and the wheels

These libraries are not part of the neospice source. Their license texts
are in [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt), which ships in
every wheel's `.dist-info/licenses/` directory.

- **OpenBLAS** (BSD-3-Clause, with reference LAPACK) — pole-zero analysis
  calls LAPACK `dggev`. Bundled in all wheels.
- **nanobind** (BSD-3-Clause, by Wenzel Jakob), with its `tsl::robin_map`
  dependency (MIT) — the Python bindings. Compiled into `_core*.so`.
- **GCC runtime libraries** — `libgfortran`, `libgomp` and `libgcc_s`
  (GPL-3.0 with the GCC Runtime Library Exception) and `libquadmath`
  (LGPL-2.1+). `libgfortran`, `libquadmath` and `libgcc_s` come in as
  OpenBLAS dependencies; `libgomp` is the OpenMP runtime that the Linux
  extension module links.
- **LLVM OpenMP** (`libomp`, Apache-2.0 with LLVM exception) — bundled in
  the macOS wheel as a dependency of Homebrew OpenBLAS.
- **SLEEF** (BSL-1.0) — the CMake build requires and links it, but no
  neospice source file calls a SLEEF function. The Linux wheels contain no
  SLEEF code; the macOS wheel bundles `libsleef` because the macOS linker
  keeps the unused library.
