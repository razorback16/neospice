"""tools/compare_analysis_reference.py (phase 6 task 6.5) and the `.dc`, AC
and noise readers of tools/event_history.py, on synthetic golden pairs: one
case per status and reason (exact match, the D3 hybrid truncation with its
warm oracle, the D4 resistance-sweep and OPtran labels, the U3 unchecked AC
operating point, the D5 frequency-dependent hybrid, failure parities, the
mismatch reasons), the eprint span, the raw reader and comparator ports, the
deck reading, the runner with data files and the eprint run, and every
committed analysis golden against its own oracle."""
import gzip
import hashlib
import os
import json
import math
from pathlib import Path
import stat
import sys
import textwrap

import pytest

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import compare_analysis_reference as car  # noqa: E402
import event_history as eh  # noqa: E402

H = eh.hexd
WARNING = 'Warning: Too many analog/event-driven solution alternations\n'


# ------------------------------------------------------------ synthetic data

def header(name, nodes, num_hybrids=2):
    recs = [dict(r='analysis', name=name, num_insts=num_hybrids, num_hybrids=num_hybrids,
                 num_nodes=len(nodes), num_outputs=len(nodes))]
    for i, n in enumerate(nodes):
        recs.append(dict(r='node', node=i, name=n, type='d', num_outputs=1, num_insts=1,
                         invert=False, save=False))
    for i, n in enumerate(nodes):
        recs.append(dict(r='output', out=i, node=i, subindex=0, inst=i, inst_name=f'a{i}',
                         conn='out', port=0))
    return recs


def op_save(lists, values, step, op):
    """evt/evtop.c:211-278 on a dict of node lists."""
    for n, v in values.items():
        lst = lists.setdefault(n, [])
        if not lst or lst[-1]['val'] != v:
            lst.append(dict(step=H(step), op=op, val=v))


def history(name, nodes, lists, rc=0):
    return dict(r='history', analysis=name, rc=rc,
                nodes=[dict(node=i, name=n, type='d', entries=lists.get(n, []))
                       for i, n in enumerate(nodes)])


def dc_section(sweep, values, called=None, labels=None, optran=(), rc_at=None,
               nodes=('d1', 'd2')):
    """The records of a `.dc` analysis: `sweep` the sweep values, `values` per
    point a dict node -> value, `called` per point the hybrids called (2 of 2
    by default), `labels` per point the step label (default the sweep value),
    `optran` the points whose EVTop falls back to OPtran (dc_evtop.step 1e-5),
    `rc_at` a point whose EVTop fails (the analysis stops there)."""
    recs = header('dc', list(nodes))
    lists, prev = {}, {n: '0u' for n in nodes}
    for k, x in enumerate(sweep):
        label = labels[k] if labels else x
        recs.append(dict(r='dc_point', first=k == 0, step=H(label),
                         ckt_time=H(sweep[k - 1] if k else 0.0), point=k))
        changed = [n for n in nodes if values[k][n] != prev[n]]
        for i, n in enumerate(nodes):
            if n in changed:
                recs.append(dict(r='dc_output', out=i, node=i, val=values[k][n], changed=True,
                                 inst=f'a{i}'))
        c = called[k] if called else 2
        recs.append(dict(r='hybrids', time=H(0.0), evt_step=H(label), num_hybrids=2, called=c,
                         reject=None if c == 2 else 'a0', bp_current=H(0.0)))
        if k:
            recs.append(dict(r='dc_niiter', rc=0, num_changed=len(changed)))
        rc = 103 if k == rc_at else 0
        if k == 0 or changed or rc:
            if k in optran:
                recs.append(dict(r='marker', what='optran_begin', rc=1))
                label = 1e-5
            recs.append(dict(r='dc_evtop', first_call=k == 0, rc=rc, step=H(label)))
            op_save(lists, values[k], label, False)
        prev = dict(values[k])
        if rc:
            recs.append(history('dc', nodes, lists, rc=rc))
            return recs
    recs.append(history('dc', nodes, lists))
    return recs


def op_section(name, values, called=2, rc=0, freqs=(), blocks=None, nodes=('d1', 'd2')):
    """A `dcop`, `ac` or `noise` analysis: one EVTop, its history (op = true,
    step 0), and for AC and noise one analog_call block per frequency."""
    recs = header(name, list(nodes))
    for i, n in enumerate(nodes):
        recs.append(dict(r='dc_output', out=i, node=i, val=values[n], changed=True,
                         inst=f'a{i}'))
    recs.append(dict(r='hybrids', time=H(0.0), evt_step=H(0.0), num_hybrids=2, called=called,
                     reject=None, bp_current=H(0.0)))
    if name in ('ac', 'noise'):
        recs.append(dict(r=f'{name}_op', rc=rc))
    lists = {}
    op_save(lists, values, 0.0, True)
    recs.append(history(name, nodes, lists, rc=rc))
    for k, f in enumerate(freqs):
        recs.append(dict(r=f'{name}_point', freq=H(f)))
        call = dict(r='analog_call', name='a0', inst=0, mode=2, anal='AC', init=False,
                    anal_init=False, time=H(0.0), pert=-1, noncon=0, **{'in': []}, ev_in=['1s'],
                    out=[H(0.0)], partial=[[]])
        if blocks:
            call['out'] = [H(blocks[k])]
        recs.append(call)
    return recs


def number(trace):
    return [dict(r, n=i) for i, r in enumerate(trace)]


def dc_plot(sweep, cols):
    return dict(plotname='DC transfer characteristic',
                variables=[('v(v-sweep)', 'voltage')] + [(c, 'voltage') for c in cols],
                vectors=[list(sweep)] + [list(v) for v in cols.values()])


def op_plot(cols):
    return dict(plotname='Operating Point', variables=[(c, 'voltage') for c in cols],
                vectors=[[v] for v in cols.values()])


def ac_plot(freqs, cols):
    return dict(plotname='AC Analysis', complex=True,
                variables=[('frequency', 'frequency')] + [(c, 'voltage') for c in cols],
                vectors=[[complex(f, 0) for f in freqs]] + [list(v) for v in cols.values()])


def noise_plots(freqs, onoise, inoise):
    df = [math.sqrt(sum(x * x for x in onoise))]
    return [dict(plotname='Noise Spectral Density Curves',
                 variables=[('frequency', 'frequency'), ('inoise_spectrum', 'voltage'),
                            ('onoise_spectrum', 'voltage')],
                 vectors=[list(freqs), list(inoise), list(onoise)]),
            dict(plotname='Integrated Noise',
                 variables=[('inoise_total', 'voltage'), ('onoise_total', 'voltage')],
                 vectors=[[df[0] * 2], df])]


def golden(trace, plots, exit_status=0, warm_trace=None, warm_plots=None, stdout='',
           stderr='', eprint=None):
    return dict(invocation=dict(args=['-n', '-D', 'ngbehavior=psa', '-b', 'in.cir', '-r',
                                      'op.raw'], exit_status=exit_status),
                stdout=stdout, stderr=stderr,
                raw=car.write_raw(plots) if plots is not None else None,
                trace=number(trace),
                warm_trace=number(warm_trace) if warm_trace is not None else None,
                warm_raw=car.write_raw(warm_plots) if warm_plots is not None else None,
                eprint_stdout=eprint[0] if eprint else None,
                eprint_stderr=eprint[1] if eprint else None)


