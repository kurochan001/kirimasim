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
#include <map>
#include <optional>
#include <set>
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

std::vector<const ast::CoverageBinSymbol*>
Lowerer::coverageCrossBins(const ast::CoverCrossSymbol& cross) {
    std::vector<const ast::CoverageBinSymbol*> bins;
    for (const auto& body : cross.membersOfType<ast::CoverCrossBodySymbol>())
        for (const auto& bin : body.membersOfType<ast::CoverageBinSymbol>())
            bins.push_back(&bin);
    return bins;
}

bool Lowerer::selectReadsRunValue(const ast::CovergroupType& group,
                                  const ast::BinsSelectExpr& e) const {
    const auto reads = [&](const ast::Expression* value) {
        return value &&
               value->unwrapImplicitConversions().kind != ast::ExpressionKind::UnboundedLiteral &&
               readsRunValue(group, *value);
    };
    switch (e.kind) {
        case ast::BinsSelectExprKind::Condition:
            return std::ranges::any_of(
                e.as<ast::ConditionBinsSelectExpr>().intersects, [&](const ast::Expression* entry) {
                    const auto* range = entry->as_if<ast::ValueRangeExpression>();
                    return range ? reads(&range->left()) || reads(&range->right()) : reads(entry);
                });
        case ast::BinsSelectExprKind::Unary:
            return selectReadsRunValue(group, e.as<ast::UnaryBinsSelectExpr>().expr);
        case ast::BinsSelectExprKind::Binary: {
            const auto& binary = e.as<ast::BinaryBinsSelectExpr>();
            return selectReadsRunValue(group, binary.left) ||
                   selectReadsRunValue(group, binary.right);
        }
        case ast::BinsSelectExprKind::WithFilter: {
            const auto& with = e.as<ast::BinSelectWithFilterExpr>();
            if (selectReadsRunValue(group, with.expr) || reads(with.matchesExpr)) return true;
            if (!namesRunValue(group, with.filter)) return false;
            // A clause that some values of its iterators make constant.
            ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
            bindCoverageArguments(context);
            if (!coverageBinding_) context.pushEmptyFrame();
            std::set<const ast::Symbol*> known;
            with.filter.visit(ast::makeVisitor([&](auto& v, const ast::NamedValueExpression& n) {
                if (n.symbol.kind == ast::SymbolKind::Iterator && known.insert(&n.symbol).second)
                    context.createLocal(&n.symbol.as<ast::ValueSymbol>());
                v.visitDefault(n);
            }));
            return !with.filter.eval(context);
        }
        case ast::BinsSelectExprKind::SetExpr: {
            const auto& set = e.as<ast::SetExprBinsSelectExpr>();
            return reads(&set.expr) || reads(set.matchesExpr);
        }
        default: return false;
    }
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
    const auto declared = coverageCrossBins(cross);
    if (declared.empty()) return;
    // Bins that depend on values of the run wait for the construction.
    item.runCross =
        std::ranges::any_of(points, [&](auto p) { return !layout.items[p].run.empty(); }) ||
        std::ranges::any_of(declared, [&](const ast::CoverageBinSymbol* bin) {
            const auto* e = bin->getCrossSelectExpr();
            return e && selectReadsRunValue(group, *e);
        });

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
        auto& axis = axes.emplace_back();
        axis.point = &point;
        for (const auto& bin : point.run)
            axis.symbols.push_back(bin.symbol);
        auto& taken = bins.emplace_back();
        taken.counted = point.width <= 64;
        for (const auto& bin : point.bins)
            taken.bins.push_back({axis.declaration(bin.symbol), bin.ranges});
        for (const auto& t : point.transitions)
            if (std::string_view(t.marker) == "transition bin")
                taken.bins.push_back({axis.declaration(t.symbol), t.last});
    }
    // The points whose bins are known here, for the steps that the
    // construction combines. A cross of such points only has known tuples.
    std::vector<std::optional<Tuples>> alone(points.size());
    const bool known =
        std::ranges::all_of(points, [&](auto p) { return layout.items[p].run.empty(); });
    if (item.runCross) {
        for (std::size_t k = 0; k < points.size(); ++k)
            if (layout.items[points[k]].run.empty()) alone[k] = Tuples::over({bins[k]});
        if (!known) bins.clear();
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

    // binsof (19.6.1): the bins of a point, or of one bins declaration of it.
    const auto targetOf =
        [&](const ast::ConditionBinsSelectExpr& c,
            slang::SourceLocation at) -> std::pair<std::size_t, std::optional<std::uint32_t>> {
        const ast::Symbol* pointSymbol = &c.target;
        const ast::Symbol* binSymbol = nullptr;
        if (c.target.kind == ast::SymbolKind::CoverageBin) {
            binSymbol = &c.target;
            pointSymbol = &c.target.getParentScope()->asSymbol();
        }
        if (pointSymbol->kind != ast::SymbolKind::Coverpoint) unsupported(at, "this binsof target");
        const auto k = axisOf(*pointSymbol, at);
        if (!binSymbol) return {k, std::nullopt};
        return {k, axes[k].declaration(binSymbol)};
    };
    // The iterators that a clause reads, by the points they stand for.
    const auto iteratorsOf = [&](const ast::Expression& clause) {
        std::map<std::uint32_t, const ast::ValueSymbol*> out;
        clause.visit(ast::makeVisitor([&](auto& v, const ast::NamedValueExpression& n) {
            if (n.symbol.kind == ast::SymbolKind::Iterator)
                for (std::uint32_t k = 0; k < axes.size(); ++k)
                    if (axes[k].point->symbol->name == n.symbol.name)
                        out.try_emplace(k, &n.symbol.as<ast::ValueSymbol>());
            v.visitDefault(n);
        }));
        return out;
    };
    const auto select = [&](const auto& self, const ast::BinsSelectExpr& e) -> Set {
        const auto at = e.syntax ? e.syntax->sourceRange().start() : cross.location;
        switch (e.kind) {
            case ast::BinsSelectExprKind::Condition: {
                const auto& c = e.as<ast::ConditionBinsSelectExpr>();
                const auto [k, declaration] = targetOf(c, at);
                std::vector<CoverageRange> list;
                for (const auto* entry : c.intersects)
                    coverageEntry(group, *entry, *axes[k].point, list);
                return tuples.binsOf(k, declaration, c.intersects.empty() ? nullptr : &list);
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
                const auto filterAt = w.filter.sourceRange.start();
                std::vector<std::size_t> used;
                std::vector<slang::ConstantValue*> locals;
                for (const auto& [k, iterator] : iteratorsOf(w.filter)) {
                    used.push_back(k);
                    locals.push_back(context.createLocal(iterator));
                }
                check(tuples.with(out, used, need,
                                  [&](std::span<const SVInt* const> values,
                                      std::size_t) -> std::optional<bool> {
                                      for (std::size_t u = 0; u < used.size(); ++u)
                                          *locals[u] = axes[used[u]].point->memberValue(*values[u]);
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

    using RunSelect = CoveragePoint::RunSelect;
    const auto runSelect = [&](const auto& self, const ast::BinsSelectExpr& e,
                               std::vector<RunSelect>& out) -> void {
        const auto at = e.syntax ? e.syntax->sourceRange().start() : cross.location;
        // The number of value tuples that a clause or a set expression needs.
        // Their values are those of the points.
        const auto need =
            [&](const ast::Expression* matches) -> std::optional<CoveragePoint::RunBound> {
            for (const auto& axis : axes) {
                if (axis.point->real)
                    unsupported(at, "a cross bin over the values of a real coverpoint that reads "
                                    "values of the run");
                if (axis.point->width > 64) check(Error::Uncounted, at);
            }
            if (matches && readsRunValue(group, *matches))
                return CoveragePoint::RunBound{std::nullopt, &matches->unwrapImplicitConversions()};
            const auto n = coverageMatches(group, matches);
            if (!n) return std::nullopt;
            return CoveragePoint::RunBound{SVInt(64, *n, false), nullptr};
        };
        if (known && !selectReadsRunValue(group, e)) {
            // A set of tuples that is known here, as the boxes that make it.
            const auto boxes = tuples.boxes(select(select, e));
            out.emplace_back().step = "all";
            if (boxes.empty()) out.emplace_back().step = "not";
            for (std::size_t b = 0; b < boxes.size(); ++b) {
                if (b > 0) out.emplace_back().step = "all";
                for (std::uint32_t k = 0; k < boxes[b].size(); ++k) {
                    auto& step = out.emplace_back();
                    step.step = "ordinals";
                    step.point = k;
                    step.ordinals = boxes[b][k];
                    out.emplace_back().step = "and";
                }
                if (b > 0) out.emplace_back().step = "or";
            }
            return;
        }
        switch (e.kind) {
            case ast::BinsSelectExprKind::Condition: {
                const auto& c = e.as<ast::ConditionBinsSelectExpr>();
                const auto [k, declaration] = targetOf(c, at);
                const auto& point = *axes[k].point;
                const bool laidOut = point.run.empty();
                std::vector<CoveragePoint::RunValue> values;
                bool constant = true;
                for (const auto* entry : c.intersects) {
                    if (auto value = runCoverageValue(group, *entry, point, false)) {
                        constant = false;
                        values.push_back(std::move(*value));
                    } else {
                        coverageEntry(group, *entry, point, values.emplace_back().held);
                    }
                }
                // The bins that are known here, by their ordinals.
                const auto ordinals = [&](const std::vector<CoverageRange>* list) {
                    const auto boxes = alone[k]->boxes(alone[k]->binsOf(0, declaration, list));
                    auto& step = out.emplace_back();
                    step.step = "ordinals";
                    step.point = static_cast<std::uint32_t>(k);
                    if (!boxes.empty()) step.ordinals = boxes.front().front();
                };
                if (laidOut && constant) {
                    std::vector<CoverageRange> list;
                    for (const auto& value : values)
                        list.insert(list.end(), value.held.begin(), value.held.end());
                    ordinals(values.empty() ? nullptr : &list);
                    return;
                }
                if (!values.empty()) checkRunPoint(point, at);
                if (laidOut && declaration) ordinals(nullptr);
                auto& step = out.emplace_back();
                step.step = "bins";
                step.point = static_cast<std::uint32_t>(k);
                if (!laidOut && declaration) step.declaration = *declaration;
                step.intersects = !values.empty();
                step.values = std::move(values);
                if (laidOut && declaration) out.emplace_back().step = "and";
                return;
            }
            case ast::BinsSelectExprKind::Unary:
                self(self, e.as<ast::UnaryBinsSelectExpr>().expr, out);
                out.emplace_back().step = "not";
                return;
            case ast::BinsSelectExprKind::Binary: {
                const auto& binary = e.as<ast::BinaryBinsSelectExpr>();
                self(self, binary.left, out);
                self(self, binary.right, out);
                out.emplace_back().step =
                    binary.op == ast::BinaryBinsSelectExpr::And ? "and" : "or";
                return;
            }
            case ast::BinsSelectExprKind::CrossId: out.emplace_back().step = "all"; return;
            case ast::BinsSelectExprKind::WithFilter: {
                const auto& w = e.as<ast::BinSelectWithFilterExpr>();
                const auto first = out.size();
                self(self, w.expr, out);
                auto& step = out.emplace_back();
                step.step = "with";
                step.expression = &w.filter;
                step.need = need(w.matchesExpr);
                step.first = first;
                step.reads = iteratorsOf(w.filter);
                return;
            }
            case ast::BinsSelectExprKind::SetExpr: {
                const auto& s = e.as<ast::SetExprBinsSelectExpr>();
                auto& step = out.emplace_back();
                step.step = "values";
                step.expression = &s.expr;
                step.need = need(s.matchesExpr);
                return;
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
        out.at = bin->location;
        if (item.runCross)
            runSelect(runSelect, *expr, out.run);
        else
            out.boxes = tuples.boxes(select(select, *expr));
    }
}

void Lowerer::appendDeclaredCross(const CoverageLayout& layout, const CoveragePoint& item,
                                  slang::SourceLocation site,
                                  const std::vector<std::vector<sir::Operand>>& records,
                                  std::vector<sir::Operand>& args,
                                  std::set<std::uint32_t>& guards) {
    using Operands = std::vector<sir::Operand>;
    const auto u32 = [&](Operands& to, std::size_t n) {
        to.push_back(constant(sir::u2(32), n).op);
    };
    const auto join = [](Operands& to, const Operands& from) {
        to.insert(to.end(), from.begin(), from.end());
    };
    std::vector<sir::Type> types;
    Operands zeros;
    for (const auto p : item.crossed()) {
        types.push_back(coverageType(layout.items[p], site));
        zeros.push_back(constant(types.back(), 0).op);
    }
    // The bit of each value tuple of what the steps `selected` select.
    const auto kept = [&](const CoveragePoint::RunSelect& step,
                          std::span<const Operands> selected) {
        const auto sl = step.expression->sourceRange.start();
        Operands asked{sir::Operand::str("$coverage.tuples")};
        u32(asked, types.size());
        join(asked, zeros);
        u32(asked, step.reads.size());
        for (const auto& [k, iterator] : step.reads)
            u32(asked, k);
        u32(asked, selected.size());
        for (const auto& one : selected)
            join(asked, one);
        for (const auto& record : records)
            join(asked, record);
        const auto size = sir::u2(64), word = sir::u4(64);
        const auto values = emit(sir::Op::Syscall, queueOf(word, sl), std::move(asked), sl);
        const auto fields = constant(size, std::max<std::size_t>(step.reads.size(), 1));
        const auto length = emit(sir::Op::ContainerSize, size, {values.op}, sl);
        const auto bits = keptBits(
            emit(sir::Op::Div, size, {length.op, fields.op}, sl), *step.expression,
            [&](const Val& at) {
                auto position = emit(sir::Op::Mul, size, {at.op, fields.op}, sl);
                for (const auto& [k, iterator] : step.reads) {
                    const auto value =
                        emit(sir::Op::ContainerRead, word, {values.op, position.op}, sl);
                    iterators_.insert_or_assign(iterator,
                                                coerce(value, typeOf(iterator->getType(), sl), sl));
                    position = emit(sir::Op::Add, size, {position.op, constant(size, 1).op}, sl);
                }
            });
        for (const auto& [k, iterator] : step.reads)
            iterators_.erase(iterator);
        return bits;
    };
    args.push_back(sir::Operand::str("declared cross"));
    join(args, zeros);
    u32(args, item.crossBins.size());
    for (const auto& bin : item.crossBins) {
        args.push_back(sir::Operand::str(bin.marker));
        args.push_back(sir::Operand::str(bin.name));
        const auto source = loc(bin.at);
        for (const auto n : {source.file, source.line, source.column})
            u32(args, n);
        u32(args, bin.guard);
        guards.insert(bin.guard);
        std::vector<Operands> steps;
        for (const auto& step : bin.run) {
            const std::string_view name = step.step;
            Operands to{sir::Operand::str(std::string(name))};
            const auto need = [&] {
                u32(to, step.need ? 1 : 0);
                if (step.need)
                    appendRunBound(*step.need, step.expression->sourceRange.start(), site, to);
            };
            if (name == "ordinals") {
                u32(to, step.point);
                u32(to, step.ordinals.size());
                for (const auto& [low, high] : step.ordinals) {
                    u32(to, low);
                    u32(to, high);
                }
            } else if (name == "bins") {
                u32(to, step.point);
                u32(to, step.declaration);
                u32(to, step.intersects ? 1 : 0);
                if (step.intersects) appendRunValues(step.values, types[step.point], site, to);
            } else if (name == "with") {
                checkCoverageActuals(*step.expression, site);
                const auto bits = kept(step, std::span(steps).subspan(step.first));
                u32(to, step.reads.size());
                for (const auto& [k, iterator] : step.reads)
                    u32(to, k);
                need();
                to.push_back(bits.op);
            } else if (name == "values") {
                // One queue for each member of the value tuples (19.6.1.4).
                checkCoverageActuals(*step.expression, site);
                need();
                const auto at = step.expression->sourceRange.start();
                std::vector<sir::Type> queues;
                queues.reserve(types.size());
                for (const auto& type : types)
                    queues.push_back(queueOf(type, at));
                for (const auto& field :
                     joinedElements(*step.expression, *step.expression->type->getArrayElementType(),
                                    queues, at))
                    to.push_back(field.op);
            }
            steps.push_back(std::move(to));
        }
        u32(args, steps.size());
        for (const auto& step : steps)
            join(args, step);
    }
}
}  // namespace kirimasim::front
