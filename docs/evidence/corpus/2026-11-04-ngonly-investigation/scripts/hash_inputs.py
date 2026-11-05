#!/usr/bin/env python3
"""Hash the large inputs of the investigation without copying them.

For a run directory: run.json, preflight.json, and a digest over every file
under cases/ (sorted relative path + SHA-256 per file), plus file/byte counts.
For a plain file: its SHA-256 and size.

Usage: hash_inputs.py OUT.json NAME=PATH...
"""
import hashlib
import json
import sys
from pathlib import Path


def sha(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


out = {}
for arg in sys.argv[2:]:
    name, path = arg.split('=', 1)
    p = Path(path)
    if p.is_file():
        out[name] = dict(path=str(p), sha256=sha(p), bytes=p.stat().st_size)
        continue
    tree = hashlib.sha256()
    files = total = 0
    for f in sorted(x for x in (p / 'cases').rglob('*') if x.is_file()):
        tree.update(('%s %s\n' % (f.relative_to(p), sha(f))).encode())
        files += 1
        total += f.stat().st_size
    rec = dict(path=str(p), cases_tree_sha256=tree.hexdigest(), cases_files=files, cases_bytes=total,
               tree_digest_method='sha256 over lines "<relative path> <file sha256>\\n" for every file under cases/, sorted by path')
    for extra in ('run.json', 'preflight.json'):
        if (p / extra).exists():
            rec[extra + '_sha256'] = sha(p / extra)
    out[name] = rec
Path(sys.argv[1]).write_text(json.dumps(out, indent=1) + '\n')
print(json.dumps(out, indent=1))
