#!/usr/bin/env python3
"""Parity accounting for a finished corpus run.

Inputs: a finished corpus run (cases/*/*/comparison.json and fixture.cir), the
output of tools/reference_stability.py for that run, and an optional list of
proven ngspice 47 defects. Nothing is simulated here.

A compared fixture is one where both simulators produced an operating point
(MATCH or MISMATCH), or where only ngspice 47 did (NG_ONLY) and no rejection
criterion below explains it; such an NG_ONLY fixture counts as a failure. The
report gives MATCH / compared per variant over:

  all       every compared fixture;
  stable    compared fixtures whose reference result is STABLE under
            reference_stability.py and that belong to no listed defect;
  unstable  compared fixtures whose reference result is UNSTABLE;
  defect:X  compared fixtures that belong to listed 47 defect X. Membership is
            static: a card reachable from the fixture matches the defect's
            pattern, whatever the fixture's outcome.

Fixtures where only ngspice 47 produced a result (NG_ONLY) are split by the
static criteria in CRITERIA. Each names an input construct that neospice
rejects with an UnsupportedInputError because it does not implement the
feature (src/parser/netlist_parser.cpp, src/devices/mosfet_common.cpp). Any
NG_ONLY fixture no criterion explains is listed by name. The criteria read
only the deck and library text.
"""
import argparse
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import re
import sys

import digital_scope
from digital_scope import (Definition, Scanner, _definition_includes, _top_levels, directive_filename,
                           is_instance_name, logical_cards, x_subckt_name)

CRITERIA = {
    'xspice-code-models-v1':
        'An A instance whose last token names a visible .model card. neospice implements no '
        'XSPICE code models and rejects every such card.',
    'unimplemented-device-types-v1':
        'An N, P, U or Y instance one of whose tokens names a visible .model card. ngspice 47 '
        'builds these device types (inppas2.c); neospice does not implement them.',
    'unimplemented-model-selection-v1':
        'An M instance whose model is an NMOS/PMOS card that, after the PSpice-mode level remap '
        'of inpcompat.c (LEVEL=6/7 to BSIM3v32, LEVEL=8 to BSIM4v5), selects an ngspice 47 '
        'device neospice lacks: BSIM3 (LEVEL 8/49) VERSION 3.0/3.1, BSIM4 (LEVEL 14/54) VERSION '
        '4.0-4.6, HiSIM_HV (LEVEL 73) VERSION 1.1/1.2, or LEVEL 6 (outside PSpice mode), 55, 56, '
        '57 or 60.',
    'switch-control-not-v-source-v1':
        'A W instance whose controlling name is an E, H or B instance in the same scope. '
        'neospice supports only a V source as W control.',
    'device-head-separators-v1':
        'An E, F, G or H card whose POLY reading by MIFgettok (enhtrans.c needs_translating, '
        'after the inp_poly_2g6_compat insertion) and fourth white-space field after the name '
        'and output nodes disagree; or a top-level R, '
        'C, L or model-device card whose name or node fields, read as ngspice 47 INPgetNetTok '
        'reads them, put zero or several fields in one white-space token, and whose model no '
        'card with one field per head token names (47 then finds the model by white-space '
        'tokens, inp_rem_unused_models). An S or W card with a PSpice VSWITCH or ISWITCH model '
        'that becomes a code model is exempt.',
    'voltage-source-rf-port-v1':
        'A V instance with a PORTNUM, PWR or FREQ parameter token after its nodes. ngspice 47 '
        'builds an RF port (or replaces the waveform by the port source); neospice does not '
        'implement RF ports.',
    'temperature-expression-model-v1':
        'An instance whose model gives LEVEL, T_MEASURED, T_ABS, T_REL_GLOBAL or T_REL_LOCAL as '
        'an expression of TEMPER, or an O instance whose LTRA model has any TEMPER expression. '
        'neospice evaluates neither.',
}
SCOPE_NOTE = ('Each criterion holds when the expanded subcircuit hierarchy of the fixture (the deck, '
              'the files it includes, and every subcircuit body reachable through X instances) has '
              'such a card. The tests read only the input netlist and library text, with the '
              'PSpice compatibility mode the corpus runs ngspice 47 in (psa).')
