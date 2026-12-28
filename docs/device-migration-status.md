# Device integration and migration

Updated November 11, 2026. The [capabilities guide](capabilities.md) lists
implemented devices. The generated [support matrix](support-matrix.md) records
which device/analysis combinations have reference tests.

## Current implementations

The native engine includes passives, independent and controlled sources,
behavioral sources, switches, and transmission lines. Semiconductor adapters
include diode, BJT, VBIC, JFET/JFET2, MES, HFET1/2, MOS1/2/3/9, BSIM3v32,
BSIM3, BSIM4, BSIM4v5, BSIM4v7, BSIMSOI, HiSIM2, HiSIM_HV, and VDMOS.

A source directory does not certify every option or analysis. In particular,
[VDMOS noise and self-heating](vdmos-compatibility.md) fail explicitly.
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

## ngspice 47 translation audit (November 2026)

Some translations were made from ngspice 42 sources before the reference moved
to the pinned ngspice 47 tree. This audit checks every device and analysis file
whose upstream source changed between 42 and 47. Upstream directories that are
identical in 42 and 47 are skipped: BSIM3v32, BSIMSOI, LTRA, SW, CSW and the
four linear controlled sources. The diode, VDMOS, MOS2 and BJT are excluded
because they are being re-migrated separately.

Method. For each translated file, `dist42` and `dist47` are the line edit
distances from the neospice file to the 42 and 47 upstream file, after removing
whitespace, comments and adapter spellings. Each upstream 42→47 hunk was then
checked by reading the code. For hand-written files (sources, passives, native
adapters and the analysis code) the distances mostly measure structure, so the
verdict comes from the code reading. "—" means no distance was computed.

Verdicts:

- **47**: neospice follows ngspice 47.
- **pre-47**: neospice follows ngspice 42 where 47 changed.
- **differs from both**: neospice matches neither version.
- **n/a**: the 47 change has no counterpart in neospice, for example logging,
  KLU bindings or an unimplemented feature.

### Re-migrated in this pass

JFET level 1 and MES were re-migrated from ngspice 47. They now include:

- the JFET emission coefficient `N` and the `VTOTC`, `BETATCE`, `XTI` and `EG`
  parameters;
- the 47 DC-sweep charge branch for JFET and MES;
- JFET noise from `jfetnoi.c`: the `RD`/`RS` sources, the instance temperature,
  and `NLEV=3`/`GDSNOI`;
- instance `TEMP`, `DTEMP`, `OFF` and `IC`;
- the `jfetask.c` scaling by `M`;
- the MES `ic` vector and the Z-card rule that ignores an unlabeled leading
  value.

`tests/devices/jfet` and `tests/devices/mes` hold the comparisons.
`MesValidation.DcSweepEvaluatesChargesWithoutIntegration` was disabled until
the DC sweep loop followed `dctrcurv.c` (see the DC sweep finding below).

### Device files

