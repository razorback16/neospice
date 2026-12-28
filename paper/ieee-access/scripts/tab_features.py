#!/usr/bin/env python3
"""tables/tab_features.tex: feature comparison of neospice, ngspice 47 and Xyce.

This table is qualitative, so its "data" is a set of statements. Each cell
below carries the repository file (or the release-revision file, via git)
that supports it and a phrase that must occur in that file; the script stops
if a phrase is missing, so a cell cannot silently outlive its source.

Rules used:
  * neospice cells describe the release revision 368e4eb where behaviour
    changed afterwards (the sparse-solver policy);
  * ngspice cells come from docs/ngspice47-reference.md, docs/industry-
    comparison.md, README.md, or the pinned ngspice 47 source tree;
  * Xyce cells come only from docs/industry-comparison.md (the repository's
    primary-source review, Sept. 2026). Anything that review does not cover
    is \\tbd{}, never "no": the absence of a citation is not evidence of absence.
"""
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import common  # noqa: E402

RELEASE_REV = "368e4eb"
NG47 = "third_party/ngspice47-reference/source"
TBD = r"\tbd{not reviewed}"

# (feature, neospice cell, ngspice cell, Xyce cell); a cell is (text, [(source, phrase), ...]).
ROWS = [
    ("Implementation",
     ("C++20", [("docs/industry-comparison.md", "neospice maintains its C++20 circuit objects")]),
     ("C", [(f"{NG47}/src/spicelib/analysis/cktsens.c", "#include")]),
     ("C++", [("docs/industry-comparison.md", "Independent C++ simulator with modular design")])),
    ("Embedding API",
     ("C++ library; Python package with NumPy results",
      [("README.md", "Typed circuit objects, NumPy results, and gradient APIs"),
       ("README.md", "python -m pip install neospice")]),
     ("Shared-library C API with callbacks",
      [("docs/industry-comparison.md", "SPICE engine with a shared-library API, control functions and callbacks"),
       (f"{NG47}/src/include/ngspice/sharedspice.h", "ngSpice_Init(")]),
     ("C interface and Python wrappers (v7.1 note)",
      [("docs/industry-comparison.md", "documents `XyceCInterface` and Python wrappers")])),
    ("Parallel execution",
     ("In-process worker pool for sweeps and Monte Carlo",
      [("docs/capabilities.md", "Independent netlist jobs can run in a bounded worker pool"),
       ("docs/capabilities.md", "Seeded Monte Carlo")]),
     ("Multiple library instances; OpenMP build",
      [("README.md", "Multiple library instances"),
       (f"{NG47}/src/include/ngspice/sharedspice.h", "ngSpice_Init_Sync"),
       ("docs/ngspice47-reference.md", "XSPICE, KLU, OSDI and OpenMP are enabled by release defaults")]),
     ("MPI parallel execution",
      [("docs/industry-comparison.md", "a DAE formulation and MPI parallel execution")])),
    ("Sensitivity analysis",
     ("Adjoint: DC (R, C, L, source values), linear AC; finite-difference DC \\texttt{.sens}",
      [("docs/capabilities.md", "returns DC Jacobians for nominal R/C/L"),
       ("docs/capabilities.md", "linear-circuit complex AC derivatives"),
       ("docs/capabilities.md", "finite-difference DC derivatives")]),
     ("\\texttt{.sens}, DC and AC",
      [("examples/filter_design/README.md", "built-in `sens v(out) ac"),
       (f"{NG47}/src/include/ngspice/sensdefs.h", "SENS_DC")]),
     (TBD, [])),
    ("Re-solve after a value change",
     ("Retained symbolic solver state, checked value updates (DC, AC)",
      [("docs/capabilities.md", "retain symbolic solver state"),
       ("docs/capabilities.md", "with checked value updates and cache counters")]),
     ("In-session \\texttt{alter} and re-run",
      [("docs/parallel-studies.md", "a single batch process loops over `alter`")]),
     (TBD, [])),
    ("Default sparse solver",
     ("Sparse-derived Markowitz LU; minimum-degree-ordered LU (explicit elimination graph) for linear circuits $\\geq$256 unknowns",
      [(f"git:{RELEASE_REV}:docs/neospice-design.md", "The default real solver is Sparse-derived `NeoSolver`"),
       (f"git:{RELEASE_REV}:docs/neospice-design.md", "least 256 unknowns select `AmdLuSolver`"),
       (f"git:{RELEASE_REV}:docs/neospice-design.md", "Its ordering uses an explicit elimination graph")]),
     ("Sparse (default); KLU optional",
      [("docs/ngspice47-reference.md", "Sparse is the"),
       ("docs/ngspice47-reference.md", "Compiled KLU support does not mean")]),
     (TBD, [])),
    ("Event-driven digital",
     ("None (PSpice U devices rejected)",
      [("docs/capabilities.md", "neospice has no digital engine"),
       ("docs/capabilities.md", "The parser rejects documented PSpice digital primitives")]),
     ("XSPICE",
      [("docs/ngspice47-reference.md", "XSPICE, KLU, OSDI and OpenMP are enabled"),
       ("docs/evidence/joss/2026-09-11-checkpoint36-triage.md", "**simulates these**")]),
     (TBD, [])),
    ("Verilog-A models",
     ("Not implemented",
      [("docs/unified-simulation-architecture.md", "OSDI loading,\nand cross-mode coordination are not implemented")]),
     ("Via OSDI",
      [("README.md", "Compiled Verilog-A models through OSDI")]),
     (TBD, [])),
    ("Control-language scripts",
     ("Not executed (\\texttt{.control} ignored)",
      [("docs/capabilities.md", "neospice does not execute ngspice `.control`")]),
     ("Yes",
      [("README.md", "CLI and control scripts")]),
     (TBD, [])),
    ("In-browser build",
     ("WebAssembly module",
      [("docs/capabilities.md", "The [WebAssembly module](webassembly.md) exposes DC, AC, transient")]),
     (TBD, []),
     (TBD, [])),
    ("Measured against ngspice 47",
     ("Yes (34-workload benchmark; KiCad corpus)",
      [("docs/performance-analysis.md", "34 accuracy-qualified workloads"),
       ("docs/evidence/joss/2026-09-11-checkpoint36-triage.md", "67,359 fixture outcomes")]),
     ("(reference)", []),
     ("Not measured in this work",
      [("docs/industry-comparison.md", "No measured comparison with Xyce")])),
]


