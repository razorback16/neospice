#!/usr/bin/env python3
"""Translate ngspice 47 XSPICE `ifspec.ifs` files into C++ tables.

The grammar follows xspice/cmpp/ifs_lex.l and ifs_yacc.y, the tables carry the
information cmpp emits in writ_ifs.c (MIFconnTable, MIFparamTable,
MIFinst_varTable).  The generated file is src/event/models/ifspec_tables.cpp
(--set digital, the default).  --set lowered writes
src/parser/xspice_lowered_specs.cpp: spice2poly and the analog code models of
xspice/icm/analog, xspice/icm/xtradev, xspice/icm/table and xspice/icm/tlines.

Usage:
    ifspec_to_cpp.py [--ngspice-src DIR] [--set digital|lowered] [--out FILE]
"""
import argparse
import hashlib
import os
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
DIGITAL_REL = Path('src/xspice/icm/digital')
XTRAEVT_REL = Path('src/xspice/icm/xtraevt')
DEFAULT_OUT = REPO / 'src/event/models/ifspec_tables.cpp'

# In-scope digital models (all generated; implementation phases differ).
MODELS = [
    'adc_bridge', 'dac_bridge', 'bidi_bridge',
    'd_and', 'd_or', 'd_nand', 'd_nor', 'd_xor', 'd_xnor',
    'd_buffer', 'd_inverter', 'd_tristate', 'd_pullup', 'd_pulldown',
    'd_open_c', 'd_open_e',
    'd_dff', 'd_jkff', 'd_dlatch', 'd_srlatch', 'd_tff', 'd_srff',
    'd_osc', 'd_source', 'd_state', 'd_ram', 'd_fdiv', 'd_pwm',
    'd_lut', 'd_genlut', 'd_process', 'd_cosim',
]


# The analog code models of ngspice 47: spice2poly.cm, then analog.cm and
# xtradev.cm in modpath.lst order, with their directory under src/xspice/icm.
# The parser builds an A card of one of them as a MIF device
# (devices/xspice_analog) or refuses it while it has no translation; the
# translations of PSpice and SPICE2 cards also read these tables.
_ANALOG = ('climit divide d_dt gain hyst ilimit int limit mult multi_input_pwl oneshot pwl sine '
           'slew square summer xfer s_xfer triangle file_source delay pwlts astate ota').split()
_XTRADEV = ('aswitch capacitor cmeter core inductor lcouple lmeter potentiometer zener memristor '
            'sidiode pswitch seegenerator').split()
_TABLE = [('table2d', 'table/table2D'), ('table3d', 'table/table3D')]
_TLINES = 'mlin tline cpline cpmlin msopen'.split()
LOWERED_MODELS = ([('spice2poly', 'spice2poly/icm_spice2poly')] +
                  [(m, 'analog/' + m) for m in _ANALOG] +
                  [(m, 'xtradev/' + m) for m in _XTRADEV] +
                  _TABLE + [(m, 'tlines/' + m) for m in _TLINES])
LOWERED_OUT = REPO / 'src/parser/xspice_lowered_specs.cpp'


class IfsError(Exception):
    pass


# --------------------------------------------------------------------------
# Lexer (ifs_lex.l).  Case-insensitive; start conditions BOOL/CTYPE/DIR/DTYPE
# are inclusive and persist until the next BEGIN; longest match wins and the
# earlier rule wins a tie.

W = r'[ \t\n]'
_E = r'[eE][+-]?[0-9]+'
KEYWORDS = [
    ('allowed_types', 'ALLOWED_TYPES', 'CTYPE'),
    ('vector', 'ARRAY', 'BOOL'),
    ('vector_bounds', 'ARRAY_BOUNDS', None),
    ('c_function_name', 'C_FUNCTION_NAME', None),
    ('port_name', 'PORT_NAME', None),
    ('port_table', 'PORT_TABLE', None),
    ('data_type', 'DATA_TYPE', 'DTYPE'),
    ('default_type', 'DEFAULT_TYPE', 'CTYPE'),
    ('default_value', 'DEFAULT_VALUE', None),
    ('description', 'DESCRIPTION', None),
    ('direction', 'DIRECTION', 'DIR'),
    ('static_var_name', 'STATIC_VAR_NAME', None),
    ('static_var_table', 'STATIC_VAR_TABLE', None),
    ('limits', 'LIMITS', None),
    ('name_table', 'NAME_TABLE', None),
    ('null_allowed', 'NULL_ALLOWED', 'BOOL'),
    ('parameter_name', 'PARAMETER_NAME', None),
    ('parameter_table', 'PARAMETER_TABLE', None),
    ('spice_model_name', 'SPICE_MODEL_NAME', None),
]
RULES = []  # (regex, states or None, token, begin)
for _kw, _tok, _begin in KEYWORDS:
    RULES.append((re.compile(_kw + W + '*:', re.I), None, _tok, _begin))
