// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "extern_methods.h"
#include "kirimasim/sir/coverage_layout.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/syntax/AllSyntax.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <set>
#include <unordered_set>

namespace kirimasim::front {
namespace {
/// Whether a bin value's expression, as written, holds an integer literal
/// with x or z digits. A value with x or z bits from such an expression is
/// matched by case equality (19.5.4); one whose x or z bits come only from
/// what the expression computes or names takes no part (19.5.7 b) 3);
/// UNSPECIFIED_BEHAVIOR L12).
bool writesUnknown(const ast::Expression& e) {
    bool found = false;
    auto visitor = ast::makeVisitor(
        [&](auto&, const ast::IntegerLiteral& literal) {
            found = found || literal.getValue().hasUnknown();
        },
        [&](auto&, const ast::UnbasedUnsizedIntegerLiteral& literal) {
            found = found || literal.getLiteralValue().isUnknown();
        });
    e.visit(visitor);
    return found;
}
using slang::SVInt;

// Preserve the correlation between copies of a signed wildcard sign bit
// when widening. A wildcard in the source chooses one bit before the cast.
std::vector<SVInt> wildcardPatterns(SVInt value, slang::bitwidth_t width, bool isSigned,
                                    bool unbased, bool& excluded) {
    const auto bits = value.getBitWidth();
    if (unbased) {
        SVInt pattern(width, 0, isSigned);
        pattern.setAllX();
        return {std::move(pattern)};
    }
    const auto constrain = [&](SVInt& pattern, std::uint32_t bit, bool required) {
        const auto i = static_cast<std::int32_t>(bit);
        const auto current = pattern[i];
        if (current.isUnknown()) {
            pattern.set(i, i, SVInt(slang::logic_t(required)));
            return true;
        }
        return bool(current) == required;
    };
    if (value.isSigned() && !isSigned) {
        const auto sign = value[static_cast<std::int32_t>(bits - 1)];
        excluded = sign.isUnknown() || bool(sign);
        if (!constrain(value, bits - 1, false)) return {};
    }
    std::vector<SVInt> patterns;
    const bool signedCast = value.isSigned() && isSigned;
    const auto signBit = std::min(bits, width) - 1;
    const bool split = signedCast && bits != width;
    for (unsigned sign = 0; sign <= unsigned(split); ++sign) {
        auto pattern = value;
        if (split && !constrain(pattern, signBit, sign != 0)) continue;
        // Equality after a narrow cast extends its result back to the
        // original width, signed only if both operands are signed (19.5.7).
        bool fits = true;
        for (auto bit = width; bit < bits; ++bit) {
            if (pattern[static_cast<std::int32_t>(bit)].isUnknown()) excluded = true;
            if (!constrain(pattern, bit, signedCast && sign)) {
                excluded = true;
                fits = false;
                break;
            }
        }
        if (fits) {
            auto converted = pattern.resize(width);
            converted.setSigned(isSigned);
            patterns.push_back(std::move(converted));
        }
    }
    return patterns;
}
// Expand arrays in binary order. A scalar bin retains its mask irrespective
// of how many values it represents.
template <typename Append> bool expandWildcardMembers(const SVInt& pattern, const Append& append) {
    std::vector<std::int32_t> positions;
    for (std::uint32_t i = 0; i < pattern.getBitWidth(); ++i) {
        const auto bit = static_cast<std::int32_t>(i);
        if (pattern[bit].isUnknown()) positions.push_back(bit);
    }
    if (positions.size() > 16) return false;
    auto value = pattern;
    value.flattenUnknowns();
    const auto count = std::uint32_t{1} << positions.size();
    for (std::uint32_t index = 0; index < count; ++index) {
        for (std::size_t j = 0; j < positions.size(); ++j)
            value.set(positions[j], positions[j], SVInt(slang::logic_t((index >> j) & 1)));
        append(value);
    }
    return true;
}
}  // namespace

void Lowerer::automaticCoverageBins(CoveragePoint& point, const ast::CoverpointSymbol& symbol,
                                    std::uint32_t maximum) {
    constexpr std::uint32_t limit = 65536;
    const auto& type = symbol.getType().getCanonicalType();
    if (const auto* enumeration = type.as_if<ast::EnumType>()) {
        for (const auto& member : enumeration->values()) {
            const auto& value = member.getValue().integer();
            if (value.hasUnknown())
                unsupported(member.location, "automatic coverage of an enum with X or Z values");
            if (point.bins.size() == limit)
                unsupported(symbol.location, "too many automatic coverage bins");
            point.bins.push_back({{{value, value}},
                                  nullptr,
                                  nullptr,
                                  coverageValueName("auto", type, value, value)});
        }
        return;
    }
    const auto width = type.getBitWidth();
    const auto count = width < 32 ? std::min(maximum, std::uint32_t{1} << width) : maximum;
    if (!count || count > limit)
        unsupported(symbol.location, "automatic coverage bin count outside 1 to 65536");

    using slang::SVInt;
    SVInt maximumBits(width, 0, false);
    maximumBits.setAllOnes();
    // Divide 2**width without representing it in a source-width integer.
    // All but the final bin have floor(2**width / count) members.
    const auto bits = std::max<std::uint32_t>(32, width);
    const auto last = maximumBits.resize(bits);
    const SVInt divisor(bits, count, false), one(bits, 1, false);
    auto stride = last / divisor;
    if (exactlyEqual(last % divisor, divisor - one)) ++stride;
    stride = stride.resize(width);
    stride.setSigned(type.isSigned());
    const SVInt unit(width, 1, type.isSigned());
    auto low = type.isSigned() ? unit.shl(width - 1) : SVInt(width, 0, false);
    const auto high = low - unit;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto next = low + stride;
        const auto last = i + 1 == count ? high : next - unit;
        point.bins.push_back(
            {{{low, last}}, nullptr, nullptr, coverageValueName("auto", type, low, last)});
        low = next;
    }
}

void Lowerer::appendCoverageRanges(std::vector<sir::Operand>& out,
                                   const std::vector<CoverageRange>& ranges, sir::Type type,
                                   slang::SourceLocation sl) {
    out.push_back(constant(sir::u2(32), static_cast<std::uint32_t>(ranges.size())).op);
    for (const auto& [lo, hi, wildcard, exact] : ranges) {
        if (wildcard || exact) {
            out.push_back(sir::Operand::str(wildcard ? "wildcard" : "exact"));
            out.push_back(constantFrom(slang::ConstantValue(lo), sir::u4(type.width), sl).op);
            continue;
        }
        out.push_back(constantFrom(slang::ConstantValue(lo), type, sl).op);
        out.push_back(constantFrom(slang::ConstantValue(hi), type, sl).op);
    }
}

void Lowerer::bindCoverageArguments(ast::EvalContext& context) const {
    if (!coverageBinding_) return;
    // A frame of its own also keeps these values out of the expressions'
    // cached constants.
    context.pushEmptyFrame();
    for (const auto& [formal, value] : coverageBinding_->values)
        context.createLocal(formal, value);
}

void Lowerer::CoveragePoint::setType(const ast::Type& type) {
    real = type.isFloating();
    shortReal = real && type.getBitWidth() == 32;
    width = real ? 64 : type.getBitWidth();
    isSigned = real || type.isSigned();
    fourState = type.isFourState();
}

slang::ConstantValue Lowerer::CoveragePoint::memberValue(const SVInt& value) const {
    if (!real) return value;
    if (shortReal) return slang::shortreal_t(static_cast<float>(realAt(value)));
    return slang::real_t(realAt(value));
}

sir::Type Lowerer::coverageType(const CoveragePoint& point, slang::SourceLocation sl) {
    return point.real ? sir::s2(64) : typeOf(*point.expression->type, sl);
}

std::vector<std::span<const CoverageRange>> Lowerer::CoveragePoint::matchedSets() const {
    std::vector<std::span<const CoverageRange>> out{sets.begin(), sets.end()};
    for (const auto& d : defaults)
        out.insert(out.end(), d.sets.begin(), d.sets.end());
    return out;
}

sir::Type Lowerer::coverageSetsType(const CoveragePoint& point) {
    // A default sequence alone has no set.
    const auto width = std::max<std::size_t>(point.matchedSets().size(), 1);
    return point.fourState ? sir::u4(static_cast<std::uint32_t>(width))
                           : sir::u2(static_cast<std::uint32_t>(width));
}

Val Lowerer::coverageSetsOf(const CoveragePoint& point, const Val& value,
                            const std::function<Val(std::span<const CoverageRange>)>& matchOf,
                            slang::SourceLocation sl) {
    const auto type = coverageSetsType(point);
    std::vector<sir::Operand> bits;  // The highest one first.
    for (const auto& ranges : point.matchedSets())
        bits.insert(bits.begin(), matchOf(ranges).op);
    auto sets =
        bits.empty()
            ? constant(type, 0)
            : coerce(emit(sir::Op::Concat, sir::u2(type.width), std::move(bits), sl), type, sl);
    if (!point.fourState) return sets;
    // A value with x or z bits is unknown to the default bins, too.
    const auto known =
        compareValues(sir::Op::Ceq, value, coerce(value, sir::u2(value.type.width), sl), sl);
    SVInt unknown(type.width, 0, false);
    unknown.setAllX();
    return emit(sir::Op::Select, type,
                {known.op, sets.op, constantFrom(slang::ConstantValue(unknown), type, sl).op}, sl);
}

Val Lowerer::coverageValue(const CoveragePoint& point, slang::SourceLocation sl) {
    auto value = lowerExpr(*point.expression);
    if (!point.real) return value;
    // realPlace: the bits of a positive number are its place, and those of a
    // negative one, whose sign is the top bit, count from there.
    const auto type = sir::s2(64);
    const auto number = coerce(value, sir::Type{sir::TypeKind::Real, 0}, sl);
    const auto bits = coerce(bitsOfReal(number, sl), type, sl);
    const auto negative = compareValues(sir::Op::Lt, bits, constant(type, 0), sl);
    const auto mirrored =
        emit(sir::Op::Sub, type, {constant(type, std::uint64_t{1} << 63).op, bits.op}, sl);
    return emit(sir::Op::Select, type, {negative.op, mirrored.op, bits.op}, sl);
}

slang::ConstantValue Lowerer::coverageConstant(const ast::CovergroupType& group,
                                               const ast::Expression& e, const char* what) {
    ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
    bindCoverageArguments(context);
    auto value = e.eval(context);
    if (!value) {
        // A formal read here needs a constant actual at the construction.
        if (coverageBinding_) {
            bool unbound = false;
            auto finder = ast::makeVisitor([&](auto& v, const ast::NamedValueExpression& n) {
                if (n.symbol.kind == ast::SymbolKind::FormalArgument &&
                    std::ranges::none_of(coverageBinding_->values,
                                         [&](const auto& b) { return b.first == &n.symbol; }))
                    unbound = true;
                v.visitDefault(n);
            });
            e.visit(finder);
            if (unbound)
                unsupported(coverageBinding_->site,
                            "a covergroup argument that its bins or options read without a "
                            "constant actual");
        }
        unsupported(e.sourceRange.start(), what);
    }
    return value;
}

SVInt Lowerer::coverageInteger(const ast::CovergroupType& group, const ast::Expression& e) {
    constexpr const char* what = "nonconstant integral covergroup value";
    const auto value = coverageConstant(group, e, what);
    if (!value.isInteger()) unsupported(e.sourceRange.start(), what);
    return value.integer();
}

void Lowerer::warnCoverageOverlaps(const ast::CoverpointSymbol& symbol,
                                   const CoveragePoint& point) {
    // A bin is named by its declaration, with its ordinal in it when the
    // declaration has more than one; automatic bins by auto[ordinal].
    std::vector<std::string> names;
    std::map<const ast::Symbol*, std::pair<std::size_t, std::size_t>> counts;
    for (const auto& bin : point.bins)
        ++counts[bin.symbol].first;
    for (const auto& bin : point.bins) {
        auto& [total, next] = counts[bin.symbol];
        const std::string base = bin.symbol ? std::string(bin.symbol->name) : "auto";
        names.push_back(total > 1 || !bin.symbol ? base + "[" + std::to_string(next) + "]" : base);
        ++next;
    }
    // One warning per point names every pair (a location warns once).
    std::string pairs;
    for (std::size_t a = 0; a < point.bins.size(); ++a)
        for (std::size_t b = a + 1; b < point.bins.size(); ++b)
            if (coverageRangesIntersect(point.bins[a].ranges, point.bins[b].ranges))
                pairs += std::string(pairs.empty() ? "" : ", ") + "'" + names[a] + "' and '" +
                         names[b] + "'";
    if (!pairs.empty())
        warning(symbol.location, "coverpoint '" + std::string(symbol.name) +
                                     "' has overlapping bins (detect_overlap): " + pairs);
}

std::vector<CoverageBinName> Lowerer::CoveragePoint::counterNames() const {
    std::vector<CoverageBinName> names;
    for (const auto& bin : crossBins)
        if (std::string_view(bin.marker) == "cross bin") names.push_back({bin.name});
    for (const auto& bin : bins)
        names.push_back(bin.name);
    for (const auto& t : transitions)
        if (std::string_view(t.marker) == "transition bin") names.push_back(t.binName);
    for (const auto& d : defaults)
        names.insert(names.end(), d.binNames.begin(), d.binNames.end());
    return names;
}

