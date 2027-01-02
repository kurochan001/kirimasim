// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <deque>
#include <functional>
#include <initializer_list>
#include <map>
#include <span>
#include <string>
#include <string_view>

#include "extern_methods.h"
#include "kirimasim/sir/property_program.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/Lookup.h"
#include "slang/ast/TimingControl.h"
#include "slang/ast/expressions/AssertionExpr.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/statements/MiscStatements.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/VariableSymbols.h"
#include "slang/syntax/AllSyntax.h"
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
    callees_.add(b_, id);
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
        finishLexical();
    } catch (const Unsupported&) {
        b_ = std::move(saved);
        throw;
    }
    b_ = std::move(saved);
    return sir::Operand::subroutine(id);
}

// A subroutine call of a sequence match item (16.11): a function of the
// property's process that makes the call, run in the Reactive region with
// the valuation of its end point. The values that it passes are samples; a
// ref argument is the variable itself, and slang takes no output.
sir::Operand Lowerer::matchItemCall(const ast::CallExpression& call, slang::SourceLocation sl) {
    if (!call.isSystemCall()) {
        const ast::SubroutineSymbol& sub = *std::get<0>(call.subroutine);
        if (sub.subroutineKind == ast::SubroutineKind::Task &&
            (isBroadcast(sub) || mayWait(definitionOf(sub).getBody())))
            unsupported(sl, "a match item call of a task that may wait");
    }
    sir::Subroutine fn;
    fn.name = proc().name + ".item" + std::to_string(b_.deferred++);
    fn.kind = sir::SubroutineKind::Function;
    fn.automatic = true;
    fn.instance = proc().instance;
    fn.returnType = sir::voidType();
    fn.loc = loc(sl);
    fn.blocks.resize(1);
    const auto id = static_cast<sir::SubroutineId>(design_.subroutines.size());
    design_.subroutines.push_back(std::move(fn));
    callees_.add(b_, id);
    Body saved = std::move(b_);
    b_ = Body{};
    b_.isSub = true;
    b_.sub = id;
    b_.scale = saved.scale;
    b_.scope = saved.scope;
    try {
        lowerCallStatement(call, false, sl);
        if (!b_.dead) terminate(sir::Op::Ret, {}, sl);
    } catch (const Unsupported&) {
        b_ = std::move(saved);
        throw;
    }
    b_ = std::move(saved);
    return sir::Operand::subroutine(id);
}

namespace {

// Whether a thread of a property can keep a value of the type (16.10,
// 16.14.6.1).
bool keepsLocally(const ast::Type& type) { return type.isIntegral() || type.isFloating(); }

// A form of a property program: its parts joined by spaces, in parentheses.
std::string programForm(std::initializer_list<std::string_view> parts) {
    std::string out = "(";
    for (const auto part : parts) {
        if (out.size() > 1) out += ' ';
        out += part;
    }
    out += ')';
    return out;
}

// A clock or a condition given by $inferred_clock or $inferred_disable
// (16.14.7).
bool isInferred(const ast::Expression& e, std::string_view name) {
    // The actual of an untyped or integral formal is cast to its type (16.8).
    const ast::Expression* inner = &e;
    while (const auto* cast = inner->as_if<ast::ConversionExpression>())
        inner = &cast->operand();
    const auto* call = inner->as_if<ast::CallExpression>();
    return call && call->isSystemCall() && call->getSubroutineName() == name;
}

bool isInferredClock(const ast::SignalEventControl& event) {
    return isInferred(event.expr, "$inferred_clock");
}

// The formal arguments that a piece of a property declaration names.
std::vector<const ast::AssertionPortSymbol*> formalsIn(const slang::syntax::SyntaxNode& node,
                                                       const ast::PropertySymbol& property) {
    using slang::syntax::SyntaxKind;
    std::vector<const ast::AssertionPortSymbol*> formals;
    if (node.kind == SyntaxKind::IdentifierName) {
        const auto name = node.as<slang::syntax::IdentifierNameSyntax>().identifier.valueText();
        const auto* symbol = ast::Lookup::unqualified(property, name);
        if (const auto* port = symbol ? symbol->as_if<ast::AssertionPortSymbol>() : nullptr)
            formals.push_back(port);
        return formals;
    }
    // Only the first name of `a.b` is looked up here.
    if (node.kind == SyntaxKind::ScopedName)
        return formalsIn(*node.as<slang::syntax::ScopedNameSyntax>().left, property);
    for (std::size_t i = 0; i < node.getChildCount(); ++i)
        if (const auto* child = node.childNode(i))
            for (const auto* port : formalsIn(*child, property))
                formals.push_back(port);
    return formals;
}

bool isInside(const slang::syntax::SyntaxNode* node, const slang::syntax::SyntaxNode* outer) {
    while (node && node != outer)
        node = node->parent;
    return node != nullptr;
}

// Whether the body of a named property begins with a clock or a disable iff,
// also through a body that is only another instance, as that of a property
// formal is (16.12).
bool opensProperty(const ast::AssertionExpr& body) {
    if (body.kind == ast::AssertionExprKind::Clocking ||
        body.kind == ast::AssertionExprKind::DisableIff)
        return true;
    const auto* simple = body.as_if<ast::SimpleAssertionExpr>();
    if (!simple || simple->repetition) return false;
    const auto* inst = simple->expr.as_if<ast::AssertionInstanceExpression>();
    return inst && !inst->isRecursiveProperty && opensProperty(inst->body);
}

std::string bound(std::optional<std::uint32_t> max) {
    return max ? std::to_string(*max) : std::string("$");
}

std::string range(const ast::SequenceRange& r) {
    return std::to_string(r.min) + " " + bound(r.max);
}

}  // namespace

bool Lowerer::isInferredDisable(const ast::Expression& e) {
    return isInferred(e, "$inferred_disable");
}

// The checker instance whose formal has the call, `$inferred_clock` or
// `$inferred_disable`, as its default argument. The call can come through the
// arguments of the checkers inside that one, so the search goes outwards from
// the place being lowered. Null when it is the default of a property's or a
// sequence's formal.
const ast::CheckerInstanceBodySymbol* Lowerer::checkerOfDefault(const ast::Expression& e) const {
    const ast::Expression* inner = &e;
    while (const auto* cast = inner->as_if<ast::ConversionExpression>())
        inner = &cast->operand();
    const auto& call = std::get<1>(inner->as<ast::CallExpression>().subroutine);
    const ast::Scope* scope = evalSymbol_ ? evalSymbol_->getParentScope() : nullptr;
    while (scope != nullptr) {
        const auto& at = scope->asSymbol();
        if (const auto* body = at.as_if<ast::CheckerInstanceBodySymbol>();
            body != nullptr && &body->checker == &call.scope->asSymbol())
            return body;
        scope = at.getHierarchicalParent();
    }
    return nullptr;
}

std::vector<const ast::SignalEventControl*> Lowerer::eventTerms(const ast::TimingControl& timing) {
    std::vector<const ast::SignalEventControl*> terms;
    const auto add = [&](const auto& self, const ast::TimingControl& control,
                         const ast::Expression* gate) -> bool {
        if (const auto* list = control.as_if<ast::EventListControl>())
            return std::ranges::all_of(list->events,
                                       [&](const auto* item) { return self(self, *item, gate); });
        const auto* event = control.as_if<ast::SignalEventControl>();
        if (event == nullptr) return false;
        if (gate != nullptr) {
            if (event->iffCondition != nullptr)
                unsupported(gate->sourceRange.start(), "an iff on an event that has one");
            event = &gatedEvents_.emplace_back(event->edge, event->expr, gate, event->sourceRange);
        }
        const auto* body = isInferredClock(*event) ? checkerOfDefault(event->expr) : nullptr;
        if (body == nullptr) {
            terms.push_back(event);
            return true;
        }
        const auto* clock = clockAround(*body);
        if (clock == nullptr)
            unsupported(event->expr.sourceRange.start(), "$inferred_clock without a clock");
        return self(self, *clock, event->iffCondition);
    };
    if (!add(add, timing, nullptr)) terms.clear();
    return terms;
}

const ast::TimingControl* Lowerer::clockAround(const ast::CheckerInstanceBodySymbol& checker) {
    if (checker.isProcedural)
        if (const auto* clock = inferredClock(checkerProcedures_.at(&checker))) return clock;
    const auto* scope = checker.getHierarchicalParent();
    if (scope == nullptr) return nullptr;
    const auto* clocking = scope->getCompilation().getDefaultClocking(*scope);
    return clocking ? &clocking->as<ast::ClockingBlockSymbol>().getEvent() : nullptr;
}

const ast::CheckerInstanceBodySymbol* Lowerer::checkerAround(const ast::Scope& scope) {
    for (const auto* at = &scope; at != nullptr; at = at->asSymbol().getHierarchicalParent()) {
        if (const auto* body = at->asSymbol().as_if<ast::CheckerInstanceBodySymbol>()) return body;
        if (at->asSymbol().kind == ast::SymbolKind::InstanceBody) return nullptr;
    }
    return nullptr;
}

bool Lowerer::inProcedure(const ast::Scope& scope) {
    for (const auto* body = checkerAround(scope); body != nullptr;) {
        if (body->isProcedural) return true;
        const auto* around = body->getHierarchicalParent();
        body = around ? checkerAround(*around) : nullptr;
    }
    return false;
}

const ast::Expression* Lowerer::disableAt(const ast::Scope* scope) {
    while (scope != nullptr) {
        const auto* condition = scope->getCompilation().getDefaultDisable(*scope);
        if (condition == nullptr || !isInferredDisable(*condition)) return condition;
        const auto* body = checkerOfDefault(*condition);
        if (body == nullptr) return condition;
        scope = body->getHierarchicalParent();
    }
    return nullptr;
}

const ast::Expression* Lowerer::inferredDisable(const ast::Expression& call) {
    const auto* body = checkerOfDefault(call);
    return disableAt(body ? body->getHierarchicalParent()
                          : (evalSymbol_ ? evalSymbol_->getParentScope() : nullptr));
}

// A concurrent assertion at module scope (16.14) becomes one property
// process: a clock, an optional disable, actions, and a program over
// predicate guards (SIR_SPEC, "A module-scope concurrent property").
const ast::Statement* Lowerer::moduleAssertion(const ast::Statement& body) {
    // A label makes a block around the statement (16.4.3, 16.14.5).
    const auto* block = body.as_if<ast::BlockStatement>();
    return block ? &block->body : &body;
}

// A blocking expect and a sequence used as an event are still executable.
// Only drop checks written as statements (CLI.md 2.2).
bool Lowerer::omitAssertion(const ast::Statement& s) const {
    if (!omitConcurrentAssertions_) return false;
    const auto* assertion = s.as_if<ast::ConcurrentAssertionStatement>();
    if (!assertion) return false;
    using A = ast::AssertionKind;
    const auto kind = assertion->assertionKind;
    return kind == A::Assert || kind == A::Assume || kind == A::CoverProperty ||
           kind == A::CoverSequence;
}

bool Lowerer::lowerConcurrentModule(const ast::Statement& body) {
    const auto* stmt = moduleAssertion(body);
    const auto* block = body.as_if<ast::BlockStatement>();
    const auto* assertion = stmt->as_if<ast::ConcurrentAssertionStatement>();
    if (!assertion) return false;
    const ast::Symbol* label = block && block->blockSymbol && !block->blockSymbol->name.empty()
                                   ? block->blockSymbol
                                   : nullptr;
    if (label) proc().name = label->getHierarchicalPath();
    b_.scope = scopeInside(label);
    proc().kind = sir::ProcessKind::Initial;
    // restrict is not checked in simulation (16.14.4).
    if (assertion->assertionKind != ast::AssertionKind::Restrict)
        lowerProperty({.property = assertion->propertySpec,
                       .kind = assertion->assertionKind,
                       .at = assertion->sourceRange.start(),
                       .ifTrue = assertion->ifTrue,
                       .ifFalse = assertion->ifFalse,
                       .label = label,
                       .written = assertion},
                      nullptr);
    terminate(sir::Op::Ret, {}, stmt->sourceRange.start());
    return true;
}

