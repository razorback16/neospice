# Attribution and distribution audit

**Rechecked November 3, 2026, at local `main` 3fd9ca3** (includes the SuiteSparse
AMD port and AMD-LU work). **Updated November 4, 2026**: A1–A4 and A7 closed,
and author decisions recorded for A5 and A6. This audit compares source
inspection with upstream license files and publisher terms. It is not legal
advice. Releases must not claim that the audit is complete until the open
rows are closed.

## Method

| Input | What was checked |
|---|---|
| Upstream references | `third_party/ngspice47-reference/source` (ngspice 47, pinned; its `COPYING` and `src/maths/sparse/`), `~/Codes/SuiteSparse/AMD/Doc/License.txt`, `~/Codes/SuiteSparse/BTF/Doc/License.txt` and the BTF source (`btf_strongcomp.c`, `btf_maxtrans.c`, SPDX headers). |
| neospice inputs | `NOTICE`, `CREDITS.md`, `README.md`, the headers of all `src/` files, all tracked model files (`git ls-files`), and `.gitignore`. |
| Released artifacts | PyPI 0.2.0 sdist (sha256 `bd6adc1d…8725`) and the cp312 wheels for manylinux x86_64 (sha256 `0f7b8a81…e6d6`), manylinux aarch64 and macOS arm64: file lists, `RECORD`, the auditwheel SBOM, and `readelf -d` / load commands of `_core*.so`. |
| Publisher terms (November 4, 2026) | TI product pages and model archives (SLOJ149, SBOMBT6, SBOC064C, SBOM182C, SBOM757B), the TI Online Terms of Use, TI's Evaluation, Development and Demonstration Software License Agreement (SSZO061), TI's Important Notice and Disclaimer, the Seven Transistor Labs modeling page, the Philips BC547A model on LTwiki, and Nexperia's terms of use. URLs are in `NOTICE` §11. |

The two ngspice trees differ. `~/Codes/ngspice` is **ngspice 42** (`git
describe`: `ngspice-42`; last commit 2023-12-27), not 47. Use the pinned 47
source for license comparison. Its `COPYING` adds "all files in
`src/maths/KLU`: LGPLv2", which is not in the 42 text.

## Closed rows

