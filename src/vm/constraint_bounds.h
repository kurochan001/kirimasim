// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Which values the variables of a constraint problem cannot have, found by
// counting with ranges in place of values. It is quick and one-sided: what it
// rules out no solution has, and what it leaves may have none either.
#pragma once

#include "constraint_problem.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace kirimasim::vm::detail {

/// The values of a width from lo upwards to hi, going from the highest value
/// on to 0 when lo is above hi: a range in signed order is one too.
struct ValueSpan {
    std::uint64_t lo = 0, hi = 0;
    friend bool operator==(const ValueSpan&, const ValueSpan&) = default;
};
bool contains(const ValueSpan& s, std::uint64_t value, std::uint32_t width);

/// A dist row's subject held by its item at `place`.
struct HeldItem {
    std::uint32_t node = 0;
    std::size_t place = 0;
};

/// The rows of a problem that read each variable, operands first.
class ConstraintReaders {
public:
    explicit ConstraintReaders(const ConstraintProblem& p);
    const std::vector<std::uint32_t>& of(std::uint32_t variable) const { return of_[variable]; }
    /// How many there are, and whether that was too many to list.
    std::size_t work() const { return work_; }
    bool tooMany() const { return work_ > kMost; }

private:
    static constexpr std::size_t kMost = 1'000'000;
    std::vector<std::vector<std::uint32_t>> of_;
    std::size_t work_ = 0;
};

/// The ranges of a problem's variables and rows. With too many readers they
/// are not counted, and everything stays possible.
class ConstraintBounds {
public:
    /// The variables have all their values at first. Both must outlive this.
    ConstraintBounds(const ConstraintProblem& p, const ConstraintReaders& readers);

    /// A variable in its own order: `lo` to `hi` are values ^ `flip`, which
    /// puts those of a signed variable in unsigned order.
    struct Keys {
        std::uint64_t lo = 0, hi = 0, flip = 0;
        std::uint64_t size() const { return hi - lo + 1; }  ///< 0 for 2^64.
    };
    const Keys& keys(std::uint32_t variable) const { return keys_[variable]; }

    /// What a row can be with these values of the variables.
    const ValueSpan& row(std::uint32_t node) const { return nodes_[node]; }

    /// Whether a value of the span may be part of a solution.
    bool possible(std::uint32_t variable, const ValueSpan& span);
    bool possible(const HeldItem& held) const;
    bool possible(std::uint32_t row) const;

    /// From now on these hold too.
    void restrict(std::uint32_t variable, const ValueSpan& span);
    void require(std::uint32_t row) { required_[row] = true; }
    void require(const HeldItem& held) { held_.push_back(held); }

    /// Takes values that are not possible from both ends of every variable;
    /// false when none is left.
    bool shrink();
    bool shrink(std::uint32_t variable);  ///< Only of this one.

private:
    enum class Truth : std::uint8_t { No, Yes, Open };
    Truth truth(std::uint32_t node) const;
    Truth within(const ConstraintNode& n, std::size_t from) const;
    Truth heldBy(const ConstraintNode& n, std::size_t place) const;
    ValueSpan operation(const ConstraintNode& n, std::uint32_t at) const;
    void count(std::uint32_t node);
    void set(std::uint32_t variable, const ValueSpan& span);
    bool open(std::span<const std::uint32_t> rows) const;

    const ConstraintProblem* p_;
    const ConstraintReaders* readers_;
    std::vector<Keys> keys_;
    std::vector<ValueSpan> variables_;
    std::vector<ValueSpan> nodes_;
    std::vector<std::uint64_t> lows_;  ///< The first value of each span.
    std::vector<bool> required_;       ///< The rows that have to hold.
    std::vector<HeldItem> held_;
};

}  // namespace kirimasim::vm::detail
