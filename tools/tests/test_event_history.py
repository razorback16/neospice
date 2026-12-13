"""tools/event_history.py: reconstruction of the event history from transient
traces, causes, accepted steps and their pairing (task 3.9).

The golden checks run over every transient golden: the 162 of the trace
extension baseline (150 `tran_reference`, the four `trace_smoke` `*_tran`
decks, the eight `models` coverage decks) and any other golden whose trace
runs a transient (the `d_osc_*` model goldens, the `tran/` fixtures)."""
import gzip
import json
import math
from pathlib import Path
import sys

import pytest

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import event_history as eh  # noqa: E402

ROOT = TOOLS.parent
MS = ROOT / 'tests' / 'circuits' / 'mixed_signal'
BASELINE = Path(__file__).resolve().parent / 'data' / 'trace_extension_baseline.json'


def _first_record(path):
    with gzip.open(path, 'rt') as fh:
        line = fh.readline()
    return json.loads(line) if line.strip() else None


def transient_goldens():
    """(key, trace path) of every golden whose trace has a tran analysis."""
    out = {}
    for key in json.loads(BASELINE.read_text()):
        group, stem = key.split('/', 1)
        out[key] = MS / group / 'goldens' / f'{stem}.trace.jsonl.gz'
    for path in sorted(MS.glob('*/goldens/*.trace.jsonl.gz')) + \
            sorted(MS.glob('*/*/goldens/*.trace.jsonl.gz')):
        key = f"{path.parent.parent.name}/{path.name[:-len('.trace.jsonl.gz')]}"
        if key in out:
            continue
        # A run that ends inside the analysis (cm_cexit) writes no history
        # record, so there is nothing to reconstruct.
        with gzip.open(path, 'rt') as fh:
            lines = fh.readlines()
        if any('"r":"analysis"' in line and '"name":"tran"' in line for line in lines) and \
                any(line.startswith('{"r":"history"') for line in lines):
            out[key] = path
    return sorted(out.items())


GOLDENS = transient_goldens()


def test_baseline_set_is_complete():
    keys = json.loads(BASELINE.read_text())
    assert len(keys) == 162
    assert all(dict(GOLDENS)[k].exists() for k in keys)


@pytest.mark.parametrize('key,path', GOLDENS, ids=[k for k, _ in GOLDENS])
def test_golden_reconstruction(key, path):
    """The reconstruction with each node's `save` as in the run equals the
    golden history record exactly; the queue replay ties every dequeued output
    and instance event to the post that queued it; every accepted entry has a
    resolved cause chain whose times add up bit for bit."""
    trace = eh.read_trace(path)
    an = eh.analyze(trace)
    assert eh.history_equal(eh.history_of(an), eh.history_record(trace)) == []
    for check in ('deq_output_unmatched', 'deq_output_value_differs', 'deq_inst_unmatched',
                  'splice_differs', 'node_eval_uncaused'):
        assert an.checks[check] == 0, check
    # Batch runs with -r keep save = false (plan D5): history = last entries.
    if not any(n['save'] for n in an.nodes):
        assert eh.history_equal(eh.reconstruct(trace, save=False), eh.history_record(trace)) == []
    c = eh.Causes(an)
    steps = {eh.bits(t) for t in an.steps}
    for name, ids in c.entries.items():
        for gid in ids:
            chain = c.chain(gid)
            root = chain[-1]
            assert root.get('root') in ('analog_step', 'analog_call', 'op', 'init'), (name, root)
            if root['root'] in eh.ANALOG_ROOTS:
                assert eh.bits(root['time']) in steps, (name, root)
            for a, b in zip(chain, chain[1:]):
                if a['kind'] == 'node_eval' and b['kind'] == 'post_output':
                    assert eh.same(a['time'], b['time'])
                    assert eh.same(b['time'], b['posted'] + b['delay'])
                if a['kind'] in ('post_output', 'post_inst') and 'time' in b:
                    assert eh.same(a['posted'], b['time'])
                if a['kind'] == 'inst_call' and b['kind'] in ('node_eval', 'post_inst'):
                    assert eh.same(a['time'], b['time'])