_RF_PORT_PARAM = re.compile(r'(?i)^(portnum|pwr|freq)(=|$)')
_LEVEL = re.compile(r'(?i)\blevel\s*=?\s*([0-9]+)')
_TEMPER_SELECTOR = re.compile(r'(?i)\b(level|t_measured|t_abs|t_rel_global|t_rel_local)\s*=\s*\{[^}]*\btemper\b')
_TEMPER = re.compile(r'(?i)\{[^}]*\btemper\b')
_VERSION = re.compile(r'(?i)\bversion\s*=?\s*[\'"]?([^\s,)=\'"]+)')


def implementation_sha256():
    return hashlib.sha256(Path(__file__).read_bytes()).hexdigest()


class ModelScanner(Scanner):
    """digital_scope.Scanner that also keeps each .model card's text."""

    def parse(self, text, base, source, depth=0, stack=()):
        root = Definition(None, None, source)
        current = root
        for number, tokens, line in logical_cards(text):
            head = tokens[0].lower()
            if head == '.subckt' and len(tokens) > 1:
                child = Definition(tokens[1].lower(), current, source)
                current.children.setdefault(child.name, []).append(child)
                current = child
            elif head == '.ends':
                if current.parent is not None:
                    current = current.parent
            elif head in ('.include', '.inc', '.lib') and len(tokens) > 1:
                name = directive_filename(line)
                target = self._locate(name, Path(base)) if name else None
                if target is None:
                    continue
                included = self.file_root(target, depth + 1, stack)
                if included is not None:
                    current.includes.append(included)
            elif head == '.model' and len(tokens) > 2:
                kind = tokens[2].split('(', 1)[0].lower()
                current.models[tokens[1].lower()] = (kind, line)
            elif not head.startswith('.'):
                current.cards.append((source, number, tokens))
        return root


# INPgetNetTok head fields per device letter (inp2*.c); the bool is True for a card
# that names a model. src/parser/netlist_parser.cpp read_device_card_heads.
_HEAD_FIELDS = {**{c: (3, False) for c in 'rclvibegfhk'}, 't': (5, False),
                'd': (4, True), 'q': (6, True), 'j': (4, True), 'z': (4, True), 'u': (4, True),
                'w': (4, True), 's': (5, True), 'o': (5, True), 'y': (5, True), 'm': (8, True)}
_MIF_SPECIAL = '<>[]~%'


def _head_field(t, p, mif=False):
    """One field of token t from p on, read by INPgetNetTok (inpgtok.c:150-232) or by
    MIFgettok (mifutil.c:62-135), and the position past what the reader gobbles."""
    while p < len(t) and t[p] in '=(),':
        p += 1
    if p >= len(t):
        return '', p
    b = e = p
    if not mif:
        while e < len(t) and t[e] not in '=,)\r':
            e += 1
        e = max(e, b + 1)
        p = e
        while p < len(t) and t[p] in ',=':
            p += 1
    else:
        if t[e] in _MIF_SPECIAL:
            e += 1
        else:
            while e < len(t) and t[e] not in '=(),' and t[e] not in _MIF_SPECIAL:
                e += 1
        p = e
        while p < len(t) and t[p] in '=(),':
            p += 1
    return t[b:e], p


def net_tok_head(tokens, fields, mif=False, names_model=None):
    """(head tokens, split) as read_net_tok_head reads the first `fields` fields."""
    out, got, i, stopped, split = [], 0, 0, False, False
    while i < len(tokens) and got < fields and not stopped:
        t = tokens[i]
        i += 1
        if names_model and got > 0 and ('=' in t or t.startswith('{')):
            i -= 1
            break
        if t.startswith('{'):
            out.append(t)
            got += 1
            continue
        p = here = 0
        while got < fields:
            before = p
            field, p = _head_field(t, p, mif)
            if not field:
                break
            if names_model and got > 0 and names_model(field):
                p, stopped = before, True
                break
            out.append(field)
            got += 1
            here += 1
        if stopped and here == 0:
            i -= 1
            break
        rest = t[p:]
        if stopped:
            rest = rest.lstrip('=(),')
        if rest.strip(')') == '':
            rest = ''
        if rest:
            out.append(rest)
        if here != 1 or rest:
            split = True
    return out + tokens[i:], split


