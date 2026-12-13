"""The digital scope criterion is static, hierarchy-aware and never a comparison class.

Only PSpice digital interface devices (N/O with DGTLNET=) are out of scope;
PSpice digital primitives (U) are compared and reported as `pspice_digital`.
"""
import json
from pathlib import Path
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import digital_scope as ds
import kicad_experiment as ke
import run_kicad_experiment as runner
import compare_kicad_models as ckm

LIBRARY = '''* mixed vendor library
Use of this model is subject to the terms below
.subckt GATE a y
+ optional: DPWR=$G_DPWR DGND=$G_DGND
U1 nand(2) DPWR DGND a a y
+ D0_GATE IO_STD
.ends
.subckt WRAP a y
X1 a y GATE
.ends
.subckt IFACE a
N1 a DGND DPWR DIN_STD DGTLNET=d IO_STD
.ends
.subckt REF a b
R1 a b 1k
D1 a b DX
.ends
.subckt SIBLING a b
U9 inv DPWR DGND a b D0 IO
.ends
.subckt OUTER a b
X1 a b INNER
.subckt INNER a b
R2 a b 2k
.ends
.ends
.subckt INNER a b
U5 buf DPWR DGND a b D0 IO
.ends
.subckt XSP a y
anand [a a] y ls_nand
.model ls_nand d_nand(rise_delay=1n)
.ends
.subckt SHORT a b c
O1 a DGND DOUT IO DGTLNET=x
.ends
.subckt IFACE2 a b
O1 a DGND DO_STD DGTLNET=d IO_STD
R1 a b 1k
.ends
.subckt IFWRAP a b
X1 a b IFACE2
.ends
.model DX D (IS=1e-14)
'''


def deck(lib, name, ports=2):
    nodes = ' '.join(f'n{i}' for i in range(ports))
    return f'* t\n.include "{lib}"\nX1 {nodes} {name}\nR1 n0 0 1k\n.op\n.end\n'


@pytest.fixture
def library(tmp_path):
    path = tmp_path / 'vendor lib' / 'mixed.lib'
    path.parent.mkdir()
    path.write_text(LIBRARY)
    return path


@pytest.mark.parametrize('name,digital,pspice', [
    ('GATE', False, True),       # direct primitive, continuation lines: compared
    ('WRAP', False, True),       # reached through a subcircuit instance
    ('IFACE', True, False),      # DGTLNET interface device: out of scope
    ('IFWRAP', True, False),     # reached through a subcircuit instance
    ('REF', False, False),       # analog sibling of digital definitions
    ('OUTER', False, False),     # the nested INNER shadows the digital one
    ('XSP', False, False),       # XSPICE digital: diagnostic only
])
def test_criterion_follows_the_instantiated_hierarchy(library, tmp_path, name, digital, pspice):
    result = ds.Scanner(tmp_path).scan_deck(deck(library, name), tmp_path)
    assert result['digital'] is digital
    assert result['pspice_digital'] is pspice
    for flag, evidence, kind in (('digital', 'evidence', 'interface'),
                                 ('pspice_digital', 'pspice_evidence', 'primitive')):
        if result[flag]:
            assert result[evidence][0]['kind'] == kind
            assert result[evidence][0]['source'] == 'corpus:vendor lib/mixed.lib'
        else:
            assert result[evidence] == []
    assert result['xspice_digital'] is (name == 'XSP')


def test_port_count_is_not_part_of_the_criterion(library, tmp_path):
    # neospice skips an X card with too few ports; the fixture still targets SHORT.
    assert ds.Scanner().scan_deck(deck(library, 'SHORT', ports=2), tmp_path)['digital']


def test_prose_and_analog_u_cards_are_not_primitives():
    assert ds.digital_card_kind('Use of this model is subject'.split()) is None
    assert ds.digital_card_kind('U1 in out 0 URCMOD l=1u'.split()) is None
    assert ds.digital_card_kind('U1 LOGICEXP(4,1) DPWR DGND'.split()) == 'primitive'
    assert ds.digital_card_kind('O1 a DGND DOUT IO DGTLNET=x'.split()) == 'interface'
    assert ds.digital_card_kind('O1 a 0 b 0 LTRAMOD'.split()) is None
    # The keyword set is the one in src/parser/netlist_parser.cpp.
    source = (Path(__file__).resolve().parents[2] / 'src/parser/netlist_parser.cpp').read_text()
    block = source.split('static const std::set<std::string> primitives = {', 1)[1].split('};', 1)[0]
    keywords = {w.strip().strip('"') for w in block.replace('\n', ',').split(',')
                if w.strip().startswith('"')}
    assert keywords == ds.PRIMITIVES


def test_nested_include_and_psa_lib_are_expanded(tmp_path, library):
    top = tmp_path / 'top.lib'
    top.write_text('.lib "vendor lib/mixed.lib"\n')
    text = f'* t\n.inc {top}\nX1 a b IFWRAP\n.end\n'
    assert ds.Scanner().scan_deck(text, tmp_path)['digital']


def make_inputs(tmp_path):
    root = tmp_path / 'Models'
    root.mkdir()
    (root / 'mixed.lib').write_text(LIBRARY)
    inputs = tmp_path / 'inputs'
    manifest = ke.freeze(root, inputs, check_revision=False)
    return root, inputs, manifest


def names(manifest, ids):
    by_id = {c['case_id']: c['identity']['name'] for c in manifest['cases']}
    return sorted(by_id[c] for c in ids)


