// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The ports between nets that a force keeps apart (10.6.2; SCHEDULER_SPEC.md
// 14.4). An input or output port may make its two nets one (23.3.3.7), and
// then a force on the net that receives the value would also show on the net
// that gives it. So such a port stays a continuous assignment when a force
// names the receiving net. A port that carries values both ways, an inout
// one or a directed one whose receiving net has another driver (23.3.3.1), is
// one net, which a force overrides under every name.
//
// A net that --public names may be forced by C code, so it is as one that a
// force statement names. Which other nets C code will force is not known here:
// netsThroughPorts() gives those on which such a force cannot be shown alone.
#include <algorithm>
#include <cstddef>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/statements/MiscStatements.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/PortSymbols.h"
#include "slang/ast/symbols/SpecifySymbols.h"
#include "slang/ast/symbols/VariableSymbols.h"

namespace kirimasim::front {
namespace {

/// The nets that an expression names, in any part of it.
void namedNets(const ast::Expression& e, std::vector<const ast::NetSymbol*>& nets) {
    const auto note = [&](const ast::Expression& named) {
        if (const auto* symbol = namedSymbol(named); symbol != nullptr)
            if (const auto* net = symbol->as_if<ast::NetSymbol>()) nets.push_back(net);
    };
    auto visitor =
        ast::makeVisitor([&](auto&, const ast::NamedValueExpression& named) { note(named); },
                         [&](auto&, const ast::HierarchicalValueExpression& named) { note(named); },
                         [&](auto& v, const ast::MemberAccessExpression& access) {
                             // A member of a virtual interface (25.9).
                             if (const auto* net = access.member.as_if<ast::NetSymbol>())
                                 nets.push_back(net);
                             v.visitDefault(access);
                         });
    e.visit(visitor);
}

/// The nets of a design in groups: those that connections in both directions
/// make one net.
class Groups {
public:
    std::size_t of(const ast::NetSymbol& net) {
        const auto [at, added] = ids_.try_emplace(&net, parents_.size());
        if (added) {
            const auto kind = netKindOf(net).value_or(sir::SlotKind::Wire);
            parents_.push_back(parents_.size());
            driven_.push_back(false);
            back_.push_back(false);
            forced_.push_back(false);
            other_.push_back(kind != sir::SlotKind::Wire && kind != sir::SlotKind::Tri &&
                             kind != sir::SlotKind::Uwire);
        }
        return root(at->second);
    }
    std::size_t root(std::size_t id) {
        while (parents_[id] != id)
            id = parents_[id] = parents_[parents_[id]];
        return id;
    }
    void unite(std::size_t a, std::size_t b) {
        a = root(a);
        b = root(b);
        if (a == b) return;
        parents_[a] = b;
        driven_[b] = driven_[b] || driven_[a];
        back_[b] = back_[b] || back_[a];
        forced_[b] = forced_[b] || forced_[a];
        other_[b] = other_[b] || other_[a];
    }
    /// Something drives the net, which is inside if it is no input port.
    void drive(std::size_t root, bool inside) {
        driven_[root] = true;
        if (inside) back_[root] = true;
    }
    void force(const ast::NetSymbol& net) { forced_[of(net)] = true; }
    void takeKind(std::size_t root) { other_[root] = true; }
    [[nodiscard]] bool driven(std::size_t root) const { return driven_[root]; }
    [[nodiscard]] bool drivenInside(std::size_t root) const { return back_[root]; }
    [[nodiscard]] bool forced(std::size_t root) const { return forced_[root]; }
    /// Whether a net of the group is no wire or tri.
    [[nodiscard]] bool otherKind(std::size_t root) const { return other_[root]; }

private:
    std::map<const ast::NetSymbol*, std::size_t> ids_;
    std::vector<std::size_t> parents_;
    std::vector<bool> driven_;  ///< By something other than a directed port of whole nets.
    std::vector<bool> back_;    ///< By something other than an input port.
    std::vector<bool> forced_;
    std::vector<bool> other_;
};

/// What drives the nets of a design besides the ports, and its instances.
struct Drivers : ast::ASTVisitor<Drivers, ast::VisitFlags::Symbols> {
    std::vector<const ast::InstanceSymbol*> instances;
    std::vector<const ast::NetSymbol*> nets;
    std::vector<const ast::NetSymbol*> driven;
    std::vector<const ast::NetSymbol*> pathOutputs;

