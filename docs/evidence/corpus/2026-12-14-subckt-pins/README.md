# KiCad fixtures with the full subcircuit pin list (2026-12-14)

## Generator

`tools/test_kicad_models.py` (`extract_subcircuits`) reads the pins of a
`.subckt` card as ngspice 47 stitches the card:

- every following `+` line belongs to the card (`inp_stitch_continuation_lines`,
  `frontend/inpcom.c:674-758`);
- blank lines and lines whose first character after leading blanks is `*`,
  `#` or `$` between them are skipped; any other line ends the card, a line
  that starts with `;` included (47's `readline` drops leading blanks,
  `inpcom.c:2304-2344`, and `inp_stripcomments_line` does not take a `;` in
  the first column as a comment delimiter, `inpcom.c:3621`);
- an end-of-line comment (`;` or `//` outside quotes) is removed from each line
  (`inpcom.c:3581-3672`, PSpice mode, where `$` inside a line is not a
  comment);
- the pins end at `OPTIONAL:`, `PARAMS:`, `TEXT:` or the first `key=value`.
  `OPTIONAL:` nodes are not wired: ngspice 47 removes the section when it
  translates the subcircuit (`frontend/inpcompat.c:520-552`).

A pin name that the card lists more than once (the `TTLin`/`TTLout` family
pins of the `Digital Logic/` libraries, `TTLin` three times in `54act151`)
still gets one `X1` node per declared pin, all on the same net, and each
distinct net gets one tie resistor (`R_<pin>`): ngspice 47 stops at a second
instance of the same name ("device already exists, bail out", `CKTcrtElt`,
`spicelib/devices/cktcrte.c:30-36`).

The default parameters that a fixture passes on its `X1` card are read from
the first line of the card only, as before, without the `key=value` nodes of
an `OPTIONAL:` section. Pin roles, default parameters and naming are
otherwise unchanged. The checks with the ngspice 47 CLI: an `X` card with
three nodes expands for a two-pin header continued by `+ c` after `*`, `#`,
`$` and blank lines, and fails with "Too many parameters" when a `;` line
(indented or not) comes before the `+` line.

Before, the generator matched `^\s*\.subckt\s+(\S+)\s+(.*?)$` and read one
line: pins on `+` lines were lost ("Too few parameters for subcircuit type"),
and a card with every pin on `+` lines (`\s+` crosses the newline) took `+`
as a pin and read only the first `+` line ("Too many parameters").
`tools/tests/test_kicad_experiment.py` has a test for each form, for comments
between continuation lines, for a card without pins, for a one-line header
and for repeated pins.

## Reconciliation with the previous inputs

`tools/kicad_experiment.py freeze` at corpus revision `a8688952...` gives the
manifest `c9ed0320...0f4b033e` (34,907 cases, 67,357 fixtures; generator
hashes in the manifest). Against the previous manifest `7c205dd8...46e1cf`
(34,908 cases, 67,359 fixtures), `changed-cases.json` lists every case whose
fixtures differ, with its file, name, pin count before and after, fixture IDs
and whether a repeated tie resistor was removed: 850 cases. Every other case
has the same case ID, the same fixture IDs and the same `info`, in the same
order, and `declarations_without_fixtures` gains one entry.

- 846 cases change through the pin list. 845 have new fixtures, both
  variants each (the isolated libraries are unchanged): 844 change their pin
  count and `CD4076B` (`cmos.lib`) keeps 14 pins with the right names (its
  pins are all on `+` lines; before, `+` was its first pin and `OUTDIS2` was
  missing). `IR21064A` (`Bordodynovs Electronics Lib/sub/IR21064A.lib`) has a
  `.SUBCKT` line without pins. Before, its first element line (`D1 Hin Vcc
  Dd`) was read as four pins; now it has no pins, so the generator makes no
  fixture and the case moves to `declarations_without_fixtures`
  (`historical_generator_returned_no_fixture`).