def test_accepted_steps_are_the_raw_points():
    """Every accepted step is a raw point of the transient reference set (no
    tstart there): the counts of `index.json`."""
    index = json.loads((MS / 'tran_reference' / 'index.json').read_text())
    for entry in index[:10]:
        trace = MS / 'tran_reference' / 'goldens' / f"{entry['id']}.trace.jsonl.gz"
        steps = eh.accepted_steps(trace)
        assert len(steps) == entry['raw_points'] == entry['accepted'] + 1
        assert steps[0] == 0.0 and all(a < b for a, b in zip(steps, steps[1:]))
        assert eh.analyze(trace).steps == steps


def test_hex_spelling_matches_the_trace():
    trace = eh.read_trace(MS / 'trace_smoke' / 'goldens' / 'xspice_inv_tran.trace.jsonl.gz')
    seen = 0
    for r in trace:
        for key in ('time', 'delta', 'new_time', 'posted', 'delay'):
            if isinstance(r.get(key), str) and r[key].startswith(('0x', '-0x')):
                assert eh.hexd(eh.dbl(r[key])) == r[key]
                seen += 1
    assert seen > 1000
    assert eh.hexd(0.0) == '0x0p+0' and eh.hexd(1.0) == '0x1p+0' and eh.hexd(-0.5) == '-0x1p-1'
    assert eh.hexd(5e-324) == '0x0.0000000000001p-1022'


# ------------------------------------------------------------ synthetic traces

class T:
    """A minimal trace in the patch's schema: one digital node `n` driven by
    output 0 of `g` (an inverter fed by node `a`, output 1 of hybrid `h`)."""

    def __init__(self, uic=False, save=False):
        mode = 0x10000 if uic else 0
        self.recs = [
            dict(r='analysis', name='tran', num_insts=2, num_nodes=2),
            dict(r='node', node=0, name='a', type='d', num_outputs=1, save=save),
            dict(r='node', node=1, name='n', type='d', num_outputs=1, save=save),
            dict(r='output', out=0, node=1, inst_name='g'),
            dict(r='output', out=1, node=0, inst_name='h'),
            dict(r='op_begin', firstmode=0x220 | mode),
            dict(r='iter_begin', anal='DC', evt_step='0x0p+0'),
            dict(r='iter_pass', **{'pass': 0}),
            self.call('h', 0.0, anal='DC', init=True),
            dict(r='dc_output', out=1, node=0, val='0s', changed=True, inst='h'),
            self.call('g', 0.0, anal='DC', init=True),
            dict(r='dc_output', out=0, node=1, val='1s', changed=True, inst='g'),
            dict(r='iter_pass', **{'pass': 1}),
            dict(r='node_eval', node=0, name='a', val='0s', changed=True),
            dict(r='node_eval', node=1, name='n', val='1s', changed=True),
            self.call('g', 0.0, anal='DC'),
            dict(r='iter_end', passes=2),
            dict(r='op_alter', exit='nochange'),
            dict(r='accept', time='0x0p+0'),
        ]
        self.mode = 0x2001 | mode

    @staticmethod
    def call(name, t, anal='TRAN', init=False, step_pending=False):
        return dict(r='inst_call', name=name, call='EVENT', init=init, step_pending=step_pending,
                    anal=anal, time=eh.hexd(t))

    def step(self, t, outcome='accept'):
        self.recs.append(dict(r='tran_step', outcome=outcome, new_time=eh.hexd(t),
                              mode=self.mode))
        if outcome in ('first', 'accept'):
            self.recs.append(dict(r='accept', time=eh.hexd(t)))

    def edge(self, t_step, val_a, val_n, delay_a=1.0, delay_n=0.5):
        """At the analog step t_step, h posts `a` (delay_a later); g then
        follows on `n` delay_n after that."""
        ta = t_step + delay_a
        tn = ta + delay_n
        self.recs += [
            self.call('h', t_step, step_pending=True),
            dict(r='post_output', out=1, node=0, posted=eh.hexd(t_step), time=eh.hexd(ta),
                 delay=eh.hexd(delay_a), src='output', val=val_a, splice=False, inst='h'),
        ]
        self.step(t_step)
        for t, out, node, name, val, poster in ((ta, 1, 0, 'a', val_a, None),
                                                (tn, 0, 1, 'n', val_n, 'g')):
            self.recs += [
                dict(r='dequeue', time=eh.hexd(t)),
                dict(r='deq_output', out=out, node=node, val=val, changed=True),
                dict(r='iter_begin', anal='TRAN', evt_step=eh.hexd(t)),
                dict(r='iter_pass', **{'pass': 0}),
                dict(r='node_eval', node=node, name=name, val=val, changed=True),
            ]
            if name == 'a':
                self.recs += [
                    self.call('g', t),
                    dict(r='post_output', out=0, node=1, posted=eh.hexd(t), time=eh.hexd(tn),
                         delay=eh.hexd(delay_n), src='output', val=val_n, splice=False,
                         inst='g'),
                ]
            self.recs.append(dict(r='iter_end', passes=1))
            self.step(t)
        return ta, tn

    def history(self):
        self.recs.append(dict(r='history', analysis='tran', rc=0, nodes=[]))
        return self.recs


