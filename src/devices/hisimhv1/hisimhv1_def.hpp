#pragma once

#include "core/matrix.hpp"

#ifndef NSTATVARS
#undef NSTATVARS
#define NSTATVARS 3
#endif

namespace neospice::hisimhv1 {

namespace Shim { struct Ckt; class Matrix; }

struct HSMHV1Model;

/***********************************************************************

 HiSIM (Hiroshima University STARC IGFET Model)
 Copyright (C) 2012 Hiroshima University & STARC

 MODEL NAME : HiSIM_HV 
 ( VERSION : 1  SUBVERSION : 2  REVISION : 4 )
 Model Parameter VERSION : 1.23
 FILE : hsmhvdef

 DATE : 2013.04.30

 released by 
                Hiroshima University &
                Semiconductor Technology Academic Research Center (STARC)
***********************************************************************/

/* declarations for HiSIMHV MOSFETs */

/* unit-converted model parameters */
typedef struct sHSMHVmodelMKSParam {
  double HSMHV_npext ;
  double HSMHV_vmax ;
  double HSMHV_ll ;
  double HSMHV_wl ;
  double HSMHV_svgsl ;
  double HSMHV_svgsw ;
  double HSMHV_svbsl ;
  double HSMHV_slgl ;
  double HSMHV_sub1l ;
  double HSMHV_slg ;
  double HSMHV_sub2l ;
  double HSMHV_subld2 ;
  double HSMHV_rd22 ;
  double HSMHV_rd23 ;
  double HSMHV_rd24 ;
  double HSMHV_rdtemp1 ;
  double HSMHV_rdtemp2 ;
  double HSMHV_rdvd ;
  double HSMHV_rdvdtemp1 ;
  double HSMHV_rdvdtemp2 ;
//double HSMHV_muecb0 ;
//double HSMHV_muecb1 ;
//double HSMHV_muesr1 ;
//double HSMHV_mueph1 ;
  double HSMHV_nsubsub ;
  double HSMHV_nsubpsti1 ;
  double HSMHV_muesti1 ;
  double HSMHV_wfc ;
  double HSMHV_glksd1 ;
  double HSMHV_glksd2 ;
  double HSMHV_glksd3 ;
  double HSMHV_gleak2 ;
  double HSMHV_gleak4 ;
  double HSMHV_gleak5 ;
  double HSMHV_gleak7 ;
  double HSMHV_glkb2 ;
  double HSMHV_fn2 ;
  double HSMHV_gidl1 ;
  double HSMHV_gidl2 ;
  double HSMHV_nfalp ;
  double HSMHV_nftrp ;
  double HSMHV_cit ;
  double HSMHV_ovslp ;
  double HSMHV_dly3 ;
  double HSMHV_rth0 ;
  double HSMHV_cth0 ;
} HSMHVmodelMKSParam ;


/* binning parameters */
typedef struct sHSMHVbinningParam {
  double HSMHV_vmax ;
  double HSMHV_bgtmp1 ;
  double HSMHV_bgtmp2 ;
  double HSMHV_eg0 ;
  double HSMHV_vfbover ;
  double HSMHV_nover ;
  double HSMHV_novers ;
  double HSMHV_wl2 ;
  double HSMHV_vfbc ;
  double HSMHV_nsubc ;
  double HSMHV_nsubp ;
  double HSMHV_scp1 ;
  double HSMHV_scp2 ;
  double HSMHV_scp3 ;
  double HSMHV_sc1 ;
  double HSMHV_sc2 ;
  double HSMHV_sc3 ;
  double HSMHV_pgd1 ;
  double HSMHV_pgd3 ;
  double HSMHV_ndep ;
  double HSMHV_ninv ;
  double HSMHV_muecb0 ;
  double HSMHV_muecb1 ;
  double HSMHV_mueph1 ;
  double HSMHV_vtmp ;
  double HSMHV_wvth0 ;
  double HSMHV_muesr1 ;
  double HSMHV_muetmp ;
  double HSMHV_sub1 ;
  double HSMHV_sub2 ;
  double HSMHV_svds ;
  double HSMHV_svbs ;
  double HSMHV_svgs ;
  double HSMHV_fn1 ;
  double HSMHV_fn2 ;
  double HSMHV_fn3 ;
  double HSMHV_fvbs ;
  double HSMHV_nsti ;
  double HSMHV_wsti ;
  double HSMHV_scsti1 ;
  double HSMHV_scsti2 ;
  double HSMHV_vthsti ;
  double HSMHV_muesti1 ;
  double HSMHV_muesti2 ;
  double HSMHV_muesti3 ;
  double HSMHV_nsubpsti1 ;
  double HSMHV_nsubpsti2 ;
  double HSMHV_nsubpsti3 ;
  double HSMHV_cgso ;
  double HSMHV_cgdo ;
  double HSMHV_js0 ;
  double HSMHV_js0sw ;
  double HSMHV_nj ;
  double HSMHV_cisbk ;
  double HSMHV_clm1 ;
  double HSMHV_clm2 ;
  double HSMHV_clm3 ;
  double HSMHV_wfc ;
  double HSMHV_gidl1 ;
  double HSMHV_gidl2 ;
  double HSMHV_gleak1 ;
  double HSMHV_gleak2 ;
  double HSMHV_gleak3 ;
  double HSMHV_gleak6 ;
  double HSMHV_glksd1 ;
  double HSMHV_glksd2 ;
  double HSMHV_glkb1 ;
  double HSMHV_glkb2 ;
  double HSMHV_nftrp ;
  double HSMHV_nfalp ;
  double HSMHV_pthrou ;
  double HSMHV_vdiffj ;
  double HSMHV_ibpc1 ;
  double HSMHV_ibpc2 ;
  double HSMHV_cgbo ;
  double HSMHV_cvdsover ;
  double HSMHV_falph ;
  double HSMHV_npext ;
  double HSMHV_powrat ;
  double HSMHV_rd ;
  double HSMHV_rd22 ;
  double HSMHV_rd23 ;
  double HSMHV_rd24 ;
  double HSMHV_rdict1 ;
  double HSMHV_rdov13 ;
  double HSMHV_rdslp1 ;
  double HSMHV_rdvb ;
  double HSMHV_rdvd ;
  double HSMHV_rdvg11 ;
  double HSMHV_rs ;
  double HSMHV_rth0 ;
  double HSMHV_vover ;
  /*-----------SHE--------------*/
  double HSMHV_rth ;
  double HSMHV_cth ;
  /*-----------------------------*/

} HSMHVbinningParam ;

 
/* unit-converted parameters for each instance */
typedef struct sHSMHVhereMKSParam {
  double HSMHV_vmax ;
  double HSMHV_subld2 ;
//double HSMHV_muecb0 ;
//double HSMHV_muecb1 ;
//double HSMHV_muesr1 ;
//double HSMHV_mueph1 ;
  double HSMHV_ndep ;
  double HSMHV_ninv ;
  double HSMHV_nsubc ;
  double HSMHV_nsubcdfm ;
  double HSMHV_nsubp ;
  double HSMHV_nsubpsti1 ;
  double HSMHV_muesti1 ;
  double HSMHV_nsti ;
  double HSMHV_npext ;
  double HSMHV_nover ;
  double HSMHV_novers ;
  double HSMHV_wfc ;
  double HSMHV_glksd1 ;
  double HSMHV_glksd2 ;
  double HSMHV_gleak2 ;
  double HSMHV_glkb2 ;
  double HSMHV_fn2 ;
  double HSMHV_gidl1 ;
  double HSMHV_gidl2 ;
  double HSMHV_nfalp ;
  double HSMHV_nftrp ;
} HSMHVhereMKSParam ;


/* information needed for each instance */
struct HSMHV1Instance {

  HSMHV1Model *HSMHVmodPtr;           /* pointer to model */
  HSMHV1Instance *HSMHVnextInstance;  /* pointer to next instance */
  const char *HSMHVname;             /* instance name */
  int HSMHVstates;                   /* index into state table */

  int HSMHVdNode;      /* number of the drain node of the mosfet */
  int HSMHVgNode;      /* number of the gate node of the mosfet */
  int HSMHVsNode;      /* number of the source node of the mosfet */
  int HSMHVbNode;      /* number of the bulk node of the mosfet */
  int HSMHVsubNodeExt; /* number of the substrate node */
  int HSMHVtempNodeExt;/* number of the temp node----------SHE--------*/
  int HSMHVsubNode;    /* number of the substrate node */
  int HSMHVtempNode;   /* number of the temp node */
  int HSMHVdNodePrime; /* number od the inner drain node */
  int HSMHVgNodePrime; /* number of the inner gate node */
  int HSMHVsNodePrime; /* number od the inner source node */
  int HSMHVbNodePrime;
  int HSMHVdbNode;
  int HSMHVsbNode;
  int HSMHVqiNode;     /* number of the qi node in case of NQS */
  int HSMHVqbNode;     /* number of the qb node in case of NQS */

  double HSMHV_noiflick; /* for 1/f noise calc. */
  double HSMHV_noithrml; /* for thrmal noise calc. */
  double HSMHV_noiigate; /* for induced gate noise */
  double HSMHV_noicross; /* for induced gate noise */

  /* instance */
  int HSMHV_coselfheat; /* Self-heating model */
  int HSMHV_cosubnode;  /* switch tempNode to subNode */
  double HSMHV_l;    /* the length of the channel region */
  double HSMHV_w;    /* the width of the channel region */
  double HSMHV_ad;   /* the area of the drain diffusion */
  double HSMHV_as;   /* the area of the source diffusion */
  double HSMHV_pd;   /* perimeter of drain junction [m] */
  double HSMHV_ps;   /* perimeter of source junction [m] */
  double HSMHV_nrd;  /* equivalent num of squares of drain [-] (unused) */
  double HSMHV_nrs;  /* equivalent num of squares of source [-] (unused) */
  double HSMHV_dtemp;

  double HSMHV_weff;    /* the effective width of the channel region */
  double HSMHV_weff_ld; /* the effective width of the drift region */
  double HSMHV_weff_cv;  /* the effective width of the drift region for capacitance */
  double HSMHV_weff_nf; /* Weff * NF */
  double HSMHV_weffcv_nf;  /* Weffcv * NF */
  double HSMHV_leff;    /* the effective length of the channel region */

  int HSMHV_corbnet  ;
  double HSMHV_rbpb ;
  double HSMHV_rbpd ;
  double HSMHV_rbps ;
  double HSMHV_rbdb ;
  double HSMHV_rbsb ;

  int HSMHV_corg ;
  double HSMHV_ngcon;
  double HSMHV_xgw;
  double HSMHV_xgl;
  double HSMHV_nf;

  double HSMHV_sa;
  double HSMHV_sb;
  double HSMHV_sd;
  double HSMHV_nsubcdfm;
  double HSMHV_m;
  double HSMHV_subld1;
  double HSMHV_subld2;
  double HSMHV_lover;  
  double HSMHV_lovers;  
  double HSMHV_loverld;
  double HSMHV_ldrift1;
  double HSMHV_ldrift2;
  double HSMHV_ldrift1s;
  double HSMHV_ldrift2s;

  int HSMHV_called; /* flag to check the first call */
  /* previous values to evaluate initial guess */
  double HSMHV_mode_prv;
  double HSMHV_vbsc_prv;
  double HSMHV_vdsc_prv;
  double HSMHV_vgsc_prv;
  double HSMHV_ps0_prv;
  double HSMHV_ps0_dvbs_prv;
  double HSMHV_ps0_dvds_prv;
  double HSMHV_ps0_dvgs_prv;
  double HSMHV_ps0_dtemp_prv;
  double HSMHV_pds_prv;
  double HSMHV_pds_dvbs_prv;
  double HSMHV_pds_dvds_prv;
  double HSMHV_pds_dvgs_prv;
  double HSMHV_pds_dtemp_prv;
  /* double HSMHV_ids_prv;		not used */
  /* double HSMHV_ids_dvbs_prv;		not used */
  /* double HSMHV_ids_dvds_prv;		not used */
  /* double HSMHV_ids_dvgs_prv;		not used */
  /* double HSMHV_ids_dtemp_prv;	not used */
  double HSMHV_mode_prv2;
  double HSMHV_vbsc_prv2;
  double HSMHV_vdsc_prv2;
  double HSMHV_vgsc_prv2;
  double HSMHV_ps0_prv2;	/* assigned but not used */
  double HSMHV_ps0_dvbs_prv2;
  double HSMHV_ps0_dvds_prv2;
  double HSMHV_ps0_dvgs_prv2;
  double HSMHV_pds_prv2;	/* assigned but not used */
  double HSMHV_pds_dvbs_prv2;
  double HSMHV_pds_dvds_prv2;
  double HSMHV_pds_dvgs_prv2;
  double HSMHV_temp_prv;
/*   double HSMHV_time; /\* for debug print *\/ */

  /* output */
  /* int    HSMHV_capop;	not used */
  /* double HSMHV_gd;		not used */
  /* double HSMHV_gs;		not used */
  double HSMHV_cgso;		/* can be made local */
  double HSMHV_cgdo;
  double HSMHV_cgbo;
  double HSMHV_cggo;
  double HSMHV_cdso;		/* can be made local */
  double HSMHV_cddo;
  double HSMHV_cdgo;
  double HSMHV_cdbo;
  double HSMHV_csso;		/* can be made local */
  double HSMHV_csdo;		/* can be made local */
  double HSMHV_csgo;		/* can be made local */
  double HSMHV_csbo;		/* can be made local */
  double HSMHV_cbdo;
  double HSMHV_cbgo;
  double HSMHV_cbbo;
  /* double HSMHV_cqyd;		not used */
  /* double HSMHV_cqyg;		not used */
  /* double HSMHV_cqyb;		not used */
  double HSMHV_von; /* vth */
  double HSMHV_vdsat;
  /* double HSMHV_capgs;	not used */
  /* double HSMHV_capgd;	not used */
  /* double HSMHV_capgb;	not used */

  /* double HSMHV_rth0;		not used */
  /* double HSMHV_cth0;		not used */
  /* double HSMHV_cth;		not used */


#undef XDIM
#define XDIM 14
  double HSMHV_ydc_d[XDIM],  HSMHV_ydc_dP[XDIM], HSMHV_ydc_g[XDIM],  HSMHV_ydc_gP[XDIM], HSMHV_ydc_s[XDIM], HSMHV_ydc_sP[XDIM], 
         HSMHV_ydc_bP[XDIM], HSMHV_ydc_b[XDIM],  HSMHV_ydc_db[XDIM], HSMHV_ydc_sb[XDIM], HSMHV_ydc_t[XDIM], HSMHV_ydc_qi[XDIM],
         HSMHV_ydc_qb[XDIM];
  double HSMHV_ydyn_d[XDIM],  HSMHV_ydyn_dP[XDIM], HSMHV_ydyn_g[XDIM],  HSMHV_ydyn_gP[XDIM], HSMHV_ydyn_s[XDIM], HSMHV_ydyn_sP[XDIM], 
         HSMHV_ydyn_bP[XDIM], HSMHV_ydyn_b[XDIM],  HSMHV_ydyn_db[XDIM], HSMHV_ydyn_sb[XDIM], HSMHV_ydyn_t[XDIM], HSMHV_ydyn_qi[XDIM],
         HSMHV_ydyn_qb[XDIM];

  /* resistances */
  double HSMHV_Rd ; /* different from HSMHV_rd */
  double HSMHV_dRd_dVdse  ;
  double HSMHV_dRd_dVgse  ;
  double HSMHV_dRd_dVbse  ;
  double HSMHV_dRd_dVsubs ;
  double HSMHV_dRd_dTi    ;
  double HSMHV_Rs ; /* different from HSMHV_rs */
  double HSMHV_dRs_dVdse  ;
  double HSMHV_dRs_dVgse  ;
  double HSMHV_dRs_dVbse  ;
  double HSMHV_dRs_dVsubs ;
  double HSMHV_dRs_dTi    ;
  /* drain current */
  double HSMHV_ids;
  double HSMHV_gds;		/* used for printout, but not loaded */
  double HSMHV_gm;		/* used for printout, but not loaded */
  double HSMHV_gmbs;		/* used for printout, but not loaded */
  double HSMHV_dIds_dVdse ;
  double HSMHV_dIds_dVgse ;
  double HSMHV_dIds_dVbse ;
  double HSMHV_dIds_dVdsi ;
  double HSMHV_dIds_dVgsi ;
  double HSMHV_dIds_dVbsi ;
  double HSMHV_dIds_dTi   ;
  /* substrate current */
  double HSMHV_isub;
  /* double HSMHV_gbgs;		not used */
  /* double HSMHV_gbds;		not used */
  /* double HSMHV_gbbs;		not used */
  double HSMHV_dIsub_dVdsi ;
  double HSMHV_dIsub_dVgsi ;
  double HSMHV_dIsub_dVbsi ;
  double HSMHV_dIsub_dTi   ;
  double HSMHV_dIsub_dVdse ;
  /* gidl and gisl current */
  double HSMHV_igidl; /* gate induced drain leakage */
  /* double HSMHV_gigidlgs;	not used */
  /* double HSMHV_gigidlds;	not used */
  /* double HSMHV_gigidlbs;	not used */
  double HSMHV_dIgidl_dVdsi ;
  double HSMHV_dIgidl_dVgsi ;
  double HSMHV_dIgidl_dVbsi ;
  double HSMHV_dIgidl_dTi   ;
  double HSMHV_igisl; /* gate induced source leakage */
  /* double HSMHV_gigislgd;	not used */
  /* double HSMHV_gigislsd;	not used */
  /* double HSMHV_gigislbd;	not used */
  double HSMHV_dIgisl_dVdsi ;
  double HSMHV_dIgisl_dVgsi ;
  double HSMHV_dIgisl_dVbsi ;
  double HSMHV_dIgisl_dTi   ;
  /* gate leakage currents */
  double HSMHV_igb; /* gate tunneling current (gate to bulk) */
  /* double HSMHV_gigbg;	not used */
  /* double HSMHV_gigbd;	not used */
  /* double HSMHV_gigbb;	not used */
  /* double HSMHV_gigbs;	not used */
  double HSMHV_dIgb_dVdsi ;
  double HSMHV_dIgb_dVgsi ;
  double HSMHV_dIgb_dVbsi ;
  double HSMHV_dIgb_dTi   ;
  double HSMHV_igd; /* gate tunneling current (gate to drain) */
  /* double HSMHV_gigdg;	not used */
  /* double HSMHV_gigdd;	not used */
  /* double HSMHV_gigdb;	not used */
  /* double HSMHV_gigds;	not used */
  double HSMHV_dIgd_dVdsi ;
  double HSMHV_dIgd_dVgsi ;
  double HSMHV_dIgd_dVbsi ;
  double HSMHV_dIgd_dTi   ;
  double HSMHV_igs; /* gate tunneling current (gate to source) */
  /* double HSMHV_gigsg;	not used */
  /* double HSMHV_gigsd;	not used */
  /* double HSMHV_gigsb;	not used */
  /* double HSMHV_gigss;	not used */
  double HSMHV_dIgs_dVdsi ;
  double HSMHV_dIgs_dVgsi ;
  double HSMHV_dIgs_dVbsi ;
  double HSMHV_dIgs_dTi   ;
  /* charges */
  double HSMHV_qd;
  double HSMHV_cdgb;		/* used for printout, but not loaded */
  /* double HSMHV_cddb;		not used */
  /* double HSMHV_cdsb;         not used */
  /* double HSMHVcdT;		not used */
  double HSMHV_dQdi_dVdsi ;
  double HSMHV_dQdi_dVgsi ;
  double HSMHV_dQdi_dVbsi ;
  double HSMHV_dQdi_dTi   ;
  double HSMHV_qg;
  double HSMHV_cggb;		/* used for printout, but not loaded */
  double HSMHV_cgdb;		/* used for printout, but not loaded */
  double HSMHV_cgsb;		/* used for printout, but not loaded */
  /* double HSMHVcgT;		not used */
  double HSMHV_dQg_dVdsi ;
  double HSMHV_dQg_dVgsi ;
  double HSMHV_dQg_dVbsi ;
  double HSMHV_dQg_dTi   ;
  double HSMHV_qs;
  double HSMHV_dQsi_dVdsi ;
  double HSMHV_dQsi_dVgsi ;
  double HSMHV_dQsi_dVbsi ;
  double HSMHV_dQsi_dTi   ;
  double HSMHV_qb;  /* bulk charge qb = -(qg + qd + qs) */
  double HSMHV_cbgb;		/* used for printout, but not loaded */
  /* double HSMHV_cbdb;		not used */
  /* double HSMHV_cbsb;		not used */
  /* double HSMHVcbT;		not used */
  double HSMHV_dQb_dVdsi ;     /* Qb: bulk charge inclusive overlaps, Qbulk: bulk charge without overlaps (see above) */
  double HSMHV_dQb_dVgsi ;
  double HSMHV_dQb_dVbsi ;
  double HSMHV_dQb_dTi   ;
  /* outer charges (fringing etc.) */
  double HSMHV_qdp ;
  double HSMHV_dqdp_dVdse ;
  double HSMHV_dqdp_dVgse ;
  double HSMHV_dqdp_dVbse ;
  double HSMHV_dqdp_dTi   ;
  double HSMHV_qsp ;
  double HSMHV_dqsp_dVdse ;
  double HSMHV_dqsp_dVgse ;
  double HSMHV_dqsp_dVbse ;
  double HSMHV_dqsp_dTi   ;
  double HSMHV_qgext ;
  double HSMHV_dQgext_dVdse ;
  double HSMHV_dQgext_dVgse ;
  double HSMHV_dQgext_dVbse ;
  double HSMHV_dQgext_dTi   ;
  double HSMHV_qdext ;
  double HSMHV_dQdext_dVdse ;
  double HSMHV_dQdext_dVgse ;
  double HSMHV_dQdext_dVbse ;
  double HSMHV_dQdext_dTi   ;
  double HSMHV_qbext ;
  double HSMHV_dQbext_dVdse ;
  double HSMHV_dQbext_dVgse ;
  double HSMHV_dQbext_dVbse ;
  double HSMHV_dQbext_dTi   ;
  double HSMHV_qsext ;
  double HSMHV_dQsext_dVdse ;
  double HSMHV_dQsext_dVgse ;
  double HSMHV_dQsext_dVbse ;
  double HSMHV_dQsext_dTi   ;
  /* junctions */
  double HSMHV_ibd;
  double HSMHV_gbd;
  double HSMHV_gbdT;
  double HSMHV_ibs;
  double HSMHV_gbs;
  double HSMHV_gbsT;
  double HSMHV_qbd;
  double HSMHV_capbd;
  double HSMHV_gcbdT;
  double HSMHV_qbs;
  double HSMHV_capbs;
  double HSMHV_gcbsT;

