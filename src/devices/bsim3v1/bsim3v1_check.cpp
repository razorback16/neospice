/**********
 * Copyright 1990 Regents of the University of California. All rights reserved.
 * File: b3v1check.c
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
BSIM3v1checkModel(BSIM3v1Model *model, BSIM3v1Instance *here, Shim::Ckt *ckt)
{
struct bsim3v1SizeDependParam *pParam;
int Fatal_Flag = 0;
FILE *fplog;

    NG_IGNORE(ckt);
    
    // ngspice 47 writes these messages to b3v3_1check.log and stdout, and
    // skips the check when that file cannot be opened. neospice reports them
    // on stderr, as the other BSIM3 devices do, and always checks.
    fplog = stderr;
    {   pParam = here->pParam;
	fprintf(fplog, "BSIM3V3.1 Parameter Check\n");
	fprintf(fplog, "Model = %s\n", model->BSIM3v1modName);
	fprintf(fplog, "W = %g, L = %g\n", here->BSIM3v1w, here->BSIM3v1l);
   	    

            if (pParam->BSIM3v1nlx < -pParam->BSIM3v1leff)
	    {   fprintf(fplog, "Fatal: Nlx = %g is less than -Leff.\n",
			pParam->BSIM3v1nlx);
		Fatal_Flag = 1;
            }

	if (model->BSIM3v1tox <= 0.0)
	{   fprintf(fplog, "Fatal: Tox = %g is not positive.\n",
		    model->BSIM3v1tox);
	    Fatal_Flag = 1;
	}

	if (pParam->BSIM3v1npeak <= 0.0)
	{   fprintf(fplog, "Fatal: Nch = %g is not positive.\n",
		    pParam->BSIM3v1npeak);
	    Fatal_Flag = 1;
	}
	if (pParam->BSIM3v1nsub <= 0.0)
	{   fprintf(fplog, "Fatal: Nsub = %g is not positive.\n",
		    pParam->BSIM3v1nsub);
	    Fatal_Flag = 1;
	}
	if (pParam->BSIM3v1ngate < 0.0)
	{   fprintf(fplog, "Fatal: Ngate = %g is not positive.\n",
		    pParam->BSIM3v1ngate);
	    Fatal_Flag = 1;
	}
	if (pParam->BSIM3v1ngate > 1.e25)
	{   fprintf(fplog, "Fatal: Ngate = %g is too high.\n",
		    pParam->BSIM3v1ngate);
	    Fatal_Flag = 1;
	}
	if (pParam->BSIM3v1xj <= 0.0)
	{   fprintf(fplog, "Fatal: Xj = %g is not positive.\n",
		    pParam->BSIM3v1xj);
	    Fatal_Flag = 1;
	}

	if (pParam->BSIM3v1dvt1 < 0.0)
	{   fprintf(fplog, "Fatal: Dvt1 = %g is negative.\n",
		    pParam->BSIM3v1dvt1);      
	    Fatal_Flag = 1;
	}
	    
	if (pParam->BSIM3v1dvt1w < 0.0)
	{   fprintf(fplog, "Fatal: Dvt1w = %g is negative.\n",
		    pParam->BSIM3v1dvt1w);
	    Fatal_Flag = 1;
	}
	    
	if (pParam->BSIM3v1w0 == -pParam->BSIM3v1weff)
	{   fprintf(fplog, "Fatal: (W0 + Weff) = 0 cauing divided-by-zero.\n");
	    Fatal_Flag = 1;
        }   

	if (pParam->BSIM3v1dsub < 0.0)
	{   fprintf(fplog, "Fatal: Dsub = %g is negative.\n", pParam->BSIM3v1dsub);
	    Fatal_Flag = 1;
	}
	if (pParam->BSIM3v1b1 == -pParam->BSIM3v1weff)
	{   fprintf(fplog, "Fatal: (B1 + Weff) = 0 causing divided-by-zero.\n");
	    Fatal_Flag = 1;
        }  
        if (pParam->BSIM3v1u0temp <= 0.0)
	{   fprintf(fplog, "Fatal: u0 at current temperature = %g is not positive.\n", pParam->BSIM3v1u0temp);
	    Fatal_Flag = 1;
        }
    
/* Check delta parameter */      
        if (pParam->BSIM3v1delta < 0.0)
	{   fprintf(fplog, "Fatal: Delta = %g is less than zero.\n",
		    pParam->BSIM3v1delta);
	    Fatal_Flag = 1;
        }      

	if (pParam->BSIM3v1vsattemp <= 0.0)
	{   fprintf(fplog, "Fatal: Vsat at current temperature = %g is not positive.\n", pParam->BSIM3v1vsattemp);
	    Fatal_Flag = 1;
	}
