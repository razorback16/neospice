#!/bin/bash
# Rerun the selected fixtures with current main, pinned ngspice 47, 120 s limit, 2 jobs.
# Usage: rerun.sh OUTPUT_DIR SELECT_JSON NEOSPICE_BIN NEOSPICE_SOURCE
W=/tmp/claude-1000/-home-subhagato-Codes-neospice/1ff33a94-63af-4044-8073-32293524f156/scratchpad/work
WT=/home/subhagato/Codes/neospice/.claude/worktrees/agent-acac2479373fcbe85
N=/home/subhagato/Codes/neospice
R=$N/third_party/ngspice47-reference/cli
exec > "$1.log" 2>&1
uptime
nice python3 "$W/rerun_fixtures.py" --tools "$WT/tools" \
  --inputs /tmp/claude-1000/-home-subhagato-Codes-neospice/5f066451-def0-455d-8c0d-1eb7f0de17be/scratchpad/kicad-freeze \
  --corpus "$N/third_party/KiCad-Spice-Library/Models" \
  --output "$1" --select "$2" \
  --neospice "$3" --neospice-source "$4" \
  --ngspice "$R/bin/ngspice" --ngspice-source "$N/third_party/ngspice47-reference/ngspice-47.tar.gz" \
  --spinit "$R/share/ngspice/scripts/spinit" \
  --jobs 2 --timeout 120
echo "exit $?"
uptime
