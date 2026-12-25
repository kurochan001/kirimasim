// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
// The functions that give the objects of VPI that are expressions their values
// (IEEE 1800-2023 37.3.5; VPI_SPEC.md, "Values of expressions"). The meaning
// of an expression stays in one place, lowerExpr. The functions are made last,
// when the design is complete, and add nothing to it but themselves.
#include <algorithm>
#include <concepts>
#include <cstdint>
#include <map>
#include <set>
#include <string_view>
#include <utility>

#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/symbols/VariableSymbols.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {
namespace {
// What these give belongs to a clock, an attempt of an assertion, a call of an
// application or a solver, and not to the state of the design.
constexpr std::string_view boundSystemNames[] = {
    "$sampled",       "$rose",           "$fell",
    "$stable",        "$changed",        "$past",
    "$rose_gclk",     "$fell_gclk",      "$stable_gclk",
    "$changed_gclk",  "$past_gclk",      "$future_gclk",
    "$rising_gclk",   "$falling_gclk",   "$steady_gclk",
    "$changing_gclk", "$inferred_clock", "$inferred_disable",
    "$global_clock",  "triggered",       "matched",
    "randomize"};
// The calls that only compute, whatever their arguments are. Most others
// execute statements or can fail.
constexpr std::string_view computingNames[] = {
    "$signed", "$unsigned",   "$bits",       "$clog2",           "$countones",
    "$onehot", "$onehot0",    "$isunknown",  "$countbits",       "$itor",
    "$rtoi",   "$bitstoreal", "$realtobits", "$shortrealtobits", "$bitstoshortreal"};
// The built-in methods that change nothing. Lowering has no use for knowing
// this and takes a method for one that does (changesItself).
constexpr std::string_view readingMethods[] = {"size",         "num",
                                               "exists",       "name",
                                               "sum",          "product",
                                               "and",          "or",
                                               "xor",          "min",
                                               "max",          "unique",
                                               "unique_index", "map",
                                               "find",         "find_index",
                                               "find_first",   "find_first_index",
                                               "find_last",    "find_last_index",
                                               "first",        "last",
                                               "next",         "prev"};
bool onlyReads(const ast::Expression& e) {
    const auto* call = e.as_if<ast::CallExpression>();
    if (call == nullptr || !call->isSystemCall() || call->arguments().empty() ||
        !std::ranges::contains(readingMethods, call->getSubroutineName()))
        return false;
    // Those of an associative array write the index that they find (7.9).
    return !call->arguments()[0]->type->isAssociativeArray() || call->arguments().size() == 1 ||
           call->getSubroutineName() == "exists";
}
/// Whether a select or a member of this always is something: a handle can be
/// null, a container can end before a position, and the tag of a union can
/// name another member.
bool fixed(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    if (t.isIntegral()) return !t.isTaggedUnion();
    return t.isUnpackedStruct() || t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType;
}
}  // namespace

/// Walks an expression once. Each part is judged by itself, and passes what
/// it is to what it is in.
class ExpressionJudge : public ast::ASTVisitor<ExpressionJudge, ast::VisitFlags::Expressions> {
public:
    ExpressionJudge(Lowerer& lowerer, Lowerer::Judgements& into) : l_(lowerer), into_(into) {}

