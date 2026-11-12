# usage: bstep.sh COMMIT  -> build bench_comprehensive at COMMIT in neospice-bisect and time it
source ~/Codes/studio-env.sh
set -e
cd ~/Codes/neospice-bisect
git checkout -q --detach "$1"
t0=$(date +%s)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DNEOSPICE_BUILD_SWEEP_STRESS=ON > ~/Codes/bstep-cfg.log 2>&1
cmake --build build --target bench_comprehensive -j 24 > ~/Codes/bstep-build.log 2>&1 || { echo "BUILD FAILED $1"; tail -20 ~/Codes/bstep-build.log; exit 1; }
echo "== $(git log --oneline -1 | cut -c1-70)  (build $(( $(date +%s)-t0 ))s)"
/opt/homebrew/bin/bash ~/Codes/bt.sh ~/Codes/neospice-bisect/build 15 dc_diode_ladder_5000 noise_rc_grid_24
