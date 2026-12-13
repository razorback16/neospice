"""``keepopinfo_plot`` on the AC, noise and pole-zero results.

Under ``.options keepopinfo`` ngspice 47 writes the operating point of AC,
noise and ``.pz`` as one more real plot before the analysis's own plot
(acan.c:155-166, noisean.c:221-234, pzan.c:53-65). neospice keeps that plot
as ``ACResult``/``NoiseResult``/``PZResult::keepopinfo_plot``; Python exposes
it as a ``DCResult``, or None without the option. The raw-file comparison with
ngspice 47 is in tests/circuits/mixed_signal/analog_keepopinfo/.
"""
from pathlib import Path

import pytest

import neospice

FIXTURES = Path(__file__).resolve().parents[2] / "tests/circuits/mixed_signal/analog_keepopinfo"


def run_deck(name, keep=True):
    text = (FIXTURES / name).read_text()
    if not keep:
        lines = text.splitlines(keepends=True)
        text = "".join(ln for ln in lines if ln.strip().lower() != ".options keepopinfo")
        assert len(text) < sum(len(ln) for ln in lines)
    sim = neospice.Simulator()
    return sim.run(sim.parse(text))


def op_of(name):
    """The .op of the same circuit, for the operating-point values."""
    lines = (FIXTURES / name).read_text().splitlines()
    body = [ln for ln in lines if not ln.lower().startswith((".ac", ".noise", ".pz", ".options"))]
    body.insert(-1, ".op")
    sim = neospice.Simulator()
    return sim.run(sim.parse("\n".join(body) + "\n")).dc


@pytest.mark.parametrize("deck, attr, nodes", [
    ("keepopinfo_ac_diode.cir", "ac", ["a", "b"]),
    ("keepopinfo_noise_bjt.cir", "noise", ["a", "b", "c", "d"]),
    ("keepopinfo_pz_mos.cir", "pz", ["a", "b", "c"]),
])
def test_keepopinfo_plot(deck, attr, nodes):
    result = getattr(run_deck(deck), attr)
    plot = result.keepopinfo_plot
    assert isinstance(plot, neospice.DCResult)
    op = op_of(deck)
    for node in nodes:
        assert plot.voltage(node) == pytest.approx(op.voltage(node), rel=1e-9, abs=1e-12)

    assert getattr(run_deck(deck, keep=False), attr).keepopinfo_plot is None
