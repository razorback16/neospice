# Model-card syntax and device binding

ngspice 47 is the sole reference. Model parameters may occur before, inside,
or after optional parentheses. `NPN LEVEL=4(IS=1e-14) TD=1u` selects VBIC
and retains both `IS` and `TD`.

The model type is the first token. Whitespace, parentheses, commas and equals
signs delimit tokens. Numeric parameters accept commas and optional groups.
These boundaries follow ngspice 47's `inpdomod.c` and `inpgtok.c`.
They do not establish complete expression, alias or model-language compatibility.

The `=` between a parameter name and its value is optional, as in ngspice 47
`create_model` (`inpgmod.c`): `INPgetTok` reads the name, and `INPevaluate`
reads the value, and both skip `=`, `(` and `,`. `IS 1e-14`, `IS=1e-14` and
`IS(1e-14)` are the same assignment. A double quote on a `.model` line is a
separator, because ngspice 47 replaces it with a space when it reads the deck
(`inp_casefix`).

Every UCB device converts its card with one port of the `create_model` token
walk (`convert_model_card_params`). Each name is looked up in the device's
model table first, and the parameter's type decides which tokens it takes
(`INPgetValue`, `inpgval.c`):

| Type | Tokens taken |
|---|---|
| Real | The next token if it is a number, else 0 and the next token is read as a new name. |
| Integer | As real, then `(int)floor(0.5 + x)`, so `TLEV=1.6` is 2. |
| Flag | None. The flag is set by its presence, so `PMOS=0` selects PMOS and the `0` is skipped. |
| String | The next token. |

`LEVEL` and `M` that are not model parameters take a number and are dropped.
A name found in the instance table takes the next token and becomes an instance
default when the parameter is settable (`Ignoring attempt to set a default for
read-only instance parameter` otherwise). The defaults are applied to every
instance through the instance table before the element line's own parameters
(`INPdevParse`, `inpdpar.c`), so an instance value overrides them and each
given flag follows presence. This holds for the diode, BJT, VBIC, JFET, JFET2,
MES, HFET1, HFET2 and every MOSFET level, including VDMOS. Any other word is
reported as `unrecognized parameter (name) - ignored`, and the next token is
read as a new name. A number in the name position is dropped without a warning.
A trailing comment such as `* OPA627E OPERATIONAL AMPLIFIER "MACROMODEL"` is
therefore a list of ignored words, not an error.

`LEVEL` selects the device as `INPfindLev` (`inpfindl.c`) does: it rounds with
`(int)(x + 0.5)`, so 2.6 selects MOS3, and a level below 0 or above 99 becomes 1.

In PSpice compatibility mode only the first of `T_ABS`, `T_REL_GLOBAL` and
`T_MEASURED` on a card is renamed to `temp`, `dtemp` or `tnom` (`inpcompat.c`).
The renamed keyword then goes through the same walk, so it is an instance
default where the device has that instance parameter. Outside that mode the
three are unrecognized words.

`ParserPsaCompare.ModelLineInstanceDefaultsMatchNgspice47`,
`ModelCardTokenWalkMatchesNgspice47`, `JfetModelTAbsIsAnInstanceDefaultLikeNgspice47`,
`Hfet2InstanceParametersMatchNgspice47` and
`MosDefaultGeometryOptionsMatchNgspice47` compare these rules with ngspice 47
(corpus cases BST122/PLP, PHN205_PH and OpAmp_BB.lib OPA623X2).
`.options DEFM`, `DEFL`, `DEFW`, `DEFAD` and `DEFAS` set the MOS1/2/3/6/9 geometry
that applies when neither the element line nor the card gives it.
`ParserPsaCompare.ModelParametersWithoutEqualsMatchNgspice47` compares
BJT, JFET and diode cards in this form with ngspice 47 (corpus case
`Sborka.lib::BFU520W`).

