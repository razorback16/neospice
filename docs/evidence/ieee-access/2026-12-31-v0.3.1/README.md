# Measurements of neospice 0.3.1 against ngspice 47

Status: **measured on 2026-12-31 at commit `c38d6ad9`, clean tree.** That local
commit is published as `a584e2ae`: source, tests and tools are identical, and only
documents of the JOSS paper differ. Times are from an Apple M3 Ultra (32 cores) running
macOS. The number for each claim of the paper is in
[`claims.md`](../../../../paper/ieee-access/claims.md).

| Directory | Content | Made with |
|---|---|---|
| `benchmark-sparse/`, `benchmark-klu/` | 42 circuits, 30 pairs, ngspice with its default solver and with KLU | `run_measurements.sh` of the [0.3.0 set](../../joss/2026-12-28-v0.3.0/README.md) |
| `adjoint/` | AC gradients of an LC filter | same |
| `reproducibility/` | Hash comparison of 7 studies at 1 to 24 workers. `*_device.txt`: device values change, so the workers reuse their circuits | same, and `neospice_study_repro DECK @DEVICE 1000 10 1000 standalone` |
| `incremental/` | Repeated solves against both ngspice solvers | `../scripts/incremental_resolve.py`, without and with `NGSPICE_KLU_DIR` |
| `study/` | 10,000-sample studies with 1 and 8 workers | `tools/run_study_benchmark.py --samples 10000 --reps 5 --parallel 8` |
| `corpus-replay/` | Replay of the 67,179 fixtures of the [corpus run](../../corpus/2026-12-28-full-run-models/README.md): the raw output has the same bytes, header date and title excluded | `corpus-replay/replay.py` |
| `known-differences/` | 104 probe circuits, Linux | `tools/known_differences/` |
| `mixed-signal/` | Circuits with digital parts, Linux; same counts as for 0.3.0 | the comparison tools under `tools/` |
| `translator/` | Share of unchanged translator output | `translator_share.py` of the 0.3.0 set |

The corpus statistics, the parse-robustness and both-fail classes and the operating-point
study are in the [0.3.0 set](../2026-12-31-v0.3.0/README.md). The replay shows that they hold
for 0.3.1.

## Studies

Seconds for 10,000 samples, median of five runs. No sample failed.

| Study | What changes | neospice, 1 | ngspice, 1 | neospice, 8 | ngspice, 8 | Ratio, 8 |
|---|---|---:|---:|---:|---:|---:|
| RC pulse, transient | device | 9.04 | 52.4 | 1.88 | 8.41 | 4.5× |
| THS4131, AC | device | 2.92 | 3.69 | 0.496 | 0.552 | 1.11× |
| LT1001 from a 500 kB library, DC | device | 0.269 | 0.492 | 0.074 | 0.125 | 1.69× |
| RC pulse, transient | `.param` | 10.4 | 53.5 | 1.97 | 8.67 | 4.4× |
| THS4131, AC | `.param` | 4.12 | 4.75 | 0.682 | 0.695 | 1.02× |
| LT1001 from a 500 kB library, DC | `.param` | 0.881 | 1.24 | 0.171 | 0.231 | 1.35× |

ngspice uses `alter` for device values and `alterparam` with `reset` for parameters. Eight
workers are used because ngspice transient runs slow each other down on this host when 16 or
more run at once.
