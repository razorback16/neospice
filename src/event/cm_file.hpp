// The code-model library's file and exit services (plan D9):
// fopen_with_path (xspice/icm/dlmain.c:487-552) over a run's RunFiles, and
// the bodies of CallContext::files, get_path (cm_get_path),
// fopen_with_path and cm_cexit (event/model.hpp).
#pragma once

#include "event/run_files.hpp"

#include <cstdio>

namespace neospice::event {

// fopen_with_path (dlmain.c:487-552). A path that is not absolute
// (path[0] != '/' and path[1] != ':') is tried, when `files.infile_path` is
// set, as "<infile_path>/<path>" and then, only inside that branch, as
// "<input_dir>[/]<path>" when NGSPICE_INPUT_DIR is set and not empty. Last,
// and for an absolute path first, `path` is opened as given, relative to the
// process working directory. Returns nullptr when every attempt fails.
std::FILE* fopen_with_path(const RunFiles& files, const char* path, const char* mode);

}  // namespace neospice::event
