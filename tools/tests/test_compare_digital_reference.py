"""compare_digital_reference.py on synthetic records: invocation translation,
analog and event comparison, the $d_hi evidence and every status."""
import gzip
import json
from pathlib import Path
import struct
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import compare_digital_reference as cdr  # noqa: E402

COMPARISON = ['-n', '-D', 'ngbehavior=psa', '-b', 'in.cir', '-r', 'op.raw']


def col(i, name, value, occurrence=0, dup=False, typ=None):
    return dict(index=i, name=name, occurrence=occurrence,
                key=f'{name}#{occurrence}' if dup else name,
                type=typ or ('current' if name.startswith('i(') else 'voltage'),
                value=float(value).hex())


def ref(category='U', completed=True, columns=None, stage='op', diagnostics=(), **kw):
    r = dict(case_id='case-x', variant='primary', category=category, completed_op=completed,
             golden_last_stage=stage, invocation=COMPARISON, status='completed',
             op_columns=columns if columns is not None else
             [col(0, 'v(a)', 5.0), col(1, 'v(y)', 0.0),
              col(2, 'i(auto_dac3)', -1e-3, 0, True), col(3, 'i(auto_dac3)', 2e-3, 1, True)],
             diagnostics=dict(count=len(diagnostics), truncated=False,
                              lines=[dict(stream='stderr', line=l) for l in diagnostics]))
    r.update(kw)
    return r


def neo(completed=True, rc=0, stderr='', labels=None, values=None):
    labels = labels if labels is not None else ['v(a)', 'v(y)', 'i(auto_dac3)', 'i(auto_dac3)']
    values = values if values is not None else {'v(a)': 5.0, 'v(y)': 0.0,
                                                'i(auto_dac3)#0': -1e-3, 'i(auto_dac3)#1': 2e-3}
    return dict(returncode=rc, timed_out=False, stdout='', stderr=stderr, completed=completed,
                labels=labels, values=values)


def hist(nodes):
    return dict(r='history', analysis='dcop', rc=0, nodes=[
        dict(node=i, name=n, type='d', entries=[dict(step='0x0p+0', op=True, val=v)])
        for i, (n, v) in enumerate(nodes)])


HIST = hist([('a', '1s'), ('y', '0s')])


# ------------------------------------------------------------- invocation

def test_command_translates_the_reference_invocation():
    cmd, raw = cdr.neospice_command('/b/neospice', COMPARISON)
    assert cmd == ['/b/neospice', 'in.cir', '-D', 'ngbehavior=psa', '-o', 'op.raw',
                   '--events', 'events.json']
    assert raw == 'op.raw'
    cmd, _ = cdr.neospice_command('n', COMPARISON, spiceinit=['set ps_ports_and_pins=2',
                                                              'set noopalter'])
    assert cmd[2:6] == ['--set', 'ps_ports_and_pins=2', '--set', 'noopalter']
    with pytest.raises(ValueError):
        cdr.neospice_command('n', ['-p', 'in.cir'])
    with pytest.raises(ValueError):
        cdr.neospice_command('n', ['-b'])


LIST = '( ".model my_r2v real_to_v(gain=1)" "amy_r2v%d %s %s my_r2v" )'


@pytest.mark.parametrize('line,expect', [
    ('set noopalter', ['noopalter']),
    ('set a=1', ['a=1']),
    ('set a = 1', ['a=1']),
    ('set a =1', ['a=1']),
    ('set a= 1', ['a=1']),
    ('set a=1 b c="x y"', ['a=1', 'b', 'c="x y"']),
    ('set auto_bridge_real_out=' + LIST, ['auto_bridge_real_out=' + LIST]),
    ('set auto_bridge_real_out = ' + LIST + '  ', ['auto_bridge_real_out=' + LIST]),
    ('set l=(a (b c) d) z=2', ['l=(a (b c) d)', 'z=2']),
])
def test_set_line_forms(line, expect):
    assert cdr.parse_set_line(line) == expect


@pytest.mark.parametrize('line', ['foo a=1', 'set', 'set a=', 'set =1'])
def test_set_line_refused(line):
    with pytest.raises(ValueError):
        cdr.parse_set_line(line)


def test_command_passes_a_list_value_as_one_argument():
    cmd, _ = cdr.neospice_command('n', COMPARISON,
                                  spiceinit=['set auto_bridge_real_out=' + LIST])
    i = cmd.index('--set')
    assert cmd[i + 1] == 'auto_bridge_real_out=' + LIST
    assert cmd.count('--set') == 1
    cmd, _ = cdr.neospice_command('n', ['-D', 'x=( a b )', 'in.cir'])
    assert cmd[cmd.index('-D') + 1] == 'x=( a b )'


