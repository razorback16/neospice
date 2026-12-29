# JOSS manuscript working draft

`paper.md` is complete except for three author facts, each marked
**AUTHOR TO COMPLETE** in the text: a research use of the engine, the AI models,
versions and review statement, and funding. Do not submit while a marker
remains, and do not fill one in by inference.

The sections and metadata follow the
[JOSS paper format](https://joss.readthedocs.io/en/latest/paper.html), checked on
December 11, 2026 with the [submission requirements](https://joss.readthedocs.io/en/latest/submitting.html),
[review criteria](https://joss.readthedocs.io/en/latest/review_criteria.html) and
[AI policy](https://joss.theoj.org/about#ai-policy). The body has about 1,650
words; the limit is 1,750.

## Related publications

`paper.md` does not mention the IEEE Access manuscript in `ieee-access/`
(author decision, 2026-11-04). JOSS asks authors to declare related work that is
published, in review or nearing submission **when they submit**. The manuscript
is public in this repository and uses the same measurements, so decide on that
declaration before submission.

## Bibliography

`paper.bib` has only cited entries. DOIs were confirmed through Crossref on
November 3, 2026. The entries for the Circuit Reference Suite and RSpice point to
the commits that were inspected.

## Evidence for each claim

The paper describes and measures version 0.3.0 (tag `v0.3.0`, `9b306f5`). `EV`
below is [`docs/evidence/joss/2026-12-28-v0.3.0/`](../docs/evidence/joss/2026-12-28-v0.3.0/README.md).

| Claim in the paper | Evidence |
|---|---|
| The code example runs, and the loop reuses the matrix structure | Run with the 0.3.0 wheel; `reuse_statistics()` reports one AC symbolic analysis. |
| Bit-identical batches for any number of threads | `EV/reproducibility/`: 1 to 24 workers |
| One transpose solve per output and frequency; scope of the gradients | [Adjoint gradients](../docs/adjoint-gradients.md) |
| ngspice runs parallel simulations from several copies of the library | [ngspice parallel](https://ngspice.sourceforge.io/parallel.html) |
| Xyce has adjoint DC, transient and AC sensitivities | Xyce Users' Guide 7.10, section 7.10 |
| circulax defines circuits and components in Python | Its [README](https://github.com/gdsfactory/circulax), read December 28, 2026 |
| Setup can dominate a short solve | [Parallel studies](../docs/parallel-studies.md#throughput-compared-with-ngspice-47): the op-amp AC study |
| Pivoting for nonlinear operating points, fill-reducing order otherwise | [Sparse solver details](../docs/sparse-lu/implementation-details.md) |
| 32 models, 91% unchanged translator output | `EV/translator/` |
| 177 of 360 combinations | [Support matrix](../docs/support-matrix.md) |
| 34,818 declarations; 25,776 of 25,784; 3 and 5 known differences; 4,590 solved by neither | [Corpus run](../docs/evidence/corpus/2026-12-28-full-run-models/README.md). No engine source changed between that run and the tag. |
| Causes when neither program solves a circuit | [Classification at `cf883ba`](../docs/evidence/ieee-access/2026-11-11-both-fail/README.md) |
| 1,795 parts that only neospice runs as shipped | The corpus run's `records.tsv.gz`: primary `NEO_ONLY` and driven `MATCH`, without the 11 cases where ngspice timed out |
| Gradients | `EV/adjoint/` |
| Repeated solves | `EV/incremental/` |
| Single simulations, Figure 1b | `EV/benchmark-sparse/`, `EV/benchmark-klu/` |
| Circuit Reference Suite redistributes 209 neospice netlists | Its commit `c9ef9d5`: `cases/neospice_tests_circuits` (194 `.cir`), `_circuits_paired` (14), `_goldens` (1). Its `sims/` has no neospice runner. |
| RSpice recreates the benchmark workloads and uses them by default for paired timing | Its commit `5ede86f`: `tools/rspice-bench/README.md`, `src/population.rs`, `src/paired.rs`. It does not run the neospice engine. |
| AI agents wrote essentially all of the software; the author's role | The author's statement in `ieee-access/main.tex`. The two papers must agree. |

Draw Figure 1 again with:

```sh
python paper/figures/measurements.py docs/evidence/joss/2026-12-28-v0.3.0 paper/figures/measurements.pdf
```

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

The render resolves every reference. Its DOI, dates, editor and reviewer fields
are placeholders of the renderer.
