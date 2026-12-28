// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Structures, unions and packed arrays (VPI_SPEC.md, the section of that name;
// IEEE 1800-2023 37.16 to 37.18, 37.22, 37.26). The typespec of an object says
// what it is made of. Its parts are made here from the storage of the whole.
#include "vpi_internal.h"
#include <algorithm>
#include <array>
#include <cstdlib>

namespace kirimasim::kernel {
namespace {
struct DeclaredType {
    int typespec, variable, net;
};
constexpr std::array<DeclaredType, 20> declaredTypes{{
    {vpiLogicTypespec, vpiLogicVar, vpiLogicNet},
    {vpiBitTypespec, vpiBitVar, vpiBitNet},
    {vpiByteTypespec, vpiByteVar, vpiByteNet},
    {vpiShortIntTypespec, vpiShortIntVar, vpiShortIntNet},
    {vpiIntTypespec, vpiIntVar, vpiIntNet},
    {vpiLongIntTypespec, vpiLongIntVar, vpiLongIntNet},
    {vpiIntegerTypespec, vpiIntegerVar, vpiIntegerNet},
    {vpiTimeTypespec, vpiTimeVar, vpiTimeNet},
    {vpiRealTypespec, vpiRealVar, vpiRealNet},
    {vpiShortRealTypespec, vpiShortRealVar, vpiShortRealNet},
    {vpiEnumTypespec, vpiEnumVar, vpiEnumNet},
    {vpiStructTypespec, vpiStructVar, vpiStructNet},
    {vpiUnionTypespec, vpiUnionVar, vpiUnionNet},
    {vpiPackedArrayTypespec, vpiPackedArrayVar, vpiPackedArrayNet},
    {vpiArrayTypespec, vpiArrayVar, vpiArrayNet},
    {vpiStringTypespec, vpiStringVar, vpiUndefined},
    {vpiClassTypespec, vpiClassVar, vpiUndefined},
    {vpiEventTypespec, vpiNamedEvent, vpiUndefined},
    {vpiChandleTypespec, vpiChandleVar, vpiUndefined},
    {vpiInterfaceTypespec, vpiVirtualInterfaceVar, vpiUndefined},
}};
constexpr bool packedArray(int kind) noexcept {
    return kind == vpiPackedArrayVar || kind == vpiPackedArrayNet;
}
constexpr bool enumerated(int kind) noexcept { return kind == vpiEnumVar || kind == vpiEnumNet; }
std::optional<std::int64_t> numbered(const VpiModelObject& row, int property) {
    const auto found = std::ranges::find(row.numbers, property, &VpiModelNumber::property);
    return found == row.numbers.end() ? std::nullopt : std::optional(found->value);
}
}  // namespace

int vpiDeclaredType(int typespec, bool net) noexcept {
    const auto found = std::ranges::find(declaredTypes, typespec, &DeclaredType::typespec);
    if (found == declaredTypes.end()) return net ? vpiNet : vpiReg;
    return net ? found->net : found->variable;
}

void Vpi::structure(vpiHandle handle, std::vector<vpiHandle> members) {
    auto& host = implementation();
    auto& whole = host.get(handle)->info;
    VpiStructure made;
    made.dimensions = whole.dimensions.size();
    for (const auto& [left, right] : whole.dimensions)
        made.elements *= static_cast<std::uint64_t>(std::abs(left - right)) + 1;
    auto first = UINT32_MAX, last = 0U;
    for (const auto member : members) {
        if (!member) continue;
        auto& part = *host.get(member);
        part.parent = handle;
        const auto slot = firstSlot(part.info);
        first = std::min(first, slot);
        last = std::max(last, slot + (part.info.structure ? part.info.structure->slots : 1));
    }
    if (first < last) {
        // In a container it is the last member's, which changes last.
        if (!whole.managed) whole.binding.slot.slot = SlotId{first};
        made.slots = last - first;
    }
    made.members = std::move(members);
    whole.structure = std::move(made);
}

std::vector<std::uint32_t> Vpi::Impl::typeParts(std::uint32_t type, int kind) const {
    std::vector<std::uint32_t> parts;
    if (type >= model.size()) return parts;
    for (const auto& link : model[type].links)
        if (link.relation == 0)
            std::ranges::copy_if(link.rows, std::back_inserter(parts),
                                 [&](auto row) { return model[row].type == kind; });
    return parts;
}

std::uint32_t Vpi::Impl::typeOf(vpiHandle handle) {
    const auto type = modelRelation(handle, vpiTypespec);
    const auto* object = type && *type ? get(*type) : nullptr;
    return object ? object->row : UINT32_MAX;
}

std::uint32_t Vpi::Impl::elementOf(vpiHandle handle) {
    const auto type = typeOf(handle);
    return type < model.size() ? linked(model[type], vpiElemTypespec) : UINT32_MAX;
}

bool Vpi::Impl::signedElement(std::uint32_t array) const {
    const auto isSigned = [&](std::uint32_t type) {
        return type < model.size() && numbered(model[type], vpiSigned).value_or(0) != 0;
    };
    return array < model.size() && !isSigned(array) &&
           isSigned(linked(model[array], vpiElemTypespec));
}

std::uint32_t Vpi::Impl::typespecMember(const Object& object) {
    if (object.member != UINT32_MAX || object.kind != Kind::Object || !object.parent)
        return object.member;
    const auto* whole = get(object.parent);
    if (!whole || !whole->info.structure) return UINT32_MAX;
    const auto& members = whole->info.structure->members;
    const auto position = static_cast<std::size_t>(
        std::ranges::find_if(members,
                             [&](const auto member) { return member && get(member) == &object; }) -
        members.begin());
    const auto fields = typeParts(typeOf(object.parent), vpiTypespecMember);
    return position < fields.size() ? fields[position] : UINT32_MAX;
}

bool Vpi::Impl::fourState(std::uint32_t type) const {
    if (type >= model.size()) return true;
    const auto& spec = model[type];
    switch (spec.type) {
        case vpiLogicTypespec:
        case vpiIntegerTypespec:
        case vpiTimeTypespec: return true;
        case vpiEnumTypespec: return fourState(linked(spec, vpiBaseTypespec));
        case vpiPackedArrayTypespec: return fourState(linked(spec, vpiElemTypespec));
        case vpiStructTypespec:
        case vpiUnionTypespec:
            return std::ranges::any_of(typeParts(type, vpiTypespecMember), [&](auto member) {
                return fourState(linked(model[member], vpiTypespec));
            });
        default: return false;
    }
}

/// The type of the elements below every unpacked dimension.
std::uint32_t Vpi::Impl::innermost(std::uint32_t type) const {
    while (type < model.size() && model[type].type == vpiArrayTypespec)
        type = linked(model[type], vpiElemTypespec);
    return type;
}

/// Whether a type is a structure or a union that is not packed.
bool Vpi::Impl::separate(std::uint32_t type) const {
    if (type >= model.size()) return false;
    const auto& spec = model[type];
    return (spec.type == vpiStructTypespec || spec.type == vpiUnionTypespec) &&
           numbered(spec, vpiPacked) == 0;
}

std::pair<std::int64_t, std::int64_t> Vpi::Impl::bounds(std::uint32_t range) const {
    const auto bound = [&](int side) {
        const auto constant = linked(model[range], side);
        return constant < model.size() && model[constant].value
                   ? static_cast<std::int32_t>(model[constant].value->words.front().a)
                   : 0;
    };
    return {bound(vpiLeftRange), bound(vpiRightRange)};
}

void Vpi::Impl::shape(VpiObjectInfo& info, std::uint32_t type) {
    if (type >= model.size()) return;
    const auto& spec = model[type];
    if (spec.type == vpiEnumTypespec) {
        // 37.17, detail 20: scalar or vector as its base type is.
        shape(info, linked(spec, vpiBaseTypespec));
        info.kind = vpiDeclaredType(spec.type, info.binding.net);
        return;
    }
    info.kind = vpiDeclaredType(spec.type, info.binding.net);
    info.packedRanges.clear();
    info.left = static_cast<std::int64_t>(info.type.width) - 1;
    info.right = 0;
    auto width = info.type.width;
    for (const auto row : typeParts(type, vpiRange)) {
        info.packedRanges.push_back(bounds(row));
        const auto& [left, right] = info.packedRanges.back();
        width /= static_cast<std::uint32_t>(std::abs(left - right)) + 1;
    }
    info.scalar =
        info.packedRanges.empty() && (spec.type == vpiLogicTypespec || spec.type == vpiBitTypespec);
    if (info.packedRanges.empty()) return;
    // The bits of an element that is itself made of parts.
    if (width > 1) info.packedRanges.emplace_back(width - 1, 0);
    info.left = info.packedRanges.front().first;
    info.right = info.packedRanges.front().second;
}

vpiHandle Vpi::Impl::lasting(vpiHandle handle) {
    const auto* source = get(handle);
    if (!source || source->kind != Kind::Argument) return handle;
    Object snapshot;
    snapshot.kind = Kind::Bound;
    snapshot.named = false;
    snapshot.info = info(handle);
    if (const auto* row = modelOf(*source))
        snapshot.row = static_cast<std::uint32_t>(row - model.data());
    return add(std::move(snapshot));
}

vpiHandle Vpi::Impl::packedMember(vpiHandle whole, std::uint32_t field) {
    const auto& row = model[field];
    const auto offset = numbered(row, vpiOffset), size = numbered(row, vpiSize);
    if (!offset || !size || *size == 0) return nullptr;
    const auto* source = get(whole);
    const bool named = source->named;
    auto part = info(whole);
    if (!part.binding.isSlot && !part.binding.read && part.steps.empty() &&
        !part.interconnect.is()) {
        fail("VPI member of a structure without a value");
        return nullptr;
    }
    const auto parent = lasting(whole);
    part.parentName = part.name;
    part.name += "." + row.name;
    if (named)
        if (const auto found = firstNamed.find(part.name); found != firstNamed.end())
            return reinterpret_cast<vpiHandle>(objects[found->second].get());
    part.leafName = row.name;
    part.binding.slot.lsb += static_cast<std::uint32_t>(*offset);
    part.interconnect.lsb += static_cast<std::uint32_t>(*offset);
    part.type.width = part.binding.slot.width = static_cast<std::uint32_t>(*size);
    part.type.signedValue = numbered(row, vpiSigned).value_or(0) != 0;
    part.indexed = part.packedSelection = part.entry = part.selected = false;
    auto type = linked(row, vpiTypespec);
    if (type < model.size() && model[type].type == vpiArrayTypespec)
        for (const auto range : typeParts(type, vpiRange)) {
            const auto [left, right] = part.dimensions.emplace_back(bounds(range));
            part.type.width /= static_cast<std::uint32_t>(std::abs(left - right)) + 1;
        }
    type = innermost(type);
    part.overlaid = false;
    part.binding.slot.width = part.type.width;
    part.type.four = fourState(type);
    part.type.real = type < model.size() && (model[type].type == vpiRealTypespec ||
                                             model[type].type == vpiShortRealTypespec);
    shape(part, type);
    if (!part.dimensions.empty()) {
        part.elementKind = std::exchange(part.kind, part.binding.net ? vpiNetArray : vpiArrayVar);
        part.overlaid = true;
    }
    if (part.interconnect.is()) {
        part.kind = part.elementKind = vpiInterconnectNet;
        connectStorage(part);
    }
    Object made;
    made.kind = Kind::Bound;
    made.parent = parent;
    made.member = field;
    made.named = named && part.binding.isSlot;
    made.info = std::move(part);
    if (made.named)
        if (const auto known = modelNames.find(made.info.name); known != modelNames.end())
            made.row = known->second;
    const auto row_ = made.row;
    const auto handle = add(std::move(made));
    if (row_ != UINT32_MAX && !modelHandles[row_]) modelHandles[row_] = handle;
    return handle;
}

vpiHandle Vpi::Impl::partOf(vpiHandle whole, std::int64_t left, std::int64_t right) {
    if (!get(whole)) return nullptr;
    auto part = info(whole);
    const auto [low, high] = std::minmax(part.left, part.right);
    const auto elements = static_cast<std::uint64_t>(high - low) + 1;
    if (!part.dimensions.empty() || container(part) || part.scalar || part.overlaid ||
        part.type.real || part.interconnect.is() || part.type.width == 0 ||
        part.type.width % elements != 0 ||
        (!part.binding.isSlot && !part.binding.read && part.steps.empty()))
        return nullptr;
    // 11.5.1: within the bounds, and in their order.
    if (std::min(left, right) < low || std::max(left, right) > high ||
        (left != right && (left > right) != (part.left > part.right)))
        return nullptr;
    const auto width = static_cast<std::uint32_t>(part.type.width / elements);
    const auto count = static_cast<std::uint32_t>(std::abs(left - right)) + 1;
    part.binding.slot.lsb += width * static_cast<std::uint32_t>(std::abs(right - part.right));
    part.binding.slot.width = part.type.width = width * count;
    part.type.signedValue = false;
    part.packedRanges.clear();
    part.left = static_cast<std::int64_t>(part.type.width) - 1;
    part.right = 0;
    part.kind = part.binding.net ? vpiNet : vpiReg;
    part.packedSelection = true;
    part.indexed = part.entry = part.selected = false;
    part.parentName = part.name;
    const auto select = "[" + std::to_string(left) + ":" + std::to_string(right) + "]";
    part.name += select;
    part.leafName += select;
    Object made;
    made.kind = Kind::Bound;
    made.parent = lasting(whole);
    made.named = false;
    made.info = std::move(part);
    return add(std::move(made));
}

vpiHandle Vpi::Impl::storedMember(vpiHandle whole, std::size_t position, std::uint32_t field) {
    const auto* source = get(whole);
    if (!source || !source->info.structure) return nullptr;
    const auto& structure = *source->info.structure;
    const auto declared =
        position < structure.members.size() ? structure.members[position] : nullptr;
    // The member of a variable is a declared object, that of an element is
    // the same part of it.
    if (!declared || source->kind == Kind::Object) return declared;
    auto part = get(declared)->info;
    part.dimensions.erase(part.dimensions.begin(),
                          part.dimensions.begin() +
                              static_cast<std::ptrdiff_t>(structure.dimensions));
    std::uint64_t stride = 1;
    for (const auto& [left, right] : part.dimensions)
        stride *= static_cast<std::uint64_t>(std::abs(left - right)) + 1;
    part.binding.slot.elem = static_cast<std::uint32_t>(source->info.binding.slot.elem * stride);
    if (part.dimensions.empty()) part.kind = elementType(part);
    // The member of an element of a container is that element of its own
    // container.
    for (const auto& step : source->info.steps)
        descend(part, step, linked(model[field], vpiTypespec));
    part.parentName = source->info.name;
    part.name = part.parentName + "." + part.leafName;
    Object made;
    made.kind = Kind::Bound;
    made.named = false;
    made.parent = whole;
    made.member = field;
    made.info = std::move(part);
    return add(std::move(made));
}

int Vpi::Impl::typedKind(vpiHandle whole) {
    const auto kind = info(whole).kind;
    if (kind != vpiInterconnectNet) return kind;
    // 37.24, detail 1: as the net that it is connected to.
    const auto type = typeOf(whole);
    return type < model.size() ? vpiDeclaredType(model[type].type, true) : kind;
}

std::optional<std::vector<vpiHandle>> Vpi::Impl::members(vpiHandle whole, std::string_view only) {
    const auto* object = get(whole);
    if (!object || object->kind == Kind::Model || !info(whole).dimensions.empty() ||
        !structured(typedKind(whole)))
        return std::nullopt;
    const bool stored = object->info.structure.has_value();
    std::vector<vpiHandle> found;
    const auto fields = typeParts(typeOf(whole), vpiTypespecMember);
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (!only.empty() && model[fields[i]].name != only) continue;
        const auto member =
            stored ? storedMember(whole, i, fields[i]) : packedMember(whole, fields[i]);
        if (errorPending) return found;
        if (member) found.push_back(member);
    }
    return found;
}

