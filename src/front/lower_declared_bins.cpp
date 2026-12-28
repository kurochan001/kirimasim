// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Bins that read values of the run: arguments of the covergroup that are not
// constant and constants of an object (IEEE 1800-2023 19.3, 19.5, 8.19). The
// record of such a coverpoint has its declarations, and each construction
// lays them out (SIR_SPEC, "Bins the kernel matches"; sir/coverage_bins.h).

#include "coverage_ranges.h"
#include "kirimasim/sir/coverage_layout.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/symbols/CoverSymbols.h"

#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace kirimasim::front {
using slang::SVInt;

bool Lowerer::readsRunValue(const ast::CovergroupType& group, const ast::Expression& e) const {
    ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
    bindCoverageArguments(context);
    // Any other value that is not constant has its own diagnostics.
    return !e.eval(context) && namesRunValue(group, e);
}

bool Lowerer::namesRunValue(const ast::CovergroupType& group, const ast::Expression& e) const {
    bool names = false;
    e.visit(ast::makeVisitor(
        [&](auto& v, const ast::NamedValueExpression& n) {
            names = names || n.symbol.kind == ast::SymbolKind::FormalArgument ||
                    n.symbol.kind == ast::SymbolKind::ClassProperty;
            v.visitDefault(n);
        },
        [&](auto& v, const ast::MemberAccessExpression& n) {
            names = names || n.member.kind == ast::SymbolKind::ClassProperty;  // this.K
            v.visitDefault(n);
        },
        [&](auto& v, const ast::CallExpression& call) {
            const auto* const* method = std::get_if<const ast::SubroutineSymbol*>(&call.subroutine);
            names = names || (method && (*method)->thisVar);
            // As $bits, which does not read the value that it names.
            if (!method) {
                ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
                if (call.eval(context)) return;
            }
            v.visitDefault(call);
        }));
    return names;
}

bool Lowerer::laysOutAtConstruction(const ast::CovergroupType& group) {
    if (!group.getArguments().empty()) return true;
    const auto [known, first] = coverageRuns_.try_emplace(&group, false);
    if (!first) return known->second;
    bool reads = false;
    const auto look = [&](const ast::Expression* e) {
        if (!e || e->unwrapImplicitConversions().kind == ast::ExpressionKind::UnboundedLiteral)
            return;
        if (const auto* range = e->as_if<ast::ValueRangeExpression>())
            reads = reads || readsRunValue(group, range->left()) ||
                    readsRunValue(group, range->right());
        else
            reads = reads || readsRunValue(group, *e);
    };
    for (const auto& member : coverageItems(group)) {
        if (const auto* cross = member.symbol->as_if<ast::CoverCrossSymbol>())
            for (const auto* bin : coverageCrossBins(*cross))
                if (const auto* e = bin->getCrossSelectExpr())
                    reads = reads || selectReadsRunValue(group, *e);
        const auto* point = member.symbol->as_if<ast::CoverpointSymbol>();
        if (!point) continue;
        for (const auto& bin : point->membersOfType<ast::CoverageBinSymbol>()) {
            look(bin.getNumberOfBinsExpr());
            look(bin.getSetCoverageExpr());
            if (const auto* with = bin.getWithExpr()) reads = reads || namesRunValue(group, *with);
            for (const auto* e : bin.getValues())
                look(e);
            for (const auto& set : bin.getTransList())
                for (const auto& list : set) {
                    look(list.repeatFrom);
                    look(list.repeatTo);
                    for (const auto* e : list.items)
                        look(e);
                }
        }
    }
    return coverageRuns_.at(&group) = reads;
}

SVInt Lowerer::writtenCoverageBound(const ast::CovergroupType& group, const ast::Expression& e,
                                    const CoveragePoint& point) {
    const auto& raw = e.unwrapImplicitConversions();
    auto value = coverageInteger(group, raw);
    if (raw.kind != ast::ExpressionKind::UnbasedUnsizedIntegerLiteral) return value;
    if (!value.hasUnknown()) return coverageInteger(group, e);
    const bool z = exactlyEqual(value, SVInt::createFillZ(value.getBitWidth(), false));
    return z ? SVInt::createFillZ(point.width, point.isSigned)
             : SVInt::createFillX(point.width, point.isSigned);
}

