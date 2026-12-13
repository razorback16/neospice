"""Task 6.1: the case fields `data_files`, `warm` and `eprint` of tools/check_trace_build.py.

The helper tests need no simulator. The run tests need the unpatched reference CLI and the
trace CLI built from the current scripts/ngspice47-evt-trace.patch; they skip without them.
"""
import gzip
import hashlib
import json
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import types
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import check_trace_build as ctb  # noqa: E402

PATCH = ROOT / 'scripts' / 'ngspice47-evt-trace.patch'

DECK = b'''two gates on one swept node
va in 0 dc 0 ac 1
a1 [in] [d1] adc1
a2 [in] [d2] adc2
.include sub/models.inc
a3 [d1] [o1] dac1
a4 [d2] [o2] dac1
.model dac1 dac_bridge (out_low=0 out_high=1)
r1 o1 0 1k
r2 o2 0 1k
.dc va 0 1 0.25
.end
'''
MODELS = b'''.model adc1 adc_bridge (in_low=0.3 in_high=0.5)
.model adc2 adc_bridge (in_low=0.6 in_high=0.8)
'''


def reference_root():
    candidates = []
    if os.environ.get('NGSPICE47_ROOT'):
        candidates.append(Path(os.environ['NGSPICE47_ROOT']))
    candidates.append(ROOT / 'third_party' / 'ngspice47-reference')
    try:
        common = subprocess.run(['git', 'rev-parse', '--git-common-dir'], cwd=ROOT, text=True,
                                capture_output=True, check=True).stdout.strip()
        candidates.append((ROOT / common).resolve().parent / 'third_party' / 'ngspice47-reference')
    except (OSError, subprocess.CalledProcessError):
        pass
    for c in candidates:
        if (c / 'cli' / 'bin' / 'ngspice').exists():
            return c
    return None


def trace_cli():
    """The trace CLI, when it was built from the current patch."""
    root = Path(os.environ.get('NEOSPICE_TRACE_ROOT') or ROOT / 'third_party' / 'ngspice47-trace')
    cli, stamp = root / 'cli' / 'bin' / 'ngspice', root / 'patch.sha256'
    if not cli.exists() or not stamp.exists():
        return None
    if stamp.read_text().strip() != hashlib.sha256(PATCH.read_bytes()).hexdigest():
        return None
    return cli


