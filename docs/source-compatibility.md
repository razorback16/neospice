# Source, frequency and geometry compatibility

ngspice 47 exclusively defines AM-source parameters, AC/noise frequency grids,
MES geometry and breakpoint scheduling. CI and migration-tool inputs use the
same pinned release. [JOSS progress](joss-progress.md) records the remaining
compatibility failures. The migration notes below concern earlier neospice
inputs. They do not define a second compatibility mode.

## Known differences from ngspice 47

This list covers the 104 probe decks in
[`tools/known_differences`](../tools/known_differences/README.md). Each probe
runs on the pinned 47 binary and on neospice. No probe that both simulators
run gives a different result, except the proven 47 defects below. The KiCad
corpus counts decks that only one simulator runs separately; see
[the KiCad experiment](kicad-experiment.md). The details are in the sections
that each entry names.

### Results differ: proven ngspice 47 defects, not copied

neospice keeps the documented definition or the consistent result. The
section that each entry names gives the proof: an equivalent 47 deck without
the defective path, the 47 source line, or, for `pwrs`, the PSpice
definition of the function.

- `pwrs(x, a)` with `x < 0` in PSpice mode: 47 defines it as
  `sgn(x) * pow(x, a)` (see "numparam functions and the power operator" and
  `tools/ngspice47_corpus_defects.json`).
- `.ac` load of PSpice VSWITCH and ISWITCH switches: the 47 XSPICE models
  negate the AC gain (see "Analysis order and state between analyses").
- A second `.tran` in one deck: 47 does not reset `VSRCbreak_time`, so the
  second transient misses source corners (same section).
- A behavioral capacitor `{expr}` with `m=` in PSpice mode: 47 prints the
  G gain as `"%se9"` and reads `m` instead of `m*1e9`
  ([device migration status](device-migration-status.md), RES, CAP row).
- The BSIM4 model check: 47 keeps the last checked model name in a static
  and compares only the length of the new name (`b4check.c:50-60`), so it
  skips a model whose name is a prefix of the last one. neospice checks every
  model once ([device migration status](device-migration-status.md), BSIM4
  row).
- Three diode paths (RSW sidewall charge, sidewall tF1, level-3 double M):
  see [the diode investigation](diode-coolmos-investigation.md).
- Two VBIC noise sources: see [VBIC compatibility](vbic-compatibility.md).
- A `$D_HI` input of a PSpice plain gate or gate array: 47 copies it
  literally, as an undriven event node that reads unknown, so
  `NAND(3) A B $D_HI` gives 1 for A = B = 1 while the same function written
  with a tied input or as an AOI gives 0
  ([evidence](evidence/mixed-signal/d_hi-defect.md)). neospice connects it to
  the high helper that 47's compound gates use (see "PSpice U devices").
- Hybrid calls in `.dc`, `.op`, AC and noise of event circuits: 47 calls only
  the first hybrid instance once `CKTtime`, which holds the previous sweep
  value, exceeds a breakpoint time that only transient sets, so two identical
  `adc_bridge` instances on one node give different outputs, and the result
  depends on the sign of the sweep and on earlier analyses in the process.
  neospice calls every hybrid (see "Event-driven `.dc`, AC and noise").
- The step label of event results in a resistance sweep: 47 reads the
  model's `tce` through an instance pointer cast; neospice labels the entry
  with the resistance (same section).
- The step label of event results at a sweep point whose operating point came
  from OPtran: 47 labels it with OPtran's final time; neospice labels it with
  the sweep value (same section).
- AC and noise of an event circuit whose operating point fails: 47 discards
  the error and computes the small-signal result around the unconverged
  state; neospice stops the analysis, as 47 does for `.op` and `.dc` (same
  section).
- The ramp of the XSPICE `real_to_v` model with `gain` other than 1: 47
  multiplies only the interpolation term by `gain`
  (`real_to_v/cfunc.mod:47-48`), while the stored values are unscaled and the
  other branches output `value * gain`. Because every accepted step restarts
  the ramp, a constant input of 1.0 with `gain=2` gives 1.0 instead of 2.0
  once the steps are shorter than `transition_time`, and `gain=0` gives the
  input. neospice multiplies the whole ramp value by `gain`; with `gain=1` the
  result is 47's bit for bit
  ([evidence](evidence/mixed-signal/phase6-defects/README.md), item 6).
- The binary raw file of a transient under `.options interp`: 47 writes a
  row of stale values for every step it does not save, so the file has more
  rows than its `No. Points` header says and the rows after the first
  skipped step are not the saved points. neospice writes the saved points
  only (see "Transient output with `.options interp`").

### Input that 47 rejects and neospice accepts

neospice runs these cards. 47 stops with an error, or, for the switches,
aborts.

- An M card with `off=1`, or with 5 or 6 nodes on a 4-terminal MOS1 model.
- A Q or M card with parentheses in a node token.
- A bare unknown token after the value of an R, C or L card, and a C card
  with its value before its model name.
- A `.model` value that is an unquoted identifier (`version=default`,
  `vth0=foo`) or blank (`r=`).
- An R card with `tc=a,b` in default mode.
- A subcircuit name with `/` followed by `PARAMS:`.
- A deck that includes itself.
- An HFET1 Z card with `ic=`.
- A PSpice VSWITCH or ISWITCH with only one of `von`/`voff` or
  `ion`/`ioff` (47 aborts with SIGABRT).
- An unused `.model` of level 5 in PSpice mode.
- A `.options` card with an unknown braced option (`.options foo={1}`).
- A PSpice VSWITCH model in the top-level deck under `-D ngbehavior=ps`
  (without `a`): 47 translates PSpice cards only in included files there.

### Input that 47 accepts and neospice refuses

neospice stops with an error that names the feature. It never runs these
with a different meaning.

- TRNOISE, TRRANDOM and EXTERNAL source waveforms, and a parameter named
  `external` used as a source value (see "Source waveform defaults and
  source stepping").
- RF ports (`portnum`, `pwr`, `freq` on a V card).
- A B source that uses `hertz` in `.ac`.
- TEMPER expressions on LTRA models, and an L card with a TEMPER
  expression in PSpice mode.
- HiSIM_HV `VERSION=1.2` (47's HiSIMHV1), BSIM4 `VERSION=4.0` to `4.6`,
  and any other model `VERSION` or `LEVEL` that has no neospice device.
- The ngbehavior modes `hs`, `lt`, `ki`, `s3`, `eg` and `spe` (see
  "ngbehavior modes").
- `.sens` output in the raw file.
- `.control` blocks: 47 runs the control script in batch mode, and
  neospice has no control-script interpreter.
- `-D` and `--set` variables other than `ngbehavior` and the `ps_*` options
  of the U-device translator.
- XSPICE code models that neospice does not translate: an A card that names
  one stops with "neospice does not implement the code model '<name>'"
  ([Capabilities](capabilities.md) lists the translated models).
- `.pz` of a circuit with event-driven instances: neospice stops with "PZ
  analysis of a circuit with XSPICE event-driven instances is not supported
  yet" (see "`.tf`, `.sens`, `.pz` and `.disto` of circuits with XSPICE
  instances"). Every other analysis runs.

### Results differ: neospice deviations not yet fixed

- A POLY E, F, G or H card with a single coefficient (`G1 out 0 POLY(1) in
  0 0.001`): neospice runs it, with the coefficient as the constant term.
  47 rejects it. Its `spice2poly` model needs at least two coefficients
  (`coef`, `Vector_Bounds: [2 -]`,
  `xspice/icm/spice2poly/icm_spice2poly/ifspec.ifs:62-68`). `MIFmParam`
  prints "Too few values for parameter 'coef' of model 'a$poly$<name>':
  fatal." and returns `E_BADPARM` (`xspice/mif/mifmpara.c:154-161`), so the
  run stops with "no such parameter on this device or parameter is
  missing".

- Names of devices other than XSPICE A cards in nested subcircuit calls. 47
  groups the names as described for A cards in "Names and nodes on device
  cards". The raw name of a branch current (`Device::branch_current_key`)
  puts one `<letter>.` before the whole hierarchy, which is 47's name only
  when every call is of a top-level `.subckt`: with `s2` defined inside
  `s1`, 47 writes `i(v.x1.v.x2.v1)` and neospice `i(v.x1.x2.v1)`. The
  `--dump-stage expand` listing puts `<letter>.` before every level, which
  is 47's name only when every `.subckt` after the first is defined inside
  the one that calls it: 47 lists `v.x1.x2.v1` for top-level definitions
  and neospice `v.x1.v.x2.v1`. Expansion records 47's groups on each card
  (`TokenizedLine::name_groups`); both names can be built from it.

- Analog OPtran step proposals: neospice clamps both truncation proposals
  to the OPtran step size (`src/core/convergence.cpp:1299,1318`), while
  ngspice 47's `CKTtrunc` does not (`spicelib/analysis/ckttrunc.c:53,223`,
  `optran.c:773-790`). The step taken is the same, because the loop clamps
  it at the top; the difference shows only in the order-2 promotion test
  when the step exceeds the OPtran step size divided by 1.05, where 47 keeps
  order 2 and neospice drops to order 1. Analog transient does not have the
  clamp (`src/core/transient.cpp:445-455`; its only clamp is the resume
  clamp at `:722`, as `dctran.c:480`). The OPtran of circuits with event
  instances follows ngspice 47.
- OPtran default constants 1 ulp off (analog path): 47's
  `optran 1 1 1 100n 10u 0` reads the step and the final time with
  INPevaluate (`optran.c:155,160`), which gives `100 * 1e-9` and
  `10 * 1e-6`. The analog OPtran keeps the literals `100e-9` and `10e-6`
  (`SimOptions::optran_step_for`, `src/core/types.hpp`), one ulp off; the
  OPtran of circuits with event instances uses 47's values, and a value the
  API sets is used by both. With 47's values, 993 records of the analog
  baseline change (991 KiCad fixtures, `tests/circuits/jfet2_47_instance_temp.cir`
  and `tests/circuits/vbic_delay_noise_pnp.cir`), every one a deck whose
  operating point comes from neospice's OPtran. Against 47
  (`compare_kicad_models` tolerances): 664 move closer (15 of them into
  tolerance, 5 still outside), 5 tie, 5 move farther (4 within tolerance
  before and after, 1 outside before and after; in 3 of them 47 converges
  before OPtran, so neospice already took another path), and 319 cannot be compared
  because 47 writes no values (mostly the varistor subcircuits on which 47
  stops with "unknown subckt" and a segmentation fault). One deck that
  fails in both changes only neospice's residual line. Evidence:
  `docs/evidence/mixed-signal/optran-constants-analog-impact.json`.
- Analog OPtran source breakpoints: 47's OPtran calls `CKTaccept` at
  CKTtime 0 (`optran.c:449`), and VSRCaccept and ISRCaccept add their
  breakpoints and next-request times to the transient's table, with TR and
  TF taken from the OPtran step (`vsrcacct.c:58-63,136-145`). The analog
  OPtran (`transient_operating_point`) does not run the source accept, so
  an analog transient whose operating point needs OPtran starts without
  those breakpoints. The OPtran of circuits with event instances runs it.
- TRA and LTRA breakpoints of OPtran's `CKTaccept` (`traacct.c`,
  `ltraacct.c`) are not added to the transient's table in either OPtran.
- After a `.op` whose OPtran ran, 47 keeps the sources' next-request times
  (`VSRCbreak_time`, `vsrcacct.c:136-145`) for a later `.tran` in the same
  run; neospice resets them at the start of each transient.
- Event trace CKTnoncon of XSPICE analog translations: the `analog_call`
  record carries CKTnoncon, to which each analog device adds its own
  count (for example `dioload.c:713-724`, `mifload.c:369`). The
  translations of `pwl`, `xfer`, the nonlinear sources and the smooth
  switch report at most 1 per load, where 47's MIFload adds one per
  limited input. Results are not affected.
