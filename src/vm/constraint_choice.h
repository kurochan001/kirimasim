// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Constraints that select by a random index (RANDOMIZE_SPEC.md, "Random
// indexes"; UNSPECIFIED_BEHAVIOR.md K14). For some values of the variables a
// select then has no element, and the constraint that needs it is not met.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "constraint_problem.h"

namespace kirimasim::vm::detail {

/// So many elements can the random indexes of a problem select from, all
/// together.
inline constexpr std::size_t kMostChoices = 1'048'576;

/// Makes the nodes of a problem, and beside each one whose value can be
/// missing the node that says whether it is there. An operation needs its
/// operands as the guards of 18.5.12 do: && and || not when the other operand
/// decides, an implication and a conditional only what the condition leaves.
/// A node that is known has its value.
class NodeMaker {
public:
    NodeMaker(ConstraintProblem& problem, std::vector<bool>& isKnown,
              std::vector<std::uint64_t>& known, bool fold)
        : problem_(problem), isKnown_(isKnown), known_(known), fold_(fold) {}

    std::uint32_t make(ConstraintNode n);
    /// The condition under which a node has a value, if it can have none.
    std::optional<std::uint32_t> validity(std::uint32_t node) const;

    /// An element that an index can select: the nodes of its key, which is
    /// known, and of its value.
    struct Element {
        std::uint32_t key = 0;
        std::uint32_t value = 0;
    };
    /// Whether an index can select from so many elements more (kMostChoices).
    bool allows(std::size_t elements) {
        return elements <= kMostChoices - choices_ && (choices_ += elements, true);
    }
    /// The value of the element whose key is the subject, a node that is not
    /// known. `like` gives the type of the elements.
    std::uint32_t select(std::uint32_t subject, std::vector<Element> elements,
                         const ConstraintNode& like);

    /// Adds a condition that has to hold, and with it that it has a value; the
    /// two are one item when it is soft.
    void require(std::uint32_t condition, bool soft);

private:
    std::uint32_t append(ConstraintNode n);
    std::uint32_t constant(std::uint32_t width, std::uint64_t value);
    std::uint32_t operation(sir::ConstraintOp op, std::vector<std::uint32_t> operands);
    std::uint32_t all(std::optional<std::uint32_t> a, std::uint32_t b);
    std::optional<std::uint32_t> validityOf(const ConstraintNode& n);
    bool readsCall(std::uint32_t node) const;

    ConstraintProblem& problem_;
    std::vector<bool>& isKnown_;
    std::vector<std::uint64_t>& known_;
    bool fold_;
    std::size_t choices_ = 0;
    std::map<std::uint32_t, std::uint32_t> validity_;
};

}  // namespace kirimasim::vm::detail
