# AC reference set

Derived by `tools/digital_analysis_set.py` from the `tran_reference` decks (rule in its docstring): `.ac dec 5 1k 10meg`, `AC 1` on `VI0`; cold goldens. Decks in `decks/`, goldens in `goldens/` (`tools/check_trace_build.py`, trace CLI, default invocation `-n -D ngbehavior=psa -b in.cir -r op.raw`). `selection.json` has the sweep values, thresholds and event nets of each deck.

50 decks. 150 of 150 `tran_reference` parts have an analog load on an output (every output net carries the 10 kOhm || 10 pF load).

Outcome in ngspice 47: 46 completed, 4 completed, definition errors.

| Part | Deck | Inputs / outputs | Bridge thresholds (V) | Analysis | ngspice 47 |
|---|---|---:|---|---|---|
| 74HC4516 | 74HC4516_045d43d0 | 9 / 5 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 100135 | 100135_b11594ff | 5 / 2 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74S373 | 74S373_22604585 | 10 / 8 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74HCT243 | 74HCT243_8584d45e | 2 / 8 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74H73 | 74H73_27bea8e4 | 4 / 2 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54hc05 | 54hc05_5ba2427f | 1 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| CD4081B | CD4081B_04c61b48 | 2 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74ALS811 | 74ALS811_0f27cb9b | 2 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74HC86 | 74HC86_188fa87b | 2 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed, definition errors |
| 74426 | 74426_37d85a19 | 2 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed, definition errors |
| 54act174 | 54act174_cad0f75f | 8 / 6 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74LS639 | 74LS639_0cbb1c6e | 2 / 16 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54hct04 | 54hct04_0b878ff3 | 1 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54ALS04B | 54ALS04B_4760db7f | 1 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| MC74F04 | MC74F04_b624b0b0 | 1 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| MC54F04 | MC54F04_ca0b1a69 | 1 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74HC7002 | 74HC7002_077faaa0 | 2 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74H51 | 74H51_1f6e7eae | 2 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74S135 | 74S135_14892e5a | 5 / 2 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 100117 | 100117_f2c2220f | 5 / 2 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74AS760 | 74AS760_48856f13 | 5 / 4 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74LS183 | 74LS183_11405de5 | 6 / 4 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74H52 | 74H52_88faf60b | 10 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74110 | 74110_b5de3d3a | 9 / 2 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74LS164 | 74LS164_00a39bc9 | 4 / 8 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 10195 | 10195_98e1d284 | 7 / 6 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74S134 | 74S134_c5716168 | 13 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54ALS38A | 54ALS38A_e1ac7eff | 2 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54act139 | 54act139_7fab1a6c | 3 / 4 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| MC54F139 | MC54F139_697c449c | 3 / 4 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54HCT139 | 54HCT139_3e62a800 | 3 / 4 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54HC139 | 54HC139_b7a1e5a7 | 3 / 4 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| MC74F139 | MC74F139_d5bcc2f9 | 3 / 4 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 7490A | 7490A_5b294b74 | 6 / 4 | 1.65 | VI0, .ac dec 5 1k 10meg | completed, definition errors |
| CD4076B | CD4076B_071fae86 | 10 / 3 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74LS57 | 74LS57_66edf5a2 | 3 / 3 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74LS160A | 74LS160A_06db6205 | 9 / 5 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74LS169B | 74LS169B_14ed0541 | 9 / 5 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74S226 | 74S226_2a649f60 | 6 / 8 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74LS290 | 74LS290_4ec0c6b4 | 6 / 4 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74LS382A | 74LS382A_8ca1b9fc | 12 / 6 | 1.65 | VI0, .ac dec 5 1k 10meg | completed, definition errors |
| 74AS639 | 74AS639_4fde5089 | 2 / 16 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74LS716 | 74LS716_2eb11270 | 8 / 5 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 74HCT4516 | 74HCT4516_b67f1612 | 9 / 5 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 10166 | 10166_3c91b75e | 11 / 2 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54ALS139 | 54ALS139_bbedf9fe | 3 / 4 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54act109 | 54act109_c72a6b74 | 5 / 2 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| MC54F109 | MC54F109_c89107cd | 5 / 2 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54hct125 | 54hct125_dba2c88e | 2 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
| 54hc126 | 54hc126_4e5dac5f | 2 / 1 | 1.65 | VI0, .ac dec 5 1k 10meg | completed |