- Scale of an analog DC sweep plot: 47 names it by the type of the inner
  sweep (`dctrcurv.c:183-192`) and the raw file labels it as `outitf.c`
  does (`guess_type`, `:954-1041`): `v(v-sweep) voltage`,
  `i(i-sweep) current`, `temp-sweep temp-sweep`, `res-sweep res-sweep`.
  neospice writes the source name with the type `sweep` (`v1 sweep`) for a
  circuit without event instances or XSPICE MIF devices. Circuits with them
  (the ngspice vector list, `uses_ngspice_vectors`) already get 47's label.
  The values are the same.

### Results that are not comparable

- Random functions (`gauss`, `agauss`, `unif`, `aunif`, the random sign of
  default-mode `limit`): neospice draws from its own generator. In PSpice
  mode 47 expands the `limit` macro as text, so a random argument is drawn
  once per use there and once in neospice.
- `.pz` root sets where 47's Muller search gives up ("Pole-zero iteration
  limit reached"): 47 writes fewer roots; neospice writes every root of the
  generalized eigenproblem.

## AM voltage and current sources

Both source types accept:

```spice
AM(VO VMO [VMA [FM [FC [TD [PHASEM [PHASEC]]]]]])
```

`VO` is the output offset, `VMO` the modulation offset, and `VMA` the modulation
amplitude. `FM` and `FC` are frequencies in Hz. `TD` is the delay in seconds.
The two phases are in degrees. The first two parameters are required.
Defaults are `VMA=1`, `FM=5/TSTOP`, `FC=500/TSTOP`, and zero delay/phases.
Explicit zero frequencies remain zero. Omitted frequencies are resolved for
each transient duration, including repeated runs using the same source.

Writing `u = t - TD`, the source is zero for `u <= 0`. After the delay:

```text
VO + (VMO + VMA*sin(2*pi*FM*u + PHASEM*pi/180))
     * sin(2*pi*FC*u + PHASEC*pi/180)
```

Values have voltage units for a voltage source and current units for a current
source. See [the paired voltage/current example](../tests/circuits/am_offsets_phases.cir).
Explicit DC-source values continue to govern DC analysis when supplied.

The old five-parameter spelling had a different order and formula. With explicit
nonzero frequencies, convert:

```text
old: AM(SA OC FM FC TD)
new: AM(0 SA*OC SA FM FC TD)
```

For example, old `AM(1 0.5 10k 1meg 0)` becomes
`AM(0 0.5 1 10k 1meg 0)`. Calculate products before inserting them, or use
the netlist's parameter-expression syntax. If an old frequency was omitted or
zero, specify its old effective value (`1/TSTOP`) explicitly to preserve that
waveform. The new defaults differ. Unconverted five-parameter inputs are parsed
according to the new order, without automatic legacy detection.

The internal C++ `AmParams` structure now uses `vo`, `vmo`, `vma`, optional
`fm`/`fc`, `td`, `phasem` and `phasec`. Code using the former `sa`/`oc` fields
or positional aggregates needs the same conversion. This is a candidate API
change, not a claim of backward compatibility.

## Native passive, source and switch cards

The R, C, L, V, I, S and W cards read the ngspice 47 parameter tables, and
setup and temperature processing use the 47 presence (`Given`) flags:

- R: `RESupdate_conduct` (restemp.c). A card without a value uses
  `(L - 2*SHORT) / (W - 2*NARROW) * RSH` when that product is positive (W and
  L default to the model `DEFW`/`W` and `L`, 10u), else the model `R`/`RES`,
  else 1 mΩ. Instance or model `TCE` selects `1.01^(TCE*dT)` over the
  `TC1`/`TC2` polynomial. `dT` uses the model `TNOM` (default `.options
  tnom`). `AC=` gives `m / (AC * factor * SCALE)`. An instance `TEMP` at or
  below -273.15 °C is 0 K and still given.
- C: `CAPsetup` and `CAPtemp`. Without a value the capacitance is the model
  `CAP`, or `CJ*(W-NARROW)*(L-SHORT) + CJSW*2*((L-SHORT)+(W-NARROW))` with `W`
  defaulting to `DEFW` (10u) and `L` to 0. `CJ` (`COX`) defaults to
  `DI*eps0/THICK` or `epsSiO2/THICK`; `DEL` sets unset `NARROW` and `SHORT`.
  The model `TNOM` applies.
- L: `INDsetup` and `INDtemp`. Without a value the inductance is
  `specInd * NT^2` for an instance `NT`, else the model `IND`, else
  `specInd * NT_model^2`, with `specInd = MU*mu0*CSECT/LENGTH` (CSECT from
  `DIA`) times Lundin's factor. The model `TNOM` applies.
- K: `MUTtemp` sets `M = k*sqrt(|L1*L2|)` from the processed inductances
  (TC1/TC2 at the circuit temperature and `SCALE`, but not `M`), and any
  coefficient is taken, including `|k| > 1`. The mutual flux `M*i` of the
  other inductor (its `IC=` under UIC on the first time point) is part of
  each inductor's flux, so integration and truncation follow the inductors
  (indload.c, indtrunc.c). The inductive-system check that MUTtemp prints to
  stderr (not positive definite, `|k| > 1`, duplicate K) is not printed.
- V and I: `AC` with no magnitude, or `ACPHASE=` without `ACMAG=`, gives
  magnitude 1 (phase 0 unless given) (vsrctemp.c, isrctemp.c); a keyword
  after `AC` is not consumed. I takes `M=`, which
  multiplies the DC, transient and AC values (isrcload.c, isrcacld.c).
- S and W: the `ON` and `OFF` flags set the initial state (the last one
  wins). A model without `ROFF` has the off conductance `CKTgmin`, the
  `.options gmin` value at setup (swsetup.c, cswsetup.c). A card written
  `VSWITCH` or `ISWITCH` is translated as in `inpcompat.c`: with `VT`/`VH`
  (`IT`/`IH`) it is the native SW (CSW) with `RON=1` and `ROFF=1e12` written
  in when absent, and `VON`/`VOFF` on the same card are ignored; otherwise
  with both `VON`/`VOFF` (`ION`/`IOFF`) it is the XSPICE pswitch (aswitch)
  with `r_off = 1e6` when `ROFF` is absent. When `|VON-VOFF| < 1e-12`,
  `cm_pswitch` widens the thresholds to `VON+0.001` and `VOFF-0.001` and uses
  the same log-cubic transfer; an ISWITCH with `|ION-IOFF| < 1e-12` is an open
  switch (`cm_aswitch` returns without output). A card written `SW` or `CSW` is
  always native and ignores `VON`/`VOFF`. A smooth CSW counts as an XSPICE
  A device, so `trtol` is lowered to 1. A card with only one of
  `VON`/`VOFF` is read natively; 47 fails to find the translated model.
- W with an `ISWITCH` model with `ION`/`IOFF` is the instance
  `a<W> %vnam(Vsense) %gd(n+ n-)` that `inpcompat.c` writes, evaluated as
  `cm_aswitch` with `log=TRUE limit=TRUE`: the resistance is
  `r_on*exp(ln(r_off/r_on)/(ION-IOFF)*(ION-i))`, clamped to
  `[r_on, r_off]`; `r_on` is raised to 1e-3 and `r_off` is not capped. The
  partials are analytic and stamped as MIFload does (the control partial on
  the control source's branch column, and not zeroed where the resistance is
  clamped). Both ports are analog inputs with the MIFload input limit (25% of
  the last value, at least 0.1) and the MODEINITJCT/MODEINITTRAN/MODEINITPRED
  input rules. With `|ION-IOFF| < 1e-12` the switch is open, as in 47.
  `.ac` departs from 47, see below.
- S and W state machines: `SWload` and `CSWload` are translated separately,
  and the state and control value are kept in the circuit state ring, so
  state1 is the last accepted time point. Zero hysteresis takes the
  non-positive-hysteresis branch: a control exactly at threshold maps the
  previous state, so an OFF switch at the operating point becomes HYST_ON
  and conducts. Inside a positive-hysteresis band, SW keeps the latest
  iterate and CSW keeps the last accepted state; in the predictor step with
  non-positive hysteresis, SW maps REALLY_ON/OFF to REALLY_OFF/ON and CSW to
  HYST_OFF/ON. `SWtrunc` limits each step from the control-value slope;
  CSW never limits it, because 47 does not store `CSWctrlvalue`. AC uses the
  state of the `MODEINITSMSIG` load, which copies state1. After a plain
  operating point state1 is still zero, so every native switch has its off
  conductance in AC; a nonzero state, HYST_OFF included, would be on.

`TEMPER` expressions on these model cards are re-evaluated before each
analysis, and the setup derivations above (CJ, NARROW/SHORT from DEL, the
specific inductance) are recomputed with them; 47 computes them once at
setup. `NativePassive47Test.*` in `tests/unit/test_native_passive47.cpp`
compares each item with ngspice 47.

## Letter case

ngspice 47 `inp_read` (`inpcom.c:1704-1825`) lowercases every physical input
line as it reads it, and neospice's tokenizer does the same. So `A` and `a` are
one node, `V1` and `v1` one instance, and the names in subcircuit bodies, X
cards, F/H/W controls, K inductor lists, `.ic`, `.nodeset`, `.save`, `.print`
and `.meas` all compare in lowercase. Every output vector and measurement name
is lowercase. The exceptions are the ones 47 has (lowercasing uses ASCII only):

- A line that starts with `.lib` or `.inc` keeps its case, so `.include` and
  `.lib` file names keep theirs. Its `+` continuation lines are lowercased.
- A `.model` line that names `filesource`, `table2d`, `table3d`, `d_state`,
  `d_source`, `d_process` or `d_cosim` keeps the case of its quoted text when
  it holds exactly one pair of double quotes (`keep_case_of_cider_param`).
- A line that starts with `plot`, `gnuplot` or `hardcopy` keeps the token
  after `title`, `xlabel` or `ylabel`. A line that starts with `print`,
  `eprint`, `eprvcd` or `asciiplot` keeps the text after its first `>`.

Any other quoted text is lowercased. The reference build has no CIDER, so the
CIDER exceptions in `inp_read` do not apply. The `.control` exceptions do not
apply either, because neospice refuses `.control` blocks. A result lookup by name
(`voltage`, `current`, `find_node`, `node_index` and the Python bindings)
tries the exact name, then the lowercase name, as 47 `findvec` does
(`vectors.c:183-201`). A circuit built through the C++ API keeps the case of
its names.
`ParserPsaCompare.*CaseInsensitive*` cover these cases against 47.

## Input bytes

ngspice 47 checks the deck for UTF-8 in `inp_readall` before any other
preparation step (`utf8_syntax_check`, `inpcom.c:9749-9771`, called at
`inpcom.c:1097`), and neospice does the same (`Utf8SyntaxCheck` in
`src/parser/tokenizer.hpp`, fed by the include resolution). It checks every
card that `inp_read` returns: `+` lines joined, `*` comments, the title,
`.end` and end-of-line comments left out. A card with a malformed or overlong
sequence, a surrogate or U+FFFE/U+FFFF stops the run with exit status 1 and
47's message:

```
Error: UTF-8 syntax error in input deck,
    line <first line of the card in its file> at token/word <rest of the card>
    input file <file>

ERROR: fatal error in ngspice, exit(1)
```

An include file that cannot be read stops the run first, as in `inp_read`.
On the way a micro sign (Latin-1 `B5` or UTF-8 `C2 B5`) becomes `u`
(`utf8_check`, `inpcom.c:9686-9747`), so `10\xB5` is `10u`.

After the include resolution, `inp_casefix` (`inpcom.c:3476-3535`, applied
to every card but `.plot` and `.print` at `inp.c:813-817`) runs on every
card, in neospice as in 47 (`casefix_cards` in `src/parser/tokenizer.hpp`):
a byte that is neither printable nor white space in the C locale becomes `_`
outside quotes, and a card that is a single such byte becomes a comment.
Quoted text is left as it is, except in `.param` cards, `.subckt` cards with
`="` and X cards with a quote, and the first `file="..."` of a `.model` card
is never changed. `Utf8Check.*` and `InpCasefix.*` in
`tests/unit/test_tokenizer.cpp` cover these rules.

