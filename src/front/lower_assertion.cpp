// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <functional>
#include <span>

#include "lowerer.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/TimingControl.h"
#include "slang/ast/expressions/AssertionExpr.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/statements/MiscStatements.h"
#include "slang/ast/symbols/MemberSymbols.h"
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

namespace {

// Whether an assertion expression is a sequence rather than a property
// (16.9, 16.12): Booleans, concatenation, repetition, first_match and the
// sequence operators, through named sequence and property instances.
bool isSequenceShape(const ast::AssertionExpr& e) {
    switch (e.kind) {
        case ast::AssertionExprKind::Simple: {
            const auto& simple = e.as<ast::SimpleAssertionExpr>();
            if (const auto* inst = simple.expr.as_if<ast::AssertionInstanceExpression>())
                return isSequenceShape(inst->body);
            return true;
        }
        case ast::AssertionExprKind::SequenceConcat:
        case ast::AssertionExprKind::SequenceWithMatch:
        case ast::AssertionExprKind::FirstMatch: return true;
        case ast::AssertionExprKind::Binary: {
            const auto& binary = e.as<ast::BinaryAssertionExpr>();
            switch (binary.op) {
                case ast::BinaryAssertionOperator::And:
                case ast::BinaryAssertionOperator::Or:
                    return isSequenceShape(binary.left) && isSequenceShape(binary.right);
                case ast::BinaryAssertionOperator::Intersect:
                case ast::BinaryAssertionOperator::Throughout:
                case ast::BinaryAssertionOperator::Within: return true;
                default: return false;
            }
        }
        case ast::AssertionExprKind::Clocking:
            return isSequenceShape(e.as<ast::ClockingAssertionExpr>().expr);
        default: return false;
    }
}

std::string bound(std::optional<std::uint32_t> max) {
    return max ? std::to_string(*max) : std::string("$");
}

std::string range(const ast::SequenceRange& r) {
    return std::to_string(r.min) + " " + bound(r.max);
}

}  // namespace

