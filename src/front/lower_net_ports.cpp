// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Strength-preserving static partial ports (approved MOS/port contract 4).
// Ordinary directed value connections remain unchanged unless their nets
// need physical strength connectivity. Identity edges import physical roots,
// never the resolved value of the opposite port.
#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

#include "kirimasim/sir/module_path.h"
#include "lowerer.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/PortSymbols.h"

namespace kirimasim::front {
namespace {
/// Whether two processes write one bit of the net. The ranges are taken in
/// the order of their elements and bits and compared only with those before
/// them that can still reach them, as a netlist can drive each bit of a wide
/// vector on its own.
bool severalDrivers(const sir::Slot& slot,
                    const std::vector<std::pair<sir::ProcessId, sir::SlotRange>>& drivers) {
    std::vector<std::size_t> order(drivers.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::sort(order, {}, [&](std::size_t i) {
        return std::tuple(drivers[i].second.firstElem, drivers[i].second.lsb, i);
    });
    const auto elements = sir::elementCount(slot);
    std::vector<std::size_t> open;
    for (const auto i : order) {
        const auto& [process, range] = drivers[i];
        std::erase_if(open, [&](std::size_t j) {
            const auto& before = drivers[j].second;
            const auto end = before.endElem(elements);
            return end <= range.firstElem || (end <= std::uint64_t{range.firstElem} + 1 &&
                                              before.endBit(slot.type.width) <= range.lsb);
        });
        for (const auto j : open)
            if (drivers[j].first != process && sir::overlaps(slot, drivers[j].second, range))
                return true;
        open.push_back(i);
    }
    return false;
}
}  // namespace

namespace {
/// The place of an index in a range, from its left bound.
std::uint32_t ordinalIn(const slang::ConstantRange& range, std::int64_t index) {
    return static_cast<std::uint32_t>(range.left <= range.right ? index - range.left
                                                                : range.left - index);
}
}  // namespace

std::optional<Lowerer::StaticPlace> Lowerer::staticPlace(const ast::Symbol& symbol, bool netsOnly) {
    if (!inSlot(symbol) || (netsOnly && symbol.kind != ast::SymbolKind::Net) ||
        symbol.kind == ast::SymbolKind::ClockVar)
        return std::nullopt;
    const auto whole = structSlots_.find(&symbol);
    if (whole != structSlots_.end()) return StaticPlace{whole->second, {}};
    const auto found = slots_.find(&symbol);
    if (found == slots_.end()) return std::nullopt;
    return StaticPlace{found->second, {}};
}

std::optional<Lowerer::StaticPlace> Lowerer::staticPlace(const ast::Expression& e, bool netsOnly) {
    // Whole storage, chosen by constant indices: a variable or a net, an
    // element of an unpacked array of it, a member of an unpacked structure.
    if (e.kind == ast::ExpressionKind::ElementSelect) {
        const auto& select = e.as<ast::ElementSelectExpression>();
        const auto& array = select.value().type->getCanonicalType();
        if (array.kind != ast::SymbolKind::FixedSizeUnpackedArrayType) return std::nullopt;
        auto place = staticPlace(select.value(), netsOnly);
        const auto index = constInt(select.selector());
        const auto range = array.getFixedRange();
        if (!place || !index || *index < range.lower() || *index > range.upper())
            return std::nullopt;
        place->elements.push_back(ordinalIn(range, *index));
        return place;
    }
    if (e.kind == ast::ExpressionKind::MemberAccess) {
        const auto& access = e.as<ast::MemberAccessExpression>();
        const auto& type = *access.value().type;
        const auto* field = access.member.as_if<ast::FieldSymbol>();
        const auto record = recordOf(type);
        if (field == nullptr || isOverlay(type) || !record) return std::nullopt;
        auto place = staticPlace(access.value(), netsOnly);
        if (place) place->first = sir::SlotId{place->first.index() + leafOffset(*record, *field)};
        return place;
    }
    const auto* symbol = namedSymbol(e);
    return symbol == nullptr ? std::nullopt : staticPlace(*symbol, netsOnly);
}

bool Lowerer::placeBits(const ast::Type& type, StaticPlace& place,
                        std::vector<sir::SlotRange>& bits, std::uint64_t first,
                        std::uint64_t count) {
    // Element by element and member by member as declared, each value from
    // its least significant bit: nets of equivalent types pair in this order.
    const auto& t = type.getCanonicalType();
    if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        const auto count = t.getFixedRange().width();
        for (std::uint32_t k = 0; k < count; ++k) {
            place.elements.push_back(k);
            const bool made = placeBits(*t.getArrayElementType(), place, bits);
            place.elements.pop_back();
            if (!made) return false;
        }
        return true;
    }
    if (const auto record = recordOf(t); record && !isOverlay(t)) {
        if (record->tag() != nullptr) return false;
        const auto start = place.first;
        for (const auto& part : record->parts()) {
            place.first = sir::SlotId{start.index() + leafOffset(*record, *part.field)};
            if (!placeBits(part.getType(), place, bits)) return false;
        }
        place.first = start;
        return true;
    }
    // The ordinal in declaration order of the source's view, before the
    // slot is made canonical (array/port contracts).
    const auto& view = design_.slot(place.first);
    if (!sir::isIntegral(view.type) || place.elements.size() != view.dims.size()) return false;
    std::uint64_t ordinal = 0;
    for (std::size_t k = 0; k < view.dims.size(); ++k) {
        const auto dim = view.dims[k];
        const auto extent = static_cast<std::uint64_t>(std::max(dim.left, dim.right)) -
                            static_cast<std::uint64_t>(std::min(dim.left, dim.right)) + 1;
        if (place.elements[k] >= extent) return false;
        ordinal = ordinal * extent + place.elements[k];
        if (ordinal > std::numeric_limits<std::uint32_t>::max()) return false;
    }
    const auto slot = sir::physicalSlot(design_, place.first);
    const std::uint64_t width = view.type.width;
    if (first > width || (count != kAllBits && count > width - first)) return false;
    const auto end = count == kAllBits ? width : first + count;
    for (auto bit = first; bit < end; ++bit)
        bits.push_back(
            {slot, static_cast<std::uint32_t>(ordinal), 1, static_cast<std::uint32_t>(bit), 1});
    return true;
}

std::optional<std::vector<sir::SlotRange>> Lowerer::staticNetBits(const ast::Expression& expression,
                                                                  bool netsOnly) {
    return staticNetBits(expression, netsOnly, 0, kAllBits);
}

std::optional<std::vector<sir::SlotRange>> Lowerer::staticNetBits(const ast::Expression& expression,
                                                                  bool netsOnly,
                                                                  std::uint64_t first,
                                                                  std::uint64_t count) {
    const auto& type = *expression.type;
    const bool integral = type.isIntegral();
    if (integral ? netsOnly && !type.isFourState() : !isAggregate(type) && !isOverlay(type))
        return std::nullopt;
    const std::uint64_t width = integral ? type.getBitWidth() : 0;
    if (integral) {
        if (first > width) return std::nullopt;
        if (count == kAllBits) count = width - first;
        if (count > width - first) return std::nullopt;
    }
    const auto chosen =
        [&](const std::vector<sir::SlotRange>& bits) -> std::optional<std::vector<sir::SlotRange>> {
        if (first > bits.size()) return std::nullopt;
        const auto length = count == kAllBits ? bits.size() - first : count;
        if (length > bits.size() - first) return std::nullopt;
        const auto from = bits.begin() + static_cast<std::ptrdiff_t>(first);
        return std::vector<sir::SlotRange>(from, from + static_cast<std::ptrdiff_t>(length));
    };
    const auto sameType = [&](const ast::Type& other) {
        if (!integral) return other.isMatching(type);
        return other.isIntegral() && other.getBitWidth() == width &&
               other.isSigned() == type.isSigned() && other.isFourState() == type.isFourState();
    };
    if (expression.kind == ast::ExpressionKind::Conversion) {
        const auto& conversion = expression.as<ast::ConversionExpression>();
        if (!conversion.isImplicit() || !sameType(*conversion.operand().type)) return std::nullopt;
        return staticNetBits(conversion.operand(), netsOnly, first, count);
    }
    std::vector<sir::SlotRange> result;
    // A concatenation, or a pattern of lvalues, names the bits of its parts
    // in order (netLvalueParts): from the left in unpacked types.
    if (auto parts = netLvalueParts(expression); !parts.empty()) {
        if (integral) std::ranges::reverse(parts);
        for (const auto* part : parts) {
            const auto bits = staticNetBits(*part, netsOnly);
            if (!bits) return std::nullopt;
            result.insert(result.end(), bits->begin(), bits->end());
        }
        if (integral && result.size() != width) return std::nullopt;
        return chosen(result);
    }
    if (auto place = staticPlace(expression, netsOnly)) {
        if (!integral) return placeBits(type, *place, result) ? chosen(result) : std::nullopt;
        if (design_.slot(place->first).type.width != width ||
            !placeBits(type, *place, result, first, count))
            return std::nullopt;
        return result;
    }
    const ast::Expression* value = nullptr;
    std::optional<std::int64_t> left, right;
    if (expression.kind == ast::ExpressionKind::MemberAccess) {
        // A member of a packed structure or union, or of what an untagged
        // union holds, whose bits have this order (SIR_SPEC.md 4.5).
        const auto& access = expression.as<ast::MemberAccessExpression>();
        const auto* field = access.member.as_if<ast::FieldSymbol>();
        if (field == nullptr) return std::nullopt;
        const auto& around = *access.value().type;
        const auto at = around.isIntegral() ? field->bitOffset : overlaidStart(*field, around);
        const std::uint64_t size = overlaidBits(type);
        if (first > size) return std::nullopt;
        const auto length = count == kAllBits ? size - first : count;
        if (length > size - first) return std::nullopt;
        return staticNetBits(access.value(), netsOnly, at + first, length);
    }
    if (expression.kind == ast::ExpressionKind::ElementSelect) {
        const auto& select = expression.as<ast::ElementSelectExpression>();
        value = &select.value();
        left = right = constInt(select.selector());
    } else if (expression.kind == ast::ExpressionKind::RangeSelect) {
        const auto& select = expression.as<ast::RangeSelectExpression>();
        value = &select.value();
        left = constInt(select.left());
        right = constInt(select.right());
        if (left && right && select.getSelectionKind() != ast::RangeSelectionKind::Simple) {
            const auto range = value->type->getFixedRange();
            if (*left < range.lower() || *left > range.upper() || *right <= 0 ||
                *right > range.width())
                return std::nullopt;
            right = select.getSelectionKind() == ast::RangeSelectionKind::IndexedUp
                        ? *left + *right - 1
                        : *left - *right + 1;
        }
    }
    if (value == nullptr || !left || !right || !value->type->hasFixedRange()) return std::nullopt;
    const auto range = value->type->getFixedRange();
    if (*left < range.lower() || *left > range.upper() || *right < range.lower() ||
        *right > range.upper())
        return std::nullopt;
    // From the least significant bit of a vector, from the left element of
    // an unpacked array.
    const auto position = [&](std::int64_t index) {
        const std::uint64_t ordinal = ordinalIn(range, index);
        return value->type->isIntegral() ? range.width() - 1 - ordinal : ordinal;
    };
    const auto [low, high] = std::minmax({position(*left), position(*right)});
    if (value->type->isIntegral()) {
        // Only the selected bits are listed: a netlist can select each bit of
        // a wide vector on its own.
        const std::uint64_t unit = value->type->getBitWidth() / range.width();
        const auto size = (high - low + 1) * unit;
        if (first > size) return std::nullopt;
        const auto length = count == kAllBits ? size - first : count;
        if (length > size - first) return std::nullopt;
        return staticNetBits(*value, netsOnly, low * unit + first, length);
    }
    const auto bits = staticNetBits(*value, netsOnly);
    if (!bits) return std::nullopt;
    const auto unit = bits->size() / range.width();
    return chosen({bits->begin() + static_cast<std::ptrdiff_t>(low * unit),
                   bits->begin() + static_cast<std::ptrdiff_t>((high + 1) * unit)});
}

namespace {
/// Whether the bits of nets are of a wire or a tri still with the bits that
/// ports make one with them (23.3.3.7).
class PlainBits {
public:
    explicit PlainBits(const sir::Design& design) : design_(design) {}
    void meet(const sir::SlotRange& inner, const sir::SlotRange& outer) {
        const auto a = root(node(inner)), b = root(node(outer));
        if (a == b) return;
        nodes_[b].plain = nodes_[a].plain && nodes_[b].plain;
        nodes_[a].up = b;
    }
    [[nodiscard]] bool has(const sir::SlotRange& bit) {
        const auto at = place(bit);
        const auto known = ids_.find(at);
        return known == ids_.end() ? plain(at) : nodes_[root(known->second)].plain;
    }

private:
    using Bit = std::tuple<sir::SlotId, std::uint32_t, std::uint32_t>;
    struct Node {
        std::size_t up;
        bool plain;
    };
    const sir::Design& design_;
    std::map<Bit, std::size_t> ids_;
    std::vector<Node> nodes_;

