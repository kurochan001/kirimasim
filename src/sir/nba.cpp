// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/nba.h"

#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <type_traits>
#include <variant>

namespace kirimasim::sir {
namespace {
Type unsignedValue(Type t) {
    if (t.kind == TypeKind::S2) t.kind = TypeKind::U2;
    if (t.kind == TypeKind::S4) t.kind = TypeKind::U4;
    return t;
}
bool fitsValue(Type target, Type value) {
    return value.kind != TypeKind::Void && unsignedValue(target) == unsignedValue(value);
}
Type rangeType(const Design& d, SlotRange r) {
    if (!validSlotRange(d, r)) return voidType();
    auto type = d.slot(r.slot).type;
    if (r.width != 0) {
        type = unsignedValue(type);
        type.width = r.width;
    }
    return type;
}
}  // namespace

std::vector<SlotRange> nbaWrites(const NbaLayout& layout) {
    std::vector<SlotRange> result;
    for (const auto& target : layout.targets) {
        if (target.valueless_by_exception()) continue;  // Reported by verifyNbaLayouts.
        std::visit(
            [&](const auto& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, NbaSlotTarget>)
                    result.push_back(value.part);
                else if constexpr (std::is_same_v<T, NbaElementTarget>)
                    result.push_back({value.slot});
                else if constexpr (std::is_same_v<T, NbaBitsTarget>)
                    result.push_back(value.parent);
                else if constexpr (std::is_same_v<T, NbaStringCharTarget>)
                    if (value.slot != kNone) result.push_back({value.slot});
            },
            target);
    }
    return result;
}

