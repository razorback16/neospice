#!/usr/bin/env bash
# Check the frozen analog baseline (docs/evidence/mixed-signal/analog-baseline.json).
# Usage: scripts/analog-baseline-check.sh [--repo-only] [extra analog_baseline.py args]
# Needs build/neospice built from the current tree, NGSPICE47_ROOT, and the frozen
# KiCad inputs in third_party/mixed-signal-baseline/kicad-inputs (regenerate with
# `python3 tools/kicad_experiment.py freeze --corpus <Models> --output <dir>`).
set -euo pipefail
cd "$(dirname "$0")/.."
: "${NGSPICE47_ROOT:=$(cd ../../.. 2>/dev/null && pwd)/third_party/ngspice47-reference}"
CORPUS="${KICAD_MODELS:-$(dirname "$NGSPICE47_ROOT")/KiCad-Spice-Library/Models}"
PY=python3
if [[ "${1:-}" == "--repo-only" ]]; then
    shift
    exec $PY tools/analog_baseline.py check --jobs "${JOBS:-16}" \
        --accepted docs/evidence/mixed-signal/accepted-log-changes.json \
        --accepted-outcomes docs/evidence/mixed-signal/accepted-outcome-changes.json "$@"
fi
exec $PY tools/analog_baseline.py check --jobs "${JOBS:-16}" \
    --accepted docs/evidence/mixed-signal/accepted-log-changes.json \
    --accepted-outcomes docs/evidence/mixed-signal/accepted-outcome-changes.json \
    --kicad-inputs third_party/mixed-signal-baseline/kicad-inputs \
    --kicad-corpus "$CORPUS" \
    --kicad-scope docs/evidence/corpus/2026-11-04-digital-scope/scope-digital-v1.json "$@"
