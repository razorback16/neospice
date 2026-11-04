#pragma once

#include "core/matrix.hpp"

#ifndef NSTATVARS
#define NSTATVARS 3
#endif

namespace neospice::mos2 {

namespace Shim { struct Ckt; class Matrix; }

struct MOS2Model;

/**********
Copyright 1990 Regents of the University of California.  All rights reserved.
Author: 1985 Thomas L. Quarles
Modified: 2000 AlansFIxes
**********/

/* declarations for level 2 MOSFETs */

/* indices to the array of MOSFET(2) noise sources */

enum {
    MOS2RDNOIZ = 0,
    MOS2RSNOIZ,
    MOS2IDNOIZ,
    MOS2FLNOIZ,
    MOS2TOTNOIZ,
    /* finally, the number of noise sources */
    MOS2NSRCS
};

/* information needed for each instance */

struct MOS2Instance {
    MOS2Model *MOS2modPtr; /* backpointer to model */
    MOS2Instance *MOS2nextInstance;  /* pointer to next instance of
                                              *current model*/
    const char *MOS2name; /* pointer to character string naming this instance */
    int MOS2states;     /* index into state table for this device */

    int MOS2dNode;  /* number of the gate node of the mosfet */
    int MOS2gNode;  /* number of the gate node of the mosfet */
    int MOS2sNode;  /* number of the source node of the mosfet */
    int MOS2bNode;  /* number of the bulk node of the mosfet */
    int MOS2dNodePrime; /* number of the internal drain node of the mosfet */
    int MOS2sNodePrime; /* number of the internal source node of the mosfet */


    int MOS2mode;       /* device mode : 1 = normal, -1 = inverse */

    unsigned MOS2mGiven :1;

    unsigned MOS2off :1;/* non-zero to indicate device is off for dc analysis*/
    unsigned MOS2lGiven :1;
    unsigned MOS2wGiven :1;
    unsigned MOS2drainAreaGiven :1;
    unsigned MOS2sourceAreaGiven    :1;
    unsigned MOS2drainSquaresGiven  :1;
    unsigned MOS2sourceSquaresGiven :1;
    unsigned MOS2drainPerimiterGiven    :1;
    unsigned MOS2sourcePerimiterGiven   :1;
    unsigned MOS2dNodePrimeSet  :1;
    unsigned MOS2sNodePrimeSet  :1;
    unsigned MOS2icVBSGiven :1;
    unsigned MOS2icVDSGiven :1;
    unsigned MOS2icVGSGiven :1;
    unsigned MOS2vonGiven   :1;
    unsigned MOS2vdsatGiven :1;
    unsigned MOS2tempGiven  :1; /* per-instance temperature specified? */
    unsigned MOS2dtempGiven :1; /* per-instance temperature difference specified? */
    unsigned MOS2sens_l :1;   /* field which indicates whether  
                                  length of the mosfet is a design
                                  parameter or not */
    unsigned MOS2sens_w :1;   /* field which indicates whether  
                                  width of the mosfet is a design
                                  parameter or not */
    unsigned MOS2senPertFlag :1; /* indictes whether the the parameter of
                            the particular instance is to be perturbed */


