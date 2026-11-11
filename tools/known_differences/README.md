# Known-difference probes

Each deck in `decks/` exercises one input where neospice and ngspice 47 could
differ: a card form, an option, a mode or an analysis output. `items.json`
lists each probe with its ngbehavior mode, the signals to compare and, where
it applies, the proven ngspice 47 defect that it shows.

```
python3 tools/known_differences/run_probes.py \
  --neospice build/neospice \
  --ngspice third_party/ngspice47-reference/cli/bin/ngspice \
  --output OUT_DIR [ID ...]
```

The runner writes `OUT_DIR/results.json` and the raw files in `OUT_DIR/out/`.
ngspice 47 runs with `-n -b`. A probe is:

| Class | Meaning |
|---|---|
| FIXED | Both run, and every listed signal agrees to 1e-6 relative |
| SILENT | Both run, and a signal differs |
| LENIENT | 47 rejects the deck, neospice runs it |
| NEO_FAILS | 47 runs the deck, neospice refuses it with an error |
| BOTH_REJECT | Both reject the deck |
| 47_DEFECT | SILENT or LENIENT, and the item cites a proven 47 defect |

[Known differences from ngspice 47](../../docs/source-compatibility.md#known-differences-from-ngspice-47)
lists every probe that is not FIXED or BOTH_REJECT.
