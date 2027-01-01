# IEEE Access manuscript

`main.tex` is the IEEE Access system paper for neospice 0.3.1. Facts that only the
author can supply are marked with orange `[PENDING: ...]` text; nothing behind a marker
has been assumed. Each measured statement has an `% EVIDENCE:` comment that names its row
in `claims.md`.

Rules for the text:

- The subject is the simulator: an open-source engine built as a library for automated
  design. Comparison with ngspice 47 is the verification method. It is never the subject
  of the paper, its title or its abstract.
- Measured numbers appear only in the results (Sections V and VI) and their tables. The
  abstract, the introduction and the conclusion have none. Each claim has one home.
- Losses and limits are reported beside the gains.
- AI-assisted development is described once, in Section IV. The disclosure that IEEE
  requires (the system, the sections and the level of use) is in the Acknowledgment.

## Files

| File | Content |
|---|---|
| `main.tex`, `refs.bib` | Manuscript and bibliography. DOIs were checked against Crossref |
| `claims.md` | The evidence for each number |
| `figures/fig_architecture.tex`, `figures/fig_verification_loop.tex` | Sources of the two diagrams |
| `figures/fig_gradient_time.pdf`, `figures/fig_speedup_ratio.pdf` | Measured figures, made by `scripts/figures_measured.py` |
| `ieeeaccess.cls` and the class, style, font and logo files | From the official template. Not committed; see below |

The other files in `figures/`, `tables/` and `scripts/` belong to earlier measurements. The
manuscript does not use them.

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

The build uses TeX Live 2024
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

The log then contains several `Overfull \hbox (505.12177pt too wide) ... while \output is
active` messages. They come from the page layout of the class and have no visible effect.

### Figures

```sh
paper/ieee-access/scripts/run.sh paper/ieee-access/scripts/figures_measured.py
```

draws the two measured figures from `docs/evidence/ieee-access/2026-12-31-v0.3.1/`. The diagrams
are separate documents, because TikZ and the IEEE Access class do not load together. Build
`figures/fig_architecture.tex` and `figures/fig_verification_loop.tex` with `pdflatex` in
the same container and copy the PDF files to `figures/`.

## Before submission

- Fill the `[PENDING]` markers: IEEE membership grade, city and e-mail, funding statement,
  DOI of an archived release, AI models and versions with the statement of review, and the
  biography with photograph.
- Confirm the title and Table I. The table describes other simulators from their own
  documentation.
- Tell the editor about related manuscripts that are under review at that time, such as the
  JOSS paper (`../paper.md`).