  /* double HSMHV_gtempg;	not used */
  /* double HSMHV_gtempt;	not used */
  /* double HSMHV_gtempd;	not used */
  /* double HSMHV_gtempb;	not used */

  /* double HSMHV_gmt;		not used */
  /* double HSMHV_isubt;	not used */


  /* NQS */
  double HSMHV_tau ;
  double HSMHV_tau_dVgsi ;
  double HSMHV_tau_dVdsi ;
  double HSMHV_tau_dVbsi ;
  double HSMHV_tau_dTi   ;
  double HSMHV_Xd  ;
  double HSMHV_Xd_dVgsi  ;
  double HSMHV_Xd_dVdsi  ;
  double HSMHV_Xd_dVbsi  ;
  double HSMHV_Xd_dTi    ;
  double HSMHV_Qi  ;
  double HSMHV_Qi_dVgsi  ;
  double HSMHV_Qi_dVdsi  ;
  double HSMHV_Qi_dVbsi  ;
  double HSMHV_Qi_dTi    ;
  double HSMHV_taub  ;
  double HSMHV_taub_dVgsi  ;
  double HSMHV_taub_dVdsi  ;
  double HSMHV_taub_dVbsi  ;
  double HSMHV_taub_dTi    ;
  double HSMHV_Qbulk  ;                          /* Qbulk: without overlaps, Qb: inclusive overlaps (see below) */
  double HSMHV_Qbulk_dVgsi  ;
  double HSMHV_Qbulk_dVdsi  ;
  double HSMHV_Qbulk_dVbsi  ;
  double HSMHV_Qbulk_dTi    ;




  /* internal variables */
  double HSMHV_eg ;
  double HSMHV_beta ;
  double HSMHV_beta_inv ;
  double HSMHV_beta2 ;
  double HSMHV_betatnom ;
  double HSMHV_nin ;
  double HSMHV_egp12 ;
  double HSMHV_egp32 ;
  double HSMHV_lgate ;
  double HSMHV_wg ;
  double HSMHV_mueph ;
  double HSMHV_mphn0 ;
  double HSMHV_mphn1 ;
  double HSMHV_muesr ;
  double HSMHV_rdvd ;
  double HSMHV_rsvd ; /* for the reverse mode */
  double HSMHV_rd23 ;

  double HSMHV_ninvd ;
  double HSMHV_ninvd0 ;

  double HSMHV_nsub ;
  double HSMHV_qnsub ;
  double HSMHV_qnsub_esi ;
  double HSMHV_2qnsub_esi ;
  double HSMHV_ptovr0 ;
  double HSMHV_ptovr ;
  double HSMHV_vmax0 ;
  double HSMHV_vmax ;
  double HSMHV_pb2 ;
  double HSMHV_pb20 ;
  double HSMHV_pb2c ;
  double HSMHV_cnst0 ;
  double HSMHV_cnst1 ;
  double HSMHV_isbd ;
  double HSMHV_isbd2 ;
  double HSMHV_isbs ;
  double HSMHV_isbs2 ;
  double HSMHV_vbdt ;
  double HSMHV_vbst ;
  double HSMHV_exptemp ;
  double HSMHV_wsti ;
  double HSMHV_cnstpgd ;
  /* double HSMHV_ninvp0 ;	not used */
  /* double HSMHV_ninv0 ;	not used */
  double HSMHV_grbpb ;
  double HSMHV_grbpd ;
  double HSMHV_grbps ;
  double HSMHV_grg ;
  double HSMHV_rs ;
  double HSMHV_rs0 ;
  double HSMHV_rd ;
  double HSMHV_rd0 ;
  double HSMHV_rdtemp0 ;
  double HSMHV_clmmod ;
  double HSMHV_lgatesm ;
  double HSMHV_dVthsm ;
  double HSMHV_ddlt ;
  double HSMHV_xsub1 ;
  double HSMHV_xsub2 ;
  double HSMHV_xgate ;
  double HSMHV_xvbs ;
  double HSMHV_vg2const ;
  double HSMHV_wdpl ;
  double HSMHV_wdplp ;
  double HSMHV_cfrng ;
  double HSMHV_jd_nvtm_inv ;
  double HSMHV_jd_expcd ;
  double HSMHV_jd_expcs ;
  double HSMHV_sqrt_eg ;

  double HSMHV_egtnom ;
  double HSMHV_cecox ;
  double HSMHV_msc ;
  int HSMHV_flg_pgd ;
  double HSMHV_ndep_o_esi ;
  double HSMHV_ninv_o_esi ;
  double HSMHV_cqyb0 ;
  double HSMHV_cnst0over ;
  double HSMHV_cnst0overs ;
  double HSMHV_costi00 ;
  double HSMHV_nsti_p2 ;
  double HSMHV_costi0 ;
  double HSMHV_costi0_p2 ;
  double HSMHV_costi1 ;
  double HSMHV_ps0ldinib ;
  double HSMHV_ps0ldinibs ;
  double HSMHV_rdvdtemp0 ;
  double HSMHV_rthtemp0 ;
  double HSMHV_powratio ;

  double HSMHV_mueph1 ;
  double HSMHV_nsubp;
  double HSMHV_nsubc;


  HSMHVhereMKSParam hereMKS ; /* unit-converted parameters */

  HSMHVbinningParam pParam ; /* binning parameters */
  
  /* no use in SPICE3f5
      double HSMHVdrainSquares;       the length of the drain in squares
      double HSMHVsourceSquares;      the length of the source in squares */
  double HSMHVsourceConductance; /* cond. of source (or 0): set in setup */
  double HSMHVdrainConductance;  /* cond. of drain (or 0): set in setup */

  double HSMHV_icVBS; /* initial condition B-S voltage */
  double HSMHV_icVDS; /* initial condition D-S voltage */
  double HSMHV_icVGS; /* initial condition G-S voltage */
  int HSMHV_off;      /* non-zero to indicate device is off for dc analysis */
  int HSMHV_mode;     /* device mode : 1 = normal, -1 = inverse */

  unsigned HSMHV_coselfheat_Given :1;
  unsigned HSMHV_cosubnode_Given :1;
  unsigned HSMHV_l_Given :1;
  unsigned HSMHV_w_Given :1;
  unsigned HSMHV_ad_Given :1;
  unsigned HSMHV_as_Given    :1;
  unsigned HSMHV_pd_Given    :1;
  unsigned HSMHV_ps_Given   :1;
  unsigned HSMHV_nrd_Given  :1;
  unsigned HSMHV_nrs_Given  :1;
  unsigned HSMHV_dtemp_Given  :1;
  unsigned HSMHV_icVBS_Given :1;
  unsigned HSMHV_icVDS_Given :1;
  unsigned HSMHV_icVGS_Given :1;
  unsigned HSMHV_corbnet_Given  :1;
  unsigned HSMHV_rbpb_Given :1;
  unsigned HSMHV_rbpd_Given :1;
  unsigned HSMHV_rbps_Given :1;
  unsigned HSMHV_rbdb_Given :1;
  unsigned HSMHV_rbsb_Given :1;
  unsigned HSMHV_corg_Given  :1;
  unsigned HSMHV_ngcon_Given  :1;
  unsigned HSMHV_xgw_Given  :1;
  unsigned HSMHV_xgl_Given  :1;
  unsigned HSMHV_nf_Given  :1;
  unsigned HSMHV_sa_Given  :1;
  unsigned HSMHV_sb_Given  :1;
  unsigned HSMHV_sd_Given  :1;
  unsigned HSMHV_nsubcdfm_Given  :1;
  unsigned HSMHV_m_Given  :1;
  unsigned HSMHV_subld1_Given  :1;
  unsigned HSMHV_subld2_Given  :1;
  unsigned HSMHV_lover_Given  :1;
  unsigned HSMHV_lovers_Given  :1;
  unsigned HSMHV_loverld_Given  :1;
  unsigned HSMHV_ldrift1_Given  :1;
  unsigned HSMHV_ldrift2_Given  :1;
  unsigned HSMHV_ldrift1s_Given :1;
  unsigned HSMHV_ldrift2s_Given :1;

  /* unsigned HSMHV_rth0_Given :1;	not used */
  /* unsigned HSMHV_cth0_Given :1;	not used */

  

  /* pointers to sparse matrix */

  neospice::MatrixOffset HSMHVGgPtr{-1};   /* pointer to sparse matrix element at (gate node,gate node) */
  neospice::MatrixOffset HSMHVGgpPtr{-1};  /* pointer to sparse matrix element at (gate node,gate prime node) */
  /* double *HSMHVGdpPtr;	not used */
  /* double *HSMHVGspPtr;	not used */
  /* double *HSMHVGbpPtr;	not used */

  neospice::MatrixOffset HSMHVGPgPtr{-1};  /* pointer to sparse matrix element at (gate prime node,gate node) */
  neospice::MatrixOffset HSMHVGPgpPtr{-1}; /* pointer to sparse matrix element at (gate prime node,gate prime node) */
  neospice::MatrixOffset HSMHVGPdpPtr{-1}; /* pointer to sparse matrix element at (gate prime node,drain prime node) */
  neospice::MatrixOffset HSMHVGPspPtr{-1}; /* pointer to sparse matrix element at (gate prime node,source prime node) */
  neospice::MatrixOffset HSMHVGPbpPtr{-1}; /* pointer to sparse matrix element at (gate prime node,bulk prime node) */

  neospice::MatrixOffset HSMHVDPdPtr{-1};  /* pointer to sparse matrix element at (drain prime node,drain node) */
  neospice::MatrixOffset HSMHVDPdpPtr{-1}; /* pointer to sparse matrix element at (drain prime node,drain prime node) */
  neospice::MatrixOffset HSMHVDPgpPtr{-1}; /* pointer to sparse matrix element at (drain prime node,gate prime node) */
  neospice::MatrixOffset HSMHVDPspPtr{-1}; /* pointer to sparse matrix element at (drain prime node,source prime node) */
  neospice::MatrixOffset HSMHVDPbpPtr{-1}; /* pointer to sparse matrix element at (drain prime node,bulk prime node) */

  neospice::MatrixOffset HSMHVDdPtr{-1};   /* pointer to sparse matrix element at (Drain node,drain node) */
  neospice::MatrixOffset HSMHVDdpPtr{-1};  /* pointer to sparse matrix element at (drain node,drain prime node) */
  neospice::MatrixOffset HSMHVDspPtr{-1};  /* pointer to sparse matrix element at (drain node,source prime node) */
  neospice::MatrixOffset HSMHVDdbPtr{-1};  /* pointer to sparse matrix element at (drain node,drain body node) */

  neospice::MatrixOffset HSMHVSPsPtr{-1};  /* pointer to sparse matrix element at (source prime node,source node) */
  neospice::MatrixOffset HSMHVSPspPtr{-1}; /* pointer to sparse matrix element at (source prime node,source prime node) */
  neospice::MatrixOffset HSMHVSPgpPtr{-1}; /* pointer to sparse matrix element at (source prime node,gate prime node) */
  neospice::MatrixOffset HSMHVSPdpPtr{-1}; /* pointer to sparse matrix element at (source prime node,drain prime node) */
  neospice::MatrixOffset HSMHVSPbpPtr{-1}; /* pointer to sparse matrix element at (source prime node,bulk prime node) */

  neospice::MatrixOffset HSMHVSsPtr{-1};   /* pointer to sparse matrix element at (source node,source node) */
  neospice::MatrixOffset HSMHVSspPtr{-1};  /* pointer to sparse matrix element at (source node,source prime node) */
  neospice::MatrixOffset HSMHVSdpPtr{-1};  /* pointer to sparse matrix element at (source node,drain prime node) */
  neospice::MatrixOffset HSMHVSsbPtr{-1};  /* pointer to sparse matrix element at (source node,source body node) */

  neospice::MatrixOffset HSMHVBPgpPtr{-1}; /* pointer to sparse matrix element at (bulk prime node,gate prime node) */
  neospice::MatrixOffset HSMHVBPbpPtr{-1}; /* pointer to sparse matrix element at (bulk prime node,bulk prime node) */
  neospice::MatrixOffset HSMHVBPdPtr{-1};  /* pointer to sparse matrix element at (bulk prime node,drain node) */
  neospice::MatrixOffset HSMHVBPdpPtr{-1}; /* pointer to sparse matrix element at (bulk prime node,drain prime node) */
  neospice::MatrixOffset HSMHVBPspPtr{-1}; /* pointer to sparse matrix element at (bulk prime node,source prime node) */
  neospice::MatrixOffset HSMHVBPsPtr{-1};  /* pointer to sparse matrix element at (bulk prime node,source node) */
  neospice::MatrixOffset HSMHVBPbPtr{-1};  /* pointer to sparse matrix element at (bulk prime node,bulk node) */
  neospice::MatrixOffset HSMHVBPdbPtr{-1}; /* pointer to sparse matrix element at (bulk prime node,source body node) */
  neospice::MatrixOffset HSMHVBPsbPtr{-1}; /* pointer to sparse matrix element at (bulk prime node,source body node) */

  neospice::MatrixOffset HSMHVDBdPtr{-1};  /* pointer to sparse matrix element at (drain body node,drain node) */
  neospice::MatrixOffset HSMHVDBdbPtr{-1}; /* pointer to sparse matrix element at (drain body node,drain body node) */
  neospice::MatrixOffset HSMHVDBbpPtr{-1}; /* pointer to sparse matrix element at (drain body node,bulk prime node) */
  /* double *HSMHVDBbPtr;	not used */
  
  neospice::MatrixOffset HSMHVSBsPtr{-1};  /* pointer to sparse matrix element at (source body node,source node) */
  neospice::MatrixOffset HSMHVSBbpPtr{-1}; /* pointer to sparse matrix element at (source body node,bulk prime node) */
  /* double *HSMHVSBbPtr;	not used */
  neospice::MatrixOffset HSMHVSBsbPtr{-1}; /* pointer to sparse matrix element at (source body node,source body node) */

  /* double *HSMHVBsbPtr;	not used */
  neospice::MatrixOffset HSMHVBbpPtr{-1};  /* pointer to sparse matrix element at (bulk node,bulk prime node) */
  /* double *HSMHVBdbPtr;	not used */
  neospice::MatrixOffset HSMHVBbPtr{-1};   /* pointer to sparse matrix element at (bulk node,bulk node) */
  
  neospice::MatrixOffset HSMHVTemptempPtr{-1}; /* pointer to sparse matrix element at (temp node, temp node) */
  neospice::MatrixOffset HSMHVTempdPtr{-1};    /* pointer to sparse matrix element at (temp node, drain node) */
  neospice::MatrixOffset HSMHVTempdpPtr{-1};   /* pointer to sparse matrix element at (temp node, drain prime node) */
  neospice::MatrixOffset HSMHVTempsPtr{-1};    /* pointer to sparse matrix element at (temp node, source node) */
  neospice::MatrixOffset HSMHVTempspPtr{-1};   /* pointer to sparse matrix element at (temp node, source prime node) */
  /* double *HSMHVTempgPtr;	not used */
  neospice::MatrixOffset HSMHVTempgpPtr{-1};   /* pointer to sparse matrix element at (temp node, gate prime node) */
  /* double *HSMHVTempbPtr;	not used */
  neospice::MatrixOffset HSMHVTempbpPtr{-1};   /* pointer to sparse matrix element at (temp node, bulk prime node) */
  /* double *HSMHVGtempPtr;	not used */
  neospice::MatrixOffset HSMHVGPtempPtr{-1};   /* pointer to sparse matrix element at (gate prime node, temp node) */
  neospice::MatrixOffset HSMHVDPtempPtr{-1};   /* pointer to sparse matrix element at (drain prime node, temp node) */
  neospice::MatrixOffset HSMHVSPtempPtr{-1};   /* pointer to sparse matrix element at (source prime node, temp node) */
  /* double *HSMHVBtempPtr;	not used */
  neospice::MatrixOffset HSMHVBPtempPtr{-1};   /* pointer to sparse matrix element at (bulk prime node, temp node) */
  neospice::MatrixOffset HSMHVDBtempPtr{-1};   /* pointer to sparse matrix element at (drain bulk node, temp node) */
  neospice::MatrixOffset HSMHVSBtempPtr{-1};   /* pointer to sparse matrix element at (source bulk node, temp node) */

  neospice::MatrixOffset HSMHVDgpPtr{-1};      /* pointer to sparse matrix element at (drain node, gate prime node) */
  neospice::MatrixOffset HSMHVDsPtr{-1};       /* pointer to sparse matrix element at (drain node, source node) */
  neospice::MatrixOffset HSMHVDbpPtr{-1};      /* pointer to sparse matrix element at (drain node, bulk prime node) */
  neospice::MatrixOffset HSMHVDtempPtr{-1};    /* pointer to sparse matrix element at (drain node, temp node) */
  neospice::MatrixOffset HSMHVDPsPtr{-1};      /* pointer to sparse matrix element at (drain prime node, source node) */
  neospice::MatrixOffset HSMHVGPdPtr{-1};      /* pointer to sparse matrix element at (gate prime node, drain node) */
  neospice::MatrixOffset HSMHVGPsPtr{-1};      /* pointer to sparse matrix element at (gate prime node, source node) */
  neospice::MatrixOffset HSMHVSdPtr{-1};       /* pointer to sparse matrix element at (source node, drain node) */
  neospice::MatrixOffset HSMHVSgpPtr{-1};      /* pointer to sparse matrix element at (source node, gate prime node) */
  neospice::MatrixOffset HSMHVSbpPtr{-1};      /* pointer to sparse matrix element at (source node, bulk prime node) */
  neospice::MatrixOffset HSMHVStempPtr{-1};    /* pointer to sparse matrix element at (source node, temp node) */
  neospice::MatrixOffset HSMHVSPdPtr{-1};      /* pointer to sparse matrix element at (source prime node, drain node) */

  /* nqs related pointers */
  neospice::MatrixOffset HSMHVDPqiPtr{-1};     /* pointer to sparse matrix element at (drain prime node, qi_nqs node) */
  neospice::MatrixOffset HSMHVGPqiPtr{-1};     /* pointer to sparse matrix element at (gate prime node, qi_nqs node) */
  neospice::MatrixOffset HSMHVGPqbPtr{-1};     /* pointer to sparse matrix element at (gate prime node, qb_nqs node) */
  neospice::MatrixOffset HSMHVSPqiPtr{-1};     /* pointer to sparse matrix element at (source prime node, qi_nqs node) */
  neospice::MatrixOffset HSMHVBPqbPtr{-1};     /* pointer to sparse matrix element at (bulk prime node, qb_nqs node) */
  neospice::MatrixOffset HSMHVQIdpPtr{-1};     /* pointer to sparse matrix element at (qi_nqs node, drain prime node) */
  neospice::MatrixOffset HSMHVQIgpPtr{-1};     /* pointer to sparse matrix element at (qi_nqs node, gate prime node) */
  neospice::MatrixOffset HSMHVQIspPtr{-1};     /* pointer to sparse matrix element at (qi_nqs node, source prime node) */
  neospice::MatrixOffset HSMHVQIbpPtr{-1};     /* pointer to sparse matrix element at (qi_nqs node, bulk prime node) */
  neospice::MatrixOffset HSMHVQIqiPtr{-1};     /* pointer to sparse matrix element at (qi_nqs node, qi_nqs node) */
  neospice::MatrixOffset HSMHVQBdpPtr{-1};     /* pointer to sparse matrix element at (qb_nqs node, drain prime node) */
  neospice::MatrixOffset HSMHVQBgpPtr{-1};     /* pointer to sparse matrix element at (qb_nqs node, gate prime node) */
  neospice::MatrixOffset HSMHVQBspPtr{-1};     /* pointer to sparse matrix element at (qb_nqs node, source prime node) */
  neospice::MatrixOffset HSMHVQBbpPtr{-1};     /* pointer to sparse matrix element at (qb_nqs node, bulk prime node) */
  neospice::MatrixOffset HSMHVQBqbPtr{-1};     /* pointer to sparse matrix element at (qb_nqs node, qb_nqs node) */
  neospice::MatrixOffset HSMHVQItempPtr{-1};   /* pointer to sparse matrix element at (qi_nqs node, temp node) */
  neospice::MatrixOffset HSMHVQBtempPtr{-1};   /* pointer to sparse matrix element at (qb_nqs node, temp node) */

  /* Substrate effect related pointers */
  neospice::MatrixOffset HSMHVDsubPtr{-1};     /* pointer to sparse matrix element at (drain node, substrate node) */
  neospice::MatrixOffset HSMHVDPsubPtr{-1};    /* pointer to sparse matrix element at (drain prime node, substrate node) */
  neospice::MatrixOffset HSMHVSsubPtr{-1};     /* pointer to sparse matrix element at (source node, substrate node) */
  neospice::MatrixOffset HSMHVSPsubPtr{-1};    /* pointer to sparse matrix element at (source prime node, substrate node) */


