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
   - inp-casefix-ngspice47: every changed line is an earlier line with its
     characters that are neither printable nor white space replaced by '_'
     (ngspice 47 inp_casefix, inpcom.c:3476-3535, which inp_spsource applies
     to every card, inp.c:813-817), plus any added translator lines on stdout;
     other added lines only when 47 stops before inp_casefix. A deck that also
     gains translator lines keeps the category translator-warning-ngspice47
     and records the casefix evidence under `inp_casefix`;
   - utf8-syntax-check-ngspice47: a deck that failed before now stops at
     ngspice 47's UTF-8 check (utf8_syntax_check, inpcom.c:9749-9771): stderr
     has its three message lines, and the exit status is unchanged;
   - utf8-micro-sign-ngspice47: the change only removes lines that quote a
     micro sign (byte B5): utf8_check (inpcom.c:9686-9747) now reads it as
     'u', so neospice no longer complains about it; 47 prints no line with
     that byte either;
   anything else is reported as unclassified and not listed;
3. for translator-warning-ngspice47, run ngspice 47 on the same deck with the
   same invocation (`ngspice -n -D ngbehavior=psa -b DECK -r RAW`) and compare
   its translator lines on stdout with neospice's, in order. The entry records
   `ngspice47: match`, or `ngspice47: fails-before-translation` with the 47
   stage and message when 47 stops before pspice_compat_a runs
   (inpcom.c:1097-1106: utf8_syntax_check and inp_check_syntax precede it).
   A mismatch is reported and not listed.
4. for the casefix lines, the same 47 run gives the evidence (`ngspice47`, or
   `inp_casefix.ngspice47` beside translator lines): `match` when every
   changed name (the token around each replaced character) is a token of 47's
   stdout or stderr or a component of a variable name in its raw file;
   `fails-before-casefix` when 47 stops before inp_casefix (the UTF-8 check of
   inp_readall, or an include file it cannot read), with the stage and
   message; `fails-before-card` when 47 stops in the numparam substitution of
   subcircuit expansion, before any card is parsed and so before it could
   print the name. Anything else is reported and not listed.

5. for utf8-syntax-check-ngspice47, the same 47 run must print the same three
   lines, byte for byte, with the same exit status (`match`). When 47 instead
   stops earlier in inp_read at a one-word `.lib FILE` line, which it reads as
   `.inc FILE` in ps mode (inpcom.c:1460-1470) and cannot open, the entry gets
   the category utf8-check-ngspice47-read-stage: neospice skips such a line, a
   difference older than the UTF-8 check (an open issue). Anything else is
   reported and not listed.

With --merge the entries already in the output file for decks not given in
--keys are kept, so the other categories (written by hand with their own
evidence) stay.

The output is the accepted-changes file that `analog_baseline.py check
--accepted` reads. Exit status 1 when any deck is not listed.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import difflib
import json
import os
import re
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
    'inp-casefix-ngspice47':
        "names in neospice's messages now have the characters that are neither printable nor "
        "white space replaced by '_', as ngspice 47 inp_casefix (inpcom.c:3476-3535) does to every "
        'card before expansion (inp.c:813-817); the port is casefix_cards (src/parser/tokenizer.hpp)',
    'utf8-syntax-check-ngspice47':
        "the deck failed before and now stops at ngspice 47's UTF-8 check (utf8_syntax_check, "
        "inpcom.c:9749-9771) with 47's message and exit status; the port is Utf8SyntaxCheck "
        '(src/parser/tokenizer.hpp)',
    'utf8-micro-sign-ngspice47':
        "a message about a micro sign is gone: ngspice 47's utf8_check (inpcom.c:9686-9747) reads the "
        "micro sign as 'u', and neospice now does the same",
    'utf8-check-ngspice47-read-stage':
        'the deck failed before and now stops at the UTF-8 check; ngspice 47 stops earlier, in inp_read, '
        'at a one-word `.lib FILE` line that it reads as `.inc FILE` in ps mode (inpcom.c:1460-1470) and '
        'cannot open. neospice skips a one-word .lib line; that difference is older than the UTF-8 check '
        'and is an open issue',
}
UTF8_FIRST = 'Error: UTF-8 syntax error in input deck,'