Lowerer::Aside::Aside(Lowerer& lowerer)
    : lowerer_(lowerer), body_(std::exchange(lowerer.b_, Body{})),
      clock_(std::exchange(lowerer.propertyClock_, nullptr)),
      locals_(std::exchange(lowerer.assertionLocals_, {})),
      methods_(std::exchange(lowerer.sequenceMethods_, {})),
      casts_(std::exchange(lowerer.capturedCasts_, {})),
      reads_(std::exchange(lowerer.sampleReads_, nullptr)),
      kept_(std::exchange(lowerer.keptSamples_, nullptr)), eval_(lowerer.evalSymbol_),
      instance_(lowerer.instance_) {}

Lowerer::Aside::~Aside() {
    std::swap(lowerer_.b_, body_);
    std::swap(lowerer_.propertyClock_, clock_);
    std::swap(lowerer_.assertionLocals_, locals_);
    std::swap(lowerer_.sequenceMethods_, methods_);
    std::swap(lowerer_.capturedCasts_, casts_);
    std::swap(lowerer_.sampleReads_, reads_);
    std::swap(lowerer_.keptSamples_, kept_);
    lowerer_.evalSymbol_ = eval_;
    lowerer_.instance_ = instance_;
}

sir::Operand Lowerer::declareProperty(const PropertyStatement& statement, Captures* captures) {
    sir::Process p;
    p.instance = b_.isSub ? design_.subroutine(b_.sub).instance : proc().instance;
    p.name = statement.label ? statement.label->getHierarchicalPath()
                             : processName(design_.instance(p.instance).scopeName, "$assert");
    p.kind = sir::ProcessKind::Initial;
    p.loc = loc(statement.at);
    p.blocks.resize(1);
    const auto id = static_cast<sir::ProcessId>(design_.processes.size());
    design_.processes.push_back(std::move(p));
    const Aside around(*this);
    b_.proc = id;
    b_.procedure = around.body().procedure;
    b_.scale = around.body().scale;
    b_.scope = around.body().scope;
    if (captures) captures->procedure = &around.body();
    const auto site = lowerProperty(statement, captures);
    terminate(sir::Op::Ret, {}, statement.at);
    return site;
}

void Lowerer::captureOperands(const Captures& captures, std::vector<sir::Operand>& ops,
                              slang::SourceLocation sl) {
    for (const auto& captured : captures.values) {
        ops.push_back(constant(sir::u2(32), captured.local).op);
        ops.push_back(coerce(lowerExpr(*captured.value), design_.slot(captured.slot).type, sl).op);
    }
}

// A concurrent assertion in a procedure (16.14.6): the property is a
// process of its own, and the procedure queues an instance of it with the
// values it has now.
void Lowerer::lowerProceduralProperty(const ast::ConcurrentAssertionStatement& s) {
    const auto sl = s.sourceRange.start();
    const ast::Symbol* label = std::exchange(assertionLabel_, nullptr);
    if (s.assertionKind == ast::AssertionKind::Restrict) return;
    if (s.assertionKind == ast::AssertionKind::Expect) return lowerExpect(s);
    Captures captures;
    const auto site = declareProperty({.property = s.propertySpec,
                                       .kind = s.assertionKind,
                                       .at = sl,
                                       .use = PropertyUse::Queued,
                                       .ifTrue = s.ifTrue,
                                       .ifFalse = s.ifFalse,
                                       .label = label,
                                       .written = &s},
                                      &captures);
    std::vector<sir::Operand> ops{sir::Operand::str("$assert.queue"), site};
    if (b_.reportIdentity) ops.push_back(sir::Operand::scope(*b_.reportIdentity));
    notePropertyReads(s.propertySpec);
    captureOperands(captures, ops, sl);
    emitVoid(sir::Op::Syscall, std::move(ops), sl);
}

// What a checker in a procedure holds exists once and at all times, as that of
// a static instance does. Its static assertions are the exception: they start
// when the procedure reaches the instance, as if they stood there (17.3).
void Lowerer::lowerProceduralChecker(const ast::ProceduralCheckerStatement& s) {
    const auto lower = [&](const ast::CheckerInstanceSymbol& inst) {
        if (checkerProcedures_.emplace(&inst.body, b_.procedure).second) {
            const Aside aside(*this);
            declareChecker(inst, instance_);
            lowerChecker(inst);
        }
        lowerStaticAssertions(inst.body, design_.instance(instanceIds_.at(&inst)).scopeName);
    };
    for (const auto* symbol : s.instances) {
        if (const auto* inst = symbol->as_if<ast::CheckerInstanceSymbol>())
            lower(*inst);
        else
            forEachArrayElement<ast::CheckerInstanceSymbol>(symbol->as<ast::InstanceArraySymbol>(),
                                                            lower);
    }
}

void Lowerer::lowerStaticAssertions(const ast::Scope& scope, const std::string& prefix) {
    const auto checker = [&](const ast::CheckerInstanceSymbol& inst) {
        lowerStaticAssertions(inst.body, design_.instance(instanceIds_.at(&inst)).scopeName);
    };
    for (const auto& member : scope.members()) {
        switch (member.kind) {
            case ast::SymbolKind::ProceduralBlock: {
                const auto& block = member.as<ast::ProceduralBlockSymbol>();
                if (!block.isFromAssertion) break;
                // Names, times and defaults are those of the checker.
                struct Place {
                    Lowerer& lowerer;
                    const ast::Symbol* eval;
                    std::string scope;
                    decltype(Body::scale) scale;
                    ~Place() {
                        lowerer.evalSymbol_ = eval;
                        std::swap(lowerer.b_.scope, scope);
                        lowerer.b_.scale = scale;
                    }
                } place{*this, std::exchange(evalSymbol_, &block), std::exchange(b_.scope, prefix),
                        std::exchange(b_.scale, timeScaleOf(scope))};
                lowerStatement(block.getBody());
                break;
            }
            case ast::SymbolKind::GenerateBlock:
                if (const auto& block = member.as<ast::GenerateBlockSymbol>();
                    !block.isUninstantiated)
                    lowerStaticAssertions(block, block.getHierarchicalPath());
                break;
            case ast::SymbolKind::GenerateBlockArray:
                for (const auto* block : member.as<ast::GenerateBlockArraySymbol>().entries)
                    if (!block->isUninstantiated)
                        lowerStaticAssertions(*block, block->getHierarchicalPath());
                break;
            case ast::SymbolKind::CheckerInstance:
                checker(member.as<ast::CheckerInstanceSymbol>());
                break;
            case ast::SymbolKind::InstanceArray:
                forEachArrayElement<ast::CheckerInstanceSymbol>(
                    member.as<ast::InstanceArraySymbol>(), checker);
                break;
            default: break;
        }
    }
}

// An expect (16.17): the process waits for one attempt of the property and
// then runs an action itself.
void Lowerer::lowerExpect(const ast::ConcurrentAssertionStatement& s) {
    const auto sl = s.sourceRange.start();
    Captures captures;
    const auto site = declareProperty({.property = s.propertySpec,
                                       .kind = s.assertionKind,
                                       .at = sl,
                                       .use = PropertyUse::Expect,
                                       .written = &s},
                                      &captures);
    std::vector<sir::Operand> ops{site};
    captureOperands(captures, ops, sl);
    const auto pass = newBlock(), fail = newBlock(), next = newBlock();
    for (const auto block : {pass, fail, next})
        ops.push_back(sir::Operand::block(block));
    terminate(sir::Op::WaitExpect, std::move(ops), sl);
    setBlock(pass);
    if (s.ifTrue) lowerStatement(*s.ifTrue);
    jump(next, sl);
    setBlock(fail);
    if (s.ifFalse)
        lowerStatement(*s.ifFalse);
    else
        emitVoid(sir::Op::Syscall, defaultFailure(), sl, sir::ErrorOrigin::DefaultAssertion);
    jump(next, sl);
    setBlock(next);
}

sir::SlotId Lowerer::sequenceEvent(const ast::AssertionInstanceExpression& instance) {
    // Every use of a sequence without arguments has the same end points.
    const void* sequence = instance.arguments.empty() ? static_cast<const void*>(&instance.symbol)
                                                      : static_cast<const void*>(&instance);
    // One that writes no clock, or $inferred_clock, takes it from its place.
    const PropertyClock* around = propertyClock_;
    const auto clock = clockFrom(around, true);
    const auto key = std::tuple{instance_, sequence, static_cast<const void*>(clock.timing),
                                static_cast<const void*>(clock.block)};
    if (const auto it = sequenceEvents_.find(key); it != sequenceEvents_.end()) return it->second;
    const auto event = static_cast<sir::SlotId>(design_.slots.size());
    sir::Slot storage;
    storage.name = "$sequence." + std::to_string(event.index());
    storage.type = {sir::TypeKind::Event, 0};
    storage.instance = instance_;
    design_.slots.push_back(std::move(storage));
    const ast::SimpleAssertionExpr whole(instance, std::nullopt);
    declareProperty({.property = whole,
                     .kind = ast::AssertionKind::CoverSequence,
                     .at = instance.sourceRange.start(),
                     .use = PropertyUse::Detect,
                     .event = event,
                     .around = around ? &clock : nullptr},
                    nullptr);
    sequenceEvents_.emplace(key, event);
    return event;
}

std::pair<sir::SlotId, std::uint32_t> Lowerer::slotsOf(const ast::ValueSymbol& v) const {
    if (const auto it = slots_.find(&v); it != slots_.end()) return {it->second, 1};
    const auto it = structSlots_.find(&v);
    if (it == structSlots_.end()) return {sir::SlotId{0}, 0};
    std::vector<Leaf> leaves;
    structLeaves(v.getType(), "", leaves);
    return {it->second, static_cast<std::uint32_t>(leaves.size())};
}

template <class Note> void Lowerer::staticPrefix(const ast::Expression& e, const Note& note) {
    const auto* x = &e;
    for (;;) {
        if (const auto range = staticRange(*x)) return note(*range);
        if (const auto* element = x->as_if<ast::ElementSelectExpression>())
            x = &element->value();
        else if (const auto* part = x->as_if<ast::RangeSelectExpression>())
            x = &part->value();
        else if (const auto* member = x->as_if<ast::MemberAccessExpression>())
            x = &member->value();
        else
            break;
    }
    // A whole array or structure.
    const auto* symbol = namedSymbol(*x);
    const auto* value = symbol ? symbol->as_if<ast::ValueSymbol>() : nullptr;
    if (value == nullptr || findFrameVar(*value)) return;
    const auto [first, count] = slotsOf(*value);
    for (std::uint32_t i = 0; i < count; ++i)
        note(sir::SlotRange{sir::SlotId{first.index() + i}});
}

void Lowerer::notePropertyReads(const ast::AssertionExpr& property) {
    propertyReads(property, [&](const sir::SlotRange& range) { noteRead(range); });
}

