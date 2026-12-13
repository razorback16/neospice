#!/usr/bin/env python3
"""Derived analysis reference sets: `.dc`, `.ac` and `.noise` decks of the
150 `tran_reference` parts (phase 6 task 6.13).

Every deck is derived from the part's `tran_reference` deck by
`tools/digital_transient_set.py`: the `.include`, `.param` and supply cards,
the `X1` line and the 10 kOhm || 10 pF output loads are kept; the PULSE
sources and the `.tran` card are replaced. The input and output nets, the
supply level (5 V, or 3.3 V) and the part's code models come from
`tran_reference/selection.json`.

Sets (one directory each under tests/circuits/mixed_signal):

  dc_reference     all 150 parts. Input `VI0` and, when the part has two or
                   more inputs, `VI1` are swept in a nested `.dc`
                   (`.dc VI0 ... VI1 ...`: VI0 is the inner, fastest sweep).
                   VI0 takes 5 points and VI1 3 points over [0, level] (the
                   first shape of DC_SHAPES whose defect-free ngspice run
                   completes: fewer outer points, or no VI1 sweep, when the
                   cumulative alternation limit of 7 stops the longer sweep);
                   every other input sits at DC 0 (even k) or DC level (odd
                   k). A cold and a warm golden (check_trace_build `warm`); an
                   `eprint` list of up to two event nets. A deck whose goldens
                   show a bidi_bridge, d_osc or d_pwm breakpoint request in the
                   sweep is dropped (`prune`; 150 parts, 26 dropped).
  ac_reference     the first 50 parts of selection.json order that have an
                   analog load on an output (every output net carries the
                   RL/CL load, so the rule is "has at least one output net";
                   the count is recorded in `selection.json`). `VI0` gets
                   `AC 1`, the other inputs the DC levels above; `.ac dec 5
                   1k 10meg`. Cold golden only.
  noise_reference  the first 20 of those 50. `.noise v(OUT) VI0 dec 5 1k
                   10meg`, OUT the first output net; `VI0` has `AC 1`. Cold
                   and warm goldens.

Sweep values. A swept value is never within `MARGIN` (2 % of the level, at
least 1 mV) of an `adc_bridge` or `bidi_bridge` threshold (`in_low`,
`in_high`) of the deck: the comparison has no tolerance path for event
behaviour, and a point within 1e-9 relative of a threshold makes ngspice and
neospice compare unequal floating-point sums. The thresholds are read from the
deck as ngspice 47 expands it (`listing expand`, auto-bridge cards included,
`vcc/2`, xspice/evt/evtcheck_nodes.c:631-650); a model with an unreadable
threshold uses the code model default (`in_low=1.0`, `in_high=2.0`) and is
named in `selection.json`. The start offset of the sweep moves in steps of
0.5 % of the level until every point clears every threshold. The stop value
of a sweep is its last point plus a tenth of the step, so floating-point
accumulation never drops the last point.

Event nets for `eprint`: nets of the expanded listing that a digital code
model port or the digital side of a bridge uses and that appear on the `X1`
line; the first input and the first output among them (at most two).

Subcommands:
  build  write decks, `decks.ndjson`, `selection.json` and `libs/` of the
         three sets (needs the reference CLI for `listing expand`)
  prune  after the goldens exist: drop each `.dc` deck whose goldens show a
         temporary breakpoint request of `bidi_bridge`, `d_osc` or `d_pwm`
         inside the sweep (`dropped.json`, goldens and deck removed)
  index  write INDEX.md of each set
"""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import digital_transient_set as dts  # noqa: E402
import event_history as eh  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
MS = ROOT / 'tests' / 'circuits' / 'mixed_signal'
CORPUS_TOKEN = dts.CORPUS_TOKEN
DECK_DIR_TOKEN = dts.DECK_DIR_TOKEN

