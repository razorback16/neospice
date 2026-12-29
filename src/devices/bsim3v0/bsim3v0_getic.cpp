/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1995 Min-Chie Jeng and Mansun Chan.
File: b3v0getic.c
**********/

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim3v0/bsim3v0_def.hpp"
#include "devices/bsim3v0/bsim3v0_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim3v0 {

using namespace Shim;

int
BSIM3v0getic(BSIM3v0Model *inModel, Shim::Ckt *ckt)
{
BSIM3v0Model *model = inModel;
BSIM3v0Instance *here;

    for (; model ; model = BSIM3v0nextModel(model)) 
    {    for (here = BSIM3v0instances(model); here; here = BSIM3v0nextInstance(here))
	 {
	      if(!here->BSIM3v0icVBSGiven) 
	      {  here->BSIM3v0icVBS = *(ckt->CKTrhs + here->BSIM3v0bNode) 
				  - *(ckt->CKTrhs + here->BSIM3v0sNode);
              }
              if (!here->BSIM3v0icVDSGiven) 
	      {   here->BSIM3v0icVDS = *(ckt->CKTrhs + here->BSIM3v0dNode) 
				   - *(ckt->CKTrhs + here->BSIM3v0sNode);
              }
              if (!here->BSIM3v0icVGSGiven) 
	      {   here->BSIM3v0icVGS = *(ckt->CKTrhs + here->BSIM3v0gNode) 
				   - *(ckt->CKTrhs + here->BSIM3v0sNode);
              }
         }
    }
    return 0;
}



} // namespace neospice::bsim3v0
