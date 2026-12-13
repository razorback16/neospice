# Analysis fixtures (phase 6)

Decks for `.dc`, AC and noise of circuits with event instances, and the
reference-defect decks. Each subdirectory has its own index.
- `dc/`: 10 `.dc` decks (V, I, TEMP, R, nested, cumulative maxopalter, decreasing, exact threshold, Newton failure with EVTop recovery, bidi_bridge); `d_osc` dropped; see `dc/INDEX.md`.
- `ac/`: 5 AC decks (dac RC, adc/dac loop, bidi, keepopinfo, hertz); see `ac/INDEX.md`.
- `noise/`: 2 noise decks (dac resistor network, adc/dac loop); see `noise/INDEX.md`.
- `order/`: 3 multi-analysis decks (dc+op, dc+noise, ac+dc+op); see `order/INDEX.md`.
- `eprint/`: 12 `eprint` cases over the above and two phase 0/3 decks, including a non-event node and 93/94 arguments; see `eprint/INDEX.md`.
