// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Connections (VPI_SPEC.md, "Connections"; IEEE 1800-2023 37.14, 37.16, 37.17,
// 37.21, 37.46): what drives and what loads a net, a variable or a part of
// one. The rows of the object model say where each is written and read; the
// opposite direction is made of them here, once an application asks.
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/sdf_annotate.h"
#include "vpi_internal.h"
#include <algorithm>
#include <cstdlib>
#include <deque>
#include <functional>
#include <iterator>
#include <span>
#include <utility>

namespace kirimasim::kernel {
namespace {
constexpr bool selectType(int type) noexcept {
    return type == vpiPartSelect || type == vpiIndexedPartSelect || type == vpiBitSelect ||
           type == vpiVarSelect;
}
/// A net, a variable or a part of one, as a row or as an object.
constexpr bool referenceType(int type) noexcept {
    return selectType(type) || netType(type) || variableType(type) || type == vpiNetBit ||
           type == vpiRegBit || type == vpiNetArray || type == vpiRegArray || type == vpiChandleVar;
}
constexpr bool statement(int type) noexcept { return type == vpiForce || type == vpiAssignStmt; }
std::optional<std::int64_t> numbered(const VpiModelObject& row, int property) {
    const auto found = std::ranges::find(row.numbers, property, &VpiModelNumber::property);
    return found == row.numbers.end() ? std::nullopt : std::optional(found->value);
}
bool isNet(const VpiObjectInfo& info) noexcept {
    return info.binding.net || netType(info.kind) || info.kind == vpiNetBit;
}
}  // namespace

/// A net, a variable or a part of one: the row of the declared object, and
/// the storage of the part. Parts of one object compare by their storage.
struct Vpi::Impl::Place {
    std::uint32_t root = UINT32_MAX;
    bool whole = true;
    bool net = false;
    SlotId slot{0};
    std::uint32_t elem = 0, elems = 1, lsb = 0, width = 0;
    std::vector<VpiStep> steps;
    /// The slots of a structure, and how many elements the declaration has:
    /// one of an array of structures is several of a member that is an array.
    std::uint32_t slots = 1;
    std::uint64_t total = 1;

    void take(const VpiObjectInfo& info, const Store& store) {
        net = isNet(info);
        slot = SlotId{firstSlot(info)};
        elem = info.binding.slot.elem;
        lsb = info.binding.slot.lsb;
        width = info.type.width;
        steps = info.steps;
        elems = 1;
        for (const auto& [left, right] : info.dimensions)
            elems *= static_cast<std::uint32_t>(std::abs(left - right)) + 1;
        if (info.structure) {
            slots = info.structure->slots;
            total = info.structure->elements;
            width = kEvery;
        } else if (slot.index() < store.size())
            total = store.layout(slot).elements;
    }
    static constexpr std::uint32_t kEvery = 1U << 31U;  ///< More bits than an object has.
    bool bit() const noexcept { return elems == 1 && width == 1; }
    SlotPart part() const noexcept { return {slot, elem, elems, lsb, width}; }
    bool meets(const Place& other) const noexcept {
        if (root != other.root) return false;
        if (whole || other.whole) return true;
        return slot.index() < other.slot.index() + other.slots &&
               other.slot.index() < slot.index() + slots &&
               elem * other.total < (other.elem + other.elems) * total &&
               other.elem * total < (elem + elems) * other.total &&
               (leads(other) || other.leads(*this)) &&
               (steps.size() != other.steps.size() ||
                (lsb < other.lsb + other.width && other.lsb < lsb + width));
    }
    bool covers(const Place& other) const noexcept {
        if (root != other.root || (!whole && other.whole)) return false;
        return whole || (slot.index() <= other.slot.index() &&
                         other.slot.index() + other.slots <= slot.index() + slots && leads(other) &&
                         elem * other.total <= other.elem * total &&
                         (other.elem + other.elems) * total <= (elem + elems) * other.total &&
                         (steps.size() < other.steps.size() ||
                          (lsb <= other.lsb && other.lsb + other.width <= lsb + width)));
    }
    /// The other is this element of a container, or what this one contains.
    bool leads(const Place& other) const noexcept {
        return steps.size() <= other.steps.size() &&
               std::equal(steps.begin(), steps.end(), other.steps.begin());
    }
};

/// One request: the places still to look at, and what was found.
struct Vpi::Impl::Connections {
    Impl& host;
    const PLI_INT32 relation;
    std::vector<vpiHandle> found;
    std::vector<std::pair<std::uint32_t, std::uint32_t>>
        given;  ///< Owner and bit, UINT32_MAX for all.
    std::vector<Place> places;
    /// A bit asks which bit of a driver or a load is its own.
    bool one = false;
    vpiHandle module = nullptr;  ///< Of the net, for the local relations.

    static constexpr std::uint32_t kAll = UINT32_MAX;
    bool drivers() const { return relation == vpiDriver || relation == vpiLocalDriver; }
    bool local() const { return relation == vpiLocalDriver || relation == vpiLocalLoad; }