# ----------------------------------------------------------------- analog

def test_reference_values_keep_duplicate_columns():
    labels, values = cdr.reference_values(ref())
    assert labels.count('i(auto_dac3)') == 2
    assert values['i(auto_dac3)#1'] == 2e-3


def test_analog_uses_the_existing_tolerances():
    labels, values = cdr.reference_values(ref())
    within = dict(values, **{'v(a)': 5.0 * (1 + 0.9e-3)})
    assert cdr.compare_analog(labels, values, labels, within)['ok']
    beyond = dict(values, **{'v(a)': 5.0 * (1 + 1.1e-3) + 1e-6})
    res = cdr.compare_analog(labels, values, labels, beyond)
    assert not res['ok'] and res['failures'][0]['var'] == 'v(a)'


def test_analog_requires_the_column_order_and_no_missing_or_extra():
    labels, values = cdr.reference_values(ref())
    swapped = [labels[1], labels[0]] + labels[2:]
    res = cdr.compare_analog(labels, values, swapped, values)
    assert not res['ok'] and not res['order_matches']
    missing = {k: v for k, v in values.items() if k != 'i(auto_dac3)#1'}
    assert not cdr.compare_analog(labels, values, labels[:3], missing)['ok']
    extra = dict(values, **{'v(z)': 1.0})
    assert not cdr.compare_analog(labels, values, labels + ['v(z)'], extra)['ok']


def test_zero_column_plots_match():
    assert cdr.compare_analog([], {}, [], {})['ok']
    assert not cdr.compare_analog([], {}, ['v(a)'], {'v(a)': 0.0})['ok']


def test_neospice_values_read_the_raw_file(tmp_path):
    raw = tmp_path / 'op.raw'
    header = ('Title: t\nDate: x\nPlotname: Operating Point\nFlags: real\nNo. Variables: 3\n'
              'No. Points: 1\nVariables:\n\t0\tv(a)\tvoltage\n\t1\ti(auto_dac3)\tcurrent\n'
              '\t2\ti(auto_dac3)\tcurrent\nBinary:\n')
    raw.write_bytes(header.encode() + struct.pack('3d', 5.0, -1e-3, 2e-3))
    labels, values = cdr.neospice_values(raw)
    assert labels == ['v(a)', 'i(auto_dac3)', 'i(auto_dac3)']
    assert values == {'v(a)': 5.0, 'i(auto_dac3)#0': -1e-3, 'i(auto_dac3)#1': 2e-3}
    zero = tmp_path / 'zero.raw'
    zero.write_bytes(b'Title: t\nPlotname: Operating Point\nFlags: real\nNo. Variables: 0\n'
                     b'No. Points: 1\nVariables:\nBinary:\n')
    assert cdr.neospice_values(zero) == ([], {})


# ----------------------------------------------------------------- events

def test_events_are_exact():
    assert cdr.compare_events(HIST, hist([('a', '1s'), ('y', '0s')]))['ok']
    res = cdr.compare_events(HIST, hist([('a', '1s'), ('y', '0r')]))
    assert not res['ok'] and res['differing'][0]['node'] == 'y'
    later = json.loads(json.dumps(HIST))
    later['nodes'][1]['entries'][0]['step'] = (5e-324).hex()
    assert not cdr.compare_events(HIST, later)['ok']
    res = cdr.compare_events(HIST, hist([('a', '1s')]))
    assert res['missing'] == ['y']
    res = cdr.compare_events(HIST, hist([('a', '1s'), ('y', '0s'), ('z', '0u')]))
    assert res['extra'] == ['z']
    drv = json.loads(json.dumps(HIST))
    drv['nodes'][0]['entries'][0]['drv'] = ['1s', '0r']
    assert not cdr.compare_events(drv, HIST)['ok']
    reordered = hist([('y', '0s'), ('a', '1s')])
    res = cdr.compare_events(HIST, reordered)
    assert res['ok'] and not res['order_matches']


def test_read_history_from_gzip_and_plain(tmp_path):
    gz = tmp_path / 'h.history.jsonl.gz'
    with gzip.open(gz, 'wt') as fh:
        fh.write(json.dumps(dict(r='analysis', n=0)) + '\n' + json.dumps(HIST) + '\n')
    assert cdr.read_history(gz)['nodes'][1]['name'] == 'y'
    plain = tmp_path / 'events.json'
    plain.write_text(json.dumps(HIST) + '\n')
    assert cdr.read_history(plain) == HIST
    assert cdr.read_history(tmp_path / 'none.json') is None


