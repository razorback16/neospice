"""Parser and committed-output checks for tools/ifspec_to_cpp.py."""
from pathlib import Path
import sys
import tempfile

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ifspec_to_cpp as g

ROOT = g.find_src_root(None)
pytestmark = pytest.mark.skipif(ROOT is None, reason='ngspice 47 source not found')


def load(name):
    return g.parse_ifs((ROOT / g.DIGITAL_REL / name / 'ifspec.ifs').read_text(errors='replace'))


def test_d_and_vector_port_with_open_upper_bound():
    m = load('d_and')
    assert m['name']['c_function'] == 'cm_d_and'
    assert m['name']['model'] == 'd_and'
    inp, out = m['ports']
    assert inp['name'] == 'in' and inp['direction'] == 'In'
    assert inp['is_array'] and inp['bounds'][1]['ivalue'] == 2 and inp['bounds'][2] is None
    assert [a['name'] for a in inp['allowed']] == ['d']
    assert inp['default']['kind'] == 'Digital' and not inp['null_allowed']
    assert not out['is_array']
    rise = m['params'][0]
    assert rise['name'] == 'rise_delay' and rise['type'] == 'real'
    assert rise['defaults'][0]['literal'] == '1.0e-9'
    assert rise['limits'][0]['literal'] == '1e-12' and rise['limits'][1] is None
    assert rise['null_allowed']
    family = [p for p in m['params'] if p['name'] == 'family'][0]
    assert family['type'] == 'string' and family['defaults'] == []
    infl = [p for p in m['params'] if p['name'] == 'inertial_delay'][0]
    assert infl['type'] == 'bool' and infl['defaults'][0]['bvalue'] is False
    assert [v['name'] for v in m['static_vars']] == ['is_inertial']


def test_dac_bridge_port_types_and_defaults():
    m = load('dac_bridge')
    out = m['ports'][1]
    assert out['default']['kind'] == 'Voltage'
    assert [a['name'] for a in out['allowed']] == ['v', 'vd', 'i', 'id']
    assert out['is_array']
    byname = {p['name']: p for p in m['params']}
    assert byname['out_undef']['defaults'][0]['literal'] == '0.5'
    assert byname['t_rise']['limits'][0]['literal'] == '1e-12'
    assert byname['t_fall']['defaults'][0]['literal'] == '1.0e-9'
    # cmpp writes reals with %e (writ_ifs.c:1262)
    assert byname['t_rise']['defaults'][0]['rvalue'] == 1.0e-9


def test_d_source_string_default_and_pointer_static_var():
    m = load('d_source')
    assert m['params'][0]['defaults'][0]['svalue'] == 'source.txt'
    assert m['static_vars'][0]['type'] == 'pointer'


def test_d_osc_array_parameters_with_vector_defaults():
    m = load('d_osc')
    byname = {p['name']: p for p in m['params']}
    cntl = byname['cntl_array']
    assert cntl['is_array'] and cntl['bounds'][1]['ivalue'] == 2
    assert [v['literal'] for v in cntl['defaults']] == ['0.0', '1.0']
    # integer literal given to a real parameter is promoted (writ_ifs.c:728)
    assert byname['freq_array']['limits'][0]['kind'] == 'real'


def test_integer_default_for_real_is_promoted():
    text = '''NAME_TABLE:
C_Function_Name: cm_x
Spice_Model_Name: x
Description: "x"
PORT_TABLE:
Port_Name: a
Description: "a"
Direction: in
Default_Type: d
Allowed_Types: [d]
Vector: no
Vector_Bounds: -
Null_Allowed: no
PARAMETER_TABLE:
Parameter_Name: p
Description: "p"
Data_Type: real
Default_Value: 5
Limits: [1 10]
Vector: no
Vector_Bounds: -
Null_Allowed: yes
'''
    m = g.parse_ifs(text)
    assert m['params'][0]['defaults'][0]['rvalue'] == 5.0
    assert m['params'][0]['limits'][1]['rvalue'] == 10.0


def test_default_type_must_be_allowed():
    text = '''NAME_TABLE:
C_Function_Name: cm_x
Spice_Model_Name: x
PORT_TABLE:
Port_Name: a
Direction: in
Default_Type: v
Allowed_Types: [d]
'''
    with pytest.raises(g.IfsError):
        g.parse_ifs(text)


def test_all_models_parse():
    for name in g.MODELS:
        m = load(name)
        assert m['name']['model'] == name


def test_committed_tables_are_current():
    out = Path(tempfile.mkdtemp()) / 'ifspec_tables.cpp'
    assert g.main(['--ngspice-src', str(ROOT), '--out', str(out)]) == 0
    committed = g.DEFAULT_OUT.read_text()
    assert out.read_text() == committed, 'rerun tools/ifspec_to_cpp.py'
