#include "event/cm_file.hpp"

#include "event/kernel.hpp"
#include "event/model.hpp"

#include <string>

namespace neospice::event {

// fopen_with_path (xspice/icm/dlmain.c:487-552). The "Unable to build ...
// path" branches (dlmain.c:498-503, 523-530) report a dstring allocation
// failure, which std::string reports by throwing; they have no counterpart.
std::FILE* fopen_with_path(const RunFiles& files, const char* path, const char* mode) {
    std::FILE* fp;

    // (path[0] != '/') && (path[1] != ':'), dlmain.c:491. An empty path is
    // not absolute; its path[1] is not read.
    if (path[0] != '/' && (path[0] == '\0' || path[1] != ':')) {
        if (files.infile_path) {  // x = cm_get_path(), dlmain.c:493-494
            // "%s/%s" of cm_get_path() and path (dlmain.c:497-503).
            std::string ds = *files.infile_path + "/" + path;
            if ((fp = std::fopen(ds.c_str(), mode)) == nullptr) {  // dlmain.c:507
                // NGSPICE_INPUT_DIR, set and not "" (dlmain.c:508-509).
                if (files.input_dir && !files.input_dir->empty()) {
                    ds = *files.input_dir;
                    // A slash only when the variable does not end with one
                    // (dlmain.c:515-521).
                    if (!ds.empty() && ds.back() != '/') ds += '/';
                    ds += path;
                    if ((fp = std::fopen(ds.c_str(), mode)) != nullptr) return fp;  // dlmain.c:533-537
                }
            } else {
                return fp;  // dlmain.c:542-545
            }
        }
    }

    // If not opened yet, try opening exactly as given (dlmain.c:549-551).
    fp = std::fopen(path, mode);
    return fp;
}

// ------------------------------------------------ CallContext (model.hpp)

const RunFiles& CallContext::files() const { return kernel_.files(); }

// cm_get_path (xspice/cm/cm.c:710-713): return Infile_Path.
const char* CallContext::get_path() const {
    const RunFiles& f = kernel_.files();
    return f.infile_path ? f.infile_path->c_str() : nullptr;
}

std::FILE* CallContext::fopen_with_path(const char* path, const char* mode) const {
    return event::fopen_with_path(kernel_.files(), path, mode);
}

// cm_cexit (xspice/cm/cmutil.c:528-531): controlled_exit(exitcode).
void CallContext::cm_cexit(int code) {
    throw RunTerminated{code, kernel_.diagnostics()};
}

}  // namespace neospice::event
