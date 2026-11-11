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
BSIM4acLoad(
BSIM4Model *inModel,
Shim::Ckt *ckt)
{
auto &mat = *ckt->acmat;
BSIM4Model *model = inModel;
BSIM4Instance *here;

double gjbd, gjbs, geltd, gcrg, gcrgg, gcrgd, gcrgs, gcrgb;
double xcbgb, xcbdb, xcbsb, xcbbb;
double xcggbr, xcgdbr, xcgsbr, xcgbbr, xcggbi, xcgdbi, xcgsbi, xcgbbi;
double Cggr, Cgdr, Cgsr, Cgbr, Cggi, Cgdi, Cgsi, Cgbi;
double xcddbr, xcdgbr, xcdsbr, xcdbbr, xcsdbr, xcsgbr, xcssbr, xcsbbr;
double xcddbi, xcdgbi, xcdsbi, xcdbbi, xcsdbi, xcsgbi, xcssbi, xcsbbi;
double xcdbdb, xcsbsb=0.0, xcgmgmb=0.0, xcgmdb=0.0, xcgmsb=0.0, xcdgmb, xcsgmb;
double xcgmbb=0.0, xcbgmb;
double capbd, capbs, omega;
double gstot, gstotd, gstotg, gstots, gstotb, gspr;
double gdtot, gdtotd, gdtotg, gdtots, gdtotb, gdpr;
double gIstotg, gIstotd, gIstots, gIstotb;
double gIdtotg, gIdtotd, gIdtots, gIdtotb;
double gIbtotg, gIbtotd, gIbtots, gIbtotb;
double gIgtotg, gIgtotd, gIgtots, gIgtotb;
double cgso, cgdo, cgbo;
double gbspsp, gbbdp, gbbsp, gbspg, gbspb;
double gbspdp, gbdpdp, gbdpg, gbdpb, gbdpsp;
double T0=0.0, T1, T2, T3;
double Csg, Csd, Css;
double Cdgr, Cddr, Cdsr, Cdbr, Csgr, Csdr, Cssr, Csbr;
double Cdgi, Cddi, Cdsi, Cdbi, Csgi, Csdi, Cssi, Csbi;
double gmr, gmi, gmbsr, gmbsi, gdsr, gdsi;
double FwdSumr, RevSumr, Gmr, Gmbsr;
double FwdSumi, RevSumi, Gmi, Gmbsi;
struct bsim4SizeDependParam *pParam;
double ggidld, ggidlg, ggidlb, ggislg, ggislb, ggisls;
double m, mult_i, mult_q;

    omega = ckt->CKTomega;
    for (; model != NULL; model = BSIM4nextModel(model)) 
    {    for (here = BSIM4instances(model); here!= NULL;
              here = BSIM4nextInstance(here)) 
         {    pParam = here->pParam;
              capbd = here->BSIM4capbd;
              capbs = here->BSIM4capbs;
              cgso = here->BSIM4cgso;
              cgdo = here->BSIM4cgdo;
              cgbo = pParam->BSIM4cgbo;

              Csd = -(here->BSIM4cddb + here->BSIM4cgdb + here->BSIM4cbdb);
              Csg = -(here->BSIM4cdgb + here->BSIM4cggb + here->BSIM4cbgb);
              Css = -(here->BSIM4cdsb + here->BSIM4cgsb + here->BSIM4cbsb);

              if (here->BSIM4acnqsMod)
              {   T0 = omega * here->BSIM4taunet;
                  T1 = T0 * T0;
                  T2 = 1.0 / (1.0 + T1);
                  T3 = T0 * T2;

                  gmr = here->BSIM4gm * T2;
                  gmbsr = here->BSIM4gmbs * T2;
                  gdsr = here->BSIM4gds * T2;

                  gmi = -here->BSIM4gm * T3;
                  gmbsi = -here->BSIM4gmbs * T3;
                  gdsi = -here->BSIM4gds * T3;

                  Cddr = here->BSIM4cddb * T2;
                  Cdgr = here->BSIM4cdgb * T2;
                  Cdsr = here->BSIM4cdsb * T2;
                  Cdbr = -(Cddr + Cdgr + Cdsr);

          /* WDLiu: Cxyi mulitplied by jomega below, and actually to be of conductance */
                  Cddi = here->BSIM4cddb * T3 * omega;
                  Cdgi = here->BSIM4cdgb * T3 * omega;
                  Cdsi = here->BSIM4cdsb * T3 * omega;
                  Cdbi = -(Cddi + Cdgi + Cdsi);

                  Csdr = Csd * T2;
                  Csgr = Csg * T2;
                  Cssr = Css * T2;
                  Csbr = -(Csdr + Csgr + Cssr);

                  Csdi = Csd * T3 * omega;
                  Csgi = Csg * T3 * omega;
                  Cssi = Css * T3 * omega;
                  Csbi = -(Csdi + Csgi + Cssi);

                  Cgdr = -(Cddr + Csdr + here->BSIM4cbdb);
                  Cggr = -(Cdgr + Csgr + here->BSIM4cbgb);
                  Cgsr = -(Cdsr + Cssr + here->BSIM4cbsb);
                  Cgbr = -(Cgdr + Cggr + Cgsr);

                  Cgdi = -(Cddi + Csdi);
                  Cggi = -(Cdgi + Csgi);
                  Cgsi = -(Cdsi + Cssi);
                  Cgbi = -(Cgdi + Cggi + Cgsi);
              }
              else /* QS */
              {   gmr = here->BSIM4gm;
                  gmbsr = here->BSIM4gmbs;
                  gdsr = here->BSIM4gds;
                  gmi = gmbsi = gdsi = 0.0;

                  Cddr = here->BSIM4cddb;
                  Cdgr = here->BSIM4cdgb;
                  Cdsr = here->BSIM4cdsb;
                  Cdbr = -(Cddr + Cdgr + Cdsr);
                  Cddi = Cdgi = Cdsi = Cdbi = 0.0;

                  Csdr = Csd;
                  Csgr = Csg;
                  Cssr = Css;
                  Csbr = -(Csdr + Csgr + Cssr);
                  Csdi = Csgi = Cssi = Csbi = 0.0;

                  Cgdr = here->BSIM4cgdb;
                  Cggr = here->BSIM4cggb;
                  Cgsr = here->BSIM4cgsb;
                  Cgbr = -(Cgdr + Cggr + Cgsr);
                  Cgdi = Cggi = Cgsi = Cgbi = 0.0;
              }


              if (here->BSIM4mode >= 0)
              {   Gmr = gmr;
                  Gmbsr = gmbsr;
                  FwdSumr = Gmr + Gmbsr;
                  RevSumr = 0.0;
                  Gmi = gmi;
                  Gmbsi = gmbsi;
                  FwdSumi = Gmi + Gmbsi;
                  RevSumi = 0.0;

                  gbbdp = -(here->BSIM4gbds);
                  gbbsp = here->BSIM4gbds + here->BSIM4gbgs + here->BSIM4gbbs;
                  gbdpg = here->BSIM4gbgs;
                  gbdpdp = here->BSIM4gbds;
                  gbdpb = here->BSIM4gbbs;
                  gbdpsp = -(gbdpg + gbdpdp + gbdpb);

                  gbspdp = 0.0;
                  gbspg = 0.0;
                  gbspb = 0.0;
                  gbspsp = 0.0;

                  if (model->BSIM4igcMod)
                  {   gIstotg = here->BSIM4gIgsg + here->BSIM4gIgcsg;
                      gIstotd = here->BSIM4gIgcsd;
                      gIstots = here->BSIM4gIgss + here->BSIM4gIgcss;
                      gIstotb = here->BSIM4gIgcsb;

                      gIdtotg = here->BSIM4gIgdg + here->BSIM4gIgcdg;
                      gIdtotd = here->BSIM4gIgdd + here->BSIM4gIgcdd;
                      gIdtots = here->BSIM4gIgcds;
                      gIdtotb = here->BSIM4gIgcdb;
                  }
                  else
                  {   gIstotg = gIstotd = gIstots = gIstotb = 0.0;
                      gIdtotg = gIdtotd = gIdtots = gIdtotb = 0.0;
                  }

                  if (model->BSIM4igbMod)
                  {   gIbtotg = here->BSIM4gIgbg;
                      gIbtotd = here->BSIM4gIgbd;
                      gIbtots = here->BSIM4gIgbs;
                      gIbtotb = here->BSIM4gIgbb;
                  }
                  else
                      gIbtotg = gIbtotd = gIbtots = gIbtotb = 0.0;

                  if ((model->BSIM4igcMod != 0) || (model->BSIM4igbMod != 0))
                  {   gIgtotg = gIstotg + gIdtotg + gIbtotg;
                      gIgtotd = gIstotd + gIdtotd + gIbtotd ;
                      gIgtots = gIstots + gIdtots + gIbtots;
                      gIgtotb = gIstotb + gIdtotb + gIbtotb;
                  }
                  else
                      gIgtotg = gIgtotd = gIgtots = gIgtotb = 0.0;

                  if (here->BSIM4rgateMod == 2)
                      T0 = *(ckt->CKTstate0 + here->BSIM4vges)
                         - *(ckt->CKTstate0 + here->BSIM4vgs);
                  else if (here->BSIM4rgateMod == 3)
                      T0 = *(ckt->CKTstate0 + here->BSIM4vgms)
                         - *(ckt->CKTstate0 + here->BSIM4vgs);
                  if (here->BSIM4rgateMod > 1)
                  {   gcrgd = here->BSIM4gcrgd * T0;
                      gcrgg = here->BSIM4gcrgg * T0;
                      gcrgs = here->BSIM4gcrgs * T0;
                      gcrgb = here->BSIM4gcrgb * T0;
                      gcrgg -= here->BSIM4gcrg;
                      gcrg = here->BSIM4gcrg;
                  }
                  else
                      gcrg = gcrgd = gcrgg = gcrgs = gcrgb = 0.0;

                  if (here->BSIM4rgateMod == 3)
                  {   xcgmgmb = (cgdo + cgso + pParam->BSIM4cgbo) * omega;
                      xcgmdb = -cgdo * omega;
                      xcgmsb = -cgso * omega;
                      xcgmbb = -pParam->BSIM4cgbo * omega;

                      xcdgmb = xcgmdb;
                      xcsgmb = xcgmsb;
                      xcbgmb = xcgmbb;

                      xcggbr = Cggr * omega;
                      xcgdbr = Cgdr * omega;
                      xcgsbr = Cgsr * omega;
                      xcgbbr = -(xcggbr + xcgdbr + xcgsbr);

                      xcdgbr = Cdgr * omega;
                      xcsgbr = Csgr * omega;
                      xcbgb = here->BSIM4cbgb * omega;
                  }
                  else
                  {   xcggbr = (Cggr + cgdo + cgso + pParam->BSIM4cgbo ) * omega;
                      xcgdbr = (Cgdr - cgdo) * omega;
                      xcgsbr = (Cgsr - cgso) * omega;
                      xcgbbr = -(xcggbr + xcgdbr + xcgsbr);

                      xcdgbr = (Cdgr - cgdo) * omega;
                      xcsgbr = (Csgr - cgso) * omega;
                      xcbgb = (here->BSIM4cbgb - pParam->BSIM4cgbo) * omega;

                      xcdgmb = xcsgmb = xcbgmb = 0.0;
                  }
                  xcddbr = (Cddr + here->BSIM4capbd + cgdo) * omega;
                  xcdsbr = Cdsr * omega;
                  xcsdbr = Csdr * omega;
                  xcssbr = (here->BSIM4capbs + cgso + Cssr) * omega;

                  if (!here->BSIM4rbodyMod)
                  {   xcdbbr = -(xcdgbr + xcddbr + xcdsbr + xcdgmb);
                      xcsbbr = -(xcsgbr + xcsdbr + xcssbr + xcsgmb);

                      xcbdb = (here->BSIM4cbdb - here->BSIM4capbd) * omega;
                      xcbsb = (here->BSIM4cbsb - here->BSIM4capbs) * omega;
                      xcdbdb = 0.0;
                  }
                  else
                  {   xcdbbr = Cdbr * omega;
                      xcsbbr = -(xcsgbr + xcsdbr + xcssbr + xcsgmb)
                               + here->BSIM4capbs * omega;

                      xcbdb = here->BSIM4cbdb * omega;
                      xcbsb = here->BSIM4cbsb * omega;

                      xcdbdb = -here->BSIM4capbd * omega;
                      xcsbsb = -here->BSIM4capbs * omega;
                  }
                  xcbbb = -(xcbdb + xcbgb + xcbsb + xcbgmb);

                  xcdgbi = Cdgi;
                  xcsgbi = Csgi;
                  xcddbi = Cddi;
                  xcdsbi = Cdsi;
                  xcsdbi = Csdi;
                  xcssbi = Cssi;
                  xcdbbi = Cdbi;
                  xcsbbi = Csbi;
                  xcggbi = Cggi;
                  xcgdbi = Cgdi;
                  xcgsbi = Cgsi;
                  xcgbbi = Cgbi;
              }
              else /* Reverse mode */
              {   Gmr = -gmr;
                  Gmbsr = -gmbsr;
                  FwdSumr = 0.0;
                  RevSumr = -(Gmr + Gmbsr);
                  Gmi = -gmi;
                  Gmbsi = -gmbsi;
                  FwdSumi = 0.0;
                  RevSumi = -(Gmi + Gmbsi);

                  gbbsp = -(here->BSIM4gbds);
                  gbbdp = here->BSIM4gbds + here->BSIM4gbgs + here->BSIM4gbbs;

                  gbdpg = 0.0;
                  gbdpsp = 0.0;
                  gbdpb = 0.0;
                  gbdpdp = 0.0;

                  gbspg = here->BSIM4gbgs;
                  gbspsp = here->BSIM4gbds;
                  gbspb = here->BSIM4gbbs;
                  gbspdp = -(gbspg + gbspsp + gbspb);

                  if (model->BSIM4igcMod)
                  {   gIstotg = here->BSIM4gIgsg + here->BSIM4gIgcdg;
                      gIstotd = here->BSIM4gIgcds;
                      gIstots = here->BSIM4gIgss + here->BSIM4gIgcdd;
                      gIstotb = here->BSIM4gIgcdb;

                      gIdtotg = here->BSIM4gIgdg + here->BSIM4gIgcsg;
                      gIdtotd = here->BSIM4gIgdd + here->BSIM4gIgcss;
                      gIdtots = here->BSIM4gIgcsd;
                      gIdtotb = here->BSIM4gIgcsb;
                  }
                  else
                  {   gIstotg = gIstotd = gIstots = gIstotb = 0.0;
                      gIdtotg = gIdtotd = gIdtots = gIdtotb  = 0.0;
                  }

                  if (model->BSIM4igbMod)
                  {   gIbtotg = here->BSIM4gIgbg;
                      gIbtotd = here->BSIM4gIgbs;
                      gIbtots = here->BSIM4gIgbd;
                      gIbtotb = here->BSIM4gIgbb;
                  }
                  else
                      gIbtotg = gIbtotd = gIbtots = gIbtotb = 0.0;

                  if ((model->BSIM4igcMod != 0) || (model->BSIM4igbMod != 0))
                  {   gIgtotg = gIstotg + gIdtotg + gIbtotg;
                      gIgtotd = gIstotd + gIdtotd + gIbtotd ;
                      gIgtots = gIstots + gIdtots + gIbtots;
                      gIgtotb = gIstotb + gIdtotb + gIbtotb;
                  }
                  else
                      gIgtotg = gIgtotd = gIgtots = gIgtotb = 0.0;

                  if (here->BSIM4rgateMod == 2)
                      T0 = *(ckt->CKTstate0 + here->BSIM4vges)
                         - *(ckt->CKTstate0 + here->BSIM4vgs);
                  else if (here->BSIM4rgateMod == 3)
                      T0 = *(ckt->CKTstate0 + here->BSIM4vgms)
                         - *(ckt->CKTstate0 + here->BSIM4vgs);
                  if (here->BSIM4rgateMod > 1)
                  {   gcrgd = here->BSIM4gcrgs * T0;
                      gcrgg = here->BSIM4gcrgg * T0;
                      gcrgs = here->BSIM4gcrgd * T0;
                      gcrgb = here->BSIM4gcrgb * T0;
                      gcrgg -= here->BSIM4gcrg;
                      gcrg = here->BSIM4gcrg;
                  }
                  else
                      gcrg = gcrgd = gcrgg = gcrgs = gcrgb = 0.0;

                  if (here->BSIM4rgateMod == 3)
                  {   xcgmgmb = (cgdo + cgso + pParam->BSIM4cgbo) * omega;
                      xcgmdb = -cgdo * omega;
                      xcgmsb = -cgso * omega;
                      xcgmbb = -pParam->BSIM4cgbo * omega;

                      xcdgmb = xcgmdb;
                      xcsgmb = xcgmsb;
                      xcbgmb = xcgmbb;

                      xcggbr = Cggr * omega;
                      xcgdbr = Cgsr * omega;
                      xcgsbr = Cgdr * omega;
                      xcgbbr = -(xcggbr + xcgdbr + xcgsbr);

                      xcdgbr = Csgr * omega;
                      xcsgbr = Cdgr * omega;
                      xcbgb = here->BSIM4cbgb * omega;
                  }
                  else
                  {   xcggbr = (Cggr + cgdo + cgso + pParam->BSIM4cgbo ) * omega;
                      xcgdbr = (Cgsr - cgdo) * omega;
                      xcgsbr = (Cgdr - cgso) * omega;
                      xcgbbr = -(xcggbr + xcgdbr + xcgsbr);

                      xcdgbr = (Csgr - cgdo) * omega;
                      xcsgbr = (Cdgr - cgso) * omega;
                      xcbgb = (here->BSIM4cbgb - pParam->BSIM4cgbo) * omega;

                      xcdgmb = xcsgmb = xcbgmb = 0.0;
                  }
                  xcddbr = (here->BSIM4capbd + cgdo + Cssr) * omega;
                  xcdsbr = Csdr * omega;
                  xcsdbr = Cdsr * omega;
                  xcssbr = (Cddr + here->BSIM4capbs + cgso) * omega;

                  if (!here->BSIM4rbodyMod)
                  {   xcdbbr = -(xcdgbr + xcddbr + xcdsbr + xcdgmb);
                      xcsbbr = -(xcsgbr + xcsdbr + xcssbr + xcsgmb);

                      xcbdb = (here->BSIM4cbsb - here->BSIM4capbd) * omega;
                      xcbsb = (here->BSIM4cbdb - here->BSIM4capbs) * omega;
                      xcdbdb = 0.0;
                  }
                  else
                  {   xcdbbr = -(xcdgbr + xcddbr + xcdsbr + xcdgmb)
                             + here->BSIM4capbd * omega;
                      xcsbbr = Cdbr * omega;

                      xcbdb = here->BSIM4cbsb * omega;
                      xcbsb = here->BSIM4cbdb * omega;
                      xcdbdb = -here->BSIM4capbd * omega;
                      xcsbsb = -here->BSIM4capbs * omega;
                  }
                  xcbbb = -(xcbgb + xcbdb + xcbsb + xcbgmb);

                  xcdgbi = Csgi;
                  xcsgbi = Cdgi;
                  xcddbi = Cssi;
                  xcdsbi = Csdi;
                  xcsdbi = Cdsi;
                  xcssbi = Cddi;
                  xcdbbi = Csbi;
                  xcsbbi = Cdbi;
                  xcggbi = Cggi;
                  xcgdbi = Cgsi;
                  xcgsbi = Cgdi;
                  xcgbbi = Cgbi;
              }

              if (model->BSIM4rdsMod == 1)
              {   gstot = here->BSIM4gstot;
                  gstotd = here->BSIM4gstotd;
                  gstotg = here->BSIM4gstotg;
                  gstots = here->BSIM4gstots - gstot;
                  gstotb = here->BSIM4gstotb;

                  gdtot = here->BSIM4gdtot;
                  gdtotd = here->BSIM4gdtotd - gdtot;
                  gdtotg = here->BSIM4gdtotg;
                  gdtots = here->BSIM4gdtots;
                  gdtotb = here->BSIM4gdtotb;
              }
              else
              {   gstot = gstotd = gstotg = gstots = gstotb = 0.0;
                  gdtot = gdtotd = gdtotg = gdtots = gdtotb = 0.0;
              }


              /*
               * Loading AC matrix
               */
              m = here->BSIM4m;
              mult_i = here->BSIM4mult_i * here->BSIM4m;
              mult_q = here->BSIM4mult_q * here->BSIM4m;

              if (!model->BSIM4rdsMod)
              {   gdpr = here->BSIM4drainConductance;
                  gspr = here->BSIM4sourceConductance;
              }
              else
                  gdpr = gspr = 0.0;

              if (!here->BSIM4rbodyMod)
              {   gjbd = here->BSIM4gbd;
                  gjbs = here->BSIM4gbs;
              }
              else
                  gjbd = gjbs = 0.0;

              geltd = here->BSIM4grgeltd;

              if (here->BSIM4rgateMod == 1)
              {   mat.add(here->BSIM4GEgePtr, mult_i * geltd);
                  mat.add(here->BSIM4GPgePtr, -(mult_i * geltd));
                  mat.add(here->BSIM4GEgpPtr, -(mult_i * geltd));

                  mat.add_imag(here->BSIM4GPgpPtr, mult_q * xcggbr);
                  mat.add(here->BSIM4GPgpPtr, mult_i * (geltd + gIgtotg) + mult_q * xcggbi);
                  mat.add_imag(here->BSIM4GPdpPtr, mult_q * xcgdbr);
                  mat.add(here->BSIM4GPdpPtr, mult_q * xcgdbi + mult_i * gIgtotd);
                  mat.add_imag(here->BSIM4GPspPtr, mult_q * xcgsbr);
                  mat.add(here->BSIM4GPspPtr, mult_q * xcgsbi + mult_i * gIgtots);
                  mat.add_imag(here->BSIM4GPbpPtr, mult_q * xcgbbr);
                  mat.add(here->BSIM4GPbpPtr, mult_q * xcgbbi + mult_i * gIgtotb);
              } /* WDLiu: gcrg already subtracted from all gcrgg below */
              else if (here->BSIM4rgateMod == 2)
              {   mat.add(here->BSIM4GEgePtr, mult_i * gcrg);
                  mat.add(here->BSIM4GEgpPtr, mult_i * gcrgg);
                  mat.add(here->BSIM4GEdpPtr, mult_i * gcrgd);
                  mat.add(here->BSIM4GEspPtr, mult_i * gcrgs);
                  mat.add(here->BSIM4GEbpPtr, mult_i * gcrgb);

                  mat.add(here->BSIM4GPgePtr, -(mult_i * gcrg));
                  mat.add_imag(here->BSIM4GPgpPtr, mult_q * xcggbr);
                  mat.add(here->BSIM4GPgpPtr, -(mult_i * (gcrgg - gIgtotg) - mult_q * xcggbi));
                  mat.add_imag(here->BSIM4GPdpPtr, mult_q * xcgdbr);
                  mat.add(here->BSIM4GPdpPtr, -(mult_i * (gcrgd - gIgtotd) - mult_q * xcgdbi));
                  mat.add_imag(here->BSIM4GPspPtr, mult_q * xcgsbr);
                  mat.add(here->BSIM4GPspPtr, -(mult_i * (gcrgs - gIgtots) - mult_q * xcgsbi));
                  mat.add_imag(here->BSIM4GPbpPtr, mult_q * xcgbbr);
                  mat.add(here->BSIM4GPbpPtr, -(mult_i * (gcrgb - gIgtotb) - mult_q * xcgbbi));
              }
              else if (here->BSIM4rgateMod == 3)
              {   mat.add(here->BSIM4GEgePtr, mult_i * geltd);
                  mat.add(here->BSIM4GEgmPtr, -(mult_i * geltd));
                  mat.add(here->BSIM4GMgePtr, -(mult_i * geltd));
                  mat.add(here->BSIM4GMgmPtr, mult_i * (geltd + gcrg));
                  mat.add_imag(here->BSIM4GMgmPtr, mult_q * xcgmgmb);

                  mat.add(here->BSIM4GMdpPtr, mult_i * gcrgd);
                  mat.add_imag(here->BSIM4GMdpPtr, mult_q * xcgmdb);
                  mat.add(here->BSIM4GMgpPtr, mult_i * gcrgg);
                  mat.add(here->BSIM4GMspPtr, mult_i * gcrgs);
                  mat.add_imag(here->BSIM4GMspPtr, mult_q * xcgmsb);
                  mat.add(here->BSIM4GMbpPtr, mult_i * gcrgb);
                  mat.add_imag(here->BSIM4GMbpPtr, mult_q * xcgmbb);

                  mat.add_imag(here->BSIM4DPgmPtr, mult_q * xcdgmb);
                  mat.add(here->BSIM4GPgmPtr, -(mult_i * gcrg));
                  mat.add_imag(here->BSIM4SPgmPtr, mult_q * xcsgmb);
                  mat.add_imag(here->BSIM4BPgmPtr, mult_q * xcbgmb);

                  mat.add(here->BSIM4GPgpPtr, -(mult_i * (gcrgg - gIgtotg) - mult_q * xcggbi));
                  mat.add_imag(here->BSIM4GPgpPtr, mult_q * xcggbr);
                  mat.add(here->BSIM4GPdpPtr, -(mult_i * (gcrgd - gIgtotd) - mult_q * xcgdbi));
                  mat.add_imag(here->BSIM4GPdpPtr, mult_q * xcgdbr);
                  mat.add(here->BSIM4GPspPtr, -(mult_i * (gcrgs - gIgtots) - mult_q * xcgsbi));
                  mat.add_imag(here->BSIM4GPspPtr, mult_q * xcgsbr);
                  mat.add(here->BSIM4GPbpPtr, -(mult_i * (gcrgb - gIgtotb) - mult_q * xcgbbi));
                  mat.add_imag(here->BSIM4GPbpPtr, mult_q * xcgbbr);
              }
              else
              {   mat.add_imag(here->BSIM4GPgpPtr, mult_q * xcggbr);
                  mat.add(here->BSIM4GPgpPtr, mult_q * xcggbi + mult_i * gIgtotg);
                  mat.add_imag(here->BSIM4GPdpPtr, mult_q * xcgdbr);
                  mat.add(here->BSIM4GPdpPtr, mult_q * xcgdbi + mult_i * gIgtotd);
                  mat.add_imag(here->BSIM4GPspPtr, mult_q * xcgsbr);
                  mat.add(here->BSIM4GPspPtr, mult_q * xcgsbi + mult_i * gIgtots);
                  mat.add_imag(here->BSIM4GPbpPtr, mult_q * xcgbbr);
                  mat.add(here->BSIM4GPbpPtr, mult_q * xcgbbi + mult_i * gIgtotb);
              }

              if (model->BSIM4rdsMod)
              {   mat.add(here->BSIM4DgpPtr, mult_i * gdtotg);
                  mat.add(here->BSIM4DspPtr, mult_i * gdtots);
                  mat.add(here->BSIM4DbpPtr, mult_i * gdtotb);
                  mat.add(here->BSIM4SdpPtr, mult_i * gstotd);
                  mat.add(here->BSIM4SgpPtr, mult_i * gstotg);
                  mat.add(here->BSIM4SbpPtr, mult_i * gstotb);
              }

              mat.add_imag(here->BSIM4DPdpPtr, mult_q * xcddbr + mult_i * (gdsi + RevSumi));
              mat.add(here->BSIM4DPdpPtr, + mult_i * (gdpr + gdsr + here->BSIM4gbd
                     - gdtotd + RevSumr + gbdpdp - gIdtotd) + mult_q * xcddbi);
              mat.add(here->BSIM4DPdPtr, -(mult_i * (gdpr + gdtot)));
              mat.add_imag(here->BSIM4DPgpPtr, mult_q * xcdgbr + mult_i * Gmi);
              mat.add(here->BSIM4DPgpPtr, mult_i * (Gmr - gdtotg + gbdpg - gIdtotg) + mult_q * xcdgbi);
              mat.add_imag(here->BSIM4DPspPtr, mult_q * xcdsbr - mult_i * (gdsi + FwdSumi));
              mat.add(here->BSIM4DPspPtr, -(mult_i * (gdsr + FwdSumr + gdtots - gbdpsp + gIdtots) - mult_q * xcdsbi));
              mat.add_imag(here->BSIM4DPbpPtr, mult_q * xcdbbr + mult_i * Gmbsi);
              mat.add(here->BSIM4DPbpPtr, -(mult_i * (gjbd + gdtotb - Gmbsr - gbdpb + gIdtotb) - mult_q * xcdbbi));

              mat.add(here->BSIM4DdpPtr, -(mult_i * (gdpr - gdtotd)));
              mat.add(here->BSIM4DdPtr, mult_i * (gdpr + gdtot));

              mat.add_imag(here->BSIM4SPdpPtr, mult_q * xcsdbr - mult_i * (gdsi + RevSumi));
              mat.add(here->BSIM4SPdpPtr, -(mult_i * (gdsr + gstotd + RevSumr - gbspdp + gIstotd) - mult_q * xcsdbi));
              mat.add_imag(here->BSIM4SPgpPtr, mult_q * xcsgbr - mult_i * Gmi);
              mat.add(here->BSIM4SPgpPtr, -(mult_i * (Gmr + gstotg - gbspg + gIstotg) - mult_q * xcsgbi));
              mat.add_imag(here->BSIM4SPspPtr, mult_q * xcssbr + mult_i * (gdsi + FwdSumi));
              mat.add(here->BSIM4SPspPtr, mult_i * (gspr + gdsr + here->BSIM4gbs
                     - gstots + FwdSumr + gbspsp - gIstots) + mult_q * xcssbi);
              mat.add(here->BSIM4SPsPtr, -(mult_i * (gspr + gstot)));
              mat.add_imag(here->BSIM4SPbpPtr, mult_q * xcsbbr - mult_i * Gmbsi);
              mat.add(here->BSIM4SPbpPtr, -(mult_i * (gjbs + gstotb + Gmbsr - gbspb + gIstotb) - mult_q * xcsbbi));

              mat.add(here->BSIM4SspPtr, -(mult_i * (gspr - gstots)));
              mat.add(here->BSIM4SsPtr, mult_i * (gspr + gstot));

              mat.add_imag(here->BSIM4BPdpPtr, mult_q * xcbdb);
              mat.add(here->BSIM4BPdpPtr, -(mult_i * (gjbd - gbbdp + gIbtotd)));
              mat.add_imag(here->BSIM4BPgpPtr, mult_q * xcbgb);
              mat.add(here->BSIM4BPgpPtr, -(mult_i * (here->BSIM4gbgs + gIbtotg)));
              mat.add_imag(here->BSIM4BPspPtr, mult_q * xcbsb);
              mat.add(here->BSIM4BPspPtr, -(mult_i * (gjbs - gbbsp + gIbtots)));
              mat.add_imag(here->BSIM4BPbpPtr, mult_q * xcbbb);
              mat.add(here->BSIM4BPbpPtr, mult_i * (gjbd + gjbs - here->BSIM4gbbs
                     - gIbtotb));
              ggidld = here->BSIM4ggidld;
              ggidlg = here->BSIM4ggidlg;
              ggidlb = here->BSIM4ggidlb;
              ggislg = here->BSIM4ggislg;
              ggisls = here->BSIM4ggisls;
              ggislb = here->BSIM4ggislb;

              /* stamp gidl */
              mat.add(here->BSIM4DPdpPtr, mult_i * ggidld);
              mat.add(here->BSIM4DPgpPtr, mult_i * ggidlg);
              mat.add(here->BSIM4DPspPtr, -(mult_i * ((ggidlg + ggidld) + ggidlb)));
              mat.add(here->BSIM4DPbpPtr, mult_i * ggidlb);
              mat.add(here->BSIM4BPdpPtr, -(mult_i * ggidld));
              mat.add(here->BSIM4BPgpPtr, -(mult_i * ggidlg));
              mat.add(here->BSIM4BPspPtr, mult_i * ((ggidlg + ggidld) + ggidlb));
              mat.add(here->BSIM4BPbpPtr, -(mult_i * ggidlb));
               /* stamp gisl */
              mat.add(here->BSIM4SPdpPtr, -(mult_i * ((ggisls + ggislg) + ggislb)));
              mat.add(here->BSIM4SPgpPtr, mult_i * ggislg);
              mat.add(here->BSIM4SPspPtr, mult_i * ggisls);
              mat.add(here->BSIM4SPbpPtr, mult_i * ggislb);
              mat.add(here->BSIM4BPdpPtr, mult_i * ((ggislg + ggisls) + ggislb));
              mat.add(here->BSIM4BPgpPtr, -(mult_i * ggislg));
              mat.add(here->BSIM4BPspPtr, -(mult_i * ggisls));
              mat.add(here->BSIM4BPbpPtr, -(mult_i * ggislb));

              if (here->BSIM4rbodyMod)
              {   mat.add_imag(here->BSIM4DPdbPtr, mult_q * xcdbdb);
                  mat.add(here->BSIM4DPdbPtr, -(mult_i * here->BSIM4gbd));
                  mat.add_imag(here->BSIM4SPsbPtr, mult_q * xcsbsb);
                  mat.add(here->BSIM4SPsbPtr, -(mult_i * here->BSIM4gbs));

                  mat.add_imag(here->BSIM4DBdpPtr, mult_q * xcdbdb);
                  mat.add(here->BSIM4DBdpPtr, -(mult_i * here->BSIM4gbd));
                  mat.add_imag(here->BSIM4DBdbPtr, -(mult_q * xcdbdb));
                  mat.add(here->BSIM4DBdbPtr, mult_i * (here->BSIM4gbd + here->BSIM4grbpd
                                          + here->BSIM4grbdb));
                  mat.add(here->BSIM4DBbpPtr, -(mult_i * here->BSIM4grbpd));
                  mat.add(here->BSIM4DBbPtr, -(mult_i * here->BSIM4grbdb));

                  mat.add(here->BSIM4BPdbPtr, -(mult_i * here->BSIM4grbpd));
                  mat.add(here->BSIM4BPbPtr, -(mult_i * here->BSIM4grbpb));
                  mat.add(here->BSIM4BPsbPtr, -(mult_i * here->BSIM4grbps));
                  mat.add(here->BSIM4BPbpPtr, mult_i * (here->BSIM4grbpd + here->BSIM4grbps
                      + here->BSIM4grbpb));
          /* WDLiu: (-here->BSIM4gbbs) already added to BPbpPtr */

                  mat.add_imag(here->BSIM4SBspPtr, mult_q * xcsbsb);
                  mat.add(here->BSIM4SBspPtr, -(mult_i * here->BSIM4gbs));
                  mat.add(here->BSIM4SBbpPtr, -(mult_i * here->BSIM4grbps));
                  mat.add(here->BSIM4SBbPtr, -(mult_i * here->BSIM4grbsb));
                  mat.add_imag(here->BSIM4SBsbPtr, -(mult_q * xcsbsb));
                  mat.add(here->BSIM4SBsbPtr, mult_i * (here->BSIM4gbs
                      + here->BSIM4grbps + here->BSIM4grbsb));

                  mat.add(here->BSIM4BdbPtr, -(mult_i * here->BSIM4grbdb));
                  mat.add(here->BSIM4BbpPtr, -(mult_i * here->BSIM4grbpb));
                  mat.add(here->BSIM4BsbPtr, -(mult_i * here->BSIM4grbsb));
                  mat.add(here->BSIM4BbPtr, mult_i * (here->BSIM4grbsb + here->BSIM4grbdb
                                        + here->BSIM4grbpb));
              }


       /*
        * WDLiu: The internal charge node generated for transient NQS is not needed for
        *        AC NQS. The following is not doing a real job, but we have to keep it;
        *        otherwise a singular AC NQS matrix may occur if the transient NQS is on.
        *        The charge node is isolated from the instance.
        */
           if (here->BSIM4trnqsMod)
           {   mat.add(here->BSIM4QqPtr, m * 1.0);
               mat.add(here->BSIM4QgpPtr, 0.0);
               mat.add(here->BSIM4QdpPtr, 0.0);
               mat.add(here->BSIM4QspPtr, 0.0);
               mat.add(here->BSIM4QbpPtr, 0.0);

               mat.add(here->BSIM4DPqPtr, 0.0);
               mat.add(here->BSIM4SPqPtr, 0.0);
               mat.add(here->BSIM4GPqPtr, 0.0);
           }
         }
    }
    return 0;
}

} // namespace neospice::bsim4
