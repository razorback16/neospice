#include "event/run_files.hpp"

#include <cstdlib>

namespace neospice::event {

RunFiles RunFiles::capture(std::optional<std::string> infile_path) {
    RunFiles files;
    files.infile_path = std::move(infile_path);
    // getenv("NGSPICE_INPUT_DIR") (dlmain.c:507, d_source/cfunc.mod:954),
    // read once for the run instead of at every open.
    if (const char* y = std::getenv("NGSPICE_INPUT_DIR")) files.input_dir = std::string(y);
    return files;
}

// misc/util.c:241-258
std::string ngdirname(const std::string& name) {
    const std::size_t slash = name.rfind('/');  // end = strrchr(name, '/')
    if (slash == std::string::npos) return ".";  // ret = copy(".")
    std::size_t end = slash;
    if (end == 0) ++end;                          // if (end && end == name) end++
    return name.substr(0, end);                   // copy_substring(name, end)
}

}  // namespace neospice::event