void Lowerer::checkRunPoint(const CoveragePoint& point, slang::SourceLocation at) {
    if (point.real) unsupported(at, "a bin of a real coverpoint that reads values of the run");
    if (point.width > 64)
        unsupported(at, "a bin of a coverpoint wider than 64 bits that reads values of the run");
}

std::optional<Lowerer::CoveragePoint::RunValue>
Lowerer::runCoverageValue(const ast::CovergroupType& group, const ast::Expression& entry,
                          const CoveragePoint& point, bool wildcard) {
    const auto* range = entry.as_if<ast::ValueRangeExpression>();
    const auto unbounded = [](const ast::Expression& e) {
        return e.unwrapImplicitConversions().kind == ast::ExpressionKind::UnboundedLiteral;
    };
    const auto reads = [&](const ast::Expression& e) {
        return !unbounded(e) && readsRunValue(group, e);
    };
    if (range ? !reads(range->left()) && !reads(range->right()) : !reads(entry))
        return std::nullopt;
    const auto at = entry.sourceRange.start();
    checkRunPoint(point, at);
    if (range && range->rangeKind != ast::ValueRangeKind::Simple)
        unsupported(at, "a tolerance range that reads values of the run");
    const auto bound = [&](const ast::Expression& e, bool highest) -> CoveragePoint::RunBound {
        if (unbounded(e))
            return {sir::binTypeLimit<SVInt>(point.width, point.isSigned, highest), nullptr};
        if (reads(e)) return {std::nullopt, &e.unwrapImplicitConversions()};
        return {writtenCoverageBound(group, e, point), nullptr};
    };
    CoveragePoint::RunValue out;
    out.at = at;
    if (range) {
        out.kind = "range";
        out.low = bound(range->left(), false);
        out.high = bound(range->right(), true);
    } else {
        out.kind = wildcard ? "pattern" : "value";
        out.low = bound(entry, false);
    }
    return out;
}

Lowerer::CoveragePoint::RunValue Lowerer::runCoverageSet(const ast::CoverageBinSymbol& bin,
                                                         const ast::Expression& set,
                                                         const CoveragePoint& point) {
    const auto at = set.sourceRange.start();
    checkRunPoint(point, at);
    if (!set.type->getArrayElementType()->isIntegral())
        unsupported(at, "nonconstant or nonintegral coverage bin set");
    CoveragePoint::RunValue out;
    out.kind = bin.isWildcard ? "pattern elements" : "elements";
    out.at = at;
    out.low.expression = &set;
    return out;
}

Val Lowerer::coverageSetElements(const ast::Expression& set) {
    const auto sl = set.sourceRange.start();
    const auto& element = *set.type->getArrayElementType();
    return joinedElements(set, element, {queueOf(typeOf(element, sl), sl)}, sl).front();
}

Val Lowerer::keptBits(const Val& count, const ast::Expression& clause,
                      slang::function_ref<void(const Val&)> bind) {
    const auto sl = clause.sourceRange.start();
    const auto bit = sir::u2(1);
    const auto kept = elementBuffers({queueOf(bit, sl)}, sl).front();
    eachPosition(
        count,
        [&](const Val& at) {
            bind(at);
            const auto value = lowerExpr(clause);
            const auto truth = emit(sir::Op::Truth, sir::isFourState(value.type) ? sir::u4(1) : bit,
                                    {value.op}, sl);
            const auto keeps = emit(sir::Op::Ceq, bit, {truth.op, constant(truth.type, 1).op}, sl);
            emitVoid(sir::Op::QueuePushBack,
                     {sir::Operand::typeRow(kept.type.detail), kept.receiver.op, keeps.op}, sl);
        },
        sl);
    return bufferValue(kept, sl);
}

Val Lowerer::keptCoverageMembers(const CoveragePoint::RunBin& bin, sir::Type type,
                                 std::span<const sir::Operand> values) {
    std::vector<sir::Operand> args{sir::Operand::str("$coverage.members"), constant(type, 0).op};
    args.insert(args.end(), values.begin(), values.end());
    const auto members = emit(sir::Op::Syscall, queueOf(type, bin.at), std::move(args), bin.at);
    const auto sl = bin.with->sourceRange.start();
    const auto kept = keptBits(
        emit(sir::Op::ContainerSize, sir::u2(64), {members.op}, sl), *bin.with, [&](const Val& at) {
            if (bin.iterator)
                iterators_.insert_or_assign(
                    bin.iterator, emit(sir::Op::ContainerRead, type, {members.op, at.op}, sl));
        });
    if (bin.iterator) iterators_.erase(bin.iterator);
    return kept;
}

