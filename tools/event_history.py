#!/usr/bin/env python3
"""Event history, causes and accepted steps of a transient event trace (task 3.9).

Reads the JSONL event trace that the patched ngspice 47 CLI writes
(scripts/ngspice47-evt-trace.patch) and that neospice writes with
`--event-trace` in the same schema (plan decision D8), and rebuilds from the
`tran` part of it:

* `reconstruct(trace, save)`: the accepted event history of every node, as
  ngspice 47 keeps it in its node data (include/ngspice/evt.h, Evt_Node_t
  lists), and the global order of the accepted evaluations;
* `causes(trace)`: for every accepted node entry, its causal chain through the
  posted output event, the code-model call that posted it and that call's
  trigger, down to a root;
* `accepted_steps(trace)` and `pairwise(a, b)`: the accepted analog time points
  of a run and their pairing between two runs.

For the `.dc`, AC and noise analyses (phase 6, tools/compare_analysis_reference.py)
it also cuts a trace into its analyses (`sections`) and reads from them the
`.dc` sweep points (`dc_points`), the `.dc` node data with the sweep point
that saved each entry (`dc_replay`), the truncated hybrid calls
(`truncated_hybrids`) and the per-frequency MIFload calls
(`frequency_blocks`).

ngspice 47 citations are relative to `third_party/ngspice47-reference/source/src`;
`evt/` is `xspice/evt/`.

Node data (what `reconstruct` replays)
--------------------------------------
* Operating point: `DCtran` calls `EVTop_save(ckt, MIF_FALSE, 0.0)` right after
  `EVTop` (spicelib/analysis/dctran.c:224-233). For each node an empty list gets
  `rhsold` (op = false, step = 0); a non-empty list gets it appended only when it
  differs from the last entry in its resolved value only (evt/evtop.c:211-278,
  294-319). No record marks the save; it is applied before the first record of
  the run that touches node data (`accept`, `backup`, a TRAN `iter_begin`) or at
  the end, which is equivalent because nothing in between changes node data.
* `rhsold` (what the OP save and every transient entry copy) is replayed from
  the records that change it, starting from the type's initial value (digital
  `0u`: idn/idndig.c:69-77; evt/evtsetup.c:400-411):
  - a DC output processed at once (`dc_output`, changed) copies the value into
    `rhsold`: the node value for a node with one output, the output's driver
    slot (`output_value[subindex]`) otherwise (evt/evtload.c:605-652). This
    includes the outputs of the hybrid calls after which `noopalter` makes
    EVTop return with no further EVTiter (evt/evtop.c:157-165);
  - a dequeued output that differs (`deq_output`, changed) does the same in
    TRAN (evt/evtdeque.c:323-349);
  - a node evaluation (`node_eval`) gives the resolved node value (`val`, the
    trace prints `rhsold`); its `drv` is `rhs`'s per-driver values, which
    differ from `rhsold`'s for a driver whose code model wrote `rhs` in DC
    without posting an output (evt/evtsetup.c:608-626 points DC outputs at
    `rhs`), so `drv` is not taken from it (evt/evtiter.c:185-198);
  - a backup copies the tail entry back into `rhs` and `rhsold`
    (evt/evtbackup.c:186-192).
* Transient: in `EVTiter` every evaluated node, changed or not, appends a copy
  of `rhsold` with `step = evt_step` when `anal_type == MIF_TRAN`
  (evt/evtiter.c:227-240). The copy takes `rhsold`'s `op` flag
  (evt/evtnode_copy.c:141-143), which only a backup changes. `iter_begin`
  (anal `TRAN`) gives `evt_step`.
* `backup(t)`: for every node modified since the last accept, the list is cut
  at the first entry after `last_step` whose step is `> t`; a node with nothing
  after `last_step` leaves the modified list (evt/evtbackup.c:128-200).
* `accept(t)`: for every modified node, with `save` and `t >= CKTinitTime` and
  `(t > 0 || !UIC)` the whole list is kept (`last_step = tail`); otherwise only
  its last entry (evt/evtaccept.c:159-235). The ngspice 47 batch run with `-r`
  has `save = false` on every node (plan decision D5), so its `history` record
  holds the last entry per node; neospice keeps `save = true`.

Queues (what `causes` replays)
------------------------------
The output and instance queues are replayed to tie each dequeued output to the
`post_output` that queued it: insertion with splicing and `removed` marks
(evt/evtqueue.c:76-143, 165-237; an instance post with an equal time is a
`duplicate` and is not queued), dequeue of the event at `current`
(evt/evtdeque.c:118-158, 218-250), stale removal and `last_step = current` at
accept (evt/evtaccept.c:89-157), and the cut of events posted after the backup
time, un-removal and `current` reset at backup (evt/evtbackup.c:387-512,
527-660).

Causal roots
------------
* `analog_step`: a hybrid's STEP_PENDING call (`EVTcall_hybrids` after an
  analog step, evt/evtcall_hybrids.c:60-85); its time is the analog time point.
  Marked `temp_bkpt` when a `temp_bkpt` record set a breakpoint at exactly that
  time (xspice/cm/cm.c:419-447).
* `analog_call`: an output or instance event posted from an ANALOG call (the
  `adc_bridge` and other models that queue an EVENT call from their analog
  code, `post_inst` with call `ANALOG`); its time is the analog time point.
* `op`: a call or post of the transient operating point (anal DC).
* `init`: an initialization call (`init` true), a digital-only origin.
* `unresolved`: no trigger found in the trace; never explains a difference.

A TRAN EVENT call is triggered by the nodes that changed earlier in the same
`EVTiter` pass and feed the instance, and in pass 0 by its own dequeued
instance event (evt/evtiter.c:146-258, evt/evtdeque.c:218-250). The trace does
not list a node's instances, so the fan-out is learned from the trace: a node
feeds an instance only if the instance is called in every pass in which the
node changed. The learned set contains the true fan-out, so the true trigger
is always among the parents; the first parent is the primary one, and
`chain()` follows primary parents.

Usage:
  tools/event_history.py TRACE [--save] [--validate] [--causes NODE] [--steps]
"""
import argparse
from bisect import bisect_left
from collections import defaultdict
import gzip
import json
import math
from pathlib import Path
import struct
import sys

