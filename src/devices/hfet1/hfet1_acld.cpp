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

#include "devices/hfet1/hfet1_macros.hpp"
int
HFETAacLoad(HFETAModel *inModel, Shim::Ckt *ckt)
{
auto &mat = *ckt->acmat;
    HFETAModel *model = inModel;
    HFETAInstance *here;
    double gm;
    double gds;
    double xds;
    double ggs;
    double xgs;
    double ggd;
    double xgd;
    double ggspp;
    double ggdpp;
    double f;

    double m;

    for( ; model != NULL; model = HFETAnextModel(model)) 
    {
        for( here = HFETAinstances(model); here != NULL; 
             here = HFETAnextInstance(here)) {

            gm  = *(ckt->CKTstate0 + here->HFETAgm);
            gds = *(ckt->CKTstate0 + here->HFETAgds);
            xds = CDS*ckt->CKTomega;
            ggs = *(ckt->CKTstate0 + here->HFETAggs);
            xgs = *(ckt->CKTstate0 + here->HFETAqgs) * ckt->CKTomega;
            ggd = *(ckt->CKTstate0 + here->HFETAggd);
            xgd = *(ckt->CKTstate0 + here->HFETAqgd) * ckt->CKTomega;
            ggspp = *(ckt->CKTstate0 + here->HFETAggspp);
            ggdpp = *(ckt->CKTstate0 + here->HFETAggdpp);
            if(model->HFETAkappaGiven && here->HFETAdelf != 0.0) {
              f     = ckt->CKTomega/2/M_PI;
              gds   = gds*(1+0.5*model->HFETAkappa*(1+tanh((f-here->HFETAfgds)/here->HFETAdelf)));
            }  

            m = here->HFETAm;

            mat.add(here->HFETAdrainDrainPtr, m * (model->HFETAdrainConduct));
            mat.add(here->HFETAsourceSourcePtr, m * (model->HFETAsourceConduct));
            mat.add(here->HFETAgatePrimeGatePrimePtr, m * (ggd+ggs+ggspp+ggdpp+model->HFETAgateConduct));
            mat.add(here->HFETAdrainPrimeDrainPrimePtr, m * (gds+ggd+model->HFETAdrainConduct+model->HFETAgf));
            mat.add(here->HFETAsourcePrimeSourcePrimePtr, m * (gds+gm+ggs+model->HFETAsourceConduct+model->HFETAgi));
            mat.add(here->HFETAsourcePrmPrmSourcePrmPrmPtr, m * (model->HFETAgi+ggspp));
            mat.add(here->HFETAdrainPrmPrmDrainPrmPrmPtr, m * (model->HFETAgf+ggdpp));
            mat.add(here->HFETAdrainDrainPrimePtr, -(m * (model->HFETAdrainConduct)));
            mat.add(here->HFETAdrainPrimeDrainPtr, -(m * (model->HFETAdrainConduct)));
            mat.add(here->HFETAsourceSourcePrimePtr, -(m * (model->HFETAsourceConduct)));
            mat.add(here->HFETAsourcePrimeSourcePtr, -(m * (model->HFETAsourceConduct)));
            mat.add(here->HFETAgatePrimeDrainPrimePtr, -(m * (ggd)));
            mat.add(here->HFETAdrainPrimeGatePrimePtr, m * (gm-ggd));
            mat.add(here->HFETAgatePrimeSourcePrimePtr, -(m * (ggs)));
            mat.add(here->HFETAsourcePrimeGatePrimePtr, m * (-ggs-gm));
            mat.add(here->HFETAdrainPrimeSourcePrimePtr, m * (-gds-gm));
            mat.add(here->HFETAsourcePrimeDrainPrimePtr, -(m * (gds)));
            mat.add(here->HFETAsourcePrimeSourcePrmPrmPtr, -(m * (model->HFETAgi)));            
            mat.add(here->HFETAsourcePrmPrmSourcePrimePtr, -(m * (model->HFETAgi)));
            mat.add(here->HFETAgatePrimeSourcePrmPrmPtr, -(m * (ggspp)));
            mat.add(here->HFETAsourcePrmPrmGatePrimePtr, -(m * (ggspp)));
            mat.add(here->HFETAdrainPrimeDrainPrmPrmPtr, -(m * (model->HFETAgf)));
            mat.add(here->HFETAdrainPrmPrmDrainPrimePtr, -(m * (model->HFETAgf)));
            mat.add(here->HFETAgatePrimeDrainPrmPrmPtr, -(m * (ggdpp)));
            mat.add(here->HFETAdrainPrmPrmGatePrimePtr, -(m * (ggdpp)));
            mat.add(here->HFETAgateGatePtr, m * (model->HFETAgateConduct));
            mat.add(here->HFETAgateGatePrimePtr, -(m * (model->HFETAgateConduct)));
            mat.add(here->HFETAgatePrimeGatePtr, -(m * (model->HFETAgateConduct)));
            mat.add_imag(here->HFETAgatePrimeGatePrimePtr, m * (xgd+xgs));                                       
            mat.add_imag(here->HFETAdrainPrmPrmDrainPrmPrmPtr, m * (xgd));
            mat.add_imag(here->HFETAsourcePrmPrmSourcePrmPrmPtr, m * (xgs));
            mat.add_imag(here->HFETAgatePrimeDrainPrmPrmPtr, -(m * (xgd)));
            mat.add_imag(here->HFETAgatePrimeSourcePrmPrmPtr, -(m * (xgs)));
            mat.add_imag(here->HFETAdrainPrmPrmGatePrimePtr, -(m * (xgd)));
            mat.add_imag(here->HFETAsourcePrmPrmGatePrimePtr, -(m * (xgs)));
            mat.add_imag(here->HFETAdrainPrimeDrainPrimePtr, m * (xds));
            mat.add_imag(here->HFETAsourcePrimeSourcePrimePtr, m * (xds));
            mat.add_imag(here->HFETAdrainPrimeSourcePrimePtr, -(m * (xds)));
            mat.add_imag(here->HFETAsourcePrimeDrainPrimePtr, -(m * (xds)));
        }
    }
    return 0;
}

} // namespace neospice::hfet1
