"""Pin the support-matrix extractor's semantics.

`--check` catches a stale document, but not a regex change that silently
reclassifies cells: that just prints "regenerate", and whoever regenerates has
no reason to look. These assertions are the known answers the extractor was
validated against when it was written, so a semantic drift fails here instead.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import support_matrix as sm

CELLS = sm.collect()


def tier(device, analysis, test):
    """Which tier `test` lands in for this cell, or None."""
    for t, entries in CELLS.get(device, {}).get(analysis, {}).items():
        if any(test in name for name, _ in entries):
            return t
    return None


def test_self_heating_regression_verifies_dc():
    # It compares an isothermal VDMOS operating point against ngspice 47.
    assert tier('VDMOS', 'dc_op', 'SelfHeatingFailsExplicitlyAndOnlyThatForm') == 'V'


def test_self_heating_throw_is_not_read_as_an_analysis_rejection():
    # The EXPECT_THROW is on load(), not on an analysis, so it must not mark
    # any cell X -- otherwise the same test would both verify and reject.
    for analysis, states in CELLS['VDMOS'].items():
        assert not any('SelfHeating' in n for n, _ in states.get('X', [])), analysis


def test_unsupported_noise_is_a_rejection_not_a_verification():
    assert tier('VDMOS', 'noise', 'RejectsUnsupportedNoise') == 'X'


def test_vdmos_ac_is_reference_verified():
    # vdmosacld.c is translated from 47; the test compares with ngspice 47.
    assert tier('VDMOS', 'ac', 'AcSmallSignalMatchesNgspice47') == 'V'


def test_ltra_transient_is_reference_verified():
    assert tier('O (LTRA)', 'transient', 'TransientRC') == 'V'


def test_audit_test_that_cannot_fail_is_excluded():
    # Compares at 1e30 and asserts EXPECT_TRUE(true).
    for device, analyses in CELLS.items():
        for analysis, states in analyses.items():
            for entries in states.values():
                assert not any('BSIM4v7_DC_Audit_BiasRegions' in n for n, _ in entries)
    assert any('BSIM4v7_DC_Audit_BiasRegions' in n for n, _ in sm.NON_ASSERTING)


def test_bjt_compare_file_credits_only_tests_that_call_ngspice():
    # tests/devices/bjt/test_bjt_compare.cpp mixes ngspice 47 comparisons
    # (added by the 47 re-migration) with self-consistency tests. Only the
    # tests that make their own reference call may confer V coverage.
    transient = CELLS['BJT (Gummel-Poon)']['transient']
    verified = {name for name, _ in transient.get('V', [])}
    assert 'BJTValidation.QuasiSaturationTransientMatchesNgspice47' in verified
    assert 'BJTValidation.CeAmplifierTransient' not in verified
    assert any(name == 'BJTValidation.CeAmplifierTransient'
               for name, _ in transient.get('~', []))


def test_analyses_with_no_reference_path_have_no_verified_cell():
    for analysis in ('tf', 'sens', 'pz', 'four'):
        for device, analyses in CELLS.items():
            assert not analyses.get(analysis, {}).get('V'), (device, analysis)


def test_no_verified_cell_needs_a_tolerance_wider_than_1e_3():
    # Every comparator tolerance behind a V cell is at most 1e-3 relative.
    wide = {k: v for k, v in sm.WIDE.items() if v > 1e-3}
    assert not wide, wide


def test_file_helpers_credit_the_tests_that_call_them():
    # tests/devices/bsim3v32/test_bsim3v32_compare.cpp defines reference
    # helpers between TESTs. Their analyses belong to the tests that call them,
    # not to the TEST that happens to precede the helper in the file.
    noise = {name for name, _ in CELLS['BSIM3v32']['noise'].get('V', [])}
    assert 'BSIM3v32Validation.Version322NoiseMatchesNgspice47' in noise
    assert 'BSIM3v32Validation.NMOS_AC_NonZero_Output' not in noise