def warm_of(trace):
    """A warm trace: the control block's tran, then the analyses, then a batch
    rerun's analysis that must be ignored."""
    tran = [dict(r='analysis', name='tran', num_insts=2, num_hybrids=2, num_nodes=0,
                 num_outputs=0),
            dict(r='hybrids', time=H(1e-9), evt_step=H(1e-9), num_hybrids=2, called=1,
                 reject='a0', bp_current=H(0.0))]
    rerun = header('dc', ['d1', 'd2']) + [history('dc', ['d1', 'd2'], {}, rc=14)]
    return tran + trace + rerun


def neo_from(g, events=None, raw=None, returncode=0, stdout='', stderr='', eprint=None):
    """A neospice side: the given --events records (default the oracle's) and
    raw (default the golden's)."""
    base = car.oracle_neospice(g)
    return dict(returncode=returncode, timed_out=False, stdout=stdout, stderr=stderr,
                raw=base['raw'] if raw is None else raw,
                events=base['events'] if events is None else events, trace=None,
                eprint=eprint if eprint is not None else base.get('eprint'))


SWEEP = [0.0, 0.25, 0.5, 0.75, 1.0]
D_LOW = {'d1': '0s', 'd2': '0s'}
D_HIGH = {'d1': '1s', 'd2': '1s'}
D_TRUNC = {'d1': '1s', 'd2': '0s'}
GOOD = [D_LOW, D_LOW, D_HIGH, D_HIGH, D_HIGH]
GOOD_PLOT = dc_plot(SWEEP, {'v(o1)': [0, 0, 1, 1, 1], 'v(o2)': [0, 0, 1, 1, 1]})
DECK_V = b'title\nvin in 0 0\n.dc vin 0 1 0.25\n.end\n'


def classify(g, neo, deck=DECK_V):
    return car.classify(g, neo, deck)


# ------------------------------------------------------------------- exact

def test_dc_golden_against_its_oracle_is_exact():
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT])
    res = classify(g, neo_from(g))
    assert res['status'] == 'exact_match', res
    assert res['comparison']['use_warm'] is False


def test_event_value_difference_is_a_mismatch():
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT])
    events = json.loads(json.dumps(car.oracle_neospice(g)['events']))
    events[0]['nodes'][1]['entries'][1]['val'] = '1r'
    res = classify(g, neo_from(g, events=events))
    assert (res['status'], res['reason']) == ('mismatch', 'events')


def test_event_step_is_compared_bit_for_bit():
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT])
    events = json.loads(json.dumps(car.oracle_neospice(g)['events']))
    events[0]['nodes'][0]['entries'][1]['step'] = H(math.nextafter(0.5, 1.0))
    assert classify(g, neo_from(g, events=events))['status'] == 'mismatch'


def test_analog_within_and_outside_the_compare_dc_tolerance():
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT])
    inside = car.write_raw([dc_plot(SWEEP, {'v(o1)': [0, 0, 1.0009, 1, 1],
                                             'v(o2)': [0, 0, 1, 1, 1]})])
    assert classify(g, neo_from(g, raw=inside))['status'] == 'exact_match'
    outside = car.write_raw([dc_plot(SWEEP, {'v(o1)': [0, 0, 1.0011, 1, 1],
                                              'v(o2)': [0, 0, 1, 1, 1]})])
    res = classify(g, neo_from(g, raw=outside))
    assert (res['status'], res['reason']) == ('mismatch', 'analog')
    plot = res['comparison']['plots'][0]
    assert plot['failures'][0]['signal'] == 'v(o1)' and plot['failures'][0]['coordinate'] == 0.5


def test_point_count_and_label_order_are_required():
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT])
    fewer = car.write_raw([dc_plot(SWEEP[:4], {'v(o1)': [0, 0, 1, 1], 'v(o2)': [0, 0, 1, 1]})])
    res = classify(g, neo_from(g, raw=fewer))
    assert res['status'] == 'mismatch'
    assert res['comparison']['plots'][0]['reason'] == 'point counts differ'
    swapped = car.write_raw([dc_plot(SWEEP, {'v(o2)': [0, 0, 1, 1, 1],
                                             'v(o1)': [0, 0, 1, 1, 1]})])
    res = classify(g, neo_from(g, raw=swapped))
    assert res['comparison']['plots'][0]['reason'] == 'labels differ'


def test_analyses_must_match_in_run_order():
    trace = dc_section(SWEEP, GOOD) + op_section('dcop', D_HIGH)
    g = golden(trace, [GOOD_PLOT, op_plot({'v(o1)': 1, 'v(o2)': 1})])
    assert classify(g, neo_from(g))['status'] == 'exact_match'
    events = car.oracle_neospice(g)['events'][::-1]
    res = classify(g, neo_from(g, events=events))
    assert res['status'] == 'mismatch' and 'analyses_differ' in res['reason']


def test_neospice_trace_history_must_equal_its_events():
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT])
    neo = neo_from(g)
    trace = [dict(r) for r in g['trace']]          # the cold history: d1 at 0.5 ...
    trace[-1] = dict(trace[-1], nodes=[dict(trace[-1]['nodes'][0], entries=[])] +
                     trace[-1]['nodes'][1:])
    neo['trace'] = trace
    res = classify(g, neo)
    assert res['status'] == 'mismatch' and 'event_result_differs_from_trace' in res['reason']


# --------------------------------------------------------- D3 truncation

def truncated_case():
    # Cold: from point 2 on only the first hybrid runs (called 1 of 2), so d2
    # stays 0s; the warm run calls both.
    called = [2, 2, 1, 1, 1]
    cold = dc_section(SWEEP, [D_LOW, D_LOW, D_TRUNC, D_TRUNC, D_TRUNC], called=called)
    warm = dc_section(SWEEP, GOOD)
    cold_plot = dc_plot(SWEEP, {'v(o1)': [0, 0, 1, 1, 1], 'v(o2)': [0, 0, 0, 0, 0]})
    return cold, warm, cold_plot


def test_hybrid_truncation_with_a_valid_warm_golden_is_a_reference_defect():
    cold, warm, cold_plot = truncated_case()
    # ngspice's `write` lists the warm plot's columns in another order.
    warm_plot = dc_plot(SWEEP, {'v(o2)': [0, 0, 1, 1, 1], 'v(o1)': [0, 0, 1, 1, 1]})
    g = golden(cold, [cold_plot], warm_trace=warm_of(warm), warm_plots=[warm_plot])
    neo = neo_from(g, raw=car.write_raw([GOOD_PLOT]))
    res = classify(g, neo)
    assert (res['status'], res['reason']) == ('reference_defect', 'hybrid_truncation'), res
    ev = res['evidence']['hybrid_truncation']
    assert ev['truncated_hybrids_records'] == 3 and ev['truncated_analyses'] == ['0:dc']
    assert {d['kind'] for d in ev['cold_vs_warm']} == {'events', 'plot'}
    assert res['comparison']['use_warm'] and res['comparison']['warm']['valid']


