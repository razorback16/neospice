"""The permission of the code models that start code named by a netlist:
``Simulator.set_allow_external_code`` (``d_process`` and ``d_cosim``)."""
import os
import stat
import sys

import pytest

import neospice

PROGRAM = f"""#!{sys.executable}
import sys
data, out = sys.stdin.buffer, sys.stdout.buffer
data.read(3)
out.write(bytes([1, 1, 1]))
out.flush()
while len(data.read(9)) == 9:
    out.write(b"\\x01")
    out.flush()
"""

DECK = """a program behind two pipes
v1 a 0 pulse(0 5 10n 1n 1n 20n 50n)
aad [a] [clk] ad
.model ad adc_bridge(in_low=1 in_high=2)
ap [clk] clk null [y] prog
.model prog d_process(process_file="./program")
ada [y] [o] da
.model da dac_bridge(out_low=0 out_high=5)
r1 o 0 1k
.tran 1n 100n
.end
"""


@pytest.mark.skipif(sys.platform == "win32", reason="d_process needs pipes and fork")
def test_permission(tmp_path, monkeypatch):
    program = tmp_path / "program"
    program.write_text(PROGRAM)
    program.chmod(program.stat().st_mode | stat.S_IXUSR)
    monkeypatch.chdir(tmp_path)

    with pytest.raises(Exception, match="set_allow_external_code"):
        neospice.Simulator().parse(DECK)

    sim = neospice.Simulator()
    sim.set_allow_external_code(True)
    result = sim.run(sim.parse(DECK))
    assert result.transient.voltage("o")[-1] == pytest.approx(5.0)
    with pytest.raises(ChildProcessError):
        os.waitpid(-1, os.WNOHANG)

    sim.set_allow_external_code(False)
    with pytest.raises(Exception, match="off by default"):
        sim.parse(DECK)