std::vector<const ast::Expression*> Lowerer::coverageGuards(const ast::Symbol& item) {
    std::vector<const ast::Expression*> guards;
    const auto collect = [&](const ast::Scope& scope) {
        for (const auto& bin : scope.membersOfType<ast::CoverageBinSymbol>())
            if (const auto* iff = bin.getIffExpr()) guards.push_back(iff);
    };
    if (const auto* point = item.as_if<ast::CoverpointSymbol>()) collect(*point);
    if (const auto* cross = item.as_if<ast::CoverCrossSymbol>())
        for (const auto& body : cross->membersOfType<ast::CoverCrossBodySymbol>())
            collect(body);
    return guards;
}

void Lowerer::checkTransitionLengths(const ast::CoverageBinSymbol& bin) {
    // Arrays and excluded sequences are bounded (19.5.2, 19.5.5, 19.5.6).
    using List = ast::CoverageBinSymbol::TransRangeList;
    const bool regular = bin.binsKind == ast::CoverageBinSymbol::Bins;
    if (regular && !bin.isArray) return;
    for (const auto& set : bin.getTransList())
        for (const auto& list : set)
            if (list.repeatKind == List::GoTo || list.repeatKind == List::Nonconsecutive)
                declarationError(bin.location, regular ? "a bin array of transitions of "
                                                         "unbounded length"
                                                       : "an ignored or illegal transition of "
                                                         "unbounded length");
}

void Lowerer::checkCoverageDeclaration(const ast::CovergroupType& group) {
    // A covergroup with arguments, or of a class, lays out its bins at each
    // construction (19.3); its declaration still has the rules that no
    // construction decides.
    // A declaration that breaks a rule is reported once and never laid out.
    if (const auto [checked, first] = coverageChecked_.try_emplace(&group, false); !first) {
        if (!checked->second) throw Unsupported{};
        return;
    }
    if (const auto* base = coverageBase(group)) checkCoverageDeclaration(*base);
    const auto constant = [&](const ast::Expression& e) {
        if (e.unwrapImplicitConversions().kind == ast::ExpressionKind::UnboundedLiteral)
            return true;
        ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
        return e.eval(context).isInteger();
    };
    const auto select = [&](const auto& self, const ast::BinsSelectExpr& e) -> void {
        const ast::Expression* count = nullptr;
        switch (e.kind) {
            case ast::BinsSelectExprKind::Unary:
                self(self, e.as<ast::UnaryBinsSelectExpr>().expr);
                break;
            case ast::BinsSelectExprKind::Binary:
                self(self, e.as<ast::BinaryBinsSelectExpr>().left);
                self(self, e.as<ast::BinaryBinsSelectExpr>().right);
                break;
            case ast::BinsSelectExprKind::WithFilter:
                self(self, e.as<ast::BinSelectWithFilterExpr>().expr);
                count = e.as<ast::BinSelectWithFilterExpr>().matchesExpr;
                break;
            case ast::BinsSelectExprKind::SetExpr:
                count = e.as<ast::SetExprBinsSelectExpr>().matchesExpr;
                break;
            default: break;
        }
        if (count && constant(*count)) (void)coverageMatches(group, count);
    };
    // A covergroup expression uses as variables only constant expressions
    // (11.2.1), the constants of the class that embeds the covergroup (8.19)
    // and the arguments of the covergroup that are not ref, whose values the
    // construction takes (19.3, 19.5); an iff reads any expression.
    const auto* enclosing = group.getParentScope()->asSymbol().as_if<ast::ClassType>();
    const auto mayUse = [&](const ast::Symbol& symbol) {
        switch (symbol.kind) {
            case ast::SymbolKind::Parameter:
            case ast::SymbolKind::EnumValue:
            case ast::SymbolKind::Specparam:
            case ast::SymbolKind::Iterator:  // item, or a point of a cross (19.5.1.1, 19.6.1.2)
                return true;
            case ast::SymbolKind::FormalArgument: {
                // Not the arguments of sample, which only points and guards
                // read (19.8.1).
                const auto arguments = group.getArguments();
                return std::find(arguments.begin(), arguments.end(), &symbol) != arguments.end();
            }
            case ast::SymbolKind::ClassProperty: {
                if (!symbol.as<ast::ClassPropertySymbol>().flags.has(ast::VariableFlags::Const))
                    return false;
                // A member of the enclosing class, declared there or inherited.
                for (const ast::Type* c = enclosing; c != nullptr;) {
                    const ast::Type& canonical = c->getCanonicalType();
                    if (!canonical.isClass()) break;
                    const auto& declared = canonical.as<ast::ClassType>();
                    if (symbol.getParentScope() == &declared) return true;
                    c = declared.getBaseClass();
                }
                return false;
            }
            default: return false;
        }
    };
    const auto read = [&](const ast::ValueExpressionBase& n) {
        if (const auto* formal = n.symbol.as_if<ast::FormalArgumentSymbol>();
            formal && formal->direction == ast::ArgumentDirection::Ref)
            declarationError(n.sourceRange.start(),
                             "a covergroup expression that reads a ref argument (19.3)");
        if (!mayUse(n.symbol))
            declarationError(n.sourceRange.start(),
                             "a covergroup expression that reads '" + std::string(n.symbol.name) +
                                 "', which is not a constant expression, a constant of the "
                                 "enclosing class or an argument of the covergroup (19.5)");
    };
    auto refReader = ast::makeVisitor(
        [&](auto& v, const ast::NamedValueExpression& n) {
            read(n);
            v.visitDefault(n);
        },
        [&](auto& v, const ast::HierarchicalValueExpression& n) {
            read(n);
            v.visitDefault(n);
        },
        [&](auto& v, const ast::CallExpression& call) {
            // A constant system function call may take variables whose values
            // it does not read, as $bits does (11.2.1).
            if (call.isSystemCall()) {
                ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
                if (call.eval(context)) return;
            } else {
                // A function it calls has no side effects and reads nothing
                // outside itself that is not constant (19.5).
                const auto& callee = definitionOf(*std::get<0>(call.subroutine));
                if (const auto* site = forbiddenEffect(effects_.of(callee), true, false))
                    error(call.sourceRange.start(),
                          "function '" + std::string(callee.name) +
                              "' is called in a covergroup expression but " + site->what +
                              " (19.5)",
                          site->at, "'" + site->subroutine + "' " + site->what);
            }
            v.visitDefault(call);
        });
    const auto expressions = [&](const ast::CoverageBinSymbol& bin) {
        for (const auto* e :
             {bin.getNumberOfBinsExpr(), bin.getSetCoverageExpr(), bin.getWithExpr()})
            if (e) e->visit(refReader);
        if (const auto* e = bin.getCrossSelectExpr()) e->visit(refReader);
        for (const auto* e : bin.getValues())
            e->visit(refReader);
        for (const auto& set : bin.getTransList())
            for (const auto& list : set)
                list.visitExprs(refReader);
    };
    for (const auto& symbol : group.getBody().members()) {
        if (const auto* cp = symbol.as_if<ast::CoverpointSymbol>()) {
            for (const auto& bin : cp->membersOfType<ast::CoverageBinSymbol>()) {
                expressions(bin);
                checkTransitionLengths(bin);
            }
        } else if (const auto* cross = symbol.as_if<ast::CoverCrossSymbol>()) {
            for (const auto& body : cross->membersOfType<ast::CoverCrossBodySymbol>())
                for (const auto& bin : body.membersOfType<ast::CoverageBinSymbol>()) {
                    expressions(bin);
                    if (const auto* e = bin.getCrossSelectExpr()) select(select, *e);
                }
        }
    }
    coverageChecked_.at(&group) = true;
}

const Lowerer::CoverageLayout& Lowerer::coverageShape(const ast::CovergroupType& group) {
    if (auto it = coverageShapes_.find(&group); it != coverageShapes_.end()) return it->second;
    checkCoverageDeclaration(group);
    CoverageLayout shape;
    shape.ordinal = coverageOrdinals_.try_emplace(&group, coverageOrdinals_.size()).first->second;
    shape.perInstance = true;
    for (const auto& member : coverageItems(group)) {
        const auto& symbol = *member.symbol;
        CoveragePoint item;
        item.symbol = &symbol;
        item.counted = member.counted;
        if (const auto* cp = symbol.as_if<ast::CoverpointSymbol>()) {
            item.expression = &cp->getCoverageExpr();
            item.guard = cp->getIffExpr();
            item.setType(cp->getType());
            if (cp->getType().getBitWidth() > 64)
                unsupported(cp->location,
                            "a coverpoint wider than 64 bits of a covergroup with arguments");
        } else if (const auto* cross = symbol.as_if<ast::CoverCrossSymbol>()) {
            item.guard = cross->getIffExpr();
        } else
            continue;
        item.guards = coverageGuards(symbol);
        shape.items.push_back(std::move(item));
    }
    return coverageShapes_.emplace(&group, std::move(shape)).first->second;
}

std::string Lowerer::coverageTypeName(const ast::CovergroupType& group) {
    // A covergroup of a class declares an anonymous type and a property of
    // it (19.4), and slang leaves the type without a name: the covergroup
    // identifier names it after its class (ASSERTION_COVERAGE_SPEC,
    // "Coverage file").
    auto name = group.getHierarchicalPath();
    if (group.name.empty())
        if (const auto* syntax = group.getSyntax();
            syntax && syntax->kind == slang::syntax::SyntaxKind::CovergroupDeclaration)
            name += "::" +
                    std::string(
                        syntax->as<slang::syntax::CovergroupDeclarationSyntax>().name.valueText());
    return name;
}

Lowerer::CoverageLoss Lowerer::realCoverageEntry(const ast::CovergroupType& group,
                                                 const ast::Expression& entry,
                                                 const CoveragePoint& point, double interval,
                                                 std::vector<RealCoverageMember>& out) {
    // A value as written, as a number: one with x or z bits has none.
    const auto number = [&](const ast::Expression& e) -> std::optional<double> {
        const auto value =
            coverageConstant(group, e.unwrapImplicitConversions(), "nonconstant covergroup value");
        if (value.isInteger() && value.integer().hasUnknown()) return {};
        const double n = value.convertToReal().real();
        return std::isnan(n) ? std::nullopt : std::optional(n);
    };
    const auto* range = entry.as_if<ast::ValueRangeExpression>();
    if (!range) {
        const auto b = number(entry);
        if (!b || (point.shortReal && static_cast<double>(static_cast<float>(*b)) != *b))
            return CoverageLoss::Value;
        out.push_back(realValueMember(*b));
        return CoverageLoss::None;
    }
    RealBound low, high;
    if (range->rangeKind == ast::ValueRangeKind::Simple) {
        // Whether the bound takes part, a $ one among them.
        const auto bound = [&](const ast::Expression& e, RealBound& to) {
            if (e.unwrapImplicitConversions().kind == ast::ExpressionKind::UnboundedLiteral)
                return true;
            to = number(e);
            return to.has_value();
        };
        const bool left = bound(range->left(), low), right = bound(range->right(), high);
        if (!left || !right) return CoverageLoss::Range;
    } else {
        // The value takes the type of the point first (19.5.1).
        const auto center = number(range->left()), part = number(range->right());
        if (!center || !part) return CoverageLoss::Range;
        const auto bounds =
            toleranceBounds(slang::real_t(*center), slang::real_t(*part),
                            range->rangeKind == ast::ValueRangeKind::RelativeTolerance);
        if (!bounds) return CoverageLoss::Range;
        low = bounds->first.real();
        high = bounds->second.real();
    }
    auto intervals = realIntervals(low, high, interval, 65536 - out.size());
    if (!intervals) unsupported(entry.sourceRange.start(), "large coverage bin array");
    out.insert(out.end(), std::make_move_iterator(intervals->begin()),
               std::make_move_iterator(intervals->end()));
    return CoverageLoss::None;
}

Lowerer::CoverageLoss Lowerer::coverageEntry(const ast::CovergroupType& group,
                                             const ast::Expression& entry,
                                             const CoveragePoint& point,
                                             std::vector<CoverageRange>& out) {
    const auto width = point.width;
    const bool isSigned = point.isSigned, fourState = point.fourState;
    if (point.real) {
        // A range as one interval.
        std::vector<RealCoverageMember> members;
        const auto loss = realCoverageEntry(group, entry, point,
                                            std::numeric_limits<double>::infinity(), members);
        for (auto& member : members)
            out.push_back(std::move(member.range));
        return loss;
    }
    // A value as written, before its cast to the point's type (19.5.7);
    // '0, '1, 'x and 'z fill the point (5.7.1).
    const auto written = [&](const ast::Expression& e) {
        const auto& raw = e.unwrapImplicitConversions();
        auto value = coverageInteger(group, raw);
        if (raw.kind != ast::ExpressionKind::UnbasedUnsizedIntegerLiteral) return value;
        if (!value.hasUnknown()) return coverageInteger(group, e);
        const bool z = exactlyEqual(value, SVInt::createFillZ(value.getBitWidth(), false));
        return z ? SVInt::createFillZ(width, isSigned) : SVInt::createFillX(width, isSigned);
    };
    const auto* range = entry.as_if<ast::ValueRangeExpression>();
    if (!range) {
        auto b = written(entry);
        if (b.hasUnknown() && !writesUnknown(entry)) return CoverageLoss::Unknown;
        auto v = resolveCoverageValue(b, width, isSigned, fourState);
        if (!v) return CoverageLoss::Value;
        // A value with x or z matches by case equality (19.5.4).
        const bool exact = v->hasUnknown();
        out.push_back({*v, *v, false, exact});
        return CoverageLoss::None;
    }
    // A $ bound is the lowest or highest value of the point's type (11.4.13,
    // 19.5.1).
    const auto boundOf = [&](const ast::Expression& e, bool highest) {
        if (e.unwrapImplicitConversions().kind == ast::ExpressionKind::UnboundedLiteral)
            return coverageTypeLimit(width, isSigned, highest);
        return written(e);
    };
    bool narrowed = false;
    std::optional<CoverageRange> held;
    if (range->rangeKind == ast::ValueRangeKind::Simple) {
        held = resolveCoverageRange(boundOf(range->left(), false), boundOf(range->right(), true),
                                    width, isSigned, narrowed);
    } else {
        // The bounds are in the type of the value as written, whatever slang
        // converts either to, then read as those of any range.
        const auto bounds =
            toleranceBounds(coverageInteger(group, range->left().unwrapImplicitConversions()),
                            coverageConstant(group, range->right().unwrapImplicitConversions(),
                                             "nonconstant covergroup value"),
                            range->rangeKind == ast::ValueRangeKind::RelativeTolerance);
        if (!bounds) return CoverageLoss::Range;
        held = resolveCoverageRange(bounds->first.integer(), bounds->second.integer(), width,
                                    isSigned, narrowed);
    }
    if (held) out.push_back(std::move(*held));
    return narrowed ? CoverageLoss::Range : CoverageLoss::None;
}