In ps and lt mode (`ngbehavior`, `inpcom.c:1460-1470`) ngspice 47 reads every
card whose text starts with `.lib` as `.inc`: the file is the first token
after the first word, quoted or not, and any section name is ignored. A file
that cannot be opened stops the run with "Could not find include file". The
same rule applies in neospice (`resolve_includes`); outside ps and lt mode a
`.lib` card keeps its section meaning. `LibAsInc.*` in
`tests/unit/test_tokenizer.cpp` cover it.

## Comments and continuation lines

The tokenizer reads comments and `+` lines as ngspice 47 `inp_read` does,
one physical line at a time and before the lines are joined:

- Leading blanks are dropped (`readline`, `inpcom.c:2304-2341`). A line that
  then begins with `*` or `#` is a comment.
- End-of-line comments (`inp_stripcomments_line`, `inpcom.c:3581-3678`): a
  `;` anywhere, also inside braces and inside a token, and `//` start a
  comment in every mode. Outside ps mode (an `ngbehavior` without `ps`) a
  `$` after a blank, tab or `,` starts one as well; in ps mode `$` is an
  ordinary character, so `+ $D_HI Y d0_gate io_std` continues its card. Text
  in single or double quotes is skipped, and a `;` right after a closing
  quote is not tested (`.param p='2';x` keeps `;x`). The blanks before a
  comment go with it; a line with nothing left is a comment.
- Joining (`inp_stitch_continuation_lines`, `inpcom.c:674-753`): a line that
  begins with `$`, `#` or `*` is skipped and does not end the card before
  it. A line that begins with `;` or one of ``=[]?()&%"!:,`` is a card of its
  own: it takes the `+` lines that follow and is then a comment
  (`inp_check_syntax`, `inpcom.c:9063-9091`). 47 warns once for the second
  group; neospice does not.

In a parse, ps mode is the one the rest of the parser uses: forced by
`-D ngbehavior=...`, otherwise taken from the detected dialect. Each card also
records the file it comes from (`TokenizedLine::source_file`, an index into
`PreparedNetlist::source_files`, one entry per `.include` or `.lib` section in
reading order). `TokenizerComments.*` and `TokenizerSourceFile.*` hold the
cases, each checked with the 47 CLI.

## Names and nodes on device cards

Instance names and node names are read as ngspice 47 reads them:

- The device parsers (`INP2R`, `INP2E`, `INP2V` and the rest of
  `spicelib/parser/inp2*.c`) read the instance name and the nodes with
  `INPgetNetTok` (`inpgtok.c`) over the card text, not over white-space tokens.
  It skips '=' '(' ')' ',' before a name, ends the name at '=' ',' ')' and
  gobbles a following ',' or '='. A '(' inside a name is part of the name. So
  `(x)` and `x)` are node `x`, `(0)` is ground, and `net_(analog)` is the node
  `net_(analog`, saved as `v(net_(analog)`. One white-space token can hold
  several fields and a token of separators only holds none, so the fields after
  it move: `V1 a,b 1` is a source from `a` to `b`, `V1 in 0,2` is a 2 V source,
  `R1,x in 1k` is `R1` from `x` to `in`, and `R3 b ,,, c 3k` is `R3` from `b` to
  `c`.
- The instance name is the first such field: `V_(a)` names the source `v_(a`,
  saved as `i(v_(a)`. The control of a linear F or H card, the control of a W
  card and the two inductors of a K card are read the same way (`INPgetValue`
  for an instance, `inpgval.c`), so `F1 c 0 V_(a) 2` is controlled by `v_(a`.
- The linear E and G control nodes and the S and W nodes are read by
  `INPgetNetTok` too.
- An E, F, G or H card is a POLY card when its fourth `MIFgettok` field
  (`enhtrans.c` `count_tokens`) is a prefix of `poly` and the card has more
  than 6 (E, G) or 5 (F, H) `MIFgettok` fields, so `E1 out 0 p 0 2` is linear. A POLY card is read with
  `MIFgettok`, where '(' also separates names. A linear card is a POLY card when
  `inp_poly_2g6_compat` adds `poly(1)` to it, e.g. `E2 e2 0 p(q) 0 1` at the top
  level, which reads its control nodes as `p` and `q`.
- The coefficients of a POLY card are every `MIFgettok` field after the
  controls (without ` m=<value>`), as 47 writes them into the `spice2poly`
  model (`two2three_translate`, `enhtrans.c`). A field that is not a real
  number stops the run with `MIF-ERROR - model: a$poly$<name> - Bad real
  value` (`MIFget_real`, `mifgetvalue.c:336-348`), e.g. the line `FAMILY
  TTLin ...` of a Digital Logic part, which 47 reads as an F card. For a
  card with one coefficient see "Results differ: neospice deviations not
  yet fixed".
- A body X card with fewer node tokens after its name than the called
  subcircuit has pins stops the run with `Line N: Error: too few nodes:
  <card>`, the card in lower case, as 47's `translate`
  (`frontend/subckt.c:1455-1463`, nodes counted by `numnodes`, `:1673-1695`,
  and read with `gettok_node`, where '(' ')' ',' also separate tokens). The
  `251` multiplexers of the Digital Logic libraries stop there: their
  `xmux` call passes 14 nodes to the `151` subcircuit, whose `.subckt` card
  continues with the `TTLin`/`TTLout` family pins.
- In a subcircuit body, `translate()` (`subckt.c`) reads the nodes with
  `gettok_node`, where '(' ')' ',' all separate names, so `(a)` is the local
  node `a`. It reads the name of an ordinary card with `gettok_node` too, so
  `V_(p) q 1` in a body is the source `v_` from `p` to `q`; the name of an E, F,
  G or H card is one white-space token. An X card keeps each actual node as
  written (`settrans` uses `gettok`). A body card that receives the actual
  `net_(analog)` reads it as `net_(analog`, so it joins the top-level node of
  that name.
- An XSPICE A card in a subcircuit body gets the name 47's expansion gives it
  (`doit` and `translate_inst_name`, `subckt.c`), which the event trace, the
  `eprint` text and the raw names of its currents show. 47 expands the calls
  of a `.subckt` defined inside a body before that body is instantiated, and
  the calls of an outer definition after it; each expansion puts
  `a.<call>.` before the names of the copied body, and an X card in the body
  takes `<call>.` only. So `aand1` in `xcounter` (top-level `count10`) in
  `xsinc` (top-level `sinc1`) is `a.xsinc.xcounter.aand1`, the same card
  with `count10` defined inside `sinc1` is `a.xsinc.a.xcounter.aand1`, and a
  chain that mixes both groups the names the same way
  (`a.x1.x2.x3.a.x4.abr4`).

Before the device parsers run, the 47 front end finds the model of each card by
white-space tokens (`inp_rem_unused_models` and `get_model_name`, `inpcom.c`)
and comments out every `.model` no card names that way. When a name or node
token of a card that takes a model (D, Q, J, Z, M, S, W, O, U, Y and the other
model devices, and an R, C or L card that names a model) holds no or several
`INPgetNetTok` fields, the two readings disagree: `D1 c,0 dmod` runs in 47 when
another card names `dmod` and fails ("could not find a valid modelname") when
none does. neospice reads such a card when a card whose name and node tokens
hold one field each names the same model, and refuses it with
`UnsupportedInputError` otherwise. An S or W card whose PSpice VSWITCH or
ISWITCH model `pspice_compat` turns into a code model (`inpcompat.c`) is read
in both cases, because 47 rewrites it with `gettok_node` first.

neospice refuses an E, F, G or H card with `UnsupportedInputError` when 47's
POLY decision (above) and its fourth white-space field after the name and the
output nodes disagree. An example is `E_(1) q 0 in 0 2`:
`inp_poly_2g6_compat` adds `poly(1)` after its third white-space token, and the
fourth `MIFgettok` field is `0`, so 47 does not read it as a POLY card.

## Analysis order and state between analyses

All analysis cards of a deck run as one ngspice 47 job (`CKTdoJob`,
`cktdojob.c:177-205`), and `Simulator::run` runs them in the same order. The
order is by analysis type, as `analInfo[]` lists them (`analysis.c:36`): AC,
DC sweep, `.op`, transient, `.pz`, `.tf`, noise, `.sens`. Within one type the
last card runs first, because `CKTnewAnal` puts each new job at the head of
the list (`cktnewan.c:33-35`). The deck order of the cards has no effect.

The raw file has one plot for each analysis, in the order the analyses ran,
as 47 writes each plot when its analysis runs. The DC sweep plot is named
`DC transfer characteristic`, as in 47. `SimulationResult::analysis`
holds the analysis that ran last, and `earlier_analyses` holds the others in
run order. `.meas` cards use the analysis that ran last, like
`ci_last_an` (`outitf.c:215`, `runcoms.c:380`). `.print`, `.plot` and `.four`
use the newest result of their type.

### Raw plots of noise, `.tf` and `.pz`

The CLI and `write_raw` write these plots as 47 does in batch mode
(`-b -r`), with 47's vector names, types and order:

- **Noise** (`noisean.c`, `cktnoise.c`): `Noise Spectral Density Curves` with
  `frequency` (`grid=3` for DEC and OCT), `onoise_spectrum` and
  `inoise_spectrum`, the densities as square roots (`voltage-density`;
  `inoise_spectrum` is `current-density` for an I input). A sweep from one
  frequency to another adds `Integrated Noise` with `v(onoise_total)` and
  `v(inoise_total)` (`i(inoise_total)` for an I input), one point and no scale
  vector. A one-step LIN sweep or equal start and stop frequencies has only
  the first plot. 47 integrates every generator of every device separately
  with `Nintegrate` (`ninteg.c`), using the gain of the current frequency for
  the input noise, and neospice does the same for each noise source. It
  refuses the integrated plot when a device forms its density from the adjoint
  or from correlated sources, which it does not integrate per generator. The
  VBIC noise sources follow the defect exclusions in
  [VBIC compatibility](vbic-compatibility.md), so a VBIC noise plot differs
  from 47's.
- **`.tf`** (`tfanal.c`): `Transfer Function` with `v(Transfer_function)`,
  `v(<input source>#Input_impedance)` and, for a voltage output,
  `v(output_impedance_at_V(<nodes>))` or, for a current output,
  `v(<output source>#Output_impedance)`; one point, no scale vector.
- **`.pz`** (`pzan.c`, `cktpzset.c`): `Pole-Zero Analysis`, complex vectors
  `v(pole(n))` then `v(zero(n))`; a root with an imaginary part is followed
  by its conjugate. The roots are the finite generalized eigenvalues of
  `G + sC`: for the poles of a voltage input, bordered by the input nodes (47
  finds the roots of Vi/Ii); for the poles of a current input, the plain
  matrix; for the zeros, bordered by the input and output nodes (Vo/Ii).
  A V source with an AC keyword is open in this matrix and a DC source is a
  short (`vsrcpzld.c`). Roots are in ascending real part, with a conjugate
  pair after its first member. 47's Muller search ends with a root that has a
  small error and sometimes stops (`Warning: Pole-zero iteration limit
  reached; giving up`) and then writes fewer roots than the circuit has;
  neospice writes all of them.
- **`.options keepopinfo`**: AC, noise and `.pz` first write the operating
  point as a real plot with one point and no scale vector, named
  `AC Operating Point` (`acan.c:155-166`), `NOISE Operating Point`
  (`noisean.c:221-234`) or `Distortion Operating Point` (`pzan.c:53-65`).
  It holds the vectors of the `.op` plot of the same circuit, and a `.save`
  card selects them as it selects the analysis's own vectors. The values are
  CKTrhsOld after the operating point and the `MODEINITSMSIG` load
  (`cktdump.c:37-41`): for a circuit with event instances the event
  operating point; under `noopac` on a linear deck, where no operating point
  runs, the vector the previous analysis of the run left (zeros for the
  first). The `.op` plot of the same run is written as before.