    [[nodiscard]] Bit place(const sir::SlotRange& bit) const {
        return {sir::physicalSlot(design_, bit.slot), bit.firstElem, bit.lsb};
    }
    [[nodiscard]] bool plain(const Bit& at) const {
        const auto kind = design_.slot(std::get<0>(at)).kind;
        return kind == sir::SlotKind::Wire || kind == sir::SlotKind::Tri;
    }
    std::size_t node(const sir::SlotRange& bit) {
        const auto at = place(bit);
        const auto [entry, added] = ids_.try_emplace(at, nodes_.size());
        if (added) nodes_.push_back({nodes_.size(), plain(at)});
        return entry->second;
    }
    std::size_t root(std::size_t id) {
        while (nodes_[id].up != id)
            id = nodes_[id].up = nodes_[nodes_[id].up].up;
        return id;
    }
};
}  // namespace

void Lowerer::connectPartialNetPorts() {
    if (netPortCandidates_.empty() && aliasJoins_.empty()) return;
    std::map<sir::SlotId, std::vector<std::pair<sir::ProcessId, sir::SlotRange>>> writes;
    for (std::uint32_t i = 0; i < design_.processes.size(); ++i) {
        const auto& process = design_.processes[i];
        if (process.kind != sir::ProcessKind::Cont) continue;
        for (const auto& source : process.writes) {
            const auto range = sir::physicalRange(design_, source);
            writes[range.slot].push_back({sir::ProcessId{i}, range});
        }
    }
    std::set<sir::SlotId> needs;
    for (const auto& [slot, drivers] : writes)
        if (severalDrivers(design_.slot(slot), drivers)) needs.insert(slot);
    for (const auto& [slot, location] : strengthNets_) {
        (void)location;
        needs.insert(slot);
    }
    for (std::uint32_t s = 0; s < design_.slots.size(); ++s) {
        const auto kind = design_.slots[s].kind;
        if (kind == sir::SlotKind::Tri0 || kind == sir::SlotKind::Tri1 ||
            kind == sir::SlotKind::Supply0 || kind == sir::SlotKind::Supply1)
            needs.insert(sir::physicalSlot(design_, sir::SlotId{s}));
    }
    // A net with a delay of its own is joined by its private net
    // (delayNets), which a force on the net does not reach (O16).
    std::set<sir::SlotId> delayed;
    for (const auto& net : delayedNets_)
        delayed.insert(sir::physicalSlot(design_, net.slot));
    std::set<sir::SlotId> forced;
    for (std::uint32_t s = 0; s < design_.slots.size(); ++s)
        if (const auto at = sir::physicalSlot(design_, sir::SlotId{s});
            (design_.slots[s].flags & sir::kForceTarget) != 0 && !delayed.contains(at))
            forced.insert(at);
    // What C code may force is kept apart as well (--public).
    auto apart = forced;
    if (isPublic_)
        for (const auto& name : design_.names)
            if (const auto at = sir::physicalSlot(design_, name.slot);
                !delayed.contains(at) && isPublic_(name.path))
                apart.insert(at);
    // The bits that alias statements join are the same physical bits
    // (10.11). A force on one of them would override the drivers of all of
    // them, which an identity edge does not do (MOS/port contract 5), so a
    // forced net joined by parts stays unsupported.
    std::vector<const AliasJoin*> aliases;
    std::vector<slang::SourceLocation> forcedAliases;
    for (const auto& join : aliasJoins_) {
        if (forced.contains(join.first.slot) || forced.contains(join.second.slot)) {
            if (std::ranges::find(forcedAliases, join.loc) == forcedAliases.end()) {
                forcedAliases.push_back(join.loc);
                report(join.loc, "an alias of parts of a forced net");
            }
            continue;
        }
        aliases.push_back(&join);
    }
    struct Candidate {
        const NetPortCandidate* port;
        bool load = false;  ///< Of a port that may be a load point.
        /// (inner bit, outer bit), from the least significant bit.
        std::vector<std::pair<sir::SlotRange, sir::SlotRange>> pairs;
        bool active = false;
        bool against = false;  ///< Something drives a net that a directed port gives its value to.
        bool joined = false;   ///< A port that was to be a load point and is one net instead.
        bool oneWay = false;   ///< A directed port that nothing drives against its direction.
        bool relay = false;    ///< A directed port that a force keeps apart.
    };
    // P6 M6 step 4: the bits that something drives besides a load port's
    // own carrier: a continuous assignment, a gate or pull, a port out of an
    // instance, a MOS switch, a passive switch, an alias. A load port joins
    // its net only for a driver inside (the SDF proposal's section 8).
    std::set<sir::ProcessId> loadCarriers;
    for (const auto& port : netPortCandidates_)
        if (port.load != nullptr) loadCarriers.insert(port.carrier);
    std::set<NetBit> driven, back;
    const auto drive = [&](const sir::SlotRange& range) {
        const auto slot = sir::physicalSlot(design_, range.slot);
        const auto& storage = design_.slot(slot);
        if (!storage.dims.empty() || !sir::isIntegral(storage.type)) return false;
        const auto first = range.width == 0 ? 0 : range.lsb;
        const auto last = range.width == 0 ? storage.type.width : range.lsb + range.width;
        bool grew = false;
        for (auto bit = first; bit < last; ++bit)
            grew = driven.insert({slot, 0, bit}).second || grew;
        return grew;
    };
    const auto bitAt = [&](const sir::SlotRange& bit) {
        return NetBit{sir::physicalSlot(design_, bit.slot), bit.firstElem, bit.lsb};
    };
    for (const auto& [slot, drivers] : writes)
        for (const auto& [process, range] : drivers)
            if (!loadCarriers.contains(process)) drive(range);
    for (const auto& [process, output] : mosOutputs_)
        drive(output.target);
    for (const auto& connection : passiveConnections_) {
        drive(connection.first);
        drive(connection.second);
    }
    for (const auto& join : aliasJoins_) {
        drive(join.first);
        drive(join.second);
    }
    for (const auto& [process, relay] : pathRelays_)
        drive({relay.target, 0, 0, 0, 0});
    const auto isDriven = [&](const sir::SlotRange& bit) {
        return driven.contains(bitAt(bit)) || back.contains(bitAt(bit));
    };
    // Whether something else than a port's carrier drives a bit that the
    // port carries a value to: the port is then one of both directions
    // (23.3.3.1).
    std::set<sir::SlotId> connected;
    for (const auto& [process, output] : mosOutputs_)
        connected.insert(sir::physicalSlot(design_, output.target.slot));
    for (const auto& connection : passiveConnections_)
        for (const auto& end : {connection.first, connection.second})
            connected.insert(sir::physicalSlot(design_, end.slot));
    for (const auto& [process, relay] : pathRelays_)
        connected.insert(sir::physicalSlot(design_, relay.target));
    const auto drivenBeside = [&](const sir::SlotRange& bit, sir::ProcessId carrier) {
        if (connected.contains(bit.slot)) return true;
        const auto found = writes.find(bit.slot);
        if (found == writes.end()) return false;
        const auto& net = design_.slot(bit.slot);
        return std::ranges::any_of(found->second, [&](const auto& write) {
            const auto& range = write.second;
            return write.first != carrier && range.firstElem <= bit.firstElem &&
                   bit.firstElem < range.endElem(sir::elementCount(net)) && range.lsb <= bit.lsb &&
                   bit.lsb < range.endBit(net.type.width);
        });
    };
    std::vector<Candidate> candidates;
    const bool loadPorts = !loadCarriers.empty();
    // A force on a net of another directed port shows after the port and not
    // before it (SCHEDULER_SPEC.md 14.4): the port carries the value and its
    // strength one way, and joins nothing.
    const auto settleDirection = [&](Candidate& candidate) {
        const auto& port = *candidate.port;
        candidate.oneWay =
            port.inout == nullptr && !candidate.load && !candidate.against &&
            (port.load == nullptr || port.load->direction == ast::ArgumentDirection::In);
        candidate.relay =
            candidate.oneWay && std::ranges::any_of(candidate.pairs, [&](const auto& pair) {
                return apart.contains(pair.first.slot) || apart.contains(pair.second.slot);
            });
    };
    for (const auto& port : netPortCandidates_) {
        // An inout connection joins bits whatever the types of its two sides
        // (23.3.3, N7); slang binds it as the left side of an assignment, so
        // it comes with no conversion. lowerPorts gives a directed port here
        // only when its two sides have one type (its `converting`).
        const bool inout = port.inout != nullptr;
        const ast::Expression* outerExpr = port.outer;
        const auto reject = [&] {
            // Without the join nothing carries a value out of the port, also
            // of one that was to be a load point.
            const auto* joins = inout ? port.inout : port.load;
            if (joins != nullptr && joins->direction == ast::ArgumentDirection::InOut)
                report(joins->location, "inout port");
        };
        const auto eligibleKind = [](sir::SlotKind kind) {
            return kind != sir::SlotKind::Var && kind != sir::SlotKind::Uwire &&
                   kind != sir::SlotKind::Nettype;
        };
        std::vector<sir::SlotRange> innerBits;
        if (port.innerExpr != nullptr) {
            auto bits = staticNetBits(*port.innerExpr);
            if (!bits) {
                reject();
                continue;
            }
            innerBits = std::move(*bits);
        } else {
            auto place = staticPlace(*port.innerNet, true);
            if (!place || !placeBits(port.innerNet->getType(), *place, innerBits)) {
                reject();
                continue;
            }
        }
        // A forced bit of an inout connection publishes its force and passes
        // the force on as a strong root (MOS/port contract 5), as the nets
        // of a switch do. A directed port to or from a net with a delay of
        // its own is a continuous assignment (O13); an inout connection
        // joins the net's private net (delayNets, O16).
        // Uwire root-count legality keeps its existing boundary. Other kinds
        // share the per-bit merge rule. A load port's net inside is a net of
        // its own (makeLoadPoints), forced or not.
        const auto refused = [&](const sir::SlotRange& at) {
            const auto& slot = design_.slot(at.slot);
            return !eligibleKind(slot.kind) || !sir::isFourState(slot.type) ||
                   (!inout && delayed.contains(at.slot));
        };
        auto bits = staticNetBits(*outerExpr);
        if (!bits || (!inout && bits->size() != innerBits.size()) ||
            std::ranges::any_of(*bits, refused) || std::ranges::any_of(innerBits, refused)) {
            reject();
            continue;
        }
        // Bits pair from the least significant end; the wider side's bits
        // with no partner stay unjoined (23.3.3.8 ends there, N7).
        Candidate candidate{&port, port.load != nullptr, {}};
        const auto paired = std::min(innerBits.size(), bits->size());
        candidate.pairs.reserve(paired);
        for (std::size_t bit = 0; bit < paired; ++bit)
            candidate.pairs.emplace_back(innerBits[bit], (*bits)[bit]);
        if (!inout && !candidate.load)
            candidate.against = std::ranges::any_of(candidate.pairs, [&](const auto& pair) {
                return drivenBeside(port.output ? pair.second : pair.first, port.carrier);
            });
        candidates.push_back(std::move(candidate));
    }
    // What drives a port against its direction drives the net on the other
    // side too, up through the hierarchy: a load port with a driver inside
    // the net outside it, and an inout port each side from the other.
    std::vector<Candidate*> left;
    left.reserve(candidates.size());
    for (auto& candidate : candidates)
        left.push_back(&candidate);
    const auto against = [&](const Candidate& candidate) {
        const auto& port = *candidate.port;
        return candidate.against || std::ranges::any_of(candidate.pairs, [&](const auto& pair) {
                   if (port.inout != nullptr) return isDriven(pair.first) || isDriven(pair.second);
                   if (candidate.load) return isDriven(pair.first);
                   return back.contains(bitAt(port.output ? pair.second : pair.first));
               });
    };
    for (bool grew = true; grew;) {
        grew = std::erase_if(left, [&](Candidate* candidate) {
                   if (!against(*candidate)) return false;
                   candidate->against = true;
                   const auto& port = *candidate->port;
                   for (const auto& [inner, outer] : candidate->pairs) {
                       if (port.inout != nullptr || !port.output) back.insert(bitAt(outer));
                       if (port.inout != nullptr || port.output) back.insert(bitAt(inner));
                   }
                   return true;
               }) != 0;
    }
    for (auto& candidate : candidates) {
        candidate.joined = candidate.load && candidate.against;
        settleDirection(candidate);
    }
    // Nor is a load port a load point where the net inside has become a net
    // of another kind, by a port that is one net with it (23.3.3.7): the kind
    // is that of the net outside too. The ports that are one net are those
    // that would be with no load point between them and the nets that need it.
    PlainBits plainBits(design_);
    if (loadPorts) {
        auto reached = needs;
        left.clear();
        for (auto& candidate : candidates)
            left.push_back(&candidate);
        for (bool grew = true; grew;) {
            grew = false;
            std::erase_if(left, [&](const Candidate* candidate) {
                const auto* port = candidate->port;
                const bool both = port->inout != nullptr ||
                                  (port->load != nullptr &&
                                   port->load->direction == ast::ArgumentDirection::InOut);
                if (!both && std::ranges::none_of(candidate->pairs, [&](const auto& pair) {
                        return reached.contains(pair.first.slot) ||
                               reached.contains(pair.second.slot);
                    }))
                    return false;
                for (const auto& [inner, outer] : candidate->pairs) {
                    reached.insert(inner.slot);
                    reached.insert(outer.slot);
                    if (!candidate->load) plainBits.meet(inner, outer);
                }
                grew = true;
                return true;
            });
        }
    }
    // A force may keep such a port apart as it does any other.
    const auto takesKind = [&](Candidate& candidate) {
        if (!candidate.load || candidate.joined ||
            std::ranges::all_of(candidate.pairs,
                                [&](const auto& pair) { return plainBits.has(pair.first); }))
            return false;
        candidate.load = false;
        settleDirection(candidate);
        candidate.load = candidate.joined = !candidate.relay;
        for (const auto& [inner, outer] : candidate.pairs)
            plainBits.meet(inner, outer);
        return true;
    };
    bool changed;
    do {
        changed = false;
        for (auto& candidate : candidates)
            changed = takesKind(candidate) || changed;
        for (auto& candidate : candidates) {
            if (candidate.active) continue;
            // A load port joins only for a driver inside (makeLoadPoints).
            if (candidate.load ? !candidate.joined
                               : candidate.port->inout == nullptr &&
                                     std::ranges::none_of(candidate.pairs, [&](const auto& pair) {
                                         return needs.contains(pair.first.slot) ||
                                                needs.contains(pair.second.slot);
                                     }))
                continue;
            candidate.active = true;
            for (const auto& [inner, outer] : candidate.pairs) {
                needs.insert(inner.slot);
                needs.insert(outer.slot);
                if (candidate.port->load != nullptr) plainBits.meet(inner, outer);
            }
            changed = true;
        }
    } while (changed);

    // Identity connectivity collapses net kinds per physical bit, not per
    // packed slot. Keep one implicit driver for each collapsed component;
    // distinct tran components still retain their independent origins.
    struct Joined {
        std::vector<std::size_t> parents;
        std::vector<sir::SlotKind> kinds;
        std::size_t find(std::size_t id) {
            auto root = id;
            while (parents[root] != root)
                root = parents[root];
            while (parents[id] != id) {
                const auto next = parents[id];
                parents[id] = root;
                id = next;
            }
            return root;
        }
        void unite(std::size_t first, std::size_t second) {
            const auto a = find(first);
            const auto b = find(second);
            if (a == b) return;
            if (kinds[b] == sir::SlotKind::Trireg)
                kinds[b] = kinds[a];
            else if (kinds[a] != sir::SlotKind::Trireg)
                kinds[b] = mergeNetKinds(kinds[a], kinds[b]);
            parents[a] = b;
        }
    };
    std::map<NetBit, std::size_t> ids;
    std::vector<NetBit> keys;
    Joined nets;   // The bits that are one net.
    Joined alike;  // These and those on both sides of a port that is kept apart.
    const auto node = [&](NetBit key) {
        const auto [entry, inserted] = ids.try_emplace(key, keys.size());
        if (inserted) {
            for (auto* joined : {&nets, &alike}) {
                joined->parents.push_back(keys.size());
                joined->kinds.push_back(design_.slot(std::get<0>(key)).kind);
            }
            keys.push_back(key);
        }
        return entry->second;
    };
    const auto find = [&](std::size_t id) { return nets.find(id); };
    // One identity join of two bits: the inner or first one's kind meets
    // the outer or second one's (Table 23-1). A trireg bit keeps its own
    // node when its connection is not collapsed (P6 M5 proposal section 2):
    // it takes no part in the merge, and the merged kind does not reach it.
    const auto unite = [&](NetBit first, NetBit second) {
        const auto a = node(first);
        const auto b = node(second);
        nets.unite(a, b);
        alike.unite(a, b);
    };
    const auto bitOf = [](const sir::SlotRange& at) {
        return NetBit{at.slot, at.firstElem, at.lsb};
    };
    /// The bits on both sides of ports that are kept apart: the one that gives
    /// the value and the one that takes it.
    std::vector<std::pair<std::size_t, std::size_t>> apartBits;
    std::set<sir::ProcessId> carriers;
    for (const auto& candidate : candidates) {
        if (!candidate.active) continue;
        if (candidate.relay) {
            for (const auto& [inner, outer] : candidate.pairs) {
                const auto a = node(bitOf(inner));
                const auto b = node(bitOf(outer));
                alike.unite(a, b);
                apartBits.emplace_back(candidate.port->output ? a : b,
                                       candidate.port->output ? b : a);
            }
            continue;
        }
        if (candidate.port->carrier != sir::kNone) carriers.insert(candidate.port->carrier);
        if (candidate.oneWay)
            for (const auto& [inner, outer] : candidate.pairs)
                partsThroughPorts_.insert(candidate.port->output ? outer.slot : inner.slot);
        for (const auto& [inner, outer] : candidate.pairs)
            unite(bitOf(inner), bitOf(outer));
    }
    for (const AliasJoin* join : aliases)
        if (std::ranges::find(forcedAliases, join->loc) == forcedAliases.end())
            unite(bitOf(join->first), bitOf(join->second));
    // The bits in a range follow one another in ids, element by element.
    std::vector<bool> written(keys.size(), false);
    for (const auto& [slot, drivers] : writes) {
        const auto& storage = design_.slot(slot);
        const auto elements = sir::elementCount(storage);
        for (const auto& [process, range] : drivers) {
            if (carriers.contains(process)) continue;
            auto at = ids.lower_bound({slot, range.firstElem, range.lsb});
            while (at != ids.end()) {
                const auto [net, element, bit] = at->first;
                if (net != slot || element >= range.endElem(elements)) break;
                if (bit < range.lsb) {
                    at = ids.lower_bound({slot, element, range.lsb});
                } else if (bit < range.endBit(storage.type.width)) {
                    written[find(at->second)] = true;
                    ++at;
                } else {
                    if (element == std::numeric_limits<std::uint32_t>::max()) break;
                    at = ids.lower_bound({slot, element + 1, range.lsb});
                }
            }
        }
    }
    // The root owns the component's implicit drivers (pulls and supplies),
    // unless it is a trireg bit, whose node is its own: then the first other
    // bit does.
    const auto ownKind = [&](std::size_t i) { return design_.slot(std::get<0>(keys[i])).kind; };
    std::vector<std::size_t> owners(keys.size());
    for (std::size_t i = 0; i < keys.size(); ++i)
        owners[i] = i;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const auto root = find(i);
        if (owners[root] == root && ownKind(root) == sir::SlotKind::Trireg &&
            ownKind(i) != sir::SlotKind::Trireg)
            owners[root] = i;
    }
    // As settleNetKinds does for whole nets.
    std::vector<bool> own(keys.size(), false);
    for (std::size_t i = 0; i < keys.size(); ++i)
        own[find(i)] = own[find(i)] || hasOwnValue(ownKind(i));
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& [from, to] : apartBits)
            if (own[find(to)] && !own[find(from)]) {
                own[find(from)] = true;
                grew = true;
            }
    }
    // The value of its own shows where the net before the port gives z, and
    // hides nothing else that is forced on that net: a supply is a pull here.
    std::vector<bool> after(keys.size(), false);
    for (const auto& [from, to] : apartBits)
        after[find(to)] = true;
    const auto behind = [](sir::SlotKind kind) {
        return kind == sir::SlotKind::Supply0   ? sir::SlotKind::Tri0
               : kind == sir::SlotKind::Supply1 ? sir::SlotKind::Tri1
                                                : kind;
    };
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const auto root = find(i);
        const auto given = alike.kinds[alike.find(i)];
        auto kind = ownKind(i) == sir::SlotKind::Trireg ? sir::SlotKind::Trireg
                    : hasOwnValue(given) && !own[root]  ? nets.kinds[root]
                                                        : given;
        if (after[root]) kind = behind(kind);
        portBits_.emplace(keys[i], PortBit{kind, i == owners[root], written[root]});
    }
    for (const auto& candidate : candidates) {
        if (!candidate.active) continue;
        const auto& port = *candidate.port;
        if (candidate.relay) {
            // Pairs of the net that gives the value and the one that takes it.
            auto bits = candidate.pairs;
            if (!port.output)
                for (auto& [inner, outer] : bits)
                    std::swap(inner, outer);
            relayPort(port.carrier, bits, port.loc);
            continue;
        }
        if (port.carrier != sir::kNone) {
            auto& carrier = design_.process(port.carrier);
            carrier.numTemps = 0;
            carrier.triggers.clear();
            carrier.writes.clear();
            carrier.drives.clear();
            carrier.blocks.clear();
            carrier.blocks.emplace_back();
            carrier.blocks.back().instrs.push_back(
                {sir::Op::Ret, sir::voidType(), sir::kNone, {}, port.loc});
            netPorts_.erase(port.carrier);
        }
        for (const auto& [inner, outer] : candidate.pairs) {
            strengthNets_.try_emplace(inner.slot, port.loc);
            strengthNets_.try_emplace(outer.slot, port.loc);
            if (inner.slot == outer.slot && inner.firstElem == outer.firstElem &&
                inner.lsb == outer.lsb)
                continue;
            passiveConnections_.push_back({inner, outer, sir::StrengthEdgeKind::Identity,
                                           sir::ProcessId{sir::kNone}, false, port.loc});
        }
    }
    std::vector<LoadPortBits> loads;
    for (const auto& candidate : candidates) {
        if (candidate.load) loads.push_back({candidate.port, candidate.pairs, candidate.active});
        // A port's two sides are bits of one net (23.3.3), whether it is
        // collapsed, joined or carried; a load point's are the net and
        // its load (finishLoadPoints).
        if (!candidate.load || candidate.active)
            for (const auto& [inner, outer] : candidate.pairs)
                portLinks_.emplace_back(
                    NetBit{sir::physicalSlot(design_, inner.slot), inner.firstElem, inner.lsb},
                    NetBit{sir::physicalSlot(design_, outer.slot), outer.firstElem, outer.lsb});
    }
    makeLoadPoints(loads);
    for (const AliasJoin* join : aliases) {
        if (std::ranges::find(forcedAliases, join->loc) != forcedAliases.end()) continue;
        const auto where = loc(join->loc);
        strengthNets_.try_emplace(join->first.slot, where);
        strengthNets_.try_emplace(join->second.slot, where);
        if (join->first.slot == join->second.slot &&
            join->first.firstElem == join->second.firstElem && join->first.lsb == join->second.lsb)
            continue;
        PassiveConnection edge;
        edge.first = join->first;
        edge.second = join->second;
        edge.kind = sir::StrengthEdgeKind::Identity;
        edge.loc = where;
        passiveConnections_.push_back(edge);
    }
}

