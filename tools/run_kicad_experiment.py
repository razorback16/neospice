#!/usr/bin/env python3
"""Run frozen primary/rescue fixtures with retained raw data and runtime preflight.

Compatibility evidence only: subprocess timings include startup, executions may
run concurrently, and this is not the paired performance benchmark harness.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor, wait, FIRST_COMPLETED
import json
import math
import os
from pathlib import Path
import platform
import re
import subprocess
import time

from kicad_experiment import (
    verify, digest, CORPUS_TOKEN, ASSET_TOKEN, scan_cases, excluded_case_ids,
    load_scope, verify_scope, DIGITAL_CATEGORY, OUT_OF_SCOPE_LABEL,
)
import digital_scope
from compare_kicad_models import (
    parse_raw_file, parse_raw_plots, compare_values, is_internal_var, is_trivial_solution,
    run_source_revisions, RELTOL, VNTOL, ABSTOL, DEFAULT_TIMEOUT_SECONDS,
)


def write_json(path, data):
    temporary = path.with_name(path.name + '.tmp')
    temporary.write_text(json.dumps(data, indent=2, allow_nan=False) + '\n')
    temporary.replace(path)


def file_record(path):
    path = Path(path).resolve()
    return dict(path=str(path), sha256=digest(path.read_bytes()), bytes=path.stat().st_size)


def net_tok_name(token):
    """The node name ngspice 47 INPgetNetTok (spicelib/parser/inpgtok.c) reads
    from one token: leading '=', '(', ')', ',' are skipped and the name ends at
    '=', ',' or ')', so '(x)' is x and 'net_(analog)' is 'net_(analog'."""
    name = token.lstrip('=(),')
    for i, c in enumerate(name):
        if c in '=,)\r':
            return name[:i]
    return name


def expected_observables(text):
    """Public nodes/source currents from the limited historical fixture grammar.

    Never parse included vendor devices here: those are not top-level ports.
    Unknown generated element syntax is an input error, not an empty signal set.
    """
    nodes, currents = set(), set()
    widths = {'r': 2, 'c': 2, 'l': 2, 'v': 2, 'i': 2, 'd': 2,
              'q': 3, 'm': 4, 'j': 3, 'z': 3, 'e': 4, 'g': 4}
    for raw in text.splitlines():
        tokens = raw.strip().lower().split()
        if not tokens or tokens[0].startswith(('*', '.')):
            continue
        kind = tokens[0][0]
        if kind == 'x':
            body = []
            for token in tokens[1:]:
                if '=' in token or token == 'params:':
                    break
                body.append(token)
            if len(body) < 2:
                raise ValueError('malformed generated X instance')
            nodes.update(net_tok_name(t) for t in body[:-1])
        elif kind in widths:
            # POLY is covered by a separate explicit preflight expectation.
            if len(tokens) <= widths[kind]:
                raise ValueError('malformed generated element')
            nodes.update(net_tok_name(t) for t in tokens[1:1 + widths[kind]])
            if kind == 'v':
                currents.add('i(' + tokens[0] + ')')
        else:
            raise ValueError(f'unsupported generated fixture grammar: {tokens[0]}')
    nodes -= {'0', 'gnd'}
    result = sorted({'v(' + n + ')' for n in nodes} | currents)
    if not result:
        raise ValueError('fixture has no required public observables')
    return result


def runtime_environment(spinit):
    spinit = Path(spinit).resolve()
    if spinit.name != 'spinit' or not spinit.is_file():
        raise ValueError('--spinit must name an existing spinit file')
    env = dict(os.environ)
    env.update(SPICE_SCRIPTS=str(spinit.parent), OPENBLAS_NUM_THREADS='1',
               OMP_NUM_THREADS='1', LC_ALL='C')
    return env


def linked_libraries(path):
    """Record the resolved ELF or Mach-O dependencies; other executables have none."""
    with Path(path).open('rb') as stream:
        magic = stream.read(4)
    if magic == b'\xcf\xfa\xed\xfe':
        result = subprocess.run(['otool', '-L', str(path)], capture_output=True, text=True, timeout=10)
        if result.returncode != 0:
            raise ValueError(f'cannot read runtime libraries for {path}: {result.stderr}')
        records = []
        for line in result.stdout.splitlines()[1:]:
            match = re.match(r'\s*(\S+) \(compatibility', line)
            if not match:
                continue
            if Path(match[1]).is_file():
                records.append(file_record(match[1]))
            elif not match[1].startswith(('/usr/lib/', '/System/')):
                raise ValueError(f'unresolved runtime libraries for {path}: {result.stdout}')
        return records
    if magic != b'\x7fELF':
        return []
    result = subprocess.run(['ldd', str(path)], capture_output=True, text=True, timeout=10)
    if result.returncode != 0 or 'not found' in result.stdout:
        raise ValueError(f'unresolved runtime libraries for {path}: {result.stdout} {result.stderr}')
    paths = set(re.findall(r'(?:=>\s+|^\s*)(/\S+)\s+\(', result.stdout, re.MULTILINE))
    return [file_record(p) for p in sorted(paths)]


def runtime_inventory(neo, reference, spinit):
    """Hash explicit startup files and static code-model dependencies.

    Dynamic startup paths/recursive scripts need explicit support before use;
    failing preflight is preferable to silently hashing the wrong installation.
    """
    dependencies = [Path(spinit).resolve()]
    for raw in Path(spinit).read_text().splitlines():
        tokens = raw.strip().split()
        if not tokens or tokens[0].startswith('*'):
            continue
        if tokens[0].lower() in ('source', 'codemodel', 'osdi'):
            # The stock spinit has a disabled OSDI branch. Inventory its commands
            # in the file itself; code-model loading is checked independently.
            if tokens[0].lower() == 'osdi':
                continue
            if len(tokens) != 2 or any(c in tokens[1] for c in '$~'):
                raise ValueError('dynamic runtime dependency requires explicit resolution')
            path = Path(tokens[1].strip('"'))
            if not path.is_absolute() or tokens[0].lower() == 'source':
                raise ValueError('relative or recursive startup dependency needs audit')
            dependencies.append(path)
    return dict(neospice=file_record(neo), reference=file_record(reference),
                startup_and_codemodels=[file_record(p) for p in dependencies],
                linked_libraries={str(p): linked_libraries(p) for p in [neo, reference, *dependencies[1:]]},
                note='Inventory of static codemodel paths, not a trace of loaded modules; OSDI branch is not certified by this preflight')


def classify_failure(returncode, stdout, stderr, raw_values):
    combined = (stdout + '\n' + stderr).lower()
    if any(s in combined for s in ("can't find the initialization file", 'could not load codemodel')):
        return 'runtime_environment_error'
    if any(s in combined for s in ('cannot open file', 'could not find include file', 'no such file or directory')):
        return 'input_file_error'
    if any(s in combined for s in ('parse error:', 'error on line', 'unknown model', 'unknown subckt')):
        return 'parse_error'
    if any(s in combined for s in ('simulation error:', 'doanalyses:', 'simulation(s) aborted', 'timestep too small', 'failed to converge')):
        return 'analysis_error'
    if returncode != 0:
        return 'process_error'
    if re.search(r'(?m)^\s*(?:fatal\s+)?error\b', combined):
        return 'reported_error'
    if raw_values is None:
        return 'invalid_or_missing_operating_point'
    return None


# Failure classes that are only message text. They name a definition problem
# somewhere in the deck, and the run may never have used that definition.
# A run that exits 0 and wrote a complete operating-point plot did not depend
# on it, so with `tolerate_definition_messages` the message stays in
# `diagnostics` and does not reject the run. Analysis, runtime-environment and
# process failures always reject.
DEFINITION_MESSAGE_CLASSES = ('input_file_error', 'parse_error', 'reported_error')
DIAGNOSTIC_PATTERN = re.compile(
    r"error|warning|fatal|unknown|doanalyses|aborted|can't find|cannot|could not|too (?:few|many)|"
    r"timestep too small|failed to converge", re.IGNORECASE)
MAX_DIAGNOSTIC_LINES = 50


def collect_diagnostics(stdout, stderr):
    """Message lines of both streams, in order, with the stream that carried them."""
    records = []
    for stream, text in (('stdout', stdout), ('stderr', stderr)):
        for line in text.splitlines():
            if DIAGNOSTIC_PATTERN.search(line):
                records.append(dict(stream=stream, line=line.strip()[:300]))
    return dict(lines=records[:MAX_DIAGNOSTIC_LINES], count=len(records),
                truncated=len(records) > MAX_DIAGNOSTIC_LINES)


def infer_last_stage(launch_error, timed_out, plot_complete, text):
    """Last stage reached, inferred from the message text only.

    launch, read (deck or include file not read), translate (card or parameter
    rejected), expand (subcircuit instantiation), bind (model or code-model
    binding), op (analysis reached; `plot_complete` says whether it finished).
    The simulators print no stage markers, so an absent or unrecognised message
    gives the latest stage that has evidence: 'op' for a complete plot, 'unknown'
    otherwise.
    """
    lower = text.lower()
    if launch_error:
        return 'launch'
    if plot_complete:
        return 'op'
    if timed_out:
        return 'unknown'
    if any(s in lower for s in ('doanalyses:', 'simulation(s) aborted', 'timestep too small',
                                'failed to converge', 'simulation error:')):
        return 'op'
    if any(s in lower for s in ('unknown model', 'could not find a valid modelname',
                                'could not load codemodel', 'unable to find definition of model')):
        return 'bind'
    if any(s in lower for s in ('unknown subckt', 'too few parameters for subcircuit',
                                'too many parameters for subcircuit', 'subcircuit')):
        return 'expand'
    if any(s in lower for s in ('parse error:', 'error on line')):
        return 'translate'
    if any(s in lower for s in ('cannot open file', 'could not find include file',
                                'no such file or directory')):
        return 'read'
    return 'unknown'


def run_simulator(binary, reference, deck, directory, env, timeout, tolerate_definition_messages=False,
                  raw_name=None):
    """Keep command, stdout, stderr, raw bytes and finite parsed OP values.

    With `tolerate_definition_messages`, a message-only failure class
    (DEFINITION_MESSAGE_CLASSES) does not reject a run that exits 0 and wrote a
    complete Operating Point plot; the class is kept in `suppressed_failure_class`.
    It is off by default: the analog KiCad gate classifies such runs as failures
    (on the 2,514-case sample, eight fixtures change status when it is on).
    """
    name = 'reference' if reference else 'neospice'
    # `raw_name` puts the raw file at a fixed relative name (the command then
    # names it relatively, as the reference-set invocation does).
    raw = directory / (raw_name or name + '.raw')
    command = ([str(binary), '-n', '-D', 'ngbehavior=psa', '-b', str(deck),
                '-r', raw_name or str(raw)]
               if reference else [str(binary), str(deck), '-D', 'ngbehavior=psa', '-o', str(raw)])
    started = time.perf_counter()
    try:
        process = subprocess.run(command, cwd=directory, env=env, capture_output=True, timeout=timeout)
        stdout, stderr = process.stdout, process.stderr
        code, timed_out, launch_error = process.returncode, False, False
    except subprocess.TimeoutExpired as error:
        stdout, stderr = error.stdout or b'', error.stderr or b''
        code, timed_out, launch_error = None, True, False
    except OSError as error:
        stdout, stderr = b'', str(error).encode()
        code, timed_out, launch_error = None, False, True
    elapsed = time.perf_counter() - started
    (directory / (name + '.stdout')).write_bytes(stdout)
    (directory / (name + '.stderr')).write_bytes(stderr)
    values = parse_raw_file(raw, require_operating_point=True) if raw.exists() else None
    plots = parse_raw_plots(raw) if raw.exists() else None
    op_plot = plots['operating_point'] if plots else None
    plot_complete = bool(plots and plots['plot_complete'])
    stdout_text, stderr_text = stdout.decode(errors='replace'), stderr.decode(errors='replace')
    failure = ('launch_error' if launch_error else 'timeout' if timed_out else classify_failure(
        code, stdout_text, stderr_text, values))
    # A completed run is not rejected for definition messages (see above).
    suppressed = None
    if (tolerate_definition_messages and failure in DEFINITION_MESSAGE_CLASSES and code == 0
            and plot_complete and values is not None):
        suppressed, failure = failure, None
    result = dict(ok=failure is None, failure_class=failure, returncode=code,
                  command=command, cwd=str(directory), elapsed_seconds=elapsed,
                  values=values, observed_signals=sorted(values or {}),
                  stdout=file_record(directory / (name + '.stdout')),
                  stderr=file_record(directory / (name + '.stderr')),
                  raw=file_record(raw) if raw.exists() else None,
                  # Separate facts: what was printed, how far the run got,
                  # how the process ended and whether the plot is complete.
                  diagnostics=collect_diagnostics(stdout_text, stderr_text),
                  last_stage=infer_last_stage(launch_error, timed_out, plot_complete,
                                              stdout_text + '\n' + stderr_text),
                  exit_status=dict(returncode=code, timed_out=timed_out, launch_error=launch_error),
                  plot_complete=plot_complete,
                  suppressed_failure_class=suppressed,
                  # Ordered columns keep repeated names (two "i(auto_dac3)").
                  op_columns=[dict(index=c['index'], name=c['name'], occurrence=c['occurrence'],
                                   key=c['key'], type=c['type'], value=c['value'])
                              for c in op_plot['columns']] if op_plot else None,
                  extra_analyses=plots['extra_analyses'] if plots else [])
    write_json(directory / (name + '.json'), result)
    return result


def compare_outcomes(neo, reference, required):
    if neo['ok'] and reference['ok']:
        missing = {key: sorted(set(required) - set(value['values']))
                   for key, value in [('neospice', neo), ('reference', reference)]}
        reference_required = {name: value for name, value in reference['values'].items()
                              if name in required or not is_internal_var(name)}
        passed, details = compare_values(neo['values'], reference_required, external_only=False)
        return dict(status='MATCH' if passed and not any(missing.values()) else 'MISMATCH',
                    missing_required=missing, comparisons=details,
                    reference_required_signals=sorted(reference_required),
                    excluded_reference_signals=sorted(set(reference['values']) - set(reference_required)))
    status = ('NEO_TRIVIAL' if is_trivial_solution(neo['values']) else 'NEO_ONLY') if neo['ok'] else ('NG_ONLY' if reference['ok'] else 'BOTH_FAIL')
    return dict(status=status, comparisons=[])


def preflight(output, neo, reference, spinit, env, timeout):
    inventory = runtime_inventory(neo, reference, spinit)
    probes = [
        ('divider', '* Runtime divider\nV1 in 0 2\nR1 in out 1k\nR2 out 0 1k\n.op\n.end\n',
         {'v(in)': 2.0, 'v(out)': 1.0, 'i(v1)': -0.001}),
        ('poly', '* Required POLY runtime\nV1 in 0 2\nE1 out 0 POLY(1) in 0 1 1\nR1 out 0 1k\n.op\n.end\n',
         {'v(in)': 2.0, 'v(out)': 3.0}),
    ]
    results = []
    for name, text, expected in probes:
        directory = output / 'preflight' / name
        directory.mkdir(parents=True)
        deck = directory / 'fixture.cir'; deck.write_text(text)
        pair = [run_simulator(binary, is_ref, deck, directory, env, timeout)
                for binary, is_ref in [(neo, False), (reference, True)]]
        for result in pair:
            result['analytic_passed'] = result['ok'] and all(
                name in result['values'] and math.isclose(result['values'][name], value, rel_tol=1e-10, abs_tol=1e-12)
                for name, value in expected.items())
        results.append(dict(name=name, expected=expected, neospice=pair[0], reference=pair[1]))
    version = subprocess.run([str(reference), '--version'], env=env, cwd=output,
                             capture_output=True, text=True, timeout=timeout)
    version_matches = bool(re.search(r'\bngspice-47(?=\s|:|$)', version.stdout))
    record = dict(inventory=inventory, probes=results,
                  reference_version=dict(command=[str(reference), '--version'], returncode=version.returncode,
                                         stdout=version.stdout, stderr=version.stderr),
                  required_reference_version=47, reference_version_matches=version_matches,
                  passed=version.returncode == 0 and version_matches and all(p[s]['analytic_passed'] for p in results for s in ('neospice', 'reference')),
                  reference_options=['-n', '-D', 'ngbehavior=psa'],
                  startup_policy='Explicit system spinit via SPICE_SCRIPTS; personal/local spiceinit disabled with -n; system startup still loaded',
                  environment={k:env[k] for k in ('SPICE_SCRIPTS','OPENBLAS_NUM_THREADS','OMP_NUM_THREADS','LC_ALL')},
                  platform=platform.platform(), python=platform.python_version(), cpu_count=os.cpu_count(),
                  runner_sources={p.name: file_record(p) for p in [Path(__file__), Path(__file__).with_name('compare_kicad_models.py'), Path(__file__).with_name('kicad_experiment.py'), Path(__file__).with_name('digital_scope.py')]})
    write_json(output / 'preflight.json', record)
    if not record['passed']:
        raise ValueError('runtime preflight failed; no corpus fixtures executed')
    return record


def run_fixture(row, item, inputs, corpus, output, neo, reference, env, timeout, tolerate=False):
    directory = output / 'cases' / row['case_id'] / item['variant']
    directory.mkdir(parents=True)
    template = (inputs / item['assets']['netlist']['path']).read_text()
    text = template.replace(CORPUS_TOKEN, str(corpus)).replace(ASSET_TOKEN, str(inputs / 'assets'))
    required = expected_observables(text)
    deck = directory / 'fixture.cir'; deck.write_text(text)
    options = dict(tolerate_definition_messages=True) if tolerate else {}
    neo_result = run_simulator(neo, False, deck, directory, env, timeout, **options)
    ref_result = run_simulator(reference, True, deck, directory, env, timeout, **options)
    result = dict(case_id=row['case_id'], identity=row['identity'], variant=item['variant'],
                  fixture_id=item['fixture_id'], materialized_fixture=file_record(deck),
                  required_signals=required, neospice=neo_result, reference=ref_result,
                  **compare_outcomes(neo_result, ref_result, required))
    write_json(directory / 'comparison.json', result)
    return result


def bounded_results(pool, execute, work, limit):
    """Keep a bounded batch of jobs/results resident while streaming to disk."""
    iterator = iter(work)
    pending = set()
    for _ in range(limit):
        try:
            pending.add(pool.submit(execute, next(iterator)))
        except StopIteration:
            break
    while pending:
        done, pending = wait(pending, return_when=FIRST_COMPLETED)
        for future in done:
            yield future.result()
            try:
                pending.add(pool.submit(execute, next(iterator)))
            except StopIteration:
                pass


def plan_scope(corpus, inputs, selected, scope_path=None):
    """Apply the declared scope before any simulator runs.

    The static criterion is always evaluated on the selected cases. A scope
    file, when given, must name this input manifest and its full exclusion list
    must reproduce from the inputs. Returns (excluded case IDs, run.json record).
    """
    scan = scan_cases(corpus, inputs, selected)
    excluded = set(excluded_case_ids(scan))
    record = dict(schema='neospice-kicad-scope-v1', category=DIGITAL_CATEGORY,
                  label=OUT_OF_SCOPE_LABEL[DIGITAL_CATEGORY],
                  criterion_id=digital_scope.CRITERION_ID, criterion=digital_scope.CRITERION,
                  implementation_sha256=digital_scope.implementation_sha256(), scope_file=None)
    if scope_path is not None:
        scope = load_scope(scope_path)
        verify_scope(corpus, inputs, scope, rescan=False)
        recorded = {c for e in scope['exclusions'] for c in e['case_ids']}
        selected_ids = {c['case_id'] for c in selected}
        if recorded & selected_ids != excluded:
            raise ValueError('scope file exclusions do not reproduce for the selected cases')
        record['scope_file'] = file_record(scope_path)
    return excluded, record


def run_experiment(inputs, corpus, output, neo, reference, spinit, *, case_ids=None, jobs=1,
                   timeout=DEFAULT_TIMEOUT_SECONDS, neospice_source=None, reference_source=None,
                   scope=None, tolerate_definition_messages=False):
    inputs, corpus, output = [Path(p).resolve() for p in (inputs, corpus, output)]
    neo, reference = [Path(p).resolve() for p in (neo, reference)]
    if output.exists():
        raise ValueError('output exists; choose a new run directory')
    if any(root == output or root in output.parents for root in (inputs, corpus)):
        raise ValueError('run output must be outside frozen inputs and corpus')
    if jobs < 1 or not math.isfinite(timeout) or timeout <= 0:
        raise ValueError('positive jobs and timeout required')
    manifest = verify(corpus, inputs)
    wanted = set(case_ids) if case_ids is not None else {c['case_id'] for c in manifest['cases']}
    selected = [c for c in manifest['cases'] if c['case_id'] in wanted]
    if not wanted or {c['case_id'] for c in selected} != wanted:
        raise ValueError('selection is empty or contains unknown case IDs')
    excluded, scope_record = plan_scope(corpus, inputs, selected, scope)
    # Out-of-scope fixtures are not executed and never receive a comparison status.
    out_of_scope = [dict(case_id=r['case_id'], variant=f['variant'], fixture_id=f['fixture_id'],
                         category=DIGITAL_CATEGORY)
                    for r in selected if r['case_id'] in excluded for f in r['fixtures']]
    out_counts = {}
    for item in out_of_scope:
        out_counts.setdefault(item['variant'], Counter())[item['category']] += 1
    out_counts = {v: dict(sorted(c.items())) for v, c in sorted(out_counts.items())}
    work = [(row, item) for row in selected if row['case_id'] not in excluded for item in row['fixtures']]
    # Validate generated public observables for the entire selected plan first.
    for row, item in work:
        expected_observables((inputs / item['assets']['netlist']['path']).read_text())
    output.mkdir(parents=True)
    plan = dict(input_manifest=file_record(inputs / 'manifest.json'),
                selected_cases=[c['case_id'] for c in selected],
                fixtures=[dict(case_id=r['case_id'], variant=f['variant'], fixture_id=f['fixture_id']) for r,f in work],
                scope=scope_record, out_of_scope_fixtures=out_of_scope,
                out_of_scope_by_variant=out_counts,
                jobs=jobs, timeout_seconds=timeout,
                tolerate_definition_messages=tolerate_definition_messages,
                # A binary does not name its source. Recorded before execution
                # and rechecked at completion; the binary hash is in preflight.
                source_revisions=run_source_revisions(neo, neospice_source, reference_source),
                complete=False,
                comparison=dict(reltol=RELTOL,vntol=VNTOL,abstol=ABSTOL,
                                formula='abs(neo-ng) <= reltol*max(abs(neo),abs(ng))+absolute_tolerance',
                                signals='required generated public nodes/source currents plus all non-internal reference outputs'),
                timing_scope='subprocess wall time, startup included; concurrent throughput run, not performance evidence')
    write_json(output / 'run.json', plan)
    write_json(output / 'progress.json', dict(phase='preflight', completed_fixtures=0, total_fixtures=len(work),
                                              out_of_scope_by_variant=out_counts))
    env = runtime_environment(spinit)
    runtime = preflight(output, neo, reference, spinit, env, timeout)
    write_json(output / 'progress.json', dict(phase='running', completed_fixtures=0, total_fixtures=len(work)))
    def execute(args):
        row, item = args
        return run_fixture(row, item, inputs, corpus, output, neo, reference, env, timeout,
                           tolerate_definition_messages)
    counts, completed = {}, 0
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        for result in bounded_results(pool, execute, work, jobs):
            counts.setdefault(result['variant'], Counter())[result['status']] += 1
            completed += 1
            if completed % 100 == 0:
                write_json(output / 'progress.json', dict(phase='running', completed_fixtures=completed, total_fixtures=len(work), counts_by_variant=counts, out_of_scope_by_variant=out_counts))
    # Refuse to label a run complete if inputs/runtime changed during execution.
    verify(corpus, inputs)
    if file_record(inputs / 'manifest.json') != plan['input_manifest']:
        raise ValueError('input manifest changed during execution; run remains incomplete')
    if runtime_inventory(neo, reference, spinit) != runtime['inventory']:
        raise ValueError('runtime changed during execution; run remains incomplete')
    if any(file_record(v['path']) != v for v in runtime.get('runner_sources', {}).values()):
        raise ValueError('runner source changed during execution; run remains incomplete')
    if completed != len(work):
        raise ValueError('incomplete fixture accounting')
    summary = {variant: dict(sorted(counts[variant].items())) for variant in sorted(counts)}
    # The source tree may move on while a long run executes. That does not
    # change the hashed binary, so it is recorded rather than rejected.
    revisions_at_end = run_source_revisions(neo, neospice_source, reference_source)
    plan.update(complete=True, completed_fixtures=completed, counts_by_variant=summary,
                source_revisions_unchanged=revisions_at_end == plan['source_revisions'])
    if revisions_at_end != plan['source_revisions']:
        plan['source_revisions_at_completion'] = revisions_at_end
    write_json(output / 'run.json', plan)
    write_json(output / 'progress.json', dict(phase='complete', completed_fixtures=completed, total_fixtures=len(work), counts_by_variant=summary, out_of_scope_by_variant=out_counts))
    return plan


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('inputs','corpus','output','neospice','ngspice','spinit'):
        parser.add_argument('--'+name, type=Path, required=True)
    parser.add_argument('--case-id', action='append', help='Exact frozen declaration ID; default all cases and every planned variant')
    parser.add_argument('--jobs', type=int, default=1)
    parser.add_argument('--timeout', type=float, default=DEFAULT_TIMEOUT_SECONDS,
                        help='Per-simulator wall-clock limit in seconds; recorded in run.json')
    parser.add_argument('--neospice-source', type=Path,
                        help='Source tree the neospice binary was built from; default: the Git tree containing the binary (recorded as inferred)')
    parser.add_argument('--ngspice-source', type=Path,
                        help='Source tree or release archive of the reference binary; never inferred')
    parser.add_argument('--scope', type=Path,
                        help='Scope overlay from kicad_experiment.py scope; its exclusions must reproduce. '
                             'Without it the same static criterion is still applied and recorded.')
    parser.add_argument('--tolerate-definition-messages', action='store_true',
                        help='Do not reject a run that exits 0 with a complete Operating Point plot for message-only failure classes (off by default; the analog gate keeps them as failures)')
    args=parser.parse_args()
    plan=run_experiment(args.inputs,args.corpus,args.output,args.neospice,args.ngspice,args.spinit,
                        case_ids=args.case_id,jobs=args.jobs,timeout=args.timeout,
                        neospice_source=args.neospice_source,reference_source=args.ngspice_source,
                        scope=args.scope,tolerate_definition_messages=args.tolerate_definition_messages)
    print(json.dumps({k:plan[k] for k in ('complete','completed_fixtures','counts_by_variant','out_of_scope_by_variant')},indent=2))


if __name__=='__main__':
    main()
