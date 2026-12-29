#!/opt/homebrew/bin/bash
# Remote driver; started by tag-evidence.sh. Args: LABEL SHA DRY MAXLOAD JOBS ONLY EVROOT SRC
set -uo pipefail
LABEL=$1; SHA=$2; DRY=$3; MAXLOAD=$4; JOBS=$5; ONLY=$6; EVROOT=$7; SRC=$8
SHORT=${SHA:0:7}
source ~/Codes/studio-env.sh
R=$HOME/Codes/neospice/third_party/ngspice47-reference
SPINIT=$R/shared/share/ngspice/scripts/spinit
PY=/opt/homebrew/bin/python3.13
ROOT=$EVROOT/$LABEL
BUILD=$SRC/build-$SHORT
VENV=$HOME/Codes/venvs/$SHORT
STATUS=$ROOT/status.log
mkdir -p "$ROOT" "$HOME/Codes/venvs" "$SRC/third_party"
# Untracked, git-ignored inputs: the pinned reference build and the KiCad library checkout.
ln -sfn "$R" "$SRC/third_party/ngspice47-reference"
ln -sfn "$HOME/Codes/neospice/third_party/KiCad-Spice-Library" "$SRC/third_party/KiCad-Spice-Library"
echo $$ > "$ROOT/.driver.pid"
trap 'rm -f "$ROOT/.driver.pid"' EXIT

say() { echo "$*" | tee -a "$STATUS"; }

# A different sha under the same label is refused (real runs only).
if [ -f "$ROOT/TAG_SHA" ] && [ "$(cat "$ROOT/TAG_SHA")" != "$SHA" ]; then
  say "ABORT $ROOT/TAG_SHA holds $(cat "$ROOT/TAG_SHA"), not $SHA; refusing to mix commits"; echo 2 > "$ROOT/driver.exit"; exit 2
fi
echo "$SHA" > "$ROOT/TAG_SHA"
[ "$DRY" = 1 ] && SUFFIX="(dry-run)" || SUFFIX=""

wanted() { [ -z "$ONLY" ] && return 0; [[ ",$ONLY," == *",$1,"* ]]; }
load1() { uptime | sed -E 's/.*load averages?: *//' | awk '{gsub(",","",$1); print $1}'; }

wait_quiet() {   # timing steps need a quiet machine; wait up to 30 minutes
  [ "$DRY" = 1 ] && return 0
  local n=0 l
  while :; do
    l=$(load1)
    awk -v l="$l" -v m="$MAXLOAD" 'BEGIN{exit !(l<m)}' && return 0
    [ $n -eq 0 ] && say "WAIT load1=$l >= $MAXLOAD, waiting for a quiet machine"
    n=$((n+1)); [ $n -gt 60 ] && return 1
    sleep 30
  done
}

envdump() {      # $1 = output file
  {
    echo "label $LABEL"; echo "tag_sha $SHA"; echo "dry_run $DRY"
    echo "date_utc $(date -u +%FT%TZ)"; echo "date_local $(date +%FT%T%z)"
    echo "== uname"; uname -a
    echo "== sw_vers"; sw_vers
    echo "== cpu"; sysctl machdep.cpu.brand_string hw.ncpu hw.physicalcpu hw.perflevel0.physicalcpu hw.perflevel1.physicalcpu hw.memsize 2>/dev/null
    echo "== thermal/power"; pmset -g therm 2>/dev/null | head -5; pmset -g 2>/dev/null | grep -Ei "lowpowermode|sleep" | head -3
    echo "== git"; (cd "$SRC" && git rev-parse HEAD && git status --porcelain | head -5 && echo "status_lines $(git status --porcelain | wc -l)")
    echo "== reference"; cat "$R/version.txt" 2>/dev/null; ls -l "$R/ngspice-47.tar.gz" 2>/dev/null; shasum -a 256 "$R/ngspice-47.tar.gz" 2>/dev/null
    echo "== kicad library"; git -C "$HOME/Codes/neospice/third_party/KiCad-Spice-Library" rev-parse HEAD 2>&1
    echo "== toolchain"; /usr/bin/clang++ --version 2>/dev/null | head -2; cmake --version | head -1; ninja --version
    echo "== python"; "$PY" --version; [ -x "$VENV/bin/pip" ] && "$VENV/bin/pip" freeze 2>/dev/null
    echo "== env"; env | grep -E '^(OMP|OPENBLAS|NEOSPICE|SPICE|DYLD|PATH)' | sort
    echo "== uptime"; uptime
    echo "== top cpu consumers"; ps -axo pid,pcpu,comm -r | head -12
  } > "$1" 2>&1
}

