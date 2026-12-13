# Reference-behaviour decks (phase 6 task 6.3)

Decks that show ngspice 47 behaviour of the event `.dc`, AC and noise paths
and of the `real_to_v` code model that neospice does not copy, with their
control decks. The proof of each item
(ngspice 47 source lines, measured reference output, gdb probes) is in
[`docs/evidence/mixed-signal/phase6-defects/README.md`](../../../../../docs/evidence/mixed-signal/phase6-defects/README.md);
its `reference/` directory holds the output of every run.
Each deck's header comment states its purpose, the ngspice 47 result and the
neospice result. ngspice paths are relative to `source/src/`.

| Deck | Item | ngspice 47 (unpatched reference CLI) | neospice |
|---|---|---|---|
| `hybrid_trunc_pos` | D3 hybrid truncation (`xspice/evt/evtcall_hybrids.c:78-85`) | `d2` stays `0s`, `v(o2)` = 0 while `d1` switches at 0.5 V; warm run: both switch | every hybrid called; `d1` = `d2` |
| `hybrid_trunc_neg` | D3 control: sweep -1..0 V | both switch at -0.5 V, cold and warm | same |
| `hybrid_trunc_dc_op` | D3 after `.dc` (`cktdojob.c:134-137`) | `.op`: `d2` = `0u`, `v(o2)` = 0; warm: `1s` | `d2` = `1s`, `v(o2)` = 1 |
| `hybrid_trunc_op_only` | D3 control: `.op` alone | `d2` = `1s`, `v(o2)` = 1 | same |
| `hybrid_trunc_dc_noise` | D3 after `.dc` | noise OP `d2` = `0u`; `onoise_spectrum` 2.784e-09 | spectrum of `hybrid_trunc_noise_only` |
| `hybrid_trunc_noise_only` | D3 control: `.noise` alone | `d2` = `1s`; `onoise_spectrum` 5.481e-10 | same |
| `rsweep_label_tce` | D4 resistance-sweep label (`dctrcurv.c:328-330`) | entries labelled 0.125 (the model's `tce`) | labelled 500 and 1500 |
| `rsweep_label_default` | D4, default model | entries labelled 0 | labelled 500 and 1500 |
| `optran_label` | D4 label after OPtran (`optran.c:698-700`, `dctrcurv.c:344,361`) | entries at 0 V and 0.5 V labelled 1e-05 | labelled 0 and 0.5 |
| `optran_label_control` | D4 control: no OPtran | labelled 0 and 0.5 | same |
| `op_fail` | U3 control: `.op` | `DC solution failed -`, exit 1 | same failure |
| `ac_op_fail` | U3 (`acan.c:122-128,148-149`) | EVTop error discarded; AC plot written, exit 0 | fails: `AC operating point failed -` |
| `noise_op_fail` | U3 (`noisean.c:175-181,217-218`) | EVTop error discarded; noise plots written, exit 0 | fails: `Error: NOISE operating point failed -` |
| `dsource_depth0` | D9 `d_source` table without data rows (`d_source/cfunc.mod:1087-1088`) | out-of-bounds read of a zero-length table, result independent of it: outputs `Uu`, exit 0 | same result; depth tested before the read |
| `rtv_gain_const` | `real_to_v` gain on the interpolation term only (`xtraevt/real_to_v/cfunc.mod:47-48`; the ramp restarts at every accepted step, `dctran.c:801-814`) | constant input 1.0: gain 2 / 1 us gives 2 then 1 from 8e-10 s; gain 2 / 1 ps gives 2; gain 0 gives 0 then 1 | `in * gain` at every point (2, 2, 1, 0) |

`dsource_depth0.txt` is the data file of `dsource_depth0` (comment lines only).

## Reproducing the evidence

```
NGSPICE47_ROOT=/path/to/third_party/ngspice47-reference \
  python3 tests/circuits/mixed_signal/analyses/defects/reproduce_evidence.py [--write]
```

runs every deck on the unpatched reference CLI (batch, `eprint`, warm and gdb
runs; probes in `gdb/`) and compares with, or rewrites,
`docs/evidence/mixed-signal/phase6-defects/reference/`. It needs gdb with
Python.

## Goldens

`decks.ndjson` (JSON lines) lists every deck for `tools/check_trace_build.py --deck-list`
(paths relative to the repository root; fields `warm`, `eprint`,
`data_files`). Warm runs are requested for every `.dc` deck with more than
one hybrid.

In batch mode ngspice 47 runs a deck that has an `.op` card a second time
after its `.control` section (`frontend/dotcards.c:93-163`, `main.c:1577-1583`),
so the `eprint` and warm runs of `hybrid_trunc_dc_op` end with
`Error: no data saved for D.C. Transfer curve analysis; analysis not run` and
exit status 1, after the `eprint` text.