def _nexttok(s, p, noparens=False):
    """string.c nexttok / nexttok_noparens: the position after one token, or None."""
    if p is None:
        return None
    while p < len(s) and s[p].isspace():
        p += 1
    if p >= len(s):
        return None
    paren = 0
    while p < len(s) and not s[p].isspace():
        if noparens and s[p] in '(),':
            break
        if s[p] == '(':
            paren += 1
        elif s[p] == ')':
            paren -= 1
        elif s[p] == ',' and paren < 1:
            break
        p += 1
    while p < len(s) and (s[p].isspace() or s[p] in (',()' if noparens else ',')):
        p += 1
    return p


def poly_2g6(tokens):
    """tokens with "poly(1)" inserted where inp_poly_2g6_compat (inpcom.c:9793) inserts
    it (src/parser/netlist_parser.cpp poly_2g6). A FREQ card is not handled here."""
    letter = tokens[0][0].lower()
    joined = ' '.join(tokens)
    braced, quote = [], False
    for c in joined:
        if c == "'":
            braced.append('}' if quote else '{')
            quote = not quote
        else:
            braced.append(c)
    s = re.sub(r'\s*=\s*', '=', re.sub(r'\s+', ' ', ''.join(braced)))
    p = _nexttok(s, _nexttok(s, _nexttok(s, 0, True), True), True)
    if p is None or any(s[p:].lower().startswith(k) for k in (
            'poly', 'value', 'vol', 'table', 'laplace', 'cur', 'vccs', 'vcvs', 'ccvs', 'cccs')):
        return tokens
    if letter in 'eg':
        p = _nexttok(s, _nexttok(s, p, True), True)
        if p is None or s[p:].lower().startswith('table'):
            return tokens
    else:
        p = _nexttok(s, p)
    if p is None:
        return tokens
    if s[p:p + 1] == '{':
        depth = 0
        while p < len(s):
            depth += {'{': 1, '}': -1}.get(s[p], 0)
            if depth == 0:
                break
            p += 1
        p = len(s) if p >= len(s) else p + 1
        while p < len(s) and s[p].isspace():
            p += 1
    else:
        p = _nexttok(s, p)
    if p is None or p >= len(s) or s[p:].lower().startswith(('ic=', 'm=')):
        return tokens
    q = _nexttok(joined, _nexttok(joined, _nexttok(joined, 0)))
    q = len(joined) if q is None else q
    out, start = [], 0
    inserted = False
    for t in tokens:
        end = start + len(t)
        if not inserted and q <= start:
            out.append('poly(1)')
            inserted = True
        if not inserted and q < end:
            out += [t[:q - start], t[q - start:], 'poly(1)']
            out[-2], out[-1] = out[-1], out[-2]
            inserted = True
        else:
            out.append(t)
        start = end + 1
    if not inserted:
        out.append('poly(1)')
    return out


_FREQ = re.compile(r'(?i)\bfreq\b')


def mif_poly_card(tokens, body=False):
    """True when the fourth MIFgettok field is a prefix of "poly" and the card has more than
    6 (E, G) or 5 (F, H) MIFgettok fields (enhtrans.c:164-226). In a body the field is read
    after expansion, where a node has the instance prefix, so only "poly" itself counts."""
    n, has_poly = 0, False
    for t in tokens:
        p = 0
        while True:
            field, p = _head_field(t, p, mif=True)
            if not field:
                break
            if n == 3:
                f = field.lower()
                has_poly = f == 'poly' if body else 'poly'.startswith(f)
            n += 1
    return has_poly and n > (6 if tokens[0][0].lower() in 'eg' else 5)


def pspice_code_model_switch(model, letter):
    """pspice_compat (inpcompat.c:1176-1420) turns this S or W card into an A card."""
    kind, text = model
    text = re.sub(r'\s+', '', text.lower())
    if letter == 's':
        return kind.startswith('vswitch') and 'vt=' not in text and 'vh=' not in text and (
            'von=' in text or 'voff=' in text)
    return kind.startswith('iswitch') and 'it=' not in text and 'ih=' not in text and (
        'ion=' in text or 'ioff=' in text)