// A concurrent assertion at module scope (16.14) becomes one property
// process: a clock, an optional disable, actions, and a program over
// predicate guards (SIR_SPEC, "A module-scope concurrent property").
bool Lowerer::lowerConcurrentModule(const ast::Statement& body) {
    const auto* stmt = &body;
    const auto* block = body.as_if<ast::BlockStatement>();
    if (block) stmt = &block->body;
    const auto* assertion = stmt->as_if<ast::ConcurrentAssertionStatement>();
    if (!assertion) return false;
    const auto sl = stmt->sourceRange.start();
    const auto kind = assertion->assertionKind;
    if (block && block->blockSymbol && !block->blockSymbol->name.empty())
        proc().name = block->blockSymbol->getHierarchicalPath();
    proc().kind = sir::ProcessKind::Initial;
    // restrict is not checked in simulation (16.14.4).
    if (kind == ast::AssertionKind::Restrict) {
        terminate(sir::Op::Ret, {}, sl);
        return true;
    }
    const bool coverSequence = kind == ast::AssertionKind::CoverSequence;
    const bool cover = kind == ast::AssertionKind::CoverProperty || coverSequence;
    if (!cover && kind != ast::AssertionKind::Assert && kind != ast::AssertionKind::Assume)
        unsupported(sl, "this concurrent assertion directive");
    const auto where = [&](const ast::AssertionExpr& e) {
        return e.syntax ? e.syntax->sourceRange().start() : sl;
    };

    // The clock and disable: written at the top of the property, inside a
    // named property, or taken from the scope's defaults (14.12, 16.15).
    const ast::AssertionExpr* expr = &assertion->propertySpec;
    const ast::TimingControl* clocking = nullptr;
    const ast::Expression* disableCondition = nullptr;
    for (;;) {
        if (const auto* clocked = expr->as_if<ast::ClockingAssertionExpr>()) {
            if (clocking) unsupported(where(*expr), "a multiply clocked property");
            clocking = &clocked->clocking;
            expr = &clocked->expr;
        } else if (const auto* guard = expr->as_if<ast::DisableIffAssertionExpr>()) {
            if (disableCondition) unsupported(where(*expr), "a second disable iff");
            disableCondition = &guard->condition;
            expr = &guard->expr;
        } else if (const auto* simple = expr->as_if<ast::SimpleAssertionExpr>();
                   simple && !simple->repetition &&
                   simple->expr.kind == ast::ExpressionKind::AssertionInstance) {
            const auto& inst = simple->expr.as<ast::AssertionInstanceExpression>();
            const auto bodyKind = inst.body.kind;
            if (bodyKind != ast::AssertionExprKind::Clocking &&
                bodyKind != ast::AssertionExprKind::DisableIff)
                break;
            if (!inst.localVars.empty()) unsupported(where(*expr), "assertion local variables");
            expr = &inst.body;
        } else {
            break;
        }
    }
    const auto* scope = evalSymbol_ ? evalSymbol_->getParentScope() : nullptr;
    if (!clocking && scope) {
        if (const auto* defaults = scope->getCompilation().getDefaultClocking(*scope))
            clocking = &defaults->as<ast::ClockingBlockSymbol>().getEvent();
    }
    if (!disableCondition && scope)
        disableCondition = scope->getCompilation().getDefaultDisable(*scope);
    if (!clocking) unsupported(sl, "a concurrent property without a clock");
    const auto* event = clocking->as_if<ast::SignalEventControl>();
    if (!event || event->iffCondition || event->edge != ast::EdgeKind::PosEdge)
        unsupported(sl, "this concurrent property clock");
    const auto clock = eventSlot(event->expr);
    if (!clock || !design_.slot(clock->slot).dims.empty() ||
        design_.slot(clock->slot).type.width != 1)
        unsupported(sl, "a concurrent property clock without a static one-bit slot");
    propertyClock_ = sir::SampleClock{sir::physicalRange(design_, *clock), sir::Edge::Pos};
    struct ClearClock {
        std::optional<sir::SampleClock>& clock;
        ~ClearClock() { clock.reset(); }
    } clearClock{propertyClock_};
    auto disable = sir::Operand::str("none");
    if (disableCondition) {
        bindSampleReads(*disableCondition, std::nullopt, nullptr, true);
        disable = sir::Operand::subroutine(guardOf(*disableCondition, "disable", sl));
    }
    // Its site for the assertion control tasks (20.11), whose label is the
    // block's name.
    const ast::Symbol* label = block && block->blockSymbol && !block->blockSymbol->name.empty()
                                   ? block->blockSymbol
                                   : nullptr;
    const bool assume = kind == ast::AssertionKind::Assume;
    const Val site = assertionSite(1, cover ? 2 : assume ? 4 : 1, label);
    std::vector<sir::Operand> operands{sir::Operand::str("$assert.property"),
                                       sir::Operand::slot(clock->slot),
                                       sir::Operand::str("posedge"),
                                       sir::Operand::str(cover    ? "cover"
                                                         : assume ? "assume"
                                                                  : "assert"),
                                       sir::Operand::str(""),
                                       disable,
                                       propertyAction(assertion->ifTrue, false, sl),
                                       propertyAction(assertion->ifFalse, !cover, sl)};

    // Each Boolean leaf is a predicate guard over Preponed samples (16.5.1).
    const auto guardOver = [&](std::span<const ast::Expression* const> reads,
                               slang::SourceLocation at, const std::function<Val()>& value) {
        SampleReads bound;
        for (const auto* e : reads)
            bindSampleReads(*e, std::nullopt, &bound, true);
        struct Restore {
            const SampleReads*& context;
            const SampleReads* saved;
            ~Restore() { context = saved; }
        } restore{sampleReads_, std::exchange(sampleReads_, &bound)};
        operands.push_back(sir::Operand::subroutine(
            waiterWith(sir::SubroutineKind::Guard, sir::u4(1), "property", at, false, value)));
        return std::to_string(operands.size() - 9);
    };
    const auto predicate = [&](const ast::Expression& e) {
        const ast::Expression* const reads[] = {&e};
        return guardOver(reads, e.sourceRange.start(), [&] { return lowerCondition(e); });
    };
    // A case item matches when the expression and one of its expressions are
    // equal with ===, in their common width as in a case statement (16.12.16,
    // 12.5).
    const auto caseMatch = [&](const ast::CaseAssertionExpr& c,
                               const ast::CaseAssertionExpr::ItemGroup& group) {
        std::uint32_t width = c.expr.type->getBitWidth();
        bool allSigned = c.expr.type->isSigned(), four = c.expr.type->isFourState();
        std::vector<const ast::Expression*> reads{&c.expr};
        for (const auto& g : c.items)
            for (const auto* e : g.expressions) {
                if (!e->type->isIntegral())
                    unsupported(e->sourceRange.start(), "a nonintegral case item");
                width = std::max(width, e->type->getBitWidth());
                allSigned = allSigned && e->type->isSigned();
                four = four || e->type->isFourState();
            }
        reads.insert(reads.end(), group.expressions.begin(), group.expressions.end());
        if (!c.expr.type->isIntegral() || width == 0)
            unsupported(c.expr.sourceRange.start(), "a nonintegral case expression");
        const sir::Type ct = four ? (allSigned ? sir::s4(width) : sir::u4(width))
                                  : (allSigned ? sir::s2(width) : sir::u2(width));
        const auto at = c.expr.sourceRange.start();
        return guardOver(reads, at, [&] {
            const Val x = coerce(lowerExpr(c.expr), ct, at);
            std::optional<Val> any;
            for (const auto* e : group.expressions) {
                const auto isl = e->sourceRange.start();
                const Val eq =
                    emit(sir::Op::Ceq, sir::u2(1), {x.op, coerce(lowerExpr(*e), ct, isl).op}, isl);
                any = any ? emit(sir::Op::Or, sir::u2(1), {any->op, eq.op}, isl) : eq;
            }
            return *any;
        });
    };
    // A nested clock must be the property's own (16.13 is outside this form).
    const auto sameClock = [&](const ast::ClockingAssertionExpr& nested) {
        const auto* inner = nested.clocking.as_if<ast::SignalEventControl>();
        if (!inner || inner->iffCondition || inner->edge != event->edge)
            unsupported(where(nested), "a multiply clocked property");
        const auto slot = eventSlot(inner->expr);
        if (!slot || slot->slot != clock->slot || slot->lsb != clock->lsb)
            unsupported(where(nested), "a multiply clocked property");
    };
    const char* strength = cover ? "strong" : "weak";  // 16.12.2

    // The program in prefix form, one word per operator (16.9, 16.12).
    // GCC 13 has no explicit object parameter: the lambda takes itself.
    const auto lower = [&](const auto& self, const ast::AssertionExpr& e,
                           bool property) -> std::string {
        checkStack(where(e));
        if (property && isSequenceShape(e))
            return std::string("(") + strength + " " + self(self, e, false) + ")";
        using K = ast::AssertionExprKind;
        using B = ast::BinaryAssertionOperator;
        using U = ast::UnaryAssertionOperator;
        switch (e.kind) {
            case K::Simple: {
                const auto& simple = e.as<ast::SimpleAssertionExpr>();
                const auto* inst = simple.expr.as_if<ast::AssertionInstanceExpression>();
                if (inst && (!inst->localVars.empty() || inst->isRecursiveProperty))
                    unsupported(where(e), inst->isRecursiveProperty ? "a recursive property"
                                                                    : "assertion local variables");
                if (!simple.repetition) {
                    if (inst) return self(self, inst->body, property);
                    return "(b " + predicate(simple.expr) + ")";
                }
                const auto& rep = *simple.repetition;
                if (rep.kind == ast::SequenceRepetition::Consecutive) {
                    const auto operand =
                        inst ? self(self, inst->body, false) : "(b " + predicate(simple.expr) + ")";
                    return "(rep " + range(rep.range) + " " + operand + ")";
                }
                if (inst) unsupported(where(e), "goto or nonconsecutive repetition of a sequence");
                return std::string(rep.kind == ast::SequenceRepetition::GoTo ? "(goto "
                                                                             : "(ncons ") +
                       range(rep.range) + " " + predicate(simple.expr) + ")";
            }
            case K::SequenceConcat: {
                const auto& concat = e.as<ast::SequenceConcatExpr>();
                std::string acc;
                for (const auto& element : concat.elements) {
                    const auto operand = self(self, *element.sequence, false);
                    const bool none = element.delay.min == 0 && element.delay.max == 0u;
                    // A leading ##[m:n] R is 1[*m:n] ##1 R (F.3.4.2.2), so that
                    // ##[0:n] R keeps an empty match of R.
                    if (acc.empty())
                        acc = none ? operand
                                   : "(delay 1 1 (rep " + range(element.delay) + " true) " +
                                         operand + ")";
                    else
                        acc = "(delay " + range(element.delay) + " " + acc + " " + operand + ")";
                }
                return acc;
            }
            case K::SequenceWithMatch: {
                const auto& with = e.as<ast::SequenceWithMatchExpr>();
                if (!with.matchItems.empty()) unsupported(where(e), "sequence match items");
                const auto inner = self(self, with.expr, false);
                if (!with.repetition) return inner;
                if (with.repetition->kind != ast::SequenceRepetition::Consecutive)
                    unsupported(where(e), "goto or nonconsecutive repetition of a sequence");
                return "(rep " + range(with.repetition->range) + " " + inner + ")";
            }
            case K::FirstMatch: {
                const auto& first = e.as<ast::FirstMatchAssertionExpr>();
                if (!first.matchItems.empty()) unsupported(where(e), "sequence match items");
                return "(first " + self(self, first.seq, false) + ")";
            }
            case K::Clocking: {
                const auto& nested = e.as<ast::ClockingAssertionExpr>();
                sameClock(nested);
                return self(self, nested.expr, property);
            }
            case K::StrongWeak: {
                const auto& sw = e.as<ast::StrongWeakAssertionExpr>();
                return std::string(sw.strength == ast::StrongWeakAssertionExpr::Strong ? "(strong "
                                                                                       : "(weak ") +
                       self(self, sw.expr, false) + ")";
            }
            case K::Unary: {
                const auto& unary = e.as<ast::UnaryAssertionExpr>();
                const auto operand = self(self, unary.expr, true);
                const auto& r = unary.range;
                switch (unary.op) {
                    case U::Not: return "(not " + operand + ")";
                    case U::NextTime:
                    case U::SNextTime:
                        return std::string(unary.op == U::NextTime ? "(next " : "(snext ") +
                               std::to_string(r ? r->min : 1) + " " + operand + ")";
                    case U::Always:
                        return "(always " + (r ? range(*r) : std::string("0 $")) + " " + operand +
                               ")";
                    case U::SAlways:
                        if (!r || !r->max)
                            unsupported(where(e), "s_always without a bounded range");
                        return "(salways " + range(*r) + " " + operand + ")";
                    case U::Eventually:
                        if (!r || !r->max)
                            unsupported(where(e), "eventually without a bounded range");
                        return "(event " + range(*r) + " " + operand + ")";
                    case U::SEventually:
                        return "(sevent " + (r ? range(*r) : std::string("0 $")) + " " + operand +
                               ")";
                }
                break;
            }
            case K::Binary: {
                const auto& binary = e.as<ast::BinaryAssertionExpr>();
                const auto words = [&](const char* word, bool leftProperty, bool rightProperty) {
                    return std::string("(") + word + " " + self(self, binary.left, leftProperty) +
                           " " + self(self, binary.right, rightProperty) + ")";
                };
                switch (binary.op) {
                    case B::And:
                        return property ? words("pand", true, true) : words("and", false, false);
                    case B::Or:
                        return property ? words("por", true, true) : words("or", false, false);
                    case B::Intersect: return words("isect", false, false);
                    case B::Within: return words("within", false, false);
                    case B::Throughout: {
                        const auto* left = binary.left.as_if<ast::SimpleAssertionExpr>();
                        if (!left || left->repetition ||
                            left->expr.kind == ast::ExpressionKind::AssertionInstance)
                            unsupported(where(e), "throughout without a Boolean condition");
                        return "(thru " + predicate(left->expr) + " " +
                               self(self, binary.right, false) + ")";
                    }
                    case B::Iff: return words("iff", true, true);
                    case B::Implies: return words("implies", true, true);
                    case B::Until: return words("until", true, true);
                    case B::SUntil: return words("suntil", true, true);
                    case B::UntilWith: return words("untilw", true, true);
                    case B::SUntilWith: return words("suntilw", true, true);
                    case B::OverlappedImplication: return words("ovl", false, true);
                    case B::NonOverlappedImplication: return words("novl", false, true);
                    case B::OverlappedFollowedBy: return words("fol", false, true);
                    case B::NonOverlappedFollowedBy: return words("nfol", false, true);
                }
                break;
            }
            case K::Abort: {
                const auto& abort = e.as<ast::AbortAssertionExpr>();
                if (!abort.isSync) unsupported(where(e), "asynchronous accept_on or reject_on");
                return std::string(abort.action == ast::AbortAssertionExpr::Accept ? "(accept "
                                                                                   : "(reject ") +
                       predicate(abort.condition) + " " + self(self, abort.expr, true) + ")";
            }
            case K::Conditional: {
                const auto& cond = e.as<ast::ConditionalAssertionExpr>();
                const auto k = predicate(cond.condition);
                if (!cond.elseExpr) return "(if " + k + " " + self(self, cond.ifExpr, true) + ")";
                return "(ifelse " + k + " " + self(self, cond.ifExpr, true) + " " +
                       self(self, *cond.elseExpr, true) + ")";
            }
            case K::Case: {
                // Nested if-else in the order of the items; without a
                // default, no match is a vacuous success (16.12.16).
                const auto& c = e.as<ast::CaseAssertionExpr>();
                std::vector<std::string> guards;
                for (const auto& group : c.items)
                    guards.push_back(caseMatch(c, group));
                std::string tail = c.defaultCase ? self(self, *c.defaultCase, true) : std::string();
                for (std::size_t i = c.items.size(); i-- > 0;) {
                    const auto body = self(self, *c.items[i].body, true);
                    tail = tail.empty() ? "(if " + guards[i] + " " + body + ")"
                                        : "(ifelse " + guards[i] + " " + body + " " + tail + ")";
                }
                if (tail.empty()) unsupported(where(e), "an empty case property");
                return tail;
            }
            case K::DisableIff: unsupported(where(e), "a nested disable iff");
            default: break;
        }
        unsupported(where(e), "this property form");
    };
    if (coverSequence && !isSequenceShape(*expr)) unsupported(sl, "cover sequence of a property");
    operands[4] = sir::Operand::str(lower(lower, *expr, !coverSequence));
    operands.push_back(site.op);
    emitVoid(sir::Op::Syscall, std::move(operands), sl);
    terminate(sir::Op::Ret, {}, sl);
    return true;
}