def entries(rec, name):
    node = next(n for n in rec['nodes'] if n['name'] == name)
    return [(eh.dbl(e['step']), e['val']) for e in node['entries']]


def test_retention_save_false_keeps_the_last_entry():
    t = T()
    t.step(0.25, 'first')
    t.edge(1.0, '1s', '0s')
    t.edge(4.0, '0s', '1s')
    rec = eh.reconstruct(t.history(), save=False)
    assert entries(rec, 'a') == [(5.0, '0s')]
    assert entries(rec, 'n') == [(5.5, '1s')]


def test_retention_save_true_keeps_everything_with_the_op_entry():
    t = T()
    t.step(0.25, 'first')
    t.edge(1.0, '1s', '0s')
    t.edge(4.0, '0s', '1s')
    rec = eh.reconstruct(t.history(), save=True)
    assert entries(rec, 'a') == [(0.0, '0s'), (2.0, '1s'), (5.0, '0s')]
    assert entries(rec, 'n') == [(0.0, '1s'), (2.5, '0s'), (5.5, '1s')]
    assert rec['order'] == [('a', '0x0p+0', '0s'), ('n', '0x0p+0', '1s'),
                            ('a', '0x1p+1', '1s'), ('n', '0x1.4p+1', '0s'),
                            ('a', '0x1.4p+2', '0s'), ('n', '0x1.6p+2', '1s')]
    # The trace's own node records give the same when they say save = true.
    t2 = T(save=True)
    t2.step(0.25, 'first')
    t2.edge(1.0, '1s', '0s')
    t2.edge(4.0, '0s', '1s')
    assert eh.history_equal(eh.reconstruct(t2.history(), save=None), rec) == []


def test_retention_tstart_trims_until_init_time():
    """evt/evtaccept.c:213-216: before CKTinitTime only the last entry stays."""
    t = T()
    t.step(0.25, 'first')
    t.edge(1.0, '1s', '0s')
    t.edge(4.0, '0s', '1s')
    rec = eh.reconstruct(t.history(), save=True, init_time=3.0)
    assert entries(rec, 'a') == [(2.0, '1s'), (5.0, '0s')]
    assert entries(rec, 'n') == [(2.5, '0s'), (5.5, '1s')]


def test_retention_uic_trims_at_time_zero():
    """(CKTtime > 0 || !UIC): with UIC the accept at time 0 keeps one entry."""
    t = T(uic=True)
    t.recs += [dict(r='dequeue', time='0x0p+0'),
               dict(r='iter_begin', anal='TRAN', evt_step='0x0p+0'),
               dict(r='iter_pass', **{'pass': 0}),
               dict(r='node_eval', node=0, name='a', val='Us', changed=True),
               dict(r='iter_end', passes=1),
               dict(r='accept', time='0x0p+0')]
    t.step(0.25, 'first')
    t.edge(1.0, '1s', '0s')
    an = eh.analyze(t.history(), save=True)
    assert an.uic
    assert [(e.step, e.val) for e in an.retained[0]] == [(0.0, 'Us'), (2.0, '1s')]
    an = eh.analyze(t.recs, save=True, uic=False)
    assert [(e.step, e.val) for e in an.retained[0]] == [(0.0, '0s'), (0.0, 'Us'), (2.0, '1s')]


