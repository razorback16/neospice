# JOSS manuscript working draft

`paper.md` is complete except for three author facts, each marked
**AUTHOR TO COMPLETE** in the text: a research use of the engine, the AI models,
versions and review statement, and funding. Do not submit while a marker
remains, and do not fill one in by inference.

The sections and metadata follow the
[JOSS paper format](https://joss.readthedocs.io/en/latest/paper.html), rechecked
on December 11, 2026 with the [submission requirements](https://joss.readthedocs.io/en/latest/submitting.html),
[review criteria](https://joss.readthedocs.io/en/latest/review_criteria.html) and
[AI policy](https://joss.theoj.org/about#ai-policy). The body has about 1,470
words; the limit is 1,750.

## Related publications

`paper.md` does not mention the IEEE Access manuscript in `ieee-access/`
(author decision, 2026-11-04). JOSS asks authors to declare related work that is
published, in review or nearing submission **when they submit**. The manuscript
is public in this repository and uses the same measurements, so decide on that
declaration before submission.

## Bibliography

`paper.bib` has only cited entries. Every URL answered on December 11, 2026.
DOIs were confirmed through Crossref on November 3, 2026. The entries for the
Circuit Reference Suite and RSpice point to the commits that were inspected.

## Evidence for each claim

Section 0 of the [claims ledger](ieee-access/claims.md) holds the measurements at
the tag `ieee-access-evidence-2026-11-11` (`cf883ba`). `EV` below is
`docs/evidence/ieee-access/`.

| Claim in the paper | Evidence |
|---|---|
| Circuit Reference Suite redistributes 209 neospice netlists, credited and hashed | Its commit `c9ef9d5`: `cases/neospice_tests_circuits` (194 `.cir`), `_circuits_paired` (14), `_goldens` (1). It has no neospice runner in `sims/`. |
| RSpice has a `neospice` benchmark suite, the default of its paired command, and two MOS9 tests with neospice circuits | Its commit `5ede86f`: `tools/rspice-bench/README.md`, `src/population.rs` (34 workloads, op-amp substitute), `src/paired.rs`, `crates/rspice-core/tests/devices/mos9_native.rs`. It does not run the neospice engine. |
| Bit-identical batches at 1 to 24 workers | `EV/2026-11-11-study-reproducibility/` (R1t) |
| One transpose solve per output, and per frequency in AC | [Adjoint gradients](../docs/adjoint-gradients.md) |
| Reuse of the symbolic factorization | [Incremental simulation](../docs/incremental-simulation.md) |
| 24 ngspice sessions faster on an op-amp AC study | [Parallel studies](../docs/parallel-studies.md), 0.63× (S1). Measured at `906930c`, not at the tag; the paper gives no figure. |
| Solver selection at 256 unknowns | [Sparse solver details](../docs/sparse-lu/implementation-details.md) |
| 91% of committed lines for 19 device types are tool output | `EV/2026-11-11-provenance/` (P1t) |
| 94 of 207 combinations verified | [Support matrix](../docs/support-matrix.md) (M1t). Recount if tests change. |
| Gradients: 0.70 ms, 105×, 413×, 2.3e-10 | `EV/2026-11-11-adjoint-scaling/` (G1t) |
| Repeated solves: 21×, 70×, 0.79× | `EV/2026-11-11-incremental-resolve/` (I2t) |
| 2.36× over 42 workloads, 1.71× over 38 with KLU; slower on 2 and 5 | `EV/2026-11-11-benchmark/` (B1, B2) |
| 32,677 cases (34,908 minus 2,231); 20,938 of 20,941; 23,541 of 23,558; 6,987 run by neither | `EV/2026-11-11-corpus/`, `EV/2026-11-11-reference-stability/`, `EV/2026-11-11-both-fail/` (C5, C6, C11) |
| 2,362 cases that only neospice runs as shipped | `EV/2026-11-11-parse-robustness/` (N1t). 1,526 of them carry a warning. |
| AI agents wrote essentially all of the software; the author's role | The author's statement in `ieee-access/main.tex`. The two papers must agree. |

The ledger allows the parity figure on stable references (C8) only after an
author decision. The paper does not use it.

## Rendering

Generate `paper.pdf` from the current manuscript before review. Inspect the
rendered pages, metadata and references after every manuscript change. Do not
commit the PDF; it was removed from the tree in `7f81041`.

From the repository root, with Docker available:

```sh
docker run --rm --network=none --cap-drop=ALL \
  --security-opt=no-new-privileges --volume "$PWD/paper:/data" \
  --user "$(id -u):$(id -g)" --env JOURNAL=joss \
  openjournals/inara@sha256:a0414b8b72fd8923917ede614d340d98dc7aa3102aabc2e955e9c02a6100fd62
```

The December 11, 2026 render gave five pages with every reference resolved. Its
DOI, dates, editor and reviewer fields are renderer placeholders.