    void handle(const ast::NetSymbol& net) {
        nets.push_back(&net);
        if (net.getInitializer() != nullptr) driven.push_back(&net);
    }
    void handle(const ast::ContinuousAssignSymbol& assign) {
        if (const auto* a = assign.getAssignment().as_if<ast::AssignmentExpression>())
            namedNets(a->left(), driven);
    }
    void handle(const ast::PrimitiveInstanceSymbol& primitive) {
        // A gate output is the left side of an assignment. A switch can
        // drive both inout terminals, but never its control input (28.8).
        const auto terminals = primitive.getPortConnections();
        const auto ports = primitive.primitiveType.ports;
        for (std::size_t i = 0; i < terminals.size(); ++i) {
            const auto* terminal = terminals[i];
            const bool inout =
                i < ports.size() && ports[i]->direction == ast::PrimitivePortDirection::InOut;
            if (terminal != nullptr && (inout || outputPlace(terminal) != terminal))
                namedNets(*outputPlace(terminal), driven);
        }
    }
    void handle(const ast::NetAliasSymbol& alias) {
        for (const auto* net : alias.getNetReferences())
            namedNets(*net, driven);
    }
    void handle(const ast::TimingPathSymbol& path) {
        for (const auto* output : path.getOutputs())
            namedNets(*output, pathOutputs);
    }
    void handle(const ast::InstanceSymbol& instance) {
        instances.push_back(&instance);
        visitDefault(instance);
    }
    void handle(const ast::GenerateBlockSymbol& block) {
        if (!block.isUninstantiated) visitDefault(block);
    }
};

/// The whole net that an expression is, or null.
const ast::NetSymbol* wholeNet(const ast::Expression& e) {
    const auto* symbol = namedSymbol(e);
    return symbol != nullptr ? symbol->as_if<ast::NetSymbol>() : nullptr;
}

/// Which nets of a design are one by their ports, and which take the value of
/// another through a port that carries it one way.
struct PortFlow : Drivers {
    /// A directed port between two whole nets carries the value of the one to
    /// the other.
    struct Carry {
        const ast::PortConnection* port;
        std::size_t from;
        std::size_t to;
        bool path;    ///< Out of the cell of a module path.
        bool pulled;  ///< To a net whose kind has a value or a charge of its own.
        bool input;
    };
    /// Any other port that carries a value into an instance.
    struct Part {
        std::vector<std::size_t> from;
        std::size_t to;
    };
    Groups groups;
    std::vector<Carry> carries;
    std::vector<Part> parts;
    /// The ports that carry values both ways, with one of their nets.
    std::vector<std::pair<const ast::PortConnection*, std::size_t>> both;