    template <std::derived_from<ast::Expression> T> void handle(const T& e) {
        const auto depth = around_.size();
        around_.push_back({});
        if constexpr (std::is_same_v<T, ast::CallExpression>) call(e, depth);
        if constexpr (std::is_same_v<T, ast::NamedValueExpression> ||
                      std::is_same_v<T, ast::HierarchicalValueExpression>)
            name(e.symbol);
        if constexpr (std::is_same_v<T, ast::AssertionInstanceExpression> ||
                      std::is_same_v<T, ast::DistExpression>)
            around_.back().state = false;
        if constexpr (std::is_same_v<T, ast::ElementSelectExpression> ||
                      std::is_same_v<T, ast::RangeSelectExpression> ||
                      std::is_same_v<T, ast::MemberAccessExpression>)
            if (!fixed(*e.value().type)) around_.back().harmless = false;
        if (changesItself(e, &l_.effects_) && !onlyReads(e)) {
            around_.back().effects = true;
            around_.back().harmless = false;
        }
        if constexpr (!std::is_same_v<T, ast::AssertionInstanceExpression>) visitDefault(e);
        const auto found = around_.back();
        around_.pop_back();
        // The variable of a `with` belongs to the call that declares it.
        into_.try_emplace(&e, Lowerer::Judgement{found.state && found.declared >= depth,
                                                 found.harmless, found.effects});
        if (depth == 0) return;
        auto& outer = around_.back();
        outer.state &= found.state;
        outer.harmless &= found.harmless;
        outer.effects |= found.effects;
        outer.declared = std::min(outer.declared, found.declared);
    }

private:
    struct Found {
        bool state = true, harmless = true, effects = false;
        /// The depth of the outermost call whose variable is named in it.
        std::size_t declared = SIZE_MAX;
    };
    void name(const ast::Symbol& symbol) {
        const auto* variable = symbol.as_if<ast::VariableSymbol>();
        if (variable == nullptr) return;
        if (const auto own = own_.find(&symbol); own != own_.end())
            around_.back().declared = own->second;
        else if (symbol.kind == ast::SymbolKind::LocalAssertionVar ||
                 variable->lifetime == ast::VariableLifetime::Automatic)
            around_.back().state = false;
    }
    void call(const ast::CallExpression& call, std::size_t depth) {
        auto& at = around_.back();
        if (!call.isSystemCall()) {
            at.harmless = false;
            const auto& routine = *std::get<0>(call.subroutine);
            // A method of `this`.
            if (call.thisClass() == nullptr && !routine.flags.has(ast::MethodFlags::Static) &&
                routine.getParentScope()->asSymbol().kind == ast::SymbolKind::ClassType)
                at.state = false;
            return;
        }
        const auto called = call.getSubroutineName();
        if (!std::ranges::contains(computingNames, called)) at.harmless = false;
        if (std::ranges::contains(boundSystemNames, called) ||
            std::ranges::contains(l_.foreignRoutines_, called, &ForeignRoutine::name))
            at.state = false;
        if (const auto* with = std::get_if<ast::CallExpression::IteratorCallInfo>(
                &std::get<1>(call.subroutine).extraInfo);
            with != nullptr && with->iterVar != nullptr)
            own_.insert_or_assign(with->iterVar, depth);
    }

    Lowerer& l_;
    Lowerer::Judgements& into_;
    std::vector<Found> around_;
    std::map<const ast::Symbol*, std::size_t> own_;
};

void Lowerer::judge(const ast::Expression& e, Judgements& into) {
    ExpressionJudge judge(*this, into);
    e.visit(judge);
}

std::optional<sir::InstanceId> Lowerer::instanceAround(const ast::Scope& scope) const {
    for (const auto* at = &scope; at != nullptr; at = at->asSymbol().getParentScope()) {
        if (const auto* instance = instanceOfBody(at->asSymbol())) {
            const auto known = instanceIds_.find(instance);
            if (known == instanceIds_.end()) return std::nullopt;
            return known->second;
        }
        if (const auto known = scopeRows_.find(&at->asSymbol()); known != scopeRows_.end())
            return known->second;
    }
    return std::nullopt;
}

sir::SubroutineId Lowerer::stateFunction(const ast::Expression& e, const ast::Scope& scope,
                                         sir::InstanceId instance, Parts* parts,
                                         const ast::Expression* queue) {
    const auto at = e.sourceRange.start();
    const auto type =
        e.kind == ast::ExpressionKind::UnboundedLiteral ? sir::s4(64) : typeOf(*e.type, at);
    return valueFunction(type, at, scope, instance, parts, [&] {
        if (queue == nullptr) return lowerExpr(e);
        const auto held = indexContainer(*queue, at);
        return containerIndex(e, held, held.type, at);
    });
}