AC_COUNT = 50
NOISE_COUNT = 20
# (inner points, outer points) in the order tried; the outer count is None for a
# part with one input. The first shape whose defect-free ngspice run completes
# is used: ngspice 47 counts event-driven operating point alternations over the
# whole sweep (`max_op_alternations` 7, evt/evtop.c), so a sweep with many
# event operating points fails there whatever the circuit does.
DC_SHAPES = ((5, 3), (5, 2), (3, 3), (3, 2), (2, 2), (5, 1), (3, 1), (2, 1))
MARGIN_FRACTION = 0.02
MARGIN_MIN = 1e-3
OFFSET_STEP = 0.005
AC_CARD = '.ac dec 5 1k 10meg'
NOISE_FREQ = 'dec 5 1k 10meg'
BRIDGE_DEFAULTS = {'in_low': 1.0, 'in_high': 2.0}       # adc_bridge/ifspec.ifs, bidi_bridge/ifspec.ifs
THRESHOLD_MODELS = ('adc_bridge', 'bidi_bridge')
BREAKPOINT_MODELS = ('bidi_bridge', 'd_osc', 'd_pwm')
BP_INFINITE = 1e29       # g_mif_info.breakpoint.current starts at 1e30
# Digital-side slots of the models whose ports mix analog and digital nets
# (`PORT_ROLES` of digital_transient_set lists the pure digital ones).
DIGITAL_SLOTS = {'adc_bridge': (1,), 'dac_bridge': (0,), 'd_osc': (1,), 'd_pwm': (1,)}
SKIP_TYPES = ('bidi_bridge', 'd_pullup', 'd_pulldown')
MODEL_CARD = re.compile(r'^\.model\s+(\S+)\s+(\w+)\s*\((.*)\)\s*$', re.I)
PARAM = re.compile(r'(\w+)\s*=\s*([^\s=]+)')
INPUT_LINE = re.compile(r'^VI(\d+)\s+(\S+)\s+0\s+PULSE\(0\s+([0-9.eE+-]+)\s', re.I)
SETS = ('dc_reference', 'ac_reference', 'noise_reference')


def sha256(data):
    return hashlib.sha256(data).hexdigest()


# ---- tran deck -----------------------------------------------------------------

def split_tran_deck(text):
    """(title, other lines, input lines) of a tran_reference deck.

    `other lines` are every card but the title, the `VI` sources, `.tran` and
    `.end`; `input lines` are `(k, net, level)` of the PULSE sources.
    """
    lines = text.splitlines()
    title = lines[0].lstrip('* ').strip()
    others, inputs = [], []
    for line in lines[1:]:
        m = INPUT_LINE.match(line)
        if m:
            inputs.append((int(m.group(1)), m.group(2), float(m.group(3))))
        elif re.match(r'^\.(tran|end)\b', line, re.I):
            continue
        elif line.strip():
            others.append(line)
    inputs.sort()
    return title, others, inputs


def dc_levels(inputs, sweeps):
    """DC value of each input: `sweeps` (k -> start) or 0 for even k, level for odd."""
    out = {}
    for k, _, level in inputs:
        out[k] = sweeps[k] if k in sweeps else (level if k % 2 else 0.0)
    return out


def num(value):
    """Short decimal text of a sweep value (up to 6 decimals, no trailing zeros)."""
    text = f'{value:.6f}'.rstrip('0').rstrip('.')
    return text or '0'


# ---- thresholds ----------------------------------------------------------------

def bridge_thresholds(listing):
    """(thresholds, unreadable) from the `adc_bridge` and `bidi_bridge` models of
    an expanded listing; `unreadable` names the models whose threshold is not a
    number (defaults used)."""
    values, unreadable = [], []
    for card in dts.listing_cards(listing):
        m = MODEL_CARD.match(card)
        if not m or m.group(2) not in THRESHOLD_MODELS:
            continue
        params = {k: v for k, v in PARAM.findall(m.group(3))}
        for key, default in BRIDGE_DEFAULTS.items():
            raw = params.get(key)
            try:
                values.append(float(raw) if raw is not None else default)
            except ValueError:
                values.append(default)
                unreadable.append(f'{m.group(1)}.{key}')
    return sorted(set(values)), unreadable


