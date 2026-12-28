# Vendor-library parse robustness: cases neospice simulates and ngspice 47 cannot

Status: **derived from archived corpus records (checkpoint 36).** The input is
the frozen KiCad corpus run against the checksum-pinned ngspice 47, archived in
`docs/evidence/joss/2026-09-11-checkpoint36-full-corpus.tar.gz` (SHA-256
`4b944214…0fa143`). The classification is deterministic and reproducible from
that archive. A second run (2026-10-28, `b394d70`, scratch-only and
development-only) gives the same headline number.

## Headline

> In **1,854** declaration cases from **17** vendor libraries, ngspice 47 aborts
> on the library as shipped, and neospice returns a non-trivial operating
> point. For every one of these cases, the device extracted with its
> dependency closure and driven by a 5 V / 1 kΩ stimulus **matches** ngspice 47
> under the corpus tolerance. **1,825** of them have no neospice warning about
> skipped, ignored or defaulted input in that extracted deck.

The ngspice failures come from about 17 distinct constructs, each one located
outside the requested device. Examples: one undefined device type
(`LTC_ampliop.lib`: an `LT1467` line), ASCII-art comment lines without `*`
(`burrbn.lib`, `maxim.lib`, `m_opamp.lib`), stray binary/UTF-8 bytes
(`anlg_dev.lib`, `Laser.lib`), an undefined parameter in another subcircuit
(`burr-brn.lib`), an unbalanced `.subckt`/`.ends` (`Sborka.lib`), a
comma-joined node list (`elantec.lib`, `OpAmp_ST.lib`), and a crash
("double free or corruption", `scr.sub`). One such construct makes ngspice
reject every declaration in the file. See the per-library table below.

The same figures from the 2026-10-28 run at `b394d70`
(`oct28-b394d70-summary.json`) are 1,854 cases, 1,825 clean and 17 files.
These are identical.

## Classification (`scripts/classify_parse_robustness.py`)

The runner's fixture statuses are used unchanged. `NEO_TRIVIAL` means
neospice succeeded but every node is below 1e-6 V, which marks an unexcited,
undriven fixture. Every case where neospice succeeded and ngspice failed
receives exactly one case-level class:

| Class | Rule | Cases | Libraries | Clean in isolated deck |
|---|---|---:|---:|---:|
| **A_validated** | primary NEO_ONLY, isolated driven MATCH | **1,854** | 17 | **1,825** |
| B_ng_fails_both | primary NEO_ONLY or NEO_TRIVIAL, driven NEO_ONLY (ngspice also fails on the extraction) | 6,040 | 266 | 2,311 |
| C_primary_only | primary NEO_ONLY, no driven variant (mostly `.model` cases) | 85 | 11 | – |
| D_disagree | primary NEO_ONLY, driven MISMATCH | 103 | 14 | 60 |
| E_other_neo | primary NEO_ONLY, driven NG_ONLY or BOTH_FAIL | 71 | 14 | 51 |
| T_trivial_valid | primary NEO_TRIVIAL, driven MATCH | 958 | 15 | 938 |
| T_trivial_other | primary NEO_TRIVIAL, other driven outcome | 110 | 10 | 22 |
| N_driven_only | only the driven variant is NEO_ONLY | 817 | 20 | 486 |
| X_timeout | ngspice's deciding failure was the 10 s timeout | 59 | 8 | 59 |

**Excluded from every win count:**

- trivial undriven fixtures (T_*),
- reference timeouts (X), because a timeout depends on machine load,
- disagreements (D).

### Relation to the earlier "9,059 NEO_ONLY" figure

That figure came from a June 2026 harness against an earlier ngspice, not this
experiment. The checkpoint 36 equivalent:

- 9,280 primary fixtures where neospice succeeded and ngspice failed.
  - 5,101 of them (55%) are trivial undriven fixtures (NEO_TRIVIAL).
  - 4,179 are non-trivial (NEO_ONLY).
- Where a reference is obtainable (driven MATCH or MISMATCH), 1,854 of 1,957
  (**94.7%**) agree with ngspice 47.

So "about half are trivial, and about 95% of the validatable rest are genuine"
still holds on the archived ngspice 47 run. The defensible count is **1,854**
cases, or **1,825** with clean extraction. It is not 9,059.

## What is *not* claimed

- **Class B (6,040; 2,311 clean)** cases have no reference value. ngspice 47
  also fails on the dependency-closed extraction. The two common causes are
  "unknown subckt" with `PARAMS:` subcircuits (`siemens.lib`: 1,004 of the
  2,311 clean cases) and undefined PSpice parameters or functions. In 3,729 of
  the 6,040, neospice reported that it **skipped or defaulted** something in
  the extraction. Common messages: "Unknown parameter … defaulting to 0",
  "K element references unknown inductor — skipping", "B element expression
  error — skipping". Those results are not proven correct and can be wrong:
  one sampled `TSV731` driven OP reaches 637 V. At most, say "ngspice 47 fails
  to simulate a further 2,311 cases that neospice simulates without input
  warnings; these are unvalidated."
