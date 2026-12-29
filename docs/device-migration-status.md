# Device integration and migration

The [capabilities guide](capabilities.md) lists
implemented devices. The generated [support matrix](support-matrix.md) records
which device/analysis combinations have reference tests.

## Current implementations

The native engine includes passives, independent and controlled sources,
behavioral sources, switches, and transmission lines. Semiconductor adapters
include diode, BJT, VBIC, JFET/JFET2, MES, HFET1/2, MOS1/2/3/6/9, BSIM1, BSIM2, BSIM3v32,
include diode, BJT, VBIC, HICUM level 2, JFET/JFET2, MES, HFET1/2, MOS1/2/3/6/9, BSIM3v32,
BSIM3, BSIM3v0, BSIM3v1, BSIM4, BSIM4v5, BSIM4v6, BSIM4v7, BSIMSOI, HiSIM2, HiSIM_HV 1.x and 2.x, and VDMOS.

A source directory does not certify every option or analysis.
Use [VBIC notes](vbic-compatibility.md) and [model-card compatibility](model-card-compatibility.md)
for detailed adapter behavior.

## Integration structure

- `src/devices/<device>/` contains translated routines, the model-card adapter,
  compatibility shim, and its CMake object target.
- `src/devices/device.hpp` defines the engine-facing device interface.
- The device registry handles parser and builder integration.
- `tests/devices/<device>/` contains model and reference tests.
- `tools/descriptors/` contains migration configuration.
- `tools/ngspice_migrate/` implements translation and support-file generation.

Shared helpers include `ucb_compat.hpp`, `ucb_utils.hpp`, `ucb_device_init.hpp`,
and `model_card_utils.hpp`. Preserve model ownership, state offsets, matrix
pointers, and temperature preparation when changing an adapter.

## Migration workflow

1. Obtain and verify the [pinned ngspice 47 source](ngspice47-reference.md).
2. Inspect the upstream model, license headers, and matching descriptor.
3. Generate into a separate output directory for review.
4. Check the shim and adapter against the actual upstream routines.
5. Add analytical and ngspice 47 comparisons for supported analyses and options.
6. Run migration roundtrip tests and regenerate the support matrix.

From the repository root, inspect the command interface with:

```sh
PYTHONPATH=tools python3 -m ngspice_migrate --help
```

The command takes a descriptor, the upstream **device source directory**, and
an output directory. `--dry-run` reports generated files without writing them.
Generation is a starting point. It does not establish correctness or complete
an adapter's manual integration.