template <class Note>
void Lowerer::propertyReads(const ast::AssertionExpr& property, const Note& note) {
    auto visitor = ast::makeVisitor([&](auto& v, const auto& node) {
        using T = std::remove_cvref_t<decltype(node)>;
        if constexpr (std::is_same_v<T, ast::ClockingAssertionExpr>) {
            node.expr.visit(v);  // Names that only a clock has do not count.
            return;
        } else if constexpr (std::is_same_v<T, ast::ClockingEventExpression>) {
            return;
        } else if constexpr (std::is_base_of_v<ast::Expression, T>) {
            constexpr bool select = std::is_same_v<T, ast::ElementSelectExpression> ||
                                    std::is_same_v<T, ast::RangeSelectExpression> ||
                                    std::is_same_v<T, ast::MemberAccessExpression>;
            if constexpr (select || std::is_base_of_v<ast::ValueExpressionBase, T>) {
                staticPrefix(node, note);
                // The indices are names of their own.
                for (const ast::Expression* x = &node;;) {
                    if (const auto* element = x->as_if<ast::ElementSelectExpression>()) {
                        element->selector().visit(v);
                        x = &element->value();
                    } else if (const auto* part = x->as_if<ast::RangeSelectExpression>()) {
                        part->left().visit(v);
                        part->right().visit(v);
                        x = &part->value();
                    } else if (const auto* member = x->as_if<ast::MemberAccessExpression>()) {
                        x = &member->value();
                    } else {
                        if (!x->as_if<ast::NamedValueExpression>() &&
                            !x->as_if<ast::HierarchicalValueExpression>())
                            x->visit(v);
                        return;
                    }
                }
            }
        }
        v.visitDefault(node);
    });
    property.visit(visitor);
}

Lowerer::PropertyClock Lowerer::clockFrom(const PropertyClock* around, bool procedural) {
    if (around) return {.timing = around->timing, .block = around->block};
    if (procedural)
        if (const auto* timing = inferredClock(b_.procedure)) return {.timing = timing};
    if (const auto* scope = evalSymbol_ ? evalSymbol_->getParentScope() : nullptr)
        if (const auto* defaults = scope->getCompilation().getDefaultClocking(*scope))
            return {.block = &defaults->as<ast::ClockingBlockSymbol>()};
    return {};
}

namespace {

// The clocking block that declares a named sequence or property, whose clock
// is the block's event (14.3).
const ast::ClockingBlockSymbol* declaringBlock(const ast::AssertionInstanceExpression& inst) {
    const auto* scope = inst.symbol.getParentScope();
    return scope ? scope->asSymbol().as_if<ast::ClockingBlockSymbol>() : nullptr;
}

}  // namespace

std::optional<Lowerer::PropertyClock>
Lowerer::blockClock(const ast::AssertionInstanceExpression& inst) {
    const auto* block = declaringBlock(inst);
    if (!block) return {};
    return PropertyClock{.block = block, .at = inst.sourceRange.start()};
}

std::vector<std::optional<Lowerer::PropertyClock>>
Lowerer::inheriting(std::vector<std::optional<PropertyClock>> clocks,
                    const std::optional<PropertyClock>& clock) {
    for (auto& c : clocks)
        if (!c) c = clock;
    return clocks;
}

bool Lowerer::sameClock(const PropertyClock& a, const PropertyClock& b) {
    if (a.event().isEquivalentTo(b.event())) return true;
    using Edge = std::optional<std::pair<sir::SlotRange, ast::EdgeKind>>;
    const auto written = [&](const PropertyClock& clock) -> Edge {
        const auto terms = eventTerms(clock.event());
        if (terms.size() != 1 || terms.front()->iffCondition != nullptr) return {};
        const auto* event = terms.front();
        if (const auto block = clockingEvent(event->expr))
            return std::pair{sir::SlotRange{*block}, event->edge};
        const auto range = eventSlot(event->expr);
        if (!range) return {};
        return std::pair{*range, event->edge};
    };
    // A clocking block, named by its own event.
    const auto named = [&](const PropertyClock& block, const Edge& edge) {
        const auto found = block.block ? clockingEvents_.find(block.block) : clockingEvents_.end();
        return found != clockingEvents_.end() && edge &&
               edge->first == sir::SlotRange{found->second};
    };
    const auto x = written(a), y = written(b);
    return (x && x == y) || named(a, y) || named(b, x);
}

std::optional<Lowerer::PropertyClock>
Lowerer::writtenClock(const ast::ClockingAssertionExpr& e) const {
    const auto* event = e.clocking.as_if<ast::SignalEventControl>();
    if (event && isInferredClock(*event) && !checkerOfDefault(event->expr)) return {};
    return PropertyClock{.timing = &e.clocking, .at = e.clocking.sourceRange.start()};
}

std::vector<std::optional<Lowerer::PropertyClock>>
Lowerer::leadingClocks(const ast::AssertionExpr& e) const {
    using K = ast::AssertionExprKind;
    using B = ast::BinaryAssertionOperator;
    switch (e.kind) {
        case K::Clocking: {
            const auto& timed = e.as<ast::ClockingAssertionExpr>();
            return inheriting(leadingClocks(timed.expr), writtenClock(timed));
        }
        case K::Simple: {
            const auto& simple = e.as<ast::SimpleAssertionExpr>();
            const auto* inst = simple.expr.as_if<ast::AssertionInstanceExpression>();
            if (!inst || inst->isRecursiveProperty) break;
            return inheriting(leadingClocks(inst->body), blockClock(*inst));
        }
        case K::SequenceConcat: {
            const auto& first = e.as<ast::SequenceConcatExpr>().elements.front();
            // ##[m:n] R is 1[*m:n] ##1 R (F.3.4.2.2).
            if (first.delay.min != 0 || first.delay.max != 0U) break;
            return leadingClocks(*first.sequence);
        }
        case K::SequenceWithMatch: return leadingClocks(e.as<ast::SequenceWithMatchExpr>().expr);
        case K::FirstMatch: return leadingClocks(e.as<ast::FirstMatchAssertionExpr>().seq);
        case K::StrongWeak: return leadingClocks(e.as<ast::StrongWeakAssertionExpr>().expr);
        case K::DisableIff: return leadingClocks(e.as<ast::DisableIffAssertionExpr>().expr);
        case K::Unary: {
            const auto& unary = e.as<ast::UnaryAssertionExpr>();
            if (unary.op != ast::UnaryAssertionOperator::Not) break;
            return leadingClocks(unary.expr);
        }
        case K::Abort: {
            const auto& abort = e.as<ast::AbortAssertionExpr>();
            if (abort.isSync) break;
            return leadingClocks(abort.expr);
        }
        case K::Binary: {
            const auto& binary = e.as<ast::BinaryAssertionExpr>();
            switch (binary.op) {
                case B::Until:
                case B::SUntil:
                case B::UntilWith:
                case B::SUntilWith:
                case B::Throughout: return {std::nullopt};
                case B::OverlappedImplication:
                case B::NonOverlappedImplication:
                case B::OverlappedFollowedBy:
                case B::NonOverlappedFollowedBy: return leadingClocks(binary.left);
                default: {
                    auto both = leadingClocks(binary.left);
                    for (auto& clock : leadingClocks(binary.right))
                        both.push_back(std::move(clock));
                    return both;
                }
            }
        }
        default: break;
    }
    return {std::nullopt};
}

// Of the leaves of a sequence, whatever it is on.
std::vector<std::optional<Lowerer::PropertyClock>>
Lowerer::sequenceClocks(const ast::AssertionExpr& e) const {
    using K = ast::AssertionExprKind;
    using Clocks = std::vector<std::optional<PropertyClock>>;
    const auto joined = [](Clocks clocks, Clocks more) {
        std::ranges::move(more, std::back_inserter(clocks));
        return clocks;
    };
    switch (e.kind) {
        case K::Clocking: {
            const auto& timed = e.as<ast::ClockingAssertionExpr>();
            return inheriting(sequenceClocks(timed.expr), writtenClock(timed));
        }
        case K::Simple: {
            const auto& simple = e.as<ast::SimpleAssertionExpr>();
            const auto* inst = simple.expr.as_if<ast::AssertionInstanceExpression>();
            if (!inst || inst->isRecursiveProperty) break;
            return inheriting(sequenceClocks(inst->body), blockClock(*inst));
        }
        case K::SequenceConcat: {
            Clocks clocks;
            for (const auto& element : e.as<ast::SequenceConcatExpr>().elements)
                clocks = joined(std::move(clocks), sequenceClocks(*element.sequence));
            return clocks;
        }
        case K::SequenceWithMatch: return sequenceClocks(e.as<ast::SequenceWithMatchExpr>().expr);
        case K::FirstMatch: return sequenceClocks(e.as<ast::FirstMatchAssertionExpr>().seq);
        case K::Binary: {
            const auto& binary = e.as<ast::BinaryAssertionExpr>();
            return joined(sequenceClocks(binary.left), sequenceClocks(binary.right));
        }
        default: break;
    }
    return {std::nullopt};
}

bool Lowerer::isSequence(const ast::AssertionExpr& e, const PropertyClock& clock) {
    using B = ast::BinaryAssertionOperator;
    switch (e.kind) {
        case ast::AssertionExprKind::Simple: {
            const auto& simple = e.as<ast::SimpleAssertionExpr>();
            const auto* inst = simple.expr.as_if<ast::AssertionInstanceExpression>();
            return !inst || isSequence(inst->body, blockClock(*inst).value_or(clock));
        }
        case ast::AssertionExprKind::SequenceConcat:
        case ast::AssertionExprKind::SequenceWithMatch:
        case ast::AssertionExprKind::FirstMatch: return true;
        case ast::AssertionExprKind::Clocking: {
            const auto& timed = e.as<ast::ClockingAssertionExpr>();
            return isSequence(timed.expr, writtenClock(timed).value_or(clock));
        }
        case ast::AssertionExprKind::Binary: break;
        default: return false;
    }
    const auto& binary = e.as<ast::BinaryAssertionExpr>();
    if (binary.op == B::Intersect || binary.op == B::Throughout || binary.op == B::Within)
        return true;
    if ((binary.op != B::And && binary.op != B::Or) || !isSequence(binary.left, clock) ||
        !isSequence(binary.right, clock))
        return false;
    // Only sequences on one clock join in a sequence (16.13.1): with more, the
    // operator is that of properties (16.13.3).
    const auto leaves = sequenceClocks(e);
    const auto first = leaves.front().value_or(clock);
    return std::ranges::all_of(leaves, [&](const auto& leaf) {
        return (!leaf && !leaves.front()) || sameClock(leaf.value_or(clock), first);
    });
}

std::optional<Lowerer::PropertyClock> Lowerer::clockAfter(const ast::AssertionExpr& e) const {
    // No clock flows out of parentheses, or out of a named instance.
    using S = slang::syntax::SyntaxKind;
    if (e.syntax && (e.syntax->kind == S::ParenthesizedSequenceExpr ||
                     e.syntax->kind == S::ParenthesizedPropertyExpr))
        return {};
    if (const auto* timed = e.as_if<ast::ClockingAssertionExpr>()) {
        auto inner = clockAfter(timed->expr);
        return inner ? inner : writtenClock(*timed);
    }
    if (const auto* concat = e.as_if<ast::SequenceConcatExpr>())
        return clockAfter(*concat->elements.back().sequence);
    return {};
}

