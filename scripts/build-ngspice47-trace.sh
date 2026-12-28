#!/usr/bin/env bash
# Instrumented ngspice 47 CLI: the pinned 47 archive plus
# scripts/ngspice47-evt-trace.patch, built with the reference configure flags
# and CFLAGS. With NGSPICE_EVT_TRACE=<file> set it writes the event trace
# (JSON lines) to <file>; unset, it behaves as the unpatched reference CLI.
# Needed to refresh trace goldens and by the trace tool tests, which CI runs.
#
# Usage: bash scripts/build-ngspice47-trace.sh [PREFIX] [ARCHIVE]
#   PREFIX   default: <repo>/third_party/ngspice47-trace
#   ARCHIVE  default: $NGSPICE47_ROOT/ngspice-47.tar.gz
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "${script_dir}/.." && pwd)"
trace_root="${1:-${repo_root}/third_party/ngspice47-trace}"
archive_input="${2:-${NGSPICE47_ROOT:?set NGSPICE47_ROOT or pass ARCHIVE}/ngspice-47.tar.gz}"
patch_file="${script_dir}/ngspice47-evt-trace.patch"
jobs="${NEOSPICE_REFERENCE_JOBS:-4}"

mkdir -p "${trace_root}"
trace_root="$(cd "${trace_root}" && pwd)"
for directory in source build-cli cli; do
    if [[ -e "${trace_root}/${directory}" ]]; then
        echo "Refusing to overwrite ${trace_root}/${directory}" >&2
        exit 1
    fi
done

archive="${trace_root}/ngspice-47.tar.gz"
cp "${archive_input}" "${archive}"
python3 - "${archive}" <<'PY'
import hashlib, pathlib, sys
expected = '894e649651f1838a14095e5a5439e7d3aa63e87ede14d283173fda4fcdef675f'
actual = hashlib.sha256(pathlib.Path(sys.argv[1]).read_bytes()).hexdigest()
if actual != expected:
    raise SystemExit(f'ngspice 47 archive checksum mismatch: {actual}')
PY

mkdir "${trace_root}/source"
tar -xzf "${archive}" --strip-components=1 -C "${trace_root}/source"
patch --directory="${trace_root}/source" --strip=1 --forward \
    --no-backup-if-mismatch --input="${patch_file}"
sha256sum "${patch_file}" | awk '{print $1}' > "${trace_root}/patch.sha256"

mkdir "${trace_root}/build-cli"
(
    cd "${trace_root}/build-cli"
    "${trace_root}/source/configure" \
        --prefix="${trace_root}/cli" \
        --without-x --with-readline=no --disable-debug \
        CFLAGS='-O2 -g -ffp-contract=off'
    make -j"${jobs}"
    make install
) > "${trace_root}/build-cli.log" 2>&1

"${trace_root}/cli/bin/ngspice" --version > "${trace_root}/version.txt"
echo "ngspice 47 trace CLI: ${trace_root}/cli/bin/ngspice"
echo "patch sha256: $(cat "${trace_root}/patch.sha256")"