MODEUIC = 0x10000  # include/ngspice/cktdefs.h:199
TYPE_INITIAL = {'d': '0u'}  # idn/idndig.c:69-77 (ZERO, UNDETERMINED)
ANALOG_ROOTS = ('analog_step', 'analog_call')


# ------------------------------------------------------------------ reading

def read_trace(path):
    """Records of a JSONL trace (gzip or plain), in file order."""
    path = Path(path)
    with open(path, 'rb') as fh:
        magic = fh.read(2)
    opener = gzip.open if magic == b'\x1f\x8b' else open
    out = []
    with opener(path, 'rt') as fh:
        for line in fh:
            line = line.strip()
            if line:
                out.append(json.loads(line))
    return out


def as_trace(trace):
    return read_trace(trace) if isinstance(trace, (str, Path)) else trace


def dbl(v):
    """A trace double (C99 `%a` text) as a float."""
    if isinstance(v, str):
        return float.fromhex(v)
    return float(v)


def bits(x):
    """The IEEE-754 bit pattern of a double, for bit-exact comparison."""
    return struct.unpack('<q', struct.pack('<d', x))[0]


def same(a, b):
    return bits(a) == bits(b)


def hexd(x):
    """C99 `%a` spelling of a double, as the trace writes it."""
    if x == 0.0:
        return '-0x0p+0' if math.copysign(1.0, x) < 0 else '0x0p+0'
    if not math.isfinite(x):
        return repr(x)
    m, e = math.frexp(abs(x))           # x = m * 2**e, 0.5 <= m < 1
    mant = int(m * (1 << 53))            # 53 bits, leading 1 at bit 52
    e -= 1
    if e < -1022:                        # subnormal: %a prints 0x0.xxxp-1022
        mant >>= (-1022 - e)
        digits = f'{mant & ((1 << 52) - 1):013x}'.rstrip('0')
        s = '0x0' + ('.' + digits if digits else '') + 'p-1022'
    else:
        digits = f'{mant & ((1 << 52) - 1):013x}'.rstrip('0')
        s = '0x1' + ('.' + digits if digits else '') + f'p{e:+d}'
    return ('-' if x < 0 else '') + s


def ordered(x):
    """Monotone integer image of a double (for ULP distances)."""
    b = bits(x)
    return b if b >= 0 else -(b & 0x7fffffffffffffff)


def ulp_distance(a, b):
    return abs(ordered(a) - ordered(b))


def tran_section(trace, analysis='tran'):
    """(first, last) record positions of the named analysis: from its
    `analysis` record up to the next `analysis` record or the end."""
    start = None
    for i, r in enumerate(trace):
        if r['r'] == 'analysis':
            if start is not None:
                return start, i
            if r.get('name') == analysis:
                start = i
    if start is None:
        raise ValueError(f'trace has no {analysis!r} analysis record')
    return start, len(trace)


def history_record(trace, analysis='tran'):
    """The trace's `history` record of the analysis, or None."""
    for r in as_trace(trace):
        if r['r'] == 'history' and r.get('analysis') == analysis:
            return r
    return None


def read_history_records(path):
    """Every `history` record (or EventResult JSON object) of a JSONL file."""
    out = []
    for r in read_trace(path):
        if r.get('r', 'history') == 'history' and 'nodes' in r:
            out.append(r)
    return out


# --------------------------------------------------------------- node data

class Entry:
    """One Evt_Node_t: step, op flag, value, per-driver values, and the trace
    position of the evaluation that made it (-1 for the OP save)."""
    __slots__ = ('step', 'op', 'val', 'drv', 'seq', 'cause')

    def __init__(self, step, op, val, drv, seq, cause=None):
        self.step, self.op, self.val, self.drv, self.seq, self.cause = step, op, val, drv, seq, cause

    def key(self):
        return (bits(self.step), self.op, self.val, tuple(self.drv) if self.drv else None)

    def as_record(self):
        rec = dict(step=hexd(self.step), op=self.op, val=self.val)
        if self.drv is not None:
            rec['drv'] = list(self.drv)
        return rec


class NodeList:
    """An event node's value list with its `last_step` (index of the entry the
    last accept left as the backup floor)."""
    __slots__ = ('entries', 'last')

    def __init__(self):
        self.entries, self.last = [], 0

    def backup(self, t):
        """evt/evtbackup.c:162-182: cut at the first entry after last_step
        whose step is > t."""
        i = self.last
        while i + 1 < len(self.entries) and not (self.entries[i + 1].step > t):
            i += 1
        del self.entries[i + 1:]

    def accept(self, keep_all):
        """evt/evtaccept.c:213-232."""
        if keep_all:
            self.last = len(self.entries) - 1
        else:
            del self.entries[:-1]
            self.last = 0


