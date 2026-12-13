# `eprint` fixtures (task 6.4)

Each case runs the deck with `.control` / `run` / `eprint <nodes>` / `.endc`
(no `-r`; D10); the main-run goldens are the deck's plain run. The `.dc` cases
(the `analyses/dc/` decks) carry `warm`: their goldens add the warm run and the
warm eprint text (`.control` / `tran 1n 2n` / `run` / `eprint <nodes>` /
`.endc`, `<id>.warm.eprint.stdout`), the defect-free oracle of D3. The cold
`.dc` text counts fewer `Operating point load calls`, because the cold sweep
calls only the first hybrid at most points (`evt/evtcall_hybrids.c:79-83`) and
each skipped call is a missing EVTload (`evt/evtload.c:315-316`); its rows are
the same as the warm text's. The compared span is the stdout text from `**** Results Data
****` through the statistics, byte for byte; error cases compare stderr. The
decks `dc/`, `ac/`, `noise/` and `order/` carry their own `eprint` variant of
the event nodes; the cases here are the other node lists.

| Case | Deck | Verified in the golden |
|---|---|---|
| eprint_dc_nested_single | dc_nested, node `d` | one node, history rows at the nested labels |
| eprint_dc_threshold_reverse | dc_threshold_exact, nodes `db d` | node order follows the argument order; U row at 0.5 |
| eprint_dc_maxopalter_failed | dc_maxopalter (analysis fails), node `db` | exit 1; the results span printed after the failed `.dc`, with the partial history |
| eprint_ac_loop | ac_adc_dac_loop, `db d` | single `DCOP` row at the AC operating point |
| eprint_noise_dac | noise_dac_rn, `dd` | single `DCOP` row |
| eprint_op_phase3 | `../dc/startup_feedback_gates.cir` (`.op`, phase 0 deck), `q qb` | `DCOP` row `0s 1s`; the deck's `.op` also runs again after the control section (not compared) |
| eprint_tran_phase3 | `../tran/hysteresis.cir`, `din` | transient history rows (0s, Us, 1s ...) |
| eprint_nonevent_node | dc_vsweep, `x` (analog) | stderr `ERROR - Node x is not an event node.`, no Results Data |
| eprint_mixed_nonevent | dc_vsweep, `d x` | same error, nothing else printed |
| eprint_unknown_node | dc_vsweep, `nosuchnode` | stderr `ERROR - Node nosuchnode is not an event node.` |
| eprint_93_args | dc_vsweep, `d` x 93 | accepted: Results Data printed |
| eprint_94_args | dc_vsweep, `d` x 94 | stderr `ERROR - eprint currently limited to 93 arguments` |