def test_copying_the_truncation_is_a_mismatch():
    cold, warm, cold_plot = truncated_case()
    g = golden(cold, [cold_plot], warm_trace=warm_of(warm), warm_plots=[GOOD_PLOT])
    lists = {}
    for k, v in enumerate([D_LOW, D_LOW, D_TRUNC, D_TRUNC, D_TRUNC]):
        op_save(lists, v, SWEEP[k], False)
    copied = [history('dc', ['d1', 'd2'], lists)]
    res = classify(g, neo_from(g, events=copied, raw=car.write_raw([cold_plot])))
    assert res['status'] == 'mismatch' and 'events' in res['reason']


def test_truncation_without_a_valid_warm_golden_has_no_oracle():
    cold, _, cold_plot = truncated_case()
    # The warm run is truncated too (a temporary breakpoint), so it is invalid.
    bad_warm = dc_section(SWEEP, GOOD, called=[2, 2, 1, 2, 2])
    g = golden(cold, [cold_plot], warm_trace=warm_of(bad_warm), warm_plots=[GOOD_PLOT])
    correct = eh.section_history(eh.sections(number(dc_section(SWEEP, GOOD)))[0])
    res = classify(g, neo_from(g, events=[correct], raw=car.write_raw([GOOD_PLOT])))
    assert (res['status'], res['reason']) == ('mismatch', 'no_valid_oracle+events')
    assert res['comparison']['warm']['valid'] is False
    assert res['comparison']['warm']['truncated'] == {'dc': 1}


def test_cold_differing_from_warm_without_truncation_is_a_mismatch():
    cold = dc_section(SWEEP, [D_LOW, D_LOW, D_TRUNC, D_TRUNC, D_TRUNC])
    warm = dc_section(SWEEP, GOOD)
    g = golden(cold, [GOOD_PLOT], warm_trace=warm_of(warm), warm_plots=[GOOD_PLOT])
    res = classify(g, neo_from(g))
    assert (res['status'], res['reason']) == ('mismatch',
                                              'cold_differs_from_warm_without_truncation')


def test_warm_trace_is_cut_at_the_rerun_and_checked_by_name():
    cold, warm, _ = truncated_case()
    g = golden(cold, None, warm_trace=warm_of(warm))
    cut, why = car.warm_cut(g, ['dc'])
    assert why is None and [s['name'] for s in cut] == ['dc'] and len(cut) == 1
    assert eh.section_history(cut[0])['rc'] == 0
    cut, why = car.warm_cut(g, ['ac'])
    assert cut is None and 'differ' in why
    g['warm_trace'] = number(warm)
    assert car.warm_cut(g, ['dc'])[0] is None


def test_truncation_in_a_later_op_uses_the_warm_op():
    # `.dc` + `.op`: the .op inherits CKTtime and calls one hybrid (D3).
    cold = dc_section(SWEEP, GOOD) + op_section('dcop', {'d1': '1s', 'd2': '0u'}, called=1)
    warm = dc_section(SWEEP, GOOD) + op_section('dcop', D_HIGH)
    plots = [GOOD_PLOT, op_plot({'v(o1)': 1, 'v(o2)': 0})]
    good_op = op_plot({'v(o1)': 1, 'v(o2)': 1})
    g = golden(cold, plots, warm_trace=warm_of(warm), warm_plots=[good_op])
    neo = neo_from(g, raw=car.write_raw([GOOD_PLOT, good_op]))
    res = classify(g, neo)
    assert (res['status'], res['reason']) == ('reference_defect', 'hybrid_truncation'), res
    assert [p['source'] for p in res['comparison']['plots']] == ['cold', 'warm']


def test_plot_without_a_warm_oracle_is_reported():
    # .dc + .noise with a warm raw that holds only the run's last plot
    # (Integrated Noise): the truncated cold plots before it have no oracle.
    freqs = [10.0, 100.0]
    cold = dc_section(SWEEP, [D_LOW, D_LOW, D_TRUNC, D_TRUNC, D_TRUNC], called=[2, 2, 1, 1, 1]) + \
        op_section('noise', {'d1': '1s', 'd2': '0u'}, called=1, freqs=freqs)
    warm = dc_section(SWEEP, GOOD) + op_section('noise', D_HIGH, freqs=freqs)
    cold_noise = noise_plots(freqs, [2.7e-9, 2.7e-9], [1e-9, 1e-9])
    good_noise = noise_plots(freqs, [5.4e-10, 5.4e-10], [1e-9, 1e-9])
    cold_dc = dc_plot(SWEEP, {'v(o1)': [0, 0, 1, 1, 1], 'v(o2)': [0, 0, 0, 0, 0]})
    g = golden(cold, [cold_dc] + cold_noise, warm_trace=warm_of(warm),
               warm_plots=[good_noise[1]])
    neo = neo_from(g, raw=car.write_raw([GOOD_PLOT] + good_noise))
    res = classify(g, neo)
    assert (res['status'], res['reason']) == ('reference_defect', 'hybrid_truncation'), res
    assert res['evidence']['hybrid_truncation']['plots_without_warm_oracle'] == [0, 1]
    assert [p['source'] for p in res['comparison']['plots']] == \
        ['cold_truncated', 'cold_truncated', 'warm']


def test_warm_raw_with_every_plot_gives_each_truncated_plot_an_oracle():
    # .dc + .noise: warm.raw holds all the deck's plots in run order
    # (check_trace_build.WARM_BLOCK), so no plot lacks a warm oracle.
    freqs = [10.0, 100.0]
    cold = dc_section(SWEEP, [D_LOW, D_LOW, D_TRUNC, D_TRUNC, D_TRUNC], called=[2, 2, 1, 1, 1]) + \
        op_section('noise', {'d1': '1s', 'd2': '0u'}, called=1, freqs=freqs)
    warm = dc_section(SWEEP, GOOD) + op_section('noise', D_HIGH, freqs=freqs)
    cold_noise = noise_plots(freqs, [2.7e-9, 2.7e-9], [1e-9, 1e-9])
    good_noise = noise_plots(freqs, [5.4e-10, 5.4e-10], [1e-9, 1e-9])
    cold_dc = dc_plot(SWEEP, {'v(o1)': [0, 0, 1, 1, 1], 'v(o2)': [0, 0, 0, 0, 0]})
    g = golden(cold, [cold_dc] + cold_noise, warm_trace=warm_of(warm),
               warm_plots=[GOOD_PLOT] + good_noise)
    neo = neo_from(g, raw=car.write_raw([GOOD_PLOT] + good_noise))
    res = classify(g, neo)
    assert (res['status'], res['reason']) == ('reference_defect', 'hybrid_truncation'), res
    assert 'plots_without_warm_oracle' not in res['evidence']['hybrid_truncation']
    assert [p['source'] for p in res['comparison']['plots']] == ['warm'] * 3
    assert res['comparison']['unverified_differs'] == []


# ------------------------------------------------------------ D4 labels