class _Event:
    __slots__ = ('posted', 'time', 'val', 'removed', 'removed_time', 'cause')

    def __init__(self, posted, time, val, cause):
        self.posted, self.time, self.val, self.cause = posted, time, val, cause
        self.removed, self.removed_time = False, 0.0


class _Queue:
    """One output's or one instance's event list (Evt_Output_Queue_t /
    Evt_Inst_Queue_t restricted to one index)."""
    __slots__ = ('events', 'cur', 'last', 'modified')

    def __init__(self):
        self.events, self.cur, self.last, self.modified = [], 0, 0, False

    def post_output(self, ev):
        """evt/evtqueue.c:100-143: splice before the first event at or after
        `current` with event_time >= the new time, marking later ones removed."""
        i = self.cur
        while i < len(self.events) and not (ev.time <= self.events[i].time):
            i += 1
        splice = i < len(self.events)
        self.events.insert(i, ev)
        for later in self.events[i + 1:]:
            if not later.removed:
                later.removed, later.removed_time = True, ev.posted
        self.modified = True
        return splice

    def post_inst(self, ev):
        """evt/evtqueue.c:190-237 (the caller has seen status `queued`)."""
        i = self.cur
        while i < len(self.events) and not (ev.time < self.events[i].time):
            i += 1
        self.events.insert(i, ev)
        self.modified = True

    def dequeue(self, time, skip_removed):
        """The event at `current` when its time is `time` (evt/evtdeque.c:
        133-158, 229-250); `current` moves past it (outputs also skip removed
        events)."""
        if self.cur >= len(self.events) or self.events[self.cur].time != time:
            return None
        ev = self.events[self.cur]
        self.cur += 1
        if skip_removed:
            while self.cur < len(self.events) and self.events[self.cur].removed:
                self.cur += 1
        self.modified = True
        return ev

    def accept(self, time):
        """evt/evtaccept.c:96-115, 120-153: drop stale head events, then
        last_step = current."""
        if not self.modified:
            return
        m = 0
        while m < len(self.events):
            if self.events[m].time >= time or m + 1 == self.cur:
                break
            m += 1
        if m:
            del self.events[:m]
            self.cur -= m
        if not self.events:
            self.cur = 0
        self.last = self.cur
        self.modified = False

    def backup(self, t, last_time, outputs):
        """evt/evtbackup.c:415-446 (instances), 553-592 (outputs), and the
        modified-list update (evt/evtbackup.c:478-510, 630-660)."""
        if not self.modified:
            return
        kept = self.events[:self.last]
        for ev in self.events[self.last:]:
            if ev.posted > t:
                continue
            if outputs and ev.removed and ev.removed_time > t:
                ev.removed = False
            kept.append(ev)
        self.events = kept
        i = self.last
        while i < len(self.events) and not (self.events[i].time > t):
            i += 1
        self.cur = i
        j = self.last
        if self.cur == self.last:
            while j < len(self.events) and not (self.events[j].posted > last_time):
                j += 1
        if j >= len(self.events):
            self.modified = False


# --------------------------------------------------------------- analysis

class Analysis:
    """Everything this module derives from the `tran` part of one trace.

    nodes      node header records (node index order)
    retained   per node, the list ngspice keeps with the given `save`
    full       per node, every accepted evaluation (no retention trimming)
    order      every accepted evaluation in trace order: (seq, node, Entry)
    graph      cause graph: id -> dict (see module docstring)
    steps      accepted analog time points
    rc         the trace's history rc (None without a history record)
    checks     self-consistency counts of the queue replay
    """


def _learn_fanout(recs):
    """node index -> set of instance names that may read the node: the
    instances called in every EVTiter pass in which the node changed."""
    fanout = {}
    changed, called = [], set()

    def close():
        for n in changed:
            fanout[n] = set(called) if n not in fanout else fanout[n] & called

    for r in recs:
        k = r['r']
        if k in ('iter_pass', 'iter_end'):
            close()
            changed, called = [], set()
        elif k == 'node_eval':
            if r['changed']:
                changed.append(r['node'])
        elif k == 'inst_call':
            if not r['step_pending']:
                called.add(r['name'])
    close()
    return fanout


def _tran_params(recs, init_time, uic):
    if uic is None:
        uic = False
        for r in recs:
            if r['r'] == 'op_begin':
                uic = bool(r['firstmode'] & MODEUIC)
                break
            if r['r'] in ('tran_step', 'tran_plan') and 'mode' in r:
                uic = bool(r['mode'] & MODEUIC)
                break
    return float(init_time or 0.0), uic