def margin_for(level):
    return max(MARGIN_FRACTION * level, MARGIN_MIN)


def clear_of(values, thresholds, margin):
    return all(abs(v - t) > margin for v in values for t in thresholds)


def sweep_points(level, count, thresholds):
    """(start, step, stop, points): `count` points from `start` to `level` whose
    distance to every threshold exceeds the margin. The start offset moves in
    steps of OFFSET_STEP * level (an offset of 0 is tried first)."""
    margin = margin_for(level)
    for i in range(0, 200):
        start = round(i * OFFSET_STEP * level, 6)
        step = round((level - start) / (count - 1), 6)
        if step <= 0:
            break
        points = [round(start + k * step, 6) for k in range(count)]
        if clear_of(points, thresholds, margin):
            stop = round(points[-1] + step / 10, 7)
            return start, step, stop, points
    raise ValueError(f'no sweep of {count} points over {level} V clears {thresholds}')


# ---- the expanded listing and event nets ---------------------------------------

def expanded_listing(ngspice, deck_text, corpus, deck_dir):
    """`listing expand` of a deck under the reference CLI (auto-bridge cards included)."""
    text = deck_text.replace(CORPUS_TOKEN, str(Path(corpus).resolve()))
    text = text.replace(DECK_DIR_TOKEN, str(Path(deck_dir).resolve()))
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / 'in.cir').write_text(text)
        env = dict(os.environ, HOME=tmp)
        proc = subprocess.run([str(ngspice), '-p', '-n', '-D', 'ngbehavior=psa'],
                              input='source in.cir\nlisting expand\nquit\n', cwd=tmp, env=env,
                              capture_output=True, text=True, timeout=120)
    return proc.stdout


def digital_nets(listing):
    """Nets of a listing that a digital port uses (the digital side of the bridges,
    every port of a pure digital code model); lower case."""
    cards = dts.listing_cards(listing)
    models = dts.code_model_types(cards)
    nets = set()
    for card in cards:
        if not card.startswith('a'):
            continue
        try:
            _, slots, model = dts.a_card_slots(card)
        except IndexError:
            continue
        kind = models.get(model)
        if kind in SKIP_TYPES or kind is None:
            continue
        if card.startswith('auto_'):
            continue
        if kind in DIGITAL_SLOTS:
            wanted = DIGITAL_SLOTS[kind]
            for i in wanted:
                if i < len(slots):
                    nets.update(slots[i])
        elif kind in dts.PORT_ROLES:
            for slot in slots:
                nets.update(slot)
    nets.discard('null')
    return nets


def event_nets(listing, inputs, outputs):
    """Up to two event nets to print: the first input and the first output that
    are digital nets of the listing."""
    digital = digital_nets(listing)
    chosen = []
    for group in (inputs, outputs):
        for net in group:
            if net.lower() in digital:
                chosen.append(net.lower())
                break
    return chosen


# ---- deck text -----------------------------------------------------------------

def source_line(k, net, dc, ac=False):
    return f'VI{k} {net} 0 DC {num(dc)}' + (' AC 1' if ac else '')


def assemble(title, kind, others, sources, tail):
    return '\n'.join([f'* {kind}: {title}'] + others + sources + tail + ['.end']) + '\n'


def place_sources(others, sources):
    """`others` with the sources inserted before the first output load (`RL...`)."""
    for i, line in enumerate(others):
        if re.match(r'^RL\d+\s', line, re.I):
            return others[:i] + sources + others[i:]
    return others + sources


