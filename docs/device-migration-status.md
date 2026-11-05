# Device integration and migration

Updated November 4, 2026. The [capabilities guide](capabilities.md) lists
implemented devices. The generated [support matrix](support-matrix.md) records
which device/analysis combinations have reference tests.

## Current implementations

The native engine includes passives, independent and controlled sources,
behavioral sources, switches, and transmission lines. Semiconductor adapters
include diode, BJT, VBIC, JFET/JFET2, MES, HFET1/2, MOS1/2/3/9, BSIM3v32,
BSIM3, BSIM4v7, BSIMSOI, HiSIM2, HiSIM_HV, and VDMOS.

A source directory does not certify every option or analysis. In particular,
[VDMOS AC/noise and self-heating](vdmos-compatibility.md) fail explicitly.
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
| BSIM3 | bsim3_devsup.cpp | b3.c | 19 | 22 | pre-47 (table) | `icvgs`, `icvds` and `icvbs` instance entries |
| BSIM4v7 | bsim4v7_devsup.cpp | b4v7.c | 23 | 31 | pre-47 | `dtemp` instance entry; `vgsteff`, `vdseff`, `cgso`, `cgdo`, `cgbo`, `weff` and `leff` output entries |
| BSIM4v7 | bsim4v7_param.cpp | b4v7par.c | 19 | 23 | pre-47 | `BSIM4v7_DTEMP` case |
| BSIM4v7 | bsim4v7_setup.cpp | b4v7set.c | 94 | 96 | pre-47 | `dtemp` default of 0 |
| BSIM4v7 | bsim4v7_def.hpp | bsim4v7def.h | 201 | 211 | pre-47 | `dtemp` field and `Given` bit; `BSIM4v7_DTEMP` and the 1400–1406 output IDs |
| BSIM4v7 | bsim4v7_device.cpp (query) | b4v7ask.c | — | — | pre-47 | `dtemp` and the new output queries |
| HFET1 | hfet1_load.cpp | hfetload.c | 10 | 12 | pre-47 | `MODEDCTRANCURVE` in the charge condition; `NIintegrate` skip during DC sweeps |
| HFET1 | (KLU binding) | hfetinit.c | — | — | n/a | `HFETAbindCSCComplex` binding name |
| HFET2 | hfet2_load.cpp | hfet2load.c | 9 | 11 | pre-47 | Same two DC-sweep hunks as HFET1 |
| HiSIM2 | hisim2_load.cpp, hisim2_eval.cpp | hsm2ld.c, hsm2eval.c | 238, 599 | 241, 599 | 47 (equivalent) | None. Upstream only split a declaration and fixed a comment |
| HiSIM_HV | hisimhv_load.cpp, hisimhv_eval.cpp | hsmhvld.c / hsmhv2ld.c, eval | 299 / 934 | 302 / 937 | 47 (equivalent) | None. Same declaration and comment changes |
| JFET2 | jfet2_load.cpp | jfet2load.c | 20 | 22 | pre-47 | `MODEDCTRANCURVE` in the charge condition; `NIintegrate` skip during DC sweeps |
| JFET2 | jfet2_param.cpp | jfet2par.c | 4 | 6 | pre-47 | `DTEMP` writes `JFET2dtemp` and sets its `Given` bit. 42 wrote it into `JFET2temp`. No effect in neospice yet: the J-card parser does not pass instance `TEMP`, `DTEMP` or `OFF` to level 2 |
| MOS1 | mos1_devsup.cpp, mos1_def.hpp, mos1_mpar.cpp, mos1_setup.cpp | mos1.c, mos1defs.h, mos1mpar.c, mos1set.c | 7, 232, 4, 25 | 10, 236, 10, 29 | pre-47 | `NLEV` (default 2) and `GDSNOI` (default 1) model parameters |
| MOS1 | mos1_device.cpp (noise) | mos1noi.c | — | — | pre-47, and differs from both for `M`≠1 | See the noise findings below |
| MOS1 | (no model query) | mos1mask.c | — | — | n/a | `nlev`, `gdsnoi`, `af` and `kf` model queries |
| MOS3 | mos3 devsup, def, mpar, setup | mos3.c, mos3defs.h, mos3mpar.c, mos3set.c | 9, 247, 4, 22 | 12, 251, 10, 26 | pre-47 | `NLEV` and `GDSNOI`, as for MOS1 |
| MOS3 | mos3_device.cpp (noise) | mos3noi.c | — | — | pre-47, and differs from both for `M`≠1 | Same as MOS1 |
| MOS3 | (no model query) | mos3mask.c | — | — | n/a | Variable renames, plus the `nlev`, `gdsnoi`, `af` and `kf` queries |
| MOS9 | mos9_device.cpp (noise) | mos9noi.c | — | — | differs from both for `M`≠1 | 47 flicker noise is `m·KF·|cd/m|^AF/(f·Weff·Leff·Cox²)` |
| VBIC | (see the VBIC table below) | | | | | |
| ASRC | asrc_device.cpp | asrcconv.c | — | — | 47 | The convergence test uses the new solution, as 47's `CKTrhs` does |
| ASRC | asrc_device.cpp | asrcask.c, asrctemp.c | — | — | n/a | No output-current query. The temp change only affects a message |
| VSRC | vsource.cpp | vsrcload.c, vsrcacct.c | 337, 233 | 355, 239 | mixed | PULSE `PW`; the 47 SFFM form |
| VSRC | vsource.cpp | vsrcpar.c, vsrcask.c, vsrc.c, vsrcdefs.h | — | — | n/a | SOUND/FILE sources and vector queries |
| ISRC | isource.cpp | isrcload.c, isrcacct.c | 309, 231 | 335, 254 | mixed | PULSE `PW`; SFFM; PWL `td=` and `r=` |
| ISRC | isource.cpp, isource.hpp | isrcpar.c, isrc.c, isrcdefs.h | 162, 128, 84 | 182, 128, 90 | pre-47 | `td` and `r` parameters and their state |
| RES | resistor.cpp | resparam.c | 56 | 62 | pre-47 | RESMIN = 1e-12 clamp. neospice turns a zero resistor into 1 mΩ, the 42 rule |
| RES | resistor.cpp | resnoise.c | 86 | 89 | pre-47 | Thermal noise at the instance `TEMP` or `DTEMP` |
| RES, CAP, IND | resistor.cpp, capacitor.cpp, inductor.cpp | restemp.c, captemp.c, indtemp.c | — | — | n/a | Only a message is silenced during sensitivity analysis |
| TRA | tline.cpp | traacct.c | 207 | 207 | 47 | None |

