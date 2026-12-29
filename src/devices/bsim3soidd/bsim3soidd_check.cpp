/**********
Copyright 1999 Regents of the University of California.  All rights reserved.
Author: 1998 Samuel Fung, Dennis Sinitsky and Stephen Tang
File: b3soiddcheck.c          98/5/01
Modified by Paolo Nenzi 2002
**********/

/*
 * Revision 2.1  99/9/27 Pin Su
 * BSIMDD2.1 release
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/bsim3soidd/bsim3soidd_def.hpp"
#include "devices/bsim3soidd/bsim3soidd_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::bsim3soidd {

using namespace Shim;

int
B3SOIDDcheckModel(B3SOIDDModel *model, B3SOIDDInstance *here, Shim::Ckt *ckt)
{
struct b3soiddSizeDependParam *pParam;
int Fatal_Flag = 0;

    NG_IGNORE(ckt);


    {   pParam = here->pParam;
	fprintf(stderr, "B3SOI(DD)V2.1 Parameter Check\n");
	fprintf(stderr, "Model = %s\n", model->B3SOIDDmodName);
	fprintf(stderr, "W = %g, L = %g\n, M = %g\n", here->B3SOIDDw,
	        here->B3SOIDDl, here->B3SOIDDm);


            if (pParam->B3SOIDDnlx < -pParam->B3SOIDDleff)
	    {   fprintf(stderr, "Fatal: Nlx = %g is less than -Leff.\n",
			pParam->B3SOIDDnlx);

		Fatal_Flag = 1;
            }

	if (model->B3SOIDDtox <= 0.0)
	{   fprintf(stderr, "Fatal: Tox = %g is not positive.\n",
		    model->B3SOIDDtox);

	    Fatal_Flag = 1;
	}

	if (model->B3SOIDDtbox <= 0.0)
	{   fprintf(stderr, "Fatal: Tbox = %g is not positive.\n",
		    model->B3SOIDDtbox);

	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIDDnpeak <= 0.0)
	{   fprintf(stderr, "Fatal: Nch = %g is not positive.\n",
		    pParam->B3SOIDDnpeak);

	    Fatal_Flag = 1;
	}
	if (pParam->B3SOIDDngate < 0.0)
	{   fprintf(stderr, "Fatal: Ngate = %g is not positive.\n",
		    pParam->B3SOIDDngate);

	    Fatal_Flag = 1;
	}
	if (pParam->B3SOIDDngate > 1.e25)
	{   fprintf(stderr, "Fatal: Ngate = %g is too high.\n",
		    pParam->B3SOIDDngate);

	    Fatal_Flag = 1;
	}

	if (model->B3SOIDDdvbd1 < 0.0)
	{   fprintf(stderr, "Fatal: Dvbd1 = %g is negative.\n",
		    model->B3SOIDDdvbd1);

	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIDDdvt1 < 0.0)
	{   fprintf(stderr, "Fatal: Dvt1 = %g is negative.\n",
		    pParam->B3SOIDDdvt1);

	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIDDdvt1w < 0.0)
	{   fprintf(stderr, "Fatal: Dvt1w = %g is negative.\n",
		    pParam->B3SOIDDdvt1w);

	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIDDw0 == -pParam->B3SOIDDweff)
	{   fprintf(stderr, "Fatal: (W0 + Weff) = 0 cauing divided-by-zero.\n");

	    Fatal_Flag = 1;
        }

	if (pParam->B3SOIDDdsub < 0.0)
	{   fprintf(stderr, "Fatal: Dsub = %g is negative.\n", pParam->B3SOIDDdsub);

	    Fatal_Flag = 1;
	}
	if (pParam->B3SOIDDb1 == -pParam->B3SOIDDweff)
	{   fprintf(stderr, "Fatal: (B1 + Weff) = 0 causing divided-by-zero.\n");

	    Fatal_Flag = 1;
        }
        if (pParam->B3SOIDDu0temp <= 0.0)
	{   fprintf(stderr, "Fatal: u0 at current temperature = %g is not positive.\n", pParam->B3SOIDDu0temp);

	    Fatal_Flag = 1;
        }

/* Check delta parameter */
        if (pParam->B3SOIDDdelta < 0.0)
	{   fprintf(stderr, "Fatal: Delta = %g is less than zero.\n",
		    pParam->B3SOIDDdelta);

	    Fatal_Flag = 1;
        }

	if (pParam->B3SOIDDvsattemp <= 0.0)
	{   fprintf(stderr, "Fatal: Vsat at current temperature = %g is not positive.\n", pParam->B3SOIDDvsattemp);

	    Fatal_Flag = 1;
	}
