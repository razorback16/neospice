# Analog baseline: failure to success

Decks of the frozen analog baseline (`analog-baseline.json`) that failed when it
was frozen and now complete. Each one is listed with its comparison against
ngspice 47 (the checksum-pinned reference, `ngspice -n -D ngbehavior=psa -b in.cir
-r op.raw`), from `tools/compare_digital_reference.py` over the digital reference
set (`docs/evidence/corpus/2026-12-digital-reference/reference.jsonl` and its
event-history traces).

Cause: the XSPICE event engine elaborates the digital code models of `A` cards
(`src/event/elaborate.hpp`, with the automatic bridges of `evtcheck_nodes.c`), so
these `.op` decks, which stopped with the A-device refusal, now run. An exact
match has the same raw-file column labels in the same order, every analog value
within the DC tolerances of `tools/compare_kicad_models.py`, and every event node
value, strength, op flag and step identical to the ngspice 47 history.

| Deck key | Library | Part | ngspice 47 comparison |
|---|---|---|---|
| `kicad/case-v1-098b7e658f665b8894e9e415e3a55a8ef593d32cfec7235cb6d3602f01f7cb3b/isolated_driven` | Digital Logic/54hcxx.lib | 54HC21 | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-098b7e658f665b8894e9e415e3a55a8ef593d32cfec7235cb6d3602f01f7cb3b/primary` | Digital Logic/54hcxx.lib | 54HC21 | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-0b878ff3562598537e0160fa7bbd6e0de31874290a783a77f007ec33b07d1b0d/isolated_driven` | Digital Logic/54hctxx.lib | 54hct04 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-0b878ff3562598537e0160fa7bbd6e0de31874290a783a77f007ec33b07d1b0d/primary` | Digital Logic/54hctxx.lib | 54hct04 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-17bc61cddc84069a656674b797b2f34954b750ff12837b75bbc6bcfe44a28939/isolated_driven` | Digital Logic/54hcxx.lib | 54hc20 | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-17bc61cddc84069a656674b797b2f34954b750ff12837b75bbc6bcfe44a28939/primary` | Digital Logic/54hcxx.lib | 54hc20 | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-17c6be4c94785bcd3fbaac9f344a45f787d67ae509401b2cbe5efead2652d030/isolated_driven` | Digital Logic/54hctxx.lib | 54hct08 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-17c6be4c94785bcd3fbaac9f344a45f787d67ae509401b2cbe5efead2652d030/primary` | Digital Logic/54hctxx.lib | 54hct08 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-2282b3f367f2576a6cfc7026e453fb621ce5fb008cadb08f7d74eefbce325067/isolated_driven` | Digital Logic/74fxx.lib | MC74F02 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-2282b3f367f2576a6cfc7026e453fb621ce5fb008cadb08f7d74eefbce325067/primary` | Digital Logic/74fxx.lib | MC74F02 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-22f19e95d5ffa702d5ac78a818a7bd1dfeb05ab9cf935672c6621a5e38233550/isolated_driven` | Digital Logic/54ALS.lib | 54ALS00A | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-22f19e95d5ffa702d5ac78a818a7bd1dfeb05ab9cf935672c6621a5e38233550/primary` | Digital Logic/54ALS.lib | 54ALS00A | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-24f672b1666e19169d6439bc54efd9691691eb382a2c27d5a28aae4317e8b72a/isolated_driven` | Digital Logic/54hcxx.lib | 54hc08 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-24f672b1666e19169d6439bc54efd9691691eb382a2c27d5a28aae4317e8b72a/primary` | Digital Logic/54hcxx.lib | 54hc08 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-271db5b230e5ae35d307416dc243b323ff513438fd8e4a7e7a74646e65488850/isolated_driven` | Digital Logic/74fxx.lib | MC74F00 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-271db5b230e5ae35d307416dc243b323ff513438fd8e4a7e7a74646e65488850/primary` | Digital Logic/74fxx.lib | MC74F00 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-284d69a8a2012bfbe9bcd8007354ca4392d1b628161db91bfdcefc7f9912fe66/isolated_driven` | Digital Logic/54ALS.lib | 54ALS109A | exact match: 11 analog columns within DC tolerance, 10 event nodes identical |
| `kicad/case-v1-284d69a8a2012bfbe9bcd8007354ca4392d1b628161db91bfdcefc7f9912fe66/primary` | Digital Logic/54ALS.lib | 54ALS109A | exact match: 9 analog columns within DC tolerance, 10 event nodes identical |
| `kicad/case-v1-30e13f222a874c3ed122a4e076482838c62ec5aaad2fe1ea6ae0b897ec7501c2/isolated_driven` | Digital Logic/54fxx.lib | MC54F02 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-30e13f222a874c3ed122a4e076482838c62ec5aaad2fe1ea6ae0b897ec7501c2/primary` | Digital Logic/54fxx.lib | MC54F02 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-3221ed33b47b48e00c49beb22b856212eebfd664a3a675b98ffda646f26604e7/isolated_driven` | Digital Logic/54ALS.lib | 54ALS86 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-3221ed33b47b48e00c49beb22b856212eebfd664a3a675b98ffda646f26604e7/primary` | Digital Logic/54ALS.lib | 54ALS86 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-33fa4f5f423d979e8d054355cedbb562470b663626ed210dd22ec72af72e8895/isolated_driven` | Digital Logic/74fxx.lib | MC74F08 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-33fa4f5f423d979e8d054355cedbb562470b663626ed210dd22ec72af72e8895/primary` | Digital Logic/74fxx.lib | MC74F08 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-359ce424efdaadefc5e99b3e8e03d517fc8dd75449b6a6b23946fb1faeed83eb/isolated_driven` | Digital Logic/54ALS.lib | 54ALS08 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-359ce424efdaadefc5e99b3e8e03d517fc8dd75449b6a6b23946fb1faeed83eb/primary` | Digital Logic/54ALS.lib | 54ALS08 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-3d8b4559b690b41ccd7ebe4ac298bb9a7086d7a7a77c848bcbd2bca4f6ce00cc/isolated_driven` | Digital Logic/54hcxx.lib | 54hc10 | exact match: 7 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-3d8b4559b690b41ccd7ebe4ac298bb9a7086d7a7a77c848bcbd2bca4f6ce00cc/primary` | Digital Logic/54hcxx.lib | 54hc10 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-3e62a8006c500cff802af15908de067ead6d00fdc39425ea4297138aa50e151d/isolated_driven` | Digital Logic/54hctxx.lib | 54HCT139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-3e62a8006c500cff802af15908de067ead6d00fdc39425ea4297138aa50e151d/primary` | Digital Logic/54hctxx.lib | 54HCT139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-4021ddccc6ca583d9511bbdd5a1fc450c9478ce7c6461031469acac2dda8db44/isolated_driven` | Digital Logic/54ALS.lib | 54ALS37A | exact match: 6 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-4021ddccc6ca583d9511bbdd5a1fc450c9478ce7c6461031469acac2dda8db44/primary` | Digital Logic/54ALS.lib | 54ALS37A | exact match: 4 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-4032a901084127572c7cf0dd6a7f22d4e37219456c533be1198a370b967345f7/isolated_driven` | Digital Logic/54hcxx.lib | 54hc74 | exact match: 10 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-4032a901084127572c7cf0dd6a7f22d4e37219456c533be1198a370b967345f7/primary` | Digital Logic/54hcxx.lib | 54hc74 | exact match: 8 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-412840b2b84ac4d0b1cae4e5ec6eaf8790a4da2a552efb8e9ee9df6524a8b9ae/isolated_driven` | Digital Logic/74fxx.lib | MC74F86 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-412840b2b84ac4d0b1cae4e5ec6eaf8790a4da2a552efb8e9ee9df6524a8b9ae/primary` | Digital Logic/74fxx.lib | MC74F86 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-415cc93b81fe4c5554e8beebe0d8c1ba57ac5469eb8d9f6b5e260d35f33425d5/isolated_driven` | Digital Logic/54ALS.lib | 54ALS32 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-415cc93b81fe4c5554e8beebe0d8c1ba57ac5469eb8d9f6b5e260d35f33425d5/primary` | Digital Logic/54ALS.lib | 54ALS32 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-417b40c13e859236fd5fd78e34d5306de3c6fdea396b1d5556d1f35d70e5b99b/isolated_driven` | Digital Logic/74fxx.lib | MC74F11 | exact match: 7 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-417b40c13e859236fd5fd78e34d5306de3c6fdea396b1d5556d1f35d70e5b99b/primary` | Digital Logic/74fxx.lib | MC74F11 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-4760db7f4e235ef25c39caaacad9cb35df419873d1d28314e5ac46737c364c3a/isolated_driven` | Digital Logic/54ALS.lib | 54ALS04B | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-4760db7f4e235ef25c39caaacad9cb35df419873d1d28314e5ac46737c364c3a/primary` | Digital Logic/54ALS.lib | 54ALS04B | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-4e5dac5f5efe5924b254f674ebd1239713954352a67e9d6333f3a57494a42e1d/isolated_driven` | Digital Logic/54hcxx.lib | 54hc126 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-4e5dac5f5efe5924b254f674ebd1239713954352a67e9d6333f3a57494a42e1d/primary` | Digital Logic/54hcxx.lib | 54hc126 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-52d8e5cbcbbab246d34b3b753a4fa97810b8b6710ed42a0065dbbd4cbd5ce7ea/isolated_driven` | Digital Logic/54ALS.lib | 54ALS33A | exact match: 6 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-52d8e5cbcbbab246d34b3b753a4fa97810b8b6710ed42a0065dbbd4cbd5ce7ea/primary` | Digital Logic/54ALS.lib | 54ALS33A | exact match: 4 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-5b4ad75109b2dc71d377304ca3f0af831d412718fda6cd6ad9156f1f866d04d9/isolated_driven` | Digital Logic/54hcxx.lib | 54hc11 | exact match: 7 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-5b4ad75109b2dc71d377304ca3f0af831d412718fda6cd6ad9156f1f866d04d9/primary` | Digital Logic/54hcxx.lib | 54hc11 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-5ba2427fa8d9fef54ad0bd376e1fcdcf187fb275a899cd0aa5fac3d59a0c0abd/isolated_driven` | Digital Logic/54hcxx.lib | 54hc05 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-5ba2427fa8d9fef54ad0bd376e1fcdcf187fb275a899cd0aa5fac3d59a0c0abd/primary` | Digital Logic/54hcxx.lib | 54hc05 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-5c333d32b348cebf24d739de9dc461206cab72fdc4da880d6d1faa6392a3638e/isolated_driven` | Digital Logic/54hctxx.lib | 54hct02 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-5c333d32b348cebf24d739de9dc461206cab72fdc4da880d6d1faa6392a3638e/primary` | Digital Logic/54hctxx.lib | 54hct02 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-5d622c2c100619b3adce154edd0db04fee42616cbd537539fc9d68c51ffc6533/isolated_driven` | Digital Logic/74fxx.lib | MC74F109 | exact match: 11 analog columns within DC tolerance, 10 event nodes identical |
| `kicad/case-v1-5d622c2c100619b3adce154edd0db04fee42616cbd537539fc9d68c51ffc6533/primary` | Digital Logic/74fxx.lib | MC74F109 | exact match: 9 analog columns within DC tolerance, 10 event nodes identical |
| `kicad/case-v1-5f3ccd76f7bf66a81b6dfa4a038df31e2b3a44c218da77d2b09df38ba64cca0d/isolated_driven` | Digital Logic/54hcxx.lib | 54hc86 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-5f3ccd76f7bf66a81b6dfa4a038df31e2b3a44c218da77d2b09df38ba64cca0d/primary` | Digital Logic/54hcxx.lib | 54hc86 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-6295bde7ea9cf9cfd3d55ae236da115b3ac0ec5f94eb6a3b5f5ea531c15b486c/isolated_driven` | Digital Logic/54fxx.lib | MC54F74 | exact match: 10 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-6295bde7ea9cf9cfd3d55ae236da115b3ac0ec5f94eb6a3b5f5ea531c15b486c/primary` | Digital Logic/54fxx.lib | MC54F74 | exact match: 8 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-697c449c9e4a6ccbdcb965a4036ee578148698cb0287af03f14eac92df07f2a8/isolated_driven` | Digital Logic/54fxx.lib | MC54F139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-697c449c9e4a6ccbdcb965a4036ee578148698cb0287af03f14eac92df07f2a8/primary` | Digital Logic/54fxx.lib | MC54F139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-6b8b893366d0e78b9f5421d2ba73903899628b67fb081775716d183949602fae/isolated_driven` | Digital Logic/54fxx.lib | MC54F32 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-6b8b893366d0e78b9f5421d2ba73903899628b67fb081775716d183949602fae/primary` | Digital Logic/54fxx.lib | MC54F32 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-6cbe4f2620d1b713df7989a648dc87bbf39f5494b88dbabfad9539ccd83b08db/isolated_driven` | Digital Logic/74fxx.lib | MC74F20 | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-6cbe4f2620d1b713df7989a648dc87bbf39f5494b88dbabfad9539ccd83b08db/primary` | Digital Logic/74fxx.lib | MC74F20 | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-6e7de2617976688ecb9978475b4e7befc54091a4ff69ab06b22176272d90754e/isolated_driven` | Digital Logic/54hcxx.lib | 54hc02 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-6e7de2617976688ecb9978475b4e7befc54091a4ff69ab06b22176272d90754e/primary` | Digital Logic/54hcxx.lib | 54hc02 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-6fe058c425a585c2311abbaa849f19bf1c4d4b3aee73d8e9b56ecbdc8276bcca/isolated_driven` | Digital Logic/54ALS.lib | 54ALS11A | exact match: 7 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-6fe058c425a585c2311abbaa849f19bf1c4d4b3aee73d8e9b56ecbdc8276bcca/primary` | Digital Logic/54ALS.lib | 54ALS11A | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-7327ac9a63ce08e51bb636d62ef21317ace2fd83004c70fd7028ba8658494325/isolated_driven` | Digital Logic/74fxx.lib | MC74F10 | exact match: 7 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-7327ac9a63ce08e51bb636d62ef21317ace2fd83004c70fd7028ba8658494325/primary` | Digital Logic/74fxx.lib | MC74F10 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-79a671af7c0223d0afd963492577265a7afc1528161b9f660af06cb5efd11f1b/isolated_driven` | Digital Logic/54hcxx.lib | 54hc04 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-79a671af7c0223d0afd963492577265a7afc1528161b9f660af06cb5efd11f1b/primary` | Digital Logic/54hcxx.lib | 54hc04 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-7e3c71b219af40671478f6038c263012844b5678cfa270214aa53658b5d7a733/isolated_driven` | Digital Logic/54hcxx.lib | 54HC27 | exact match: 7 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-7e3c71b219af40671478f6038c263012844b5678cfa270214aa53658b5d7a733/primary` | Digital Logic/54hcxx.lib | 54HC27 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-7fab1a6c5ac72ebee650939c0ed52c12af57f22ef8ee209bd9227a7f208a6c33/isolated_driven` | Digital Logic/54actxx.lib | 54act139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-7fab1a6c5ac72ebee650939c0ed52c12af57f22ef8ee209bd9227a7f208a6c33/primary` | Digital Logic/54actxx.lib | 54act139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-8493ccab2d00f571e32cd2da7bee5d6c8546a838b3713a9f972efac1c2deb21a/isolated_driven` | Digital Logic/54fxx.lib | MC54F20 | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-8493ccab2d00f571e32cd2da7bee5d6c8546a838b3713a9f972efac1c2deb21a/primary` | Digital Logic/54fxx.lib | MC54F20 | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-84940b0846c2bc2c6a61ece3094c81df126ac853ace23ff283c1e6030c7c02eb/isolated_driven` | Digital Logic/54hctxx.lib | 54hct74 | exact match: 10 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-84940b0846c2bc2c6a61ece3094c81df126ac853ace23ff283c1e6030c7c02eb/primary` | Digital Logic/54hctxx.lib | 54hct74 | exact match: 8 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-89aff6d012a6dcc7531b38fccb7ab0d01b4a3f0d540f2ef8e4b170ff83bb51bd/isolated_driven` | Digital Logic/54fxx.lib | MC54F00 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-89aff6d012a6dcc7531b38fccb7ab0d01b4a3f0d540f2ef8e4b170ff83bb51bd/primary` | Digital Logic/54fxx.lib | MC54F00 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-89e3967cf494610e62a47a8a894e3d163a6e5cb2700a039c6f54a9b39527f3e4/isolated_driven` | Digital Logic/54hctxx.lib | 54hct32 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-89e3967cf494610e62a47a8a894e3d163a6e5cb2700a039c6f54a9b39527f3e4/primary` | Digital Logic/54hctxx.lib | 54hct32 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-922e33d8cc7f43dae089cd00b34978c5befb7a8c57b338f99c7e163c221c7fc0/isolated_driven` | Digital Logic/54hctxx.lib | 54HCT14 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-922e33d8cc7f43dae089cd00b34978c5befb7a8c57b338f99c7e163c221c7fc0/primary` | Digital Logic/54hctxx.lib | 54HCT14 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-9b064b7b6952ab416906b35ff0194c6a0ac4fc033d18c3bb1ca4e248fb93f10c/isolated_driven` | Digital Logic/54hctxx.lib | 54hct00 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-9b064b7b6952ab416906b35ff0194c6a0ac4fc033d18c3bb1ca4e248fb93f10c/primary` | Digital Logic/54hctxx.lib | 54hct00 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-9f54cf37e44ccf69a103ccb9196c7be8ad43f1b4ff5d6f9dd2ce45f9500d9c97/isolated_driven` | Digital Logic/54ALS.lib | 54ALS27 | exact match: 7 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-9f54cf37e44ccf69a103ccb9196c7be8ad43f1b4ff5d6f9dd2ce45f9500d9c97/primary` | Digital Logic/54ALS.lib | 54ALS27 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-9fe9dedd25cfae5e1dbf68d009d8a138a9add3968e170f504977ac01e0d4a2b2/isolated_driven` | Digital Logic/54fxx.lib | MC54F08 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-9fe9dedd25cfae5e1dbf68d009d8a138a9add3968e170f504977ac01e0d4a2b2/primary` | Digital Logic/54fxx.lib | MC54F08 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-a3cec3915fd1a7509d74e62aec76e4ce19762f2c6f16b8f3f38f47e0e98745f1/isolated_driven` | Digital Logic/54hcxx.lib | 54hc125 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-a3cec3915fd1a7509d74e62aec76e4ce19762f2c6f16b8f3f38f47e0e98745f1/primary` | Digital Logic/54hcxx.lib | 54hc125 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-a478838d85ec5e6dc44ebd366125c065c675ece2e6dbb1ec88da79262ec2a11b/isolated_driven` | Digital Logic/54hcxx.lib | 54hc32 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-a478838d85ec5e6dc44ebd366125c065c675ece2e6dbb1ec88da79262ec2a11b/primary` | Digital Logic/54hcxx.lib | 54hc32 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-a6b69036d0f96b3ac1bd79099589becc4b3cacaf91bf4fdec7e1d18a04f9c865/isolated_driven` | Digital Logic/54hcxx.lib | 54hc03 | exact match: 6 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-a6b69036d0f96b3ac1bd79099589becc4b3cacaf91bf4fdec7e1d18a04f9c865/primary` | Digital Logic/54hcxx.lib | 54hc03 | exact match: 4 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-a6bc6d3c6093665d062620ba3c245445ff6909891cf5b2a74286125dffeeb765/isolated_driven` | Digital Logic/54actxx.lib | 54act00 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-a6bc6d3c6093665d062620ba3c245445ff6909891cf5b2a74286125dffeeb765/primary` | Digital Logic/54actxx.lib | 54act00 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-b44ae4f79c512ff35757f4afbb17d06762ae93ae7d909de2f688b1c4115065a7/isolated_driven` | Digital Logic/54ALS.lib | 54ALS05A | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-b44ae4f79c512ff35757f4afbb17d06762ae93ae7d909de2f688b1c4115065a7/primary` | Digital Logic/54ALS.lib | 54ALS05A | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-b4a766f1d2f5991ca7e7794a37d4b901daf2362fc8bf21ad1e4f159145f4f894/isolated_driven` | Digital Logic/54ALS.lib | 54ALS21A | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-b4a766f1d2f5991ca7e7794a37d4b901daf2362fc8bf21ad1e4f159145f4f894/primary` | Digital Logic/54ALS.lib | 54ALS21A | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-b4c175685a19eda7678151c591742cdae519d1c4eed8d68be04fadafc596b214/isolated_driven` | Digital Logic/54hcxx.lib | 54hc00 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-b4c175685a19eda7678151c591742cdae519d1c4eed8d68be04fadafc596b214/primary` | Digital Logic/54hcxx.lib | 54hc00 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-b624b0b0c5de0d15614f7925ba3c0b1d72ae125fd78d9dac5d37598b646592c1/isolated_driven` | Digital Logic/74fxx.lib | MC74F04 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-b624b0b0c5de0d15614f7925ba3c0b1d72ae125fd78d9dac5d37598b646592c1/primary` | Digital Logic/74fxx.lib | MC74F04 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-b7a1e5a752b51c39901f6ae206063cd214566bae5b4a96143c041b6772c04828/isolated_driven` | Digital Logic/54hcxx.lib | 54HC139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-b7a1e5a752b51c39901f6ae206063cd214566bae5b4a96143c041b6772c04828/primary` | Digital Logic/54hcxx.lib | 54HC139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-bbedf9fe8e59ba1035875202cdd6585e6237f80365fe88843d8ba82a655924fd/isolated_driven` | Digital Logic/54ALS.lib | 54ALS139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-bbedf9fe8e59ba1035875202cdd6585e6237f80365fe88843d8ba82a655924fd/primary` | Digital Logic/54ALS.lib | 54ALS139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-bc5414bc3e55ebfba6cf90e2c315793b532a818f2c0add2d265cd8233b46cfa5/isolated_driven` | Digital Logic/54fxx.lib | MC54F11 | exact match: 7 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-bc5414bc3e55ebfba6cf90e2c315793b532a818f2c0add2d265cd8233b46cfa5/primary` | Digital Logic/54fxx.lib | MC54F11 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-be86344e15ae8172c1beefb25a3c5eded747d1f9f95631d891f891dff7a5d7f2/isolated_driven` | Digital Logic/54ALS.lib | 54ALS03B | exact match: 6 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-be86344e15ae8172c1beefb25a3c5eded747d1f9f95631d891f891dff7a5d7f2/primary` | Digital Logic/54ALS.lib | 54ALS03B | exact match: 4 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-c72a6b74bc979f25fc178e8dcae9fef201448546f5b3b4ab5428e4bdb1ff1b0c/isolated_driven` | Digital Logic/54actxx.lib | 54act109 | exact match: 11 analog columns within DC tolerance, 10 event nodes identical |
| `kicad/case-v1-c72a6b74bc979f25fc178e8dcae9fef201448546f5b3b4ab5428e4bdb1ff1b0c/primary` | Digital Logic/54actxx.lib | 54act109 | exact match: 9 analog columns within DC tolerance, 10 event nodes identical |
| `kicad/case-v1-c89107cdf62d37b8601daf6f675ed677fc7ae6f6b261b98b3eb63dde87c50ebe/isolated_driven` | Digital Logic/54fxx.lib | MC54F109 | exact match: 11 analog columns within DC tolerance, 10 event nodes identical |
| `kicad/case-v1-c89107cdf62d37b8601daf6f675ed677fc7ae6f6b261b98b3eb63dde87c50ebe/primary` | Digital Logic/54fxx.lib | MC54F109 | exact match: 9 analog columns within DC tolerance, 10 event nodes identical |
| `kicad/case-v1-c8b647f5398267181352a2ba192cd58d4b6431864f64214c72d75551b30459c7/isolated_driven` | Digital Logic/54fxx.lib | MC54F86 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-c8b647f5398267181352a2ba192cd58d4b6431864f64214c72d75551b30459c7/primary` | Digital Logic/54fxx.lib | MC54F86 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-ca0b1a6932a0fc235b3e5c843f802675e5bb42ab6a588b42200caf308bb07f1a/isolated_driven` | Digital Logic/54fxx.lib | MC54F04 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-ca0b1a6932a0fc235b3e5c843f802675e5bb42ab6a588b42200caf308bb07f1a/primary` | Digital Logic/54fxx.lib | MC54F04 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-ca5027fd914a09fd71f1e884ab293f679047fb5125b38dd96f8ad534502b6c91/isolated_driven` | Digital Logic/54ALS.lib | 54ALS09 | exact match: 6 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-ca5027fd914a09fd71f1e884ab293f679047fb5125b38dd96f8ad534502b6c91/primary` | Digital Logic/54ALS.lib | 54ALS09 | exact match: 4 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-cad0f75fe703e8ce98c2461247cc7cc693c6d9c0f7ec28be0a617eb025f91750/isolated_driven` | Digital Logic/54actxx.lib | 54act174 | exact match: 22 analog columns within DC tolerance, 21 event nodes identical |
| `kicad/case-v1-cad0f75fe703e8ce98c2461247cc7cc693c6d9c0f7ec28be0a617eb025f91750/primary` | Digital Logic/54actxx.lib | 54act174 | exact match: 20 analog columns within DC tolerance, 21 event nodes identical |
| `kicad/case-v1-d57c477b0e6189db9ee4c451c6c4dbdc01bef49e166f18794d3d332db7444421/isolated_driven` | Digital Logic/74fxx.lib | MC74F74 | exact match: 10 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-d57c477b0e6189db9ee4c451c6c4dbdc01bef49e166f18794d3d332db7444421/primary` | Digital Logic/74fxx.lib | MC74F74 | exact match: 8 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-d5bcc2f9af0f43e7d8d632f3f474461de630ea5c85dd7d674fb7f284b808ab19/isolated_driven` | Digital Logic/74fxx.lib | MC74F139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-d5bcc2f9af0f43e7d8d632f3f474461de630ea5c85dd7d674fb7f284b808ab19/primary` | Digital Logic/74fxx.lib | MC74F139 | exact match: 13 analog columns within DC tolerance, 14 event nodes identical |
| `kicad/case-v1-d657b918e849673dfb920e828348fbaa682b29d648706fe5d393dcb2f23ea347/isolated_driven` | Digital Logic/74fxx.lib | MC74F32 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-d657b918e849673dfb920e828348fbaa682b29d648706fe5d393dcb2f23ea347/primary` | Digital Logic/74fxx.lib | MC74F32 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-dba2c88e5c107dc4a78b0a21ce5f3bc0df07e07e7a4d285fd241d08aab0fb4ed/isolated_driven` | Digital Logic/54hctxx.lib | 54hct125 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-dba2c88e5c107dc4a78b0a21ce5f3bc0df07e07e7a4d285fd241d08aab0fb4ed/primary` | Digital Logic/54hctxx.lib | 54hct125 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-dc696bc0e98a63a108af846bd5bc66dfd3fad7f928870010d8c1ce653659a23b/isolated_driven` | Digital Logic/54ALS.lib | 54ALS02A | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-dc696bc0e98a63a108af846bd5bc66dfd3fad7f928870010d8c1ce653659a23b/primary` | Digital Logic/54ALS.lib | 54ALS02A | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-e1ac7eff1556f48d523769416cacd78ebeb6bd0e6f622476e51c56c3f3370c43/isolated_driven` | Digital Logic/54ALS.lib | 54ALS38A | exact match: 6 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-e1ac7eff1556f48d523769416cacd78ebeb6bd0e6f622476e51c56c3f3370c43/primary` | Digital Logic/54ALS.lib | 54ALS38A | exact match: 4 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-e3e91cab9d3c3f03b209315c2a6b268a55b91adf8bac9e369d6f652efdd3c556/isolated_driven` | Digital Logic/54ALS.lib | 54ALS74A | exact match: 10 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-e3e91cab9d3c3f03b209315c2a6b268a55b91adf8bac9e369d6f652efdd3c556/primary` | Digital Logic/54ALS.lib | 54ALS74A | exact match: 8 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-e4bd5c3aff6486ad377a0a1629b12c53c40365f3b9e6042eaabc3418c18c8ae0/isolated_driven` | Digital Logic/54hcxx.lib | 54HC14 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-e4bd5c3aff6486ad377a0a1629b12c53c40365f3b9e6042eaabc3418c18c8ae0/primary` | Digital Logic/54hcxx.lib | 54HC14 | exact match: 4 analog columns within DC tolerance, 2 event nodes identical |
| `kicad/case-v1-e53db8ba0e5c8320419318105f3a322f87677bc22bb54065f10a1873fe3f0d6e/isolated_driven` | Digital Logic/54hcxx.lib | 54hc132 | exact match: 6 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-e53db8ba0e5c8320419318105f3a322f87677bc22bb54065f10a1873fe3f0d6e/primary` | Digital Logic/54hcxx.lib | 54hc132 | exact match: 4 analog columns within DC tolerance, 3 event nodes identical |
| `kicad/case-v1-e61376e1bbc387d631f9df44e2e9a3bb34f9548edd5130160ed093a7d527376b/isolated_driven` | Digital Logic/54ALS.lib | 54ALS20A | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-e61376e1bbc387d631f9df44e2e9a3bb34f9548edd5130160ed093a7d527376b/primary` | Digital Logic/54ALS.lib | 54ALS20A | exact match: 9 analog columns within DC tolerance, 5 event nodes identical |
| `kicad/case-v1-e6c1647159a8d317a24637b7630e6b982224e0cfe36207f365c8ea327037c377/isolated_driven` | Digital Logic/54ALS.lib | 54ALS10A | exact match: 7 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-e6c1647159a8d317a24637b7630e6b982224e0cfe36207f365c8ea327037c377/primary` | Digital Logic/54ALS.lib | 54ALS10A | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-f57f2d53b9fdd5542f7e6742173beef0fcaeda3c73072028c7f8a447687615fe/isolated_driven` | Digital Logic/54fxx.lib | MC54F10 | exact match: 7 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-f57f2d53b9fdd5542f7e6742173beef0fcaeda3c73072028c7f8a447687615fe/primary` | Digital Logic/54fxx.lib | MC54F10 | exact match: 5 analog columns within DC tolerance, 4 event nodes identical |
| `kicad/case-v1-fc466e3840ac79b3ef71f70f46295c34bd89bf5fca536d1dd28b700b9c441956/isolated_driven` | Digital Logic/54actxx.lib | 54act74 | exact match: 10 analog columns within DC tolerance, 6 event nodes identical |
| `kicad/case-v1-fc466e3840ac79b3ef71f70f46295c34bd89bf5fca536d1dd28b700b9c441956/primary` | Digital Logic/54actxx.lib | 54act74 | exact match: 8 analog columns within DC tolerance, 6 event nodes identical |
