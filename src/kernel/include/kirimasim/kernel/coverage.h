// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kirimasim::kernel {

/// A regular coverpoint or two-way cross, in declaration order. A cross
/// refers to two earlier coverpoints. Its bin order is left-major.
struct CoverageItem {
    std::uint32_t bins = 0;
    std::uint32_t threshold = 1;
    std::uint32_t weight = 1;
    struct Cross {
        std::uint32_t left, right;
        bool operator==(const Cross&) const = default;
    };
    std::optional<Cross> cross;
    std::string label;
    std::array<std::uint32_t, 3> source{};
    std::uint32_t typeWeight = 1;
    bool operator==(const CoverageItem&) const = default;
};

struct CoverageSample {
    // Bin ordinals of regular coverpoints are unique and ascending. The
    // front evaluates each source expression once per sampling event.
    std::span<const std::uint32_t> hits;
    bool enabled = true;
};

struct CoverageScore {
    std::uint64_t covered = 0, total = 0;
    double percentage = 0;
};

class Coverage {
public:
    using Type = std::uint32_t;
    using Handle = std::uint64_t;  // Zero is the null covergroup handle.
    using Site = std::array<std::uint32_t, 4>;
    struct View {
        std::array<std::uint64_t, 5> id;
        std::string_view name;
        std::span<const CoverageItem> items;
        std::span<const std::uint64_t> hits;
        std::uint32_t weight;
    };
    struct Declaration {
        std::uint32_t ordinal;
        std::uint32_t weight;
        bool merge = false;
        bool individual = false;
    };
    std::optional<Type> define(std::vector<CoverageItem>, Site site = {}, std::string name = {},
                               std::optional<Declaration> declaration = {});
    std::size_t size() const { return instances_.size(); }
    std::optional<View> describe(Handle) const;
    std::optional<Handle> construct(Type);
    bool enable(Handle, bool);
    std::optional<bool> enabled(Handle) const;
    bool sample(Handle, std::span<const CoverageSample>);
    /// Add a completed run's counts after the caller has matched its design,
    /// instance and bin definitions. Input order is the same as hits().
    bool mergeHits(Handle, std::span<const std::uint64_t> counts);
    std::optional<CoverageScore> itemScore(Handle, std::uint32_t item) const;
    std::optional<double> groupScore(Handle) const;
    // UINT32_MAX selects all items of the group, including crosses.
    std::optional<CoverageScore> instanceScore(Handle, std::uint32_t item = UINT32_MAX) const;
    std::optional<CoverageScore> instanceQuery(Handle, std::uint32_t item) const;
    std::optional<CoverageScore> typeScore(std::uint32_t declaration, std::uint32_t item) const;
    std::span<const std::uint64_t> hits(Handle) const;

private:
    struct Definition {
        std::optional<Declaration> declaration;
        Site site{};
        std::string name;
        std::uint64_t constructed = 0;
        std::vector<CoverageItem> items;
        std::vector<std::uint32_t> offsets;
    };
    struct Instance {
        Type type;
        std::vector<std::uint64_t> counts;
        bool enabled = true;
        std::uint64_t ordinal = 0;
    };
    std::optional<CoverageScore> mergedScore(const Definition&, std::uint32_t item) const;
    std::vector<Definition> types_;
    std::vector<Instance> instances_;
};

}  // namespace kirimasim::kernel
