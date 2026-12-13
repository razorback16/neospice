# ngspice 47 behaviour of the event `.dc`, AC and noise paths

Evidence for the reference defects of the phase 6 plan (D3, D4, U3) and for the
`d_source` empty-table case (D9). Each item states the ngspice 47 source lines,
the decks, the measured result of the unpatched reference CLI and the
neospice behaviour. ngspice paths are relative to
`third_party/ngspice47-reference/source/src/`.

## Reproducing

The decks are in `tests/circuits/mixed_signal/analyses/defects/` (listed in its
`INDEX.md`). Every file in `reference/` is the output of one run:

```
NGSPICE47_ROOT=/path/to/third_party/ngspice47-reference \
  python3 tests/circuits/mixed_signal/analyses/defects/reproduce_evidence.py
```

compares fresh runs with `reference/` (exit status 1 on a difference; `--write`
rewrites them). The modes, named by the file suffix:

- `batch`: `ngspice -n -D ngbehavior=psa -b in.cir -r op.raw`; the raw file is
  decoded to every value (`repr` of each double).
- `eprint`: the deck with `.control` / `run` / `eprint <nodes>` / `.endc`
  inserted before `.end`, run without `-r` (batch `-r` frees the event data,
  `main.c:1566-1570`).
- `warm`: as `eprint`, with `tran 1n 2n` before `run` (the warm oracle of D3).
- `gdb`: the `batch` invocation under gdb with a probe from
  `defects/gdb/`; `warmgdb`: the warm deck under gdb. Only the probe's `GDB|`
  lines are kept. The reference CLI and code models carry debug information.
- `layout`: gdb on the CLI binary without running it (struct offsets).

The reference CLI writes the imaginary slot of the AC frequency column
uninitialised (`frontend/outitf.c:685-686`); the decoder writes it as 0.0. With
that, three consecutive `reproduce_evidence.py` runs were identical.

A deck that has an `.op` card is run a second time after the `.control`
section in batch mode (`ft_savedotargs`, `frontend/dotcards.c:93-163`;
`main.c:1577-1583`). In `hybrid_trunc_dc_op.eprint` and `.warm` that second run
stops with `Error: no data saved for D.C. Transfer curve analysis; analysis not
run` (the `.op` card saves only for the OP plot, `outitf.c:461-468`) and the
exit status is 1. The `eprint` text is printed by the first run, before that
error.

## 1. Hybrid calls outside transient (D3)

Source. `EVTcall_hybrids` stops after the first hybrid whose call leaves
`g_mif_info.breakpoint.current < ckt->CKTtime` (`xspice/evt/evtcall_hybrids.c:78-85`;
the comment calls it a rejected time step). `breakpoint.current` is 0.0 at
process start (`xspice/mif/mif.c:52-59`) and is set only by the transient and
OPtran drivers (`spicelib/analysis/dctran.c:279,621,692`,
`spicelib/analysis/optran.c:400,613`; `cm_analog_set_temp_bkpt` can only lower
it, `xspice/cm/cm.c:443-445`). Outside transient `CKTtime` is the previous
sweep value (`dctrcurv.c:370-378`) and is reset only at job start
(`cktdojob.c:134-137`), so an analysis that runs after a `.dc` in the same job
(order `analysis.c:36-46`) inherits the last sweep value. The stop is reached
from `DCtrCurv` (`dctrcurv.c:353`) and from `EVTop` (`xspice/evt/evtop.c:157`).

Decks: two identical `adc_bridge` instances `a1`, `a2` on one node `in`, both
outputs through one `dac_bridge` to `o1`, `o2`.

