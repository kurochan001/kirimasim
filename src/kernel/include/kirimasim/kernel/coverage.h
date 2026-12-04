// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kirimasim/kernel/w4.h"

namespace kirimasim::kernel {

/// A range of a coverage bin (19.5): inclusive bounds of the point's type,
/// a wildcard pattern whose x and z bits match either bit (19.5.4), or a
/// value with x or z bits that a sample matches by case equality.
struct CoverageRange {
    enum class Kind : std::uint8_t { Range, Wildcard, Exact };
    Kind kind = Kind::Range;
    W4 low{}, high{};
    friend bool operator==(const CoverageRange& x, const CoverageRange& y) {
        return x.kind == y.kind && x.low.a == y.low.a && x.low.b == y.low.b &&
               x.high.a == y.high.a && x.high.b == y.high.b;
    }
};
/// Whether a sample of `width` bits lies in one of the ranges. Only an
/// exact value with x or z matches a sample with unknown bits.
bool coverageMatches(std::span<const CoverageRange> ranges, W4 value, unsigned width,
                     bool isSigned);

/// One step of a transition (19.5.2): a value set of the point, taken
/// min to max times in a row (`[*]`), or as occurrences with gaps before
/// each (`[->]`) and also after the last (`[=]`).
struct CoverageStep {
    enum class Kind : std::uint8_t { Consecutive, Goto, Nonconsecutive };
    std::uint32_t set = 0;
    Kind kind = Kind::Consecutive;
    std::uint32_t min = 1, max = 1;
    bool operator==(const CoverageStep&) const = default;
};
/// A transition bin: alternatives of steps. Ignored and illegal sequences
/// are bounded and remove the counted sequences that contain them (19.5.5,
/// 19.5.6); an illegal one is also a run-time error.
struct CoverageTransition {
    enum class Role : std::uint8_t { Counted, Ignored, Illegal };
    Role role = Role::Counted;
    std::string name;
    std::uint32_t guard = UINT32_MAX;  ///< An index of CoverageSample::guards, or none.
    std::vector<std::vector<CoverageStep>> alternatives;
    bool operator==(const CoverageTransition&) const = default;
};
/// A `default` bin (19.5.1): one bin for the known values outside the
/// point's other bins, an array of such values, an illegal default, or
/// `default sequence` (19.5.2). Default bins do not enter coverage or
/// crosses.
struct CoverageDefault {
    enum class Kind : std::uint8_t { Bin, Array, Illegal, Sequence };
    Kind kind = Kind::Bin;
    std::string name;
    std::uint32_t guard = UINT32_MAX;
    /// Bin and Illegal: the values declared by the other bins. Array: the
    /// values of each bin.
    std::vector<std::vector<CoverageRange>> sets;
    bool operator==(const CoverageDefault&) const = default;
};

/// A bin of a cross (19.6.1): tuples of bins of its points, as boxes. A box
/// takes, for each point of the cross in order, the bins whose ordinals lie
/// in its inclusive ranges. An ignored bin removes its tuples from every bin
/// of the cross (19.6.2); an illegal one also makes a sample of them a
/// run-time error (19.6.3).
struct CoverageCrossBin {
    enum class Role : std::uint8_t { Counted, Ignored, Illegal };
    using Ranges = std::vector<std::pair<std::uint32_t, std::uint32_t>>;
    Role role = Role::Counted;
    std::string name;
    std::uint32_t guard = UINT32_MAX;  ///< An index of CoverageSample::guards, or none.
    std::vector<std::vector<Ranges>> boxes;
    bool operator==(const CoverageCrossBin&) const = default;
};

/// A regular coverpoint or a cross, in declaration order. A cross refers to
/// two or more earlier coverpoints. Without bins of its own it has one bin
/// per tuple of their bins, the first point most significant; with them,
/// its counted bins in order and then one bin per tuple that none of its
/// bins selects (ASSERTION_COVERAGE_SPEC, "Crosses of P5.5").
struct CoverageItem {
    /// The bins that enter coverage: a point's value bins, then its counted
    /// transition bins. Its default counters follow them.
    std::uint32_t bins = 0;
    std::uint32_t threshold = 1;
    std::uint32_t weight = 1;
    struct Cross {
        std::vector<std::uint32_t> points;
        std::vector<CoverageCrossBin> bins;
        bool operator==(const Cross&) const = default;
    };
    std::optional<Cross> cross;
    std::string label;
    std::array<std::uint32_t, 3> source{};
    std::uint32_t typeWeight = 1;
    /// The bins the kernel matches against the sampled value, which has
    /// this width and, when a range orders it (ordered()), this signedness.
    std::uint32_t width = 0;
    bool isSigned = false;
    std::vector<std::vector<CoverageRange>> sets;
    std::vector<CoverageTransition> transitions;
    std::vector<CoverageDefault> defaults;
    std::uint32_t guards = 0;
    bool operator==(const CoverageItem&) const = default;
    bool matchesValues() const { return !transitions.empty() || !defaults.empty(); }
    /// Whether some range of the item orders values by their numbers.
    bool ordered() const;
    std::uint32_t countedTransitions() const;
    std::uint32_t defaultCounters() const;
};

struct CoverageSample {
    // Bin ordinals of value bins are unique and ascending. The front
    // evaluates each source expression once per sampling event.
    std::span<const std::uint32_t> hits;
    bool enabled = true;
    /// For a point whose bins the kernel matches: the sampled value, its
    /// type, and one bit per bin guard.
    W4 value{};
    std::uint32_t width = 0;
    bool isSigned = false;
    std::span<const std::uint8_t> guards;
};

/// What a sample did: nothing invalid, and perhaps the name of an illegal
/// transition or default bin that it matched, which counts nothing.
struct CoverageOutcome {
    bool valid = true;
    const std::string* illegal = nullptr;
    std::size_t item = 0;  ///< The item whose illegal bin matched.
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
    /// The most tuples of a cross with bins of its own (ASSERTION_COVERAGE_SPEC,
    /// "Crosses of P5.5").
    static constexpr std::uint64_t kCrossTuples = std::uint64_t{1} << 20;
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
    CoverageOutcome sample(Handle, std::span<const CoverageSample>);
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
    /// The bins each tuple of a cross with bins of its own takes: `start`
    /// has one entry per tuple and one more, into `entries`, which hold a
    /// counter, or kIllegal and the index of an illegal bin of the cross.
    struct CrossTable {
        static constexpr std::uint32_t kIllegal = 0x80000000U;
        std::vector<std::uint32_t> start, entries;
        std::vector<std::uint32_t> guard;  ///< The guard of each counter.
    };
    struct Definition {
        std::optional<Declaration> declaration;
        Site site{};
        std::string name;
        std::uint64_t constructed = 0;
        std::vector<CoverageItem> items;
        std::vector<std::uint32_t> offsets;
        std::vector<CrossTable> crosses;  ///< One per item; empty unless needed.
    };
    static bool buildCrossTable(const CoverageItem::Cross& cross, std::uint32_t guards,
                                std::span<const CoverageItem> items, CrossTable& table);
    /// A live attempt of a transition: in step `step` of an alternative,
    /// after `count` occurrences, with its latest start and whether an
    /// attempt older than the current sample reaches it.
    struct Position {
        std::uint32_t alternative = 0, step = 0, count = 0;
        std::uint64_t start = 0;
        bool old = false;
    };
    /// The transitions of one point since the start or the last stop().
    struct PointState {
        bool previous = false;
        std::uint64_t index = 0;
        std::uint64_t excluded = 0;  ///< 1 + the latest start of an excluded match.
        std::vector<std::vector<Position>> live;
    };
    struct Instance {
        Type type;
        std::vector<std::uint64_t> counts;
        bool enabled = true;
        std::uint64_t ordinal = 0;
        std::vector<PointState> points;
    };
    struct Advance {
        bool completed = false;
        std::uint64_t start = 0;
        bool pending = false;
    };
    Advance advance(const CoverageTransition&, std::vector<Position>& live,
                    std::span<const std::uint8_t> sets, std::uint64_t index);
    std::vector<std::vector<std::uint32_t>> hitScratch_, defaultScratch_;
    std::vector<std::uint32_t> tupleScratch_;
    std::vector<std::uint8_t> setScratch_;
    std::vector<Advance> advanceScratch_;
    std::vector<Position> positionScratch_;
    std::optional<CoverageScore> mergedScore(const Definition&, std::uint32_t item) const;
    std::vector<Definition> types_;
    std::vector<Instance> instances_;
};

}  // namespace kirimasim::kernel
