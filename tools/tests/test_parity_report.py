import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from parity_report import ModelScanner, outcome_table, reachable_rejections  # noqa: E402


def scan(tmp_path, deck, lib=None):
    if lib is not None:
        (tmp_path / 'lib.txt').write_text(lib)
    return reachable_rejections(ModelScanner().parse(deck, tmp_path, 'deck'))[0]


def test_only_reachable_uses_count(tmp_path):
    lib = """.subckt used a b
A1 a b dig
.model dig d_process
.ends
.subckt unused a b
N1 a b big
.model big osdi
.ends
"""
    found = scan(tmp_path, '* t\n.include "lib.txt"\nX1 in out used\n.op\n.end\n', lib)
    assert set(found) == {'external-code-models-v1'}
    assert found['external-code-models-v1'][0]['model_type'] == 'd_process'


def test_model_must_resolve_and_implemented_devices_do_not_count(tmp_path):
    deck = """* t
A1 a b nosuchmodel
M1 d g 0 0 old
.model old nmos level=60
Y1 a b ymod
.model ymod txl
A2 a b inv
.model inv d_inverter
N1 a b va
.model va osdi
.op
.end
"""
    found = scan(tmp_path, deck)
    assert set(found) == {'verilog-a-devices-v1'}
    assert found['verilog-a-devices-v1'][0]['instance'] == 'N1'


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


def test_known_differences_are_split_from_mismatch():
    def row(case, status, stability='STABLE', defect=None):
        return dict(case_id=case, identity=None, status=status, stability=stability, defect=defect)

    table = outcome_table([
        row('a', 'MISMATCH', 'UNSTABLE'), row('b', 'MISMATCH', 'STABLE', 'pwrs'),
        row('c', 'MISMATCH', 'UNSTABLE', 'pwrs'), row('d', 'MISMATCH'), row('e', 'MISMATCH', 'MISSING'),
        # Only a MISMATCH can be a known difference.
        row('f', 'MATCH', 'UNSTABLE'), row('g', 'MATCH', 'STABLE', 'pwrs'), row('h', 'NG_ONLY', 'UNSTABLE')])
    assert table['counts'] == dict(MATCH=2, KNOWN_DIFF=3, MISMATCH=2, NEO_ONLY=0, NEO_TRIVIAL=0,
                                   NG_ONLY=1, BOTH_FAIL=0)
    assert table['known_diff_by_reason'] == {'defect:pwrs': 2, 'unstable-reference': 1}
    assert [k['case_id'] for k in table['known_diff']] == ['b', 'c', 'a']
