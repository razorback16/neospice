# JOSS manuscript working draft

`paper.md` is a reviewable working draft, **not a submission-ready paper**.
The supplied author, affiliation and ORCID are included. Pending author facts
are visibly marked; no adoption, funding declaration, human review or DOI has
been invented. The date is the preparation date, not a journal submission date.

The draft follows the six required sections (Summary, Statement of need, State
of the field, Software design, Research impact statement, AI usage disclosure)
and the YAML/BibTeX structure in the
[official JOSS paper format](https://joss.readthedocs.io/en/latest/paper.html).
It adds two short sections, Functionality and scope, and Quality control. The
format, [review criteria](https://joss.readthedocs.io/en/latest/review_criteria.html),
[submission requirements](https://joss.readthedocs.io/en/latest/submitting.html)
and [AI policy](https://joss.theoj.org/about#ai-usage-policy) were rechecked on
November 3, 2026. The body is about 1,700 words, within the 750–1,750 guidance.

## Relation to the IEEE Access paper

A longer system and evaluation paper is in preparation for IEEE Access
([`ieee-access/`](ieee-access/)). JOSS asks authors to disclose related
publications that are published, in review or nearing submission, so
`paper.md` names it. The two differ in emphasis. This paper describes the
software package: its purpose, interfaces, scope and quality control. The
IEEE Access paper covers the solver design and performance evaluation in
detail. Keep the overlap to short summaries of the same evidence, and update
the disclosure with the final title and status of the other paper.

## Bibliography

`paper.bib` contains primary references, each checked against its publisher
or project page on November 3, 2026. DOIs were confirmed through Crossref.

- SPICE lineage: Nagel's SPICE2 memorandum (UCB/ERL M520) and Quarles's SPICE3
  thesis (UCB/ERL M89/42).
- Formulation: modified nodal analysis (Ho, Ruehli and Brennan, 1975) and the
  adjoint network (Director and Rohrer, 1969).
- Sparse solvers: Sparse 1.3 (netlib), AMD (SIAM J. Matrix Anal. Appl. 1996
  and ACM TOMS Algorithm 837), KLU (ACM TOMS Algorithm 907).
- Simulators and tools: the ngspice 47 user's manual and shared-library and
  parallel pages, the Xyce 7.10 users' guide (OSTI DOI) and Sandia pages,
  Gnucap, PySpice, Qucs-S, and the KiCad Spice Library at the corpus commit.

The BSIM and HiSIM models are adapted from ngspice, and the per-model
attribution is in `NOTICE`. They are not cited separately. OSDI and OpenVAF are
not used by neospice and are not cited.

## Evidence and unfinished claims

| Manuscript claim | Evidence | Status |
|---|---|---|
| Author, affiliation, ORCID, use of Codex and Claude Code | [Author information](../docs/joss-author-information.md) | Author-supplied. Tool versions, historical scope and the human-review assertion are pending. |
| Lineage from SPICE3 and ngspice; no new algorithm or model claimed | [CREDITS](../CREDITS.md), [NOTICE](../NOTICE) | Supported. The attribution audit is still open. |
| Library, CLI, Python on PyPI, WebAssembly build | [README](../README.md), [WebAssembly](../docs/webassembly.md), [Circuit Lab](../docs/circuit-lab.md) | Supported. |
| Analyses and devices listed in Functionality | [Capabilities](../docs/capabilities.md) | Supported. Implementation lists, not reference coverage. |
| Support matrix: 198 cells; 66 compared with ngspice 47 (13 looser than 1e-3); 3 exercised only; 2 explicit rejections; 127 uncovered | [Support matrix](../docs/support-matrix.md), counted November 3, 2026 at `3fd9ca3` | Supported. CI fails if the matrix is stale. Recount if the tests change. |
| Sweeps parse once; per-sample circuits; GIL released; seeded Monte Carlo | [Parallel studies](../docs/parallel-studies.md) | Supported. |
| Bit-identical batches at 1, 2, 4, 8, 16 and 24 workers | [Parallel studies, reproducibility check](../docs/parallel-studies.md#reproducibility-check) | Supported for one build and platform (October 14, 2026). |
| Adjoint DC and linear AC gradients, one transpose solve per output | [Adjoint gradients](../docs/adjoint-gradients.md) | Supported. |
| Incremental DC/AC reuse of symbolic factorization | [Incremental simulation](../docs/incremental-simulation.md) | Supported. No transient resume. |
| AC starts from the OP pivot order; noise reuses one complex factorization | [Performance analysis](../docs/performance-analysis.md#former-losses), [industry comparison](../docs/industry-comparison.md) | Supported. |
| AMD port and AMD-ordered LU at 256 or more unknowns; nonlinear OP stays on Markowitz | [Sparse solver details](../docs/sparse-lu/implementation-details.md), commits `8914cf7` and `3fd9ca3` | Supported. Subsequent development, after the citable benchmark. No numbers cited. |
| CI builds pinned ngspice 47, checks the matrix, rejects skipped tests | [CI workflow](../.github/workflows/ci.yml), [validation methods](../docs/validation-methods.md) | Supported. |
| Corpus: 34,908 declaration cases, 32,451 driven variants, 67,359 OP runs, frozen before execution | [KiCad experiment](../docs/kicad-experiment.md) | Supported (input and coverage description). |
| Corpus accuracy: 20,027 of 21,300 primary and 22,447 of 23,719 driven fixtures matched; 10,121 trivial primary matches | [Checkpoint 36 summary](../docs/evidence/joss/2026-09-11-checkpoint36-corpus-run47-summary.json) | Recorded, but from September 11, 2026, before the current revision. Labelled as such. The script that computes `both_trivial_matches` is not in the tree; confirm its definition. |
| 194 in-scope primary mismatches, 181 match when driven | [Corpus mismatch triage](../docs/corpus-mismatch-triage.md) | Recorded against checkpoint 36. The scope rule is the triage page's own extension. |
| Corpus run of `3fd9ca3` against `b394d70` (October 28, 2026), no regressions | None in the repository | **Needs evidence.** Not cited. |
| Fuzzing: two targets, eight defects fixed, open timeouts | [Fuzzing](../docs/fuzzing.md) | Supported. |
| Sanitizer run of 1,268 tests; leaks traced to ngspice; UBSan warning open | [Validation methods](../docs/validation-methods.md#memory-checks), checkpoint 39 record | Supported. |
| 2.03× geometric mean, 34 of 34 wins, revision `368e4eb`, ngspice 47 default Sparse, one thread, 30 pairs | [Performance analysis](../docs/performance-analysis.md), [release-2 evidence](../docs/evidence/performance/2026-10-15-release-2/README.md) | Supported. The citable benchmark. It does not cover the later AMD-LU work. |
| Study throughput at N = 10,000: OP 1.6×, transient 5.3×, AC 0.63× against 24 ngspice sessions | [Parallel studies](../docs/parallel-studies.md#throughput-compared-with-ngspice-47), [study evidence](../docs/evidence/performance/2026-10-14-study/README.md) | Supported (revision `906930c`). |
| Filter example: adjoint matches `.sens` to 9e-11; 161× at 201 parameters; yield 70.56% in both engines | [Filter design example](../examples/filter_design/README.md), `results.json` | Supported (revision `906930c`). The timing is indicative: the host was loaded, with a load average of about 6. |
| KLU: the benchmark omits it; uncertified measurements suggest KLU is faster on at least one large AC workload | Commit message of `3fd9ca3` (pinned, interleaved runs on a loaded host) | Uncertified development measurement, labelled as such. **Needs evidence:** the 1.38× geometric mean and 20 of 30 wins against ngspice with `option klu` have no repository record and are not cited. |
| Limitations: no digital engine, no Verilog-A, VDMOS AC/noise rejected, no DC time limit | [Capabilities](../docs/capabilities.md), [README](../README.md), [fuzzing](../docs/fuzzing.md) | Supported. |
| Actual research workflow and impact | None | **Pending author evidence.** Demonstrations must not be described as adoption. |
| AI-use details, funding, conflicts, contributions, human review | [Author information](../docs/joss-author-information.md) | **Pending author confirmation.** |
| Eligibility (six months public), independent installation | [JOSS requirements](../docs/joss-requirements-checklist.md), [public history](../docs/joss-public-history.md) | Pending. |

Removing the pending markers alone cannot close the readiness goal.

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

The November 3, 2026 render used the pinned image already present locally
(LuaHBTeX, TeX Live 2024). It produced a five-page draft-watermarked PDF with
all 18 references resolved. Its `10.xxxxxx/draft` DOI, 1970 submission date,
editor and reviewer entries and unassigned volume and page fields are renderer
placeholders, not journal metadata. No DOI, submission or editorial appointment
exists for this draft. The PDF is not tagged; recheck the current journal
rendering and accessibility pipeline for the final candidate. Intermediate
JATS output is ignored.

The final release still needs an updated, inspected PDF whose substantive
claims trace to final measurements and confirmed human facts.
