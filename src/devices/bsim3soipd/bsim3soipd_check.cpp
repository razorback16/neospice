/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1998 Samuel Fung, Dennis Sinitsky and Stephen Tang
File: b3soipdcheck.c          98/5/01
Modified by Pin Su and Jan Feng	99/2/15
Modified by Pin Su 99/4/30
Modified by Pin Su 00/3/1
Modified by Pin Su and Hui Wan 02/3/5
Modifies by Paolo Nenzi 2002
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
B3SOIPDcheckModel(B3SOIPDModel *model, B3SOIPDInstance *here, Shim::Ckt *ckt)
{
struct b3soipdSizeDependParam *pParam;
int Fatal_Flag = 0;

    NG_IGNORE(ckt);
    
    
    {   pParam = here->pParam;
	fprintf(stderr, "B3SOIPDV223 Parameter Check\n");
	fprintf(stderr, "Model = %s\n", model->B3SOIPDmodName);
	fprintf(stderr, "W = %g, L = %g, M = %g\n", here->B3SOIPDw, 
	here->B3SOIPDl, here->B3SOIPDm);
   	    

            if (pParam->B3SOIPDnlx < -pParam->B3SOIPDleff)
	    {   fprintf(stderr, "Fatal: Nlx = %g is less than -Leff.\n",
			pParam->B3SOIPDnlx);
	        
		Fatal_Flag = 1;
            }

	if (model->B3SOIPDtox <= 0.0)
	{   fprintf(stderr, "Fatal: Tox = %g is not positive.\n",
		    model->B3SOIPDtox);
	    
	    Fatal_Flag = 1;
	}

/* v2.2.3 */
        if (model->B3SOIPDtox - model->B3SOIPDdtoxcv <= 0.0)
        {   fprintf(stderr, "Fatal: Tox - dtoxcv = %g is not positive.\n",
                    model->B3SOIPDtox - model->B3SOIPDdtoxcv);
            
            Fatal_Flag = 1;
        }


	if (model->B3SOIPDtbox <= 0.0)
	{   fprintf(stderr, "Fatal: Tbox = %g is not positive.\n",
		    model->B3SOIPDtbox);
	    
	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIPDnpeak <= 0.0)
	{   fprintf(stderr, "Fatal: Nch = %g is not positive.\n",
		    pParam->B3SOIPDnpeak);
	    
	    Fatal_Flag = 1;
	}
	if (pParam->B3SOIPDngate < 0.0)
	{   fprintf(stderr, "Fatal: Ngate = %g is not positive.\n",
		    pParam->B3SOIPDngate);
	    
	    Fatal_Flag = 1;
	}
	if (pParam->B3SOIPDngate > 1.e25)
	{   fprintf(stderr, "Fatal: Ngate = %g is too high.\n",
		    pParam->B3SOIPDngate);
	    
	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIPDdvt1 < 0.0)
	{   fprintf(stderr, "Fatal: Dvt1 = %g is negative.\n",
		    pParam->B3SOIPDdvt1);   
	       
	    Fatal_Flag = 1;
	}
	    
	if (pParam->B3SOIPDdvt1w < 0.0)
	{   fprintf(stderr, "Fatal: Dvt1w = %g is negative.\n",
		    pParam->B3SOIPDdvt1w);
	    
	    Fatal_Flag = 1;
	}
	    
	if (pParam->B3SOIPDw0 == -pParam->B3SOIPDweff)
	{   fprintf(stderr, "Fatal: (W0 + Weff) = 0 cauing divided-by-zero.\n");
	    
	    Fatal_Flag = 1;
        }   

	if (pParam->B3SOIPDdsub < 0.0)
	{   fprintf(stderr, "Fatal: Dsub = %g is negative.\n", pParam->B3SOIPDdsub);
	    
	    Fatal_Flag = 1;
	}
	if (pParam->B3SOIPDb1 == -pParam->B3SOIPDweff)
	{   fprintf(stderr, "Fatal: (B1 + Weff) = 0 causing divided-by-zero.\n");
	    
	    Fatal_Flag = 1;
        }  
        if (pParam->B3SOIPDu0temp <= 0.0)
	{   fprintf(stderr, "Fatal: u0 at current temperature = %g is not positive.\n", pParam->B3SOIPDu0temp);
	    
	    Fatal_Flag = 1;
        }
    
/* Check delta parameter */      
        if (pParam->B3SOIPDdelta < 0.0)
	{   fprintf(stderr, "Fatal: Delta = %g is less than zero.\n",
		    pParam->B3SOIPDdelta);
	    
	    Fatal_Flag = 1;
        }      

	if (pParam->B3SOIPDvsattemp <= 0.0)
	{   fprintf(stderr, "Fatal: Vsat at current temperature = %g is not positive.\n", pParam->B3SOIPDvsattemp);
	    
	    Fatal_Flag = 1;
	}
/* Check Rout parameters */
	if (pParam->B3SOIPDpclm <= 0.0)
	{   fprintf(stderr, "Fatal: Pclm = %g is not positive.\n", pParam->B3SOIPDpclm);
	    
	    Fatal_Flag = 1;
	}

	if (pParam->B3SOIPDdrout < 0.0)
	{   fprintf(stderr, "Fatal: Drout = %g is negative.\n", pParam->B3SOIPDdrout);
	    
	    Fatal_Flag = 1;
	}
      if ( model->B3SOIPDunitLengthGateSidewallJctCap > 0.0)
      {
	if (here->B3SOIPDdrainPerimeter < pParam->B3SOIPDweff)
	{   fprintf(stderr, "Warning: Pd = %g is less than W.\n",
		    here->B3SOIPDdrainPerimeter);
	   
            here->B3SOIPDdrainPerimeter =pParam->B3SOIPDweff; 
	}
	if (here->B3SOIPDsourcePerimeter < pParam->B3SOIPDweff)
	{   fprintf(stderr, "Warning: Ps = %g is less than W.\n",
		    here->B3SOIPDsourcePerimeter);
	   
            here->B3SOIPDsourcePerimeter =pParam->B3SOIPDweff;
	}
      }
/* Check capacitance parameters */
        if (pParam->B3SOIPDclc < 0.0)
	{   fprintf(stderr, "Fatal: Clc = %g is negative.\n", pParam->B3SOIPDclc);
	    
	    Fatal_Flag = 1;
        } 

/* v2.2.3 */
        if (pParam->B3SOIPDmoin < 5.0)
        {   fprintf(stderr, "Warning: Moin = %g is too small.\n",
                    pParam->B3SOIPDmoin);
            
        }
        if (pParam->B3SOIPDmoin > 25.0)
        {   fprintf(stderr, "Warning: Moin = %g is too large.\n",
                    pParam->B3SOIPDmoin);
            
        }


	if (model->B3SOIPDcapMod == 3) {
		if (pParam->B3SOIPDacde < 0.4)
		{  fprintf(stderr, "Warning: Acde = %g is too small.\n",
		   	    pParam->B3SOIPDacde);
 		   
		}
		if (pParam->B3SOIPDacde > 1.6)
		{  fprintf(stderr, "Warning: Acde = %g is too large.\n",
		   	    pParam->B3SOIPDacde);
 		   
		}
	}
/* v2.2.3 */
     
      if (model->B3SOIPDparamChk ==1)
      {
/* Check L and W parameters */ 
	if (pParam->B3SOIPDleff <= 5.0e-8)
	{   fprintf(stderr, "Warning: Leff = %g may be too small.\n",
	            pParam->B3SOIPDleff);
	    
	}    
	
	if (pParam->B3SOIPDleffCV <= 5.0e-8)
	{   fprintf(stderr, "Warning: Leff for CV = %g may be too small.\n",
		    pParam->B3SOIPDleffCV);
	    
	}  
	
        if (pParam->B3SOIPDweff <= 1.0e-7)
	{   fprintf(stderr, "Warning: Weff = %g may be too small.\n",
		    pParam->B3SOIPDweff);
	    
	}             
	
	if (pParam->B3SOIPDweffCV <= 1.0e-7)
	{   fprintf(stderr, "Warning: Weff for CV = %g may be too small.\n",
		    pParam->B3SOIPDweffCV);
	    
	}        
	
/* Check threshold voltage parameters */
	if (pParam->B3SOIPDnlx < 0.0)
	{   fprintf(stderr, "Warning: Nlx = %g is negative.\n", pParam->B3SOIPDnlx);
	   
        }
	if (model->B3SOIPDtox < 1.0e-9)
	{   fprintf(stderr, "Warning: Tox = %g is less than 10A.\n",
	            model->B3SOIPDtox);
	    
        }

        if (pParam->B3SOIPDnpeak <= 1.0e15)
	{   fprintf(stderr, "Warning: Nch = %g may be too small.\n",
	            pParam->B3SOIPDnpeak);
	    
	}
	else if (pParam->B3SOIPDnpeak >= 1.0e21)
	{   fprintf(stderr, "Warning: Nch = %g may be too large.\n",
	            pParam->B3SOIPDnpeak);
	    
	}

	if (fabs(pParam->B3SOIPDnsub) >= 1.0e21)
	{   fprintf(stderr, "Warning: Nsub = %g may be too large.\n",
	            pParam->B3SOIPDnsub);
	    
	}

	if ((pParam->B3SOIPDngate > 0.0) &&
	    (pParam->B3SOIPDngate <= 1.e18))
	{   fprintf(stderr, "Warning: Ngate = %g is less than 1.E18cm^-3.\n",
	            pParam->B3SOIPDngate);
	    
	}
       
        if (pParam->B3SOIPDdvt0 < 0.0)
	{   fprintf(stderr, "Warning: Dvt0 = %g is negative.\n",
		    pParam->B3SOIPDdvt0);   
	       
	}
	    
	if (fabs(1.0e-6 / (pParam->B3SOIPDw0 + pParam->B3SOIPDweff)) > 10.0)
	{   fprintf(stderr, "Warning: (W0 + Weff) may be too small.\n");
	    
        }

/* Check subthreshold parameters */
	if (pParam->B3SOIPDnfactor < 0.0)
	{   fprintf(stderr, "Warning: Nfactor = %g is negative.\n",
		    pParam->B3SOIPDnfactor);
	    
	}
	if (pParam->B3SOIPDcdsc < 0.0)
	{   fprintf(stderr, "Warning: Cdsc = %g is negative.\n",
		    pParam->B3SOIPDcdsc);
	    
	}
	if (pParam->B3SOIPDcdscd < 0.0)
	{   fprintf(stderr, "Warning: Cdscd = %g is negative.\n",
		    pParam->B3SOIPDcdscd);
	    
	}
/* Check DIBL parameters */
	if (pParam->B3SOIPDeta0 < 0.0)
	{   fprintf(stderr, "Warning: Eta0 = %g is negative.\n",
		    pParam->B3SOIPDeta0); 
	     
	}
	      
/* Check Abulk parameters */	    
        if (fabs(1.0e-6 / (pParam->B3SOIPDb1 + pParam->B3SOIPDweff)) > 10.0)
       	{   fprintf(stderr, "Warning: (B1 + Weff) may be too small.\n");
       	    
        }    

/* Check Saturation parameters */
     	if (pParam->B3SOIPDa2 < 0.01)
	{   fprintf(stderr, "Warning: A2 = %g is too small. Set to 0.01.\n", pParam->B3SOIPDa2);
	    
	    pParam->B3SOIPDa2 = 0.01;
	}
	else if (pParam->B3SOIPDa2 > 1.0)
	{   fprintf(stderr, "Warning: A2 = %g is larger than 1. A2 is set to 1 and A1 is set to 0.\n",
		    pParam->B3SOIPDa2);
	    
	    pParam->B3SOIPDa2 = 1.0;
	    pParam->B3SOIPDa1 = 0.0;

	}

	if (pParam->B3SOIPDrdsw < 0.0)
	{   fprintf(stderr, "Warning: Rdsw = %g is negative. Set to zero.\n",
		    pParam->B3SOIPDrdsw);
	    
	    pParam->B3SOIPDrdsw = 0.0;
	    pParam->B3SOIPDrds0 = 0.0;
	}
	else if ((pParam->B3SOIPDrds0 > 0.0) && (pParam->B3SOIPDrds0 < 0.001))
	{   fprintf(stderr, "Warning: Rds at current temperature = %g is less than 0.001 ohm. Set to zero.\n",
		    pParam->B3SOIPDrds0);
	    
	    pParam->B3SOIPDrds0 = 0.0;
	}
	 if (pParam->B3SOIPDvsattemp < 1.0e3)
	{   fprintf(stderr, "Warning: Vsat at current temperature = %g may be too small.\n", pParam->B3SOIPDvsattemp);
	   
	}

	if (pParam->B3SOIPDpdibl1 < 0.0)
	{   fprintf(stderr, "Warning: Pdibl1 = %g is negative.\n",
		    pParam->B3SOIPDpdibl1);
	    
	}
	if (pParam->B3SOIPDpdibl2 < 0.0)
	{   fprintf(stderr, "Warning: Pdibl2 = %g is negative.\n",
		    pParam->B3SOIPDpdibl2);
	    
	}
/* Check overlap capacitance parameters */
        if (model->B3SOIPDcgdo < 0.0)
	{   fprintf(stderr, "Warning: cgdo = %g is negative. Set to zero.\n", model->B3SOIPDcgdo);
	    
	    model->B3SOIPDcgdo = 0.0;
        }      
        if (model->B3SOIPDcgso < 0.0)
	{   fprintf(stderr, "Warning: cgso = %g is negative. Set to zero.\n", model->B3SOIPDcgso);
	    
	    model->B3SOIPDcgso = 0.0;
        }      
        if (model->B3SOIPDcgeo < 0.0)
	{   fprintf(stderr, "Warning: cgeo = %g is negative. Set to zero.\n", model->B3SOIPDcgeo);
	    
	    model->B3SOIPDcgeo = 0.0;
        }

	if (model->B3SOIPDntun < 0.0)
	{   fprintf(stderr, "Warning: Ntun = %g is negative.\n",
		    model->B3SOIPDntun); 
	     
	}

	if (model->B3SOIPDndiode < 0.0)
	{   fprintf(stderr, "Warning: Ndiode = %g is negative.\n",
		    model->B3SOIPDndiode); 
	     
	}

	if (model->B3SOIPDisbjt < 0.0)
	{   fprintf(stderr, "Warning: Isbjt = %g is negative.\n",
		    model->B3SOIPDisbjt); 
	     
	}

	if (model->B3SOIPDisdif < 0.0)
	{   fprintf(stderr, "Warning: Isdif = %g is negative.\n",
		    model->B3SOIPDisdif); 
	     
	}

	if (model->B3SOIPDisrec < 0.0)
	{   fprintf(stderr, "Warning: Isrec = %g is negative.\n",
		    model->B3SOIPDisrec); 
	     
	}

	if (model->B3SOIPDistun < 0.0)
	{   fprintf(stderr, "Warning: Istun = %g is negative.\n",
		    model->B3SOIPDistun); 
	     
	}

	if (model->B3SOIPDtt < 0.0)
	{   fprintf(stderr, "Warning: Tt = %g is negative.\n",
		    model->B3SOIPDtt); 
	     
	}

	if (model->B3SOIPDcsdmin < 0.0)
	{   fprintf(stderr, "Warning: Csdmin = %g is negative.\n",
		    model->B3SOIPDcsdmin); 
	     
	}

	if (model->B3SOIPDcsdesw < 0.0)
	{   fprintf(stderr, "Warning: Csdesw = %g is negative.\n",
		    model->B3SOIPDcsdesw); 
	     
	}

	if (model->B3SOIPDasd < 0.0)
	{   fprintf(stderr, "Warning: Asd = %g should be within (0, 1).\n",
		    model->B3SOIPDasd); 
	     
	}

	if (model->B3SOIPDrth0 < 0.0)
	{   fprintf(stderr, "Warning: Rth0 = %g is negative.\n",
		    model->B3SOIPDrth0); 
	     
	}

	if (model->B3SOIPDcth0 < 0.0)
	{   fprintf(stderr, "Warning: Cth0 = %g is negative.\n",
		    model->B3SOIPDcth0); 
	     
	}

	if (model->B3SOIPDrbody < 0.0)
	{   fprintf(stderr, "Warning: Rbody = %g is negative.\n",
		    model->B3SOIPDrbody); 
	     
	}

	if (model->B3SOIPDrbsh < 0.0)
	{   fprintf(stderr, "Warning: Rbsh = %g is negative.\n",
		    model->B3SOIPDrbsh); 
	     
	}


/* v2.2 release */
        if (model->B3SOIPDwth0 < 0.0)
        {   fprintf(stderr, "Warning: WTH0 = %g is negative.\n",
                    model->B3SOIPDwth0);
            
        }
        if (model->B3SOIPDrhalo < 0.0)
        {   fprintf(stderr, "Warning: RHALO = %g is negative.\n",
                    model->B3SOIPDrhalo);
            
        }
        if (model->B3SOIPDntox < 0.0)
        {   fprintf(stderr, "Warning: NTOX = %g is negative.\n",
                    model->B3SOIPDntox);
            
        }
        if (model->B3SOIPDtoxref < 0.0)
        {   fprintf(stderr, "Warning: TOXREF = %g is negative.\n",
                    model->B3SOIPDtoxref);
            
            Fatal_Flag = 1;
        }
        if (model->B3SOIPDebg < 0.0)
        {   fprintf(stderr, "Warning: EBG = %g is negative.\n",
                    model->B3SOIPDebg);
            
        }
        if (model->B3SOIPDvevb < 0.0)
        {   fprintf(stderr, "Warning: VEVB = %g is negative.\n",
                    model->B3SOIPDvevb);
            
        }
        if (model->B3SOIPDalphaGB1 < 0.0)
        {   fprintf(stderr, "Warning: ALPHAGB1 = %g is negative.\n",
                    model->B3SOIPDalphaGB1);
            
        }
        if (model->B3SOIPDbetaGB1 < 0.0)
        {   fprintf(stderr, "Warning: BETAGB1 = %g is negative.\n",
                    model->B3SOIPDbetaGB1);
            
        }
        if (model->B3SOIPDvgb1 < 0.0)
        {   fprintf(stderr, "Warning: VGB1 = %g is negative.\n",
                    model->B3SOIPDvgb1);
            
        }
        if (model->B3SOIPDvecb < 0.0)
        {   fprintf(stderr, "Warning: VECB = %g is negative.\n",
                    model->B3SOIPDvecb);
            
        }
        if (model->B3SOIPDalphaGB2 < 0.0)
        {   fprintf(stderr, "Warning: ALPHAGB2 = %g is negative.\n",
                    model->B3SOIPDalphaGB2);
            
        }
        if (model->B3SOIPDbetaGB2 < 0.0)
        {   fprintf(stderr, "Warning: BETAGB2 = %g is negative.\n",
                    model->B3SOIPDbetaGB2);
            
        }
        if (model->B3SOIPDvgb2 < 0.0)
        {   fprintf(stderr, "Warning: VGB2 = %g is negative.\n",
                    model->B3SOIPDvgb2);
            
        }
        if (model->B3SOIPDtoxqm <= 0.0)
        {   fprintf(stderr, "Fatal: Toxqm = %g is not positive.\n",
                    model->B3SOIPDtoxqm);
            
            Fatal_Flag = 1;
        }
        if (model->B3SOIPDvoxh < 0.0)
        {   fprintf(stderr, "Warning: Voxh = %g is negative.\n",
                    model->B3SOIPDvoxh);
            
        }
        if (model->B3SOIPDdeltavox <= 0.0)
        {   fprintf(stderr, "Fatal: Deltavox = %g is not positive.\n",
                    model->B3SOIPDdeltavox);
            
        }


/* v2.0 release */
        if (model->B3SOIPDk1w1 < 0.0)                    
        {   fprintf(stderr, "Warning: K1W1 = %g is negative.\n",
                    model->B3SOIPDk1w1);
            
        }
        if (model->B3SOIPDk1w2 < 0.0)
        {   fprintf(stderr, "Warning: K1W2 = %g is negative.\n",
                    model->B3SOIPDk1w2);
            
        }
        if (model->B3SOIPDketas < 0.0)
        {   fprintf(stderr, "Warning: KETAS = %g is negative.\n",
                    model->B3SOIPDketas);
            
        }
        if (model->B3SOIPDdwbc < 0.0)
        {   fprintf(stderr, "Warning: DWBC = %g is negative.\n",
                    model->B3SOIPDdwbc);
            
        }
        if (model->B3SOIPDbeta0 < 0.0)
        {   fprintf(stderr, "Warning: BETA0 = %g is negative.\n",
                    model->B3SOIPDbeta0);
            
        }
        if (model->B3SOIPDbeta1 < 0.0)
        {   fprintf(stderr, "Warning: BETA1 = %g is negative.\n",
                    model->B3SOIPDbeta1);
            
        }
        if (model->B3SOIPDbeta2 < 0.0)
        {   fprintf(stderr, "Warning: BETA2 = %g is negative.\n",
                    model->B3SOIPDbeta2);
            
        }
        if (model->B3SOIPDtii < 0.0)
        {   fprintf(stderr, "Warning: TII = %g is negative.\n",
                    model->B3SOIPDtii);
            
        }
        if (model->B3SOIPDlii < 0.0)
        {   fprintf(stderr, "Warning: LII = %g is negative.\n",
                    model->B3SOIPDlii);
            
        }
        if (model->B3SOIPDsii1 < 0.0)
        {   fprintf(stderr, "Warning: SII1 = %g is negative.\n",
                    model->B3SOIPDsii1);
            
        }
        if (model->B3SOIPDsii2 < 0.0)
        {   fprintf(stderr, "Warning: SII2 = %g is negative.\n", 
                    model->B3SOIPDsii2);
            
        }
        if (model->B3SOIPDsiid < 0.0)
        {   fprintf(stderr, "Warning: SIID = %g is negative.\n",
                    model->B3SOIPDsiid);
            
        }
        if (model->B3SOIPDfbjtii < 0.0)
        {   fprintf(stderr, "Warning: FBJTII = %g is negative.\n",
                    model->B3SOIPDfbjtii);
            
        }
        if (model->B3SOIPDvrec0 < 0.0)
        {   fprintf(stderr, "Warning: VREC0 = %g is negative.\n",
                    model->B3SOIPDvrec0);
            
        }
        if (model->B3SOIPDvtun0 < 0.0)
        {   fprintf(stderr, "Warning: VTUN0 = %g is negative.\n",
                    model->B3SOIPDvtun0);
            
        }
        if (model->B3SOIPDnbjt < 0.0)
        {   fprintf(stderr, "Warning: NBJT = %g is negative.\n",
                    model->B3SOIPDnbjt);
            
        }
        if (model->B3SOIPDaely < 0.0)
        {   fprintf(stderr, "Warning: AELY = %g is negative.\n",
                    model->B3SOIPDaely);
            
        }
        if (model->B3SOIPDahli < 0.0)
        {   fprintf(stderr, "Warning: AHLI = %g is negative.\n",
                    model->B3SOIPDahli);
            
        }
        if (model->B3SOIPDrbody < 0.0)
        {   fprintf(stderr, "Warning: RBODY = %g is negative.\n",
                    model->B3SOIPDrbody);
            
        }
        if (model->B3SOIPDrbsh < 0.0)
        {   fprintf(stderr, "Warning: RBSH = %g is negative.\n",
                    model->B3SOIPDrbsh);
            
        }
        if (model->B3SOIPDntrecf < 0.0)
        {   fprintf(stderr, "Warning: NTRECF = %g is negative.\n",
                    model->B3SOIPDntrecf);
            
        }
        if (model->B3SOIPDntrecr < 0.0)
        {   fprintf(stderr, "Warning: NTRECR = %g is negative.\n",
                    model->B3SOIPDntrecr);
            
        }
        if (model->B3SOIPDndif < 0.0)
        {   fprintf(stderr, "Warning: NDIF = %g is negative.\n",
                    model->B3SOIPDndif);
            
        }
        if (model->B3SOIPDtcjswg < 0.0)
        {   fprintf(stderr, "Warning: TCJSWG = %g is negative.\n",
                    model->B3SOIPDtcjswg);
            
        }
        if (model->B3SOIPDtpbswg < 0.0)
        {   fprintf(stderr, "Warning: TPBSWG = %g is negative.\n",
                    model->B3SOIPDtpbswg);
            
        }
        if ((model->B3SOIPDacde < 0.4) || (model->B3SOIPDacde > 1.6))
        {   fprintf(stderr, "Warning: ACDE = %g is out of range.\n",
                    model->B3SOIPDacde);
            
        }
        if ((model->B3SOIPDmoin < 5.0)||(model->B3SOIPDmoin > 25.0))
        {   fprintf(stderr, "Warning: MOIN = %g is out of range.\n",
                    model->B3SOIPDmoin);
            
        }
        if (model->B3SOIPDdlbg < 0.0)
        {   fprintf(stderr, "Warning: DLBG = %g is negative.\n",
                    model->B3SOIPDdlbg);
            
        }


        if (model->B3SOIPDagidl < 0.0)
        {   fprintf(stderr, "Warning: AGIDL = %g is negative.\n",
                    model->B3SOIPDagidl);
            
        }
        if (model->B3SOIPDbgidl < 0.0)
        {   fprintf(stderr, "Warning: BGIDL = %g is negative.\n",
                    model->B3SOIPDbgidl);
            
        }
        if (model->B3SOIPDngidl < 0.0)
        {   fprintf(stderr, "Warning: NGIDL = %g is negative.\n",
                    model->B3SOIPDngidl);
            
        }
        if (model->B3SOIPDesatii < 0.0)
        {   fprintf(stderr, "Warning: Esatii = %g should be within positive.\n",
                    model->B3SOIPDesatii);
            
        }


	if (model->B3SOIPDxj > model->B3SOIPDtsi)
	{   fprintf(stderr, "Warning: Xj = %g is thicker than Tsi = %g.\n",
		    model->B3SOIPDxj, model->B3SOIPDtsi); 
	     
	}

        if (model->B3SOIPDcapMod < 2)
	{   fprintf(stderr, "Warning: capMod < 2 is not supported by BSIM3SOI.\n");
	    
	}

     }/* loop for the parameter check for warning messages */      
    }

    return(Fatal_Flag);
}


} // namespace neospice::bsim3soipd