RULES += [
    (re.compile(r'yes', re.I), {'BOOL'}, 'BOOL_YES', None),
    (re.compile(r'no', re.I), {'BOOL'}, 'BOOL_NO', None),
    (re.compile(r'true', re.I), None, 'BOOL_YES', None),
    (re.compile(r'false', re.I), None, 'BOOL_NO', None),
]
for _t in ('v', 'vd', 'vnam', 'i', 'id', 'g', 'gd', 'h', 'hd', 'd'):
    RULES.append((re.compile(_t, re.I), {'CTYPE'}, 'CTYPE_' + _t.upper(), None))
for _t, _tok in (('in', 'DIR_IN'), ('out', 'DIR_OUT'), ('inout', 'DIR_INOUT')):
    RULES.append((re.compile(_t, re.I), {'DIR'}, _tok, None))
for _t in ('real', 'int', 'boolean', 'complex', 'string', 'pointer'):
    RULES.append((re.compile(_t, re.I), {'DTYPE'}, 'DTYPE_' + _t.upper(), None))
RULES += [
    (re.compile(r'<'), None, 'LANGLE', None),
    (re.compile(r'>'), None, 'RANGLE', None),
    (re.compile(r'\['), None, 'LBRACKET', None),
    (re.compile(r'\]'), None, 'RBRACKET', None),
    (re.compile(r','), None, 'COMMA', None),
    (re.compile(r'-'), None, 'DASH', None),
    (re.compile(r'[a-z_][0-9a-z_]*', re.I), None, 'IDENTIFIER', None),
    (re.compile(r'[+-]?[0-9]+'), None, 'INT_LITERAL', None),
    (re.compile(r'[+-]?[0-9]+\.[0-9]*(?:%s)?' % _E), None, 'REAL_LITERAL', None),
    (re.compile(r'[+-]?[0-9]*\.[0-9]+(?:%s)?' % _E), None, 'REAL_LITERAL', None),
    (re.compile(r'[+-]?[0-9]+(?:%s)?' % _E), None, 'REAL_LITERAL', None),
]


def lex(text):
    """Return [(token, text, line)]."""
    toks = []
    pos, n, line, state = 0, len(text), 1, None
    while pos < n:
        if text.startswith('/*', pos):
            end = text.find('*/', pos + 2)
            if end < 0:
                raise IfsError('Unterminated comment')
            line += text.count('\n', pos, end + 2)
            pos = end + 2
            continue
        if text[pos] == '"':
            end = text.find('"', pos + 1)
            if end < 0:
                raise IfsError('Unterminated string literal')
            toks.append(('STRING_LITERAL', text[pos + 1:end], line))
            line += text.count('\n', pos, end + 1)
            pos = end + 1
            continue
        best = None
        for rx, states, tok, begin in RULES:
            if states is not None and state not in states:
                continue
            m = rx.match(text, pos)
            if m and m.end() > pos and (best is None or m.end() > best[0]):
                best = (m.end(), tok, begin)
        if best is None:
            if text[pos] == '\n':
                line += 1
            pos += 1  # `.` and `\n` rules ignore anything else
            continue
        end, tok, begin = best
        toks.append((tok, text[pos:end], line))
        if begin is not None:
            state = begin
        pos = end
    return toks


# --------------------------------------------------------------------------
# Parser (ifs_yacc.y)