`Parser.ModelParametersBeforeInsideAndAfterParentheses` checks six layouts.
`BJTParser.MixedModelSyntaxInstantiatesVbicAndMatchesNgspice47` checks a nine-cell
NPN/PNP fixture with VBIC levels 4/9 and classical BJT levels 0/1/2.
It checks device classes, delay states, public operating-point values and
nonzero collector supply currents with unchanged tolerances.

The pinned corpus has three VBIC declarations inside BFP780 and BFQ790.
Device inspection confirms one VBIC instance in each of their six
primary/driven wrappers. This establishes binding, not full model validation.

## Explicit errors and remaining scope

Semiconductor registry dispatch for D/M/Q/J/Z propagates `ParseError`.
Q cards fail for absent models, non-BJT models and unsupported BJT levels.
The absent-model and wrong-type controls also fail in ngspice 47.

| BJT level | Behavior |
|---|---|
| 0, 1, 2 | Classical BJT, matching ngspice 47. |
| 4, 9 | VBIC. |
| 8 | HICUM level 2. See [HICUM scope](hicum2-compatibility.md). |
| 12, 13 | Rejected without fallback. |

Classical BJT Q-card keywords (AREA, AREAB, AREAC, M, TEMP, DTEMP, OFF, IC)
go through the ngspice 47 instance table, and an unknown keyword is an error.
Only a bare number right after the model name is AREA. Instance keywords on the
`.model` line become instance defaults; `M` there is ignored (see above).

Other warning paths, conversion exceptions and general expression/alias
support need audit. The R, C, L, switch and transmission-line cards still use
their own conversion, not this walk. BSIM3, BSIM4, BSIMSOI and HiSIM instances
that give no `W` or `L` anywhere take the 47 setup default of 5u (HiSIM_HV: `L`
2u, `W` 5u). Not every malformed input fails.

<a id="candidate-36-expression-scope"></a>

## Model expressions

Balanced braces and quotes preserve grouping, whitespace and commas.
Known constants and expanded functions are evaluated before model conversion.
Unknown expression identifiers, unbalanced delimiters and non-finite values
raise `ParseError`. Non-numeric metadata and unknown parameters retain warnings.

`TEMPER` is circuit temperature in degrees Celsius. `TEMP` aliases it only in
PSpice mode. Model expressions substitute local constants and defer temperature.
AKO inheritance combines numeric and deferred parameters. Deferred assignments
retain source order and execute in reverse order, matching ngspice 47.
The first deferred assignment wins over later deferred or literal assignments,
including inherited AKO assignments.

Runtime temperature updates support:

| Model | Parameters |
|---|---|
| VDMOS | `VTO`, `KP`, `BV` |
| MOS1, MOS3 | `VTO`, `KP` |
| Classical BJT | `BF` |
| Diode | `IS`, and every parameter that `DIOsetup` does not read |
| SW, CSW | Every parameter neospice reads from the card |
| R | `TC1`, `TC2`, `RAC`, `KF`, `AF` |
| C, L | `TC1`, `TC2` |
| XSPICE code models | Every scalar number, integer and boolean parameter |

SW, CSW, R, C and L cards are converted by hand, not through a UCB model
table. A `TEMPER` assignment on one of them is taken off the card, as 47
`inp_parse_temper` blanks it, so the device starts from the default. Before
each analysis and at each point of a `.dc temp` sweep the expression is
evaluated, printed with `%g` as `inp_evaluate_temper` prints it for
`com_altermod`, and the card is converted again. An R, C or L instance keeps a
`TC1` or `TC2` of its own over the model's (`RESupdate_conduct`, `CAPtemp`,
`INDtemp`). Only models that a device uses are evaluated. In PSpice mode the
`vt` that 47 predefines in each subcircuit replaces a `{VT}` on a model line
even when the body defines its own `.param VT`, so relay switch models such as
`relay-custom.lib` `RLY_SIG1NO` get a temperature-dependent threshold.
`NgspiceCompareTest.SwitchAndResistorModelTemperExpressionsFollowTemperature`,
`NgspiceCompareTest.InductorModelTemperExpressionsFollowTemperature` and
`ParserPsaCompare.PspicePredefinedVtOnSubcircuitSwitchModelFollowsTemperature`
compare these with ngspice 47. A `TEMPER` assignment on an LTRA card fails
explicitly: the line reads its parameters once, at setup.

