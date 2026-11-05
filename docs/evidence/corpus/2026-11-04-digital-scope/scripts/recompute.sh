#!/bin/sh
# The command that produced ../data/. No simulator is run.
# The inputs that are not in the repository are identified by hash in
# ../data/scoped-summary.json ("inputs") and in
# ../../2026-11-04-ngonly-investigation/data/input-hashes.json.
set -eu
REPO=$(cd "$(dirname "$0")/../../../../.." && pwd)
HERE="$REPO/docs/evidence/corpus/2026-11-04-digital-scope"
: "${FREEZE:?directory of the frozen inputs, manifest sha256 c2c94732...}"
: "${CORPUS:?KiCad-Spice-Library Models at a8688952}"
: "${CK36_TREE:?extracted checkpoint 36 run tree (2026-09-11-checkpoint36-full-corpus.tar.gz)}"
: "${RUN1028_TREE:?2026-10-28 main run tree (cases tree sha256 5e931915...)}"
: "${RUN1028_LEDGER:?ledger from ngonly-investigation/scripts/extract_run.py, sha256 8f708020...}"

# 1. Build the scope overlay (writes a new file; refuses to overwrite).
#    python3 "$REPO/tools/kicad_experiment.py" scope --corpus "$CORPUS" \
#        --output "$FREEZE" --scope "$HERE/scope-digital-v1.json"
# 2. Check that it reproduces from the inputs with the current criterion.
python3 "$REPO/tools/kicad_experiment.py" verify-scope --corpus "$CORPUS" \
    --output "$FREEZE" --scope "$HERE/scope-digital-v1.json"
# 3. Recompute both archived runs under the scope.
python3 "$HERE/scripts/recompute.py" \
    --scope "$HERE/scope-digital-v1.json" \
    --manifest "$FREEZE/manifest.json" \
    --ck36 "$REPO/docs/evidence/joss/2026-09-11-checkpoint36-corpus-run47-records.json.gz" \
    --ck36-tree "$CK36_TREE" \
    --run1028 "$RUN1028_LEDGER" \
    --run1028-tree "$RUN1028_TREE" \
    --corpus "$CORPUS" \
    --out "$HERE/data"
# 4. The parse-robustness classes under the scope.
python3 "$HERE/scripts/robustness_scope.py" \
    "$REPO/docs/evidence/ieee-access/2026-11-03-parse-robustness/checkpoint36-classification.json.gz" \
    "$HERE/scope-digital-v1.json" "$HERE/data/robustness-scoped.json"
