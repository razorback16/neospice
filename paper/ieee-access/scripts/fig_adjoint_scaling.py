#!/usr/bin/env python3
"""figures/fig_adjoint_scaling.pdf: AC gradient cost against parameter count.

Primary source (preferred when present):
  docs/evidence/ieee-access/2026-11-03-adjoint-scaling/results-pcore3.json
  written by docs/evidence/ieee-access/scripts/adjoint_scaling.py at 3fd9ca3
  (development measurement on a contended machine, both engines in-process,
  pinned to P-core 3, 1 warmup + 31 repetitions, alternating method order).
  Task: complex dv(out)/dp for every L and C of an order-N Butterworth
  ladder at 21 frequencies. Plotted: median, with the interquartile range of
  the 31 raw samples as bars, for
    * ngspice 47 `.sens ac` (computes every instance/model parameter),
    * ngspice 47 in-session forward differences (alter + ac per element),
    * neospice in-session forward differences (update_param + re_solve_ac),
    * neospice adjoint, with and without the netlist load/parse.

Fallback source (only if the archive above is missing):
  examples/filter_design/results.json (commit 906930c, CLI ngspice with the
  start/parse baseline subtracted). The two methods differ, so the script
  never mixes them in one figure (see the archive README).

Pass a results JSON path as the first argument to override, and
`--out NAME.pdf` to write a differently named figure (make_all.sh uses this
to also draw the 906930c example data as fig_adjoint_scaling_906930c.pdf).
"""
import json
import statistics
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402

PRIMARY = common.IEEE_EVIDENCE / "2026-11-03-adjoint-scaling/results-pcore3.json"
FALLBACK = common.REPO / "examples/filter_design/results.json"

SERIES = [
    # key, label, style
    ("ng_sens", "ngspice 47 .sens (ac)",
     dict(color=common.OI["vermillion"], marker="s", ls="-", mfc=common.OI["vermillion"])),
    ("ng_fd", "ngspice 47 finite differences",
     dict(color=common.OI["orange"], marker="^", ls=(0, (4, 1.5)), mfc="white")),
    ("neo_fd", "neospice finite differences",
     dict(color=common.OI["skyblue"], marker="D", ls=(0, (1.5, 1.2)), mfc="white")),
    ("neo_load_adjoint", "neospice load + adjoint",
     dict(color=common.OI["blue"], marker="o", ls=(0, (3, 1, 1, 1)), mfc="white")),
    ("neo_adjoint", "neospice adjoint",
     dict(color=common.OI["blue"], marker="o", ls="-", mfc=common.OI["blue"])),
]


def quartiles(xs):
    q = statistics.quantiles(xs, n=4, method="inclusive")
    return q[0], q[2]


def load_primary(path):
    data = json.load(open(path))
    rows = sorted(data["rows"], key=lambda r: r["parameters"])
    out = {"params": [r["parameters"] for r in rows], "series": {}, "note": "primary"}
    for key, _, _ in SERIES:
        med = [r["median_s"][key] * 1e3 for r in rows]
        for r in rows:
            assert abs(statistics.median(r["raw_s"][key]) - r["median_s"][key]) < 1e-15
        iqr = [tuple(v * 1e3 for v in quartiles(r["raw_s"][key])) for r in rows]
        out["series"][key] = (med, iqr)
    print(f"reps={data['reps']} frequencies={data['frequencies']} affinity={data['affinity']} "
          f"ngspice={data['ngspice_version_banner']}")
    print("params  " + "  ".join(f"{k:>16s}" for k, _, _ in SERIES) + "   sens/adj  ngfd/adj  sens/(load+adj)")
    for i, p in enumerate(out["params"]):
        s = out["series"]
        print(f"{p:6d}  " + "  ".join(f"{s[k][0][i]:16.4f}" for k, _, _ in SERIES) +
              f"   {s['ng_sens'][0][i] / s['neo_adjoint'][0][i]:8.0f}  "
              f"{s['ng_fd'][0][i] / s['neo_adjoint'][0][i]:8.0f}  "
              f"{s['ng_sens'][0][i] / s['neo_load_adjoint'][0][i]:8.0f}")
    return out


