# RFF70N06: reference-inconclusive operating point

`RFF70N06.ReferenceIsInconclusive` asserts that both neospice and ngspice 47
fail the original fixture. It remains in experiment accounting and does not
count as a numerical match.

## Fixture and test contract

The circuit instantiates `RFF70N06_HA` from `harprmos.lib` with three 100 kOhm
port terminations and `ngbehavior=psa`. [Build instructions](building.md) pin
the library revision and checksum. Acquisition failures must not skip the test.

ngspice 47 reports `OP: Timestep too small` at `d.x1.dbody`. neospice must fail
explicitly with a finite residual. A change in either outcome fails the test
and requires review. If ngspice 47 converges, restore a numerical comparison
using `abs(neo-ng) <= 1e-3*abs(ng)+1e-6 V`.

Re-checked on 2026-11-04 after the diode and VDMOS re-migration from the
pinned ngspice 47 source (see [diode findings](diode-coolmos-investigation.md)):
both engines still fail, so the contract is unchanged. The fixture's diodes
(`DBDMOD`, `DBREAKKMOD`, `DPLCAPMOD`) use neither `RSW`, level 3 geometry nor a
sidewall junction, so the three ngspice 47 diode defects neospice does not
copy do not apply.

## Remaining diagnosis

Reduce the direct Newton, continuation-state transfer, and transient
operating-point paths to identify why neither engine finds a solution.
Preserve post-solve device convergence checks, reference options, and original
model parameters. Floating internal networks and large failed iterates are
observations to investigate, not reasons to relax tolerances.

The native residual is a loaded-RHS diagnostic, not an independent KCL check.
See [recorded evidence](evidence/joss/2026-09-17-checkpoint39-milestone3.json)
and [corpus triage](evidence/joss/2026-09-11-checkpoint36-triage.md).
