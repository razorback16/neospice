/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Thomas L. Quarles
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/mos3/mos3_def.hpp"
#include "devices/mos3/mos3_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::mos3 {

using namespace Shim;

int
MOS3getic(MOS3Model *inModel, Shim::Ckt *ckt)
{
    MOS3Model *model = inModel;
    MOS3Instance *here;
    /*
     * grab initial conditions out of rhs array.   User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = MOS3nextModel(model)) {
        for(here = MOS3instances(model); here ; here = MOS3nextInstance(here)) {
        
            if(!here->MOS3icVBSGiven) {
                here->MOS3icVBS = 
                        *(ckt->CKTrhs + here->MOS3bNode) - 
                        *(ckt->CKTrhs + here->MOS3sNode);
            }
            if(!here->MOS3icVDSGiven) {
                here->MOS3icVDS = 
                        *(ckt->CKTrhs + here->MOS3dNode) - 
                        *(ckt->CKTrhs + here->MOS3sNode);
            }
            if(!here->MOS3icVGSGiven) {
                here->MOS3icVGS = 
                        *(ckt->CKTrhs + here->MOS3gNode) - 
                        *(ckt->CKTrhs + here->MOS3sNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::mos3
