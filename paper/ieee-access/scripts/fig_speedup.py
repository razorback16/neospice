#!/usr/bin/env python3
"""figures/fig_speedup.pdf: per-workload speedup of neospice over ngspice 47.

Source: the release-2 benchmark (revision 368e4eb, ngspice 47 default Sparse,
one simulator thread, 30 measured pairs per workload, all 34 qualified).

  * point: ratio of medians, median(ngspice total) / median(neospice total),
    from summary.json (identical to timings.csv `reference_over_neo`);
  * bar: 95 % paired percentile-bootstrap interval of that ratio from the
    30 measured pairs (scripts/data/release2-timings.jsonl.gz, extracted from
    the hash-pinned raw log by extract_release2_samples.py);
  * vertical line: the equally weighted geometric mean over the 34 ratios.

If the per-pair extract is missing, the medians are still drawn and the
figure carries a DATA MISSING watermark for the intervals.
"""
import csv
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402


def compute():
    workloads, cases, meta, _ = common.load_release2()
    samples = common.load_release2_samples()
    if samples is not None:
        common.check_samples_against_summary(samples, cases)
    rows = []
    for cid in meta["population"]:
        total = cases[cid]["phases"]["total_us"]
        ratio = total["reference"]["median_us"] / total["neo"]["median_us"]
        assert abs(ratio - total["reference_over_neo"]) < 1e-12
        lo, hi = common.bootstrap_ratio_ci(samples[cid]) if samples else (None, None)
        rows.append(dict(id=cid, command=workloads[cid]["command"],
                         group=common.analysis_group(workloads[cid]["command"]),
                         ratio=ratio, lo=lo, hi=hi,
                         neo_us=total["neo"]["median_us"], ref_us=total["reference"]["median_us"]))
    return rows, samples is not None


def main():
    rows, have_ci = compute()
    gm = common.geomean([r["ratio"] for r in rows])
    print(f"geomean(ngspice/neospice total) over {len(rows)} workloads = {gm:.8f}")
    print(f"wins (ratio > 1): {sum(r['ratio'] > 1 for r in rows)} of {len(rows)}")
    if have_ci:
        print(f"intervals excluding 1: {sum(r['lo'] > 1 for r in rows)} of {len(rows)}")

    # Sidecar CSV with the plotted numbers, for the text and for review.
    side = common.FIGURES / "fig_speedup_data.csv"
    common.FIGURES.mkdir(parents=True, exist_ok=True)
    with open(side, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["id", "group", "neo_median_us", "ngspice_median_us", "ratio", "ci95_lo", "ci95_hi"])
        for r in rows:
            w.writerow([r["id"], r["group"], r["neo_us"], r["ref_us"], f"{r['ratio']:.6f}",
                        "" if r["lo"] is None else f"{r['lo']:.6f}",
                        "" if r["hi"] is None else f"{r['hi']:.6f}"])
    common.log_output(side)

    plt = common.setup_matplotlib()
    from matplotlib.ticker import FixedLocator, FixedFormatter, NullFormatter
    rows.sort(key=lambda r: r["ratio"])
    n = len(rows)
    fig, ax = plt.subplots(figsize=(common.COLUMN_WIDTH_IN, 4.9))
    for i, r in enumerate(rows):
        st = common.GROUP_STYLE[r["group"]]
        if have_ci:
            ax.plot([r["lo"], r["hi"]], [i, i], color=st["color"], lw=1.1,
                    solid_capstyle="butt", zorder=2)
        ax.plot(r["ratio"], i, linestyle="none", marker=st["marker"], ms=3.6,
                mfc=st["color"], mec="black", mew=0.4, zorder=3)
    ax.axvline(1.0, color="black", lw=0.6, zorder=1)
    ax.axvline(gm, color=common.OI["vermillion"], lw=0.9, ls=(0, (4, 2)), zorder=1)
    ax.text(gm * 1.04, n - 0.3, f"geometric mean {gm:.2f}$\\times$", color=common.OI["vermillion"],
            fontsize=7, va="top", ha="left")
    ax.set_xscale("log")
    ax.set_xlim(0.8, 20)
    ticks = [1, 2, 5, 10, 20]
    ax.xaxis.set_major_locator(FixedLocator(ticks))
    ax.xaxis.set_major_formatter(FixedFormatter([f"{t}$\\times$" for t in ticks]))
    ax.xaxis.set_minor_formatter(NullFormatter())
    ax.set_yticks(range(n))
    ax.set_yticklabels([r["id"] for r in rows],
                       fontsize=5.6, family="monospace")
    ax.set_ylim(-0.7, n - 0.3)
    ax.tick_params(axis="y", length=0, pad=2)
    ax.grid(axis="x", which="both", color="#dddddd", lw=0.4, zorder=0)
    ax.set_axisbelow(True)
    ax.set_xlabel("Speedup: ngspice 47 median / neospice median (total time)")
    for side_name in ("top", "right"):
        ax.spines[side_name].set_visible(False)
    handles = [plt.Line2D([], [], linestyle="none", marker=common.GROUP_STYLE[g]["marker"],
                          mfc=common.GROUP_STYLE[g]["color"], mec="black", mew=0.4, ms=3.6, label=g)
               for g in common.GROUPS]
    if have_ci:
        handles.append(plt.Line2D([], [], color="#555555", lw=1.1, label="95% CI (paired bootstrap)"))
    ax.legend(handles=handles, loc="lower right", handletextpad=0.3, borderaxespad=0.2,
              labelspacing=0.3, fontsize=6.5)
    if not have_ci:
        common.watermark(fig, "per-pair samples for CIs\n(run extract_release2_samples.py)")
    common.save_figure(fig, "fig_speedup.pdf")


if __name__ == "__main__":
    main()
