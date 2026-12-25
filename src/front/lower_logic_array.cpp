// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The PLA modeling tasks, $async$and$array and its like (20.16;
// SYSTEM_TASKS.md 18).
#include "lowerer.h"

#include <string>
#include <utility>
#include <vector>

#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {
using sir::Op;
using sir::Operand;

void Lowerer::lowerLogicArray(const ast::CallExpression& call, slang::SourceLocation sl) {
    const std::string name(call.getSubroutineName());
    const bool async = name.starts_with("$async$");
    const std::string logic = name.substr(name.find('$', 1) + 1);
    const auto args = call.arguments();
    const auto lvalue = [](const ast::Expression* e) {
        return e->kind == ast::ExpressionKind::Assignment
                   ? &e->as<ast::AssignmentExpression>().left()
                   : e;
    };
    const auto& memory = *lvalue(args[0]);
    const auto& inputs = *args[1];
    const auto& outputs = *lvalue(args[2]);
    const auto& type = memory.type->getCanonicalType();
    if (type.kind != ast::SymbolKind::FixedSizeUnpackedArrayType)
        unsupported(sl, name + " with a personality in this kind of array");
    const auto words = type.as<ast::FixedSizeUnpackedArrayType>().range;
    const auto width = inputs.type->getBitWidth();
    const auto terms = outputs.type->getBitWidth();
    // 20.16.3: as wide as the input terms and as deep as the output terms.
    // slang checks that everything is declared in ascending order.
    if (type.getArrayElementType()->getBitWidth() != width || words.width() != terms)
        error(sl, "the personality of " + name + " has " + std::to_string(words.width()) +
                      " words of " + std::to_string(type.getArrayElementType()->getBitWidth()) +
                      " bits for " + std::to_string(width) + " input and " + std::to_string(terms) +
                      " output terms (IEEE 1800-2023 20.16.3)");
    const auto evaluate = [&] {
        const auto personality = arrayTarget(memory);
        if (!personality) unsupported(sl, name + " with this personality");
        const Val in = coerce(lowerExpr(inputs), sir::u4(width), sl);
        std::vector<Operand> bits;
        for (std::uint32_t i = 0; i < terms; ++i) {
            const auto down = static_cast<std::int32_t>(i);
            auto indices = personality->indices;
            indices.push_back(words.left <= words.right ? words.left + down : words.left - down);
            const Val row = coerce(loadPlace(elementPlace(baseOf(*personality), indices), sl),
                                   sir::u4(width), sl);
            bits.push_back(emit(Op::Syscall, sir::u4(1),
                                {Operand::str("$pla.term"), Operand::str(logic), row.op, in.op}, sl)
                               .op);
        }
        const Val all = bits.size() == 1 ? Val{bits.front(), sir::u4(1)}
                                         : emit(Op::Concat, sir::u4(terms), std::move(bits), sl);
        lowerStore(outputs, coerce(all, typeOf(*outputs.type, sl), sl), false, sl);
    };
    if (!async) return evaluate();
    // 20.16.1: an asynchronous array is evaluated whenever an input term or
    // a word of the personality changes, from the first call on. A process
    // that is one for the statement does so.
    for (const auto* argument : {&memory, &inputs, &outputs})
        if (readsAutomatic(*argument)) unsupported(sl, name + " of an automatic variable");
    evaluate();
    const auto inst = b_.isSub ? design_.subroutine(b_.sub).instance : proc().instance;
    const std::string base = processName(design_.instance(inst).scopeName, "$pla");
    sir::Slot row;
    row.name = base + ".$called";
    row.type = sir::u2(1);
    row.kind = sir::SlotKind::Var;
    row.instance = inst;
    const auto called = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
    design_.slots.push_back(std::move(row));
    sir::Process p;
    p.name = base;
    p.kind = sir::ProcessKind::CombAt;
    p.instance = inst;
    p.loc = loc(sl);
    p.blocks.resize(1);
    const auto id = static_cast<sir::ProcessId>(design_.processes.size());
    design_.processes.push_back(std::move(p));
    Body saved = std::move(b_);
    b_ = Body{};
    b_.proc = id;
    b_.scale = saved.scale;
    b_.scope = saved.scope;
    try {
        // Not noted as read: a call evaluates by itself.
        const Val on = emit(Op::Load, sir::u2(1), {Operand::slot(called)}, sl);
        const auto run = newBlock(), end = newBlock();
        terminate(Op::BrIf, {on.op, Operand::block(run), Operand::block(end)}, sl);
        setBlock(run);
        evaluate();
        jump(end, sl);
        setBlock(end);
        terminate(Op::Ret, {}, sl);
        triggerOnReads(sl);
    } catch (const Unsupported&) {
        b_ = std::move(saved);
        throw;
    }
    b_ = std::move(saved);
    emitVoid(Op::Store, {Operand::slot(called), constant(sir::u2(1), 1).op}, sl);
    noteWrite({called, 0, 0, 0, 0});
}
}  // namespace kirimasim::front
