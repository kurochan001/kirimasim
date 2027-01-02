// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of procedural statements to SIR basic blocks.
//
// Code after a statement that never falls through (break, continue, a loop
// without an exit) is unreachable and is dropped, since the verifier
// rejects unreachable blocks (SIR_SPEC.md 10, rule 3). Loop exits and
// continue targets are created only when something jumps to them, for the
// same reason.

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "extern_methods.h"
#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/SystemSubroutine.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/statements/ConditionalStatements.h"
#include "slang/ast/statements/LoopStatements.h"
#include "slang/ast/statements/MiscStatements.h"
#include "slang/ast/types/Type.h"
#include "slang/syntax/AllSyntax.h"

namespace kirimasim::front {

namespace {
using sir::Op;
using sir::Operand;
using sir::Type;

/// Whether an assertion leaves a report or an attempt behind it, which a
/// disable of its label discards (16.4.4). An expect waits for its attempt,
/// so its name is that of any other statement that waits (9.6.2, 16.17).
bool leavesReport(const ast::Statement& s) {
    if (const auto* concurrent = s.as_if<ast::ConcurrentAssertionStatement>())
        return concurrent->assertionKind != ast::AssertionKind::Expect;
    const auto* immediate = s.as_if<ast::ImmediateAssertionStatement>();
    return immediate != nullptr && immediate->isDeferred;
}
}  // namespace

sir::BlockId Lowerer::breakTarget(std::size_t loop) {
    if (b_.loops[loop].breakTo == sir::kNone) b_.loops[loop].breakTo = newBlock();
    return b_.loops[loop].breakTo;
}

sir::BlockId Lowerer::continueTarget(std::size_t loop) {
    if (b_.loops[loop].continueTo == sir::kNone) b_.loops[loop].continueTo = newBlock();
    return b_.loops[loop].continueTo;
}

void Lowerer::jump(sir::BlockId to, slang::SourceLocation sl) {
    if (!b_.dead) terminate(Op::Br, {Operand::block(to)}, sl);
}

void Lowerer::endLoop(std::size_t loop) {
    const sir::BlockId exit = b_.loops[loop].breakTo;
    b_.loops.pop_back();
    if (exit == sir::kNone) {
        b_.dead = true;  // nothing leaves the loop
        return;
    }
    setBlock(exit);
}

slang::SourceLocation Lowerer::startOf(const ast::Statement& s) {
    if (s.kind == ast::StatementKind::Block && s.syntax != nullptr)
        return s.syntax->getFirstToken().location();
    return s.sourceRange.start();
}

void Lowerer::lowerStatement(const ast::Statement& s) {
    if (std::find(b_.classPrologueDeclarations.begin(), b_.classPrologueDeclarations.end(), &s) !=
        b_.classPrologueDeclarations.end())
        return;
    if (b_.dead) return;  // unreachable code is dropped
    if (omitAssertion(s)) {
        ++design_.omittedConcurrentAssertions;
        return;
    }
    // A list is no statement of the source, and a declaration belongs to its block.
    const bool executes =
        s.kind != ast::StatementKind::List && s.kind != ast::StatementKind::VariableDeclaration;
    if (executes) beginDeclared();
    // Table 38-6: these two execute where each of their iterations begins, and
    // a for loop before what its header declares.
    if (s.kind != ast::StatementKind::WhileLoop && s.kind != ast::StatementKind::ForeverLoop &&
        !(s.kind == ast::StatementKind::ForLoop && !s.as<ast::ForLoopStatement>().loopVars.empty()))
        placeStatement(&s);
    if (executes)
        executing(&s, [&] { lowerExecuted(s); });
    else
        lowerExecuted(s);
}

void Lowerer::lowerExecuted(const ast::Statement& s) {
    if (lineCoverage_ && (b_.isSub || !proc().armBeforeStart || b_.block != sir::kEntryBlock))
        hitStatement(s);
    const slang::SourceLocation sl = startOf(s);
    checkStack(sl);
    switch (s.kind) {
        case ast::StatementKind::Empty: return;
        case ast::StatementKind::List:
            for (const auto list = s.as<ast::StatementList>().list; const auto* item : list) {
                if (const auto* v = item->as_if<ast::VariableDeclStatement>())
                    // A for loop executes before the variables that its header
                    // declares are set, though they are statements before it.
                    for (const auto* loop : list)
                        if (const auto* f = loop->as_if<ast::ForLoopStatement>();
                            f != nullptr && !f->loopVars.empty() &&
                            f->loopVars.front() == &v->symbol)
                            placeStatement(f);
                lowerStatement(*item);
            }
            return;
        case ast::StatementKind::Block: {
            const auto& b = s.as<ast::BlockStatement>();
            if (b.blockKind != ast::StatementBlockKind::Sequential) {
                lowerFork(b);
                return;
            }
            // A named block is a scope of the hierarchy (9.3.5).
            const std::string outer = b_.scope;
            const bool named = b.blockSymbol != nullptr && !b.blockSymbol->name.empty();
            ensureLexical();
            const bool automatic =
                b.blockSymbol != nullptr
                    ? b.blockSymbol->defaultLifetime == ast::VariableLifetime::Automatic
                    : !b_.lexicalStack.empty() &&
                          b_.lexical[b_.lexicalStack.back()].defaultAutomatic;
            if (named) {
                b_.scope = scopeInside(b.blockSymbol);
                Body::Named n{b.blockSymbol, std::nullopt, false, std::nullopt,
                              b_.lexicalStack.size()};
                // A block that disable reaches from another activation, or
                // that starts processes, is a scope: disable ends all its
                // activations at once (SIR_SPEC.md 7.2). One in a task or a
                // fork branch may be active in several processes.
                const bool inTask =
                    b_.isSub && design_.subroutine(b_.sub).kind == sir::SubroutineKind::Task;
                const bool inFork = !b_.isSub && proc().parent.kind != sir::Owner::Kind::None;
                if (!assertionLabels_.contains(b.blockSymbol) &&
                    disableTargets_.contains(b.blockSymbol) &&
                    (b.blockSymbol == b_.outermostBlock || inTask || inFork ||
                     disabledFromOutside_.contains(b.blockSymbol) ||
                     blocksThatSpawn_.contains(b.blockSymbol))) {
                    n.scope = scopeOf(*b.blockSymbol);
                    n.exit = newBlock();
                    emitVoid(Op::ScopeEnter, {Operand::scope(*n.scope), Operand::block(*n.exit)},
                             sl);
                }
                b_.named.push_back(n);
            }
            pushLexical(automatic, named ? b_.named.back().scope : std::nullopt, sl, &s);
            const auto outerReportIdentity = b_.reportIdentity;
            if (assertionLabels_.contains(b.blockSymbol))
                b_.reportIdentity = scopeOf(*b.blockSymbol);
            // A labeled assertion's label names its site (20.11).
            const auto outerLabel = std::exchange(
                assertionLabel_, named && (b.body.kind == ast::StatementKind::ImmediateAssertion ||
                                           b.body.kind == ast::StatementKind::ConcurrentAssertion)
                                     ? b.blockSymbol
                                     : nullptr);
            b_.beginning = &s;
            b_.beginningOf = named ? b.blockSymbol : nullptr;
            lowerStatement(b.body);
            beginDeclared();
            if (named) triggerBlockEvent(b.blockSymbol, false, sl);
            assertionLabel_ = outerLabel;
            b_.reportIdentity = outerReportIdentity;
            popLexical(sl);
            b_.scope = outer;
            if (named) {
                const Body::Named n = b_.named.back();
                b_.named.pop_back();
                if (n.scope.has_value() && n.exit.has_value()) {
                    if (!b_.dead) {
                        emitVoid(Op::ScopeLeave, {Operand::scope(*n.scope)}, sl);
                        terminate(Op::Br, {Operand::block(*n.exit)}, sl);
                    }
                    setBlock(*n.exit);
                } else if (n.exit) {
                    // A disable also ends what the block started (9.6.2).
                    if (n.spawns)
                        unsupported(sl, "disable of a block that starts processes it does not "
                                        "wait for");
                    if (!b_.dead) terminate(Op::Br, {Operand::block(*n.exit)}, sl);
                    setBlock(*n.exit);
                }
            }
            return;
        }
        case ast::StatementKind::VariableDeclaration: {
            const auto& v = s.as<ast::VariableDeclStatement>().symbol;
            placeStatement(&v);
            // The default initial value (6.8, table 6-7): x, 0, 0.0 or "".
            const auto initial = [&](Type t, bool eligible = true) {
                if (t.kind == sir::TypeKind::String) return stringConstant("");
                if (t.kind == sir::TypeKind::Event)
                    return eligible ? emit(Op::EventNew, t, {}, sl) : constant(t, 0);
                if (sir::isFourState(t))
                    return initValues_ && eligible ? emit(Op::DefaultInit, t, {}, sl)
                                                   : allXConstant(t);
                return constant(t, 0);
            };
            if (inLeaves(v.getType())) {
                // One slot or frame variable per member (SIR_SPEC.md 4.2),
                // set from the initializer or else the members' defaults
                // (7.2.2).
                const ast::Expression* init = v.getInitializer();
                if (v.lifetime == ast::VariableLifetime::Static) {
                    const sir::SlotId first = structSlots(v, sl);
                    for (std::uint32_t k = 0; k < leafCount(v.getType()); ++k)
                        b_.locals.insert(
                            sir::physicalSlot(design_, sir::SlotId{first.index() + k}));
                    if (init != nullptr || hasMemberDefaults(v.getType()))
                        lowerStaticInit(v, first, sl);
                    return;
                }
                const sir::FrameVarId first = structFrameVars(v, sl);
                const std::uint32_t n = leafCount(v.getType());
                std::vector<Leaf> leaves;
                structLeaves(v.getType(), "", leaves);
                for (std::uint32_t k = 0; k < n; ++k) {
                    const sir::FrameVarId leaf{first.index() + k};
                    if (!frameVar(leaf).dims.empty()) {
                        std::vector<Place> places;
                        arrayPlaces({Place::Home::Frame, leaf}, {}, places);
                        Stores defaults;
                        for (Place& place : places)
                            defaults.emplace_back(std::move(place),
                                                  initial(frameVar(leaf).type,
                                                          init == nullptr && !leaves[k].given()));
                        flushStores(defaults, false, sl);
                        continue;
                    }
                    emitVoid(Op::Fstore,
                             {Operand::frame(sir::FrameVarId{first.index() + k}),
                              initial(frameVar(sir::FrameVarId{first.index() + k}).type,
                                      init == nullptr && !leaves[k].given())
                                  .op},
                             sl);
                }
                Stores stores;
                Storage dst;
                dst.frame = true;
                dst.var = first;
                if (init != nullptr)
                    assignAggregate(dst, v.getType(), *init, stores, sl);
                else
                    memberDefaults(dst, v.getType(), stores, sl);
                flushStores(stores, false, sl);
                return;
            }
            if (v.lifetime == ast::VariableLifetime::Static) {
                // Static: a slot, set once before time 0 starts (6.21) by
                // the static-init process, not when the block runs.
                const sir::SlotId slot = slotOf(v, sl);
                b_.locals.insert(sir::physicalSlot(design_, slot));
                if (v.getInitializer() != nullptr || hasMemberDefaults(v.getType()))
                    lowerStaticInit(v, slot, sl);
                return;
            }
            // Automatic: a frame variable, set each time the scope is
            // entered (SIR_SPEC.md 7.4).
            const sir::FrameVarId f = frameVarOf(v, sl);
            const Type t = frameVar(f).type;
            const ast::Expression* init = v.getInitializer();
            if (init == nullptr && hasMemberDefaults(v.getType())) {
                // A union, or an array of them (7.3).
                Stores stores;
                Storage dst;
                dst.frame = true;
                dst.var = f;
                memberDefaults(dst, v.getType(), stores, sl);
                flushStores(stores, false, sl);
                return;
            }
            if (!frameVar(f).dims.empty()) {
                // An array: its initializer element by element, or else
                // every element's default.
                const ArrayBase a{Place::Home::Frame, f};
                Stores stores;
                if (init != nullptr) {
                    assignArray(a, {}, *init, stores, sl);
                } else {
                    std::vector<Place> places;
                    arrayPlaces(a, {}, places);
                    for (Place& e : places)
                        stores.emplace_back(std::move(e), initial(t));
                }
                flushStores(stores, false, sl);
                return;
            }
            const Val value = init == nullptr ? initial(t) : copyValue(lowerExpr(*init), t, sl);
            emitVoid(Op::Fstore, {Operand::frame(f), value.op}, sl);
            return;
        }
        case ast::StatementKind::ExpressionStatement: {
            const ast::Expression& e = s.as<ast::ExpressionStatement>().expr;
            if (e.kind == ast::ExpressionKind::NewClass) {
                lowerClassNew(e.as<ast::NewClassExpression>());
                return;
            }
            if (e.kind == ast::ExpressionKind::Assignment) {
                lowerAssignment(e.as<ast::AssignmentExpression>());
                return;
            }
            if (e.kind == ast::ExpressionKind::Call) {
                const auto& call = e.as<ast::CallExpression>();
                // void'(f(...)) is the call of f as a function, its value
                // discarded (13.4.1): a system subroutine that is both a task
                // and a function is called as the function here.
                const bool voidCast =
                    s.syntax != nullptr &&
                    s.syntax->kind == slang::syntax::SyntaxKind::VoidCastedCallStatement;
                lowerCallStatement(call, voidCast, sl);
                return;
            }
            if (e.kind == ast::ExpressionKind::Conversion && e.type->isVoid()) {
                lowerExpr(e.as<ast::ConversionExpression>().operand());  // void'(f())
                return;
            }
            if (e.kind == ast::ExpressionKind::UnaryOp) {
                switch (e.as<ast::UnaryExpression>().op) {
                    case ast::UnaryOperator::Preincrement:
                    case ast::UnaryOperator::Predecrement:
                    case ast::UnaryOperator::Postincrement:
                    case ast::UnaryOperator::Postdecrement: lowerExpr(e); return;
                    default: break;
                }
            }
            unsupported(sl, "expression statement");
        }
        case ast::StatementKind::Timed: {
            const auto& ts = s.as<ast::TimedStatement>();
            if (ts.timing.kind == ast::TimingControlKind::ImplicitEvent)
                return lowerImplicitWait(ts);
            lowerTiming(ts.timing);
            lowerStatement(ts.stmt);
            return;
        }
        case ast::StatementKind::Conditional: lowerIf(s.as<ast::ConditionalStatement>()); return;
        case ast::StatementKind::ImmediateAssertion:
            lowerImmediateAssertion(s.as<ast::ImmediateAssertionStatement>());
            return;
        case ast::StatementKind::ConcurrentAssertion:
            lowerProceduralProperty(s.as<ast::ConcurrentAssertionStatement>());
            return;
        case ast::StatementKind::ProceduralChecker:
            lowerProceduralChecker(s.as<ast::ProceduralCheckerStatement>());
            return;
        case ast::StatementKind::Case: lowerCase(s.as<ast::CaseStatement>()); return;
        case ast::StatementKind::PatternCase:
            lowerPatternCase(s.as<ast::PatternCaseStatement>());
            return;
        case ast::StatementKind::RandSequence:
            lowerRandSequence(s.as<ast::RandSequenceStatement>());
            return;
        case ast::StatementKind::RandCase: lowerRandCase(s.as<ast::RandCaseStatement>()); return;
        case ast::StatementKind::ForLoop: {
            const auto& f = s.as<ast::ForLoopStatement>();
            // Loop variables (automatic, 12.7.1) come with declaration
            // statements of their own just before the loop, which set them.
            for (const ast::VariableSymbol* v : f.loopVars)
                frameVarOf(*v, sl);
            for (const ast::Expression* init : f.initializers) {
                placeStatement(init);
                executing(init, [&] { lowerExpr(*init); });
            }
            const sir::BlockId cond = newBlock();
            jump(cond, sl);
            setBlock(cond);
            const std::size_t loop = b_.loops.size();
            b_.loops.push_back(
                Loop{.named = b_.named.size(), .lexicalDepth = b_.lexicalStack.size()});
            const std::optional<Val> c =
                f.stopExpr != nullptr ? std::optional{lowerCondition(*f.stopExpr)} : std::nullopt;
            const sir::BlockId body = newBlock();
            // An omitted condition is true (12.7.1). Keep the same step
            // and exit targets as every other for loop, including continue.
            if (c) {
                terminate(Op::BrIf,
                          {c->op, Operand::block(body), Operand::block(breakTarget(loop))}, sl);
            } else {
                jump(body, sl);
            }
            setBlock(body);
            lowerStatement(f.body);
            if (!b_.dead) jump(continueTarget(loop), sl);
            if (b_.loops[loop].continueTo != sir::kNone) {
                setBlock(b_.loops[loop].continueTo);
                placeStatement(&s);
                for (const ast::Expression* step : f.steps) {
                    placeStatement(step);
                    executing(step, [&] { lowerExpr(*step); });
                }
                jump(cond, sl);
            }
            endLoop(loop);
            return;
        }
        case ast::StatementKind::ForeachLoop: {
            const auto& f = s.as<ast::ForeachLoopStatement>();
            // With every loop variable omitted, no dimension is iterated
            // and the body does not execute (12.7.3).
            if (std::none_of(f.loopDims.begin(), f.loopDims.end(),
                             [](const auto& dim) { return dim.loopVar != nullptr; }))
                return;
            const bool container =
                isDynamicContainer(*f.arrayRef.type) || f.arrayRef.type->isAssociativeArray();
            if (container && std::all_of(f.loopDims.begin(), f.loopDims.end(), [](const auto& dim) {
                    return !dim.range && dim.loopVar;
                })) {
                lowerDynamicForeach(f, 0, sl);
                return;
            }
            if (container || std::any_of(f.loopDims.begin(), f.loopDims.end(), [](const auto& dim) {
                    return dim.loopVar && !dim.range;
                })) {
                lowerMixedForeach(f, 0, b_.loops.size(), sl);
                return;
            }
            std::vector<const ast::ForeachLoopStatement::LoopDim*> dims;
            for (const auto& d : f.loopDims) {
                if (d.loopVar == nullptr) continue;
                if (!d.range) unsupported(sl, "foreach over a dynamically sized dimension");
                dims.push_back(&d);
            }
            lowerForeach(dims, 0, f.body, sl);
            return;
        }
        case ast::StatementKind::RepeatLoop: {
            const auto& r = s.as<ast::RepeatLoopStatement>();
            // The count is evaluated once (12.7.2) and kept in the frame,
            // since the body may wait.
            const Val n = lowerExpr(r.count);
            if (!sir::isIntegral(n.type)) unsupported(sl, "repeat count of this type");
            const sir::FrameVarId fv = newFrameVar(n.type);
            emitVoid(Op::Fstore, {Operand::frame(fv), n.op}, sl);
            const sir::BlockId cond = newBlock();
            jump(cond, sl);
            setBlock(cond);
            const std::size_t loop = b_.loops.size();
            b_.loops.push_back(
                Loop{.named = b_.named.size(), .lexicalDepth = b_.lexicalStack.size()});
            // A negative, x or z count runs the body no times: gt gives 0
            // or x, and br.if takes x as false.
            const auto whileLeft = [&](sir::BlockId next) {
                const Val left = emit(Op::Fload, n.type, {Operand::frame(fv)}, sl);
                const Type bt = sir::isFourState(n.type) ? sir::u4(1) : sir::u2(1);
                const Val more = emit(Op::Gt, bt, {left.op, constant(n.type, 0).op}, sl);
                terminate(Op::BrIf,
                          {more.op, Operand::block(next), Operand::block(breakTarget(loop))}, sl);
            };
            const sir::BlockId body = newBlock();
            whileLeft(body);
            setBlock(body);
            const Val left2 = emit(Op::Fload, n.type, {Operand::frame(fv)}, sl);
            const Val dec = emit(Op::Sub, n.type, {left2.op, constant(n.type, 1).op}, sl);
            emitVoid(Op::Fstore, {Operand::frame(fv), dec.op}, sl);
            lowerStatement(r.body);
            if (!b_.dead) jump(continueTarget(loop), sl);
            if (b_.loops[loop].continueTo != sir::kNone) {
                setBlock(b_.loops[loop].continueTo);
                if (foreignEnabled_) {
                    // Table 38-6: every iteration after the first is a place of
                    // its own, and the count that runs out is none.
                    const sir::BlockId again = newBlock();
                    whileLeft(again);
                    setBlock(again);
                    placeStatement(&s);
                    jump(body, sl);
                } else
                    jump(cond, sl);
            }
            endLoop(loop);
            return;
        }
        case ast::StatementKind::WhileLoop: {
            const auto& w = s.as<ast::WhileLoopStatement>();
            const sir::BlockId cond = newBlock();
            jump(cond, sl);
            setBlock(cond);
            placeStatement(&s);
            const std::size_t loop = b_.loops.size();
            b_.loops.push_back(
                Loop{.named = b_.named.size(), .lexicalDepth = b_.lexicalStack.size()});
            b_.loops[loop].continueTo = cond;
            const Val c = lowerCondition(w.cond);
            const sir::BlockId body = newBlock();
            terminate(Op::BrIf, {c.op, Operand::block(body), Operand::block(breakTarget(loop))},
                      sl);
            setBlock(body);
            lowerStatement(w.body);
            jump(cond, sl);
            endLoop(loop);
            return;
        }
        case ast::StatementKind::DoWhileLoop: {
            const auto& w = s.as<ast::DoWhileLoopStatement>();
            const sir::BlockId body = newBlock();
            jump(body, sl);
            setBlock(body);
            const std::size_t loop = b_.loops.size();
            b_.loops.push_back(
                Loop{.named = b_.named.size(), .lexicalDepth = b_.lexicalStack.size()});
            lowerStatement(w.body);
            if (!b_.dead) jump(continueTarget(loop), sl);
            if (b_.loops[loop].continueTo != sir::kNone) {
                setBlock(b_.loops[loop].continueTo);
                placeStatement(&s);
                const Val c = lowerCondition(w.cond);
                terminate(Op::BrIf, {c.op, Operand::block(body), Operand::block(breakTarget(loop))},
                          sl);
            }
            endLoop(loop);
            return;
        }
        case ast::StatementKind::ForeverLoop: {
            // A loop that never waits is stopped by the zero-time limits
            // (CLI.md 2.6).
            const sir::BlockId body = newBlock();
            jump(body, sl);
            setBlock(body);
            placeStatement(&s);
            const std::size_t loop = b_.loops.size();
            b_.loops.push_back(
                Loop{.named = b_.named.size(), .lexicalDepth = b_.lexicalStack.size()});
            b_.loops[loop].continueTo = body;
            lowerStatement(s.as<ast::ForeverLoopStatement>().body);
            jump(body, sl);
            endLoop(loop);
            return;
        }
        case ast::StatementKind::DisableFork: emitVoid(Op::DisableFork, {}, sl); return;
        case ast::StatementKind::Return: lowerReturn(s.as<ast::ReturnStatement>().expr, sl); return;
        case ast::StatementKind::EventTrigger: {
            // -> wakes the processes waiting now; ->> triggers in the NBA
            // region after its delay (SCHEDULER_SPEC.md 9.4).
            const auto& et = s.as<ast::EventTriggerStatement>();
            if (et.isNonBlocking && et.timing != nullptr && !isDelay(*et.timing)) {
                lowerEventNbTrigger(et, sl);
                placeStatement(&s, Mark::End);
                return;
            }
            std::vector<Operand> ops{triggeredEvent(et.target, sl)};
            if (!et.isNonBlocking) {
                emitVoid(Op::Trigger, std::move(ops), sl);
                placeStatement(&s, Mark::End);
                return;
            }
            if (et.timing != nullptr) ops.push_back(delayValue(*et.timing, sl).op);
            emitVoid(Op::TriggerNb, std::move(ops), sl);
            placeStatement(&s, Mark::End);
            return;
        }
        case ast::StatementKind::Disable: lowerDisable(s.as<ast::DisableStatement>()); return;
        case ast::StatementKind::Wait: lowerWait(s.as<ast::WaitStatement>()); return;
        case ast::StatementKind::WaitOrder: lowerWaitOrder(s.as<ast::WaitOrderStatement>()); return;
        case ast::StatementKind::WaitFork: {
            const sir::BlockId cont = newBlock();
            terminate(Op::WaitFork, {Operand::block(cont)}, sl);
            setBlock(cont);
            return;
        }
        case ast::StatementKind::ProceduralAssign:
            lowerOverride(s.as<ast::ProceduralAssignStatement>());
            placeStatement(&s, Mark::End);
            return;
        case ast::StatementKind::ProceduralDeassign: {
            // deassign and release end the holds of their level on the
            // targets (SCHEDULER_SPEC.md 14, SIR_SPEC.md 5.6).
            const auto& d = s.as<ast::ProceduralDeassignStatement>();
            withHeldTargets(d.lvalue, sl, [&](const std::vector<HeldTarget>& targets) {
                std::vector<Operand> ops{Operand::str(d.isRelease ? "force" : "assign")};
                for (const HeldTarget& h : targets)
                    ops.push_back(h.range);
                emitVoid(Op::OverrideStop, std::move(ops), sl);
            });
            placeStatement(&s, Mark::End);
            return;
        }
        case ast::StatementKind::Break: {
            if (b_.loops.empty()) unsupported(sl, "break outside a loop");
            const auto loop = b_.loops.back().breakOwner.value_or(b_.loops.size() - 1);
            jumpOut(b_.loops[loop].lexicalDepth, sl);
            terminate(Op::Br, {Operand::block(breakTarget(loop))}, sl);
            return;
        }
        case ast::StatementKind::Continue:
            if (b_.loops.empty()) unsupported(sl, "continue outside a loop");
            jumpOut(b_.loops.back().lexicalDepth, sl);
            terminate(Op::Br, {Operand::block(continueTarget(b_.loops.size() - 1))}, sl);
            return;
        default: unsupported(sl, kindWords("statement", ast::toString(s.kind)));
    }
}

Val Lowerer::foreachElement(const Val& container, const ast::VariableSymbol& iterator,
                            slang::SourceLocation sl) {
    // The element of an outer dimension at its loop variable's current
    // index, or the current key with all its parts.
    const auto element = design_.types[container.type.detail.index()].value;
    std::vector<Operand> operands{container.op};
    if (container.type.kind == sir::TypeKind::Assoc) {
        const auto key = currentKey(keyPlaces(iterator, sl), container.type, sl);
        operands.insert(operands.end(), key.begin(), key.end());
    } else {
        const auto index = frameVarOf(iterator, sl);
        operands.push_back(emit(Op::Fload, frameVar(index).type, {Operand::frame(index)}, sl).op);
    }
    return emit(Op::ContainerRead, element, std::move(operands), sl);
}

Val Lowerer::foreachHas(const Val& container, const ast::VariableSymbol& iterator,
                        slang::SourceLocation sl) {
    // Whether the element of an outer dimension at its loop variable's
    // current key or index is still in the container (J11): the key is
    // present, or the index is below the size.
    if (container.type.kind == sir::TypeKind::Assoc) {
        auto operands = currentKey(keyPlaces(iterator, sl), container.type, sl);
        operands.insert(operands.begin(), container.op);
        const auto at = emit(Op::AssocFind, sir::s2(64), std::move(operands), sl);
        return emit(Op::Ge, sir::u2(1), {at.op, constant(sir::s2(64), 0).op}, sl);
    }
    const auto index = frameVarOf(iterator, sl);
    const auto current = emit(Op::Fload, frameVar(index).type, {Operand::frame(index)}, sl);
    const auto size = emit(Op::ContainerSize, sir::u2(64), {container.op}, sl);
    return emit(Op::Lt, sir::u2(1), {coerce(current, sir::u2(64), sl).op, size.op}, sl);
}

// J11: a dimension goes on only while every entry of a dynamic outer
// dimension that holds it is present, checked from the outermost so that
// no read reaches an absent entry; otherwise go to absent.
template <class ContainerAt>
void Lowerer::foreachHolders(const ast::ForeachLoopStatement& f, std::size_t dimension,
                             sir::BlockId absent, slang::SourceLocation sl,
                             ContainerAt containerAt) {
    for (std::size_t d = 0; d < dimension; ++d) {
        const auto& dim = f.loopDims[d];
        // A fixed dimension always holds its element.
        if (dim.range || dim.loopVar == nullptr) continue;
        const auto container = containerAt(d);
        if (!sir::isContainer(container.type)) continue;
        const auto present = foreachHas(container, *dim.loopVar, sl);
        const auto next = newBlock();
        terminate(Op::BrIf, {present.op, Operand::block(next), Operand::block(absent)}, sl);
        setBlock(next);
    }
}

namespace {
/// Whether a dynamic outer dimension with a loop variable holds this one.
bool foreachHeld(const ast::ForeachLoopStatement& f, std::size_t dimension) {
    for (std::size_t d = 0; d < dimension; ++d)
        if (!f.loopDims[d].range && f.loopDims[d].loopVar != nullptr) return true;
    return false;
}
}  // namespace

// J9: retain the key across the body, then search the current array for its
// successor. The array and position passed to visit come from the same lookup.
template <class ReadContainer, class LowerBody, class Holders>
void Lowerer::lowerAssocForeach(const std::vector<Place>& key, const Val& initial,
                                std::size_t owner, slang::SourceLocation sl,
                                ReadContainer readContainer, LowerBody lowerBody, Holders holders) {
    // Every index type takes the rule of next(): after each iteration the
    // least key now present that is greater than the key just visited, so
    // a deletion or insertion in the body moves no other key's turn
    // (UNSPECIFIED_BEHAVIOR J9, SIR_SPEC.md 5.8).
    const auto parts = design_.typeEntry(initial.type.detail).keyParts;
    const auto loop = b_.loops.size();
    b_.loops.push_back(Loop{.named = b_.named.size(), .lexicalDepth = b_.lexicalStack.size()});
    b_.loops.back().breakOwner = owner;
    const auto visit = newBlock();
    const auto array = blockParam(visit, initial.type);
    const auto position = blockParam(visit, sir::u2(64));
    const auto branch = [&](const Val& present, const Val& table, const Val& at) {
        terminate(Op::BrIf,
                  {present.op, Operand::block(visit, 2), table.op, at.op,
                   Operand::block(breakTarget(loop))},
                  sl);
    };
    const auto size = emit(Op::ContainerSize, sir::u2(64), {initial.op}, sl);
    const auto zero = constant(sir::u2(64), 0);
    branch(emit(Op::Ne, sir::u2(1), {size.op, zero.op}, sl), initial, zero);
    setBlock(visit);
    for (std::uint32_t j = 0; j < parts.size(); ++j) {
        const auto current =
            emit(Op::ContainerRead, parts[j],
                 {array.op, Operand::str("key"), position.op, constant(sir::u2(32), j).op}, sl);
        storePlace(key[j], current, false, sl);
    }
    lowerBody();
    if (!b_.dead) jump(continueTarget(loop), sl);
    if (b_.loops[loop].continueTo != sir::kNone) {
        setBlock(b_.loops[loop].continueTo);
        // The array is read again through the entries that hold it (J11).
        holders(breakTarget(loop));
        auto search = currentKey(key, initial.type, sl);
        const auto table = readContainer();
        search.insert(search.begin(), table.op);
        const auto next = emit(Op::AssocNext, sir::s2(64), std::move(search), sl);
        const auto found = emit(Op::Ge, sir::u2(1), {next.op, constant(sir::s2(64), 0).op}, sl);
        branch(found, table, coerce(next, sir::u2(64), sl));
    }
    endLoop(loop);
}

// Dynamic foreach uses the same loop exits and frame indices as fixed
// foreach. Save each dimension's entry bound across waits (12.7.3).
void Lowerer::lowerDynamicForeach(const ast::ForeachLoopStatement& f, std::size_t k,
                                  slang::SourceLocation sl) {
    if (k == f.loopDims.size()) {
        lowerStatement(f.body);
        return;
    }
    // The container of dimension k, read from the array through the current
    // indices or keys of the outer dimensions. It is read again inside the
    // loop, where a value from before a wait in the body cannot be used.
    const auto containerAt = [&](std::size_t depth) {
        auto value = indexContainer(f.arrayRef, sl);
        for (std::size_t d = 0; d < depth; ++d) {
            if (!sir::isContainer(value.type)) unsupported(sl, "foreach of this nested dimension");
            value = foreachElement(value, *f.loopDims[d].loopVar, sl);
        }
        return value;
    };
    const auto dimensionValue = [&] { return containerAt(k); };
    const auto holders = [&](sir::BlockId absent) {
        if (k > 0) foreachHolders(f, k, absent, sl, containerAt);
    };
    const auto value = dimensionValue();
    const auto& iterator = *f.loopDims[k].loopVar;
    if (value.type.kind == sir::TypeKind::Assoc) {
        lowerAssocForeach(
            keyPlaces(iterator, sl), value, b_.loops.size() - k, sl, dimensionValue,
            [&] { lowerDynamicForeach(f, k + 1, sl); }, holders);
        return;
    }
    const bool string = value.type.kind == sir::TypeKind::String;
    if (!sir::isContainer(value.type) && !string)
        unsupported(sl, "foreach of this nested dimension");
    const auto limit = newFrameVar(sir::u2(64));
    // A string's characters number len() (12.7.3, 6.16.1).
    const auto size =
        string ? coerce(emit(Op::Builtin, sir::s2(32), {Operand::str("len"), value.op}, sl),
                        sir::u2(64), sl)
               : emit(Op::ContainerSize, sir::u2(64), {value.op}, sl);
    emitVoid(Op::Fstore, {Operand::frame(limit), size.op}, sl);
    const auto index = frameVarOf(iterator, sl);
    const auto type = frameVar(index).type;
    emitVoid(Op::Fstore, {Operand::frame(index), constant(type, 0).op}, sl);
    const auto cond = newBlock();
    jump(cond, sl);
    setBlock(cond);
    const auto loop = b_.loops.size();
    b_.loops.push_back(Loop{.named = b_.named.size(), .lexicalDepth = b_.lexicalStack.size()});
    b_.loops.back().breakOwner = loop - k;
    holders(breakTarget(loop));
    const auto i = coerce(emit(Op::Fload, type, {Operand::frame(index)}, sl), sir::u2(64), sl);
    const auto n = emit(Op::Fload, sir::u2(64), {Operand::frame(limit)}, sl);
    const auto test = emit(Op::Lt, sir::u2(1), {i.op, n.op}, sl);
    const auto inner = newBlock();
    terminate(Op::BrIf, {test.op, Operand::block(inner), Operand::block(breakTarget(loop))}, sl);
    setBlock(inner);
    lowerDynamicForeach(f, k + 1, sl);
    if (!b_.dead) jump(continueTarget(loop), sl);
    if (b_.loops[loop].continueTo != sir::kNone) {
        setBlock(b_.loops[loop].continueTo);
        const auto old = emit(Op::Fload, type, {Operand::frame(index)}, sl);
        const auto next = emit(Op::Add, type, {old.op, constant(type, 1).op}, sl);
        emitVoid(Op::Fstore, {Operand::frame(index), next.op}, sl);
        jump(cond, sl);
    }
    endLoop(loop);
}

Val Lowerer::foreachContainerAt(const ast::ForeachLoopStatement& f, std::size_t dimension,
                                slang::SourceLocation sl) {
    // Fixed unpacked prefixes live in slot/frame dimensions; subsequent
    // dynamic dimensions live in typed heap values. Read the current outer
    // indices again at each dimension's entry, so no SSA value spans a wait.
    const ast::Type* type = &f.arrayRef.type->getCanonicalType();
    std::optional<Storage> fixed;
    std::size_t prefix = 0;
    const auto indexAt = [&](std::size_t d) {
        if (f.loopDims[d].loopVar == nullptr)
            unsupported(sl, "foreach over a dynamic dimension after an omitted dimension");
        const auto index = frameVarOf(*f.loopDims[d].loopVar, sl);
        return emit(Op::Fload, frameVar(index).type, {Operand::frame(index)}, sl);
    };
    while (prefix < dimension && type->kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        if (!fixed) {
            fixed = storageOf(f.arrayRef, sl);
            if (!fixed) unsupported(sl, "foreach of this fixed array representation");
        }
        addIndex(*fixed, indexAt(prefix));
        type = &type->as<ast::FixedSizeUnpackedArrayType>().elementType.getCanonicalType();
        ++prefix;
    }
    // A string is a dynamic array of its characters (12.7.3).
    if (!isDynamicContainer(*type) && !type->isString() && !type->isAssociativeArray())
        unsupported(sl, "foreach over a dynamically sized dimension");
    auto value = fixed ? loadPlace(storagePlace(*fixed), sl) : lowerExpr(f.arrayRef);
    for (std::size_t d = prefix; d < dimension; ++d) {
        if (!sir::isContainer(value.type)) unsupported(sl, "foreach of this nested dimension");
        if (f.loopDims[d].loopVar == nullptr)
            unsupported(sl, "foreach over a dynamic dimension after an omitted dimension");
        value = foreachElement(value, *f.loopDims[d].loopVar, sl);
    }
    if (!sir::isContainer(value.type) && value.type.kind != sir::TypeKind::String)
        unsupported(sl, "foreach of this nested dimension");
    return value;
}

void Lowerer::lowerMixedForeach(const ast::ForeachLoopStatement& f, std::size_t dimension,
                                std::size_t owner, slang::SourceLocation sl) {
    checkStack(sl);
    if (dimension == f.loopDims.size()) {
        lowerStatement(f.body);
        return;
    }
    const auto& dim = f.loopDims[dimension];
    if (dim.loopVar == nullptr) {
        // A skipped dimension is not visited, even if it is empty. A later
        // named dynamic dimension is already rejected by slang (12.7.3).
        lowerMixedForeach(f, dimension + 1, owner, sl);
        return;
    }
    const auto containerAt = [&](std::size_t depth) { return foreachContainerAt(f, depth, sl); };
    const bool held = foreachHeld(f, dimension);
    const auto holders = [&](sir::BlockId absent) {
        if (held) foreachHolders(f, dimension, absent, sl, containerAt);
    };
    std::optional<sir::FrameVarId> limit;
    if (!dim.range) {
        const auto value = foreachContainerAt(f, dimension, sl);
        if (value.type.kind == sir::TypeKind::Assoc) {
            lowerAssocForeach(
                keyPlaces(*dim.loopVar, sl), value, owner, sl,
                [&] { return foreachContainerAt(f, dimension, sl); },
                [&] { lowerMixedForeach(f, dimension + 1, owner, sl); }, holders);
            return;
        }
        limit = newFrameVar(sir::u2(64));
        // A string's characters number len() (12.7.3, 6.16.1).
        const auto size =
            value.type.kind == sir::TypeKind::String
                ? coerce(emit(Op::Builtin, sir::s2(32), {Operand::str("len"), value.op}, sl),
                         sir::u2(64), sl)
                : emit(Op::ContainerSize, sir::u2(64), {value.op}, sl);
        emitVoid(Op::Fstore, {Operand::frame(*limit), size.op}, sl);
    }
    const auto index = frameVarOf(*dim.loopVar, sl);
    const auto type = frameVar(index).type;
    const std::int64_t left = dim.range ? dim.range->left : 0;
    const bool ascending = !dim.range || dim.range->left <= dim.range->right;
    emitVoid(Op::Fstore,
             {Operand::frame(index), constant(type, static_cast<std::uint64_t>(left)).op}, sl);
    const auto cond = newBlock();
    jump(cond, sl);
    setBlock(cond);
    const auto loop = b_.loops.size();
    b_.loops.push_back(Loop{.named = b_.named.size(), .lexicalDepth = b_.lexicalStack.size()});
    b_.loops.back().breakOwner = owner;
    holders(breakTarget(loop));
    const auto current = emit(Op::Fload, type, {Operand::frame(index)}, sl);
    const auto test = [&] {
        if (dim.range)
            return emit(
                ascending ? Op::Le : Op::Ge, sir::u2(1),
                {current.op, constant(type, static_cast<std::uint64_t>(dim.range->right)).op}, sl);
        const auto bound = emit(Op::Fload, sir::u2(64), {Operand::frame(*limit)}, sl);
        return emit(Op::Lt, sir::u2(1), {coerce(current, sir::u2(64), sl).op, bound.op}, sl);
    }();
    const auto inner = newBlock();
    terminate(Op::BrIf, {test.op, Operand::block(inner), Operand::block(breakTarget(loop))}, sl);
    setBlock(inner);
    lowerMixedForeach(f, dimension + 1, owner, sl);
    if (!b_.dead) jump(continueTarget(loop), sl);
    if (b_.loops[loop].continueTo != sir::kNone) {
        setBlock(b_.loops[loop].continueTo);
        const auto old = emit(Op::Fload, type, {Operand::frame(index)}, sl);
        if (dim.range) {
            // The iterator is an int. Stop at the last index before its
            // increment/decrement could wrap at either signed endpoint.
            const auto last =
                emit(Op::Eq, sir::u2(1),
                     {old.op, constant(type, static_cast<std::uint64_t>(dim.range->right)).op}, sl);
            const auto step = newBlock();
            terminate(Op::BrIf, {last.op, Operand::block(breakTarget(loop)), Operand::block(step)},
                      sl);
            setBlock(step);
        }
        const auto next =
            emit(ascending ? Op::Add : Op::Sub, type, {old.op, constant(type, 1).op}, sl);
        emitVoid(Op::Fstore, {Operand::frame(index), next.op}, sl);
        jump(cond, sl);
    }
    endLoop(loop);
}

void Lowerer::lowerForeach(const std::vector<const ast::ForeachLoopStatement::LoopDim*>& dims,
                           std::size_t k, const ast::Statement& body, slang::SourceLocation sl) {
    if (k == dims.size()) {
        lowerStatement(body);
        return;
    }
    // Each index runs from the left bound to the right bound (12.7.3).
    const ast::ForeachLoopStatement::LoopDim& d = *dims[k];
    const sir::FrameVarId fv = frameVarOf(*d.loopVar, sl);
    const Type t = frameVar(fv).type;
    const slang::ConstantRange range = d.range.value_or(slang::ConstantRange{});
    const std::int64_t left = range.left;
    const std::int64_t right = range.right;
    emitVoid(Op::Fstore, {Operand::frame(fv), constant(t, static_cast<std::uint64_t>(left)).op},
             sl);
    const sir::BlockId cond = newBlock();
    jump(cond, sl);
    setBlock(cond);
    const std::size_t loop = b_.loops.size();
    b_.loops.push_back(Loop{.named = b_.named.size(), .lexicalDepth = b_.lexicalStack.size()});
    b_.loops.back().breakOwner = loop - k;
    const Val i = emit(Op::Fload, t, {Operand::frame(fv)}, sl);
    const Type bt = sir::isFourState(t) ? sir::u4(1) : sir::u2(1);
    const Val c = emit(left <= right ? Op::Le : Op::Ge, bt,
                       {i.op, constant(t, static_cast<std::uint64_t>(right)).op}, sl);
    const sir::BlockId inner = newBlock();
    terminate(Op::BrIf, {c.op, Operand::block(inner), Operand::block(breakTarget(loop))}, sl);
    setBlock(inner);
    lowerForeach(dims, k + 1, body, sl);
    if (!b_.dead) jump(continueTarget(loop), sl);
    if (b_.loops[loop].continueTo != sir::kNone) {
        setBlock(b_.loops[loop].continueTo);
        const Val i2 = emit(Op::Fload, t, {Operand::frame(fv)}, sl);
        if ((left <= right && right == INT32_MAX) || (left > right && right == INT32_MIN)) {
            // The implicit int iterator cannot represent the first index past this endpoint.
            const Val last =
                emit(Op::Eq, bt, {i2.op, constant(t, static_cast<std::uint64_t>(right)).op}, sl);
            const auto step = newBlock();
            terminate(Op::BrIf, {last.op, Operand::block(breakTarget(loop)), Operand::block(step)},
                      sl);
            setBlock(step);
        }
        const Val n = emit(left <= right ? Op::Add : Op::Sub, t, {i2.op, constant(t, 1).op}, sl);
        emitVoid(Op::Fstore, {Operand::frame(fv), n.op}, sl);
        jump(cond, sl);
    }
    endLoop(loop);
}

sir::ProcessId Lowerer::forkChild(ForkCode code, const ForkBranch& branch,
                                  slang::function_ref<void()> body) {
    // The parent is the process, or the task, whose body holds the fork.
    sir::Process child;
    child.name = (b_.isSub ? design().subroutine(b_.sub).name : proc().name) + "." + branch.name;
    child.kind = sir::ProcessKind::General;
    child.instance = b_.isSub ? design().subroutine(b_.sub).instance : proc().instance;
    child.parent = bodyOwner();
    child.loc = loc(branch.at);
    child.blocks.resize(1);
    const auto id = static_cast<sir::ProcessId>(design().processes.size());
    Body next;
    next.proc = id;
    captureForkEnvironment(code, child, next, branch.waits);
    design().processes.push_back(std::move(child));
    Body saved = std::move(b_);
    b_ = std::move(next);
    initLexical(branch.automatic);
    b_.scale = saved.scale;
    b_.scope = branch.scope;
    b_.implicitWaits = saved.implicitWaits;
    body();
    if (!b_.dead) terminate(Op::Ret, {}, branch.fork);
    finishLexical();
    // The branches are statements of the fork, so what they read counts for
    // the implicit sensitivity of a statement around it (9.4.2.2).
    const auto reads = std::exchange(b_.reads, {});
    const auto virtualReads = std::exchange(b_.virtualReads, {});
    b_ = std::move(saved);
    b_.reads.insert(b_.reads.end(), reads.begin(), reads.end());
    b_.virtualReads.insert(b_.virtualReads.end(), virtualReads.begin(), virtualReads.end());
    return id;
}

void Lowerer::lowerFork(const ast::BlockStatement& b) {
    const slang::SourceLocation sl = startOf(b);
    // Each statement of the fork is a child process (SIR_SPEC.md 7.5).
    std::vector<const ast::Statement*> stmts;
    if (b.body.kind == ast::StatementKind::List) {
        for (const ast::Statement* item : b.body.as<ast::StatementList>().list)
            stmts.push_back(item);
    } else {
        stmts.push_back(&b.body);
    }
    ensureLexical();
    const bool automatic =
        b.blockSymbol != nullptr
            ? b.blockSymbol->defaultLifetime == ast::VariableLifetime::Automatic
            : !b_.lexicalStack.empty() && b_.lexical[b_.lexicalStack.back()].defaultAutomatic;
    std::optional<std::uint32_t> control;
    std::optional<sir::BlockId> exit;
    if (b.blockSymbol != nullptr && disableTargets_.contains(b.blockSymbol)) {
        control = scopeOf(*b.blockSymbol);
        exit = newBlock();
        emitVoid(Op::ScopeEnter, {Operand::scope(*control), Operand::block(*exit)}, sl);
    }
    pushLexical(automatic, control, sl, &b);
    const std::uint32_t forkNumber = b_.forks++;
    // Children not waited for may outlive the named blocks around the fork.
    if (b.blockKind != ast::StatementBlockKind::JoinAll)
        for (Body::Named& n : b_.named)
            n.spawns = true;
    const std::string scope = scopeInside(b.blockSymbol);
    // Declarations belong to the parallel scope, not to its child processes.
    // Static initializers use the existing pre-time-zero path; automatic
    // initializers run in the parent before any child is made (9.3.2).
    const std::string outerScope = std::exchange(b_.scope, scope);
    for (const ast::Statement* stmt : stmts)
        if (stmt->kind == ast::StatementKind::VariableDeclaration) lowerStatement(*stmt);
    b_.scope = outerScope;
    triggerBlockEvent(b.blockSymbol, true, sl);
    placeStatement(&b, Mark::Begin);
    const bool hasChildren = std::any_of(stmts.begin(), stmts.end(), [](const auto* stmt) {
        return stmt->kind != ast::StatementKind::VariableDeclaration &&
               stmt->kind != ast::StatementKind::Empty;
    });
    if (hasChildren) promoteLexical();
    std::vector<Operand> ops;
    for (std::size_t i = 0; i < stmts.size(); ++i) {
        if (stmts[i]->kind == ast::StatementKind::VariableDeclaration) continue;
        if (stmts[i]->kind == ast::StatementKind::Empty) continue;
        const ForkBranch branch{.name =
                                    "fork" + std::to_string(forkNumber) + "." + std::to_string(i),
                                .at = startOf(*stmts[i]),
                                .fork = sl,
                                .scope = scope,
                                .automatic = automatic,
                                .waits = b.blockKind == ast::StatementBlockKind::JoinAll};
        ops.push_back(Operand::process(forkChild(stmts[i], branch, [&] {
            associateOutermostScope(*stmts[i]);
            lowerStatement(*stmts[i]);
        })));
    }
    // A declaration-only parallel block has no children and cannot wait.
    const auto finish = [&] {
        triggerBlockEvent(b.blockSymbol, false, sl);
        popLexical(sl);
        if (control) {
            emitVoid(Op::ScopeLeave, {Operand::scope(*control)}, sl);
            terminate(Op::Br, {Operand::block(*exit)}, sl);
            setBlock(*exit);
        }
    };
    if (ops.empty()) {
        finish();
        return;
    }
    const char* join = b.blockKind == ast::StatementBlockKind::JoinAll   ? "join"
                       : b.blockKind == ast::StatementBlockKind::JoinAny ? "join_any"
                                                                         : "join_none";
    ops.push_back(Operand::str(join));
    const sir::BlockId cont = newBlock();
    ops.push_back(Operand::block(cont));
    terminate(Op::Fork, std::move(ops), sl);
    setBlock(cont);
    finish();
}

void Lowerer::lowerDisable(const ast::DisableStatement& d) {
    const slang::SourceLocation sl = d.sourceRange.start();
    const ast::Expression& t = d.target;
    const ast::Symbol* sym = t.kind == ast::ExpressionKind::ArbitrarySymbol
                                 ? t.as<ast::ArbitrarySymbolExpression>().symbol.get()
                                 : nullptr;
    if (sym == nullptr) unsupported(sl, "disable of this target");
    if (sym->kind == ast::SymbolKind::Subroutine) {
        // Every call of the task ends (9.6.2): of a task that modules define
        // for an interface, the calls of every definition, or of the one that
        // the name leads to through its module (25.7.4).
        const auto& task = sym->as<ast::SubroutineSymbol>();
        auto bodies = definitionsOf(task);
        const auto& path = t.as<ast::ArbitrarySymbolExpression>().hierRef.path;
        if (const auto* one = definitionThrough(task, path)) bodies = {one};
        placeStatement(&d, Mark::End);
        for (const auto* body : bodies)
            emitVoid(Op::DisableTask, {Operand::subroutine(subroutineOf(*body, sl))}, sl);
        return;
    }
    if (sym->kind != ast::SymbolKind::StatementBlock) unsupported(sl, "disable of this block");
    if (assertionLabels_.contains(sym)) {
        emitVoid(Op::ReportCancel, {Operand::scope(scopeOf(*sym))}, sl);
        return;
    }
    std::size_t at = b_.named.size();
    for (std::size_t i = b_.named.size(); i-- > 0 && at == b_.named.size();)
        if (b_.named[i].sym == sym) at = i;
    if (at != b_.named.size() && !b_.named[at].scope) {
        // A block around it in this body that nothing else reaches: go to
        // its end, leaving the scopes in between (SIR_SPEC.md 7.2).
        Body::Named& n = b_.named[at];
        unwindLexical(n.lexicalDepth, sl);
        if (!n.exit) n.exit = newBlock();
        placeStatement(&d, Mark::End);
        terminate(Op::Br, {Operand::block(*n.exit)}, sl);
        return;
    }
    const auto scope = scopeOf(*sym);
    placeStatement(&d, Mark::End);
    emitVoid(Op::DisableScope, {Operand::scope(scope)}, sl);
    // A block around it ends here; the kernel goes on at its exit.
    if (at == b_.named.size()) return;
    if (const std::optional<sir::BlockId> exit = b_.named[at].exit)
        terminate(Op::Br, {Operand::block(*exit)}, sl);
}

std::uint32_t Lowerer::scopeOf(const ast::Symbol& block) {
    if (const auto it = scopeIds_.find(&block); it != scopeIds_.end()) return it->second;
    const std::uint32_t id = design_.numScopes++;
    scopeIds_.emplace(&block, id);
    return id;
}

void Lowerer::leaveScopes(std::size_t from, slang::SourceLocation sl) {
    if (!b_.lexicalStack.empty()) {
        const auto depth = from == 0                ? 1
                           : from < b_.named.size() ? b_.named[from].lexicalDepth
                                                    : b_.lexicalStack.size();
        jumpOut(depth, sl);
        return;
    }
    for (std::size_t i = b_.named.size(); i-- > from;)
        if (const std::optional<std::uint32_t> scope = b_.named[i].scope)
            emitVoid(Op::ScopeLeave, {Operand::scope(*scope)}, sl);
}

void Lowerer::scanDisables(const ast::RootSymbol& root) {
    // The named blocks around the statement being visited, in its body: a
    // procedure, a subroutine or a fork branch. A disable of a block ends
    // every process started in it, with their descendants (9.6.2): a block
    // where a process may start is one that spawns, and so is not left
    // with a plain jump. The code of a randsequence production may stand in
    // a subroutine of its own, so it leaves the blocks before `code` as if
    // from outside.
    struct Around {
        std::vector<const ast::Symbol*> blocks;
        std::size_t code = 0;
    };
    std::vector<Around> bodies(1);
    VisitRandSequenceBlocks sequences;
    std::size_t spawns = 0;
    const auto spawn = [&] {
        ++spawns;
        for (const ast::Symbol* b : bodies.back().blocks)
            blocksThatSpawn_.insert(b);
    };
    auto visitor = ast::makeVisitor(
        [&](auto& v, const ast::RandSequenceStatement& r) {
            const std::size_t at = bodies.size() - 1;
            const std::size_t outer = std::exchange(bodies[at].code, bodies[at].blocks.size());
            sequences(v, r);
            bodies[at].code = outer;
        },
        [&](auto& v, const ast::ProceduralBlockSymbol& pb) {
            bodies.emplace_back();
            v.visitDefault(pb);
            bodies.pop_back();
        },
        [&](auto& v, const ast::SubroutineSymbol& sub) {
            bodies.emplace_back();
            v.visitDefault(sub);
            bodies.pop_back();
        },
        [&](auto& v, const ast::BlockStatement& b) {
            if (b.blockKind == ast::StatementBlockKind::Sequential) {
                const bool named = b.blockSymbol != nullptr && !b.blockSymbol->name.empty();
                if (named && leavesReport(b.body)) assertionLabels_.insert(b.blockSymbol);
                if (named) bodies.back().blocks.push_back(b.blockSymbol);
                v.visitDefault(b);
                if (named) bodies.back().blocks.pop_back();
                return;
            }
            // Each statement of a fork is a process of its own (9.3.2).
            const std::size_t before = spawns;
            const auto branch = [&](const ast::Statement& st) {
                bodies.emplace_back();
                st.visit(v);
                bodies.pop_back();
            };
            if (b.body.kind == ast::StatementKind::List) {
                for (const ast::Statement* item : b.body.as<ast::StatementList>().list)
                    branch(*item);
            } else {
                branch(b.body);
            }
            // join_any and join_none leave children running; a join leaves
            // what its branches started without waiting (9.6.1).
            if (b.blockKind != ast::StatementBlockKind::JoinAll || spawns != before) spawn();
        },
        [&](auto& v, const ast::CovergroupType& group) {
            noteBlockEvents(group);
            v.visitDefault(group);
        },
        [&](auto& v, const ast::ProceduralAssignStatement& s) {
            noteForce(s);  // before a port is one net
            v.visitDefault(s);
        },
        [&](auto& v, const ast::DisableStatement& d) {
            if (d.target.kind == ast::ExpressionKind::ArbitrarySymbol) {
                const ast::Symbol* sym = d.target.as<ast::ArbitrarySymbolExpression>().symbol.get();
                disableTargets_.insert(sym);
                const auto& [blocks, code] = bodies.back();
                if (std::find(blocks.begin() + static_cast<std::ptrdiff_t>(code), blocks.end(),
                              sym) == blocks.end())
                    disabledFromOutside_.insert(sym);
            }
            v.visitDefault(d);
        },
        [&](auto& v, const ast::CallExpression& c) {
            // A task may start processes it does not wait for, and so may a
            // function with a fork-join_none (13.4.4).
            if (!c.isSystemCall()) {
                const ast::SubroutineSymbol& sub = *std::get<0>(c.subroutine);
                if (sub.subroutineKind == ast::SubroutineKind::Task || mayFork(sub)) spawn();
            } else if (c.getSubroutineName() == "$sdf_annotate") {
                // P6 M6 step 3: known before any gate is lowered.
                sdfAnnotate_ = true;
            }
            v.visitDefault(c);
        });
    root.visit(visitor);
}

bool Lowerer::mayFork(const ast::SubroutineSymbol& sub) {
    if (const auto it = mayFork_.find(&sub); it != mayFork_.end()) return it->second;
    mayFork_[&sub] = false;  // a recursive call adds nothing
    bool forks = false;
    auto visitor = ast::makeVisitor(
        VisitRandSequenceBlocks{},
        [&](auto& v, const ast::BlockStatement& b) {
            if (b.blockKind != ast::StatementBlockKind::Sequential) forks = true;
            v.visitDefault(b);
        },
        [&](auto& v, const ast::CallExpression& c) {
            if (!c.isSystemCall() && mayFork(*std::get<0>(c.subroutine))) forks = true;
            v.visitDefault(c);
        });
    if (isBroadcast(sub)) forks = true;
    definitionOf(sub).visit(visitor);
    mayFork_[&sub] = forks;
    return forks;
}

void Lowerer::lowerWaitOrder(const ast::WaitOrderStatement& w) {
    // The kernel follows the order of the triggers (15.5.4; SCHEDULER_SPEC.md
    // 9.4); the action block runs as part of the process.
    const slang::SourceLocation sl = w.sourceRange.start();
    std::vector<Operand> ops;
    for (const ast::Expression* event : w.events) {
        const TimingReads timing(*this);
        ops.push_back(eventOperand(*event, sl));
    }
    const sir::BlockId done = newBlock();
    const sir::BlockId failed = newBlock();
    const sir::BlockId join = newBlock();
    ops.push_back(Operand::block(done));
    ops.push_back(Operand::block(failed));
    terminate(Op::WaitOrder, std::move(ops), sl);
    setBlock(done);
    if (w.ifTrue != nullptr) lowerStatement(*w.ifTrue);
    jump(join, sl);
    setBlock(failed);
    if (w.ifFalse != nullptr)
        lowerStatement(*w.ifFalse);
    else
        emitVoid(Op::Syscall,
                 {Operand::str("$error"), scopeOperand(), Operand::str("wait_order failed")}, sl);
    jump(join, sl);
    setBlock(join);
}

void Lowerer::lowerWait(const ast::WaitStatement& w) {
    // wait.cond goes on at once when the guard is true, and else when it
    // becomes true (9.4.3, SIR_SPEC.md 7.2).
    const slang::SourceLocation sl = w.sourceRange.start();
    const sir::SubroutineId id = guardOf(w.cond, "wait", sl);
    waitedOn_.insert(id);
    const sir::BlockId cont = newBlock();
    terminate(Op::WaitCond, {Operand::subroutine(id), Operand::block(cont)}, sl);
    setBlock(cont);
    lowerStatement(w.stmt);
}

sir::SubroutineId Lowerer::guardOf(const ast::Expression& cond, const char* what,
                                   slang::SourceLocation sl) {
    return waiterOf(sir::SubroutineKind::Guard, cond, what, sl);
}

sir::SubroutineId Lowerer::watchOf(const ast::Expression& e, slang::SourceLocation sl,
                                   std::span<const ast::Expression* const> indices,
                                   std::optional<DetachedWatch> detached) {
    // 14.15: evaluate each clockvar index once at registration. A
    // suspended body owns its frame. A detached event must instead
    // own the values and supply them to each invocation of the watch.
    decltype(heldValues_) once;
    for (const auto* index : indices) {
        const Val v = lowerExpr(*index);
        if (detached) {
            detached->indices.push_back(captureNbaValue(detached->capture, v, sl));
        } else {
            const auto var = newFrameVar(v.type);
            emitVoid(Op::Fstore, {Operand::frame(var), v.op}, sl);
            once[index] = {var, v.type};
        }
    }
    const auto type = watchedType(e, sl);
    return waiterWith(sir::SubroutineKind::Watch, type, "event", sl, detached.has_value(), [&] {
        if (detached) {
            auto& params = design_.subroutine(b_.sub).params;
            for (std::size_t i = 0; i < indices.size(); ++i) {
                const auto type = detached->capture.layout.values[detached->indices[i].index()];
                const auto var = newFrameVar(type);
                params.push_back(
                    {"$index" + std::to_string(i), sir::Direction::Input, type, sir::kNone, var});
                once[indices[i]] = {var, type};
            }
        }
        heldValues_.swap(once);
        try {
            Val result = lowerExpr(e);
            if (sir::isClass(result.type)) result = emit(Op::ObjectId, type, {result.op}, sl);
            if (e.type->isFloating()) result = watchedReal(result, sl);
            heldValues_.swap(once);
            return result;
        } catch (...) {
            heldValues_.swap(once);
            throw;
        }
    });
}

sir::Type Lowerer::watchedType(const ast::Expression& e, slang::SourceLocation sl) {
    if (e.type->isClass() || e.type->isNull() || e.type->isFloating()) return sir::u2(64);
    if (!e.type->isIntegral() && !e.type->isString() && !e.type->isVirtualInterface())
        unsupported(sl, "event control on an expression of this type");
    return typeOf(*e.type, sl);
}

Val Lowerer::watchedReal(const Val& value, slang::SourceLocation sl) {
    // Its bits, as a change of a real variable is one of them.
    return bitsOfReal(coerce(value, Type{sir::TypeKind::Real, 0}, sl), sl);
}

std::vector<const ast::Expression*> Lowerer::clockvarIndices(const ast::Expression& e) {
    std::vector<const ast::Expression*> out;
    const auto dynamic = [&](const ast::Expression& index) {
        if (!constInt(index)) out.push_back(&index);
    };
    auto visitor = ast::makeVisitor(
        [&](auto& v, const ast::ElementSelectExpression& s) {
            if (drivenClockvar(s.value()) == nullptr) return v.visitDefault(s);
            // A captured index already includes its entire expression.
            s.value().visit(v);
            dynamic(s.selector());
        },
        [&](auto& v, const ast::RangeSelectExpression& s) {
            if (drivenClockvar(s.value()) == nullptr) return v.visitDefault(s);
            s.value().visit(v);
            dynamic(s.left());
            dynamic(s.right());
        });
    e.visit(visitor);
    return out;
}

Operand Lowerer::signalOperand(const ast::Expression& e, slang::SourceLocation sl) {
    if (const auto range = eventSlot(e)) {
        auto operand = Operand::slot(range->slot, range->lsb, range->width);
        operand.firstElem = range->firstElem;
        operand.numElems = range->numElems;
        return operand;
    }
    watchedType(e, sl);  // Reported at the control, not at the expression.
    return Operand::subroutine(watchOf(e, e.sourceRange.start(), clockvarIndices(e)));
}

sir::SubroutineId Lowerer::waiterOf(sir::SubroutineKind kind, const ast::Expression& e,
                                    const char* what, slang::SourceLocation sl, bool detached) {
    const bool guard = kind == sir::SubroutineKind::Guard;
    return waiterWith(kind, guard ? sir::u4(1) : typeOf(*e.type, sl), what, sl, detached,
                      [&] { return guard ? lowerCondition(e) : lowerExpr(e); });
}

sir::SubroutineId Lowerer::waiterWith(sir::SubroutineKind kind, sir::Type returnType,
                                      const char* what, slang::SourceLocation sl, bool detached,
                                      const std::function<Val()>& value) {
    const bool guard = kind == sir::SubroutineKind::Guard;
    const sir::Owner owner = bodyOwner();
    sir::Subroutine g;
    g.name = (b_.isSub ? design_.subroutine(b_.sub).name : proc().name) + "." + what +
             std::to_string(b_.guards++);
    g.kind = detached ? sir::SubroutineKind::Function : kind;
    g.automatic = detached;
    g.instance = b_.isSub ? design_.subroutine(b_.sub).instance : proc().instance;
    if (!detached) g.frameOf = owner;
    g.returnType = returnType;
    g.loc = loc(sl);
    g.blocks.resize(1);
    const auto id = static_cast<sir::SubroutineId>(design_.subroutines.size());
    design_.subroutines.push_back(std::move(g));
    Body saved = std::move(b_);
    b_ = Body{};
    b_.isSub = true;
    b_.sub = id;
    if (!detached) {
        b_.subSymbol = saved.subSymbol;  // the variables of a waiting task are its own
        b_.frameVars = saved.frameVars;
        b_.structFrames = saved.structFrames;
        // And its receiver, for the fields of `this` that the condition reads
        // (SCHEDULER_SPEC.md 9.5).
        b_.classReceiverSymbol = saved.classReceiverSymbol;
        b_.coverageReceiver = saved.coverageReceiver;
        b_.receiverType = saved.receiverType;
    }
    b_.scale = saved.scale;
    b_.scope = saved.scope;
    try {
        const sir::Type rt = design_.subroutine(id).returnType;
        terminate(Op::Ret, {coerce(value(), rt, sl).op}, sl);
    } catch (const Unsupported&) {
        b_ = std::move(saved);
        throw;
    }
    b_ = std::move(saved);
    // What the guard's calls write counts as the waiting body's.
    callees_.add(b_, id);
    if (kind == sir::SubroutineKind::Watch) waitedOn_.insert(id);
    // A VPI application requests the expression during calltf. An
    // evaluator, unlike a scheduler predicate, may have side effects.
    if (kind == sir::SubroutineKind::VpiArgument) return id;
    // The kernel evaluates the condition in the middle of the write that
    // changed what it reads (SCHEDULER_SPEC.md 9.5) or that made the
    // event, so it may not write a variable or a net itself.
    std::set<sir::SubroutineId> seen;
    if (writesOutside(id, seen))
        unsupported(sl, guard ? std::string(what) + " condition that writes a variable or net"
                              : std::string("event expression that writes a variable or net"));
    return id;
}

bool Lowerer::writesOutside(sir::SubroutineId id, std::set<sir::SubroutineId>& seen) const {
    if (!seen.insert(id).second) return false;
    for (const auto* writes : {&subWrites_, &subHandleWrites_})
        if (const auto it = writes->find(id); it != writes->end())
            for (const sir::SlotRange& r : it->second)
                if (design_.slot(r.slot).subroutine == sir::kNone) return true;
    if (const auto it = callees_.all.bySubroutine.find(id); it != callees_.all.bySubroutine.end())
        for (const sir::SubroutineId c : it->second)
            if (writesOutside(c, seen)) return true;
    return false;
}

std::vector<Lowerer::HeldTarget> Lowerer::heldTargets(const Place& place,
                                                      slang::SourceLocation sl) {
    // The places of a target of assign, force, deassign and release: a
    // variable, a net, a constant part of a net, or a concatenation of
    // them (10.6.1, 10.6.2), most significant first. slang rejects the
    // others. Each slot is marked as a force target (SCHEDULER_SPEC.md
    // 14.4).
    std::vector<HeldTarget> out;
    const auto add = [&](const Place& p, auto& self) -> void {
        if (p.kind == Place::Kind::Concat) {
            for (const Place& part : p.base)
                self(part, self);
            return;
        }
        if (p.kind == Place::Kind::Frame)
            unsupported(sl, "an automatic variable as the target of assign or force");
        // A whole slot, or an element or bits of one: the other places have
        // no slot to look up.
        const bool ofSlot = p.kind == Place::Kind::Slot ||
                            ((p.kind == Place::Kind::Element || p.kind == Place::Kind::Bits) &&
                             p.home == Place::Home::Slot);
        if (!ofSlot) unsupported(sl, "this target of assign or force");
        sir::Slot& slot = design_.slot(p.slot);
        if (!sir::isIntegral(slot.type) && !isReal(slot.type))
            unsupported(sl, "assign or force of a value that is not a number");
        // Approved scalar paths retain one physical origin and use the
        // strength force bridge on both public names (specify contract §5).
        const auto physical = sir::physicalSlot(design_, p.slot);
        const bool pathOutput = std::ranges::any_of(
            modulePaths_, [&](const auto& path) { return path.row.destination.slot == physical; });
        if (mergedSlots_.contains(physical) && !pathOutput && !forceNoted(physical))
            unsupported(sl, "assign or force of a net connected through a port");
        Operand o = Operand::slot(p.slot);
        std::uint32_t w = slot.type.width;
        sir::Type type = slot.type;
        if ((p.kind == Place::Kind::Element || p.kind == Place::Kind::Bits) && !p.indices.empty()) {
            if (!p.elem) unsupported(sl, "an element selected at run time here");
            o.firstElem = *p.elem;
            o.numElems = 1;
        }
        if (p.kind == Place::Kind::Bits) {
            if (p.pos || p.lsb < 0 || p.lsb + p.width > w)
                unsupported(sl, "a part selected at run time or outside the net here");
            o.lsb = static_cast<std::uint32_t>(p.lsb);
            o.width = p.width;
            w = p.width;
            type = sir::isFourState(slot.type) ? sir::u4(w) : sir::u2(w);
        } else if (!slot.dims.empty() && o.numElems != 1) {
            unsupported(sl, "assign or force of a whole unpacked array");
        }
        slot.flags |= sir::kForceTarget;
        out.push_back({o, type});
    };
    add(place, add);
    return out;
}

Lowerer::Place Lowerer::overridePlace(const ast::Expression& lhs, slang::SourceLocation sl) {
    if (const auto* symbol = namedSymbol(lhs);
        symbol != nullptr && isAggregate(*lhs.type) && isNettypeNet(*symbol)) {
        // A net of a user-defined nettype as a whole: each value in it.
        const auto& net = nettypeNet(symbol->as<ast::NetSymbol>(), sl);
        if (net.nodes != 1) unsupported(sl, "force of an array of nets");
        Place whole;
        whole.kind = Place::Kind::Concat;
        storagePlaces(nettypeStorage(net, net.first, net.firstNode, sl), *lhs.type, whole.base, sl);
        return whole;
    }
    return placeOf(lhs, sl);
}

void Lowerer::lowerOverride(const ast::ProceduralAssignStatement& s) {
    // assign and force (10.6.1, 10.6.2): an override process computes the
    // right side and writes the targets it holds, now and whenever what it
    // reads changes (SIR_SPEC.md 5.6, 7.1).
    const slang::SourceLocation sl = s.sourceRange.start();
    if (s.assignment.kind != ast::ExpressionKind::Assignment)
        unsupported(sl, "this procedural continuous assignment");
    withHeldTargets(s.assignment.as<ast::AssignmentExpression>().left(), sl,
                    [&](const std::vector<HeldTarget>& targets) { lowerOverride(s, targets); });
}

void Lowerer::lowerOverride(const ast::ProceduralAssignStatement& s,
                            const std::vector<HeldTarget>& targets) {
    const slang::SourceLocation sl = s.sourceRange.start();
    const auto& a = s.assignment.as<ast::AssignmentExpression>();
    const std::string level = s.isForce ? "force" : "assign";
    const sir::InstanceId inst = b_.isSub ? design_.subroutine(b_.sub).instance : proc().instance;
    sir::Process p;
    p.name = processName(design_.instance(inst).scopeName, "$" + level);
    p.kind = sir::ProcessKind::Override;
    p.instance = inst;
    p.loc = loc(sl);
    p.blocks.resize(1);
    const auto id = static_cast<sir::ProcessId>(design_.processes.size());
    design_.processes.push_back(std::move(p));
    if (foreignEnabled_) overrides_[&s].push_back(id);
    Body saved = std::move(b_);
    b_ = Body{};
    b_.proc = id;
    b_.scale = saved.scale;
    b_.scope = saved.scope;
    const auto store = [&](const Operand& range, const Val& value) {
        emitVoid(Op::StoreOverride, {Operand::str(level), range, value.op}, sl);
        noteWrite({range.asSlot(), range.firstElem, range.numElems, range.lsb, range.width});
    };
    try {
        if (isAggregate(*a.left().type)) {
            const auto& net = nettypeNet(namedSymbol(a.left())->as<ast::NetSymbol>(), sl);
            Stores stores;
            assignAggregate(nettypeStorage(net, net.first, net.firstNode, sl), *a.left().type,
                            a.right(), stores, sl);
            for (const auto& [place, value] : stores) {
                Operand range = Operand::slot(place.slot);
                if (place.elem) {
                    range.firstElem = *place.elem;
                    range.numElems = 1;
                }
                store(range, coerce(value, place.type, sl));
            }
        } else if (targets.size() == 1 && !sir::isIntegral(targets.front().type)) {
            store(targets.front().range, coerce(lowerExpr(a.right()), targets.front().type, sl));
        } else {
            std::uint32_t total = 0;
            bool four = false;
            for (const HeldTarget& h : targets) {
                total += h.type.width;
                four = four || sir::isFourState(h.type);
            }
            const Val all =
                coerce(lowerExpr(a.right()), four ? sir::u4(total) : sir::u2(total), sl);
            std::uint32_t lsb = total;
            for (const HeldTarget& h : targets) {
                lsb -= h.type.width;
                Val part = all;
                if (targets.size() > 1)
                    part = emit(Op::Partsel, four ? sir::u4(h.type.width) : sir::u2(h.type.width),
                                {all.op, constant(sir::u2(32), lsb).op}, sl);
                store(h.range, coerce(part, h.type, sl));
            }
        }
        terminate(Op::Ret, {}, sl);
        triggerOnReads(sl);
    } catch (const Unsupported&) {
        b_ = std::move(saved);
        throw;
    }
    b_ = std::move(saved);
    std::vector<Operand> ops{Operand::str(level), Operand::process(id)};
    for (const HeldTarget& h : targets)
        ops.push_back(h.range);
    emitVoid(Op::OverrideStart, std::move(ops), sl);
}

void Lowerer::reportViolations(const std::vector<Val>& matches, ast::UniquePriorityCheck check,
                               bool hasElse, bool isCase, slang::SourceLocation sl) {
    std::string construct = check == ast::UniquePriorityCheck::Unique    ? "unique"
                            : check == ast::UniquePriorityCheck::Unique0 ? "unique0"
                                                                         : "priority";
    construct += isCase ? " case" : " if";
    // Its site for the assertion control tasks (20.11).
    const Val site = assertionSite(check == ast::UniquePriorityCheck::Unique    ? 32
                                   : check == ast::UniquePriorityCheck::Unique0 ? 64
                                                                                : 128,
                                   0, nullptr);
    Val any = matches.empty() ? constant(sir::u2(1), 0) : matches[0];
    Val multi = constant(sir::u2(1), 0);
    for (std::size_t i = 1; i < matches.size(); ++i) {
        const Val both = emit(Op::And, sir::u2(1), {any.op, matches[i].op}, sl);
        multi = emit(Op::Or, sir::u2(1), {multi.op, both.op}, sl);
        any = emit(Op::Or, sir::u2(1), {any.op, matches[i].op}, sl);
    }
    const auto report = [&](const Val& cond, bool when, const char* content) {
        const sir::BlockId rep = newBlock();
        const sir::BlockId next = newBlock();
        terminate(Op::BrIf,
                  {cond.op, Operand::block(when ? rep : next), Operand::block(when ? next : rep)},
                  sl);
        setBlock(rep);
        emitVoid(Op::ReportDefer,
                 {Operand::str(construct), Operand::str(content), scopeOperand(), site.op}, sl);
        jump(next, sl);
        setBlock(next);
    };
    // unique and unique0: more than one; unique and priority: none, unless
    // there is an else or default (12.4.2, 12.5.3).
    if (check != ast::UniquePriorityCheck::Priority && matches.size() >= 2)
        report(multi, true,
               isCase ? "more than one item matches" : "more than one condition is true");
    if (check != ast::UniquePriorityCheck::Unique0 && !hasElse)
        report(any, false, isCase ? "no item matches" : "no condition is true");
}

void Lowerer::lowerUniqueIf(const ast::ConditionalStatement& s) {
    const slang::SourceLocation sl = s.sourceRange.start();
    // The if-else-if chain. unique and unique0: every condition in order,
    // then the checks, then the first true one; priority: the conditions in
    // order up to the first true one, and the check when none is
    // (SCHEDULER_SPEC.md 15.1, 12.4.2).
    const bool priority = s.check == ast::UniquePriorityCheck::Priority;
    std::vector<const ast::Statement*> bodies;
    std::vector<PatternNames> names;
    std::vector<Val> trues;
    std::vector<sir::BlockId> blocks;
    const ast::Statement* elseStmt = nullptr;
    std::vector<const ast::ConditionalStatement*> decisions;
    const ast::ConditionalStatement* cur = &s;
    const auto outerCheck = b_.checkOnly;
    for (;;) {
        const auto clauses = clausesOf(cur->conditions);
        if (expressionCoverage_ && !priority && !trues.empty())
            b_.checkOnly = b_.checkOnly
                               ? emit(Op::Or, sir::u2(1), {b_.checkOnly->op, trues.back().op}, sl)
                               : trues.back();
        const auto at = cur->sourceRange.start();
        const Val c = clauses.empty() ? lowerCondition(*cur->conditions[0].expr, "if", at)
                                      : lowerPredicate(clauses, "if", at);
        // Only a known 1 is true; x counts as false here too.
        trues.push_back(emit(Op::Ceq, sir::u2(1), {c.op, constant(c.type, 1).op}, sl));
        bodies.push_back(&cur->ifTrue);
        names.push_back(namesOf(clauses));
        if (branchCoverage_ || lineCoverage_) decisions.push_back(cur);
        if (priority) {
            blocks.push_back(newBlock());
            const sir::BlockId next = newBlock();
            terminate(Op::BrIf,
                      {trues.back().op, Operand::block(blocks.back()), Operand::block(next)}, sl);
            setBlock(next);
            if (branchCoverage_) hitStatement(*cur, 1);
        }
        if (cur->ifFalse != nullptr && cur->ifFalse->kind == ast::StatementKind::Conditional) {
            cur = &cur->ifFalse->as<ast::ConditionalStatement>();
            if (priority && lineCoverage_) hitStatement(*cur);
            continue;
        }
        elseStmt = cur->ifFalse;
        break;
    }
    b_.checkOnly = outerCheck;
    // Under priority, this block is reached only when no condition is true.
    reportViolations(priority ? std::vector<Val>{} : trues, s.check, elseStmt != nullptr, false,
                     sl);
    std::vector<sir::BlockId> ends;
    for (std::size_t i = 0; !priority && i < bodies.size(); ++i) {
        blocks.push_back(newBlock());
        const sir::BlockId next = newBlock();
        terminate(Op::BrIf, {trues[i].op, Operand::block(blocks[i]), Operand::block(next)}, sl);
        setBlock(next);
        if (branchCoverage_) hitStatement(*decisions[i], 1);
        if (lineCoverage_ && i + 1 < decisions.size()) hitStatement(*decisions[i + 1]);
    }
    if (elseStmt != nullptr) lowerStatement(*elseStmt);
    if (!b_.dead) ends.push_back(b_.block);
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        setBlock(blocks[i]);
        if (branchCoverage_) hitStatement(*decisions[i], 0);
        lowerMatched(names[i], *bodies[i]);
        if (!b_.dead) ends.push_back(b_.block);
    }
    if (ends.empty()) {
        b_.dead = true;
        return;
    }
    const sir::BlockId join = newBlock();
    for (const sir::BlockId e : ends)
        emitInto(e, Op::Br, {Operand::block(join)}, sl);
    setBlock(join);
}

