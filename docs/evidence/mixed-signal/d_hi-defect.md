# Plain-gate `$D_HI` in ngspice 47 is a defect

Evidence for the design's section 4.6 statement. All results come from the
unpatched ngspice 47 CLI in the pinned reference build (the goldens in
`tests/circuits/mixed_signal/dc/goldens/` were produced with
`tools/check_trace_build.py`; the instrumented CLI gave identical output and
supplies the event trace). Invocation: `ngspice -n -D ngbehavior=psa -b in.cir
-r op.raw`, `.op`, with `va = vb = 5 V` and a 1 kOhm load on `y`.

## The three decks

All three describe the same Boolean function, `Y = NOT(A AND B AND 1)` with
A = B = 1, so Y must be 0.

| Deck | U card | ngspice 47 result |
|---|---|---|
| `tests/circuits/mixed_signal/dc/dhi_plain_nand3.cir` | `U1 NAND(3) DPWR DGND A B $D_HI Y d0_gate io_std` | `v(y)` = 3.3 V (logic 1) |
| `tests/circuits/mixed_signal/dc/dhi_tied_nand3.cir` | `U1 NAND(3) DPWR DGND A B a Y d0_gate io_std` | `v(y)` = 0 V |
| `tests/circuits/mixed_signal/dc/dhi_aoi_repeated.cir` | `U1 AOI(3,2) DPWR DGND A B $D_HI A B $D_HI Y d0_gate io_std` | `v(y)` = 0 V |

Values are from `goldens/<deck>.raw`; the event traces
(`goldens/<deck>.trace.jsonl.gz`) show the mechanism:

- Plain NAND(3): the translated card is `a.x1.au1 [ a b x1.$d_hi ] y ...`. The
  node `x1.$d_hi` has no driver. The gate output is evaluated once at the first
  pass (`1s`, while the bridged inputs a and b are still `0u`), the bridges
  then raise a and b to `1s`, and the gate is never evaluated again because the
  undriven third input does not change: `op_alter` ends at alternation 2 with
  `nochange`, leaving Y = 1.
- Tied-input NAND(3): the third input is node a, so the gate is re-evaluated
  when a and b change and Y falls to `0s`.
- Repeated-product AOI(3,2): the compound-gate path removes the neutral
  `$D_HI` input from each AND term (the trace nodes `x1.con_u1_0` and
  `x1.con_u1_1` have only a and b as inputs), so both AND terms and the output
  gate re-evaluate when a and b change, and Y ends at `0s`.

## Source

- `src/frontend/udevices.c:2389-2440`: for compound gates (`ao`, `aoi`, `oa`,
  `oai`) `$d_hi` is treated as 1 and `$d_lo` as 0: neutral inputs are dropped
  and `get_name_hilo` helpers are created as needed.
- `src/frontend/udevices.c:2562-2567`, `:3982-3998`, `:4072-4085`: plain gates
  and gate arrays copy their input names literally, `$d_hi` included.
- `src/xspice/idn/idndig.c:69-76`: an event node without a driver
  initializes to state ZERO, strength UNDETERMINED (`0u`), which
  `d_nand/cfunc.mod:151-160` treats as an input at 0 on the first pass; later
  nothing re-triggers the gate.

## Conclusion

ngspice 47 gives two results (3.3 V and 0 V) for one Boolean function, and its
own compound-gate path already treats `$d_hi` as logic 1. The plain-gate
`$D_HI` result, Y = 1, is therefore a defect of the translation, not intended
behaviour: the input is left as an undriven node instead of a constant 1.

`$D_LO` is not claimed as a defect. `dlo_plain_nand3.cir` (plain NAND(3) with
`$D_LO`, A = B = 5 V) also leaves an undriven literal node, but a `0u` input
is the intended constant 0 and the result, `v(y)` = 3.3 V, is the correct
Boolean result. The compound forms with both constants
(`dhilo_compound_ao.cir`, `dhilo_compound_oa.cir`) give the correct Boolean
result too (3.3 V).
