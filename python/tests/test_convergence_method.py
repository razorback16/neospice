"""``status.convergence_method`` for every way the operating point is found."""
from pathlib import Path

import pytest

import neospice

CIRCUITS = Path(__file__).resolve().parents[2] / "tests/circuits"


def test_all_methods_are_bound():
    names = set(neospice.ConvergenceMethod.__members__)
    assert {"DIRECT", "GMIN_STEPPING", "SOURCE_STEPPING", "PSEUDO_TRANSIENT",
            "OP_TRANSIENT", "GAIN_HOMOTOPY"} <= names


@pytest.mark.parametrize("name", [
    "dctran47_optran_start",
    "jfet_off",
    "mes_off",
])
def test_op_transient_method_is_readable(name):
    sim = neospice.Simulator()
    result = sim.run_dc(sim.parse((CIRCUITS / f"{name}.cir").read_text()))
    assert result.status.converged
    assert result.status.convergence_method == neospice.ConvergenceMethod.OP_TRANSIENT


def test_direct_method_is_readable():
    sim = neospice.Simulator()
    result = sim.run_dc(sim.parse("* divider\nv1 a 0 2\nr1 a b 1k\nr2 b 0 1k\n.op\n.end\n"))
    assert result.status.convergence_method == neospice.ConvergenceMethod.DIRECT
