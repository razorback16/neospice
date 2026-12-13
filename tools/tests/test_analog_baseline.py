"""Freeze and check of the analog baseline, with a stub CLI standing in for neospice."""
import json
from pathlib import Path
import stat
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import analog_baseline as ab

DATA = Path(__file__).parent / 'data' / 'deterministic_output'
RAW = DATA / 'run_a' / 'neospice.raw'

# Writes the raw sample unless the deck says `fail`; `flaky` changes every run.
STUB = '''#!/bin/sh
deck="$1"; shift
out=""
while [ $# -gt 0 ]; do
  if [ "$1" = "-o" ]; then out="$2"; fi
  shift
done
if grep -q '^fail' "$deck"; then echo "parse error: $deck" >&2; exit 1; fi
if grep -q '^partial' "$deck"; then cp "RAWSAMPLE" "$out"; echo "boom" >&2; exit 2; fi
cp "RAWSAMPLE" "$out"
if grep -q '^flaky' "$deck"; then date +%s%N >> "$out"; fi
if grep -q '^change' "$deck"; then printf 'X' >> "$out"; fi
echo "Results written to $out"
echo "[neospice] parse=1 ms, sim=2 ms, write=3 ms, total=6 ms" >&2
'''


@pytest.fixture
def stub(tmp_path):
    path = tmp_path / 'neospice'
    path.write_text(STUB.replace('RAWSAMPLE', str(RAW)))
    path.chmod(path.stat().st_mode | stat.S_IEXEC)
    return path


@pytest.fixture
def decks(tmp_path, monkeypatch):
    root = tmp_path / 'repo'
    root.mkdir()
    for name, text in {'ok.cir': '* ok\n', 'bad.cir': 'fail\n', 'flaky.sp': 'flaky\n', 'other.cir': '* o\n'}.items():
        (root / name).write_text(text)
    monkeypatch.setattr(ab, 'REPO', root)
    monkeypatch.setattr(ab, 'repo_decks', lambda: sorted(root.iterdir()))
    return root


def args(stub, tmp_path, **extra):
    base = dict(neospice=stub, kicad_inputs=None, kicad_corpus=None, kicad_scope=None,
                output=tmp_path / 'baseline.json', baseline=tmp_path / 'baseline.json',
                failure_to_success=tmp_path / 'f2s.md', jobs=2)
    base.update(extra)
    return type('A', (), base)


def test_parse_plots_reads_names_and_reference_column():
    (plot,) = ab.parse_plots(RAW.read_bytes())
    name, flags, variables, npoints, grid = plot
    assert name == 'AC Analysis' and flags == 'complex' and npoints == 3
    assert variables == ['frequency', 'v(in)', 'v(out)', 'i(v1)']
    assert len(grid) == 3 * 16


def test_parse_plots_rejects_truncated_payload():
    with pytest.raises(ValueError):
        ab.parse_plots(RAW.read_bytes()[:-1])


def test_run_deck_normalizes_paths_and_timing(stub, tmp_path):
    deck = tmp_path / 'a.cir'
    deck.write_text('* a\n')
    one = ab.run_deck(stub, deck, tmp_path, [], [])
    two = ab.run_deck(stub, deck, tmp_path, [], [])
    assert one == two
    assert one['exit'] == 0 and len(one['raw']) == 64


