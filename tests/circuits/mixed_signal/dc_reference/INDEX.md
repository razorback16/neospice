# `.dc` reference set

Derived by `tools/digital_analysis_set.py` from the `tran_reference` decks (rule in its docstring): nested `.dc` over `VI0` (inner) and `VI1` (see the sweep shape below); cold and warm goldens, `eprint` of up to two event nets. Decks in `decks/`, goldens in `goldens/` (`tools/check_trace_build.py`, trace CLI, default invocation `-n -D ngbehavior=psa -b in.cir -r op.raw`). `selection.json` has the sweep values, thresholds and event nets of each deck.

124 decks. 150 of 150 `tran_reference` parts have an analog load on an output (every output net carries the 10 kOhm || 10 pF load).

Outcome in ngspice 47: 108 completed, 16 completed, definition errors.

Sweep shape (inner x outer points): 79 decks with 5 x 3 points, 6 decks with 5 x 2 points, 30 decks with 5 x 1 points, 9 decks with 5 points. The first shape of `DC_SHAPES` whose defect-free ngspice run (a `tran 1n 2n` first, plan decision D3) completes is used: ngspice 47 counts event-driven operating point alternations over the whole sweep (limit 7), so a longer sweep of the same circuit ends in `iteration limit reached` in the defect-free run; `selection.json` has `shapes_tried` for every deck.

## Dropped decks

Decks whose goldens show a temporary breakpoint request of `bidi_bridge`, `d_osc` or `d_pwm` inside the sweep (it would invalidate the warm golden, plan task 6.4 open item); deck and goldens are removed.

| Part | Deck | Models | First reason |
|---|---|---|---|
| 100135 | 100135_b11594ff | bidi_bridge | .warm dc: hybrids record n=1118 bp_current 0 |
| 74HCT243 | 74HCT243_8584d45e | bidi_bridge | .warm dc: hybrids record n=1220 bp_current 0 |
| 74LS639 | 74LS639_0cbb1c6e | bidi_bridge | .warm dc: hybrids record n=1868 bp_current 0 |
| 100117 | 100117_f2c2220f | bidi_bridge | .warm dc: hybrids record n=1138 bp_current 0 |
| 10195 | 10195_98e1d284 | bidi_bridge | .warm dc: hybrids record n=1321 bp_current 0 |
| 74S226 | 74S226_2a649f60 | bidi_bridge | .warm dc: hybrids record n=2079 bp_current 0 |
| 74AS639 | 74AS639_4fde5089 | bidi_bridge | .warm dc: hybrids record n=1868 bp_current 0 |
| 74LS716 | 74LS716_2eb11270 | bidi_bridge | .warm dc: hybrids record n=1680 bp_current 0 |
| 10166 | 10166_3c91b75e | bidi_bridge | .warm dc: hybrids record n=1670 bp_current 0 |
| 74HCT242 | 74HCT242_3dc810e7 | bidi_bridge | .warm dc: hybrids record n=1160 bp_current 0 |
| 74ALS639A | 74ALS639A_73fbb758 | bidi_bridge | .warm dc: hybrids record n=1868 bp_current 0 |
| 74LS718 | 74LS718_34c01705 | bidi_bridge | .warm dc: hybrids record n=1668 bp_current 0 |
| 10165 | 10165_b674cbbe | bidi_bridge | .warm dc: hybrids record n=1603 bp_current 0 |
| 74HC242 | 74HC242_99638ff2 | bidi_bridge | .warm dc: hybrids record n=1160 bp_current 0 |
| 74AS286 | 74AS286_c7cf88b0 | bidi_bridge | .warm dc: hybrids record n=1517 bp_current 0 |
| 74LS638 | 74LS638_1f9f594f | bidi_bridge | .warm dc: hybrids record n=1792 bp_current 0 |
| 10107 | 10107_d119938d | bidi_bridge | .warm dc: hybrids record n=1036 bp_current 0 |
| 74HC243 | 74HC243_d11a9492 | bidi_bridge | .warm dc: hybrids record n=1220 bp_current 0 |
| 74AS638 | 74AS638_284f635b | bidi_bridge | .warm dc: hybrids record n=1603 bp_current 0 |
| 10212 | 10212_1ca75a5d | bidi_bridge | .warm dc: hybrids record n=1001 bp_current 0 |
| 74ALS638A | 74ALS638A_b6d1e360 | bidi_bridge | .warm dc: hybrids record n=1603 bp_current 0 |
| 100301 | 100301_99d19c4f | bidi_bridge | .warm dc: hybrids record n=1060 bp_current 0 |
| 74ALS642A | 74ALS642A_02af7764 | bidi_bridge | .warm dc: hybrids record n=1609 bp_current 0 |
| 100175 | 100175_01105c44 | bidi_bridge | .warm dc: hybrids record n=1406 bp_current 0 |
| 74HC640 | 74HC640_0ab7a34a | bidi_bridge | .warm dc: hybrids record n=1418 bp_current 0 |
| 10164 | 10164_3dd95193 | bidi_bridge | .warm dc: hybrids record n=1461 bp_current 0 |