In 47's AC plot the imaginary part of the frequency is uninitialized memory:
`CKTacDump` sets only the real member of the reference value
(`cktacdum.c:26,33`) and `OUTpData` writes it as a complex value
(`outitf.c:684-686`). It is usually 0, and a varying tiny value after a
keepopinfo plot. neospice writes 0.

neospice refuses with `UnsupportedInputError`, before it creates the file, a
plot it cannot write as 47 does: `.sens` (47 writes one vector for every
instance and model parameter of every device, `sgen.c`), `.noise` with a
points-per-summary value (a vector for every generator of every device) and
noise or `.pz` with a `.save` card that does not name `all` (`beginPlot`
keeps only the saved vectors; `.save all` keeps every vector). `.pz` of a
circuit with XSPICE event instances is refused when it runs. As 47 does before the operating
point, neospice refuses a `.noise` input source without an AC value
(`noisean.c`), and a `.pz` card with a shorted input or output, a transfer
function of 1 or -1, or a transmission line in the circuit (`PZinit`). The
`.noise` output is `V(out)` or `V(out,ref)`, as `dot_noise` reads it; with a
reference node the gain is `v(out) - v(ref)` and the adjoint system is driven
with +1 at `out` and -1 at `ref`, as `NInzIter` does.

The following state carries from one analysis to the next within a run:

- **Diagonal gmin.** The diagonal (CKTdiagGmin) carries over, as described
  under `gshunt`.
- **Start vector.** Each operating point starts from the solution vector
  that the previous analysis left (CKTrhsOld). The first analysis of a run
  starts from zeros. `CKTic` zeros only CKTrhs (`cktic.c:22-24`), and then
  sets the `.nodeset` and `.ic` values for every analysis type except `.tf`.
  Each analysis leaves the following vector:
  - `.op` and `.tf`: the operating point.
  - DC sweep: its last point.
  - Transient: its last accepted point.
  - AC and noise: the real part of the last frequency's solution. For noise
    this is the unit-input solution, because `NIacIter` swaps the solution
    into CKTrhsOld (`niaciter.c:108`).
  - `.pz`: zeros, because `CKTpzSetup` calls `NIreinit` (`cktpzset.c:153`).

  A transient under `uic` starts from zeros plus the `.nodeset` and `.ic`
  values. Each analysis computes its own operating point; `.ac` after an
  `.op` does not reuse it (`acan.c:134`). The perturbed solves of `.sens` are
  a neospice finite-difference method. Each one starts from the same vector
  as the `.sens` operating point. The start
  vector matters when a device reads it in the first Newton iteration, such
  as a B source (`asrcload.c:78`). A bistable circuit then reaches the
  state that the previous analysis left.
- **MODEUIC.** A `uic` transient leaves MODEUIC set for the operating points
  of the analyses after it (`traninit.c:37`, `pzan.c:41`, `tfanal.c:45`,
  `noisean.c:201`, `cktsens.c:175`). A later transient without `uic`
  clears it. JFET2 and HFET2 skip their convergence test in MODEINITFIX
  under MODEUIC (`jfet2load.c:276`, `hfet2load.c:273`).

Each run (each `Simulator::run`, or each `run_*` call) starts again with a
zero start vector and without MODEUIC.

Deliberate difference from a proven ngspice 47 defect, not copied: the
`.ac` load of a VSWITCH switch (the XSPICE pswitch translation). The MIF_AC
branch of `cm_pswitch` (`xtradev/pswitch/cfunc.mod`) sets
`AC_GAIN(out,out) = -1/r` and `AC_GAIN(out,cntl_in) = -pi_pcntl`, while its
DC branch loads `cm_analog_auto_partial`, whose `out,out` partial is `+1/r`.
MIFload stamps `ac_gain` and `partial` with the same sign, so 47's `.ac` sees
a negative resistor (for a 1k divider with a fully-on 10 ohm switch it gives
v(x) = 1.0101, not 0.990). Its `pi_pcntl` also omits the chain-rule factor
`1/(cntl_on-cntl_off)`. neospice stamps the linearization of the DC model at
the operating point instead: `+1/r` on the port and the control gain
`out*d(1/r)/d(ctrl)` from the control terminals inside the band (zero where
the control is outside the band or `r` is clamped at `r_on`). `AC_GAIN` for
the control port is never set (MIFload zeroes it), so the control port
carries no load in `.ac`, as in 47. This equals 47's `.ac` for the equivalent
B source. `ParserPsaCompare.VswitchAc*IsTheLinearizationNotNgspice47Negation`
check the in-band, fully-on and fully-off cases and pin 47's values.

Deliberate difference from a proven ngspice 47 defect, not copied: the
`.ac` load of an ISWITCH switch (the XSPICE aswitch translation). The MIF_AC
branch of `cm_aswitch` (`xtradev/aswitch/cfunc.mod`) sets
`AC_GAIN(out,out) = -1/r` and `AC_GAIN(out,cntl_in) = -pi_pcntl`, while its
DC branch sets `PARTIAL(out,out) = +1/r`. MIFload (`mifload.c`, the MIF_VCIS
and MIF_ICIS cases) stamps `ac_gain` and `partial` with the same sign, as
`cm_gain` expects. 47's `.ac` therefore sees a negative resistor. For a 1k
divider at 0.7 mA control (r = 2512 ohm) it gives v(x) = -0.705, although its
own `.op` gives dv(x)/dv(in) = +0.285. neospice stamps the linearization at
the operating point instead: `+1/r` on the port, and the control gain on the
control branch inside the band (zero where the resistance is clamped). This
equals 47's `.ac` for the equivalent B source.
`ParserPsaCompare.IswitchAcIsTheLinearizationNotNgspice47Negation` checks
both values.

Deliberate difference from a proven ngspice 47 defect, not copied:
`VSRCbreak_time` is set to -1 only in `VSRCsetup` (`vsrcset.c:34`), once per
job. DCtran's restart block (`dctran.c:116-197`) resets CKTtime and the
breakpoint table, but it does not reset `VSRCbreak_time`. `ISRCbreak_time`
is never reset. The following functions schedule a corner only once CKTtime
reaches that stale value:
- V source PULSE, PWL, TRNOISE and TRRANDOM (`vsrcacct.c:99,176,250,316`);
- I source PWL (`isrcacct.c:187`).

A second transient in one deck therefore misses the corners before the time
that the first transient left. For example, a PULSE with corners at 1, 2 and
3 us, run as `.tran 20u 200u` after a `.tran 1u 100u`, gives 63 points where
the same card alone gives 73. neospice starts every transient with fresh
source breakpoints, so each transient gives the result of its card alone.
`tests/unit/test_analysis_order_compare.cpp` checks this, the run order, the
plot sequence and the state that carries over, against 47.

## .nodeset and .ic cards

ngspice 47 reads the `.nodeset` and `.ic` cards in `INPpas3` (`inppas3.c`),
after every device card, and neospice does the same. Each item is `v` read by
`INPgetTok`, the node read by `INPgetNetTok` and the value read by
`INPevaluate`, so `v(a)=1`, `v( a ) = 1` and `v(a) 1` are the same item and
`v(net_(x))` is the node `net_(x`. A node that no card names gets the warning
"Nodeset on non-existent node" (or "IC on non-existent node") and the rest of
its white-space token is skipped; no node is made. `.nodeset all=val` sets every
voltage node named so far and ends the card. Any other item is a syntax error
that stops the run. As on other cards, `inp_fix_param_values` (`inpcom.c`)
braces a value after '=' that is not a number, and numparam evaluates it: so
`v(a)=vinit` takes the parameter `vinit`, and `v(a)=v(b)=1` stops the run
("Undefined parameter").

In a subcircuit body, `translate()` (`subckt.c`) keeps a `.ic` or `.nodeset`
card and translates the text between each '(' and the next ')' as a node: a
formal node becomes its actual node, a global node stays, and any other node
takes the instance prefix (`.ic v(q)=0.5` in `X1` sets `x1.q`). A '(' with no
')' after it stops the run. A braced value is evaluated with the parameters of
the instance, so `.ic v(tj)=tambient` takes the `tambient` of that subcircuit.

## Transient output with `.options interp`

`.options interp` makes 47 save the transient on the `tstep` grid
(`InterpFileAdd`, `frontend/outitf.c:1497-1643`): a step past the next grid
time saves that grid time with linearly interpolated values, the first and
last time points are saved as they are, and any other step is not saved
(`run->pointCount--`, `outitf.c:1539-1544`). In a binary raw file 47 writes
each row from a row buffer that `fileAddRealValue` fills (`outitf.c:1080-1086`)
and `fileEndPoint` writes (`outitf.c:1103-1110`). `InterpFileAdd` calls
`fileEndPoint` for every step (`outitf.c:1626`), also for a step it does not
save, so the file gets the previous row again for each such step. `fileEnd`
then writes the number of saved points into the header (`outitf.c:1116-1122`).
The minimal deck

```
* .options interp: binary raw of ngspice 47
.options interp
v1 a 0 pulse(0 1 0 1n 1n 0.5u 1u)
r1 a b 1k
c1 b 0 1n
.tran 0.5u 2u
.end
```

run as `ngspice -n -b in.cir -r bin.raw` gives `No. Points: 5` (and `No. of
Data Rows : 5` on stdout), but the file holds 105 rows of 4 values: the time
column is 0 (29 rows), 5e-07 (25 rows), 1e-06 (25 rows), 1.5e-06 (25 rows)
and 2e-06 (1 row). A reader that takes the header's 5 rows gets five rows at
time 0. The first row of each run of equal times holds the saved point; the
other rows copy it. neospice writes the saved points only: here the same 5
rows as the first row of each run in 47's file, bit for bit, with a header
that matches. The derived example `tran/examples/delta-sigma-1_tran.cir`
drops the `.options interp` of its original for this reason.

## AC frequency grids

For a DEC AC sweep covering less than one decade, the candidate uses the fixed
ratio `exp(log(10)/points_per_decade)`. A sweep from 1 to 3 Hz with ten points
per decade returns approximately `1, 1.25893, 1.58489, 1.99526, 2.51189` Hz.
It does not redistribute those points to force a 3 Hz endpoint. Equal start/stop
and very narrow ranges produce one point rather than an undefined grid.

For ranges of at least one decade, ngspice 47 retains the older AC rule:
`floor(log10(stop/start)*points_per_decade)` intervals span the range.
Noise DEC always uses the fixed ratio. Incremental arithmetic and the reference's
endpoint tolerance remain in effect. AC LIN with one or two requested points
still gives one point. Noise LIN with two gives two. These behaviors are checked
against reference vectors, not inferred from labels alone.

Source provenance and successful/failed checks are retained in
[checkpoint18](evidence/joss/2026-09-10-validation-18.json). Subsequent full
corpus runs are linked from [progress](joss-progress.md).

## MES geometry

MES netlists now treat `AREA` and `M` independently, as ngspice 47 does.
`AREA` scales each instance and `M` counts parallel copies. Thus
`AREA=2.5 M=3` and `M=3 AREA=2.5` describe the same device. Neither assignment
overwrites the other. The DC/transient, AC and noise equations apply the
multiplier. The registry builder also accepts both geometry parameters.

The public `area` and redundant `m` queries both return effective area,
`AREA*M`, matching direct queries to ngspice 47. In the example they return 7.5,
not the raw multiplier 3. This query convention differs from the input meanings.

Earlier neospice checkpoints treated the two named inputs as
aliases. To preserve that behavior explicitly, put the old final assigned value
in `AREA` and set `M=1`. For example, old `AREA=2.5 M=3` becomes `AREA=3 M=1`.
Old `M=3 AREA=2.5` becomes `AREA=2.5 M=1`. HFET's separate multiplier semantics
are unchanged.

