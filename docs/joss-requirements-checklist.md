# JOSS requirements and evidence

**Rechecked December 11, 2026** against the official JOSS documentation. This is
an author-preparation checklist, not an editorial decision. Engineering status
is tracked in [JOSS progress](joss-progress.md).

Sources, all fetched November 3, 2026:

| Short name | URL |
|---|---|
| Submitting | <https://joss.readthedocs.io/en/latest/submitting.html> |
| Review criteria | <https://joss.readthedocs.io/en/latest/review_criteria.html> |
| Review checklist | <https://joss.readthedocs.io/en/latest/review_checklist.html> |
| Paper format | <https://joss.readthedocs.io/en/latest/paper.html> |
| AI policy | <https://joss.theoj.org/about#ai-policy> (the same text also appears in Submitting) |

The documentation source is `openjournals/joss`, `docs/`. Its last change on
November 3 was commit `d462354` (October 17, 2026). The repository head was
`657a0ad` (October 28, 2026). The AI-policy text on the about page last changed
on August 25, 2026.

## Changes since the September 10–11 check

Every `docs/` commit since September 10 was read. None of them adds or removes
an author requirement. The changes are:

- **October 16 (`3d4bb98`, merged October 17):** Submitting now tells authors
  to review the review criteria and the review checklist before they submit.
  Both are now explicit submission material. The rows below cover both.
- **October 16 (`fe7114c`):** the editorial flowchart now shows a scope check.
  The pre-review screening gates themselves did not change.
- **October 6–7 (`27c1662`, `5f00295`):** Paper format: the YAML `title` must
  be plain text, with no backticks, because it is reused in citation metadata.
  The current `paper/paper.md` title complies.
- **October 16 (`7807b13`):** reviewer guidelines: reviewers must not offer to
  review in a submission thread. If the authors recruit reviewers privately,
  this can look like a conflict of interest. Do not ask contacts to volunteer.
- **Editor tooling only:** September 18–21 (sample messages, a submission block
  list by ORCID iD or repository). No author impact.

Two gates already existed on September 10 but were missing from the
September record. They are recorded now:

- JOSS says it runs "automated checks on commit distribution".
- A history "concentrated into a short window" is grounds for desk rejection.

The previous AI-policy link anchor (`#ai-usage-policy`) does not exist. The
correct anchor is `#ai-policy`.

## Pre-review screening gates (desk-rejection gates)

Source: Submitting, "Pre-review screening criteria"; Review criteria,
"Development history and open-source practice".

| Gate (as stated by JOSS) | Status | Evidence and remaining work |
|---|---|---|
| Public for **more than six months** before submission, **with active development spanning that period**. | **Met; risk remains on development spread.** | **Author statement (2026-11-04):** the repository has been public since GitHub created it on 2026-04-18 17:59 UTC, so six months were completed on 2026-10-18. The April 15 date is the first local commit, made before the repository existed on GitHub. Third-party evidence: a star from a non-collaborator on 2026-05-02 23:03 UTC is the earliest proof of public visibility. Six months from that date ended on 2026-11-02. GitHub erases stars when a repository is made private, so the repository has stayed public since then. Commits fall in every month from May to October except July (gaps of 48 and 41 days). See [public history](joss-public-history.md). |
| Development must not be "concentrated into a few days or weeks". JOSS checks commit distribution automatically. | **At risk.** | Commits per month on `main`: April 457, May 112, June 44, July 0, August 12, September 27, October 34, November 207. Half of the commits are from April, and about 87% of the source insertions made by early November predate May 3. Be ready to explain this to the editor (for example, mechanical translation with `tools/ngspice_migrate`). |
| Evidence of research use, at least by the developers. Aspirational use is not sufficient. | **Not met (pending author).** | Two outside projects reuse the neospice circuits and benchmark design (see [paper evidence](../paper/README.md)). This is external reuse, but neither project runs the engine, and JOSS does not say whether such reuse satisfies the gate. The paper needs one research use of the engine from the author. JOSS accepts private use that is demonstrated to the editors. |
| Good open-source practice. For a single author, *multiple* indicators: public commit history over time, tagged releases or a changelog, tests and CI, documentation, CONTRIBUTING, and support/governance expectations. | **Mostly met.** | Tags `v0.1.0` and `v0.2.0`, PyPI releases, [changelog](../CHANGELOG.md), test suites, documentation, and CONTRIBUTING with support and maintenance statements. Open: the last two CI runs on `main` failed (see [progress](joss-progress.md)), GitHub has no release objects, and PyPI 0.2.0 is older than the revision the paper measures. |
| Iterative development over time, not one burst. | **At risk** (same evidence as the concentration gate). | Gaps: June 19 to August 7, then August 7 to September 17. |
| Strong positive signal (not a gate): engagement beyond the authors. | **Improved.** | Reuse by the Circuit Reference Suite and RSpice. GitHub on December 11: 28 stars, 1 fork, 0 issues, 0 pull requests. |

## Submission requirements

Source: Submitting, "Submission requirements".

