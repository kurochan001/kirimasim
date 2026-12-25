// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Nets of user-defined nettypes (6.6.7, 6.7.3, 23.3.3, 28.8; SIR_SPEC.md
// 3.6). Such a net is driven, resolved and read as a whole. Its storage is
// that of a variable of its data type. When it needs a resolution, each
// driver writes storage of its own, and one process gives the values of the
// drivers to the resolution function and writes the net.
#include <algorithm>
#include <cstdint>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "lowerer.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/PortSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/ast/types/NetType.h"

namespace kirimasim::front {

using sir::Operand;

bool isNettypeNet(const ast::Symbol& symbol) {
    return symbol.kind == ast::SymbolKind::Net &&
           symbol.as<ast::NetSymbol>().netType.netKind == ast::NetType::UserDefined;
}

namespace {

/// The type of the value that a net of a nettype holds; the unpacked
/// dimensions of a declaration around it make several nets.
const ast::Type& valueType(const ast::NetSymbol& net) { return net.netType.getDataType(); }

/// How many nets each unpacked dimension of the declaration has.
std::vector<std::uint32_t> netExtents(const ast::NetSymbol& net) {
    std::vector<std::uint32_t> extents;
    const ast::Type* type = &net.getType();
    while (!type->isMatching(valueType(net)) &&
           type->getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        extents.push_back(static_cast<std::uint32_t>(type->getFixedRange().width()));
        type = type->getArrayElementType();
    }
    return extents;
}

/// Sets that joins make one.
class Joined {
public:
    explicit Joined(std::size_t count) : parent_(count) {
        std::iota(parent_.begin(), parent_.end(), 0U);
    }
    std::uint32_t of(std::uint32_t at) {
        while (parent_[at] != at)
            at = parent_[at] = parent_[parent_[at]];
        return at;
    }
    /// The first member stands for the set.
    void join(std::uint32_t a, std::uint32_t b) {
        a = of(a);
        b = of(b);
        parent_[std::max(a, b)] = std::min(a, b);
    }

private:
    std::vector<std::uint32_t> parent_;
};

}  // namespace

// --- The nets ----------------------------------------------------------------

void Lowerer::noteNettypeNet(const ast::NetSymbol& net, sir::SlotId first, std::uint32_t leaves) {
    NettypeNet row;
    row.symbol = &net;
    row.first = first;
    row.leaves = leaves;
    row.instance = design_.slot(first).instance;
    row.extents = netExtents(net);
    row.firstNode = nettypeNodes_;
    for (const auto extent : row.extents)
        row.nodes *= extent;
    nettypeNodes_ += row.nodes;
    nettypeOfSlot_.emplace(first, static_cast<std::uint32_t>(nettypeNets_.size()));
    nettypeNets_.push_back(std::move(row));
}

const Lowerer::NettypeNet& Lowerer::nettypeNet(const ast::NetSymbol& net,
                                               slang::SourceLocation sl) {
    const auto first =
        recordElement(net.getType()).has_value() ? structSlots(net, sl) : slotOf(net, sl);
    return nettypeNets_[nettypeOfSlot_.at(first)];
}

std::optional<std::vector<std::uint32_t>> Lowerer::nettypeNodes(const ast::Expression& e) {
    // The nets that an expression names whole, in order from the left.
    if (e.kind == ast::ExpressionKind::Conversion) {
        const auto& conversion = e.as<ast::ConversionExpression>();
        if (!conversion.isImplicit() || !conversion.operand().type->isMatching(*e.type))
            return std::nullopt;
        return nettypeNodes(conversion.operand());
    }
    const bool element = e.kind == ast::ExpressionKind::ElementSelect;
    if (element || e.kind == ast::ExpressionKind::RangeSelect) {
        const auto& value = element ? e.as<ast::ElementSelectExpression>().value()
                                    : e.as<ast::RangeSelectExpression>().value();
        const auto* root = value.getSymbolReference();
        if (root == nullptr || !isNettypeNet(*root) ||
            value.type->isMatching(valueType(root->as<ast::NetSymbol>())) ||
            !value.type->isUnpackedArray())
            return std::nullopt;
        auto nets = nettypeNodes(value);
        if (!nets) return std::nullopt;
        const auto range = value.type->getFixedRange();
        std::optional<std::int64_t> first, last;
        if (element) {
            first = last = constInt(e.as<ast::ElementSelectExpression>().selector());
        } else {
            const auto& select = e.as<ast::RangeSelectExpression>();
            first = constInt(select.left());
            last = constInt(select.right());
            if (first && last && select.getSelectionKind() != ast::RangeSelectionKind::Simple)
                last = select.getSelectionKind() == ast::RangeSelectionKind::IndexedUp
                           ? *first + *last - 1
                           : *first - *last + 1;
        }
        const auto inside = [&](std::int64_t at) {
            return at >= range.lower() && at <= range.upper();
        };
        if (!first || !last || !inside(*first) || !inside(*last)) return std::nullopt;
        const auto position = [&](std::int64_t index) {
            return static_cast<std::size_t>(range.left <= range.right ? index - range.left
                                                                      : range.left - index);
        };
        const auto chunk = nets->size() / static_cast<std::size_t>(range.width());
        const auto from = std::min(position(*first), position(*last)) * chunk;
        const auto to = (std::max(position(*first), position(*last)) + 1) * chunk;
        return std::vector<std::uint32_t>(nets->begin() + static_cast<std::ptrdiff_t>(from),
                                          nets->begin() + static_cast<std::ptrdiff_t>(to));
    }
    const auto* symbol = namedSymbol(e);
    if (symbol == nullptr || !isNettypeNet(*symbol)) return std::nullopt;
    const auto& net = nettypeNet(symbol->as<ast::NetSymbol>(), e.sourceRange.start());
    std::vector<std::uint32_t> all(net.nodes);
    std::iota(all.begin(), all.end(), net.firstNode);
    return all;
}

std::optional<sir::SlotRange> Lowerer::nettypeBits(std::uint32_t node) const {
    const auto net = std::ranges::find_if(nettypeNets_, [&](const NettypeNet& at) {
        return node >= at.firstNode && node - at.firstNode < at.nodes;
    });
    if (net == nettypeNets_.end() || net->leaves != 1) return std::nullopt;
    const auto& slot = design_.slot(net->first);
    const auto width = sir::numberWidth(slot.type);
    if (width == 0 || sir::elementCount(slot) != net->nodes) return std::nullopt;
    return sir::SlotRange{net->first, node - net->firstNode, 1, 0, width};
}

bool Lowerer::wholeNettype(const ast::Expression& e) {
    const auto nets = nettypeNodes(e);
    return nets && nets->size() == 1 && !isAggregate(*e.type);
}

// --- What joins nets ---------------------------------------------------------

bool Lowerer::shareNettype(const ast::NetSymbol& net, const ast::NetSymbol& with,
                           slang::SourceLocation sl) {
    // Two whole nets that a port or an alias makes one share its storage
    // (23.3.3, 10.11); arrays with other bounds are joined net by net.
    if (slots_.contains(&net) || structSlots_.contains(&net) ||
        !net.getType().isMatching(with.getType()))
        return false;
    const auto& shared = nettypeNet(with, sl);
    const auto path = net.getHierarchicalPath();
    if (recordElement(net.getType()).has_value()) {
        structSlots_.emplace(&net, shared.first);
        std::vector<Leaf> leaves;
        structLeaves(net.getType(), "", leaves);
        for (std::uint32_t k = 0; k < leaves.size(); ++k)
            design_.names.push_back({path + leaves[k].path, sir::SlotId{shared.first.index() + k}});
    } else {
        slots_.emplace(&net, shared.first);
        design_.names.push_back({path, shared.first});
    }
    return true;
}

void Lowerer::joinNettypes(std::span<const std::uint32_t> a, std::span<const std::uint32_t> b,
                           slang::SourceLocation sl) {
    for (std::size_t k = 0; k < a.size() && k < b.size(); ++k)
        nettypeJoins_.push_back({a[k], b[k], sir::SlotId{sir::kNone}, sl});
}

bool Lowerer::joinNettypePort(const ast::PortSymbol& port, const ast::Expression& outer) {
    // 23.3.3: with nets of matching nettypes on both sides, the two are one
    // net. With one on a side alone the connection is an assignment.
    std::optional<std::vector<std::uint32_t>> inner;
    if (const auto* expression = port.getInternalExpr())
        inner = nettypeNodes(*expression);
    else if (port.internalSymbol != nullptr && isNettypeNet(*port.internalSymbol)) {
        const auto& net = nettypeNet(port.internalSymbol->as<ast::NetSymbol>(), port.location);
        inner.emplace(net.nodes);
        std::iota(inner->begin(), inner->end(), net.firstNode);
    }
    if (!inner) return false;
    const auto outside = nettypeNodes(*outputPlace(&outer));
    if (!outside) return false;
    if (outside->size() != inner->size())
        unsupported(outer.sourceRange.start(), "a port of nets of a nettype of another size");
    joinNettypes(*inner, *outside, outer.sourceRange.start());
    return true;
}

bool Lowerer::aliasNettypes(const ast::NetAliasSymbol& alias) {
    const auto refs = alias.getNetReferences();
    const ast::NetSymbol* first = nullptr;
    std::vector<std::vector<std::uint32_t>> members;
    for (const auto* ref : refs) {
        const auto* symbol = ref->getSymbolReference();
        if (symbol == nullptr || !isNettypeNet(*symbol)) return false;
        // slang checks that the members have one nettype (10.11).
        const auto* whole = namedSymbol(*ref);
        if (whole != nullptr && first != nullptr &&
            shareNettype(whole->as<ast::NetSymbol>(), *first, alias.location))
            continue;
        if (whole != nullptr && first == nullptr) first = &whole->as<ast::NetSymbol>();
        auto nets = nettypeNodes(*ref);
        if (!nets || (!members.empty() && nets->size() != members.front().size()))
            unsupported(alias.location, "an alias of parts of nets of a nettype");
        members.push_back(std::move(*nets));
    }
    for (std::size_t k = 1; k < members.size(); ++k)
        joinNettypes(members.front(), members[k], alias.location);
    return true;
}

bool Lowerer::joinNettypeSwitch(const ast::PrimitiveInstanceSymbol& gate, const std::string& name,
                                std::optional<bool> onAt) {
    // tran, tranif0 and tranif1 between nets of one nettype (28.8): there
    // are no strengths, and an x or z control turns the switch off.
    const auto conns = gate.getPortConnections();
    const auto sl = gate.location;
    const auto a = nettypeNodes(*outputPlace(conns[0]));
    const auto b = nettypeNodes(*outputPlace(conns[1]));
    if (!a && !b) return false;
    if (!a || !b || a->size() != 1 || b->size() != 1)
        unsupported(sl, "a switch between these nets of a nettype");
    if (!onAt) {
        joinNettypes(*a, *b, sl);
        return true;
    }
    sir::Slot flag;
    flag.name = name + ".$on";
    flag.type = sir::u2(1);
    flag.instance = instance_;
    const auto on = static_cast<sir::SlotId>(design_.slots.size());
    design_.slots.push_back(std::move(flag));
    lowerCont(
        name, sl, gate,
        [&] {
            const auto bit = sir::u4(1);
            const Val control = coerce(lowerExpr(*conns[2]), bit, sl);
            storePlace(
                placeOfSlot(on),
                emit(sir::Op::Ceq, sir::u2(1), {control.op, constant(bit, *onAt ? 1 : 0).op}, sl),
                false, sl);
        },
        {6, 6}, gate.getDelay());
    nettypeJoins_.push_back({a->front(), b->front(), on, sl});
    return true;
}

// --- Delays ------------------------------------------------------------------

bool Lowerer::writesNettype(const Stores& stores) const {
    // slang allows one delay for such a net (10.3.3); a gate with several
    // keeps them.
    if (!b_.delays || stores.empty()) return false;
    const auto& delays = *b_.delays;
    return sir::sameConstant(design_, delays[0].op.asConst(), delays[1].op.asConst()) &&
           sir::sameConstant(design_, delays[0].op.asConst(), delays[2].op.asConst()) &&
           std::ranges::all_of(stores, [&](const auto& store) {
               const Place& p = store.first;
               return p.home == Place::Home::Slot &&
                      (p.kind == Place::Kind::Slot ||
                       (p.kind == Place::Kind::Element && p.elem.has_value())) &&
                      design_.slot(p.slot).kind == sir::SlotKind::Nettype;
           });
}

void Lowerer::driveWhole(const Stores& stores, slang::SourceLocation sl) {
    std::vector<Operand> ops;
    for (const auto& [place, value] : stores) {
        Operand target = Operand::slot(place.slot);
        if (place.elem) {
            target.firstElem = *place.elem;
            target.numElems = 1;
        }
        ops.push_back(target);
        ops.push_back(coerce(value, place.type, sl).op);
        if (ops.size() == 2 && b_.delays) ops.push_back(b_.delays->front().op);
        noteWrite(rangeOf(place));
    }
    emitVoid(sir::Op::DriveWholeDelay, std::move(ops), sl);
}

// --- The resolution ----------------------------------------------------------

Lowerer::Storage Lowerer::nettypeStorage(const NettypeNet& net, sir::SlotId first,
                                         std::uint32_t node, slang::SourceLocation sl) {
    Storage at;
    at.slot = first;
    std::uint32_t rest = net.nodes, index = node - net.firstNode;
    for (const auto extent : net.extents) {
        rest /= extent;
        at = nthAt(std::move(at), index / rest, sl);
        index %= rest;
    }
    return at;
}

std::vector<Lowerer::NettypeDriver> Lowerer::nettypeDrivers() const {
    std::map<sir::SlotId, std::uint32_t> netOf;
    for (std::uint32_t n = 0; n < nettypeNets_.size(); ++n)
        for (std::uint32_t k = 0; k < nettypeNets_[n].leaves; ++k)
            netOf.emplace(sir::SlotId{nettypeNets_[n].first.index() + k}, n);
    std::vector<NettypeDriver> drivers;
    for (std::uint32_t p = 0; p < design_.processes.size(); ++p) {
        const auto& process = design_.processes[p];
        if (process.kind != sir::ProcessKind::Cont) continue;
        std::map<std::uint32_t, std::set<std::uint32_t>> written;
        for (const auto& range : process.writes) {
            const auto found = netOf.find(range.slot);
            if (found == netOf.end()) continue;
            const auto& net = nettypeNets_[found->second];
            const auto each =
                static_cast<std::uint32_t>(sir::elementCount(design_.slot(range.slot)) / net.nodes);
            const auto from = range.numElems == 0 ? 0 : range.firstElem / each;
            const auto to =
                range.numElems == 0 ? net.nodes - 1 : (range.firstElem + range.numElems - 1) / each;
            for (auto node = from; node <= to; ++node)
                written[found->second].insert(net.firstNode + node);
        }
        for (const auto& [net, nodes] : written)
            drivers.push_back({sir::ProcessId{p}, net, {nodes.begin(), nodes.end()}});
    }
    return drivers;
}

void Lowerer::separateDriver(NettypeDriver& driver, std::uint32_t number) {
    // The driver writes storage of its own in place of the net (3.6).
    const auto net = nettypeNets_[driver.net];
    driver.storage = static_cast<sir::SlotId>(design_.slots.size());
    for (std::uint32_t k = 0; k < net.leaves; ++k) {
        const sir::SlotId leaf{net.first.index() + k};
        sir::Slot own;
        own.name = design_.slot(leaf).name + ".$driver" + std::to_string(number);
        own.type = design_.slot(leaf).type;
        own.kind = sir::SlotKind::Nettype;
        own.dims = design_.slot(leaf).dims;
        own.instance = net.instance;
        own.declType = design_.slot(leaf).declType;
        own.driverOf = leaf;
        design_.slots.push_back(std::move(own));
    }
    const auto moved = [&](sir::SlotId& slot) {
        if (slot != sir::kNone && slot.index() >= net.first.index() &&
            slot.index() < net.first.index() + net.leaves)
            slot = sir::SlotId{driver.storage.index() + (slot.index() - net.first.index())};
    };
    auto& process = design_.process(driver.process);
    for (auto& block : process.blocks)
        for (auto& in : block.instrs) {
            if (!sir::writesSlot(in.op)) continue;
            for (std::size_t k = 0; k < in.operands.size(); k += k == 0 ? 3 : 2) {
                auto& target = in.operands[k];
                if (target.kind == Operand::Kind::Slot) {
                    auto slot = target.asSlot();
                    moved(slot);
                    target.id = slot.index();
                }
                if (in.op != sir::Op::DriveWholeDelay) break;
            }
        }
    for (auto& range : process.writes)
        moved(range.slot);
}

std::vector<Val> Lowerer::switchedNets(std::uint32_t count, std::span<const NettypeJoin> switches,
                                       slang::SourceLocation sl) {
    // For each net of a group, the nets that the switches now make one with
    // it, a bit each.
    const auto type = sir::u2(count);
    const auto one = [&](std::uint32_t at) {
        std::vector<std::uint64_t> words(sir::integralWords(count));
        words[at / 64] = std::uint64_t{1} << (at % 64);
        return constantWords(type, words, std::vector<std::uint64_t>(words.size()));
    };
    std::vector<Val> rows;
    rows.reserve(count);
    for (std::uint32_t k = 0; k < count; ++k)
        rows.push_back(one(k));
    const auto add = [&](std::uint32_t to, const Val& condition, const Val& more) {
        const Val both = emit(sir::Op::Or, type, {rows[to].op, more.op}, sl);
        rows[to] = emit(sir::Op::Select, type, {condition.op, both.op, rows[to].op}, sl);
    };
    for (const auto& each : switches) {
        const Val on = loadPlace(placeOfSlot(each.on), sl);
        add(each.a, on, one(each.b));
        add(each.b, on, one(each.a));
    }
    for (std::uint32_t through = 0; through < count; ++through)
        for (std::uint32_t k = 0; k < count; ++k)
            if (k != through)
                add(k,
                    emit(sir::Op::Partsel, sir::u2(1),
                         {rows[k].op, constant(sir::u2(32), through).op}, sl),
                    rows[through]);
    return rows;
}

Lowerer::Storage Lowerer::callResolution(const ast::SubroutineSymbol& function,
                                         const std::vector<ElementBuffer>& drivers,
                                         slang::SourceLocation sl) {
    // Called as any function (13.4), but what it reads itself makes no
    // process run: only a change of a driver does (6.6.7).
    const auto id = subroutineOf(function, sl);
    callees_.add(b_, id);
    const auto shape = argParams_[id];
    const auto params = design_.subroutine(id).params;
    const auto type = design_.subroutine(id).returnType;
    if (shape.empty() || shape.front().second != drivers.size() ||
        params[shape.front().first].dir != sir::Direction::Input)
        unsupported(sl, "the resolution function '" + std::string(function.name) + "'");
    std::vector<Operand> ops{Operand::subroutine(id)};
    for (std::uint32_t k = 0; k < drivers.size(); ++k)
        ops.push_back(
            copyValue(bufferValue(drivers[k], sl), params[shape.front().first + k].type, sl).op);
    const auto& returned = function.getReturnType();
    const Storage result = tempStorage(returned, sl);
    if (isAggregate(returned)) {
        for (std::uint32_t k = 0; k < shape.back().second; ++k)
            ops.push_back(Operand::frame(leafAt(result, k).var));
        emitVoid(sir::Op::Call, std::move(ops), sl);
    } else {
        const Val value = emit(sir::Op::Call, type, std::move(ops), sl);
        storePlace(storagePlace(result), value, false, sl);
    }
    return result;
}

void Lowerer::resolveNettypeGroup(const NettypeGroup& group,
                                  const std::vector<NettypeDriver>& drivers) {
    const auto netOf = [&](std::uint32_t node) -> const NettypeNet& {
        const auto after = std::ranges::upper_bound(nettypeNets_, node, {}, &NettypeNet::firstNode);
        return *(after - 1);
    };
    // The outermost net gives the name, and the delay (23.3.3.7).
    const NettypeNet& lead = netOf(group.members.front().front());
    const auto& symbol = *lead.symbol;
    const auto sl = symbol.location;
    const auto& type = valueType(symbol);
    const auto* function = symbol.netType.getCanonicalNetType().getResolutionFunction();
    const auto count = static_cast<std::uint32_t>(group.members.size());
    std::string name = symbol.getHierarchicalPath();
    if (!lead.extents.empty())
        name += "[" + std::to_string(group.members.front().front() - lead.firstNode) + "]";
    const auto saved = std::exchange(instance_, lead.instance);
    const auto process = design_.processes.size();
    lowerCont(
        name + ".$resolve", sl, symbol,
        [&] {
            // The delay is that of the net alone.
            const auto delays = std::exchange(b_.delays, std::nullopt);
            struct Driven {
                std::vector<Val> values;
                std::uint32_t net = 0;
            };
            std::vector<Driven> all;
            for (const auto& [index, node, member] : group.drivers) {
                const auto& driver = drivers[index];
                Driven value;
                value.net = member;
                storageValues(nettypeStorage(nettypeNets_[driver.net], driver.storage, node, sl),
                              type, value.values, sl);
                all.push_back(std::move(value));
            }
            const auto joined = group.switches.empty() ? std::vector<Val>{}
                                                       : switchedNets(count, group.switches, sl);
            // Lowers what a driver of net `to` means for net `at`.
            const auto whenJoined = [&](std::uint32_t at, std::uint32_t to, const auto& lower) {
                if (at == to) return lower();
                if (joined.empty()) return;
                const auto yes = newBlock(), done = newBlock();
                const Val on = emit(sir::Op::Partsel, sir::u2(1),
                                    {joined[at].op, constant(sir::u2(32), to).op}, sl);
                terminate(sir::Op::BrIf, {on.op, Operand::block(yes), Operand::block(done)}, sl);
                setBlock(yes);
                lower();
                jump(done, sl);
                setBlock(done);
            };
            for (std::uint32_t at = 0; at < count; ++at) {
                Storage result;
                if (function != nullptr) {
                    const auto id = subroutineOf(*function, sl);
                    const auto shape = argParams_[id].front();
                    std::vector<sir::Type> containers;
                    for (std::uint32_t k = 0; k < shape.second; ++k) {
                        const auto param = design_.subroutine(id).params[shape.first + k].type;
                        if (!sir::isContainer(param))
                            unsupported(sl, "the resolution function '" +
                                                std::string(function->name) + "'");
                        containers.push_back(param);
                    }
                    const auto buffers = elementBuffers(gatheringQueues(containers, sl), sl);
                    for (const auto& driver : all)
                        whenJoined(at, driver.net,
                                   [&] { pushElement(buffers, type, driver.values, sl); });
                    result = callResolution(*function, buffers, sl);
                } else {
                    // Without a function there is one driver at most; with
                    // none the net keeps the default of its type (6.7.3).
                    result = tempStorage(type, sl);
                    std::vector<Place> places;
                    storagePlaces(result, type, places, sl);
                    for (const auto& place : places)
                        storePlace(place, unassigned(place.type), false, sl);
                    Stores defaults;
                    memberDefaults(result, type, defaults, sl);
                    flushStores(defaults, false, sl);
                    for (const auto& driver : all)
                        whenJoined(at, driver.net, [&] {
                            for (std::size_t k = 0; k < places.size(); ++k)
                                storePlace(places[k], driver.values[k], false, sl);
                        });
                }
                std::vector<Val> values;
                storageValues(result, type, values, sl);
                b_.delays = delays;
                for (const auto node : group.members[at]) {
                    const auto& net = netOf(node);
                    std::vector<Place> places;
                    storagePlaces(nettypeStorage(net, net.first, node, sl), type, places, sl);
                    Stores stores;
                    for (std::size_t k = 0; k < places.size(); ++k)
                        stores.emplace_back(places[k], values[k]);
                    flushStores(stores, false, sl);
                }
                b_.delays.reset();
            }
        },
        {6, 6}, symbol.getInitializer() == nullptr ? symbol.getDelay() : nullptr);
    if (design_.processes.size() > process) design_.processes[process].netResolver = true;
    instance_ = saved;
}

void Lowerer::resolveNettypes() {
    if (nettypeNets_.empty()) return;
    auto drivers = nettypeDrivers();
    // The nets that are always one, and the groups of them that switches
    // join for a time.
    Joined one(nettypeNodes_), grouped(nettypeNodes_);
    for (const auto& join : nettypeJoins_) {
        if (join.on == sir::kNone) one.join(join.a, join.b);
        grouped.join(join.a, join.b);
    }
    std::map<std::uint32_t, NettypeGroup> groups;
    std::map<std::uint32_t, std::uint32_t> memberOf;
    for (std::uint32_t node = 0; node < nettypeNodes_; ++node) {
        auto& group = groups[grouped.of(node)];
        const auto [at, added] =
            memberOf.try_emplace(one.of(node), static_cast<std::uint32_t>(group.members.size()));
        if (added) group.members.emplace_back();
        group.members[at->second].push_back(node);
    }
    for (const auto& join : nettypeJoins_)
        if (join.on != sir::kNone && one.of(join.a) != one.of(join.b))
            groups.at(grouped.of(join.a))
                .switches.push_back(
                    {memberOf.at(one.of(join.a)), memberOf.at(one.of(join.b)), join.on, join.loc});
    for (std::uint32_t k = 0; k < drivers.size(); ++k)
        for (const auto node : drivers[k].nodes)
            groups.at(grouped.of(node)).drivers.push_back({k, node, memberOf.at(one.of(node))});
    // One driver, nothing to resolve, no delay and no other net: the driver
    // writes the net itself.
    std::uint32_t at = 0;
    for (auto& [root, group] : groups) {
        while (at + 1 < nettypeNets_.size() && nettypeNets_[at + 1].firstNode <= root)
            ++at;
        const auto& symbol = *nettypeNets_[at].symbol;
        const auto& nettype = symbol.netType.getCanonicalNetType();
        const bool function = nettype.getResolutionFunction() != nullptr;
        const bool several = group.members.size() > 1 || group.members.front().size() > 1;
        const bool delayed = symbol.getDelay() != nullptr && symbol.getInitializer() == nullptr;
        group.resolved = function || several || delayed;
        if (!function && group.drivers.size() > 1) {
            reportError(symbol.location, "the net '" + std::string(symbol.name) +
                                             "' has several drivers, and its "
                                             "nettype '" +
                                             std::string(symbol.netType.name) +
                                             "' has no resolution function (6.6.7)");
            continue;
        }
        if (!several) continue;
        for (const auto& member : group.members)
            for (const auto node : member) {
                const auto after =
                    std::ranges::upper_bound(nettypeNets_, node, {}, &NettypeNet::firstNode);
                const auto first = (after - 1)->first;
                if ((design_.slot(first).flags & sir::kForceTarget) != 0)
                    report((after - 1)->symbol->location,
                           "force of a net of a nettype that a switch or a part of an array "
                           "joins to another");
            }
    }
    if (numErrors_ != 0) return;
    // A process that drives several nets writes all of them in one place.
    for (bool again = true; again;) {
        again = false;
        for (const auto& driver : drivers) {
            const auto resolved = [&](std::uint32_t node) {
                return groups.at(grouped.of(node)).resolved;
            };
            if (std::ranges::none_of(driver.nodes, resolved) ||
                std::ranges::all_of(driver.nodes, resolved))
                continue;
            for (const auto node : driver.nodes)
                groups.at(grouped.of(node)).resolved = true;
            again = true;
        }
    }
    std::map<std::uint32_t, std::uint32_t> numbers;
    for (auto& driver : drivers)
        if (groups.at(grouped.of(driver.nodes.front())).resolved)
            separateDriver(driver, numbers[driver.net]++);
    for (const auto& [root, group] : groups)
        if (group.resolved) resolveNettypeGroup(group, drivers);
}

}  // namespace kirimasim::front
