// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// BitVectorProblem solved by Z3 (docs/notes/p5-solver-comparison.md). Z3's
// default is one thread, and nothing here turns more on; a question is
// bounded by Z3's resource limit, a count of its own steps, never by time.
// No exception leaves this file: Z3's are caught, and misuse marks the
// problem as failed.

#include "kirimasim/solver_adapter/bitvector.h"

#include <z3++.h>

#include <memory>
#include <optional>
#include <utility>

namespace kirimasim::solver_adapter {
namespace {

class Z3Problem final : public BitVectorProblem {
public:
    /// With a context of its own, or in one that outlives it: a new context
    /// costs more than most problems.
    explicit Z3Problem(const Limits& limits, z3::context* shared = nullptr)
        : own_(shared == nullptr ? std::make_unique<z3::context>() : nullptr),
          context_(shared == nullptr ? *own_ : *shared), solver_(context_) {
        try {
            if (limits.steps != 0) {
                z3::params params(context_);
                params.set("rlimit", static_cast<unsigned>(limits.steps));
                solver_.set(params);
            }
        } catch (const z3::exception&) {
            failed_ = true;
        }
    }

    Term variable(std::uint32_t width) override {
        if (width == 0 || width > 64) return fail();
        return guard([&] {
            return add(context_.bv_const(("v" + std::to_string(terms_.size())).c_str(), width),
                       width, true);
        });
    }
    Term constant(std::uint32_t width, std::uint64_t value) override {
        if (width == 0 || width > 64) return fail();
        if (width < 64) value &= (std::uint64_t{1} << width) - 1;
        return guard([&] { return add(context_.bv_val(value, width), width); });
    }
    Term extract(Term operand, std::uint32_t high, std::uint32_t low) override {
        const auto w = widthOf(operand);
        if (!w || *w == 0 || high < low || high >= *w) return fail();
        return guard([&] { return add(at(operand).extract(high, low), high - low + 1); });
    }
    Term extend(Term operand, std::uint32_t bits, bool signedExtension) override {
        const auto w = widthOf(operand);
        if (!w || *w == 0 || *w + bits > 64) return fail();
        return guard([&] {
            return add(signedExtension ? z3::sext(at(operand), bits) : z3::zext(at(operand), bits),
                       *w + bits);
        });
    }
    Term apply(Operator op, std::span<const Term> operands) override {
        current_ = operands;
        for (const auto& o : operands)
            if (!widthOf(o)) return fail();
        const auto arity = [&](std::size_t n) { return operands.size() == n; };
        const auto bv = [&](std::size_t i) { return widthOf(operands[i]).value_or(0) != 0; };
        const auto sameWidth = [&] {
            return arity(2) && bv(0) && bv(1) && *widthOf(operands[0]) == *widthOf(operands[1]);
        };
        const auto cond = [&](std::size_t i) { return widthOf(operands[i]).value_or(1) == 0; };
        return guard([&]() -> Term {
            using O = Operator;
            const auto w0 = operands.empty() ? 0 : widthOf(operands[0]).value_or(0);
            switch (op) {
                case O::Add:
                    return binary(sameWidth(), [](const auto& a, const auto& b) { return a + b; });
                case O::Sub:
                    return binary(sameWidth(), [](const auto& a, const auto& b) { return a - b; });
                case O::Mul:
                    return binary(sameWidth(), [](const auto& a, const auto& b) { return a * b; });
                case O::UnsignedDiv:
                    return binary(sameWidth(),
                                  [](const auto& a, const auto& b) { return z3::udiv(a, b); });
                case O::UnsignedRem:
                    return binary(sameWidth(),
                                  [](const auto& a, const auto& b) { return z3::urem(a, b); });
                case O::SignedDiv:
                    return binary(sameWidth(), [](const auto& a, const auto& b) { return a / b; });
                case O::SignedRem:
                    return binary(sameWidth(),
                                  [](const auto& a, const auto& b) { return z3::srem(a, b); });
                case O::And:
                    return binary(sameWidth(), [](const auto& a, const auto& b) { return a & b; });
                case O::Or:
                    return binary(sameWidth(), [](const auto& a, const auto& b) { return a | b; });
                case O::Xor:
                    return binary(sameWidth(), [](const auto& a, const auto& b) { return a ^ b; });
                case O::ShiftLeft:
                    return binary(sameWidth(),
                                  [](const auto& a, const auto& b) { return z3::shl(a, b); });
                case O::ShiftRightLogical:
                    return binary(sameWidth(),
                                  [](const auto& a, const auto& b) { return z3::lshr(a, b); });
                case O::ShiftRightArithmetic:
                    return binary(sameWidth(),
                                  [](const auto& a, const auto& b) { return z3::ashr(a, b); });
                case O::Not:
                    if (!arity(1) || !bv(0)) return fail();
                    return add(~at(operands[0]), w0);
                case O::Equal:
                case O::NotEqual:
                case O::UnsignedLess:
                case O::UnsignedLessEqual:
                case O::SignedLess:
                case O::SignedLessEqual: {
                    if (!sameWidth()) return fail();
                    const auto a = at(operands[0]), b = at(operands[1]);
                    const z3::expr r = op == O::Equal               ? a == b
                                       : op == O::NotEqual          ? a != b
                                       : op == O::UnsignedLess      ? z3::ult(a, b)
                                       : op == O::UnsignedLessEqual ? z3::ule(a, b)
                                       : op == O::SignedLess        ? a < b
                                                                    : a <= b;
                    return add(r, 0);
                }
                case O::Concat: {
                    if (!arity(2) || !bv(0) || !bv(1)) return fail();
                    const auto w = *widthOf(operands[0]) + *widthOf(operands[1]);
                    if (w > 64) return fail();
                    return add(z3::concat(at(operands[0]), at(operands[1])), w);
                }
                case O::IfThenElse: {
                    if (!arity(3) || !cond(0)) return fail();
                    if (widthOf(operands[1]) != widthOf(operands[2])) return fail();
                    return add(z3::ite(at(operands[0]), at(operands[1]), at(operands[2])),
                               *widthOf(operands[1]));
                }
                case O::BoolAnd:
                case O::BoolOr:
                case O::Implies: {
                    if (!arity(2) || !cond(0) || !cond(1)) return fail();
                    const auto a = at(operands[0]), b = at(operands[1]);
                    return add(op == O::BoolAnd  ? a && b
                               : op == O::BoolOr ? a || b
                                                 : z3::implies(a, b),
                               0);
                }
                case O::BoolNot:
                    if (!arity(1) || !cond(0)) return fail();
                    return add(!at(operands[0]), 0);
            }
            return fail();
        });
    }
    void require(Term condition) override {
        const auto w = widthOf(condition);
        if (!w || *w != 0) {
            failed_ = true;
            return;
        }
        try {
            solver_.add(at(condition));
        } catch (const z3::exception&) {
            failed_ = true;
        }
    }
    Answer check(std::span<const Assignment> assumptions,
                 std::span<const Term> conditions) override {
        if (failed_) return Answer::Unknown;
        try {
            z3::expr_vector given(context_);
            for (const auto& a : assumptions) {
                const auto w = widthOf(a.variable);
                if (!w || *w == 0 || !variables_.at(a.variable.id)) return Answer::Unknown;
                given.push_back(at(a.variable) == context_.bv_val(a.value, *w));
            }
            for (const auto c : conditions) {
                if (widthOf(c) != std::optional<std::uint32_t>{0}) return Answer::Unknown;
                given.push_back(at(c));
            }
            model_.reset();
            switch (solver_.check(given)) {
                case z3::sat: model_.emplace(solver_.get_model()); return Answer::Satisfiable;
                case z3::unsat: return Answer::Unsatisfiable;
                default: return Answer::Unknown;
            }
        } catch (const z3::exception&) {
            return Answer::Unknown;
        }
    }
    std::optional<std::uint64_t> value(Term variable) override {
        if (failed_ || !model_ || !widthOf(variable) || !variables_.at(variable.id)) return {};
        try {
            return model_->eval(at(variable), true).get_numeral_uint64();
        } catch (const z3::exception&) {
            return {};
        }
    }
    std::uint32_t width(Term term) const override { return widthOf(term).value_or(0); }
    bool failed() const override { return failed_; }

private:
    std::optional<std::uint32_t> widthOf(Term t) const {
        if (t.id >= widths_.size()) return std::nullopt;
        return widths_[t.id];
    }
    const z3::expr& at(Term t) const { return terms_[t.id]; }
    Term add(z3::expr e, std::uint32_t width, bool variable = false) {
        terms_.push_back(std::move(e));
        widths_.push_back(width);
        variables_.push_back(variable);
        return Term{static_cast<std::uint32_t>(terms_.size() - 1)};
    }
    Term fail() {
        failed_ = true;
        return Term{0};
    }
    template <class F> Term guard(F&& make) {
        if (failed_) return Term{0};
        try {
            return make();
        } catch (const z3::exception&) {
            return fail();
        }
    }
    template <class F> Term binary(bool ok, F&& f) {
        // Called inside apply's guard with the operands checked by `ok`.
        if (!ok) return fail();
        const auto& operands = current_;
        return add(f(at(operands[0]), at(operands[1])), widths_[operands[0].id]);
    }

