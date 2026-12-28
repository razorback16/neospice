"""tools/compare_transient_reference.py on the ngspice 47 goldens and synthetic
neospice-side data (task 3.9): every golden against itself is an exact match
(or the failure parity of its outcome), a hand-edited node value is a
mismatch, an ADC posting shifted by one ULP with its descendants is an
analog-step difference, a shifted delay operand is a mismatch; the analog port
of compare_transient, the raw reader, the `.tran` card and the runner."""
import json
import math
import os
from pathlib import Path
import stat
import struct
import sys
import textwrap

import pytest

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import compare_transient_reference as ctr  # noqa: E402
import event_history as eh  # noqa: E402

MS = ctr.MS
CORPUS = Path(os.environ.get('KICAD_MODELS', ctr.ROOT.parents[2] / 'third_party/KiCad-Spice-Library/Models'
                             if (ctr.ROOT.parents[2] / 'third_party').exists()
                             else ctr.ROOT / 'third_party/KiCad-Spice-Library/Models'))
CASES = {c['id']: c for c in ctr.discover(ctr.SETS)}
TIME_FIELDS = ('time', 'posted', 'new_time', 'evt_step', 'ckt_time', 'brk0', 'brk1',
               'bp_current', 'bp_last', 'out_next', 'inst_next', 'removed')


def case(cid):
    if cid not in CASES:
        pytest.skip(f'{cid} has no goldens')
    return CASES[cid]


def tstart_of(c):
    deck = ctr.materialize(c, CORPUS)
    return ctr.tran_card(deck)[0]


def as_neospice(golden, trace=None, init_time=0.0, raw=None):
    """neospice-side data made from a trace: the trace (default the golden's)
    with its tran history replaced by the save = true reconstruction, the
    matching --events records and the golden's raw and outputs."""
    trace = [dict(r) for r in (golden['trace'] if trace is None else trace)]
    events = []
    for name in ctr.analyses(trace):
        if name == 'tran':
            rec = eh.reconstruct(trace, save=True, init_time=init_time)
            rec.pop('order')
            rec.update(r='history', rc=0)
            events.append(rec)
            for i, r in enumerate(trace):
                if r['r'] == 'history' and r.get('analysis') == 'tran':
                    trace[i] = dict(rec, n=r.get('n'))
        else:
            events.append(ctr.histories(trace)[name])
    return dict(returncode=golden['invocation']['exit_status'], timed_out=False,
                stdout=golden['stdout'], stderr=golden['stderr'],
                raw=golden['raw'] if raw is None else raw, events=events,
                trace=trace or None)


def classify_self(cid):
    c = case(cid)
    g = ctr.load_golden(c)
    t0 = tstart_of(c)
    return ctr.classify(g, as_neospice(g, init_time=t0), init_time=t0)


# ------------------------------------------------------------- self compare

SELF = ['trace_smoke/xspice_inv_tran', 'trace_smoke/xspice_dff_tran',
        'trace_smoke/xspice_noopalter_tran', 'trace_smoke/psa_inv_tran',
        'tran_reference/100117_f2c2220f', 'tran_reference/74HC4516_045d43d0',
        'models/inertial_gates', 'models/seq_random', 'models/d_osc_basic',
        'tran/op_then_tran', 'tran/tstart', 'tran/uic', 'tran/hybrid_models1_dc',
        'tran/contention', 'tran/rejected_steps']


@pytest.mark.parametrize('cid', SELF)
def test_golden_against_itself_is_exact(cid):
    res = classify_self(cid)
    assert res['status'] == 'exact_match', res.get('reason')
    tran = res['events'].get('tran')
    if tran is not None:
        assert tran['pairwise']['identical'] and tran['order_matches']
        assert tran['last_entries_match']


@pytest.mark.parametrize('cid,status', [('tran/timestep_too_small', 'analysis_failure_parity'),
                                        ('tran/op_failure', 'analysis_failure_parity'),
                                        ('tran/bad_io_type', 'front_end_failure_parity')])
