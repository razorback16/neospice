# File-backed model fixtures (task 6.7)

`d_source`, `d_state` and `d_ram` in `.op`, `.dc` and `.tran`. Decks are in this
directory, data files beside them (`*.txt`, `*.in`, `test/`), goldens in
`goldens/`. `decks.ndjson` is the deck list for `tools/check_trace_build.py`
(field `data_files`: copied at the same relative path beside `in.cir`, so
`Infile_Path` is `"."` for both simulators; `warm` on the `.dc` decks, D3;
`eprint`: the digital nodes of the deck).

```
python3 tools/check_trace_build.py --deck-list tests/circuits/mixed_signal/models/file_sources/decks.ndjson \
  --reference-cli third_party/ngspice47-reference/cli/bin/ngspice \
  --trace-cli third_party/ngspice47-trace/cli/bin/ngspice --work <scratch> \
  --traces tests/circuits/mixed_signal/models/file_sources/goldens \
  --text-goldens tests/circuits/mixed_signal/models/file_sources/goldens
```

Check:

```
python3 tools/compare_transient_reference.py --cli build/neospice \
  --dir tests/circuits/mixed_signal/models/file_sources
```

Status at task 6.7 (neospice `.dc` of event circuits arrives in wave 4, the
`--eprint` option in task 6.12). Run without the `*.eprint.*` goldens, which
need `--eprint`: 26 `exact_match` (every `.op` and `.tran` deck, exit 0 and
the read-error decks that continue), 5 `analysis_failure_parity` (the `d_state`
exit-1 decks) and 3 `mismatch` with reason `neospice_failed`: `dsrc_dc`,
`dstate_dc`, `dram_dc`. The `.dc` comparison, the `eprint` comparison and the
`dsrc_env_*` set below are left to the phase gate (6.14).

## `.dc` decks

Goldens exist (cold and warm); the comparison waits for the event DC driver.

| Deck | What it shows |
|---|---|
| dsrc_dc | a d_source bit and a swept level through an adc_bridge meet in a d_and |
| dstate_dc | d_state reads its file in a sweep; TIME stays 0, so the reset-state outputs hold at every point |
| dram_dc | the select line follows the sweep through an adc_bridge: outputs go from Uz to the STRONG `ic` value |

## `d_source` (`xspice/icm/digital/d_source/cfunc.mod`)

| Deck | What it shows |
|---|---|
| dsrc_basic_tran / _op | table beside the deck; every strength `s r z u`; rows applied 1e-10 early with delay 1e-10; `.op` takes the time-0 row |
| dsrc_subdir_tran / _op | `input_file="./test/dsrc_sub.txt"`, three outputs |
| dsrc_missing_tran / _op | missing file: `cannot open file`, the loading error, "will return only its initial state"; the run continues and the outputs keep their load defaults |
| dsrc_boundary_tran | rows at 19.95n and at `tstop` = 20n, one queued past `tstop` |
| dsrc_nodc_tran / _op | no time-0 row: `Uu` until the first row |
| dsrc_depth0_tran / _op | table without data rows (plan D9, `docs/evidence/mixed-signal/phase6-defects/README.md` item 5): outputs `Uu`, no event queued, exit 0 |
| dsrc_badwidth_tran, dsrc_badtime_tran, dsrc_badbit_tran | read errors 2, 3 and 4: message text, the run continues |

## `d_state` (`xspice/icm/digital/d_state/cfunc.mod`)

The clock, `up` input and reset come from a `d_source` stimulus
(`dstate_stim.txt`).

| Deck | What it shows |
|---|---|
| dstate_counter_tran / _op | 2-bit up/down counter, reset at 80n |
| dstate_resetstate_tran | `reset_state=2` |
| dstate_noreset_tran | reset port `NULL` |
| dstate_suffix_tran | `1K` in a next-state token is 1: this file's number reader scales only a lower-case suffix |
| dstate_noncontig_tran | non-contiguous state: the ordering message, the run continues |
| dstate_missing_tran / _op | missing file: `failed to open state file`, `cm_cexit(1)`; ngspice prints `ERROR: fatal error in ngspice, exit(1)` and exits 1 |
| dstate_badtokens_tran, dstate_badout_tran, dstate_badin_tran | token count, unknown output token (`9s`), unknown input value (`q`): the file's messages, `state file was not read successfully`, exit 1 |

neospice's CLI prints the model messages, `ERROR: fatal error in ngspice,
exit(1)` and exits 1 for each exit-1 deck. The comparison tool classifies them
`analysis_failure_parity`. The goldens of these decks have no `*.history.jsonl.gz`
(the run ends before any history exists; an empty file would break the
trace-writer round trip) and a trace that stops at the exit.

## `d_ram` (`xspice/icm/digital/d_ram/cfunc.mod`)

`read_delay=1n` in every deck (the default 100n lies past `tstop`).

| Deck | What it shows |
|---|---|
| dram_ic2_tran, dram_ic0_tran, dram_ic1_tran | write, read, deselect at 60n, an unknown address at 80n (reads `Us`) and a write to it at 90n (the whole ram goes unknown); unwritten words read `ic` |
| dram_ic1_op, dram_ic0_op | `.op` selected (STRONG `ic`) and deselected (`Uz`) |
| dram_select_tran | two select lines with `select_value=2` |

## `env/` (own set: needs `NGSPICE_INPUT_DIR`)

`dsrc_env_tran` and `dsrc_env_op` name a file that exists only in `envdir/`.
Goldens in `env/goldens` were made with `NGSPICE_INPUT_DIR=<this directory>/envdir`
(absolute) in the environment of `tools/check_trace_build.py --deck-list
env/decks.ndjson`; the comparison needs the same variable:

```
NGSPICE_INPUT_DIR=$PWD/tests/circuits/mixed_signal/models/file_sources/envdir \
  python3 tools/compare_transient_reference.py --cli build/neospice \
  --dir tests/circuits/mixed_signal/models/file_sources/env
```

Both are `exact_match` with it. The variable is not set for the other decks: a
`d_source` file found beside the deck never reaches it.
