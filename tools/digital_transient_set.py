#!/usr/bin/env python3
"""Transient reference set: PULSE-driven transient decks of KiCad corpus parts.

Parts: the primary fixtures whose `.op` completed in ngspice 47
(`docs/evidence/corpus/2026-12-digital-reference/reference.jsonl`). A greedy set
cover picks parts so that every XSPICE code model, every PSpice `U` primitive
type and every source library that occurs among the candidates is covered at
least once; deterministic order (most new elements first, then fewer fixture
ports, then case ID). Further parts fill the set up to the cap: first
(library, code model) pairs not yet covered, then one part per library in
rotation.

Libraries that carry an analysis card of their own (`dig167.lib` has a `.TRAN`)
are included from a copy under `libs/` with those cards commented out, so the
deck runs exactly one analysis.

Deck from a part. The part is instantiated exactly as in the primary fixture
(`.include`, `.param`, supply sources and the `X1` line are kept; the fixture's
DC drive, feedback/load/pull-down resistors and `.op` are replaced).

Pin direction. The expanded listing of the part's text golden (the stage after
the `U` cards have been translated to `A` cards) gives every `A` card with its
code model type. A net on the `X1` line is an input when some card has it in an
input slot (per `PORT_ROLES`) and no card has it in an output or bidirectional
slot; it is an output when some card drives it (output or bidirectional slot);
a net that no card in the listing uses is unknown and is treated as an output.
`vcc_net`, `vee_net` and `0` are supplies. Inputs get PULSE sources, outputs
and unknown nets are loaded with 10 kOhm || 10 pF to ground, never driven.

Levels. 0 V to 5 V, or 0 V to 3.3 V (with the supply source set to 3.3 V) when
the part or library name or the subcircuit's comments say 3.3 V (`3V3`, `LVC`,
`LVT`, `LV`, `LCX`, `AVC`, `3.3`).

Timing. The time unit `u` is the smallest value of the 1-2-5 series that is at
least 3 times the largest delay in the expanded `.model` cards (at least 20 ns,
at most 10 us). Input `k` has period `4u` for k = 0, 1 and `(2k+2)u` capped at
`12u` for k >= 2; k = 0 and 1 rise together at `u` and fall at different times
(widths half and a quarter of the period), later inputs start at `u` plus a
quarter of `u` per `k mod 4`, so edges coincide at some times and differ at
others. Rise and fall are 1 ns. `.tran u/20 24u`; the stop time covers
six periods of the fastest input (12 transitions).

Subcommands:
  build   select parts, write decks, `decks.jsonl` (for check_trace_build.py)
          and `selection.json`
  index   write INDEX.md from the gate summary and the stored traces
"""
import argparse
import gzip
import hashlib
import json
import math
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

CORPUS_TOKEN = '__KICAD_MODELS_ROOT__'
DECK_DIR_TOKEN = '__DECK_DIR__'
ANALYSIS_CARD = re.compile(r'^\s*\.(tran|ac|dc|op|noise|tf|pz|disto|sens|four)\b', re.I)
CAP = 150
LOAD_R = '10k'
LOAD_C = '10p'
EDGE = '1n'

