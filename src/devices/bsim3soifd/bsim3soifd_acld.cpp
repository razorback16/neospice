/**********
Copyright 1999 Regents of the University of California.  All rights reserved.
Author: Weidong Liu and Pin Su         Feb 1999
Author: 1998 Samuel Fung, Dennis Sinitsky and Stephen Tang
Modified by Pin Su 99/9/27
Modified by Paolo Nenzi 2002
File: b3soifdacld.c          98/5/01
**********/

/*
 * Revision 2.1  99/9/27 Pin Su 
 * BSIMFD2.1 release
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim3soifd/bsim3soifd_def.hpp"
#include "devices/bsim3soifd/bsim3soifd_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim3soifd {

using namespace Shim;

int
B3SOIFDacLoad(B3SOIFDModel *inModel, Shim::Ckt *ckt)
{
auto &mat = *ckt->acmat;
B3SOIFDModel *model = inModel;
B3SOIFDInstance *here;
int selfheat;
double xcggb, xcgdb, xcgsb, xcgeb, xcgT;
double xcdgb, xcddb, xcdsb, xcdeb, xcdT;
double xcsgb, xcsdb, xcssb, xcseb, xcsT;
double xcbgb, xcbdb, xcbsb, xcbeb, xcbT;
double xcegb, xcedb, xcesb, xceeb, xceT;
double gdpr, gspr, gds;
double cggb, cgdb, cgsb, cgeb, cgT;
double cdgb, cddb, cdsb, cdeb, cdT;
double cbgb, cbdb, cbsb, cbeb, cbT;
double cegb, cedb, cesb, ceeb, ceT;
double GSoverlapCap, GDoverlapCap, GEoverlapCap, FwdSum, RevSum, Gm, Gmbs, Gme, GmT;
double omega;
double dxpart, sxpart;
double gbbg, gbbdp, gbbb, gbbe, gbbp, gbbsp, gbbT;
double gddpg, gddpdp, gddpsp, gddpb, gddpe, gddpT;
double gsspg, gsspdp, gsspsp, gsspb, gsspe, gsspT;
double gppg, gppdp, gppb, gppe, gppp, gppsp, gppT;
double xcTt, cTt, gTtt, gTtg, gTtb, gTte, gTtdp, gTtsp;

FILE *fpdebug = NULL;

double m;

    omega = ckt->CKTomega;
    for (; model != NULL; model = B3SOIFDnextModel(model)) 
    {    

      for (here = B3SOIFDinstances(model); here!= NULL;
              here = B3SOIFDnextInstance(here)) 
	 {	      
	      selfheat = (model->B3SOIFDshMod == 1) && (here->B3SOIFDrth0 != 0.0);
              if (here->B3SOIFDdebugMod > 2)
              {
                 fpdebug = fopen("b3soifdac.log", "a");
                 fprintf(fpdebug, ".......omega=%.5e\n", omega);
              }
              if (here->B3SOIFDmode >= 0) 
	      {   Gm = here->B3SOIFDgm;
		  Gmbs = here->B3SOIFDgmbs;
	          Gme = here->B3SOIFDgme;
                  GmT = model->B3SOIFDtype * here->B3SOIFDgmT;
		  FwdSum = Gm + Gmbs + Gme;
		  RevSum = 0.0;

                  cbgb = here->B3SOIFDcbgb;
                  cbsb = here->B3SOIFDcbsb;
                  cbdb = here->B3SOIFDcbdb;
                  cbeb = here->B3SOIFDcbeb;
                  cbT  = model->B3SOIFDtype * here->B3SOIFDcbT;

                  cegb = here->B3SOIFDcegb;
                  cesb = here->B3SOIFDcesb;
                  cedb = here->B3SOIFDcedb;
                  ceeb = here->B3SOIFDceeb;
                  ceT  = model->B3SOIFDtype * here->B3SOIFDceT;

                  cggb = here->B3SOIFDcggb;
                  cgsb = here->B3SOIFDcgsb;
                  cgdb = here->B3SOIFDcgdb;
                  cgeb = here->B3SOIFDcgeb;
                  cgT  = model->B3SOIFDtype * here->B3SOIFDcgT;

                  cdgb = here->B3SOIFDcdgb;
                  cdsb = here->B3SOIFDcdsb;
                  cddb = here->B3SOIFDcddb;
                  cdeb = here->B3SOIFDcdeb;
                  cdT  = model->B3SOIFDtype * here->B3SOIFDcdT;

                  cTt = here->pParam->B3SOIFDcth;

                  gbbg  = -here->B3SOIFDgbgs;
                  gbbdp = -here->B3SOIFDgbds;
                  gbbb  = -here->B3SOIFDgbbs;
                  gbbe  = -here->B3SOIFDgbes;
                  gbbp  = -here->B3SOIFDgbps;
                  gbbT  = -model->B3SOIFDtype * here->B3SOIFDgbT;
                  gbbsp = - ( gbbg + gbbdp + gbbb + gbbe + gbbp);

                  gddpg  = -here->B3SOIFDgjdg;
                  gddpdp = -here->B3SOIFDgjdd;
                  gddpb  = -here->B3SOIFDgjdb;
                  gddpe  = -here->B3SOIFDgjde;
                  gddpT  = -model->B3SOIFDtype * here->B3SOIFDgjdT;
                  gddpsp = - ( gddpg + gddpdp + gddpb + gddpe);

                  gsspg  = -here->B3SOIFDgjsg;
                  gsspdp = -here->B3SOIFDgjsd;
                  gsspb  = -here->B3SOIFDgjsb;
                  gsspe  = 0.0;
                  gsspT  = -model->B3SOIFDtype * here->B3SOIFDgjsT;
                  gsspsp = - (gsspg + gsspdp + gsspb + gsspe);

                  gppg = -here->B3SOIFDgbpgs;
                  gppdp = -here->B3SOIFDgbpds;
             	  gppb = -here->B3SOIFDgbpbs;
                  gppe = -here->B3SOIFDgbpes;
                  gppp = -here->B3SOIFDgbpps;
                  gppT = -model->B3SOIFDtype * here->B3SOIFDgbpT;
                  gppsp = - (gppg + gppdp + gppb + gppe + gppp);

                  gTtg  = here->B3SOIFDgtempg;
                  gTtb  = here->B3SOIFDgtempb;
                  gTte  = here->B3SOIFDgtempe;
                  gTtdp = here->B3SOIFDgtempd;
                  gTtt  = here->B3SOIFDgtempT;
                  gTtsp = - (gTtg + gTtb + gTte + gTtdp);

                  sxpart = 0.6;
                  dxpart = 0.4;

              } 
	      else
	      {   Gm = -here->B3SOIFDgm;
		  Gmbs = -here->B3SOIFDgmbs;
                  Gme = -here->B3SOIFDgme;
                  GmT = -model->B3SOIFDtype * here->B3SOIFDgmT;
		  FwdSum = 0.0;
		  RevSum = -Gm - Gmbs - Gme;

                  cdgb = - (here->B3SOIFDcdgb + here->B3SOIFDcggb + here->B3SOIFDcbgb
                          + here->B3SOIFDcegb);
                  cdsb = - (here->B3SOIFDcddb + here->B3SOIFDcgdb + here->B3SOIFDcbdb
                          + here->B3SOIFDcedb);
                  cddb = - (here->B3SOIFDcdsb + here->B3SOIFDcgsb + here->B3SOIFDcbsb
                          + here->B3SOIFDcesb);
                  cdeb = - (here->B3SOIFDcdeb + here->B3SOIFDcgeb + here->B3SOIFDcbeb
                          + here->B3SOIFDceeb);
                  cdT  = - model->B3SOIFDtype * (here->B3SOIFDcgT + here->B3SOIFDcbT
                         + here->B3SOIFDcdT + here->B3SOIFDceT);

                  cegb = here->B3SOIFDcegb;
                  cesb = here->B3SOIFDcedb;
                  cedb = here->B3SOIFDcesb;
                  ceeb = here->B3SOIFDceeb;
                  ceT  = model->B3SOIFDtype * here->B3SOIFDceT;

                  cggb = here->B3SOIFDcggb;
                  cgsb = here->B3SOIFDcgdb;
                  cgdb = here->B3SOIFDcgsb;
                  cgeb = here->B3SOIFDcgeb;
                  cgT  = model->B3SOIFDtype * here->B3SOIFDcgT;

                  cbgb = here->B3SOIFDcbgb;
                  cbsb = here->B3SOIFDcbdb;
                  cbdb = here->B3SOIFDcbsb;
                  cbeb = here->B3SOIFDcbeb;
                  cbT  = model->B3SOIFDtype * here->B3SOIFDcbT;

                  cTt = here->pParam->B3SOIFDcth;

                  gbbg  = -here->B3SOIFDgbgs;
                  gbbb  = -here->B3SOIFDgbbs;
                  gbbe  = -here->B3SOIFDgbes;
                  gbbp  = -here->B3SOIFDgbps;
                  gbbsp = -here->B3SOIFDgbds;
                  gbbT  = -model->B3SOIFDtype * here->B3SOIFDgbT;
                  gbbdp = - ( gbbg + gbbsp + gbbb + gbbe + gbbp);

                  gddpg  = -here->B3SOIFDgjsg;
                  gddpsp = -here->B3SOIFDgjsd;
                  gddpb  = -here->B3SOIFDgjsb;
                  gddpe  = 0.0;
                  gddpT  = -model->B3SOIFDtype * here->B3SOIFDgjsT;
                  gddpdp = - (gddpg + gddpsp + gddpb + gddpe);

                  gsspg  = -here->B3SOIFDgjdg;
                  gsspsp = -here->B3SOIFDgjdd;
                  gsspb  = -here->B3SOIFDgjdb;
                  gsspe  = -here->B3SOIFDgjde;
                  gsspT  = -model->B3SOIFDtype * here->B3SOIFDgjdT;
                  gsspdp = - ( gsspg + gsspsp + gsspb + gsspe);

                  gppg = -here->B3SOIFDgbpgs;
                  gppsp = -here->B3SOIFDgbpds;
                  gppb = -here->B3SOIFDgbpbs;
                  gppe = -here->B3SOIFDgbpes;
                  gppp = -here->B3SOIFDgbpps;
                  gppT = -model->B3SOIFDtype * here->B3SOIFDgbpT;
                  gppdp = - (gppg + gppsp + gppb + gppe + gppp);

                  gTtt = here->B3SOIFDgtempT;
                  gTtg = here->B3SOIFDgtempg;
                  gTtb = here->B3SOIFDgtempb;
                  gTte = here->B3SOIFDgtempe;
                  gTtdp = here->B3SOIFDgtempd;
                  gTtsp = - (gTtt + gTtg + gTtb + gTte + gTtdp);

                  gTtg  = here->B3SOIFDgtempg;
                  gTtb  = here->B3SOIFDgtempb;
                  gTte  = here->B3SOIFDgtempe;
                  gTtsp = here->B3SOIFDgtempd;
                  gTtt  = here->B3SOIFDgtempT;
                  gTtdp = - (gTtg + gTtb + gTte + gTtsp);

                  sxpart = 0.6;
                  sxpart = 0.4;
                  dxpart = 0.6;
              }

              gdpr=here->B3SOIFDdrainConductance;
              gspr=here->B3SOIFDsourceConductance;
              gds= here->B3SOIFDgds;

	      GSoverlapCap = here->B3SOIFDcgso;
	      GDoverlapCap = here->B3SOIFDcgdo;
	      GEoverlapCap = here->pParam->B3SOIFDcgeo;

              xcegb = (cegb - GEoverlapCap) * omega;
              xcedb = cedb * omega;
              xcesb = cesb * omega;
              xceeb = (ceeb + GEoverlapCap) * omega;
              xceT  =  ceT * omega;

              xcggb = (cggb + GDoverlapCap + GSoverlapCap + GEoverlapCap)
		    * omega;
              xcgdb = (cgdb - GDoverlapCap ) * omega;
              xcgsb = (cgsb - GSoverlapCap) * omega;
              xcgeb = (cgeb - GEoverlapCap) * omega;
              xcgT  = cgT * omega;

              xcdgb = (cdgb - GDoverlapCap) * omega;
              xcddb = (cddb + GDoverlapCap) * omega;
              xcdsb = cdsb * omega;
              xcdeb = cdeb * omega;
              xcdT  = cdT * omega;

              xcsgb = -(cggb + cbgb + cdgb + cegb + GSoverlapCap) * omega;
              xcsdb = -(cgdb + cbdb + cddb + cedb) * omega;
              xcssb = (GSoverlapCap - (cgsb + cbsb + cdsb + cesb)) * omega;
              xcseb = -(cgeb + cbeb + cdeb + ceeb) * omega;
              xcsT  = -(cgT + cbT + cdT + ceT) * omega;

              xcbgb = cbgb * omega;
              xcbdb = cbdb * omega;
              xcbsb = cbsb * omega;
              xcbeb = cbeb * omega;
              xcbT  = cbT * omega;

              xcTt = cTt * omega;

              m = here->B3SOIFDm;

                 mat.add_imag(here->B3SOIFDEgPtr, m * xcegb);
                 mat.add_imag(here->B3SOIFDEdpPtr, m * xcedb);
                 mat.add_imag(here->B3SOIFDEspPtr, m * xcesb);
                 mat.add_imag(here->B3SOIFDGePtr, m * xcgeb);
                 mat.add_imag(here->B3SOIFDDPePtr, m * xcdeb);
                 mat.add_imag(here->B3SOIFDSPePtr, m * xcseb);

              mat.add_imag(here->B3SOIFDEePtr, m * xceeb);

              mat.add_imag(here->B3SOIFDGgPtr, m * xcggb);
              mat.add_imag(here->B3SOIFDGdpPtr, m * xcgdb);
              mat.add_imag(here->B3SOIFDGspPtr, m * xcgsb);

              mat.add_imag(here->B3SOIFDDPgPtr, m * xcdgb);
              mat.add_imag(here->B3SOIFDDPdpPtr, m * xcddb);
              mat.add_imag(here->B3SOIFDDPspPtr, m * xcdsb);

              mat.add_imag(here->B3SOIFDSPgPtr, m * xcsgb);
              mat.add_imag(here->B3SOIFDSPdpPtr, m * xcsdb);
              mat.add_imag(here->B3SOIFDSPspPtr, m * xcssb);

              if (selfheat)
              {
                 mat.add_imag(here->B3SOIFDTemptempPtr, m * xcTt);
                 mat.add_imag(here->B3SOIFDDPtempPtr, m * xcdT);
                 mat.add_imag(here->B3SOIFDSPtempPtr, m * xcsT);
                 mat.add_imag(here->B3SOIFDBtempPtr, m * xcbT);
                 mat.add_imag(here->B3SOIFDEtempPtr, m * xceT);
                 mat.add_imag(here->B3SOIFDGtempPtr, m * xcgT);
              }
                                                               
 
if (here->B3SOIFDdebugMod > 3)
{
fprintf(fpdebug, "Cbg+Cbs+Cbe = %.5e; Cbd = %.5e;\n",
(xcbgb+xcbsb+xcbeb)/omega, xcbdb/omega);
fprintf(fpdebug, "gbs = %.5e; gbd = %.5e\n", gbbsp, gbbdp);


   fprintf(fpdebug, "AC condunctance...\n");
   fprintf(fpdebug, "Eg=%.5e; Edp=%.5e; Esp=%.5e;\nEb=%.5e; Ee=%.5e\n",
xcegb, xcedb, xcesb, -(xcegb+xcedb+xcesb+xceeb), xceeb);
   fprintf(fpdebug, "Gg=%.5e; Gdp=%.5e; Gsp=%.5e;\nGb=%.5e; Ge=%.5e\n",
xcggb, xcgdb, xcgsb, -(xcggb+xcgdb+xcgsb+xcgeb), xcgeb);
   fprintf(fpdebug, "Bg=%.5e; Bdp=%.5e; Bsp=%.5e;\nBb=%.5e; Be=%.5e\n",
xcbgb, xcbdb, xcbsb, -(xcbgb+xcbdb+xcbsb+xcbeb), xcbeb);
   fprintf(fpdebug, "DPg=%.5e; DPdp=%.5e; DPsp=%.5e;\nDPb=%.5e; DPe=%.5e\n",
xcdgb, xcddb, xcdsb, -(xcdgb+xcddb+xcdsb+xcdeb), xcdeb);
   fprintf(fpdebug, "SPg=%.5e; SPdp=%.5e; SPsp=%.5e;\nSPb=%.5e; SPe=%.5e\n",
xcsgb, xcsdb, xcssb, -(xcsgb+xcsdb+xcssb+xcseb), xcseb);
}



                 mat.add(here->B3SOIFDEgPtr, 0.0);
                 mat.add(here->B3SOIFDEdpPtr, 0.0);
                 mat.add(here->B3SOIFDEspPtr, 0.0);
                 mat.add(here->B3SOIFDGePtr, -(0.0));
                 mat.add(here->B3SOIFDDPePtr, m * (Gme + gddpe));
                 mat.add(here->B3SOIFDSPePtr, m * (gsspe - Gme));

              mat.add(here->B3SOIFDEePtr, 0.0);

              mat.add(here->B3SOIFDDPgPtr, m * (Gm + gddpg));
              mat.add(here->B3SOIFDDPdpPtr, m * (gdpr + gds + gddpdp + RevSum));
              mat.add(here->B3SOIFDDPspPtr, -(m * (gds + FwdSum - gddpsp)));
              mat.add(here->B3SOIFDDPdPtr, -(m * gdpr));

              mat.add(here->B3SOIFDSPgPtr, -(m * (Gm - gsspg)));
              mat.add(here->B3SOIFDSPdpPtr, -(m * (gds + RevSum - gsspdp)));
              mat.add(here->B3SOIFDSPspPtr, m * (gspr + gds + FwdSum + gsspsp));
              mat.add(here->B3SOIFDSPsPtr, -(m * gspr));

              if (selfheat)
              {
                 mat.add(here->B3SOIFDDPtempPtr, m * (GmT + gddpT));
                 mat.add(here->B3SOIFDSPtempPtr, m * (-GmT + gsspT));
                 mat.add(here->B3SOIFDBtempPtr, m * gbbT);
                 if (here->B3SOIFDbodyMod == 1) {
                    mat.add(here->B3SOIFDPtempPtr, m * gppT);
                 }

                 mat.add(here->B3SOIFDTemptempPtr, m * (gTtt + 1/here->pParam->B3SOIFDrth));
                 mat.add(here->B3SOIFDTempgPtr, m * gTtg);
                 mat.add(here->B3SOIFDTempbPtr, m * gTtb);
                 mat.add(here->B3SOIFDTempePtr, m * gTte);
                 mat.add(here->B3SOIFDTempdpPtr, m * gTtdp);
                 mat.add(here->B3SOIFDTempspPtr, m * gTtsp);
              }

/* neospice: the debug log of the stamped AC matrix is not written. */

              mat.add(here->B3SOIFDDdPtr, m * gdpr);
              mat.add(here->B3SOIFDDdpPtr, -(m * gdpr));
              mat.add(here->B3SOIFDSsPtr, m * gspr);
              mat.add(here->B3SOIFDSspPtr, -(m * gspr));


              if (here->B3SOIFDbodyMod == 1) {
                 mat.add(here->B3SOIFDBpPtr, -(m * gppp));
                 mat.add(here->B3SOIFDPbPtr, m * gppb);
                 mat.add(here->B3SOIFDPpPtr, m * gppp);
                    mat.add(here->B3SOIFDPgPtr, m * gppg);
                    mat.add(here->B3SOIFDPdpPtr, m * gppdp);
                    mat.add(here->B3SOIFDPspPtr, m * gppsp);
                    mat.add(here->B3SOIFDPePtr, m * gppe);
              }
              if (here->B3SOIFDdebugMod > 1)
              {
                      mat.add(here->B3SOIFDVbsPtr, m * 1);
                      mat.add(here->B3SOIFDIdsPtr, m * 1);
                      mat.add(here->B3SOIFDIcPtr, m * 1);
                      mat.add(here->B3SOIFDIbsPtr, m * 1);
                      mat.add(here->B3SOIFDIbdPtr, m * 1);
                      mat.add(here->B3SOIFDIiiPtr, m * 1);
                      mat.add(here->B3SOIFDIgidlPtr, m * 1);
                      mat.add(here->B3SOIFDItunPtr, m * 1);
                      mat.add(here->B3SOIFDIbpPtr, m * 1);
                      mat.add(here->B3SOIFDAbeffPtr, m * 1);
                      mat.add(here->B3SOIFDVbs0effPtr, m * 1);
                      mat.add(here->B3SOIFDVbseffPtr, m * 1);
                      mat.add(here->B3SOIFDXcPtr, m * 1);
                      mat.add(here->B3SOIFDCbgPtr, m * 1);
                      mat.add(here->B3SOIFDCbbPtr, m * 1);
                      mat.add(here->B3SOIFDCbdPtr, m * 1);
                      mat.add(here->B3SOIFDqbPtr, m * 1);
                      mat.add(here->B3SOIFDQbfPtr, m * 1);
                      mat.add(here->B3SOIFDQjsPtr, m * 1);
                      mat.add(here->B3SOIFDQjdPtr, m * 1);

                      /* clean up last */
                      mat.add(here->B3SOIFDGmPtr, m * 1);
                      mat.add(here->B3SOIFDGmbsPtr, m * 1);
                      mat.add(here->B3SOIFDGdsPtr, m * 1);
                      mat.add(here->B3SOIFDGmePtr, m * 1);
                      mat.add(here->B3SOIFDVbs0teffPtr, m * 1);
                      mat.add(here->B3SOIFDVgsteffPtr, m * 1);
                      mat.add(here->B3SOIFDCbePtr, m * 1);
                      mat.add(here->B3SOIFDVthPtr, m * 1);
                      mat.add(here->B3SOIFDXcsatPtr, m * 1);
                      mat.add(here->B3SOIFDVdscvPtr, m * 1);
                      mat.add(here->B3SOIFDVcscvPtr, m * 1);
                      mat.add(here->B3SOIFDQaccPtr, m * 1);
                      mat.add(here->B3SOIFDQsub0Ptr, m * 1);
                      mat.add(here->B3SOIFDQsubs1Ptr, m * 1);
                      mat.add(here->B3SOIFDQsubs2Ptr, m * 1);
                      mat.add(here->B3SOIFDqgPtr, m * 1);
                      mat.add(here->B3SOIFDqdPtr, m * 1);
                      mat.add(here->B3SOIFDqePtr, m * 1);
                      mat.add(here->B3SOIFDDum1Ptr, m * 1);
                      mat.add(here->B3SOIFDDum2Ptr, m * 1);
                      mat.add(here->B3SOIFDDum3Ptr, m * 1);
                      mat.add(here->B3SOIFDDum4Ptr, m * 1);
                      mat.add(here->B3SOIFDDum5Ptr, m * 1);
              }

           if (here->B3SOIFDdebugMod > 2)
              fclose(fpdebug);
        }
    }
    return 0;
}


} // namespace neospice::bsim3soifd