  /* common state values in hisim module */
#undef HSMHVvbd
#define HSMHVvbd HSMHVstates+ 0
#undef HSMHVvbs
#define HSMHVvbs HSMHVstates+ 1
#undef HSMHVvgs
#define HSMHVvgs HSMHVstates+ 2
#undef HSMHVvds
#define HSMHVvds HSMHVstates+ 3
#undef HSMHVvdbs
#define HSMHVvdbs HSMHVstates+ 4
#undef HSMHVvdbd
#define HSMHVvdbd HSMHVstates+ 5
#undef HSMHVvsbs
#define HSMHVvsbs HSMHVstates+ 6
#undef HSMHVvges
#define HSMHVvges HSMHVstates+ 7
#undef HSMHVvsubs
#define HSMHVvsubs HSMHVstates+ 8 /* substrate bias */
#undef HSMHVdeltemp
#define HSMHVdeltemp HSMHVstates+ 9
#undef HSMHVvdse
#define HSMHVvdse HSMHVstates+ 10
#undef HSMHVvgse
#define HSMHVvgse HSMHVstates+ 11
#undef HSMHVvbse
#define HSMHVvbse HSMHVstates+ 12

#undef HSMHVqb
#define HSMHVqb  HSMHVstates+ 13
#undef HSMHVcqb
#define HSMHVcqb HSMHVstates+ 14
#undef HSMHVqg
#define HSMHVqg  HSMHVstates+ 15
#undef HSMHVcqg
#define HSMHVcqg HSMHVstates+ 16
#undef HSMHVqd
#define HSMHVqd  HSMHVstates+ 17
#undef HSMHVcqd
#define HSMHVcqd HSMHVstates+ 18

#undef HSMHVqbs
#define HSMHVqbs HSMHVstates+ 19
#undef HSMHVcqbs
#define HSMHVcqbs HSMHVstates+ 20
#undef HSMHVqbd
#define HSMHVqbd HSMHVstates+ 21
#undef HSMHVcqbd
#define HSMHVcqbd HSMHVstates+ 22

#undef HSMHVqth
#define HSMHVqth HSMHVstates+ 23
#undef HSMHVcqth
#define HSMHVcqth HSMHVstates+ 24

/*add fringing capacitance*/
#undef HSMHVqfd
#define HSMHVqfd HSMHVstates+ 25
#undef HSMHVcqfd
#define HSMHVcqfd HSMHVstates+ 26
#undef HSMHVqfs
#define HSMHVqfs HSMHVstates+ 27
#undef HSMHVcqfs
#define HSMHVcqfs HSMHVstates+ 28

/*add external drain capacitance*/
#undef HSMHVqdE
#define HSMHVqdE HSMHVstates+ 29
#undef HSMHVcqdE
#define HSMHVcqdE HSMHVstates+ 30

#undef HSMHVnumStates
#define HSMHVnumStates 31

/* nqs charges */
#undef HSMHVqi_nqs
#define HSMHVqi_nqs HSMHVstates+ 32
#undef HSMHVdotqi_nqs
#define HSMHVdotqi_nqs HSMHVstates + 33
#undef HSMHVqb_nqs
#define HSMHVqb_nqs HSMHVstates+ 34
#undef HSMHVdotqb_nqs
#define HSMHVdotqb_nqs HSMHVstates + 35

#undef HSMHVnumStatesNqs
#define HSMHVnumStatesNqs 36

/* indices to the array of HiSIMHV NOISE SOURCES */
#undef HSMHVRDNOIZ
#define HSMHVRDNOIZ       0
#undef HSMHVRSNOIZ
#define HSMHVRSNOIZ       1
#undef HSMHVIDNOIZ
#define HSMHVIDNOIZ       2
#undef HSMHVFLNOIZ
#define HSMHVFLNOIZ       3
#undef HSMHVIGNOIZ
#define HSMHVIGNOIZ       4
#undef HSMHVTOTNOIZ
#define HSMHVTOTNOIZ      5

#undef HSMHVNSRCS
#define HSMHVNSRCS        6  /* the number of HiSIMHV MOSFET noise sources */

#ifndef NONOISE
  double HSMHVnVar[NSTATVARS][HSMHVNSRCS];
#else /* NONOISE */
  double **HSMHVnVar;
#endif /* NONOISE */

};


/* per model data */

struct HSMHV1Model {     /* model structure for a resistor */

  int HSMHVmodType;
  HSMHV1Model *HSMHVnextModel;
  HSMHV1Instance *HSMHVinstances;
  const char *HSMHVmodName;
    /* neospice: set when the shared temperature pass must rerun. The first
     * instance evaluated after a reset runs the temperature routine over
     * the whole model, as ngspice's CKTtemp does once; the rest skip it. */
    bool neoTempStale = true;

  int HSMHV_type;      		/* device type: 1 = nmos,  -1 = pmos */
  int HSMHV_level;               /* level */
  int HSMHV_info;                /* information */
  int HSMHV_noise;               /* noise model selecter see hsmhvnoi.c */
  const char *HSMHV_version;           /* model version */
  int HSMHV_show;                /* show physical value 1, 2, ... , 11 */


  int HSMHV_corsrd ;
  int HSMHV_corg   ;
  int HSMHV_coiprv ;
  int HSMHV_copprv ;
  int HSMHV_coadov ;
  int HSMHV_coisub ;
  int HSMHV_coiigs ;
  int HSMHV_cogidl ;
  int HSMHV_coovlp ;
  int HSMHV_coovlps ;
  int HSMHV_coflick ;
  int HSMHV_coisti ;
  int HSMHV_conqs  ;
  int HSMHV_corbnet ;
  int HSMHV_cothrml;
  int HSMHV_coign;      /* Induced gate noise */
  int HSMHV_codfm;      /* DFM */
  int HSMHV_coqovsm ;
  int HSMHV_coselfheat; /* Self-heating model */
  int HSMHV_cosubnode;  /* switch tempNode to subNode */
  int HSMHV_cosym;      /* Symmetry model for HV */
  int HSMHV_cotemp;
  int HSMHV_coldrift;


  double HSMHV_vmax ;
  double HSMHV_vmaxt1 ;
  double HSMHV_vmaxt2 ;
  double HSMHV_bgtmp1 ;
  double HSMHV_bgtmp2 ;
  double HSMHV_eg0 ;
  double HSMHV_tox ;
  double HSMHV_xld ;
  double HSMHV_xldld ;
  double HSMHV_xwdld ;
  double HSMHV_lover ;
  double HSMHV_lovers ;
  double HSMHV_rdov11 ;
  double HSMHV_rdov12 ;
  double HSMHV_rdov13 ;
  double HSMHV_rdslp1 ;
  double HSMHV_rdict1 ;
  double HSMHV_rdslp2 ;
  double HSMHV_rdict2 ;
  double HSMHV_loverld ;
  double HSMHV_ldrift1 ;
  double HSMHV_ldrift2 ;
  double HSMHV_ldrift1s ;
  double HSMHV_ldrift2s ;
  double HSMHV_subld1 ;
  double HSMHV_subld2 ;
  double HSMHV_ddltmax ;
  double HSMHV_ddltslp ;
  double HSMHV_ddltict ;
  double HSMHV_vfbover ;
  double HSMHV_nover ;
  double HSMHV_novers ;
  double HSMHV_xwd ;
  double HSMHV_xwdc ;
  double HSMHV_xl ;
  double HSMHV_xw ;
  double HSMHV_saref ;
  double HSMHV_sbref ;
  double HSMHV_ll ;
  double HSMHV_lld ;
  double HSMHV_lln ;
  double HSMHV_wl ;
  double HSMHV_wl1 ;
  double HSMHV_wl1p ;
  double HSMHV_wl2 ;
  double HSMHV_wl2p ;
  double HSMHV_wld ;
  double HSMHV_wln ;
  double HSMHV_xqy ;
  double HSMHV_xqy1 ;
  double HSMHV_xqy2 ;
  double HSMHV_rs;     /* source contact resistance */
  double HSMHV_rd;     /* drain contact resistance */
  double HSMHV_rsh;    /* source/drain diffusion sheet resistance */
  double HSMHV_rshg;
/*   double HSMHV_ngcon; */
/*   double HSMHV_xgw; */
/*   double HSMHV_xgl; */
/*   double HSMHV_nf; */
  double HSMHV_vfbc ;
  double HSMHV_vbi ;
  double HSMHV_nsubc ;
  double HSMHV_qdftvd ;
  double HSMHV_parl2 ;
  double HSMHV_lp ;
  double HSMHV_nsubp ;
  double HSMHV_nsubp0 ;
  double HSMHV_nsubwp ;
  double HSMHV_scp1 ;
  double HSMHV_scp2 ;
  double HSMHV_scp3 ;
  double HSMHV_sc1 ;
  double HSMHV_sc2 ;
  double HSMHV_sc3 ;
  double HSMHV_sc4 ;
  double HSMHV_pgd1 ;
  double HSMHV_pgd2 ;
  double HSMHV_pgd3 ;
  double HSMHV_pgd4 ;
  double HSMHV_ndep ;
  double HSMHV_ndepl ;
  double HSMHV_ndeplp ;
  double HSMHV_ninv ;
  double HSMHV_ninvd ;
  double HSMHV_ninvdw ;
  double HSMHV_ninvdwp ;
  double HSMHV_ninvdt1 ;
  double HSMHV_ninvdt2 ;
  double HSMHV_muecb0 ;
  double HSMHV_muecb1 ;
  double HSMHV_mueph1 ;
  double HSMHV_mueph0 ;
  double HSMHV_muephw ;
  double HSMHV_muepwp ;
  double HSMHV_muephl ;
  double HSMHV_mueplp ;
  double HSMHV_muephs ;
  double HSMHV_muepsp ;
  double HSMHV_vtmp ;
  double HSMHV_wvth0 ;
  double HSMHV_muesr1 ;
  double HSMHV_muesr0 ;
  double HSMHV_muesrw ;
  double HSMHV_mueswp ;
  double HSMHV_muesrl ;
  double HSMHV_mueslp ;
  double HSMHV_bb ;
  double HSMHV_sub1 ;
  double HSMHV_sub2 ;
  double HSMHV_svgs ;
  double HSMHV_svbs ;
  double HSMHV_svbsl ;
  double HSMHV_svds ;
  double HSMHV_slg ;
  double HSMHV_sub1l ;
  double HSMHV_sub2l ;
  double HSMHV_fn1 ;
  double HSMHV_fn2 ;
  double HSMHV_fn3 ;
  double HSMHV_fvbs ;
  double HSMHV_svgsl ;
  double HSMHV_svgslp ;
  double HSMHV_svgswp ;
  double HSMHV_svgsw ;
  double HSMHV_svbslp ;
  double HSMHV_slgl ;
  double HSMHV_slglp ;
  double HSMHV_sub1lp ;
  double HSMHV_nsti ;  
  double HSMHV_wsti ;
  double HSMHV_wstil ;
  double HSMHV_wstilp ;
  double HSMHV_wstiw ;
  double HSMHV_wstiwp ;
  double HSMHV_scsti1 ;
  double HSMHV_scsti2 ;
  double HSMHV_vthsti ;
  double HSMHV_vdsti ;
  double HSMHV_muesti1 ;
  double HSMHV_muesti2 ;
  double HSMHV_muesti3 ;
  double HSMHV_nsubpsti1 ;
  double HSMHV_nsubpsti2 ;
  double HSMHV_nsubpsti3 ;
  double HSMHV_lpext ;
  double HSMHV_npext ;
  double HSMHV_scp22 ;
  double HSMHV_scp21 ;
  double HSMHV_bs1 ;
  double HSMHV_bs2 ;
  double HSMHV_cgso ;
  double HSMHV_cgdo ;
  double HSMHV_cgbo ;
  double HSMHV_tpoly ;
  double HSMHV_js0 ;
  double HSMHV_js0sw ;
  double HSMHV_nj ;
  double HSMHV_njsw ;
  double HSMHV_xti ;
  double HSMHV_cj ;
  double HSMHV_cjsw ;
  double HSMHV_cjswg ;
  double HSMHV_mj ;
  double HSMHV_mjsw ;
  double HSMHV_mjswg ;
  double HSMHV_xti2 ;
  double HSMHV_cisb ;
  double HSMHV_cvb ;
  double HSMHV_ctemp ;
  double HSMHV_cisbk ;
  double HSMHV_cvbk ;
  double HSMHV_divx ;
  double HSMHV_pb ;
  double HSMHV_pbsw ;
  double HSMHV_pbswg ;
  double HSMHV_clm1 ;
  double HSMHV_clm2 ;
  double HSMHV_clm3 ;
  double HSMHV_clm5 ;
  double HSMHV_clm6 ;
  double HSMHV_muetmp ;
  double HSMHV_vover ;
  double HSMHV_voverp ;
  double HSMHV_vovers ;
  double HSMHV_voversp ;
  double HSMHV_wfc ;
  double HSMHV_nsubcw ;
  double HSMHV_nsubcwp ;
  double HSMHV_qme1 ;
  double HSMHV_qme2 ;
  double HSMHV_qme3 ;
  double HSMHV_gidl1 ;
  double HSMHV_gidl2 ;
  double HSMHV_gidl3 ;
  double HSMHV_gidl4 ;
  double HSMHV_gidl5 ;
  double HSMHV_gleak1 ;
  double HSMHV_gleak2 ;
  double HSMHV_gleak3 ;
  double HSMHV_gleak4 ;
  double HSMHV_gleak5 ;
  double HSMHV_gleak6 ;
  double HSMHV_gleak7 ;
  double HSMHV_glpart1 ;
  double HSMHV_glksd1 ;
  double HSMHV_glksd2 ;
  double HSMHV_glksd3 ;
  double HSMHV_glkb1 ;
  double HSMHV_glkb2 ;
  double HSMHV_glkb3 ;
  double HSMHV_egig;
  double HSMHV_igtemp2;
  double HSMHV_igtemp3;
  double HSMHV_vzadd0 ;
  double HSMHV_pzadd0 ;
  double HSMHV_nftrp ;
  double HSMHV_nfalp ;
  double HSMHV_cit ;
  double HSMHV_falph ;
  double HSMHV_kappa ;  
  double HSMHV_pthrou ;
  double HSMHV_vdiffj ; 
  double HSMHV_dly1 ;
  double HSMHV_dly2 ;
  double HSMHV_dly3 ;
  double HSMHV_dlyov;
  double HSMHV_tnom ;
  double HSMHV_ovslp ;
  double HSMHV_ovmag ;
  /* substrate resistances */
  double HSMHV_gbmin;
  double HSMHV_rbpb ;
  double HSMHV_rbpd ;
  double HSMHV_rbps ;
  double HSMHV_rbdb ;
  double HSMHV_rbsb ;
  /* IBPC */
  double HSMHV_ibpc1 ;
  double HSMHV_ibpc2 ;
  /* DFM */
  double HSMHV_mphdfm ;

  double HSMHV_vbsmin ;
  double HSMHV_rdvg11 ;
  double HSMHV_rdvg12 ;
  double HSMHV_rd20 ;
  double HSMHV_qovsm ; 
  double HSMHV_ldrift ; 
  double HSMHV_rd21 ;
  double HSMHV_rd22 ;
  double HSMHV_rd22d ;
  double HSMHV_rd23 ;
  double HSMHV_rd24 ;
  double HSMHV_rd25 ;
  double HSMHV_rd26 ;
  double HSMHV_rdvdl ;
  double HSMHV_rdvdlp ;
  double HSMHV_rdvds ;
  double HSMHV_rdvdsp ;
  double HSMHV_rd23l ;
  double HSMHV_rd23lp ;
  double HSMHV_rd23s ;
  double HSMHV_rd23sp ;
  double HSMHV_rds ;
  double HSMHV_rdsp ;

  double HSMHV_rdvd ;
  double HSMHV_rdvb ;

  double HSMHV_rdvsub ; /* substrate effect */
  double HSMHV_rdvdsub ; /* substrate effect */
  double HSMHV_ddrift ;  /* substrate effect */
  double HSMHV_vbisub ;  /* substrate effect */
  double HSMHV_nsubsub ; /* substrate effect */

  double HSMHV_rth0 ;
  double HSMHV_cth0 ;
  double HSMHV_powrat ;

  double HSMHV_tcjbd ;
  double HSMHV_tcjbs ;
  double HSMHV_tcjbdsw ;
  double HSMHV_tcjbssw ;
  double HSMHV_tcjbdswg ;
  double HSMHV_tcjbsswg ;


  double HSMHV_rdtemp1 ;
  double HSMHV_rdtemp2 ;
  double HSMHV_rth0r ; /* heat radiation for SHE */
  double HSMHV_rdvdtemp1 ;
  double HSMHV_rdvdtemp2 ;
  double HSMHV_rth0w ;
  double HSMHV_rth0wp ;
  double HSMHV_rth0nf ;

  double HSMHV_rthtemp1 ;
  double HSMHV_rthtemp2 ;
  double HSMHV_prattemp1 ;
  double HSMHV_prattemp2 ;


  double HSMHV_cvdsover ;
  double HSMHV_shemax;

  /* binning parameters */
  double HSMHV_lmin ;
  double HSMHV_lmax ;
  double HSMHV_wmin ;
  double HSMHV_wmax ;
  double HSMHV_lbinn ;
  double HSMHV_wbinn ;

  /* Length dependence */
  double HSMHV_lvmax ;
  double HSMHV_lbgtmp1 ;
  double HSMHV_lbgtmp2 ;
  double HSMHV_leg0 ;
  double HSMHV_lvfbover ;
  double HSMHV_lnover ;
  double HSMHV_lnovers ;
  double HSMHV_lwl2 ;
  double HSMHV_lvfbc ;
  double HSMHV_lnsubc ;
  double HSMHV_lnsubp ;
  double HSMHV_lscp1 ;
  double HSMHV_lscp2 ;
  double HSMHV_lscp3 ;
  double HSMHV_lsc1 ;
  double HSMHV_lsc2 ;
  double HSMHV_lsc3 ;
  double HSMHV_lpgd1 ;
  double HSMHV_lpgd3 ;
  double HSMHV_lndep ;
  double HSMHV_lninv ;
  double HSMHV_lmuecb0 ;
  double HSMHV_lmuecb1 ;
  double HSMHV_lmueph1 ;
  double HSMHV_lvtmp ;
  double HSMHV_lwvth0 ;
  double HSMHV_lmuesr1 ;
  double HSMHV_lmuetmp ;
  double HSMHV_lsub1 ;
  double HSMHV_lsub2 ;
  double HSMHV_lsvds ;
  double HSMHV_lsvbs ;
  double HSMHV_lsvgs ;
  double HSMHV_lfn1 ;
  double HSMHV_lfn2 ;
  double HSMHV_lfn3 ;
  double HSMHV_lfvbs ;
  double HSMHV_lnsti ;
  double HSMHV_lwsti ;
  double HSMHV_lscsti1 ;
  double HSMHV_lscsti2 ;
  double HSMHV_lvthsti ;
  double HSMHV_lmuesti1 ;
  double HSMHV_lmuesti2 ;
  double HSMHV_lmuesti3 ;
  double HSMHV_lnsubpsti1 ;
  double HSMHV_lnsubpsti2 ;
  double HSMHV_lnsubpsti3 ;
  double HSMHV_lcgso ;
  double HSMHV_lcgdo ;
  double HSMHV_ljs0 ;
  double HSMHV_ljs0sw ;
  double HSMHV_lnj ;
  double HSMHV_lcisbk ;
  double HSMHV_lclm1 ;
  double HSMHV_lclm2 ;
  double HSMHV_lclm3 ;
  double HSMHV_lwfc ;
  double HSMHV_lgidl1 ;
  double HSMHV_lgidl2 ;
  double HSMHV_lgleak1 ;
  double HSMHV_lgleak2 ;
  double HSMHV_lgleak3 ;
  double HSMHV_lgleak6 ;
  double HSMHV_lglksd1 ;
  double HSMHV_lglksd2 ;
  double HSMHV_lglkb1 ;
  double HSMHV_lglkb2 ;
  double HSMHV_lnftrp ;
  double HSMHV_lnfalp ;
  double HSMHV_lpthrou ;
  double HSMHV_lvdiffj ;
  double HSMHV_libpc1 ;
  double HSMHV_libpc2 ;
  double HSMHV_lcgbo ;
  double HSMHV_lcvdsover ;
  double HSMHV_lfalph ;
  double HSMHV_lnpext ;
  double HSMHV_lpowrat ;
  double HSMHV_lrd ;
  double HSMHV_lrd22 ;
  double HSMHV_lrd23 ;
  double HSMHV_lrd24 ;
  double HSMHV_lrdict1 ;
  double HSMHV_lrdov13 ;
  double HSMHV_lrdslp1 ;
  double HSMHV_lrdvb ;
  double HSMHV_lrdvd ;
  double HSMHV_lrdvg11 ;
  double HSMHV_lrs ;
  double HSMHV_lrth0 ;
  double HSMHV_lvover ;

