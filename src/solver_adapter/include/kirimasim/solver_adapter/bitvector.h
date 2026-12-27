// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The boundary of solver_adapter in the P5.3 prototype
// (docs/notes/p5-solver-comparison.md): a problem over variables of fixed
// widths, built from terms that name no solver, which answers whether an
// assignment of some of the variables can be completed. The value choice
// that randomize() makes draws from kirimasim's own generators and asks only
// these questions, so its results do not depend on the solver's heuristics.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace kirimasim::solver_adapter {

/// A term of a problem: a variable, a constant or an operation.
struct Term {
    std::uint32_t id = 0;
};

/// Operations on bit-vectors of fixed widths. Every operand of an operation
/// has the width the operation names; nothing is widened implicitly, as the
/// front end makes every width of a SystemVerilog expression explicit.
enum class Operator : std::uint8_t {
    Add,
    Sub,
    Mul,
    UnsignedDiv,
    UnsignedRem,
    SignedDiv,
    SignedRem,
    And,
    Or,
    Xor,
    Not,
    ShiftLeft,
    ShiftRightLogical,
    ShiftRightArithmetic,
    Equal,
    NotEqual,
    UnsignedLess,
    UnsignedLessEqual,
    SignedLess,
    SignedLessEqual,
    Concat,
    IfThenElse,
    BoolAnd,
    BoolOr,
    BoolNot,
    Implies,
};

enum class Answer : std::uint8_t { Satisfiable, Unsatisfiable, Unknown };

/// The bounds on one question, so that a search ends at the same point on
/// every machine: a count of the solver's own steps, never a time.
struct Limits {
    std::uint64_t steps = 0;  ///< 0: none.
};

/// A value given to a variable, at most 64 bits wide in the prototype.
struct Assignment {
    Term variable;
    std::uint64_t value = 0;
};

class BitVectorProblem {
public:
    virtual ~BitVectorProblem() = default;
    /// A variable of `width` bits (1 to 64 in the prototype).
    virtual Term variable(std::uint32_t width) = 0;
    /// A constant of `width` bits; the bits of `value` above it are ignored.
    virtual Term constant(std::uint32_t width, std::uint64_t value) = 0;
    /// The bits `low` to `high` of `operand`, `high` included.
    virtual Term extract(Term operand, std::uint32_t high, std::uint32_t low) = 0;
    /// `operand` widened by `bits` bits, with zeros or copies of its sign.
    virtual Term extend(Term operand, std::uint32_t bits, bool signedExtension) = 0;
    /// An operation; the comparisons and the Bool operators give a condition.
    virtual Term apply(Operator op, std::span<const Term> operands) = 0;
    /// A condition that every solution meets.
    virtual void require(Term condition) = 0;
    /// Whether some solution gives the variables these values and meets
    /// these conditions too, which hold for this question only.
    virtual Answer check(std::span<const Assignment> assumptions,
                         std::span<const Term> conditions) = 0;
    /// Whether some solution gives the variables these values.
    Answer check(std::span<const Assignment> assumptions) { return check(assumptions, {}); }
    /// A variable's value in the solution that the last check found, or
    /// nothing when that did not answer Satisfiable.
    virtual std::optional<std::uint64_t> value(Term variable) = 0;
    /// The width of a term; a condition has none and gives 0.
    virtual std::uint32_t width(Term term) const = 0;
    /// Whether a call was given operands it does not take (a width that
    /// differs, a term of another problem). Nothing is thrown: from then on
    /// every term is a placeholder and check() answers Unknown.
    virtual bool failed() const = 0;
};

/// What makes problems: the VM sees only this, given it by the driver of a
/// build that has a solver (RANDOMIZE_SPEC.md, the two-stage boundary).
class Solver {
public:
    virtual ~Solver() = default;
    /// A new empty problem, which must not outlive this object.
    virtual std::unique_ptr<BitVectorProblem> problem() = 0;
};

/// The name and version of the solver behind the adapter.
std::string solverName();

/// A new empty problem, solved by Z3 with one thread and the given limits.
std::unique_ptr<BitVectorProblem> makeProblem(const Limits& limits);

/// A Solver whose problems are makeProblem's with these limits.
std::unique_ptr<Solver> makeSolver(const Limits& limits);

/// Gives back the memory the solver keeps for the whole process. Call it
/// once, when no problem or Solver is alive and none will be made again,
/// before the process ends: the solver then frees its tables while the
/// allocator still runs, not in its static destructors after the allocator
/// that replaces malloc has ended.
void releaseProcessMemory();

}  // namespace kirimasim::solver_adapter
