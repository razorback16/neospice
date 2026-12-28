/**** BSIM4.5.0 Released by Xuemei (Jane) Xi 07/29/2005 ****/

/**********
 * Copyright 2005 Regents of the University of California. All rights reserved.
 * File: b4getic.c of BSIM4.5.0.
 * Author: 2000 Weidong Liu
 * Authors: 2001- Xuemei Xi, Mohan Dunga, Ali Niknejad, Chenming Hu.
 * Project Director: Prof. Chenming Hu.
 **********/

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim4v5/bsim4v5_def.hpp"
#include "devices/bsim4v5/bsim4v5_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim4v5 {

using namespace Shim;

int
BSIM4v5getic(
BSIM4v5Model *inModel,
Shim::Ckt *ckt)
{
BSIM4v5Model *model = inModel;
BSIM4v5Instance *here;

    for (; model ; model = BSIM4v5nextModel(model)) 
    {    for (here = BSIM4v5instances(model); here; here = BSIM4v5nextInstance(here))
	      {
	           if (!here->BSIM4v5icVDSGiven) 
	      {   here->BSIM4v5icVDS = *(ckt->CKTrhs + here->BSIM4v5dNode) 
				   - *(ckt->CKTrhs + here->BSIM4v5sNode);
              }
              if (!here->BSIM4v5icVGSGiven) 
	      {   here->BSIM4v5icVGS = *(ckt->CKTrhs + here->BSIM4v5gNodeExt) 
				   - *(ckt->CKTrhs + here->BSIM4v5sNode);
              }
              if(!here->BSIM4v5icVBSGiven)
              {  here->BSIM4v5icVBS = *(ckt->CKTrhs + here->BSIM4v5bNode)
                                  - *(ckt->CKTrhs + here->BSIM4v5sNode);
              }
         }
    }
    return 0;
}

} // namespace neospice::bsim4v5
