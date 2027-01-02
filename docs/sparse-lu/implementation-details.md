# Sparse solver implementation

## Solver selection

The [solver factory](../../src/core/make_solver.cpp) uses Sparse-derived
`NeoSolver` for every circuit below 256 unknowns. At 256 unknowns or more it
uses `AmdLuSolver` for:

- linear operating points and DC sweeps,
- transient time-stepping after the operating point, linear or not,
- AC and noise.

Nonlinear operating points stay on `NeoSolver`: a different elimination order
can move Newton into a different solution basin, as forced AMD-LU does on the
257-unknown `op_ac_opa1632` workload. Transient steps start from the previous
accepted solution, so the operating point has already fixed the basin.
Auto-selected `AmdLuSolver` falls back to `NeoSolver` if its first real or
complex factorization is singular. AC on `NeoSolver` starts from the operating
point's pivot order; tf, pz and sensitivity always use `NeoSolver`.

Record environment overrides from the [solver interface](../../src/core/solver_iface.hpp)
in any experiment. The legacy `klu` name selects the in-tree implementation,
not the external SuiteSparse KLU library.

## Ordering and symbolic setup

`AmdLuSolver::symbolic` converts the pattern to compressed sparse columns.
`amd_ordering` is a port of SuiteSparse AMD with its default controls: it
orders A+A' on a quotient graph with approximate degrees, supervariables,
aggressive absorption, and dense rows ordered last. It returns the same
permutation as `amd_order`. Unsorted or duplicate row indices are accepted.

The solver retains the column structure, permutation, workspaces, and factor
storage. A depth-first search visits existing lower-factor columns. Real and
complex factorizations run the same code on `double` and
`std::complex<double>` values with the same column ordering, and keep
separate pivot orders. Complex pivots are compared by |re| + |im|, as in
`NeoSolver`. A plain-transpose complex solve serves the noise adjoint.
See [ordering](../../src/core/amd.cpp) and [LU](../../src/core/amd_lu_solver.cpp).

AMD plans for diagonal pivots, but the branch rows of voltage-defined elements
have zero diagonals. After 32 real refactorizations, `AmdLuSolver` orders once
more with each pivot row on its column's diagonal, and keeps that ordering if
it saves at least a tenth of the refactorization work.

## Pivot choice

A column takes its diagonal as the pivot when that entry is at least 1e-3 of
the largest candidate. The comparison weights each row by the reciprocal of
its largest entry, KLU's default row scaling: conductances, unit branch
couplings and controlled-source gains are not comparable without it, and the
inaccurate solutions cost extra Newton iterations. The weights enter only the
comparison, so the factors are those of the unscaled matrix.

## Refactorization and fallback

`numeric` and `numeric_complex` perform full factorization. `refactorize`
and `refactorize_complex` first attempt to reuse factor structure and pivot
order; in AC this is every frequency after the first. A reused pivot that fails
the pivot test stops the attempt: the columns before it are kept, the rest are
pivoted again, and new reuse data is recorded. Diagnostic counters distinguish
the paths.

A repeated factorization works on groups of neighbouring columns of L that have the
same rows below them (supernodes). It gathers those rows into a dense array, subtracts
up to four columns at a time, and scatters the result. Every entry has the same
operations in the same order as in the full factorization, so the factors have the same
bits. The columns of a group are stored with their rows in one common order, which is
undone before pivoting continues after a rejected pivot.

For linear circuits, both solvers skip `refactorize` when the values and
diagonal gmin are bit-identical to the last factored input, as they are on
every second Newton iteration and at an unchanged time step. `AmdLuSolver`
records only replayed factorizations, so a reused result is bit-identical to
replaying again.

The automatic wrapper's first-factorization fallback is separate from this
internal retry. It reacts to reported singularity. Different successful
orderings can still produce different floating-point results.

## Other helpers

`btf_decompose` computes strongly connected components. `maximum_transversal`
provides matching. Production solver paths do not call these helpers.

Use [benchmark methods](../benchmark-methods.md) for numerical qualification
and timing. The [performance guide](../performance-analysis.md)
contains measured circuit results. [NOTICE](../../NOTICE) records attribution.
