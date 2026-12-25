// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Source-selected presentation metadata and argument-time snapshots. The
// shared renderer owns all output spelling (SYSTEM_TASKS 3.9).
#include "lowerer.h"
#include "slang/syntax/SyntaxNode.h"
#include <cctype>
#include <limits>
#include <utility>

namespace kirimasim::front {
namespace {
bool escapedName(const ast::Symbol& symbol) {
    if (const auto* syntax = symbol.getSyntax()) {
        const auto token = syntax->getFirstToken().rawText();
        if (!token.empty() && token.front() == '\\') return true;
    }
    const auto name = symbol.name;
    if (name.empty()) return false;
    if (!std::isalpha(static_cast<unsigned char>(name.front())) && name.front() != '_') return true;
    for (const unsigned char c : name)
        if (!std::isalnum(c) && c != '_' && c != '$') return true;
    return false;
}
}  // namespace

sir::PatternId Lowerer::patternLayout(const ast::Type& type, slang::SourceLocation sl) {
    checkStack(sl);
    const auto& t = type.getCanonicalType();
    if (const auto found = patternLayouts_.find(&t); found != patternLayouts_.end())
        return found->second;
    using Kind = sir::PatternLayout::Kind;
    sir::PatternLayout row;
    if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        const auto& array = t.as<ast::FixedSizeUnpackedArrayType>();
        row.kind = Kind::Array;
        row.count = array.range.width();
        row.element = patternLayout(array.elementType, sl);
    } else if (const auto parts = recordOf(t)) {
        // The parts in the order of their leaves; a void member has none.
        row.kind = parts->tag() != nullptr ? Kind::Tagged : Kind::Record;
        for (const auto* field : parts->fields())
            row.members.push_back(
                {std::string(field->name),
                 field->getType().isVoid() ? sir::kNone : patternLayout(field->getType(), sl),
                 escapedName(*field)});
    } else if (t.kind == ast::SymbolKind::PackedStructType || t.isPackedUnion()) {
        const bool isUnion = t.isPackedUnion(), isTagged = t.isTaggedUnion();
        row.kind = isTagged ? Kind::PackedTagged : isUnion ? Kind::PackedUnion : Kind::PackedRecord;
        row.value = typeOf(t, sl);
        const auto fields = [&](const auto& scope) {
            for (const auto& field : scope.template membersOfType<ast::FieldSymbol>()) {
                if (field.bitOffset > std::numeric_limits<std::uint32_t>::max())
                    unsupported(sl, "assignment-pattern field offset of this size");
                row.members.push_back(
                    {std::string(field.name),
                     field.getType().isVoid() ? sir::kNone : patternLayout(field.getType(), sl),
                     escapedName(field),
                     isUnion ? 0 : static_cast<std::uint32_t>(field.bitOffset)});
                if (isUnion && !isTagged) break;
            }
        };
        if (isUnion)
            fields(t.as<ast::PackedUnionType>());
        else
            fields(t.as<ast::PackedStructType>());
    } else if (isOverlay(t)) {
        // The first member, read from the vector (SIR_SPEC.md 4.5).
        const auto& first = *t.as<ast::UnpackedUnionType>().fields.front();
        row.kind = Kind::Overlay;
        row.value = typeOf(t, sl);
        row.members.push_back(
            {std::string(first.name), patternLayout(first.getType(), sl), escapedName(first)});
    } else if (std::vector<ContainerLevel> levels;
               const auto record = recordContainer(t, &levels)) {
        // A container of structures: one operand per member
        // container, the first described by the value (SIR_SPEC.md 5.9).
        if (t.isAssociativeArray() && !printsKey(indexType(t)))
            unsupported(sl, "assignment-pattern formatting of this type");
        std::vector<Leaf> leaves;
        structLeaves(record->type(), "", leaves);
        // A fixed integral row stored in one cell is one column too.
        // Keep its array layout for the renderer (SIR_SPEC 5.9).
        for (const auto& leaf : leaves) {
            std::vector<sir::ArrayDim> dims = leaf.dims;
            arrayElement(*leaf.type, dims);
            if (!dims.empty() && (!leaf.dims.empty() || !packedRow(*leaf.type, sl)))
                unsupported(sl, "assignment-pattern formatting of this type");
        }
        row.kind = Kind::Container;
        row.value = wrapLevels(levels, leaves.front(), sl);
        row.element = patternLayout(*t.getArrayElementType(), sl);
    } else if (t.isAssociativeArray() && printsKey(indexType(t))) {
        // '{key:value, ...} in the order of the keys (SYSTEM_TASKS.md 3.9).
        row.kind = Kind::Container;
        row.value = typeOf(t, sl);
        row.element = patternLayout(*t.getArrayElementType(), sl);
    } else if (isDynamicContainer(t)) {
        row.kind = Kind::Container;
        row.value = withoutRows(typeOf(t, sl), sl);
        const auto& element = t.isQueue() ? t.as<ast::QueueType>().elementType
                                          : t.as<ast::DynamicArrayType>().elementType;
        if (element.getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
            sir::PatternLayout inner;
            inner.kind = Kind::Container;
            inner.value = design_.typeEntry(row.value.detail).value;
            inner.element = patternLayout(*element.getArrayElementType(), sl);
            row.element = sir::PatternId{static_cast<std::uint32_t>(design_.patterns.size())};
            design_.patterns.push_back(std::move(inner));
        } else
            row.element = patternLayout(element, sl);
    } else {
        row.value = typeOf(t, sl);
        if (t.isEnum()) {
            row.kind = Kind::Enumeration;
            for (const auto& item : t.as<ast::EnumType>().values())
                row.enumerators.push_back(
                    {std::string(item.name),
                     constantFrom(item.getValue(), row.value, sl).op.asConst(), escapedName(item)});
        } else if (t.isString()) {
            row.kind = Kind::String;
        } else if (t.isFloating()) {
            row.kind = Kind::Real;
        } else if (t.isIntegral()) {
            row.kind = Kind::Integral;
        } else if (t.isClass()) {
            row.kind = Kind::Handle;  // <class name>@<ordinal> (SYSTEM_TASKS.md 3.9)
        } else if (t.isVirtualInterface()) {
            row.kind = Kind::Handle;  // <interface name>@<instance> (SYSTEM_TASKS.md 3.9)
        } else {
            unsupported(sl, "assignment-pattern formatting of this type");
        }
    }
    const sir::PatternId id{static_cast<std::uint32_t>(design_.patterns.size())};
    design_.patterns.push_back(std::move(row));
    patternLayouts_.emplace(&t, id);
    return id;
}