def build_dc(title, others, inputs, thresholds, shape=DC_SHAPES[0]):
    """(deck text, info) of the nested `.dc` deck; `shape` is the (inner,
    outer) point counts."""
    swept = inputs[:2] if len(inputs) > 1 and (shape[1] or 0) > 1 else inputs[:1]
    levels = {}
    info = dict(sweeps=[])
    for position, (k, net, level) in enumerate(swept):
        count = shape[position]
        start, step, stop, points = sweep_points(level, count, thresholds)
        levels[k] = start
        info['sweeps'].append(dict(source=f'VI{k}', net=net, start=start, step=step,
                                   stop=stop, points=points))
    dc = dc_levels(inputs, levels)
    sources = [source_line(k, net, dc[k]) for k, net, _ in inputs]
    fixed = [dc[k] for k, _, _ in inputs if k not in levels]
    level0 = inputs[0][2]
    info['fixed_clear'] = clear_of(fixed, thresholds, margin_for(level0)) if fixed else True
    text = assemble(title, 'DC reference', place_sources(others, sources),
                    [], ['.dc ' + ' '.join(f'VI{k} {num(sw["start"])} {num(sw["stop"])} '
                                         f'{num(sw["step"])}'
                                         for k, sw in zip((i[0] for i in swept), info['sweeps']))])
    return text, info


def build_ac(title, others, inputs, thresholds):
    dc = dc_levels(inputs, {})
    sources = [source_line(k, net, dc[k], ac=(k == inputs[0][0])) for k, net, _ in inputs]
    fixed = list(dc.values())
    info = dict(ac_source=f'VI{inputs[0][0]}', card=AC_CARD,
                fixed_clear=clear_of(fixed, thresholds, margin_for(inputs[0][2])))
    return assemble(title, 'AC reference', place_sources(others, sources), [], [AC_CARD]), info


def build_noise(title, others, inputs, outputs, thresholds):
    dc = dc_levels(inputs, {})
    sources = [source_line(k, net, dc[k], ac=(k == inputs[0][0])) for k, net, _ in inputs]
    out = outputs[0]
    card = f'.noise v({out}) VI{inputs[0][0]} {NOISE_FREQ}'
    info = dict(noise_output=out, noise_source=f'VI{inputs[0][0]}', card=card,
                fixed_clear=clear_of(list(dc.values()), thresholds, margin_for(inputs[0][2])))
    return assemble(title, 'Noise reference', place_sources(others, sources), [], [card]), info


def warm_completes(ngspice, deck_text, corpus, deck_dir):
    """True when the deck's analysis completes after a warm-up transient in the
    same process (the defect-free run of plan decision D3): the control block
    of tools/check_trace_build.py without `write`."""
    text = deck_text.replace(CORPUS_TOKEN, str(Path(corpus).resolve()))
    text = text.replace(DECK_DIR_TOKEN, str(Path(deck_dir).resolve()))
    text = text.replace('\n.end\n', '\n.control\ntran 1n 2n\nrun\n.endc\n.end\n')
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / 'in.cir').write_text(text)
        proc = subprocess.run([str(ngspice), '-n', '-D', 'ngbehavior=psa', '-b', 'in.cir'],
                              cwd=tmp, env=dict(os.environ, HOME=tmp),
                              capture_output=True, text=True, timeout=300)
    out = proc.stdout + proc.stderr
    return proc.returncode == 0 and 'aborted' not in out and 'iteration limit' not in out


def choose_dc(ngspice, title, others, inputs, thresholds, corpus, deck_dir):
    """(deck text, info) of the first shape of DC_SHAPES whose warm run completes;
    the last shape when none does."""
    shapes = [(i, o if len(inputs) > 1 else None) for i, o in DC_SHAPES]
    seen, tried = set(), []
    for shape in shapes:
        if shape in seen:
            continue
        seen.add(shape)
        text, info = build_dc(title, others, inputs, thresholds, shape)
        ok = warm_completes(ngspice, text, corpus, deck_dir)
        tried.append(dict(shape=list(shape), warm_completes=ok))
        if ok:
            break
    info['shape'] = list(shape)
    info['shapes_tried'] = tried
    return text, info


def ac_candidates(selection):
    """Selection entries (in selection.json order) with an analog load on an
    output: every output net of a deck carries RL/CL, so one output suffices."""
    return [s for s in selection if s['outputs'] and s['inputs']]


def ac_noise_choice(selection):
    cands = ac_candidates(selection)
    return cands[:AC_COUNT], cands[:NOISE_COUNT], len(cands)


# ---- build ---------------------------------------------------------------------

