/**********
Imported from MacSpice3f4 - Antony Wilson
Modified: Paolo Nenzi
**********/

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/hfet2/hfet2_def.hpp"
#include "devices/hfet2/hfet2_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::hfet2 {

using namespace Shim;

int HFET2getic(HFET2Model *inModel, Shim::Ckt *ckt)
{

  HFET2Model *model = inModel;
  HFET2Instance *here;

  for( ; model ; model = HFET2nextModel(model)) {
    for(here = HFET2instances(model); here ; here = HFET2nextInstance(here)) {

      if(!here->HFET2icVDSGiven) {
        here->HFET2icVDS = *(ckt->CKTrhs + here->HFET2drainNode) - 
                           *(ckt->CKTrhs + here->HFET2sourceNode);
      }
      if(!here->HFET2icVGSGiven) {
        here->HFET2icVGS = *(ckt->CKTrhs + here->HFET2gateNode) - 
                           *(ckt->CKTrhs + here->HFET2sourceNode);
      }
    }
  }
  return 0;
  
}

} // namespace neospice::hfet2