| Device | neospice file | Upstream file | dist42 | dist47 | Verdict | Missing ngspice 47 hunks |
|---|---|---|---|---|---|---|
| BSIM3 | bsim3_devsup.cpp | b3.c | 19 | 22 | 47 | None. The `icvgs`, `icvds` and `icvbs` instance entries and the `vgsr_max`, `vgdr_max`, `vgbr_max`, `vbsr_max` and `vbdr_max` model entries are ported; the `vtho` aliases are `IOPR` |
| BSIM3 | bsim3_setup.cpp, bsim3_temp.cpp, bsim3_load.cpp, bsim3_mpar.cpp, bsim3_def.hpp | b3set.c, b3temp.c, b3ld.c, b3mpar.c, bsim3def.h | — | — | 47 | None. Generated from 47 with the migrator. Setup creates the internal drain/source nodes when the `ACM_SourceDrainResistances` resistance is nonzero, the load skips charge integration under `MODEDCTRANCURVE` (b3ld.c:2816), and `NGATE` is scaled only above 1.000001e24 |
| BSIM3 | bsim3_check.cpp | b3check.c | — | — | 47 (logic) | None in the checks. Rds is zeroed only for `RDSW` < 0 or 0 < rds0 < 0.001 ohm. Messages go to stderr; the `b3v33check.log` file is not written |
| BSIM3 | bsim3_shim.cpp | devsup.c | — | — | 47 | None. `ACM_SourceDrainResistances`, `ACM_saturationCurrents` and `ACM_junctionCapacitances` are copied from 47, so `ACM` > 0 decks run as in 47 |
| BSIM3v32 | bsim3v32_setup.cpp, bsim3v32_temp.cpp, bsim3v32_load.cpp, bsim3v32_mpar.cpp, bsim3v32_param.cpp, bsim3v32_devsup.cpp, bsim3v32_def.hpp | b3v32set.c, b3v32temp.c, b3v32ld.c, b3v32mpar.c, b3v32par.c, b3v32.c, bsim3v32def.h | — | — | 47 | None. Generated from 47 with the migrator. Setup matches the version by prefix (`strncmp`), applies `LMLT` to every instance length and creates the internal drain/source nodes when the `ACM_SourceDrainResistances` resistance is nonzero. The load uses the version switches for the drain sidewall and the ACM junction capacitances and skips charge integration under `MODEDCTRANCURVE` (b3v32ld.c:3126). `NGATE` is scaled only above 1.000001e24. The tables list `lmlt` and the `vgsr_max` .. `vbdr_max` model entries |
| BSIM3v32 | bsim3v32_model_card.cpp | b3v32mpar.c `BSIM3v32_MOD_VERSION`, inpgval.c `IF_STRING` | — | — | 47 | None. The `VERSION` text reaches the model, so 3.2, 3.2.2, 3.2.3 and 3.2.4 select their own branches. Other devices with string model parameters still skip them with a warning |
| BSIM3v32 | bsim3v32_check.cpp | b3v32check.c | — | — | 47 (logic) | None in the checks. The version warning uses the 47 prefix match. Messages go to stderr; the `b3v32check.log` file is not written |
| BSIM3v32 | bsim3v32_shim.cpp, bsim3v32_device.cpp | devsup.c, b3v32ask.c | — | — | 47 | None. The three devsup.c ACM routines are copied from 47. The `l` query returns L times `LMLT` as `b3v32ask.c` does |
| BSIM4 | bsim4_devsup.cpp, bsim4_param.cpp, bsim4_mpar.cpp, bsim4_geo.cpp, bsim4_temp.cpp, bsim4_load.cpp, bsim4_acld.cpp, bsim4_convtest.cpp, bsim4_getic.cpp, bsim4_def.hpp | b4.c, b4par.c, b4mpar.c, b4geo.c, b4temp.c, b4ld.c, b4acld.c, b4cvtest.c, b4getic.c, bsim4def.h | — | — | 47 (translated, BSIM4.8.3) | None. Generated from 47 with the migrator (`tools/descriptors/bsim4.yaml`). The AC admittance comes from the translated `BSIM4acLoad`, so `acnqsMod` is evaluated per frequency. Adapter changes kept: the def header uses plain link fields and no KLU bindings |
| BSIM4 | bsim4_setup.cpp | b4set.c | — | — | 47 | None in results. Generated from 47. The default `VERSION` is the literal "4.8.3" (47 `strdup`s it). `noiseAnalGiven` is `CKTnoiseAnalGiven`, set when the deck has a `.noise` analysis, so with `tnoiMod` 1 the S/D prime nodes are created as b4set.c:67-73 does. b4set.c:207 matches "4.8" in its first branch, so every 4.8.x text gives `BSIM4v48intVersion` 483 and the `<= BSIM4v48V480` branches of setup, temperature and noise are never reached; neospice keeps this |
| BSIM4 | bsim4_check.cpp | b4check.c | — | — | 47 (logic) | The static model-name gate (b4check.c:50-60) is replaced by a per-model `neoChecked` flag, so each model is checked once. 47 compares only the length of the new name, so it skips a model whose name is a prefix of the last checked name; neospice checks that model |
| BSIM4 | bsim4_device.cpp (noise, query, trunc) | b4noi.c, b4ask.c, b4trunc.c | — | — | 47 (translated) | None. The noise routine follows b4noi.c 4.8: thermal and shot sources scale by `mult_i*m`, flicker by `mult_fn*m`, and tnoiMod 2 clamps `ctnoi` to [0, 1]. Queries scale currents and conductances by `mult_i*m` and charges and capacitances by `mult_q*m`, and return `mult_i`, `mult_q` and `mult_fn` |
| BSIM4v5 | bsim4v5_setup.cpp, bsim4v5_temp.cpp, bsim4v5_load.cpp, bsim4v5_acld.cpp, bsim4v5_convtest.cpp, bsim4v5_getic.cpp, bsim4v5_mpar.cpp, bsim4v5_param.cpp, bsim4v5_geo.cpp, bsim4v5_devsup.cpp, bsim4v5_def.hpp | b4v5set.c, b4v5temp.c, b4v5ld.c, b4v5acld.c, b4v5cvtest.c, b4v5getic.c, b4v5mpar.c, b4v5par.c, b4v5geo.c, b4v5.c, bsim4v5def.h | — | — | 47 (translated, BSIM4.5.0) | None. Generated from 47 with the migrator (`tools/descriptors/bsim4v5.yaml`). The AC admittance comes from the translated `BSIM4v5acLoad`, so `acnqsMod` is evaluated per frequency. Adapter changes: the size-dependent list is freed by the adapter and the model card owns the `VERSION` text |
| BSIM4v5 | bsim4v5_check.cpp | b4v5check.c | — | — | 47 (logic) | The static model-name gate (b4v5check.c:46-55) is replaced by a per-model `neoChecked` flag, as for BSIM4 |
| BSIM4v5 | bsim4v5_device.cpp (noise, query, trunc, SOA) | b4v5noi.c, b4v5ask.c, b4v5trunc.c, b4v5soachk.c | — | — | 47 (translated) | None. b4v5noi.c has no tnoiMod 2, divides the source or drain conductance by the tnoiMod 1 partition factor where 4.7 and 4.8 multiply, and gives rgateMod 2 the rgateMod 1 formula. Everything scales by `m` |
| BSIM4v7 | bsim4v7_devsup.cpp | b4v7.c | — | — | pre-47 (outputs) | `vgsteff`, `vdseff`, `cgso`, `cgdo`, `cgbo`, `weff` and `leff` output entries. Otherwise generated from 47: the `dtemp`, `mulu0`, `wnflag` and `delvt0` instance entries and the `vgsr_max`, `vgdr_max`, `vgbr_max`, `vbsr_max` and `vbdr_max` model entries are listed, and the `vtho` aliases are `IOPR` |
| BSIM4v7 | bsim4v7_param.cpp, bsim4v7_mpar.cpp, bsim4v7_setup.cpp, bsim4v7_geo.cpp | b4v7par.c, b4v7mpar.c, b4v7set.c, b4v7geo.c | — | — | 47 | None. Generated from 47 with the migrator. `NSD` and `NGATE` are scaled only above 1.000001e24, setup defaults `mulu0` to 1 and the reverse SOA limits to 1e99. `noiseAnalGiven` is `CKTnoiseAnalGiven`, so with `tnoiMod` 1 and a `.noise` analysis the S/D prime nodes are created as b4v7set.c does |
| BSIM4v7 | bsim4v7_temp.cpp, bsim4v7_load.cpp | b4v7temp.c, b4v7ld.c | — | — | 47 | None in results. The temperature routine sets `u0temp = pParam->u0temp * mulu0` after the LOD and WPE mobility scaling (b4v7temp.c:1661), as 47 does; this discards the LOD and WPE mobility factors and is an upstream quirk that neospice keeps. The load skips charge integration under `MODEDCTRANCURVE`. Adapter changes kept: the size-dependent list is freed by the adapter, and the two conductance-reset warnings print only when `rdsMod` = 0 |
| BSIM4v7 | bsim4v7_check.cpp | b4v7check.c | — | — | 47 | None. Generated from 47: the checks always run and collect their messages in a wordlist, which is printed to stderr and `bsim4v7.out`. Only a multiplier `m` <= 0 is fatal. `ng_nomodcheck` is never set |
| BSIM4v7 | bsim4v7_device.cpp (SOA) | b4v7soachk.c | — | — | 47 | None. `check_soa` uses the prime-node voltages and the forward and reverse limits of 47 and reports the first exceeded limit |
| BSIM4v7 | bsim4v7_def.hpp | bsim4v7def.h | 201 | 211 | pre-47 (outputs) | The 1400–1406 output IDs. The `dtemp`, `mulu0`, `wnflag` and reverse SOA fields, their `Given` bits and IDs (39, 40, 41, 1307–1311) are ported |
| BSIM4v7 | bsim4v7_device.cpp (query) | b4v7ask.c | — | — | pre-47 | `dtemp` and the new output queries. `dtemp` is stored, as in 47, but cannot be queried |
| HFET1 | hfet1_load.cpp | hfetload.c | 10 | 12 | 47 | None. The DC-sweep charge hunks are ported |
| HFET1 | (KLU binding) | hfetinit.c | — | — | n/a | `HFETAbindCSCComplex` binding name |
| HFET2 | hfet2_load.cpp | hfet2load.c | 9 | 11 | 47 | None. The DC-sweep charge hunks are ported |
| HiSIM2 | hisim2_setup.cpp, hisim2_temp.cpp, hisim2_eval.cpp, hsm2eval_dep.hpp, hisim2_load.cpp, hisim2_mpar.cpp, hisim2_param.cpp, hisim2_devsup.cpp, hisim2_def.hpp, hsm2evalenv.hpp | hsm2set.c, hsm2temp.c, hsm2eval.c, hsm2eval_dep.h, hsm2ld.c, hsm2mpar.c, hsm2par.c, hsm2.c, hsm2def.h, hsm2evalenv.h | — | — | 47 (re-migrated, HiSIM2 2.8.0) | None. Generated from 47 with the migrator; the def header fields, `Given` bits and IDs are merged by hand into the adapter header. Setup forces `VERSION` 2.80, defaults `CODDLT` to 1 with the 2.80 `DDLTSLP`/`DDLTICT` defaults and the 2.80 range checks, and stores `wgate` and `lg` for the temperature routine. The temperature routine scales `NINVD` by `NINVDL`/`NINVDLP` and computes the depletion-mode constants. The eval applies the `C_m2cm` effective-field correction (hsm2eval.c:4767) and, with `CODEP=1`, runs the depletion-mode model from `hsm2eval_dep.h`. The tables list `codep`, `coddlt`, `ninvdl`, `ninvdlp`, the depletion-mode entries and the `vgsr_max` .. `vbdr_max` model entries. Adapter changes kept: `.hpp` includes, the `thread_local` load statics and the `mat` reference in the load |
| HiSIM2 | hisim2_device.cpp (SOA, query) | hsm2soachk.c, hsm2ask.c | — | — | not ported | neospice has no HiSIM2 SOA check, so the `vgs_max` .. `vbdr_max` limits are stored but not checked. The instance queries are hand-written in `query_param` |
| HiSIM_HV | hisimhv_model_card.cpp (version dispatch) | inpdomod.c (case 73), inpfindv.c | — | — | not ported (1.x) | neospice has only the HiSIMHV2 2.20 model. 47 sends a level-73 card whose `VERSION` starts with 1.1 or 1.2 to HiSIMHV1; neospice refuses such a card with an `UnsupportedInputError` that names the version. default, 2.0, 2.1 and 2.2 select HiSIMHV2. Any other `VERSION` leaves 47 with "Device type HiSIMHV version X not available in this binary" and the first instance that uses the model fails; neospice stops the same way, and an unused card is ignored in both. `NgspiceCompareTest.HisimhvVersion1CardIsRefusedNotRunAs220` and `InputErrorParity.HisimhvUnknownVersion*` cover it covers it |
| HiSIM_HV | hisimhv_load.cpp, hisimhv_eval.cpp | hsmhvld.c / hsmhv2ld.c, eval | 299 / 934 | 302 / 937 | 47 (equivalent) | None. Same declaration and comment changes |
| BSIM3, BSIM3v32, BSIM4, BSIM4v5, BSIM4v7, BSIMSOI, HiSIM2, HiSIM_HV | `*_convtest.cpp`, `*_device.cpp`, ucb_compat.hpp | `b3cvtest.c`, `b3v32cvtest.c`, `b4cvtest.c`, `b4v5cvtest.c`, `b4v7cvtest.c`, `b4soicvtest.c`, `hsm2cvtest.c`, `hsmhv2cvtest.c`, macros.h | — | — | 47 (translated) | None. `NEWCONV` is defined as in 47, so each load flags `CKTnoncon` only for junction limiting. The DEVconvTest file is translated by the migrator (`convtest` source role). It runs after the load on the same `CKTrhsOld`, state0 and instance values that NIconvTest reads |
| JFET2 | jfet2_load.cpp | jfet2load.c | 20 | 22 | 47 | None. The DC-sweep charge hunks are ported |
| JFET2 | jfet2_param.cpp | jfet2par.c | 4 | 6 | 47 | None. `DTEMP` writes `JFET2dtemp`, and the J-card parser passes `TEMP`, `DTEMP` and `OFF` to level 2 through `JFET2pTable` |
| MOS1, MOS3, MOS9 | devsup, def, mpar, setup, device (noise, query, convTest, trunc) | mos1/3/9 `*.c`, `*noi.c`, `*ask.c`, `*conv.c`, `*trunc.c` | — | — | 47 (re-migrated) | Only the `mos1mask.c`/`mos3mask.c` model queries (`nlev`, `gdsnoi`, `af`, `kf`); neospice has no model-query interface |
| VBIC | (see the VBIC section below) | | | | 47 (re-migrated) | |
| ASRC | asrc_device.cpp | asrcconv.c | — | — | 47 | The convergence test uses the new solution, as 47's `CKTrhs` does |
| ASRC | asrc_device.cpp | asrcask.c, asrctemp.c | — | — | n/a | No output-current query. The temp change only affects a message |
| ASRC | asrc_device.cpp, netlist_parser.cpp | asrcload.c, asrcacld.c, asrcpar.c, asrcset.c, asrc.c | — | — | 47 | None for DC, AC and transient. The output factor is `1 + tc1*d + tc2*d^2` with `d = temp + dtemp - 300.15` (300.15 K, not TNOM), inverted by `reciproctc=1`, times `m` or divided by it with `reciprocm=1`. It takes `CKTsrcFact` only in `MODETRANOP`. The card reads `m`, `reciproctc` and `reciprocm`. A V= source with equal nodes is rejected. Not ported: `asrcpzld.c` divides by the factor; neospice's pole-zero analysis uses the AC stamp, which multiplies by it |
| ASRC | expression_ast.cpp | inpptree.c, ptfuncs.c, inpcompat.c | — | — | 47 | `limit` is 47's ps macro with either bound order; `pow` is `PTpower`, `^`/`**` `PTpowerH`, with the `PT_POWER`/`PTF_POW` derivative trees; ps `pwr` is `pow`; `exp` is `PTexp` (linear above 14 in ps mode, 1e99 above 227.96) with the `PTF_EXP` derivative; `log10` has the `PTF_LOG10` derivative `M_LOG10E / u` through `PTdivide`. The `PTpwr` zero-base nudge in the constant-exponent derivative applies in every mode, and lt mode's `PTF_POW` derivative form is not modelled |
| RES, CAP (behavioral) | passive_compat.cpp, netlist_parser.cpp | inpcom.c inp_compat R and C branches, b_transformation_wanted, eval_tc, eval_m, eval_mvalue, inp_bsource_compat | — | — | 47 | The capacitance form with `m` given uses the G gain `m*1e9`; 47 prints `"%se9"` and gets `m`. The `enable_noisy_r` variable is not read, as neospice refuses `.control` scripts; the `noisy=` instance keyword is |
| E/G TABLE, XSPICE pwl | xspice_pwl.cpp, netlist_parser.cpp | inpcom.c inp_compat E and G TABLE branches, icm/analog/pwl/cfunc.mod (cm_pwl, limit_x_value), cm/cmutil.c (cm_smooth_corner), mif/mifload.c | — | — | 47 | The card becomes the linear E/G on `_int1`, a B source on `_int2` and a pwl A device, or a V source for a single pair. G reads `m=`. The A device takes its input from state 1 on the first iteration of a time point, limits it in `cm_pwl` and lowers trtol to 1. The `_int1`/`_int2` nodes are kept out of the results. The LTspice form `E n+ n- nc+ nc- table=(...)` is not implemented |
| E/G FREQ, XSPICE xfer | xspice_xfer.cpp, freq_card.cpp, netlist_parser.cpp, subcircuit_expand.cpp | inpcom.c replace_freq, icm/analog/xfer/cfunc.mod (cm_xfer), mif/mifload.c | — | — | 47 | The card becomes an `a_gen_NAME` xfer A device and, unless the expression is a node or `v(node[,node])`, `b_gen_NAME` on `gen_node_NAME`. The model sets no partial, so the DC output follows the input one iteration late; the AC gain is stamped per frequency. `xfer` takes the 17th analog.cm slot. The `transient` warning of cm_xfer is not printed. 47 runs `inp_remove_ws` and `inp_fix_param_values` on these cards before `replace_freq`, so a table that follows `=` with no keyword and starts with `(` has its first group braced and evaluated by numparam (a value of 30 for `( 1e3,-6,30)`); `parse_freq_card` reproduces both passes and the `.model` brace groups are evaluated before the table is read, so cm_xfer gets 3N-2 values, rejects the table and the output stays 0, as in 47 |
| VSRC | vsource.cpp | vsrcload.c, vsrcacct.c | 337, 233 | 355, 239 | 47 | PULSE `PW` and pulse count, SIN and EXP defaults, SFFM, PWL `td=`/`r=` (also inside the parentheses, and with an odd coefficient count read by position) and the `CKTsrcFact` mode gating follow 47. The `ngbehavior=xs` PULSE phase follows 47. Not ported: TRNOISE and TRRANDOM (47 random number generators) and EXTERNAL are refused |
| VSRC | vsource.cpp | vsrcpar.c, vsrcask.c, vsrc.c, vsrcdefs.h | — | — | n/a | SOUND/FILE sources and vector queries |
| ISRC | isource.cpp | isrcload.c, isrcacct.c | 309, 231 | 335, 254 | 47 | As VSRC, including the `CKTsrcFact` gating (a DC current source is scaled twice in `MODETRANOP`). `ISRCaccept` keeps its older PULSE corner rule (`CKTbreak` and `SAMETIME`), as 47 does |
| ISRC | isource.cpp, isource.hpp | isrcpar.c, isrc.c, isrcdefs.h | 162, 128, 84 | 182, 128, 90 | 47 | None. `M` multiplies the load and AC values (isrcload.c, isrcacld.c); `AC` without a magnitude is 1 (isrctemp.c) |
| RES | resistor.cpp | resparam.c | 56 | 62 | 47 | None. A given |R| < 1e-12 becomes ±1e-12 Ω. A card without a value takes the sheet resistance, the model R or 1 mΩ (restemp.c). A temperature factor of exactly zero gives an infinite conductance and the operating point fails, as in 47 (no 1 mΩ clamp). `TEMP` below 1e-6 K is 0 K and given |
| RES | resistor.cpp, model_cards.cpp | restemp.c (RESupdate_conduct), ressetup.c, resmpar.c, res.c | — | — | 47 | None. `TCE`, model `TNOM`, `RSH`/`NARROW`/`SHORT`/`DEFW`/`DEFL` with instance `W`/`L`, model `R`, and `AC=` with the temperature factor, `SCALE` and `M`. `.options scale` multiplies instance `W` and `L` as resparam.c does (the model `DEFW`/`DEFL` are not scaled) |
| CAP | capacitor.cpp, model_cards.cpp | captemp.c, capsetup.c, capmpar.c, cap.c | — | — | 47 | None. Model `CAP`, `CJ`/`CJSW` geometry with `THICK`/`DI`/`DEL`, instance `W`/`L` (multiplied by `.options scale` as capparam.c does) and model `TNOM` |
| IND | inductor.cpp, model_cards.cpp | indtemp.c, indsetup.c (Lundin), indmpar.c, ind.c | — | — | 47 | None. Model `IND`, `CSECT`/`DIA`/`LENGTH`/`MU`/`NT`, instance `NT` and model `TNOM` |
| IND, MUT | inductor.cpp, coupled_inductor.cpp | indload.c (mutual loop), indtrunc.c, muttemp.c, mutsetup.c, mutacld.c, mutparam.c | — | — | 47 | None for DC, AC and transient. `M = k*sqrt(fabs(L1*L2))` from `INDinduct` after INDtemp; the mutual flux, including the UIC `IC=` term, is in each inductor's flux state and goes through `NIintegrate` and `CKTterr`; the K device stamps `-M*ag[0]`. Any `k` is accepted. Not ported: the MUTtemp inductive-system (Cholesky) stderr report, and `mutpzld.c`, as neospice's pole-zero analysis uses the AC stamp |
| SW, CSW | switch.cpp, netlist_parser.cpp, model_cards.cpp | swparam.c, cswparam.c, swsetup.c, cswsetup.c | — | — | 47 | None for the `ON`/`OFF` flags and the `CKTgmin` default off conductance. The state machine is a separate item |
| SW, CSW | switch.cpp | swload.c, cswload.c, swtrunc.c, cswtrunc.c, swacload.c, cswacld.c | — | — | 47 | None. SW and CSW are translated separately; the switch state and control value are the two circuit states of each instance. Hand-translated (no migrator descriptor). `swpzload.c` and `cswpzld.c` equal the AC load, which neospice's pole-zero analysis uses |
| CSW (PSpice ISWITCH with ION/IOFF) | switch.cpp, model_cards.cpp | inpcompat.c (ISWITCH), xtradev/aswitch/cfunc.mod, mifload.c, mifsetup.c | — | — | 47 | `.ac` only. `cm_aswitch` with `log=TRUE limit=TRUE` for `.op`, `.dc` and `.tran`: log-linear resistance clamped to `[r_on, r_off]`, the analytic partials stamped as MIF_ICIS on the control branch and MIF_VCIS on the port with their Newton terms, the MIFload input limit and input-mode rules for both ports, and the two `old_input` states. `.ac` stamps the linearization (`+1/r`, the in-band control gain) instead of 47's negated `AC_GAIN`, a proven 47 defect (see [source compatibility](source-compatibility.md)) |
| SW (PSpice VSWITCH with VON/VOFF) | switch.cpp | inpcompat.c (VSWITCH), xtradev/pswitch/cfunc.mod, mifload.c | — | — | 47 | `.ac` only. `.op`, `.dc` and `.tran` follow `cm_pswitch` with its `cm_analog_auto_partial` Jacobian. `.ac` stamps the linearization (`+1/r`, the in-band control gain, no control-port load) instead of 47's negated `AC_GAIN`, a proven 47 defect (see [source compatibility](source-compatibility.md)) |
| SW, CSW | switch.cpp | swnoise.c, cswnoise.c | — | — | 47 (translated) | None. Thermal noise `4kT*G` of the present state: `1/RON` when on, the off conductance when off. The smooth (XSPICE `pswitch`) form has no noise, as in 47 |
| RES | resistor.cpp, netlist_parser.cpp | resnoise.c | 86 | 89 | 47 (translated) | None. Thermal noise at the instance temperature and flicker noise `m*KF*fabs(I/m)^AF/(area*f^EF)`, with the area `(L-2*SHORT)^LF*(W-2*NARROW)^WF` when W or L is given. `NOISY=0` (or `NOISE=0`) makes the resistor noiseless |
| JFET2, MES, DIO | jfet2_device.cpp, mes_device.cpp, dio_device.cpp | jfet2noi.c, mesnoise.c, dionoi.c | — | — | 47 (translated) | None. The flicker source is evaluated for any `KF` and `AF`, including negative `KF`; the diode uses the instance `TEMP`/`DTEMP` |
| BSIM3v32, BSIM4v7, BSIMSOI | bsim3v32_device.cpp, bsim4v7_device.cpp, bsimsoi_device.cpp | b3v32noi.c, b4v7noi.c, b4soinoi.c | — | — | 47 (translated) | None in the routines. They are hand-translated line for line (the migrator generates only noise stubs), without clamps or skipped sources. The BSIM3v32 routine keeps the 3.2.4, 3.2.3 and older branches, and the model card's `VERSION` text selects among them as in 47 |
| HiSIM2, HiSIM_HV | hisim2_device.cpp, hisimhv_device.cpp | hsm2noi.c, hsmhv2noi.c | — | — | 47 (translated) | None. The temperature is `CKTtemp`, replaced by `TEMP` and offset by `DTEMP` (HiSIM2) or by `DTEMP` and the self-heating rise (HiSIM_HV). The induced gate noise uses the gate and drain adjoint voltages; HiSIM_HV `RD`/`RS` noise follows `CORSRD` and `CORDRIFT` |
| RES, CAP, IND | resistor.cpp, capacitor.cpp, inductor.cpp | restemp.c, captemp.c, indtemp.c (messages) | — | — | n/a | The "dtemp ignored" message, silenced during sensitivity analysis, is not printed |
| TRA | tline.cpp, netlist_parser.cpp | trasetup.c, tratemp.c, traload.c, traacld.c, traacct.c, tratrunc.c, traparam.c | — | — | 47 | None. The four `CKTmkVolt` unknowns (i1, i2, int1, int2) and the 22 TSTALLOC entries; the MODEDC cross terms `-(1-CKTgmin)*Z0`; the MODEINITTRAN delay table from the operating point or from V1/I1/V2/I2 under UIC; the MODEINITPRED interpolation, including the early return when two delay times are equal. The T card reads the TRApTable keywords, needs Z0 and does not check its sign; TD defaults to NL/F. As in 47, TD=0 fails with "Timestep too small" |
| LTRA | ltra.cpp, netlist_parser.cpp, transient.cpp, newton.cpp | ltraload.c, ltramisc.c, ltratrunc.c, ltraacct.c, ltrasetup.c, ltrampar.c | — | — | 47 | None for the RC, LC and RLC lines. The RLC and RC convolutions run from the first timepoint; the h2 integral uses `h2lovalue2`/`h2hivalue2`; MODEINITTRAN without UIC takes the port values from the operating point; `LTRAtrunc` cuts the step to TD on a slope change with NOSTEPLIMIT; `maxSafeStep` uses the circuit reltol and abstol; `.options trytocompact` selects linear interpolation and compacts the history; a missing delayed timepoint fails the Newton iteration. HALFCONTROL, CHOPREL, CHOPABS and FULLCONTROL are not model parameters. As in 47, `trytocompact` on an LC line does not finish |