    void give(std::uint32_t owner, std::uint32_t bit) {
        if (std::ranges::contains(given, std::pair{owner, bit})) return;
        given.emplace_back(owner, bit);
        const auto handle = host.modelHandle(owner);
        if (bit == kAll) {
            found.push_back(handle);
            return;
        }
        const auto template_ = linked(host.model[owner], vpiBit);
        found.push_back(template_ == UINT32_MAX ? handle : host.modelCopy(template_, handle, bit));
    }
    void visit(const Place& place) {
        const auto known = [&](const Place& seen) { return seen.covers(place); };
        if (std::ranges::none_of(places, known)) places.push_back(place);
    }
    /// The bits of the owner's side that the place meets, from the LSB.
    static std::pair<std::uint32_t, std::uint32_t> met(const Place& place, const Use& use,
                                                       const Place& part) {
        if (place.whole || place.elems != 1 || part.elems != 1)
            return {use.offset, use.offset + use.width};
        const auto low = std::max(place.lsb, part.lsb);
        const auto high = std::min(place.lsb + place.width, part.lsb + part.width);
        return {use.offset + low - part.lsb, use.offset + high - part.lsb};
    }
    /// The nets on the other side of a port, or false when something else is
    /// there: a variable or an expression (37.16, detail 16; 37.46, detail 1).
    bool across(std::uint32_t port, int side, std::pair<std::uint32_t, std::uint32_t> bits,
                bool& connected) {
        const auto row = linked(host.model[port], side);
        connected = row != UINT32_MAX;
        if (!connected) return false;
        std::vector<Use> parts;
        std::uint32_t offset = 0;
        if (!host.useParts(row, parts, offset)) return false;
        std::vector<Place> others;
        for (const auto& part : parts) {
            auto other = host.placeOf(part.expression);
            if (!other.net) return false;
            const auto low = std::max(bits.first, part.offset);
            const auto high = std::min(bits.second, part.offset + part.width);
            if (low >= high) continue;
            if (high - low != part.width) {
                other.whole = false;
                other.lsb += low - part.offset;
                other.width = high - low;
            }
            others.push_back(other);
        }
        for (const auto& other : others)
            visit(other);
        return true;
    }
    void meet(const Place& place, const Use& use) {
        const auto& owner = host.model[use.owner];
        const auto part = host.placeOf(use.expression);
        if (!place.meets(part)) return;
        const bool port = owner.type == vpiPort;
        auto bits = use.exact ? met(place, use, part) : std::pair<std::uint32_t, std::uint32_t>{};
        const auto size = port ? host.portWidth(use.owner)
                               : static_cast<std::uint32_t>(numbered(owner, vpiSize).value_or(0));
        // 37.16, detail 8: a part beyond the width does not take part.
        if (use.exact && size != 0) {
            bits.second = std::min(bits.second, size);
            if (bits.first >= bits.second) return;
        }
        const auto bit =
            one && use.exact && size > 1 && linked(owner, vpiBit) != UINT32_MAX ? bits.first : kAll;
        if (relation == vpiPrimTerm || relation == vpiContAssign) {
            // 37.16, detail 4: those of a net are reached through its ports.
            bool connected = false;
            if (owner.type == relation)
                give(use.owner, bit);
            else if (port && place.net && use.exact)
                (void)across(use.owner, use.side == Use::Side::Below ? vpiHighConn : vpiLowConn,
                             bits, connected);
            return;
        }
        if (relation == vpiPorts || relation == vpiPortInst) {
            if (port && use.side == (relation == vpiPorts ? Use::Side::Below : Use::Side::Above))
                give(use.owner, bit);
            return;
        }
        if (drivers() ? !use.drives : !use.loads) return;
        if (statement(owner.type)) {
            const auto held = place.part();
            if (host.modelEffect == nullptr ||
                !host.modelEffect(host.modelOwner, use.owner, use.drives ? &held : nullptr))
                return;
        }
        if (local()) {
            // 37.16, detail 17: the ports of the module itself, not those of
            // the instances in it.
            if (port ? use.side == Use::Side::Below : host.moduleOf(use.owner) == module)
                give(use.owner, bit);
            return;
        }
        if (!port) {
            give(use.owner, bit);
            return;
        }
        // 37.21: a port drives a variable and is no load of one.
        if (!place.net) {
            if (drivers()) give(use.owner, bit);
            return;
        }
        bool connected = true;
        const int side = use.side == Use::Side::Below ? vpiHighConn : vpiLowConn;
        if ((!use.exact || !across(use.owner, side, bits, connected)) && connected)
            give(use.owner, bit);
    }
    void run() {
        for (std::size_t i = 0; i < places.size(); ++i) {
            const auto place = places[i];
            for (auto use = std::ranges::lower_bound(host.uses, place.root, {}, &Use::root);
                 use != host.uses.end() && use->root == place.root; ++use)
                meet(place, *use);
        }
    }
};

vpiHandle Vpi::Impl::moduleOf(std::uint32_t row) {
    while (row < model.size() && !instanceType(model[row].type))
        row = model[row].scope;
    return row < model.size() ? modelHandle(row) : nullptr;
}

std::uint32_t Vpi::Impl::portWidth(std::uint32_t row) {
    if (const auto size = numbered(model[row], vpiSize)) return static_cast<std::uint32_t>(*size);
    const auto* port = get(modelHandle(row));
    return port ? port->info.type.width : 0;
}

std::uint32_t Vpi::Impl::actualRow(std::uint32_t row) const {
    while (model[row].type == vpiRefObj) {
        const auto actual = linked(model[row], vpiActual);
        if (actual == UINT32_MAX) break;
        row = actual;
    }
    return row;
}

vpiHandle Vpi::Impl::referred(vpiHandle handle) {
    const auto* object = get(handle);
    if (!object || object->kind != Kind::Model) return handle;
    const auto actual = actualRow(object->row);
    return actual == object->row ? handle : modelHandle(actual);
}

Vpi::Impl::Place Vpi::Impl::placeOf(std::uint32_t row) {
    const Quiet quiet(*this);
    row = actualRow(row);
    Place place;
    place.root = row;
    // An object that the declaration of another one holds has it above.
    for (auto above = linked(model[row], vpiParent); above != UINT32_MAX;
         above = linked(model[place.root], vpiParent)) {
        place.root = above;
        place.whole = false;
    }
    if (const auto handle = modelHandle(row)) {
        errorPending = false;
        place.take(info(handle), context.store());
        // A select whose index is outside selects nothing now.
        if (errorPending) place.width = 0;
    }
    return place;
}

/// The nets and variables that an expression is made of, from the LSB: false
/// when it is more than names, selects and concatenations of them. With
/// `others`, the operands of a concatenation can be other expressions.
bool Vpi::Impl::useParts(std::uint32_t row, std::vector<Use>& parts, std::uint32_t& offset,
                         std::vector<std::uint32_t>* others) {
    row = actualRow(row);
    const auto& expression = model[row];
    const auto operand = [&](std::uint32_t inner) {
        if (useParts(inner, parts, offset, others)) return true;
        const auto size = numbered(model[inner], vpiSize);
        if (!others || !size) return false;
        others->push_back(inner);
        offset += static_cast<std::uint32_t>(*size);
        return true;
    };
    if (expression.type == vpiOperation && numbered(expression, vpiOpType) == vpiConcatOp) {
        const auto operands =
            std::ranges::find(expression.links, vpiOperand, &VpiModelLink::relation);
        if (operands == expression.links.end()) return false;
        return std::all_of(operands->rows.rbegin(), operands->rows.rend(), operand);
    }
    if (!referenceType(expression.type)) return false;
    Use part;
    part.expression = row;
    part.exact = true;
    part.offset = offset;
    const auto size = numbered(expression, vpiSize);
    part.width = size ? static_cast<std::uint32_t>(*size) : placeOf(row).width;
    offset += part.width;
    parts.push_back(part);
    return true;
}

void Vpi::Impl::useLoad() {
    if (std::exchange(usesKnown, true)) return;
    const auto add = [&](Use use, std::uint32_t owner, Use::Side side, bool drives, bool loads) {
        use.owner = owner;
        use.side = side;
        use.drives = drives;
        use.loads = loads;
        use.root = use.expression;
        for (auto above = linked(model[use.root], vpiParent); above != UINT32_MAX;
             above = linked(model[use.root], vpiParent))
            use.root = above;
        uses.push_back(use);
    };
    // What an expression reads on the way: operands, arguments and indices.
    const auto reads = [&](const auto& self, std::uint32_t row, std::uint32_t owner, Use::Side side,
                           bool drives, bool loads, bool itself) -> void {
        row = actualRow(row);
        const auto& expression = model[row];
        const bool reference = referenceType(expression.type);
        if (reference && itself) {
            Use use;
            use.expression = row;
            add(use, owner, side, drives, loads);
        }
        for (const auto& link : expression.links) {
            if (link.relation == vpiParent) {
                self(self, link.rows.front(), owner, side, false, true, false);
                continue;
            }
            if (link.relation != vpiOperand && link.relation != vpiArgument &&
                link.relation != vpiPrefix && link.relation != vpiIndex &&
                link.relation != vpiLeftRange && link.relation != vpiRightRange &&
                link.relation != vpiBaseExpr)
                continue;
            for (const auto inner : link.rows)
                self(self, inner, owner, side, reference ? false : drives, reference ? true : loads,
                     true);
        }
    };
    const auto side = [&](std::uint32_t row, std::uint32_t owner, Use::Side side, bool drives,
                          bool loads) {
        if (row == UINT32_MAX) return;
        std::vector<Use> parts;
        std::vector<std::uint32_t> others;
        std::uint32_t offset = 0;
        if (!useParts(row, parts, offset, &others)) {
            reads(reads, row, owner, side, drives, loads, true);
            return;
        }
        for (const auto other : others)
            reads(reads, other, owner, side, drives, loads, true);
        for (const auto& part : parts) {
            add(part, owner, side, drives, loads);
            reads(reads, part.expression, owner, side, false, true, false);
        }
    };
    for (std::uint32_t i = 0; i < model.size(); ++i) {
        const auto type = model[i].type;
        if (type == vpiContAssign || statement(type)) {
            side(linked(model[i], vpiLhs), i, Use::Side::Written, true, false);
            side(linked(model[i], vpiRhs), i, Use::Side::Read, false, true);
        } else if (type == vpiPrimTerm) {
            const auto direction = numbered(model[i], vpiDirection);
            side(model[i].reads, i, Use::Side::Terminal, direction != vpiInput,
                 direction != vpiOutput);
        } else if (type == vpiPort) {
            const auto* port = get(modelHandle(i));
            const auto direction =
                numbered(model[i], vpiDirection).value_or(port ? port->info.portDirection : 0);
            // 37.46: an input port loads what is above and drives what is
            // below it, an output port the other way round. No value goes
            // through a ref port.
            const bool passes = direction != vpiRef;
            side(linked(model[i], vpiHighConn), i, Use::Side::Above,
                 passes && direction != vpiInput, passes && direction != vpiOutput);
            side(linked(model[i], vpiLowConn), i, Use::Side::Below,
                 passes && direction != vpiOutput, passes && direction != vpiInput);
        }
    }
    std::ranges::stable_sort(uses, {}, &Use::root);
}

std::optional<Vpi::Impl::PortBits> Vpi::Impl::portBits(vpiHandle handle) {
    const auto* object = get(handle);
    if (!object || (object->info.kind != vpiPort && object->info.kind != vpiPortBit))
        return std::nullopt;
    const bool bit = object->info.kind == vpiPortBit;
    const auto* port = bit ? get(object->parent) : object;
    const auto* source = port ? modelOf(*port) : nullptr;
    if (!source) return std::nullopt;
    const auto row = static_cast<std::uint32_t>(source - model.data());
    if (bit) return PortBits{row, static_cast<std::uint32_t>(object->constant), 1};
    return PortBits{row, 0, portWidth(row)};
}

bool Vpi::Impl::reaches(const PortBits& from, const PortBits& to) {
    useLoad();
    // A part of a net or a variable that has bits of the path from `at` on.
    struct Part {
        Place place;
        std::uint32_t at;
    };
    std::vector<Part> parts;
    const auto visit = [&](Place place, std::uint32_t lsb, std::uint32_t width, std::uint32_t at) {
        place.whole = false;
        place.lsb += lsb;
        place.width = width;
        const auto known = [&](const Part& seen) {
            return seen.place.covers(place) && seen.at + place.lsb - seen.place.lsb == at;
        };
        if (std::ranges::none_of(parts, known)) parts.push_back({place, at});
    };
    // The bits from low to high of what a port has on a side: of an element
    // when it is an array, whose elements correspond in their order (23.3.3.5).
    const auto cross = [&](std::uint32_t port, int side, std::optional<std::uint32_t> element,
                           std::uint32_t low, std::uint32_t high, std::uint32_t at, bool any) {
        const auto row = linked(model[port], side);
        std::vector<Use> pieces;
        std::vector<std::uint32_t> others;
        std::uint32_t offset = 0;
        if (row == UINT32_MAX || !useParts(row, pieces, offset, &others)) return;
        for (const auto& piece : pieces) {
            auto place = placeOf(piece.expression);
            if (!any && !place.net) continue;
            if (element) {
                place.elem += *element;
                place.elems = 1;
                visit(place, low, high - low, at);
                continue;
            }
            const auto first = std::max(low, piece.offset);
            const auto last = std::min(high, piece.offset + piece.width);
            if (first < last) visit(place, first - piece.offset, last - first, at + first - low);
        }
    };
    for (const auto side : {vpiHighConn, vpiLowConn})
        cross(from.row, side, std::nullopt, from.first, from.first + from.width, 0, true);
    std::vector<bool> found(to.width, false);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto [place, start] = parts[i];
        for (auto use = std::ranges::lower_bound(uses, place.root, {}, &Use::root);
             use != uses.end() && use->root == place.root; ++use) {
            if (!use->exact || model[use->owner].type != vpiPort) continue;
            const auto part = placeOf(use->expression);
            if (!place.meets(part)) continue;
            const auto from = std::max(place.lsb, part.lsb);
            const auto width = std::min(place.lsb + place.width, part.lsb + part.width) - from;
            const auto element =
                part.elems != 1 ? std::optional(place.elem - part.elem) : std::nullopt;
            const auto low = from - part.lsb + (element ? 0 : use->offset), high = low + width;
            const auto at = start + from - place.lsb;
            if (use->owner == to.row)
                for (auto bit = low; bit < high; ++bit)
                    if (bit >= to.first && bit - to.first < to.width &&
                        at + bit - low == bit - to.first)
                        found[bit - to.first] = true;
            // A value goes through a port in its direction. Two nets are one
            // net, whatever the direction (23.3.3.7).
            const auto* port = get(modelHandle(use->owner));
            const auto direction = numbered(model[use->owner], vpiDirection)
                                       .value_or(port ? port->info.portDirection : 0);
            const bool below = use->side == Use::Side::Below;
            cross(use->owner, below ? vpiHighConn : vpiLowConn, element, low, high, at,
                  direction != (below ? vpiInput : vpiOutput));
        }
    }
    return to.width != 0 && std::ranges::all_of(found, std::identity{});
}

