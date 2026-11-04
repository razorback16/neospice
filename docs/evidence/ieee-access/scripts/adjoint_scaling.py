#!/usr/bin/env python3
"""Adjoint AC gradient cost vs ngspice 47 .sens and in-session finite differences.

Circuit: the doubly terminated Butterworth LC ladder of examples/filter_design
(ladder.py). One parameter per L/C element, so parameters == order.
Output: complex dv(out)/dp at 21 frequencies (ac dec 10 1e5 1e7).

All four methods run in ONE process (pin it with taskset), interleaved per
repetition with alternating order, so both engines see the same machine state:

  neo_adjoint        Simulator.sensitivity_ac on an already loaded Circuit
  neo_load_adjoint   Simulator.load(path) + sensitivity_ac (includes parse)
  neo_fd             in-session forward differences: update_param + re_solve_ac
                     per element, restoring each value (N+1 AC solves)
  ng_sens            libngspice `sens v(out) ac dec 10 1e5 1e7` on a loaded
                     circuit (ngspice computes every instance parameter)
  ng_fd              libngspice in-session forward differences:
                     alter, ac, alter back, destroy all (N+1 AC solves)

ngspice is driven in-process through its shared library, so no process start
or parse time is in any ngspice column. neospice's neo_adjoint also excludes
parse; neo_load_adjoint includes it (conservative for neospice).

Accuracy (untimed pass): the adjoint Jacobian is compared with ngspice .sens
for every element, with neospice FD and with ngspice FD, and v(out) with
ngspice AC.

Usage:
  SPICE_SCRIPTS=... taskset -c N python adjoint_scaling.py OUT.json [reps] [orders]
"""
import json
import os
import platform
import statistics
import subprocess
import sys
import time

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "examples", "filter_design"))
import ladder  # noqa: E402
import ngshared  # noqa: E402
import neospice as ns  # noqa: E402

AC = ("dec", 10, 1e5, 1e7)
AC_CMD = "ac dec 10 1e5 1e7"
FREQS = [10 ** (5 + k / 10) for k in range(21)]
REL = 1e-6


