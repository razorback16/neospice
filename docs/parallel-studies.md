# Parallel sweeps and Monte Carlo

`Simulator::run_sweep` executes independent netlist jobs in a bounded C++ worker
pool. The batch reads the netlist, resolves includes, tokenizes and extracts
subcircuit definitions once, because none of these steps depends on sample
values. Results stay in input order. `workers=0` uses hardware concurrency capped
at the number of jobs. `workers=1` executes jobs serially on one isolated worker.

Each job gives the result of a newly built circuit. A worker builds a new circuit
when a sample changes `parameters`. When a sample changes only `device_values` or
the temperature, the worker uses its last circuit again, which saves the
expansion and setup. It does so only if all of this is true:

- The parameters have the same values, and the same devices get a value.
- The last sample did not fail.
- No random number was drawn while the circuit was built.
- Every device type in the circuit can restart exactly (`Device::restart` in
  `src/devices/device.hpp`). These are R, C, L, K, independent sources without
  noise waveforms, E, F, G, H, B, switches, diodes, BJT, VBIC, JFET, MESFET,
  MOS levels 1, 2, 3, 6 and 9, VDMOS, BSIM3 (3.3) and BSIM4. Other types, for
  example transmission lines, SOI and HiSIM models and digital parts, get a new
  circuit for each sample.

`tests/unit/test_study_reuse.cpp` compares both ways bit for bit. A device type
may join the list only with a deck in that test.

Each netlist must contain exactly one analysis directive. Use separate batches
for different analyses. Nested `.step` is rejected. Text input uses `parse`
semantics. File input (`from_file=true`) resolves includes relative to the file.
Source and include files are read once when the batch starts. If they cannot
be read, every sample reports the same error.

## C++

```cpp
neospice::Simulator sim;
std::vector<neospice::SweepPoint> points(3);
for (int i = 0; i < 3; ++i) {
    points[i].parameters["rload"] = 1000.0 * (i + 1);
    points[i].temperature_celsius = 27.0 + 25.0 * i;
}
auto batch = sim.run_sweep("divider.cir", points, {.workers = 4}, true);
for (const auto& sample : batch.samples) {
    if (!sample.error.empty()) throw std::runtime_error(sample.error);
    auto v = std::get<neospice::DCResult>(sample.result->analysis).voltage("out");
}
```

`parameters` overrides **declared top-level `.param` names**, case-insensitively,
prior to dependency resolution and subcircuit expansion. Unknown names fail the
job. Multi-assignment cards and dependent expressions are preserved. Subcircuit
local parameters retain local scope. `device_values` instead changes a supported
primitive's value through the existing `Circuit::set_param` interface.
Temperature uses Celsius, unlike `Circuit::options.temp`, which uses Kelvin.
Process corners can use top-level parameters in model-card expressions.

## Python

```python
import neospice as ns

text = '''Divider
.param rload=1k
V1 in 0 6
R1 in out 1k
R2 out 0 {rload}
.op
.end
'''
batch = ns.sweep(text, [{"rload": 1000}, {"rload": 2000}], workers=2)

variation = ns.ParameterVariation()
variation.parameter = "rload"
variation.nominal = 1000
variation.spread = 50
variation.distribution = ns.VariationDistribution.Gaussian
mc = ns.monte_carlo(text, [variation], n=1000, seed=42, workers=4)
errors = [(i, s.error) for i, s in enumerate(mc.samples) if s.error]
if errors:
    raise RuntimeError(errors)
values = [s.result.dc.voltage("out") for s in mc.samples]
stats = ns.summarize_samples(values, lower=2.8, upper=3.2, bins=20)
print(stats.mean, stats.standard_deviation, stats.yield_fraction)
```

The Python calls release the GIL while the batch runs. A `SweepPoint` can be
passed instead of a dictionary for device-value or temperature overrides.
Sample/result references keep their owning batch alive.

## Randomness and statistics

Gaussian spread is absolute standard deviation. Uniform spread is absolute
half-width around nominal. No clipping is applied: an invalid sampled circuit
is a failed job, not a replacement draw. Optional correlation matrices are
symmetric positive semidefinite with unit diagonal and apply to Gaussian
parameters only. Perfect correlation and anticorrelation are supported.

Sampling and netlist expression random generators are seeded per job. Samples
and results are reproducible across worker counts for the same build and input.
C++ distribution implementations can differ between standard libraries, so
cross-platform bitwise identity is not promised. Input job order is part of the
seed mapping. The caller's expression RNG is not modified.
TRNOISE and TRRANDOM sources do not use the job seed: every sample starts from
the `.options seed=` of the netlist and sees the same noise.

