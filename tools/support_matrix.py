#!/usr/bin/env python3
"""Derive the device x analysis support matrix from test evidence.

The matrix is *derived*, never hand-maintained: every cell is backed by named
tests in this repository, and the tier of each cell is decided by what those
tests actually do, not by what the prose says the simulator supports.

Tiers
-----
V  reference-verified  a test calls the pinned ngspice 47 reference for this
                       analysis and asserts against its result
~  exercised only      a test runs this analysis and asserts something, but no
                       ngspice reference result is involved (self-consistency)
X  unsupported         the combination fails explicitly, by assertion
-  no coverage         no test exercises it

`-` cells are the residual surface for the milestone 3 item-5 hazard (silent
acceptance of an unsupported combination). Enumerating them is the point.

Usage: tools/support_matrix.py [--check] > docs/support-matrix.md
"""
from __future__ import annotations
import argparse, json, re, subprocess, sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TESTS = ROOT / 'tests'

# Analyses as the engine exposes them, in the order capabilities.md lists them.
ANALYSES = ['dc_op', 'dc_sweep', 'transient', 'ac', 'noise',
            'tf', 'sens', 'pz', 'four']

# run_* call -> analysis column. run_dc covers the operating point.
RUN_TO_ANALYSIS = {
    'run_dc': 'dc_op', 'run_dc_sweep': 'dc_sweep', 'run_transient': 'transient',
    'run_ac': 'ac', 'run_noise': 'noise', 'run_tf': 'tf', 'run_sens': 'sens',
    'run_pz': 'pz', 'run_four': 'four', 'run_fourier': 'four',
}

# Device directories under tests/devices map to a display name. Devices with no
# directory of their own are attributed through the fixtures their tests load.
DEVICE_DIRS = {
    'asrc': 'B (ASRC)', 'bjt': 'BJT (Gummel-Poon)', 'bsim1': 'BSIM1', 'bsim2': 'BSIM2', 'bsim3': 'BSIM3',
    'bsim3v0': 'BSIM3v0', 'bsim3v1': 'BSIM3v1', 'bsim3v32': 'BSIM3v32',
    'bsim4': 'BSIM4', 'bsim4v5': 'BSIM4v5', 'bsim4v6': 'BSIM4v6',
    'bsim4v7': 'BSIM4v7', 'bsimsoi': 'BSIMSOI',
    'bsim3soipd': 'B3SOIPD', 'bsim3soifd': 'B3SOIFD', 'bsim3soidd': 'B3SOIDD',
    'dio': 'Diode', 'hfet1': 'HFET1', 'hfet2': 'HFET2', 'hicum2': 'HICUM L2',
    'hisim2': 'HiSIM2',
    'hisimhv': 'HiSIM_HV', 'hisimhv1': 'HiSIM_HV 1.x',
    'jfet': 'JFET', 'jfet2': 'JFET2', 'ltra': 'O (LTRA)', 'mes': 'MES', 'mesa': 'MESA',
    'mos1': 'MOS1', 'mos2': 'MOS2', 'mos3': 'MOS3', 'mos6': 'MOS6', 'mos9': 'MOS9',
    'soi3': 'SOI3', 'vbic': 'VBIC', 'vdmos': 'VDMOS',
}

# Devices with reference coverage but no directory of their own.
EXTRA_DEVICES = ['JFET', 'K (mutual inductance)', 'U (URC)', 'Y (TXL)', 'P (CPL)']