    neospice::MatrixOffset MOS2DdPtr{-1};      /* pointer to sparse matrix element at
                                     * (Drain node,drain node) */
    neospice::MatrixOffset MOS2GgPtr{-1};      /* pointer to sparse matrix element at
                                     * (gate node,gate node) */
    neospice::MatrixOffset MOS2SsPtr{-1};      /* pointer to sparse matrix element at
                                     * (source node,source node) */
    neospice::MatrixOffset MOS2BbPtr{-1};      /* pointer to sparse matrix element at
                                     * (bulk node,bulk node) */
    neospice::MatrixOffset MOS2DPdpPtr{-1};    /* pointer to sparse matrix element at
                                     * (drain prime node,drain prime node) */
    neospice::MatrixOffset MOS2SPspPtr{-1};    /* pointer to sparse matrix element at
                                     * (source prime node,source prime node) */
    neospice::MatrixOffset MOS2DdpPtr{-1};     /* pointer to sparse matrix element at
                                     * (drain node,drain prime node) */
    neospice::MatrixOffset MOS2GbPtr{-1};      /* pointer to sparse matrix element at
                                     * (gate node,bulk node) */
    neospice::MatrixOffset MOS2GdpPtr{-1};     /* pointer to sparse matrix element at
                                     * (gate node,drain prime node) */
    neospice::MatrixOffset MOS2GspPtr{-1};     /* pointer to sparse matrix element at
                                     * (gate node,source prime node) */
    neospice::MatrixOffset MOS2SspPtr{-1};     /* pointer to sparse matrix element at
                                     * (source node,source prime node) */
    neospice::MatrixOffset MOS2BdpPtr{-1};     /* pointer to sparse matrix element at
                                     * (bulk node,drain prime node) */
    neospice::MatrixOffset MOS2BspPtr{-1};     /* pointer to sparse matrix element at
                                     * (bulk node,source prime node) */
    neospice::MatrixOffset MOS2DPspPtr{-1};    /* pointer to sparse matrix element at
                                     * (drain prime node,source prime node) */
    neospice::MatrixOffset MOS2DPdPtr{-1};     /* pointer to sparse matrix element at
                                     * (drain prime node,drain node) */
    neospice::MatrixOffset MOS2BgPtr{-1};      /* pointer to sparse matrix element at
                                     * (bulk node,gate node) */
    neospice::MatrixOffset MOS2DPgPtr{-1};     /* pointer to sparse matrix element at
                                     * (drain prime node,gate node) */

    neospice::MatrixOffset MOS2SPgPtr{-1};     /* pointer to sparse matrix element at
                                     * (source prime node,gate node) */
    neospice::MatrixOffset MOS2SPsPtr{-1};     /* pointer to sparse matrix element at
                                     * (source prime node,source node) */
    neospice::MatrixOffset MOS2DPbPtr{-1};     /* pointer to sparse matrix element at
                                     * (drain prime node,bulk node) */
    neospice::MatrixOffset MOS2SPbPtr{-1};     /* pointer to sparse matrix element at
                                     * (source prime node,bulk node) */
    neospice::MatrixOffset MOS2SPdpPtr{-1};    /* pointer to sparse matrix element at
                                     * (source prime node,drain prime node) */
    int  MOS2senParmNo;   /* parameter # for sensitivity use;
            set equal to 0  if  neither length
            nor width of the mosfet is a design
            parameter */
    double MOS2cgs;
    double MOS2cgd;
    double MOS2cgb;
    double *MOS2sens;

#define MOS2senCgs MOS2sens /* contains pertured values of cgs */
#define MOS2senCgd MOS2sens + 6 /* contains perturbed values of cgd*/
#define MOS2senCgb MOS2sens + 12 /* contains perturbed values of cgb*/
#define MOS2senCbd MOS2sens + 18 /* contains perturbed values of cbd*/
#define MOS2senCbs MOS2sens + 24 /* contains perturbed values of cbs*/
#define MOS2senGds MOS2sens + 30 /* contains perturbed values of gds*/
#define MOS2senGbs MOS2sens + 36 /* contains perturbed values of gbs*/
#define MOS2senGbd MOS2sens + 42 /* contains perturbed values of gbd*/
#define MOS2senGm MOS2sens + 48 /* contains perturbed values of gm*/
#define MOS2senGmbs MOS2sens + 54 /* contains perturbed values of gmbs*/
#define MOS2dphigs_dl MOS2sens + 60
#define MOS2dphigd_dl MOS2sens + 61
#define MOS2dphigb_dl MOS2sens + 62
#define MOS2dphibs_dl MOS2sens + 63
#define MOS2dphibd_dl MOS2sens + 64
#define MOS2dphigs_dw MOS2sens + 65
#define MOS2dphigd_dw MOS2sens + 66
#define MOS2dphigb_dw MOS2sens + 67
#define MOS2dphibs_dw MOS2sens + 68
#define MOS2dphibd_dw MOS2sens + 69