- 76 cases lose a repeated tie resistor, and that is the only change of
  their netlists against a freeze without that rule (checked line by line):
  72 of the 75 `A` cases above, and 4 cases whose pin list did not change
  but repeats a name (`NTJD1155L` and the `Wurth` transformers `750315833_B`
  and `750315834_B` repeat pin `4`, `hcpl3180` repeats `NC`).
- By set: 750 cases are `U` cases and 75 `A` cases of the digital reference
  set; 25 are in neither: `harhip.lib` 8, `elantec.lib` 3, `dview.lib` 2,
  `ULN2001` to `ULN2004` 4, `MC1496`, `LMR36015FB_TRANS`, `SW_24_to_1`,
  `IR21064A` and the 4 cases with a repeated pin.
- The 75 `A` cases are the `Digital Logic/` parts whose pin list continues on
  `+ TTLin ... TTLout` lines after a `*FAMILY` comment. ngspice 47 skips the
  comment and joins those lines to the card, so these subcircuits have the
  family names as further pins.

## Scope overlay

`scope-digital-v2.json` (SHA-256 `faf6a4fa...c9c6b1f`) is the
`pspice-digital-interface-v2` overlay (`tools/digital_scope.py`, SHA-256
`0dc14845...cbe54d`) on manifest `c9ed0320...0f4b033e`. It excludes the same
89 cases as before, both variants each, and 153 in-scope cases per variant
reach an XSPICE digital code model. The in-scope experiment has 34,818 cases
and 67,179 fixture runs (34,818 primary, 32,361 isolated driven). Written and
checked with:

```
python3 tools/kicad_experiment.py scope --corpus <KiCad Models> \
    --output third_party/mixed-signal-baseline/kicad-inputs --scope scope-digital-v2.json
python3 tools/kicad_experiment.py verify-scope --corpus <KiCad Models> \
    --output third_party/mixed-signal-baseline/kicad-inputs --scope scope-digital-v2.json
```

## Digital reference set and phase 2 comparison

The digital reference set (`../2026-12-digital-reference/`) was run again
with ngspice 47 for the 825 changed cases. The phase 2 gate on the new set is
`../../mixed-signal/phase2-gate/`.

| Category / variant | Before (fixtures of `7c205dd8`) | Now |
|---|---|---|
| `U` primary | 1,340 exact, 782 front end, 20 analysis | 2,071 exact, 40 front end, 31 analysis |
| `U` isolated driven | 1,340 exact, 782 front end, 20 analysis | 2,071 exact, 40 front end, 31 analysis |
| `A` primary | 77 exact, 76 front end | 144 exact, 9 front end |
| `A` isolated driven | 77 exact, 76 front end | 144 exact, 9 front end |
| `N/O` (each variant) | 89 excluded | 89 excluded |
| Total | 2,834 exact, 1,716 front end, 40 analysis, 178 excluded, 0 mismatch | 4,430 exact, 98 front end, 62 analysis, 178 excluded, 0 mismatch |

Three neospice front-end changes make the remaining `A` failures fail as
ngspice 47 does. Each has a unit test in `tests/unit/test_parser.cpp`:

- A duplicate instance name stops the run in pass 2 with "device already
  exists, bail out". 47's `CKTcrtElt` (`cktcrte.c:30-36`) looks the name up
  in the circuit's one name table (`DEVnameHash`, all device types, a string
  key) and returns `E_EXISTS_BAD`. The deck is lower case by then
  (`inp_casefix`), so the compare ignores case. Expanded names collide as
  well, and `inp.c:1486-1511` reports the first card with an error. Like
  every other card error, a duplicate at the top level of an included
  library is a warning in neospice, and the card is ignored (`unused_library_card`).
- A body `X` card with fewer tokens after its name than the called
  subcircuit's formals stops with `Error: too few nodes: <card>`
  (`translate`, `frontend/subckt.c:1455-1463`). Before, neospice reported
  `unknown subckt`, which 47 gives only when the tokens run out after the
  subcircuit name. This is the case of the `251` multiplexers, whose `xmux`
  call passes 14 nodes to a `151` that now has 28 pins.