def test_resistance_sweep_label_equal_to_tce_is_a_reference_defect():
    sweep = [500.0, 1000.0, 1500.0]
    vals = [{'d1': '1s'}, {'d1': '1s'}, {'d1': '0s'}]
    trace = dc_section(sweep, vals, labels=[0.125] * 3, nodes=('d1',))
    deck = (b'title\nv1 vdd 0 1\nr1 vdd in rmod 1k\n.model rmod r (tce=0.125)\n'
            b'.dc r1 500 1500 500\n.end\n')
    g = golden(trace, [dc_plot(sweep, {'v(in)': [0.6, 0.5, 0.4]})])
    neo = neo_from(g)
    assert [e['step'] for e in neo['events'][0]['nodes'][0]['entries']] == [H(500.0), H(1500.0)]
    res = car.classify(g, neo, deck)
    assert (res['status'], res['reason']) == ('reference_defect', 'res_sweep_label'), res
    assert res['evidence']['labels']['tce'] == 0.125
    # neospice copying the model's tce as its label is a mismatch.
    copied = [eh.section_history(eh.sections(g['trace'])[0])]
    assert car.classify(g, neo_from(g, events=copied), deck)['status'] == 'mismatch'
    # A label that is not the model's tce is unexplained.
    other = deck.replace(b'tce=0.125', b'tce=0.5')
    res = car.classify(g, neo, other)
    assert (res['status'], res['reason']) == ('mismatch', 'unexplained_label_difference')


def test_label_differing_from_the_sweep_value_of_a_voltage_sweep_is_unexplained():
    trace = dc_section(SWEEP, GOOD, labels=[0.0, 0.25, 0.4, 0.75, 1.0])
    g = golden(trace, [GOOD_PLOT])
    res = classify(g, neo_from(g))
    assert (res['status'], res['reason']) == ('mismatch', 'unexplained_label_difference')


def test_optran_label_is_a_reference_defect():
    trace = dc_section(SWEEP, GOOD, optran=(0, 2))
    g = golden(trace, [GOOD_PLOT])
    hist = eh.section_history(eh.sections(g['trace'])[0])
    assert {e['step'] for n in hist['nodes'] for e in n['entries']} == {H(1e-5)}
    res = classify(g, neo_from(g))
    assert (res['status'], res['reason']) == ('reference_defect', 'optran_label'), res
    # Without the OPtran marker the same labels are unexplained.
    plain = [r for r in trace if r['r'] != 'marker']
    g2 = golden(plain, [GOOD_PLOT])
    assert classify(g2, neo_from(g2))['reason'] == 'unexplained_label_difference'


def test_label_and_truncation_reasons_join():
    cold, warm, cold_plot = truncated_case()
    cold = dc_section(SWEEP, [D_LOW, D_LOW, D_TRUNC, D_TRUNC, D_TRUNC],
                      called=[2, 2, 1, 1, 1], optran=(0,))
    warm = dc_section(SWEEP, GOOD, optran=(0,))
    g = golden(cold, [cold_plot], warm_trace=warm_of(warm), warm_plots=[GOOD_PLOT])
    res = classify(g, neo_from(g, raw=car.write_raw([GOOD_PLOT])))
    assert (res['status'], res['reason']) == ('reference_defect',
                                              'hybrid_truncation+optran_label'), res


# --------------------------------------------------------------- AC, noise

FREQS = [10.0, 100.0, 1000.0]


def ac_case(blocks=None):
    trace = op_section('ac', {'d1': '1s', 'd2': '1s'}, freqs=FREQS, blocks=blocks)
    plot = ac_plot(FREQS, {'v(x)': [complex(1, -0.1), complex(0.7, -0.5), complex(0.1, -0.3)]})
    return golden(trace, [plot]), plot


def test_ac_exact_and_complex_tolerance():
    g, plot = ac_case()
    assert classify(g, neo_from(g))['status'] == 'exact_match'
    off = dict(plot, vectors=[plot['vectors'][0],
                              [complex(1, -0.1), complex(0.7, -0.5), complex(0.1, -0.3011)]])
    res = classify(g, neo_from(g, raw=car.write_raw([off])))
    assert (res['status'], res['reason']) == ('mismatch', 'analog')
    grid = dict(plot, vectors=[[complex(f * 1.001, 0) for f in FREQS]] + plot['vectors'][1:])
    res = classify(g, neo_from(g, raw=car.write_raw([grid])))
    assert res['comparison']['plots'][0]['reason'] == 'frequency grids differ'


def test_frequency_dependent_hybrid_is_excluded():
    g, _ = ac_case(blocks=[0.0, 0.0, 0.5])
    res = classify(g, neo_from(g))
    assert (res['status'], res['reason']) == ('excluded_interface', 'frequency_dependent_hybrid')
    assert res['evidence']['first_differing_frequency'] == H(1000.0)


def test_hertz_operating_point_refusal_is_excluded():
    trace = op_section('ac', D_HIGH, freqs=FREQS)
    at = next(i for i, r in enumerate(trace) if r['r'] == 'ac_point')
    trace.insert(at + 1, dict(r='op_begin', firstmode=1, continuemode=2, first_call=True))
    g = golden(trace, [ac_plot(FREQS, {'v(x)': [1j, 1j, 1j]})])
    refusal = dict(returncode=1, timed_out=False, stdout='', raw=None, events=[], trace=None,
                   stderr="Error: AC analysis: 'b1' uses hertz in its expression; re-solving "
                          "the operating point at each frequency (ngspice 47 CKTvarHertz) is "
                          "not supported\n")
    res = classify(g, refusal)
    assert (res['status'], res['reason']) == ('excluded_interface', 'hertz_operating_point')
    assert res['evidence']['op_begin_in_frequency_loop'] == 1
    assert classify(g, neo_from(g))['status'] == 'exact_match'
    # Without the per-frequency EVTop the refusal is an ordinary failure.
    g2, _ = ac_case()
    assert classify(g2, refusal)['reason'] == 'neospice_failed'


def test_noise_density_and_integrated_noise():
    trace = op_section('noise', D_HIGH, freqs=FREQS[:2])
    plots = noise_plots(FREQS[:2], [5.4e-9, 5.3e-9], [1e-8, 1e-8])
    g = golden(trace, plots)
    assert classify(g, neo_from(g))['status'] == 'exact_match'
    off = noise_plots(FREQS[:2], [5.4e-9, 5.4e-9], [1e-8, 1e-8])
    res = classify(g, neo_from(g, raw=car.write_raw(off)))
    assert res['status'] == 'mismatch'
    assert [p['ok'] for p in res['comparison']['plots']] == [False, False]
    neg = noise_plots(FREQS[:2], [5.4e-9, -5.3e-9], [1e-8, 1e-8])
    res = classify(g, neo_from(g, raw=car.write_raw(neg)))
    assert res['comparison']['plots'][0]['reason'] == 'invalid density'


@pytest.mark.parametrize('analysis,message', [('ac', 'Error: AC operating point failed -'),
                                              ('noise', 'Error: NOISE operating point failed -')])
