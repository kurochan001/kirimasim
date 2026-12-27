// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The functions of constraints (18.5.11; RANDOMIZE_SPEC.md, "Functions in
// constraints"). The random variables that a function reads as arguments are
// chosen before the others of its constraint, so a problem with calls falls
// into sets that are chosen one after the other: each with the constraints
// that read no variable of a later set, the values of the earlier ones and
// what the functions return for them taken as values of the state.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "constraint_problem.h"

namespace kirimasim::vm::detail {

/// Whether a problem has a call whose arguments are not known.
bool hasCalls(const ConstraintProblem& p);

class CallSets {
public:
    enum class Status : std::uint8_t { Ordered, CircularOrder, CircularCalls };
    /// `given`: the variables that are chosen already, with their values.
    /// The problem must outlive the sets.
    CallSets(const ConstraintProblem& p, std::vector<std::optional<std::uint64_t>> given);

    Status status() const { return status_; }
    /// The first set to choose; the last is 0.
    std::uint32_t top() const { return top_; }
    /// The set of a variable that is not given.
    std::uint32_t setOf(std::uint32_t variable) const { return variables_[variable]; }

    /// The problem of one set, once those above it are chosen: `call` gives
    /// the value of a node of kind Call for its operands' values, or nothing
    /// to stop. A part that the values so far leave out calls nothing, as the
    /// right side of `&&` after a 0. `chosen` holds these values, and
    /// `numbers` receives the variable of the whole problem for each of the
    /// set's.
    template <class Call>
    std::optional<ConstraintProblem> make(std::uint32_t set, std::span<const std::uint64_t> chosen,
                                          std::vector<std::uint32_t>& numbers, Call call) {
        Part part = begin(set, numbers);
        std::vector<Step> stack;
        for (std::size_t i = 0; i < p_.items.size(); ++i) {
            if (items_[i] != set) continue;
            stack.push_back({p_.items[i].node});
            while (!stack.empty()) {
                const auto n = stack.back().node;
                if (part.number[n] == kNew) {
                    if (const auto operand = next(part, stack.back())) {
                        if (part.number[*operand] == kNew) stack.push_back({*operand});
                        continue;
                    }
                    const auto& node = p_.nodes[n];
                    if (node.kind != ConstraintNode::Kind::Call || !argumentsHold(part, node)) {
                        add(part, n, set, chosen);
                    } else {
                        std::vector<std::uint64_t> arguments;
                        arguments.reserve(node.operands.size());
                        for (const auto operand : node.operands)
                            arguments.push_back(part.known[part.number[operand]]);
                        const std::optional<std::uint64_t> value =
                            call(n, std::span<const std::uint64_t>(arguments));
                        if (!value) return std::nullopt;
                        addValue(part, n, *value);
                    }
                }
                stack.pop_back();
            }
            // An access that is not there, and that nothing masks (18.5.12).
            invalid_ = part.number[p_.items[i].node] == kInvalid;
            if (invalid_) return std::nullopt;
        }
        finish(part, set);
        return std::move(part.problem);
    }
    /// Whether make() stopped since a constraint reads through a null handle
    /// or an invalid index.
    bool invalid() const { return invalid_; }

private:
    /// What a node of the whole problem is in a part besides a number.
    static constexpr std::uint32_t kNew = sir::kNone, kInvalid = sir::kNone - 1;
    struct Part {
        ConstraintProblem problem;
        std::vector<std::uint32_t> number;    ///< By node of the whole problem.
        std::vector<std::uint32_t> variable;  ///< By variable of the whole problem.
        std::vector<bool> isKnown;
        std::vector<std::uint64_t> known;
    };
    struct Step {
        std::uint32_t node = 0;
        std::uint32_t operands = 0;  ///< How many are done or left out.
    };
    Part begin(std::uint32_t set, std::vector<std::uint32_t>& numbers) const;
    std::optional<std::uint32_t> next(const Part& part, Step& step) const;
    bool argumentsHold(const Part& part, const ConstraintNode& node) const;
    void add(Part& part, std::uint32_t node, std::uint32_t set,
             std::span<const std::uint64_t> chosen) const;
    void addValue(Part& part, std::uint32_t node, std::uint64_t value) const;
    void finish(Part& part, std::uint32_t set) const;

    const ConstraintProblem& p_;
    std::vector<std::optional<std::uint64_t>> given_;
    std::vector<std::uint32_t> variables_, items_;  ///< The set of each.
    std::uint32_t top_ = 0;
    bool invalid_ = false;
    Status status_ = Status::Ordered;
};

/// The choice of every set in turn, as choose() makes each. `prepare` can
/// change the problem of a set before it is chosen, and stops the choice
/// when it is false.
template <class Call, class Prepare>
Choice chooseSets(const ConstraintProblem& p, CallSets& sets,
                  std::span<const std::optional<std::uint64_t>> given, kernel::Rng& rng,
                  solver_adapter::Solver* solver, std::uint64_t exactCombinations, Call call,
                  Prepare prepare, ExactLists* lists = nullptr) {
    Choice result;
    if (sets.status() != CallSets::Status::Ordered) {
        result.status = sets.status() == CallSets::Status::CircularOrder
                            ? Choice::Status::CircularOrder
                            : Choice::Status::CircularCalls;
        return result;
    }
    result.values.assign(p.variables.size(), 0);
    for (std::size_t v = 0; v < given.size(); ++v)
        result.values[v] = given[v].value_or(0);
    // What the functions return and the values chosen before are no part of
    // the constraints, so they keep a permutation as they change, though not
    // the values that it can go through.
    bindCycles(p, given);
    for (std::size_t v = 0; v < p.variables.size(); ++v)
        if (p.variables[v].cycle != nullptr && (v >= given.size() || !given[v]))
            p.variables[v].cycle->domain.clear();
    std::vector<std::uint32_t> numbers;
    for (auto set = sets.top() + 1; set-- > 0;) {
        auto problem = sets.make(set, result.values, numbers, call);
        if (!problem || !prepare(*problem, numbers)) {
            result.status = Choice::Status::Stopped;
            return result;
        }
        const auto choice = choose(*problem, rng, solver, exactCombinations, lists);
        if (choice.status != Choice::Status::Chosen) {
            result.status = choice.status;
            return result;
        }
        for (std::size_t k = 0; k < numbers.size(); ++k)
            result.values[numbers[k]] = choice.values[k];
    }
    result.status = Choice::Status::Chosen;
    return result;
}

}  // namespace kirimasim::vm::detail
