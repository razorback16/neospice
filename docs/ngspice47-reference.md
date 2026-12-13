# ngspice 47 compatibility

ngspice 47 is neospice's sole compatibility target. Required C++ comparisons,
corpus evaluation, benchmarks and migration-tool source tests use this release.
There is no maintained older-version baseline or per-fixture reference switch.

## Reproducible reference

The release archive is pinned to SHA-256
`894e649651f1838a14095e5a5439e7d3aa63e87ede14d283173fda4fcdef675f`.
The [reference build script](../scripts/build-ngspice47-reference.sh) verifies
this checksum and builds separate CLI and shared-library installations from
unmodified source. It preserves the release's runtime defaults. See
[building](building.md) for online/offline setup and migration-test commands.

Both builds use `--without-x --with-readline=no --disable-debug` and
`CFLAGS='-O2 -g -ffp-contract=off'`. The shared build additionally uses
`--with-ngshared`.

`-ffp-contract=off` stops the compiler fusing `a*b + c` into one
fused multiply-add (FMA). It does not change any ngspice option or model
equation. Every floating-point operation rounds as the C source is written.
Without it, the reference changes with the compiler's default target. GCC on
the Ubuntu 26.04 GitHub runner defaults to x86-64-v3, which has FMA, and
fuses. For example, `PULSE` period wrapping at `t = 25*PER` then leaves a
residual of about 5e-20 s instead of 0. On baseline x86-64 there is no FMA,
so a build with the flag is bit-identical to one without it. neospice is
compiled with the same flag (top-level `CMakeLists.txt`). Both sides must
match: on an x86-64-v3 host, pinning only one of the two fails 10 reference
comparisons, while pinning both passes the full suite.
XSPICE, KLU, OSDI and OpenMP are enabled by release defaults. Sparse is the
selected solver unless explicitly changed. Compiled KLU support does not mean
KLU was used. Stock `spinit` supplies code-model paths and disables its OSDI
branch. Its `num_threads=8` setting overrides the corpus runner's OpenMP
thread environment. Concurrent corpus elapsed times are not performance data.
Paired benchmarks explicitly enforce one simulator thread.

CMake requires `ngspice=47` when tests are enabled. The corpus preflight checks
the actual CLI version and analytical divider/POLY probes. The paired benchmark
runner defaults to reference 47 and checks the loaded library's recorded version.
CI uses the extracted 47 source for migration tests too and rejects skipped
required tests. Check CI run results for platform verification.

The BSIM4 preprocessing and drain-current goldens are captured from this same
release, selecting BSIM4 `VERSION=4.7.0` to exercise the native BSIM4v7 device. A
default or `VERSION=4.8` card runs the native BSIM4 4.8.3 device.
The [capture instructions](../tests/goldens/README.md) and checked-in debugger
script reproduce the values without patching ngspice. Older simulator versions
appear in negative tests only to check rejection, and in archived evidence.

## Event-trace build

The mixed-signal work uses a second, instrumented ngspice 47 CLI as its event
oracle. [`scripts/ngspice47-evt-trace.patch`](../scripts/ngspice47-evt-trace.patch)
adds read-only hooks to the XSPICE event code (`src/xspice/evt/*.c`,
`mif/mifload.c`, `cm/cmevt.c`) and to `dcop.c`, `dctran.c` and `optran.c`.
The writer is `src/xspice/evt/evttrace.c`, compiled by an `#include` at the end
of `evtdump.c`, so no build file changes and no autoreconf runs. When the
environment variable `NGSPICE_EVT_TRACE` names a file, the CLI writes one JSON
object per line to it. When the variable is unset, nothing is written. The
hooks never write simulator data, never change the order of floating-point
operations, never allocate from the heap and never print.

Each record has `r` (type) and `n` (sequence number). Doubles are C99 `%a`
hex-float strings. A digital value is state `0`/`1`/`U` followed by strength
`s`/`r`/`z`/`u` (`"0u"`); `real` values are hex floats and `int` values are
integers. The record types are:

- `analysis` with `node`, `inst` and `output` table records (start of `.op`
  and `.tran` with event instances), and `history` (the retained entries of
  every event node, at the end of that analysis);
- `op_begin`, `op_solve`, `op_alter` (EVTop alternation and exit reason);
- `iter_begin`, `iter_pass`, `node_eval`, `iter_end` (EVTiter, nodes in
  evaluation order);
- `inst_call` (EVTload: instance, call type, INIT, STEP_PENDING, `TIME`,
  `T(0)`, `T(1)`), `dc_output`, `post_output`, `post_inst` (queued,
  duplicate or rejected wake-up), `dequeue`, `deq_output`, `deq_inst`,
  `backup`, `accept`, `hybrids` (with the rejecting instance);
- `analog_call` (MIFload: mode bits, analysis type, inputs, perturbation
  index, outputs, partials);
