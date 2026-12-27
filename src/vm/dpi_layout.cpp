// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "dpi_layout.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace kirimasim::vm::detail {
namespace {
constexpr auto kMost = std::numeric_limits<std::size_t>::max() / 2;

std::size_t product(std::size_t bytes, std::size_t count) {
    if (count != 0 && bytes > kMost / count) throw std::length_error("DPI argument size overflow");
    return bytes * count;
}
std::size_t aligned(std::size_t bytes, std::size_t alignment) {
    return (bytes + alignment - 1) / alignment * alignment;
}
}  // namespace

std::size_t DpiLayout::Value::count() const {
    std::size_t n = 1;
    for (const auto& range : ranges)
        n = product(n, range.size());
    return n;
}

std::size_t DpiLayout::Value::at(std::size_t position) const {
    auto bytes = offset;
    for (auto d = ranges.size(); d-- > 0;) {
        const auto size = ranges[d].size();
        bytes += strides[d] * kernel::dpiPosition(ranges[d], position % size);
        position /= size;
    }
    return bytes;
}

DpiLayout::DpiLayout(std::string_view type, std::vector<Value> values)
    : values_(std::move(values)) {
    rank_ = values_.front().ranges.size() - sir::dpiLeaves(type).front().members;
    for (auto& value : values_)
        value.strides.resize(value.ranges.size());
    // The whole argument is as a member of an outermost structure, in arrays
    // of its own dimensions.
    struct Open {
        std::size_t first = 0;           ///< Its first value.
        std::size_t outer = 0, own = 0;  ///< The dimensions around its arrays, and theirs.
        std::size_t bytes = 0, alignment = 1;
    };
    std::vector<Open> open(1);
    std::size_t next = 0, outer = 0, own = rank_;
    const auto place = [&](const Open& member) {
        auto bytes = aligned(member.bytes, member.alignment);
        if (open.size() == 1) elementBytes_ = bytes;
        for (auto d = member.outer + member.own; d-- > member.outer;) {
            for (auto v = member.first; v < next; ++v)
                values_[v].strides[d] = bytes;
            bytes = product(bytes, values_[member.first].ranges[d].size());
        }
        auto& around = open.back();
        const auto offset = aligned(around.bytes, member.alignment);
        for (auto v = member.first; v < next; ++v)
            values_[v].offset += offset;
        around.bytes = offset + bytes;
        if (around.bytes > kMost) throw std::length_error("DPI argument size overflow");
        around.alignment = std::max(around.alignment, member.alignment);
    };
    for (const char c : type) {
        if (c == '[') {
            ++own;
        } else if (c == '(') {
            open.push_back({next, outer, own});
            outer += own;
            own = 0;
        } else if (c == ')') {
            const auto member = open.back();
            open.pop_back();
            outer = member.outer;
            place(member);
        } else {
            const auto& value = values_[next];
            const auto first = next++;
            place({first, outer, own, kernel::dpiObjectBytes(value.code, value.width),
                   kernel::dpiObjectAlignment(value.code)});
            own = 0;
        }
    }
}

std::vector<kernel::DpiRange> DpiLayout::ranges() const {
    const auto& all = values_.front().ranges;
    return {all.begin(), all.begin() + static_cast<std::ptrdiff_t>(rank_)};
}

std::uint32_t dpiWidth(sir::Type type) {
    switch (type.kind) {
        case sir::TypeKind::Real:
        case sir::TypeKind::String:
        case sir::TypeKind::Chandle: return 64;
        case sir::TypeKind::ShortReal: return 32;
        default: return type.width;
    }
}

std::vector<DpiArgument> dpiArguments(std::string_view signature, std::size_t first) {
    std::vector<DpiArgument> arguments;
    for (const auto& formal : sir::dpiFormals(signature).value_or(std::vector<sir::DpiFormal>{})) {
        arguments.push_back({formal, first, formal.operands(), {}});
        first += formal.operands();
    }
    return arguments;
}
}  // namespace kirimasim::vm::detail
