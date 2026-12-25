// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The extended VCD tasks (IEEE 1800-2023 21.7.3; WAVEFORM.md 9): the calls,
// and the ports of the instances that a $dumpports call names, with the
// drivers of inout ports on each side.

#include <algorithm>
#include <cstdint>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/PortSymbols.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

namespace {

/// The signals of the ports of a module, in order. A port made of several has
/// an entry for each of them, with its name (21.7.4.2).
std::vector<DumpedSignal> dumpedSignals(const ast::InstanceBodySymbol& body) {
    std::vector<DumpedSignal> signals;
    for (const auto* port : connectedPorts(body)) {
        if (port->direction == ast::ArgumentDirection::Ref || port->isNullPort) continue;
        const auto add = [&](const auto& self, const ast::Expression& e) -> void {
            if (const auto* several = e.as_if<ast::ConcatenationExpression>()) {
                for (const auto* one : several->operands())
                    self(self, *one);
                return;
            }
            const auto* symbol = selectedSymbol(e);
            signals.push_back({symbol != nullptr ? symbol->name : port->name, port->direction,
                               e.type, &e, namedSymbol(e)});
        };
        const auto* expression = port->getInternalExpr();
        if (expression != nullptr && expression->kind == ast::ExpressionKind::Concatenation)
            add(add, *expression);
        else
            signals.push_back(
                {port->name, port->direction, &port->getType(), expression,
                 expression != nullptr ? namedSymbol(*expression) : port->internalSymbol});
    }
    return signals;
}

}  // namespace

bool Lowerer::lowerDumpPorts(const std::string& name, std::span<const ast::Expression* const> args,
                             const ast::CallExpression& call, slang::SourceLocation sl) {
    if (!name.starts_with("$dumpports")) return false;
    std::vector<sir::Operand> ops{sir::Operand::str(name)};
    // A name is any value that a string can be (21.7.3.1); slang gives the
    // symbol that the last argument of $dumpports names.
    const auto file = [&](const ast::Expression& e) {
        const auto* named = e.as_if<ast::ArbitrarySymbolExpression>();
        const auto value = named == nullptr
                               ? lowerExpr(e)
                               : lowerExpr(ast::NamedValueExpression(
                                     named->symbol->as<ast::ValueSymbol>(), e.sourceRange));
        ops.push_back(coerce(value, sir::Type{sir::TypeKind::String, 0}, sl).op);
    };
    if (name != "$dumpports") {
        // ([size, ][file]): every file when none is named.
        for (const auto* arg : args)
            if (name == "$dumpportslimit" && ops.size() == 1)
                ops.push_back(coerce(lowerExpr(*arg), sir::u2(64), arg->sourceRange.start()).op);
            else
                file(*arg);
        emitVoid(sir::Op::Syscall, std::move(ops), sl);
        return true;
    }
    // ([instance...][, file]): the instance that holds the call and
    // dumpports.vcd when they are not given.
    std::vector<const ast::InstanceSymbol*> scopes;
    ops.push_back(sir::Operand::str(sourceText(call.sourceRange)));
    for (const auto* arg : args) {
        if (arg->kind == ast::ExpressionKind::EmptyArgument) continue;
        const auto* named = arg->as_if<ast::ArbitrarySymbolExpression>();
        const auto* instance =
            named != nullptr ? named->symbol->as_if<ast::InstanceSymbol>() : nullptr;
        if (instance == nullptr) {
            file(*arg);
            continue;
        }
        if (std::ranges::contains(scopes, instance))
            error(arg->sourceRange.start(), "$dumpports names the scope '" +
                                                instance->getHierarchicalPath() +
                                                "' twice (IEEE 1800-2023 21.7.3.1)");
        scopes.push_back(instance);
    }
    if (ops.size() == 2) ops.push_back(stringConstant("dumpports.vcd").op);
    if (scopes.empty()) {
        auto around = instance_;
        while (design_.instance(around).kind == sir::InstanceKind::Checker)
            around = design_.instance(around).parent;
        const auto* symbol = instanceSyms_[around.index()];
        const auto* instance = symbol == nullptr ? nullptr : symbol->as_if<ast::InstanceSymbol>();
        if (instance == nullptr) unsupported(sl, "$dumpports outside a module");
        scopes.push_back(instance);
    }
    for (const auto* instance : scopes) {
        noteDumpedPorts(*instance, sl);
        const Val row = constant(sir::u2(32), 0);
        dumpRefs_.push_back({row.op.asConst(), instance, true});
        ops.push_back(sir::Operand::str("scope"));
        ops.push_back(row.op);
    }
    emitVoid(sir::Op::Syscall, std::move(ops), sl);
    return true;
}

std::optional<std::vector<sir::SlotRange>> Lowerer::dumpedBits(const DumpedSignal& signal) {
    const auto& type = *signal.type;
    if (!type.isIntegral() && !type.isFloating()) return std::nullopt;
    if (type.isFloating()) {
        const auto place = signal.symbol == nullptr ? std::optional<StaticPlace>{}
                                                    : staticPlace(*signal.symbol, false);
        if (!place) return std::nullopt;
        return std::vector{sir::SlotRange{sir::physicalSlot(design_, place->first)}};
    }
    std::vector<sir::SlotRange> bits;
    if (signal.symbol != nullptr) {
        auto place = staticPlace(*signal.symbol, false);
        if (!place || !placeBits(type, *place, bits)) return std::nullopt;
    } else if (signal.expression != nullptr) {
        auto named = staticNetBits(*signal.expression, false);
        if (!named) return std::nullopt;
        bits = std::move(*named);
    }
    if (bits.size() != type.getBitWidth()) return std::nullopt;
    return bits;
}

