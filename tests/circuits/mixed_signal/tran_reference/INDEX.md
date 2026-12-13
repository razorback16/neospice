# Transient reference set

ngspice 47 transient runs of PULSE-driven corpus parts (generator: `tools/digital_transient_set.py`, rule in its docstring). Decks are in `decks/`, goldens in `goldens/` (`.trace.jsonl.gz`, `.history.jsonl.gz`, `.raw.gz` normalized raw, `.stdout`, `.stderr`, `.invocation.json`). Decks carry `__KICAD_MODELS_ROOT__` for the pinned corpus directory and `__DECK_DIR__` for the deck's directory (`libs/` holds the copy of a library without its own analysis card). `selection.json` lists what each deck covers; `index.json` has the numbers of this table.

150 decks; identity gate passed 150/150; 150 completed in ngspice 47 (16 of them with definition errors on stderr), 0 did not (status-parity cases).

| Part | Library | Code models | U types | Inputs / outputs | ngspice 47 | Event transitions | Accepted | Rejected |
|---|---|---|---|---:|---|---:|---:|---:|
| 54ALS03B | Digital Logic/54ALS.lib | adc_bridge, d_nand, d_open_c, dac_bridge | - | 2 / 1 | completed | 4 | 897 | 74 |
| 54ALS04B | Digital Logic/54ALS.lib | adc_bridge, d_inverter, dac_bridge | - | 1 / 1 | completed | 2 | 895 | 78 |
| 54ALS05A | Digital Logic/54ALS.lib | adc_bridge, d_inverter, d_open_c, dac_bridge | - | 1 / 1 | completed | 3 | 811 | 66 |
| 54ALS09 | Digital Logic/54ALS.lib | adc_bridge, d_and, d_open_c, dac_bridge | - | 2 / 1 | completed | 4 | 856 | 54 |
| 54ALS139 | Digital Logic/54ALS.lib | adc_bridge, d_buffer, d_inverter, d_nand, dac_bridge | - | 3 / 4 | completed | 14 | 1207 | 128 |
| 54ALS33A | Digital Logic/54ALS.lib | adc_bridge, d_buffer, d_nor, dac_bridge | - | 2 / 1 | completed | 4 | 874 | 74 |
| 54ALS37A | Digital Logic/54ALS.lib | adc_bridge, d_buffer, d_nand, dac_bridge | - | 2 / 1 | completed | 4 | 939 | 76 |
| 54ALS38A | Digital Logic/54ALS.lib | adc_bridge, d_buffer, d_nand, d_open_c, dac_bridge | - | 2 / 1 | completed | 5 | 900 | 80 |
| 54act00 | Digital Logic/54actxx.lib | adc_bridge, d_nand, dac_bridge | - | 2 / 1 | completed | 3 | 799 | 72 |
| 54act109 | Digital Logic/54actxx.lib | adc_bridge, d_inverter, d_jkff, dac_bridge | - | 5 / 2 | completed | 10 | 1305 | 124 |
| 54act139 | Digital Logic/54actxx.lib | adc_bridge, d_buffer, d_inverter, d_nand, dac_bridge | - | 3 / 4 | completed | 14 | 1060 | 146 |
| 54act174 | Digital Logic/54actxx.lib | adc_bridge, d_dff, d_pullup, dac_bridge | - | 8 / 6 | completed | 21 | 1056 | 46 |
| 54act74 | Digital Logic/54actxx.lib | adc_bridge, d_dff, dac_bridge | - | 4 / 2 | completed | 6 | 1135 | 78 |
| MC54F00 | Digital Logic/54fxx.lib | adc_bridge, d_nand, dac_bridge | - | 2 / 1 | completed | 3 | 763 | 60 |
| MC54F02 | Digital Logic/54fxx.lib | adc_bridge, d_nor, dac_bridge | - | 2 / 1 | completed | 3 | 763 | 60 |
| MC54F04 | Digital Logic/54fxx.lib | adc_bridge, d_inverter, dac_bridge | - | 1 / 1 | completed | 2 | 727 | 60 |
| MC54F08 | Digital Logic/54fxx.lib | adc_bridge, d_and, dac_bridge | - | 2 / 1 | completed | 3 | 799 | 84 |
| MC54F109 | Digital Logic/54fxx.lib | adc_bridge, d_inverter, d_jkff, dac_bridge | - | 5 / 2 | completed | 10 | 1285 | 144 |
| MC54F139 | Digital Logic/54fxx.lib | adc_bridge, d_buffer, d_inverter, d_nand, dac_bridge | - | 3 / 4 | completed | 14 | 1274 | 164 |
| MC54F32 | Digital Logic/54fxx.lib | adc_bridge, d_or, dac_bridge | - | 2 / 1 | completed | 3 | 775 | 66 |
| MC54F86 | Digital Logic/54fxx.lib | adc_bridge, d_xor, dac_bridge | - | 2 / 1 | completed | 3 | 787 | 72 |
| 54HCT139 | Digital Logic/54hctxx.lib | adc_bridge, d_buffer, d_inverter, d_nand, dac_bridge | - | 3 / 4 | completed | 14 | 1146 | 124 |
| 54HCT14 | Digital Logic/54hctxx.lib | adc_bridge, d_inverter, dac_bridge | - | 1 / 1 | completed | 2 | 841 | 72 |
| 54hct00 | Digital Logic/54hctxx.lib | adc_bridge, d_nand, dac_bridge | - | 2 / 1 | completed | 3 | 865 | 80 |
| 54hct02 | Digital Logic/54hctxx.lib | adc_bridge, d_nor, dac_bridge | - | 2 / 1 | completed | 3 | 865 | 80 |
| 54hct04 | Digital Logic/54hctxx.lib | adc_bridge, d_inverter, dac_bridge | - | 1 / 1 | completed | 2 | 811 | 84 |
| 54hct08 | Digital Logic/54hctxx.lib | adc_bridge, d_and, dac_bridge | - | 2 / 1 | completed | 3 | 885 | 74 |
| 54hct125 | Digital Logic/54hctxx.lib | adc_bridge, d_inverter, d_tristate, dac_bridge | - | 2 / 1 | completed | 4 | 897 | 79 |
| 54hct32 | Digital Logic/54hctxx.lib | adc_bridge, d_or, dac_bridge | - | 2 / 1 | completed | 3 | 885 | 74 |
| 54HC139 | Digital Logic/54hcxx.lib | adc_bridge, d_buffer, d_inverter, d_nand, dac_bridge | - | 3 / 4 | completed | 14 | 1141 | 122 |
| 54HC14 | Digital Logic/54hcxx.lib | adc_bridge, d_inverter, dac_bridge | - | 1 / 1 | completed | 2 | 841 | 72 |
| 54hc03 | Digital Logic/54hcxx.lib | adc_bridge, d_nand, d_open_c, dac_bridge | - | 2 / 1 | completed | 4 | 865 | 79 |
| 54hc04 | Digital Logic/54hcxx.lib | adc_bridge, d_inverter, dac_bridge | - | 1 / 1 | completed | 2 | 841 | 72 |
| 54hc05 | Digital Logic/54hcxx.lib | adc_bridge, d_inverter, d_open_c, dac_bridge | - | 1 / 1 | completed | 3 | 793 | 72 |
| 54hc08 | Digital Logic/54hcxx.lib | adc_bridge, d_and, dac_bridge | - | 2 / 1 | completed | 3 | 870 | 67 |
| 54hc125 | Digital Logic/54hcxx.lib | adc_bridge, d_inverter, d_tristate, dac_bridge | - | 2 / 1 | completed | 4 | 879 | 83 |
| 54hc126 | Digital Logic/54hcxx.lib | adc_bridge, d_buffer, d_tristate, dac_bridge | - | 2 / 1 | completed | 4 | 879 | 83 |
| MC74F00 | Digital Logic/74fxx.lib | adc_bridge, d_nand, dac_bridge | - | 2 / 1 | completed | 3 | 800 | 71 |
| MC74F02 | Digital Logic/74fxx.lib | adc_bridge, d_nor, dac_bridge | - | 2 / 1 | completed | 3 | 800 | 71 |
| MC74F04 | Digital Logic/74fxx.lib | adc_bridge, d_inverter, dac_bridge | - | 1 / 1 | completed | 2 | 764 | 71 |
| MC74F08 | Digital Logic/74fxx.lib | adc_bridge, d_and, dac_bridge | - | 2 / 1 | completed | 3 | 817 | 90 |
| MC74F109 | Digital Logic/74fxx.lib | adc_bridge, d_inverter, d_jkff, dac_bridge | - | 5 / 2 | completed | 10 | 1257 | 128 |
| MC74F139 | Digital Logic/74fxx.lib | adc_bridge, d_buffer, d_inverter, d_nand, dac_bridge | - | 3 / 4 | completed | 14 | 1095 | 142 |
| MC74F32 | Digital Logic/74fxx.lib | adc_bridge, d_or, dac_bridge | - | 2 / 1 | completed | 3 | 775 | 66 |
| MC74F86 | Digital Logic/74fxx.lib | adc_bridge, d_xor, dac_bridge | - | 2 / 1 | completed | 3 | 793 | 72 |
| 74107 | uncategorized/spice_complete/Digdemo.lib | adc_bridge, d_and, d_buffer, d_or, d_srlatch, dac_bridge | constraint, logicexp, pindly, srff | 4 / 2 | completed, definition errors | 19 | 997 | 48 |
| 7473 | uncategorized/spice_complete/Digdemo.lib | adc_bridge, d_and, d_buffer, d_or, d_srlatch, dac_bridge | constraint, logicexp, pindly, srff | 4 / 2 | completed, definition errors | 19 | 997 | 48 |
| 7476 | uncategorized/spice_complete/Digdemo.lib | adc_bridge, d_and, d_buffer, d_or, d_srlatch, dac_bridge | constraint, logicexp, pindly, srff | 5 / 2 | completed, definition errors | 20 | 1086 | 78 |
| 7483A | uncategorized/spice_complete/Digdemo.lib | adc_bridge, d_and, d_buffer, d_nand, d_nor, d_xor, dac_bridge | logicexp, pindly | 9 / 5 | completed, definition errors | 45 | 1797 | 259 |
| 7490A | uncategorized/spice_complete/Digdemo.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, d_nand, dac_bridge | constraint, jkff, logicexp, pindly | 6 / 4 | completed, definition errors | 22 | 1329 | 163 |
| 7493A | uncategorized/spice_complete/Digdemo.lib | adc_bridge, d_buffer, d_inverter, d_jkff, d_nand, dac_bridge | constraint, jkff, nand, pindly | 4 / 4 | completed, definition errors | 16 | 932 | 54 |
| 7497 | uncategorized/spice_complete/Digdemo.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_nor, dac_bridge | constraint, jkff, logicexp, pindly | 11 / 3 | completed, definition errors | 44 | 1163 | 72 |
| 74HC86 | uncategorized/spice_complete/Digdemo.lib | adc_bridge, d_xor, dac_bridge | xor | 2 / 1 | completed, definition errors | 3 | 960 | 78 |
| CD4013B | uncategorized/spice_complete/cmos.lib | adc_bridge, d_buffer, d_dff, d_inverter, dac_bridge | constraint, dff, inva, pindly | 4 / 2 | completed | 10 | 1177 | 85 |
| CD4017B | uncategorized/spice_complete/cmos.lib | adc_bridge, d_and, d_buffer, d_dff, d_or, dac_bridge | constraint, dff, logicexp, pindly | 3 / 11 | completed | 39 | 919 | 24 |
| CD4024B | uncategorized/spice_complete/cmos.lib | adc_bridge, d_buffer, d_inverter, d_jkff, dac_bridge | constraint, inv, jkff, pindly | 2 / 7 | completed | 27 | 947 | 80 |
| CD4031B | uncategorized/spice_complete/cmos.lib | adc_bridge, d_and, d_buffer, d_dff, d_or, dac_bridge | constraint, dff, logicexp, pindly | 4 / 4 | completed | 78 | 1035 | 48 |
| CD4043B | uncategorized/spice_complete/cmos.lib | adc_bridge, d_buffer, d_inverter, d_srlatch, d_tristate, dac_bridge | constraint, pindly, srff | 9 / 4 | completed | 24 | 1390 | 130 |
| CD4044B | uncategorized/spice_complete/cmos.lib | adc_bridge, d_buffer, d_inverter, d_srlatch, d_tristate, dac_bridge | constraint, inva, pindly, srff | 9 / 4 | completed | 32 | 1354 | 105 |
| CD4076B | uncategorized/spice_complete/cmos.lib | adc_bridge, d_and, d_buffer, d_dff, d_nor, d_or, d_tristate, dac_bridge | constraint, dff, logicexp, pindly | 10 / 3 | completed | 33 | 1046 | 16 |
| CD4081B | uncategorized/spice_complete/cmos.lib | adc_bridge, d_and, dac_bridge | and | 2 / 1 | completed | 3 | 925 | 60 |
| 74110 | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, dac_bridge | anda, constraint, inv, jkff, pindly | 9 / 2 | completed | 18 | 1135 | 78 |
| 7483A | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_buffer, d_nand, d_nor, d_xor, dac_bridge | logicexp, pindly | 9 / 5 | completed | 45 | 1797 | 259 |
| 7490A | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, d_nand, dac_bridge | constraint, jkff, logicexp, pindly | 6 / 4 | completed | 22 | 1329 | 163 |
| 7497 | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_nor, dac_bridge | constraint, jkff, logicexp, pindly | 11 / 3 | completed | 44 | 1163 | 72 |
| 74H51 | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_nor, dac_bridge | aoi | 2 / 1 | completed | 7 | 971 | 93 |
| 74H52 | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_or, dac_bridge | ao | 10 / 1 | completed | 15 | 1057 | 49 |
| 74H73 | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_buffer, d_or, d_srlatch, dac_bridge | constraint, logicexp, pindly, srff | 4 / 2 | completed | 19 | 1113 | 96 |
| 74LS56 | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, d_nor, dac_bridge | constraint, jkff, logicexp, pindly | 3 / 3 | completed | 31 | 744 | 0 |
| 74LS57 | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, d_nor, dac_bridge | constraint, jkff, logicexp, pindly | 3 / 3 | completed | 25 | 744 | 0 |
| 74LS83A | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_buffer, d_nand, d_nor, d_xor, dac_bridge | logicexp, pindly | 9 / 5 | completed | 45 | 1676 | 255 |
| 74LS90 | uncategorized/spice_complete/dig000.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, d_nand, dac_bridge | constraint, jkff, logicexp, pindly | 6 / 4 | completed | 22 | 1329 | 163 |
| 74S134 | uncategorized/spice_complete/dig000.lib | adc_bridge, d_inverter, d_nand, d_tristate, dac_bridge | inv, nand3 | 13 / 1 | completed | 16 | 755 | 11 |
| 74S135 | uncategorized/spice_complete/dig000.lib | adc_bridge, d_buffer, d_xor, dac_bridge | pindly, xora | 5 / 2 | completed | 11 | 1132 | 150 |
| 74ACT163 | uncategorized/spice_complete/dig150.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_or, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 49 | 721 | 0 |
| 74ALS165 | uncategorized/spice_complete/dig150.lib | adc_bridge, d_buffer, d_dff, d_inverter, d_nand, d_or, dac_bridge | dff, logicexp, pindly | 12 / 2 | completed | 48 | 1005 | 30 |
| 74AS160 | uncategorized/spice_complete/dig150.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_or, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 51 | 721 | 0 |
| 74F163A | uncategorized/spice_complete/dig150.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_or, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 49 | 721 | 0 |
| 74LS160A | uncategorized/spice_complete/dig150.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_or, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 51 | 910 | 0 |
| 74LS164 | uncategorized/spice_complete/dig150.lib | adc_bridge, d_buffer, d_jkff, d_nand, dac_bridge | constraint, jkff, logicexp, pindly | 4 / 8 | completed | 31 | 877 | 30 |
| 74S162 | uncategorized/spice_complete/dig150.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_or, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 51 | 910 | 0 |
| 74S163 | uncategorized/spice_complete/dig150.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_or, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 49 | 910 | 0 |
| 74AC169 | uncategorized/spice_complete/dig167.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_nor, d_or, d_xor, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 66 | 1009 | 35 |
| 74ALS168B | uncategorized/spice_complete/dig167.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_nor, d_or, d_xor, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 69 | 1000 | 29 |
| 74ALS169B | uncategorized/spice_complete/dig167.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_nor, d_or, d_xor, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 66 | 1000 | 29 |
| 74AS168 | uncategorized/spice_complete/dig167.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_nor, d_or, d_xor, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 69 | 831 | 38 |
| 74F169 | uncategorized/spice_complete/dig167.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_nor, d_or, d_xor, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 66 | 825 | 35 |
| 74LS169B | uncategorized/spice_complete/dig167.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_nor, d_or, d_xor, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 66 | 1013 | 29 |
| 74LS183 | uncategorized/spice_complete/dig167.lib | adc_bridge, d_and, d_buffer, d_nor, dac_bridge | logicexp, pindly | 6 / 4 | completed | 28 | 1569 | 219 |
| 74S168 | uncategorized/spice_complete/dig167.lib | adc_bridge, d_and, d_buffer, d_jkff, d_nand, d_nor, d_or, d_xor, dac_bridge | constraint, jkff, logicexp, pindly | 9 / 5 | completed | 69 | 1014 | 29 |
| 74196 | uncategorized/spice_complete/dig195.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, d_nand, dac_bridge | constraint, jkff, logicexp, pindly | 8 / 4 | completed | 40 | 1235 | 119 |
| 74HC242 | uncategorized/spice_complete/dig195.lib | adc_bridge, bidi_bridge, d_inverter, d_nand, d_nor, d_or, d_tristate | inv3a, inva, nand, nora, or | 2 / 8 | completed | 16 | 925 | 22 |
| 74HC243 | uncategorized/spice_complete/dig195.lib | adc_bridge, bidi_bridge, d_inverter, d_nand, d_nor, d_or, d_tristate | buf3a, inva, nand, nora, or | 2 / 8 | completed | 16 | 788 | 12 |
| 74HCT242 | uncategorized/spice_complete/dig195.lib | adc_bridge, bidi_bridge, d_inverter, d_nand, d_nor, d_or, d_tristate | inv3a, inva, nand, nora, or | 2 / 8 | completed | 16 | 919 | 16 |
| 74HCT243 | uncategorized/spice_complete/dig195.lib | adc_bridge, bidi_bridge, d_inverter, d_nand, d_nor, d_or, d_tristate | buf3a, inva, nand, nora, or | 2 / 8 | completed | 16 | 631 | 12 |
| 74LS196 | uncategorized/spice_complete/dig195.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, d_nand, dac_bridge | constraint, jkff, logicexp, pindly | 8 / 4 | completed | 40 | 1314 | 146 |
| 74S196 | uncategorized/spice_complete/dig195.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, d_nand, dac_bridge | constraint, jkff, logicexp, pindly | 8 / 4 | completed | 40 | 1199 | 109 |
| 74S226 | uncategorized/spice_complete/dig195.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_dlatch, d_nand, d_nor, d_tristate | constraint, dltch, logicexp, pindly | 6 / 8 | completed | 59 | 1147 | 53 |
| 74290 | uncategorized/spice_complete/dig250.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, d_nand, dac_bridge | constraint, jkff, logicexp, pindly | 6 / 4 | completed | 22 | 1329 | 163 |
| 74AS286 | uncategorized/spice_complete/dig250.lib | adc_bridge, bidi_bridge, d_buffer, d_nand, d_tristate, d_xnor, dac_bridge | logicexp, pindly | 10 / 2 | completed | 25 | 1115 | 98 |
| 74F379 | uncategorized/spice_complete/dig250.lib | adc_bridge, d_and, d_buffer, d_dff, d_inverter, d_nor, dac_bridge | and, constraint, dff, inv, nora, pindly | 6 / 8 | completed | 26 | 859 | 66 |
| 74LS283 | uncategorized/spice_complete/dig250.lib | adc_bridge, d_and, d_buffer, d_nand, d_nor, d_xor, dac_bridge | logicexp, pindly | 9 / 5 | completed | 45 | 1676 | 255 |
| 74LS290 | uncategorized/spice_complete/dig250.lib | adc_bridge, d_and, d_buffer, d_inverter, d_jkff, d_nand, dac_bridge | constraint, jkff, logicexp, pindly | 6 / 4 | completed | 22 | 1329 | 163 |
| 74LS295A | uncategorized/spice_complete/dig250.lib | adc_bridge, d_and, d_buffer, d_jkff, d_or, d_tristate, dac_bridge | constraint, jkff, logicexp, pindly | 8 / 4 | completed | 32 | 868 | 0 |
| 74LS295B | uncategorized/spice_complete/dig250.lib | adc_bridge, d_and, d_buffer, d_jkff, d_or, d_tristate, dac_bridge | constraint, jkff, logicexp, pindly | 8 / 4 | completed | 33 | 968 | 18 |
| 74S373 | uncategorized/spice_complete/dig250.lib | adc_bridge, d_buffer, d_dlatch, d_inverter, d_tristate, dac_bridge | buf, dltch, inv, inv3a | 10 / 8 | completed | 36 | 1212 | 97 |
| 74426 | uncategorized/spice_complete/dig381.lib | adc_bridge, d_tristate, dac_bridge | buf3 | 2 / 1 | completed, definition errors | 3 | 956 | 66 |
| 74F385 | uncategorized/spice_complete/dig381.lib | adc_bridge, d_and, d_buffer, d_dff, d_nand, d_nor, d_xnor, d_xor, dac_bridge | constraint, dff, logicexp, pindly | 14 / 4 | completed, definition errors | 66 | 721 | 0 |
| 74F583 | uncategorized/spice_complete/dig381.lib | adc_bridge, d_and, d_buffer, d_nand, d_nor, d_or, d_xor, dac_bridge | logicexp, pindly | 9 / 5 | completed, definition errors | 69 | 1689 | 237 |
| 74HC583 | uncategorized/spice_complete/dig381.lib | adc_bridge, d_and, d_buffer, d_nand, d_nor, d_or, d_xor, dac_bridge | logicexp, pindly | 9 / 5 | completed, definition errors | 69 | 1930 | 328 |
| 74HCT583 | uncategorized/spice_complete/dig381.lib | adc_bridge, d_and, d_buffer, d_nand, d_nor, d_or, d_xor, dac_bridge | logicexp, pindly | 9 / 5 | completed, definition errors | 69 | 1901 | 330 |
| 74LS382A | uncategorized/spice_complete/dig381.lib | adc_bridge, d_and, d_buffer, d_nand, d_nor, d_or, d_xnor, d_xor, dac_bridge | logicexp, pindly | 12 / 6 | completed, definition errors | 110 | 1645 | 199 |
| 74LS592 | uncategorized/spice_complete/dig381.lib | adc_bridge, d_and, d_buffer, d_dff, d_inverter, d_jkff, d_nand, dac_bridge | constraint, dff, jkff, logicexp, nand, pindly | 13 / 1 | completed, definition errors | 77 | 910 | 0 |
| 74S381 | uncategorized/spice_complete/dig381.lib | adc_bridge, d_and, d_buffer, d_nand, d_nor, d_or, d_xnor, dac_bridge | logicexp, pindly | 12 / 6 | completed, definition errors | 108 | 1532 | 165 |
| 74ALS638A | uncategorized/spice_complete/dig604.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_nand, d_nor, d_tristate | inv3a, logicexp, nanda, pindly | 2 / 16 | completed | 29 | 775 | 4 |
| 74ALS639A | uncategorized/spice_complete/dig604.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_inverter, d_nand, d_nor, d_tristate | buf3a, inva, logicexp, nanda, pindly | 2 / 16 | completed | 37 | 1120 | 95 |
| 74ALS642A | uncategorized/spice_complete/dig604.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_nand, d_nor | logicexp, pindly | 2 / 16 | completed | 37 | 1147 | 99 |
| 74AS638 | uncategorized/spice_complete/dig604.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_nand, d_nor, d_tristate | inv3a, logicexp, nanda, pindly | 2 / 16 | completed | 29 | 617 | 4 |
| 74AS639 | uncategorized/spice_complete/dig604.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_inverter, d_nand, d_nor, d_tristate | buf3a, inva, logicexp, nanda, pindly | 2 / 16 | completed | 37 | 899 | 93 |
| 74HC640 | uncategorized/spice_complete/dig604.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_nor, d_tristate | inv3a, logicexp | 2 / 16 | completed | 21 | 925 | 22 |
| 74LS638 | uncategorized/spice_complete/dig604.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_nand, d_nor, d_tristate | bufa, inv3a, logicexp, nanda, pindly | 2 / 16 | completed | 37 | 775 | 4 |
| 74LS639 | uncategorized/spice_complete/dig604.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_inverter, d_nand, d_nor, d_tristate | buf3a, inva, logicexp, nanda, pindly | 2 / 16 | completed | 37 | 1246 | 92 |
| 74ALS811 | uncategorized/spice_complete/dig652.lib | adc_bridge, d_buffer, d_xnor, dac_bridge | nxor, pindly | 2 / 1 | completed | 4 | 960 | 78 |
| 74AS760 | uncategorized/spice_complete/dig652.lib | adc_bridge, d_buffer, d_or, dac_bridge | ora, pindly | 5 / 4 | completed | 13 | 983 | 103 |
| 74F670 | uncategorized/spice_complete/dig652.lib | adc_bridge, d_and, d_buffer, d_dlatch, d_nor, d_or, d_tristate, dac_bridge | constraint, dltch, logicexp, pindly | 10 / 4 | completed | 76 | 836 | 27 |
| 74HC670 | uncategorized/spice_complete/dig652.lib | adc_bridge, d_and, d_buffer, d_dlatch, d_nor, d_or, d_tristate, dac_bridge | constraint, dltch, logicexp, pindly | 10 / 4 | completed | 76 | 979 | 25 |
| 74HCT670 | uncategorized/spice_complete/dig652.lib | adc_bridge, d_and, d_buffer, d_dlatch, d_nor, d_or, d_tristate, dac_bridge | constraint, dltch, logicexp, pindly | 10 / 4 | completed | 76 | 994 | 40 |
| 74LS670 | uncategorized/spice_complete/dig652.lib | adc_bridge, d_and, d_buffer, d_dlatch, d_nor, d_or, d_tristate, dac_bridge | constraint, dltch, logicexp, pindly | 10 / 4 | completed | 76 | 975 | 21 |
| 74LS716 | uncategorized/spice_complete/dig652.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_dff, d_nand, d_nor, dac_bridge | constraint, dff, logicexp, pindly | 8 / 5 | completed | 37 | 1401 | 136 |
| 74LS718 | uncategorized/spice_complete/dig652.lib | adc_bridge, bidi_bridge, d_and, d_buffer, d_dff, d_nand, d_nor, dac_bridge | constraint, dff, logicexp, pindly | 8 / 5 | completed | 37 | 1401 | 136 |
| 74LS848 | uncategorized/spice_complete/dig652.lib | adc_bridge, d_and, d_buffer, d_nand, d_nor, d_or, d_tristate, dac_bridge | logicexp, pindly | 9 / 5 | completed | 33 | 1164 | 76 |
| 74HC4510 | uncategorized/spice_complete/dig874.lib | adc_bridge, d_and, d_buffer, d_dff, d_nand, d_nor, d_or, dac_bridge | constraint, dff, logicexp, pindly | 9 / 5 | completed | 76 | 1223 | 112 |
| 74HC4516 | uncategorized/spice_complete/dig874.lib | adc_bridge, d_and, d_buffer, d_dff, d_nand, d_nor, d_or, d_xnor, d_xor, dac_bridge | constraint, dff, logicexp, pindly | 9 / 5 | completed | 75 | 1171 | 100 |
| 74HC4518 | uncategorized/spice_complete/dig874.lib | adc_bridge, d_and, d_buffer, d_dff, d_or, d_xor, dac_bridge | constraint, dff, logicexp, pindly | 3 / 4 | completed | 27 | 805 | 0 |
| 74HC4543 | uncategorized/spice_complete/dig874.lib | adc_bridge, d_and, d_buffer, d_dlatch, d_nand, d_nor, d_xor, dac_bridge | constraint, dltch, logicexp, pindly | 7 / 7 | completed | 48 | 1050 | 67 |
| 74HC7002 | uncategorized/spice_complete/dig874.lib | adc_bridge, d_nor, dac_bridge | nor | 2 / 1 | completed | 3 | 901 | 73 |
| 74HCT4510 | uncategorized/spice_complete/dig874.lib | adc_bridge, d_and, d_buffer, d_dff, d_nand, d_nor, d_or, dac_bridge | constraint, dff, logicexp, pindly | 9 / 5 | completed | 76 | 1239 | 135 |
| 74HCT4516 | uncategorized/spice_complete/dig874.lib | adc_bridge, d_and, d_buffer, d_dff, d_nand, d_nor, d_or, d_xnor, d_xor, dac_bridge | constraint, dff, logicexp, pindly | 9 / 5 | completed | 75 | 1209 | 100 |
| 74HCT4518 | uncategorized/spice_complete/dig874.lib | adc_bridge, d_and, d_buffer, d_dff, d_or, d_xor, dac_bridge | constraint, dff, logicexp, pindly | 3 / 4 | completed | 27 | 744 | 0 |
| 74HCT4543 | uncategorized/spice_complete/dig874.lib | adc_bridge, d_and, d_buffer, d_dlatch, d_nand, d_nor, d_xor, dac_bridge | constraint, dltch, logicexp, pindly | 7 / 7 | completed | 48 | 1074 | 61 |
| 100117 | uncategorized/spice_complete/ecl.lib | bidi_bridge, d_and, d_buffer, d_inverter, d_or, d_pulldown, dac_bridge | inv, oa, pindly, pulldn | 5 / 2 | completed | 11 | 1170 | 83 |
| 100135 | uncategorized/spice_complete/ecl.lib | bidi_bridge, d_buffer, d_inverter, d_jkff, d_pulldown, dac_bridge | bufa, inva, jkff, pulldn | 5 / 2 | completed | 12 | 1079 | 88 |
| 100175 | uncategorized/spice_complete/ecl.lib | bidi_bridge, d_buffer, d_dlatch, d_nor, d_pulldown, dac_bridge | constraint, dltch, logicexp, pindly, pulldn | 8 / 5 | completed | 25 | 1134 | 65 |
| 100301 | uncategorized/spice_complete/ecl.lib | bidi_bridge, d_buffer, d_inverter, d_or, d_pulldown, dac_bridge | buf, inv, or, pulldn | 5 / 2 | completed | 8 | 974 | 35 |
| 10107 | uncategorized/spice_complete/ecl.lib | bidi_bridge, d_buffer, d_inverter, d_pulldown, d_xor, dac_bridge | buf, inv, pulldn, xor | 2 / 2 | completed | 5 | 995 | 144 |
| 10164 | uncategorized/spice_complete/ecl.lib | bidi_bridge, d_buffer, d_nor, d_or, d_pulldown, dac_bridge | logicexp, pindly, pulldn | 12 / 1 | completed | 23 | 1063 | 36 |
| 10165 | uncategorized/spice_complete/ecl.lib | bidi_bridge, d_and, d_buffer, d_dlatch, d_or, d_pulldown, dac_bridge | dltch, logicexp, pulldn | 9 / 4 | completed | 31 | 1154 | 59 |
| 10166 | uncategorized/spice_complete/ecl.lib | bidi_bridge, d_and, d_buffer, d_nor, d_or, d_pulldown, d_xor, dac_bridge | logicexp, pindly, pulldn | 11 / 2 | completed | 32 | 1215 | 81 |
| 10195 | uncategorized/spice_complete/ecl.lib | bidi_bridge, d_buffer, d_pulldown, d_xnor, dac_bridge | nxora, pindly, pulldn | 7 / 6 | completed | 19 | 1607 | 235 |
| 10212 | uncategorized/spice_complete/ecl.lib | bidi_bridge, d_buffer, d_inverter, d_nor, d_pulldown, dac_bridge | bufa, inv, nor, pulldn | 3 / 3 | completed | 7 | 1005 | 78 |

## Regeneration and notes

- Build: `python3 tools/digital_transient_set.py build` (see its docstring), then run
  `tools/check_trace_build.py` over the decks with `--corpus <KiCad Models>`; decks use
  the `__KICAD_MODELS_ROOT__` token for the corpus path.
- Eight parts come from `dig167.lib`, which carries its own `.TRAN` card. With it ngspice 47
  runs a second transient and writes a corrupted raw file, so those decks include
  `libs/dig167.no_analysis.lib`, a copy with the analysis cards commented out. The other
  libraries are used unchanged.
- 16 decks complete with `ERROR parsing logicexp` / `expect_token` lines from their
  libraries; ngspice 47 still reaches the stop time.