# run_step NAME FUNCTION ; FUNCTION runs with cwd=$ROOT/NAME, writes its raw output there,
# prints a one-line detail on stdout, and returns 0 (ok), 3 (ok with recorded failures) or other (failed).
run_step() {
  local name=$1 fn=$2 d="$ROOT/$1" t0 t1 rc detail
  wanted "$name" || { say "STEP $name SKIPPED not selected $SUFFIX"; return 0; }
  if [ "$DRY" = 0 ] && [ -f "$d/DONE" ] && grep -q "\"sha\": \"$SHA\"" "$d/DONE"; then
    say "STEP $name SKIPPED already done ($(grep -o '"status": "[^"]*"' "$d/DONE")) $SUFFIX"; return 0
  fi
  if [ -e "$d" ]; then mv "$d" "$d.partial-$(date +%Y%m%d-%H%M%S)"; fi
  mkdir -p "$d"
  t0=$(date +%s)
  if [[ "$name" == benchmark-* || "$name" == adjoint || "$name" == incremental ]]; then
    wait_quiet || { say "STEP $name BLOCKED load never fell below $MAXLOAD $SUFFIX"; rm -rf "$d"; return 1; }
  fi
  envdump "$d/environment.txt"
  { echo "before: $(uptime)"; } > "$d/uptime.txt"
  detail=$(cd "$d" && "$fn" 2> "$d/step-stderr.log"); rc=$?
  { echo "after:  $(uptime)"; } >> "$d/uptime.txt"
  t1=$(date +%s)
  local st
  case $rc in 0) st=OK ;; 3) st=OK_WITH_FAILURES ;; *) st=FAILED ;; esac
  if [ "$st" != FAILED ] && [ "$DRY" = 0 ]; then
    printf '{"step": "%s", "sha": "%s", "status": "%s", "exit": %s, "seconds": %s, "end_utc": "%s"}\n' \
      "$name" "$SHA" "$st" "$rc" $((t1-t0)) "$(date -u +%FT%TZ)" > "$d/DONE"
  fi
  say "STEP $name $st $((t1-t0))s $detail $SUFFIX"
  [ "$st" = FAILED ] && return 1
  return 0
}

# ---------------------------------------------------------------- steps
step_build() {
  local B=$BUILD
  cmake -S "$SRC" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DNEOSPICE_BUILD_SWEEP_STRESS=ON > cmake.log 2>&1 || { echo "cmake configure failed (cmake.log)"; return 1; }
  cmake --build "$B" --target bench_comprehensive neospice_study_repro -j "$JOBS" > build.log 2>&1 || { echo "build failed (build.log)"; return 1; }
  if [ ! -x "$VENV/bin/python" ]; then
    "$PY" -m venv "$VENV" && "$VENV/bin/pip" install -q numpy nanobind scikit-build-core > pip-deps.log 2>&1 || { echo "venv/deps failed (pip-deps.log)"; return 1; }
  fi
  ( cd "$SRC" && CMAKE_BUILD_PARALLEL_LEVEL=$JOBS "$VENV/bin/pip" install -q --no-build-isolation --no-deps --force-reinstall . ) > pip-neospice.log 2>&1 \
    || { echo "python extension build failed (pip-neospice.log)"; return 1; }
  shasum -a 256 "$B/tests/bench_comprehensive" "$B/neospice_study_repro" > binaries.sha256
  echo "built $SHORT: bench_comprehensive, neospice_study_repro, python extension"
}