void Vpi::Impl::findLoads(Loads& made, const PortBits& to, const PortBits* from) {
    constexpr auto noLoad = "this port has no delays of its own: with --vpi-delays, an input "
                            "or inout port between nets with no driver inside has them";
    const auto* design = delaySource.design ? delaySource.design(delaySource.owner) : nullptr;
    if (!design) {
        made.missing = noLoad;
        return;
    }
    // The names by which the design knows the bits of a port.
    struct Named {
        std::uint32_t instance = UINT32_MAX;
        std::string port;
        std::int64_t left = 0, right = 0;
        std::int64_t index(std::uint32_t bit) const {
            return left >= right ? right + bit : right - bit;
        }
    };
    const auto name = [&](std::uint32_t row) {
        Named made{UINT32_MAX, info(modelHandle(row)).leafName};
        // Its range is that of what it is inside.
        if (const auto low = linked(model[row], vpiLowConn); low != UINT32_MAX) {
            const auto& inside = info(modelHandle(low));
            made.left = inside.left;
            made.right = inside.right;
        }
        const auto module = info(moduleOf(row)).name;
        const auto found = std::ranges::find(design->instances, module, &sdf::DesignInstance::name);
        if (found != design->instances.end())
            made.instance = static_cast<std::uint32_t>(found - design->instances.begin());
        return made;
    };
    const auto source = from ? name(from->row) : Named{}, load = name(to.row);
    // The name of a net that the bit of the output port is.
    const auto named = [&](const sdf::DesignNet& net, std::uint32_t bit) {
        const auto found = std::ranges::find_if(net.names, [&](const sdf::DesignNetName& n) {
            return n.instance == source.instance && n.name == source.port &&
                   n.index == source.index(from->first + bit) &&
                   (n.kind == sdf::NetName::Output || n.kind == sdf::NetName::InOut);
        });
        return static_cast<std::uint32_t>(found - net.names.begin());
    };
    for (std::uint32_t bit = 0; bit < to.width; ++bit) {
        const char* missing = noLoad;
        for (std::uint32_t l = 0; l < design->loads.size(); ++l) {
            const auto& row = design->loads[l];
            if (row.instance != load.instance || row.port != load.port ||
                row.index != load.index(to.first + bit))
                continue;
            const auto& net = design->nets[row.net];
            const auto n = from ? named(net, bit) : 0;
            if (from && n == net.names.size()) continue;
            if (from && row.source == sdf::kLoadWhole && net.sources > 1) {
                missing = "the drivers of this net are not apart: it is joined to another net by "
                          "a switch, or of a kind other than wire and tri";
            } else if (from && !sdf::publishes(*design, l, n)) {
                if (missing == noLoad) missing = "this output port drives nothing on the net";
            } else {
                missing = nullptr;
                made.points.push_back(l);
            }
        }
        if (missing) made.missing = missing;
    }
}

