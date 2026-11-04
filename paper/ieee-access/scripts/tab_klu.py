#!/usr/bin/env python3
"""tables/tab_klu.tex: neospice against ngspice 47 with `option klu`.

Source: docs/evidence/ieee-access/2026-11-03-klu-comparison/ (archived
development run of 2026-10-26; neospice source identical to the release
revision 368e4eb, built at b394d70; 10 measured pairs and 2 warmups per
workload; contended machine). Two back-to-back runs with the same binary:
`klu` (ngspice `option klu`) and `sparse` (ngspice default, a same-binary
control for the release figure).

Per workload: median total time of neospice and of ngspice under each
solver, and the ratio ngspice/neospice. A workload rejected by the harness
(any pair failing the numerical checks, or ngspice refusing the analysis) has
no timing; the reason comes from the archive README, and the script checks
that the README states it.

If the archive is missing, the table is emitted with \\tbd{} cells.
"""
import csv
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402

ARCHIVE = common.IEEE_EVIDENCE / "2026-11-03-klu-comparison"
# Rejection reasons as stated in the archive README (checked below).
REASONS = {
    "noise": ("Noise simulation is not (yet) supported with 'option KLU'", "KLU refuses noise"),
    "op_ac_opa1632": ("converges to a different operating point", "different OP under KLU"),
}


def read_medians(path):
    with open(common.log_input(path)) as f:
        return {r["id"]: r for r in csv.DictReader(f)}


def main():
    workloads, _, meta, _ = common.load_release2()
    order = meta["population"]
    files = [ARCHIVE / n for n in ("klu-medians.csv", "sparse-medians.csv", "summary.json", "README.md")]
    have = all(f.exists() for f in files)
    lines_hdr = [
        r"\begin{table}[!t]",
        r"\centering",
    ]
    if not have:
        for f in files:
            if not f.exists():
                common.log_missing(f, "KLU comparison archive")
        body = lines_hdr + [
            r"\caption{neospice against ngspice~47 with \texttt{option klu}. \tbd{data not archived}}",
            r"\label{tab:klu}",
            r"\begin{tabular}{@{}lrrr@{}}", r"\toprule",
            r"Workload & neospice (ms) & ngspice+KLU (ms) & Ratio \\", r"\midrule",
            r"\tbd{data} & \tbd{data} & \tbd{data} & \tbd{data} \\", r"\bottomrule", r"\end{tabular}", r"\end{table}", ""]
        common.write_table("tab_klu.tex", "\n".join(body), files)
        return

    import json
    klu = read_medians(files[0])
    sparse = read_medians(files[1])
    summary = json.load(open(common.log_input(files[2])))
    readme = open(common.log_input(files[3])).read()
    for needle, _ in REASONS.values():
        assert needle in readme, needle
    assert set(klu) == set(sparse) == set(order)

    def ratio(r):
        return float(r["reference_median_total_us"]) / float(r["neo_median_total_us"])

    k_ok = [i for i in order if klu[i]["accepted"] == "True"]
    s_ok = [i for i in order if sparse[i]["accepted"] == "True"]
    gk = common.geomean([ratio(klu[i]) for i in k_ok])
    gs = common.geomean([ratio(sparse[i]) for i in s_ok])
    wins_k = sum(ratio(klu[i]) > 1 for i in k_ok)
    wins_s = sum(ratio(sparse[i]) > 1 for i in s_ok)
    assert abs(gk - summary["runs"]["klu"]["geomean_reference_over_neo_total"]) < 1e-9
    assert abs(gs - summary["runs"]["sparse"]["geomean_reference_over_neo_total"]) < 1e-9
    assert wins_k == summary["runs"]["klu"]["neospice_wins"] and wins_s == summary["runs"]["sparse"]["neospice_wins"]
    n_samples = summary["runs"]["klu"]["samples"]
    print(f"KLU: {len(k_ok)} accepted, geomean {gk:.4f}, neospice wins {wins_k}")
    print(f"Sparse control: {len(s_ok)} accepted, geomean {gs:.4f}, neospice wins {wins_s}")
    print("KLU losses:", [(i, round(ratio(klu[i]), 2)) for i in k_ok if ratio(klu[i]) <= 1])

    lines = lines_hdr + [
        r"\caption{neospice against ngspice~47 with its default Sparse solver and with "
        r"\texttt{option klu} (development run, 2026-10-26: release source, "
        f"{n_samples} measured pairs per workload, contended host; not the release benchmark). "
        r"Times are median total time in ms from the KLU run; ratios are ngspice/neospice medians "
        r"within each run, so values below 1 (bold) favour ngspice. The Sparse run is a same-binary "
        r"control. Geometric means are over the accepted workloads of each run.}",
        r"\label{tab:klu}",
        r"\scriptsize",
        r"\setlength{\tabcolsep}{3pt}",
        r"\begin{tabular}{@{}lrrrr@{}}",
        r"\toprule",
        r" & Sparse run & \multicolumn{3}{c}{KLU run} \\",
        r"\cmidrule(lr){2-2}\cmidrule(l){3-5}",
        r"Workload & ratio & neospice & ngspice & ratio \\",
        r"\midrule",
    ]
    grp_order = {g: i for i, g in enumerate(common.GROUPS)}
    ids = sorted(order, key=lambda i: (grp_order[common.analysis_group(workloads[i]["command"])], order.index(i)))
    prev = None
    for i in ids:
        g = common.analysis_group(workloads[i]["command"])
        if prev is not None and g != prev:
            lines.append(r"\addlinespace")
        prev = g
        s, k = sparse[i], klu[i]
        s_cell = f"{ratio(s):.2f}" if s["accepted"] == "True" else "rejected"
        if k["accepted"] == "True":
            r = ratio(k)
            rtxt = f"\\textbf{{{r:.2f}}}" if r < 1 else f"{r:.2f}"
            k_cells = (f"{common.fmt_ms(float(k['neo_median_total_us']))} & "
                       f"{common.fmt_ms(float(k['reference_median_total_us']))} & {rtxt}")
        else:
            reason = REASONS["noise"][1] if i.startswith("noise") else REASONS.get(i, ("", "rejected"))[1]
            k_cells = f"\\multicolumn{{3}}{{c}}{{{reason}}}"
        lines.append(f"\\texttt{{{common.tex_escape(i)}}} & {s_cell} & {k_cells} \\\\")
    lines += [
        r"\midrule",
        f"Geometric mean (workloads) & {gs:.2f} ({len(s_ok)}) & \\multicolumn{{3}}{{r}}{{{gk:.2f} ({len(k_ok)})}} \\\\",
        f"neospice faster & {wins_s} of {len(s_ok)} & \\multicolumn{{3}}{{r}}{{{wins_k} of {len(k_ok)}}} \\\\",
        r"\bottomrule",
        r"\end{tabular}",
        r"\end{table}",
        "",
    ]
    common.write_table("tab_klu.tex", "\n".join(lines), [common.RELEASE2 / "manifest.json"] + files)


if __name__ == "__main__":
    main()