void Lowerer::lowerIf(const ast::ConditionalStatement& s) {
    const slang::SourceLocation sl = s.sourceRange.start();
    if (s.check != ast::UniquePriorityCheck::None) {
        lowerUniqueIf(s);
        return;
    }
    const auto clauses = clausesOf(s.conditions);
    const Val c = clauses.empty() ? lowerCondition(*s.conditions[0].expr, "if", sl)
                                  : lowerPredicate(clauses, "if", sl);
    const sir::BlockId tb = newBlock();
    const sir::BlockId fb = newBlock();
    terminate(Op::BrIf, {c.op, Operand::block(tb), Operand::block(fb)}, sl);
    setBlock(tb);
    if (branchCoverage_) hitStatement(s, 0);
    lowerMatched(namesOf(clauses), s.ifTrue);
    const bool thenLive = !b_.dead;
    const sir::BlockId thenEnd = b_.block;
    setBlock(fb);
    if (branchCoverage_) hitStatement(s, 1);
    if (s.ifFalse != nullptr) lowerStatement(*s.ifFalse);
    const bool elseLive = !b_.dead;
    const sir::BlockId elseEnd = b_.block;
    if (!thenLive && !elseLive) {
        b_.dead = true;
        return;
    }
    const sir::BlockId join = newBlock();
    if (thenLive) emitInto(thenEnd, Op::Br, {Operand::block(join)}, sl);
    if (elseLive) emitInto(elseEnd, Op::Br, {Operand::block(join)}, sl);
    setBlock(join);
}