std::vector<VerifyError> verifyNbaLayouts(const Design& d) {
    std::vector<VerifyError> errors;
    for (std::size_t index = 0; index < d.nbaLayouts.size(); ++index) {
        const auto& layout = d.nbaLayouts[index];
        const auto bad = [&](const std::string& message) {
            errors.push_back({"nba layout !n" + std::to_string(index), message, {}});
        };
        const auto type = [&](NbaValueId value) {
            if (value.index() >= layout.values.size()) {
                bad("captured value ordinal out of range");
                return voidType();
            }
            return layout.values[value.index()];
        };
        const auto callback = [&](SubroutineId id, bool guard,
                                  std::span<const NbaValueId> indices) {
            if (id.index() >= d.subroutines.size()) {
                bad("callback subroutine out of range");
                return;
            }
            const auto& sub = d.subroutine(id);
            if (sub.kind != SubroutineKind::Function || !sub.automatic || sub.mayWait ||
                sub.frameOf.kind != Owner::Kind::None || sub.activation.inheritCaptures ||
                !sub.activation.extents.empty())
                bad("callback needs an automatic nonwaiting function without an enclosing "
                    "activation");
            if (sub.params.size() != indices.size())
                bad("callback argument count differs from captured indices");
            else {
                std::set<FrameVarId> inputs;
                for (std::size_t i = 0; i < indices.size(); ++i) {
                    const auto& param = sub.params[i];
                    if (param.dir != Direction::Input || !isIntegral(param.type) ||
                        param.type != type(indices[i]) ||
                        param.frameVar.index() >= sub.frame.size() || param.slot != kNone ||
                        !inputs.insert(param.frameVar).second ||
                        sub.frame[param.frameVar.index()].type != param.type ||
                        !sub.frame[param.frameVar.index()].dims.empty() ||
                        sub.frame[param.frameVar.index()].home != FrameHome::Ordinary)
                        bad("watch index needs a matching integral input");
                }
            }
            for (const auto& var : sub.frame)
                if (var.home == FrameHome::Capture || var.captureSource != kNone)
                    bad("callback cannot borrow enclosing frame rows");
            const bool whole = !guard && (sub.returnType.kind == TypeKind::String ||
                                          sub.returnType.kind == TypeKind::VirtualInterface);
            if (!whole && (!isIntegral(sub.returnType) || sub.returnType.width == 0 ||
                           (guard && sub.returnType.width != 1)))
                bad(guard ? "iff callback must return one integral bit"
                          : "watch callback must return an integral value, a string or a virtual "
                            "interface");
        };
        if (layout.events.empty()) bad("needs at least one event item");
        for (const auto& item : layout.events) {
            if (item.valueless_by_exception()) {
                bad("invalid event variant");
                continue;
            }
            std::visit(
                [&](const auto& event) {
                    using T = std::decay_t<decltype(event)>;
                    if constexpr (std::is_same_v<T, NbaSlotEvent>) {
                        // The other singular values have a change and no edge (9.4.2).
                        const auto watched = validSlotRange(d, event.part)
                                                 ? rangeType(d, event.part)
                                                 : Type{TypeKind::Void, 0};
                        const bool whole =
                            watched.kind == TypeKind::Real || watched.kind == TypeKind::ShortReal ||
                            watched.kind == TypeKind::String || watched.kind == TypeKind::Chandle ||
                            watched.kind == TypeKind::VirtualInterface || isClass(watched);
                        if (!isIntegral(watched) && !(whole && event.edge == Edge::Any))
                            bad("signal item needs a slot range of a singular value");
                    } else if constexpr (std::is_same_v<T, NbaNamedEvent>) {
                        if (type(event.value) != Type{TypeKind::Event, 0})
                            bad("named event needs a captured event value");
                    } else {
                        callback(event.watch, false, event.indices);
                    }
                    if constexpr (!std::is_same_v<T, NbaNamedEvent>)
                        if (static_cast<unsigned>(event.edge) > static_cast<unsigned>(Edge::Both))
                            bad("invalid edge");
                    if (event.guard != kNone) callback(event.guard, true, {});
                },
                item);
        }
        for (const auto& item : layout.targets) {
            if (item.valueless_by_exception()) {
                bad("invalid target variant");
                continue;
            }
            std::visit(
                [&](const auto& target) {
                    using T = std::decay_t<decltype(target)>;
                    const auto value = type(target.value);
                    SlotId slot = kNone;
                    if constexpr (std::is_same_v<T, NbaTriggerTarget>) {
                        if (value.kind != TypeKind::Event) bad("trigger needs a captured event");
                    } else if constexpr (std::is_same_v<T, NbaSlotTarget>) {
                        slot = target.part.slot;
                        if (!validSlotRange(d, target.part) || target.part.numElems > 1 ||
                            (slot.index() < d.slots.size() && !d.slot(slot).dims.empty() &&
                             target.part.numElems != 1) ||
                            !fitsValue(rangeType(d, target.part), value))
                            bad("fixed target needs one valid element and a fitting captured "
                                "value");
                    } else if constexpr (std::is_same_v<T, NbaElementTarget> ||
                                         std::is_same_v<T, NbaBitsTarget>) {
                        if constexpr (std::is_same_v<T, NbaElementTarget>)
                            slot = target.slot;
                        else
                            slot = target.parent.slot;
                        if (slot.index() >= d.slots.size()) {
                            bad("target slot out of range");
                            return;
                        }
                        const auto& shape = d.slot(slot);
                        if (target.indices.size() != shape.dims.size())
                            bad("target needs one index per dimension");
                        for (const auto operand : target.indices)
                            if (!isIntegral(type(operand))) bad("target index must be integral");
                        if constexpr (std::is_same_v<T, NbaElementTarget>) {
                            if (shape.dims.empty() || !fitsValue(shape.type, value))
                                bad("element target needs an array and a fitting captured value");
                        } else {
                            if (!validSlotRange(d, target.parent) || target.parent.firstElem != 0 ||
                                target.parent.numElems != 0 || !isIntegral(shape.type) ||
                                !isIntegral(value) || value.width == 0 ||
                                isFourState(shape.type) != isFourState(value) ||
                                !isIntegral(type(target.position)))
                                bad("bit target needs an integral parent, position and value");
                        }
                    } else if constexpr (std::is_same_v<T, NbaStringCharTarget>) {
                        if (!isIntegral(value) || value.width != 8 ||
                            !isIntegral(type(target.position)))
                            bad("string character target needs an integral index and an 8-bit "
                                "byte");
                        for (const auto operand : target.indices)
                            if (!isIntegral(type(operand))) bad("target index must be integral");
                        if (target.slot != kNone) {
                            slot = target.slot;
                            if (slot.index() >= d.slots.size()) {
                                bad("target slot out of range");
                                return;
                            }
                            const auto& shape = d.slot(slot);
                            if (shape.type.kind != TypeKind::String ||
                                target.indices.size() != shape.dims.size() ||
                                target.reference != kNone || !target.dims.empty())
                                bad("string character target needs a string variable and one "
                                    "index per dimension");
                        } else if (type(target.reference).kind != TypeKind::Ref ||
                                   target.indices.size() != target.dims.size()) {
                            bad("string character target needs a captured ref and one index per "
                                "dimension");
                        }
                    } else {
                        const auto reference = type(target.reference);
                        if (target.indices.size() != target.dims.size())
                            bad("reference target needs one index per dimension");
                        for (const auto operand : target.indices)
                            if (!isIntegral(type(operand)))
                                bad("reference target index must be integral");
                        Slot shape;
                        shape.dims = target.dims;
                        if (elementCount(shape) == 0 || elementCount(shape) > UINT32_MAX ||
                            (!target.dims.empty() &&
                             (target.leaf != 0 || reference.detail != kNone)))
                            bad("invalid reference array shape");
                        if (reference.kind != TypeKind::Ref ||
                            target.target.kind == TypeKind::Ref ||
                            target.target.kind == TypeKind::Void)
                            bad("reference target needs a captured ref and a fitting leaf type");
                        if (reference.detail != kNone &&
                            (target.leaf != 0 || !isContainer(target.target) ||
                             target.target.detail != reference.detail))
                            bad("container reference target differs from its declared value type");
                        if ((reference.object != kNone || isClass(target.target)) &&
                            (target.leaf != 0 || !isClass(target.target) ||
                             reference != classRefType(target.target.object)))
                            bad("class reference target differs from its static view");
                        if constexpr (std::is_same_v<T, NbaRefBitsTarget>) {
                            if (!isIntegral(target.target) || !isIntegral(value) ||
                                value.width == 0 ||
                                isFourState(target.target) != isFourState(value) ||
                                !isIntegral(type(target.position)))
                                bad("reference bit target needs integral position and value");
                            if (target.windowWidth == 0
                                    ? target.windowLsb != 0
                                    : std::uint64_t{target.windowLsb} + target.windowWidth >
                                          target.target.width)
                                bad("invalid reference packed parent range");
                        }
                        if constexpr (std::is_same_v<T, NbaRefTarget>)
                            if (!fitsValue(target.target, value))
                                bad("reference value differs from its leaf type");
                    }
                    if (slot != kNone && slot.index() < d.slots.size() &&
                        d.slot(slot).kind != SlotKind::Var)
                        bad("NBA target must be a variable");
                },
                item);
        }
    }
    return errors;
}
}  // namespace kirimasim::sir