std::optional<std::vector<vpiHandle>> Vpi::Impl::elements(vpiHandle whole) {
    const auto at = info(whole);
    if (at.interconnect.is()) return interconnectElements(whole);
    if (!at.dimensions.empty() || !packedArray(at.kind)) return std::nullopt;
    std::vector<vpiHandle> found;
    for (auto i = at.left;; i += at.left <= at.right ? 1 : -1) {
        const auto element = vpi_handle_by_index(whole, static_cast<PLI_INT32>(i));
        if (!element) return found;
        found.push_back(element);
        if (i == at.right) return found;
    }
}

std::vector<vpiHandle> Vpi::Impl::ranges(vpiHandle whole) {
    const auto at = info(whole);
    // 37.16, detail 1, and 37.17, detail 4: a structure has no range, and the
    // bits of an element that is a structure or an enumeration are none.
    const auto kind = typedKind(whole);
    if (at.dimensions.empty() && structured(kind)) return {};
    auto bounds = at.dimensions;
    std::vector<std::uint32_t> declared;
    const bool container = at.managed && elementType(at) == vpiArrayVar;
    if (container || (bounds.empty() && packedArray(kind)))
        declared = typeParts(typeOf(whole), vpiRange);
    if (container) {
        // 37.22: only the first dimension of a container has bounds, while
        // it has elements.
        const auto type = typeOf(whole);
        const auto sort = type < model.size() ? numbered(model[type], vpiArrayType) : std::nullopt;
        if (bounds.empty() && sort != vpiAssocArray)
            if (const auto size = containerSize(at); size && *size > 0)
                bounds.emplace_back(0, static_cast<std::int64_t>(*size) - 1);
    } else if (bounds.empty() && !at.scalar && !at.type.real && at.type.width > 0) {
        bounds = at.packedRanges;
        if (packedArray(kind) && declared.size() < bounds.size()) bounds.resize(declared.size());
        if (bounds.empty()) bounds.emplace_back(at.left, at.right);
    }
    std::vector<vpiHandle> found;
    for (const auto& [left, right] : bounds) {
        Object range;
        range.kind = Kind::Bound;
        range.named = false;
        range.parent = whole;
        range.info.kind = vpiRange;
        range.selector = static_cast<std::uint32_t>(found.size());
        range.info.left = left;
        range.info.right = right;
        range.info.scopeName = at.scopeName;
        found.push_back(add(std::move(range)));
    }
    if (container)
        for (auto i = found.size(); i < declared.size(); ++i)
            found.push_back(modelHandle(declared[i]));
    return found;
}

