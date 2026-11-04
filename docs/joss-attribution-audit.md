# Attribution and distribution audit

**Rechecked November 3, 2026, at local `main` 3fd9ca3** (includes the SuiteSparse
AMD port and AMD-LU work). This audit compares source inspection with
upstream license files. It is not legal advice. Releases must not claim that
the audit is complete until the open rows are closed.

## Method

| Input | What was checked |
|---|---|
| Upstream references | `third_party/ngspice47-reference/source` (ngspice 47, pinned; its `COPYING`), `~/Codes/SuiteSparse/AMD/Doc/License.txt`, `~/Codes/SuiteSparse/BTF/Doc/License.txt` and the BTF source SPDX headers. |
| neospice inputs | `NOTICE`, `CREDITS.md`, `README.md`, the headers of all `src/` files, all tracked model files (`git ls-files`), and `.gitignore`. |
| Released artifacts | PyPI 0.2.0 sdist (sha256 `bd6adc1d…8725`) and manylinux x86_64 cp312 wheel (sha256 `0f7b8a81…e6d6`): file lists, `RECORD`, the auditwheel SBOM, and `readelf -d`. |

The two ngspice trees differ. `~/Codes/ngspice` is **ngspice 42** (`git
describe`: `ngspice-42`; last commit 2023-12-27), not 47. Use the pinned 47
source for license comparison. Its `COPYING` adds "all files in
`src/maths/KLU`: LGPLv2", which is not in the 42 text.

## Closed rows

