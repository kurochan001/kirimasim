// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kirimasim/kernel/coverage.h"
#include "kirimasim/sir/bin_value.h"
#include "kirimasim/sir/coverage_layout.h"

namespace kirimasim::vm::detail {
/// What a construction says about the bins that it lays out, and where: a
/// file, a line and a column.
struct CoverageNotice {
    std::array<std::uint32_t, 3> source{};
    std::string text;
};

/// The value of an operand, and whether its type has x and z.
struct BinOperand {
    sir::BinValue value;
    bool fourState = false;
};

/// The declarations of a point as the rules of bins take them.
struct DeclaredPoint {
    sir::BinType<sir::BinValue> type;
    /// Of value bins and of transitions, in order, with the index of each in
    /// the record.
    std::vector<sir::DeclaredBins<sir::BinValue>> values;
    std::vector<std::uint32_t> bins;
    std::vector<sir::DeclaredTransitions<sir::BinValue>> transitions;
    std::vector<std::uint32_t> transitionBins;
    std::vector<std::uint64_t> sizes;  ///< Of each declaration of the record; 0 for `[]`.
    /// The declaration in the record of each counted bin that is laid out, in
    /// the order in which a cross takes them: value bins, then transitions.
    std::vector<std::uint32_t> counted;
    std::vector<CoverageNotice> warnings;  ///< Of values that take no part (19.5.7).
    std::optional<CoverageNotice> error;
};

/// Reads the declarations of a record. `read` gives the BinOperand of an
/// operand, and `elements` the values of the elements of an array.
template <class Read, class Elements>
DeclaredPoint readDeclaredPoint(const sir::CoverageItemGroups::Declared& declared, const Read& read,
                                const Elements& elements);

/// Gives `item` the bins that the declarations make, as the record of a
/// covergroup with constant bins would (SIR_SPEC, "Bins the kernel matches"):
/// the sets, transitions, value and default bins and the names of all.
/// Returns the error of a declaration.
std::optional<CoverageNotice> layOutCoverageBins(const sir::CoverageItemGroups::Declared& declared,
                                                 DeclaredPoint& point, kernel::CoverageItem& item);

/// The bins of a point as a cross takes them (19.6.1). `type` is a constant
/// of its type, whose values only an integral one of up to 64 bits gives, and
/// `declarations` has the declaration of each bin, or nothing if the record
/// holds the bins.
sir::CrossAxis<sir::BinValue> crossAxis(const kernel::CoverageItem& item, const BinOperand& type,
                                        std::span<const std::uint32_t> declarations);

/// What a step of a select expression of a cross reads of the run.
struct CrossStep {
    std::vector<sir::BinRange<sir::BinValue>> list;  ///< Of one that intersects.
    /// How many value tuples a clause or a set expression needs, or nothing
    /// for all.
    std::optional<std::uint64_t> need;
    std::vector<sir::BinValue> kept;                 ///< Of a `with` clause.
    std::vector<std::vector<sir::BinValue>> tuples;  ///< Of a set expression.
    const char* error = nullptr;
};

/// The tuples of a cross that a select expression gives (19.6.1), or nothing
/// with `error` set. `read` has what each of its steps reads.
std::optional<sir::CrossTuples<sir::BinValue>::Set>
selectCrossTuples(sir::CrossTuples<sir::BinValue>& tuples,
                  std::span<const sir::CoverageItemGroups::DeclaredSelect> select,
                  std::span<const CrossStep> read, const char*& error);
/// Why the value tuples of a `with` clause cannot be had.
const char* crossTuplesError(sir::CrossTuples<sir::BinValue>::Error error);
inline constexpr const char* kTooManyCrossTuples =
    "a cross with bins of its own over more than 1048576 bin tuples";

/// Gives `item`, a cross, the bins that its declarations make. `read` has what
/// the steps of each read. Returns the error of a declaration.
std::optional<CoverageNotice>
layOutCrossBins(const sir::CoverageItemGroups::DeclaredCross& declared,
                std::vector<sir::CrossAxis<sir::BinValue>> axes,
                const std::vector<std::vector<CrossStep>>& read, kernel::CoverageItem& item);

/// A number that a declaration reads: nothing if it is negative or has x or z
/// bits, and the largest one if it needs more than 64 bits.
std::optional<std::uint64_t> coverageNumber(const sir::BinValue& value);

/// Adds the values of a list that a point of a type holds, in their order:
/// `type` is a constant of it, and `warned` takes the notices of values that
/// take no part (19.5.7).
template <class Read, class Elements, class Warned>
void addDeclaredValues(const std::vector<sir::CoverageItemGroups::DeclaredValue>& values,
                       const BinOperand& type, const Read& read, const Elements& elements,
                       const Warned& warned, std::vector<sir::BinRange<sir::BinValue>>& to) {
    using N = sir::BinInteger<sir::BinValue>;
    const auto width = type.value.width;
    const bool isSigned = type.value.isSigned;
    using Value = sir::CoverageItemGroups::DeclaredValue::Kind;
    for (const auto& value : values) {
        const auto warn = [&](std::string_view text) { warned({value.source, std::string(text)}); };
        if (value.kind == Value::Held) {
            using Held = sir::CoverageRangeOperands::Kind;
            auto low = N::withSign(read(*value.held.low).value, isSigned);
            auto high = value.held.high ? read(*value.held.high).value : low;
            to.push_back({std::move(low), std::move(high), value.held.kind == Held::Wildcard,
                          value.held.kind == Held::Exact});
            continue;
        }
        const auto addPattern = [&](sir::BinValue bits) {
            bool outside = false;
            for (auto& pattern :
                 sir::wildcardBinPatterns(std::move(bits), width, isSigned, false, outside)) {
                const bool wildcard = N::hasUnknown(pattern);
                to.push_back({pattern, pattern, wildcard});
            }
            if (outside) warn(sir::kBinPatternNotHeld);
        };
        const auto addValue = [&](const sir::BinValue& written) {
            if (N::hasUnknown(written))  // Bits that the source does not write (19.5.7).
                warn(sir::kBinValueUnknown);
            else if (auto held = sir::resolveBinValue(written, width, isSigned, type.fourState))
                to.push_back({*held, *held});
            else
                warn(sir::kBinValueNotHeld);
        };
        if (value.ofElements()) {
            for (auto& element : elements(*value.low)) {
                if (value.kind == Value::PatternElements)
                    addPattern(std::move(element));
                else
                    addValue(element);
            }
            continue;
        }
        auto low = read(*value.low).value;
        if (value.kind == Value::Pattern) {
            addPattern(std::move(low));
        } else if (value.kind == Value::Range) {
            bool narrowed = false;
            if (auto held =
                    sir::resolveBinRange(low, read(*value.high).value, width, isSigned, narrowed))
                to.push_back(std::move(*held));
            if (narrowed) warn(sir::kBinRangeNotHeld);
        } else {
            addValue(low);
        }
    }
}

/// Reads the operands of the steps of a select expression. `types` has a
/// constant of the type of each point.
template <class Read, class Elements>
std::vector<CrossStep>
readCrossSelect(std::span<const sir::CoverageItemGroups::DeclaredSelect> select,
                std::span<const BinOperand> types, const Read& read, const Elements& elements) {
    using Op = sir::CoverageItemGroups::DeclaredSelect::Op;
    std::vector<CrossStep> out;
    out.reserve(select.size());
    for (const auto& step : select) {
        auto& to = out.emplace_back();
        // Values that the point does not hold meet no bin, without a warning,
        // as those of constant lists.
        if (step.intersects)
            addDeclaredValues(
                step.values, types[step.point], read, elements, [](const CoverageNotice&) {},
                to.list);
        if (step.need) {
            to.need = coverageNumber(read(*step.need).value).value_or(0);
            if (*to.need == 0) to.error = "a matches count is not a positive number (19.6.1.2)";
        }
        if (step.op == Op::With) to.kept = elements(*step.kept);
        if (step.op != Op::Values) continue;
        std::vector<std::vector<sir::BinValue>> fields;
        fields.reserve(step.elements.size());
        for (const auto* field : step.elements)
            fields.push_back(elements(*field));
        const auto count = fields.front().size();
        if (std::ranges::any_of(fields, [&](const auto& f) { return f.size() != count; })) {
            to.error = "the value tuples of a cross bin lack a value";
            continue;
        }
        for (std::size_t n = 0; n < count; ++n) {
            auto& tuple = to.tuples.emplace_back();
            for (auto& field : fields)
                tuple.push_back(std::move(field[n]));
        }
    }
    return out;
}

template <class Read, class Elements>
DeclaredPoint readDeclaredPoint(const sir::CoverageItemGroups::Declared& declared, const Read& read,
                                const Elements& elements) {
    using Record = sir::CoverageItemGroups;
    using Kind = Record::DeclaredBin::Kind;
    using Role = sir::DeclaredBins<sir::BinValue>::Role;
    using N = sir::BinInteger<sir::BinValue>;
    DeclaredPoint out;
    const auto shape = read(*declared.type);
    const auto width = shape.value.width;
    const bool isSigned = shape.value.isSigned;
    out.type = {width, isSigned, shape.fourState, !declared.constants.empty(), {}};
    for (const auto& [value, name] : declared.constants)
        out.type.constants.emplace_back(read(*value).value, name);
    const auto number = [&](const sir::Operand& op) { return coverageNumber(read(op).value); };
    const auto addValues = [&](const std::vector<Record::DeclaredValue>& values,
                               std::vector<sir::BinRange<sir::BinValue>>& to) {
        addDeclaredValues(
            values, shape, read, elements,
            [&](CoverageNotice notice) { out.warnings.push_back(std::move(notice)); }, to);
    };
    const auto failed = [&](const Record::DeclaredBin& bin, std::string_view text) {
        out.error = {bin.source, std::string(text)};
        return std::move(out);
    };
    const auto roleOf = [](Kind kind) {
        return kind == Kind::Bins || kind == Kind::Transitions             ? Role::Counted
               : kind == Kind::Ignored || kind == Kind::IgnoredTransitions ? Role::Ignored
                                                                           : Role::Illegal;
    };
    out.sizes.reserve(declared.bins.size());
    for (std::uint32_t k = 0; k < declared.bins.size(); ++k) {
        const auto& bin = declared.bins[k];
        auto& size = out.sizes.emplace_back(0);
        if (bin.form == Record::DeclaredBin::Form::Shared) {
            size = number(*bin.size).value_or(0);
            if (size == 0)
                return failed(bin, "the size of an array of coverage bins is not a positive "
                                   "number (19.5.1)");
        }
        if (bin.isDefault()) continue;
        if (!bin.isTransition()) {
            out.bins.push_back(k);
            auto& to = out.values.emplace_back();
            to.name = bin.name;
            to.role = roleOf(bin.kind);
            to.form = static_cast<sir::DeclaredBins<sir::BinValue>::Form>(bin.form);
            to.size = size;
            addValues(bin.values, to.ranges);
            if (!bin.kept) continue;
            // `$coverage.members` gave the clause the same values.
            auto members = sir::binMembers<sir::BinValue>(to.ranges);
            const auto kept = elements(*bin.kept);
            if (!members || members->size() != kept.size())
                return failed(bin, "the with clause of a coverage bin has other values than the "
                                   "bin");
            auto& selection = to.with.emplace();
            selection.values = std::move(*members);
            for (const auto& bit : kept)
                selection.kept.push_back(N::bit(bit, 0) == sir::BinBit::One);
            continue;
        }
        out.transitionBins.push_back(k);
        auto& to = out.transitions.emplace_back();
        to.name = bin.name;
        to.role = roleOf(bin.kind);
        to.array = bin.form != Record::DeclaredBin::Form::One;
        for (const auto& alternative : bin.alternatives) {
            auto& steps = to.alternatives.emplace_back();
            for (const auto& step : alternative) {
                const auto min = number(*step.min), max = number(*step.max);
                if (!min || !max || *min == 0 || *max < *min || *max > sir::kLargestBinRepetition)
                    return failed(bin, "a repetition of a coverage transition is not 1 to 65536 or "
                                       "is reversed (19.5.2)");
                steps.push_back({{},
                                 step.kind,
                                 static_cast<std::uint32_t>(*min),
                                 static_cast<std::uint32_t>(*max)});
                addValues(step.values, steps.back().ranges);
            }
            if (steps.size() == 1 && steps.front().max == 1)
                return failed(bin, "a coverage transition of length 0 (19.5.2)");
        }
    }
    return out;
}
}  // namespace kirimasim::vm::detail