CTYPE_NAMES = {
    'CTYPE_V': ('Voltage', 'v'), 'CTYPE_VD': ('DiffVoltage', 'vd'),
    'CTYPE_VNAM': ('VsourceCurrent', 'vnam'), 'CTYPE_I': ('Current', 'i'),
    'CTYPE_ID': ('DiffCurrent', 'id'), 'CTYPE_G': ('Conductance', 'g'),
    'CTYPE_GD': ('DiffConductance', 'gd'), 'CTYPE_H': ('Resistance', 'h'),
    'CTYPE_HD': ('DiffResistance', 'hd'), 'CTYPE_D': ('Digital', 'd'),
}
DTYPES = {'DTYPE_REAL': 'real', 'DTYPE_INT': 'int', 'DTYPE_BOOLEAN': 'bool',
          'DTYPE_COMPLEX': 'complex', 'DTYPE_STRING': 'string',
          'DTYPE_POINTER': 'pointer'}
ROW_KEYWORDS = {t for _, t, _ in KEYWORDS}


class Parser:
    def __init__(self, toks):
        self.t = toks
        self.p = 0

    def peek(self):
        return self.t[self.p][0] if self.p < len(self.t) else None

    def next(self):
        tok = self.t[self.p]
        self.p += 1
        return tok

    def err(self, msg):
        line = self.t[self.p][2] if self.p < len(self.t) else -1
        raise IfsError('line %d: %s' % (line, msg))

    def expect(self, name):
        if self.peek() != name:
            self.err('expected %s, saw %s' % (name, self.peek()))
        return self.next()

    def maybe_comma(self):
        if self.peek() == 'COMMA':
            self.next()

    # ---- item parsers: return one item per call, or None at end of row
    def ident(self):
        return self.expect('IDENTIFIER')[1]

    def string(self):
        return self.expect('STRING_LITERAL')[1]

    def boolean(self):
        tok = self.peek()
        if tok not in ('BOOL_YES', 'BOOL_NO'):
            self.err('expected boolean')
        return self.next()[0] == 'BOOL_YES'

    def ctype(self):
        tok = self.peek()
        if tok in CTYPE_NAMES:
            self.next()
            return {'kind': CTYPE_NAMES[tok][0], 'name': CTYPE_NAMES[tok][1]}
        if tok == 'IDENTIFIER':
            return {'kind': 'UserDefined', 'name': self.next()[1]}
        self.err('expected port type')

    def number(self):
        tok = self.peek()
        if tok == 'INT_LITERAL':
            lit = self.next()[1]
            return {'kind': 'int', 'literal': lit, 'ivalue': int(lit)}
        if tok == 'REAL_LITERAL':
            lit = self.next()[1]
            return {'kind': 'real', 'literal': lit, 'rvalue': float(lit)}
        self.err('expected number')

    def value(self):
        tok = self.peek()
        if tok == 'STRING_LITERAL':
            s = self.next()[1]
            return {'kind': 'string', 'literal': s, 'svalue': s}
        if tok in ('BOOL_YES', 'BOOL_NO'):
            b = self.next()
            return {'kind': 'bool', 'literal': b[1], 'bvalue': b[0] == 'BOOL_YES'}
        if tok == 'LANGLE':
            self.next()
            re_ = self.expect('REAL_LITERAL')[1]
            self.maybe_comma()
            im = self.expect('REAL_LITERAL')[1]
            self.expect('RANGLE')
            return {'kind': 'complex', 'literal': '<%s %s>' % (re_, im),
                    're': float(re_), 'im': float(im),
                    're_literal': re_, 'im_literal': im}
        return self.number()

    def bound(self, as_number):
        if self.peek() == 'DASH':
            self.next()
            return None
        v = self.number()
        if not as_number and v['kind'] != 'int':
            self.err('array bound must be an integer')
        return v

    def bounds_range(self, as_number):
        if self.peek() == 'DASH':
            self.next()
            return (None, None)
        self.expect('LBRACKET')
        lo = self.bound(as_number)
        self.maybe_comma()
        hi = self.bound(as_number)
        self.expect('RBRACKET')
        return (lo, hi)

    def row_items(self, kind):
        """Parse the items of one labelled row; return list of items.
        Default values return a list of lists (one list per parameter)."""
        items = []
        while self.peek() is not None and self.peek() not in ROW_KEYWORDS:
            if kind == 'ids':
                items.append(self.ident())
            elif kind == 'strings':
                items.append(self.string())
            elif kind == 'dirs':
                tok = self.peek()
                if tok not in ('DIR_IN', 'DIR_OUT', 'DIR_INOUT'):
                    self.err('expected direction')
                items.append({'DIR_IN': 'In', 'DIR_OUT': 'Out',
                              'DIR_INOUT': 'InOut'}[self.next()[0]])
            elif kind == 'bools':
                items.append(self.boolean())
            elif kind == 'ctypes':
                items.append(self.ctype())
            elif kind == 'ctype_lists':
                self.expect('LBRACKET')
                lst = [self.ctype()]
                while self.peek() != 'RBRACKET':
                    self.maybe_comma()
                    lst.append(self.ctype())
                self.expect('RBRACKET')
                items.append(lst)
            elif kind == 'dtypes':
                tok = self.peek()
                if tok not in DTYPES:
                    self.err('expected data type')
                items.append(DTYPES[self.next()[0]])
            elif kind == 'ranges':
                items.append(self.bounds_range(True))
            elif kind == 'array_bounds':
                if self.peek() == 'IDENTIFIER':
                    items.append(('ref', self.next()[1]))
                else:
                    items.append(('range',) + self.bounds_range(False))
            elif kind == 'defaults':
                if self.peek() == 'DASH':
                    self.next()
                    items.append([])
                elif self.peek() == 'LBRACKET':
                    self.next()
                    vals = [self.value()]
                    while self.peek() != 'RBRACKET':
                        vals.append(self.value())
                    self.expect('RBRACKET')
                    items.append(vals)
                else:
                    items.append([self.value()])
            else:
                raise AssertionError(kind)
        return items


