/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Thomas L. Quarles
Modified: 2000 AlansFixes
VDMOS: 2018 Holger Vogt, 2020 Dietmar Warning
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/vdmos/vdmos_def.hpp"
#include "devices/vdmos/vdmos_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::vdmos {

using namespace Shim;

int
VDMOSacLoad(VDMOSModel *inModel, Shim::Ckt *ckt)
{
auto &mat = *ckt->acmat;
    VDMOSModel *model = inModel;
    VDMOSInstance *here;
    int xnrm;
    int xrev;
    double xgs, xcgT;
    double xgd, xcdT;
    double capgs, cgT;
    double capgd, cdT;
    double cTt, gTtt, gTtg, gTtdp, gTtsp;
    double GmT;
    double xcsT, xcTt;

    int selfheat;

    for( ; model != NULL; model = VDMOSnextModel(model)) {
        for(here = VDMOSinstances(model); here!= NULL;
                here = VDMOSnextInstance(here)) {

            selfheat = (here->VDMOSthermal) && (model->VDMOSrthjcGiven);
            if (here->VDMOSmode < 0) {
                xnrm=0;
                xrev=1;
            } else {
                xnrm=1;
                xrev=0;
            }

            if (here->VDMOSmode >= 0) {
                GmT = model->VDMOStype * here->VDMOSgmT;
                cgT  = model->VDMOStype * here->VDMOScgT;
                cdT  = model->VDMOStype * here->VDMOScdT;
                // Everything is computed for m parallel instances... so scale cthj accordingly
                cTt = here->VDMOSm * model->VDMOScthj;
                gTtg  = here->VDMOSgtempg;
                gTtdp = here->VDMOSgtempd;
                gTtt  = here->VDMOSgtempT;
                gTtsp = - (gTtg + gTtdp);
            } else {
                GmT = -model->VDMOStype * here->VDMOSgmT;
                cgT  = -model->VDMOStype * here->VDMOScgT;
                cdT  = -model->VDMOStype * here->VDMOScdT;
                // Everything is computed for m parallel instances... so scale cthj accordingly
                cTt = - here->VDMOSm * model->VDMOScthj;
                gTtg  = -here->VDMOSgtempg;
                gTtdp = -here->VDMOSgtempd;
                gTtt  = -here->VDMOSgtempT;
                gTtsp = gTtg + gTtdp;
            }

            /*
             *     VDMOS cap model parameters
             */
            capgs = ( *(ckt->CKTstate0+here->VDMOScapgs)+ 
                      *(ckt->CKTstate0+here->VDMOScapgs));
            capgd = ( *(ckt->CKTstate0+here->VDMOScapgd)+ 
                      *(ckt->CKTstate0+here->VDMOScapgd));
            xgs = capgs * ckt->CKTomega;
            xgd = capgd * ckt->CKTomega;

            xcgT = cgT * ckt->CKTomega;
            xcdT = cdT * ckt->CKTomega;
            xcsT = -(cgT + cdT) * ckt->CKTomega;
            xcTt = cTt * ckt->CKTomega;

            /* body diode */
            double gspr, geq, xceq;
            gspr = here->VDIOtConductance;
            geq = *(ckt->CKTstate0 + here->VDIOconduct);
            xceq= *(ckt->CKTstate0 + here->VDIOcapCurrent) * ckt->CKTomega;

            /*
             *    load matrix
             */
            mat.add_imag(here->VDMOSGPgpPtr, xgd+xgs);
            mat.add_imag(here->VDMOSDPdpPtr, xgd);
            mat.add_imag(here->VDMOSSPspPtr, xgs);
            mat.add_imag(here->VDMOSGPdpPtr, -(xgd));
            mat.add_imag(here->VDMOSGPspPtr, -(xgs));
            mat.add_imag(here->VDMOSDPgpPtr, -(xgd));
            mat.add_imag(here->VDMOSSPgpPtr, -(xgs));

            mat.add(here->VDMOSDdPtr, here->VDMOSdrainConductance + here->VDMOSdsConductance);
            mat.add(here->VDMOSSsPtr, here->VDMOSsourceConductance + here->VDMOSdsConductance);
            mat.add(here->VDMOSDPdpPtr, here->VDMOSdrainConductance+
                    here->VDMOSgds+xrev*(here->VDMOSgm));
            mat.add(here->VDMOSSPspPtr, here->VDMOSsourceConductance+
                    here->VDMOSgds+xnrm*(here->VDMOSgm));
            mat.add(here->VDMOSDdpPtr, -(here->VDMOSdrainConductance));
            mat.add(here->VDMOSSspPtr, -(here->VDMOSsourceConductance));
            mat.add(here->VDMOSDPdPtr, -(here->VDMOSdrainConductance));
            mat.add(here->VDMOSDPgpPtr, (xnrm-xrev)*here->VDMOSgm);
            mat.add(here->VDMOSDPspPtr, -(here->VDMOSgds+xnrm*(here->VDMOSgm)));
            mat.add(here->VDMOSSPgpPtr, -((xnrm-xrev)*here->VDMOSgm));
            mat.add(here->VDMOSSPsPtr, -(here->VDMOSsourceConductance));
            mat.add(here->VDMOSSPdpPtr, -(here->VDMOSgds+xrev*(here->VDMOSgm)));
            mat.add(here->VDMOSDsPtr, (-here->VDMOSdsConductance));
            mat.add(here->VDMOSSdPtr, (-here->VDMOSdsConductance));
            /* gate resistor */
            mat.add(here->VDMOSGgPtr, (here->VDMOSgateConductance));
            mat.add(here->VDMOSGPgpPtr, (here->VDMOSgateConductance));
            mat.add(here->VDMOSGgpPtr, -(here->VDMOSgateConductance));
            mat.add(here->VDMOSGPgPtr, -(here->VDMOSgateConductance));
            /* body diode */
            mat.add(here->VDMOSSsPtr, gspr);
            mat.add(here->VDMOSDdPtr, geq);
            mat.add_imag(here->VDMOSDdPtr, xceq);
            mat.add(here->VDIORPrpPtr, geq+gspr);
            mat.add_imag(here->VDIORPrpPtr, xceq);
            mat.add(here->VDIOSrpPtr, -(gspr));
            mat.add(here->VDIODrpPtr, -(geq));
            mat.add_imag(here->VDIODrpPtr, -(xceq));
            mat.add(here->VDIORPsPtr, -(gspr));
            mat.add(here->VDIORPdPtr, -(geq));
            mat.add_imag(here->VDIORPdPtr, -(xceq));
            if (selfheat)
            {
                // Everything is computed for m parallel instances... so scale gthjc and gthja accordingly
                double gthjc = here->VDMOSm / model->VDMOSrthjc;
                double gthca = here->VDMOSm / model->VDMOSrthca;
               mat.add(here->VDMOSDPtempPtr, GmT);
               mat.add(here->VDMOSSPtempPtr, -GmT);
               mat.add(here->VDMOSTemptempPtr, gTtt + gthjc);
               mat.add(here->VDMOSTempgpPtr, gTtg);
               mat.add(here->VDMOSTempdpPtr, gTtdp);
               mat.add(here->VDMOSTempspPtr, gTtsp);
               mat.add(here->VDMOSTemptcasePtr, -gthjc);
               mat.add(here->VDMOSTcasetempPtr, -gthjc);
               mat.add(here->VDMOSTcasetcasePtr, gthjc + gthca);
               mat.add(here->VDMOSTptpPtr, gthca);
               mat.add(here->VDMOSTptcasePtr, -gthca);
               mat.add(here->VDMOSTcasetpPtr, -gthca);
               mat.add(here->VDMOSDevTtpPtr, 1.0);
               mat.add(here->VDMOSTpdevTPtr, 1.0);

               mat.add_imag(here->VDMOSTemptempPtr, xcTt);
               mat.add_imag(here->VDMOSDPtempPtr, xcdT);
               mat.add_imag(here->VDMOSSPtempPtr, xcsT);
               mat.add_imag(here->VDMOSGPtempPtr, xcgT);
            }
            if ((here->VDIOqpNode > 0) && (model->VDIOsoftRevRecParam!=0) && (here->VDIOtTransitTime!=0)) {
                /* QP subcircuit */
                double gdres= *(ckt->CKTstate0 + here->VDIOresConduct);
                double fac = here->VDIOtTransitTime / model->VDIOsoftRevRecParam;
                double dcrrdvd = fac * gdres;
                mat.add(here->VDIOqpQpPtr, 1/model->VDIOsoftRevRecParam);
                mat.add_imag(here->VDIOqpQpPtr, here->VDIOtTransitTime * ckt->CKTomega);
                mat.add(here->VDIOqpPosPrimePtr, -dcrrdvd);
                mat.add(here->VDIOqpNegPtr, dcrrdvd);
                /* Gain of VCVS (1-vp)/tau * j*omega*tau = (1-vp) * j*omega */
                double xgain = (1 - model->VDIOsoftRevRecParam) * ckt->CKTomega;
                mat.add_imag(here->VDIOposPrimeQpPtr, xgain);
                mat.add_imag(here->VDIOnegQpPtr, -xgain);
            }
        }
    }
    return 0;
}

} // namespace neospice::vdmos
