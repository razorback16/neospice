#!/usr/bin/env python3
"""Freeze and verify KiCad experiment inputs before running any simulator.

This preserves the historical generator's population, including its limitations.
A declaration identity describes where a case originated, not which duplicate
or nested declaration a simulator resolves through a whole-library include.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import subprocess

from test_kicad_models import (
    extract_models, extract_subcircuits, make_model_test, make_subcircuit_test,
)
from compare_kicad_models import make_isolated_driven_netlist
import digital_scope

SCHEMA = 'neospice-kicad-inputs-v1'
CORPUS_REVISION = 'a8688952bcaab19f567bc4db237b60bde03ef310'
CORPUS_TOKEN = '__KICAD_MODELS_ROOT__'
ASSET_TOKEN = '__FROZEN_ASSETS_ROOT__'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def canonical(data):
    return json.dumps(data, sort_keys=True, separators=(',', ':'),
                      ensure_ascii=True, allow_nan=False).encode()


def case_id(identity):
    """Paths relative to Models; kind, lexical scope and occurrence are required."""
    required = {'file', 'kind', 'scope', 'name', 'occurrence'}
    if set(identity) != required or identity['kind'] not in ('model', 'subckt'):
        raise ValueError('invalid declaration identity')
    path = Path(identity['file'])
    if path.is_absolute() or '..' in path.parts or not identity['name']:
        raise ValueError('identity needs a relative corpus path and nonempty name')
    if not isinstance(identity['occurrence'], int) or identity['occurrence'] < 1:
        raise ValueError('occurrence must be a positive integer')
    return 'case-v1-' + digest(canonical(identity))


def declarations(text, relative_file):
    """Record lexical subcircuit/library scopes, without claiming SPICE resolution.

    Scope entries carry occurrences, so two same-named enclosing subcircuits
    cannot conflate their internal declarations. Line numbers are provenance;
    blank-line changes do not change identity.
    """
    scope, counts, result = [], Counter(), {}
    for number, raw in enumerate(text.split('\n'), 1):
        tokens = raw.strip().split()
        if not tokens:
            continue
        directive = tokens[0].lower()
        if directive in ('.ends', '.endl'):
            closing = 'subckt' if directive == '.ends' else 'lib'
            for index in range(len(scope) - 1, -1, -1):
                if scope[index]['kind'] == closing:
                    del scope[index:]
                    break
        elif directive in ('.model', '.subckt', '.lib') and len(tokens) > 1:
            # .lib FILE SECTION is an inclusion, not a section declaration.
            if directive == '.lib' and len(tokens) != 2:
                continue
            kind, name = directive[1:], tokens[1]
            key = (canonical(scope), kind, name.lower())
            counts[key] += 1
            identity = dict(file=relative_file, kind=kind, scope=list(scope),
                            name=name.lower(), occurrence=counts[key])
            if kind != 'lib':
                result[number] = dict(identity=identity, case_id=case_id(identity),
                                      source_line=number, declared_name=name)
            if kind in ('subckt', 'lib'):
                scope.append(dict(kind=kind, name=name.lower(), occurrence=counts[key]))
    return result


def source_inventory(root):
    result = {}
    for path in sorted(root.rglob('*')):
        if path.is_symlink():
            raise ValueError(f'corpus symlink requires explicit handling: {path}')
        if path.is_file():
            result[path.relative_to(root).as_posix()] = digest(path.read_bytes())
    if not result:
        raise ValueError('empty corpus')
    return result


def write_asset(output, text):
    raw = text.encode()
    sha = digest(raw)
    path = output / 'assets' / (sha + '.txt')
    if path.exists():
        if path.read_bytes() != raw:
            raise ValueError('asset hash collision')
    else:
        path.write_bytes(raw)
    return dict(path=path.relative_to(output).as_posix(), sha256=sha, bytes=len(raw))


def fixture(output, variant, netlist, library=None):
    assets = {}
    if library is not None:
        assets['library'] = write_asset(output, library)
        netlist = netlist.replace('__ISO_LIB__', ASSET_TOKEN + '/' +
                                  Path(assets['library']['path']).name)
    assets['netlist'] = write_asset(output, netlist)
    return dict(variant=variant, fixture_id='fixture-v1-' + digest(canonical(assets)),
                assets=assets)


def freeze(root, output, *, revision=CORPUS_REVISION, check_revision=True):
    root, output = root.resolve(), output.resolve()
    if output.exists():
        raise ValueError('output already exists; choose a new experiment directory')
    if output == root or root in output.parents:
        raise ValueError('experiment output must be outside the corpus')
    if check_revision:
        actual = subprocess.check_output(
            ['git', '-C', str(root), 'rev-parse', 'HEAD'], text=True).strip()
        if actual != revision:
            raise ValueError(f'expected corpus revision {revision}, got {actual}')
        dirty = subprocess.check_output(
            ['git', '-C', str(root), 'status', '--porcelain'], text=True)
        if dirty.strip():
            raise ValueError('corpus checkout is dirty')
    generators = [Path(__file__), Path(__file__).with_name('test_kicad_models.py'),
                  Path(__file__).with_name('compare_kicad_models.py')]
    generator_hashes = {p.name: digest(p.read_bytes()) for p in generators}
    inventory = source_inventory(root)
    output.mkdir(parents=True)
    (output / 'assets').mkdir()
    cases, not_generated = [], []
    extensions = {'.lib', '.mod', '.sub', '.spice', '.cir'}
    # Exact historical extension selection, including its case sensitivity.
    files = [root / p for p in inventory if Path(p).suffix in extensions]
    for source in files:
        relative = source.relative_to(root).as_posix()
        index = declarations(source.read_text(errors='replace'), relative)
        generated = []
        for name, model_type, path, metadata in extract_models(source, with_source=True):
            generated.append(('model', name, model_type,
                              make_model_test(name, model_type, path), metadata))
        for name, ports, path, roles, params, metadata in extract_subcircuits(source, with_source=True):
            generated.append(('subckt', name, f'{len(ports)}-port',
                              make_subcircuit_test(name, ports, path, roles, params), metadata))
        selected = set()
        for kind, name, info, netlist, metadata in generated:
            entry = index.get(metadata['line'])
            if not entry or entry['identity']['kind'] != kind or entry['declared_name'] != name:
                raise ValueError(f'cannot locate generated declaration: {relative}:{metadata}')
            selected.add(entry['case_id'])
            if not netlist:
                not_generated.append(dict(entry, reason='historical_generator_returned_no_fixture'))
                continue
            primary = netlist.replace(str(root), CORPUS_TOKEN)
            row = dict(entry, info=info, source_sha256=inventory[relative],
                       fixture_resolution='whole_library_name_lookup',
                       fixtures=[fixture(output, 'primary', primary)])
            # Plan rescue for every subcircuit before simulator outcomes exist.
            # This extraction is heuristic and is retained as a separate experiment.
            if kind == 'subckt':
                rescue, library = make_isolated_driven_netlist(netlist)
                if rescue is not None and library is not None:
                    row['fixtures'].append(fixture(output, 'isolated_driven',
                                                    rescue.replace(str(root), CORPUS_TOKEN), library))
                else:
                    row['rescue_unavailable'] = 'historical_isolation_generator_could_not_extract'
            cases.append(row)
        for entry in index.values():
            if entry['case_id'] not in selected:
                not_generated.append(dict(entry, reason='not_selected_by_historical_generator'))
    keys = [c['case_id'] for c in cases]
    if len(keys) != len(set(keys)):
        raise ValueError('duplicate declaration identities in generated cohort')
    aliases = Counter((c['identity']['file'], c['identity']['kind'],
                       c['identity']['name']) for c in cases)
    for row in cases:
        i = row['identity']
        row['same_file_kind_name_cases'] = aliases[(i['file'], i['kind'], i['name'])]
    if inventory != source_inventory(root):
        raise ValueError('corpus changed while freezing inputs')
    if generator_hashes != {p.name: digest(p.read_bytes()) for p in generators}:
        raise ValueError('generator changed while freezing inputs')
    manifest = dict(schema=SCHEMA, corpus_revision=revision,
                    corpus_revision_verified=check_revision,
                    source_files=inventory,
                    generator_sha256=generator_hashes,
                    cases=cases, declarations_without_fixtures=not_generated,
                    fixture_policy='primary and any planned isolated_driven fixture are separate; never replace a primary result',
                    scope_note='Declaration provenance does not prove name resolution. Nested/duplicate and library-section cases retain their generated fixtures and must not be described as independently exercised declarations.',
                    pending=['runtime preflight and manifest', 'external include dependency audit',
                             'isolation dependency/scope correctness', 'held-out grouping',
                             'current reference baseline', 'full execution and outcome reporting'])
    (output / 'manifest.json').write_text(json.dumps(manifest, indent=2, allow_nan=False) + '\n')
    verify(root, output)
    return manifest


def verify(root, output):
    root, output = Path(root).resolve(), Path(output).resolve()
    manifest = json.loads((output / 'manifest.json').read_text())
    if manifest['schema'] != SCHEMA:
        raise ValueError('unsupported manifest schema')
    if source_inventory(root) != manifest['source_files']:
        raise ValueError('corpus inventory/hash mismatch')
    seen = set()
    for row in manifest['cases']:
        identity = row['identity']
        if row['case_id'] != case_id(identity) or row['case_id'] in seen:
            raise ValueError('invalid or duplicate case identity')
        seen.add(row['case_id'])
        if row['source_sha256'] != manifest['source_files'][identity['file']]:
            raise ValueError('case source hash mismatch')
        variants = [f['variant'] for f in row['fixtures']]
        if variants.count('primary') != 1 or len(variants) != len(set(variants)):
            raise ValueError('each case needs exactly one primary and distinct variants')
        for item in row['fixtures']:
            if item['fixture_id'] != 'fixture-v1-' + digest(canonical(item['assets'])):
                raise ValueError('fixture identity mismatch')
            for asset in item['assets'].values():
                path = output / asset['path']
                if path.resolve().parent != output / 'assets' or path.is_symlink():
                    raise ValueError('asset must be an ordinary file in assets')
                raw = path.read_bytes()
                if digest(raw) != asset['sha256'] or len(raw) != asset['bytes']:
                    raise ValueError(f'fixture asset mismatch: {path}')
    return manifest


# ---------------------------------------------------------------------------
# Declared scope exclusions.
#
# A scope file is a versioned overlay on a frozen input manifest. It names the
# manifest by SHA-256 and never modifies it, so the original experiment stays
# reproducible. Each exclusion records a static criterion, the hash of the
# module that implements it and the exact excluded case IDs. Excluded fixtures
# are reported as out of scope, never as a comparison outcome.
# ---------------------------------------------------------------------------

SCOPE_SCHEMA = 'neospice-kicad-scope-v1'
DIGITAL_CATEGORY = 'digital_interface'
OUT_OF_SCOPE_LABEL = {DIGITAL_CATEGORY: 'out of scope: digital interface devices'}


def scan_cases(corpus, inputs, cases):
    """{case_id: {variant: criterion result}} for every planned fixture of `cases`."""
    corpus, inputs = Path(corpus).resolve(), Path(inputs).resolve()
    scanner = digital_scope.Scanner(corpus, inputs / 'assets')
    result = {}
    for row in cases:
        for item in row['fixtures']:
            template = (inputs / item['assets']['netlist']['path']).read_text()
            result.setdefault(row['case_id'], {})[item['variant']] = digital_scope.scan_fixture(
                scanner, template, CORPUS_TOKEN, corpus, ASSET_TOKEN, inputs / 'assets', inputs)
    return result


def excluded_case_ids(scan):
    """A case is out of scope when any of its planned fixtures is."""
    return sorted(c for c, variants in scan.items() if any(r['digital'] for r in variants.values()))


def build_scope(corpus, inputs):
    """Scope overlay for a verified frozen manifest. Runs no simulator."""
    manifest = verify(corpus, inputs)
    manifest_sha = digest((Path(inputs) / 'manifest.json').read_bytes())
    scan = scan_cases(corpus, inputs, manifest['cases'])
    excluded = set(excluded_case_ids(scan))
    fixtures, cases, xspice, disagree = Counter(), [], Counter(), 0
    for row in manifest['cases']:
        variants = scan[row['case_id']]
        for variant, r in variants.items():
            if r['xspice_digital'] and row['case_id'] not in excluded:
                xspice[variant] += 1
        if row['case_id'] not in excluded:
            continue
        if len({r['digital'] for r in variants.values()}) > 1:
            disagree += 1
        for variant in variants:
            fixtures[variant] += 1
        primary = variants['primary']
        cases.append(dict(case_id=row['case_id'], file=row['identity']['file'],
                          name=row['identity']['name'],
                          flagged_variants=sorted(v for v, r in variants.items() if r['digital']),
                          evidence=(primary['evidence'] or next(
                              r['evidence'] for r in variants.values() if r['digital']))[0]))
    cases.sort(key=lambda c: c['case_id'])
    return dict(
        schema=SCOPE_SCHEMA,
        base_manifest=dict(schema=manifest['schema'], sha256=manifest_sha,
                           cases=len(manifest['cases']),
                           fixtures=sum(len(c['fixtures']) for c in manifest['cases'])),
        exclusions=[dict(
            category=DIGITAL_CATEGORY, label=OUT_OF_SCOPE_LABEL[DIGITAL_CATEGORY],
            criterion_id=digital_scope.CRITERION_ID, criterion=digital_scope.CRITERION,
            implementation=dict(path='tools/digital_scope.py',
                                sha256=digital_scope.implementation_sha256()),
            excluded_cases=len(cases),
            excluded_fixtures_by_variant=dict(sorted(fixtures.items())),
            cases_with_variant_disagreement=disagree,
            case_ids=[c['case_id'] for c in cases],
            cases=cases)],
        diagnostics=dict(
            in_scope_fixtures_with_xspice_digital_code_models=dict(sorted(xspice.items())),
            note='XSPICE A devices with digital code models are not excluded by this criterion; '
                 'they remain in the comparison accounting.'),
        note='Overlay on the frozen manifest named by base_manifest.sha256, which is unchanged. '
             'Excluded cases are reported as out of scope, never as a comparison status.')


def load_scope(path):
    scope = json.loads(Path(path).read_text())
    if scope.get('schema') != SCOPE_SCHEMA:
        raise ValueError('unsupported scope schema')
    return scope


def verify_scope(corpus, inputs, scope, *, rescan=True):
    """Check a scope overlay against its frozen manifest and, by default, rescan.

    The rescan must reproduce the recorded case IDs with the current criterion
    implementation, so a stale or edited exclusion list cannot be used.
    """
    manifest = verify(corpus, inputs)
    actual = digest((Path(inputs) / 'manifest.json').read_bytes())
    if scope['base_manifest']['sha256'] != actual:
        raise ValueError('scope names a different input manifest')
    known = {c['case_id'] for c in manifest['cases']}
    for exclusion in scope['exclusions']:
        if exclusion['category'] != DIGITAL_CATEGORY:
            raise ValueError(f"unknown scope category {exclusion['category']}")
        ids = exclusion['case_ids']
        if ids != sorted(set(ids)) or not set(ids) <= known or len(ids) != exclusion['excluded_cases']:
            raise ValueError('scope case IDs are unsorted, duplicated, unknown or miscounted')
        if exclusion['implementation']['sha256'] != digital_scope.implementation_sha256():
            raise ValueError('scope was built by a different criterion implementation; rebuild it')
        if rescan and excluded_case_ids(scan_cases(corpus, inputs, manifest['cases'])) != ids:
            raise ValueError('scope case IDs do not reproduce from the inputs')
    return manifest


def scope_case_ids(scope):
    """{case_id: category} for every excluded case."""
    return {c: e['category'] for e in scope['exclusions'] for c in e['case_ids']}


def apply_scope(outcomes, excluded):
    """Split archived fixture outcomes into in-scope counts and out-of-scope counts.

    `outcomes` are rows with case_id, variant and status. `excluded` maps case
    IDs to a category. Out-of-scope fixtures are counted by category only; the
    status they had before the exclusion is kept separately for disclosure.
    """
    in_scope, out_of_scope, prior = {}, {}, {}
    for row in outcomes:
        variant = row['variant']
        category = excluded.get(row['case_id'])
        if category is None:
            in_scope.setdefault(variant, Counter())[row['status']] += 1
        else:
            out_of_scope.setdefault(variant, Counter())[category] += 1
            prior.setdefault(variant, Counter())[row['status']] += 1
    plain = lambda d: {k: dict(sorted(v.items())) for k, v in sorted(d.items())}
    return dict(counts_by_variant=plain(in_scope), out_of_scope_by_variant=plain(out_of_scope),
                out_of_scope_prior_status_by_variant=plain(prior))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('freeze', 'verify', 'scope', 'verify-scope'))
    parser.add_argument('--corpus', type=Path, required=True, help='pinned KiCad Models directory')
    parser.add_argument('--output', type=Path, required=True, help='new local experiment directory')
    parser.add_argument('--scope', type=Path,
                        help='scope overlay to write (scope) or check (verify-scope)')
    args = parser.parse_args()
    if args.action in ('scope', 'verify-scope'):
        if args.scope is None:
            parser.error('--scope is required')
        if args.action == 'scope':
            if args.scope.exists():
                parser.error('--scope output already exists')
            scope = build_scope(args.corpus, args.output)
            args.scope.write_text(json.dumps(scope, indent=1, sort_keys=True, allow_nan=False) + '\n')
        else:
            scope = load_scope(args.scope)
            verify_scope(args.corpus, args.output, scope)
        exclusion = scope['exclusions'][0]
        print(json.dumps(dict(base_manifest_sha256=scope['base_manifest']['sha256'],
                              criterion_id=exclusion['criterion_id'],
                              implementation_sha256=exclusion['implementation']['sha256'],
                              excluded_cases=exclusion['excluded_cases'],
                              excluded_fixtures_by_variant=exclusion['excluded_fixtures_by_variant'],
                              scope_sha256=digest(args.scope.read_bytes())), indent=2))
        return
    manifest = freeze(args.corpus, args.output) if args.action == 'freeze' else verify(args.corpus, args.output)
    print(json.dumps(dict(cases=len(manifest['cases']),
                          fixtures=sum(len(c['fixtures']) for c in manifest['cases']),
                          declarations_without_fixtures=len(manifest['declarations_without_fixtures']),
                          manifest_sha256=digest((args.output / 'manifest.json').read_bytes())), indent=2))


if __name__ == '__main__':
    main()