### VBIC

The VBIC core is a 42-or-older translation. ngspice 47 deleted the
isothermal kernel `vbic_4T_it_cf_fj`, but `vbic_load.cpp` still evaluates it.
47 always runs the electro-thermal kernel, with `Vrth=0` when self-heating is
off. The excess-phase (`TD`) network was added by hand, and it matches the 47
equations and stamps.

| neospice file | Upstream file | dist42 | dist47 | Verdict | Missing ngspice 47 hunks |
|---|---|---|---|---|---|
| vbic_load.cpp | vbicload.c | 3078 | 2432 | pre-47 (the excess-phase block follows 47) | Breakdown term `EBBEatT = exp(-VBBE/(NBBE·Vt))`; neospice uses the `ebbe` parameter, default 0. `gmin·Vbci` and `gmin·Vbcx` are missing from `Irci` (47:766-768). Separate `Itzf`/`Itzr` instead of `Iciei`. `MODEDCTRANCURVE` is missing from the charge condition. neospice has an INITTRAN+UIC `Vbc` override that neither version has. dist47 is lower only because the 42 file contains the extra kernel |
| vbic_def.hpp | vbicdefs.h | 445 | 549 | pre-47 (structure) | The 47 state map with `iciei`/`ixf`, the `Vrth` and power fields, and the 47 query enum |
| vbic_devsup.cpp | vbic.c | 36 | 46 | older than 42 | `p`, `power`, `beta` and `betad`. Also the 42 entries `selft`, `tref`, `v0`, `cbe0`, `cbc0`, `qc0`, `xv0`, `bvbe`, `bvbc`, `bvce`, `vsub_max`/`bvsub` and `vbefwd`/`vbcfwd`/`vsubfwd`. Cards that use these aliases lose the values with a warning |
| vbic_mpar.cpp | vbicmpar.c | 39 | 39 | older than 42 | Resistances are clamped to 0.1 Ω instead of `R_MIN` = 0.01 Ω. Legacy `xrb`/`xrc` also set the internal resistances |
| vbic_setup.cpp | vbicsetup.c | 122 | 133 | mixed (excess-phase nodes follow 47) | Self-heating selection and the CTH clamp. SOA and `selft` defaults |
| vbic_temp.cpp | vbictemp.c | 142 | 142 | the kernel matches 42 and 47; the outer function is older | neospice takes `tnom` from `.options tnom`; 47 uses the model default of 27 °C |
| vbic_param.cpp | vbicparam.c | 4 | 4 | unchanged upstream | — |
| vbic_device.cpp (AC, PZ) | vbicacld.c, vbicpzld.c | — | — | neospice-specific | The `CBEO`/`CBCO` overlap-capacitance stamps, which 42 and 47 both have |
| vbic_device.cpp (noise) | vbicnoise.c | — | — | neospice-specific, partly 47 | Uses the nominal 300.15 K instead of `CKTtemp+dtemp`. Applies an extra `M` factor. RBP noise is on the wrong nodes. The total includes RS and ICCP |
| vbic_device.cpp (query) | vbicask.c | — | — | follows neither | `ic`, `gm`, `go`, `gpi` and `gmu` scaling. Missing `ib`, `ie`, `is`, `p`, `beta`, `gx`, `qbe` and `qbc` |
| vbic_device.cpp (convergence) | vbicconv.c | — | — | missing | The 47 predicted-current convergence test is not ported |

