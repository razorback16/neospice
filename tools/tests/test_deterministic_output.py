"""Two runs of one deck normalize to equal bytes for both simulators."""
from pathlib import Path
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import deterministic_output as do

DATA = Path(__file__).parent / 'data' / 'deterministic_output'


def raw_pair(name):
    return DATA / 'run_a' / name, DATA / 'run_b' / name


def test_fixture_runs_differ_before_normalizing():
    for name in ('neospice.raw', 'ngspice.raw'):
        a, b = raw_pair(name)
        assert a.read_bytes() != b.read_bytes()


def test_neospice_raw_two_runs_equal():
    a, b = raw_pair('neospice.raw')
    assert do.normalize_neospice_raw(a) == do.normalize_neospice_raw(b)


def test_ngspice_raw_two_runs_equal():
    a, b = raw_pair('ngspice.raw')
    assert do.normalize_ngspice_raw(a) == do.normalize_ngspice_raw(b)


def test_raw_keeps_header_payload_and_variable_order():
    for fn, name in ((do.normalize_neospice_raw, 'neospice.raw'), (do.normalize_ngspice_raw, 'ngspice.raw')):
        data = fn(DATA / 'run_a' / name)
        assert b'Date:' not in data and b'Build ' not in data
        assert b'Plotname: AC Analysis\n' in data and b'Flags: complex\n' in data
        assert data.index(b'frequency') < data.index(b'Binary:\n')
        header, payload = data.split(b'Binary:\n')
        assert len(payload) == 3 * 4 * 16 if b'No. Variables: 4' in header else len(payload) % 16 == 0


def test_raw_payload_difference_is_kept(tmp_path):
    a = DATA / 'run_a' / 'neospice.raw'
    data = bytearray(a.read_bytes())
    data[-1] ^= 1
    changed = tmp_path / 'changed.raw'
    changed.write_bytes(bytes(data))
    assert do.normalize_neospice_raw(changed) != do.normalize_neospice_raw(a)


def test_truncated_payload_is_rejected(tmp_path):
    a = DATA / 'run_a' / 'neospice.raw'
    short = tmp_path / 'short.raw'
    short.write_bytes(a.read_bytes()[:-8])
    with pytest.raises(ValueError):
        do.normalize_neospice_raw(short)


def test_multiple_plots_each_lose_their_date(tmp_path):
    data = (DATA / 'run_a' / 'ngspice.raw').read_bytes()
    doubled = tmp_path / 'two.raw'
    doubled.write_bytes(data + data)
    out = do.normalize_ngspice_raw(doubled)
    assert out.count(b'Title:') == 2 and b'Date:' not in out


@pytest.mark.parametrize('simulator', ['neospice', 'ngspice'])
def test_logs_of_two_runs_equal(simulator):
    a = (DATA / 'run_a' / f'{simulator}.log').read_text()
    b = (DATA / 'run_b' / f'{simulator}.log').read_text()
    assert do.normalize_log(a, simulator) == do.normalize_log(b, simulator)


def test_ngspice_log_drops_statistics_and_keeps_the_rest():
    text = (DATA / 'run_a' / 'ngspice.log').read_text()
    out = do.normalize_log(text, 'ngspice')
    for dropped in ('Total analysis time', 'Total elapsed time', 'DRAM', 'program size',
                    'Shared ngspice pages', 'Text (code) pages', 'Stack =', 'Library pages'):
        assert dropped not in out
    kept = [l for l in text.splitlines(True) if l in out.splitlines(True)]
    assert 'No. of Data Rows : 3\n' in kept
    assert 'Circuit: * rc ac\n' in out
    assert [l for l in out.splitlines(True)] == [l for l in text.splitlines(True) if l in out.splitlines(True)]


def test_neospice_log_drops_timing_line_and_elapsed_field():
    text = 'Results written to x.raw\n[neospice] parse=1 ms, sim=2 ms, write=3 ms, total=6 ms\n'
    assert do.normalize_log(text, 'neospice') == 'Results written to x.raw\n'
    assert do.normalize_log('{"a": 1, "elapsed_seconds": 0.5, "b": 2}\n', 'neospice') == '{"a": 1,  "b": 2}\n'
    assert do.normalize_log('  "elapsed_seconds": 0.25,\n', 'neospice') == ''


def test_other_log_text_is_not_touched():
    text = 'Warning: time step too small\nelapsed on the node\nStackoverflow guard\n'
    assert do.normalize_log(text, 'ngspice') == text
    assert do.normalize_log(text, 'neospice') == text


def test_unknown_simulator_rejected():
    with pytest.raises(ValueError):
        do.normalize_log('x', 'spectre')


def test_ngspice_uninitialised_reference_imaginary_slot_is_masked():
    import struct
    data = do.normalize_ngspice_raw(DATA / 'run_a' / 'ngspice.raw')
    payload = data.split(b'Binary:\n')[1]
    assert struct.unpack('2d', payload[:16]) == (1000.0, 0.0)
    # real data columns are never masked
    assert struct.unpack('2d', payload[16:32]) != (0.0, 0.0)
