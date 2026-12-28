// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Import ordinary owned contributions, never the published resolved value.
// Approved MOS/switch contract 1, 6, 7; SIR_SPEC 3.5, 5.3, 7.1, 10.
#include <algorithm>
#include <cstdint>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "lowerer.h"

namespace kirimasim::front {
namespace {
using Range = sir::StrengthRange;
bool coversBit(const sir::Slot& slot, const sir::SlotRange& range, std::uint32_t element,
               std::uint32_t bit) {
    const auto count = range.numElems == 0 ? sir::elementCount(slot) : range.numElems;
    const auto width = range.width == 0 ? slot.type.width : range.width;
    return element >= range.firstElem && element - range.firstElem < count && bit >= range.lsb &&
           bit - range.lsb < width;
}
Range initialPoint(sir::SlotKind kind) {
    switch (sir::initialValue(kind)) {
        case sir::InitValue::Zero:
            return kind == sir::SlotKind::Supply0 ? Range{-7, -7} : Range{-5, -5};
        case sir::InitValue::One: return kind == sir::SlotKind::Supply1 ? Range{7, 7} : Range{5, 5};
        case sir::InitValue::X: return {-6, 6};
        case sir::InitValue::Z: return {};
    }
    return {};
}
/// Calls visit with the place of each bit of the net in the range.
template <class Visit>
void eachBit(const sir::Slot& slot, const sir::SlotRange& range, const Visit& visit) {
    const std::uint64_t width = slot.type.width;
    const auto elements = sir::elementCount(slot);
    const auto lastElem = std::min(range.endElem(elements), elements);
    const auto lastBit = std::min(range.endBit(slot.type.width), width);
    for (std::uint64_t e = range.firstElem; e < lastElem; ++e)
        for (std::uint64_t bit = range.lsb; bit < lastBit; ++bit)
            visit(e * width + bit);
}
/// The ranges that sir::unknownAtStart lists, by physical net.
std::map<sir::SlotId, std::vector<sir::SlotRange>> unknownByNet(const sir::Design& design) {
    std::map<sir::SlotId, std::vector<sir::SlotRange>> result;
    for (const auto& range : sir::unknownAtStart(design))
        result[sir::physicalSlot(design, range.slot)].push_back(range);
    return result;
}
std::vector<Range>
initialRanges(const sir::Design& design, sir::SlotId id,
              const std::map<sir::SlotId, std::vector<sir::SlotRange>>& unknown) {
    const auto& slot = design.slot(id);
    // P6 M5: a trireg starts as x at its charge strength (6.7.1).
    const auto start =
        slot.kind == sir::SlotKind::Trireg
            ? Range{static_cast<std::int8_t>(-slot.charge), static_cast<std::int8_t>(slot.charge)}
            : initialPoint(slot.kind);
    std::vector<Range> result(sir::elementCount(slot) * slot.type.width, start);
    if (const auto found = unknown.find(id); found != unknown.end())
        for (const auto& w : found->second)
            eachBit(slot, w, [&](std::uint64_t at) { result[at] = {-6, 6}; });
    return result;
}
}  // namespace

void Lowerer::noteHighzDrivers() {
    // A driver with highz for 1 or for 0 drives z for that value (10.3.4,
    // 28.3.2), which only the strength resolution of its net gives
    // (VALUE_SEMANTICS.md 5.5), even when it is the net's only driver.
    for (const auto& [process, strength] : strengths_) {
        if (strength.first != 0 && strength.second != 0) continue;
        const sir::Process& p = design_.process(process);
        for (const sir::SlotRange& w : p.writes)
            strengthNets_.try_emplace(sir::physicalSlot(design_, w.slot), p.loc);
    }
}

void Lowerer::prepareStrengthNets() {
    if (strengthNets_.empty()) return;
    const auto unknown = unknownByNet(design_);
    // The continuous writes of each net, in the order of their processes.
    std::map<sir::SlotId, std::vector<std::pair<sir::ProcessId, sir::SlotRange>>> writes;
    for (std::uint32_t i = 0; i < design_.processes.size(); ++i) {
        const auto& process = design_.processes[i];
        if (process.kind != sir::ProcessKind::Cont) continue;
        for (const auto& range : process.writes)
            writes[sir::physicalSlot(design_, range.slot)].push_back({sir::ProcessId{i}, range});
    }
    for (const auto& [net, where] : strengthNets_) {
        const auto& slot = design_.slot(net);
        const auto reject = [&](const std::string& reason) { reportUnsupportedNet(where, reason); };
        if (!sir::isIntegral(slot.type) || !sir::isFourState(slot.type) ||
            slot.kind == sir::SlotKind::Var || slot.driverOf != sir::kNone) {
            reject("MOS strength metadata on this net domain");
            continue;
        }
        auto initial = initialRanges(design_, net, unknown);
        // Before forcing a previously unresolved driver into private storage,
        // retain its initial X at its own static ranks, including highz sides.
        if (const auto found = writes.find(net); found != writes.end())
            for (const auto& [id, range] : found->second) {
                const auto it = strengths_.find(id);
                const auto one = it == strengths_.end() ? 6 : it->second.first;
                const auto zero = it == strengths_.end() ? 6 : it->second.second;
                eachBit(slot, range, [&](std::uint64_t at) {
                    initial[at] = {static_cast<std::int8_t>(-zero), static_cast<std::int8_t>(one)};
                });
            }
        strengthInitial_[net] = std::move(initial);
    }
}

void Lowerer::addStrengthSideValidity(sir::ProcessId process, sir::SlotId driver) {
    const auto flag = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
    sir::Slot slot;
    slot.name = design_.slot(driver).name + ".$sideValid";
    slot.type = sir::u2(1);
    slot.instance = design_.slot(driver).instance;
    design_.slots.push_back(std::move(slot));
    initialSideValidity_[driver] = flag;
    auto& p = design_.process(process);
    const auto one = constant(sir::u2(1), 1).op;
    bool delayed = false;
    for (auto& block : p.blocks)
        for (auto& in : block.instrs)
            if (in.op == sir::Op::DriveDelay && in.operands[0].asSlot() == driver) {
                // The validity bit commits with the complete value/side tuple,
                // not when its delayed propagation is merely scheduled.
                in.operands.push_back(sir::Operand::slot(flag, 0, 1));
                in.operands.push_back(one);
                delayed = true;
            }
    if (!delayed)
        for (auto& block : p.blocks) {
            auto& code = block.instrs;
            if (code.empty() || code.back().op != sir::Op::Ret) continue;
            code.insert(code.end() - 1, {sir::Op::Store,
                                         sir::voidType(),
                                         sir::kNone,
                                         {sir::Operand::slot(flag), one},
                                         code.back().loc});
        }
    p.writes.push_back({flag});
}

void Lowerer::finishStrengthNets() {
    if (strengthNets_.empty() || numErrors_ != 0) return;
    const auto unknown = unknownByNet(design_);
    std::map<sir::SlotId, std::uint32_t> firstNode;
    std::uint32_t component = 0;
    // A module-path relay starts as the drivers inside its cell do, bit by
    // bit, as prepareStrengthNets found them: a written destination keeps
    // its X startup until the path first publishes (specify contract 2).
    std::map<sir::ProcessId, std::vector<Range>> relayStart;
    std::map<sir::SlotId, std::vector<std::vector<Range>>> relayTargets;
    std::map<sir::SlotId, std::vector<std::uint64_t>> connectedBits;
    const auto connect = [&](const sir::SlotRange& r) {
        const auto& net = design_.slot(r.slot);
        connectedBits[r.slot].push_back(std::uint64_t{r.firstElem} * net.type.width + r.lsb);
    };
    if (!pathRelays_.empty()) {
        for (const auto& [id, output] : mosOutputs_)
            connect(output.target);
        for (const auto& edge : passiveConnections_)
            for (const auto& end : {edge.first, edge.second})
                connect(end);
    }
    std::set<sir::SlotId> relayed;
    for (const auto& [id, inner] : pathRelays_)
        relayed.insert(inner.target);
    for (const auto& [relay, at] : pathRelays_) {
        // A variable's relay starts unknown at strong strength, as the
        // variable does until it is first written.
        auto start = at.variable
                         ? std::vector<Range>(design_.slot(at.inside).type.width, Range{-6, 6})
                         : strengthInitial_.at(at.inside);
        // Devices, nested relays and a network (P6 M5, O16) alone leave a
        // bit of the private net at its unwritten value (z, a pull, a supply
        // or a trireg's x at its size) until they first publish or the
        // network is first solved; the bit is still written, so it starts
        // at X.
        const auto& inside = design_.slot(at.inside);
        const auto unwritten = inside.kind == sir::SlotKind::Trireg
                                   ? Range{static_cast<std::int8_t>(-inside.charge),
                                           static_cast<std::int8_t>(inside.charge)}
                                   : initialPoint(inside.kind);
        if (const auto bits = connectedBits.find(at.inside); bits != connectedBits.end())
            for (const auto bit : bits->second)
                if (start[bit] == unwritten) start[bit] = {-6, 6};
        if (relayed.contains(at.inside))
            for (auto& bit : start)
                if (bit == unwritten) bit = {-6, 6};
        if (!at.bits.empty()) {
            const auto& target = design_.slot(at.target);
            std::vector<Range> placed(sir::elementCount(target) * target.type.width);
            for (const auto& [from, to] : at.bits)
                placed[to] = start[from];
            start = std::move(placed);
        }
        relayTargets[at.target].push_back(start);
        relayStart[relay] = std::move(start);
    }
    // P6 M6: the nets of load points come after the others, as each bit
    // starts as the bit outside them all (makeLoadPoints).
    std::set<sir::SlotId> loadNets;
    for (const auto& relay : loadRelays_)
        loadNets.insert(relay.target);
    // A net with a delay gets its whole value from the relay of its private
    // net (delayNets), the pull or supply of the kind that its bit has where
    // it is joined included (Table 23-1), so it has no implicit driver.
    std::set<sir::SlotId> delayedNets;
    for (const auto& row : design_.netDelays)
        delayedNets.insert(row.net);
    const auto addNet = [&](sir::SlotId net, sir::SourceLoc where) {
        auto& slot = design_.slot(net);
        slot.flags |= sir::kNeedsStrength;
        auto& initial = strengthInitial_[net];
        if (!newlyResolvedStrengthNets_.contains(net))
            initial = initialRanges(design_, net, unknown);
        if (const auto relays = relayTargets.find(net); relays != relayTargets.end())
            // Each relay is one more driver of each bit of the destination.
            for (const auto& start : relays->second)
                for (std::size_t bit = 0; bit < start.size(); ++bit) {
                    auto& point = initial[bit];
                    if (point == Range{})
                        point = start[bit];
                    else if (start[bit] != Range{})
                        point = {std::min(point.lo, start[bit].lo),
                                 std::max(point.hi, start[bit].hi)};
                }
        firstNode[net] = static_cast<std::uint32_t>(design_.strengthNodes.size());
        for (std::uint32_t e = 0; e < sir::elementCount(slot); ++e)
            for (std::uint32_t bit = 0; bit < slot.type.width; ++bit) {
                const auto view = portBits_.find({net, e, bit});
                const auto kind = view == portBits_.end() ? slot.kind : view->second.kind;
                // P6 M5: a bit holds charge only as a bit of a trireg net,
                // which keeps its own node (connectPartialNetPorts).
                if ((kind == sir::SlotKind::Trireg) != (slot.kind == sir::SlotKind::Trireg))
                    throw std::logic_error("a trireg bit keeps its own node");
                const bool pull = kind == sir::SlotKind::Tri0 || kind == sir::SlotKind::Tri1;
                const bool supply =
                    kind == sir::SlotKind::Supply0 || kind == sir::SlotKind::Supply1;
                auto published = initial[e * slot.type.width + bit];
                if (view != portBits_.end() && kind != sir::SlotKind::Wire &&
                    kind != sir::SlotKind::Tri)
                    published = view->second.written ? Range{-6, 6} : initialPoint(kind);
                // A trireg bit that nothing writes starts as x at its own
                // size (6.7.1), wherever its identity edges reach.
                if (view != portBits_.end() && kind == sir::SlotKind::Trireg &&
                    !view->second.written)
                    published = {static_cast<std::int8_t>(-slot.charge),
                                 static_cast<std::int8_t>(slot.charge)};
                const auto node = static_cast<std::uint32_t>(design_.strengthNodes.size());
                design_.strengthNodes.push_back({{net, e, 1, bit, 1},
                                                 pull || supply ? sir::SlotKind::Wire : kind,
                                                 component,
                                                 published,
                                                 where});
                if ((pull || supply) && !delayedNets.contains(net) &&
                    (view == portBits_.end() || view->second.implicitOwner))
                    design_.strengthOrigins.push_back(
                        {node, sir::kNone, initialPoint(kind),
                         pull ? sir::StrengthOriginKind::Pull : sir::StrengthOriginKind::Supply,
                         where});
            }
        ++component;
    };
    for (const auto& [net, where] : strengthNets_)
        if (!loadNets.contains(net)) addNet(net, where);
    std::vector<std::vector<Range>> loadStart;
    loadStart.reserve(loadRelays_.size());
    for (const auto& relay : loadRelays_) {
        std::vector<Range> start;
        start.reserve(relay.sources.size());
        for (const auto& source : relay.sources)
            start.push_back(
                design_
                    .strengthNodes[firstNode.at(source.slot) +
                                   source.firstElem * design_.slot(source.slot).type.width +
                                   source.lsb]
                    .initial);
        relayTargets[relay.target].push_back(start);
        loadStart.push_back(std::move(start));
    }
    for (const auto& [net, where] : strengthNets_)
        if (loadNets.contains(net)) addNet(net, where);
    const auto nodeOf = [&](sir::SlotRange at) {
        return firstNode.at(at.slot) + at.firstElem * design_.slot(at.slot).type.width + at.lsb;
    };
    if (!passiveConnections_.empty()) {
        std::vector<std::uint32_t> parent(component);
        std::iota(parent.begin(), parent.end(), 0U);
        const auto find = [&](std::uint32_t id) {
            auto root = id;
            while (parent[root] != root)
                root = parent[root];
            while (parent[id] != id) {
                const auto next = parent[id];
                parent[id] = root;
                id = next;
            }
            return root;
        };
        for (const auto& edge : passiveConnections_) {
            const auto a = nodeOf(edge.first), b = nodeOf(edge.second);
            parent[find(design_.strengthNodes[a].component)] =
                find(design_.strengthNodes[b].component);
            const auto id =
                sir::StrengthEdgeId{static_cast<std::uint32_t>(design_.strengthEdges.size())};
            design_.strengthEdges.push_back({a, b, edge.kind, edge.owner, edge.delayed, edge.loc});
            if (edge.owner == sir::kNone) continue;
            auto& owner = design_.process(edge.owner);
            owner.strengthEdgeWrites.push_back(id);
            for (auto& block : owner.blocks)
                for (auto& in : block.instrs)
                    if (in.op == sir::Op::StrengthEdge || in.op == sir::Op::StrengthEdgeDelay)
                        in.operands[0] = sir::Operand::strengthEdge(id);
        }
        std::map<std::uint32_t, std::uint32_t> dense;
        for (auto& node : design_.strengthNodes) {
            const auto root = find(node.component);
            node.component =
                dense.try_emplace(root, static_cast<std::uint32_t>(dense.size())).first->second;
        }
    }
    const auto origin = [&](sir::ProcessId owner, sir::SlotRange at, Range initial,
                            sir::SourceLoc where) {
        const auto id =
            sir::StrengthOriginId{static_cast<std::uint32_t>(design_.strengthOrigins.size())};
        design_.strengthOrigins.push_back(
            {nodeOf(at), owner, initial, sir::StrengthOriginKind::Process, where});
        design_.process(owner).strengthWrites.push_back(id);
        return sir::Operand::strengthOrigin(id);
    };
    for (const auto& [id, output] : mosOutputs_) {
        const auto root = origin(id, output.target, Range{}, output.loc);
        for (auto& block : design_.process(id).blocks)
            for (auto& in : block.instrs)
                if (in.op == sir::Op::StrengthDrive || in.op == sir::Op::StrengthDriveDelay)
                    in.operands[0] = root;
    }
    // A relay's publications, in order, are its bits from the least
    // significant, element by element, and their origins follow one another.
    for (const auto& [id, at] : pathRelays_) {
        const auto& start = relayStart.at(id);
        const auto width = design_.slot(at.target).type.width;
        std::uint32_t next = 0;
        for (auto& block : design_.process(id).blocks)
            for (auto& in : block.instrs)
                if (in.op == sir::Op::StrengthDrive) {
                    const auto bit = at.bits.empty() ? next : at.bits[next].second;
                    in.operands[0] =
                        origin(id, {at.target, bit / width, 1, bit % width, 1}, start[bit], at.loc);
                    ++next;
                }
    }
    // P6 M6: a load origin for each bit of a load port's net, which the
    // kernel drives (finishLoadPoints gives a bit of a net with several
    // sources one more for each other source).
    for (std::size_t i = 0; i < loadRelays_.size(); ++i) {
        const auto& relay = loadRelays_[i];
        for (std::uint32_t bit = 0; bit < relay.sources.size(); ++bit) {
            const sir::StrengthOriginId id{
                static_cast<std::uint32_t>(design_.strengthOrigins.size())};
            design_.strengthOrigins.push_back({nodeOf({relay.target, 0, 1, bit, 1}), sir::kNone,
                                               loadStart[i][bit], sir::StrengthOriginKind::Load,
                                               relay.loc});
            loadOrigins_[{relay.target, bit}] = id;
        }
    }
    for (const auto& [net, where] : strengthNets_) {
        const auto found = netResolvers_.find(net);
        if (found == netResolvers_.end()) continue;  // implicit roots or MOS alone.
        const auto id = found->second;
        auto& p = design_.process(id);
        // Resolve operands already express the owned contribution, static
        // ranks and optional side field. Import that typed boundary once.
        std::map<sir::TempId, sir::Operand> loads;
        std::map<sir::TempId, sir::Operand> outputs;
        const auto old = std::move(p.blocks[0].instrs);
        for (const auto& in : old) {
            if (in.op == sir::Op::Load) loads.emplace(in.result, in.operands[0]);
            if (in.op == sir::Op::Store && in.operands[1].kind == sir::Operand::Kind::Temp)
                outputs.emplace(sir::TempId{in.operands[1].id}, in.operands[0]);
        }
        p.numTemps = 0;
        p.writes.clear();
        p.drives.clear();
        auto& code = p.blocks[0].instrs;
        code.clear();
        const auto emit = [&](sir::Op op, sir::Type type, std::vector<sir::Operand> operands) {
            const auto temp = sir::TempId{p.numTemps++};
            code.push_back({op, type, temp, std::move(operands), where});
            return sir::Operand::temp(temp);
        };
        for (const auto& in : old) {
            if (in.op != sir::Op::Resolve) continue;
            const auto& target = outputs.at(in.result);
            const auto& args = in.operands;
            for (std::size_t k = 1; k < args.size();) {
                const auto source = loads.at(sir::TempId{args[k].id});
                const auto rankOne = args[k + 1], rankZero = args[k + 2];
                k += 3;
                std::optional<sir::Operand> side;
                if (k < args.size() && args[k].kind == sir::Operand::Kind::Temp &&
                    !sir::isFourState(
                        design_.slot(loads.at(sir::TempId{args[k].id}).asSlot()).type))
                    side = loads.at(sir::TempId{args[k++].id});
                const auto driver = source.asSlot();
                const auto& shape = design_.slot(driver);
                const auto one =
                    static_cast<std::int8_t>(design_.constant(rankOne.asConst()).aWords[0]);
                const auto zero =
                    static_cast<std::int8_t>(design_.constant(rankZero.asConst()).aWords[0]);
                const auto valid = initialSideValidity_.find(driver);
                const auto writes = unknown.find(sir::physicalSlot(design_, driver));
                for (std::uint32_t bit = 0; bit < shape.type.width; ++bit) {
                    const bool written =
                        writes != unknown.end() &&
                        std::ranges::any_of(writes->second, [&](const auto& w) {
                            return w.slot == driver && coversBit(shape, w, source.firstElem, bit);
                        });
                    if (!written) continue;  // no physical driver on uncovered bits.
                    auto slice = source;
                    slice.lsb = bit;
                    slice.width = 1;
                    const auto value = emit(sir::Op::Load, sir::u4(1), {slice});
                    std::vector<sir::Operand> make{value, rankOne, rankZero};
                    if (side) {
                        auto oneSide = *side, zeroSide = *side;
                        oneSide.lsb = bit;
                        zeroSide.lsb = shape.type.width + bit;
                        oneSide.width = zeroSide.width = 1;
                        const auto oneBit = emit(sir::Op::Load, sir::u2(1), {oneSide});
                        const auto zeroBit = emit(sir::Op::Load, sir::u2(1), {zeroSide});
                        auto mask = emit(sir::Op::Concat, sir::u2(2), {zeroBit, oneBit});
                        if (valid != initialSideValidity_.end()) {
                            const auto initialized = emit(sir::Op::Load, sir::u2(1),
                                                          {sir::Operand::slot(valid->second)});
                            mask = emit(sir::Op::Select, sir::u2(2),
                                        {initialized, mask, constant(sir::u2(2), 3).op});
                        }
                        make.push_back(mask);
                    }
                    const Range initial = side && valid == initialSideValidity_.end()
                                              ? Range{}
                                              : Range{static_cast<std::int8_t>(-zero), one};
                    const auto root =
                        origin(id, {net, target.firstElem, 1, bit, 1}, initial, where);
                    originDrivers_.emplace(sir::StrengthOriginId{root.id}, driver);
                    const auto strength =
                        emit(sir::Op::StrengthMake, sir::strengthType(1), std::move(make));
                    code.push_back({sir::Op::StrengthDrive,
                                    sir::voidType(),
                                    sir::kNone,
                                    {root, strength},
                                    where});
                }
                if (valid != initialSideValidity_.end())
                    p.triggers.push_back({{valid->second}, sir::Edge::Any});
            }
        }
        code.push_back({sir::Op::Ret, sir::voidType(), sir::kNone, {}, where});
    }
}
}  // namespace kirimasim::front