- **The primary-deck values themselves.** 264 of the 1,854 A cases have a
  primary-fixture node above 1 kV. Example: `op-80/ad` has `v(x1.15)` ≈ 1.0e6 V
  on the undriven fixture. This is the gmin-held floating-node pattern from the
  [corpus triage](../../joss/2026-09-11-checkpoint36-triage.md). Class A validates the
  **device** through the driven extraction. It does not validate the undriven
  primary values.
- **Matching ngspice's behaviour.** Per the project policy, ngspice 47 is the
  reference. The abort is ngspice's behaviour, and neospice deliberately keeps
  going. The paper should present this as robustness to library defects, with
  the per-library causes, not as a numerical-accuracy claim.
- Class A is concentrated: 6 libraries hold 1,617 of the 1,854 cases. Report
  both counts (cases and libraries).

## Hand spot check

- `spotcheck-A-sample20.txt`: a seeded random sample (seed 20261103) of 20 A
  cases. For each case I read the ngspice error, located the failing line in
  the library, and checked that it lies in a **different** declaration from
  the target. Examples:
  - `maxim.lib` line 10630 is in `max922_MX`, while the target `max4259_mx` is
    at line 4562.
  - `burrbn.lib` line 17560 is in `OPA4131_BB`, while the target `opa2234_bb`
    is at line 814.
  - `elantec.lib` line 355 is in `lf156_EL`, while the target `el2071_el` is at
    line 2051.
  - `LTC_ampliop.lib` fails on an `LT1467` line, while the targets are other
    LT parts.

  In all 20 cases, the driven extraction matched ngspice with zero neospice
  warnings. **20/20 valid.**
- `spotcheck-B-sample15.txt`: 15 seeded B cases taken from the clean subset.
  ngspice failures on the extraction:
  - 6× "unknown subckt" on `PARAMS:` subcircuits (`siemens.lib`, `WE-DD.lib`),
  - 4× parse errors in `Nmos_ST.lib` / Wurth transformer models,
  - 3× `Tubes_Koren.lib` netlist errors,
  - 1× "no such function 'x1.x1.'",
  - 1× POLY coefficient error (`TSV731`).

  neospice gives plausible bounded OPs in 14 of 15. The exception is `TSV731`
  at 637 V. None can be numerically checked. This supports reporting B only
  as unvalidated.

## Per-library breakdown of class A (checkpoint 36)

| Library | Cases | Clean | ngspice 47 root error (one per file) |
|---|---:|---:|---|
| `anlg_dev.lib` | 538 | 526 | UTF-8 syntax error (binary bytes, line 38483) |
| `LTC_ampliop.lib` | 330 | 329 | unknown device type (an `LT1467` line) |
| `burr-brn.lib` | 254 | 254 | undefined parameter `rval` (`INA131E/BB`) |
| `burrbn.lib` | 227 | 227 | unknown device type (ASCII-art line 17560) |
| `maxim.lib` | 153 | 153 | unknown device type (ASCII-art line 10630) |
| `Sborka.lib` | 115 | 101 | `.subckt`/`.ends` mismatch |
| `elantec.lib` | 94 | 92 | "Not enough parameters for v source" (`Vin-,Dr-`) |
| `m_opamp.lib` | 51 | 51 | unknown device type (comment text, line 1200) |
| `onsemi.lib` | 27 | 27 | bad syntax, line 4537 |
| `vishay.lib` | 23 | 23 | can't find model (comma-joined model list) |
| `smps_cb.lib` | 20 | 20 | library-embedded `.tf` names a missing source |
| `OpAmp_ST.lib` | 15 | 15 | "Not enough parameters for v source" |
| `Laser.lib` | 2 | 2 | UTF-8 syntax error |
| `cadlab.lib` | 2 | 2 | can't find model `sw1` |
| `OP275.sub` | 1 | 1 | unable to find definition of model |
| `scr.sub` | 1 | 1 | double free or corruption (crash) |
| `siov.lib` | 1 | 1 | library-embedded transient OP fails |

## Reproduce

```sh
mkdir /tmp/ck36 && tar xzf docs/evidence/joss/2026-09-11-checkpoint36-full-corpus.tar.gz -C /tmp/ck36
python3 docs/evidence/ieee-access/scripts/classify_parse_robustness.py /tmp/ck36 out.json
```

The extracted archive is about 3.1 GB. The classification takes a few minutes.
Library line numbers refer to `third_party/KiCad-Spice-Library` at the pinned
commit `a8688952…`.

## Files

- `checkpoint36-summary.json`: class counts, flags, ngspice failure classes
  and causes, and library and declaration-kind breakdowns.
- `checkpoint36-classification.json.gz`: the per-case list (class, flags,
  ngspice first error line, fixture paths inside the archive).
- `oct28-b394d70-summary.json`: the same summary for the 2026-10-28 scratch run
  (development-only; see `../2026-11-03-corpus-amdlu-regression`).
- `spotcheck-A-sample20.txt`, `spotcheck-B-sample15.txt`: the hand-checked
  samples.