Lowerer::CoveragePoint::RunBound Lowerer::runCoverageCount(const ast::CovergroupType& group,
                                                           const ast::Expression& e) {
    if (readsRunValue(group, e)) return {std::nullopt, &e.unwrapImplicitConversions()};
    return {SVInt(64, coverageCount(group, e), false), nullptr};
}

std::vector<Lowerer::CoveragePoint::RunBin>
Lowerer::declaredRunBins(const ast::CovergroupType& group, CoveragePoint& item,
                         const std::vector<const ast::CoverageBinSymbol*>& symbols,
                         const std::vector<sir::DeclaredBins<SVInt>>& declarations,
                         std::vector<CoveragePoint::RunBin> bins,
                         const std::vector<const ast::CoverageBinSymbol*>& defaults,
                         bool distributeFirst) {
    using Declared = sir::DeclaredBins<SVInt>;
    using RunBin = CoveragePoint::RunBin;
    item.distributesFirst = distributeFirst;
    const auto place = [&](RunBin& bin, const ast::CoverageBinSymbol& symbol) {
        bin.symbol = &symbol;
        bin.name = symbol.name;
        bin.at = symbol.location;
        const auto at = std::ranges::find(item.guards, symbol.getIffExpr());
        if (at != item.guards.end())
            bin.guard = static_cast<std::uint32_t>(at - item.guards.begin());
    };
    std::vector<RunBin> out;
    for (std::size_t k = 0; k < declarations.size(); ++k) {
        const auto& d = declarations[k];
        auto& bin = bins[k];
        place(bin, *symbols[k]);
        bin.kind = d.role == Declared::Role::Counted   ? "bins"
                   : d.role == Declared::Role::Ignored ? "ignore_bins"
                                                       : "illegal_bins";
        bin.form = static_cast<std::uint32_t>(d.form);
        if (d.form == Declared::Form::Shared && !bin.size.expression) {
            if (d.size == 0) unsupported(bin.at, "zero-sized coverage bin array");
            bin.size.value = SVInt(64, d.size, false);
        }
        // distribute_first shares values out before the clause takes some away
        // (19.7.1): the construction does both.
        if (d.with && !(d.form == Declared::Form::Shared && distributeFirst)) {
            bin.with = nullptr;
            bin.values.assign(1, {});
            auto& held = bin.values.front().held;
            for (std::size_t i = 0; i < d.with->values.size(); ++i)
                if (const auto& v = d.with->values[i]; d.with->kept[i])
                    held.push_back({v, v, false, v.hasUnknown()});
        } else if (bin.values.empty()) {
            bin.values.emplace_back().held = d.ranges;  // Of a set expression.
        }
        out.push_back(std::move(bin));
    }
    for (auto& automatic : item.bins) {
        auto& bin = out.emplace_back();
        bin.name = sir::binNameText(automatic.name);
        bin.at = item.symbol->location;
        bin.values.emplace_back().held = std::move(automatic.ranges);
    }
    item.bins.clear();
    for (const auto* symbol : defaults) {
        auto& bin = out.emplace_back();
        place(bin, *symbol);
        const bool illegal = symbol->binsKind == ast::CoverageBinSymbol::IllegalBins;
        if (symbol->isDefaultSequence) {
            bin.kind = illegal ? "illegal default sequence" : "default sequence";
            continue;
        }
        bin.kind = illegal ? "illegal default" : "default";
        if (illegal || !symbol->isArray) continue;
        const auto* size = symbol->getNumberOfBinsExpr();
        bin.form = size ? 2 : 1;
        if (!size) continue;
        bin.size = runCoverageCount(group, *size);
        if (bin.size.value && *bin.size.value == 0)
            unsupported(bin.at, "zero-sized coverage bin array");
    }
    return out;
}

void Lowerer::checkCoverageActuals(const ast::Expression& e, slang::SourceLocation site) {
    e.visit(ast::makeVisitor([&](auto& v, const ast::NamedValueExpression& n) {
        if (n.symbol.kind == ast::SymbolKind::FormalArgument && !iterators_.contains(&n.symbol))
            unsupported(site, "a covergroup argument that its bins or options read without a "
                              "constant actual");
        v.visitDefault(n);
    }));
}