# Reference-calling test files outside tests/devices/. Every such file must be
# listed here or the tool refuses to run, so a new reference test cannot quietly
# fall outside the matrix. A file maps either to the devices it isolates, or to
# CIRCUIT, meaning it exercises a multi-device circuit or the harness itself and
# so supports no per-device claim.
CIRCUIT = object()
NON_DEVICE_FILES = {
    'tests/unit/test_bjt.cpp': ['BJT (Gummel-Poon)'],
    'tests/unit/test_kicad_bc547a.cpp': ['BJT (Gummel-Poon)'],
    'tests/unit/test_bjt_jfet_noise.cpp': ['BJT (Gummel-Poon)', 'JFET'],
    'tests/unit/test_bsim4v7_ac.cpp': ['BSIM4v7'],
    'tests/unit/test_coupled_inductor.cpp': ['K (mutual inductance)'],
    'tests/unit/test_noise.cpp': CIRCUIT,
    'tests/unit/test_noise_temp.cpp': CIRCUIT,
    'tests/unit/test_noise_flicker.cpp': CIRCUIT,
    'tests/unit/test_dc_sweep.cpp': CIRCUIT,
    'tests/unit/test_ths4131.cpp': CIRCUIT,
    'tests/unit/test_kicad_lm358_ns.cpp': CIRCUIT,
    'tests/unit/test_kicad_opa1632.cpp': CIRCUIT,
    'tests/unit/test_ngspice_compare.cpp': CIRCUIT,
    'tests/unit/test_ngspice47_audit.cpp': CIRCUIT,
    'tests/unit/test_native_passive47.cpp': CIRCUIT,
    'tests/unit/test_paired_measurement.cpp': CIRCUIT,
    'tests/unit/test_parallel_sweep.cpp': CIRCUIT,
    'tests/unit/test_gradient.cpp': CIRCUIT,
    'tests/unit/test_rff70n06.cpp': CIRCUIT,
    'tests/unit/test_parser_psa_compare.cpp': CIRCUIT,
    'tests/unit/test_subcircuit_expand.cpp': CIRCUIT,
    'tests/framework/ngspice_runner.cpp': CIRCUIT,
    'tests/wasm/gallery_reference.cpp': CIRCUIT,
    'tests/unit/test_asrc_factor_compare.cpp': ['B (ASRC)'],
    'tests/unit/test_ltra47.cpp': ['O (LTRA)'],
    'tests/unit/test_urc.cpp': ['U (URC)'],
    'tests/unit/test_txl.cpp': ['Y (TXL)'],
    'tests/unit/test_cpl.cpp': ['P (CPL)'],
    'tests/unit/test_mos_element_params.cpp': ['MOS1', 'BSIM3', 'BSIM4v7', 'BSIMSOI'],
    'tests/unit/test_analysis_order_compare.cpp': CIRCUIT,
    'tests/unit/test_options_scale_compare.cpp': CIRCUIT,
    'tests/unit/test_mos_binning_compare.cpp': CIRCUIT,
    'tests/unit/test_behavioral_passive_compare.cpp': CIRCUIT,
    'tests/unit/test_cktop_policy_compare.cpp': CIRCUIT,
    'tests/unit/test_dctran47_compare.cpp': CIRCUIT,
    'tests/unit/test_dead_node_pin.cpp': CIRCUIT,
    'tests/unit/test_input_error_parity.cpp': CIRCUIT,
    'tests/unit/test_nodeset_ic_compare.cpp': CIRCUIT,
    'tests/unit/test_noise_sources47.cpp': CIRCUIT,
    'tests/unit/test_optran_psa_compare.cpp': CIRCUIT,
    'tests/unit/test_tra47.cpp': CIRCUIT,
    'tests/unit/test_xspice_a_card.cpp': CIRCUIT,
    'tests/unit/test_event_registry.cpp': CIRCUIT,
    'tests/unit/test_xspice_analog_support.cpp': CIRCUIT,
    'tests/unit/test_xspice_analog_functions.cpp': CIRCUIT,
    'tests/unit/test_xspice_analog_state.cpp': CIRCUIT,
    'tests/unit/test_xspice_analog_tables.cpp': CIRCUIT,
    'tests/unit/test_external_code.cpp': CIRCUIT,
    'tests/unit/test_xspice_analog_switches.cpp': CIRCUIT,
    'tests/unit/test_xspice_analog_sources.cpp': CIRCUIT,
    'tests/unit/test_xspice_analog_xtradev.cpp': CIRCUIT,
    'tests/unit/test_temp_card.cpp': CIRCUIT,
    'tests/unit/test_auto_bridge_compare.cpp': CIRCUIT,
    'tests/unit/test_control_card_values.cpp': CIRCUIT,
    'tests/unit/test_shunt_options.cpp': CIRCUIT,
    'tests/unit/test_xspice_analog_tlines.cpp': CIRCUIT,
    'tests/unit/test_xspice_analog_table_models.cpp': CIRCUIT,
    'tests/unit/test_xspice_analog_spice2poly.cpp': CIRCUIT,
}

TEST_RE = re.compile(r'^\s*TEST(_F|_P)?\s*\(\s*([A-Za-z0-9_]+)\s*,\s*([A-Za-z0-9_]+)\s*\)',
                     re.M)