const Lowerer::CoverageLayout& Lowerer::coverageLayout(const ast::CovergroupType& group,
                                                       const CoverageBinding* binding) {
    const auto key = std::make_pair(&group, binding ? binding->key : std::string{});
    if (auto it = coverageLayouts_.find(key); it != coverageLayouts_.end()) return it->second;
    checkCoverageDeclaration(group);
    struct RestoreBinding {
        const CoverageBinding*& slot;
        const CoverageBinding* previous;
        ~RestoreBinding() { slot = previous; }
    } restoreBinding{coverageBinding_, coverageBinding_};
    coverageBinding_ = binding;
    // Options and bin values belong to the declaration even if its layout
    // is first needed while lowering a constructor in another scope.
    const auto integer = [&](const ast::Expression& expr) { return coverageInteger(group, expr); };
    const auto number = [&](const ast::Expression& expr) {
        const auto value = integer(expr);
        const auto n = value.as<std::uint64_t>();
        if (!n || (value.isSigned() && value.isNegative()))
            unsupported(expr.sourceRange.start(), "unknown or negative covergroup size or option");
        return *n;
    };
    CoverageLayout layout;
    layout.ordinal = coverageOrdinals_.try_emplace(&group, coverageOrdinals_.size()).first->second;
    layout.perInstance = !group.getArguments().empty();
    // The options of 19.7 and 19.7.1. An option of the covergroup that
    // Table 19-2 makes a default of its points or crosses applies to each
    // item that does not set its own.
    struct Given {
        const ast::Expression* expression = nullptr;  ///< Set when not constant.
        slang::ConstantValue value;
    };
    std::map<std::string_view, Given> groupGiven;
    const auto evaluate = [&](const ast::Expression& rhs) -> Given {
        ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
        bindCoverageArguments(context);
        auto value = rhs.eval(context);
        if (value.bad()) return {&rhs, {}};
        return {nullptr, std::move(value)};
    };
    // A count of 32 bits that the layout needs as a constant.
    const auto fixed = [&](const ast::Expression& rhs, std::uint64_t most) {
        const auto n = number(rhs);
        if (n > most) unsupported(rhs.sourceRange.start(), "this value of a coverage option");
        return static_cast<std::uint32_t>(n);
    };
    const auto init = [&](std::uint32_t item, std::string_view name, const Given& given) {
        layout.options.push_back({item, name, given.expression, given.value});
    };
    const auto propagates = [](std::string_view name, bool cross) {
        if (name == "at_least") return true;
        if (cross) return name == "cross_num_print_missing" || name == "cross_retain_auto_bins";
        return name == "auto_bin_max" || name == "detect_overlap";
    };
    std::uint32_t groupMax = 64;
    double groupInterval = 1.0;
    const auto options = [&](CoveragePoint* point, std::uint32_t ordinal, auto list,
                             std::uint32_t& autoMax, double& interval) {
        const bool cross = point && point->symbol->kind == ast::SymbolKind::CoverCross;
        std::vector<std::string_view> own;
        const auto apply = [&](std::string_view name, const ast::Expression& rhs,
                               const Given& given) {
            if (name == "weight" && !given.expression) {
                point->weight = fixed(rhs, INT32_MAX);
                return;
            }
            if (name == "at_least" && !given.expression) {
                point->threshold = fixed(rhs, INT32_MAX);
                if (point->threshold == 0)
                    unsupported(rhs.sourceRange.start(), "an at_least below 1");
                return;
            }
            if (name == "auto_bin_max") autoMax = fixed(rhs, UINT32_MAX);
            if (name == "cross_retain_auto_bins") point->retainAutomatic = fixed(rhs, 1) != 0;
            if (name == "detect_overlap") point->detectOverlap = fixed(rhs, 1) != 0;
            init(ordinal, name, given);
        };
        for (const auto& opt : list) {
            const auto& rhs = opt.getExpression().template as<ast::AssignmentExpression>().right();
            const auto name = opt.getName();
            if (opt.isTypeOption()) {
                // Type options are constant (19.7.1); goal and comment are
                // read where a query names them.
                if (name == "weight") {
                    const auto weight = fixed(rhs, INT32_MAX);
                    if (point)
                        point->typeWeight = weight;
                    else
                        layout.typeWeight = weight;
                    layout.typeWeights = layout.typeWeights || weight != 1;
                } else if (name == "merge_instances" && !point) {
                    layout.mergeInstances = fixed(rhs, 1) != 0;
                } else if (name == "real_interval") {
                    interval = coverageInterval(group, rhs);
                } else if (name == "strobe") {
                    layout.strobe = fixed(rhs, 1) != 0;
                } else if (name == "distribute_first") {
                    layout.distributeFirst = fixed(rhs, 1) != 0;
                } else if (name != "goal" && name != "comment") {
                    unsupported(rhs.sourceRange.start(), "this coverage type option");
                }
                continue;
            }
            const bool layoutOnly = name == "auto_bin_max" || name == "detect_overlap" ||
                                    name == "cross_retain_auto_bins" || name == "per_instance" ||
                                    name == "get_inst_coverage";
            auto given = layoutOnly ? Given{nullptr, slang::SVInt(32, fixed(rhs, UINT32_MAX), true)}
                                    : evaluate(rhs);
            if (!given.expression && (name == "name" || name == "comment") &&
                !given.value.isString())
                unsupported(rhs.sourceRange.start(), "this coverage option");
            if (!point) {
                if (name == "weight" && !given.expression) {
                    layout.weight = fixed(rhs, INT32_MAX);
                    continue;
                }
                if (name == "get_inst_coverage") layout.individualQueries = fixed(rhs, 1) != 0;
                if (name == "auto_bin_max") autoMax = fixed(rhs, UINT32_MAX);
                if (name == "at_least" && !given.expression && fixed(rhs, INT32_MAX) == 0)
                    unsupported(rhs.sourceRange.start(), "an at_least below 1");
                init(UINT32_MAX, name, given);
                if (propagates(name, false) || propagates(name, true))
                    groupGiven.insert_or_assign(name, std::move(given));
                continue;
            }
            own.push_back(name);
            apply(name, rhs, given);
        }
        if (!point) return;
        for (const auto& [name, given] : groupGiven) {
            if (!propagates(name, cross) || std::ranges::find(own, name) != own.end()) continue;
            if (given.expression) {
                apply(name, *given.expression, given);
                continue;
            }
            // A constant of the covergroup.
            const auto n = given.value.integer().as<std::uint64_t>().value_or(0);
            if (name == "at_least") {
                point->threshold = static_cast<std::uint32_t>(n);
            } else {
                if (name == "cross_retain_auto_bins") point->retainAutomatic = n != 0;
                if (name == "detect_overlap") point->detectOverlap = n != 0;
                init(ordinal, name, given);
            }
        }
    };
    options(nullptr, UINT32_MAX,
            coverageOptions(group) |
                std::views::transform([](const auto* option) -> const auto& { return *option; }),
            groupMax, groupInterval);
    // The points first: a cross reads their bins, and one that a derived
    // covergroup puts in the place of its base's may have later points.
    const auto members = coverageItems(group);
    layout.items.resize(members.size());
    std::vector<std::uint32_t> order;
    for (const bool cross : {false, true})
        for (std::uint32_t k = 0; k < members.size(); ++k) {
            layout.items[k].symbol = members[k].symbol;
            if ((members[k].symbol->kind == ast::SymbolKind::CoverCross) == cross)
                order.push_back(k);
        }
    for (const auto ordinal : order) {
        const auto& symbol = *members[ordinal].symbol;
        CoveragePoint item;
        auto pointMax = groupMax;
        // The one type option of the group that is a default of its points
        // (19.7.1).
        auto interval = groupInterval;
        item.symbol = &symbol;
        if (symbol.kind == ast::SymbolKind::Coverpoint) {
            const auto& cp = symbol.as<ast::CoverpointSymbol>();
            item.expression = &cp.getCoverageExpr();
            item.guard = cp.getIffExpr();
            if (!cp.getType().isIntegral() && !cp.getType().isFloating())
                unsupported(cp.location, "nonintegral coverpoint");
            options(&item, ordinal, cp.options, pointMax, interval);
            item.setType(cp.getType());
            const auto width = item.width;
            const bool pointSigned = item.isSigned;
            bool declaredBins = false;
            std::vector<CoverageRange> excluded;
            // Every value a bin of the point names, for its default bins.
            std::vector<CoverageRange> declared;
            std::vector<const ast::CoverageBinSymbol*> defaults;
            const bool fourState = item.fourState;
            const auto valueOf = [&](const SVInt& b, slang::SourceLocation at, bool written,
                                     std::vector<CoverageRange>& out) {
                if (b.hasUnknown() && !written) {
                    warning(at, "a coverage bin value with x or z bits that its expression "
                                "computes, without writing them, takes no part (19.5.7)");
                } else if (auto v = resolveCoverageValue(b, width, pointSigned, fourState)) {
                    // A value with x or z matches by case equality (19.5.4).
                    const bool exact = v->hasUnknown();
                    out.push_back({*v, *v, false, exact});
                } else {
                    warning(at, "a coverage bin value that the coverpoint type does not hold "
                                "takes no part (19.5.7)");
                }
            };
            const auto lost = [&](CoverageLoss loss, slang::SourceLocation at) {
                switch (loss) {
                    case CoverageLoss::None: break;
                    case CoverageLoss::Value:
                        warning(at, "a coverage bin value that the coverpoint type does not hold "
                                    "takes no part (19.5.7)");
                        break;
                    case CoverageLoss::Range:
                        warning(at, "only the values of a coverage bin range that the coverpoint "
                                    "type holds take part (19.5.7)");
                        break;
                    case CoverageLoss::Unknown:
                        warning(at, "a coverage bin value with x or z bits that its expression "
                                    "computes, without writing them, takes no part (19.5.7)");
                        break;
                }
            };
            // One entry of a value list or a transition item: a value, a
            // range, or for a wildcard bin the patterns of a value (19.5.4).
            const auto entryRanges = [&](const ast::CoverageBinSymbol& bin,
                                         const ast::Expression& entry,
                                         std::vector<CoverageRange>& out) {
                if (bin.isWildcard && !entry.as_if<ast::ValueRangeExpression>()) {
                    const auto& original = entry.unwrapImplicitConversions();
                    const bool unbased =
                        original.kind == ast::ExpressionKind::UnbasedUnsizedIntegerLiteral;
                    auto raw = integer(original);
                    if (unbased && !raw.hasUnknown()) raw = integer(entry);
                    bool outside = false;
                    const bool hasUnknown = raw.hasUnknown();
                    for (auto& pattern : wildcardPatterns(std::move(raw), width, pointSigned,
                                                          unbased && hasUnknown, outside)) {
                        const bool wildcard = pattern.hasUnknown();
                        out.push_back({pattern, pattern, wildcard});
                    }
                    if (outside)
                        warning(bin.location, "wildcard bin values outside the coverpoint type");
                    return;
                }
                lost(coverageEntry(group, entry, item, out), entry.sourceRange.start());
            };
            // The members of ranges in order, with repeats (19.5.1).
            const auto membersOf = [&](const ast::CoverageBinSymbol& bin,
                                       const std::vector<CoverageRange>& ranges,
                                       std::vector<SVInt>& members) {
                const auto append = [&](const SVInt& value) {
                    if (members.size() == 65536)
                        unsupported(bin.location, "large coverage bin array");
                    members.push_back(value);
                };
                for (const auto& range : ranges) {
                    if (range.wildcard) {
                        if (!expandWildcardMembers(range.low, append))
                            unsupported(bin.location, "large coverage bin array");
                    } else if (range.exact) {
                        append(range.low);
                    } else {
                        for (auto value = range.low;; ++value) {
                            append(value);
                            if (exactlyEqual(value, range.high)) break;
                        }
                    }
                }
            };
            // With constructor arguments every guard of the point has its
            // place in declaration order, the same in every construction.
            if (layout.perInstance) item.guards = coverageGuards(symbol);
            const auto guardIndex = [&](const ast::Expression* iff) {
                if (!iff) return UINT32_MAX;
                const auto at = std::ranges::find(item.guards, iff);
                if (at != item.guards.end())
                    return static_cast<std::uint32_t>(at - item.guards.begin());
                item.guards.push_back(iff);
                return static_cast<std::uint32_t>(item.guards.size() - 1);
            };
            const auto setIndex = [&](std::vector<CoverageRange> ranges) {
                for (std::size_t s = 0; s < item.sets.size(); ++s)
                    if (sameCoverageRanges(item.sets[s], ranges))
                        return static_cast<std::uint32_t>(s);
                item.sets.push_back(std::move(ranges));
                return static_cast<std::uint32_t>(item.sets.size() - 1);
            };
            // What the kernel can be told of a wide point (matchesBySets).
            const auto checkSets = [&](const ast::CoverageBinSymbol& bin) {
                if (!item.matchesBySets()) return;
                if (item.matchedSets().size() > 64)
                    unsupported(bin.location,
                                "more than 64 sets of values in the transition and default bins "
                                "of a coverpoint wider than 64 bits");
                // A value with x or z bits is x in the bits of the sets.
                if (std::ranges::any_of(item.sets, [](const auto& set) {
                        return std::ranges::any_of(set, &CoverageRange::exact);
                    }))
                    unsupported(bin.location, "a transition over x or z bits of a coverpoint "
                                              "wider than 64 bits");
            };
            // A transition bin (19.5.2): alternatives of steps, each a value
            // set taken with a repetition.
            const auto transitionBin = [&](const ast::CoverageBinSymbol& bin) {
                using List = ast::CoverageBinSymbol::TransRangeList;
                const bool regular = bin.binsKind == ast::CoverageBinSymbol::Bins;
                const char* marker = regular ? "transition bin"
                                     : bin.binsKind == ast::CoverageBinSymbol::IgnoreBins
                                         ? "ignored transition"
                                         : "illegal transition";
                struct Item {
                    std::vector<CoverageRange> ranges;
                    std::uint32_t kind = 0, min = 1, max = 1;
                };
                std::vector<std::vector<Item>> alternatives;
                checkTransitionLengths(bin);
                for (const auto& set : bin.getTransList()) {
                    auto& alternative = alternatives.emplace_back();
                    for (const auto& list : set) {
                        Item step;
                        for (const auto* e : list.items)
                            entryRanges(bin, *e, step.ranges);
                        step.kind = list.repeatKind == List::GoTo             ? 1
                                    : list.repeatKind == List::Nonconsecutive ? 2
                                                                              : 0;
                        if (list.repeatFrom) {
                            const auto from = number(*list.repeatFrom);
                            const auto to = list.repeatTo ? number(*list.repeatTo) : from;
                            if (from == 0 || to < from || to > 65536)
                                unsupported(list.repeatFrom->sourceRange.start(),
                                            "a transition repetition of 0, reversed or above "
                                            "65536");
                            step.min = static_cast<std::uint32_t>(from);
                            step.max = static_cast<std::uint32_t>(to);
                        }
                        alternative.push_back(std::move(step));
                    }
                    if (alternative.size() == 1 && alternative[0].max == 1)
                        declarationError(bin.location, "a transition of length 0");
                }
                // An item whose values all take no part matches no sample:
                // its alternatives go, and a bin left with none is empty and
                // has no counter (19.5.6, 19.5.7).
                std::erase_if(alternatives, [](const std::vector<Item>& alternative) {
                    return std::ranges::any_of(alternative,
                                               [](const Item& s) { return s.ranges.empty(); });
                });
                if (alternatives.empty()) return;
                CoveragePoint::Transition proto{marker,
                                                regular ? std::string{} : std::string(bin.name),
                                                guardIndex(bin.getIffExpr()),
                                                {}};
                proto.symbol = &bin;
                proto.binName = {std::string(bin.name)};
                if (!regular || !bin.isArray) {
                    for (auto& alternative : alternatives) {
                        auto& steps = proto.alternatives.emplace_back();
                        for (auto& s : alternative)
                            steps.push_back({setIndex(std::move(s.ranges)), s.kind, s.min, s.max});
                    }
                    item.transitions.push_back(std::move(proto));
                    return;
                }
                // A bin array has a bin for each sequence of values: each
                // repetition takes any value of its item (19.5.2).
                for (const auto& alternative : alternatives) {
                    std::vector<std::vector<std::uint32_t>> sequences{{}};
                    for (const auto& s : alternative) {
                        std::vector<SVInt> values;
                        membersOf(bin, s.ranges, values);
                        std::vector<std::uint32_t> singles;
                        // kirimasim: unordered-ok Used only to test membership.
                        std::unordered_set<SVInt> seen;
                        for (const auto& v : values)
                            if (seen.insert(v).second)
                                singles.push_back(setIndex({{v, v, false, v.hasUnknown()}}));
                        std::vector<std::vector<std::uint32_t>> next;
                        for (const auto& prefix : sequences) {
                            std::vector<std::vector<std::uint32_t>> partial{prefix};
                            for (std::uint32_t c = 1; c <= s.max; ++c) {
                                std::vector<std::vector<std::uint32_t>> grown;
                                for (const auto& p : partial)
                                    for (const auto v : singles) {
                                        if (grown.size() + next.size() >= 65536)
                                            unsupported(bin.location, "large coverage bin array");
                                        grown.push_back(p);
                                        grown.back().push_back(v);
                                    }
                                partial = std::move(grown);
                                if (c >= s.min)
                                    next.insert(next.end(), partial.begin(), partial.end());
                            }
                        }
                        sequences = std::move(next);
                    }
                    for (const auto& sequence : sequences) {
                        if (item.transitions.size() >= 65536)
                            unsupported(bin.location, "large coverage bin array");
                        auto& t = item.transitions.emplace_back(proto);
                        auto& steps = t.alternatives.emplace_back();
                        auto& name = t.binName.text;
                        for (const auto s : sequence) {
                            name += steps.empty() ? "[" : "=>";
                            name += coverageValueText(cp.getType(), item.sets[s].front().low);
                            steps.push_back({s, 0, 1, 1});
                        }
                        name += ']';
                    }
                }
            };
            // A default bin (19.5.1) takes the known values outside the
            // values that the point's other bins declare.
            const auto defaultBin = [&](const ast::CoverageBinSymbol& bin) {
                const auto guard = guardIndex(bin.getIffExpr());
                if (bin.isDefaultSequence) {
                    // An illegal one counts nothing and makes its transition
                    // an error (19.5.6).
                    if (bin.binsKind == ast::CoverageBinSymbol::IllegalBins)
                        item.defaults.push_back(
                            {"illegal default sequence", std::string(bin.name), guard, {}});
                    else
                        item.defaults.push_back(
                            {"default sequence", {}, guard, {}, {{std::string(bin.name)}}});
                    return;
                }
                auto others = mergeCoverageRanges(declared);
                if (bin.binsKind == ast::CoverageBinSymbol::IllegalBins) {
                    item.defaults.push_back(
                        {"illegal default", std::string(bin.name), guard, {std::move(others)}});
                    return;
                }
                if (!bin.isArray) {
                    item.defaults.push_back(
                        {"default bin", {}, guard, {std::move(others)}, {{std::string(bin.name)}}});
                    return;
                }
                const auto values = width > 64
                                        ? std::nullopt
                                        : coverageComplement(others, width, pointSigned, 65536);
                if (!values) unsupported(bin.location, "large coverage bin array");
                if (values->empty()) return;
                CoveragePoint::Default out{"default bins", {}, guard, {}};
                const auto* size = bin.getNumberOfBinsExpr();
                const auto count =
                    size ? std::min<std::uint64_t>(number(*size), values->size()) : values->size();
                const auto per = values->size() / count;
                for (std::size_t i = 0; i < count; ++i) {
                    const auto end = i + 1 == count ? values->size() : (i + 1) * per;
                    std::vector<CoverageRange> members;
                    for (auto j = i * per; j < end; ++j)
                        members.push_back({(*values)[j], (*values)[j]});
                    out.sets.push_back(mergeCoverageRanges(members));
                    const auto& value = (*values)[i * per];
                    out.binNames.push_back(
                        size ? coverageIndexName(bin.name, i)
                             : coverageValueName(bin.name, cp.getType(), value, value));
                }
                item.defaults.push_back(std::move(out));
            };
            for (const auto& bin : cp.membersOfType<ast::CoverageBinSymbol>()) {
                const bool regular = bin.binsKind == ast::CoverageBinSymbol::Bins;
                const auto* iff = bin.getIffExpr();
                if (iff && bin.binsKind == ast::CoverageBinSymbol::IgnoreBins)
                    unsupported(iff->sourceRange.start(), "an ignore bin with iff");
                if (bin.isDefault) {
                    declaredBins = true;
                    defaults.push_back(&bin);
                    continue;
                }
                if (!bin.getTransList().empty()) {
                    declaredBins = declaredBins || regular;
                    transitionBin(bin);
                    checkSets(bin);
                    continue;
                }
                declaredBins = declaredBins || regular;
                const bool array = regular && bin.isArray;
                const auto* size = bin.getNumberOfBinsExpr();
                std::vector<CoverageRange> ranges;
                // The values and intervals of an array of real bins, with
                // the names that tell them apart.
                std::vector<RealCoverageMember> reals;
                if (const auto* set = bin.getSetCoverageExpr()) {
                    // A set expression is evaluated at construction (19.5.1.2);
                    // without constructor arguments that is at elaboration.
                    ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
                    bindCoverageArguments(context);
                    const auto value = set->eval(context);
                    const bool written = writesUnknown(*set);
                    const auto element = [&](const slang::ConstantValue& e) {
                        if (item.real) {
                            const double n = e.convertToReal().real();
                            if (item.shortReal ? static_cast<double>(static_cast<float>(n)) != n
                                               : std::isnan(n)) {
                                lost(CoverageLoss::Value, set->sourceRange.start());
                                return;
                            }
                            ranges.push_back(reals.emplace_back(realValueMember(n)).range);
                            return;
                        }
                        if (!e.isInteger())
                            unsupported(set->sourceRange.start(),
                                        "nonconstant or nonintegral coverage bin set");
                        if (bin.isWildcard) {
                            auto raw = e.convertToInt(width, pointSigned, true).integer();
                            bool outside = false;
                            for (auto& pattern : wildcardPatterns(std::move(raw), width,
                                                                  pointSigned, false, outside))
                                ranges.push_back({pattern, pattern, pattern.hasUnknown()});
                        } else {
                            valueOf(e.integer(), set->sourceRange.start(), written, ranges);
                        }
                    };
                    if (value.isUnpacked())
                        for (const auto& e : value.elements())
                            element(e);
                    else if (value.isQueue())
                        for (const auto& e : *value.queue())
                            element(e);
                    else
                        unsupported(set->sourceRange.start(),
                                    "nonconstant or nonintegral coverage bin set");
                } else if (item.real && array) {
                    for (const auto* entry : bin.getValues())
                        lost(realCoverageEntry(group, *entry, item, interval, reals),
                             entry->sourceRange.start());
                    for (const auto& member : reals)
                        ranges.push_back(member.range);
                } else {
                    for (const auto* entry : bin.getValues())
                        entryRanges(bin, *entry, ranges);
                }
                // What an array of bins shares out: values, or the intervals
                // of a real point.
                std::vector<CoverageRange> items;
                std::vector<SVInt> members;
                // With distribute_first, the values are shared out before the
                // with clause: whether it keeps each of them (19.5.1.1).
                std::vector<bool> kept;
                if (const auto* with = bin.getWithExpr()) {
                    // The values that satisfy the expression, in order, as if
                    // evaluated at construction (19.5.1.1).
                    if (bin.getValues().empty()) {
                        if (width > 16)
                            unsupported(with->sourceRange.start(),
                                        "a with clause over more than 65536 values");
                        SVInt low(width, 0, pointSigned), high(width, 0, pointSigned);
                        high.setAllOnes();
                        if (pointSigned) {
                            low = SVInt(width, 1, true).shl(width - 1);
                            high = low - SVInt(width, 1, true);
                        }
                        ranges.push_back({low, high});
                    }
                    std::vector<SVInt> candidates;
                    membersOf(bin, ranges, candidates);
                    const ast::Symbol* iterator = nullptr;
                    auto finder =
                        ast::makeVisitor([&](auto& v, const ast::NamedValueExpression& e) {
                            if (e.symbol.kind == ast::SymbolKind::Iterator) iterator = &e.symbol;
                            v.visitDefault(e);
                        });
                    with->visit(finder);
                    ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
                    // The iterators share the frame of the arguments: slang reads locals
                    // only from the top frame.
                    bindCoverageArguments(context);
                    if (!coverageBinding_) context.pushEmptyFrame();
                    auto* local =
                        iterator ? context.createLocal(&iterator->as<ast::ValueSymbol>()) : nullptr;
                    for (const auto& value : candidates) {
                        if (local) *local = slang::ConstantValue(value);
                        const auto keep = with->eval(context);
                        if (!keep)
                            unsupported(with->sourceRange.start(),
                                        "a with clause that is not a constant function of item");
                        if (layout.distributeFirst && array && size) {
                            members.push_back(value);
                            kept.push_back(keep.isTrue());
                        } else if (keep.isTrue()) {
                            members.push_back(value);
                        }
                    }
                    ranges.clear();
                    for (std::size_t i = 0; i < members.size(); ++i)
                        if (kept.empty() || kept[i])
                            ranges.push_back(
                                {members[i], members[i], false, members[i].hasUnknown()});
                } else if (array && !item.real) {
                    membersOf(bin, ranges, members);
                }
                if (bin.getWithExpr()) {
                    for (const auto& range : ranges)
                        if (!range.low.hasUnknown()) declared.push_back({range.low, range.low});
                } else {
                    for (const auto& range : ranges)
                        if (!range.exact) declared.push_back(range);
                }
                if (!regular) {
                    excluded.insert(excluded.end(), ranges.begin(), ranges.end());
                    if (bin.binsKind == ast::CoverageBinSymbol::IllegalBins && !ranges.empty())
                        item.illegal.push_back({std::string(bin.name), std::move(ranges), iff});
                    continue;
                }
                if (!array) {
                    if (!ranges.empty())
                        item.bins.push_back(
                            {std::move(ranges), iff, &bin, {std::string(bin.name)}});
                    continue;
                }
                if (item.real) {
                    items = std::move(ranges);
                } else {
                    items.reserve(members.size());
                    for (const auto& v : members)
                        items.push_back({v, v, false, v.hasUnknown()});
                }
                if (!size && item.real) {
                    // Identical intervals are one bin, and so are values.
                    std::set<std::string_view> seen;
                    for (std::size_t i = 0; i < items.size(); ++i) {
                        const auto& text = reals[i].text;
                        if (!seen.insert(text).second) continue;
                        // An interval without its high end closes the name.
                        auto name = std::string(bin.name) + "[" + text;
                        if (!text.ends_with(')')) name += ']';
                        item.bins.push_back({{std::move(items[i])}, iff, &bin, {std::move(name)}});
                    }
                    continue;
                }
                if (!size) {
                    // An open array has one bin per distinct value.
                    // kirimasim: unordered-ok Used only to test membership.
                    std::unordered_set<SVInt> seen;
                    for (auto& value : items)
                        if (seen.insert(value.low).second) {
                            auto name =
                                coverageValueName(bin.name, cp.getType(), value.low, value.low);
                            item.bins.push_back({{std::move(value)}, iff, &bin, std::move(name)});
                        }
                    continue;
                }
                // A fixed bin array partitions the list with its repeats.
                // Trailing empty bins do not contribute (19.5.1, 19.11.1).
                const auto requested = number(*size);
                if (requested == 0) unsupported(bin.location, "zero-sized coverage bin array");
                const auto count = std::min<std::uint64_t>(requested, items.size());
                if (count == 0) continue;
                const auto per = items.size() / count;
                for (std::size_t i = 0; i < count; ++i) {
                    auto& values = item.bins.emplace_back();
                    values.guard = iff;
                    values.symbol = &bin;
                    values.name = coverageIndexName(bin.name, i);
                    const auto end = i + 1 == count ? items.size() : (i + 1) * per;
                    for (auto j = i * per; j < end; ++j)
                        if (kept.empty() || kept[j]) values.ranges.push_back(std::move(items[j]));
                    // A bin that the with clause leaves nothing is no bin.
                    if (values.ranges.empty()) item.bins.pop_back();
                }
            }
            if (!declaredBins) automaticCoverageBins(item, cp, pointMax);
            excludeCoverageValues(item.bins, excluded);
            // Values that an array of bins shares out become ranges again.
            for (auto& bin : item.bins)
                bin.ranges = mergeCoverageRanges(bin.ranges);
            // A sequence of a transition bin that cannot be matched without
            // matching an ignored or illegal transition is removed, and a
            // bin left with none is empty (19.5.5, 19.5.6), as a counted
            // match that contains an excluded one is (whatever its iff).
            std::vector<std::vector<CoverageTransitionItem>> excludedTransitions;
            const auto itemsOf = [&](const std::vector<CoveragePoint::Step>& steps) {
                std::vector<CoverageTransitionItem> items;
                items.reserve(steps.size());
                for (const auto& s : steps)
                    items.push_back({item.sets[s.set], s.kind, s.min, s.max});
                return items;
            };
            for (const auto& t : item.transitions)
                if (std::string_view(t.marker) != "transition bin")
                    for (const auto& steps : t.alternatives)
                        excludedTransitions.push_back(itemsOf(steps));
            if (!excludedTransitions.empty())
                std::erase_if(item.transitions, [&](CoveragePoint::Transition& t) {
                    if (std::string_view(t.marker) != "transition bin") return false;
                    std::erase_if(
                        t.alternatives, [&](const std::vector<CoveragePoint::Step>& steps) {
                            const auto excluded = coverageTransitionExcluded(
                                itemsOf(steps), excludedTransitions, width, pointSigned, fourState,
                                std::size_t{1} << 20);
                            if (!excluded)
                                unsupported(t.symbol ? t.symbol->location : cp.location,
                                            "a transition bin whose exclusions take more than "
                                            "1048576 states to check, or that reads wildcard "
                                            "values of a coverpoint wider than 16 bits");
                            return *excluded;
                        });
                    return t.alternatives.empty();
                });
            // A cross reads the values of the last items (19.6.1).
            for (auto& t : item.transitions)
                for (const auto& steps : t.alternatives) {
                    const auto& set = item.sets[steps.back().set];
                    t.last.insert(t.last.end(), set.begin(), set.end());
                }
            if (item.detectOverlap) warnCoverageOverlaps(cp, item);
            for (const auto* bin : defaults) {
                defaultBin(*bin);
                checkSets(*bin);
            }
        } else if (symbol.kind == ast::SymbolKind::CoverCross) {
            const auto& cross = symbol.as<ast::CoverCrossSymbol>();
            options(&item, ordinal, cross.options, pointMax, interval);
            item.guard = cross.getIffExpr();
            if (layout.perInstance) item.guards = coverageGuards(symbol);
            coverageCross(group, layout, item, cross);
        }
        if (!members[ordinal].counted) {
            // It is no point of the covergroup, and gives a cross its bins
            // alone: its options and its illegal bins have no effect.
            item.counted = false;
            item.illegal.clear();
            for (auto& t : item.transitions)
                if (std::string_view(t.marker) == "illegal transition")
                    t.marker = "ignored transition";
            std::erase_if(item.defaults, [](const CoveragePoint::Default& d) {
                return std::string_view(d.marker).starts_with("illegal");
            });
            std::erase_if(layout.options,
                          [&](const CoverageOptionInit& option) { return option.item == ordinal; });
        }
        layout.items[ordinal] = std::move(item);
    }
    // The options of the group, then those of its items in their order.
    std::ranges::stable_sort(layout.options, {}, [](const CoverageOptionInit& option) {
        return option.item == UINT32_MAX ? 0 : option.item + 1;
    });
    return coverageLayouts_.emplace(key, std::move(layout)).first->second;
}