The unchanged nine noise fixtures pass against 47. Additional regressions compare
a multiplied instance with explicit parallel devices for DC, AC, transient and
intrinsic noise. See [checkpoint 19](evidence/joss/2026-09-10-validation-19.json)
for the tested scope.

## Pulse arithmetic and first-period endpoint

Voltage and current PULSE evaluation now follows ngspice's period subtraction
and ramp arithmetic order. Repetition reduces time by `PER * floor(time/PER)`
only when delayed time is strictly greater than PER. This corrects tiny spurious
voltages/currents from `fmod` at repeated boundaries. At exactly the first PER,
an overlapping pulse (width greater than period) still evaluates in the first
pulse. The next representable time starts the next pulse. An unchanged ngspice 47
CLI probe and two pre-fix failing regressions cover voltage and current sources.
No pulse parameters or existing comparison tolerances changed in this correction.

The transient driver now requests the next PULSE corner from each accepted
source state, before choosing its restart step. It uses the reference
shared-library/XSPICE minimum spacing, `10 * delmin`, and resets source request
state for every analysis. The older `get_breakpoints()` helper still returns
nominal corners for callers. The transient driver does not use that static
list: PULSE and PWL corners come only from the source accept step, as in 47,
and every request goes through the CKTsetBreak table, so of two corners
closer than CKTminBreak the earlier one is kept whichever is requested first.

This resolves the strict long-RC/RLC benchmark comparisons against 47 without
changing their inputs or thresholds. The long RC output matches exactly. The
RLC worst normalized error is approximately 7.48e-12. Both new required regression
cases pass against ngspice 47. Current suite results are in [progress](joss-progress.md).
RFF70N06 remains unresolved.

This does not certify all PULSE modes. Defaults, optional pulse-count/phase modes
and reusing omitted defaults across analyses still need a final scope audit.
The new reuse test covers explicitly supplied pulse parameters and request-state
reset. It does not claim that omitted defaults are re-resolved correctly.

## Option scale

`.options scale=value` is a front-end variable that ngspice 47 reads while it
parses and sets up the devices (inp.c `inp_dodeck`, then `cp_getvar("scale")`
in the parameter and setup code). neospice reads it from the deck before any
card is parsed, as 47 does, and multiplies:

- `W` and `L` of a semiconductor resistor (resparam.c) and capacitor
  (capparam.c); the model `DEFW`/`DEFL` are not scaled;
- `W`, `L`, `AD`, `AS` by `scale` squared where an area, and `PD`, `PS` of
  MOS1, MOS2, MOS3, BSIM3, BSIM3v32, BSIM4, BSIM4v7, BSIMSOI, HiSIM2 and
  HiSIM_HV instances (the `*par.c` of each);
- the `W`/`L` area and perimeter and the metal and poly area of a level 3
  diode (diosetup.c).

The VDMOS parameter code reads `scale` but applies it to nothing, and neospice
does the same. The words are read as `cp_setparse` reads them: within a card
the last `scale` word wins, across cards the first card with one decides, and
the number is parsed as `ft_numparse` does (`1u`, `1mil` is 25.4 u, `1_u` is 1,
trailing letters are skipped). A `scale` that is not a number (a bare `scale`,
`scale=abc`) leaves the factor at 1. A card with `{` stays in the deck in 47 and
reaches `INPdoOpts`, which has no `scale` option, so a card that names `scale`
and contains `{` (or a quoted expression, which is rewritten to one) is a
`ParseError`, as the 47 run stops. An `.options` card inside a `.subckt`
counts, whether or not the subcircuit is instantiated. Binned MOS model
selection by scaled `W`/`L` (inpgmod.c) is not implemented: a card that names a
binned model is rejected as an unknown model.

## Operating-point options

`.options` sets the CKTop policy as in ngspice 47 (cktsopt.c, cktop.c):

- `noopiter` (bare, or `noopiter=1`) skips the first Newton iteration and
  goes directly to gmin stepping.
- `noopac` (bare, or `noopac=1`) skips the operating point of AC and noise
  when the deck is linear, as cktdojob.c:109 sets `CKTnoopac = noopac &&
  CKTisLinear`. The deck is linear (inp.c `cktislinear`) when every card
  after subcircuit expansion starts with r, l, c, i, v, e, g, f, h or k (or
  is a comment or dot card). Any other deck runs CKTop as usual. Without
  `noopac`, a failed operating point is an error of the analysis; there is no
  zero-operating-point substitute.
- `gminsteps` is 1 by default: dynamic gmin, then true gmin. The bare
  `dyngmin` option keeps dynamic gmin only. A value above 1 selects spice3
  gmin stepping with that many steps, and 0 or less skips gmin stepping.
- `srcsteps` is 1 by default: Gillespie source stepping. A value above 1
  selects spice3 source stepping in that many equal steps, and 0 or less
  skips it.
- `gminfactor` (default 10) is the gmin step factor.
- `gshunt` sets the diagonal conductance that the stepping methods leave
  behind (CKTdiagGmin, added to every diagonal at each Newton
  factorization). The diagonal is 0 when the circuit is created and changes
  only where a CKTop stage sets it: dynamic gmin and spice3 gmin stepping
  leave `gshunt` on success or failure, and Gillespie source stepping leaves
  `gmin` once its zero-source point has converged (and `gshunt` when it has
  not). A direct Newton operating point, spice3 source stepping and OPtran
  leave it unchanged, so `gshunt` has no effect on a deck whose operating
  point converges directly. Nothing resets it between analyses or between
  runs: a later analysis, including a transient under `uic`, starts from the
  diagonal the earlier ones left. Gillespie source stepping starts its
  zero-source gmin steps from `gshunt` when it is positive. True gmin
  stepping leaves the device `gmin` at `max(gmin, gshunt)` for the rest of
  the run; each run starts again from the deck value, as CKTdoJob does.
  The analyses of a deck run in 47's order (see "Analysis order and state
  between analyses"), so the diagonal each one starts from is the one 47
  gives it.
- Integer options round a real value with `floor(x + 0.5)`, as `if_option`
  does.

OPtran runs by default with a 100 ns step to 10 us, as after 47's
`optran 1 1 1 100n 10u 0` (the analog OPtran's values are one ulp off; see
"Results differ: neospice deviations not yet fixed"). The `optran` command lives in `.control`, which
neospice refuses, so the API sets its state through `SimOptions`
(`optran`, `optran_step`, `optran_final`). The ramp time is not supported.
As in 47, a failed OPtran step is divided by 8 down to CKTdelmin, which is
0 except in the transient operating point (1e-11 times the `.tran`
maximum step), and every OPtran step evaluates source waveforms, B-source
`time` and T-line delays at time 0, because OPtran never advances CKTtime.

## Source waveform defaults and source stepping

V and I sources evaluate their waveforms as ngspice 47 `vsrcload.c` and
`isrcload.c` do:

- SIN `FREQ` and EXP `TD1`, `TAU1`, `TD2` and `TAU2` take their defaults
  (`1/TSTOP`, `TSTEP`, `TD1+TSTEP`) only when they are omitted or exactly 0.
  A negative value is used as given. The defaults are resolved again for each
  transient analysis, so a second `.tran` on the same circuit uses its own
  step and stop time.
- PULSE, SIN, EXP, PWL, SFFM and AM need at least two values. A card with fewer
  is an error, as in 47 (`vsrcpar.c`, `isrcpar.c`), e.g. `V1 a 0 PWL(0)`. Under
  the strict-if-used rule of "Input errors", `ustep` of `control.lib` is a
  BOTH_FAIL corpus fixture for this reason.
- A PWL vector is kept as given, odd or even, and the corner scan, the end
  time (coefficient `n-2`), the final value (`n-1`) and the `r=` start are read
  by position as in `vsrcload.c`, `vsrcacct.c`, `vsrcpar.c` and the I source
  equivalents. With an odd count the last number is a time at the corner scan,
  and the end time is the last value, so `PWL(0 0 1m 1 2m) r=0` never repeats,
  and the segment that ends at the last time reads the coefficient past the
  vector as 0 (47 reads a heap size field there, which is a denormal).
  `r=` and `td=` inside the parentheses (`PWL(0 0 1m 1 r=0)`) end the number
  vector and are instance parameters, as after the `)`.
- On V and I cards '(' ')' ',' separate tokens as in 47 (`INPgetTok`,
  `INPgetUTok`, `inpgtok.c`), so `DC(0.18)`, `DC (0.18)`, `(0.18)`, `AC(1)` and
  `AC(1,90)` read as `DC 0.18`, `0.18`, `AC 1` and `AC 1 90`. A waveform call
  keeps its own parenthesized list, and a `{..}` or `'..'` expression is not split.
- A token on a V or I card that is not a parameter keyword stops the deck with
  `unknown parameter (<token>)`, as in 47 (`INPdevParse`, `inpdpar.c`). A bare
  number is the leading DC value only as the first token after the nodes, so
  `V1 a 0 DC 1 0.5` and `V1 a 0 DC 1 foo` fail. Keywords match exactly: `dc`,
  `acmag`, `acphase`, `ac`, `pulse`, `sin`, `sine`, `exp`, `pwl`, `sffm`, `am`,
  `r`, `td`, `distof1`, `distof2`, `file`, and for V `portnum`, `z0`, `pwr`,
  `freq`, `phase`; for I `m` and `c` (a second name for `dc`). A keyword value
  can follow with or without `=`. A real-valued keyword (`dc`, `acmag`,
  `acphase`, `r`, `td`, `m`, `c`) at the end of the card, or followed by a
  token that is not a number, takes the value 0 (`INPgetValue`, `inpgval.c`
  ignores the failed `INPevaluate`) and the token is read as the next
  parameter: `V1 a 0 DC 5 DC` is a 0 V source and `I1 0 a DC 5 M` has no
  current. Numbers after a waveform call's `)` join its vector
  (`PULSE(0 1) 5`). `AC` takes at most two numbers. `distof1`/`distof2`,
  `z0` and `phase` are read and not used. `r` is checked against the latest
  waveform vector of any kind, as `VSRC_R`/`ISRC_R` do (`vsrcpar.c`,
  `isrcpar.c`): a value below -0.5, or a card without a vector of two values,
  gives no repetition; otherwise the value must be below the entry at
  position order-2 and equal an entry at an even position, or the card fails
  (`V1 a 0 SIN(0 1 1k) R=1` fails, `R=0` is accepted and has no effect on a
  SIN source). In ps mode (`ngbehavior` with `ps`) the tokenizer keeps `$`
  mid-line as an ordinary character, so `V1 a 0 DC 1 $ c` fails on `$` as 47
  does in that mode; outside ps mode the `$` after a blank starts a comment
  (see "Comments and continuation lines").
- Source stepping (`CKTsrcFact`): in a DC operating point and a DC sweep a
  source with a DC value loads `DC * srcFact`. A waveform source without a DC
  value loads its time-0 value unscaled. In the transient operating point the
  time-0 waveform value is scaled by `srcFact`. A DC current source is scaled
  in its default branch as well, so it loads `DC * srcFact^2` there. In every
  DC solve the waveform is read at time 0.

Not supported:

- TRNOISE and TRRANDOM. 47 draws their values from its random number
  generators (`1-f-code.c`, `randnumb.c`), which neospice does not reproduce.
  neospice refuses the card with an error. Before, it read the waveform's
  numbers as a DC value.
- RF ports. A V card with `portnum`, `pwr` or `freq` is an RFSPICE port in
  47 (`vsrcset.c`, `vsrcload.c`, `vsrctemp.c`: a `z0` resistor and the port
  source; `pwr` and `freq` replace the waveform by the port source). neospice
  refuses the card with an `UnsupportedInputError`.
- EXTERNAL. The 47 CLI reads it as an unknown parameter and the shared library
  needs a host callback. neospice refuses it, as the CLI does.