def split_tests(text: str):
    """Yield (suite, name, body) for each gtest block, plus the file preamble.

    The preamble (everything before the first TEST) carries fixture SetUp() and
    file-local helpers, which is where reference calls often hide.
    """
    marks = [(m.start(), m.group(2), m.group(3)) for m in TEST_RE.finditer(text)]
    if not marks:
        return text, []
    preamble = text[:marks[0][0]]
    masked = mask_literals(text)
    # A TEST body ends at its closing brace. Code between one TEST and the next
    # (file-local helpers) belongs to the tests that call it, not to the TEST
    # that happens to precede it.
    bodies, between = [], []
    for i, (start, suite, name) in enumerate(marks):
        nxt = marks[i + 1][0] if i + 1 < len(marks) else len(text)
        end = block_end(masked, start, nxt)
        bodies.append((suite, name, start, end))
        between.append((end, nxt))
    helpers = {}
    for lo, hi in between:
        for m in FUNC_DEF_RE.finditer(masked, lo, hi):
            close = block_end(masked, m.end() - 1, hi)
            helpers.setdefault(m.group(1), text[m.start():close])
    out = []
    for suite, name, start, end in bodies:
        body = text[start:end]
        seen, todo = set(), [body]
        while todo:          # inline the helpers a test calls, transitively
            chunk = todo.pop()
            for h, hbody in helpers.items():
                if h not in seen and re.search(r'\b' + re.escape(h) + r'\s*\(', chunk):
                    seen.add(h)
                    todo.append(hbody)
        out.append((suite, name, body + ''.join('\n' + helpers[h] for h in sorted(seen))))
    return preamble, out


FUNC_DEF_RE = re.compile(r'\b([A-Za-z_]\w*)\s*\([^;{}()]*(?:\([^;{}()]*\)[^;{}()]*)*\)\s*(?:const\s*)?\{')
LITERAL_RE = re.compile(r'R"([^(\s]*)\((?:.|\n)*?\)\1"|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|//[^\n]*|/\*(?:.|\n)*?\*/')


def mask_literals(text: str) -> str:
    """Blank out string, character and comment text so braces in netlists do not count."""
    return LITERAL_RE.sub(lambda m: re.sub(r'[^\n]', ' ', m.group(0)), text)


def block_end(masked: str, start: int, limit: int) -> int:
    """End of the brace block whose first '{' is at or after `start`; `limit` if unbalanced."""
    depth = 0
    i = masked.find('{', start, limit)
    if i < 0:
        return limit
    while i < limit:
        c = masked[i]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return limit


# A reference call is qualified by an NgspiceRunner-typed receiver. Anything
# else calling run_* is the engine under test; punctuation is not the
# discriminator, because neospice is also called as `sim.run_dc(...)`.
REFERENCE_RECEIVER = r'(?:ngspice_?|reference_?runner|reference|ng)\s*(?:->|\.)\s*'


def analyses_in(body: str, reference: bool):
    """Analyses reached in `body`, restricted to reference calls when asked."""
    found = set()
    for call, analysis in RUN_TO_ANALYSIS.items():
        pat = (REFERENCE_RECEIVER + call + r'\b') if reference else (call + r'\b')
        if re.search(pat, body):
            found.add(analysis)
    return found


# Tests written with tests/framework/live_reference.hpp: expect_match runs the
# analysis card it is given in both simulators and compares every vector.
LIVE_CALL_RE = re.compile(r'\b(?:live::expect_match|expect_all)\s*\(')
LIVE_CARD_RE = re.compile(r'"(?:[^"]*\\n)?\.(op|dc|tran|ac|noise)\b')
LIVE_CARDS = {'op': 'dc_op', 'dc': 'dc_sweep', 'tran': 'transient', 'ac': 'ac',
              'noise': 'noise'}


def live_analyses(body: str):
    """Analyses a test compares through live_reference.hpp."""
    if not LIVE_CALL_RE.search(body):
        return set()
    return {LIVE_CARDS[c] for c in LIVE_CARD_RE.findall(body)}


TRIVIAL_RE = re.compile(r'(?:EXPECT|ASSERT)_TRUE\s*\(\s*(?:true|1)\s*\)|\bSUCCEED\s*\(\s*\)')


def real_assertions(body: str) -> int:
    """Assertions that can actually fail.

    A test whose only assertion is EXPECT_TRUE(true) proves nothing, however
    much work its body does. One such test exists (a BSIM4v7 audit that runs a
    reference comparison at a 1e30 tolerance and prints the margins to stderr).
    It must not be counted as evidence of agreement.
    """
    return len(re.findall(r'\b(?:EXPECT|ASSERT)_[A-Z_]+', TRIVIAL_RE.sub('', body)))


