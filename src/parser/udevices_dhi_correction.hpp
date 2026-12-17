#pragma once

// Plain-gate `$d_hi` correction (see docs/evidence/mixed-signal/d_hi-defect.md).
//
// ngspice 47 copies a `$d_hi` input of a plain gate or gate array literally
// into the translated A card (udevices.c:2562-2567, 3982-3998, 4072-4085).
// The literal is an undriven event node, which reads 0u
// (xspice/idn/idndig.c:69-76), so `NAND(3) A B $D_HI` with A = B = 1 gives 1,
// while the same gate with its third input tied to A, and the AOI that
// repeats A.B.$D_HI, give 0. Its compound-gate path treats `$d_hi` as 1 by
// connecting it to a generated high helper (get_name_hilo, udevices.c:
// 3472-3490, and the helpers of replacement_udevice_cards, :828-849). This is
// a proven ngspice 47 defect (docs/evidence/mixed-signal/d_hi-defect.md), so
// neospice does not copy it: after translation it connects such an input to
// the same `hilo_drive___1` node, adding the helper definitions exactly as
// ngspice emits them when the subcircuit does not have them yet.
//
// Scope: the data inputs of the instances that gen_gate_instance translates
// (plain gates, gate arrays, and the tristate gates and arrays, whose inputs
// it copies the same way). A tristate enable, a delay-line input and every
// `$d_lo` stay as ngspice 47 writes them; a `$d_lo` input gives the correct
// Boolean result in every case tested, and a defect claim for it needs its
// own evidence.
//
// The translate-stage dump shows the uncorrected text; this pass changes the
// cards that go on to expansion.

#include "parser/tokenizer.hpp"
#include "parser/udevice_stage.hpp"
#include "parser/udevices/udevices.hpp"

#include <string>
#include <vector>

namespace neospice {

// True for the instance types whose translation copies `$d_hi` inputs
// literally (gen_gate_instance, udevices.c:2487-2820).
bool is_plain_gate_type(const std::string& type);

// Correct the body of one translated subcircuit: the cards between its
// .subckt and .ends lines. `instances` are the outcomes of its U instances.
// Helper cards that the pass adds take the line number, library flag and
// source file of `header`. Returns one record per corrected instance.
std::vector<DhiCorrection> correct_plain_gate_dhi(
    const std::string& subckt, std::vector<TokenizedLine>& body,
    const std::vector<udevices::InstanceOutcome>& instances, const TokenizedLine& header);

}  // namespace neospice
