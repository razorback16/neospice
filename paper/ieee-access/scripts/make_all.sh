#!/bin/sh
# Regenerate every IEEE Access figure and table from archived repository data.
# Each script prints INPUT lines (path, size, SHA-256) and OUTPUT lines.
# Python runs in a pinned throwaway environment (run.sh); the neospice project
# itself is not built. No benchmark or simulation is run.
set -eu
cd "$(dirname "$0")"

# The per-pair release-2 extract is committed under data/. Rebuild it only if
# it is missing and the hash-pinned raw log is still on this machine.
if [ ! -f data/release2-timings.jsonl.gz ]; then
    ./run.sh extract_release2_samples.py || \
        echo "WARNING: release-2 per-pair extract unavailable; speedup intervals will be marked DATA MISSING" >&2
fi

for script in fig_speedup fig_phase_split fig_corpus fig_adjoint_scaling \
              tab_workloads tab_corpus tab_klu tab_features; do
    echo "== $script"
    ./run.sh "$script.py"
done

# Alternative corpus artifacts from the newer summary-only full run
# (2026-10-28, source identical to the release revision), if archived.
if [ -f ../../../docs/evidence/ieee-access/2026-11-03-corpus-amdlu-regression/summary.json ]; then
    echo "== fig_corpus / tab_corpus (--run 2026-10-28)"
    ./run.sh fig_corpus.py --run 2026-10-28
    ./run.sh tab_corpus.py --run 2026-10-28
fi

# The earlier filter-design example data (906930c, CLI ngspice method) as a
# separate figure; never mixed with the archived sweep above.
echo "== fig_adjoint_scaling (examples/filter_design, 906930c)"
./run.sh fig_adjoint_scaling.py ../../../examples/filter_design/results.json --out fig_adjoint_scaling_906930c.pdf
