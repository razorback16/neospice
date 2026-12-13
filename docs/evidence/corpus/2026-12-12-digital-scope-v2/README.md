# Digital scope v2: interface devices only (2026-12-12)

**Criterion `pspice-digital-interface-v2`.** A KiCad fixture is out of scope
when its expanded subcircuit hierarchy (the deck, the files it includes and
every subcircuit body that a reachable `X` card names) contains a PSpice
digital interface device: an `N` or `O` instance with a `DGTLNET=` attribute.
A case is out of scope when any of its planned fixtures is. The test reads
only the fixture netlist and the library text and uses no simulator outcome.
The implementation is `tools/digital_scope.py` (SHA-256
`0dc148453b6bfa9fb6b17cab84b21e553d550475e05ebc6d41efb0b646cbe54d`).

PSpice digital primitives (`U` cards) are not part of the criterion. In
PSpice compatibility mode neospice translates them to XSPICE code models as
ngspice 47 does and runs the `.op` in its event engine, so fixtures with them
are compared. The scanner still reports them (`pspice_digital`, with the
first matching cards) and, as before, XSPICE `A` instances with digital code
models (`xspice_digital`).

**Result.** 89 of the 34,908 declaration cases are out of scope, both
variants of each (`excluded_fixtures_by_variant`: 89 primary, 89 isolated
driven; no case has variants that disagree). All 89 are in
`uncategorized/spice_complete/`: `Digio.lib` 81, `anlg_dev.lib` 4,
`analog.lib` 4. The in-scope experiment has 34,819 cases and 67,181 fixture
runs (34,819 primary, 32,362 isolated driven). 153 in-scope cases per variant
reach an XSPICE digital code model.

The 89 cases are exactly the `excluded_interface` cases of the digital
reference comparison (`docs/evidence/mixed-signal/phase2-gate/`). The 2,142
other cases that `pspice-digital-primitives-v1` excluded are its `U` cases;
the comparison gives them, per variant, 1,340 exact matches, 782 front-end
failure parities and 20 analysis failure parities, and no mismatch.

## The overlay

`scope-digital-v2.json` (SHA-256 `4807798e...fa666`, schema
`neospice-kicad-scope-v1`, category `digital_interface`, label "out of scope:
digital interface devices") is an overlay on the frozen manifest
`7c205dd8...46e1cf` in `third_party/mixed-signal-baseline/kicad-inputs`,
which has the same 34,908 case IDs and 67,359 fixture IDs as the manifest of
the v1 overlay. It was written and checked with:

```
python3 tools/kicad_experiment.py scope --corpus <KiCad Models> \
    --output third_party/mixed-signal-baseline/kicad-inputs --scope scope-digital-v2.json
python3 tools/kicad_experiment.py verify-scope --corpus <KiCad Models> \
    --output third_party/mixed-signal-baseline/kicad-inputs --scope scope-digital-v2.json
```

The v1 overlay (`../2026-11-04-digital-scope/`) records the implementation
hash of the v1 criterion, so `verify-scope` with the present
`tools/digital_scope.py` rejects it. The mixed-signal analog baseline
(`docs/evidence/mixed-signal/analog-baseline.json`) still names the v1
overlay: it reads only its case IDs, and its frozen decks are the cases that
v1 left in scope.
