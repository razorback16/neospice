/**********
License              : 3-clause BSD
Spice3 Implementation: 2019-2020 Dietmar Warning, Markus Müller, Mario Krattenmacher
Model Author         : (Copyright 1993-2024) Michael Schroter
**********/

/*
 * Function to load the COMPLEX circuit matrix using the
 * small signal parameters saved during a previous DC operating
 * point analysis.
 */

// Translated to C++ for neospice by tools/ngspice_migrate.

#include "devices/hicum2/hicum2_def.hpp"
#include "devices/hicum2/hicum2_shim.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

#include "devices/ucb_compat.hpp"

namespace neospice::hicum2 {

using namespace Shim;

int
HICUMacLoad(HICUMModel *inModel, Shim::Ckt *ckt)
{
    auto &mat = *ckt->acmat;
    HICUMInstance *here;
    HICUMModel *model = inModel;
    double Ibpei_Vbpei;
    double Ibpei_Vrth;

    double Ibiei_Vbiei;
    double Ibiei_Vxf;
    double Ibiei_Vbici;
    double Ibiei_Vrth;

    double Ibici_Vbici;
    double Ibici_Vbiei;
    double Ibici_Vrth;

    double Ibpci_Vbpci;
    double Ibpci_Vrth;

    double Isici_Vsici;
    double Isici_Vrth;

    double Iciei_Vbiei;
    double Iciei_Vbici;
    double Iciei_Vrth;
    double Iciei_Vxf2;


    double Ibpbi_Vbpbi;
    double Ibpbi_Vbici;
    double Ibpbi_Vbiei;
    double Ibpbi_Vrth;

    double Isis_Vsis;
    double Irth_Vrth;
    double Icic_Vcic, Icic_Vrth;
    double Ieie_Veie, Ieie_Vrth;
    double Ibbp_Vbbp, Ibbp_Vrth;

    double Ibpsi_Vbpci;
    double Ibpsi_Vsici;
    double Ibpsi_Vrth;

    double XQrbi_Vbpbi;
    double XQrbi_Vbiei;
    double XQrbi_Vbici;
    double XQrbi_Vrth;
    double XQjei_Vbiei;
    double XQjei_Vrth;
    double XQjci_Vbici;
    double XQjci_Vrth;
    double XQjep_Vbpei;
    double XQjep_Vrth;
    double volatile Xqjcx0_t_i_Vbci;
    double Xqjcx0_t_i_Vrth;
    double volatile Xqjcx0_t_ii_Vbpci;
    double Xqjcx0_t_ii_Vrth;
    double XQdsu_Vbpci;
    double XQdsu_Vsici;
    double XQdsu_Vrth;
    double XQjs_Vsici;
    double XQjs_Vrth;
    double XQscp_Vsc;
    double XQscp_Vrth;
    double XQbepar1_Vbe;
    double XQbepar2_Vbpe;
    double XQbcpar1_Vbci;
    double XQbcpar2_Vbpci;
    double XQsu_Vsis;
    double XQcth_Vrth;
    double XQf_Vbiei;
    double XQf_Vbici;
    double XQf_Vrth;
    double XQf_Vxf;
    double XQr_Vrth;
    double XQr_Vbiei;
    double XQr_Vbici;

    double XQxf_Vxf;
    double XQxf1_Vxf1;
    double XQxf2_Vxf2;

    double Ixf1_Vbiei;
    double Ixf1_Vbici;
    double Ixf1_Vxf2 ;
    double Ixf1_Vxf1 ;
    double Ixf1_Vrth ;

    double Ixf2_Vbiei;
    double Ixf2_Vbici;
    double Ixf2_Vxf2 ;
    double Ixf2_Vxf1 ;
    double Ixf2_Vrth ;

    double Ixf_Vbiei ;
    double Ixf_Vbici ;
    double Ixf_Vxf ;
    double Ixf_Vrth ;

    double Ith_Vrth, Ith_Vbiei, Ith_Vbici, Ith_Vbpbi, Ith_Vbpci, Ith_Vbpei, Ith_Vciei, Ith_Vsici, Ith_Vcic, Ith_Vbbp, Ith_Veie;

    /*  loop through all the models */
    for( ; model != NULL; model = HICUMnextModel(model)) {

        /* loop through all the instances of the model */
        for( here = HICUMinstances(model); here!= NULL;
                here = HICUMnextInstance(here)) {


            // get all derivatives of branch DC currents
            if(model->HICUMrcxGiven && model->HICUMrcx != 0) {
                Icic_Vcic    = 1/here->HICUMrcx_t.rpart;
                Icic_Vrth    = -*(ckt->CKTstate0 + here->HICUMvcic)/here->HICUMrcx_t.rpart/here->HICUMrcx_t.rpart*here->HICUMrcx_t.dpart;
            } else {
                Icic_Vcic    = 0.0;
                Icic_Vrth    = 0.0;
            }
            if(model->HICUMrbxGiven && model->HICUMrbx != 0) {
                Ibbp_Vbbp    = 1/here->HICUMrbx_t.rpart;
                Ibbp_Vrth    = -*(ckt->CKTstate0 + here->HICUMvbbp)/here->HICUMrbx_t.rpart/here->HICUMrbx_t.rpart*here->HICUMrbx_t.dpart;
            } else {
                Ibbp_Vbbp    = 0.0;
                Ibbp_Vrth    = 0.0;
            }
            if(model->HICUMreGiven && model->HICUMre != 0) {
                Ieie_Veie    = 1/here->HICUMre_t.rpart;
                Ieie_Vrth    = -*(ckt->CKTstate0 + here->HICUMveie)/here->HICUMre_t.rpart/here->HICUMre_t.rpart*here->HICUMre_t.dpart;
            } else {
                Ieie_Veie    = 0.0;
                Ieie_Vrth    = 0.0;
            }
            if(model->HICUMrsuGiven && model->HICUMrsu != 0) {
                Isis_Vsis    = 1/model->HICUMrsu*here->HICUMm;
            } else {
                Isis_Vsis    = 0.0;
            }
            if(model->HICUMselfheat) {
                Irth_Vrth    = (1/here->HICUMrth_t.rpart - *(ckt->CKTstate0 + here->HICUMvrth)/(here->HICUMrth_t.rpart*here->HICUMrth_t.rpart) * here->HICUMrth_t.dpart);
            } else {
                Irth_Vrth    = 0.0;
            }



            Ibiei_Vbiei = *(ckt->CKTstate0 + here->HICUMibiei_Vbiei);
            Ibiei_Vxf   = *(ckt->CKTstate0 + here->HICUMibiei_Vxf);
            Ibiei_Vbici = *(ckt->CKTstate0 + here->HICUMibiei_Vbici);
            Ibiei_Vrth  = *(ckt->CKTstate0 + here->HICUMibiei_Vrth);

            Ibpei_Vbpei = *(ckt->CKTstate0 + here->HICUMibpei_Vbpei);
            Ibpei_Vrth  = *(ckt->CKTstate0 + here->HICUMibpei_Vrth);

            Iciei_Vbiei = *(ckt->CKTstate0 + here->HICUMiciei_Vbiei);
            Iciei_Vbici = *(ckt->CKTstate0 + here->HICUMiciei_Vbici);
            Iciei_Vrth  = *(ckt->CKTstate0 + here->HICUMiciei_Vrth);
            Iciei_Vxf2  = *(ckt->CKTstate0 + here->HICUMiciei_Vxf2);

            Ibici_Vbici = *(ckt->CKTstate0 + here->HICUMibici_Vbici);
            Ibici_Vbiei = *(ckt->CKTstate0 + here->HICUMibici_Vbiei);
            Ibici_Vrth  = *(ckt->CKTstate0 + here->HICUMibici_Vrth);

            Ibpbi_Vbpbi = *(ckt->CKTstate0 + here->HICUMibpbi_Vbpbi);
            Ibpbi_Vbiei = *(ckt->CKTstate0 + here->HICUMibpbi_Vbiei);
            Ibpbi_Vbici = *(ckt->CKTstate0 + here->HICUMibpbi_Vbici);
            Ibpbi_Vrth  = *(ckt->CKTstate0 + here->HICUMibpbi_Vrth);

            Ibpci_Vbpci = *(ckt->CKTstate0 + here->HICUMibpci_Vbpci);
            Ibpci_Vrth  = *(ckt->CKTstate0 + here->HICUMibpci_Vrth);

            Isici_Vsici = *(ckt->CKTstate0 + here->HICUMisici_Vsici);
            Isici_Vrth  = *(ckt->CKTstate0 + here->HICUMisici_Vrth);

            Ibpsi_Vbpci = *(ckt->CKTstate0 + here->HICUMibpsi_Vbpci);
            Ibpsi_Vsici = *(ckt->CKTstate0 + here->HICUMibpsi_Vsici);
            Ibpsi_Vrth  = *(ckt->CKTstate0 + here->HICUMibpsi_Vrth);

            Ith_Vrth    = *(ckt->CKTstate0 + here->HICUMith_Vrth);
            Ith_Vbiei   = *(ckt->CKTstate0 + here->HICUMith_Vbiei);
            Ith_Vbici   = *(ckt->CKTstate0 + here->HICUMith_Vbici);
            Ith_Vbpbi   = *(ckt->CKTstate0 + here->HICUMith_Vbpbi);
            Ith_Vbpci   = *(ckt->CKTstate0 + here->HICUMith_Vbpci);
            Ith_Vbpei   = *(ckt->CKTstate0 + here->HICUMith_Vbpei);
            Ith_Vciei   = *(ckt->CKTstate0 + here->HICUMith_Vciei);
            Ith_Vsici   = *(ckt->CKTstate0 + here->HICUMith_Vsici);
            Ith_Vcic    = *(ckt->CKTstate0 + here->HICUMith_Vcic);
            Ith_Vbbp    = *(ckt->CKTstate0 + here->HICUMith_Vbbp);
            Ith_Veie    = *(ckt->CKTstate0 + here->HICUMith_Veie);

            Ixf1_Vbiei  = *(ckt->CKTstate0 + here->HICUMixf1_Vbiei);
            Ixf1_Vbici  = *(ckt->CKTstate0 + here->HICUMixf1_Vbici);
            Ixf1_Vxf2   = *(ckt->CKTstate0 + here->HICUMixf1_Vxf2);
            Ixf1_Vxf1   = *(ckt->CKTstate0 + here->HICUMixf1_Vxf1);
            Ixf1_Vrth   = *(ckt->CKTstate0 + here->HICUMixf1_Vrth);

            Ixf2_Vbiei  = *(ckt->CKTstate0 + here->HICUMixf2_Vbiei);
            Ixf2_Vbici  = *(ckt->CKTstate0 + here->HICUMixf2_Vbici);
            Ixf2_Vxf2   = *(ckt->CKTstate0 + here->HICUMixf2_Vxf2);
            Ixf2_Vxf1   = *(ckt->CKTstate0 + here->HICUMixf2_Vxf1);
            Ixf2_Vrth   = *(ckt->CKTstate0 + here->HICUMixf2_Vrth);

            Ixf_Vbiei   = *(ckt->CKTstate0 + here->HICUMixf_Vbiei);
            Ixf_Vbici   = *(ckt->CKTstate0 + here->HICUMixf_Vbici);
            Ixf_Vxf     = *(ckt->CKTstate0 + here->HICUMixf_Vxf);
            Ixf_Vrth    = *(ckt->CKTstate0 + here->HICUMixf_Vrth);

////////////////////////////////////
//////////  The real part  /////////
////////////////////////////////////

//          Stamp element: Ibiei
            mat.add(here->HICUMbaseBIBaseBIPtr, Ibiei_Vbiei);
            mat.add(here->HICUMemitEIEmitEIPtr, Ibiei_Vbiei);
            mat.add(here->HICUMbaseBIEmitEIPtr, -Ibiei_Vbiei);
            mat.add(here->HICUMemitEIBaseBIPtr, -Ibiei_Vbiei);
            mat.add(here->HICUMbaseBIBaseBIPtr, Ibiei_Vbici);
            mat.add(here->HICUMemitEICollCIPtr, Ibiei_Vbici);
            mat.add(here->HICUMbaseBICollCIPtr, -Ibiei_Vbici);
            mat.add(here->HICUMemitEIBaseBIPtr, -Ibiei_Vbici);
            if (model->HICUMnqs) {
                mat.add(here->HICUMbaseBIXfPtr, model->HICUMtype*Ibiei_Vxf);
                mat.add(here->HICUMemitEIXfPtr, -model->HICUMtype*Ibiei_Vxf);
            }

//          Stamp element: Ibpei
            mat.add(here->HICUMbaseBPBaseBPPtr, Ibpei_Vbpei);
            mat.add(here->HICUMemitEIEmitEIPtr, Ibpei_Vbpei);
            mat.add(here->HICUMbaseBPEmitEIPtr, -Ibpei_Vbpei);
            mat.add(here->HICUMemitEIBaseBPPtr, -Ibpei_Vbpei);

//          Stamp element: Ibici
            mat.add(here->HICUMbaseBIBaseBIPtr, Ibici_Vbici);
            mat.add(here->HICUMcollCICollCIPtr, Ibici_Vbici);
            mat.add(here->HICUMcollCIBaseBIPtr, -Ibici_Vbici);
            mat.add(here->HICUMbaseBICollCIPtr, -Ibici_Vbici);
            mat.add(here->HICUMbaseBIBaseBIPtr, Ibici_Vbiei);
            mat.add(here->HICUMcollCIEmitEIPtr, Ibici_Vbiei);
            mat.add(here->HICUMcollCIBaseBIPtr, -Ibici_Vbiei);
            mat.add(here->HICUMbaseBIEmitEIPtr, -Ibici_Vbiei);

//          Stamp element: Iciei
            mat.add(here->HICUMcollCIBaseBIPtr, Iciei_Vbiei);
            mat.add(here->HICUMemitEIEmitEIPtr, Iciei_Vbiei);
            mat.add(here->HICUMcollCIEmitEIPtr, -Iciei_Vbiei);
            mat.add(here->HICUMemitEIBaseBIPtr, -Iciei_Vbiei);
            mat.add(here->HICUMcollCIBaseBIPtr, Iciei_Vbici);
            mat.add(here->HICUMemitEICollCIPtr, Iciei_Vbici);
            mat.add(here->HICUMcollCICollCIPtr, -Iciei_Vbici);
            mat.add(here->HICUMemitEIBaseBIPtr, -Iciei_Vbici);
            if (model->HICUMnqs) {
                mat.add(here->HICUMcollCIXf2Ptr, model->HICUMtype*Iciei_Vxf2);
                mat.add(here->HICUMemitEIXf2Ptr, -model->HICUMtype*Iciei_Vxf2);
            }


//          Stamp element: Ibpci
            mat.add(here->HICUMbaseBPBaseBPPtr, Ibpci_Vbpci);
            mat.add(here->HICUMcollCICollCIPtr, Ibpci_Vbpci);
            mat.add(here->HICUMbaseBPCollCIPtr, -Ibpci_Vbpci);
            mat.add(here->HICUMcollCIBaseBPPtr, -Ibpci_Vbpci);

//          Stamp element: Rcx
            mat.add(here->HICUMcollCollPtr, Icic_Vcic);
            mat.add(here->HICUMcollCICollCIPtr, Icic_Vcic);
            mat.add(here->HICUMcollCICollPtr, -Icic_Vcic);
            mat.add(here->HICUMcollCollCIPtr, -Icic_Vcic);

//          Stamp element: Rbx
            mat.add(here->HICUMbaseBasePtr, Ibbp_Vbbp);
            mat.add(here->HICUMbaseBPBaseBPPtr, Ibbp_Vbbp);
            mat.add(here->HICUMbaseBPBasePtr, -Ibbp_Vbbp);
            mat.add(here->HICUMbaseBaseBPPtr, -Ibbp_Vbbp);

//          Stamp element: Re
            mat.add(here->HICUMemitEmitPtr, Ieie_Veie);
            mat.add(here->HICUMemitEIEmitEIPtr, Ieie_Veie);
            mat.add(here->HICUMemitEIEmitPtr, -Ieie_Veie);
            mat.add(here->HICUMemitEmitEIPtr, -Ieie_Veie);

//          Stamp element: Ibpbi
            if (here->HICUMrbi>0.0) {
                mat.add(here->HICUMbaseBPBaseBPPtr, Ibpbi_Vbpbi);
                mat.add(here->HICUMbaseBIBaseBIPtr, Ibpbi_Vbpbi);
                mat.add(here->HICUMbaseBPBaseBIPtr, -Ibpbi_Vbpbi);
                mat.add(here->HICUMbaseBIBaseBPPtr, -Ibpbi_Vbpbi);
                mat.add(here->HICUMbaseBPBaseBIPtr, Ibpbi_Vbiei);
                mat.add(here->HICUMbaseBIEmitEIPtr, Ibpbi_Vbiei);
                mat.add(here->HICUMbaseBPEmitEIPtr, -Ibpbi_Vbiei);
                mat.add(here->HICUMbaseBIBaseBIPtr, -Ibpbi_Vbiei);
                mat.add(here->HICUMbaseBPBaseBIPtr, Ibpbi_Vbici);
                mat.add(here->HICUMbaseBICollCIPtr, Ibpbi_Vbici);
                mat.add(here->HICUMbaseBPCollCIPtr, -Ibpbi_Vbici);
                mat.add(here->HICUMbaseBIBaseBIPtr, -Ibpbi_Vbici);
            };

//          Stamp element: Isici
            mat.add(here->HICUMsubsSISubsSIPtr, Isici_Vsici);
            mat.add(here->HICUMcollCICollCIPtr, Isici_Vsici);
            mat.add(here->HICUMsubsSICollCIPtr, -Isici_Vsici);
            mat.add(here->HICUMcollCISubsSIPtr, -Isici_Vsici);

//          Stamp element: Ibpsi
            mat.add(here->HICUMbaseBPSubsSIPtr, Ibpsi_Vsici);
            mat.add(here->HICUMsubsSICollCIPtr, Ibpsi_Vsici);
            mat.add(here->HICUMbaseBPCollCIPtr, -Ibpsi_Vsici);
            mat.add(here->HICUMsubsSISubsSIPtr, -Ibpsi_Vsici);
            mat.add(here->HICUMbaseBPBaseBPPtr, Ibpsi_Vbpci);
            mat.add(here->HICUMsubsSICollCIPtr, Ibpsi_Vbpci);
            mat.add(here->HICUMbaseBPCollCIPtr, -Ibpsi_Vbpci);
            mat.add(here->HICUMsubsSIBaseBPPtr, -Ibpsi_Vbpci);

//          Stamp element: Rsu
            mat.add(here->HICUMsubsSubsPtr, Isis_Vsis);
            mat.add(here->HICUMsubsSISubsSIPtr, Isis_Vsis);
            mat.add(here->HICUMsubsSISubsPtr, -Isis_Vsis);
            mat.add(here->HICUMsubsSubsSIPtr, -Isis_Vsis);

            if (model->HICUMnqs) {
                //Ixf1
                mat.add(here->HICUMxf1BaseBIPtr, model->HICUMtype*Ixf1_Vbiei);
                mat.add(here->HICUMxf1EmitEIPtr, -model->HICUMtype*Ixf1_Vbiei);
                mat.add(here->HICUMxf1BaseBIPtr, model->HICUMtype*Ixf1_Vbici);
                mat.add(here->HICUMxf1CollCIPtr, -model->HICUMtype*Ixf1_Vbici);
                mat.add(here->HICUMxf1Xf2Ptr, +Ixf1_Vxf2);
                mat.add(here->HICUMxf1Xf1Ptr, +Ixf1_Vxf1);
                //Ixf2
                mat.add(here->HICUMxf2BaseBIPtr, model->HICUMtype*Ixf2_Vbiei);
                mat.add(here->HICUMxf2EmitEIPtr, -model->HICUMtype*Ixf2_Vbiei);
                mat.add(here->HICUMxf2BaseBIPtr, model->HICUMtype*Ixf2_Vbici);
                mat.add(here->HICUMxf2CollCIPtr, -model->HICUMtype*Ixf2_Vbici);
                mat.add(here->HICUMxf2Xf2Ptr, +Ixf2_Vxf2);
                mat.add(here->HICUMxf2Xf1Ptr, +Ixf2_Vxf1);
                //Ixf
                mat.add(here->HICUMxfBaseBIPtr, model->HICUMtype*Ixf_Vbiei);
                mat.add(here->HICUMxfEmitEIPtr, -model->HICUMtype*Ixf_Vbiei);
                mat.add(here->HICUMxfBaseBIPtr, model->HICUMtype*Ixf_Vbici);
                mat.add(here->HICUMxfCollCIPtr, -model->HICUMtype*Ixf_Vbici);
                mat.add(here->HICUMxfXfPtr, +Ixf_Vxf);
            }

////////////////////////////////////
//////////  The complex part  //////
////////////////////////////////////

            //Qrbi
            XQrbi_Vbpbi       = *(ckt->CKTstate0 + here->HICUMcqrbi)      * ckt->CKTomega;
            XQrbi_Vbiei       = here->HICUMqrbi_Vbiei * ckt->CKTomega;
            XQrbi_Vbici       = here->HICUMqrbi_Vbici * ckt->CKTomega;
            XQrbi_Vrth        = here->HICUMqrbi_Vrth  * ckt->CKTomega;
            //Qjei
            XQjei_Vbiei       = *(ckt->CKTstate0 + here->HICUMcqjei)      * ckt->CKTomega;
            XQjei_Vrth        = here->HICUMqjei_Vrth  * ckt->CKTomega;
            //Qf
            XQf_Vbiei         = *(ckt->CKTstate0 + here->HICUMcqf)        * ckt->CKTomega;
            XQf_Vbici         = here->HICUMqf_Vbici   * ckt->CKTomega;
            XQf_Vrth          = here->HICUMqf_Vrth    * ckt->CKTomega;
            XQf_Vxf           = here->HICUMqf_Vxf     * ckt->CKTomega;
            //Qr
            XQr_Vbici         = *(ckt->CKTstate0 + here->HICUMcqr)        * ckt->CKTomega;
            XQr_Vbiei         = here->HICUMqr_Vbiei   * ckt->CKTomega;
            XQr_Vrth          = here->HICUMqr_Vrth    * ckt->CKTomega;
            //Qjci
            XQjci_Vbici       = *(ckt->CKTstate0 + here->HICUMcqjci)      * ckt->CKTomega;
            XQjci_Vrth        = here->HICUMqjci_Vrth  * ckt->CKTomega;
            //Qjep
            XQjep_Vbpei       = *(ckt->CKTstate0 + here->HICUMcqjep)      * ckt->CKTomega;
            XQjep_Vrth        = here->HICUMqjep_Vrth  * ckt->CKTomega;
            //Qjcx_i
            Xqjcx0_t_i_Vbci   = *(ckt->CKTstate0 + here->HICUMcqcx0_t_i)  * ckt->CKTomega;
            Xqjcx0_t_i_Vrth   = here->HICUMqjcx0_i_Vrth  * ckt->CKTomega;
            //Qjcx_ii
            Xqjcx0_t_ii_Vbpci = *(ckt->CKTstate0 + here->HICUMcqcx0_t_ii) * ckt->CKTomega;
            Xqjcx0_t_ii_Vrth  = here->HICUMqjcx0_ii_Vrth * ckt->CKTomega;
            //Qdsu
            XQdsu_Vbpci       = *(ckt->CKTstate0 + here->HICUMcqdsu)      * ckt->CKTomega;
            XQdsu_Vsici       = here->HICUMqdsu_Vsici * ckt->CKTomega;
            XQdsu_Vrth        = here->HICUMqdsu_Vrth  * ckt->CKTomega;
            //Qjs
            XQjs_Vsici        = *(ckt->CKTstate0 + here->HICUMcqjs)       * ckt->CKTomega;
            XQjs_Vrth         = here->HICUMqjs_Vrth   * ckt->CKTomega;
            //Qscp
            XQscp_Vsc         = *(ckt->CKTstate0 + here->HICUMcqscp)      * ckt->CKTomega;
            XQscp_Vrth        = here->HICUMqscp_Vrth  * ckt->CKTomega;
            //Qbepar1
            XQbepar1_Vbe      = *(ckt->CKTstate0 + here->HICUMcqbepar1)   * ckt->CKTomega;
            //Qbepar2
            XQbepar2_Vbpe     = *(ckt->CKTstate0 + here->HICUMcqbepar2)   * ckt->CKTomega;
            //Qbcpar1
            XQbcpar1_Vbci     = *(ckt->CKTstate0 + here->HICUMcqbcpar1)   * ckt->CKTomega;
            //Qbcpar2
            XQbcpar2_Vbpci    = *(ckt->CKTstate0 + here->HICUMcqbcpar2)   * ckt->CKTomega;
            //Qsu
            XQsu_Vsis         = *(ckt->CKTstate0 + here->HICUMcqsu)       * ckt->CKTomega;
            //Qcth
            XQcth_Vrth        = *(ckt->CKTstate0 + here->HICUMcqcth)      * ckt->CKTomega;
            //Qxf
            XQxf_Vxf          = *(ckt->CKTstate0 + here->HICUMcqxf)       * ckt->CKTomega;
            XQxf1_Vxf1        = *(ckt->CKTstate0 + here->HICUMcqxf1)      * ckt->CKTomega;
            XQxf2_Vxf2        = *(ckt->CKTstate0 + here->HICUMcqxf2)      * ckt->CKTomega;

            //Qrbi f_bp=+ f_bi=-
            if (here->HICUMrbi>0.0) {
                mat.add_imag(here->HICUMbaseBPBaseBPPtr, XQrbi_Vbpbi);
                mat.add_imag(here->HICUMbaseBIBaseBIPtr, XQrbi_Vbpbi);
                mat.add_imag(here->HICUMbaseBPBaseBIPtr, -XQrbi_Vbpbi);
                mat.add_imag(here->HICUMbaseBIBaseBPPtr, -XQrbi_Vbpbi);
                mat.add_imag(here->HICUMbaseBPBaseBIPtr, XQrbi_Vbiei);
                mat.add_imag(here->HICUMbaseBIEmitEIPtr, XQrbi_Vbiei);
                mat.add_imag(here->HICUMbaseBPEmitEIPtr, -XQrbi_Vbiei);
                mat.add_imag(here->HICUMbaseBIBaseBIPtr, -XQrbi_Vbiei);
                mat.add_imag(here->HICUMbaseBPBaseBIPtr, XQrbi_Vbici);
                mat.add_imag(here->HICUMbaseBICollCIPtr, XQrbi_Vbici);
                mat.add_imag(here->HICUMbaseBPCollCIPtr, -XQrbi_Vbici);
                mat.add_imag(here->HICUMbaseBIBaseBIPtr, -XQrbi_Vbici);
            }
            //Qjei
            mat.add_imag(here->HICUMbaseBIBaseBIPtr, XQjei_Vbiei);
            mat.add_imag(here->HICUMemitEIEmitEIPtr, XQjei_Vbiei);
            mat.add_imag(here->HICUMbaseBIEmitEIPtr, -XQjei_Vbiei);
            mat.add_imag(here->HICUMemitEIBaseBIPtr, -XQjei_Vbiei);
            //Qf  f_Bi=+ f_Ei =-
            mat.add_imag(here->HICUMbaseBIBaseBIPtr, XQf_Vbiei);
            mat.add_imag(here->HICUMemitEIEmitEIPtr, XQf_Vbiei);
            mat.add_imag(here->HICUMbaseBIEmitEIPtr, -XQf_Vbiei);
            mat.add_imag(here->HICUMemitEIBaseBIPtr, -XQf_Vbiei);
            mat.add_imag(here->HICUMbaseBIBaseBIPtr, XQf_Vbici);
            mat.add_imag(here->HICUMemitEICollCIPtr, XQf_Vbici);
            mat.add_imag(here->HICUMbaseBICollCIPtr, -XQf_Vbici);
            mat.add_imag(here->HICUMemitEIBaseBIPtr, -XQf_Vbici);
            if (model->HICUMnqs) {
                mat.add_imag(here->HICUMbaseBIXfPtr, model->HICUMtype*XQf_Vxf);
                mat.add_imag(here->HICUMemitEIXfPtr, -model->HICUMtype*XQf_Vxf);
            }
            //Qjci
            mat.add_imag(here->HICUMbaseBIBaseBIPtr, XQjci_Vbici);
            mat.add_imag(here->HICUMcollCICollCIPtr, XQjci_Vbici);
            mat.add_imag(here->HICUMcollCIBaseBIPtr, -XQjci_Vbici);
            mat.add_imag(here->HICUMbaseBICollCIPtr, -XQjci_Vbici);
            //Qr f_bi = + f_ci=-
            mat.add_imag(here->HICUMbaseBIBaseBIPtr, XQr_Vbici);
            mat.add_imag(here->HICUMcollCICollCIPtr, XQr_Vbici);
            mat.add_imag(here->HICUMcollCIBaseBIPtr, -XQr_Vbici);
            mat.add_imag(here->HICUMbaseBICollCIPtr, -XQr_Vbici);
            mat.add_imag(here->HICUMbaseBIBaseBIPtr, XQr_Vbiei);
            mat.add_imag(here->HICUMcollCIEmitEIPtr, XQr_Vbiei);
            mat.add_imag(here->HICUMcollCIBaseBIPtr, -XQr_Vbiei);
            mat.add_imag(here->HICUMbaseBIEmitEIPtr, -XQr_Vbiei);
            //Qjep
            mat.add_imag(here->HICUMbaseBPBaseBPPtr, XQjep_Vbpei);
            mat.add_imag(here->HICUMemitEIEmitEIPtr, XQjep_Vbpei);
            mat.add_imag(here->HICUMbaseBPEmitEIPtr, -XQjep_Vbpei);
            mat.add_imag(here->HICUMemitEIBaseBPPtr, -XQjep_Vbpei);
            //Qjcx_i
            mat.add_imag(here->HICUMbaseBasePtr, Xqjcx0_t_i_Vbci);
            mat.add_imag(here->HICUMcollCICollCIPtr, Xqjcx0_t_i_Vbci);
            mat.add_imag(here->HICUMbaseCollCIPtr, -Xqjcx0_t_i_Vbci);
            mat.add_imag(here->HICUMcollCIBasePtr, -Xqjcx0_t_i_Vbci);
            //Qjcx_ii
            mat.add_imag(here->HICUMbaseBPBaseBPPtr, Xqjcx0_t_ii_Vbpci);
            mat.add_imag(here->HICUMcollCICollCIPtr, Xqjcx0_t_ii_Vbpci);
            mat.add_imag(here->HICUMbaseBPCollCIPtr, -Xqjcx0_t_ii_Vbpci);
            mat.add_imag(here->HICUMcollCIBaseBPPtr, -Xqjcx0_t_ii_Vbpci);
            //Qdsu f_bp=+ f_ci=-
            mat.add_imag(here->HICUMbaseBPBaseBPPtr, XQdsu_Vbpci);
            mat.add_imag(here->HICUMcollCICollCIPtr, XQdsu_Vbpci);
            mat.add_imag(here->HICUMbaseBPCollCIPtr, -XQdsu_Vbpci);
            mat.add_imag(here->HICUMcollCIBaseBPPtr, -XQdsu_Vbpci);
            mat.add_imag(here->HICUMbaseBPSubsSIPtr, XQdsu_Vsici);
            mat.add_imag(here->HICUMcollCICollCIPtr, XQdsu_Vsici);
            mat.add_imag(here->HICUMbaseBPCollCIPtr, -XQdsu_Vsici);
            mat.add_imag(here->HICUMcollCISubsSIPtr, -XQdsu_Vsici);
            //Qjs
            mat.add_imag(here->HICUMsubsSISubsSIPtr, XQjs_Vsici);
            mat.add_imag(here->HICUMcollCICollCIPtr, XQjs_Vsici);
            mat.add_imag(here->HICUMsubsSICollCIPtr, -XQjs_Vsici);
            mat.add_imag(here->HICUMcollCISubsSIPtr, -XQjs_Vsici);
            //Qscp
            mat.add_imag(here->HICUMsubsSubsPtr, XQscp_Vsc);
            mat.add_imag(here->HICUMcollCollPtr, XQscp_Vsc);
            mat.add_imag(here->HICUMcollSubsPtr, -XQscp_Vsc);
            mat.add_imag(here->HICUMsubsCollPtr, -XQscp_Vsc);
            //Qbepar1
            mat.add_imag(here->HICUMbaseBasePtr, XQbepar1_Vbe);
            mat.add_imag(here->HICUMemitEmitPtr, XQbepar1_Vbe);
            mat.add_imag(here->HICUMbaseEmitPtr, -XQbepar1_Vbe);
            mat.add_imag(here->HICUMemitBasePtr, -XQbepar1_Vbe);
            //Qbepar2
            mat.add_imag(here->HICUMbaseBPBaseBPPtr, XQbepar2_Vbpe);
            mat.add_imag(here->HICUMemitEmitPtr, XQbepar2_Vbpe);
            mat.add_imag(here->HICUMemitBaseBPPtr, -XQbepar2_Vbpe);
            mat.add_imag(here->HICUMbaseBPEmitPtr, -XQbepar2_Vbpe);
            //Qbcpar1
            mat.add_imag(here->HICUMbaseBasePtr, XQbcpar1_Vbci);
            mat.add_imag(here->HICUMcollCICollCIPtr, XQbcpar1_Vbci);
            mat.add_imag(here->HICUMbaseCollCIPtr, -XQbcpar1_Vbci);
            mat.add_imag(here->HICUMcollCIBasePtr, -XQbcpar1_Vbci);
            //Qbcpar2
            mat.add_imag(here->HICUMbaseBPBaseBPPtr, XQbcpar2_Vbpci);
            mat.add_imag(here->HICUMcollCICollCIPtr, XQbcpar2_Vbpci);
            mat.add_imag(here->HICUMbaseBPCollCIPtr, -XQbcpar2_Vbpci);
            mat.add_imag(here->HICUMcollCIBaseBPPtr, -XQbcpar2_Vbpci);
            //Qsu
            mat.add_imag(here->HICUMsubsSubsPtr, XQsu_Vsis);
            mat.add_imag(here->HICUMsubsSISubsSIPtr, XQsu_Vsis);
            mat.add_imag(here->HICUMsubsSISubsPtr, -XQsu_Vsis);
            mat.add_imag(here->HICUMsubsSubsSIPtr, -XQsu_Vsis);
            if (model->HICUMnqs) {
                //Qxf1
                mat.add_imag(here->HICUMxf1Xf1Ptr, +XQxf1_Vxf1);
                //Qxf2
                mat.add_imag(here->HICUMxf2Xf2Ptr, +XQxf2_Vxf2);
                //Qxf
                mat.add_imag(here->HICUMxfXfPtr, +XQxf_Vxf);
            }

            // Stamps with SH
            if (model->HICUMselfheat) {
//              Stamp element: Ibiei  f_Bi = +   f_Ei = -
                mat.add(here->HICUMbaseBItempPtr, model->HICUMtype*Ibiei_Vrth);
                mat.add(here->HICUMemitEItempPtr, -model->HICUMtype*Ibiei_Vrth);
//              Stamp element: Ibpei  f_Bp = +   f_Ei = -
                // with respect to Potential Vrth
                mat.add(here->HICUMbaseBPtempPtr, model->HICUMtype*Ibpei_Vrth);
                mat.add(here->HICUMemitEItempPtr, -model->HICUMtype*Ibpei_Vrth);
//              Stamp element: Ibici  f_Bi = +   f_Ci = -
                mat.add(here->HICUMbaseBItempPtr, model->HICUMtype*Ibici_Vrth);
                mat.add(here->HICUMcollCItempPtr, -model->HICUMtype*Ibici_Vrth);
//              Stamp element: Iciei  f_Ci = +   f_Ei = -
                mat.add(here->HICUMcollCItempPtr, model->HICUMtype*Iciei_Vrth);
                mat.add(here->HICUMemitEItempPtr, -model->HICUMtype*Iciei_Vrth);
//              Stamp element: Ibpci  f_Bp = +   f_Ci = -
                mat.add(here->HICUMbaseBPtempPtr, model->HICUMtype*Ibpci_Vrth);
                mat.add(here->HICUMcollCItempPtr, -model->HICUMtype*Ibpci_Vrth);
//              Stamp element: Rcx  f_Ci = +   f_C = -
                mat.add(here->HICUMcollCItempPtr, model->HICUMtype*Icic_Vrth);
                mat.add(here->HICUMcollTempPtr, -model->HICUMtype*Icic_Vrth);
//              Stamp element: Rbx  f_B = +   f_Bp = -
                mat.add(here->HICUMbaseTempPtr, model->HICUMtype*Ibbp_Vrth);
                mat.add(here->HICUMbaseBPtempPtr, -model->HICUMtype*Ibbp_Vrth);
//              Stamp element: Re   f_Ei = +   f_E = -
                mat.add(here->HICUMemitEItempPtr, model->HICUMtype*Ieie_Vrth);
                mat.add(here->HICUMemitTempPtr, -model->HICUMtype*Ieie_Vrth);
//              Stamp element: Rbi    f_Bp = +   f_Bi = -
                mat.add(here->HICUMbaseBPtempPtr, model->HICUMtype*Ibpbi_Vrth);
                mat.add(here->HICUMbaseBItempPtr, -model->HICUMtype*Ibpbi_Vrth);
//              Stamp element: Isici   f_Si = +   f_Ci = -
                mat.add(here->HICUMsubsSItempPtr, model->HICUMtype*Isici_Vrth);
                mat.add(here->HICUMcollCItempPtr, -model->HICUMtype*Isici_Vrth);
//              Branch: bpsi, Stamp element: Its
                mat.add(here->HICUMbaseBPtempPtr, model->HICUMtype*Ibpsi_Vrth);
                mat.add(here->HICUMsubsSItempPtr, -model->HICUMtype*Ibpsi_Vrth);
                if (model->HICUMnqs) {
    //              Stamp element: Ixf    f_xf = +
                    mat.add(here->HICUMxfTempPtr, Ixf_Vrth);
    //              Stamp element: Ixf1    f_xf1 = +
                    mat.add(here->HICUMxf1TempPtr, Ixf1_Vrth);
    //              Stamp element: Ixf2    f_xf2 = +
                    mat.add(here->HICUMxf2TempPtr, Ixf2_Vrth);
                }

//              Stamp element: Rth   f_T = +
                mat.add(here->HICUMtempTempPtr, Irth_Vrth);

//              Stamp element:    Ith f_T = - Ith
                // with respect to Potential Vrth
                mat.add(here->HICUMtempTempPtr, -Ith_Vrth);
                // with respect to Potential Vbiei
                mat.add(here->HICUMtempBaseBIPtr, -model->HICUMtype*Ith_Vbiei);
                mat.add(here->HICUMtempEmitEIPtr, model->HICUMtype*Ith_Vbiei);
                // with respect to Potential Vbici
                mat.add(here->HICUMtempBaseBIPtr, -model->HICUMtype*Ith_Vbici);
                mat.add(here->HICUMtempCollCIPtr, model->HICUMtype*Ith_Vbici);
                // with respect to Potential Vciei
                mat.add(here->HICUMtempCollCIPtr, -model->HICUMtype*Ith_Vciei);
                mat.add(here->HICUMtempEmitEIPtr, model->HICUMtype*Ith_Vciei);
                // with respect to Potential Vbpei
                mat.add(here->HICUMtempBaseBPPtr, -model->HICUMtype*Ith_Vbpei);
                mat.add(here->HICUMtempEmitEIPtr, model->HICUMtype*Ith_Vbpei);
                // with respect to Potential Vbpci
                mat.add(here->HICUMtempBaseBPPtr, -model->HICUMtype*Ith_Vbpci);
                mat.add(here->HICUMtempCollCIPtr, model->HICUMtype*Ith_Vbpci);
                // with respect to Potential Vsici
                mat.add(here->HICUMtempSubsSIPtr, -model->HICUMtype*Ith_Vsici);
                mat.add(here->HICUMtempCollCIPtr, model->HICUMtype*Ith_Vsici);
                // with respect to Potential Vbpbi
                mat.add(here->HICUMtempBaseBPPtr, -model->HICUMtype*Ith_Vbpbi);
                mat.add(here->HICUMtempBaseBIPtr, model->HICUMtype*Ith_Vbpbi);
                // with respect to Potential Vcic
                mat.add(here->HICUMtempCollCIPtr, -model->HICUMtype*Ith_Vcic);
                mat.add(here->HICUMtempCollPtr, model->HICUMtype*Ith_Vcic);
                // with respect to Potential Vbbp
                mat.add(here->HICUMtempBasePtr, -model->HICUMtype*Ith_Vbbp);
                mat.add(here->HICUMtempBaseBPPtr, model->HICUMtype*Ith_Vbbp);
                // with respect to Potential Veie
                mat.add(here->HICUMtempEmitEIPtr, -model->HICUMtype*Ith_Veie);
                mat.add(here->HICUMtempEmitPtr, model->HICUMtype*Ith_Veie);

                //the charges
                // neospice: hicum2acld.c swaps the signs of these two stamps.
                // CRBI carries its current from BP to BI, as in the load.
                mat.add_imag(here->HICUMbaseBItempPtr, -model->HICUMtype*XQrbi_Vrth);
                mat.add_imag(here->HICUMbaseBPtempPtr, model->HICUMtype*XQrbi_Vrth);
                mat.add_imag(here->HICUMbaseBItempPtr, model->HICUMtype*XQjei_Vrth);
                mat.add_imag(here->HICUMemitEItempPtr, -model->HICUMtype*XQjei_Vrth);
                mat.add_imag(here->HICUMbaseBItempPtr, model->HICUMtype*XQf_Vrth);
                mat.add_imag(here->HICUMemitEItempPtr, -model->HICUMtype*XQf_Vrth);
                mat.add_imag(here->HICUMbaseBItempPtr, model->HICUMtype*XQr_Vrth);
                mat.add_imag(here->HICUMcollCItempPtr, -model->HICUMtype*XQr_Vrth);
                mat.add_imag(here->HICUMbaseBItempPtr, model->HICUMtype*XQjci_Vrth);
                mat.add_imag(here->HICUMcollCItempPtr, -model->HICUMtype*XQjci_Vrth);
                mat.add_imag(here->HICUMbaseBPtempPtr, model->HICUMtype*XQjep_Vrth);
                mat.add_imag(here->HICUMemitEItempPtr, -model->HICUMtype*XQjep_Vrth);
                mat.add_imag(here->HICUMbaseTempPtr, model->HICUMtype*Xqjcx0_t_i_Vrth);
                mat.add_imag(here->HICUMcollCItempPtr, -model->HICUMtype*Xqjcx0_t_i_Vrth);
                mat.add_imag(here->HICUMbaseBPtempPtr, model->HICUMtype*Xqjcx0_t_ii_Vrth);
                mat.add_imag(here->HICUMcollCItempPtr, -model->HICUMtype*Xqjcx0_t_ii_Vrth);
                mat.add_imag(here->HICUMbaseBPtempPtr, model->HICUMtype*XQdsu_Vrth);
                mat.add_imag(here->HICUMcollCItempPtr, -model->HICUMtype*XQdsu_Vrth);
                mat.add_imag(here->HICUMsubsSItempPtr, model->HICUMtype*XQjs_Vrth);
                mat.add_imag(here->HICUMcollCItempPtr, -model->HICUMtype*XQjs_Vrth);
                mat.add_imag(here->HICUMsubsTempPtr, model->HICUMtype*XQscp_Vrth);
                mat.add_imag(here->HICUMcollTempPtr, -model->HICUMtype*XQscp_Vrth);
                mat.add_imag(here->HICUMtempTempPtr, +XQcth_Vrth);

            }

        }
    }
    return 0;
}

} // namespace neospice::hicum2
