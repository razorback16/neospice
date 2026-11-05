#!/usr/bin/env python3
"""Apply the digital scope to the checkpoint 36 parse-robustness classification.

Input: docs/evidence/ieee-access/2026-11-03-parse-robustness/
checkpoint36-classification.json.gz (local, SHA-256 checked) and the scope
overlay. Output: robustness-scoped.json. No simulator is run.

    robustness_scope.py CLASSIFICATION.json.gz SCOPE.json OUT.json
"""
import gzip
import hashlib
import json
import sys
from collections import Counter

EXPECTED = '055a45ddcb84f1e73169d05491916d7024275eb40667cc71931b801d595531de'


def main():
    path, scope_path, out = sys.argv[1:4]
    digest = hashlib.sha256(open(path, 'rb').read()).hexdigest()
    assert digest == EXPECTED, digest
    data = json.load(gzip.open(path))
    excluded = set(json.load(open(scope_path))['exclusions'][0]['case_ids'])
    classes, excluded_classes = Counter(), Counter()
    primary_neo, primary_neo_trivial = Counter(), Counter()
    for case in data['cases']:
        out_of_scope = case['case_id'] in excluded
        (excluded_classes if out_of_scope else classes)[case['class']] += 1
        status = case['primary']['status'] if case.get('primary') else None
        if status in ('NEO_ONLY', 'NEO_TRIVIAL'):
            primary_neo['excluded' if out_of_scope else 'in_scope'] += 1
            if status == 'NEO_TRIVIAL':
                primary_neo_trivial['excluded' if out_of_scope else 'in_scope'] += 1
    assert sum(classes.values()) + sum(excluded_classes.values()) == sum(data['class_counts'].values())
    validatable = classes['A_validated'] + classes['D_disagree']

    def class_b(in_scope):
        rows = [c for c in data['cases'] if c['class'] == 'B_ng_fails_both'
                and (c['case_id'] not in excluded) == in_scope]
        clean = [c for c in rows if not c['isolated_driven']['neo_dropped']
                 and not c['isolated_driven']['neo_topo_err']]
        return dict(cases=len(rows), libraries=len({c['identity']['file'] for c in rows}),
                    driven_clean=len(clean), driven_clean_libraries=len({c['identity']['file'] for c in clean}),
                    driven_dropped=sum(c['isolated_driven']['neo_dropped'] for c in rows))
    result = dict(
        input=dict(path=path, sha256=digest),
        in_scope_class_counts=dict(sorted(classes.items())),
        out_of_scope_class_counts=dict(sorted(excluded_classes.items())),
        primary_neospice_only_fixtures=dict(primary_neo),
        primary_neospice_only_trivial=dict(primary_neo_trivial),
        class_b_in_scope=class_b(True), class_b_out_of_scope=class_b(False),
        in_scope_validated_agreement=dict(agree=classes['A_validated'], validatable=validatable,
                                          fraction=classes['A_validated'] / validatable))
    open(out, 'w').write(json.dumps(result, indent=1, sort_keys=True) + '\n')
    print(json.dumps(result, indent=1, sort_keys=True))


if __name__ == '__main__':
    main()
