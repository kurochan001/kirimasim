// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of $readmemb, $readmemh, $writememb and $writememh to SIR
// (SYSTEM_TASKS.md 7, SIR_SPEC.md 8).

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "lowerer.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;
using sir::Type;

Operand Lowerer::memoryOperand(const ast::Expression& memory,
                               std::span<const ast::Expression* const> addresses, bool loads,
                               const std::string& task, slang::SourceLocation sl) {
    // A whole array in a slot or in the frame is the operand itself. Every
    // other one is what a ref argument of it would be: a dynamic array, a
    // queue or an associative array as a reference to the container, and a
    // fixed-size array that something else holds, a row or a slice of one as
    // a reference to its first element, with its dimensions.
    const ast::Type& type = memory.type->getCanonicalType();
    const auto refuse = [&](const char* what) { unsupported(sl, task + " of " + what); };
    if (isDynamicContainer(type) || type.isAssociativeArray()) {
        if (recordContainer(type)) refuse("a memory of this element type");
        const auto entry = design_.typeEntry(typeOf(type, sl).detail);
        if (!sir::isIntegral(entry.fixedRow ? entry.fixedRow->leaf : entry.value))
            refuse("a memory of this element type");
        if (type.isAssociativeArray() &&
            (entry.keyParts.size() != 1 || !sir::isIntegral(entry.keyParts[0]) ||
             entry.keyParts[0].width > 64))
            refuse("an associative array with this index type");
        return containerReference(memory, !loads, sl).op;
    }
    // A variable, or a member of one: nothing of its name is evaluated.
    const ast::Expression* variable = &memory;
    while (const auto* member = variable->as_if<ast::MemberAccessExpression>()) {
        if (!member->value().type->isUnpackedStruct()) break;
        variable = &member->value();
    }
    std::optional<ArrayTarget> whole;
    if (variable->kind == ast::ExpressionKind::NamedValue ||
        variable->kind == ast::ExpressionKind::HierarchicalValue)
        whole = arrayTarget(memory);
    if (whole && whole->indices.empty() && !whole->object) {
        if (!sir::isIntegral(elemTypeOf(baseOf(*whole)))) refuse("a memory of this element type");
        if (whole->home == Place::Home::Slot) {
            if (loads)
                noteWrite({whole->slot, 0, 0, 0, 0});
            else
                noteRead({whole->slot, 0, 0, 0, 0});
            return Operand::slot(whole->slot);
        }
        return Operand::frame(whole->frame);
    }
    std::vector<sir::ArrayDim> dims;
    const ast::Type& element = arrayElement(type, dims);
    if (dims.empty()) refuse("this memory");
    if (!element.isIntegral()) refuse("a memory of this element type");
    std::optional<Val> reference;
    if (const auto* range = memory.as_if<ast::RangeSelectExpression>()) {
        // The elements of a slice have the addresses that they have in the
        // array (21.4).
        const ast::Type& array = range->value().type->getCanonicalType();
        if (array.kind != ast::SymbolKind::FixedSizeUnpackedArrayType) refuse("this memory");
        const auto bounds = array.getFixedRange();
        const auto slice = sliceOf(*range, {bounds.left, bounds.right}, sl);
        if (slice.leftAt) refuse("a slice at a position known only at run time");
        const auto last = slice.left + (bounds.left <= bounds.right ? 1 : -1) * (slice.count - 1);
        dims.front() = {slice.left, last};
        // The addresses of the call lie in the slice (21.4); the kernel
        // checks those that only the run knows.
        for (const ast::Expression* address : addresses)
            if (const auto at = constInt(*address);
                at && (*at < std::min(slice.left, last) || *at > std::max(slice.left, last)))
                error(address->sourceRange.start(), "address " + std::to_string(*at) + " of " +
                                                        task + " is outside the slice (21.4)");
        const auto left = constant(sir::s2(64), static_cast<std::uint64_t>(slice.left));
        reference = refOf(range->value(), !loads, sl, left);
    } else
        reference = refOf(memory, !loads, sl);
    const auto held = newFrameVar(reference->type);
    auto& place = frameVar(held);
    place.target = typeOf(element, sl);
    place.declType = memoryDeclType(element, dims, sl);
    place.dims = std::move(dims);
    emitVoid(Op::Fstore, {Operand::frame(held), reference->op}, sl);
    return Operand::frame(held);
}

void Lowerer::lowerMemoryFile(const ast::CallExpression& call, slang::SourceLocation sl) {
    // (file, memory[, start[, finish]]): the kernel decides which elements
    // get which words; $readmem counts as writing all of them.
    const std::string name(call.getSubroutineName());
    const auto args = call.arguments();
    const ast::Expression* memory = args[1];
    if (memory->kind == ast::ExpressionKind::Assignment &&
        memory->as<ast::AssignmentExpression>().isLValueArg())
        memory = &memory->as<ast::AssignmentExpression>().left();
    const bool loads = name.starts_with("$readmem");
    std::vector<Operand> ops{Operand::str(name),
                             coerce(lowerExpr(*args[0]), Type{sir::TypeKind::String, 0}, sl).op};
    ops.push_back(memoryOperand(*memory, args.subspan(2), loads, name, sl));
    // $readmem of a memory of an enumerated type takes its items' values
    // only (21.4.2): the enumeration's row follows the memory.
    if (loads) {
        const ast::Type* element = &memory->type->getCanonicalType();
        while (element->isUnpackedArray())
            element = &element->getArrayElementType()->getCanonicalType();
        if (element->isEnum())
            ops.push_back(Operand::typeRow(enumRow(element->as<ast::EnumType>(), sl)));
    }
    for (std::size_t i = 2; i < args.size(); ++i)
        ops.push_back(coerce(lowerExpr(*args[i]), sir::s4(64), sl).op);
    emitVoid(Op::Syscall, std::move(ops), sl);
}

}  // namespace kirimasim::front
