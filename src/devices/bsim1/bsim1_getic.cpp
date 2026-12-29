/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Hong J. Park, Thomas L. Quarles
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim1/bsim1_def.hpp"
#include "devices/bsim1/bsim1_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim1 {

using namespace Shim;

int
B1getic(B1Model *inModel, Shim::Ckt *ckt)
{

    B1Model *model = inModel;
    B1Instance *here;
    /*
     * grab initial conditions out of rhs array.   User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = B1nextModel(model)) {
        for(here = B1instances(model); here ; here = B1nextInstance(here)) {
        
            if(!here->B1icVBSGiven) {
                here->B1icVBS = 
                        *(ckt->CKTrhs + here->B1bNode) - 
                        *(ckt->CKTrhs + here->B1sNode);
            }
            if(!here->B1icVDSGiven) {
                here->B1icVDS = 
                        *(ckt->CKTrhs + here->B1dNode) - 
                        *(ckt->CKTrhs + here->B1sNode);
            }
            if(!here->B1icVGSGiven) {
                here->B1icVGS = 
                        *(ckt->CKTrhs + here->B1gNode) - 
                        *(ckt->CKTrhs + here->B1sNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::bsim1