The other models print the value with `%g` too. On the model of an A device a
`TEMPER` value of a parameter without a default is refused as in 47 ("has no
default"), and an integer or boolean is rounded. A `TEMPER` value inside a vector
stops the run; 47 exits there ("No tree to evaluate"). Tests: `TemperParam.*`.

ngspice 47 accepts a `TEMPER` expression on any model parameter. `inp.c`
evaluates it at the end of parsing, before `CKTsetup`, and `cktdojob.c`
re-evaluates it with `com_altermod` before each analysis. neospice applies the
value when it prepares a temperature, after device setup, which is the same
only for a parameter that setup does not read. For the diode, setup reads
`LEVEL`, `RS`, `RSW`, `N`, `IKF`, `IKR`, `IKP`, `CJO`, `CJSW`, `AREA`, `PJ`,
`TLEV`, `TNOM`, `TT`, `VP`, `RTH0` and the `LEVEL=3` geometry (and their
aliases). These still fail explicitly. All other diode parameters, for example
`VJ`, `M`, `FC`, `BV` and `IBV`, are exact.
`ParserPsaCompare.DiodeTemperatureExpressionsMatchNgspice47` checks them in AC
at 60 °C. It covers the `fairch.lib` form `VJ={0.7*{-0.0022*TEMP+0.755}}`.
The other device rows have not had this setup audit.

A deferred expression is read as ngspice 47 reads it. `inp_parse_temper`
passes the text inside the value's braces to the B-source parser
`INPgetTree`. That grammar accepts as soon as a token cannot extend the
top-level expression, and it ignores the rest without a message. In PSpice
mode `rem_double_braces` (`inpcompat.c`) first turns nested braces into
parentheses. The vendor typo `VTO={-1.9{-0.0012*TEMP+1.03}}`
(`fairchild_PMOS.lib` and `fairchild_NMOS.lib` `NDS0605/FAI`) is therefore
`VTO=-1.9` at every temperature. ngspice 47 prints no warning, so neospice
prints none. Text left inside an open parenthesis or function call is still a
syntax error in both. `ParserPsaCompare.TemperatureExpressionTrailingTextMatchesNgspice47`
and `ParserPsaCompare.TemperatureExpressionTextInsideParenthesesIsRejected`
check both cases. A constant expression with the same typo is not deferred.
numparam rejects it in ngspice 47 ("Misplaced operator"), and neospice rejects
it too.

Other recognized runtime updates fail explicitly. A resistance update may require
new internal nodes or setup conductances. Static constant expressions use ordinary
model setup for all model types. This restriction applies to neospice.

Temperature changes invalidate operating points and device temperature caches.
Invalid expressions fail before DC convergence fallbacks. The circuit can recover
at a valid temperature. Regressions use repeated 27 → 0 → 60 → 27 °C changes,
including AC before DC, N/P MOS3, shared instances with `M=2`, and diode breakdown.
Direct precedence tests use the default dialect. AKO tests use explicit PSpice mode.

MOS expansion counts positional terminals and assignments/flags. A global model
named `S` does not prevent expansion of the formal source node `s`.
Lazy model loading uses model-reference positions. Nodes, source keywords,
instance names and parameter keys cannot activate unused models.
Referenced invalid model expressions still fail.

Dependent `.param` expressions, forward/local parameter scope, ancestor-local
model scope and further instance/nominal-temperature combinations need coverage.
Minimal operating-point agreement does not prove correct expression evaluation.
Dated validation and final-candidate requirements are in the
[progress tracker](joss-progress.md).
