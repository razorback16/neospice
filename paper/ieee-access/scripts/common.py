"""Shared helpers for the IEEE Access figure and table scripts.

Every script calls `log_input()` on each file it reads. The log line gives the
repository-relative path, the size and the SHA-256, so that a reader can check
that a figure was made from the archived evidence.

Conventions:
  * single-column IEEE width 3.5 in, vector PDF, TrueType fonts embedded
    (pdf.fonttype 42), no creation date in the PDF so reruns are byte-stable;
  * Okabe-Ito colours (colour-blind safe) plus distinct markers and hatches so
    that every series can still be told apart in greyscale;
  * a missing input never becomes an invented number: the script draws the
    figure frame and writes a "DATA MISSING: <what>" watermark instead.
"""
import csv
import gzip
import hashlib
import json
import math
import os
import random
import statistics
import sys
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parent
PAPER = SCRIPTS.parent
REPO = PAPER.parents[1]
FIGURES = PAPER / "figures"
TABLES = PAPER / "tables"
DATA = SCRIPTS / "data"

RELEASE2 = REPO / "docs/evidence/performance/2026-10-15-release-2"
IEEE_EVIDENCE = REPO / "docs/evidence/ieee-access"
CORPUS_SUMMARY = REPO / "docs/evidence/joss/2026-09-11-checkpoint36-corpus-run47-summary.json"
CORPUS_RECORDS = REPO / "docs/evidence/joss/2026-09-11-checkpoint36-corpus-run47-records.json.gz"
CORPUS_TRIAGE = REPO / "docs/evidence/joss/2026-09-11-checkpoint36-triage.md"
# Declared scope: PSpice digital primitives are out of scope (2026-11-04).
CORPUS_SCOPE_DIR = REPO / "docs/evidence/corpus/2026-11-04-digital-scope"
CORPUS_SCOPE = CORPUS_SCOPE_DIR / "scope-digital-v1.json"
CORPUS_SCOPED_SUMMARY = CORPUS_SCOPE_DIR / "data/scoped-summary.json"
RELEASE2_SAMPLES = DATA / "release2-timings.jsonl.gz"

# Okabe-Ito palette.
OI = {
    "black": "#000000",
    "orange": "#E69F00",
    "skyblue": "#56B4E9",
    "green": "#009E73",
    "yellow": "#F0E442",
    "blue": "#0072B2",
    "vermillion": "#D55E00",
    "purple": "#CC79A7",
    "grey": "#999999",
}

# Analysis groups used by every figure and table, keyed by the benchmark
# command recorded in the release-2 manifest.
GROUPS = ["DC", "AC", "Transient", "Noise"]
GROUP_STYLE = {
    "DC": dict(color=OI["blue"], marker="o"),
    "AC": dict(color=OI["orange"], marker="s"),
    "Transient": dict(color=OI["green"], marker="^"),
    "Noise": dict(color=OI["purple"], marker="D"),
}

COLUMN_WIDTH_IN = 3.5
BOOTSTRAP_RESAMPLES = 10000
BOOTSTRAP_SEED = 20261015


def rel(path):
    path = Path(path).resolve()
    try:
        return str(path.relative_to(REPO))
    except ValueError:
        return str(path)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def log_input(path):
    path = Path(path)
    print(f"INPUT  {rel(path)}  bytes={path.stat().st_size}  sha256={sha256(path)}")
    return path


def log_missing(path, what):
    print(f"MISSING {rel(path)}  ({what})")


def log_output(path):
    path = Path(path)
    print(f"OUTPUT {rel(path)}  bytes={path.stat().st_size}  sha256={sha256(path)}")


# ---------------------------------------------------------------- release-2

def analysis_group(command):
    c = command.lower()
    if "noise" in c:
        return "Noise"
    if "tran" in c:
        return "Transient"
    if "ac " in c or c.startswith("ac"):
        return "AC"
    return "DC"


def analysis_label(command):
    """Short analysis description from the recorded benchmark command."""
    c = command.strip().lower()
    if c == "op":
        return "OP"
    if c.startswith("dc "):
        return "DC sweep"
    if c.startswith("op;") and "ac" in c:
        return "OP+AC"
    return c.split()[0].upper()


def load_release2():
    """Return (workloads, cases, metadata) from the release-2 evidence.

    workloads: id -> {"file", "command"} from manifest.json.
    cases: id -> summary.json case (phase medians/min/max).
    """
    manifest = json.load(open(log_input(RELEASE2 / "manifest.json")))
    summary = json.load(open(log_input(RELEASE2 / "summary.json")))
    workloads = {w["id"]: w for w in manifest["description"]["workloads"]}
    cases = {c["id"]: c for c in summary["cases"]}
    meta = summary["metadata"]
    assert manifest["complete"] and manifest["evidence_valid"], "release-2 manifest not valid"
    assert set(workloads) == set(cases) == set(meta["population"])
    return workloads, cases, meta, manifest


def load_qualification():
    rows = {}
    with open(log_input(RELEASE2 / "qualification.csv")) as f:
        for r in csv.DictReader(f):
            rows[r["id"]] = r
    return rows


