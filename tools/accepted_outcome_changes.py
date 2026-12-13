#!/usr/bin/env python3
"""Build the accepted outcome changes of the analog baseline (tools/analog_baseline.py
`check --accepted-outcomes`).

For each deck key given (frozen successes whose new record `check` reports as
changed beyond the log), run the binary the baseline was frozen with (--old),
the current one (--new) and ngspice 47 (`ngspice -n -D ngbehavior=psa -b DECK
-r RAW`), exactly as `check` and tools/accepted_log_changes.py run them, and:

1. require that --old reproduces the frozen record;
2. classify the change:
   - utf8-syntax-check-ngspice47 (kind success-to-failure): the new run fails
     without a raw file and prints ngspice 47's UTF-8 error (utf8_syntax_check,
     frontend/inpcom.c:9749-9771, then controlled_exit(1)); ngspice 47 fails on
     the same deck with the same three message lines, byte for byte, and the
     same exit status;
   - utf8-micro-sign-ngspice47 (kind raw-change): the new run still succeeds
     with another raw file, the deck's text has a micro sign that utf8_check
     (inpcom.c:9686-9747) reads as 'u', ngspice 47 succeeds, every value that
     both write equals the new neospice value within the KiCad comparison
     tolerances (compare_kicad_models.compare_values), and every value that
     changed is closer to 47's than the frozen one. The entry records the
     frozen, new and 47 values of the changed ones, and the names only one side
     writes (`unmatched`, a difference the frozen run has too);
   anything else is reported and not listed;
3. write the entries with the frozen record hash and the exact new record.

Exit status 1 when any deck is not listed.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import accepted_log_changes as alc  # noqa: E402
import analog_baseline as ab  # noqa: E402
import compare_kicad_models as ckm  # noqa: E402

UTF8_FIRST = 'Error: UTF-8 syntax error in input deck,'
REASONS = {
    'utf8-syntax-check-ngspice47':
        "ngspice 47's utf8_syntax_check (inpcom.c:9749-9771) stops the deck in inp_readall before "
        'every other step; neospice now runs the same check (Utf8SyntaxCheck, src/parser/tokenizer.hpp) '
        'and stops with the same message and exit status',
    'utf8-micro-sign-ngspice47':
        "ngspice 47's utf8_check (inpcom.c:9686-9747) reads a micro sign (Latin-1 B5 or UTF-8 C2 B5) "
        "as 'u'; neospice now does the same and gives 47's operating point",
}


def utf8_message(text):
    lines = text.split('\n')
    for i, line in enumerate(lines):
        if line == UTF8_FIRST:
            return lines[i:i + 3]
    return None


def raw_values(path):
    try:
        return ckm.parse_raw_file(path)
    except Exception:  # noqa: BLE001 - an unreadable raw file has no values
        return None


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--keys', type=Path, required=True, help='deck keys, one per line (first tab field)')
    p.add_argument('--old', type=Path, required=True, help='neospice binary the baseline was frozen with')
    p.add_argument('--new', type=Path, default=ab.REPO / 'build/neospice')
    p.add_argument('--ngspice', default='ngspice')
    p.add_argument('--baseline', type=Path, default=ab.DEFAULT_BASELINE)
    p.add_argument('--kicad-inputs', type=Path, required=True)
    p.add_argument('--kicad-corpus', type=Path, required=True)
    p.add_argument('--output', type=Path, default=ab.DEFAULT_OUTCOMES)
    p.add_argument('--jobs', type=int, default=8)
    a = p.parse_args(argv)
    frozen = json.loads(a.baseline.read_text())['decks']
    inputs, corpus = a.kicad_inputs.resolve(), a.kicad_corpus.resolve()
    manifest = json.loads((inputs / 'manifest.json').read_text())
    fixtures = {f"kicad/{c['case_id']}/{it['variant']}": it for c in manifest['cases'] for it in c['fixtures']}
    keys = [l.split('\t')[1] if '\t' in l else l.strip() for l in a.keys.read_text().splitlines() if l.strip()]
    old, new = a.old.resolve(), a.new.resolve()

    def one(key):
        it = fixtures[key]
        text = (inputs / it['assets']['netlist']['path']).read_text() \
            .replace(ab.CORPUS_TOKEN, str(corpus)).replace(ab.ASSET_TOKEN, str(inputs / 'assets'))
        with tempfile.TemporaryDirectory(prefix='accepted-outcome-') as work:
            deck = Path(work) / 'fixture.cir'
            deck.write_text(text)
            tokens = [('<REPO>', str(ab.REPO)), ('<CORPUS>', str(corpus)), ('<ASSETS>', str(inputs / 'assets')),
                      ('<DECKDIR>', work)]
            base = dict(zip(ab.FIELDS, frozen[key]))
            o_rec, _, _ = alc.neospice_run(old, deck, work, tokens)
            if any(o_rec[f] != base[f] for f in ab.FIELDS):
                return key, None, 'old binary does not reproduce the frozen record'
            o_vals = None
            if ab.is_success(base):
                with tempfile.TemporaryDirectory() as w2:
                    alc.run(old, [str(deck), '-D', 'ngbehavior=psa', '-o', str(Path(w2) / 'o.raw')], work,
                            ab.TIMEOUT_SECONDS)
                    o_vals = raw_values(Path(w2) / 'o.raw')
            n_rec, _, n_err = alc.neospice_run(new, deck, work, tokens)
            with tempfile.TemporaryDirectory() as w2:
                alc.run(new, [str(deck), '-D', 'ngbehavior=psa', '-o', str(Path(w2) / 'n.raw')], work,
                        ab.TIMEOUT_SECONDS)
                n_vals = raw_values(Path(w2) / 'n.raw')
            ng = alc.ngspice_run(a.ngspice, deck, work)
            ng_vals = raw_values(Path(work) / 'ng.raw')
        status, _, ng_err, _ = ng
        if not ab.is_success(base):
            return key, None, 'not a frozen success'
        entry = dict(key=key, baseline_record=ab.record_hash(base), record=n_rec,
                     record_hash=ab.record_hash(n_rec))
        if not ab.is_success(n_rec):
            neo_msg, ng_msg = utf8_message(n_err), utf8_message(ng_err)
            if n_rec['raw'] is not None or neo_msg is None:
                return key, None, 'failure without the UTF-8 error'
            if neo_msg != ng_msg or status != n_rec['exit']:
                return key, None, dict(problem='ngspice 47 differs', neospice=neo_msg, ngspice=ng_msg,
                                       exit=status)
            category = 'utf8-syntax-check-ngspice47'
            entry.update(kind='success-to-failure', category=category, reason=REASONS[category],
                         ngspice47=dict(exit=status, message=ng_msg, result='match',
                                        stage='inp_readall: utf8_syntax_check (inpcom.c:1097)'))
            return key, entry, None
        if b'\xb5' not in text.encode('utf-8', 'surrogateescape') and not any(
                b'\xb5' in Path(f).read_bytes() for f in _included_files(text)):
            return key, None, 'raw change without a micro sign'
        if not (n_vals and ng_vals and o_vals) or status != 0:
            return key, None, 'raw change without values on every side'
        # The values 47 and neospice both name (a name only one side writes is
        # a difference the frozen run has too, recorded as `unmatched`).
        common = {v: g for v, g in ng_vals.items() if v in n_vals}
        ok_new, details = ckm.compare_values(n_vals, common)
        changed = [d['var'] for d in details if o_vals.get(d['var']) != d['neo']]
        closer = all(abs(n_vals[v] - common[v]) < abs(o_vals[v] - common[v]) for v in changed
                     if v in o_vals)
        if not ok_new or not changed or not closer:
            return key, None, dict(problem='new values are not 47 values, or not closer than before',
                                   new_ok=ok_new, changed=changed[:5], closer=closer)
        category = 'utf8-micro-sign-ngspice47'
        values = {d['var']: dict(frozen=o_vals.get(d['var']), new=d['neo'], ngspice47=d['ng'])
                  for d in details if d['var'] in changed}
        unmatched = sorted(set(ng_vals) ^ set(n_vals))
        entry.update(kind='raw-change', category=category, reason=REASONS[category],
                     ngspice47=dict(exit=status, result='match', values=values, unmatched=unmatched,
                                    compared=len(details)))
        return key, entry, None

    with ThreadPoolExecutor(max_workers=a.jobs) as pool:
        results = list(pool.map(one, keys))
    entries = sorted((e for _, e, _ in results if e), key=lambda e: e['key'])
    problems = [(k, prob) for k, _, prob in results if prob]
    a.output.parent.mkdir(parents=True, exist_ok=True)
    with a.output.open('w') as fh:
        fh.write('{\n')
        fh.write(f'"schema": {json.dumps(ab.OUTCOME_SCHEMA)},\n')
        fh.write('"command": "neospice DECK -D ngbehavior=psa -o RAW; '
                 'ngspice -n -D ngbehavior=psa -b DECK -r RAW",\n')
        fh.write('"entries": [\n')
        fh.write(',\n'.join(json.dumps(e, sort_keys=True) for e in entries))
        fh.write('\n]\n}\n')
    summary = {}
    for e in entries:
        summary[e['category']] = summary.get(e['category'], 0) + 1
    print(json.dumps(dict(listed=len(entries), not_listed=len(problems), by_category=summary), indent=1))
    for k, prob in problems:
        print(f'NOT LISTED\t{k}\t{json.dumps(prob)[:400]}')
    return 1 if problems else 0


def _included_files(text):
    """The files named by .include/.inc/.lib lines of a fixture deck."""
    files = []
    for line in text.splitlines():
        parts = line.strip().split(None, 1)
        if len(parts) == 2 and parts[0].lower() in ('.include', '.inc', '.lib'):
            name = parts[1].strip().split('"')[1] if parts[1].strip().startswith('"') else parts[1].split()[0]
            if Path(name).is_file():
                files.append(name)
    return files


if __name__ == '__main__':
    sys.exit(main())