def fmt_e(x):
    """printf("%e") as cmpp writes real values (writ_ifs.c:1262)."""
    return '%e' % x


def parse_ifs(text):
    ps = Parser(lex(text))
    name = {}
    ports, params, svars = [], [], []
    tables = {'port': ports, 'param': params, 'svar': svars}

    def fill_row(tbl, offset, items, setter, state):
        """Apply a row; check sub-table length like check_end_item_num."""
        if state['n'] is None:
            state['n'] = len(items)
            for _ in items:
                tbl.append({})
        elif len(items) != state['n']:
            ps.err('Wrong number of elements in sub-table (saw %d - expected %d)'
                   % (len(items), state['n']))
        for i, it in enumerate(items):
            setter(tbl[offset + i], it)

    def check_default_type(c):
        if 'allowed' in c and 'default' in c:
            for a in c['allowed']:
                if a['kind'] == c['default']['kind'] and (
                        a['kind'] != 'UserDefined'
                        or a['name'] == c['default']['name']):
                    return
            ps.err('Port default type is not an allowed type')

    while ps.peek() is not None:
        tok = ps.next()[0]
        if tok == 'NAME_TABLE':
            while ps.peek() in ('C_FUNCTION_NAME', 'SPICE_MODEL_NAME', 'DESCRIPTION'):
                key = ps.next()[0]
                if key == 'DESCRIPTION':
                    name['description'] = ps.string()
                else:
                    name['c_function' if key == 'C_FUNCTION_NAME' else 'model'] = ps.ident()
        elif tok in ('PORT_TABLE', 'PARAMETER_TABLE', 'STATIC_VAR_TABLE'):
            tbl = {'PORT_TABLE': ports, 'PARAMETER_TABLE': params,
                   'STATIC_VAR_TABLE': svars}[tok]
            offset = len(tbl)
            state = {'n': None}
            while ps.peek() in ROW_KEYWORDS and ps.peek() not in (
                    'PORT_TABLE', 'PARAMETER_TABLE', 'STATIC_VAR_TABLE',
                    'NAME_TABLE'):
                key = ps.next()[0]
                if tok == 'PORT_TABLE':
                    if key == 'PORT_NAME':
                        fill_row(tbl, offset, ps.row_items('ids'),
                                 lambda c, v: c.__setitem__('name', v), state)
                    elif key == 'DESCRIPTION':
                        fill_row(tbl, offset, ps.row_items('strings'),
                                 lambda c, v: c.__setitem__('description', v), state)
                    elif key == 'DIRECTION':
                        fill_row(tbl, offset, ps.row_items('dirs'),
                                 lambda c, v: c.__setitem__('direction', v), state)
                    elif key == 'DEFAULT_TYPE':
                        def s(c, v):
                            c['default'] = v
                            check_default_type(c)
                        fill_row(tbl, offset, ps.row_items('ctypes'), s, state)
                    elif key == 'ALLOWED_TYPES':
                        def s(c, v):
                            c['allowed'] = v
                            check_default_type(c)
                        fill_row(tbl, offset, ps.row_items('ctype_lists'), s, state)
                    elif key == 'ARRAY':
                        fill_row(tbl, offset, ps.row_items('bools'),
                                 lambda c, v: c.__setitem__('is_array', v), state)
                    elif key == 'ARRAY_BOUNDS':
                        fill_row(tbl, offset, ps.row_items('array_bounds'),
                                 lambda c, v: c.__setitem__('bounds', v), state)
                    elif key == 'NULL_ALLOWED':
                        fill_row(tbl, offset, ps.row_items('bools'),
                                 lambda c, v: c.__setitem__('null_allowed', v), state)
                    else:
                        ps.err('keyword %s not valid in PORT_TABLE' % key)
                elif tok == 'PARAMETER_TABLE':
                    if key == 'PARAMETER_NAME':
                        fill_row(tbl, offset, ps.row_items('ids'),
                                 lambda c, v: c.__setitem__('name', v), state)
                    elif key == 'DESCRIPTION':
                        fill_row(tbl, offset, ps.row_items('strings'),
                                 lambda c, v: c.__setitem__('description', v), state)
                    elif key == 'DATA_TYPE':
                        def s(c, v):
                            if v == 'pointer':
                                ps.err('POINTER type valid only for STATIC_VARs')
                            c['type'] = v
                        fill_row(tbl, offset, ps.row_items('dtypes'), s, state)
                    elif key == 'DEFAULT_VALUE':
                        fill_row(tbl, offset, ps.row_items('defaults'),
                                 lambda c, v: c.__setitem__('defaults', v), state)
                    elif key == 'LIMITS':
                        fill_row(tbl, offset, ps.row_items('ranges'),
                                 lambda c, v: c.__setitem__('limits', v), state)
                    elif key == 'ARRAY':
                        fill_row(tbl, offset, ps.row_items('bools'),
                                 lambda c, v: c.__setitem__('is_array', v), state)
                    elif key == 'ARRAY_BOUNDS':
                        fill_row(tbl, offset, ps.row_items('array_bounds'),
                                 lambda c, v: c.__setitem__('bounds', v), state)
                    elif key == 'NULL_ALLOWED':
                        fill_row(tbl, offset, ps.row_items('bools'),
                                 lambda c, v: c.__setitem__('null_allowed', v), state)
                    else:
                        ps.err('keyword %s not valid in PARAMETER_TABLE' % key)
                else:
                    if key == 'STATIC_VAR_NAME':
                        fill_row(tbl, offset, ps.row_items('ids'),
                                 lambda c, v: c.__setitem__('name', v), state)
                    elif key == 'DESCRIPTION':
                        fill_row(tbl, offset, ps.row_items('strings'),
                                 lambda c, v: c.__setitem__('description', v), state)
                    elif key == 'DATA_TYPE':
                        fill_row(tbl, offset, ps.row_items('dtypes'),
                                 lambda c, v: c.__setitem__('type', v), state)
                    elif key == 'ARRAY':
                        fill_row(tbl, offset, ps.row_items('bools'),
                                 lambda c, v: c.__setitem__('is_array', v), state)
                    else:
                        ps.err('keyword %s not valid in STATIC_VAR_TABLE' % key)
        else:
            ps.err('unexpected token %s' % tok)

    # Resolve and check (cmpp zero-initialises records: missing fields are
    # false / empty).
    for c in ports:
        c.setdefault('description', '')
        c.setdefault('is_array', False)
        c.setdefault('null_allowed', False)
        if not c.get('allowed'):
            raise IfsError('port %s: no allowed types' % c.get('name'))
        if 'default' not in c:
            raise IfsError('port %s: no default type' % c.get('name'))
        c['bounds'] = c.get('bounds', ('range', None, None))
        if c['bounds'][0] == 'ref':
            raise IfsError('port %s: named bounds not allowed on ports' % c['name'])
    port_index = {c['name']: i for i, c in enumerate(ports)}
    pnames = set()
    for c in params:
        c.setdefault('description', '')
        c.setdefault('is_array', False)
        c.setdefault('null_allowed', False)
        c.setdefault('defaults', [])
        c['bounds'] = c.get('bounds', ('range', None, None))
        c.setdefault('limits', (None, None))
        if c['bounds'][0] == 'ref':
            if c['bounds'][1] not in port_index:
                raise IfsError("Port `%s' not found" % c['bounds'][1])
        pnames.add(c['name'])
    for c in svars:
        c.setdefault('description', '')
        c.setdefault('is_array', False)
    # Default values: cmpp's defaults_var list is consumed one entry per
    # parameter ('-' is a dummy entry).
    for c in params:
        vals = c['defaults']
        if vals and not c['null_allowed']:
            raise IfsError('Default value given for parameter %s but Null_Allowed: no'
                           % c['name'])
        if len(vals) > 1 and not c['is_array']:
            raise IfsError('Vector initialisation of default values for '
                           'non-vector parameter: %s' % c['name'])
        out = []
        for v in vals:
            out.append(coerce(c['type'], v, c['name']))
        c['defaults'] = out
        lo, hi = c['limits']
        c['limits'] = (coerce(c['type'], lo, c['name']) if lo else None,
                       coerce(c['type'], hi, c['name']) if hi else None)
    if not name.get('c_function') or not name.get('model'):
        raise IfsError('NAME_TABLE incomplete')
    return {'name': name, 'ports': ports, 'params': params, 'static_vars': svars,
            'port_index': port_index}


