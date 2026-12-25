// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The tasks $q_initialize, $q_add, $q_remove and $q_exam and the function
// $q_full (20.15; SYSTEM_TASKS.md 17).
#include "lowerer.h"

#include <string>
#include <utility>
#include <vector>

#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/CallExpression.h"

namespace kirimasim::front {
using sir::Op;
using sir::Operand;

Val Lowerer::lowerJobQueue(const ast::CallExpression& call, slang::SourceLocation sl) {
    // The inputs are 32-bit integers, taken from left to right with the
    // indices of the outputs. The syscall gives the outputs in frame
    // variables, or as its result, and they are assigned from left to right
    // (SIR_SPEC.md 8).
    const std::string name(call.getSubroutineName());
    const auto args = call.arguments();
    const auto integer = sir::s4(32);
    const bool full = name == "$q_full";
    // How many arguments are inputs; the last of the others is the status.
    const std::size_t inputs = full || name == "$q_remove" ? 1 : name == "$q_exam" ? 2 : 3;
    std::vector<Operand> ops{Operand::str(name)};
    std::vector<std::pair<TargetCapture, sir::FrameVarId>> outputs;
    std::optional<TargetCapture> status;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i < inputs) {
            ops.push_back(coerce(lowerExpr(*args[i]), integer, sl).op);
            continue;
        }
        const auto* target = args[i];
        if (target->kind == ast::ExpressionKind::Assignment)
            target = &target->as<ast::AssignmentExpression>().left();
        auto capture = captureTarget(*target, sl);
        if (i + 1 == args.size() && !full) {
            status = std::move(capture);
            continue;
        }
        outputs.emplace_back(std::move(capture), newFrameVar(integer));
    }
    // The times that $q_exam gives are in the caller's unit.
    if (name == "$q_exam") ops.push_back(constant(sir::u2(64), ticksPerUnit(name, sl)).op);
    for (const auto& [target, frame] : outputs)
        ops.push_back(Operand::frame(frame));
    const Val result = emit(Op::Syscall, sir::s2(32), std::move(ops), sl);
    const auto assign = [&](const TargetCapture& target, const Val& v) {
        storeTarget(target, coerce(v, typeOf(*target.target->type, sl), sl), sl);
    };
    for (const auto& [target, frame] : outputs)
        assign(target, emit(Op::Fload, integer, {Operand::frame(frame)}, sl));
    if (status) assign(*status, result);
    return result;
}
}  // namespace kirimasim::front