    std::unique_ptr<z3::context> own_;
    z3::context& context_;
    z3::solver solver_;
    std::optional<z3::model> model_;
    std::vector<z3::expr> terms_;
    std::vector<std::uint32_t> widths_;
    std::vector<bool> variables_;
    std::span<const Term> current_;
    bool failed_ = false;
};

}  // namespace

std::string solverName() {
    unsigned major = 0, minor = 0, build = 0, revision = 0;
    Z3_get_version(&major, &minor, &build, &revision);
    return "Z3 " + std::to_string(major) + "." + std::to_string(minor) + "." +
           std::to_string(build);
}

std::unique_ptr<BitVectorProblem> makeProblem(const Limits& limits) {
    return std::make_unique<Z3Problem>(limits);
}

namespace {
class Z3Solver final : public Solver {
public:
    explicit Z3Solver(const Limits& limits) : limits_(limits) {}
    std::unique_ptr<BitVectorProblem> problem() override {
        if (!context_) context_.emplace();
        return std::make_unique<Z3Problem>(limits_, &*context_);
    }

private:
    Limits limits_;
    // Made for the first problem: most runs ask Z3 nothing.
    std::optional<z3::context> context_;
};
}  // namespace

std::unique_ptr<Solver> makeSolver(const Limits& limits) {
    return std::make_unique<Z3Solver>(limits);
}

// Z3 frees the tables it keeps for the process (its memory finalizers).
// Freeing them touches a thread-local counter; in Z3's static destructors
// that first touch makes Darwin allocate thread-local storage after
// mimalloc, which replaces malloc there, has ended.
void releaseProcessMemory() { Z3_finalize_memory(); }

}  // namespace kirimasim::solver_adapter
