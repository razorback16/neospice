# Composition of the frozen corpus

Status: **derived on 2026-11-13 from the freeze manifest of the corpus run at
`ieee-access-evidence-2026-11-11` (`cf883ba`).** No simulator was run and no
outcome was read. The manifest is the one recorded in that run's `run.json`
(`~/Codes/corpus/freeze/manifest.json` on `studio`, SHA-256
`19c52c747a7aab5d22604dc545881e0bbca62786a794c10aa6e1c1001e7e320f`, 99,127,060
bytes); `summary.json` repeats the hash.

```sh
python3 corpus_composition.py /path/to/freeze/manifest.json > summary.json
```

## Result

The counts cover all 34,908 generated cases. They include the 2,231 cases that
the digital-primitive scope later excludes.

| Quantity | Count |
|---|---:|
| Source files in the pinned KiCad Spice Library inventory | 2,073 |
| Source files with at least one generated case | 782 |
| Cases (declarations with a generated fixture) | 34,908 |
| `.subckt` cases | 32,457 |
| `.model` cases | 2,451 |
| Primary fixtures | 34,908 |
| Isolated driven fixtures | 32,451 |
| Cases in the 10 largest files | 7,664 |
| Cases in the 50 largest files | 21,017 |
| Declarations in the inventory without a generated fixture | 61,286 |

`.model` cases by type: D 1,157; NPN 613; PNP 421; NJF 119; PJF 21; NMOS 81;
PMOS 39. That is 1,157 diodes, 1,034 bipolar transistors, 140 JFETs and 120
MOSFETs.

`.subckt` cases by port count: 2 ports 11,520; 3 ports 9,133; 4 ports 1,709;
5 to 8 ports 7,847; 9 or more 2,248; the maximum is 25.

## Reading the numbers

- A case is a declaration, not a distinct part. The same name can be declared
  more than once, and such cases are kept (see `docs/kicad-experiment.md`).
- The port count does not identify the kind of device. Do not derive device
  classes from it.
- The 61,286 declarations without a fixture are those the extractors do not
  select (for example subcircuits with fewer than two ports, and model types
  with no bias circuit) or for which the generator writes no fixture.
- The manifest archived in `docs/evidence/joss/2026-09-10-kicad-input-manifest-v1.json.gz`
  has the same size and gives the same counts, but a different hash. The
  numbers here come from the manifest of the tag run.

## Files

- `corpus_composition.py`: the script.
- `summary.json`: its output.