def write_set(out, decks, kind, notes):
    """Write decks/, libs/ and the two list files of one set."""
    out = Path(out)
    (out / 'decks').mkdir(parents=True, exist_ok=True)
    deck_list, selection = [], []
    libs_needed = set()
    for item in decks:
        (out / 'decks' / f'{item["id"]}.cir').write_text(item['text'])
        rel = (out / 'decks' / f'{item["id"]}.cir').relative_to(ROOT) \
            if out.is_relative_to(ROOT) else out / 'decks' / f'{item["id"]}.cir'
        entry = dict(id=item['id'], deck=str(rel))
        if item['warm']:
            entry['warm'] = True
        if item['eprint']:
            entry['eprint'] = item['eprint']
        deck_list.append(entry)
        selection.append(dict(item['info'], id=item['id'], deck_sha256=sha256(item['text'].encode())))
        libs_needed.update(re.findall(r'__DECK_DIR__/\.\./libs/(\S+?)"', item['text']))
    (out / 'decks.ndjson').write_text(''.join(json.dumps(e) + '\n' for e in deck_list))
    (out / 'selection.json').write_text(json.dumps(dict(set=kind, notes=notes, decks=selection),
                                                    indent=1) + '\n')
    return libs_needed


def build(args):
    tran = Path(args.tran)
    selection = json.loads((tran / 'selection.json').read_text())
    ac_sel, noise_sel, qualifying = ac_noise_choice(selection)
    ac_ids = {s['id'] for s in ac_sel}
    noise_ids = {s['id'] for s in noise_sel}
    dc_decks, ac_decks, noise_decks = [], [], []
    for sel in selection:
        text = (tran / 'decks' / f'{sel["id"]}.cir').read_text()
        title, others, inputs = split_tran_deck(text)
        if not inputs:
            raise SystemExit(f'{sel["id"]}: no PULSE input in the tran deck')
        # thresholds come from the expanded listing of the finished deck; the
        # listing does not depend on the sweep values, so a first deck with
        # default sweeps (the DC one with the code defaults) gives the listing
        probe, _ = build_dc(title, others, inputs, [], (2, 2))
        listing = expanded_listing(args.ngspice, probe, args.corpus, tran / 'decks')
        thresholds, unreadable = bridge_thresholds(listing)
        digital = event_nets(listing, [n for _, n, _ in inputs], sel['outputs'])
        base = dict(part=sel['part'], library=sel['library'], inputs=sel['inputs'],
                    outputs=sel['outputs'], level=sel['level'], code_models=sel['code_models'],
                    thresholds=thresholds, unreadable_thresholds=unreadable,
                    tran_deck=f'tran_reference/decks/{sel["id"]}.cir')
        text_dc, info = choose_dc(args.ngspice, title, others, inputs, thresholds, args.corpus,
                                  tran / 'decks')
        dc_decks.append(dict(id=sel['id'], text=text_dc, warm=True, eprint=digital,
                             info=dict(base, **info)))
        if sel['id'] in ac_ids:
            text_ac, info = build_ac(title, others, inputs, thresholds)
            ac_decks.append(dict(id=sel['id'], text=text_ac, warm=False, eprint=digital,
                                 info=dict(base, **info)))
        if sel['id'] in noise_ids:
            text_n, info = build_noise(title, others, inputs, sel['outputs'], thresholds)
            noise_decks.append(dict(id=sel['id'], text=text_n, warm=True, eprint=digital,
                                    info=dict(base, **info)))
        print(f'{sel["id"]:<40} thresholds {thresholds} eprint {digital}')
    notes = dict(parts_with_an_analog_load_on_an_output=qualifying,
                 parts_in_tran_reference=len(selection))
    for name, decks in zip(SETS, (dc_decks, ac_decks, noise_decks)):
        out = Path(args.out) / name
        libs = write_set(out, decks, name, dict(notes, decks=len(decks)))
        for lib in libs:
            (out / 'libs').mkdir(exist_ok=True)
            shutil.copyfile(tran / 'libs' / lib, out / 'libs' / lib)
        print(f'{name}: {len(decks)} decks')
    print(f'{qualifying} of {len(selection)} parts have an analog load on an output')
    return 0