def utf8_message(text):
    """The three lines of 47's UTF-8 error in `text`, or None."""
    lines = text.split('\n')
    for i, line in enumerate(lines):
        if line == UTF8_FIRST:
            return lines[i:i + 3]
    return None
CASEFIX_STAGES = (
    ('UTF-8 syntax error in input deck',
     'inp_readall: utf8_syntax_check (inpcom.c:1097), before inp_casefix (inp.c:813-817)',
     'fails-before-casefix'),
    ('Could not find include file',
     'inp_read: include file not found (inpcom.c), before inp_casefix (inp.c:813-817)',
     'fails-before-casefix'),
    ('Cannot compute substitute',
     'numparam substitution in inp_subcktexpand, before any card is parsed (INPpas1/INPpas2)',
     'fails-before-card'),
)
NAME_DELIMITERS = re.compile(r"[\s'\"(),:=\[\]{}]+")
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
    # latin-1 keeps one character per byte, so a replaced byte stays visible.
    return record, out.decode('latin-1'), err.decode('latin-1')


def lines(text):
    return [l for l in text.split('\n') if not l.startswith('[neospice]') and not l.startswith('Results written')]


def delta(a, b):
    out = []
    for l in difflib.unified_diff(lines(a), lines(b), lineterm='', n=0):
        if l.startswith(('+++', '---', '@@')):
            continue
        out.append(l)
    return out


def translator_lines(text):
    return [l.rstrip() for l in text.split('\n') if l.startswith(TRANSLATOR_PREFIXES)]


def casefixed(old, new):
    """Whether `new` is `old` with some characters that are neither printable
    nor white space (C locale) replaced by '_'."""
    if len(old) != len(new) or old == new:
        return False
    return all(a == b or (b == '_' and not 0x20 <= ord(a) <= 0x7e and a not in ' \t\n\v\f\r')
               for a, b in zip(old, new))


def changed_names(old, new):
    """The tokens of `new` around its replaced characters; a token inside a
    longer one of the same line (the device letter of a name) is dropped."""
    names = set()
    for i, (a, b) in enumerate(zip(old, new)):
        if a == b:
            continue
        lo, hi = i, i + 1
        while lo > 0 and not NAME_DELIMITERS.match(new[lo - 1]):
            lo -= 1
        while hi < len(new) and not NAME_DELIMITERS.match(new[hi]):
            hi += 1
        names.add(new[lo:hi])
    return sorted(n for n in names if not any(n != m and n in m for m in names))


def casefix_delta(old_out, old_err, new_out, new_err):
    """(translator lines added, [(old, new)] casefix pairs, unpaired added
    lines, unpaired removed lines) of a log change."""
    trans, pairs, unpaired, removed_left = [], [], [], []
    for stream, (a, b) in (('stdout', (old_out, new_out)), ('stderr', (old_err, new_err))):
        d = delta(a, b)
        removed = [l[1:] for l in d if l.startswith('-')]
        for l in (l[1:] for l in d if l.startswith('+')):
            if stream == 'stdout' and l.startswith(TRANSLATOR_PREFIXES):
                trans.append(l)
                continue
            old = next((r for r in removed if casefixed(r, l)), None)
            if old is None:
                unpaired.append(l)
            else:
                removed.remove(old)
                pairs.append((old, l))
        removed_left += removed
    return trans, pairs, unpaired, removed_left


