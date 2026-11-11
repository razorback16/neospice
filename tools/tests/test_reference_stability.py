import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from reference_stability import FACTOR, perturb, spice_number  # noqa: E402


def test_spice_number_suffixes():
    assert spice_number('100k') == 100e3
    assert spice_number('1meg') == 1e6
    assert spice_number('10m') == 10e-3
    assert spice_number('2.5v') == 2.5
    assert spice_number('1kohm') == 1e3
    assert spice_number('{r1}') is None
    assert spice_number('PULSE(0') is None
    assert spice_number('r=1k') is None


DECK = """* t
.include "lib.txt"
.subckt inner a b
R1 a b 1k
V9 a 0 3
.ends
X1 in out inner
VIN in 0 DC 0.5 AC 1
VCC vcc 0 15
VP p 0 PULSE(0 1 1u)
R_out out 0 100k
R2 out 0 {rval}
.op
.end
"""


def test_resistor_perturbation_only_touches_top_level_numeric_resistors():
    text, changed = perturb(DECK, 'resistors')
    assert changed == 1
    assert f'R_out out 0 {100e3 * FACTOR!r}' in text
    assert 'R1 a b 1k' in text and 'R2 out 0 {rval}' in text
    assert 'VCC vcc 0 15' in text


def test_source_perturbation_scales_dc_values():
    text, changed = perturb(DECK, 'sources')
    assert changed == 2
    assert f'VIN in 0 DC {0.5 * FACTOR!r} AC 1' in text
    assert f'VCC vcc 0 {15 * FACTOR!r}' in text
    assert 'V9 a 0 3' in text and 'VP p 0 PULSE(0 1 1u)' in text
