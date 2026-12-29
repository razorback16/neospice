/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1998 Samuel Fung, Dennis Sinitsky and Stephen Tang
File: b3soipdacld.c          98/5/01
Modified by Pin Su    99/4/30
Modified by Pin Su    99/9/27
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
B3SOIPDacLoad(B3SOIPDModel *inModel, Shim::Ckt *ckt)
{
auto &mat = *ckt->acmat;
B3SOIPDModel *model = inModel;
B3SOIPDInstance *here;
int selfheat;
double xcggb, xcgdb, xcgsb, xcgeb, xcgT;
double xcdgb, xcddb, xcdsb, xcdeb, xcdT;
double xcsgb, xcsdb, xcssb, xcseb, xcsT;
double xcbgb, xcbdb, xcbsb, xcbeb, xcbT;
double xcegb, xceeb, xceT;
double gdpr, gspr, gds;
double cggb, cgdb, cgsb, cgT;
double cdgb, cddb, cdsb, cdeb, cdT;
double cbgb, cbdb, cbsb, cbeb, cbT;
double ceeb, ceT;
double GSoverlapCap, GDoverlapCap, GEoverlapCap, FwdSum, RevSum, Gm, Gmbs, GmT;
double omega;
double dxpart, sxpart;
double gbbg, gbbdp, gbbb, gbbp, gbbsp, gbbT;
double gddpg, gddpdp, gddpsp, gddpb, gddpT;
double gsspg, gsspdp, gsspsp, gsspb, gsspT;
double gppdp, gppb, gppp, gppT;
double xcTt, cTt, gTtt, gTtg, gTtb, gTtdp, gTtsp;
double EDextrinsicCap, ESextrinsicCap;
double xcedb, xcesb;

double m;

    omega = ckt->CKTomega;
    for (; model != NULL; model = B3SOIPDnextModel(model)) 
    {    

      for (here = B3SOIPDinstances(model); here!= NULL;
              here = B3SOIPDnextInstance(here)) 
	 {
              selfheat = (model->B3SOIPDshMod == 1) && (here->B3SOIPDrth0 != 0.0);
              if (here->B3SOIPDmode >= 0) 
	      {   Gm = here->B3SOIPDgm;
		  Gmbs = here->B3SOIPDgmbs;
                  GmT = model->B3SOIPDtype * here->B3SOIPDgmT;
		  FwdSum = Gm + Gmbs;
		  RevSum = 0.0;

                  cbgb = here->B3SOIPDcbgb;
                  cbsb = here->B3SOIPDcbsb;
                  cbdb = here->B3SOIPDcbdb;
                  cbeb = here->B3SOIPDcbeb;
                  cbT  = model->B3SOIPDtype * here->B3SOIPDcbT;

                  ceeb = here->B3SOIPDceeb;
                  ceT  = model->B3SOIPDtype * here->B3SOIPDceT;

                  cggb = here->B3SOIPDcggb;
                  cgsb = here->B3SOIPDcgsb;
                  cgdb = here->B3SOIPDcgdb;
                  cgT  = model->B3SOIPDtype * here->B3SOIPDcgT;

                  cdgb = here->B3SOIPDcdgb;
                  cdsb = here->B3SOIPDcdsb;
                  cddb = here->B3SOIPDcddb;
                  cdeb = here->B3SOIPDcdeb;
                  cdT  = model->B3SOIPDtype * here->B3SOIPDcdT;

                  cTt = here->pParam->B3SOIPDcth;

                  gbbg  = -here->B3SOIPDgbgs;
                  gbbdp = -here->B3SOIPDgbds;
                  gbbb  = -here->B3SOIPDgbbs;
                  gbbp  = -here->B3SOIPDgbps;
                  gbbT  = -model->B3SOIPDtype * here->B3SOIPDgbT;
                  gbbsp = - ( gbbg + gbbdp + gbbb + gbbp);

                  gddpg  = -here->B3SOIPDgjdg;
                  gddpdp = -here->B3SOIPDgjdd;
                  gddpb  = -here->B3SOIPDgjdb;
                  gddpT  = -model->B3SOIPDtype * here->B3SOIPDgjdT;
                  gddpsp = - ( gddpg + gddpdp + gddpb );

                  gsspg  = -here->B3SOIPDgjsg;
                  gsspdp = -here->B3SOIPDgjsd;
                  gsspb  = -here->B3SOIPDgjsb;
                  gsspT  = -model->B3SOIPDtype * here->B3SOIPDgjsT;
                  gsspsp = - (gsspg + gsspdp + gsspb );

                  gppdp = 0;
             	  gppb = -here->B3SOIPDgbpbs;
                  gppp = -here->B3SOIPDgbpps;
                  gppT = -model->B3SOIPDtype * here->B3SOIPDgbpT;

                  gTtg  = here->B3SOIPDgtempg;
                  gTtb  = here->B3SOIPDgtempb;
                  gTtdp = here->B3SOIPDgtempd;
                  gTtt  = here->B3SOIPDgtempT;
                  gTtsp = - (gTtg + gTtb + gTtdp);

                  sxpart = 0.6;
                  dxpart = 0.4;

              } 
	      else
	      {   Gm = -here->B3SOIPDgm;
		  Gmbs = -here->B3SOIPDgmbs;
                  GmT = -model->B3SOIPDtype * here->B3SOIPDgmT;
		  FwdSum = 0.0;
		  RevSum = -Gm - Gmbs ;

                  cdgb = - (here->B3SOIPDcdgb + here->B3SOIPDcggb + here->B3SOIPDcbgb);
                  cdsb = - (here->B3SOIPDcddb + here->B3SOIPDcgdb + here->B3SOIPDcbdb);
                  cddb = - (here->B3SOIPDcdsb + here->B3SOIPDcgsb + here->B3SOIPDcbsb);
                  cdeb = - (here->B3SOIPDcdeb + here->B3SOIPDcbeb + here->B3SOIPDceeb);
                  cdT  = - model->B3SOIPDtype * (here->B3SOIPDcgT + here->B3SOIPDcbT
                         + here->B3SOIPDcdT + here->B3SOIPDceT);

                  ceeb = here->B3SOIPDceeb;
                  ceT  = model->B3SOIPDtype * here->B3SOIPDceT;

                  cggb = here->B3SOIPDcggb;
                  cgsb = here->B3SOIPDcgdb;
                  cgdb = here->B3SOIPDcgsb;
                  cgT  = model->B3SOIPDtype * here->B3SOIPDcgT;

                  cbgb = here->B3SOIPDcbgb;
                  cbsb = here->B3SOIPDcbdb;
                  cbdb = here->B3SOIPDcbsb;
                  cbeb = here->B3SOIPDcbeb;
                  cbT  = model->B3SOIPDtype * here->B3SOIPDcbT;

                  cTt = here->pParam->B3SOIPDcth;

                  gbbg  = -here->B3SOIPDgbgs;
                  gbbb  = -here->B3SOIPDgbbs;
                  gbbp  = -here->B3SOIPDgbps;
                  gbbsp = -here->B3SOIPDgbds;
                  gbbT  = -model->B3SOIPDtype * here->B3SOIPDgbT;
                  gbbdp = - ( gbbg + gbbsp + gbbb + gbbp);

                  gddpg  = -here->B3SOIPDgjsg;
                  gddpsp = -here->B3SOIPDgjsd;
                  gddpb  = -here->B3SOIPDgjsb;
                  gddpT  = -model->B3SOIPDtype * here->B3SOIPDgjsT;
                  gddpdp = - (gddpg + gddpsp + gddpb );

                  gsspg  = -here->B3SOIPDgjdg;
                  gsspsp = -here->B3SOIPDgjdd;
                  gsspb  = -here->B3SOIPDgjdb;
                  gsspT  = -model->B3SOIPDtype * here->B3SOIPDgjdT;
                  gsspdp = - ( gsspg + gsspsp + gsspb );

                  gppb = -here->B3SOIPDgbpbs;
                  gppp = -here->B3SOIPDgbpps;
                  gppT = -model->B3SOIPDtype * here->B3SOIPDgbpT;
                  gppdp = - (gppb + gppp);

                  gTtt = here->B3SOIPDgtempT;
                  gTtg = here->B3SOIPDgtempg;
                  gTtb = here->B3SOIPDgtempb;
                  gTtdp = here->B3SOIPDgtempd;
                  gTtsp = - (gTtt + gTtg + gTtb + gTtdp);

                  gTtg  = here->B3SOIPDgtempg;
                  gTtb  = here->B3SOIPDgtempb;
                  gTtsp = here->B3SOIPDgtempd;
                  gTtt  = here->B3SOIPDgtempT;
                  gTtdp = - (gTtg + gTtb + gTtsp);

                  sxpart = 0.6;
                  sxpart = 0.4;
                  dxpart = 0.6;
              }

              gdpr=here->B3SOIPDdrainConductance;
              gspr=here->B3SOIPDsourceConductance;
              gds= here->B3SOIPDgds;

	      GSoverlapCap = here->B3SOIPDcgso;
	      GDoverlapCap = here->B3SOIPDcgdo;
	      GEoverlapCap = here->pParam->B3SOIPDcgeo;

              EDextrinsicCap = here->B3SOIPDgcde;
              ESextrinsicCap = here->B3SOIPDgcse;
              xcedb = -EDextrinsicCap * omega;
              xcdeb = (cdeb - EDextrinsicCap) * omega;
              xcddb = (cddb + GDoverlapCap + EDextrinsicCap) * omega;
              xceeb = (ceeb + GEoverlapCap + EDextrinsicCap + ESextrinsicCap) * omega;
              xcesb = -ESextrinsicCap * omega;
              xcssb = (GSoverlapCap + ESextrinsicCap - (cgsb + cbsb + cdsb)) * omega;

              xcseb = -(cbeb + cdeb + ceeb + ESextrinsicCap) * omega;

              xcegb = (- GEoverlapCap) * omega;
              xceT  =  ceT * omega;
              xcggb = (cggb + GDoverlapCap + GSoverlapCap + GEoverlapCap)
		    * omega;
              xcgdb = (cgdb - GDoverlapCap ) * omega;
              xcgsb = (cgsb - GSoverlapCap) * omega;
              xcgeb = (- GEoverlapCap) * omega;
              xcgT  = cgT * omega;

              xcdgb = (cdgb - GDoverlapCap) * omega;
              xcdsb = cdsb * omega;
              xcdT  = cdT * omega;

              xcsgb = -(cggb + cbgb + cdgb + GSoverlapCap) * omega;
              xcsdb = -(cgdb + cbdb + cddb) * omega;
              xcsT  = -(cgT + cbT + cdT + ceT) * omega;

              xcbgb = cbgb * omega;
              xcbdb = cbdb * omega;
              xcbsb = cbsb * omega;
              xcbeb = cbeb * omega;
              xcbT  = cbT * omega;

              xcTt = cTt * omega;
	      
	      m = here->B3SOIPDm;

              mat.add_imag(here->B3SOIPDEdpPtr, m * xcedb);
              mat.add_imag(here->B3SOIPDEspPtr, m * xcesb);
              mat.add_imag(here->B3SOIPDDPePtr, m * xcdeb);
              mat.add_imag(here->B3SOIPDSPePtr, m * xcseb);
              mat.add_imag(here->B3SOIPDEgPtr, m * xcegb);
              mat.add_imag(here->B3SOIPDGePtr, m * xcgeb);

              mat.add_imag(here->B3SOIPDEePtr, m * xceeb);

              mat.add_imag(here->B3SOIPDGgPtr, m * xcggb);
              mat.add_imag(here->B3SOIPDGdpPtr, m * xcgdb);
              mat.add_imag(here->B3SOIPDGspPtr, m * xcgsb);

              mat.add_imag(here->B3SOIPDDPgPtr, m * xcdgb);
              mat.add_imag(here->B3SOIPDDPdpPtr, m * xcddb);
              mat.add_imag(here->B3SOIPDDPspPtr, m * xcdsb);

              mat.add_imag(here->B3SOIPDSPgPtr, m * xcsgb);
              mat.add_imag(here->B3SOIPDSPdpPtr, m * xcsdb);
              mat.add_imag(here->B3SOIPDSPspPtr, m * xcssb);

              mat.add_imag(here->B3SOIPDBePtr, m * xcbeb);
              mat.add_imag(here->B3SOIPDBgPtr, m * xcbgb);
              mat.add_imag(here->B3SOIPDBdpPtr, m * xcbdb);
              mat.add_imag(here->B3SOIPDBspPtr, m * xcbsb);

              mat.add_imag(here->B3SOIPDEbPtr, -(m * (xcegb + xceeb + xcedb + xcesb)));

              mat.add_imag(here->B3SOIPDGbPtr, -(m * (xcggb + xcgdb + xcgsb + xcgeb)));
              mat.add_imag(here->B3SOIPDDPbPtr, -(m * (xcdgb + xcddb + xcdsb + xcdeb)));
              mat.add_imag(here->B3SOIPDSPbPtr, -(m * (xcsgb + xcsdb + xcssb + xcseb)));
              mat.add_imag(here->B3SOIPDBbPtr, -(m * (xcbgb + xcbdb + xcbsb + xcbeb)));

              if (selfheat)
              {
                 mat.add_imag(here->B3SOIPDTemptempPtr, m * xcTt);
                 mat.add_imag(here->B3SOIPDDPtempPtr, m * xcdT);
                 mat.add_imag(here->B3SOIPDSPtempPtr, m * xcsT);
                 mat.add_imag(here->B3SOIPDBtempPtr, m * xcbT);
                 mat.add_imag(here->B3SOIPDEtempPtr, m * xceT);
                 mat.add_imag(here->B3SOIPDGtempPtr, m * xcgT);
              }
                                                               
 

              mat.add(here->B3SOIPDEePtr, 0.0);

              mat.add(here->B3SOIPDDPgPtr, m * (Gm + gddpg));
              mat.add(here->B3SOIPDDPdpPtr, m * (gdpr + gds + gddpdp + RevSum));
              mat.add(here->B3SOIPDDPspPtr, -(m * (gds + FwdSum - gddpsp)));
              mat.add(here->B3SOIPDDPdPtr, -(m * gdpr));

              mat.add(here->B3SOIPDSPgPtr, -(m * (Gm - gsspg)));
              mat.add(here->B3SOIPDSPdpPtr, -(m * (gds + RevSum - gsspdp)));
              mat.add(here->B3SOIPDSPspPtr, m * (gspr + gds + FwdSum + gsspsp));
              mat.add(here->B3SOIPDSPsPtr, -(m * gspr));

              mat.add(here->B3SOIPDBePtr, 0);
              mat.add(here->B3SOIPDBgPtr, m * gbbg);
              mat.add(here->B3SOIPDBdpPtr, m * gbbdp);
              mat.add(here->B3SOIPDBspPtr, m * gbbsp);
	      mat.add(here->B3SOIPDBbPtr, m * gbbb);
              mat.add(here->B3SOIPDEbPtr, 0.0);
              mat.add(here->B3SOIPDSPbPtr, -(m * Gmbs - gsspb)); 
              mat.add(here->B3SOIPDDPbPtr, -(m * (-gddpb - Gmbs)));

              if (selfheat)
              {
                 mat.add(here->B3SOIPDDPtempPtr, m * (GmT + gddpT));
                 mat.add(here->B3SOIPDSPtempPtr, m * (-GmT + gsspT));
                 mat.add(here->B3SOIPDBtempPtr, m * gbbT);

                 mat.add(here->B3SOIPDTemptempPtr, m * (gTtt + 1/here->pParam->B3SOIPDrth));
                 mat.add(here->B3SOIPDTempgPtr, m * gTtg);
                 mat.add(here->B3SOIPDTempbPtr, m * gTtb);
                 mat.add(here->B3SOIPDTempdpPtr, m * gTtdp);
                 mat.add(here->B3SOIPDTempspPtr, m * gTtsp);
              }


              mat.add(here->B3SOIPDDdPtr, m * gdpr);
              mat.add(here->B3SOIPDDdpPtr, -(m * gdpr));
              mat.add(here->B3SOIPDSsPtr, m * gspr);
              mat.add(here->B3SOIPDSspPtr, -(m * gspr));


              if (here->B3SOIPDbodyMod == 1) {
                 mat.add(here->B3SOIPDBpPtr, -(m * gppp));
                 mat.add(here->B3SOIPDPbPtr, m * gppb);
                 mat.add(here->B3SOIPDPpPtr, m * gppp);
              }
              if (here->B3SOIPDdebugMod != 0)
              {
                      mat.add(here->B3SOIPDVbsPtr, m * 1);
                      mat.add(here->B3SOIPDIdsPtr, m * 1);
                      mat.add(here->B3SOIPDIcPtr, m * 1);
                      mat.add(here->B3SOIPDIbsPtr, m * 1);
                      mat.add(here->B3SOIPDIbdPtr, m * 1);
                      mat.add(here->B3SOIPDIiiPtr, m * 1);
                      mat.add(here->B3SOIPDIgidlPtr, m * 1);
                      mat.add(here->B3SOIPDItunPtr, m * 1);
                      mat.add(here->B3SOIPDIbpPtr, m * 1);
                      mat.add(here->B3SOIPDCbgPtr, m * 1);
                      mat.add(here->B3SOIPDCbbPtr, m * 1);
                      mat.add(here->B3SOIPDCbdPtr, m * 1);
                      mat.add(here->B3SOIPDQbfPtr, m * 1);
                      mat.add(here->B3SOIPDQjsPtr, m * 1);
                      mat.add(here->B3SOIPDQjdPtr, m * 1);

              }

        }
    }
    return 0;
}


} // namespace neospice::bsim3soipd
