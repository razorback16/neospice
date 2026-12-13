#!/usr/bin/env python3
"""Static corpus scope criterion: does a fixture depend on PSpice digital interface devices?

In PSpice compatibility mode neospice translates PSpice digital primitives (`U`
cards) to XSPICE code models as ngspice 47 does and runs the `.op` in its event
engine, so a fixture with them is compared like any other. It has no PSpice
digital interface devices (`N`/`O` cards with `DGTLNET=`, which ngspice 47 does
not simulate either; `has_digital_net_attribute` in
src/parser/netlist_parser.cpp). This module decides, from the fixture deck and
the library files it includes and without running either simulator, whether a
fixture's expanded subcircuit hierarchy contains such a device. Corpus tools
use the answer to report the fixture as out of scope rather than as a
comparison outcome.

Criterion `pspice-digital-interface-v2`. A fixture is out of scope when a card
that is reachable from its top level is a PSpice digital interface device: an
`N` or `O` instance with a `DGTLNET=` attribute.

A PSpice digital primitive (a `U` instance whose second token, after any
`(...)` argument list, is a keyword in `PRIMITIVES`) is not part of the
criterion. It is reported as `pspice_digital`, with its evidence, so that
corpus tools can count the fixtures that reach one.

The keyword set and the instance-name rule are the ones neospice uses. They
reject vendor prose that merely starts with a `u`, `n` or `o`.

"Reachable" means that the card is at the top level of the deck or of an
included file, or in the body of a subcircuit that a reachable `X` card
instantiates. Subcircuit names resolve from the instantiating definition
outward through its enclosing definitions to the top level. Every same-named
definition in the nearest scope that has one is followed. An X card's port
count is not checked: a fixture whose generated X card names a digital
subcircuit with too few ports still targets that subcircuit, even though
neospice skips such an instance with a warning. Cards in a
definition that nothing instantiates do not count: a library that has digital
subcircuits does not make its analog siblings digital.

The scan expands `.include`/`.inc` and `.lib FILE [SECTION]` (the whole file;
ngspice 47 in `ngbehavior=psa` reads every `.lib` as `.inc`). A one-argument
`.lib NAME` is a file inclusion when the file exists next to the including
file and otherwise a section marker. Cards are logical lines: comment lines
are dropped, `+` continuations are joined and text after `;` is ignored.

XSPICE `A` instances with digital code models (`d_nand`, `adc_bridge`, ...)
are *not* part of this criterion either. They are reported separately as
`xspice_digital` so they remain visible in the comparison accounting.
"""
import hashlib
import re
from pathlib import Path

CRITERION_ID = 'pspice-digital-interface-v2'
CRITERION = (
    'A fixture is out of scope when its expanded subcircuit hierarchy (the deck, '
    'the files it includes, and every subcircuit body reachable through X instances) '
    'contains a PSpice digital interface device (an N or O instance with a DGTLNET= '
    'attribute). PSpice digital primitives (U instances) are compared and are not part '
    'of the criterion. A case is out of scope when any of its planned fixtures is. The '
    'test reads only the input netlist and library text; no simulator outcome is used.')

# The documented PSpice primitive list, identical to the set in
# src/parser/netlist_parser.cpp `is_digital_primitive_card`.
PRIMITIVES = frozenset({
    'BUF', 'INV', 'AND', 'NAND', 'OR', 'NOR', 'XOR', 'NXOR',
    'BUFA', 'INVA', 'ANDA', 'NANDA', 'ORA', 'NORA', 'XORA', 'NXORA',
    'BUF3', 'INV3', 'BUF3A', 'INV3A', 'AO', 'AOI', 'OA', 'OAI',
    'JKFF', 'DFF', 'SRFF', 'DLTCH',
    'PULLUP', 'PULLDN', 'LOGICEXP', 'PINDLY', 'CONSTRAINT', 'DLYLINE',
    'PLAND', 'PLOR', 'PLXOR', 'PLNAND', 'PLNOR', 'PLNXOR',
    'PLANDC', 'PLORC', 'PLXORC', 'PLNANDC', 'PLNORC', 'PLNXORC',
    'ADC', 'DAC', 'ROM', 'RAM', 'STIM',
})