def analyze(trace, save=None, init_time=0.0, uic=None, analysis='tran'):
    """Replay the node data, queues and causes of the `tran` part of a trace.

    `save` is every node's Evt_Node_Info_t.save (None: each node's `save`
    from its `node` record, as the run had it); `init_time` is CKTinitTime
    (the `.tran` tstart) and `uic` the MODEUIC flag (None: read from the
    trace's mode words)."""
    trace = as_trace(trace)
    lo, hi = tran_section(trace, analysis)
    recs = trace[lo:hi]
    init_time, uic = _tran_params(recs, init_time, uic)
    an = Analysis()
    an.init_time, an.uic, an.save = init_time, uic, save
    an.nodes = sorted((r for r in recs if r['r'] == 'node'), key=lambda r: r['node'])
    nn = len(an.nodes)
    node_names = [n['name'] for n in an.nodes]
    # Evt_Node_Info_t.save: the trace's node record, or one value for all.
    node_save = [bool(n.get('save')) if save is None else bool(save) for n in an.nodes]
    outputs = {r['out']: r for r in recs if r['r'] == 'output'}
    an.outputs = outputs
    fanout = _learn_fanout(recs)
    temp_bkpts = {bits(dbl(r['time'])) for r in recs
                  if r['r'] == 'temp_bkpt' and r.get('reason') == 'set'}

    retained = [NodeList() for _ in range(nn)]
    full = [NodeList() for _ in range(nn)]
    modified = [False] * nn
    # rhsold of every node: op flag, resolved value, per-driver values.
    rhsold_op = [False] * nn
    rhsold_val = [TYPE_INITIAL.get(n['type'], '0u') for n in an.nodes]
    rhsold_drv = [[TYPE_INITIAL.get(n['type'], '0u')] * n['num_outputs']
                  if n['num_outputs'] > 1 else None for n in an.nodes]

    def output_to_rhsold(out, val):
        """evt/evtload.c:614-643 (DC), evt/evtdeque.c:323-349 (TRAN)."""
        o = outputs[out]
        i = o['node']
        if rhsold_drv[i] is not None:
            rhsold_drv[i][o.get('subindex', 0)] = val
        else:
            rhsold_val[i] = val

    def drv_copy(i):
        return list(rhsold_drv[i]) if rhsold_drv[i] is not None else None
    op_saved = False
    out_q = defaultdict(_Queue)
    inst_q = defaultdict(_Queue)
    last_time = 0.0
    graph = {}
    checks = dict(deq_output=0, deq_output_unmatched=0, deq_output_value_differs=0,
                  deq_inst=0, deq_inst_unmatched=0, splice_differs=0, node_eval_uncaused=0)
    steps = []
    rc = None

    # Per-call context: the call record and where it happened.
    last_call = {}          # inst name -> position of its latest call record
    call_nodes = {}         # call position -> graph id (added when a post needs it)
    call_ctx = {}           # call position -> (EVTiter context or None, pass)
    iter_ctx = None         # dict(anal, step, passes=[[changed node_eval ids]], changed, deq_insts)
    deq_group = None        # dict(time, insts={name: queued event})
    pending_changed = []    # outputs changed since the last pass: (out, cause id)
    in_op = False           # inside EVTop (OPtran accepts and backups included)

    def call_node(pos):
        if pos in call_nodes:
            return call_nodes[pos]
        r, ctx = trace[pos], call_ctx[pos]
        gid = pos
        t = dbl(r['time'])
        node = dict(kind=r['r'], rec=pos, inst=r['name'], time=t, parents=[])
        if r['r'] == 'analog_call':
            node['root'] = 'op' if r['anal'] == 'DC' else 'analog_call'
        elif r['anal'] == 'DC':
            node['root'] = 'op'
        elif r['step_pending']:
            node['root'] = 'analog_step'
            node['temp_bkpt'] = bits(t) in temp_bkpts
        elif r['init']:
            node['root'] = 'init'
        else:
            it, pass_no = ctx
            parents = []
            if it is not None:
                if pass_no == 0 and r['name'] in it['deq_insts']:
                    ev = it['deq_insts'][r['name']]
                    if ev.cause is not None:
                        parents.append(ev.cause)
                if pass_no < len(it['passes']):
                    for nid in it['passes'][pass_no]:
                        if r['name'] in fanout.get(graph[nid]['node_index'], ()):
                            parents.append(nid)
            node['parents'] = parents
            if not parents:
                node['root'] = 'unresolved'
        graph[gid] = node
        call_nodes[pos] = gid
        return gid

    def ensure_op_save():
        nonlocal op_saved
        if op_saved:
            return
        op_saved = True
        # evt/evtop.c:211-278 with op = MIF_FALSE, step = 0.0; a non-empty
        # list compares the resolved value only (evt/evtop.c:294-319).
        for i in range(nn):
            for lst in (retained[i], full[i]):
                if not lst.entries or lst.entries[-1].val != rhsold_val[i]:
                    gid = ('op', i)
                    graph[gid] = dict(kind='root', root='op', node_index=i,
                                      node=node_names[i], time=0.0, parents=[])
                    lst.entries.append(Entry(0.0, False, rhsold_val[i], drv_copy(i), -1, gid))

    for off, r in enumerate(recs):
        pos = lo + off
        k = r['r']
        if k == 'op_begin':
            in_op = True
        elif k == 'op_alter':
            # EVTop returns at every exit but `continue` (evt/evtop.c:110-200).
            if r.get('exit') != 'continue':
                in_op = False
        elif k == 'iter_begin':
            if r['anal'] == 'TRAN':
                ensure_op_save()
            iter_ctx = dict(anal=r['anal'], step=dbl(r['evt_step']), passes=[], changed=[],
                            deq_insts=(deq_group['insts'] if deq_group and r['anal'] == 'TRAN'
                                       and same(deq_group['time'], dbl(r['evt_step'])) else {}))
            deq_group = None
        elif k == 'iter_pass':
            # evt/evtiter.c:146-168: a pass evaluates the nodes of the outputs
            # changed since the previous pass (dequeued, or processed at once
            # in DC by evt/evtload.c:614-652).
            if iter_ctx is not None:
                iter_ctx['passes'].append([])
                iter_ctx['changed'] = pending_changed
            pending_changed = []
        elif k == 'iter_end':
            iter_ctx = None
        elif k == 'node_eval':
            i = r['node']
            rhsold_val[i] = r['val']
            if iter_ctx is None or iter_ctx['anal'] != 'TRAN':
                continue
            gid = pos
            parents = []
            for out, cause in iter_ctx['changed']:
                if outputs[out]['node'] == i and cause is not None:
                    parents.append(cause)
            node = dict(kind='node_eval', rec=pos, node_index=i, node=r['name'],
                        time=iter_ctx['step'], val=r['val'], parents=parents)
            if not parents:
                node['root'] = 'unresolved'
                checks['node_eval_uncaused'] += 1
            graph[gid] = node
            if r['changed'] and iter_ctx['passes']:
                iter_ctx['passes'][-1].append(gid)
            for lst in (retained[i], full[i]):
                lst.entries.append(Entry(iter_ctx['step'], rhsold_op[i], r['val'], drv_copy(i),
                                         pos, gid))
            modified[i] = True
        elif k in ('inst_call', 'analog_call'):
            if k == 'inst_call' and iter_ctx is not None and not r['step_pending']:
                call_ctx[pos] = (iter_ctx, len(iter_ctx['passes']) - 1)
            else:
                call_ctx[pos] = (None, 0)
            last_call[r['name']] = pos
        elif k == 'post_output':
            emitter = last_call.get(r.get('inst'))
            parents = [call_node(emitter)] if emitter is not None else []
            node = dict(kind='post_output', rec=pos, out=r['out'], node_index=r['node'],
                        inst=r.get('inst'), posted=dbl(r['posted']), time=dbl(r['time']),
                        delay=dbl(r['delay']) if 'delay' in r else None, src=r.get('src'),
                        val=r['val'], parents=parents)
            if not parents:
                node['root'] = 'unresolved'
            graph[pos] = node
            ev = _Event(node['posted'], node['time'], r['val'], pos)
            splice = out_q[r['out']].post_output(ev)
            if splice != bool(r.get('splice')):
                checks['splice_differs'] += 1
        elif k == 'post_inst':
            if r['status'] != 'queued':
                continue
            emitter = last_call.get(r.get('name'))
            parents = [call_node(emitter)] if emitter is not None else []
            node = dict(kind='post_inst', rec=pos, inst=r.get('name'), posted=dbl(r['posted']),
                        time=dbl(r['time']), call=r.get('call'), parents=parents)
            if not parents:
                node['root'] = 'unresolved'
            graph[pos] = node
            inst_q[r['inst']].post_inst(_Event(node['posted'], node['time'], None, pos))
        elif k == 'dequeue':
            deq_group = dict(time=dbl(r['time']), insts={})
        elif k == 'deq_output':
            checks['deq_output'] += 1
            ev = out_q[r['out']].dequeue(deq_group['time'], True) if deq_group else None
            if ev is None:
                checks['deq_output_unmatched'] += 1
            elif ev.val != r['val']:
                checks['deq_output_value_differs'] += 1
            if r['changed']:
                output_to_rhsold(r['out'], r['val'])
                pending_changed.append((r['out'], ev.cause if ev is not None else None))
        elif k == 'dc_output':
            if r['changed']:
                output_to_rhsold(r['out'], r['val'])
                emitter = last_call.get(r.get('inst'))
                pending_changed.append((r['out'], call_node(emitter) if emitter is not None
                                        else None))
        elif k == 'deq_inst':
            checks['deq_inst'] += 1
            ev = inst_q[r['inst']].dequeue(deq_group['time'], False) if deq_group else None
            if ev is None:
                checks['deq_inst_unmatched'] += 1
            if deq_group is not None:
                deq_group['insts'][r['name']] = ev if ev is not None else _Event(0, 0, None, None)
        elif k == 'backup':
            if not in_op:
                ensure_op_save()
            t = dbl(r['time'])
            for i in range(nn):
                if not modified[i]:
                    continue
                retained[i].backup(t)
                full[i].backup(t)
                tail = retained[i].entries[-1]
                # evt/evtbackup.c:186-192: the tail back into rhs and rhsold.
                rhsold_op[i], rhsold_val[i] = tail.op, tail.val
                if tail.drv is not None:
                    rhsold_drv[i] = list(tail.drv)
                if len(retained[i].entries) - 1 == retained[i].last:
                    modified[i] = False
            for q in inst_q.values():
                q.backup(t, last_time, False)
            for q in out_q.values():
                q.backup(t, last_time, True)
        elif k == 'accept':
            if not in_op:
                ensure_op_save()
            t = dbl(r['time'])
            keep_t = t >= init_time and (t > 0 or not uic)
            for i in range(nn):
                if modified[i]:
                    retained[i].accept(node_save[i] and keep_t)
                    full[i].accept(True)
                    modified[i] = False
            for q in inst_q.values():
                q.accept(t)
            for q in out_q.values():
                q.accept(t)
            last_time = t
            if not steps and not in_op:
                steps.append(t)
        elif k == 'tran_step':
            if r['outcome'] in ('first', 'accept'):
                steps.append(dbl(r['new_time']))
        elif k == 'history' and r.get('analysis') == analysis:
            ensure_op_save()
            rc = r.get('rc')
    ensure_op_save()

    an.retained = [l.entries for l in retained]
    an.full = [l.entries for l in full]
    order = [(e.seq, i, e) for i, lst in enumerate(an.full) for e in lst]
    order.sort(key=lambda x: (x[0], x[1]))
    an.order = order
    an.graph = graph
    an.steps = steps
    an.rc = rc
    an.checks = checks
    an.node_names = node_names
    return an