def test_backup_cuts_entries_after_the_backup_time():
    """evt/evtbackup.c:162-182 and the output queue backup: an event posted by
    a rejected step disappears with its node entry; the re-posted one stays."""
    t = T()
    t.step(0.25, 'first')
    t.recs += [
        T.call('h', 1.0, step_pending=True),
        dict(r='post_output', out=1, node=0, posted='0x1p+0', time='0x1.8p+0',
             delay='0x1p-1', src='output', val='1s', splice=False, inst='h'),
        dict(r='tran_step', outcome='trunc_reject', new_time='0x1p-2', mode=t.mode),
        dict(r='backup', time='0x1p-1'),
        T.call('h', 0.75, step_pending=True),
        dict(r='post_output', out=1, node=0, posted='0x1.8p-1', time='0x1.4p+0',
             delay='0x1p-1', src='output', val='1s', splice=False, inst='h'),
    ]
    t.step(0.75)
    t.recs += [dict(r='dequeue', time='0x1.4p+0'),
               dict(r='deq_output', out=1, node=0, val='1s', changed=True),
               dict(r='iter_begin', anal='TRAN', evt_step='0x1.4p+0'),
               dict(r='iter_pass', **{'pass': 0}),
               dict(r='node_eval', node=0, name='a', val='1s', changed=True),
               dict(r='iter_end', passes=1),
               dict(r='backup', time='0x1.2p+0'),            # rejected: entry at 1.25 goes
               dict(r='dequeue', time='0x1.4p+0'),
               dict(r='deq_output', out=1, node=0, val='1s', changed=True),
               dict(r='iter_begin', anal='TRAN', evt_step='0x1.4p+0'),
               dict(r='iter_pass', **{'pass': 0}),
               dict(r='node_eval', node=0, name='a', val='1s', changed=True),
               dict(r='iter_end', passes=1)]
    t.step(1.25)
    an = eh.analyze(t.history(), save=True)
    assert [(e.step, e.val) for e in an.full[0]] == [(0.0, '0s'), (1.25, '1s')]
    assert an.checks['deq_output_unmatched'] == 0
    c = eh.Causes(an)
    root = c.root_of(c.entries['a'][1])
    assert root['root'] == 'analog_step' and root['time'] == 0.75
    assert an.steps == [0.0, 0.25, 0.75, 1.25]


def test_causes_of_the_synthetic_chain():
    t = T()
    t.step(0.25, 'first')
    t.edge(1.0, '1s', '0s', delay_a=1.0, delay_n=0.5)
    c = eh.causes(t.history())
    chain = c.chain(c.entries['n'][1])
    assert [x['kind'] for x in chain] == ['node_eval', 'post_output', 'inst_call', 'node_eval',
                                         'post_output', 'inst_call']
    assert chain[1]['delay'] == 0.5 and chain[4]['delay'] == 1.0
    assert chain[-1]['root'] == 'analog_step' and chain[-1]['time'] == 1.0
    assert c.root_of(c.entries['n'][0])['root'] == 'op'
    assert {c.graph[g]['root'] for g in c.roots(c.entries['n'][1])} == {'analog_step'}


def test_op_save_initial_value_for_an_undriven_node():
    """A node no OP evaluation reached keeps the type's initial value
    (idn/idndig.c:69-77, `0u`)."""
    recs = [dict(r='analysis', name='tran'),
            dict(r='node', node=0, name='u', type='d', num_outputs=1, save=False),
            dict(r='op_begin', firstmode=0x220), dict(r='op_alter', exit='nochange'),
            dict(r='accept', time='0x0p+0'),
            dict(r='history', analysis='tran', rc=0, nodes=[])]
    assert entries(eh.reconstruct(recs, save=False), 'u') == [(0.0, '0u')]


def test_op_save_takes_a_dc_output_of_the_last_hybrid_call():
    """With `noopalter`, EVTop returns after EVTcall_hybrids with no further
    EVTiter (evt/evtop.c:157-165); the hybrid's DC output was processed at once
    into rhsold (evt/evtload.c:605-652), so EVTop_save sees it although no node
    evaluation followed."""
    t = T()
    del t.recs[-2:]                                   # op_alter, accept
    t.recs += [T.call('h', 0.0, anal='DC', step_pending=True),
               dict(r='dc_output', out=1, node=0, val='1s', changed=True, inst='h'),
               dict(r='op_alter', exit='noopalter'),
               dict(r='accept', time='0x0p+0')]
    rec = eh.reconstruct(t.history(), save=True)
    assert entries(rec, 'a') == [(0.0, '1s')]
    assert entries(rec, 'n') == [(0.0, '1s')]
    # An unchanged DC output leaves rhsold alone.
    t = T()
    del t.recs[-2:]
    t.recs += [T.call('h', 0.0, anal='DC', step_pending=True),
               dict(r='dc_output', out=1, node=0, val='0s', changed=False, inst='h'),
               dict(r='op_alter', exit='noopalter'),
               dict(r='accept', time='0x0p+0')]
    assert entries(eh.reconstruct(t.history(), save=True), 'a') == [(0.0, '0s')]