def classify(old_out, old_err, new_out, new_err):
    d_out, d_err = delta(old_out, new_out), delta(old_err, new_err)
    if utf8_message(new_err) and not utf8_message(old_err):
        return 'utf8-syntax-check-ngspice47', 'stderr'
    if (d_out or d_err) and all(l.startswith('-') and '\xb5' in l for l in d_out + d_err):
        return 'utf8-micro-sign-ngspice47', 'stderr' if d_err else 'stdout'
    if d_out and not d_err and all(l.startswith('+') and l[1:].startswith(TRANSLATOR_PREFIXES) for l in d_out):
        return 'translator-warning-ngspice47', 'stdout'
    if d_err and not d_out:
        removed = [l[1:] for l in d_err if l.startswith('-')]
        added = [l[1:] for l in d_err if l.startswith('+')]
        if removed and len(removed) == len(added) and all(
                REFUSAL_OLD in r and REFUSAL_NEW in a and r.split(REFUSAL_OLD)[0] == a.split(REFUSAL_NEW)[0]
                for r, a in zip(removed, added)):
            return 'a-card-refusal-text', 'stderr'
    trans, pairs, unpaired, removed_left = casefix_delta(old_out, old_err, new_out, new_err)
    if pairs or unpaired:
        field = 'stderr' if d_err else 'stdout'
        if trans:
            return 'translator-warning-ngspice47', field
        return 'inp-casefix-ngspice47', field
    return None, dict(stdout=d_out[:6], stderr=d_err[:6])


def ngspice_run(ngspice, deck, work):
    """ngspice 47 with the reference invocation: (status, stdout, stderr, raw
    variable names or None)."""
    raw = Path(work) / 'ng.raw'
    status, out, err = run(ngspice, ['-n', '-D', 'ngbehavior=psa', '-b', str(deck), '-r', str(raw)],
                           work, ab.TIMEOUT_SECONDS)
    names = None
    if raw.exists():
        names = []
        for block in raw.read_bytes().split(b'Variables:\n')[1:]:
            for ln in block.split(b'\n'):
                if ln.startswith((b'Binary:', b'Values:')):
                    break
                f = ln.split(b'\t')
                if len(f) >= 3:
                    names.append(f[2].decode('latin-1'))
    return status, out.decode('latin-1'), err.decode('latin-1'), names


def casefix_check(ng_run, pairs, unpaired):
    """The ngspice 47 evidence for casefix lines (see the module notes)."""
    status, out, err, names = ng_run
    for needle, stage, result in CASEFIX_STAGES[:2]:
        for l in (err + '\n' + out).split('\n'):
            if needle in l:
                return dict(result=result, exit=status, stage=stage, message=l.strip())
    tokens = set(t for t in NAME_DELIMITERS.split(out + '\n' + err) if t)
    for n in names or []:
        tokens.add(n)
        tokens.update(t for t in re.split(r'[().]+', n) if t)
    if unpaired:
        # A line that is not an earlier line casefixed (a .subckt name that now
        # collides with another) needs 47 to stop before inp_casefix.
        return dict(result='no-evidence', exit=status, unpaired=unpaired[:3])
    wanted = sorted({n for old, new in pairs for n in changed_names(old, new)})
    missing = [n for n in wanted if n not in tokens]
    if not missing:
        return dict(result='match', exit=status, names=wanted[:8], name_count=len(wanted))
    for needle, stage, result in CASEFIX_STAGES[2:]:
        for l in (err + '\n' + out).split('\n'):
            if needle in l:
                return dict(result=result, exit=status, stage=stage, message=l.strip(), names=wanted[:8])
    return dict(result='no-evidence', exit=status, missing=missing[:8], unpaired=unpaired[:3])


def ngspice_check(ng_run, neo_lines):
    status, out, err, _ = ng_run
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


