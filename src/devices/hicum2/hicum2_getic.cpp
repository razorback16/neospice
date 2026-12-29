/**********
License              : 3-clause BSD
Spice3 Implementation: 2019-2020 Dietmar Warning, Markus Müller, Mario Krattenmacher
Model Author         : (Copyright 1993-2024) Michael Schroter
**********/

/*
 * This routine gets the device initial conditions for the HICUMs
 * from the RHS vector
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/hicum2/hicum2_def.hpp"
#include "devices/hicum2/hicum2_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::hicum2 {

using namespace Shim;

int
HICUMgetic(HICUMModel *inModel, Shim::Ckt *ckt)
{

    HICUMModel *model = inModel;
    HICUMInstance *here;
    /*
     * grab initial conditions out of rhs array.  User specified, so use
     * external nodes to get values
     */

    for( ; model ; model = HICUMnextModel(model)) {
        for(here = HICUMinstances(model); here ; here = HICUMnextInstance(here)) {

            if(!here->HICUMicVBEGiven) {
                here->HICUMicVBE =
                        *(ckt->CKTrhs + here->HICUMbaseNode) -
                        *(ckt->CKTrhs + here->HICUMemitNode);
            }
            if(!here->HICUMicVCEGiven) {
                here->HICUMicVCE =
                        *(ckt->CKTrhs + here->HICUMcollNode) -
                        *(ckt->CKTrhs + here->HICUMemitNode);
            }
            if(!here->HICUMicVCSGiven) {
                here->HICUMicVCS =
                        *(ckt->CKTrhs + here->HICUMcollNode) -
                        *(ckt->CKTrhs + here->HICUMsubsNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::hicum2
