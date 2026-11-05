#!/bin/bash
# Usage: time_one.sh DECK BINARY...  -- run each binary once on DECK, print wall time and exit code.
deck=$1; shift
out=/tmp/claude-1000/-home-subhagato-Codes-neospice/1ff33a94-63af-4044-8073-32293524f156/scratchpad/probe
mkdir -p "$out"
uptime
for b in "$@"; do
  s=$(date +%s.%N)
  OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 LC_ALL=C timeout 300 "$b" "$deck" -D ngbehavior=psa -o "$out/t.raw" > "$out/t.out" 2>&1
  rc=$?
  e=$(date +%s.%N)
  echo "$b rc=$rc wall=$(echo "$e - $s" | bc)"
  grep -iv '^warning' "$out/t.out" | grep -i -m3 'error\|fail\|converge'
done
uptime