### Analysis files

| Upstream file | neospice location | dist42 | dist47 | Verdict | Missing ngspice 47 hunks |
|---|---|---|---|---|---|
| cktterr.c | ckt_terr.hpp; copies in capacitor.cpp and inductor.cpp | 65 | 67 | pre-47 | Gear order 3 uses `cbrt(del)` (47:72-75). Only rounding changes |
| niinteg.c, nicomcof.c | ni_integrate.hpp | 43 | 43 | unchanged upstream | — |
| ckttrunc.c | transient.cpp, timestep.cpp | 709 | 711 | default path matches; `newtrunc` differs from both | The reference build has no `PREDICTOR`, so 47 ignores `.option newtrunc`. neospice runs its own node LTE when it is set |
| niconv.c | newton.cpp | 247 | 247 | 47 | — |
| niiter.c | newton.cpp | 359 | 359 | equivalent | Bookkeeping only |
| dctrcurv.c | dc.cpp | 516 | 516 | 47 (re-translated) | XSPICE event-driven path, sensitivity, pause/resume and `hs` compatibility are not ported. See the DC sweep finding below |
| cktop.c | convergence.cpp | 857 | 857 | 47 | — |
| dcop.c | dc.cpp | 542 | 532 | n/a | Final-reload failure handling only |
| optran.c | convergence.cpp | 930 | 933 | mixed | `CKTag[]` is not cleared when OPtran finishes (47:487) |
| dctran.c | transient.cpp, timestep.cpp | 809 | 793 | mostly 47 | `CKTag[]` is not cleared after transient (47:452, 47:911) |
| acan.c | freq_utils.hpp | 281 | 264 | 47 | — |
| noisean.c | noise.cpp | 287 | 305 | pre-47 | Re-solving the operating point at each frequency when a source uses `hertz` (47:371-429). AC lacks the same step (acan.c:251-300), which already existed in 42 |
| nevalsrc.c | noise.cpp | 178 | 177 | n/a | S-parameter branch only |
| pzan.c, nipzmeth.c | pz.cpp | 132, 276 | 133, 276 | differs from both | neospice is not a port of the Muller method |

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
2. **MOS1 and MOS3 noise (pre-47).** In 47 the default is `NLEV=2`. Flicker
   noise is then `KF·gm²/(m·f^AF·W·Leff·Cox)`. neospice still uses the 42
   formula, `KF·|Id|^AF/(f·W·Leff·Cox²)`.
   - With `KF=1e-24` and `AF=1.2`, the output noise power at 10 Hz is
     2.0e-8 V²/Hz in neospice and 7.3e-14 V²/Hz in 47.
   - 47 also adds the `NLEV=3`/`GDSNOI` channel noise and the instance
     temperature for the thermal sources. neospice uses 300.15 K for every
     MOS1, MOS3 and MOS9 noise source.