Val Lowerer::lowerCoverageNew(const ast::NewCovergroupExpression& e) {
    const auto& group = e.type->getCanonicalType().as<ast::CovergroupType>();
    if (!coverageMayBeExtended(group)) return constructCoverage(group, e, nullptr);
    // The class of the object decides which covergroup is made (19.4.1).
    const CoverageOperation made{.group = &group, .created = &e};
    std::vector<sir::Operand> actuals;
    for (std::size_t i = 0; i < group.getArguments().size(); ++i) {
        const auto& formal = *group.getArguments()[i];
        const auto& actual = *e.arguments[i];
        const auto at = actual.sourceRange.start();
        const auto type = typeOf(formal.getType(), at);
        if (sir::coverageNumber(type) && formal.direction != ast::ArgumentDirection::Ref)
            actuals.push_back(coerce(lowerExpr(actual), type, at).op);
    }
    const auto sl = e.sourceRange.start();
    return dispatchCoverage(made, classReceiver(sl), std::move(actuals), sl);
}

Val Lowerer::constructCoverage(const ast::CovergroupType& group,
                               const ast::NewCovergroupExpression& e,
                               const std::vector<Val>* given) {
    // The actuals are evaluated when new runs (19.3). The bins read those
    // that are constant; a default comes from the declaration.
    const auto formals = group.getArguments();
    CoverageBinding actuals;
    actuals.site = e.sourceRange.start();
    for (std::size_t i = 0; i < formals.size() && i < e.arguments.size(); ++i) {
        ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
        auto value = e.arguments[i]->eval(context);
        if (value && formals[i]->direction != ast::ArgumentDirection::Ref) {
            actuals.key += std::to_string(i) + "=" + value.toString() + ";";
            actuals.values.emplace_back(formals[i], std::move(value));
        }
    }
    const auto& layout = coverageLayout(group, formals.empty() ? nullptr : &actuals);
    std::vector<sir::Operand> args{sir::Operand::str("$coverage.new")};
    if (group.getParentScope()->asSymbol().kind == ast::SymbolKind::ClassType)
        args.push_back(classReceiver(e.sourceRange.start()).op);
    args.push_back(sir::Operand::name(coverageTypeName(group)));
    args.push_back(constant(sir::u2(32), layout.ordinal).op);
    args.push_back(constant(sir::u2(32), layout.weight).op);
    // The flags, the group's type weight and the items' type weights
    // (SIR_SPEC, "Functional covergroup records in format 1"): bit 0 merges
    // the instances, bit 1 keeps the instance query individual.
    const bool typed = layout.mergeInstances || layout.typeWeights;
    if (typed) {
        args.push_back(constant(sir::u2(32), (layout.mergeInstances ? 1U : 0U) |
                                                 (layout.individualQueries ? 2U : 0U))
                           .op);
        args.push_back(constant(sir::u2(32), layout.typeWeight).op);
    }
    const auto sl = e.sourceRange.start();
    const auto u32 = [&](std::uint32_t n) { return constant(sir::u2(32), n).op; };
    // A sample gives every guard of the declaration. The record states their
    // number when a bin that is empty, and so has no counter and no record
    // (19.5.5, 19.11.1), leaves one of them unnamed.
    const auto guardCount = [&](const CoveragePoint& item, std::set<std::uint32_t> named) {
        named.erase(UINT32_MAX);
        if (named.size() == item.guards.size()) return;
        args.push_back(sir::Operand::str("bin guards"));
        args.push_back(u32(static_cast<std::uint32_t>(item.guards.size())));
    };
    // The names of the bins, which merge the instances whose bins differ
    // (19.11.3) and which the coverage file has.
    const auto binNames = [&](const CoveragePoint& item) {
        const auto runs = coverageNameRuns(item.counterNames());
        if (runs.empty()) return;
        args.push_back(sir::Operand::str("bin names"));
        args.push_back(u32(static_cast<std::uint32_t>(runs.size())));
        for (const auto& run : runs) {
            args.push_back(sir::Operand::str(run.text));
            args.push_back(u32(run.count));
            if (!run.count) continue;
            for (const auto n : {run.first, run.size})
                args.push_back(constant(sir::s2(64), static_cast<std::uint64_t>(n)).op);
        }
    };
    for (const auto& item : layout.items) {
        std::set<std::uint32_t> named;
        args.push_back(sir::Operand::str(std::string(item.symbol->name)));
        const auto source = loc(item.symbol->location);
        for (auto n :
             {source.file, source.line, source.column, static_cast<std::uint32_t>(item.bins.size()),
              item.threshold, item.weight, item.left, item.right})
            args.push_back(u32(n));
        if (typed) args.push_back(u32(item.typeWeight));
        if (item.left != UINT32_MAX) {
            // The points of a cross of more than two, and its bins of its
            // own as boxes of the points' bin ordinals.
            if (!item.points.empty()) {
                args.push_back(sir::Operand::str("cross points"));
                args.push_back(u32(static_cast<std::uint32_t>(item.points.size())));
                for (const auto p : item.points)
                    args.push_back(u32(p));
            }
            if (!item.retainAutomatic && !item.crossBins.empty())
                args.push_back(sir::Operand::str("without automatic cross bins"));
            for (const auto& bin : item.crossBins) {
                const std::string_view marker = bin.marker;
                args.push_back(sir::Operand::str(std::string(marker)));
                if (marker == "illegal cross") args.push_back(sir::Operand::str(bin.name));
                if (marker != "ignored cross") {
                    args.push_back(u32(bin.guard));
                    named.insert(bin.guard);
                }
                args.push_back(u32(static_cast<std::uint32_t>(bin.boxes.size())));
                for (const auto& box : bin.boxes)
                    for (const auto& ranges : box) {
                        args.push_back(u32(static_cast<std::uint32_t>(ranges.size())));
                        for (const auto& [lo, hi] : ranges) {
                            args.push_back(u32(lo));
                            args.push_back(u32(hi));
                        }
                    }
            }
            guardCount(item, std::move(named));
            binNames(item);
            continue;
        }
        if (!item.counted) args.push_back(sir::Operand::str("only in crosses"));
        binNames(item);
        if (!layout.perInstance && !item.matchesValues() && item.sets.empty()) continue;
        // The bins the kernel matches (SIR_SPEC, "Functional covergroup
        // records in format 1"); with constructor arguments, the value bins
        // too, as sets after the transitions' (19.3).
        const bool bySets = item.matchesBySets();
        const auto type = bySets ? coverageSetsType(item) : coverageType(item, sl);
        std::int32_t set = 0;
        const auto appendSet = [&](const std::vector<CoverageRange>& ranges) {
            if (!bySets) return appendCoverageRanges(args, ranges, type, sl);
            // The bit of this set, whatever the others are.
            SVInt pattern(type.width, 0, false);
            pattern.setAllX();
            pattern.set(set, set, SVInt(slang::logic_t(true)));
            ++set;
            appendCoverageRanges(args, {{pattern, pattern, true}}, type, sl);
        };
        auto sets = item.sets;
        std::vector<std::tuple<std::string, std::uint32_t, std::uint32_t>> values;
        if (layout.perInstance) {
            const auto setOf = [&](const std::vector<CoverageRange>& ranges) {
                for (std::size_t k = 0; k < sets.size(); ++k)
                    if (sameCoverageRanges(sets[k], ranges)) return static_cast<std::uint32_t>(k);
                sets.push_back(ranges);
                return static_cast<std::uint32_t>(sets.size() - 1);
            };
            const auto guardOf = [&](const ast::Expression* iff) {
                const auto at = std::ranges::find(item.guards, iff);
                return iff && at != item.guards.end()
                           ? static_cast<std::uint32_t>(at - item.guards.begin())
                           : UINT32_MAX;
            };
            for (const auto& bin : item.bins)
                values.emplace_back(std::string{}, guardOf(bin.guard), setOf(bin.ranges));
            for (const auto& bin : item.illegal)
                values.emplace_back(bin.name, guardOf(bin.guard), setOf(bin.ranges));
        }
        for (const auto& ranges : sets) {
            args.push_back(sir::Operand::str("transition set"));
            appendSet(ranges);
        }
        for (const auto& [name, guard, set] : values) {
            args.push_back(sir::Operand::str(name.empty() ? "value bin" : "illegal bin"));
            if (!name.empty()) args.push_back(sir::Operand::str(name));
            args.push_back(u32(guard));
            args.push_back(u32(set));
            named.insert(guard);
        }
        for (const auto& transition : item.transitions) {
            const std::string_view marker = transition.marker;
            args.push_back(sir::Operand::str(std::string(marker)));
            if (marker == "illegal transition") args.push_back(sir::Operand::str(transition.name));
            if (marker != "ignored transition") {
                args.push_back(u32(transition.guard));
                named.insert(transition.guard);
            }
            args.push_back(u32(static_cast<std::uint32_t>(transition.alternatives.size())));
            for (const auto& steps : transition.alternatives) {
                args.push_back(u32(static_cast<std::uint32_t>(steps.size())));
                for (const auto& step : steps)
                    for (const auto n : {step.set, step.kind, step.min, step.max})
                        args.push_back(u32(n));
            }
        }
        for (const auto& d : item.defaults) {
            const std::string_view marker = d.marker;
            args.push_back(sir::Operand::str(std::string(marker)));
            if (marker == "illegal default" || marker == "illegal default sequence")
                args.push_back(sir::Operand::str(d.name));
            args.push_back(u32(d.guard));
            named.insert(d.guard);
            if (marker == "default bins")
                args.push_back(u32(static_cast<std::uint32_t>(d.sets.size())));
            for (const auto& ranges : d.sets)
                appendSet(ranges);
        }
        guardCount(item, std::move(named));
    }
    auto handle = emit(sir::Op::Syscall, sir::u2(64), std::move(args), sl);
    if (!formals.empty()) {
        // Every actual, for the expressions that read it when sampling: an
        // input's value, or a ref to a static variable (19.3).
        std::vector<sir::Operand> bind{sir::Operand::str("$coverage.bind"), handle.op};
        for (std::size_t i = 0; i < formals.size(); ++i) {
            const auto& actual = *e.arguments[i];
            const auto pos = actual.sourceRange.start();
            const auto type = typeOf(formals[i]->getType(), pos);
            if (!sir::coverageNumber(type)) {
                bind.push_back(constant(sir::u2(1), 0).op);
                continue;
            }
            if (formals[i]->direction == ast::ArgumentDirection::Ref) {
                const auto* symbol = namedSymbol(actual);
                const auto* variable = symbol ? symbol->as_if<ast::VariableSymbol>() : nullptr;
                if (!variable || variable->lifetime != ast::VariableLifetime::Static ||
                    variable->kind == ast::SymbolKind::ClassProperty)
                    unsupported(pos, "a ref covergroup argument that is not a static variable");
                bind.push_back(refOf(actual, false, pos).op);
            } else
                bind.push_back(given ? (*given)[i].op : coerce(lowerExpr(actual), type, pos).op);
        }
        emitVoid(sir::Op::Syscall, std::move(bind), sl);
    }
    // The options follow the registration of the sampling event, which
    // the kernel needs right after the construction; neither samples
    // before the constructor returns.
    const auto finish = [&] {
        if (!layout.options.empty()) lowerCoverageOptionInits(group, layout, handle, sl);
        return handle;
    };
    const auto* timing = group.getCoverageEvent();
    if (!timing || layout.items.empty()) return finish();
    // The kernel watches one unguarded edge of a one-bit signal when every
    // input is a static signal, a property of the receiver or a constant;
    // any other event runs a process of its own (19.3). Both sample when
    // the event occurs.
    bool watchable = !layout.perInstance && !layout.strobe;
    const auto binding = [&](const ast::Expression& ex, bool bit,
                             bool allowConstant) -> sir::Operand {
        const auto pos = ex.sourceRange.start();
        const auto type = typeOf(*ex.type, pos);
        if (!sir::isIntegral(type) || type.width > 64 || (bit && type.width != 1)) {
            watchable = false;
            return {};
        }
        if (allowConstant) {
            ast::EvalContext eval(group, ast::EvalFlags::SpecparamsAllowed);
            const auto value = ex.eval(eval);
            if (value.isInteger()) return constantFrom(value, type, pos).op;
        }
        const ast::Symbol* symbol = ownSymbol(ex);
        if (symbol && symbol->kind == ast::SymbolKind::ClassProperty) {
            const auto found = classFields_.find(&symbol->as<ast::ClassPropertySymbol>());
            if (found != classFields_.end()) return sir::Operand::classField(found->second);
        }
        if (symbol && symbol->isValue() && symbol->getParentScope() &&
            instanceOfBody(symbol->getParentScope()->asSymbol()) != nullptr) {
            const auto slot = slotOf(symbol->as<ast::ValueSymbol>(), pos);
            if (design_.slot(slot).dims.empty()) return sir::Operand::slot(slot);
        }
        watchable = false;
        return {};
    };
    const auto* event = timing->as_if<ast::SignalEventControl>();
    if (!event || event->iffCondition ||
        (event->edge != ast::EdgeKind::PosEdge && event->edge != ast::EdgeKind::NegEdge))
        watchable = false;
    std::vector<sir::Operand> watch;
    if (watchable)
        watch = {sir::Operand::str("$coverage.watch"), handle.op,
                 sir::Operand::str(event->edge == ast::EdgeKind::PosEdge ? "posedge" : "negedge"),
                 binding(event->expr, true, false)};
    for (std::size_t k = 0; watchable && k < layout.items.size(); ++k) {
        const auto& item = layout.items[k];
        watch.push_back(item.guard ? binding(*item.guard, true, true) : constant(sir::u2(1), 1).op);
        watch.push_back(item.expression ? binding(*item.expression, false, true)
                                        : constant(sir::u2(1), 0).op);
        watch.push_back(constant(sir::u2(32), item.bins.size()).op);
        const auto addRanges = [&](const std::vector<CoverageRange>& ranges,
                                   const ast::Expression* guard) {
            if (guard) {
                watch.push_back(sir::Operand::str("iff"));
                watch.push_back(binding(*guard, true, true));
            }
            appendCoverageRanges(watch, ranges, coverageType(item, sl), sl);
        };
        for (const auto& bin : item.bins)
            addRanges(bin.ranges, bin.guard);
        for (const auto& bin : item.illegal) {
            watch.push_back(sir::Operand::str("illegal"));
            watch.push_back(sir::Operand::str(bin.name));
            addRanges(bin.ranges, bin.guard);
        }
        if (!item.guards.empty()) {
            watch.push_back(sir::Operand::str("guards"));
            for (const auto* guard : item.guards)
                watch.push_back(binding(*guard, true, true));
        }
    }
    if (watchable) {
        emitVoid(sir::Op::Syscall, std::move(watch), sl);
        return finish();
    }
    const auto sampler = coverageSampler(group, layout, *timing, sl);
    emitVoid(sir::Op::Syscall,
             {sir::Operand::str("$coverage.sampler"), handle.op, sir::Operand::process(sampler)},
             sl);
    return finish();
}

