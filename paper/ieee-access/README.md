# IEEE Access manuscript (working draft)

`main.tex` is the IEEE Access system paper for neospice. It is **a working
draft and not ready for submission**. Author facts and author decisions are
marked with orange `[PENDING: ...]` text; nothing behind a marker has been
assumed. Every number has a `% EVIDENCE:` comment that names its row in
`claims.md`. Every measurement comes from section 0 of the ledger, which holds
the evidence measured at the tag `ieee-access-evidence-2026-11-11` (`cf883ba`);
the paper also cites the static rows C1, C1s, Y1–Y3, W1 and W2.

The structure, message and writing rules come from the rewrite design
(`docs/superpowers/specs/2026-11-07-paper-rewrite-design.md`, kept outside git):

- The message is the simulator: an open-source SPICE engine built as a library
  for industrial, automated use. Comparison with ngspice 47 is the
  verification method of the development. It is never the subject of the
  paper, its title or its abstract.
- The lead results section is what neospice improves (Section V). The
  verification outcome follows it (Section VI).
- No numbers in the abstract or conclusion, and one home for each claim.
- AI-assisted development is described once, in Section IV. The disclosure is
  in the Acknowledgment, where IEEE requires it (the system, the sections and
  the level of use).

The companion JOSS paper (`../paper.md`) is a short software paper.

## Files

| File | Owner | Content |
|---|---|---|
| `main.tex` | I1 | Manuscript |
| `refs.bib` | I1 | Bibliography. Every DOI was resolved through the Crossref API on 2026-11-03; the four entries added on 2026-11-12 were checked against Crossref and arXiv. |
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

The rewritten draft has not yet been built with the official class; see
"Open items".

### Figures and tables

The rewritten draft includes two generated figures and writes its tables
directly in `main.tex`:

| File | Label | Script | Data |
|---|---|---|---|
| `figures/fig_speedup_2026-11-11.pdf` | `fig:speedup` | `scripts/fig_speedup_tag.py` | `docs/evidence/ieee-access/2026-11-11-benchmark/{sparse,klu}/` |
| `figures/fig_adjoint_scaling_2026-11-11.pdf` | `fig:adjoint` | `scripts/fig_adjoint_scaling.py <results.json> --out fig_adjoint_scaling_2026-11-11.pdf` | `docs/evidence/ieee-access/2026-11-11-adjoint-scaling/results.json` |

Regenerate them with:

```sh
paper/ieee-access/scripts/run.sh paper/ieee-access/scripts/fig_speedup_tag.py
paper/ieee-access/scripts/run.sh paper/ieee-access/scripts/fig_adjoint_scaling.py \
  docs/evidence/ieee-access/2026-11-11-adjoint-scaling/results.json \
  --out fig_adjoint_scaling_2026-11-11.pdf
```

The other files in `figures/` and `tables/` hold data from earlier revisions
(checkpoint 36, `368e4eb`, `3fd9ca3`). The rewritten draft does not include
them; `make_all.sh` still regenerates them for the record.

## Evidence

`claims.md` is the evidence table: each row gives the value, the evidence path,
the conditions and whether the number is citable. The rows the draft uses are
B1–B3, C1, C1s, C5–C11, CC1, D1, N1t, G1t, I2t, I3t, R1t, M1t, P1t, L1t, X1,
Y1–Y3, W1 and W2.

## Open items

- `[PENDING]` author decisions: the title (a proposal); whether the `pwrs`
  negative-base result and the four other differences of Section V-F (switch
  `.ac` sign, second-`.tran` breakpoints, capacitor `m=` lowering, BSIM4 model
  check) are proven ngspice 47 defects, on which C8 depends; and the plan
  column of Table V.
- `[PENDING]` author facts: the tools and models used, IEEE membership, co-authors, department and e-mail,
  funding and conflicts, the AI statement in IEEE's form, biography and
  photograph, a pushed tag with an archived DOI, and the JOSS disclosure wording.
- Table I states strengths and limits of other simulators from their own
  documentation (ledger row Y3). The author should confirm each row before
  submission.
- Build: a check build on 2026-11-13 used a stand-in class (the IEEE Access class
  files were not installed). The stand-in prints the title, abstract and index
  terms across both columns, as the journal does, in Computer Modern. It had no
  undefined citations or references and no overfull boxes; the draft has not
  been built with the official class.