# ---- prune ---------------------------------------------------------------------

def breakpoint_requests(trace):
    """Reasons a trace shows `bidi_bridge`/`d_osc`/`d_pwm` temporary breakpoint
    requests inside a non-transient analysis: a `temp_bkpt` record, or a
    `hybrids` record whose `bp_current` is below BP_INFINITE."""
    reasons = []
    for section in eh.sections(trace):
        if section['name'] == 'tran':
            continue
        for rec in section['recs']:
            if rec['r'] == 'temp_bkpt':
                reasons.append(f'{section["name"]}: temp_bkpt record n={rec.get("n")}')
            elif rec['r'] == 'hybrids' and rec.get('bp_current') is not None \
                    and float.fromhex(rec['bp_current']) < BP_INFINITE:
                reasons.append(f'{section["name"]}: hybrids record n={rec.get("n")} '
                               f'bp_current {float.fromhex(rec["bp_current"]):.6g}')
    return reasons


def prune(args):
    out = Path(args.out) / 'dc_reference'
    sel_path = out / 'selection.json'
    data = json.loads(sel_path.read_text())
    goldens = out / 'goldens'
    dropped = list(data.get('dropped', []))
    keep = []
    for info in data['decks']:
        did = info['id']
        models = set(info['code_models'] or {}) & set(BREAKPOINT_MODELS)
        reasons = []
        if models:
            for variant in ('', '.warm'):
                path = goldens / f'{did}{variant}.trace.jsonl.gz'
                if path.exists():
                    reasons += [f'{variant or "cold"} {r}' for r in
                                breakpoint_requests(eh.read_trace(path))]
        if reasons:
            dropped.append(dict(id=did, part=info['part'], models=sorted(models),
                                reasons=sorted(set(reasons))[:6]))
            for path in list(goldens.glob(f'{did}.*')) + [out / 'decks' / f'{did}.cir']:
                if path.exists():
                    path.unlink()
        else:
            keep.append(info)
    data['decks'] = keep
    data['dropped'] = dropped
    data['notes']['decks'] = len(keep)
    sel_path.write_text(json.dumps(data, indent=1) + '\n')
    gone = {d['id'] for d in dropped}
    lst = out / 'decks.ndjson'
    lst.write_text(''.join(line for line in lst.read_text().splitlines(True)
                           if json.loads(line)['id'] not in gone))
    print(f'dropped {len(dropped)} of {len(dropped) + len(keep)} dc decks')
    for d in dropped:
        print(' ', d['id'], d['part'], d['models'], d['reasons'][:1])
    return 0


# ---- index ---------------------------------------------------------------------

def outcome(goldens, did):
    path = goldens / f'{did}.invocation.json'
    if not path.exists():
        return 'no golden'
    inv = json.loads(path.read_text())
    status = inv['exit_status']
    stderr = (goldens / f'{did}.stderr').read_text(errors='replace') \
        if (goldens / f'{did}.stderr').exists() else ''
    kind = 'completed' if status == 0 else f'exit {status}'
    if status == 0 and 'ERROR' in stderr:
        kind += ', definition errors'
    return kind