    explicit PortFlow(const ast::RootSymbol& root) {
        root.visit(static_cast<Drivers&>(*this));
        connect();
        coerce();
        passKinds();
    }

private:
    void connect();
    void coerce();
    void passKinds();
};

void PortFlow::connect() {
    for (const auto* net : driven)
        groups.drive(groups.of(*net), true);
    const auto pulled = [](const ast::NetSymbol& net) {
        const auto kind = netKindOf(net);
        return kind && hasOwnValue(*kind);
    };
    const std::set<const ast::NetSymbol*> paths(pathOutputs.begin(), pathOutputs.end());
    for (const auto* child : instances)
        for (const auto* conn : child->getPortConnections()) {
            const auto* ext = conn->getExpression();
            if (ext == nullptr) continue;
            const auto& place = *outputPlace(ext);
            const auto* port = conn->port.as_if<ast::PortSymbol>();
            const auto* internal = port != nullptr ? portSymbol(*port) : nullptr;
            const auto* inner = internal != nullptr ? internal->as_if<ast::NetSymbol>() : nullptr;
            const auto* outer = wholeNet(place);
            const bool in = port != nullptr && port->direction == ast::ArgumentDirection::In;
            if (inner == nullptr || outer == nullptr || portPart(*port) != nullptr) {
                // Another connection drives what its value goes to.
                std::vector<const ast::NetSymbol*> outside;
                namedNets(place, outside);
                std::vector<std::size_t> from;
                for (const auto* net : outside) {
                    from.push_back(groups.of(*net));
                    if (!in) groups.drive(from.back(), true);
                }
                if (inner != nullptr && port->direction != ast::ArgumentDirection::Out) {
                    groups.drive(groups.of(*inner), !in);
                    parts.push_back({std::move(from), groups.of(*inner)});
                }
                continue;
            }
            const auto a = groups.of(*inner);
            const auto b = groups.of(*outer);
            if (port->direction == ast::ArgumentDirection::Out)
                carries.push_back({conn, a, b, paths.contains(inner), pulled(*outer), false});
            else if (in)
                carries.push_back({conn, b, a, false, pulled(*inner), true});
            else {
                groups.unite(a, b);
                both.emplace_back(conn, a);
            }
        }
}

void PortFlow::coerce() {
    // A port whose receiving net has another driver carries values both ways
    // (23.3.3.1), so its nets are one; this may give a further port another
    // driver.
    for (bool grew = true; grew;) {
        grew = false;
        std::map<std::size_t, std::size_t> sources;
        for (const auto& carry : carries)
            if (groups.root(carry.from) != groups.root(carry.to)) ++sources[groups.root(carry.to)];
        for (const auto& carry : carries) {
            const auto to = groups.root(carry.to);
            if (groups.root(carry.from) == to) continue;
            const auto count = sources.find(to);
            if (!groups.driven(to) && (count == sources.end() || count->second < 2)) continue;
            groups.unite(carry.from, carry.to);
            grew = true;
        }
        // So does a port of a part, whose nets outside then have a driver.
        for (const auto& port : parts) {
            if (!groups.drivenInside(groups.root(port.to))) continue;
            for (const auto net : port.from) {
                if (groups.drivenInside(groups.root(net))) continue;
                groups.drive(groups.root(net), true);
                grew = true;
            }
        }
    }
    for (const auto& carry : carries)
        if (groups.root(carry.from) == groups.root(carry.to))
            both.emplace_back(carry.port, carry.to);
}

void PortFlow::passKinds() {
    // The nets of an input port have the kind of the one net that they are
    // or would be (23.3.3.7), with the nets of the ports further in.
    for (bool grew = true; grew;) {
        grew = false;
        const auto pass = [&](std::size_t inner, std::size_t outer) {
            if (!groups.otherKind(groups.root(inner)) || groups.otherKind(groups.root(outer)))
                return;
            groups.takeKind(groups.root(outer));
            grew = true;
        };
        for (const auto& carry : carries)
            if (carry.input) pass(carry.to, carry.from);
        for (const auto& port : parts)
            for (const auto net : port.from)
                pass(port.to, net);
    }
}

}  // namespace

bool hasOwnValue(sir::SlotKind kind) {
    return kind == sir::SlotKind::Tri0 || kind == sir::SlotKind::Tri1 ||
           kind == sir::SlotKind::Supply0 || kind == sir::SlotKind::Supply1 ||
           kind == sir::SlotKind::Trireg;
}

Lowerer::NetKind Lowerer::mergeKinds(NetKind inner, NetKind outer) {
    const auto kind = mergeNetKinds(inner.kind, outer.kind);
    // P6 M5: a trireg that dominates gives the merged net its charge, the
    // external one when both are triregs (23.3.3.7).
    if (kind != sir::SlotKind::Trireg) return {kind, 0};
    return {kind, outer.kind == sir::SlotKind::Trireg ? outer.charge : inner.charge};
}

/// Notes a port that a force keeps apart: its two nets still have one kind.
void Lowerer::keepKind(sir::SlotId outer, sir::SlotId inner, bool innerGives, sir::SourceLoc at) {
    const auto kindOf = [&](sir::SlotId net) {
        return NetKind{design_.slot(net).kind, design_.slot(net).charge};
    };
    const auto [entry, added] = kindGroupOf_.try_emplace(outer, kindGroups_.size());
    if (added) kindGroups_.push_back({kindOf(outer), {outer}, at});
    auto& group = kindGroups_[entry->second];
    group.kind = mergeKinds(kindOf(inner), group.kind);
    group.nets.push_back(inner);
    kindGroupOf_.emplace(inner, entry->second);
    netsBefore_[innerGives ? outer : inner].push_back(innerGives ? inner : outer);
}

/// A net of this kind inside a port is one with `net`.
void Lowerer::meetKind(sir::SlotId net, NetKind inner) {
    const auto group = kindGroupOf_.find(net);
    if (group == kindGroupOf_.end()) return;
    auto& kind = kindGroups_[group->second].kind;
    kind = mergeKinds(inner, kind);
}

/// Gives the nets on both sides of the ports that a force keeps apart the kind
/// that Table 23-1 gives them, as when they are one net (23.3.3.7). So a force
/// changes no value but those that it shows on. A net after such a port that
/// is declared without a value of its own gets none: it shows a z that is
/// forced on the net before it, as the one net would.
void Lowerer::settleNetKinds() {
    std::set<sir::SlotId> own;
    std::vector<sir::SlotId> next;
    for (const auto& [net, group] : kindGroupOf_)
        if (hasOwnValue(design_.slot(net).kind) && own.insert(net).second) next.push_back(net);
    while (!next.empty()) {
        const auto net = next.back();
        next.pop_back();
        for (const auto before : netsBefore_[net])
            if (own.insert(before).second) next.push_back(before);
    }
    for (const auto& group : kindGroups_)
        for (const auto net : group.nets) {
            if (hasOwnValue(group.kind.kind) && !own.contains(net)) continue;
            auto& slot = design_.slot(net);
            slot.kind = group.kind.kind;
            slot.charge = group.kind.charge;
            if (slot.kind == sir::SlotKind::Trireg) strengthNets_.try_emplace(net, group.loc);
        }
}

void Lowerer::noteForce(const ast::ProceduralAssignStatement& force) {
    const auto* assignment = force.assignment.as_if<ast::AssignmentExpression>();
    if (!force.isForce || assignment == nullptr) return;
    std::vector<const ast::NetSymbol*> nets;
    namedNets(assignment->left(), nets);
    forcedNets_.insert(nets.begin(), nets.end());
}

bool Lowerer::publicNet(const ast::NetSymbol& net) {
    if (!isPublic_) return false;
    const auto path = net.getHierarchicalPath();
    if (isPublic_(path)) return true;
    if (!recordElement(net.getType()).has_value()) return false;
    std::vector<Leaf> leaves;
    structLeaves(net.getType(), "", leaves);
    return std::ranges::any_of(leaves,
                               [&](const Leaf& leaf) { return isPublic_(path + leaf.path); });
}

void Lowerer::separateForcedPorts(const ast::RootSymbol& root) {
    if (forcedNets_.empty() && !isPublic_) return;
    PortFlow flow(root);
    for (const auto* net : flow.nets)
        if (publicNet(*net)) forcedNets_.insert(net);
    // A member of a virtual interface stands for that net of each instance
    // of the interface that the handle may name (25.9).
    std::set<const ast::InstanceBodySymbol*> bodies;
    for (const auto* instance : flow.instances)
        bodies.insert(&instance->body);
    std::vector<const ast::NetSymbol*> members;
    for (const auto* net : forcedNets_) {
        const auto* scope = net->getParentScope();
        const auto* body =
            scope != nullptr ? scope->asSymbol().as_if<ast::InstanceBodySymbol>() : nullptr;
        if (body == nullptr || bodies.contains(body)) continue;
        for (const auto* instance : flow.instances)
            if (&instance->getDefinition() == &body->getDefinition())
                if (const auto* member = instance->body.find(net->name); member != nullptr)
                    if (const auto* same = member->as_if<ast::NetSymbol>()) members.push_back(same);
    }
    forcedNets_.insert(members.begin(), members.end());

    auto& groups = flow.groups;
    for (const auto* net : forcedNets_)
        groups.force(*net);
    for (const auto& [port, net] : flow.both)
        if (groups.forced(groups.root(net))) unloadedPorts_.insert(port);
    // A force shows on the nets that are one with the forced net and after
    // it. One of z leaves a net with a pull, a supply or a charge at that,
    // so such a net stays apart from a forced one before it too.
    std::set<std::size_t> shown;
    for (const auto* net : forcedNets_)
        shown.insert(groups.of(*net));
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& carry : flow.carries) {
            const auto from = groups.root(carry.from);
            const auto to = groups.root(carry.to);
            if (from == to || carry.path || separatePorts_.contains(carry.port)) continue;
            if (groups.forced(to) || (carry.pulled && shown.contains(from))) {
                separatePorts_.insert(carry.port);
                grew = true;
            } else if (shown.contains(from) && shown.insert(to).second) {
                grew = true;
            }
        }
    }
    for (const auto& carry : flow.carries)
        if (carry.input && groups.otherKind(groups.root(carry.to)) &&
            (separatePorts_.contains(carry.port) || shown.contains(groups.root(carry.from))))
            unloadedPorts_.insert(carry.port);
}