void Lowerer::makeLoadPoints(const std::vector<LoadPortBits>& ports) {
    // P6 M6 steps 4 and 5 (32.4.4, the SDF proposal's section 8): a load
    // port with a driver inside was joined to the net outside as any port
    // is; each bit of another is a load point. Its carrier is no process
    // now: the kernel publishes the net outside them all, or each of its
    // sources, on the bit (Scheduler::publishLoadPoints, finishLoadPoints)
    // and delays it once SDF writes the load point (Scheduler::
    // writeLoadPoint). A load point inside another takes its delays until
    // it is written itself; its own delays count from the net's sources, so
    // it publishes the same bit.
    const auto key = [](const sir::SlotRange& r) { return NetBit{r.slot, r.firstElem, r.lsb}; };
    std::map<NetBit, std::pair<NetBit, std::size_t>> outside;
    for (std::size_t i = 0; i < ports.size(); ++i)
        for (const auto& [inner, outer] : ports[i].pairs)
            outside[key(inner)] = {key(outer), i};
    // The bit outside them all, the nearest relayed load port's bit on the
    // way, and how many relayed load ports enclose the bit.
    struct Climb {
        NetBit root;
        std::optional<NetBit> parent;
        std::uint32_t depth = 0;
    };
    const auto climb = [&](NetBit bit) {
        Climb out{bit, std::nullopt, 0};
        for (auto up = outside.find(out.root); up != outside.end(); up = outside.find(out.root)) {
            if (!ports[up->second.second].joined) {
                if (!out.parent) out.parent = out.root;
                ++out.depth;
            }
            out.root = up->second.first;
            if (out.depth > outside.size()) break;  // a cycle would be malformed
        }
        return out;
    };
    for (const auto& [inner, up] : outside)
        loadRoots_[inner] = climb(inner).root;
    std::map<NetBit, std::size_t> pointOf;
    std::vector<std::optional<NetBit>> parents;
    for (const auto& bits : ports) {
        if (bits.joined) continue;
        const auto& port = *bits.port;
        const auto& symbol = *port.load;
        const auto& type = portSymbol(symbol)->as<ast::ValueSymbol>().getType();
        const auto range = type.getFixedRange();
        auto& carrier = design_.process(port.carrier);
        carrier.numTemps = 0;
        carrier.triggers.clear();
        carrier.writes.clear();
        carrier.drives.clear();
        carrier.strengthTriggers.clear();
        carrier.blocks.clear();
        carrier.blocks.emplace_back();
        carrier.blocks.back().instrs.push_back(
            {sir::Op::Ret, sir::voidType(), sir::kNone, {}, port.loc});
        std::vector<sir::SlotRange> sources;
        for (std::size_t k = 0; k < bits.pairs.size(); ++k) {
            const auto& [inner, outer] = bits.pairs[k];
            const auto way = climb(key(outer));
            const auto [slot, element, lsb] = way.root;
            const sir::SlotRange source{slot, element, 0, lsb, 1};
            sources.push_back(source);
            strengthNets_.try_emplace(slot, port.loc);
            PendingLoadPoint pending;
            auto& row = pending.row;
            row.instance = port.instance;
            row.port = std::string(symbol.name);
            const auto offset = static_cast<std::int64_t>(k);
            row.index = range.left >= range.right ? range.right + offset : range.right - offset;
            row.load = {inner.slot, inner.firstElem, 0, inner.lsb, 1};
            row.pulseReject = pulses_.reject;
            row.pulseError = pulses_.error;
            row.onDetect = pulses_.onDetect.value_or(false);
            row.showCancelled = pulses_.showCancelled.value_or(false);
            row.loc = port.loc;
            pending.source = source;
            pending.depth = way.depth;
            pointOf[key(inner)] = loadRows_.size();
            parents.push_back(way.parent);
            loadRows_.push_back(std::move(pending));
        }
        // The net inside, not a module path's view of it.
        const auto inner = sir::physicalSlot(design_, port.inner);
        strengthNets_.try_emplace(inner, port.loc);
        netPorts_.erase(port.carrier);
        loadRelays_.push_back({inner, std::move(sources), port.loc});
    }
    for (std::size_t i = 0; i < loadRows_.size(); ++i)
        if (const auto& parent = parents[i]; parent.has_value())
            loadRows_[i].row.parent = static_cast<std::uint32_t>(pointOf.at(*parent));
}