/* Check Rout parameters */
	if (pParam->B3SOIDDpclm <= 0.0)
	{   fprintf(stderr, "Fatal: Pclm = %g is not positive.\n", pParam->B3SOIDDpclm);

	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIDDdrout < 0.0)
	{   fprintf(stderr, "Fatal: Drout = %g is negative.\n", pParam->B3SOIDDdrout);

	    Fatal_Flag = 1;
	}
      if ( model->B3SOIDDunitLengthGateSidewallJctCap > 0.0)
      {
	if (here->B3SOIDDdrainPerimeter < pParam->B3SOIDDweff)
	{   fprintf(stderr, "Warning: Pd = %g is less than W.\n",
		    here->B3SOIDDdrainPerimeter);

            here->B3SOIDDdrainPerimeter =pParam->B3SOIDDweff;
	}
	if (here->B3SOIDDsourcePerimeter < pParam->B3SOIDDweff)
	{   fprintf(stderr, "Warning: Ps = %g is less than W.\n",
		    here->B3SOIDDsourcePerimeter);

            here->B3SOIDDsourcePerimeter =pParam->B3SOIDDweff;
	}
      }
/* Check capacitance parameters */
        if (pParam->B3SOIDDclc < 0.0)
	{   fprintf(stderr, "Fatal: Clc = %g is negative.\n", pParam->B3SOIDDclc);

	    Fatal_Flag = 1;
        }
      if (model->B3SOIDDparamChk ==1)
      {
/* Check L and W parameters */
	if (pParam->B3SOIDDleff <= 5.0e-8)
	{   fprintf(stderr, "Warning: Leff = %g may be too small.\n",
	            pParam->B3SOIDDleff);

	}

	if (pParam->B3SOIDDleffCV <= 5.0e-8)
	{   fprintf(stderr, "Warning: Leff for CV = %g may be too small.\n",
		    pParam->B3SOIDDleffCV);

	}

        if (pParam->B3SOIDDweff <= 1.0e-7)
	{   fprintf(stderr, "Warning: Weff = %g may be too small.\n",
		    pParam->B3SOIDDweff);

	}

	if (pParam->B3SOIDDweffCV <= 1.0e-7)
	{   fprintf(stderr, "Warning: Weff for CV = %g may be too small.\n",
		    pParam->B3SOIDDweffCV);

	}

/* Check threshold voltage parameters */
	if (pParam->B3SOIDDnlx < 0.0)
	{   fprintf(stderr, "Warning: Nlx = %g is negative.\n", pParam->B3SOIDDnlx);

        }
	if (model->B3SOIDDtox < 1.0e-9)
	{   fprintf(stderr, "Warning: Tox = %g is less than 10A.\n",
	            model->B3SOIDDtox);

        }

        if (pParam->B3SOIDDnpeak <= 1.0e15)
	{   fprintf(stderr, "Warning: Nch = %g may be too small.\n",
	            pParam->B3SOIDDnpeak);

	}
	else if (pParam->B3SOIDDnpeak >= 1.0e21)
	{   fprintf(stderr, "Warning: Nch = %g may be too large.\n",
	            pParam->B3SOIDDnpeak);

	}

	if (fabs(pParam->B3SOIDDnsub) >= 1.0e21)
	{   fprintf(stderr, "Warning: Nsub = %g may be too large.\n",
	            pParam->B3SOIDDnsub);

	}

	if ((pParam->B3SOIDDngate > 0.0) &&
	    (pParam->B3SOIDDngate <= 1.e18))
	{   fprintf(stderr, "Warning: Ngate = %g is less than 1.E18cm^-3.\n",
	            pParam->B3SOIDDngate);

	}

        if (model->B3SOIDDdvbd0 < 0.0)
	{   fprintf(stderr, "Warning: Dvbd0 = %g is negative.\n",
		    model->B3SOIDDdvbd0);

	}

        if (pParam->B3SOIDDdvt0 < 0.0)
	{   fprintf(stderr, "Warning: Dvt0 = %g is negative.\n",
		    pParam->B3SOIDDdvt0);

	}

	if (fabs(1.0e-6 / (pParam->B3SOIDDw0 + pParam->B3SOIDDweff)) > 10.0)
	{   fprintf(stderr, "Warning: (W0 + Weff) may be too small.\n");

        }

/* Check subthreshold parameters */
	if (pParam->B3SOIDDnfactor < 0.0)
	{   fprintf(stderr, "Warning: Nfactor = %g is negative.\n",
		    pParam->B3SOIDDnfactor);

	}
	if (model->B3SOIDDkb3 < 0.0)
	{   fprintf(stderr, "Warning: Kb3 = %g is negative.\n",
		    model->B3SOIDDkb3);

	}

	if (pParam->B3SOIDDcdsc < 0.0)
	{   fprintf(stderr, "Warning: Cdsc = %g is negative.\n",
		    pParam->B3SOIDDcdsc);

	}
	if (pParam->B3SOIDDcdscd < 0.0)
	{   fprintf(stderr, "Warning: Cdscd = %g is negative.\n",
		    pParam->B3SOIDDcdscd);

	}
/* Check DIBL parameters */
	if (pParam->B3SOIDDeta0 < 0.0)
	{   fprintf(stderr, "Warning: Eta0 = %g is negative.\n",
		    pParam->B3SOIDDeta0);

	}

/* Check Abulk parameters */
        if (fabs(1.0e-6 / (pParam->B3SOIDDb1 + pParam->B3SOIDDweff)) > 10.0)
        {   fprintf(stderr, "Warning: (B1 + Weff) may be too small.\n");

        }

	if (model->B3SOIDDadice0 > 1.0)
	{   fprintf(stderr, "Warning: Adice0 = %g should be smaller than 1.\n",
		    model->B3SOIDDadice0);

	}

	if (model->B3SOIDDabp < 0.2)
	{   fprintf(stderr, "Warning: Abp = %g is too small.\n",
		    model->B3SOIDDabp);

	}

	if ((model->B3SOIDDmxc < -1.0) || (model->B3SOIDDmxc > 1.0))
	{   fprintf(stderr, "Warning: Mxc = %g should be within (-1, 1).\n",
		    model->B3SOIDDmxc);

	}

/* Check Saturation parameters */
        if (pParam->B3SOIDDa2 < 0.01)
	{   fprintf(stderr, "Warning: A2 = %g is too small. Set to 0.01.\n", pParam->B3SOIDDa2);

	    pParam->B3SOIDDa2 = 0.01;
	}
	else if (pParam->B3SOIDDa2 > 1.0)
	{   fprintf(stderr, "Warning: A2 = %g is larger than 1. A2 is set to 1 and A1 is set to 0.\n",
		    pParam->B3SOIDDa2);

	    pParam->B3SOIDDa2 = 1.0;
	    pParam->B3SOIDDa1 = 0.0;

	}

	if (pParam->B3SOIDDrdsw < 0.0)
	{   fprintf(stderr, "Warning: Rdsw = %g is negative. Set to zero.\n",
		    pParam->B3SOIDDrdsw);

	    pParam->B3SOIDDrdsw = 0.0;
	    pParam->B3SOIDDrds0 = 0.0;
	}
	else if ((pParam->B3SOIDDrds0 > 0.0) && (pParam->B3SOIDDrds0 < 0.001))
	{   fprintf(stderr, "Warning: Rds at current temperature = %g is less than 0.001 ohm. Set to zero.\n",
		    pParam->B3SOIDDrds0);

	    pParam->B3SOIDDrds0 = 0.0;
	}
	 if (pParam->B3SOIDDvsattemp < 1.0e3)
	{   fprintf(stderr, "Warning: Vsat at current temperature = %g may be too small.\n", pParam->B3SOIDDvsattemp);

	}

	if (pParam->B3SOIDDpdibl1 < 0.0)
	{   fprintf(stderr, "Warning: Pdibl1 = %g is negative.\n",
		    pParam->B3SOIDDpdibl1);

	}
	if (pParam->B3SOIDDpdibl2 < 0.0)
	{   fprintf(stderr, "Warning: Pdibl2 = %g is negative.\n",
		    pParam->B3SOIDDpdibl2);

	}
/* Check overlap capacitance parameters */
        if (model->B3SOIDDcgdo < 0.0)
	{   fprintf(stderr, "Warning: cgdo = %g is negative. Set to zero.\n", model->B3SOIDDcgdo);

	    model->B3SOIDDcgdo = 0.0;
        }
        if (model->B3SOIDDcgso < 0.0)
	{   fprintf(stderr, "Warning: cgso = %g is negative. Set to zero.\n", model->B3SOIDDcgso);

	    model->B3SOIDDcgso = 0.0;
        }
        if (model->B3SOIDDcgeo < 0.0)
	{   fprintf(stderr, "Warning: cgeo = %g is negative. Set to zero.\n", model->B3SOIDDcgeo);

	    model->B3SOIDDcgeo = 0.0;
        }

	if (model->B3SOIDDntun < 0.0)
	{   fprintf(stderr, "Warning: Ntun = %g is negative.\n",
		    model->B3SOIDDntun);

	}

	if (model->B3SOIDDndiode < 0.0)
	{   fprintf(stderr, "Warning: Ndiode = %g is negative.\n",
		    model->B3SOIDDndiode);

	}

	if (model->B3SOIDDisbjt < 0.0)
	{   fprintf(stderr, "Warning: Isbjt = %g is negative.\n",
		    model->B3SOIDDisbjt);

	}

	if (model->B3SOIDDisdif < 0.0)
	{   fprintf(stderr, "Warning: Isdif = %g is negative.\n",
		    model->B3SOIDDisdif);

	}

	if (model->B3SOIDDisrec < 0.0)
	{   fprintf(stderr, "Warning: Isrec = %g is negative.\n",
		    model->B3SOIDDisrec);

	}

	if (model->B3SOIDDistun < 0.0)
	{   fprintf(stderr, "Warning: Istun = %g is negative.\n",
		    model->B3SOIDDistun);

	}

	if (model->B3SOIDDedl < 0.0)
	{   fprintf(stderr, "Warning: Edl = %g is negative.\n",
		    model->B3SOIDDedl);

	}

	if (model->B3SOIDDkbjt1 < 0.0)
	{   fprintf(stderr, "Warning: Kbjt1 = %g is negative.\n",
		    model->B3SOIDDkbjt1);

	}

	if (model->B3SOIDDtt < 0.0)
	{   fprintf(stderr, "Warning: Tt = %g is negative.\n",
		    model->B3SOIDDtt);

	}

	if (model->B3SOIDDcsdmin < 0.0)
	{   fprintf(stderr, "Warning: Csdmin = %g is negative.\n",
		    model->B3SOIDDcsdmin);

	}

	if (model->B3SOIDDcsdesw < 0.0)
	{   fprintf(stderr, "Warning: Csdesw = %g is negative.\n",
		    model->B3SOIDDcsdesw);

	}

	if ((model->B3SOIDDasd < 0.0) || (model->B3SOIDDmxc > 1.0))
	{   fprintf(stderr, "Warning: Asd = %g should be within (0, 1).\n",
		    model->B3SOIDDasd);

	}

	if (model->B3SOIDDrth0 < 0.0)
	{   fprintf(stderr, "Warning: Rth0 = %g is negative.\n",
		    model->B3SOIDDrth0);

	}

	if (model->B3SOIDDcth0 < 0.0)
	{   fprintf(stderr, "Warning: Cth0 = %g is negative.\n",
		    model->B3SOIDDcth0);

	}

	if (model->B3SOIDDrbody < 0.0)
	{   fprintf(stderr, "Warning: Rbody = %g is negative.\n",
		    model->B3SOIDDrbody);

	}

	if (model->B3SOIDDrbsh < 0.0)
	{   fprintf(stderr, "Warning: Rbsh = %g is negative.\n",
		    model->B3SOIDDrbsh);

	}

	if (model->B3SOIDDxj > model->B3SOIDDtsi)
	{   fprintf(stderr, "Warning: Xj = %g is thicker than Tsi = %g.\n",
		    model->B3SOIDDxj, model->B3SOIDDtsi);

	}

        if (model->B3SOIDDcapMod < 2)
	{   fprintf(stderr, "Warning: capMod < 2 is not supported by BSIM3SOI.\n");

	}

	if (model->B3SOIDDcii > 2.0)
	{   fprintf(stderr, "Warning: Cii = %g is larger than 2.0.\n", model->B3SOIDDcii);

	}

	if (model->B3SOIDDdii > 1.5)
	{   fprintf(stderr, "Warning: Dii = %g is larger than 1.5.\n", model->B3SOIDDcii);

	}

     }/* loop for the parameter check for warning messages */
    }

    return(Fatal_Flag);
}


} // namespace neospice::bsim3soidd