| Requirement | Status | Evidence |
|---|---|---|
| OSI open-source license | Met | `LICENSE` is MIT. The GitHub API reports `mit`. The component terms in [attribution audit](joss-attribution-audit.md) remain open. |
| Browsable source, open issue tracker, change proposals without manual account approval; clone without registration | Met | Public GitHub repository, `has_issues: true`, pull requests allowed. The API was checked November 3. A clean anonymous clone was not repeated. |
| Obvious research application | Author must establish | The paper must state it. See research use above. |
| Submitting author is a major contributor and has a GitHub account | Met by history; the author confirms | 678 of 683 commits are by `razorback16`. The account's link to the named author is an author statement. |
| Paper must not focus on new research results | Paper owner (J1) checks | — |
| `paper.md` and BibTeX in the Git repository with the software | Met locally | `paper/paper.md`, `paper/paper.bib`. Not yet pushed. |
| Review criteria and review checklist met (explicit since October 16) | See tables below | — |
| Declare related publications (published, in review, or nearing submission) | **Author decision needed** | The IEEE Access draft is public in `paper/ieee-access/` and uses the same measurements. The 2026-11-04 decision was to declare it only once submitted. JOSS also asks about work nearing submission, so confirm this at submission. |
| Feature-complete, packaged to community standards, designed for maintainable extension | Mostly met | `pyproject.toml` (scikit-build-core, nanobind). PyPI wheels: manylinux x86_64/aarch64, macOS arm64; an sdist exists. The open numerical findings in progress define the remaining scope. |

## Review checklist and criteria

Source: Review checklist; Review criteria.

| Area | Status | Evidence required to close |
|---|---|---|
| Conflict of interest, code of conduct | Reviewer-side | — |
| License and attribution | **Open** | See the [attribution audit](joss-attribution-audit.md). Closed: the BTF label, the Sparse 1.3 notice, the full ngspice license text, the wheel license file and the sdist agent files. Open: vendor models without an explicit redistribution grant, kept by author decision (A5 residual risk). |
| Contribution and authorship | Pending author | Author list and contributions. See [author information](joss-author-information.md). |
| Scope and significance | Pending author | Research use. |
| Development timeline / open development / collaborative effort | At risk | See the gates above. |
| Installation proceeds as documented | Partly met | The PyPI 0.2.0 wheel installs in a clean Python 3.12 venv and runs the README example (prints `5.0`). Checked November 3; this is not the 3fd9ca3 candidate. Independent tester pending. |
| Functionality confirmed | Open | Open numerical findings in [progress](joss-progress.md). |
| Performance claims confirmed | Evidence exists for `cf883ba` | `docs/evidence/ieee-access/2026-11-11-benchmark/`, with scripts and raw data. |
| Statement of need, dependencies, examples, API documentation | Met in documentation | README, `docs/building.md`, API guides. Recheck against the final candidate. |
| Automated tests | Met | CTest and the Python suites in CI. |
| Community guidelines: contribute / report issues / seek support | Met | [CONTRIBUTING](../CONTRIBUTING.md). |
| Paper sections: Summary, Statement of need, State of the field (with build vs. contribute), Software design, Research impact statement, AI usage disclosure | Written | Three author facts are marked in `paper/paper.md`. |
| Paper length 750–1,750 words; plain-text title | Met | About 1,470 words. |
| References complete, proper citation syntax | Met | All entries are cited and resolve. |

## AI disclosure and human responsibilities

Source: AI policy (unchanged since August 25, 2026).

The disclosure must state:

- the tools and models used, with versions, and where they were used (code,
  paper text, documentation);
- the nature and scope of the assistance;
- a human assertion that the authors reviewed, edited and validated all
  AI-assisted output and made the core design decisions.

Conversation with editors and reviewers must be human-written; translation is
the only exception. Authors stay responsible for accuracy, originality,
licensing and legal compliance. An incomplete disclosure may be treated as an
ethical breach.

| Item | Status |
|---|---|
| Tools | The author has confirmed Codex and Claude Code. The repository also contains `claude` commits (5, May 24, via claude.ai), `CLAUDE.md`, `AGENTS.md` and `.claude/commands/migrate-device.md`. These files are also in the PyPI 0.2.0 sdist. |
| Models and versions, scope by area, review method | Pending author. See the questionnaire in [author information](joss-author-information.md). |
| Human review assertion | **Blocking; pending author.** JOSS requires the statement that the author reviewed, edited and validated all AI-assisted output. The public IEEE draft says that the author did not review every line and spot-checked the rest. The two statements cannot both stand. Automated tests cannot supply it. |

## Policies

| Item | Status |
|---|---|
| Funding sources and sponsor involvement | Pending author |
| Conflicts of interest (financial, personal, professional) | Pending author |
| Authorship (co-authors agree and are accountable) | Pending author |
| Respond to reviewers within 2 weeks; changes within 4–6 weeks | Note for the author |
| After acceptance: tagged release, archive (Zenodo or figshare), DOI | User actions after review |

This goal prepares local artifacts only. Submission, correspondence, pushing,
release publication and DOI creation are user actions.