void Lowerer::lowerImmediateAssertion(const ast::ImmediateAssertionStatement& s) {
    const slang::SourceLocation sl = s.sourceRange.start();
    // Its site for the assertion control tasks (20.11), read when it runs:
    // a site that is off evaluates nothing, and each action runs only when
    // its control allows it (ASSERTION_COVERAGE_SPEC, "Assertion control").
    const std::uint32_t type = !s.isDeferred ? 2 : s.isFinal ? 8 : 4;
    const std::uint32_t directive = s.assertionKind == ast::AssertionKind::Assume   ? 4
                                    : s.assertionKind == ast::AssertionKind::Assert ? 1
                                                                                    : 2;
    const auto index = static_cast<std::uint32_t>(design_.assertionSites.size());
    const Val site = assertionSite(type, directive, std::exchange(assertionLabel_, nullptr));
    const Val state = emit(Op::Syscall, sir::u2(4), {Operand::str("$assert.site"), site.op}, sl);
    const auto allowed = [&](std::uint64_t flag) {
        const Val bit = emit(Op::And, sir::u2(4), {state.op, constant(sir::u2(4), flag).op}, sl);
        return emit(Op::Ne, sir::u2(1), {bit.op, constant(sir::u2(4), 0).op}, sl);
    };
    const Val on = allowed(sir::kSiteOn);
    const Val passOn = allowed(sir::kSitePass);
    const Val failOn = allowed(sir::kSiteFail);
    const sir::BlockId check = newBlock();
    const sir::BlockId pass = newBlock();
    const sir::BlockId fail = newBlock();
    const sir::BlockId join = newBlock();
    terminate(Op::BrIf, {on.op, Operand::block(check), Operand::block(join)}, sl);
    setBlock(check);
    // The expression is a condition as in if: x, z and 0 fail (16.3).
    const Val c = lowerCondition(s.cond);
    if (assertionCoverage_) coverAssertion(s, index);
    if (foreignEnabled_ || assertionCoverage_) {
        // What VPI is told of it (39.4), and what its coverage counts.
        std::vector<Operand> result{Operand::str("$assert.result"), site.op,
                                    Operand::str(!s.isDeferred ? "simple"
                                                 : s.isFinal   ? "final"
                                                               : "#0")};
        if (s.isDeferred && b_.reportIdentity) result.push_back(Operand::scope(*b_.reportIdentity));
        result.push_back(coerce(c, sir::u2(1), sl).op);
        emitVoid(Op::Syscall, std::move(result), sl);
        loweredAssertions_[&s].push_back({index, {}});
    }
    terminate(Op::BrIf, {c.op, Operand::block(pass), Operand::block(fail)}, sl);
    // An empty action does nothing; a missing else of assert and assume
    // calls $error. A cover has no failure.
    const bool defaultError =
        s.ifFalse == nullptr && (s.assertionKind == ast::AssertionKind::Assert ||
                                 s.assertionKind == ast::AssertionKind::Assume);
    const auto acts = [&](const ast::Statement* a) {
        return a != nullptr && (!s.isDeferred || a->kind != ast::StatementKind::Empty);
    };
    // Runs an action when its control allows it.
    const auto guarded = [&](const Val& control, const auto& run) {
        const sir::BlockId go = newBlock();
        terminate(Op::BrIf, {control.op, Operand::block(go), Operand::block(join)}, sl);
        setBlock(go);
        run();
    };
    // What the action blocks read and call is no part of an always_comb's
    // sensitivity (SCHEDULER_SPEC.md 6.3).
    ++b_.actions;
    setBlock(pass);
    if (acts(s.ifTrue))
        guarded(passOn, [&] {
            // The action of a deferred one goes on the process's queue of
            // pending reports, with the values it passes (16.4,
            // SCHEDULER_SPEC.md 15.2, SIR_SPEC.md 5.7).
            if (s.isDeferred)
                deferAction(s.ifTrue, s.isFinal, sl, site.op);
            else
                lowerStatement(*s.ifTrue);
        });
    jump(join, sl);
    setBlock(fail);
    if (acts(s.ifFalse) || defaultError)
        guarded(failOn, [&] {
            if (s.isDeferred)
                deferAction(s.ifFalse, s.isFinal, sl, site.op);
            else if (s.ifFalse != nullptr)
                lowerStatement(*s.ifFalse);
            else
                emitVoid(Op::Syscall, defaultFailure(), sl, sir::ErrorOrigin::DefaultAssertion);
        });
    --b_.actions;
    jump(join, sl);
    setBlock(join);
}