std::uint32_t Lowerer::coverageItemOrdinal(const ast::CovergroupType& group,
                                           const ast::Symbol* item, slang::SourceLocation sl) {
    if (!item) return UINT32_MAX;
    // Every construction has the same items, in declaration order.
    const auto& layout =
        group.getArguments().empty() ? coverageLayout(group) : coverageShape(group);
    const auto it = std::ranges::find(layout.items, item, &CoveragePoint::symbol);
    if (it == layout.items.end()) unsupported(sl, "unbound coverage point");
    return static_cast<std::uint32_t>(it - layout.items.begin());
}

bool Lowerer::isCoverageOptions(const ast::Symbol& symbol) {
    return symbol.kind == ast::SymbolKind::ClassProperty &&
           symbol.as<ast::ClassPropertySymbol>().flags.has(ast::VariableFlags::CompilerGenerated) &&
           (symbol.name == "option" || symbol.name == "type_option");
}

std::optional<Lowerer::CoverageOptionAccess>
Lowerer::coverageOptionAccess(const ast::Expression& e) {
    // option.m or type_option.m, where option and type_option are the
    // structures that slang declares in each covergroup, point and cross.
    const auto* access = e.as_if<ast::MemberAccessExpression>();
    if (!access || access->member.kind != ast::SymbolKind::Field) return {};
    const auto& value = access->value();
    const ast::Symbol* property = nullptr;
    const ast::Expression* base = nullptr;
    if (const auto* outer = value.as_if<ast::MemberAccessExpression>()) {
        property = &outer->member;
        base = &outer->value();
    } else if (const auto* named = value.as_if<ast::NamedValueExpression>()) {
        property = &named->symbol;
    }
    if (!property || !isCoverageOptions(*property)) return {};
    const auto* scope = property->getParentScope();
    if (!scope) return {};
    CoverageOptionAccess result;
    const auto* owner = &scope->asSymbol();
    if (owner->kind == ast::SymbolKind::Coverpoint || owner->kind == ast::SymbolKind::CoverCross) {
        result.item = owner;
        owner = &owner->getParentScope()->asSymbol();
        // g.cp.option: the handle is the value of the point's access.
        if (base) {
            const auto* point = base->as_if<ast::MemberAccessExpression>();
            base = point && &point->member == result.item ? &point->value() : nullptr;
        }
    }
    if (owner->kind != ast::SymbolKind::CovergroupBody) return {};
    result.group = &owner->getParentScope()->asSymbol().as<ast::CovergroupType>();
    result.type = property->name == "type_option";
    result.instance = base;
    result.member = access->member.name;
    result.valueType = e.type;
    return result;
}