def load_release2_samples():
    """Per-pair measured samples, or None if the extract is not present."""
    if not RELEASE2_SAMPLES.exists():
        log_missing(RELEASE2_SAMPLES, "per-pair release-2 timings; run extract_release2_samples.py")
        return None
    log_input(RELEASE2_SAMPLES)
    out = {}
    with gzip.open(RELEASE2_SAMPLES, "rt") as f:
        for line in f:
            r = json.loads(line)
            out.setdefault(r["id"], []).append(r)
    return out


def check_samples_against_summary(samples, cases):
    """The per-pair extract must reproduce every summary.json median exactly."""
    for cid, case in cases.items():
        pairs = samples[cid]
        for phase, block in case["phases"].items():
            for engine in ("neo", "reference"):
                vals = [p[engine][phase] for p in pairs]
                assert len(vals) == block[engine]["n"], (cid, phase, engine)
                assert statistics.median(vals) == block[engine]["median_us"], (cid, phase, engine)
                assert min(vals) == block[engine]["min_us"] and max(vals) == block[engine]["max_us"]


def bootstrap_ratio_ci(pairs, phase="total_us", level=0.95,
                       resamples=BOOTSTRAP_RESAMPLES, seed=BOOTSTRAP_SEED):
    """Paired percentile bootstrap CI for median(reference)/median(neo).

    The pairs are resampled jointly (each pair keeps its neospice and ngspice
    sample), so the interval reflects the paired design. The seed is fixed so
    the interval is reproducible.
    """
    rng = random.Random(seed)
    neo = [p["neo"][phase] for p in pairs]
    ref = [p["reference"][phase] for p in pairs]
    n = len(neo)
    stats = []
    for _ in range(resamples):
        idx = [rng.randrange(n) for _ in range(n)]
        stats.append(statistics.median(ref[i] for i in idx) /
                     statistics.median(neo[i] for i in idx))
    stats.sort()
    lo = stats[int(math.floor((1 - level) / 2 * resamples))]
    hi = stats[int(math.ceil((1 + level) / 2 * resamples)) - 1]
    return lo, hi


def geomean(values):
    return statistics.geometric_mean(values)


# ---------------------------------------------------------------- plotting

def setup_matplotlib():
    os.environ.setdefault("SOURCE_DATE_EPOCH", "0")
    import matplotlib
    matplotlib.use("pdf")
    import matplotlib.pyplot as plt
    matplotlib.rcParams.update({
        "pdf.fonttype": 42,
        "ps.fonttype": 42,
        "font.family": "serif",
        "font.serif": ["Liberation Serif", "Nimbus Roman", "Times New Roman", "DejaVu Serif"],
        "mathtext.fontset": "stix",
        "font.size": 8,
        "axes.titlesize": 8,
        "axes.labelsize": 8,
        "xtick.labelsize": 7,
        "ytick.labelsize": 7,
        "legend.fontsize": 7,
        "axes.linewidth": 0.6,
        "xtick.major.width": 0.6,
        "ytick.major.width": 0.6,
        "xtick.minor.width": 0.4,
        "ytick.minor.width": 0.4,
        "lines.linewidth": 1.0,
        "lines.markersize": 4,
        "legend.frameon": False,
        "savefig.bbox": "tight",
        "savefig.pad_inches": 0.02,
        "hatch.linewidth": 0.5,
    })
    return plt


def watermark(fig, text):
    """Overlay a placeholder watermark; used only when input data is missing."""
    fig.text(0.5, 0.5, "DATA MISSING:\n" + text, ha="center", va="center",
             rotation=25, fontsize=11, color="#B00000", alpha=0.55,
             fontweight="bold", wrap=True, zorder=1000)
    print(f"PLACEHOLDER watermark: DATA MISSING: {text}")


def save_figure(fig, name):
    FIGURES.mkdir(parents=True, exist_ok=True)
    path = FIGURES / name
    fig.savefig(path, metadata={"CreationDate": None, "ModDate": None,
                                "Producer": None, "Creator": None})
    log_output(path)


# ---------------------------------------------------------------- tables

def tex_escape(s):
    return (str(s).replace("\\", r"\textbackslash{}").replace("_", r"\_")
            .replace("%", r"\%").replace("&", r"\&").replace("#", r"\#"))


def write_table(name, body, sources):
    """Write a LaTeX table fragment with a provenance header."""
    TABLES.mkdir(parents=True, exist_ok=True)
    path = TABLES / name
    header = [f"% Generated by paper/ieee-access/scripts/{Path(sys.argv[0]).name}; do not edit.",
              "% Inputs (repository-relative path, SHA-256):"]
    for s in sources:
        s = Path(s)
        header.append(f"%   {rel(s)}  {sha256(s)}" if s.exists() else f"%   {rel(s)}  MISSING")
    header.append(r"% Requires \usepackage{booktabs}. \tbd marks a value with no archived source;")
    header.append(r"% main.tex may define it first (for example in colour); this is the fallback.")
    header.append(r"\providecommand{\tbd}[1]{\textbf{[TBD: #1]}}")
    path.write_text("\n".join(header) + "\n" + body)
    log_output(path)


def fmt_ms(us):
    ms = us / 1000.0
    if ms >= 100:
        return f"{ms:.0f}"
    if ms >= 10:
        return f"{ms:.1f}"
    if ms >= 1:
        return f"{ms:.2f}"
    return f"{ms:.3f}"