def asserts(body: str) -> bool:
    return real_assertions(body) > 0


ASSERT_CALL_RE = re.compile(r'\b(?:EXPECT|ASSERT)_[A-Z_]+\s*\(')


def assertion_args(body: str):
    return [_balanced(body, m.end(), '(', ')') for m in ASSERT_CALL_RE.finditer(body)]


def reference_ids(body: str):
    """Identifiers bound to the result of a reference call.

    Matches both `auto x = ng.run_dc(...)` and a bare reassignment to a
    previously declared variable, which the DC sweep tests use. One level of
    transitivity is followed, because those tests bind the reference's current
    vector to a second name before comparing.
    """
    ids = set(re.findall(r'([A-Za-z_]\w*)\s*=\s*' + REFERENCE_RECEIVER + r'run_[a-z_]+',
                         body))
    for _ in range(2):
        for m in re.finditer(r'([A-Za-z_]\w*)\s*=\s*([^;]+);', body):
            name, expr = m.group(1), m.group(2)
            if name in ids:
                continue
            if any(re.search(r'\b' + re.escape(i) + r'\b', expr) for i in ids):
                ids.add(name)
    return ids


def reference_result_is_asserted(body: str) -> bool:
    """Whether the reference result actually enters a comparison.

    Merely calling the reference and asserting something is not agreement: a
    test may assert `reference.status.converged` as a precondition and then
    check only its own output. A cell is reference-verified when the body runs
    a comparator, or when an assertion names the value bound to the reference.
    """
    if re.search(r'\bcompare_[a-z_]+\s*\(', body):
        return True
    ids = reference_ids(body)
    if not ids:
        return False
    return any(re.search(r'\b' + re.escape(i) + r'\b', arg)
               for arg in assertion_args(body) for i in ids)


COMPARE_TOL_RE = re.compile(
    r'compare_(dc|transient|ac|noise)\s*\([^;]*?\{\s*([0-9.eE+-]+)\s*,\s*([0-9.eE+-]+)\s*\}', re.S)


def body_tolerances(body: str):
    """Widest relative tolerance used by each comparator kind in this test."""
    out = {}
    for m in COMPARE_TOL_RE.finditer(body):
        kind, rel = m.group(1), _num(m.group(2))
        out[kind] = max(out.get(kind, 0.0), rel)
    return out


def _balanced(body: str, start: int, open_ch: str, close_ch: str) -> str:
    i, depth = start, 1
    while i < len(body) and depth:
        if body[i] == open_ch: depth += 1
        elif body[i] == close_ch: depth -= 1
        i += 1
    return body[start:i]


def rejection_spans(body: str):
    """Text of each span asserting that the engine under test must fail.

    Two idioms are in use and both must be caught: EXPECT_THROW/ASSERT_THROW,
    and a `try { ...; FAIL(); } catch (...)` block. Only the second is used for
    an analysis that a device rejects.

    An analysis is *rejected* only when the call that must fail is the analysis
    itself. A test that throws on load() and separately compares a supported
    form must not have its comparison misread as a rejection.
    """
    out = []
    for m in re.finditer(r'(?:EXPECT|ASSERT)_THROW\s*\(', body):
        out.append(_balanced(body, m.end(), '(', ')'))
    for m in re.finditer(r'\btry\s*\{', body):
        span = _balanced(body, m.end(), '{', '}')
        if re.search(r'\bFAIL\s*\(', span):
            out.append(span)
    return out


# Reference comparisons that are weaker than the tier alone conveys, each read
# by hand. A `V` here is real, but the note says what it does and does not
# cover. The tool fails on an entry that no longer matches any test, so these
# cannot rot, and fails on an unconfirmed comparison that is not listed.
WEAK_COMPARISONS: dict[str, str] = {
    'Bsim1Compare.NoiseOf47FollowsTheStateOffset':
        'ngspice 47 b1noi.c reads the state offsets `B1states+ 7` and `B1states+ 4` as gm '
        'and cd, so its noise follows the position of the device in the state vector. '
        'The test shows that with two decks; the BSIM1 spectra neospice is compared with '
        'come from a 47 CLI whose b1noi.c reads the state values '
        '(`Bsim1Compare.NoiseMatchesTheReferenceWithTheStateOffsetsReplacedByGmAndCd`).',
    'Bsim2Compare.NoiseOf47FollowsTheStateOffset':
        'ngspice 47 b2noi.c has the BSIM1 defect: it reads the state offsets `B2states+ 7` and '
        '`B2states+ 4` as gm and cd. The BSIM2 spectra neospice is compared with come from a 47 '
        'CLI whose b2noi.c reads the state values '
        '(`Bsim2Compare.NoiseMatchesTheReferenceWithTheStateOffsetsReplacedByGmAndCd`).',
}