def net_tok_name(tok):
    """The name INPgetNetTok reads from one token (src/parser/tokenizer.hpp inp_net_tok_name)."""
    field, _ = _head_field(tok, 0)
    return field or tok


def model_selection_gap(kind, text, psa=True):
    """Name of the ngspice 47 device a MOS card selects that neospice lacks, else None."""
    if kind not in ('nmos', 'pmos'):
        return None
    m = _LEVEL.search(text)
    level = int(m[1]) if m else 1
    if psa and level in (6, 7):
        return None                       # level=8 version=3.2.4: BSIM3v32
    if psa and level == 8:
        return 'BSIM4v5 (PSpice LEVEL=8)'  # level=14 version=4.5.0
    v = _VERSION.search(text)
    version = v[1] if v else 'default'
    if level in (8, 49):
        return {'3.0': 'BSIM3v0', '3.1': 'BSIM3v1'}.get(version[:3])
    if level in (14, 54):
        if version[:3] in ('4.0', '4.1', '4.2', '4.3', '4.4', '4.5'):
            return 'BSIM4v5'
        return 'BSIM4v6' if version[:3] == '4.6' else None
    if level == 73:
        return 'HiSIM_HV 1.x' if version[:3] in ('1.1', '1.2') else None
    if level in (55, 56, 57, 60) or (level == 6 and not psa):
        return f'LEVEL={level}'
    return None


