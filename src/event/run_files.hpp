// The file context of one run, through which file-backed code models
// (d_source, d_state) find their data files (plan D9).
//
// ngspice 47 keeps it in process globals: Infile_Path, the directory of the
// deck given on the command line (main.c:1431-1434) or to the
// `source` command (frontend/inp.c:1994), returned by cm_get_path
// (xspice/cm/cm.c:710-713); and the environment variable NGSPICE_INPUT_DIR,
// read by fopen_with_path (xspice/icm/dlmain.c:487-552) and d_source
// (icm/digital/d_source/cfunc.mod:952-963). neospice keeps both in a RunFiles
// owned by the run's event kernel (EventKernel::files) and reached by models
// through CallContext::files().
#pragma once

#include <optional>
#include <string>

namespace neospice::event {

struct RunFiles {
    // Infile_Path: ngdirname of the deck path as given to the CLI or to
    // Simulator::load; for text input, the directory the caller names (U4),
    // else unset (ngspice's API text path sets none).
    std::optional<std::string> infile_path;
    // NGSPICE_INPUT_DIR as the environment held it when the run was built;
    // unset when the variable is not set. An empty value is kept: the users
    // treat it as unset, as ngspice 47 does (`y && *y`).
    std::optional<std::string> input_dir;

    // The file context of a run: `infile_path` as given, `input_dir` read
    // from the environment now, once.
    static RunFiles capture(std::optional<std::string> infile_path);
};

// ngdirname (misc/util.c:241-258, the non-Windows form): the part of `name`
// before its last '/', "/" when that slash is the first character, and "."
// when `name` has no slash.
std::string ngdirname(const std::string& name);

}  // namespace neospice::event