| Row | Evidence |
|---|---|
| **SuiteSparse AMD port** (`src/core/amd.cpp`, BSD-3-Clause) | The `NOTICE` §2 copyright line ("AMD, Copyright (c), 1996-2022, Timothy A. Davis, Patrick R. Amestoy, and Iain S. Duff. All Rights Reserved.") is present, and the three conditions and disclaimer match `AMD/Doc/License.txt` word for word (checked by whitespace-normalized comparison). The `amd.cpp` header keeps the copyright line and `SPDX-License-Identifier: BSD-3-Clause`. `CREDITS.md` credits the authors and describes the port. Wheels and the sdist ship `NOTICE` (`dist-info/licenses/NOTICE`; sdist root). |
| **Upstream headers on translated device files** | All 123 files marked "Translated to C++ for neospice by tools/ngspice_migrate" keep an upstream header block (copyright, author, or "Imported from" lines). In `bsim4v7_check.cpp` the block follows an `#include` line. HFET1 and HFET2 upstream files have no copyright line. Their "Imported from MacSpice3f4 – Antony Wilson / Modified: Paolo Nenzi" header is kept, and `NOTICE` §8 credits it. |
| **Compact-model terms** | `NOTICE` reproduces the BSIM4 terms (§3) and the HiSIM2 and HiSIM_HV terms (§6–7). The device version labels match the upstream headers of the ported directories: `bsim4v7` is BSIM 4.7.0 under the Berkeley 2006 notice; `bsim4` is the ECL-2.0 BSIM 4.8.3 of ngspice's `bsim4/`, whose notice `NOTICE` §3 reproduces; HiSIM2 is 2.7.0 (2012); BSIM3, BSIM3v32, BSIMSOI, VBIC and VDMOS carry UC copyrights; HICUM level 2 is 3-clause BSD and uses the MPL-2.0 header cppduals (§13). |
| **ngspice components under other licenses** | No derivation markers (port, translation or "follows" comments) were found for ngspice's KLU (LGPLv2 in 47), OSDI (MPL-2.0), numparam (LGPL), the XSPICE `table` models (GPL) or tclspice (LGPL). `src/devices/xspice_input_limiter.hpp` mirrors XSPICE `MIFload` behavior; XSPICE is public domain. The `klu` solver name is an alias for the in-tree solver, with no KLU code. This finding comes from a marker search; it does not prove that no code was copied. |
| **KiCad model corpus: what ships** | Nothing ships. `third_party/` is gitignored, and no file under it is tracked. The PyPI 0.2.0 sdist contains no `third_party/` path. Tracked evidence files contain no vendor copyright lines, and the evidence tarballs are gitignored (`docs/evidence/**/*.tar.gz`). The corpus is only *referenced*: `kicad-spice-library/KiCad-Spice-Library` at the pinned commit `a8688952bcaab19f567bc4db237b60bde03ef310`, plus a local freeze that is not published. One test (`tests/stress/repro/lt1001_op.cir`) includes a corpus file by relative path. |
| **A1: BTF label** (closed `4dc3af3`) | `btf.cpp` and `matching.cpp` are independent, not derived from BTF. Compared with `BTF/Source/btf_strongcomp.c` (LGPL-2.1+, Davis): both run an iterative Tarjan search, the published algorithm. The code differs in structure: `btf.cpp` keeps `std::stack<Frame>` frames with an `on_stack` vector, marks nodes on discovery, skips self-loops, collects `std::vector` blocks, reverses them and sorts each block. BTF uses `Flag`/`Time`/`Low` arrays, `Jstack`/`Pstack`/`Cstack` workspaces, an input column permutation `Q` with `BTF_UNFLIP`, and keeps natural order inside blocks. `matching.cpp` matches diagonals first, then greedily, then by **breadth-first** augmenting paths; `btf_maxtrans.c` is a **depth-first** search with cheap assignment and a work limit. `b3a45ad` added `btf.cpp` "to replace SuiteSparse BTF". The `NOTICE` §2, `CREDITS.md` and both headers now state that the files contain no BTF code, are under the neospice MIT License, and cite Tarjan (1972), Duff and Reid (1978) and Duff (1981). No production code calls either file. `tests/unit/test_btf.cpp` exercises `btf.cpp`; nothing calls `maximum_transversal`. |
| **A2: Sparse 1.3 notice** (closed `b645657`) | The Sparse 1.3 copyright line and permission paragraph, copied from the pinned ngspice 47 `src/maths/sparse/spfactor.c`, are now at the top of all ten `src/solver/` files, with the upstream file each translates (`spbuild.c`, `spfactor.c`, `spalloc.c`, `spoutput.c`, `spsolve.c`, `sputils.c` and `LoadGmin` in `spsmp.c`, `spconfig.h`, `spdefs.h`, `spmatrix.h`). The inserted text and the upstream block have the same whitespace-normalized MD5 (`f88a7809…6c91`), which is the same in every upstream Sparse file except the reflowed `spsmp.c`. `NOTICE` §2 lists `src/solver/` and reproduces the notice. `CREDITS.md` describes the translation. The `neo_solver.cpp` header now calls it an adapter over `src/solver/`. |
| **A3: ngspice Modified BSD text** (closed `213edc0`) | `NOTICE` §1 reproduces lines 53–79 of the pinned ngspice 47 `COPYING` (copyright line "Copyright 1985 - 2018, Regents of the University of California and others", three conditions, disclaimer). Whitespace-normalized comparison with `COPYING` is identical. The tarball SHA-256 is `894e6496…675f`, as in `docs/ngspice47-reference.md`. `NOTICE` also lists the components that `COPYING` places under other licenses. |
| **A4: native-library notices in wheels** (closed `494e0f4`) | All three 0.2.0 cp312 wheels were inspected. **manylinux x86_64**: `libopenblas-r0` 0.3.15, `libgfortran`, `libgomp`, `libquadmath` (SBOM: AlmaLinux `openblas 0.3.15-6.el8`, gcc `8.5.0-28.el8_10.alma.1`). **manylinux aarch64**: the same without `libquadmath`. **macOS arm64**: `libopenblasp-r0.3.34`, `libgfortran.5`, `libquadmath.0`, `libgcc_s.1.1`, `libomp` and `libsleef.3.9.0`. nanobind (with `tsl::robin_map`) is compiled into `_core*.so`. The new `THIRD_PARTY_LICENSES.txt` gives this inventory, the source locations (including the AlmaLinux source RPMs, both HTTP 200 on November 4) and the upstream texts: OpenBLAS BSD-3 (same in v0.3.15 and v0.3.34), reference LAPACK, the GCC Runtime Library Exception 3.1, GPL-3.0, LGPL-2.1, LLVM OpenMP (Apache-2.0 with LLVM exception), SLEEF (BSL-1.0), nanobind (BSD-3) and robin-map (MIT). `pyproject.toml` sets `wheel.license-files = ["LICENSE", "NOTICE", "THIRD_PARTY_LICENSES.txt"]`. A local wheel built from this tree contains `neospice-0.2.0.dist-info/licenses/THIRD_PARTY_LICENSES.txt` (see the verification note below). **SLEEF**: CMake requires and links it, but no file in `src/` or `python/` calls a SLEEF function. The x86_64 `_core*.so` has no `libsleef` `NEEDED` entry and no SLEEF strings. The macOS module loads `@loader_path/.dylibs/libsleef.3.9.0.dylib` because ld64 keeps unused dylibs. `README.md` now credits Berkeley SPICE3, ngspice, Sparse 1.3 and SuiteSparse AMD and points to `THIRD_PARTY_LICENSES.txt` for the bundled libraries. `CREDITS.md` describes OpenBLAS (LAPACK `dggev` in pole-zero), nanobind, the GCC runtime, libomp and SLEEF (linked, unused). |
| **A7: agent files in the sdist** (closed `626e7fb`) | `pyproject.toml` sets `sdist.exclude = ["/CLAUDE.md", "/AGENTS.md", "/.claude/"]`. A local sdist built with scikit-build-core 1.1.2 contains none of these paths. It still contains `LICENSE`, `NOTICE` and `THIRD_PARTY_LICENSES.txt`. The AI disclosure in the paper is separate (J1). |

