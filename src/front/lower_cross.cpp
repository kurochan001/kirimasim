// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The bins of a cross (IEEE 1800-2023 19.6; ASSERTION_COVERAGE_SPEC, "Crosses
// of P5.5"): each select expression is a set of tuples of the points' bins,
// computed here once, and sent to the kernel as boxes of bin ordinals.

#include "coverage_ranges.h"
#include "kirimasim/sir/coverage_layout.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/symbols/CoverSymbols.h"

#include <algorithm>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace kirimasim::front {
namespace {
using slang::SVInt;
using Ranges = std::vector<std::pair<std::uint32_t, std::uint32_t>>;
using Box = std::vector<Ranges>;

/// Boxes whose union is the set of tuples `set` over points with `radix`
/// bins each, the first point most significant. Points whose slices hold
/// the same tuples share one box.
void compress(std::span<const std::uint8_t> set, std::span<const std::uint32_t> radix,
              std::vector<Box>& out) {
    if (radix.empty()) {
        if (set[0]) out.emplace_back();
        return;
    }
    const auto n = radix[0];
    const auto stride = set.size() / n;
    std::map<std::vector<std::uint8_t>, std::size_t> index;
    std::vector<std::pair<std::vector<std::uint8_t>, std::vector<std::uint32_t>>> groups;
    for (std::uint32_t v = 0; v < n; ++v) {
        const auto slice = set.subspan(v * stride, stride);
        if (std::ranges::none_of(slice, [](std::uint8_t b) { return b != 0; })) continue;
        std::vector<std::uint8_t> key(slice.begin(), slice.end());
        const auto [it, added] = index.try_emplace(key, groups.size());
        if (added) groups.emplace_back(std::move(key), std::vector<std::uint32_t>{});
        groups[it->second].second.push_back(v);
    }
    for (const auto& [slice, values] : groups) {
        Ranges ranges;
        for (const auto v : values) {
            if (!ranges.empty() && ranges.back().second + 1 == v)
                ranges.back().second = v;
            else
                ranges.emplace_back(v, v);
        }
        std::vector<Box> rest;
        compress(slice, radix.subspan(1), rest);
        for (auto& box : rest) {
            box.insert(box.begin(), ranges);
            out.push_back(std::move(box));
        }
    }
}
}  // namespace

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

    // The bins of each point that the cross takes: its value bins, then its
    // counted transition bins, whose values are those of their last items
    // (19.6.1).
    struct Axis {
        const CoveragePoint* point = nullptr;
        std::vector<const ast::Symbol*> symbols;
        std::vector<std::vector<CoverageRange>> values;
    };
    std::vector<Axis> axes;
    std::uint64_t tuples = 1;
    for (const auto p : points) {
        const auto& point = layout.items[p];
        if (!point.run.empty())
            unsupported(cross.location, "bins of a cross over a coverpoint whose bins read values "
                                        "of the run");
        auto& axis = axes.emplace_back();
        axis.point = &point;
        for (const auto& bin : point.bins) {
            axis.symbols.push_back(bin.symbol);
            axis.values.push_back(bin.ranges);
        }
        for (const auto& t : point.transitions)
            if (std::string_view(t.marker) == "transition bin") {
                axis.symbols.push_back(t.symbol);
                axis.values.push_back(t.last);
            }
        tuples *= axis.values.size();
        if (tuples > sir::kCoverageCrossTuples)
            unsupported(cross.location,
                        "a cross with bins of its own over more than 1048576 bin tuples");
    }
    const auto count = static_cast<std::size_t>(tuples);
    std::vector<std::size_t> stride(axes.size(), 1);
    for (std::size_t k = axes.size() - 1; k-- > 0;)
        stride[k] = stride[k + 1] * axes[k + 1].values.size();
    const auto component = [&](std::size_t t, std::size_t k) {
        return (t / stride[k]) % axes[k].values.size();
    };
    using Tuples = std::vector<std::uint8_t>;

    const auto matches = [&](const ast::Expression* e) { return coverageMatches(group, e); };
    // The distinct values of a bin, at most `limit` of them.
    const auto members = [&](std::size_t k, std::size_t b, std::size_t limit,
                             slang::SourceLocation at) {
        if (axes[k].point->width > 64)
            unsupported(at, "a cross bin over the values of a coverpoint wider than 64 bits");
        return sir::distinctBinValues<SVInt>(axes[k].values[b], limit);
    };
    const auto holds = [&](std::size_t k, std::size_t b, const SVInt& v) {
        const CoverageRange single{v, v, false, v.hasUnknown()};
        return sir::binRangesMeet<SVInt>(std::span(&single, 1), axes[k].values[b]);
    };
    const auto axisOf = [&](const ast::Symbol& point, slang::SourceLocation at) {
        for (std::size_t k = 0; k < axes.size(); ++k)
            if (axes[k].point->symbol == &point) return k;
        unsupported(at, "binsof of a coverpoint that the cross does not cross");
    };
    // At most this many value tuples go through with clauses of the cross.
    std::size_t budget = std::size_t{1} << 20;

    const auto select = [&](const auto& self, const ast::BinsSelectExpr& e) -> Tuples {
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
                std::vector<std::uint8_t> chosen(axes[k].values.size());
                for (std::size_t b = 0; b < chosen.size(); ++b)
                    chosen[b] = (!binSymbol || axes[k].symbols[b] == binSymbol) &&
                                (c.intersects.empty() ||
                                 sir::binRangesMeet<SVInt>(axes[k].values[b], list));
                Tuples out(count);
                for (std::size_t t = 0; t < count; ++t)
                    out[t] = chosen[component(t, k)];
                return out;
            }
            case ast::BinsSelectExprKind::Unary: {
                auto out = self(self, e.as<ast::UnaryBinsSelectExpr>().expr);
                for (auto& b : out)
                    b = !b;
                return out;
            }
            case ast::BinsSelectExprKind::Binary: {
                const auto& binary = e.as<ast::BinaryBinsSelectExpr>();
                auto out = self(self, binary.left);
                const auto right = self(self, binary.right);
                for (std::size_t t = 0; t < count; ++t)
                    out[t] = binary.op == ast::BinaryBinsSelectExpr::And ? out[t] && right[t]
                                                                         : out[t] || right[t];
                return out;
            }
            case ast::BinsSelectExprKind::CrossId: return Tuples(count, 1);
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
                std::vector<std::vector<SVInt>> values(used.size());
                for (std::size_t t = 0; t < count; ++t) {
                    if (!out[t]) continue;
                    // Value tuples count with every value of the points the
                    // expression does not read; only whether there are
                    // `need` of them matters.
                    std::uint64_t others = 1;
                    for (std::size_t k = 0; k < axes.size(); ++k) {
                        if (locals[k]) continue;
                        const auto limit = need ? static_cast<std::size_t>(std::min<std::uint64_t>(
                                                      *need, std::uint64_t{1} << 20))
                                                : 1;
                        const auto m = members(k, component(t, k), limit, filterAt);
                        others = std::min<std::uint64_t>(others * (m ? m->size() : limit + 1),
                                                         std::uint64_t{1} << 40);
                    }
                    bool empty = others == 0;
                    for (std::size_t u = 0; u < used.size() && !empty; ++u) {
                        auto m = members(used[u], component(t, used[u]), budget, filterAt);
                        if (!m)
                            unsupported(filterAt, "a with clause over more than 1048576 values");
                        values[u] = std::move(*m);
                        empty = values[u].empty();
                    }
                    std::uint64_t satisfied = 0;
                    bool all = !empty;
                    std::vector<std::size_t> at(used.size(), 0);
                    while (!empty) {
                        if (budget-- == 0)
                            unsupported(filterAt,
                                        "with clauses of a cross over more than 1048576 value "
                                        "tuples");
                        for (std::size_t u = 0; u < used.size(); ++u)
                            *locals[used[u]] = axes[used[u]].point->memberValue(values[u][at[u]]);
                        const auto keep = w.filter.eval(context);
                        if (!keep)
                            unsupported(filterAt, "a with clause that is not a constant function "
                                                  "of the cross items");
                        if (keep.isTrue())
                            satisfied += others;
                        else
                            all = false;
                        if (need ? satisfied >= *need : !all) break;
                        std::size_t u = used.size();
                        while (u-- > 0) {
                            if (++at[u] < values[u].size()) break;
                            at[u] = 0;
                        }
                        if (u == SIZE_MAX) break;
                    }
                    out[t] = need ? satisfied >= *need : all;
                }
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
                // Distinct value tuples, each field cast to its point's type.
                std::map<std::vector<std::string>, std::vector<SVInt>> distinct;
                for (const auto& element : elements) {
                    if (!element.isUnpacked() || element.elements().size() != axes.size())
                        unsupported(setAt, "a cross bin set expression that is not constant");
                    std::vector<std::string> key;
                    std::vector<SVInt> tuple;
                    for (std::size_t k = 0; k < axes.size(); ++k) {
                        const auto& field = element.elements()[k];
                        const auto& point = *axes[k].point;
                        if (point.real ? !field.isReal() && !field.isShortReal()
                                       : !field.isInteger())
                            unsupported(setAt, "a cross bin set expression that is not constant");
                        auto v =
                            point.real
                                ? realPlace(field.convertToReal().real())
                                : field.convertToInt(point.width, point.isSigned, point.fourState)
                                      .integer();
                        key.push_back(v.toString(slang::LiteralBase::Binary, true));
                        tuple.push_back(std::move(v));
                    }
                    distinct.try_emplace(std::move(key), std::move(tuple));
                }
                std::vector<std::uint32_t> present(count, 0);
                std::vector<std::vector<std::size_t>> bins(axes.size());
                for (const auto& [key, tuple] : distinct) {
                    bool any = true;
                    for (std::size_t k = 0; k < axes.size(); ++k) {
                        bins[k].clear();
                        for (std::size_t b = 0; b < axes[k].values.size(); ++b)
                            if (holds(k, b, tuple[k])) bins[k].push_back(b);
                        any = any && !bins[k].empty();
                    }
                    if (!any) continue;
                    std::vector<std::size_t> at(axes.size(), 0);
                    while (true) {
                        std::size_t t = 0;
                        for (std::size_t k = 0; k < axes.size(); ++k)
                            t += bins[k][at[k]] * stride[k];
                        ++present[t];
                        std::size_t k = axes.size();
                        while (k-- > 0) {
                            if (++at[k] < bins[k].size()) break;
                            at[k] = 0;
                        }
                        if (k == SIZE_MAX) break;
                    }
                }
                Tuples out(count);
                for (std::size_t t = 0; t < count; ++t) {
                    if (!present[t]) continue;
                    if (need) {
                        out[t] = present[t] >= *need;
                        continue;
                    }
                    // `$`: every value tuple of the bin tuple is in the set.
                    std::uint64_t size = 1;
                    for (std::size_t k = 0; k < axes.size() && size <= present[t]; ++k) {
                        const auto m = members(k, component(t, k), present[t], setAt);
                        size *= m ? m->size() : present[t] + std::uint64_t{1};
                    }
                    out[t] = size == present[t];
                }
                return out;
            }
            case ast::BinsSelectExprKind::Invalid: break;
        }
        unsupported(at, "this cross bin select expression");
    };

    std::vector<std::uint32_t> radix;
    radix.reserve(axes.size());
    for (const auto& axis : axes)
        radix.push_back(static_cast<std::uint32_t>(axis.values.size()));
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
        const auto set = select(select, *expr);
        if (count) compress(set, radix, out.boxes);
    }
}
}  // namespace kirimasim::front