sir::SubroutineId Lowerer::drivenFunction(const ast::Symbol& assign, const ast::Expression* target,
                                          const ast::Scope& scope, sir::InstanceId instance) {
    const auto known = delayedAssigns_.find(&assign);
    if (known == delayedAssigns_.end()) return sir::kNone;
    if (writers_.empty()) {
        writers_.resize(design_.slots.size());
        for (const auto& process : design_.processes) {
            std::set<std::uint32_t> written;
            for (const auto& part : process.writes)
                if (written.insert(part.slot.index()).second) ++writers_[part.slot.index()];
        }
    }
    const auto* net = assign.as_if<ast::ValueSymbol>();
    const auto& type = net != nullptr ? net->getType() : *target->type;
    const auto at = net != nullptr ? net->location : target->sourceRange.start();
    const auto id = valueFunction(typeOf(type, at), at, scope, instance, nullptr, [&] {
        if (net == nullptr) return lowerExpr(*target);
        return emit(sir::Op::Load, typeOf(type, at), {sir::Operand::slot(slotOf(*net, at))}, at);
    });
    if (id == sir::kNone) return id;
    // A driver among others has a slot of its own for what it drives. When the
    // net has another writer, such as a force, and one driver, no slot has it.
    bool found = true;
    const auto& writes = design_.process(known->second).writes;
    for (auto& block : design_.subroutine(id).blocks)
        for (auto& in : block.instrs)
            for (auto& operand : in.operands) {
                if (operand.kind != sir::Operand::Kind::Slot) continue;
                const auto slot = operand.asSlot();
                const auto own = std::ranges::find_if(writes, [&](const sir::SlotRange& part) {
                    return part.slot == slot || design_.slot(part.slot).driverOf == slot;
                });
                if (own == writes.end() || (own->slot == slot && writers_[slot.index()] > 1))
                    found = false;
                else
                    operand.id = own->slot.index();
            }
    if (!found) {
        design_.subroutines.pop_back();
        return sir::kNone;
    }
    return id;
}

sir::SubroutineId Lowerer::valueFunction(sir::Type type, slang::SourceLocation at,
                                         const ast::Scope& scope, sir::InstanceId instance,
                                         Parts* parts, slang::function_ref<Val()> value) {
    const auto id = sir::SubroutineId{static_cast<std::uint32_t>(design_.subroutines.size())};
    sir::Subroutine function;
    function.name = "$value" + std::to_string(id.index());
    function.automatic = true;
    function.instance = instance;
    function.returnType = type;
    function.loc = loc(at);
    function.blocks.resize(1);
    design_.subroutines.push_back(std::move(function));
    const auto slots = design_.slots.size(), processes = design_.processes.size();
    // What the design does not run, such as the call of a function that only a
    // constant needs, cannot be added now. The expression has no value then.
    const auto errors = numErrors_, warnings = numWarnings_, texts = diags_.size();
    const auto first = firstError_;
    Body saved = std::exchange(b_, Body{});
    const auto* around = std::exchange(evalSymbol_, &scope.asSymbol());
    const auto outer = std::exchange(instance_, instance);
    auto* const outerParts = std::exchange(parts_, parts);
    b_.isSub = true;
    b_.sub = id;
    b_.scale = timeScaleOf(scope);
    complete_ = true;
    bool made = true;
    try {
        terminate(sir::Op::Ret, {coerce(value(), type, at).op}, at);
    } catch (const Unsupported&) {
        made = false;
    }
    complete_ = false;
    parts_ = outerParts;
    b_ = std::move(saved);
    evalSymbol_ = around;
    instance_ = outer;
    if (made && numErrors_ == errors && design_.subroutines.size() == id.index() + 1 &&
        design_.slots.size() == slots && design_.processes.size() == processes)
        return id;
    numErrors_ = errors;
    numWarnings_ = warnings;
    diags_.resize(texts);
    firstError_ = first;
    design_.subroutines.resize(id.index());
    return sir::kNone;
}
}  // namespace kirimasim::front
