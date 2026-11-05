#!/usr/bin/env python3
"""tables/tab_corpus.tex: KiCad corpus outcome counts against ngspice 47.

Same inputs and checks as fig_corpus.py (see corpus_data.py): the
checkpoint-36 full run under the declared scope. 2,231 of the 34,908
declaration cases use PSpice digital primitives; they are out of scope,
excluded, and given as one separate row, never as an outcome. The in-scope
population is 32,677 cases and 62,897 fixture runs.
Primary and isolated-driven populations are reported in separate columns
and are not pooled. The matched fraction among fixtures where both engines
succeed is MATCH / (MATCH + MISMATCH), as in the run's summary metrics.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402
import corpus_data as cd  # noqa: E402

ROW_LABEL = {
    "MATCH": r"Match",
    "MATCH_NONTRIVIAL": r"Match, non-trivial solution",
    "MATCH_TRIVIAL": r"Match, both solutions trivial",
    "MISMATCH": r"Mismatch",
    "NEO_ONLY": r"neospice only, non-trivial solution",
    "NEO_TRIVIAL": r"neospice only, trivial solution",
    "NG_ONLY": r"ngspice only (neospice fails)",
    "BOTH_FAIL": r"Both fail",
}


def pct(c, t):
    return f"{100.0 * c / t:.1f}"


def main():
    alt = "--run" in sys.argv and sys.argv[sys.argv.index("--run") + 1] == "2026-10-28"
    if alt:
        return main_alt()
    d = cd.load()
    disp, counts = d["display"], d["counts"]
    tot = {v: sum(counts[v].values()) for v in cd.VARIANTS}
    lines = [
        r"\begin{table}[!t]",
        r"\centering",
        r"\caption{KiCad corpus outcomes against ngspice~47 (full run, checkpoint~36): "
        f"{d['n_cases']:,} in-scope declaration cases, {d['n_fixtures']:,} fixture runs, all \\texttt{{.op}}. "
        f"{d['excluded_cases']:,} cases that use PSpice digital primitives are out of scope and excluded; "
        r"neospice has no digital engine. "
        r"Primary fixtures wrap the declaration in a bare fixture; isolated-driven fixtures add a stimulus. "
        r"The two populations are not pooled. A trivial solution has all node voltages below the "
        r"corpus threshold.}",
        r"\label{tab:corpus}",
        r"\footnotesize",
        r"\setlength{\tabcolsep}{4pt}",
        r"\begin{tabular}{@{}lrrrr@{}}",
        r"\toprule",
        r" & \multicolumn{2}{c}{Primary} & \multicolumn{2}{c}{Isolated, driven} \\",
        r"\cmidrule(lr){2-3}\cmidrule(l){4-5}",
        r"Outcome & Count & \% & Count & \% \\",
        r"\midrule",
    ]
    for s in cd.DISPLAY:
        a, b = disp["primary"].get(s, 0), disp["isolated_driven"].get(s, 0)
        lines.append(f"{ROW_LABEL[s]} & {a:,} & {pct(a, tot['primary'])} & {b:,} & "
                     f"{pct(b, tot['isolated_driven'])} \\\\")
    lines.append(r"\midrule")
    lines.append(f"Total in-scope fixture runs & {tot['primary']:,} & 100.0 & {tot['isolated_driven']:,} & 100.0 \\\\")
    lines.append(f"Out of scope: digital primitives & {d['out_of_scope']['primary']:,} & -- & "
                 f"{d['out_of_scope']['isolated_driven']:,} & -- \\\\")
    both = {v: counts[v]["MATCH"] + counts[v]["MISMATCH"] for v in cd.VARIANTS}
    for v in cd.VARIANTS:
        m = d["metrics"][v]
        assert m["both_successful"] == both[v]
        assert abs(m["conditional_match_fraction"] - counts[v]["MATCH"] / both[v]) < 1e-12
    lines.append(f"Both engines succeed & {both['primary']:,} & {pct(both['primary'], tot['primary'])} & "
                 f"{both['isolated_driven']:,} & {pct(both['isolated_driven'], tot['isolated_driven'])} \\\\")
    lines.append(r"Match among both-succeed & \multicolumn{2}{r}{" +
                 pct(counts['primary']['MATCH'], both['primary']) + r"\,\%} & \multicolumn{2}{r}{" +
                 pct(counts['isolated_driven']['MATCH'], both['isolated_driven']) + r"\,\%} \\")
    lines += [r"\bottomrule", r"\end{tabular}", r"\end{table}", ""]
    for v in cd.VARIANTS:
        print(v, {s: disp[v].get(s, 0) for s in cd.DISPLAY}, "both", both[v],
              f"cond.match={counts[v]['MATCH'] / both[v]:.4f}")
    common.write_table("tab_corpus.tex", "\n".join(lines), [common.CORPUS_SUMMARY, common.CORPUS_RECORDS,
                                                            common.CORPUS_SCOPE, common.CORPUS_SCOPED_SUMMARY])


def main_alt():
    d = cd.load("2026-10-28")
    disp, counts, order = d["display"], d["counts"], d["display_order"]
    tot = {v: sum(counts[v].values()) for v in cd.VARIANTS}
    both = {v: counts[v]["MATCH"] + counts[v]["MISMATCH"] for v in cd.VARIANTS}
    lines = [
        r"\begin{table}[!t]",
        r"\centering",
        r"\caption{KiCad corpus outcomes against ngspice~47 (full run of 2026-10-28, neospice source "
        r"identical to the release revision): "
        f"{d['n_cases']:,} in-scope declaration cases, {d['n_fixtures']:,} fixture runs, all \\texttt{{.op}}, "
        f"{d['jobs']} parallel jobs, {d['timeout_s']:.0f}\\,s timeout per fixture on a loaded host. "
        f"{d['excluded_cases']:,} cases that use PSpice digital primitives are out of scope and excluded. "
        r"Primary and isolated-driven populations are not pooled. For this run the archive records no "
        r"trivial-solution split, so Match includes matches where both solutions are trivial.}",
        r"\label{tab:corpus}",
        r"\footnotesize",
        r"\setlength{\tabcolsep}{4pt}",
        r"\begin{tabular}{@{}lrrrr@{}}",
        r"\toprule",
        r" & \multicolumn{2}{c}{Primary} & \multicolumn{2}{c}{Isolated, driven} \\",
        r"\cmidrule(lr){2-3}\cmidrule(l){4-5}",
        r"Outcome & Count & \% & Count & \% \\",
        r"\midrule",
    ]
    for s in order:
        a, b = disp["primary"].get(s, 0), disp["isolated_driven"].get(s, 0)
        lines.append(f"{ROW_LABEL[s]} & {a:,} & {pct(a, tot['primary'])} & {b:,} & "
                     f"{pct(b, tot['isolated_driven'])} \\\\")
    lines += [
        r"\midrule",
        f"Total in-scope fixture runs & {tot['primary']:,} & 100.0 & {tot['isolated_driven']:,} & 100.0 \\\\",
        f"Out of scope: digital primitives & {d['out_of_scope']['primary']:,} & -- & "
        f"{d['out_of_scope']['isolated_driven']:,} & -- \\\\",
        f"Both engines succeed & {both['primary']:,} & {pct(both['primary'], tot['primary'])} & "
        f"{both['isolated_driven']:,} & {pct(both['isolated_driven'], tot['isolated_driven'])} \\\\",
        r"Match among both-succeed & \multicolumn{2}{r}{" + pct(counts['primary']['MATCH'], both['primary']) +
        r"\,\%} & \multicolumn{2}{r}{" + pct(counts['isolated_driven']['MATCH'], both['isolated_driven']) +
        r"\,\%} \\",
        r"\bottomrule", r"\end{tabular}", r"\end{table}", "",
    ]
    for v in cd.VARIANTS:
        print(v, dict(counts[v]), "both", both[v], f"cond.match={counts[v]['MATCH'] / both[v]:.4f}")
    common.write_table("tab_corpus_2026-10-28.tex", "\n".join(lines), [cd.ALT_RUN, common.CORPUS_SCOPE,
                                                                        common.CORPUS_SCOPED_SUMMARY])


if __name__ == "__main__":
    main()
