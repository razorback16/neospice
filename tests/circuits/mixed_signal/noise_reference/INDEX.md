# Noise reference set

Derived by `tools/digital_analysis_set.py` from the `tran_reference` decks (rule in its docstring): `.noise v(OUT) VI0 dec 5 1k 10meg`; cold and warm goldens. Decks in `decks/`, goldens in `goldens/` (`tools/check_trace_build.py`, trace CLI, default invocation `-n -D ngbehavior=psa -b in.cir -r op.raw`). `selection.json` has the sweep values, thresholds and event nets of each deck.

20 decks. 150 of 150 `tran_reference` parts have an analog load on an output (every output net carries the 10 kOhm || 10 pF load).

Outcome in ngspice 47: 18 completed, 2 completed, definition errors.

| Part | Deck | Inputs / outputs | Bridge thresholds (V) | Analysis | ngspice 47 |
|---|---|---:|---|---|---|
| 74HC4516 | 74HC4516_045d43d0 | 9 / 5 | 1.65 | .noise v(net_q0) VI0 dec 5 1k 10meg | completed |
| 100135 | 100135_b11594ff | 5 / 2 | 1.65 | .noise v(net_q0) VI0 dec 5 1k 10meg | completed |
| 74S373 | 74S373_22604585 | 10 / 8 | 1.65 | .noise v(net_1q) VI0 dec 5 1k 10meg | completed |
| 74HCT243 | 74HCT243_8584d45e | 2 / 8 | 1.65 | .noise v(net_a0) VI0 dec 5 1k 10meg | completed |
| 74H73 | 74H73_27bea8e4 | 4 / 2 | 1.65 | .noise v(net_1q) VI0 dec 5 1k 10meg | completed |
| 54hc05 | 54hc05_5ba2427f | 1 / 1 | 1.65 | .noise v(out_net) VI0 dec 5 1k 10meg | completed |
| CD4081B | CD4081B_04c61b48 | 2 / 1 | 1.65 | .noise v(out_net) VI0 dec 5 1k 10meg | completed |
| 74ALS811 | 74ALS811_0f27cb9b | 2 / 1 | 1.65 | .noise v(net_1y) VI0 dec 5 1k 10meg | completed |
| 74HC86 | 74HC86_188fa87b | 2 / 1 | 1.65 | .noise v(net_1y) VI0 dec 5 1k 10meg | completed, definition errors |
| 74426 | 74426_37d85a19 | 2 / 1 | 1.65 | .noise v(out_net) VI0 dec 5 1k 10meg | completed, definition errors |
| 54act174 | 54act174_cad0f75f | 8 / 6 | 1.65 | .noise v(net_q1) VI0 dec 5 1k 10meg | completed |
| 74LS639 | 74LS639_0cbb1c6e | 2 / 16 | 1.65 | .noise v(net_a1) VI0 dec 5 1k 10meg | completed |
| 54hct04 | 54hct04_0b878ff3 | 1 / 1 | 1.65 | .noise v(out_net) VI0 dec 5 1k 10meg | completed |
| 54ALS04B | 54ALS04B_4760db7f | 1 / 1 | 1.65 | .noise v(out_net) VI0 dec 5 1k 10meg | completed |
| MC74F04 | MC74F04_b624b0b0 | 1 / 1 | 1.65 | .noise v(out_net) VI0 dec 5 1k 10meg | completed |
| MC54F04 | MC54F04_ca0b1a69 | 1 / 1 | 1.65 | .noise v(out_net) VI0 dec 5 1k 10meg | completed |
| 74HC7002 | 74HC7002_077faaa0 | 2 / 1 | 1.65 | .noise v(net_1y) VI0 dec 5 1k 10meg | completed |
| 74H51 | 74H51_1f6e7eae | 2 / 1 | 1.65 | .noise v(out_net) VI0 dec 5 1k 10meg | completed |
| 74S135 | 74S135_14892e5a | 5 / 2 | 1.65 | .noise v(net_1y) VI0 dec 5 1k 10meg | completed |
| 100117 | 100117_f2c2220f | 5 / 2 | 1.65 | .noise v(net_oa) VI0 dec 5 1k 10meg | completed |
