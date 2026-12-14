#!/usr/bin/env python3
"""Freeze and check the analog baseline that the mixed-signal work must not change.

Population: every tracked, runnable .cir/.sp deck under tests/circuits and
tests/regression (not tests/circuits/mixed_signal, which is tracked apart), plus every in-scope frozen KiCad fixture (both variants)
from tools/kicad_experiment.py inputs. Each deck is run with the neospice CLI
exactly as the existing gates run it (`neospice DECK -o RAW`; KiCad fixtures
add `-D ngbehavior=psa`, as in tools/run_kicad_experiment.py).

Per deck the baseline records: exit status, SHA-256 of the normalized raw
file (tools/deterministic_output.py), a hash of the normalized stdout and
stderr (timing lines dropped, run-specific paths replaced by tokens), a hash
of the signal names of every plot, and a hash of the reference column
(time/frequency/sweep grid) of every plot.

  freeze  runs every deck twice. A deck whose two records differ is listed
          under "nondeterministic" with the differing fields and is not hashed.
  refreeze  runs the KiCad decks of the listed cases twice with the binary that
          froze the baseline (checked by SHA-256) and replaces their records,
          after a regeneration of the KiCad inputs changed those fixtures only.
  check   runs every deck once and reports every difference from the baseline.
          A baseline success must be byte-identical. A baseline failure that
          now succeeds is reported as failure->success and must be listed in
          the failure-to-success file. A log change (the io field alone) passes
          only when the accepted-changes file (--accepted) lists the deck with
          the frozen and the new io hash: the log must be exactly the listed
          one, and every other field identical. Any other change is a
          difference, and so is an accepted entry for a deck that was run and
          did not change that way.

Accepted-changes file: {"schema": ACCEPTED_SCHEMA, "entries": [...]}, each
entry {"key", "field" ("stdout" or "stderr": the stream that changed),
"category", "reason", "baseline_io" (the frozen io hash), "io" (the new io
hash, which covers both streams), ...}; further keys are evidence and are not
read.

Accepted outcome changes (--accepted-outcomes): {"schema": OUTCOME_SCHEMA,
"entries": [...]}, each entry {"key", "kind", "category", "reason",
"baseline_record" (record_hash of the frozen record), "record" (the exact new
record, every field), "record_hash" (its record_hash), "ngspice47" (the
ngspice 47 evidence: "exit", and "message" for a success-to-failure or
raw-change-ngspice47-fails entry, "values" for a raw-change entry)}. Kinds:
  success-to-failure  a frozen success whose new record is a failure (no raw
                      file), as ngspice 47 fails on the same deck;
  raw-change          a frozen success that still succeeds with another raw
                      file, whose values are ngspice 47's;
  raw-change-ngspice47-fails
                      a frozen success that still succeeds with another raw
                      file, on a deck that ngspice 47 fails (a nonzero integer
                      exit status and its message).
`check` passes such a deck only when the frozen record has the listed hash and
the new record is exactly the listed one. Any other change of a success still
fails, and so does an entry whose change did not happen. A deck is listed in
one of the two files at most.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import deterministic_output as do

SCHEMA = 'neospice-analog-baseline-v1'
REPO = Path(__file__).resolve().parents[1]
CORPUS_TOKEN = '__KICAD_MODELS_ROOT__'
ASSET_TOKEN = '__FROZEN_ASSETS_ROOT__'
DECK_ROOTS = ('tests/circuits', 'tests/regression')
DECK_SUFFIXES = ('.cir', '.sp')
# The slowest decks need minutes on a loaded machine (the slowest KiCad fixture
# took 167 s alone); the limit only stops a hung process.
TIMEOUT_SECONDS = 600
DEFAULT_BASELINE = REPO / 'docs/evidence/mixed-signal/analog-baseline.json'
DEFAULT_FAILURE_TO_SUCCESS = REPO / 'docs/evidence/mixed-signal/failure-to-success.md'
DEFAULT_ACCEPTED = REPO / 'docs/evidence/mixed-signal/accepted-log-changes.json'
ACCEPTED_SCHEMA = 'neospice-accepted-log-changes-v1'
DEFAULT_OUTCOMES = REPO / 'docs/evidence/mixed-signal/accepted-outcome-changes.json'
OUTCOME_SCHEMA = 'neospice-accepted-outcome-changes-v1'
OUTCOME_KINDS = ('success-to-failure', 'raw-change', 'raw-change-ngspice47-fails')
FIELDS = ('exit', 'raw', 'io', 'signals', 'grid')


def sha(data, size=64):
    return hashlib.sha256(data).hexdigest()[:size]


def parse_plots(data):
    """[(plotname, flags, [variable names], npoints, reference column bytes)].

    Reads binary raw files (the only format neospice and the gates write).
    Reference column bytes are the first value of every point.
    """
    plots, pos = [], 0
    while pos < len(data):
        header = {}
        variables = []
        while pos < len(data):
            end = data.find(b'\n', pos)
            if end < 0:
                raise ValueError('unterminated raw header')
            line = data[pos:end].decode('latin-1')
            pos = end + 1
            if line == 'Variables:':
                nvars = int(header['No. Variables'])
                for _ in range(nvars):
                    end = data.find(b'\n', pos)
                    fields = data[pos:end].decode('latin-1').split('\t')
                    variables.append(fields[2])
                    pos = end + 1
                continue
            if line == 'Binary:':
                break
            if line == 'Values:':
                raise ValueError('ascii raw files are not supported')
            key, _, value = line.partition(':')
            header[key] = value.strip()
        else:
            raise ValueError('raw file ends inside a header')
        nvars, npoints = int(header['No. Variables']), int(header['No. Points'])
        width = 16 if 'complex' in header.get('Flags', '') else 8
        size = nvars * npoints * width
        if pos + size > len(data):
            raise ValueError('truncated raw payload')
        payload = data[pos:pos + size]
        pos += size
        row = nvars * width
        grid = b''.join(payload[i:i + width] for i in range(0, size, row))
        plots.append((header.get('Plotname', ''), header.get('Flags', ''), variables, npoints, grid))
    return plots


def record_fields(exit_status, raw_bytes, stdout, stderr, tokens):
    """The comparable record of one run."""
    text = ''.join(do.normalize_log(part.decode('utf-8', 'replace'), 'neospice')
                   for part in (stdout, b'\x00', stderr))
    for token, value in tokens:
        text = text.replace(value, token)
    record = dict(exit=exit_status, io=sha(text.encode(), 16))
    if raw_bytes is None:
        record.update(raw=None, signals=None, grid=None)
        return record
    record['raw'] = sha(raw_bytes)
    try:
        plots = parse_plots(raw_bytes)
        record['signals'] = sha(json.dumps([[p[0], p[1], p[2]] for p in plots]).encode(), 16)
        record['grid'] = sha(b''.join(p[4] + p[3].to_bytes(8, 'little') for p in plots), 16)
    except (ValueError, KeyError, IndexError):
        record.update(signals='unparsed', grid='unparsed')
    return record


def normalized_raw(path):
    """Hash input: the normalized raw bytes, or None when no raw file exists."""
    path = Path(path)
    if not path.exists():
        return None
    try:
        return do.normalize_neospice_raw(path)
    except ValueError:
        return b'unnormalizable:' + path.read_bytes()


def run_deck(neospice, deck, cwd, extra_args, tokens, timeout=None):
    """Run one deck and return its record. The raw file is never kept."""
    timeout = TIMEOUT_SECONDS if timeout is None else timeout
    with tempfile.TemporaryDirectory(prefix='analog-baseline-') as work:
        raw = Path(work) / 'out.raw'
        command = [str(neospice), str(deck), *extra_args, '-o', str(raw)]
        try:
            process = subprocess.run(command, cwd=cwd, capture_output=True, timeout=timeout)
            status, stdout, stderr = process.returncode, process.stdout, process.stderr
        except subprocess.TimeoutExpired as error:
            status, stdout, stderr = 'timeout', error.stdout or b'', error.stderr or b''
        except OSError as error:
            status, stdout, stderr = 'launch_error', b'', str(error).encode()
        return record_fields(status, normalized_raw(raw), stdout, stderr,
                             [('<RAW>', str(raw)), ('<WORK>', work), *tokens])


# Decks with event instances are tracked apart from the analog invariant.
EXCLUDED_DIRS = ('tests/circuits/mixed_signal/',)


def repo_decks():
    """Tracked .cir/.sp decks under DECK_ROOTS, in path order."""
    listing = subprocess.run(['git', '-C', str(REPO), 'ls-files', '-z', '--', *DECK_ROOTS],
                             capture_output=True, check=True).stdout.decode()
    names = sorted(n for n in listing.split('\0')
                   if n and n.lower().endswith(DECK_SUFFIXES) and not n.startswith(EXCLUDED_DIRS))
    return [REPO / n for n in names if (REPO / n).is_file()]


def build_jobs(args, population=None):
    """{key: callable(neospice) -> record} for the whole population.

    A scope overlay names the manifest it was built on. When the KiCad inputs
    are another manifest whose case or fixture count differs from the scope's
    (a regenerated manifest that dropped a case), the scope is accepted only
    when `population` accepts the set of KiCad deck keys it gives: `check`
    requires exactly the frozen KiCad decks, `refreeze` the frozen decks
    outside the re-frozen cases.
    """
    jobs = {}
    tokens = [('<REPO>', str(REPO))]
    for deck in repo_decks():
        key = str(deck.relative_to(REPO))
        jobs[key] = (lambda n, d=deck: run_deck(n, d, d.parent, [], tokens))
    if args.kicad_inputs:
        inputs, corpus = Path(args.kicad_inputs).resolve(), Path(args.kicad_corpus).resolve()
        manifest = json.loads((inputs / 'manifest.json').read_text())
        excluded, counts_differ = set(), False
        if args.kicad_scope:
            scope = json.loads(Path(args.kicad_scope).read_text())
            manifest_sha = hashlib.sha256((inputs / 'manifest.json').read_bytes()).hexdigest()
            excluded = {c for e in scope['exclusions'] for c in e['case_ids']}
            base = scope['base_manifest']
            if base['sha256'] != manifest_sha:
                # The manifest embeds the SHA-256 of the generator sources, so it
                # differs whenever tools/compare_kicad_models.py or its siblings
                # changed. Case IDs do not depend on them: accept the scope when
                # every excluded ID exists and the case and fixture counts agree
                # (or, after a case left the manifest, the population check below).
                ids = {c['case_id'] for c in manifest['cases']}
                fixtures = sum(len(c['fixtures']) for c in manifest['cases'])
                if not excluded <= ids:
                    raise SystemExit('scope names a different input manifest')
                counts_differ = (base['cases'], base['fixtures']) != (len(ids), fixtures)
        ktokens = [('<CORPUS>', str(corpus)), ('<ASSETS>', str(inputs / 'assets'))]
        for case in manifest['cases']:
            if case['case_id'] in excluded:
                continue
            for item in case['fixtures']:
                key = f"kicad/{case['case_id']}/{item['variant']}"
                template = inputs / item['assets']['netlist']['path']
                jobs[key] = (lambda n, t=template: run_kicad(n, t, corpus, inputs, ktokens))
        if counts_differ and (population is None or
                              not population({k for k in jobs if k.startswith('kicad/')})):
            raise SystemExit('scope names a different input manifest')
    return jobs


def run_kicad(neospice, template, corpus, inputs, tokens):
    text = template.read_text().replace(CORPUS_TOKEN, str(corpus)).replace(ASSET_TOKEN, str(inputs / 'assets'))
    with tempfile.TemporaryDirectory(prefix='analog-baseline-deck-') as work:
        deck = Path(work) / 'fixture.cir'
        deck.write_text(text)
        return run_deck(neospice, deck, work, ['-D', 'ngbehavior=psa'], tokens + [('<DECKDIR>', work)])


def run_all(jobs, neospice, workers, repeat):
    """{key: [record, ...]} with `repeat` runs per deck."""
    done = [0]

    def work(item):
        key, job = item
        result = key, [job(neospice) for _ in range(repeat)]
        done[0] += 1
        if done[0] % 5000 == 0:
            print(f'{done[0]}/{len(jobs)} decks run', file=sys.stderr, flush=True)
        return result
    with ThreadPoolExecutor(max_workers=workers) as pool:
        return dict(pool.map(work, jobs.items()))


def source_state():
    def git(*a):
        return subprocess.run(['git', '-C', str(REPO), *a], capture_output=True, text=True).stdout.strip()
    return dict(commit=git('rev-parse', 'HEAD'), branch=git('rev-parse', '--abbrev-ref', 'HEAD'))


def file_sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def freeze(args):
    neospice = Path(args.neospice).resolve()
    jobs = build_jobs(args)
    runs = run_all(jobs, neospice, args.jobs, 2)
    decks, nondeterministic = classify_runs(runs)
    counts = deck_counts(decks, nondeterministic)
    baseline = dict(
        schema=SCHEMA, **source_state(),
        neospice_sha256=file_sha(neospice),
        command='neospice DECK [-D ngbehavior=psa for kicad/ keys] -o RAW',
        timeout_seconds=TIMEOUT_SECONDS,
        kicad=dict(manifest_sha256=file_sha(Path(args.kicad_inputs) / 'manifest.json'),
                   scope_sha256=file_sha(args.kicad_scope) if args.kicad_scope else None)
        if args.kicad_inputs else None,
        fields=list(FIELDS), counts=counts,
        nondeterministic=nondeterministic, decks=decks)
    write_baseline(args.output, baseline)
    print(json.dumps(counts, indent=2))
    print(f'nondeterministic: {len(nondeterministic)}')
    return 0


def deck_counts(decks, nondeterministic):
    """{'kicad'|'repo': {total, success, failure, nondeterministic}}."""
    counts = {}
    for key, value in list(decks.items()) + [(k, None) for k in nondeterministic]:
        source = 'kicad' if key.startswith('kicad/') else 'repo'
        c = counts.setdefault(source, dict(total=0, success=0, failure=0, nondeterministic=0))
        c['total'] += 1
        if value is None:
            c['nondeterministic'] += 1
        elif value[0] == 0 and value[1] is not None:
            c['success'] += 1
        else:
            c['failure'] += 1
    return counts


def classify_runs(runs):
    """(decks, nondeterministic) from {key: [first, second]} records."""
    decks, nondeterministic = {}, {}
    for key in sorted(runs):
        first, second = runs[key]
        if 'timeout' in (first['exit'], second['exit']):
            nondeterministic[key] = dict(
                differing=['exit'] if first['exit'] != second['exit'] else [],
                reason=f'exceeded the {TIMEOUT_SECONDS} s wall-clock limit; completion depends on machine load')
        elif first == second:
            decks[key] = [first[f] for f in FIELDS]
        else:
            nondeterministic[key] = dict(
                differing=[f for f in FIELDS if first[f] != second[f]],
                reason='two runs of the same binary on the same deck differ')
    return decks, nondeterministic


HEADER = ('schema', 'commit', 'branch', 'neospice_sha256', 'command', 'timeout_seconds',
          'kicad', 'refrozen', 'fields', 'counts', 'nondeterministic')


def write_baseline(path, baseline):
    """One header field per line, then one deck per line, in key order."""
    out = Path(path)
    out.parent.mkdir(parents=True, exist_ok=True)
    with out.open('w') as fh:
        fh.write('{\n')
        for name in HEADER:
            if name in baseline:
                fh.write(f'{json.dumps(name)}: {json.dumps(baseline[name], sort_keys=True)},\n')
        fh.write('"decks": {\n')
        fh.write(',\n'.join(f'{json.dumps(k)}: {json.dumps(v, separators=(",", ":"))}'
                            for k, v in sorted(baseline['decks'].items())))
        fh.write('\n}\n}\n')


def refreeze(args):
    """Re-freeze the KiCad decks of the listed cases with the binary that froze the baseline.

    For regenerated KiCad inputs whose fixtures changed for the listed cases
    only. The binary must be the frozen one (same SHA-256), so a re-frozen
    record still means "the result before the mixed-signal work". Every deck of
    a listed case is run twice, as `freeze` does; a listed case that no longer
    has a fixture loses its decks. Outside the listed cases the KiCad
    population must be unchanged. The baseline records each re-freeze under
    "refrozen".
    """
    path = Path(args.baseline)
    baseline = json.loads(path.read_text())
    if baseline.get('schema') != SCHEMA:
        raise SystemExit('unsupported baseline schema')
    neospice = Path(args.neospice).resolve()
    if file_sha(neospice) != baseline['neospice_sha256']:
        raise SystemExit(f'{neospice} is not the binary that froze the baseline '
                         f"(SHA-256 {baseline['neospice_sha256']})")
    if not args.kicad_inputs:
        raise SystemExit('refreeze needs --kicad-inputs and --kicad-corpus')
    listed = set(json.loads(Path(args.cases).read_text()))

    def outside(keys):
        return {k for k in keys if k.startswith('kicad/') and k.split('/')[1] not in listed}
    frozen_keys = set(baseline['decks']) | set(baseline['nondeterministic'])

    def population(keys):
        return outside(keys) == outside(frozen_keys)
    jobs = build_jobs(args, population)
    if not population(set(jobs)):
        raise SystemExit('the KiCad population outside the listed cases changed')
    rerun = {k: v for k, v in jobs.items() if k.startswith('kicad/') and k.split('/')[1] in listed}
    runs = run_all(rerun, neospice, args.jobs, 2)
    decks, nondeterministic = classify_runs(runs)
    stale = sorted(k for k in frozen_keys if k.startswith('kicad/') and k.split('/')[1] in listed)
    removed = sorted(set(stale) - set(rerun))
    for key in stale:
        baseline['decks'].pop(key, None)
        baseline['nondeterministic'].pop(key, None)
    baseline['decks'].update(decks)
    baseline['nondeterministic'].update(nondeterministic)
    baseline['nondeterministic'] = dict(sorted(baseline['nondeterministic'].items()))
    baseline['counts'] = deck_counts(baseline['decks'], baseline['nondeterministic'])
    manifest_sha = file_sha(Path(args.kicad_inputs) / 'manifest.json')
    baseline['kicad'] = dict(baseline['kicad'], manifest_sha256=manifest_sha)
    baseline.setdefault('refrozen', []).append(dict(
        manifest_sha256=manifest_sha, reason=args.reason, cases=len(listed),
        decks_rerun=len(rerun), nondeterministic=sorted(nondeterministic), decks_removed=removed))
    write_baseline(args.output, baseline)
    print(json.dumps(dict(decks_rerun=len(rerun), decks_removed=removed,
                          nondeterministic=sorted(nondeterministic), counts=baseline['counts']), indent=2))
    return 0


def is_success(record):
    return record['exit'] == 0 and record['raw'] is not None


def load_accepted(path, frozen):
    """{key: entry} from the accepted-changes file; {} when it does not exist."""
    path = Path(path) if path else None
    if path is None or not path.exists():
        return {}
    data = json.loads(path.read_text())
    if data.get('schema') != ACCEPTED_SCHEMA:
        raise SystemExit(f'{path}: unsupported accepted-changes schema')
    accepted = {}
    for entry in data['entries']:
        key = entry['key']
        missing = [k for k in ('field', 'category', 'reason', 'baseline_io', 'io') if not entry.get(k)]
        if missing:
            raise SystemExit(f'{path}: entry {key} lacks {missing}')
        if entry['field'] not in ('stdout', 'stderr'):
            raise SystemExit(f'{path}: entry {key}: field must be stdout or stderr')
        if key in accepted:
            raise SystemExit(f'{path}: entry {key} listed twice')
        if key not in frozen:
            raise SystemExit(f'{path}: entry {key} is not a deck of the baseline')
        accepted[key] = entry
    return accepted


def record_hash(record):
    """Hash of a record (a dict of FIELDS, or the frozen list in FIELDS order)."""
    values = record if isinstance(record, list) else [record[f] for f in FIELDS]
    return sha(json.dumps(values).encode(), 16)


def load_outcomes(path, frozen, accepted):
    """{key: entry} from the accepted outcome changes file; {} when none."""
    path = Path(path) if path else None
    if path is None or not path.exists():
        return {}
    data = json.loads(path.read_text())
    if data.get('schema') != OUTCOME_SCHEMA:
        raise SystemExit(f'{path}: unsupported accepted-outcomes schema')
    outcomes = {}
    for entry in data['entries']:
        key = entry.get('key')
        missing = [k for k in ('kind', 'category', 'reason', 'baseline_record', 'record', 'record_hash',
                               'ngspice47') if not entry.get(k)]
        if missing:
            raise SystemExit(f'{path}: entry {key} lacks {missing}')
        if key in outcomes:
            raise SystemExit(f'{path}: entry {key} listed twice')
        if key not in frozen:
            raise SystemExit(f'{path}: entry {key} is not a deck of the baseline')
        if key in accepted:
            raise SystemExit(f'{path}: entry {key} is also an accepted log change')
        if entry['kind'] not in OUTCOME_KINDS:
            raise SystemExit(f'{path}: entry {key}: kind must be one of {OUTCOME_KINDS}')
        record = entry['record']
        if sorted(record) != sorted(FIELDS) or record_hash(record) != entry['record_hash']:
            raise SystemExit(f'{path}: entry {key}: record and record_hash disagree')
        if record_hash(frozen[key]) != entry['baseline_record']:
            raise SystemExit(f'{path}: entry {key}: baseline_record is not the frozen record')
        old = dict(zip(FIELDS, frozen[key]))
        evidence = entry['ngspice47']
        if 'exit' not in evidence:
            raise SystemExit(f'{path}: entry {key}: ngspice47 lacks the exit status')
        if entry['kind'] == 'success-to-failure':
            if not is_success(old) or is_success(record) or record['raw'] is not None \
                    or not evidence.get('message'):
                raise SystemExit(f'{path}: entry {key}: not a success-to-failure entry with evidence')
        elif entry['kind'] == 'raw-change-ngspice47-fails':
            exit_status = evidence['exit']
            if not is_success(old) or not is_success(record) or record['raw'] == old['raw'] \
                    or not isinstance(exit_status, int) or isinstance(exit_status, bool) \
                    or exit_status == 0 or not evidence.get('message'):
                raise SystemExit(f'{path}: entry {key}: not a raw change on a deck that '
                                 'ngspice 47 fails, with its exit status and message')
        else:
            if not is_success(old) or not is_success(record) or record['raw'] == old['raw'] \
                    or not evidence.get('values'):
                raise SystemExit(f'{path}: entry {key}: not a raw-change entry with evidence')
        outcomes[key] = entry
    return outcomes


def compare(baseline, current, listed, accepted=None, outcomes=None):
    """Differences between the frozen baseline and a fresh run.

    `current` is {key: record}. Returns a list of (kind, key, detail); the kinds
    accepted-log-change and accepted-outcome-change are not problems.
    """
    accepted = accepted or {}
    outcomes = outcomes or {}
    problems = []
    frozen = baseline['decks']
    for key in sorted(frozen):
        if key not in current:
            problems.append(('missing', key, 'deck not run'))
            continue
        old = dict(zip(FIELDS, frozen[key]))
        new = current[key]
        entry = accepted.get(key)
        outcome = outcomes.get(key)
        if all(old[f] == new[f] for f in FIELDS):
            if entry:
                problems.append(('accepted-unused', key, 'listed log change did not happen'))
            if outcome:
                problems.append(('accepted-unused', key, 'listed outcome change did not happen'))
            continue
        if outcome:
            if record_hash(old) == outcome['baseline_record'] and all(
                    new[f] == outcome['record'][f] for f in FIELDS):
                problems.append(('accepted-outcome-change', key, outcome['category']))
            else:
                problems.append(('accepted-outcome-mismatch', key,
                                 f"listed {outcome['baseline_record']}->{outcome['record_hash']}, "
                                 f"found {record_hash(old)}->{record_hash(new)}"))
            continue
        changed = [f for f in FIELDS if old[f] != new[f]]
        if entry and changed == ['io']:
            if entry['baseline_io'] == old['io'] and entry['io'] == new['io']:
                problems.append(('accepted-log-change', key, entry['category']))
            else:
                problems.append(('accepted-log-mismatch', key,
                                 f"listed {entry['baseline_io']}->{entry['io']}, "
                                 f"found {old['io']}->{new['io']}"))
            continue
        if is_success(old):
            problems.append(('changed-success', key,
                             [f for f in FIELDS if old[f] != new[f]]))
        elif is_success(new):
            problems.append(('failure->success' if key in listed else 'failure->success-unlisted',
                             key, 'listed' if key in listed else 'not in failure-to-success file'))
        else:
            problems.append(('changed-failure', key, [f for f in FIELDS if old[f] != new[f]]))
    for key in sorted(set(current) - set(frozen) - set(baseline['nondeterministic'])):
        problems.append(('new-deck', key, 'not in baseline'))
    return problems


def check(args):
    baseline = json.loads(Path(args.baseline).read_text())
    if baseline.get('schema') != SCHEMA:
        raise SystemExit('unsupported baseline schema')
    neospice = Path(args.neospice).resolve()
    frozen_kicad = {k for k in [*baseline['decks'], *baseline['nondeterministic']] if k.startswith('kicad/')}
    jobs = build_jobs(args, lambda keys: keys == frozen_kicad)
    skip = set(baseline['nondeterministic'])
    runs = run_all({k: v for k, v in jobs.items() if k not in skip}, neospice, args.jobs, 1)
    current = {k: v[0] for k, v in runs.items()}
    listed_path = Path(args.failure_to_success)
    text = listed_path.read_text() if listed_path.exists() else ''
    words = set(re.findall(r'[^\s`|,:;()\[\]"\'*]+', text))
    listed = {key for key in baseline['decks'] if key in words}
    accepted = load_accepted(getattr(args, 'accepted', None), baseline['decks'])
    outcomes = load_outcomes(getattr(args, 'accepted_outcomes', None), baseline['decks'], accepted)
    if not args.kicad_inputs:
        # Repository decks only (--repo-only): the KiCad decks were not run.
        baseline = dict(baseline, decks={k: v for k, v in baseline['decks'].items()
                                         if not k.startswith('kicad/')})
    problems = compare(baseline, current, listed, accepted, outcomes)
    accepted_changes = [p for p in problems if p[0] == 'accepted-log-change']
    outcome_changes = [p for p in problems if p[0] == 'accepted-outcome-change']
    problems = [p for p in problems if p[0] not in ('accepted-log-change', 'accepted-outcome-change')]
    for kind, key, detail in problems:
        print(f'{kind}\t{key}\t{detail}')
    unlisted = [p for p in problems if p[0] != 'failure->success']
    by_category = {}
    for _, _, category in accepted_changes:
        by_category[category] = by_category.get(category, 0) + 1
    by_outcome = {}
    for _, _, category in outcome_changes:
        by_outcome[category] = by_outcome.get(category, 0) + 1
    print(f'decks checked: {len(current)}; nondeterministic skipped: {len(skip)}; '
          f'differences: {len(problems)}; failure->success listed: {len(problems) - len(unlisted)}; '
          f'accepted log changes: {len(accepted_changes)} {json.dumps(by_category, sort_keys=True)}; '
          f'accepted outcome changes: {len(outcome_changes)} {json.dumps(by_outcome, sort_keys=True)}')
    print('no change' if not problems else 'DIFFERENCES FOUND')
    return 1 if unlisted else 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('action', choices=('freeze', 'check', 'refreeze'))
    parser.add_argument('--neospice', type=Path, default=REPO / 'build/neospice')
    parser.add_argument('--kicad-inputs', type=Path, help='frozen inputs from kicad_experiment.py freeze')
    parser.add_argument('--kicad-corpus', type=Path, help='KiCad Models directory of the pinned revision')
    parser.add_argument('--kicad-scope', type=Path, help='scope overlay; its excluded cases are not run')
    parser.add_argument('--output', type=Path, default=DEFAULT_BASELINE, help='freeze: baseline file')
    parser.add_argument('--baseline', type=Path, default=DEFAULT_BASELINE, help='check: baseline file')
    parser.add_argument('--failure-to-success', type=Path, default=DEFAULT_FAILURE_TO_SUCCESS)
    parser.add_argument('--accepted', type=Path, default=None,
                        help='check: accepted log changes (JSON); none when omitted')
    parser.add_argument('--accepted-outcomes', type=Path, default=None,
                        help='check: accepted outcome changes (JSON); none when omitted')
    parser.add_argument('--cases', type=Path,
                        help='refreeze: JSON list of the KiCad case IDs whose fixtures changed')
    parser.add_argument('--reason', help='refreeze: why the listed fixtures changed')
    parser.add_argument('--jobs', type=int, default=8)
    args = parser.parse_args(argv)
    if bool(args.kicad_inputs) != bool(args.kicad_corpus):
        parser.error('--kicad-inputs and --kicad-corpus go together')
    if not 1 <= args.jobs <= 16:
        parser.error('--jobs must be 1..16')
    if args.action == 'refreeze':
        if not (args.cases and args.reason):
            parser.error('refreeze needs --cases and --reason')
        if args.output == DEFAULT_BASELINE and args.baseline != DEFAULT_BASELINE:
            args.output = args.baseline
        return refreeze(args)
    return freeze(args) if args.action == 'freeze' else check(args)


if __name__ == '__main__':
    sys.exit(main())
