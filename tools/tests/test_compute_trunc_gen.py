"""Tests for compute_trunc generation in gen_adapter.py."""

from ngspice_migrate.gen_adapter import extract_charge_offsets


def test_extract_charge_offsets_from_load():
    """Extract charge state offsets from NIintegrate calls in translated load."""
    load_source = """
    error = NIintegrate(ckt,&geq,&ceq,capbd,here->BSIM4v7qbd);
    if(error) return(error);
    error = NIintegrate(ckt,&geq,&ceq,capbs,here->BSIM4v7qbs);
    if(error) return(error);
    error = NIintegrate(ckt,&gcqgb,&cqgate,cqgate,here->BSIM4v7qg);
    """
    offsets = extract_charge_offsets(load_source, "BSIM4v7")
    assert "BSIM4v7qbd" in offsets
    assert "BSIM4v7qbs" in offsets
    assert "BSIM4v7qg" in offsets


def test_extract_charge_offsets_empty():
    """No NIintegrate calls returns empty list."""
    offsets = extract_charge_offsets("x = 1;", "DIO")
    assert offsets == []


def test_generated_compute_trunc_has_lte():
    """Generated compute_trunc delegates charge LTE to the shared helper."""
    from ngspice_migrate.gen_adapter import _gen_compute_trunc
    code = _gen_compute_trunc(None, ["DIOcapCharge"], [])
    assert "ckt_terr(inst_.DIOcapCharge, states, ctx, opts, dt_min);" in code
    assert "{state0_, state1_, state2_, state3_}" in code
    assert "dt_min" in code
    assert "inst_.DIOcapCharge" in code
    assert "TODO" not in code


def test_generated_compute_trunc_uses_override():
    """charge_states descriptor override uses numeric offsets."""
    from ngspice_migrate.gen_adapter import _gen_compute_trunc
    code = _gen_compute_trunc(None, [], [3])
    assert "state_base_ + 3" in code
    assert "TODO" not in code


# ---------------------------------------------------------------------------
# The ngspice 47 *trunc.c routine is the state list of compute_trunc
# ---------------------------------------------------------------------------

import os
from pathlib import Path

import pytest

from ngspice_migrate.descriptor import load_descriptor
from ngspice_migrate.gen_adapter import (
    _gen_compute_trunc,
    _state_offset_expr,
    extract_trunc_states,
)

_ROOT = Path(__file__).resolve().parents[2]
_SOURCE = Path(os.environ.get("NGSPICE_DIR") or _ROOT / "third_party/ngspice47-reference/source")
_DEVICES = _SOURCE / "src/spicelib/devices"
_DESCRIPTORS = _ROOT / "tools/descriptors"
_OPT_OUT = "NEOSPICE_ALLOW_MISSING_NGSPICE_SOURCE"


def _read_47(rel: str) -> str:
    path = _DEVICES / rel
    if not path.exists():
        message = (f"ngspice 47 source not found at {path}. Build it with "
                   "scripts/build-ngspice47-reference.sh and set NGSPICE_DIR, or set "
                   f"{_OPT_OUT}=1 to record a deliberate opt-out (see docs/building.md).")
        if os.environ.get(_OPT_OUT) == "1":
            pytest.skip(message)
        pytest.fail(message)
    return path.read_text(encoding="utf-8", errors="replace")


def test_b4soitrunc_checks_only_qb_qg_qd():
    """b4soitrunc.c checks qb, qg and qd; the STEPDEBUG blocks guard nothing."""
    states = extract_trunc_states(_read_47("bsimsoi/b4soitrunc.c"), "B4SOI")
    assert states == ["B4SOIqb", "B4SOIqg", "B4SOIqd"]


def test_hfettrunc_checks_only_qgs_qgd():
    """hfettrunc.c checks qgs and qgd, not the qds that hfetload.c integrates."""
    states = extract_trunc_states(_read_47("hfet1/hfettrunc.c"), "HFETA")
    assert states == ["HFETAqgs", "HFETAqgd"]


def test_conditional_cktterr_is_not_flattened():
    """bjttrunc.c checks qbcx only with RCO given: no flat list for it."""
    assert extract_trunc_states(_read_47("bjt/bjttrunc.c"), "BJT") is None


def test_state_offset_expr_resolves_state_macros():
    def_content = (
        "#define HFETAqgs   HFETAstate+10\n"
        "#define HFETAvgs   HFETAstate \n"
        "/* #define HFETAqx HFETAstate + 99 */\n"
    )
    assert _state_offset_expr("HFETAqgs", def_content, "HFETAstate") == "state_base_ + 10"
    assert _state_offset_expr("HFETAvgs", def_content, "HFETAstate") == "state_base_ + 0"
    assert _state_offset_expr("HFETAqx", def_content, "HFETAstate") == "inst_.HFETAqx"


@pytest.mark.parametrize("descriptor, trunc, def_header, expected", [
    ("bsimsoi.yaml", "bsimsoi/b4soitrunc.c", "bsimsoi/b4soidef.h", [12, 14, 16]),
    ("hfet1.yaml", "hfet1/hfettrunc.c", "hfet1/hfetdefs.h", [10, 12]),
])
def test_compute_trunc_follows_trunc_file_over_load(descriptor, trunc, def_header, expected):
    """The trunc_file list wins over every NIintegrate charge of the load."""
    desc = load_descriptor(_DESCRIPTORS / descriptor)
    assert desc.trunc_file == Path(trunc).name
    states = extract_trunc_states(_read_47(trunc), desc.prefix)
    code = _gen_compute_trunc(desc, ["SHOULD_NOT_APPEAR"], [], trunc_states=states,
                              def_content=_read_47(def_header))
    terr = [line.strip() for line in code.splitlines() if "ckt_terr(" in line]
    assert terr == [f"ckt_terr(state_base_ + {off}, states, ctx, opts, dt_min);"
                    for off in expected]
    assert "SHOULD_NOT_APPEAR" not in code