NON_ASSERTING = []
UNCOMPARED = []
WIDE = {}      # (device, analysis) -> widest relative tolerance seen


def collect():
    """Walk every C++ test file and attribute analyses to devices."""
    cells = defaultdict(lambda: defaultdict(lambda: {'V': [], '~': [], 'X': []}))
    for path in sorted(TESTS.rglob('*.cpp')):
        rel = path.relative_to(ROOT).as_posix()
        parts = path.relative_to(TESTS).parts
        text = path.read_text(errors='replace')
        if parts[0] == 'devices' and len(parts) > 2:
            devices = [DEVICE_DIRS[parts[1]]] if parts[1] in DEVICE_DIRS else []
        elif (re.search(REFERENCE_RECEIVER + r'run_[a-z_]+', text)
              or ('live_reference.hpp"' in text and rel in NON_DEVICE_FILES)):
            mapped = NON_DEVICE_FILES.get(rel)
            if mapped is None:
                raise SystemExit(
                    f'{rel} calls the reference but is not classified in '
                    'NON_DEVICE_FILES; add it so the matrix cannot silently '
                    'omit reference coverage.')
            devices = [] if mapped is CIRCUIT else mapped
        else:
            continue
        if not devices:
            continue
        preamble, tests = split_tests(text)
        # Fixture SetUp and file helpers apply to every test in the file.
        shared_ref = analyses_in(preamble, reference=True)
        for suite, name, body in tests:
            full = f'{suite}.{name}'
            # gtest never runs DISABLED_ tests, so they back no cell.
            if name.startswith('DISABLED_') or suite.startswith('DISABLED_'):
                continue
            live = live_analyses(body)
            for device in devices:
                for a in live:
                    cells[device][a]['V'].append((full, rel))
            if not asserts(body):
                if analyses_in(body, reference=True):
                    NON_ASSERTING.append((f'{suite}.{name}', rel))
                continue
            all_calls = analyses_in(body, reference=True) | analyses_in(body, reference=False)
            ref = analyses_in(body, reference=True)
            if all_calls and shared_ref:
                ref |= shared_ref          # fixture SetUp() ran the reference
            if full in WEAK_COMPARISONS and ref:
                UNCOMPARED.append((full, rel, sorted(ref)))
            if ref and not reference_result_is_asserted(body):
                if full in WEAK_COMPARISONS:
                    pass
                else:
                    raise SystemExit(
                        f'{full} ({rel}) obtains an ngspice 47 result but no '
                        'assertion depends on it. Either it is not a reference '
                        'comparison, or it compares in a form this tool cannot '
                        'see. Read it and add it to MANUAL_V with a note, or fix '
                        'the test.')
            rejected = set()
            for span in rejection_spans(body):
                if re.search(REFERENCE_RECEIVER, span):
                    continue          # the reference is expected to fail, not us
                named = analyses_in(span, reference=False)
                if named:
                    rejected |= named
                elif re.search(r'\brun\s*\(', span):
                    # A generic run() dispatches on the netlist. Attribute the
                    # rejection to whatever analysis the reference ran here.
                    rejected |= ref
            tols = body_tolerances(body)
            for device in devices:
                for a in ref - rejected:
                    kind = {'dc_op': 'dc', 'dc_sweep': 'dc'}.get(a, a)
                    if kind in tols:
                        k = (device, a)
                        WIDE[k] = max(WIDE.get(k, 0.0), tols[kind])
                for a in rejected:
                    cells[device][a]['X'].append((full, rel))
                for a in ref - rejected:
                    cells[device][a]['V'].append((full, rel))
                for a in all_calls - ref - rejected:
                    cells[device][a]['~'].append((full, rel))
    return cells