void Lowerer::noteDumpedPorts(const ast::InstanceSymbol& instance, slang::SourceLocation sl) {
    // The strengths of the nets behind the ports are kept (21.7.4.3).
    if (!dumpedPorts_.insert(&instance).second) return;
    for (const auto& signal : dumpedSignals(instance.body)) {
        const auto bits = dumpedBits(signal);
        if (!bits || signal.type->isFloating()) continue;
        for (const auto& bit : *bits) {
            const auto& slot = design_.slot(bit.slot);
            if (slot.kind != sir::SlotKind::Var && slot.kind != sir::SlotKind::Nettype &&
                sir::isFourState(slot.type))
                strengthNets_.try_emplace(bit.slot, loc(sl));
        }
    }
}

void Lowerer::finishDumpPorts() {
    if (dumpedPorts_.empty() || numErrors_ != 0) return;
    // The nodes that are one net, and the drivers of each of these nets. A
    // driver is inside a module when the process that makes its value is
    // there or in an instance below.
    std::vector<std::uint32_t> net(design_.strengthNodes.size());
    std::iota(net.begin(), net.end(), 0U);
    const auto find = [&](std::uint32_t node) {
        while (net[node] != node)
            node = net[node] = net[net[node]];
        return node;
    };
    for (const auto& edge : design_.strengthEdges)
        if (edge.kind == sir::StrengthEdgeKind::Identity) net[find(edge.first)] = find(edge.second);
    std::map<sir::SlotId, sir::InstanceId> writers;
    for (const auto& process : design_.processes)
        if (process.kind == sir::ProcessKind::Cont)
            for (const auto& range : process.writes)
                if (design_.slot(range.slot).driverOf != sir::kNone)
                    writers.try_emplace(range.slot, process.instance);
    std::map<std::uint32_t, std::vector<std::pair<sir::StrengthOriginId, sir::InstanceId>>> drivers;
    for (std::uint32_t i = 0; i < design_.strengthOrigins.size(); ++i) {
        const auto& origin = design_.strengthOrigins[i];
        if (origin.kind != sir::StrengthOriginKind::Process) continue;
        auto instance = design_.process(origin.owner).instance;
        if (const auto source = originDrivers_.find(sir::StrengthOriginId{i});
            source != originDrivers_.end())
            if (const auto writer = writers.find(source->second); writer != writers.end())
                instance = writer->second;
        drivers[find(origin.node)].emplace_back(sir::StrengthOriginId{i}, instance);
    }
    std::map<sir::SlotId, std::uint32_t> firstNode;
    for (std::uint32_t i = 0; i < design_.strengthNodes.size(); ++i)
        firstNode.try_emplace(design_.strengthNodes[i].target.slot, i);
    const auto below = [&](sir::InstanceId inner, sir::InstanceId outer) {
        while (inner != sir::kNone && inner != outer)
            inner = design_.instance(inner).parent;
        return inner == outer;
    };

    std::map<std::uint32_t, const ast::InstanceSymbol*> rows;
    for (const auto* instance : dumpedPorts_)
        if (const auto row = dumpScopeRows_.find(instance); row != dumpScopeRows_.end())
            rows.emplace(row->second, instance);
    for (const auto& [row, instance] : rows) {
        const auto scope = instanceIds_.at(instance);
        for (const auto& signal : dumpedSignals(instance->body)) {
            const auto bits = dumpedBits(signal);
            if (!bits || bits->empty()) continue;
            sir::DumpPort out;
            out.scope = row;
            out.name = std::string(signal.name);
            out.direction = signal.direction == ast::ArgumentDirection::In ? sir::Direction::Input
                            : signal.direction == ast::ArgumentDirection::Out
                                ? sir::Direction::Output
                                : sir::Direction::Inout;
            if (signal.type->isFloating()) {
                out.at = *bits;
                design_.dumpPorts.push_back(std::move(out));
                continue;
            }
            // 21.7.4.2: the size of a single bit is 1.
            if (signal.type->getBitWidth() > 1) out.range = dumpRange(*signal.type);
            for (std::uint32_t k = 0; k < bits->size(); ++k) {
                const auto& bit = (*bits)[k];
                if (!out.at.empty() && out.at.back().slot == bit.slot &&
                    out.at.back().firstElem == bit.firstElem &&
                    out.at.back().lsb + out.at.back().width == bit.lsb)
                    ++out.at.back().width;
                else
                    out.at.push_back(bit);
                const auto first = firstNode.find(bit.slot);
                if (out.direction != sir::Direction::Inout || first == firstNode.end()) continue;
                const auto node =
                    first->second + bit.firstElem * design_.slot(bit.slot).type.width + bit.lsb;
                if (const auto found = drivers.find(find(node)); found != drivers.end())
                    for (const auto& [origin, where] : found->second)
                        out.drivers.push_back({k, origin, below(where, scope)});
            }
            design_.dumpPorts.push_back(std::move(out));
        }
    }
}

}  // namespace kirimasim::front
