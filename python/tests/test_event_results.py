"""Event-node results and ngspice-ordered operating-point columns (design 4.8).

The checks against the ngspice 47 goldens of programmatic event circuits are
the C++ tests (tests/unit/test_event_op.cpp, test_event_result.cpp). Here the
Python surface is checked: the raw labels, the analog .op (no columns, no
events), and the two-DAC deck end to end once the parser elaborates A cards
(skipped while the deck stops with "event simulation is not yet available").
"""
import gzip
import json
from pathlib import Path

import pytest

import neospice

ROOT = Path(__file__).resolve().parents[2]
DC = ROOT / "tests/circuits/mixed_signal/dc"


def test_raw_labels():
    assert neospice.raw_label("a") == "v(a)"
    assert neospice.raw_label("va#branch") == "i(va)"
    assert neospice.raw_label("auto_dac3#branch_1_0") == "i(auto_dac3)"
    assert neospice.raw_label("auto_dac3#branch_1_1") == "i(auto_dac3)"
    assert neospice.raw_label("a1#ibranch_0_0") == "v(a1#ibranch_0_0)"


def test_analog_operating_point_has_no_event_results():
    sim = neospice.Simulator()
    ckt = sim.parse("* divider\nv1 a 0 2\nr1 a b 1k\nr2 b 0 1k\n.op\n.end\n")
    res = sim.run(ckt)
    assert res.events is None
    assert res.dc.events is None
    assert res.dc.columns is None
    assert res.dc.voltage("b") == pytest.approx(1.0)


def _golden_history(name):
    with gzip.open(DC / "goldens" / f"{name}.history.jsonl.gz", "rt") as fh:
        for line in fh:
            rec = json.loads(line)
            if rec["r"] == "history":
                return rec
    raise AssertionError("no history record")


def test_two_auto_dacs_round_trip():
    sim = neospice.Simulator()
    sim.define_variable("ngbehavior=psa")
    try:
        ckt = sim.load(str(DC / "two_auto_dacs.cir"))
        res = sim.run(ckt)
    except Exception as exc:  # the engine is not wired to the parser yet
        if "event simulation is not yet available" in str(exc):
            pytest.skip(str(exc))
        raise
    events = res.events
    assert events is not None and events.analysis == "dcop"
    golden = _golden_history("two_auto_dacs")
    assert [n.name for n in events.nodes] == [n["name"] for n in golden["nodes"]]
    for ours, ref in zip(events.nodes, golden["nodes"]):
        assert [(p.time, p.op, p.value) for p in ours.points] == [
            (float.fromhex(e["step"]), e["op"], e["val"]) for e in ref["entries"]]
    assert json.loads(events.to_json())["nodes"] == golden["nodes"]
    labels = [c.label for c in res.dc.columns]
    assert labels.count("i(auto_dac3)") == 2
    names = [c.name for c in res.dc.columns if c.current]
    assert "auto_dac3#branch_1_0" in names and "auto_dac3#branch_1_1" in names
    assert res.dc.current("auto_dac3#branch_1_1") == next(
        c.value for c in res.dc.columns if c.name == "auto_dac3#branch_1_1")


# --- transient (task 3.8) ---------------------------------------------------

def test_analog_transient_has_no_columns_or_events():
    sim = neospice.Simulator()
    ckt = sim.parse("* rc\nv1 in 0 pulse(0 1 0 1n 1n 1u 2u)\nr1 in out 1k\n"
                    "c1 out 0 1n\n.tran 10n 2u\n.end\n")
    res = sim.run(ckt)
    assert res.transient_events is None
    assert res.transient.events is None
    assert res.transient.columns is None
    assert len(res.transient.time) > 2


@pytest.mark.skip(reason="needs the production event transient (task 3.7); "
                  "the C++ test TransientEventOutput.DISABLED_CliEventTransientEndToEnd "
                  "covers the same deck through the CLI")
def test_event_transient_columns_and_events():
    sim = neospice.Simulator()
    sim.define_variable("ngbehavior=psa")
    ckt = sim.load(str(ROOT / "tests/circuits/mixed_signal/trace_smoke/xspice_inv_tran.cir"))
    res = sim.run(ckt)
    events = res.transient_events
    assert events is not None and events.analysis == "tran"
    assert res.transient.events is not None
    labels = [c.label for c in res.transient.columns]
    assert labels == ["v(in)", "v(out)", "i(va)", "i(a3)"]
    assert all(len(c.values) == len(res.transient.time) for c in res.transient.columns)
