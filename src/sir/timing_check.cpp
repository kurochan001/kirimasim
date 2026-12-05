// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The verifier of the timing-check rows (P6 M3, SIR_SPEC.md 5).
#include <cstdint>
#include <string>

#include "kirimasim/sir/module_path.h"

namespace kirimasim::sir {
std::string_view timingCheckName(TimingCheckKind kind) {
    switch (kind) {
        case TimingCheckKind::Setup: return "$setup";
        case TimingCheckKind::Hold: return "$hold";
        case TimingCheckKind::SetupHold: return "$setuphold";
        case TimingCheckKind::Removal: return "$removal";
        case TimingCheckKind::Recovery: return "$recovery";
        case TimingCheckKind::RecRem: return "$recrem";
        case TimingCheckKind::Skew: return "$skew";
        case TimingCheckKind::TimeSkew: return "$timeskew";
        case TimingCheckKind::FullSkew: return "$fullskew";
        case TimingCheckKind::Period: return "$period";
        case TimingCheckKind::Width: return "$width";
        case TimingCheckKind::NoChange: return "$nochange";
    }
    return "$?";
}

std::uint8_t reversedTimingEdges(std::uint8_t edges) {
    // 01 <-> 10, 0x <-> x0, 1x <-> x1.
    std::uint8_t out = 0;
    if (edges & kTimingEdge01) out |= kTimingEdge10;
    if (edges & kTimingEdge10) out |= kTimingEdge01;
    if (edges & kTimingEdge0x) out |= kTimingEdgeX0;
    if (edges & kTimingEdgeX0) out |= kTimingEdge0x;
    if (edges & kTimingEdge1x) out |= kTimingEdgeX1;
    if (edges & kTimingEdgeX1) out |= kTimingEdge1x;
    return out;
}

std::vector<VerifyError> verifyTimingChecks(const Design& d) {
    std::vector<VerifyError> errors;
    for (std::size_t i = 0; i < d.timingChecks.size(); ++i) {
        const auto& check = d.timingChecks[i];
        const auto bad = [&](const std::string& message) {
            errors.push_back({"timing check !c" + std::to_string(i), message, check.loc});
        };
        if (check.loc.line == 0 || check.loc.column == 0 || check.loc.file >= d.sources.size())
            bad("invalid source location");
        if (check.instance.index() >= d.instances.size() ||
            d.instance(check.instance).kind != InstanceKind::Module) {
            bad("timing check needs a module instance");
            continue;
        }
        if (check.kind > TimingCheckKind::NoChange) {
            bad("invalid timing-check kind");
            continue;
        }
        // A condition of 31.7 or 31.9.2: a path-condition evaluator of the
        // instance with the values of its least significant bit that enable.
        const auto condition = [&](SubroutineId id, std::uint8_t enable, std::string_view role) {
            if (id == kNone) {
                if (enable != 0) bad(std::string(role) + " enable values without a condition");
                return;
            }
            if (id.index() >= d.subroutines.size() ||
                d.subroutine(id).kind != SubroutineKind::PathCondition ||
                d.subroutine(id).instance != check.instance)
                bad("invalid or foreign " + std::string(role) + " condition");
            if (enable == 0 || enable > 15)
                bad(std::string(role) + " condition without enabling values");
        };
        const bool skew = check.kind == TimingCheckKind::Skew ||
                          check.kind == TimingCheckKind::TimeSkew ||
                          check.kind == TimingCheckKind::FullSkew;
        // With negative timing checks (P6 M4, 31.9.1), a terminal of a check
        // other than the skew checks may name the delayed signal of its
        // declaration: a private net of the instance as wide as the
        // declaration's storage. A terminal with a delay names one.
        const auto event = [&](const TimingCheckEvent& e, std::string_view role,
                               std::uint64_t delay) {
            const auto at = e.terminal;
            if (at.slot.index() >= d.slots.size()) {
                bad(std::string(role) + " terminal out of range");
                return;
            }
            const auto& slot = d.slot(at.slot);
            if (at.numElems != 1 || at.width == 0 || at.firstElem >= elementCount(slot) ||
                !isIntegral(slot.type) || at.lsb > slot.type.width ||
                at.width > slot.type.width - at.lsb || slot.viewOf != kNone)
                bad(std::string(role) +
                    " terminal needs a range of one element of physical storage");
            if (slot.kind == SlotKind::Var || slot.driverOf != kNone || slot.subroutine != kNone)
                bad(std::string(role) + " terminal must be a public net");
            // The local declaration: a net of the instance whose storage is
            // the terminal's, as for module paths.
            bool local = e.declaration.index() < d.slots.size();
            if (local) {
                const auto& declared = d.slot(e.declaration);
                local = declared.instance == check.instance && declared.kind != SlotKind::Var &&
                        declared.subroutine == kNone && declared.driverOf == kNone;
                auto root = e.declaration;
                std::size_t depth = 0;
                while (root.index() < d.slots.size() && d.slot(root).viewOf != kNone &&
                       depth++ < d.slots.size())
                    root = d.slot(root).viewOf;
                bool delayed = false;
                if (local && depth <= d.slots.size() && root != at.slot) {
                    delayed = !skew && slot.instance == check.instance &&
                              slot.kind == SlotKind::Wire && root.index() < d.slots.size() &&
                              slot.type == d.slot(root).type;
                    if (!delayed)
                        bad(std::string(role) + " terminal is neither its declaration's storage "
                                                "nor a delayed signal of it");
                }
                local = local && depth <= d.slots.size();
                if (local && delay != 0 && !delayed)
                    bad(std::string(role) + " delay without a delayed signal");
            }
            if (!local) bad(std::string(role) + " terminal needs a local net declaration");
            if (e.edges > 63) bad(std::string(role) + " edges outside the transitions of 31.5");
            condition(e.condition, e.enable, role);
            if (e.text.empty()) bad(std::string(role) + " event without its text");
        };
        event(check.reference, "reference", check.referenceDelay);
        condition(check.timestampCondition, check.timestampEnable, "timestamp");
        condition(check.timecheckCondition, check.timecheckEnable, "timecheck");
        if ((check.timestampCondition != kNone || check.timecheckCondition != kNone) &&
            check.kind != TimingCheckKind::SetupHold && check.kind != TimingCheckKind::RecRem)
            bad("timestamp or timecheck condition of a check other than $setuphold and $recrem");
        const bool single =
            check.kind == TimingCheckKind::Width || check.kind == TimingCheckKind::Period;
        if (single) {
            if (check.data.terminal.slot != kNone || check.data.condition != kNone)
                bad("single-signal timing check with a data event");
            if (check.reference.edges == 0) bad("timing check needs an edge (31.4.4, 31.4.5)");
            if (check.dataDelay != check.referenceDelay)
                bad("single-signal timing check whose two delays differ");
        } else {
            event(check.data, "data", check.dataDelay);
        }
        if (check.referenceDelay > static_cast<std::uint64_t>(INT64_MAX) ||
            check.dataDelay > static_cast<std::uint64_t>(INT64_MAX))
            bad("delay of a delayed signal past the largest time");
        if (check.kind == TimingCheckKind::Width &&
            (check.reference.edges & reversedTimingEdges(check.reference.edges)) != 0)
            bad("$width edge whose opposite edge overlaps it");
        if (check.kind == TimingCheckKind::NoChange && check.reference.edges != kTimingPosedge &&
            check.reference.edges != kTimingNegedge)
            bad("$nochange needs posedge or negedge (31.4.6)");
        const bool two =
            check.kind == TimingCheckKind::SetupHold || check.kind == TimingCheckKind::RecRem ||
            check.kind == TimingCheckKind::FullSkew || check.kind == TimingCheckKind::NoChange;
        if (check.kind == TimingCheckKind::NoChange) {
            if (check.limits[1] < 0) bad("negative $nochange end offset");
        } else if (check.limits[0] < 0 || check.limits[1] < 0) {
            bad("negative timing-check limit");
        }
        if (!two && check.limits[1] != 0) bad("second limit of a one-limit timing check");
        if (check.kind != TimingCheckKind::Width && check.threshold != 0)
            bad("threshold of a timing check other than $width");
        if ((check.eventBased || check.remainActive) && check.kind != TimingCheckKind::TimeSkew &&
            check.kind != TimingCheckKind::FullSkew)
            bad("flags of a timing check other than $timeskew and $fullskew");
        // P6 M7: with reflection on, the limits and terminals as written.
        if (check.written.has_value() != d.foreignReflection) {
            bad("timing-check limits as written with reflection, and only then");
        } else if (const auto& written = check.written) {
            const auto names = [&](const std::optional<WrittenTerminal>& t, SlotId id) {
                return t ? id != kNone && t->declaration == id &&
                               t->select != TerminalSelect::Expression &&
                               t->direction == TerminalDirection::None &&
                               writtenTerminalValid(d, *t, check.instance)
                         : id == kNone;
            };
            if (!names(written->reference, check.reference.declaration) ||
                !names(written->data, single ? SlotId{kNone} : check.data.declaration) ||
                !names(written->notifier, check.notifier.slot))
                bad("timing-check terminals as written disagree with its events");
            if (!two && written->limits[1] != 0)
                bad("second limit as written of a one-limit timing check");
        }
        if (check.notifier.slot != kNone) {
            const auto at = check.notifier;
            if (at.slot.index() >= d.slots.size()) {
                bad("notifier out of range");
                continue;
            }
            const auto& slot = d.slot(at.slot);
            if (slot.kind != SlotKind::Var || slot.instance != check.instance ||
                slot.subroutine != kNone || slot.viewOf != kNone || !isIntegral(slot.type) ||
                at.numElems != 1 || at.width != 1 || at.firstElem >= elementCount(slot) ||
                at.lsb >= slot.type.width)
                bad("notifier must be one bit of a static variable of the instance");
        }
    }
    return errors;
}
}  // namespace kirimasim::sir