def test_failing_golden_against_itself(cid, status):
    assert classify_self(cid)['status'] == status


def test_every_reference_deck_hashes_like_its_golden_run():
    for cid, c in CASES.items():
        want = ctr.load_golden(c)['invocation']['deck_sha256']
        assert ctr.golden_deck_sha256(c) == want, cid


def test_case_sets():
    ids = [c['id'] for c in ctr.discover()]
    assert sum(i.startswith('tran_reference/') for i in ids) == 150
    assert all(i.startswith(('tran_reference/', 'tran/')) for i in ids)
    assert {'trace_smoke/xspice_inv_tran', 'trace_smoke/psa_inv_tran'} <= set(CASES)
    assert 'trace_smoke/xspice_inv_op' not in CASES


def test_excluded_decks_are_not_cases(tmp_path):
    """A deck in `excluded.ndjson` keeps its deck and goldens but no set runs
    it: the two pll examples of tran, whose uic start is an ngspice 47 defect
    (their -noopalter twins are cases)."""
    excluded = ctr.excluded_entries(MS / 'tran' / 'examples')
    assert set(excluded) == {'pll-xspice-fstep_tran', 'shared-pll-xspice_tran'}
    assert all(e['excluded'] for e in excluded.values())
    for stem in excluded:
        assert (MS / 'tran' / 'goldens' / f'{stem}.invocation.json').is_file()
        assert ctr._deck_for(MS / 'tran', stem) is not None
    ids = {c['id'] for c in ctr.discover(('tran',))}
    assert not ids & {f'tran/{stem}' for stem in excluded}
    assert 'tran/delta-sigma-1_tran' in ids
    assert {f'tran/{stem}'.replace('_tran', '-noopalter_tran') for stem in excluded} <= ids
    # The same rule for a set directory given with --dir.
    d = tmp_path / 'extra'
    (d / 'goldens').mkdir(parents=True)
    for stem in ('kept', 'dropped'):
        (d / f'{stem}.cir').write_text('* x\n.end\n')
        (d / 'goldens' / f'{stem}.invocation.json').write_text('{}')
    (d / 'excluded.ndjson').write_text(json.dumps(dict(id='dropped', excluded='why')) + '\n')
    assert [c['id'] for c in ctr.discover_dirs([d])] == ['extra/kept']


# ---------------------------------------------------------- perturbations

def shift(trace, start_old, start_new, delay_at=None, new_delay=None):
    """A copy of a trace in which the time start_old becomes start_new and
    every event time derived from it (posted + delay) follows, as the
    neospice run would record it; `delay_at` (a record position) gets
    `new_delay` instead of its delay operand."""
    m = {eh.bits(start_old): start_new}
    out = []
    for i, r in enumerate(trace):
        r = dict(r)
        if r['r'] == 'post_output' and 'delay' in r:
            posted, d, t = eh.dbl(r['posted']), eh.dbl(r['delay']), eh.dbl(r['time'])
            if i == delay_at:
                d = new_delay
                r['delay'] = eh.hexd(d)
            p2 = m.get(eh.bits(posted), posted)
            if i == delay_at or not eh.same(p2, posted):
                t2 = p2 + d
                if not eh.same(t2, t):
                    m[eh.bits(t)] = t2
        for f in TIME_FIELDS:
            v = r.get(f)
            if isinstance(v, str) and v.startswith(('0x', '-0x')) and eh.bits(eh.dbl(v)) in m:
                r[f] = eh.hexd(m[eh.bits(eh.dbl(v))])
        out.append(r)
    return out


def adc_roots(trace):
    """(entry node, root time) of entries posted by a hybrid STEP_PENDING call."""
    c = eh.causes(trace)
    out = []
    for name, ids in c.entries.items():
        for gid in ids:
            chain = c.chain(gid)
            if len(chain) == 3 and chain[-1].get('root') == 'analog_step':
                out.append((name, chain[-1]['time']))
    return out


