/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Hong J. Park, Thomas L. Quarles
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim2/bsim2_def.hpp"
#include "devices/bsim2/bsim2_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim2 {

using namespace Shim;

/* ARGSUSED */
int
B2param(int param, Shim::IfValue *value, B2Instance *inst, Shim::IfValue *select)
{
    B2Instance *here = (B2Instance*)inst;

    NG_IGNORE(select);

    switch (param) {
        case BSIM2_W:
            here->B2w = value->rValue;
            here->B2wGiven = TRUE;
            break;
        case BSIM2_L:
            here->B2l = value->rValue;
            here->B2lGiven = TRUE;
            break;
        case BSIM2_M:
            here->B2m = value->rValue;
            here->B2mGiven = TRUE;
            break;
        case BSIM2_AS:
            here->B2sourceArea = value->rValue;
            here->B2sourceAreaGiven = TRUE;
            break;
        case BSIM2_AD:
            here->B2drainArea = value->rValue;
            here->B2drainAreaGiven = TRUE;
            break;
        case BSIM2_PS:
            here->B2sourcePerimeter = value->rValue;
            here->B2sourcePerimeterGiven = TRUE;
            break;
        case BSIM2_PD:
            here->B2drainPerimeter = value->rValue;
            here->B2drainPerimeterGiven = TRUE;
            break;
        case BSIM2_NRS:
            here->B2sourceSquares = value->rValue;
            here->B2sourceSquaresGiven = TRUE;
            break;
        case BSIM2_NRD:
            here->B2drainSquares = value->rValue;
            here->B2drainSquaresGiven = TRUE;
            break;
        case BSIM2_OFF:
            here->B2off = value->iValue;
            break;
        case BSIM2_IC_VBS:
            here->B2icVBS = value->rValue;
            here->B2icVBSGiven = TRUE;
            break;
        case BSIM2_IC_VDS:
            here->B2icVDS = value->rValue;
            here->B2icVDSGiven = TRUE;
            break;
        case BSIM2_IC_VGS:
            here->B2icVGS = value->rValue;
            here->B2icVGSGiven = TRUE;
            break;
        case BSIM2_IC:
            /* FALLTHROUGH added to suppress GCC warning due to
             * -Wimplicit-fallthrough flag */
            switch(value->v.numValue){
                case 3:
                    here->B2icVBS = *(value->v.vec.rVec+2);
                    here->B2icVBSGiven = TRUE;
                    /* FALLTHROUGH */
                case 2:
                    here->B2icVGS = *(value->v.vec.rVec+1);
                    here->B2icVGSGiven = TRUE;
                    /* FALLTHROUGH */
                case 1:
                    here->B2icVDS = *(value->v.vec.rVec);
                    here->B2icVDSGiven = TRUE;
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




} // namespace neospice::bsim2