- `tran_plan`, `tran_event`, `tran_step` and the `optran_*` equivalents
  (step plan with breakpoints, event-phase cuts, attempted time and delta with
  outcome);
- the transient-only records, written only while `DCtran` runs a circuit with
  event instances (the flag `evt_trace_in_tran` is set before the first
  breakpoint of `DCtran` and cleared on every return of `DCtran`):
  - `set_break` at each return of `CKTsetBreak` (`cktsetbk.c:20-100`): `time`,
    `ckt_time`, `result` (`now`, `past`, `replace`, `skip`, `insert`,
    `skip_end` or `append`), `index` (the slot touched, or -1), `brk0` and
    `brk1` (`CKTbreaks[0..1]` after the call);
  - `clr_break` at `CKTclrBreak` (`cktclrbk.c:19-38`): `removed` (the first
    breakpoint before the call), `ckt_time`, `brk0`, `brk1` after the call;
  - `temp_bkpt` at each return of `cm_analog_set_temp_bkpt` (`cm.c:419-447`):
    `inst`, `time`, `rc`, `reason` (`before_accepted`, `near_break`, `set` or
    `not_earlier`), `bp_current` after the call;
  - `perm_bkpt` at `cm_analog_set_perm_bkpt` (`cm.c:468-483`): `inst`, `time`,
    `path` (`temp` or `set`); the `set_break` record of the `set` path follows
    it;
  - `trunc` after each `CKTtrunc` call of `DCtran` (`dctran.c:796,825`):
    `order`, `delta` (`CKTdelta`), `newdelta`.

