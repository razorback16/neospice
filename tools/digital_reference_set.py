#!/usr/bin/env python3
"""Digital reference set: the 2,231 digital-scope exclusions and the 153 XSPICE
`A` cases, both fixture variants, run once with the pinned ngspice 47 CLI.

Cases come from the frozen generator's manifest (`tools/kicad_experiment.py`
freeze output): the case IDs and fixture hashes are the manifest's. The
comparison invocation is `-n -D ngbehavior=psa -b in.cir -r op.raw`, run in a
fresh directory that holds the deck as `in.cir`.

Per case and variant the record keeps (see `record_for`): case ID, variant,
fixture and deck hashes, invocation, category (`U` first match, `N/O` first
match, `A`), last stage reached, diagnostics, exit status, `.op` completion,
extra analyses, the ordered OP columns (full names, values as hex floats) and
the port-count classification read from the message and its stage
(frontend/subckt.c:1163-1174: expansion, before bridging).

Subcommands:
  run     run every case, write `reference.jsonl` and `summary.json`
  finalize  add `code_models` (from the text goldens' expanded listing) and the
            golden stage to `reference.jsonl`; write `counts.md`
  decklist  write every deck as `<dir>/<case>.<variant>.cir` and a deck list
            for `tools/check_trace_build.py --deck-list` (the identity gate)
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import kicad_experiment as ke  # noqa: E402
import run_kicad_experiment as rke  # noqa: E402

COMPARISON_ARGS = ['-n', '-D', 'ngbehavior=psa', '-b', 'in.cir', '-r', 'op.raw']
A_LIBRARIES = ['Digital Logic/' + n + '.lib'
               for n in ('54hcxx', '54ALS', '54fxx', '74fxx', '54actxx', '54hctxx')]
VARIANTS = ('primary', 'isolated_driven')
TRACE_ENV = 'NGSPICE_EVT_TRACE'
# The XSPICE digital code-model library (icm/digital/modpath.lst) and the
# event-capable extras, in the order the library lists them.
CODE_MODELS = ('adc_bridge dac_bridge bidi_bridge d_and d_buffer d_dff d_dlatch d_fdiv d_genlut '
               'd_inverter d_jkff d_lut d_nand d_nor d_open_c d_open_e d_or d_osc d_process '
               'd_pulldown d_pullup d_pwm d_ram d_source d_srff d_srlatch d_state d_tff '
               'd_tristate d_xnor d_xor d_cosim').split()
PORT_COUNT = re.compile(r'Too (few|many) parameters for subcircuit type "([^"]*)" '
                        r'\(instance: ([^)]*)\)')
PORT_COUNT_SOURCE = 'frontend/subckt.c:1163-1174'


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def safe_id(text):
    return re.sub(r'[^A-Za-z0-9_.-]+', '_', text)


def hexfloat(value):
    return float(value).hex() if isinstance(value, (int, float)) else value


def build_cases(manifest_path, corpus, scope_path, verify_inputs=True):
    """The reference cases, both variants, from the frozen manifest.

    The manifest directory must be a `kicad_experiment.py freeze` output made
    by the current generator files; `verify` re-hashes its assets and the
    corpus. Categories: `U` or `N/O` from the scope's first-match evidence
    kind (`primitive` or `interface`), `A` for the XSPICE digital cases of the
    six `Digital Logic/` libraries that the scope does not exclude.
    """
    manifest_path, corpus = Path(manifest_path).resolve(), Path(corpus).resolve()
    inputs = manifest_path.parent
    if verify_inputs:
        manifest = ke.verify(corpus, inputs)
    else:
        manifest = json.loads(manifest_path.read_text())
    tools = Path(ke.__file__).resolve().parent
    current = {n: ke.digest((tools / n).read_bytes())
               for n in ('kicad_experiment.py', 'test_kicad_models.py', 'compare_kicad_models.py')}
    scope = ke.load_scope(scope_path)
    group = scope['exclusions'][0]
    excluded = {c['case_id']: c for c in group['cases']}
    by_id = {c['case_id']: c for c in manifest['cases']}
    missing = sorted(set(excluded) - set(by_id))
    if missing:
        raise ValueError(f'{len(missing)} scope cases are not in the manifest')
    a_rows = [c for c in manifest['cases']
              if c['identity']['file'] in A_LIBRARIES and c['case_id'] not in excluded]
    scan = ke.scan_cases(corpus, inputs, a_rows)
    a_ids = sorted(c for c, v in scan.items() if any(r['xspice_digital'] for r in v.values()))
    rows = [(by_id[i], 'U' if excluded[i]['evidence']['kind'] == 'primitive' else 'N/O')
            for i in sorted(excluded)] + [(by_id[i], 'A') for i in a_ids]
    cases = []
    for row, category in rows:
        for fixture in sorted(row['fixtures'], key=lambda f: VARIANTS.index(f['variant'])):
            asset = inputs / fixture['assets']['netlist']['path']
            template = asset.read_text()
            text = template.replace(ke.CORPUS_TOKEN, str(corpus)).replace(
                ke.ASSET_TOKEN, str(inputs / 'assets'))
            cases.append(dict(
                case_id=row['case_id'], variant=fixture['variant'], category=category,
                fixture_id=fixture['fixture_id'],
                netlist_sha256=fixture['assets']['netlist']['sha256'],
                deck_sha256=sha256(text.encode()), text=text.encode(),
                file=row['identity']['file'], name=row['declared_name']))
    meta = dict(manifest_sha256=ke.digest(manifest_path.read_bytes()),
                manifest_generator_sha256=manifest['generator_sha256'],
                current_generator_sha256=current,
                generator_matches_manifest=manifest['generator_sha256'] == current,
                corpus_revision=manifest['corpus_revision'],
                scope_sha256=ke.digest(Path(scope_path).read_bytes()),
                scope_manifest_sha256=scope['base_manifest']['sha256'],
                excluded_cases=len(excluded), a_cases=len(a_ids))
    return cases, meta


def case_key(case):
    return f"{case['case_id']}.{case['variant']}"


def port_count_failure(stdout, stderr):
    """Port-count message, stream and stage, or None. Read from the text."""
    for stream, text in (('stderr', stderr), ('stdout', stdout)):
        match = PORT_COUNT.search(text)
        if match:
            return dict(kind='too_' + match.group(1), subckt=match.group(2),
                        instance=match.group(3), stream=stream, stage='expand',
                        source=PORT_COUNT_SOURCE, message=match.group(0))
    return None


def scrub(text, corpus, assets):
    return text.replace(str(corpus), '<corpus>').replace(str(assets), '<assets>')


def status_of(rec):
    """One status per run: completed, port-count failure or other failure."""
    if rec['completed_op']:
        return 'completed_duplicate_labels' if rec['duplicate_labels'] else 'completed'
    pc = rec['port_count']
    if pc:
        return pc['kind']
    return 'other_failure'


def record_for(case, result, stdout, stderr, corpus, assets):
    columns = result['op_columns']
    keys = [c['name'] for c in columns] if columns else []
    duplicates = sorted(n for n, k in Counter(keys).items() if k > 1)
    completed = bool(result['plot_complete'] and result['exit_status']['returncode'] == 0
                     and columns is not None)
    rec = dict(
        case_id=case['case_id'], variant=case['variant'], category=case['category'],
        file=case['file'], name=case['name'], fixture_id=case['fixture_id'],
        netlist_sha256=case['netlist_sha256'], deck_sha256=case['deck_sha256'],
        invocation=COMPARISON_ARGS, exit_status=result['exit_status'],
        failure_class=result['failure_class'],
        suppressed_failure_class=result['suppressed_failure_class'],
        last_stage=result['last_stage'], completed_op=completed,
        plot_complete=result['plot_complete'], duplicate_labels=duplicates,
        port_count=port_count_failure(stdout, stderr),
        diagnostics=dict(count=result['diagnostics']['count'],
                         truncated=result['diagnostics']['truncated'],
                         lines=[dict(stream=d['stream'], line=scrub(d['line'], corpus, assets))
                                for d in result['diagnostics']['lines']]),
        extra_analyses=result['extra_analyses'],
        op_columns=[dict(index=c['index'], name=c['name'], occurrence=c['occurrence'],
                         key=c['key'], type=c['type'], value=hexfloat(c['value']))
                    for c in columns] if columns else None,
        code_models=None)
    rec['status'] = status_of(rec)
    return rec


def run_case(case, cli, work, corpus, assets, timeout):
    directory = work / safe_id(case_key(case))
    if directory.exists():
        shutil.rmtree(directory)
    directory.mkdir(parents=True)
    (directory / 'in.cir').write_bytes(case['text'])
    env = {k: v for k, v in os.environ.items() if k != TRACE_ENV}
    result = rke.run_simulator(cli, True, Path('in.cir'), directory, env, timeout,
                               tolerate_definition_messages=True, raw_name='op.raw')
    assert result['command'][1:] == COMPARISON_ARGS, result['command']
    stdout = (directory / 'reference.stdout').read_text(errors='replace')
    stderr = (directory / 'reference.stderr').read_text(errors='replace')
    rec = record_for(case, result, stdout, stderr, corpus, assets)
    shutil.rmtree(directory)
    return rec


def tally(records):
    """Counts per category and variant, as the design's table states them.

    `completed_op` counts every completed run; `completed_duplicate_labels`
    is the subset whose OP plot repeats a column name; `too_few` / `too_many`
    are the port-count failures read from the message; `other_failure` is the
    rest. Categories: U, N/O, A, `U+N/O` (the 2,231 exclusions) and `all`.
    """
    table = {}
    for rec in records:
        cats = [rec['category'], 'all'] + (['U+N/O'] if rec['category'] != 'A' else [])
        for cat in cats:
            cell = table.setdefault((cat, rec['variant']), Counter())
            cell['cases'] += 1
            if rec['completed_op']:
                cell['completed_op'] += 1
                if rec['duplicate_labels']:
                    cell['completed_duplicate_labels'] += 1
            elif rec['port_count']:
                cell[rec['port_count']['kind']] += 1
            else:
                cell['other_failure'] += 1
    return table


MODEL_LINE = re.compile(r'^\s*(?:\d+\s*:\s*)?\.model\s+(\S+)\s+([A-Za-z_][A-Za-z0-9_]*)', re.IGNORECASE)


def code_models_in(listing):
    """Code-model types of the `.model` cards of an expanded listing, with counts.

    The listing is the deck after expansion and translation, so it holds the
    models the U translation generated and the auto-bridge models.
    """
    counts = Counter()
    for line in listing.splitlines():
        match = MODEL_LINE.match(line)
        if match and match.group(2).lower() in CODE_MODELS:
            counts[match.group(2).lower()] += 1
    return dict(sorted(counts.items()))


def counts_markdown(records):
    """Markdown tables of `tally(records)`, one row per category and variant."""
    columns = ['cases', 'completed_op', 'completed_duplicate_labels', 'too_few', 'too_many',
               'other_failure']
    lines = ['| Category | Variant | ' + ' | '.join(columns) + ' |',
             '|---|---|' + '---:|' * len(columns)]
    for (cat, variant), cell in sorted(tally(records).items()):
        lines.append(f'| {cat} | {variant} | ' + ' | '.join(f'{cell[c]:,}' for c in columns) + ' |')
    return '\n'.join(lines) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='cmd', required=True)
    run = sub.add_parser('run')
    run.add_argument('--manifest', type=Path, required=True)
    run.add_argument('--corpus', type=Path, required=True)
    run.add_argument('--scope', type=Path, required=True)
    run.add_argument('--cli', type=Path, required=True, help='unpatched ngspice 47 CLI')
    run.add_argument('--out', type=Path, required=True)
    run.add_argument('--work', type=Path, required=True)
    run.add_argument('--jobs', type=int, default=12)
    run.add_argument('--timeout', type=float, default=60.0)
    run.add_argument('--limit', type=int, default=0)
    dl = sub.add_parser('decklist')
    dl.add_argument('--manifest', type=Path, required=True)
    dl.add_argument('--corpus', type=Path, required=True)
    dl.add_argument('--scope', type=Path, required=True)
    dl.add_argument('--decks', type=Path, required=True)
    dl.add_argument('--list', type=Path, required=True)
    fin = sub.add_parser('finalize')
    fin.add_argument('--out', type=Path, required=True, help='directory with reference.jsonl')
    fin.add_argument('--goldens', type=Path, required=True, help='text goldens directory')
    args = parser.parse_args()
    if args.cmd == 'finalize':
        import digital_text_goldens as dtg
        index = {}
        for line in open(args.goldens / 'index.jsonl'):
            e = json.loads(line)
            index[f"{e['case_id']}.{e['variant']}"] = e
        records = [json.loads(l) for l in open(args.out / 'reference.jsonl')]
        for rec in records:
            e = index[f"{rec['case_id']}.{rec['variant']}"]
            rec['golden_last_stage'] = e['last_stage']
            rec['code_models'] = (code_models_in(dtg.read_blob(args.goldens, e['expand']))
                                  if e['expand'] else None)
        with open(args.out / 'reference.jsonl', 'w') as fh:
            for rec in records:
                fh.write(json.dumps(rec, sort_keys=True, allow_nan=False) + '\n')
        (args.out / 'counts.md').write_text(counts_markdown(records))
        print(counts_markdown(records))
        return
    if args.cmd == 'decklist':
        cases, _ = build_cases(args.manifest, args.corpus, args.scope, verify_inputs=False)
        args.decks.mkdir(parents=True, exist_ok=True)
        with open(args.list, 'w') as fh:
            for c in cases:
                path = args.decks.resolve() / (safe_id(case_key(c)) + '.cir')
                path.write_bytes(c['text'])
                fh.write(json.dumps(dict(id=case_key(c), deck=str(path))) + '\n')
        print(len(cases), 'decks')
        return
    if args.jobs > 12:
        parser.error('at most 12 jobs')
    cases, meta = build_cases(args.manifest, args.corpus, args.scope)
    if args.limit:
        cases = cases[::max(1, len(cases) // args.limit)][:args.limit]
    corpus = args.corpus.resolve()
    assets = args.manifest.resolve().parent / 'assets'
    args.work.mkdir(parents=True, exist_ok=True)
    cli = args.cli.resolve()
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        records = list(pool.map(lambda c: run_case(c, cli, args.work.resolve(), corpus, assets,
                                                   args.timeout), cases))
    args.out.mkdir(parents=True, exist_ok=True)
    with open(args.out / 'reference.jsonl', 'w') as fh:
        for rec in records:
            fh.write(json.dumps(rec, sort_keys=True, allow_nan=False) + '\n')
    counts = {f'{c}/{v}': dict(sorted(n.items())) for (c, v), n in sorted(tally(records).items())}
    summary = dict(meta, cli=str(cli), cases=len(records), invocation=COMPARISON_ARGS,
                   counts=counts,
                   last_stage=dict(Counter(r['last_stage'] for r in records)),
                   exit_returncodes={str(k): v for k, v in Counter(
                       str(r['exit_status']['returncode']) for r in records).items()})
    (args.out / 'summary.json').write_text(json.dumps(summary, indent=1, sort_keys=True) + '\n')
    print(json.dumps(summary['counts'], indent=1))


if __name__ == '__main__':
    main()