double Lowerer::coverageInterval(const ast::CovergroupType& group, const ast::Expression& e) {
    const auto value = coverageConstant(group, e, "this value of a coverage option");
    const double interval = value.convertToReal().real();
    if (!(interval > 0))
        declarationError(e.sourceRange.start(), "a real_interval that is not positive (19.7.1)");
    return interval;
}

Val Lowerer::declaredTypeOption(const CoverageOptionAccess& access) {
    if (access.member == "real_interval") {
        // That of the group is the default of its points (19.7.1).
        double interval = 1.0;
        const auto read = [&](const auto& list) {
            for (const auto& opt : list)
                if (opt.isTypeOption() && opt.getName() == access.member)
                    interval = coverageInterval(
                        *access.group,
                        opt.getExpression().template as<ast::AssignmentExpression>().right());
        };
        read(coverageOptions(*access.group) |
             std::views::transform([](const auto* option) -> const auto& { return *option; }));
        if (access.item) read(access.item->as<ast::CoverpointSymbol>().options);
        return realConstant(sir::Type{sir::TypeKind::Real, 0}, interval);
    }
    const bool text = access.member == "comment";
    std::vector<const ast::CoverageOptionSetter*> list;
    if (!access.item)
        list = coverageOptions(*access.group);
    else
        for (const auto& opt : access.item->kind == ast::SymbolKind::Coverpoint
                                   ? access.item->as<ast::CoverpointSymbol>().options
                                   : access.item->as<ast::CoverCrossSymbol>().options)
            list.push_back(&opt);
    for (const auto* opt : list) {
        if (!opt->isTypeOption() || opt->getName() != access.member) continue;
        const auto& rhs = opt->getExpression().as<ast::AssignmentExpression>().right();
        ast::EvalContext context(*access.group, ast::EvalFlags::SpecparamsAllowed);
        const auto value = rhs.eval(context);
        if (text && value.isString()) return stringConstant(value.str());
        if (!text && value.isInteger())
            return constant(sir::s2(32), static_cast<std::uint32_t>(
                                             value.integer().as<std::int64_t>().value_or(0)));
        unsupported(rhs.sourceRange.start(), "this coverage type option");
    }
    // The defaults of Table 19-3.
    if (text) return stringConstant({});
    return constant(sir::s2(32), access.member == "weight" ? 1U
                                 : access.member == "goal" ? 100U
                                                           : 0U);
}

void Lowerer::refuseOptionWaits(
    const std::map<sir::ProcessId, std::set<sir::SubroutineId>>& implicitCallees) {
    const auto refuse = [&](const auto& reads, auto body, bool typeOnly) {
        const auto found = reads.find(body);
        if (found == reads.end()) return;
        for (const OptionRead& read : found->second)
            if (read.type || !typeOnly)
                report(read.at, std::string("waiting for a change of '") +
                                    (read.type ? "type_option" : "option") + "' of a covergroup");
    };
    // A process that waits for what its own body reads. References through a
    // handle add nothing to always_comb and always_latch, whose sensitivity
    // takes in the functions they call (9.2.2.2.1).
    for (std::uint32_t i = 0; i < design_.processes.size(); ++i) {
        const sir::ProcessId id{i};
        const auto kind = design_.process(id).kind;
        const bool comb = kind == sir::ProcessKind::Comb || kind == sir::ProcessKind::Latch;
        if (comb || kind == sir::ProcessKind::CombAt || kind == sir::ProcessKind::Cont ||
            kind == sir::ProcessKind::Override || monitors_.contains(id))
            refuse(optionReads_, id, comb);
        if (const auto called = implicitCallees.find(id); comb && called != implicitCallees.end())
            for (const auto sub : called->second)
                refuse(subOptionReads_, sub, true);
    }
    // The condition of a wait and the expression of an event control, with
    // every function and method that they call.
    std::vector<sir::SubroutineId> pending(waitedOn_.begin(), waitedOn_.end());
    std::set<sir::SubroutineId> seen;
    while (!pending.empty()) {
        const auto sub = pending.back();
        pending.pop_back();
        if (!seen.insert(sub).second) continue;
        refuse(subOptionReads_, sub, false);
        if (const auto called = callees_.all.bySubroutine.find(sub);
            called != callees_.all.bySubroutine.end())
            pending.insert(pending.end(), called->second.begin(), called->second.end());
    }
}

