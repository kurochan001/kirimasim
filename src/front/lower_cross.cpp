// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The bins of a cross (IEEE 1800-2023 19.6; ASSERTION_COVERAGE_SPEC, "Crosses
// of P5.5"): each select expression is a set of tuples of the points' bins,
// computed here once by the rules of coverage_cross.h, and sent to the kernel
// as boxes of bin ordinals.

#include "coverage_ranges.h"
#include "kirimasim/sir/coverage_cross.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/symbols/CoverSymbols.h"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace kirimasim::front {
using slang::SVInt;

std::optional<std::uint64_t> Lowerer::coverageMatches(const ast::CovergroupType& group,
                                                      const ast::Expression* e) {
    // The number of value tuples a `matches` clause asks for, or nothing for
    // `$`, which asks for all of them (19.6.1.2).
    if (!e) return 1;
    if (e->unwrapImplicitConversions().kind == ast::ExpressionKind::UnboundedLiteral)
        return std::nullopt;
    const auto value = coverageInteger(group, *e);
    const auto n = value.as<std::uint64_t>();
    if (!n || *n == 0 || (value.isSigned() && value.isNegative()))
        declarationError(e->sourceRange.start(),
                         "a matches count must be a positive integer or $ (19.6.1.2)");
    return n;
}

