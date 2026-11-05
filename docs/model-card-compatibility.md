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
`IS(1e-14)` are the same assignment. The next token is the value when it starts
with a digit, `.`, a sign followed by a digit, a brace or a quote, or when it is
a `.param` name. Otherwise the name has no value. It stays a flag (`PCHAN`,
`NOCONTROL`), and a real or integer device parameter reads 0, because
`INPevaluate` returns 0 without consuming the next token. A number in the name
position is dropped without a warning, as `create_model` does, and the token
after it is read as the next name.
`ParserPsaCompare.ModelParametersWithoutEqualsMatchNgspice47` compares
BJT, JFET and diode cards in this form with ngspice 47 (corpus case
`Sborka.lib::BFU520W`).

`Parser.ModelParametersBeforeInsideAndAfterParentheses` checks six layouts.
`BJTParser.MixedModelSyntaxInstantiatesVbicAndMatchesNgspice47` checks a nine-cell
NPN/PNP fixture with VBIC levels 4/9 and classical BJT levels 0/1/2.
It checks device classes, delay states, public operating-point values and
nonzero collector supply currents with unchanged tolerances.

The pinned corpus has three VBIC declarations inside BFP780 and BFQ790.
Device inspection confirms one VBIC instance and 74 states in each of their
six primary/driven wrappers. This establishes binding and delay-state allocation,
not full model validation. TL072-R still emits ignored-parameter/expression
warnings despite its improved operating point.

## Explicit errors and remaining scope

Semiconductor registry dispatch for D/M/Q/J/Z propagates `ParseError`.
Q cards fail for absent models, non-BJT models and unsupported BJT levels.
The absent-model and wrong-type controls also fail in ngspice 47.

| BJT level | Behavior |
|---|---|
| 0, 1, 2 | Classical BJT, matching ngspice 47. |
| 4, 9 | VBIC. |
| 8 | Unsupported. ngspice 47 selects HICUM2. |
| 12, 13 | Rejected without fallback. |

Classical BJT Q-card keywords (AREA, AREAB, AREAC, M, TEMP, DTEMP, OFF, IC)
go through the ngspice 47 instance table, and an unknown keyword is an error.
Only a bare number right after the model name is AREA. Instance keywords on the
`.model` line become instance defaults; `M` there is ignored. PSpice `T_ABS`,
`T_REL_GLOBAL` and `T_MEASURED` apply only in PSpice-compatibility mode. Only
the first of them is used, as `temp`, `dtemp` or `tnom`, as in ngspice 47.

Other warning paths, conversion exceptions, fractional/out-of-range levels and
general expression/alias support need audit. Not every malformed input fails.
Previously skipped devices remain in corpus accounting. See the
[VDMOS audit](vdmos-compatibility.md) and dated
[transition triage](evidence/joss/2026-09-11-checkpoint34-transition-triage.json).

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
named `S` no longer prevents expansion of the formal source node `s`.
Lazy model loading uses model-reference positions. Nodes, source keywords,
instance names and parameter keys cannot activate unused models.
Referenced invalid model expressions still fail.

Dependent `.param` expressions, forward/local parameter scope, ancestor-local
model scope and further instance/nominal-temperature combinations need coverage.
Minimal operating-point agreement does not prove correct expression evaluation.
Dated validation and final-candidate requirements are in the
[progress tracker](joss-progress.md).