vpiHandle Vpi::Impl::pathBetween(vpiHandle from, vpiHandle to) {
    const auto source = portBits(from), load = portBits(to);
    const auto way = [&](vpiHandle port) { return vpi_get(vpiDirection, port); };
    const auto packed = [&](const PortBits& bits) {
        const auto low = linked(model[bits.row], vpiLowConn);
        if (low == UINT32_MAX || !referenceType(model[low].type)) return true;
        const auto inside = placeOf(low);
        return inside.elems == 1 && inside.width != Place::kEvery;
    };
    if (!source || !load || way(from) == vpiInput || way(to) == vpiOutput ||
        source->width != load->width) {
        fail("VPI intermodule paths need equal-width output and input ports");
        return nullptr;
    }
    if (!packed(*source) || !packed(*load)) {
        fail("a port of an unpacked type has no path of its own");
        return nullptr;
    }
    if (source->row == load->row) return nullptr;
    auto& known = pathHandles[{source->row, source->first, load->row, load->first, load->width}];
    if (known || !reaches(*source, *load)) return known;
    Object made;
    made.kind = Kind::Object;
    made.named = false;
    made.info.kind = vpiInterModPath;
    made.info.unit = info(moduleOf(load->row)).unit;
    made.timing = std::make_unique<Timing>();
    made.timing->inputs = {to};
    made.timing->outputs = {from};
    findLoads(made.timing->loads, *load, &*source);
    return known = add(std::move(made));
}