void Lowerer::associateOutermostScope(const ast::Statement& s) {
    // Leading timing controls do not introduce another lexical scope.
    // In particular, the block of always @(...) is the procedure's root.
    const ast::Statement* outer = &s;
    while (outer->kind == ast::StatementKind::Timed)
        outer = &outer->as<ast::TimedStatement>().stmt;
    if (outer->kind != ast::StatementKind::Block) return;
    const auto& block = outer->as<ast::BlockStatement>();
    if (block.blockKind != ast::StatementBlockKind::Sequential || block.blockSymbol == nullptr ||
        assertionLabels_.contains(block.blockSymbol) ||
        !disableTargets_.contains(block.blockSymbol))
        return;
    b_.outermostBlock = block.blockSymbol;
    proc().outermostScope = scopeOf(*block.blockSymbol);
}

std::vector<sir::Operand> Lowerer::defaultFailure() const {
    return {sir::Operand::str("$error"), scopeOperand(), sir::Operand::str("Assertion failed")};
}

sir::Operand Lowerer::scopeOperand() const {
    const auto kind = design_.instances[instance_.index()].kind;
    if (kind == sir::InstanceKind::Package || kind == sir::InstanceKind::Unit)
        return sir::Operand::str(b_.scope);
    return sir::Operand::name(b_.scope);
}

