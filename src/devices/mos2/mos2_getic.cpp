/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Thomas L. Quarles
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/mos2/mos2_def.hpp"
#include "devices/mos2/mos2_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::mos2 {

using namespace Shim;

int
MOS2getic(MOS2Model *inModel, Shim::Ckt *ckt)
{
    MOS2Model *model = inModel;
    MOS2Instance *here;
    /*
     * grab initial conditions out of rhs array.   User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = MOS2nextModel(model)) {
        for(here = MOS2instances(model); here ; here = MOS2nextInstance(here)) {

            if(!here->MOS2icVBSGiven) {
                here->MOS2icVBS = 
                        *(ckt->CKTrhs + here->MOS2bNode) - 
                        *(ckt->CKTrhs + here->MOS2sNode);
            }
            if(!here->MOS2icVDSGiven) {
                here->MOS2icVDS = 
                        *(ckt->CKTrhs + here->MOS2dNode) - 
                        *(ckt->CKTrhs + here->MOS2sNode);
            }
            if(!here->MOS2icVGSGiven) {
                here->MOS2icVGS = 
                        *(ckt->CKTrhs + here->MOS2gNode) - 
                        *(ckt->CKTrhs + here->MOS2sNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::mos2