// The sites of the assertion control tasks (20.11; ASSERTION_COVERAGE_SPEC,
// "Assertion control"; SIR_SPEC.md 5.12). The scope is found once the dump
// table is made: the innermost row whose path the scope's name starts with.
Val Lowerer::assertionSite(std::uint32_t type, std::uint32_t directive, const ast::Symbol* label) {
    const auto site = static_cast<std::uint32_t>(design_.assertionSites.size());
    design_.assertionSites.push_back({type, directive, sir::kNone});
    siteScopes_.push_back(b_.scope);
    if (label) labelSites_[label] = site;
    return constant(sir::u2(32), site);
}

void Lowerer::resolveAssertionSites() {
    std::map<std::string_view, std::uint32_t> rows;
    for (std::uint32_t i = 0; i < design_.dumpScopes.size(); ++i)
        rows.emplace(design_.dumpScopes[i].path, i);
    for (std::size_t s = 0; s < siteScopes_.size(); ++s) {
        std::string_view path = siteScopes_[s];
        while (!path.empty()) {
            if (const auto it = rows.find(path); it != rows.end()) {
                design_.assertionSites[s].scope = it->second;
                break;
            }
            const auto dot = path.rfind('.');
            path = path.substr(0, dot == std::string_view::npos ? 0 : dot);
        }
    }
    for (const auto& [constant, symbol] : siteRefs_) {
        const auto it = labelSites_.find(symbol);
        design_.constant(constant).aWords[0] = it == labelSites_.end() ? sir::kNone : it->second;
    }
}