std::set<const ast::NetSymbol*> Lowerer::netsThroughPorts() const {
    PortFlow flow(*root_);
    std::set<std::size_t> given;
    for (const auto& carry : flow.carries)
        if (flow.groups.root(carry.from) != flow.groups.root(carry.to) && !carry.path &&
            mergedPorts_.contains(carry.port))
            given.insert(flow.groups.root(carry.to));
    std::set<const ast::NetSymbol*> nets;
    for (const auto* net : flow.nets)
        if (given.contains(flow.groups.of(*net))) nets.insert(net);
    return nets;
}

void Lowerer::relayPort(sir::ProcessId carrier,
                        const std::vector<std::pair<sir::SlotRange, sir::SlotRange>>& bits,
                        sir::SourceLoc where) {
    const auto flat = [&](const sir::SlotRange& bit) {
        return bit.firstElem * design_.slot(bit.slot).type.width + bit.lsb;
    };
    // A connection may take bits of several nets, each with a relay.
    std::map<std::pair<sir::SlotId, sir::SlotId>,
             std::vector<std::pair<std::uint32_t, std::uint32_t>>>
        parts;
    for (const auto& [from, to] : bits)
        parts[{from.slot, to.slot}].emplace_back(flat(from), flat(to));
    netPorts_.erase(carrier);
    auto id = carrier;
    for (auto& [nets, pairs] : parts) {
        const auto& [from, to] = nets;
        if (id == sir::kNone) {
            id = sir::ProcessId{static_cast<std::uint32_t>(design_.processes.size())};
            auto copy = design_.process(carrier);
            copy.name = processName(copy.name, "net");
            design_.processes.push_back(std::move(copy));
        }
        auto& relay = design_.process(id);
        relay.numTemps = 0;
        relay.triggers.clear();
        relay.writes.clear();
        relay.drives.clear();
        relay.blocks.assign(1, {});
        relay.strengthTriggers.assign(1, {from, 0, 0, 0, 0});
        std::vector<std::uint32_t> given;
        given.reserve(pairs.size());
        for (const auto& [bit, taker] : pairs)
            given.push_back(bit);
        publishBits(relay, from, given, where);
        strengthNets_.try_emplace(from, where);
        strengthNets_.try_emplace(to, where);
        pathRelays_[id] = {from, to, where, false, std::move(pairs)};
        id = sir::ProcessId{sir::kNone};
    }
}

bool Lowerer::forceNoted(sir::SlotId physical) {
    if (!forcedSlots_) {
        forcedSlots_.emplace();
        for (const auto* net : forcedNets_) {
            if (const auto slot = slots_.find(net); slot != slots_.end())
                forcedSlots_->insert(sir::physicalSlot(design_, slot->second));
            const auto first = structSlots_.find(net);
            if (first == structSlots_.end()) continue;
            std::vector<Leaf> leaves;
            structLeaves(net->getType(), "", leaves);
            for (std::uint32_t k = 0; k < leaves.size(); ++k)
                forcedSlots_->insert(
                    sir::physicalSlot(design_, sir::SlotId{first->second.index() + k}));
        }
    }
    return forcedSlots_->contains(physical);
}

}  // namespace kirimasim::front
