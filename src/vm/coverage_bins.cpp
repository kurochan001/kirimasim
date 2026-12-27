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
    // A with clause that shares values out first is laid out by the front end.
    auto laid = sir::layOutBins<BinValue>(point.type, point.values, false);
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
}  // namespace kirimasim::vm::detail
