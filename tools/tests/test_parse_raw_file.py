"""Unit tests for compare_kicad_models.parse_raw_file multi-plot selection.

Regression guard for the tube.lib "ng=0 everywhere" harness artifact: a single
.raw file may contain several plots (ngspice honors stray file-scope
.AC/.TRAN/.TEMP cards left in included libraries and emits
[AC Analysis, Operating Point, Transient Analysis] into one raw). The parser
must select the Operating Point plot, not blindly take the first (often a
stimulus-free AC plot full of zeros/denormals stored 16 bytes/value).
"""

from __future__ import annotations

import struct
import sys
from pathlib import Path

# compare_kicad_models lives in tools/ (one level up from tools/tests/).
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from compare_kicad_models import (  # noqa: E402
    assign_internal_names, normalize_vector_name, parse_raw_file, parse_raw_plots)


def _emit_plot(plotname, complex_flag, variables, point):
    """Build one SPICE-raw plot block (header + binary first data point).

    `variables` is a list of names; `point` is a parallel list of float values.
    For complex plots each value is stored as 16 bytes (re, im); we store the
    given value as the real part and 0.0 as the imaginary part.
    """
    flags = "complex" if complex_flag else "real"
    lines = [
        f"Plotname: {plotname}",
        f"Flags: {flags}",
        f"No. Variables: {len(variables)}",
        "No. Points: 1",
        "Variables:",
    ]
    for i, name in enumerate(variables):
        lines.append(f"\t{i}\t{name}\tvoltage")
    lines.append("Binary:\n")
    header = "\n".join(lines).encode("utf-8")

    payload = b""
    for v in point:
        if complex_flag:
            payload += struct.pack("d", v) + struct.pack("d", 0.0)
        else:
            payload += struct.pack("d", v)
    return header + payload


def _write_raw(tmp_path, blocks):
    path = tmp_path / "test.raw"
    path.write_bytes(b"".join(blocks))
    return str(path)


def test_selects_operating_point_over_leading_ac_plot(tmp_path):
    """Mimics tube.lib: leading complex AC plot of zeros, then real OP plot."""
    variables = ["v(in_p)", "v(net_g)", "v(net_k)"]
    ac = _emit_plot("AC Analysis", True, variables, [0.0, 0.0, 0.0])
    op = _emit_plot("Operating Point", False, variables, [0.5, 0.0, 0.4708922919])
    tran = _emit_plot("Transient Analysis", False, variables, [0.5, 0.0, 0.47])
    path = _write_raw(tmp_path, [ac, op, tran])

    vals = parse_raw_file(path)
    assert vals is not None
    assert vals["v(in_p)"] == 0.5
    assert abs(vals["v(net_k)"] - 0.4708922919) < 1e-12
    assert vals["v(net_g)"] == 0.0


def test_single_operating_point_plot(tmp_path):
    """neospice-style raw: a single real Operating Point plot."""
    variables = ["v(in_p)", "v(net_k)"]
    op = _emit_plot("Operating Point", False, variables, [0.5, 0.4708922923])
    path = _write_raw(tmp_path, [op])

    vals = parse_raw_file(path)
    assert vals is not None
    assert vals["v(in_p)"] == 0.5
    assert abs(vals["v(net_k)"] - 0.4708922923) < 1e-12


def test_falls_back_to_first_real_plot_when_no_op(tmp_path):
    """No Operating Point plot: prefer the first real (non-complex) plot."""
    variables = ["v(a)", "v(b)"]
    ac = _emit_plot("AC Analysis", True, variables, [0.0, 0.0])
    tran = _emit_plot("Transient Analysis", False, variables, [1.0, 2.0])
    path = _write_raw(tmp_path, [ac, tran])

    vals = parse_raw_file(path)
    assert vals is not None
    assert vals["v(a)"] == 1.0
    assert vals["v(b)"] == 2.0


def test_missing_file_returns_none(tmp_path):
    assert parse_raw_file(str(tmp_path / "nope.raw")) is None


def test_op_comparison_does_not_substitute_a_transient_point(tmp_path):
    path = _write_raw(tmp_path, [_emit_plot('Transient Analysis', False, ['v(a)'], [1.0])])
    assert parse_raw_file(path, require_operating_point=True) is None


def test_op_comparison_rejects_complex_plot(tmp_path):
    path = _write_raw(tmp_path, [_emit_plot('Operating Point', True, ['v(a)'], [1.0])])
    assert parse_raw_file(path, require_operating_point=True) is None


def test_rejects_truncated_payload_and_zero_points(tmp_path):
    data = _emit_plot('Operating Point', False, ['v(a)', 'v(b)'], [1.0, 2.0])
    path = _write_raw(tmp_path, [data[:-4]])
    assert parse_raw_file(path) is None
    path = _write_raw(tmp_path, [data.replace(b'No. Points: 1', b'No. Points: 0')])
    assert parse_raw_file(path) is None


def test_rejects_nonfinite_values(tmp_path):
    for bad in [float('nan'), float('inf'), -float('inf')]:
        path = _write_raw(tmp_path, [_emit_plot('Operating Point', False, ['v(a)'], [bad])])
        assert parse_raw_file(path) is None


