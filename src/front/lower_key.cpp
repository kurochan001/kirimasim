// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The keys of associative arrays (IEEE 1800-2023 7.8.1 to 7.8.5; SIR_SPEC.md
// 5.8): the parts of an index type, the values that an index expression gives
// for them, and the places of a loop variable that takes them.

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;
using sir::Type;

namespace {

/// The widest index of the arrays with a wildcard index type.
class WildcardIndices : public ast::ASTVisitor<WildcardIndices, ast::VisitFlags::AllGood> {
public:
    void handle(const ast::ElementSelectExpression& select) {
        note(*select.value().type, select.selector());
        visitDefault(select);
    }
    void handle(const ast::CallExpression& call) {
        // exists and delete, which take an index as their second argument.
        const auto args = call.arguments();
        if (call.isSystemCall() && args.size() == 2) note(*args[0]->type, *args[1]);
        visitDefault(call);
    }
    void handle(const ast::StructuredAssignmentPatternExpression& pattern) {
        for (const auto& setter : pattern.indexSetters)
            note(*pattern.type, *setter.index);
        visitDefault(pattern);
    }
    slang::bitwidth_t width = 64;

private:
    void note(const ast::Type& array, const ast::Expression& index) {
        if (array.isAssociativeArray() && array.getAssociativeIndexType() == nullptr &&
            index.type->isIntegral())
            width = std::max(width, index.type->getBitWidth());
    }
};

}  // namespace

// An index of a wildcard array is a number, whatever the size of the
// expression that gives it (7.8.1). So one type that holds the widest index
// expression of the design is the index type of every such array.
const ast::Type& Lowerer::wildcardIndex() {
    if (wildcardIndex_ == nullptr) {
        WildcardIndices indices;
        auto& compilation = root_->getCompilation();
        root_->visit(indices);
        wildcardIndex_ = &compilation.getType(indices.width, ast::IntegralFlags::Unsigned);
    }
    return *wildcardIndex_;
}

const ast::Type& Lowerer::indexType(const ast::Type& array) {
    const auto* index = array.getAssociativeIndexType();
    return index != nullptr ? *index : wildcardIndex();
}

// One part for each single value in the key: the members of a structure and
// the elements of a fixed-size array in turn, as aggregateValues gives them.
std::vector<Type> Lowerer::keyParts(const ast::Type& key, slang::SourceLocation sl) {
    constexpr std::size_t kMost = std::size_t{1} << 16;
    const auto& t = key.getCanonicalType();
    std::vector<Type> parts;
    const auto add = [&](const ast::Type& inner, std::size_t times) {
        const auto some = keyParts(inner, sl);
        if (times > (kMost - parts.size()) / std::max<std::size_t>(some.size(), 1))
            unsupported(sl, "an associative key of this many values");
        for (std::size_t k = 0; k < times; ++k)
            parts.insert(parts.end(), some.begin(), some.end());
    };
    if (const auto record = recordOf(t)) {
        if (record->tag() != nullptr) unsupported(sl, "a tagged union as an associative key");
        for (const auto& field : record->parts())
            add(field.getType(), 1);
    } else if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        const auto& array = t.as<ast::FixedSizeUnpackedArrayType>();
        add(array.elementType, array.range.width());
    } else if (isOverlay(t)) {
        unsupported(sl, "a union as an associative key");
    } else {
        parts.push_back(typeOf(t, sl));
        if (!sir::isKeyPart(parts.back())) unsupported(sl, "associative key field of this type");
    }
    return parts;
}

// Whether an assignment pattern can show the key. A class key has none, as
// its order is that of object identity (UNSPECIFIED_BEHAVIOR J8), and no
// format prints an event or a chandle.
bool Lowerer::printsKey(const ast::Type& key) {
    const auto prints = [](const ast::Type& type, const auto& self) -> bool {
        const auto& t = type.getCanonicalType();
        if (t.isEvent() || t.isCHandle()) return false;
        if (const auto record = recordOf(t))
            return std::ranges::all_of(record->parts(), [&](const Record::Part& field) {
                return self(field.getType(), self);
            });
        if (t.isAssociativeArray() && t.getAssociativeIndexType() != nullptr &&
            (t.getAssociativeIndexType()->isClass() || !self(*t.getAssociativeIndexType(), self)))
            return false;
        return !t.isUnpackedArray() || self(*t.getArrayElementType(), self);
    };
    return !key.isClass() && prints(key, prints);
}

