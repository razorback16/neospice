#!/usr/bin/env python3
"""Expected U-device translator output from ngspice 47 (tests/unit/test_udevices_decks.cpp).

For each deck, run the unpatched ngspice 47 CLI in pipe mode, as the digital
text goldens do (tools/digital_text_goldens.py):

    HOME=<run dir> ngspice -p -D ngbehavior=psa [-D name=value ...]
    .spiceinit:  set ngbehavior=psa / set ps_ports_and_pins=2 / deck settings
    stdin:       source in.cir / quit

and write <outdir>/<deck>.expected:

    SET <name>=<value>     a .spiceinit `set` line of the run
    DASHD <name>=<value>   a -D option of the run
    OUT <line>             a translator stdout line, before 'Circuit:'
    ERR <line>             a stderr line that starts with ERROR
    EXIT <status>

Deck settings come from '* spiceinit: set ...' and '* dash-D: ...' comment
lines of the deck, or from goldens/<deck>.invocation.json next to a
dedicated DC fixture (tests/circuits/mixed_signal/dc/).

Usage:
    tools/udevices_expected.py --cli <ngspice47> --out tests/circuits/mixed_signal/udevices \\
        tests/circuits/mixed_signal/udevices/*.cir
    tools/udevices_expected.py --cli <ngspice47> --out tests/circuits/mixed_signal/udevices/dc_expected \\
        tests/circuits/mixed_signal/dc/*.cir
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

# Translator stdout lines: udevices.c, and logicexp.c, whose parser errors go
# to stdout (ERROR in bstmt_postfix ..., expect = ..., amatch: / bstmt_postfix:
# syntax error [...]).
OUT_PREFIXES = ('TRANS_OUT', 'TRANS_IN', 'WARNING', 'NOTE using', '* port:', '.subckt', 'u',
                'ERROR', 'expect = ', 'bstmt_postfix:', 'amatch:')
PROMPT = re.compile(r'^ngspice \d+ -> ')


def settings(deck):
    text = deck.read_text(errors='replace')
    sets = re.findall(r'(?m)^\* spiceinit: set (.*)$', text)
    dashd = re.findall(r'(?m)^\* dash-D: (.*)$', text)
    inv = deck.parent / 'goldens' / (deck.stem + '.invocation.json')
    if inv.exists():
        record = json.loads(inv.read_text())
        if record.get('spiceinit'):
            sets += [l[4:] for l in record['spiceinit'].splitlines() if l.startswith('set ')]
        a = record['args']
        dashd += [a[i + 1] for i in range(len(a) - 1)
                  if a[i] == '-D' and a[i + 1] != 'ngbehavior=psa']
    sets = ['ngbehavior=psa'] + sets
    if not any(s.startswith('ps_ports_and_pins') for s in sets):
        sets.append('ps_ports_and_pins=2')
    return sets, dashd


def run(cli, deck, timeout):
    sets, dashd = settings(deck)
    with tempfile.TemporaryDirectory() as d:
        shutil.copy(deck, os.path.join(d, 'in.cir'))
        with open(os.path.join(d, '.spiceinit'), 'w') as f:
            for s in sets:
                f.write('set ' + s + '\n')
        args = [str(cli), '-p', '-D', 'ngbehavior=psa']
        for x in dashd:
            args += ['-D', x]
        p = subprocess.run(args, input='source in.cir\nquit\n', cwd=d,
                           env=dict(os.environ, HOME=d), capture_output=True,
                           text=True, timeout=timeout, errors='replace')
    lines = ['SET ' + s for s in sets] + ['DASHD ' + x for x in dashd]
    for l in p.stdout.split('\n'):
        l = PROMPT.sub('', l)
        if l.startswith('Circuit:'):
            break
        if l.startswith(OUT_PREFIXES):
            lines.append('OUT ' + l)
    lines += ['ERR ' + l for l in p.stderr.split('\n') if l.startswith('ERROR')]
    lines.append('EXIT %d' % p.returncode)
    return lines


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--cli', type=Path, required=True, help='unpatched ngspice 47 CLI')
    ap.add_argument('--out', type=Path, required=True, help='directory for the .expected files')
    ap.add_argument('--timeout', type=float, default=60)
    ap.add_argument('decks', type=Path, nargs='+')
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    for deck in args.decks:
        lines = run(args.cli.resolve(), deck, args.timeout)
        (args.out / (deck.stem + '.expected')).write_text('\n'.join(lines) + '\n')
        print(deck, len(lines))


if __name__ == '__main__':
    main()
