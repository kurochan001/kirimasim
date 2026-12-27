// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The bins of a coverpoint that reads values of the run: a construction lays
// them out by the rules that the front end has for constant bins
// (IEEE 1800-2023 19.3, 19.5; sir/coverage_bins.h).

#include "coverage_bins.h"

#include <algorithm>
#include <utility>

namespace kirimasim::vm::detail {
namespace {
using sir::BinValue;
using Range = sir::BinRange<BinValue>;
using Record = sir::CoverageItemGroups;

kernel::CoverageRange kernelRange(const Range& range) {
    using Kind = kernel::CoverageRange::Kind;
    const auto word = [](const BinValue& v) { return kernel::W4{v.a.front(), v.b.front()}; };
    kernel::CoverageRange out;
    out.kind = range.wildcard ? Kind::Wildcard : range.exact ? Kind::Exact : Kind::Range;
    out.low = word(range.low);
    out.high = word(range.high);
    return out;
}
}  // namespace

std::optional<CoverageNotice> layOutCoverageBins(const Record::Declared& declared,
                                                 DeclaredPoint& point, kernel::CoverageItem& item) {
    using Bin = Record::DeclaredBin;
    using Laid = sir::BinLayout<BinValue>;
    if (point.error) return point.error;
    using Transitions = sir::TransitionLayout<BinValue>;
    auto sequences = sir::layOutTransitions<BinValue>(point.type, point.transitions);
    if (sequences.error != Transitions::Error::None) {
        const auto& bin = declared.bins[point.transitionBins[sequences.at]];
        return CoverageNotice{bin.source,
                              sequences.error == Transitions::Error::TooMany
                                  ? "an array of more than 65536 coverage bins"
                                  : "a transition bin whose exclusions take more than 1048576 "
                                    "states to check, or that reads wildcard values of a "
                                    "coverpoint wider than 16 bits"};
    }
    auto laid = sir::layOutBins<BinValue>(point.type, point.values, declared.distributesFirst);
    const auto tooMany = [](const Bin& bin) {
        return CoverageNotice{bin.source, "an array of more than 65536 coverage bins"};
    };
    if (laid.error != Laid::Error::None) return tooMany(declared.bins[point.bins[laid.at]]);
    sir::excludeBinValues<BinValue>(laid.bins, laid.excluded);
    for (auto& bin : laid.bins)
        bin.ranges = sir::mergeBinRanges<BinValue>(bin.ranges);
    if (declared.warnsOverlaps) {
        const auto pairs = sir::overlappingBins<BinValue>(
            laid.bins, [](const auto& bin) { return bin.declaration; },
            [&](const auto& bin) { return point.values[bin.declaration].name; });
        if (!pairs.empty())
            point.warnings.push_back({item.source, sir::overlapWarning(item.label, pairs)});
    }

    // Every range of the item has the point's type.
    const auto rangesOf = [&](const std::vector<Range>& ranges) {
        std::vector<kernel::CoverageRange> out;
        out.reserve(ranges.size());
        for (const auto& range : ranges) {
            out.push_back(kernelRange(range));
            item.width = point.type.width;
            if (!range.wildcard && !range.exact) item.isSigned = point.type.isSigned;
        }
        return out;
    };
    for (const auto& set : sequences.sets)
        item.sets.push_back(rangesOf(set));
    std::vector<sir::BinName> names;
    const auto valueBin = [&](sir::LaidOutBin<BinValue>& bin, bool illegal) {
        const auto guard = declared.bins[point.bins[bin.declaration]].guard;
        const auto ranges = rangesOf(bin.ranges);
        auto set = std::ranges::find(item.sets, ranges);
        if (set == item.sets.end()) set = item.sets.insert(set, ranges);
        const auto index = static_cast<std::uint32_t>(set - item.sets.begin());
        if (illegal) {
            item.values.push_back(
                {kernel::CoverageValueBin::Role::Illegal, bin.name.text, guard, index});
            return;
        }
        item.values.push_back({kernel::CoverageValueBin::Role::Counted, {}, guard, index});
        names.push_back(std::move(bin.name));
        point.counted.push_back(point.bins[bin.declaration]);
    };
    for (auto& bin : laid.bins)
        valueBin(bin, false);
    item.bins = static_cast<std::uint32_t>(laid.bins.size());
    for (auto& bin : laid.illegal)
        valueBin(bin, true);

    for (auto& bin : sequences.bins) {
        using To = kernel::CoverageTransition;
        const auto& from = declared.bins[point.transitionBins[bin.declaration]];
        auto& to = item.transitions.emplace_back();
        to.guard = from.guard;
        if (from.kind == Bin::Kind::Transitions) {
            ++item.bins;
            names.push_back(std::move(bin.name));
            point.counted.push_back(point.transitionBins[bin.declaration]);
        } else if (from.kind == Bin::Kind::IgnoredTransitions) {
            // An ignored sequence has no guard (19.5.5) and no name.
            to.role = To::Role::Ignored;
            to.guard = UINT32_MAX;
        } else {
            to.role = To::Role::Illegal;
            to.name = from.name;
        }
        for (const auto& alternative : bin.alternatives) {
            auto& steps = to.alternatives.emplace_back();
            for (const auto& step : alternative)
                steps.push_back({step.set, static_cast<kernel::CoverageStep::Kind>(step.kind),
                                 step.min, step.max});
        }
    }
    const auto others = sir::mergeBinRanges<BinValue>(laid.declared);
    for (std::size_t k = 0; k < declared.bins.size(); ++k) {
        using To = kernel::CoverageDefault::Kind;
        const auto& bin = declared.bins[k];
        if (!bin.isDefault()) continue;
        kernel::CoverageDefault out;
        out.guard = bin.guard;
        const bool illegal =
            bin.kind == Bin::Kind::IllegalDefault || bin.kind == Bin::Kind::IllegalSequence;
        if (illegal)
            out.name = bin.name;
        else if (bin.form == Bin::Form::One)
            names.push_back({bin.name});
        if (bin.kind == Bin::Kind::Sequence || bin.kind == Bin::Kind::IllegalSequence) {
            out.kind = illegal ? To::IllegalSequence : To::Sequence;
        } else if (bin.form == Bin::Form::One) {
            out.kind = illegal ? To::Illegal : To::Bin;
            out.sets.push_back(rangesOf(others));
        } else {
            auto bins =
                sir::layOutDefaultBins<BinValue>(point.type, bin.name, point.sizes[k], others);
            if (!bins) return tooMany(bin);
            if (bins->empty()) continue;
            out.kind = To::Array;
            for (auto& one : *bins) {
                out.sets.push_back(rangesOf(one.ranges));
                names.push_back(std::move(one.name));
            }
        }
        item.defaults.push_back(std::move(out));
    }
    item.names.clear();
    for (auto& run : sir::binNameRuns(names))
        item.names.push_back({std::move(run.text), run.count, run.first, run.size});
    return std::nullopt;
}

sir::CrossAxis<BinValue> crossAxis(const kernel::CoverageItem& item, const BinOperand& type,
                                   std::span<const std::uint32_t> declarations) {
    using Kind = kernel::CoverageRange::Kind;
    sir::CrossAxis<BinValue> out;
    out.counted = type.value.width <= 64;
    const auto add = [&](std::span<const std::uint32_t> sets) {
        const auto k = out.bins.size();
        auto& bin = out.bins.emplace_back();
        if (k < declarations.size()) bin.declaration = declarations[k];
        if (!out.counted) return;
        const auto bound = [&](const kernel::W4& word) {
            return BinValue::of(type.value.width, type.value.isSigned, {word.a}, {word.b});
        };
        for (const auto set : sets)
            for (const auto& range : item.sets[set])
                bin.values.push_back({bound(range.low), bound(range.high),
                                      range.kind == Kind::Wildcard, range.kind == Kind::Exact});
    };
    for (const auto& value : item.values)
        if (value.role == kernel::CoverageValueBin::Role::Counted) add(std::span(&value.set, 1));
    for (const auto& transition : item.transitions) {
        if (transition.role != kernel::CoverageTransition::Role::Counted) continue;
        // The values of the last items.
        std::vector<std::uint32_t> last;
        last.reserve(transition.alternatives.size());
        for (const auto& steps : transition.alternatives)
            last.push_back(steps.back().set);
        add(last);
    }
    return out;
}

std::optional<std::uint64_t> coverageNumber(const BinValue& value) {
    using N = sir::BinInteger<BinValue>;
    if (N::hasUnknown(value) ||
        (value.isSigned && N::bit(value, value.width - 1) == sir::BinBit::One))
        return std::nullopt;
    const bool large = std::ranges::any_of(value.a.begin() + 1, value.a.end(),
                                           [](std::uint64_t word) { return word != 0; });
    return large ? UINT64_MAX : N::word(value);
}

const char* crossTuplesError(sir::CrossTuples<BinValue>::Error error) {
    using Error = sir::CrossTuples<BinValue>::Error;
    switch (error) {
        case Error::None: return nullptr;
        case Error::Uncounted:
            return "a cross bin over the values of a coverpoint wider than 64 bits";
        case Error::TooMany: return "a with clause over more than 1048576 values";
        case Error::Exhausted: return "with clauses of a cross over more than 1048576 value tuples";
        case Error::Unanswered: break;
    }
    return "the with clause of a cross bin has other value tuples than the cross";
}

std::optional<sir::CrossTuples<BinValue>::Set>
selectCrossTuples(sir::CrossTuples<BinValue>& tuples,
                  std::span<const Record::DeclaredSelect> select, std::span<const CrossStep> read,
                  const char*& error) {
    using Tuples = sir::CrossTuples<BinValue>;
    using N = sir::BinInteger<BinValue>;
    using Op = Record::DeclaredSelect::Op;
    std::vector<Tuples::Set> sets;
    for (std::size_t n = 0; n < select.size(); ++n) {
        const auto& step = select[n];
        const auto& values = read[n];
        error = values.error;
        if (error) return std::nullopt;
        switch (step.op) {
            case Op::All: sets.push_back(tuples.all()); break;
            case Op::Not: Tuples::complement(sets.back()); break;
            case Op::And:
            case Op::Or: {
                const auto right = std::move(sets.back());
                sets.pop_back();
                if (step.op == Op::And)
                    Tuples::intersect(sets.back(), right);
                else
                    Tuples::unite(sets.back(), right);
                break;
            }
            case Op::Ordinals: sets.push_back(tuples.ofOrdinals(step.point, step.ordinals)); break;
            case Op::Bins:
                sets.push_back(tuples.binsOf(
                    step.point,
                    step.declaration == UINT32_MAX ? std::nullopt : std::optional(step.declaration),
                    step.intersects ? &values.list : nullptr));
                break;
            case Op::With: {
                // `$coverage.tuples` gave the clause the same value tuples.
                const std::vector<std::size_t> used(step.reads.begin(), step.reads.end());
                error = crossTuplesError(
                    tuples.with(sets.back(), used, values.need,
                                [&](std::span<const BinValue* const>,
                                    std::size_t position) -> std::optional<bool> {
                                    if (position >= values.kept.size()) return std::nullopt;
                                    return N::bit(values.kept[position], 0) == sir::BinBit::One;
                                }));
                break;
            }
            case Op::Values:
                error = values.tuples.size() > sir::kCoverageCrossTuples
                            ? "a cross bin set expression of more than 1048576 tuples"
                            : crossTuplesError(
                                  tuples.holding(values.tuples, values.need, sets.emplace_back()));
                break;
        }
        if (error) return std::nullopt;
    }
    return std::move(sets.back());
}

std::optional<CoverageNotice> layOutCrossBins(const Record::DeclaredCross& declared,
                                              std::vector<sir::CrossAxis<BinValue>> axes,
                                              const std::vector<std::vector<CrossStep>>& read,
                                              kernel::CoverageItem& item) {
    auto tuples = sir::CrossTuples<BinValue>::over(std::move(axes));
    if (!tuples) return CoverageNotice{item.source, kTooManyCrossTuples};
    auto& cross = item.cross ? *item.cross : item.cross.emplace();
    std::vector<sir::BinName> names;
    for (std::size_t b = 0; b < declared.bins.size(); ++b) {
        const auto& bin = declared.bins[b];
        const char* error = nullptr;
        const auto set = selectCrossTuples(*tuples, bin.select, read[b], error);
        if (!set) return CoverageNotice{bin.source, error};
        using To = kernel::CoverageCrossBin::Role;
        const auto role = static_cast<To>(bin.role);
        cross.bins.push_back(
            {role, role == To::Illegal ? bin.name : std::string{}, bin.guard, tuples->boxes(*set)});
        if (role == To::Counted) names.push_back({bin.name});
    }
    item.names.clear();
    for (auto& run : sir::binNameRuns(names))
        item.names.push_back({std::move(run.text), run.count, run.first, run.size});
    return std::nullopt;
}
}  // namespace kirimasim::vm::detail
