"""Derived analysis sets: deck rule, thresholds, sweep points, selection of the
AC and noise parts, event nets, breakpoint criterion."""
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import digital_analysis_set as das

ROOT = Path(__file__).resolve().parents[2]
MS = ROOT / 'tests' / 'circuits' / 'mixed_signal'

TRAN_DECK = """* Transient reference: Test subcircuit PART
.include "__KICAD_MODELS_ROOT__/Digital Logic/x.lib"
X1 in_a in_b in_c out_q PART
VI0 in_a 0 PULSE(0 5 100n 1n 1n 199n 400n)
VI1 in_b 0 PULSE(0 5 100n 1n 1n 99n 400n)
VI2 in_c 0 PULSE(0 5 125n 1n 1n 399n 800n)
RL0 out_q 0 10k
CL0 out_q 0 10p
.tran 5n 2400n
.end
"""

LISTING = """\t* title

    10 : a.x1.a1 [ in_a in_b ] x1.mid x1:nand1
    11 : a.x1.a2 x1.mid out_q x1:buf1
    12 : .model x1:nand1 d_nand(rise_delay=1n)
    13 : .model x1:buf1 d_buffer(rise_delay=1n)
    14 : .model auto_adc adc_bridge(in_low=    1.650000000000000e+00     in_high=    1.650000000000000e+00    )
    15 : .model auto_dac dac_bridge(out_low=0 out_high=3.3)
    16 : auto_dac3 [ out_q ] [ out_q ] auto_dac
    17 : auto_adc4 [ in_a in_b in_c ] [ in_a in_b in_c ] auto_adc
    18 : .end
"""


def test_split_tran_deck():
    title, others, inputs = das.split_tran_deck(TRAN_DECK)
    assert title == 'Transient reference: Test subcircuit PART'
    assert inputs == [(0, 'in_a', 5.0), (1, 'in_b', 5.0), (2, 'in_c', 5.0)]
    assert others == ['.include "__KICAD_MODELS_ROOT__/Digital Logic/x.lib"',
                      'X1 in_a in_b in_c out_q PART', 'RL0 out_q 0 10k', 'CL0 out_q 0 10p']


def test_thresholds_from_the_expanded_listing():
    assert das.bridge_thresholds(LISTING) == ([1.65], [])
    listing = LISTING + ('    19 : .model b1 bidi_bridge(in_low=0.8 in_high={vh})\n'
                         '    20 : .model b2 adc_bridge()\n')
    values, unreadable = das.bridge_thresholds(listing)
    assert values == [0.8, 1.0, 1.65, 2.0] and unreadable == ['b1.in_high']


def test_sweep_points_stay_off_the_thresholds():
    start, step, stop, points = das.sweep_points(5.0, 5, [1.65])
    assert points == [0.0, 1.25, 2.5, 3.75, 5.0] and (start, step) == (0.0, 1.25)
    assert stop > points[-1] and stop - points[-1] < step
    # a threshold on the third point moves the whole sweep
    start, step, stop, points = das.sweep_points(5.0, 5, [2.5])
    margin = das.margin_for(5.0)
    assert start > 0 and points[-1] == 5.0
    assert all(abs(p - 2.5) > margin for p in points)
    # the margin is far wider than the 1e-9 relative band of the comparison
    assert margin > 1e-3 and all(abs(p - 2.5) / 2.5 > 1e-6 for p in points)


def test_dc_deck_nests_the_first_two_inputs():
    title, others, inputs = das.split_tran_deck(TRAN_DECK)
    text, info = das.build_dc(title, others, inputs, [1.65], (5, 3))
    lines = text.splitlines()
    assert lines[0] == '* DC reference: Transient reference: Test subcircuit PART'
    assert '.dc VI0 0 5.125 1.25 VI1 0 5.25 2.5' in lines
    assert 'VI0 in_a 0 DC 0' in lines and 'VI1 in_b 0 DC 0' in lines
    assert 'VI2 in_c 0 DC 0' in lines                     # even k: 0 V
    assert lines.index('VI2 in_c 0 DC 0') < lines.index('RL0 out_q 0 10k')
    assert lines[-1] == '.end' and not any(l.startswith('.tran') for l in lines)
    assert [len(s['points']) for s in info['sweeps']] == [5, 3] and info['fixed_clear']
    one, info1 = das.build_dc(title, others, inputs, [1.65], (5, 1))
    assert sum(l.startswith('.dc ') for l in one.splitlines()) == 1
    assert '.dc VI0 0 5.125 1.25' in one.splitlines() and 'VI1 in_b 0 DC 5' in one.splitlines()
    assert len(info1['sweeps']) == 1


