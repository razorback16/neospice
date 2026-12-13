"""Transient reference set: pin directions, deck rule, greedy cover, trace statistics."""
import gzip
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import digital_transient_set as dts

LISTING = """\t* test subcircuit x

  10 : a.x1.a1 [ in_a in_b ] x1.mid x1:nand1
  11 : a.x1.a2 ~ x1.mid out_q x1:buf1
  12 : a.x1.a3 in_c x1.mid ~ x1.mid ~ x1.mid q2 NULL x1:ff1
  13 : a.x1.a4 pd x1:pd1
  14 : .model x1:nand1 d_nand(rise_delay=300ns fall_delay=1u)
  15 : .model x1:buf1 d_buffer(rise_delay=2.5e-9)
  16 : .model x1:ff1 d_dff(clk_delay=1n)
  17 : .model x1:pd1 d_pulldown(load=1pf)
    16 : auto_dac3 [ out_q ] [ out_q ] auto_dac
"""

FIXTURE = """* Test subcircuit PART
.include "__KICAD_MODELS_ROOT__/uncategorized/spice_complete/x.lib"
VCC vcc_net 0 5
X1 in_a in_b in_c vcc_net 0 out_q net_odd pd PART
VIN in_a 0 DC 0.5
RLOAD out_q 0 10k
R_in_b in_b 0 100k
.op
.end
"""


def test_slots_and_inversion_prefix():
    inst, slots, model = dts.a_card_slots('a.x1.a2 ~ x1.mid out_q x1:buf1')
    assert slots == [['x1.mid'], ['out_q']] and model == 'x1:buf1'
    _, slots, _ = dts.a_card_slots('a3 in_c x1.mid ~ x1.mid q2 null m')
    assert slots == [['in_c'], ['x1.mid'], ['x1.mid'], ['q2'], ['null']]
    _, slots, _ = dts.a_card_slots('a [ in_a ~ in_b ] o m')
    assert slots == [['in_a', 'in_b'], ['o']]


def test_net_roles_skip_auto_bridges_and_pulls():
    roles, unknown = dts.net_roles(LISTING)
    assert roles['in_a'] == {'I'} and roles['in_b'] == {'I'}
    assert roles['out_q'] == {'O'} and roles['q2'] == {'O'}
    assert 'pd' not in roles and not unknown


def test_classification_rule():
    roles, _ = dts.net_roles(LISTING)
    inputs, outputs, supplies = dts.classify_nets(
        ['in_a', 'in_b', 'in_c', 'vcc_net', '0', 'out_q', 'net_odd', 'pd', 'in_a'], roles)
    assert inputs == ['in_a', 'in_b', 'in_c']
    assert outputs == ['out_q', 'net_odd', 'pd']       # driven, unknown and unused nets
    assert supplies == ['vcc_net', '0']


def test_delay_and_time_unit():
    assert dts.max_delay(LISTING) == 1e-6
    assert dts.one_two_five(3e-6, 20e-9, 10e-6) == 5e-6
    assert dts.one_two_five(1e-12, 20e-9, 10e-6) == 20e-9
    assert dts.one_two_five(1.0, 20e-9, 10e-6) == 10e-6


def test_deck_drives_inputs_and_loads_outputs():
    deck, info = dts.build_deck(FIXTURE, LISTING.replace('1u', '10n').replace('300ns', '5n'),
                                'PART', 'uncategorized/spice_complete/x.lib')
    lines = deck.splitlines()
    assert lines[0].startswith('* Transient reference')
    assert '.include "__KICAD_MODELS_ROOT__/uncategorized/spice_complete/x.lib"' in lines
    assert 'VCC vcc_net 0 5' in lines and 'X1 in_a in_b in_c vcc_net 0 out_q net_odd pd PART' in lines
    for dropped in ('VIN', 'RLOAD', 'R_in_b', '.op'):
        assert not any(l.startswith(dropped) for l in lines)
    assert info['inputs'] == ['in_a', 'in_b', 'in_c']
    pulses = [l for l in lines if l.startswith('VI')]
    assert len(pulses) == len(info['inputs'])
    assert all('PULSE(0 5 ' in l and ' 1n 1n ' in l for l in pulses)
    assert [l for l in lines if l.startswith('RL')] == [
        f'RL{k} {n} 0 10k' for k, n in enumerate(info['outputs'])]
    assert f'CL0 {info["outputs"][0]} 0 10p' in lines
    assert lines[-2].startswith('.tran ') and lines[-1] == '.end'
    assert info['input_transitions'] >= 8


def test_staggered_and_simultaneous_edges():
    u = 20e-9
    td0, p0, w0 = dts.pulse_for(0, 5, u)
    td1, p1, w1 = dts.pulse_for(1, 5, u)
    td2, p2, w2 = dts.pulse_for(2, 5, u)
    assert td0 == td1 and p0 == p1 and w0 != w1       # rise together, fall apart
    assert p2 != p0 and td2 != td0
    # input 4 (period 10u) rises with input 0 (period 4u) again after 20u
    td4, p4, _ = dts.pulse_for(4, 5, u)
    rises = lambda td, p: {round((td + n * p) / 1e-9) for n in range(12)}
    assert len(rises(td0, p0) & rises(td4, p4)) >= 2