| Part | Deck | Inputs / outputs | Bridge thresholds (V) | Analysis | ngspice 47 |
|---|---|---:|---|---|---|
| 74HC4516 | 74HC4516_045d43d0 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74S373 | 74S373_22604585 | 10 / 8 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74H73 | 74H73_27bea8e4 | 4 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (2) | completed |
| 54hc05 | 54hc05_5ba2427f | 1 / 1 | 1.65 | VI0 0..5 (5) | completed |
| CD4081B | CD4081B_04c61b48 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 74ALS811 | 74ALS811_0f27cb9b | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 74HC86 | 74HC86_188fa87b | 2 / 1 | 1.65 | VI0 0..5 (5) | completed, definition errors |
| 74426 | 74426_37d85a19 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed, definition errors |
| 54act174 | 54act174_cad0f75f | 8 / 6 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54hct04 | 54hct04_0b878ff3 | 1 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54ALS04B | 54ALS04B_4760db7f | 1 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC74F04 | MC74F04_b624b0b0 | 1 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC54F04 | MC54F04_ca0b1a69 | 1 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 74HC7002 | 74HC7002_077faaa0 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 74H51 | 74H51_1f6e7eae | 2 / 1 | 1.65 | VI0 0..5 (5) x VI1 0..5 (2) | completed |
| 74S135 | 74S135_14892e5a | 5 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74AS760 | 74AS760_48856f13 | 5 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS183 | 74LS183_11405de5 | 6 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74H52 | 74H52_88faf60b | 10 / 1 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74110 | 74110_b5de3d3a | 9 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS164 | 74LS164_00a39bc9 | 4 / 8 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74S134 | 74S134_c5716168 | 13 / 1 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54ALS38A | 54ALS38A_e1ac7eff | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54act139 | 54act139_7fab1a6c | 3 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| MC54F139 | MC54F139_697c449c | 3 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54HCT139 | 54HCT139_3e62a800 | 3 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54HC139 | 54HC139_b7a1e5a7 | 3 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| MC74F139 | MC74F139_d5bcc2f9 | 3 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 7490A | 7490A_5b294b74 | 6 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| CD4076B | CD4076B_071fae86 | 10 / 3 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS57 | 74LS57_66edf5a2 | 3 / 3 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS160A | 74LS160A_06db6205 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS169B | 74LS169B_14ed0541 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS290 | 74LS290_4ec0c6b4 | 6 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS382A | 74LS382A_8ca1b9fc | 12 / 6 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| 74HCT4516 | 74HCT4516_b67f1612 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54ALS139 | 54ALS139_bbedf9fe | 3 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54act109 | 54act109_c72a6b74 | 5 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| MC54F109 | MC54F109_c89107cd | 5 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54hct125 | 54hct125_dba2c88e | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54hc126 | 54hc126_4e5dac5f | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC74F109 | MC74F109_5d622c2c | 5 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 7483A | 7483A_355e649d | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| CD4031B | CD4031B_b2b6e480 | 4 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS56 | 74LS56_86930113 | 3 / 3 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74F163A | 74F163A_0ca8e300 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74ALS168B | 74ALS168B_1c590cc3 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74290 | 74290_a8328d6b | 6 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74F385 | 74F385_cc310722 | 14 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| 74HC4510 | 74HC4510_4a96e2b4 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54ALS05A | 54ALS05A_b44ae4f7 | 1 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54act00 | 54act00_a6bc6d3c | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC54F02 | MC54F02_30e13f22 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54HCT14 | 54HCT14_922e33d8 | 1 / 1 | 0.92, 1.65 | VI0 0..5 (5) | completed |
| 54hc125 | 54hc125_a3cec391 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC74F02 | MC74F02_2282b3f3 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 7497 | 7497_a6ff3f10 | 11 / 3 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| CD4043B | CD4043B_5899b736 | 9 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 7490A | 7490A_742704f6 | 6 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74AS160 | 74AS160_12636f39 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74S168 | 74S168_362b8417 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS592 | 74LS592_4341f6c4 | 13 / 1 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| 74LS848 | 74LS848_401b16e7 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74HC4543 | 74HC4543_653716b2 | 7 / 7 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54ALS37A | 54ALS37A_4021ddcc | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54act74 | 54act74_fc466e38 | 4 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (2) | completed |
| MC54F32 | MC54F32_6b8b8933 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54hct08 | 54hct08_17c6be4c | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54hc03 | 54hc03_a6b69036 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC74F00 | MC74F00_271db5b2 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 74107 | 74107_2b0cf29b | 4 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (2) | completed, definition errors |
| CD4044B | CD4044B_e83adc3e | 9 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS90 | 74LS90_cf18a96e | 6 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74ACT163 | 74ACT163_1928e096 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74F169 | 74F169_889095fd | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS295B | 74LS295B_e78d4542 | 8 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74HC583 | 74HC583_95f78ead | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| 74LS670 | 74LS670_944132aa | 10 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74HCT4543 | 74HCT4543_a52629d4 | 7 / 7 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54ALS33A | 54ALS33A_52d8e5cb | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC54F00 | MC54F00_89aff6d0 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54hct02 | 54hct02_5c333d32 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54hc04 | 54hc04_79a671af | 1 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC74F08 | MC74F08_33fa4f5f | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 7473 | 7473_666aec69 | 4 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (2) | completed, definition errors |
| CD4017B | CD4017B_a8c239e5 | 3 / 11 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS83A | 74LS83A_04f75152 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74S162 | 74S162_390954bd | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74AC169 | 74AC169_89c30977 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74S196 | 74S196_8e903934 | 8 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS295A | 74LS295A_f3359da0 | 8 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74HCT583 | 74HCT583_b47f9f7c | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| 74F670 | 74F670_98799d5e | 10 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74HCT4510 | 74HCT4510_c97750b1 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54ALS03B | 54ALS03B_be86344e | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC54F08 | MC54F08_9fe9dedd | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54hct32 | 54hct32_89e3967c | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54HC14 | 54HC14_e4bd5c3a | 1 / 1 | 1.67, 2.35 | VI0 0..5 (5) | completed |
| MC74F86 | MC74F86_412840b2 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 7476 | 7476_6ff14c1e | 5 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| CD4013B | CD4013B_e0d27164 | 4 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (2) | completed |
| 7497 | 7497_50d69979 | 11 / 3 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74ALS165 | 74ALS165_3da66754 | 12 / 2 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74ALS169B | 74ALS169B_9e6c759f | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74196 | 74196_96f1c121 | 8 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS283 | 74LS283_23238b5f | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74F583 | 74F583_ffb19fe6 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| 74HCT670 | 74HCT670_aac922eb | 10 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74HC4518 | 74HC4518_2fb31422 | 3 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 54ALS09 | 54ALS09_ca5027fd | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC54F86 | MC54F86_c8b647f5 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54hct00 | 54hct00_9b064b7b | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 54hc08 | 54hc08_24f672b1 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| MC74F32 | MC74F32_d657b918 | 2 / 1 | 1.65 | VI0 0..5 (5) | completed |
| 7493A | 7493A_62328079 | 4 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| CD4024B | CD4024B_4dab0586 | 2 / 7 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 7483A | 7483A_ae06bab9 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74S163 | 74S163_409fca5c | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74AS168 | 74AS168_bcc7e8c2 | 9 / 5 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74LS196 | 74LS196_b3a3ee7f | 8 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74F379 | 74F379_30642885 | 6 / 8 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74S381 | 74S381_a6dbb9c5 | 12 / 6 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed, definition errors |
| 74HC670 | 74HC670_f412ab8c | 10 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
| 74HCT4518 | 74HCT4518_3c2d56f4 | 3 / 4 | 1.65 | VI0 0..5 (5) x VI1 0..5 (3) | completed |