### VBIC

VBIC was re-migrated from ngspice 47 with `tools/ngspice_migrate`:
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

### Analysis files

| Upstream file | neospice location | dist42 | dist47 | Verdict | Missing ngspice 47 hunks |
|---|---|---|---|---|---|
| cktterr.c | ckt_terr.hpp; copies in capacitor.cpp and inductor.cpp | 65 | 67 | 47 | None. The order-3 `cbrt` branch is ported, but a transient never reaches it: dctran.c raises the order only from 1 to 2 |
| niinteg.c, nicomcof.c | ni_integrate.hpp | 43 | 43 | unchanged upstream | — |
| ckttrunc.c | transient.cpp (`ckt_trunc`) | 709 | 711 | 47 | None. The reference build has no `PREDICTOR`, so 47 ignores `.option newtrunc`; neospice ignores it with the same warning and has no node-voltage LTE path |
| niconv.c | newton.cpp | 247 | 247 | 47 | — |
| niiter.c | newton.cpp | 359 | 359 | equivalent | Bookkeeping only. The `ipass` extra MODEINITFLOAT iteration after MODEINITFIX with nodesets is ported |
| cktload.c (nodeset and `.ic` block), cktic.c | newton.cpp (`load_nodeset_ic`, `seed_nodeset_ic`), circuit.cpp | — | — | 47 | None. See the `.nodeset` and `.ic` finding below |
| inppas3.c | netlist_parser.cpp (`apply_node_parm_cards`), subcircuit_expand.cpp | — | — | 47 | None. The cards are read after every device card; see [.nodeset and .ic cards](source-compatibility.md#nodeset-and-ic-cards) |
| inpcom.c (`inp_read` letter case, `is_xspice_model`, `keep_case_of_cider_param`) | tokenizer.cpp (`ngspice_case_fold`) | — | — | 47 | None for the XSPICE, non-CIDER reference build. The `.control` and command-file exceptions are not ported because neospice drops those lines; see [Letter case](source-compatibility.md#letter-case) |
| dctrcurv.c | dc.cpp | 516 | 516 | 47 (re-translated) | XSPICE event-driven path, sensitivity, pause/resume and the `newcompat.hs` branch are not ported. The `hs` branch calls CKTop for every point without the ITL2 NIiter; neospice has no HSPICE compatibility mode to select it. See the DC sweep finding below |
| cktop.c | dc.cpp (`ckt_op`), convergence.cpp | 857 | 857 | 47 | None. One `ckt_op` serves `.op`, DC sweep points, the transient operating point, `.tf` and `.pz`. It reads `noopiter`, `gminsteps` (dynamic and true gmin, `dyngmin`, spice3 gmin), `srcsteps` (Gillespie, spice3), `gminfactor` and `gshunt`. See the CKTop finding below |
| dcop.c | dc.cpp | 542 | 532 | n/a | Final-reload failure handling only |
| optran.c | convergence.cpp | 930 | 933 | 47 | `CKTag[]` is cleared when OPtran finishes, and `maxord` gates the order raise. The step stops shrinking only at the circuit's CKTdelmin: 0 for `.op`, `.dc`, `.ac`, `.tf` and `.pz`, and 1e-11*CKTmaxStep of the `.tran` in the transient operating point, with the 47 delmin/olddelta rule and no 2*delmin floor (XSPICE build). OPtran never advances CKTtime, so sources, B-source `time` and T-line delay history are evaluated at the CKTtime CKTop found; only LTRA's CKTtimePoints history records the OPtran time. The `optran` command is a `.control` command, so neospice sets its state only through `SimOptions` (`optran`, `optran_step`, `optran_final`). The ramp time is not ported |
| dctran.c | transient.cpp, timestep.cpp | 809 | 793 | 47 (re-translated) | None for the XSPICE configuration of both reference builds; the event-driven XSPICE, sensitivity and pause paths are not ported. The loop is the 47 accepted-point block (nextTime/resume) and the `for(;;)` retry loop, which never limits delta again. Breakpoints use the CKTsetBreak/CKTclrBreak table with the AlmostEqualUlps tests and no 2*delmin floor. A step is accepted only when `newdelta > .9*delta`, the order-2 CKTtrunc runs at every accepted order-1 point, Newton and truncation failures share the delmin/olddelta rule, a retried step starts Newton from the last iterate of the failed or rejected attempt (CKTrhsOld is not restored), and the run ends within 100 ULPs of the final time with no attempt limit. `CKTag[]` is cleared before the OP, at the end and on "Timestep too small"; `.options maxord=1` keeps backward Euler; `.options minbreak` sets CKTminBreak, with 10*delmin only when it is zero |
| traninit.c | transient.cpp (`transient_max_step`) | — | — | 47 | None. CKTmaxStep is TMAX when given, else TSTEP or (TSTOP-TSTART)/50 as `.options nostepsizelimit` selects; CKTdelmin = 1e-11*CKTmaxStep |
| acan.c | freq_utils.hpp | 281 | 264 | 47 | — |
| noisean.c | noise.cpp | 287 | 305 | pre-47 | The input source may be a V or an I source, as in 47. Missing: re-solving the operating point at each frequency when a source uses `hertz` (47:371-429; AC has the same step, acan.c:251-300). neospice refuses an AC or noise analysis on a circuit with a B source naming `hertz` (`UnsupportedInputError`). The sweep integrates each noise source with `Nintegrate` for the integrated plot (ninteg.c, resnoise.c), checked against 47 for resistors (thermal and flicker), diodes, BJT, MOS1/2/3/9, BSIM3, BSIM4, JFET, JFET2, MES, one HFET model and HiSIM2. A point-per-summary value and a `.save` card are not ported and are refused when the raw file is written. The `NOISE Operating Point` plot (`keepopinfo`) is written as in 47 |
| nevalsrc.c | noise.cpp | 178 | 177 | n/a | S-parameter branch only |
| pzan.c, nipzmeth.c | pz.cpp | 132, 276 | 133, 276 | differs from both | neospice is not a port of the Muller method. It takes the finite generalized eigenvalues of the function 47 searches (cktpzset.c): Vi/Ii for the poles of a voltage input, the determinant for a current input, Vo/Ii for the zeros, with an AC V source open (vsrcpzld.c). The roots equal 47's to rounding where Muller converges, and 47 writes fewer roots where it reports `Pole-zero iteration limit reached`. The `Distortion Operating Point` plot (`keepopinfo`) is written as in 47; `.pz` of a circuit with XSPICE event instances is refused |

### Findings that change results

1. **DC sweep state handling (resolved 2026-11-04).** In both versions,
   `dctrcurv.c` does the following:
   - rotates the state vectors before every point;
   - sets `CKTdelta` and `CKTdeltaOld[]` to the sweep step;
   - solves the first point with `MODEINITJCT`;
   - starts each later point with `MODEINITPRED`;
   - copies state 0 into state 1 after the first point;
   - restarts with `MODEINITJCT` when an outer nested sweep source steps.

   `src/core/dc.cpp` used to start each later point from the previous
   solution with `MODEINITFIX`, never rotated the states, and did not reset
   when the outer source stepped. It is now a translation of the 47 loop. That
   covers the ITL2 NIiter per point, the full `CKTop` sequence with
   `MODEDCTRANCURVE` when that NIiter fails, the stop test, resistor and `TEMP`
   sweeps, and `CKTtime`, which B sources read as `TIME`. neospice's own
   convergence aids run only after the whole reference sequence has failed.
   Errors against 47, before and after:

   | Comparison | Before | After |
   |---|---|---|
   | MES sweep with charges | 9.9e-5 on `v(d)` (test disabled) | 5e-11 (1e-6 floor) |
   | JFET sweep into forward bias | 3.0e-4 on `i(vg)` at 0.75 V | identical |
   | MOS2 weak inversion, `M=4` | 1.5e-2 on a 2.2 pA `i(vd)` | identical |
   | BJT `AREA`/`M`/`TEMP`, `Vb` sweep | 1.2e-3 on `i(vb)` | identical |
   | BJT TLEV models, `Vcc` inside `Vb` | 8.9e-4 on `i(vb)` | identical |
   | `TEMP`, resistor and nested `TEMP` sweeps | not supported | ≤3e-16 |
   | B-source `TIME` during a sweep | 65% on `v(y)` | identical |

   The MES floor is the one of its operating-point test. Below pinch-off, the
   operating point itself differs from 47 by 5e-17 A on a 9.2e-12 A current.
   The `TEMP` sweep's 3e-16 difference on `i(vcc)` also appears in the
   operating point at the same temperature.
2. **MOS1 and MOS3 noise (fixed).** The 47 `NLEV`/`GDSNOI` flicker and
   channel noise and the instance-temperature thermal sources are ported from
   `mos1noi.c`/`mos3noi.c`; MOS9 follows `mos9noi.c`. Before the fix, an
   `NLEV=2` fixture with `KF=1e-24` and `AF=1.2` gave 2.0e-8 V²/Hz at 10 Hz in
   neospice against 7.3e-14 V²/Hz in 47.
3. **MOS1, MOS3 and MOS9 noise with `M`≠1 (fixed).** `M` is no longer applied
   a second time; the `mos1ask.c`/`mos3ask.c`/`mos9ask.c` queries are also
   unscaled. The neospice-only MOS1 `TRANOP` convergence-test skip was removed
   (47 `mos1conv.c` has none); MOS9 gained its 47 `mos9conv.c` test.
4. **BSIM4v7 `DTEMP`, sources, resistors and the Z card (fixed November
   2026).** These now follow ngspice 47 and have comparisons in
   `tests/unit/test_ngspice47_audit.cpp`:
   - BSIM4v7 accepts and stores the instance `dtemp`;
   - PULSE with five values or `PW=0` uses PW = 0, and the eighth value is the
     number of pulses;
   - SFFM has `TD`, the phases, the `MDI` clamp and the 47 defaults;
   - PWL `td=` and `r=` work on voltage and current sources;
   - a zero resistor becomes 1e-12 Ω, and resistor noise uses the instance
     temperature;
   - the Z-card device follows `LEVEL` only. Levels 2–4 (MESA) fail with a
     clear error, because MESA is not implemented.
5. **Integration options (fixed November 2026).** `.options maxord` is read,
   `CKTag` is cleared after a transient and after OPtran, and
   `.options newtrunc` is ignored as in the reference build. The `.tran`
   TMAX and TSTART, `.options minbreak` and `.options nostepsizelimit` now
   reach the step controller as traninit.c and dctran.c use them.
6. **`hertz` in AC and noise (refused).** See the `noisean.c` row in the
   analysis table.
7. **Parse fix.** The token after a source function's closing parenthesis
   was lost, so `PULSE(...) AC 1` had no AC magnitude.
8. **VBIC (fixed).** The breakdown term, the `Irci` gmin current, the 0.1 Ω
   resistance clamp, the `.options tnom` dependence, the missing convergence
   test, the missing AC overlap capacitances, the noise temperature and `M`,
   and the query scaling are fixed by the 47 re-migration.

9. **Native passive, source and switch parameters (fixed November 2026).**
   The R, C, L, V, I, S and W cards read the parameters of the 47 tables, and
   their setup and temperature code is translated from `restemp.c`,
   `capsetup.c`/`captemp.c`, `indsetup.c`/`indtemp.c`, `vsrctemp.c`,
   `isrctemp.c`/`isrcload.c`/`isrcacld.c` and `swsetup.c`/`cswsetup.c` with
   the presence flags (see [native cards](source-compatibility.md#native-passive-source-and-switch-cards)).
   Before the fix, a resistor with only a sheet-resistance model was 1 mΩ,
   `TCE` and every model `TNOM` were ignored, `AC=` was dropped (only the
   non-47 `RAC=` was read), a C or L card with a model and no value was
   rejected, a bare `AC` gave no excitation, `I ... M=4` gave 1×, `S ... ON`
   started off, and the default `ROFF` was 1e12 Ω whatever `gmin` was.
   `tests/unit/test_native_passive47.cpp` compares each item with ngspice 47.

10. **Transmission lines (fixed November 2026).** The T element had no
    internal unknowns and stamped the exact cross term `-Z0` at DC. With an
    inductor across both ports (the KFB101 and KFB801 subcircuits), the T and
    inductor equations were then dependent and the operating point was wrong;
    47's `-(1-CKTgmin)*Z0` leaves a `gmin*Z0` series resistance and every node
    at 0.5 V. The T card now reads only the TRApTable keywords. The LTRA load
    skipped the convolutions at the first timepoint, took the h2 integral
    from the h1 bounds, kept IC= values without UIC, read V1/I1/V2/I2 without
    SPICE suffixes, ignored the step limit with NOSTEPLIMIT, used fixed
    tolerances in `maxSafeStep`, ignored `trytocompact` and read four
    keywords that 47 does not have. `tests/unit/test_tra47.cpp` and
    `tests/unit/test_ltra47.cpp` compare each item with ngspice 47.

11. **UIC device initial conditions (fixed November 2026).** ngspice 47
    `CKTic` (cktic.c) calls `DEVsetic` for every device under `MODEUIC`,
    before the first load. Each `*getic` routine fills an instance IC that the
    card does not give from `CKTrhs`, which holds the `.ic` value of each
    node, else its `.nodeset` value, else 0. neospice had no such pass, so a
    transistor or diode with only node `.ic` values started from 0 V: a diode
    with `.ic v(a)=0.8` gave 9.9 mV at the first point against 47's 0.799 V.
    The getic routines of BJT, VBIC, diode, JFET, JFET2, MES, HFET1, HFET2,
    MOS1/2/3/9, BSIM3, BSIM3v32, BSIM4v7, BSIMSOI, HiSIM2, HiSIM_HV and VDMOS
    are now translated by the migrator into `<device>_getic.cpp` (the
    descriptors list them as the `getic` source). `Device::set_uic_initial_conditions`
    runs them from `compute_dc_operating_point` before the UIC load. Hand
    fills: the gendefs.h accessor macros in the def headers that lacked them,
    and the `hfetdefs.h` include the migrator leaves in `hfet1_getic.cpp`.
    The capacitor already took an omitted IC from the node voltages, and IND
    has no `DEVsetic`. `UicDeviceInitialConditionsFromNodeValues` in
    `tests/unit/test_ngspice_compare.cpp` compares node-only `.ic`,
    instance-only `IC=` and both given with 47 for 15 devices.

12. **`.nodeset` and `.ic` enforcement (fixed November 2026).** ngspice 47
    `CKTic` (cktic.c) creates the diagonal element of each `.nodeset` and
    `.ic` node and seeds the start vector with the `.nodeset` value, then the
    `.ic` value, for every analysis with `do_ic` set. `CKTload`
    (cktload.c:121-175) then forces those rows in MODEDC: the nodesets in
    MODEINITJCT and MODEINITFIX, and the `.ic` values in every MODETRANOP
    iteration without UIC. `ZeroNoncurRow` zeros the row's node-voltage
    elements. A row that also holds a branch-current element gets a 1e10
    diagonal and a 1e10-scaled right-hand side. Any other row gets a unit
    diagonal. Both right-hand sides are scaled by `CKTsrcFact`. NIiter adds
    one MODEINITFLOAT iteration after MODEINITFIX when there are nodesets
    (`ipass`). neospice only used the values as a start vector. `.nodeset`
    won over `.ic`, and the DC sweep did not seed `.ic`. The transient
    operating point was solved without `.ic`, and the `.ic` values were then
    written over it. The other nodes and the capacitor history therefore
    started from an inconsistent point. A bistable latch with a `.nodeset`
    stayed at its symmetric point, where 47 selects the requested state.
    The block is now ported into `newton_solve`, `Circuit::finalize` adds
    the diagonal elements, and every analysis seeds the CKTic vector except
    `.tf`, which has `do_ic` 0 (tfsetp.c). `tests/unit/test_nodeset_ic_compare.cpp`
    compares the transient OP with `.ic`, a `.ic` on a source node, `.ic` with
    `.nodeset` on one node, a latch selected by `.nodeset` in `.op`, `.tran`,
    UIC and `.ac`, and a DC sweep started from `.ic` with 47. A `.tf` whose
    deck has a `.nodeset` and no earlier `do_ic` analysis makes 47 crash:
    `CKTload` writes through the diagonal pointer that only CKTic creates.
    neospice forces the nodeset rows there as 47 does after an `.op`.

13. **CKTop operating-point policy (fixed November 2026).** ngspice 47
    `CKTop` (cktop.c:25-110) runs one NIiter unless `.options noopiter` is
    set. It then runs gmin stepping when `gminsteps` >= 1: with 1,
    `dynamic_gmin` and then `new_gmin`, or `dynamic_gmin` alone when the
    `dyngmin` variable is set; above 1, `spice3_gmin`. Next comes source
    stepping when `srcsteps` >= 1: with 1, `gillespie_src`; above 1,
    `spice3_src`. Last comes OPtran. `gminfactor` is `CKTgminFactor` in the
    gmin methods, and `gillespie_src` starts its zero-source gmin steps from
    `CKTgshunt` when that is positive. `.op`, the transient operating point
    (dctran.c:237), `.tf` (tfanal.c:44) and `.pz` (pzan.c:41) all call it.
    neospice read none of these options, not even `gshunt`, and always ran
    the default sequence. The transient operating point, `.tf` and `.pz`
    each had a private chain: Newton without the 100-iteration floor,
    dynamic gmin, Gillespie and then neospice's pseudo-transient, with no
    true gmin and no OPtran. `.tf` also ran a full `.op` first, threw it
    away and solved again from the state that `.op` left. Gillespie's
    stepping used `ITL1` instead of `ITL2`, started its zero-source steps
    from `max(gmin, gshunt)`, and stepped with the analysis's diagonal
    instead of `CKTgshunt`. Now one `ckt_op` in `dc.cpp` is the CKTop
    translation and every analysis calls it once. `spice3_gmin` and
    `spice3_src` are translated. `tests/unit/test_cktop_policy_compare.cpp`
    checks the stage that gives the operating point, from the 47 notes
    ("Dynamic gmin stepping completed", "Source stepping completed", ...),
    and the solution against 47. It covers `noopiter`, `dyngmin`,
    `gminfactor`, `gminsteps` 0 and 3, `srcsteps` 0 and 4, `gshunt` below
    `gmin`, the transient operating point, `.tf` and `.pz`, and `optran`
    deselected. `CKTdiagGmin` is one persistent circuit value with 47's
    lifecycle: 0 at creation, `CKTgshunt` after `dynamic_gmin` and
    `spice3_gmin` (cktop.c:252,324), `CKTgmin` after a `gillespie_src` whose
    zero-source point converged (cktop.c:643), untouched by a direct Newton
    and never reset between analyses. The same test file checks a transient
    with `gshunt=1e-3` after each stage, an `.op` followed by `.tran`, and a
    `uic` transient with and without an earlier `.op` against 47.
    The analyses of one run follow `CKTdoJob`. They run in `analInfo[]`
    order, with the last card of a type first. Each operating point starts
    from the CKTrhsOld that the previous analysis left, and a `uic`
    transient leaves MODEUIC for the operating points after it.
    `tests/unit/test_analysis_order_compare.cpp` checks this against 47:
    bistable B-source decks after a DC sweep, AC, transient and `.pz`,
    and a `.sens` after a transient; the raw plot sequence; and a JFET2
    `.tf` after a `uic` transient.

    OPtran itself (optran.c) cut a failed step only down to 1e-11 times its
    100 ns step, 1e-18 s, and evaluated sources, B-source `time` and T-line
    delays at its own advancing time. In 47 the floor is CKTdelmin, which
    cktdojob.c copies from a task field that no option sets, so it is 0
    for `.op` and every other analysis except the transient operating
    point, where TRANinit has set 1e-11*CKTmaxStep. OPtran also keeps its
    time in a local variable and never sets CKTtime, so time-dependent
    elements stay at time 0. The SIOV varistor models of `siov.lib`, which
    47 solves only when OPtran converges at a step near 1.5e-20 s, fell
    through to neospice's own aids at a zero solution, and a delay line in
    the LMV761 macromodel reached the other comparator state. Now OPtran
    reads CKTdelmin from `IntegratorCtx::delmin`, which the transient sets
    for its operating point, and evaluates those elements at the CKTtime it
    was called with. `tests/unit/test_optran_psa_compare.cpp` (the
    B80K1100 varistor in PSpice mode) and
    `CktopPolicyCompare.OptranEvaluatesTimeDependentElementsAtCkttime`
    (PULSE, B-source `time` and a T line) compare the stage and solution
    with 47.

    Deliberate exceptions: after the whole 47 sequence fails, where 47
    reports that the operating point could not be simulated, neospice still
    tries its own aids. These are gain stepping, pseudo-transient
    continuation, an OPtran retry from the continuation state, a guess from
    the node classification, variable-gain homotopy and Newton with matrix
    equilibration. They never run while a 47 stage can still succeed, so
    any circuit that 47 solves takes the 47 path. They start from the state
    the reference stages left before OPtran: a failed OPtran restores the
    solution and the device states, and `ckt_op` also restores the solver
    (`NeoSolver::clone`, an exact copy of the matrix with its pivot order
    and fill-ins) and the integrator coefficients it saved before OPtran.
    Without that, the matrix OPtran factored at every delta down to a
    denormal one with an infinite `ag[0]` (CKTdelmin = 0) changed every aid
    after it. `OptranPsaCompare.AidsAfterAFailedOptranStartFromTheStateBeforeIt`
    checks the restored path on a deck where every 47 stage fails for a
    structural reason (a Newton cycle, a source-stepping fold, no capacitor
    at the cubic node): the aids give bit-identical results with OPtran run
    and with OPtran deselected. The LTC1541 macromodel of `lin_tech.lib`
    does not give a fixed outcome. Over 40 orders of the lines of its
    driven deck (without `.NODESET`), 47's OPtran converged in 21, failed in
    16 and did not return within 30 s in 3, and the converged points spread
    over 3.9 mV. The deck carries about 3.9e7 A around a loop through a node
    held by 100 kΩ, so 1 mV there is one rounding step of that current.
    Which decks the aids rescue depends on this starting state and on the
    deck. The library's `LTC1541_REF/LT` carries `.NODESET V(412)=1.2`, and with it the aids
    rescue none of the five driven LTC1541 `_ref` fixtures of the KiCad
    corpus. They do not rescue the driven AD605 fixture of `analog.lib`
    either. 47 fails all six. A
    failed earlier stage can leave a limiting state from which one of them
    finds a point that 47 does not. Such a point is not a 47 result. On
    arm64, 47's OPtran of the SIOV decks of that family never returns (the
    corpus records the failure class `timeout` after 120 s), so there is no
    47 result to match. Not
    ported: the `newcompat.hs`
    DC sweep branch, as neospice has no HSPICE mode, and the OPtran ramp
    time. With `noopiter` and UIC, 47's NIiter swaps `CKTrhs` and
    `CKTrhsOld` on every UIC load inside the gmin steps; neospice does not
    model that swap.

Other open differences:

- Diode instance `IC=` is stored without `DIOinitCondGiven`, as in 47's
  `dioparam.c`, so `DIOgetic` always replaces it with the node voltages and
  `IC=` has no effect under UIC. `UicDiodeInstanceIcIsIgnoredLike47` compares
  against 47.
- BSIMSOI and HFET2 UIC decks with `.ic` fail to converge at t = 0 and
  HiSIM_HV level 73 fails `HSMHVtemp`, with or without the getic pass. These
  are not in the UIC comparison. The HiSIM2 UIC drift from 47 came from the
  2.7.0 sources; with the 2.8.0 sources, `IC=` and node `.ic` decks match 47.
- With `OFF`, the 47 JFET and MES loads keep `icheck` set in `MODEINITFIX`.
  ngspice 47 then reaches the operating point only through gmin and source
  stepping, then the transient OP. The final operating point matches neospice.
- The HiSIM2 `ac_stamp` carries no `m` factor, as `hsm2acld.c`: the eval and
  `HSM2temp` already scale the currents, charges and resistor conductances by
  `M`. AC, noise and pole-zero results with `m` other than 1 match 47.
- The BSIM3 and BSIM3v32 checks print their "Model = (null)" banner to stderr because the
  model name is never set, and the HiSIM_HV setup message prints "(null)" as
  the model name. Results are not affected.
- BSIM3 and BSIM4 model selection follows `inpdomod.c:271-314` by the VERSION
  prefix. neospice has no BSIM3v0 (VERSION 3.0), BSIM3v1 (3.1) or
  BSIM4v6 (4.6) device and refuses such a card with an
  `UnsupportedInputError` (`Unsupported model VERSION: ...`) when an instance
  uses it. LEVEL=54 selects BSIM4 like LEVEL=14. No VERSION, VERSION default
  or a VERSION that starts with 4.8 selects the BSIM4 (4.8.3) device; VERSION
  4.7 selects BSIM4v7 and VERSION 4.0 to 4.5 BSIM4v5. Each takes its own DEVices position for setup and load.
  The 4.8 instance parameters `mult_i`, `mult_q` and `mult_fn` are rejected on
  a 4.7 card with 47's "unknown parameter". In PSpice
  mode LEVEL=6 and 7 become BSIM3v32 (VERSION 3.2.4) and LEVEL=8 becomes
  BSIM4v5 (VERSION 4.5.0), as `inpcompat.c:754-810`. Level 7 outside PSpice mode is
  refused as 47's "Device type MOS7 not available in this binary".
- A Z-card HFET1 or HFET2 instance accepts `ic=vds,vgs`. ngspice 47 rejects
  `ic` with "unknown parameter (ic)" and accepts only `icvds` and `icvgs`.

## Review requirements

Retain upstream copyright notices and component-specific license terms.
Check shared state before exposing a model to parallel jobs. Preserve explicit
errors for unsupported behavior and original tolerances for reference tests.
Update capabilities and relevant compatibility notes when support changes.
The [roadmap](ROADMAP.md) tracks additional models and Verilog-A work.

## ngspice 47 re-migrations

| Device | Status |
|---|---|
| MOS2 | Re-migrated from 47 (load, tables, constants, noise, trunc, convTest, ask). |
| BJT | Re-migrated from 47 (temp/area scaling, load, setup, tables, AC excess phase, noise, trunc, ask, SOA, instance table). |
| MOS1, MOS3, MOS9 | Noise (`NLEV`, `GDSNOI`, instance temperature, single `M`), ask, convTest and trunc re-migrated from 47; the MOS1 `TRANOP` convTest skip removed. |
| BSIM3 | Re-migrated from 47 with the migrator (setup, temp, load, mpar, param, tables, def fields, check logic) and the devsup.c ACM routines. Tests: `tests/devices/bsim3` (ACM=0/2/3/12, Rds check, NGATE threshold, SOA reverse limits, `icv*` instance entries). |
| BSIM3v32 | Re-migrated from 47 with the migrator (setup, temp, load, mpar, param, tables, def fields, check version match), the devsup.c ACM routines, `VERSION` text on the model card and the `LMLT` length query. Tests: `tests/devices/bsim3v32` (ACM=0/2/3/12, DC sweep, `LMLT`, NGATE threshold, SOA reverse limits, version 3.2 sidewalls, version 3.2.2 and 3.245 noise). |
| BSIM4 | Migrated from 47 `bsim4` (BSIM4.8.3) with the migrator as its own device: setup, temp, load, AC load, mpar, param, geo, check, convTest, getic and tables; noise and queries follow b4noi.c and b4ask.c. Tests: `tests/devices/bsim4` (default-VERSION op, tran, AC and NQS AC; mobMod 4 and 6, VERSION 4.8.0, KETAC, `mult_i`/`mult_q`/`mult_fn` transient, noise and queries, GIDLCLAMP), `noise47_bsim4_*.cir`, `MosfetParser.Level14NmosCardInstantiatesDevice` and `InputErrorParity.Bsim4MultiplierParametersFollowTheSelectedVersion`. |
| BSIM4v5 | Migrated from 47 `bsim4v5` (BSIM4.5.0) with the migrator as its own device: setup, temp, load, AC load, mpar, param, geo, check, convTest, getic and tables; noise, queries, truncation and SOA follow the 47 routines. Tests: `tests/devices/bsim4v5` (RDSMOD, RBODYMOD, RGATEMOD, gate tunnelling, PMOS sweep at 85 °C with TEMPMOD 1, NQS AC and transient, TNOIMOD 0 and 1 noise in both directions, SOA, queries, VERSION choice), `ParserPsaCompare.MosLevel8RunsAsBsim4v5` and `InputErrorParity.Bsim4v5VersionsMatchNgspice47`. |
| BSIM4v7 | Re-migrated from 47 with the migrator (setup, mpar, param, geo, check, tables, def fields), the `mulu0` temperature line, the DC-sweep charge skip and the b4v7soachk.c SOA check. Tests: `tests/devices/bsim4v7` (VERSION 4.7 decks: LOD/WPE mobility, `mulu0`/`delvt0`/`wnflag`, NGATE and NSD thresholds, `m` = 0.5, reverse SOA limits, DC sweep) and `noise47_bsim4v7_tnoimod1_snodes.cir`. |
| BSIMSOI | Parameter tables, mpar, setup defaults and def fields brought to the migrator's 47 output for the `delvt0` instance alias (`IOPR` of `delvto`) and the `vgsr_max`, `vgdr_max`, `vgbr_max`, `vbsr_max` and `vbdr_max` model entries (IDs 2207–2211, default 1e99). `check_soa` is ported from b4soisoachk.c: it uses the gate, body and prime-node voltages and the forward and reverse limits of 47 and reports the first exceeded limit. Tests: `tests/devices/bsimsoi` (`delvt0`, reverse SOA model entries, reverse Vgs and Vds SOA warnings). |
| BSIMSOI | Terminal count as `inp2m.c` and `b4soiset.c:2262-2362`: an M card takes four to seven terminals (d g s e [p] [b] [t]), and each terminal it does not give stays at -1 in `B4SOIpNodeExt`, `B4SOIbNodeExt` and `B4SOItempNodeExt`, which every setup copies into the working nodes. Four terminals give a floating body; five give a body tie to p (ideal when `rbody` = `rbsh` = 0, otherwise through an internal Body node); six give the external body node. `shmod=1` with `rth0` != 0 creates the internal Temp node unless a 7th terminal gives it. The `tnodeout` flag makes the last given terminal the temperature node; `tnodeout=1` is rejected with 47's "unknown parameter (1)". A seven-terminal card on a non-SOI model is rejected with "too many nodes connected to instance". When a six-terminal instance finds `rbody` = `rbsh` = 0 it sets the shared model's `rbody` to 1, and instances set up after it (47's last-to-first instance order) see that value; neospice runs `B4SOIsetup` once per instance, so the setup marks that `rbody` as given to keep it across the repeated model defaults. Tests: `tests/devices/bsimsoi` (4-, 5- and 6-terminal and self-heating `.op`, 6- and 7-terminal self-heating `.tran` with a 1e-21 s time-grid check, `tnodeout` `.op` and `.ac`, `rgatemod=3` self-heating `.tran`, mixed terminal counts on one model), `noise47_bsimsoi_body_tie.cir`, `noise47_bsimsoi_selfheat_body_tie.cir`, `InputErrorParity.SevenTerminalMosfetNeedsAnSoiModel` and `TnodeoutFlagTakesNoValue`. |
| BSIM3, BSIM3v32, BSIM4, BSIM4v7, BSIMSOI, HiSIM2, HiSIM_HV | DEVconvTest translated from 47 with the migrator (`--only convtest`); `NEWCONV` defined for every translated load, which removes the in-load current check 47 compiles out. The HiSIM2 load brace around its `#ifndef NEWCONV` block now matches `hsm2ld.c`. |
| VBIC | Re-migrated from 47 (def, tables, mpar, setup, temp, electro-thermal load, acld, conv, trunc, ask, noise, instance table, five-terminal Q card). |
| TRA | Re-migrated from 47 (setup, temp, load, AC load, accept, trunc, parameter table). |
| LTRA | Load, trunc, setup and model table fixes from 47 (RC, LC and RLC lines). |
| BSIMSOI, HFET1 | DEVtrunc generated from 47 with the migrator (`trunc_file` descriptor key): `compute_trunc()` passes to `CKTterr` only the states that `b4soitrunc.c` (qb, qg, qd) and `hfettrunc.c` (qgs, qgd) pass. The other integrated charges (BSIMSOI qe, qbs, qbd, qth, qgmid; HFET1 qds from `CDS`) no longer limit the timestep, so the accepted time points are those of 47. The migrator takes the state list from the `*trunc.c` CKTterr calls and leaves a TODO when a call is guarded by a condition. |
| HFET1, JFET2, VDMOS, BSIM3, BSIMSOI | DEVacLoad translated from 47 with the migrator (`acld` source role, `--only acld`): `hfetacl.c`, `jfet2acld.c`, `vdmosacld.c`, `b3acld.c`, `b4soiacld.c`. The migrator turns the imaginary-part stamp `*(here->XPtr + 1) += v` into `mat.add_imag(here->XPtr, v)`, which writes through `ckt->acmat` (`ucb_ac_matrix.hpp`). `ac_stamp()` runs the routine at omega = 1 (real parts into G, imaginary parts into C). Where the admittance is not linear in omega, `ac_stamp_freq()` replaces that split with the routine at each omega: HFET1 `KAPPA` with `DELF` != 0, JFET2 `PSacload` (TAUG, TAUD) and BSIM3 `ACNQSMOD`. This removes the hand-written AC stamps: HFET1 now has KAPPA and the model `CDS`, JFET2 the PS dispersion, BSIM3 the ACNQSMOD and NQS Q-node rows of 47, BSIMSOI the RGATEMOD=1 `Gge` stamp, and VDMOS AC runs. |