def reachable_rejections(root, psa=True, defect_patterns=None):
    """{criterion id: [evidence]} for every criterion with a reachable card, and the
    defect ids (from defect_patterns, {id: compiled regex}) whose pattern a reachable card matches."""
    tops = _top_levels(root)
    global_defs, global_models = {}, {}
    for top in tops:
        for name, defs in top.children.items():
            global_defs.setdefault(name, []).extend(defs)
        for name, model in top.models.items():
            global_models.setdefault(name, model)

    def lookup(scope, name, attr, fallback):
        node = scope
        while node is not None and node.name is not None:
            table = getattr(node, attr)
            if name in table:
                return table[name]
            node = node.parent
        return fallback.get(name)

    found, defects = {}, set()
    patterns = defect_patterns or {}

    def hit(criterion, **evidence):
        rows = found.setdefault(criterion, [])
        if len(rows) < 5:
            rows.append(evidence)

    def resolve(scope, token):
        return lookup(scope, net_tok_name(token).lower(), 'models', global_models)

    named, split_cards = set(), []

    def device_head(scope, source, number, tokens, letter):
        fields, model_card = _HEAD_FIELDS.get(letter, (1, True))
        if letter in 'efgh':
            if not (letter in 'eg' and _FREQ.search(' '.join(tokens))):
                tokens = poly_2g6(tokens)
            poly = mif_poly_card(tokens, body=scope.name is not None)
            head, split = net_tok_head(tokens, 3, mif=poly)
            fourth = head[3].lower().lstrip('=(),') if len(head) > 3 else ''
            if poly != fourth.startswith('poly'):
                hit('device-head-separators-v1', source=source, line=number,
                    instance=tokens[0], reason='POLY' if poly else 'not POLY')
                return
            if not poly and letter in 'fh':
                head, split = net_tok_head(tokens, 4)
            model_card = False
        else:
            head, split = net_tok_head(tokens, fields, names_model=(
                (lambda f: resolve(scope, f) is not None) if model_card else None))
        # A subcircuit body card reaches INP2x after translate() has rewritten
        # its fields with gettok_node, one field per token.
        if scope.name is not None:
            split = False
        if not split:
            named.update(id(m) for m in (resolve(scope, t) for t in tokens[1:]) if m is not None)
        elif model_card or letter in 'rcl':
            model_token = next((t for t in head[1:] if resolve(scope, t) is not None), None)
            if model_token is not None:
                split_cards.append((source, number, tokens[0], letter, model_token,
                                    resolve(scope, model_token)))

    queue = list(tops)
    for top in tops:
        queue.extend(_definition_includes(top))
    seen = set()
    while queue:
        scope = queue.pop(0)
        if id(scope) in seen:
            continue
        seen.add(id(scope))
        if scope.name is not None:
            queue.extend(_definition_includes(scope))
        names = {tokens[0].lower() for _, _, tokens in scope.cards}
        for source, number, tokens in scope.cards:
            letter = tokens[0][0].lower()
            if patterns:
                text = ' '.join(tokens)
                defects.update(d for d, rx in patterns.items() if rx.search(text))
            if letter.isalpha() and letter not in 'ax':
                device_head(scope, source, number, tokens, letter)
            if letter != 'x' and not is_instance_name(tokens[0]):
                continue
            if letter != 'x':
                for token in tokens[1:]:
                    model = lookup(scope, token.lower(), 'models', global_models)
                    if model is None:
                        continue
                    if _TEMPER_SELECTOR.search(model[1]) or (
                            letter == 'o' and model[0] == 'ltra' and _TEMPER.search(model[1])):
                        hit('temperature-expression-model-v1', source=source, line=number,
                            instance=tokens[0], model=token)
                    break
            if letter == 'v' and any(_RF_PORT_PARAM.match(t) for t in tokens[3:]):
                hit('voltage-source-rf-port-v1', source=source, line=number, instance=tokens[0])
            if letter == 'w' and len(tokens) >= 4 and tokens[3][0].lower() in 'ehb' \
                    and tokens[3].lower() in names:
                hit('switch-control-not-v-source-v1', source=source, line=number,
                    instance=tokens[0], control=tokens[3])
            if letter == 'x':
                name = x_subckt_name(tokens)
                if name is not None:
                    queue.extend(lookup(scope, name, 'children', global_defs) or [])
            elif letter == 'a' and len(tokens) >= 2:
                model = lookup(scope, tokens[-1].lower(), 'models', global_models)
                if model is not None:
                    hit('xspice-code-models-v1', source=source, line=number, instance=tokens[0],
                        model=tokens[-1], model_type=model[0])
            elif letter in 'npuy':
                for token in tokens[1:]:
                    model = lookup(scope, token.lower(), 'models', global_models)
                    if model is not None:
                        hit('unimplemented-device-types-v1', source=source, line=number,
                            instance=tokens[0], model=token, model_type=model[0])
                        break
            elif letter == 'm':
                for token in tokens[4:9]:
                    model = lookup(scope, token.lower(), 'models', global_models)
                    if model is None:
                        continue
                    gap = model_selection_gap(model[0], model[1], psa)
                    if gap:
                        hit('unimplemented-model-selection-v1', source=source, line=number,
                            instance=tokens[0], model=token, selects=gap)
                    break
    for source, number, instance, letter, token, model in split_cards:
        if id(model) in named:
            continue
        if letter in 'sw' and psa and pspice_code_model_switch(model, letter):
            continue
        hit('device-head-separators-v1', source=source, line=number, instance=instance,
            model=token, reason='model named by white-space tokens only')
    return found, defects


def load_defects(path):
    """Defect list: JSON [{defect_id, citation, pattern}]. A fixture belongs to a defect when a
    card reachable from it matches the pattern (Python regex), whatever the fixture's outcome."""
    if path is None:
        return {}, []
    entries = json.loads(Path(path).read_text())
    return {e['defect_id']: re.compile(e['pattern']) for e in entries}, entries