    double MOS2temp;        /* temperature at which this instance operates */
    double MOS2dtemp;       /* difference of instance temperature from circuit temperature */
    double MOS2tTransconductance;   /* temperature corrected transconductance*/
    double MOS2tSurfMob;            /* temperature corrected surface mobility */
    double MOS2tPhi;                /* temperature corrected Phi */
    double MOS2tVto;                /* temperature corrected Vto */
    double MOS2tSatCur;             /* temperature corrected saturation Cur. */
    double MOS2tSatCurDens; /* temperature corrected saturation Cur. density*/
    double MOS2tCbd;                /* temperature corrected B-D Capacitance */
    double MOS2tCbs;                /* temperature corrected B-S Capacitance */
    double MOS2tCj;         /* temperature corrected Bulk bottom Capacitance */
    double MOS2tCjsw;       /* temperature corrected Bulk side Capacitance */
    double MOS2tBulkPot;    /* temperature corrected Bulk potential */
    double MOS2tDepCap;     /* temperature adjusted transition point in */
                            /* the cureve matching Fc * Vj */
    double MOS2tVbi;        /* temperature adjusted Vbi */

    double MOS2m;   /* parallel device multiplier */

    double MOS2l;   /* the length of the channel region */
    double MOS2w;   /* the width of the channel region */
    double MOS2drainArea;   /* the area of the drain diffusion */
    double MOS2sourceArea;  /* the area of the source diffusion */
    double MOS2drainSquares;    /* the length of the drain in squares */
    double MOS2sourceSquares;   /* the length of the source in squares */
    double MOS2drainPerimiter;
    double MOS2sourcePerimiter;
    double MOS2sourceConductance;   /*conductance of source(or 0):set in setup*/
    double MOS2drainConductance;    /*conductance of drain(or 0):set in setup*/

    double MOS2icVBS;   /* initial condition B-S voltage */
    double MOS2icVDS;   /* initial condition D-S voltage */
    double MOS2icVGS;   /* initial condition G-S voltage */
    double MOS2von;
    double MOS2vdsat;
    double MOS2sourceVcrit; /* Vcrit for pos. vds */
    double MOS2drainVcrit;  /* Vcrit for pos. vds */
    double MOS2cd;
    double MOS2cbs;
    double MOS2cbd;
    double MOS2gmbs;
    double MOS2gm;
    double MOS2gds;
    double MOS2gbd;
    double MOS2gbs;
    double MOS2capbd;
    double MOS2capbs;
    double MOS2Cbd;
    double MOS2Cbdsw;
    double MOS2Cbs;
    double MOS2Cbssw;
    double MOS2f2d;
    double MOS2f3d;
    double MOS2f4d;
    double MOS2f2s;
    double MOS2f3s;
    double MOS2f4s;

