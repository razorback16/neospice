/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1989 Takayasu Sakurai
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/mos6/mos6_def.hpp"
#include "devices/mos6/mos6_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::mos6 {

using namespace Shim;

int
MOS6getic(MOS6Model *inModel, Shim::Ckt *ckt)
{
    MOS6Model *model = inModel;
    MOS6Instance *here;
    /*
     * grab initial conditions out of rhs array.   User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = MOS6nextModel(model)) {
        for(here = MOS6instances(model); here ; here = MOS6nextInstance(here)) {
        
            if(!here->MOS6icVBSGiven) {
                here->MOS6icVBS = 
                        *(ckt->CKTrhs + here->MOS6bNode) - 
                        *(ckt->CKTrhs + here->MOS6sNode);
            }
            if(!here->MOS6icVDSGiven) {
                here->MOS6icVDS = 
                        *(ckt->CKTrhs + here->MOS6dNode) - 
                        *(ckt->CKTrhs + here->MOS6sNode);
            }
            if(!here->MOS6icVGSGiven) {
                here->MOS6icVGS = 
                        *(ckt->CKTrhs + here->MOS6gNode) - 
                        *(ckt->CKTrhs + here->MOS6sNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::mos6