def index(args):
    texts = dict(
        dc_reference=('`.dc` reference set',
                      'nested `.dc` over `VI0` (inner) and `VI1` (see the sweep shape below); '
                      'cold and warm goldens, `eprint` of up to two event nets'),
        ac_reference=('AC reference set', f'`{AC_CARD}`, `AC 1` on `VI0`; cold goldens'),
        noise_reference=('Noise reference set', f'`.noise v(OUT) VI0 {NOISE_FREQ}`; cold and warm goldens'))
    for name in SETS:
        out = Path(args.out) / name
        data = json.loads((out / 'selection.json').read_text())
        goldens = out / 'goldens'
        title, what = texts[name]
        lines = [f'# {title}', '',
                 'Derived by `tools/digital_analysis_set.py` from the `tran_reference` decks '
                 f'(rule in its docstring): {what}. Decks in `decks/`, goldens in `goldens/` '
                 '(`tools/check_trace_build.py`, trace CLI, default invocation `-n -D ngbehavior=psa '
                 '-b in.cir -r op.raw`). `selection.json` has the sweep values, thresholds and event '
                 'nets of each deck.', '']
        notes = data['notes']
        lines.append(f'{len(data["decks"])} decks. {notes["parts_with_an_analog_load_on_an_output"]} of '
                     f'{notes["parts_in_tran_reference"]} `tran_reference` parts have an analog load on an '
                     'output (every output net carries the 10 kOhm || 10 pF load).')
        counts = {}
        rows = []
        for info in data['decks']:
            res = outcome(goldens, info['id'])
            counts[res] = counts.get(res, 0) + 1
            if name == 'dc_reference':
                detail = ' x '.join(f'{s["source"]} {s["points"][0]:g}..{s["points"][-1]:g} '
                                    f'({len(s["points"])})' for s in info['sweeps'])
            elif name == 'ac_reference':
                detail = f'{info["ac_source"]}, {info["card"]}'
            else:
                detail = info['card']
            thr = ', '.join(f'{t:g}' for t in info['thresholds']) or '-'
            rows.append(f'| {info["part"]} | {info["id"]} | {len(info["inputs"])} / '
                        f'{len(info["outputs"])} | {thr} | {detail} | {res} |')
        lines += ['', 'Outcome in ngspice 47: ' + ', '.join(f'{v} {k}' for k, v in sorted(counts.items())) + '.']
        if name == 'dc_reference':
            shapes = {}
            for info in data['decks']:
                key = tuple(info['shape'])
                shapes[key] = shapes.get(key, 0) + 1
            parts = ', '.join(f'{n} decks with {a} x {b} points' if b else f'{n} decks with {a} points'
                              for (a, b), n in sorted(shapes.items(), key=lambda kv: (-kv[0][0], -(kv[0][1] or 0))))
            lines += ['', 'Sweep shape (inner x outer points): ' + parts + '. The first shape of '
                      '`DC_SHAPES` whose defect-free ngspice run (a `tran 1n 2n` first, plan decision '
                      'D3) completes is used: ngspice 47 counts event-driven operating point '
                      'alternations over the whole sweep (limit 7), so a longer sweep of the same '
                      'circuit ends in `iteration limit reached` in the defect-free run; `selection.json` '
                      'has `shapes_tried` for every deck.']
        if data.get('dropped'):
            lines += ['', '## Dropped decks', '',
                      'Decks whose goldens show a temporary breakpoint request of `bidi_bridge`, '
                      '`d_osc` or `d_pwm` inside the sweep (it would invalidate the warm golden, '
                      'plan task 6.4 open item); deck and goldens are removed.', '',
                      '| Part | Deck | Models | First reason |', '|---|---|---|---|']
            for d in data['dropped']:
                lines.append(f'| {d["part"]} | {d["id"]} | {", ".join(d["models"])} | {d["reasons"][0]} |')
        lines += ['', '| Part | Deck | Inputs / outputs | Bridge thresholds (V) | Analysis | ngspice 47 |',
                  '|---|---|---:|---|---|---|'] + rows
        (out / 'INDEX.md').write_text('\n'.join(lines) + '\n')
        print(f'{name}: {len(data["decks"])} decks, {counts}')
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='cmd', required=True)
    b = sub.add_parser('build')
    b.add_argument('--tran', type=Path, default=MS / 'tran_reference')
    b.add_argument('--out', type=Path, default=MS)
    b.add_argument('--ngspice', type=Path, required=True, help='reference CLI (listing expand)')
    b.add_argument('--corpus', type=Path, required=True, help='pinned KiCad Models directory')
    for name in ('prune', 'index'):
        p = sub.add_parser(name)
        p.add_argument('--out', type=Path, default=MS)
    args = parser.parse_args()
    return dict(build=build, prune=prune, index=index)[args.cmd](args)


if __name__ == '__main__':
    sys.exit(main())
