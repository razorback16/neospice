# DC fixtures (task 0.8)

Every deck is `.op` only. Goldens are in `goldens/`, produced by
`tools/check_trace_build.py --text-goldens` (see below): per deck the
instrumented-CLI trace and history (`<id>.trace.jsonl.gz`,
`<id>.history.jsonl.gz`), the normalized raw (`<id>.raw`), `<id>.stdout`,
`<id>.stderr` and `<id>.invocation.json` (arguments, exit status,
`.spiceinit`, deck hash). All decks passed the identity check (patched CLI
output equals unpatched, and the unpatched CLI is repeatable).

Default invocation: `ngspice -n -D ngbehavior=psa -b in.cir -r op.raw`
(run in a fresh directory, deck copied to `in.cir`). Decks with another
invocation are marked in the table. Voltages are the raw `.op` values.

| Deck | Purpose | Invocation | ngspice 47 outcome |
|---|---|---|---|
| startup_undriven_input | NAND with one undriven input at the first pass | default | exit 0; v(ay) = 3.3 (undriven reads 0u, NAND of 1 and 0u gives 1) |
| startup_contention | two buffers (1 and 0) on one event node | default | exit 0; v(ay) = 1.65 (contended node resolves to unknown) |
| startup_inverted_input | `~` input on A cards, driven and undriven | default | exit 0; v(ay1) = 0, v(ay2) = 0 |
| startup_feedback_gates | cross-coupled NAND latch from 0u | default | exit 0; v(aq) = 0, v(aqb) = 3.3 |
| dhi_plain_nand3 | evidence 1: NAND(3) A B $D_HI, A = B = 5 V | default | exit 0; v(y) = 3.3 (logic 1) |
| dhi_tied_nand3 | evidence 2: NAND(3) A B A | default | exit 0; v(y) = 0 |
| dhi_aoi_repeated | evidence 3: AOI(3,2) A B $D_HI twice | default | exit 0; v(y) = 0 |
| dlo_plain_nand3 | plain NAND(3) with $D_LO | default | exit 0; v(y) = 3.3 (correct Boolean result) |
| dhi_array_nanda | NANDA(2,2) with $D_HI as an input | default | exit 0; v(y) = 0, v(z) = 3.3 (literal `$d_hi` node, undriven) |
| dhilo_compound_ao | AO(2,2) with $D_HI and $D_LO | default | exit 0; v(y) = 3.3 (hilo helpers, correct Boolean) |
| dhilo_compound_oa | OA(2,2) with $D_LO and $D_HI | default | exit 0; v(y) = 3.3 (correct Boolean) |
| dhilo_dff_pre_hi_clr_hi | DFF(1), D, PRE, CLR = $D_HI | default | exit 0; v(q) = 0, v(qb) = 3.3 |
| dhilo_dff_pre_lo_clr_hi | DFF(1), D = $D_HI, PRE = $D_LO, CLR = $D_HI | default | exit 0; v(q) = 0, v(qb) = 3.3 |
| dhi_logicexp | LOGICEXP using $D_HI | default | exit 1; expression error, fatal ("Undefined parameter [a]", "Cannot compute substitute"), no raw file |
| event_node_zero | A-card output on node 0 (auto-bridged) | default | exit 0; event node named `0` in trace; i(auto_dac2) = 3.3 |
| tmodel_outside_missing | DFF timing model only at top level, subcircuit used | default | exit 1; WARNING unable to find tmodel, MIF-ERROR unable to find definition of model d_au1_dff |
| tmodel_outside_bound | as above plus top-level `.model d_au1_dff` | default | exit 0; the same warning, binding succeeds; v(q) = 0, v(qb) = 3.3 |
| tmodel_outside_unused | same subcircuit, never instantiated | default | exit 0; the warning is printed, analog-only run |
| continuation_dhi | `+ $D_HI ...` continuation inside a U card | default | exit 0; token kept (`x1.$d_hi`), v(y) = 3.3 like dhi_plain_nand3 |
| xonly_plain | X-only subcircuit, plain header, analog circuit | default | exit 0; v(b) = 0.5 |
| xonly_optional | X-only subcircuit with `optional:`/`params:` | default | exit 0; v(b) = 0.5 |
| two_auto_dacs | two auto-bridged DACs | default | exit 0; raw has two `i(auto_dac3)` columns |
| noopalter | `.options noopalter` on an inverting hybrid loop | default | exit 0; trace op_alter exit `noopalter` at alternation 1 |
| maxopalter_reached | the same loop, maxopalter=2 | default | exit 1; trace op_alter exit `maxopalter` (rc 103, E_ITERLIM), "Too many analog/event-driven solution alternations", raw header with 0 points |
| maxopalter_not_reached | non-inverting loop, maxopalter=2 | default | exit 0; trace op_alter exit `nochange` at alternation 2 |
| op_d_tff | `d_tff` A cards (adc_bridge inputs, auto-bridged outputs): ic 0/1/2, set high, reset high, both high, set unknown, NULL set/reset, NULL out, NULL Nout, inverted set | default | exit 0; q1..q3 = 0/1/U per ic, q4 = 1, q5 = 0, q6 = U, q7 = 1 (ic), q8 = 1, qn9 = 0 |
| op_d_srff | the same instances as `d_srff` | default | exit 0; the same outputs as op_d_tff |
| probe_alli_event | `.probe alli` with an event node | default | exit 1; "Dot command '.probe alli' and digital nodes are not compatible", fatal |
| ps_numeric_dash_D | numeric `ps_global_tmodels=1` via `-D` | `-n -D ngbehavior=psa -D ps_global_tmodels=1 -b in.cir -r op.raw` | exit 1; ignored (outside timing model not found, MIF-ERROR) |
| ps_numeric_spiceinit | the same setting via `.spiceinit` `set` | `-D ngbehavior=psa -b in.cir -r op.raw` (no `-n`), `.spiceinit` = `set ps_global_tmodels=1`, HOME = run directory | exit 0; effective ("NOTE using global models hash table search", model found) |

## Regenerating the goldens

```
python3 tools/check_trace_build.py --deck-list <deck-list.jsonl> \
  --reference-cli third_party/ngspice47-reference/cli/bin/ngspice \
  --trace-cli third_party/ngspice47-trace/cli/bin/ngspice \
  --work <scratch> --traces tests/circuits/mixed_signal/dc/goldens \
  --text-goldens tests/circuits/mixed_signal/dc/goldens
```

A deck-list line is `{"id": ..., "deck": <absolute path>}` with optional
`"args"` (full argument list) and `"spiceinit"` (text of a `.spiceinit`
written to the run directory; HOME is set there). The two `ps_numeric_*`
decks use these; all others use the default invocation.