# -------------------------------------------------------------- public views

def history_of(an, retained=True):
    """A history-record-shaped dict (without `r`, `n`, `rc`) of an Analysis."""
    lists = an.retained if retained else an.full
    nodes = []
    for hdr, entries in zip(an.nodes, lists):
        nodes.append(dict(node=hdr['node'], name=hdr['name'], type=hdr['type'],
                          entries=[e.as_record() for e in entries]))
    return dict(analysis='tran', nodes=nodes)


def reconstruct(trace, save, init_time=0.0, uic=None):
    """The accepted event history of every node and the global order of the
    accepted evaluations.

    Returns dict(analysis, nodes, order): `nodes` as in the `history` record
    (node, name, type, entries of step (`%a`), op, val[, drv]); `order` lists
    every accepted evaluation as (node name, step `%a`, val) in evaluation
    order, independent of `save`."""
    an = analyze(trace, save=save, init_time=init_time, uic=uic)
    rec = history_of(an)
    rec['order'] = [(an.node_names[i], hexd(e.step), e.val) for _, i, e in an.order]
    return rec


def history_equal(a, b):
    """Differences between two history records (lists of strings; empty when
    equal). Steps compare as doubles, bit for bit; `n`, `r` and `rc` are not
    compared."""
    diffs = []
    na, nb = a.get('nodes', []), b.get('nodes', [])
    if len(na) != len(nb):
        diffs.append(f'node count {len(na)} != {len(nb)}')
    for x, y in zip(na, nb):
        for key in ('node', 'name', 'type'):
            if x.get(key) != y.get(key):
                diffs.append(f"node {x.get('name')}: {key} {x.get(key)!r} != {y.get(key)!r}")
        ex, ey = x.get('entries', []), y.get('entries', [])
        if len(ex) != len(ey):
            diffs.append(f"node {x.get('name')}: {len(ex)} entries != {len(ey)}")
        for j, (p, q) in enumerate(zip(ex, ey)):
            if (not same(dbl(p['step']), dbl(q['step'])) or bool(p['op']) != bool(q['op'])
                    or p['val'] != q['val'] or p.get('drv') != q.get('drv')):
                diffs.append(f"node {x.get('name')} entry {j}: {p} != {q}")
                break
    return diffs


