/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 S. Hwang
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/mes/mes_def.hpp"
#include "devices/mes/mes_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::mes {

using namespace Shim;

int
MESgetic(MESModel *inModel, Shim::Ckt *ckt)
{
    MESModel *model = inModel;
    MESInstance *here;
    /*
     * grab initial conditions out of rhs array.   User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = MESnextModel(model)) {
        for(here = MESinstances(model); here ; here = MESnextInstance(here)) {

            if(!here->MESicVDSGiven) {
                here->MESicVDS = 
                        *(ckt->CKTrhs + here->MESdrainNode) - 
                        *(ckt->CKTrhs + here->MESsourceNode);
            }
            if(!here->MESicVGSGiven) {
                here->MESicVGS = 
                        *(ckt->CKTrhs + here->MESgateNode) - 
                        *(ckt->CKTrhs + here->MESsourceNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::mes
