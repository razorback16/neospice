"""Task 3.1: the transient trace extension adds records and changes nothing else.

The baseline (data/trace_extension_baseline.json) holds, for every transient golden,
the digests of the goldens written before the five transient-only record kinds
(set_break, clr_break, temp_bkpt, perm_bkpt, trunc) existed. The regenerated trace and
history, with those kinds removed and the record counter `n` ignored, must equal them;
the raw, stdout, stderr and invocation goldens must be byte-identical.
"""
import gzip
import hashlib
import json
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
MS = ROOT / 'tests' / 'circuits' / 'mixed_signal'
BASELINE = Path(__file__).resolve().parent / 'data' / 'trace_extension_baseline.json'
NEW_KINDS = ('set_break', 'clr_break', 'temp_bkpt', 'perm_bkpt', 'trunc')
TRACE_SMOKE_TRAN = ('psa_inv_tran', 'xspice_dff_tran', 'xspice_inv_tran',
                    'xspice_noopalter_tran')
RECORD = re.compile(rb'^\{"r":"([^"]*)","n":\d+')


def golden_sets():
    """key -> (directory, stems) for every transient golden."""
    tran = MS / 'tran_reference' / 'goldens'
    models = MS / 'models' / 'goldens'
    out = {}
    for d, stems in (
            (tran, sorted(p.name[:-len('.invocation.json')]
                          for p in tran.glob('*.invocation.json'))),
            (MS / 'trace_smoke' / 'goldens', list(TRACE_SMOKE_TRAN)),
            (models, sorted(p.name[:-len('.invocation.json')]
                            for p in models.glob('*.invocation.json')))):
        for stem in stems:
            out[f'{d.parent.name}/{stem}'] = (d, stem)
    return out


def read(path):
    path = Path(path)
    if path.suffix == '.gz':
        with gzip.open(path, 'rb') as fh:
            return fh.read()
    return path.read_bytes()


def strip_lines(data, drop_new):
    """Records without `n` (and without the new kinds when drop_new)."""
    out = []
    for line in data.splitlines(keepends=True):
        m = RECORD.match(line)
        if m is None:
            raise ValueError(f'not a trace record: {line[:80]!r}')
        if drop_new and m.group(1).decode() in NEW_KINDS:
            continue
        out.append(re.sub(rb'^(\{"r":"[^"]*"),"n":\d+', rb'\1', line, count=1))
    return b''.join(out)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def digests(directory, stem, strip_new):
    raw = directory / f'{stem}.raw'
    if not raw.exists():
        raw = directory / f'{stem}.raw.gz'
    return dict(
        trace=sha(strip_lines(read(directory / f'{stem}.trace.jsonl.gz'), strip_new)),
        history=sha(strip_lines(read(directory / f'{stem}.history.jsonl.gz'), strip_new)),
        raw=sha(read(raw)) if raw.exists() else None,
        stdout=sha(read(directory / f'{stem}.stdout')),
        stderr=sha(read(directory / f'{stem}.stderr')),
        invocation=sha(read(directory / f'{stem}.invocation.json')))


class TraceExtension(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.baseline = json.loads(BASELINE.read_text())
        cls.sets = golden_sets()

    # The baseline holds the 162 goldens that existed before the extension;
    # goldens added later (the d_osc decks) were made with the extended CLI
    # from the start and are covered by test_new_kinds_present only.
    def test_golden_sets_match_baseline(self):
        self.assertLessEqual(set(self.baseline), set(self.sets))
        self.assertEqual(len(self.baseline), 150 + 4 + 8)

    def test_new_trace_minus_new_kinds_equals_committed(self):
        for key in sorted(self.baseline):
            directory, stem = self.sets[key]
            with self.subTest(golden=key):
                self.assertEqual(digests(directory, stem, strip_new=True), self.baseline[key])

    def test_new_kinds_present(self):
        seen = set()
        for key, (directory, stem) in sorted(self.sets.items()):
            kinds = {}
            for line in read(directory / f'{stem}.trace.jsonl.gz').splitlines():
                kind = RECORD.match(line).group(1).decode()
                kinds[kind] = kinds.get(kind, 0) + 1
            seen.update(k for k in NEW_KINDS if k in kinds)
            if 'tran_step' in kinds:
                with self.subTest(golden=key):
                    self.assertGreater(kinds.get('trunc', 0), 0)
                    self.assertGreater(kinds.get('clr_break', 0), 0)
        self.assertIn('set_break', seen)
        self.assertIn('perm_bkpt', seen)


if __name__ == '__main__':
    unittest.main()
