#!/usr/bin/env python3
"""Reproduce the phase 6 reference-defect evidence on the unpatched ngspice 47 CLI.

Runs every deck of this directory in the modes listed in CASES and writes one
text file per run to docs/evidence/mixed-signal/phase6-defects/reference/
(--write), or compares the runs with those files (default; exit status 1 on a
difference).  See docs/evidence/mixed-signal/phase6-defects/README.md.

Modes, each in a fresh directory with the deck copied to in.cir, its data files
beside it, and HOME pointing there (no user .spiceinit):

  batch   ngspice -n -D ngbehavior=psa -b in.cir -r op.raw
  eprint  the deck with `.control / run / eprint NODES / .endc` before .end,
          run without -r (batch -r calls EVTdiscard, main.c:1566-1570)
  warm    as eprint, with `tran 1n 2n` before `run` (the warm oracle of D3)
  gdb     the batch invocation under gdb with a probe from gdb/; only the
          probe's `GDB|` lines are kept
  warmgdb the deck with `.control / tran 1n 2n / run / .endc` under gdb
  layout  gdb without running: struct field offsets

Logs are normalized with tools/deterministic_output.normalize_log; raw files
are decoded to plot names, variable names and values (repr of each double;
complex values as real, imaginary pairs, with the frequency's uninitialised
imaginary slot written as 0.0).

Needs NGSPICE47_ROOT (the pinned reference) and gdb with Python.
"""

import argparse
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[4]
sys.path.insert(0, str(REPO / 'tools'))
from deterministic_output import normalize_log  # noqa: E402

EVIDENCE = REPO / 'docs' / 'evidence' / 'mixed-signal' / 'phase6-defects' / 'reference'
BATCH_ARGS = ['-n', '-D', 'ngbehavior=psa', '-b', 'in.cir', '-r', 'op.raw']
CONTROL_ARGS = ['-n', '-D', 'ngbehavior=psa', '-b', 'in.cir']

TRUNC_NODES = ['d1', 'd2']
CASES = [
    # D3: hybrid truncation
    ('hybrid_trunc_pos', 'batch', None),
    ('hybrid_trunc_pos', 'eprint', TRUNC_NODES),
    ('hybrid_trunc_pos', 'warm', TRUNC_NODES),
    ('hybrid_trunc_pos', 'gdb', 'hybrid_calls.py'),
    ('hybrid_trunc_pos', 'warmgdb', 'hybrid_calls.py'),
    ('hybrid_trunc_neg', 'batch', None),
    ('hybrid_trunc_neg', 'eprint', TRUNC_NODES),
    ('hybrid_trunc_neg', 'warm', TRUNC_NODES),
    ('hybrid_trunc_neg', 'gdb', 'hybrid_calls.py'),
    ('hybrid_trunc_dc_op', 'batch', None),
    ('hybrid_trunc_dc_op', 'eprint', TRUNC_NODES),
    ('hybrid_trunc_dc_op', 'warm', TRUNC_NODES),
    ('hybrid_trunc_dc_op', 'gdb', 'hybrid_calls.py'),
    ('hybrid_trunc_dc_op', 'warmgdb', 'hybrid_calls.py'),
    ('hybrid_trunc_op_only', 'batch', None),
    ('hybrid_trunc_op_only', 'eprint', TRUNC_NODES),
    ('hybrid_trunc_op_only', 'gdb', 'hybrid_calls.py'),
    ('hybrid_trunc_dc_noise', 'batch', None),
    ('hybrid_trunc_dc_noise', 'eprint', TRUNC_NODES),
    ('hybrid_trunc_dc_noise', 'warm', TRUNC_NODES),
    ('hybrid_trunc_dc_noise', 'gdb', 'hybrid_calls.py'),
    ('hybrid_trunc_dc_noise', 'warmgdb', 'hybrid_calls.py'),
    ('hybrid_trunc_noise_only', 'batch', None),
    ('hybrid_trunc_noise_only', 'eprint', TRUNC_NODES),
    ('hybrid_trunc_noise_only', 'gdb', 'hybrid_calls.py'),
    # D4: resistance sweep label
    ('rsweep_label_tce', 'eprint', ['d1']),
    ('rsweep_label_tce', 'gdb', 'dc_save_labels.py'),
    ('rsweep_label_default', 'eprint', ['d1']),
    ('rsweep_label_default', 'gdb', 'dc_save_labels.py'),
    ('res_struct_layout', 'layout', [
        '(long) &((RESinstance *) 0)->RESresist',
        '(long) &((RESmodel *) 0)->REStempCoeffe',
    ]),
    # D4: OPtran label
    ('optran_label', 'batch', None),
    ('optran_label', 'eprint', ['d1']),
    ('optran_label', 'gdb', 'dc_save_labels.py'),
    ('optran_label_control', 'batch', None),
    ('optran_label_control', 'eprint', ['d1']),
    ('optran_label_control', 'gdb', 'dc_save_labels.py'),
    # U3: AC and noise operating point failure
    ('op_fail', 'batch', None),
    ('op_fail', 'gdb', 'evtop_return.py'),
    ('ac_op_fail', 'batch', None),
    ('ac_op_fail', 'gdb', 'evtop_return.py'),
    ('noise_op_fail', 'batch', None),
    ('noise_op_fail', 'gdb', 'evtop_return.py'),
    # D9: d_source with depth 0
    ('dsource_depth0', 'batch', None),
    ('dsource_depth0', 'eprint', ['d1', 'd2']),
    ('dsource_depth0', 'gdb', 'dsource_read.py'),
    # real_to_v gain on the interpolation term only
    ('rtv_gain_const', 'batch', None),
    ('rtv_gain_const', 'eprint', ['r']),
    ('rtv_gain_const', 'gdb', 'real_to_v_calls.py'),
]
DATA_FILES = {'dsource_depth0': ['dsource_depth0.txt']}


