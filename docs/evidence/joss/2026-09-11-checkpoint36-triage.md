# Corpus mismatch triage (checkpoint 36, ngspice 47)

Milestone 3 item 4 asks for every full-corpus mismatch to be triaged by root
cause and model family, classified against the declared supported scope, and
reduced to representative regression circuits. This page is that triage.

Source data:
`docs/evidence/joss/2026-09-11-checkpoint36-corpus-run47-records.json.gz`
(67,359 fixture outcomes, one per fixture run: 34,908 primary runs plus 32,451
isolated driven variants over 34,908 declaration cases) and the matching case
archive `2026-09-11-checkpoint36-full-corpus.tar.gz`. Every corpus fixture in
that run is a `.op` deck, so only the `dc_op` column of the [support
matrix](../../support-matrix.md) is involved.

**Declared scope.** 2,231 of the 34,908 cases use PSpice digital primitives.
They are out of scope and excluded: 2,231 primary and 2,231 driven fixtures.
This is the checkpoint 36 scope. The current scope excludes 89 cases
([kicad-experiment](../../kicad-experiment.md#declared-scope-pspice-digital-interface-devices));
digital simulation is in the [mixed-signal architecture](../../mixed-signal-architecture.md).
The criterion is static
(`tools/digital_scope.py`, `pspice-digital-primitives-v1`). It reads the
fixture netlist and library text and uses no simulator outcome. Excluded
fixtures appear as one "out of scope: digital primitives" count, never as
an outcome class. The scope overlay and the recomputation are in
[`evidence/corpus/2026-11-04-digital-scope/`](../corpus/2026-11-04-digital-scope/README.md).
The in-scope checkpoint 36 population is 32,677 primary and 30,220 driven
fixtures.

**This classification is against checkpoint 36 and is not a current-state
report.** Checkpoint 36 predates every phase-3 change. Classification by device
family and root cause carries forward. Any claim that a cluster is *fixed*
requires a fresh corpus run and is not made here.

## The scope rule used

The matrix has no row for R, C, L, V, I, E, G, F, H, S, W or the lossless T
line, and every corpus fixture contains at least a resistor and a source. A
literal reading would therefore put the entire corpus outside the claim, which
is useless for triage. This page declares one extension, and it is an extension
rather than a derivation:

- Linear passives (R, C, L, K), independent sources (V, I) and their `.model`
  cards are treated as **verified infrastructure** -- they are exercised inside
  every reference-verified fixture in the matrix, even though no cell is
  attributed to them alone.
- A case is **in scope** when every model-card device in it (D, Q, J, M, Z, O,
  plus B) maps to a matrix row holding a verified `dc_op` cell.
- A case whose only active devices are E, G, F, H, S, W or T -- a behavioral or
  switch-built macromodel with no semiconductor model card -- is **unrowed
  analog**: outside the claim, and counted separately rather than silently
  folded into either side.

The matrix is used to classify corpus outcomes and is never derived from them.
Deriving it from corpus agreement would make the classification circular.

## Primary-variant mismatches by class

Subcircuit cases have two planned variants: `primary` (the declaration wrapped in a bare
fixture) and `isolated_driven` (the same declaration with a stimulus source).
Under the declared scope, 866 primary and 781 driven fixtures mismatch. Without
the scope, the counts were 1,273 and 1,272. The 407 primary and 491 driven
mismatches that use PSpice digital primitives are out of scope and excluded.

| Class | Primary mismatches | Same case, driven variant | Reading |
| --- | --- | --- | --- |
| Unrowed analog | 576 | 264 MISMATCH, 290 NEO_ONLY, 21 MATCH, 1 BOTH_FAIL | Outside the claim |
| Digital library, analog hierarchy | 34 | 8 MISMATCH, 26 NEO_ONLY | Not triaged |
| In scope | 194 | 181 MATCH, 9 MISMATCH, 4 absent | Defects to fix |
| Unverified model | 62 | 55 MISMATCH, 7 MATCH | Outside the claim |

Before the scope, a "Digital (PSpice U devices)" row held 441 primary
mismatches, found by a library test. 407 of them are out of scope. The other
34 are analog hierarchies in libraries that also define digital models: 32 in
`analog.lib` and 2 in `Digio.lib`. The earlier text below says all 34 are in
`analog.lib`. The 407 excluded fixtures are in `dig000.lib` (289), `dig874.lib`
(44), `cmos.lib` (31), `dig652.lib` (22), `dig150.lib` (9), `ecl.lib` (6) and
`dig250.lib` (6). The other three rows contain no excluded case. Their 832
cases are exactly the in-scope primary mismatches whose library has no digital
model. The recomputation in `recompute.py` cross-tabulates this.

The decisive column is the third one. **181 of the 194 in-scope primary
mismatches match when the same subcircuit is driven.** The in-scope population
that survives a stimulus is nine cases, not 866.

## In scope

194 primary mismatches, in `nec_mos.lib` (119), `GenSemiTVS2.lib` (30),
`GenSemiTVS1.lib` (19), `m_zener.lib` (16), `comlinr.lib` (3), `comlin.lib` (3),
`diode_ST.lib` (2) and `ph_diode.lib` (2). Device kinds: Diode in all 194, MOS3
in 119, BJT in 6. Three root causes, separated by how the disagreement scales
with `gmin`:

### A. A node held only by `gmin` runs away (nec_mos, 119 primary + 3 driven)

`NP80N055ELE` and its siblings are NEC power-MOSFET macromodels whose nonlinear
`Cgd` network contains node 8, connected to nothing but two `DD1` diodes
(`CJO=0`) that are both reverse biased. On the undriven fixture neospice puts
that node at **-100 kV** where ngspice 47 puts it at 4e-16 V. The 100 nA that
`gmin` then leaks through the reverse-biased `DCRR` diode is fed back to the
external terminals by the `FGD` current source, giving 10 mV across the 100 k
test resistors where ngspice gives 1e-22 V.

The signature is `v(x1.8) ∝ 1/gmin²`:

| `gmin` | `v(x1.8)` | `v(net_1)` |
| --- | --- | --- |
| 1e-12 (default) | -1.00019e5 | -9.998e-3 |
| 1e-13 | -1.00138e7 | -9.986e-2 |
| 1e-10 | 1.09e-21 | 2.10e-22 |

The circuit is undriven, so the correct answer is zero everywhere and neospice's
is not merely different from the reference but physically impossible. The
two-diode node reproduces correctly in isolation and with the VCVS control taps
attached, so the runaway needs the surrounding `FGD`/`EVGD` feedback loop.
`abstol`, `reltol`, `itl1` and `gminsteps` do not move it.

### B. A different DC basin in the CLC op-amps (6 cases)

`clc409`, `clc505` and `clc532` (each present in both `comlin.lib` and
`comlinr.lib`) mismatch in **both** variants. These are BJT + diode current-
feedback amplifier macromodels and the disagreement is a genuine operating
point, not a floor artifact: `v(in_m)` 2.478 V vs 6.317 V on `clc409`, 2.186 V
vs 3.241 V on `clc505`, with supply current off by 56 % and 37 %. This is the
only cluster in the corpus that is in scope, survives a stimulus, and is large
in absolute terms.

### C. `gmin` leakage on an undriven net (TVS, zener and diode libraries, ~69)

`GenSemiTVS1/2`, `m_zener`, `diode_ST` and `ph_diode` disagree by microvolts to
tens of microvolts on nets that carry no source. Here the disagreement scales
**linearly** with `gmin` (1e-10 → 1.4 mV, 1e-12 → 3.0 µV, 1e-14 → 30 nV), which
is the signature of the `gmin` floor itself rather than of a model error: the
value of an undriven node is set by where each simulator places its `gmin`
conductances, which is not a defined quantity. 65 of the 69 match once the
subcircuit is driven. The remaining four (`diode_ST` and `ph_diode`, two each)
have no driven variant in the run, so nothing is claimed about them. These are
recorded as ill-posed fixtures. The comparison tolerance is not changed to
accommodate them.

## Digital: out of scope, and silently wrong before a7deb42

This section records the digital fixtures at checkpoint 36, when neospice
had no digital simulation. neospice simulates PSpice `U` primitives and XSPICE
digital models as ngspice 47 does; only PSpice digital interface devices are
out of scope. See [capabilities](../../capabilities.md#digital-and-mixed-signal-simulation)
and the [full corpus run](../corpus/2026-12-14-full-run-v2/README.md),
in which no digital fixture is a MISMATCH or NG_ONLY.

At checkpoint 36, 441 primary and 491 driven mismatches were classified as digital, by the
presence of PSpice digital `.model` types -- `UGATE`, `UEFF`, `UTGATE`, `UGFF`,
`UIO`, `DINPUT`, `DOUTPUT`, `UPLD` -- anywhere in the library the fixture
includes, concentrated in `dig000.lib` (289), `dig874.lib` (44), `analog.lib`
(32), `cmos.lib` (31) and `dig652.lib` (22). That test is by library rather
than by hierarchy, so it over-counts: re-running the 932 fixtures against the
rebuilt parser rejects 898 and leaves 34 (all in `analog.lib`) parsing
normally, because their digital cards sit in sibling subcircuits they never
instantiate. Those 34 are analog voltage references that mismatch for some
other reason and are not triaged here.

ngspice 47 in `ngbehavior=psa` **simulates these**, translating them to its
digital primitives and inserting automatic bridges (the reference output carries
`i(auto_dac3)`). neospice does not implement digital simulation, which is a
legitimate scope boundary. What is not legitimate is how it declines: neospice
**silently drops the card**, emits a floating-node warning, and returns a
successful analog result for a circuit that is missing its devices. On
`74ALS13` that produces `v(out_net) = 0` against the reference's 3.3 V.

The parser now rejects documented PSpice U primitives, N cards with `DGTLNET`,
and O cards referencing non-LTRA models. Rejection uses primitive keywords and
interface attributes. It does not reject vendor prose merely because a line
starts with a device letter.

Four parser regressions check rejection, subcircuit expansion, vendor prose and
valid LTRA cards. These repairs do not update checkpoint 36 outcome totals.
A fresh corpus run must establish their effect on the retained population.

The digital libraries declare their subcircuits with PSpice
`OPTIONAL: DPWR=$G_DPWR DGND=$G_DGND` interface nodes. Before this change,
neospice stored those entries as subcircuit parameters. This produced the
`failed to evaluate .param 'dpwr' -- defaulting to 0` warnings. They are
nodes. ngspice 47 removes the section only when it translates a digital
U-device body (`inpcompat.c`). Elsewhere, any instance is fatal and an
uninstantiated definition is harmless.

neospice now behaves as follows:

- It keeps the entries as interface nodes.
- It rejects an analog instance explicitly.
- For a digital body, it continues to the digital-primitive rejection.

A before/after `.op` run on all 12 libraries with an `OPTIONAL:` section
(`dig000`, `dig250`, `dig381`, `dig604`, `dig652`, `dig874`, `Digdemo`,
`Digio`, `digpld`, `ecl`, `analog`, `anlg_dev`) changed no fixture status. It
removed the warnings, and the remaining failures name the digital primitive.

## Unrowed analog

576 primary mismatches, none carrying a semiconductor model card. The dominant
group is the metal-oxide varistor libraries -- `siov.lib` (281), `zaseries.lib`
(82) and `laseries.lib` (71), 434 together -- where the undriven fixture leaves
neospice at 0 V and ngspice 47 at ±23 V and ±19 V. A prior investigation
adjudicated this cluster as an ngspice self-bias artifact, but that adjudication
was made against ngspice 42 and **has not been re-verified against 47**. It is
recorded here as unadjudicated. The remainder are behavioral op-amp and logic
macromodels (`54ALS.lib`, `54hcxx.lib`, `OpAmp_AD.lib`). All are outside the
claim because E, G, F, H, S, W and T have no matrix row.

## Unverified model

62 primary mismatches that carry a model card neospice has no verified `dc_op`
cell for: JFET level 1 (53 cases) and the PSpice `VSWITCH` switch model (51),
overlapping in 42. JFET level 1 is implemented and exercised but, as the support
matrix records, has no reference-verified operating point -- only JFET2 does.
These are outside the claim as it currently stands. Closing them means adding a
reference-verified JFET level 1 `dc_op` cell, not changing a tolerance.

## What this changes

- The in-scope corpus defect list is **two root causes**, A and B above, not a
  thousand-case backlog.
- The largest single cluster in the corpus is a **silent** unsupported-device
  path, which is a defect in how neospice declines rather than in what it
  computes.
- Clusters C, the varistors and the unrowed macromodels are accounting entries,
  not fix targets, and must stay in the corpus accounting as such.

The diode instance-geometry, MOSFET instance-option and VDMOS `PCHAN`/temperature
fixes were checked the same way. A before/after `.op` run covered 4,845 fixtures
from the 55 corpus files with affected diode or MOSFET cards. It moved 3
fixtures from MISMATCH to MATCH (`TS46x`, `TS97x`, `TS95X`) and 1 from BOTH_FAIL
to MATCH (`TSH70`). That last transition needs the reference to change outcome,
so it is probably a reference timeout in the loaded baseline pass. No fixture
regressed, and NG_ONLY stayed at 6.

## NG_ONLY after checkpoint 36 (2026-10-28 run)

The 2026-10-28 run of `main` (b394d70) used the same frozen corpus, with
identical fixture ids, and the same ngspice 47 build. In that run, the primary
NG_ONLY count rose from 224 to 541. The investigation is archived in
[`evidence/corpus/2026-11-04-ngonly-investigation/`](../corpus/2026-11-04-ngonly-investigation/README.md).

- **511 primary (and 598 driven) fixtures are the digital rejection described
  above.** The cause is a7deb42, which landed after checkpoint 36. Of the 511,
  407 were MISMATCH before and 104 were MATCH. The MATCH results were
  accidental agreement on circuits with their digital cards dropped. The same
  commit moved 1,097 primary NEO_ONLY and NEO_TRIVIAL fixtures to BOTH_FAIL.
  All of these fixtures are now out of scope (see "Declared scope" above).
  Under the scope, the 2026-10-28 run has 30 primary and 59 driven NG_ONLY.
- **30 primary fixtures were already NG_ONLY at checkpoint 36, with the same
  failure.**
  - 15 do not converge at the DC operating point.
  - 6 hit the `fairch.lib` DIO `vj` temperature-expression rejection.
  - 6 are in `OpAmp_BB` and fail on model-name scoping.
  - 1 fails on a short-form GAUSS.
  - 1 is the `nds0605` vendor typo.
  - 1 is `lm339_jim`. It timed out at 10 s. At 120 s it does not converge at
    the DC operating point.
- 194 primary fixtures moved from NG_ONLY to MATCH, through the MOS3
  temperature-parameter and M-card parse fixes.

None of the 541 is a timeout or load artifact. A rerun of every NG_ONLY
fixture used current main, a 120 s timeout and `--jobs 2`, and left them
unchanged. None is a numerical regression. Reference values are bit-identical
for all 45,731 fixtures where ngspice succeeds in both runs.

The GAUSS and `OpAmp_BB` failures are fixed in 9ff1b2b and a07783f, so
primary NG_ONLY drops to 534 without the scope, or 23 in scope. 3 of the 7 fixed fixtures now MATCH and 4 now
MISMATCH. The evidence README lists four open items. Three are now fixed:

- The DIO `vj` allowlist is fixed in 3b3fcef. A diode temperature expression
  is accepted on every parameter that `DIOsetup` does not read.
- `nds0605` is fixed in b71d70a. The deferred expression follows the
  `INPgetTree` acceptance rule.
- The `.if` deck (`tswitch`) is fixed in 67fe7bf, which implements
  `.if/.elseif/.else/.endif`.
- The DC nonconvergence cases are unchanged and still open.

abfff65 and 125f332 read model parameters written as `KEY value`, without the
`=`, as ngspice 47 `create_model` does.

These changes were checked with a before/after run on 2026-11-04. The run
used `--timeout 60`, the same ngspice 47 build and 5,259 cases. 2,644 cases
were from the affected libraries, and 3,000 were a random sample with seed
20261104. The two sets overlap.

- 7 cases moved from NG_ONLY to MATCH: the six `fairch.lib` `vj` fixtures and
  `fairchild_PMOS.lib::NDS0605/FAI`.
- 7 cases moved from MISMATCH to MATCH: `Sborka.lib::BFU520W` and the LT1187
  and LT1193 cards in `LinearTech.lib`, `LTC_ampliop.lib` and `lin_tech.lib`.
- 2 cases moved from BOTH_FAIL to MATCH, in their driven variant:
  `fairchild_NMOS.lib::NDS0605/FAI` and `tswitch`.
- No case got worse.

Totals moved as follows:

| Status | Before | After |
|---|---|---|
| MATCH | 3,802 | 3,818 |
| MISMATCH | 75 | 68 |
| NG_ONLY | 62 | 55 |
| BOTH_FAIL | 765 | 763 |
