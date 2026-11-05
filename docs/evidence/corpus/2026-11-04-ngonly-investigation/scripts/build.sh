#!/bin/bash
# Build a neospice source tree (Release, -j6) against the pinned ngspice 47.
# Usage: build.sh SRC_DIR BUILD_DIR TESTS(ON|OFF) [TARGET] ; log goes to BUILD_DIR.log
SRC=$1
BUILD=$2
TESTS=${3:-ON}
TARGET=$4
R=/home/subhagato/Codes/neospice/third_party/ngspice47-reference
export PKG_CONFIG_PATH=$R/shared/lib/pkgconfig
export LD_LIBRARY_PATH=$R/shared/lib
export PATH=$R/cli/bin:$PATH
export SPICE_SCRIPTS=$R/shared/share/ngspice/scripts
exec > "$BUILD.log" 2>&1
set -e
nice cmake -S "$SRC" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DNEOSPICE_BUILD_TESTS=$TESTS \
  -DNEOSPICE_RFF70N06_LIBRARY=/home/subhagato/Codes/neospice/third_party/KiCad-Spice-Library/Models/uncategorized/spice_complete/harprmos.lib
if [ -n "$TARGET" ]; then
  nice cmake --build "$BUILD" -j6 --target "$TARGET"
else
  nice cmake --build "$BUILD" -j6
fi
echo BUILD_OK
