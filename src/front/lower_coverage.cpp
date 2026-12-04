// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/symbols/SubroutineSymbols.h"

#include <algorithm>
#include <unordered_set>

namespace kirimasim::front {
namespace {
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
            point.bins.push_back({{{value, value}}});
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
        point.bins.push_back({{{low, i + 1 == count ? high : next - unit}}});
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

SVInt Lowerer::coverageInteger(const ast::CovergroupType& group, const ast::Expression& e) {
    ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
    const auto value = e.eval(context);
    if (!value.isInteger())
        unsupported(e.sourceRange.start(), "nonconstant integral covergroup value");
    return value.integer();
}

Lowerer::CoverageLoss Lowerer::coverageEntry(const ast::CovergroupType& group,
                                             const ast::Expression& entry, std::uint32_t width,
                                             bool isSigned, bool fourState,
                                             std::vector<CoverageRange>& out) {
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
        auto v = resolveCoverageValue(written(entry), width, isSigned, fourState);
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
    auto held = resolveCoverageRange(boundOf(range->left(), false), boundOf(range->right(), true),
                                     width, isSigned, narrowed);
    if (held) out.push_back(std::move(*held));
    return narrowed ? CoverageLoss::Range : CoverageLoss::None;
}

const Lowerer::CoverageLayout& Lowerer::coverageLayout(const ast::CovergroupType& group) {
    if (auto it = coverageLayouts_.find(&group); it != coverageLayouts_.end()) return it->second;
    if (!group.getArguments().empty() || group.getBaseGroup())
        unsupported(group.location, "covergroup constructor arguments or inheritance");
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
    layout.ordinal = static_cast<std::uint32_t>(coverageLayouts_.size());
    std::uint32_t groupMax = 64;
    const auto options = [&](CoveragePoint* point, auto list, std::uint32_t& autoMax) {
        for (const auto& opt : list) {
            const auto& e = opt.getExpression();
            const auto n = number(e.template as<ast::AssignmentExpression>().right());
            if (!opt.isTypeOption() && !point && opt.getName() == "per_instance" && n <= 1)
                continue;
            if (opt.isTypeOption() && !point && opt.getName() == "strobe" && n == 0) continue;
            if (opt.isTypeOption() && !point && opt.getName() == "merge_instances" && n <= 1) {
                layout.mergeInstances = n != 0;
                continue;
            }
            if (!opt.isTypeOption() && !point && opt.getName() == "get_inst_coverage" && n <= 1) {
                layout.individualQueries = n != 0;
                continue;
            }
            if (opt.isTypeOption() && point && opt.getName() == "weight" && layout.mergeInstances &&
                n <= UINT32_MAX) {
                point->typeWeight = static_cast<std::uint32_t>(n);
                continue;
            }
            if (!opt.isTypeOption() && !point && opt.getName() == "weight" && n <= UINT32_MAX) {
                layout.weight = static_cast<std::uint32_t>(n);
                continue;
            }
            if (!opt.isTypeOption() && opt.getName() == "auto_bin_max" && n <= UINT32_MAX) {
                autoMax = static_cast<std::uint32_t>(n);
                continue;
            }
            if (opt.isTypeOption() || !point || n > UINT32_MAX)
                unsupported(e.sourceRange.start(), "this coverage option");
            if (opt.getName() == "weight")
                point->weight = static_cast<std::uint32_t>(n);
            else if (opt.getName() == "at_least" && n != 0)
                point->threshold = static_cast<std::uint32_t>(n);
            else
                unsupported(e.sourceRange.start(), "this coverpoint or cross option");
        }
    };
    options(nullptr, group.getBody().options, groupMax);
    for (const auto& symbol : group.getBody().members()) {
        CoveragePoint item;
        auto pointMax = groupMax;
        item.symbol = &symbol;
        if (symbol.kind == ast::SymbolKind::Coverpoint) {
            const auto& cp = symbol.as<ast::CoverpointSymbol>();
            item.expression = &cp.getCoverageExpr();
            item.guard = cp.getIffExpr();
            if (!cp.getType().isIntegral()) unsupported(cp.location, "nonintegral coverpoint");
            options(&item, cp.options, pointMax);
            const auto& pointType = cp.getType();
            const auto width = pointType.getBitWidth();
            const bool pointSigned = pointType.isSigned();
            item.width = width;
            item.isSigned = pointSigned;
            item.fourState = pointType.isFourState();
            bool declaredBins = false;
            std::vector<CoverageRange> excluded;
            // Every value a bin of the point names, for its default bins.
            std::vector<CoverageRange> declared;
            std::vector<const ast::CoverageBinSymbol*> defaults;
            const bool fourState = pointType.isFourState();
            const auto valueOf = [&](const SVInt& b, slang::SourceLocation at,
                                     std::vector<CoverageRange>& out) {
                if (auto v = resolveCoverageValue(b, width, pointSigned, fourState)) {
                    // A value with x or z matches by case equality (19.5.4).
                    const bool exact = v->hasUnknown();
                    out.push_back({*v, *v, false, exact});
                } else {
                    warning(at, "a coverage bin value that the coverpoint type does not hold "
                                "takes no part (19.5.7)");
                }
            };
            // One entry of a value list or a transition item: a value, a
            // range, or for a wildcard bin the patterns of a value (19.5.4).
            const auto entryRanges = [&](const ast::CoverageBinSymbol& bin,
                                         const ast::Expression& entry,
                                         std::vector<CoverageRange>& out) {
                const auto* range = entry.as_if<ast::ValueRangeExpression>();
                if (range && range->rangeKind != ast::ValueRangeKind::Simple)
                    unsupported(bin.location, "coverage tolerance range");
                if (bin.isWildcard && !range) {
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
                switch (coverageEntry(group, entry, width, pointSigned, fourState, out)) {
                    case CoverageLoss::None: break;
                    case CoverageLoss::Value:
                        warning(entry.sourceRange.start(),
                                "a coverage bin value that the coverpoint type does not hold "
                                "takes no part (19.5.7)");
                        break;
                    case CoverageLoss::Range:
                        warning(entry.sourceRange.start(),
                                "only the values of a coverage bin range that the coverpoint "
                                "type holds take part (19.5.7)");
                        break;
                }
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
            const auto guardIndex = [&](const ast::Expression* iff) {
                if (!iff) return UINT32_MAX;
                item.guards.push_back(iff);
                return static_cast<std::uint32_t>(item.guards.size() - 1);
            };
            const auto sameRanges = [](const std::vector<CoverageRange>& x,
                                       const std::vector<CoverageRange>& y) {
                return std::ranges::equal(x, y, [](const auto& a, const auto& b) {
                    return a.wildcard == b.wildcard && a.exact == b.exact &&
                           exactlyEqual(a.low, b.low) && exactlyEqual(a.high, b.high);
                });
            };
            const auto setIndex = [&](std::vector<CoverageRange> ranges) {
                for (std::size_t s = 0; s < item.sets.size(); ++s)
                    if (sameRanges(item.sets[s], ranges)) return static_cast<std::uint32_t>(s);
                item.sets.push_back(std::move(ranges));
                return static_cast<std::uint32_t>(item.sets.size() - 1);
            };
            // A transition bin (19.5.2): alternatives of steps, each a value
            // set taken with a repetition.
            const auto transitionBin = [&](const ast::CoverageBinSymbol& bin) {
                using List = ast::CoverageBinSymbol::TransRangeList;
                if (width > 64)
                    unsupported(bin.location,
                                "a default or transition bin of a coverpoint wider than 64 bits");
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
                        // Arrays and excluded sequences are bounded (19.5.2,
                        // 19.5.5, 19.5.6).
                        if (step.kind != 0 && (!regular || bin.isArray))
                            declarationError(bin.location,
                                             regular ? "a bin array of transitions of "
                                                       "unbounded length"
                                                     : "an ignored or illegal transition of "
                                                       "unbounded length");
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
                const auto from = item.transitions.size();
                // A cross reads the values of the last items (19.6.1).
                const auto lastValues = [&] {
                    for (auto t = from; t < item.transitions.size(); ++t)
                        for (const auto& steps : item.transitions[t].alternatives) {
                            const auto& set = item.sets[steps.back().set];
                            auto& last = item.transitions[t].last;
                            last.insert(last.end(), set.begin(), set.end());
                        }
                };
                if (!regular || !bin.isArray) {
                    for (auto& alternative : alternatives) {
                        auto& steps = proto.alternatives.emplace_back();
                        for (auto& s : alternative)
                            steps.push_back({setIndex(std::move(s.ranges)), s.kind, s.min, s.max});
                    }
                    item.transitions.push_back(std::move(proto));
                    lastValues();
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
                        for (const auto s : sequence)
                            steps.push_back({s, 0, 1, 1});
                    }
                }
                lastValues();
            };
            // A default bin (19.5.1) takes the known values outside the
            // values that the point's other bins declare.
            const auto defaultBin = [&](const ast::CoverageBinSymbol& bin) {
                const auto guard = guardIndex(bin.getIffExpr());
                if (bin.isDefaultSequence) {
                    item.defaults.push_back({"default sequence", {}, guard, {}});
                    return;
                }
                if (width > 64)
                    unsupported(bin.location,
                                "a default or transition bin of a coverpoint wider than 64 bits");
                auto others = mergeCoverageRanges(declared);
                if (bin.binsKind == ast::CoverageBinSymbol::IllegalBins) {
                    item.defaults.push_back(
                        {"illegal default", std::string(bin.name), guard, {std::move(others)}});
                    return;
                }
                if (!bin.isArray) {
                    item.defaults.push_back({"default bin", {}, guard, {std::move(others)}});
                    return;
                }
                const auto values = coverageComplement(others, width, pointSigned, 65536);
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
                    continue;
                }
                declaredBins = declaredBins || regular;
                const bool array = regular && bin.isArray;
                const auto* size = bin.getNumberOfBinsExpr();
                std::vector<CoverageRange> ranges;
                if (const auto* set = bin.getSetCoverageExpr()) {
                    // A set expression is evaluated at construction (19.5.1.2);
                    // without constructor arguments that is at elaboration.
                    ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
                    const auto value = set->eval(context);
                    const auto element = [&](const slang::ConstantValue& e) {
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
                            valueOf(e.integer(), set->sourceRange.start(), ranges);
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
                } else {
                    for (const auto* entry : bin.getValues())
                        entryRanges(bin, *entry, ranges);
                }
                std::vector<SVInt> members;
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
                    context.pushEmptyFrame();
                    auto* local =
                        iterator ? context.createLocal(&iterator->as<ast::ValueSymbol>()) : nullptr;
                    for (const auto& value : candidates) {
                        if (local) *local = slang::ConstantValue(value);
                        const auto keep = with->eval(context);
                        if (!keep)
                            unsupported(with->sourceRange.start(),
                                        "a with clause that is not a constant function of item");
                        if (keep.isTrue()) members.push_back(value);
                    }
                    ranges.clear();
                    for (const auto& value : members)
                        ranges.push_back({value, value, false, value.hasUnknown()});
                } else if (array) {
                    membersOf(bin, ranges, members);
                }
                if (bin.getWithExpr()) {
                    for (const auto& value : members)
                        if (!value.hasUnknown()) declared.push_back({value, value});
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
                    if (!ranges.empty()) item.bins.push_back({std::move(ranges), iff, &bin});
                    continue;
                }
                if (!size) {
                    // An open array has one bin per distinct value.
                    // kirimasim: unordered-ok Used only to test membership.
                    std::unordered_set<SVInt> seen;
                    for (const auto& v : members)
                        if (seen.insert(v).second)
                            item.bins.push_back({{{v, v, false, v.hasUnknown()}}, iff, &bin});
                    continue;
                }
                // A fixed bin array partitions the list with its repeats.
                // Trailing empty bins do not contribute (19.5.1, 19.11.1).
                const auto requested = number(*size);
                if (requested == 0) unsupported(bin.location, "zero-sized coverage bin array");
                const auto count = std::min<std::uint64_t>(requested, members.size());
                if (count == 0) continue;
                const auto per = members.size() / count;
                for (std::size_t i = 0; i < count; ++i) {
                    auto& values = item.bins.emplace_back();
                    values.guard = iff;
                    values.symbol = &bin;
                    const auto end = i + 1 == count ? members.size() : (i + 1) * per;
                    for (auto j = i * per; j < end; ++j)
                        values.ranges.push_back(
                            {members[j], members[j], false, members[j].hasUnknown()});
                }
            }
            if (!declaredBins) automaticCoverageBins(item, cp, pointMax);
            excludeCoverageValues(item.bins, excluded);
            for (const auto* bin : defaults)
                defaultBin(*bin);
            if (item.matchesValues() && width > 64)
                unsupported(cp.location,
                            "a default or transition bin of a coverpoint wider than 64 bits");
        } else if (symbol.kind == ast::SymbolKind::CoverCross) {
            const auto& cross = symbol.as<ast::CoverCrossSymbol>();
            options(&item, cross.options, pointMax);
            item.guard = cross.getIffExpr();
            coverageCross(group, layout, item, cross);
        } else
            continue;
        layout.items.push_back(std::move(item));
    }
    if (layout.items.empty()) unsupported(group.location, "empty covergroup");
    return coverageLayouts_.emplace(&group, std::move(layout)).first->second;
}

Val Lowerer::lowerCoverageNew(const ast::NewCovergroupExpression& e) {
    const auto& group = e.type->getCanonicalType().as<ast::CovergroupType>();
    const auto& layout = coverageLayout(group);
    std::vector<sir::Operand> args{sir::Operand::str("$coverage.new")};
    if (group.getParentScope()->asSymbol().kind == ast::SymbolKind::ClassType)
        args.push_back(classReceiver(e.sourceRange.start()).op);
    args.push_back(sir::Operand::str(group.getHierarchicalPath()));
    args.push_back(constant(sir::u2(32), layout.ordinal).op);
    args.push_back(constant(sir::u2(32), layout.weight).op);
    if (layout.mergeInstances)
        args.push_back(constant(sir::u2(32), layout.individualQueries ? 3 : 1).op);
    const auto sl = e.sourceRange.start();
    const auto u32 = [&](std::uint32_t n) { return constant(sir::u2(32), n).op; };
    for (const auto& item : layout.items) {
        args.push_back(sir::Operand::str(std::string(item.symbol->name)));
        const auto source = loc(item.symbol->location);
        for (auto n :
             {source.file, source.line, source.column, static_cast<std::uint32_t>(item.bins.size()),
              item.threshold, item.weight, item.left, item.right})
            args.push_back(u32(n));
        if (layout.mergeInstances) args.push_back(u32(item.typeWeight));
        if (item.left != UINT32_MAX) {
            // The points of a cross of more than two, and its bins of its
            // own as boxes of the points' bin ordinals.
            if (!item.points.empty()) {
                args.push_back(sir::Operand::str("cross points"));
                args.push_back(u32(static_cast<std::uint32_t>(item.points.size())));
                for (const auto p : item.points)
                    args.push_back(u32(p));
            }
            for (const auto& bin : item.crossBins) {
                const std::string_view marker = bin.marker;
                args.push_back(sir::Operand::str(std::string(marker)));
                if (marker == "illegal cross") args.push_back(sir::Operand::str(bin.name));
                if (marker != "ignored cross") args.push_back(u32(bin.guard));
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
            continue;
        }
        if (!item.matchesValues() && item.sets.empty()) continue;
        // The bins the kernel matches (SIR_SPEC, "Functional covergroup
        // records in format 1").
        const auto type = typeOf(*item.expression->type, sl);
        for (const auto& set : item.sets) {
            args.push_back(sir::Operand::str("transition set"));
            appendCoverageRanges(args, set, type, sl);
        }
        for (const auto& transition : item.transitions) {
            const std::string_view marker = transition.marker;
            args.push_back(sir::Operand::str(std::string(marker)));
            if (marker == "illegal transition") args.push_back(sir::Operand::str(transition.name));
            if (marker != "ignored transition") args.push_back(u32(transition.guard));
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
            if (marker == "illegal default") args.push_back(sir::Operand::str(d.name));
            args.push_back(u32(d.guard));
            if (marker == "default bins")
                args.push_back(u32(static_cast<std::uint32_t>(d.sets.size())));
            for (const auto& set : d.sets)
                appendCoverageRanges(args, set, type, sl);
        }
    }
    const auto handle = emit(sir::Op::Syscall, sir::u2(64), std::move(args), sl);
    const auto* timing = group.getCoverageEvent();
    if (!timing) return handle;
    const auto* event = timing->as_if<ast::SignalEventControl>();
    if (!event || event->iffCondition ||
        (event->edge != ast::EdgeKind::PosEdge && event->edge != ast::EdgeKind::NegEdge))
        unsupported(group.location,
                    "covergroup event without a single unguarded posedge or negedge");
    const auto binding = [&](const ast::Expression& ex, bool bit, bool allowConstant) {
        const auto pos = ex.sourceRange.start();
        const auto type = typeOf(*ex.type, pos);
        if (!sir::isIntegral(type) || type.width > 64 || (bit && type.width != 1))
            unsupported(pos, "this clocked covergroup input width or type");
        if (allowConstant) {
            ast::EvalContext eval(group, ast::EvalFlags::SpecparamsAllowed);
            const auto value = ex.eval(eval);
            if (value.isInteger()) return constantFrom(value, type, pos).op;
        }
        const ast::Symbol* symbol = namedSymbol(ex);
        if (const auto* member = ex.as_if<ast::MemberAccessExpression>()) {
            const auto* object = namedSymbol(member->value());
            if (object && object->name == "this") symbol = &member->member;
        }
        if (symbol && symbol->kind == ast::SymbolKind::ClassProperty) {
            const auto found = classFields_.find(&symbol->as<ast::ClassPropertySymbol>());
            if (found != classFields_.end()) return sir::Operand::classField(found->second);
        }
        if (symbol && symbol->isValue() && symbol->getParentScope() &&
            symbol->getParentScope()->asSymbol().kind == ast::SymbolKind::InstanceBody) {
            const auto slot = slotOf(symbol->as<ast::ValueSymbol>(), pos);
            if (design_.slot(slot).dims.empty()) return sir::Operand::slot(slot);
        }
        unsupported(pos,
                    "clocked covergroup input without a direct static signal or receiver property");
    };
    std::vector<sir::Operand> watch{
        sir::Operand::str("$coverage.watch"), handle.op,
        sir::Operand::str(event->edge == ast::EdgeKind::PosEdge ? "posedge" : "negedge"),
        binding(event->expr, true, false)};
    for (const auto& item : layout.items) {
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
            appendCoverageRanges(watch, ranges, typeOf(*item.expression->type, sl), sl);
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
    emitVoid(sir::Op::Syscall, std::move(watch), sl);
    return handle;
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
    const auto& layout = coverageLayout(group);
    const auto sl = call.sourceRange.start();
    const auto name = call.getSubroutineName();
    const auto* recv = call.thisClass();
    if (selected && recv) recv = &recv->as<ast::MemberAccessExpression>().value();
    const bool typeQuery = name == "get_coverage";
    if (!recv && !typeQuery) unsupported(sl, "instance coverage method without a receiver");
    // A static method may be qualified by a null handle. Evaluate an explicit
    // receiver once, but select the type by declaration, even before construction.
    const auto instance = recv ? lowerExpr(*recv) : Val{};
    const auto handle = typeQuery ? constant(sir::u2(32), layout.ordinal) : instance;
    const auto args = call.arguments();
    const auto formals = method.getArguments();
    Val none{{}, sir::voidType()};
    if (name == "start" || name == "stop") {
        if (selected) unsupported(sl, "point-specific coverage start or stop");
        emitVoid(sir::Op::Syscall,
                 {sir::Operand::str("$coverage.enable"), handle.op,
                  constant(sir::u2(1), name == "start").op},
                 sl);
        return none;
    }
    if (typeQuery || name == "get_inst_coverage") {
        std::uint32_t ordinal = UINT32_MAX;
        if (selected) {
            const auto iter = std::find_if(layout.items.begin(), layout.items.end(),
                                           [&](const auto& p) { return p.symbol == selected; });
            if (iter == layout.items.end()) unsupported(sl, "unbound coverage point");
            ordinal = static_cast<std::uint32_t>(iter - layout.items.begin());
        }
        const auto item = constant(sir::u2(32), ordinal);
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (args[i] == formals[i]->getDefaultValue()) continue;
            if (i >= 2) unsupported(sl, "extra coverage count argument");
            auto count =
                emit(sir::Op::Syscall, sir::s2(32),
                     {sir::Operand::str(typeQuery ? "$coverage.type_count" : "$coverage.count"),
                      handle.op, item.op, constant(sir::u2(1), i).op},
                     sl);
            lowerStore(*args[i], coerce(count, typeOf(*args[i]->type, sl), sl), false, sl);
        }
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
    struct Restore {
        decltype(iterators_)& bindings;
        decltype(iterators_) saved;
        ~Restore() { bindings = std::move(saved); }
    } restore{iterators_, iterators_};
    // slang gives the method a copy of each lexical sample formal.
    // Coverpoint expressions and iff guards refer to the original symbol.
    for (std::size_t i = 0; i < actuals.size(); ++i) {
        const auto* formal = group.find(formals[i]->name);
        if (!formal || formal->kind != ast::SymbolKind::FormalArgument ||
            !formal->as<ast::FormalArgumentSymbol>().flags.has(
                ast::VariableFlags::CoverageSampleFormal) ||
            formals[i]->direction != ast::ArgumentDirection::In)
            unsupported(sl, "this covergroup sample formal");
        iterators_.insert_or_assign(formal, actuals[i]);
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
        const auto valueType = typeOf(*item.expression->type, sl);
        const bool kernelBins = item.matchesValues();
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
        const auto value = lowerExpr(*item.expression);
        std::optional<Val> known;
        const auto appendMatch = [&](const std::vector<CoverageRange>& ranges,
                                     const ast::Expression* binGuard) {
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
            hit = coerce(hit, sir::u2(1), sl);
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
            matches.push_back(value.op);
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
    return none;
}
}  // namespace kirimasim::front