def main():
    out_path = sys.argv[1]
    reps = int(sys.argv[2]) if len(sys.argv) > 2 else 15
    orders = [int(x) for x in sys.argv[3].split(",")] if len(sys.argv) > 3 else [1, 5, 20, 50, 100, 201]
    work = os.path.join(os.path.dirname(os.path.abspath(out_path)), "work")
    os.makedirs(work, exist_ok=True)

    ng = ngshared.NgShared(ngshared.default_libpath(REPO))
    ng.cmd("set num_threads=1")
    ng_version = ng.version()
    ng.capture = False
    sim = ns.Simulator()

    report = {
        "script": "docs/evidence/ieee-access/scripts/adjoint_scaling.py",
        "reps": reps, "orders": orders, "frequencies": len(FREQS), "fd_relative_step": REL,
        "ngspice_version_banner": [l for l in ng_version.split("stdout") if "ngspice-" in l],
        "ngspice_library": ngshared.default_libpath(REPO),
        "neospice_module": ns.__file__,
        "host": platform.node(), "python": sys.version.split()[0],
        "affinity": sorted(os.sched_getaffinity(0)),
        "rows": [],
    }

    for order in orders:
        elems = ladder.elements(order)[0]
        names = [e[0] for e in elems]
        vals = {e[0]: e[2] for e in elems}
        path = os.path.join(work, f"ladder_{order}.cir")
        with open(path, "w") as f:
            text = ladder.netlist(order, None, analysis=None)
            if order == 1:
                # ladder.py names the last node "out" in the elements but writes
                # the source resistor to "n0"; for order 1 those are the same
                # node, so connect RS to "out" (otherwise v(out) is 0).
                text = text.replace("RS in n0 ", "RS in out ")
            f.write(text)

        circuit = sim.load(path)
        ng.cmd("destroy all")
        ng.cmd(f"source {path}")

        def neo_adjoint():
            r = sim.sensitivity_ac(circuit, ["v(out)"], names, FREQS)
            assert r.status.converged
            return r

        def neo_load_adjoint():
            c = sim.load(path)
            r = sim.sensitivity_ac(c, ["v(out)"], names, FREQS)
            assert r.status.converged
            return r

        def neo_fd(collect=False):
            base = sim.re_solve_ac(circuit, ns.ACMode.DEC, AC[1], AC[2], AC[3])
            assert base.status.converged
            cols = []
            b = np.asarray(base.voltage("out")) if collect else None
            for n in names:
                v = vals[n]
                circuit.update_param(n, v * (1 + REL))
                r = sim.re_solve_ac(circuit, ns.ACMode.DEC, AC[1], AC[2], AC[3])
                assert r.status.converged
                if collect:
                    cols.append((np.asarray(r.voltage("out")) - b) / (v * REL))
                circuit.update_param(n, v)
            return (b, np.stack(cols, axis=1)) if collect else None

        def ng_sens():
            ng.cmd(f"sens v(out) {AC_CMD}")

        def ng_fd(collect=False):
            ng.cmd(AC_CMD)
            b = np.asarray(ng.vec("v(out)")) if collect else None
            ng.cmd("destroy all")
            cols = []
            for n in names:
                v = vals[n]
                ng.cmd(f"alter {n} = {v * (1 + REL)!r}")
                ng.cmd(AC_CMD)
                if collect:
                    cols.append((np.asarray(ng.vec("v(out)")) - b) / (v * REL))
                ng.cmd(f"alter {n} = {v!r}")
                ng.cmd("destroy all")
            return (b, np.stack(cols, axis=1)) if collect else None

        # ---- untimed accuracy pass
        adj = neo_adjoint()
        jac = np.array(adj.jacobian)[:, 0, :]
        y = np.array([adj.values[f][0] for f in range(len(FREQS))])
        ng_sens()
        sens_plot = ng.curplot()
        ng.capture = True
        ng.out.clear()
        ng.cmd("display")
        ng.capture = False
        n_sens_vectors = sum(1 for l in "".join(ng.out).split("stdout") if ": voltage, complex" in l)
        jac_sens = np.stack([np.asarray(ng.vec(f"{sens_plot}.{n}")) for n in names], axis=1)
        ng.cmd("destroy all")
        nb, jac_nfd = neo_fd(collect=True)
        gb, jac_gfd = ng_fd(collect=True)

        def relerr(a, b):
            scale = np.max(np.abs(b), axis=0, keepdims=True)
            return float(np.max(np.abs(a - b) / scale))

        acc = {
            "adjoint_vs_ngspice_sens_max_rel": relerr(jac, jac_sens),
            "adjoint_vs_neospice_fd_max_rel": relerr(jac, jac_nfd),
            "adjoint_vs_ngspice_fd_max_rel": relerr(jac, jac_gfd),
            "neospice_fd_vs_ngspice_fd_max_rel": relerr(jac_nfd, jac_gfd),
            "vout_neospice_vs_ngspice_max_rel": float(np.max(np.abs(y - gb) / np.abs(gb))),
            "vout_adjoint_values_vs_re_solve_max_rel": float(np.max(np.abs(y - nb) / np.abs(nb))),
            "ngspice_sens_vectors_computed": n_sens_vectors,
            "adjoint_solves": adj.adjoint_solves,
        }

        # ---- timed, interleaved
        methods = [("neo_adjoint", neo_adjoint), ("neo_load_adjoint", neo_load_adjoint),
                   ("neo_fd", neo_fd), ("ng_sens", ng_sens), ("ng_fd", ng_fd)]
        # Untimed cleanup after a method (drop the sens plot so memory stays flat).
        post = {"ng_sens": lambda: ng.cmd("destroy all")}
        times = {m: [] for m, _ in methods}
        for m, fn in methods:   # warmup
            fn()
            post.get(m, lambda: None)()
        for rep in range(reps):
            seq = methods if rep % 2 == 0 else list(reversed(methods))
            for m, fn in seq:
                t = time.perf_counter()
                fn()
                times[m].append(time.perf_counter() - t)
                post.get(m, lambda: None)()

        med = {m: statistics.median(v) for m, v in times.items()}
        row = {
            "order": order, "parameters": len(names),
            "median_s": med,
            "min_s": {m: min(v) for m, v in times.items()},
            "max_s": {m: max(v) for m, v in times.items()},
            "ratio_ng_sens_over_neo_adjoint": med["ng_sens"] / med["neo_adjoint"],
            "ratio_ng_sens_over_neo_load_adjoint": med["ng_sens"] / med["neo_load_adjoint"],
            "ratio_ng_fd_over_neo_adjoint": med["ng_fd"] / med["neo_adjoint"],
            "ratio_neo_fd_over_neo_adjoint": med["neo_fd"] / med["neo_adjoint"],
            "ratio_ng_fd_over_neo_fd": med["ng_fd"] / med["neo_fd"],
            "accuracy": acc,
            "raw_s": times,
        }
        report["rows"].append(row)
        print(json.dumps({k: v for k, v in row.items() if k != "raw_s"}), flush=True)

    with open(out_path, "w") as f:
        json.dump(report, f, indent=1)


if __name__ == "__main__":
    main()
