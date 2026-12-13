"""Python surface of the phase 6 event outputs (task 6.12; plan D7, D10, U1, U4).

- ``Simulator.parse(text, input_dir=None)``: text input with a deck directory
  for the data files of file-backed code models (U4);
- ``Simulator.eprint(result, nodes)`` and ``EventResult.eprint``: the text of
  ngspice 47's ``eprint`` (D10), checked against the ngspice goldens;
- ``events`` on the DC sweep, AC and noise results, ``statistics`` and
  ``messages`` of an ``EventResult``.

The byte-level checks of the eprint layout are the C++ tests
(tests/unit/test_eprint.cpp, test_event_analysis_output.cpp).
"""
import os
from pathlib import Path

import pytest

import neospice

ROOT = Path(__file__).resolve().parents[2]
MS = ROOT / "tests/circuits/mixed_signal"
REFUSED = "of a circuit with XSPICE event-driven instances is not supported yet"


def eprint_span(text):
    """compare_digital_reference.eprint_span."""
    i = text.find("\n**** Results Data ****\n")
    if i < 0:
        return None
    k = text.find("Transient analysis timestep backups:", i)
    end = text.find("\n", k) if k >= 0 else -1
    if end < 0:
        return text[i:]
    end += 1
    if text.startswith("\n\n", end):
        end += 2
    return text[i:end]


def golden_span(path):
    return eprint_span(Path(path).read_text())


def sim_psa():
    sim = neospice.Simulator()
    sim.set_ngbehavior("psa")
    return sim


def run_or_skip(sim, ckt):
    try:
        return sim.run(ckt)
    except Exception as exc:  # the analysis waits for tasks 6.10 / 6.11
        if REFUSED in str(exc):
            pytest.skip(str(exc))
        raise


def test_parse_with_input_dir_finds_the_data_file(tmp_path, monkeypatch):
    deck = MS / "models/file_sources/dsrc_basic_op.cir"
    text = deck.read_text()
    sim = sim_psa()
    by_path = sim.run(sim.load(str(deck))).events.values()
    assert by_path == {"d0": "0s", "d1": "1s"}

    # Text input with the deck directory: the same table is read.
    monkeypatch.chdir(tmp_path)
    with_dir = sim.run(sim.parse(text, input_dir=str(deck.parent))).events.values()
    assert with_dir == by_path

    # Text input without a deck directory resolves against the working
    # directory only (ngspice 47's API text path): the file is missing and
    # d_source keeps its outputs at the load defaults.
    without = sim.run(sim.parse(text)).events.values()
    assert without != by_path
    # Keyword form, None is the default.
    assert sim.run(sim.parse(text, input_dir=None)).events.values() == without


def test_eprint_operating_point_matches_the_golden():
    sim = sim_psa()
    res = sim.run(sim.load(str(MS / "dc/startup_feedback_gates.cir")))
    text = sim.eprint(res, ["q", "qb"])
    assert text.rc == 0
    assert text.err == ""
    golden = golden_span(MS / "analyses/eprint/goldens/eprint_op_phase3.eprint.stdout")
    assert text.out == golden
    assert str(text) == golden
    # The same text from the EventResult itself.
    assert res.events.eprint(["q", "qb"]).out == golden
    st = res.events.statistics
    assert (st.op_alternations, st.op_load_calls, st.op_event_passes) == (2, 22, 4)
    assert res.events.messages == []


def test_eprint_errors():
    sim = sim_psa()
    res = sim.run(sim.load(str(MS / "dc/startup_feedback_gates.cir")))
    bad = sim.eprint(res, ["q", "nosuchnode"])
    assert bad.rc == 1
    assert bad.out == ""
    assert bad.err == "ERROR - Node nosuchnode is not an event node.\n"
    many = sim.eprint(res, ["q"] * 94)
    assert many.err == "ERROR - eprint currently limited to 93 arguments\n"
    assert sim.eprint(res, ["q"] * 93).rc == 0
    usage = sim.eprint(res, [])
    assert usage.out == "Usage: eprint <node1> <node2> ...\n"

    analog = neospice.Simulator()
    ares = analog.run(analog.parse("* rc\nv1 a 0 1\nr1 a 0 1k\n.op\n.end\n"))
    assert analog.eprint(ares, ["a"]).err == "ERROR - Node a is not an event node.\n"


def test_eprint_precision_from_numdgt():
    sim = sim_psa()
    sim.set_command("numdgt=3")
    res = sim.run(sim.load(str(MS / "tran/hysteresis.cir")))
    out = sim.eprint(res, ["din"]).out
    assert "\n0.000e+00    0s\n" in out
    assert res.analysis_events[-1].analysis == "tran"


def test_dc_sweep_events_and_eprint():
    sim = sim_psa()
    res = run_or_skip(sim, sim.load(str(MS / "analyses/dc/dc_threshold_exact.cir")))
    events = res.dc_sweep.events
    assert events is not None
    assert events.analysis == "dc"
    assert [n.name for n in events.nodes] == ["d", "db"]
    assert res.analysis_events[-1].analysis == "dc"
    g = MS / "analyses/eprint/goldens/eprint_dc_threshold_reverse"
    warm = Path(f"{g}.warm.eprint.stdout")
    golden = golden_span(warm if warm.exists() else f"{g}.eprint.stdout")
    assert sim.eprint(res, ["db", "d"]).out == golden


def test_ac_events_and_eprint():
    sim = sim_psa()
    res = run_or_skip(sim, sim.load(str(MS / "analyses/ac/ac_adc_dac_loop.cir")))
    events = res.ac.events
    assert events is not None
    assert events.analysis == "ac"
    assert all(p.op for n in events.nodes for p in n.points)
    golden = golden_span(MS / "analyses/eprint/goldens/eprint_ac_loop.eprint.stdout")
    assert sim.eprint(res, ["db", "d"]).out == golden


def test_noise_events_and_eprint():
    sim = sim_psa()
    res = run_or_skip(sim, sim.load(str(MS / "analyses/noise/noise_dac_rn.cir")))
    events = res.noise.events
    assert events is not None
    assert events.analysis == "noise"
    golden = golden_span(MS / "analyses/eprint/goldens/eprint_noise_dac.eprint.stdout")
    assert sim.eprint(res, ["dd"]).out == golden


def test_analog_results_have_no_events():
    sim = neospice.Simulator()
    ckt = sim.parse("* rc\nv1 a 0 dc 1 ac 1\nr1 a b 1k\nc1 b 0 1n\n.ac dec 2 1k 10k\n.end\n")
    res = sim.run(ckt)
    assert res.ac.events is None
    assert res.analysis_events == []