3. **MOS1, MOS3 and MOS9 noise with `M`≠1 (differs from both).** `gm`, `cd`
   and the series conductances already include `M`. neospice multiplies each
   noise source by `M` again. For a fixture with `M=2` and no `KF` at
   `.temp 60`, neospice's output noise power is 2.63e-17 V²/Hz. ngspice 47
   gives 2.28e-17 V²/Hz.
4. **BSIM4v7 `DTEMP` rejected.** ngspice 47 accepts the instance `dtemp` on
   BSIM4v7, stores it and does not use it. The MOSFET parser in neospice
   refuses the deck with "unknown parameter (dtemp) ... (ngspice 47 rejects
   it)".
5. **Sources.**
   - PULSE with five values or with `PW=0`: 47 uses PW = 0. neospice uses
     `tstop`, the 42 rule.
   - SFFM lacks the 47 `TD`, phase and `MDI`-clamp arguments, uses different
     defaults, and outputs `VO` rather than 0 at t ≤ TD.
   - Current-source PWL ignores `td=` and `r=`.
6. **Resistors.**
   - A zero resistor becomes 1 mΩ instead of 1e-12 Ω.
   - Resistor noise ignores the instance `TEMP` and `DTEMP`.
7. **Z-card model selection (differs from 42 and 47).** In ngspice, the model
   level alone selects the device for any `NMF`, `PMF`, `NHFET` or `PHFET`
   card:
   - levels 0–1 (the default) select MES;
   - levels 2–4 select MESA;
   - levels 5 and 6 select HFET1 and HFET2.

   neospice selects by type name: `NMF`/`PMF` always use MES, and
   `NHFET`/`PHFET` default to HFET1. As a result:
   - an `nhfet` card without `LEVEL` gives `i(vd)` = -4.63e-3 in neospice and
     -1.29e-3 (MES) in 47;
   - an `nmf LEVEL=5` card gives the reverse.

   MESA is not implemented.
8. **VBIC.** These change DC, AC and transient results; see the VBIC table:
   - the breakdown term;
   - the `Irci` gmin current;
   - the 0.1 Ω resistance clamp;
   - the `.options tnom` dependence;
   - the missing convergence test;
   - the missing overlap capacitances in AC.
9. **Gear order 3, `CKTag` reset and noise `hertz` re-solve.** The first only
   changes results by rounding. The other two only matter in uncommon flows;
   see the analysis table.

Other open differences:

- JFET and MES `UIC` initial conditions (`getic`) are parsed and stored, but
  the framework does not apply them.
- The JFET adapter applies a model `T_ABS` as the device temperature. In
  ngspice 47, PSpice compatibility rewrites `T_ABS` to `temp` on the model
  card, and the JFET model has no such parameter.
- With `OFF`, the 47 JFET and MES loads keep `icheck` set in `MODEINITFIX`.
  ngspice 47 then reaches the operating point only through gmin and source
  stepping, then the transient OP. The final operating point matches neospice.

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