Val Lowerer::lowerCoverageOption(const CoverageOptionAccess& access, slang::SourceLocation sl) {
    const bool fixed = access.member == "real_interval";
    if (!fixed)
        (b_.isSub ? subOptionReads_[b_.sub] : optionReads_[b_.proc]).push_back({sl, access.type});
    // The type of an embedded covergroup follows the class of the object
    // (19.4.1).
    if (access.type && access.instance && coverageMayBeExtended(*access.group)) {
        const CoverageOperation read{.kind = CoverageOperation::Kind::TypeOption,
                                     .group = access.group,
                                     .item = access.item,
                                     .member = access.member};
        const auto value = dispatchCoverage(read, coverageObject(*access.instance, sl), {}, sl);
        return coerce(value, typeOf(*access.valueType, sl), sl);
    }
    // Nothing writes this one after the declaration (19.7.1).
    if (fixed) return coerce(declaredTypeOption(access), typeOf(*access.valueType, sl), sl);
    const bool text = access.member == "name" || access.member == "comment";
    const auto stored = text ? sir::Type{sir::TypeKind::String, 0} : sir::s2(32);
    const auto item = constant(sir::u2(32), coverageItemOrdinal(*access.group, access.item, sl));
    Val result;
    if (access.type) {
        const auto declaration =
            coverageOrdinals_.try_emplace(access.group, coverageOrdinals_.size()).first->second;
        result = emit(
            sir::Op::Syscall, stored,
            {sir::Operand::str("$coverage.type_option"), constant(sir::u2(32), declaration).op,
             item.op, sir::Operand::str(std::string(access.member)), declaredTypeOption(access).op},
            sl);
    } else {
        if (!access.instance) unsupported(sl, "a coverage option without a covergroup handle");
        const auto handle = lowerExpr(*access.instance);
        result = emit(sir::Op::Syscall, stored,
                      {sir::Operand::str("$coverage.option"), handle.op, item.op,
                       sir::Operand::str(std::string(access.member))},
                      sl);
    }
    return coerce(result, typeOf(*access.valueType, sl), sl);
}

Val Lowerer::lowerCoverageOptionStore(const CoverageOptionAccess& access,
                                      const ast::AssignmentExpression& a) {
    const auto sl = a.sourceRange.start();
    if (a.isCompound() || a.isNonBlocking() || a.timingControl)
        unsupported(sl, "a compound, nonblocking or delayed assignment to a coverage option");
    if (access.member == "real_interval") unsupported(sl, "type_option.real_interval");
    const bool text = access.member == "name" || access.member == "comment";
    const auto stored = text ? sir::Type{sir::TypeKind::String, 0} : sir::s2(32);
    // The value, then the handle (SIR_SPEC.md 7.3).
    const auto value = coerce(lowerExpr(a.right()), typeOf(*access.valueType, sl), sl);
    const auto item = constant(sir::u2(32), coverageItemOrdinal(*access.group, access.item, sl));
    const auto operand = coerce(value, stored, sl);
    if (access.type && access.instance && coverageMayBeExtended(*access.group)) {
        const CoverageOperation write{.kind = CoverageOperation::Kind::StoreTypeOption,
                                      .group = access.group,
                                      .item = access.item,
                                      .member = access.member};
        dispatchCoverage(write, coverageObject(*access.instance, sl), {operand.op}, sl);
    } else if (access.type) {
        const auto declaration =
            coverageOrdinals_.try_emplace(access.group, coverageOrdinals_.size()).first->second;
        emitVoid(sir::Op::Syscall,
                 {sir::Operand::str("$coverage.set_type_option"),
                  constant(sir::u2(32), declaration).op, item.op,
                  sir::Operand::str(std::string(access.member)), operand.op},
                 sl);
    } else {
        if (!access.instance) unsupported(sl, "a coverage option without a covergroup handle");
        const auto handle = lowerExpr(*access.instance);
        emitVoid(sir::Op::Syscall,
                 {sir::Operand::str("$coverage.set_option"), handle.op, item.op,
                  sir::Operand::str(std::string(access.member)), operand.op},
                 sl);
    }
    return value;
}

std::optional<Val> Lowerer::lowerCoverageMethod(const ast::CallExpression& call) {
    const auto& method = *std::get<0>(call.subroutine);
    const auto* scope = method.getParentScope();
    if (!scope) return {};
    const auto* part = &scope->asSymbol();
    const ast::Symbol* selected = nullptr;
    if (part->kind == ast::SymbolKind::Coverpoint || part->kind == ast::SymbolKind::CoverCross) {
        selected = part;
        part = &part->getParentScope()->asSymbol();
    }
    if (part->kind != ast::SymbolKind::CovergroupBody) return {};
    const auto& group = part->getParentScope()->asSymbol().as<ast::CovergroupType>();
    // With constructor arguments each instance has its own bins; a method
    // sees the items, which every instance shares.
    const auto& layout =
        group.getArguments().empty() ? coverageLayout(group) : coverageShape(group);
    const auto sl = call.sourceRange.start();
    const auto name = call.getSubroutineName();
    const auto* recv = call.thisClass();
    if (selected && recv) recv = &recv->as<ast::MemberAccessExpression>().value();
    const bool typeQuery = name == "get_coverage";
    if (!recv && !typeQuery) unsupported(sl, "instance coverage method without a receiver");
    // A static method may be qualified by a null handle. Evaluate an explicit
    // receiver once, but select the type by declaration, even before construction.
    // Of an embedded covergroup that a class may extend, the class of the
    // object selects the type, and what sample() samples (19.4.1).
    const bool dispatched =
        recv && coverageMayBeExtended(group) && (typeQuery || (name == "sample" && !selected));
    const auto instance = !recv ? Val{} : dispatched ? coverageObject(*recv, sl) : lowerExpr(*recv);
    const auto handle = typeQuery ? constant(sir::u2(32), layout.ordinal) : instance;
    const auto args = call.arguments();
    const auto formals = method.getArguments();
    Val none{{}, sir::voidType()};
    if (name == "start" || name == "stop") {
        const auto enable = constant(sir::u2(1), name == "start");
        if (selected)
            emitVoid(sir::Op::Syscall,
                     {sir::Operand::str("$coverage.item_enable"), handle.op,
                      constant(sir::u2(32), coverageItemOrdinal(group, selected, sl)).op,
                      enable.op},
                     sl);
        else
            emitVoid(sir::Op::Syscall,
                     {sir::Operand::str("$coverage.enable"), handle.op, enable.op}, sl);
        return none;
    }
    if (name == "set_inst_name" && !selected && args.size() == 1) {
        const auto text = coerce(lowerExpr(*args[0]), sir::Type{sir::TypeKind::String, 0}, sl);
        emitVoid(sir::Op::Syscall,
                 {sir::Operand::str("$coverage.set_option"), handle.op,
                  constant(sir::u2(32), UINT32_MAX).op, sir::Operand::str("name"), text.op},
                 sl);
        return none;
    }
    if (typeQuery || name == "get_inst_coverage") {
        using enum CoverageOperation::Kind;
        const auto item = constant(sir::u2(32), coverageItemOrdinal(group, selected, sl));
        const auto dispatch = [&](CoverageOperation::Kind kind) {
            return dispatchCoverage({.kind = kind, .group = &group, .item = selected}, instance, {},
                                    sl);
        };
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (args[i] == formals[i]->getDefaultValue()) continue;
            if (i >= 2) unsupported(sl, "extra coverage count argument");
            auto count = dispatched ? dispatch(i == 0 ? Covered : Defined)
                                    : emit(sir::Op::Syscall, sir::s2(32),
                                           {sir::Operand::str(typeQuery ? "$coverage.type_count"
                                                                        : "$coverage.count"),
                                            handle.op, item.op, constant(sir::u2(1), i).op},
                                           sl);
            lowerStore(*args[i], coerce(count, typeOf(*args[i]->type, sl), sl), false, sl);
        }
        if (dispatched) return dispatch(Percent);
        return emit(sir::Op::Syscall, sir::Type{sir::TypeKind::Real},
                    {sir::Operand::str(typeQuery ? "$coverage.type_percent" : "$coverage.percent"),
                     handle.op, item.op},
                    sl);
    }
    if (name != "sample" || selected) unsupported(sl, "this coverage method");
    std::vector<Val> actuals;
    for (const auto* arg : args)
        actuals.push_back(lowerExpr(*arg));
    if (formals.size() != actuals.size()) unsupported(sl, "unbound coverage sample arguments");
    if (dispatched) {
        std::vector<sir::Operand> values;
        values.reserve(actuals.size());
        for (std::size_t i = 0; i < actuals.size(); ++i)
            values.push_back(coerce(actuals[i], typeOf(formals[i]->getType(), sl), sl).op);
        return dispatchCoverage(
            {.kind = CoverageOperation::Kind::Sample, .group = &group, .method = &method}, instance,
            std::move(values), sl);
    }
    struct Restore {
        decltype(iterators_)& bindings;
        decltype(iterators_) saved;
        ~Restore() { bindings = std::move(saved); }
    } restore{iterators_, iterators_};
    bindSampleFormals(group, method, actuals, sl);
    lowerCoverageSample(group, layout, handle, sl);
    return none;
}

void Lowerer::bindSampleFormals(const ast::CovergroupType& group,
                                const ast::SubroutineSymbol& method, std::span<const Val> actuals,
                                slang::SourceLocation sl) {
    // slang gives the method a copy of each lexical sample formal.
    // Coverpoint expressions and iff guards refer to the original symbol.
    const auto formals = method.getArguments();
    for (std::size_t i = 0; i < actuals.size(); ++i) {
        const auto* formal = group.find(formals[i]->name);
        if (!formal || formal->kind != ast::SymbolKind::FormalArgument ||
            !formal->as<ast::FormalArgumentSymbol>().flags.has(
                ast::VariableFlags::CoverageSampleFormal) ||
            formals[i]->direction != ast::ArgumentDirection::In)
            unsupported(sl, "this covergroup sample formal");
        iterators_.insert_or_assign(formal, actuals[i]);
    }
}

void Lowerer::lowerCoverageOptionInits(const ast::CovergroupType& group,
                                       const CoverageLayout& layout, const Val& handle,
                                       slang::SourceLocation sl) {
    // An option that is not constant reads the scope, the receiver and the
    // formals when new runs (19.7); formals as the sampling reads them.
    struct Restore {
        decltype(iterators_)& bindings;
        decltype(iterators_) saved;
        ~Restore() { bindings = std::move(saved); }
    } restore{iterators_, iterators_};
    const auto formals = group.getArguments();
    for (std::size_t i = 0; i < formals.size(); ++i) {
        const auto type = typeOf(formals[i]->getType(), sl);
        if (!sir::coverageNumber(type)) continue;
        iterators_.insert_or_assign(formals[i],
                                    emit(sir::Op::Syscall, type,
                                         {sir::Operand::str("$coverage.argument"), handle.op,
                                          constant(sir::u2(32), static_cast<std::uint32_t>(i)).op},
                                         sl));
    }
    std::map<const ast::Expression*, Val> lowered;
    for (const auto& option : layout.options) {
        const bool text = option.name == "name" || option.name == "comment";
        const auto type = text ? sir::Type{sir::TypeKind::String, 0} : sir::s2(32);
        Val value;
        if (option.expression) {
            auto found = lowered.find(option.expression);
            if (found == lowered.end()) {
                bool unbound = false;
                auto finder = ast::makeVisitor([&](auto& v, const ast::NamedValueExpression& n) {
                    if (n.symbol.kind == ast::SymbolKind::FormalArgument &&
                        !iterators_.contains(&n.symbol))
                        unbound = true;
                    v.visitDefault(n);
                });
                option.expression->visit(finder);
                if (unbound)
                    unsupported(option.expression->sourceRange.start(),
                                "a covergroup option that reads a string argument "
                                "without a constant actual");
                const auto pos = option.expression->sourceRange.start();
                found = lowered
                            .emplace(option.expression,
                                     coerce(lowerExpr(*option.expression), type, pos))
                            .first;
            }
            value = found->second;
        } else if (text) {
            value = stringConstant(option.value.str());
        } else {
            const auto n = option.value.integer().as<std::int64_t>().value_or(0);
            value = constant(type, static_cast<std::uint32_t>(n));
        }
        emitVoid(sir::Op::Syscall,
                 {sir::Operand::str("$coverage.set_option"), handle.op,
                  constant(sir::u2(32), option.item).op,
                  sir::Operand::str(std::string(option.name)), value.op},
                 sl);
    }
}

