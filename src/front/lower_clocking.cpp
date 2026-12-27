// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "lowerer.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include <algorithm>

namespace kirimasim::front {
namespace {
// A let, a property or a sequence, which its uses expand (11.12, 14.3).
bool clockingDeclaration(const ast::Symbol& member) {
    return member.kind == ast::SymbolKind::LetDecl || member.kind == ast::SymbolKind::Property ||
           member.kind == ast::SymbolKind::Sequence;
}
}  // namespace

void Lowerer::declareClocking(const ast::ClockingBlockSymbol& block) {
    sir::Slot event;
    event.name = block.getHierarchicalPath() + (block.isGlobal ? ".$global_clock" : ".$event");
    event.type = {sir::TypeKind::Event, 0};
    event.instance = instance_;
    const auto id = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
    design_.names.push_back({event.name, id});
    design_.slots.push_back(std::move(event));
    std::uint32_t outputs = 0;
    for (const auto& member : block.members()) {
        if (clockingDeclaration(member)) continue;
        if (member.kind != ast::SymbolKind::ClockVar)
            unsupported(member.location, "this clocking block member");
        const auto& var = member.as<ast::ClockVarSymbol>();
        if (!var.getType().isIntegral() || var.getType().isUnpackedArray())
            unsupported(var.location, var.direction == ast::ArgumentDirection::In
                                          ? "nonintegral clocking input"
                                          : "nonintegral clocking output");
        // Outputs are numbered in declaration order; an inout is an input
        // and an output with one name (14.3).
        const auto slot = slotOf(var, var.location);  // Sampled, not initialized here.
        if (var.direction == ast::ArgumentDirection::Out ||
            var.direction == ast::ArgumentDirection::InOut) {
            clockingOutputSlots_.emplace(slot, std::pair{id, outputs});
            clockingOutputs_.emplace(&var, std::pair{id, outputs++});
        }
        clockvars_.insert(slot);
    }
    clockingEvents_.emplace(&block, id);
}

// The storage of a clocking event's signal, a clocking input or a clocking
// output. An input can be an expression instead (14.5).
sir::SlotRange Lowerer::clockingRange(const ast::Expression& expr, sir::SubroutineId* expression,
                                      bool clock) {
    // A signal used as an input may instead be an expression (14.5), and a
    // clock any term of an event control: that one has no range here, and
    // clockTick follows it. A writable target requires storage.
    const auto indirect = [&](const char* reason) {
        if (clock) return sir::SlotRange{sir::kNone};
        if (!expression) unsupported(expr.sourceRange.start(), reason);
        *expression = staticCondition(expr, expr.sourceRange.start(), ConditionUse::ClockingInput);
        return sir::SlotRange{sir::kNone};
    };
    // An event sees the same changes through a cast that keeps every value.
    auto bits = staticNetBits(expression ? expr : *keptValue(expr), false);
    if (!bits || bits->empty()) return indirect("clocking source without static packed storage");
    if (std::ranges::any_of(
            *bits, [&](const auto& bit) { return !design_.slot(bit.slot).dims.empty(); })) {
        if (clock) return sir::SlotRange{sir::kNone};
        unsupported(expr.sourceRange.start(), "clocking source without static packed storage");
    }
    auto part = bits->front();
    for (std::size_t i = 0; i < bits->size(); ++i)
        if ((*bits)[i].slot != part.slot || (*bits)[i].lsb != part.lsb + i)
            return indirect("noncontiguous clocking source");
    part.width = static_cast<std::uint32_t>(bits->size());
    if (expr.kind == ast::ExpressionKind::NamedValue ||
        expr.kind == ast::ExpressionKind::HierarchicalValue)
        part.width = 0;  // Whole reads retain signedness; packed selections are unsigned.
    if (expression && part.width != 0 && expr.type->isSigned())
        return indirect("signed clocking selection");
    part.numElems = 0;  // Scalar SIR ranges use no unpacked-element selector.
    return part;
}

// A bit that changes each time a term of a clocking event occurs that the
// kernel cannot follow by itself: a named event, the end points of a sequence
// or an expression that is no part of one variable (9.4.2, 14.3, 16.5). A
// process of its own waits for the term, as any process does, and flips the
// bit. What the clock samples is not moved: these are the values from before
// the time slot.
sir::SlotId Lowerer::clockTick(const ast::SignalEventControl& term, slang::SourceLocation at) {
    // The clock of a property and that of its histories are one.
    const auto [found, fresh] = clockTicks_.try_emplace(std::pair{instance_, &term});
    if (!fresh) return found->second;
    const auto id = static_cast<sir::SlotId>(design_.slots.size());
    found->second = id;
    sir::Slot storage;
    storage.name = "$tick." + std::to_string(id.index());
    storage.type = sir::u2(1);
    storage.instance = instance_;
    design_.slots.push_back(std::move(storage));
    sir::Process follower;
    follower.name = design_.instance(instance_).scopeName + ".$tick" + std::to_string(id.index());
    follower.kind = sir::ProcessKind::General;
    follower.instance = instance_;
    follower.loc = loc(at);
    follower.blocks.resize(1);
    Body next;
    next.proc = static_cast<sir::ProcessId>(design_.processes.size());
    next.scale = b_.scale;
    next.scope = b_.scope;
    design_.processes.push_back(std::move(follower));
    Body saved = std::exchange(b_, std::move(next));
    initLexical(false);
    const auto loop = newBlock();
    jump(loop, at);
    setBlock(loop);
    lowerTiming(term);
    const auto bit = emit(sir::Op::Load, sir::u2(1), {sir::Operand::slot(id)}, at);
    const auto flipped = emit(sir::Op::Not, sir::u2(1), {bit.op}, at);
    emitVoid(sir::Op::Store, {sir::Operand::slot(id), flipped.op}, at);
    noteWrite({id});
    jump(loop, at);
    finishLexical();
    b_ = std::move(saved);
    return id;
}

// The terms of a clocking event: the one place that reads them, for a
// clocking block and for the clock of a property (14.3, 16.5.2).
void Lowerer::clockingTerms(const ast::TimingControl& timing, slang::SourceLocation at,
                            sir::ClockingBlock& block) {
    const auto term = [&](const ast::SignalEventControl& trigger, auto& target) {
        const bool event = trigger.expr.type->isEvent() || trigger.expr.type->isSequenceType();
        target.clock =
            event ? sir::SlotRange{sir::kNone} : clockingRange(trigger.expr, nullptr, true);
        if (target.clock.slot == sir::kNone) {
            target.clock = {clockTick(trigger, trigger.expr.sourceRange.start())};
            target.edge = sir::Edge::Any;
            return;
        }
        target.edge = edgeOf(trigger.edge);
        if (const auto* iff = trigger.iffCondition)
            target.condition =
                staticCondition(*iff, iff->sourceRange.start(), ConditionUse::Clocking);
    };
    const auto terms = eventTerms(timing);
    if (terms.empty()) unsupported(at, "this clocking event control");
    term(*terms.front(), block);
    for (const auto* item : std::span(terms).subspan(1))
        term(*item, block.alternatives.emplace_back());
}

void Lowerer::lowerClocking(const ast::ClockingBlockSymbol& block) {
    const auto event = clockingEvents_.find(&block);
    if (event == clockingEvents_.end()) return;  // Declaration already diagnosed.
    // A skew in ticks of the design precision, from the block's time unit
    // and rounded as delays are. With no explicit skew (14.3, 14.4)
    // an input takes #1step and an output #0.
    const auto skewOf = [&](ast::ClockingSkew skew, bool input,
                            slang::SourceLocation at) -> std::optional<std::uint64_t> {
        if (skew.edge != ast::EdgeKind::None) unsupported(at, "edge clocking skew");
        if (skew.delay == nullptr) return input ? std::nullopt : std::optional<std::uint64_t>(0);
        // 3.14.3, 14.4: the input uses the snapshot at entry to the slot.
        // The output waits one tick.
        if (skew.delay->kind == ast::TimingControlKind::OneStepDelay && input) return std::nullopt;
        if (!isDelay(*skew.delay)) unsupported(at, "this clocking skew");
        const auto saved = b_.scale;
        b_.scale = timeScaleOf(*block.getParentScope());
        const auto ticks = delayTicks(*skew.delay, at);
        b_.scale = saved;
        if (!ticks) unsupported(at, "clocking skew past the largest time");
        return ticks;
    };
    sir::ClockingBlock result;
    result.event = event->second;
    result.instance = instance_;
    result.loc = loc(block.location);
    clockingTerms(block.getEvent(), block.location, result);
    for (const auto& member : block.members()) {
        if (clockingDeclaration(member)) continue;
        const auto& var = member.as<ast::ClockVarSymbol>();
        const auto* source = var.getInitializer();
        if (source == nullptr) unsupported(var.location, "clockvar without a signal");
        const auto sl = var.location;
        if (var.direction == ast::ArgumentDirection::In ||
            var.direction == ast::ArgumentDirection::InOut) {
            sir::ClockingInput input;
            input.source = clockingRange(
                *source, var.direction == ast::ArgumentDirection::In ? &input.expression : nullptr);
            // Static callbacks use a process for cancellation and
            // diagnostics even when the design has no user processes.
            if (input.expression != sir::kNone) ensureStaticInit(block, sl);
            input.target = slots_.at(&var);
            input.skew = skewOf(
                var.inputSkew.hasValue() ? var.inputSkew : block.getDefaultInputSkew(), true, sl);
            result.inputs.push_back(input);
        }
        if (var.direction != ast::ArgumentDirection::Out &&
            var.direction != ast::ArgumentDirection::InOut)
            continue;
        // An output always has a skew: none written is #0.
        const auto skew =
            skewOf(var.outputSkew.hasValue() ? var.outputSkew : block.getDefaultOutputSkew(), false,
                   sl)
                .value_or(0);
        auto target = clockingRange(*source);
        if (design_.slot(target.slot).kind == sir::SlotKind::Var) {
            result.outputs.push_back({target, skew, loc(sl)});
            continue;
        }
        // A net is driven, with strength (strong0, strong1), from a private
        // variable of the block that is all z until the first update
        // (14.16).
        const auto width = target.width == 0 ? design_.slot(target.slot).type.width : target.width;
        sir::Slot drive;
        drive.name = block.getHierarchicalPath() + "." + std::string(var.name) + ".$drive";
        drive.type = sir::u4(width);
        drive.instance = instance_;
        const auto implicit = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
        design_.slots.push_back(std::move(drive));
        ensureStaticInit(block, sl);
        Body saved = std::move(b_);
        b_ = std::move(staticBody_[instance_]);
        std::vector<std::uint64_t> zeros((width + 63) / 64, 0), ones((width + 63) / 64, 0);
        for (std::uint32_t bit = 0; bit < width; ++bit)
            ones[bit / 64] |= std::uint64_t{1} << (bit % 64);
        emitVoid(sir::Op::Store,
                 {sir::Operand::slot(implicit), constantWords(sir::u4(width), zeros, ones).op}, sl);
        noteWrite({implicit, 0, 0, 0, 0});
        staticBody_[instance_] = std::move(b_);
        b_ = std::move(saved);
        clockingNetDriver(block, *source, implicit, width, sl);
        result.outputs.push_back({{implicit, 0, 0, 0, 0}, skew, loc(sl)});
    }
    design_.clockingBlocks.push_back(std::move(result));
}

const ast::ClockVarSymbol* Lowerer::drivenClockvar(const ast::Expression& e) {
    const ast::Expression* x = &e;
    while (true) {
        if (x->kind == ast::ExpressionKind::ElementSelect)
            x = &x->as<ast::ElementSelectExpression>().value();
        else if (x->kind == ast::ExpressionKind::RangeSelect)
            x = &x->as<ast::RangeSelectExpression>().value();
        else if (x->kind == ast::ExpressionKind::MemberAccess) {
            // Through a virtual interface, slang names the clockvar as the
            // member of the handle.
            const auto& member = x->as<ast::MemberAccessExpression>();
            if (member.member.kind == ast::SymbolKind::ClockVar)
                return &member.member.as<ast::ClockVarSymbol>();
            x = &member.value();
        } else {
            break;
        }
    }
    const auto* symbol = x->getSymbolReference();
    if (symbol == nullptr || symbol->kind != ast::SymbolKind::ClockVar) return nullptr;
    return &symbol->as<ast::ClockVarSymbol>();
}

Val Lowerer::lowerClockingDrive(const ast::AssignmentExpression& a,
                                const ast::ClockVarSymbol& var) {
    // The right side, the selects and the cycle count are evaluated when
    // the drive executes; the kernel decides when it matures and updates
    // the output (14.16; SCHEDULER_SPEC, "Approved clocking blocks
    // (2026-12-05)").
    const slang::SourceLocation sl = a.sourceRange.start();
    const bool output = var.direction == ast::ArgumentDirection::Out ||
                        var.direction == ast::ArgumentDirection::InOut;
    if (!output || !a.isNonBlocking() || a.isCompound())
        unsupported(sl, "this write of a clockvar");
    // Through a virtual interface the place is a reference to the clockvar
    // of the instance the handle holds, with the same selects; the drive
    // goes to that instance's block.
    const Place p = placeOf(a.left(), sl);
    if (p.virtualMember ? (!p.virtualHandle || p.windowWidth != 0 ||
                           (p.kind != Place::Kind::Ref && p.kind != Place::Kind::Bits))
                        : (p.home != Place::Home::Slot || !clockingOutputs_.contains(&var) ||
                           p.slot != slots_.at(&var) || p.windowWidth != 0 ||
                           (p.kind != Place::Kind::Slot && p.kind != Place::Kind::Bits)))
        unsupported(sl, "this select of a clockvar");
    const Val value = coerce(lowerExpr(a.right()), p.type, sl);
    Val cycles = constant(sir::u2(64), 0);
    if (a.timingControl != nullptr) {
        if (a.timingControl->kind != ast::TimingControlKind::CycleDelay)
            unsupported(sl, "this timing control on a synchronous drive");
        cycles =
            cycleCount(a.timingControl->as<ast::CycleDelayControl>().expr,
                       "cycle count of a synchronous drive has x or z bits or is below zero", sl);
    }
    std::vector<sir::Operand> operands{value.op, cycles.op};
    if (p.kind == Place::Kind::Bits)
        operands.push_back(p.pos ? p.pos->op
                                 : constant(sir::s2(64), static_cast<std::uint64_t>(p.lsb)).op);
    if (p.virtualMember) {
        driveVirtualClocking(p, operands, sl);
        return value;
    }
    const auto [event, index] = clockingOutputs_.at(&var);
    operands.insert(operands.begin(), {sir::Operand::slot(event), constant(sir::u2(32), index).op});
    emitVoid(sir::Op::ClockingDrive, std::move(operands), sl);
    return value;
}

Val Lowerer::cycleCount(const ast::Expression& count, std::string_view error,
                        slang::SourceLocation sl) {
    const Val n = lowerExpr(count);
    if (!sir::isIntegral(n.type)) unsupported(sl, "cycle count of this type");
    // A constant count that is known and not below zero needs no check.
    const auto known = constantValue(count);
    const bool fine = known && known->isInteger() && !known->integer().hasUnknown() &&
                      !(known->integer().isSigned() && known->integer().isNegative());
    // A count with x or z bits, or below zero, ends the run (B7).
    std::optional<Val> bad;
    if (!fine && sir::isFourState(n.type)) {
        const Val unknown = emit(sir::Op::Syscall, sir::s2(32),
                                 {sir::Operand::str("$countbits"), n.op,
                                  constant(sir::u4(1), 0, 1).op, constant(sir::u4(1), 1, 1).op},
                                 sl);
        bad = emit(sir::Op::Ne, sir::u2(1), {unknown.op, constant(sir::s2(32), 0).op}, sl);
    }
    if (!fine && sir::isSigned(n.type)) {
        // The comparison is in the count's domain; an x result needs no
        // care, as the test above has already caught its x or z bits.
        const bool four = sir::isFourState(n.type);
        Val negative =
            emit(sir::Op::Lt, four ? sir::u4(1) : sir::u2(1), {n.op, constant(n.type, 0).op}, sl);
        if (four) negative = coerce(negative, sir::u2(1), sl);
        bad = bad ? emit(sir::Op::Or, sir::u2(1), {bad->op, negative.op}, sl) : negative;
    }
    if (bad) {
        const auto failed = newBlock(), next = newBlock();
        terminate(sir::Op::BrIf, {bad->op, sir::Operand::block(failed), sir::Operand::block(next)},
                  sl);
        setBlock(failed);
        emitVoid(sir::Op::DesignError, {sir::Operand::str(std::string(error))}, sl);
        jump(next, sl);
        setBlock(next);
    }
    return coerce(n, sir::u2(64), sl);
}

void Lowerer::lowerCycleDelay(const ast::CycleDelayControl& delay, slang::SourceLocation sl) {
    // ##n waits for events of the default clocking of its scope (14.12),
    // the same events @(cb) waits for (SCHEDULER_SPEC, "Approved clocking
    // blocks (2026-12-05)"). n is evaluated once; ##0 goes on if the
    // block's event has occurred in this time step (its trigger is still
    // visible), and waits for it otherwise; ##n with n >= 1 waits for n
    // events (14.11).
    const auto* scope = evalSymbol_ ? evalSymbol_->getParentScope() : nullptr;
    const auto* block = scope ? scope->getCompilation().getDefaultClocking(*scope) : nullptr;
    const auto found = block ? clockingEvents_.find(block) : clockingEvents_.end();
    if (found == clockingEvents_.end()) unsupported(sl, "cycle delay without a default clocking");
    const sir::SlotId event = found->second;
    const Val n =
        cycleCount(delay.expr, "count of a cycle delay has x or z bits or is below zero", sl);
    const sir::FrameVarId remaining = newFrameVar(n.type);
    emitVoid(sir::Op::Fstore, {sir::Operand::frame(remaining), n.op}, sl);
    const auto zero = newBlock(), once = newBlock(), test = newBlock(), wait = newBlock(),
               done = newBlock();
    const Val none = emit(sir::Op::Eq, sir::u2(1), {n.op, constant(n.type, 0).op}, sl);
    terminate(sir::Op::BrIf, {none.op, sir::Operand::block(zero), sir::Operand::block(test)}, sl);
    setBlock(zero);
    const sir::Type eventType{sir::TypeKind::Event, 0};
    const Val handle = emit(sir::Op::Load, eventType, {sir::Operand::slot(event)}, sl);
    const Val occurred =
        emit(sir::Op::Builtin, sir::u2(1), {sir::Operand::str("triggered"), handle.op}, sl);
    terminate(sir::Op::BrIf, {occurred.op, sir::Operand::block(done), sir::Operand::block(once)},
              sl);
    setBlock(once);
    terminate(sir::Op::WaitNamed, {sir::Operand::slot(event), sir::Operand::block(done)}, sl);
    setBlock(test);
    const Val left = emit(sir::Op::Fload, n.type, {sir::Operand::frame(remaining)}, sl);
    const Val more = emit(sir::Op::Ne, sir::u2(1), {left.op, constant(n.type, 0).op}, sl);
    terminate(sir::Op::BrIf, {more.op, sir::Operand::block(wait), sir::Operand::block(done)}, sl);
    setBlock(wait);
    const Val next = emit(sir::Op::Sub, n.type, {left.op, constant(n.type, 1).op}, sl);
    emitVoid(sir::Op::Fstore, {sir::Operand::frame(remaining), next.op}, sl);
    terminate(sir::Op::WaitNamed, {sir::Operand::slot(event), sir::Operand::block(test)}, sl);
    setBlock(done);
}

// The nearest one from here up the hierarchy of instances.
const ast::ClockingBlockSymbol* Lowerer::globalClocking() const {
    const ast::Scope* scope = evalSymbol_ ? evalSymbol_->getParentScope() : nullptr;
    for (; scope != nullptr; scope = scope->asSymbol().getHierarchicalParent())
        for (const auto& block : scope->membersOfType<ast::ClockingBlockSymbol>())
            if (block.isGlobal) return &block;
    return nullptr;
}

std::optional<sir::SlotId> Lowerer::clockingEvent(const ast::Expression& expr) const {
    const ast::Symbol* symbol = nullptr;
    if (const auto* call = expr.as_if<ast::CallExpression>();
        call != nullptr && call->getSubroutineName() == "$global_clock")
        symbol = globalClocking();
    else if (expr.kind == ast::ExpressionKind::ArbitrarySymbol)
        symbol = expr.as<ast::ArbitrarySymbolExpression>().symbol.get();
    if (symbol == nullptr) return std::nullopt;
    const auto found = clockingEvents_.find(symbol);
    return found == clockingEvents_.end() ? std::nullopt : std::optional(found->second);
}

}  // namespace kirimasim::front