- A POLY E, F, G or H coefficient that is not a real number stops the run
  with `MIF-ERROR - model: a$poly$<name> - Bad real value`. 47 writes the
  card as an `spice2poly` model (`ENHtranslate_poly`, `xspice/enh/enhtrans.c`),
  and `MIFgetMod` reads the coefficients (`MIFget_real`,
  `mifgetvalue.c:336-348`). Before, neospice stopped reading the coefficients at
  the first token that is not a number. This is the case of `54hc259` and
  `54ALS259`: their line `FAMILY TTLin ...` has no `*` and is an F card.
  The check does not apply the `spice2poly` minimum of two coefficients
  (47's "Too few values for parameter 'coef'"). A one-coefficient POLY card
  runs with its coefficient as the constant term, which is listed under
  "Results differ: neospice deviations not yet fixed" in
  `docs/source-compatibility.md`.

`tools/compare_front_end.py` keys two more ngspice 47 messages for
front-end parity: `too few nodes` (the card text must be equal) and
`MIF-ERROR - model: ...` (the line must be equal).

`analog-baseline-check.txt` is `scripts/analog-baseline-check.sh` with the
same build, after the re-freeze (`../../mixed-signal/README.md`): 63,372
decks, exit status 0. The only differences are the 288 listed
failure-to-success decks (the 132 `A` runs that now complete are exact
matches). It counts 2,035 accepted log changes and 654 accepted outcome
changes. The duplicate-name, POLY and too-few-nodes checks change 167 decks,
each listed per deck in `../../mixed-signal/accepted-log-changes.json` or
`accepted-outcome-changes.json` with the frozen and new records and ngspice
47's outcome on the same deck. 47 fails every one of these decks; one of
them never finishes in 47.

| Category | Log changes (failure stays failure) | Outcome changes |
|---|---:|---:|
| `a-card-too-few-nodes-ngspice47` | 10 | |
| `a-card-poly-coef-mif-ngspice47` | 4 | |
| `duplicate-instance-ngspice47` | 21 | 10 success to failure |
| `poly-coef-mif-ngspice47` | 3 | 3 success to failure |
| `library-duplicate-ignored` | 72 | 44 values changed (`raw-change-ngspice47-fails`) |

- Success to failure, stopped at a duplicate name: `2n222mix.cir` `diode`,
  `ixdd.lib` `ixys_74ACT14x` (both variants) and 6 `NECbjt.lib` primaries
  (47 gives the same message), and `caps.lib` `T491476` (isolated; 47 stops
  earlier with `unknown subckt`, exit -11).
- Success to failure, stopped at a POLY `MIF-ERROR`: `Sborka.lib` `TLV226x`
  (both variants) and `fairchild_NMOS.lib` `NDS9956/FAI` (isolated). 47
  prints the same line, except for the `TLV226x` primary, where 47 stops
  earlier at a `.subckt`/`.ends` mismatch.
- Values changed: 44 `NECbjt.lib` decks. The library repeats top-level
  cards (`q1`, `ccb`, `cce`, ...). 47 stops there ("device already exists",
  line 986), and neospice ignores the second cards with a warning
  (library-text policy, `docs/source-compatibility.md`, "Input errors").
- Failures with another log: `demsidac.lib` 72 (library warnings; 47 stops
  earlier, "mal formed B source instance"), `GenSemiUltraRect.lib` 20 and
  `bsim3test1.cir` 1 (duplicate name), `other.lib` `yag3` 2 and the
  `fairchild_NMOS.lib` `NDS9956/FAI` primary (POLY `MIF-ERROR`). 47 never
  finishes the `NDS9956/FAI` primary. It loops in `get_number_terminals`
  (`frontend/inpcom.c:5434-5446`): `gettok_instance` (`misc/string.c:716-745`)
  does not move past the `(` of the top-level line `ndb7050 electrical model
  (to-263 n-ch dmos)`.