def coerce(dtype, v, pname):
    """assign_value / writ_ifs.c:728-742: an integer literal promotes to real."""
    if v['kind'] != dtype:
        if v['kind'] == 'int' and dtype == 'real':
            v = dict(v)
            v['kind'] = 'real'
            v['rvalue'] = float(v['ivalue'])
            v['promoted'] = True
        else:
            raise IfsError('parameter %s: value %r does not match type %s'
                           % (pname, v['literal'], dtype))
    return v


# --------------------------------------------------------------------------
# C++ emission

def cstr(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


def cdouble(lit):
    """C++ double literal that strtod-parses identically to the .ifs text."""
    s = lit.lstrip('+')
    if re.fullmatch(r'-?[0-9]+', s):
        s += '.0'
    elif s.endswith('.') or re.search(r'\.[eE]', s):
        s = re.sub(r'\.(?=[eE]|$)', '.0', s)
    if s.startswith('.'):
        s = '0' + s
    elif s.startswith('-.'):
        s = '-0' + s[1:]
    return s


def cval(dtype, v):
    """A ParamValue initialiser."""
    if v is None:
        return '{}'
    k = v['kind']
    lit = cstr(v['literal'])
    if k == 'bool':
        return '{DataType::Boolean, %s, 0, 0.0, 0.0, 0.0, "", %s}' % (
            'true' if v['bvalue'] else 'false', lit)
    if k == 'int':
        return '{DataType::Integer, false, %d, 0.0, 0.0, 0.0, "", %s}' % (v['ivalue'], lit)
    if k == 'real':
        if v.get('promoted'):
            text = '%d.0' % v['ivalue']
        else:
            text = cdouble(v['literal'])
        cm = cdouble(fmt_e(v['rvalue']))
        return '{DataType::Real, false, 0, %s, %s, 0.0, "", %s}' % (text, cm, lit)
    if k == 'complex':
        return '{DataType::Complex, false, 0, %s, %s, %s, "", %s}' % (
            cdouble(v['re_literal']), cdouble(fmt_e(v['re'])),
            cdouble(v['im_literal']), lit)
    if k == 'string':
        return '{DataType::String, false, 0, 0.0, 0.0, 0.0, %s, %s}' % (cstr(v['svalue']), lit)
    raise AssertionError(k)


DT_ENUM = {'bool': 'Boolean', 'int': 'Integer', 'real': 'Real',
           'complex': 'Complex', 'string': 'String', 'pointer': 'Pointer'}


def bounds_fields(c, port_index):
    """has_conn_ref, conn_ref, has_lo, lo, has_hi, hi (writ_ifs.c:685-930)."""
    if not c['is_array']:
        return 'false, 0, false, 0, false, 0'
    b = c['bounds']
    if b[0] == 'ref':
        return 'true, %d, false, 0, false, 0' % port_index[b[1]]
    lo, hi = b[1], b[2]
    return 'false, 0, %s, %d, %s, %d' % (
        'true' if lo else 'false', lo['ivalue'] if lo else 0,
        'true' if hi else 'false', hi['ivalue'] if hi else 0)


def emit_model(m, idx):
    pre = 'm%d' % idx
    out = []
    ports, params, svars = m['ports'], m['params'], m['static_vars']
    for i, c in enumerate(ports):
        out.append('const AllowedType %s_p%d_allowed[] = {' % (pre, i))
        for a in c['allowed']:
            out.append('    {PortType::%s, %s},' % (a['kind'], cstr(a['name'])))
        out.append('};')
    for i, c in enumerate(params):
        if c['defaults']:
            out.append('const ParamValue %s_a%d_default[] = {' % (pre, i))
            for v in c['defaults']:
                out.append('    %s,' % cval(c['type'], v))
            out.append('};')
    if ports:
        out.append('const PortSpec %s_ports[] = {' % pre)
        for i, c in enumerate(ports):
            b = c['bounds']
            lo, hi = (b[1], b[2]) if c['is_array'] else (None, None)
            out.append('    {%s, %s, Direction::%s, PortType::%s, %s, %s_p%d_allowed, %d, '
                       '%s, %s, %d, %s, %d, %s},' % (
                           cstr(c['name']), cstr(c['description']), c['direction'],
                           c['default']['kind'], cstr(c['default']['name']), pre, i,
                           len(c['allowed']),
                           'true' if c['is_array'] else 'false',
                           'true' if lo else 'false', lo['ivalue'] if lo else 0,
                           'true' if hi else 'false', hi['ivalue'] if hi else 0,
                           'true' if c['null_allowed'] else 'false'))
        out.append('};')
    if params:
        out.append('const ParamSpec %s_params[] = {' % pre)
        for i, c in enumerate(params):
            lo, hi = c['limits']
            out.append('    {%s, %s, DataType::%s,' % (
                cstr(c['name']), cstr(c['description']), DT_ENUM[c['type']]))
            out.append('     %s, %d,' % (
                ('%s_a%d_default' % (pre, i)) if c['defaults'] else 'nullptr',
                len(c['defaults'])))
            out.append('     %s, %s, %s, %s,' % (
                'true' if lo else 'false', cval(c['type'], lo),
                'true' if hi else 'false', cval(c['type'], hi)))
            out.append('     %s, %s, %s,' % (
                'true' if c['is_array'] else 'false',
                bounds_fields(c, m['port_index']),
                'true' if c['null_allowed'] else 'false'))
            out.append('     %s},' % (cstr(ports[m['port_index'][c['bounds'][1]]]['name'])
                                       if c['is_array'] and c['bounds'][0] == 'ref'
                                       else '""'))
        out.append('};')
    if svars:
        out.append('const StaticVarSpec %s_svars[] = {' % pre)
        for c in svars:
            out.append('    {%s, %s, DataType::%s, %s},' % (
                cstr(c['name']), cstr(c['description']), DT_ENUM[c['type']],
                'true' if c['is_array'] else 'false'))
        out.append('};')
    nm = m['name']
    out.append('const CodeModelSpec %s_spec = {' % pre)
    out.append('    %s, %s, %s,' % (cstr(nm['c_function']), cstr(nm['model']),
                                    cstr(nm.get('description', ''))))
    out.append('    %s, %d,' % (pre + '_ports' if ports else 'nullptr', len(ports)))
    out.append('    %s, %d,' % (pre + '_params' if params else 'nullptr', len(params)))
    out.append('    %s, %d,' % (pre + '_svars' if svars else 'nullptr', len(svars)))
    out.append('};')
    return '\n'.join(out)


def generate(src_root, models=MODELS, lowered=False):
    icm = Path(src_root) / 'src/xspice/icm'
    if lowered:
        entries = [(name, icm / rel / 'ifspec.ifs') for name, rel in models]
    else:
        entries = [(name, Path(src_root) / DIGITAL_REL / name / 'ifspec.ifs') for name in models]
        # The xtraevt models (modpath.lst order), appended after the digital ones.
        modpath = (Path(src_root) / XTRAEVT_REL / 'modpath.lst').read_text().split()
        entries += [(name, Path(src_root) / XTRAEVT_REL / name / 'ifspec.ifs')
                    for name in modpath]
    parsed, sums = [], []
    for name, f in entries:
        data = f.read_bytes()
        sums.append((name, hashlib.sha256(data).hexdigest()))
        try:
            parsed.append(parse_ifs(data.decode('utf-8', 'replace')))
        except IfsError as e:
            raise IfsError('%s: %s' % (f, e))
    h = []
    h.append('// GENERATED by tools/ifspec_to_cpp.py%s - do not edit.' %
             (' --set lowered' if lowered else ''))
    h.append('// Source: ngspice 47 src/xspice/icm/%s/ifspec.ifs' %
             ('<dir>' if lowered else '<digital|xtraevt>/<model>'))
    agg = hashlib.sha256(''.join('%s %s\n' % (n, s) for n, s in sums).encode()).hexdigest()
    h.append('// Source checksum (sha256 over the lines below): %s' % agg)
    for n, s in sums:
        h.append('//   %s %s' % (s, n))
    h.append('')
    if lowered:
        h.append('#include "parser/xspice_a_card.hpp"')
        h.append('')
        h.append('namespace neospice::xspice {')
        h.append('namespace {')
        h.append('')
        h.append('using namespace neospice::event::models;')
    else:
        h.append('#include "event/models/ifspec_tables.hpp"')
        h.append('')
        h.append('namespace neospice::event::models {')
        h.append('namespace {')
    h.append('')
    for i, m in enumerate(parsed):
        h.append(emit_model(m, i))
        h.append('')
    h.append('}  // namespace')
    h.append('')
    sym = 'kLoweredCodeModelSpec' if lowered else 'kCodeModelSpec'
    h.append('const %sCodeModelSpec* const %ss[] = {' %
             ('event::models::' if lowered else '', sym))
    for i in range(len(parsed)):
        h.append('    &m%d_spec,' % i)
    h.append('};')
    h.append('const std::size_t %sCount = %d;' % (sym, len(parsed)))
    h.append('')
    h.append('}  // namespace %s' % ('neospice::xspice' if lowered else 'neospice::event::models'))
    return '\n'.join(h) + '\n'


def find_src_root(arg):
    cands = []
    if arg:
        cands.append(Path(arg))
    if os.environ.get('NEOSPICE_NGSPICE47_SRC'):
        cands.append(Path(os.environ['NEOSPICE_NGSPICE47_SRC']))
    if os.environ.get('NGSPICE_DIR'):
        cands.append(Path(os.environ['NGSPICE_DIR']))
    cands.append(REPO / 'third_party/ngspice47-reference/source')
    # worktree under <main>/.claude/worktrees/<name>
    cands.append(REPO.parents[2] / 'third_party/ngspice47-reference/source'
                 if len(REPO.parents) > 2 else REPO)
    for c in cands:
        if (c / DIGITAL_REL / 'd_nand/ifspec.ifs').exists():
            return c
    return None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--ngspice-src', help='ngspice 47 source root (contains src/)')
    ap.add_argument('--set', choices=('digital', 'lowered'), default='digital')
    ap.add_argument('--out', default=None)
    args = ap.parse_args(argv)
    root = find_src_root(args.ngspice_src)
    if root is None:
        print('ngspice 47 source not found; use --ngspice-src', file=sys.stderr)
        return 2
    lowered = args.set == 'lowered'
    text = generate(root, LOWERED_MODELS, lowered=True) if lowered else generate(root)
    args.out = args.out or str(LOWERED_OUT if lowered else DEFAULT_OUT)
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_text(text)
    return 0


if __name__ == '__main__':
    sys.exit(main())
