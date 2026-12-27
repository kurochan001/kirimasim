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

unsigned timingCheckLimits(TimingCheckKind kind) {
    const bool two = kind == TimingCheckKind::SetupHold || kind == TimingCheckKind::RecRem ||
                     kind == TimingCheckKind::FullSkew || kind == TimingCheckKind::NoChange;
    return two ? 2 : 1;
}

bool delayedRow(const Design& d, std::uint32_t row, DelayedObject kind) {
    if (row == UINT32_MAX) return true;
    if (row >= d.objectModel.size()) return false;
    // vpiModPath and vpiTchk; vpiGate, vpiSwitch and vpiUdp.
    const auto type = d.objectModel[row].type;
    switch (kind) {
        case DelayedObject::Path: return type == 31;
        case DelayedObject::Check: return type == 61;
        case DelayedObject::Primitive: return type == 21 || type == 55 || type == 65;
    }
    return false;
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
    // P6 M6 step 2b: each delay line's slots belong to its instance; the
    // original is a net's or a variable's storage, the queue a variable and
    // the delayed signal a net of its type in four states, the delays a
    // two-state variable of 64 bits per bit and the mask one of a bit per bit.
    for (std::size_t i = 0; i < d.delayLines.size(); ++i) {
        const auto& line = d.delayLines[i];
        const auto bad = [&](const std::string& message) {
            errors.push_back({"delay line !l" + std::to_string(i), message, line.loc});
        };
        if (line.loc.line == 0 || line.loc.file >= d.sources.size()) bad("invalid source location");
        if (line.instance.index() >= d.instances.size()) {
            bad("delay line needs an instance");
            continue;
        }
        // The original is the storage of the terminal's signal, as a terminal
        // is: of another instance when a port shares its connection's net
        // (23.3.3), and of the instance itself when it is a variable; the
        // four slots the line adds are its instance's own.
        const auto ok = [&](SlotId s, bool net, bool own) {
            if (s.index() >= d.slots.size()) return false;
            const auto& slot = d.slot(s);
            return (!own || slot.instance == line.instance) && slot.viewOf == kNone &&
                   slot.driverOf == kNone && slot.subroutine == kNone && slot.dims.empty() &&
                   isIntegral(slot.type) && (slot.kind == SlotKind::Var) != net;
        };
        if ((!ok(line.original, true, false) && !ok(line.original, false, true)) ||
            !ok(line.queue, false, true) || !ok(line.delays, false, true) ||
            !ok(line.mask, false, true) || !ok(line.delayed, true, true)) {
            bad("delay line slots must be nets and variables of its instance");
            continue;
        }
        const auto& original = d.slot(line.original);
        const auto type = isFourState(original.type) ? original.type : u4(original.type.width);
        if ((!isFourState(original.type) && original.kind != SlotKind::Var) ||
            type.width > UINT32_MAX / 64 || d.slot(line.queue).type != type ||
            d.slot(line.delayed).type != type || d.slot(line.delays).type != u2(64 * type.width) ||
            d.slot(line.mask).type != u2(type.width))
            bad("delay line slots of other types than its original's");
    }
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
        // With negative timing checks (P6 M6 step 2b, 31.9.1), a terminal of
        // a check other than the skew checks may name the delay line of its
        // net, whose original is the terminal's storage.
        const auto event = [&](const TimingCheckEvent& e, std::string_view role,
                               std::uint32_t line) {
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
            if (slot.driverOf != kNone || slot.subroutine != kNone)
                bad(std::string(role) + " terminal must be a public net or a variable");
            // The local declaration: a net of the instance whose storage is
            // the terminal's, as for module paths, or the variable itself.
            bool local = e.declaration.index() < d.slots.size();
            if (local) {
                const auto& declared = d.slot(e.declaration);
                local = declared.instance == check.instance &&
                        (declared.kind == SlotKind::Var) == (slot.kind == SlotKind::Var) &&
                        declared.subroutine == kNone && declared.driverOf == kNone;
                auto root = e.declaration;
                std::size_t depth = 0;
                while (root.index() < d.slots.size() && d.slot(root).viewOf != kNone &&
                       depth++ < d.slots.size())
                    root = d.slot(root).viewOf;
                if (local && depth <= d.slots.size() && root != at.slot)
                    bad(std::string(role) + " terminal is not its declaration's storage");
                local = local && depth <= d.slots.size();
            }
            if (!local) bad(std::string(role) + " terminal needs a local declaration");
            if (line != UINT32_MAX && (skew || line >= d.delayLines.size() ||
                                       d.delayLines[line].instance != check.instance ||
                                       d.delayLines[line].original != at.slot || at.firstElem != 0))
                bad(std::string(role) + " delay line of another net, or of a skew check");
            if (e.edges > 63) bad(std::string(role) + " edges outside the transitions of 31.5");
            condition(e.condition, e.enable, role);
            if (e.text.empty()) bad(std::string(role) + " event without its text");
        };
        event(check.reference, "reference", check.referenceLine);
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
            if (check.dataLine != UINT32_MAX) bad("single-signal timing check with a data line");
        } else {
            event(check.data, "data", check.dataLine);
        }
        const bool combined =
            check.kind == TimingCheckKind::SetupHold || check.kind == TimingCheckKind::RecRem;
        const bool lined = check.referenceLine != UINT32_MAX || check.dataLine != UINT32_MAX;
        // The kernel solves O14 for a combined check on both lines, whose
        // limits keep their sign, and points its warnings at the limits.
        const bool solved =
            combined && check.referenceLine != UINT32_MAX && check.dataLine != UINT32_MAX;
        if (combined && lined && !solved) bad("$setuphold or $recrem on one delay line");
        const std::size_t limitCount = combined || check.kind == TimingCheckKind::FullSkew ||
                                               check.kind == TimingCheckKind::NoChange
                                           ? 2
                                           : 1;
        if (lined ? check.limitLocs.size() != limitCount : !check.limitLocs.empty())
            bad("limit positions of a check on delay lines, one per limit, and only then");
        if (check.kind == TimingCheckKind::Width &&
            (check.reference.edges & reversedTimingEdges(check.reference.edges)) != 0)
            bad("$width edge whose opposite edge overlaps it");
        if (check.kind == TimingCheckKind::NoChange && check.reference.edges != kTimingPosedge &&
            check.reference.edges != kTimingNegedge)
            bad("$nochange needs posedge or negedge (31.4.6)");
        const bool two = timingCheckLimits(check.kind) == 2;
        if (check.kind == TimingCheckKind::NoChange) {
            if (check.limits[1] < 0) bad("negative $nochange end offset");
        } else if (!solved && (check.limits[0] < 0 || check.limits[1] < 0)) {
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
            if (!delayedRow(d, written->object, DelayedObject::Check))
                bad("the object of a timing check is no timing check");
            // The limits of the member that the design runs with.
            const auto& choices = written->choices;
            if (!choices.empty() && choices.size() != timingCheckLimits(check.kind))
                bad("invalid number of min:typ:max limits");
            else
                for (std::size_t l = 0; l < choices.size(); ++l)
                    if (choices[l].of(d.delayMember) != written->limits.at(l))
                        bad("timing-check limits are not those that the design runs with");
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
