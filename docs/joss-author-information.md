# JOSS author information

## Facts supplied by the user (September 10, 2026)

- Author: Subhagato Dutta.
- Affiliation: Carnegie Mellon University.
- ORCID: [0009-0007-7724-8863](https://orcid.org/0009-0007-7724-8863).
- AI tools used during development: Codex and Claude Code.

These are the author's statements. They were not verified against
institutional or identity records. Use of the tools does not establish human
review or approval.

**All other author facts are pending, by the user's choice.** Do not infer or
fill them in.

## Questionnaire

Answer every item in one reply. Write "none" or "not applicable" where
applicable; JOSS needs explicit statements for funding, conflicts and AI use.
The JOSS requirement behind each item is in the
[requirements checklist](joss-requirements-checklist.md).

### 1. Research use (desk-rejection gate)

1. Describe at least one research task in which you, or someone else, used
   neospice for a scientific or engineering result: the research question,
   the analyses run, and the result. Demonstrations and benchmarks do not
   count.
2. Is the result public (paper, preprint, thesis, dataset, talk)? Give a
   citation or link. If it is private, can you show it to the editors in
   confidence?
3. Name any users or groups outside the author team, and say whether each may
   be named.

### 2. Authors and contributions

1. Is Subhagato Dutta the only author? If not, give each co-author's name,
   ORCID, affiliation and agreement to be listed.
2. For each author, list their contributions (for example: architecture,
   numerical methods, device migration, validation, Python API, Circuit Lab,
   documentation, paper).
3. Is the GitHub account `razorback16` (678 of 683 commits) yours?

### 3. AI tool use (required disclosure)

For each tool, give the following:

| Field | Codex | Claude Code | Other (claude.ai, ChatGPT, Copilot, …) |
|---|---|---|---|
| Models and versions, with approximate dates of use | | | |
| Where used: source code, tests, documentation, paper text, figures | | | |
| Kind of help: generation, refactoring, translation (e.g. through `tools/ngspice_migrate` or `.claude/commands/migrate-device.md`), test scaffolding, debugging, copy-editing, drafting | | | |
| Approximate share of the code base or paper | | | |
| How you reviewed and validated the output: code review, ngspice 47 comparison, tests, manual checks | | | |

The repository already shows the following:

- 5 commits by `Claude <noreply@anthropic.com>` from claude.ai (May 24,
  documentation).
- `CLAUDE.md`, `AGENTS.md` and `.claude/commands/migrate-device.md`. These
  files are also in the PyPI sdist.
- Agent-run preparation of the JOSS and IEEE Access materials (see
  "Observed assistance" below).

Confirm or correct each item.

**Human-review assertion.** Can you state truthfully: "The human author(s)
   reviewed, edited and validated all AI-assisted outputs and made the core
   design decisions"? If not, say which parts this does not cover. List the
   core design decisions that were yours.

### 4. Funding and conflicts

1. Funding sources for this work (grants, employer time, sponsorship), and
   whether any sponsor had a role in it. If unfunded, write "none".
2. Conflicts of interest: employment, consulting, equity or other financial
   interests related to circuit simulation, EDA or the cited tools. If there
   are none, write "none".

### 5. Public history and related publications

1. You stated that the repository has been public since 2026-04-15. GitHub
   records its creation at 2026-04-18 17:59 UTC, and the earliest
   third-party evidence of visibility is a star on 2026-05-02. Was the code
   public anywhere before April 18 (another host, an earlier repository
   name, a deleted repository)? If so, give a link or other evidence.
   Otherwise, may the papers use April 18 (creation) or May 2 (evidenced)?
2. List related publications that are published, in review, or nearing
   submission. The IEEE Access system paper is in preparation; give its
   status and planned submission date. JOSS asks for this declaration.
3. Most source insertions were committed between April 15 and May 2. What
   should the paper say about this (for example, mechanical translation of
   ngspice device code)?

### 6. Human checks

1. **Independent installation tester:** a colleague not involved in
   development installs neospice from the release candidate on their own
   machine, following only the README and `docs/building.md`, and runs one
   example. Give their name or role, the platform, and whether they may be
   acknowledged. JOSS asks that "a colleague has tried it".
2. Who will approve the final paper text before submission?

### 7. Decisions needed from the attribution audit

1. Vendor models in git and in the sdist (`ths4131.lib`, `tlv3201.lib`,
   `examples/tlv3201.txt`, `opa1632.lib`, `bc547a.lib`, `CD4001.ckt`): for
   each, remove, replace or seek permission? See audit row A5.
2. KiCad corpus: confirm that reviewers get no archive and use the pinned
   upstream clone plus freeze-manifest hashes (row A6).

## Observed assistance during this preparation

Codex and Claude Code agents have done the following during JOSS and IEEE
Access preparation:

- inspected source and reference implementations;
- edited numerical, validation and solver code, and added tests;
- run builds, test suites and corpus comparisons;
- prepared the audit, progress, methodology and requirements documents, the
  manuscript drafts and the bibliographies.

The checkpoint artifacts record the automated verification and its remaining
failures. These observations cover the preparation work only, not the full
development history or the author's review of it. No human approval is
implied.