def test_unchecked_small_signal_op_is_a_reference_defect(analysis, message):
    trace = op_section(analysis, D_HIGH, rc=103, freqs=FREQS[:2])
    plots = ([ac_plot(FREQS[:2], {'v(x)': [1j, 1j]})] if analysis == 'ac' else
             noise_plots(FREQS[:2], [1e-9, 1e-9], [1e-9, 1e-9]))
    g = golden(trace, plots, stderr=WARNING)
    neo = dict(returncode=1, timed_out=False, stdout='', stderr=message + '\n', raw=None,
               events=[], trace=None)
    res = classify(g, neo)
    assert (res['status'], res['reason']) == ('reference_defect', 'unchecked_ac_op'), res
    assert res['evidence']['analysis'] == analysis
    # Copying ngspice (the AC plot of an unconverged OP) is a mismatch.
    res = classify(g, neo_from(g, raw=g['raw'], events=[]))
    assert (res['status'], res['reason']) == ('mismatch', 'neospice_completed')
    # The same run with a nonzero exit is an ordinary analysis failure.
    g2 = golden(trace, plots, stderr=WARNING, exit_status=1)
    neo2 = dict(neo, stderr=WARNING + message, raw=g2['raw'])
    assert classify(g2, neo2)['status'] == 'analysis_failure_parity'


# ------------------------------------------------------------ failures

def failing_case():
    trace = dc_section([-1.0, -0.5], [D_HIGH, D_HIGH], rc_at=0)
    raw = car.write_raw([dc_plot([], {'v(o1)': [], 'v(o2)': []})])
    g = golden(trace, None, exit_status=1,
               stderr=WARNING + 'doAnalyses: iteration limit reached\n\n'
                      'run simulation(s) aborted\n')
    g['raw'] = raw
    return g


def test_dc_analysis_failure_parity_with_the_partial_plot():
    g = failing_case()
    assert car.read_plots(g['raw'])[0]['num_points'] == 0
    neo = dict(returncode=1, timed_out=False, stdout='',
               stderr=WARNING + 'Error: iteration limit reached\n', raw=g['raw'],
               events=car.oracle_neospice(g)['events'], trace=None)
    res = classify(g, neo)
    assert res['status'] == 'analysis_failure_parity', res
    # No plot at all is the same empty partial plot.
    assert classify(g, dict(neo, raw=None))['status'] == 'analysis_failure_parity'
    # A missing key message.
    res = classify(g, dict(neo, stderr='Error: iteration limit reached\n'))
    assert (res['status'], res['reason']) == ('mismatch', 'analysis_message_differs')
    # A different partial plot.
    one = car.write_raw([dc_plot([-1.0], {'v(o1)': [1.0], 'v(o2)': [1.0]})])
    res = classify(g, dict(neo, raw=one))
    assert (res['status'], res['reason']) == ('mismatch', 'partial_plot_differs')
    # Different partial events.
    events = json.loads(json.dumps(neo['events']))
    events[0]['nodes'][0]['entries'][0]['val'] = '0s'
    res = classify(g, dict(neo, events=events))
    assert (res['status'], res['reason']) == ('mismatch', 'partial_events_differ')
    # neospice completing.
    res = classify(g, dict(neo, returncode=0, raw=car.write_raw([GOOD_PLOT])))
    assert (res['status'], res['reason']) == ('mismatch', 'neospice_completed')


def test_front_end_failure_parity():
    g = golden([], None, exit_status=1,
               stderr='Error: unknown subckt: x1 a b missing\nError: circuit not parsed.\n')
    neo = dict(returncode=1, timed_out=False, stdout='',
               stderr='Error: unknown subcircuit missing (x1)\n', raw=None, events=[],
               trace=None)
    res = classify(g, neo)
    assert res['status'] == 'front_end_failure_parity', res
    res = classify(g, dict(neo, stderr='Error: something else\n'))
    assert (res['status'], res['reason']) == ('mismatch', 'front_end_message_differs')


def test_neospice_failing_a_completed_golden():
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT])
    neo = dict(returncode=1, timed_out=False, stdout='',
               stderr='Error: DC sweep analysis: event simulation is not yet available\n',
               raw=None, events=[], trace=None)
    assert classify(g, neo)['reason'] == 'event_simulation_unavailable'
    assert classify(g, None)['reason'] == 'not_run'


# ----------------------------------------------------------------- eprint

EPRINT = ('Circuit: x\n\nNo. of Data Rows : 5\n\n**** Results Data ****\n\nTime or Step\nd1\n\n\n'
          '0.000000000e+00    0s\n5.000000000e-01    1s\n\n\n\n**** Messages ****\n\n\n'
          '**** Statistics ****\n\nOperating point analog/event alternations:  3\n'
          'Operating point load calls:                 9\n'
          'Operating point event passes:               3\n'
          'Transient analysis load calls:              0\n'
          'Transient analysis timestep backups:        0\n\n\n'
          'Note: Simulation executed from .control section \n')


def test_eprint_span():
    span = car.eprint_span(EPRINT)
    assert span.startswith('\n**** Results Data ****\n\nTime or Step\n')
    assert span.endswith('backups:        0\n\n\n')
    assert 'Note:' not in span and 'No. of Data Rows' not in span
    assert car.eprint_span('nothing here') is None


def test_eprint_text_is_compared_byte_for_byte():
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT], eprint=(EPRINT, ''))
    neo = neo_from(g, eprint=dict(stdout='other preamble\n' + car.eprint_span(EPRINT),
                                  stderr=''))
    res = classify(g, neo)
    assert res['status'] == 'exact_match' and res['eprint']['ok']
    bad = EPRINT.replace('5.000000000e-01    1s', '5.00000000e-01     1s')
    res = classify(g, neo_from(g, eprint=dict(stdout=bad, stderr='')))
    assert (res['status'], res['reason']) == ('mismatch', 'eprint')
    assert res['eprint']['first_line'] == 9
    res = classify(g, neo_from(g, eprint=dict(stdout='', stderr='')))
    assert res['eprint']['reason'] == 'no neospice eprint text'


def test_eprint_error_text():
    err = 'ERROR - Node vin is not an event node.\n'
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT], eprint=('Circuit: x\n', err))
    assert classify(g, neo_from(g, eprint=dict(stdout='', stderr=err)))['status'] == 'exact_match'
    res = classify(g, neo_from(g, eprint=dict(stdout='', stderr='')))
    assert (res['status'], res['reason']) == ('mismatch', 'eprint')
    res = classify(g, neo_from(g, eprint=dict(stdout=EPRINT, stderr=err)))
    assert res['eprint']['reason'] == 'neospice printed results'


def test_warm_eprint_is_the_oracle_when_the_warm_run_is_valid():
    # Phase 6 plan D3: the cold eprint of a truncated sweep counts fewer load
    # calls; the warm eprint (check_trace_build.py `.warm.eprint.*`) is the
    # text neospice must print, and its difference is gated even in a
    # reference-defect case.
    cold, warm, cold_plot = truncated_case()
    warm_text = EPRINT.replace('load calls:                 9', 'load calls:                 12')
    g = golden(cold, [cold_plot], warm_trace=warm_of(warm), warm_plots=[GOOD_PLOT],
               eprint=(EPRINT, ''))
    g.update(warm_eprint_stdout=warm_text, warm_eprint_stderr='')
    assert car.eprint_golden(g)[2] == 'warm'
    good = dict(stdout=car.eprint_span(warm_text), stderr='')
    res = classify(g, neo_from(g, raw=car.write_raw([GOOD_PLOT]), eprint=good))
    assert (res['status'], res['reason']) == ('reference_defect', 'hybrid_truncation'), res
    assert res['eprint']['ok'] and res['eprint']['oracle'] == 'warm'
    cold_text = dict(stdout=EPRINT, stderr='')
    res = classify(g, neo_from(g, raw=car.write_raw([GOOD_PLOT]), eprint=cold_text))
    assert (res['status'], res['reason']) == ('mismatch', 'hybrid_truncation+eprint'), res
    # The self-check oracle prints the warm text.
    assert car.oracle_neospice(g)['eprint']['stdout'] == warm_text


