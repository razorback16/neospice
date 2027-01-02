# Changelog

Notable changes per release. Dates are year-month-day.

## Unreleased

### Added

- Several threads in one simulation: `--threads` on the command line and
  `options.threads` in C++ and Python. They evaluate the common diode, BJT, JFET,
  MOSFET and VDMOS models and repeat the matrix factorization of circuits with 256
  or more unknowns, and AC and noise analyses divide their frequencies among the
  threads. Results have the same bits for any number of threads. The default is
  one. See [Threads in one simulation](docs/parallel-studies.md#threads-in-one-simulation).

### Changed

- Raw files name two kinds of vectors as ngspice 47 does. **Scripts that read them by
  name may need a change.** The scale of a DC sweep is `v(v-sweep)`, `i(i-sweep)`,
  `temp-sweep` or `res-sweep`; it had the name of the source. The current of a device
  in a nested call of a `.subckt` that is defined inside the caller is
  `i(v.x1.v.x2.v1)`, also in the results of C++, Python and JavaScript; it was
  `i(v.x1.x2.v1)`. `DCSweepResult::sweep_var` still has the name of the source.
- A `.disto` card stops the run with `UnsupportedInputError`. It was ignored without a
  message.
- Operating points of large nonlinear circuits are faster: six to eight times for
  a grid of 10,000 diodes and for 10,000 BSIM4 transistors. The default solver picks
  pivots on compact arrays instead of linked lists, and repeats a factorization from
  contiguous arrays. Pivots and results have the same bits as before.
- Transient, AC and noise analyses of large circuits are faster. AMD-LU updates a
  column with several neighbouring columns at once when they have the same rows. An AC
  analysis of a 48×48 diode-RC grid takes less than half the time, and a transient
  analysis of a 10,000-diode grid too. Results have the same bits as before.
- Circuits with BSIM3 and BSIM4 transistors are faster, for example inverter chains
  by 10 to 20 percent. A load takes its last results again when its inputs have the
  same bits, and leaves out leakage currents whose coefficients are zero. Results
  have the same bits as before.
- Netlists load faster: a file with 40,000 elements takes about a third less time. The
  circuit and its results are the same.
- AC, noise, pole-zero and transfer function analyses of large circuits with
  semiconductors start faster. Each device filled an array as large as the circuit
  before the analysis; now they share one. Results have the same bits as before.

## 0.3.1 (2027-01-01)

Faster studies and faster loading of large libraries. See the
[0.3 release notes](docs/release-0.3.md).

### Added

- Circuit Lab: logic gates, a D flip-flop and a voltage-controlled switch, logic
  probes and logic traces, and a flip command.
- Circuit Lab: nine more examples. Four are analog (differential pair, push-pull
  stage, triangle generator, buck converter) and five are mixed-signal (edge
  detector, counter with R-2R converter, 555-style timer, sigma-delta modulator,
  flash ADC).
- WebAssembly: `dc()` and `transient()` return the states of digital nodes in
  `digital`.
- The `vol=` form of `E` sources and the `cur=` form of `G` sources.

### Changed

- Studies with a large library are much faster. `run_sweep` no longer passes
  through the text of the library for each sample. Samples that change only
  device values or the temperature run on one circuit per worker, when each of its
  device types can restart exactly. The results have the same bits as before, for
  any number of workers. See [parallel studies](docs/parallel-studies.md).
- Files with many subcircuits load faster in PSpice mode.
- The topology check, and its messages, run once per circuit. Repeated solves
  (`re_solve`, `re_solve_ac`) are faster, most of all for large linear circuits.
- Circuit Lab runs an example when it is opened, keeps the circuit clear of the
  toolbar and the captions, and routes new wires around symbols and other nets.

### Fixed

- Threads that set up VBIC, BSIM3SOI-DD or BSIM3SOI-FD devices at the same time
  wrote to a shared variable. No result used it.
- Python: `status.convergence_method` no longer raises for an operating point found
  by OPtran or variable-gain homotopy.
- A node with the name of a parameter works in every behavioral `B`, `E` and `G`
  source. The parameter's value replaced the node name, also in subcircuits.
- Circuit Lab: opening a circuit no longer counts as an edit. Only changed circuits
  join the saved list, and unedited copies saved earlier are removed from it.
- Circuit Lab: frequency-axis labels, repeated trace colors, and labels and wires
  drawn over each other in the examples.

## 0.3.0 (2026-12-28)

Digital and mixed-signal simulation, and every device model of a default ngspice
47 build. See the [0.3.0 release notes](docs/release-0.3.md).

### Added

- Digital and mixed-signal simulation with ngspice 47's event semantics: XSPICE
  `A` cards with 32 digital and 4 real-valued code models, analog/digital
  bridges (explicit and automatic) and PSpice `U` primitives, in `.op`, `.dc`,
  AC, noise, transient, `.tf` and `.sens`.
- The XSPICE analog code models of ngspice 47 on `A` cards, with its integration,
  truncation error, convergence test and noise sources: `gain`, `summer`, `mult`,
  `divide`, `limit`, `climit`, `ilimit`, `hyst`, `slew`, `int`, `d_dt`, `pwl`,
  `multi_input_pwl`, `xfer`, `s_xfer`, `sine`, `square`, `triangle`, `oneshot`,
  `delay`, `pwlts`, `filesource`, `ota`, `astate`, `aswitch` and `pswitch`.
- The XSPICE part models `capacitoric`, `inductoric`, `core`, `lcouple`,
  `cmeter`, `lmeter`, `memristor`, `potentiometer`, `seegen`, `sidiode` and
  `zener` on `A` cards.
- The XSPICE digital models `d_process` (an external program) and `d_cosim` (a
  shared library, used for Verilog and VHDL blocks). Both are off by default:
  allow them with `--allow-external-code`, or `set_allow_external_code` in C++
  and Python.
- `&&` and `||` in behavioral and parameter expressions.
- A deck file with a blank first line has an empty title. Its first card is read.
- A negative AC magnitude (`ac=-1`) works on macOS.
- Behavioral sources round numbers and sums as ngspice 47 does, so long runs of
  oscillators with formula-defined parts stay in phase with it.
- Automatic bridges take `vcc` and `family` from the subcircuit around the node,
  and family bridges defined in a `.subcir` file.
- The XSPICE `table2d` and `table3d` lookup-table models, the transmission-line
  models `mlin`, `tline`, `cpline`, `cpmlin` and `msopen`, and `spice2poly` on
  `A` cards. With them every code model of ngspice 47's analog libraries runs.
- The uniform RC line: a `U` card with a `URC` model.
- The single lossy line: a `Y` card with a `TXL` model.
- Coupled lossy lines: a `P` card with a `CPL` model, up to 8 lines.
- Event results in C++ and Python, and the CLI options `--events`, `--eprint`
  and `--event-trace`.
- AMD-ordered sparse LU, selected for linear circuits, transient stepping, AC
  and noise at 256 or more unknowns, with a port of the SuiteSparse AMD ordering.
- The MESA model (Z card, NMF/PMF `LEVEL` 2, 3 and 4, `src/devices/mesa`), with its
  internal resistance nodes, `TD`, `TS` and `DTEMP`, and the frequency-dependent
  output conductance of the AC load. As in ngspice 47 it has no noise routine.
  A MESA element line rejects `IC=`, `TEMP=`, `AREA` and an unlabeled value, as 47 does.
- The SOI3 model (STAG, LEVEL=60, `src/devices/soi3`): the six-terminal SOI MOSFET
  (drain, front gate, source, back gate, body, thermal node) with self-heating of up
  to five thermal time constants, impact ionisation, the parasitic BJT and the
  noise model of ngspice 47. An instance with fewer than six terminals is
  refused, as 47 aborts on it.
- The MOS6 model (LEVEL=6, `src/devices/mos6`). As in ngspice 47 it has no AC
  or noise routine.
- The BSIM1 model (LEVEL=4, `src/devices/bsim1`), with AC and noise. 47's
  channel and flicker noise read two state-vector offsets as gm and cd; neospice
  uses the values. `IC=` on an element line is refused, as in 47.
- The BSIM2 model (LEVEL=5, `src/devices/bsim2`), with AC and noise. Its
  noise has the BSIM1 defect in 47 and is handled the same way. `IC=` on an
  element line is refused, as in 47.
- The BSIM3 3.0 and 3.1 models (`BSIM3v0`, `BSIM3v1`), used for VERSION 3.0 and 3.1.
- The older SOI MOSFETs of ngspice 47: `B3SOIPD` (LEVEL=57, BSIMPD 2.2.3),
  `B3SOIFD` (LEVEL=55, BSIMFD 2.1) and `B3SOIDD` (LEVEL=56, BSIMDD 2.1), with
  four to seven terminals bound as `inp2m.c` binds them, self-heating with
  `shmod=1`, `ic` vectors of up to five values, AC and noise.
- The BSIM4 4.5.0 model (`BSIM4v5`), used for VERSION 4.0 to 4.5 and for
  LEVEL=8 models in PSpice mode.
- The BSIM4 4.6.4 model (`BSIM4v6`), used for VERSION 4.6.
- VDMOS AC and noise analysis.
- Self-heating of the VDMOS and of the diode (instance flag `thermal`), with the
  optional nodes `tj` and `tcase` (VDMOS) and `tj` (diode), in every analysis.
- The random source waveforms `TRNOISE` and `TRRANDOM` on V and I cards, with
  the generators of ngspice 47 and `.options seed=`.
- Parameters that hold strings (`.param tab="0001"`), on X and `.subckt` cards
  and in the subcircuit body.
- Parameter expressions on analysis cards (`.tran 1u {tt}`).
- The options `rshunt`, `cshunt` and `epsmin`, and `ramptime` in circuits without event
  instances, as in ngspice 47. `bypass` gives a warning that it is ignored.
- The `.noise` points-per-summary value in raw files, with a vector for each
  noise generator of R, D, Q, J, Z, S, W, MOS1, MOS2, MOS3, MOS9, BSIM3 and
  VDMOS devices.
- Binned MOS models: an M card can name `nch` for models `nch.1`, `nch.2`, ...
  with `LMIN`, `LMAX`, `WMIN` and `WMAX`.
- The HiSIM_HV 1.x model (`HiSIMHV1`), used for LEVEL=73 with VERSION 1.1 or
  1.2.
- The HICUM level 2 bipolar model (`src/devices/hicum2`), used for NPN and PNP
  models with LEVEL=8, with self-heating, excess phase and noise.
- `.if`/`.elseif`/`.else`/`.endif` blocks and PSpice `OPTIONAL:` subcircuit nodes.
- Two fuzzing targets for the netlist front end.

### Changed

- The macOS wheels need macOS 15 or later (Apple Silicon); 0.2.0 needed macOS 14.
- The source distribution leaves out the recorded evidence (`docs/evidence`) and
  the paper.
- A transient whose operating point needs OPtran starts from the state of OPtran's
  last point, as in ngspice 47; it started from an older one. OPtran takes 47's
  default step and final time in every circuit.
- The Gear coefficients come from the elimination of 47's `NIcomCof` and the terms
  are summed in its order. `method=gear` runs of the tested R, L, C, diode, BJT and
  MOSFET circuits equal 47's bit for bit.
- The transient continues with the matrix of its operating point, and each
  analysis of a deck with that of the analysis before it (pivot order and
  fill-ins), as ngspice 47 does.
- A HiSIM_HV card with six nodes passes the sixth as the temperature node, and
  HiSIM_HV with `CONQS=1` runs in a transient.
- Device models are migrated again from the ngspice 47 source, including the
  diode, BJT, VBIC, JFET, MOS, BSIM, BSIMSOI, HiSIM2 and VDMOS models.
- Operating-point recovery, transient step control, E/G `TABLE` and `FREQ`
  sources, and PSpice `VSWITCH` and `ISWITCH` models follow ngspice 47.
- Sweep samples share one parsed netlist.
- Faster loading and device evaluation, and AMD-ordered LU pivots weighted by
  row, which lets more factorizations reuse the previous pivot order.
- The deck must be UTF-8, as in ngspice 47.
- A defective line at the top level of a library file gives a warning when the
  simulated circuit does not need it.

### Fixed

- Parameter expressions are evaluated on `.options` cards, where they were ignored
  (`.options temp={t}` ran at 27 C). `.opt` cards are read, and `.temp` wins over
  `.options temp`.
- `.options` values with blanks around `=` or in double quotes (`reltol = 1e-4`,
  `method = gear`) are read; they were ignored without a message.
- A CPL model is read when a `.param` has the name `r`, `l`, `g` or `c`; it was refused.
- A `.param` with `TEMPER` and spaces outside braces
  (`.param g = 1 + (TEMPER/27 - 1)*{f}`) follows the temperature; it was evaluated
  at 27 C.
- `TEMPER` expressions work on the models of A devices. On D, Q, M and other models
  the value has the six digits that ngspice 47 gives it.
- A number after a keyword of a D card, and in PSpice mode a third node without
  `thermal`, are refused as in ngspice 47.
- `.temp` with a parameter expression (`.temp {t}`) is evaluated; it was ignored
  without a message and the circuit ran at 27 C. Text that ngspice 47 does not
  accept (`.temp 80c`) gives its warning and 27 C.
- AC, noise and pole-zero analysis of a circuit with a node that no element uses,
  for example the thermal node of a VBIC device without self-heating, stopped
  with a singular matrix. The node is 0, as in ngspice 47.
- `Circuit.D`, `Q`, `J` and `M` find the models of a file read with
  `Circuit.include`.
- Expressions in braces on a top-level D, J, M, Q or Z card (`w={2*w0}`) are
  evaluated; they were refused as invalid numbers.
- `ac=1`, `pulse=0 1 ...` and the same forms of the other source vectors, blanks
  around `=` on top-level X cards, `&&` and `||` in B sources, and bare node
  names on `.save` are read as in ngspice 47.
- The BSIM3 3.3 flicker noise of `NOIMOD` 2, 3 and 6 uses ngspice 47's electron
  charge; it was off by about 1e-9.
- Unsupported input that was ignored is now refused with an error, for example
  `.control` blocks, unsupported model versions and unknown source parameters.
- The brackets of a PSpice substrate node (`Q1 c b e [sub] model`) are removed
  before subcircuit expansion and only in PSpice mode, as in ngspice 47.
- Noise analysis starts from the pivot order of the operating point, as AC and
  ngspice 47 do. Ill-conditioned circuits lost digits of the gain.
- A BSIM3 VERSION text that holds "default" and starts with 3.1 or 3.2 now
  selects BSIM3 (3.3), as in ngspice 47, not BSIM3v0, BSIM3v1 or BSIM3v32.
- A BSIM4 4.8 model with a fatal parameter now stops the run, as in ngspice 47.
- Eight defects found by fuzzing.

## 0.2.0 (2026-10-06)

Circuit Lab, parallel studies, adjoint gradients and incremental solves. See the
[0.2.0 release notes](docs/release-0.2.md).

## 0.1.0

First release on PyPI.
