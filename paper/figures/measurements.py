#!/usr/bin/env python3
"""Draw Figure 1 of the paper from the recorded measurements.

Usage: measurements.py EVIDENCE_DIR OUT.pdf
EVIDENCE_DIR holds adjoint/results.json and benchmark-sparse/summary.json.
"""
import json
import pathlib
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import FixedLocator, NullLocator

BLUE, ORANGE, AQUA = "#257de0", "#f47230", "#00b894"
INK, MUTED, GRID = "#1a1a19", "#5f5e5a", "#e4e3df"

evidence, out = pathlib.Path(sys.argv[1]), sys.argv[2]
rows = json.load(open(evidence / "adjoint/results.json"))["rows"]
cases = json.load(open(evidence / "benchmark-sparse/summary.json"))["cases"]
ratios = sorted(
    c["phases"]["total_us"]["reference_over_neo"] for c in cases if c["accepted"]
)

plt.rcParams.update({
    "font.family": "sans-serif", "font.size": 8, "text.color": INK,
    "axes.edgecolor": MUTED, "axes.labelcolor": INK, "axes.linewidth": 0.6,
    "xtick.color": MUTED, "ytick.color": MUTED, "pdf.fonttype": 42,
})
fig, (a, b) = plt.subplots(1, 2, figsize=(6.6, 2.7), layout="constrained")
for ax in (a, b):
    ax.spines[["top", "right"]].set_visible(False)
    ax.grid(axis="y", color=GRID, linewidth=0.6)
    ax.set_axisbelow(True)
    ax.set_yscale("log")
    ax.yaxis.set_minor_locator(NullLocator())

x = [r["parameters"] for r in rows]
for key, label, color, marker in (
    ("ng_sens", "ngspice .sens", ORANGE, "s"),
    ("ng_fd", "ngspice, finite\ndifferences", AQUA, "^"),
    ("neo_adjoint", "neospice\nadjoint", BLUE, "o"),
):
    y = [1e3 * r["median_s"][key] for r in rows]
    a.plot(x, y, color=color, marker=marker, markersize=4.5, linewidth=1.5)
    a.annotate(label, (x[-1], y[-1]), xytext=(7, 0), textcoords="offset points",
               va="center", fontsize=7.5,
               bbox={"facecolor": "white", "edgecolor": "none", "pad": 1.5})
a.set_xscale("log")
a.set_xlim(0.8, 1100)
a.xaxis.set_major_locator(FixedLocator(x))
a.xaxis.set_minor_locator(NullLocator())
a.set_xticklabels([str(v) for v in x])
a.set_yticks([0.01, 0.1, 1, 10, 100], ["0.01", "0.1", "1", "10", "100"])
a.set_xlabel("Component values")
a.set_title("(a) Time for all AC derivatives (ms)", loc="left", fontsize=8.5)

b.axhline(1, color=MUTED, linewidth=0.8)
b.plot(range(1, len(ratios) + 1), ratios, linestyle="none", marker="o",
       markersize=4.5, color=BLUE)
b.annotate("equal speed", (len(ratios), 1), xytext=(0, -9),
           textcoords="offset points", ha="right", color=MUTED, fontsize=7.5)
b.set_ylim(0.7, max(ratios) * 1.25)
b.set_yticks([1, 2, 5, 10, 20], ["1", "2", "5", "10", "20"])
b.set_xticks([])
b.spines["bottom"].set_visible(False)
b.set_xlabel(f"{len(ratios)} benchmark circuits, in order of speedup")
b.set_title("(b) Speedup over ngspice, single runs", loc="left", fontsize=8.5)
fig.savefig(out, metadata={"CreationDate": None})
