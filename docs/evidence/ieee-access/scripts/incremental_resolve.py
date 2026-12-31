#!/usr/bin/env python3
"""Incremental DC/AC re-solve latency after one parameter change.

For each circuit, one element alternates between two values (v0, v1), so each
re-solve really changes the matrix. Timed methods (one process, interleaved
with alternating order, pin it with taskset):

  neo_incremental   Circuit.update_param + Simulator.re_solve / re_solve_ac
                    (cached symbolic analysis / workspaces on the same Circuit)
  neo_fresh         Circuit.update_param + Simulator.run_dc / run_ac on the same
                    Circuit (ordinary path: fresh solver, no reuse cache)
  neo_reload        Simulator.load(path) + update_param + run_dc / run_ac
                    (full re-parse and re-solve)
  ng_alter          libngspice `alter <elem> = v` + `op` / `ac ...` in one
                    session (ngspice's in-session incremental path)
  ng_reload         libngspice `source <path>` + `alter` + `op` / `ac ...`
                    (full re-parse and re-solve in ngspice)

After each ngspice analysis, `destroy all` runs untimed so plots do not
accumulate. ng_reload leaves each re-sourced circuit loaded (it becomes the
current circuit, and ng_alter then alters that identical copy). Accuracy: the probe value from each neospice method is compared
with ngspice's at the same parameter value.

Usage:
  SPICE_SCRIPTS=... taskset -c N python incremental_resolve.py OUT.json [reps]
With NGSPICE_KLU_DIR=DIR (an existing scratch directory), ngspice uses its KLU
solver: it reads copies of the netlists with `.options klu` added.
"""
import json
import os
import platform
import shutil
import statistics
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.environ.get("NEOSPICE_REPO", os.path.join(HERE, "..", "..", "..", "..")))
KLU_DIR = os.environ.get("NGSPICE_KLU_DIR")  # ngspice reads copies with .options klu from here
sys.path.insert(0, HERE)
import ngshared  # noqa: E402
import neospice as ns  # noqa: E402

CIRCUITS = os.path.join(REPO, "tests", "circuits")

# name, file (relative to tests/circuits), analysis, element, v0, v1, probe node
CASES = [
    ("dc_mesh_32", "paired/mesh_32.cir", "op", "r1000", 1e3, 1.1e3, "n27_16"),
    ("dc_mesh_71", "paired/mesh_71.cir", "op", "r5000", 1e3, 1.1e3, "n32_36"),
    ("dc_diode_ladder_1000", "paired/diode_ladder_1000.cir", "op", "rs2", 1e4, 1.1e4, "n3"),
    ("dc_ths4131", "ths4131_diff_amp.cir", "op", "rf1", 1e3, 1.1e3, "out_p"),
    ("ac_rc_grid_24", "paired/rc_grid_24.cir", ("dec", 10, 1.0, 1e6), "c12_12", 1e-9, 1.1e-9, "out"),
    ("ac_ths4131", "ths4131_diff_amp.cir", ("dec", 10, 1.0, 100e6), "rf1", 1e3, 1.1e3, "out_p"),
]


def klu_copy(path):
    """Write a copy of the netlist that selects the KLU solver of ngspice."""
    text = open(path).read()
    head, sep, tail = text.rpartition("\n.end")
    assert sep, path
    out = os.path.join(KLU_DIR, os.path.basename(path))
    with open(out, "w") as f:
        f.write(head + "\n.options klu\n.end" + tail)
    for lib in ("ths4131.lib",):
        shutil.copy(os.path.join(CIRCUITS, lib), KLU_DIR)
    return out