void Lowerer::lowerCallStatement(const ast::CallExpression& call, bool voidCast,
                                 slang::SourceLocation sl) {
    if (discardArrayMethod(call, sl) || lowerContainerMethod(call, sl)) return;
    if (!call.isSystemCall())
        lowerCall(call);
    else if (!voidCast || call.type->isVoid())
        lowerSystemTask(call);
    else if (!lowerStringCall(call, sl))
        (void)lowerExpr(call);
}

bool Lowerer::passedByValue(const ast::CallExpression& call, std::size_t argument) {
    if (call.isSystemCall())
        return !std::get<ast::CallExpression::SystemCallInfo>(call.subroutine)
                    .subroutine->isArgByRef(argument);
    const auto formals = std::get<0>(call.subroutine)->getArguments();
    return argument < formals.size() && formals[argument]->direction == ast::ArgumentDirection::In;
}

void Lowerer::deferAction(const ast::Statement* action, bool final, slang::SourceLocation sl,
                          const sir::Operand& site) {
    // The action is one subroutine call (16.4): a function S runs it later
    // with the values passed by value, evaluated now. Outputs, inouts and
    // refs are written and read when S runs.
    const ast::CallExpression* call = nullptr;
    if (action != nullptr) {
        if (action->kind == ast::StatementKind::ExpressionStatement &&
            action->as<ast::ExpressionStatement>().expr.kind == ast::ExpressionKind::Call)
            call = &action->as<ast::ExpressionStatement>().expr.as<ast::CallExpression>();
        if (call == nullptr) unsupported(sl, "this action of a deferred assertion");
        if (!call->isSystemCall())
            if (const auto& sub = *std::get<0>(call->subroutine);
                isBroadcast(sub) || design_.subroutine(subroutineOf(definitionOf(sub), sl)).mayWait)
                unsupported(sl, "deferred assertion whose action is a task that may wait");
    }
    std::vector<const ast::Expression*> passed;
    std::vector<Val> values;
    if (call != nullptr) {
        const auto args = call->arguments();
        for (std::size_t i = 0; i < args.size(); ++i) {
            const ast::Expression* a = args[i];
            if (!passedByValue(*call, i) || a->kind == ast::ExpressionKind::StringLiteral ||
                runtimeConstantValue(*a)) {
                if (readsAutomatic(*a))
                    unsupported(sl, "deferred assertion action with an automatic variable as its "
                                    "output, inout or ref argument");
                continue;
            }
            passed.push_back(a);
            values.push_back(lowerExpr(*a));
        }
    }
    const std::string owner = b_.isSub ? design_.subroutine(b_.sub).name : proc().name;
    sir::Subroutine fn;
    fn.name = owner + ".$deferred" + std::to_string(b_.deferred++);
    fn.kind = sir::SubroutineKind::Function;
    fn.automatic = true;
    fn.instance = b_.isSub ? design_.subroutine(b_.sub).instance : proc().instance;
    fn.returnType = sir::voidType();
    fn.loc = loc(sl);
    fn.blocks.resize(1);
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto fv = static_cast<sir::FrameVarId>(i);
        fn.frame.push_back({"", values[i].type, sir::kNone, {}, {}});
        fn.params.push_back(
            {"$" + std::to_string(i), sir::Direction::Input, values[i].type, sir::kNone, fv});
    }
    const auto id = static_cast<sir::SubroutineId>(design_.subroutines.size());
    design_.subroutines.push_back(std::move(fn));
    callees_.add(b_, id);
    actions_[id] = sl;
    Body saved = std::move(b_);
    b_ = Body{};
    b_.isSub = true;
    b_.sub = id;
    b_.scale = saved.scale;
    b_.scope = saved.scope;
    try {
        for (std::size_t i = 0; i < passed.size(); ++i)
            substitutions_[passed[i]] = emit(Op::Fload, values[i].type,
                                             {Operand::frame(static_cast<sir::FrameVarId>(i))}, sl);
        if (action != nullptr) placeStatement(action);
        if (lineCoverage_ && action != nullptr) hitStatement(*action);
        if (call == nullptr)
            emitVoid(Op::Syscall, defaultFailure(), sl, sir::ErrorOrigin::DefaultAssertion);
        else
            lowerCallStatement(*call, false, sl);
        terminate(Op::Ret, {}, sl);
        finishLexical();
    } catch (const Unsupported&) {
        substitutions_.clear();
        b_ = std::move(saved);
        throw;
    }
    substitutions_.clear();
    b_ = std::move(saved);
    std::vector<Operand> ops{Operand::str(final ? "final" : "#0"), site};
    if (b_.reportIdentity) ops.push_back(Operand::scope(*b_.reportIdentity));
    ops.push_back(Operand::subroutine(id));
    for (const Val& v : values)
        ops.push_back(v.op);
    emitVoid(b_.reportIdentity ? Op::ReportCallNamed : Op::ReportCall, std::move(ops), sl);
}