void Lowerer::coverageCross(const ast::CovergroupType& group, const CoverageLayout& layout,
                            CoveragePoint& item, const ast::CoverCrossSymbol& cross) {
    std::vector<std::uint32_t> points;
    for (const auto* target : cross.targets) {
        const auto it = std::ranges::find(layout.items, static_cast<const ast::Symbol*>(target),
                                          &CoveragePoint::symbol);
        if (it == layout.items.end()) unsupported(cross.location, "forward cross target");
        const auto p = static_cast<std::uint32_t>(it - layout.items.begin());
        if (std::ranges::find(points, p) != points.end())
            unsupported(cross.location, "a cross that names a coverpoint twice");
        points.push_back(p);
    }
    if (points.size() < 2 || points.size() > 64) unsupported(cross.location, "cross of this arity");
    item.left = points[0];
    item.right = points[1];
    if (points.size() > 2) item.points = points;
    std::vector<const ast::CoverageBinSymbol*> declared;
    for (const auto& body : cross.membersOfType<ast::CoverCrossBodySymbol>())
        for (const auto& bin : body.membersOfType<ast::CoverageBinSymbol>())
            declared.push_back(&bin);
    if (declared.empty()) return;

    // The declarations of a point are the ordinals of its bins' symbols.
    using Tuples = sir::CrossTuples<SVInt>;
    using Set = Tuples::Set;
    using Error = Tuples::Error;
    struct Axis {
        const CoveragePoint* point = nullptr;
        std::vector<const ast::Symbol*> symbols;
        std::uint32_t declaration(const ast::Symbol* symbol) {
            const auto it = std::ranges::find(symbols, symbol);
            const auto at = static_cast<std::uint32_t>(it - symbols.begin());
            if (it == symbols.end()) symbols.push_back(symbol);
            return at;
        }
    };
    std::vector<Axis> axes;
    std::vector<sir::CrossAxis<SVInt>> bins;
    for (const auto p : points) {
        const auto& point = layout.items[p];
        if (!point.run.empty())
            unsupported(cross.location, "bins of a cross over a coverpoint whose bins read values "
                                        "of the run");
        auto& axis = axes.emplace_back();
        axis.point = &point;
        auto& taken = bins.emplace_back();
        taken.counted = point.width <= 64;
        for (const auto& bin : point.bins)
            taken.bins.push_back({axis.declaration(bin.symbol), bin.ranges});
        for (const auto& t : point.transitions)
            if (std::string_view(t.marker) == "transition bin")
                taken.bins.push_back({axis.declaration(t.symbol), t.last});
    }
    auto over = Tuples::over(std::move(bins));
    if (!over)
        unsupported(cross.location,
                    "a cross with bins of its own over more than 1048576 bin tuples");
    auto& tuples = *over;

    const auto matches = [&](const ast::Expression* e) { return coverageMatches(group, e); };
    const auto axisOf = [&](const ast::Symbol& point, slang::SourceLocation at) {
        for (std::size_t k = 0; k < axes.size(); ++k)
            if (axes[k].point->symbol == &point) return k;
        unsupported(at, "binsof of a coverpoint that the cross does not cross");
    };
    const auto check = [&](Error error, slang::SourceLocation at) {
        if (error == Error::None) return;
        unsupported(at, error == Error::Uncounted
                            ? "a cross bin over the values of a coverpoint wider than 64 bits"
                        : error == Error::TooMany ? "a with clause over more than 1048576 values"
                        : error == Error::Exhausted
                            ? "with clauses of a cross over more than 1048576 value tuples"
                            : "a with clause that is not a constant function of the cross items");
    };

    const auto select = [&](const auto& self, const ast::BinsSelectExpr& e) -> Set {
        const auto at = e.syntax ? e.syntax->sourceRange().start() : cross.location;
        switch (e.kind) {
            case ast::BinsSelectExprKind::Condition: {
                // binsof (19.6.1): the bins of a point, or of one bins
                // declaration of it, whose values meet the intersect list.
                const auto& c = e.as<ast::ConditionBinsSelectExpr>();
                const ast::Symbol* pointSymbol = &c.target;
                const ast::Symbol* binSymbol = nullptr;
                if (c.target.kind == ast::SymbolKind::CoverageBin) {
                    binSymbol = &c.target;
                    pointSymbol = &c.target.getParentScope()->asSymbol();
                }
                if (pointSymbol->kind != ast::SymbolKind::Coverpoint)
                    unsupported(at, "this binsof target");
                const auto k = axisOf(*pointSymbol, at);
                const auto& point = *axes[k].point;
                std::vector<CoverageRange> list;
                for (const auto* entry : c.intersects)
                    coverageEntry(group, *entry, point, list);
                return tuples.binsOf(
                    k, binSymbol ? std::optional(axes[k].declaration(binSymbol)) : std::nullopt,
                    c.intersects.empty() ? nullptr : &list);
            }
            case ast::BinsSelectExprKind::Unary: {
                auto out = self(self, e.as<ast::UnaryBinsSelectExpr>().expr);
                Tuples::complement(out);
                return out;
            }
            case ast::BinsSelectExprKind::Binary: {
                const auto& binary = e.as<ast::BinaryBinsSelectExpr>();
                auto out = self(self, binary.left);
                const auto right = self(self, binary.right);
                if (binary.op == ast::BinaryBinsSelectExpr::And)
                    Tuples::intersect(out, right);
                else
                    Tuples::unite(out, right);
                return out;
            }
            case ast::BinsSelectExprKind::CrossId: return tuples.all();
            case ast::BinsSelectExprKind::WithFilter: {
                // The bin tuples of which enough value tuples satisfy the
                // expression, evaluated as at construction (19.6.1.2).
                const auto& w = e.as<ast::BinSelectWithFilterExpr>();
                auto out = self(self, w.expr);
                const auto need = matches(w.matchesExpr);
                ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
                // The iterators share the frame of the arguments: slang reads locals
                // only from the top frame.
                bindCoverageArguments(context);
                if (!coverageBinding_) context.pushEmptyFrame();
                std::vector<slang::ConstantValue*> locals(axes.size(), nullptr);
                auto finder = ast::makeVisitor([&](auto& v, const ast::NamedValueExpression& n) {
                    if (n.symbol.kind == ast::SymbolKind::Iterator)
                        for (std::size_t k = 0; k < axes.size(); ++k)
                            if (!locals[k] && axes[k].point->symbol->name == n.symbol.name)
                                locals[k] = context.createLocal(&n.symbol.as<ast::ValueSymbol>());
                    v.visitDefault(n);
                });
                w.filter.visit(finder);
                const auto filterAt = w.filter.sourceRange.start();
                std::vector<std::size_t> used;
                for (std::size_t k = 0; k < axes.size(); ++k)
                    if (locals[k]) used.push_back(k);
                check(tuples.with(out, used, need,
                                  [&](std::span<const SVInt* const> values,
                                      std::size_t) -> std::optional<bool> {
                                      for (std::size_t u = 0; u < used.size(); ++u)
                                          *locals[used[u]] =
                                              axes[used[u]].point->memberValue(*values[u]);
                                      const auto keep = w.filter.eval(context);
                                      if (!keep) return std::nullopt;
                                      return keep.isTrue();
                                  }),
                      filterAt);
                return out;
            }
            case ast::BinsSelectExprKind::SetExpr: {
                // The bin tuples that hold enough of the value tuples of a
                // CrossQueueType value (19.6.1.4).
                const auto& s = e.as<ast::SetExprBinsSelectExpr>();
                const auto need = matches(s.matchesExpr);
                ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
                bindCoverageArguments(context);
                const auto value = s.expr.eval(context);
                const auto setAt = s.expr.sourceRange.start();
                std::vector<slang::ConstantValue> elements;
                if (value.isQueue())
                    elements.assign(value.queue()->begin(), value.queue()->end());
                else if (value.isUnpacked())
                    elements.assign(value.elements().begin(), value.elements().end());
                else
                    unsupported(setAt, "a cross bin set expression that is not constant");
                if (elements.size() > (std::size_t{1} << 20))
                    unsupported(setAt, "a cross bin set expression of more than 1048576 tuples");
                // Value tuples, each field cast to its point's type.
                std::vector<std::vector<SVInt>> values;
                for (const auto& element : elements) {
                    if (!element.isUnpacked() || element.elements().size() != axes.size())
                        unsupported(setAt, "a cross bin set expression that is not constant");
                    auto& tuple = values.emplace_back();
                    for (std::size_t k = 0; k < axes.size(); ++k) {
                        const auto& field = element.elements()[k];
                        const auto& point = *axes[k].point;
                        if (point.real ? !field.isReal() && !field.isShortReal()
                                       : !field.isInteger())
                            unsupported(setAt, "a cross bin set expression that is not constant");
                        tuple.push_back(
                            point.real
                                ? realPlace(field.convertToReal().real())
                                : field.convertToInt(point.width, point.isSigned, point.fourState)
                                      .integer());
                    }
                }
                Set out;
                check(tuples.holding(values, need, out), setAt);
                return out;
            }
            case ast::BinsSelectExprKind::Invalid: break;
        }
        unsupported(at, "this cross bin select expression");
    };

    for (const auto* bin : declared) {
        const auto* expr = bin->getCrossSelectExpr();
        if (!expr || bin->isArray || bin->isDefault)
            unsupported(bin->location, "this form of cross bin");
        auto& out = item.crossBins.emplace_back();
        if (bin->binsKind == ast::CoverageBinSymbol::IgnoreBins) {
            out.marker = "ignored cross";
            if (const auto* iff = bin->getIffExpr())
                unsupported(iff->sourceRange.start(), "an ignore bin with iff");
        } else if (bin->binsKind == ast::CoverageBinSymbol::IllegalBins) {
            out.marker = "illegal cross";
        }
        out.name = std::string(bin->name);
        if (const auto* iff = bin->getIffExpr()) {
            const auto at = std::ranges::find(item.guards, iff);
            out.guard = static_cast<std::uint32_t>(at - item.guards.begin());
            if (at == item.guards.end()) item.guards.push_back(iff);
        }
        out.boxes = tuples.boxes(select(select, *expr));
    }
}
}  // namespace kirimasim::front