void Lowerer::finishLoadPoints() {
    if (loadRows_.empty() || numErrors_ != 0) return;
    // Enclosing load points come first (the verifier's order): by depth,
    // and in the order of their ports at each depth.
    std::vector<std::size_t> order(loadRows_.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
        return loadRows_[a].depth < loadRows_[b].depth;
    });
    std::vector<std::uint32_t> place(loadRows_.size());
    for (std::size_t i = 0; i < order.size(); ++i)
        place[order[i]] = static_cast<std::uint32_t>(i);
    // One interconnect net for each bit outside them all; its members are
    // that bit and the bits inside every load port on it.
    std::map<NetBit, std::uint32_t> netOf;
    for (const auto i : order) {
        const auto& source = loadRows_[i].source;
        const NetBit root{source.slot, source.firstElem, source.lsb};
        if (netOf.try_emplace(root, static_cast<std::uint32_t>(design_.interconnectNets.size()))
                .second)
            design_.interconnectNets.push_back({source, {}});
    }
    std::map<NetBit, std::uint32_t> member(netOf);
    for (const auto& [inner, root] : loadRoots_)
        if (const auto found = netOf.find(root); found != netOf.end())
            member[inner] = found->second;
    // P6 M8 step 2: the bits on the other side of a port that is not
    // collapsed (a select, a concatenation, a port of another kind) are
    // members too, at any depth, so that their names meet the net.
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& [inner, outer] : portLinks_) {
            const auto a = member.find(inner);
            const auto b = member.find(outer);
            if ((a == member.end()) == (b == member.end())) continue;
            const auto net = a != member.end() ? a->second : b->second;
            member.emplace(a != member.end() ? outer : inner, net);
            grew = true;
        }
    }
    const auto indexOf = [](const ast::Type& type, std::uint32_t bit) {
        const auto range = type.getFixedRange();
        const auto offset = static_cast<std::int64_t>(bit);
        return range.left >= range.right ? range.right + offset : range.right - offset;
    };
    // A name for each bit of a member: the nets declared in an instance's
    // body, and the ports of instances.
    const auto name = [&](sir::InstanceId instance, const ast::ValueSymbol& value,
                          std::string_view text, sir::TerminalDirection direction) {
        const auto found = slots_.find(&value);
        if (found == slots_.end()) return;
        const auto slot = sir::physicalSlot(design_, found->second);
        if (!design_.slot(slot).dims.empty() || !value.getType().isIntegral()) return;
        for (std::uint32_t bit = 0; bit < design_.slot(slot).type.width; ++bit)
            if (const auto net = member.find({slot, 0, bit}); net != member.end())
                design_.interconnectNets[net->second].names.push_back(
                    {instance, std::string(text), indexOf(value.getType(), bit), direction});
    };
    for (std::size_t i = 0; i < instanceSyms_.size(); ++i) {
        const auto* instance =
            instanceSyms_[i] != nullptr ? instanceSyms_[i]->as_if<ast::InstanceSymbol>() : nullptr;
        if (instance == nullptr) continue;
        const sir::InstanceId id{static_cast<std::uint32_t>(i)};
        for (const auto& net : instance->body.membersOfType<ast::NetSymbol>())
            name(id, net, net.name, sir::TerminalDirection::None);
        for (const auto* ps : connectedPorts(instance->body)) {
            const auto* internal = wholePortSymbol(*ps);
            if (internal == nullptr || internal->kind != ast::SymbolKind::Net) continue;
            const auto direction =
                ps->direction == ast::ArgumentDirection::In      ? sir::TerminalDirection::Input
                : ps->direction == ast::ArgumentDirection::Out   ? sir::TerminalDirection::Output
                : ps->direction == ast::ArgumentDirection::InOut ? sir::TerminalDirection::InOut
                                                                 : sir::TerminalDirection::None;
            if (direction != sir::TerminalDirection::None)
                name(id, internal->as<ast::ValueSymbol>(), ps->name, direction);
        }
    }
    for (auto& net : design_.interconnectNets)
        std::ranges::sort(net.names, [](const auto& a, const auto& b) {
            return std::tuple{a.instance.index(), a.name, a.index, a.direction} <
                   std::tuple{b.instance.index(), b.name, b.index, b.direction};
        });
    // P6 M6 step 5 (section 8, 32.4.4): the sources of each net, and, on a
    // net with several, the drivers behind each source apart.
    std::vector<std::vector<LoadGroup>> groups(design_.interconnectNets.size());
    for (std::uint32_t c = 0; c < design_.interconnectNets.size(); ++c)
        groups[c] = loadGroups(c);
    // One row for each bit, or for each source of a bit; enclosing load
    // points come first.
    std::vector<std::uint32_t> first(loadRows_.size());
    for (const auto i : order) {
        const auto& pending = loadRows_[i];
        const auto net =
            netOf.at({pending.source.slot, pending.source.firstElem, pending.source.lsb});
        first[i] = static_cast<std::uint32_t>(design_.loadPoints.size());
        const auto origin = loadOrigins_.at(
            {sir::physicalSlot(design_, pending.row.load.slot), pending.row.load.lsb});
        const auto& whole = std::vector<LoadGroup>{{sir::kWholeSource, {}}};
        const auto& rows = groups[net].empty() ? whole : groups[net];
        for (std::size_t g = 0; g < rows.size(); ++g) {
            auto row = pending.row;
            row.net = net;
            row.source = rows[g].source;
            row.drivers = rows[g].drivers;
            if (row.parent != sir::kNoLoadPoint)
                row.parent = first[row.parent] + static_cast<std::uint32_t>(g);
            if (g == 0) {
                row.origin = origin;
            } else {
                // One more origin of the bit, as it starts.
                row.origin = sir::StrengthOriginId{
                    static_cast<std::uint32_t>(design_.strengthOrigins.size())};
                auto copy = design_.strengthOrigins[origin.index()];
                design_.strengthOrigins.push_back(copy);
            }
            design_.loadPoints.push_back(std::move(row));
        }
    }
    loadRows_.clear();
}