    /* 		distortion stuff 	*/
/*
 * naming convention:
 * x = vgs
 * y = vbs
 * z = vds
 * cdr = cdrain
 */



#define	MOS2NDCOEFFS	30

#ifndef NODISTO
	double MOS2dCoeffs[MOS2NDCOEFFS];
#else /* NODISTO */
	double *MOS2dCoeffs;
#endif /* NODISTO */

#ifndef CONFIG

#undef	capbs2
#define	capbs2		MOS2dCoeffs[0]
#undef	capbs3
#define	capbs3		MOS2dCoeffs[1]
#undef	capbd2
#define	capbd2		MOS2dCoeffs[2]
#undef	capbd3
#define	capbd3		MOS2dCoeffs[3]
#undef	gbs2
#define	gbs2		MOS2dCoeffs[4]
#undef	gbs3
#define	gbs3		MOS2dCoeffs[5]
#undef	gbd2
#define	gbd2		MOS2dCoeffs[6]
#undef	gbd3
#define	gbd3		MOS2dCoeffs[7]
#undef	capgb2
#define	capgb2		MOS2dCoeffs[8]
#undef	capgb3
#define	capgb3		MOS2dCoeffs[9]
#undef	cdr_x2
#define	cdr_x2		MOS2dCoeffs[10]
#undef	cdr_y2
#define	cdr_y2		MOS2dCoeffs[11]
#undef	cdr_z2
#define	cdr_z2		MOS2dCoeffs[12]
#undef	cdr_xy
#define	cdr_xy		MOS2dCoeffs[13]
#undef	cdr_yz
#define	cdr_yz		MOS2dCoeffs[14]
#undef	cdr_xz
#define	cdr_xz		MOS2dCoeffs[15]
#undef	cdr_x3
#define	cdr_x3		MOS2dCoeffs[16]
#undef	cdr_y3
#define	cdr_y3		MOS2dCoeffs[17]
#undef	cdr_z3
#define	cdr_z3		MOS2dCoeffs[18]
#undef	cdr_x2z
#define	cdr_x2z		MOS2dCoeffs[19]
#undef	cdr_x2y
#define	cdr_x2y		MOS2dCoeffs[20]
#undef	cdr_y2z
#define	cdr_y2z		MOS2dCoeffs[21]
#undef	cdr_xy2
#define	cdr_xy2		MOS2dCoeffs[22]
#undef	cdr_xz2
#define	cdr_xz2		MOS2dCoeffs[23]
#undef	cdr_yz2
#define	cdr_yz2		MOS2dCoeffs[24]
#undef	cdr_xyz
#define	cdr_xyz		MOS2dCoeffs[25]
#undef	capgs2
#define	capgs2		MOS2dCoeffs[26]
#undef	capgs3
#define	capgs3		MOS2dCoeffs[27]
#undef	capgd2
#define	capgd2		MOS2dCoeffs[28]
#undef	capgd3
#define	capgd3		MOS2dCoeffs[29]
    /* 		end distortion coeffs.  	*/

#endif

#ifndef NONOISE
    double MOS2nVar[NSTATVARS][MOS2NSRCS];
#else /* NONOISE */
	double **MOS2nVar;
#endif /* NONOISE */

#ifdef KLU
    BindElement *MOS2DdBinding ;
    BindElement *MOS2GgBinding ;
    BindElement *MOS2SsBinding ;
    BindElement *MOS2BbBinding ;
    BindElement *MOS2DPdpBinding ;
    BindElement *MOS2SPspBinding ;
    BindElement *MOS2DdpBinding ;
    BindElement *MOS2GbBinding ;
    BindElement *MOS2GdpBinding ;
    BindElement *MOS2GspBinding ;
    BindElement *MOS2SspBinding ;
    BindElement *MOS2BdpBinding ;
    BindElement *MOS2BspBinding ;
    BindElement *MOS2DPspBinding ;
    BindElement *MOS2DPdBinding ;
    BindElement *MOS2BgBinding ;
    BindElement *MOS2DPgBinding ;
    BindElement *MOS2SPgBinding ;
    BindElement *MOS2SPsBinding ;
    BindElement *MOS2DPbBinding ;
    BindElement *MOS2SPbBinding ;
    BindElement *MOS2SPdpBinding ;
#endif

};


#define MOS2vbd MOS2states+ 0   /* bulk-drain voltage */
#define MOS2vbs MOS2states+ 1   /* bulk-source voltage */
#define MOS2vgs MOS2states+ 2   /* gate-source voltage */
#define MOS2vds MOS2states+ 3   /* drain-source voltage */

#define MOS2capgs MOS2states+4  /* gate-source capacitor value */
#define MOS2qgs MOS2states+ 5   /* gate-source capacitor charge */
#define MOS2cqgs MOS2states+ 6  /* gate-source capacitor current */

#define MOS2capgd MOS2states+ 7 /* gate-drain capacitor value */
#define MOS2qgd MOS2states+ 8   /* gate-drain capacitor charge */
#define MOS2cqgd MOS2states+ 9  /* gate-drain capacitor current */

#define MOS2capgb MOS2states+10 /* gate-bulk capacitor value */
#define MOS2qgb MOS2states+ 11  /* gate-bulk capacitor charge */
#define MOS2cqgb MOS2states+ 12 /* gate-bulk capacitor current */

#define MOS2qbd MOS2states+ 13  /* bulk-drain capacitor charge */
#define MOS2cqbd MOS2states+ 14 /* bulk-drain capacitor current */

#define MOS2qbs MOS2states+ 15  /* bulk-source capacitor charge */
#define MOS2cqbs MOS2states+ 16 /* bulk-source capacitor current */

#define MOS2numStates 17


#define MOS2sensxpgs MOS2states+17 /* charge sensitivities and their derivatives
                                    * +18 for the derivatives
                                    * pointer to the beginning of the array */

#define MOS2sensxpgd  MOS2states+19
#define MOS2sensxpgb  MOS2states+21
#define MOS2sensxpbs  MOS2states+23
#define MOS2sensxpbd  MOS2states+25

#define MOS2numSenStates 10


/* per model data */