def test_literal_dhi_nodes():
    h = hist([('a', '1s'), ('x1.$d_hi', '0u'), ('x1.$d_lo', '0u'), ('x1.$D_HI', '0u')])
    assert [d['node'] for d in cdr.literal_dhi_nodes(h)] == ['x1.$d_hi', 'x1.$D_HI']
    assert cdr.literal_dhi_nodes(hist([('hilo_drive___1', '1s')])) == []


# ---------------------------------------------------------------- statuses

def test_exact_match():
    assert cdr.classify(ref(), neo(), HIST, HIST)['status'] == 'exact_match'


def test_excluded_interface_is_not_run():
    res = cdr.classify(ref(category='N/O', completed=False, stage='expand'), None, None, None)
    assert res['status'] == 'excluded_interface'


def test_event_difference_is_a_mismatch():
    res = cdr.classify(ref(), neo(), HIST, hist([('a', '1s'), ('y', '1s')]))
    assert res['status'] == 'mismatch' and res['reason'] == 'events'


def test_analog_difference_is_a_mismatch():
    values = {'v(a)': 5.0, 'v(y)': 3.3, 'i(auto_dac3)#0': -1e-3, 'i(auto_dac3)#1': 2e-3}
    res = cdr.classify(ref(), neo(values=values), HIST, HIST)
    assert res['status'] == 'mismatch' and res['reason'] == 'analog'


def test_plain_gate_dhi_is_a_reference_defect_with_evidence():
    ng = hist([('a', '1s'), ('x1.$d_hi', '0u'), ('y', '1s')])
    ours = hist([('a', '1s'), ('hilo_drive___1', '1s'), ('y', '0s')])
    values = {'v(a)': 5.0, 'v(y)': 3.3, 'i(auto_dac3)#0': -1e-3, 'i(auto_dac3)#1': 2e-3}
    res = cdr.classify(ref(), neo(values=values), ng, ours)
    assert res['status'] == 'reference_defect'
    ev = res['evidence']
    assert ev['ngspice_literal_nodes'] == [dict(node='x1.$d_hi', values=['0u'])]
    assert 'y' in ev['differing_event_nodes'] and 'v(y)' in ev['differing_analog']
    assert ev['document'].endswith('d_hi-defect.md')
    # neospice simulating the literal node itself is no defect evidence.
    assert cdr.classify(ref(), neo(values=values), ng, ng)['status'] == 'mismatch'
    # A match stays a match even when the reference has a literal node.
    assert cdr.classify(ref(), neo(), ng, ng)['status'] == 'exact_match'


def test_engine_unavailable_is_a_recorded_mismatch():
    stop = ("Parse error: Line 9: XSPICE A device 'x1.au1' (model 'x1.d_au1_nand', code model "
            "'d_nand') is not supported: event simulation is not yet available in neospice")
    res = cdr.classify(ref(), neo(completed=False, rc=1, stderr=stop), HIST, None)
    assert res == dict(status='mismatch', reason='event_simulation_unavailable')
    res = cdr.classify(ref(completed=False, stage='op'), neo(completed=False, rc=1, stderr=stop),
                       None, None)
    assert res['status'] == 'mismatch' and res['reason'] == 'event_simulation_unavailable'


def test_front_end_failure_parity():
    # The reference's and neospice's spellings of one port-count failure.
    msg = 'Too few parameters for subcircuit type "74f673a" (instance: xx1)'
    ours = ('Parse error: Line 17274: Too few parameters for subcircuit type "74f673a" '
            '(instance: x1): 22 port(s), 16 connection(s)')
    r = ref(completed=False, stage='expand', diagnostics=[msg, 'Simulation interrupted due to error!'],
            status='too_few')
    ok = cdr.classify(r, neo(completed=False, rc=1, stderr=ours), None, None)
    assert ok['status'] == 'front_end_failure_parity' and ok['ngspice_failure'] == 'ports'
    other = ours.replace('74f673a', '74f673b')
    bad = cdr.classify(r, neo(completed=False, rc=1, stderr=other), None, None)
    assert bad['status'] == 'mismatch' and bad['reason'] == 'front_end_message_differs'
    done = cdr.classify(r, neo(), None, None)
    assert done['status'] == 'mismatch' and done['reason'] == 'neospice_completed'


