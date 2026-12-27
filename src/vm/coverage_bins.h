// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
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
    std::vector<sir::DeclaredBins<sir::BinValue>> values;  ///< Of value bins, in order.
    std::vector<std::uint32_t> bins;                       ///< The index of each in the record.
    std::vector<std::uint64_t> sizes;      ///< Of each declaration of the record; 0 for `[]`.
    std::vector<CoverageNotice> warnings;  ///< Of values that take no part (19.5.7).
    std::optional<CoverageNotice> error;
};

/// Reads the declarations of a record. `read` gives the BinOperand of an
/// operand.
template <class Read>
DeclaredPoint readDeclaredPoint(const sir::CoverageItemGroups::Declared& declared,
                                const Read& read);

/// Gives `item` the bins that the declarations make, as the record of a
/// covergroup with constant bins would (SIR_SPEC, "Bins the kernel matches"):
/// its value bins, their sets after those of its transitions, its default
/// bins and the names of all. Returns the error of a declaration.
std::optional<CoverageNotice> layOutCoverageBins(const sir::CoverageItemGroups& groups,
                                                 const sir::CoverageItemGroups::Declared& declared,
                                                 DeclaredPoint& point, kernel::CoverageItem& item);

template <class Read>
DeclaredPoint readDeclaredPoint(const sir::CoverageItemGroups::Declared& declared,
                                const Read& read) {
    using Record = sir::CoverageItemGroups;
    using Value = Record::DeclaredValue::Kind;
    using Bins = sir::DeclaredBins<sir::BinValue>;
    using N = sir::BinInteger<sir::BinValue>;
    DeclaredPoint out;
    const auto shape = read(*declared.type);
    const auto width = shape.value.width;
    const bool isSigned = shape.value.isSigned;
    out.type = {width, isSigned, shape.fourState, !declared.constants.empty(), {}};
    for (const auto& [value, name] : declared.constants)
        out.type.constants.emplace_back(read(*value).value, name);
    out.sizes.reserve(declared.bins.size());
    for (std::uint32_t k = 0; k < declared.bins.size(); ++k) {
        const auto& bin = declared.bins[k];
        auto& size = out.sizes.emplace_back(0);
        if (bin.form == Record::DeclaredBin::Form::Shared) {
            const auto count = read(*bin.size).value;
            const bool negative =
                count.isSigned && N::bit(count, count.width - 1) == sir::BinBit::One;
            const bool large = std::ranges::any_of(count.a.begin() + 1, count.a.end(),
                                                   [](std::uint64_t word) { return word != 0; });
            size = N::hasUnknown(count) || negative ? 0 : large ? UINT64_MAX : N::word(count);
            if (size == 0) {
                out.error = {bin.source, "the size of an array of coverage bins is not a positive "
                                         "number (19.5.1)"};
                return out;
            }
        }
        if (bin.isDefault()) continue;
        out.bins.push_back(k);
        auto& to = out.values.emplace_back();
        to.name = bin.name;
        to.role = bin.kind == Record::DeclaredBin::Kind::Bins      ? Bins::Role::Counted
                  : bin.kind == Record::DeclaredBin::Kind::Ignored ? Bins::Role::Ignored
                                                                   : Bins::Role::Illegal;
        to.form = static_cast<Bins::Form>(bin.form);
        to.size = size;
        const auto warn = [&](const auto& value, std::string_view text) {
            out.warnings.push_back({value.source, std::string(text)});
        };
        for (const auto& value : bin.values) {
            if (value.kind == Value::Held) {
                using Kind = sir::CoverageRangeOperands::Kind;
                auto low = N::withSign(read(*value.held.low).value, isSigned);
                auto high = value.held.high ? read(*value.held.high).value : low;
                to.ranges.push_back({std::move(low), std::move(high),
                                     value.held.kind == Kind::Wildcard,
                                     value.held.kind == Kind::Exact});
                continue;
            }
            auto low = read(*value.low).value;
            if (value.kind == Value::Pattern) {
                bool outside = false;
                for (auto& pattern :
                     sir::wildcardBinPatterns(std::move(low), width, isSigned, false, outside)) {
                    const bool wildcard = N::hasUnknown(pattern);
                    to.ranges.push_back({pattern, pattern, wildcard});
                }
                if (outside) warn(value, sir::kBinPatternNotHeld);
            } else if (value.kind == Value::Range) {
                bool narrowed = false;
                if (auto held = sir::resolveBinRange(low, read(*value.high).value, width, isSigned,
                                                     narrowed))
                    to.ranges.push_back(std::move(*held));
                if (narrowed) warn(value, sir::kBinRangeNotHeld);
            } else if (N::hasUnknown(low)) {
                // Bits that the source does not write (19.5.7).
                warn(value, sir::kBinValueUnknown);
            } else if (auto held = sir::resolveBinValue(low, width, isSigned, shape.fourState)) {
                to.ranges.push_back({*held, *held});
            } else {
                warn(value, sir::kBinValueNotHeld);
            }
        }
    }
    return out;
}
}  // namespace kirimasim::vm::detail