std::vector<Operand> Lowerer::associativeKey(const ast::Expression& key, const ast::Type& array,
                                             slang::SourceLocation sl) {
    if (const auto it = capturedKeys_.find(&key); it != capturedKeys_.end()) return it->second;
    if (array.getAssociativeIndexType() == nullptr) {
        // Self-determined, unsigned, and invalid with an X or Z (7.8.1).
        const auto& type = *key.type;
        const auto width = wildcardIndex().getBitWidth();
        if (type.getBitWidth() > width) unsupported(sl, "a wildcard index of this width");
        const auto own = integral(type.isFourState(), false, type.getBitWidth());
        return {
            coerce(coerce(lowerExpr(key), own, sl), integral(type.isFourState(), false, width), sl)
                .op};
    }
    const auto& index = indexType(array);
    std::vector<Val> values;
    if (isAggregate(index))
        aggregateValues(key, index, values, sl);
    else {
        const Type part = typeOf(*key.type, sl);
        values.push_back(sir::isIntegral(part) ? integralKey(key, part, sl) : lowerExpr(key));
    }
    std::vector<Operand> operands;
    operands.reserve(values.size());
    const auto parts = keyParts(index, sl);
    for (std::size_t k = 0; k < values.size(); ++k)
        operands.push_back(sir::isContainer(values[k].type) ? keyValue(values[k], parts[k], sl).op
                                                            : values[k].op);
    return operands;
}

// A value as the part of a key. A container is copied, as the key is the
// value that it has now, and takes the type of the part: an equivalent type
// can have another bound (6.22.2, 7.10.5).
Val Lowerer::keyValue(const Val& value, Type part, slang::SourceLocation sl) {
    if (!sir::isContainer(part)) return coerce(value, part, sl);
    return value.type == part ? snapshotValue(value, sl) : copyContainer(value, part, sl);
}

// A 4-state index expression with X or Z is invalid, before its cast to
// the index type (7.8.4): the key of type `part` keeps the X and Z bits of
// the expression that an implicit conversion would clear. A 2-state key
// part takes it as the 4-state type of its width and sign (SIR_SPEC.md
// 5.8), and a key whose conversion casts bits away is all x when the
// expression has X or Z.
Val Lowerer::integralKey(const ast::Expression& key, Type part, slang::SourceLocation sl) {
    const ast::Expression* from = &key;
    if (key.kind == ast::ExpressionKind::Conversion &&
        key.as<ast::ConversionExpression>().isImplicit())
        from = &key.as<ast::ConversionExpression>().operand();
    if (!from->type->isIntegral() || !from->type->isFourState() || !sir::isIntegral(part) ||
        part.detail != sir::kNone)
        return coerce(lowerExpr(key), part, sl);
    const Val v = lowerExpr(*from);
    Val k = coerce(v, integral(true, sir::isSigned(part), part.width), sl);
    if (v.type.width > part.width) {
        // 0, or x when the expression has an X or Z bit: added, it makes
        // every bit of the key x (11.4.3).
        const Type bit = integral(true, false, 1);
        const Val parity = emit(Op::Rxor, bit, {v.op}, sl);
        const Val unknown = emit(Op::Xor, bit, {parity.op, parity.op}, sl);
        k = emit(Op::Add, k.type, {k.op, coerce(unknown, k.type, sl).op}, sl);
    }
    return k;
}

// The places of a foreach loop's variable, one for each part of the key.
std::vector<Lowerer::Place> Lowerer::keyPlaces(const ast::VariableSymbol& iterator,
                                               slang::SourceLocation sl) {
    const auto& type = iterator.getType();
    Storage variable;
    variable.frame = true;
    variable.var =
        recordElement(type).has_value() ? structFrameVars(iterator, sl) : frameVarOf(iterator, sl);
    std::vector<Place> places;
    storagePlaces(variable, type, places, sl);
    return places;
}

// The current key of the loop as the parts of a key of `array`.
std::vector<Operand> Lowerer::currentKey(const std::vector<Place>& key, Type array,
                                         slang::SourceLocation sl) {
    const auto parts = design_.typeEntry(array.detail).keyParts;
    std::vector<Operand> operands;
    operands.reserve(parts.size());
    for (std::size_t k = 0; k < parts.size(); ++k)
        operands.push_back(keyValue(loadPlace(key[k], sl), parts[k], sl).op);
    return operands;
}

}  // namespace kirimasim::front
