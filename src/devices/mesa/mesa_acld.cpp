/**********
Copyright 1993: T. Ytterdal, K. Lee, M. Shur and T. A. Fjeldly. All rights reserved.
Author: Trond Ytterdal
**********/

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/mesa/mesa_def.hpp"
#include "devices/mesa/mesa_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::mesa {

using namespace Shim;

int
MESAacLoad(MESAModel *inModel, Shim::Ckt *ckt)
{
auto &mat = *ckt->acmat;
    MESAModel *model = inModel;
    MESAInstance *here;
    double gm;
    double gds;
    double ggspp;
    double ggdpp;
    double ggs;
    double xgs;
    double ggd;
    double xgd;
    double f;
    double lambda;
    double vds;
    double delidgch;
    double delidvds;

    double m;

    for( ; model != NULL; model = MESAnextModel(model)) {
        for( here = MESAinstances(model); here != NULL; 
             here = MESAnextInstance(here)) {

            f      = ckt->CKTomega/2/M_PI;
            if(here->MESAdelf == 0)
              lambda = here->MESAtLambda;
            else
              lambda = here->MESAtLambda+0.5*(here->MESAtLambdahf-here->MESAtLambda)*
                       (1+tanh((f-here->MESAfl)/here->MESAdelf));
            vds= *(ckt->CKTstate0 + here->MESAvgs) -
                 *(ckt->CKTstate0 + here->MESAvgd);
            delidgch = here->MESAdelidgch0*(1+lambda*vds);
            delidvds = here->MESAdelidvds0*(1+2*lambda*vds) -
                       here->MESAdelidvds1;
            gm       = (delidgch*here->MESAgm0+here->MESAgm1)*here->MESAgm2;
            gds      = delidvds+here->MESAgds0;

            ggspp=*(ckt->CKTstate0 + here->MESAggspp);
            ggdpp=*(ckt->CKTstate0 + here->MESAggdpp);
            ggs= *(ckt->CKTstate0 + here->MESAggs) ;
            xgs= *(ckt->CKTstate0 + here->MESAqgs) * ckt->CKTomega ;
            ggd= *(ckt->CKTstate0 + here->MESAggd) ;
            xgd= *(ckt->CKTstate0 + here->MESAqgd) * ckt->CKTomega ;
            
            m = here->MESAm;

            mat.add(here->MESAdrainDrainPtr, m * (here->MESAdrainConduct));
            mat.add(here->MESAsourceSourcePtr, m * (here->MESAsourceConduct));
            mat.add(here->MESAgateGatePtr, m * (here->MESAgateConduct));
            mat.add(here->MESAsourcePrmPrmSourcePrmPrmPtr, m * (here->MESAtGi+ggspp));
            mat.add(here->MESAdrainPrmPrmDrainPrmPrmPtr, m * (here->MESAtGf+ggdpp));
            mat.add(here->MESAdrainDrainPrimePtr, -(m * (here->MESAdrainConduct)));
            mat.add(here->MESAdrainPrimeDrainPtr, -(m * (here->MESAdrainConduct)));
            mat.add(here->MESAsourceSourcePrimePtr, -(m * (here->MESAsourceConduct)));
            mat.add(here->MESAsourcePrimeSourcePtr, -(m * (here->MESAsourceConduct)));
            mat.add(here->MESAgateGatePrimePtr, -(m * (here->MESAgateConduct)));
            mat.add(here->MESAgatePrimeGatePtr, -(m * (here->MESAgateConduct)));
            mat.add(here->MESAgatePrimeDrainPrimePtr, m * (-ggd));
            mat.add(here->MESAgatePrimeSourcePrimePtr, m * (-ggs));
            mat.add(here->MESAdrainPrimeGatePrimePtr, m * (gm-ggd));
            mat.add(here->MESAdrainPrimeSourcePrimePtr, m * (-gds-gm));
            mat.add(here->MESAsourcePrimeGatePrimePtr, m * (-ggs-gm));
            mat.add(here->MESAsourcePrimeDrainPrimePtr, m * (-gds));
            mat.add(here->MESAgatePrimeGatePrimePtr, m * (ggd+ggs+here->MESAgateConduct+ggspp+ggdpp));
            mat.add(here->MESAdrainPrimeDrainPrimePtr, m * (gds+ggd+here->MESAdrainConduct+here->MESAtGf));
            mat.add(here->MESAsourcePrimeSourcePrimePtr, m * (gds+gm+ggs+here->MESAsourceConduct+here->MESAtGi));
            mat.add(here->MESAsourcePrimeSourcePrmPrmPtr, -(m * (here->MESAtGi)));
            mat.add(here->MESAsourcePrmPrmSourcePrimePtr, -(m * (here->MESAtGi)));
            mat.add(here->MESAgatePrimeSourcePrmPrmPtr, -(m * (ggspp)));
            mat.add(here->MESAsourcePrmPrmGatePrimePtr, -(m * (ggspp)));
            mat.add(here->MESAdrainPrimeDrainPrmPrmPtr, -(m * (here->MESAtGf)));
            mat.add(here->MESAdrainPrmPrmDrainPrimePtr, -(m * (here->MESAtGf)));
            mat.add(here->MESAgatePrimeDrainPrmPrmPtr, -(m * (ggdpp)));
            mat.add(here->MESAdrainPrmPrmGatePrimePtr, -(m * (ggdpp)));
            mat.add_imag(here->MESAsourcePrmPrmSourcePrmPrmPtr, m * (xgs));
            mat.add_imag(here->MESAdrainPrmPrmDrainPrmPrmPtr, m * (xgd));
            mat.add_imag(here->MESAgatePrimeGatePrimePtr, m * (xgd+xgs));
            mat.add_imag(here->MESAgatePrimeDrainPrmPrmPtr, -(m * (xgd)));
            mat.add_imag(here->MESAdrainPrmPrmGatePrimePtr, -(m * (xgd)));
            mat.add_imag(here->MESAgatePrimeSourcePrmPrmPtr, -(m * (xgs)));
            mat.add_imag(here->MESAsourcePrmPrmGatePrimePtr, -(m * (xgs)));
        }
    }
    return 0;
}

} // namespace neospice::mesa