### ngbehavior modes

47 reads `ngbehavior` in `set_compat_mode()` (`inpcompat.c`): each of `hs`,
`ps`, `xs`, `lt`, `ki`, `a`, `ll`, `s3`, `eg`, `spe` and `mc` is a substring of
the value, `spe` clears `ps`, `lt`, `ki` and `eg`, `hs` is dropped when `ps` is
named, and `mc` clears every flag but `s3`. A value with none of them (`ng`,
`spice3`) is the default mode. `Simulator::set_ngbehavior()`, which the CLI's
`-D ngbehavior=` calls, applies the same rules.

- Implemented: `ps`, `a` (with `ps`), `ll` (47 never reads it) and `mc`.
- `xs`: V and I PULSE read the eighth value as a phase in degrees, not a pulse
  count (`vsrcload.c`, `vsrcacct.c`, `isrcload.c`, `isrcacct.c`). A positive
  phase delays the train by `PER - fmod(phase/360, 1) * PER` (a multiple of
  `PER` is no delay), the pulse count limit does not apply, and the I source
  breakpoint shift is `TD - deltat`. `NgbehaviorModes.Xs*` compare the time
  points and values with 47.
- Refused with an `UnsupportedInputError` naming the value: `hs`, `lt`, `ki`,
  `s3`, `eg` and `spe`. Their effects (HSPICE and LTspice card rewrites, KiCad
  `/gnd` nodes, the spice3 compatibility skip and noise formula, EAGLE and
  Spectre handling) are not ported. `NgbehaviorModes.UnimplementedModesAreRefused`
  checks that 47 accepts each of these.
- `a` and `all` alone no longer switch on PSpice compatibility: in 47 `a` only
  matters together with `ps` or `lt`.

`SinExpSource.*`, `SourceStepping.*`,
`NgspiceCompareTest.NegativeSinFrequencyAndExpDelaysMatchNgspice47`,
`NgspiceCompareTest.SinExpDefaultsFollowEachTransientLikeNgspice47`,
`InputErrorParity.SourceWaveformsNeedTwoValues` and
`InputErrorParity.ExternalSourceIsRejected` cover these rules.

## PSpice U devices

Under PSpice compatibility neospice runs 47's U-device translator
(`u_instances`, `inpcompat.c:455-632`, ported in `src/parser/udevices/`) as the
first step after tokenization (`src/parser/udevice_stage.hpp`), where 47 runs
it inside `pspice_compat`:

- `ngbehavior=psa`: once over the whole deck. `ngbehavior=ps`: over each file
  read through `.include` (or `.lib`, which `ps` reads as `.inc`), with the
  files it includes, which are therefore processed twice as in 47; the
  top-level deck is not processed.
- A subcircuit of only U, X, comment and timing `.model` cards becomes XSPICE A
  cards; an X-only subcircuit is regenerated without its `optional:` section,
  so a PSpice deck whose `optional:` header failed now runs as in 47.
  Untranslated subcircuits keep their cards and reach the usual diagnostics
  when used.
- The translator reads typed variables. `--set name=value` on the CLI
  (`Simulator::set_command`) is a `set` line of `.spiceinit`: a number is a
  number. `-D name=value` (`Simulator::define_variable`) is a string, so
  `-D ps_global_tmodels=1` has no effect, as in 47. With `ps_udevice_exit`
  set, a U syntax error ends the run with 47's
  `ERROR: fatal error in ngspice, exit(1)` and that exit status.
- Messages go where 47 prints them: `WARNING`, `NOTE` and `TRANS_OUT` lines to
  stdout, `ERROR` lines to stderr.
- `neospice deck.cir --dump-stage translate` prints the translated
  subcircuits in 47's `TRANS_OUT` form (before the `$D_HI` correction below);
  `--dump-stage expand` prints the expanded cards in the `listing expand`
  layout; `autobridge` is not available yet. `tools/compare_front_end.py`
  compares the translate dump with the ngspice 47 text goldens of the digital
  reference set (`tools/front_end_text.py` states the normalization).
- Plain-gate `$D_HI` inputs are connected to the `hilo_drive___1` helper after
  translation (`src/parser/udevices_dhi_correction.hpp`); see "Results differ"
  above. `$D_LO` is kept as 47 writes it.

A translated A card whose timing model 47 cannot find stops with 47's "unable
to find definition of model".

Known limitations:

- Only decks read through `NetlistParser::prepare()` are translated. Text
  loaded with `load_definitions()` or `Circuit::include` skips the stage, so a
  U-device subcircuit loaded that way stays untranslated.
- A deck in which neospice detects PSpice syntax by itself, without
  `-D ngbehavior=...`, is translated as in `ps`, never as in `psa`.
- With `ps_ports_and_pins` bit 2 set (a `TRANS_OUT` listing),
  `--dump-stage translate` prints each `TRANS_OUT` line twice: once as the
  translator's message, once as the dump.

## Event-driven `.dc`, AC and noise

The decks below are in `tests/circuits/mixed_signal/analyses/defects/`; the
proof of each item (47 source lines, reference output, gdb probes of the
reference CLI) is in
[the phase 6 defect evidence](evidence/mixed-signal/phase6-defects/README.md).
ngspice paths are relative to `source/src/`.

- Hybrid calls outside transient. `EVTcall_hybrids` stops after the first
  hybrid whose call leaves `g_mif_info.breakpoint.current < CKTtime`
  (`xspice/evt/evtcall_hybrids.c:78-85`), a test for a rejected time step.
  Only transient and OPtran set `breakpoint.current` (0.0 before the first
  transient), and outside transient `CKTtime` holds the previous sweep value
  until the next job starts (`dctrcurv.c:370-378`, `cktdojob.c:134-137`). In
  47, a `.dc` over positive values therefore calls only the first hybrid from
  its third point on (`hybrid_trunc_pos`: of two identical `adc_bridge`
  instances on one node, one switches at 0.5 V and the other stays `0s`),
  while the same sweep over negative values calls all of them
  (`hybrid_trunc_neg`). A `.op` or `.noise` after a `.dc` in the same deck
  starts at the last sweep value and calls only the first hybrid too
  (`hybrid_trunc_dc_op`, `hybrid_trunc_dc_noise`). The same decks run after a
  `tran 1n 2n` in the same 47 process call every hybrid. neospice calls every
  hybrid outside transient and keeps the test inside transient.
- Step label of a resistance sweep. 47 reads the label as
  `((RESinstance*)(job->TRCVvElt[0]->GENmodPtr))->RESresist`
  (`dctrcurv.c:328-330`), a model read as an instance, which lands on the
  model's `tce` (`rsweep_label_tce`: every entry labelled 0.125). neospice
  labels each entry with the instance's resistance, the value 47 assigns to
  `CKTtime` (`dctrcurv.c:375-376`).
- Step label after OPtran. When `EVTop` at a sweep point reaches OPtran,
  OPtran leaves its time in `evt_step` (`optran.c:698-700`) and 47 saves the
  entry with it (`dctrcurv.c:344,361`; `optran_label`: entries at 0 V and
  0.5 V both labelled 1e-05). neospice labels every DC entry with the sweep
  value of its point.
- AC and noise whose event operating point fails. 47 overwrites the error of
  the first `EVTop` with the `CKTload` result (`acan.c:122-128,148-149`,
  `noisean.c:175-181,217-218`), so `ac_op_fail` and `noise_op_fail` write
  their plots from the unconverged state and exit 0, while the analog branch
  of the same statement, the `hertz` loop, `.op` (`op_fail`) and `.dc` stop.
  neospice stops with `AC operating point failed -` (stdout) or
  `Error: NOISE operating point failed -` (stderr).
- `d_source` with a table file that has no data rows (`dsource_depth0`). At
  time 0, 47 reads `all_timepoints[0]` of a zero-length table before it tests
  the depth (`xspice/icm/digital/d_source/cfunc.mod:1087-1088`). The value
  read cannot change the result: the depth test fails and the model posts
  `Uu` and queues no event. neospice tests the depth first and gives the same
  result.

## `.tf`, `.sens`, `.pz` and `.disto` of circuits with XSPICE instances

ngspice paths are relative to `source/src/`.

- `.tf`. `TFan` calls `CKTop` and has no XSPICE block
  (`spicelib/analysis/tfanal.c:44-47`), so 47 makes no `EVTop` call;
  `CKTdoJob` runs `EVTsetup` first (`cktdojob.c:188-205`). neospice does the
  same: `.tf` solves the analog operating point with `CKTop` alone, hybrid
  instances load through its Newton iterations, and the results equal 47's
  (a `dac_bridge` output that no event call has driven reads 0, as in 47).
- `.sens`. `CKTsens` also calls only `CKTop` (`cktsens.c:174`) and runs
  without `EVTop`; neospice does the same. An instance that makes a branch
  equation (a voltage or resistance output, or a current input, of an analog
  or hybrid code model, `xspice/mif/mifsetup.c:325-358`) ends the 47
  process: `CKTsens` calls `DEVsetup` again for each perturbed device
  (`cktsens.c:493`), `MIFsetup` allocates another node, and `cktsens.c:495-498`
  prints "Internal Error: node allocation in DEVsetup() during sensitivity
  analysis" and calls `controlled_exit(EXIT_FAILURE)`. neospice refuses such a
  circuit with `UnsupportedInputError` when it also has event instances.
- `.pz`. `PZan` has no XSPICE block either (`pzan.c:17-80`). neospice does not
  set up the event kernel for it and refuses a circuit with event instances
  with `UnsupportedInputError`.
- `.disto`. neospice has no `.disto` analysis; the card is ignored for every
  circuit, with or without event instances.

## Input-referred noise at very small or zero gain

Noise analysis follows ngspice 47's `N_MINGAIN` convention:
`input_PSD = output_PSD * (1 / max(abs(gain)^2, 1e-20))`.
This bound is part of the reference's analysis semantics, not an accuracy
tolerance or a physical assertion about an amplifier's useful gain. Output
noise is unchanged. The new regressions check an analytically solvable divider
driven by an ideal controlled source at zero gain and below, at and above the
boundary. The larger paired RC/diode-RC noise cases retain their pre-fix failures.

## Input errors

**Rule.** Input that the simulated circuit uses must be correct. If it is not,
neospice stops with a parse error that names the card. It never repairs the
input, gives it a default value or drops it, so it never simulates a partial
circuit. A defect in library text that the circuit does not use is tolerated.
This is a deliberate difference from ngspice 47.

**Reason.** If a run repairs or drops a card, its result describes a circuit
that the netlist does not contain, and nothing in that result shows this.
Before this rule, neospice warned and continued. It ran circuits with an
included file missing, a subcircuit cut short by an early `.ends`, an X card
truncated to the port count, undefined parameters set to 0, `Rser=` ignored on
an inductor, and a B source dropped. ngspice 47 stops on all of these. Vendor
libraries hold hundreds of definitions, and a defect in one of them does not
change a circuit that never instantiates it. ngspice 47 still rejects the
whole deck for some of these defects, even when the circuit does not use the
defective text. neospice does not.

**What "used" means.** Reachability follows what is actually instantiated:

- All text of the deck being simulated is used.
- A card at the top level of an included file (`.include`, the selected
  `.lib` section, at any include depth) is used if it can be built. If it
  cannot be built, it is library text: neospice prints a warning naming the
  card and the error, ignores the card, and continues. Vendor libraries hold
  such text at their top level: prose without a leading `*` (`This file
  contain the following models`, `ohms.`, `subcircuit`), ASCII-art pin
  diagrams (`|  |  |`), and DOS end-of-file bytes. These lines read as
  T, O, S, B or E cards with missing fields, or as unknown device types.
  The rule covers every error found while the card is read, and the S, W, O
  and K lookups made after all cards are read (unknown model, wrong model
  type, missing inductor or control source). Nodes that only the ignored
  card named are removed again (an S, W, O or K card ignored at lookup time
  leaves its nodes unconnected; they settle at 0 V). The rule tolerates a
  defective real element at the top level of an included file too. That
  card is dropped with a warning, not reported as an error. Put circuit
  elements in the deck or in a subcircuit to get the error.
