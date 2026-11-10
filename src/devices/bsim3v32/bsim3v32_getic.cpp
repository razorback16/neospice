/**** BSIM3v3.2.4, Released by Xuemei Xi 12/14/2001 ****/

/**********
 * Copyright 2001 Regents of the University of California. All rights reserved.
 * File: b3getic.c of BSIM3v3.2.4
 * Author: 1995 Min-Chie Jeng and Mansun Chan.
 * Author: 1997-1999 Weidong Liu.
 * Author: 2001  Xuemei Xi
 **********/

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim3v32/bsim3v32_def.hpp"
#include "devices/bsim3v32/bsim3v32_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim3v32 {

using namespace Shim;

int
BSIM3v32getic (BSIM3v32Model *inModel, Shim::Ckt *ckt)
{
BSIM3v32Model *model = inModel;
BSIM3v32Instance *here;

    for (; model ; model = BSIM3v32nextModel(model))
    {    for (here = BSIM3v32instances(model); here; here = BSIM3v32nextInstance(here))
         {
              if (!here->BSIM3v32icVBSGiven)
              {  here->BSIM3v32icVBS = *(ckt->CKTrhs + here->BSIM3v32bNode)
                                  - *(ckt->CKTrhs + here->BSIM3v32sNode);
              }
              if (!here->BSIM3v32icVDSGiven)
              {   here->BSIM3v32icVDS = *(ckt->CKTrhs + here->BSIM3v32dNode)
                                   - *(ckt->CKTrhs + here->BSIM3v32sNode);
              }
              if (!here->BSIM3v32icVGSGiven)
              {   here->BSIM3v32icVGS = *(ckt->CKTrhs + here->BSIM3v32gNode)
                                   - *(ckt->CKTrhs + here->BSIM3v32sNode);
              }
         }
    }
    return 0;
}



} // namespace neospice::bsim3v32
