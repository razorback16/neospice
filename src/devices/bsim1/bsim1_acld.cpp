/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Hong J. Park, Thomas L. Quarles
**********/
/*
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim1/bsim1_def.hpp"
#include "devices/bsim1/bsim1_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim1 {

using namespace Shim;

int
B1acLoad(B1Model *inModel, Shim::Ckt *ckt)
{
auto &mat = *ckt->acmat;
    B1Model *model = inModel;
    B1Instance *here;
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
    for( ; model != NULL; model = B1nextModel(model)) {
        for(here = B1instances(model); here!= NULL;
                here = B1nextInstance(here)) {
        
            if (here->B1mode >= 0) {
                xnrm=1;
                xrev=0;
            } else {
                xnrm=0;
                xrev=1;
            }
            gdpr=here->B1drainConductance;
            gspr=here->B1sourceConductance;
            gm= *(ckt->CKTstate0 + here->B1gm);
            gds= *(ckt->CKTstate0 + here->B1gds);
            gmbs= *(ckt->CKTstate0 + here->B1gmbs);
            gbd= *(ckt->CKTstate0 + here->B1gbd);
            gbs= *(ckt->CKTstate0 + here->B1gbs);
            capbd= *(ckt->CKTstate0 + here->B1capbd);
            capbs= *(ckt->CKTstate0 + here->B1capbs);
            /*
             *    charge oriented model parameters
             */

            cggb = *(ckt->CKTstate0 + here->B1cggb);
            cgsb = *(ckt->CKTstate0 + here->B1cgsb);
            cgdb = *(ckt->CKTstate0 + here->B1cgdb);

            cbgb = *(ckt->CKTstate0 + here->B1cbgb);
            cbsb = *(ckt->CKTstate0 + here->B1cbsb);
            cbdb = *(ckt->CKTstate0 + here->B1cbdb);

            cdgb = *(ckt->CKTstate0 + here->B1cdgb);
            cdsb = *(ckt->CKTstate0 + here->B1cdsb);
            cddb = *(ckt->CKTstate0 + here->B1cddb);

            xcdgb = (cdgb - here->B1GDoverlapCap) * omega;
            xcddb = (cddb + capbd + here->B1GDoverlapCap) * omega;
            xcdsb = cdsb * omega;
            xcsgb = -(cggb + cbgb + cdgb + here->B1GSoverlapCap ) * omega;
            xcsdb = -(cgdb + cbdb + cddb) * omega;
            xcssb = (capbs + here->B1GSoverlapCap - (cgsb+cbsb+cdsb)) * omega;
            xcggb = (cggb + here->B1GDoverlapCap + here->B1GSoverlapCap + 
                    here->B1GBoverlapCap) * omega;
            xcgdb = (cgdb - here->B1GDoverlapCap ) * omega;
            xcgsb = (cgsb - here->B1GSoverlapCap) * omega;
            xcbgb = (cbgb - here->B1GBoverlapCap) * omega;
            xcbdb = (cbdb - capbd ) * omega;
            xcbsb = (cbsb - capbs ) * omega;

            m = here->B1m;

            mat.add_imag(here->B1GgPtr, m * xcggb);
            mat.add_imag(here->B1BbPtr, m * (-xcbgb-xcbdb-xcbsb));
            mat.add_imag(here->B1DPdpPtr, m * xcddb);
            mat.add_imag(here->B1SPspPtr, m * xcssb);
            mat.add_imag(here->B1GbPtr, m * (-xcggb-xcgdb-xcgsb));
            mat.add_imag(here->B1GdpPtr, m * xcgdb);
            mat.add_imag(here->B1GspPtr, m * xcgsb);
            mat.add_imag(here->B1BgPtr, m * xcbgb);
            mat.add_imag(here->B1BdpPtr, m * xcbdb);
            mat.add_imag(here->B1BspPtr, m * xcbsb);
            mat.add_imag(here->B1DPgPtr, m * xcdgb);
            mat.add_imag(here->B1DPbPtr, m * (-xcdgb-xcddb-xcdsb));
            mat.add_imag(here->B1DPspPtr, m * xcdsb);
            mat.add_imag(here->B1SPgPtr, m * xcsgb);
            mat.add_imag(here->B1SPbPtr, m * (-xcsgb-xcsdb-xcssb));
            mat.add_imag(here->B1SPdpPtr, m * xcsdb);
            mat.add(here->B1DdPtr, m * gdpr);
            mat.add(here->B1SsPtr, m * gspr);
            mat.add(here->B1BbPtr, m * (gbd+gbs));
            mat.add(here->B1DPdpPtr, m * (gdpr+gds+gbd+xrev*(gm+gmbs)));
            mat.add(here->B1SPspPtr, m * (gspr+gds+gbs+xnrm*(gm+gmbs)));
            mat.add(here->B1DdpPtr, -(m * gdpr));
            mat.add(here->B1SspPtr, -(m * gspr));
            mat.add(here->B1BdpPtr, -(m * gbd));
            mat.add(here->B1BspPtr, -(m * gbs));
            mat.add(here->B1DPdPtr, -(m * gdpr));
            mat.add(here->B1DPgPtr, m * (xnrm-xrev)*gm);
            mat.add(here->B1DPbPtr, m * (-gbd+(xnrm-xrev)*gmbs));
            mat.add(here->B1DPspPtr, m * (-gds-xnrm*(gm+gmbs)));
            mat.add(here->B1SPgPtr, m * (-(xnrm-xrev)*gm));
            mat.add(here->B1SPsPtr, -(m * gspr));
            mat.add(here->B1SPbPtr, m * (-gbs-(xnrm-xrev)*gmbs));
            mat.add(here->B1SPdpPtr, m * (-gds-xrev*(gm+gmbs)));

        }
    }
return 0;
}



} // namespace neospice::bsim1
