// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The problem of one randomize() call, with the rows of its constraint sets
// bound (SIR_SPEC.md 5.11; RANDOMIZE_SPEC.md): every value of the state
// taken, every random variable a number, so it is evaluated without the
// objects. The choice of values (UNSPECIFIED_BEHAVIOR.md K7) draws from a
// kirimasim generator only, so it depends on the constraints and the seed.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/kernel/urandom.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/solver_adapter/bitvector.h"

namespace kirimasim::vm::detail {

/// One node: a constant, a random variable or an operation of the rows'
/// table on two-state values of at most 64 bits.
struct ConstraintNode {
    enum class Kind : std::uint8_t { Constant, Variable, Operation, Call };
    Kind kind = Kind::Constant;
    sir::ConstraintOp op = sir::ConstraintOp::Add;
    std::uint32_t width = 1;
    bool isSigned = false;
    std::uint64_t value = 0;              ///< Constant.
    std::uint32_t variable = 0;           ///< Variable.
    std::uint32_t index = 0;              ///< Extract: the lowest bit. Call: the caller's number.
                                          ///< Select: 1 when the keys follow each other.
    std::vector<std::uint32_t> operands;  ///< Earlier nodes.
    std::vector<std::uint32_t> spread;    ///< Dist: 1 for :/, 0 for :=, 2 for default.
    /// Object-field bindings keep structurally equal constraints on different
    /// fields distinct without depending on heap tokens or solver symbols.
    std::span<const sir::ClassFieldId> fieldPath{};
    std::uint64_t element = UINT64_MAX;  ///< Of an array. Call: the number of the row.
};

/// Whether an item of a dist row is `default`: the values that no other item
/// names, which share its weight (18.5.3; SIR_SPEC.md 5.11).
inline bool isDefault(const ConstraintNode& n, std::size_t item) {
    return item < n.spread.size() && n.spread[item] == 2;
}

/// A set of the values of a randc variable, one bit for each.
using CycleMask = std::vector<std::uint64_t>;

/// The words of such a set: four for up to eight bits (SIR_SPEC.md 5.11).
constexpr std::size_t cycleWords(std::uint32_t width) {
    return width <= 8 ? 4 : std::size_t{1} << (width - 6);
}

/// The permutation of a randc variable; both sets are empty before its first
/// draw under these constraints.
struct CycleHistory {
    CycleMask used;
    CycleMask domain;  ///< The values that the constraints allow, or can allow.
    std::string constraints;
};

struct ConstraintVariable {
    std::uint32_t width = 1;
    bool isSigned = false;
    /// How many values it takes, 0 to limit - 1; 0 for all of its width's
    /// (an array's size: 0 to 65536; RANDOMIZE_SPEC, the second slice).
    std::uint64_t limit = 0;
    bool sizeFirst = false;  ///< Project the size phase onto sizes before scalar witnesses.
    CycleHistory* cycle = nullptr;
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
    /// bindCycles() has seen the problem, or the one that it is a part of.
    bool cyclesBound = false;
};

/// Starts a new permutation of each cyclic variable whose connected
/// constraints are not those of its last draw (18.4.2). One that is `given`
/// has its value of this randomization already.
void bindCycles(const ConstraintProblem& p,
                std::span<const std::optional<std::uint64_t>> given = {});

/// The value of every node for the variables' values, in node order.
void evaluate(const ConstraintProblem& p, std::span<const std::uint64_t> values,
              std::vector<std::uint64_t>& out);
/// The value of operation node `node` from its operands' values in `out`.
std::uint64_t evaluateNode(const ConstraintProblem& p, std::uint32_t node,
                           std::span<const std::uint64_t> out);

/// The element that a Select node gives, whose operands are the subject and
/// then a key and a value for each element, in the unsigned order of the keys:
/// the last one whose key is not above the subject, or else the first. That
/// its key is the subject is a condition of its own (NodeMaker::select).
std::size_t selectedElement(const ConstraintNode& n, std::span<const std::uint64_t> values,
                            std::uint64_t subject);

/// Adds a node and gives its number. `isKnown` and `known` have, for each
/// node, whether it reads no variable and its value; `fold` makes such a node
/// a constant.
std::uint32_t appendConstraintNode(ConstraintProblem& problem, ConstraintNode n,
                                   std::vector<bool>& isKnown, std::vector<std::uint64_t>& known,
                                   bool fold);

/// A uniform index below n (n > 0): draws, rejecting those at or above the
/// largest multiple of n, so that no index is favoured.
std::uint64_t uniformIndex(kernel::Rng& rng, std::uint64_t n);

/// Reduce a size variable's nonnegative int domain using its active predicates.
void prepareSizeDomain(ConstraintProblem& p, std::uint32_t variable, std::uint64_t maximum);

/// The random bits of a problem: the sum of its variables' widths.
std::uint64_t randomBits(const ConstraintProblem& p);
/// How many combinations of values its variables have, at most 2^64 - 1.
std::uint64_t combinations(const ConstraintProblem& p);

/// The exact choice of K7 when randomBits() is at most kExactBits: every
/// combination is evaluated; the soft items are kept from the highest rank
/// down while some legal combination still meets them (18.5.13); a
/// combination is weighted by its dist items (18.5.3); solve before
/// chooses its variables first (18.5.10). Nothing when the hard items
/// cannot be met (18.6.3). With `offsets`, variable i takes offsets[i] plus
/// 0 to its limit - 1, modulo its width: the ranges narrowed by
/// narrowRanges.
inline constexpr std::uint64_t kExactBits = 16;
class ExactLists;
std::optional<std::vector<std::uint64_t>> chooseExact(const ConstraintProblem& p, kernel::Rng& rng,
                                                      std::span<const std::uint64_t> offsets = {},
                                                      ExactLists* lists = nullptr);

/// The legal combinations of the last exact choices with their weights. A
/// call under the same constraints, with the same values of the state that
/// they read, draws from the list that is kept instead of evaluating every
/// combination again, and draws the same numbers.
class ExactLists {
public:
    struct List;
    /// Problems with fewer combinations are listed anew each time.
    static constexpr std::uint64_t kLeast = 64;
    static constexpr std::size_t kWords = std::size_t{1} << 20;  ///< In all, 8 MiB.
    static constexpr std::size_t kMost = 64;                     ///< Lists.

