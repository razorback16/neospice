#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 0 ]]; then
    echo "This script builds the required ngspice 47 reference; no version argument is accepted." >&2
    exit 1
fi
NGSPICE_VERSION="47"
NGSPICE_TAG="ngspice-${NGSPICE_VERSION}"
PREFIX="${PWD}/third_party/libngspice"
JOBS="$(sysctl -n hw.ncpu)"

echo "==> Building libngspice ${NGSPICE_VERSION} into ${PREFIX}"

# Ensure build dependencies are available
brew install bison autoconf automake libtool 2>/dev/null || true

# Unlink Homebrew's libngspice if present — we build our own
if brew ls --versions libngspice &>/dev/null; then
    echo "==> Unlinking Homebrew libngspice to avoid conflicts"
    brew unlink libngspice 2>/dev/null || true
fi

# Clone source
WORKDIR="$(mktemp -d)"
trap 'rm -rf "${WORKDIR}"' EXIT

echo "==> Cloning ${NGSPICE_TAG}..."
git clone --depth 1 --branch "${NGSPICE_TAG}" \
    https://git.code.sf.net/p/ngspice/ngspice "${WORKDIR}/ngspice"

cd "${WORKDIR}/ngspice"

echo "==> Running autoreconf..."
autoreconf -fi

# Homebrew bison is keg-only; put it on PATH for configure AND make
export PATH="$(brew --prefix)/opt/bison/bin:$PATH"

echo "==> Configuring (--with-ngshared --enable-xspice --enable-cider)..."
# Use C11 consistently across supported macOS compilers. -ffp-contract=off
# stops Apple clang fusing a*b+c into FMA on arm64, so the reference rounds
# as the source is written (see docs/ngspice47-reference.md).
CXXFLAGS="-O2 -g -ffp-contract=off ${CXXFLAGS:-}" \
CFLAGS="-std=gnu11 -ffp-contract=off ${CFLAGS:-}" \
./configure \
    --with-ngshared \
    --enable-cider \
    --enable-xspice \
    --disable-openmp \
    --prefix="${PREFIX}"

echo "==> Building (${JOBS} jobs)..."
make -j"${JOBS}"

echo "==> Installing to ${PREFIX}..."
make install

# Use @rpath so the dylib works regardless of repo location
echo "==> Fixing install name to @rpath..."
install_name_tool -id "@rpath/libngspice.0.dylib" "${PREFIX}/lib/libngspice.0.dylib"

echo ""
echo "==> Done. libngspice ${NGSPICE_VERSION} installed to ${PREFIX}"
echo ""
echo "To use it, reconfigure with:"
echo "  rm -f build/CMakeCache.txt"
echo "  cmake -B build -DCMAKE_BUILD_TYPE=Release"