**Wheel verification note.** On November 4, a local wheel was built from
this tree (`pip wheel . --no-build-isolation`, scikit-build-core 1.1.2,
nanobind 3.1.0; `neospice-0.2.0-cp312-cp312-linux_x86_64.whl`, not repaired
by auditwheel and not published). Its `.dist-info/licenses/` holds
`LICENSE`, `NOTICE` and `THIRD_PARTY_LICENSES.txt`, and the last has the same
SHA-256 as the source file (`13fd4675…c3fe`). The same tree builds and
passes `ctest` (1357 of 1357 tests). The only vendor model edit is the
comment block in `tlv3201.lib`; a transient run of `tlv3201_test.cir` with
the annotated file and with TI's original gives byte-identical raw output
apart from the `Date:` line. The CI wheels pass through auditwheel and
delocate, which keep `.dist-info/licenses/`; check the first CI-built
candidate wheels for the file.

## Author decisions and open rows

| ID | Finding | Decision or required action | Owner |
|---|---|---|---|
| A4 follow-up | `THIRD_PARTY_LICENSES.txt` describes the 0.2.0 wheels. The bundled set depends on the cibuildwheel images and Homebrew. GPL-3.0 §6 and LGPL-2.1 §6 concern access to the source of the bundled GCC libraries; the file points to the upstream repositories and the AlmaLinux source RPMs, but no neospice-hosted source offer exists. SLEEF is linked without being used, which puts `libsleef` into the macOS wheel. | Before each release, re-inspect the built wheels and update the inventory. Optional: drop the unused SLEEF link (a build change, not made here). Decide whether pointers to upstream source are a sufficient source offer. | Engineering / user |
| A5 | **Vendor model files are tracked in the public repository and in the PyPI sdists** (0.2.0 sdist checked): `tests/circuits/ths4131.lib`, `tests/circuits/tlv3201.lib`, `examples/tlv3201.txt`, `tests/circuits/opa1632.lib`, `tests/circuits/bc547a.lib`, `examples/CD4001.ckt` and `tests/circuits/lm358_ns.lib`. They entered history between April 19 and May 23, 2026. A search of `tests/`, `examples/` and `tools/` found no other vendor model files. | **Author decision (2026-11-04): keep and redistribute the files, with their notices, for open-source testing and benchmarking only, not for sale.** The author's rationale: the TI terms ("not granted rights to sell, load [sic], rent, lease or license the SPICE Macro-model … to anyone other than user") restrict commercial transfer, and the files are not sold, loaned, rented, leased or licensed. **Done:** every file keeps its original header unchanged. `NOTICE` §11 records each file's holder, source, terms and status, and states that the files are outside the neospice license. Per a later author instruction, each file that lacks terms should carry them in the file, but only terms the holder actually published. `tests/circuits/tlv3201.lib` (`e7c0c6b`), and on 2026-11-04 by author decision `examples/tlv3201.txt` and `tests/circuits/opa1632.lib`, now start with a delimited neospice comment block that gives the TI source and quotes the TI Terms of Use; the model text is unchanged. `ths4131.lib` and `lm358_ns.lib` already carry their terms. By author decision, `bc547a.lib` and `examples/CD4001.ckt` are kept as they are. **Residual risk:** see the next table. Removing the files would not reach public git history or the published 0.2.0 sdist. | Author decided; residual risk open |
| A6 | **No redistributable corpus archive.** The aggregator repository's top-level `LICENSE` is GPL-3.0. The individual vendor files keep their own notices, which the aggregator cannot relicense. | **Author decision (2026-11-04): the KiCad corpus is not published as an archive.** Reviewers clone `kicad-spice-library/KiCad-Spice-Library` at commit `a8688952bcaab19f567bc4db237b60bde03ef310` and check it against the freeze-manifest hashes, as [kicad-experiment.md](kicad-experiment.md) says. The paper's data-availability statement must say the same. | Author decided; J1 (paper) |