/// A number from 0 to total - 1 (SYSTEM_TASKS.md 13): the upper part of the
/// product of the total and a random number of as many 32-bit words, of which
/// the least significant one is drawn first.
Val Lowerer::drawBelow(const Val& total, slang::SourceLocation sl) {
    const Type u32 = sir::u2(32);
    const auto width = total.type.width;
    if (width == 32)
        return emit(Op::Syscall, u32,
                    {Operand::str("$urandom_range"),
                     emit(Op::Sub, u32, {total.op, constant(u32, 1).op}, sl).op,
                     constant(u32, 0).op},
                    sl);
    const auto bits = (width + 31) / 32 * 32;
    std::vector<Operand> words;
    for (std::uint32_t at = 0; at < bits; at += 32)
        words.push_back(emit(Op::Syscall, u32, {Operand::str("$urandom")}, sl).op);
    std::ranges::reverse(words);
    const Type wide = sir::u2(width + bits);
    const Val number = coerce(emit(Op::Concat, sir::u2(bits), std::move(words), sl), wide, sl);
    const Val product = emit(Op::Mul, wide, {number.op, coerce(total, wide, sl).op}, sl);
    return emit(Op::Partsel, total.type, {product.op, constant(u32, bits).op}, sl);
}

void Lowerer::lowerRandCase(const ast::RandCaseStatement& s) {
    // The weights in the order of the branches, each of its own width, added
    // as unsigned values at the width of the widest. A sum of 0 takes no
    // branch and draws nothing; otherwise r = $urandom_range(sum - 1), or for a
    // wider sum the same with as many words, and the first branch whose weight
    // with those before it exceeds r is taken (18.16, SYSTEM_TASKS.md 13.3).
    const slang::SourceLocation sl = s.sourceRange.start();
    std::uint32_t width = 1;
    for (const auto& item : s.items)
        width = std::max(width, static_cast<std::uint32_t>(item.expr->type->getBitWidth()));
    const Type wt = sir::u2(width);
    const Type u32 = sir::u2(32);
    const Type drawn = width > 32 ? wt : u32;
    std::vector<Val> limits;  // each branch's weight with those before it
    Val sum = constant(wt, 0);
    for (const auto& item : s.items) {
        const Val v = lowerExpr(*item.expr);
        if (!sir::isIntegral(v.type)) unsupported(sl, "randcase with a weight of this type");
        const Val w = coerce(coerce(v, sir::u2(v.type.width), sl), wt, sl);
        sum = emit(Op::Add, wt, {sum.op, w.op}, sl);
        limits.push_back(coerce(sum, drawn, sl));
    }
    const Val total = coerce(sum, drawn, sl);
    std::vector<sir::BlockId> bodies;
    bodies.reserve(s.items.size());
    for (std::size_t i = 0; i < s.items.size(); ++i)
        bodies.push_back(newBlock());
    const sir::BlockId none = newBlock();
    const sir::BlockId draw = newBlock();
    terminate(Op::BrIf,
              {emit(Op::Eq, sir::u2(1), {total.op, constant(drawn, 0).op}, sl).op,
               Operand::block(none), Operand::block(draw)},
              sl);
    setBlock(draw);
    const Val r = drawBelow(total, sl);
    for (std::size_t i = 0; i < s.items.size(); ++i) {
        const sir::BlockId next = newBlock();
        terminate(Op::BrIf,
                  {emit(Op::Lt, sir::u2(1), {r.op, limits[i].op}, sl).op, Operand::block(bodies[i]),
                   Operand::block(next)},
                  sl);
        setBlock(next);
    }
    terminate(Op::Br, {Operand::block(none)}, sl);
    std::vector<sir::BlockId> ends;
    setBlock(none);
    ends.push_back(b_.block);
    for (std::size_t i = 0; i < s.items.size(); ++i) {
        setBlock(bodies[i]);
        lowerStatement(*s.items[i].stmt);
        if (!b_.dead) ends.push_back(b_.block);
    }
    const sir::BlockId join = newBlock();
    for (const sir::BlockId e : ends)
        emitInto(e, Op::Br, {Operand::block(join)}, sl);
    setBlock(join);
}