def test_cold_eprint_without_a_valid_warm_run():
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT], eprint=(EPRINT, ''))
    assert car.eprint_golden(g)[2] == 'cold'
    # A warm run whose compared analyses are truncated is not an oracle.
    bad_warm = dc_section(SWEEP, GOOD, called=[2, 2, 1, 1, 1])
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT], warm_trace=warm_of(bad_warm),
               warm_plots=[GOOD_PLOT], eprint=(EPRINT, ''))
    g.update(warm_eprint_stdout='other', warm_eprint_stderr='')
    assert car.eprint_golden(g)[0] == EPRINT


def test_real_to_v_gain_is_a_reference_defect():
    """The defects deck rtv_gain_const (constant real input 1.0, real_to_v
    with gain 2 and gain 0): a neospice side whose a3/a6 outputs are
    in * gain, raw columns to match, is the `real_to_v_gain` defect; one
    output one ULP off is a mismatch (compare_transient_reference.real_to_v_gain)."""
    import struct
    case = next((c for c in car.discover(('defects',)) if c['stem'] == 'rtv_gain_const'), None)
    if case is None:
        pytest.skip('rtv_gain_const has no goldens')
    g = car.load_golden(case)
    deck = car.materialize(case, car.ROOT)
    neo = car.oracle_neospice(g, deck)
    trace = [dict(r) for r in neo['trace']]
    for i, r in enumerate(trace):
        if r['r'] == 'analog_call' and r['name'] in ('a3', 'a6'):
            gain = 2.0 if r['name'] == 'a3' else 0.0
            trace[i] = dict(r, out=[H(eh.dbl(r['ev_in'][0]) * gain)])
    raw = neo['raw']
    marker = raw.index(b'Binary:\n') + len(b'Binary:\n')
    plot = car.ctr.read_raw(raw)[0]
    names, npts = plot['variables'], plot['num_points']
    nv = len(names)
    vals = list(struct.unpack(f'<{nv * npts}d', raw[marker:marker + nv * npts * 8]))
    for name, v in {'v(o2)': 2.0, 'v(o0)': 0.0, 'i(a3)': -0.002, 'i(a6)': 0.0}.items():
        for p in range(npts):
            vals[p * nv + names.index(name)] = v
    raw = raw[:marker] + struct.pack(f'<{nv * npts}d', *vals) + raw[marker + nv * npts * 8:]
    fixed = dict(neo, trace=trace, raw=raw)
    res = car.classify(g, fixed, deck)
    assert (res['status'], res['reason']) == ('reference_defect', 'real_to_v_gain'), res
    assert set(res['evidence']['real_to_v_gain']['instances']) == {'a3', 'a6'}
    # The golden copied (no difference at all) is an exact match.
    assert car.classify(g, neo, deck)['status'] == 'exact_match'
    # One output one ULP off the ramp value times gain.
    k = [i for i, r in enumerate(trace) if r['r'] == 'analog_call' and r['name'] == 'a3'][-1]
    bad = list(trace)
    bad[k] = dict(bad[k], out=[H(math.nextafter(2.0, 0.0))])
    res = car.classify(g, dict(fixed, trace=bad), deck)
    assert res['status'] == 'mismatch' and not res['real_to_v_gain']['ok']


def test_eprint_of_a_defective_cold_golden_is_reported_not_gated():
    cold, warm, cold_plot = truncated_case()
    g = golden(cold, [cold_plot], warm_trace=warm_of(warm), warm_plots=[GOOD_PLOT],
               eprint=(EPRINT, ''))
    other = EPRINT.replace('alternations:  3', 'alternations:  4')
    res = classify(g, neo_from(g, raw=car.write_raw([GOOD_PLOT]),
                               eprint=dict(stdout=other, stderr='')))
    assert res['status'] == 'reference_defect' and not res['eprint']['ok']
    assert 'not gated' in res['eprint']['note']


# ------------------------------------------------------- readers and ports

def test_raw_round_trip_and_truncated_plot():
    plots = [GOOD_PLOT, ac_plot(FREQS, {'v(x)': [1j, 2j, 3j]}), op_plot({'v(a)': 2.0})]
    data = car.write_raw(plots)
    got = car.read_plots(data)
    assert [p['plotname'] for p in got] == ['DC transfer characteristic', 'AC Analysis',
                                            'Operating Point']
    assert got[0]['vectors'][0] == SWEEP and got[1]['vectors'][1] == [1j, 2j, 3j]
    assert got[1]['complex'] and got[2]['vectors'] == [[2.0]]
    assert b''.join(p['block'] for p in got) == data
    cut = car.read_plots(data[:len(car.write_raw(plots[:1])) - 8 * 3])
    assert cut[0]['num_points'] == 4 and cut[0]['header_points'] == 5
    dup = car.read_plots(car.write_raw([op_plot({'i(adac)': 1.0}) | dict(
        variables=[('i(adac)', 'current'), ('i(adac)', 'current')], vectors=[[1.0], [2.0]])]))
    assert dup[0]['keys'] == ['i(adac)#0', 'i(adac)#1']


def test_plot_sections_follow_names_and_order():
    secs = [dict(name='ac'), dict(name='dc'), dict(name='dcop'), dict(name='noise')]
    plots = [dict(plotname=n) for n in ('AC Analysis', 'DC transfer characteristic',
                                        'Operating Point', 'Noise Spectral Density Curves',
                                        'Integrated Noise')]
    assert car.plot_sections(plots, secs) == [0, 1, 2, 3, 3]


def test_dc_replay_gives_the_saving_point_and_validates():
    sec = eh.sections(number(dc_section(SWEEP, GOOD)))[0]
    rep = eh.dc_replay(sec)
    assert [(e['val'], e['point']) for e in rep['nodes'][0]['entries']] == [('0s', 0), ('1s', 2)]
    assert eh.history_equal(eh.strip_points(rep), eh.section_history(sec)) == []
    assert [p['point'] for p in eh.dc_points(sec)] == list(range(5))
    assert eh.truncated_hybrids(sec) == []
    values, inferred, inconsistent = car.sweep_values(sec, None)
    assert values[:4] == SWEEP[:4] and inferred == [4] and inconsistent == []


def test_value_equal_by_type():
    assert eh.value_equal('real', '0x1p+0', '0x1.0p+0')
    assert eh.value_equal('real', '0x0p+0', '-0x0p+0')
    assert eh.value_equal('int', 3, 3) and not eh.value_equal('d', '0s', '0r')
    assert eh.initial_value('real') == '0x0p+0' and eh.initial_value('d') == '0u'