def validate(trace, init_time=0.0, uic=None):
    """The reconstruction with each node's `save` as the run had it (its
    `node` record; false in every batch run with `-r`, plan decision D5)
    against the trace's own `history` record: the list of differences (empty
    when exact)."""
    trace = as_trace(trace)
    golden = history_record(trace)
    if golden is None:
        return ['trace has no tran history record']
    return history_equal(reconstruct(trace, save=None, init_time=init_time, uic=uic), golden)


class Causes:
    """The cause graph of a trace with the accepted node entries.

    `entries[node name]` lists the graph ids of the node's accepted entries
    (all of them, no retention), oldest first."""

    def __init__(self, an):
        self.an = an
        self.graph = an.graph
        self.entries = {an.node_names[i]: [e.cause for e in lst] for i, lst in enumerate(an.full)}
        self._roots = {}

    def chain(self, gid, limit=None):
        """The primary causal chain from a graph id down to its root."""
        out = []
        seen = set()
        while gid is not None and gid not in seen:
            seen.add(gid)
            node = self.graph[gid]
            out.append(dict(node, id=gid))
            if limit and len(out) >= limit:
                break
            gid = node['parents'][0] if node['parents'] else None
        return out

    def roots(self, gid):
        """Every root reachable through all parents (memoized, iterative)."""
        if gid in self._roots:
            return self._roots[gid]
        stack, order, seen = [gid], [], set()
        while stack:
            g = stack.pop()
            if g in seen or g in self._roots:
                continue
            seen.add(g)
            order.append(g)
            stack.extend(self.graph[g]['parents'])
        for g in reversed(order):
            node = self.graph[g]
            if not node['parents']:
                self._roots[g] = frozenset([g])
            else:
                acc = set()
                for p in node['parents']:
                    acc |= self._roots.get(p, frozenset())
                self._roots[g] = frozenset(acc)
        return self._roots[gid]

    def root_of(self, gid):
        """The root at the end of the primary chain."""
        c = self.chain(gid)
        return c[-1] if c else None


def causes(trace):
    """The cause graph of the trace's accepted node entries (see Causes)."""
    return Causes(analyze(trace))


def accepted_steps(trace):
    """Time 0 and the `new_time` of every `first` and `accept` outcome."""
    trace = as_trace(trace)
    lo, hi = tran_section(trace)
    steps = []
    for r in trace[lo:hi]:
        if r['r'] == 'accept' and not steps:
            steps.append(dbl(r['time']))
        elif r['r'] == 'tran_step' and r['outcome'] in ('first', 'accept'):
            steps.append(dbl(r['new_time']))
    return steps


def _pair_segment(a, b, ia, ib, pairs):
    """Pair the unmatched points a[ia] / b[ib] of one segment between exact
    anchors: by index when the counts agree, else by mutual nearest neighbour."""
    if not ia or not ib:
        return
    if len(ia) == len(ib):
        pairs.extend(zip(ia, ib))
        return
    av = [a[i] for i in ia]
    bv = [b[j] for j in ib]

    def nearest(vals, x):
        k = bisect_left(vals, x)
        best = None
        for c in (k - 1, k):
            if 0 <= c < len(vals) and (best is None or abs(vals[c] - x) < abs(vals[best] - x)):
                best = c
        return best

    for p, x in enumerate(av):
        q = nearest(bv, x)
        if q is not None and nearest(av, bv[q]) == p:
            pairs.append((ia[p], ib[q]))


