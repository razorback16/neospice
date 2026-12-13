# `.dc` fixtures (task 6.4)

Event circuits with a `.dc` card (translated models only). Goldens in `goldens/`
from `tools/check_trace_build.py --deck-list dc/decks.ndjson --text-goldens`: per
deck the cold trace and history, raw, stdout, stderr, invocation; the warm
trace, history and `warm.raw` (a `tran 1n 2n` runs first in the same process,
D3); the `eprint` stdout, stderr and invocation. Default invocation
`-n -D ngbehavior=psa -b in.cir -r op.raw`. All decks passed the identity gate.

Every behaviour below was read from the golden trace (and, for breakpoints,
a gdb probe on the trace CLI), not assumed. Every deck except `dc_bidi` has two
hybrids, so its cold run shows hybrid truncation (D3): from the third point on
the `hybrids` records have `called < num`; the warm run has `called == num` in
every record after the sweep starts. Cold and warm sweep histories are equal in
all of them (the truncated hybrid is the second one and its outputs reach the
history through the event pass).

| Deck | Behaviour covered | Verified in the golden |
|---|---|---|
| dc_vsweep | V sweep 0..2 V, adc_bridge, d_inverter, dac_bridge (`dctrcurv.c:291-380`) | `dc_point` 9 points, `first` only at 0; `d` 0s then 1s at step 1.25 |
| dc_isweep | I source sweep; the 0.9-1.1 V band gives a U step | `d`: 0s, Us, 1s; steps are the source DC values |
| dc_tempsweep | TEMP sweep; label is `CKTtemp - CONSTCtoK` (`dctrcurv.c:321-333`) | steps -25 and 50 in history; `dc_point` steps -25..125 |
| dc_rsweep | R sweep; ngspice labels entries with the model `tce` (D4, defect) | every `dc_point.step` and history step is 0 although rx is 500..2000 |
| dc_nested | two-level sweep, inner restarts (`dctrcurv.c:215-262`), maxopalter raised | `dc_point.first` true at points 0, 5, 10; 15 points; three `dc_evtop first_call=true` |
| dc_maxopalter | cumulative maxopalter: the same nested sweep with the default limit | `op_alter` exit `maxopalter` rc 103 at alternation 6 on the second inner restart (first call, outputs changed); exit 1, `iteration limit reached`; raw header says 0 points but holds the 10 completed points (1050 bytes) |
| dc_decreasing | negative step | steps 2 .. 0; `d`: 1s at 2, 0s at 1 |
| dc_threshold_exact | points exactly on `in_low` 0.25 and `in_high` 0.75 | `d`: 0s at 0 and still 0s at 0.25 (in <= low is ZERO, `adc_bridge/cfunc.mod:97-115`), Us at 0.5, 1s at exactly 0.75 (in >= high is ONE) |
| dc_newton_recover | Newton failure then EVTop recovery | one `dc_niiter` with rc 103, followed by `op_begin first_call=false` and `dc_evtop` rc 0; stderr has the gmin stepping notes; exit 0 |
| dc_bidi | bidi_bridge in a sweep; single hybrid, so cold = warm valid | gdb probe (below): `cm_analog_set_temp_bkpt(0)` and `cm_analog_set_perm_bkpt(1.0001e-9)` called during the sweep; no truncation (1 hybrid) |

## Temporary breakpoints and the warm golden (open item)

`cm_analog_set_temp_bkpt` compares against the host `CKTtime` and can lower
`g_mif_info.breakpoint.current` (`cm.c:419-447`). Probe run on a two-hybrid
variant of the bidi deck (adc and dac bridges added, bidi's digital input
driven through them): in the warm run the first call during the sweep lowered
`breakpoint.current` from 1e30 (left by the transient) to 0.0, so 7 of 10
`hybrids` records of the sweep had `called < num`: the warm golden was invalid.
`dc_bidi` therefore has bidi_bridge as its only hybrid (`d_pullup` and
`d_pulldown` drive its digital ports); the loop stops after the first hybrid
whatever `breakpoint.current` is, so `called == num` holds in cold and warm
(checked: 0 truncated records in both).

## Dropped: `d_osc` in a sweep

Plan item "bidi_bridge and d_osc in a sweep (temporary breakpoints)". The
`d_osc` deck is not kept: `cm_analog_set_temp_bkpt` is reached only when
`TIME >= when` (`d_osc/cfunc.mod:158-176`), and `TIME` is 0 in a sweep. Tried:
`init_phase` 0, 90, 180, 270, -90, 359 times `duty_cycle` 0.1, 0.5, 0.9 (18
decks, sweep of the control voltage 0..1 V), each under a gdb breakpoint on
`cm_analog_set_temp_bkpt` and `cm_analog_set_perm_bkpt`: no call in any of them.
`d_pwm` is phase 6 (task 6.8).

## Reference defects seen here

- D3 hybrid truncation: cold traces, see above (proof decks in `defects/`).
- D4 resistance label: `dc_rsweep`.