class Helpers(unittest.TestCase):
    def test_warm_deck_inserts_block_before_end(self):
        out = ctb.warm_deck(b'title\nr1 a 0 1\n.dc v1 0 1 1\n.end\n')
        self.assertEqual(out, b'title\nr1 a 0 1\n.dc v1 0 1 1\n'
                              + ctb.WARM_BLOCK + b'.end\n')

    def test_block_is_appended_without_end(self):
        out = ctb.warm_deck(b'title\nr1 a 0 1')
        self.assertTrue(out.endswith(b'\n' + ctb.WARM_BLOCK))

    def test_warm_block_writes_the_deck_plots_after_the_warm_up_tran(self):
        block = ctb.WARM_BLOCK
        self.assertTrue(block.startswith(b'.control\ntran 1n 2n\nrun\n'))
        self.assertTrue(block.endswith(b'.endc\n'))
        self.assertIn(b'set appendwrite\n', block)
        self.assertIn(b'foreach warmp $plots\n', block)
        self.assertIn(b'write warm.raw all\n', block)

    def test_only_the_last_end_line_counts(self):
        out = ctb.insert_control_block(b't\n.subckt x a\n.ends\n.end\n', b'BLOCK\n')
        self.assertEqual(out, b't\n.subckt x a\n.ends\nBLOCK\n.end\n')

    def test_eprint_deck(self):
        out = ctb.eprint_deck(b't\n.op\n.end\n', ['d1', 'd2'])
        self.assertEqual(out, b't\n.op\n.control\nrun\neprint d1 d2\n.endc\n.end\n')

    def test_eprint_needs_node_names(self):
        for bad in ([], ['a b'], [1]):
            with self.assertRaises(ValueError):
                ctb.eprint_deck(b't\n.end\n', bad)

    def test_deck_with_control_block_is_refused(self):
        deck = b't\n.control\nrun\n.endc\n.end\n'
        with self.assertRaises(ValueError):
            ctb.warm_deck(deck)
        with self.assertRaises(ValueError):
            ctb.eprint_deck(deck, ['a'])

    def test_variant_args_drop_the_raw_file(self):
        self.assertEqual(ctb.strip_raw_args(ctb.DEFAULT_ARGS), ['-n', '-D', 'ngbehavior=psa',
                                                                '-b', 'in.cir'])
        case = dict(id='x', deck='x.cir', warm=True, eprint=['a'])
        variants = ctb.case_variants(case, b't\n.end\n', ctb.DEFAULT_ARGS)
        self.assertEqual([v['name'] for v in variants], ['cold', 'warm', 'eprint', 'warm_eprint'])
        self.assertEqual(variants[0]['args'], ctb.DEFAULT_ARGS)
        for v in variants[1:]:
            self.assertNotIn('-r', v['args'])
        self.assertEqual([v['name'] for v in ctb.case_variants(dict(id='x'), b't', ['-b'])],
                         ['cold'])
        # eprint alone has no warm eprint; warm alone neither.
        self.assertEqual([v['name'] for v in ctb.case_variants(dict(id='x', eprint=['a']),
                                                                b't', ['-b'])],
                         ['cold', 'eprint'])
        self.assertEqual([v['name'] for v in ctb.case_variants(dict(id='x', warm=True),
                                                                b't', ['-b'])],
                         ['cold', 'warm'])

    def test_warm_eprint_deck(self):
        # Phase 6 plan D3: the warm-up transient first, then the deck's
        # analyses (`run`), then eprint of the last one.
        out = ctb.warm_eprint_deck(b't\n.dc v1 0 1 1\n.end\n', ['d1', 'd2'])
        self.assertEqual(out, b't\n.dc v1 0 1 1\n.control\ntran 1n 2n\nrun\neprint d1 d2\n'
                              b'.endc\n.end\n')
        with self.assertRaises(ValueError):
            ctb.warm_eprint_deck(b't\n.end\n', [])
        variant = ctb.case_variants(dict(id='x', warm=True, eprint=['a']), b't\n.end\n',
                                    ctb.DEFAULT_ARGS)[-1]
        self.assertEqual((variant['stem'], variant['raw_name'], variant['trace']),
                         ('.warm.eprint', None, False))

    def test_data_files_are_relative_to_the_deck(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            (tmp / 'sub').mkdir()
            (tmp / 'sub' / 'a.txt').write_text('x')
            case = dict(deck=str(tmp / 'd.cir'), data_files=['sub/a.txt'])
            self.assertEqual(ctb.data_file_pairs(case), [(tmp / 'sub' / 'a.txt', 'sub/a.txt')])
            for bad in ('../a.txt', '/etc/passwd', 'sub/missing.txt'):
                with self.assertRaises(ValueError):
                    ctb.data_file_pairs(dict(deck=str(tmp / 'd.cir'), data_files=[bad]))


@unittest.skipUnless(reference_root() and trace_cli(),
                     'needs the reference CLI and a trace CLI built from the current patch')
class Runs(unittest.TestCase):
    def run_case(self, deck=DECK, **fields):
        tmp = Path(tempfile.mkdtemp(prefix='check_trace_build_'))
        self.addCleanup(lambda: __import__('shutil').rmtree(tmp, ignore_errors=True))
        deck_dir = tmp / 'deck'
        (deck_dir / 'sub').mkdir(parents=True)
        (deck_dir / 'in_deck.cir').write_bytes(deck)
        (deck_dir / 'sub' / 'models.inc').write_bytes(MODELS)
        decks = tmp / 'decks.jsonl'
        decks.write_text(json.dumps(dict(id='two_gate', deck=str(deck_dir / 'in_deck.cir'),
                                         **fields)) + '\n')
        out = tmp / 'out'
        proc = subprocess.run(
            [sys.executable, str(ROOT / 'tools' / 'check_trace_build.py'), '--deck-list',
             str(decks), '--reference-cli', str(reference_root() / 'cli' / 'bin' / 'ngspice'),
             '--trace-cli', str(trace_cli()), '--work', str(tmp / 'work'),
             '--traces', str(out), '--text-goldens', str(out), '--keep-runs'],
            capture_output=True, text=True)
        summary = json.loads((tmp / 'work' / 'summary.json').read_text())
        return proc, summary, tmp, out

    def test_data_file_is_copied_beside_the_deck(self):
        proc, summary, tmp, out = self.run_case(data_files=['sub/models.inc'])
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        for run in ('ref1', 'ref2', 'trace'):
            self.assertEqual((tmp / 'work' / 'two_gate' / run / 'sub' / 'models.inc').read_bytes(),
                             MODELS)
        self.assertEqual(summary['results'][0]['status'], 0)

    def test_missing_data_file_fails_the_case(self):
        proc, summary, _, _ = self.run_case(data_files=['sub/nothing.inc'])
        self.assertEqual(proc.returncode, 1)
        self.assertIn('data file not found', summary['results'][0]['error'])

    def test_warm_files_are_stored(self):
        proc, summary, _, out = self.run_case(data_files=['sub/models.inc'], warm=True)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        for name in ('two_gate.trace.jsonl.gz', 'two_gate.history.jsonl.gz',
                     'two_gate.warm.trace.jsonl.gz', 'two_gate.warm.history.jsonl.gz',
                     'two_gate.raw', 'two_gate.warm.raw'):
            self.assertTrue((out / name).exists(), name)
        warm = summary['results'][0]['warm']
        self.assertTrue(warm['pass'])
        self.assertGreater(warm['trace_records'], 0)
        # The warm run executes the transient first, then the sweep: two analyses traced.
        with gzip.open(out / 'two_gate.warm.trace.jsonl.gz', 'rt') as fh:
            names = [json.loads(line)['name'] for line in fh if line.startswith('{"r":"analysis"')]
        self.assertEqual(names, ['tran', 'dc'])
        self.assertIn(b'Title:', (out / 'two_gate.warm.raw').read_bytes()[:200])

    def test_warm_raw_holds_every_plot_of_the_deck_in_run_order(self):
        deck = DECK.replace(b'.end\n', b'.op\n.end\n') if b'.end\n' in DECK else DECK + b'.op\n'
        proc, summary, _, out = self.run_case(deck=deck, data_files=['sub/models.inc'], warm=True)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        raw = (out / 'two_gate.warm.raw').read_bytes()
        names = [line.split(b': ', 1)[1].strip() for line in raw.splitlines()
                 if line.startswith(b'Plotname: ')]
        # The warm-up tran plot is not written; the cold raw holds the same plots.
        cold = (out / 'two_gate.raw').read_bytes()
        cold_names = [line.split(b': ', 1)[1].strip() for line in cold.splitlines()
                      if line.startswith(b'Plotname: ')]
        self.assertEqual(names, cold_names)
        self.assertNotIn(b'Transient Analysis', names)
        self.assertGreater(len(names), 1)

    def test_eprint_text_is_captured(self):
        proc, summary, _, out = self.run_case(data_files=['sub/models.inc'], eprint=['d1', 'd2'])
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        text = (out / 'two_gate.eprint.stdout').read_text()
        self.assertIn('\n**** Results Data ****\n\nTime or Step\nd1\nd2\n\n\n', text)
        self.assertIn('\n**** Statistics ****\n', text)
        invocation = json.loads((out / 'two_gate.eprint.invocation.json').read_text())
        self.assertNotIn('-r', invocation['args'])
        self.assertTrue((out / 'two_gate.eprint.stderr').exists())
        # The main run's goldens are unchanged by the extra variant.
        self.assertTrue((out / 'two_gate.raw').exists())

    def test_warm_eprint_text_is_captured(self):
        # Both adc_bridge hybrids are called at every point of the warm run, so
        # its eprint counts more operating-point load calls than the cold one
        # (evt/evtcall_hybrids.c:79-83, evt/evtload.c:315-316).
        proc, summary, _, out = self.run_case(data_files=['sub/models.inc'], warm=True,
                                              eprint=['d1', 'd2'])
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        self.assertTrue(summary['results'][0]['warm_eprint']['pass'])
        cold = (out / 'two_gate.eprint.stdout').read_text()
        warm = (out / 'two_gate.warm.eprint.stdout').read_text()
        self.assertIn('\n**** Results Data ****\n\nTime or Step\nd1\nd2\n\n\n', warm)
        invocation = json.loads((out / 'two_gate.warm.eprint.invocation.json').read_text())
        self.assertNotIn('-r', invocation['args'])
        self.assertTrue((out / 'two_gate.warm.eprint.stderr').exists())

        def load_calls(text):
            line = next(ln for ln in text.splitlines() if ln.startswith('Operating point load calls:'))
            return int(line.split(':')[1])
        self.assertGreater(load_calls(warm), load_calls(cold))
        # The transient's results are not printed: the last job is the sweep.
        self.assertIn('Transient analysis load calls:              0\n', warm)

    def test_deck_with_control_block_is_refused_for_warm_and_eprint(self):
        for fields in (dict(warm=True), dict(eprint=['a'])):
            proc, summary, _, _ = self.run_case(deck=b't\nr1 a 0 1\nv1 a 0 1\n.control\nop\n.endc\n'
                                                b'.end\n', **fields)
            self.assertEqual(proc.returncode, 1)
            self.assertIn('.control block', summary['results'][0]['error'])

    def test_dc_trace_carries_the_new_records(self):
        proc, summary, _, out = self.run_case(data_files=['sub/models.inc'])
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        counts = summary['results'][0]['trace_counts']
        self.assertEqual(counts['analysis'], 1)
        self.assertEqual(counts['dc_point'], 5)
        self.assertGreater(counts['dc_evtop'], 0)
        self.assertGreater(counts['dc_niiter'], 0)
        self.assertEqual(counts['history'], 1)


if __name__ == '__main__':
    unittest.main()
