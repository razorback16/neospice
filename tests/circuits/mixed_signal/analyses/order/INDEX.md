# Analysis-order fixtures (task 6.4)

Several analysis cards in one deck, run in ngspice's order (`analysis.c:36-46`:
AC, DC transfer, DC OP, ..., NOISE). `CKTtime` is reset only at job start
(`cktdojob.c:134-137`), so the analyses after a `.dc` start with the last sweep
value (D2 item 4, D3). Goldens: cold, warm and `eprint` as for `dc/`.

Batch ngspice re-runs a deck that has an `.op` card after the `.control` section
(`frontend/dotcards.c:93-163`, `main.c:1577-1583`). This affects the two decks
with `.op`: their warm traces also hold the second run's analyses
(`analyses` list in the warm trace: tran, ac, dc, dcop, ac, dc, dcop), the
eprint variant exits 1 with `no data saved ...` after the eprint text, and
`warm.raw` (written inside the control block, i.e. before the re-run) holds
every plot of the deck's own analyses, in run order. Compared spans for them: the `eprint`
text span and `warm.raw`; the cold trace, raw and history are the plain run.
`order_dc_noise` has no `.op` and no re-run.

| Deck | Behaviour covered | Verified in the golden |
|---|---|---|
| order_dc_op | `.dc` then `.op` | analyses `dc`, `dcop`; plots DC transfer characteristic (5 points) and Operating Point; cold: 6 of 9 hybrid records truncated, warm: none |
| order_dc_noise | `.dc` then `.noise` | analyses `dc`, `noise`; the noise OP starts with `CKTtime` = last sweep value (cold: truncated hybrids in the noise OP, warm: none); plots dc, noise spectrum (4 points), integrated noise |
| order_ac_dc_op | `.ac`, `.dc`, `.op` | analyses `ac`, `dc`, `dcop`; plots AC Analysis (4 points), DC transfer (5), Operating Point |