void Vpi::Impl::namedLoad() {
    if (std::exchange(namedKnown, true)) return;
    const auto walk = [&](const auto& self, std::uint32_t row, std::uint32_t owner,
                          bool itself) -> void {
        const auto& expression = model[row];
        if (!inExpression(expression.type)) return;
        const auto actual = actualRow(row);
        if (itself && (referenceType(expression.type) || expression.type == vpiParameter ||
                       expression.type == vpiSpecParam || actual != row)) {
            auto root = row;
            for (auto above = linked(model[root], vpiParent); above != UINT32_MAX;
                 above = linked(model[root], vpiParent))
                root = above;
            named.push_back({root, row, owner});
        }
        // A use of a reference is one of what it stands for.
        if (actual != row) return self(self, actual, owner, itself);
        // What a declaration is made of is not used where it is named.
        if (!expression.declared.empty()) return;
        for (const auto& link : expression.links)
            for (const auto inner : link.rows)
                self(self, inner, owner, link.relation != vpiParent);
    };
    for (std::uint32_t i = 0; i < model.size(); ++i) {
        const auto type = model[i].type;
        if (type != vpiContAssign && type != vpiPrimTerm && type != vpiPort &&
            !statementType(type) && !concurrentType(type))
            continue;
        for (const auto& link : model[i].links)
            for (const auto row : link.rows)
                walk(walk, row, i, true);
    }
    std::ranges::stable_sort(named, {}, &Named::root);
}

