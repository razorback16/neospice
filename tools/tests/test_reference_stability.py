import json
import os
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import pytest  # noqa: E402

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


# A stand-in simulator: the "operating point" of `V1 a 0 <v>` is a function of v.
SIMULATOR = """#!{python}
import re, struct, sys
v = float(re.search(r'^V1 a 0 (\\S+)', open(sys.argv[sys.argv.index('-b') + 1]).read(), re.M)[1])
{body}
head = ('Title: t\\nPlotname: Operating Point\\nFlags: real\\nNo. Variables: 1\\nNo. Points: 1\\n'
        'Variables:\\n\\t0\\tv(a)\\tvoltage\\nBinary:\\n')
open(sys.argv[sys.argv.index('-r') + 1], 'wb').write(head.encode() + struct.pack('d', v))
"""


@pytest.mark.parametrize('body, state, returncode', [
    ('', 'STABLE', 0),
    ('v = v if v == 2 else -v', 'UNSTABLE', 0),
    ('if v != 2: sys.exit(1)', 'UNSTABLE', 0),
    ('sys.exit(1)', 'CONTROL_FAILED', 1),
    ('v = v + 1', 'CONTROL_FAILED', 1),
])
def test_unstable_needs_a_control_that_reproduces_the_reference(tmp_path, body, state, returncode):
    case = tmp_path / 'run/cases/c/primary'
    case.mkdir(parents=True)
    (case / 'fixture.cir').write_text('* t\nV1 a 0 2\n.op\n.end\n')
    (case / 'comparison.json').write_text(json.dumps(dict(
        case_id='c', variant='primary', status='MISMATCH', required_signals=['v(a)'],
        reference=dict(ok=True, values={'v(a)': 2.0}))))
    simulator = tmp_path / 'ngspice'
    simulator.write_text(SIMULATOR.format(python=sys.executable, body=body))
    simulator.chmod(0o755)
    (tmp_path / 'spinit').write_text('')
    # Relative paths: the simulator runs in another directory.
    tool = Path(__file__).resolve().parents[1] / 'reference_stability.py'
    proc = subprocess.run([sys.executable, str(tool), 'run', '--output', 'out', '--ngspice', './ngspice',
                           '--spinit', 'spinit', '--jobs', '1'], cwd=tmp_path, env=dict(os.environ),
                          capture_output=True, text=True)
    assert proc.returncode == returncode, proc.stderr
    assert json.loads((tmp_path / 'out/fixtures.jsonl').read_text())['state'] == state