  /* Width dependence */
  double HSMHV_wvmax ;
  double HSMHV_wbgtmp1 ;
  double HSMHV_wbgtmp2 ;
  double HSMHV_weg0 ;
  double HSMHV_wvfbover ;
  double HSMHV_wnover ;
  double HSMHV_wnovers ;
  double HSMHV_wwl2 ;
  double HSMHV_wvfbc ;
  double HSMHV_wnsubc ;
  double HSMHV_wnsubp ;
  double HSMHV_wscp1 ;
  double HSMHV_wscp2 ;
  double HSMHV_wscp3 ;
  double HSMHV_wsc1 ;
  double HSMHV_wsc2 ;
  double HSMHV_wsc3 ;
  double HSMHV_wpgd1 ;
  double HSMHV_wpgd3 ;
  double HSMHV_wndep ;
  double HSMHV_wninv ;
  double HSMHV_wmuecb0 ;
  double HSMHV_wmuecb1 ;
  double HSMHV_wmueph1 ;
  double HSMHV_wvtmp ;
  double HSMHV_wwvth0 ;
  double HSMHV_wmuesr1 ;
  double HSMHV_wmuetmp ;
  double HSMHV_wsub1 ;
  double HSMHV_wsub2 ;
  double HSMHV_wsvds ;
  double HSMHV_wsvbs ;
  double HSMHV_wsvgs ;
  double HSMHV_wfn1 ;
  double HSMHV_wfn2 ;
  double HSMHV_wfn3 ;
  double HSMHV_wfvbs ;
  double HSMHV_wnsti ;
  double HSMHV_wwsti ;
  double HSMHV_wscsti1 ;
  double HSMHV_wscsti2 ;
  double HSMHV_wvthsti ;
  double HSMHV_wmuesti1 ;
  double HSMHV_wmuesti2 ;
  double HSMHV_wmuesti3 ;
  double HSMHV_wnsubpsti1 ;
  double HSMHV_wnsubpsti2 ;
  double HSMHV_wnsubpsti3 ;
  double HSMHV_wcgso ;
  double HSMHV_wcgdo ;
  double HSMHV_wjs0 ;
  double HSMHV_wjs0sw ;
  double HSMHV_wnj ;
  double HSMHV_wcisbk ;
  double HSMHV_wclm1 ;
  double HSMHV_wclm2 ;
  double HSMHV_wclm3 ;
  double HSMHV_wwfc ;
  double HSMHV_wgidl1 ;
  double HSMHV_wgidl2 ;
  double HSMHV_wgleak1 ;
  double HSMHV_wgleak2 ;
  double HSMHV_wgleak3 ;
  double HSMHV_wgleak6 ;
  double HSMHV_wglksd1 ;
  double HSMHV_wglksd2 ;
  double HSMHV_wglkb1 ;
  double HSMHV_wglkb2 ;
  double HSMHV_wnftrp ;
  double HSMHV_wnfalp ;
  double HSMHV_wpthrou ;
  double HSMHV_wvdiffj ;
  double HSMHV_wibpc1 ;
  double HSMHV_wibpc2 ;
  double HSMHV_wcgbo ;
  double HSMHV_wcvdsover ;
  double HSMHV_wfalph ;
  double HSMHV_wnpext ;
  double HSMHV_wpowrat ;
  double HSMHV_wrd ;
  double HSMHV_wrd22 ;
  double HSMHV_wrd23 ;
  double HSMHV_wrd24 ;
  double HSMHV_wrdict1 ;
  double HSMHV_wrdov13 ;
  double HSMHV_wrdslp1 ;
  double HSMHV_wrdvb ;
  double HSMHV_wrdvd ;
  double HSMHV_wrdvg11 ;
  double HSMHV_wrs ;
  double HSMHV_wrth0 ;
  double HSMHV_wvover ;

  /* Cross-term dependence */
  double HSMHV_pvmax ;
  double HSMHV_pbgtmp1 ;
  double HSMHV_pbgtmp2 ;
  double HSMHV_peg0 ;
  double HSMHV_pvfbover ;
  double HSMHV_pnover ;
  double HSMHV_pnovers ;
  double HSMHV_pwl2 ;
  double HSMHV_pvfbc ;
  double HSMHV_pnsubc ;
  double HSMHV_pnsubp ;
  double HSMHV_pscp1 ;
  double HSMHV_pscp2 ;
  double HSMHV_pscp3 ;
  double HSMHV_psc1 ;
  double HSMHV_psc2 ;
  double HSMHV_psc3 ;
  double HSMHV_ppgd1 ;
  double HSMHV_ppgd3 ;
  double HSMHV_pndep ;
  double HSMHV_pninv ;
  double HSMHV_pmuecb0 ;
  double HSMHV_pmuecb1 ;
  double HSMHV_pmueph1 ;
  double HSMHV_pvtmp ;
  double HSMHV_pwvth0 ;
  double HSMHV_pmuesr1 ;
  double HSMHV_pmuetmp ;
  double HSMHV_psub1 ;
  double HSMHV_psub2 ;
  double HSMHV_psvds ;
  double HSMHV_psvbs ;
  double HSMHV_psvgs ;
  double HSMHV_pfn1 ;
  double HSMHV_pfn2 ;
  double HSMHV_pfn3 ;
  double HSMHV_pfvbs ;
  double HSMHV_pnsti ;
  double HSMHV_pwsti ;
  double HSMHV_pscsti1 ;
  double HSMHV_pscsti2 ;
  double HSMHV_pvthsti ;
  double HSMHV_pmuesti1 ;
  double HSMHV_pmuesti2 ;
  double HSMHV_pmuesti3 ;
  double HSMHV_pnsubpsti1 ;
  double HSMHV_pnsubpsti2 ;
  double HSMHV_pnsubpsti3 ;
  double HSMHV_pcgso ;
  double HSMHV_pcgdo ;
  double HSMHV_pjs0 ;
  double HSMHV_pjs0sw ;
  double HSMHV_pnj ;
  double HSMHV_pcisbk ;
  double HSMHV_pclm1 ;
  double HSMHV_pclm2 ;
  double HSMHV_pclm3 ;
  double HSMHV_pwfc ;
  double HSMHV_pgidl1 ;
  double HSMHV_pgidl2 ;
  double HSMHV_pgleak1 ;
  double HSMHV_pgleak2 ;
  double HSMHV_pgleak3 ;
  double HSMHV_pgleak6 ;
  double HSMHV_pglksd1 ;
  double HSMHV_pglksd2 ;
  double HSMHV_pglkb1 ;
  double HSMHV_pglkb2 ;
  double HSMHV_pnftrp ;
  double HSMHV_pnfalp ;
  double HSMHV_ppthrou ;
  double HSMHV_pvdiffj ;
  double HSMHV_pibpc1 ;
  double HSMHV_pibpc2 ;
  double HSMHV_pcgbo ;
  double HSMHV_pcvdsover ;
  double HSMHV_pfalph ;
  double HSMHV_pnpext ;
  double HSMHV_ppowrat ;
  double HSMHV_prd ;
  double HSMHV_prd22 ;
  double HSMHV_prd23 ;
  double HSMHV_prd24 ;
  double HSMHV_prdict1 ;
  double HSMHV_prdov13 ;
  double HSMHV_prdslp1 ;
  double HSMHV_prdvb ;
  double HSMHV_prdvd ;
  double HSMHV_prdvg11 ;
  double HSMHV_prs ;
  double HSMHV_prth0 ;
  double HSMHV_pvover ;

  /* internal variables */
  double HSMHV_vcrit ;
  int HSMHV_flg_qme ;
  double HSMHV_qme12 ;
  double HSMHV_ktnom ;

  double HSMHVvgsMax;
  double HSMHVvgdMax;
  double HSMHVvgbMax;
  double HSMHVvdsMax;
  double HSMHVvbsMax;
  double HSMHVvbdMax;
  double HSMHVvgsrMax;
  double HSMHVvgdrMax;
  double HSMHVvgbrMax;
  double HSMHVvbsrMax;
  double HSMHVvbdrMax;

  HSMHVmodelMKSParam modelMKS ; /* unit-converted parameters */


  /* flag for model */
  unsigned HSMHV_type_Given  :1;
  unsigned HSMHV_level_Given  :1;
  unsigned HSMHV_info_Given  :1;
  unsigned HSMHV_noise_Given :1;
  unsigned HSMHV_version_Given :1;
  unsigned HSMHV_show_Given :1;
  unsigned HSMHV_corsrd_Given  :1;
  unsigned HSMHV_corg_Given    :1;
  unsigned HSMHV_coiprv_Given  :1;
  unsigned HSMHV_copprv_Given  :1;
  unsigned HSMHV_coadov_Given  :1;
  unsigned HSMHV_coisub_Given  :1;
  unsigned HSMHV_coiigs_Given  :1;
  unsigned HSMHV_cogidl_Given  :1;
  unsigned HSMHV_coovlp_Given  :1;
  unsigned HSMHV_coovlps_Given  :1;
  unsigned HSMHV_coflick_Given  :1;
  unsigned HSMHV_coisti_Given  :1;
  unsigned HSMHV_conqs_Given  :1;
  unsigned HSMHV_corbnet_Given  :1;
  unsigned HSMHV_cothrml_Given  :1;
  unsigned HSMHV_coign_Given  :1;      /* Induced gate noise */
  unsigned HSMHV_codfm_Given  :1;      /* DFM */
  unsigned HSMHV_coqovsm_Given  :1;
  unsigned HSMHV_coselfheat_Given  :1; /* Self-heating model */
  unsigned HSMHV_cosubnode_Given  :1;  /* switch tempNode to subNode */
  unsigned HSMHV_cosym_Given  :1;      /* Symmetry model for HV */
  unsigned HSMHV_cotemp_Given  :1;
  unsigned HSMHV_coldrift_Given  :1;
  unsigned HSMHV_kappa_Given :1;  
  unsigned HSMHV_pthrou_Given :1;
  unsigned HSMHV_vdiffj_Given :1; 
  unsigned HSMHV_vmax_Given  :1;
  unsigned HSMHV_vmaxt1_Given  :1;
  unsigned HSMHV_vmaxt2_Given  :1;
  unsigned HSMHV_bgtmp1_Given  :1;
  unsigned HSMHV_bgtmp2_Given  :1;
  unsigned HSMHV_eg0_Given  :1;
  unsigned HSMHV_tox_Given  :1;
  unsigned HSMHV_xld_Given  :1;
  unsigned HSMHV_xldld_Given  :1;
  unsigned HSMHV_xwdld_Given  :1;
  unsigned HSMHV_lover_Given  :1;
  unsigned HSMHV_lovers_Given  :1;
  unsigned HSMHV_rdov11_Given  :1;
  unsigned HSMHV_rdov12_Given  :1;
  unsigned HSMHV_rdov13_Given  :1;
  unsigned HSMHV_rdslp1_Given  :1;
  unsigned HSMHV_rdict1_Given  :1;
  unsigned HSMHV_rdslp2_Given  :1;
  unsigned HSMHV_rdict2_Given  :1;
  unsigned HSMHV_loverld_Given  :1;
  unsigned HSMHV_ldrift1_Given  :1;
  unsigned HSMHV_ldrift2_Given  :1;
  unsigned HSMHV_ldrift1s_Given  :1;
  unsigned HSMHV_ldrift2s_Given  :1;
  unsigned HSMHV_subld1_Given  :1;
  unsigned HSMHV_subld2_Given  :1;
  unsigned HSMHV_ddltmax_Given  :1;
  unsigned HSMHV_ddltslp_Given  :1;
  unsigned HSMHV_ddltict_Given  :1;
  unsigned HSMHV_vfbover_Given  :1;
  unsigned HSMHV_nover_Given  :1;
  unsigned HSMHV_novers_Given  :1;
  unsigned HSMHV_xwd_Given  :1; 
  unsigned HSMHV_xwdc_Given  :1; 
  unsigned HSMHV_xl_Given  :1;
  unsigned HSMHV_xw_Given  :1;
  unsigned HSMHV_saref_Given  :1;
  unsigned HSMHV_sbref_Given  :1;
  unsigned HSMHV_ll_Given  :1;
  unsigned HSMHV_lld_Given  :1;
  unsigned HSMHV_lln_Given  :1;
  unsigned HSMHV_wl_Given  :1;
  unsigned HSMHV_wl1_Given  :1;
  unsigned HSMHV_wl1p_Given  :1;
  unsigned HSMHV_wl2_Given  :1;
  unsigned HSMHV_wl2p_Given  :1;
  unsigned HSMHV_wld_Given  :1;
  unsigned HSMHV_wln_Given  :1; 
  unsigned HSMHV_xqy_Given  :1;   
  unsigned HSMHV_xqy1_Given  :1;   
  unsigned HSMHV_xqy2_Given  :1;   
  unsigned HSMHV_rs_Given  :1;
  unsigned HSMHV_rd_Given  :1;
  unsigned HSMHV_rsh_Given  :1;
  unsigned HSMHV_rshg_Given  :1;
/*   unsigned HSMHV_ngcon_Given  :1; */
/*   unsigned HSMHV_xgw_Given  :1; */
/*   unsigned HSMHV_xgl_Given  :1; */
/*   unsigned HSMHV_nf_Given  :1; */
  unsigned HSMHV_vfbc_Given  :1;
  unsigned HSMHV_vbi_Given  :1;
  unsigned HSMHV_nsubc_Given  :1;
  unsigned HSMHV_parl2_Given  :1;
  unsigned HSMHV_lp_Given  :1;
  unsigned HSMHV_nsubp_Given  :1;
  unsigned HSMHV_nsubp0_Given  :1;
  unsigned HSMHV_nsubwp_Given  :1;
  unsigned HSMHV_scp1_Given  :1;
  unsigned HSMHV_scp2_Given  :1;
  unsigned HSMHV_scp3_Given  :1;
  unsigned HSMHV_sc1_Given  :1;
  unsigned HSMHV_sc2_Given  :1;
  unsigned HSMHV_sc3_Given  :1;
  unsigned HSMHV_sc4_Given  :1;
  unsigned HSMHV_pgd1_Given  :1;
  unsigned HSMHV_pgd2_Given  :1;
  unsigned HSMHV_pgd3_Given  :1;
  unsigned HSMHV_pgd4_Given  :1;
  unsigned HSMHV_ndep_Given  :1;
  unsigned HSMHV_ndepl_Given  :1;
  unsigned HSMHV_ndeplp_Given  :1;
  unsigned HSMHV_ninv_Given  :1;
  unsigned HSMHV_muecb0_Given  :1;
  unsigned HSMHV_muecb1_Given  :1;
  unsigned HSMHV_mueph1_Given  :1;
  unsigned HSMHV_mueph0_Given  :1;
  unsigned HSMHV_muephw_Given  :1;
  unsigned HSMHV_muepwp_Given  :1;
  unsigned HSMHV_muephl_Given  :1;
  unsigned HSMHV_mueplp_Given  :1;
  unsigned HSMHV_muephs_Given  :1;
  unsigned HSMHV_muepsp_Given  :1;
  unsigned HSMHV_vtmp_Given  :1;
  unsigned HSMHV_wvth0_Given  :1;
  unsigned HSMHV_muesr1_Given  :1;
  unsigned HSMHV_muesr0_Given  :1;
  unsigned HSMHV_muesrl_Given  :1;
  unsigned HSMHV_mueslp_Given  :1;
  unsigned HSMHV_muesrw_Given  :1;
  unsigned HSMHV_mueswp_Given  :1;
  unsigned HSMHV_bb_Given  :1;
  unsigned HSMHV_sub1_Given  :1;
  unsigned HSMHV_sub2_Given  :1;
  unsigned HSMHV_svgs_Given  :1; 
  unsigned HSMHV_svbs_Given  :1; 
  unsigned HSMHV_svbsl_Given  :1; 
  unsigned HSMHV_svds_Given  :1; 
  unsigned HSMHV_slg_Given  :1; 
  unsigned HSMHV_sub1l_Given  :1; 
  unsigned HSMHV_sub2l_Given  :1;  
  unsigned HSMHV_fn1_Given  :1;   
  unsigned HSMHV_fn2_Given  :1;  
  unsigned HSMHV_fn3_Given  :1;
  unsigned HSMHV_fvbs_Given  :1;
  unsigned HSMHV_svgsl_Given  :1;
  unsigned HSMHV_svgslp_Given  :1;
  unsigned HSMHV_svgswp_Given  :1;
  unsigned HSMHV_svgsw_Given  :1;
  unsigned HSMHV_svbslp_Given  :1;
  unsigned HSMHV_slgl_Given  :1;
  unsigned HSMHV_slglp_Given  :1;
  unsigned HSMHV_sub1lp_Given  :1;
  unsigned HSMHV_nsti_Given  :1;  
  unsigned HSMHV_wsti_Given  :1;
  unsigned HSMHV_wstil_Given  :1;
  unsigned HSMHV_wstilp_Given  :1;
  unsigned HSMHV_wstiw_Given  :1;
  unsigned HSMHV_wstiwp_Given  :1;
  unsigned HSMHV_scsti1_Given  :1;
  unsigned HSMHV_scsti2_Given  :1;
  unsigned HSMHV_vthsti_Given  :1;
  unsigned HSMHV_vdsti_Given  :1;
  unsigned HSMHV_muesti1_Given  :1;
  unsigned HSMHV_muesti2_Given  :1;
  unsigned HSMHV_muesti3_Given  :1;
  unsigned HSMHV_nsubpsti1_Given  :1;
  unsigned HSMHV_nsubpsti2_Given  :1;
  unsigned HSMHV_nsubpsti3_Given  :1;
  unsigned HSMHV_lpext_Given  :1;
  unsigned HSMHV_npext_Given  :1;
  unsigned HSMHV_scp22_Given  :1;
  unsigned HSMHV_scp21_Given  :1;
  unsigned HSMHV_bs1_Given  :1;
  unsigned HSMHV_bs2_Given  :1;
  unsigned HSMHV_cgso_Given  :1;
  unsigned HSMHV_cgdo_Given  :1;
  unsigned HSMHV_cgbo_Given  :1;
  unsigned HSMHV_tpoly_Given  :1;
  unsigned HSMHV_js0_Given  :1;
  unsigned HSMHV_js0sw_Given  :1;
  unsigned HSMHV_nj_Given  :1;
  unsigned HSMHV_njsw_Given  :1;  
  unsigned HSMHV_xti_Given  :1;
  unsigned HSMHV_cj_Given  :1;
  unsigned HSMHV_cjsw_Given  :1;
  unsigned HSMHV_cjswg_Given  :1;
  unsigned HSMHV_mj_Given  :1;
  unsigned HSMHV_mjsw_Given  :1;
  unsigned HSMHV_mjswg_Given  :1;
  unsigned HSMHV_xti2_Given  :1;
  unsigned HSMHV_cisb_Given  :1;
  unsigned HSMHV_cvb_Given  :1;
  unsigned HSMHV_ctemp_Given  :1;
  unsigned HSMHV_cisbk_Given  :1;
  unsigned HSMHV_cvbk_Given  :1;
  unsigned HSMHV_divx_Given  :1;
  unsigned HSMHV_pb_Given  :1;
  unsigned HSMHV_pbsw_Given  :1;
  unsigned HSMHV_pbswg_Given  :1;
  unsigned HSMHV_clm1_Given  :1;
  unsigned HSMHV_clm2_Given  :1;
  unsigned HSMHV_clm3_Given  :1;
  unsigned HSMHV_clm5_Given  :1;
  unsigned HSMHV_clm6_Given  :1;
  unsigned HSMHV_muetmp_Given  :1;
  unsigned HSMHV_vover_Given  :1;
  unsigned HSMHV_voverp_Given  :1;
  unsigned HSMHV_vovers_Given  :1;
  unsigned HSMHV_voversp_Given  :1;
  unsigned HSMHV_wfc_Given  :1;
  unsigned HSMHV_nsubcw_Given  :1;
  unsigned HSMHV_nsubcwp_Given  :1;
  unsigned HSMHV_qme1_Given  :1;
  unsigned HSMHV_qme2_Given  :1;
  unsigned HSMHV_qme3_Given  :1;
  unsigned HSMHV_gidl1_Given  :1;
  unsigned HSMHV_gidl2_Given  :1;
  unsigned HSMHV_gidl3_Given  :1;
  unsigned HSMHV_gidl4_Given  :1;
  unsigned HSMHV_gidl5_Given  :1;
  unsigned HSMHV_gleak1_Given  :1;
  unsigned HSMHV_gleak2_Given  :1;
  unsigned HSMHV_gleak3_Given  :1;
  unsigned HSMHV_gleak4_Given  :1;
  unsigned HSMHV_gleak5_Given  :1;
  unsigned HSMHV_gleak6_Given  :1;
  unsigned HSMHV_gleak7_Given  :1;
  unsigned HSMHV_glpart1_Given  :1;
  unsigned HSMHV_glksd1_Given  :1;
  unsigned HSMHV_glksd2_Given  :1;
  unsigned HSMHV_glksd3_Given  :1;
  unsigned HSMHV_glkb1_Given  :1;
  unsigned HSMHV_glkb2_Given  :1;
  unsigned HSMHV_glkb3_Given  :1;
  unsigned HSMHV_egig_Given  :1;
  unsigned HSMHV_igtemp2_Given  :1;
  unsigned HSMHV_igtemp3_Given  :1;
  unsigned HSMHV_vzadd0_Given  :1;
  unsigned HSMHV_pzadd0_Given  :1;
  unsigned HSMHV_nftrp_Given  :1;
  unsigned HSMHV_nfalp_Given  :1;
  unsigned HSMHV_cit_Given  :1;
  unsigned HSMHV_falph_Given  :1;
  unsigned HSMHV_dly1_Given :1;
  unsigned HSMHV_dly2_Given :1;
  unsigned HSMHV_dly3_Given :1;
  unsigned HSMHV_dlyov_Given :1;
  unsigned HSMHV_tnom_Given :1;
  unsigned HSMHV_ovslp_Given :1;
  unsigned HSMHV_ovmag_Given :1;
  unsigned HSMHV_gbmin_Given :1;
  unsigned HSMHV_rbpb_Given :1;
  unsigned HSMHV_rbpd_Given :1;
  unsigned HSMHV_rbps_Given :1;
  unsigned HSMHV_rbdb_Given :1;
  unsigned HSMHV_rbsb_Given :1;
  unsigned HSMHV_ibpc1_Given :1;
  unsigned HSMHV_ibpc2_Given :1;
  unsigned HSMHV_mphdfm_Given :1;
  unsigned HSMHV_rdvg11_Given  :1;
  unsigned HSMHV_rdvg12_Given  :1;
  unsigned HSMHV_qovsm_Given  :1;
  unsigned HSMHV_ldrift_Given  :1;
  unsigned HSMHV_rd20_Given  :1;
  unsigned HSMHV_rd21_Given  :1;
  unsigned HSMHV_rd22_Given  :1;
  unsigned HSMHV_rd22d_Given :1;
  unsigned HSMHV_rd23_Given  :1;
  unsigned HSMHV_rd24_Given  :1;
  unsigned HSMHV_rd25_Given  :1;
  unsigned HSMHV_rd26_Given  :1;
  unsigned HSMHV_rdvdl_Given  :1;
  unsigned HSMHV_rdvdlp_Given  :1;
  unsigned HSMHV_rdvds_Given  :1;
  unsigned HSMHV_rdvdsp_Given  :1;
  unsigned HSMHV_rd23l_Given  :1;
  unsigned HSMHV_rd23lp_Given  :1;
  unsigned HSMHV_rd23s_Given  :1;
  unsigned HSMHV_rd23sp_Given  :1;
  unsigned HSMHV_rds_Given  :1;
  unsigned HSMHV_rdsp_Given  :1;
  unsigned HSMHV_vbsmin_Given  :1;
  unsigned HSMHV_ninvd_Given  :1;
  unsigned HSMHV_ninvdw_Given  :1;
  unsigned HSMHV_ninvdwp_Given  :1;
  unsigned HSMHV_ninvdt1_Given  :1;
  unsigned HSMHV_ninvdt2_Given  :1;
  unsigned HSMHV_rdvb_Given  :1;
  unsigned HSMHV_rth0nf_Given  :1;