std::vector<vpiHandle> Vpi::Impl::timingTerms(vpiHandle reference, const VpiObjectInfo& subject,
                                              PLI_INT32 relation) {
    const auto net = subject.indexed ? vpi_handle(vpiParent, reference) : reference;
    std::vector<vpiHandle> terms;
    for (const auto& object : objects) {
        if (!object || object->info.kind != relation || !object->timing) continue;
        const auto& term = object->timing->term;
        const auto named = firstNamed.find(term.object);
        if (named == firstNamed.end() ||
            reinterpret_cast<vpiHandle>(objects[named->second].get()) != net)
            continue;
        if (subject.indexed && term.select == VpiTermSelect::Bit && term.index != subject.index)
            continue;
        terms.push_back(reinterpret_cast<vpiHandle>(object.get()));
    }
    return terms;
}

/// 37.15: the port that a reference is inside of, the ports of instances that
/// it is connected to, and what else names it or a part of it.
std::optional<std::vector<vpiHandle>> Vpi::Impl::referenceUses(std::uint32_t row,
                                                               PLI_INT32 relation) {
    if (relation != vpiUse && relation != vpiPorts && relation != vpiPortInst) return std::nullopt;
    namedLoad();
    auto root = row;
    for (auto above = linked(model[root], vpiParent); above != UINT32_MAX;
         above = linked(model[root], vpiParent))
        root = above;
    const auto part = placeOf(row);
    std::vector<vpiHandle> found;
    std::uint32_t last = UINT32_MAX;
    for (const auto& use : std::ranges::equal_range(named, root, {}, &Named::root)) {
        const bool port = model[use.owner].type == vpiPort;
        const bool own = port && linked(model[use.owner], vpiLowConn) == root;
        if (use.owner == last || own != (relation == vpiPorts) ||
            (relation == vpiPortInst && !port) ||
            (row != root && !part.meets(placeOf(use.expression))))
            continue;
        last = use.owner;
        found.push_back(modelHandle(last));
    }
    return found;
}

