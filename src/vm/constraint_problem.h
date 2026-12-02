// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The problem of one randomize() call, with the rows of its constraint sets
// bound (SIR_SPEC.md 5.11; RANDOMIZE_SPEC.md): every value of the state
// taken, every random variable a number, so it is evaluated without the
// objects. The choice of values (UNSPECIFIED_BEHAVIOR.md K7) draws from a
// kirimasim generator only, so it depends on the constraints and the seed.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "kirimasim/kernel/urandom.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/solver_adapter/bitvector.h"

namespace kirimasim::vm::detail {

/// One node: a constant, a random variable or an operation of the rows'
/// table on two-state values of at most 64 bits.
struct ConstraintNode {
    enum class Kind : std::uint8_t { Constant, Variable, Operation };
    Kind kind = Kind::Constant;
    sir::ConstraintOp op = sir::ConstraintOp::Add;
    std::uint32_t width = 1;
    bool isSigned = false;
    std::uint64_t value = 0;              ///< Constant.
    std::uint32_t variable = 0;           ///< Variable.
    std::uint32_t index = 0;              ///< Extract: the lowest bit.
    std::vector<std::uint32_t> operands;  ///< Earlier nodes.
    std::vector<std::uint32_t> spread;    ///< Dist: 1 for :/, 0 for :=.
};

struct ConstraintVariable {
    std::uint32_t width = 1;
    bool isSigned = false;
};

struct ConstraintItem {
    std::uint32_t node = 0;
    bool soft = false;
    /// Soft items are kept from the highest rank down (18.5.13).
    std::uint64_t rank = 0;
};

struct ConstraintProblem {
    std::vector<ConstraintNode> nodes;
    std::vector<ConstraintVariable> variables;
    std::vector<ConstraintItem> items;
    /// solve before: (variable chosen first, variable after) (18.5.10).
    std::vector<std::pair<std::uint32_t, std::uint32_t>> orders;
};

/// The value of every node for the variables' values, in node order.
void evaluate(const ConstraintProblem& p, std::span<const std::uint64_t> values,
              std::vector<std::uint64_t>& out);

/// A uniform index below n (n > 0): draws, rejecting those at or above the
/// largest multiple of n, so that no index is favoured.
std::uint64_t uniformIndex(kernel::Rng& rng, std::uint64_t n);

/// The random bits of a problem: the sum of its variables' widths.
std::uint64_t randomBits(const ConstraintProblem& p);

/// The exact choice of K7 when randomBits() is at most kExactBits: every
/// combination is evaluated; the soft items are kept from the highest rank
/// down while some legal combination still meets them (18.5.13); a
/// combination is weighted by its dist items (18.5.3); solve before
/// chooses its variables first (18.5.10). Nothing when the hard items
/// cannot be met (18.6.3).
inline constexpr std::uint64_t kExactBits = 16;
std::optional<std::vector<std::uint64_t>> chooseExact(const ConstraintProblem& p, kernel::Rng& rng);

/// The choice of K7 beyond kExactBits: the soft items kept from the highest
/// rank down while the solver says they can be met; then, in solve before
/// order and then declaration order, each variable by a random descent over
/// its range (over a dist item's range chosen by weight when one names it):
/// the halves that hold a completable value kept, one random bit between
/// two such, until one value is left. The solver is asked only whether
/// choices can be completed.
struct SolverChoice {
    enum class Status : std::uint8_t { Chosen, Contradiction, Unknown };
    Status status = Status::Unknown;
    std::vector<std::uint64_t> values;
};
SolverChoice chooseWithSolver(const ConstraintProblem& p, kernel::Rng& rng,
                              solver_adapter::Solver& solver);

/// The choice of a call (K7): the variables no constraint reads are
/// independent of the rest, so each is drawn uniformly over its range,
/// after the others; the others are chosen exactly when their bits total
/// at most kExactBits, with the solver beyond. NoSolver when the solver
/// is needed and there is none.
struct Choice {
    enum class Status : std::uint8_t { Chosen, Contradiction, Unknown, NoSolver };
    Status status = Status::Unknown;
    std::vector<std::uint64_t> values;
};
Choice choose(const ConstraintProblem& p, kernel::Rng& rng, solver_adapter::Solver* solver);

}  // namespace kirimasim::vm::detail