| Row | Evidence |
|---|---|
| **SuiteSparse AMD port** (`src/core/amd.cpp`, BSD-3-Clause) | The `NOTICE` §2 copyright line ("AMD, Copyright (c), 1996-2022, Timothy A. Davis, Patrick R. Amestoy, and Iain S. Duff. All Rights Reserved.") is present, and the three conditions and disclaimer match `AMD/Doc/License.txt` word for word (checked by whitespace-normalized comparison). The `amd.cpp` header keeps the copyright line and `SPDX-License-Identifier: BSD-3-Clause`. `CREDITS.md` credits the authors and describes the port. Wheels and the sdist ship `NOTICE` (`dist-info/licenses/NOTICE`; sdist root). |
| **Upstream headers on translated device files** | All 123 files marked "Translated to C++ for neospice by tools/ngspice_migrate" keep an upstream header block (copyright, author, or "Imported from" lines). In `bsim4v7_check.cpp` the block follows an `#include` line. HFET1 and HFET2 upstream files have no copyright line. Their "Imported from MacSpice3f4 – Antony Wilson / Modified: Paolo Nenzi" header is kept, and `NOTICE` §8 credits it. |
| **Compact-model terms** | `NOTICE` reproduces the BSIM4 terms (§3) and the HiSIM2 and HiSIM_HV terms (§6–7). The device version labels match the upstream headers of the ported directories: `bsim4v7` is BSIM 4.7.0 under the Berkeley 2006 notice (not the ECL-2.0 BSIM 4.8.3 in ngspice's `bsim4/`); HiSIM2 is 2.7.0 (2012); BSIM3, BSIM3v32, BSIMSOI, VBIC and VDMOS carry UC copyrights. |
| **ngspice components under other licenses** | No derivation markers (port, translation or "follows" comments) were found for ngspice's KLU (LGPLv2 in 47), OSDI (MPL-2.0), numparam (LGPL), the XSPICE `table` models (GPL) or tclspice (LGPL). `src/devices/xspice_input_limiter.hpp` mirrors XSPICE `MIFload` behavior; XSPICE is public domain. The `klu` solver name is an alias for the in-tree solver, with no KLU code. This finding comes from a marker search; it does not prove that no code was copied. |
| **KiCad model corpus: what ships** | Nothing ships. `third_party/` is gitignored, and no file under it is tracked. The PyPI 0.2.0 sdist contains no `third_party/` path. Tracked evidence files contain no vendor copyright lines, and the evidence tarballs are gitignored (`docs/evidence/**/*.tar.gz`). The corpus is only *referenced*: `kicad-spice-library/KiCad-Spice-Library` at the pinned commit `a8688952bcaab19f567bc4db237b60bde03ef310`, plus a local freeze that is not published. One test (`tests/stress/repro/lt1001_op.cir`) includes a corpus file by relative path. |

## Open rows

| ID | Finding | Required action | Owner |
|---|---|---|---|
| A1 | **The SuiteSparse BTF license is mislabeled.** `NOTICE` §2, `CREDITS.md`, and the `src/core/btf.cpp` and `src/core/matching.cpp` headers say BTF is BSD-3-Clause. Upstream BTF is **LGPL-2.1+** (`BTF/Doc/License.txt`; SPDX `LGPL-2.1+` in `btf.h` and `btf_maxtrans.c`). Inspection shows neither file is a port: `btf.cpp` is an iterative textbook Tarjan SCC with `std::` containers, and `matching.cpp` is diagonal-first matching plus BFS augmenting paths. BTF uses depth-first search with look-ahead (`btf_maxtrans`) and its own `btf_strongcomp` arrays. Both files are compiled into the library, but only `tests/unit/test_btf.cpp` calls them. | Remove the BSD-3 claim. Describe the files as independent implementations of standard algorithms, citing BTF as background only. Alternatively, remove the unused files. Do not import BTF code under MIT. | Engineering (NOTICE, CREDITS, source comments) |
| A2 | **No Sparse 1.3 notice in `src/solver/`.** `src/solver/*.cpp` translate Kundert's Sparse 1.3: `count_markowitz`, `markowitz_products`, `search_for_singleton`, and `config.hpp` constants (`DIAGONAL_PIVOTING`, `MODIFIED_MARKOWITZ`, `MODIFIED_NODAL`) mirror `spfactor.c` and `spconfig.h`. None of these files carries a copyright notice. `NOTICE` names only `neo_solver.cpp` as "Sparse 1.3-compatible" and does not list `src/solver/`. The Sparse terms (ngspice 47 `src/maths/sparse/*.c`; "unnamed MIT license" in `COPYING`) require "that the copyright notices appear in all copies and supporting documentation". | Add "Copyright (c) 1985,86,87,88,89,90 by Kenneth S. Kundert and the University of California" and the permission paragraph to the translated `src/solver/` files and to `NOTICE`. List `src/solver/` in `NOTICE` §2. | Engineering |
| A3 | **The full ngspice Modified BSD text is missing.** `NOTICE` §1 says the code is "Distributed under the permissive BSD-style 'Berkeley Spice3' license", but it does not reproduce the conditions and disclaimer. Clause 2 of the ngspice 47 `COPYING` requires binary distributions to reproduce "the above copyright notice, this list of conditions and the following disclaimer". | Copy the Modified BSD block from the ngspice 47 `COPYING` (with its copyright line, "Copyright 1985 - 2018, Regents of the University of California and others") into `NOTICE`. | Engineering |
| A4 | **Wheels bundle native libraries without notices.** The 0.2.0 manylinux wheel bundles `libopenblas` 0.3.15 (BSD-3), `libgfortran` and `libgomp` (GCC 8.5; GPL-3 with the GCC Runtime Library Exception) and `libquadmath` (LGPL-2.1+). The nanobind runtime (BSD-3) is compiled into `_core*.so`. SLEEF is not a bundled shared library; static linking was not determined because the symbols are stripped. `NOTICE` and `CREDITS.md` name none of these. `README.md` says the credits include OpenBLAS and SLEEF, but neither file contains them. The macOS (delocate) wheel was not inspected. | Ship third-party license texts for the bundled libraries in the wheel (`dist-info/licenses/` or a `THIRD_PARTY_LICENSES` file). Add OpenBLAS, SLEEF and nanobind to `CREDITS.md`. Repeat the check for the macOS and aarch64 wheels of the final candidate. | Engineering |
| A5 | **Vendor model files are tracked in the public repository and in the PyPI sdists** (0.2.0 sdist checked): `tests/circuits/ths4131.lib` (TI, 1999), `tests/circuits/tlv3201.lib` (TI, 2019), `examples/tlv3201.txt` (TI, 2012), `tests/circuits/opa1632.lib`, `tests/circuits/bc547a.lib`, `examples/CD4001.ckt` and `tests/circuits/lm358_ns.lib`. The terms of each file are in the inventory below. They entered history between April 19 and May 13, 2026. | Decide for each file: obtain permission, replace it with a self-authored or permissively licensed model, or remove it from future releases. Removal does not reach public git history or the published sdists. Record the decision here. | **User decision**, then engineering |
| A6 | **No redistributable corpus archive.** The aggregator repository's top-level `LICENSE` is GPL-3.0. The individual vendor files keep their own notices, which the aggregator cannot relicense. A redistributable input archive is therefore not established. | Recommended: do not publish an archive. Reviewers clone the pinned upstream commit and verify it against the freeze-manifest hashes, as [kicad-experiment.md](kicad-experiment.md) already says. The author must confirm this choice in the paper's data-availability statement. | User confirms; J1 (paper) |
| A7 | **The source distribution includes agent configuration files.** The sdist includes `CLAUDE.md`, `AGENTS.md` and `.claude/commands/migrate-device.md`. These raise no license problem. They are relevant to the AI disclosure, and they publish workstation paths. | Optional: exclude them from the sdist. Mention the AI tooling in the disclosure. | Engineering / user |

## Inventory: shipped vs. referenced

| Content | In git | In PyPI sdist | In wheel | Terms |
|---|---|---|---|---|
| neospice original code | yes | yes | compiled | MIT |
| Berkeley/ngspice-derived core and devices | yes | yes | compiled | Modified BSD with UC notices (A3) |
| BSIM / HiSIM devices | yes | yes | compiled | Component terms, reproduced in `NOTICE` |
| Sparse 1.3 translation (`src/solver/`) | yes | yes | compiled | Sparse permission notice missing (A2) |
| SuiteSparse AMD port | yes | yes | compiled | BSD-3, complete |
| `btf.cpp` / `matching.cpp` | yes | yes | compiled (only tests call it) | Mislabeled (A1) |
| OpenBLAS, GCC runtime, libquadmath, nanobind | no | no | bundled | No notices shipped (A4) |
| `tests/circuits/ths4131.lib` | yes | yes | no | TI license: "non-exclusive, nontransferable"; no right to "license the SPICE Macro-model … to anyone other than user". Redistribution is not granted. |
| `tests/circuits/tlv3201.lib`, `examples/tlv3201.txt` | yes | yes | no | "(C) Copyright … Texas Instruments Incorporated. All rights reserved." No redistribution grant. |
| `tests/circuits/opa1632.lib` | yes | yes | no | A TI part model with no notice or provenance in the file. |
| `tests/circuits/bc547a.lib` | yes | yes | no | One `.MODEL` line, no provenance. |
| `examples/CD4001.ckt` | yes | yes | no | "Tim Williams, 2017-10-17"; no license stated. |
| `tests/circuits/lm358_ns.lib` | yes | yes | no | National Semiconductor: "may be copied, and distributed; however, reselling … is illegal". Compatible if the notice is kept (it is). |
| KiCad-Spice-Library corpus (50k models) | no (gitignored) | no | no | Referenced by commit only (A6). |
| ngspice 47 reference build and source | no (gitignored) | no | no | Built locally from the checksum-pinned tarball. |

## History

The September 11 version of this audit found that the earlier `amd.cpp` was an
explicit-graph minimum-degree ordering, not SuiteSparse AMD. Checkpoint 26
corrected the comments and credits. The October 27 port (`8914cf7`) replaced
that implementation with a port of `amd_order`. The commit message reports
the same permutation as the system `libamd` on 3,530 test matrices. Git history
keeps the earlier text.
