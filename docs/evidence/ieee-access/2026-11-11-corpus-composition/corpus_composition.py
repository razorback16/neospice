#!/usr/bin/env python3
"""Composition of the frozen KiCad corpus, from the freeze manifest alone.

Usage: corpus_composition.py MANIFEST.json > summary.json

Reads only the manifest that `tools/kicad_experiment.py freeze` writes. It runs
no simulator and reads no outcome. Counts cover every generated case,
including the cases the digital-primitive scope later excludes.
"""
import collections
import hashlib
import json
import sys


def main():
    path = sys.argv[1]
    raw = open(path, "rb").read()
    manifest = json.loads(raw)
    cases = manifest["cases"]
    kind = collections.Counter(c["identity"]["kind"] for c in cases)
    model_type = collections.Counter(
        str(c["info"]).upper() for c in cases if c["identity"]["kind"] == "model")
    ports = collections.Counter(
        int(str(c["info"]).split("-")[0]) for c in cases if c["identity"]["kind"] == "subckt")
    files = {c["identity"]["file"] for c in cases}
    folder_cases = collections.Counter(c["identity"]["file"].split("/")[0] for c in cases)
    folder_files = collections.Counter(f.split("/")[0] for f in files)
    variants = collections.Counter(f["variant"] for c in cases for f in c["fixtures"])
    per_file = collections.Counter(c["identity"]["file"] for c in cases)
    top = sorted(per_file.values(), reverse=True)

    def port_bin(lo, hi):
        return sum(v for k, v in ports.items() if lo <= k <= hi)

    json.dump({
        "manifest_sha256": hashlib.sha256(raw).hexdigest(),
        "manifest_bytes": len(raw),
        "corpus_revision": manifest.get("corpus_revision"),
        "source_files_in_inventory": len(manifest["source_files"]),
        "source_files_with_cases": len(files),
        "cases": len(cases),
        "fixtures_by_variant": dict(sorted(variants.items())),
        "cases_by_kind": dict(sorted(kind.items())),
        "model_cases_by_type": dict(sorted(model_type.items())),
        "subckt_cases_by_port_count": {
            "2": port_bin(2, 2), "3": port_bin(3, 3), "4": port_bin(4, 4),
            "5-8": port_bin(5, 8), "9+": port_bin(9, 10 ** 6),
            "other": port_bin(-10 ** 6, 1), "max": max(ports)},
        "cases_by_top_folder": dict(sorted(folder_cases.items())),
        "files_with_cases_by_top_folder": dict(sorted(folder_files.items())),
        "cases_in_largest_10_files": sum(top[:10]),
        "cases_in_largest_50_files": sum(top[:50]),
        "declarations_without_fixtures": len(manifest.get("declarations_without_fixtures", [])),
    }, sys.stdout, indent=2)
    print()


if __name__ == "__main__":
    main()
