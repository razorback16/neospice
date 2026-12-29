/**********
License              : 3-clause BSD
Spice3 Implementation: 2019-2020 Dietmar Warning, Markus Müller, Mario Krattenmacher
Model Author         : (Copyright 1993-2024) Michael Schroter
**********/

/*
 * This routine sets instance parameters for
 * HICUMs in the circuit.
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/hicum2/hicum2_def.hpp"
#include "devices/hicum2/hicum2_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::hicum2 {

using namespace Shim;

/* ARGSUSED */
int
HICUMparam(int param, Shim::IfValue *value, HICUMInstance *instPtr, Shim::IfValue *select)
{
    HICUMInstance *here = (HICUMInstance*)instPtr;

    NG_IGNORE(select);

    switch(param) {
        case HICUM_AREA:
            here->HICUMarea = value->rValue;
            here->HICUMareaGiven = TRUE;
            break;
        case HICUM_OFF:
            here->HICUMoff = (value->iValue != 0);
            break;
        case HICUM_TEMP:
            here->HICUMtemp = value->rValue+CONSTCtoK;
            here->HICUMtempGiven = TRUE;
            break;
        case HICUM_DTEMP:
            here->HICUMdtemp = value->rValue;
            here->HICUMdtempGiven = TRUE;
            break;
        case HICUM_M:
            here->HICUMm = value->rValue;
            here->HICUMmGiven = TRUE;
            break;
        case HICUM_IC :
            switch(value->v.numValue) {
                case 3:
                    here->HICUMicVCS = *(value->v.vec.rVec+2);
                    here->HICUMicVCSGiven = TRUE;
                    /* fallthrough */
                case 2:
                    here->HICUMicVCE = *(value->v.vec.rVec+1);
                    here->HICUMicVCEGiven = TRUE;
                    /* fallthrough */
                case 1:
                    here->HICUMicVBE = *(value->v.vec.rVec);
                    here->HICUMicVBEGiven = TRUE;
                    break;
                default:
                    return Shim::E_BADPARM;
            }
            break;
        default:
            return Shim::E_BADPARM;
    }
    return 0;
}

} // namespace neospice::hicum2