| Deck | Run | Result |
|---|---|---|
| `hybrid_trunc_pos` (`.dc vin 0 1 0.25`, threshold 0.5) | `batch` | `v(o1)` = 1 from 0.5 V; `v(o2)` = 0 at every point |
| | `eprint` | `5.000000000e-01    1s    0s` |
| | `gdb` | from the second `DCtrCurv` call on (`CKTtime=0.25`, `breakpoint.current=0.0`) only `a1` of the 3 hybrids is called |
| | `warm`, `warmgdb` | `5.000000000e-01    1s    1s`; `breakpoint.current=1e+30` after the transient, all 3 hybrids called |
| `hybrid_trunc_neg` (`.dc vin -1 0 0.25`, threshold -0.5) | `batch`, `eprint`, `warm` | `v(o1)` = `v(o2)`; `-5.000000000e-01    1s    1s` in both `eprint` and `warm` |
| | `gdb` | every `CKTtime` is <= 0; all 3 hybrids called at every point |
| `hybrid_trunc_dc_op` (`.dc` then `.op`, `vin` = 1) | `batch` | `.op` plot: `v(o1)` = 1, `v(o2)` = 0 |
| | `eprint` / `warm` | `DCOP                1s    0u` / `DCOP                1s    1s` |
| | `gdb` | both `EVTop` hybrid calls of the `.op` run at `CKTtime=1.0` and call only `a1` |
| `hybrid_trunc_op_only` (`.op` alone) | `batch`, `eprint` | `v(o1)` = `v(o2)` = 1; `DCOP                1s    1s` |
| `hybrid_trunc_dc_noise` (`.dc` then `.noise`) | `batch` | `onoise_spectrum` 2.783969139574003e-09 |
| | `eprint` / `warm` | `DCOP                1s    0u` / `DCOP                1s    1s` |
| `hybrid_trunc_noise_only` (`.noise` alone) | `batch` | `onoise_spectrum` 5.481034300643404e-10; `eprint` `DCOP                1s    1s` |

Defect. Two identical instances on one node give different outputs; the result
depends on the sign of the swept values (`pos` against `neg`) and on what ran
earlier in the same process (`warm`, and `.op`/`.noise` after a `.dc` against
alone). The stop compares a sweep value in volts with a breakpoint time that
no analysis other than transient and OPtran sets.

neospice: outside transient every hybrid is called. Inside transient the stop
is kept. The defect-free oracle is the warm run.

## 2. Resistance-sweep step label (D4)

Source. The step label of a resistance sweep is
`((RESinstance*)(job->TRCVvElt[0]->GENmodPtr))->RESresist` (`dctrcurv.c:328-330`):
the model pointer read as an instance. `reference/res_struct_layout.layout.txt`:
`RESinstance.RESresist` and `RESmodel.REStempCoeffe` are both at offset 64, so
the label is the model's `tce` (default 0, `spicelib/devices/res/ressetup.c:35`).
`CKTtime` four lines later reads the instance (`dctrcurv.c:375-376`), as do the
sweep loop (`dctrcurv.c:241,278,449`). `EVTop_save` takes the label
(`dctrcurv.c:344,361`).

| Deck | Run | Result |
|---|---|---|
| `rsweep_label_tce` (`.model rmod r (tce=0.125)`, `.dc r1 500 2000 500`) | `eprint` | both entries labelled `1.250000000e-01` |
| | `gdb` | `step=0.125 RESresist=500.0 model REStempCoeffe=0.125`, then `step=0.125 RESresist=1500.0` |
| `rsweep_label_default` (no model) | `eprint`, `gdb` | both entries labelled `0.000000000e+00`; `RESresist` 500 and 1500 |

Defect: the label of a V, I or TEMP sweep is the swept value
(`dctrcurv.c:322-334`); the resistance label is a model parameter that does not
change during the sweep.

neospice: the label is the instance resistance, 500 and 1500 here.

## 3. Step label after OPtran (D4)

Source. OPtran writes `g_mif_info.circuit.evt_step`: the event times it
processes (`optran.c:609`) and `optime` before each step's Newton solve
(`optran.c:698-700`). Inside a sweep, `EVTop` reaches OPtran through `CKTop`
(`cktop.c:94-103`), and `DCtrCurv` then saves the entry with the global
(`dctrcurv.c:344,361`). Every other `EVTop_save` call passes a constant 0.0
(`dcop.c:71`, `acan.c:128,275`, `noisean.c:181,397`, `dctran.c:233`).