void Lowerer::lowerCoverageSample(const ast::CovergroupType& group,
                                  const CoverageLayout& constructed, const Val& handle,
                                  slang::SourceLocation sl) {
    if (constructed.items.empty()) return;  // nothing to count
    // The kernel matches the bins of an instance with arguments (19.3).
    const auto& layout = constructed.perInstance ? coverageShape(group) : constructed;
    struct Restore {
        decltype(iterators_)& bindings;
        decltype(iterators_) saved;
        ~Restore() { bindings = std::move(saved); }
    } restore{iterators_, iterators_};
    const auto formals = group.getArguments();
    for (std::size_t i = 0; i < formals.size(); ++i) {
        const auto type = typeOf(formals[i]->getType(), sl);
        if (!sir::coverageNumber(type)) continue;
        iterators_.insert_or_assign(formals[i],
                                    emit(sir::Op::Syscall, type,
                                         {sir::Operand::str("$coverage.argument"), handle.op,
                                          constant(sir::u2(32), static_cast<std::uint32_t>(i)).op},
                                         sl));
    }
    std::optional<Val> lexicalOwner;
    struct RestoreReceiver {
        const Val*& binding;
        const Val* previous;
        ~RestoreReceiver() { binding = previous; }
    } receiver{b_.defaultReceiver, b_.defaultReceiver};
    if (const auto* owner = group.getParentScope()->asSymbol().as_if<ast::ClassType>()) {
        lexicalOwner = emit(sir::Op::Syscall, sir::classType(classOf(*owner)),
                            {sir::Operand::str("$coverage.owner"), handle.op}, sl);
        b_.defaultReceiver = &*lexicalOwner;
    }
    const auto collect = newBlock();
    const auto done = newBlock();
    const auto active =
        emit(sir::Op::Syscall, sir::u2(1), {sir::Operand::str("$coverage.active"), handle.op}, sl);
    terminate(sir::Op::BrIf, {active.op, sir::Operand::block(collect), sir::Operand::block(done)},
              sl);
    setBlock(collect);
    std::vector<sir::Operand> ops{sir::Operand::str("$coverage.sample"), handle.op};
    for (const auto& item : layout.items) {
        const auto n = static_cast<std::uint32_t>(item.bins.size());
        ops.push_back(constant(sir::u2(32), n).op);
        const auto guard = item.guard ? coerce(lowerCondition(*item.guard), sir::u2(1), sl)
                                      : constant(sir::u2(1), 1);
        ops.push_back(guard.op);
        if (!item.expression) {
            // The guards of a cross's bins of its own.
            if (!item.guards.empty()) {
                ops.push_back(sir::Operand::str("guards"));
                ops.push_back(constant(sir::u2(32), item.guards.size()).op);
                for (const auto* binGuard : item.guards)
                    ops.push_back(coerce(lowerCondition(*binGuard), sir::u2(1), sl).op);
            }
            continue;
        }
        const auto valueType =
            item.matchesBySets() ? coverageSetsType(item) : coverageType(item, sl);
        const bool kernelBins = item.matchesValues() || layout.perInstance;
        const auto guards = static_cast<std::uint32_t>(item.guards.size());
        // The match bits, then the value and the guards of the bins the
        // kernel matches.
        const auto count =
            n + static_cast<std::uint32_t>(item.illegal.size()) + (kernelBins ? 1 + guards : 0);
        std::vector<sir::Operand> matches, results;
        sir::BlockId join = sir::kNone;
        if (item.guard) {
            const auto eval = newBlock();
            join = newBlock();
            std::vector<sir::Operand> branch{guard.op, sir::Operand::block(eval),
                                             sir::Operand::block(join, count)};
            const auto miss = constant(sir::u2(1), 0).op;
            for (std::uint32_t i = 0; i < count; ++i) {
                const bool isValue = kernelBins && i == n + item.illegal.size();
                branch.push_back(isValue ? constant(valueType, 0).op : miss);
                results.push_back(blockParam(join, isValue ? valueType : sir::u2(1)).op);
            }
            terminate(sir::Op::BrIf, std::move(branch), sl);
            setBlock(eval);
            matches.push_back(sir::Operand::block(join, count));
        }
        const auto value = coverageValue(item, sl);
        std::optional<Val> known;
        const auto matchOf = [&](std::span<const CoverageRange> ranges) {
            auto hit = constant(sir::u2(1), 0);
            for (const auto& range : ranges) {
                const auto& [lo, hi, wildcard, exact] = range;
                if (exact) {
                    const auto pattern =
                        constantFrom(slang::ConstantValue(lo), sir::u4(value.type.width), sl);
                    hit = bitOp(sir::Op::Or, hit, compareValues(sir::Op::Ceq, value, pattern, sl),
                                sl);
                    continue;
                }
                if (wildcard) {
                    if (!known)
                        known = compareValues(sir::Op::Ceq, value,
                                              coerce(value, sir::u2(value.type.width), sl), sl);
                    const auto pattern =
                        constantFrom(slang::ConstantValue(lo), sir::u4(value.type.width), sl);
                    const auto matchesPattern = compareValues(sir::Op::Weq, value, pattern, sl);
                    const auto match = bitOp(sir::Op::And, *known, matchesPattern, sl);
                    hit = bitOp(sir::Op::Or, hit, match, sl);
                    continue;
                }
                const auto lower = constantFrom(slang::ConstantValue(lo), value.type, sl);
                const auto match =
                    exactlyEqual(lo, hi)
                        ? compareValues(sir::Op::Ceq, value, lower, sl)
                        : bitOp(sir::Op::And, compareValues(sir::Op::Ge, value, lower, sl),
                                compareValues(
                                    sir::Op::Le, value,
                                    constantFrom(slang::ConstantValue(hi), value.type, sl), sl),
                                sl);
                hit = bitOp(sir::Op::Or, hit, match, sl);
            }
            return coerce(hit, sir::u2(1), sl);
        };
        const auto appendMatch = [&](const std::vector<CoverageRange>& ranges,
                                     const ast::Expression* binGuard) {
            auto hit = matchOf(ranges);
            // A bin's iff guard keeps its count when false (19.5).
            if (binGuard)
                hit =
                    bitOp(sir::Op::And, hit, coerce(lowerCondition(*binGuard), sir::u2(1), sl), sl);
            matches.push_back(hit.op);
        };
        for (const auto& bin : item.bins)
            appendMatch(bin.ranges, bin.guard);
        for (const auto& bin : item.illegal)
            appendMatch(bin.ranges, bin.guard);
        if (kernelBins) {
            matches.push_back(item.matchesBySets() ? coverageSetsOf(item, value, matchOf, sl).op
                                                   : value.op);
            for (const auto* binGuard : item.guards)
                matches.push_back(coerce(lowerCondition(*binGuard), sir::u2(1), sl).op);
        }
        if (join != sir::kNone) {
            terminate(sir::Op::Br, std::move(matches), sl);
            setBlock(join);
        } else
            results = std::move(matches);
        ops.insert(ops.end(), results.begin(), results.begin() + n);
        for (std::size_t i = 0; i < item.illegal.size(); ++i) {
            ops.push_back(sir::Operand::str("illegal"));
            ops.push_back(sir::Operand::str(item.illegal[i].name));
            ops.push_back(results[n + i]);
        }
        if (kernelBins) {
            const auto at = n + item.illegal.size();
            ops.push_back(sir::Operand::str("value"));
            ops.push_back(results[at]);
            ops.push_back(constant(sir::u2(32), guards).op);
            ops.insert(ops.end(), results.begin() + at + 1, results.begin() + at + 1 + guards);
        }
    }
    emitVoid(sir::Op::Syscall, std::move(ops), sl);
    jump(done, sl);
    setBlock(done);
}

sir::ProcessId Lowerer::coverageStrobe(const ast::CovergroupType& group,
                                       const CoverageLayout& layout, slang::SourceLocation sl) {
    sir::Process taker;
    taker.name = proc().name + ".strobe";
    taker.kind = sir::ProcessKind::Postponed;
    taker.instance = proc().instance;
    taker.loc = loc(group.location);
    taker.blocks.resize(1);
    const auto id = static_cast<sir::ProcessId>(design().processes.size());
    design().processes.push_back(std::move(taker));
    Body next;
    next.proc = id;
    next.scale = b_.scale;
    next.scope = b_.scope;
    Body saved = std::exchange(b_, std::move(next));
    initLexical(false);
    // One sample for each instance that an event has asked for in the slot.
    const auto loop = newBlock(), one = newBlock(), done = newBlock();
    jump(loop, sl);
    setBlock(loop);
    const auto handle =
        emit(sir::Op::Syscall, sir::u2(64), {sir::Operand::str("$coverage.strobed")}, sl);
    const auto some = emit(sir::Op::Ne, sir::u2(1), {handle.op, constant(sir::u2(64), 0).op}, sl);
    terminate(sir::Op::BrIf, {some.op, sir::Operand::block(one), sir::Operand::block(done)}, sl);
    setBlock(one);
    lowerCoverageSample(group, layout, handle, sl);
    jump(loop, sl);
    setBlock(done);
    terminate(sir::Op::Ret, {}, sl);
    finishLexical();
    b_ = std::move(saved);
    return id;
}

sir::ProcessId Lowerer::coverageSampler(const ast::CovergroupType& group,
                                        const CoverageLayout& layout,
                                        const ast::TimingControl& event, slang::SourceLocation sl) {
    const auto* blocks = event.as_if<ast::BlockEventListControl>();
    const auto items = blocks ? std::vector<const ast::SignalEventControl*>{} : eventTerms(event);
    if (items.empty() && !blocks) unsupported(sl, "this covergroup sampling event");
    // A process of its own, not a child of the constructing one: wait fork
    // and disable fork do not reach it (9.6), and it lives with the instance.
    const std::string owner = b_.isSub ? design().subroutine(b_.sub).name : proc().name;
    sir::Process sampler;
    sampler.name = owner + ".covergroup" + std::to_string(b_.forks++);
    sampler.kind = sir::ProcessKind::General;
    sampler.instance = b_.isSub ? design().subroutine(b_.sub).instance : proc().instance;
    sampler.parent = bodyOwner();
    sampler.loc = loc(group.location);
    sampler.blocks.resize(1);
    const auto id = static_cast<sir::ProcessId>(design().processes.size());
    design().processes.push_back(std::move(sampler));
    Body next;
    next.proc = id;
    Body saved = std::move(b_);
    b_ = std::move(next);
    initLexical(false);
    b_.scale = saved.scale;
    b_.scope = saved.scope;
    // The event reads the scope of the declaration, and an embedded
    // covergroup's object (19.4).
    if (const auto* cls = group.getParentScope()->asSymbol().as_if<ast::ClassType>()) {
        b_.coverageReceiver = true;
        b_.receiverType = sir::classType(classOf(*cls));
    }
    // The wait reads its events again after a resumption, which the
    // never-true guards rule out; the construction runs the process up to
    // its first wait.
    const auto loop = newBlock();
    jump(loop, sl);
    setBlock(loop);
    // Each item of the event samples in its iff guard, which the kernel
    // evaluates the instant the item occurs, as if the process that made
    // it called sample() (19.3), and which is never true: the process
    // waits from the construction on and never resumes.
    std::vector<SamplingTerm> terms;
    if (blocks) terms = blockEventTerms(group, *blocks);
    for (const auto* item : items) {
        const auto& se = *item;
        const auto at = se.expr.sourceRange.start();
        sir::Operand o;
        if (const auto cb = clockingEvent(se.expr)) {
            if (se.edge != ast::EdgeKind::None)
                unsupported(at, "edge qualifier on a clocking block event");
            o = sir::Operand::slot(*cb);
        } else if (se.expr.type->isEvent()) {
            o = eventOperand(se.expr, at);
        } else {
            o = signalOperand(se.expr, at);
        }
        switch (se.edge) {
            case ast::EdgeKind::PosEdge: o.edge = sir::Edge::Pos; break;
            case ast::EdgeKind::NegEdge: o.edge = sir::Edge::Neg; break;
            case ast::EdgeKind::BothEdges: o.edge = sir::Edge::Both; break;
            case ast::EdgeKind::None: o.edge = sir::Edge::Any; break;
        }
        terms.push_back({o, se.iffCondition, at});
    }
    // The strobe option moves the samples of a clocking event, and no others,
    // to the end of the time slot (19.3, 19.7.1).
    const auto strobed =
        layout.strobe && !blocks ? std::optional{coverageStrobe(group, layout, sl)} : std::nullopt;
    const auto sample = [&](slang::SourceLocation at) {
        const auto self =
            emit(sir::Op::Syscall, sir::u2(64), {sir::Operand::str("$coverage.self")}, at);
        if (strobed)
            emitVoid(
                sir::Op::Syscall,
                {sir::Operand::str("$coverage.strobe"), self.op, sir::Operand::process(*strobed)},
                at);
        else
            lowerCoverageSample(group, layout, self, at);
    };
    std::vector<sir::Operand> ops;
    for (const auto& [o, iff, at] : terms) {
        ops.push_back(o);
        ops.push_back(sir::Operand::subroutine(
            waiterWith(sir::SubroutineKind::Guard, sir::u4(1), "covergroup", at, false, [&] {
                if (iff) {
                    const auto take = newBlock(), done = newBlock();
                    const auto on = lowerCondition(*iff);
                    terminate(sir::Op::BrIf,
                              {on.op, sir::Operand::block(take), sir::Operand::block(done)}, at);
                    setBlock(take);
                    sample(at);
                    jump(done, at);
                    setBlock(done);
                } else {
                    sample(at);
                }
                return constant(sir::u4(1), 0);
            })));
    }
    ops.push_back(sir::Operand::block(loop));
    terminate(sir::Op::WaitEvent, std::move(ops), sl);
    finishLexical();
    b_ = std::move(saved);
    return id;
}
}  // namespace kirimasim::front
