// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/dpi_array.h"
#include "kirimasim/sir/dpi.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace kirimasim::vm::detail {
/// Where C finds each value of an argument that it takes by reference: the
/// members of a structure as the C compiler of this host places them
/// (H.7.8), and in each dimension the lowest index first (H.7.6).
class DpiLayout {
public:
    /// A value of the argument, which SV keeps in one variable.
    struct Value {
        char code = 0;
        std::uint32_t width = 0;
        std::vector<kernel::DpiRange> ranges;  ///< The argument's own, then those of members.
        std::vector<std::size_t> strides{};
        std::size_t offset = 0;

        std::size_t count() const;
        /// The bytes before its element at a position in declaration order.
        std::size_t at(std::size_t position) const;
    };
    DpiLayout() = default;  ///< Not known yet.
    /// Of a type as a signature writes it, with one entry for each value.
    DpiLayout(std::string_view type, std::vector<Value> values);

    bool known() const { return !values_.empty(); }
    const std::vector<Value>& values() const { return values_; }
    /// The dimensions of the argument itself, and the size of its element.
    std::vector<kernel::DpiRange> ranges() const;
    std::size_t elementBytes() const { return elementBytes_; }

private:
    std::vector<Value> values_;
    std::size_t rank_ = 0, elementBytes_ = 0;
};

/// The packed width that a value of a type has in C.
std::uint32_t dpiWidth(sir::Type type);

/// A formal of a call or of an exported subroutine, and where its values are:
/// from `first` on, in the operands of the call or the parameters.
struct DpiArgument {
    sir::DpiFormal formal;
    std::size_t first = 0, count = 0;
    /// Of an array or a structure, unless only the call knows its size.
    DpiLayout layout;

    bool byLayout() const { return sir::isDpiArray(formal.direction) || formal.structure(); }
    char direction() const { return sir::dpiDirection(formal.direction); }
};
/// The arguments of a checked signature, still without layouts.
std::vector<DpiArgument> dpiArguments(std::string_view signature, std::size_t first);
}  // namespace kirimasim::vm::detail
