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
#include <utility>
#include <vector>

#include "lowerer.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/PortSymbols.h"

namespace kirimasim::front {

std::optional<std::vector<sir::SlotRange>> Lowerer::staticNetBits(const ast::Expression& expression,
                                                                  bool netsOnly) {
    const auto& type = *expression.type;
    if (!type.isIntegral() || (netsOnly && !type.isFourState()) || type.isUnpackedArray())
        return std::nullopt;
    const auto width = type.getBitWidth();
    const auto sameType = [&](const ast::Type& other) {
        return other.isIntegral() && other.getBitWidth() == width &&
               other.isSigned() == type.isSigned() && other.isFourState() == type.isFourState();
    };
    if (expression.kind == ast::ExpressionKind::Conversion) {
        const auto& conversion = expression.as<ast::ConversionExpression>();
        if (!conversion.isImplicit() || !sameType(*conversion.operand().type)) return std::nullopt;
        return staticNetBits(conversion.operand(), netsOnly);
    }
    if (expression.kind == ast::ExpressionKind::Concatenation) {
        const auto operands = expression.as<ast::ConcatenationExpression>().operands();
        std::vector<sir::SlotRange> result;
        for (auto it = operands.rbegin(); it != operands.rend(); ++it) {
            auto bits = staticNetBits(**it, netsOnly);
            if (!bits) return std::nullopt;
            result.insert(result.end(), bits->begin(), bits->end());
        }
        if (result.size() != width) return std::nullopt;
        return result;
    }
    if (const auto access = arrayAccess(expression)) {
        // A complete fixed-array element names the same physical bits as
        // its leaf slot. Preserve the source view's declaration-order
        // ordinal before canonicalizing the slot (array/port contracts).
        const auto* symbol = namedSymbol(*access->base);
        if (symbol == nullptr || !inSlot(*symbol) ||
            (netsOnly && symbol->kind != ast::SymbolKind::Net) ||
            symbol->kind == ast::SymbolKind::ClockVar)
            return std::nullopt;
        const auto found = slots_.find(symbol);
        if (found == slots_.end()) return std::nullopt;
        const auto& view = design_.slot(found->second);
        if (access->indices.size() != view.dims.size() || view.type.width != width)
            return std::nullopt;
        std::uint64_t ordinal = 0;
        for (std::size_t i = 0; i < view.dims.size(); ++i) {
            const auto index = constInt(*access->indices[i]);
            const auto dim = view.dims[i];
            if (!index || *index < std::min(dim.left, dim.right) ||
                *index > std::max(dim.left, dim.right))
                return std::nullopt;
            const auto extent = static_cast<std::uint64_t>(std::max(dim.left, dim.right)) -
                                static_cast<std::uint64_t>(std::min(dim.left, dim.right));
            const auto offset =
                dim.left <= dim.right
                    ? static_cast<std::uint64_t>(*index) - static_cast<std::uint64_t>(dim.left)
                    : static_cast<std::uint64_t>(dim.left) - static_cast<std::uint64_t>(*index);
            const auto limit = std::numeric_limits<std::uint32_t>::max();
            if (extent >= limit || ordinal > (limit - offset) / (extent + 1)) return std::nullopt;
            ordinal = ordinal * (extent + 1) + offset;
        }
        const auto slot = sir::physicalSlot(design_, found->second);
        std::vector<sir::SlotRange> result;
        result.reserve(width);
        for (std::uint32_t bit = 0; bit < width; ++bit)
            result.push_back({slot, static_cast<std::uint32_t>(ordinal), 1, bit, 1});
        return result;
    }
    const ast::Expression* value = nullptr;
    std::optional<std::int64_t> first, last;
    if (expression.kind == ast::ExpressionKind::ElementSelect) {
        const auto& select = expression.as<ast::ElementSelectExpression>();
        value = &select.value();
        first = last = constInt(select.selector());
    } else if (expression.kind == ast::ExpressionKind::RangeSelect) {
        const auto& select = expression.as<ast::RangeSelectExpression>();
        value = &select.value();
        first = constInt(select.left());
        last = constInt(select.right());
        if (!first || !last || value->type->isUnpackedArray()) return std::nullopt;
        const auto range = value->type->getFixedRange();
        if (*first < range.lower() || *first > range.upper()) return std::nullopt;
        if (select.getSelectionKind() != ast::RangeSelectionKind::Simple) {
            if (*last <= 0 || *last > range.width()) return std::nullopt;
            last = select.getSelectionKind() == ast::RangeSelectionKind::IndexedUp
                       ? *first + *last - 1
                       : *first - *last + 1;
        }
    }
    if (value != nullptr) {
        if (!first || !last || !value->type->isIntegral() || value->type->isUnpackedArray())
            return std::nullopt;
        const auto range = value->type->getFixedRange();
        if (*first < range.lower() || *first > range.upper() || *last < range.lower() ||
            *last > range.upper())
            return std::nullopt;
        const auto position = [&](std::int64_t index) {
            return range.left >= range.right ? index - range.right : range.right - index;
        };
        const auto unit = value->type->getBitWidth() / range.width();
        const auto offset =
            static_cast<std::uint64_t>(std::min(position(*first), position(*last))) * unit;
        auto bits = staticNetBits(*value, netsOnly);
        if (!bits || offset > bits->size() || width > bits->size() - offset) return std::nullopt;
        return std::vector<sir::SlotRange>(bits->begin() + static_cast<std::ptrdiff_t>(offset),
                                           bits->begin() +
                                               static_cast<std::ptrdiff_t>(offset + width));
    }
    const auto* symbol = namedSymbol(expression);
    if (symbol == nullptr || !inSlot(*symbol) ||
        (netsOnly && symbol->kind != ast::SymbolKind::Net) ||
        symbol->kind == ast::SymbolKind::ClockVar)
        return std::nullopt;
    const auto found = slots_.find(symbol);
    if (found == slots_.end()) return std::nullopt;
    const auto slot = sir::physicalSlot(design_, found->second);
    const auto& storage = design_.slot(slot);
    if (!storage.dims.empty() || storage.type.width != width) return std::nullopt;
    std::vector<sir::SlotRange> result;
    result.reserve(width);
    for (std::uint32_t bit = 0; bit < width; ++bit)
        result.push_back({slot, 0, 1, bit, 1});
    return result;
}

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
    for (const auto& [slot, drivers] : writes) {
        for (std::size_t i = 0; i < drivers.size(); ++i)
            for (std::size_t j = i + 1; j < drivers.size(); ++j)
                if (drivers[i].first != drivers[j].first &&
                    sir::overlaps(design_.slot(slot), drivers[i].second, drivers[j].second))
                    needs.insert(slot);
    }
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
        /// (inner bit, outer bit), from the least significant bit.
        std::vector<std::pair<sir::SlotRange, sir::SlotRange>> pairs;
        bool active = false;
        bool driven = false;  ///< A load port with a driver inside.
    };
    // P6 M6 step 4: the bits that something drives besides a load port's
    // own carrier: a continuous assignment, a gate or pull, a port out of an
    // instance, a MOS switch, a passive switch, an alias. A load port joins
    // its net only for a driver inside (the SDF proposal's section 8).
    std::set<sir::ProcessId> loadCarriers;
    for (const auto& port : netPortCandidates_)
        if (port.load != nullptr) loadCarriers.insert(port.carrier);
    std::set<NetBit> driven;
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
        return driven.contains({sir::physicalSlot(design_, bit.slot), 0, bit.lsb});
    };
    std::vector<Candidate> candidates;
    for (const auto& port : netPortCandidates_) {
        // An inout connection joins bits whatever the types of its two sides
        // (23.3.3, N7); slang binds it as the left side of an assignment, so
        // it comes with no conversion. lowerPorts gives a directed port here
        // only when its two sides have one type (its `converting`).
        const bool inout = port.inout != nullptr;
        const ast::Expression* outerExpr = port.outer;
        const auto reject = [&] {
            if (inout) report(port.inout->location, "inout port");
        };
        const auto eligibleKind = [](sir::SlotKind kind) {
            return kind != sir::SlotKind::Var && kind != sir::SlotKind::Uwire;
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
            const auto inner = sir::physicalSlot(design_, port.inner);
            const auto& slot = design_.slot(inner);
            // Uwire root-count legality and the force-observable views of
            // directed ports keep their existing boundaries. Other kinds
            // share the per-bit merge rule.
            // A load port's net inside is a net of its own (makeLoadPoints),
            // forced or not.
            if (!slot.dims.empty() || !sir::isIntegral(slot.type) || !sir::isFourState(slot.type) ||
                !eligibleKind(slot.kind) ||
                (!inout && port.load == nullptr && forced.contains(inner))) {
                reject();
                continue;
            }
            for (std::uint32_t bit = 0; bit < slot.type.width; ++bit)
                innerBits.push_back({inner, 0, 1, bit, 1});
        }
        // A forced bit of an inout connection publishes its force and passes
        // the force on as a strong root (MOS/port contract 5), as the nets
        // of a switch do. A directed port to or from a net with a delay of
        // its own is a continuous assignment (O13); an inout connection
        // joins the net's private net (delayNets, O16).
        const auto refused = [&](const sir::SlotRange& at) {
            return !eligibleKind(design_.slot(at.slot).kind) ||
                   (!inout && ((port.load == nullptr && forced.contains(at.slot)) ||
                               delayed.contains(at.slot)));
        };
        auto bits = staticNetBits(*outerExpr);
        if (!bits || (!inout && bits->size() != innerBits.size()) ||
            std::ranges::any_of(*bits, refused) || std::ranges::any_of(innerBits, refused)) {
            reject();
            continue;
        }
        // Bits pair from the least significant end; the wider side's bits
        // with no partner stay unjoined (23.3.3.8 ends there, N7).
        Candidate candidate{&port, {}};
        const auto paired = std::min(innerBits.size(), bits->size());
        candidate.pairs.reserve(paired);
        for (std::size_t bit = 0; bit < paired; ++bit)
            candidate.pairs.emplace_back(innerBits[bit], (*bits)[bit]);
        candidates.push_back(std::move(candidate));
    }
    // A load port with a driver inside drives the net outside it, and an
    // inout port each side from the other, up through the hierarchy.
    for (bool grew = true; grew;) {
        grew = false;
        for (auto& candidate : candidates) {
            const bool load = candidate.port->load != nullptr;
            if (!load && candidate.port->inout == nullptr) continue;
            if (load && candidate.driven) continue;
            const bool any = std::ranges::any_of(candidate.pairs, [&](const auto& pair) {
                return isDriven(pair.first) || (!load && isDriven(pair.second));
            });
            if (!any) continue;
            if (load) candidate.driven = true;
            for (const auto& [inner, outer] : candidate.pairs) {
                if (drive(outer)) grew = true;
                if (!load && drive(inner)) grew = true;
            }
            if (load) grew = true;
        }
    }
    // A load port that joins is a port collapsed as any (23.3.3.7), and a
    // force on its net is not supported, as on a collapsed port's.
    for (const auto& candidate : candidates)
        if (candidate.driven && std::ranges::any_of(candidate.pairs, [&](const auto& pair) {
                return forced.contains(pair.first.slot) || forced.contains(pair.second.slot);
            }))
            report(candidate.port->load->location,
                   "assign or force of a net connected through a port");
    bool changed;
    do {
        changed = false;
        for (auto& candidate : candidates) {
            if (candidate.active) continue;
            // A load port joins only for a driver inside (makeLoadPoints).
            if (candidate.port->load != nullptr
                    ? !candidate.driven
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
            }
            changed = true;
        }
    } while (changed);

    // Identity connectivity collapses net kinds per physical bit, not per
    // packed slot. Keep one implicit driver for each collapsed component;
    // distinct tran components still retain their independent origins.
    std::map<NetBit, std::size_t> ids;
    std::vector<NetBit> keys;
    std::vector<std::size_t> parents;
    std::vector<sir::SlotKind> kinds;
    const auto node = [&](NetBit key) {
        const auto [entry, inserted] = ids.try_emplace(key, keys.size());
        if (inserted) {
            parents.push_back(keys.size());
            kinds.push_back(design_.slot(std::get<0>(key)).kind);
            keys.push_back(key);
        }
        return entry->second;
    };
    const auto find = [&](std::size_t id) {
        auto root = id;
        while (parents[root] != root)
            root = parents[root];
        while (parents[id] != id) {
            const auto next = parents[id];
            parents[id] = root;
            id = next;
        }
        return root;
    };
    // One identity join of two bits: the inner or first one's kind meets
    // the outer or second one's (Table 23-1). A trireg bit keeps its own
    // node when its connection is not collapsed (P6 M5 proposal section 2):
    // it takes no part in the merge, and the merged kind does not reach it.
    const auto unite = [&](NetBit first, NetBit second) {
        const auto a = find(node(first));
        const auto b = find(node(second));
        if (a == b) return;
        if (kinds[b] == sir::SlotKind::Trireg)
            kinds[b] = kinds[a];
        else if (kinds[a] != sir::SlotKind::Trireg)
            kinds[b] = mergeNetKinds(kinds[a], kinds[b]);
        parents[a] = b;
    };
    std::set<sir::ProcessId> carriers;
    for (const auto& candidate : candidates) {
        if (!candidate.active) continue;
        if (candidate.port->carrier != sir::kNone) carriers.insert(candidate.port->carrier);
        for (const auto& [inner, outer] : candidate.pairs)
            unite({inner.slot, inner.firstElem, inner.lsb},
                  {outer.slot, outer.firstElem, outer.lsb});
    }
    for (const AliasJoin* join : aliases)
        if (std::ranges::find(forcedAliases, join->loc) == forcedAliases.end())
            unite({join->first.slot, join->first.firstElem, join->first.lsb},
                  {join->second.slot, join->second.firstElem, join->second.lsb});
    std::vector<bool> written(keys.size(), false);
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const auto [slot, element, bit] = keys[i];
        const auto found = writes.find(slot);
        if (found == writes.end()) continue;
        for (const auto& [process, range] : found->second)
            if (!carriers.contains(process) &&
                sir::overlaps(design_.slot(slot), range, {slot, element, 1, bit, 1}))
                written[find(i)] = true;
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
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const auto root = find(i);
        const auto kind = ownKind(i) == sir::SlotKind::Trireg ? sir::SlotKind::Trireg : kinds[root];
        portBits_.emplace(keys[i], PortBit{kind, i == owners[root], written[root]});
    }
    for (const auto& candidate : candidates) {
        if (!candidate.active) continue;
        const auto& port = *candidate.port;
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
    for (const auto& candidate : candidates)
        if (candidate.port->load != nullptr)
            loads.push_back({candidate.port, candidate.pairs, candidate.active});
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
    // P6 M6 step 4 (32.4.4, the SDF proposal's section 8): a load port with
    // a driver inside was joined to the net outside as any port is; each
    // bit of another is a load point. Its carrier becomes a relay that
    // publishes the value and strength of the net outside them all, which
    // the kernel delays once SDF writes the load point (Scheduler::
    // writeLoadPoint). A load point inside another takes its delays until it
    // is written itself; its own delays count from the net's sources, so
    // its relay reads the same bit.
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
        const auto& type = symbol.internalSymbol->as<ast::ValueSymbol>().getType();
        const auto range = type.getFixedRange();
        auto& relay = design_.process(port.carrier);
        relay.numTemps = 0;
        relay.triggers.clear();
        relay.writes.clear();
        relay.drives.clear();
        relay.strengthTriggers.clear();
        relay.blocks.clear();
        relay.blocks.emplace_back();
        auto& code = relay.blocks[0].instrs;
        std::vector<sir::SlotRange> sources;
        for (std::size_t k = 0; k < bits.pairs.size(); ++k) {
            const auto& [inner, outer] = bits.pairs[k];
            const auto way = climb(key(outer));
            const auto [slot, element, lsb] = way.root;
            const sir::SlotRange source{slot, element, 0, lsb, 1};
            sources.push_back(source);
            relay.strengthTriggers.push_back(source);
            strengthNets_.try_emplace(slot, port.loc);
            const auto value = sir::TempId{relay.numTemps++};
            code.push_back({sir::Op::StrengthLoad,
                            sir::strengthType(1),
                            value,
                            {sir::Operand::slot(slot, lsb, 1)},
                            port.loc});
            code.push_back({sir::Op::StrengthDrive,
                            sir::voidType(),
                            sir::kNone,
                            {sir::Operand::strengthOrigin(sir::kNone), sir::Operand::temp(value)},
                            port.loc});
            PendingLoadPoint pending;
            auto& row = pending.row;
            row.instance = port.instance;
            row.port = std::string(symbol.name);
            const auto offset = static_cast<std::int64_t>(k);
            row.index = range.left >= range.right ? range.right + offset : range.right - offset;
            row.load = {inner.slot, inner.firstElem, 0, inner.lsb, 1};
            row.relay = port.carrier;
            row.pulseReject = pulses_.reject;
            row.pulseError = pulses_.error;
            row.onDetect = pulses_.onDetect.value_or(false);
            row.showCancelled = pulses_.showCancelled.value_or(false);
            row.loc = port.loc;
            pending.source = source;
            pending.depth = way.depth;
            pending.position = static_cast<std::uint32_t>(k);
            pointOf[key(inner)] = loadRows_.size();
            parents.push_back(way.parent);
            loadRows_.push_back(std::move(pending));
        }
        code.push_back({sir::Op::Ret, sir::voidType(), sir::kNone, {}, port.loc});
        // The net inside, not a module path's view of it.
        const auto inner = sir::physicalSlot(design_, port.inner);
        strengthNets_.try_emplace(inner, port.loc);
        netPorts_.erase(port.carrier);
        pathRelays_[port.carrier] = {sources.front().slot, inner, port.loc, false, sources};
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
        for (const ast::Symbol* port : instance->body.getPortList()) {
            const auto* ps = port->as_if<ast::PortSymbol>();
            if (ps == nullptr || ps->internalSymbol == nullptr ||
                ps->internalSymbol->kind != ast::SymbolKind::Net)
                continue;
            const auto direction =
                ps->direction == ast::ArgumentDirection::In      ? sir::TerminalDirection::Input
                : ps->direction == ast::ArgumentDirection::Out   ? sir::TerminalDirection::Output
                : ps->direction == ast::ArgumentDirection::InOut ? sir::TerminalDirection::InOut
                                                                 : sir::TerminalDirection::None;
            if (direction != sir::TerminalDirection::None)
                name(id, ps->internalSymbol->as<ast::ValueSymbol>(), ps->name, direction);
        }
    }
    for (auto& net : design_.interconnectNets)
        std::ranges::sort(net.names, [](const auto& a, const auto& b) {
            return std::tuple{a.instance.index(), a.name, a.index, a.direction} <
                   std::tuple{b.instance.index(), b.name, b.index, b.direction};
        });
    // A relay's origins follow one another from its first (finishStrengthNets).
    std::map<sir::ProcessId, std::uint32_t> firstOrigin;
    for (std::uint32_t i = 0; i < design_.strengthOrigins.size(); ++i)
        if (const auto owner = design_.strengthOrigins[i].owner; owner != sir::kNone)
            firstOrigin.try_emplace(owner, i);
    for (const auto i : order) {
        auto row = loadRows_[i].row;
        const auto& source = loadRows_[i].source;
        row.net = netOf.at({source.slot, source.firstElem, source.lsb});
        if (row.parent != sir::kNoLoadPoint) row.parent = place[row.parent];
        row.origin = sir::StrengthOriginId{firstOrigin.at(row.relay) + loadRows_[i].position};
        design_.loadPoints.push_back(std::move(row));
    }
    loadRows_.clear();
}

}  // namespace kirimasim::front