def rate(match, total):
    return dict(match=match, compared=total, parity=(match / total if total else None))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('run', type=Path)
    parser.add_argument('--refstab', type=Path, required=True, help='reference_stability.py output directory')
    parser.add_argument('--defects', type=Path, help='JSON list of proven ngspice 47 defects')
    parser.add_argument('--corpus-root', type=Path)
    parser.add_argument('--assets-root', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--jobs', type=int, default=8)
    args = parser.parse_args()

    stability = {}
    for line in (args.refstab / 'fixtures.jsonl').read_text().splitlines():
        row = json.loads(line)
        stability[(row['case_id'], row['variant'])] = row['state']
    defect_patterns, defect_entries = load_defects(args.defects)
    scanner = ModelScanner(args.corpus_root, args.assets_root)

    def classify(path):
        record = json.loads(path.read_text())
        key = (record['case_id'], record['variant'])
        row = dict(case_id=record['case_id'], variant=record['variant'], status=record['status'],
                   identity=record.get('identity'), stability=stability.get(key, 'MISSING'),
                   rejections={}, defect=None)
        deck = path.parent / 'fixture.cir'
        if deck.exists():
            row['rejections'], defects = reachable_rejections(
                scanner.parse(deck.read_text(errors='replace'), deck.parent, 'deck'),
                defect_patterns=defect_patterns)
            row['defect'] = ','.join(sorted(defects)) or None
        return row

    paths = sorted(args.run.resolve().glob('cases/*/*/comparison.json'))
    with ThreadPoolExecutor(args.jobs) as pool:
        rows = list(pool.map(classify, paths, chunksize=64))

    report = dict(run=str(args.run.resolve()), refstab=str(args.refstab.resolve()),
                  criteria=dict(CRITERIA), scope_note=SCOPE_NOTE, sha256=implementation_sha256(),
                  digital_scope_sha256=digital_scope.implementation_sha256(),
                  defects=defect_entries, variants={})
    for variant in sorted({r['variant'] for r in rows}):
        vrows = [r for r in rows if r['variant'] == variant]
        statuses = Counter(r['status'] for r in vrows)
        # A fixture 47 solves and neospice does not, with no rejection criterion, is a failure.
        compared = [r for r in vrows if r['status'] in ('MATCH', 'MISMATCH') or
                    (r['status'] == 'NG_ONLY' and not r['rejections'])]
        missing = [r for r in compared if r['stability'] == 'MISSING']
        if missing:
            sys.exit(f'{variant}: {len(missing)} compared fixtures have no reference_stability row')
        buckets = defaultdict(list)
        for r in compared:
            buckets[f"defect:{r['defect']}" if r['defect'] else 'stable' if r['stability'] == 'STABLE'
                    else 'unstable' if r['stability'] == 'UNSTABLE' else r['stability'].lower()].append(r)
        ng_only = [r for r in vrows if r['status'] == 'NG_ONLY']
        unexplained = [r for r in ng_only if not r['rejections']]
        by_criterion = Counter(c for r in ng_only for c in r['rejections'])
        hits = Counter((c, r['status']) for r in vrows for c in r['rejections'])
        compared_hits = [dict(case_id=r['case_id'], identity=r['identity'], status=r['status'],
                              rejections=r['rejections']) for r in compared if r.get('rejections')]
        nmatch = lambda rs: sum(r['status'] == 'MATCH' for r in rs)
        report['variants'][variant] = dict(
            status_counts=dict(sorted(statuses.items())),
            parity_all=rate(nmatch(compared), len(compared)),
            parity_by_bucket={k: rate(nmatch(v), len(v)) for k, v in sorted(buckets.items())},
            criterion_hits_by_status={f'{c} {st}': n for (c, st), n in sorted(hits.items())},
            compared_fixtures_with_criterion_hits=compared_hits,
            failures=[dict(bucket=k, status=r['status'], case_id=r['case_id'], identity=r['identity'],
                           defect=r['defect'])
                      for k, v in sorted(buckets.items()) for r in v if r['status'] != 'MATCH'],
            ng_only=dict(total=len(ng_only), explained=len(ng_only) - len(unexplained),
                         by_criterion=dict(sorted(by_criterion.items())),
                         unexplained=[dict(case_id=r['case_id'], identity=r['identity']) for r in unexplained]))
    args.output.write_text(json.dumps(report, indent=2, default=str) + '\n')
    for variant, v in report['variants'].items():
        print(variant, 'all', v['parity_all'])
        for k, b in v['parity_by_bucket'].items():
            print(' ', k, b)
        print('  NG_ONLY', v['ng_only']['total'], v['ng_only']['by_criterion'],
              'unexplained', len(v['ng_only']['unexplained']))
        print('  criterion hits', v['criterion_hits_by_status'])


if __name__ == '__main__':
    main()