sir::PatternId Lowerer::textLayout() {
    sir::PatternLayout row;
    row.kind = sir::PatternLayout::Kind::String;
    row.value = {sir::TypeKind::String, 0};
    design_.patterns.push_back(std::move(row));
    return sir::PatternId{static_cast<std::uint32_t>(design_.patterns.size() - 1)};
}

Lowerer::PatternArgument Lowerer::capturePatternArgument(const ast::Expression& expression,
                                                         bool strength) {
    const auto sl = expression.sourceRange.start();
    PatternArgument argument;
    if (const auto record = recordContainer(*expression.type)) {
        // Its member containers, each captured now (SIR_SPEC.md 5.9).
        argument.layout = patternLayout(*expression.type, sl);
        const std::optional<Storage> st = storageOf(expression, sl);
        if (!st) unsupported(sl, "assignment-pattern formatting of this expression");
        for (std::uint32_t k = 0; k < leafCount(record->type()); ++k)
            argument.values.push_back(snapshotValue(loadStorage(leafAt(*st, k), sl), sl));
        return argument;
    }
    if (isAggregate(*expression.type)) {
        argument.layout = patternLayout(*expression.type, sl);
        aggregateValues(expression, *expression.type, argument.values, sl);
    } else {
        const auto captured = strength ? captureStrengthArgument(expression)
                                       : StrengthArgument{lowerExpr(expression), {}};
        Val value = captured.value;
        if (sir::isContainer(value.type)) {
            const auto plain = withoutRows(value.type, sl);
            if (plain != value.type) value = copyContainer(value, plain, sl);
        }
        argument.strength = captured.strength;
        // The vector of a union is no value to print in another way.
        const bool single =
            sir::isIntegral(value.type) || value.type.kind == sir::TypeKind::String ||
            value.type.kind == sir::TypeKind::Real || value.type.kind == sir::TypeKind::ShortReal;
        if (single && !isOverlay(*expression.type)) argument.scalar = value;
        if (sir::isIntegral(value.type) && expression.isImplicitString()) {
            // Literal-derived expressions have a string presentation for
            // %p. Keep their original packed value for other conversions
            // and monitor comparisons; perform the existing SV string cast.
            value = coerce(value, sir::Type{sir::TypeKind::String, 0}, sl);
            argument.layout = textLayout();
        } else {
            argument.layout = patternLayout(*expression.type, sl);
        }
        argument.values.push_back(value);
    }
    // A format known only at run time may show it as text (21.2.1.7).
    if (strength && expression.type->isByteArray()) {
        if (sir::isContainer(argument.values.front().type))
            argument.scalar = textOfBytes(argument.values.front(), sl);
        else {
            std::vector<sir::Operand> bytes;
            bytes.reserve(argument.values.size());
            for (const Val& value : argument.values)
                bytes.push_back(value.op);
            const auto width = static_cast<std::uint32_t>(8 * bytes.size());
            argument.scalar = coerce(emit(sir::Op::Concat, sir::u2(width), std::move(bytes), sl),
                                     sir::Type{sir::TypeKind::String, 0}, sl);
        }
    }
    return argument;
}