def pairwise(a, b):
    """Pairwise comparison of two accepted-step lists (`a` reference first).

    Steps equal bit for bit are anchors; between anchors the remaining steps
    are paired by index when both programs have the same number, otherwise by
    mutual nearest neighbour. Returns dict(count_a, count_b, identical,
    first_differing_index (index-wise, None when identical), pairs [(i, j)],
    map_ab {bits(a_i): b_j}, differing (paired steps whose times differ:
    i, j, a, b, ulp), max_ulp, only_a, only_b)."""
    pairs = []
    i = j = 0
    seg_a, seg_b = [], []
    while i < len(a) or j < len(b):
        if i < len(a) and j < len(b) and same(a[i], b[j]):
            _pair_segment(a, b, seg_a, seg_b, pairs)
            seg_a, seg_b = [], []
            pairs.append((i, j))
            i += 1
            j += 1
        elif j >= len(b) or (i < len(a) and a[i] < b[j]):
            seg_a.append(i)
            i += 1
        else:
            seg_b.append(j)
            j += 1
    _pair_segment(a, b, seg_a, seg_b, pairs)
    pairs.sort()
    first = None
    for k in range(max(len(a), len(b))):
        if k >= len(a) or k >= len(b) or not same(a[k], b[k]):
            first = k
            break
    differing = [dict(i=p, j=q, a=hexd(a[p]), b=hexd(b[q]), ulp=ulp_distance(a[p], b[q]))
                 for p, q in pairs if not same(a[p], b[q])]
    paired_a = {p for p, _ in pairs}
    paired_b = {q for _, q in pairs}
    return dict(count_a=len(a), count_b=len(b), identical=first is None,
                first_differing_index=first, pairs=pairs,
                map_ab={bits(a[p]): b[q] for p, q in pairs},
                differing=differing,
                max_ulp=max((d['ulp'] for d in differing), default=0),
                only_a=[hexd(a[p]) for p in range(len(a)) if p not in paired_a],
                only_b=[hexd(b[q]) for q in range(len(b)) if q not in paired_b])


def pairwise_report(pw, limit=20):
    """A JSON-ready summary of `pairwise` (without the full pair lists)."""
    return dict(count_ngspice=pw['count_a'], count_neospice=pw['count_b'],
                identical=pw['identical'], first_differing_index=pw['first_differing_index'],
                paired=len(pw['pairs']), paired_differing=len(pw['differing']),
                max_ulp=pw['max_ulp'], first_differing_pairs=pw['differing'][:limit],
                only_ngspice=pw['only_a'][:limit], only_neospice=pw['only_b'][:limit],
                only_ngspice_count=len(pw['only_a']), only_neospice_count=len(pw['only_b']))


def describe(node):
    """A JSON-ready view of one cause-graph node."""
    out = {}
    for key, v in node.items():
        if key == 'parents':
            continue
        out[key] = hexd(v) if isinstance(v, float) else v
    return out


# ------------------------------------------------- .dc, AC and noise readers
#
# The trace patch writes the `.dc`, AC and noise records only for a circuit
# with event instances, inside DCtrCurv, ACan and NOISEan (plan decision D11;
# docs/ngspice47-reference.md). Each analysis starts with its `analysis`
# record; EVTsetup runs once per analysis (spicelib/analysis/cktdojob.c:
# 188-205), so every analysis starts from fresh node data.

# Initial rhsold value of each node type (evt/evtsetup.c:400-411 calls the
# type's initialize function): digital ZERO/UNDETERMINED (idn/idndig.c:69-77),
# real 0.0 (icm/xtraevt/real/udnfunc.c), int 0 (icm/xtraevt/int/udnfunc.c),
# spelled as the trace writes them.
INITIAL_VALUE = {'d': '0u', 'real': '0x0p+0', 'int': 0}


def initial_value(node_type):
    return INITIAL_VALUE.get(node_type, '0u')


def value_equal(node_type, a, b):
    """The node type's compare function on two trace values: `==` on the
    number for real and int (real/udnfunc.c, int/udnfunc.c), state and
    strength for digital (idn/idndig.c), i.e. the spelling."""
    if node_type == 'real':
        return dbl(a) == dbl(b)
    if node_type == 'int':
        return int(a) == int(b)
    return a == b


def sections(trace):
    """The analyses of a trace in run order: dicts with `name`, `lo`, `hi`
    (record positions: from the `analysis` record up to the next one) and
    `recs` (the records)."""
    trace = as_trace(trace)
    starts = [i for i, r in enumerate(trace) if r['r'] == 'analysis']
    out = []
    for k, lo in enumerate(starts):
        hi = starts[k + 1] if k + 1 < len(starts) else len(trace)
        out.append(dict(name=trace[lo].get('name'), lo=lo, hi=hi, recs=trace[lo:hi]))
    return out


def section_history(section):
    """The section's own `history` record, or None."""
    for r in section['recs']:
        if r['r'] == 'history' and r.get('analysis') == section['name']:
            return r
    return None


def truncated_hybrids(section):
    """The `hybrids` records of a section that called fewer hybrids than the
    circuit has: EVTcall_hybrids stopped early because the call left
    g_mif_info.breakpoint.current below CKTtime (evt/evtcall_hybrids.c:
    79-83; plan decision D3)."""
    return [r for r in section['recs'] if r['r'] == 'hybrids'
            and r.get('called', 0) < r.get('num_hybrids', 0)]


