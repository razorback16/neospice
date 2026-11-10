/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Thomas L. Quarles
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/dio/dio_def.hpp"
#include "devices/dio/dio_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::dio {

using namespace Shim;

int
DIOgetic(DIOModel *inModel, Shim::Ckt *ckt)
{
    DIOModel *model = inModel;
    DIOInstance *here;
    /*
     * grab initial conditions out of rhs array.   User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = DIOnextModel(model)) {
        for(here = DIOinstances(model); here ; here = DIOnextInstance(here)) {

            if(!here->DIOinitCondGiven) {
                here->DIOinitCond = 
                        *(ckt->CKTrhs + here->DIOposNode) - 
                        *(ckt->CKTrhs + here->DIOnegNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::dio