  unsigned HSMHV_rthtemp1_Given  :1;
  unsigned HSMHV_rthtemp2_Given  :1;
  unsigned HSMHV_prattemp1_Given  :1;
  unsigned HSMHV_prattemp2_Given  :1;


  unsigned HSMHV_rth0_Given :1;
  unsigned HSMHV_cth0_Given :1;
  unsigned HSMHV_powrat_Given :1;


  unsigned HSMHV_tcjbd_Given :1;
  unsigned HSMHV_tcjbs_Given :1;
  unsigned HSMHV_tcjbdsw_Given :1;
  unsigned HSMHV_tcjbssw_Given :1;
  unsigned HSMHV_tcjbdswg_Given :1;
  unsigned HSMHV_tcjbsswg_Given :1;


/*   unsigned HSMHV_wth0_Given :1; */
  unsigned HSMHV_qdftvd_Given  :1;
  unsigned HSMHV_rdvd_Given  :1;
  unsigned HSMHV_rdtemp1_Given :1;
  unsigned HSMHV_rdtemp2_Given :1;
  unsigned HSMHV_rth0r_Given :1;
  unsigned HSMHV_rdvdtemp1_Given :1;
  unsigned HSMHV_rdvdtemp2_Given :1;
  unsigned HSMHV_rth0w_Given :1;
  unsigned HSMHV_rth0wp_Given :1;

  unsigned HSMHV_cvdsover_Given :1;

  /* substrate effect */
  unsigned HSMHV_rdvsub_Given  :1;  /* substrate effect */
  unsigned HSMHV_rdvdsub_Given  :1; /* substrate effect */
  unsigned HSMHV_ddrift_Given  :1;  /* substrate effect */
  unsigned HSMHV_vbisub_Given  :1;  /* substrate effect */
  unsigned HSMHV_nsubsub_Given  :1; /* substrate effect */
  unsigned HSMHV_shemax_Given :1;

  /* binning parameters */
  unsigned HSMHV_lmin_Given :1;
  unsigned HSMHV_lmax_Given :1;
  unsigned HSMHV_wmin_Given :1;
  unsigned HSMHV_wmax_Given :1;
  unsigned HSMHV_lbinn_Given :1;
  unsigned HSMHV_wbinn_Given :1;

  /* Length dependence */
  unsigned HSMHV_lvmax_Given :1;
  unsigned HSMHV_lbgtmp1_Given :1;
  unsigned HSMHV_lbgtmp2_Given :1;
  unsigned HSMHV_leg0_Given :1;
  unsigned HSMHV_lvfbover_Given :1;
  unsigned HSMHV_lnover_Given :1;
  unsigned HSMHV_lnovers_Given :1;
  unsigned HSMHV_lwl2_Given :1;
  unsigned HSMHV_lvfbc_Given :1;
  unsigned HSMHV_lnsubc_Given :1;
  unsigned HSMHV_lnsubp_Given :1;
  unsigned HSMHV_lscp1_Given :1;
  unsigned HSMHV_lscp2_Given :1;
  unsigned HSMHV_lscp3_Given :1;
  unsigned HSMHV_lsc1_Given :1;
  unsigned HSMHV_lsc2_Given :1;
  unsigned HSMHV_lsc3_Given :1;
  unsigned HSMHV_lpgd1_Given :1;
  unsigned HSMHV_lpgd3_Given :1;
  unsigned HSMHV_lndep_Given :1;
  unsigned HSMHV_lninv_Given :1;
  unsigned HSMHV_lmuecb0_Given :1;
  unsigned HSMHV_lmuecb1_Given :1;
  unsigned HSMHV_lmueph1_Given :1;
  unsigned HSMHV_lvtmp_Given :1;
  unsigned HSMHV_lwvth0_Given :1;
  unsigned HSMHV_lmuesr1_Given :1;
  unsigned HSMHV_lmuetmp_Given :1;
  unsigned HSMHV_lsub1_Given :1;
  unsigned HSMHV_lsub2_Given :1;
  unsigned HSMHV_lsvds_Given :1;
  unsigned HSMHV_lsvbs_Given :1;
  unsigned HSMHV_lsvgs_Given :1;
  unsigned HSMHV_lfn1_Given :1;
  unsigned HSMHV_lfn2_Given :1;
  unsigned HSMHV_lfn3_Given :1;
  unsigned HSMHV_lfvbs_Given :1;
  unsigned HSMHV_lnsti_Given :1;
  unsigned HSMHV_lwsti_Given :1;
  unsigned HSMHV_lscsti1_Given :1;
  unsigned HSMHV_lscsti2_Given :1;
  unsigned HSMHV_lvthsti_Given :1;
  unsigned HSMHV_lmuesti1_Given :1;
  unsigned HSMHV_lmuesti2_Given :1;
  unsigned HSMHV_lmuesti3_Given :1;
  unsigned HSMHV_lnsubpsti1_Given :1;
  unsigned HSMHV_lnsubpsti2_Given :1;
  unsigned HSMHV_lnsubpsti3_Given :1;
  unsigned HSMHV_lcgso_Given :1;
  unsigned HSMHV_lcgdo_Given :1;
  unsigned HSMHV_ljs0_Given :1;
  unsigned HSMHV_ljs0sw_Given :1;
  unsigned HSMHV_lnj_Given :1;
  unsigned HSMHV_lcisbk_Given :1;
  unsigned HSMHV_lclm1_Given :1;
  unsigned HSMHV_lclm2_Given :1;
  unsigned HSMHV_lclm3_Given :1;
  unsigned HSMHV_lwfc_Given :1;
  unsigned HSMHV_lgidl1_Given :1;
  unsigned HSMHV_lgidl2_Given :1;
  unsigned HSMHV_lgleak1_Given :1;
  unsigned HSMHV_lgleak2_Given :1;
  unsigned HSMHV_lgleak3_Given :1;
  unsigned HSMHV_lgleak6_Given :1;
  unsigned HSMHV_lglksd1_Given :1;
  unsigned HSMHV_lglksd2_Given :1;
  unsigned HSMHV_lglkb1_Given :1;
  unsigned HSMHV_lglkb2_Given :1;
  unsigned HSMHV_lnftrp_Given :1;
  unsigned HSMHV_lnfalp_Given :1;
  unsigned HSMHV_lpthrou_Given :1;
  unsigned HSMHV_lvdiffj_Given :1;
  unsigned HSMHV_libpc1_Given :1;
  unsigned HSMHV_libpc2_Given :1;
  unsigned HSMHV_lcgbo_Given :1;
  unsigned HSMHV_lcvdsover_Given :1;
  unsigned HSMHV_lfalph_Given :1;
  unsigned HSMHV_lnpext_Given :1;
  unsigned HSMHV_lpowrat_Given :1;
  unsigned HSMHV_lrd_Given :1;
  unsigned HSMHV_lrd22_Given :1;
  unsigned HSMHV_lrd23_Given :1;
  unsigned HSMHV_lrd24_Given :1;
  unsigned HSMHV_lrdict1_Given :1;
  unsigned HSMHV_lrdov13_Given :1;
  unsigned HSMHV_lrdslp1_Given :1;
  unsigned HSMHV_lrdvb_Given :1;
  unsigned HSMHV_lrdvd_Given :1;
  unsigned HSMHV_lrdvg11_Given :1;
  unsigned HSMHV_lrs_Given :1;
  unsigned HSMHV_lrth0_Given :1;
  unsigned HSMHV_lvover_Given :1;

  /* Width dependence */
  unsigned HSMHV_wvmax_Given :1;
  unsigned HSMHV_wbgtmp1_Given :1;
  unsigned HSMHV_wbgtmp2_Given :1;
  unsigned HSMHV_weg0_Given :1;
  unsigned HSMHV_wvfbover_Given :1;
  unsigned HSMHV_wnover_Given :1;
  unsigned HSMHV_wnovers_Given :1;
  unsigned HSMHV_wwl2_Given :1;
  unsigned HSMHV_wvfbc_Given :1;
  unsigned HSMHV_wnsubc_Given :1;
  unsigned HSMHV_wnsubp_Given :1;
  unsigned HSMHV_wscp1_Given :1;
  unsigned HSMHV_wscp2_Given :1;
  unsigned HSMHV_wscp3_Given :1;
  unsigned HSMHV_wsc1_Given :1;
  unsigned HSMHV_wsc2_Given :1;
  unsigned HSMHV_wsc3_Given :1;
  unsigned HSMHV_wpgd1_Given :1;
  unsigned HSMHV_wpgd3_Given :1;
  unsigned HSMHV_wndep_Given :1;
  unsigned HSMHV_wninv_Given :1;
  unsigned HSMHV_wmuecb0_Given :1;
  unsigned HSMHV_wmuecb1_Given :1;
  unsigned HSMHV_wmueph1_Given :1;
  unsigned HSMHV_wvtmp_Given :1;
  unsigned HSMHV_wwvth0_Given :1;
  unsigned HSMHV_wmuesr1_Given :1;
  unsigned HSMHV_wmuetmp_Given :1;
  unsigned HSMHV_wsub1_Given :1;
  unsigned HSMHV_wsub2_Given :1;
  unsigned HSMHV_wsvds_Given :1;
  unsigned HSMHV_wsvbs_Given :1;
  unsigned HSMHV_wsvgs_Given :1;
  unsigned HSMHV_wfn1_Given :1;
  unsigned HSMHV_wfn2_Given :1;
  unsigned HSMHV_wfn3_Given :1;
  unsigned HSMHV_wfvbs_Given :1;
  unsigned HSMHV_wnsti_Given :1;
  unsigned HSMHV_wwsti_Given :1;
  unsigned HSMHV_wscsti1_Given :1;
  unsigned HSMHV_wscsti2_Given :1;
  unsigned HSMHV_wvthsti_Given :1;
  unsigned HSMHV_wmuesti1_Given :1;
  unsigned HSMHV_wmuesti2_Given :1;
  unsigned HSMHV_wmuesti3_Given :1;
  unsigned HSMHV_wnsubpsti1_Given :1;
  unsigned HSMHV_wnsubpsti2_Given :1;
  unsigned HSMHV_wnsubpsti3_Given :1;
  unsigned HSMHV_wcgso_Given :1;
  unsigned HSMHV_wcgdo_Given :1;
  unsigned HSMHV_wjs0_Given :1;
  unsigned HSMHV_wjs0sw_Given :1;
  unsigned HSMHV_wnj_Given :1;
  unsigned HSMHV_wcisbk_Given :1;
  unsigned HSMHV_wclm1_Given :1;
  unsigned HSMHV_wclm2_Given :1;
  unsigned HSMHV_wclm3_Given :1;
  unsigned HSMHV_wwfc_Given :1;
  unsigned HSMHV_wgidl1_Given :1;
  unsigned HSMHV_wgidl2_Given :1;
  unsigned HSMHV_wgleak1_Given :1;
  unsigned HSMHV_wgleak2_Given :1;
  unsigned HSMHV_wgleak3_Given :1;
  unsigned HSMHV_wgleak6_Given :1;
  unsigned HSMHV_wglksd1_Given :1;
  unsigned HSMHV_wglksd2_Given :1;
  unsigned HSMHV_wglkb1_Given :1;
  unsigned HSMHV_wglkb2_Given :1;
  unsigned HSMHV_wnftrp_Given :1;
  unsigned HSMHV_wnfalp_Given :1;
  unsigned HSMHV_wpthrou_Given :1;
  unsigned HSMHV_wvdiffj_Given :1;
  unsigned HSMHV_wibpc1_Given :1;
  unsigned HSMHV_wibpc2_Given :1;
  unsigned HSMHV_wcgbo_Given :1;
  unsigned HSMHV_wcvdsover_Given :1;
  unsigned HSMHV_wfalph_Given :1;
  unsigned HSMHV_wnpext_Given :1;
  unsigned HSMHV_wpowrat_Given :1;
  unsigned HSMHV_wrd_Given :1;
  unsigned HSMHV_wrd22_Given :1;
  unsigned HSMHV_wrd23_Given :1;
  unsigned HSMHV_wrd24_Given :1;
  unsigned HSMHV_wrdict1_Given :1;
  unsigned HSMHV_wrdov13_Given :1;
  unsigned HSMHV_wrdslp1_Given :1;
  unsigned HSMHV_wrdvb_Given :1;
  unsigned HSMHV_wrdvd_Given :1;
  unsigned HSMHV_wrdvg11_Given :1;
  unsigned HSMHV_wrs_Given :1;
  unsigned HSMHV_wrth0_Given :1;
  unsigned HSMHV_wvover_Given :1;

  /* Cross-term dependence */
  unsigned HSMHV_pvmax_Given :1;
  unsigned HSMHV_pbgtmp1_Given :1;
  unsigned HSMHV_pbgtmp2_Given :1;
  unsigned HSMHV_peg0_Given :1;
  unsigned HSMHV_pvfbover_Given :1;
  unsigned HSMHV_pnover_Given :1;
  unsigned HSMHV_pnovers_Given :1;
  unsigned HSMHV_pwl2_Given :1;
  unsigned HSMHV_pvfbc_Given :1;
  unsigned HSMHV_pnsubc_Given :1;
  unsigned HSMHV_pnsubp_Given :1;
  unsigned HSMHV_pscp1_Given :1;
  unsigned HSMHV_pscp2_Given :1;
  unsigned HSMHV_pscp3_Given :1;
  unsigned HSMHV_psc1_Given :1;
  unsigned HSMHV_psc2_Given :1;
  unsigned HSMHV_psc3_Given :1;
  unsigned HSMHV_ppgd1_Given :1;
  unsigned HSMHV_ppgd3_Given :1;
  unsigned HSMHV_pndep_Given :1;
  unsigned HSMHV_pninv_Given :1;
  unsigned HSMHV_pmuecb0_Given :1;
  unsigned HSMHV_pmuecb1_Given :1;
  unsigned HSMHV_pmueph1_Given :1;
  unsigned HSMHV_pvtmp_Given :1;
  unsigned HSMHV_pwvth0_Given :1;
  unsigned HSMHV_pmuesr1_Given :1;
  unsigned HSMHV_pmuetmp_Given :1;
  unsigned HSMHV_psub1_Given :1;
  unsigned HSMHV_psub2_Given :1;
  unsigned HSMHV_psvds_Given :1;
  unsigned HSMHV_psvbs_Given :1;
  unsigned HSMHV_psvgs_Given :1;
  unsigned HSMHV_pfn1_Given :1;
  unsigned HSMHV_pfn2_Given :1;
  unsigned HSMHV_pfn3_Given :1;
  unsigned HSMHV_pfvbs_Given :1;
  unsigned HSMHV_pnsti_Given :1;
  unsigned HSMHV_pwsti_Given :1;
  unsigned HSMHV_pscsti1_Given :1;
  unsigned HSMHV_pscsti2_Given :1;
  unsigned HSMHV_pvthsti_Given :1;
  unsigned HSMHV_pmuesti1_Given :1;
  unsigned HSMHV_pmuesti2_Given :1;
  unsigned HSMHV_pmuesti3_Given :1;
  unsigned HSMHV_pnsubpsti1_Given :1;
  unsigned HSMHV_pnsubpsti2_Given :1;
  unsigned HSMHV_pnsubpsti3_Given :1;
  unsigned HSMHV_pcgso_Given :1;
  unsigned HSMHV_pcgdo_Given :1;
  unsigned HSMHV_pjs0_Given :1;
  unsigned HSMHV_pjs0sw_Given :1;
  unsigned HSMHV_pnj_Given :1;
  unsigned HSMHV_pcisbk_Given :1;
  unsigned HSMHV_pclm1_Given :1;
  unsigned HSMHV_pclm2_Given :1;
  unsigned HSMHV_pclm3_Given :1;
  unsigned HSMHV_pwfc_Given :1;
  unsigned HSMHV_pgidl1_Given :1;
  unsigned HSMHV_pgidl2_Given :1;
  unsigned HSMHV_pgleak1_Given :1;
  unsigned HSMHV_pgleak2_Given :1;
  unsigned HSMHV_pgleak3_Given :1;
  unsigned HSMHV_pgleak6_Given :1;
  unsigned HSMHV_pglksd1_Given :1;
  unsigned HSMHV_pglksd2_Given :1;
  unsigned HSMHV_pglkb1_Given :1;
  unsigned HSMHV_pglkb2_Given :1;
  unsigned HSMHV_pnftrp_Given :1;
  unsigned HSMHV_pnfalp_Given :1;
  unsigned HSMHV_ppthrou_Given :1;
  unsigned HSMHV_pvdiffj_Given :1;
  unsigned HSMHV_pibpc1_Given :1;
  unsigned HSMHV_pibpc2_Given :1;
  unsigned HSMHV_pcgbo_Given :1;
  unsigned HSMHV_pcvdsover_Given :1;
  unsigned HSMHV_pfalph_Given :1;
  unsigned HSMHV_pnpext_Given :1;
  unsigned HSMHV_ppowrat_Given :1;
  unsigned HSMHV_prd_Given :1;
  unsigned HSMHV_prd22_Given :1;
  unsigned HSMHV_prd23_Given :1;
  unsigned HSMHV_prd24_Given :1;
  unsigned HSMHV_prdict1_Given :1;
  unsigned HSMHV_prdov13_Given :1;
  unsigned HSMHV_prdslp1_Given :1;
  unsigned HSMHV_prdvb_Given :1;
  unsigned HSMHV_prdvd_Given :1;
  unsigned HSMHV_prdvg11_Given :1;
  unsigned HSMHV_prs_Given :1;
  unsigned HSMHV_prth0_Given :1;
  unsigned HSMHV_pvover_Given :1;