    ExactLists();
    ~ExactLists();
    ExactLists(const ExactLists&) = delete;
    ExactLists& operator=(const ExactLists&) = delete;

    /// The list of a described problem, or nothing.
    List* find(std::string_view key);
    /// Keeps a list, and drops those that were not used for the longest time
    /// beyond the bounds.
    List& keep(std::string key, List list);
    std::size_t size() const { return entries_.size(); }

private:
    struct Entry {
        std::string key;
        std::unique_ptr<List> list;
        std::size_t words = 0;
    };
    std::vector<Entry> entries_;  ///< The one used last at the end.
    std::size_t words_ = 0;
};

/// Each variable's least and greatest values over the legal combinations,
/// in its own order (signed for a signed variable), found by the solver
/// one bit at a time (K7, beyond the bound): Narrowed when the product of
/// the ranges is at most `bound`, with each range's least value and size;
/// Wide as soon as it passes it.
struct NarrowedRanges {
    enum class Status : std::uint8_t { Narrowed, Wide, Contradiction, Unknown };
    Status status = Status::Unknown;
    std::vector<std::uint64_t> least;
    std::vector<std::uint64_t> sizes;
};
NarrowedRanges narrowRanges(const ConstraintProblem& p, solver_adapter::Solver& solver,
                            std::uint64_t bound);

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
/// after the others; the others are chosen exactly when their combinations
/// number at most 2^kExactBits, or when the solver narrows their ranges to
/// as few; with the solver's descent beyond. NoSolver when the solver is
/// needed and there is none.
struct Choice {
    enum class Status : std::uint8_t {
        Chosen,
        Contradiction,
        Unknown,
        NoSolver,
        CircularOrder,
        CircularCalls,  ///< Of the variables that functions order (constraint_calls.h).
        Stopped,        ///< A function of a constraint ended the call.
    };
    Status status = Status::Unknown;
    std::vector<std::uint64_t> values;
};
Choice choose(const ConstraintProblem& p, kernel::Rng& rng, solver_adapter::Solver* solver,
              std::uint64_t exactCombinations = std::uint64_t{1} << kExactBits,
              ExactLists* lists = nullptr);

}  // namespace kirimasim::vm::detail