def dc_points(section):
    """The sweep points of a `dc` section: dicts with `point`, `first`,
    `step` (`evt_step` the point used), `ckt_time` (the host CKTtime before
    the point: the previous point's sweep value, dctrcurv.c:369-378),
    `evtop` (the `dc_evtop` record, None when the point ran no EVTop),
    `niiter` (the `dc_niiter` record of a non-first point) and `optran`
    (an `optran_begin` marker inside the point)."""
    out = []
    for r in section['recs']:
        k = r['r']
        if k == 'dc_point':
            out.append(dict(point=r['point'], first=r['first'], step=dbl(r['step']),
                            ckt_time=dbl(r['ckt_time']), evtop=None, niiter=None,
                            optran=False))
        elif not out:
            continue
        elif k == 'dc_evtop':
            out[-1]['evtop'] = r
        elif k == 'dc_niiter':
            out[-1]['niiter'] = r
        elif k == 'marker' and r.get('what') == 'optran_begin':
            out[-1]['optran'] = True
    return out


def dc_replay(section):
    """The node data of a `dc` section rebuilt from its records, with the
    sweep point that saved each entry.

    `rhsold` is replayed as `analyze` replays it (initial values, `dc_output`
    of a changed output, `node_eval`, backups inside an OPtran fallback), and
    at every `dc_evtop` the save of EVTop_save(ckt, MIF_FALSE, evt_step)
    (dctrcurv.c:335-346, 353-364) is applied: an empty list gets `rhsold`, a
    non-empty one gets it appended when the type's compare says the resolved
    value differs from the last entry (evt/evtop.c:211-278, 294-319); the
    step is `evt_step` after the EVTop call (the record's `step`).

    Returns a history-record-shaped dict (analysis `dc`, nodes with entries
    of step `%a`, op, val[, drv]) whose entries also carry `point` (the
    sweep point index)."""
    recs = section['recs']
    nodes = sorted((r for r in recs if r['r'] == 'node'), key=lambda r: r['node'])
    outputs = {r['out']: r for r in recs if r['r'] == 'output'}
    val = [initial_value(n['type']) for n in nodes]
    drv = [[initial_value(n['type'])] * n['num_outputs'] if n['num_outputs'] > 1 else None
           for n in nodes]
    lists = [[] for _ in nodes]
    point = None
    for r in recs:
        k = r['r']
        if k == 'dc_point':
            point = r['point']
        elif k in ('dc_output', 'deq_output'):
            if r['changed']:
                o = outputs[r['out']]
                i = o['node']
                if drv[i] is not None:
                    drv[i][o.get('subindex', 0)] = r['val']
                else:
                    val[i] = r['val']
        elif k == 'node_eval':
            val[r['node']] = r['val']
        elif k == 'backup':
            # evt/evtbackup.c:186-192: the tail entry back into rhsold.
            for i, lst in enumerate(lists):
                if lst:
                    val[i] = lst[-1]['val']
                    if lst[-1].get('drv') is not None:
                        drv[i] = list(lst[-1]['drv'])
        elif k == 'dc_evtop':
            for i, n in enumerate(nodes):
                lst = lists[i]
                if not lst or not value_equal(n['type'], lst[-1]['val'], val[i]):
                    e = dict(step=r['step'], op=False, val=val[i])
                    if drv[i] is not None:
                        e['drv'] = list(drv[i])
                    e['point'] = point
                    lst.append(e)
    return dict(analysis='dc', nodes=[dict(node=n['node'], name=n['name'], type=n['type'],
                                           entries=lst) for n, lst in zip(nodes, lists)])


def strip_points(history):
    """A copy of a history record without the `point` fields of dc_replay."""
    out = dict(history)
    out['nodes'] = [dict(n, entries=[{k: v for k, v in e.items() if k != 'point'}
                                     for e in n['entries']]) for n in history.get('nodes', [])]
    return out


def frequency_blocks(section):
    """The per-frequency MIFload calls of an `ac` or `noise` section: a list of
    (frequency `%a`, [analog_call records without `n`]), one per `ac_point` /
    `noise_point` record, holding the `analog_call` records up to the next
    point or the end of the section."""
    blocks = []
    for r in section['recs']:
        if r['r'] in ('ac_point', 'noise_point'):
            blocks.append((r['freq'], []))
        elif r['r'] == 'analog_call' and blocks:
            blocks[-1][1].append({k: v for k, v in r.items() if k != 'n'})
    return blocks


# ------------------------------------------------------------------- CLI

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('trace', type=Path)
    ap.add_argument('--save', action='store_true', help='reconstruct with save = true')
    ap.add_argument('--validate', action='store_true',
                    help='compare reconstruct(save=False) with the trace history record')
    ap.add_argument('--causes', metavar='NODE', help='print the cause chains of a node')
    ap.add_argument('--steps', action='store_true', help='print the accepted steps')
    args = ap.parse_args(argv)
    trace = read_trace(args.trace)
    if args.validate:
        diffs = validate(trace)
        print('exact' if not diffs else '\n'.join(diffs[:20]))
        return 1 if diffs else 0
    if args.steps:
        for t in accepted_steps(trace):
            print(hexd(t))
        return 0
    if args.causes:
        c = causes(trace)
        for k, gid in enumerate(c.entries.get(args.causes, [])):
            print(f'entry {k}:')
            for node in c.chain(gid, limit=50):
                print('   ', json.dumps(describe(node)))
        return 0
    print(json.dumps(reconstruct(trace, save=args.save), indent=1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