std::optional<std::vector<vpiHandle>> Vpi::Impl::connections(vpiHandle reference,
                                                             PLI_INT32 relation) {
    if (model.empty() ||
        (relation != vpiDriver && relation != vpiLoad && relation != vpiLocalDriver &&
         relation != vpiLocalLoad && relation != vpiPorts && relation != vpiPortInst &&
         relation != vpiPrimTerm && relation != vpiContAssign && relation != vpiPathTerm &&
         relation != vpiTchkTerm && relation != vpiUse))
        return std::nullopt;
    reference = writtenReference(reference);
    const auto subject = info(reference);
    const bool fixed = subject.kind == vpiParameter || subject.kind == vpiSpecParam;
    if (errorPending) return std::nullopt;
    if (subject.kind == vpiRefObj && get(reference)->kind == Kind::Model)
        return referenceUses(get(reference)->row, relation);
    if (!referenceType(subject.kind) && (!fixed || relation != vpiUse)) return std::nullopt;
    Place place;
    if (!fixed) place.take(subject, context.store());
    // 37.21: what is local is a question for a net.
    if (!place.net && (relation == vpiLocalDriver || relation == vpiLocalLoad)) return std::nullopt;
    // 37.16, detail 11.
    if (place.net && (relation == vpiDriver || relation == vpiLocalDriver) &&
        modelUsual(reference, vpiNetType) == vpiNettypeNetSelect)
        return std::vector<vpiHandle>{};
    // 37.16, detail 5: which primitives and assignments a vector net meets is
    // a question for each of its bits.
    if ((relation == vpiPrimTerm || relation == vpiContAssign) && place.net && !place.bit()) {
        fail("VPI terminals and continuous assignments are those of a scalar or a bit");
        return std::vector<vpiHandle>{};
    }
    // The declared object that the reference is a part of.
    for (auto handle = reference; handle;) {
        const auto* object = get(handle);
        const auto* source = object ? modelOf(*object) : nullptr;
        if (source) {
            place.root = static_cast<std::uint32_t>(source - model.data());
            for (auto above = linked(model[place.root], vpiParent); above != UINT32_MAX;
                 above = linked(model[place.root], vpiParent)) {
                place.root = above;
                place.whole = false;
            }
            break;
        }
        if (!object || (!object->parent && !object->info.indexed)) break;
        place.whole = false;
        handle = object->parent ? object->parent : vpi_handle(vpiParent, handle);
    }
    if (relation == vpiPathTerm || relation == vpiTchkTerm)
        return timingTerms(reference, subject, relation);
    // Nothing in the source names an object without a row.
    if (place.root == UINT32_MAX) return std::vector<vpiHandle>{};
    if (relation == vpiUse) {
        namedLoad();
        std::vector<vpiHandle> found;
        std::uint32_t last = UINT32_MAX;
        for (const auto& use : std::ranges::equal_range(named, place.root, {}, &Named::root)) {
            if (use.owner == last || (!fixed && !place.meets(placeOf(use.expression)))) continue;
            last = use.owner;
            found.push_back(modelHandle(last));
        }
        if (!fixed)
            for (const auto terms : {vpiPathTerm, vpiTchkTerm})
                std::ranges::copy(timingTerms(reference, subject, terms),
                                  std::back_inserter(found));
        return found;
    }
    useLoad();
    Connections request{*this, relation, {}, {}, {place}, place.bit(), nullptr};
    if (request.local()) request.module = vpi_handle(vpiInstance, reference);
    request.run();
    return std::move(request.found);
}

vpiHandle Vpi::Impl::portBitConnection(vpiHandle bit, PLI_INT32 relation) {
    const auto* object = get(bit);
    const auto* port = object && object->parent ? modelOf(*get(object->parent)) : nullptr;
    const auto row = port ? linked(*port, relation) : UINT32_MAX;
    if (row == UINT32_MAX) return nullptr;
    const auto position = static_cast<std::uint32_t>(object->constant);
    std::vector<Use> parts;
    std::uint32_t offset = 0;
    // Which bit of an expression it is, the expression alone does not tell.
    if (!useParts(row, parts, offset)) return modelHandle(row);
    const auto part = std::ranges::find_if(parts, [&](const Use& use) {
        return position >= use.offset && position < use.offset + use.width;
    });
    if (part == parts.end()) return nullptr;
    auto handle = modelHandle(part->expression);
    auto left = position - part->offset;
    for (auto at = info(handle); handle && !at.scalar && at.type.width > 1; at = info(handle)) {
        const auto count = static_cast<std::uint32_t>(std::abs(at.left - at.right)) + 1;
        const auto width = at.type.width / count;
        if (width == 0) return handle;
        const auto step = static_cast<std::int64_t>(left / width);
        left %= width;
        const auto index = at.left >= at.right ? at.right + step : at.right - step;
        // A part-select has the bits of what it selects from.
        const auto base = get(handle)->kind == Kind::Model ? vpi_handle(vpiParent, handle) : handle;
        const auto next = vpi_handle_by_index(base, static_cast<PLI_INT32>(index));
        if (!next || next == handle) return handle;
        handle = next;
    }
    return handle;
}

vpiHandle Vpi::Impl::portBit(vpiHandle port, std::span<const PLI_INT32> indices) {
    // The indices are those of the declaration, which the object below has.
    const auto* object = get(port);
    const auto* source = object ? modelOf(*object) : nullptr;
    const auto bit = source ? linked(*source, vpiBit) : UINT32_MAX;
    const auto low = source ? linked(*source, vpiLowConn) : UINT32_MAX;
    if (bit == UINT32_MAX || low == UINT32_MAX) return nullptr;
    const auto whole = info(modelHandle(low));
    auto handle = modelHandle(low);
    for (const auto index : indices)
        if (handle) handle = vpi_handle_by_index(handle, index);
    if (!handle) return nullptr;
    const auto chosen = info(handle);
    if (chosen.type.width != 1) {
        fail("VPI index of a port needs every dimension");
        return nullptr;
    }
    return modelCopy(bit, port, chosen.binding.slot.lsb - whole.binding.slot.lsb);
}