sir::Operand Lowerer::lowerProperty(const PropertyStatement& statement, Captures* captures) {
    const auto sl = statement.at;
    const auto kind = statement.kind;
    const bool coverSequence = kind == ast::AssertionKind::CoverSequence;
    const bool cover = kind == ast::AssertionKind::CoverProperty || coverSequence;
    const bool detects = statement.use == PropertyUse::Detect;
    const bool waits = statement.use == PropertyUse::Expect;
    const auto where = [&](const ast::AssertionExpr& e) {
        return e.syntax ? e.syntax->sourceRange().start() : sl;
    };

    // The clock and disable: written at the top of the property, inside a
    // named property, or taken from the scope's defaults (14.12, 16.15).
    const ast::AssertionExpr* expr = &statement.property;
    PropertyClock clock;
    const auto clocked = [&] { return clock.timing != nullptr || clock.block != nullptr; };
    const auto unwritten = [&] {
        return clockFrom(statement.around, statement.use != PropertyUse::Static);
    };
    const ast::Expression* disableCondition = nullptr;
    bool disables = false;
    // Named properties around the clock or disable whose locals the property
    // declares (16.10).
    std::vector<const ast::AssertionInstanceExpression*> peeled;
    for (;;) {
        if (const auto* timed = expr->as_if<ast::ClockingAssertionExpr>()) {
            // One inside another takes its place (16.13.3). That of a checker's
            // formal is the clock of the instance's place (eventTerms).
            if (const auto written = writtenClock(*timed))
                clock = *written;
            else if (!clocked())
                clock = unwritten();
            if (!clocked()) unsupported(where(*expr), "$inferred_clock without a clock");
            expr = &timed->expr;
        } else if (const auto* guard = expr->as_if<ast::DisableIffAssertionExpr>()) {
            if (disables) unsupported(where(*expr), "a second disable iff");
            disables = true;
            disableCondition = isInferredDisable(guard->condition)
                                   ? inferredDisable(guard->condition)
                                   : &guard->condition;
            expr = &guard->expr;
        } else if (const auto* simple = expr->as_if<ast::SimpleAssertionExpr>();
                   simple && !simple->repetition &&
                   simple->expr.kind == ast::ExpressionKind::AssertionInstance) {
            const auto& inst = simple->expr.as<ast::AssertionInstanceExpression>();
            // What a clocking block declares has the block's event as its
            // clock (14.3); slang reports another clock around it (16.16).
            if (const auto declared = blockClock(inst)) clock = *declared;
            if (!opensProperty(inst.body)) break;
            peeled.push_back(&inst);
            expr = &inst.body;
        } else {
            break;
        }
    }
    if (!clocked()) clock = unwritten();
    // The default is for concurrent assertions, which an expect and a sequence
    // in an event control are not (16.15).
    const auto* scope = evalSymbol_ ? evalSymbol_->getParentScope() : nullptr;
    if (!disables && !detects && !waits) disableCondition = disableAt(scope);
    // The clocks, each at its place in the program. The leading one, at whose
    // ticks the attempts begin, is the first (16.16.1); slang has checked that
    // it is unique.
    std::deque<PropertyClock> clocks;
    std::vector<std::pair<sir::Operand, std::string_view>> clockOperands;
    const auto clockPlace = [&](PropertyClock wanted) {
        for (std::uint32_t i = 0; i < clocks.size(); ++i)
            if (sameClock(clocks[i], wanted)) return i;
        if (clocks.size() == sir::kPropertyMaxClocks)
            unsupported(sl, "more than " + std::to_string(sir::kPropertyMaxClocks) +
                                " clocks in one property");
        wanted.at = wanted.timing != nullptr && wanted.timing->sourceRange.start().valid()
                        ? wanted.timing->sourceRange.start()
                        : sl;
        clocks.push_back(std::move(wanted));
        clockOperands.push_back(propertyClockOperands(clocks.back(), true));
        return static_cast<std::uint32_t>(clocks.size() - 1);
    };
    {
        const auto leading = leadingClocks(*expr).front();
        if (!leading && !clocked()) unsupported(sl, "a concurrent property without a clock");
        clockPlace(leading ? *leading : clock);
    }
    propertyClock_ = &clocks.front();
    struct ClearClock {
        Lowerer& lowerer;
        ~ClearClock() {
            lowerer.propertyClock_ = nullptr;
            lowerer.assertionLocals_.clear();
            lowerer.sequenceMethods_.clear();
            lowerer.capturedCasts_.clear();
        }
    } clearClock{*this};
    // The place of the clock that flows to the part being lowered.
    std::uint32_t flowing = clocked() ? clockPlace(clock) : 0;
    propertyClock_ = &clocks.front();
    // The hidden slots of the local variables (16.10), of the end points of
    // sequence methods (16.13.6) and of captured values, after the guards
    // and items.
    std::vector<sir::SlotId> locals;
    const auto newLocal = [&](const sir::Type& type, const ast::Symbol* var) {
        if (locals.size() >= sir::kPropertyMaxLocals)
            unsupported(sl, "more than " + std::to_string(sir::kPropertyMaxLocals) +
                                " local variables and sequence methods in one property");
        const auto id = static_cast<sir::SlotId>(design_.slots.size());
        sir::Slot storage;
        storage.name = "$local." + std::to_string(id.index());
        storage.type = type;
        storage.instance = instance_;
        design_.slots.push_back(std::move(storage));
        if (var) assertionLocals_[var] = id;
        locals.push_back(id);
        return static_cast<std::uint32_t>(locals.size() - 1);
    };
    // The one place that turns an automatic variable or a const cast into a
    // value of the instance, before anything that reads it is lowered.
    const auto capture = [&](const auto& root) {
        if (!captures) return;
        const auto add = [&](const ast::Expression& e, const ast::Symbol* var) {
            const auto at = e.sourceRange.start();
            if (!keepsLocally(*e.type))
                unsupported(at, "a value of this type kept by a procedural assertion");
            const auto local = newLocal(typeOf(*e.type, at), var);
            captures->values.push_back({&e, locals[local], local});
            return locals[local];
        };
        auto visitor = ast::makeVisitor([&](auto& v, const auto& node) {
            using T = std::remove_cvref_t<decltype(node)>;
            if constexpr (std::is_same_v<T, ast::ConversionExpression>) {
                if (node.isConstCast && !constantValue(node)) {
                    if (capturedCasts_.contains(&node)) return;
                    const auto same = std::ranges::find_if(captures->values, [&](const auto& c) {
                        return c.value->isEquivalentTo(node);
                    });
                    const auto slot =
                        same != captures->values.end() ? same->slot : add(node, nullptr);
                    capturedCasts_[&node] = slot;
                    return;
                }
            }
            if constexpr (std::is_same_v<T, ast::NamedValueExpression>) {
                if (!assertionLocals_.contains(&node.symbol) &&
                    captures->procedure->frameVars.contains(&node.symbol))
                    add(node, &node.symbol);
            }
            v.visitDefault(node);
        });
        root.visit(visitor);
    };
    auto disable = sir::Operand::str("none");
    if (disableCondition) {
        // The condition is read as it is now (16.12), when a variable of the
        // procedure may be gone.
        if (captures) {
            const auto before = captures->values.size();
            capture(*disableCondition);
            if (captures->values.size() != before)
                unsupported(captures->values.back().value->sourceRange.start(),
                            "a disable condition that reads a value of the procedure");
        }
        bindSampleReads(*disableCondition, std::nullopt, nullptr, true);
        disable = sir::Operand::subroutine(guardOf(*disableCondition, "disable", sl));
    }
    for (const auto* action : {statement.ifTrue, statement.ifFalse})
        if (action) capture(*action);
    // Its site for the assertion control tasks (20.11), whose label is the
    // block's name.
    const bool assume = kind == ast::AssertionKind::Assume;
    std::optional<Val> site;
    const auto index = static_cast<std::uint32_t>(design_.assertionSites.size());
    if (waits)
        site = assertionSite(16, 0, statement.label);
    else if (!detects)
        site = assertionSite(1, cover ? 2 : assume ? 4 : 1, statement.label);
    if (statement.written && assertionCoverage_) coverAssertion(*statement.written, index);
    const auto directive = [&]() -> std::string {
        if (waits) return "expect";
        if (detects) return "detect";
        const std::string word = cover ? "cover" : assume ? "assume" : "assert";
        return statement.use == PropertyUse::Queued ? "queued " + word : word;
    };
    const auto none = sir::Operand::str("none");
    std::vector<sir::Operand> operands{
        sir::Operand::str("$assert.property"),
        clockOperands.front().first,
        sir::Operand::str(std::string(clockOperands.front().second)),
        sir::Operand::str(directive()),
        sir::Operand::str(""),
        disable,
        waits     ? none
        : detects ? sir::Operand::slot(statement.event)
                  : propertyAction(statement.ifTrue, false, sl),
        waits || detects ? none : propertyAction(statement.ifFalse, !cover, sl)};

    // With a function of the next global tick (16.9.4) every step waits for
    // that tick, and the operands read the samples kept for it.
    const auto* future = futureFunction(statement.property);
    if (future != nullptr && (waits || detects))
        unsupported(future->sourceRange.start(),
                    waits ? "a function of the next global tick in an expect"
                          : "a function of the next global tick in the sequence of an event");
    std::map<sir::SlotId, sir::SlotId> kept;

    // The detectors of the sequence methods, those they read first.
    std::vector<std::string> detectors;
    std::function<void(const ast::Expression&)> detectMethods;
    bool inDetector = false;

    // What each guard tests, for VPI.
    std::vector<const ast::Expression*> tested;

    // Each Boolean leaf is a predicate guard over Preponed samples (16.5.1);
    // an item of a local variable is a guard of its value.
    const auto guardOver = [&](std::span<const ast::Expression* const> reads,
                               slang::SourceLocation at, const std::function<Val()>& value,
                               sir::Type type = sir::u4(1),
                               sir::SubroutineKind kind = sir::SubroutineKind::Guard) {
        for (const auto* e : reads) {
            capture(*e);
            detectMethods(*e);
        }
        SampleReads bound;
        struct Restore {
            Lowerer& lowerer;
            const SampleReads* reads;
            std::map<sir::SlotId, sir::SlotId>* kept;
            ~Restore() {
                lowerer.sampleReads_ = reads;
                lowerer.keptSamples_ = kept;
            }
        } restore{*this, sampleReads_, keptSamples_};
        keptSamples_ = future ? &kept : nullptr;
        for (const auto* e : reads)
            bindSampleReads(*e, std::nullopt, &bound, true);
        sampleReads_ = &bound;
        operands.push_back(
            sir::Operand::subroutine(waiterWith(kind, type, "property", at, false, value)));
        tested.resize(operands.size() - 8);
        tested.back() = kind == sir::SubroutineKind::Guard ? reads.back() : nullptr;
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
            const Val x = coerce(soughtExpr(c.expr), ct, at);
            std::optional<Val> any;
            for (const auto* e : group.expressions) {
                const auto isl = e->sourceRange.start();
                const Val eq =
                    emit(sir::Op::Ceq, sir::u2(1), {x.op, coerce(soughtExpr(*e), ct, isl).op}, isl);
                any = any ? emit(sir::Op::Or, sir::u2(1), {any->op, eq.op}, isl) : eq;
            }
            return *any;
        });
    };
    // The program of a part on the clock that flows to it (16.13.3).
    const auto onClock = [&](std::uint32_t place, const auto& text) -> std::string {
        if (place == flowing) return text();
        const auto outer = std::exchange(flowing, place);
        propertyClock_ = &clocks[place];
        const std::string part = text();
        flowing = outer;
        propertyClock_ = &clocks[outer];
        return programForm({"clk", std::to_string(place), part});
    };
    const auto placeOf = [&](const std::optional<PropertyClock>& written) {
        return written ? clockPlace(*written) : flowing;
    };
    const char* strength = cover ? "strong" : "weak";  // 16.12.2
    std::optional<slang::SourceLocation> asyncAbort;   // 16.12.14

    // Local variables (16.10, F.4.3). An item (1, v = e) is a sequence of
    // length one; items attached to a sequence follow it fused (##0).
    const auto fuse = [](const std::string& a, const std::string& b) {
        return a.empty() ? b : "(delay 0 0 " + a + " " + b + ")";
    };
    const auto localIndex = [&](const ast::Symbol* sym, slang::SourceLocation at) {
        const auto it = sym ? assertionLocals_.find(sym) : assertionLocals_.end();
        if (it == assertionLocals_.end())
            unsupported(at, "a match item that assigns anything but a local variable");
        return static_cast<std::uint32_t>(std::ranges::find(locals, it->second) - locals.begin());
    };
    const auto assignWord = [&](std::uint32_t local, std::span<const ast::Expression* const> reads,
                                slang::SourceLocation at, const std::function<Val()>& value) {
        const auto k = guardOver(reads, at, value, design_.slot(locals[local]).type,
                                 sir::SubroutineKind::Watch);
        return "(assign " + k + " " + std::to_string(local) + ")";
    };
    const auto initItem = [&](std::uint32_t local, const ast::Expression& value) {
        const ast::Expression* const reads[] = {&value};
        const auto at = value.sourceRange.start();
        const auto type = design_.slot(locals[local]).type;
        return assignWord(local, reads, at, [&] { return coerce(lowerExpr(value), type, at); });
    };
    // An item that gives `value` to `target`, a local or a part of one, which
    // leaves the rest of the local as it is (16.10).
    const auto changeItem = [&](const ast::Expression& target, const ast::Expression& reads,
                                slang::SourceLocation at, const std::function<Val()>& value) {
        const auto local = localIndex(selectedVariable(target), at);
        const auto slot = locals[local];
        const auto type = design_.slot(slot).type;
        const ast::Expression* const all[] = {&target, &reads};
        return assignWord(local, all, at, [&] {
            const Place place = Lowerer::placeOf(target, at);
            Val part = coerce(value(), place.type, at);
            if (place.kind == Place::Kind::Slot) return part;
            noteRead({slot});
            const auto old = emit(sir::Op::Load, type, {sir::Operand::slot(slot)}, at);
            return replacedBits(place, old, part, at);
        });
    };
    // A match item: an assignment, an increment or decrement of a local, or
    // a subroutine call (16.10, 16.11).
    const auto matchItem = [&](const ast::Expression& item) -> std::string {
        const auto at = item.sourceRange.start();
        if (const auto* a = item.as_if<ast::AssignmentExpression>()) {
            if (a->isNonBlocking() || a->timingControl)
                unsupported(at, "a match item that is not a blocking assignment");
            return changeItem(a->left(), a->right(), at, [&] {
                if (!a->isCompound()) return lowerExpr(a->right());
                // slang gives the right side of v op= e as <v> op e.
                b_.lvalueRefs.push_back(lowerExpr(a->left()));
                const Val v = lowerExpr(a->right());
                b_.lvalueRefs.pop_back();
                return v;
            });
        }
        if (const auto* u = item.as_if<ast::UnaryExpression>()) {
            using U = ast::UnaryOperator;
            const bool up = u->op == U::Preincrement || u->op == U::Postincrement;
            if (up || u->op == U::Predecrement || u->op == U::Postdecrement)
                return changeItem(u->operand(), u->operand(), at, [&] {
                    const Val v = lowerExpr(u->operand());
                    const Val one = coerce(constant(sir::s2(32), 1), v.type, at);
                    return emit(up ? sir::Op::Add : sir::Op::Sub, v.type, {v.op, one.op}, at);
                });
        }
        if (const auto* call = item.as_if<ast::CallExpression>()) {
            if (inDetector)
                unsupported(at, "a subroutine call in a sequence whose end point is read");
            SampleReads bound;
            const auto passed = call->arguments();
            for (std::size_t i = 0; i < passed.size(); ++i) {
                // The object of a method is the variable itself (7.10.2).
                if (!passedByValue(*call, i)) continue;
                detectMethods(*passed[i]);
                bindSampleReads(*passed[i], std::nullopt, &bound, true);
            }
            struct Restore {
                const SampleReads*& context;
                const SampleReads* saved;
                ~Restore() { context = saved; }
            } restore{sampleReads_, std::exchange(sampleReads_, &bound)};
            operands.push_back(matchItemCall(*call, at));
            return "(call " + std::to_string(operands.size() - 9) + ")";
        }
        unsupported(at, "this sequence match item");
    };
    // They run at the tick at which the sequence ends, whatever its clocks.
    const auto withItems = [&](std::string sequence, const ast::AssertionExpr& of,
                               std::span<const ast::Expression* const> items) {
        const auto place = placeOf(sequenceClocks(of).back());
        for (const auto* item : items)
            sequence = fuse(sequence, onClock(place, [&] { return matchItem(*item); }));
        return sequence;
    };
    // The locals of a named instance, consecutive, and the items of its
    // local formal arguments and declaration assignments, in that order
    // (F.4.1, F.4.3).
    //
    // The items run at the first tick of the instance's semantic leading clock
    // (16.10): for each of these clocks, their program on it.
    using Items = std::map<std::uint32_t, std::string>;
    using Values = std::vector<std::pair<std::uint32_t, const ast::Expression*>>;
    struct InstanceLocals {
        std::size_t first = 0, end = 0;
        Values formals, declared;
    };
    const auto withMore = [&](Items items, const Items& more) {
        for (const auto& [place, text] : more) {
            auto& all = items[place];
            all = fuse(all, text);
        }
        return items;
    };
    // They go before a sequence, or a property that begins at one tick.
    const auto itemsBefore = [&](const Items& items, const ast::AssertionExpr& e) -> std::string {
        const auto place = placeOf(leadingClocks(e).front());
        const auto it = items.find(place);
        if (it == items.end()) return {};
        return onClock(place, [&] { return it->second; });
    };
    const auto actualOf = [&](const ast::AssertionInstanceExpression& inst,
                              const ast::AssertionPortSymbol& formal) -> const ast::Expression& {
        for (const auto& [port, arg] : inst.arguments)
            if (port == &formal)
                if (const auto* e = std::get_if<const ast::Expression*>(&arg)) return **e;
        unsupported(inst.sourceRange.start(), "a local variable argument without a value");
    };
    const auto instanceLocals = [&](const ast::AssertionInstanceExpression& inst) {
        const auto at = inst.sourceRange.start();
        InstanceLocals out;
        out.first = locals.size();
        const auto declare = [&](const ast::LocalAssertionVarSymbol& var) {
            const auto& type = var.getType();
            if (!keepsLocally(type)) unsupported(at, "an assertion local variable of this type");
            const auto storage = typeOf(type, at);
            if (foreignEnabled_ && inst.symbol.kind == ast::SymbolKind::Property &&
                !var.name.empty()) {
                sir::ForeignObject row;
                row.scope = inst.symbol.getHierarchicalPath();
                row.leafName = var.name;
                row.name = row.scope + "." + row.leafName;
                if (reflected(row.name) == nullptr) {
                    row.automatic = true;
                    row.scale = timeScale();
                    row.location = loc(var.location);
                    using V = sir::ForeignVariableKind;
                    const bool narrow = storage.kind == sir::TypeKind::ShortReal;
                    row.left = sir::isIntegral(storage) ? storage.width - 1 : narrow ? 31 : 63;
                    row.variable = !sir::isIntegral(storage)   ? (narrow ? V::ShortReal : V::Real)
                                   : sir::isFourState(storage) ? V::Logic
                                                               : V::Bit;
                    if (type.getCanonicalType().kind == ast::SymbolKind::PredefinedIntegerType &&
                        type.getCanonicalType().as<ast::PredefinedIntegerType>().integerKind ==
                            ast::PredefinedIntegerType::Int) {
                        row.variable = sir::ForeignVariableKind::Int;
                        row.integer = true;
                    }
                    reflect(std::move(row));
                }
            }
            return newLocal(storage, &var);
        };
        for (const auto* var : inst.localVars) {
            if (!var->formalPort) continue;
            const auto local = declare(*var);
            // An output begins without a value (16.8.2).
            if (var->formalPort->direction != ast::ArgumentDirection::Out)
                out.formals.emplace_back(local, &actualOf(inst, *var->formalPort));
        }
        for (const auto* var : inst.localVars) {
            if (var->formalPort) continue;
            const auto local = declare(*var);
            if (const auto* init = var->getInitializer()) out.declared.emplace_back(local, init);
        }
        out.end = locals.size();
        return out;
    };
    const auto itemsOf = [&](const Values& values, const ast::AssertionExpr& body) {
        Items items;
        if (values.empty()) return items;
        for (const auto& leading : leadingClocks(body)) {
            auto& text = items[placeOf(leading)];
            if (!text.empty()) continue;
            onClock(placeOf(leading), [&] {
                for (const auto& [local, value] : values)
                    text = fuse(text, initItem(local, *value));
                return text;
            });
        }
        return items;
    };
    const auto allItems = [&](const InstanceLocals& own, const ast::AssertionExpr& body) {
        auto values = own.formals;
        values.insert(values.end(), own.declared.begin(), own.declared.end());
        return itemsOf(values, body);
    };
    const auto placeOfLocal = [&](const ast::LocalAssertionVarSymbol& var) {
        const auto at = std::ranges::find(locals, assertionLocals_.at(&var));
        return static_cast<std::uint32_t>(at - locals.begin());
    };
    // The value of one local assigned to another.
    const auto copyItem = [&](std::uint32_t from, std::uint32_t to, slang::SourceLocation at) {
        const auto type = design_.slot(locals[from]).type;
        return assignWord(to, {}, at, [&] {
            noteRead({locals[from]});
            const auto value = emit(sir::Op::Load, type, {sir::Operand::slot(locals[from])}, at);
            return coerce(value, design_.slot(locals[to]).type, at);
        });
    };
    // The formals of a direction other than input give their values to the
    // locals of the caller at each match (16.8.2).
    const auto withOutputs = [&](const ast::AssertionInstanceExpression& inst, std::string body) {
        const auto at = inst.sourceRange.start();
        const auto isOutput = [](const auto* var) {
            return var->formalPort && var->formalPort->direction != ast::ArgumentDirection::In;
        };
        if (std::ranges::none_of(inst.localVars, isOutput)) return body;
        return fuse(
            body, onClock(placeOf(sequenceClocks(inst.body).back()), [&] {
                std::string items;
                for (const auto* var : inst.localVars | std::views::filter(isOutput))
                    items =
                        fuse(items,
                             copyItem(placeOfLocal(*var),
                                      localIndex(namedSymbol(actualOf(inst, *var->formalPort)), at),
                                      at));
                return items;
            }));
    };
    const auto admitsEmpty = [](const ast::AssertionExpr& s) {
        return s.checkNondegeneracy().status.has(ast::NondegeneracyStatus::AdmitsEmpty);
    };
    // An instance of a property, begun after the items (below).
    std::function<std::string(const ast::AssertionInstanceExpression&, const Items&)>
        propertyInstance;
    // Declaration assignments of a property pushed down to where they run
    // (F.4.3, push).
    const auto pushInto = [&](const auto& self, const auto& push, const ast::AssertionExpr& e,
                              const Items& items) -> std::string {
        if (items.empty()) return self(self, e, true);
        if (isSequence(e, *propertyClock_)) {
            const auto first = itemsBefore(items, e);
            return std::string("(") + strength + " " + fuse(first, self(self, e, false)) + ")";
        }
        using K = ast::AssertionExprKind;
        using B = ast::BinaryAssertionOperator;
        switch (e.kind) {
            case K::Clocking: {
                const auto& nested = e.as<ast::ClockingAssertionExpr>();
                return onClock(placeOf(writtenClock(nested)),
                               [&] { return push(self, push, nested.expr, items); });
            }
            case K::Simple: {
                const auto& simple = e.as<ast::SimpleAssertionExpr>();
                const auto* inst = simple.expr.as_if<ast::AssertionInstanceExpression>();
                if (!inst || simple.repetition) break;
                if (inst->symbol.kind == ast::SymbolKind::Property)
                    return propertyInstance(*inst, items);
                return push(self, push, inst->body, items);
            }
            case K::Binary: {
                const auto& b = e.as<ast::BinaryAssertionExpr>();
                switch (b.op) {
                    case B::OverlappedImplication:
                    case B::NonOverlappedImplication: {
                        const bool overlapped = b.op == B::OverlappedImplication;
                        if (!overlapped && admitsEmpty(b.left)) break;
                        // Operands in source order: they number guards and
                        // locals (SIR_SPEC 1, NFR-6), and the operands of + are
                        // unsequenced.
                        const auto first = itemsBefore(items, b.left);
                        const auto left = fuse(first, self(self, b.left, false));
                        const auto right = onClock(placeOf(clockAfter(b.left)),
                                                   [&] { return self(self, b.right, true); });
                        return (overlapped ? "(ovl " : "(novl ") + left + " " + right + ")";
                    }
                    case B::And:
                    case B::Or: {
                        const auto left = push(self, push, b.left, items);
                        const auto right = push(self, push, b.right, items);
                        return (b.op == B::And ? "(pand " : "(por ") + left + " " + right + ")";
                    }
                    default: break;
                }
                break;
            }
            case K::Unary: {
                const auto& unary = e.as<ast::UnaryAssertionExpr>();
                if (unary.op == ast::UnaryAssertionOperator::Not)
                    return "(not " + push(self, push, unary.expr, items) + ")";
                break;
            }
            case K::Conditional: {
                const auto first = itemsBefore(items, e);
                return "(ovl " + first + " " + self(self, e, true) + ")";
            }
            default: break;
        }
        unsupported(where(e), "a local variable declaration assignment in this property form");
    };

    // A sequence method read as a whole Boolean of a sequence, of an instance
    // with a local variable as an entire actual argument: the locals that
    // flow out of the instance flow out of the method (16.10), so it reads
    // the matches of its detector instead of their end point.
    const auto flowingMethod = [&](const ast::Expression& e) -> std::optional<std::string> {
        const auto* call = e.as_if<ast::CallExpression>();
        if (!call || !call->isSystemCall() || call->arguments().empty()) return std::nullopt;
        const auto name = call->getSubroutineName();
        if (name != "triggered" && name != "matched") return std::nullopt;
        const auto* inst = call->arguments()[0]->as_if<ast::AssertionInstanceExpression>();
        if (!inst) return std::nullopt;
        bool local = false;
        for (const auto& [formal, argument] : inst->arguments) {
            const auto* actual = std::get_if<const ast::Expression*>(&argument);
            const auto* named =
                actual && *actual ? (*actual)->as_if<ast::NamedValueExpression>() : nullptr;
            local = local || (named && named->symbol.kind == ast::SymbolKind::LocalAssertionVar);
        }
        if (!local) return std::nullopt;
        detectMethods(e);
        const auto at = std::ranges::find(locals, sequenceMethods_.at({call, propertyClock_}));
        return "(ends " + std::to_string(at - locals.begin()) + ")";
    };

    // A named instance (F.4.1). With local variables, a sequence instance
    // scopes them and begins with its items; a property instance declares
    // them once per attempt and pushes its items down (F.4.3).
    const auto instanceText = [&](const auto& self, const ast::AssertionInstanceExpression& inst,
                                  bool property) -> std::string {
        if (inst.symbol.kind == ast::SymbolKind::Property &&
            (inst.isRecursiveProperty || !isSequence(inst.body, *propertyClock_)))
            return propertyInstance(inst, {});
        return onClock(placeOf(blockClock(inst)), [&]() -> std::string {
            if (inst.localVars.empty()) return self(self, inst.body, property);
            const auto own = instanceLocals(inst);
            const auto first = itemsBefore(allItems(own, inst.body), inst.body);
            auto body = self(self, inst.body, false);
            body = withOutputs(inst, std::move(body));
            if (!first.empty()) {
                body = fuse(first, body);
                if (admitsEmpty(inst.body)) body = "(or " + body + " (rep 0 0 true))";
            }
            if (own.end > own.first)
                body = "(scope " + std::to_string(own.first) + " " + std::to_string(own.end - 1) +
                       " " + body + ")";
            return property ? std::string("(") + strength + " " + body + ")" : body;
        });
    };

    // The program in prefix form, one word per operator (16.9, 16.12).
    // GCC 13 has no explicit object parameter: the lambda takes itself.
    const auto lower = [&](const auto& self, const ast::AssertionExpr& e,
                           bool property) -> std::string {
        checkStack(where(e));
        if (property && isSequence(e, *propertyClock_))
            return std::string("(") + strength + " " + self(self, e, false) + ")";
        using K = ast::AssertionExprKind;
        using B = ast::BinaryAssertionOperator;
        using U = ast::UnaryAssertionOperator;
        switch (e.kind) {
            case K::Simple: {
                const auto& simple = e.as<ast::SimpleAssertionExpr>();
                const auto* inst = simple.expr.as_if<ast::AssertionInstanceExpression>();
                const auto boolean = [&] {
                    if (auto ends = flowingMethod(simple.expr)) return *std::move(ends);
                    return "(b " + predicate(simple.expr) + ")";
                };
                if (!simple.repetition) {
                    if (inst) return instanceText(self, *inst, property);
                    return boolean();
                }
                const auto& rep = *simple.repetition;
                if (rep.kind == ast::SequenceRepetition::Consecutive) {
                    const auto operand = inst ? instanceText(self, *inst, false) : boolean();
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
                        acc = none
                                  ? operand
                                  : programForm({"delay 1 1",
                                                 programForm({"rep", range(element.delay), "true"}),
                                                 operand});
                    else
                        acc = programForm({"delay", range(element.delay), acc, operand});
                }
                return acc;
            }
            case K::SequenceWithMatch: {
                const auto& with = e.as<ast::SequenceWithMatchExpr>();
                auto inner = withItems(self(self, with.expr, false), with.expr, with.matchItems);
                if (!with.repetition) return inner;
                if (with.repetition->kind != ast::SequenceRepetition::Consecutive)
                    unsupported(where(e), "goto or nonconsecutive repetition of a sequence");
                return "(rep " + range(with.repetition->range) + " " + inner + ")";
            }
            case K::FirstMatch: {
                const auto& first = e.as<ast::FirstMatchAssertionExpr>();
                return "(first " +
                       withItems(self(self, first.seq, false), first.seq, first.matchItems) + ")";
            }
            case K::Clocking: {
                const auto& nested = e.as<ast::ClockingAssertionExpr>();
                return onClock(placeOf(writtenClock(nested)),
                               [&] { return self(self, nested.expr, property); });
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
                    // Left before right, as in pushInto.
                    const auto left = self(self, binary.left, leftProperty);
                    const auto right = self(self, binary.right, rightProperty);
                    return std::string("(") + word + " " + left + " " + right + ")";
                };
                // The clock of the left operand flows on to the right one.
                const auto linear = [&](const char* word) {
                    const auto left = self(self, binary.left, false);
                    const auto right = onClock(placeOf(clockAfter(binary.left)),
                                               [&] { return self(self, binary.right, true); });
                    return programForm({word, left, right});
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
                        const auto guard = predicate(left->expr);
                        return "(thru " + guard + " " + self(self, binary.right, false) + ")";
                    }
                    case B::Iff: return words("iff", true, true);
                    case B::Implies: return words("implies", true, true);
                    case B::Until: return words("until", true, true);
                    case B::SUntil: return words("suntil", true, true);
                    case B::UntilWith: return words("untilw", true, true);
                    case B::SUntilWith: return words("suntilw", true, true);
                    case B::OverlappedImplication: return linear("ovl");
                    case B::NonOverlappedImplication: return linear("novl");
                    case B::OverlappedFollowedBy: return linear("fol");
                    case B::NonOverlappedFollowedBy: return linear("nfol");
                }
                break;
            }
            case K::Abort: {
                const auto& abort = e.as<ast::AbortAssertionExpr>();
                if (!abort.isSync) {
                    asyncAbort = where(e);
                    if (future != nullptr)
                        unsupported(where(e), "asynchronous accept_on or reject_on beside a "
                                              "function of the next global tick");
                }
                const auto guard = predicate(abort.condition);
                const bool accept = abort.action == ast::AbortAssertionExpr::Accept;
                const char* word = abort.isSync ? (accept ? "accept" : "reject")
                                                : (accept ? "aaccept" : "areject");
                return programForm({word, guard, self(self, abort.expr, true)});
            }
            case K::Conditional: {
                const auto& cond = e.as<ast::ConditionalAssertionExpr>();
                const auto k = predicate(cond.condition);
                if (!cond.elseExpr) return "(if " + k + " " + self(self, cond.ifExpr, true) + ")";
                const auto then = self(self, cond.ifExpr, true);
                return "(ifelse " + k + " " + then + " " + self(self, *cond.elseExpr, true) + ")";
            }
            case K::Case: {
                // Nested if-else in the order of the items; without a
                // default, no match is a vacuous success (16.12.16).
                const auto& c = e.as<ast::CaseAssertionExpr>();
                // Guards and bodies in the order of the source: they number the
                // guards (SIR_SPEC 1, NFR-6).
                std::vector<std::pair<std::string, std::string>> parts;
                for (const auto& group : c.items) {
                    auto guard = caseMatch(c, group);
                    parts.emplace_back(std::move(guard), self(self, *group.body, true));
                }
                std::string tail = c.defaultCase ? self(self, *c.defaultCase, true) : std::string();
                for (const auto& [guard, body] : parts | std::views::reverse)
                    tail = tail.empty() ? programForm({"if", guard, body})
                                        : programForm({"ifelse", guard, body, tail});
                if (tail.empty()) unsupported(where(e), "an empty case property");
                return tail;
            }
            case K::DisableIff: unsupported(where(e), "a nested disable iff");
            default: break;
        }
        unsupported(where(e), "this property form");
    };
    // The instances of properties around the place being lowered, the
    // outermost first. An instance inside of the same property with the same
    // arguments begins it again (16.12.17, F.7): it is `rec` of that `prop`.
    using Actual = ast::AssertionInstanceExpression::ActualArg;
    struct Expansion {
        const ast::AssertionInstanceExpression* inst;
        std::vector<Actual> actuals;  ///< Of its formals, except the local variables.
        std::uint32_t place;          ///< The clock that flows to it.
        std::optional<std::uint32_t> number;
    };
    std::vector<Expansion> around;
    std::uint32_t recursive = 0;
    // An actual argument without what a reference to its formal adds: the
    // instance that stands for the formal, and a cast to its type.
    const auto bare = [](Actual actual, const ast::Type& formal) {
        while (true) {
            if (const auto* e = std::get_if<const ast::Expression*>(&actual)) {
                if (const auto* cast = (*e)->as_if<ast::ConversionExpression>();
                    cast && (cast->type->isMatching(*cast->operand().type) ||
                             cast->type->isMatching(formal))) {
                    actual = &cast->operand();
                    continue;
                }
                if (const auto* inst = (*e)->as_if<ast::AssertionInstanceExpression>();
                    inst && inst->symbol.kind == ast::SymbolKind::AssertionPort) {
                    actual = &inst->body;
                    continue;
                }
            } else if (const auto* a = std::get_if<const ast::AssertionExpr*>(&actual)) {
                if (const auto* simple = (*a)->as_if<ast::SimpleAssertionExpr>();
                    simple && !simple->repetition) {
                    actual = &simple->expr;
                    continue;
                }
            }
            return actual;
        }
    };
    const auto sameActual = [](const Actual& a, const Actual& b) {
        return a == b || std::visit(
                             [&](const auto* x) {
                                 const auto* y = std::get_if<decltype(x)>(&b);
                                 return y != nullptr && x->isEquivalentTo(**y);
                             },
                             a);
    };
    // slang expands an instance inside its own property once, and leaves the
    // next one without arguments. Those are the arguments of the same call
    // where it is expanded, with the actuals of the property around it in
    // place of its formals (16.12.17, restriction 4).
    const auto actualsOf = [&](const ast::AssertionInstanceExpression& inst) {
        const auto& ports = inst.symbol.as<ast::PropertySymbol>().ports;
        const auto at = inst.sourceRange.start();
        const auto* call = &inst;
        const Expansion* caller = nullptr;
        if (inst.isRecursiveProperty) {
            const ast::AssertionInstanceExpression* expanded = nullptr;
            auto visitor =
                ast::makeVisitor([&](auto& v, const ast::AssertionInstanceExpression& e) {
                    if (e.syntax == inst.syntax && !e.isRecursiveProperty)
                        expanded = &e;
                    else
                        v.visitDefault(e);
                });
            for (const auto& outer : around)
                if (!expanded) outer.inst->body.visit(visitor);
            const slang::syntax::SyntaxNode* text = inst.syntax;
            while (text && text->kind != slang::syntax::SyntaxKind::PropertyDeclaration)
                text = text->parent;
            for (const auto& outer : around)
                if (outer.inst->symbol.getSyntax() == text) caller = &outer;
            if (!expanded || !caller) unsupported(at, "a recursive property instance of this form");
            call = expanded;
        }
        std::vector<Actual> actuals;
        for (const auto* port : ports) {
            if (port->isLocalVar()) {
                if (inst.isRecursiveProperty)
                    unsupported(at, "local variable arguments of a recursive property whose other "
                                    "arguments change");
                continue;
            }
            const Actual* given = nullptr;
            for (const auto& [formal, arg] : call->arguments)
                if (formal == port) given = &arg;
            if (!given) unsupported(at, "a property argument without a value");
            actuals.push_back(bare(*given, port->declaredType.getType()));
            if (!caller) continue;
            const auto* text = std::visit(
                [](const auto* e) -> const slang::syntax::SyntaxNode* { return e->syntax; },
                *given);
            const auto& owner = caller->inst->symbol.as<ast::PropertySymbol>();
            if (port->defaultValueSyntax && isInside(text, port->defaultValueSyntax)) {
                if (!formalsIn(*text, inst.symbol.as<ast::PropertySymbol>()).empty())
                    unsupported(at, "a default argument that reads another argument in a "
                                    "recursive property");
                continue;
            }
            const auto passed = formalsIn(*text, owner);
            if (passed.empty()) continue;
            std::size_t index = 0;
            for (const auto* own : owner.ports) {
                if (own == passed.front()) actuals.back() = caller->actuals[index];
                index += own->isLocalVar() ? 0 : 1;
            }
        }
        return actuals;
    };
    // Whether a property holds an instance of itself.
    const auto beginsAgain = [](const ast::AssertionInstanceExpression& inst) {
        bool found = false;
        auto visitor = ast::makeVisitor([&](auto& v, const ast::AssertionInstanceExpression& e) {
            found = found || &e.symbol == &inst.symbol;
            if (!found) v.visitDefault(e);
        });
        inst.body.visit(visitor);
        return found;
    };
    // The property again, with new values of its local variable arguments: all
    // are computed from the old ones (F.4.1).
    const auto again = [&](Expansion& outer, const ast::AssertionInstanceExpression& inst,
                           const Items& items) {
        if (!outer.number) outer.number = recursive++;
        const auto text = programForm({"rec", std::to_string(*outer.number)});
        const auto at = inst.sourceRange.start();
        const auto place = placeOf(leadingClocks(outer.inst->body).front());
        std::vector<std::pair<std::uint32_t, const ast::Expression*>> values;
        for (const auto* var : outer.inst->localVars) {
            if (!var->formalPort) continue;
            const auto& value = actualOf(inst, *var->formalPort);
            const auto* named = value.as_if<ast::NamedValueExpression>();
            if (!named || &named->symbol != var) values.emplace_back(placeOfLocal(*var), &value);
        }
        std::string first = itemsBefore(items, outer.inst->body);
        if (!values.empty())
            first = fuse(first, onClock(place, [&]() -> std::string {
                             if (values.size() == 1)
                                 return initItem(values[0].first, *values[0].second);
                             const auto begin = locals.size();
                             for (const auto& [local, value] : values)
                                 newLocal(design_.slot(locals[local]).type, nullptr);
                             std::string steps;
                             for (std::size_t i = 0; i < values.size(); ++i)
                                 steps = fuse(steps, initItem(static_cast<std::uint32_t>(begin + i),
                                                              *values[i].second));
                             for (std::size_t i = 0; i < values.size(); ++i)
                                 steps = fuse(steps, copyItem(static_cast<std::uint32_t>(begin + i),
                                                              values[i].first, at));
                             return programForm({"scope", std::to_string(begin),
                                                 std::to_string(begin + values.size() - 1), steps});
                         }));
        return first.empty() ? text : programForm({"ovl", first, text});
    };
    // Lowers an instance with `body`, which takes the items that run before
    // it. The arguments of a property that begins again are assigned outside
    // of what does.
    const auto expand = [&](const ast::AssertionInstanceExpression& inst, const Items& items,
                            const auto& body) -> std::string {
        if (inst.symbol.kind != ast::SymbolKind::Property)
            return body(withMore(items, allItems(instanceLocals(inst), inst.body)));
        auto actuals = actualsOf(inst);
        for (auto& outer : around | std::views::reverse)
            if (&outer.inst->symbol == &inst.symbol && outer.place == flowing &&
                std::ranges::equal(outer.actuals, actuals, sameActual))
                return again(outer, inst, items);
        if (inst.isRecursiveProperty)
            unsupported(inst.sourceRange.start(),
                        "a recursive property with more than two forms of its arguments");
        const auto own = instanceLocals(inst);
        const auto depth = around.size();
        around.push_back({&inst, std::move(actuals), flowing, {}});
        std::string text;
        if (!beginsAgain(inst)) {
            text = body(withMore(items, allItems(own, inst.body)));
        } else {
            const auto first =
                itemsBefore(withMore(items, itemsOf(own.formals, inst.body)), inst.body);
            text = body(itemsOf(own.declared, inst.body));
            if (const auto number = around[depth].number)
                text = programForm({"prop", std::to_string(*number), text});
            if (!first.empty()) text = programForm({"ovl", first, text});
        }
        around.pop_back();
        return text;
    };
    propertyInstance = [&](const ast::AssertionInstanceExpression& inst, const Items& items) {
        return onClock(placeOf(blockClock(inst)), [&] {
            return expand(inst, items, [&](const Items& all) {
                return pushInto(lower, pushInto, inst.body, all);
            });
        });
    };
    // A sequence method reads the end points of a detector of its sequence,
    // lowered before the guard that reads it (16.13.6).
    detectMethods = [&](const ast::Expression& root) {
        std::vector<const ast::CallExpression*> found;
        auto visitor = ast::makeVisitor([&](auto& v, const ast::CallExpression& call) {
            const auto name = call.getSubroutineName();
            if (call.isSystemCall() && (name == "triggered" || name == "matched"))
                found.push_back(&call);
            else
                v.visitDefault(call);
        });
        root.visit(visitor);
        for (const auto* call : found) {
            if (sequenceMethods_.contains({call, propertyClock_})) continue;
            const auto at = call->sourceRange.start();
            const auto* inst =
                call->arguments().empty()
                    ? nullptr
                    : call->arguments()[0]->as_if<ast::AssertionInstanceExpression>();
            if (!inst) unsupported(at, "a sequence method of this operand");
            const bool outer = std::exchange(inDetector, true);
            auto sequence = instanceText(lower, *inst, false);
            inDetector = outer;
            // A detector stands outside the parts of the program. `matched`
            // waits for the clock that reads it (16.13.5).
            const auto place = std::to_string(flowing);
            if (flowing != 0) sequence = programForm({"clk", place, sequence});
            const auto triggered = newLocal(sir::u2(1), nullptr);
            const auto matched = newLocal(sir::u2(1), nullptr);
            sequenceMethods_[{call, propertyClock_}] =
                locals[call->getSubroutineName() == "triggered" ? triggered : matched];
            auto& head =
                detectors.emplace_back(flowing != 0 ? "(detecton " + place + " " : "(detect ");
            for (const auto& part :
                 {std::to_string(triggered), std::to_string(matched), sequence}) {
                head += part;
                head += ' ';
            }
        }
    };
    // The locals of the named properties around the clock or disable.
    propertyClock_ = &clocks[flowing];
    if (coverSequence && !isSequence(*expr, *propertyClock_))
        unsupported(sl, "cover sequence of a property");
    const auto within = [&](const auto& self, std::size_t i, const Items& items) -> std::string {
        if (i < peeled.size())
            return expand(*peeled[i], items,
                          [&](const Items& all) { return self(self, i + 1, all); });
        if (!coverSequence) return pushInto(lower, pushInto, *expr, items);
        const auto first = itemsBefore(items, *expr);
        return fuse(first, lower(lower, *expr, false));
    };
    auto program = within(within, 0, {});
    if (flowing != 0) program = programForm({"clk", std::to_string(flowing), program});
    for (auto it = detectors.rbegin(); it != detectors.rend(); ++it) {
        program.insert(0, *it);
        program += ')';
    }
    operands[4] = sir::Operand::str(program);
    for (const auto local : locals)
        operands.push_back(sir::Operand::slot(local));
    if (site) operands.push_back(site->op);
    // A block updates its clockvars in Observed: only an evaluation that
    // follows the block's event, or a later one, reads the new values.
    for (std::size_t i = 0; i < clocks.size(); ++i) {
        auto& [slot, event] = clockOperands[i];
        if (clocks[i].readsClockvar && event != "event")
            std::tie(slot, event) = propertyClockOperands(clocks[i], false);
        if (i == 0) {
            operands[1] = slot;
            operands[2] = sir::Operand::str(std::string(event));
        } else {
            operands.push_back(slot);
            operands.push_back(sir::Operand::str(std::string(event)));
        }
    }
    if (future != nullptr) {
        const auto at = future->sourceRange.start();
        const auto* global = globalClocking();
        if (global == nullptr) unsupported(at, "global clocking that is not found here");
        operands.push_back(sir::Operand::str("future"));
        operands.push_back(propertyClockOperands({.block = global, .at = at}, false).first);
        for (const auto& [sample, storage] : kept) {
            operands.push_back(sir::Operand::slot(sample));
            operands.push_back(sir::Operand::slot(storage));
        }
    }
    emitVoid(sir::Op::Syscall, std::move(operands), sl);
    if (foreignEnabled_ && site)
        loweredAssertions_[&statement.property].push_back({index, std::move(tested)});
    // An assumption with a const cast or an automatic variable is not one of an
    // assume set, which exists once for the whole run (17.7.2).
    bool single = !captures || captures->values.empty();
    auto casts = ast::makeVisitor([&](auto& v, const ast::ConversionExpression& node) {
        single = single && !node.isConstCast;
        v.visitDefault(node);
    });
    statement.property.visit(casts);
    if (assume && site && single && scope)
        if (const auto* checker = checkerAround(*scope)) {
            auto& row = assumptions_.emplace_back();
            row.checker = instanceIds_.at(checker->parentInstance);
            row.site = site->op;
            if (future != nullptr)
                row.outside = {future->sourceRange.start(), "a function of the next global tick"};
            else if (asyncAbort)
                row.outside = {*asyncAbort, "asynchronous accept_on or reject_on"};
            propertyReads(statement.property,
                          [&](const sir::SlotRange& range) { row.reads.push_back(range); });
        }
    return site ? site->op : sir::Operand{};
}

