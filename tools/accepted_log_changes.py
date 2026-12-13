#!/usr/bin/env python3
"""Build the accepted log changes of the analog baseline (tools/analog_baseline.py).

For each deck key given (the decks whose io field `check` reports changed), run
the binary the baseline was frozen with (--old) and the current one (--new)
exactly as `check` runs them, and:

1. require that --old reproduces the frozen record, and that --new differs from
   it in the io field only;
2. classify the log difference:
   - translator-warning-ngspice47: stdout gains only U-device translator lines
     (WARNING, NOTE, TRANS_OUT; frontend/udevices.c), stderr is unchanged;
   - a-card-refusal-text: stderr changes only in the A-device refusal line
     (now "event simulation is not yet available"), stdout is unchanged;
   anything else is reported as unclassified and not listed;
3. for translator-warning-ngspice47, run ngspice 47 on the same deck with the
   same invocation (`ngspice -n -D ngbehavior=psa -b DECK -r RAW`) and compare
   its translator lines on stdout with neospice's, in order. The entry records
   `ngspice47: match`, or `ngspice47: fails-before-translation` with the 47
   stage and message when 47 stops before pspice_compat_a runs
   (inpcom.c:1097-1106: utf8_syntax_check and inp_check_syntax precede it).
   A mismatch is reported and not listed.

The output is the accepted-changes file that `analog_baseline.py check
--accepted` reads. Exit status 1 when any deck is not listed.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import difflib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import analog_baseline as ab

TRANSLATOR_PREFIXES = ('WARNING ', 'NOTE ', 'TRANS_OUT ')
REFUSAL_OLD = "is not supported; neospice has no XSPICE code"
REFUSAL_NEW = "is not supported: event simulation is not yet available in neospice"
REASONS = {
    'translator-warning-ngspice47':
        "ngspice 47's U-device translator messages, printed on 47's stream with 47's text "
        "(frontend/udevices.c); the translator now runs in prepare() (src/parser/udevice_stage.hpp)",
    'a-card-refusal-text':
        'the A-device refusal now says that event simulation is not yet available '
        '(mixed-signal phase 1 coordinator decision)',
}
# ngspice 47 messages that stop it before pspice_compat_a, with their stage.
NG_EARLY_STOPS = (
    ('UTF-8 syntax error in input deck', 'inp_readall: utf8_syntax_check (inpcom.c:1097), before pspice_compat_a'),
)


def run(binary, args, cwd, timeout):
    try:
        p = subprocess.run([str(binary), *args], cwd=cwd, capture_output=True, timeout=timeout)
        return p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired as e:
        return 'timeout', e.stdout or b'', e.stderr or b''


def neospice_run(binary, deck, deckdir, tokens):
    """As analog_baseline.run_deck: cwd is the deck directory, the raw file
    goes to a directory of its own, and the same path tokens apply."""
    with tempfile.TemporaryDirectory(prefix='analog-baseline-') as work:
        raw = Path(work) / 'out.raw'
        status, out, err = run(binary, [str(deck), '-D', 'ngbehavior=psa', '-o', str(raw)], deckdir,
                               ab.TIMEOUT_SECONDS)
        record = ab.record_fields(status, ab.normalized_raw(raw), out, err,
                                  [('<RAW>', str(raw)), ('<WORK>', work), *tokens])
    return record, out.decode('utf-8', 'replace'), err.decode('utf-8', 'replace')


def lines(text):
    return [l for l in text.splitlines() if not l.startswith('[neospice]') and not l.startswith('Results written')]


def delta(a, b):
    out = []
    for l in difflib.unified_diff(lines(a), lines(b), lineterm='', n=0):
        if l.startswith(('+++', '---', '@@')):
            continue
        out.append(l)
    return out


def translator_lines(text):
    return [l.rstrip() for l in text.splitlines() if l.startswith(TRANSLATOR_PREFIXES)]


def classify(old_out, old_err, new_out, new_err):
    d_out, d_err = delta(old_out, new_out), delta(old_err, new_err)
    if d_out and not d_err and all(l.startswith('+') and l[1:].startswith(TRANSLATOR_PREFIXES) for l in d_out):
        return 'translator-warning-ngspice47', 'stdout'
    if d_err and not d_out:
        removed = [l[1:] for l in d_err if l.startswith('-')]
        added = [l[1:] for l in d_err if l.startswith('+')]
        if removed and len(removed) == len(added) and all(
                REFUSAL_OLD in r and REFUSAL_NEW in a and r.split(REFUSAL_OLD)[0] == a.split(REFUSAL_NEW)[0]
                for r, a in zip(removed, added)):
            return 'a-card-refusal-text', 'stderr'
    return None, dict(stdout=d_out[:6], stderr=d_err[:6])


def ngspice_check(ngspice, deck, work, neo_lines):
    status, out, err = run(ngspice, ['-n', '-D', 'ngbehavior=psa', '-b', str(deck), '-r', str(Path(work) / 'ng.raw')],
                           work, ab.TIMEOUT_SECONDS)
    out, err = out.decode('utf-8', 'replace'), err.decode('utf-8', 'replace')
    ng = translator_lines(out)
    if ng:
        if ng == neo_lines:
            return dict(result='match', exit=status, lines=len(ng))
        return dict(result='mismatch', exit=status, ngspice=ng[:5], neospice=neo_lines[:5])
    if status not in (0, 'timeout'):
        for needle, stage in NG_EARLY_STOPS:
            for l in (out + '\n' + err).splitlines():
                if needle in l:
                    return dict(result='fails-before-translation', exit=status, stage=stage, message=l.strip())
    first = [l.strip() for l in (err + '\n' + out).splitlines() if 'rror' in l][:2]
    return dict(result='no-translator-lines', exit=status, message=first)


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--keys', type=Path, required=True, help='deck keys, one per line (first tab field)')
    p.add_argument('--old', type=Path, required=True, help='neospice binary the baseline was frozen with')
    p.add_argument('--new', type=Path, default=ab.REPO / 'build/neospice')
    p.add_argument('--ngspice', default='ngspice')
    p.add_argument('--baseline', type=Path, default=ab.DEFAULT_BASELINE)
    p.add_argument('--kicad-inputs', type=Path, required=True)
    p.add_argument('--kicad-corpus', type=Path, required=True)
    p.add_argument('--output', type=Path, default=ab.DEFAULT_ACCEPTED)
    p.add_argument('--jobs', type=int, default=8)
    a = p.parse_args(argv)
    frozen = json.loads(a.baseline.read_text())['decks']
    inputs, corpus = a.kicad_inputs.resolve(), a.kicad_corpus.resolve()
    manifest = json.loads((inputs / 'manifest.json').read_text())
    fixtures = {f"kicad/{c['case_id']}/{it['variant']}": it for c in manifest['cases'] for it in c['fixtures']}
    keys = [l.split('\t')[1] if '\t' in l else l.strip()
            for l in a.keys.read_text().splitlines() if l.strip()]
    keys = [k.split('\t')[0] for k in keys]
    old, new = a.old.resolve(), a.new.resolve()

    def one(key):
        it = fixtures[key]
        text = (inputs / it['assets']['netlist']['path']).read_text() \
            .replace(ab.CORPUS_TOKEN, str(corpus)).replace(ab.ASSET_TOKEN, str(inputs / 'assets'))
        with tempfile.TemporaryDirectory(prefix='accepted-log-') as work:
            deck = Path(work) / 'fixture.cir'
            deck.write_text(text)
            tokens = [('<REPO>', str(ab.REPO)), ('<CORPUS>', str(corpus)), ('<ASSETS>', str(inputs / 'assets')),
                      ('<DECKDIR>', work)]
            o_rec, o_out, o_err = neospice_run(old, deck, work, tokens)
            n_rec, n_out, n_err = neospice_run(new, deck, work, tokens)
            base = dict(zip(ab.FIELDS, frozen[key]))
            if any(o_rec[f] != base[f] for f in ab.FIELDS):
                return key, None, dict(problem='old binary does not reproduce the frozen record')
            changed = [f for f in ab.FIELDS if n_rec[f] != base[f]]
            if not changed:
                return key, None, 'unchanged'
            if changed != ['io']:
                return key, None, dict(problem=f'changed fields {changed}')
            category, field = classify(o_out, o_err, n_out, n_err)
            if category is None:
                return key, None, dict(problem='unclassified', delta=field)
            entry = dict(key=key, field=field, category=category, reason=REASONS[category],
                         baseline_io=base['io'], io=n_rec['io'], exit=n_rec['exit'])
            if category == 'translator-warning-ngspice47':
                neo = translator_lines(n_out)
                entry['translator_lines'] = len(neo)
                ng = ngspice_check(a.ngspice, deck, work, neo)
                entry['ngspice47'] = ng
                if ng['result'] not in ('match', 'fails-before-translation'):
                    return key, None, dict(problem='ngspice 47 comparison', ngspice47=ng)
            return key, entry, None

    with ThreadPoolExecutor(max_workers=a.jobs) as pool:
        results = list(pool.map(one, keys))
    entries = [e for _, e, _ in results if e]
    unchanged = [k for k, _, p in results if p == 'unchanged']
    problems = [(k, p) for k, _, p in results if p and p != 'unchanged']
    data = dict(schema=ab.ACCEPTED_SCHEMA,
                command='neospice DECK -D ngbehavior=psa -o RAW; ngspice -n -D ngbehavior=psa -b DECK -r RAW',
                entries=sorted(entries, key=lambda e: e['key']))
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w') as fh:
        fh.write('{\n')
        fh.write(f'"schema": {json.dumps(data["schema"])},\n"command": {json.dumps(data["command"])},\n')
        fh.write('"entries": [\n')
        fh.write(',\n'.join(json.dumps(e, sort_keys=True) for e in data['entries']))
        fh.write('\n]\n}\n')
    summary = {}
    for e in entries:
        k = (e['category'], e.get('ngspice47', {}).get('result', '-'))
        summary[' / '.join(k)] = summary.get(' / '.join(k), 0) + 1
    print(json.dumps(dict(listed=len(entries), unchanged_not_listed=len(unchanged), not_listed=len(problems),
                          by_category=summary), indent=1))
    for k, prob in problems:
        print(f'NOT LISTED\t{k}\t{json.dumps(prob)[:400]}')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
