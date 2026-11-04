# KiCad corpus regression check: AMD-LU work against the release revision (development-only)

Status: **development-only**. This is a compact summary of a full KiCad corpus
run made on 2026-10-27/28 and archived on 2026-11-03. Its only purpose was to
check for regressions from the post-benchmark AMD-LU commits. It is not a
release corpus experiment. The roughly 3.2 GB of per-fixture run directories
are still only in another session's scratch space
(`…/5f066451-…/scratchpad/kicad-run-{main,branch}`) and are not copied here.

## What was run

`tools/run_kicad_experiment.py` ran the frozen corpus (34,908 cases, 67,359
fixtures) once with each of two neospice binaries. Both runs used the same
checksum-pinned ngspice 47 CLI. The same freeze manifest was used,
SHA-256 `c2c94732…2ea542`, and both runs completed (`complete: true`,
67,359/67,359). The runs used `--jobs 8 --timeout 10`. The exact command is in
`corpus-run.sh.txt`.

| Run | neospice binary | Source |
|---|---|---|
| `main` | `build-main/neospice`, sha256 `4c7abb84…323bc` | a worktree checked out at `b394d70`, which is source-identical to the release benchmark's `368e4eb` |
| `branch` | `build-branch/neospice`, sha256 `ba46b11b…22d32` | the **main working tree, built 2026-10-27 21:08 PDT**, which is after commit `3fd9ca3` (20:38) |

**Provenance caveat.** `run.json` records no source revision. The branch
binary was built from the working tree 30 minutes after the `3fd9ca3` commit,
and this session did not record whether that tree was clean. Treat the branch
run as "about `3fd9ca3`". The binary hashes are in `summary.json` (from each
run's preflight inventory).

## Result

From `corpus_diff.txt` (`scripts/corpus_diff.py`, recomputed on 2026-11-03 from
the scratch run directories):

- **58,821** fixtures where neospice succeeded in both runs gave bit-identical
  values.
- **3** fixtures changed value, by at most 8.2e-16 relative. These are
  `symmetric_line64/128/256`, `i(l.x1.l1[43])`, and the cause is AMD rounding.
- **4** status transitions. Every one is the ngspice reference hitting the 10 s
  timeout in the `main` run on the loaded machine. They are not neospice
  changes. All involve the CLC409 models:
  - `OpAmp_NSC_CLC.lib::clc409` (driven): NEO_ONLY → MISMATCH
  - `comlin.lib::clc409_cl` (driven): BOTH_FAIL → MISMATCH. neospice also timed
    out in `main`.
  - `comlinr.lib::clc409/cl` (primary and driven): NEO_ONLY → MISMATCH
- **2** neospice failure-class changes. Both are timeout transitions:
  `burr-brn.lib::opa676m/bb` timeout → analysis_error, and the `clc409_cl`
  timeout above.

Conclusion: no neospice regression is visible on the `.op`-only corpus. The
corpus runs only `.op`, so it **cannot** gate the transient or AC solver
changes in `3fd9ca3`.

## Status counts (per run, from `summary.json`)

| Variant | Status | main (`b394d70`) | branch (about `3fd9ca3`) |
|---|---|---:|---:|
| primary | MATCH | 20,117 | 20,117 |
| primary | MISMATCH | 864 | 865 |
| primary | NEO_ONLY | 3,920 | 3,919 |
| primary | NEO_TRIVIAL | 4,510 | 4,510 |
| primary | NG_ONLY | 541 | 541 |
| primary | BOTH_FAIL | 4,956 | 4,956 |
| isolated_driven | MATCH | 22,773 | 22,773 |
| isolated_driven | MISMATCH | 779 | 782 |
| isolated_driven | NEO_ONLY | 5,861 | 5,859 |
| isolated_driven | NG_ONLY | 657 | 657 |
| isolated_driven | BOTH_FAIL | 2,381 | 2,380 |

These counts come from a 10 s timeout on a loaded machine, and timeouts move
cases between buckets (see above). Do not cite them as the corpus result. The
NG_ONLY counts (541 and 657) are much higher than in checkpoint 36 (224 and
493). That difference has not been triaged here.

## Files

- `summary.json`: counts, completion, the freeze manifest hash, `run.json`
  hashes, and the binary and reference hashes from preflight.
- `corpus_diff.txt`, `corpus_diff.json`: the fixture-by-fixture diff output.
- `corpus-run.sh.txt`: the command script as run.