/* Check Rout parameters */
	if (pParam->BSIM3v1pclm <= 0.0)
	{   fprintf(fplog, "Fatal: Pclm = %g is not positive.\n", pParam->BSIM3v1pclm);
	    Fatal_Flag = 1;
	}

	if (pParam->BSIM3v1drout < 0.0)
	{   fprintf(fplog, "Fatal: Drout = %g is negative.\n", pParam->BSIM3v1drout);
	    Fatal_Flag = 1;
	}
      if (model->BSIM3v1unitLengthSidewallJctCap > 0.0 || 
            model->BSIM3v1unitLengthGateSidewallJctCap > 0.0)
      {
	if (here->BSIM3v1drainPerimeter < pParam->BSIM3v1weff)
	{   fprintf(fplog, "Warning: Pd = %g is less than W.\n",
		    here->BSIM3v1drainPerimeter);
           here->BSIM3v1drainPerimeter =pParam->BSIM3v1weff;
	}
	if (here->BSIM3v1sourcePerimeter < pParam->BSIM3v1weff)
	{   fprintf(fplog, "Warning: Ps = %g is less than W.\n",
		    here->BSIM3v1sourcePerimeter);
           here->BSIM3v1sourcePerimeter =pParam->BSIM3v1weff;
	}
      }