# Code model port slots: I input, O output, B bidirectional, P passive (a pull
# resistor: says nothing about direction). A `[...]` vector is
# one slot. XSPICE digital code model port order (icm/digital/*/ifspec.ifs).
PORT_ROLES = {
    'd_and': 'IO', 'd_nand': 'IO', 'd_or': 'IO', 'd_nor': 'IO', 'd_xor': 'IO', 'd_xnor': 'IO',
    'd_buffer': 'IO', 'd_inverter': 'IO', 'd_open_c': 'IO', 'd_open_e': 'IO',
    'd_tristate': 'IIO', 'd_pullup': 'P', 'd_pulldown': 'P', 'd_source': 'O',
    'd_dff': 'IIIIOO', 'd_jkff': 'IIIIIOO', 'd_tff': 'IIIIOO', 'd_srff': 'IIIIIOO',
    'd_dlatch': 'IIIIOO', 'd_srlatch': 'IIIIIOO', 'd_fdiv': 'IO',
    'd_ram': 'IIIO', 'd_state': 'IIIO', 'd_lut': 'IO', 'd_genlut': 'IO',
    'd_osc': 'IO', 'd_pwm': 'IO', 'd_process': 'IIIIO',
    'adc_bridge': 'IO', 'dac_bridge': 'IO', 'bidi_bridge': 'BB',
}
SUPPLY_NETS = ('0', 'vcc_net', 'vee_net')
LOW_VOLTAGE = re.compile(r'3v3|lvc|lvt|alvc|lcx|avc|lvq|(?<![a-z0-9])lv\d|(?<![a-z0-9])3\.3', re.I)
LISTING_LINE = re.compile(r'^\s*(\d+)\s*:\s*(.*)$')
SUFFIX = {'f': 1e-15, 'p': 1e-12, 'n': 1e-9, 'u': 1e-6, 'm': 1e-3, 'k': 1e3, 'meg': 1e6, 'g': 1e9}
DELAY_PARAM = re.compile(r'\b(\w*delay)\s*=\s*([0-9.]+(?:e[-+]?\d+)?)\s*([a-z]*)', re.I)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def safe_id(text):
    return re.sub(r'[^A-Za-z0-9_.-]+', '_', text)


def spice_number(text, unit):
    """Value of a SPICE number with an optional suffix (`ns`, `u`, `meg`, `s`), or None."""
    value = float(text)
    unit = unit.lower()
    for key in ('meg', 'f', 'p', 'n', 'u', 'm', 'k', 'g'):
        if unit.startswith(key):
            return value * SUFFIX[key]
    return value


# ---- expanded listing: pin directions -------------------------------------------

def listing_cards(listing):
    """Card texts of an expanded listing (`    123 : text` lines), lower case."""
    cards = []
    for line in listing.splitlines():
        m = LISTING_LINE.match(line)
        if m:
            cards.append(m.group(2).strip().lower())
    return cards


def code_model_types(cards):
    """Model name -> code model type, from the `.model name type(...)` cards."""
    models = {}
    for card in cards:
        if card.startswith('.model'):
            parts = re.split(r'[\s(]+', card, maxsplit=3)
            if len(parts) >= 3:
                models[parts[1]] = parts[2]
    return models


def a_card_slots(card):
    """(instance, [slot nets], model name) of an `A` card; vectors are one slot."""
    tokens = card.replace('[', ' [ ').replace(']', ' ] ').split()
    inst, model, body = tokens[0], tokens[-1], tokens[1:-1]
    # A lone `~` is the inversion prefix of the next net (`~net`), not a net.
    merged = []
    for tok in body:
        if merged and merged[-1] == '~':
            merged[-1] = tok
        else:
            merged.append(tok)
    body = merged
    slots, vector = [], None
    for tok in body:
        if tok == '[':
            vector = []
        elif tok == ']':
            slots.append(vector)
            vector = None
        elif vector is not None:
            vector.append(tok)
        else:
            slots.append([tok])
    return inst, slots, model


def net_roles(listing):
    """Net -> set of roles ('I', 'O', 'B') from the code model cards of a listing.

    Auto-bridge cards (`auto_adc*`, `auto_dac*`) repeat the nets of the cards
    they bridge and are skipped. Model types without a port table are reported
    in the second result.
    """
    cards = listing_cards(listing)
    models = code_model_types(cards)
    roles, unknown = {}, set()
    for card in cards:
        if not card.startswith('a') or card.startswith('auto_'):
            continue
        try:
            inst, slots, model = a_card_slots(card)
        except IndexError:
            continue
        mtype = models.get(model)
        table = PORT_ROLES.get(mtype)
        if table is None:
            unknown.add(mtype or model)
            continue
        for i, slot in enumerate(slots):
            role = table[min(i, len(table) - 1)]
            for net in slot:
                if net != 'null' and role != 'P':
                    roles.setdefault(net, set()).add(role)
    return roles, unknown


