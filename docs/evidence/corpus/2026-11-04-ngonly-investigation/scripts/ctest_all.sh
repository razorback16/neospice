#!/bin/bash
# Rebuild the worktree build (Release, -j6) and run the full ctest with the pinned ngspice 47 environment.
W=/home/subhagato/Codes/neospice/.claude/worktrees/agent-acac2479373fcbe85
bash /tmp/claude-1000/-home-subhagato-Codes-neospice/1ff33a94-63af-4044-8073-32293524f156/scratchpad/work/build.sh "$W" "$W/build" ON
tail -2 "$W/build.log"
R=/home/subhagato/Codes/neospice/third_party/ngspice47-reference
export LD_LIBRARY_PATH=$R/shared/lib PATH=$R/cli/bin:$PATH SPICE_SCRIPTS=$R/shared/share/ngspice/scripts
uptime
nice ctest --test-dir "$W/build" --parallel 6 --output-on-failure --timeout 1500 > /tmp/claude-1000/-home-subhagato-Codes-neospice/1ff33a94-63af-4044-8073-32293524f156/scratchpad/ctest.log 2>&1
echo "ctest rc=$?"
uptime
tail -25 /tmp/claude-1000/-home-subhagato-Codes-neospice/1ff33a94-63af-4044-8073-32293524f156/scratchpad/ctest.log