# ngspice 47 cuts XSPICE branch vectors at "#branch" when it writes a raw file
# (frontend/outitf.c:1022-1041), so two auto-bridged DACs give two columns with
# the same name. Columns of the two-DAC deck tests/circuits/mixed_signal/harness/
# two_dac.cir, as ngspice 47 writes them.
TWO_DAC_COLUMNS = ['v(a)', 'v(b)', 'v(y)', 'v(z)', 'i(vb)', 'i(va)',
                   'i(auto_dac3)', 'i(auto_dac3)']
TWO_DAC_VALUES = [5.0, 5.0, 3.3, 3.3, 0.0, 0.0, -3.3e-3, -1.65e-3]
# ngSpice_AllVecs lists the same plot newest first.
TWO_DAC_LIBRARY = ['auto_dac3#branch_1_1', 'auto_dac3#branch_1_0', 'va#branch',
                   'vb#branch', 'z', 'y', 'b', 'a']


def test_duplicate_names_are_kept_as_separate_ordered_columns(tmp_path):
    path = _write_raw(tmp_path, [_emit_plot('Operating Point', False,
                                          TWO_DAC_COLUMNS, TWO_DAC_VALUES)])
    vals = parse_raw_file(path, require_operating_point=True)
    assert list(vals) == ['v(a)', 'v(b)', 'v(y)', 'v(z)', 'i(vb)', 'i(va)',
                          'i(auto_dac3)#0', 'i(auto_dac3)#1']
    assert vals['i(auto_dac3)#0'] == -3.3e-3
    assert vals['i(auto_dac3)#1'] == -1.65e-3
    # A name that occurs once keeps its plain key.
    assert vals['v(a)'] == 5.0
    plot = parse_raw_plots(path)['operating_point']
    assert [c['name'] for c in plot['columns']] == TWO_DAC_COLUMNS
    assert [c['occurrence'] for c in plot['columns'][6:]] == [0, 1]


def test_duplicate_columns_map_to_internal_names_by_ordinal(tmp_path):
    path = _write_raw(tmp_path, [_emit_plot('Operating Point', False,
                                          TWO_DAC_COLUMNS, TWO_DAC_VALUES)])
    columns = parse_raw_plots(path)['operating_point']['columns']
    names = assign_internal_names(columns, TWO_DAC_LIBRARY)
    assert names == ['a', 'b', 'y', 'z', 'vb#branch', 'va#branch',
                     'auto_dac3#branch_1_0', 'auto_dac3#branch_1_1']
    # The library value of each internal name is the raw column value.
    library_values = {'auto_dac3#branch_1_0': -3.3e-3, 'auto_dac3#branch_1_1': -1.65e-3}
    for column, name in zip(columns[6:], names[6:]):
        assert column['value'] == library_values[name]
    # Fewer library vectors than file columns: the unmatched column is None.
    assert assign_internal_names(columns, TWO_DAC_LIBRARY[1:])[6:] == ['auto_dac3#branch_1_0', None]


def test_normalize_vector_name_cuts_xspice_branches():
    assert normalize_vector_name('auto_dac3#branch_1_0') == 'i(auto_dac3)'
    assert normalize_vector_name('V1#branch') == 'i(v1)'
    assert normalize_vector_name('Out') == 'v(out)'
    assert normalize_vector_name('v(out)') == 'v(out)'
    assert normalize_vector_name('time') == 'time'


def test_zero_column_operating_point_is_accepted(tmp_path):
    """A pure digital .op has no analog column; ngspice 47 still writes the plot."""
    path = _write_raw(tmp_path, [_emit_plot('Operating Point', False, [], [])])
    assert parse_raw_file(path, require_operating_point=True) == {}
    result = parse_raw_plots(path)
    assert result['plot_complete']
    assert result['operating_point']['columns'] == []
    assert result['extra_analyses'] == []


def test_zero_column_plot_is_not_a_fallback_for_a_missing_operating_point(tmp_path):
    path = _write_raw(tmp_path, [_emit_plot('Transient Analysis', False, [], [])])
    assert parse_raw_file(path) is None
    assert parse_raw_file(path, require_operating_point=True) is None


def test_other_plots_are_recorded_as_extra_analyses(tmp_path):
    """dig167.lib carries a file-scope .tran; its plot must not mix into the OP."""
    op = _emit_plot('Operating Point', False, ['v(in)', 'v(out)'], [2.0, 1.0])
    tran = _emit_plot('Transient Analysis', False, ['time', 'v(out)'], [0.0, 9.0])
    ac = _emit_plot('AC Analysis', True, ['frequency', 'v(out)'], [1.0, 9.0])
    path = _write_raw(tmp_path, [tran, op, ac])
    assert parse_raw_file(path, require_operating_point=True) == {'v(in)': 2.0, 'v(out)': 1.0}
    result = parse_raw_plots(path)
    assert [c['name'] for c in result['operating_point']['columns']] == ['v(in)', 'v(out)']
    assert [(e['plotname'], e['flags'], e['num_vars'], e['num_points'])
            for e in result['extra_analyses']] == [
        ('Transient Analysis', 'real', 2, 1), ('AC Analysis', 'complex', 2, 1)]
    assert result['plot_complete']


def test_incomplete_operating_point_is_reported_not_completed(tmp_path):
    data = _emit_plot('Operating Point', False, ['v(a)', 'v(b)'], [1.0, 2.0])
    path = _write_raw(tmp_path, [data[:-4]])
    result = parse_raw_plots(path)
    assert result['operating_point']['complete'] is False
    assert not result['plot_complete']