def max_delay(listing):
    """Largest `*delay` value (seconds) in the `.model` cards of a listing, or 0."""
    best = 0.0
    for card in listing_cards(listing):
        if card.startswith('.model'):
            for m in DELAY_PARAM.finditer(card):
                value = spice_number(m.group(2), m.group(3))
                if value is not None and math.isfinite(value) and value < 1.0:
                    best = max(best, value)
    return best


# ---- fixture and deck -------------------------------------------------------------

def fixture_parts(text):
    """Split a primary fixture into kept lines, the X1 nets and the part name."""
    title, kept, nets, part, supply = None, [], [], None, {}
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped:
            continue
        head = stripped.split()[0].lower()
        if title is None:
            title = stripped
        elif head.startswith(('.include', '.param', '.lib')):
            kept.append(stripped)
        elif head == 'x1':
            tokens = stripped.split()
            cut = next((i for i, t in enumerate(tokens) if t.lower() == 'params:'), len(tokens))
            nets, part = tokens[1:cut - 1], tokens[cut - 1]
            kept.append(stripped)
        elif head in ('vcc', 'vee'):
            supply[head] = stripped
            kept.append(stripped)
    return dict(title=title, kept=kept, nets=nets, part=part, supply=supply)


def level_for(name, library, comment=''):
    """3.3 V when the part, library or comment text says so, else 5 V."""
    if LOW_VOLTAGE.search(name) or LOW_VOLTAGE.search(Path(library).stem) or \
            '3.3v' in comment.lower() or '3v3' in comment.lower():
        return 3.3
    return 5.0


def one_two_five(value, floor, ceiling):
    """Smallest 1-2-5 series value >= value, clamped to [floor, ceiling]."""
    value = min(max(value, floor), ceiling)
    exp = math.floor(math.log10(value))
    for mant in (1, 2, 5, 10):
        candidate = float(f'{mant}e{exp}')
        if candidate >= value * (1 - 1e-9):
            return min(candidate, ceiling)
    return ceiling


def ns(seconds):
    """Integer nanoseconds as a SPICE number string."""
    return f'{round(seconds * 1e9)}n'


def pulse_for(k, level, unit):
    """(td, period, width) in seconds for input k; see the module docstring."""
    if k < 2:
        period = 4 * unit
        td = unit
        width = period / 2 if k == 0 else period / 4
    else:
        period = min((2 * k + 2) * unit, 12 * unit)
        td = unit + (k % 4) * unit / 4
        width = period / 2
    return td, period, width


def classify_nets(nets, roles):
    """(inputs, outputs, supplies) of the X1 nets; unknown nets count as outputs."""
    inputs, outputs, supplies, seen = [], [], [], set()
    for net in nets:
        low = net.lower()
        if low in seen:
            continue
        seen.add(low)
        if low in SUPPLY_NETS:
            supplies.append(net)
            continue
        net_role = roles.get(low, set())
        if 'O' in net_role or 'B' in net_role or not net_role:
            outputs.append(net)
        else:
            inputs.append(net)
    return inputs, outputs, supplies


