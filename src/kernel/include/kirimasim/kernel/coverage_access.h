// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/kernel/coverage.h"
#include "kirimasim/kernel/store.h"

namespace kirimasim::kernel {

/// The coverage that a design controls and reads while it runs (IEEE
/// 1800-2023 40.3; ASSERTION_COVERAGE_SPEC, "The coverage functions"): which
/// code points of which instance are the coverable items of each type. The
/// counts stay in Coverage.
class CoverageAccess {
public:
    enum class Type : std::uint8_t { Assertion, FsmState, Statement, Toggle };
    static constexpr std::size_t kTypes = 4;
    /// The values of 40.3.1.
    static constexpr std::int32_t kOverflow = -2, kError = -1, kNoCoverage = 0, kOk = 1,
                                  kPartial = 2;
    static constexpr std::uint32_t kNoScope = UINT32_MAX;
    /// What a scope argument names: `$root` (neither), an instance, or a name.
    struct Target {
        std::uint32_t scope = kNoScope;
        std::optional<std::string_view> name;
    };
    /// What identifies a point of the design in a saved file, without tabs
    /// and line ends.
    using Identify = std::string (*)(const void* design, std::uint32_t point);

    CoverageAccess(Coverage& coverage, const Store& store, Identify identify, const void* design)
        : coverage_(coverage), store_(store), identify_(identify), design_(design) {}

    /// The scopes in the order of the design, each after its parent. One
    /// outside the hierarchy of `$root` is a package; one that is not
    /// selected has no points, whatever it holds.
    void addScope(std::string path, std::uint32_t parent, bool package, bool selected);
    void addDefinition(std::string name, std::vector<std::uint32_t> scopes);
    /// A counted point; `item` says that a coverable item begins with it.
    void addPoint(Type type, std::uint32_t scope, std::uint32_t point, bool item);
    /// The scope holds a signal of this type that has no counts.
    void addUnmeasured(Type type, std::uint32_t scope);

    /// The bits of a signal of the scope: the point for the rises of the
    /// lowest one, then two for each bit.
    void addSignal(SlotId slot, std::uint32_t scope, std::uint32_t first);

    std::int32_t control(std::int32_t control, std::int32_t type, std::int32_t extent, Target);
    std::int32_t maximum(std::int32_t type, std::int32_t extent, Target) const;
    std::int32_t covered(std::int32_t type, std::int32_t extent, Target);
    std::int32_t save(std::int32_t type, std::string_view name);
    std::int32_t merge(std::int32_t type, std::string_view name);

    // What VPI asks of one object (40.5).
    std::optional<std::uint32_t> scopeNamed(std::string_view path) const;
    /// The point of the lowest bit of a signal declared in this scope, or in
    /// a block of it that is no scope here.
    std::optional<std::uint32_t> signal(SlotId slot, std::string_view scope) const;
    /// The control of some points alone, which are all of this type.
    std::int32_t controlPoints(std::int32_t control, std::vector<std::uint32_t> points);
    std::uint64_t times(std::uint32_t point) const { return coverage_.codeCounts()[point]; }
    bool bothValues(std::uint32_t point) const { return coverage_.valuesSeen(point) == 3; }
    /// The values that the signals have now count too (question 3 of the proposal).
    void sample();

private:
    struct Rows {
        std::vector<std::uint32_t> points;
        std::vector<std::uint32_t> items;  ///< The first points of the coverable items.
        bool unmeasured = false;
    };
    struct Scope {
        std::string path;
        std::uint32_t parent = kNoScope;
        bool package = false;
        bool selected = true;
        std::array<Rows, kTypes> rows;
    };
    struct Selection {
        Type type{};
        std::vector<std::uint32_t> scopes;
    };
    std::optional<Selection> select(std::int32_t type, std::int32_t extent, Target) const;
    std::int32_t availability(const Selection&) const;
    void apply(std::int32_t control, std::vector<std::uint32_t>& points);
    bool isCovered(Type type, std::uint32_t item) const;
    const Rows& rows(const Selection& s, std::uint32_t scope) const {
        return scopes_[scope].rows[static_cast<std::size_t>(s.type)];
    }

    Coverage& coverage_;
    const Store& store_;
    Identify identify_;
    const void* design_;
    std::vector<Scope> scopes_;
    std::map<std::string, std::vector<std::uint32_t>, std::less<>> definitions_;
    struct Signal {
        std::uint32_t scope, first;
    };
    std::map<std::uint32_t, std::vector<Signal>> signals_;  ///< By slot.
    /// The files that this run has started, which later saves add to.
    std::set<std::string, std::less<>> saved_;
};

}  // namespace kirimasim::kernel
