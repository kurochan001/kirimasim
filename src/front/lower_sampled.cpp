// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Procedural sampled values, IEEE 1800-2023 16.5.1 and 16.9.3.
#include <algorithm>
#include <array>
#include <map>

#include "extern_methods.h"
#include "kirimasim/sir/static_condition.h"
#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/analysis/DataFlowAnalysis.h"
#include "slang/ast/ASTVisitor.h"

namespace kirimasim::front {

namespace {
// The deepest $past: each tick back is one private slot per sampled input.
constexpr std::int64_t kMaxPastTicks = 1024;
}  // namespace

sir::SubroutineId Lowerer::historyGuard(const ast::Expression& e) {
    bindSampleReads(e, std::nullopt, nullptr);
    return guardOf(e, "history", e.sourceRange.start());
}

std::string_view Lowerer::sampledFunction(const ast::CallExpression& call) {
    std::string_view name = call.getSubroutineName();
    if (name.ends_with("_gclk")) name.remove_suffix(5);
    constexpr std::array names{"$sampled", "$past",   "$rose",    "$fell",   "$stable",  "$changed",
                               "$future",  "$rising", "$falling", "$steady", "$changing"};
    return call.isSystemCall() && std::ranges::contains(names, name) ? name : std::string_view{};
}

const ast::CallExpression* Lowerer::futureFunction(const ast::AssertionExpr& property) {
    const ast::CallExpression* found = nullptr;
    auto visitor = ast::makeVisitor([&](auto& v, const ast::CallExpression& call) {
        if (ast::SemanticFacts::isGlobalFutureSampledValueFunc(call.getKnownSystemName()))
            found = &call;
        v.visitDefault(call);
    });
    property.visit(visitor);
    return found;
}

std::optional<sir::SampleClock> Lowerer::sampleClock(const ast::CallExpression& call) {
    if (call.getSubroutineName() == "$sampled") return std::nullopt;
    const auto sl = call.sourceRange.start();
    if (call.getSubroutineName().ends_with("_gclk")) {
        const auto* global = globalClocking();
        if (global == nullptr) unsupported(sl, "global clocking that is not found here");
        return historyClock(global->getEvent(), sl);
    }
    const ast::TimingControl* timing = nullptr;
    // $past(e, n, gate, clock) takes its clock fourth; the others second.
    const bool past = call.getSubroutineName() == "$past";
    const auto args = call.arguments();
    const auto given = [&](std::size_t i) {
        return args.size() > i && args[i]->kind != ast::ExpressionKind::EmptyArgument;
    };
    // 16.9.3: a $past gate applies to the entire event expression.
    const auto qualified = [&](sir::SampleClock clock) {
        if (past && given(2)) {
            const auto id = historyGuard(*args[2]);
            clock.guards.push_back(id);
            for (auto& term : clock.alternatives)
                term.guards.push_back(id);
        }
        return clock;
    };
    const auto clockArgument = past ? 3U : 1U;
    if (propertyClock_ && !given(clockArgument)) {
        auto& clock = *propertyClock_;
        if (!clock.history) clock.history = historyClock(clock.event(), clock.at);
        return qualified(*clock.history);
    }
    if (given(clockArgument)) {
        const auto* event = args[clockArgument]->as_if<ast::ClockingEventExpression>();
        if (event) timing = &event->timingControl;
    } else {
        timing = inferredClock(b_.procedure);
    }
    // A procedural clock wins over a lexical default, even when we
    // cannot lower the inferred expression (14.12, 16.9.3).
    if (!timing && !given(clockArgument) && evalSymbol_) {
        if (const auto* scope = evalSymbol_->getParentScope())
            if (const auto* block = scope->getCompilation().getDefaultClocking(*scope))
                timing = &block->as<ast::ClockingBlockSymbol>().getEvent();
    }
    if (!timing) unsupported(sl, "sample history without a clock");
    return qualified(historyClock(*timing, sl));
}

const ast::TimingControl* Lowerer::inferredClock(const ast::ProceduralBlockSymbol* procedure) {
    if (!procedure) return nullptr;
    // Resolve the actual elaborated instance; canonical analysis of a
    // sibling can name a different clock and different port storage.
    auto [it, fresh] = inferredClocks_.try_emplace(procedure, nullptr);
    if (fresh) {
        slang::analysis::AnalysisContext context(analysis_);
        slang::analysis::DefaultDFA dfa(context, *procedure, false);
        dfa.run();
        ast::EvalContext eval(*procedure);
        // 16.14.6 requires a unique eligible event, not a list of
        // length one. inferClock excludes signals read in the body
        // (for example the asynchronous reset in always_ff).
        it->second = dfa.inferClock(context, *procedure, eval, nullptr);
    }
    return it->second;
}

// The clock of a sample history: the terms of a clocking event (16.9.3).
sir::SampleClock Lowerer::historyClock(const ast::TimingControl& timing, slang::SourceLocation sl) {
    const auto bind = [&](const ast::SignalEventControl* event, auto& target) {
        const auto named =
            event->expr.type->isEvent() && propertyClock_ ? staticEvent(event->expr) : std::nullopt;
        const auto range = eventSlot(event->expr);
        if (const auto block = clockingEvent(event->expr)) {
            // 14.10: the named event fires at publication, when a gate
            // may have a different value from the one at the signal edge.
            if (event->edge != ast::EdgeKind::None)
                unsupported(sl, "edge qualifier on a clocking block event");
            target.range = {*block};
        } else if (named) {
            if (event->edge != ast::EdgeKind::None) unsupported(sl, "an edge of an event");
            target.range = {*named};
        } else if (event->expr.type->isIntegral() && range &&
                   design_.slot(range->slot).dims.empty() && !clockvars_.contains(range->slot)) {
            target.range = sir::physicalRange(design_, *range);
        } else if (propertyClock_) {
            // The property is evaluated in Observed, after the process that
            // follows the term; a procedure could read the history before.
            target.range = {clockTick(*event, event->expr.sourceRange.start())};
            target.edge = sir::Edge::Any;
            return;
        } else {
            unsupported(sl, "sample history without a static packed clock");
        }
        target.edge = edgeOf(event->edge);
        if (const auto* iff = event->iffCondition) target.guards.push_back(historyGuard(*iff));
    };
    sir::SampleClock result;
    const auto terms = eventTerms(timing);
    if (terms.empty()) unsupported(sl, "this sample history clock");
    bind(terms.front(), result);
    for (const auto* term : std::span(terms).subspan(1))
        bind(term, result.alternatives.emplace_back());
    return result;
}

// Private storage of one sample (SIR_SPEC, "Sampled inputs").
sir::SlotId Lowerer::sampleStorage(sir::SlotId source, sir::InstanceId instance) {
    const auto id = static_cast<sir::SlotId>(design_.slots.size());
    sir::Slot storage;
    storage.name = "$sample." + std::to_string(id.index());
    storage.type = design_.slot(source).type;
    storage.dims = design_.slot(source).dims;
    storage.instance = instance;
    design_.slots.push_back(std::move(storage));
    return id;
}

const sir::SampledInput& Lowerer::sampledInput(const ast::ValueSymbol& source,
                                               std::span<const ast::FieldSymbol* const> fields,
                                               const std::optional<sir::SampleClock>& clock,
                                               slang::SourceLocation sl) {
    // Two histories may share a first term, but differ on a later
    // trigger or the width of an unqualified value change.
    std::vector<HistoryTermKey> terms;
    if (clock) {
        const auto add = [&](const auto& term) {
            terms.emplace_back(term.range.slot, term.range.lsb, term.range.width, term.edge,
                               term.guards);
        };
        add(*clock);
        for (const auto& term : clock->alternatives)
            add(term);
    }
    // Each integral leaf owns a slot, including all the dimensions on
    // the way to that member (SIR_SPEC 4.2). Siblings need distinct rows.
    Storage storage;
    storage.slot = fields.empty() ? slotOf(source, sl) : structSlots(source, sl);
    const auto* parent = &source.getType();
    for (const auto* field : fields) {
        storage = leafAt(std::move(storage), leafOffset(theRecord(*parent), *field));
        parent = &field->getType();
    }
    const auto slot = storage.slot;
    const auto key = std::tuple{instance_, slot, std::move(terms)};
    if (const auto it = sampleBindings_.find(key); it != sampleBindings_.end())
        return design_.sampledInputs[it->second];
    const auto type = design_.slot(slot).type;
    const auto path = source.getHierarchicalPath();
    const auto physical = sir::physicalSlot(design_, slot);
    const auto declaration = [&](const std::string& name) {
        return std::ranges::find_if(design_.names, [&](const auto& entry) {
            return entry.path == name && sir::physicalSlot(design_, entry.slot) == physical;
        });
    };
    auto name = declaration(path);
    if (name == design_.names.end()) name = declaration(design_.slot(slot).name);
    if (name == design_.names.end()) unsupported(sl, "sampled input without a source declaration");
    sir::SampledInput row;
    row.instance = instance_;
    row.sourceDeclaration = static_cast<std::uint32_t>(name - design_.names.begin());
    row.source = {physical};
    row.clock = clock;
    const auto* init = source.kind == ast::SymbolKind::Net ? nullptr : declaredInitializer(source);
    if (sir::isContainer(type)) {
        if (const auto& entry = design_.typeEntry(type.detail);
            !design_.slot(slot).dims.empty() || entry.fixedRow || !sir::isIntegral(entry.value))
            unsupported(sl, "a sampled container of this type");
        if (type.kind == sir::TypeKind::Assoc && init)
            unsupported(sl, "a sampled associative array with an initializer");
        row.initial = constant(type, 0).op.asConst();
        if (init) {
            const auto cv = constantValue(*init);
            if (!cv || (!cv->isQueue() && !cv->isUnpacked()))
                unsupported(sl, "nonconstant sampled container initializer");
            const auto element = design_.typeEntry(type.detail).value;
            const auto append = [&](const auto& values) {
                for (const auto& part : values)
                    row.elementInitials.push_back(constantFrom(part, element, sl).op.asConst());
            };
            if (cv->isQueue())
                append(*cv->queue());
            else
                append(cv->elements());
        }
    } else if (init || hasMemberDefaults(*parent) ||
               std::ranges::any_of(
                   fields, [](const auto* field) { return field->getInitializer() != nullptr; })) {
        // A declaration initializer takes precedence over member defaults
        // (7.2.2). Project just this leaf, in declared array order.
        auto cv = init ? constantValue(*init) : source.getType().getDefaultValue();
        if (!cv) unsupported(sl, "nonconstant sampled declaration initializer");
        cv = storedConstant(source.getType(), *cv, sl);
        const auto flatten = [&](auto& self, const slang::ConstantValue& part, const ast::Type& t,
                                 std::size_t depth) -> void {
            if (part.isUnpacked() &&
                t.getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
                for (const auto& element : part.elements())
                    self(self, element, *t.getArrayElementType(), depth);
            } else if (part.isUnpacked() && depth < fields.size()) {
                const auto& field = *fields[depth];
                if (field.fieldIndex >= part.size())
                    unsupported(sl, "sampled structure initializer of this shape");
                self(self, part.elements()[field.fieldIndex], field.getType(), depth + 1);
            } else if ((part.isInteger() || part.isReal() || part.isShortReal()) &&
                       depth == fields.size()) {
                row.elementInitials.push_back(constantFrom(part, type, sl).op.asConst());
            } else {
                unsupported(sl, "sampled initializer of this type");
            }
        };
        flatten(flatten, *cv, source.getType(), 0);
        if (row.elementInitials.empty() ||
            row.elementInitials.size() != sir::elementCount(design_.slot(physical)))
            unsupported(sl, "sampled array initializer of this shape");
        row.initial = row.elementInitials.front();
        if (std::ranges::all_of(row.elementInitials, [&](auto id) { return id == row.initial; }))
            row.elementInitials.clear();
    } else
        row.initial =
            (sir::isFourState(type) ? allXConstant(type) : constant(type, 0)).op.asConst();

    row.current = sampleStorage(physical, instance_);
    if (row.clock) row.clock->previous = sampleStorage(physical, instance_);
    sampleBindings_.emplace(key, design_.sampledInputs.size());
    design_.sampledInputs.push_back(row);
    return design_.sampledInputs.back();
}

std::optional<sir::SlotId> Lowerer::boundSampleSlot(const ast::Expression& e) {
    if (!sampleReads_) return std::nullopt;
    const auto it = sampleReads_->bindings.find(&e);
    if (it == sampleReads_->bindings.end()) return std::nullopt;
    const auto& row = design_.sampledInputs[it->second];
    const auto depth = sampleReads_->depth;
    const auto sample = depth == 0 || !row.clock ? row.current
                        : depth == 1             ? row.clock->previous
                                                 : row.clock->earlier[depth - 2];
    if (!keptSamples_ || sampleReads_->future) return sample;
    if (sir::isContainer(design_.slot(sample).type))
        unsupported(e.sourceRange.start(),
                    "a sampled container beside a function of the next global tick");
    const auto [kept, fresh] = keptSamples_->try_emplace(sample, sample);
    if (fresh) kept->second = sampleStorage(sample, row.instance);
    return kept->second;
}

namespace {

// The containers whose samples a private slot holds: a copy of the elements
// at the start of the time slot.
bool isSampledContainer(const ast::Type& type) {
    return type.isQueue() || type.kind == ast::SymbolKind::DynamicArrayType ||
           type.isAssociativeArray();
}

// The system functions of values that are or give a real, which depend on
// their arguments alone (20.5, 20.8).
bool isValueFunction(std::string_view name) {
    constexpr std::array names{
        "$rtoi", "$itor", "$realtobits", "$bitstoreal", "$shortrealtobits", "$bitstoshortreal",
        "$clog2"};
    return std::ranges::contains(names, name) || among(name, kRealMath1) || among(name, kRealMath2);
}

// The questions about a container that read nothing but its sample.
bool containerQuery(std::string_view name) {
    constexpr std::array names{"$size",      "$left", "$right", "$low",  "$high",
                               "$increment", "size",  "num",    "exists"};
    return std::ranges::contains(names, name);
}

}  // namespace

void Lowerer::bindSampledName(const ast::Expression& e,
                              const std::map<const ast::Expression*, const ast::Expression*>& bases,
                              const std::optional<sir::SampleClock>& clock, SampleReads& reads) {
    const auto* binding = &e;
    std::vector<const ast::FieldSymbol*> fields;
    bool contained = false;  // In an element of a container.
    for (auto* part = &e; bases.contains(part);) {
        part = bases.at(part);
        if (const auto* select = part->as_if<ast::ElementSelectExpression>())
            contained = contained || isSampledContainer(select->value().type->getCanonicalType());
        if (!isUnpackedMember(*part)) continue;
        if (contained) unsupported(e.sourceRange.start(), "a sampled container of this type");
        binding = part;
        const auto& member = part->as<ast::MemberAccessExpression>().member;
        fields.push_back(&member.as<ast::FieldSymbol>());
    }
    const auto& symbol = e.as<ast::ValueExpressionBase>().symbol.as<ast::ValueSymbol>();
    const auto& row = sampledInput(symbol, fields, clock, e.sourceRange.start());
    reads.bindings.emplace(binding, static_cast<std::size_t>(&row - design_.sampledInputs.data()));
}

void Lowerer::bindCheckerReads(const ast::Statement& body, SampleReads& reads) {
    using Expr = ast::Expression;
    // The names of static variables and nets that the statements read. What
    // they write, automatic variables and concurrent assertions, which sample
    // by themselves, are left as they are.
    struct Reads
        : ast::ASTVisitor<Reads, ast::VisitFlags::Statements | ast::VisitFlags::Expressions> {
        Reads(Lowerer& lowerer, SampleReads& reads) : lowerer(lowerer), reads(reads) {}
        Lowerer& lowerer;
        SampleReads& reads;
        std::set<const ast::Symbol*> current;  ///< Variables of the event control.
        std::map<const Expr*, const Expr*> bases;

        void handle(const ast::TimedStatement& s) {
            auto names = ast::makeVisitor(
                [&](auto&, const ast::NamedValueExpression& e) { current.insert(&e.symbol); },
                [&](auto&, const ast::HierarchicalValueExpression& e) {
                    current.insert(&e.symbol);
                });
            s.timing.visit(names);
            s.stmt.visit(*this);
        }
        void handle(const ast::ConcurrentAssertionStatement&) {}
        void handle(const ast::ProceduralCheckerStatement&) {}
        void handle(const ast::AssertionInstanceExpression&) {}
        void handle(const ast::AssignmentExpression& e) {
            target(e.left());
            e.right().visit(*this);
        }
        void handle(const ast::CallExpression& e) {
            if (!sampledFunction(e).empty()) return;  // It samples by itself (16.9.3).
            if (isInferredDisable(e)) {
                if (const auto* condition = lowerer.inferredDisable(e)) condition->visit(*this);
                return;
            }
            const auto args = e.arguments();
            const auto* const* called = std::get_if<const ast::SubroutineSymbol*>(&e.subroutine);
            for (std::size_t i = 0; i < args.size(); ++i) {
                const bool ref = called != nullptr && (*called)->getArguments()[i]->direction ==
                                                          ast::ArgumentDirection::Ref;
                ref ? target(*args[i]) : args[i]->visit(*this);
            }
        }
        void handle(const ast::ElementSelectExpression& e) {
            if (!e.value().type->isIntegral()) bases.emplace(&e.value(), &e);
            visitDefault(e);
        }
        void handle(const ast::MemberAccessExpression& e) {
            if (isUnpackedMember(e)) bases.emplace(&e.value(), &e);
            visitDefault(e);
        }
        void handle(const ast::NamedValueExpression& e) { name(e); }
        void handle(const ast::HierarchicalValueExpression& e) { name(e); }

        // The place an assignment writes: only its indices are read.
        void target(const Expr& e) {
            switch (e.kind) {
                case ast::ExpressionKind::NamedValue:
                case ast::ExpressionKind::HierarchicalValue: return;
                case ast::ExpressionKind::ElementSelect: {
                    const auto& select = e.as<ast::ElementSelectExpression>();
                    target(select.value());
                    select.selector().visit(*this);
                    return;
                }
                case ast::ExpressionKind::RangeSelect: {
                    const auto& select = e.as<ast::RangeSelectExpression>();
                    target(select.value());
                    select.left().visit(*this);
                    select.right().visit(*this);
                    return;
                }
                case ast::ExpressionKind::MemberAccess:
                    target(e.as<ast::MemberAccessExpression>().value());
                    return;
                case ast::ExpressionKind::Conversion:
                    target(e.as<ast::ConversionExpression>().operand());
                    return;
                case ast::ExpressionKind::Concatenation:
                    for (const auto* part : e.as<ast::ConcatenationExpression>().operands())
                        target(*part);
                    return;
                case ast::ExpressionKind::Streaming:
                    for (const auto& part : e.as<ast::StreamingConcatenationExpression>().streams())
                        target(part.withExpr ? *part.withExpr : *part.operand);
                    return;
                case ast::ExpressionKind::SimpleAssignmentPattern:
                    for (const auto* part :
                         e.as<ast::SimpleAssignmentPatternExpression>().elements())
                        part->visit(*this);  // Each one is an assignment.
                    return;
                default: e.visit(*this); return;
            }
        }
        void name(const ast::ValueExpressionBase& e) {
            const auto& symbol = e.symbol;
            if ((symbol.kind != ast::SymbolKind::Variable && symbol.kind != ast::SymbolKind::Net &&
                 symbol.kind != ast::SymbolKind::FormalArgument) ||
                !inSlot(symbol) || lowerer.findFrameVar(symbol) || current.contains(&symbol))
                return;
            // The whole of what is read: an integral part, or an array.
            const Expr* whole = &e;
            bool member = false;
            for (auto it = bases.find(whole); it != bases.end(); it = bases.find(whole)) {
                whole = it->second;
                member = member || isUnpackedMember(*whole);
            }
            const auto* type = whole->type.get();
            while (!member &&
                   type->getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType)
                type = type->getArrayElementType();
            if (type->isEvent()) return;
            if (!type->isIntegral() && !type->isFloating() && !isOverlay(*type))
                lowerer.unsupported(e.sourceRange.start(), "nonintegral sampled operand");
            lowerer.bindSampledName(e, bases, std::nullopt, reads);
        }
    } visitor(*this, reads);
    body.visit(visitor);
}

bool Lowerer::currentCast(const ast::Expression& e) {
    const auto* cast = e.as_if<ast::ConversionExpression>();
    return cast != nullptr && cast->isConstCast && !constantValue(e);
}

// The value of such a cast among sampled reads. The predicate of a property
// reads samples only, so there a function of its own reads the value, as a
// function that the property calls would.
Val Lowerer::currentValue(const ast::Expression& cast) {
    const auto at = cast.sourceRange.start();
    const auto type = typeOf(*cast.type, at);
    struct Restore {
        Lowerer& lowerer;
        const SampleReads* reads = std::exchange(lowerer.sampleReads_, nullptr);
        PropertyClock* clock = std::exchange(lowerer.propertyClock_, nullptr);
        std::optional<Body> body;
        ~Restore() {
            lowerer.sampleReads_ = reads;
            lowerer.propertyClock_ = clock;
            if (body) lowerer.b_ = std::move(*body);
        }
    };
    const auto id = sir::SubroutineId{static_cast<std::uint32_t>(design_.subroutines.size())};
    {
        Restore restore{*this};
        if (restore.clock == nullptr) return lowerExpr(cast);
        sir::Subroutine function;
        function.name = "$current." + std::to_string(id.index());
        function.automatic = true;
        function.instance = instance_;
        function.returnType = type;
        function.loc = loc(at);
        function.blocks.resize(1);
        design_.subroutines.push_back(std::move(function));
        Body own;
        own.isSub = true;
        own.sub = id;
        own.scale = b_.scale;
        own.scope = b_.scope;
        restore.body = std::exchange(b_, std::move(own));
        terminate(sir::Op::Ret, {coerce(lowerExpr(cast), type, at).op}, at);
    }
    if (!sir::propertyFunction(design_, id)) unsupported(at, "a const cast of this form here");
    return emit(sir::Op::Call, type, {sir::Operand::subroutine(id)}, at);
}

void Lowerer::bindSampleReads(const ast::Expression& expression,
                              const std::optional<sir::SampleClock>& clock, SampleReads* reads,
                              bool property) {
    // Unpacked bases are allowed only along the path to an integral
    // leaf. Keep the selects in order without evaluating any index here:
    // each index expression gets its own sampled reads (16.5.1). A gate of a
    // history is no sample: the kernel tests it at the clock's change, and it
    // reads static packed storage only.
    const bool gate = reads == nullptr && !property;
    std::map<const ast::Expression*, const ast::Expression*> bases;
    const auto selectBase = [&](const ast::Expression& base, const ast::Expression& select) {
        if (base.kind != ast::ExpressionKind::NamedValue &&
            base.kind != ast::ExpressionKind::HierarchicalValue &&
            base.kind != ast::ExpressionKind::ElementSelect && !isUnpackedMember(base))
            unsupported(select.sourceRange.start(), "a sampled aggregate without static storage");
        bases.emplace(&base, &select);
    };
    auto check = ast::makeVisitor([&](auto& v, const auto& node) {
        if constexpr (std::is_base_of_v<ast::Expression, std::remove_cvref_t<decltype(node)>>) {
            const ast::Expression& e = node;
            const auto at = e.sourceRange.start();
            checkStack(at);
            // A string that a match item passes to its call (16.11), or the key
            // of an associative array.
            if (!gate && e.type->isString() && constantValue(e)) return;
            if (e.kind == ast::ExpressionKind::UnboundedLiteral) return;  // [9:$]
            if (!e.type->isIntegral() && (gate || !e.type->isFloating()) && !bases.contains(&e) &&
                e.kind != ast::ExpressionKind::ValueRange)
                unsupported(at, "nonintegral sampled operand");
            if (const auto* overlay = overlayAround(e)) {
                // The sample is of the whole union, of which this is a part.
                bases.emplace(overlay, &e);
                for (const auto* part = &e; part != overlay;) {
                    if (const auto* select = part->template as_if<ast::ElementSelectExpression>()) {
                        select->selector().visit(v);
                        part = &select->value();
                    } else {
                        part = &part->template as<ast::MemberAccessExpression>().value();
                    }
                }
                overlay->visit(v);
                return;
            }
            switch (e.kind) {
                case ast::ExpressionKind::NamedValue:
                case ast::ExpressionKind::HierarchicalValue: {
                    const auto& sym = e.template as<ast::ValueExpressionBase>().symbol;
                    // Local variables of a property are not sampled (16.10),
                    // nor are the values an instance keeps (16.14.6.1).
                    if (propertyClock_ && sym.kind == ast::SymbolKind::ClockVar) {
                        // The block samples it, with #1step as slang has
                        // checked (16.5.1, 16.18): its value is the
                        // clockvar's, which a history does not keep.
                        if (clock) unsupported(at, "a history of a clocking block input");
                        if (keptSamples_)
                            unsupported(at, "a clocking block input beside a function of the next "
                                            "global tick");
                        propertyClock_->readsClockvar = true;
                        break;
                    }
                    if (sym.kind == ast::SymbolKind::Parameter ||
                        sym.kind == ast::SymbolKind::Specparam ||
                        sym.kind == ast::SymbolKind::EnumValue || assertionLocals_.contains(&sym))
                        break;
                    // An automatic variable is sampled as its current value,
                    // also where a past one is asked for (16.5.1).
                    if (propertyClock_ == nullptr && !property && !gate && findFrameVar(sym)) break;
                    if ((sym.kind != ast::SymbolKind::Variable &&
                         sym.kind != ast::SymbolKind::Net &&
                         sym.kind != ast::SymbolKind::FormalArgument) ||
                        !inSlot(sym) || findFrameVar(sym))
                        unsupported(at, "sampled operand without static packed storage");
                    if (!reads) break;
                    bindSampledName(e, bases, clock, *reads);
                    break;
                }
                case ast::ExpressionKind::ElementSelect: {
                    const auto& select = e.template as<ast::ElementSelectExpression>();
                    if (gate && !constInt(select.selector()))
                        unsupported(at, "runtime selection in a sampled operand");
                    if (const auto& from = select.value().type->getCanonicalType();
                        !gate && (from.kind == ast::SymbolKind::FixedSizeUnpackedArrayType ||
                                  isSampledContainer(from)))
                        selectBase(select.value(), e);
                    break;
                }
                case ast::ExpressionKind::RangeSelect: {
                    const auto& range = e.template as<ast::RangeSelectExpression>();
                    if (gate && (!constInt(range.left()) || !constInt(range.right())))
                        unsupported(at, "runtime selection in a sampled operand");
                    break;
                }
                case ast::ExpressionKind::Call: {
                    const auto& called = e.template as<ast::CallExpression>();
                    const auto name = called.getSubroutineName();
                    if (gate) unsupported(at, "sampled operand of this form");
                    // What a call asks of a container, it asks of the sample.
                    if (called.isSystemCall() && !called.arguments().empty() &&
                        containerQuery(name) &&
                        isSampledContainer(called.arguments()[0]->type->getCanonicalType())) {
                        selectBase(*called.arguments()[0], e);
                        break;
                    }
                    if (called.isSystemCall() && isValueFunction(name)) break;
                    if (called.isSystemCall() &&
                        (name == "$isunknown" || name == "$onehot0" || name == "$onehot" ||
                         name == "$countones" || name == "$countbits" || name == "$signed" ||
                         name == "$unsigned"))
                        break;
                    if (!called.isSystemCall()) {
                        // The actual arguments are visited below and read their
                        // Preponed samples. The body runs on those values when
                        // the attempt evaluates this predicate (16.5.1, 16.6).
                        const auto& fn = definitionOf(*std::get<0>(called.subroutine));
                        if (called.thisClass()) unsupported(at, "a sampled call of a method");
                        // An import has no body to ask; `pure` says it (35.5.2).
                        const bool import = fn.flags.has(ast::MethodFlags::DPIImport);
                        if (import && !fn.flags.has(ast::MethodFlags::Pure))
                            unsupported(at, "a sampled call of an imported function that is not "
                                            "pure");
                        for (const auto* arg : fn.getArguments())
                            if (arg->direction != ast::ArgumentDirection::In ||
                                !(arg->getType().isIntegral() || arg->getType().isFloating()))
                                unsupported(at, "a sampled function argument other than an "
                                                "integral or real input");
                        if (import) break;
                        const auto id = predicateFunction(subroutineOf(fn, at));
                        if (!id)
                            unsupported(at,
                                        "a sampled function that may keep a value between calls");
                        if (!sir::propertyFunction(design_, *id))
                            unsupported(at, "a sampled function outside the pure subset");
                        break;
                    }
                    if (property && isInferredDisable(called)) {
                        if (const auto* condition = inferredDisable(called)) condition->visit(v);
                        return;
                    }
                    // End points of sequences are current values (16.13.6);
                    // the simulation time is that of the match.
                    if (!clock && propertyClock_ != nullptr &&
                        sequenceMethods_.contains({&e, propertyClock_}))
                        return;
                    if (property && called.isSystemCall() && called.arguments().empty() &&
                        (name == "$time" || name == "$stime" || name == "$realtime")) {
                        if (keptSamples_)
                            unsupported(at, std::string(name) +
                                                " beside a function of the next global tick");
                        return;
                    }
                    // A sampled-value function binds its own reads when it is
                    // lowered (lowerSampled), on the property's clock.
                    if (property && propertyClock_ && !sampledFunction(called).empty()) {
                        bindSampleReads(*called.arguments()[0], std::nullopt, nullptr, true);
                        return;
                    }
                    unsupported(at, "sampled operand of this form");
                }
                case ast::ExpressionKind::UnaryOp:
                    // Check only the operator here. Its operand is visited
                    // below with the property's own sampled-call rules.
                    if (ast::OpInfo::isLValue(e.template as<ast::UnaryExpression>().op))
                        unsupported(at, "effectful sampled operand");
                    break;
                case ast::ExpressionKind::RealLiteral:
                case ast::ExpressionKind::TimeLiteral:
                case ast::ExpressionKind::IntegerLiteral:
                case ast::ExpressionKind::UnbasedUnsizedIntegerLiteral: break;
                case ast::ExpressionKind::Conversion:
                    if (capturedCasts_.contains(&e) || currentCast(e)) return;
                    if (const auto* value = singleElementCast(e)) {
                        if (value->kind != ast::ExpressionKind::NamedValue &&
                            value->kind != ast::ExpressionKind::HierarchicalValue)
                            unsupported(at, "a sampled container without static storage");
                        bases.emplace(value, &e);
                    }
                    break;
                case ast::ExpressionKind::MemberAccess:
                    if (isUnpackedMember(e))
                        selectBase(e.template as<ast::MemberAccessExpression>().value(), e);
                    break;
                case ast::ExpressionKind::BinaryOp:
                case ast::ExpressionKind::ConditionalOp:
                case ast::ExpressionKind::Inside:
                case ast::ExpressionKind::Dist:
                case ast::ExpressionKind::ValueRange:
                case ast::ExpressionKind::Concatenation:
                case ast::ExpressionKind::Replication: break;
                // The format of a call of a match item, and the target of
                // the assignment operator of one (16.10, 16.11).
                case ast::ExpressionKind::StringLiteral:
                case ast::ExpressionKind::LValueReference:
                    if (property) break;
                    unsupported(at, "sampled operand of this form");
                default: unsupported(at, "sampled operand of this form");
            }
        }
        v.visitDefault(node);
    });
    expression.visit(check);
}

Val Lowerer::lowerSampled(const ast::CallExpression& call) {
    const auto sl = call.sourceRange.start();
    const auto& expression = *call.arguments()[0];
    struct RestoreReads {
        const SampleReads*& context;
        const SampleReads* saved;
        ~RestoreReads() { context = saved; }
    } restore{sampleReads_, std::exchange(sampleReads_, nullptr)};
    const auto name = sampledFunction(call);
    // Whether the value goes from `before` to `after` as the name says.
    const auto compared = [&](bool changesTo, bool one, bool same, const Val& before,
                              const Val& after) {
        const bool real = !sir::isIntegral(after.type);
        if (!changesTo) {
            const auto op =
                real ? (same ? sir::Op::Eq : sir::Op::Ne) : (same ? sir::Op::Ceq : sir::Op::Cne);
            return emit(op, sir::u2(1), {after.op, before.op}, sl);
        }
        // A real has no least significant bit (6.12.1).
        if (real) error(sl, std::string(name) + " does not take a real operand");
        // The least significant bit changed to 1 (or 0) from any other value.
        const auto lsb = [&](const Val& v) {
            return emit(sir::Op::Partsel, sir::isFourState(v.type) ? sir::u4(1) : sir::u2(1),
                        {v.op, constant(sir::u2(32), 0).op}, sl);
        };
        const auto bit =
            constant(sir::isFourState(after.type) ? sir::u4(1) : sir::u2(1), one ? 1 : 0);
        const auto now = emit(sir::Op::Ceq, sir::u2(1), {lsb(after).op, bit.op}, sl);
        const auto was = emit(sir::Op::Cne, sir::u2(1), {lsb(before).op, bit.op}, sl);
        return emit(sir::Op::And, sir::u2(1), {now.op, was.op}, sl);
    };
    SampleReads reads;
    if (ast::SemanticFacts::isGlobalFutureSampledValueFunc(call.getKnownSystemName())) {
        if (!keptSamples_) unsupported(sl, "a function of the next global tick here");
        bindSampleReads(expression, std::nullopt, &reads);
        sampleReads_ = &reads;
        reads.future = true;
        auto next = lowerExpr(expression);
        if (name == "$future") return next;
        reads.future = false;
        const bool rising = name == "$rising";
        return compared(rising || name == "$falling", rising, name == "$steady",
                        lowerExpr(expression), next);
    }
    const auto clock = sampleClock(call);
    bindSampleReads(expression, clock, &reads);
    sampleReads_ = &reads;
    if (!clock) return lowerExpr(expression);
    // An expression inside $past is evaluated at the requested tick.
    // A cast at the current tick could have a different bit-stream size.
    Val current{};
    if (name != "$past") current = lowerExpr(expression);
    // $past(e, n) reads the sample n clock events back; each row keeps that
    // many (16.9.3).
    unsigned depth = 1;
    if (name == "$past" && call.arguments().size() >= 2 &&
        call.arguments()[1]->kind != ast::ExpressionKind::EmptyArgument) {
        const auto ticks = constInt(*call.arguments()[1]);
        if (!ticks || *ticks < 1 || *ticks > kMaxPastTicks)
            unsupported(sl, "$past of this number of clock ticks");
        depth = static_cast<unsigned>(*ticks);
    }
    for (const auto& [read, index] : reads.bindings) {
        auto& row = design_.sampledInputs[index];
        if (!row.clock) continue;
        auto& earlier = row.clock->earlier;
        while (earlier.size() + 1 < depth)
            earlier.push_back(sampleStorage(row.current, row.instance));
    }
    reads.depth = depth;
    auto previous = lowerExpr(expression);
    if (name == "$past") return previous;
    return compared(name == "$rose" || name == "$fell", name == "$rose", name == "$stable",
                    previous, current);
}

}  // namespace kirimasim::front
