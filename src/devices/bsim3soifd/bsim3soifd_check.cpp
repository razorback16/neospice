/**********
Copyright 1999 Regents of the University of California.  All rights reserved.
Author: 1998 Samuel Fung, Dennis Sinitsky and Stephen Tang
Modified by Paolo Nenzi 2002
File: b3soifdcheck.c          98/5/01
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
B3SOIFDcheckModel(B3SOIFDModel *model, B3SOIFDInstance *here, Shim::Ckt *ckt)
{
struct b3soifdSizeDependParam *pParam;
int Fatal_Flag = 0;

    NG_IGNORE(ckt);
    
    
    {   pParam = here->pParam;
	fprintf(stderr, "B3SOI (FD) Version 2.1 Parameter Check\n");
	fprintf(stderr, "Model = %s\n", model->B3SOIFDmodName);
	fprintf(stderr, "W = %g, L = %g M = %g\n", here->B3SOIFDw, 
	        here->B3SOIFDl, here->B3SOIFDm);
   	    

            if (pParam->B3SOIFDnlx < -pParam->B3SOIFDleff)
	    {   fprintf(stderr, "Fatal: Nlx = %g is less than -Leff.\n",
			pParam->B3SOIFDnlx);
	        
		Fatal_Flag = 1;
            }

	if (model->B3SOIFDtox <= 0.0)
	{   fprintf(stderr, "Fatal: Tox = %g is not positive.\n",
		    model->B3SOIFDtox);
	    
	    Fatal_Flag = 1;
	}

	if (model->B3SOIFDtbox <= 0.0)
	{   fprintf(stderr, "Fatal: Tbox = %g is not positive.\n",
		    model->B3SOIFDtbox);
	    
	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIFDnpeak <= 0.0)
	{   fprintf(stderr, "Fatal: Nch = %g is not positive.\n",
		    pParam->B3SOIFDnpeak);
	    
	    Fatal_Flag = 1;
	}
	if (pParam->B3SOIFDngate < 0.0)
	{   fprintf(stderr, "Fatal: Ngate = %g is not positive.\n",
		    pParam->B3SOIFDngate);
	    
	    Fatal_Flag = 1;
	}
	if (pParam->B3SOIFDngate > 1.e25)
	{   fprintf(stderr, "Fatal: Ngate = %g is too high.\n",
		    pParam->B3SOIFDngate);
	    
	    Fatal_Flag = 1;
	}

	if (model->B3SOIFDdvbd1 < 0.0)
	{   fprintf(stderr, "Fatal: Dvbd1 = %g is negative.\n",
		    model->B3SOIFDdvbd1);   
	       
	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIFDdvt1 < 0.0)
	{   fprintf(stderr, "Fatal: Dvt1 = %g is negative.\n",
		    pParam->B3SOIFDdvt1);   
	       
	    Fatal_Flag = 1;
	}
	    
	if (pParam->B3SOIFDdvt1w < 0.0)
	{   fprintf(stderr, "Fatal: Dvt1w = %g is negative.\n",
		    pParam->B3SOIFDdvt1w);
	    
	    Fatal_Flag = 1;
	}
	    
	if (pParam->B3SOIFDw0 == -pParam->B3SOIFDweff)
	{   fprintf(stderr, "Fatal: (W0 + Weff) = 0 cauing divided-by-zero.\n");
	    
	    Fatal_Flag = 1;
        }   

	if (pParam->B3SOIFDdsub < 0.0)
	{   fprintf(stderr, "Fatal: Dsub = %g is negative.\n", pParam->B3SOIFDdsub);
	    
	    Fatal_Flag = 1;
	}
	if (pParam->B3SOIFDb1 == -pParam->B3SOIFDweff)
	{   fprintf(stderr, "Fatal: (B1 + Weff) = 0 causing divided-by-zero.\n");
	    
	    Fatal_Flag = 1;
        }  
        if (pParam->B3SOIFDu0temp <= 0.0)
	{   fprintf(stderr, "Fatal: u0 at current temperature = %g is not positive.\n", pParam->B3SOIFDu0temp);
	    
	    Fatal_Flag = 1;
        }
    
/* Check delta parameter */      
        if (pParam->B3SOIFDdelta < 0.0)
	{   fprintf(stderr, "Fatal: Delta = %g is less than zero.\n",
		    pParam->B3SOIFDdelta);
	    
	    Fatal_Flag = 1;
        }      

	if (pParam->B3SOIFDvsattemp <= 0.0)
	{   fprintf(stderr, "Fatal: Vsat at current temperature = %g is not positive.\n", pParam->B3SOIFDvsattemp);
	    
	    Fatal_Flag = 1;
	}
