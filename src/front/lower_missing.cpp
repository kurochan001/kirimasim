// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Reads of a fixed-size array with an index that names no element (IEEE
// 1800-2023 7.4.5, Table 7-1; VALUE_SEMANTICS.md 3.11). An instruction then
// gives the default of the value's type. Where the element is a structure
// whose members declare initial values (7.2.2), these are what a read gives,
// and they are decided here, for the place of a leaf.

#include "lowerer.h"
#include <algorithm>

namespace kirimasim::front {
namespace {
using sir::Op;

bool within(std::int64_t index, const sir::ArrayDim& dim) {
    return index >= std::min(dim.left, dim.right) && index <= std::max(dim.left, dim.right);
}
}  // namespace

void Lowerer::addMissed(std::vector<MissedIndex>& missed, const Val& index,
                        const sir::ArrayDim& dim, const ast::Type& element) {
    for (auto& earlier : missed)
        earlier.indices.push_back(index);
    // Every value of a narrow index can name an element.
    const auto& type = index.type;
    const bool always = !sir::isFourState(type) && !sir::isSigned(type) && type.width < 32 &&
                        within(0, dim) && within((std::int64_t{1} << type.width) - 1, dim);
    if (!always && hasMemberDefaults(element)) missed.push_back({index, dim, &element, 0, {}});
}

void Lowerer::addIndex(Place& p, const Val& index, const ast::Type*& array) {
    const auto range = array->getFixedRange();
    array = array->getArrayElementType();
    p.indices.push_back(index.op);
    addMissed(p.missed, index, {range.left, range.right}, *array);
}

void Lowerer::addIndex(Storage& s, const Val& index) {
    s.elem.push_back(index.op);
    s.dynamic = true;
    for (auto& missed : s.missed)
        missed.indices.push_back(index);
}

Lowerer::Storage Lowerer::elementAt(Storage s, std::int64_t index, const sir::ArrayDim& dim,
                                    const ast::Type& element) {
    if (within(index, dim) || !hasMemberDefaults(element)) return withIndex(std::move(s), index);
    return elementAt(std::move(s), constant(sir::s2(64), static_cast<std::uint64_t>(index)), dim,
                     element);
}

Lowerer::Storage Lowerer::elementAt(Storage s, const Val& index, const sir::ArrayDim& dim,
                                    const ast::Type& element) {
    s.elem.push_back(index.op);
    s.dynamic = true;
    addMissed(s.missed, index, dim, element);
    return s;
}

Val Lowerer::namesElement(const Val& index, const sir::ArrayDim& dim, slang::SourceLocation sl) {
    // In a signed type that holds the index and both bounds; x and z in the
    // index make the comparisons x, which is not 1.
    const auto width = std::max(index.type.width + 1, 64U);
    const bool four = sir::isFourState(index.type);
    const auto wide = four ? sir::s4(width) : sir::s2(width);
    const auto at = coerce(index, wide, sl);
    const auto bound = [&](std::int64_t value) {
        return coerce(constant(sir::s2(64), static_cast<std::uint64_t>(value)), wide, sl);
    };
    const auto bit = four ? sir::u4(1) : sir::u2(1);
    const auto low = emit(Op::Ge, bit, {at.op, bound(std::min(dim.left, dim.right)).op}, sl);
    const auto high = emit(Op::Le, bit, {at.op, bound(std::max(dim.left, dim.right)).op}, sl);
    const auto both = emit(Op::And, bit, {low.op, high.op}, sl);
    return four ? emit(Op::Ceq, sir::u2(1), {both.op, constant(bit, 1).op}, sl) : both;
}

Val Lowerer::unassigned(sir::Type type) {
    return sir::isIntegral(type) && sir::isFourState(type) ? allXConstant(type) : constant(type, 0);
}

// The value that the leaf has in a constant of the type, behind indices.
Val Lowerer::constantLeaf(const ast::Type& type, const slang::ConstantValue& value,
                          std::uint32_t leaf, std::span<const Val> indices,
                          slang::SourceLocation sl) {
    const auto& t = type.getCanonicalType();
    if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        const auto& array = t.as<ast::FixedSizeUnpackedArrayType>();
        const sir::ArrayDim dim{array.range.left, array.range.right};
        const auto elements = value.elements();
        if (indices.empty() || elements.empty())
            unsupported(sl, "the whole of an array in an element that an index may not name");
        const auto& index = indices.front();
        const auto rest = indices.subspan(1);
        // Another index that may name nothing gives the default there.
        auto found = declaredDefault(array.elementType, leaf, rest, sl);
        const auto each = [&](std::size_t k) {
            return constantLeaf(array.elementType, elements[k], leaf, rest, sl);
        };
        auto result = found ? *found : unassigned(each(0).type);
        if (std::ranges::all_of(elements, [&](const auto& one) { return one == elements[0]; }))
            return emit(Op::Select, result.type,
                        {namesElement(index, dim, sl).op, each(0).op, result.op}, sl);
        for (std::size_t k = 0; k < elements.size(); ++k) {
            const auto distance = static_cast<std::int64_t>(k);
            const auto at = dim.left <= dim.right ? dim.left + distance : dim.left - distance;
            result = emit(Op::Select, result.type,
                          {namesElement(index, {at, at}, sl).op, each(k).op, result.op}, sl);
        }
        return result;
    }
    if (const auto record = recordOf(t)) {
        std::size_t position = 0;
        for (const auto& part : record->parts()) {
            const auto count = leafCount(part.getType());
            if (leaf < count)
                return constantLeaf(part.getType(), value.elements()[position], leaf, indices, sl);
            leaf -= count;
            ++position;
        }
    }
    if (isOverlay(t)) return constantOf(t, value, sl);
    const auto held = typeOf(t, sl);
    if (held.kind == sir::TypeKind::Chandle || held.kind == sir::TypeKind::Event)
        return constant(held, 0);
    return constantFrom(value, held, sl);
}

std::optional<Val> Lowerer::declaredDefault(const ast::Type& type, std::uint32_t leaf,
                                            std::span<const Val> indices,
                                            slang::SourceLocation sl) {
    const auto& t = type.getCanonicalType();
    if (!hasMemberDefaults(t)) return std::nullopt;
    if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType)  // All its elements begin alike.
        return declaredDefault(t.as<ast::FixedSizeUnpackedArrayType>().elementType, leaf,
                               indices.empty() ? indices : indices.subspan(1), sl);
    if (isOverlay(t)) return overlayDefault(t, sl);
    const auto record = recordOf(t);
    if (!record) return std::nullopt;
    for (const auto& part : record->parts()) {
        const auto count = leafCount(part.getType());
        if (leaf >= count) {
            leaf -= count;
            continue;
        }
        const auto* initial = part.getInitializer();
        if (initial == nullptr) return declaredDefault(part.getType(), leaf, indices, sl);
        const auto* value = initial->getConstant();
        if (value == nullptr || !*value) unsupported(sl, "the default of this member");
        return constantLeaf(part.getType(), *value, leaf, indices, sl);
    }
    return std::nullopt;
}

Val Lowerer::orDefault(const std::vector<MissedIndex>& missed, Val value,
                       slang::SourceLocation sl) {
    for (const auto& one : missed)
        if (const auto other = declaredDefault(*one.element, one.leaf, one.indices, sl))
            value = emit(Op::Select, value.type,
                         {namesElement(one.index, one.dim, sl).op, value.op,
                          coerce(*other, value.type, sl).op},
                         sl);
    return value;
}

}  // namespace kirimasim::front