def tolerances():
    """Literal tolerance arguments to compare_* calls, per file."""
    out = defaultdict(set)
    pat = re.compile(r'compare_(dc|transient|ac|noise)\s*\([^;]*?\{\s*([0-9.eE+-]+)\s*,\s*([0-9.eE+-]+)\s*\}',
                     re.S)
    for path in sorted(TESTS.rglob('*.cpp')):
        text = path.read_text(errors='replace')
        for m in pat.finditer(text):
            out[(path.relative_to(ROOT).as_posix(), m.group(1))].add(
                (m.group(2), m.group(3)))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true',
                    help='exit non-zero if the committed matrix is out of date')
    ap.add_argument('--json', action='store_true')
    args = ap.parse_args()
    cells = collect()
    seen = {n for n, _, _ in UNCOMPARED}
    stale = sorted(set(WEAK_COMPARISONS) - seen)
    if stale:
        raise SystemExit(f'WEAK_COMPARISONS lists tests that no longer back any '
                         f'cell: {stale}. Remove them or fix the note.')
    tol = tolerances()
    doc = render(cells, tol)
    target = ROOT / 'docs/support-matrix.md'
    if args.check:
        current = target.read_text() if target.exists() else ''
        if current.rstrip() != doc.rstrip():
            print('docs/support-matrix.md is stale; regenerate with '
                  'tools/support_matrix.py > docs/support-matrix.md', file=sys.stderr)
            return 1
        return 0
    if args.json:
        json.dump({d: {a: {t: v for t, v in s.items() if v}
                       for a, s in ax.items()} for d, ax in cells.items()},
                  sys.stdout, indent=1)
        return 0
    print(doc)
    return 0