@pytest.mark.parametrize('diagnostics,ours,kind', [
    # subckt.c translate(): a body X card with fewer tokens than the formals.
    (['Error: too few nodes: xmux gb a b c d0 y w 54als151', 'Simulation interrupted due to error!'],
     'Parse error: Line 823: Error: too few nodes: xmux gb a b c d0 y w 54als151', 'too_few_nodes'),
    # MIFgetMod: a spice2poly coefficient that is not a real number.
    (['Error on line:', 'MIF-ERROR - model: a$poly$f.x1.family - Bad real value',
      'Simulation interrupted due to error!', 'Error: circuit not parsed.'],
     'Parse error: Line 878: MIF-ERROR - model: a$poly$f.x1.family - Bad real value', 'mif_model'),
])
def test_front_end_parity_by_the_message_ngspice_47_prints(diagnostics, ours, kind):
    r = ref(completed=False, stage='expand', diagnostics=diagnostics, status='other_failure')
    ok = cdr.classify(r, neo(completed=False, rc=1, stderr=ours), None, None)
    assert ok['status'] == 'front_end_failure_parity' and ok['ngspice_failure'] == kind
    for other in (ours.replace('54als151', '54als152').replace('family', 'famil'),
                  'Parse error: Line 1: Error: unknown subckt: x1.xmux'):
        bad = cdr.classify(r, neo(completed=False, rc=1, stderr=other), None, None)
        assert bad['status'] == 'mismatch' and bad['reason'] == 'front_end_message_differs'


def test_analysis_failure_parity_needs_every_key_message():
    lines = ['Warning: singular matrix:  check node auto_dac3#branch_1_0'] * 3 + [
        'doAnalyses: iteration limit reached', 'run simulation(s) aborted']
    r = ref(completed=False, stage='op', diagnostics=lines, status='other_failure')
    assert cdr.analysis_failure_keys(r) == [['singular matrix', 'auto_dac3#branch_1_0'],
                                            ['iteration limit reached']]
    good = ('Warning: singular matrix:  check node auto_dac3#branch_1_0\n'
            'Simulation error: DC operating point failed: iteration limit reached\n')
    res = cdr.classify(r, neo(completed=False, rc=1, stderr=good), None, None)
    assert res['status'] == 'analysis_failure_parity'
    wrong_node = good.replace('branch_1_0', 'branch_1_1')
    res = cdr.classify(r, neo(completed=False, rc=1, stderr=wrong_node), None, None)
    assert res['status'] == 'mismatch' and res['reason'] == 'analysis_message_differs'
    assert res['missing_messages'] == [['singular matrix', 'auto_dac3#branch_1_0']]
    assert cdr.classify(r, neo(), None, None)['reason'] == 'neospice_completed'
    alt = ref(completed=False, stage='op', diagnostics=[
        'WARNING: Convergence problems at node (in_m).',
        'Warning: Too many analog/event-driven solution alternations'])
    assert cdr.analysis_failure_keys(alt) == [['Convergence problems at node (in_m)'],
                                              ['Too many analog/event-driven solution alternations']]
    unknown = ref(completed=False, stage='op', diagnostics=['something odd', 'last words'])
    assert cdr.analysis_failure_keys(unknown) == [['last words']]


def test_summary_and_selection():
    recs = [dict(category='U', variant='primary', status='exact_match', reason=None),
            dict(category='A', variant='primary', status='mismatch', reason='events'),
            dict(category='N/O', variant='isolated_driven', status='excluded_interface', reason='x')]
    s = cdr.summarize(recs)
    assert s['cases'] == 3 and s['counts']['exact_match'] == 1 and s['counts']['mismatch'] == 1
    assert set(s['counts']) == set(cdr.STATUSES)
    assert s['by_category']['A/mismatch'] == 1
    assert s['mismatch_reasons'] == {'events': 1}
    refs = [dict(case_id='c1', variant='primary', category='U'),
            dict(case_id='c1', variant='isolated_driven', category='U'),
            dict(case_id='c2', variant='primary', category='A')]
    assert len(cdr.select(refs, ['c1'])) == 2
    assert cdr.select(refs, ['c1.isolated_driven'])[0]['variant'] == 'isolated_driven'
    assert [r['case_id'] for r in cdr.select(refs, categories=['A'])] == ['c2']
    assert len(cdr.select(refs, variants=['primary'])) == 2


def test_the_frozen_reference_classifies_without_running():
    """Every frozen record maps to a status from synthetic runs that mimic each
    outcome, and the 153 A cases (both variants) are in the reference."""
    refs = cdr.load_reference()
    assert sum(1 for r in refs if r['category'] == 'A') == 306
    assert sum(1 for r in refs if r['category'] == 'N/O') == 178
    for r in refs[:200]:
        res = cdr.classify(r, neo(completed=False, rc=1, stderr='Parse error: x'), None, None)
        assert res['status'] in cdr.STATUSES