Val Lowerer::formatPatternArgument(const PatternArgument& argument, bool positional,
                                   slang::SourceLocation sl) {
    std::vector<sir::Operand> operands{sir::Operand::pattern(argument.layout),
                                       sir::Operand::str(positional ? "positional" : "named")};
    for (const auto& value : argument.values)
        operands.push_back(value.op);
    return emit(sir::Op::FormatPattern, sir::Type{sir::TypeKind::String, 0}, std::move(operands),
                sl);
}
void Lowerer::lowerMonitor(std::span<const ast::Expression* const> args, char radix,
                           slang::SourceLocation sl) {
    using sir::Op;
    using sir::Operand;
    std::vector<Operand> operands{
        Operand::str(radix == 'd' ? "$display" : "$display" + std::string(1, radix))};
    std::vector<Val> observed;
    lowerFormatArgs(args, operands, sl, radix, {}, &observed);
    std::optional<Val> changed;
    std::vector<std::pair<sir::FrameVarId, Val>> shown;
    for (const auto& value : observed) {
        const auto previous = newFrameVar(value.type);
        const auto last = emit(Op::Fload, value.type, {Operand::frame(previous)}, sl);
        const auto same = definitelyEqualValues(value, last, sl, true);
        const auto different = emit(Op::Lnot, sir::u2(1), {same.op}, sl);
        changed = changed ? bitOp(Op::Or, *changed, different, sl) : different;
        shown.emplace_back(previous, value);
    }
    const auto seen = newFrameVar(sir::u2(1));
    auto show = emit(Op::Lnot, sir::u2(1),
                     {emit(Op::Fload, sir::u2(1), {Operand::frame(seen)}, sl).op}, sl);
    if (changed) show = bitOp(Op::Or, show, *changed, sl);
    const auto yes = newBlock(), done = newBlock();
    terminate(Op::BrIf, {show.op, Operand::block(yes), Operand::block(done)}, sl);
    setBlock(yes);
    for (const auto& [previous, value] : shown)
        emitVoid(Op::Fstore, {Operand::frame(previous), value.op}, sl);
    emitVoid(Op::Fstore, {Operand::frame(seen), constant(sir::u2(1), 1).op}, sl);
    emitVoid(Op::Syscall, std::move(operands), sl);
    terminate(Op::Br, {Operand::block(done)}, sl);
    setBlock(done);
}
}  // namespace kirimasim::front
