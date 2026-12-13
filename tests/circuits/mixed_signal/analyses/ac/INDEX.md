# AC fixtures (task 6.4)

Event circuits with an `.ac` card. Goldens in `goldens/` (cold trace, history,
raw, stdout, stderr, invocation, `eprint` stdout/stderr/invocation); no warm
run: AC does not run `.dc` sweeps, so `CKTtime` is 0 (D3 applies after a `.dc`
only). Default invocation. All decks passed the identity gate.

| Deck | Behaviour covered | Verified in the golden |
|---|---|---|
| ac_dac_rc | dac_bridge (input from d_pullup) feeding an RC network (`acan.c:118-148`) | `ac_op` rc 0, one hybrid, 16 `ac_point` records (3 decades, 16 frequencies), AC Analysis plot of 16 points |
| ac_adc_dac_loop | adc, inverter and dac with feedback into the AC node; EVTop converges | `ac_op` rc 0, two alternations (`op_alter`), 21 `ac_point` |
| ac_bidi | bidi_bridge on an analog node | `ac_op` rc 0, one hybrid, 16 `ac_point` |
| ac_keepopinfo | `.options keepopinfo` | an "AC Operating Point" plot (1 point) before "AC Analysis" (7 points) |
| ac_hertz | B source with `hertz` next to an event instance; neospice refuses it (`require_no_hertz_expressions`, D5), ngspice re-runs EVTop per frequency (`acan.c:239-276`) | 10 `op_begin` records for 9 `ac_point` records; exit 0; the comparison reports the refusal as an error-text parity case |

Per-frequency `analog_call` blocks (the records between two `ac_point` records,
counter ignored) are identical across frequencies in every deck, `ac_hertz`
included (its blocks hold the five calls of the per-frequency EVTop re-run). So
the D5 check passes for it and the case is decided by neospice's refusal text,
not by `frequency_dependent_hybrid`.