benchmark() {    # $1 = sparse|klu
  local solver=$1 args=(--measure --samples 30 --warmup 3)
  [ "$DRY" = 1 ] && args=(--measure --samples 1 --warmup 0 --case dc_divider)
  "$PY" "$SRC/tools/run_paired_benchmark.py" --repo "$SRC" --build "$BUILD" --spinit "$SPINIT" \
      --reference-solver "$solver" "${args[@]}" --output "$PWD/run" > runner.log 2>&1
  local rc=$?
  echo "$rc" > runner.exit
  [ -f run/manifest.json ] || { echo "runner produced no manifest (exit $rc)"; return 1; }
  "$PY" - "$rc" <<'PYEOF'
import json, sys
rc = int(sys.argv[1]); m = json.load(open("run/manifest.json"))
ok = m.get("complete") and m.get("evidence_valid")
s = json.load(open("run/summary.json")) if ok else {"cases": []}
bad = [c["id"] for c in s["cases"] if not c.get("accepted")]
print(f"exit={rc} complete={m.get('complete')} valid={m.get('evidence_valid')} workloads={len(s['cases'])} "
      f"rejected={len(bad)}{' ' + ','.join(bad) if bad else ''}")
sys.exit(0 if ok and rc == 0 else 3 if ok and rc == 1 else 1)
PYEOF
}
step_benchmark_sparse() { benchmark sparse; }
step_benchmark_klu() { benchmark klu; }

step_adjoint() {
  local reps=31 orders=1,5,20,50,100,201
  [ "$DRY" = 1 ] && { reps=3; orders=1,5; }
  OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 "$VENV/bin/python" "$SRC/docs/evidence/ieee-access/scripts/adjoint_scaling.py" results.json $reps $orders > run.log 2>&1 \
    || { echo "adjoint_scaling.py failed (run.log)"; return 1; }
  echo "reps=$reps orders=$orders rows=$(grep -c '^{"order"' run.log)"
}

step_incremental() {
  local reps=21; [ "$DRY" = 1 ] && reps=3
  OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 "$VENV/bin/python" "$SRC/docs/evidence/ieee-access/scripts/incremental_resolve.py" results.json $reps > run.log 2>&1 \
    || { echo "incremental_resolve.py failed (run.log)"; return 1; }
  echo "reps=$reps rows=$(grep -c '^{"case"' run.log)"
}

step_reproducibility() {
  local n=1000 B=$BUILD/neospice_study_repro bad=0 out="" name
  [ "$DRY" = 1 ] && n=20
  cd "$SRC/tests/stress/repro" || return 1
  # Same four commands as docs/evidence/ieee-access/2026-11-03-study-reproducibility/README.md.
  local -a cmds=("lt1001_op.cir rf 10000 100 $n standalone" "ths_ac.cir rf 1000 10 $n standalone"
                 "rc_tran.cir rval 1000 10 $n standalone" "rc_agauss.cir - 0 0 $n")
  for c in "${cmds[@]}"; do
    name=${c%%.cir*}
    # shellcheck disable=SC2086
    /usr/bin/time -l "$B" $c > "$ROOT/reproducibility/$name.log" 2> "$ROOT/reproducibility/$name.stderr"
    local rc=$?
    local last; last=$(tail -n 1 "$ROOT/reproducibility/$name.log")
    local ok; ok=$("$PY" -c 'import json,sys; j=json.loads(sys.argv[1]); print(int(j["failed_samples"]==0 and j["bit_identical_batches"]==j["batches"]))' "$last" 2>/dev/null || echo 0)
    [ "$rc" = 0 ] && [ "$ok" = 1 ] || bad=$((bad+1))
    out="$out $name:rc$rc,identical=$ok"
  done
  echo "samples=$n$out"
  [ $bad -eq 0 ]
}

# ---------------------------------------------------------------- main
overall=0
say "DRIVER start label=$LABEL sha=$SHORT dry=$DRY $(date -u +%FT%TZ)"
run_step build step_build || overall=1
if [ $overall -eq 0 ]; then
  run_step benchmark-sparse step_benchmark_sparse || overall=1
  run_step benchmark-klu step_benchmark_klu || overall=1
  run_step adjoint step_adjoint || overall=1
  run_step incremental step_incremental || overall=1
  run_step reproducibility step_reproducibility || overall=1
fi
say "DRIVER end overall=$overall"
echo $overall > "$ROOT/driver.exit"
exit $overall