### A5 residual risk by file

| File | Holder and source (verified November 4, 2026) | Explicit redistribution grant? | Notes |
|---|---|---|---|
| `tests/circuits/ths4131.lib` | Texas Instruments, 1999. Byte-identical to `ths4131.txt` in TI SLOJ149. | **No.** The in-file license grants a "non-exclusive, nontransferable license to use" and withholds rights to "sell, load [sic], rent, lease or license … to anyone other than user". | The author reads this as allowing non-commercial redistribution. The text grants use, not redistribution, so this reading is the residual risk. The license also assigns rights in modifications to TI. |
| `tests/circuits/tlv3201.lib` | Texas Instruments, 2019. Byte-identical (below the neospice block) to `tlv3201.lib` in TI SBOMBT6. | **No.** The TI header has a copyright line and a disclaimer, and the archive has no license file. | TI's Terms of Use §4 permit non-commercial distribution of unmodified TI Services that keep their notices. §7 sends software without included terms to SSZO061, which grants no distribution right and forbids publishing benchmark data. TI's Important Notice says "Other reproduction and display of these resources is prohibited." TI does not say which applies to SPICE models. **Adding the neospice block modifies the file, which conflicts with the "do not modify" condition of §4.** The block is in its own commit (`e7c0c6b`) so the author can revert it. |
| `examples/tlv3201.txt` | Texas Instruments, 2012, model version 1.0. ti.com no longer offers this version. | **No.** Copyright line and disclaimer only. | Origin of this copy not recorded; no block added. Unresolved. |
| `tests/circuits/opa1632.lib` | Presumed TI. Identical (apart from line endings) to the Bordodynov LTspice copy in KiCad-Spice-Library. Not the same model as TI's current SBOC064C. | **No.** No notice at all in this copy. | The TI revision and its original header could not be established, so no terms were attached; SBOC064C's 2009 header belongs to a different model. Options for the author: replace it with TI's SBOC064C (this changes the `opa1632` tests and the `op_ac_opa1632` benchmark), or ask TI. Unresolved. |
| `tests/circuits/bc547a.lib` | Philips Semiconductors parameters (now Nexperia), via the KiCad-Spice-Library `BJT.lib` (`MFG=PHILIPS`). | **No.** The Philips file has no notice; no model-specific Philips or Nexperia terms were found. | Unresolved. |
| `tests/circuits/lm358_ns.lib` | National Semiconductor (now TI). Identical to KiCad-Spice-Library `Lm358.mod`. | **Yes.** "The file may be copied, and distributed; however, reselling the material is illegal". | Compatible with the decision as long as the notice stays (it does). |
| `examples/CD4001.ckt` | Tim Williams, Seven Transistor Labs, 2017; transistor models from Dr. Lynn F. Fuller (RIT). Identical (apart from a final newline) to `seventransistorlabs.com/Images/CD4001_TR.ckt`. | **No.** No license in the file or on the site. | Unresolved. Options: ask the author, or replace. |

