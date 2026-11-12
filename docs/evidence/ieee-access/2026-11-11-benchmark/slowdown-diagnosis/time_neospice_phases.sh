# usage: bt.sh BUILD_DIR SAMPLES case...  -> neo median load/analysis/total us per case
source ~/Codes/studio-env.sh
export OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 SPICE_SCRIPTS=$HOME/Codes/neospice-tag-ieee-access-evidence-2026-11-11/third_party/ngspice47-reference/cli/share/ngspice/scripts
B=$1; N=$2; shift 2
for C in "$@"; do
out=$(mktemp -u /tmp/bt.XXXXXX)
(cd /tmp && "$B/tests/bench_comprehensive" --case "$C" --samples "$N" --warmup 3 --output "$out" >/dev/null 2>&1)
/opt/homebrew/bin/python3.13 - "$out" "$C" <<'P'
import json,sys,statistics as st
L=[json.loads(l) for l in open(sys.argv[1]) if '"phase":"sample"' in l]
m=lambda s,k: st.median(x[s][k] for x in L)
print(f"{sys.argv[2]:24s} neo load {m('neo','load_us'):9.1f} anal {m('neo','analysis_us'):9.1f} total {m('neo','total_us'):9.1f} | ref total {m('reference','total_us'):9.1f} n={len(L)}")
P
rm -f "$out"
done
