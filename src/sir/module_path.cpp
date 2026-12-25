// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/module_path.h"
#include "kirimasim/sir/static_condition.h"

#include <algorithm>
#include <map>
#include <ranges>
#include <set>
#include <tuple>
#include <utility>

namespace kirimasim::sir {
std::optional<ModulePathDelays>
normalizeModulePathDelays(std::span<const std::optional<std::uint64_t>> values) {
    ModulePathDelays d{};
    switch (values.size()) {
        case 1: d.fill(values[0]); return d;
        case 2: d = {values[0], values[1], values[0], values[0], values[1], values[1]}; break;
        case 3: d = {values[0], values[1], values[2], values[0], values[2], values[1]}; break;
        case 6: std::copy(values.begin(), values.end(), d.begin()); break;
        case 12: std::copy(values.begin(), values.end(), d.begin()); return d;
        default: return std::nullopt;
    }
    // Overflow is positive infinity, not optional's ordinary ordering.
    const auto earliest = [](auto a, auto b) { return !a ? b : !b ? a : std::min(a, b); };
    const auto latest = [](auto a, auto b) { return !a || !b ? std::nullopt : std::max(a, b); };
    d[6] = earliest(d[0], d[2]);
    d[7] = latest(d[0], d[3]);
    d[8] = earliest(d[1], d[4]);
    d[9] = latest(d[1], d[5]);
    d[10] = latest(d[2], d[4]);
    d[11] = earliest(d[3], d[5]);
    return d;
}

bool insideInstance(const Design& design, InstanceId inner, InstanceId outer) {
    // A parent comes before its children (the verifier's rule 9), so the
    // walk up ends.
    for (auto at = inner; at != kNone && at.index() < design.instances.size();
         at = design.instances[at.index()].parent)
        if (at == outer) return true;
    return false;
}

std::vector<ModulePathBit> modulePathBits(const ModulePath& path) {
    std::vector<ModulePathBit> bits;
    const auto source = [&](std::uint32_t k) {
        auto at = path.source;
        at.lsb += k;
        at.width = 1;
        return at;
    };
    for (std::uint32_t k = 0; k < path.destination.width; ++k) {
        const StrengthOriginId origin{path.origin.index() + k};
        if (path.edge != Edge::Any)
            bits.push_back({source(0), origin});
        else if (path.connection == ModulePathConnection::Parallel)
            bits.push_back({source(k), origin});
        else
            for (std::uint32_t i = 0; i < path.source.width; ++i)
                bits.push_back({source(i), origin});
    }
    return bits;
}

std::vector<VerifyError> verifyGateDelays(const Design& d) {
    std::vector<VerifyError> errors;
    std::set<ProcessId> processes;
    std::set<SlotId> tables;
    std::set<std::uint32_t> objects;
    for (std::size_t i = 0; i < d.gateDelays.size(); ++i) {
        const auto& gate = d.gateDelays[i];
        const auto bad = [&](const std::string& message) {
            errors.push_back({"gate-delay !g" + std::to_string(i), message, gate.loc});
        };
        if (gate.loc.line == 0 || gate.loc.file >= d.sources.size()) bad("invalid source location");
        if (gate.primitive.empty()) bad("gate-delay needs its primitive");
        if (gate.instance.index() >= d.instances.size()) {
            bad("gate-delay needs an instance");
            continue;
        }
        if (gate.process.index() >= d.processes.size() ||
            d.processes[gate.process.index()].kind != ProcessKind::Cont ||
            d.processes[gate.process.index()].instance != gate.instance) {
            bad("gate-delay process is not a continuous process of its instance");
            continue;
        }
        if (!processes.insert(gate.process).second) bad("process with two gate-delay rows");
        bool delayed = false;
        for (const auto& block : d.processes[gate.process.index()].blocks)
            for (const auto& in : block.instrs)
                delayed = delayed || in.op == Op::DriveDelay || in.op == Op::StrengthDriveDelay ||
                          in.op == Op::StrengthEdgeDelay;
        if (!delayed) bad("gate-delay process has no delayed write");
        if (gate.table.index() >= d.slots.size() || !tables.insert(gate.table).second) {
            bad("gate-delay needs a table of its own");
            continue;
        }
        const auto& table = d.slot(gate.table);
        if (table.kind != SlotKind::Var || table.instance != gate.instance ||
            table.viewOf != kNone || table.driverOf != kNone || table.subroutine != kNone ||
            !table.dims.empty() || table.type != u2(3 * kGateDelayBits))
            bad("gate-delay table is not a two-state variable of its instance of three delays");
        if (gate.object != UINT32_MAX && (!delayedRow(d, gate.object, DelayedObject::Primitive) ||
                                          !objects.insert(gate.object).second))
            bad("gate-delay needs a primitive of its own");
        for (const auto& drive : gate.drives)
            if (drive.instance.index() >= d.instances.size() || drive.port.empty())
                bad("gate-delay drives a port that is not named");
    }
    return errors;
}

std::vector<VerifyError> verifyLoadPoints(const Design& d) {
    std::vector<VerifyError> errors;
    const auto bit = [&](const SlotRange& r) {
        if (!validSlotRange(d, r) || r.width != 1) return false;
        const auto& slot = d.slot(r.slot);
        return slot.dims.empty() && slot.viewOf == kNone && isIntegral(slot.type) &&
               isFourState(slot.type) && r.lsb < slot.type.width && r.firstElem == 0;
    };
    for (std::size_t i = 0; i < d.interconnectNets.size(); ++i) {
        const auto& net = d.interconnectNets[i];
        const auto bad = [&](const std::string& message) {
            errors.push_back({"interconnect-net !c" + std::to_string(i), message, {}});
        };
        if (!bit(net.bit)) bad("interconnect-net needs one bit of a four-state net");
        for (const auto& name : net.names)
            if (name.instance.index() >= d.instances.size() || name.name.empty() ||
                name.direction > TerminalDirection::InOut)
                bad("interconnect-net has a name that is not of an instance");
    }
    // The node of each bit.
    std::map<std::pair<SlotId, std::uint32_t>, std::uint32_t> nodes;
    for (std::uint32_t n = 0; n < d.strengthNodes.size(); ++n)
        if (const auto& at = d.strengthNodes[n].target; at.firstElem == 0)
            nodes.try_emplace({at.slot, at.lsb}, n);
    const auto nodeOf = [&](const SlotRange& r) {
        const auto found = nodes.find({r.slot, r.lsb});
        return found == nodes.end() ? UINT32_MAX : found->second;
    };
    // P6 M8 step 2: the nodes that identity edges join to a root, at any
    // distance, are one net with it; whether only identity edges meet them
    // and all are of wire or tri nets. A component is no net: it holds
    // every bit of a vector.
    struct Joined {
        std::vector<std::uint8_t> nodes;
        bool alone = true;
    };
    std::map<std::uint32_t, Joined> joinedTo;
    const auto joined = [&](std::uint32_t root) -> const Joined& {
        if (const auto found = joinedTo.find(root); found != joinedTo.end()) return found->second;
        Joined made{std::vector<std::uint8_t>(d.strengthNodes.size(), 0), true};
        if (root >= d.strengthNodes.size()) {
            made.alone = false;
            return joinedTo.emplace(root, std::move(made)).first->second;
        }
        made.nodes[root] = 1;
        for (bool grew = true; grew;) {
            grew = false;
            for (const auto& edge : d.strengthEdges)
                if (edge.first < made.nodes.size() && edge.second < made.nodes.size() &&
                    made.nodes[edge.first] != made.nodes[edge.second]) {
                    made.nodes[edge.first] = made.nodes[edge.second] = 1;
                    grew = true;
                }
        }
        for (std::uint32_t n = 0; n < d.strengthNodes.size(); ++n)
            made.alone =
                made.alone && (made.nodes[n] == 0 || d.strengthNodes[n].kind == SlotKind::Wire ||
                               d.strengthNodes[n].kind == SlotKind::Tri);
        for (const auto& edge : d.strengthEdges)
            made.alone =
                made.alone && (edge.first >= made.nodes.size() || made.nodes[edge.first] == 0 ||
                               edge.kind == StrengthEdgeKind::Identity);
        return joinedTo.emplace(root, std::move(made)).first->second;
    };
    std::set<StrengthOriginId> origins;
    // The rows of each load bit, and the drivers they publish.
    std::map<std::pair<SlotId, std::uint32_t>, std::vector<std::size_t>> rowsOf;
    std::map<std::pair<SlotId, std::uint32_t>, std::set<StrengthOriginId>> published;
    for (std::size_t i = 0; i < d.loadPoints.size(); ++i) {
        const auto& point = d.loadPoints[i];
        const auto bad = [&](const std::string& message) {
            errors.push_back({"load-point !l" + std::to_string(i), message, point.loc});
        };
        if (point.loc.line == 0 || point.loc.file >= d.sources.size())
            bad("invalid source location");
        if (point.instance.index() >= d.instances.size() || point.port.empty()) {
            bad("load-point needs an instance and a port");
            continue;
        }
        if (!bit(point.load) || (d.slot(point.load.slot).kind != SlotKind::Wire &&
                                 d.slot(point.load.slot).kind != SlotKind::Tri)) {
            bad("load-point needs one bit of a wire or tri net");
            continue;
        }
        rowsOf[{point.load.slot, point.load.lsb}].push_back(i);
        if (point.net >= d.interconnectNets.size()) {
            bad("load-point needs its interconnect-net");
            continue;
        }
        const auto& net = d.interconnectNets[point.net];
        if (net.bit.slot == point.load.slot) bad("load-point reads its own net");
        if (std::ranges::none_of(net.names, [&](const InterconnectName& name) {
                return name.instance == point.instance && name.name == point.port &&
                       name.index == point.index &&
                       (name.direction == TerminalDirection::Input ||
                        name.direction == TerminalDirection::InOut);
            }))
            bad("load-point's port is not a name of its interconnect-net");
        if (point.origin.index() >= d.strengthOrigins.size() ||
            d.strengthOrigins[point.origin.index()].kind != StrengthOriginKind::Load ||
            d.strengthOrigins[point.origin.index()].node != nodeOf(point.load) ||
            !origins.insert(point.origin).second)
            bad("load-point origin is not a load origin of its bit of its own");
        // What it publishes: its net's bit, or the drivers of that bit
        // behind one source port or behind none.
        if (point.source == kWholeSource
                ? !point.drivers.empty()
                : point.source != kRestSource &&
                      (point.source >= net.names.size() ||
                       (net.names[point.source].direction != TerminalDirection::Output &&
                        net.names[point.source].direction != TerminalDirection::InOut)))
            bad("load-point source is not its whole net or a source port of it");
        auto& seen = published[{point.load.slot, point.load.lsb}];
        // P6 M8 step 2: the drivers of the bit, or of the bits that identity
        // edges join to it (one net).
        const auto& one = joined(nodeOf(net.bit));
        const auto on = [&](std::uint32_t n) { return n < one.nodes.size() && one.nodes[n] != 0; };
        for (const auto driver : point.drivers)
            if (driver.index() >= d.strengthOrigins.size() ||
                d.strengthOrigins[driver.index()].kind == StrengthOriginKind::Load ||
                !on(d.strengthOrigins[driver.index()].node) || !seen.insert(driver).second)
                bad("load-point driver is not a driver of its net's bit of its own");
        if (point.parent != kNoLoadPoint &&
            (point.parent >= i || d.loadPoints[point.parent].net != point.net ||
             d.loadPoints[point.parent].source != point.source))
            bad("load-point parent does not come before it on its net with its source");
        if (point.pulseError < point.pulseReject || point.pulseError > 100)
            bad("load-point pulse limits are not percentages with error at least reject");
    }
    // A bit publishes its net's whole value in one row, or its sources one
    // row each, on a bit whose node only identity edges join to others, all
    // of wire or tri nets (P6 M8 step 2: one net; no switch joins it).
    for (const auto& [bit, rows] : rowsOf) {
        const auto& first = d.loadPoints[rows.front()];
        std::set<std::uint32_t> sources;
        bool whole = false, apart = true;
        for (const auto r : rows) {
            const auto& row = d.loadPoints[r];
            whole = whole || row.source == kWholeSource;
            apart = apart && sources.insert(row.source).second && row.net == first.net &&
                    row.instance == first.instance && row.port == first.port &&
                    row.index == first.index &&
                    (row.source == kWholeSource || !row.drivers.empty());
        }
        // Apart only on a net with several sources, or with one and other
        // drivers.
        const auto sourceCount =
            first.net < d.interconnectNets.size() ? d.interconnectNets[first.net].sources : 0;
        apart = apart && (whole || sourceCount >= 2 || (sourceCount == 1 && rows.size() >= 2));
        const bool alone = whole || (first.net < d.interconnectNets.size() &&
                                     joined(nodeOf(d.interconnectNets[first.net].bit)).alone);
        if ((whole && rows.size() != 1) || !apart || !alone)
            errors.push_back({"load-point !l" + std::to_string(rows.front()),
                              "bit with rows that are not its whole net or its sources apart",
                              first.loc});
    }
    for (std::uint32_t o = 0; o < d.strengthOrigins.size(); ++o)
        if (d.strengthOrigins[o].kind == StrengthOriginKind::Load &&
            !origins.contains(StrengthOriginId{o}))
            errors.push_back({"strength origin !d" + std::to_string(o),
                              "load origin of no load-point row", d.strengthOrigins[o].loc});
    return errors;
}

std::vector<VerifyError> verifyNetDelays(const Design& d) {
    std::vector<VerifyError> errors;
    std::set<SlotId> seen;
    for (std::size_t i = 0; i < d.netDelays.size(); ++i) {
        const auto& row = d.netDelays[i];
        const auto bad = [&](const std::string& message) {
            errors.push_back({"net-delay !n" + std::to_string(i), message, row.loc});
        };
        if (row.net.index() >= d.slots.size()) {
            bad("net-delay net is out of range");
            continue;
        }
        const auto& net = d.slots[row.net.index()];
        if (net.kind == SlotKind::Var || net.viewOf != kNone || !isIntegral(net.type) ||
            !isFourState(net.type) || net.type.width == 0 || (net.flags & kNeedsStrength) == 0)
            bad("net-delay needs a whole physical four-state strength net");
        if (!seen.insert(row.net).second) bad("net with two net-delay rows");
        if (row.undelayed.index() >= d.slots.size() || row.undelayed == row.net ||
            !seen.insert(row.undelayed).second) {
            bad("net-delay needs a private net of its own for its drivers");
            continue;
        }
        const auto& undelayed = d.slots[row.undelayed.index()];
        if (undelayed.kind == SlotKind::Var || undelayed.viewOf != kNone ||
            undelayed.dims != net.dims || undelayed.type != net.type ||
            (undelayed.flags & kNeedsStrength) == 0)
            bad("net-delay private net does not match its net");
        if (row.relay.index() >= d.processes.size() ||
            d.processes[row.relay.index()].kind != ProcessKind::Cont) {
            bad("net-delay relay is not a continuous process");
            continue;
        }
        // The nodes of the net, bit by bit.
        const auto bits = static_cast<std::uint32_t>(elementCount(net) * net.type.width);
        std::vector<std::uint32_t> nodes(bits, UINT32_MAX);
        for (std::uint32_t n = 0; n < d.strengthNodes.size(); ++n) {
            const auto& at = d.strengthNodes[n].target;
            if (at.slot == row.net && at.firstElem < elementCount(net) && at.lsb < net.type.width)
                nodes[at.firstElem * net.type.width + at.lsb] = n;
        }
        if (std::ranges::find(nodes, UINT32_MAX) != nodes.end()) {
            bad("net-delay net has no strength node for each bit");
            continue;
        }
        const auto onNet = [&](std::uint32_t node) {
            return std::ranges::find(nodes, node) != nodes.end();
        };
        // A network joins the undelayed net, never the net its readers see
        // (P6 M5, O16).
        for (const auto& edge : d.strengthEdges)
            if (onNet(edge.first) || onNet(edge.second)) bad("net with a delay joined by a switch");
        if (row.origin.index() > d.strengthOrigins.size() ||
            d.strengthOrigins.size() - row.origin.index() < bits) {
            bad("net-delay origins are out of range");
            continue;
        }
        for (std::uint32_t bit = 0; bit < bits; ++bit) {
            const auto& origin = d.strengthOrigins[row.origin.index() + bit];
            if (origin.kind != StrengthOriginKind::Process || origin.owner != row.relay ||
                origin.node != nodes[bit])
                bad("net-delay origin is not the relay's driver of its bit");
        }
        // Every process driver of the net is the relay: the delay applies
        // to the resolved value of all of them (28.16).
        for (std::uint32_t o = 0; o < d.strengthOrigins.size(); ++o) {
            const auto& origin = d.strengthOrigins[o];
            if (origin.kind == StrengthOriginKind::Process && onNet(origin.node) &&
                (o < row.origin.index() || o - row.origin.index() >= bits))
                bad("net with a delay has a driver other than its relay");
        }
    }
    return errors;
}

bool writtenTerminalValid(const Design& d, const WrittenTerminal& terminal, InstanceId instance) {
    if (terminal.direction > TerminalDirection::InOut) return false;
    if (terminal.select == TerminalSelect::Expression) return terminal.declaration == kNone;
    if (terminal.select > TerminalSelect::Expression ||
        terminal.declaration.index() >= d.slots.size())
        return false;
    const auto& slot = d.slot(terminal.declaration);
    return slot.instance == instance && slot.subroutine == kNone && isIntegral(slot.type);
}

namespace {
/// The delays of the transitions when a design runs with `member` of each.
std::optional<ModulePathDelays> delaysOf(const PathDeclaration& written, std::int32_t member) {
    std::vector<std::optional<std::uint64_t>> values;
    values.reserve(written.delays.size());
    for (const auto& delay : written.delays)
        values.emplace_back(static_cast<std::uint64_t>(delay.of(member)));
    return normalizeModulePathDelays(values);
}
}  // namespace

std::vector<VerifyError> verifyModulePaths(const Design& d) {
    std::vector<VerifyError> errors;
    // P6 M7: the path declarations, made with reflection on (SIR_SPEC.md 6).
    if (!d.foreignReflection && !d.pathDeclarations.empty())
        errors.push_back({"path declarations", "path declaration rows without reflection", {}});
    for (std::size_t i = 0; i < d.pathDeclarations.size(); ++i) {
        const auto& written = d.pathDeclarations[i];
        const auto bad = [&](const std::string& message) {
            errors.push_back({"path declaration !q" + std::to_string(i), message, written.loc});
        };
        if (written.loc.line == 0 || written.loc.column == 0 ||
            written.loc.file >= d.sources.size())
            bad("invalid source location");
        if (written.instance.index() >= d.instances.size() ||
            d.instance(written.instance).kind != InstanceKind::Module) {
            bad("path declaration needs a module instance");
            continue;
        }
        if (written.connection > ModulePathConnection::Full ||
            written.enable > ModulePathEnable::IfNone || written.edge > Edge::Both ||
            written.polarity > PathPolarity::Negative ||
            written.dataPolarity > PathPolarity::Negative)
            bad("invalid path declaration kind");
        if (written.inputs.empty() || written.outputs.empty())
            bad("path declaration needs inputs and outputs");
        // 30.4.2: a source is an input or inout port, a destination an
        // output or inout port.
        for (const auto& input : written.inputs)
            if (!writtenTerminalValid(d, input, written.instance) ||
                input.select == TerminalSelect::Expression ||
                (input.direction != TerminalDirection::Input &&
                 input.direction != TerminalDirection::InOut))
                bad("invalid path declaration input");
        for (const auto& output : written.outputs)
            if (!writtenTerminalValid(d, output, written.instance) ||
                output.select == TerminalSelect::Expression ||
                (output.direction != TerminalDirection::Output &&
                 output.direction != TerminalDirection::InOut))
                bad("invalid path declaration output");
        // A data source belongs to an edge-sensitive path (30.4.3). It is
        // no terminal: it names its net by the slot that names it, which
        // the net a port connects may share, and has its port's direction;
        // an expression has none.
        if (const auto& data = written.data;
            data && (written.edge == Edge::Any || data->direction > TerminalDirection::InOut ||
                     (data->select == TerminalSelect::Expression &&
                      data->direction != TerminalDirection::None) ||
                     (data->select == TerminalSelect::Expression
                          ? data->declaration != kNone
                          : data->select > TerminalSelect::Expression ||
                                data->declaration.index() >= d.slots.size() ||
                                !isIntegral(d.slot(data->declaration).type))))
            bad("invalid path declaration data source");
        if (!written.data && written.dataPolarity != PathPolarity::Unknown)
            bad("data polarity without a data source");
        if (!delayedRow(d, written.object, DelayedObject::Path))
            bad("the object of a path declaration is no module path");
        if ((!written.delays.empty() && !delaysOf(written, -1)) ||
            (!written.limits.empty() && written.limits.size() != 2))
            bad("invalid number of min:typ:max delays or limits");
    }
    // The terminals as written: their declarations and the bits they name.
    const auto pairKey = [](const ModulePath& p) {
        return std::tuple{p.instance,         p.sourceDeclaration,      p.source.lsb,
                          p.source.width,     p.destinationDeclaration, p.destination.lsb,
                          p.destination.width};
    };
    for (std::size_t i = 0; i < d.subroutines.size(); ++i) {
        const auto& condition = d.subroutines[i];
        if (!isStaticEvaluator(condition.kind)) continue;
        const bool input = condition.kind == SubroutineKind::ClockingSource;
        const auto bad = [&](const std::string& message) {
            errors.push_back(
                {(input ? "clocking input @" : "module-path condition @") + std::to_string(i),
                 message, condition.loc});
        };
        const bool validReturn =
            input ? isIntegral(condition.returnType) : condition.returnType == u4(1);
        if (!validReturn || condition.automatic || condition.mayWait || !condition.params.empty() ||
            !condition.frame.empty() || condition.frameOf.kind != Owner::Kind::None ||
            condition.classRole != ClassRole::None || condition.classOwner != kNone ||
            !condition.activation.scopes.empty() || condition.activation.root != kNone ||
            !condition.activation.extents.empty() || condition.activation.inheritCaptures)
            bad(input ? "clocking source needs a static frame-free integral evaluator"
                      : "path condition needs a static frame-free four-state one-bit evaluator");
        std::vector<std::size_t> incoming(condition.blocks.size());
        for (const auto& block : condition.blocks) {
            for (const auto& param : block.params)
                if (!isIntegral(param.type)) bad("path condition needs integral block values");
            for (const auto& in : block.instrs) {
                if (!staticIntegralConditionOp(in.op) ||
                    (in.type.kind != TypeKind::Void && !isIntegral(in.type)))
                    bad("effectful or nonintegral path-condition instruction");
                for (std::size_t n = 0; n < in.operands.size(); ++n) {
                    const auto& operand = in.operands[n];
                    if (operand.kind == Operand::Kind::Slot) {
                        if (operand.id >= d.slots.size()) continue;
                        const auto& slot = d.slots[operand.id];
                        if ((in.op != Op::Load && in.op != Op::LoadElem) || n != 0 ||
                            (!input && slot.instance != condition.instance) ||
                            slot.subroutine != kNone || slot.driverOf != kNone ||
                            !isIntegral(slot.type))
                            bad(input
                                    ? "clocking input needs a public integral read binding"
                                    : "path condition needs a local public integral read binding");
                        auto root = operand.id;
                        std::size_t depth = 0;
                        while (root < d.slots.size() && d.slots[root].viewOf != kNone &&
                               depth++ < d.slots.size())
                            root = d.slots[root].viewOf.index();
                        if (root >= d.slots.size() || depth > d.slots.size() ||
                            d.slots[root].driverOf != kNone || d.slots[root].subroutine != kNone ||
                            !isIntegral(d.slots[root].type))
                            bad("path condition read binding has no public integral root");
                    } else if (operand.kind == Operand::Kind::Const) {
                        if (operand.id < d.constants.size() &&
                            !isIntegral(d.constants[operand.id].type))
                            bad("nonintegral path-condition constant");
                    } else if (operand.kind == Operand::Kind::Block) {
                        if ((in.op != Op::Br && in.op != Op::BrIf) ||
                            operand.id >= condition.blocks.size())
                            bad("invalid path-condition control flow");
                        else
                            ++incoming[operand.id];
                    } else if (operand.kind != Operand::Kind::Temp &&
                               !(in.op == Op::CondX && operand.kind == Operand::Kind::Text)) {
                        bad("path condition may not use frames, calls or foreign references");
                    }
                    if ((in.op == Op::LoadElem && n > 0) ||
                        (!input &&
                         (in.op == Op::Bitsel || in.op == Op::Partsel || in.op == Op::IdxPartsel) &&
                         n == 1)) {
                        if (operand.kind != Operand::Kind::Const)
                            bad("path condition needs constant selections");
                    }
                }
            }
        }
        std::vector<std::uint32_t> ready;
        ready.reserve(condition.blocks.size());
        for (std::size_t b = 0; b < incoming.size(); ++b)
            if (incoming[b] == 0) ready.push_back(static_cast<std::uint32_t>(b));
        for (std::size_t n = 0; n < ready.size(); ++n)
            for (const auto& in : condition.blocks[ready[n]].instrs)
                for (const auto& operand : in.operands)
                    if (operand.kind == Operand::Kind::Block && operand.id < incoming.size() &&
                        incoming[operand.id] > 0) {
                        --incoming[operand.id];
                        if (incoming[operand.id] == 0) ready.push_back(operand.id);
                    }
        if (ready.size() != condition.blocks.size()) bad("cyclic path-condition control flow");
    }
    const auto terminal = [&](SlotRange at) {
        if (at.slot.index() >= d.slots.size()) return false;
        const auto& slot = d.slot(at.slot);
        return at.numElems == 1 && at.width != 0 && at.firstElem < elementCount(slot) &&
               at.lsb < slot.type.width && at.width <= slot.type.width - at.lsb &&
               isIntegral(slot.type) && (isFourState(slot.type) || slot.kind == SlotKind::Var) &&
               slot.viewOf == kNone;
    };
    // P6 M2 (O15): the style and showcancelled setting of each destination
    // bit, from its first row.
    std::map<std::tuple<SlotId, std::uint32_t, std::uint32_t>, std::pair<bool, bool>> pulseFlags;
    // The instances whose processes write each slot, and those that own an
    // origin on it.
    std::map<SlotId, std::vector<InstanceId>> writers, owners;
    if (!d.modulePaths.empty()) {
        for (const auto& process : d.processes)
            for (const auto& w : process.writes)
                writers[w.slot].push_back(process.instance);
        for (const auto& root : d.strengthOrigins)
            if (root.node < d.strengthNodes.size() && root.owner.index() < d.processes.size())
                owners[d.strengthNodes[root.node].target.slot].push_back(
                    d.process(root.owner).instance);
    }
    for (std::size_t i = 0; i < d.modulePaths.size(); ++i) {
        const auto& path = d.modulePaths[i];
        const auto bad = [&](const std::string& message) {
            errors.push_back({"module path !p" + std::to_string(i), message, path.loc});
        };
        // 30.7: the error limit is never below the reject limit; 30.7.2:
        // percentages run from 0 to 100.
        if (path.pulseLimits != ModulePathPulseLimits::Percent &&
            path.pulseLimits != ModulePathPulseLimits::Ticks)
            bad("invalid module-path pulse limits");
        else if (path.pulseError < path.pulseReject ||
                 (path.pulseLimits == ModulePathPulseLimits::Percent && path.pulseError > 100))
            bad("module-path pulse limits out of order or past 100%");
        for (std::uint32_t k = 0; k < path.destination.width; ++k) {
            const auto [at, inserted] =
                pulseFlags.try_emplace(std::tuple{path.destination.slot, path.destination.firstElem,
                                                  path.destination.lsb + k},
                                       path.onDetect, path.showCancelled);
            if (!inserted && at->second != std::pair{path.onDetect, path.showCancelled}) {
                bad("module paths to one destination bit disagree on its pulse style or "
                    "showcancelled setting");
                break;
            }
        }
        if (path.loc.line == 0 || path.loc.column == 0 || path.loc.file >= d.sources.size())
            bad("invalid source location");
        if (path.instance.index() >= d.instances.size() ||
            d.instance(path.instance).kind != InstanceKind::Module)
            bad("module path needs a module instance");
        if (path.edge != Edge::Any && path.edge != Edge::Pos && path.edge != Edge::Neg &&
            path.edge != Edge::Both)
            bad("invalid module-path edge");
        if (path.connection != ModulePathConnection::Parallel &&
            path.connection != ModulePathConnection::Full)
            bad("invalid module-path connection");
        // A variable destination is a variable's port (O12).
        const bool variable = path.destination.slot.index() < d.slots.size() &&
                              d.slot(path.destination.slot).kind == SlotKind::Var;
        const auto declaration = [&](SlotId id, SlotRange physical, bool mayBeVariable) {
            if (id.index() >= d.slots.size()) return false;
            const auto& local = d.slot(id);
            if (local.instance != path.instance ||
                (local.kind == SlotKind::Var && !mayBeVariable) || local.driverOf != kNone ||
                local.subroutine != kNone || !isIntegral(local.type) ||
                (!isFourState(local.type) && !mayBeVariable) ||
                physical.slot.index() >= d.slots.size() ||
                local.type.width != d.slot(physical.slot).type.width)
                return false;
            auto root = id;
            std::size_t depth = 0;
            while (root.index() < d.slots.size() && d.slot(root).viewOf != kNone &&
                   depth++ < d.slots.size())
                root = d.slot(root).viewOf;
            return depth <= d.slots.size() && root.index() < d.slots.size() &&
                   root == physical.slot;
        };
        if ((path.sourceDeclaration == kNone) != (path.destinationDeclaration == kNone) ||
            (path.sourceDeclaration != kNone &&
             (!declaration(path.sourceDeclaration, path.source, false) ||
              !declaration(path.destinationDeclaration, path.destination, variable))))
            bad("invalid module-path declaration identity or physical binding");
        if (path.enable != ModulePathEnable::Always && path.enable != ModulePathEnable::Condition &&
            path.enable != ModulePathEnable::IfNone)
            bad("invalid module-path enable kind");
        // P6 M7: with reflection on, each row names its path declaration,
        // which agrees with it and names its terminals' declarations.
        if ((path.declaration != UINT32_MAX) != d.foreignReflection) {
            bad("module-path declaration row with reflection, and only then");
        } else if (path.declaration != UINT32_MAX) {
            const auto names = [](const std::vector<WrittenTerminal>& terminals, SlotId id) {
                return std::ranges::any_of(
                    terminals, [&](const WrittenTerminal& t) { return t.declaration == id; });
            };
            if (path.declaration >= d.pathDeclarations.size())
                bad("module-path declaration row out of range");
            else if (const auto& written = d.pathDeclarations[path.declaration];
                     written.instance != path.instance || written.connection != path.connection ||
                     written.enable != path.enable || written.edge != path.edge ||
                     !names(written.inputs, path.sourceDeclaration) ||
                     !names(written.outputs, path.destinationDeclaration))
                bad("module-path row disagrees with its declaration row");
            else if (!written.delays.empty() &&
                     delaysOf(written, d.delayMember) != std::optional(path.delays))
                bad("module-path delays are not those that the design runs with");
            else if (!written.limits.empty() &&
                     (path.pulseLimits != ModulePathPulseLimits::Ticks ||
                      static_cast<std::uint64_t>(written.limits.front().of(d.delayMember)) !=
                          path.pulseReject ||
                      static_cast<std::uint64_t>(written.limits.back().of(d.delayMember)) !=
                          path.pulseError))
                bad("module-path pulse limits are not those that the design runs with");
        }
        if (path.enable == ModulePathEnable::Always) {
            if (path.condition != kNone || path.group != UINT32_MAX)
                bad("unconditional path has condition/group metadata");
        } else {
            // A conditional path may be edge-sensitive (30.4.4.3); the
            // fallback is a simple path (30.4.4.4).
            if (path.group == UINT32_MAX) bad("conditional/fallback path needs a group");
            if (path.enable == ModulePathEnable::IfNone && path.edge != Edge::Any)
                bad("fallback path needs a simple path");
            if (path.sourceDeclaration == kNone)
                bad("conditional/fallback path needs local declaration identities");
            if (path.enable == ModulePathEnable::Condition) {
                if (path.condition.index() >= d.subroutines.size() ||
                    d.subroutine(path.condition).kind != SubroutineKind::PathCondition ||
                    d.subroutine(path.condition).instance != path.instance)
                    bad("invalid or foreign module-path condition");
            } else if (path.condition != kNone) {
                bad("fallback path has an evaluator");
            }
            for (const auto& other : d.modulePaths) {
                const bool samePair = pairKey(path) == pairKey(other);
                if (other.enable != ModulePathEnable::Always &&
                    (other.group == path.group) != samePair)
                    bad("module-path group disagrees with owner/source/destination");
                const bool legacySamePair =
                    other.sourceDeclaration == kNone && other.instance == path.instance &&
                    other.origin == path.origin && other.source == path.source;
                // An unconditional edge-sensitive path may stand beside
                // the fallback (O12); a simple one may not (30.4.4.4).
                if ((samePair || legacySamePair) && path.enable == ModulePathEnable::IfNone &&
                    other.enable == ModulePathEnable::Always && other.edge == Edge::Any)
                    bad("fallback overlaps an unconditional simple path");
            }
        }
        if (!terminal(path.source) || !terminal(path.destination) || !terminal(path.functional)) {
            bad("module path needs four-state terminal ranges and a functional range");
            continue;
        }
        // 30.4.5: a parallel connection pairs equal widths; 30.4.3: an
        // edge-sensitive one has a one-bit destination.
        if (path.connection == ModulePathConnection::Parallel &&
            (path.source.width != path.destination.width ||
             (path.edge != Edge::Any && path.destination.width != 1)))
            bad("parallel module path needs equal widths, and one bit when edge-sensitive");
        const auto& source = d.slot(path.source.slot);
        const auto& destination = d.slot(path.destination.slot);
        const auto& functional = d.slot(path.functional.slot);
        if (source.kind == SlotKind::Var || source.driverOf != kNone)
            bad("module-path source must be a public net");
        if ((destination.kind != SlotKind::Wire && destination.kind != SlotKind::Tri &&
             !variable) ||
            destination.driverOf != kNone)
            bad("module-path destination must be a public wire, tri or variable");
        // P6 M1 (O12): the drivers inside the cell drive a private net, and
        // a relay publishes its resolved value bit by bit as the path's
        // origins. A variable is its own functional value; its relay
        // publishes it on the private net that its port copies out.
        if (variable
                ? path.functional != path.destination
                : functional.kind != SlotKind::Wire || functional.driverOf != kNone ||
                      functional.type != destination.type || functional.instance != path.instance ||
                      (functional.flags & kNeedsStrength) == 0 || path.functional.firstElem != 0 ||
                      path.functional.lsb != path.destination.lsb ||
                      path.functional.width != path.destination.width ||
                      elementCount(functional) != 1 ||
                      path.functional.slot == path.destination.slot)
            bad("module path needs the private net of the drivers inside its cell");
        if (path.functionalOwner.index() >= d.processes.size()) {
            bad("module path needs the origin of its relay");
            continue;
        }
        const auto& relay = d.process(path.functionalOwner);
        if (relay.kind != ProcessKind::Cont || relay.parent.kind != Owner::Kind::None ||
            relay.instance != path.instance || !relay.writes.empty())
            bad("module path needs a static relay in its cell");
        // What each publication of the relay publishes: a bit of the private
        // net, or of the variable made strong.
        std::map<std::uint32_t, SlotRange> loaded;
        std::map<std::uint32_t, std::vector<std::optional<SlotRange>>> published;
        for (const auto& block : relay.blocks)
            for (const auto& in : block.instrs) {
                if (in.op == (variable ? Op::Load : Op::StrengthLoad) && in.result != kNone &&
                    !in.operands.empty() && in.operands[0].kind == Operand::Kind::Slot)
                    loaded[in.result.index()] = {in.operands[0].asSlot(), 0, 1, in.operands[0].lsb,
                                                 in.operands[0].width};
                if (variable && in.op == Op::To4 && in.result != kNone && in.operands.size() == 1 &&
                    in.operands[0].kind == Operand::Kind::Temp &&
                    loaded.contains(in.operands[0].id))
                    loaded[in.result.index()] = loaded.at(in.operands[0].id);
                if (variable && in.op == Op::StrengthMake && in.result != kNone &&
                    in.operands.size() == 3 && in.operands[0].kind == Operand::Kind::Temp &&
                    loaded.contains(in.operands[0].id) &&
                    std::ranges::all_of(in.operands | std::views::drop(1), [&](const auto& o) {
                        return o.kind == Operand::Kind::Const && o.id < d.constants.size() &&
                               !d.constants[o.id].aWords.empty() &&
                               d.constants[o.id].aWords[0] == 6;
                    }))
                    loaded[in.result.index()] = loaded.at(in.operands[0].id);
                if (in.op == Op::StrengthDrive && in.operands.size() == 2 &&
                    in.operands[0].kind == Operand::Kind::StrengthOrigin) {
                    const auto value = in.operands[1].kind == Operand::Kind::Temp
                                           ? loaded.find(in.operands[1].id)
                                           : loaded.end();
                    published[in.operands[0].id].push_back(
                        value == loaded.end() ? std::nullopt : std::optional{value->second});
                }
            }
        for (std::uint32_t k = 0; k < path.destination.width; ++k) {
            const auto id = std::uint64_t{path.origin.index()} + k;
            if (path.origin == kNone || id >= d.strengthOrigins.size()) {
                bad("module-path origin out of range");
                break;
            }
            const auto& origin = d.strengthOrigins[id];
            if (origin.kind != StrengthOriginKind::Process ||
                origin.owner != path.functionalOwner || origin.node >= d.strengthNodes.size()) {
                bad("module path needs the origin of its relay");
                break;
            }
            // The relay drives the destination bit, or, in a cell nested in
            // another that delays the same destination, the outer cell's
            // private net; a variable's relay, a bit of the private net
            // that only it drives.
            auto bit = path.destination;
            bit.lsb += k;
            bit.width = 1;
            const auto& node = d.strengthNodes[origin.node];
            const auto privatePort = [&] {
                const auto at = node.target.slot;
                if (at.index() >= d.slots.size() || at == path.destination.slot) return false;
                const auto& port = d.slot(at);
                return port.kind == SlotKind::Wire && port.driverOf == kNone &&
                       port.viewOf == kNone &&
                       port.type == (isFourState(destination.type)
                                         ? destination.type
                                         : otherDomain(destination.type)) &&
                       port.instance == path.instance && (port.flags & kNeedsStrength) != 0 &&
                       elementCount(port) == 1 && node.target.firstElem == 0 &&
                       node.target.lsb == bit.lsb && node.target.width == 1 &&
                       std::ranges::none_of(d.processes,
                                            [&](const auto& p) {
                                                return std::ranges::any_of(
                                                    p.writes,
                                                    [&](const auto& w) { return w.slot == at; });
                                            }) &&
                       std::ranges::all_of(d.strengthOrigins, [&](const auto& other) {
                           return other.node >= d.strengthNodes.size() ||
                                  d.strengthNodes[other.node].target.slot != at ||
                                  other.owner == path.functionalOwner;
                       });
            };
            // A delay declared on the destination (O13): the relay drives
            // the private net of the net's drivers instead.
            const auto undelayed = [&] {
                return std::ranges::any_of(d.netDelays, [&](const auto& row) {
                    auto inside = bit;
                    inside.slot = row.undelayed;
                    return row.net == path.destination.slot && node.target == inside;
                });
            };
            if (variable ? !privatePort()
                         : node.target != bit && !undelayed() &&
                               std::ranges::none_of(d.modulePaths, [&](const auto& outer) {
                                   auto inside = bit;
                                   inside.slot = outer.functional.slot;
                                   return outer.destination.slot == path.destination.slot &&
                                          outer.instance != path.instance &&
                                          insideInstance(d, path.instance, outer.instance) &&
                                          node.target == inside;
                               }))
                bad("module-path destination disagrees with origin");
            // P6 M8 step 1 (O12): the destination's component may have
            // edges; the network resolves the path's origin with the others.
            auto from = path.functional;
            from.lsb += k;
            from.width = 1;
            const auto drive = published.find(static_cast<std::uint32_t>(id));
            if (drive == published.end() || drive->second.size() != 1 ||
                drive->second.front() != std::optional{from})
                bad("module-path relay must publish each bit of its private net once");
        }
        // Every driver of the private net is inside the cell. A variable
        // keeps its procedural meaning, and its writers stay where they are.
        if (variable) continue;
        for (const auto* drivers : {&writers, &owners})
            if (const auto found = drivers->find(path.functional.slot); found != drivers->end())
                for (const auto instance : found->second)
                    if (!insideInstance(d, instance, path.instance))
                        bad("module-path private net driven from outside its cell");
    }
    return errors;
}
}  // namespace kirimasim::sir