The tooling suite checks 18 automatic descriptors and the ASRC/LTRA manual
metadata. Those two manual implementations reject automatic generation.
JFET level 1 is native and has no migration descriptor. `jfet2.yaml` describes
the separate level 2 model. See [tooling setup](building.md#python-and-tooling-development).

## Translation status against ngspice 47

The tables give, for each translated file, the upstream file, whether
neospice follows ngspice 47, and what is not ported. The linear controlled
sources are native code. The diode is described in
[diode and CoolMOS findings](diode-coolmos-investigation.md) and VDMOS in
[VDMOS compatibility](vdmos-compatibility.md).

- **47**: neospice follows ngspice 47. A note in parentheses names the model
  version or says that only outputs or messages differ.
- **pre-47**: a part still follows ngspice 42.
- **not ported**, **n/a**: neospice has no such feature, or the upstream file
  has no counterpart (logging, KLU bindings).

### Device files

| Device | neospice file | Upstream file | Status | Notes and missing parts |
|---|---|---|---|---|
| BSIM3 | bsim3_devsup.cpp | b3.c | 47 | None. The `icvgs`, `icvds` and `icvbs` instance entries and the `vgsr_max`, `vgdr_max`, `vgbr_max`, `vbsr_max` and `vbdr_max` model entries are ported; the `vtho` aliases are `IOPR` |
| BSIM3 | bsim3_setup.cpp, bsim3_temp.cpp, bsim3_load.cpp, bsim3_mpar.cpp, bsim3_def.hpp | b3set.c, b3temp.c, b3ld.c, b3mpar.c, bsim3def.h | 47 | None. Generated from 47 with the migrator. Setup creates the internal drain/source nodes when the `ACM_SourceDrainResistances` resistance is nonzero, the load skips charge integration under `MODEDCTRANCURVE` (b3ld.c:2816), and `NGATE` is scaled only above 1.000001e24 |
| BSIM3 | bsim3_check.cpp | b3check.c | 47 (logic) | None in the checks. Rds is zeroed only for `RDSW` < 0 or 0 < rds0 < 0.001 ohm. Messages go to stderr; the `b3v33check.log` file is not written |
| BSIM3 | bsim3_shim.cpp | devsup.c | 47 | None. `ACM_SourceDrainResistances`, `ACM_saturationCurrents` and `ACM_junctionCapacitances` are copied from 47, so `ACM` > 0 decks run as in 47 |
| BSIM3v32 | bsim3v32_setup.cpp, bsim3v32_temp.cpp, bsim3v32_load.cpp, bsim3v32_mpar.cpp, bsim3v32_param.cpp, bsim3v32_devsup.cpp, bsim3v32_def.hpp | b3v32set.c, b3v32temp.c, b3v32ld.c, b3v32mpar.c, b3v32par.c, b3v32.c, bsim3v32def.h | 47 | None. Generated from 47 with the migrator. Setup matches the version by prefix (`strncmp`), applies `LMLT` to every instance length and creates the internal drain/source nodes when the `ACM_SourceDrainResistances` resistance is nonzero. The load uses the version switches for the drain sidewall and the ACM junction capacitances and skips charge integration under `MODEDCTRANCURVE` (b3v32ld.c:3126). `NGATE` is scaled only above 1.000001e24. The tables list `lmlt` and the `vgsr_max` .. `vbdr_max` model entries |
| BSIM3v32 | bsim3v32_model_card.cpp | b3v32mpar.c `BSIM3v32_MOD_VERSION`, inpgval.c `IF_STRING` | 47 | None. The `VERSION` text reaches the model, so 3.2, 3.2.2, 3.2.3 and 3.2.4 select their own branches. Other devices with string model parameters still skip them with a warning |
| BSIM3v32 | bsim3v32_check.cpp | b3v32check.c | 47 (logic) | None in the checks. The version warning uses the 47 prefix match. Messages go to stderr; the `b3v32check.log` file is not written |
| BSIM3v32 | bsim3v32_shim.cpp, bsim3v32_device.cpp | devsup.c, b3v32ask.c | 47 | None. The three devsup.c ACM routines are copied from 47. The `l` query returns L times `LMLT` as `b3v32ask.c` does |
| BSIM4 | bsim4_devsup.cpp, bsim4_param.cpp, bsim4_mpar.cpp, bsim4_geo.cpp, bsim4_temp.cpp, bsim4_load.cpp, bsim4_acld.cpp, bsim4_convtest.cpp, bsim4_getic.cpp, bsim4_def.hpp | b4.c, b4par.c, b4mpar.c, b4geo.c, b4temp.c, b4ld.c, b4acld.c, b4cvtest.c, b4getic.c, bsim4def.h | 47 (BSIM4.8.3) | None. Generated from 47 with the migrator (`tools/descriptors/bsim4.yaml`). The AC admittance comes from the translated `BSIM4acLoad`, so `acnqsMod` is evaluated per frequency. Adapter changes kept: the def header uses plain link fields and no KLU bindings |
| BSIM4 | bsim4_setup.cpp | b4set.c | 47 | None in results. Generated from 47. The default `VERSION` is the literal "4.8.3" (47 `strdup`s it). `noiseAnalGiven` is `CKTnoiseAnalGiven`, set when the deck has a `.noise` analysis, so with `tnoiMod` 1 the S/D prime nodes are created as b4set.c:67-73 does. b4set.c:207 matches "4.8" in its first branch, so every 4.8.x text gives `BSIM4v48intVersion` 483 and the `<= BSIM4v48V480` branches of setup, temperature and noise are never reached; neospice keeps this |
| BSIM4 | bsim4_check.cpp | b4check.c | 47 (logic) | The static model-name gate (b4check.c:50-60) is replaced by a per-model `neoChecked` flag, so each model is checked once. 47 compares only the length of the new name, so it skips a model whose name is a prefix of the last checked name; neospice checks that model |
| BSIM4 | bsim4_device.cpp (noise, query, trunc) | b4noi.c, b4ask.c, b4trunc.c | 47 | None. The noise routine follows b4noi.c 4.8: thermal and shot sources scale by `mult_i*m`, flicker by `mult_fn*m`, and tnoiMod 2 clamps `ctnoi` to [0, 1]. Queries scale currents and conductances by `mult_i*m` and charges and capacitances by `mult_q*m`, and return `mult_i`, `mult_q` and `mult_fn` |
| BSIM3v0 | bsim3v0_setup.cpp, bsim3v0_temp.cpp, bsim3v0_load.cpp, bsim3v0_acld.cpp, bsim3v0_convtest.cpp, bsim3v0_getic.cpp, bsim3v0_mpar.cpp, bsim3v0_param.cpp, bsim3v0_devsup.cpp, bsim3v0_def.hpp | b3v0set.c, b3v0temp.c, b3v0ld.c, b3v0acld.c, b3v0cvtest.c, b3v0getic.c, b3v0mpar.c, b3v0par.c, b3v0.c, bsim3v0def.h | 47 (BSIM3 3.0) | None. Generated from 47 with the migrator (`tools/descriptors/bsim3v0.yaml`). The model has no parameter check and no `VERSION` parameter |
| BSIM3v0 | bsim3v0_device.cpp (noise, query, trunc) | b3v0noi.c, b3v0ask.c, b3v0trunc.c | 47 (defect not copied) | 47 adds `CONSTCtoK` to `ckt->CKTtemp` in the BSIM3 flicker formulas of NOIMOD 2 (`StrongInversionNoiseEval3v0`, `T10`), but `CKTtemp` is already in kelvin (`b3v0temp.c` uses it as kelvin; `cktdojob.c` and `dctrcurv.c` add `CONSTCtoK` when they set it; `b3v1noi.c` and `b3v32noi.c` use it directly). The flicker density is then evaluated 273.15 K too hot. neospice evaluates it at `CKTtemp`. With NOIMOD 2 and a non-zero `noia`, `noib` or `noic` the output noise differs from 47 (28 % on the test circuit); the cell is tested with those three at zero, which makes the flicker density zero in both. Replacing `CKTtemp` by `CKTtemp + 273.15` in neospice reproduces 47 to 2e-16. The drain noise of NOIMOD 1, 3 and 4 is `2/3*(gm+gds)*m`, without `gmbs`, and the query table adds `gbd`, `gbs`, `ibd` and `ibs` |
| BSIM3v1 | bsim3v1_setup.cpp, bsim3v1_temp.cpp, bsim3v1_load.cpp, bsim3v1_acld.cpp, bsim3v1_convtest.cpp, bsim3v1_getic.cpp, bsim3v1_mpar.cpp, bsim3v1_param.cpp, bsim3v1_devsup.cpp, bsim3v1_def.hpp | b3v1set.c, b3v1temp.c, b3v1ld.c, b3v1acld.c, b3v1cvtest.c, b3v1getic.c, b3v1mpar.c, b3v1par.c, b3v1.c, bsim3v1def.h | 47 (BSIM3 3.1) | None. Generated from 47 with the migrator (`tools/descriptors/bsim3v1.yaml`). The AC admittance comes from the translated `BSIM3v1acLoad`. `VERSION` is a real parameter in this model |
| BSIM3v1 | bsim3v1_check.cpp | b3v1check.c | 47 (logic) | 47 writes the check messages to `b3v3_1check.log` and stdout and skips the whole check when it cannot open that file. neospice writes the messages to stderr and always checks |
| BSIM3v1 | bsim3v1_device.cpp (noise, query, trunc) | b3v1noi.c, b3v1ask.c, b3v1trunc.c | 47 | None. The noise routine follows b3v1noi.c, where `m` enters through `cd`, `qinv` and `weff`. Queries are the ones in the b3v1.c instance table (`gm`, `gds`, `gmbs`, `vth`, `vdsat`, `id`, `vbs`, `vgs`, `vds` and the geometry) |
| BSIM4v5 | bsim4v5_setup.cpp, bsim4v5_temp.cpp, bsim4v5_load.cpp, bsim4v5_acld.cpp, bsim4v5_convtest.cpp, bsim4v5_getic.cpp, bsim4v5_mpar.cpp, bsim4v5_param.cpp, bsim4v5_geo.cpp, bsim4v5_devsup.cpp, bsim4v5_def.hpp | b4v5set.c, b4v5temp.c, b4v5ld.c, b4v5acld.c, b4v5cvtest.c, b4v5getic.c, b4v5mpar.c, b4v5par.c, b4v5geo.c, b4v5.c, bsim4v5def.h | 47 (BSIM4.5.0) | None. Generated from 47 with the migrator (`tools/descriptors/bsim4v5.yaml`). The AC admittance comes from the translated `BSIM4v5acLoad`, so `acnqsMod` is evaluated per frequency. Adapter changes: the size-dependent list is freed by the adapter and the model card owns the `VERSION` text |
| BSIM4v5 | bsim4v5_check.cpp | b4v5check.c | 47 (logic) | The static model-name gate (b4v5check.c:46-55) is replaced by a per-model `neoChecked` flag, as for BSIM4 |
| BSIM4v5 | bsim4v5_device.cpp (noise, query, trunc, SOA) | b4v5noi.c, b4v5ask.c, b4v5trunc.c, b4v5soachk.c | 47 | None. b4v5noi.c has no tnoiMod 2, divides the source or drain conductance by the tnoiMod 1 partition factor where 4.7 and 4.8 multiply, and gives rgateMod 2 the rgateMod 1 formula. Everything scales by `m` |
| BSIM4v6 | bsim4v6_setup.cpp, bsim4v6_temp.cpp, bsim4v6_load.cpp, bsim4v6_acld.cpp, bsim4v6_convtest.cpp, bsim4v6_getic.cpp, bsim4v6_check.cpp, bsim4v6_mpar.cpp, bsim4v6_param.cpp, bsim4v6_geo.cpp, bsim4v6_devsup.cpp, bsim4v6_def.hpp | b4v6set.c, b4v6temp.c, b4v6ld.c, b4v6acld.c, b4v6cvtest.c, b4v6getic.c, b4v6check.c, b4v6mpar.c, b4v6par.c, b4v6geo.c, b4v6.c, bsim4v6def.h | 47 (BSIM4.6.4) | None. Generated from 47 with the migrator (`tools/descriptors/bsim4v6.yaml`). The AC admittance comes from the translated `BSIM4v6acLoad`, so `acnqsMod` is evaluated per frequency. b4v6check.c has no static model-name gate, so every instance is checked as in 47. Adapter changes: the size-dependent list is freed by the adapter, the model card owns the `VERSION` text and `noiseAnalGiven` is `CKTnoiseAnalGiven` |
| BSIM4v6 | bsim4v6_device.cpp (noise, query, trunc, SOA) | b4v6noi.c, b4v6ask.c, b4v6trunc.c, b4v6soachk.c | 47 | None. b4v6noi.c has no tnoiMod 2, limits `npart_theta` to 0.9 and to 0.9 `npart_beta`, multiplies the source or drain conductance by the tnoiMod 1 partition factor, and gives rgateMod 2 the factor 1/(1 + grgeltd/gcrg)^2. Everything scales by `m` |
| BSIM4v7 | bsim4v7_devsup.cpp | b4v7.c | pre-47 (outputs) | `vgsteff`, `vdseff`, `cgso`, `cgdo`, `cgbo`, `weff` and `leff` output entries. Otherwise generated from 47: the `dtemp`, `mulu0`, `wnflag` and `delvt0` instance entries and the `vgsr_max`, `vgdr_max`, `vgbr_max`, `vbsr_max` and `vbdr_max` model entries are listed, and the `vtho` aliases are `IOPR` |
| BSIM4v7 | bsim4v7_param.cpp, bsim4v7_mpar.cpp, bsim4v7_setup.cpp, bsim4v7_geo.cpp | b4v7par.c, b4v7mpar.c, b4v7set.c, b4v7geo.c | 47 | None. Generated from 47 with the migrator. `NSD` and `NGATE` are scaled only above 1.000001e24, setup defaults `mulu0` to 1 and the reverse SOA limits to 1e99. `noiseAnalGiven` is `CKTnoiseAnalGiven`, so with `tnoiMod` 1 and a `.noise` analysis the S/D prime nodes are created as b4v7set.c does |
| BSIM4v7 | bsim4v7_temp.cpp, bsim4v7_load.cpp | b4v7temp.c, b4v7ld.c | 47 | None in results. The temperature routine sets `u0temp = pParam->u0temp * mulu0` after the LOD and WPE mobility scaling (b4v7temp.c:1661), as 47 does; this discards the LOD and WPE mobility factors and is an upstream quirk that neospice keeps. The load skips charge integration under `MODEDCTRANCURVE`. Adapter changes kept: the size-dependent list is freed by the adapter, and the two conductance-reset warnings print only when `rdsMod` = 0 |
| BSIM4v7 | bsim4v7_check.cpp | b4v7check.c | 47 | None. Generated from 47: the checks always run and collect their messages in a wordlist, which is printed to stderr and `bsim4v7.out`. Only a multiplier `m` <= 0 is fatal. `ng_nomodcheck` is never set |
| BSIM4v7 | bsim4v7_device.cpp (SOA) | b4v7soachk.c | 47 | None. `check_soa` uses the prime-node voltages and the forward and reverse limits of 47 and reports the first exceeded limit |
| BSIM4v7 | bsim4v7_def.hpp | bsim4v7def.h | pre-47 (outputs) | The 1400–1406 output IDs. The `dtemp`, `mulu0`, `wnflag` and reverse SOA fields, their `Given` bits and IDs (39, 40, 41, 1307–1311) are ported |
| BSIM4v7 | bsim4v7_device.cpp (query) | b4v7ask.c | pre-47 | `dtemp` and the new output queries. `dtemp` is stored, as in 47, but cannot be queried |
| HFET1 | hfet1_load.cpp | hfetload.c | 47 | None. The DC-sweep charge branch is ported |
| HFET2 | hfet2_load.cpp | hfet2load.c | 47 | None. The DC-sweep charge branch is ported |
| HiSIM2 | hisim2_setup.cpp, hisim2_temp.cpp, hisim2_eval.cpp, hsm2eval_dep.hpp, hisim2_load.cpp, hisim2_mpar.cpp, hisim2_param.cpp, hisim2_devsup.cpp, hisim2_def.hpp, hsm2evalenv.hpp | hsm2set.c, hsm2temp.c, hsm2eval.c, hsm2eval_dep.h, hsm2ld.c, hsm2mpar.c, hsm2par.c, hsm2.c, hsm2def.h, hsm2evalenv.h | 47 (HiSIM2 2.8.0) | None. Generated from 47 with the migrator; the def header fields, `Given` bits and IDs are merged by hand into the adapter header. Setup forces `VERSION` 2.80, defaults `CODDLT` to 1 with the 2.80 `DDLTSLP`/`DDLTICT` defaults and the 2.80 range checks, and stores `wgate` and `lg` for the temperature routine. The temperature routine scales `NINVD` by `NINVDL`/`NINVDLP` and computes the depletion-mode constants. The eval applies the `C_m2cm` effective-field correction (hsm2eval.c:4767) and, with `CODEP=1`, runs the depletion-mode model from `hsm2eval_dep.h`. The tables list `codep`, `coddlt`, `ninvdl`, `ninvdlp`, the depletion-mode entries and the `vgsr_max` .. `vbdr_max` model entries. Adapter changes kept: `.hpp` includes, the `thread_local` load statics and the `mat` reference in the load |
| HiSIM2 | hisim2_device.cpp (SOA, query) | hsm2soachk.c, hsm2ask.c | not ported | neospice has no HiSIM2 SOA check, so the `vgs_max` .. `vbdr_max` limits are stored but not checked. The instance queries are hand-written in `query_param` |
| HiSIM_HV | mosfet_common.cpp (select_hisimhv) | inpdomod.c (case 73), inpfindv.c | 47 | The VERSION prefix picks the device: 1.1 and 1.2 select HiSIMHV1, default, 2.0, 2.1 and 2.2 HiSIMHV2 (the last match wins, so "default" anywhere in the text selects HiSIMHV2). Any other `VERSION` leaves 47 with "Device type HiSIMHV version X not available in this binary" and the first instance that uses the model fails; neospice stops the same way, and an unused card is ignored in both. `Hisimhv1Compare.VersionSelectsTheDevice` and `InputErrorParity.HisimhvUnknownVersion*` cover it |
| HiSIM_HV | hisimhv_load.cpp, hisimhv_eval.cpp | hsmhvld.c / hsmhv2ld.c, eval | 47 | None |
| HiSIM_HV 1.x | hisimhv1_setup.cpp, hisimhv1_temp.cpp, hisimhv1_load.cpp, hisimhv1_eval.cpp, hisimhv1_convtest.cpp, hisimhv1_getic.cpp, hisimhv1_mpar.cpp, hisimhv1_param.cpp, hisimhv1_devsup.cpp, hisimhv1_def.hpp, hsmhv*.hpp | hsmhvset.c, hsmhvtemp.c, hsmhvld.c, hsmhveval.c, hsmhvcvtest.c, hsmhvgetic.c, hsmhvmpar.c, hsmhvpar.c, hsmhv.c, hsmhvdef.h | 47 (HiSIMHV1, 1.2.4) | None. Generated from 47 with the migrator (`tools/descriptors/hisimhv1.yaml`); the adapter changes are the `.hpp` includes, the `thread_local` statics, the `mat` reference in the load, and `#undef` before each header macro because the 2.x header defines the same names with other values. HiSIM_HV 1.x has no `CORDRIFT`, no `hsmhveval_dio`/`rdri` routines and no `ISUBLD`/`IDSIBPC` instance values. The device occupies DEVices position 27 (`NgspiceDeviceType::hsmhv`), HiSIM_HV 2.x position 28 |
| HiSIM_HV 1.x | hisimhv1_device.cpp (query, noise, trunc, AC) | hsmhvask.c, hsmhvnoi.c, hsmhvtrunc.c, hsmhvacld.c | 47 | None. `query_param` is translated from `hsmhvask.c` (raw values, no multiplier scaling); the drain and source resistance noise follows `CORSRD` 1 and 3 only. The state count is 36 with `CONQS=1` and 31 otherwise (also for HiSIM_HV 2.x). A 6 terminal card passes the sixth node as the temperature node (also for 2.x) |
| BSIM3, BSIM3v32, BSIM4, BSIM4v5, BSIM4v6, BSIM4v7, BSIMSOI, HiSIM2, HiSIM_HV | `*_convtest.cpp`, `*_device.cpp`, ucb_compat.hpp | `b3cvtest.c`, `b3v32cvtest.c`, `b4cvtest.c`, `b4v5cvtest.c`, `b4v6cvtest.c`, `b4v7cvtest.c`, `b4soicvtest.c`, `hsm2cvtest.c`, `hsmhv2cvtest.c`, macros.h | 47 | None. `NEWCONV` is defined as in 47, so each load flags `CKTnoncon` only for junction limiting. The DEVconvTest file is translated by the migrator (`convtest` source role). It runs after the load on the same `CKTrhsOld`, state0 and instance values that NIconvTest reads |
| BJT | bjt_*.cpp | bjtsetup.c, bjttemp.c, bjtload.c, bjtacld.c, bjtnoise.c, bjttrunc.c, bjtask.c, bjtsoachk.c | 47 | None. Includes area scaling and the AC excess phase |
| JFET | jfet_*.cpp | jfetset.c, jfettemp.c, jfetload.c, jfetnoi.c, jfetask.c | 47 | None. `N`, `VTOTC`, `BETATCE`, `XTI`, `EG`; `RD`/`RS` noise, `NLEV=3` and `GDSNOI`; instance `TEMP`, `DTEMP`, `OFF`, `IC` |
| JFET2 | jfet2_load.cpp | jfet2load.c | 47 | None. The DC-sweep charge branch is ported |
| JFET2 | jfet2_param.cpp | jfet2par.c | 47 | None. `DTEMP` writes `JFET2dtemp`, and the J-card parser passes `TEMP`, `DTEMP` and `OFF` to level 2 through `JFET2pTable` |
| MES | mes_*.cpp | messetup.c, mestemp.c, mesload.c, mesnoise.c | 47 | None. The Z card ignores an unlabeled leading value, as in 47 |
| MOS1, MOS3, MOS9 | devsup, def, mpar, setup, device (noise, query, convTest, trunc) | mos1/3/9 `*.c`, `*noi.c`, `*ask.c`, `*conv.c`, `*trunc.c` | 47 | Only the `mos1mask.c`/`mos3mask.c` model queries (`nlev`, `gdsnoi`, `af`, `kf`); neospice has no model-query interface |
| MOS2 | mos2_*.cpp | mos2*.c | 47 | None |
| BSIM1 | bsim1_setup.cpp, bsim1_temp.cpp, bsim1_load.cpp, bsim1_eval.cpp, bsim1_moscap.cpp, bsim1_acld.cpp, bsim1_convtest.cpp, bsim1_getic.cpp, bsim1_mpar.cpp, bsim1_param.cpp, bsim1_devsup.cpp, bsim1_def.hpp | b1set.c, b1temp.c, b1ld.c, b1eval.c, b1moscap.c, b1acld.c, b1cvtest.c, b1getic.c, b1mpar.c, b1par.c, b1.c, bsim1def.h | 47 | None. Generated from 47 with the migrator (`tools/descriptors/bsim1.yaml`); the def header keeps the plain fields of the instance and model. The distortion-coefficient macros of `bsim1def.h` are not ported |
| BSIM1 | bsim1_device.cpp (noise, query, trunc) | b1noi.c, b1ask.c, b1trunc.c | 47 (defect not copied) | `b1noi.c` reads `inst->B1gm` and `inst->B1cd`, which `bsim1def.h` defines as the state-vector offsets `B1states+ 7` and `B1states+ 4`: the channel noise is `fabs(B1states+ 7 * m)` and the flicker current `B1states+ 4`. 47's noise follows the position of the device in the state vector. neospice uses the gm and cd state values. The queries follow `b1ask.c` through the instance table of `b1.c`, which lists input parameters only. Not ported: `b1disto.c`, `b1dset.c` (no `.disto`), `b1mask.c` (no model query) |
| BSIM2 | bsim2_setup.cpp, bsim2_temp.cpp, bsim2_load.cpp, bsim2_eval.cpp, bsim2_moscap.cpp, bsim2_acld.cpp, bsim2_convtest.cpp, bsim2_getic.cpp, bsim2_mpar.cpp, bsim2_param.cpp, bsim2_devsup.cpp, bsim2_def.hpp | b2set.c, b2temp.c, b2ld.c, b2eval.c, b2moscap.c, b2acld.c, b2cvtest.c, b2getic.c, b2mpar.c, b2par.c, b2.c, bsim2def.h | 47 | None. Generated from 47 with the migrator (`tools/descriptors/bsim2.yaml`); the def header keeps the plain fields of the instance and model and the list of size-dependent parameters that `b2temp.c` rebuilds |
| BSIM2 | bsim2_device.cpp (noise, query, trunc) | b2noi.c, b2ask.c, b2trunc.c | 47 (defect not copied) | `b2noi.c` is `b1noi.c` under another prefix: it reads `inst->B2gm` and `inst->B2cd`, the state-vector offsets `B2states+ 7` and `B2states+ 4`, as gm and cd (see BSIM1). neospice uses the state values. The queries follow `b2ask.c` through the input-only instance table of `b2.c`. Not ported: `b2mask.c` (no model query) |
| MOS6 | mos6_*.cpp | mos6set.c, mos6temp.c, mos6load.c, mos6ic.c, mos6par.c, mos6mpar.c, mos6.c, mos6conv.c, mos6trun.c, mos6ask.c | 47 | Generated from 47 and merged into the MOS1 adapter shape; the convTest, trunc (qgs, qgd, qgb) and query routines are in `mos6_device.cpp`. Not ported: `mos6mask.c` model queries; `MOS6_CAPGD` in `mos6ask.c` adds the gate-source overlap factor (a copy of the `CAPGS` case) while `MOS6load` charges the gate-drain overlap with its own factor, so `query_param("cgd")` uses the gate-drain factor. 47 registers no `DEVacLoad` or `DEVnoise` for MOS6 (`mos6init.c`) and neospice adds none |
| ASRC | asrc_device.cpp | asrcconv.c | 47 | The convergence test uses the new solution, as 47's `CKTrhs` does |
| ASRC | asrc_device.cpp | asrcask.c, asrctemp.c | n/a | No output-current query. The temp change only affects a message |
| ASRC | asrc_device.cpp, netlist_parser.cpp | asrcload.c, asrcacld.c, asrcpar.c, asrcset.c, asrc.c | 47 | None for DC, AC and transient. The output factor is `1 + tc1*d + tc2*d^2` with `d = temp + dtemp - 300.15` (300.15 K, not TNOM), inverted by `reciproctc=1`, times `m` or divided by it with `reciprocm=1`. It takes `CKTsrcFact` only in `MODETRANOP`. The card reads `m`, `reciproctc` and `reciprocm`. A V= source with equal nodes is rejected. Not ported: `asrcpzld.c` divides by the factor; neospice's pole-zero analysis uses the AC stamp, which multiplies by it |
| ASRC | expression_ast.cpp | inpptree.c, ptfuncs.c, inpcompat.c | 47 | `limit` is 47's ps macro with either bound order; `pow` is `PTpower`, `^`/`**` `PTpowerH`, with the `PT_POWER`/`PTF_POW` derivative trees; ps `pwr` is `pow`; `exp` is `PTexp` (linear above 14 in ps mode, 1e99 above 227.96) with the `PTF_EXP` derivative; `log10` has the `PTF_LOG10` derivative `M_LOG10E / u` through `PTdivide`. The `PTpwr` zero-base nudge in the constant-exponent derivative applies in every mode, and lt mode's `PTF_POW` derivative form is not modelled |
| RES, CAP (behavioral) | passive_compat.cpp, netlist_parser.cpp | inpcom.c inp_compat R and C branches, b_transformation_wanted, eval_tc, eval_m, eval_mvalue, inp_bsource_compat | 47 | The capacitance form with `m` given uses the G gain `m*1e9`; 47 prints `"%se9"` and gets `m`. The `enable_noisy_r` variable is not read, as neospice refuses `.control` scripts; the `noisy=` instance keyword is |
| E/G TABLE | xspice_pwl.cpp, netlist_parser.cpp | inpcom.c inp_compat E and G TABLE branches, icm/analog/pwl/cfunc.mod (cm_pwl, limit_x_value), cm/cmutil.c (cm_smooth_corner), mif/mifload.c | 47 | The card becomes the linear E/G on `_int1`, a B source on `_int2` and a pwl A device, or a V source for a single pair. G reads `m=`. The A device takes its input from state 1 on the first iteration of a time point, limits it in `cm_pwl` and lowers trtol to 1. The `_int1`/`_int2` nodes are kept out of the results. The LTspice form `E n+ n- nc+ nc- table=(...)` is not implemented |
| XSPICE analog code models on A cards | src/devices/xspice_analog/ (one file per model, models.def), xspice_hybrid.cpp, event/mif_analog_load.cpp, event/mif_noise.cpp, event/model.cpp | icm/analog/{astate,climit,d_dt,delay,divide,file_source,gain,hyst,ilimit,int,limit,mult,multi_input_pwl,oneshot,ota,pwl,pwlts,s_xfer,sine,slew,square,summer,triangle,xfer}/cfunc.mod, icm/xtradev/{aswitch,pswitch}/cfunc.mod, mif/mifnoise.c, mif/mifsetup.c, mifload.c, mifconvt.c, miftrunc.c, cm/cm.c, cm/cmutil.c | 47 | `d_dt` passes a local variable to `cm_analog_integrate`, which 47 refuses, so its integral takes no part in the step control. Its message goes to `cm_message_get_errmsg` only. `cm_irreversible` is not translated. Noise is reported per device, not per generator. The 47 defects that are not copied are in [Source compatibility](source-compatibility.md#xspice-analog-code-models) |
| XSPICE part models on A cards | src/devices/xspice_analog/{capacitoric,cmeter,core,inductoric,lcouple,lmeter,memristor,potentiometer,seegen,sidiode,zener}.cpp, xspice_analog.cpp | icm/xtradev/{capacitor,cmeter,core,inductor,lcouple,lmeter,memristor,potentiometer,seegenerator,sidiode,zener}/cfunc.mod, cm/cmmeters.c | 47 | `cmeter` and `lmeter` measure the netlist once, at setup. They leave out the multiplier `m` of the capacitors and inductors, as 47 does. The defects that are not copied are in [Source compatibility](source-compatibility.md#xspice-part-models) |
| XSPICE `d_process` and `d_cosim` | src/event/models/digital/{d_process,d_cosim}.cpp, event/external_code.cpp, event/cosim.h, event/kernel.cpp (`irreversible`) | icm/digital/{d_process,d_cosim}/cfunc.mod, include/ngspice/cosim.h, cm/cm.c (cm_irreversible) | 47 | Off unless the caller allows them. The Windows branches are not ported. The defects that are not copied are in [Source compatibility](source-compatibility.md#d_process-and-d_cosim) |
| E/G FREQ | xspice_xfer.cpp, freq_card.cpp, netlist_parser.cpp, subcircuit_expand.cpp | inpcom.c replace_freq, icm/analog/xfer/cfunc.mod (cm_xfer), mif/mifload.c | 47 | The card becomes an `a_gen_NAME` xfer A device and, unless the expression is a node or `v(node[,node])`, `b_gen_NAME` on `gen_node_NAME`. The model sets no partial, so the DC output follows the input one iteration late; the AC gain is stamped per frequency. `xfer` takes the 17th analog.cm slot. The `transient` warning of cm_xfer is not printed. 47 runs `inp_remove_ws` and `inp_fix_param_values` on these cards before `replace_freq`, so a table that follows `=` with no keyword and starts with `(` has its first group braced and evaluated by numparam (a value of 30 for `( 1e3,-6,30)`); `parse_freq_card` reproduces both passes and the `.model` brace groups are evaluated before the table is read, so cm_xfer gets 3N-2 values, rejects the table and the output stays 0, as in 47 |
| VSRC | vsource.cpp | vsrcload.c, vsrcacct.c | 47 | PULSE `PW` and pulse count, SIN and EXP defaults, SFFM, PWL `td=`/`r=` (also inside the parentheses, and with an odd coefficient count read by position) and the `CKTsrcFact` mode gating follow 47. The `ngbehavior=xs` PULSE phase follows 47. Not ported: TRNOISE and TRRANDOM (47 random number generators) and EXTERNAL are refused |
| VSRC | vsource.cpp | vsrcpar.c, vsrcask.c, vsrc.c, vsrcdefs.h | n/a | SOUND/FILE sources and vector queries |
| ISRC | isource.cpp | isrcload.c, isrcacct.c | 47 | As VSRC, including the `CKTsrcFact` gating (a DC current source is scaled twice in `MODETRANOP`). `ISRCaccept` keeps its older PULSE corner rule (`CKTbreak` and `SAMETIME`), as 47 does |
| ISRC | isource.cpp, isource.hpp | isrcpar.c, isrc.c, isrcdefs.h | 47 | None. `M` multiplies the load and AC values (isrcload.c, isrcacld.c); `AC` without a magnitude is 1 (isrctemp.c) |
| RES | resistor.cpp | resparam.c | 47 | None. A given \|R\| < 1e-12 becomes ±1e-12 Ω. A card without a value takes the sheet resistance, the model R or 1 mΩ (restemp.c). A temperature factor of exactly zero gives an infinite conductance and the operating point fails, as in 47 (no 1 mΩ clamp). `TEMP` below 1e-6 K is 0 K and given |
| RES | resistor.cpp, model_cards.cpp | restemp.c (RESupdate_conduct), ressetup.c, resmpar.c, res.c | 47 | None. `TCE`, model `TNOM`, `RSH`/`NARROW`/`SHORT`/`DEFW`/`DEFL` with instance `W`/`L`, model `R`, and `AC=` with the temperature factor, `SCALE` and `M`. `.options scale` multiplies instance `W` and `L` as resparam.c does (the model `DEFW`/`DEFL` are not scaled) |
| CAP | capacitor.cpp, model_cards.cpp | captemp.c, capsetup.c, capmpar.c, cap.c | 47 | None. Model `CAP`, `CJ`/`CJSW` geometry with `THICK`/`DI`/`DEL`, instance `W`/`L` (multiplied by `.options scale` as capparam.c does) and model `TNOM` |
| IND | inductor.cpp, model_cards.cpp | indtemp.c, indsetup.c (Lundin), indmpar.c, ind.c | 47 | None. Model `IND`, `CSECT`/`DIA`/`LENGTH`/`MU`/`NT`, instance `NT` and model `TNOM` |
| IND, MUT | inductor.cpp, coupled_inductor.cpp | indload.c (mutual loop), indtrunc.c, muttemp.c, mutsetup.c, mutacld.c, mutparam.c | 47 | None for DC, AC and transient. `M = k*sqrt(fabs(L1*L2))` from `INDinduct` after INDtemp; the mutual flux, including the UIC `IC=` term, is in each inductor's flux state and goes through `NIintegrate` and `CKTterr`; the K device stamps `-M*ag[0]`. Any `k` is accepted. Not ported: the MUTtemp inductive-system (Cholesky) stderr report, and `mutpzld.c`, as neospice's pole-zero analysis uses the AC stamp |
| SW, CSW | switch.cpp, netlist_parser.cpp, model_cards.cpp | swparam.c, cswparam.c, swsetup.c, cswsetup.c | 47 | None for the `ON`/`OFF` flags and the `CKTgmin` default off conductance. |
| SW, CSW | switch.cpp | swload.c, cswload.c, swtrunc.c, cswtrunc.c, swacload.c, cswacld.c | 47 | None. SW and CSW are translated separately; the switch state and control value are the two circuit states of each instance. Hand-translated (no migrator descriptor). `swpzload.c` and `cswpzld.c` equal the AC load, which neospice's pole-zero analysis uses |
| CSW (PSpice ISWITCH with ION/IOFF) | switch.cpp, model_cards.cpp | inpcompat.c (ISWITCH), xtradev/aswitch/cfunc.mod, mifload.c, mifsetup.c | 47 | `.ac` only. `cm_aswitch` with `log=TRUE limit=TRUE` for `.op`, `.dc` and `.tran`: log-linear resistance clamped to `[r_on, r_off]`, the analytic partials stamped as MIF_ICIS on the control branch and MIF_VCIS on the port with their Newton terms, the MIFload input limit and input-mode rules for both ports, and the two `old_input` states. `.ac` stamps the linearization (`+1/r`, the in-band control gain) instead of 47's negated `AC_GAIN`, a proven 47 defect (see [source compatibility](source-compatibility.md)) |
| SW (PSpice VSWITCH with VON/VOFF) | switch.cpp | inpcompat.c (VSWITCH), xtradev/pswitch/cfunc.mod, mifload.c | 47 | `.ac` only. `.op`, `.dc` and `.tran` follow `cm_pswitch` with its `cm_analog_auto_partial` Jacobian. `.ac` stamps the linearization (`+1/r`, the in-band control gain, no control-port load) instead of 47's negated `AC_GAIN`, a proven 47 defect (see [source compatibility](source-compatibility.md)) |
| SW, CSW | switch.cpp | swnoise.c, cswnoise.c | 47 | None. Thermal noise `4kT*G` of the present state: `1/RON` when on, the off conductance when off. The smooth (XSPICE `pswitch`) form has no noise, as in 47 |
| RES | resistor.cpp, netlist_parser.cpp | resnoise.c | 47 | None. Thermal noise at the instance temperature and flicker noise `m*KF*fabs(I/m)^AF/(area*f^EF)`, with the area `(L-2*SHORT)^LF*(W-2*NARROW)^WF` when W or L is given. `NOISY=0` (or `NOISE=0`) makes the resistor noiseless |
| JFET2, MES, DIO | jfet2_device.cpp, mes_device.cpp, dio_device.cpp | jfet2noi.c, mesnoise.c, dionoi.c | 47 | None. The flicker source is evaluated for any `KF` and `AF`, including negative `KF`; the diode uses the instance `TEMP`/`DTEMP` |
| BSIM3v32, BSIM4v7, BSIMSOI | bsim3v32_device.cpp, bsim4v7_device.cpp, bsimsoi_device.cpp | b3v32noi.c, b4v7noi.c, b4soinoi.c | 47 | None in the routines. They are hand-translated line for line (the migrator generates only noise stubs), without clamps or skipped sources. The BSIM3v32 routine keeps the 3.2.4, 3.2.3 and older branches, and the model card's `VERSION` text selects among them as in 47 |
| HiSIM2, HiSIM_HV | hisim2_device.cpp, hisimhv_device.cpp | hsm2noi.c, hsmhv2noi.c | 47 | None. The temperature is `CKTtemp`, replaced by `TEMP` and offset by `DTEMP` (HiSIM2) or by `DTEMP` and the self-heating rise (HiSIM_HV). The induced gate noise uses the gate and drain adjoint voltages; HiSIM_HV `RD`/`RS` noise follows `CORSRD` and `CORDRIFT` |
| RES, CAP, IND | resistor.cpp, capacitor.cpp, inductor.cpp | restemp.c, captemp.c, indtemp.c (messages) | n/a | The "dtemp ignored" message, silenced during sensitivity analysis, is not printed |
| TRA | tline.cpp, netlist_parser.cpp | trasetup.c, tratemp.c, traload.c, traacld.c, traacct.c, tratrunc.c, traparam.c | 47 | None. The four `CKTmkVolt` unknowns (i1, i2, int1, int2) and the 22 TSTALLOC entries; the MODEDC cross terms `-(1-CKTgmin)*Z0`; the MODEINITTRAN delay table from the operating point or from V1/I1/V2/I2 under UIC; the MODEINITPRED interpolation, including the early return when two delay times are equal. The T card reads the TRApTable keywords, needs Z0 and does not check its sign; TD defaults to NL/F. As in 47, TD=0 fails with "Timestep too small" |
| LTRA | ltra.cpp, netlist_parser.cpp, transient.cpp, newton.cpp | ltraload.c, ltramisc.c, ltratrunc.c, ltraacct.c, ltrasetup.c, ltrampar.c | 47 | None for the RC, LC and RLC lines. The RLC and RC convolutions run from the first timepoint; the h2 integral uses `h2lovalue2`/`h2hivalue2`; MODEINITTRAN without UIC takes the port values from the operating point; `LTRAtrunc` cuts the step to TD on a slope change with NOSTEPLIMIT; `maxSafeStep` uses the circuit reltol and abstol; `.options trytocompact` selects linear interpolation and compacts the history; a missing delayed timepoint fails the Newton iteration. HALFCONTROL, CHOPREL, CHOPABS and FULLCONTROL are not model parameters. As in 47, `trytocompact` on an LC line does not finish |

### VBIC

VBIC is generated from ngspice 47 with `tools/ngspice_migrate`:
`vbic_def.hpp`, `vbic_devsup.cpp`, `vbic_mpar.cpp`, `vbic_param.cpp`,
`vbic_setup.cpp`, `vbic_temp.cpp` and `vbic_load.cpp` are 47 translations.
The load always runs the 47 electro-thermal kernel (`Vrth=0` without self
heating), with the 47 breakdown term, the `gmin` terms of `Irci`, the 86-entry
state map and the native 47 excess-phase network. `R_MIN` is 0.01 Ω and TNOM
defaults to 27 °C (not `.options tnom`). The adapter ports `vbicacld.c`
(including the `CBEO`/`CBCO` overlap, excess-phase and self-heating stamps),
`vbicconv.c`, `vbictrunc.c`, `vbicask.c` (no extra `M`) and `vbicnoise.c` (instance
temperature, no extra `M`). Instance parameters go through the 47 instance
table, and the Q-card parser accepts the fifth (thermal) terminal as INP2Q
does. Two `vbicnoise.c` defects are deliberately not copied; see
[VBIC compatibility](vbic-compatibility.md).

### HICUM level 2

`src/devices/hicum2` is generated from the C sources of ngspice 47
`src/spicelib/devices/hicum2` with `tools/ngspice_migrate`: setup, parameters,
initial conditions, convergence test and AC load. `hicum2_load.cpp` and
`hicum2_temp.cpp` are hand translations of `hicumL2.cpp` and
`hicumL2temp.cpp`, which take derivatives with the dual numbers of
`src/devices/hicum2/duals/dual` (cppduals, MPL-2.0). Only these two files
include that header. The adapter ports `hicum2trunc.c`, `hicum2ask.c`,
`hicum2noise.c` and `hicum2soachk.c`. The defects of 47 that are not copied
are in [HICUM compatibility](hicum2-compatibility.md).

### Analysis files

| Upstream file | neospice location | Status | Notes and missing parts |
|---|---|---|---|
| cktterr.c | ckt_terr.hpp; copies in capacitor.cpp and inductor.cpp | 47 | None. The order-3 `cbrt` branch is ported, but a transient never reaches it: dctran.c raises the order only from 1 to 2 |
| niinteg.c, nicomcof.c | ni_integrate.hpp | 47 | None |
| ckttrunc.c | transient.cpp (`ckt_trunc`) | 47 | None. The reference build has no `PREDICTOR`, so 47 ignores `.option newtrunc`; neospice ignores it with the same warning and has no node-voltage LTE path |
| niconv.c | newton.cpp | 47 | None |
| niiter.c | newton.cpp | 47 | Bookkeeping only. The `ipass` extra MODEINITFLOAT iteration after MODEINITFIX with nodesets is ported |
| cktload.c (nodeset and `.ic` block), cktic.c | newton.cpp (`load_nodeset_ic`, `seed_nodeset_ic`), circuit.cpp | 47 | None. See [.nodeset and .ic cards](source-compatibility.md#nodeset-and-ic-cards) |
| inppas3.c | netlist_parser.cpp (`apply_node_parm_cards`), subcircuit_expand.cpp | 47 | None. The cards are read after every device card; see [.nodeset and .ic cards](source-compatibility.md#nodeset-and-ic-cards) |
| inpcom.c (`inp_read` letter case, `is_xspice_model`, `keep_case_of_cider_param`) | tokenizer.cpp (`ngspice_case_fold`) | 47 | None for the XSPICE, non-CIDER reference build. The `.control` and command-file exceptions are not ported because neospice drops those lines; see [Letter case](source-compatibility.md#letter-case) |
| dctrcurv.c | dc.cpp, dc_sweep_events.cpp | 47 | Sensitivity, pause/resume and the `newcompat.hs` branch are not ported. The `hs` branch calls CKTop for every point without the ITL2 NIiter; neospice has no HSPICE compatibility mode to select it |
| cktop.c | dc.cpp (`ckt_op`), convergence.cpp | 47 | None. One `ckt_op` serves `.op`, DC sweep points, the transient operating point, `.tf` and `.pz`. It reads `noopiter`, `gminsteps` (dynamic and true gmin, `dyngmin`, spice3 gmin), `srcsteps` (Gillespie, spice3), `gminfactor` and `gshunt`. See [operating-point options](source-compatibility.md#operating-point-options) |
| dcop.c | dc.cpp | n/a | Final-reload failure handling only |
| optran.c | convergence.cpp | 47 | `CKTag[]` is cleared when OPtran finishes, and `maxord` gates the order raise. The step stops shrinking only at the circuit's CKTdelmin: 0 for `.op`, `.dc`, `.ac`, `.tf` and `.pz`, and 1e-11*CKTmaxStep of the `.tran` in the transient operating point, with the 47 delmin/olddelta rule and no 2*delmin floor (XSPICE build). OPtran never advances CKTtime, so sources, B-source `time` and T-line delay history are evaluated at the CKTtime CKTop found; only LTRA's CKTtimePoints history records the OPtran time. The `optran` command is a `.control` command, so neospice sets its state only through `SimOptions` (`optran`, `optran_step`, `optran_final`). The ramp time is not ported |
| dctran.c | transient.cpp, transient_events.cpp, timestep.cpp | 47 | The sensitivity and pause paths are not ported. The loop is the 47 accepted-point block (nextTime/resume) and the `for(;;)` retry loop, which never limits delta again. Breakpoints use the CKTsetBreak/CKTclrBreak table with the AlmostEqualUlps tests and no 2*delmin floor. A step is accepted only when `newdelta > .9*delta`, the order-2 CKTtrunc runs at every accepted order-1 point, Newton and truncation failures share the delmin/olddelta rule, a retried step starts Newton from the last iterate of the failed or rejected attempt (CKTrhsOld is not restored), and the run ends within 100 ULPs of the final time with no attempt limit. `CKTag[]` is cleared before the OP, at the end and on "Timestep too small"; `.options maxord=1` keeps backward Euler; `.options minbreak` sets CKTminBreak, with 10*delmin only when it is zero |
| traninit.c | transient.cpp (`transient_max_step`) | 47 | None. CKTmaxStep is TMAX when given, else TSTEP or (TSTOP-TSTART)/50 as `.options nostepsizelimit` selects; CKTdelmin = 1e-11*CKTmaxStep |
| acan.c | freq_utils.hpp | 47 | Re-solving the operating point at each frequency for `hertz` (refused, as in the `noisean.c` row). Event circuits use ac_events.cpp |
| noisean.c | noise.cpp | 47, except `hertz` | The input source may be a V or an I source, as in 47. Missing: re-solving the operating point at each frequency when a source uses `hertz` (47:371-429; AC has the same step, acan.c:251-300). neospice refuses an AC or noise analysis on a circuit with a B source naming `hertz` (`UnsupportedInputError`). The sweep integrates each noise source with `Nintegrate` for the integrated plot (ninteg.c, resnoise.c), checked against 47 for resistors (thermal and flicker), diodes, BJT, MOS1/2/3/9, BSIM3, BSIM4, JFET, JFET2, MES, one HFET model and HiSIM2. A point-per-summary value and a `.save` card are not ported and are refused when the raw file is written. The `NOISE Operating Point` plot (`keepopinfo`) is written as in 47 |
| nevalsrc.c | noise.cpp | n/a | S-parameter branch only |
| pzan.c, nipzmeth.c | pz.cpp | own method | neospice is not a port of the Muller method. It takes the finite generalized eigenvalues of the function 47 searches (cktpzset.c): Vi/Ii for the poles of a voltage input, the determinant for a current input, Vo/Ii for the zeros, with an AC V source open (vsrcpzld.c). The roots equal 47's to rounding where Muller converges, and 47 writes fewer roots where it reports `Pole-zero iteration limit reached`. The `Distortion Operating Point` plot (`keepopinfo`) is written as in 47; `.pz` of a circuit with XSPICE event instances is refused |

### UIC initial conditions

ngspice 47 `CKTic` (`cktic.c`) calls `DEVsetic` for every device under
`MODEUIC`, before the first load. Each `*getic` routine fills an instance IC
that the card does not give from the node's `.ic` value, else its `.nodeset`
value, else 0. The migrator translates these routines into
`<device>_getic.cpp` (the `getic` source of the descriptor), and
`Device::set_uic_initial_conditions` runs them before the UIC load.
`UicDeviceInitialConditionsFromNodeValues` compares 15 devices with 47.

### Generated parts and tests by device

| Device | Generated parts and tests |
|---|---|
| BSIM3 | Generated with the migrator (setup, temp, load, mpar, param, tables, def fields, check logic) and the devsup.c ACM routines. Tests: `tests/devices/bsim3` (ACM=0/2/3/12, Rds check, NGATE threshold, SOA reverse limits, `icv*` instance entries). |
| BSIM3v32 | Generated with the migrator (setup, temp, load, mpar, param, tables, def fields, check version match), the devsup.c ACM routines, `VERSION` text on the model card and the `LMLT` length query. Tests: `tests/devices/bsim3v32` (ACM=0/2/3/12, DC sweep, `LMLT`, NGATE threshold, SOA reverse limits, version 3.2 sidewalls, version 3.2.2 and 3.245 noise). |
| BSIM4 | Generated with the migrator: setup, temp, load, AC load, mpar, param, geo, check, convTest, getic and tables; noise and queries follow b4noi.c and b4ask.c. Tests: `tests/devices/bsim4` (default-VERSION op, tran, AC and NQS AC; mobMod 4 and 6, VERSION 4.8.0, KETAC, `mult_i`/`mult_q`/`mult_fn` transient, noise and queries, GIDLCLAMP), `noise47_bsim4_*.cir`, `MosfetParser.Level14NmosCardInstantiatesDevice` and `InputErrorParity.Bsim4MultiplierParametersFollowTheSelectedVersion`. |
| BSIM1 | Generated with the migrator: setup, temp, load, eval, moscap, AC load, convTest, getic, mpar, param and tables; noise, queries and truncation follow the 47 routines. Tests: `tests/devices/bsim1` (the 47 `tests/bsim1` deck, both charge partitions, series-resistance nodes, `m`, `OFF`, `VDS`/`VGS`/`VBS`, reverse mode, UIC, Gear, AC, transient, model-card instance defaults, `.options scale`, refusals, queries, noise against a reference CLI with the state offsets replaced) and `DeviceLoadOrder`. |
| BSIM2 | Generated with the migrator: setup, temp, load, eval, moscap, AC load, convTest, getic, mpar, param and tables; noise, queries and truncation follow the 47 routines. Tests: `tests/devices/bsim2` (the 47 `tests/bsim2` deck, three model cards with model temperatures of -10, 27 and 60 C, width-dependent terms, `xpart` values, series-resistance nodes, `m`, `OFF`, `VDS`/`VGS`/`VBS`, shared and distinct sizes, reverse mode, UIC, Gear, AC, transient, model-card instance defaults, `.options scale`, refusals, queries, noise against a reference CLI with the state offsets replaced) and `DeviceLoadOrder`. |
| BSIM3v0 | Generated with the migrator: setup, temp, load, AC load, mpar, param, convTest, getic and tables; noise, queries and truncation follow the 47 routines. Tests: `tests/devices/bsim3v0` (the BSIM3v1 cell without the library cards and the parameter check; NOIMOD 2 with zero trap densities), `InputErrorParity.Bsim3v0AndV1VersionsMatchNgspice47`. |
| BSIM3v1 | Generated with the migrator: setup, temp, load, AC load, mpar, param, check, convTest, getic and tables; noise, queries and truncation follow the 47 routines. Tests: `tests/devices/bsim3v1` (junctions, series resistances and `m`, binned models, the 50 library cards of KiCad `035.L`, PMOS sweep at 85 °C, MOBMOD 3 and CAPMOD 3 AC, NQS AC and transient, `ic=` under UIC, the four NOIMOD noise choices, fatal parameter check, VERSION choice) and `InputErrorParity.Bsim3v1VersionsMatchNgspice47`. |
| BSIM4v5 | Generated with the migrator: setup, temp, load, AC load, mpar, param, geo, check, convTest, getic and tables; noise, queries, truncation and SOA follow the 47 routines. Tests: `tests/devices/bsim4v5` (RDSMOD, RBODYMOD, RGATEMOD, gate tunnelling, PMOS sweep at 85 °C with TEMPMOD 1, NQS AC and transient, TNOIMOD 0 and 1 noise in both directions, SOA, queries, VERSION choice), `ParserPsaCompare.MosLevel8RunsAsBsim4v5` and `InputErrorParity.Bsim4v5VersionsMatchNgspice47`. |
| BSIM4v6 | Generated with the migrator: setup, temp, load, AC load, mpar, param, geo, check, convTest, getic and tables; noise, queries, truncation and SOA follow the 47 routines. Tests: `tests/devices/bsim4v6` (RDSMOD, RBODYMOD, RGATEMOD, gate tunnelling, MTRLMOD 1 with CAPMOD 2 at -20 °C, WPEMOD and GEOMOD 4 PMOS, PMOS sweep at 85 °C with TEMPMOD 1, NQS AC, transient and `uic` transient with `ic=`, TNOIMOD 0 and 1 noise in both directions and with the partition limit, SOA, queries, BSIM4v7 parameters ignored, VERSION choice), `InputErrorParity.Bsim4v6VersionsMatchNgspice47` and `InputErrorParity.Bsim4v6HasNoWnflagInstanceParameter`. |
| BSIM4v7 | Generated with the migrator (setup, mpar, param, geo, check, tables, def fields), the `mulu0` temperature line, the DC-sweep charge skip and the b4v7soachk.c SOA check. Tests: `tests/devices/bsim4v7` (VERSION 4.7 decks: LOD/WPE mobility, `mulu0`/`delvt0`/`wnflag`, NGATE and NSD thresholds, `m` = 0.5, reverse SOA limits, DC sweep) and `noise47_bsim4v7_tnoimod1_snodes.cir`. |
| BSIMSOI | Parameter tables, mpar, setup defaults and def fields are the migrator's 47 output, including the `delvt0` instance alias (`IOPR` of `delvto`) and the `vgsr_max`, `vgdr_max`, `vgbr_max`, `vbsr_max` and `vbdr_max` model entries (IDs 2207–2211, default 1e99). `check_soa` is ported from b4soisoachk.c: it uses the gate, body and prime-node voltages and the forward and reverse limits of 47 and reports the first exceeded limit. Tests: `tests/devices/bsimsoi` (`delvt0`, reverse SOA model entries, reverse Vgs and Vds SOA warnings). |
| BSIMSOI | Terminal count as `inp2m.c` and `b4soiset.c:2262-2362`: an M card takes four to seven terminals (d g s e [p] [b] [t]), and each terminal it does not give stays at -1 in `B4SOIpNodeExt`, `B4SOIbNodeExt` and `B4SOItempNodeExt`, which every setup copies into the working nodes. Four terminals give a floating body; five give a body tie to p (ideal when `rbody` = `rbsh` = 0, otherwise through an internal Body node); six give the external body node. `shmod=1` with `rth0` != 0 creates the internal Temp node unless a 7th terminal gives it. The `tnodeout` flag makes the last given terminal the temperature node; `tnodeout=1` is rejected with 47's "unknown parameter (1)". A seven-terminal card on a non-SOI model is rejected with "too many nodes connected to instance". When a six-terminal instance finds `rbody` = `rbsh` = 0 it sets the shared model's `rbody` to 1, and instances set up after it (47's last-to-first instance order) see that value; neospice runs `B4SOIsetup` once per instance, so the setup marks that `rbody` as given to keep it across the repeated model defaults. Tests: `tests/devices/bsimsoi` (4-, 5- and 6-terminal and self-heating `.op`, 6- and 7-terminal self-heating `.tran` with a 1e-21 s time-grid check, `tnodeout` `.op` and `.ac`, `rgatemod=3` self-heating `.tran`, mixed terminal counts on one model), `noise47_bsimsoi_body_tie.cir`, `noise47_bsimsoi_selfheat_body_tie.cir`, `InputErrorParity.SevenTerminalMosfetNeedsAnSoiModel` and `TnodeoutFlagTakesNoValue`. |
| BSIM3, BSIM3v32, BSIM4, BSIM4v5, BSIM4v6, BSIM4v7, BSIMSOI, HiSIM2, HiSIM_HV | DEVconvTest is generated with the migrator (`--only convtest`); `NEWCONV` is defined for every translated load, which removes the in-load current check 47 compiles out. |
| BSIMSOI, HFET1 | DEVtrunc is generated with the migrator (`trunc_file` descriptor key): `compute_trunc()` passes to `CKTterr` only the states that `b4soitrunc.c` (qb, qg, qd) and `hfettrunc.c` (qgs, qgd) pass. The other integrated charges (BSIMSOI qe, qbs, qbd, qth, qgmid; HFET1 qds from `CDS`) do not limit the timestep. The migrator takes the state list from the `*trunc.c` CKTterr calls and leaves a TODO when a call is guarded by a condition. |
| HFET1, JFET2, VDMOS, BSIM3, BSIMSOI | DEVacLoad is generated with the migrator (`acld` source role, `--only acld`): `hfetacl.c`, `jfet2acld.c`, `vdmosacld.c`, `b3acld.c`, `b4soiacld.c`. The migrator turns the imaginary-part stamp `*(here->XPtr + 1) += v` into `mat.add_imag(here->XPtr, v)`, which writes through `ckt->acmat` (`ucb_ac_matrix.hpp`). `ac_stamp()` runs the routine at omega = 1 (real parts into G, imaginary parts into C). Where the admittance is not linear in omega, `ac_stamp_freq()` replaces that split with the routine at each omega: HFET1 `KAPPA` with `DELF` != 0, JFET2 `PSacload` (TAUG, TAUD) and BSIM3 `ACNQSMOD`. |

### Open differences

- Diode instance `IC=` is stored without `DIOinitCondGiven`, as in 47's
  `dioparam.c`, so `DIOgetic` always replaces it with the node voltages and
  `IC=` has no effect under UIC. `UicDiodeInstanceIcIsIgnoredLike47` compares
  against 47.
- BSIMSOI and HFET2 UIC decks with `.ic` fail to converge at t = 0 and
  HiSIM_HV level 73 fails `HSMHVtemp`, with or without the getic pass. These
  are not in the UIC comparison.
- With `OFF`, the 47 JFET and MES loads keep `icheck` set in `MODEINITFIX`.
  ngspice 47 then reaches the operating point only through gmin and source
  stepping, then the transient OP. The final operating point matches neospice.
- The BSIM3 and BSIM3v32 checks print their "Model = (null)" banner to stderr because the
  model name is never set, and the HiSIM_HV setup message prints "(null)" as
  the model name. Results are not affected.
- A Z-card HFET1 or HFET2 instance accepts `ic=vds,vgs`. ngspice 47 rejects
  `ic` with "unknown parameter (ic)" and accepts only `icvds` and `icvgs`.

## Review requirements

Retain upstream copyright notices and component-specific license terms.
Check shared state before exposing a model to parallel jobs. Preserve explicit
errors for unsupported behavior and original tolerances for reference tests.
Update capabilities and relevant compatibility notes when support changes.
The [roadmap](ROADMAP.md) tracks additional models and Verilog-A work.