        /* NOTE:  parameters makred 'input - use xxxx' are parameters for
         * which a temperature correction is applied in MOS2temp, thus
         * the MOS3xxxx value in the per-instance structure should be used
         * instead in all calculations
         */

struct MOS2Model {       /* model structure for a resistor */
    int MOS2modType;    /* type index to this device type */
    MOS2Model *MOS2nextModel;    /* pointer to next possible model
                                          *in linked list */
    MOS2Instance * MOS2instances; /* pointer to list of instances
                                   * that have this model */
    const char *MOS2modName;       /* pointer to character string naming this model */
    /* neospice: set when the shared temperature pass must rerun. The first
     * instance evaluated after a reset runs the temperature routine over
     * the whole model, as ngspice's CKTtemp does once; the rest skip it. */
    bool neoTempStale = true;

    /* --- end of generic struct MOS2Model --- */

/* Compatibility shims: the original ngspice macros walked the GENinstance/
 * GENmodel linked-list indirection.  Here the fields are flattened directly
 * into the instance/model structs, so map the function-like accessors to the
 * plain field accesses used by the translated load/setup/temp sources. */
#define MOS2nextModel(m)    ((m)->MOS2nextModel)
#define MOS2instances(m)    ((m)->MOS2instances)
#define MOS2nextInstance(i) ((i)->MOS2nextInstance)
#define MOS2modPtr(i)       ((i)->MOS2modPtr)

    int MOS2type;       /* device type : 1 = nmos,  -1 = pmos */
    int MOS2gateType;

    double MOS2tnom;    /* temperature at which parms were measured */
    double MOS2latDiff;
    double MOS2jctSatCurDensity;    /* input - use tSatCurDens */
    double MOS2jctSatCur;   /* input - use tSatCur */
    double MOS2drainResistance;
    double MOS2sourceResistance;
    double MOS2sheetResistance;
    double MOS2transconductance;    /* input - use tTransconductance */
    double MOS2gateSourceOverlapCapFactor;
    double MOS2gateDrainOverlapCapFactor;
    double MOS2gateBulkOverlapCapFactor;
    double MOS2oxideCapFactor;
    double MOS2vt0; /* input - use tVto */
    double MOS2capBD;   /* input - use tCbd */
    double MOS2capBS;   /* input - use tCbs */
    double MOS2bulkCapFactor;   /* input - use tCj */
    double MOS2sideWallCapFactor;   /* input - use tCjsw */
    double MOS2bulkJctPotential;    /* input - use tBulkPot */
    double MOS2bulkJctBotGradingCoeff;
    double MOS2bulkJctSideGradingCoeff;
    double MOS2fwdCapDepCoeff;
    double MOS2phi;     /* input - use tPhi */
    double MOS2gamma;
    double MOS2lambda;
    double MOS2substrateDoping;
    double MOS2surfaceStateDensity;
    double MOS2fastSurfaceStateDensity; /* nfs */
    double MOS2oxideThickness;
    double MOS2surfaceMobility;
    double MOS2fNcoef;
    double MOS2fNexp;
    int MOS2nlev;
    double MOS2gdsnoi;

