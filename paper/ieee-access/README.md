# IEEE Access manuscript (working draft)

`main.tex` is the full system and evaluation paper for neospice, written for
IEEE Access. It is **a working draft and not ready for submission**. Author facts
are marked with orange `[PENDING: ...]` text. Numbers that are still being
measured are marked with red `[TBD: ...]` text. Nothing behind either marker has
been assumed or invented. Every other number has a `% EVIDENCE:` comment in
`main.tex` that names the file in this repository that supports it.

The companion JOSS paper (`../paper.md`) is a short software paper. This paper
carries the evaluation: protocols, measurements, attribution, negative results
and threats to validity. The manuscript discloses the JOSS paper as related
work in preparation (`neospicejoss` in `refs.bib`).

## Files

| File | Owner | Content |
|---|---|---|
| `main.tex` | I1 | Manuscript |
| `refs.bib` | I1 | Bibliography. Every DOI was resolved through the Crossref API on 2026-11-03, and its metadata was checked. |
| `ieeeaccess.cls`, `IEEEtran.cls`, `IEEEtran.bst`, `spotcolor.sty`, `*.fd`, `*.map`, `*.pfb`, `*.tfm`, `logo.png`, `notaglinelogo.png`, `bullet.png` | I1 | Unmodified files from the official IEEE Access template. Not committed; install them with `fetch_template.sh` (see below) |
| `figures/`, `tables/`, `scripts/` | I2 | Generated figures and tables, and the scripts that make them |
| `claims.md` | I3 | Claim ledger |

## Template

These files come from the official IEEE Access LaTeX template,
`ACCESS_latex_template_20260513-1-1.zip`. It was downloaded on 2026-11-03 from
<https://ieeeaccess.ieee.org/authors/preparing-your-article/>, and its SHA-256 is
`60c7efc9db8ac9e8bdb31c550ad4e03cb6f258a878ececc0bc690b6203e45a67`.
The download link is behind a Cloudflare check, so it was fetched with a
browser. The template's sample content (`access.tex`, sample figures, author
photos) is not used. The template was **not** replaced by IEEEtran journal
mode.

The class, style, font and logo files are **not committed**: the fonts are
Adobe-copyrighted and IEEE provides them to authors, not for redistribution.
Download the zip from the page above, then install the files next to
`main.tex`; the script checks the SHA-256 above:

```sh
paper/ieee-access/fetch_template.sh /path/to/ACCESS_latex_template_20260513-1-1.zip
```

## Build

The workstation has no local TeX installation. The build uses TeX Live 2024
from the `openjournals/inara` Docker image, which is already present for the
JOSS paper. That image does not include the Times, Helvetica, Courier, Symbol,
Zapf Dingbats or `cite` packages that `ieeeaccess.cls` needs. Install them once
into a user tree from the frozen TeX Live 2024 repository:

```sh
TEXMF_USER=/path/to/texmf-user   # any writable directory outside the repo
mkdir -p "$TEXMF_USER"
docker run --rm --cap-drop=ALL --security-opt=no-new-privileges \
  -v "$TEXMF_USER:/texmf" --user "$(id -u):$(id -g)" \
  -e HOME=/tmp -e TEXMFHOME=/texmf -e TEXMFVAR=/texmf/var -e TEXMFCONFIG=/texmf/config \
  --entrypoint sh openjournals/inara:latest -c '
    tlmgr init-usertree &&
    tlmgr --usermode \
      --repository https://ftp.math.utah.edu/pub/tex/historic/systems/texlive/2024/tlnet-final \
      install times helvetic courier cite symbol zapfding &&
    updmap-user'
```

Then build from a copy of this directory, so that auxiliary files stay out of
the repository. Network access is not needed:

```sh
BUILD=/path/to/scratch/build
rm -rf "$BUILD" && mkdir -p "$BUILD" && cp -r paper/ieee-access/. "$BUILD"/
docker run --rm --network=none --cap-drop=ALL --security-opt=no-new-privileges \
  -v "$TEXMF_USER:/texmf" -v "$BUILD:/w" -w /w --user "$(id -u):$(id -g)" \
  -e HOME=/tmp -e TEXMFHOME=/texmf -e TEXMFVAR=/texmf/var -e TEXMFCONFIG=/texmf/config \
  --entrypoint latexmk openjournals/inara:latest -pdf -interaction=nonstopmode main.tex
```

With a full local TeX Live, `latexmk -pdf main.tex` in this directory is enough.

The 2026-11-03 build produced 14 pages with no undefined citations or
references. The remaining warnings also occur when the official sample
`access.tex` is built: a 9.3 pt overfull box at `\maketitle`, 29 overfull boxes
in the running header, and two font-shape substitutions. One overfull box is
inside an I2 table (`tables/*.tex`).

### Figures and tables

`main.tex` builds before agent I2's files exist:

- `\figorplaceholder{width}{figures/<name>.pdf}{text}` includes the figure. If
  the file is missing, it draws a framed placeholder.
- `\tableorplaceholder{tables/<name>.tex}{table|table*}{label}{caption}` inputs
  the table file. The file must contain a **complete float** (environment,
  `\caption` and `\label`). If the file is missing, a placeholder float with the
  same label is drawn.

| Referenced file | Label | Section |
|---|---|---|
| `figures/fig_speedup.pdf` | `fig:speedup` | Performance, headline |
| `figures/fig_phase_split.pdf` | `fig:phase_split` | Performance, phase split |
| `figures/fig_corpus.pdf` | `fig:corpus` | Accuracy, corpus |
| `figures/fig_adjoint_scaling.pdf` | `fig:adjoint` | Studies, adjoint |
| `tables/tab_features.tex` | `tab:features` | Architecture |
| `tables/tab_corpus.tex` | `tab:corpus` | Accuracy, corpus |
| `tables/tab_workloads.tex` | `tab:workloads` | Performance, protocol |
| `tables/tab_klu.tex` | `tab:klu` | Performance, KLU |

Table V (study throughput) is written directly in `main.tex`.

## Evidence table

All paths are relative to the repository root. "Dev" marks a development
measurement that is **not** a release-protocol result. The manuscript labels
each of these where it is used.

