// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "kirimasim/kernel/store.h"
#include "kirimasim/kernel/w4.h"

namespace kirimasim::kernel {

/// Bits of a slot that hold a part of a state (IEEE 1800-2023 40.4).
struct FsmPart {
    SlotId slot;
    std::uint32_t offset = 0;
    std::uint32_t width = 0;
};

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
/// Puts the ranges with known bounds first, in rising order of `width` bits,
/// joined where they touch or overlap; the others follow as they were.
void orderCoverageRanges(std::vector<CoverageRange>& ranges, unsigned width, bool isSigned);
/// Whether a sample of `width` bits lies in one of the ranges, which
/// orderCoverageRanges has ordered. Only an exact value with x or z matches a
/// sample with unknown bits.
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
/// point's other bins, an array of such values, an illegal default,
/// `default sequence` (19.5.2), or an illegal one, which has no counter
/// and makes a sample that would count it an error (19.5.6). Default bins
/// do not enter coverage or crosses.
struct CoverageDefault {
    enum class Kind : std::uint8_t { Bin, Array, Illegal, Sequence, IllegalSequence };
    Kind kind = Kind::Bin;
    std::string name;
    std::uint32_t guard = UINT32_MAX;
    /// Bin and Illegal: the values declared by the other bins. Array: the
    /// values of each bin.
    std::vector<std::vector<CoverageRange>> sets;
    bool operator==(const CoverageDefault&) const = default;
};

/// A value bin that the kernel matches against the sampled value: the bins
/// of a covergroup with constructor arguments, which each construction lays
/// out (ASSERTION_COVERAGE_SPEC, "Constructor arguments"). A counted bin
/// is the next value-bin counter; an illegal one makes a match an error.
struct CoverageValueBin {
    enum class Role : std::uint8_t { Counted, Illegal };
    Role role = Role::Counted;
    std::string name;
    std::uint32_t guard = UINT32_MAX;
    std::uint32_t set = 0;  ///< An index of CoverageItem::sets.
    bool operator==(const CoverageValueBin&) const = default;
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

/// The coverpoints and bins of a cross. It is declared outside
/// CoverageItem: a nested class with default member initializers is not
/// default constructible inside its enclosing class, and libstdc++ 13 fixes
/// that answer for std::optional<CoverageItem::Cross>, so emplace() fails.
struct CoverageCross {
    std::vector<std::uint32_t> points;
    std::vector<CoverageCrossBin> bins;
    /// cross_retain_auto_bins (19.7): false removes every automatic bin of a
    /// cross with bins of its own.
    bool retainAutomatic = true;
    bool operator==(const CoverageCross&) const = default;
};

/// The names of successive counters (19.5.1 to 19.5.3): the text for one
/// (`count` 0), or `text[n]` for `count` numbers from `first` on, or
/// `text[low:high]` with `size` numbers in each.
struct CoverageNames {
    std::string text;
    std::uint32_t count = 0;
    std::int64_t first = 0, size = 1;
    bool operator==(const CoverageNames&) const = default;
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
    using Cross = CoverageCross;
    std::optional<Cross> cross;
    std::string label;
    std::array<std::uint32_t, 3> source{};
    std::uint32_t typeWeight = 1;
    /// The bins the kernel matches against the sampled value, which has
    /// this width and, when a range orders it (ordered()), this signedness.
    std::uint32_t width = 0;
    bool isSigned = false;
    std::vector<std::vector<CoverageRange>> sets;
    std::vector<CoverageValueBin> values;
    std::vector<CoverageTransition> transitions;
    std::vector<CoverageDefault> defaults;
    std::uint32_t guards = 0;
    /// Whether the item is part of the coverage: not a point that a derived
    /// covergroup overrides and that only a cross still reads (19.4.1).
    bool counted = true;
    /// The names of a point's counted bins and then of its default counters,
    /// or of the counted bins that a cross declares; empty if not known.
    std::vector<CoverageNames> names;
    bool operator==(const CoverageItem&) const = default;
    bool matchesValues() const {
        return !values.empty() || !transitions.empty() || !defaults.empty();
    }
    std::uint32_t countedValues() const;
    /// Whether some range of the item orders values by their numbers.
    bool ordered() const;
    std::uint32_t countedTransitions() const;
    /// Whether every counter of the item has a name.
    bool named() const;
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

/// An option of 19.7 that an instance keeps for itself or an item.
enum class CoverageOption : std::uint8_t {
    Weight,
    Goal,
    AtLeast,
    AutoBinMax,
    CrossNumPrintMissing,
    CrossRetainAutoBins,
    DetectOverlap,
    PerInstance,
    GetInstCoverage,
    Name,
    Comment,
};
/// The option of a member of the `option` structure, by its name.
std::optional<CoverageOption> coverageOption(std::string_view name);

/// The values of an instance's options for the covergroup or one item.
/// The counters read at_least and weight (19.11); the others are kept.
struct CoverageOptions {
    std::int32_t weight = 1, goal = 100, atLeast = 1, autoBinMax = 64, crossNumPrintMissing = 0;
    std::int32_t crossRetainAutoBins = 1, detectOverlap = 0, perInstance = 0, getInstCoverage = 0;
    std::string name, comment;
    bool operator==(const CoverageOptions&) const = default;
    const std::int32_t* number(CoverageOption) const;
    std::int32_t* number(CoverageOption o) {
        return const_cast<std::int32_t*>(static_cast<const CoverageOptions&>(*this).number(o));
    }
    std::string* text(CoverageOption);
};

/// A type option of 19.7.1 that a declaration keeps for itself or an item.
enum class CoverageTypeOption : std::uint8_t {
    Weight,
    Goal,
    Comment,
    Strobe,
    MergeInstances,
    DistributeFirst,
};
std::optional<CoverageTypeOption> coverageTypeOption(std::string_view name);

struct CoverageScore {
    std::uint64_t covered = 0, total = 0;
    double percentage = 0;
};

/// A covergroup instance as a coverage file gives it.
struct LoadedCoverage {
    struct Item {
        std::uint32_t ordinal = 0;  ///< Its number among the items of the declaration.
        bool cross = false;
        std::string label;
        std::array<std::uint32_t, 3> source{};
        std::uint32_t bins = 0;
        CoverageOptions options;
        /// The hits and names of the bins and then of the default bins.
        std::vector<std::uint64_t> hits;
        std::vector<std::string> names;
    };
    std::array<std::uint64_t, 5> id{};
    std::string type;
    /// Those that the file gives; of the weight only whether it is 0.
    CoverageOptions options;
    std::vector<Item> items;  ///< In the order of their numbers.
};
/// Reads coverage files for $load_coverage_db (19.9). The program that writes
/// them gives the context one.
class CoverageFiles {
public:
    enum class Status : std::uint8_t { Read, Absent, Invalid };
    CoverageFiles() = default;
    CoverageFiles(const CoverageFiles&) = delete;
    CoverageFiles& operator=(const CoverageFiles&) = delete;
    virtual ~CoverageFiles() = default;
    /// The instances of the file, or for an invalid one what is wrong with it.
    virtual Status read(const std::string& name, std::vector<LoadedCoverage>& instances,
                        std::string& error) = 0;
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
        /// The instance's options: [0] the covergroup, [1 + i] item i.
        std::span<const CoverageOptions> options;
    };
    struct Declaration {
        std::uint32_t ordinal;
        std::uint32_t weight;
        bool merge = false;
        bool individual = false;
        std::uint32_t typeWeight = 1;  ///< The group's type_option.weight as declared.
    };
    std::optional<Type> define(std::vector<CoverageItem>, Site site = {}, std::string name = {},
                               std::optional<Declaration> declaration = {});
    std::size_t size() const { return instances_.size(); }
    std::optional<View> describe(Handle) const;
    /// The name of a counter of an item of the instance (19.5.1 to 19.5.3,
    /// 19.6); empty if its record does not have the names.
    std::string binName(Handle, std::uint32_t item, std::uint32_t counter) const;
    /// An instance that load() has made for this construction goes on from its
    /// counts, unless it has other bins: `dropped` says so.
    std::optional<Handle> construct(Type, bool* dropped = nullptr);
    /// Whether an instance of a coverage file is one of this definition.
    bool fits(Type, const LoadedCoverage&) const;
    /// A definition with the bins of a file, for a construction that lays out
    /// its own and has not run: `items` has all but the bins.
    std::optional<Type> defineLoaded(std::vector<CoverageItem> items, const LoadedCoverage&,
                                     std::optional<Declaration>);
    /// The instance of a file that the run has not constructed so far, without
    /// its counts; and the counts of a file for an instance, with saturation.
    std::optional<Handle> expect(Type, const LoadedCoverage&);
    bool load(Handle, const LoadedCoverage&);
    /// The definition of an instance.
    std::optional<Type> typeOf(Handle h) const {
        if (h == 0 || h > instances_.size()) return {};
        return instances_[h - 1].type;
    }
    bool enable(Handle, bool);
    std::optional<bool> enabled(Handle) const;
    /// start() and stop() of one point or cross of an instance (19.8). A
    /// stopped point is not sampled, so a cross of it does not count.
    bool enableItem(Handle, std::uint32_t item, bool);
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
    /// An option of an instance, for item `item` or, with UINT32_MAX, the
    /// covergroup (19.7). A write gives at_least and weight their effect on
    /// later queries; a negative weight or at_least is refused.
    std::optional<std::int32_t> option(Handle, std::uint32_t item, CoverageOption) const;
    const std::string* textOption(Handle, std::uint32_t item, CoverageOption) const;
    bool setOption(Handle, std::uint32_t item, CoverageOption, std::int32_t);
    bool setTextOption(Handle, std::uint32_t item, CoverageOption, std::string);
    /// A type option of a declaration (19.7.1): `declared` until written.
    std::int32_t typeOption(std::uint32_t declaration, std::uint32_t item, CoverageTypeOption,
                            std::int32_t declared) const;
    std::string typeTextOption(std::uint32_t declaration, std::uint32_t item, CoverageTypeOption,
                               const std::string& declared) const;
    bool setTypeOption(std::uint32_t declaration, std::uint32_t item, CoverageTypeOption,
                       std::int32_t);
    void setTypeTextOption(std::uint32_t declaration, std::uint32_t item, CoverageTypeOption,
                           std::string);
    /// $get_coverage (19.9, 19.11; ASSERTION_COVERAGE_SPEC, "Results of
    /// P5.5"): the type coverage of the declarations constructed so far,
    /// weighted by their group type weights.
    double overall() const;
    /// Statement and decision probes use verified indices, independent of covergroup handles.
    void resetCode(std::size_t points) {
        codeCounts_.assign(points, 0);
        unmeasured_.assign(points, false);
        stopped_.clear();
        toggleWords_.clear();
        expressions_.clear();
        fsms_.clear();
    }
    struct ExpressionTerm {
        bool constant;
        bool fourState;
        bool maySkip;
    };
    /// Bind verified postfix shapes once. Service 23 supplies two bits
    /// per term, starting with the low bits of the first word.
    bool bindExpression(std::string_view shape, std::span<const ExpressionTerm> terms,
                        std::uint32_t first);
    std::size_t expressionWords(std::uint32_t expression) const;
    bool hitExpression(std::uint32_t expression, std::span<const std::uint64_t> states);
    /// Only the kernel may update a toggle, once per completed slot.
    void bindToggle(const Store& store, SlotId slot, std::uint32_t first);
    bool hasToggles() const { return !toggleWords_.empty(); }
    void sampleToggles(const Store& store);
    /// Verified states are sorted unsigned, with the least significant word
    /// first; the parts of a state come with the most significant one first.
    void bindFsm(const Store& store, std::vector<FsmPart> parts, std::uint32_t first,
                 std::vector<std::vector<std::uint64_t>> states,
                 std::vector<std::pair<std::uint32_t, std::uint32_t>> arcs, bool other,
                 bool unknown);
    bool hasFsms() const { return !fsms_.empty(); }
    void sampleFsms(const Store& store);
    void markUnmeasured(std::size_t index) { unmeasured_[index] = true; }
    bool measured(std::size_t index) const {
        return index < codeCounts_.size() && !unmeasured_[index];
    }
    /// The one place that counts, and that knows of points that a design has
    /// stopped (40.3.2.1).
    void hitCode(std::size_t index) {
        if (stopped(index)) return;
        auto& count = codeCounts_[index];
        if (count != UINT64_MAX) ++count;
    }
    std::span<const std::uint64_t> codeCounts() const { return codeCounts_; }
    /// Stops counting at these points, or starts it again. What signals do
    /// meanwhile is followed: a machine enters no state by a start.
    void collectPoints(std::span<const std::uint32_t> points, bool on);
    /// Clears the counts and the values seen at these points, which ascend.
    void clearPoints(std::span<const std::uint32_t> points);
    /// Which values the bit of a toggle point has had while it counted: 1 for
    /// the value 0, 2 for the value 1, and 3 for both.
    unsigned valuesSeen(std::uint32_t point) const;
    /// Adds the count and the values of another run.
    void addPoint(std::uint32_t point, std::uint64_t count, unsigned values);
    /// The name $set_coverage_db_name gives the coverage file; empty for none.
    const std::string& database() const { return database_; }
    void setDatabase(std::string name) { database_ = std::move(name); }

private:
    // Start with all bits unknown. The first sample only establishes the baseline.
    struct ToggleWord {
        SlotId slot;
        std::uint32_t offset;
        std::uint32_t first;
        bool four;
        std::uint64_t valid;
        std::uint64_t a = 0, b = UINT64_MAX;
        std::uint64_t zeros = 0, ones = 0;  ///< The bits that have had these values.
    };
    std::vector<ToggleWord> toggleWords_;
    const ToggleWord* toggleWord(std::uint32_t point) const;
    bool stopped(std::size_t index) const { return index < stopped_.size() && stopped_[index]; }
    std::vector<bool> stopped_;  ///< Empty until a design stops something.
    struct Fsm {
        std::vector<FsmPart> parts;
        bool whole, four;  ///< One slot, which is read as it is; or a copy of the parts.
        std::uint32_t first;
        std::vector<std::vector<std::uint64_t>> states;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> arcs;
        bool other, unknown;
        std::vector<std::uint64_t> previous, value, copy;
        bool sampled = false;
        std::uint32_t last = UINT32_MAX;
    };
    std::vector<Fsm> fsms_;
    struct ExpressionNode {
        char op;
        std::uint32_t
            index;  // Term number or left operand. The right operand immediately precedes us.
        std::uint32_t first = UINT32_MAX;
        bool fourState = false, maySkip = false;
        std::uint8_t value = 0;
        bool skipped = false, masked = false;
    };
    struct Expression {
        std::vector<ExpressionNode> nodes;
        std::size_t words;
    };
    std::vector<Expression> expressions_;
    std::vector<std::uint64_t> codeCounts_;
    std::vector<bool> unmeasured_;
    /// The bins each tuple of a cross with bins of its own takes: `start`
    /// has one entry per tuple and one more, into `entries`, which hold a
    /// counter, or kIllegal and the index of an illegal bin of the cross.
    struct CrossTable {
        static constexpr std::uint32_t kIllegal = 0x80000000U;
        std::vector<std::uint32_t> start, entries;
        std::vector<std::uint32_t> guard;  ///< The guard of each counter.
        /// What each counter counts: first the counted bins of the cross's
        /// own that keep a tuple, by their order among the counted ones, and
        /// then the tuples of its automatic bins.
        std::vector<std::uint32_t> own, tuples;
    };
    struct Definition {
        std::optional<Declaration> declaration;
        Site site{};
        std::string name;
        std::uint64_t constructed = 0;
        /// The first definition of its declaration with the same bins; the
        /// instances of one class merge (19.11.3).
        Type bins = 0;
        std::vector<CoverageItem> items;
        std::vector<std::uint32_t> offsets;
        std::vector<CrossTable> crosses;  ///< One per item; empty unless needed.
        /// The names of the counters of each item, of a definition with the
        /// bins of a coverage file; else empty.
        std::vector<std::vector<std::string>> loadedNames{};
    };
    /// The name of a counter of an item (19.5.1 to 19.5.3, 19.6), or nothing
    /// if its record has none.
    static std::string binName(const Definition& type, std::size_t item, std::uint32_t counter);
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
        std::vector<CoverageOptions> options;  ///< [0] the covergroup, [1 + i] item i.
        std::vector<std::uint8_t> stopped;     ///< Items stopped by their own stop().
        std::string generatedName;             ///< option.name until one is given.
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
    /// A new instance, which has no place among the others yet.
    Instance make(Type) const;
    /// Whether two definitions have the same bins by number and name.
    static bool sameCatalog(const Definition&, const Definition&);
    std::optional<CoverageScore> mergedScore(const Instance& reference, std::uint32_t item) const;
    /// Whether type queries of the declaration merge its instances.
    bool merged(const Definition&) const;
    /// The type weight of item (the group for UINT32_MAX) of a declared type.
    std::int32_t typeWeight(const Definition&, std::uint32_t item) const;
    CoverageScore zeroDenominator(const Definition&, std::uint32_t item) const;
    std::vector<Definition> types_;
    std::map<std::uint32_t, std::uint64_t> declared_;  ///< Instances so far, by declaration.
    std::map<Site, std::uint64_t> constructedAt_;      ///< Instances so far, by site.
    /// The instances of coverage files that wait for their construction, by
    /// site and number.
    std::map<std::pair<Site, std::uint64_t>, Handle> expected_;
    /// Written type options, by declaration, item (UINT32_MAX: the group)
    /// and option.
    std::map<std::tuple<std::uint32_t, std::uint32_t, CoverageTypeOption>, std::int32_t>
        typeNumbers_;
    std::map<std::tuple<std::uint32_t, std::uint32_t, CoverageTypeOption>, std::string> typeTexts_;
    std::vector<Instance> instances_;
    std::string database_;
};

}  // namespace kirimasim::kernel