# XSPICE digital code models. Diagnostic only, never part of the criterion.
XSPICE_DIGITAL_MODEL = re.compile(r'(?i)^(d_\w+|adc_bridge|dac_bridge)$')

_INSTANCE = re.compile(r'^[A-Za-z][A-Za-z0-9_$.#+\-]*$')
_DGTLNET = re.compile(r'(?i)^dgtlnet=')
MAX_INCLUDE_DEPTH = 16


def implementation_sha256():
    """Hash of this file: the criterion's implementation identity."""
    return hashlib.sha256(Path(__file__).read_bytes()).hexdigest()


def is_instance_name(token):
    return bool(_INSTANCE.match(token))


def digital_card_kind(tokens):
    """'primitive', 'interface' or None, by neospice's rejection rules."""
    if len(tokens) < 3 or not is_instance_name(tokens[0]):
        return None
    letter = tokens[0][0].lower()
    if letter == 'u' and tokens[1].split('(', 1)[0].upper() in PRIMITIVES:
        return 'primitive'
    if letter in 'no' and any(len(t) > 8 and _DGTLNET.match(t) for t in tokens):
        return 'interface'
    return None


def logical_cards(text):
    """(first source line, tokens, text) for each logical card in SPICE text."""
    cards = []
    for number, raw in enumerate(text.splitlines(), 1):
        line = raw.split(';', 1)[0].strip()
        if not line or line.startswith('*'):
            continue
        if line.startswith('+'):
            if cards:
                cards[-1][1].extend(line[1:].split())
                cards[-1][2] += ' ' + line[1:]
            continue
        cards.append([number, line.split(), line])
    return cards


def directive_filename(line):
    """The file argument of .include/.inc/.lib; quotes may enclose spaces."""
    rest = line.split(None, 1)[1].strip() if len(line.split(None, 1)) > 1 else ''
    if rest[:1] in ('"', "'"):
        end = rest.find(rest[0], 1)
        return rest[1:end] if end > 0 else rest[1:]
    return rest.split()[0] if rest else None


def x_subckt_name(tokens):
    """The subcircuit an X card names: the last token before PARAMS:/key=value."""
    body = []
    for token in tokens[1:]:
        if token.upper() == 'PARAMS:' or '=' in token:
            break
        body.append(token)
    return body[-1].lower() if len(body) >= 2 else None


def _unquote(token):
    return token.strip('"\'')


class Definition:
    """A subcircuit body (or a file's top level when name is None)."""

    def __init__(self, name, parent, source):
        self.name, self.parent, self.source = name, parent, source
        self.cards = []      # (source, line, tokens) of this body only
        self.children = {}   # lower name -> [Definition] in source order
        self.models = {}     # lower model name -> lower model type
        self.includes = []   # included file roots, in order


class Scanner:
    """Parse files once and answer the criterion for many fixture decks."""

    def __init__(self, corpus_root=None, assets_root=None):
        self.corpus_root = Path(corpus_root).resolve() if corpus_root else None
        self.assets_root = Path(assets_root).resolve() if assets_root else None
        self._files = {}

    def label(self, path):
        path = Path(path)
        for prefix, root in (('corpus', self.corpus_root), ('assets', self.assets_root)):
            if root is not None:
                try:
                    return f'{prefix}:{path.relative_to(root).as_posix()}'
                except ValueError:
                    pass
        return str(path)

    @staticmethod
    def _locate(name, base):
        name = _unquote(name).replace('\\', '/')
        candidate = Path(name) if Path(name).is_absolute() else base / name
        if candidate.is_file():
            return candidate.resolve()
        parent = candidate.parent
        if parent.is_dir():
            wanted = candidate.name.lower()
            for entry in sorted(parent.iterdir()):
                if entry.name.lower() == wanted and entry.is_file():
                    return entry.resolve()
        return None

    def file_root(self, path, depth=0, stack=()):
        path = Path(path).resolve()
        if path in self._files:
            return self._files[path]
        if path in stack or depth > MAX_INCLUDE_DEPTH:
            return None
        root = self.parse(path.read_text(errors='replace'), path.parent, self.label(path),
                          depth, stack + (path,))
        self._files[path] = root
        return root

    def parse(self, text, base, source, depth=0, stack=()):
        """Build the definition tree of one file. Unbalanced .subckt auto-close."""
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
                current.models[tokens[1].lower()] = tokens[2].split('(', 1)[0].lower()
            elif not head.startswith('.'):
                current.cards.append((source, number, tokens))
        return root

    def scan_deck(self, text, base):
        """Criterion result for one materialized fixture deck."""
        return reachable_digital(self.parse(text, Path(base), 'deck'))