def build_deck(fixture_text, listing, name, library, comment=''):
    """(deck text, info) for one part; info records the rule's decisions."""
    fx = fixture_parts(fixture_text)
    roles, unknown = net_roles(listing) if listing else ({}, set())
    inputs, outputs, supplies = classify_nets(fx['nets'], roles)
    level = level_for(name, library, comment)
    unit = one_two_five(3 * max_delay(listing or ''), 20e-9, 10e-6)
    stop = 24 * unit
    lines = [f'* Transient reference: {fx["title"].lstrip("* ").strip()}']
    for line in fx['kept']:
        head = line.split()[0].lower()
        if level == 3.3 and head == 'vcc':
            tokens = line.split()
            line = ' '.join(tokens[:3] + ['DC', '3.3'])
        lines.append(line)
    for k, net in enumerate(inputs):
        td, period, width = pulse_for(k, level, unit)
        lines.append(f'VI{k} {net} 0 PULSE(0 {level:g} {ns(td)} {EDGE} {EDGE} '
                     f'{ns(width - 1e-9)} {ns(period)})')
    for k, net in enumerate(outputs):
        lines.append(f'RL{k} {net} 0 {LOAD_R}')
        lines.append(f'CL{k} {net} 0 {LOAD_C}')
    lines.append(f'.tran {ns(unit / 20)} {ns(stop)}')
    lines.append('.end')
    info = dict(inputs=inputs, outputs=outputs, supplies=supplies, level=level,
                unit_ns=round(unit * 1e9), stop_ns=round(stop * 1e9),
                unknown_models=sorted(unknown),
                input_transitions=sum(
                    int(2 * (stop - pulse_for(k, level, unit)[0]) // pulse_for(k, level, unit)[1])
                    for k in range(len(inputs))))
    return '\n'.join(lines) + '\n', info


# ---- selection --------------------------------------------------------------------

def subckt_bodies(lib_text):
    """Upper-case subckt name -> (body lines with continuations joined, preceding comments)."""
    bodies, current, name, comments, recent = {}, None, None, '', []
    joined = []
    for raw in lib_text.splitlines():
        if raw.startswith('+') and joined:
            joined[-1] += ' ' + raw[1:].strip()
        else:
            joined.append(raw.rstrip())
    for line in joined:
        low = line.strip().lower()
        if low.startswith('.subckt'):
            tokens = line.split()
            name = tokens[1].upper() if len(tokens) > 1 else None
            current = []
            comments = ' '.join(recent[-6:])
        elif low.startswith('.ends'):
            if name:
                bodies[name] = (current, comments)
            current, name = None, None
        elif current is not None:
            current.append(line)
        elif line.startswith('*'):
            recent.append(line.lstrip('* ').strip())
        elif line.strip():
            recent = []
    return bodies


def u_types(bodies, name, depth=0, seen=None):
    """PSpice U primitive types used by a subcircuit and the subcircuits it calls."""
    seen = seen if seen is not None else set()
    if name.upper() in seen or name.upper() not in bodies or depth > 6:
        return set()
    seen.add(name.upper())
    types = set()
    for line in bodies[name.upper()][0]:
        tokens = line.split()
        if not tokens:
            continue
        first = tokens[0].lower()
        if first.startswith('u') and len(tokens) > 2 and not first.startswith('u_'):
            types.add(re.sub(r'\(.*', '', tokens[1]).lower().strip())
        elif first.startswith('x'):
            sub = next((t for t in reversed(tokens) if '=' not in t and t.lower() != 'params:'), None)
            if sub:
                types |= u_types(bodies, sub, depth + 1, seen)
    return types


def elements_of(cand):
    els = {f'lib:{cand["file"]}'}
    els.update(f'cm:{m}' for m in cand['code_models'] or {})
    els.update(f'u:{t}' for t in cand['u_types'])
    return els


def greedy_select(cands, cap=CAP):
    """Greedy cover, then fill. Returns [(cand, newly covered elements, stage)]."""
    order = sorted(cands, key=lambda c: (c['ports'], c['case_id']))
    universe = set().union(*(elements_of(c) for c in order)) if order else set()
    covered, picked, chosen = set(), [], set()

    def take(cand, new, stage):
        picked.append((cand, sorted(new), stage))
        chosen.add(cand['case_id'])
        covered.update(elements_of(cand))

    while covered != universe:
        best = max(order, key=lambda c: (len(elements_of(c) - covered), -order.index(c)))
        new = elements_of(best) - covered
        if not new:
            break
        take(best, new, 'cover')
    # Fill: libraries in rotation; in each, the part adding most (library, code
    # model) pairs not yet covered, then the part in the middle of the remainder.
    pairs = lambda c: {f'pair:{c["file"]}|{m}' for m in (c['code_models'] or {})}
    libs = sorted({c['file'] for c in order})
    per_lib = {lib: [c for c in order if c['file'] == lib and c['case_id'] not in chosen]
               for lib in libs}
    while len(picked) < cap and any(per_lib.values()):
        for lib in libs:
            if per_lib[lib] and len(picked) < cap:
                rest = per_lib[lib]
                best = max(rest, key=lambda c: (len(pairs(c) - covered), -rest.index(c)))
                gain = pairs(best) - covered
                if not gain:
                    best = rest[len(rest) // 2]
                rest.remove(best)
                take(best, gain, 'pairs' if gain else 'rotation')
    return picked


def load_candidates(reference, manifest_path, corpus, goldens):
    """Completed primary cases with fixture text, expanded listing and element data."""
    import digital_text_goldens as dtg
    manifest_path, corpus = Path(manifest_path).resolve(), Path(corpus).resolve()
    inputs = manifest_path.parent
    manifest = json.loads(manifest_path.read_text())
    by_id = {c['case_id']: c for c in manifest['cases']}
    index = {}
    for line in open(Path(goldens) / 'index.jsonl'):
        entry = json.loads(line)
        if entry['variant'] == 'primary':
            index[entry['case_id']] = entry
    lib_cache = {}
    cands = []
    for line in open(reference):
        rec = json.loads(line)
        if rec['variant'] != 'primary' or not rec['completed_op']:
            continue
        row = by_id[rec['case_id']]
        fx = next(f for f in row['fixtures'] if f['variant'] == 'primary')
        asset = inputs / fx['assets']['netlist']['path']
        text = asset.read_text()
        if sha256(text.encode()) != fx['assets']['netlist']['sha256']:
            raise SystemExit(f'asset hash mismatch: {asset}')
        file = rec['file']
        if file not in lib_cache:
            lib_cache[file] = subckt_bodies((corpus / file).read_text(errors='replace'))
        bodies = lib_cache[file]
        entry = index.get(rec['case_id'])
        listing = dtg.read_blob(Path(goldens), entry['expand']) if entry and entry.get('expand') else ''
        fxp = fixture_parts(text)
        cands.append(dict(
            case_id=rec['case_id'], file=file, name=rec['name'], category=rec['category'],
            code_models=rec['code_models'], fixture=text, listing=listing,
            ports=len(fxp['nets']), u_types=sorted(u_types(bodies, rec['name'])),
            comment=bodies.get(rec['name'].upper(), ([], ''))[1]))
    return cands


def deck_id(cand):
    return f'{safe_id(cand["name"])}_{cand["case_id"][len("case-v1-"):][:8]}'


def build(args):
    cands = load_candidates(args.reference, args.manifest, args.corpus, args.goldens)
    picked = greedy_select(cands, args.cap)
    out = Path(args.out)
    decks = out / 'decks'
    decks.mkdir(parents=True, exist_ok=True)
    selection, deck_list, stripped = [], [], {}
    for cand, new, stage in picked:
        deck, info = build_deck(cand['fixture'], cand['listing'], cand['name'], cand['file'],
                                cand['comment'])
        lib_text = (Path(args.corpus) / cand['file']).read_text(errors='replace')
        if any(ANALYSIS_CARD.match(l) for l in lib_text.splitlines()):
            # A library with an analysis card of its own would run a second
            # analysis after ours; the deck includes a copy without those cards.
            if cand['file'] not in stripped:
                libs = out / 'libs'
                libs.mkdir(parents=True, exist_ok=True)
                name = safe_id(Path(cand['file']).stem) + '.no_analysis.lib'
                (libs / name).write_text(''.join(
                    f'* removed by digital_transient_set.py: {l}\n' if ANALYSIS_CARD.match(l)
                    else l + '\n' for l in lib_text.splitlines()))
                stripped[cand['file']] = name
            deck = deck.replace(f'"{CORPUS_TOKEN}/{cand["file"]}"',
                                f'"{DECK_DIR_TOKEN}/../libs/{stripped[cand["file"]]}"')
            info['library_copy'] = stripped[cand['file']]
        did = deck_id(cand)
        path = decks / f'{did}.cir'
        path.write_text(deck)
        deck_list.append(dict(id=did, deck=str(path.resolve())))
        selection.append(dict(
            id=did, case_id=cand['case_id'], part=cand['name'], library=cand['file'],
            category=cand['category'], code_models=cand['code_models'],
            u_types=cand['u_types'], stage=stage, covers=new, deck_sha256=sha256(deck.encode()),
            **info))
        print(f'{did:<48} {stage:<8} {cand["file"]:<40} covers: {", ".join(new) or "-"}')
    (out / 'decks.jsonl').write_text(''.join(json.dumps(d) + '\n' for d in deck_list))
    (out / 'selection.json').write_text(json.dumps(selection, indent=1) + '\n')
    universe = set().union(*(elements_of(c) for c in cands))
    covered = set().union(*(elements_of(c) for c, _, _ in picked))
    print(f'{len(picked)} parts from {len(cands)} candidates; covered {len(covered)} of '
          f'{len(universe)} elements (libraries, code models, U types)')
    return 0


# ---- index ------------------------------------------------------------------------

def write_gzip(path, data):
    """Reproducible gzip: no file name and no time stamp in the header."""
    with open(path, 'wb') as fh, gzip.GzipFile(filename='', mode='wb', fileobj=fh,
                                               mtime=0) as gz:
        gz.write(data)


def trace_stats(trace_gz):
    """(event transitions, accepted steps, rejected steps, records) from a stored trace."""
    transitions = accepted = rejected = records = 0
    with gzip.open(trace_gz, 'rt') as fh:
        for line in fh:
            records += 1
            if line.startswith('{"r":"history"'):
                for node in json.loads(line)['nodes']:
                    transitions += sum(1 for e in node['entries'] if not e['op'])
            elif line.startswith('{"r":"tran_step"'):
                outcome = json.loads(line)['outcome']
                if outcome in ('accept', 'first'):
                    accepted += 1
                else:
                    rejected += 1
    return transitions, accepted, rejected, records


ERROR_MARKERS = ('aborted', 'timestep too small', 'singular matrix', 'no convergence',
                 'fatal', 'segmentation')


def raw_end_time(raw):
    """(points, last time) of a normalized binary real raw file, or None."""
    marker = raw.find(b'Binary:\n')
    if marker < 0:
        return None
    header = raw[:marker].decode('latin-1')
    nvars = int(re.search(r'No\. Variables:\s*(\d+)', header).group(1))
    data = raw[marker + len(b'Binary:\n'):]
    points = len(data) // (8 * nvars)
    if points == 0:
        return 0, 0.0
    return points, struct.unpack_from('<d', data, (points - 1) * 8 * nvars)[0]


def outcome_of(result, stdout, stderr, end_time=None, stop=None):
    """ngspice 47 outcome class of one gate result.

    `completed`: exit 0, raw written, last time point at the stop time.
    `completed, definition errors`: the same with `ERROR` lines on stderr (the
    library's logic expressions that ngspice 47 does not parse).
    """
    status = result['status']
    if status == 'timeout':
        return 'timeout'
    if status != 0:
        return f'exit {status}'
    if result['raw_sha256'] is None:
        return 'no raw file'
    text = stdout + stderr
    for marker in ERROR_MARKERS:
        if marker in text.lower():
            line = next(l for l in text.splitlines() if marker in l.lower())
            return f'error: {line.strip()[:80]}'
    if end_time is not None and stop is not None and end_time < stop * (1 - 1e-6):
        return f'incomplete: stopped at {end_time * 1e9:.4g} ns of {stop * 1e9:.4g} ns'
    return 'completed, definition errors' if 'ERROR' in stderr else 'completed'


def index(args):
    out = Path(args.out)
    selection = {s['id']: s for s in json.loads((out / 'selection.json').read_text())}
    summary = json.loads(Path(args.summary).read_text())
    goldens = out / 'goldens'
    rows = []
    for result in summary['results']:
        sel = selection[result['id']]
        stem = goldens / safe_id(result['id'])
        read = lambda ext: Path(f'{stem}.{ext}').read_text(errors='replace') \
            if Path(f'{stem}.{ext}').exists() else ''
        trans, acc, rej, recs = trace_stats(Path(f'{stem}.trace.jsonl.gz'))
        raw_path = Path(f'{stem}.raw')
        end = None
        if raw_path.exists():
            raw = raw_path.read_bytes()
            end = raw_end_time(raw)
            write_gzip(Path(f'{stem}.raw.gz'), raw)
            raw_path.unlink()
        elif Path(f'{stem}.raw.gz').exists():
            end = raw_end_time(gzip.open(f'{stem}.raw.gz').read())
        rows.append(dict(sel=sel, result=result, outcome=outcome_of(
            result, read('stdout'), read('stderr'), end[1] if end else None,
            sel['stop_ns'] * 1e-9), transitions=trans, accepted=acc,
            rejected=rej, records=recs, points=end[0] if end else 0))
    (out / 'index.json').write_text(json.dumps([dict(
        id=r['sel']['id'], part=r['sel']['part'], library=r['sel']['library'],
        outcome=r['outcome'], status=r['result']['status'], transitions=r['transitions'],
        accepted=r['accepted'], rejected=r['rejected'], trace_records=r['records'],
        raw_points=r['points'],
        identity_pass=r['result']['pass'], deck_sha256=r['sel']['deck_sha256'])
        for r in rows], indent=1) + '\n')
    passed = sum(r['result']['pass'] for r in rows)
    lines = ['# Transient reference set',
             '',
             'ngspice 47 transient runs of PULSE-driven corpus parts (generator: '
             '`tools/digital_transient_set.py`, rule in its docstring). Decks are in `decks/`, '
             'goldens in `goldens/` (`.trace.jsonl.gz`, `.history.jsonl.gz`, `.raw.gz` normalized '
             'raw, `.stdout`, `.stderr`, `.invocation.json`). Decks carry `__KICAD_MODELS_ROOT__` '
             'for the pinned corpus directory and `__DECK_DIR__` for the deck\'s directory (`libs/` holds '
             'the copy of a library without its own analysis card). `selection.json` lists what '
             'each deck covers; `index.json` has the numbers of this table.',
             '',
             f'{len(rows)} decks; identity gate passed {passed}/{len(rows)}; '
             f'{sum(r["outcome"].startswith("completed") for r in rows)} completed in ngspice 47 '
             f'({sum(r["outcome"] == "completed, definition errors" for r in rows)} of them with '
             f'definition errors on stderr), '
             f'{sum(not r["outcome"].startswith("completed") for r in rows)} did not (status-parity cases).',
             '',
             '| Part | Library | Code models | U types | Inputs / outputs | ngspice 47 | '
             'Event transitions | Accepted | Rejected |',
             '|---|---|---|---|---:|---|---:|---:|---:|']
    for r in sorted(rows, key=lambda r: (r['sel']['library'], r['sel']['part'], r['sel']['id'])):
        sel = r['sel']
        models = ', '.join(sorted(sel['code_models'] or {})) or '-'
        utypes = ', '.join(sel['u_types']) or '-'
        lines.append(f'| {sel["part"]} | {sel["library"]} | {models} | {utypes} | '
                     f'{len(sel["inputs"])} / {len(sel["outputs"])} | {r["outcome"]} | '
                     f'{r["transitions"]} | {r["accepted"]} | {r["rejected"]} |')
    (out / 'INDEX.md').write_text('\n'.join(lines) + '\n')
    print(f'{len(rows)} decks, {passed} passed identity, '
          f'{sum(not r["outcome"].startswith("completed") for r in rows)} not completed')
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='cmd', required=True)
    b = sub.add_parser('build')
    b.add_argument('--reference', type=Path, required=True)
    b.add_argument('--manifest', type=Path, required=True)
    b.add_argument('--corpus', type=Path, required=True)
    b.add_argument('--goldens', type=Path, required=True, help='text goldens directory')
    b.add_argument('--out', type=Path, required=True)
    b.add_argument('--cap', type=int, default=CAP)
    i = sub.add_parser('index')
    i.add_argument('--out', type=Path, required=True)
    i.add_argument('--summary', type=Path, required=True)
    args = parser.parse_args()
    return build(args) if args.cmd == 'build' else index(args)


if __name__ == '__main__':
    sys.exit(main())