def shown(path):
    """A path relative to the repository when it is inside it (`--out` may
    point elsewhere)."""
    try:
        return path.relative_to(REPO)
    except ValueError:
        return path


def decode_raw(path):
    """Binary ngspice raw file -> plot names, variables and every value."""
    data = path.read_bytes()
    out, pos = [], 0
    while pos < len(data):
        mark = data.find(b'Binary:\n', pos)
        if mark < 0:
            break
        header = data[pos:mark].decode()
        nvar = int(re.search(r'No\. Variables: (\d+)', header).group(1))
        npts = int(re.search(r'No\. Points: (\d+)', header).group(1))
        width = 2 if 'complex' in re.search(r'Flags: (.*)', header).group(1) else 1
        names = re.findall(r'^\t\d+\t(\S+)', header, re.M)
        count = nvar * npts * width
        values = struct.unpack(f'<{count}d', data[mark + 8:mark + 8 + 8 * count])
        out.append(f"plot: {re.search(r'Plotname: (.*)', header).group(1)}")
        out.append('variables: ' + ' '.join(names))
        for p in range(npts):
            row = list(values[p * nvar * width:(p + 1) * nvar * width])
            if width == 2:
                # ngspice writes the imaginary slot of the reference column
                # (frequency) uninitialised (frontend/outitf.c:685-686).
                row[1] = 0.0
            out.append(' '.join(repr(v) for v in row))
        pos = mark + 8 + 8 * count
    return '\n'.join(out) + '\n'


def deck_with_control(deck_text, lines):
    kept = []
    for line in deck_text.splitlines():
        if re.match(r'\s*\.end\s*$', line, re.I):
            break
        kept.append(line)
    return '\n'.join(kept + ['.control'] + lines + ['.endc', '.end']) + '\n'


