# TLV3201 validation and open waveform discrepancy

The fixture `tests/circuits/tlv3201_switching.cir` uses its vendor model,
a 100 ns requested step, and a 30 us stop time. Select it with
`tools/run_paired_benchmark.py --benchmark bench_tlv3201`. Its population and
acceptance policy are separate from the comprehensive 34-workload benchmark.

## Edge and DC-port contract

The policy is named `tlv3201-v1` in the binary, metadata, and report.

- For `v(vcc)` and `v(inm)`, require
  `abs(actual-reference) <= 0.01 * max(abs(reference), 0.01 V)`.
  The near-zero allowance is 0.0001 V. The floor is not an additive tolerance.
- Extract output crossings with low/high parameters 0.3/3.0 V and a 1 us
  settling window. Require nonempty equal edge counts, finite crossing and
  transition times, and matching directions. Each crossing delta must be
  strictly below 50 ns.
- Require successful statuses, finite vectors, increasing axes, and completion
  of the 0–30 us request. Both outputs must contain `v(vcc)`, `v(inm)`,
  `v(inp)`, and `v(out)`. Supplied internal signals must also be valid.

Every pair uses the [paired timing boundaries](benchmark-methods.md) and runs
its comparisons outside the timers. Failed comparisons retain diagnostics and
fail the case. An earlier passing sample cannot qualify a later failed pair.

## Diagnostics

`worst_error` expresses the largest fraction of a metric's allowance:
DC-port normalized error divided by 0.01, or crossing delta divided by 50 ns.
Keep this scale separate from ordinary pointwise normalized errors. The
crossing boundary is strict at fraction 1.

Per-signal errors retain volts or seconds. Edge records retain crossing time,
signed transition time, settled value, and overshoot. Unavailable informational
metrics serialize as null. These records do not add new settling, transition,
or overshoot acceptance criteria.

`informational_waveform_comparison` records a separate pointwise check at
relative tolerance 1e-3 and denominator floor 1e-9. It does not replace the
edge/DC-port contract. Its failed signals and comparison coordinates remain
visible.

## Strict pointwise discrepancy: diagnosis

The recorded ngspice 47 comparison passes the specialized contract with six
matching output edges and zero DC-port error. It fails the separate strict
pointwise check (relative tolerance 1e-3, floor 1e-9) on near-zero internal
nodes only. The [report](evidence/joss/2026-09-11-tlv3201-report47/report.md)
records that run.

A rerun at commit 6a5d106 traced the discrepancy to floating-point roundoff.
It is not a model or algorithm difference:

- The DC operating point is bitwise identical in both engines.
- After the first transient step, 53 of the 173 signals differ by 1 to a few
  ULP. The largest difference is 1.4e-13 V, at `v(x1.10)` near -10.1 V.
  Both engines use the same Markowitz ordering (175 unknowns, below the
  AMD-LU threshold) and the same capacitor integration and INITTRAN ordering.
  The exact operation that causes the first ULP difference is not identified.
- These differences propagate into the local-truncation-error step estimate.
  Before the 1.01 us breakpoint, the saved step is 5.1319529074150523e-10 s in
  ngspice 47 and 5.131952907414769e-10 s in neospice, a relative difference of
  about 5e-14.
- The two time grids have the same 454 points. They first diverge at index 26
  by 1e-21 s, and stay within about 1.4e-18 s of each other.
- Over the whole run, the largest absolute difference is 4.8e-10 V, at
  `v(x1.57)` = 2.397 V (normalized 2e-10). `v(out)` has a maximum absolute
  error of 1.84e-11 V and a worst normalized error of 4.6e-4. It passes the
  strict check.
- Four signals exceed 1e-3 normalized. All four are internal nodes near zero
  at the 11.04 us output edge:
  - `v(x1.101)` and `v(x1.99)`: 4.4e-3, about 5e-12 V absolute, at a level of
    5e-11 V to 9e-10 V.
  - `v(x1.6)` and `v(x1.15)`: 1.9e-3, about 1.8e-11 V absolute, at about
    -9.6e-9 V.

These are absolute differences of picovolts at nodes whose magnitude is just
above the 1e-9 floor. The strict check therefore still fails. This document
does not claim full waveform agreement. The fixture, model, reference
settings, and both policies are unchanged. A future change that makes the
first transient step bitwise identical would close this finding.
[Readiness status](joss-progress.md) tracks the remaining publication work.

C++ and tooling regressions cover invalid data, missing or opposite edges,
strict crossing limits, the denominator floor, and rejection after an earlier
successful pair. A synthetic constant-output fixture verifies that empty edge
lists fail and produce no accepted timing sample.