std::vector<Lowerer::LoadGroup> Lowerer::loadGroups(std::uint32_t net) {
    // The sources of a net (32.4.4): the instances of its output and inout
    // ports, one with another inside it standing for that one. A source
    // port stands for the drivers behind it at any depth.
    const auto& names = design_.interconnectNets[net].names;
    const auto isSource = [](const sir::InterconnectName& n) {
        return n.direction == sir::TerminalDirection::Output ||
               n.direction == sir::TerminalDirection::InOut;
    };
    std::vector<sir::InstanceId> sources;
    for (const auto& n : names)
        if (isSource(n) && std::ranges::find(sources, n.instance) == sources.end())
            sources.push_back(n.instance);
    const auto innermost = [&](sir::InstanceId s) {
        return std::ranges::none_of(sources, [&](sir::InstanceId other) {
            return other != s && sir::insideInstance(design_, other, s);
        });
    };
    const auto count = static_cast<std::uint32_t>(std::ranges::count_if(sources, innermost));
    design_.interconnectNets[net].sources = count;
    if (count == 0) return {};
    // The bit outside them all, with the bits that ports not collapsed and
    // aliases join to it by identity edges, at any distance, is one net
    // (23.3.3, 10.11; P6 M8 step 2). Those nodes must be of wire or tri
    // nets, with no other edge, and driven by processes only: their drivers
    // then resolve together as on one node, so each source's can be told
    // apart. A component is no net: it holds every bit of a vector. (A net
    // with a delay of its own is no load point's: its ports stay out of
    // load points.)
    const auto& bit = design_.interconnectNets[net].bit;
    std::uint32_t root = UINT32_MAX;
    for (std::uint32_t n = 0; n < design_.strengthNodes.size(); ++n)
        if (const auto& at = design_.strengthNodes[n].target;
            at.slot == bit.slot && at.firstElem == bit.firstElem && at.lsb == bit.lsb)
            root = n;
    if (root == UINT32_MAX) return {};
    std::vector<std::uint8_t> joined(design_.strengthNodes.size(), 0);
    joined[root] = 1;
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& e : design_.strengthEdges)
            if (joined[e.first] != joined[e.second]) {
                joined[e.first] = joined[e.second] = 1;
                grew = true;
            }
    }
    const auto inside = [&](std::uint32_t n) { return joined[n] != 0; };
    for (std::uint32_t n = 0; n < design_.strengthNodes.size(); ++n)
        if (inside(n) && design_.strengthNodes[n].kind != sir::SlotKind::Wire &&
            design_.strengthNodes[n].kind != sir::SlotKind::Tri)
            return {};
    if (std::ranges::any_of(design_.strengthEdges, [&](const auto& e) {
            return inside(e.first) && e.kind != sir::StrengthEdgeKind::Identity;
        }))
        return {};
    // Each driver is behind the innermost source port around the process
    // that makes its value: its owner, or, for a net with several drivers,
    // the writer of the driver's own slot that its owner reads (resolveNets).
    std::map<sir::SlotId, sir::InstanceId> writerOf;
    for (std::uint32_t i = 0; i < design_.processes.size(); ++i)
        for (const auto& w : design_.processes[i].writes)
            if (design_.slot(w.slot).driverOf == bit.slot)
                writerOf.try_emplace(w.slot, design_.processes[i].instance);
    const auto instanceOf = [&](sir::StrengthOriginId id) -> std::optional<sir::InstanceId> {
        const auto& owner = design_.process(design_.strengthOrigins[id.index()].owner);
        // The slots each temp's value comes from.
        std::map<std::uint32_t, std::set<sir::SlotId>> from;
        std::optional<sir::InstanceId> found;
        bool several = false;
        for (const auto& block : owner.blocks)
            for (const auto& in : block.instrs) {
                std::set<sir::SlotId> slots;
                for (const auto& operand : in.operands)
                    if (operand.kind == sir::Operand::Kind::Slot)
                        slots.insert(sir::SlotId{operand.id});
                    else if (operand.kind == sir::Operand::Kind::Temp)
                        if (const auto f = from.find(operand.id); f != from.end())
                            slots.insert(f->second.begin(), f->second.end());
                if (in.result != sir::kNone) from[in.result.index()] = slots;
                if (in.op != sir::Op::StrengthDrive || in.operands.empty() ||
                    in.operands[0].kind != sir::Operand::Kind::StrengthOrigin ||
                    in.operands[0].id != id.index())
                    continue;
                for (const auto slot : slots)
                    if (const auto w = writerOf.find(slot); w != writerOf.end()) {
                        several = several || (found && *found != w->second);
                        found = w->second;
                    }
            }
        if (several) return std::nullopt;
        return found ? *found : owner.instance;
    };
    std::map<sir::InstanceId, std::vector<sir::StrengthOriginId>> behind;
    std::vector<sir::StrengthOriginId> rest;
    for (std::uint32_t o = 0; o < design_.strengthOrigins.size(); ++o) {
        const auto& origin = design_.strengthOrigins[o];
        if (!inside(origin.node)) continue;
        if (origin.kind != sir::StrengthOriginKind::Process) return {};
        const auto made = instanceOf(sir::StrengthOriginId{o});
        if (!made) return {};
        const auto at = *made;
        std::optional<sir::InstanceId> source;
        for (const auto s : sources)
            if (sir::insideInstance(design_, at, s) &&
                (!source || sir::insideInstance(design_, s, *source)))
                source = s;
        (source ? behind[*source] : rest).push_back(sir::StrengthOriginId{o});
    }
    // In the order of their names, the rest last; a source with no driver
    // on the bit publishes nothing and has no row.
    std::vector<LoadGroup> out;
    for (std::uint32_t k = 0; k < names.size(); ++k)
        if (isSource(names[k]))
            if (const auto found = behind.find(names[k].instance); found != behind.end()) {
                out.push_back({k, std::move(found->second)});
                behind.erase(found);
            }
    if (!rest.empty()) out.push_back({sir::kRestSource, std::move(rest)});
    // With one source, rows apart only when other drivers take PORT's
    // delay; with several, always.
    if (count == 1 && out.size() < 2) return {};
    return out;
}

}  // namespace kirimasim::front