def _top_levels(root):
    """The deck root and every file top level it includes, transitively."""
    order, seen, stack = [], set(), [root]
    while stack:
        node = stack.pop(0)
        if id(node) in seen:
            continue
        seen.add(id(node))
        order.append(node)
        stack.extend(node.includes)
    return order


def _definition_includes(definition):
    """Include roots reached from inside a subcircuit body (rare)."""
    return _top_levels(definition)[1:] if definition.includes else []


def reachable_digital(root):
    """Walk every reachable card and classify the fixture."""
    tops = _top_levels(root)
    global_defs, global_models = {}, {}
    for top in tops:
        for name, defs in top.children.items():
            global_defs.setdefault(name, []).extend(defs)
        for name, kind in top.models.items():
            global_models.setdefault(name, kind)

    def resolve(scope, name):
        node = scope
        while node is not None and node.name is not None:
            if name in node.children:
                return node.children[name]
            node = node.parent
        return global_defs.get(name, [])

    def model_type(scope, name):
        node = scope
        while node is not None and node.name is not None:
            if name in node.models:
                return node.models[name]
            node = node.parent
        return global_models.get(name)

    result = dict(digital=False, evidence=[], pspice_digital=False, pspice_evidence=[],
                  xspice_digital=False, xspice_evidence=[],
                  unresolved_subckts=[], multiple_definitions=[], reachable_definitions=0)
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
            result['reachable_definitions'] += 1
            for extra in _definition_includes(scope):
                queue.append(extra)
        for source, number, tokens in scope.cards:
            kind = digital_card_kind(tokens)
            if kind:
                # Only interface devices are out of scope; primitives are compared.
                flag, evidence = ('digital', 'evidence') if kind == 'interface' else \
                    ('pspice_digital', 'pspice_evidence')
                result[flag] = True
                if len(result[evidence]) < 5:
                    result[evidence].append(dict(kind=kind, source=source, line=number,
                                                 card=' '.join(tokens[:3])))
            letter = tokens[0][0].lower()
            if letter == 'x':
                name = x_subckt_name(tokens)
                if name is None:
                    continue
                targets = resolve(scope, name)
                if not targets:
                    if name not in result['unresolved_subckts']:
                        result['unresolved_subckts'].append(name)
                    continue
                if len(targets) > 1 and name not in result['multiple_definitions']:
                    result['multiple_definitions'].append(name)
                queue.extend(targets)
            elif letter == 'a' and len(tokens) >= 3 and is_instance_name(tokens[0]):
                model = tokens[-1].lower()
                mtype = model_type(scope, model)
                if mtype and XSPICE_DIGITAL_MODEL.match(mtype):
                    result['xspice_digital'] = True
                    if len(result['xspice_evidence']) < 5:
                        result['xspice_evidence'].append(dict(source=source, line=number,
                                                              card=' '.join(tokens[:2]) + ' ... ' + tokens[-1],
                                                              model_type=mtype))
    return result


def scan_fixture(scanner, template, corpus_token, corpus_root, asset_token, assets_root, workdir):
    """Materialize a frozen fixture template exactly as the runner does, then scan it."""
    text = template.replace(corpus_token, str(corpus_root)).replace(asset_token, str(assets_root))
    return scanner.scan_deck(text, workdir)
