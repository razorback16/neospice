/**********
Copyright 1993: T. Ytterdal, K. Lee, M. Shur and T. A. Fjeldly. All rights reserved.
Author: Trond Ytterdal
**********/

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/mesa/mesa_def.hpp"
#include "devices/mesa/mesa_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::mesa {

using namespace Shim;

/* ARGSUSED */
int
MESAparam(int param, Shim::IfValue *value, MESAInstance *inst, Shim::IfValue *select)
{
    MESAInstance *here = (MESAInstance*)inst;

    NG_IGNORE(select);

    switch (param) {
        case MESA_LENGTH:
            here->MESAlength = value->rValue;
            here->MESAlengthGiven = TRUE;
            break;
        case MESA_WIDTH:
            here->MESAwidth = value->rValue;
            here->MESAwidthGiven = TRUE;
            break;
        case MESA_M:
            here->MESAm = value->rValue;
            here->MESAmGiven = TRUE;
            break;

        case MESA_IC_VDS:
            here->MESAicVDS = value->rValue;
            here->MESAicVDSGiven = TRUE;
            break;
        case MESA_IC_VGS:
            here->MESAicVGS = value->rValue;
            here->MESAicVGSGiven = TRUE;
            break;
        case MESA_OFF:
            here->MESAoff = value->iValue;
            break;
        case MESA_IC:
            /* FALLTHROUGH added to suppress GCC warning due to
             * -Wimplicit-fallthrough flag */
            switch (value->v.numValue) {
                case 2:
                    here->MESAicVGS = *(value->v.vec.rVec+1);
                    here->MESAicVGSGiven = TRUE;
                    /* FALLTHROUGH */
                case 1:
                    here->MESAicVDS = *(value->v.vec.rVec);
                    here->MESAicVDSGiven = TRUE;
                    break;
                default:
                    return Shim::E_BADPARM;
            }
            break;
        case MESA_TD:
            here->MESAtd = value->rValue+CONSTCtoK;
            here->MESAtdGiven = TRUE;
            break;
        case MESA_TS:
            here->MESAts = value->rValue+CONSTCtoK;
            here->MESAtsGiven = TRUE;
            break;
        case MESA_DTEMP:
            here->MESAdtemp = value->rValue;
            here->MESAdtempGiven = TRUE;
            break;
        default:
            return Shim::E_BADPARM;
    }
    return 0;
}

} // namespace neospice::mesa
