# neospice 0.3

## 0.3.1

`python -m pip install neospice==0.3.1`

- **Faster studies:** `sweep` and `monte_carlo` no longer pass through the text of
  a library for each sample. Samples that change only device values or the
  temperature run on one circuit per worker when its device types can restart
  exactly. Results have the same bits as in 0.3.0 and do not depend on the number
  of workers. See [parallel studies](parallel-studies.md).
- **Faster loading** of files with many subcircuits.
- Node names and parameters with the same name in behavioral sources, and the
  `vol=` and `cur=` forms.

## 0.3.0

This beta release adds digital and mixed-signal simulation and every device
model of a default ngspice 47 build. Version 1.0 is reserved for stable APIs.

### Install

`python -m pip install neospice==0.3.0`

- Python 3.10 to 3.14.
- Wheels for Linux x86_64 and aarch64, and for macOS 15 or later on Apple Silicon.
  0.2.0 supported macOS 14. On macOS 14 and Intel Macs, build from
  [source](building.md).
- There are no Windows wheels.

[Circuit Lab](https://razorback16.github.io/neospice/) runs in the browser
without an installation.

### Highlights

- **Digital and mixed-signal:** the XSPICE digital and analog code models,
  analog/digital bridges and PSpice `U` primitives, with ngspice 47's event
  semantics. Python gives the digital results in `events` and
  `transient_events`.
- **Device models:** BSIM1, BSIM2, BSIM3 3.0/3.1, BSIM4 4.5/4.6, the BSIM3SOI
  family, SOI3, MESA, MOS6, HiSIM_HV 1.x, HICUM 2, and the URC, TXL and CPL
  lines. VDMOS and diodes have self-heating.
- **Sources and netlists:** `TRNOISE` and `TRRANDOM`, text parameters, `.if`
  blocks, binned MOS models, and the `rshunt` and `cshunt` options.
- **Agreement with ngspice 47:** the operating points of the KiCad model corpus
  have no unexplained mismatch. The
  [results](kicad-experiment.md#recorded-experiments) list the 11 known
  differences apart.

The [changelog](../CHANGELOG.md) has the full list.

### Behavior to know when you upgrade

- Input that 0.2.0 ignored is now refused with an error, for example `.control`
  blocks, unknown source parameters and unsupported model versions.
- Results can differ from 0.2.0, because the device models are migrated again
  from ngspice 47.
- A netlist that starts an external program (`d_process`) or loads a library
  (`d_cosim`) runs only after `set_allow_external_code(True)`.

### Limits

- The Python circuit builder has no methods for XSPICE, digital, U, Y or P
  devices. Give them as netlist text (`parse`) or a file (`load`).
- Not implemented: Verilog-A models, the CIDER devices, RF ports, `.control`
  scripts and `.disto`.
- The [support matrix](support-matrix.md) shows which device and analysis
  combinations are verified against ngspice 47. Passing tests do not certify
  other models, parameters or circuits.