def run_case(cli, case_id, mode, extra):
    if mode == 'layout':
        cmd = ['gdb', '-q', '-batch', '-nx']
        for expr in extra:
            cmd += ['-ex', f'printf "GDB| {expr} = %ld\\n", {expr}']
        proc = subprocess.run(cmd + [str(cli)], capture_output=True, text=True)
        lines = [ln for ln in proc.stdout.splitlines() if ln.startswith('GDB|')]
        return '# gdb static: ' + ' ; '.join(extra) + '\n' + '\n'.join(lines) + '\n'
    deck = HERE / f'{case_id}.cir'
    text = deck.read_text()
    run_dir = Path(tempfile.mkdtemp(prefix=f'{case_id}.{mode}.'))
    try:
        for name in DATA_FILES.get(case_id, []):
            shutil.copy(HERE / name, run_dir / name)
        env = dict(os.environ, HOME=str(run_dir))
        env.pop('NGSPICE_EVT_TRACE', None)
        header = [f'# deck: {deck.relative_to(REPO)}']
        if mode in ('batch', 'gdb'):
            (run_dir / 'in.cir').write_text(text)
            args = BATCH_ARGS
        else:
            if mode == 'warmgdb':
                control = ['tran 1n 2n', 'run']
            else:
                control = ['run', 'eprint ' + ' '.join(extra)]
            if mode == 'warm':
                control = ['tran 1n 2n'] + control
            (run_dir / 'in.cir').write_text(deck_with_control(text, control))
            args = CONTROL_ARGS
            header.append('# appended before .end: .control / ' + ' / '.join(control) + ' / .endc')
        if mode in ('gdb', 'warmgdb'):
            probe = HERE / 'gdb' / extra
            cmd = ['gdb', '-q', '-batch', '-nx', '-x', str(probe), '--args', str(cli)] + args
            header.append(f'# gdb probe: {probe.relative_to(REPO)}')
        else:
            cmd = [str(cli)] + args
        header.append('# args: ' + ' '.join(args))
        proc = subprocess.run(cmd, cwd=run_dir, env=env, stdin=subprocess.DEVNULL,
                              capture_output=True, timeout=300)
        stdout = proc.stdout.decode('utf-8', 'replace')
        if mode in ('gdb', 'warmgdb'):
            body = [ln for ln in stdout.splitlines() if ln.startswith('GDB|')]
            return '\n'.join(header) + '\n' + '\n'.join(body) + '\n'
        parts = ['\n'.join(header), f'exit status: {proc.returncode}',
                 '--- stdout (normalized)',
                 normalize_log(stdout, 'ngspice').rstrip('\n'),
                 '--- stderr',
                 normalize_log(proc.stderr.decode('utf-8', 'replace'), 'ngspice').rstrip('\n')]
        raw = run_dir / 'op.raw'
        if mode == 'batch':
            parts += ['--- op.raw (decoded)', decode_raw(raw).rstrip('\n') if raw.exists()
                      else '(no raw file)']
        return '\n'.join(parts) + '\n'
    finally:
        shutil.rmtree(run_dir, ignore_errors=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--write', action='store_true', help='rewrite the evidence files')
    parser.add_argument('--out', type=Path, default=EVIDENCE)
    args = parser.parse_args()
    root = os.environ.get('NGSPICE47_ROOT')
    if not root:
        raise SystemExit('NGSPICE47_ROOT is not set')
    cli = Path(root) / 'cli' / 'bin' / 'ngspice'
    if not shutil.which('gdb'):
        raise SystemExit('gdb is required')
    differ = 0
    if args.write:
        args.out.mkdir(parents=True, exist_ok=True)
    for case_id, mode, extra in CASES:
        result = run_case(cli, case_id, mode, extra)
        path = args.out / f'{case_id}.{mode}.txt'
        if args.write:
            path.write_text(result)
            print(f'wrote {shown(path)}')
        elif not path.exists() or path.read_text() != result:
            differ += 1
            print(f'DIFFERENT {shown(path)}')
        else:
            print(f'same      {shown(path)}')
    if differ:
        print(f'{differ} of {len(CASES)} runs differ from the committed evidence')
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
