// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace kirimasim::driver {
/// A value of a JSON text (RFC 8259). An integer keeps all of its 64 bits.
struct Json {
    struct Integer {
        bool negative = false;
        std::uint64_t magnitude = 0;
    };
    struct Member;
    using Array = std::vector<Json>;
    using Object = std::vector<Member>;
    std::variant<std::nullptr_t, bool, Integer, double, std::string, Array, Object> data;

    /// The member of an object, or null.
    const Json* find(std::string_view name) const;
    const std::string* text() const;
    const Array* array() const;
    /// An integer from 0 to `limit`.
    std::optional<std::uint64_t> natural(std::uint64_t limit) const;
    /// A signed integer of 32 bits.
    std::optional<std::int32_t> int32() const;
};

/// A member of an object. Only code after this may use the data of a Json, as
/// the functions of a vector need the whole type of its elements.
struct Json::Member {
    std::string name;
    Json value;
};

inline const std::string* Json::text() const { return std::get_if<std::string>(&data); }
inline const Json::Array* Json::array() const { return std::get_if<Array>(&data); }

/// The value of a whole text, or nothing when it is not JSON, has two members
/// of one name in an object, or nests deeper than 64 levels. A string that
/// appendJsonString wrote comes back byte for byte.
std::optional<Json> parseJson(std::string_view text);
}  // namespace kirimasim::driver
