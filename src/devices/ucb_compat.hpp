// UCB compatibility macros shared by all translated device models.
// This header deduplicates the #ifndef/#define blocks that the migration
// script used to inline into every _load.cpp, _setup.cpp, _temp.cpp, etc.

#pragma once

#include <cmath>
#include "devices/frontend_scale.hpp"

// --- Physical constants ---------------------------------------------------

#ifndef CONSTvt0
#define CONSTvt0 (1.38064852e-23*300.15/1.6021766208e-19)
#endif
#ifndef CONSTroot2
#define CONSTroot2 1.4142135623730950488
#endif
#ifndef CONSTCtoK
#define CONSTCtoK 273.15
#endif
#ifndef CHARGE
#define CHARGE 1.6021766208e-19
#endif

// --- Math wrappers --------------------------------------------------------

#ifndef isfinite
#define isfinite(x) std::isfinite(x)
#endif
#ifndef isnan
#define isnan(x) std::isnan(x)
#endif
#ifndef FABS
#define FABS(x) std::fabs(x)
#endif
#ifndef ABS
#define ABS(x) std::fabs(x)
#endif
#ifndef MAX
#define MAX(a, b) (((a) > (b)) ? (a) : (b))
#endif
#ifndef MIN
#define MIN(a, b) (((a) < (b)) ? (a) : (b))
#endif

// --- Memory / utility -----------------------------------------------------

#ifndef TMALLOC
#define TMALLOC(type, num) (new type[num]())
#endif
#ifndef NG_IGNORE
#define NG_IGNORE(x) (void)(x)
#endif

// --- Frontend stubs -------------------------------------------------------

// ngspice 47 reads front-end variables with cp_getvar. The deck's .options
// words are such variables (inp.c inp_dodeck fills ft_curckt->ci_vars before
// the devices are parsed), and "scale" is the one the device parameter and
// setup code read. Every other variable name reads as unset. The type
// argument is not evaluated: the only value read is a CP_REAL "scale".
#ifndef cp_getvar
#define cp_getvar(name, type, ptr, ...) ::neospice::frontend_vars::cp_getvar_scale((name), (ptr))
#endif
#ifndef CP_REAL
#define CP_REAL 0
#endif

// --- Convergence test -----------------------------------------------------

// ngspice 47 include/ngspice/macros.h defines NEWCONV for every device. A
// load's "#ifndef NEWCONV" current check is then compiled out; NIconvTest
// calls the device's DEVconvTest (*cvtest.c) instead, once the node voltages
// have converged.
#ifndef NEWCONV
#define NEWCONV
#endif

// --- Array sizing ---------------------------------------------------------

#ifndef NUMELEMS
#define NUMELEMS(ARRAY) (sizeof(ARRAY)/sizeof(*(ARRAY)))
#endif

// --- Parameter-table builders (Group A — present in all devices) ----------

#ifndef IOP
#define IOP(a,b,c,d) {a, b, (Shim::IF_SET|Shim::IF_ASK|c), d}
#endif
#ifndef IOPU
#define IOPU(a,b,c,d) {a, b, (Shim::IF_SET|Shim::IF_ASK|c), d}
#endif
#ifndef IP
#define IP(a,b,c,d) {a, b, (Shim::IF_SET|c), d}
#endif
#ifndef OP
#define OP(a,b,c,d) {a, b, (Shim::IF_ASK|c), d}
#endif
#ifndef OPU
#define OPU(a,b,c,d) {a, b, (Shim::IF_ASK|c), d}
#endif

// --- Parameter-table builders (Group B — extra macros for some devices) ---

#ifndef IOPA
#define IOPA(a,b,c,d) {a, b, (Shim::IF_SET|Shim::IF_ASK|c), d}
#endif
#ifndef IOPR
#define IOPR(a,b,c,d) {a, b, (Shim::IF_SET|Shim::IF_ASK|Shim::IF_REDUNDANT|c), d}
#endif
#ifndef IOPAU
#define IOPAU(a,b,c,d) {a, b, (Shim::IF_SET|Shim::IF_ASK|c), d}
#endif
#ifndef IPR
#define IPR(a,b,c,d) {a, b, (Shim::IF_SET|Shim::IF_REDUNDANT|c), d}
#endif
#ifndef OPR
#define OPR(a,b,c,d) {a, b, (Shim::IF_ASK|Shim::IF_REDUNDANT|c), d}
#endif
