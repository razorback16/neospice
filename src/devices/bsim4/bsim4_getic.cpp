/* ******************************************************************************
   *  BSIM4 4.8.3 released on 05/19/2025                                        *
   *  BSIM4 Model Equations                                                     *
   ******************************************************************************

   ******************************************************************************
   *  Copyright (c) 2025 University of California                               *
   *                                                                            *
   *  Project Directors: Prof. Sayeef Salahuddin and Prof. Chenming Hu          *
   *  Developers list: https://www.bsim.berkeley.edu/models/bsim4/auth_bsim4/   * 
   ******************************************************************************/

/*
Licensed under Educational Community License, Version 2.0 (the "License"); you may
not use this file except in compliance with the License. You may obtain a copy of the license at
http://opensource.org/licenses/ECL-2.0
Unless required by applicable law or agreed to in writing, software distributed under the License is distributed on an "AS IS" BASIS, WITHOUT 
WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. See the License for the specific language governing permissions and limitations
under the License.

BSIM4 model is supported by the members of Silicon Integration Initiative's Compact Model Coalition. A link to the most recent version of this
standard can be found at: http://www.si2.org/cmc 
*/

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim4/bsim4_def.hpp"
#include "devices/bsim4/bsim4_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim4 {

using namespace Shim;

int
BSIM4getic(
BSIM4Model *inModel,
Shim::Ckt *ckt)
{
BSIM4Model *model = inModel;
BSIM4Instance *here;

    for (; model ; model = BSIM4nextModel(model)) 
    {    for (here = BSIM4instances(model); here; here = BSIM4nextInstance(here))
        {
            if (!here->BSIM4icVDSGiven)
            {   here->BSIM4icVDS = *(ckt->CKTrhs + here->BSIM4dNode)
                     - *(ckt->CKTrhs + here->BSIM4sNode);
            }
            if (!here->BSIM4icVGSGiven)
            {   here->BSIM4icVGS = *(ckt->CKTrhs + here->BSIM4gNodeExt)
                     - *(ckt->CKTrhs + here->BSIM4sNode);
            }
            if(!here->BSIM4icVBSGiven)
            {   here->BSIM4icVBS = *(ckt->CKTrhs + here->BSIM4bNode)
                                - *(ckt->CKTrhs + here->BSIM4sNode);
            }
        }
    }
    return 0;
}

} // namespace neospice::bsim4
