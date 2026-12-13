# U-device translator decks

Small decks for the PSpice U-device translator (`src/parser/udevices/`), one
feature each. `tests/unit/test_udevices_decks.cpp` translates each deck here
and each dedicated DC fixture of `../dc/`. It compares the result with what
ngspice 47 printed for the same deck in `ngbehavior=psa`:

- the `TRANS_OUT` blocks, token by token;
- the translator's `WARNING`/`NOTE` stdout lines;
- its `ERROR` stderr lines;
- the fatal outcome under `ps_udevice_exit`.

The stdout lines kept are the translator's: `TRANS_OUT`, `TRANS_IN`,
`WARNING`, `NOTE using`, `* port:`, `.subckt`, `u...`, and the LOGICEXP
parser messages that logicexp.c prints to stdout (`ERROR in bstmt_postfix`,
`expect = ...`, `amatch:` / `bstmt_postfix: syntax error [...]`).

`<deck>.expected` holds ngspice 47's output for a deck in this directory.
`dc_expected/<deck>.expected` holds it for a DC fixture. Both are written by:

```
tools/udevices_expected.py --cli <ngspice47 cli> --out tests/circuits/mixed_signal/udevices \
    tests/circuits/mixed_signal/udevices/*.cir
tools/udevices_expected.py --cli <ngspice47 cli> --out tests/circuits/mixed_signal/udevices/dc_expected \
    tests/circuits/mixed_signal/dc/*.cir
```

A deck can carry option lines for the run:

- `* spiceinit: set name=value` adds a `.spiceinit` line;
- `* dash-D: name=value` adds a `-D` option.

A DC fixture takes its options from `goldens/<deck>.invocation.json`.

| deck | feature |
|---|---|
| gates_simple | plain gates; `$d_hi`/`$d_lo` copied literally; ugate delays (typ, min/max average, defaults) |
| gate_arrays | gate arrays of two or more gates |
| array_single_gate | arrays of one gate are syntax errors in ngspice 47 (udevices.c:2531-2539) |
| compound | ao/aoi/oa/oai; neutral-input removal; hilo helpers; missing tmodel |
| tristate | tristate gates and arrays; inv3 as buf3 with `~`; utgate delays |
| ff_latch | dff/jkff/srff/dltch; `$d_hi`/`$d_nc` controls; helpers on data pins; ueff/ugff delays |
| pull_dly | pullup/pulldn; dlyline with and without a model |
| timing_mntymx, timing_mntymx2 | `ps_use_mntymx` min/max and longer/shorter delay selection |
| timing_units | estimate_typ / select_delay unit warnings |
| tmodel_missing | tmodel outside the subcircuit; `d0_*` defaults; local `d0_gate` ignored |
| global_tmodels, global_dashd | `ps_global_tmodels` as a number; a `-D` string has no effect |
| continuation | `+ $d_hi ...` continuation lines; `;` comments |
| driver_untranslated | unsupported type, analog card, rejected .model, second-pass error |
| driver_xonly | X-only subcircuits regenerated without `optional:` |
| driver_collision | name collisions |
| driver_ports | `ps_ports_and_pins=7`: port directions, TRANS_IN |
| driver_inverters | `ps_with_inverters`, `ps_with_tri_inverters` |
| driver_exit | `ps_udevice_exit` fatal outcome |
| driver_logicexp | a LOGICEXP subcircuit next to a plain one |
| logicexp_ops | LOGICEXP operators and precedence, gate merging, `~id` inputs, `tmp__` collision warning, a_N/tmp__N numbering across subcircuits |
| logicexp_noopt | `ps_scan_gates_optimize=0`: no gate merging |
| logicexp_dollar | `$`-prefixed LOGICEXP inputs rejected (logicexp.c:325-331,1308-1313) |
| logicexp_tmodel | LOGICEXP with a ugate timing model: local (dxspice_dly_* models) and outside the subcircuit (no model, no message) |
| pindly, pindly_mntymx1/2/5 | PINDLY buffers and tristates (ENABLE HI/LO, with and without `=`), DELAY estimates, unit warnings, ignored sections, a missing DELAY printed as `(null)`; `ps_use_mntymx` min/max and shorter/longer selection |
| logicexp_errors | every LOGICEXP/PINDLY error path, including `LOGICEXP(,)` (dig381.lib 74F552) and a DEL byte after `}` (Digdemo.lib 74HC147/74HC148) |

`stage_ps/` tests the translation stage of `NetlistParser::prepare()`
(`tests/unit/test_udevice_stage.cpp`): `in.cir` includes `outer.lib`, which
includes `inner.lib`. `in.ps.expected` and `in.psa.expected` hold ngspice 47's
translator output for `ngbehavior=ps` (each included file, the nested file a
second time with its includer, the top level never) and `ngbehavior=psa` (the
whole deck once), with `ps_ports_and_pins=2` and `ps_udevice_msgs=2` set in
`.spiceinit`; the lines are those `filtered_messages` keeps.