`summarize_samples` accepts explicit finite scalar values. Standard deviation
uses `n-1` (zero for one sample). Yield counts values within inclusive limits.
Histograms span the data minimum/maximum, with the final bin including the
maximum. Constant data occupies the first bin with coincident bin edges.
Failed jobs must be handled explicitly before aggregation. Dropping failures
can bias yield estimates. Aggregate a chosen voltage, measurement or other
scalar from any supported analysis.

## Throughput compared with ngspice 47

`tools/run_study_benchmark.py` runs the same resistor sweep in two modes:

- **Device value:** neospice uses `device_values`; ngspice loops over `alter` and the
  analysis in a loaded circuit.
- **Parameter:** neospice uses `parameters`; ngspice loops over `alterparam`, `reset` and
  the analysis.

ngspice runs in one process, or in eight that each do a part of the samples. neospice runs
with one or eight workers. Seconds for 10,000 samples, median of five runs, version
0.3.1 on an Apple M3 Ultra:

| Study | What changes | neospice, 1 | ngspice, 1 | neospice, 8 | ngspice, 8 | Ratio, 8 |
|---|---|---:|---:|---:|---:|---:|
| RC pulse, `.tran` | device | 9.04 | 52.4 | 1.88 | 8.41 | 4.5× |
| THS4131, `.ac`, 81 points | device | 2.92 | 3.69 | 0.496 | 0.552 | 1.1× |
| LT1001, `.op`, 500 kB library | device | 0.269 | 0.492 | 0.074 | 0.125 | 1.7× |
| RC pulse, `.tran` | parameter | 10.4 | 53.5 | 1.97 | 8.67 | 4.4× |
| THS4131, `.ac`, 81 points | parameter | 4.12 | 4.75 | 0.682 | 0.695 | 1.02× |
| LT1001, `.op`, 500 kB library | parameter | 0.881 | 1.24 | 0.171 | 0.231 | 1.4× |

No sample failed, and the largest relative difference from the serial ngspice run is
1e-14 for neospice. [Evidence](evidence/ieee-access/2026-12-31-v0.3.1/README.md)

- Use `device_values` when you can. A sample that changes `parameters` needs a new circuit,
  which costs most when each solve is short.
- ngspice gains more from eight processes than neospice from eight threads, so
  the ratios are higher with one worker.
- On this host, ngspice transient runs slow each other down when 16 or more run at once.
  Do not use such a run as a baseline.
- `--per-process` adds ngspice with one process per sample. Do not quote a ratio against it
  as a ratio against ngspice's loop in one session.

To reproduce:

```sh
python3 tools/run_study_benchmark.py --build build --ngspice /path/to/ngspice \
  --kicad-models third_party/KiCad-Spice-Library/Models \
  --output study-run --samples 10000 --parallel 8
```

## Threads in one simulation

A sweep runs many simulations at the same time. One large simulation can also use
several threads:

```sh
neospice large.cir --threads 8
```

In C++ and Python, set `circuit.options.threads`. The default is one thread, and
the jobs of a sweep use one thread each.

- Diodes, BJTs, JFETs, VDMOS, MOS levels 1 and 3, BSIM3 (3.2 and 3.3), BSIM4 and
  BSIM4SOI are evaluated in groups. Other devices stay on the calling thread.
- A repeated factorization of AMD-LU works on independent parts of the
  elimination tree. AMD-LU is the solver of transient, AC and noise analyses with
  256 or more unknowns, and of linear operating points of that size.
- AC and noise analyses give each thread the next frequency. In a noise analysis the
  noise of the devices is also divided. Circuits with XSPICE code models
  keep their frequencies in order, because a code model keeps a state from one
  frequency to the next.
- The choice of pivots at a nonlinear operating point uses one thread.

Results have the same bits for any number of threads. Each group records its
additions to the matrix, and the calling thread adds them in the order of a
simulation with one thread. Each matrix column has the same operations in the same
order. Each frequency is factored with the pivots that one thread would use: when a
frequency needs new pivots, the results after it are dropped and computed again.

Elapsed simulation time in milliseconds on an Apple M3 Ultra (best of three to seven runs):