def test_ac_and_noise_decks():
    title, others, inputs = das.split_tran_deck(TRAN_DECK)
    ac, info = das.build_ac(title, others, inputs, [1.65])
    assert 'VI0 in_a 0 DC 0 AC 1' in ac.splitlines() and 'VI1 in_b 0 DC 5' in ac.splitlines()
    assert das.AC_CARD in ac.splitlines() and info['ac_source'] == 'VI0'
    noise, ninfo = das.build_noise(title, others, inputs, ['out_q'], [1.65])
    assert '.noise v(out_q) VI0 dec 5 1k 10meg' in noise.splitlines()
    assert ninfo['noise_output'] == 'out_q'


def test_event_nets_are_the_digital_ports():
    nets = das.digital_nets(LISTING)
    assert {'in_a', 'in_b', 'out_q', 'x1.mid'} <= nets
    assert das.event_nets(LISTING, ['in_a', 'in_b'], ['out_q']) == ['in_a', 'out_q']
    assert das.event_nets(LISTING, ['zz'], ['out_q']) == ['out_q']


def test_breakpoint_requests():
    trace = [dict(r='analysis', name='tran'),
             dict(r='hybrids', called=1, num_hybrids=2, bp_current='0x0p+0'),
             dict(r='analysis', name='dc'),
             dict(r='hybrids', called=2, num_hybrids=2, bp_current='0x1.93e5939a08ceap+99')]
    assert das.breakpoint_requests(trace) == []          # tran is ignored, 1e30 is infinite
    trace.append(dict(r='hybrids', n=9, called=1, num_hybrids=2, bp_current='0x0p+0'))
    trace.append(dict(r='temp_bkpt', n=10))
    reasons = das.breakpoint_requests(trace)
    assert len(reasons) == 2 and reasons[0].startswith('dc: hybrids record n=9')


def test_selection_reproduces_the_committed_sets():
    """The committed sets are what the rule gives from the committed tran_reference
    selection (the 26 `bidi_bridge` dc decks excepted: they were dropped)."""
    selection = json.loads((MS / 'tran_reference' / 'selection.json').read_text())
    ac_sel, noise_sel, qualifying = das.ac_noise_choice(selection)
    assert qualifying == 150 and len(ac_sel) == das.AC_COUNT == 50
    assert [s['id'] for s in noise_sel] == [s['id'] for s in ac_sel[:das.NOISE_COUNT]]
    for name, chosen in (('ac_reference', ac_sel), ('noise_reference', noise_sel)):
        data = json.loads((MS / name / 'selection.json').read_text())
        assert [d['id'] for d in data['decks']] == [s['id'] for s in chosen]
        assert data['notes']['parts_with_an_analog_load_on_an_output'] == 150
    dc = json.loads((MS / 'dc_reference' / 'selection.json').read_text())
    dropped = {d['id'] for d in dc['dropped']}
    kept = {d['id'] for d in dc['decks']}
    assert len(dropped) == 26 and not dropped & kept
    assert dropped | kept == {s['id'] for s in selection}
    assert all('bidi_bridge' in s['code_models'] for s in selection if s['id'] in dropped)
    # every committed deck is the rule's deck for its tran_reference deck
    for name in ('dc_reference', 'ac_reference', 'noise_reference'):
        data = json.loads((MS / name / 'selection.json').read_text())
        for info in data['decks'][:5]:
            tran = (MS / 'tran_reference' / 'decks' / f'{info["id"]}.cir').read_text()
            title, others, inputs = das.split_tran_deck(tran)
            text = (MS / name / 'decks' / f'{info["id"]}.cir').read_text()
            if name == 'ac_reference':
                assert text == das.build_ac(title, others, inputs, info['thresholds'])[0]
            elif name == 'noise_reference':
                assert text == das.build_noise(title, others, inputs, info['outputs'],
                                               info['thresholds'])[0]
            else:
                shape = tuple(info['shape'])
                assert text == das.build_dc(title, others, inputs, info['thresholds'], shape)[0]