bool Vpi::Impl::nettypePart(vpiHandle part, const Object& net) {
    // An element of an array of nets of a nettype is such a net itself: it has
    // the type of the nettype. A part of one has another.
    const auto* source = modelOf(net);
    const auto types =
        source ? modelTargets(*source, nullptr, vpiNettypeDecl) : std::vector<vpiHandle>{};
    if (types.empty()) return false;
    const auto whole = modelRelation(types.front(), vpiTypespec);
    const auto own = modelRelation(part, vpiTypespec);
    return !whole || !*whole || !own || *own != *whole;
}

std::optional<PLI_INT32> Vpi::Impl::modelUsual(vpiHandle handle, PLI_INT32 property) {
    const auto* object = get(handle);
    if (!object) return std::nullopt;
    const auto kind = object->info.kind;
    if (kind == vpiPort) {
        if (property == vpiPortType) return vpiPort;
        if (property == vpiConnByName || property == vpiExplicitName) return 0;
        return std::nullopt;
    }
    if (kind == vpiPortBit) {
        // 37.14, detail 7: a bit has no name and no index of its own.
        if (property == vpiPortIndex) return vpiUndefined;
        if (property == vpiDirection || property == vpiPortType)
            return vpi_get(property, object->parent);
        return std::nullopt;
    }
    if (kind == vpiIODecl) {
        // 37.13, detail 4: the shape is that of what it declares.
        if (property != vpiSize && property != vpiSigned && property != vpiScalar &&
            property != vpiVector)
            return std::nullopt;
        const auto declared = vpi_handle(vpiExpr, handle);
        return declared && vpi_get(vpiType, declared) != vpiRefObj
                   ? std::optional(vpi_get(property, declared))
                   : std::nullopt;
    }
    // What a declaration outside a class has.
    if (kind == vpiTask || kind == vpiFunction || variableType(kind) || kind == vpiArrayVar) {
        const bool routine = kind == vpiTask || kind == vpiFunction;
        if (property == vpiVisibility) return vpiPublicVis;
        if (routine && (property == vpiMethod || property == vpiAccessType ||
                        property == vpiDPIPure || property == vpiDPIContext))
            return 0;
        if (property == vpiConstantVariable && !routine) return 0;
    }
    if (property == vpiAllocScheme || property == vpiHasActual)
        if (const auto number = prefixedNumber(handle, property)) return number;
    // 37.3.7; no object holds what a definition only describes.
    if (property == vpiAllocScheme && !object->info.name.empty() &&
        (variableType(kind) || kind == vpiArrayVar || kind == vpiNamedEvent ||
         kind == vpiNamedEventArray))
        return object->info.automatic ? vpiAutomaticScheme : vpiOtherScheme;
    // 37.3.8: what a routine declares has a value only in a frame of it.
    if (property == vpiHasActual && object->kind != Kind::Argument && !object->info.name.empty() &&
        (variableType(kind) || kind == vpiArrayVar || kind == vpiNamedEvent ||
         kind == vpiNamedEventArray))
        return int(object->holder() != 0 || !object->info.automatic);
    if (property == vpiSoft && object->kind == Kind::Model &&
        (kind == vpiOperation || kind == vpiDistribution))
        return 0;
    if (!netType(kind) && kind != vpiNetBit && kind != vpiNetArray) return std::nullopt;
    switch (property) {
        case vpiNetType:
        case vpiResolvedNetType:
        case vpiNetDeclAssign:
        case vpiImplicitDecl:
        case vpiExplicitScalared:
        case vpiExplicitVectored:
        case vpiStrength0:
        case vpiStrength1:
        case vpiChargeStrength: break;
        default: return std::nullopt;
    }
    // A part of a net has what its declaration gives the net.
    if (property == vpiResolvedNetType) {
        // 37.16, detail 12.
        const auto at = info(handle);
        const auto whole = at.structure && !at.structure->members.empty()
                               ? at.structure->members.front()
                               : nullptr;
        const auto type = whole ? get(whole)->info.netType : at.netType;
        if (at.interconnect.is() && (type == 0 || type == vpiNettypeNet))
            if (const auto net = simulated(handle); net && net != handle)
                return modelUsual(net, property);
        return type == 0 || (type == vpiNettypeNet && !at.interconnect.is())
                   ? modelUsual(handle, vpiNetType)
                   : std::optional(type);
    }
    for (auto at = handle; at;) {
        const auto* part = get(at);
        if (const auto number = modelNumber(*part, property)) {
            // 37.16, detail 11.
            if (*number == vpiNettypeNet && at != handle && nettypePart(handle, *part))
                return vpiNettypeNetSelect;
            return number;
        }
        at = part->parent;
    }
    if (property == vpiNetType) return vpiWire;
    return property == vpiStrength0 || property == vpiStrength1 || property == vpiChargeStrength
               ? vpiUndefined
               : 0;
}
}  // namespace kirimasim::kernel