    double MOS2narrowFactor;    /* delta */
    double MOS2critFieldExp;    /* uexp */
    double MOS2critField;   /* ucrit */
    double MOS2maxDriftVel; /* vmax */
    double MOS2xd;
    double MOS2junctionDepth;   /* xj */
    double MOS2channelCharge;   /* neff */

    unsigned MOS2tnomGiven  :1; /* user specified parm. meas. temp */
    unsigned MOS2typeGiven  :1;
    unsigned MOS2latDiffGiven   :1;
    unsigned MOS2jctSatCurDensityGiven  :1;
    unsigned MOS2jctSatCurGiven :1;
    unsigned MOS2drainResistanceGiven   :1;
    unsigned MOS2sourceResistanceGiven  :1;
    unsigned MOS2sheetResistanceGiven   :1;
    unsigned MOS2transconductanceGiven  :1;
    unsigned MOS2gateSourceOverlapCapFactorGiven    :1;
    unsigned MOS2gateDrainOverlapCapFactorGiven :1;
    unsigned MOS2gateBulkOverlapCapFactorGiven  :1;
    unsigned MOS2vt0Given   :1;
    unsigned MOS2capBDGiven :1;
    unsigned MOS2capBSGiven :1;
    unsigned MOS2bulkCapFactorGiven :1;
    unsigned MOS2sideWallCapFactorGiven   :1;
    unsigned MOS2bulkJctPotentialGiven  :1;
    unsigned MOS2bulkJctBotGradingCoeffGiven    :1;
    unsigned MOS2bulkJctSideGradingCoeffGiven   :1;
    unsigned MOS2fwdCapDepCoeffGiven    :1;
    unsigned MOS2phiGiven   :1;
    unsigned MOS2gammaGiven :1;
    unsigned MOS2lambdaGiven    :1;
    unsigned MOS2substrateDopingGiven   :1;
    unsigned MOS2gateTypeGiven  :1;
    unsigned MOS2surfaceStateDensityGiven   :1;
    unsigned MOS2fastSurfaceStateDensityGiven   :1; /* nfs */
    unsigned MOS2oxideThicknessGiven    :1;
    unsigned MOS2surfaceMobilityGiven   :1;
    unsigned MOS2narrowFactorGiven  :1; /* delta */
    unsigned MOS2critFieldExpGiven  :1; /* uexp */
    unsigned MOS2critFieldGiven :1; /* ucrit */
    unsigned MOS2maxDriftVelGiven   :1; /* vmax */
    unsigned MOS2junctionDepthGiven :1; /* xj */
    unsigned MOS2channelChargeGiven :1; /* neff */
    unsigned MOS2fNcoefGiven :1;
    unsigned MOS2fNexpGiven :1;
    unsigned MOS2nlevGiven :1;
    unsigned MOS2gdsnoiGiven   :1;

};

#ifndef NMOS
#define NMOS 1
#define PMOS -1
#endif /*NMOS*/

/* device parameters */
enum {
    MOS2_W = 1,
    MOS2_L,
    MOS2_AS,
    MOS2_AD,
    MOS2_PS,
    MOS2_PD,
    MOS2_NRS,
    MOS2_NRD,
    MOS2_OFF,
    MOS2_IC,
    MOS2_IC_VBS,
    MOS2_IC_VDS,
    MOS2_IC_VGS,
    MOS2_W_SENS,
    MOS2_L_SENS,
    MOS2_CB,
    MOS2_CG,
    MOS2_CS,
    MOS2_POWER,
    MOS2_CGS,
    MOS2_CGD,
    MOS2_DNODE,
    MOS2_GNODE,
    MOS2_SNODE,
    MOS2_BNODE,
    MOS2_DNODEPRIME,
    MOS2_SNODEPRIME,
    MOS2_SOURCECONDUCT,
    MOS2_DRAINCONDUCT,
    MOS2_VON,
    MOS2_VDSAT,
    MOS2_SOURCEVCRIT,
    MOS2_DRAINVCRIT,
    MOS2_CD,
    MOS2_CBS,
    MOS2_CBD,
    MOS2_GMBS,
    MOS2_GM,
    MOS2_GDS,
    MOS2_GBD,
    MOS2_GBS,
    MOS2_CAPBD,
    MOS2_CAPBS,
    MOS2_CAPZEROBIASBD,
    MOS2_CAPZEROBIASBDSW,
    MOS2_CAPZEROBIASBS,
    MOS2_CAPZEROBIASBSSW,
    MOS2_VBD,
    MOS2_VBS,
    MOS2_VGS,
    MOS2_VDS,
    MOS2_CAPGS,
    MOS2_QGS,
    MOS2_CQGS,
    MOS2_CAPGD,
    MOS2_QGD,
    MOS2_CQGD,
    MOS2_CAPGB,
    MOS2_QGB,
    MOS2_CQGB,
    MOS2_QBD,
    MOS2_CQBD,
    MOS2_QBS,
    MOS2_CQBS,
    MOS2_W_SENS_REAL,
    MOS2_W_SENS_IMAG,
    MOS2_W_SENS_MAG,
    MOS2_W_SENS_PH,
    MOS2_W_SENS_CPLX,
    MOS2_L_SENS_REAL,
    MOS2_L_SENS_IMAG,
    MOS2_L_SENS_MAG,
    MOS2_L_SENS_PH,
    MOS2_L_SENS_CPLX,
    MOS2_L_SENS_DC,
    MOS2_W_SENS_DC,
    MOS2_TEMP,
    MOS2_SOURCERESIST,
    MOS2_DRAINRESIST,
    MOS2_M,
    MOS2_DTEMP,
};

/* model paramerers */
enum {
    MOS2_MOD_VTO = 101,
    MOS2_MOD_KP,
    MOS2_MOD_GAMMA,
    MOS2_MOD_PHI,
    MOS2_MOD_LAMBDA,
    MOS2_MOD_RD,
    MOS2_MOD_RS,
    MOS2_MOD_CBD,
    MOS2_MOD_CBS,
    MOS2_MOD_IS,
    MOS2_MOD_PB,
    MOS2_MOD_CGSO,
    MOS2_MOD_CGDO,
    MOS2_MOD_CGBO,
    MOS2_MOD_CJ,
    MOS2_MOD_MJ,
    MOS2_MOD_CJSW,
    MOS2_MOD_MJSW,
    MOS2_MOD_JS,
    MOS2_MOD_TOX,
    MOS2_MOD_LD,
    MOS2_MOD_RSH,
    MOS2_MOD_U0,
    MOS2_MOD_FC,
    MOS2_MOD_NSUB,
    MOS2_MOD_TPG,
    MOS2_MOD_NSS,
    MOS2_MOD_NFS,
    MOS2_MOD_DELTA,
    MOS2_MOD_UEXP,
    MOS2_MOD_VMAX,
    MOS2_MOD_XJ,
    MOS2_MOD_NEFF,
    MOS2_MOD_UCRIT,
    MOS2_MOD_NMOS,
    MOS2_MOD_PMOS,
    MOS2_MOD_TNOM,
};

enum {
    MOS2_MOD_KF = 139,
    MOS2_MOD_AF,
    MOS2_MOD_NLEV,
    MOS2_MOD_GDSNOI,
    MOS2_MOD_TYPE,
};

/* model questions */

// --- Parameter tables and dispatchers (defined in devsup/mpar) ------
namespace Shim { struct IfParm; struct IfValue; }
extern Shim::IfParm MOS2pTable[];
extern int MOS2pTSize;
extern Shim::IfParm MOS2mPTable[];
extern int MOS2mPTSize;
int MOS2mParam(int param, Shim::IfValue *value, MOS2Model *model);
int MOS2param(int param, Shim::IfValue *value, MOS2Instance *inst, Shim::IfValue *select);

// --- UCB entry points (defined in setup/temp/load .cpp) ------
int MOS2setup(Shim::Matrix*, MOS2Model*, Shim::Ckt*, int*);
int MOS2temp(MOS2Model*, Shim::Ckt*);
int MOS2load(MOS2Model*, Shim::Ckt*);

} // namespace neospice::mos2