def load_fallback(path):
    data = json.load(open(path))
    rows = sorted(data["A_gradient_scaling"], key=lambda r: r["parameters"])
    base = [r["ngspice_startup_parse_s"] for r in rows]
    s = {
        "ng_sens": ([(r["ngspice_sens_s"] - b) * 1e3 for r, b in zip(rows, base)], None),
        "ng_fd": ([(r["ngspice_fd_alter_s"] - b) * 1e3 for r, b in zip(rows, base)], None),
        "neo_load_adjoint": ([r["neospice_adjoint_s"] * 1e3 for r in rows], None),
    }
    return {"params": [r["parameters"] for r in rows], "series": s, "note": "fallback"}


def main():
    args = sys.argv[1:]
    out = "fig_adjoint_scaling.pdf"
    if "--out" in args:
        i = args.index("--out")
        out = args[i + 1]
        del args[i:i + 2]
    src = Path(args[0]) if args else (PRIMARY if PRIMARY.exists() else FALLBACK)
    plt = common.setup_matplotlib()
    fig, ax = plt.subplots(figsize=(common.COLUMN_WIDTH_IN, 2.7))
    if not src.exists():
        common.log_missing(src, "adjoint scaling results")
        ax.set_xscale("log"); ax.set_yscale("log")
        ax.set_xlabel("Parameters"); ax.set_ylabel("Gradient time (ms)")
        common.watermark(fig, "adjoint scaling sweep\n(docs/evidence/ieee-access/scripts/adjoint_scaling.py)")
        common.save_figure(fig, out)
        return
    common.log_input(src)
    d = load_primary(src) if "rows" in json.load(open(src)) else load_fallback(src)
    if d["note"] == "fallback":
        print("NOTE: using the examples/filter_design fallback (906930c, CLI method)")
    p = d["params"]
    for key, label, st in SERIES:
        if key not in d["series"]:
            continue
        med, iqr = d["series"][key]
        st = dict(st)
        mfc = st.pop("mfc")
        if iqr:
            ax.errorbar(p, med, yerr=[[m - lo for m, (lo, hi) in zip(med, iqr)],
                                      [hi - m for m, (lo, hi) in zip(med, iqr)]],
                        fmt="none", ecolor=st["color"], elinewidth=0.6, capsize=1.5, capthick=0.6)
        ax.plot(p, med, label=label, mfc=mfc, mec=st["color"], mew=0.8, ms=3.6, lw=0.9, **st)
    s = d["series"]
    adj_key = "neo_adjoint" if "neo_adjoint" in s else "neo_load_adjoint"
    ax.annotate(f"{s['ng_sens'][0][-1] / s[adj_key][0][-1]:.0f}$\\times$",
                xy=(p[-1], s["ng_sens"][0][-1]), xytext=(4, 0), textcoords="offset points",
                va="center", fontsize=6.5, color=common.OI["vermillion"])
    ax.annotate(f"{s['ng_fd'][0][-1] / s[adj_key][0][-1]:.0f}$\\times$",
                xy=(p[-1], s["ng_fd"][0][-1]), xytext=(4, -1), textcoords="offset points",
                va="center", fontsize=6.5, color="#9a6a00")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xticks(p)
    ax.set_xticklabels([str(v) for v in p])
    ax.minorticks_off()
    ax.set_xlim(p[0] / 1.3, p[-1] * 1.9)
    ax.set_xlabel("Parameters (L and C values of the ladder; 21 frequencies)")
    ax.set_ylabel("Gradient time (ms)")
    ax.grid(which="major", color="#e5e5e5", lw=0.4)
    ax.set_axisbelow(True)
    ax.legend(loc="upper left", handlelength=2.6, labelspacing=0.25, fontsize=6.3)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    common.save_figure(fig, out)


if __name__ == "__main__":
    main()
