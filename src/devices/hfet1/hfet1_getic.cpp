/**********
Imported from MacSpice3f4 - Antony Wilson
Modified: Paolo Nenzi
**********/

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/hfet1/hfet1_def.hpp"
#include "devices/hfet1/hfet1_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::hfet1 {

using namespace Shim;

int
HFETAgetic(HFETAModel *inModel, Shim::Ckt *ckt)
{
    HFETAModel *model = inModel;
    HFETAInstance *here;
    /*
     * grab initial conditions out of rhs array.   User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = HFETAnextModel(model)) {
        for(here = HFETAinstances(model); here ; here = HFETAnextInstance(here)) {

            if(!here->HFETAicVDSGiven) {
                here->HFETAicVDS = 
                        *(ckt->CKTrhs + here->HFETAdrainNode) - 
                        *(ckt->CKTrhs + here->HFETAsourceNode);
            }
            if(!here->HFETAicVGSGiven) {
                here->HFETAicVGS = 
                        *(ckt->CKTrhs + here->HFETAgateNode) - 
                        *(ckt->CKTrhs + here->HFETAsourceNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::hfet1