def bus_trace():
    """A node `b` with two outputs: output 0 of `x` (subindex 0) never posts a
    DC output, though its code model wrote `Uz` into rhs (node_eval drv shows
    rhs); output 1 of `y` (subindex 1) does."""
    return [
        dict(r='analysis', name='tran'),
        dict(r='node', node=0, name='b', type='d', num_outputs=2, save=False),
        dict(r='output', out=0, node=0, subindex=0, inst_name='x'),
        dict(r='output', out=1, node=0, subindex=1, inst_name='y'),
        dict(r='op_begin', firstmode=0x220),
        dict(r='iter_begin', anal='DC', evt_step='0x0p+0'),
        dict(r='iter_pass', **{'pass': 0}),
        T.call('x', 0.0, anal='DC', init=True),
        T.call('y', 0.0, anal='DC', init=True),
        dict(r='dc_output', out=1, node=0, val='0z', changed=True, inst='y'),
        dict(r='iter_pass', **{'pass': 1}),
        dict(r='node_eval', node=0, name='b', val='Uz', changed=True, drv=['Uz', '0z']),
        T.call('y', 0.0, anal='DC'),
        dict(r='dc_output', out=1, node=0, val='0s', changed=True, inst='y'),
        dict(r='iter_pass', **{'pass': 2}),
        dict(r='node_eval', node=0, name='b', val='0s', changed=True, drv=['Uz', '0s']),
        dict(r='iter_end', passes=3),
        dict(r='op_alter', exit='nochange'),
        dict(r='accept', time='0x0p+0'),
    ]


def test_op_save_drivers_are_rhsold():
    """The head's per-driver values are rhsold's output_value, which in DC only
    a processed output changes (evt/evtload.c:614-628); the node evaluation
    resolves rhs (evt/evtiter.c:185-198) and EVTop_save copies rhsold
    (evt/evtop.c:228-276, evt/evtnode_copy.c:141-149)."""
    recs = bus_trace() + [dict(r='history', analysis='tran', rc=0, nodes=[])]
    node = eh.reconstruct(recs, save=True)['nodes'][0]
    assert node['entries'] == [dict(step='0x0p+0', op=False, val='0s', drv=['0u', '0s'])]


def test_tran_entry_drivers_are_rhsold():
    """In TRAN a dequeued output that differs from rhsold is copied to rhs and
    rhsold (evt/evtdeque.c:323-349); the entry copies rhsold
    (evt/evtiter.c:227-240), so a driver rhs holds from the OP but never
    dequeued keeps rhsold's value; a backup restores both from the tail
    (evt/evtbackup.c:186-192)."""
    recs = bus_trace() + [
        dict(r='tran_step', outcome='first', new_time='0x1p+0', mode=0x2001),
        dict(r='accept', time='0x1p+0'),
        dict(r='dequeue', time='0x1p+1'),
        dict(r='deq_output', out=1, node=0, val='1s', changed=True),
        dict(r='iter_begin', anal='TRAN', evt_step='0x1p+1'),
        dict(r='iter_pass', **{'pass': 0}),
        dict(r='node_eval', node=0, name='b', val='Us', changed=True, drv=['Uz', '1s']),
        dict(r='iter_end', passes=1),
        dict(r='backup', time='0x1.8p+0'),
        dict(r='dequeue', time='0x1p+1'),
        dict(r='deq_output', out=0, node=0, val='1z', changed=True),
        dict(r='iter_begin', anal='TRAN', evt_step='0x1p+1'),
        dict(r='iter_pass', **{'pass': 0}),
        dict(r='node_eval', node=0, name='b', val='0s', changed=False, drv=['1z', '0s']),
        dict(r='iter_end', passes=1),
        dict(r='tran_step', outcome='accept', new_time='0x1p+1', mode=0x2001),
        dict(r='accept', time='0x1p+1'),
        dict(r='history', analysis='tran', rc=0, nodes=[]),
    ]
    an = eh.analyze(recs, save=True)
    assert [(e.step, e.val, e.drv) for e in an.full[0]] == [
        (0.0, '0s', ['0u', '0s']), (2.0, '0s', ['1z', '0s'])]
    # Before the backup the TRAN entry had rhsold's ['0u', '1s'].
    an = eh.analyze(recs[:-10] + [dict(r='history', analysis='tran', rc=0, nodes=[])], save=True)
    assert [(e.step, e.val, e.drv) for e in an.full[0]] == [
        (0.0, '0s', ['0u', '0s']), (2.0, 'Us', ['0u', '1s'])]


