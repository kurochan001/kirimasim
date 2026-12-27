// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "json_reader.h"
#include <algorithm>
#include <charconv>
#include <locale>
#include <sstream>

namespace kirimasim::driver {
namespace {
class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    std::optional<Json> whole() {
        Json result;
        if (!value(result, 0)) return {};
        space();
        if (!text_.empty()) return {};
        return result;
    }

private:
    static constexpr int kDeepest = 64;
    std::string_view text_;

    void space() {
        const auto end = text_.find_first_not_of(" \t\r\n");
        text_.remove_prefix(end == std::string_view::npos ? text_.size() : end);
    }
    bool take(char c) {
        space();
        if (!text_.starts_with(c)) return false;
        text_.remove_prefix(1);
        return true;
    }
    bool word(std::string_view w) {
        if (!text_.starts_with(w)) return false;
        text_.remove_prefix(w.size());
        return true;
    }

    bool value(Json& out, int depth) {
        if (depth > kDeepest) return false;
        space();
        if (text_.empty()) return false;
        switch (text_.front()) {
            case '{': return object(out, depth);
            case '[': return array(out, depth);
            case '"': return string(out.data.emplace<std::string>());
            case 't': out.data = true; return word("true");
            case 'f': out.data = false; return word("false");
            case 'n': return word("null");
            default: return number(out);
        }
    }

    bool object(Json& out, int depth) {
        auto& members = out.data.emplace<Json::Object>();
        text_.remove_prefix(1);
        if (take('}')) return true;
        do {
            space();
            auto& [name, member] = members.emplace_back();
            if (!string(name) || !take(':') || !value(member, depth + 1)) return false;
        } while (take(','));
        if (!take('}')) return false;
        std::vector<std::string_view> names;
        names.reserve(members.size());
        for (const auto& member : members)
            names.push_back(member.first);
        std::ranges::sort(names);
        return std::ranges::adjacent_find(names) == names.end();
    }

    bool array(Json& out, int depth) {
        auto& items = out.data.emplace<Json::Array>();
        text_.remove_prefix(1);
        if (take(']')) return true;
        do
            if (!value(items.emplace_back(), depth + 1)) return false;
        while (take(','));
        return take(']');
    }

    static void encode(std::string& out, std::uint32_t c) {
        const auto tail = [&](unsigned shift) {
            out += static_cast<char>(0x80U | ((c >> shift) & 0x3fU));
        };
        // A byte that is no UTF-8 is written by its number (json_string.h).
        if (c < 0x100) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xc0U | (c >> 6));
            tail(0);
        } else if (c < 0x10000) {
            out += static_cast<char>(0xe0U | (c >> 12));
            tail(6);
            tail(0);
        } else {
            out += static_cast<char>(0xf0U | (c >> 18));
            tail(12);
            tail(6);
            tail(0);
        }
    }

    bool hex4(std::uint32_t& out) {
        const auto digits = text_.substr(0, 4);
        const auto [stop, error] =
            std::from_chars(digits.data(), digits.data() + digits.size(), out, 16);
        if (digits.size() != 4 || error != std::errc{} || stop != digits.data() + digits.size())
            return false;
        text_.remove_prefix(4);
        return true;
    }

    bool string(std::string& out) {
        if (!word("\"")) return false;
        while (!text_.empty()) {
            const char c = text_.front();
            text_.remove_prefix(1);
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (text_.empty()) return false;
            const char escaped = text_.front();
            text_.remove_prefix(1);
            constexpr std::string_view from = "\"\\/bfnrt", to = "\"\\/\b\f\n\r\t";
            if (const auto at = from.find(escaped); at != std::string_view::npos) {
                out += to[at];
                continue;
            }
            std::uint32_t unit = 0, low = 0;
            if (escaped != 'u' || !hex4(unit)) return false;
            if (unit >= 0xd800 && unit < 0xe000) {
                // The two halves of a character past U+FFFF.
                if (unit >= 0xdc00 || !word("\\u") || !hex4(low) || low < 0xdc00 || low >= 0xe000)
                    return false;
                unit = 0x10000 + ((unit - 0xd800) << 10) + (low - 0xdc00);
            }
            encode(out, unit);
        }
        return false;
    }

    bool number(Json& out) {
        const auto length = std::min(text_.find_first_not_of("+-.0123456789eE"), text_.size());
        const auto all = text_.substr(0, length);
        auto digits = all;
        const bool negative = digits.starts_with('-');
        if (negative) digits.remove_prefix(1);
        const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
        const auto whole =
            static_cast<std::size_t>(std::ranges::find_if_not(digits, isDigit) - digits.begin());
        // No number begins with a point or with a 0 before other digits.
        if (whole == 0 || (whole > 1 && digits.front() == '0')) return false;
        if (whole == digits.size()) {
            auto& integer = out.data.emplace<Json::Integer>();
            integer.negative = negative;
            if (std::from_chars(digits.data(), digits.data() + digits.size(), integer.magnitude)
                    .ec != std::errc{})
                return false;
        } else {
            // Digits have to follow the point and the exponent.
            if (!isDigit(all.back()) || (digits[whole] == '.' && !isDigit(digits[whole + 1])))
                return false;
            std::istringstream in{std::string(all)};
            in.imbue(std::locale::classic());
            if (!(in >> out.data.emplace<double>()) ||
                in.peek() != std::istringstream::traits_type::eof())
                return false;
        }
        text_.remove_prefix(length);
        return true;
    }
};
}  // namespace

const Json* Json::find(std::string_view name) const {
    const auto* members = std::get_if<Object>(&data);
    if (!members) return nullptr;
    const auto at = std::ranges::find(*members, name, &Object::value_type::first);
    return at == members->end() ? nullptr : &at->second;
}

std::optional<std::uint64_t> Json::natural(std::uint64_t limit) const {
    const auto* integer = std::get_if<Integer>(&data);
    if (!integer || integer->negative || integer->magnitude > limit) return {};
    return integer->magnitude;
}

std::optional<std::int32_t> Json::int32() const {
    const auto* integer = std::get_if<Integer>(&data);
    if (!integer || integer->magnitude > (integer->negative ? 0x80000000U : 0x7fffffffU)) return {};
    const auto magnitude = static_cast<std::int64_t>(integer->magnitude);
    return static_cast<std::int32_t>(integer->negative ? -magnitude : magnitude);
}

std::optional<Json> parseJson(std::string_view text) { return Reader(text).whole(); }
}  // namespace kirimasim::driver