/* Check Rout parameters */
	if (pParam->B3SOIFDpclm <= 0.0)
	{   fprintf(stderr, "Fatal: Pclm = %g is not positive.\n", pParam->B3SOIFDpclm);
	    
	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIFDdrout < 0.0)
	{   fprintf(stderr, "Fatal: Drout = %g is negative.\n", pParam->B3SOIFDdrout);
	    
	    Fatal_Flag = 1;
	}
      if ( model->B3SOIFDunitLengthGateSidewallJctCap > 0.0)
      {
	if (here->B3SOIFDdrainPerimeter < pParam->B3SOIFDweff)
	{   fprintf(stderr, "Warning: Pd = %g is less than W.\n",
		    here->B3SOIFDdrainPerimeter);
	   
            here->B3SOIFDdrainPerimeter =pParam->B3SOIFDweff; 
	}
	if (here->B3SOIFDsourcePerimeter < pParam->B3SOIFDweff)
	{   fprintf(stderr, "Warning: Ps = %g is less than W.\n",
		    here->B3SOIFDsourcePerimeter);
	   
            here->B3SOIFDsourcePerimeter =pParam->B3SOIFDweff;
	}
      }
/* Check capacitance parameters */
        if (pParam->B3SOIFDclc < 0.0)
	{   fprintf(stderr, "Fatal: Clc = %g is negative.\n", pParam->B3SOIFDclc);
	    
	    Fatal_Flag = 1;
        }      
      if (model->B3SOIFDparamChk ==1)
      {
/* Check L and W parameters */ 
	if (pParam->B3SOIFDleff <= 5.0e-8)
	{   fprintf(stderr, "Warning: Leff = %g may be too small.\n",
	            pParam->B3SOIFDleff);
	    
	}    
	
	if (pParam->B3SOIFDleffCV <= 5.0e-8)
	{   fprintf(stderr, "Warning: Leff for CV = %g may be too small.\n",
		    pParam->B3SOIFDleffCV);
	    
	}  
	
        if (pParam->B3SOIFDweff <= 1.0e-7)
	{   fprintf(stderr, "Warning: Weff = %g may be too small.\n",
		    pParam->B3SOIFDweff);
	    
	}             
	
	if (pParam->B3SOIFDweffCV <= 1.0e-7)
	{   fprintf(stderr, "Warning: Weff for CV = %g may be too small.\n",
		    pParam->B3SOIFDweffCV);
	    
	}        
	
/* Check threshold voltage parameters */
	if (pParam->B3SOIFDnlx < 0.0)
	{   fprintf(stderr, "Warning: Nlx = %g is negative.\n", pParam->B3SOIFDnlx);
	   
        }
	if (model->B3SOIFDtox < 1.0e-9)
	{   fprintf(stderr, "Warning: Tox = %g is less than 10A.\n",
	            model->B3SOIFDtox);
	    
        }

        if (pParam->B3SOIFDnpeak <= 1.0e15)
	{   fprintf(stderr, "Warning: Nch = %g may be too small.\n",
	            pParam->B3SOIFDnpeak);
	    
	}
	else if (pParam->B3SOIFDnpeak >= 1.0e21)
	{   fprintf(stderr, "Warning: Nch = %g may be too large.\n",
	            pParam->B3SOIFDnpeak);
	    
	}

	if (fabs(pParam->B3SOIFDnsub) >= 1.0e21)
	{   fprintf(stderr, "Warning: Nsub = %g may be too large.\n",
	            pParam->B3SOIFDnsub);
	    
	}

	if ((pParam->B3SOIFDngate > 0.0) &&
	    (pParam->B3SOIFDngate <= 1.e18))
	{   fprintf(stderr, "Warning: Ngate = %g is less than 1.E18cm^-3.\n",
	            pParam->B3SOIFDngate);
	    
	}

        if (model->B3SOIFDdvbd0 < 0.0)
	{   fprintf(stderr, "Warning: Dvbd0 = %g is negative.\n",
		    model->B3SOIFDdvbd0);   
	       
	}
       
        if (pParam->B3SOIFDdvt0 < 0.0)
	{   fprintf(stderr, "Warning: Dvt0 = %g is negative.\n",
		    pParam->B3SOIFDdvt0);   
	       
	}
	    
	if (fabs(1.0e-6 / (pParam->B3SOIFDw0 + pParam->B3SOIFDweff)) > 10.0)
	{   fprintf(stderr, "Warning: (W0 + Weff) may be too small.\n");
	    
        }

/* Check subthreshold parameters */
	if (pParam->B3SOIFDnfactor < 0.0)
	{   fprintf(stderr, "Warning: Nfactor = %g is negative.\n",
		    pParam->B3SOIFDnfactor);
	    
	}
	if (model->B3SOIFDkb3 < 0.0)
	{   fprintf(stderr, "Warning: Kb3 = %g is negative.\n",
		    model->B3SOIFDkb3);
	    
	}

	if (pParam->B3SOIFDcdsc < 0.0)
	{   fprintf(stderr, "Warning: Cdsc = %g is negative.\n",
		    pParam->B3SOIFDcdsc);
	    
	}
	if (pParam->B3SOIFDcdscd < 0.0)
	{   fprintf(stderr, "Warning: Cdscd = %g is negative.\n",
		    pParam->B3SOIFDcdscd);
	    
	}
/* Check DIBL parameters */
	if (pParam->B3SOIFDeta0 < 0.0)
	{   fprintf(stderr, "Warning: Eta0 = %g is negative.\n",
		    pParam->B3SOIFDeta0); 
	     
	}
	      
/* Check Abulk parameters */	    
        if (fabs(1.0e-6 / (pParam->B3SOIFDb1 + pParam->B3SOIFDweff)) > 10.0)
       	{   fprintf(stderr, "Warning: (B1 + Weff) may be too small.\n");
       	    
        }    

	if (model->B3SOIFDadice0 > 1.0)
	{   fprintf(stderr, "Warning: Adice0 = %g should be smaller than 1.\n",
		    model->B3SOIFDadice0); 
	     
	}

	if (model->B3SOIFDabp < 0.2)
	{   fprintf(stderr, "Warning: Abp = %g is too small.\n",
		    model->B3SOIFDabp); 
	     
	}
    
	if ((model->B3SOIFDmxc < -1.0) || (model->B3SOIFDmxc > 1.0))
	{   fprintf(stderr, "Warning: Mxc = %g should be within (-1, 1).\n",
		    model->B3SOIFDmxc); 
	     
	}

/* Check Saturation parameters */
     	if (pParam->B3SOIFDa2 < 0.01)
	{   fprintf(stderr, "Warning: A2 = %g is too small. Set to 0.01.\n", pParam->B3SOIFDa2);
	    
	    pParam->B3SOIFDa2 = 0.01;
	}
	else if (pParam->B3SOIFDa2 > 1.0)
	{   fprintf(stderr, "Warning: A2 = %g is larger than 1. A2 is set to 1 and A1 is set to 0.\n",
		    pParam->B3SOIFDa2);
	    
	    pParam->B3SOIFDa2 = 1.0;
	    pParam->B3SOIFDa1 = 0.0;

	}

	if (pParam->B3SOIFDrdsw < 0.0)
	{   fprintf(stderr, "Warning: Rdsw = %g is negative. Set to zero.\n",
		    pParam->B3SOIFDrdsw);
	    
	    pParam->B3SOIFDrdsw = 0.0;
	    pParam->B3SOIFDrds0 = 0.0;
	}
	else if ((pParam->B3SOIFDrds0 > 0.0) && (pParam->B3SOIFDrds0 < 0.001))
	{   fprintf(stderr, "Warning: Rds at current temperature = %g is less than 0.001 ohm. Set to zero.\n",
		    pParam->B3SOIFDrds0);
	    
	    pParam->B3SOIFDrds0 = 0.0;
	}
	 if (pParam->B3SOIFDvsattemp < 1.0e3)
	{   fprintf(stderr, "Warning: Vsat at current temperature = %g may be too small.\n", pParam->B3SOIFDvsattemp);
	   
	}

	if (pParam->B3SOIFDpdibl1 < 0.0)
	{   fprintf(stderr, "Warning: Pdibl1 = %g is negative.\n",
		    pParam->B3SOIFDpdibl1);
	    
	}
	if (pParam->B3SOIFDpdibl2 < 0.0)
	{   fprintf(stderr, "Warning: Pdibl2 = %g is negative.\n",
		    pParam->B3SOIFDpdibl2);
	    
	}
/* Check overlap capacitance parameters */
        if (model->B3SOIFDcgdo < 0.0)
	{   fprintf(stderr, "Warning: cgdo = %g is negative. Set to zero.\n", model->B3SOIFDcgdo);
	    
	    model->B3SOIFDcgdo = 0.0;
        }      
        if (model->B3SOIFDcgso < 0.0)
	{   fprintf(stderr, "Warning: cgso = %g is negative. Set to zero.\n", model->B3SOIFDcgso);
	    
	    model->B3SOIFDcgso = 0.0;
        }      
        if (model->B3SOIFDcgeo < 0.0)
	{   fprintf(stderr, "Warning: cgeo = %g is negative. Set to zero.\n", model->B3SOIFDcgeo);
	    
	    model->B3SOIFDcgeo = 0.0;
        }

	if (model->B3SOIFDntun < 0.0)
	{   fprintf(stderr, "Warning: Ntun = %g is negative.\n",
		    model->B3SOIFDntun); 
	     
	}

	if (model->B3SOIFDndiode < 0.0)
	{   fprintf(stderr, "Warning: Ndiode = %g is negative.\n",
		    model->B3SOIFDndiode); 
	     
	}

	if (model->B3SOIFDisbjt < 0.0)
	{   fprintf(stderr, "Warning: Isbjt = %g is negative.\n",
		    model->B3SOIFDisbjt); 
	     
	}

	if (model->B3SOIFDisdif < 0.0)
	{   fprintf(stderr, "Warning: Isdif = %g is negative.\n",
		    model->B3SOIFDisdif); 
	     
	}

	if (model->B3SOIFDisrec < 0.0)
	{   fprintf(stderr, "Warning: Isrec = %g is negative.\n",
		    model->B3SOIFDisrec); 
	     
	}

	if (model->B3SOIFDistun < 0.0)
	{   fprintf(stderr, "Warning: Istun = %g is negative.\n",
		    model->B3SOIFDistun); 
	     
	}

	if (model->B3SOIFDedl < 0.0)
	{   fprintf(stderr, "Warning: Edl = %g is negative.\n",
		    model->B3SOIFDedl); 
	     
	}

	if (model->B3SOIFDkbjt1 < 0.0)
	{   fprintf(stderr, "Warning: Kbjt1 = %g is negative.\n",
		    model->B3SOIFDkbjt1); 
	     
	}

	if (model->B3SOIFDtt < 0.0)
	{   fprintf(stderr, "Warning: Tt = %g is negative.\n",
		    model->B3SOIFDtt); 
	     
	}

	if (model->B3SOIFDcsdmin < 0.0)
	{   fprintf(stderr, "Warning: Csdmin = %g is negative.\n",
		    model->B3SOIFDcsdmin); 
	     
	}

	if (model->B3SOIFDcsdesw < 0.0)
	{   fprintf(stderr, "Warning: Csdesw = %g is negative.\n",
		    model->B3SOIFDcsdesw); 
	     
	}

	if ((model->B3SOIFDasd < 0.0) || (model->B3SOIFDmxc > 1.0))
	{   fprintf(stderr, "Warning: Asd = %g should be within (0, 1).\n",
		    model->B3SOIFDasd); 
	     
	}

	if (model->B3SOIFDrth0 < 0.0)
	{   fprintf(stderr, "Warning: Rth0 = %g is negative.\n",
		    model->B3SOIFDrth0); 
	     
	}

	if (model->B3SOIFDcth0 < 0.0)
	{   fprintf(stderr, "Warning: Cth0 = %g is negative.\n",
		    model->B3SOIFDcth0); 
	     
	}

	if (model->B3SOIFDrbody < 0.0)
	{   fprintf(stderr, "Warning: Rbody = %g is negative.\n",
		    model->B3SOIFDrbody); 
	     
	}

	if (model->B3SOIFDrbsh < 0.0)
	{   fprintf(stderr, "Warning: Rbsh = %g is negative.\n",
		    model->B3SOIFDrbsh); 
	     
	}

	if (model->B3SOIFDxj > model->B3SOIFDtsi)
	{   fprintf(stderr, "Warning: Xj = %g is thicker than Tsi = %g.\n",
		    model->B3SOIFDxj, model->B3SOIFDtsi); 
	     
	}

        if (model->B3SOIFDcapMod < 2)
	{   fprintf(stderr, "Warning: capMod < 2 is not supported by BSIM3SOI.\n");
	    
	}

	if (model->B3SOIFDcii > 2.0)
	{   fprintf(stderr, "Warning: Cii = %g is larger than 2.0.\n", model->B3SOIFDcii);
	    
	}

	if (model->B3SOIFDdii > 1.5)
	{   fprintf(stderr, "Warning: Dii = %g is larger than 1.5.\n", model->B3SOIFDcii);
	    
	}

     }/* loop for the parameter check for warning messages */      
    }

    return(Fatal_Flag);
}


} // namespace neospice::bsim3soifd