Changing the TLV3201 file changes its SHA-256 (`5d65bdba…f3b9` before the block). Evidence records that hash model inputs (for example `docs/evidence/joss/*validation*.json`) describe the earlier bytes. The added lines are SPICE comments only.

## Inventory: shipped vs. referenced

| Content | In git | In PyPI sdist | In wheel | Terms |
|---|---|---|---|---|
| neospice original code | yes | yes | compiled | MIT |
| Berkeley/ngspice-derived core and devices | yes | yes | compiled | Modified BSD with UC notices; full text in `NOTICE` §1 |
| BSIM / HiSIM devices | yes | yes | compiled | Component terms, reproduced in `NOTICE` |
| Sparse 1.3 translation (`src/solver/`) | yes | yes | compiled | Sparse 1.3 permission notice in each file and `NOTICE` §2 |
| SuiteSparse AMD port | yes | yes | compiled | BSD-3, complete |
| `btf.cpp` / `matching.cpp` | yes | yes | compiled (only tests call `btf.cpp`) | neospice MIT; independent implementations |
| OpenBLAS, GCC runtime, libquadmath, libomp, SLEEF (macOS), nanobind | no | no | bundled or compiled in | `THIRD_PARTY_LICENSES.txt` in `dist-info/licenses/` |
| Vendor model files (7, listed in A5) | yes | yes | no | Per file, `NOTICE` §11 and the A5 table |
| `CLAUDE.md`, `AGENTS.md`, `.claude/` | yes | no (from the next sdist) | no | n/a |
| KiCad-Spice-Library corpus (50k models) | no (gitignored) | no | no | Referenced by commit only (A6) |
| ngspice 47 reference build and source | no (gitignored) | no | no | Built locally from the checksum-pinned tarball |

## History

The September 11 version of this audit found that the earlier `amd.cpp` was an
explicit-graph minimum-degree ordering, not SuiteSparse AMD. Checkpoint 26
corrected the comments and credits. The October 27 port (`8914cf7`) replaced
that implementation with a port of `amd_order`. The commit message reports
the same permutation as the system `libamd` on 3,530 test matrices. Git history
keeps the earlier text.

The November 3 version listed A1–A7 as open. The November 4 update closed
A1–A4 and A7 and recorded the author's decisions on A5 and A6.