- A card whose instance name an earlier card already has stops the run with
  `Line N: <name>: device already exists, bail out`, as in ngspice 47
  (`CKTcrtElt`, `spicelib/devices/cktcrte.c:30-36`, `E_EXISTS_BAD`,
  `spicelib/parser/sperror.c:32-33`). The names of all device types share
  one table, the compare ignores case (`R_x` and `R_X` are one name), and
  the names of expanded subcircuit cards (`x1.r1`) are compared too; X cards
  are not instances. At the top level of an included file, the second card
  is library text like any other card that cannot be built: neospice prints
  the error as a warning, ignores the card and keeps the first one. 47
  stops the run there too.
- A library line made of binary bytes never reaches this rule: the UTF-8
  check (see "Input bytes") stops the run first, as in ngspice 47. In the
  KiCad corpus this is `transil_ST.lib`.
- Exceptions: a card that neospice cannot simulate but ngspice 47 may build
  stays fatal everywhere. Examples are an XSPICE A card with its model, a
  PSpice digital primitive, and an N, P, U or Y card that names a defined
  `.model`. An N, P, U or Y card that names no defined `.model` cannot be
  built by 47 either (`inp2n.c`, `inp2p.c`, `inp2u.c`, `inp2y.c`), so it is
  ignored like other library text. X cards, `.include` and `.lib` failures,
  and `.subckt`/`.ends` defects keep the rules below.
- The body of a subcircuit is used only when an X card that is reached
  instantiates it, directly or through other subcircuits. Nested definitions
  follow the same rule.
- A `.param` value that cannot be evaluated (undefined name, circular
  definition, a brace inside the formula) is left undefined. It becomes an
  error only when a card that is used refers to it. A definition that a later
  `.param` of the same name replaces is never evaluated, also inside a
  subcircuit body (ngspice 47 `inp_sort_params` drops it), so it is no error.
- The scale suffix of a number is part of the number when `.param` order is
  worked out: `u0={1.25u}` does not refer to a parameter named `u`
  (`numparam/xpressn.c` fetchnumber). A `.param` may also use one defined
  later in the same scope (Sborka.lib `coresat`).
- A parameter named like a scale suffix (`f`, `p`, `n`, `u`, `m`, `k`, `g`,
  `t`, `meg`, `mil`, `a`) never replaces the suffix of a number. With
  `.param N=1`, `B1 n 0 V={N*1n}` is 1e-9, in B, E/G `VALUE`, `.param`,
  instance values, subcircuit bodies and `.func` bodies whose formal is
  named `n`. ngspice 47 reads the number and its suffix letters as one token
  first (`inp_modify_exp` with `INPevaluate`, numparam `fetchnumber`), and
  replaces a `.func` formal only after an operator, a space, `,` or `=`
  (`search_func_arg`). In B, E and G expressions `mil` is 25.4e-6
  (`INPevaluate`); in `.param` and instance values it is 1e-3, as below.
- A `.param` value ends at white space unless a `(` is still open
  (ngspice 47 `inp_split_multi_param_lines`, `inpcom.c:5746`). So
  `ags1=(scale*15.6E-12 + 13.1E-12)` and `d = (2 + 1)*4` are one value each,
  and an open group runs on into the `+` continuation lines. Outside a group,
  `b = 2 + 3` is still `b=2`.

**Fatal when used** (the ngspice 47 source is given for each):

| Condition | ngspice 47 |
|---|---|
| `.include`/`.lib` file not found, `.lib` section not found, no file name | `inpcom.c` inp_read: "Could not find include file" |
| `.subckt` without `.ends`, `.ends` without `.subckt` | `inpcom.c` inp_check_syntax: "Mismatch of .subckt ... .ends statements!" |
| X card naming an unknown subcircuit | `subckt.c`: "unknown subckt" |
| X card with too many or too few connections | `subckt.c` translate: "Too many/Too few parameters for subcircuit type" |
| Undefined parameter in `{}`, in an X parameter, in a source value or in a B expression | `numparam/xpressn.c` fetchnumentry: "Undefined parameter [name]" |
| Brace inside a `.param` formula, e.g. `.param b=2*{a}` | `numparam/xpressn.c` formula: "Syntax error: letter [{]" |
| Unknown instance keyword on R, C, L, D or J, e.g. `L1 a b 1u Rser=1` | `parser/inpdpar.c` INPdevParse: "unknown parameter (rser)" |
| Unknown or wrong-level key on an M card, e.g. `M1 ... delvto=0.2` on a level-1 model or `sa=1u` on MOS1 | `parser/inpdpar.c` INPdevParse: "unknown parameter (delvto)"; every key a level's instance table has (`delvto`, `mulu0`, `delvt0`, `icvds`, ...) is applied |
| M card with seven terminals on a model other than BSIMSOI | `parser/inp2m.c` model_numnodes: "too many nodes connected to instance" |
| Flag keyword given a value, e.g. `tnodeout=1` on a BSIMSOI M card | `parser/inpgval.c` IF_FLAG takes no value, so INPdevParse reads the value as a keyword: "unknown parameter (1)" |
| B expression that does not parse or uses an unknown function | `inpptree.c`: "no such function" |
| B card with a word where an instance parameter value goes, e.g. `m=abc`, or a parameter before `V=`/`I=` | `parser/inpdpar.c` INPdevParse: "unknown parameter (abc)"; `numparam`: "Undefined parameter [v]" |
| `I()` in a B, E/G `value=` or TABLE expression naming no branch after the `inp_meas_current` rewrite, e.g. `max(0,I(R1))` or a top-level `I(x1.r1)` | `asrcset.c`: "unknown controlling source" |
| R card naming `v(`, `i(`, `temper`, `hertz` or `time`, or C card holding `q=`, without a `{...}` equation, e.g. `R1 a 0 1k*v(a)` or `C1 b 0 Q=1e-9` | `inpcom.c` inp_compat: "mal formed resistor instance R", "mal formed capacitor instance C" |
| V, E, H or V= B source with both terminals on one node | `vsrcset.c`, `vcvsset.c`, `ccvsset.c`, `asrcset.c`: "instance v2 is a shorted VSRC" |
| E/G `FREQ {expr}` card whose expression starts with `v(` and ends with `)` but holds more than a node, e.g. `{V(a)+V(b)}`, or a table value that is not a number | `inpcom.c` replace_freq reads `a)+v(b` as the input node; `mif_inp2.c`: "Too many connections -- expecting model name but encountered other tokens" |
| E/G `FREQ {expr} = ( f, a, b, c) ...` card whose first row, braced by `inp_fix_param_values`, has more than three parts | `numparam/xpressn.c` formula: "Syntax error: letter [,]" |
| D or J card naming a model of another type, or of a type the reference build cannot instantiate (CIDER `numd`, `nbjt`, `numos`, `ndev`, any unknown type name) | `inpgmod.c` INPgetMod: "incorrect model type" or "could not find a valid modelname". `inpdomod.c` has no CIDER branch in this build, so those types have no device type; an unused such model only draws a warning and is ignored |
| Any other element card that cannot be built (missing fields, wrong model type, K naming a missing inductor) | the corresponding device setup or parser |

An unknown keyword on an R, C or L card whose text holds `.model` is the exception: `inp.c` inp_dodeck prints the error as a warning
("Model issue on line") and the run goes on. The device is kept with the keywords read before the error,
as in `C1 a 0 1u.MODEL DX D(M=0.5)`.

An R card whose model token names a defined model of another type, or a C or L card that names one before the
value, fails with "incorrect model type for resistor" or "incorrect model type" (`inp2r.c`, `inp2c.c`, `inp2l.c`).
With `.model` in the card text that is a warning too: no instance is made and its nodes exist, so
`Rdgd 4 6 10meg.MODEL DGD D(M=0.54)` leaves the resistor out. Without `.model` the run stops.
An `AKO:base` model inside a subcircuit takes its base from the same subcircuit first and from the top level only
when the subcircuit defines no model of that name (`inpcompat.c` `ako_model`/`find_model`).

In PSpice mode (`ps`, `psa`), `pspice_compat` rewrites `TC=a,b` on R, L and C cards to `tc1=a tc2=b` and
cuts the card after the TC values. Outside it, R reads `tc=` as `tc1`, and `tc=a b` as `tc=a tc2=b`
(`inp2r.c`); C and L have no `tc` keyword and fail with "unknown parameter (tc)".

**Tolerated when unused.** If no reached X card instantiates a definition,
neospice reads that definition but does not report its defects. This covers a
missing include inside the definition, a definition cut short by an extra
`.ends`, and a `.subckt` left open at the end of an included file. In that last
case, the open definition closes at the end of the file, so it cannot absorb
the text that includes it. If the circuit instantiates such a definition, the
run stops with the original defect.

There is one exception. Suppose an early `.ends` leaves cards outside every
definition, so they read as top-level circuit. That happens in
`Ltc_Old_Big.lib`, where `XLT1797` follows `.ENDS LT1800MD`. Every circuit that
includes the text uses those cards, so this is an error for all of them.

**Named extensions.** There are none on the native R card: the AC
resistance is the ngspice 47 instance parameter `AC=`, and `RAC=` is rejected
with `unknown parameter (rac)` as in 47 (a `.model` card ignores `RAC`).
Keywords that ngspice 47 accepts but neospice does not
implement are still accepted, for example `bv_max` on R. `noisy` (or `noise`)
on a constant R is honored: `noisy=0` removes the resistor's noise sources, as
in `resnoise.c`.

**Transmission lines.** The T card reads the ngspice 47 TRApTable keywords:
`Z0` (or `ZO`), `TD`, `F`, `NL`, `V1`, `I1`, `V2`, `I2`, `IC=v1,i1,v2,i2`,
`REL` and `ABS`. Another keyword fails with "unknown parameter (x)", an IC
with more than four values or an output-only keyword fails as in 47, and a
card without `Z0` fails with "transmission line z0 must be given". `Z0` has
no sign check. Without `TD`, the delay is `NL/F` with the defaults
`NL=0.25` and `F=1e9`. The O card reads `V1`, `I1`, `V2`, `I2` and `IC=` as
SPICE numbers. The LTRA model reads the LTRAmPTable keywords; `HALFCONTROL`,
`FULLCONTROL`, `CHOPREL` and `CHOPABS` are not in it and are ignored.
`.options trytocompact` makes LTRA use linear interpolation and compact its
history, as `ltrasetup.c` and `LTRAaccept` do.

**Model VERSION and LEVEL selection.** `inpdomod.c` picks the BSIM3, BSIM4 and
HiSIM_HV implementation from the prefix of the model's VERSION text, and only
when an instance uses the model. VERSION 3.0 and 3.1 (BSIM3v0, BSIM3v1) and
4.0 to 4.6 (BSIM4v5, BSIM4v6) select devices neospice does not have; the run
stops with an `UnsupportedInputError` whose text starts `Unsupported model
VERSION` and names the device. A VERSION that 47 does not map at all stops
with 47's text, "Device type BSIM3 (BSIM4, HiSIMHV) version X not available in
this binary". An unused model card is ignored, as in 47. LEVEL=54 is read as
LEVEL=14. A LEVEL 14 card with no VERSION, VERSION "default" or a VERSION that
starts with 4.8 selects BSIM4 (4.8.3), and VERSION 4.7 selects BSIM4v7
(`inpdomod.c:297-314`). Each device takes its own DEVices position. 47's
b4set.c:207 matches "4.8" before the exact 4.8.0 to 4.8.2 texts, so every 4.8.x
VERSION runs as 4.8.3, and neospice does the same. The BSIM4 instance
parameters `mult_i`, `mult_q` and `mult_fn` do not exist in BSIM4v7, so a 4.7
card rejects them with 47's "unknown parameter". In PSpice mode (`ps`, `psa`) a `.model` NMOS/PMOS card with LEVEL=6
or 7 is rewritten to `level=8 version=3.2.4` and LEVEL=8 to `level=14
version=4.5.0` (`inpcompat.c:754-810`); text before the level token is dropped,
as in 47. `InputErrorParity` (VERSION cases and
`Bsim4MultiplierParametersFollowTheSelectedVersion`),
`MosfetParser.Level14NmosCardInstantiatesDevice` and `ParserPsaCompare.MosLevel*`
cover it.