| Claim in the manuscript | Evidence |
|---|---|
| 2.03× geometric mean (2.02990878), 34/34 lower medians, range 1.01–13.9×, 30 pairs, commit `368e4eb`, clean tree, load average 2.7→2.1 | `docs/evidence/performance/2026-10-15-release-2/` (`timings.csv`, `summary.json`, `manifest.json`, `README.md`) |
| Earlier runs 1.93× and 1.95×; ngspice medians −8% to +5% between runs; `dc_mesh_141` 13.6/15.0/13.9× | `docs/performance-analysis.md`; `docs/evidence/performance/2026-10-14-release/`, `2026-10-15-release/` |
| Benchmark protocol (phases, qualification at 1e-3 relative / 1e-9 floor, warmups, alternation, provenance) | `docs/benchmark-methods.md` |
| Phase split: load 1.80×, analysis 1.98×, cleanup 6.48×; analysis losses on three workloads | Computed from `docs/evidence/performance/2026-10-15-release-2/timings.csv`; also `docs/evidence/ieee-access/2026-11-03-speedup-attribution/README.md` |
| Former losses and their fixes (`b83d973`, `92f2f83`, `368e4eb`); intermediate stamping matrix | `docs/performance-analysis.md` |
| Forced-Markowitz ratios (meshes 1.15/1.02/1.02×; tran grids 3.55/4.84×) (dev) | `docs/evidence/ieee-access/2026-11-03-speedup-attribution/forced-solver-table.csv` |
| 1,127 factorizations in both engines; 115 numeric with forced Markowitz (dev) | `.../2026-11-03-speedup-attribution/gdb-factorization-counts-transcribed.txt` |
| `spFactor` 79.8% vs `refactor_replay_` 74.4%; small-circuit overhead functions; 63%/65% factor-bound (dev) | `.../2026-11-03-speedup-attribution/perf-profiles-transcribed.txt` |
| KLU: 1.38× over 30 accepted workloads, 20 wins, per-workload losses, 3 noise refusals, `op_ac_opa1632` basin change; Sparse control 2.02× (dev) | `docs/evidence/ieee-access/2026-11-03-klu-comparison/` (`README.md`, `summary.json`, `klu-medians.csv`, `klu.log`) |
| Release solver policy (AMD-LU only for linear n≥256; explicit-graph minimum degree) | `git show 368e4eb:src/core/make_solver.cpp`, `git show 368e4eb:src/core/amd.cpp` |
| Current solver policy; basin change on `op_ac_opa1632` (257 unknowns) | `docs/sparse-lu/implementation-details.md`; commit message of `3fd9ca3` |
| SuiteSparse AMD port identical on 3,530 matrices; mesh 3.9/42/363 → 1.6/12/94 ms; tran grid 68/614 → 28/161 ms; 57% of `dc_mesh_141` in old ordering (dev, uncertified) | Commit message of `8914cf7` |
| Post-benchmark analysis times against Sparse/KLU (836/3,705/881 ms, etc.); 1,342 tests (dev, uncertified) | Commit message of `3fd9ca3` |
| Corpus regression check before and after the AMD-LU work: 58,821 bit-identical, 3 changed ≤8.2e-16, 4 timeout transitions; later-run counts not cited (dev) | `docs/evidence/ieee-access/2026-11-03-corpus-amdlu-regression/` |
| Support matrix: 22 rows, 66 verified cells (13 looser), 2 explicit failures, 3 exercised only, 127 untested | `docs/support-matrix.md` (counted) |
| Comparison semantics and error formulas | `docs/validation-methods.md`; `docs/kicad-experiment.md` |
| Sanitizer run: 1,268 tests, 19 leak reports, all in ngspice frames | `docs/validation-methods.md`; `docs/evidence/joss/2026-09-17-checkpoint39-milestone3.json` |
| Corpus design: 34,908 cases, 32,451 driven variants, 67,359 fixtures, 2,073 source files; declared scope: 2,231 cases using PSpice digital primitives out of scope (in scope 32,677 cases, 62,897 fixtures) | `docs/kicad-experiment.md`; `docs/evidence/joss/2026-09-10-kicad-input-manifest-v1.json.gz`; `docs/evidence/corpus/2026-11-04-digital-scope/` |
| Corpus outcomes (checkpoint 36, in scope): per-variant counts, 95.8%/96.6% conditional match, 10,018 both-trivial; former classes of the excluded fixtures | `docs/evidence/corpus/2026-11-04-digital-scope/data/scoped-summary.json`; `docs/evidence/joss/2026-09-11-checkpoint36-corpus-run47-summary.json`; `docs/evidence/joss/2026-09-11-validation-36.json` |
| Mismatch triage: 866 in-scope primary mismatches; class counts; root causes A/B/C; silent digital drop (407 primary mismatches and 104 accidental matches, now out of scope); 153 XSPICE digital cases still in scope; varistors unadjudicated | `docs/corpus-mismatch-triage.md`; `docs/evidence/corpus/2026-11-04-digital-scope/README.md` |
| Robustness to library defects: 1,854 validated cases in 17 libraries (1,825 clean); in scope, 3,809 of 7,661 (50%) trivial and 1,854/1,937 (95.7%) agree; 6 libraries hold 1,617; 264 with >1 kV primary nodes; 4,508 unvalidated in scope | `docs/evidence/ieee-access/2026-11-03-parse-robustness/` (`README.md`, `checkpoint36-summary.json`, `checkpoint36-classification.json.gz`, spot checks); `docs/evidence/corpus/2026-11-04-digital-scope/data/robustness-scoped.json` |
| Fuzzing: 3 rounds, 1.95 M + 0.72 M runs, 35 crashes + 1 OOM → 8 defects fixed in `f33a3e5`; HiSIM-HV; open timeouts | `docs/fuzzing.md` |
| Study throughput at N=10,000 (OP 1.6×, tran 5.3×, AC 0.63×, 245× only vs process-per-sample) | `docs/parallel-studies.md`; `docs/evidence/performance/2026-10-14-study/study-10000.json` |
| Reproducibility: 12/12 bit-identical batches at 1–24 workers, 0 standalone mismatches | `docs/parallel-studies.md` (Reproducibility check) |
| Filter case study: 161×/60× at 201 params, tuning 0.363→0.0773 dB, 70.56% yield in both engines | `examples/filter_design/README.md`, `examples/filter_design/results.json` |
| Adjoint scaling 1–201 params: `.sens`/adjoint 72→432×, ng FD/adjoint 7→218×, 288× with parse, agreement 2.3e-10 (dev, load average about 20) | `docs/evidence/ieee-access/2026-11-03-adjoint-scaling/` (`README.md`, `results-pcore3.json`) |
| Incremental re-solve: 2.4–2.7× vs fresh on meshes, 14×/101× vs ngspice `alter`, bit-identical linear results (dev, load average about 20) | `docs/evidence/ieee-access/2026-11-03-incremental-resolve/` |
| Code size (about 200k engine lines, 37k test lines) | `wc -l` over `src/ include/ python/` and `tests/` at `3fd9ca3` |
| Author name, affiliation, AI tools used in development | `docs/joss-author-information.md` |
| ngspice features (shared library, parallel instances, `.sens`, KLU without noise, OSDI) | ngspice 47 manual (sections 11.1.1, 11.3.5, 11.3.7, checked 2026-11-03); `docs/industry-comparison.md` |

## Open items

- `main.tex` has no remaining `[TBD]` markers. The NEO_ONLY adjudication,
  adjoint scaling and incremental re-solve numbers that were open are now cited
  from I3's archives under `docs/evidence/ieee-access/`.
- `[TBD]` cells inside I2's tables (unknown counts for the THS4131 workloads,
  and Xyce cells not covered by the repository's source review).
- `[PENDING]` author items: IEEE membership, co-authors, department and e-mail,
  funding and conflicts of interest, the AI-use statement (tools, versions,
  scope, human review), biography and photograph, an archived release with a
  DOI, and the wording of the JOSS disclosure.
- Claims from project notes that are **not** in the manuscript because the
  repository has no evidence for them: "ngspice Sparse spends 92% of
  `dc_mesh_141` in reorder", and the exact "about 5.7× cheaper per refactor"
  factor.
