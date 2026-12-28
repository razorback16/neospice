# Full KiCad corpus run with the digital scope v2

Status: **measured on 2026-12-14 on branch `mixed-signal` at `ce10c220`, clean
tree.** This run compares neospice with the checksum-pinned ngspice 47 on the
whole frozen KiCad corpus under the v2 digital scope. It checks agreement and
input robustness. It is not performance evidence.

## Run

- Runner: `tools/run_kicad_experiment.py --jobs 8 --timeout 120`, with
  `--scope ../2026-12-14-subckt-pins/scope-digital-v2.json`.
- Inputs: the frozen manifest `c9ed0320...0f4b033e` (the subcircuit-pin
  generator of [`../2026-12-14-subckt-pins/`](../2026-12-14-subckt-pins/README.md)).
  34,907 cases, 67,179 fixtures run.
- Reference: ngspice 47 from `ngspice-47.tar.gz` (SHA-256 `894e6496...`).
- Host: Intel Core Ultra 9 285K, Ubuntu 24.04, 8 concurrent jobs, load
  average about 10 (other work shared the host). Wall time 2 h 17 min.
- `run.json` is complete (`complete: true`, 67,179 of 67,179 fixtures, source
  revisions unchanged).

Files:

| File | Content |
|---|---|
| [`summary.json`](summary.json) | `run.json` without the case lists, plus timeout counts |
| [`records.tsv.gz`](records.tsv.gz) | status and failure classes of every fixture |
| [`remaining-mismatch-ng-only.tsv`](remaining-mismatch-ng-only.tsv) | the 27 MISMATCH and NG_ONLY fixtures |
| [`transitions-vs-2026-11-11.tsv`](transitions-vs-2026-11-11.tsv) | every fixture whose status differs from the tag run |
| [`newly-in-scope-by-file.tsv`](newly-in-scope-by-file.tsv) | outcomes of the fixtures that the v1 scope excluded |
| [`pre-branch-ab.txt`](pre-branch-ab.txt) | the pre-branch binary on the fixtures that moved away from MATCH or NEO_ONLY |

## Results

89 cases per variant use a PSpice digital interface device (`N` or `O` with
`DGTLNET=`) and are out of scope (`pspice-digital-interface-v2`). They are
not run and are not in the counts below.

| Status | Primary | Isolated driven |
|---|---:|---:|
| MATCH | 22,843 | 25,755 |
| MISMATCH | 3 | 23 |
| NEO_ONLY | 2,937 | 1,994 |
| NEO_TRIVIAL | 1,142 | 0 |
| NG_ONLY | 0 | 1 |
| BOTH_FAIL | 7,893 | 4,588 |
| In scope | 34,818 | 32,361 |

The comparison baseline is the corpus run at the evidence tag
([`../../ieee-access/2026-11-11-corpus/`](../../ieee-access/2026-11-11-corpus/README.md)):
v1 scope (2,231 cases per variant excluded), the previous fixture generator,
an Apple M3 Ultra host, the same `--timeout 120`.

| Status | Primary, tag | Primary, this run | Driven, tag | Driven, this run |
|---|---:|---:|---:|---:|
| MATCH | 20,938 | 22,843 | 23,541 | 25,755 |
| MISMATCH | 3 | 3 | 17 | 23 |
| NEO_ONLY | 3,542 | 2,937 | 1,993 | 1,994 |
| NEO_TRIVIAL | 1,147 | 1,142 | 0 | 0 |
| NG_ONLY | 60 | 0 | 61 | 1 |
| BOTH_FAIL | 6,987 | 7,893 | 4,608 | 4,588 |
| In scope | 32,677 | 34,818 | 30,220 | 32,361 |

## What changed, per fixture

Both variants together, matched by case ID and variant:

| Transition | Fixtures | Cause |
|---|---:|---|
| out of scope (v1) to MATCH | 3,814 | PSpice `U` primitives and XSPICE digital devices, now run in the event engine |
| out of scope (v1) to BOTH_FAIL | 470 | 47 and neospice fail the same fixture |
| NG_ONLY to MATCH | 120 | XSPICE `A` gates of `Digital Logic/54ALS.lib`, `54hcxx.lib`, `54fxx.lib`, `74fxx.lib`, which the v1 scope did not exclude and neospice could not run |
| BOTH_FAIL to MATCH | 181 | 146 fixtures rewritten by the subcircuit-pin generator; 34 digital `A`-card fixtures of `Digital Logic/`; 1 `analog.lib` fixture |
| NEO_ONLY or NEO_TRIVIAL to MATCH | 24 | 21 `siov.lib` varistors where 47 now succeeds, 3 others |
| BOTH_FAIL to NEO_ONLY | 9 | 47 fails on this host where neospice runs |
| NEO_ONLY or NEO_TRIVIAL to BOTH_FAIL | 609 | 594 decks with a byte sequence that is not UTF-8, which neospice now stops on as 47 does; 13 decks that neospice now stops on with 47's "device already exists" or POLY coefficient MIF error; 2 below |
| MATCH to NEO_ONLY | 15 | 47 fails: 3 reference timeouts at 120 s, 12 singular-matrix, timestep-too-small or out-of-range errors (8 `siov.lib`, 5 `comp1442` copies, `boostvm`, `lt1168`) |
| MATCH to MISMATCH | 5 | driven IGBT fixtures `irg4bc30k_ir`, `irg4pc30k_ir`, `irg4pc40ud_ir`, `irglc60kd1_ir`, `mgp11n60ed` |
| BOTH_FAIL to MISMATCH | 1 | `mc1496` driven, which the pin generator made runnable |
| BOTH_FAIL to out of scope (v2) | 2 | one case with a digital interface device |

No fixture moved to NG_ONLY. The one NG_ONLY fixture, `mch3383` driven,
is NG_ONLY at the tag too: its card selects BSIM4 4.5.0, which neospice does
not implement.

### The fixtures that moved away from MATCH or NEO_ONLY

[`pre-branch-ab.txt`](pre-branch-ab.txt) runs each of the 21 fixtures that
moved from MATCH to MISMATCH or NEO_ONLY, `mc1496`, and the 2 NEO_ONLY
fixtures that neospice now fails, with the binary that froze the analog
baseline before the branch (SHA-256 `6cfe1014...b846`) and with the branch
binary. All 23 give identical raw values and return codes. The branch did
not cause any of these moves:

- The 5 IGBT fixtures. At the tag, 4 of them are `UNSTABLE` in the reference
  stability check
  ([`../../ieee-access/2026-11-11-reference-stability/`](../../ieee-access/2026-11-11-reference-stability/README.md)):
  a 1-ulp change of the resistor values moves ngspice 47's operating point out
  of tolerance. `mgp11n60ed` was `STABLE` there. The tag run used a different
  host (Apple M3 Ultra) and CPU architecture.
- The 15 MATCH to NEO_ONLY fixtures fail in ngspice 47 on this host. The 3
  timeouts are at 120 s under load average about 10. The others are numerical
  failures of 47 (`siov.lib` is the known varistor cluster of the
  [corpus triage](../../joss/2026-09-11-checkpoint36-triage.md)).
- `mc1496` driven: `v(net_pin14)` is 1.82 µV in neospice and 3.9 nV in 47,
  0.82 µV over the absolute tolerance. Pin 14 has only a 100 kΩ load. This is
  an analog difference for `main`.
- The 2 NEO_ONLY to BOTH_FAIL fixtures with a neospice DC failure
  (`5b5969b708a8`, `bd99c2287462`, primary): 47 stops in the front end, here
  and at the tag. neospice ran them at the tag and now fails the operating
  point; the pre-branch binary fails it the same way on this host, so the
  change is not from this branch.

### Timeouts

Reference timeouts (120 s): primary 313 (226 NEO_TRIVIAL, 57 NEO_ONLY, 30
BOTH_FAIL), driven 13. neospice timeouts: 2 driven, both BOTH_FAIL. The load
on the host makes this count larger than on an idle host.

## Reproduce

```sh
source third_party/mixed-signal-baseline/env.sh
R=third_party/ngspice47-reference
python3 tools/run_kicad_experiment.py \
  --inputs third_party/mixed-signal-baseline/kicad-inputs \
  --corpus third_party/KiCad-Spice-Library/Models \
  --output RUN_DIR --neospice build/neospice \
  --ngspice $R/cli/bin/ngspice --spinit $R/cli/share/ngspice/scripts/spinit \
  --scope docs/evidence/corpus/2026-12-14-subckt-pins/scope-digital-v2.json \
  --jobs 8 --timeout 120 \
  --neospice-source . --ngspice-source $R/ngspice-47.tar.gz
```