def test_frequency_blocks():
    sec = eh.sections(number(op_section('ac', D_HIGH, freqs=FREQS, blocks=[0, 0, 1])))[0]
    blocks = eh.frequency_blocks(sec)
    assert [b[0] for b in blocks] == [H(f) for f in FREQS]
    assert blocks[0][1] == blocks[1][1] != blocks[2][1] and 'n' not in blocks[0][1][0]


def test_deck_reading():
    deck = (b'title\n* comment\nr1 vdd in rmod 1k\n.model rmod r (tce=125m tc1=0)\n'
            b'r2 a b 1k\n.dc r1 500 2000 500 vb 0 1 1\n.end\n')
    assert car.dc_sweep_source(deck) == ('r', 'r1')
    assert car.resistor_model_tce(deck, 'r1') == 0.125
    assert car.resistor_model_tce(deck, 'r2') == 0.0
    assert car.dc_sweep_source(b't\n.dc temp 0 50 25\n') == ('temp', 'temp')
    assert car.dc_sweep_source(b't\n.dc\n+ i1 0 1m 1u\n') == ('i', 'i1')
    assert car.dc_sweep_source(b't\n.op\n') is None


# ----------------------------------------------------------------- runner

def test_runner_with_data_files_and_eprint(tmp_path):
    """compare_case runs the CLI in a fresh directory holding `in.cir` and the
    case's data files, then a second run with `--eprint`; a stand-in CLI that
    writes the oracle's data gives an exact match."""
    sets = tmp_path / 'set'
    (sets / 'sub').mkdir(parents=True)
    (sets / 'goldens').mkdir()
    deck = sets / 'deck.cir'
    deck.write_bytes(DECK_V)
    (sets / 'sub' / 'data.txt').write_text('payload\n')
    (sets / 'decks.ndjson').write_text(json.dumps(dict(
        id='case one', deck=str(deck), eprint=['d1', 'd2'], data_files=['sub/data.txt'])) + '\n')
    g = golden(dc_section(SWEEP, GOOD), [GOOD_PLOT], eprint=(EPRINT, ''))
    stem = car.safe_id('case one')
    gd = sets / 'goldens'
    with gzip.open(gd / f'{stem}.trace.jsonl.gz', 'wt') as fh:
        fh.write(''.join(json.dumps(r) + '\n' for r in g['trace']))
    (gd / f'{stem}.raw').write_bytes(g['raw'])
    (gd / f'{stem}.stdout').write_text('')
    (gd / f'{stem}.stderr').write_text('')
    (gd / f'{stem}.eprint.stdout').write_text(EPRINT)
    (gd / f'{stem}.eprint.stderr').write_text('')
    (gd / f'{stem}.invocation.json').write_text(json.dumps(dict(
        g['invocation'], deck_sha256=hashlib.sha256(DECK_V).hexdigest())))
    cases = car.discover((), [sets])
    assert [c['id'] for c in cases] == ['set/case one']
    neo = car.oracle_neospice(car.load_golden(cases[0]))
    (tmp_path / 'raw').write_bytes(neo['raw'])
    (tmp_path / 'events').write_text(''.join(json.dumps(r) + '\n' for r in neo['events']))
    (tmp_path / 'eprint').write_text(EPRINT)
    log = tmp_path / 'calls.jsonl'
    cli = tmp_path / 'neospice'
    cli.write_text(textwrap.dedent(f'''\
        #!{sys.executable}
        import json, os, shutil, sys
        a = sys.argv[1:]
        with open({str(log)!r}, 'a') as fh:
            fh.write(json.dumps(dict(args=a, data=open('sub/data.txt').read())) + '\\n')
        if '--eprint' in a:
            sys.stdout.write(open({str(tmp_path / 'eprint')!r}).read())
        shutil.copy({str(tmp_path / 'raw')!r}, a[a.index('-o') + 1])
        shutil.copy({str(tmp_path / 'events')!r}, a[a.index('--events') + 1])
        '''))
    cli.chmod(cli.stat().st_mode | stat.S_IEXEC)
    rec = car.compare_case(cases[0], cli, 30, tmp_path)
    assert rec['status'] == 'exact_match', rec
    calls = [json.loads(ln) for ln in log.read_text().splitlines()]
    assert calls[0]['args'] == ['in.cir', '-D', 'ngbehavior=psa', '-o', 'op.raw', '--events',
                                'events.json', '--event-trace', 'trace.jsonl']
    assert calls[1]['args'] == calls[0]['args'] + ['--eprint', 'd1,d2']
    assert {c['data'] for c in calls} == {'payload\n'}
    json.dumps(car.ctr.jsonable(rec), allow_nan=False, default=str)
    summary = car.summarize([rec])
    assert summary['counts']['exact_match'] == 1
    assert 'set/case one | exact_match' in car.table([rec])
    # The self check reaches the same verdict without a CLI.
    assert car.compare_case(cases[0], None, 30, tmp_path, self_check=True)['status'] == \
        'exact_match'


# ------------------------------------------------- committed goldens

COMMITTED = car.discover(tuple(car.SET_DIRS))
CORPUS = Path(os.environ.get('KICAD_MODELS', car.ROOT.parents[2] / 'third_party/KiCad-Spice-Library/Models'
                             if (car.ROOT.parents[2] / 'third_party').exists()
                             else car.ROOT / 'third_party/KiCad-Spice-Library/Models'))
SELF_STATUSES = {'exact_match', 'reference_defect', 'excluded_interface',
                 'front_end_failure_parity', 'analysis_failure_parity'}


@pytest.mark.parametrize('cid', [c['id'] for c in COMMITTED] or ['none'])
def test_committed_golden_against_its_oracle(cid):
    """Every committed analysis golden against the neospice side a defect-free
    run would give: never a mismatch."""
    if cid == 'none':
        pytest.skip('no analysis goldens committed yet')
    c = next(x for x in COMMITTED if x['id'] == cid)
    if car.ctr.CORPUS_TOKEN.encode() in Path(c['deck']).read_bytes() and not CORPUS.is_dir():
        pytest.skip('the deck includes the pinned KiCad corpus, which is not present')
    rec = car.compare_case(c, None, 30, CORPUS, self_check=True)
    assert rec['status'] in SELF_STATUSES, rec.get('reason')


# ------------------------- data files and eprint in the other two tools

def test_shared_data_file_and_eprint_helpers(tmp_path):
    cdr = car.cdr
    (tmp_path / 'test').mkdir()
    (tmp_path / 'test' / 'a.txt').write_text('x')
    pairs = cdr.data_file_pairs(['test/a.txt'], tmp_path)
    work = tmp_path / 'work'
    work.mkdir()
    cdr.copy_data_files(pairs, work)
    assert (work / 'test' / 'a.txt').read_text() == 'x'
    for bad in ('../a.txt', str(tmp_path / 'a.txt')):
        with pytest.raises(ValueError):
            cdr.data_file_pairs([bad], tmp_path)
    assert cdr.eprint_command(['neospice', 'in.cir'], ['a', 'b']) == \
        ['neospice', 'in.cir', '--eprint', 'a,b']
    bad = dict(ok=False)
    assert cdr.gate_eprint('exact_match', None, bad) == ('mismatch', 'eprint')
    assert cdr.gate_eprint('mismatch', 'events', bad) == ('mismatch', 'events+eprint')
    assert cdr.gate_eprint('reference_defect', 'plain_gate_dhi', bad) == \
        ('reference_defect', 'plain_gate_dhi') and 'not gated' in bad['note']
    excluded = dict(ok=False)
    assert cdr.gate_eprint('excluded_interface', 'hertz_operating_point', excluded) == \
        ('excluded_interface', 'hertz_operating_point') and 'not gated' in excluded['note']
    assert cdr.gate_eprint('analysis_failure_parity', None, dict(ok=False)) == \
        ('mismatch', 'eprint')
    assert cdr.gate_eprint('exact_match', None, dict(ok=True)) == ('exact_match', None)
    assert cdr.gate_eprint('exact_match', None, None) == ('exact_match', None)


