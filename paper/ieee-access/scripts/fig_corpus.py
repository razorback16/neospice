#!/usr/bin/env python3
"""figures/fig_corpus.pdf: KiCad corpus outcomes against ngspice 47.

(a) Outcome shares for the in-scope fixtures: 32,677 primary and 30,220
    isolated-driven fixtures (62,897 fixture runs). The 2,231 cases that use
    PSpice digital primitives are out of scope and excluded (2,231 fixtures in
    each variant); the title states the count. The two
    populations are drawn separately and never pooled, as
    docs/kicad-experiment.md requires. Matches where both engines return a
    trivial (near-zero) solution are shown separately, using the run's own
    `both_trivial_matches` metric.
(b) The 866 in-scope primary mismatches split by the triage classes of
    docs/evidence/joss/2026-09-11-checkpoint36-triage.md.

Inputs and checks are described in corpus_data.py.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402
import corpus_data as cd  # noqa: E402

STYLE = {
    "MATCH": dict(color=common.OI["blue"], hatch=""),
    "MATCH_NONTRIVIAL": dict(color=common.OI["blue"], hatch=""),
    "MATCH_TRIVIAL": dict(color="#9ecae1", hatch="////"),
    "MISMATCH": dict(color=common.OI["vermillion"], hatch=""),
    "NEO_ONLY": dict(color=common.OI["green"], hatch="...."),
    "NEO_TRIVIAL": dict(color="#b8e3d3", hatch="\\\\\\\\"),
    "NG_ONLY": dict(color=common.OI["orange"], hatch="xxxx"),
    "BOTH_FAIL": dict(color="#cccccc", hatch=""),
}
CLASS_STYLE = [
    dict(color="#cccccc", hatch=""),
    dict(color=common.OI["purple"], hatch="////"),
    dict(color=common.OI["vermillion"], hatch=""),
    dict(color=common.OI["yellow"], hatch="...."),
]
LABEL_BOX = dict(boxstyle="round,pad=0.12", facecolor="white", edgecolor="none", alpha=0.9)


def stacked(ax, y, parts, styles, label_min=7.0, fmt=None):
    total = sum(c for _, c in parts)
    left = 0.0
    for (key, c), st in zip(parts, styles):
        if not c:
            continue
        w = 100.0 * c / total
        ax.barh(y, w, left=left, height=0.6, color=st["color"], hatch=st["hatch"],
                edgecolor="black", linewidth=0.4)
        if w >= label_min:
            ax.text(left + w / 2, y, fmt(key, c, w) if fmt else f"{w:.1f}%", ha="center",
                    va="center", fontsize=5.8, bbox=LABEL_BOX)
        left += w


def main():
    # Default: checkpoint 36 (full ledger + triage). `--run 2026-10-28` draws
    # the newer summary-only run into fig_corpus_2026-10-28.pdf instead.
    alt = "--run" in sys.argv and sys.argv[sys.argv.index("--run") + 1] == "2026-10-28"
    d = cd.load("2026-10-28" if alt else "checkpoint36")
    disp, order = d["display"], d["display_order"]
    for v in cd.VARIANTS:
        tot = sum(disp[v].values())
        print(v, tot, {s: disp[v].get(s, 0) for s in order})
    if alt:
        return draw_alt(d)
    classes = cd.triage_classes(d["counts"]["primary"]["MISMATCH"])
    print("primary mismatch classes:", [(c["cls"], c["count"]) for c in classes])

    plt = common.setup_matplotlib()
    from matplotlib.patches import Patch
    fig = plt.figure(figsize=(common.COLUMN_WIDTH_IN, 3.05))
    ax = fig.add_axes([0.25, 0.62, 0.72, 0.29])
    bx = fig.add_axes([0.25, 0.13, 0.72, 0.105])

    ys = {"primary": 1, "isolated_driven": 0}
    for v in cd.VARIANTS:
        stacked(ax, ys[v], [(s, disp[v].get(s, 0)) for s in cd.DISPLAY], [STYLE[s] for s in cd.DISPLAY])
    ax.set_yticks([ys[v] for v in cd.VARIANTS])
    ax.set_yticklabels([f"{cd.VARIANT_LABEL[v]}\n($n$ = {sum(disp[v].values()):,})" for v in cd.VARIANTS],
                       fontsize=6.8)
    ax.set_ylim(-0.45, 1.45)
    ax.set_xlim(0, 100)
    ax.set_xlabel("Share of fixture runs (%)", labelpad=1)
    ax.set_title(f"(a) Outcomes: {d['n_cases']:,} in-scope cases, {d['n_fixtures']:,} fixture runs\n"
                 f"({d['excluded_cases']:,} cases with PSpice digital primitives out of scope)",
                 loc="left", fontsize=7.5, x=-0.30)
    handles = [Patch(facecolor=STYLE[s]["color"], hatch=STYLE[s]["hatch"], edgecolor="black",
                     linewidth=0.4, label=cd.STATUS_LABEL[s]) for s in cd.DISPLAY]
    fig.legend(handles=handles, ncol=2, loc="center", bbox_to_anchor=(0.55, 0.385),
               columnspacing=1.0, handlelength=1.5, handletextpad=0.4, labelspacing=0.25,
               fontsize=6.3)

    stacked(bx, 0, [(c["cls"], c["count"]) for c in classes], CLASS_STYLE, label_min=4.0,
            fmt=lambda k, c, w: f"{c}")
    tot = sum(c["count"] for c in classes)
    bx.set_xlim(0, 100)
    bx.set_ylim(-0.4, 0.4)
    bx.set_yticks([0])
    bx.set_yticklabels([f"Primary\nmismatches"], fontsize=6.8)
    bx.set_xticks([])
    bx.set_title(f"(b) In-scope primary mismatches by triage class ($n$ = {tot:,})", loc="left",
                 fontsize=7.5, x=-0.30)
    # Class names under the bar, centred on each segment; a segment too narrow
    # for its name gets the name on a second line, right-aligned.
    left = 0.0
    for c in classes:
        w = 100.0 * c["count"] / tot
        name = c["cls"]
        if w >= 12:
            bx.text(left + w / 2, -0.42, name, ha="center", va="top", fontsize=5.8)
        else:
            bx.text(min(left + w, 100), -0.78, name, ha="right", va="top", fontsize=5.8)
        left += w
    for a in (ax, bx):
        a.spines["top"].set_visible(False)
        a.spines["right"].set_visible(False)
    bx.spines["bottom"].set_visible(False)
    common.save_figure(fig, "fig_corpus.pdf")


def draw_alt(d):
    disp, order = d["display"], d["display_order"]
    plt = common.setup_matplotlib()
    from matplotlib.patches import Patch
    fig = plt.figure(figsize=(common.COLUMN_WIDTH_IN, 1.95))
    ax = fig.add_axes([0.25, 0.47, 0.72, 0.42])
    ys = {"primary": 1, "isolated_driven": 0}
    for v in cd.VARIANTS:
        stacked(ax, ys[v], [(s, disp[v].get(s, 0)) for s in order], [STYLE[s] for s in order])
    ax.set_yticks([ys[v] for v in cd.VARIANTS])
    ax.set_yticklabels([f"{cd.VARIANT_LABEL[v]}\n($n$ = {sum(disp[v].values()):,})" for v in cd.VARIANTS],
                       fontsize=6.8)
    ax.set_ylim(-0.45, 1.45)
    ax.set_xlim(0, 100)
    ax.set_xlabel("Share of fixture runs (%)", labelpad=1)
    ax.set_title(f"Outcomes: {d['n_cases']:,} in-scope cases, {d['n_fixtures']:,} fixture runs\n"
                 f"({d['excluded_cases']:,} cases with PSpice digital primitives out of scope)",
                 loc="left", fontsize=7.5, x=-0.30)
    handles = [Patch(facecolor=STYLE[s]["color"], hatch=STYLE[s]["hatch"], edgecolor="black",
                     linewidth=0.4, label=cd.STATUS_LABEL[s]) for s in order]
    fig.legend(handles=handles, ncol=3, loc="center", bbox_to_anchor=(0.55, 0.12),
               columnspacing=0.8, handlelength=1.5, handletextpad=0.4, labelspacing=0.25, fontsize=6.0)
    ax.spines["top"].set_visible(False)
    ax.spines["right"].set_visible(False)
    common.save_figure(fig, "fig_corpus_2026-10-28.pdf")


if __name__ == "__main__":
    main()
