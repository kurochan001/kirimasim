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

#include "kirimasim/sir/coverage_cross.h"
#include "kirimasim/sir/design.h"

namespace kirimasim::sir {

/// Whether an instance keeps an argument of this type for its expressions:
/// an integral one of at most 64 bits or a real one.
inline bool coverageNumber(Type type) {
    return (isIntegral(type) && type.width <= 64) || type.kind == TypeKind::Real ||
           type.kind == TypeKind::ShortReal;
}

/// An untyped constructor begins with an item label. A typed constructor
/// has two leading constants; a flagged one adds the flags and the group's
/// type weight, and a type weight to each item.
struct CoverageConstructorLayout {
    explicit CoverageConstructorLayout(std::span<const Operand> operands)
        : name(operands.size() > 1 && !operands[1].namesScope() ? 2 : 1),
          typed(operands.size() > name + 1 && operands[name + 1].kind == Operand::Kind::Const),
          merged(typed && operands.size() > name + 3 &&
                 operands[name + 3].kind == Operand::Kind::Const),
          firstItem(name + (typed ? 3 : 1) + (merged ? 2 : 0)), itemSize(merged ? 10 : 9) {}
    std::size_t name;
    bool typed;
    bool merged;
    std::size_t firstItem;
    std::size_t itemSize;
};

/// A range of a coverage bin as a record spells it: inclusive bounds, a
/// wildcard pattern, or a value with x or z matched by case equality.
struct CoverageRangeOperands {
    enum class Kind : std::uint8_t { Range, Wildcard, Exact };
    Kind kind = Kind::Range;
    const Operand* low = nullptr;   ///< The bound, pattern or value.
    const Operand* high = nullptr;  ///< Only for a range.
};
using CoverageRangeList = std::vector<CoverageRangeOperands>;

/// The extension groups after an item's fixed fields (SIR_SPEC,
/// "Functional covergroup records in format 1"). Each starts with a text
/// operand that contains a space, so that it cannot be an item label.
struct CoverageItemGroups {
    struct Step {
        std::uint32_t set = 0, kind = 0, min = 1, max = 1;
    };
    enum class Role : std::uint8_t { Counted, Ignored, Illegal };
    struct Transition {
        Role role = Role::Counted;
        std::string name;
        std::uint32_t guard = UINT32_MAX;
        std::vector<std::vector<Step>> alternatives;
    };
    enum class DefaultKind : std::uint8_t { Bin, Array, Illegal, Sequence, IllegalSequence };
    struct Default {
        DefaultKind kind = DefaultKind::Bin;
        std::string name;
        std::uint32_t guard = UINT32_MAX;
        /// Bin and Illegal: one list, the values the point's other bins
        /// declare. Array: one list per bin.
        std::vector<CoverageRangeList> sets;
    };
    /// A bin of a cross: boxes of tuples, each with, for each point of the
    /// cross, inclusive ranges of the point's bin ordinals.
    struct CrossBin {
        Role role = Role::Counted;
        std::string name;
        std::uint32_t guard = UINT32_MAX;
        std::vector<std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>>> boxes;
    };
    /// A value bin that the kernel matches: a covergroup with constructor
    /// arguments has all its value bins so (counted, or illegal with a name).
    struct ValueBin {
        Role role = Role::Counted;
        std::string name;
        std::uint32_t guard = UINT32_MAX;
        std::uint32_t set = 0;
    };
    /// The names of successive counters (19.5.1 to 19.5.3): `text` for one,
    /// or, for `count` of them, `text[n]` with the numbers from `first` on,
    /// or `text[low:high]` with `size` numbers in each.
    struct Names {
        std::string text;
        std::uint32_t count = 0;  ///< 0: one counter, whose name is the text.
        std::int64_t first = 0, size = 1;
        std::uint32_t counters() const { return count ? count : 1; }
    };
    /// A value of a declaration that a construction lays out: values of the
    /// point's type, or operands whose values are as the source writes them,
    /// before the point takes them (19.5.7).
    struct DeclaredValue {
        enum class Kind : std::uint8_t {
            Held,            ///< `held`, which `front` has given the point's type.
            Value,           ///< The value `low`.
            Range,           ///< The values from `low` to `high`.
            Pattern,         ///< The values that the bits of `low` match (19.5.4).
            Elements,        ///< The elements of `low`, a queue or dynamic array.
            PatternElements  ///< The values that each of them matches.
        };
        Kind kind = Kind::Held;
        CoverageRangeOperands held;
        const Operand* low = nullptr;
        const Operand* high = nullptr;
        std::array<std::uint32_t, 3> source{};  ///< File, line and column; not of Held.
        bool ofElements() const { return kind >= Kind::Elements; }
    };
    /// An item of a transition: its values and its repetition, as those of
    /// Step but with operands for the numbers (19.5.2).
    struct DeclaredStep {
        std::uint32_t kind = 0;
        const Operand* min = nullptr;
        const Operand* max = nullptr;
        std::vector<DeclaredValue> values;
    };
    struct DeclaredBin {
        enum class Kind : std::uint8_t {
            Bins,
            Ignored,
            Illegal,
            Transitions,
            IgnoredTransitions,
            IllegalTransitions,
            Default,
            IllegalDefault,
            Sequence,
            IllegalSequence
        };
        enum class Form : std::uint8_t { One, Each, Shared };
        Kind kind = Kind::Bins;
        std::string name;
        std::uint32_t guard = UINT32_MAX;
        Form form = Form::One;
        const Operand* size = nullptr;  ///< Only of Shared.
        std::array<std::uint32_t, 3> source{};
        std::vector<DeclaredValue> values;
        /// Of values with a `with` clause: a queue or dynamic array with one
        /// bit for each member of `values`, which tells whether the clause
        /// keeps it (19.5.1.1).
        const Operand* kept = nullptr;
        std::vector<std::vector<DeclaredStep>> alternatives;  ///< Of transitions.
        bool isDefault() const { return kind >= Kind::Default; }
        bool isTransition() const { return kind >= Kind::Transitions && !isDefault(); }
    };
    /// The declarations of a point some of whose bins read values of the
    /// run: each construction lays them out (19.3, 19.5).
    struct Declared {
        const Operand* type = nullptr;  ///< A constant of the point's type.
        bool warnsOverlaps = false;     ///< option.detect_overlap (19.7).
        /// type_option.distribute_first: an array of a fixed size shares its
        /// values out before a `with` clause takes some away (19.7.1).
        bool distributesFirst = false;
        /// The constants of the point's enumeration, for the names.
        std::vector<std::pair<const Operand*, std::string>> constants;
        std::vector<DeclaredBin> bins;
    };
    std::optional<Declared> declared;
    /// A step of a select expression of a cross (19.6.1), in postfix order:
    /// it takes the sets of tuples of the steps before it, and leaves one.
    struct DeclaredSelect {
        enum class Op : std::uint8_t {
            All,       ///< Every tuple.
            Not,       ///< The tuples that the last set lacks.
            And,       ///< Those of both of the last two.
            Or,        ///< Those of either.
            Ordinals,  ///< Those with one of the bins `ordinals` of a point.
            Bins,      ///< Those with a bin that a declaration of the point made.
            With,      ///< Of the last set, those that a `with` clause keeps.
            Values     ///< Those of the value tuples `elements` (19.6.1.4).
        };
        Op op = Op::All;
        std::uint32_t point = 0;  ///< Its ordinal among the points of the cross.
        CrossRanges ordinals;
        std::uint32_t declaration = UINT32_MAX;  ///< One of `declared`, or all.
        /// Of Bins: only the bins that share a value with `values`.
        bool intersects = false;
        std::vector<DeclaredValue> values;
        /// Of With and Values: how many value tuples of a bin tuple are
        /// needed, or none for `$`, all of them.
        const Operand* need = nullptr;
        /// Of With: the points whose values the clause reads, and an array
        /// with one bit for each value tuple of `$coverage.tuples`.
        std::vector<std::uint32_t> reads;
        const Operand* kept = nullptr;
        /// Of Values: one queue or dynamic array for each point.
        std::vector<const Operand*> elements;
    };
    struct DeclaredCrossBin {
        Role role = Role::Counted;
        std::string name;
        std::array<std::uint32_t, 3> source{};
        std::uint32_t guard = UINT32_MAX;
        std::vector<DeclaredSelect> select;
    };
    /// All bins of a cross of its own, some of which depend on values that
    /// the construction reads.
    struct DeclaredCross {
        std::vector<const Operand*> types;  ///< Constants of the types of its points.
        std::vector<DeclaredCrossBin> bins;
    };
    std::optional<DeclaredCross> declaredCross;
    std::vector<CoverageRangeList> sets;
    std::vector<ValueBin> valueBins;
    std::vector<Transition> transitions;
    std::vector<Default> defaults;
    /// The points of a cross of more than two; empty for the two fixed fields.
    std::vector<std::uint32_t> crossPoints;
    std::vector<CrossBin> crossBins;
    /// cross_retain_auto_bins is false: a cross with bins of its own has
    /// no automatic bins (19.7).
    bool withoutAutomatic = false;
    /// A point that a derived covergroup overrides and that a cross of its
    /// base still reads: it is no part of the coverage (19.4.1).
    bool onlyInCrosses = false;
    /// For a point, of its counted bins and then its default counters; for a
    /// cross, of its counted bins of its own. Empty in a record without them.
    std::vector<Names> names;
    std::uint64_t named() const {
        std::uint64_t n = 0;
        for (const auto& run : names)
            n += run.counters();
        return n;
    }
    std::uint32_t guards = 0;  ///< One more than the largest guard index.
    std::uint32_t counted() const {
        std::uint32_t n = 0;
        for (const auto& t : transitions)
            n += t.role == Role::Counted;
        return n;
    }
    std::uint32_t defaultCounters() const {
        std::uint32_t n = 0;
        for (const auto& d : defaults)
            n += d.kind == DefaultKind::Array ? static_cast<std::uint32_t>(d.sets.size())
                 : d.kind == DefaultKind::Illegal || d.kind == DefaultKind::IllegalSequence ? 0
                                                                                            : 1;
        return n;
    }
    std::uint32_t countedValues() const {
        std::uint32_t n = 0;
        for (const auto& v : valueBins)
            n += v.role == Role::Counted;
        return n;
    }
    bool empty() const {
        return !declared && sets.empty() && valueBins.empty() && transitions.empty() &&
               defaults.empty() && crossPoints.empty() && crossBins.empty() && !declaredCross &&
               !withoutAutomatic;
    }
};

inline bool isCoverageGroupMarker(const Operand& op) {
    return op.kind == Operand::Kind::Text && op.text.find(' ') != std::string::npos;
}

/// Reads one range at ops[at], which has two operands: its bounds, or
/// `wildcard` or `exact` and a pattern or a value. They are constants.
inline std::optional<CoverageRangeOperands> parseCoverageRange(std::span<const Operand> ops,
                                                               std::size_t at) {
    if (at + 1 >= ops.size()) return {};
    const auto& left = ops[at];
    CoverageRangeOperands range;
    range.low = &ops[at + 1];
    if (left.kind == Operand::Kind::Text) {
        if (left.text == "wildcard")
            range.kind = CoverageRangeOperands::Kind::Wildcard;
        else if (left.text == "exact")
            range.kind = CoverageRangeOperands::Kind::Exact;
        else
            return {};
    } else {
        range.low = &left;
        range.high = &ops[at + 1];
    }
    if (range.low->kind != Operand::Kind::Const ||
        (range.high && range.high->kind != Operand::Kind::Const))
        return {};
    return range;
}

/// Reads a range list at ops[at]: a count, then for each range two operands.
/// `u32` reads an unsigned 32-bit constant operand. Returns the index after
/// the list, or nothing if it is malformed.
template <typename U32>
std::optional<std::size_t> parseCoverageRanges(std::span<const Operand> ops, std::size_t at,
                                               const U32& u32, bool allowEmpty,
                                               CoverageRangeList& out) {
    if (at >= ops.size()) return {};
    const auto count = u32(ops[at]);
    if (!count || (!*count && !allowEmpty) || *count > (ops.size() - at - 1) / 2) return {};
    ++at;
    for (std::uint32_t r = 0; r < *count; ++r, at += 2) {
        const auto range = parseCoverageRange(ops, at);
        if (!range) return {};
        out.push_back(*range);
    }
    return at;
}

/// Reads the names of an item's counters at ops[at]: a count of runs, and
/// for each its text and a count, followed, unless that is 0, by the first
/// number and how many each counter has. Returns the index after them.
template <typename U32, typename S64>
std::optional<std::size_t> parseCoverageNames(std::span<const Operand> ops, std::size_t at,
                                              const U32& u32, const S64& s64,
                                              std::vector<CoverageItemGroups::Names>& out) {
    if (at >= ops.size()) return {};
    const auto runs = u32(ops[at++]);
    if (!runs || !*runs || *runs > (ops.size() - at) / 2) return {};
    for (std::uint32_t r = 0; r < *runs; ++r) {
        if (ops.size() - at < 2 || ops[at].kind != Operand::Kind::Text || ops[at].text.empty())
            return {};
        auto& run = out.emplace_back();
        run.text = ops[at++].text;
        const auto count = u32(ops[at++]);
        if (!count) return {};
        run.count = *count;
        if (!run.count) continue;
        if (ops.size() - at < 2) return {};
        const auto first = s64(ops[at++]), size = s64(ops[at++]);
        // The last number of the run is one of 64 bits too.
        if (!first || !size || *size < 1 || *size > (INT64_MAX - 1) / run.count ||
            *first > INT64_MAX - *size * run.count)
            return {};
        run.first = *first;
        run.size = *size;
    }
    return at;
}

/// Reads the parts of the declarations of bins, each at ops[at], which moves
/// on; false or nothing for what is no such part.
template <typename U32> struct CoverageDeclarationReader {
    using Value = CoverageItemGroups::DeclaredValue;
    std::span<const Operand> ops;
    std::size_t& at;
    const U32& u32;

    std::optional<std::uint32_t> number() {
        if (at >= ops.size()) return {};
        return u32(ops[at++]);
    }
    bool text(std::string& into) {
        if (at >= ops.size() || ops[at].kind != Operand::Kind::Text || ops[at].text.empty())
            return false;
        into = ops[at++].text;
        return true;
    }
    bool place(std::array<std::uint32_t, 3>& into) {
        for (auto& n : into) {
            const auto read = number();
            if (!read) return false;
            n = *read;
        }
        return into[1] != 0 && into[2] != 0;
    }
    /// An operand with a value: a constant or a temporary.
    bool operand(const Operand*& into) {
        if (at >= ops.size() ||
            (ops[at].kind != Operand::Kind::Const && ops[at].kind != Operand::Kind::Temp))
            return false;
        into = &ops[at++];
        return true;
    }
    /// The type of the point, as a constant of it.
    bool type(const Operand*& into) {
        if (at >= ops.size() || ops[at].kind != Operand::Kind::Const) return false;
        into = &ops[at++];
        return true;
    }
    /// A number of values and the values.
    bool values(std::vector<Value>& into) {
        const auto count = number();
        if (!count || *count > (ops.size() - at) / 2) return false;
        for (std::uint32_t v = 0; v < *count; ++v) {
            auto& value = into.emplace_back();
            if (at >= ops.size()) return false;
            const auto word = ops[at].kind == Operand::Kind::Text ? std::string_view(ops[at].text)
                                                                  : std::string_view{};
            value.kind = word == "value"              ? Value::Kind::Value
                         : word == "range"            ? Value::Kind::Range
                         : word == "pattern"          ? Value::Kind::Pattern
                         : word == "elements"         ? Value::Kind::Elements
                         : word == "pattern elements" ? Value::Kind::PatternElements
                                                      : Value::Kind::Held;
            if (value.kind == Value::Kind::Held) {
                const auto held = parseCoverageRange(ops, at);
                if (!held) return false;
                value.held = *held;
                at += 2;
                continue;
            }
            ++at;
            if (!place(value.source) || !operand(value.low) ||
                (value.kind == Value::Kind::Range && !operand(value.high)))
                return false;
        }
        return true;
    }
};

/// The operands of `$coverage.members`, whose result is a queue of the values
/// that a point holds of those of a declaration, in order and with repeats:
/// a constant of the point's type and the values.
struct CoverageMembers {
    const Operand* type = nullptr;
    std::vector<CoverageItemGroups::DeclaredValue> values;
};
template <typename U32>
std::optional<CoverageMembers> parseCoverageMembers(std::span<const Operand> ops, const U32& u32) {
    std::size_t at = 1;
    CoverageDeclarationReader<U32> reader{ops, at, u32};
    CoverageMembers out;
    if (!reader.type(out.type) || !reader.values(out.values) || at != ops.size()) return {};
    return out;
}

/// Reads the declarations that a construction lays out, at ops[at]: the
/// point's type, the options of the point and of its covergroup, the constants
/// of its enumeration, and the declarations. `guard` reads the index of a guard at
/// the position that it moves on. Returns the index after them.
template <typename U32, typename Guard>
std::optional<std::size_t> parseDeclaredBins(std::span<const Operand> ops, std::size_t& at,
                                             const U32& u32, const Guard& guard,
                                             CoverageItemGroups::Declared& out) {
    using Bin = CoverageItemGroups::DeclaredBin;
    using Step = CoverageItemGroups::DeclaredStep;
    static constexpr std::array<std::string_view, 10> kinds{"bins",
                                                            "ignore_bins",
                                                            "illegal_bins",
                                                            "transitions",
                                                            "ignored transitions",
                                                            "illegal transitions",
                                                            "default",
                                                            "illegal default",
                                                            "default sequence",
                                                            "illegal default sequence"};
    CoverageDeclarationReader<U32> reader{ops, at, u32};
    // Only bins without a repetition of open length may be an array, or be
    // ignored or illegal (19.5.2, 19.5.5, 19.5.6).
    const auto alternativesOf = [&](Bin& bin) {
        const auto count = reader.number();
        if (!count || *count == 0 || *count > ops.size() - at) return false;
        const bool bounded = bin.kind != Bin::Kind::Transitions || bin.form != Bin::Form::One;
        for (std::uint32_t a = 0; a < *count; ++a) {
            const auto steps = reader.number();
            if (!steps || *steps == 0 || *steps > ops.size() - at) return false;
            auto& alternative = bin.alternatives.emplace_back();
            for (std::uint32_t s = 0; s < *steps; ++s) {
                Step& step = alternative.emplace_back();
                const auto kind = reader.number();
                if (!kind || *kind > (bounded ? 0U : 2U)) return false;
                step.kind = *kind;
                if (!reader.operand(step.min) || !reader.operand(step.max) ||
                    !reader.values(step.values))
                    return false;
            }
        }
        return true;
    };
    if (!reader.type(out.type)) return {};
    const auto options = reader.number(), constants = reader.number();
    if (!options || *options > 3 || !constants || *constants > (ops.size() - at) / 2) return {};
    out.warnsOverlaps = (*options & 1) != 0;
    out.distributesFirst = (*options & 2) != 0;
    for (std::uint32_t k = 0; k < *constants; ++k) {
        auto& [value, name] = out.constants.emplace_back();
        if (at >= ops.size() || ops[at].kind != Operand::Kind::Const) return {};
        value = &ops[at++];
        if (!reader.text(name)) return {};
    }
    const auto count = reader.number();
    if (!count || *count == 0 || *count > ops.size() - at) return {};
    for (std::uint32_t b = 0; b < *count; ++b) {
        auto& bin = out.bins.emplace_back();
        std::string kind;
        if (!reader.text(kind)) return {};
        const auto known = std::ranges::find(kinds, kind);
        if (known == kinds.end() || !reader.text(bin.name)) return {};
        bin.kind = static_cast<Bin::Kind>(known - kinds.begin());
        if (!reader.place(bin.source) || !guard(bin.guard)) return {};
        // Only counted bins may be an array (19.5.1), and one of transitions has
        // no size (19.5.2).
        const auto form = reader.number();
        const std::uint32_t forms = bin.kind == Bin::Kind::Bins || bin.kind == Bin::Kind::Default
                                        ? 2
                                    : bin.kind == Bin::Kind::Transitions ? 1
                                                                         : 0;
        if (!form || *form > forms) return {};
        bin.form = static_cast<Bin::Form>(*form);
        if (bin.form == Bin::Form::Shared && !reader.operand(bin.size)) return {};
        if (bin.isDefault()) continue;
        if (bin.isTransition()) {
            if (!alternativesOf(bin)) return {};
            continue;
        }
        if (!reader.values(bin.values)) return {};
        const auto selects = reader.number();
        if (!selects || *selects > 1 || (*selects && !reader.operand(bin.kept))) return {};
    }
    return at;
}

/// Reads the steps of a select expression over a cross of `points` points.
template <typename U32>
bool parseCrossSelect(CoverageDeclarationReader<U32>& reader, std::size_t points,
                      std::vector<CoverageItemGroups::DeclaredSelect>& out) {
    using Op = CoverageItemGroups::DeclaredSelect::Op;
    static constexpr std::array<std::string_view, 8> names{"all",      "not",  "and",  "or",
                                                           "ordinals", "bins", "with", "values"};
    const auto left = [&] { return reader.ops.size() - reader.at; };
    const auto pointOf = [&](std::uint32_t& into) {
        const auto point = reader.number();
        if (!point || *point >= points) return false;
        into = *point;
        return true;
    };
    const auto needOf = [&](const Operand*& into) {
        const auto given = reader.number();
        return given && *given <= 1 && (*given == 0 || reader.operand(into));
    };
    const auto length = reader.number();
    if (!length || *length > left()) return false;
    std::size_t sets = 0;
    for (std::uint32_t n = 0; n < *length; ++n) {
        auto& step = out.emplace_back();
        std::string word;
        if (!reader.text(word)) return false;
        const auto known = std::ranges::find(names, word);
        if (known == names.end()) return false;
        step.op = static_cast<Op>(known - names.begin());
        const std::size_t takes = step.op == Op::Not || step.op == Op::With ? 1
                                  : step.op == Op::And || step.op == Op::Or ? 2
                                                                            : 0;
        if (sets < takes) return false;
        sets += 1 - takes;
        if (step.op == Op::Ordinals) {
            const auto ranges = pointOf(step.point) ? reader.number() : std::nullopt;
            if (!ranges || *ranges > left() / 2) return false;
            for (std::uint32_t r = 0; r < *ranges; ++r) {
                const auto low = reader.number(), high = reader.number();
                if (!low || !high || *low > *high) return false;
                step.ordinals.emplace_back(*low, *high);
            }
        } else if (step.op == Op::Bins) {
            if (!pointOf(step.point)) return false;
            const auto declaration = reader.number(), intersects = reader.number();
            if (!declaration || !intersects || *intersects > 1) return false;
            step.declaration = *declaration;
            step.intersects = *intersects != 0;
            if (step.intersects && !reader.values(step.values)) return false;
        } else if (step.op == Op::With) {
            const auto count = reader.number();
            if (!count || *count > points) return false;
            for (std::uint32_t k = 0; k < *count; ++k)
                if (!pointOf(step.reads.emplace_back()) ||
                    (k > 0 && step.reads[k] <= step.reads[k - 1]))
                    return false;
            if (!needOf(step.need) || !reader.operand(step.kept)) return false;
        } else if (step.op == Op::Values) {
            if (!needOf(step.need)) return false;
            for (std::size_t k = 0; k < points; ++k)
                if (!reader.operand(step.elements.emplace_back())) return false;
        }
    }
    return sets == 1;
}

/// Reads the bins of a cross of `points` points that a construction lays out,
/// at ops[at]: the types of the points and the declarations. `guard` is as for
/// parseDeclaredBins.
template <typename U32, typename Guard>
bool parseDeclaredCross(std::span<const Operand> ops, std::size_t& at, const U32& u32,
                        const Guard& guard, std::size_t points,
                        CoverageItemGroups::DeclaredCross& out) {
    static constexpr std::array<std::string_view, 3> roles{"cross bin", "ignored cross",
                                                           "illegal cross"};
    CoverageDeclarationReader<U32> reader{ops, at, u32};
    for (std::size_t k = 0; k < points; ++k)
        if (!reader.type(out.types.emplace_back())) return false;
    const auto count = reader.number();
    if (!count || *count == 0 || *count > ops.size() - at) return false;
    for (std::uint32_t b = 0; b < *count; ++b) {
        auto& bin = out.bins.emplace_back();
        std::string word;
        if (!reader.text(word)) return false;
        const auto role = std::ranges::find(roles, word);
        if (role == roles.end() || !reader.text(bin.name)) return false;
        bin.role = static_cast<CoverageItemGroups::Role>(role - roles.begin());
        if (!reader.place(bin.source) || !guard(bin.guard) ||
            !parseCrossSelect(reader, points, bin.select))
            return false;
    }
    return true;
}

/// Reads the extension groups at ops[at]. Returns the index of the next
/// item label or the end, or nothing with `why` set.
template <typename U32, typename S64>
std::optional<std::size_t> parseCoverageItemGroups(std::span<const Operand> ops, std::size_t at,
                                                   const U32& u32, const S64& s64,
                                                   CoverageItemGroups& out, const char*& why) {
    using Role = CoverageItemGroups::Role;
    using DefaultKind = CoverageItemGroups::DefaultKind;
    std::uint32_t largestGuard = 0;
    bool anyGuard = false;
    std::optional<std::uint32_t> given;
    std::vector<bool> used;
    const auto guard = [&](std::uint32_t& into) {
        if (at >= ops.size()) return false;
        const auto g = u32(ops[at++]);
        if (!g) return false;
        into = *g;
        if (*g != UINT32_MAX) {
            if (*g > 4096) return false;
            if (used.size() <= *g) used.resize(*g + 1);
            used[*g] = true;
            anyGuard = true;
            largestGuard = std::max(largestGuard, *g);
        }
        return true;
    };
    const auto number = [&]() -> std::optional<std::uint32_t> {
        if (at >= ops.size()) return {};
        return u32(ops[at++]);
    };
    const auto ranges = [&](CoverageRangeList& list, bool allowEmpty) {
        const auto end = parseCoverageRanges(ops, at, u32, allowEmpty, list);
        if (end) at = *end;
        return end.has_value();
    };
    const auto alternatives = [&](CoverageItemGroups::Transition& t) {
        const auto count = number();
        if (!count || !*count || *count > ops.size()) return false;
        for (std::uint32_t a = 0; a < *count; ++a) {
            const auto steps = number();
            if (!steps || !*steps || *steps > (ops.size() - at) / 4) return false;
            auto& alternative = t.alternatives.emplace_back();
            for (std::uint32_t s = 0; s < *steps; ++s) {
                CoverageItemGroups::Step step;
                const auto set = number(), kind = number(), min = number(), max = number();
                if (!set || !kind || !min || !max || *kind > 2 || !*min || *min > *max)
                    return false;
                step = {*set, *kind, *min, *max};
                alternative.push_back(step);
            }
        }
        return true;
    };
    while (at < ops.size() && isCoverageGroupMarker(ops[at])) {
        const auto marker = std::string_view(ops[at++].text);
        bool ok = true;
        if (marker == "declared bins") {
            // Clang 19 with libstdc++ 13 finds no default constructor here.
            ok = !out.declared &&
                 parseDeclaredBins(ops, at, u32, guard,
                                   out.declared.emplace(CoverageItemGroups::Declared{}));
        } else if (marker == "transition set") {
            ok = ranges(out.sets.emplace_back(), false);
        } else if (marker == "value bin" || marker == "illegal bin") {
            auto& v = out.valueBins.emplace_back();
            v.role = marker == "value bin" ? Role::Counted : Role::Illegal;
            if (v.role == Role::Illegal) {
                ok =
                    at < ops.size() && ops[at].kind == Operand::Kind::Text && !ops[at].text.empty();
                if (ok) v.name = ops[at++].text;
            }
            const auto set = ok && guard(v.guard) ? number() : std::nullopt;
            ok = set && *set < out.sets.size();
            if (ok) v.set = *set;
        } else if (marker == "transition bin" || marker == "ignored transition" ||
                   marker == "illegal transition") {
            auto& t = out.transitions.emplace_back();
            t.role = marker == "transition bin"       ? Role::Counted
                     : marker == "ignored transition" ? Role::Ignored
                                                      : Role::Illegal;
            if (t.role == Role::Illegal) {
                ok =
                    at < ops.size() && ops[at].kind == Operand::Kind::Text && !ops[at].text.empty();
                if (ok) t.name = ops[at++].text;
            }
            ok = ok && (t.role == Role::Ignored || guard(t.guard)) && alternatives(t);
            for (const auto& alternative : t.alternatives)
                for (const auto& step : alternative)
                    // Excluded sequences are bounded (19.5.5, 19.5.6).
                    ok = ok && step.set < out.sets.size() &&
                         (t.role == Role::Counted || step.kind == 0);
        } else if (marker == "default bin" || marker == "illegal default") {
            auto& d = out.defaults.emplace_back();
            d.kind = marker == "default bin" ? DefaultKind::Bin : DefaultKind::Illegal;
            if (d.kind == DefaultKind::Illegal) {
                ok =
                    at < ops.size() && ops[at].kind == Operand::Kind::Text && !ops[at].text.empty();
                if (ok) d.name = ops[at++].text;
            }
            ok = ok && guard(d.guard) && ranges(d.sets.emplace_back(), true);
        } else if (marker == "default bins") {
            auto& d = out.defaults.emplace_back();
            d.kind = DefaultKind::Array;
            ok = guard(d.guard);
            const auto count = ok ? number().value_or(0) : 0;
            ok = ok && count != 0 && count <= ops.size();
            for (std::uint32_t b = 0; ok && b < count; ++b)
                ok = ranges(d.sets.emplace_back(), false);
        } else if (marker == "default sequence") {
            auto& d = out.defaults.emplace_back();
            d.kind = DefaultKind::Sequence;
            ok = guard(d.guard);
        } else if (marker == "illegal default sequence") {
            auto& d = out.defaults.emplace_back();
            d.kind = DefaultKind::IllegalSequence;
            ok = at < ops.size() && ops[at].kind == Operand::Kind::Text && !ops[at].text.empty();
            if (ok) d.name = ops[at++].text;
            ok = ok && guard(d.guard);
        } else if (marker == "bin guards") {
            // The guards of the declaration, of which bins without a value,
            // which have no record, may have some.
            const auto count = number();
            ok = !given && count && *count != 0 && *count <= 4097;
            given = count;
        } else if (marker == "cross points") {
            const auto count = number().value_or(0);
            ok = out.crossPoints.empty() && out.crossBins.empty() && !out.declaredCross &&
                 count > 2 && count <= 64 && count <= ops.size() - at;
            for (std::uint32_t k = 0; ok && k < count; ++k) {
                const auto point = number();
                ok = point.has_value();
                if (ok) out.crossPoints.push_back(*point);
            }
        } else if (marker == "declared cross") {
            ok = !out.declaredCross && out.crossBins.empty() &&
                 parseDeclaredCross(ops, at, u32, guard,
                                    out.crossPoints.empty() ? 2 : out.crossPoints.size(),
                                    out.declaredCross.emplace());
        } else if (marker == "without automatic cross bins") {
            ok = !out.withoutAutomatic;
            out.withoutAutomatic = true;
        } else if (marker == "only in crosses") {
            ok = !out.onlyInCrosses;
            out.onlyInCrosses = true;
        } else if (marker == "bin names") {
            const auto end =
                out.names.empty() ? parseCoverageNames(ops, at, u32, s64, out.names) : std::nullopt;
            ok = end.has_value();
            if (ok) at = *end;
        } else if (marker == "cross bin" || marker == "ignored cross" ||
                   marker == "illegal cross") {
            auto& b = out.crossBins.emplace_back();
            b.role = marker == "cross bin"       ? Role::Counted
                     : marker == "ignored cross" ? Role::Ignored
                                                 : Role::Illegal;
            ok = !out.declaredCross;
            if (ok && b.role == Role::Illegal) {
                ok =
                    at < ops.size() && ops[at].kind == Operand::Kind::Text && !ops[at].text.empty();
                if (ok) b.name = ops[at++].text;
            }
            ok = ok && (b.role == Role::Ignored || guard(b.guard));
            const std::size_t arity = out.crossPoints.empty() ? 2 : out.crossPoints.size();
            const auto boxes = ok ? number().value_or(UINT32_MAX) : UINT32_MAX;
            ok = ok && boxes <= ops.size() - at;
            for (std::uint32_t x = 0; ok && x < boxes; ++x) {
                auto& box = b.boxes.emplace_back(arity);
                for (auto& list : box) {
                    const auto ranges = number().value_or(UINT32_MAX);
                    ok = ok && ranges <= (ops.size() - at) / 2;
                    for (std::uint32_t r = 0; ok && r < ranges; ++r) {
                        const auto lo = number(), hi = number();
                        ok = lo && hi && *lo <= *hi;
                        if (ok) list.emplace_back(*lo, *hi);
                    }
                }
            }
        } else {
            ok = false;
        }
        if (!ok) {
            why = "invalid coverage bin group";
            return {};
        }
    }
    out.guards = anyGuard ? largestGuard + 1 : 0;
    if (given) {
        if (*given < out.guards) {
            why = "a coverage bin guard index is not below the count of guards";
            return {};
        }
        out.guards = *given;
        return at;
    }
    for (std::uint32_t g = 0; g < out.guards; ++g)
        if (!used[g]) {
            why = "coverage bin guard indices must be dense";
            return {};
        }
    return at;
}

/// An item of a constructor record: the index of its label and its groups.
struct CoverageItemRecord {
    std::size_t at = 0;
    CoverageItemGroups groups;
};

/// Reads the records of items from ops[at] to the end, which start with
/// `itemSize` fixed fields.
template <typename U32, typename S64>
std::optional<std::vector<CoverageItemRecord>>
parseCoverageRecords(std::span<const Operand> ops, std::size_t at, std::size_t itemSize,
                     const U32& u32, const S64& s64, const char*& why) {
    std::vector<CoverageItemRecord> items;
    while (at < ops.size()) {
        if (ops.size() - at < itemSize || ops[at].kind != Operand::Kind::Text ||
            isCoverageGroupMarker(ops[at])) {
            why = "coverage definition needs a group name and whole item records";
            return {};
        }
        auto& item = items.emplace_back();
        item.at = at;
        const auto end = parseCoverageItemGroups(ops, at + itemSize, u32, s64, item.groups, why);
        if (!end) return {};
        at = *end;
    }
    return items;
}

/// Splits a constructor record into items. Returns nothing with `why` set
/// if an item is truncated or a group is malformed. `u32` and `s64` read a
/// constant operand of these types.
template <typename U32, typename S64>
std::optional<std::vector<CoverageItemRecord>>
parseCoverageItems(std::span<const Operand> ops, const CoverageConstructorLayout& layout,
                   const U32& u32, const S64& s64, const char*& why) {
    auto items = parseCoverageRecords(ops, layout.firstItem, layout.itemSize, u32, s64, why);
    // Only a constructor that names its declaration may have none (19.11).
    if (items && items->empty() && !layout.typed) {
        why = "coverage definition needs a group name and whole item records";
        return {};
    }
    return items;
}

/// The operands of `$coverage.tuples`: the points of a cross as records of
/// 9 fields, and a select expression over it. Its result has the values of
/// the points `reads` for each value tuple of each bin tuple that the
/// expression selects, or one element for each of those if it is empty.
struct CoverageTuples {
    std::vector<const Operand*> types;
    std::vector<std::uint32_t> reads;
    std::vector<CoverageItemGroups::DeclaredSelect> select;
    std::vector<CoverageItemRecord> points;
};
template <typename U32, typename S64>
std::optional<CoverageTuples> parseCoverageTuples(std::span<const Operand> ops, const U32& u32,
                                                  const S64& s64) {
    std::size_t at = 1;
    CoverageDeclarationReader<U32> reader{ops, at, u32};
    CoverageTuples out;
    const auto points = reader.number();
    if (!points || *points < 2 || *points > 64) return {};
    for (std::uint32_t k = 0; k < *points; ++k)
        if (!reader.type(out.types.emplace_back())) return {};
    const auto reads = reader.number();
    if (!reads || *reads > *points) return {};
    for (std::uint32_t k = 0; k < *reads; ++k) {
        const auto point = reader.number();
        if (!point || *point >= *points || (k > 0 && *point <= out.reads.back())) return {};
        out.reads.push_back(*point);
    }
    if (!parseCrossSelect(reader, *points, out.select)) return {};
    const char* why = nullptr;
    auto records = parseCoverageRecords(ops, at, 9, u32, s64, why);
    if (!records || records->size() != *points) return {};
    out.points = std::move(*records);
    return out;
}

}  // namespace kirimasim::sir