def stand_in_cli(tmp_path, files, log):
    """A stand-in neospice: logs its arguments and the data file, copies the
    given outputs, prints the eprint text on an --eprint run."""
    cli = tmp_path / 'neospice'
    cli.write_text(textwrap.dedent(f'''\
        #!{sys.executable}
        import json, os, shutil, sys
        a = sys.argv[1:]
        files = {files!r}
        with open({str(log)!r}, 'a') as fh:
            data = open('test/data.txt').read() if os.path.exists('test/data.txt') else None
            fh.write(json.dumps(dict(args=a, data=data)) + '\\n')
        if '--eprint' in a and 'eprint' in files:
            sys.stdout.write(open(files['eprint']).read())
        for flag in ('-o', '--events', '--event-trace'):
            if flag in a and flag in files:
                shutil.copy(files[flag], a[a.index(flag) + 1])
        '''))
    cli.chmod(cli.stat().st_mode | stat.S_IEXEC)
    return cli


def test_transient_tool_copies_data_files_and_compares_eprint(tmp_path):
    ctr = car.ctr
    src = ctr.MS / 'trace_smoke'
    if not (src / 'goldens' / 'xspice_inv_tran.invocation.json').exists():
        pytest.skip('no trace_smoke goldens')
    d = tmp_path / 'fixtures'
    (d / 'goldens').mkdir(parents=True)
    (d / 'test').mkdir()
    (d / 'test' / 'data.txt').write_text('rows\n')
    (d / 'xspice_inv_tran.cir').write_bytes((src / 'xspice_inv_tran.cir').read_bytes())
    for f in (src / 'goldens').glob('xspice_inv_tran.*'):
        (d / 'goldens' / f.name).write_bytes(f.read_bytes())
    (d / 'goldens' / 'xspice_inv_tran.eprint.stdout').write_text(EPRINT)
    (d / 'goldens' / 'xspice_inv_tran.eprint.stderr').write_text('')
    (d / 'decks.ndjson').write_text(json.dumps(dict(
        id='xspice_inv_tran', deck='xspice_inv_tran.cir', eprint=['d1'],
        data_files=['test/data.txt'])) + '\n')
    cases = ctr.discover_dirs([d])
    assert [c['id'] for c in cases] == ['fixtures/xspice_inv_tran']
    assert cases[0]['entry']['eprint'] == ['d1']
    g = ctr.load_golden(cases[0])
    assert g['eprint_stdout'] == EPRINT
    # neospice's side: the save = true reconstruction (as phase 3's tests).
    trace = [dict(r) for r in g['trace']]
    rec = eh.reconstruct(trace, save=True)
    rec.pop('order')
    rec.update(r='history', rc=0)
    for i, r in enumerate(trace):
        if r['r'] == 'history' and r.get('analysis') == 'tran':
            trace[i] = dict(rec, n=r.get('n'))
    events = [rec if name == 'tran' else ctr.histories(g['trace'])[name]
              for name in ctr.analyses(g['trace'])]
    (tmp_path / 'raw').write_bytes(g['raw'])
    (tmp_path / 'events').write_text(''.join(json.dumps(r) + '\n' for r in events))
    (tmp_path / 'trace').write_text(''.join(json.dumps(r) + '\n' for r in trace))
    (tmp_path / 'eprint').write_text(EPRINT)
    log = tmp_path / 'calls.jsonl'
    files = {'-o': str(tmp_path / 'raw'), '--events': str(tmp_path / 'events'),
             '--event-trace': str(tmp_path / 'trace'), 'eprint': str(tmp_path / 'eprint')}
    cli = stand_in_cli(tmp_path, files, log)
    res = ctr.compare_case(cases[0], cli, 30, tmp_path)
    assert res['status'] == 'exact_match', res.get('reason')
    assert res['eprint']['ok']
    calls = [json.loads(ln) for ln in log.read_text().splitlines()]
    assert len(calls) == 2 and calls[1]['args'][-2:] == ['--eprint', 'd1']
    assert {c['data'] for c in calls} == {'rows\n'}
    (tmp_path / 'eprint').write_text(EPRINT.replace('    1s', '    1r'))
    res = ctr.compare_case(cases[0], cli, 30, tmp_path)
    assert (res['status'], res['reason']) == ('mismatch', 'eprint')


def test_digital_tool_runs_data_files_and_eprint(tmp_path):
    cdr = car.cdr
    (tmp_path / 'src' / 'test').mkdir(parents=True)
    (tmp_path / 'src' / 'test' / 'data.txt').write_text('rows\n')
    log = tmp_path / 'calls.jsonl'
    (tmp_path / 'eprint').write_text(EPRINT)
    cli = stand_in_cli(tmp_path, {'eprint': str(tmp_path / 'eprint')}, log)
    case = dict(text=b't\n.op\n.end\n', eprint=['d1'],
                data_files=cdr.data_file_pairs(['test/data.txt'], tmp_path / 'src'))
    ref = dict(invocation=['-n', '-D', 'ngbehavior=psa', '-b', 'in.cir', '-r', 'op.raw'])
    neo, _ = cdr.run_neospice(case, ref, cli, 30)
    assert cdr.compare_eprint(EPRINT, '', neo['eprint']['stdout'], neo['eprint']['stderr'])['ok']
    calls = [json.loads(ln) for ln in log.read_text().splitlines()]
    assert calls[1]['args'] == calls[0]['args'] + ['--eprint', 'd1']
    assert {c['data'] for c in calls} == {'rows\n'}


def test_label_defect_eprint_differs_only_in_step_labels():
    head = '\n**** Results Data ****\n\nTime or Step\nd\n\n\n'
    tail = '\n\n\n**** Messages ****\n\n\n**** Statistics ****\n\n' \
           'Transient analysis timestep backups:        0\n\n'
    ng = 'x' + head + '0.000000000e+00    0s\n0.000000000e+00    1s' + tail
    neo = 'y' + head + '5.000000000e+02    0s\n1.500000000e+03    1s' + tail
    other = 'y' + head + '5.000000000e+02    0s\n1.500000000e+03    0s' + tail
    run = lambda text: dict(eprint=dict(stdout=text, stderr=''))
    assert car.label_defect_only('res_sweep_label', ng, run(neo))
    assert car.label_defect_only('hybrid_truncation+optran_label', ng, run(neo))
    assert not car.label_defect_only('res_sweep_label', ng, run(other))
    assert not car.label_defect_only('hybrid_truncation', ng, run(neo))
    assert not car.label_defect_only(None, ng, run(neo))
