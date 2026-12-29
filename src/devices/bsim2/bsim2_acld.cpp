/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Hong J. Park, Thomas L. Quarles
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim2/bsim2_def.hpp"
#include "devices/bsim2/bsim2_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim2 {

using namespace Shim;

int
B2acLoad(B2Model *inModel, Shim::Ckt *ckt)
{
auto &mat = *ckt->acmat;
    B2Model *model = inModel;
    B2Instance *here;
    int xnrm;
    int xrev;
    double gdpr;
    double gspr;
    double gm;
    double gds;
    double gmbs;
    double gbd;
    double gbs;
    double capbd;
    double capbs;
    double xcggb;
    double xcgdb;
    double xcgsb;
    double xcbgb;
    double xcbdb;
    double xcbsb;
    double xcddb;
    double xcssb;
    double xcdgb;
    double xcsgb;
    double xcdsb;
    double xcsdb;
    double cggb;
    double cgdb;
    double cgsb;
    double cbgb;
    double cbdb;
    double cbsb;
    double cddb;
    double cdgb;
    double cdsb;
    double omega; /* angular fequency of the signal */

    double m;     /* parallel multiplier */

    omega = ckt->CKTomega;
    for( ; model != NULL; model = B2nextModel(model)) {
        for(here = B2instances(model); here!= NULL;
                here = B2nextInstance(here)) {
        
            if (here->B2mode >= 0) {
                xnrm=1;
                xrev=0;
            } else {
                xnrm=0;
                xrev=1;
            }
            gdpr=here->B2drainConductance;
            gspr=here->B2sourceConductance;
            gm= *(ckt->CKTstate0 + here->B2gm);
            gds= *(ckt->CKTstate0 + here->B2gds);
            gmbs= *(ckt->CKTstate0 + here->B2gmbs);
            gbd= *(ckt->CKTstate0 + here->B2gbd);
            gbs= *(ckt->CKTstate0 + here->B2gbs);
            capbd= *(ckt->CKTstate0 + here->B2capbd);
            capbs= *(ckt->CKTstate0 + here->B2capbs);
            /*
             *    charge oriented model parameters
             */

            cggb = *(ckt->CKTstate0 + here->B2cggb);
            cgsb = *(ckt->CKTstate0 + here->B2cgsb);
            cgdb = *(ckt->CKTstate0 + here->B2cgdb);

            cbgb = *(ckt->CKTstate0 + here->B2cbgb);
            cbsb = *(ckt->CKTstate0 + here->B2cbsb);
            cbdb = *(ckt->CKTstate0 + here->B2cbdb);

            cdgb = *(ckt->CKTstate0 + here->B2cdgb);
            cdsb = *(ckt->CKTstate0 + here->B2cdsb);
            cddb = *(ckt->CKTstate0 + here->B2cddb);

            xcdgb = (cdgb - here->pParam->B2GDoverlapCap) * omega;
            xcddb = (cddb + capbd + here->pParam->B2GDoverlapCap) * omega;
            xcdsb = cdsb * omega;
            xcsgb = -(cggb + cbgb + cdgb + here->pParam->B2GSoverlapCap)
		  * omega;
            xcsdb = -(cgdb + cbdb + cddb) * omega;
            xcssb = (capbs + here->pParam->B2GSoverlapCap
		  - (cgsb+cbsb+cdsb)) * omega;
            xcggb = (cggb + here->pParam->B2GDoverlapCap 
		  + here->pParam->B2GSoverlapCap
		  + here->pParam->B2GBoverlapCap) * omega;
            xcgdb = (cgdb - here->pParam->B2GDoverlapCap ) * omega;
            xcgsb = (cgsb - here->pParam->B2GSoverlapCap) * omega;
            xcbgb = (cbgb - here->pParam->B2GBoverlapCap) * omega;
            xcbdb = (cbdb - capbd ) * omega;
            xcbsb = (cbsb - capbs ) * omega;

            m = here->B2m;

            mat.add_imag(here->B2GgPtr, m * (xcggb));
            mat.add_imag(here->B2BbPtr, m * (-xcbgb-xcbdb-xcbsb));
            mat.add_imag(here->B2DPdpPtr, m * (xcddb));
            mat.add_imag(here->B2SPspPtr, m * (xcssb));
            mat.add_imag(here->B2GbPtr, m * (-xcggb-xcgdb-xcgsb));
            mat.add_imag(here->B2GdpPtr, m * (xcgdb));
            mat.add_imag(here->B2GspPtr, m * (xcgsb));
            mat.add_imag(here->B2BgPtr, m * (xcbgb));
            mat.add_imag(here->B2BdpPtr, m * (xcbdb));
            mat.add_imag(here->B2BspPtr, m * (xcbsb));
            mat.add_imag(here->B2DPgPtr, m * (xcdgb));
            mat.add_imag(here->B2DPbPtr, m * (-xcdgb-xcddb-xcdsb));
            mat.add_imag(here->B2DPspPtr, m * (xcdsb));
            mat.add_imag(here->B2SPgPtr, m * (xcsgb));
            mat.add_imag(here->B2SPbPtr, m * (-xcsgb-xcsdb-xcssb));
            mat.add_imag(here->B2SPdpPtr, m * (xcsdb));
            mat.add(here->B2DdPtr, m * (gdpr));
            mat.add(here->B2SsPtr, m * (gspr));
            mat.add(here->B2BbPtr, m * (gbd+gbs));
            mat.add(here->B2DPdpPtr, m * (gdpr+gds+gbd+xrev*(gm+gmbs)));
            mat.add(here->B2SPspPtr, m * (gspr+gds+gbs+xnrm*(gm+gmbs)));
            mat.add(here->B2DdpPtr, -(m * (gdpr)));
            mat.add(here->B2SspPtr, -(m * (gspr)));
            mat.add(here->B2BdpPtr, -(m * (gbd)));
            mat.add(here->B2BspPtr, -(m * (gbs)));
            mat.add(here->B2DPdPtr, -(m * (gdpr)));
            mat.add(here->B2DPgPtr, m * ((xnrm-xrev)*gm));
            mat.add(here->B2DPbPtr, m * (-gbd+(xnrm-xrev)*gmbs));
            mat.add(here->B2DPspPtr, m * (-gds-xnrm*(gm+gmbs)));
            mat.add(here->B2SPgPtr, m * (-(xnrm-xrev)*gm));
            mat.add(here->B2SPsPtr, -(m * (gspr)));
            mat.add(here->B2SPbPtr, m * (-gbs-(xnrm-xrev)*gmbs));
            mat.add(here->B2SPdpPtr, m * (-gds-xrev*(gm+gmbs)));

        }
    }
return 0;
}




} // namespace neospice::bsim2
