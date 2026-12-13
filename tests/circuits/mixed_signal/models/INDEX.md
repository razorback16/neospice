# Code-model fixtures (task 2.7)

Decks written for the model-level replay tests (`tests/unit/test_event_models_*.cpp`,
`tests/framework/model_replay.{hpp,cpp}`) where the corpus has no ngspice 47 golden for
a branch of a translated model. Goldens are in `goldens/`, produced by
`tools/check_trace_build.py --text-goldens` as for the DC fixtures (identity check passed,
default invocation `ngspice -n -D ngbehavior=psa -b in.cir -r op.raw`).

| Deck | Purpose |
|---|---|
| open_e_basic | `d_open_e` (the corpus has no transient golden of it), plain and with `inertial_delay=true`, with `d_pulldown` and `d_pullup` on its output nodes |
| inertial_gates | `inertial_delay=true` on `d_buffer`, `d_inverter`, `d_and`, `d_nand`, `d_or`, `d_nor`, `d_xor`, `d_xnor`, `d_open_c`, `d_open_e` and five `d_tristate` instances; slow and fast pulse edges through the adc bridge's unknown band reach the normal, third-value and reverted inertial cases and the tristate state/strength combinations |

## Regenerating the goldens

```
python3 tools/check_trace_build.py \
  --reference-cli third_party/ngspice47-reference/cli/bin/ngspice \
  --trace-cli third_party/ngspice47-trace/cli/bin/ngspice \
  --work <scratch> --traces tests/circuits/mixed_signal/models/goldens \
  --text-goldens tests/circuits/mixed_signal/models/goldens \
  tests/circuits/mixed_signal/models/open_e_basic.cir \
  tests/circuits/mixed_signal/models/inertial_gates.cir
```

## Branches not yet covered by a golden

gcov over the model replays shows these translated branches have no golden yet; they
need dedicated decks before phase 2 closes:
- the "output already unknown" early returns in d_dff, d_jkff, d_dlatch, d_srlatch
  (e.g. d_dff.cpp lines matching cfunc.mod `*out = *out_old` blocks);
- cm_eval_jk_result cases in d_jkff and one branch in d_dlatch;
- one inertial-path delay assignment each in d_and (fall_delay) and d_nand (rise_delay);
- the Same/Revert/Both combiner cases of d_tristate's reversion paths.