def test_level_rule():
    assert dts.level_for('74LVC00', 'Digital Logic/74fxx.lib') == 3.3
    assert dts.level_for('PART', 'a/x.lib', 'supply 3.3V only') == 3.3
    assert dts.level_for('74HC04', 'Digital Logic/54hcxx.lib') == 5.0
    deck, info = dts.build_deck(FIXTURE, LISTING, 'LV3V3PART', 'x.lib')
    assert info['level'] == 3.3 and 'VCC vcc_net 0 DC 3.3' in deck


def test_u_types_follow_nested_subckts():
    lib = """.subckt inner a y
U1 INV DPWR DGND a y d io
.ends
.subckt outer a y
Ux nand(2) DPWR DGND a a m d io
X1 m y inner
.ends
"""
    bodies = dts.subckt_bodies(lib)
    assert dts.u_types(bodies, 'outer') == {'inv', 'nand'}


def cand(cid, lib, models, utypes=(), ports=3):
    return dict(case_id=cid, file=lib, code_models={m: 1 for m in models},
                u_types=list(utypes), ports=ports)


def test_greedy_cover_is_complete_deterministic_and_capped():
    cands = [cand('c1', 'L1', ['d_and'], ['and']), cand('c2', 'L1', ['d_and', 'd_dff'], ['dff'], 5),
             cand('c3', 'L2', ['d_or']), cand('c4', 'L2', ['d_or', 'd_and'], ['and'], 2),
             cand('c5', 'L3', [])]
    first = dts.greedy_select(cands, cap=10)
    again = dts.greedy_select(list(reversed(cands)), cap=10)
    assert [c['case_id'] for c, _, _ in first] == [c['case_id'] for c, _, _ in again]
    covered = set().union(*(dts.elements_of(c) for c, _, _ in first))
    assert covered == set().union(*(dts.elements_of(c) for c in cands))
    assert first[0][0]['case_id'] == 'c4'              # most new elements, then fewer ports
    assert {s for _, _, s in first[:3]} == {'cover'}
    assert len(first) == 5                              # fill adds the rest, no repeats
    assert len({c['case_id'] for c, _, _ in first}) == 5
    assert len(dts.greedy_select(cands, cap=3)) == 3


def test_trace_stats(tmp_path):
    records = [
        {'r': 'tran_step', 'outcome': 'first'}, {'r': 'tran_step', 'outcome': 'accept'},
        {'r': 'tran_step', 'outcome': 'trunc_reject'}, {'r': 'tran_step', 'outcome': 'nonconv'},
        {'r': 'history', 'nodes': [{'entries': [{'op': True, 'val': '0s'},
                                                 {'op': False, 'val': '1s'},
                                                 {'op': False, 'val': '0s'}]}, {'entries': []}]},
    ]
    path = tmp_path / 't.jsonl.gz'
    with gzip.open(path, 'wt') as fh:
        fh.write(''.join(json.dumps(r, separators=(',', ':')) + '\n' for r in records))
    assert dts.trace_stats(path) == (2, 2, 2, 5)


def test_outcome_classes():
    ok = dict(status=0, raw_sha256='x')
    assert dts.outcome_of(ok, 'fine', '') == 'completed'
    assert dts.outcome_of(dict(status='timeout', raw_sha256=None), '', '') == 'timeout'
    assert dts.outcome_of(dict(status=1, raw_sha256=None), '', '') == 'exit 1'
    assert dts.outcome_of(dict(status=0, raw_sha256=None), '', '') == 'no raw file'
    assert dts.outcome_of(ok, 'run simulation(s) aborted', '').startswith('error:')


def test_raw_end_time_and_outcome_with_stop():
    import struct
    header = b'Title: t\nFlags: real\nNo. Variables: 2\nNo. Points: 2\nVariables:\n\t0\ttime\ttime\nBinary:\n'
    raw = header + struct.pack('<4d', 0.0, 1.0, 5e-7, 2.0)
    assert dts.raw_end_time(raw) == (2, 5e-7)
    ok = dict(status=0, raw_sha256='x')
    assert dts.outcome_of(ok, '', '', 5e-7, 5e-7) == 'completed'
    assert dts.outcome_of(ok, '', '', 1e-7, 5e-7).startswith('incomplete')
    assert dts.outcome_of(ok, '', 'ERROR parsing logicexp', 5e-7, 5e-7) == 'completed, definition errors'


def test_analysis_card_pattern():
    assert dts.ANALYSIS_CARD.match('.TRAN 2e-008 1e-006 0 ')
    assert dts.ANALYSIS_CARD.match('.op')
    assert not dts.ANALYSIS_CARD.match('.subckt tran a b')
    assert not dts.ANALYSIS_CARD.match('.model opamp x')