  unsigned  HSMHVvgsMaxGiven  :1;
  unsigned  HSMHVvgdMaxGiven  :1;
  unsigned  HSMHVvgbMaxGiven  :1;
  unsigned  HSMHVvdsMaxGiven  :1;
  unsigned  HSMHVvbsMaxGiven  :1;
  unsigned  HSMHVvbdMaxGiven  :1;
  unsigned  HSMHVvgsrMaxGiven  :1;
  unsigned  HSMHVvgdrMaxGiven  :1;
  unsigned  HSMHVvgbrMaxGiven  :1;
  unsigned  HSMHVvbsrMaxGiven  :1;
  unsigned  HSMHVvbdrMaxGiven  :1;

};

#ifndef NMOS
#undef NMOS
#define NMOS 1
#undef PMOS
#define PMOS -1
#endif /*NMOS*/

#undef HSMHV_BAD_PARAM
#define HSMHV_BAD_PARAM -1

/* flags */
#undef HSMHV_MOD_NMOS
#define HSMHV_MOD_NMOS     1
#undef HSMHV_MOD_PMOS
#define HSMHV_MOD_PMOS     2
#undef HSMHV_MOD_LEVEL
#define HSMHV_MOD_LEVEL    3
#undef HSMHV_MOD_INFO
#define HSMHV_MOD_INFO     4
#undef HSMHV_MOD_NOISE
#define HSMHV_MOD_NOISE    5
#undef HSMHV_MOD_VERSION
#define HSMHV_MOD_VERSION  6
#undef HSMHV_MOD_SHOW
#define HSMHV_MOD_SHOW     7
#undef HSMHV_MOD_CORSRD
#define HSMHV_MOD_CORSRD  11
#undef HSMHV_MOD_COIPRV
#define HSMHV_MOD_COIPRV  12
#undef HSMHV_MOD_COPPRV
#define HSMHV_MOD_COPPRV  13
#undef HSMHV_MOD_COADOV
#define HSMHV_MOD_COADOV  17
#undef HSMHV_MOD_COISUB
#define HSMHV_MOD_COISUB  21
#undef HSMHV_MOD_COIIGS
#define HSMHV_MOD_COIIGS    22
#undef HSMHV_MOD_COGIDL
#define HSMHV_MOD_COGIDL 23
#undef HSMHV_MOD_COOVLP
#define HSMHV_MOD_COOVLP  24
#undef HSMHV_MOD_COOVLPS
#define HSMHV_MOD_COOVLPS  8
#undef HSMHV_MOD_COFLICK
#define HSMHV_MOD_COFLICK 25
#undef HSMHV_MOD_COISTI
#define HSMHV_MOD_COISTI  26
#undef HSMHV_MOD_CONQS
#define HSMHV_MOD_CONQS   29
#undef HSMHV_MOD_COTHRML
#define HSMHV_MOD_COTHRML 30
#undef HSMHV_MOD_COIGN
#define HSMHV_MOD_COIGN   31    /* Induced gate noise */
#undef HSMHV_MOD_CORG
#define HSMHV_MOD_CORG    32
#undef HSMHV_MOD_CORBNET
#define HSMHV_MOD_CORBNET 33
#undef HSMHV_MOD_CODFM
#define HSMHV_MOD_CODFM   36    /* DFM */
#undef HSMHV_MOD_COQOVSM
#define HSMHV_MOD_COQOVSM 34
#undef HSMHV_MOD_COSELFHEAT
#define HSMHV_MOD_COSELFHEAT 35 /* Self-heating model--SHE-- */
#undef HSMHV_MOD_COSUBNODE
#define HSMHV_MOD_COSUBNODE  48 
#undef HSMHV_MOD_COSYM
#define HSMHV_MOD_COSYM   37    /* Symmery model for HV */
#undef HSMHV_MOD_COTEMP
#define HSMHV_MOD_COTEMP  38
#undef HSMHV_MOD_COLDRIFT
#define HSMHV_MOD_COLDRIFT 39
/* device parameters */
#undef HSMHV_COSELFHEAT
#define HSMHV_COSELFHEAT  49
#undef HSMHV_COSUBNODE
#define HSMHV_COSUBNODE   50
#undef HSMHV_L
#define HSMHV_L           51
#undef HSMHV_W
#define HSMHV_W           52
#undef HSMHV_AD
#define HSMHV_AD          53
#undef HSMHV_AS
#define HSMHV_AS          54
#undef HSMHV_PD
#define HSMHV_PD          55
#undef HSMHV_PS
#define HSMHV_PS          56
#undef HSMHV_NRD
#define HSMHV_NRD         57
#undef HSMHV_NRS
#define HSMHV_NRS         58
/* #define HSMHV_TEMP        59	not used */
#undef HSMHV_DTEMP
#define HSMHV_DTEMP       60
#undef HSMHV_OFF
#define HSMHV_OFF         61
#undef HSMHV_IC_VBS
#define HSMHV_IC_VBS      62
#undef HSMHV_IC_VDS
#define HSMHV_IC_VDS      63
#undef HSMHV_IC_VGS
#define HSMHV_IC_VGS      64
#undef HSMHV_IC
#define HSMHV_IC          65
#undef HSMHV_CORBNET
#define HSMHV_CORBNET     66
#undef HSMHV_RBPB
#define HSMHV_RBPB        67
#undef HSMHV_RBPD
#define HSMHV_RBPD        68
#undef HSMHV_RBPS
#define HSMHV_RBPS        69
#undef HSMHV_RBDB
#define HSMHV_RBDB        70
#undef HSMHV_RBSB
#define HSMHV_RBSB        71
#undef HSMHV_CORG
#define HSMHV_CORG        72
/* #define HSMHV_RSHG        73 */
#undef HSMHV_NGCON
#define HSMHV_NGCON       74
#undef HSMHV_XGW
#define HSMHV_XGW         75 
#undef HSMHV_XGL
#define HSMHV_XGL         76
#undef HSMHV_NF
#define HSMHV_NF          77
#undef HSMHV_SA
#define HSMHV_SA          78
#undef HSMHV_SB
#define HSMHV_SB          79
#undef HSMHV_SD
#define HSMHV_SD          80
#undef HSMHV_NSUBCDFM
#define HSMHV_NSUBCDFM    82
#undef HSMHV_M
#define HSMHV_M           83
#undef HSMHV_SUBLD1
#define HSMHV_SUBLD1      86
#undef HSMHV_SUBLD2
#define HSMHV_SUBLD2      87
#undef HSMHV_LOVER
#define HSMHV_LOVER       41
#undef HSMHV_LOVERS
#define HSMHV_LOVERS      42
#undef HSMHV_LOVERLD
#define HSMHV_LOVERLD     43
#undef HSMHV_LDRIFT1
#define HSMHV_LDRIFT1     88
#undef HSMHV_LDRIFT2
#define HSMHV_LDRIFT2     89
#undef HSMHV_LDRIFT1S
#define HSMHV_LDRIFT1S    90
#undef HSMHV_LDRIFT2S
#define HSMHV_LDRIFT2S    91
/* #define HSMHV_RTH0        84	not used */
/* #define HSMHV_CTH0        85	not used */




/* model parameters */
#undef HSMHV_MOD_VBSMIN
#define HSMHV_MOD_VBSMIN    198
#undef HSMHV_MOD_VMAX
#define HSMHV_MOD_VMAX      500
#undef HSMHV_MOD_VMAXT1
#define HSMHV_MOD_VMAXT1    503
#undef HSMHV_MOD_VMAXT2
#define HSMHV_MOD_VMAXT2    504
#undef HSMHV_MOD_BGTMP1
#define HSMHV_MOD_BGTMP1    101
#undef HSMHV_MOD_BGTMP2
#define HSMHV_MOD_BGTMP2    102
#undef HSMHV_MOD_EG0
#define HSMHV_MOD_EG0       103
#undef HSMHV_MOD_TOX
#define HSMHV_MOD_TOX       104
#undef HSMHV_MOD_XLD
#define HSMHV_MOD_XLD       105
#undef HSMHV_MOD_LOVER
#define HSMHV_MOD_LOVER     106
#undef HSMHV_MOD_LOVERS
#define HSMHV_MOD_LOVERS    385
#undef HSMHV_MOD_RDOV11
#define HSMHV_MOD_RDOV11    313
#undef HSMHV_MOD_RDOV12
#define HSMHV_MOD_RDOV12    314
#undef HSMHV_MOD_RDOV13
#define HSMHV_MOD_RDOV13    476
#undef HSMHV_MOD_RDSLP1
#define HSMHV_MOD_RDSLP1    315
#undef HSMHV_MOD_RDICT1
#define HSMHV_MOD_RDICT1    316
#undef HSMHV_MOD_RDSLP2
#define HSMHV_MOD_RDSLP2    317
#undef HSMHV_MOD_RDICT2
#define HSMHV_MOD_RDICT2    318
#undef HSMHV_MOD_LOVERLD
#define HSMHV_MOD_LOVERLD   436
#undef HSMHV_MOD_LDRIFT1
#define HSMHV_MOD_LDRIFT1   319
#undef HSMHV_MOD_LDRIFT2
#define HSMHV_MOD_LDRIFT2   320
#undef HSMHV_MOD_LDRIFT1S
#define HSMHV_MOD_LDRIFT1S  324
#undef HSMHV_MOD_LDRIFT2S
#define HSMHV_MOD_LDRIFT2S  325
#undef HSMHV_MOD_SUBLD1
#define HSMHV_MOD_SUBLD1    321
#undef HSMHV_MOD_SUBLD2
#define HSMHV_MOD_SUBLD2    322
#undef HSMHV_MOD_DDLTMAX
#define HSMHV_MOD_DDLTMAX   421 /* Vdseff */
#undef HSMHV_MOD_DDLTSLP
#define HSMHV_MOD_DDLTSLP   422 /* Vdseff */
#undef HSMHV_MOD_DDLTICT
#define HSMHV_MOD_DDLTICT   423 /* Vdseff */
#undef HSMHV_MOD_VFBOVER
#define HSMHV_MOD_VFBOVER   428
#undef HSMHV_MOD_NOVER
#define HSMHV_MOD_NOVER     430
#undef HSMHV_MOD_NOVERS
#define HSMHV_MOD_NOVERS    431
#undef HSMHV_MOD_XWD
#define HSMHV_MOD_XWD       107
#undef HSMHV_MOD_XWDC
#define HSMHV_MOD_XWDC      513
#undef HSMHV_MOD_XL
#define HSMHV_MOD_XL        112
#undef HSMHV_MOD_XW
#define HSMHV_MOD_XW        117
#undef HSMHV_MOD_SAREF
#define HSMHV_MOD_SAREF     433
#undef HSMHV_MOD_SBREF
#define HSMHV_MOD_SBREF     434
#undef HSMHV_MOD_LL
#define HSMHV_MOD_LL        108
#undef HSMHV_MOD_LLD
#define HSMHV_MOD_LLD       109
#undef HSMHV_MOD_LLN
#define HSMHV_MOD_LLN       110
#undef HSMHV_MOD_WL
#define HSMHV_MOD_WL        111
#undef HSMHV_MOD_WL1
#define HSMHV_MOD_WL1       113
#undef HSMHV_MOD_WL1P
#define HSMHV_MOD_WL1P      114
#undef HSMHV_MOD_WL2
#define HSMHV_MOD_WL2       407
#undef HSMHV_MOD_WL2P
#define HSMHV_MOD_WL2P      408
#undef HSMHV_MOD_WLD
#define HSMHV_MOD_WLD       115
#undef HSMHV_MOD_WLN
#define HSMHV_MOD_WLN       116

#undef HSMHV_MOD_XQY
#define HSMHV_MOD_XQY       178
#undef HSMHV_MOD_XQY1
#define HSMHV_MOD_XQY1      118
#undef HSMHV_MOD_XQY2
#define HSMHV_MOD_XQY2      120
#undef HSMHV_MOD_RSH
#define HSMHV_MOD_RSH       119

#undef HSMHV_MOD_RSHG
#define HSMHV_MOD_RSHG      384
/* #define HSMHV_MOD_NGCON     385 */
/* #define HSMHV_MOD_XGW       386 */
/* #define HSMHV_MOD_XGL       387 */
/* #define HSMHV_MOD_NF        388 */
#undef HSMHV_MOD_RS
#define HSMHV_MOD_RS        398
#undef HSMHV_MOD_RD
#define HSMHV_MOD_RD        399

#undef HSMHV_MOD_VFBC
#define HSMHV_MOD_VFBC      121
#undef HSMHV_MOD_VBI
#define HSMHV_MOD_VBI       122
#undef HSMHV_MOD_NSUBC
#define HSMHV_MOD_NSUBC     123
#undef HSMHV_MOD_TNOM
#define HSMHV_MOD_TNOM      124
#undef HSMHV_MOD_PARL2
#define HSMHV_MOD_PARL2     125
#undef HSMHV_MOD_SC1
#define HSMHV_MOD_SC1       126
#undef HSMHV_MOD_SC2
#define HSMHV_MOD_SC2       127
#undef HSMHV_MOD_SC3
#define HSMHV_MOD_SC3       128
#undef HSMHV_MOD_SC4
#define HSMHV_MOD_SC4       248
#undef HSMHV_MOD_NDEP
#define HSMHV_MOD_NDEP      129
#undef HSMHV_MOD_NDEPL
#define HSMHV_MOD_NDEPL     419
#undef HSMHV_MOD_NDEPLP
#define HSMHV_MOD_NDEPLP    420
#undef HSMHV_MOD_NINV
#define HSMHV_MOD_NINV      130
#undef HSMHV_MOD_NINVD
#define HSMHV_MOD_NINVD     505
#undef HSMHV_MOD_NINVDW
#define HSMHV_MOD_NINVDW    506
#undef HSMHV_MOD_NINVDWP
#define HSMHV_MOD_NINVDWP   507
#undef HSMHV_MOD_NINVDT1
#define HSMHV_MOD_NINVDT1   508
#undef HSMHV_MOD_NINVDT2
#define HSMHV_MOD_NINVDT2   509
#undef HSMHV_MOD_MUECB0
#define HSMHV_MOD_MUECB0    131
#undef HSMHV_MOD_MUECB1
#define HSMHV_MOD_MUECB1    132
#undef HSMHV_MOD_MUEPH1
#define HSMHV_MOD_MUEPH1    133
#undef HSMHV_MOD_MUEPH0
#define HSMHV_MOD_MUEPH0    134
#undef HSMHV_MOD_MUEPHW
#define HSMHV_MOD_MUEPHW    135
#undef HSMHV_MOD_MUEPWP
#define HSMHV_MOD_MUEPWP    136
#undef HSMHV_MOD_MUEPHL
#define HSMHV_MOD_MUEPHL    137
#undef HSMHV_MOD_MUEPLP
#define HSMHV_MOD_MUEPLP    138
#undef HSMHV_MOD_MUEPHS
#define HSMHV_MOD_MUEPHS    139
#undef HSMHV_MOD_MUEPSP
#define HSMHV_MOD_MUEPSP    140
#undef HSMHV_MOD_VTMP
#define HSMHV_MOD_VTMP      141
#undef HSMHV_MOD_WVTH0
#define HSMHV_MOD_WVTH0 	   142
#undef HSMHV_MOD_MUESR1
#define HSMHV_MOD_MUESR1    143
#undef HSMHV_MOD_MUESR0
#define HSMHV_MOD_MUESR0    144
#undef HSMHV_MOD_MUESRL
#define HSMHV_MOD_MUESRL    145
#undef HSMHV_MOD_MUESLP
#define HSMHV_MOD_MUESLP    146
#undef HSMHV_MOD_MUESRW
#define HSMHV_MOD_MUESRW    147
#undef HSMHV_MOD_MUESWP
#define HSMHV_MOD_MUESWP    148
#undef HSMHV_MOD_BB
#define HSMHV_MOD_BB        149

#undef HSMHV_MOD_SUB1
#define HSMHV_MOD_SUB1      151
#undef HSMHV_MOD_SUB2
#define HSMHV_MOD_SUB2      152
#undef HSMHV_MOD_CGSO
#define HSMHV_MOD_CGSO      154
#undef HSMHV_MOD_CGDO
#define HSMHV_MOD_CGDO      155
#undef HSMHV_MOD_CGBO
#define HSMHV_MOD_CGBO      156
#undef HSMHV_MOD_JS0
#define HSMHV_MOD_JS0       157
#undef HSMHV_MOD_JS0SW
#define HSMHV_MOD_JS0SW     158
#undef HSMHV_MOD_NJ
#define HSMHV_MOD_NJ        159
#undef HSMHV_MOD_NJSW
#define HSMHV_MOD_NJSW      160
#undef HSMHV_MOD_XTI
#define HSMHV_MOD_XTI       161
#undef HSMHV_MOD_CJ
#define HSMHV_MOD_CJ        162
#undef HSMHV_MOD_CJSW
#define HSMHV_MOD_CJSW      163
#undef HSMHV_MOD_CJSWG
#define HSMHV_MOD_CJSWG     164
#undef HSMHV_MOD_MJ
#define HSMHV_MOD_MJ        165
#undef HSMHV_MOD_MJSW
#define HSMHV_MOD_MJSW      166
#undef HSMHV_MOD_MJSWG
#define HSMHV_MOD_MJSWG     167
#undef HSMHV_MOD_XTI2
#define HSMHV_MOD_XTI2      168
#undef HSMHV_MOD_CISB
#define HSMHV_MOD_CISB      169
#undef HSMHV_MOD_CVB
#define HSMHV_MOD_CVB       170
#undef HSMHV_MOD_CTEMP
#define HSMHV_MOD_CTEMP     171
#undef HSMHV_MOD_CISBK
#define HSMHV_MOD_CISBK     172
#undef HSMHV_MOD_CVBK
#define HSMHV_MOD_CVBK      173
#undef HSMHV_MOD_DIVX
#define HSMHV_MOD_DIVX      174
#undef HSMHV_MOD_PB
#define HSMHV_MOD_PB        175
#undef HSMHV_MOD_PBSW
#define HSMHV_MOD_PBSW      176
#undef HSMHV_MOD_PBSWG
#define HSMHV_MOD_PBSWG     177
#undef HSMHV_MOD_TPOLY
#define HSMHV_MOD_TPOLY     179
/* #define HSMHV_MOD_TPOLYLD   477	not used */
#undef HSMHV_MOD_LP
#define HSMHV_MOD_LP        180
#undef HSMHV_MOD_NSUBP
#define HSMHV_MOD_NSUBP     181
#undef HSMHV_MOD_NSUBP0
#define HSMHV_MOD_NSUBP0    182
#undef HSMHV_MOD_NSUBWP
#define HSMHV_MOD_NSUBWP    183
#undef HSMHV_MOD_SCP1
#define HSMHV_MOD_SCP1      184
#undef HSMHV_MOD_SCP2
#define HSMHV_MOD_SCP2      185
#undef HSMHV_MOD_SCP3
#define HSMHV_MOD_SCP3      186
#undef HSMHV_MOD_PGD1
#define HSMHV_MOD_PGD1      187
#undef HSMHV_MOD_PGD2
#define HSMHV_MOD_PGD2      188
#undef HSMHV_MOD_PGD3
#define HSMHV_MOD_PGD3      189
#undef HSMHV_MOD_PGD4
#define HSMHV_MOD_PGD4      190
#undef HSMHV_MOD_CLM1
#define HSMHV_MOD_CLM1      191
#undef HSMHV_MOD_CLM2
#define HSMHV_MOD_CLM2      192
#undef HSMHV_MOD_CLM3
#define HSMHV_MOD_CLM3      193
#undef HSMHV_MOD_CLM5
#define HSMHV_MOD_CLM5      402
#undef HSMHV_MOD_CLM6
#define HSMHV_MOD_CLM6      403
#undef HSMHV_MOD_MUETMP
#define HSMHV_MOD_MUETMP    195

#undef HSMHV_MOD_VOVER
#define HSMHV_MOD_VOVER     199
#undef HSMHV_MOD_VOVERP
#define HSMHV_MOD_VOVERP    200
#undef HSMHV_MOD_WFC
#define HSMHV_MOD_WFC       201
#undef HSMHV_MOD_NSUBCW
#define HSMHV_MOD_NSUBCW    249
#undef HSMHV_MOD_NSUBCWP
#define HSMHV_MOD_NSUBCWP   250
#undef HSMHV_MOD_QME1
#define HSMHV_MOD_QME1      202
#undef HSMHV_MOD_QME2
#define HSMHV_MOD_QME2      203
#undef HSMHV_MOD_QME3
#define HSMHV_MOD_QME3      204
#undef HSMHV_MOD_GIDL1
#define HSMHV_MOD_GIDL1     205
#undef HSMHV_MOD_GIDL2
#define HSMHV_MOD_GIDL2     206
#undef HSMHV_MOD_GIDL3
#define HSMHV_MOD_GIDL3     207
#undef HSMHV_MOD_GLEAK1
#define HSMHV_MOD_GLEAK1    208
#undef HSMHV_MOD_GLEAK2
#define HSMHV_MOD_GLEAK2    209
#undef HSMHV_MOD_GLEAK3
#define HSMHV_MOD_GLEAK3    210
#undef HSMHV_MOD_GLEAK4
#define HSMHV_MOD_GLEAK4    211
#undef HSMHV_MOD_GLEAK5
#define HSMHV_MOD_GLEAK5    212
#undef HSMHV_MOD_GLEAK6
#define HSMHV_MOD_GLEAK6    213
#undef HSMHV_MOD_GLEAK7
#define HSMHV_MOD_GLEAK7    214
#undef HSMHV_MOD_GLPART1
#define HSMHV_MOD_GLPART1   406
#undef HSMHV_MOD_GLKSD1
#define HSMHV_MOD_GLKSD1    215
#undef HSMHV_MOD_GLKSD2
#define HSMHV_MOD_GLKSD2    216
#undef HSMHV_MOD_GLKSD3
#define HSMHV_MOD_GLKSD3    217
#undef HSMHV_MOD_GLKB1
#define HSMHV_MOD_GLKB1     218
#undef HSMHV_MOD_GLKB2
#define HSMHV_MOD_GLKB2     219
#undef HSMHV_MOD_GLKB3
#define HSMHV_MOD_GLKB3     429
#undef HSMHV_MOD_EGIG
#define HSMHV_MOD_EGIG      220
#undef HSMHV_MOD_IGTEMP2
#define HSMHV_MOD_IGTEMP2   221
#undef HSMHV_MOD_IGTEMP3
#define HSMHV_MOD_IGTEMP3   222
#undef HSMHV_MOD_VZADD0
#define HSMHV_MOD_VZADD0    223
#undef HSMHV_MOD_PZADD0
#define HSMHV_MOD_PZADD0    224
#undef HSMHV_MOD_NSTI
#define HSMHV_MOD_NSTI      225
#undef HSMHV_MOD_WSTI
#define HSMHV_MOD_WSTI      226
#undef HSMHV_MOD_WSTIL
#define HSMHV_MOD_WSTIL     227
#undef HSMHV_MOD_WSTILP
#define HSMHV_MOD_WSTILP    231
#undef HSMHV_MOD_WSTIW
#define HSMHV_MOD_WSTIW     234
#undef HSMHV_MOD_WSTIWP
#define HSMHV_MOD_WSTIWP    228
#undef HSMHV_MOD_SCSTI1
#define HSMHV_MOD_SCSTI1    229
#undef HSMHV_MOD_SCSTI2
#define HSMHV_MOD_SCSTI2    230
#undef HSMHV_MOD_VTHSTI
#define HSMHV_MOD_VTHSTI    232
#undef HSMHV_MOD_VDSTI
#define HSMHV_MOD_VDSTI     233
#undef HSMHV_MOD_MUESTI1
#define HSMHV_MOD_MUESTI1   235
#undef HSMHV_MOD_MUESTI2
#define HSMHV_MOD_MUESTI2   236
#undef HSMHV_MOD_MUESTI3
#define HSMHV_MOD_MUESTI3   237
#undef HSMHV_MOD_NSUBPSTI1
#define HSMHV_MOD_NSUBPSTI1 238
#undef HSMHV_MOD_NSUBPSTI2
#define HSMHV_MOD_NSUBPSTI2 239
#undef HSMHV_MOD_NSUBPSTI3
#define HSMHV_MOD_NSUBPSTI3 240
#undef HSMHV_MOD_LPEXT
#define HSMHV_MOD_LPEXT     241
#undef HSMHV_MOD_NPEXT
#define HSMHV_MOD_NPEXT     242
#undef HSMHV_MOD_SCP22
#define HSMHV_MOD_SCP22     243
#undef HSMHV_MOD_SCP21
#define HSMHV_MOD_SCP21     244
#undef HSMHV_MOD_BS1
#define HSMHV_MOD_BS1       245
#undef HSMHV_MOD_BS2
#define HSMHV_MOD_BS2       246
#undef HSMHV_MOD_KAPPA
#define HSMHV_MOD_KAPPA     251
#undef HSMHV_MOD_PTHROU
#define HSMHV_MOD_PTHROU    253
#undef HSMHV_MOD_VDIFFJ
#define HSMHV_MOD_VDIFFJ    254
#undef HSMHV_MOD_DLY1
#define HSMHV_MOD_DLY1      255
#undef HSMHV_MOD_DLY2
#define HSMHV_MOD_DLY2      256
#undef HSMHV_MOD_DLY3
#define HSMHV_MOD_DLY3      257
#undef HSMHV_MOD_NFTRP
#define HSMHV_MOD_NFTRP     258
#undef HSMHV_MOD_NFALP
#define HSMHV_MOD_NFALP     259
#undef HSMHV_MOD_CIT
#define HSMHV_MOD_CIT       260
#undef HSMHV_MOD_FALPH
#define HSMHV_MOD_FALPH     263
#undef HSMHV_MOD_OVSLP
#define HSMHV_MOD_OVSLP     261
#undef HSMHV_MOD_OVMAG
#define HSMHV_MOD_OVMAG     262
#undef HSMHV_MOD_GIDL4
#define HSMHV_MOD_GIDL4     281
#undef HSMHV_MOD_GIDL5
#define HSMHV_MOD_GIDL5     282
#undef HSMHV_MOD_SVGS
#define HSMHV_MOD_SVGS      283
#undef HSMHV_MOD_SVBS
#define HSMHV_MOD_SVBS      284
#undef HSMHV_MOD_SVBSL
#define HSMHV_MOD_SVBSL     285
#undef HSMHV_MOD_SVDS
#define HSMHV_MOD_SVDS      286
#undef HSMHV_MOD_SLG
#define HSMHV_MOD_SLG       287
#undef HSMHV_MOD_SUB1L
#define HSMHV_MOD_SUB1L     290
#undef HSMHV_MOD_SUB2L
#define HSMHV_MOD_SUB2L     292
#undef HSMHV_MOD_FN1
#define HSMHV_MOD_FN1       294
#undef HSMHV_MOD_FN2
#define HSMHV_MOD_FN2       295
#undef HSMHV_MOD_FN3
#define HSMHV_MOD_FN3       296
#undef HSMHV_MOD_FVBS
#define HSMHV_MOD_FVBS      297
#undef HSMHV_MOD_VOVERS
#define HSMHV_MOD_VOVERS    303
#undef HSMHV_MOD_VOVERSP
#define HSMHV_MOD_VOVERSP   304
#undef HSMHV_MOD_SVGSL
#define HSMHV_MOD_SVGSL     305
#undef HSMHV_MOD_SVGSLP
#define HSMHV_MOD_SVGSLP    306
#undef HSMHV_MOD_SVGSWP
#define HSMHV_MOD_SVGSWP    307
#undef HSMHV_MOD_SVGSW
#define HSMHV_MOD_SVGSW     308
#undef HSMHV_MOD_SVBSLP
#define HSMHV_MOD_SVBSLP    309
#undef HSMHV_MOD_SLGL
#define HSMHV_MOD_SLGL      310
#undef HSMHV_MOD_SLGLP
#define HSMHV_MOD_SLGLP     311
#undef HSMHV_MOD_SUB1LP
#define HSMHV_MOD_SUB1LP    312
#undef HSMHV_MOD_IBPC1
#define HSMHV_MOD_IBPC1     404
#undef HSMHV_MOD_IBPC2
#define HSMHV_MOD_IBPC2     405
#undef HSMHV_MOD_MPHDFM
#define HSMHV_MOD_MPHDFM    409
#undef HSMHV_MOD_RDVG11
#define HSMHV_MOD_RDVG11    424
#undef HSMHV_MOD_RDVG12
#define HSMHV_MOD_RDVG12    425
#undef HSMHV_MOD_RTH0
#define HSMHV_MOD_RTH0      432
#undef HSMHV_MOD_CTH0
#define HSMHV_MOD_CTH0      462
#undef HSMHV_MOD_POWRAT
#define HSMHV_MOD_POWRAT    463
/* #define HSMHV_MOD_WTH0      463 /\*---------SHE----------*\/ */
#undef HSMHV_MOD_DLYOV
#define HSMHV_MOD_DLYOV     437
#undef HSMHV_MOD_QDFTVD
#define HSMHV_MOD_QDFTVD    438
#undef HSMHV_MOD_XLDLD
#define HSMHV_MOD_XLDLD     439
#undef HSMHV_MOD_XWDLD
#define HSMHV_MOD_XWDLD     494
#undef HSMHV_MOD_RDVD
#define HSMHV_MOD_RDVD      510
#undef HSMHV_MOD_RDVB
#define HSMHV_MOD_RDVB      301

#undef HSMHV_MOD_RDVSUB
#define HSMHV_MOD_RDVSUB    481 /* substrate effect */
#undef HSMHV_MOD_RDVDSUB
#define HSMHV_MOD_RDVDSUB   482 /* substrate effect */
#undef HSMHV_MOD_DDRIFT
#define HSMHV_MOD_DDRIFT    483 /* substrate effect */
#undef HSMHV_MOD_VBISUB
#define HSMHV_MOD_VBISUB    484 /* substrate effect */
#undef HSMHV_MOD_NSUBSUB
#define HSMHV_MOD_NSUBSUB   485 /* substrate effect */

#undef HSMHV_MOD_QOVSM
#define HSMHV_MOD_QOVSM     323
#undef HSMHV_MOD_LDRIFT
#define HSMHV_MOD_LDRIFT    458
#undef HSMHV_MOD_RD20
#define HSMHV_MOD_RD20      447 
#undef HSMHV_MOD_RD21
#define HSMHV_MOD_RD21      441 
#undef HSMHV_MOD_RD22
#define HSMHV_MOD_RD22      442 
#undef HSMHV_MOD_RD22D
#define HSMHV_MOD_RD22D     478
#undef HSMHV_MOD_RD23
#define HSMHV_MOD_RD23      443 
#undef HSMHV_MOD_RD24
#define HSMHV_MOD_RD24      444 
#undef HSMHV_MOD_RD25
#define HSMHV_MOD_RD25      445 
#undef HSMHV_MOD_RD26
#define HSMHV_MOD_RD26      446 
#undef HSMHV_MOD_RDVDL
#define HSMHV_MOD_RDVDL     448 
#undef HSMHV_MOD_RDVDLP
#define HSMHV_MOD_RDVDLP    449 
#undef HSMHV_MOD_RDVDS
#define HSMHV_MOD_RDVDS     450 
#undef HSMHV_MOD_RDVDSP
#define HSMHV_MOD_RDVDSP    451 
#undef HSMHV_MOD_RD23L
#define HSMHV_MOD_RD23L     452 
#undef HSMHV_MOD_RD23LP
#define HSMHV_MOD_RD23LP    453 
#undef HSMHV_MOD_RD23S
#define HSMHV_MOD_RD23S     454 
#undef HSMHV_MOD_RD23SP
#define HSMHV_MOD_RD23SP    455 
#undef HSMHV_MOD_RDS
#define HSMHV_MOD_RDS       456 
#undef HSMHV_MOD_RDSP
#define HSMHV_MOD_RDSP      457 
#undef HSMHV_MOD_RDTEMP1
#define HSMHV_MOD_RDTEMP1   461
#undef HSMHV_MOD_RDTEMP2
#define HSMHV_MOD_RDTEMP2   464
#undef HSMHV_MOD_RTH0R
#define HSMHV_MOD_RTH0R     470
#undef HSMHV_MOD_RDVDTEMP1
#define HSMHV_MOD_RDVDTEMP1 471
#undef HSMHV_MOD_RDVDTEMP2
#define HSMHV_MOD_RDVDTEMP2 472
#undef HSMHV_MOD_RTH0W
#define HSMHV_MOD_RTH0W     473
#undef HSMHV_MOD_RTH0WP
#define HSMHV_MOD_RTH0WP    474
#undef HSMHV_MOD_RTH0NF
#define HSMHV_MOD_RTH0NF    475

#undef HSMHV_MOD_RTHTEMP1
#define HSMHV_MOD_RTHTEMP1  490
#undef HSMHV_MOD_RTHTEMP2
#define HSMHV_MOD_RTHTEMP2  491
#undef HSMHV_MOD_PRATTEMP1
#define HSMHV_MOD_PRATTEMP1 492
#undef HSMHV_MOD_PRATTEMP2
#define HSMHV_MOD_PRATTEMP2 493


#undef HSMHV_MOD_CVDSOVER
#define HSMHV_MOD_CVDSOVER  480
#undef HSMHV_MOD_SHEMAX
#define HSMHV_MOD_SHEMAX      100

/* binning parameters */
#undef HSMHV_MOD_LMIN
#define HSMHV_MOD_LMIN       1000
#undef HSMHV_MOD_LMAX
#define HSMHV_MOD_LMAX       1001
#undef HSMHV_MOD_WMIN
#define HSMHV_MOD_WMIN       1002
#undef HSMHV_MOD_WMAX
#define HSMHV_MOD_WMAX       1003
#undef HSMHV_MOD_LBINN
#define HSMHV_MOD_LBINN      1004
#undef HSMHV_MOD_WBINN
#define HSMHV_MOD_WBINN      1005

/* Length dependence */
#undef HSMHV_MOD_LVMAX
#define HSMHV_MOD_LVMAX      1100
#undef HSMHV_MOD_LBGTMP1
#define HSMHV_MOD_LBGTMP1    1101
#undef HSMHV_MOD_LBGTMP2
#define HSMHV_MOD_LBGTMP2    1102
#undef HSMHV_MOD_LEG0
#define HSMHV_MOD_LEG0       1103
#undef HSMHV_MOD_LVFBOVER
#define HSMHV_MOD_LVFBOVER   1428
#undef HSMHV_MOD_LNOVER
#define HSMHV_MOD_LNOVER     1430
#undef HSMHV_MOD_LNOVERS
#define HSMHV_MOD_LNOVERS    1431
#undef HSMHV_MOD_LWL2
#define HSMHV_MOD_LWL2       1407
#undef HSMHV_MOD_LVFBC
#define HSMHV_MOD_LVFBC      1121
#undef HSMHV_MOD_LNSUBC
#define HSMHV_MOD_LNSUBC     1123
#undef HSMHV_MOD_LNSUBP
#define HSMHV_MOD_LNSUBP     1181
#undef HSMHV_MOD_LSCP1
#define HSMHV_MOD_LSCP1      1184
#undef HSMHV_MOD_LSCP2
#define HSMHV_MOD_LSCP2      1185
#undef HSMHV_MOD_LSCP3
#define HSMHV_MOD_LSCP3      1186
#undef HSMHV_MOD_LSC1
#define HSMHV_MOD_LSC1       1126
#undef HSMHV_MOD_LSC2
#define HSMHV_MOD_LSC2       1127
#undef HSMHV_MOD_LSC3
#define HSMHV_MOD_LSC3       1128
#undef HSMHV_MOD_LPGD1
#define HSMHV_MOD_LPGD1      1187
#undef HSMHV_MOD_LPGD3
#define HSMHV_MOD_LPGD3      1189
#undef HSMHV_MOD_LNDEP
#define HSMHV_MOD_LNDEP      1129
#undef HSMHV_MOD_LNINV
#define HSMHV_MOD_LNINV      1130
#undef HSMHV_MOD_LMUECB0
#define HSMHV_MOD_LMUECB0    1131
#undef HSMHV_MOD_LMUECB1
#define HSMHV_MOD_LMUECB1    1132
#undef HSMHV_MOD_LMUEPH1
#define HSMHV_MOD_LMUEPH1    1133
#undef HSMHV_MOD_LVTMP
#define HSMHV_MOD_LVTMP      1141
#undef HSMHV_MOD_LWVTH0
#define HSMHV_MOD_LWVTH0     1142
#undef HSMHV_MOD_LMUESR1
#define HSMHV_MOD_LMUESR1    1143
#undef HSMHV_MOD_LMUETMP
#define HSMHV_MOD_LMUETMP    1195
#undef HSMHV_MOD_LSUB1
#define HSMHV_MOD_LSUB1      1151
#undef HSMHV_MOD_LSUB2
#define HSMHV_MOD_LSUB2      1152
#undef HSMHV_MOD_LSVDS
#define HSMHV_MOD_LSVDS      1286
#undef HSMHV_MOD_LSVBS
#define HSMHV_MOD_LSVBS      1284
#undef HSMHV_MOD_LSVGS
#define HSMHV_MOD_LSVGS      1283
#undef HSMHV_MOD_LFN1
#define HSMHV_MOD_LFN1       1294
#undef HSMHV_MOD_LFN2
#define HSMHV_MOD_LFN2       1295
#undef HSMHV_MOD_LFN3
#define HSMHV_MOD_LFN3       1296
#undef HSMHV_MOD_LFVBS
#define HSMHV_MOD_LFVBS      1297
#undef HSMHV_MOD_LNSTI
#define HSMHV_MOD_LNSTI      1225
#undef HSMHV_MOD_LWSTI
#define HSMHV_MOD_LWSTI      1226
#undef HSMHV_MOD_LSCSTI1
#define HSMHV_MOD_LSCSTI1    1229
#undef HSMHV_MOD_LSCSTI2
#define HSMHV_MOD_LSCSTI2    1230
#undef HSMHV_MOD_LVTHSTI
#define HSMHV_MOD_LVTHSTI    1232
#undef HSMHV_MOD_LMUESTI1
#define HSMHV_MOD_LMUESTI1   1235
#undef HSMHV_MOD_LMUESTI2
#define HSMHV_MOD_LMUESTI2   1236
#undef HSMHV_MOD_LMUESTI3
#define HSMHV_MOD_LMUESTI3   1237
#undef HSMHV_MOD_LNSUBPSTI1
#define HSMHV_MOD_LNSUBPSTI1 1238
#undef HSMHV_MOD_LNSUBPSTI2
#define HSMHV_MOD_LNSUBPSTI2 1239
#undef HSMHV_MOD_LNSUBPSTI3
#define HSMHV_MOD_LNSUBPSTI3 1240
#undef HSMHV_MOD_LCGSO
#define HSMHV_MOD_LCGSO      1154
#undef HSMHV_MOD_LCGDO
#define HSMHV_MOD_LCGDO      1155
#undef HSMHV_MOD_LJS0
#define HSMHV_MOD_LJS0       1157
#undef HSMHV_MOD_LJS0SW
#define HSMHV_MOD_LJS0SW     1158
#undef HSMHV_MOD_LNJ
#define HSMHV_MOD_LNJ        1159
#undef HSMHV_MOD_LCISBK
#define HSMHV_MOD_LCISBK     1172
#undef HSMHV_MOD_LCLM1
#define HSMHV_MOD_LCLM1      1191
#undef HSMHV_MOD_LCLM2
#define HSMHV_MOD_LCLM2      1192
#undef HSMHV_MOD_LCLM3
#define HSMHV_MOD_LCLM3      1193
#undef HSMHV_MOD_LWFC
#define HSMHV_MOD_LWFC       1201
#undef HSMHV_MOD_LGIDL1
#define HSMHV_MOD_LGIDL1     1205
#undef HSMHV_MOD_LGIDL2
#define HSMHV_MOD_LGIDL2     1206
#undef HSMHV_MOD_LGLEAK1
#define HSMHV_MOD_LGLEAK1    1208
#undef HSMHV_MOD_LGLEAK2
#define HSMHV_MOD_LGLEAK2    1209
#undef HSMHV_MOD_LGLEAK3
#define HSMHV_MOD_LGLEAK3    1210
#undef HSMHV_MOD_LGLEAK6
#define HSMHV_MOD_LGLEAK6    1213
#undef HSMHV_MOD_LGLKSD1
#define HSMHV_MOD_LGLKSD1    1215
#undef HSMHV_MOD_LGLKSD2
#define HSMHV_MOD_LGLKSD2    1216
#undef HSMHV_MOD_LGLKB1
#define HSMHV_MOD_LGLKB1     1218
#undef HSMHV_MOD_LGLKB2
#define HSMHV_MOD_LGLKB2     1219
#undef HSMHV_MOD_LNFTRP
#define HSMHV_MOD_LNFTRP     1258
#undef HSMHV_MOD_LNFALP
#define HSMHV_MOD_LNFALP     1259
#undef HSMHV_MOD_LPTHROU
#define HSMHV_MOD_LPTHROU    1253
#undef HSMHV_MOD_LVDIFFJ
#define HSMHV_MOD_LVDIFFJ    1254
#undef HSMHV_MOD_LIBPC1
#define HSMHV_MOD_LIBPC1     1404
#undef HSMHV_MOD_LIBPC2
#define HSMHV_MOD_LIBPC2     1405
#undef HSMHV_MOD_LCGBO
#define HSMHV_MOD_LCGBO      1156
#undef HSMHV_MOD_LCVDSOVER
#define HSMHV_MOD_LCVDSOVER  1480
#undef HSMHV_MOD_LFALPH
#define HSMHV_MOD_LFALPH     1263
#undef HSMHV_MOD_LNPEXT
#define HSMHV_MOD_LNPEXT     1242
#undef HSMHV_MOD_LPOWRAT
#define HSMHV_MOD_LPOWRAT    1463
#undef HSMHV_MOD_LRD
#define HSMHV_MOD_LRD        1399
#undef HSMHV_MOD_LRD22
#define HSMHV_MOD_LRD22      1442
#undef HSMHV_MOD_LRD23
#define HSMHV_MOD_LRD23      1443
#undef HSMHV_MOD_LRD24
#define HSMHV_MOD_LRD24      1444
#undef HSMHV_MOD_LRDICT1
#define HSMHV_MOD_LRDICT1    1316
#undef HSMHV_MOD_LRDOV13
#define HSMHV_MOD_LRDOV13    1476
#undef HSMHV_MOD_LRDSLP1
#define HSMHV_MOD_LRDSLP1    1315
#undef HSMHV_MOD_LRDVB
#define HSMHV_MOD_LRDVB      1301
#undef HSMHV_MOD_LRDVD
#define HSMHV_MOD_LRDVD      1510
#undef HSMHV_MOD_LRDVG11
#define HSMHV_MOD_LRDVG11    1424
#undef HSMHV_MOD_LRS
#define HSMHV_MOD_LRS        1398
#undef HSMHV_MOD_LRTH0
#define HSMHV_MOD_LRTH0      1432
#undef HSMHV_MOD_LVOVER
#define HSMHV_MOD_LVOVER     1199

/* Width dependence */
#undef HSMHV_MOD_WVMAX
#define HSMHV_MOD_WVMAX      2100
#undef HSMHV_MOD_WBGTMP1
#define HSMHV_MOD_WBGTMP1    2101
#undef HSMHV_MOD_WBGTMP2
#define HSMHV_MOD_WBGTMP2    2102
#undef HSMHV_MOD_WEG0
#define HSMHV_MOD_WEG0       2103
#undef HSMHV_MOD_WVFBOVER
#define HSMHV_MOD_WVFBOVER   2428
#undef HSMHV_MOD_WNOVER
#define HSMHV_MOD_WNOVER     2430
#undef HSMHV_MOD_WNOVERS
#define HSMHV_MOD_WNOVERS    2431
#undef HSMHV_MOD_WWL2
#define HSMHV_MOD_WWL2       2407
#undef HSMHV_MOD_WVFBC
#define HSMHV_MOD_WVFBC      2121
#undef HSMHV_MOD_WNSUBC
#define HSMHV_MOD_WNSUBC     2123
#undef HSMHV_MOD_WNSUBP
#define HSMHV_MOD_WNSUBP     2181
#undef HSMHV_MOD_WSCP1
#define HSMHV_MOD_WSCP1      2184
#undef HSMHV_MOD_WSCP2
#define HSMHV_MOD_WSCP2      2185
#undef HSMHV_MOD_WSCP3
#define HSMHV_MOD_WSCP3      2186
#undef HSMHV_MOD_WSC1
#define HSMHV_MOD_WSC1       2126
#undef HSMHV_MOD_WSC2
#define HSMHV_MOD_WSC2       2127
#undef HSMHV_MOD_WSC3
#define HSMHV_MOD_WSC3       2128
#undef HSMHV_MOD_WPGD1
#define HSMHV_MOD_WPGD1      2187
#undef HSMHV_MOD_WPGD3
#define HSMHV_MOD_WPGD3      2189
#undef HSMHV_MOD_WNDEP
#define HSMHV_MOD_WNDEP      2129
#undef HSMHV_MOD_WNINV
#define HSMHV_MOD_WNINV      2130
#undef HSMHV_MOD_WMUECB0
#define HSMHV_MOD_WMUECB0    2131
#undef HSMHV_MOD_WMUECB1
#define HSMHV_MOD_WMUECB1    2132
#undef HSMHV_MOD_WMUEPH1
#define HSMHV_MOD_WMUEPH1    2133
#undef HSMHV_MOD_WVTMP
#define HSMHV_MOD_WVTMP      2141
#undef HSMHV_MOD_WWVTH0
#define HSMHV_MOD_WWVTH0     2142
#undef HSMHV_MOD_WMUESR1
#define HSMHV_MOD_WMUESR1    2143
#undef HSMHV_MOD_WMUETMP
#define HSMHV_MOD_WMUETMP    2195
#undef HSMHV_MOD_WSUB1
#define HSMHV_MOD_WSUB1      2151
#undef HSMHV_MOD_WSUB2
#define HSMHV_MOD_WSUB2      2152
#undef HSMHV_MOD_WSVDS
#define HSMHV_MOD_WSVDS      2286
#undef HSMHV_MOD_WSVBS
#define HSMHV_MOD_WSVBS      2284
#undef HSMHV_MOD_WSVGS
#define HSMHV_MOD_WSVGS      2283
#undef HSMHV_MOD_WFN1
#define HSMHV_MOD_WFN1       2294
#undef HSMHV_MOD_WFN2
#define HSMHV_MOD_WFN2       2295
#undef HSMHV_MOD_WFN3
#define HSMHV_MOD_WFN3       2296
#undef HSMHV_MOD_WFVBS
#define HSMHV_MOD_WFVBS      2297
#undef HSMHV_MOD_WNSTI
#define HSMHV_MOD_WNSTI      2225
#undef HSMHV_MOD_WWSTI
#define HSMHV_MOD_WWSTI      2226
#undef HSMHV_MOD_WSCSTI1
#define HSMHV_MOD_WSCSTI1    2229
#undef HSMHV_MOD_WSCSTI2
#define HSMHV_MOD_WSCSTI2    2230
#undef HSMHV_MOD_WVTHSTI
#define HSMHV_MOD_WVTHSTI    2232
#undef HSMHV_MOD_WMUESTI1
#define HSMHV_MOD_WMUESTI1   2235
#undef HSMHV_MOD_WMUESTI2
#define HSMHV_MOD_WMUESTI2   2236
#undef HSMHV_MOD_WMUESTI3
#define HSMHV_MOD_WMUESTI3   2237
#undef HSMHV_MOD_WNSUBPSTI1
#define HSMHV_MOD_WNSUBPSTI1 2238
#undef HSMHV_MOD_WNSUBPSTI2
#define HSMHV_MOD_WNSUBPSTI2 2239
#undef HSMHV_MOD_WNSUBPSTI3
#define HSMHV_MOD_WNSUBPSTI3 2240
#undef HSMHV_MOD_WCGSO
#define HSMHV_MOD_WCGSO      2154
#undef HSMHV_MOD_WCGDO
#define HSMHV_MOD_WCGDO      2155
#undef HSMHV_MOD_WJS0
#define HSMHV_MOD_WJS0       2157
#undef HSMHV_MOD_WJS0SW
#define HSMHV_MOD_WJS0SW     2158
#undef HSMHV_MOD_WNJ
#define HSMHV_MOD_WNJ        2159
#undef HSMHV_MOD_WCISBK
#define HSMHV_MOD_WCISBK     2172
#undef HSMHV_MOD_WCLM1
#define HSMHV_MOD_WCLM1      2191
#undef HSMHV_MOD_WCLM2
#define HSMHV_MOD_WCLM2      2192
#undef HSMHV_MOD_WCLM3
#define HSMHV_MOD_WCLM3      2193
#undef HSMHV_MOD_WWFC
#define HSMHV_MOD_WWFC       2201
#undef HSMHV_MOD_WGIDL1
#define HSMHV_MOD_WGIDL1     2205
#undef HSMHV_MOD_WGIDL2
#define HSMHV_MOD_WGIDL2     2206
#undef HSMHV_MOD_WGLEAK1
#define HSMHV_MOD_WGLEAK1    2208
#undef HSMHV_MOD_WGLEAK2
#define HSMHV_MOD_WGLEAK2    2209
#undef HSMHV_MOD_WGLEAK3
#define HSMHV_MOD_WGLEAK3    2210
#undef HSMHV_MOD_WGLEAK6
#define HSMHV_MOD_WGLEAK6    2213
#undef HSMHV_MOD_WGLKSD1
#define HSMHV_MOD_WGLKSD1    2215
#undef HSMHV_MOD_WGLKSD2
#define HSMHV_MOD_WGLKSD2    2216
#undef HSMHV_MOD_WGLKB1
#define HSMHV_MOD_WGLKB1     2218
#undef HSMHV_MOD_WGLKB2
#define HSMHV_MOD_WGLKB2     2219
#undef HSMHV_MOD_WNFTRP
#define HSMHV_MOD_WNFTRP     2258
#undef HSMHV_MOD_WNFALP
#define HSMHV_MOD_WNFALP     2259
#undef HSMHV_MOD_WPTHROU
#define HSMHV_MOD_WPTHROU    2253
#undef HSMHV_MOD_WVDIFFJ
#define HSMHV_MOD_WVDIFFJ    2254
#undef HSMHV_MOD_WIBPC1
#define HSMHV_MOD_WIBPC1     2404
#undef HSMHV_MOD_WIBPC2
#define HSMHV_MOD_WIBPC2     2405
#undef HSMHV_MOD_WCGBO
#define HSMHV_MOD_WCGBO      2156
#undef HSMHV_MOD_WCVDSOVER
#define HSMHV_MOD_WCVDSOVER  2480
#undef HSMHV_MOD_WFALPH
#define HSMHV_MOD_WFALPH     2263
#undef HSMHV_MOD_WNPEXT
#define HSMHV_MOD_WNPEXT     2242
#undef HSMHV_MOD_WPOWRAT
#define HSMHV_MOD_WPOWRAT    2463
#undef HSMHV_MOD_WRD
#define HSMHV_MOD_WRD        2399
#undef HSMHV_MOD_WRD22
#define HSMHV_MOD_WRD22      2442
#undef HSMHV_MOD_WRD23
#define HSMHV_MOD_WRD23      2443
#undef HSMHV_MOD_WRD24
#define HSMHV_MOD_WRD24      2444
#undef HSMHV_MOD_WRDICT1
#define HSMHV_MOD_WRDICT1    2316
#undef HSMHV_MOD_WRDOV13
#define HSMHV_MOD_WRDOV13    2476
#undef HSMHV_MOD_WRDSLP1
#define HSMHV_MOD_WRDSLP1    2315
#undef HSMHV_MOD_WRDVB
#define HSMHV_MOD_WRDVB      2301
#undef HSMHV_MOD_WRDVD
#define HSMHV_MOD_WRDVD      2510
#undef HSMHV_MOD_WRDVG11
#define HSMHV_MOD_WRDVG11    2424
#undef HSMHV_MOD_WRS
#define HSMHV_MOD_WRS        2398
#undef HSMHV_MOD_WRTH0
#define HSMHV_MOD_WRTH0      2432
#undef HSMHV_MOD_WVOVER
#define HSMHV_MOD_WVOVER     2199

/* Cross-term dependence */
#undef HSMHV_MOD_PVMAX
#define HSMHV_MOD_PVMAX      3100
#undef HSMHV_MOD_PBGTMP1
#define HSMHV_MOD_PBGTMP1    3101
#undef HSMHV_MOD_PBGTMP2
#define HSMHV_MOD_PBGTMP2    3102
#undef HSMHV_MOD_PEG0
#define HSMHV_MOD_PEG0       3103
#undef HSMHV_MOD_PVFBOVER
#define HSMHV_MOD_PVFBOVER   3428
#undef HSMHV_MOD_PNOVER
#define HSMHV_MOD_PNOVER     3430
#undef HSMHV_MOD_PNOVERS
#define HSMHV_MOD_PNOVERS    3431
#undef HSMHV_MOD_PWL2
#define HSMHV_MOD_PWL2       3407
#undef HSMHV_MOD_PVFBC
#define HSMHV_MOD_PVFBC      3121
#undef HSMHV_MOD_PNSUBC
#define HSMHV_MOD_PNSUBC     3123
#undef HSMHV_MOD_PNSUBP
#define HSMHV_MOD_PNSUBP     3181
#undef HSMHV_MOD_PSCP1
#define HSMHV_MOD_PSCP1      3184
#undef HSMHV_MOD_PSCP2
#define HSMHV_MOD_PSCP2      3185
#undef HSMHV_MOD_PSCP3
#define HSMHV_MOD_PSCP3      3186
#undef HSMHV_MOD_PSC1
#define HSMHV_MOD_PSC1       3126
#undef HSMHV_MOD_PSC2
#define HSMHV_MOD_PSC2       3127
#undef HSMHV_MOD_PSC3
#define HSMHV_MOD_PSC3       3128
#undef HSMHV_MOD_PPGD1
#define HSMHV_MOD_PPGD1      3187
#undef HSMHV_MOD_PPGD3
#define HSMHV_MOD_PPGD3      3189
#undef HSMHV_MOD_PNDEP
#define HSMHV_MOD_PNDEP      3129
#undef HSMHV_MOD_PNINV
#define HSMHV_MOD_PNINV      3130
#undef HSMHV_MOD_PMUECB0
#define HSMHV_MOD_PMUECB0    3131
#undef HSMHV_MOD_PMUECB1
#define HSMHV_MOD_PMUECB1    3132
#undef HSMHV_MOD_PMUEPH1
#define HSMHV_MOD_PMUEPH1    3133
#undef HSMHV_MOD_PVTMP
#define HSMHV_MOD_PVTMP      3141
#undef HSMHV_MOD_PWVTH0
#define HSMHV_MOD_PWVTH0     3142
#undef HSMHV_MOD_PMUESR1
#define HSMHV_MOD_PMUESR1    3143
#undef HSMHV_MOD_PMUETMP
#define HSMHV_MOD_PMUETMP    3195
#undef HSMHV_MOD_PSUB1
#define HSMHV_MOD_PSUB1      3151
#undef HSMHV_MOD_PSUB2
#define HSMHV_MOD_PSUB2      3152
#undef HSMHV_MOD_PSVDS
#define HSMHV_MOD_PSVDS      3286
#undef HSMHV_MOD_PSVBS
#define HSMHV_MOD_PSVBS      3284
#undef HSMHV_MOD_PSVGS
#define HSMHV_MOD_PSVGS      3283
#undef HSMHV_MOD_PFN1
#define HSMHV_MOD_PFN1       3294
#undef HSMHV_MOD_PFN2
#define HSMHV_MOD_PFN2       3295
#undef HSMHV_MOD_PFN3
#define HSMHV_MOD_PFN3       3296
#undef HSMHV_MOD_PFVBS
#define HSMHV_MOD_PFVBS      3297
#undef HSMHV_MOD_PNSTI
#define HSMHV_MOD_PNSTI      3225
#undef HSMHV_MOD_PWSTI
#define HSMHV_MOD_PWSTI      3226
#undef HSMHV_MOD_PSCSTI1
#define HSMHV_MOD_PSCSTI1    3229
#undef HSMHV_MOD_PSCSTI2
#define HSMHV_MOD_PSCSTI2    3230
#undef HSMHV_MOD_PVTHSTI
#define HSMHV_MOD_PVTHSTI    3232
#undef HSMHV_MOD_PMUESTI1
#define HSMHV_MOD_PMUESTI1   3235
#undef HSMHV_MOD_PMUESTI2
#define HSMHV_MOD_PMUESTI2   3236
#undef HSMHV_MOD_PMUESTI3
#define HSMHV_MOD_PMUESTI3   3237
#undef HSMHV_MOD_PNSUBPSTI1
#define HSMHV_MOD_PNSUBPSTI1 3238
#undef HSMHV_MOD_PNSUBPSTI2
#define HSMHV_MOD_PNSUBPSTI2 3239
#undef HSMHV_MOD_PNSUBPSTI3
#define HSMHV_MOD_PNSUBPSTI3 3240
#undef HSMHV_MOD_PCGSO
#define HSMHV_MOD_PCGSO      3154
#undef HSMHV_MOD_PCGDO
#define HSMHV_MOD_PCGDO      3155
#undef HSMHV_MOD_PJS0
#define HSMHV_MOD_PJS0       3157
#undef HSMHV_MOD_PJS0SW
#define HSMHV_MOD_PJS0SW     3158
#undef HSMHV_MOD_PNJ
#define HSMHV_MOD_PNJ        3159
#undef HSMHV_MOD_PCISBK
#define HSMHV_MOD_PCISBK     3172
#undef HSMHV_MOD_PCLM1
#define HSMHV_MOD_PCLM1      3191
#undef HSMHV_MOD_PCLM2
#define HSMHV_MOD_PCLM2      3192
#undef HSMHV_MOD_PCLM3
#define HSMHV_MOD_PCLM3      3193
#undef HSMHV_MOD_PWFC
#define HSMHV_MOD_PWFC       3201
#undef HSMHV_MOD_PGIDL1
#define HSMHV_MOD_PGIDL1     3205
#undef HSMHV_MOD_PGIDL2
#define HSMHV_MOD_PGIDL2     3206
#undef HSMHV_MOD_PGLEAK1
#define HSMHV_MOD_PGLEAK1    3208
#undef HSMHV_MOD_PGLEAK2
#define HSMHV_MOD_PGLEAK2    3209
#undef HSMHV_MOD_PGLEAK3
#define HSMHV_MOD_PGLEAK3    3210
#undef HSMHV_MOD_PGLEAK6
#define HSMHV_MOD_PGLEAK6    3213
#undef HSMHV_MOD_PGLKSD1
#define HSMHV_MOD_PGLKSD1    3215
#undef HSMHV_MOD_PGLKSD2
#define HSMHV_MOD_PGLKSD2    3216
#undef HSMHV_MOD_PGLKB1
#define HSMHV_MOD_PGLKB1     3218
#undef HSMHV_MOD_PGLKB2
#define HSMHV_MOD_PGLKB2     3219
#undef HSMHV_MOD_PNFTRP
#define HSMHV_MOD_PNFTRP     3258
#undef HSMHV_MOD_PNFALP
#define HSMHV_MOD_PNFALP     3259
#undef HSMHV_MOD_PPTHROU
#define HSMHV_MOD_PPTHROU    3253
#undef HSMHV_MOD_PVDIFFJ
#define HSMHV_MOD_PVDIFFJ    3254
#undef HSMHV_MOD_PIBPC1
#define HSMHV_MOD_PIBPC1     3404
#undef HSMHV_MOD_PIBPC2
#define HSMHV_MOD_PIBPC2     3405
#undef HSMHV_MOD_PCGBO
#define HSMHV_MOD_PCGBO      3156
#undef HSMHV_MOD_PCVDSOVER
#define HSMHV_MOD_PCVDSOVER  3480
#undef HSMHV_MOD_PFALPH
#define HSMHV_MOD_PFALPH     3263
#undef HSMHV_MOD_PNPEXT
#define HSMHV_MOD_PNPEXT     3242
#undef HSMHV_MOD_PPOWRAT
#define HSMHV_MOD_PPOWRAT    3463
#undef HSMHV_MOD_PRD
#define HSMHV_MOD_PRD        3399
#undef HSMHV_MOD_PRD22
#define HSMHV_MOD_PRD22      3442
#undef HSMHV_MOD_PRD23
#define HSMHV_MOD_PRD23      3443
#undef HSMHV_MOD_PRD24
#define HSMHV_MOD_PRD24      3444
#undef HSMHV_MOD_PRDICT1
#define HSMHV_MOD_PRDICT1    3316
#undef HSMHV_MOD_PRDOV13
#define HSMHV_MOD_PRDOV13    3476
#undef HSMHV_MOD_PRDSLP1
#define HSMHV_MOD_PRDSLP1    3315
#undef HSMHV_MOD_PRDVB
#define HSMHV_MOD_PRDVB      3301
#undef HSMHV_MOD_PRDVD
#define HSMHV_MOD_PRDVD      3510
#undef HSMHV_MOD_PRDVG11
#define HSMHV_MOD_PRDVG11    3424
#undef HSMHV_MOD_PRS
#define HSMHV_MOD_PRS        3398
#undef HSMHV_MOD_PRTH0
#define HSMHV_MOD_PRTH0      3432
#undef HSMHV_MOD_PVOVER
#define HSMHV_MOD_PVOVER     3199

/* device requests */
#undef HSMHV_DNODE
#define HSMHV_DNODE          341
#undef HSMHV_GNODE
#define HSMHV_GNODE          342
#undef HSMHV_SNODE
#define HSMHV_SNODE          343
#undef HSMHV_BNODE
#define HSMHV_BNODE          344
/* #define HSMHV_TEMPNODE       345	not used */
#undef HSMHV_DNODEPRIME
#define HSMHV_DNODEPRIME     346
#undef HSMHV_SNODEPRIME
#define HSMHV_SNODEPRIME     347
/* #define HSMHV_BNODEPRIME     395	not used */
/* #define HSMHV_DBNODE         396	not used */
/* #define HSMHV_SBNODE         397	not used */
/* #define HSMHV_VBD            347 */
#undef HSMHV_VBD
#define HSMHV_VBD            466
#undef HSMHV_VBS
#define HSMHV_VBS            348
#undef HSMHV_VGS
#define HSMHV_VGS            349
#undef HSMHV_VDS
#define HSMHV_VDS            350
#undef HSMHV_CD
#define HSMHV_CD             351
#undef HSMHV_CBS
#define HSMHV_CBS            352
#undef HSMHV_CBD
#define HSMHV_CBD            353
#undef HSMHV_GM
#define HSMHV_GM             354
#undef HSMHV_GDS
#define HSMHV_GDS            355
#undef HSMHV_GMBS
#define HSMHV_GMBS           356
#undef HSMHV_GMT
#define HSMHV_GMT            465
/* #define HSMHV_ISUBT          466 */
#undef HSMHV_GBD
#define HSMHV_GBD            357
#undef HSMHV_GBS
#define HSMHV_GBS            358
#undef HSMHV_QB
#define HSMHV_QB             359
#undef HSMHV_CQB
#define HSMHV_CQB            360
/* #define HSMHV_QTH            467	not used */
/* #define HSMHV_CQTH           468	not used */
/* #define HSMHV_CTH            469	not used */
#undef HSMHV_QG
#define HSMHV_QG             361
#undef HSMHV_CQG
#define HSMHV_CQG            362
#undef HSMHV_QD
#define HSMHV_QD             363
#undef HSMHV_CQD
#define HSMHV_CQD            364
#undef HSMHV_CGG
#define HSMHV_CGG            365
#undef HSMHV_CGD
#define HSMHV_CGD            366
#undef HSMHV_CGS
#define HSMHV_CGS            367
#undef HSMHV_CBG
#define HSMHV_CBG            368
#undef HSMHV_CAPBD
#define HSMHV_CAPBD          369
/* #define HSMHV_CQBD           370	not used */
#undef HSMHV_CAPBS
#define HSMHV_CAPBS          371
/* #define HSMHV_CQBS           372	not used */
#undef HSMHV_CDG
#define HSMHV_CDG            373
#undef HSMHV_CDD
#define HSMHV_CDD            374
#undef HSMHV_CDS
#define HSMHV_CDS            375
#undef HSMHV_VON
#define HSMHV_VON            376
#undef HSMHV_VDSAT
#define HSMHV_VDSAT          377
#undef HSMHV_QBS
#define HSMHV_QBS            378
#undef HSMHV_QBD
#define HSMHV_QBD            379
#undef HSMHV_SOURCECONDUCT
#define HSMHV_SOURCECONDUCT  380
#undef HSMHV_DRAINCONDUCT
#define HSMHV_DRAINCONDUCT   381
#undef HSMHV_CBDB
#define HSMHV_CBDB           382
#undef HSMHV_CBSB
#define HSMHV_CBSB           383
#undef HSMHV_MOD_RBPB
#define HSMHV_MOD_RBPB       389
#undef HSMHV_MOD_RBPD
#define HSMHV_MOD_RBPD       390
#undef HSMHV_MOD_RBPS
#define HSMHV_MOD_RBPS       391
#undef HSMHV_MOD_RBDB
#define HSMHV_MOD_RBDB       392
#undef HSMHV_MOD_RBSB
#define HSMHV_MOD_RBSB       393
#undef HSMHV_MOD_GBMIN
#define HSMHV_MOD_GBMIN      394

#undef HSMHV_ISUB
#define HSMHV_ISUB           410
#undef HSMHV_IGIDL
#define HSMHV_IGIDL          411
#undef HSMHV_IGISL
#define HSMHV_IGISL          412
#undef HSMHV_IGD
#define HSMHV_IGD            413
#undef HSMHV_IGS
#define HSMHV_IGS            414
#undef HSMHV_IGB
#define HSMHV_IGB            415
#undef HSMHV_CGSO
#define HSMHV_CGSO           416
#undef HSMHV_CGBO
#define HSMHV_CGBO           417
#undef HSMHV_CGDO
#define HSMHV_CGDO           418

#undef HSMHV_MOD_TCJBD
#define HSMHV_MOD_TCJBD         92
#undef HSMHV_MOD_TCJBS
#define HSMHV_MOD_TCJBS         93
#undef HSMHV_MOD_TCJBDSW
#define HSMHV_MOD_TCJBDSW       94 
#undef HSMHV_MOD_TCJBSSW
#define HSMHV_MOD_TCJBSSW       95  
#undef HSMHV_MOD_TCJBDSWG
#define HSMHV_MOD_TCJBDSWG      96   
#undef HSMHV_MOD_TCJBSSWG
#define HSMHV_MOD_TCJBSSWG      97   

#undef HSMHV_MOD_VGS_MAX
#define HSMHV_MOD_VGS_MAX          4001
#undef HSMHV_MOD_VGD_MAX
#define HSMHV_MOD_VGD_MAX          4002
#undef HSMHV_MOD_VGB_MAX
#define HSMHV_MOD_VGB_MAX          4003
#undef HSMHV_MOD_VDS_MAX
#define HSMHV_MOD_VDS_MAX          4004
#undef HSMHV_MOD_VBS_MAX
#define HSMHV_MOD_VBS_MAX          4005
#undef HSMHV_MOD_VBD_MAX
#define HSMHV_MOD_VBD_MAX          4006
#undef HSMHV_MOD_VGSR_MAX
#define HSMHV_MOD_VGSR_MAX         4007
#undef HSMHV_MOD_VGDR_MAX
#define HSMHV_MOD_VGDR_MAX         4008
#undef HSMHV_MOD_VGBR_MAX
#define HSMHV_MOD_VGBR_MAX         4009
#undef HSMHV_MOD_VBSR_MAX
#define HSMHV_MOD_VBSR_MAX         4010
#undef HSMHV_MOD_VBDR_MAX
#define HSMHV_MOD_VBDR_MAX         4011

/* Prototype has to be adapted! 
extern void HSMHVevaluate(double,double,double,HSMHV1Instance*,HSMHV1Model*,
        double*,double*,double*, double*, double*, double*, double*, 
        double*, double*, double*, double*, double*, double*, double*, 
        double*, double*, double*, double*, Shim::Ckt *);
*/

// --- Parameter tables and dispatchers (defined in devsup/mpar) ------
namespace Shim { struct IfParm; struct IfValue; }
extern Shim::IfParm HSMHVpTable[];
extern int HSMHVpTSize;
extern Shim::IfParm HSMHVmPTable[];
extern int HSMHVmPTSize;
int HSMHVmParam(int param, Shim::IfValue *value, HSMHV1Model *model);
int HSMHVparam(int param, Shim::IfValue *value, HSMHV1Instance *inst, Shim::IfValue *select);

// --- Compatibility macros for v2 code that uses function-style access ------
#undef HSMHVnextInstance
#define HSMHVnextInstance(inst)  ((inst)->HSMHVnextInstance)
#undef HSMHVnextModel
#define HSMHVnextModel(mod)     ((mod)->HSMHVnextModel)
#undef HSMHVinstances
#define HSMHVinstances(mod)     ((mod)->HSMHVinstances)

// --- UCB entry points (defined in setup/temp/load .cpp) ------
int HSMHVsetup(Shim::Matrix*, HSMHV1Model*, Shim::Ckt*, int*);
int HSMHVtemp(HSMHV1Model*, Shim::Ckt*);
int HSMHVload(HSMHV1Model*, Shim::Ckt*);
int HSMHVevaluate(double Vdse, double Vgse, double Vbse,
                  double Vds, double Vgs, double Vbs,
                  double vbs_jct, double vbd_jct, double Vsubs,
                  double deltemp,
                  HSMHV1Instance *here, HSMHV1Model *model, Shim::Ckt *ckt);

} // namespace neospice::hisimhv1