bool Lowerer::isFreeVariable(const ast::ValueSymbol& v) {
    const auto* variable = v.as_if<ast::VariableSymbol>();
    return variable != nullptr && variable->flags.has(ast::VariableFlags::CheckerFreeVariable);
}

// A free variable without an initial value begins with a random one, also when
// it is const or assigned (17.7.2). The draws are those of $urandom, the least
// significant 32 bits first.
void Lowerer::randomInitial(const ast::VariableSymbol& v, slang::SourceLocation sl) {
    const auto [first, count] = slotsOf(v);
    for (std::uint32_t i = 0; i < count; ++i) {
        const sir::SlotId id{first.index() + i};
        const auto type = design_.slot(id).type;
        const auto dims = design_.slot(id).dims;
        const auto elements = static_cast<std::uint32_t>(sir::elementCount(design_.slot(id)));
        for (std::uint32_t elem = 0; elem < elements; ++elem) {
            std::vector<sir::Operand> words;
            for (std::uint32_t bit = 0; bit < type.width; bit += 32)
                words.push_back(
                    emit(sir::Op::Syscall, sir::u2(32), {sir::Operand::str("$urandom")}, sl).op);
            Val value{words.front(), sir::u2(32)};
            if (words.size() > 1) {
                std::ranges::reverse(words);
                const auto width = static_cast<std::uint32_t>(32 * words.size());
                value = emit(sir::Op::Concat, sir::u2(width), std::move(words), sl);
            }
            Place place;
            place.slot = id;
            place.type = type;
            if (!dims.empty()) {
                place.kind = Place::Kind::Element;
                place.elem = elem;
                auto rest = std::int64_t{elem};
                for (const auto& dim : std::views::reverse(dims)) {
                    const auto size = std::abs(dim.left - dim.right) + 1;
                    const auto offset = rest % size;
                    rest /= size;
                    const auto index =
                        dim.left <= dim.right ? dim.left + offset : dim.left - offset;
                    place.indices.insert(
                        place.indices.begin(),
                        constant(sir::s2(64), static_cast<std::uint64_t>(index)).op);
                }
            }
            storePlace(place, coerce(value, type, sl), false, sl);
        }
    }
}