def _included_text(text):
    """The text of the files that a fixture deck's .include/.inc lines name."""
    out = []
    for line in text.splitlines():
        parts = line.strip().split(None, 1)
        if len(parts) == 2 and parts[0].lower() in ('.include', '.inc'):
            name = parts[1].strip().strip('"')
            if Path(name).is_file():
                out.append(Path(name).read_bytes().decode('latin-1'))
    return '\n'.join(out)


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
    p.add_argument('--merge', action='store_true',
                   help='keep the entries of the output file for decks not in --keys')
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
            ng_run = None
            if category == 'utf8-syntax-check-ngspice47':
                if n_rec['exit'] != base['exit']:
                    return key, None, dict(problem='exit status changed')
                ng_run = ngspice_run(a.ngspice, deck, work)
                status, ng_out, ng_err, _ = ng_run
                neo_msg, ng_msg = utf8_message(n_err), utf8_message(ng_err)
                if neo_msg == ng_msg and status == n_rec['exit']:
                    entry['ngspice47'] = dict(result='match', exit=status, message=ng_msg,
                                              stage='inp_readall: utf8_syntax_check (inpcom.c:1097)')
                    return key, entry, None
                read = [l.strip() for l in (ng_err + '\n' + ng_out).split('\n')
                        if 'Could not find include file' in l]
                if ng_msg is None and read and any(
                        len(l.split()) == 2 and l.split()[0].lower() == '.lib'
                        for l in (text + '\n' + _included_text(text)).splitlines()):
                    entry['category'] = 'utf8-check-ngspice47-read-stage'
                    entry['reason'] = REASONS[entry['category']]
                    entry['ngspice47'] = dict(result='fails-before-utf8-check', exit=status, message=read[0],
                                              stage='inp_read: one-word .lib read as .inc in ps mode '
                                                    '(inpcom.c:1460-1470), file not found')
                    return key, entry, None
                return key, None, dict(problem='ngspice 47 UTF-8 comparison', neospice=neo_msg,
                                       ngspice=ng_msg, exit=status)
            if category == 'utf8-micro-sign-ngspice47':
                ng_run = ngspice_run(a.ngspice, deck, work)
                status, ng_out, ng_err, _ = ng_run
                if any('\xb5' in l for l in (ng_out + '\n' + ng_err).split('\n')):
                    return key, None, dict(problem='ngspice 47 prints a micro sign')
                first = [l.strip() for l in (ng_err + '\n' + ng_out).split('\n') if 'rror' in l][:1]
                entry['ngspice47'] = dict(result='match', exit=status, removed_lines=sum(
                    1 for l in delta(o_out, n_out) + delta(o_err, n_err) if l.startswith('-')), first_error=first)
                return key, entry, None
            if category == 'translator-warning-ngspice47':
                neo = translator_lines(n_out)
                entry['translator_lines'] = len(neo)
                ng_run = ngspice_run(a.ngspice, deck, work)
                ng = ngspice_check(ng_run, neo)
                entry['ngspice47'] = ng
                if ng['result'] not in ('match', 'fails-before-translation'):
                    return key, None, dict(problem='ngspice 47 comparison', ngspice47=ng)
            _, pairs, unpaired, _ = casefix_delta(o_out, o_err, n_out, n_err)
            if (pairs or unpaired) and category in ('translator-warning-ngspice47', 'inp-casefix-ngspice47'):
                ng_run = ng_run or ngspice_run(a.ngspice, deck, work)
                cf = casefix_check(ng_run, pairs, unpaired)
                evidence = dict(lines=len(pairs), unpaired=len(unpaired), ngspice47=cf)
                if category == 'inp-casefix-ngspice47':
                    entry['casefix_lines'] = len(pairs)
                    entry['unpaired_lines'] = len(unpaired)
                    entry['ngspice47'] = cf
                else:
                    entry['inp_casefix'] = evidence
                if cf['result'] == 'no-evidence':
                    return key, None, dict(problem='ngspice 47 casefix evidence', ngspice47=cf)
            return key, entry, None

    with ThreadPoolExecutor(max_workers=a.jobs) as pool:
        results = list(pool.map(one, keys))
    entries = [e for _, e, _ in results if e]
    if a.merge and a.output.exists():
        done = set(keys)
        entries += [e for e in json.loads(a.output.read_text())['entries'] if e['key'] not in done]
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
        k = (e['category'], e.get('ngspice47', {}).get('result', '-'),
             *(('casefix ' + e['inp_casefix']['ngspice47']['result'],) if 'inp_casefix' in e else ()))
        summary[' / '.join(k)] = summary.get(' / '.join(k), 0) + 1
    print(json.dumps(dict(listed=len(entries), unchanged_not_listed=len(unchanged), not_listed=len(problems),
                          by_category=summary), indent=1))
    for k, prob in problems:
        print(f'NOT LISTED\t{k}\t{json.dumps(prob)[:400]}')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
