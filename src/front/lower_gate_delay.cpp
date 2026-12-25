// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Gate tables (P6 M6 step 3, docs/notes/p6-sdf-proposal.md sections 6 and
// 11): in a design that calls $sdf_annotate, or whose VPI applications write
// delays (--vpi-delays), every gate, switch and UDP instance that takes a
// delay reads its delays from a table that the kernel can write. A gate-delay
// row names it with the ports it drives, so that SDF's DEVICE finds it, and
// with its row in the object model, so that vpi_put_delays does.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lowerer.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/PortSymbols.h"

namespace kirimasim::front {

std::optional<sir::SlotId> Lowerer::gateTable(const ast::PrimitiveInstanceSymbol& g,
                                              const std::string& name, slang::SourceLocation sl) {
    if (!sdfAnnotate_ && !vpiDelays_) return std::nullopt;
    // The delays as written, in the gate's scope and time unit, as its
    // process (lowerCont, not begun yet) would take them. A delay that is
    // not a constant leaves the gate to lowerCont, which reports it once
    // more at the same place (report keeps one) and drops the gate as
    // without the table.
    std::array<std::optional<std::uint64_t>, 3> ticks{0, 0, 0};
    if (g.getDelay() != nullptr) {
        const ast::Symbol* const symbol = std::exchange(evalSymbol_, &g);
        const sir::TimeScale scale = std::exchange(b_.scale, timeScaleOf(*g.getParentScope()));
        bool constant = true;
        try {
            ticks = delayTicks3(*g.getDelay(), sl);
        } catch (const Unsupported&) {
            constant = false;
        }
        evalSymbol_ = symbol;
        b_.scale = scale;
        if (!constant) return std::nullopt;
    }
    const sir::Type type = sir::u2(3 * sir::kGateDelayBits);
    sir::Slot s;
    s.name = name + ".$delays";
    s.type = type;
    s.instance = instance_;
    const auto table = static_cast<sir::SlotId>(design_.slots.size());
    design_.slots.push_back(std::move(s));
    // Each delay in kGateDelayBits bits, 2^64 for one past the largest time
    // (delayConstant). A table of zeros needs no initializer.
    std::vector<std::uint64_t> words((type.width + 63) / 64, 0);
    bool any = false;
    for (std::uint32_t k = 0; k < 3; ++k) {
        const std::uint32_t at = k * sir::kGateDelayBits;
        const std::uint64_t value = ticks[k].value_or(0);
        words[at / 64] |= value << (at % 64);
        if (at % 64 != 0) words[at / 64 + 1] |= value >> (64 - at % 64);
        if (!ticks[k]) words[(at + 64) / 64] |= std::uint64_t{1} << ((at + 64) % 64);
        any = any || !ticks[k] || value != 0;
    }
    if (!any) return table;
    ensureStaticInit(g, sl);
    Body saved = std::move(b_);
    b_ = std::move(staticBody_[instance_]);
    const Val initial = constantWords(type, words, std::vector<std::uint64_t>(words.size(), 0));
    emitVoid(sir::Op::Store, {sir::Operand::slot(table), initial.op}, sl);
    noteWrite({table, 0, 0, 0, 0});
    staticBody_[instance_] = std::move(b_);
    b_ = std::move(saved);
    return table;
}

std::array<Val, 3> Lowerer::tableDelays(sir::SlotId table, slang::SourceLocation sl) {
    // Not noted as a read: a written delay applies from the next change of
    // an input (the M6 proposal's basis), and wakes nothing.
    const Val all = emit(sir::Op::Load, design_.slot(table).type, {sir::Operand::slot(table)}, sl);
    std::array<Val, 3> delays;
    for (std::uint32_t k = 0; k < 3; ++k)
        delays[k] =
            emit(sir::Op::Partsel, sir::u2(sir::kGateDelayBits),
                 {all.op, constant(sir::u2(32), std::uint64_t{k} * sir::kGateDelayBits).op}, sl);
    return delays;
}

std::vector<sir::GateDrive> Lowerer::gateDrives(const ast::PrimitiveInstanceSymbol& g) {
    // The outputs: the first terminal, or each but the last of buf and not
    // (28.4, 28.5, 28.7, 29.3); a tranif's terminals are not outputs (28.8).
    const auto conns = g.getPortConnections();
    const std::string kind(g.primitiveType.name);
    std::size_t outputs = conns.empty() ? 0 : 1;
    if ((kind == "buf" || kind == "not") && conns.size() > 1) outputs = conns.size() - 1;
    if (kind.find("tran") != std::string::npos) outputs = 0;
    const auto bare = [](const ast::Expression* e) {
        if (e != nullptr && e->kind == ast::ExpressionKind::Assignment)
            e = &e->as<ast::AssignmentExpression>().left();
        while (e != nullptr && e->kind == ast::ExpressionKind::Conversion &&
               e->as<ast::ConversionExpression>().isImplicit())
            e = &e->as<ast::ConversionExpression>().operand();
        return e;
    };
    // A bit's place counted from the right end of a range, and back.
    const auto offset = [](std::int64_t left, std::int64_t right, std::int64_t i) {
        return left >= right ? i - right : right - i;
    };
    const auto index = [](std::int64_t left, std::int64_t right, std::int64_t o) {
        return left >= right ? right + o : right - o;
    };
    std::vector<sir::GateDrive> drives;
    for (std::size_t i = 0; i < outputs; ++i) {
        const ast::Expression* at = bare(conns[i]);
        auto key = at != nullptr ? terminalKey(*at) : std::nullopt;
        if (!key) continue;
        auto [msb, lsb] = declaredBits(*key);
        // Up the hierarchy while the net is an output or inout port's and its
        // connection above is a net or a constant select of one of the same
        // width.
        while (key && key->symbol->kind == ast::SymbolKind::Net) {
            const auto* scope = key->symbol->getParentScope();
            const auto* body =
                scope != nullptr ? scope->asSymbol().as_if<ast::InstanceBodySymbol>() : nullptr;
            if (body == nullptr || body->parentInstance == nullptr) break;
            const ast::PortSymbol* port = nullptr;
            for (const ast::Symbol* p : body->getPortList())
                if (const auto* ps = p->as_if<ast::PortSymbol>();
                    ps != nullptr && wholePortSymbol(*ps) == key->symbol &&
                    (ps->direction == ast::ArgumentDirection::Out ||
                     ps->direction == ast::ArgumentDirection::InOut))
                    port = ps;
            const auto instance = instanceIds_.find(body->parentInstance);
            if (port == nullptr || instance == instanceIds_.end()) break;
            drives.push_back({instance->second, std::string(port->name), msb, lsb});
            const auto* connection = body->parentInstance->getPortConnection(*port);
            const ast::Expression* above =
                connection != nullptr ? bare(connection->getExpression()) : nullptr;
            const auto next = above != nullptr ? terminalKey(*above) : std::nullopt;
            if (!next) break;
            const auto [left, right] = declaredBits({key->symbol, 0, 0, 0});
            const auto [aboveLeft, aboveRight] = declaredBits(*next);
            if ((left >= right ? left - right : right - left) !=
                (aboveLeft >= aboveRight ? aboveLeft - aboveRight : aboveRight - aboveLeft))
                break;
            const auto high = offset(left, right, msb), low = offset(left, right, lsb);
            msb = index(aboveLeft, aboveRight, high);
            lsb = index(aboveLeft, aboveRight, low);
            key = next;
        }
    }
    return drives;
}

void Lowerer::finishGateDelays() {
    for (const auto& row : gateRows_) {
        if (row.process.index() >= design_.processes.size()) continue;
        sir::GateDelay gate;
        const auto& g = *row.gate;
        if (!g.name.empty() || !g.arrayPath.empty()) gate.name = primitiveName(g, {}, {});
        gate.primitive = std::string(g.primitiveType.name);
        gate.process = row.process;
        gate.instance = design_.process(row.process).instance;
        gate.table = row.table;
        gate.delayed = g.getDelay() != nullptr;
        if (sdfAnnotate_) gate.drives = gateDrives(g);
        gate.loc = loc(g.location);
        gateOf_.emplace(&g, static_cast<std::uint32_t>(design_.gateDelays.size()));
        design_.gateDelays.push_back(std::move(gate));
    }
    gateRows_.clear();
}

}  // namespace kirimasim::front