- the `.dc`, AC and noise records, written only when the circuit has event
  instances (`num_insts > 0`) and only inside `DCtrCurv`, `ACan` and `NOISEan`:
  - `analysis` (`name` `dc`, `ac` or `noise`) with its `node`, `inst` and
    `output` tables, written where the analysis starts its event work:
    after `dctrcurv.c:172` for `.dc`, before the first `EVTop` for AC and
    noise (`acan.c:122`, `noisean.c:175`);
  - `dc_point` before the event block of each sweep point
    (`dctrcurv.c:318-336`, after `evt_step` is set): `first` (the `firstTime`
    flag), `step` (`evt_step` the point uses), `ckt_time` (the host `CKTtime`,
    the previous point's sweep value) and `point` (index within the analysis);
  - `dc_niiter` after `NIiter` and `EVTcall_hybrids` of a non-first point
    (`dctrcurv.c:352-353`): `rc` of `NIiter` and `num_changed`, the count of
    changed outputs after the hybrid call;
  - `dc_evtop` after each `EVTop` of the sweep (`dctrcurv.c:338,355`):
    `first_call`, `rc` and `step` (`evt_step` after the call, which shows an
    OPtran overwrite);
  - `ac_op` and `noise_op` after the first `EVTop` (`rc`);
  - `ac_point` and `noise_point` at the top of each frequency (`freq`);
  - `history` with `analysis` `dc` at every return of `DCtrCurv` (the wrapper
    `DCtrCurv` around `DCtrCurv_body`; the flag `evt_trace_in_dc` is set at the
    `analysis` record and cleared there), and with `analysis` `ac` or `noise`
    after `EVTop_save`.

  The `.op` and transient records are unchanged by these hooks.

Build it from the pinned archive with
`NGSPICE47_ROOT=... bash scripts/build-ngspice47-trace.sh`. The script checks
the archive checksum, extracts it fresh, applies the patch and builds the CLI
with the reference configure flags and CFLAGS into
`third_party/ngspice47-trace/cli`.

`tools/check_trace_build.py` is its identity gate. For each deck it runs the
unpatched CLI twice and requires identical output, then runs the trace CLI
with tracing on and requires the same output as the unpatched run: raw
payloads in column order, variable names, exit status, and stdout and stderr
without resource statistics, timing and date lines
(`tools/deterministic_output.py`). It stores each trace and its `history`
records gzip-compressed. The trace goldens are checked in; CI reads them and
never builds the trace CLI. The transient records are an extension of the
original trace: a trace with the five transient-only kinds removed and the
counter `n` ignored equals the trace written before the extension
(`tools/tests/test_trace_extension.py`).

A deck-list entry (or case) may carry `data_files` (paths relative to the deck,
copied at the same relative paths beside `in.cir` in every run), `warm` (a
second variant of the deck with a control block inserted before `.end` that
runs `tran 1n 2n`, then the deck's analyses, and appends every plot after the
transient one to `warm.raw` (`set appendwrite`, `write warm.raw all` per plot),
so that a transient runs first in the same process; stored as `<id>.warm.trace.jsonl.gz`,
`<id>.warm.history.jsonl.gz`, `<id>.warm.raw`) and `eprint` (a list of node
names; a variant with `.control` / `run` / `eprint <nodes>` / `.endc`, run
without `-r` and stored as `<id>.eprint.stdout`, `.eprint.stderr`,
`.eprint.invocation.json`). A case with both `warm` and `eprint` adds the warm
eprint variant (`.control` / `tran 1n 2n` / `run` / `eprint <nodes>` / `.endc`,
stored as `<id>.warm.eprint.stdout`, `.warm.eprint.stderr`,
`.warm.eprint.invocation.json`): the eprint text without the hybrid truncation
of a cold `.dc` (phase 6 plan D3). Each variant goes through the same repeat and
identity checks. A deck that already has a `.control` block is refused for
`warm` and `eprint`. `tools/tests/test_check_trace_build.py` covers the fields.

Regenerating every committed trace golden with the extended CLI gives files
identical to the committed ones (decompressed content; raw, stdout, stderr and
invocation files byte for byte): `trace_smoke` 7 decks, `dc` 30, `models` 13,
`tran` 35 and `tran_reference` 150 (1,389 files, no difference). Per set, with
the deck list built from each golden's `invocation.json` (`args`, `spiceinit`):

```
python3 tools/check_trace_build.py --deck-list <deck-list.jsonl> \
  --reference-cli third_party/ngspice47-reference/cli/bin/ngspice \
  --trace-cli third_party/ngspice47-trace/cli/bin/ngspice \
  --work <scratch> --traces <scratch>/new --text-goldens <scratch>/new \
  --corpus <KiCad-Spice-Library/Models>
```

## Current verified behavior

- AM-source parameter order, defaults and phases follow 47.
- AC/noise frequency grids follow 47, including sub-decade and short LIN sweeps.
- MES `AREA` and `M` are independent inputs.
- PULSE corners and transient restart scheduling follow the tested 47 behavior.
- Diode grading coefficients retain values above 0.9. Instance `TEMP`/`DTEMP`
  and series-resistance noise follow 47.
- True-gmin slow-step reduction retains 47's factor floor 3. Dynamic gmin uses 1.00005.
  After the final gmin-stepping solve, the operating point is the iterate
  that solve converged against (`CKTrhsOld`, which `dcop.c` dumps), as after
  every other Newton solve.
- Devices are set up and loaded in 47's `DEVices[]` order: the
  `static_devices[]` index in `dev.c` for native devices (CKTsetup and
  CKTload walk the array in index order), then the XSPICE code models in the
  order spinit loads them. The type is resolved per model card by level and
  `VERSION`, as `INPdomodel` does (for example, `LEVEL=14` without `VERSION`
  is BSIM4 at index 10, and `VERSION=4.7` is BSIM4v7 at index 13). Within a
  type, the model first referenced last comes first, and within a model the
  newest instance comes first, because 47 links both at the list head. The
  Sparse 1.3 row and column numbering follows the first-touch order of the
  stamps, so this order decides pivot tie-breaks. `DeviceLoadOrder` tests
  check it against an instrumented 47 CKTsetup.
- BJT/VBIC `OFF` reaches junction initialization without disabling the final
  biased operating point. See the [initialization contract](capabilities.md#bjt-and-vbic-initialization).
- Ordinary VBIC initialization reverse-biases the intrinsic base–collector
  junction as in 47. [The VBIC guide](vbic-compatibility.md) also records the
  delay and self-heating implementation and the ngspice 47 noise defects.
- UIC startup skips the DC solve and preserves capacitor node initial conditions.
- Noise uses the common operating-point fallback sequence. VBIC delay noise
  follows the tested NPN/PNP behavior described in the option audit.
- Mixed model-card syntax such as `NPN LEVEL=4(IS=1e-14) TD=1u` preserves
  the model type and all parameters. Missing or incompatible Q models and
  unsupported BJT levels fail explicitly. See [model-card compatibility](model-card-compatibility.md).
- A `.subckt` name defined twice in one scope (the deck or one subcircuit
  body) keeps its first definition, with the 47 warning
  `redefinition of .subckt NAME, ignored`. Each later definition is renamed
  by replacing its first character with `_`, and the newest one holds that
  name. As in 47, a call to the first definition takes its parameter values
  from the newest header and binds them by position, so a count difference
  is rejected.

See [source compatibility](source-compatibility.md),
[capabilities](capabilities.md), and [diode investigation](diode-coolmos-investigation.md).
These are tested behaviors, not a claim that every ngspice feature is supported.

## Remaining compatibility work

The frozen corpus contains 67,359 fixture runs over 34,908 declaration cases.
Remaining mismatches, model binding, option coverage and evaluation grouping
require investigation. See the [progress tracker](joss-progress.md) for evidence
and unresolved findings, [VDMOS scope](vdmos-compatibility.md) for supported
options, and [RFF70N06](rff70n06-investigation.md) for a reference-inconclusive fixture.

Earlier experiment records remain archived provenance.
