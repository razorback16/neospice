/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Thomas L. Quarles
Modified: Alan Gillespie
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/mos9/mos9_def.hpp"
#include "devices/mos9/mos9_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::mos9 {

using namespace Shim;

int
MOS9getic(MOS9Model *inModel, Shim::Ckt *ckt)
{
    MOS9Model *model = inModel;
    MOS9Instance *here;
    /*
     * grab initial conditions out of rhs array.   User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = MOS9nextModel(model)) {
        for(here = MOS9instances(model); here ; here = MOS9nextInstance(here)) {

            if(!here->MOS9icVBSGiven) {
                here->MOS9icVBS = 
                        *(ckt->CKTrhs + here->MOS9bNode) - 
                        *(ckt->CKTrhs + here->MOS9sNode);
            }
            if(!here->MOS9icVDSGiven) {
                here->MOS9icVDS = 
                        *(ckt->CKTrhs + here->MOS9dNode) - 
                        *(ckt->CKTrhs + here->MOS9sNode);
            }
            if(!here->MOS9icVGSGiven) {
                here->MOS9icVGS = 
                        *(ckt->CKTrhs + here->MOS9gNode) - 
                        *(ckt->CKTrhs + here->MOS9sNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::mos9
