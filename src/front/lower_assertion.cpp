// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "lowerer.h"
#include "slang/ast/expressions/AssertionExpr.h"
#include "slang/ast/statements/MiscStatements.h"
#include "slang/syntax/SyntaxNode.h"

namespace kirimasim::front {

sir::Operand Lowerer::propertyAction(const ast::Statement* action, bool defaultError,
                                     slang::SourceLocation sl) {
    if ((!action && !defaultError) || (action && action->kind == ast::StatementKind::Empty))
        return sir::Operand::str("none");
    if (action && mayWait(*action)) unsupported(sl, "suspending concurrent property action");
    sir::Subroutine fn;
    fn.name = proc().name + ".action" + std::to_string(b_.deferred++);
    fn.kind = sir::SubroutineKind::Function;
    fn.automatic = true;
    fn.instance = proc().instance;
    fn.returnType = sir::voidType();
    fn.loc = loc(sl);
    fn.blocks.resize(1);
    const auto id = static_cast<sir::SubroutineId>(design_.subroutines.size());
    design_.subroutines.push_back(std::move(fn));
    callees_.of(b_).push_back(id);
    Body saved = std::move(b_);
    b_ = Body{};
    b_.isSub = true;
    b_.sub = id;
    b_.scale = saved.scale;
    b_.scope = saved.scope;
    try {
        if (action)
            lowerStatement(*action);
        else
            emitVoid(sir::Op::Syscall, defaultFailure(), sl, sir::ErrorOrigin::DefaultAssertion);
        if (!b_.dead) terminate(sir::Op::Ret, {}, sl);
    } catch (const Unsupported&) {
        b_ = std::move(saved);
        throw;
    }
    b_ = std::move(saved);
    return sir::Operand::subroutine(id);
}

bool Lowerer::lowerConcurrentModule(const ast::Statement& body) {
    const auto* stmt = &body;
    const auto* block = body.as_if<ast::BlockStatement>();
    if (block) stmt = &block->body;
    const auto* assertion = stmt->as_if<ast::ConcurrentAssertionStatement>();
    if (!assertion) return false;
    const auto sl = stmt->sourceRange.start();
    const bool cover = assertion->assertionKind == ast::AssertionKind::CoverProperty;
    if (!cover && assertion->assertionKind != ast::AssertionKind::Assert)
        unsupported(sl, "this concurrent assertion directive");
    if (block && block->blockSymbol && !block->blockSymbol->name.empty())
        proc().name = block->blockSymbol->getHierarchicalPath();
    const auto* clocked = assertion->propertySpec.as_if<ast::ClockingAssertionExpr>();
    if (!clocked) unsupported(sl, "a concurrent property without an explicit clock");
    const auto* event = clocked->clocking.as_if<ast::SignalEventControl>();
    if (!event || event->iffCondition || event->edge != ast::EdgeKind::PosEdge)
        unsupported(sl, "this concurrent property clock");
    const auto clock = eventSlot(event->expr);
    if (!clock || !design_.slot(clock->slot).dims.empty() ||
        design_.slot(clock->slot).type.width != 1)
        unsupported(sl, "a concurrent property clock without a static one-bit slot");
    proc().kind = sir::ProcessKind::Initial;
    const auto* expr = &clocked->expr;
    auto disable = sir::Operand::str("none");
    if (const auto* guard = expr->as_if<ast::DisableIffAssertionExpr>()) {
        bindSampleReads(guard->condition, std::nullopt, nullptr, true);
        disable = sir::Operand::subroutine(guardOf(guard->condition, "disable", sl));
        expr = &guard->expr;
    }
    std::vector<sir::Operand> operands{sir::Operand::str("$assert.property"),
                                       sir::Operand::slot(clock->slot),
                                       sir::Operand::str("posedge"),
                                       sir::Operand::str(cover ? "cover" : "assert"),
                                       sir::Operand::str("now"),
                                       disable,
                                       propertyAction(assertion->ifTrue, false, sl),
                                       propertyAction(assertion->ifFalse, !cover, sl)};
    const auto predicate = [&](const ast::AssertionExpr& part) {
        const auto* atom = part.as_if<ast::SimpleAssertionExpr>();
        if (!atom || atom->repetition)
            unsupported(part.syntax ? part.syntax->sourceRange().start() : sl,
                        "this temporal sequence");
        SampleReads reads;
        bindSampleReads(atom->expr, std::nullopt, &reads, true);
        struct Restore {
            const SampleReads*& context;
            const SampleReads* saved;
            ~Restore() { context = saved; }
        } restore{sampleReads_, std::exchange(sampleReads_, &reads)};
        operands.push_back(sir::Operand::subroutine(guardOf(atom->expr, "property", sl)));
    };
    bool next = false;
    while (const auto* binary = expr->as_if<ast::BinaryAssertionExpr>()) {
        if (next) unsupported(sl, "a nested temporal consequent after next-clock implication");
        if (binary->op == ast::BinaryAssertionOperator::NonOverlappedImplication) {
            if (operands.size() != 8) unsupported(sl, "nested next-clock implication");
            operands[4] = sir::Operand::str("next");
            next = true;
        } else if (binary->op != ast::BinaryAssertionOperator::OverlappedImplication)
            unsupported(sl, "this temporal property operator");
        predicate(binary->left);
        expr = &binary->right;
    }
    predicate(*expr);
    emitVoid(sir::Op::Syscall, std::move(operands), sl);
    terminate(sir::Op::Ret, {}, sl);
    return true;
}

}  // namespace kirimasim::front
