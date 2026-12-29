/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1998 Samuel Fung, Dennis Sinitsky and Stephen Tang
File: b3soipdgetic.c          98/5/01
Modified by Paolo Nenzi 2002
**********/

/*
 * Revision 2.2.3  02/3/5  Pin Su 
 * BSIMPD2.2.3 release
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim3soipd/bsim3soipd_def.hpp"
#include "devices/bsim3soipd/bsim3soipd_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim3soipd {

using namespace Shim;

int
B3SOIPDgetic(B3SOIPDModel *inModel, Shim::Ckt *ckt)
{
B3SOIPDModel *model = inModel;
B3SOIPDInstance *here;

    for (; model ; model = B3SOIPDnextModel(model)) 
    {    for (here = B3SOIPDinstances(model); here; here = B3SOIPDnextInstance(here))
	 {
	      if(!here->B3SOIPDicVBSGiven) 
	      {  here->B3SOIPDicVBS = *(ckt->CKTrhs + here->B3SOIPDbNode) 
				  - *(ckt->CKTrhs + here->B3SOIPDsNode);
              }
              if (!here->B3SOIPDicVDSGiven) 
	      {   here->B3SOIPDicVDS = *(ckt->CKTrhs + here->B3SOIPDdNode) 
				   - *(ckt->CKTrhs + here->B3SOIPDsNode);
              }
              if (!here->B3SOIPDicVGSGiven) 
	      {   here->B3SOIPDicVGS = *(ckt->CKTrhs + here->B3SOIPDgNode) 
				   - *(ckt->CKTrhs + here->B3SOIPDsNode);
              }
              if (!here->B3SOIPDicVESGiven) 
	      {   here->B3SOIPDicVES = *(ckt->CKTrhs + here->B3SOIPDeNode) 
				   - *(ckt->CKTrhs + here->B3SOIPDsNode);
              }
              if (!here->B3SOIPDicVPSGiven) 
	      {   here->B3SOIPDicVPS = *(ckt->CKTrhs + here->B3SOIPDpNode) 
				   - *(ckt->CKTrhs + here->B3SOIPDsNode);
              }
         }
    }
    return 0;
}



} // namespace neospice::bsim3soipd