def test_freeze_then_check_is_clean_and_lists_nondeterministic(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    assert ab.freeze(a) == 0
    baseline = json.loads(a.output.read_text())
    assert set(baseline['decks']) == {'bad.cir', 'ok.cir', 'other.cir'}
    assert set(baseline['nondeterministic']) == {'flaky.sp'}
    assert baseline['counts']['repo'] == dict(total=4, success=2, failure=1, nondeterministic=1)
    assert baseline['decks']['bad.cir'][0] == 1 and baseline['decks']['bad.cir'][1] is None
    for _ in range(2):
        assert ab.check(a) == 0
    assert 'no change' in capsys.readouterr().out


def test_check_reports_changed_success_and_new_deck(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    ab.freeze(a)
    (decks / 'ok.cir').write_text('change\n')
    (decks / 'added.cir').write_text('* new\n')
    assert ab.check(a) == 1
    out = capsys.readouterr().out
    assert 'changed-success\tok.cir' in out and "'raw'" in out
    assert 'new-deck\tadded.cir' in out


def test_failure_to_success_must_be_listed(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    ab.freeze(a)
    (decks / 'bad.cir').write_text('* fixed\n')
    assert ab.check(a) == 1
    assert 'failure->success-unlisted\tbad.cir' in capsys.readouterr().out
    a.failure_to_success.write_text('# failure to success\n- bad.cir: matches ngspice 47\n')
    assert ab.check(a) == 0
    assert 'failure->success\tbad.cir' in capsys.readouterr().out


def test_failed_deck_changing_while_failing_is_a_difference(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    ab.freeze(a)
    (decks / 'bad.cir').write_text('partial\n')
    assert ab.check(a) == 1
    assert 'changed-failure\tbad.cir' in capsys.readouterr().out


def test_removed_deck_is_reported(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    ab.freeze(a)
    (decks / 'other.cir').unlink()
    assert ab.check(a) == 1
    assert 'missing\tother.cir' in capsys.readouterr().out


def test_kicad_tokens_match_the_experiment_tooling():
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    import kicad_experiment as ke
    assert (ab.CORPUS_TOKEN, ab.ASSET_TOKEN) == (ke.CORPUS_TOKEN, ke.ASSET_TOKEN)


def test_timeout_deck_is_listed_as_nondeterministic(decks, tmp_path, monkeypatch):
    slow = tmp_path / 'slow'
    slow.write_text('#!/bin/sh\nsleep 5\n')
    slow.chmod(slow.stat().st_mode | stat.S_IEXEC)
    monkeypatch.setattr(ab, 'TIMEOUT_SECONDS', 1)
    a = args(slow, tmp_path)
    ab.freeze(a)
    baseline = json.loads(a.output.read_text())
    assert baseline['decks'] == {}
    assert set(baseline['nondeterministic']) == {'bad.cir', 'flaky.sp', 'ok.cir', 'other.cir'}
    assert 'wall-clock' in baseline['nondeterministic']['ok.cir']['reason']


def accepted_file(tmp_path, entries):
    path = tmp_path / 'accepted.json'
    path.write_text(json.dumps(dict(schema=ab.ACCEPTED_SCHEMA, entries=entries)))
    return path


def io_of(stub, deck, tmp_path):
    return ab.run_deck(stub, deck, deck.parent, [], [('<REPO>', str(deck.parent))])['io']


def entry(key, baseline_io, io, field='stdout'):
    return dict(key=key, field=field, category='test-category', reason='test', baseline_io=baseline_io, io=io)


def test_listed_log_change_passes_only_with_the_listed_hashes(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    ab.freeze(a)
    frozen_io = json.loads(a.output.read_text())['decks']['ok.cir'][2]
    (decks / 'ok.cir').write_text('* ok\nnoisy\n')
    stub.write_text(stub.read_text().replace('echo "Results written',
                                             'grep -q "^noisy" "$deck" && echo "WARNING extra"\necho "Results written'))
    new_io = io_of(stub, decks / 'ok.cir', tmp_path)
    assert new_io != frozen_io
    # Unlisted: a difference.
    assert ab.check(a) == 1
    assert "changed-success\tok.cir\t['io']" in capsys.readouterr().out
    # Listed with the right hashes: passes, and is counted by category.
    a.accepted = accepted_file(tmp_path, [entry('ok.cir', frozen_io, new_io)])
    assert ab.check(a) == 0
    out = capsys.readouterr().out
    assert 'no change' in out and '"test-category": 1' in out
    # Listed with another new hash: fails.
    a.accepted = accepted_file(tmp_path, [entry('ok.cir', frozen_io, '0' * 16)])
    assert ab.check(a) == 1
    assert 'accepted-log-mismatch\tok.cir' in capsys.readouterr().out
    # Listed against another frozen hash (a stale entry): fails.
    a.accepted = accepted_file(tmp_path, [entry('ok.cir', '1' * 16, new_io)])
    assert ab.check(a) == 1
    assert 'accepted-log-mismatch\tok.cir' in capsys.readouterr().out


def test_listed_log_change_does_not_cover_other_fields(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    ab.freeze(a)
    frozen_io = json.loads(a.output.read_text())['decks']['ok.cir'][2]
    (decks / 'ok.cir').write_text('change\n')
    a.accepted = accepted_file(tmp_path, [entry('ok.cir', frozen_io, io_of(stub, decks / 'ok.cir', tmp_path))])
    assert ab.check(a) == 1
    assert 'changed-success\tok.cir' in capsys.readouterr().out


def test_unused_accepted_entry_is_a_difference(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    ab.freeze(a)
    frozen_io = json.loads(a.output.read_text())['decks']['ok.cir'][2]
    a.accepted = accepted_file(tmp_path, [entry('ok.cir', frozen_io, '0' * 16)])
    assert ab.check(a) == 1
    assert 'accepted-unused\tok.cir' in capsys.readouterr().out


def test_accepted_file_is_validated(stub, decks, tmp_path):
    a = args(stub, tmp_path)
    ab.freeze(a)
    for bad in ([entry('nope.cir', '1' * 16, '2' * 16)],
                [entry('ok.cir', '1' * 16, '2' * 16, field='raw')],
                [entry('ok.cir', '1' * 16, '2' * 16)] * 2,
                [dict(key='ok.cir', field='stdout')]):
        a.accepted = accepted_file(tmp_path, bad)
        with pytest.raises(SystemExit):
            ab.check(a)


def outcomes_file(tmp_path, entries):
    path = tmp_path / 'outcomes.json'
    path.write_text(json.dumps(dict(schema=ab.OUTCOME_SCHEMA, entries=entries)))
    return path


def outcome(key, frozen, record, kind='success-to-failure', **evidence):
    evidence = evidence or (dict(exit=1, message='Error: UTF-8 syntax error in input deck,')
                            if kind == 'success-to-failure' else dict(exit=0, values={'v(a)': 1.0}))
    return dict(key=key, kind=kind, category='test-outcome', reason='test',
                baseline_record=ab.record_hash(frozen), record=record,
                record_hash=ab.record_hash(record), ngspice47=evidence)


def record_of(stub, deck):
    return ab.run_deck(stub, deck, deck.parent, [], [('<REPO>', str(deck.parent))])


def test_listed_success_to_failure_passes_only_with_the_exact_record(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    ab.freeze(a)
    frozen = json.loads(a.output.read_text())['decks']['ok.cir']
    (decks / 'ok.cir').write_text('fail\n')
    new = record_of(stub, decks / 'ok.cir')
    assert new['exit'] == 1 and new['raw'] is None
    # Unlisted: a difference.
    assert ab.check(a) == 1
    assert 'changed-success\tok.cir' in capsys.readouterr().out
    # Listed with the exact record: passes and is counted.
    a.accepted_outcomes = outcomes_file(tmp_path, [outcome('ok.cir', frozen, new)])
    assert ab.check(a) == 0
    assert '"test-outcome": 1' in capsys.readouterr().out
    # Listed with another new record (another log): fails.
    other = dict(new, io='0' * 16)
    a.accepted_outcomes = outcomes_file(tmp_path, [outcome('ok.cir', frozen, other)])
    assert ab.check(a) == 1
    assert 'accepted-outcome-mismatch\tok.cir' in capsys.readouterr().out


def test_listed_raw_change_needs_the_exact_raw(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    ab.freeze(a)
    frozen = json.loads(a.output.read_text())['decks']['ok.cir']
    (decks / 'ok.cir').write_text('change\n')
    new = record_of(stub, decks / 'ok.cir')
    a.accepted_outcomes = outcomes_file(tmp_path, [outcome('ok.cir', frozen, new, kind='raw-change')])
    assert ab.check(a) == 0
    a.accepted_outcomes = outcomes_file(tmp_path, [outcome('ok.cir', frozen, dict(new, raw='f' * 64),
                                                           kind='raw-change')])
    assert ab.check(a) == 1
    assert 'accepted-outcome-mismatch\tok.cir' in capsys.readouterr().out


def test_unused_outcome_entry_is_a_difference(stub, decks, tmp_path, capsys):
    a = args(stub, tmp_path)
    ab.freeze(a)
    frozen = json.loads(a.output.read_text())['decks']['ok.cir']
    failed = dict(exit=1, raw=None, io='0' * 16, signals=None, grid=None)
    a.accepted_outcomes = outcomes_file(tmp_path, [outcome('ok.cir', frozen, failed)])
    assert ab.check(a) == 1
    assert 'accepted-unused\tok.cir' in capsys.readouterr().out


def test_outcome_file_is_validated(stub, decks, tmp_path):
    a = args(stub, tmp_path)
    ab.freeze(a)
    decks_frozen = json.loads(a.output.read_text())['decks']
    frozen, bad_frozen = decks_frozen['ok.cir'], decks_frozen['bad.cir']
    failed = dict(exit=1, raw=None, io='0' * 16, signals=None, grid=None)
    success = dict(zip(ab.FIELDS, frozen))
    good = outcome('ok.cir', frozen, failed)
    cases = [
        [dict(good, key='nope.cir')],
        [good, good],
        [dict(good, record_hash='1' * 16)],
        [dict(good, baseline_record='1' * 16)],
        [outcome('bad.cir', bad_frozen, failed)],  # not a frozen success
        [outcome('ok.cir', frozen, dict(success, exit=1))],  # a failure that writes a raw file
        [dict(good, ngspice47=dict(exit=1))],  # no message
        [outcome('ok.cir', frozen, dict(success, raw='f' * 64), kind='raw-change', exit=0)],  # no values
        [outcome('ok.cir', frozen, success, kind='raw-change')],  # same raw
        [dict(good, kind='other')],
    ]
    for entries in cases:
        a.accepted_outcomes = outcomes_file(tmp_path, entries)
        with pytest.raises(SystemExit):
            ab.check(a)
    # A deck in both files.
    a.accepted_outcomes = outcomes_file(tmp_path, [good])
    a.accepted = accepted_file(tmp_path, [entry('ok.cir', frozen[2], '0' * 16)])
    with pytest.raises(SystemExit):
        ab.check(a)