def test_op_entries_of_the_noopalter_and_bus_goldens():
    """The first entries ngspice 47 keeps for the golden decks of the two
    rules above (neospice's traces of these decks equal the goldens)."""
    def head(stem, name):
        an = eh.analyze(MS / stem, save=True)
        e = an.full[an.node_names.index(name)][0]
        return (e.step, e.op, e.val, e.drv)

    assert head('trace_smoke/goldens/xspice_noopalter_tran.trace.jsonl.gz', 'dclk') == \
        (0.0, False, '0s', None)
    assert head('tran/goldens/bidi_tran.trace.jsonl.gz', 'dbus') == \
        (0.0, False, '0s', ['0u', '0s'])
    assert head('tran/goldens/noopalter_delays.trace.jsonl.gz', 'din') == \
        (0.0, False, '0s', None)


# ----------------------------------------------------------------- pairing

def test_pairwise_identical():
    a = [0.0, 1e-9, 2e-9]
    pw = eh.pairwise(a, list(a))
    assert pw['identical'] and pw['first_differing_index'] is None
    assert pw['pairs'] == [(0, 0), (1, 1), (2, 2)] and not pw['differing']


def test_pairwise_one_ulp():
    a = [0.0, 1e-9, 2e-9, 3e-9]
    b = list(a)
    b[2] = math.nextafter(2e-9, 1.0)
    pw = eh.pairwise(a, b)
    assert pw['first_differing_index'] == 2
    assert pw['pairs'] == [(0, 0), (1, 1), (2, 2), (3, 3)]
    assert pw['differing'][0]['ulp'] == 1 and pw['max_ulp'] == 1
    assert pw['map_ab'][eh.bits(2e-9)] == b[2]


def test_pairwise_extra_step():
    a = [0.0, 1.0, 2.0, 3.0]
    b = [0.0, 1.0, 1.5, 2.0000001, 3.0]
    pw = eh.pairwise(a, b)
    assert (2, 3) in pw['pairs'] and pw['only_b'] == [eh.hexd(1.5)] and not pw['only_a']
    assert pw['first_differing_index'] == 2
    rep = eh.pairwise_report(pw)
    assert rep['only_neospice_count'] == 1 and rep['paired_differing'] == 1


def test_ulp_distance():
    x = 1e-9
    y = float.fromhex(eh.hexd(x))
    assert eh.ulp_distance(x, y) == 0
    assert eh.ulp_distance(x, math.nextafter(x, 1.0)) == 1
    assert eh.ulp_distance(-0.0, 0.0) == 0
    assert eh.ulp_distance(math.nextafter(0.0, -1.0), math.nextafter(0.0, 1.0)) == 2


def test_initial_values_are_the_trace_spelling_of_a_fresh_node():
    """A fresh node is ZERO/UNDETERMINED (idn/idndig.c:69-77), real 0.0 and int 0
    (icm/xtraevt/{real,int}/udnfunc.c initialize), spelled as tr_value_raw writes
    them: a hex double string for real, a JSON number for int."""
    assert eh.initial_value('d') == '0u'
    assert eh.initial_value('real') == '0x0p+0' and eh.dbl(eh.initial_value('real')) == 0.0
    assert eh.initial_value('int') == 0 and isinstance(eh.initial_value('int'), int)
    path = MS / 'models' / 'real' / 'goldens' / 'real_gain_tran.trace.jsonl.gz'
    trace = eh.read_trace(path)
    types = {r['name']: r['type'] for r in trace if r['r'] == 'node'}
    assert types['r1'] == 'real'
    # the golden's first DC output of the real node is the initial value, unchanged
    first = next(r for r in trace if r['r'] == 'dc_output' and r['node'] == 1)
    assert first['val'] == eh.initial_value('real') and not first['changed']
    assert eh.history_equal(eh.reconstruct(trace, save=False), eh.history_record(trace)) == []