/* Check capacitance parameters */
        if (pParam->BSIM3v1clc < 0.0)
	{   fprintf(fplog, "Fatal: Clc = %g is negative.\n", pParam->BSIM3v1clc);
	    Fatal_Flag = 1;
        }      
      if (model->BSIM3v1paramChk ==1)
      {
/* Check L and W parameters */ 
	if (pParam->BSIM3v1leff <= 5.0e-8)
	{   fprintf(fplog, "Warning: Leff = %g may be too small.\n",
	            pParam->BSIM3v1leff);
	}    
	
	if (pParam->BSIM3v1leffCV <= 5.0e-8)
	{   fprintf(fplog, "Warning: Leff for CV = %g may be too small.\n",
		    pParam->BSIM3v1leffCV);
	}  
	
        if (pParam->BSIM3v1weff <= 1.0e-7)
	{   fprintf(fplog, "Warning: Weff = %g may be too small.\n",
		    pParam->BSIM3v1weff);
	}             
	
	if (pParam->BSIM3v1weffCV <= 1.0e-7)
	{   fprintf(fplog, "Warning: Weff for CV = %g may be too small.\n",
		    pParam->BSIM3v1weffCV);
	}        
	
/* Check threshold voltage parameters */
	if (pParam->BSIM3v1nlx < 0.0)
	{   fprintf(fplog, "Warning: Nlx = %g is negative.\n", pParam->BSIM3v1nlx);
        }
	 if (model->BSIM3v1tox < 1.0e-9)
	{   fprintf(fplog, "Warning: Tox = %g is less than 10A.\n",
	            model->BSIM3v1tox);
        }

        if (pParam->BSIM3v1npeak <= 1.0e15)
	{   fprintf(fplog, "Warning: Nch = %g may be too small.\n",
	            pParam->BSIM3v1npeak);
	}
	else if (pParam->BSIM3v1npeak >= 1.0e21)
	{   fprintf(fplog, "Warning: Nch = %g may be too large.\n",
	            pParam->BSIM3v1npeak);
	}

	 if (pParam->BSIM3v1nsub <= 1.0e14)
	{   fprintf(fplog, "Warning: Nsub = %g may be too small.\n",
	            pParam->BSIM3v1nsub);
	}
	else if (pParam->BSIM3v1nsub >= 1.0e21)
	{   fprintf(fplog, "Warning: Nsub = %g may be too large.\n",
	            pParam->BSIM3v1nsub);
	}

	if ((pParam->BSIM3v1ngate > 0.0) &&
	    (pParam->BSIM3v1ngate <= 1.e18))
	{   fprintf(fplog, "Warning: Ngate = %g is less than 1.E18cm^-3.\n",
	            pParam->BSIM3v1ngate);
	}
       
        if (pParam->BSIM3v1dvt0 < 0.0)
	{   fprintf(fplog, "Warning: Dvt0 = %g is negative.\n",
		    pParam->BSIM3v1dvt0);      
	}
	    
	if (fabs(1.0e-6 / (pParam->BSIM3v1w0 + pParam->BSIM3v1weff)) > 10.0)
	{   fprintf(fplog, "Warning: (W0 + Weff) may be too small.\n");
        }

/* Check subthreshold parameters */
	if (pParam->BSIM3v1nfactor < 0.0)
	{   fprintf(fplog, "Warning: Nfactor = %g is negative.\n",
		    pParam->BSIM3v1nfactor);
	}
	if (pParam->BSIM3v1cdsc < 0.0)
	{   fprintf(fplog, "Warning: Cdsc = %g is negative.\n",
		    pParam->BSIM3v1cdsc);
	}
	if (pParam->BSIM3v1cdscd < 0.0)
	{   fprintf(fplog, "Warning: Cdscd = %g is negative.\n",
		    pParam->BSIM3v1cdscd);
	}
/* Check DIBL parameters */
	if (pParam->BSIM3v1eta0 < 0.0)
	{   fprintf(fplog, "Warning: Eta0 = %g is negative.\n",
		    pParam->BSIM3v1eta0);  
	}
	      
/* Check Abulk parameters */	    
	 if (fabs(1.0e-6 / (pParam->BSIM3v1b1 + pParam->BSIM3v1weff)) > 10.0)
       	{   fprintf(fplog, "Warning: (B1 + Weff) may be too small.\n");
        }    
    

/* Check Saturation parameters */
     	if (pParam->BSIM3v1a2 < 0.01)
	{   fprintf(fplog, "Warning: A2 = %g is too small. Set to 0.01.\n", pParam->BSIM3v1a2);
	    pParam->BSIM3v1a2 = 0.01;
	}
	else if (pParam->BSIM3v1a2 > 1.0)
	{   fprintf(fplog, "Warning: A2 = %g is larger than 1. A2 is set to 1 and A1 is set to 0.\n",
		    pParam->BSIM3v1a2);
	    pParam->BSIM3v1a2 = 1.0;
	    pParam->BSIM3v1a1 = 0.0;

	}

	if (pParam->BSIM3v1rdsw < 0.0)
	{   fprintf(fplog, "Warning: Rdsw = %g is negative. Set to zero.\n",
		    pParam->BSIM3v1rdsw);
	    pParam->BSIM3v1rdsw = 0.0;
	    pParam->BSIM3v1rds0 = 0.0;
	}
	else if ((pParam->BSIM3v1rds0 > 0.0) && (pParam->BSIM3v1rds0 < 0.001))
	{   fprintf(fplog, "Warning: Rds at current temperature = %g is less than 0.001 ohm. Set to zero.\n",
		    pParam->BSIM3v1rds0);
	    pParam->BSIM3v1rds0 = 0.0;
	}
	 if (pParam->BSIM3v1vsattemp < 1.0e3)
	{   fprintf(fplog, "Warning: Vsat at current temperature = %g may be too small.\n", pParam->BSIM3v1vsattemp);
	}

	if (pParam->BSIM3v1pdibl1 < 0.0)
	{   fprintf(fplog, "Warning: Pdibl1 = %g is negative.\n",
		    pParam->BSIM3v1pdibl1);
	}
	if (pParam->BSIM3v1pdibl2 < 0.0)
	{   fprintf(fplog, "Warning: Pdibl2 = %g is negative.\n",
		    pParam->BSIM3v1pdibl2);
	}
/* Check overlap capacitance parameters */
        if (model->BSIM3v1cgdo < 0.0)
	{   fprintf(fplog, "Warning: cgdo = %g is negative. Set to zero.\n", model->BSIM3v1cgdo);
	    model->BSIM3v1cgdo = 0.0;
        }      
        if (model->BSIM3v1cgso < 0.0)
	{   fprintf(fplog, "Warning: cgso = %g is negative. Set to zero.\n", model->BSIM3v1cgso);
	    model->BSIM3v1cgso = 0.0;
        }      
        if (model->BSIM3v1cgbo < 0.0)
	{   fprintf(fplog, "Warning: cgbo = %g is negative. Set to zero.\n", model->BSIM3v1cgbo);
	    model->BSIM3v1cgbo = 0.0;
        }

     }/* loop for the parameter check for warning messages */      
    }

    return(Fatal_Flag);
}


} // namespace neospice::bsim3v1
