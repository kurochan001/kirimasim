// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Interconnect nets and the nets that are simulated (VPI_SPEC.md, "Interconnect
// nets"; IEEE 1800-2023 6.6.8, 37.16, 37.24). An interconnect net has no type
// and no storage: it is a name of bits of other nets, element by element.
#include "vpi_internal.h"
#include <algorithm>
#include <cstdlib>
#include <set>

namespace kirimasim::kernel {
namespace {
using Bounds = std::pair<std::int64_t, std::int64_t>;
std::uint32_t extent(const Bounds& bounds) {
    return static_cast<std::uint32_t>(std::abs(bounds.first - bounds.second)) + 1;
}
std::uint32_t extent(const std::vector<Bounds>& all) {
    std::uint32_t count = 1;
    for (const auto& bounds : all)
        count *= extent(bounds);
    return count;
}
}  // namespace

vpiHandle Vpi::interconnect(VpiObjectInfo info, std::vector<VpiNetPlace> places) {
    auto& host = implementation();
    info.interconnect = {static_cast<std::uint32_t>(host.interconnects.size()), 0, 0};
    host.interconnects.push_back({std::move(places), nullptr});
    if (info.dimensions.empty() && info.packedRanges.empty())
        for (const auto& place : host.interconnects.back().places)
            info.type.width = std::max(info.type.width, place.lsb + place.bits.width);
    host.connectStorage(info);
    const auto handle = object(std::move(info));
    host.interconnects.back().declaration = handle;
    return handle;
}

/// Where the bits of one element are.
std::vector<VpiNetPlace> Vpi::Impl::placesOf(const VpiInterconnect& part) const {
    const auto range = std::ranges::equal_range(interconnects[part.net].places, part.element, {},
                                                &VpiNetPlace::element);
    return {range.begin(), range.end()};
}

std::uint32_t Vpi::Impl::connectedType(const VpiInterconnect& part) {
    const auto& net = interconnects[part.net];
    const auto* source = modelOf(*get(net.declaration));
    if (!source) return UINT32_MAX;
    // One row for each element that is connected, in order.
    std::set<std::uint32_t> before;
    bool connected = false;
    for (const auto& place : net.places) {
        if (place.element < part.element) before.insert(place.element);
        connected = connected || place.element == part.element;
    }
    if (!connected) return UINT32_MAX;
    std::vector<std::uint32_t> types;
    for (const auto& link : source->links)
        if (link.relation == vpiElemTypespec)
            types.insert(types.end(), link.rows.begin(), link.rows.end());
    if (types.empty()) return UINT32_MAX;
    return types[std::min(before.size(), types.size() - 1)];
}

void Vpi::Impl::connectStorage(VpiObjectInfo& info) const {
    const auto& part = info.interconnect;
    info.binding = {};
    info.binding.net = true;
    info.netType = 0;
    const auto take = [&](const VpiNetPlace& place, std::uint32_t width) {
        info.binding.isSlot = true;
        info.binding.slot = place.bits;
        info.binding.slot.lsb += part.lsb - place.lsb;
        info.binding.slot.width = width;
        info.binding.rootWidth = place.type.width;
        info.binding.netWritable = place.writable;
        info.binding.atomic = place.atomic;
        info.netType = place.netType;
        const auto own = info.type.width;
        info.type = place.type;
        info.type.width = own;
        info.type.signedValue = false;
    };
    if (info.dimensions.empty() || info.overlaid) {
        const auto width =
            info.type.width * (info.overlaid ? extent(info.dimensions) : std::uint32_t{1});
        for (const auto& place : placesOf(part))
            if (place.lsb <= part.lsb && part.lsb + width <= place.lsb + place.bits.width)
                return take(place, width);
        return;
    }
    // An array has storage of its own when its elements lie there one after
    // the other, each whole.
    const auto& places = interconnects[part.net].places;
    const auto first = std::ranges::lower_bound(places, part.element, {}, &VpiNetPlace::element);
    const auto count = extent(info.dimensions);
    if (static_cast<std::size_t>(places.end() - first) < count) return;
    for (std::uint32_t k = 0; k < count; ++k) {
        const auto& place = first[k];
        if (place.element != part.element + k || place.lsb != 0 || place.bits.lsb != 0 ||
            place.bits.width != place.type.width || place.bits.slot != first->bits.slot ||
            place.bits.elem != first->bits.elem + k)
            return;
    }
    info.type.width = first->type.width;
    take(*first, first->type.width);
}

void Vpi::Impl::connectedShape(vpiHandle handle, VpiObjectInfo& info) {
    if (info.kind != vpiInterconnectNet || !info.dimensions.empty()) return;
    const auto type = typeOf(handle);
    if (separate(type)) info.overlaid = true;
    if (type >= model.size() || model[type].type != vpiArrayTypespec) return;
    for (const auto range : typeParts(type, vpiRange))
        info.dimensions.push_back(bounds(range));
    info.type.width /= extent(info.dimensions);
    info.elementKind = vpiInterconnectNet;
    info.overlaid = true;
}

void Vpi::Impl::connect(VpiObjectInfo& part, vpiHandle whole) {
    if (part.dimensions.empty() && !part.packedSelection) {
        // An element: of a declared array, or of the array that a net without
        // dimensions is connected to.
        const auto above = info(whole);
        if (above.kind == vpiInterconnectNet)
            shape(part, innermost(typeOf(whole)));
        else if (part.packedRanges.empty() || part.kind == vpiInterconnectNet) {
            part.type.width = 0;
            for (const auto& place : placesOf(part.interconnect))
                part.type.width = std::max(part.type.width, place.lsb + place.bits.width);
            shape(part, connectedType(part.interconnect));
        } else {
            part.type.width = extent(part.packedRanges);
            std::tie(part.left, part.right) = part.packedRanges.front();
        }
        part.kind = above.kind == vpiInterconnectNet || part.packedRanges.empty() ||
                            elementType(above) == vpiInterconnectNet
                        ? vpiInterconnectNet
                        : vpiInterconnectArray;
    } else if (part.dimensions.empty()) {
        // Bits of a vector: of a declared one they are nets, one level at a time.
        part.kind = part.scalar || info(whole).kind == vpiInterconnectNet ? vpiInterconnectNet
                                                                          : vpiInterconnectArray;
    }
    connectStorage(part);
}

std::optional<vpiHandle> Vpi::Impl::interconnectTypespec(const Object& object) {
    // 37.16, detail 13, and 37.24, detail 1.
    if (object.info.kind == vpiInterconnectArray) return vpiHandle{};
    const auto* whole = object.parent ? get(object.parent) : nullptr;
    if (!whole || !whole->info.interconnect.is()) return std::nullopt;
    if (whole->info.kind == vpiInterconnectArray) {
        const auto type = connectedType(object.info.interconnect);
        return type < model.size() ? modelHandle(type) : vpiHandle{};
    }
    if (typespecMember(object) != UINT32_MAX) return std::nullopt;
    const auto type = typeOf(object.parent);
    const auto element =
        type < model.size() ? linked(model[type], vpiElemTypespec) : std::uint32_t{UINT32_MAX};
    return element < model.size() ? modelHandle(element) : vpiHandle{};
}

std::optional<std::vector<vpiHandle>> Vpi::Impl::interconnectElements(vpiHandle whole) {
    auto at = info(whole);
    if (!at.interconnect.is()) return std::nullopt;
    std::vector<vpiHandle> found;
    if (at.dimensions.empty()) {
        // A net that is one bit, a number or a structure has no elements.
        if (at.kind == vpiInterconnectNet) {
            const auto type = typeOf(whole);
            if (type >= model.size() || typeParts(type, vpiRange).empty()) return found;
        }
        at.dimensions.emplace_back(at.left, at.right);
    }
    const auto [left, right] = at.dimensions.front();
    for (auto i = left;; i += left <= right ? 1 : -1) {
        const auto element = vpi_handle_by_index(whole, static_cast<PLI_INT32>(i));
        if (!element) return found;
        found.push_back(element);
        if (i == right) return found;
    }
}

/// The declared object that has the storage `slot` of a declared net: a member
/// of a structure, at any depth, or the net itself.
const VpiObjectInfo* Vpi::Impl::storageIn(const VpiObjectInfo& declared, SlotId slot) {
    if (!declared.structure)
        return declared.binding.isSlot && declared.binding.slot.slot == slot ? &declared : nullptr;
    for (const auto member : declared.structure->members)
        if (member)
            if (const auto* found = storageIn(get(member)->info, slot)) return found;
    return nullptr;
}

/// The declared nets that have a part of each slot: those with a type before
/// interconnect nets, which are one with them (23.3.3.7.1), and of those the
/// widest first, so that a part of a net is one with a part of what the net is
/// one with.
void Vpi::Impl::prepareSimulatedNets() {
    struct Candidate {
        bool typeless;
        std::uint64_t bits;
        std::uint32_t object;
    };
    std::map<std::uint32_t, std::vector<Candidate>> all;
    const auto enter = [&](const auto& self, const VpiObjectInfo& at, std::uint32_t i) -> void {
        if (at.structure) {
            for (const auto member : at.structure->members)
                if (member) self(self, get(member)->info, i);
        } else if (at.binding.net && at.binding.isSlot) {
            const auto elements = at.overlaid ? 1 : extent(at.dimensions);
            all[at.binding.slot.slot.index()].push_back(
                {at.interconnect.is(), std::uint64_t{at.binding.slot.width} * elements, i});
        }
    };
    // A structure is declared before its members, so it comes before them.
    for (const auto i : designObjects)
        if (objects[i]->live) enter(enter, objects[i]->info, i);
    for (auto& [slot, candidates] : all) {
        std::ranges::stable_sort(candidates, [](const Candidate& a, const Candidate& b) {
            return a.typeless != b.typeless ? b.typeless : a.bits > b.bits;
        });
        for (const auto& candidate : candidates)
            simulatedNets[slot].push_back(candidate.object);
    }
}

/// The part of a declared net that has the storage of `net`. An array with one
/// element, or a structure with one member, has the storage of that one: the
/// typespec tells them apart, and a scalar is the innermost.
vpiHandle Vpi::Impl::partAt(vpiHandle whole, vpiHandle net) {
    const auto wanted = info(net);
    const auto& want = wanted.binding.slot;
    const auto count = wanted.overlaid ? 1 : extent(wanted.dimensions);
    const auto type = typeOf(net);
    vpiHandle outermost = nullptr;
    auto part = whole;
    while (part) {
        const auto here = info(part);
        const bool array = !here.dimensions.empty() && !here.overlaid;
        const auto left = array ? extent(here.dimensions) : std::uint32_t{1};
        const auto [first, last] = array ? here.dimensions.front() : Bounds{here.left, here.right};
        const auto step = [&](std::uint32_t at, bool fromFirst) {
            const auto start = fromFirst ? first : last, end = fromFirst ? last : first;
            part = vpi_handle_by_index(
                part, static_cast<PLI_INT32>(start <= end ? start + at : start - at));
        };
        if (here.structure) {
            const auto* stored = storageIn(here, want.slot);
            if (!stored) return outermost;
            // The elements of a member of a structure in an array follow each
            // other element of the array by element.
            std::uint32_t inner = 1;
            for (auto k = here.structure->dimensions; k < stored->dimensions.size(); ++k)
                inner *= extent(stored->dimensions[k]);
            if (array) {
                step(want.elem / inner % left / (left / extent(Bounds{first, last})), true);
                continue;
            }
            const auto& declared = here.structure->members;
            const auto fields = typeParts(typeOf(part), vpiTypespecMember);
            const auto next = std::ranges::find_if(declared, [&](vpiHandle member) {
                return member && storageIn(get(member)->info, want.slot);
            });
            const auto position = static_cast<std::size_t>(next - declared.begin());
            if (position >= fields.size()) return outermost;
            part = storedMember(part, position, fields[position]);
            continue;
        }
        const auto& place = here.binding.slot;
        if (!here.binding.isSlot || place.slot != want.slot || place.elem > want.elem ||
            place.elem + left < want.elem + count || place.lsb > want.lsb ||
            place.lsb + place.width < want.lsb + want.width)
            return outermost;
        if (place.elem == want.elem && place.lsb == want.lsb && place.width == want.width &&
            left == count) {
            if (!outermost) outermost = part;
            if (wanted.scalar && wanted.dimensions.empty()
                    ? here.scalar && !array
                    : type >= model.size() || typeOf(part) == type)
                return part;
        }
        if (array) {
            const auto each = left / extent(Bounds{first, last});
            step((want.elem - place.elem) / each, true);
            continue;
        }
        if (here.scalar || here.type.real) return outermost;
        if (structured(typedKind(part))) {
            const auto within = members(part).value_or(std::vector<vpiHandle>{});
            const auto next = std::ranges::find_if(within, [&](vpiHandle member) {
                const auto& bits = get(member)->info.binding.slot;
                return bits.lsb <= want.lsb && want.lsb + want.width <= bits.lsb + bits.width;
            });
            part = next == within.end() ? nullptr : *next;
            continue;
        }
        const auto each = place.width / extent(Bounds{first, last});
        if (each == 0) return outermost;
        // The first bits of a vector are those of the right bound.
        step((want.lsb - place.lsb) / each, false);
    }
    return outermost;
}

/// The parts of an array, whatever it is an array of.
std::vector<vpiHandle> Vpi::Impl::parts(vpiHandle whole) {
    const auto at = info(whole);
    std::vector<vpiHandle> found;
    if (at.dimensions.empty()) return found;
    const auto [left, right] = at.dimensions.front();
    for (auto i = left;; i += left <= right ? 1 : -1) {
        const auto element = vpi_handle_by_index(whole, static_cast<PLI_INT32>(i));
        if (!element) return {};
        found.push_back(element);
        if (i == right) return found;
    }
}

vpiHandle Vpi::Impl::simulated(vpiHandle net) {
    if (simulatedNets.empty()) prepareSimulatedNets();
    const auto at = info(net);
    if (!at.binding.net && !at.structure) return nullptr;
    if (at.structure || (at.interconnect.is() && (at.overlaid || !at.binding.isSlot))) {
        // What has no storage of its own is one with the net whose parts are
        // one with its parts.
        const auto partsOf = [&](vpiHandle whole) {
            auto all = members(whole).value_or(std::vector<vpiHandle>{});
            return all.empty() ? parts(whole) : all;
        };
        const auto own = partsOf(net);
        vpiHandle above = nullptr;
        std::vector<vpiHandle> others;
        for (std::size_t k = 0; k < own.size(); ++k) {
            const auto one = own[k] ? simulated(own[k]) : nullptr;
            if (!one) return nullptr;
            if (k == 0) {
                above = get(one)->parent ? get(one)->parent : vpi_handle(vpiParent, one);
                if (above) others = partsOf(above);
                if (others.size() != own.size()) return nullptr;
            }
            if (!sameNet(one, others[k])) return nullptr;
        }
        return above;
    }
    if (!at.binding.isSlot) return nullptr;
    const auto slot = at.binding.slot.slot.index();
    if (const auto found = simulatedNets.find(slot); found != simulatedNets.end())
        for (const auto i : found->second)
            if (const auto part = partAt(reinterpret_cast<vpiHandle>(objects[i].get()), net))
                return part;
    return nullptr;
}
}  // namespace kirimasim::kernel
