/**********
 * Copyright 1990 Regents of the University of California. All rights reserved.
 * File: b3v1acld.c
 * Author: 1995 Min-Chie Jeng and Mansun Chan. 
 * Modified by Paolo Nenzi 2002
 **********/

/* 
 * Release Notes: 
 * BSIM3v3.1,   Released by yuhua  96/12/08
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim3v1/bsim3v1_def.hpp"
#include "devices/bsim3v1/bsim3v1_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim3v1 {

using namespace Shim;

int
BSIM3v1acLoad (BSIM3v1Model * inModel, Shim::Ckt * ckt)
{
auto &mat = *ckt->acmat;
  BSIM3v1Model *model = inModel;
  BSIM3v1Instance *here;
  double xcggb, xcgdb, xcgsb, xcbgb, xcbdb, xcbsb, xcddb, xcssb, xcdgb;
  double gdpr, gspr, gds, gbd, gbs, capbd, capbs, xcsgb, xcdsb, xcsdb;
  double cggb, cgdb, cgsb, cbgb, cbdb, cbsb, cddb, cdgb, cdsb, omega;
  double GSoverlapCap, GDoverlapCap, GBoverlapCap, FwdSum, RevSum, Gm, Gmbs;

  double dxpart, sxpart, cqgb, cqdb, cqsb, cqbb, xcqgb, xcqdb, xcqsb, xcqbb;

  double m;

  omega = ckt->CKTomega;
  for (; model != NULL; model = BSIM3v1nextModel(model))
    {


      for (here = BSIM3v1instances(model); here != NULL;
	   here = BSIM3v1nextInstance(here))
	{
	  if (here->BSIM3v1mode >= 0)
	    {
	      Gm = here->BSIM3v1gm;
	      Gmbs = here->BSIM3v1gmbs;
	      FwdSum = Gm + Gmbs;
	      RevSum = 0.0;
	      cggb = here->BSIM3v1cggb;
	      cgsb = here->BSIM3v1cgsb;
	      cgdb = here->BSIM3v1cgdb;

	      cbgb = here->BSIM3v1cbgb;
	      cbsb = here->BSIM3v1cbsb;
	      cbdb = here->BSIM3v1cbdb;

	      cdgb = here->BSIM3v1cdgb;
	      cdsb = here->BSIM3v1cdsb;
	      cddb = here->BSIM3v1cddb;

	      cqgb = here->BSIM3v1cqgb;
	      cqdb = here->BSIM3v1cqdb;
	      cqsb = here->BSIM3v1cqsb;
	      cqbb = here->BSIM3v1cqbb;
	      sxpart = 0.6;
	      dxpart = 0.4;

	    }
	  else
	    {
	      Gm = -here->BSIM3v1gm;
	      Gmbs = -here->BSIM3v1gmbs;
	      FwdSum = 0.0;
	      RevSum = -Gm - Gmbs;
	      cggb = here->BSIM3v1cggb;
	      cgsb = here->BSIM3v1cgdb;
	      cgdb = here->BSIM3v1cgsb;

	      cbgb = here->BSIM3v1cbgb;
	      cbsb = here->BSIM3v1cbdb;
	      cbdb = here->BSIM3v1cbsb;

	      cdgb = -(here->BSIM3v1cdgb + cggb + cbgb);
	      cdsb = -(here->BSIM3v1cddb + cgsb + cbsb);
	      cddb = -(here->BSIM3v1cdsb + cgdb + cbdb);

	      cqgb = here->BSIM3v1cqgb;
	      cqdb = here->BSIM3v1cqsb;
	      cqsb = here->BSIM3v1cqdb;
	      cqbb = here->BSIM3v1cqbb;
	      sxpart = 0.4;
	      dxpart = 0.6;
	    }

	  gdpr = here->BSIM3v1drainConductance;
	  gspr = here->BSIM3v1sourceConductance;
	  gds = here->BSIM3v1gds;
	  gbd = here->BSIM3v1gbd;
	  gbs = here->BSIM3v1gbs;
	  capbd = here->BSIM3v1capbd;
	  capbs = here->BSIM3v1capbs;

	  GSoverlapCap = here->BSIM3v1cgso;
	  GDoverlapCap = here->BSIM3v1cgdo;
	  GBoverlapCap = here->pParam->BSIM3v1cgbo;

	  xcdgb = (cdgb - GDoverlapCap) * omega;
	  xcddb = (cddb + capbd + GDoverlapCap) * omega;
	  xcdsb = cdsb * omega;
	  xcsgb = -(cggb + cbgb + cdgb + GSoverlapCap) * omega;
	  xcsdb = -(cgdb + cbdb + cddb) * omega;
	  xcssb = (capbs + GSoverlapCap - (cgsb + cbsb + cdsb)) * omega;
	  xcggb = (cggb + GDoverlapCap + GSoverlapCap + GBoverlapCap) * omega;
	  xcgdb = (cgdb - GDoverlapCap) * omega;
	  xcgsb = (cgsb - GSoverlapCap) * omega;
	  xcbgb = (cbgb - GBoverlapCap) * omega;
	  xcbdb = (cbdb - capbd) * omega;
	  xcbsb = (cbsb - capbs) * omega;
	  xcqgb = cqgb * omega;
	  xcqdb = cqdb * omega;
	  xcqsb = cqsb * omega;
	  xcqbb = cqbb * omega;

	  m = here->BSIM3v1m;

	  mat.add_imag(here->BSIM3v1GgPtr, m * xcggb);
	  mat.add_imag(here->BSIM3v1BbPtr, -(m * (xcbgb + xcbdb + xcbsb)));
	  mat.add_imag(here->BSIM3v1DPdpPtr, m * xcddb);
	  mat.add_imag(here->BSIM3v1SPspPtr, m * xcssb);
	  mat.add_imag(here->BSIM3v1GbPtr, -(m * (xcggb + xcgdb + xcgsb)));
	  mat.add_imag(here->BSIM3v1GdpPtr, m * xcgdb);
	  mat.add_imag(here->BSIM3v1GspPtr, m * xcgsb);
	  mat.add_imag(here->BSIM3v1BgPtr, m * xcbgb);
	  mat.add_imag(here->BSIM3v1BdpPtr, m * xcbdb);
	  mat.add_imag(here->BSIM3v1BspPtr, m * xcbsb);
	  mat.add_imag(here->BSIM3v1DPgPtr, m * xcdgb);
	  mat.add_imag(here->BSIM3v1DPbPtr, -(m * (xcdgb + xcddb + xcdsb)));
	  mat.add_imag(here->BSIM3v1DPspPtr, m * xcdsb);
	  mat.add_imag(here->BSIM3v1SPgPtr, m * xcsgb);
	  mat.add_imag(here->BSIM3v1SPbPtr, -(m * (xcsgb + xcsdb + xcssb)));
	  mat.add_imag(here->BSIM3v1SPdpPtr, m * xcsdb);

	  mat.add_imag(here->BSIM3v1QqPtr, m * omega);

	  mat.add_imag(here->BSIM3v1QgPtr, -(m * xcqgb));
	  mat.add_imag(here->BSIM3v1QdpPtr, -(m * xcqdb));
	  mat.add_imag(here->BSIM3v1QspPtr, -(m * xcqsb));
	  mat.add_imag(here->BSIM3v1QbPtr, -(m * xcqbb));


	  mat.add(here->BSIM3v1DdPtr, m * gdpr);
	  mat.add(here->BSIM3v1SsPtr, m * gspr);
	  mat.add(here->BSIM3v1BbPtr, m * (gbd + gbs));
	  mat.add(here->BSIM3v1DPdpPtr, m * (gdpr + gds + gbd + RevSum + dxpart * here->BSIM3v1gtd));
	  mat.add(here->BSIM3v1SPspPtr, m * (gspr + gds + gbs + FwdSum + sxpart * here->BSIM3v1gts));
	  mat.add(here->BSIM3v1DdpPtr, -(m * gdpr));
	  mat.add(here->BSIM3v1SspPtr, -(m * gspr));
	  mat.add(here->BSIM3v1BdpPtr, -(m * gbd));
	  mat.add(here->BSIM3v1BspPtr, -(m * gbs));
	  mat.add(here->BSIM3v1DPdPtr, -(m * gdpr));
	  mat.add(here->BSIM3v1DPgPtr, m * (Gm + dxpart * here->BSIM3v1gtg));
	  mat.add(here->BSIM3v1DPbPtr, -(m * (gbd - Gmbs - dxpart * here->BSIM3v1gtb)));
	  mat.add(here->BSIM3v1DPspPtr, -(m * (gds + FwdSum - dxpart * here->BSIM3v1gts)));
	  mat.add(here->BSIM3v1SPgPtr, -(m * (Gm - sxpart * here->BSIM3v1gtg)));
	  mat.add(here->BSIM3v1SPsPtr, -(m * gspr));
	  mat.add(here->BSIM3v1SPbPtr, -(m * (gbs + Gmbs - sxpart * here->BSIM3v1gtg)));
	  mat.add(here->BSIM3v1SPdpPtr, -(m * (gds + RevSum - sxpart * here->BSIM3v1gtd)));
	  mat.add(here->BSIM3v1GgPtr, -(m * here->BSIM3v1gtg));
	  mat.add(here->BSIM3v1GbPtr, -(m * here->BSIM3v1gtb));
	  mat.add(here->BSIM3v1GdpPtr, -(m * here->BSIM3v1gtd));
	  mat.add(here->BSIM3v1GspPtr, -(m * here->BSIM3v1gts));

	  mat.add(here->BSIM3v1QqPtr, m * here->BSIM3v1gtau);

	  mat.add(here->BSIM3v1DPqPtr, m * dxpart * here->BSIM3v1gtau);
	  mat.add(here->BSIM3v1SPqPtr, m * sxpart * here->BSIM3v1gtau);
	  mat.add(here->BSIM3v1GqPtr, -(m * here->BSIM3v1gtau));

	  mat.add(here->BSIM3v1QgPtr, m * here->BSIM3v1gtg);
	  mat.add(here->BSIM3v1QdpPtr, m * here->BSIM3v1gtd);
	  mat.add(here->BSIM3v1QspPtr, m * here->BSIM3v1gts);
	  mat.add(here->BSIM3v1QbPtr, m * here->BSIM3v1gtb);

	}
    }
  return 0;
}

} // namespace neospice::bsim3v1
