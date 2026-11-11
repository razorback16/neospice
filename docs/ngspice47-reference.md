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