namespace {

// The label of an assertion names the assertion (20.11): the block that
// slang makes for a labeled assertion statement.
bool assertionLabel(const ast::Symbol& s) {
    if (s.kind != ast::SymbolKind::StatementBlock || s.getSyntax() == nullptr) return false;
    using slang::syntax::SyntaxKind;
    switch (s.getSyntax()->kind) {
        case SyntaxKind::ImmediateAssertStatement:
        case SyntaxKind::ImmediateAssumeStatement:
        case SyntaxKind::ImmediateCoverStatement:
        case SyntaxKind::AssertPropertyStatement:
        case SyntaxKind::AssumePropertyStatement:
        case SyntaxKind::CoverPropertyStatement:
        case SyntaxKind::CoverSequenceStatement:
        case SyntaxKind::RestrictPropertyStatement:
        case SyntaxKind::ExpectPropertyStatement: return true;
        default: return false;
    }
}

}  // namespace

// $assertcontrol and the tasks 20.11 defines through it: the four values,
// then each scope as a row of the dump table, as $dumpvars names them, or
// each assertion as its site.
bool Lowerer::lowerAssertControl(const std::string& name,
                                 std::span<const ast::Expression* const> args,
                                 slang::SourceLocation sl) {
    struct Short {
        std::string_view name;
        std::uint64_t control, types;
    };
    static constexpr Short kShort[] = {
        {"$asserton", 3, 15},      {"$assertoff", 4, 15},           {"$assertkill", 5, 15},
        {"$assertpasson", 6, 31},  {"$assertpassoff", 7, 31},       {"$assertfailon", 8, 31},
        {"$assertfailoff", 9, 31}, {"$assertnonvacuouson", 10, 31}, {"$assertvacuousoff", 11, 31}};
    const Short* form = nullptr;
    for (const Short& s : kShort)
        if (s.name == name) form = &s;
    if (!form && name != "$assertcontrol") return false;
    const auto given = [&](std::size_t i) {
        return i < args.size() && args[i]->kind != ast::ExpressionKind::EmptyArgument;
    };
    const auto value = [&](std::size_t i, std::uint64_t otherwise) {
        if (!given(i)) return constant(sir::s4(32), otherwise).op;
        return coerce(lowerExpr(*args[i]), sir::s4(32), args[i]->sourceRange.start()).op;
    };
    std::vector<sir::Operand> ops{sir::Operand::str("$assertcontrol")};
    std::size_t list = 1;
    if (form) {
        ops.push_back(constant(sir::s4(32), form->control).op);
        ops.push_back(constant(sir::s4(32), form->types).op);
        ops.push_back(constant(sir::s4(32), 7).op);
        ops.push_back(value(0, 0));
    } else {
        ops.push_back(value(0, 0));
        ops.push_back(value(1, 255));
        ops.push_back(value(2, 7));
        ops.push_back(value(3, 0));
        list = 4;
    }
    for (std::size_t i = list; i < args.size(); ++i) {
        const ast::Expression& e = *args[i];
        const slang::SourceLocation at = e.sourceRange.start();
        const ast::Symbol* s = e.kind == ast::ExpressionKind::ArbitrarySymbol
                                   ? e.as<ast::ArbitrarySymbolExpression>().symbol.get()
                                   : namedSymbol(e);
        if (s == nullptr) unsupported(at, name + " of this argument");
        const Val row = constant(sir::u2(32), sir::kNone);
        if (assertionLabel(*s)) {
            siteRefs_.emplace_back(row.op.asConst(), s);
            ops.push_back(sir::Operand::str("site"));
        } else if (s->kind == ast::SymbolKind::Instance ||
                   s->kind == ast::SymbolKind::GenerateBlock ||
                   (s->kind == ast::SymbolKind::StatementBlock && !s->name.empty())) {
            dumpRefs_.push_back({row.op.asConst(), s, true});
            ops.push_back(sir::Operand::str("scope"));
        } else {
            unsupported(at, name + " of an item that is no scope or assertion");
        }
        ops.push_back(row.op);
    }
    emitVoid(sir::Op::Syscall, std::move(ops), sl);
    return true;
}

}  // namespace kirimasim::front
