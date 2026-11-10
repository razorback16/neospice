/**********
Based on jfetacld.c
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Thomas L. Quarles

Modified to add PS model and new parameter definitions ( Anthony E. Parker )
   Copyright 1994  Macquarie University, Sydney Australia.
   10 Feb 1994:  New call to PSacload() with matrix loading
**********/

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/jfet2/jfet2_def.hpp"
#include "devices/jfet2/jfet2_shim.hpp"
#include "devices/jfet2/jfet2_psmodel.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::jfet2 {

using namespace Shim;

int
JFET2acLoad(JFET2Model *inModel, Shim::Ckt *ckt)
{
auto &mat = *ckt->acmat;
    JFET2Model *model = inModel;
    JFET2Instance *here;
    double gdpr;
    double gspr;
    double gm;
    double gds;
    double ggs;
    double xgs;
    double ggd;
    double xgd;
    double xgm, xgds, vgd, vgs, cd;

    double m; 

    for( ; model != NULL; model = JFET2nextModel(model)) {
        
        for( here = JFET2instances(model); here != NULL; 
                here = JFET2nextInstance(here)) {

            gdpr=model->JFET2drainConduct * here->JFET2area;
            gspr=model->JFET2sourceConduct * here->JFET2area;
            gm= *(ckt->CKTstate0 + here->JFET2gm) ;
            gds= *(ckt->CKTstate0 + here->JFET2gds) ;
            ggs= *(ckt->CKTstate0 + here->JFET2ggs) ;
            xgs= *(ckt->CKTstate0 + here->JFET2qgs) * ckt->CKTomega ;
            ggd= *(ckt->CKTstate0 + here->JFET2ggd) ;
            xgd= *(ckt->CKTstate0 + here->JFET2qgd) * ckt->CKTomega ;

            vgs = *(ckt->CKTstate0 + here->JFET2vgs);
            vgd = *(ckt->CKTstate0 + here->JFET2vgd);
            cd = *(ckt->CKTstate0 + here->JFET2cd);
            PSacload(ckt,model, here, vgs, vgd, cd, ckt->CKTomega,
                                      &gm, &xgm, &gds, &xgds);
            xgds += *(ckt->CKTstate0 + here->JFET2qds) * ckt->CKTomega ;

            m = here->JFET2m;

            mat.add_imag(here->JFET2drainPrimeDrainPrimePtr, m * (xgds));
            mat.add_imag(here->JFET2sourcePrimeSourcePrimePtr, m * (xgds+xgm));
            mat.add_imag(here->JFET2drainPrimeGatePtr, m *      (xgm));
            mat.add_imag(here->JFET2drainPrimeSourcePrimePtr, -(m * (xgds+xgm)));
            mat.add_imag(here->JFET2sourcePrimeGatePtr, -(m *      (xgm)));
            mat.add_imag(here->JFET2sourcePrimeDrainPrimePtr, -(m * (xgds)));

            mat.add(here->JFET2drainDrainPtr, m * (gdpr));
            mat.add(here->JFET2gateGatePtr, m * (ggd+ggs));
            mat.add_imag(here->JFET2gateGatePtr, m * (xgd+xgs));
            mat.add(here->JFET2sourceSourcePtr, m * (gspr));
            mat.add(here->JFET2drainPrimeDrainPrimePtr, m * (gdpr+gds+ggd));
            mat.add_imag(here->JFET2drainPrimeDrainPrimePtr, m * (xgd));
            mat.add(here->JFET2sourcePrimeSourcePrimePtr, m * (gspr+gds+gm+ggs));
            mat.add_imag(here->JFET2sourcePrimeSourcePrimePtr, m * (xgs));
            mat.add(here->JFET2drainDrainPrimePtr, -(m * (gdpr)));
            mat.add(here->JFET2gateDrainPrimePtr, -(m * (ggd)));
            mat.add_imag(here->JFET2gateDrainPrimePtr, -(m * (xgd)));
            mat.add(here->JFET2gateSourcePrimePtr, -(m * (ggs)));
            mat.add_imag(here->JFET2gateSourcePrimePtr, -(m * (xgs)));
            mat.add(here->JFET2sourceSourcePrimePtr, -(m * (gspr)));
            mat.add(here->JFET2drainPrimeDrainPtr, -(m * (gdpr)));
            mat.add(here->JFET2drainPrimeGatePtr, m * (-ggd+gm));
            mat.add_imag(here->JFET2drainPrimeGatePtr, -(m * (xgd)));
            mat.add(here->JFET2drainPrimeSourcePrimePtr, m * (-gds-gm));
            mat.add(here->JFET2sourcePrimeGatePtr, m * (-ggs-gm));
            mat.add_imag(here->JFET2sourcePrimeGatePtr, -(m * (xgs)));
            mat.add(here->JFET2sourcePrimeSourcePtr, -(m * (gspr)));
            mat.add(here->JFET2sourcePrimeDrainPrimePtr, -(m * (gds)));

        }
    }
    return 0;
}

} // namespace neospice::jfet2