`tests/unit/test_input_error_parity.cpp` runs a deck for each fatal class
through the ngspice 47 CLI and through neospice. It asserts that both reject
the deck, and that a valid companion deck gives the same operating point in
both. It also checks the tolerated cases.
`InputErrorParity.TopLevelLibraryTextTolerated` puts each kind of library
text line at the top level of an included file and of a `.lib` section. It
asserts that ngspice 47 rejects the deck and that neospice gives 47's
operating point for the deck without the line. It also asserts that both
reject the same line in the deck itself and in an instantiated subcircuit
body. `InputErrorParity.UnsupportedLibraryCardStaysFatal` checks that a URC
card with its model, which 47 builds, stays fatal at the top level of an
included file.

**Known differences in input handling.** neospice accepts or rejects these
differently from ngspice 47. Each is a gap in neospice, not a deliberate
rule.

- Unknown bare token after an R, C or L value, e.g. `R1 a b 1k foo`: 47
  fails with "unknown parameter (foo)". neospice checks only `key=value`
  keywords and accepts the card.
- LTspice table form `E1 n+ n- nc+ nc- table=(0,0 1,2)`: 47 accepts it.
  neospice rejects it with "VCVS 'E1' has invalid gain".
- A subcircuit whose name contains `/` and whose `.subckt` line has `PARAMS`,
  e.g. `.subckt AB/CD A B PARAMS: r=1k` with `X1 in 0 AB/CD`: 47 fails with
  "unknown subckt". neospice instantiates it. Without `PARAMS` both accept.
  The fixtures that name such subcircuits (`siemens.lib`, `simid.lib`) are
  BOTH_FAIL for other reasons.
- `.func` expansion order: 47 expands `.func` before `inp_meas_current`, so an
  `I()` that appears only inside a `.func` body is rewritten to its branch
  current. neospice expands `.func` later and does not rewrite it.
- The inductor branch of `inp_compat` (L lowering) and the `enable_noisy_r`
  variable (set only from a `.control` script) are not implemented.
- In an audit of the BOTH_FAIL fixtures (81 error groups, about 530 reruns),
  47 failed on every sampled deck. No sampled fixture is one that 47 builds
  and neospice rejects.

## UTF-8 byte-order mark

ngspice 47 `inp_read` strips a UTF-8 byte-order mark (EF BB BF) from the start
of every line it reads, in the main deck and in every included file. neospice
does the same when it reads a deck or an included/library file, so a BOM no
longer reaches the card parser as an unknown device type. Covered by
`InputErrorParity.Utf8ByteOrderMark`.

## Brace groups in behavioral expressions

A B, E or G expression that holds several brace groups, such as
`i={icc}*v(out,com)/{vst}`, is read as written: the outer braces are removed
only when the first `{` is closed by the last `}`. A `;` after the brace that
closes a group (`VALUE={...}; * note`) starts a comment, as it does outside
braces. Both match ngspice 47 (`inpcom.c` brace and comment handling before
`inpptree-parser.y`).

## Single-quoted expressions

ngspice 47 `inp_change_quotes` (`inpcom.c`, called from
`inp_fix_for_numparam`) turns each pair of single quotes on a card into `{`
and `}`, after comments are stripped and continuation lines are joined. It
skips `.lib` cards and the `.control` section. `'expr'` is therefore `{expr}`
in a `.param` value (`.param r='2*3'`), a B source expression
(`V='g*v(a)'`), an element value, a model parameter and a waveform argument
(`PULSE(0 2 't1' 'tr' 'tf' 't2 - t1' 10000)`). neospice does the same in
`tokenize()`, so a quoted group holding spaces is one token and every later
step reads braces. An odd quote leaves a brace open to the end of the card,
as in 47. `InputErrorParity.QuotedExpressionsAreBraced` and
`InputErrorParity.QuotedSourceArgumentsInSubcircuit` compare against 47.

## Parameter values written back into cards

ngspice 47 numparam writes every value it evaluates back into the card text
with `double_to_string` (`numparam/xpressn.c`), which uses `"% 23.15e"`. The
device parser then reads that text with `INPevaluate`, so the digits decide
the last bit of the value: `L={L}` with `L=12.0nH` reads
`1.200000000000000e-08`, which is 1.2e-08, while the shortest text `1.2e-08`
would give 12 * 1e-9 = 1.2000000000000002e-08. neospice writes the same 16
significant digits for `{...}` groups and parameter names in behavioral
expressions, so the device parser reads the same digits as in 47. An X-card
assignment goes into the instance dictionary as a double (`nupa_subcktcall`),
so neospice binds it as a number and does not write it out as text at each
subcircuit level; with `%.15e` each extra round trip could move the last bit
again. A tolerance compare cannot see the difference, but OPtran of the SIOV
varistor models (`siov.lib`) runs down to 1e-22 s steps, where the last bit
decides which state the operating point ends in.

The B-source derivative of `log10(u)` is 47's `M_LOG10E / u` (`PTF_LOG10` in
`inpptree.c`, divided by `PTdivide`), not `1 / (u * ln 10)`, which can differ
in the last bit. `ParserPsaCompare.SubstitutedParameterValuesMatchNgspice47Exactly`
checks a substituted source value, the SIOV `E_SW` constant, a subcircuit
`.param` expression and a value passed through two X levels for exact
equality with 47. `ParserPsaCompare.Log10DerivativeMatchesNgspice47Exactly`
checks the small-signal gain of a `log10` B source exactly.

numparam reads a number literal with `fetchnumber` (`xpressn.c`): `sscanf`
`"%lG"` and then `parseunit` on the next character (T, G, K, MEG, M, U, N, P,
F, A; `mil` starts with M and is 1e-3). The device parser's `INPevaluate`
adds up the decimal digits and multiplies by `pow(10, exponent)`, so the
two can give adjacent doubles: `0.0083472` is 0.0083472 in numparam and
0.008347199999999999 in `INPevaluate`, and `"% 23.15e"` keeps them apart.
neospice reads literals in `{...}` groups, `.param` values and X-card values
the numparam way (`parse_numparam_number`).
`ParserPsaCompare.NumparamLiteralsMatchNgspice47Exactly` checks an X-card
value used in a source and a `VALUE=` expression, a `.param` value and a
literal in braces for exact equality with 47.

numparam `formula` (`xpressn.c`) splits a parenthesised group at its first
and last top-level commas and evaluates each part. Without a function name the
group is its last part: `{(1,2,3)}` is 3, `{(5, 7)}` is 7 and `{2*(1,2,3)+1}`
is 7. A group with three or more commas leaves a comma in its middle part and
fails with "Syntax error: letter [,]". neospice evaluates `{...}` groups,
`.param` values and X-card values the same way; model-card TEMPER expressions,
which 47 reads with the B-source grammar, have no such group.
`ParserPsaCompare.NumparamCommaGroupMatchesNgspice47` checks both.

### numparam functions and the power operator

A `.param` or `{...}` value is evaluated with numparam's function table
(`xpressn.c` `mathfunction()`): `sqr sqrt sin cos exp ln arctan abs pow pwr max
min int log log10 sinh cosh tanh ternary_fcn agauss sgn gauss unif aunif limit
ceil floor asin acos atan asinh acosh atanh tan nint`. `ln` and `log` are both
the natural logarithm, `int` truncates and `nint` rounds half to even. Any other
name (`pwrs`, `stp`, `if`, `atan2`, `table`, `u`) is "Undefined parameter
[name]". `formula()` reads the arguments of every function as `(v, w, u)`: `u`
is the last, `v` the first when there are two or three (1 otherwise) and `w`
the second of three (0 otherwise), and `mathfunction(f, v, u)` ignores `w`.
`pwr(3)` is `pow(1, 3)`, `sqrt(7, 16)` is 4, `max(3)` is 3, `min(3)` is 1 and
`pwr(2, 3, 4)` is `pow(fabs(2), 4)`; a fourth argument is "Syntax error: letter
[,]" and an empty argument list is an error. `pwr(x, a)` is `pow(fabs(x), a)`;
`ternary_fcn(c, a, b)` takes `a` when `c` is not zero; outside the macros below
`limit(nominal, variation)` is `nominal +- variation` with the sign of a random
draw.

`pspice_compat()` (`inpcompat.c`) adds `.func limit`, `pwr`, `pwrs`, `stp`, `if`
and `int` macros that `inp_expand_macros_in_deck` expands in `.param` values.
They exist with `ps` and `a` (`-D ngbehavior=psa`), and with `ps` alone only
when a file is read through `.include` or `.lib`. A macro called with another
argument count is fatal ("parameter mismatch for function call"). In them
`pwr(x, a)` is `pow(x, a)` (`pwr(-2, 3)` is -8, `pwr(-2, 1.5)` is NaN),
`if(a, b, c)` is `ternary_fcn(a, b, c)`, `limit` clamps with either bound
order, `int(x)` is `sgn(x)*floor(abs(x))`, and `stp(x)` is `u(x)`, which no
numparam function provides ("Undefined parameter [u]"). 47's `pwrs` macro is
`sgn(x) * pow(x, a)`, a proven defect
(`tools/ngspice47_corpus_defects.json`); neospice keeps the PSpice
`sgn(x) * |x|^a` for it, as for the behavioral-source `pwrs`
(`NumparamFunctionParity.PsaPwrsIsPspiceNotNgspice47`).

`^` and `**` are `pow(fabs(x), y)`. With `hs` (and no `ps`) a negative base gives
`pow(x, round(y))`, a zero base gives 0 and a positive base `pow(x, y)`. With
`lt` a base of at least 0 gives `pow(x, y)`, and a negative base gives
`pow(x, round(y))` when `y` is within 10 ULPs of an integer and 0 otherwise.

A value that is NaN or infinite (`sqrt(-4)`, `log(0)`, `1/0`, `pow(-2, 1.5)`,
`exp(1000)`) is an error where numparam writes it into a card: "unknown
parameter (-nan)". A parameter that holds one and is not used in a card, or is
only used in further parameters, an `.if` condition or an X-card value, is no
error. `NumparamFunctionParity.*` compares every function with negative and
fractional arguments, the macros, the include rule and the power operator with
ngspice 47 in each mode.

On an E/G `FREQ` card, 47 removes the blanks around `=` (`inp_remove_ws`) and
then braces the value after `=` up to the next blank outside parentheses
(`inp_fix_param_values`) before `replace_freq` runs. A table written as
`{V(a)} = ( 0, 13, 0) ( 150k, 12, 0) ...` thereby becomes
`{V(a)}={( 0, 13, 0)} ( 150k, 12, 0) ...`, numparam reads the first row as 0,
and cm_xfer gets 3N-2 values, reports "badly formed table" and leaves its
output at 0. A keyword after `=` (`= MAG (...)`) is braced instead, and
`replace_freq` reads it through the braces, so that table stays whole.
When the braced row has no blank in its first three characters, as in
`=(0,13,0)`, it defeats the keyword scan
and `replace_freq` leaves the card as it is; 47 then stops at
"Undefined parameter [v]". neospice reads that card as an ordinary E or G
card and does not reach a result either; it does not yet report 47's message.
`ParserPsaCompare.FreqFirstRowBracedAfterEqualsMatchesNgspice47` checks the
KiCad `other.lib` LQ0 inductor and the AC response of four such cards.
