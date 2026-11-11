import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from parity_report import ModelScanner, model_selection_gap, reachable_rejections  # noqa: E402


def scan(tmp_path, deck, lib=None):
    if lib is not None:
        (tmp_path / 'lib.txt').write_text(lib)
    return reachable_rejections(ModelScanner().parse(deck, tmp_path, 'deck'))


def test_model_selection_follows_psa_level_remap_and_version_prefix():
    assert model_selection_gap('nmos', '.model a nmos level=8 vto=1') == 'BSIM4v5 (PSpice LEVEL=8)'
    assert model_selection_gap('nmos', '.model a nmos level=8 vto=1', psa=False) is None
    assert model_selection_gap('nmos', '.model a nmos level=7 version=3.1') is None
    assert model_selection_gap('nmos', '.model a nmos (level=49 version=3.1)') == 'BSIM3v1'
    assert model_selection_gap('nmos', '.model a nmos level=49 version=3.3') is None
    assert model_selection_gap('pmos', '.model a pmos level=14 version=4.6.5') == 'BSIM4v6'
    assert model_selection_gap('pmos', '.model a pmos level=54') is None
    assert model_selection_gap('nmos', '.model a nmos level=73 version=1.20') == 'HiSIM_HV 1.x'
    assert model_selection_gap('nmos', '.model a nmos level=57') == 'LEVEL=57'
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
.model old nmos level=49 version=3.1
Y1 a b ymod
.model ymod txl
.op
.end
"""
    found = scan(tmp_path, deck)
    assert 'xspice-code-models-v1' not in found
    assert found['unimplemented-model-selection-v1'][0]['selects'] == 'BSIM3v1'
    assert found['unimplemented-device-types-v1'][0]['instance'] == 'Y1'
