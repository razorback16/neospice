import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from parity_report import ModelScanner, model_selection_gap, reachable_rejections  # noqa: E402


def scan(tmp_path, deck, lib=None):
    if lib is not None:
        (tmp_path / 'lib.txt').write_text(lib)
    return reachable_rejections(ModelScanner().parse(deck, tmp_path, 'deck'))[0]


def test_model_selection_follows_psa_level_remap_and_version_prefix():
    assert model_selection_gap('nmos', '.model a nmos level=8 vto=1') is None
    assert model_selection_gap('nmos', '.model a nmos level=14 version=4.5') is None
    assert model_selection_gap('nmos', '.model a nmos level=8 vto=1', psa=False) is None
    assert model_selection_gap('nmos', '.model a nmos level=7 version=3.1') is None
    assert model_selection_gap('nmos', '.model a nmos (level=49 version=3.0)') is None
    assert model_selection_gap('nmos', '.model a nmos level=49 version=3.3') is None
    assert model_selection_gap('pmos', '.model a pmos level=14 version=4.6.5') is None
    assert model_selection_gap('pmos', '.model a pmos level=54') is None
    assert model_selection_gap('nmos', '.model a nmos level=73 version=1.20') is None
    assert model_selection_gap('nmos', '.model a nmos level=57') is None
    assert model_selection_gap('nmos', '.model a nmos level=55') is None
    assert model_selection_gap('nmos', '.model a nmos level=56') is None
    assert model_selection_gap('nmos', '.model a nmos level=60') == 'LEVEL=60'
    assert model_selection_gap('npn', '.model a npn level=8') is None


def test_only_reachable_uses_count(tmp_path):
    lib = """.subckt used a b
A1 a b dig
.model dig d_inverter
.ends
.subckt unused a b
M1 a b 0 0 big
.model big nmos level=8
.ends
"""
    found = scan(tmp_path, '* t\n.include "lib.txt"\nX1 in out used\n.op\n.end\n', lib)
    assert set(found) == {'xspice-code-models-v1'}
    assert found['xspice-code-models-v1'][0]['model_type'] == 'd_inverter'


def test_model_must_resolve_and_m_card_uses_its_model(tmp_path):
    deck = """* t
A1 a b nosuchmodel
M1 d g 0 0 old
.model old nmos level=60
Y1 a b ymod
.model ymod txl
.op
.end
"""
    found = scan(tmp_path, deck)
    assert 'xspice-code-models-v1' not in found
    assert found['unimplemented-model-selection-v1'][0]['selects'] == 'LEVEL=60'
    assert found['unimplemented-device-types-v1'][0]['instance'] == 'Y1'


def test_switch_control_and_temperature_expression_criteria(tmp_path):
    deck = """* t
E1 c 0 a 0 1
W1 o 0 E1 sw
.model sw csw it=1m
R1 a b rm 1k
.model rm r level={temper > 50 ? 2 : 1}
C1 a 0 cm 1p
.model cm c tc1={temper*1e-3}
.op
.end
"""
    found = scan(tmp_path, deck)
    assert found['switch-control-not-v-source-v1'][0]['control'] == 'E1'
    assert [e['instance'] for e in found['temperature-expression-model-v1']] == ['R1']


def test_voltage_source_rf_port(tmp_path):
    deck = """* t
V1 a 0 DC 1 PORTNUM=1 Z0=50
V2 b 0 SIN(0 1 1k) FREQ 1k
V3 c 0 DC 1 Z0 75 PHASE 3
V4 pwr 0 DC 1
R1 a 0 1k
.op
.end
"""
    found = scan(tmp_path, deck)
    assert [e['instance'] for e in found['voltage-source-rf-port-v1']] == ['V1', 'V2']


def test_defect_membership_is_static(tmp_path):
    import re
    lib = """.subckt tube a k
E1 g 0 VALUE={PWRS(V(a,k),1.5)}
.ends
"""
    (tmp_path / 'lib.txt').write_text(lib)
    root = ModelScanner().parse('* t\n.include "lib.txt"\nX1 a 0 tube\n.op\n.end\n', tmp_path, 'deck')
    _, defects = reachable_rejections(root, defect_patterns={'pwrs': re.compile(r'(?i)\bpwrs\s*\(')})
    assert defects == {'pwrs'}


def test_device_head_separators(tmp_path):
    deck = """* t
V1 in 0 2
D1 c,0 dshared
D2 c 0 dshared
.model dshared d
Q1 e,f,0 qalone
.model qalone npn bf=100
M1 k,l,0,0 malone w=1u l=1u
.model malone nmos level=1
Rp a p 1k
Wp (p,0) (V1) sw
Wt c 0 V1 sw
.model sw csw it=1m
S1 (x,0) (in,0) vsw
.model vsw vswitch von=1 voff=0
E_(1) q 0 in 0 2
E2 r 0 POLY(1) in 0 0 2
h1 2 0 V1 -.8 93.3
E3 out 0 p 0 2
.op
.end
"""
    rows = scan(tmp_path, deck)['device-head-separators-v1']
    assert [(r['instance'], r.get('model')) for r in rows] == [
        ('E_(1)', None), ('Q1', 'qalone'), ('M1', 'malone')]


def test_device_head_separators_ignore_body_cards(tmp_path):
    lib = """.subckt sub a b
D1 a,b dbody
.model dbody d
E1 b 0 p a 1e5 0
.ends
"""
    found = scan(tmp_path, '* t\n.include "lib.txt"\nX1 in out sub\n.op\n.end\n', lib)
    assert 'device-head-separators-v1' not in found