std::optional<PLI_INT32> Vpi::Impl::aggregateNumber(vpiHandle handle, PLI_INT32 property) {
    const auto* object = get(handle);
    if (!object || object->kind == Kind::Model) return std::nullopt;
    const auto at = info(handle);
    const bool whole = at.dimensions.empty();
    if (property == vpiPacked && at.kind == vpiInterconnectArray) return whole ? 1 : 0;
    const int kind = whole ? at.kind : elementType(at);
    if (!netType(kind) && !variableType(kind) && kind != vpiArrayVar) return std::nullopt;
    const bool element = whole && at.packedSelection;
    const auto ofType = [&]() -> std::optional<PLI_INT32> {
        const auto type = typeOf(handle);
        const auto number = type < model.size() ? numbered(model[type], property) : std::nullopt;
        return number ? std::optional(static_cast<PLI_INT32>(*number)) : std::nullopt;
    };
    switch (property) {
        // 37.16, detail 33; 37.17, detail 17; 37.18, detail 5.
        case vpiStructUnionMember: return typespecMember(*object) != UINT32_MAX ? 1 : 0;
        // 37.16, detail 2; 37.18, detail 4.
        case vpiPackedArrayMember:
            return element && (packedArray(kind) || structured(kind) || enumerated(kind)) ? 1 : 0;
        case vpiPacked:
            if (whole && (packedArray(kind) || (element && enumerated(kind)))) return 1;
            [[fallthrough]];
        case vpiTagged:
        case vpiSoft: return whole && structured(kind) ? ofType() : std::nullopt;
        case vpiArrayType: return !whole || kind == vpiArrayVar ? ofType() : std::nullopt;
        case vpiRandType: {
            const auto field = typespecMember(*object);
            return static_cast<PLI_INT32>(
                field < model.size() ? numbered(model[field], property).value_or(vpiNotRand)
                                     : vpiNotRand);
        }
        // 37.17, details 9 and 20.
        case vpiSize:
            return whole && ((at.structure && !at.managed) || at.overlaid)
                       ? std::optional(static_cast<PLI_INT32>(
                             typeParts(typeOf(handle), vpiTypespecMember).size()))
                       : std::nullopt;
        default: return std::nullopt;
    }
}
}  // namespace kirimasim::kernel