def render(cells, tol):
    names = sorted(set(DEVICE_DIRS.values()) | set(EXTRA_DEVICES))
    w = max(len(d) for d in names)
    cw = {a: max(len(a), 3) for a in ANALYSES}
    L = []
    L.append('## Device x analysis support matrix')
    L.append('')
    L.append('**Generated by `tools/support_matrix.py`. Do not edit by hand.**')
    L.append('Regenerate with `tools/support_matrix.py > docs/support-matrix.md`;')
    L.append('`--check` fails if this file is stale.')
    L.append('')
    L.append('Every cell is decided by what the tests in this repository actually')
    L.append('do, not by what the prose claims. The reference is ngspice 47 only.')
    L.append('')
    L.append('| Tier | Meaning |')
    L.append('| --- | --- |')
    L.append('| `V` | **Reference-verified.** A test runs this analysis and asserts '
             'against a result obtained from ngspice 47. |')
    L.append('| `~` | **Exercised only.** A test runs this analysis and asserts '
             'something, but no ngspice result is involved. This is '
             'self-consistency, not agreement. |')
    L.append('| `X` | **Unsupported, and fails explicitly.** A test asserts that '
             'the combination raises rather than returning a result. |')
    L.append('| `-` | **No coverage.** No test exercises it. |')
    L.append('| `V*` | Reference-verified, but the widest backing tolerance is '
             'looser than the 1e-3 relative the corpus comparison uses. The '
             'value is given below. |')
    L.append('')
    L.append('| ' + 'Device'.ljust(w) + ' | ' +
             ' | '.join(a.ljust(cw[a]) for a in ANALYSES) + ' |')
    L.append('| ' + '-' * w + ' | ' +
             ' | '.join('-' * cw[a] for a in ANALYSES) + ' |')
    for device in names:
        row = []
        for a in ANALYSES:
            st = cells.get(device, {}).get(a, {})
            mark = ('V' if st.get('V') else 'X' if st.get('X')
                    else '~' if st.get('~') else '-')
            if mark == 'V' and WIDE.get((device, a), 0.0) > 1e-3:
                mark = 'V*'
            row.append(mark.ljust(cw[a]))
        L.append('| ' + device.ljust(w) + ' | ' + ' | '.join(row) + ' |')
    L.append('')
    L.append('### What this table does not cover')
    L.append('')
    L.append('Rows are device *models* that have isolated tests, or tests')
    L.append('attributable to them by file. Twelve device types listed in')
    L.append('`docs/capabilities.md` have no row at all: R, C, L, V, I, E, G, F,')
    L.append('H, S, W and the lossless T line. They are exercised, but only')
    L.append('inside multi-device circuit tests, which support no per-device')
    L.append('claim and so contribute to no cell:')
    L.append('')
    for f in sorted(k for k, v in NON_DEVICE_FILES.items() if v is CIRCUIT):
        L.append(f'- `{f}`')
    L.append('')
    L.append('So "of N cells" below counts only the rows present. It is not a')
    L.append('coverage figure for the simulator as a whole.')
    L.append('')
    L.append('### What the empty columns mean')
    L.append('')
    L.append('`tf`, `sens`, `pz` and `four` are `-` for every device, and that is')
    L.append('not an oversight in the test suite alone: `NgspiceRunner`')
    L.append('(`tests/framework/ngspice_runner.hpp`) exposes only `run_dc`,')
    L.append('`run_dc_sweep`, `run_transient`, `run_ac` and `run_noise`. These')
    L.append('columns therefore have no per-device reference coverage.')
    L.append('Separately, `Gradient.MatchesNgspice47Sensitivity` compares the')
    L.append('adjoint API with ngspice 47 `.sens` through `NgspiceLib`. That')
    L.append('circuit-level test does not verify `run_sens()` or fill these cells.')
    L.append('`tests/unit/test_pz.cpp` and')
    L.append('`tests/unit/test_fourier.cpp` exist and pass, but assert against')
    L.append('analytically derived values, not the reference. `docs/capabilities.md`')
    L.append('lists all four as analysis entry points; that is a statement about')
    L.append('implementation, and this table is the statement about verification.')
    L.append('')
    L.append('### The `-` cells are the residual silent-acceptance surface')
    L.append('')
    L.append('Milestone 3 item 5 forbids returning an apparently valid result for')
    L.append('something that is not supported. A `-` cell is precisely a')
    L.append('combination that no test has ever run against the reference, so')
    L.append('nothing establishes whether it agrees, fails loudly, or returns a')
    L.append('plausible wrong answer. Enumerating them is the point of this table.')
    L.append('')
    counts = {t: 0 for t in 'V~X-'}
    for device in names:
        for a in ANALYSES:
            st = cells.get(device, {}).get(a, {})
            counts['V' if st.get('V') else 'X' if st.get('X')
                   else '~' if st.get('~') else '-'] += 1
    total = len(names) * len(ANALYSES)
    L.append(f'Of {total} cells: **{counts["V"]} reference-verified**, '
             f'{counts["~"]} exercised only, {counts["X"]} explicitly rejected, '
             f'**{counts["-"]} with no coverage**.')
    L.append('')
    L.append('### Tolerances wider than the corpus comparison')
    L.append('')
    L.append('A `V` is not a uniform claim. Every cell below is reference-verified,')
    L.append('but at a tolerance looser than the 1e-3 relative bound the corpus')
    L.append('comparison uses, so it must not be read as the same strength of')
    L.append('agreement. The value is the widest relative tolerance any backing')
    L.append('test passes to a comparator.')
    L.append('')
    L.append('| Device | Analysis | Widest relative tolerance |')
    L.append('| --- | --- | --- |')
    for (device, a), v in sorted(WIDE.items()):
        if v > 1e-3:
            L.append(f'| {device} | {a} | **{v:g}** |')
    if not any(v > 1e-3 for v in WIDE.values()):
        L.append('| none | none | every backing tolerance is at most 1e-3 |')
    L.append('')
    if UNCOMPARED:
        L.append('### Reference comparisons weaker than the tier conveys')
        L.append('')
        L.append('These are genuine `V` cells, but a `V` should not hide what the')
        L.append('comparison actually covers. Each was read rather than inferred.')
        L.append('')
        for name, f, ax in sorted(set((n, f, tuple(a)) for n, f, a in UNCOMPARED)):
            L.append(f'- `{name}` (`{f}`, {", ".join(ax)}): {WEAK_COMPARISONS[name]}')
        L.append('')
    L.append('### Backing tests')
    L.append('')
    for device in names:
        rows = []
        for a in ANALYSES:
            st = cells.get(device, {}).get(a, {})
            for tier in ('V', 'X', '~'):
                for name, f in sorted(set(st.get(tier, []))):
                    rows.append(f'| {a} | `{tier}` | `{name}` | `{f}` |')
        if not rows:
            continue
        L.append(f'#### {device}')
        L.append('')
        L.append('| Analysis | Tier | Test | File |')
        L.append('| --- | --- | --- | --- |')
        L.extend(rows)
        L.append('')
    return '\n'.join(L)


def _num(x):
    try: return float(x)
    except ValueError: return 0.0


if __name__ == '__main__':
    sys.exit(main() or 0)
