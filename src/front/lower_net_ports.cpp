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
        if (netsOnly && symbol->as<ast::NetSymbol>().getDelay() != nullptr) return std::nullopt;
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
    if (netsOnly && symbol->as<ast::NetSymbol>().getDelay() != nullptr) return std::nullopt;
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
    std::set<sir::SlotId> forced;
    for (std::uint32_t s = 0; s < design_.slots.size(); ++s)
        if ((design_.slots[s].flags & sir::kForceTarget) != 0)
            forced.insert(sir::physicalSlot(design_, sir::SlotId{s}));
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
    };
    std::vector<Candidate> candidates;
    for (const auto& port : netPortCandidates_) {
        // An inout connection joins bits whatever the types of its two sides
        // (23.3.3, N7); slang binds it as the left side of an assignment, so
        // it comes with no conversion. lowerPorts gives a directed port here
        // only when its two sides have one type (its `converting`).
        const bool inout = port.inout != nullptr;
        const ast::Expression* outerExpr = port.outer;
        // A net with a delay of its own (O13) keeps its port as a continuous
        // assignment (staticNetBits finds no bits of it); one joined both
        // ways, by an inout port, is P6 M5 step 5.
        const auto* outer = namedSymbol(*outerExpr);
        const bool delayedOuter = outer != nullptr && outer->kind == ast::SymbolKind::Net &&
                                  outer->as<ast::NetSymbol>().getDelay() != nullptr &&
                                  outer->as<ast::NetSymbol>().getInitializer() == nullptr;
        const auto reject = [&] {
            if (inout)
                report(port.inout->location,
                       delayedOuter ? "inout port of a net with a delay" : "inout port");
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
            if (!slot.dims.empty() || !sir::isIntegral(slot.type) || !sir::isFourState(slot.type) ||
                !eligibleKind(slot.kind) || (!inout && forced.contains(inner))) {
                reject();
                continue;
            }
            for (std::uint32_t bit = 0; bit < slot.type.width; ++bit)
                innerBits.push_back({inner, 0, 1, bit, 1});
        }
        // A forced bit of an inout connection publishes its force and passes
        // the force on as a strong root (MOS/port contract 5), as the nets
        // of a switch do.
        const auto refused = [&](const sir::SlotRange& at) {
            return !eligibleKind(design_.slot(at.slot).kind) ||
                   (!inout && forced.contains(at.slot));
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
    bool changed;
    do {
        changed = false;
        for (auto& candidate : candidates) {
            if (candidate.active) continue;
            if (candidate.port->inout == nullptr &&
                std::ranges::none_of(candidate.pairs, [&](const auto& pair) {
                    return needs.contains(pair.first.slot) || needs.contains(pair.second.slot);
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

}  // namespace kirimasim::front