// The assume sets (17.7.2): for each checker instance, the elements of its
// free variables that no statement of it assigns, and the assumptions in it
// and in the checkers inside it that read one of them.
void Lowerer::lowerFreeVariables() {
    for (std::size_t at = 0; at < freeVariables_.size();) {
        const auto checker = freeVariables_[at].first;
        const auto& instance = instanceSyms_[checker.index()]->as<ast::CheckerInstanceSymbol>();
        const auto sl = freeVariables_[at].second->location;
        // An element for each bit, by slot.
        std::map<sir::SlotId, std::vector<bool>> active;
        for (; at < freeVariables_.size() && freeVariables_[at].first == checker; ++at) {
            const auto& v = *freeVariables_[at].second;
            if (v.flags.has(ast::VariableFlags::Const)) continue;
            const auto [first, count] = slotsOf(v);
            for (std::uint32_t i = 0; i < count; ++i) {
                const sir::SlotId id{first.index() + i};
                active[id].assign(sir::elementCount(design_.slot(id)), true);
            }
        }
        const auto each = [&](const sir::SlotRange& range, const auto& visit) {
            const auto found = active.find(range.slot);
            if (found == active.end()) return;
            const auto end = range.endElem(found->second.size());
            for (std::uint64_t i = range.firstElem; i < end; ++i)
                visit(found->second[i]);
        };
        auto assigned = ast::makeVisitor([&](auto& v, const ast::AssignmentExpression& e) {
            // The parts of a pattern are assignments of their own.
            const auto target = [&](const auto& self, const ast::Expression& left) -> void {
                if (const auto* parts = left.as_if<ast::ConcatenationExpression>()) {
                    for (const auto* part : parts->operands())
                        self(self, *part);
                    return;
                }
                if (const auto* stream = left.as_if<ast::StreamingConcatenationExpression>()) {
                    for (const auto& part : stream->streams())
                        self(self, part.withExpr ? *part.withExpr : *part.operand);
                    return;
                }
                staticPrefix(left, [&](const sir::SlotRange& range) {
                    each(range, [](auto&& element) { element = false; });
                });
            };
            target(target, e.left());
            v.visitDefault(e);
        });
        instance.body.visit(assigned);

        std::vector<sir::Operand> operands{sir::Operand::str("$checker.free")};
        for (const auto& [slot, elements] : active)
            for (std::uint32_t i = 0; i < elements.size();) {
                if (!elements[i]) {
                    ++i;
                    continue;
                }
                auto end = i + 1;
                while (end < elements.size() && elements[end])
                    ++end;
                auto range = sir::Operand::slot(slot);
                if (!design_.slot(slot).dims.empty()) {
                    range.firstElem = i;
                    range.numElems = end - i;
                }
                operands.push_back(range);
                i = end;
            }
        if (operands.size() == 1) continue;  // Every one of them is const or assigned.
        const auto inside = [&](sir::InstanceId id) {
            while (id != checker && design_.instance(id).kind == sir::InstanceKind::Checker)
                id = design_.instance(id).parent;
            return id == checker;
        };
        for (const auto& row : assumptions_) {
            if (!inside(row.checker)) continue;
            bool reads = false;
            for (const auto& range : row.reads)
                each(range, [&](bool element) { reads = reads || element; });
            if (reads && row.outside)
                unsupported(row.outside->first, std::string(row.outside->second) +
                                                    " in an assumption on free variables");
            if (reads) operands.push_back(row.site);
        }
        sir::Process p;
        p.name = processName(design_.instance(checker).scopeName, "$free");
        p.instance = checker;
        p.kind = sir::ProcessKind::Initial;
        p.loc = loc(sl);
        p.blocks.resize(1);
        const auto id = static_cast<sir::ProcessId>(design_.processes.size());
        design_.processes.push_back(std::move(p));
        b_ = Body{};
        b_.proc = id;
        emitVoid(sir::Op::Syscall, std::move(operands), sl);
        terminate(sir::Op::Ret, {}, sl);
    }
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

// The clock of a property (16.5.2, 16.16), decided here for every place that
// gives one: the posedge of a whole one-bit signal, an event, or else the
// event of a clocking block without members, which has the rules of clocking
// events (SCHEDULER_SPEC.md, "Clocking events with a condition").
std::pair<sir::Operand, std::string_view> Lowerer::propertyClockOperands(const PropertyClock& clock,
                                                                         bool direct) {
    const auto& timing = clock.event();
    const auto terms = eventTerms(timing);
    const auto* event =
        terms.size() == 1 && terms.front()->iffCondition == nullptr ? terms.front() : nullptr;
    if (direct && event != nullptr && event->edge == ast::EdgeKind::PosEdge)
        if (const auto range = eventSlot(event->expr)) {
            const auto& slot = design_.slot(range->slot);
            if (slot.dims.empty() && sir::isIntegral(slot.type) && slot.type.width == 1)
                return {sir::Operand::slot(range->slot), "posedge"};
        }
    if (clock.block != nullptr) {
        const auto found = clockingEvents_.find(clock.block);
        if (found == clockingEvents_.end())
            unsupported(clock.at, "the clocking block of another instance as a property's clock");
        return {sir::Operand::slot(found->second), "event"};
    }
    if (event != nullptr && event->edge == ast::EdgeKind::None) {
        if (const auto block = clockingEvent(event->expr))
            return {sir::Operand::slot(*block), "event"};
        if (event->expr.type->isEvent())
            if (const auto named = staticEvent(event->expr)) {
                propertyEvents_.emplace_back(*named, clock.at);
                return {sir::Operand::slot(*named), "event"};
            }
    }
    sir::ClockingBlock block;
    clockingTerms(timing, clock.at, block);
    sir::Slot storage;
    storage.name = "$clock." + std::to_string(design_.slots.size());
    storage.type = {sir::TypeKind::Event, 0};
    storage.instance = instance_;
    block.event = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
    block.instance = instance_;
    block.loc = loc(clock.at);
    design_.slots.push_back(std::move(storage));
    design_.clockingBlocks.push_back(std::move(block));
    return {sir::Operand::slot(design_.clockingBlocks.back().event), "event"};
}

// The slot of a named event that is a static variable, if it is one.
std::optional<sir::SlotId> Lowerer::staticEvent(const ast::Expression& e) {
    const ast::Symbol* symbol = namedSymbol(e);
    if (symbol == nullptr || findFrameVar(*symbol) || !inSlot(*symbol)) return {};
    return slotOf(symbol->as<ast::ValueSymbol>(), e.sourceRange.start());
}

// An event variable that is assigned names another event from then on
// (15.5.5.1), which a property's clock does not follow.
void Lowerer::checkPropertyEvents() {
    const auto writes = [](const auto& ranges, sir::SlotId slot) {
        return std::ranges::any_of(ranges, [&](const auto& r) { return r.slot == slot; });
    };
    for (const auto& [slot, at] : propertyEvents_)
        if (std::ranges::any_of(design_.processes,
                                [&](const auto& p) { return writes(p.writes, slot); }) ||
            std::ranges::any_of(subWrites_,
                                [&](const auto& sub) { return writes(sub.second, slot); }))
            report(at, "a clock that is an event variable with assignments");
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
enum class AssertionLabel { None, Concurrent, Other };
AssertionLabel assertionLabel(const ast::Symbol& s) {
    if (s.kind != ast::SymbolKind::StatementBlock || s.getSyntax() == nullptr)
        return AssertionLabel::None;
    using slang::syntax::SyntaxKind;
    switch (s.getSyntax()->kind) {
        case SyntaxKind::AssertPropertyStatement:
        case SyntaxKind::AssumePropertyStatement:
        case SyntaxKind::CoverPropertyStatement:
        case SyntaxKind::CoverSequenceStatement: return AssertionLabel::Concurrent;
        case SyntaxKind::ImmediateAssertStatement:
        case SyntaxKind::ImmediateAssumeStatement:
        case SyntaxKind::ImmediateCoverStatement:
        case SyntaxKind::RestrictPropertyStatement:
        case SyntaxKind::ExpectPropertyStatement: return AssertionLabel::Other;
        default: return AssertionLabel::None;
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
    const auto header = ops.size();
    for (std::size_t i = list; i < args.size(); ++i) {
        const ast::Expression& e = *args[i];
        const slang::SourceLocation at = e.sourceRange.start();
        const ast::Symbol* s = e.kind == ast::ExpressionKind::ArbitrarySymbol
                                   ? e.as<ast::ArbitrarySymbolExpression>().symbol.get()
                                   : namedSymbol(e);
        if (s == nullptr) unsupported(at, name + " of this argument");
        const auto label = assertionLabel(*s);
        if (omitConcurrentAssertions_ && label == AssertionLabel::Concurrent) continue;
        const Val row = constant(sir::u2(32), sir::kNone);
        if (label != AssertionLabel::None) {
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
    // An empty list normally means all assertions. If all named targets
    // were omitted, keep the evaluation of the arguments but touch no site.
    if (args.size() > list && ops.size() == header) return true;
    emitVoid(sir::Op::Syscall, std::move(ops), sl);
    return true;
}

}  // namespace kirimasim::front