def read_source(spec):
    if spec.startswith("git:"):
        _, rev, path = spec.split(":", 2)
        text = subprocess.run(["git", "-C", str(common.REPO), "show", f"{rev}:{path}"],
                              check=True, capture_output=True, text=True).stdout
        blob = subprocess.run(["git", "-C", str(common.REPO), "rev-parse", f"{rev}:{path}"],
                              check=True, capture_output=True, text=True).stdout.strip()
        return text, f"{spec}  (git blob {blob})"
    path = common.REPO / spec
    return path.read_text(errors="replace"), None


def main():
    seen, files = {}, []
    for row in ROWS:
        for text, cites in row[1:]:
            for spec, phrase in cites:
                if spec not in seen:
                    content, note = read_source(spec)
                    seen[spec] = content
                    if note:
                        print(f"INPUT  {note}")
                    else:
                        common.log_input(common.REPO / spec)
                        files.append(common.REPO / spec)
                if phrase not in seen[spec]:
                    raise SystemExit(f"source check failed: {phrase!r} not in {spec}")
    print(f"OK: all {sum(len(c) for r in ROWS for _, c in r[1:])} cited phrases found")
    lines = [
        r"\begin{table*}[!t]",
        r"\centering",
        r"\caption{Feature comparison. neospice entries describe the release revision \texttt{368e4eb}; "
        r"ngspice entries describe ngspice~47 as built from the pinned release archive; Xyce entries are "
        r"limited to the primary sources reviewed in the repository; TBD marks a cell that review does not "
        r"cover, which does not imply the feature is absent.}",
        r"\label{tab:features}",
        r"\footnotesize",
        r"\renewcommand{\arraystretch}{1.1}",
        r"\begin{tabular}{@{}p{0.17\textwidth}p{0.29\textwidth}p{0.25\textwidth}p{0.21\textwidth}@{}}",
        r"\toprule",
        r"Feature & neospice & ngspice 47 & Xyce \\",
        r"\midrule",
    ]
    for feature, *cells in ROWS:
        lines.append(" & ".join([feature] + [c[0] for c in cells]) + r" \\")
    lines += [r"\bottomrule", r"\end{tabular}", r"\end{table*}", ""]
    common.write_table("tab_features.tex", "\n".join(lines), files)


if __name__ == "__main__":
    main()
