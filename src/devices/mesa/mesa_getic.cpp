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

int
MESAgetic(MESAModel *inModel, Shim::Ckt *ckt)
{
    MESAModel *model = inModel;
    MESAInstance *here;
    /*
     * grab initial conditions out of rhs array.   User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = MESAnextModel(model)) {
        for(here = MESAinstances(model); here ; here = MESAnextInstance(here)) {

            if(!here->MESAicVDSGiven) {
                here->MESAicVDS = 
                        *(ckt->CKTrhs + here->MESAdrainNode) - 
                        *(ckt->CKTrhs + here->MESAsourceNode);
            }
            if(!here->MESAicVGSGiven) {
                here->MESAicVGS = 
                        *(ckt->CKTrhs + here->MESAgateNode) - 
                        *(ckt->CKTrhs + here->MESAsourceNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::mesa
