# Why neospice is slower at the 2026-11-11 tag

Status: **diagnosis measured on 2026-11-11 on the benchmark host (Apple M3
Ultra).** It does not change the benchmark result at the tag.

## Question

The paired benchmark at `ieee-access-evidence-2026-11-11` (`cf883ba`)
gave 2.36× (Sparse) and 1.71× (KLU), against 2.45× and 1.79× at
`ieee-access-evidence-2026-11-10` (`52e7418`). neospice's medians rose; 47's
did not. Which commits cause the rise?

## Method

`time_at_commit.sh` checks out a commit, builds `bench_comprehensive` and runs
`time_neospice_phases.sh`, which reports neospice's median load, analysis and
total time (15 or 21 measured pairs, 3 warmups) for the given workloads.

1. The phase medians of the archived runs show two effects. neospice load
   time rose 1 to 4 % on the seven smallest decks, 7 to 10 % on nine ths4131
   and BSIM decks, and 14 to 23 % on the other 26. Noise analysis time rose about 20 %. Other
   analysis times did not move.
2. Every commit from `52e7418` to `cf883ba` was timed on
   `dc_diode_ladder_5000` and `noise_rc_grid_24` (`per-commit.txt`).
3. The transient workloads were timed on the two tag builds
   (`transient-tags.txt`).

## Results

- **Load: `6705330`.** `dc_diode_ladder_5000` load goes from 11.2 ms to
  13.2 ms at this commit and is flat within noise before and after it.
  `read_device_card_heads` copied every device card's tokens through
  `read_net_tok_head`, and lowercased and looked up every token of every card
  in the model table.
- **Noise analysis: `316eb90`.** `noise_rc_grid_24` analysis goes from
  10.6 ms to 12.9 ms at this commit. neospice now integrates each noise
  generator at each frequency with 47's `Nintegrate` (`ninteg.c`), once for
  the output and once for the input noise. 47 does the same on every noise
  analysis whose frequency step is not zero (`resnoise.c`, the
  `data->delFreq != 0.0` branch). The previous tag skipped this work. This is
  not a defect.
- **Transient analysis: no change** (`tran_rc_grid_24` 32.86 and 32.77 ms,
  `tran_rc_grid_48` 173.1 and 172.6 ms, `tran_diode_rc_grid_24` 152.2 and
  153.2 ms). The 3 to 5 % differences in the archived transient medians are
  run-to-run variation.
- **Accounting.** With the previous run's neospice load times and
  noise-analysis times substituted into this run, the geometric mean of the
  neospice ratio is 1.002 (Sparse) and 0.995 (KLU). So the change is in these
  two phases. `6705330` is about 85 % of the load rise on the diode ladder;
  the rest is spread over the other commits of the range.

## The load fix after the tag

`3783d5b` keeps the tokens of a card when each head token is one whole field,
and builds the set of model names only when a card was split. A temporary
build ran the old path beside the new one on every such card, and aborted on
any difference. Full ctest (1932 tests) and all 62,897 fixture decks of the
2026-11-11 corpus run gave no difference. `fix-3783d5b.txt` times the three
builds in one session. That session began at a load average of 8.2 (the end of
the corpus check). The ngspice 47 totals are flat across the three builds, so
the columns compare.

| Workload, neospice load | `52e7418` | `cf883ba` | `cf883ba` + `3783d5b` |
|---|---:|---:|---:|
| `dc_diode_ladder_5000` | 11,973 µs | 14,338 µs | 12,300 µs |
| `dc_diode_ladder_20000` | 52,641 µs | 62,122 µs | 54,151 µs |
| `dc_mesh_10` | 207 µs | 243 µs | 215 µs |
| `noise_rc_grid_24` | 1,929 µs | 2,246 µs | 2,005 µs |

On these decks the remaining 3 % is spread over the other commits of the
range, each within noise (`per-commit.txt`). The session ran about 7 % slower
than the per-commit run for all three builds; compare columns within one file
only.

On the op-amp macromodels the fix removes only part of the rise
(`fix-3783d5b-macromodels.txt`, one session at a load average of 1.8). Their E,
F, G and H cards keep the old path:

| Workload, neospice load | `52e7418` | `cf883ba` | `cf883ba` + `3783d5b` | Rise removed |
|---|---:|---:|---:|---:|
| `op_ac_opa1632` | 997 µs | 1,144 µs | 1,069 µs | 52 % |
| `dc_ths4131` | 264 µs | 287 µs | 273 µs | 60 % |
| `ac_ths4131_10` | 272 µs | 294 µs | 277 µs | 75 % |
| `op_ac_bsim4_opamp` | 75 µs | 88 µs | 83 µs | 39 % |
| `tran_bsim3_opamp` | 118 µs | 132 µs | 121 µs | 74 % |

The effect of `3783d5b` on the benchmark geometric mean is not measured; it
needs a full benchmark run.

## Files

- `per-commit.txt`: neospice phase medians for every commit of the range.
- `transient-tags.txt`: transient workloads on the two tag builds.
- `fix-3783d5b.txt`: the three builds in one session (R/D/mesh and noise decks).
- `fix-3783d5b-macromodels.txt`: the three builds on the op-amp workloads.
- `time_at_commit.sh`, `time_neospice_phases.sh`: the scripts (studio paths).