void Lowerer::appendRunBound(const CoveragePoint::RunBound& bound, slang::SourceLocation at,
                             slang::SourceLocation site, std::vector<sir::Operand>& args) {
    if (bound.value) {
        const auto width = bound.value->getBitWidth();
        const auto own = bound.value->isSigned() ? sir::s4(width) : sir::u4(width);
        args.push_back(constantFrom(slang::ConstantValue(*bound.value), own, at).op);
        return;
    }
    checkCoverageActuals(*bound.expression, site);
    const auto value = lowerExpr(*bound.expression);
    if (!sir::isIntegral(value.type)) unsupported(at, "nonintegral covergroup value");
    args.push_back(value.op);
}

void Lowerer::appendRunValues(const std::vector<CoveragePoint::RunValue>& values, sir::Type type,
                              slang::SourceLocation site, std::vector<sir::Operand>& args) {
    const auto u32 = [&](std::uint32_t n) { args.push_back(constant(sir::u2(32), n).op); };
    std::uint32_t count = 0;
    for (const auto& value : values)
        count += value.kind ? 1 : static_cast<std::uint32_t>(value.held.size());
    u32(count);
    for (const auto& value : values) {
        if (!value.kind) {
            appendHeldRanges(args, value.held, type, site);
            continue;
        }
        args.push_back(sir::Operand::str(value.kind));
        const auto source = loc(value.at);
        for (const auto n : {source.file, source.line, source.column})
            u32(n);
        if (std::string_view(value.kind).ends_with("elements")) {
            checkCoverageActuals(*value.low.expression, site);
            args.push_back(coverageSetElements(*value.low.expression).op);
            continue;
        }
        appendRunBound(value.low, value.at, site, args);
        if (value.high.value || value.high.expression)
            appendRunBound(value.high, value.at, site, args);
    }
}

void Lowerer::appendDeclaredBins(const CoveragePoint& item, slang::SourceLocation site,
                                 std::vector<sir::Operand>& args, std::set<std::uint32_t>& guards) {
    const auto sl = item.symbol->location;
    const auto type = coverageType(item, sl);
    const auto u32 = [&](std::uint32_t n) { args.push_back(constant(sir::u2(32), n).op); };
    const auto text = [&](std::string s) { args.push_back(sir::Operand::str(std::move(s))); };
    const auto place = [&](slang::SourceLocation at) {
        const auto source = loc(at);
        for (const auto n : {source.file, source.line, source.column})
            u32(n);
    };
    text("declared bins");
    args.push_back(constant(type, 0).op);
    u32((item.detectOverlap ? 1U : 0U) | (item.distributesFirst ? 2U : 0U));
    const auto rules = coverageBinType(item.symbol->as<ast::CoverpointSymbol>().getType());
    u32(static_cast<std::uint32_t>(rules.constants.size()));
    for (const auto& [value, name] : rules.constants) {
        args.push_back(constantFrom(slang::ConstantValue(value), type, sl).op);
        text(name);
    }
    u32(static_cast<std::uint32_t>(item.run.size()));
    for (const auto& bin : item.run) {
        const std::string_view kind = bin.kind;
        text(std::string(kind));
        text(bin.name);
        place(bin.at);
        u32(bin.guard);
        guards.insert(bin.guard);
        u32(bin.form);
        if (bin.form == 2) appendRunBound(bin.size, bin.at, site, args);
        if (kind.find("default") != std::string_view::npos) continue;
        if (bin.alternatives.empty()) {
            const auto first = args.size();
            appendRunValues(bin.values, type, site, args);
            // The clause takes the same operands, which are evaluated once.
            const std::vector<sir::Operand> list(args.begin() + static_cast<std::ptrdiff_t>(first),
                                                 args.end());
            u32(bin.with ? 1 : 0);
            if (!bin.with) continue;
            checkCoverageActuals(*bin.with, site);
            args.push_back(keptCoverageMembers(bin, type, list).op);
            continue;
        }
        u32(static_cast<std::uint32_t>(bin.alternatives.size()));
        for (const auto& alternative : bin.alternatives) {
            u32(static_cast<std::uint32_t>(alternative.size()));
            for (const auto& step : alternative) {
                u32(step.kind);
                appendRunBound(step.min, bin.at, site, args);
                appendRunBound(step.max, bin.at, site, args);
                appendRunValues(step.values, type, site, args);
            }
        }
    }
}
}  // namespace kirimasim::front