| Deck | Run | Result |
|---|---|---|
| `optran_label` (`.options noopiter gminsteps=0 srcsteps=0`, so `CKTop` goes to OPtran, `cktop.c:40-97`) | `eprint` | both entries labelled `1.000000000e-05` (OPtran's final time) |
| | `gdb` | `step=9.999999999999999e-06` at `VSRCdcValue=0.0` and at `VSRCdcValue=0.5` |
| | `batch` | same raw values as `optran_label_control` |
| `optran_label_control` (no options) | `eprint`, `gdb` | entries labelled `0.000000000e+00` and `5.000000000e-01` |

Defect: the same sweep with the same analog result gets different labels
depending on which convergence method found the operating point, and both
points carry one label.

neospice: every DC entry is labelled with the sweep value of its point.

## 4. AC and noise whose event operating point fails (U3)

Source. `ACan` stores the `EVTop` result in `error` (`acan.c:122-128`) and
overwrites it with the `CKTload` result (`acan.c:148-149`) without reading it;
`NOISEan` does the same (`noisean.c:175-181,217-218`). The analog branch of the
same statement stops (`acan.c:134-143`, `noisean.c:200-209`), the
`hertz` loop checks the result of both branches (`acan.c:268-289`,
`noisean.c:388-411`), and so do `DCop` (`dcop.c:64-85`) and `DCtrCurv`
(`dctrcurv.c:345-346,362-363`).

Decks: an `adc_bridge` -> `d_inverter` -> `dac_bridge` loop that flips at every
alternation, so `EVTop` reaches its alternation limit (`evtop.c:172-197`).

| Deck | Run | Result |
|---|---|---|
| `op_fail` (`.op`) | `batch` | exit 1, `DC solution failed -`, stderr `Warning: Too many analog/event-driven solution alternations` |
| | `gdb` | `EVTop from DCop returned 103` (`E_ITERLIM`, `sperror.h:18`) |
| `ac_op_fail` (`.ac`) | `batch` | exit 0, the same warning, an `AC Analysis` plot |
| | `gdb` | `EVTop from ACan returned 103` |
| `noise_op_fail` (`.noise`) | `batch` | exit 0, the same warning, both noise plots |
| | `gdb` | `EVTop from NOISEan returned 103` |

The `hertz` loop could not be measured as a contradiction: with a `hertz`
B source on `ac_op_fail` the per-frequency `EVTop` runs with `anal_type`
`MIF_AC`, where the hybrids post no new outputs, and returns 0.

Defect: the error of the first event operating point is a dead store; every
other operating point of the same analyses, and the `.op` of the same circuit,
stops on it.

neospice: the analysis fails with `AC operating point failed -` (stdout,
`acan.c:140`) or `Error: NOISE operating point failed -` (stderr,
`noisean.c:206`).

## 5. `d_source` with a table that has no data rows (D9)

Source. INIT counts the data rows (`xspice/icm/digital/d_source/cfunc.mod:968-979`),
sets `depth` to the count and allocates
`all_timepoints = calloc(depth, sizeof(double))` (`:1001,1007`).
`cm_read_source` reads nothing and returns 0, so `init_ok` is TRUE
(`:1017-1053`). At `TIME == 0` the model reads `all_timepoints[*row_index]`
(`:1087`) before the test `0.0 == test_double && loc->depth > 0` (`:1088`): with
depth 0 this reads past a zero-length allocation. The test is false for any
value read, and the `else` branch (`:1117-1129`) queues nothing
(`*row_index < loc->depth` is false) and posts UNKNOWN with strength
UNDETERMINED. The `TIME != 0` read (`:1137`) needs an event of the instance,
and an instance with depth 0 queues none.

| Deck | Run | Result |
|---|---|---|
| `dsource_depth0` (data file `dsource_depth0.txt`: two comment lines) | `gdb` | at `cfunc.c:1089` of the reference build (`cfunc.mod:1087`): `depth=0 row_index=0 all_timepoints requested bytes=0 value read=0.0` |
| | `eprint` | `0.000000000e+00    Uu    Uu`, exit 0 |
| | `batch` | `v(o1)` = `v(o2)` = 0.5 (`out_undef`) at every time point |

The out-of-bounds read is a defect of the C code, but the result does not
depend on it: the branch taken is the one the model provides for an empty
table. This is not a result defect.

neospice: the depth test comes before the read; the outputs are `Uu` at the
first call and the instance queues no event, as in ngspice 47. The deck runs.
