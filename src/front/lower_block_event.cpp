// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The block events of covergroups (IEEE 1800-2023 19.3): the begin and the end
// of a named block, a task, a function or a class method. Each one that a
// covergroup names is an event of its own, which the body triggers as `->`
// does, so that the covergroup samples as at any other event.

#include "extern_methods.h"
#include "lowerer.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/CoverSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;

namespace {
constexpr sir::Type kEvent{sir::TypeKind::Event, 0};

/// Whether an embedded covergroup means the calls of its own object: the
/// target is a method of the object, of its class or a base of it.
bool ofOwnObject(const ast::CovergroupType& group, const ast::Symbol& target) {
    const auto* method = target.as_if<ast::SubroutineSymbol>();
    const auto* holder = group.getParentScope()->asSymbol().as_if<ast::ClassType>();
    if (!method || !holder || method->flags.has(ast::MethodFlags::Static)) return false;
    const auto* owner = method->getParentScope()->asSymbol().as_if<ast::ClassType>();
    return owner && (holder == owner || holder->isDerivedFrom(*owner));
}

/// What the name of a block event stands for: the bodies of an extern method
/// of an interface (25.7.4), and otherwise the symbol itself. None for a
/// subroutine that has no body in the design.
std::vector<const ast::Symbol*> bodiesOf(const ast::Symbol& target) {
    const auto* method = target.as_if<ast::SubroutineSymbol>();
    if (method && method->flags.has(ast::MethodFlags::DPIImport)) return {};
    if (!method || !isExternMethod(*method)) return {&target};
    const auto bodies = definitionsOf(*method);
    return {bodies.begin(), bodies.end()};
}
}  // namespace

void Lowerer::noteBlockEvents(const ast::CovergroupType& group) {
    const auto* timing = group.getCoverageEvent();
    if (!timing || timing->kind != ast::TimingControlKind::BlockEventList) return;
    for (const auto& event : timing->as<ast::BlockEventListControl>().events) {
        const auto* symbol = event.target->getSymbolReference();
        if (!symbol) continue;
        for (const auto* body : bodiesOf(*symbol)) {
            auto& noted = blockEvents_[body][event.isBegin ? 0 : 1];
            (ofOwnObject(group, *symbol) ? noted.ofObject : noted.anywhere) = true;
        }
    }
}

void Lowerer::declareBlockEvents(const ast::ClassType& type, sir::ClassId id) {
    for (const auto& method : type.membersOfType<ast::SubroutineSymbol>()) {
        const auto found = blockEvents_.find(&method);
        if (found == blockEvents_.end()) continue;
        for (std::size_t end = 0; end < 2; ++end) {
            auto& noted = found->second[end];
            if (!noted.ofObject) continue;
            auto& fields = design_.classes[id.index()].fields;
            noted.field = {id, static_cast<std::uint32_t>(fields.size())};
            fields.push_back({(end ? "$end." : "$begin.") + std::string(method.name),
                              kEvent,
                              {},
                              sir::kNone,
                              false,
                              true,
                              false,
                              true});
        }
    }
}

void Lowerer::initializeBlockEvents(const ast::ClassType& type, slang::SourceLocation sl) {
    for (const auto& method : type.membersOfType<ast::SubroutineSymbol>())
        if (const auto found = blockEvents_.find(&method); found != blockEvents_.end())
            for (const auto& noted : found->second)
                if (noted.ofObject)
                    emitVoid(
                        Op::ObjectInit,
                        {Operand::classField(noted.field), emit(Op::EventNew, kEvent, {}, sl).op},
                        sl);
}

sir::SlotId Lowerer::blockEventSlot(BlockEvent& noted) {
    if (noted.slot == sir::kNone) {
        noted.slot = static_cast<sir::SlotId>(design_.slots.size());
        sir::Slot storage;
        storage.name = "$block." + std::to_string(noted.slot.index());
        storage.type = kEvent;
        storage.instance = instance_;
        design_.slots.push_back(std::move(storage));
    }
    return noted.slot;
}

void Lowerer::triggerBlockEvent(const ast::Symbol* symbol, bool begin, slang::SourceLocation sl) {
    if (b_.dead) return;
    const auto found = blockEvents_.find(symbol);
    if (found == blockEvents_.end()) return;
    auto& noted = found->second[begin ? 0 : 1];
    if (noted.anywhere) emitVoid(Op::Trigger, {Operand::slot(blockEventSlot(noted))}, sl);
    if (noted.ofObject)
        emitVoid(Op::Trigger,
                 {emit(Op::ObjectRead, kEvent,
                       {Operand::classField(noted.field), classReceiver(sl).op}, sl)
                      .op},
                 sl);
}

std::vector<Lowerer::SamplingTerm>
Lowerer::blockEventTerms(const ast::CovergroupType& group, const ast::BlockEventListControl& list) {
    std::vector<SamplingTerm> terms;
    for (const auto& event : list.events) {
        const auto sl = event.target->sourceRange.start();
        const auto* symbol = event.target->getSymbolReference();
        const auto bodies = bodiesOf(*symbol);
        if (bodies.empty()) unsupported(sl, "a block event of a subroutine without a body here");
        for (const auto* body : bodies) {
            auto& noted = blockEvents_.at(body)[event.isBegin ? 0 : 1];
            const auto source =
                ofOwnObject(group, *symbol)
                    ? emit(Op::ObjectRead, kEvent,
                           {Operand::classField(noted.field), classReceiver(sl).op}, sl)
                          .op
                    : Operand::slot(blockEventSlot(noted));
            terms.push_back({source, nullptr, sl});
        }
    }
    return terms;
}

}  // namespace kirimasim::front
