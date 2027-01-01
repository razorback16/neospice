#!/usr/bin/env python3
"""Draw the measured figures of the paper from the version 0.3.1 evidence.

  figures/fig_speedup_ratio.pdf  ratio of median run times, by kind of circuit
  figures/fig_gradient_time.pdf time of all AC gradients against parameter count

Input: docs/evidence/ieee-access/2026-12-31-v0.3.1/. No simulator is run.
"""
import json
import statistics
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402

EV = common.REPO / "docs/evidence/ieee-access/2026-12-31-v0.3.1"
CLASSES = ["Small circuits", "Linear grids", "Diode circuits", "Amplifier macromodels", "BSIM transistor circuits"]


def circuit_class(cid):
    if "bsim" in cid:
        return CLASSES[4]
    if "ths4131" in cid or "opa1632" in cid:
        return CLASSES[3]
    if "diode" in cid:
        return CLASSES[2]
    if "mesh" in cid or "rc_grid" in cid:
        return CLASSES[1]
    return CLASSES[0]


def ratios(solver):
    cases = json.load(open(common.log_input(EV / f"benchmark-{solver}/summary.json")))["cases"]
    return {c["id"]: c["phases"]["total_us"]["reference_over_neo"] for c in cases if c["accepted"]}


def speedup(plt):
    from matplotlib.ticker import FixedFormatter, FixedLocator, NullLocator
    default, klu = ratios("sparse"), ratios("klu")
    fig, ax = plt.subplots(figsize=(common.COLUMN_WIDTH_IN, 2.75))
    style = dict(ls="none", marker="o", ms=4.0, mew=0.8)
    for k, name in enumerate(CLASSES):
        y = len(CLASSES) - 1 - k
        for data, dy, color, fill in ((default, 0.17, common.OI["blue"], common.OI["blue"]),
                                      (klu, -0.17, common.OI["vermillion"], "white")):
            xs = sorted(v for c, v in data.items() if circuit_class(c) == name)
            ax.plot(xs, [y + dy] * len(xs), mec=color, mfc=fill, alpha=0.85, **style)
            gm = common.geomean(xs)
            ax.plot([gm, gm], [y + dy - 0.15, y + dy + 0.15], color="black", lw=1.3, zorder=4)
            print(f"{name:26s} n={len(xs):2d} geomean={gm:.3f} min={xs[0]:.3f} max={xs[-1]:.3f}")
        if k:
            ax.axhline(y + 0.5, color="#dddddd", lw=0.5, zorder=0)
    print(f"all: default {common.geomean(default.values()):.4f}, klu {common.geomean(klu.values()):.4f}")
    ax.axvline(1, color="black", lw=0.7, zorder=1)
    ax.set_xscale("log")
    ax.set_xlim(0.4, 35)
    ticks = [0.5, 1, 2, 5, 10, 20]
    ax.xaxis.set_major_locator(FixedLocator(ticks))
    ax.xaxis.set_major_formatter(FixedFormatter([f"{t:g}" for t in ticks]))
    ax.xaxis.set_minor_locator(NullLocator())
    ax.set_yticks(range(len(CLASSES)))
    ax.set_yticklabels([c.replace(" ", "\n", 1) for c in reversed(CLASSES)])
    ax.tick_params(axis="y", length=0)
    ax.set_ylim(-0.5, len(CLASSES) - 0.5)
    ax.set_xlabel("ngspice time / neospice time")
    handles = [plt.Line2D([], [], mec=common.OI["blue"], mfc=common.OI["blue"], label="default solver", **style),
               plt.Line2D([], [], mec=common.OI["vermillion"], mfc="white", label="KLU option", **style),
               plt.Line2D([], [], color="black", lw=1.3, label="geometric mean")]
    ax.legend(handles=handles, loc="lower center", bbox_to_anchor=(0.36, 1.0), ncol=3, frameon=False,
              fontsize=6.8, handletextpad=0.3, columnspacing=1.0)
    for s in ("top", "right", "left"):
        ax.spines[s].set_visible(False)
    common.save_figure(fig, "fig_speedup_ratio.pdf")


def gradients(plt):
    rows = json.load(open(common.log_input(EV / "adjoint/results.json")))["rows"]
    fig, ax = plt.subplots(figsize=(common.COLUMN_WIDTH_IN, 2.3))
    x = [r["parameters"] for r in rows]
    for key, label, color, marker in (
            ("ng_sens", "ngspice .sens", common.OI["vermillion"], "s"),
            ("ng_fd", "ngspice, finite\ndifferences", common.OI["orange"], "^"),
            ("neo_adjoint", "neospice\nadjoint", common.OI["blue"], "o")):
        y = [1e3 * statistics.median(r["raw_s"][key]) for r in rows]
        ax.plot(x, y, color=color, marker=marker, ms=3.8, lw=1.1)
        ax.annotate(label, (x[-1], y[-1]), xytext=(6, 0), textcoords="offset points", va="center",
                    fontsize=7, color=color if key != "ng_fd" else "#8a5f00")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xlim(0.8, 1100)
    ax.set_xticks(x)
    ax.set_xticklabels([str(v) for v in x])
    ax.set_yticks([0.01, 0.1, 1, 10, 100])
    ax.set_yticklabels(["0.01", "0.1", "1", "10", "100"])
    ax.minorticks_off()
    ax.grid(axis="y", color="#e5e5e5", lw=0.4)
    ax.set_axisbelow(True)
    ax.set_xlabel("Component values in the filter")
    ax.set_ylabel("Time for all derivatives (ms)")
    for s in ("top", "right"):
        ax.spines[s].set_visible(False)
    common.save_figure(fig, "fig_gradient_time.pdf")


if __name__ == "__main__":
    plt = common.setup_matplotlib()
    speedup(plt)
    gradients(plt)