def main():
    out_path = os.path.abspath(sys.argv[1])  # resolve before the chdir below
    reps = int(sys.argv[2]) if len(sys.argv) > 2 else 21
    os.chdir(CIRCUITS)  # .include ths4131.lib is relative
    ng = ngshared.NgShared(ngshared.default_libpath(REPO))
    ng.cmd("set num_threads=1")
    banner = ng.version()
    ng.capture = False
    sim = ns.Simulator()
    report = {"script": "docs/evidence/ieee-access/scripts/incremental_resolve.py",
              "reps": reps, "ngspice_solver": "KLU" if KLU_DIR else "Sparse 1.3", "ngspice_version_banner": [l for l in banner.split("stdout") if "ngspice-" in l],
              "neospice_module": ns.__file__, "host": platform.node(),
              "affinity": ngshared.cpu_affinity(), "rows": []}

    for name, rel, analysis, elem, v0, v1, probe in CASES:
        path = os.path.join(CIRCUITS, rel)
        is_ac = analysis != "op"
        if is_ac:
            mode, npts, f0, f1 = analysis
            ng_an = f"ac {mode} {npts} {f0!r} {f1!r}"
        else:
            ng_an = "op"
        circuit = sim.load(path)          # incremental circuit
        fresh = sim.load(path)            # ordinary-path circuit
        ng_path = klu_copy(path) if KLU_DIR else path
        ng.cmd(f"source {ng_path}")
        state = {"k": 0}

        def val():
            return v1 if state["k"] % 2 else v0

        def neo_probe(r):
            v = r.voltage(probe)
            return [complex(x) for x in v] if is_ac else float(v)

        def neo_incremental():
            circuit.update_param(elem, val())
            r = sim.re_solve_ac(circuit, ns.ACMode.DEC, npts, f0, f1) if is_ac else sim.re_solve(circuit)
            assert r.status.converged
            return neo_probe(r)

        def neo_fresh():
            fresh.update_param(elem, val())
            r = sim.run_ac(fresh, ns.ACMode.DEC, npts, f0, f1) if is_ac else sim.run_dc(fresh)
            assert r.status.converged
            return neo_probe(r)

        def neo_reload():
            c = sim.load(path)
            c.update_param(elem, val())
            r = sim.run_ac(c, ns.ACMode.DEC, npts, f0, f1) if is_ac else sim.run_dc(c)
            assert r.status.converged
            return neo_probe(r)

        def ng_value():
            v = ng.vec(f"v({probe})") if is_ac else ng.vec(probe)
            return [complex(x) for x in v] if is_ac else float(v[0])

        def ng_alter():
            ng.cmd(f"alter {elem} = {val()!r}")
            ng.cmd(ng_an)

        def ng_reload():
            ng.cmd(f"source {ng_path}")
            ng.cmd(f"alter {elem} = {val()!r}")
            ng.cmd(ng_an)

        post = {"ng_alter": lambda: ng.cmd("destroy all"),
                "ng_reload": lambda: ng.cmd("destroy all")}
        methods = [("neo_incremental", neo_incremental), ("neo_fresh", neo_fresh),
                   ("neo_reload", neo_reload), ("ng_alter", ng_alter), ("ng_reload", ng_reload)]

        # ---- accuracy at both values (untimed)
        acc = {}
        for k in (0, 1):
            state["k"] = k
            vals = {m: fn() for m, fn in methods[:3]}
            ng_alter()
            ref = ng_value()
            ng.cmd("destroy all")
            def relerr(a, b):
                if is_ac:   # max over frequencies, normalized by max |ngspice|
                    return max(abs(x - y) for x, y in zip(a, b)) / max(abs(y) for y in b)
                return abs(a - b) / max(abs(b), 1e-30)
            show = (lambda v: repr(v[0])) if is_ac else repr
            acc[f"value_{k}"] = {"param": val(), "ngspice": show(ref),
                                 **{m: show(v) for m, v in vals.items()},
                                 **{f"{m}_rel_vs_ngspice": relerr(v, ref) for m, v in vals.items()},
                                 "incremental_equals_fresh_bitwise": vals["neo_incremental"] == vals["neo_fresh"]}

        # ---- timed, interleaved; every call toggles the value
        times = {m: [] for m, _ in methods}
        for m, fn in methods:      # warmup
            state["k"] += 1
            fn()
            post.get(m, lambda: None)()
        for rep in range(reps):
            seq = methods if rep % 2 == 0 else list(reversed(methods))
            for m, fn in seq:
                state["k"] += 1
                t = time.perf_counter()
                fn()
                times[m].append(time.perf_counter() - t)
                post.get(m, lambda: None)()
        stats = circuit.reuse_statistics()
        med = {m: statistics.median(v) for m, v in times.items()}
        row = {"case": name, "file": rel, "analysis": ng_an, "element": elem,
               "values": [v0, v1], "probe": probe,
               "median_s": med, "min_s": {m: min(v) for m, v in times.items()},
               "max_s": {m: max(v) for m, v in times.items()},
               "ratios": {
                   "neo_fresh_over_incremental": med["neo_fresh"] / med["neo_incremental"],
                   "neo_reload_over_incremental": med["neo_reload"] / med["neo_incremental"],
                   "ng_alter_over_neo_incremental": med["ng_alter"] / med["neo_incremental"],
                   "ng_reload_over_neo_reload": med["ng_reload"] / med["neo_reload"],
                   "ng_reload_over_ng_alter": med["ng_reload"] / med["ng_alter"],
               },
               "reuse_statistics": {"dc_symbolic_analyses": stats.dc_symbolic_analyses,
                                    "ac_symbolic_analyses": stats.ac_symbolic_analyses,
                                    "dc_runs": stats.dc_runs, "ac_runs": stats.ac_runs},
               "accuracy": acc, "raw_s": times}
        report["rows"].append(row)
        print(json.dumps({k: v for k, v in row.items() if k not in ("raw_s",)}), flush=True)

    with open(out_path, "w") as f:
        json.dump(report, f, indent=1)


if __name__ == "__main__":
    main()