def test_scope_overlay_records_criterion_and_preserves_the_manifest(tmp_path):
    root, inputs, manifest = make_inputs(tmp_path)
    before = (inputs / 'manifest.json').read_bytes()
    scope = ke.build_scope(root, inputs)
    assert (inputs / 'manifest.json').read_bytes() == before
    assert scope['base_manifest']['sha256'] == ke.digest(before)
    exclusion = scope['exclusions'][0]
    assert exclusion['criterion_id'] == ds.CRITERION_ID
    assert exclusion['implementation']['sha256'] == ds.implementation_sha256()
    assert exclusion['label'] == 'out of scope: digital interface devices'
    assert names(manifest, exclusion['case_ids']) == ['iface2', 'ifwrap', 'short']
    assert ke.verify_scope(root, inputs, scope) == manifest


@pytest.mark.parametrize('tamper', ['manifest', 'dropped_case', 'implementation'])
def test_stale_or_edited_scope_is_rejected(tmp_path, tamper):
    root, inputs, _ = make_inputs(tmp_path)
    scope = ke.build_scope(root, inputs)
    exclusion = scope['exclusions'][0]
    if tamper == 'manifest':
        scope['base_manifest']['sha256'] = '0' * 64
    elif tamper == 'dropped_case':
        exclusion['case_ids'] = exclusion['case_ids'][1:]
        exclusion['excluded_cases'] -= 1
    else:
        exclusion['implementation']['sha256'] = '0' * 64
    with pytest.raises(ValueError):
        ke.verify_scope(root, inputs, scope)


def test_apply_scope_never_reports_excluded_fixtures_as_a_status():
    rows = [dict(case_id='a', variant='primary', status='MATCH'),
            dict(case_id='b', variant='primary', status='MATCH'),
            dict(case_id='b', variant='isolated_driven', status='NG_ONLY'),
            dict(case_id='c', variant='primary', status='NG_ONLY')]
    result = ke.apply_scope(rows, {'b': 'digital_interface'})
    assert result['counts_by_variant'] == {'primary': {'MATCH': 1, 'NG_ONLY': 1}}
    assert result['out_of_scope_by_variant'] == {'isolated_driven': {'digital_interface': 1},
                                                 'primary': {'digital_interface': 1}}
    assert result['out_of_scope_prior_status_by_variant']['isolated_driven'] == {'NG_ONLY': 1}


def run_with_fake_simulators(tmp_path, monkeypatch, root, inputs, **kwargs):
    binary = tmp_path / 'binary'
    binary.write_text('not executed')
    startup = tmp_path / 'spinit'
    startup.write_text('* explicit startup\n')
    inventory = runner.runtime_inventory(binary, binary, startup)
    monkeypatch.setattr(runner, 'preflight', lambda *a, **kw: dict(inventory=inventory))
    decks = []

    def simulated(binary, is_ref, deck, directory, env, timeout):
        decks.append(deck.read_text())
        return dict(ok=True, values={s: 1.0 for s in runner.expected_observables(deck.read_text())})
    monkeypatch.setattr(runner, 'run_simulator', simulated)
    output = tmp_path / 'output'
    return runner.run_experiment(inputs, root, output, binary, binary, startup, **kwargs), decks, output


def test_runner_reports_out_of_scope_separately_and_does_not_run_it(tmp_path, monkeypatch):
    root, inputs, manifest = make_inputs(tmp_path)
    scope_path = tmp_path / 'scope.json'
    scope_path.write_text(json.dumps(ke.build_scope(root, inputs)))
    plan, decks, output = run_with_fake_simulators(tmp_path, monkeypatch, root, inputs, scope=scope_path)
    excluded = 3  # IFACE has one port and the generator makes no fixture for it
    in_scope = len(manifest['cases']) - excluded
    assert plan['out_of_scope_by_variant'] == {'isolated_driven': {'digital_interface': excluded},
                                               'primary': {'digital_interface': excluded}}
    assert sum(plan['counts_by_variant']['primary'].values()) == in_scope
    assert all('IFACE2' not in d.upper() for d in decks) and len(decks) == 2 * plan['completed_fixtures']
    record = json.loads((output / 'run.json').read_text())
    assert record['scope']['scope_file']['sha256'] == ke.digest(scope_path.read_bytes())
    assert len(record['out_of_scope_fixtures']) == 2 * excluded
    statuses = {s for v in record['counts_by_variant'].values() for s in v}
    assert 'digital_interface' not in statuses
    for item in record['out_of_scope_fixtures']:
        assert not (output / 'cases' / item['case_id']).exists()


def test_runner_applies_the_criterion_without_a_scope_file(tmp_path, monkeypatch):
    root, inputs, _ = make_inputs(tmp_path)
    plan, _, _ = run_with_fake_simulators(tmp_path, monkeypatch, root, inputs)
    assert plan['out_of_scope_by_variant']['primary'] == {'digital_interface': 3}
    assert plan['scope']['scope_file'] is None


def test_runner_rejects_a_scope_file_that_does_not_reproduce(tmp_path, monkeypatch):
    root, inputs, _ = make_inputs(tmp_path)
    scope = ke.build_scope(root, inputs)
    exclusion = scope['exclusions'][0]
    exclusion['case_ids'] = exclusion['case_ids'][1:]
    exclusion['excluded_cases'] -= 1
    scope_path = tmp_path / 'scope.json'
    scope_path.write_text(json.dumps(scope))
    with pytest.raises(ValueError, match='reproduce'):
        run_with_fake_simulators(tmp_path, monkeypatch, root, inputs, scope=scope_path)


def test_historical_compare_tool_splits_out_of_scope_tests(library, tmp_path):
    tests = [('subckt', n, '2-port', deck(library, n), 'mixed.lib') for n in ('GATE', 'IFWRAP', 'REF')]
    kept, excluded = ckm.split_out_of_scope(tests, ds.Scanner())
    assert [t[1] for t in kept] == ['GATE', 'REF']
    assert [e['name'] for e in excluded] == ['IFWRAP'] and excluded[0]['category'] == 'digital_interface'
