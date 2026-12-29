/**********
Copyright 1999 Regents of the University of California.  All rights reserved.
Author: 1998 Samuel Fung, Dennis Sinitsky and Stephen Tang
File: b3soiddgetic.c          98/5/01
Modified by Paolo Nenzi 2002
**********/

/*
 * Revision 2.1  99/9/27 Pin Su
 * BSIMDD2.1 release
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim3soidd/bsim3soidd_def.hpp"
#include "devices/bsim3soidd/bsim3soidd_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim3soidd {

using namespace Shim;

int
B3SOIDDgetic(B3SOIDDModel *inModel, Shim::Ckt *ckt)
{
B3SOIDDModel *model = inModel;
B3SOIDDInstance *here;

    for (; model ; model = B3SOIDDnextModel(model))
    {    for (here = B3SOIDDinstances(model); here; here = B3SOIDDnextInstance(here))
	 {
	      if(!here->B3SOIDDicVBSGiven)
	      {  here->B3SOIDDicVBS = *(ckt->CKTrhs + here->B3SOIDDbNode)
				  - *(ckt->CKTrhs + here->B3SOIDDsNode);
              }
              if (!here->B3SOIDDicVDSGiven)
	      {   here->B3SOIDDicVDS = *(ckt->CKTrhs + here->B3SOIDDdNode)
				   - *(ckt->CKTrhs + here->B3SOIDDsNode);
              }
              if (!here->B3SOIDDicVGSGiven)
	      {   here->B3SOIDDicVGS = *(ckt->CKTrhs + here->B3SOIDDgNode)
				   - *(ckt->CKTrhs + here->B3SOIDDsNode);
              }
              if (!here->B3SOIDDicVESGiven)
	      {   here->B3SOIDDicVES = *(ckt->CKTrhs + here->B3SOIDDeNode)
				   - *(ckt->CKTrhs + here->B3SOIDDsNode);
              }
              if (!here->B3SOIDDicVPSGiven)
	      {   here->B3SOIDDicVPS = *(ckt->CKTrhs + here->B3SOIDDpNode)
				   - *(ckt->CKTrhs + here->B3SOIDDsNode);
              }
         }
    }
    return 0;
}



} // namespace neospice::bsim3soidd
