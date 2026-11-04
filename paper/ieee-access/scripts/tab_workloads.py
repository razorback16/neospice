#!/usr/bin/env python3
"""tables/tab_workloads.tex: the 34 release-2 workloads.

Columns and sources:
  * Workload, analysis, circuit: release-2 manifest.json (`file`, `command`);
  * Unknowns: MNA unknowns counted from the checked-in netlist by the rule
    below. Only flat netlists are counted (no .include, .subckt or X). The
    THS4131/OPA1632 macromodel rows are \\tbd: counting them needs the
    expanded circuit from the simulator, which this script does not run.
    Rule: distinct non-ground nodes + one branch per V and L element + one
    internal node per diode whose model sets RS > 0 (as both ngspice 47 and
    neospice add a series-resistance node);
  * neospice / ngspice ms: median total time over 30 measured pairs
    (summary.json);
  * Speedup and 95 % CI: ratio of medians and its paired percentile
    bootstrap interval from scripts/data/release2-timings.jsonl.gz (same
    computation as fig_speedup.py);
  * Max. err.: maximum normalized error over all compared pairs
    (qualification.csv); acceptance needs it below the 1e-3 relative
    tolerance of docs/benchmark-methods.md.
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402

GROUND = {"0", "gnd"}


def count_unknowns(path):
    """MNA unknowns of a flat netlist, or None when the rule does not apply."""
    lines = path.read_text().splitlines()[1:]  # first line is the title
    merged = []
    for ln in lines:
        s = ln.strip()
        if not s or s.startswith("*"):
            continue
        if s.startswith("+") and merged:
            merged[-1] += " " + s[1:]
        else:
            merged.append(s)
    nodes, branches, diodes, models = set(), 0, [], {}
    for s in merged:
        tok = s.split()
        head = tok[0].lower()
        if head.startswith("."):
            if head in (".include", ".lib", ".subckt"):
                return None
            if head == ".model":
                params = dict(re.findall(r"(\w+)\s*=\s*([^\s()]+)", s))
                models[tok[1].lower()] = {k.lower(): v for k, v in params.items()}
            continue
        kind = head[0]
        if kind not in "rclvid":
            return None  # dependent sources, subcircuits, devices: out of scope
        nodes.update(t.lower() for t in tok[1:3])
        if kind in "vl":
            branches += 1
        if kind == "d":
            diodes.append(tok[3].lower())
    internal = 0
    for m in diodes:
        rs = models.get(m, {}).get("rs", "0")
        if float(rs) != 0.0:
            internal += 1
    return len(nodes - GROUND) + branches + internal


def circuit_label(file):
    stem = Path(file).stem
    m = re.match(r"(mesh|rc_grid|diode_rc_grid)_(\d+)$", stem)
    if m:
        n = m.group(2)
        kind = {"mesh": "R mesh", "rc_grid": "RC grid", "diode_rc_grid": "diode-RC grid"}[m.group(1)]
        return f"${n}\\times{n}$ {kind}"
    m = re.match(r"diode_ladder_(\d+)$", stem)
    if m:
        return f"{int(m.group(1)):,}-stage diode ladder"
    return {
        "ths4131_diff_amp": "THS4131 macromodel",
        "opa1632_test": "OPA1632 macromodel",
        "resistor_divider": "R divider",
        "resistor_divider_noise": "R divider",
        "rc_ac": "RC low-pass",
        "rc_lowpass": "RC low-pass",
        "rlc_series": "series RLC",
        "pulse_defaults": "R + pulse source",
    }.get(stem, common.tex_escape(stem))


def fmt_err(x):
    x = float(x)
    if x == 0:
        return "0"
    mant, exp = f"{x:.1e}".split("e")
    return f"${mant}\\times10^{{{int(exp)}}}$"


def main():
    workloads, cases, meta, manifest = common.load_release2()
    qual = common.load_qualification()
    samples = common.load_release2_samples()
    if samples is not None:
        common.check_samples_against_summary(samples, cases)
    root = Path(manifest["description"]["circuits_root"])
    if not root.exists():
        root = common.REPO / "tests/circuits"
    rows = []
    for cid in meta["population"]:
        w = workloads[cid]
        total = cases[cid]["phases"]["total_us"]
        ratio = total["reference"]["median_us"] / total["neo"]["median_us"]
        ci = common.bootstrap_ratio_ci(samples[cid]) if samples else None
        circuit = (common.REPO / "tests/circuits" / w["file"])
        unknowns = count_unknowns(circuit)
        q = qual[cid]
        assert q["accepted"] == "True"
        rows.append(dict(id=cid, group=common.analysis_group(w["command"]),
                         analysis=common.analysis_label(w["command"]),
                         circuit=circuit_label(w["file"]), unknowns=unknowns,
                         neo=total["neo"]["median_us"], ref=total["reference"]["median_us"],
                         ratio=ratio, ci=ci, err=q["max_normalized_error"], file=circuit))
    gm = common.geomean([r["ratio"] for r in rows])
    print(f"geomean = {gm:.8f}")
    for r in rows:
        print(f"{r['id']:24s} unknowns={r['unknowns']}")

    order = {g: i for i, g in enumerate(common.GROUPS)}
    rows.sort(key=lambda r: (order[r["group"]], meta["population"].index(r["id"])))
    lines = [
        r"\begin{table*}[!t]",
        r"\centering",
        r"\caption{Release benchmark workloads (revision \texttt{368e4eb}; ngspice~47, default Sparse, one thread; "
        r"30 measured pairs per workload). Times are median total time (load + analysis + cleanup). "
        r"Speedup is the ngspice median over the neospice median; the interval is a 95\,\% paired "
        r"bootstrap interval. Unknowns are counted from the flat netlist "
        r"(nodes + voltage-source and inductor branches + diode series-resistance nodes). "
        r"Max.\ err.\ is the largest normalized error over all compared pairs.}",
        r"\label{tab:workloads}",
        r"\footnotesize",
        r"\setlength{\tabcolsep}{4pt}",
        r"\begin{tabular}{@{}lllrrrrl@{}}",
        r"\toprule",
        r"Workload & Analysis & Circuit & Unknowns & neospice (ms) & ngspice (ms) & Speedup [95\,\% CI] & Max.\ err. \\",
        r"\midrule",
    ]
    prev = None
    for r in rows:
        if prev is not None and r["group"] != prev:
            lines.append(r"\addlinespace")
        prev = r["group"]
        unk = f"{r['unknowns']:,}" if r["unknowns"] is not None else r"\tbd{expanded size}"
        ci = (f"{r['ratio']:.2f} [{r['ci'][0]:.2f}, {r['ci'][1]:.2f}]" if r["ci"]
              else f"{r['ratio']:.2f} [\\tbd{{per-pair data}}]")
        lines.append(f"\\texttt{{{common.tex_escape(r['id'])}}} & {r['analysis']} & {r['circuit']} & {unk} & "
                     f"{common.fmt_ms(r['neo'])} & {common.fmt_ms(r['ref'])} & {ci} & {fmt_err(r['err'])} \\\\")
    lines += [
        r"\midrule",
        f"\\multicolumn{{6}}{{@{{}}l}}{{Geometric mean over {len(rows)} workloads (equal weight)}} & "
        f"{gm:.2f} & \\\\",
        r"\bottomrule",
        r"\end{tabular}",
        r"\end{table*}",
        "",
    ]
    sources = [common.RELEASE2 / "manifest.json", common.RELEASE2 / "summary.json",
               common.RELEASE2 / "qualification.csv", common.RELEASE2_SAMPLES]
    sources += sorted({r["file"] for r in rows if r["unknowns"] is not None})
    for s in sources[4:]:
        common.log_input(s)
    common.write_table("tab_workloads.tex", "\n".join(lines), sources)


if __name__ == "__main__":
    main()
