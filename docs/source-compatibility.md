# Source and front-end compatibility with ngspice 47

This file records how neospice reproduces ngspice 47, the sole reference
simulator, feature by feature, and every known difference from it. The 47
source is pinned in `third_party/ngspice47-reference/source`; ngspice paths
below are relative to its `src/` directory or name only the file.

How to read it:

- [Known differences from ngspice 47](#known-differences-from-ngspice-47)
  lists each difference once, in one or two sentences, with the 47 source
  that proves it and a link to the detail.
- The feature sections after it state what neospice does and which 47 code
  it follows. They are grouped as [front end](#front-end),
  [devices and sources](#devices-and-sources), [analyses](#analyses) and
  [mixed-signal](#mixed-signal).
- `Suite.*` names are GoogleTest cases in `tests/unit/` that compare the
  behaviour with the 47 CLI.

The [KiCad experiment](kicad-experiment.md) records the remaining corpus
differences.

## Known differences from ngspice 47

The 104 probes in [`tools/known_differences`](../tools/known_differences/README.md)
run on the pinned 47 binary and on neospice. No probe that both simulators
run gives a different result, except through the proven 47 defects below.
The KiCad corpus counts decks that only one simulator runs separately; see
[the KiCad experiment](kicad-experiment.md).

### Results differ: proven ngspice 47 defects, not copied

neospice keeps the documented definition or the consistent result. The proof
is an equivalent 47 deck without the defective path, the 47 source line, or,
for `pwrs`, the PSpice definition of the function.

- **`pwrs(x, a)` with `x < 0`, PSpice mode.** 47's macro is
  `sgn(x) * pow(x, a)` (`frontend/inpcompat.c:701`); neospice keeps PSpice's
  `sgn(x) * |x|^a`. Evidence: `tools/ngspice47_corpus_defects.json`.
  [Detail](#numparam-functions-and-the-power-operator).
- **`.ac` of PSpice VSWITCH and ISWITCH.** The XSPICE `pswitch` and `aswitch`
  models negate the AC gain (`xspice/icm/xtradev/pswitch/cfunc.mod:323-331`,
  `aswitch/cfunc.mod:188-195`), so 47 sees a negative resistor; neospice
  stamps the linearization. [Detail](#vswitch-and-iswitch-in-ac).
- **A second `.tran` in one deck.** 47 does not reset `VSRCbreak_time`
  (`spicelib/devices/vsrc/vsrcset.c:34`, `dctran.c:116-197`), so the second
  transient misses source corners; neospice starts each transient fresh.
  [Detail](#analysis-order-and-state-between-analyses).
- **Behavioral capacitor `{expr}` with `m=`, PSpice mode.** 47 prints the G
  gain as `"%se9"` (`frontend/inpcom.c:6970`) and reads `m` instead of
  `m*1e9`. Evidence: [device migration status](device-migration-status.md),
  "RES, CAP (behavioral)" row.
- **BSIM4 and BSIM4v5 model check.** 47 keeps the last checked model name in a static and
  compares only the length of the new name (`b4check.c:50-60`,
  `b4v5check.c:46-55`), so it skips a
  model whose name is a prefix of the last one; neospice checks every model
  once. Evidence: [device migration status](device-migration-status.md),
  BSIM4 row.
- **BSIM1 noise.** `b1noi.c` uses the state-vector offsets of gm and cd as
  their values, so 47's channel and flicker noise depend on the position of the
  device in the state vector. neospice uses the state values. [Detail](#bsim1).
- **BSIM2 noise.** `b2noi.c` has the BSIM1 defect: the state-vector offsets of
  gm and cd are used as their values. neospice uses the state values.
  [Detail](#bsim2).
- **MOS6 `@m[cgd]` query.** `MOS6_CAPGD` in `mos6ask.c` adds the gate-source
  overlap factor (CGSO) to the gate-drain capacitance, a copy of the `CAPGS`
  case, while `MOS6load` charges the gate-drain overlap with CGDO. neospice
  reports the capacitance the model uses. [Detail](#mos6).
- **MESA `INVERSE` carried to later instances.** `MESAload` declares `inverse`
  once for the whole call (`mesaload.c:90`) and sets it when VDS < 0
  (`mesaload.c:309-312`), but never clears it, so every later instance of the
  call is evaluated with drain and source exchanged. neospice evaluates each
  instance from the forward direction. [Detail](#mesa).
- **`.options defas`.** `OPT_DEFAS` in `cktsopt.c:111-113` stores its value as
  the drain default, so 47 loses the source default and overwrites `defad`;
  neospice sets each area from its own option. A deck with `AD` and `AS` on
  the M line matches 47 exactly.
- **Three diode paths** (RSW sidewall charge, sidewall tF1, level-3 double
  M). Evidence: [diode investigation](diode-coolmos-investigation.md).
- **Self-heating of the VDMOS and the diode.** The AC heat capacitance and
  feedback, the junction temperature of two diode currents, `DTEMP` and the
  body diode of p-channel devices.
  [Detail](#self-heating-of-the-vdmos-and-the-diode).
- **Two VBIC noise sources.** Evidence:
  [VBIC compatibility](vbic-compatibility.md).
- **HICUM level 2.** The PNP polarity, one derivative at low current, `ITSS`
  with `FLCOMP` below 2.3, the low temperature limit, the convergence test
  with `FLSH=2`, the third `IC` value, one AC term and four queries.
  Evidence: [HICUM compatibility](hicum2-compatibility.md).
- **`$D_HI` input of a PSpice plain gate or gate array.** 47 leaves it an
  undriven node that reads unknown (`frontend/udevices.c:2562-2567`), so
  `NAND(3) A B $D_HI` gives 1 for A = B = 1; neospice ties it high, as 47's
  compound gates do. Evidence:
  [`d_hi-defect.md`](evidence/mixed-signal/d_hi-defect.md).
  [Detail](#pspice-u-devices).
- **Hybrid calls in `.dc`, `.op`, AC and noise of event circuits.** 47 calls
  only the first hybrid once the stale `CKTtime` exceeds a transient-only
  breakpoint (`xspice/evt/evtcall_hybrids.c:78-85`), so identical instances
  differ; neospice calls every hybrid. [Detail](#event-driven-dc-ac-and-noise).
- **`uic` transient of an event circuit with `.ic`.** 47 loads the devices a
  second time with the load vector in place of the node voltages, so junction
  charges do not start from the `.ic` values; neospice starts them there.
  [Detail](#repeated-uic-load-in-event-circuits).
- **Step label of event results in a resistance sweep.** 47 reads the model's
  `tce` through an instance pointer cast (`dctrcurv.c:328-330`); neospice
  labels the entry with the resistance. [Detail](#event-driven-dc-ac-and-noise).
- **Step label after OPtran.** 47 labels a sweep point whose operating point
  came from OPtran with OPtran's final time (`optran.c:698-700`); neospice
  labels it with the sweep value. [Detail](#event-driven-dc-ac-and-noise).
- **AC and noise of an event circuit whose operating point fails.** 47
  discards the error (`acan.c:122-128`, `noisean.c:175-181`) and computes
  around the unconverged state; neospice stops, as 47 does for `.op` and
  `.dc`. [Detail](#event-driven-dc-ac-and-noise).
- **`real_to_v` ramp with `gain` other than 1.** 47 multiplies only the
  interpolation term by `gain` (`xspice/icm/xtraevt/real_to_v/cfunc.mod:47-48`)
  while the stored values are unscaled. [Detail](#real_to_v-gain).
- **XSPICE `divide`, `mult`, `ilimit`, `multi_input_pwl`, `xfer`, `aswitch` and
  `pswitch`.** Each has a wrong slope, sign or range or an unused value in one
  region or analysis; neospice uses the consistent value.
  [Detail](#xspice-analog-code-models).
- **XSPICE `inductoric`, `lcouple`, `sidiode`, `memristor`, `core` and
  `seegen`.** AC gains with a wrong sign or slope, a `.dc` that divides by
  zero and two memory errors. [Detail](#xspice-part-models).
- **XSPICE `d_cosim` and `d_process`.** Two `d_cosim` instances with the same
  `irreversible` value crash 47, and 47 takes a short read from a program for an
  error. [Detail](#d_process-and-d_cosim).
- **XSPICE `table3d` in AC, and the microstrip formulas of `mlin` and
  `cpmlin`.** An AC gain stored for the wrong input, and five squares written
  without parentheses. [Detail](#xspice-table-and-transmission-line-models).
- **`.options autopartial` with several instances of a code model.** 47 starts
  the integrals of the first instance only. [Detail](#xspice-part-models).
- **Binary raw file under `.options interp`.** 47 writes a stale row for
  every step it does not save (`frontend/outitf.c:1626`), so the file has
  more rows than its `No. Points` header. neospice writes the saved points
  only. [Detail](#transient-output-with-options-interp).
- **Imaginary part of the AC frequency.** 47 writes uninitialized memory
  (`cktacdum.c:26,33`); neospice writes 0.
  [Detail](#raw-plots-of-noise-tf-and-pz).
- **XSPICE `s_xfer`, `delay`, `filesource`, `pwlts`, `square`, `triangle` and
  `oneshot`.** 47 reads memory outside its arrays or keeps the state of an
  earlier analysis. [Detail](#xspice-analog-code-models).
- **TXL and CPL lines.** Time overflow after 2.1 ms, a transient that does not start
  from the operating point, history kept between runs, a wrong resistor
  value and a dropped `LEN`. [Detail](#transmission-lines).
- **PWL with an odd value count.** The segment that ends at the last time
  reads the coefficient past the vector: 47 reads a heap size field there (a
  denormal); neospice reads 0.
  [Detail](#source-waveform-defaults-and-source-stepping).

### Input that 47 rejects and neospice accepts

neospice runs these cards. 47 stops with an error, or, for the switches,
aborts.

- An M card with `off=1`, or with 5 or 6 nodes on a 4-terminal MOS1 model.
- A Q or M card with parentheses in a node token.
- In default mode, a D card with an unlabeled area (`D1 a 0 dm 2`) whose model no
  other card names. 47 removes the model as unused ("could not find a valid
  modelname").
- A bare unknown token after the value of an R, C or L card
  (`R1 a b 1k foo`; 47: "unknown parameter (foo)"). neospice checks only
  `key=value` keywords. Also a C card with its value before its model name.
- A `.model` value that is an unquoted identifier (`version=default`,
  `vth0=foo`) or blank (`r=`).
- An R card with `tc=a,b` in default mode.
- A subcircuit name with `/` and `PARAMS:` on its `.subckt` card
  (`.subckt AB/CD A B PARAMS: r=1k`, `X1 in 0 AB/CD`; 47: "unknown subckt").
  Without `PARAMS` both accept. The corpus fixtures with such names
  (`siemens.lib`, `simid.lib`) fail in both for other reasons.
- A deck that includes itself.
- A P card with `LEN` and its value apart (`len 3`), or with parentheses
  around its nodes. 47 counts its terminals wrong
  (`get_number_terminals`, `frontend/inpcom.c`) and does not find the model.
  Also a CPL model vector in parentheses (`r=(1 0 1)`).
- An HFET1 Z card with `ic=`.
- A PSpice VSWITCH or ISWITCH with only one of `von`/`voff` or `ion`/`ioff`
  (47 aborts with SIGABRT; neospice reads it natively).
- An unused `.model` of level 5 in PSpice mode.
- A D card with an unlabeled area whose model no other card names
  (`D1 a 0 dm 2`, and `D1 a 0 tj dm 2 thermal`). 47 takes the number for the model
  name and drops the model, except in PSpice mode without `thermal`.
- A `.dc` card with an incomplete second sweep (`.dc V1 0 1 .5 V2 0 1`). neospice
  runs the first sweep.
- A PSpice VSWITCH model in the top-level deck under `-D ngbehavior=ps`
  (without `a`): 47 translates PSpice cards only in included files there.

### Input that 47 accepts and neospice refuses

neospice stops with an error. It never runs these with a different meaning.

- The EXTERNAL source waveform, and a parameter named `external` used as a
  source value
  ([detail](#source-waveform-defaults-and-source-stepping)).
- RF ports (`portnum`, `pwr`, `freq` on a V card).
- A B source that uses `hertz` in `.ac`.
- `.ac`, `.noise`, `.pz` and AC gradients of a circuit with a TXL or CPL line
  ([detail](#transmission-lines)).
- TEMPER expressions on LTRA, URC, TXL and CPL models, and an L card with a TEMPER expression
  in PSpice mode.
- A model `VERSION` or `LEVEL` that
  has no neospice device ([detail](#model-version-and-level-selection)).
- The ngbehavior modes `hs`, `lt`, `ki`, `s3`, `eg` and `spe`
  ([detail](#ngbehavior-modes)).
- The LTspice table form `E1 n+ n- nc+ nc- table=(0,0 1,2)`: neospice stops
  with "VCVS 'E1' has invalid gain".
- Raw plots neospice cannot write as 47 does: `.sens`, `.noise` with a
  points-per-summary value and a BSIM4, BSIMSOI, HiSIM, VBIC or XSPICE noise
  source, noise or `.pz` with a `.save` that does not name
  `all`, and the integrated-noise plot of a device whose density comes from
  the adjoint or from correlated sources
  ([detail](#raw-plots-of-noise-tf-and-pz)).
- `.control` blocks: 47 runs the script in batch mode; neospice has no
  control-script interpreter.
- `-D` and `--set` variables other than `ngbehavior`, the `ps_*` options of
  the U-device translator, the XSPICE event variables (`auto_bridge`,
  `auto_bridge_*`, `no_auto_bridge_family`, `digital_delay_type`, `xtrtol`,
  `noisyxspice`), `wnflag`, `notrnoise`, `numdgt` and neospice's own
  `rndprocess` (`cli/main.cpp`).
- The XSPICE models `d_process` and `d_cosim`, which start a program or load a
  library that the netlist names, unless the caller allows them
  ([detail](#d_process-and-d_cosim)).
- `.pz` of a circuit with an XSPICE analog code model. 47 has no pole-zero
  load for code models (`DEVpzLoad` is null, `cmpp/writ_ifs.c`), so it solves
  a matrix without their equations.
- `.pz` of a circuit with event-driven instances: "PZ analysis of a circuit
  with XSPICE event-driven instances is not supported yet". Every other
  analysis runs ([detail](#tf-sens-pz-and-disto-of-circuits-with-xspice-instances)).
- `.sens` of a circuit with event instances and an XSPICE instance that makes
  a branch equation. 47 exits with "Internal Error: node allocation in
  DEVsetup() during sensitivity analysis" (`cktsens.c:495-498`)
  ([detail](#tf-sens-pz-and-disto-of-circuits-with-xspice-instances)).

### Results differ: neospice deviations not yet fixed

- **POLY card with one coefficient** (`G1 out 0 POLY(1) in 0 0.001`).
  neospice uses the coefficient as the constant term. 47 rejects it: its
  `spice2poly` model needs at least two (`xspice/icm/spice2poly/icm_spice2poly/ifspec.ifs:62-68`,
  `xspice/mif/mifmpara.c:154-161`). [Detail](#names-and-nodes-on-device-cards).
- **Names of non-A devices in nested subcircuit calls.** The raw branch-current
  name and the `--dump-stage expand` listing each match 47 only for one
  nesting layout (`i(v.x1.v.x2.v1)` in 47 against `i(v.x1.x2.v1)`).
  [Detail](#names-and-nodes-on-device-cards).
- **Analog OPtran source breakpoints.** 47's OPtran runs the source accept at
  time 0 (`optran.c:449`, `vsrcacct.c:58-63,136-145`); the analog OPtran does
  not, so the transient starts without those breakpoints.
  [Detail](#operating-point-options).
- **TRA and LTRA breakpoints of OPtran's `CKTaccept`** (`traacct.c`,
  `ltraacct.c`) are not added to the transient's table by either OPtran.
- **Source request times after a `.op` whose OPtran ran.** 47 keeps
  `VSRCbreak_time` (`vsrcacct.c:136-145`) for a later `.tran`; neospice
  resets it at the start of each transient.
- **Event trace CKTnoncon of XSPICE analog translations.** The translations
  of `pwl`, `xfer`, the nonlinear sources and the smooth switch add at most 1
  per load to the `analog_call` record, where 47's MIFload adds one per
  limited input (`mifload.c:369`; each analog device adds its own count, for
  example `dioload.c:713-724`). Results are not affected.
- **Scale of an analog DC sweep plot.** 47 labels it by the inner sweep type
  (`dctrcurv.c:183-192`, `outitf.c:954-1041`); neospice writes `v1 sweep` for
  a circuit without event or MIF instances. Values are the same.
  [Detail](#raw-plots-of-noise-tf-and-pz).
- **TEMPER on R, C and L model cards** is re-evaluated before each analysis,
  with the setup derivations recomputed; 47 computes them once at setup.
  [Detail](#native-passive-source-and-switch-cards).
- **`.func` expansion order.** 47 expands `.func` before `inp_meas_current`,
  so an `I()` only inside a `.func` body becomes a branch current; neospice
  expands `.func` later and does not rewrite it.
- **Not implemented:** the inductor branch of `inp_compat` (L lowering), and
  the `enable_noisy_r` variable (set only from a `.control` script).
- **`.disto`** is ignored; neospice has no distortion analysis.
- **PSpice U-device translation** runs only for decks read through
  `NetlistParser::prepare()`, and a deck detected as PSpice without
  `-D ngbehavior=...` is translated as in `ps`. [Detail](#pspice-u-devices).
- **XSPICE options without event instances.** neospice reads
  `xtrtol`, `convlimit`, `convstep` and `convabsstep` and does not apply
  them; 47 applies them to every XSPICE device (`cktsopt.c:210-242`).
  [Detail](#xspice-options-outside-event-circuits).
- **Failed analyses.** The CLI writes no raw file; 47 keeps the partial plot
  (a `.dc` stopped at `maxopalter` keeps its header with `No. Points: 0` and
  the completed rows). [Detail](#failed-analyses).
- **Messages only.** Analog-only circuits print neospice's singular-matrix
  diagnostics, not 47's `niiter.c` warning ([detail](#singular-matrix-warning)).
  neospice does not print MUTtemp's inductive-system check
  (not positive definite, `|k| > 1`, duplicate K) or 47's warning for lines
  that begin with ``=[]?()&%"!:,`` ; for an E/G `FREQ` card whose braced
  first row defeats the keyword scan it stops with a different error than
  47's "Undefined parameter [v]" ([detail](#numparam-functions-and-the-power-operator)).

### Results that are not comparable

- Random functions (`gauss`, `agauss`, `unif`, `aunif`, the random sign of
  default-mode `limit`): neospice draws from its own generator. In PSpice
  mode 47 expands the `limit` macro as text, so a random argument is drawn
  once per use there and once in neospice. In 47 the draws of `gauss` and
  `agauss` also move the generator of the random sources, so a deck that uses
  both gives other TRNOISE and TRRANDOM values than 47.
- `.pz` root sets where 47's Muller search gives up ("Pole-zero iteration
  limit reached"): 47 writes fewer roots; neospice writes every root of the
  generalized eigenproblem.

## Front end

### Input bytes

- **Byte-order mark.** 47 `inp_read` strips a UTF-8 BOM (EF BB BF) from the
  start of every line it reads, in the deck and in every included file;
  neospice does the same (`InputErrorParity.Utf8ByteOrderMark`).
- **UTF-8 check.** 47 checks the deck in `inp_readall` before any other
  preparation (`utf8_syntax_check`, `inpcom.c:9749-9771`, called at
  `:1097`); neospice runs `Utf8SyntaxCheck` (`src/parser/tokenizer.hpp`)
  after include resolution. Every card `inp_read` returns is checked (`+`
  lines joined; `*` comments, the title, `.end` and end-of-line comments left
  out). A malformed or overlong sequence, a surrogate, or U+FFFE/U+FFFF stops
  the run with exit status 1:

  ```
  Error: UTF-8 syntax error in input deck,
      line <first line of the card in its file> at token/word <rest of the card>
      input file <file>

  ERROR: fatal error in ngspice, exit(1)
  ```

  An include file that cannot be read stops the run first, as in `inp_read`.
- **Micro sign.** Latin-1 `B5` or UTF-8 `C2 B5` becomes `u` (`utf8_check`,
  `inpcom.c:9686-9747`), so `10\xB5` is `10u`.
- **Non-printing bytes.** `inp_casefix` (`inpcom.c:3476-3535`; every card but
  `.plot` and `.print`, `inp.c:813-817`) runs on every card after include
  resolution (`casefix_cards`): a byte that is neither printable nor white
  space in the C locale becomes `_` outside quotes, and a card of a single
  such byte becomes a comment. Quoted text is kept, except in `.param` cards,
  `.subckt` cards with `="` and X cards with a quote; the first `file="..."`
  of a `.model` card is never changed.

Tests: `Utf8Check.*`, `InpCasefix.*` (`tests/unit/test_tokenizer.cpp`).

### Letter case

47 `inp_read` (`inpcom.c:1704-1825`) lowercases every physical line, and the
tokenizer does the same. So `A` and `a` are one node, `V1` and `v1` one
instance, and names in subcircuit bodies, X cards, F/H/W controls, K inductor
lists, `.ic`, `.nodeset`, `.save`, `.print` and `.meas` compare in lowercase.
Output vector and measurement names are lowercase. The exceptions are 47's
(ASCII lowercasing only):

- A line that starts with `.lib` or `.inc` keeps its case, so include and
  library file names keep theirs. Its `+` lines are lowercased.
- A `.model` line that names `filesource`, `table2d`, `table3d`, `d_state`,
  `d_source`, `d_process` or `d_cosim` keeps the case of its quoted text when
  it holds exactly one pair of double quotes (`keep_case_of_cider_param`).
- A line that starts with `plot`, `gnuplot` or `hardcopy` keeps the token
  after `title`, `xlabel` or `ylabel`. A line that starts with `print`,
  `eprint`, `eprvcd` or `asciiplot` keeps the text after its first `>`.

Other quoted text is lowercased. The CIDER exceptions do not apply (the
reference build has no CIDER), nor do the `.control` ones (neospice refuses
`.control`). A result lookup by name (`voltage`, `current`, `find_node`,
`node_index`, the Python bindings) tries the exact name, then the lowercase
name, as 47 `findvec` does (`vectors.c:183-201`). A circuit built through the
C++ API keeps the case of its names. Tests: `ParserPsaCompare.*CaseInsensitive*`.

### Comments and continuation lines

The tokenizer reads comments and `+` lines as 47 `inp_read` does, one
physical line at a time, before joining:

- Leading blanks are dropped (`readline`, `inpcom.c:2304-2341`). A line that
  then begins with `*` or `#` is a comment.
- End-of-line comments (`inp_stripcomments_line`, `inpcom.c:3581-3678`): `;`
  anywhere (also inside braces and tokens) and `//` start a comment in every
  mode. Outside ps mode a `$` after a blank, tab or `,` starts one as well; in
  ps mode `$` is ordinary, so `+ $D_HI Y d0_gate io_std` continues its card.
  Quoted text is skipped, and a `;` right after a closing quote is not tested
  (`.param p='2';x` keeps `;x`). The blanks before a comment go with it; a
  line with nothing left is a comment.
- Joining (`inp_stitch_continuation_lines`, `inpcom.c:674-753`): a line that
  begins with `$`, `#` or `*` is skipped and does not end the card before it.
  A line that begins with `;` or one of ``=[]?()&%"!:,`` is a card of its
  own: it takes the `+` lines after it and is then a comment
  (`inp_check_syntax`, `inpcom.c:9063-9091`). 47 warns once for that group;
  neospice does not.

ps mode is the one the rest of the parser uses: forced by
`-D ngbehavior=...`, otherwise taken from the detected dialect. Each card
records its file (`TokenizedLine::source_file`, an index into
`PreparedNetlist::source_files`, one entry per `.include` or `.lib` section in
reading order). Tests: `TokenizerComments.*`, `TokenizerSourceFile.*`.

### .temp card

As in ngspice 47, `.temp` takes an optional `=` and one number or one `{...}` or
`'...'` parameter expression. Other text (`80c`, `80 90`, a parameter name without
braces) gives a warning and 27 C. An undefined parameter is an error.

### Parameter expressions on analysis and .options cards

`{...}` and `'...'` values on analysis cards are evaluated before the card is read,
as numparam does in 47. Each group is one value, also in `{a}{b}` and `{a}, {b}`.
An undefined parameter stops the run. `.ac` and `.noise` round their point count
(2.5 is 3).

An `.options` card (any card that starts with `.opt`) with a `{...}` value follows
`INPdoOpts` (`inpdoopt.c`), as in 47:

- It accepts only the names of the table in `cktsopt.c`. Every other word, also a
  front-end variable such as `interp` or `scale`, stops the run, as do the names
  that 47 lists as not implemented (`acct`, `list`, `node`).
- It is applied before `.temp` and before the `.options` cards without braces,
  whatever the order in the deck. Of two such cards the last value counts.
- A flag is set whatever its value. `noopiter`, `gminsteps` and `srcsteps` have no
  effect, because 47 then sets them from its `optran` defaults (`inp.c:1584`).

Without braces, the last `.options` card that sets a value counts, and on one card
the first of two values. `.temp` wins over every `.options temp`. Blanks around `=`
and double quotes around a value do not count (`reltol = 1e-4`, `reltol="1e-4"`).

Tests: `tests/unit/test_control_card_values.cpp`, `tests/unit/test_shunt_options.cpp`.

### Shunt options, epsmin, ramptime and bypass

- `rshunt` adds `1/rshunt` to the matrix diagonal of every voltage node, also of the
  nodes inside devices and of the port equations of T and O lines, which 47 makes as
  voltage nodes (`cktsetup.c:120-149`). It acts wherever 47 loads the full matrix: in
  `.op`, `.dc`, `.tran`, OPtran, `.tf`, `.sens`, `.ac` and `.noise`. The shunts have no
  noise. In `.pz` they act on the operating point only (`cktpzld.c`). A value of 1e-30
  or less is ignored with 47's warning.
- `cshunt` adds a capacitor `capac<n>shunt` from each node of the cards, subcircuit
  nodes included, to ground (`inppas4.c`). Nodes inside devices and digital nodes get
  none. The raw file has no vector for them. As in 47, only `.options` cards without
  braces count (`eval_opt`, `inp.c:427-490`), and of several the first. 47 keeps the
  value for every later deck of the same session (the front-end variable
  `cshunt_value`); neospice applies it only to the deck with the card.
- `epsmin` is the smallest `IS` of diode and VDMOS models. A diode `IKF`, `IKR` or `IKP`
  below it is disabled. An `IS` with `TEMPER` is not limited, as with `altermod` in 47.
- `ramptime` sets a breakpoint in every transient and ramps the initial conditions of
  the `capacitoric` and `inductoric` code models. It does not ramp V, I and B sources:
  47 compiles that code only with `XSPICE_EXP`, which its build does not define.
- `bypass` other than 0 is ignored with one warning. neospice evaluates every device in
  every iteration, which is 47's default, `bypass=0`.

Tests: `tests/unit/test_shunt_options.cpp`.

### Third node and unlabeled number on a D card

An unlabeled number is the area only directly after the model name;
`D1 a 0 tj dm thermal 2` is refused with 47's "unknown parameter (2)".

In PSpice mode 47 takes the word after two nodes for the model name of a D card
without `thermal` (`get_number_terminals`, `inpcom.c:5283`). With a third node it
misses the name, drops the model unless another card names it, and stops with
"could not find a valid modelname". neospice does the same.

### Single-quoted expressions

47 `inp_change_quotes` (`inpcom.c`, from `inp_fix_for_numparam`) turns each
pair of single quotes on a card into `{` and `}`, after comments are stripped
and lines joined, skipping `.lib` cards and `.control`. So `'expr'` is
`{expr}` in a `.param` value (`.param r='2*3'`), a B expression
(`V='g*v(a)'`), an element value, a model parameter and a waveform argument
(`PULSE(0 2 't1' 'tr' 'tf' 't2 - t1' 10000)`). neospice does the same in
`tokenize()`: a quoted group with spaces is one token, and later steps read
braces. An odd quote leaves a brace open to the end of the card, as in 47.
Tests: `InputErrorParity.QuotedExpressionsAreBraced`,
`InputErrorParity.QuotedSourceArgumentsInSubcircuit`.

### Brace groups in behavioral expressions

A B, E or G expression with several brace groups, such as
`i={icc}*v(out,com)/{vst}`, is read as written: the outer braces are removed
only when the first `{` is closed by the last `}`. A `;` after the brace that
closes a group (`VALUE={...}; * note`) starts a comment, as outside braces.
Both match 47 (`inpcom.c` brace and comment handling before
`inpptree-parser.y`).

### ngbehavior modes

47 reads `ngbehavior` in `set_compat_mode()` (`inpcompat.c`): each of `hs`,
`ps`, `xs`, `lt`, `ki`, `a`, `ll`, `s3`, `eg`, `spe` and `mc` is a substring
of the value; `spe` clears `ps`, `lt`, `ki` and `eg`; `hs` is dropped when
`ps` is named; `mc` clears every flag but `s3`. A value with none of them
(`ng`, `spice3`) is the default mode. `Simulator::set_ngbehavior()`, which the
CLI's `-D ngbehavior=` calls, applies the same rules.

- Implemented: `ps`, `a` (with `ps`), `ll` (47 never reads it) and `mc`. `a`
  or `all` alone does not switch on PSpice compatibility; in 47 `a` matters
  only with `ps` or `lt`.
- `ps` (and 47's `lt`): every card that starts with `.lib` is read as `.inc`
  (`inpcom.c:1460-1470`): the file is the first token after the first word,
  quoted or not, and a section name is ignored. A file that cannot be opened
  stops the run with "Could not find include file". Outside these modes
  `.lib` keeps its section meaning (`resolve_includes`; tests `LibAsInc.*`).
- `xs`: V and I PULSE read the eighth value as a phase in degrees, not a
  pulse count (`vsrcload.c`, `vsrcacct.c`, `isrcload.c`, `isrcacct.c`). A
  positive phase delays the train by `PER - fmod(phase/360, 1) * PER` (a
  multiple of `PER` is no delay), the pulse count limit does not apply, and
  the I source breakpoint shift is `TD - deltat`. Tests: `NgbehaviorModes.Xs*`.
- Refused with an `UnsupportedInputError` naming the value: `hs`, `lt`,
  `ki`, `s3`, `eg` and `spe`. Their effects (HSPICE and LTspice card
  rewrites, KiCad `/gnd` nodes, the spice3 compatibility skip and noise
  formula, EAGLE and Spectre handling) are not ported.
  `NgbehaviorModes.UnimplementedModesAreRefused` checks that 47 accepts each.

### Names and nodes on device cards

Instance and node names are read as 47 reads them:

- The device parsers (`spicelib/parser/inp2*.c`) read the instance name and
  nodes with `INPgetNetTok` (`inpgtok.c`) over the card text, not over
  white-space tokens. It skips `=` `(` `)` `,` before a name, ends the name at
  `=` `,` `)` and gobbles a following `,` or `=`; a `(` inside a name is part
  of it. So `(x)` and `x)` are node `x`, `(0)` is ground, and `net_(analog)`
  is the node `net_(analog`, saved as `v(net_(analog)`. One white-space token
  can hold several fields and a token of separators holds none:
  `V1 a,b 1` is a source from `a` to `b`, `V1 in 0,2` is a 2 V source,
  `R1,x in 1k` is `R1` from `x` to `in`, `R3 b ,,, c 3k` is `R3` from `b` to
  `c`.
- The instance name is the first such field: `V_(a)` names `v_(a`, saved as
  `i(v_(a)`. Controls of linear F and H cards, the W control and the two K
  inductors are read the same way (`INPgetValue`, `inpgval.c`), so
  `F1 c 0 V_(a) 2` is controlled by `v_(a`. Linear E and G control nodes and
  the S and W nodes use `INPgetNetTok` too.
- An E, F, G or H card is a POLY card when its fourth `MIFgettok` field
  (`enhtrans.c` `count_tokens`) is a prefix of `poly` and the card has more
  than 6 (E, G) or 5 (F, H) `MIFgettok` fields, so `E1 out 0 p 0 2` is
  linear. A POLY card is read with `MIFgettok`, where `(` also separates
  names. `inp_poly_2g6_compat` adds `poly(1)` to some linear cards, e.g.
  `E2 e2 0 p(q) 0 1` at the top level, whose control nodes are then `p` and
  `q`.
- POLY coefficients are every `MIFgettok` field after the controls (without
  ` m=<value>`), as `two2three_translate` (`enhtrans.c`) writes them into the
  `spice2poly` model. A field that is not a real number stops the run with
  `MIF-ERROR - model: a$poly$<name> - Bad real value` (`MIFget_real`,
  `mifgetvalue.c:336-348`), e.g. the `FAMILY TTLin ...` line of a Digital
  Logic part, which 47 reads as an F card.
- **Deviation:** a POLY card with a single coefficient runs in neospice with
  it as the constant term. 47's `spice2poly` declares `coef` with
  `Vector_Bounds: [2 -]` (`ifspec.ifs:62-68`); `MIFmParam` prints "Too few
  values for parameter 'coef' of model 'a$poly$<name>': fatal." and returns
  `E_BADPARM` (`mifmpara.c:154-161`), and the run stops with "no such
  parameter on this device or parameter is missing".
- A body X card with fewer node tokens after its name than the subcircuit
  has pins stops with `Line N: Error: too few nodes: <card>` (card in lower
  case), as 47's `translate` (`frontend/subckt.c:1455-1463`; nodes counted
  by `numnodes`, `:1673-1695`, read with `gettok_node`, where `(` `)` `,`
  separate tokens). The `251` multiplexers of the Digital Logic libraries
  stop there: `xmux` passes 14 nodes to `151`, whose `.subckt` card continues
  with the `TTLin`/`TTLout` family pins.
- In a subcircuit body, `translate()` reads nodes with `gettok_node`, so
  `(a)` is the local node `a`, and the name of an ordinary card too, so
  `V_(p) q 1` is the source `v_` from `p` to `q`; an E, F, G or H name is one
  white-space token. An X card keeps each actual node as written (`settrans`
  uses `gettok`), so a body card receiving `net_(analog)` reads
  `net_(analog` and joins the top-level node of that name.
- An XSPICE A card in a body gets 47's expanded name (`doit`,
  `translate_inst_name`, `subckt.c`), shown in the event trace, the `eprint`
  text and raw current names. 47 expands calls of a `.subckt` defined inside
  a body before that body is instantiated, and calls of an outer definition
  after it; each expansion puts `a.<call>.` before the copied names, and an
  X card takes `<call>.` only. So `aand1` in `xcounter` (top-level
  `count10`) in `xsinc` (top-level `sinc1`) is `a.xsinc.xcounter.aand1`; with
  `count10` defined inside `sinc1` it is `a.xsinc.a.xcounter.aand1`; a mixed
  chain groups the same way (`a.x1.x2.x3.a.x4.abr4`).
- **Deviation:** other devices in nested calls. 47 groups their names as for
  A cards. The raw branch-current name (`Device::branch_current_key`) puts
  one `<letter>.` before the whole hierarchy, which is 47's name only when
  every call is of a top-level `.subckt`: with `s2` defined inside `s1`, 47
  writes `i(v.x1.v.x2.v1)` and neospice `i(v.x1.x2.v1)`. The
  `--dump-stage expand` listing puts `<letter>.` before every level, which is
  47's name only when each `.subckt` after the first is defined inside its
  caller: for top-level definitions 47 lists `v.x1.x2.v1` and neospice
  `v.x1.v.x2.v1`. Expansion records 47's groups on each card
  (`TokenizedLine::name_groups`), from which both names can be built.

Model lookup: before the device parsers run, 47 finds each card's model by
white-space tokens (`inp_rem_unused_models`, `get_model_name`, `inpcom.c`)
and comments out every `.model` that no card names that way. When a name or
node token of a model-taking card (D, Q, J, Z, M, S, W, O, U, Y and the
others, and R, C or L with a model) holds zero or several `INPgetNetTok`
fields, the two readings disagree: `D1 c,0 dmod` runs in 47 when another card
names `dmod` and fails ("could not find a valid modelname") when none does.
neospice reads such a card when a card whose name and node tokens hold one
field each names the same model, and refuses it with `UnsupportedInputError`
otherwise. An S or W card whose PSpice VSWITCH or ISWITCH model
`pspice_compat` turns into a code model (`inpcompat.c`) is read in both cases,
because 47 rewrites it with `gettok_node` first.

neospice also refuses an E, F, G or H card with `UnsupportedInputError` when
47's POLY decision and its fourth white-space field after the name and output
nodes disagree, e.g. `E_(1) q 0 in 0 2`: `inp_poly_2g6_compat` adds `poly(1)`
after its third white-space token, and the fourth `MIFgettok` field is `0`, so
47 does not read it as POLY.

### Input errors

**Rule.** Input that the simulated circuit uses must be correct. Otherwise
neospice stops with a parse error that names the card. It never repairs the
input, gives it a default or drops it, so it never simulates a partial
circuit. A defect in library text that the circuit does not use is tolerated.
This is a deliberate difference from 47.

**Reason.** A run that repairs or drops a card describes a circuit the
netlist does not contain, and nothing in the result shows it. So neospice
does not run with an included file missing, a subcircuit cut short by an
early `.ends`, an X card truncated to the port count, undefined parameters
set to 0, `Rser=` ignored on an inductor, or a B source dropped; 47 stops on
all of these too. Vendor libraries hold hundreds of definitions, and a defect
in one does not change a circuit that never instantiates it; 47 still rejects
the whole deck for some such defects, neospice does not.

**What "used" means.** Reachability follows what is instantiated:

- All text of the simulated deck is used.
- A card at the top level of an included file (`.include`, the selected
  `.lib` section, any depth) is used if it can be built. If not, it is
  library text: neospice warns with the card and the error, ignores it and
  continues. Vendor libraries hold such text: prose without a leading `*`
  (`This file contain the following models`, `ohms.`, `subcircuit`),
  ASCII-art pin diagrams (`|  |  |`) and DOS end-of-file bytes, which read as
  T, O, S, B or E cards with missing fields or as unknown device types. The
  rule covers every error found while the card is read and the S, W, O and K
  lookups after all cards are read (unknown model, wrong model type, missing
  inductor or control source). Nodes only the ignored card named are removed
  (an S, W, O or K card ignored at lookup leaves its nodes unconnected; they
  settle at 0 V). A defective real element at the top level of an included
  file is also dropped with a warning; put circuit elements in the deck or a
  subcircuit to get the error.
- A card whose instance name an earlier card has stops the run with
  `Line N: <name>: device already exists, bail out`, as in 47 (`CKTcrtElt`,
  `spicelib/devices/cktcrte.c:30-36`; `E_EXISTS_BAD`,
  `spicelib/parser/sperror.c:32-33`). All device types share one table, case
  is ignored (`R_x` and `R_X` are one name), and expanded names (`x1.r1`) are
  compared too; X cards are not instances. At the top level of an included
  file the second card is library text: neospice warns, ignores it and keeps
  the first; 47 stops there too.
- A library line of binary bytes never reaches this rule: the UTF-8 check
  ([Input bytes](#input-bytes)) stops the run first, as in 47 (KiCad corpus:
  `transil_ST.lib`).
- Exceptions: a card neospice cannot simulate but 47 may build stays fatal
  everywhere, e.g. an XSPICE A card with its model, a PSpice digital
  primitive, and an N card that names a defined `.model`. An N card that
  names no defined `.model` cannot be built by 47 either (`inp2n.c`), so it
  is ignored like other library text. X cards, `.include`/`.lib` failures and `.subckt`/`.ends`
  defects follow the rules below.
- A subcircuit body is used only when a reached X card instantiates it,
  directly or through other subcircuits. Nested definitions follow the same
  rule.
- A `.param` value that cannot be evaluated (undefined name, circular
  definition, a brace inside the formula) is left undefined and is an error
  only when a used card refers to it. A definition that a later `.param` of
  the same name replaces is never evaluated, also inside a body (47
  `inp_sort_params` drops it).
- The scale suffix of a number is part of the number when `.param` order is
  worked out: `u0={1.25u}` does not refer to a parameter `u`
  (`numparam/xpressn.c` fetchnumber). A `.param` may use one defined later in
  the same scope (Sborka.lib `coresat`).
- A parameter can hold a string: `.param tab="0001"`, `x1 a b s table=tab`,
  `.subckt s a b table="0000"`, and joined values such as `both=or{and}`
  (`numparam/xpressn.c` string_expr). `{tab}`, or `tab` after `=`, is replaced
  by the text without its quotes, for example a file name, a `d_lut` table, a
  vector `[1n 2n]` or part of an expression. neospice does this before
  subcircuit expansion. An X card inside a `.subckt` that is itself defined
  inside another body cannot pass a string.
- `.save out` is `.save v(out)`, and `.save v1#branch` is `.save i(v1)`
  (`breakp2.c` copynode).
- X-card assignments can have blanks around `=` (`rint = 7`).
- The values of `.tran`, `.ac`, `.dc`, `.noise`, `.tf`, `.pz`, `.sens` and
  `.temp` can be parameter expressions: `.tran 1u {tt}` or `.tran 1u 'tt'`.
  Tests: `CardValuesCompare.*`.
- A parameter named like a scale suffix (`f`, `p`, `n`, `u`, `m`, `k`, `g`,
  `t`, `meg`, `mil`, `a`) never replaces the suffix of a number. With
  `.param N=1`, `B1 n 0 V={N*1n}` is 1e-9, in B, E/G `VALUE`, `.param`,
  instance values, subcircuit bodies and `.func` bodies with a formal named
  `n`. 47 reads a number and its suffix as one token first (`inp_modify_exp`
  with `INPevaluate`, numparam `fetchnumber`) and replaces a `.func` formal
  only after an operator, a space, `,` or `=` (`search_func_arg`). In B, E
  and G expressions `mil` is 25.4e-6 (`INPevaluate`); in `.param` and
  instance values it is 1e-3.
- A `.param` value ends at white space unless a `(` is open (47
  `inp_split_multi_param_lines`, `inpcom.c:5746`). So
  `ags1=(scale*15.6E-12 + 13.1E-12)` and `d = (2 + 1)*4` are one value each,
  and an open group runs on into `+` lines. Outside a group, `b = 2 + 3` is
  `b=2`.

**Fatal when used:**

| Condition | ngspice 47 |
|---|---|
| `.include`/`.lib` file not found, `.lib` section not found, no file name | `inpcom.c` inp_read: "Could not find include file" |
| `.subckt` without `.ends`, `.ends` without `.subckt` | `inpcom.c` inp_check_syntax: "Mismatch of .subckt ... .ends statements!" |
| X card naming an unknown subcircuit | `subckt.c`: "unknown subckt" |
| X card with too many or too few connections | `subckt.c` translate: "Too many/Too few parameters for subcircuit type" |
| Undefined parameter in `{}`, in an X parameter, in a source value or in a B expression | `numparam/xpressn.c` fetchnumentry: "Undefined parameter [name]" |
| Brace inside a `.param` formula, e.g. `.param b=2*{a}` | `numparam/xpressn.c` formula: "Syntax error: letter [{]" |
| Unknown instance keyword on R, C, L, D or J, e.g. `L1 a b 1u Rser=1` | `parser/inpdpar.c` INPdevParse: "unknown parameter (rser)" |
| Unknown or wrong-level key on an M card, e.g. `delvto=0.2` on a level-1 model or `sa=1u` on MOS1 | `parser/inpdpar.c` INPdevParse: "unknown parameter (delvto)"; every key a level's instance table has (`delvto`, `mulu0`, `delvt0`, `icvds`, ...) is applied |
| M card with seven terminals on a model other than BSIMSOI, B3SOIPD, B3SOIFD or B3SOIDD | `parser/inp2m.c` model_numnodes: "too many nodes connected to instance" |
| Flag keyword given a value, e.g. `tnodeout=1` on a BSIMSOI or B3SOIPD M card | `parser/inpgval.c`: IF_FLAG takes no value, so INPdevParse reads the value as a keyword: "unknown parameter (1)" |
| B expression that does not parse or uses an unknown function | `inpptree.c`: "no such function" |
| B card with a word where an instance parameter value goes, e.g. `m=abc`, or a parameter before `V=`/`I=` | `parser/inpdpar.c` INPdevParse: "unknown parameter (abc)"; `numparam`: "Undefined parameter [v]" |
| `I()` in a B, E/G `value=` or TABLE expression naming no branch after the `inp_meas_current` rewrite, e.g. `max(0,I(R1))` or a top-level `I(x1.r1)` | `asrcset.c`: "unknown controlling source" |
| R card naming `v(`, `i(`, `temper`, `hertz` or `time`, or C card holding `q=`, without a `{...}` equation, e.g. `R1 a 0 1k*v(a)` or `C1 b 0 Q=1e-9` | `inpcom.c` inp_compat: "mal formed resistor instance R", "mal formed capacitor instance C" |
| V, E, H or V= B source with both terminals on one node | `vsrcset.c`, `vcvsset.c`, `ccvsset.c`, `asrcset.c`: "instance v2 is a shorted VSRC" |
| E/G `FREQ {expr}` card whose expression starts with `v(` and ends with `)` but holds more than a node, e.g. `{V(a)+V(b)}`, or a table value that is not a number | `inpcom.c` replace_freq reads `a)+v(b` as the input node; `mif_inp2.c`: "Too many connections -- expecting model name but encountered other tokens" |
| E/G `FREQ {expr} = ( f, a, b, c) ...` card whose first row, braced by `inp_fix_param_values`, has more than three parts | `numparam/xpressn.c` formula: "Syntax error: letter [,]" |
| D or J card naming a model of another type, or of a type the reference build cannot instantiate (CIDER `numd`, `nbjt`, `numos`, `ndev`, any unknown type name) | `inpgmod.c` INPgetMod: "incorrect model type" or "could not find a valid modelname". `inpdomod.c` has no CIDER branch in this build; an unused such model only draws a warning |
| Any other element card that cannot be built (missing fields, wrong model type, K naming a missing inductor) | the device setup or parser |

Cases next to the table:

- An unknown keyword on an R, C or L card whose text holds `.model` is a
  warning in 47 (`inp.c` inp_dodeck, "Model issue on line") and the run goes
  on with the keywords read before the error, as in
  `C1 a 0 1u.MODEL DX D(M=0.5)`.
- An R card whose model token names a defined model of another type, or a C
  or L card that names one before the value, fails with "incorrect model type
  for resistor" or "incorrect model type" (`inp2r.c`, `inp2c.c`, `inp2l.c`).
  With `.model` in the card text that is a warning: no instance is made and
  its nodes exist, so `Rdgd 4 6 10meg.MODEL DGD D(M=0.54)` leaves the
  resistor out. Without `.model` the run stops.
- An `AKO:base` model inside a subcircuit takes its base from the same
  subcircuit first, and from the top level only when the subcircuit defines
  no model of that name (`inpcompat.c` `ako_model`/`find_model`).
- In PSpice mode (`ps`, `psa`) `pspice_compat` rewrites `TC=a,b` on R, L and
  C cards to `tc1=a tc2=b` and cuts the card after the TC values. Otherwise R
  reads `tc=` as `tc1` and `tc=a b` as `tc=a tc2=b` (`inp2r.c`); C and L have
  no `tc` and fail with "unknown parameter (tc)".

**Tolerated when unused.** If no reached X card instantiates a definition,
neospice reads it but does not report its defects: a missing include inside
it, a definition cut short by an extra `.ends`, or a `.subckt` left open at
the end of an included file (it closes at the end of the file, so it cannot
absorb the including text). If the circuit instantiates such a definition,
the run stops with the original defect. Exception: when an early `.ends`
leaves cards outside every definition, they are top-level circuit for every
deck that includes the text, so it is an error for all of them (as in
`Ltc_Old_Big.lib`, where `XLT1797` follows `.ENDS LT1800MD`).

**R card keywords.** The AC resistance is 47's instance parameter `AC=`;
`RAC=` fails with `unknown parameter (rac)` as in 47 (a `.model` card ignores
`RAC`). Keywords 47 accepts but neospice does not implement, such as `bv_max`
on R, are accepted. `noisy` (or `noise`) on a constant R is honoured:
`noisy=0` removes its noise sources, as in `resnoise.c`.

<a id="transmission-lines"></a>
**Transmission lines.** The T card reads 47's TRApTable keywords: `Z0` (or
`ZO`), `TD`, `F`, `NL`, `V1`, `I1`, `V2`, `I2`, `IC=v1,i1,v2,i2`, `REL` and
`ABS`. Another keyword fails with "unknown parameter (x)", an IC with more
than four values or an output-only keyword fails as in 47, and a card without
`Z0` fails with "transmission line z0 must be given". `Z0` has no sign check.
Without `TD` the delay is `NL/F` (defaults `NL=0.25`, `F=1e9`). The O card
reads `V1`, `I1`, `V2`, `I2` and `IC=` as SPICE numbers. The LTRA model reads
the LTRAmPTable keywords; `HALFCONTROL`, `FULLCONTROL`, `CHOPREL` and
`CHOPABS` are not in it and are ignored. `.options trytocompact` makes LTRA
use linear interpolation and compact its history, as `ltrasetup.c` and
`LTRAaccept` do.

**URC lines.** `U1 n1 n2 ncommon model [L=len] [N=lumps]` with a `URC` model.
neospice adds the elements and nodes `URCsetup` creates, in its order and with
its names, so raw files list the nodes `u1#hi1`, `u1#lo1` and so on as in 47.
`N` is rounded, `L` defaults to 0, a bare number after the model is ignored,
and another keyword (`M` included) fails with "unknown parameter (x)". In
PSpice mode the digital `U` cards of a subcircuit are translated first
([PSpice U devices](#pspice-u-devices)); every other `U` card is a URC line.

**TXL lines.** `Y1 n1 gnd n2 gnd model [LEN=len]` with a `TXL` model, which
must give `R`, `L`, `G`, `C` and `LENGTH`. As in 47, `LEN` counts only as the
first field after the model, the two ground nodes are not connected to the
line, and `L` is at least 1e-12. A line with R/L below 5e5 and `G` below 0.01
runs as a lossless line. With R/L from 1.6e9 to 1.6e10 the card is a CPL
device with one line, and above that it becomes three pi
sections of resistors and capacitors. A step longer than the delay of a lossy
line lowers the step limit of the run.
`.ac`, `.noise`, `.pz` and AC gradients stop with an error, because 47 has no
small-signal model for the line: `TXLload` serves as the AC load and stamps
the transient companion model and its source terms (`txlinit.c`), so
an `.ac` without any AC source has a response in 47. `.op`, `.dc`, `.tf` and
`.tran` match 47 except for these defects, which are not copied:

- The time in picoseconds is an `int` (`txlload.c`) and overflows after 2.147 ms.
- The delayed current and the current convolution start at zero, so a line
  that carries a DC current leaves the operating point without any change of
  its sources. neospice starts them from the DC current.
- A pair of conjugate poles is started as two real poles.
- The history survives into the next `.tran` of the deck, and from OPtran
  into the transient.
- Each resistor of the three pi sections gets 3/(R*len) ohms
  (`inp2y.c`); neospice uses R*len/3.

**CPL lines.** `P1 n1 .. nN gnd m1 .. mN gnd model [LEN=len]` with a `CPL`
model couples N lines, 1 to 8. The model gives `R`, `L`, `G` and `C` per unit
length as the upper triangle of a symmetric matrix, row by row, and `LENGTH`.
As in 47, the number of fields before `LEN` or `LENGTH` gives N, the ground
nodes are not connected to the lines, every entry of `R` is at least 1e-4, and
`.op` and `.dc` see only the diagonal of `R`. A vector with fewer than
N(N+1)/2 values and more than 8 lines are errors; 47 leaves its arrays there.
Two lines without any coupling between them have no transfer function: both
simulators stop a `.tran` with "Forbidden combination of model parameters".
`.ac`, `.noise`, `.pz` and AC gradients stop with an error. 47 has no AC load
for the device (`cplinit.c`), so the branch equations are empty: `.ac` ends
with "matrix is singular", `.noise` with a failed assertion.
The time overflow, the current convolution that starts at zero and the
history that survives a run are the same defects as in TXL (`cplload.c`). Two
more are not copied. `CPLdelete` (`cpldelete.c`) frees the node tree and keeps
the pointer, so a second circuit with a CPL device in one process reads freed
memory. `devmodtranslate` (`frontend/subckt.c`) drops `LEN` from a
P card in a subcircuit, so 47 uses the length of the model there.

#### Model VERSION and LEVEL selection

`inpdomod.c` picks the BSIM3, BSIM4 and HiSIM_HV implementation from the
prefix of the model's VERSION text, only when an instance uses the model.

- LEVEL 8 and 49 test the prefixes 3.0, 3.1, 3.2 and then "default" anywhere
  in the text or 3.3 in turn, and the last match wins (`inpdomod.c:271-289`).
  3.0 selects BSIM3v0 and 3.1 BSIM3v1. Their model tables lack `acm`, `xl`,
  `xw`, `litl` and the 3.2 parameters (BSIM3v0 also `version`, `paramchk`
  and the sidewall gate junction parameters), so those are "unrecognized
  parameter" warnings. BSIM3v1 reads `VERSION` as a number.
- A VERSION 47 does not map stops with 47's "Device type BSIM3 (BSIM4,
  HiSIMHV) version X not available in this binary". An unused model card is
  ignored, as in 47.
- LEVEL=54 is LEVEL=14. LEVEL 14 with no VERSION, VERSION "default" or a
  VERSION starting with 4.8 selects BSIM4 (4.8.3); 4.7 selects BSIM4v7, 4.6
  BSIM4v6 (4.6.4) and 4.0 to 4.5 select BSIM4v5 (4.5.0) (`inpdomod.c:297-314`). Each device takes its own DEVices position.
- LEVEL=73 with VERSION 1.1 or 1.2 selects HiSIM_HV 1.x, and "default", 2.0, 2.1 or 2.2 selects HiSIM_HV 2.x (`inpdomod.c`, case 73); the last matching test wins.
  `b4set.c:207` matches "4.8" before the exact 4.8.0 to 4.8.2 texts, so every
  4.8.x runs as 4.8.3, in both.
- `mult_i`, `mult_q` and `mult_fn` do not exist in BSIM4v5, BSIM4v6 and BSIM4v7, so a
  card with VERSION 4.0 to 4.7 rejects them with 47's "unknown parameter".
- PSpice mode (`ps`, `psa`): a `.model` NMOS/PMOS card with LEVEL=6 or 7
  becomes `level=8 version=3.2.4` and LEVEL=8 becomes `level=14
  version=4.5.0` (`inpcompat.c:754-810`); text before the level token is
  dropped, as in 47.

Tests: `InputErrorParity` (VERSION cases,
`Bsim4MultiplierParametersFollowTheSelectedVersion`),
`MosfetParser.Level14NmosCardInstantiatesDevice`, `ParserPsaCompare.MosLevel*`.

#### Tests

`tests/unit/test_input_error_parity.cpp` runs a deck for each fatal class
through the 47 CLI and neospice, asserts that both reject it and that a valid
companion deck gives the same operating point, and checks the tolerated
cases. `InputErrorParity.TopLevelLibraryTextTolerated` puts each kind of
library text at the top level of an included file and of a `.lib` section:
47 rejects the deck and neospice gives 47's operating point for the deck
without the line; both reject the same line in the deck itself and in an
instantiated body. `InputErrorParity.UnsupportedLibraryCardStaysFatal` checks
that a URC card whose model has a TEMPER expression, which 47 builds, stays
fatal at the top level of an included file. An audit of the BOTH_FAIL corpus fixtures (81 error
groups, about 530 reruns) found 47 failing on every sampled deck; no sampled
fixture is one that 47 builds and neospice rejects.

### Parameter values written back into cards

47 numparam writes every evaluated value back into the card with
`double_to_string` (`numparam/xpressn.c`, `"% 23.15e"`), and the device parser
reads it with `INPevaluate`, so the digits decide the last bit: `L={L}` with
`L=12.0nH` reads `1.200000000000000e-08`, which is 1.2e-08, while `1.2e-08`
would give 12 * 1e-9 = 1.2000000000000002e-08. neospice writes the same 16
significant digits for `{...}` groups and parameter names in behavioral
expressions. An X-card assignment enters the instance dictionary as a double
(`nupa_subcktcall`), so neospice binds it as a number instead of writing it
as text at each level. A tolerance compare cannot see this, but OPtran of the
SIOV varistor models (`siov.lib`) runs down to 1e-22 s steps, where the last
bit decides the final state.

- A number on a B card has 11 significant digits (`inp_modify_exp` writes it with
  `%18.10e`), and `v(a,b)` enters the companion current as two terms in the order
  of the compiler: GCC `b` first, Clang `a` first. neospice does the same, so its
  runs equal those of an ngspice from the same kind of compiler bit for bit.
- The B-source derivative of `log10(u)` is 47's `M_LOG10E / u` (`PTF_LOG10`
  in `inpptree.c`, divided by `PTdivide`), not `1 / (u * ln 10)`.
- numparam reads a literal with `fetchnumber` (`xpressn.c`): `sscanf "%lG"`,
  then `parseunit` on the next character (T, G, K, MEG, M, U, N, P, F, A;
  `mil` starts with M and is 1e-3). `INPevaluate` sums decimal digits and
  multiplies by `pow(10, exponent)`, so the two can give adjacent doubles
  (`0.0083472` against `0.008347199999999999`), and `"% 23.15e"` keeps them
  apart. neospice reads literals in `{...}` groups, `.param` values and
  X-card values the numparam way (`parse_numparam_number`).
- numparam `formula` splits a parenthesised group at its first and last
  top-level commas and evaluates each part; without a function name the
  group is its last part: `{(1,2,3)}` is 3, `{(5, 7)}` is 7,
  `{2*(1,2,3)+1}` is 7. Three or more commas leave a comma in the middle part:
  "Syntax error: letter [,]". neospice does the same for `{...}` groups,
  `.param` values and X-card values; model-card TEMPER expressions use the
  B-source grammar and have no such group.

Tests (exact equality with 47):
`ParserPsaCompare.SubstitutedParameterValuesMatchNgspice47Exactly` (a
substituted source value, the SIOV `E_SW` constant, a subcircuit `.param`, a
value passed through two X levels), `Log10DerivativeMatchesNgspice47Exactly`,
`NumparamLiteralsMatchNgspice47Exactly`, `NumparamCommaGroupMatchesNgspice47`.

#### numparam functions and the power operator

A `.param` or `{...}` value uses numparam's function table (`xpressn.c`
`mathfunction()`): `sqr sqrt sin cos exp ln arctan abs pow pwr max min int log
log10 sinh cosh tanh ternary_fcn agauss sgn gauss unif aunif limit ceil floor
asin acos atan asinh acosh atanh tan nint`.

- `ln` and `log` are the natural logarithm, `int` truncates, `nint` rounds
  half to even. Any other name (`pwrs`, `stp`, `if`, `atan2`, `table`, `u`)
  is "Undefined parameter [name]".
- `formula()` reads arguments as `(v, w, u)`: `u` is the last, `v` the first
  of two or three (1 otherwise), `w` the second of three (0 otherwise), and
  `mathfunction(f, v, u)` ignores `w`. So `pwr(3)` is `pow(1, 3)`,
  `sqrt(7, 16)` is 4, `max(3)` is 3, `min(3)` is 1 and `pwr(2, 3, 4)` is
  `pow(fabs(2), 4)`; a fourth argument is "Syntax error: letter [,]" and an
  empty list is an error.
- `pwr(x, a)` is `pow(fabs(x), a)`; `ternary_fcn(c, a, b)` takes `a` when `c`
  is not zero; outside the macros below `limit(nominal, variation)` is
  `nominal +- variation` with the sign of a random draw.

PSpice macros: `pspice_compat()` (`inpcompat.c`) adds `.func limit`, `pwr`,
`pwrs`, `stp`, `if` and `int`, which `inp_expand_macros_in_deck` expands in
`.param` values. They exist with `ps` and `a` (`-D ngbehavior=psa`), and with
`ps` alone only in files read through `.include` or `.lib`. Another argument
count is fatal ("parameter mismatch for function call"). In them `pwr(x, a)`
is `pow(x, a)` (`pwr(-2, 3)` is -8, `pwr(-2, 1.5)` is NaN), `if(a, b, c)` is
`ternary_fcn(a, b, c)`, `limit` clamps with either bound order, `int(x)` is
`sgn(x)*floor(abs(x))`, and `stp(x)` is `u(x)`, which no numparam function
provides ("Undefined parameter [u]"). **Proven 47 defect, not copied:** 47's
`pwrs` macro is `sgn(x) * pow(x, a)` (`inpcompat.c:701`,
`tools/ngspice47_corpus_defects.json`); neospice keeps PSpice's
`sgn(x) * |x|^a`, as for the behavioral-source `pwrs`
(`NumparamFunctionParity.PsaPwrsIsPspiceNotNgspice47`).

Power operator: `^` and `**` are `pow(fabs(x), y)`. With `hs` (and no `ps`) a
negative base gives `pow(x, round(y))`, a zero base 0 and a positive base
`pow(x, y)`. With `lt` a base of at least 0 gives `pow(x, y)`, and a negative
base `pow(x, round(y))` when `y` is within 10 ULPs of an integer, else 0.

A NaN or infinite value (`sqrt(-4)`, `log(0)`, `1/0`, `pow(-2, 1.5)`,
`exp(1000)`) is an error where numparam writes it into a card: "unknown
parameter (-nan)". A parameter that holds one and is unused, or used only in
other parameters, an `.if` condition or an X-card value, is no error.
`NumparamFunctionParity.*` compares every function with negative and
fractional arguments, the macros, the include rule and the power operator
with 47 in each mode.

E/G `FREQ` tables: 47 removes the blanks around `=` (`inp_remove_ws`) and
braces the value after `=` up to the next blank outside parentheses
(`inp_fix_param_values`) before `replace_freq`. So
`{V(a)} = ( 0, 13, 0) ( 150k, 12, 0) ...` becomes
`{V(a)}={( 0, 13, 0)} ( 150k, 12, 0) ...`; numparam reads the first row as 0,
and `cm_xfer` gets 3N-2 values, reports "badly formed table" and leaves its
output at 0. A keyword after `=` (`= MAG (...)`) is braced instead and
`replace_freq` reads it through the braces, so that table stays whole. When
the braced row has no blank in its first three characters (`=(0,13,0)`), the
keyword scan fails and `replace_freq` leaves the card; 47 stops at "Undefined
parameter [v]". neospice reads that card as an ordinary E or G card and also
stops, with a different message.
`ParserPsaCompare.FreqFirstRowBracedAfterEqualsMatchesNgspice47` checks the
KiCad `other.lib` LQ0 inductor and the AC response of four such cards.

### Conditional blocks

`.if(expr)` / `.elseif(expr)` / `.else` / `.endif` follow ngspice 47 numparam.
The condition is the text between the first `(` and the last `)` of the line.
Inside a subcircuit it is evaluated with each instance's parameters during
expansion, and the branches not taken are then removed from the flattened deck,
as `dotifeval`/`recifeval` (`inp.c`) do. A condition is true for every finite
nonzero value (recifeval tests `atoi()` of the substituted number). Nested
blocks are evaluated where they stand. `.param`, `.func` and `.global` lines are
read in every branch, because ngspice consumes them before the conditional pass;
for `.param` the last definition wins. A `.if` without parentheses, an undefined
parameter in a condition, and a control line outside any block are errors, as
in 47. A missing `.endif` prints the 47 mismatch message and leaves the rest of
the deck in the open branch. One difference remains: ngspice 47 also evaluates
brace expressions on top-level lines of a branch not taken, so an undefined
parameter there is fatal. neospice does not evaluate those lines. It also accepts
an undefined parameter on an active top-level line with a warning.
`ParserPsaCompare.TopLevelDotIfMatchesNgspice47`,
`ParserPsaCompare.SubcircuitDotIfPerInstanceMatchesNgspice47` and
`ParserPsaCompare.DotIfErrorsFollowNgspice47` cover these cases.

### Subcircuit parameters

Subcircuit parameters follow ngspice 47 `inp_reorder_params_subckt`,
`inp_sort_params` and `inp_add_params_to_subckt`. Every `.param` card of a
subcircuit body is evaluated when the instance is entered, before any element
of the body, in dependency order. Only the last definition of a name is used;
an earlier one is dropped without being evaluated. The body parameters then
act as header parameters, so an X card can set one by name. A `{` written in
front of the first header parameter name, as in
`.SUBCKT MP58270 1 2 10 {N=1 DCR=.1M IC=0 }`, starts no expression: each
assignment is cut as `inp_fix_subckt` cuts it and named by the identifier
before its `=`, and the lone `}` after the last one is dropped. An X card written
the same way passes its values by name. One difference remains: 47 matches X
values to header names by the raw text before `=` (`{N` is not `N`), and
neospice matches by the identifier. `ParserPsaCompare.SubcktBodyParamsResolveBeforeElementsLikeNgspice47`
and `ParserPsaCompare.BraceLedSubcktParamNamesLikeNgspice47` cover these cases.

### Temperature-dependent parameters

A `.param` whose value names `temper` becomes a function of the simulation
temperature, as ngspice 47 `inp_fix_temper_in_param` makes it one. Each
`.param` or `.func` that uses it on the lines of the same subcircuit body is
converted too, and each use is replaced by the expression. In PSpice
compatibility mode (`ps`, `psa`), `temp` (= `temper`), `vt`
(= `(temper+273.15)*8.6173303e-5`) and `gmin` (= `1e-12`) are predefined at the
top level. `temp` and `vt` are predefined again in every `.subckt`, as 47
`pspice_compat` does. B sources, E/G `value=` expressions and model parameters
then follow the temperature, including a `.dc temp` sweep, also on SW, CSW,
R, C and L model cards (see
[model expressions](model-card-compatibility.md#model-expressions)). A
temperature-dependent R or C value is lowered to a B source network
([detail](#behavioral-resistors-and-capacitors)). A temperature-dependent L value still needs 47's L lowering,
which neospice does not have yet, so `temper` there evaluates to 0 with a
warning. As in 47, a function defined in one scope
is not visible as a parameter in another scope. `ParserPsaCompare.PspicePredefined*`
and `NgspiceCompareTest.TemperParametersBecomeFunctionsOfTemperature` cover
these cases.

### limit, pow and exp in behavioral expressions

3-argument `limit(x, a, b)` follows the ngspice 47 `pspice_compat` macro
`ternary_fcn(a > b, max(min(x, a), b), max(min(x, b), a))` in B sources, E/G
`value=` expressions and `.param` lines, so the bounds may come in either
order. Its derivative keeps the bound gradients and takes the second operand
on a min/max tie, as 47's parse-tree differentiation does. `pow()` follows
47's `PTpower` and `^`/`**` follow `PTpowerH`: a negative base gives
`pow(a, round(b))` for an integer exponent and 0 otherwise, and `pow(0, b)` is
0. Their derivatives follow the `PT_POWER` and `PTF_POW` branches of
`inpptree.c`. In `ps` mode `pwr(x, a)` is the 47 macro `pow(x, a)`; outside it
`pwr` is the signed `PTpwr`. `.param` and `{...}` values use numparam's own
function table (see [numparam functions](#numparam-functions-and-the-power-operator)):
there `pwr` is `pow(fabs(x), y)` outside `ps`, the macro `pow(x, a)` in `psa`,
and `^` is `pow(fabs(x), y)` outside the `lt` and `hs` modes. `ParserPsaCompare.Limit*`, `*Power*` and
`VaristorLimitBoundGradientMatchesNgspice47` cover these cases.

`exp()` in B sources and E/G `value=` expressions follows 47's `PTexp`: an
argument above 227.9559242 gives 1e99 in every mode, and in `ps` mode the
exponential continues linearly as `1202604.284*(u - 13)` above 14. The
derivative is the `PTF_EXP` tree, so in `ps` mode it is the constant
1202604.284 above 14. Constant folding uses the same function. `.param` `exp`
stays numparam's plain `exp`. `ParserPsaCompare.Exp*` and
`NgspiceCompareTest.AsrcExpCapAboveArgumentLimit` cover these cases.

### Current probes of other devices

`I(name)` of a device that is not a V source follows ngspice 47
`inp_meas_current` on every device card before subcircuit expansion. It
becomes `I(v_name)`, the device's first node `n1` becomes `n1_vmeas_<k>`, and
the 0 V source `v_name n1 n1_vmeas_<k> 0` follows the device card, so the
probe is the current into the first terminal of a diode, resistor, G source,
capacitor or any other device. The generated sources and nodes appear in the
results as they do in 47. A linear E or H (no `=` and no `POLY`) keeps its own
branch. The device is looked up on the level of the probe only: the top level,
or the body of the subcircuit that holds the probe. As in 47, a probe written
after a `,` is not converted, and a top-level `I(x1.r1)` names no source. Both
are rejected. `NgspiceCompareTest.CurrentProbe*` and
`InputErrorParity.MissingIncludeInSubcircuitWithCurrentProbe` cover these
cases.

### .nodeset and .ic cards

47 reads `.nodeset` and `.ic` in `INPpas3` (`inppas3.c`), after every device
card, and neospice does the same. Each item is `v` read by `INPgetTok`, the
node by `INPgetNetTok` and the value by `INPevaluate`, so `v(a)=1`,
`v( a ) = 1` and `v(a) 1` are the same item and `v(net_(x))` is the node
`net_(x`.

- A node no card names gets "Nodeset on non-existent node" (or "IC on
  non-existent node"), the rest of its white-space token is skipped, and no
  node is made.
- `.nodeset all=val` sets every voltage node named so far and ends the card.
  Any other item is a syntax error that stops the run.
- `inp_fix_param_values` (`inpcom.c`) braces a value after `=` that is not a
  number, and numparam evaluates it: `v(a)=vinit` takes the parameter
  `vinit`, and `v(a)=v(b)=1` stops the run ("Undefined parameter").
- In a subcircuit body, `translate()` (`subckt.c`) keeps the card and
  translates the text between each `(` and the next `)` as a node: a formal
  becomes its actual node, a global node stays, any other takes the instance
  prefix (`.ic v(q)=0.5` in `X1` sets `x1.q`). A `(` with no `)` stops the
  run. A braced value uses the instance's parameters, so
  `.ic v(tj)=tambient` takes that subcircuit's `tambient`.

### Option scale

`.options scale=value` is a front-end variable that 47 reads while it parses
and sets up devices (`inp.c` `inp_dodeck`, then `cp_getvar("scale")`).
neospice reads it before any card is parsed and multiplies:

- `W` and `L` of a semiconductor resistor (`resparam.c`) and capacitor
  (`capparam.c`); model `DEFW`/`DEFL` are not scaled;
- `W`, `L`, `AD` and `AS` (by `scale` squared where an area), `PD` and `PS`
  of MOS1, MOS2, MOS3, BSIM3, BSIM3v32, BSIM4, BSIM4v5, BSIM4v7, BSIMSOI,
  HiSIM2 and
  HiSIM_HV instances (each `*par.c`);
- the `W`/`L` area and perimeter and the metal and poly area of a level 3
  diode (`diosetup.c`).

The VDMOS parameter code reads `scale` and applies it to nothing; so does
neospice. Words are read as `cp_setparse` reads them: within a card the last
`scale` wins, across cards the first card with one decides, and the number is
parsed as `ft_numparse` does (`1u`; `1mil` is 25.4 u; `1_u` is 1; trailing
letters skipped). A non-number `scale` (bare, `scale=abc`) leaves the factor
at 1. A card with `{` stays in the deck in 47 and reaches `INPdoOpts`, which
has no `scale` option, so a card that names `scale` and contains `{` (or a
quoted expression, rewritten to one) is a `ParseError`, as the 47 run stops.
An `.options` card inside a `.subckt` counts, instantiated or not.

### Binned MOS models

An M card may name `nch` when the deck has models `nch.1`, `nch.2`, ... with
all of `LMIN`, `LMAX`, `WMIN` and `WMAX`. As in 47 (`INP2M`, `INPgetModBin`):

- BSIM3 (LEVEL 8, 49), BSIM4 (14, 54), HiSIM2 (68) and HiSIM_HV (73) models are
  binned. A card with another LEVEL is not a bin.
- `L` and `W` must be on the card. They are multiplied by `scale`, and `W` is
  divided by `NF` when `WNFLAG` on the card is not 0 or, without it, when the
  variable `wnflag` (`.options`, `--set`) is not 0. The default is 0. `M` has
  no effect on the choice.
- Both edges belong to a bin, with a tolerance of 1e-9 m. Where several bins
  hold the device, the last card in the deck wins.
- A model named exactly `nch` wins over the bins, and a subcircuit's own
  model or bins win over those outside it. If the subcircuit's bins do not hold
  the device, the outer models are not tried.
- If no bin holds the device the deck is refused: "could not find a valid
  modelname".

The bin is chosen again for each `.step param` value and each sweep or Monte
Carlo sample. `Circuit::M`, `Circuit::X` and the Python circuit API choose bins
by the same rule; `Circuit::M` takes `W` and `L` in metres, unscaled.

## Devices and sources

### Native passive, source and switch cards

The R, C, L, V, I, S and W cards read the 47 parameter tables, and setup and
temperature processing use 47's presence (`Given`) flags:

- **R:** `RESupdate_conduct` (`restemp.c`). Without a value:
  `(L - 2*SHORT) / (W - 2*NARROW) * RSH` when positive (W and L default to
  the model `DEFW`/`W` and `L`, 10u), else model `R`/`RES`, else 1 mΩ.
  Instance or model `TCE` selects `1.01^(TCE*dT)` over the `TC1`/`TC2`
  polynomial; `dT` uses the model `TNOM` (default `.options tnom`). `AC=`
  gives `m / (AC * factor * SCALE)`. An instance `TEMP` at or below
  -273.15 °C is 0 K and still given.
- **C:** `CAPsetup`, `CAPtemp`. Without a value: model `CAP`, or
  `CJ*(W-NARROW)*(L-SHORT) + CJSW*2*((L-SHORT)+(W-NARROW))` with `W`
  defaulting to `DEFW` (10u) and `L` to 0. `CJ` (`COX`) defaults to
  `DI*eps0/THICK` or `epsSiO2/THICK`; `DEL` sets unset `NARROW` and `SHORT`.
  Model `TNOM` applies.
- **L:** `INDsetup`, `INDtemp`. Without a value: `specInd * NT^2` for an
  instance `NT`, else model `IND`, else `specInd * NT_model^2`, with
  `specInd = MU*mu0*CSECT/LENGTH` (CSECT from `DIA`) times Lundin's factor.
  Model `TNOM` applies.
- **K:** `MUTtemp` sets `M = k*sqrt(|L1*L2|)` from the processed inductances
  (TC1/TC2 at the circuit temperature and `SCALE`, not `M`); any coefficient
  is taken, including `|k| > 1`. The mutual flux `M*i` of the other inductor
  (its `IC=` under UIC at the first time point) is part of each inductor's
  flux, so integration and truncation follow the inductors (`indload.c`,
  `indtrunc.c`). MUTtemp's inductive-system check on stderr (not positive
  definite, `|k| > 1`, duplicate K) is not printed.
- **V and I:** `AC` with no magnitude, or `ACPHASE=` without `ACMAG=`, gives
  magnitude 1, phase 0 unless given (`vsrctemp.c`, `isrctemp.c`); a keyword
  after `AC` is not consumed. I takes `M=`, which multiplies the DC,
  transient and AC values (`isrcload.c`, `isrcacld.c`).
- **S and W:** `ON` and `OFF` set the initial state (the last one wins). A
  model without `ROFF` has the off conductance `CKTgmin`, the `.options gmin`
  value at setup (`swsetup.c`, `cswsetup.c`). A card written `SW` or `CSW` is
  always native and ignores `VON`/`VOFF`. A card written `VSWITCH` or
  `ISWITCH` is translated as in `inpcompat.c`:
  - with `VT`/`VH` (`IT`/`IH`): the native SW (CSW), with `RON=1` and
    `ROFF=1e12` written in when absent; `VON`/`VOFF` on the card are ignored;
  - with both `VON`/`VOFF` (`ION`/`IOFF`): the XSPICE `pswitch` (`aswitch`),
    `r_off = 1e6` when `ROFF` is absent. When `|VON-VOFF| < 1e-12`,
    `cm_pswitch` widens the thresholds to `VON+0.001` and `VOFF-0.001` with
    the same log-cubic transfer; an ISWITCH with `|ION-IOFF| < 1e-12` is an
    open switch (`cm_aswitch` returns without output). A smooth CSW counts as
    an XSPICE A device, so `trtol` is lowered to 1;
  - with only one of `VON`/`VOFF`: read natively (47 fails to find the
    translated model).
- **W with an ISWITCH model with `ION`/`IOFF`** is the instance
  `a<W> %vnam(Vsense) %gd(n+ n-)` that `inpcompat.c` writes, evaluated as
  `cm_aswitch` with `log=TRUE limit=TRUE`: resistance
  `r_on*exp(ln(r_off/r_on)/(ION-IOFF)*(ION-i))`, clamped to `[r_on, r_off]`;
  `r_on` is raised to 1e-3 and `r_off` is not capped. The partials are
  analytic and stamped as MIFload does (the control partial on the control
  source's branch column, not zeroed where the resistance is clamped). Both
  ports are analog inputs with the MIFload input limit (25% of the last
  value, at least 0.1) and the MODEINITJCT/MODEINITTRAN/MODEINITPRED input
  rules. `.ac` differs from 47; see below.
- **S and W state machines:** `SWload` and `CSWload` are translated
  separately; state and control value live in the circuit state ring, so
  state1 is the last accepted point. Zero hysteresis takes the
  non-positive-hysteresis branch: a control exactly at threshold maps the
  previous state, so an OFF switch at the operating point becomes HYST_ON and
  conducts. Inside a positive-hysteresis band SW keeps the latest iterate and
  CSW the last accepted state; in the predictor step with non-positive
  hysteresis SW maps REALLY_ON/OFF to REALLY_OFF/ON and CSW to HYST_OFF/ON.
  `SWtrunc` limits each step from the control-value slope; CSW never does,
  because 47 does not store `CSWctrlvalue`. AC uses the state of the
  `MODEINITSMSIG` load, which copies state1; after a plain operating point
  state1 is still zero, so every native switch has its off conductance in AC
  (a nonzero state, HYST_OFF included, would be on).

**Deviation:** `TEMPER` expressions on these model cards are re-evaluated
before each analysis, and the setup derivations (CJ, NARROW/SHORT from DEL,
the specific inductance) are recomputed with them; 47 computes them once at
setup. Tests: `NativePassive47Test.*` (`tests/unit/test_native_passive47.cpp`).

#### VSWITCH and ISWITCH in AC

Proven 47 defect, not copied. The MIF_AC branches of `cm_pswitch` and
`cm_aswitch` (`xspice/icm/xtradev/pswitch/cfunc.mod:323-331`,
`aswitch/cfunc.mod:188-195`) set `AC_GAIN(out,out) = -1/r` and
`AC_GAIN(out,cntl_in) = -pi_pcntl`, while their DC branches load `+1/r`
(`cm_analog_auto_partial` in pswitch, `PARTIAL(out,out)` in aswitch). MIFload
(`mifload.c`, MIF_VCIS and MIF_ICIS) stamps `ac_gain` and `partial` with the
same sign, as `cm_gain` expects, so 47's `.ac` sees a negative resistor.
pswitch's `pi_pcntl` also omits the chain-rule factor `1/(cntl_on-cntl_off)`.

- VSWITCH: a 1k divider with a fully-on 10 ohm switch gives v(x) = 1.0101 in
  47, not 0.990.
- ISWITCH: a 1k divider at 0.7 mA control (r = 2512 ohm) gives v(x) = -0.705,
  although 47's own `.op` gives dv(x)/dv(in) = +0.285.

neospice stamps the linearization of the DC model at the operating point:
`+1/r` on the port and the control gain `out*d(1/r)/d(ctrl)` from the control
terminals inside the band (zero outside the band or where `r` is clamped). The
control port's `AC_GAIN` is never set (MIFload zeroes it), so it carries no
AC load, as in 47. This equals 47's `.ac` for the equivalent B source. Tests:
`ParserPsaCompare.VswitchAc*IsTheLinearizationNotNgspice47Negation` (in-band,
fully on, fully off, with 47's values pinned),
`ParserPsaCompare.IswitchAcIsTheLinearizationNotNgspice47Negation`.

### B-source instance parameters

B-source instance parameters follow ngspice 47 `asrc.c`: `tc1`, `tc2`,
`temp`, `dtemp`, `m`, `reciproctc` and `reciprocm`. The expression ends at the
first of these names followed by `=` (`inp_modify_exp`, `PTlex`). A later
`v=` or `i=` replaces the expression, and a word that is not a number is read
as the next parameter name, so `m=abc` fails with `unknown parameter (abc)`.
The output is scaled by `1 + tc1*d + tc2*d^2`, with `d` the instance
temperature minus 300.15 K (not TNOM). `reciproctc=1` inverts this factor.
Then it is multiplied by `m`, or divided by `m` when `reciprocm=1`. During
source stepping in the transient operating point the B source is scaled with
the independent sources, as in `asrcload.c`. In `.op` it is not scaled.
`AsrcFactorCompare.*` compares DC, AC and a transient operating point that
needs source stepping with ngspice 47.

### Behavioral resistors and capacitors

Behavioral resistors and capacitors follow ngspice 47 `inp_compat`
(`inpcom.c:6822-6995`), which runs on every card before subcircuit
expansion. An R card whose text after the nodes names `v(`, `i(`, `temper`,
`hertz` or `time` becomes `bR n1 n2 i = v(n1, n2)/({eq}) reciproctc=1
reciprocm=0` with its `tc1`, `tc2` and `m`. With `noisy=1` (or `noise=1`) it
also gets 47's noise network `bR_1`, `rR_2` and `vR_3`. A C card holding `Q=`
is a charge: it becomes `gC n1 n2 C_int1 0 m`, `lC C_int1 0 1` and
`bC 0 C_int1 i = ({eq})`, so `i(lC)` is the charge and `v(C_int1)` its
derivative. A C card whose value names the same words is a capacitance: it
becomes `gC`, `rC`, `cC`, `vcurrmeasC`, `rCpar` and
`bC n1 n2 i = 1e6 * i(vcurrmeasC) * ({eq})` around `C_int1` and `C_int2`.
The generated devices and nodes appear in the results under 47's names. The
equation is the first `{...}` after the nodes. An unbraced value such as
`Q=(...)` gets its braces first (`inp_fix_param_values`), also when it is
written `Q = (...)` with white space around the `=` and inside the value
(`inp_remove_excess_ws` runs first, as in the GS61004B_L1V2 gate charge), and a card with no
`{...}` stops the run (`mal formed resistor instance`). One difference is
deliberate: for the capacitance form with `m` given, 47 prints the G gain
as `"%se9"` of the m text, which reads as `m` instead of `m*1e9` and almost
removes the capacitor. neospice uses `m*1e9`. A top-level B source, written or
generated, takes the top-level `.param` values for every identifier outside a
`v()`/`i()` probe, as `inp_bsource_compat` hands them to numparam.
`BehavioralPassiveCompare.*`, `ParserPsaCompare.ChargeCapacitorGanFet*`,
`ParserPsaCompare.ChargeCapacitorSpacedAssignment*` and
`InputErrorParity.MalformedBehavioralPassives` cover these cases.

### AM voltage and current sources

Both source types accept, as 47's `vsrcload.c`:

```spice
AM(VO VMO [VMA [FM [FC [TD [PHASEM [PHASEC]]]]]])
```

`VO` is the output offset, `VMO` the modulation offset, `VMA` the modulation
amplitude, `FM` and `FC` frequencies in Hz, `TD` the delay in seconds, and the
phases are in degrees. The first two are required. Defaults: `VMA=1`,
`FM=5/TSTOP`, `FC=500/TSTOP`, zero delay and phases. Explicit zero
frequencies stay zero; omitted ones are resolved for each transient,
including repeated runs of the same source. With `u = t - TD` the source is
zero for `u <= 0`, and after the delay:

```text
VO + (VMO + VMA*sin(2*pi*FM*u + PHASEM*pi/180))
     * sin(2*pi*FC*u + PHASEC*pi/180)
```

Values are volts or amperes by source type
([example](../tests/circuits/am_offsets_phases.cir)). An explicit DC value
still governs DC analysis. The C++ `AmParams` fields are `vo`, `vmo`, `vma`,
optional `fm`/`fc`, `td`, `phasem` and `phasec`.

Migration from earlier neospice input: the five-parameter form
`AM(SA OC FM FC TD)` had another order and formula; such a card is read in
the order above, without detection. With explicit nonzero frequencies, convert
`AM(SA OC FM FC TD)` to `AM(0 SA*OC SA FM FC TD)`: `AM(1 0.5 10k 1meg 0)`
becomes `AM(0 0.5 1 10k 1meg 0)`. Compute the products first or use a
parameter expression. For an omitted or zero frequency, give its old
effective value (`1/TSTOP`) explicitly. C++ code that used the `sa`/`oc`
fields or positional aggregates needs the same conversion.

### Source waveform defaults and source stepping

V and I sources evaluate their waveforms as 47 `vsrcload.c` and
`isrcload.c` do:

- SIN `FREQ` and EXP `TD1`, `TAU1`, `TD2`, `TAU2` take their defaults
  (`1/TSTOP`, `TSTEP`, `TD1+TSTEP`) only when omitted or exactly 0; a
  negative value is used as given. Defaults are resolved again for each
  transient, so a second `.tran` uses its own step and stop time.
- PULSE, SIN, EXP, PWL, SFFM and AM need at least two values; fewer is an
  error, as in 47 (`vsrcpar.c`, `isrcpar.c`), e.g. `V1 a 0 PWL(0)`. Under the
  strict-if-used rule of [Input errors](#input-errors), `ustep` of
  `control.lib` is a BOTH_FAIL corpus fixture for this reason.
- A PWL vector is kept as given, odd or even. The corner scan, the end time
  (coefficient `n-2`), the final value (`n-1`) and the `r=` start are read by
  position as in `vsrcload.c`, `vsrcacct.c`, `vsrcpar.c` and the I source
  files. With an odd count the last number is a time in the corner scan and
  the end time is the last value, so `PWL(0 0 1m 1 2m) r=0` never repeats.
  The segment that ends at the last time reads the coefficient past the
  vector as 0; 47 reads a heap size field there, a denormal (**47 defect, not
  copied**). `r=` and `td=` inside the parentheses (`PWL(0 0 1m 1 r=0)`) end
  the vector and are instance parameters, as after the `)`.
- `(` `)` `,` separate tokens on V and I cards (`INPgetTok`, `INPgetUTok`,
  `inpgtok.c`): `DC(0.18)`, `DC (0.18)`, `(0.18)`, `AC(1)` and `AC(1,90)`
  read as `DC 0.18`, `0.18`, `AC 1` and `AC 1 90`. A waveform call keeps its
  own list, and a `{..}` or `'..'` expression is not split. `=` separates too:
  `ac=1 90`, `ac = 1` and `pulse=0 1 1u`. `ac=(1 90)` and `pulse=(0 1)` stop
  the deck, because `inp_fix_param_values` makes one expression of the group,
  and so does a bare name (`ac=mag`; write `ac={mag}`).
- A token that is not a parameter keyword stops the deck with
  `unknown parameter (<token>)` (`INPdevParse`, `inpdpar.c`). A bare number
  is the leading DC value only as the first token after the nodes, so
  `V1 a 0 DC 1 0.5` and `V1 a 0 DC 1 foo` fail. Keywords match exactly:
  `dc`, `acmag`, `acphase`, `ac`, `pulse`, `sin`, `sine`, `exp`, `pwl`,
  `sffm`, `am`, `r`, `td`, `distof1`, `distof2`, `file`; for V also
  `portnum`, `z0`, `pwr`, `freq`, `phase`; for I also `m` and `c` (another
  name for `dc`). A value may follow with or without `=`.
- A real-valued keyword (`dc`, `acmag`, `acphase`, `r`, `td`, `m`, `c`) at
  the end of the card, or followed by a non-number, takes 0 (`INPgetValue`,
  `inpgval.c`, ignores the failed `INPevaluate`) and the token is read as the
  next parameter: `V1 a 0 DC 5 DC` is 0 V and `I1 0 a DC 5 M` has no
  current. Numbers after a waveform's `)` join its vector (`PULSE(0 1) 5`).
  `AC` takes at most two numbers. `distof1`/`distof2`, `z0` and `phase` are
  read and not used.
- `r` is checked against the latest waveform vector of any kind, as
  `VSRC_R`/`ISRC_R` do: a value below -0.5, or a card without a two-value
  vector, gives no repetition; otherwise the value must be below the entry at
  position order-2 and equal an entry at an even position, or the card fails
  (`V1 a 0 SIN(0 1 1k) R=1` fails; `R=0` is accepted and has no effect on
  SIN).
- In ps mode `$` mid-line is ordinary, so `V1 a 0 DC 1 $ c` fails on `$` as
  in 47; outside ps mode a `$` after a blank starts a comment
  ([Comments](#comments-and-continuation-lines)).
- Source stepping (`CKTsrcFact`): in a DC operating point and a DC sweep a
  source with a DC value loads `DC * srcFact`, and a waveform source without
  one loads its time-0 value unscaled. In the transient operating point the
  time-0 waveform value is scaled by `srcFact`. A DC current source is also
  scaled in its default branch, so it loads `DC * srcFact^2` there. Every DC
  solve reads the waveform at time 0.

Refused with an error:

- RF ports: a V card with `portnum`, `pwr` or `freq` is an RFSPICE port in
  47 (`vsrcset.c`, `vsrcload.c`, `vsrctemp.c`: a `z0` resistor and the port
  source; `pwr` and `freq` replace the waveform). `UnsupportedInputError`.
- EXTERNAL: the 47 CLI reads it as an unknown parameter (the shared library
  needs a host callback); neospice refuses it as the CLI does.

Tests: `SinExpSource.*`, `SourceStepping.*`,
`NgspiceCompareTest.NegativeSinFrequencyAndExpDelaysMatchNgspice47`,
`NgspiceCompareTest.SinExpDefaultsFollowEachTransientLikeNgspice47`,
`InputErrorParity.SourceWaveformsNeedTwoValues`,
`InputErrorParity.ExternalSourceIsRejected`.

### Random source waveforms

`TRNOISE(NA TS NALPHA NAMP RTSAM RTSCAPT RTSEMT)` and
`TRRANDOM(TYPE TS TD PARAM1 PARAM2)` on V and I cards give the values, the
breakpoints and the time points of 47 bit for bit. The generators are those of
the pinned build: a combined Tausworthe/LCG generator (`randnumb.c`) and the
Wallace pool of normal variates (`wallace.c`, `WaGauss`).

- **Start values.** 47 seeds everything from its process id with `srand` and
  `rand`, and fills the Wallace pool, the source of white and 1/f noise, only
  then. `.options seed=N` seeds the other generators again but leaves the pool,
  so white and 1/f noise differ from run to run in 47 even with a seed.
  neospice uses N for the process id too, or 1 without a seed, so a deck
  always repeats. To reproduce a given 47 run, set the front-end variable
  `rndprocess` to its process id (`-D rndprocess=1234` or
  `Simulator::define_variable`).
- **`rand`.** neospice computes the `rand` sequence of the GNU C library itself
  on every platform and does not touch the `rand` of the process. A 47 built
  on another C library has other start values and so other noise.
- **Order.** Sources draw at the first load of a new time and at each accepted
  point, current sources before voltage sources, the last card first. A
  TRNOISE with RTSAM also draws when its card is read.
- **Seed card.** The first `.options` card with a valid seed decides.
  `seed=random` takes the present time. A value that is not a positive integer
  is ignored with a warning; a card with braces and a seed is an error.
- **Scope.** The generator belongs to one circuit. Each `Simulator::run`, each
  `.step` point and each sweep or Monte Carlo sample starts it again from the
  seed. Several analyses of one deck continue it, in run order, as in 47. Two
  direct `run_transient` calls continue it as two `tran` commands do. A second
  `.tran` card has the breakpoints of the first point on
  ([detail](#analysis-order-and-state-between-analyses)).
- **Static analyses.** In `.op`, `.dc` and `.ac` a source with a DC value uses
  it; without one TRNOISE is 0 and TRRANDOM is PARAM2. In a transient the DC
  value is added.
- `.options notrnoise` or the variable `notrnoise` silences TRNOISE.

An error, because the 47 run also fails: a breakpoint in the past, for example
`TRRANDOM(1)` without a time step on a V card; no value at all (47 crashes); a
negative TRNOISE time step (47 does not end).

Tests: `RandomSourcesCompare.*`, `RandomSources.*`.

### Pulse arithmetic and first-period endpoint

V and I PULSE follow 47's period subtraction and ramp arithmetic order.
Repetition reduces time by `PER * floor(time/PER)` only when the delayed time
is strictly greater than `PER`, which avoids tiny spurious values from `fmod`
at repeated boundaries. At exactly the first `PER` an overlapping pulse
(width greater than period) is still in the first pulse; the next
representable time starts the next pulse. A 47 CLI probe and regression tests
cover voltage and current sources.

The transient driver requests the next PULSE corner from each accepted source
state before it chooses its restart step, with the shared-library/XSPICE
minimum spacing `10 * delmin`, and resets the source request state for every
analysis. PULSE and PWL corners come only from the source accept step, as in
47 (`get_breakpoints()` still returns nominal corners for other callers, but
the transient driver does not use it). Every request goes through the
CKTsetBreak table, so of two corners closer than CKTminBreak the earlier is
kept, whichever is requested first.

With this, the strict long-RC and RLC benchmark comparisons pass against 47
with their original inputs and thresholds: the long RC output matches
exactly, and the RLC worst normalized error is about 7.48e-12.

### B3SOI terminals and body models

`B3SOIPD` (LEVEL=57), `B3SOIFD` (LEVEL=55) and `B3SOIDD` (LEVEL=56) take
`M d g s e [n5 [n6 [n7]]] model`. `inp2m.c` binds the terminals by position to the
fields after `GENinstance`, and `b3soi*def.h` declares them in the order
`dNode gNode sNode eNode bNodeExt tempNodeExt pNodeExt`, not the order of
`B3SOI*names` ("Backgate", "", "Body", "Temp"). So the fifth node is the body
(`bNodeExt`), the sixth the temperature node (`tempNodeExt`) and the seventh
the body contact (`pNodeExt`). neospice binds them the same way. What each
device then does with them (`b3soi*set.c`):

| Device | Terminals | Result |
|---|---|---|
| B3SOIPD | four, five or six | `pNodeExt` is -1, so the body floats and the fifth and sixth node stay unconnected; the sixth is the temperature node when `shmod` = 1 and `rth0` is not 0 |
| B3SOIPD | seven | body contact at the seventh node; with `rbody` = `rbsh` = 0 the body is that node (ideal tie), otherwise an internal body node; `tnodeout` and `shmod` = 1 use the sixth node as temperature node |
| B3SOIFD, B3SOIDD | four | floating body (FD has no internal body node, DD has one) |
| B3SOIFD, B3SOIDD | five or more | body tie at the fifth node: ideal with `rbody` = `rbsh` = 0, otherwise an internal body node |

An unconnected terminal still creates its node. With `shmod` = 1 and a nonzero
`rth0` the temperature node is internal (FD, DD) or the sixth node (PD, when it
is given).

B3SOIFD has no body resistor current (`Ibp` is 0 in `b3soifdld.c`). A nonideal
body tie (`rbody` or `rbsh` above 0) leaves its internal body node without a
conductance: 47 reports a singular matrix and ends with "YOU TURKEY! gNode is
NaN" (`controlled_exit`), and neospice fails the operating point. For
B3SOIDD with `rbsh` > 0 the operating point of 47 can take millions of
iterations and end at a point that depends on where they stop; neospice
matches it only to the convergence tolerance there.

B3SOIFD and B3SOIDD have no `tnodeout` flag and no `frbody`, `nbc`, `nseg`,
`pdbcp`, `psbcp`, `agbcp`, `aebcp` or `vbsusr` instance parameters: 47 rejects
them with "unknown parameter". B3SOI instances take no `temp`, `dtemp` or
`delvto` either.

### MOS6

`LEVEL=6` NMOS and PMOS cards run the `mos6` device (`DEVices` slot 40, between
Mos3 and Mos9), the Sakurai-Newton n-th power law of 47 `spicelib/devices/mos6`.
Operating point, DC sweep, transient (Meyer gate and junction capacitances,
`M`, `IC`, `UIC`, `OFF`), temperature, `DEFW` and `DEFL` match 47 bit for bit
on the tested decks.

47's `mos6init.c` sets `DEVacLoad` and `DEVnoise` to NULL, so MOS6 has no AC
and no noise model, and neospice adds none. In `.ac` and `.noise` the device
contributes nothing to the matrix and the circuit around it solves as if the
device were absent. The consequence is the same in both programs: a MOS6
instance with `RD`, `RS` or `RSH` has internal drain and source nodes that no
element connects in AC, so 47 stops `.ac` with "matrix is singular" and
neospice stops with a singular matrix error. 47's `.noise` of such a deck
aborts on an assertion in `spSolveTransposed`; neospice stops with the singular
matrix error. In PSpice mode (`ps`, `psa`) a `LEVEL=6` NMOS or PMOS card is
rewritten to BSIM3v32 before the model is created, so it never selects MOS6
([detail](#model-version-and-level-selection)).

Model parameters of other levels (`KP`, `THETA`, `XJ`, `NLEV`, `KF`, `AF`) are
not MOS6 parameters; they give 47's "unrecognized parameter - ignored"
warning and are ignored in both. `LAMBDA` seeds `LAMBDA0` only when `LAMBDA0`
is absent. `mos6ask.c` multiplies every per-instance quantity by `M`, unlike
`mos1ask.c`. 47's `@m[cgd]` adds CGSO instead of CGDO (see the proven defects
above); neospice's `cgd` query adds CGDO. Tests:
`tests/devices/mos6/test_mos6_compare.cpp`.

### Self-heating of the VDMOS and the diode

The flag `thermal` with `Rthjc` (VDMOS) or `RTH0` (diode) adds the junction
temperature to the unknowns. The third node of a D card is `tj` when the next
token names a model. `tj` of a diode is the rise above the device temperature;
`tj` and `tcase` of a VDMOS are temperatures in degrees Celsius.

Operating points, DC sweeps and transients of n-channel devices and of diodes
without `NS` and `ISR` agree with ngspice 47 to rounding (most are bit-identical).
47 has these defects, which neospice does not copy:

- **Diode AC and noise, heat capacitance.** `dioacld.c` stamps `CTH0` with the
  value of the junction capacitor current, so 47's `v(tj)` does not fall with the
  frequency. The same diode with `CTH0=0` and an external capacitor at `tj` gives
  the right result in 47, and neospice matches it to 1e-9.
- **Diode AC, `.tf`: temperature derivatives.** 47 uses the derivatives of the
  Newton matrix, which leave out the knee currents and `TLEV=2` and mix the
  sidewall branch (`RSW`) with the bottom junction. neospice uses the derivatives
  of the DC equations. They match finite differences of 47's own DC solutions.
- **Diode sidewall current with `NS` and recombination current with `ISR`.**
  `dioload.c` keeps their thermal voltages at the device temperature. With `tj`
  held at a rise of 60, 47 differs from its own isothermal result with `DTEMP=60`
  by up to 55%; neospice matches the isothermal result.
- **VDMOS AC, noise and `.tf`.** `vdmosacld.c` stamps the thermal feedback with
  the wrong sign, so 47's AC at a frequency near zero differs from the slope of
  its own DC solution, and `.tf` uses the approximate Newton matrix. neospice's AC
  and `.tf` equal that slope. With `tj` held by a source the feedback does not
  act and both agree.
- **VDMOS `DTEMP`.** `vdmosload.c` tests only `TEMP` for the ambient temperature
  of the network, so `DTEMP` has no effect with `thermal`. In neospice `DTEMP=40`
  equals `TEMP` 40 degrees higher.
- **VDMOS p-channel body diode.** `vdmosload.c` stamps the thermal terms of the
  body diode without the polarity. The solution is right when the iteration
  converges, but a p-channel device whose body diode heats it does not converge
  in 47. neospice gives 47's result for the n-channel mirror image. The iterations
  of p-channel devices therefore differ from 47, and their solutions agree within
  the Newton tolerance.

neospice keeps these approximations of 47, which also exist without `thermal`:
the VDMOS output conductance leaves out the drain voltage in the quasi-saturation
resistance and has the wrong sign for `LAMBDA` in reverse mode (1e-4 of an AC
gain in the tests), and the change of the charges with the temperature is not in
the AC matrix.

Tests: `tests/devices/self_heating/test_self_heating_compare.cpp`.

### BSIM1

`LEVEL=4` NMOS and PMOS cards run the `bsim1` device (`DEVices` slot 3), the
Berkeley short-channel IGFET model of 47 `spicelib/devices/bsim1`. The 47 deck
`tests/bsim1/test.cir`, operating point, DC sweep (reverse mode, nested and
`TEMP` sweeps), AC, transient (0/100 and 40/60 charge partition, Gear, UIC),
`M`, `OFF`, `VDS`/`VGS`/`VBS`, model-card instance defaults and `.options scale`
match 47 on the tested decks (DC and transient bit for bit, AC to about
1e-16). `b1pzld.c` is the AC load with `s` in place of `jw`, so `.pz` uses the
AC stamp; one deck gave poles within 1e-13 of 47 (no committed test). `b1temp.c` reads no temperature, so
`.temp`, `TNOM` and `TEMP` change nothing in either program. `DEFW` and `DEFL`
are not read (`b1set.c` defaults W and L to 5 um).

`XPART` is a flag (`IF_FLAG`): 47 sets it when the name is present, whatever
value follows, so `XPART=0` selects the same 0/100 channel charge partition as
`XPART=1`. The `IC=` vector is declared `IF_VECTOR`, a type `INPgetValue`
cannot read, so 47 stops an element line with `IC=` ("parameter value out of
range or the wrong type") and neospice does the same; `VDS=`, `VGS=` and
`VBS=` are separate parameters. A zero or negative effective length or width
(`L - DL*1e-6`, `W - DW*1e-6`) stops the run in `b1temp.c`. The instance table
lists input parameters only, so `@m1[gm]` does not exist; `w`, `as`, `ad`,
`ps`, `pd`, `nrs` and `nrd` scale by `M`, and `vds`, `vgs` and `vbs` return the
initial conditions. In PSpice mode (`ps`, `psa`) LEVEL=4 is kept and LEVEL=5
stops with 47's EKV message.

`b1noi.c` has a proven defect. `bsim1def.h` defines `B1gm` as `B1states+ 7`
and `B1cd` as `B1states+ 4`; the noise routine writes
`fabs(inst->B1gm * inst->B1m)` and `(double)inst->B1cd`, which expand to
`fabs(inst->B1states+ 7 * inst->B1m)` and the state index plus 4. The channel
noise `4kT * 2/3 * gm * m` and the flicker current of 47 therefore follow the
number of states before the device, not its currents: the same deck with one
more BSIM1 device ahead of the measured one gives another spectrum. neospice
uses the state values gm and cd. The tests compare neospice with a 47 CLI built
from the unmodified source with those two reads changed to
`ckt->CKTstate0[inst->B1gm]` and `ckt->CKTstate0[inst->B1cd]`; the two agree to
1e-9 and the stock CLI shows the dependence on the state offset. Not ported:
the distortion routines (`b1disto.c`, `b1dset.c`; neospice has no `.disto`) and
`b1mask.c` (no model query). Tests: `tests/devices/bsim1/test_bsim1_compare.cpp`.

### BSIM2

`LEVEL=5` NMOS and PMOS cards run the `bsim2` device (`DEVices` slot 4), the
Berkeley short-channel IGFET model 2 of 47 `spicelib/devices/bsim2`. The 47
deck `tests/bsim2/test.cir`, operating point, DC sweep (reverse mode, nested
and `TEMP` sweeps), AC, transient (Gear, UIC), `M`, `OFF`, `VDS`/`VGS`/`VBS`,
shared and distinct sizes (the size-dependent parameters of `b2temp.c`),
model-card instance defaults and `.options scale` match 47 on the tested decks
(DC and transient bit for bit, AC to about 1e-16). `b2pzld.c` is the AC load
with `s` in place of `jw`, so `.pz` uses the AC stamp (no BSIM2 `.pz` test). The temperature is the
`TEMP` parameter of the model card (`B2Vtm = 8.625e-5 * (TEMP + 273)` in
`b2temp.c`); `.temp`, `TNOM` and the circuit temperature change nothing in
either program. `DEFW` and `DEFL` are not read (`b2set.c` defaults W and L to
5 um). The `ic` vector, the effective length and width checks, the instance
table and the PSpice mode behave as for [BSIM1](#bsim1).

`XPART` is a real parameter (`b2.c`) that `b2mpar.c` reads through the integer
member of the value union (`value->iValue != 0`), so 47 sets the flag from the
low word of the double. The flag is 0 or 1 and nothing in `b2eval.c` tells the
two apart (its other cases need values above 1 or below 0, which the
conversion never produces), so every `XPART` gives the same circuit.

`b2noi.c` is `b1noi.c` under another prefix and has the same defect:
`bsim2def.h` defines `B2gm` as `B2states+ 7` and `B2cd` as `B2states+ 4`, and
the noise routine uses them as values. neospice uses the state values gm and
cd, and the tests compare it with a 47 CLI whose `b2noi.c` reads
`ckt->CKTstate0[inst->B2gm]` and `ckt->CKTstate0[inst->B2cd]`. 47 gives
BSIM2 no distortion routine (`DEVdisto` is NULL). Not ported: `b2mask.c` (no
model query). Tests: `tests/devices/bsim2/test_bsim2_compare.cpp`.

### MESA

A Z card whose NMF or PMF model has `LEVEL` 2, 3 or 4 is the MESA model
(`inpdomod.c`), selected in `devices/hfet_common.cpp` as 47 does; `LEVEL` 0 and
1 stay MES, 5 and 6 HFET1 and HFET2. Level 2 is the Ytterdal/Shur/Fjeldly
model of `mesa1`, level 3 adds the second doping layer (`DU`, `NDU`, `TH`,
`NDELTA`) and level 4 uses `EPSI` and `NMAX`.

- **Instance table.** Only `L`, `W`, `M`, `ICVDS`, `ICVGS`, `TD`, `TS`, `DTEMP`
  and `OFF` are instance parameters. 47 rejects `IC=`, `TEMP=`, `AREA=` and an
  unlabeled leading value (`INP2Z` hands it to `AREA`) on a MESA element line;
  neospice stops with a parse error for each.
- **Temperatures.** `TD` and `TS` are in degrees Celsius. When they are not
  given, `MESAsetup` sets them to `CKTtemp + DTEMP` at setup time, so a
  `.dc temp` sweep moves the model but not the instance temperatures, while
  `.temp` and `.options temp` before the run do. The model parameter `TF`
  defaults to the setup temperature in the same way.
- **Polarity.** MESA supports N type only. A PMF model, or an NHFET/PHFET card
  of `LEVEL` 2 to 4, is reported ("Only nmf model type supported, set to nmf")
  and runs as NMF.
- **Internal nodes.** `RD`/`RS` (drain and source), `RG` (gate), `RI` and `RF`
  (the two gate-channel nodes) create the internal nodes `MESAsetup` creates,
  in its order; `RDI`, `RSI` and the temperature coefficients `RTC1`, `RTC2`
  scale from the drain or source temperature as `mesatemp.c` does.
- **AC.** With `DELFO` set the output conductance moves from `LAMBDA` to
  `LAMBDAHF` around `FLO` (`mesaacl.c`), so the matrix depends on frequency;
  neospice rebuilds it at each frequency, like HFET1 with `KAPPA`.
- **No noise.** 47 registers no noise routine for MESA; the device adds no
  source to a `.noise` analysis, in either program.
- **Defect, not copied.** `MESAload` declares `inverse` at function scope
  (`mesaload.c:90`) and sets it to TRUE when VDS < 0
  (`mesaload.c:309-312`), but nothing sets it back to FALSE. The load covers
  every MESA instance of the circuit in one call, so once an instance has
  VDS < 0 in an iteration, each instance loaded after it in that call is
  evaluated reversed: it gets VGD in place of VGS and the signs of its
  current and capacitances flipped. The result depends on the instance order
  and on the Newton path. Two instances in a deck whose depletion load loads
  first (`tests/mesa/mesa.cir`, `mesa14.cir`) differ from neospice by up to
  1e-13 relative in node voltages and 3e-10 relative in the gate current
  (3e-17 A), because the load briefly sees VDS < 0 in early iterations. With
  the defective path replicated, neospice reproduces both decks bit for bit.
  neospice loads each instance on its own, so each starts forward. The tests
  compare the same circuits in an order or topology where no instance loaded
  earlier has VDS < 0 (`Mesa.NgspiceTestDecks`, `Mesa.SharedModelSeveralInstances`).
- **Query.** `@z1[w]` multiplies `W` by `M`, as `mesaask.c` does, and the
  current, conductance and charge queries scale by `M`. The charges
  (`qgs`, `cqgs`, `qgd`, `cqgd`) come from the small-signal load; 47 runs it
  after `.op` (`dcop.c:87`), so there they hold the capacitances, while after a
  neospice `.op` they are 0. After `.ac` both agree.

47's `tests/mesa` decks `mesa11`, `mesa13`, `mesa15`, `mesa21` and `mesgout`
(its LEVEL 1 MES model) agree with neospice; `mesa` and `mesa14` agree up to
the defect above. `mesa12.cir` and `mesa-12.cir` never finish in 47 (the
transient operating point loops for more than 100 s); neospice reports that the
operating point does not converge. Tests:
`tests/devices/mesa/test_mesa_compare.cpp`.

### SOI3

An M card whose model has `LEVEL=60` is the SOI3 (STAG) model of Southampton
University and DERA (`inpdomod.c`, case 60). The model type is `nsoi` or `psoi`;
any other type name (`nmos`, `pmos`) is an unrecognized parameter, as in 47, and
leaves the N type. The terminals are, in order, drain, front gate, source, back
gate, body and thermal node (`SOI3names`). 47 leaves a terminal the line does not
give at -1 and aborts in the sparse matrix (`spGetElement`), so neospice refuses a
card with fewer than six terminals; seven are "too many nodes" as for any
non-BSIMSOI model.

- **Thermal network.** `SOI3setup` takes RT and CT from the instance or from the
  model (`KOX`, `RTA`, `CTA`) and counts the nonzero values of `RT`, `RT1`..`RT4`
  for the number of thermal time constants (one to five). With `RT=0` there is no
  thermal network: a zero-voltage source holds the thermal node at 0 V and its
  branch current is the `m1#branch` vector, published here as `i(m1)` (also in
  `.dc`, `.ac` and `.tran`). The branch is a current variable, so Newton compares
  it with ABSTOL and gmin does not reach it, as for a `CKTmkCur` node of 47.
- **L and W.** `SOI3setup` computes the thermal area from `L` and `W` before
  `SOI3temp` replaces missing ones with `.options defl` and `defw`. An instance
  without `L`, `W` and `RT` therefore has an infinite thermal resistance in both
  programs, the thermal node floats and the equation has more than one root: the
  deck of `tests/devices/soi3` with neither gives a junction rise of 581 K in 47
  and 557 K here. With `RT` given the defaults agree
  (`Soi3.DefaultGeometry`).
- **AC.** `SOI3acLoad` stamps the coupling of the zero-voltage source as 1 in the
  real matrix and as `j` in the imaginary one; neospice runs the translated
  routine unchanged, and the node voltages do not depend on it.
- **Noise.** Thermal noise of the drain and source resistances and the channel
  noise use the circuit temperature plus the self-heating rise; flicker noise
  follows `NLEV`.
- **Queries.** After `.op`, `@m1[capbd]` and `@m1[capbs]` hold the junction
  capacitances in 47, which runs a small-signal load there (`dcop.c:87`); after
  a neospice `.op` they are 0. Every other query matches.
- **Transient.** Fourteen of the 28 model/instance combinations of the test deck
  stop with "Timestep too small" in 47 and in neospice at the same time point to
  five digits; the other transients agree to 1e-12 relative or better.
- **AC rounding.** Model C of the test deck (`TNOM=30`, `VSAT`, `SIGMA`, ...)
  differs from 47 by up to 1.4e-12 relative in `.ac`, the rounding of the
  complex solve; the test allows 1e-10 there and 1e-12 elsewhere.

Tests: `tests/devices/soi3/test_soi3_compare.cpp`.

### MES geometry

MES cards treat `AREA` and `M` independently, as 47 does: `AREA` scales each
instance and `M` counts parallel copies, so `AREA=2.5 M=3` and
`M=3 AREA=2.5` are the same device. The DC/transient, AC and noise equations
apply the multiplier, and the registry builder accepts both parameters. The
`area` and `m` queries both return the effective area `AREA*M` (7.5 in the
example), as direct queries to 47 do. HFET keeps its own multiplier
semantics.

Migration from earlier neospice input, which read the two as aliases (last
one wins): put that last value in `AREA` and set `M=1`, so `AREA=2.5 M=3`
becomes `AREA=3 M=1` and `M=3 AREA=2.5` becomes `AREA=2.5 M=1`.

The nine MES noise fixtures pass against 47, and regression tests compare a
multiplied instance with explicit parallel devices for DC, AC, transient and
intrinsic noise ([checkpoint 19](evidence/joss/2026-09-10-validation-19.json)).

## Analyses

### Analysis order and state between analyses

All analysis cards of a deck run as one 47 job (`CKTdoJob`,
`cktdojob.c:177-205`), and `Simulator::run` runs them in the same order: by
analysis type as `analInfo[]` lists them (`analysis.c:36`): AC, DC sweep,
`.op`, transient, `.pz`, `.tf`, noise, `.sens` (`.disto` is ignored). Within
one type the last card runs first, because `CKTnewAnal` puts each new job at
the head of the list (`cktnewan.c:33-35`). Deck order has no effect.

The raw file has one plot per analysis, in run order, as 47 writes each plot
when its analysis runs. The DC sweep plot is `DC transfer characteristic`.
`SimulationResult::analysis` holds the analysis that ran last and
`earlier_analyses` the others in run order. `.meas` uses the last analysis,
like `ci_last_an` (`outitf.c:215`, `runcoms.c:380`); `.print`, `.plot` and
`.four` use the newest result of their type.

State carried from one analysis to the next within a run:

- **Diagonal gmin** (CKTdiagGmin), as described under `gshunt` in
  [Operating-point options](#operating-point-options).
- **Start vector.** Each operating point starts from the vector the previous
  analysis left (CKTrhsOld); the first starts from zeros. `CKTic` zeros only
  CKTrhs (`cktic.c:22-24`) and then sets `.nodeset` and `.ic` for every
  analysis type except `.tf`. Each analysis leaves:
  - `.op` and `.tf`: the operating point;
  - DC sweep: its last point;
  - transient: its last accepted point;
  - AC and noise: the real part of the last frequency's solution (for noise
    the unit-input solution, because `NIacIter` swaps it into CKTrhsOld,
    `niaciter.c:108`);
  - `.pz`: zeros (`CKTpzSetup` calls `NIreinit`, `cktpzset.c:153`).

  A `uic` transient starts from zeros plus the `.nodeset` and `.ic` values.
  Each analysis computes its own operating point; `.ac` after `.op` does not
  reuse it (`acan.c:134`). The perturbed solves of `.sens` (a neospice
  finite-difference method) each start from the vector of the `.sens`
  operating point. The start vector matters when a device reads it in the
  first Newton iteration, such as a B source (`asrcload.c:78`); a bistable
  circuit then reaches the state the previous analysis left.
- **MODEUIC.** A `uic` transient leaves MODEUIC set for the operating points
  of later analyses (`traninit.c:37`, `pzan.c:41`, `tfanal.c:45`,
  `noisean.c:201`, `cktsens.c:175`); a later transient without `uic` clears
  it. JFET2 and HFET2 skip their convergence test in MODEINITFIX under
  MODEUIC (`jfet2load.c:276`, `hfet2load.c:273`).

Each run (each `Simulator::run` or `run_*` call) starts again with a zero
start vector and without MODEUIC.

**Second `.tran` in one deck (proven 47 defect, not copied).**
`VSRCbreak_time` is set to -1 only in `VSRCsetup` (`vsrcset.c:34`), once per
job. DCtran's restart block (`dctran.c:116-197`) resets CKTtime and the
breakpoint table but not `VSRCbreak_time`, and `ISRCbreak_time` is never
reset. V source PULSE, PWL, TRNOISE and TRRANDOM
(`vsrcacct.c:99,176,250,316`) and I source PWL (`isrcacct.c:187`) schedule a
corner only once CKTtime reaches that stale value, so a second transient
misses the corners before the time the first one left. A PULSE with corners
at 1, 2 and 3 us run as `.tran 20u 200u` after `.tran 1u 100u` gives 63
points where the card alone gives 73. neospice starts every transient with
fresh source breakpoints, so each gives the result of its card alone.

`tests/unit/test_analysis_order_compare.cpp` checks the run order, the plot
sequence, the carried state and the second-`.tran` case against 47.

#### Raw plots of noise, `.tf` and `.pz`

The CLI and `write_raw` write these plots as 47 does in batch mode
(`-b -r`), with 47's vector names, types and order:

- **Noise** (`noisean.c`, `cktnoise.c`): `Noise Spectral Density Curves`
  with `frequency` (`grid=3` for DEC and OCT), `onoise_spectrum` and
  `inoise_spectrum`, densities as square roots (`voltage-density`;
  `inoise_spectrum` is `current-density` for an I input). A sweep between
  two different frequencies adds `Integrated Noise` with `v(onoise_total)`
  and `v(inoise_total)` (`i(inoise_total)` for an I input), one point, no
  scale vector; a one-step LIN sweep or equal start and stop has only the
  first plot. 47 integrates each generator of each device separately with
  `Nintegrate` (`ninteg.c`), using the gain at the current frequency for the
  input noise; neospice does the same per noise source, and refuses the
  integrated plot when a device forms its density from the adjoint or from
  correlated sources. VBIC noise follows the defect exclusions in
  [VBIC compatibility](vbic-compatibility.md), so a VBIC noise plot differs
  from 47's.
  A points-per-summary value N adds the generators of each device, in 47's
  device order, before the totals: `onoise_q1_rc` ... `onoise_q1` in the
  spectra, `v(onoise_total_q1_rc)` and `v(inoise_total_q1_rc)` ... in the
  integrated plot. The spectra then hold every N-th point only
  (`noisean.c` prtSummary). Tests: `AnalysisRawCompare.NoiseSummaryOfEveryGenerator`.
- **`.tf`** (`tfanal.c`): `Transfer Function` with `v(Transfer_function)`,
  `v(<input source>#Input_impedance)` and, for a voltage output,
  `v(output_impedance_at_V(<nodes>))` or, for a current output,
  `v(<output source>#Output_impedance)`; one point, no scale vector.
- **`.pz`** (`pzan.c`, `cktpzset.c`): `Pole-Zero Analysis`, complex vectors
  `v(pole(n))` then `v(zero(n))`; a root with an imaginary part is followed
  by its conjugate. The roots are the finite generalized eigenvalues of
  `G + sC`: for the poles of a voltage input, bordered by the input nodes (47
  finds the roots of Vi/Ii); for the poles of a current input, the plain
  matrix; for the zeros, bordered by the input and output nodes (Vo/Ii). A V
  source with an AC keyword is open in this matrix and a DC source a short
  (`vsrcpzld.c`). Roots are in ascending real part, a conjugate pair after
  its first member. 47's Muller search ends with a root that has a small
  error and sometimes stops ("Warning: Pole-zero iteration limit reached;
  giving up"), writing fewer roots than the circuit has; neospice writes all
  of them.
- **`.options keepopinfo`**: AC, noise and `.pz` first write the operating
  point as a real one-point plot without a scale vector: `AC Operating Point`
  (`acan.c:155-166`), `NOISE Operating Point` (`noisean.c:221-234`) or
  `Distortion Operating Point` (`pzan.c:53-65`). It holds the vectors of the
  `.op` plot of the same circuit, selected by `.save` as the analysis's own
  are. The values are CKTrhsOld after the operating point and the
  `MODEINITSMSIG` load (`cktdump.c:37-41`): for an event circuit the event
  operating point; under `noopac` on a linear deck, where no operating point
  runs, the vector the previous analysis left (zeros for the first). The
  run's `.op` plot is written as well.
- **AC frequency, imaginary part** (proven 47 defect, not copied): 47's is
  uninitialized memory, because `CKTacDump` sets only the real member
  (`cktacdum.c:26,33`) and `OUTpData` writes a complex value
  (`outitf.c:684-686`); it is usually 0, and a varying tiny value after a
  keepopinfo plot. neospice writes 0.
- **Analog DC sweep scale (deviation):** 47 names it by the inner sweep type
  (`dctrcurv.c:183-192`) and labels it as `outitf.c` `guess_type` does
  (`:954-1041`): `v(v-sweep) voltage`, `i(i-sweep) current`,
  `temp-sweep temp-sweep`, `res-sweep res-sweep`. neospice writes the source
  name with type `sweep` (`v1 sweep`) for a circuit without event instances
  or XSPICE MIF devices; circuits with them (the ngspice vector list,
  `uses_ngspice_vectors`) get 47's label. Values are the same.

Refused with `UnsupportedInputError` before the file is created, because
neospice cannot write the plot as 47 does: `.sens` (47 writes one vector for
every instance and model parameter of every device, `sgen.c`), `.noise` with
a points-per-summary value when a BSIM4, BSIMSOI, HiSIM, VBIC or XSPICE device
makes noise,
and noise or `.pz` with a `.save` that does not name `all` (`beginPlot` keeps
only saved vectors; `.save all` keeps every one). `.pz` of an event circuit
is refused when it runs
([detail](#tf-sens-pz-and-disto-of-circuits-with-xspice-instances)).

Also refused before the operating point, as in 47: a `.noise` input source
without an AC value (`noisean.c`), and a `.pz` card with a shorted input or
output, a transfer function of 1 or -1, or a transmission line in the circuit
(`PZinit`). The `.noise` output is `V(out)` or `V(out,ref)`, as `dot_noise`
reads it; with a reference node the gain is `v(out) - v(ref)` and the adjoint
system is driven with +1 at `out` and -1 at `ref`, as `NInzIter` does.

### Operating-point options

`.options` sets the CKTop policy as in 47 (`cktsopt.c`, `cktop.c`):

- `noopiter` (bare or `=1`) skips the first Newton iteration and goes to gmin
  stepping.
- `noopac` (bare or `=1`) skips the operating point of AC and noise when the
  deck is linear (`cktdojob.c:109`: `CKTnoopac = noopac && CKTisLinear`). The
  deck is linear (`inp.c` `cktislinear`) when every card after expansion
  starts with r, l, c, i, v, e, g, f, h or k (or is a comment or dot card).
  Any other deck runs CKTop. Without `noopac` a failed operating point is an
  error of the analysis; there is no zero-operating-point substitute.
- `gminsteps` is 1 by default: dynamic gmin, then true gmin. Bare `dyngmin`
  keeps dynamic gmin only. A value above 1 selects spice3 gmin stepping with
  that many steps; 0 or less skips gmin stepping.
- `srcsteps` is 1 by default: Gillespie source stepping. A value above 1
  selects spice3 source stepping in that many equal steps; 0 or less skips
  it.
- `gminfactor` (default 10) is the gmin step factor.
- `gshunt` sets the diagonal conductance the stepping methods leave behind
  (CKTdiagGmin, added to every diagonal at each factorization). It is 0 when
  the circuit is created and changes only where a CKTop stage sets it:
  dynamic gmin and spice3 gmin stepping leave `gshunt` on success or failure;
  Gillespie source stepping leaves `gmin` once its zero-source point has
  converged (`gshunt` when it has not). A direct Newton operating point,
  spice3 source stepping and OPtran leave it unchanged, so `gshunt` has no
  effect on a deck that converges directly. Nothing resets it between
  analyses or runs: a later analysis, including a `uic` transient, starts
  from the diagonal earlier ones left. Gillespie source stepping starts its
  zero-source gmin steps from `gshunt` when positive. True gmin stepping
  leaves the device `gmin` at `max(gmin, gshunt)` for the rest of the run;
  each run starts again from the deck value, as CKTdoJob does. Because the
  analyses run in 47's order, each starts from the diagonal 47 gives it.
- Integer options round a real value with `floor(x + 0.5)`, as `if_option`
  does.

**After the 47 sequence.** When every stage of 47's sequence has failed, where
47 reports that the operating point could not be simulated, neospice tries its
own aids: gain stepping, pseudo-transient continuation, an OPtran retry, a
guess from the node classification, variable-gain homotopy and Newton with
matrix equilibration. They never run while a 47 stage can still succeed, so a
circuit that 47 solves takes the 47 path. They start from the solution, device
states, solver matrix and integrator coefficients saved before OPtran
(`OptranPsaCompare.AidsAfterAFailedOptranStartFromTheStateBeforeIt`). A point
that only an aid finds is not a 47 result. On a few macromodels, such as
LTC1541, whether 47 converges depends on rounding and on the order of the
deck's lines.

**OPtran.** It runs by default with a 100 ns step to 10 us, as after 47's
`optran 1 1 1 100n 10u 0`. The `optran` command lives in `.control`, which
neospice refuses, so the API sets its state through `SimOptions` (`optran`,
`optran_step`, `optran_final`); the ramp time is not supported. As in 47, a
failed OPtran step is divided by 8 down to CKTdelmin, which is 0 except in
the transient operating point (1e-11 times the `.tran` maximum step), and
every OPtran step evaluates source waveforms, B-source `time` and T-line
delays at time 0, because OPtran never advances CKTtime. The OPtran of
circuits with XSPICE instances follows 47 in full. The analog OPtran
(`transient_operating_point`) takes the same steps. Two deviations remain:

- **Source breakpoints.** 47's OPtran calls `CKTaccept` at CKTtime 0
  (`optran.c:449`), and VSRCaccept and ISRCaccept add their breakpoints and
  next-request times to the transient's table, with TR and TF taken from the
  OPtran step (`vsrcacct.c:58-63,136-145`). The analog OPtran does not run
  the source accept, so a transient whose operating point needs it starts
  without those breakpoints. The event OPtran runs it.
- In neither OPtran are the TRA and LTRA breakpoints of `CKTaccept`
  (`traacct.c`, `ltraacct.c`) added to the transient's table, and after a
  `.op` whose OPtran ran neospice resets the sources' next-request times at
  the start of each transient, where 47 keeps `VSRCbreak_time`
  (`vsrcacct.c:136-145`).

### Transient output with `.options interp`

`.options interp` makes 47 save the transient on the `tstep` grid
(`InterpFileAdd`, `frontend/outitf.c:1497-1643`): a step past the next grid
time saves that time with linearly interpolated values, the first and last
points are saved as they are, and other steps are not saved
(`run->pointCount--`, `outitf.c:1539-1544`).

**Binary raw file (proven 47 defect, not copied).** 47 writes each row from a
buffer that `fileAddRealValue` fills (`outitf.c:1080-1086`) and
`fileEndPoint` writes (`outitf.c:1103-1110`). `InterpFileAdd` calls
`fileEndPoint` for every step (`outitf.c:1626`), also one it does not save,
so the previous row is written again; `fileEnd` then writes the number of
saved points into the header (`outitf.c:1116-1122`). The deck

```
* .options interp: binary raw of ngspice 47
.options interp
v1 a 0 pulse(0 1 0 1n 1n 0.5u 1u)
r1 a b 1k
c1 b 0 1n
.tran 0.5u 2u
.end
```

run as `ngspice -n -b in.cir -r bin.raw` gives `No. Points: 5` (and
`No. of Data Rows : 5` on stdout), but the file holds 105 rows of 4 values:
time 0 (29 rows), 5e-07 (25), 1e-06 (25), 1.5e-06 (25) and 2e-06 (1). A
reader that takes the header's 5 rows gets five rows at time 0. The first row
of each run of equal times holds the saved point. neospice writes the saved
points only: here the same 5 rows, bit for bit, with a matching header. The
derived example `tran/examples/delta-sigma-1_tran.cir` drops the
`.options interp` of its original for this reason.

### AC frequency grids

- DEC AC sweep over less than one decade: neospice uses the fixed ratio
  `exp(log(10)/points_per_decade)`. A sweep from 1 to 3 Hz at ten points per
  decade gives about `1, 1.25893, 1.58489, 1.99526, 2.51189` Hz; the points
  are not redistributed to force a 3 Hz endpoint. Equal start and stop, and
  very narrow ranges, give one point.
- DEC AC sweep over at least one decade: 47's rule,
  `floor(log10(stop/start)*points_per_decade)` intervals over the range.
- Noise DEC always uses the fixed ratio. Incremental arithmetic and the
  reference's endpoint tolerance apply.
- AC LIN with one or two requested points gives one point; noise LIN with two
  gives two.

These are checked against reference vectors. Source provenance and checks are
in [checkpoint 18](evidence/joss/2026-09-10-validation-18.json); later
corpus runs are linked from [progress](joss-progress.md).

### Input-referred noise at very small or zero gain

Noise analysis follows 47's `N_MINGAIN` rule:
`input_PSD = output_PSD * (1 / max(abs(gain)^2, 1e-20))`. This bound is part
of the reference's analysis semantics, not an accuracy tolerance or a claim
about useful amplifier gain. Output noise is unchanged. Regression tests check
an analytically solvable divider driven by an ideal controlled source at zero
gain and below, at and above the bound. The larger paired RC and diode-RC
noise cases still fail for other reasons.

## Mixed-signal

### PSpice U devices

Under PSpice compatibility neospice runs 47's U-device translator
(`u_instances`, `inpcompat.c:455-632`, ported in `src/parser/udevices/`) as
the first step after tokenization (`src/parser/udevice_stage.hpp`); 47 runs it
inside `pspice_compat`.

- `ngbehavior=psa`: once over the whole deck. `ngbehavior=ps`: over each file
  read through `.include` (or `.lib`, which `ps` reads as `.inc`) with the
  files it includes, which are therefore processed twice, as in 47; the
  top-level deck is not processed.
- A subcircuit of only U, X, comment and timing `.model` cards becomes XSPICE
  A cards. An X-only subcircuit is regenerated without its `optional:`
  section, so a deck with an `optional:` header runs as in 47. Untranslated
  subcircuits keep their cards and reach the usual diagnostics when used.
- The translator reads typed variables. `--set name=value`
  (`Simulator::set_command`) is a `.spiceinit` `set` line: a number is a
  number. `-D name=value` (`Simulator::define_variable`) is a string, so
  `-D ps_global_tmodels=1` has no effect, as in 47. With `ps_udevice_exit`
  set, a U syntax error ends the run with 47's
  `ERROR: fatal error in ngspice, exit(1)` and that exit status.
- Messages go where 47 prints them: `WARNING`, `NOTE` and `TRANS_OUT` to
  stdout, `ERROR` to stderr.
- `--dump-stage translate` prints the translated subcircuits in 47's
  `TRANS_OUT` form (before the `$D_HI` correction below); `--dump-stage
  expand` prints the expanded cards in the `listing expand` layout;
  `autobridge` is not available. `tools/compare_front_end.py` compares the
  translate dump with the 47 text goldens of the digital reference set
  (`tools/front_end_text.py` states the normalization).
- A translated A card whose timing model 47 cannot find stops with 47's
  "unable to find definition of model".

**`$D_HI` on plain gates (proven 47 defect, not copied).** 47 copies a
`$D_HI` input of a plain gate or gate array literally
(`frontend/udevices.c:2562-2567`), as an undriven event node that reads
unknown, while its compound gates use a high helper
(`udevices.c:2389-2440`). neospice connects plain-gate `$D_HI` inputs to the
`hilo_drive___1` helper after translation
(`src/parser/udevices_dhi_correction.hpp`). `$D_LO` is kept as 47 writes it.
Evidence: [`d_hi-defect.md`](evidence/mixed-signal/d_hi-defect.md).

Limitations:

- Only decks read through `NetlistParser::prepare()` are translated. Text
  loaded with `load_definitions()` or `Circuit::include` skips the stage, so a
  U-device subcircuit loaded that way stays untranslated.
- A deck that neospice detects as PSpice by itself, without
  `-D ngbehavior=...`, is translated as in `ps`, never as in `psa`.
- With `ps_ports_and_pins` bit 2 set (a `TRANS_OUT` listing),
  `--dump-stage translate` prints each `TRANS_OUT` line twice: as the
  translator's message and as the dump.

### Event-driven `.dc`, AC and noise

The decks are in `tests/circuits/mixed_signal/analyses/defects/`. The proof
of each item (47 source lines, reference output, gdb probes of the reference
CLI) is in [the defect evidence](evidence/mixed-signal/phase6-defects/README.md).
Items 1 to 4 are proven 47 defects that neospice does not copy.

1. **Hybrid calls outside transient.** `EVTcall_hybrids` stops after the
   first hybrid whose call leaves `g_mif_info.breakpoint.current < CKTtime`
   (`xspice/evt/evtcall_hybrids.c:78-85`), a test for a rejected time step.
   Only transient and OPtran set `breakpoint.current` (0.0 before the first
   transient), and outside transient `CKTtime` holds the previous sweep value
   until the next job starts (`dctrcurv.c:370-378`, `cktdojob.c:134-137`). So
   in 47 a `.dc` over positive values calls only the first hybrid from its
   third point on (`hybrid_trunc_pos`: of two identical `adc_bridge`
   instances on one node, one switches at 0.5 V and the other stays `0s`),
   while the same sweep over negative values calls all of them
   (`hybrid_trunc_neg`). A `.op` or `.noise` after a `.dc` in the same deck
   starts at the last sweep value and calls only the first hybrid too
   (`hybrid_trunc_dc_op`, `hybrid_trunc_dc_noise`). The same decks run after
   a `tran 1n 2n` in the same 47 process call every hybrid. neospice calls
   every hybrid outside transient and keeps the test inside transient.
2. **Step label of a resistance sweep.** 47 reads the label as
   `((RESinstance*)(job->TRCVvElt[0]->GENmodPtr))->RESresist`
   (`dctrcurv.c:328-330`), a model read as an instance, which lands on the
   model's `tce` (`rsweep_label_tce`: every entry labelled 0.125). neospice
   labels each entry with the instance's resistance, the value 47 assigns to
   `CKTtime` (`dctrcurv.c:375-376`).
3. **Step label after OPtran.** When `EVTop` at a sweep point reaches OPtran,
   OPtran leaves its time in `evt_step` (`optran.c:698-700`) and 47 saves
   the entry with it (`dctrcurv.c:344,361`; `optran_label`: entries at 0 V
   and 0.5 V both labelled 1e-05). neospice labels every DC entry with the
   sweep value of its point.
4. **AC and noise whose event operating point fails.** 47 overwrites the
   error of the first `EVTop` with the `CKTload` result
   (`acan.c:122-128,148-149`, `noisean.c:175-181,217-218`), so `ac_op_fail`
   and `noise_op_fail` write their plots from the unconverged state and exit
   0, while the analog branch of the same statement, the `hertz` loop, `.op`
   (`op_fail`) and `.dc` stop. neospice stops with
   `AC operating point failed -` (stdout) or
   `Error: NOISE operating point failed -` (stderr).
5. **`d_source` with a table file without data rows** (`dsource_depth0`). At
   time 0, 47 reads `all_timepoints[0]` of a zero-length table before it
   tests the depth (`xspice/icm/digital/d_source/cfunc.mod:1087-1088`). The
   value cannot change the result: the depth test fails, and the model posts
   `Uu` and queues no event. neospice tests the depth first and gives the
   same result.

#### real_to_v gain

Proven 47 defect, not copied. The XSPICE `real_to_v` model multiplies only the
interpolation term of its ramp by `gain`
(`xspice/icm/xtraevt/real_to_v/cfunc.mod:47-48`), while the stored values are
unscaled and the other branches output `value * gain`. Every accepted step
restarts the ramp, so once the steps are shorter than `transition_time` a
constant input of 1.0 with `gain=2` gives 1.0 instead of 2.0, and `gain=0`
gives the input. neospice multiplies the whole ramp value by `gain`; with
`gain=1` the result is 47's bit for bit. Evidence:
[the defect evidence](evidence/mixed-signal/phase6-defects/README.md), item 6.

#### Repeated uic load in event circuits

Proven 47 defect, not copied. Under `uic`, `NIiter` swaps `CKTrhs` and
`CKTrhsOld`, loads the devices once and returns (`maths/ni/niiter.c:41-47`).
The swap puts the `.ic` voltages that `CKTic` wrote into `CKTrhsOld`, which the
load reads. `EVTop` calls `NIiter` again whenever a hybrid output changes
(`xspice/evt/evtop.c:147-150`), and that second swap puts the load vector of
the first pass there instead. A junction then takes its initial charge from
currents read as voltages. With `.ic v(d)=2.5` on a diode and a 1 pF capacitor
beside a `dac_bridge`, 47 starts `v(d)` at 1.40 V. The same circuit starts at
2.49997 V in 47 with `.options noopalter` (one pass) and with the bridge
replaced by a voltage source, and in neospice in all three forms.

The two `pll` examples of the ngspice tree start this way. With `noopalter`
neospice matches 47 bit for bit on both
(`tests/circuits/mixed_signal/tran/examples/*-noopalter_tran.cir`). Test:
`EventTransient.UicStartsJunctionsFromTheInitialConditions`.

### XSPICE analog code models

An `A` card of an analog code model runs the translated model through 47's
MIF loads: the same calls, states, truncation error and convergence test. Every
vector and time point of the tests equals 47's, with the trapezoidal rule and
with Gear.

Proven 47 defects, not copied (`xspice/icm/analog/<model>/cfunc.mod`). The
tests are `XspiceAnalogFunctions`, `XspiceAnalogState`, `XspiceAnalogTables`,
`XspiceAnalogSwitches` and `XspiceAnalogSources`.

- **`divide`, negative denominator inside the smoothing domain** (169-171).
  47 smooths with the slopes of the positive side (0 below the limit, 1 above
  it), so the quotient jumps at both ends of the domain. neospice mirrors the
  positive side, which equals 47.
- **`mult`, AC with an input that is zero at the operating point** (172). The AC
  branch divides 0 by 0, and 47 writes NaN. neospice uses the product of the
  other inputs.
- **`ilimit`, `i_source_range` other than `i_sink_range`** (301). 47 bounds the
  sourcing region with `i_source_range` and smooths it with `i_sink_range`.
  With ranges of 2 mA and 0.1 mA and a limit of 10 mA the output falls from
  8 mA to -1 mA. neospice smooths with `i_source_range`; with equal ranges the
  results are 47's.
- **`ilimit`, `r_out_source` other than `r_out_sink`** (216-223). The derivatives of
  `(veq-vout)/r_out` use `veq` and `vout` alone. An `.op` with 0.5 V, 20 ohm
  and a 1k load then gives 0.5 V in 47, which does not satisfy Kirchhoff's
  current law; its own `.dc` gives 0.4902 V, as neospice does in both.
- **`ilimit`, AC with one null power port** (406, 433). 47 writes a gain through the null
  connection and ends with a segmentation fault. neospice runs.
- **`multi_input_pwl`, `nand` and `nor`** (182-192). The slope of the reversed table is
  set to 0 and never computed, so the output is a staircase. neospice
  interpolates: the result equals 47's `and` or `or` with the `y` values in
  reverse order.
- **`xfer`, frequency unit of a Touchstone file** (67-82). 47 finds the unit
  and never uses it, so every file is read in Hz. neospice scales the
  frequencies. The same data written in Hz gives 47's result.
- **`xfer`, option line of a Touchstone file** (69-89). 47 skips the character
  after every word, so it reads the format of `# Hz RI R 50` as `I`. When the
  last word ends the line, 47 goes past its end into uninitialized memory. neospice
  splits the line at white space. Both agree on `# Hz S RI R 50` with a space at
  the end.
- **`aswitch` and `pswitch` in AC** (`icm/xtradev`). As for the PSpice
  [switches](#vswitch-and-iswitch-in-ac), neospice stamps the linearization of
  the DC model. That includes the `r_cntl_in` of `pswitch`, which 47 leaves
  out in AC. The results equal 47's for B sources of the same law.

The source models have these:

| Model | 47 | neospice |
| --- | --- | --- |
| `s_xfer` with one denominator coefficient | Reads a null pointer and crashes | A gain of `gain * num/den` |
| `s_xfer` with fewer `int_ic` values than integrators | Reads past the array | Ends the run with a message |
| `delay` after `.op`, `.dc`, `.ac` or OPtran | Keeps the buffer and TSTEP of that analysis; TSTEP is 0 after the first three and 47 crashes | Sets the delay line up for the transient |
| `delay` with more steps than `buffer_size` | Reads in front of the buffer | Ends the run with a message |
| `filesource` after the last row | Reads uninitialized memory | The output is 0 |
| `filesource` row with too few values | Reads a null pointer and crashes | Ends the run with the file name and line |
| `pwlts` with `y_array` shorter than `x_array` | Reads past the array | Ends the run with a message |
| `square`, `triangle`, `oneshot`, `delay` and `filesource` in a second `.tran` | Start with the phase, clock, samples or row the first one left | Each `.tran` gives the result of its card alone |

`filesource` looks for a relative file name as 47 does, in the directory of the
deck, then in `NGSPICE_INPUT_DIR`, then in the working directory, like the
digital source models.

Copied from 47, because no consistent value follows from the source:

- `climit` and `ilimit` take the derivative with respect to a limit from
  `cm_smooth_discontinuity` over half of the smoothing range, so the AC gain
  from a limit input is approximate inside it.
- `multi_input_pwl` and `astate` set no AC gain; their AC output is zero.
- `astate` with `astate_no` 2 or 3 gives zero until that many time points
  exist.

### XSPICE table and transmission-line models

`table2d`, `table3d`, `mlin`, `tline`, `cpline`, `cpmlin`, `msopen` and
`spice2poly` run as MIF devices with 47's calls. Tests:
`XspiceTable`, `XspiceTlines`, `XspiceSpice2poly`. The decks of
`examples/xspice/table` and `examples/xspice/transmission_lines` (with their
`.control` blocks replaced by the plain analyses) give 47's results bit for
bit.

Proven 47 defects, not copied (`xspice/icm/table/table3D/cfunc.mod`,
`xspice/tlines/msline_common.c`):

- **`table3d` in AC** (`table3D/cfunc.mod:428`). The third AC gain is
  assigned to `iny`, a copy of the line above, so 47 loses the y gain and the
  z input has none. neospice stores the z gain for `inz`. The test compares
  with 47 on decks in which the ac source and the table axes are exchanged.
- **Squares without parentheses** (`tline_common.h`: `sqr(x)` is `(x*x)`).
  For a sum or difference as argument the expansion is another expression.
  `sqr (er - 1)` is `er - 1*er - 1`, which is -1; `sqr (1 + 2 * log10 (1 +
  W / h))` is `1 + 4 * log10 (1 + W / h)`. They occur in the Yamashita
  dispersion (`mlin` and `msopen` with `disp=2`), in the Hammerstad
  coupled-line formula (`cpmlin` with `model=0`, the default) and in three
  places of the Kirschning-Jansen coupled dispersion (`cpmlin` with `disp=0`,
  the default). neospice squares the sum. With 47's text in these five places
  the results equal 47's bit for bit, so the two differ only there; with the
  default parameters `cpmlin` differs from 47 by up to 2e-3 in AC, `mlin` with
  `disp=2` by up to 6e-2. The other formulas use `sqr`, `cubic` and `quadr` on
  products and quotients, where the expansion is the square up to rounding,
  and are kept as written.

Where 47 reads or writes outside its memory, neospice ends the run with a
message (exit status 1):

| Case | 47 | neospice |
| --- | --- | --- |
| Table with more data rows than the size line says | Writes past the row array, crashes | `Too many rows in file NAME.` |
| `order` larger than the table allows (the first axis needs `order` values, the others `2*order-2`) | Segmentation fault while freeing | `ng=N is too big` or the allocation message of `sf_eno_init`, then `eno2 initialization failure.` |
| File with fewer lines than the header, after the sizes have been read | Computes with arrays that have no values and fails with NaN | `Not enough data in file NAME` |

`table2d` and `table3d` report a comment as the last line of the file as 47
does ("Not enough data in file"); `table2d` then goes on without a table and
leaves the output at 0, `table3d` ends the run. They look for a relative file
name in the directory of the deck, then in `NGSPICE_INPUT_DIR`. The file name
in the message of a table that is too small has no path, where 47 prints the
path of its source file.

`mlin` with `model=1` (Kirschning) and `msopen` with `model=1` have no
quasi-static formula in 47 (the default impedance 50 and the substrate
permittivity are used); neospice does the same. `cpmlin` with `model` 2 or 3
uses the impedances 55.7 and 42.2 of 47's initialization.

`spice2poly` on an `A` card uses its own translation of the code model;
the POLY sources of `E`, `F`, `G` and `H` cards keep their devices. A circuit
with both runs as 47 does (test `XspiceSpice2poly.ACardWithPolySources`).

### `.tf`, `.sens`, `.pz` and `.disto` of circuits with XSPICE instances

- **`.tf`.** `TFan` calls `CKTop` and has no XSPICE block
  (`spicelib/analysis/tfanal.c:44-47`), so 47 makes no `EVTop` call;
  `CKTdoJob` runs `EVTsetup` first (`cktdojob.c:188-205`). neospice does the
  same: `.tf` solves the analog operating point with `CKTop` alone, hybrid
  instances load through its Newton iterations, and the results equal 47's
  (a `dac_bridge` output that no event call has driven reads 0, as in 47).
- **`.sens`.** `CKTsens` also calls only `CKTop` (`cktsens.c:174`) and runs
  without `EVTop`; so does neospice. An instance that makes a branch equation
  (a voltage or resistance output, or a current input, of an analog or hybrid
  code model, `xspice/mif/mifsetup.c:325-358`) ends the 47 process:
  `CKTsens` calls `DEVsetup` again for each perturbed device
  (`cktsens.c:493`), `MIFsetup` allocates another node, and
  `cktsens.c:495-498` prints "Internal Error: node allocation in DEVsetup()
  during sensitivity analysis" and calls `controlled_exit(EXIT_FAILURE)`.
  neospice refuses such a circuit with `UnsupportedInputError` when it also
  has event instances.
- **`.pz`.** `PZan` has no XSPICE block either (`pzan.c:17-80`). neospice
  does not set up the event kernel for it and refuses a circuit with event
  instances with `UnsupportedInputError` ("PZ analysis of a circuit with
  XSPICE event-driven instances is not supported yet").
- **`.disto`.** neospice has no `.disto` analysis; the card is ignored for
  every circuit, with or without event instances.

### XSPICE options outside event circuits

`.options` `maxopalter`, `maxevtiter`, `noopalter`, `ramptime`, `convlimit`,
`convstep`, `convabsstep` and `autopartial` and the variables `xtrtol` and
`digital_delay_type` are read as 47's `cktsopt.c:210-242` and
`cktdojob.c:81-90` read them. An unset `maxopalter` is the number of hybrid
outputs plus one and an unset `maxevtiter` the number of outputs plus one
(`EVTinit_limits`, `evtinit.c:350-370`). `autopartial` applies to every
XSPICE analog model. A deck with an analog code model on an `A` card uses all
of them, with or without event instances.

**Deviation:** in a deck whose only XSPICE devices come from a translation
(`E`/`G` TABLE and FREQ, PSpice switches) neospice reads
`xtrtol`, `convlimit`, `convstep` and `convabsstep` and does not apply them
(`SimOptions::event_options_active`, `src/core/types.hpp`): the lowered
XSPICE analog devices keep the default input limit (0.25 and 0.1) and `trtol`
keeps its value. 47 applies them to every XSPICE device. `ramptime` acts in
every transient
([detail](#shunt-options-epsmin-ramptime-and-bypass)). `maxopalter`, `maxevtiter`,
`noopalter` and `digital_delay_type` act only on event instances, in both.

### XSPICE part models

`capacitoric`, `inductoric`, `core`, `lcouple`, `cmeter`, `lmeter`,
`memristor`, `potentiometer`, `seegen`, `sidiode` and `zener` run as MIF
devices with 47's calls, states, truncation error and convergence test.
The time points of the tests equal 47's bit for bit.

Proven 47 defects, not copied (`xspice/icm/xtradev/<model>/cfunc.mod`; tests:
`XspiceAnalogXtradev`):

- **`inductoric` in AC** (`inductor/cfunc.mod:70`). The port takes a voltage
  and gives a current, so its gain is `1/(jwL)`; 47 sets `jwL`. neospice equals
  47's native inductor.
- **`lcouple` in AC** (225). The winding voltage is `-N d/dt` of the port
  current in a transient, but 47 sets the AC gain `+jwN`: a winding on a linear
  core becomes a negative inductance. neospice sets `-jwN`. For circuits of
  resistors, windings and cores the results are the complex conjugates of 47's.
- **`sidiode` in AC with `ilimit` or `revilimit`** (199, 224). In the limited
  region 47 leaves the factor `1 - id/ilimit` out of the slope. neospice uses
  the slope of the DC curve in AC. The DC and transient partial is 47's, as it
  only steers Newton.
- **`memristor` in `.dc`** (78). 47 writes `rinit` on the first call only. The
  sweep rotates the state vectors (`dctrcurv.c:285-288`), so the second point
  divides by a resistance of 0 and the sweep fails. neospice uses `rinit` at
  every point, as `.op` does.
- **`core` with a `b_array` shorter than `h_array`.** 47 reads past the end of
  the array. neospice refuses the deck.
- **`seegen` with a null `mon` port** (273, 321). The interface allows it, but
  47 writes to the port and ends with a segmentation fault. neospice runs.
- **`.options autopartial`** (`mif/mifload.c:738-739`). The extra calls clear a
  flag that is set once for all instances of a type. The integrals of the second
  and later instances are then refused and stay at their initial value.
  neospice sets the flag for each instance.

Copied from 47:

- `cmeter` and `lmeter` add the capacitors or inductors at the input node, then
  those behind the DC voltage sources of value 0 at that node. They leave
  out the multiplier `m`. `lmeter` gives 1e12 H when it finds none.
- `memristor` sets no partial in DC and that of the integral in a transient.
  An operating point does not converge when the source resistance is above the
  memristor's.

### d_process and d_cosim

Deviation: 47 starts the program or loads the library that the netlist names.
neospice does so only when the caller allows it
([how](capabilities.md#programs-and-libraries-that-a-netlist-names)), and never
on WebAssembly and Windows.

The path rules are 47's. `process_file` is used as given, relative to the
working directory, without a `PATH` search; a name that ends in `|` stands for
the named pipes `<name>_in` and `<name>_out`. `simulation` is tried as given
and in `$NGSPICELIBDIR` (default `/usr/local/lib/ngspice`), then both with
`.so` added.
Both names keep their case only as described in [Letter case](#letter-case).
The bytes on the pipes and the calls to the library equal 47's, with bit-equal
times. Tests: `ExternalCode` (the same program and library in both simulators).

Proven 47 defects, not copied:

- **Two `d_cosim` instances with one `irreversible` value**, which is the
  default. `cm_irreversible` warns but does not move the entry
  (`xspice/cm/cm.c:819-821`), so the first instance is lost and the last table
  entry is never set; 47 crashes. neospice warns and keeps both, in deck order.
- **Start values of the `d_cosim` outputs.** The model compares each value from
  the library with event storage that nothing has set: `cm_event_alloc` leaves
  the bytes of a second block undefined (`xspice/cm/cmevt.c:132-138`). When 47
  gets used memory there, an output that starts at 1 can stay at 0. neospice
  starts from 0.
- **An answer of a program that arrives in pieces.** 47 calls `read` once and
  takes a short count for an error (`d_process/cfunc.mod:237`), though a pipe
  may deliver fewer bytes. neospice reads the whole answer.

Other differences:

- A program and a library end with each analysis. 47 keeps the first ones open
  when a deck has a second analysis, and starts new ones.
- A program gets 5 seconds to end after its input is closed, then SIGTERM,
  then SIGKILL. 47 does not wait for it.
- A write to a program that has ended stops the run with an error. In 47 the
  SIGPIPE signal ends the simulator.
- A library that sets no `step` or no `in_fn` function stops the run with an
  error. 47 calls the null pointer.
- `d_process` sends an unknown input as a random 0 or 1. 47 seeds its random
  numbers with the process number, neospice with a constant, so only
  neospice repeats a run.

A library with static data serves one instance at a time, in both simulators.
Verilator's generated shim is one. Do not use it from parallel sweep threads.

### Automatic bridges

A node that both event and analog cards use gets 47's automatic bridge
(`xspice/evt/evtcheck_nodes.c`) with the same card names, order and variables.
`vcc` (or `auto_bridge_parm_<type>`) and the string `family` come from the
subcircuits around the most deeply nested XSPICE device on the node, then from
the global `.param`; `vcc` is 3.3 for a digital node without one. A family
bridge is read from `bridge_<family>_<type>_<dir>.subcir` in the directory of
the deck. Test: `AutoBridgeCompare`.

### Singular matrix warning

When a factorization of a circuit with event instances finds the matrix
singular, neospice prints 47's warning (`maths/ni/niiter.c:127-140`),
`singular matrix:  check node <equation>` (or `check nodes <a> and <b>`), at
most six times, as 47's static `msgcount` allows (`niiter.c:24,131`). **Deviation (messages
only):** analog-only circuits keep neospice's own singular-matrix diagnostics
instead of 47's warning.

### Failed analyses

The CLI writes no raw file when an analysis fails. 47 in batch mode keeps
the plot it was writing: a `.dc` sweep that stops at `maxopalter`
("iteration limit reached") keeps its header with `No. Points: 0` and the
binary rows of the points it completed. The comparison reads the header, so
such a case counts as failure parity (`dc_maxopalter` in
`tests/circuits/mixed_signal/analyses/dc`); the completed points are not in
neospice's output.
