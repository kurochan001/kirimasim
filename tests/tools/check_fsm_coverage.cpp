// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/coverage.h"
#include "kirimasim/valsem/fsm_coverage.h"

#include <algorithm>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {
namespace v = kirimasim::valsem;
namespace k = kirimasim::kernel;

v::Value value(const std::string& bits) {
    v::Value result;
    for (auto it = bits.rbegin(); it != bits.rend(); ++it)
        result.bits.push_back(*it == 'x'   ? v::Logic::X
                              : *it == 'z' ? v::Logic::Z
                              : *it == '1' ? v::Logic::One
                                           : v::Logic::Zero);
    return result;
}

// Unsigned decimal by doubling, with no host integer width limit.
std::string decimal(const std::string& bits) {
    std::string s = "0";
    for (const char bit : bits) {
        int carry = bit - '0';
        for (auto it = s.rbegin(); it != s.rend(); ++it) {
            const int n = 2 * (*it - '0') + carry;
            *it = static_cast<char>('0' + n % 10);
            carry = n / 10;
        }
        if (carry) s.insert(s.begin(), '1');
    }
    return s;
}

bool check(bool four, std::uint32_t n, std::uint32_t m, std::size_t samples) {
    std::vector<v::Value> states;
    std::vector<std::pair<std::size_t, std::size_t>> arcs;
    std::vector<std::vector<std::uint64_t>> packed;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
    std::vector<std::string> names, rows;
    for (std::uint32_t i = 0; i < n; ++i) {
        std::string bits;
        if (!(std::cin >> bits)) return false;
        states.push_back(value(bits));
        std::vector<std::uint64_t> b;
        v::toWords(states.back(), packed.emplace_back(), b);
        names.push_back(decimal(bits));
        rows.push_back("state@" + names.back());
    }
    const auto width = states.front().width();
    const bool other = width >= 32 || n != (UINT32_C(1) << width);
    if (other) rows.emplace_back("state@other");
    if (four) rows.emplace_back("state@unknown");
    const auto start = rows.size();
    for (std::uint32_t i = 0; i < m; ++i) {
        std::uint32_t a = 0, b = 0;
        if (!(std::cin >> a >> b) || a >= n || b >= n) return false;
        arcs.emplace_back(a, b);
        pairs.emplace_back(a, b);
        rows.push_back("arc@" + names[a] + "-" + names[b]);
    }
    rows.emplace_back("arc@other");
    k::Store store;
    k::Coverage coverage;
    const auto slot = store.add(four ? k::Domain::Four : k::Domain::Two, width, 1, k::Init::Zero);
    constexpr std::size_t first = 3;
    std::vector<std::uint64_t> expected(first + rows.size());
    coverage.resetCode(expected.size());
    coverage.bindFsm(store, {{slot, 0, width}}, first, std::move(packed), std::move(pairs), other,
                     four);
    std::optional<v::Value> previous;
    for (std::size_t i = 0; i < samples; ++i) {
        std::string bits, want;
        if (!(std::cin >> bits >> want) || bits.size() != width) return false;
        const auto now = value(bits);
        const auto result =
            v::fsmCoverage(previous ? &*previous : nullptr, now, states, arcs, other);
        std::string got = "-";
        if (result.state) {
            if (*result.state >= start) return false;
            got = rows[*result.state];
            ++expected[first + *result.state];
        }
        if (result.arc) {
            if (*result.arc > m) return false;
            got += "," + rows[start + *result.arc];
            ++expected[first + start + *result.arc];
        }
        if (got != want) {
            std::cerr << "valsem at " << bits << " expected " << want << " got " << got << '\n';
            return false;
        }
        std::vector<std::uint64_t> a, b;
        v::toWords(now, a, b);
        auto* dest = store.element(slot, 0);
        for (std::size_t j = 0; j < a.size(); ++j) {
            *dest++ = a[j];
            if (four) *dest++ = b[j];
        }
        coverage.sampleFsms(store);
        if (!std::ranges::equal(expected, coverage.codeCounts())) {
            std::cerr << "kernel at " << bits << " expected increment " << want << '\n';
            return false;
        }
        previous = now;
    }
    coverage.resetCode(0);
    return !coverage.hasFsms();
}
}  // namespace

int main() try {
    bool four = false;
    std::uint32_t states = 0, arcs = 0;
    std::size_t samples = 0, total = 0;
    while (std::cin >> four >> states >> arcs >> samples) {
        if (!states || !check(four, states, arcs, samples)) return 1;
        total += samples;
    }
    std::cout << total << '\n';
    return std::cin.eof() && total ? 0 : 1;
} catch (...) {
    return 1;
}