void Lowerer::lowerCase(const ast::CaseStatement& s) {
    std::vector<CaseArm> arms;
    arms.reserve(s.items.size());
    for (std::size_t g = 0; g < s.items.size(); ++g)
        arms.push_back({s.items[g].expressions, [this, &s, g] {
                            if (branchCoverage_) hitStatement(s, g);
                            lowerStatement(*s.items[g].stmt);
                        }});
    const auto otherwise = [&] {
        if (branchCoverage_) hitStatement(s, s.items.size());
        if (s.defaultCase != nullptr) lowerStatement(*s.defaultCase);
    };
    lowerCaseArms(s.expr, s.condition, s.check, arms, otherwise, s.defaultCase != nullptr,
                  s.sourceRange.start());
}

void Lowerer::lowerCaseArms(const ast::Expression& expr, ast::CaseStatementCondition condition,
                            ast::UniquePriorityCheck check, const std::vector<CaseArm>& arms,
                            const std::function<void()>& otherwise, bool hasDefault,
                            slang::SourceLocation sl) {
    // The expression is evaluated once, before the items; the items in
    // order until one matches (12.5). All take the width of the widest, and
    // are unsigned unless all are signed (VALUE_SEMANTICS.md 4.2). An item
    // of case inside matches as the set of an inside operator does, and
    // only when that gives 1 (12.5.4). slang has given the expression and
    // the items their common type; a real, shortreal, string or event one
    // is compared with == in that type, not bit by bit (VALUE_SEMANTICS.md
    // 4.2).
    const auto choose = [&](const auto& test) {
        std::vector<ChoiceArm> choice;
        choice.reserve(arms.size());
        for (const auto& arm : arms) {
            ChoiceArm& item = choice.emplace_back();
            item.body = arm.body;
            for (const ast::Expression* e : arm.expressions)
                item.tests.emplace_back(e->sourceRange.start(), [&test, e] { return test(*e); });
        }
        lowerChoice(check, choice, otherwise, hasDefault, sl);
    };
    if (expr.kind == ast::ExpressionKind::TypeReference)
        // 6.23: the types are known, so each item matches always or never.
        return choose([&](const ast::Expression& e) {
            return constant(sir::u2(1), matchingTypes(expr, e).value_or(false) ? 1 : 0);
        });
    const bool inside = condition == ast::CaseStatementCondition::Inside;
    const ast::Type& common = expr.type->getCanonicalType();
    const bool byValue = !inside && (common.isFloating() || common.isString() || common.isEvent());
    std::uint32_t width = expr.type->getBitWidth();
    bool allSigned = expr.type->isSigned();
    bool four = expr.type->isFourState();
    for (const auto& g : arms) {
        for (const ast::Expression* e : g.expressions) {
            if (inside) break;
            width = std::max(width, e->type->getBitWidth());
            allSigned = allSigned && e->type->isSigned();
            four = four || e->type->isFourState();
        }
    }
    if (!inside && !byValue && width == 0) unsupported(sl, "a value of no bits");
    const Type ct = four ? (allSigned ? sir::s4(width) : sir::u4(width))
                         : (allSigned ? sir::s2(width) : sir::u2(width));
    const Val selector =
        condition == ast::CaseStatementCondition::Normal ? soughtExpr(expr) : lowerExpr(expr);
    markCondition(selector, "case", sl);
    const Val x = inside || byValue ? selector : coerce(selector, ct, sl);
    const auto match = [&](const ast::Expression& e) {
        const slang::SourceLocation isl = e.sourceRange.start();
        if (inside) {
            const ast::Expression* const item[] = {&e};
            return coerce(lowerInside(x, item, isl), sir::u2(1), isl);
        }
        if (byValue) return compareValues(Op::Eq, x, lowerExpr(e), isl);
        return matchBits(x, coerce(soughtExpr(e), ct, isl), condition, isl);
    };
    choose(match);
}

