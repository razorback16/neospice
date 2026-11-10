/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Thomas L. Quarles
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/vdmos/vdmos_def.hpp"
#include "devices/vdmos/vdmos_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::vdmos {

using namespace Shim;

int
VDMOSgetic(VDMOSModel *inModel, Shim::Ckt *ckt)
{
    VDMOSModel *model = inModel;
    VDMOSInstance *here;
    /*
     * grab initial conditions out of rhs array.   User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = VDMOSnextModel(model)) {
        for(here = VDMOSinstances(model); here ; here = VDMOSnextInstance(here)) {
        
            if(!here->VDMOSicVDSGiven) {
                here->VDMOSicVDS = 
                        *(ckt->CKTrhs + here->VDMOSdNode) - 
                        *(ckt->CKTrhs + here->VDMOSsNode);
            }
            if(!here->VDMOSicVGSGiven) {
                here->VDMOSicVGS = 
                        *(ckt->CKTrhs + here->VDMOSgNode) - 
                        *(ckt->CKTrhs + here->VDMOSsNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::vdmos