| Circuit | 1 thread | 2 | 4 | 8 |
| --- | ---: | ---: | ---: | ---: |
| 10,000 BSIM4 transistors, transient | 3,571 | 2,692 | 1,714 | 1,351 |
| 10,000-diode grid, transient | 2,101 | 1,648 | 1,294 | 1,180 |
| 48×48 diode-RC grid, transient | 289 | 233 | 186 | 182 |
| 48×48 diode-RC grid, AC | 78 | 56 | 45 | 39 |
| 48×48 diode-RC grid, noise | 118 | 80 | 62 | 54 |
| 48×48 RC grid, AC | 52 | 32 | 23 | 18 |
| 24×24 diode-RC grid, transient | 54 | 51 | 50 | 50 |

Small circuits do not gain, and a load or factorization that is too short stays on
one thread. So does a short factorization that comes long after other threaded work:
the helper threads sleep after 200 µs, because waiting cores slow down the working
one, and to wake them takes longer than they would save. More than eight threads gave little or nothing here. For many samples
of a small circuit, use a sweep.

## Concurrency scope

Built-in migrated node scratch storage and HiSIM scratch variables are isolated
per thread. The BSIM4, BSIM4v5, BSIM4v6 and BSIM4v7 model-check logs (`bsim4.out`,
`bsim4v5.out`, `bsim4v6.out`, `bsim4v7.out`)
are not serialized. Threads that write a model-check log at the same time can
overwrite each other's file, so the file is not a per-job history. Console diagnostics may interleave.
Do not mutate the global device registry, process environment, simulator
configuration or a shared circuit while other threads use them. This API owns
its job circuits. It does not make concurrent operations on one circuit safe.
External math libraries can oversubscribe the machine with nested parallelism.
Measure suitable worker counts for your workload.

## Reproducibility check

`neospice_study_repro` hashes every sample's full result: all node voltages at
every time or frequency point, plus the sample's parameter values or error. It
runs each Monte Carlo batch twice at 1, 2, 4, 8, 16 and 24 workers and compares
every batch with the first, bit for bit. With `standalone`, it also re-parses
the netlist with each sample's parameter values on one thread, simulates it,
and compares that result too.

```sh
cmake -S . -B build -DNEOSPICE_BUILD_SWEEP_STRESS=ON
cmake --build build --target neospice_study_repro
cd tests/stress/repro
../../../build/neospice_study_repro ths_ac.cir rf 1000 10 1000 standalone
../../../build/neospice_study_repro rc_agauss.cir - 0 0 1000
../../../build/neospice_study_repro ths_ac.cir @rf1 1000 10 1000 standalone
```

`@rf1` draws values for the device `rf1` in place of a `.param`, so that the
samples of a worker share one circuit.

Results of version 0.3.1 on an Apple M3 Ultra (macOS), 1,000 samples per workload. The
`.param` rows build a circuit per sample; the device rows reuse the circuit of each worker.

| Netlist | Randomness | Bit-identical batches | Standalone mismatches |
|---|---|---:|---:|
| `lt1001_op.cir` (500 kB vendor library, `.op`) | `.param`; device `@r2` | 12 of 12; 12 of 12 | 0; 0 |
| `ths_ac.cir` (THS4131, `.ac`) | `.param`; device `@rf1` | 12 of 12; 12 of 12 | 0; 0 |
| `rc_tran.cir` (`.tran`) | `.param`; device `@r1` | 12 of 12; 12 of 12 | 0; 0 |
| `rc_agauss.cir` (`.tran`) | netlist `agauss()` only | 12 of 12 | not run |

[Evidence](evidence/ieee-access/2026-12-31-v0.3.1/README.md)

Results do not depend on worker count or scheduling. A sample run alone
matches the same sample run inside a parallel batch. The standalone check is
not run for `rc_agauss.cir`, because its random values come from per-job
expression seeds that a standalone parse does not reproduce. This measurement
covers one build and platform. As noted above, other standard libraries can
draw different values.

## Race-test harness

The standalone harness does not link ngspice or need GoogleTest. It compares 32
serial and eight-worker temperature points for 19 built-in device fixtures.

```sh
cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug \
  -DNEOSPICE_BUILD_TESTS=OFF -DNEOSPICE_BUILD_CLI=OFF \
  -DNEOSPICE_BUILD_SWEEP_STRESS=ON -DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=TRUE \
  -DCMAKE_CXX_FLAGS='-O1 -g -fsanitize=thread' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=thread -no-pie'
cmake --build build-tsan -j8
TSAN_OPTIONS=halt_on_error=1 ./build-tsan/neospice_sweep_stress tests/circuits
```

`-no-pie` addresses sanitizer mapping conflicts on the development Linux host.
Other platforms may need different flags.
ThreadSanitizer can fail before execution with `unexpected memory mapping`.
An initialization failure is not a passing test.
A completed development run reported no races across these 19 fixtures.
This result does not certify every model option.