def perturbed_case(cid, pick=lambda roots: roots[len(roots) // 2]):
    c = case(cid)
    g = ctr.load_golden(c)
    name, t = pick(adc_roots(g['trace']))
    t2 = math.nextafter(t, math.inf)
    return c, g, shift(g['trace'], t, t2), (name, t, t2)


@pytest.mark.parametrize('cid', ['trace_smoke/xspice_inv_tran', 'trace_smoke/xspice_dff_tran',
                                 'tran_reference/100117_f2c2220f'])
def test_adc_posting_shifted_one_ulp_is_an_analog_step_difference(cid):
    c, g, trace, (name, t, t2) = perturbed_case(cid)
    neo = as_neospice(g, trace)
    res = ctr.classify(g, neo)
    tran = res['events']['tran']
    assert res['status'] == 'analog_step_difference', (res['reason'], tran['reasons'])
    assert tran['differing_count'] >= 1
    ev = tran['differing_events'][0]
    assert ev['explained'] and ev['root']['kind'] == 'analog_step'
    assert ev['root']['ulp'] == 1
    assert tran['pairwise']['paired_differing'] >= 1 and tran['pairwise']['max_ulp'] == 1
    assert tran['pairwise']['only_ngspice_count'] == 0 == tran['pairwise']['only_neospice_count']
    # The analog columns are reported, not gated.
    worse = ctr.classify(g, as_neospice(g, trace, raw=scale_raw(g['raw'], 1, 1.5)))
    assert worse['status'] == 'analog_step_difference' and not worse['analog']['ok']


def test_shifted_delay_operand_is_a_mismatch():
    c = case('trace_smoke/xspice_inv_tran')
    g = ctr.load_golden(c)
    trace = g['trace']
    pos = next(i for i, r in enumerate(trace) if r['r'] == 'post_output' and r['inst'] == 'a2'
               and i > len(trace) // 2)
    d, posted = eh.dbl(trace[pos]['delay']), eh.dbl(trace[pos]['posted'])
    d2 = math.nextafter(d, 1.0)
    while eh.same(posted + d2, posted + d):      # shift until the event time moves
        d2 = math.nextafter(d2, 1.0)
    shifted = shift(trace, 0.0, 0.0, pos, d2)
    neo = as_neospice(g, shifted)
    res = ctr.classify(g, neo)
    assert res['status'] == 'mismatch'
    tran = res['events']['tran']
    assert any('delay operand of a2 differs' in r for r in tran['reasons'])
    assert not tran['delay_operands_match'] and tran['first_difference']['node'] == 'dout'


def test_shifted_delay_operand_without_a_time_change_is_a_mismatch():
    """A delay operand differs even where the sum rounds to the same time."""
    c = case('trace_smoke/xspice_inv_tran')
    g = ctr.load_golden(c)
    trace = [dict(r) for r in g['trace']]
    for pos, r in enumerate(trace):
        if r['r'] == 'post_output' and r['inst'] == 'a2' and pos > len(trace) // 2:
            d = eh.dbl(r['delay'])
            for k in range(1, 64):
                d2 = d
                for _ in range(k):
                    d2 = math.nextafter(d2, 0.0)
                if eh.same(eh.dbl(r['posted']) + d2, eh.dbl(r['time'])) and not eh.same(d2, d):
                    trace[pos] = dict(r, delay=eh.hexd(d2))
                    break
            else:
                continue
            break
    else:
        pytest.skip('no rounding-absorbed delay change found')
    res = ctr.classify(g, as_neospice(g, trace))
    assert res['status'] == 'mismatch'


def test_hand_edited_node_value_is_a_mismatch():
    c = case('trace_smoke/xspice_inv_tran')
    g = ctr.load_golden(c)
    trace = [dict(r) for r in g['trace']]
    pos = [i for i, r in enumerate(trace) if r['r'] == 'node_eval' and r['name'] == 'dout'][-3]
    trace[pos]['val'] = '1s' if trace[pos]['val'] != '1s' else '0s'
    res = ctr.classify(g, as_neospice(g, trace))
    assert res['status'] == 'mismatch' and res['reason'] == 'events'
    assert any('value sequence of dout differs' in r for r in res['events']['tran']['reasons'])
    assert res['events']['tran']['first_difference']['node'] == 'dout'


def test_event_result_must_equal_the_neospice_trace():
    c = case('trace_smoke/xspice_inv_tran')
    g = ctr.load_golden(c)
    neo = as_neospice(g)
    neo['events'][0]['nodes'][0]['entries'][-1]['val'] = 'Uu'
    res = ctr.classify(g, neo)
    assert res['status'] == 'mismatch' and 'event_result_differs_from_trace' in res['reason']


def test_exact_events_with_analog_out_of_tolerance_is_a_mismatch():
    c = case('trace_smoke/xspice_inv_tran')
    g = ctr.load_golden(c)
    res = ctr.classify(g, as_neospice(g, raw=scale_raw(g['raw'], 2, 1.01)))
    assert res['status'] == 'mismatch' and res['reason'] == 'analog'
    assert res['analog']['plots'][0]['worst_signal'] == 'v(out)'
    # 1e-4 relative is inside the 1e-3 tolerance.
    assert ctr.classify(g, as_neospice(g, raw=scale_raw(g['raw'], 2, 1.0001)))['status'] == \
        'exact_match'


def test_failure_statuses():
    c = case('trace_smoke/xspice_inv_tran')
    g = ctr.load_golden(c)
    unavailable = dict(returncode=1, timed_out=False, stdout='',
                       stderr='Error: event simulation is not yet available\n', raw=None,
                       events=[], trace=None)
    res = ctr.classify(g, unavailable)
    assert (res['status'], res['reason']) == ('mismatch', 'event_simulation_unavailable')
    assert ctr.classify(g, None)['reason'] == 'not_run'
    failed = dict(g, invocation=dict(g['invocation'], exit_status=1),
                  stderr='doAnalyses: TRAN:  Timestep too small; time = 1e-9\n'
                         'run simulation(s) aborted\n')
    neo = dict(unavailable, stderr='Error: Timestep too small at time 1e-9\n')
    assert ctr.classify(failed, neo)['status'] == 'analysis_failure_parity'
    neo_other = dict(unavailable, stderr='Error: singular matrix\n')
    res = ctr.classify(failed, neo_other)
    assert res['status'] == 'mismatch' and res['missing_messages'] == [['Timestep too small']]
    done = as_neospice(g)
    assert ctr.classify(failed, done)['reason'] == 'neospice_completed'


def test_front_end_parity_by_kind():
    golden = dict(invocation=dict(exit_status=1), trace=[], raw=None, stdout='',
                  stderr="Error: unknown subckt: x1 a b foo\n")
    neo = dict(returncode=1, timed_out=False, stdout='', stderr='unknown subcircuit foo\n',
               raw=None, events=[], trace=None)
    assert ctr.classify(golden, neo)['status'] == 'front_end_failure_parity'
    neo_ok = dict(neo, returncode=0)
    assert ctr.classify(golden, neo_ok)['status'] == 'mismatch'


def test_circuit_not_parsed_keys_on_the_error_line_before_it():
    # ngspice 47's real output for tran/bad_io_type (inp.c:1505, runcoms.c:250).
    g = ctr.load_golden(case('tran/bad_io_type'))
    neo = dict(returncode=1, timed_out=False, stdout='',
               stderr="Parse error: Line 15: A device 'a1': Port type d is invalid\n",
               raw=None, events=[], trace=None)
    res = ctr.classify(g, neo)
    assert (res['ngspice_failure'], res['ngspice_key']) == ('other', 'Port type d is invalid')
    assert res['status'] == 'front_end_failure_parity'
    # Another error message, or only "circuit not parsed", is not parity.
    other = dict(neo, stderr="Parse error: Line 15: A device 'a1': unknown port type\n")
    assert ctr.classify(g, other)['status'] == 'mismatch'
    assert ctr.classify(g, dict(neo, stderr='Error: circuit not parsed.\n'))['status'] == \
        'mismatch'
    # Without the streams the key stays ngspice's last diagnostic line.
    import compare_front_end as cfe
    ref = dict(diagnostics=dict(lines=[dict(stream='stderr', line=cfe.NOT_PARSED)]))
    assert cfe.ngspice_failure(ref) == ('other', cfe.NOT_PARSED)
    assert cfe.not_parsed_key('no such line\n') is None


# ------------------------------------------------------------ analog port

def scale_raw(data, column, factor):
    """A raw file with one column of its first plot scaled."""
    marker = data.index(b'Binary:\n') + len(b'Binary:\n')
    plots = ctr.read_raw(data)
    nv, npts = len(plots[0]['variables']), plots[0]['num_points']
    vals = list(struct.unpack(f'<{nv * npts}d', data[marker:marker + nv * npts * 8]))
    for p in range(npts):
        vals[p * nv + column] *= factor
    return data[:marker] + struct.pack(f'<{nv * npts}d', *vals) + data[marker + nv * npts * 8:]


def test_raw_time_column_is_the_accepted_steps():
    for cid in ('trace_smoke/xspice_inv_tran', 'tran_reference/100117_f2c2220f'):
        g = ctr.load_golden(case(cid))
        plots = ctr.read_raw(g['raw'])
        assert len(plots) == 1 and plots[0]['plotname'] == 'Transient Analysis'
        assert plots[0]['vectors'][0] == eh.accepted_steps(g['trace'])


def test_repeated_labels_stay_separate_columns():
    g = ctr.load_golden(case('tran_reference/100117_f2c2220f'))
    plot = ctr.read_raw(g['raw'])[0]
    assert plot['variables'].count('i(auto_dac3)') == 2
    tr = ctr._transient_of(plot)
    assert {'i(auto_dac3)#0', 'i(auto_dac3)#1'} <= set(tr['currents'])


def test_interpolation_port():
    xs = [0.0, 1.0, 2.0, 3.0, 4.0, 5.0]
    cubic = [x ** 3 - 2 * x * x + 0.5 * x + 1 for x in xs]
    # The four-point stencil reproduces a cubic exactly.
    for x in (0.25, 1.5, 2.75, 4.5):
        assert ctr.interpolate(xs, cubic, x) == pytest.approx(x ** 3 - 2 * x * x + 0.5 * x + 1,
                                                              rel=1e-15)
    # Flat neighbours give the linear value; a sample is returned at its own x.
    flat = [1.0, 1.0, 2.0, 5.0, 5.0, 5.0]
    assert ctr.interpolate(xs, flat, 1.5) == 1.5
    assert ctr.interpolate(xs, cubic, 3.0) == cubic[3]
    assert ctr.interpolate(xs, cubic, -1.0) == cubic[0] and ctr.interpolate(xs, cubic, 9) == cubic[-1]


def test_compare_transient_port():
    t = [0.0, 1e-9, 2e-9, 3e-9]
    ref = dict(time=t, voltages={'v(a)': [0.0, 1.0, 2.0, 1.0]}, currents={'i(v1)': [0.0, 1e-3, 0.0, -1e-3]})
    same = ctr.compare_transient(ref, ref)
    assert same['passed'] and same['worst_error'] == 0.0 and same['points'] == 8
    off = dict(ref, voltages={'v(a)': [0.0, 1.0, 2.0 * 1.002, 1.0]})
    res = ctr.compare_transient(ref, off)
    assert not res['passed'] and res['worst_signal'] == 'v(a)'
    assert res['worst_error'] == pytest.approx(0.002 / 1.0 * 1.0, rel=1e-9) or res['worst_error'] > 1e-3
    missing = dict(ref, currents={})
    assert ctr.compare_transient(ref, missing)['worst_signal'] == 'i(v1)'
    short = dict(time=t[:3], voltages={'v(a)': [0.0, 1.0, 2.0]}, currents={'i(v1)': [0, 0, 0]})
    assert 'cover' in ctr.compare_transient(ref, short)['worst_signal']
    # A denser neospice grid is compared on the union of both grids.
    dense_t = [0.0, 0.5e-9, 1e-9, 1.5e-9, 2e-9, 2.5e-9, 3e-9]
    dense = dict(time=dense_t, voltages={'v(a)': [0.0, 0.5, 1.0, 1.5, 2.0, 1.5, 1.0]},
                 currents={'i(v1)': [0.0, 0.5e-3, 1e-3, 0.5e-3, 0.0, -0.5e-3, -1e-3]})
    res = ctr.compare_transient(ref, dense)
    assert res['points'] == 14


def test_tran_card():
    assert ctr.tran_card('* x\n.tran 1n 100n\n.end\n') == (0.0, False)
    assert ctr.tran_card('.TRAN 1n 100n 20n 1n UIC\n') == (pytest.approx(20e-9), True)
    assert ctr.tran_card('.tran 1n\n+ 100n 5u\n') == (pytest.approx(5e-6), False)
    assert ctr.tran_card('.op\n') == (0.0, None)
    assert ctr.spice_number('2.5meg') == 2.5e6 and ctr.spice_number('10us') == pytest.approx(1e-5)


# ------------------------------------------------------------------ runner

def test_runner_end_to_end_with_a_stand_in_cli(tmp_path):
    """compare_case runs the CLI with the golden invocation translated, the
    events file and the event trace; a stand-in CLI that writes the golden's
    data (as neospice would) gives an exact match."""
    c = case('trace_smoke/xspice_inv_tran')
    g = ctr.load_golden(c)
    neo = as_neospice(g)
    (tmp_path / 'raw').write_bytes(g['raw'])
    (tmp_path / 'events').write_text(''.join(json.dumps(r) + '\n' for r in neo['events']))
    (tmp_path / 'trace').write_text(''.join(json.dumps(r) + '\n' for r in neo['trace']))
    cli = tmp_path / 'neospice'
    cli.write_text(textwrap.dedent(f'''\
        #!{sys.executable}
        import shutil, sys, json
        a = sys.argv[1:]
        json.dump(a, open({str(tmp_path / 'args.json')!r}, 'w'))
        shutil.copy({str(tmp_path / 'raw')!r}, a[a.index('-o') + 1])
        shutil.copy({str(tmp_path / 'events')!r}, a[a.index('--events') + 1])
        shutil.copy({str(tmp_path / 'trace')!r}, a[a.index('--event-trace') + 1])
        '''))
    cli.chmod(cli.stat().st_mode | stat.S_IEXEC)
    rec = ctr.compare_case(c, cli, 30, CORPUS)
    assert rec['status'] == 'exact_match', rec.get('reason')
    args = json.loads((tmp_path / 'args.json').read_text())
    assert args == ['in.cir', '-D', 'ngbehavior=psa', '-o', 'op.raw', '--events', 'events.json',
                    '--event-trace', 'trace.jsonl']
    # A record survives strict JSON.
    json.dumps(ctr.jsonable(rec), allow_nan=False, default=str)
    summary = ctr.summarize([rec])
    assert summary['counts']['exact_match'] == 1 and summary['cases'] == 1
    assert 'trace_smoke/xspice_inv_tran | exact_match' in ctr.table([rec])


# ------------------------------------------------- real_to_v gain defect

RTV_DIR = MS / 'analyses' / 'defects'
RTV_GAINS = {'a3': 2.0, 'a6': 0.0}


def rtv_golden():
    stem = 'rtv_gain_const'
    if not (RTV_DIR / 'goldens' / f'{stem}.invocation.json').exists():
        pytest.skip('rtv_gain_const has no goldens')
    return ctr.load_golden(dict(goldens=RTV_DIR / 'goldens', stem=stem)), \
        (RTV_DIR / f'{stem}.cir').read_bytes()


def set_columns(data, values):
    """A raw file with columns of its first plot set to constants."""
    marker = data.index(b'Binary:\n') + len(b'Binary:\n')
    plot = ctr.read_raw(data)[0]
    names, npts = plot['variables'], plot['num_points']
    nv = len(names)
    vals = list(struct.unpack(f'<{nv * npts}d', data[marker:marker + nv * npts * 8]))
    for name, v in values.items():
        col = names.index(name)
        for p in range(npts):
            vals[p * nv + col] = v
    return data[:marker] + struct.pack(f'<{nv * npts}d', *vals) + data[marker + nv * npts * 8:]


def rtv_neospice(g, gains=RTV_GAINS):
    """The neospice side of rtv_gain_const without the defect: the golden
    trace with every ANALOG output of a3 (gain 2) and a6 (gain 0) equal to
    in * gain (the input is constant, so the ramp value is the input), and
    the raw columns those outputs drive."""
    trace = [dict(r) for r in g['trace']]
    for i, r in enumerate(trace):
        if r['r'] == 'analog_call' and r['name'] in gains:
            trace[i] = dict(r, out=[eh.hexd(eh.dbl(r['ev_in'][0]) * gains[r['name']])])
    raw = set_columns(g['raw'], {'v(o2)': 2.0, 'v(o0)': 0.0, 'i(a3)': -0.002, 'i(a6)': 0.0})
    return as_neospice(g, trace, raw=raw)


def test_inp_evaluate_is_ngspice_number_reading():
    # mantissa times pow(10, exponent), as inpeval.c:200-201: 10u is not 1e-5.
    assert ctr.inp_evaluate('10u') == 10 * 1e-6 != 1e-5
    assert [ctr.inp_evaluate(t) for t in ('2', '1p', '1.5u', '-3.25k', '2meg', '5m', '1e-9')] == \
        [2.0, 1e-12, 15 * 1e-7, -325 * 10.0, 2 * 1e6, 5 * 1e-3, 1e-9]
    assert ctr.inp_evaluate('{x}') is None and ctr.inp_evaluate('abc') is None


def test_real_to_v_instances_from_the_deck():
    deck = textwrap.dedent('''\
        title
        * a9 x y rtvc
        a1 r o rtv1
        .model rtv1 real_to_v (gain=2.5
        + transition_time=10u)
        A2 R O2 RTVD ; comment
        .model rtvd real_to_v
        a3 [r] [o3] rtv1
        a4 r %vd (o4 0) rtv1
        .model rtvc real_to_v (gain=3)
        .model other real_gain (gain=7)
        a5 r o5 other
        ''').encode()
    assert ctr.real_to_v_instances(deck) == {
        'a1': dict(gain=2.5, transition_time=10 * 1e-6, node='r'),
        'a2': dict(gain=1.0, transition_time=1e-9, node='r')}


def test_replay_gives_every_ngspice_output_of_the_ramp_golden():
    """ngspice 47's ramp formula reproduces every ANALOG output of the
    real_to_v_ramp_gain_tran golden (input 1 -> 3, gain 2) bit for bit;
    neospice's formula does not."""
    stem = 'real_to_v_ramp_gain_tran'
    gdir = MS / 'models' / 'real' / 'goldens'
    if not (gdir / f'{stem}.trace.jsonl.gz').exists():
        pytest.skip('no golden')
    trace = eh.read_trace(gdir / f'{stem}.trace.jsonl.gz')
    inst = next(r['inst'] for r in trace if r['r'] == 'inst' and r['name'] == 'a3')
    tt = ctr.inp_evaluate('10u')
    ng = ctr.replay_real_to_v(trace, inst, 'r', 2.0, tt, ctr.rtv_ngspice)
    assert ng['ok'] and ng['calls'] > 800 and ng['differing'] > 800, ng
    assert not ctr.replay_real_to_v(trace, inst, 'r', 2.0, tt, ctr.rtv_neospice)['ok']


def test_real_to_v_gain_is_a_reference_defect():
    g, deck = rtv_golden()
    res = ctr.classify(g, rtv_neospice(g), deck=deck)
    assert (res['status'], res['reason']) == ('reference_defect', 'real_to_v_gain'), res
    ev = res['evidence']
    assert set(ev['instances']) == {'a3', 'a6'} and ev['differing_calls'] > 0
    assert all(i['ngspice']['ok'] and i['neospice']['ok'] for i in ev['instances'].values())
    # Without the deck the rule cannot run: the analog difference is a mismatch.
    assert ctr.classify(g, rtv_neospice(g))['status'] == 'mismatch'


def test_real_to_v_gain_rule_is_narrow():
    g, deck = rtv_golden()
    neo = rtv_neospice(g)
    # neospice's output one ULP off the predicted value.
    trace = [dict(r) for r in neo['trace']]
    k = [i for i, r in enumerate(trace) if r['r'] == 'analog_call' and r['name'] == 'a3'][-1]
    trace[k] = dict(trace[k], out=[eh.hexd(math.nextafter(2.0, 3.0))])
    res = ctr.classify(g, dict(neo, trace=trace), deck=deck)
    assert res['status'] == 'mismatch' and not res['real_to_v_gain']['ok']
    # An output of the gain-1 instance a5 differs.
    trace = [dict(r) for r in neo['trace']]
    k = [i for i, r in enumerate(trace) if r['r'] == 'analog_call' and r['name'] == 'a5'][-1]
    trace[k] = dict(trace[k], out=[eh.hexd(1.5)])
    res = ctr.classify(g, dict(neo, trace=trace), deck=deck)
    assert res['status'] == 'mismatch' and 'a5' in res['real_to_v_gain']['why']
    # A deck whose a3 has gain 1: its differing output is not explained.
    other = deck.replace(b'rtv2 real_to_v (gain=2', b'rtv2 real_to_v (gain=1')
    assert ctr.classify(g, neo, deck=other)['status'] == 'mismatch'
    # The outputs of a3 and a6 swapped: neither formula gives them.
    swapped = rtv_neospice(g, gains={'a3': 0.0, 'a6': 2.0})
    assert ctr.classify(g, swapped, deck=deck)['status'] == 'mismatch'
    # A differing analog input elsewhere (here the time of a call).
    trace = [dict(r) for r in neo['trace']]
    k = [i for i, r in enumerate(trace) if r['r'] == 'analog_call'][-1]
    trace[k] = dict(trace[k], time=eh.hexd(eh.dbl(trace[k]['time']) * 2))
    res = ctr.classify(g, dict(neo, trace=trace), deck=deck)
    assert res['status'] == 'mismatch' and 'records differ' in res['real_to_v_gain']['why']
    # Events that differ are never this defect.
    trace = [dict(r) for r in neo['trace']]
    k = [i for i, r in enumerate(trace) if r['r'] == 'node_eval' and r['name'] == 'd'][-1]
    trace[k] = dict(trace[k], val='0s' if trace[k]['val'] != '0s' else '1s')
    res = ctr.classify(g, as_neospice(g, trace, raw=neo['raw']), deck=deck)
    assert res['status'] == 'mismatch' and 'real_to_v_gain' not in res


def test_time_only_transient_plot_compares_the_times():
    plot = lambda times: dict(plotname='Transient Analysis', variables=['time'],
                              types=['time'], keys=['time'], vectors=[times])
    same = ctr.compare_analog([plot([0.0, 1e-9, 2e-9])], [plot([0.0, 1e-9, 2e-9])])
    assert same['ok'] and same['plots'][0]['points'] == 3
    moved = ctr.compare_analog([plot([0.0, 1e-9, 2e-9])], [plot([0.0, 1.5e-9, 2e-9])])
    assert not moved['ok'] and moved['plots'][0]['worst_signal'] == 'time'