void Lowerer::lowerChoice(ast::UniquePriorityCheck check, const std::vector<ChoiceArm>& arms,
                          const std::function<void()>& otherwise, bool hasDefault,
                          slang::SourceLocation sl) {
    std::vector<sir::BlockId> bodies;
    bodies.reserve(arms.size());
    for (std::size_t g = 0; g < arms.size(); ++g)
        bodies.push_back(newBlock());
    if (check == ast::UniquePriorityCheck::None || check == ast::UniquePriorityCheck::Priority) {
        // The items in order until one matches (12.5). A priority case acts
        // on the first match only (12.5.3), and checks when none does.
        for (std::size_t g = 0; g < arms.size(); ++g) {
            for (const auto& [at, test] : arms[g].tests) {
                const Val m = test();
                const sir::BlockId next = newBlock();
                terminate(Op::BrIf, {m.op, Operand::block(bodies[g]), Operand::block(next)}, at);
                setBlock(next);
            }
        }
        if (check == ast::UniquePriorityCheck::Priority)
            reportViolations({}, check, hasDefault, true, sl);
    } else {
        // unique, unique0: every item and expression in order,
        // then the violation checks, then the first matching item
        // (SCHEDULER_SPEC.md 15.1).
        std::vector<Val> matches;
        const auto outerCheck = b_.checkOnly;
        for (const auto& g : arms) {
            std::optional<Val> any;
            for (const auto& [at, test] : g.tests) {
                const Val m = test();
                if (expressionCoverage_)
                    b_.checkOnly =
                        b_.checkOnly ? emit(Op::Or, sir::u2(1), {b_.checkOnly->op, m.op}, sl) : m;
                any = any ? emit(Op::Or, sir::u2(1), {any->op, m.op}, sl) : m;
            }
            matches.push_back(any ? *any : constant(sir::u2(1), 0));
        }
        b_.checkOnly = outerCheck;
        reportViolations(matches, check, hasDefault, true, sl);
        for (std::size_t g = 0; g < arms.size(); ++g) {
            const sir::BlockId next = newBlock();
            terminate(Op::BrIf, {matches[g].op, Operand::block(bodies[g]), Operand::block(next)},
                      sl);
            setBlock(next);
        }
    }
    std::vector<sir::BlockId> ends;
    otherwise();
    if (!b_.dead) ends.push_back(b_.block);
    for (std::size_t g = 0; g < arms.size(); ++g) {
        setBlock(bodies[g]);
        arms[g].body();
        if (!b_.dead) ends.push_back(b_.block);
    }
    if (ends.empty()) {
        b_.dead = true;
        return;
    }
    const sir::BlockId join = newBlock();
    for (const sir::BlockId e : ends)
        emitInto(e, Op::Br, {Operand::block(join)}, sl);
    setBlock(join);
}

namespace {
/// Whether the statement names an automatic variable that it does not declare.
bool namesOuterAutomatic(const ast::Statement& s) {
    std::set<const ast::Symbol*> own;
    std::set<const ast::Symbol*> named;
    auto visitor = ast::makeVisitor(
        [&](auto& v, const ast::VariableDeclStatement& declared) {
            own.insert(&declared.symbol);
            v.visitDefault(declared);
        },
        [&](auto& v, const ast::ForLoopStatement& loop) {
            own.insert(loop.loopVars.begin(), loop.loopVars.end());
            v.visitDefault(loop);
        },
        [&](auto& v, const ast::ForeachLoopStatement& loop) {
            for (const auto& dim : loop.loopDims)
                if (dim.loopVar != nullptr) own.insert(dim.loopVar);
            v.visitDefault(loop);
        },
        [&](auto&, const ast::NamedValueExpression& e) {
            const auto* variable = e.symbol.as_if<ast::VariableSymbol>();
            if (variable != nullptr && variable->lifetime == ast::VariableLifetime::Automatic)
                named.insert(variable);
        });
    s.visit(visitor);
    return !std::ranges::includes(own, named);
}
}  // namespace

Operand Lowerer::anotherEvent(sir::BlockId wait, const Operand& variable,
                              slang::SourceLocation sl) {
    const Type event{sir::TypeKind::Event, 0};
    const auto held = newFrameVar(event);
    const auto block = std::exchange(b_.block, wait);
    const bool dead = std::exchange(b_.dead, false);
    const Val now = emit(Op::Load, event, {variable}, sl);
    emitVoid(Op::Fstore, {Operand::frame(held), now.op}, sl);
    b_.block = block;
    b_.dead = dead;
    auto item = Operand::subroutine(
        waiterWith(sir::SubroutineKind::Watch, sir::u2(1), "event", sl, false, [&] {
            const Val then = emit(Op::Fload, event, {Operand::frame(held)}, sl);
            return emit(Op::Ne, sir::u2(1), {emit(Op::Load, event, {variable}, sl).op, then.op},
                        sl);
        }));
    item.edge = sir::Edge::Any;
    return item;
}

void Lowerer::lowerImplicitWait(const ast::TimedStatement& s) {
    // What the statement reads is known once it is lowered, so the wait is
    // written then, into the block before it (9.4.2.2).
    const auto sl = s.timing.sourceRange.start();
    if (namesOuterAutomatic(s.stmt))
        unsupported(sl, "@* of a statement with an automatic variable declared outside it");
    const auto wait = b_.block;
    const auto reads = b_.reads.size();
    const auto virtuals = b_.virtualReads.size();
    const auto body = newBlock();
    setBlock(body);
    ++b_.implicitWaits;
    lowerStatement(s.stmt);
    --b_.implicitWaits;
    for (std::size_t i = virtuals; i < b_.virtualReads.size(); ++i)
        virtualSensitivityError(b_.virtualReads[i], "@*", sl);
    std::vector<Operand> ops;
    std::set<sir::SlotId> known;
    std::set<sir::SlotId> triggered;
    for (std::size_t i = reads; i < b_.reads.size(); ++i) {
        const auto slot = b_.reads[i].slot;
        if (design_.slot(slot).type.kind == sir::TypeKind::Event) {
            // An operand that is an event waits for its trigger, which only
            // `triggered` depends on; an assignment to the variable counts
            // for every read (15.5.3, 15.5.5).
            const bool array = !design_.slot(slot).dims.empty();
            const auto count = sir::elementCount(design_.slot(slot));
            const bool assignments = known.insert(slot).second;
            const bool triggers = b_.reads[i].triggered && triggered.insert(slot).second;
            for (std::uint64_t k = 0; k < count; ++k) {
                Operand element = Operand::slot(slot);
                element.firstElem = static_cast<std::uint32_t>(k);
                element.numElems = array ? 1 : 0;
                element.edge = sir::Edge::Any;
                if (assignments) ops.push_back(anotherEvent(wait, element, sl));
                if (triggers) ops.push_back(element);
            }
            continue;
        }
        if (!known.insert(slot).second) continue;
        if (sir::isContainer(design_.slot(slot).type))
            unsupported(sl, "@* of a statement that waits and reads a dynamic array, a queue or "
                            "an associative array");
        ops.push_back(Operand::slot(slot));
        ops.back().edge = sir::Edge::Any;
    }
    if (ops.empty()) {
        // Nothing can wake it.
        const auto never = waiterWith(sir::SubroutineKind::Guard, sir::u4(1), "wait", sl, false,
                                      [&] { return constant(sir::u4(1), 0); });
        emitInto(wait, Op::WaitCond, {Operand::subroutine(never), Operand::block(body)}, sl);
        return;
    }
    ops.push_back(Operand::block(body));
    emitInto(wait, Op::WaitEvent, std::move(ops), sl);
}

void Lowerer::lowerTiming(const ast::TimingControl& t) {
    const slang::SourceLocation sl = t.sourceRange.start();
    const TimingReads timing(*this);
    switch (t.kind) {
        case ast::TimingControlKind::RepeatedEvent: {
            // 9.4.5: capture the full count once. Nonpositive or unknown
            // counts skip the event control, including its first wait.
            const auto& repeated = t.as<ast::RepeatedEventControl>();
            const Val count = lowerExpr(repeated.expr);
            if (!sir::isIntegral(count.type)) unsupported(sl, "repeat event count of this type");
            const sir::FrameVarId remaining = newFrameVar(count.type);
            emitVoid(Op::Fstore, {Operand::frame(remaining), count.op}, sl);
            const sir::BlockId test = newBlock();
            const sir::BlockId wait = newBlock();
            const sir::BlockId done = newBlock();
            jump(test, sl);
            setBlock(test);
            const Val left = emit(Op::Fload, count.type, {Operand::frame(remaining)}, sl);
            const Type truth = sir::isFourState(count.type) ? sir::u4(1) : sir::u2(1);
            const Val more = emit(Op::Gt, truth, {left.op, constant(count.type, 0).op}, sl);
            terminate(Op::BrIf, {more.op, Operand::block(wait), Operand::block(done)}, sl);
            setBlock(wait);
            const Val next = emit(Op::Sub, count.type, {left.op, constant(count.type, 1).op}, sl);
            emitVoid(Op::Fstore, {Operand::frame(remaining), next.op}, sl);
            lowerTiming(repeated.event);
            jump(test, sl);
            setBlock(done);
            return;
        }
        case ast::TimingControlKind::CycleDelay:
            lowerCycleDelay(t.as<ast::CycleDelayControl>(), sl);
            return;
        case ast::TimingControlKind::Delay:
        case ast::TimingControlKind::OneStepDelay: {
            const Val ticks = delayValue(t, sl);
            const sir::BlockId cont = newBlock();
            terminate(Op::WaitDelay, {ticks.op, Operand::block(cont)}, sl);
            setBlock(cont);
            return;
        }
        case ast::TimingControlKind::SignalEvent:
        case ast::TimingControlKind::EventList: {
            const auto items = eventTerms(t);
            if (items.empty()) unsupported(sl, "this event control");
            std::vector<Operand> ops;
            for (const auto* item : items) {
                const auto& se = *item;
                if (const auto* m = se.expr.as_if<ast::MemberAccessExpression>();
                    m && m->value().type->isVirtualInterface() &&
                    (m->member.kind == ast::SymbolKind::ClockingBlock ||
                     m->member.kind == ast::SymbolKind::ModportClocking)) {
                    if (items.size() != 1 || se.iffCondition != nullptr ||
                        se.edge != ast::EdgeKind::None)
                        unsupported(sl, "this event control on a clocking block through a "
                                        "virtual interface");
                    waitVirtualClocking(*m, sl);
                    return;
                }
                Operand o;
                const auto cb = clockingEvent(se.expr);
                if (cb || isNamedEvent(se.expr)) {
                    // Keep the compact single, unguarded form. Lists and
                    // iff items share the wait.event subscription generation.
                    if (cb && se.edge != ast::EdgeKind::None)
                        unsupported(sl, "edge qualifier on a clocking block event");
                    o = cb ? Operand::slot(*cb) : eventOperand(se.expr, sl);
                    if (items.size() == 1 && se.iffCondition == nullptr) {
                        const sir::BlockId cont = newBlock();
                        terminate(Op::WaitNamed, {o, Operand::block(cont)}, sl);
                        setBlock(cont);
                        return;
                    }
                } else {
                    o = signalOperand(se.expr, sl);
                }
                switch (se.edge) {
                    case ast::EdgeKind::PosEdge: o.edge = sir::Edge::Pos; break;
                    case ast::EdgeKind::NegEdge: o.edge = sir::Edge::Neg; break;
                    case ast::EdgeKind::BothEdges: o.edge = sir::Edge::Both; break;
                    case ast::EdgeKind::None: o.edge = sir::Edge::Any; break;
                }
                ops.push_back(o);
                // iff: a guard after its item, evaluated when that item's
                // event occurs and only then (9.4.2.3, SIR_SPEC.md 7.2).
                if (const ast::Expression* c = se.iffCondition; c != nullptr)
                    ops.push_back(Operand::subroutine(guardOf(*c, "iff", c->sourceRange.start())));
            }
            const sir::BlockId cont = newBlock();
            ops.push_back(Operand::block(cont));
            terminate(Op::WaitEvent, std::move(ops), sl);
            setBlock(cont);
            return;
        }
        default: unsupported(sl, "timing control");
    }
}

}  // namespace kirimasim::front
