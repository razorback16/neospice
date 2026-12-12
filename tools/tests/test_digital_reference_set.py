"""Reference-set records, port-count classification, tally and text-golden parsing."""
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import digital_reference_set as drs
import digital_text_goldens as dtg


def rec(**kw):
    base = dict(category='U', variant='primary', completed_op=False, duplicate_labels=[],
                port_count=None, last_stage='expand')
    base.update(kw)
    base['status'] = drs.status_of(base)
    return base


def test_port_count_read_from_message_with_stage():
    err = 'Too few parameters for subcircuit type "74ls00" (instance: x1)\n'
    pc = drs.port_count_failure('', err)
    assert pc['kind'] == 'too_few' and pc['stage'] == 'expand'
    assert pc['subckt'] == '74ls00' and pc['instance'] == 'x1'
    assert pc['source'] == 'frontend/subckt.c:1163-1174'
    assert drs.port_count_failure('', 'Too many parameters for subcircuit type "a" (instance: xq)')['kind'] == 'too_many'
    assert drs.port_count_failure('all fine', '') is None


def test_status_and_tally():
    rows = [rec(completed_op=True), rec(completed_op=True, duplicate_labels=['i(auto_dac3)']),
            rec(port_count=drs.port_count_failure('', 'Too few parameters for subcircuit type "a" (instance: x1)')),
            rec(category='N/O', port_count=drs.port_count_failure('', 'Too many parameters for subcircuit type "a" (instance: x1)')),
            rec(category='A', variant='isolated_driven')]
    table = drs.tally(rows)
    cell = table[('U+N/O', 'primary')]
    assert cell['cases'] == 4 and cell['completed_op'] == 2
    assert cell['completed_duplicate_labels'] == 1
    assert cell['too_few'] == 1 and cell['too_many'] == 1
    assert table[('A', 'isolated_driven')]['other_failure'] == 1
    assert ('A', 'primary') not in table


def test_hexfloat_is_exact():
    assert float.fromhex(drs.hexfloat(0.1)) == 0.1
    assert drs.hexfloat(3) == (3.0).hex()


STDOUT = ('ngspice 1 -> Note: x\nCircuit: * t\nTRANS_OUT  .subckt a b\nTRANS_OUT  .ends a\n\n'
          '999990000: * Auto-bridge sub-deck.\n999990003: auto_dac3 [ n ] [ n ] auto_dac\n'
          'ngspice 2 -> \t* t\n     1 : r1 a b 1k\n'
          'ngspice 3 -> Doing analysis\nngspice 4 -> ')


def test_extract_splits_stage_outputs():
    trans, bridge, listing = dtg.extract(STDOUT)
    assert trans == 'TRANS_OUT  .subckt a b\nTRANS_OUT  .ends a\n'
    assert bridge.count('\n') == 2 and bridge.startswith('999990000')
    assert listing.startswith('\t* t\n') and 'r1 a b 1k' in listing


def test_extract_failed_expansion_has_no_listing():
    out = 'ngspice 1 -> Circuit: * t\nTRANS_OUT  .ends a\nngspice 2 -> Error: no circuit loaded.\n'
    trans, bridge, listing = dtg.extract(out)
    assert trans and not bridge and listing is None


def test_stage_from_goldens():
    none = dict(trans_out='x', autobridge='', expand=None)
    listed = dict(trans_out='x', autobridge='', expand='y')
    bare = dict(trans_out='', autobridge='', expand=None)
    assert dtg.stage_from_goldens(none, False, 'expand', True) == 'expand'
    assert dtg.stage_from_goldens(none, False, 'op', True) == 'expand'
    assert dtg.stage_from_goldens(none, False, 'expand', False) == 'translate'
    assert dtg.stage_from_goldens(bare, False, 'expand', False) == 'read'
    assert dtg.stage_from_goldens(listed, False, 'expand', True) == 'bind'
    assert dtg.stage_from_goldens(listed, False, 'op', True) == 'op'
    assert dtg.stage_from_goldens(listed, True, 'op', True) == 'op'


def test_circuit_line_detection():
    assert dtg.circuit_printed(STDOUT)
    assert not dtg.circuit_printed('ngspice 1 -> Error: x\nngspice 2 -> ')


def test_blob_store_is_reproducible(tmp_path):
    a = dtg.write_blob(tmp_path / 'a', 'hello\n')
    b = dtg.write_blob(tmp_path / 'b', 'hello\n')
    assert a == b
    assert (tmp_path / 'a/blobs' / (a + '.txt.gz')).read_bytes() == (tmp_path / 'b/blobs' / (b + '.txt.gz')).read_bytes()
    assert dtg.read_blob(tmp_path / 'a', a) == 'hello\n'


def test_code_models_in_listing():
    listing = ('   687 : a.x1.au1 net_1a net_1y x1:d_au1_inv\n'
               '   688 : .model x1:d_au1_inv d_inverter(inertial_delay=true)\n'
               '    14 : .model auto_adc adc_bridge(in_low=1)\n'
               '    15 : .model auto_dac dac_bridge(out_low=0)\n'
               '    16 : .model dd d (is=1e-14)\n')
    assert drs.code_models_in(listing) == dict(adc_bridge=1, d_inverter=1, dac_bridge=1)


def test_counts_markdown_has_a_row_per_cell():
    text = drs.counts_markdown([rec(completed_op=True), rec(category='A')])
    assert '| A | primary |' in text and '| U | primary |' in text
