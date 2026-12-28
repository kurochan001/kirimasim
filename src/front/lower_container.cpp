// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Typed dynamic-container producers (SIR_SPEC 5.8). The shared heap
// decides copying, bounds, stable cells and method diagnostics.
#include <algorithm>
#include <stdexcept>

#include "lower_expr_helpers.h"
#include "lowerer.h"

#include "slang/ast/ASTVisitor.h"

#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/syntax/AllSyntax.h"

namespace kirimasim::front {
namespace {
using sir::Op;
using sir::Operand;
using sir::Type;

const ast::Expression* methodReceiver(const ast::Expression* e) {
    if (e->kind == ast::ExpressionKind::Assignment &&
        e->as<ast::AssignmentExpression>().isLValueArg())
        return &e->as<ast::AssignmentExpression>().left();
    return e;
}
}  // namespace

bool namesLast(const ast::Expression& selector) {
    bool last = false;
    auto visitor = ast::makeVisitor([&](auto&, const ast::UnboundedLiteral&) { last = true; },
                                    [](auto&, const ast::ElementSelectExpression&) {});
    selector.visit(visitor);
    return last;
}

bool isDynamicContainer(const ast::Type& type) {
    const auto kind = type.getCanonicalType().kind;
    return kind == ast::SymbolKind::DynamicArrayType || kind == ast::SymbolKind::QueueType;
}

bool appliesBounds(const ast::Expression& e) {
    if (e.kind == ast::ExpressionKind::Conversion) {
        if (e.as<ast::ConversionExpression>().conversionKind != ast::ConversionKind::Explicit)
            return false;
    } else if (!isPattern(e) || e.syntax == nullptr ||
               e.syntax->kind != slang::syntax::SyntaxKind::AssignmentPatternExpression ||
               e.syntax->as<slang::syntax::AssignmentPatternExpressionSyntax>().type == nullptr) {
        return false;
    }
    // The members of a structure are declared alike in both types (6.22.2).
    const ast::Type* t = &e.type->getCanonicalType();
    while (t->isUnpackedArray()) {
        if (t->kind == ast::SymbolKind::QueueType && t->as<ast::QueueType>().maxBound != 0)
            return true;
        t = &t->getArrayElementType()->getCanonicalType();
    }
    return false;
}

bool changesOnlyBounds(const ast::Expression& e) {
    if (e.kind != ast::ExpressionKind::Conversion) return false;
    const auto& conversion = e.as<ast::ConversionExpression>();
    return conversion.conversionKind != ast::ConversionKind::Explicit &&
           (isDynamicContainer(*e.type) || e.type->isAssociativeArray()) &&
           conversion.operand().type->isEquivalent(*e.type);
}

Type Lowerer::associativeType(const ast::Type& type, slang::SourceLocation sl) {
    const auto& array = type.getCanonicalType().as<ast::AssociativeArrayType>();
    std::optional<sir::FixedRow> fixed;
    const Type element = elementType(array.elementType, fixed, sl);
    return associativeRow(indexType(type), element, fixed, sl,
                          ownElementDefault(array.elementType, element, sl));
}

// The associative row of a key type and an element type: also the member
// containers of an associative array of structures (SIR_SPEC.md 4.2), with
// their element default (4.3).
Type Lowerer::associativeRow(const ast::Type& index, Type element,
                             std::optional<sir::FixedRow> fixed, slang::SourceLocation sl,
                             sir::ConstId preset) {
    const auto& key = index.getCanonicalType();
    if (!sir::isIntegral(element) && !isReal(element) && element.kind != sir::TypeKind::String &&
        element.kind != sir::TypeKind::Chandle && element.kind != sir::TypeKind::VirtualInterface &&
        !sir::isClass(element) && !sir::isContainer(element))
        unsupported(sl, "associative element of this type");
    // The parts of the key before the search: an index class is registered
    // with its properties, and one of them can make the row searched for.
    auto parts = keyParts(key, sl);
    // Arrays have one row when the standard makes their types equivalent, so
    // that one can be assigned to the other (7.9.9, 6.22.2): slang keeps a
    // type object for each declaration that writes "byte unsigned", and byte
    // is also bit signed [7:0]. Queues of equivalent types can have different
    // bounds, and a key keeps to that of its own array.
    for (const auto& [id, known] : associativeKeys_) {
        const auto& row = design_.typeEntry(id);
        if (row.value == element && row.fixedRow == fixed && row.keyParts == parts &&
            key.isEquivalent(*known) && sir::sameConstant(design_, row.elementDefault, preset))
            return sir::assocType(id);
    }
    sir::TypeEntry row;
    row.kind = sir::TypeEntryKind::Assoc;
    row.name = index.toString();
    row.value = element;
    row.fixedRow = std::move(fixed);
    row.elementDefault = preset;
    if (printsKey(key)) row.keyLayout = patternLayout(key, sl);
    row.keyParts = std::move(parts);
    const auto id = sir::TypeId{static_cast<std::uint32_t>(design_.types.size())};
    design_.types.push_back(std::move(row));
    associativeKeys_.emplace_back(id, &key);
    return sir::assocType(id);
}

// The value of an assignment pattern for an associative array: the entries it
// names, and what a missing key reads, which no entry holds (7.9.11). A
// container of structures has one array for each member (SIR_SPEC.md 4.2), in
// the order of `rows`.
std::vector<Val> Lowerer::associativePattern(const ast::Expression& e,
                                             const std::optional<Record>& record,
                                             const std::vector<Type>& rows) {
    const auto sl = e.sourceRange.start();
    const auto& pattern = e.as<ast::StructuredAssignmentPatternExpression>();
    const auto& element = *e.type->getArrayElementType();
    const auto elementOf = [&](const ast::Expression& item) {
        if (record) return elementMembers(item, element, *record, rows, sl);
        const Type value = design_.typeEntry(rows.front().detail).value;
        return std::vector<Val>{snapshotValue(elementValue(item, element, value, sl), sl)};
    };
    std::vector<AssociativeEntry> entries;
    entries.reserve(pattern.indexSetters.size());
    for (const auto& setter : pattern.indexSetters) {
        auto key = associativeKey(*setter.index, *e.type, sl);
        entries.push_back({std::move(key), elementOf(*setter.expr)});
    }
    return associativeArrays(rows, entries,
                             pattern.defaultSetter != nullptr ? elementOf(*pattern.defaultSetter)
                                                              : std::vector<Val>{},
                             sl);
}

// slang's constant of an associative array, such as a parameter's.
Val Lowerer::associativeConstant(const slang::AssociativeArray& array, Type t,
                                 slang::SourceLocation sl) {
    const auto parts = design_.typeEntry(t.detail).keyParts;
    const Type element = design_.typeEntry(t.detail).value;
    std::vector<AssociativeEntry> entries;
    entries.reserve(array.size());
    for (const auto& [key, value] : array) {
        std::vector<Operand> operands;
        operands.reserve(parts.size());
        // The values of a structure or an array, one part each, in turn.
        const auto flatten = [&](const slang::ConstantValue& from, const auto& self) -> void {
            if (operands.size() == parts.size()) unsupported(sl, "an associative key constant");
            const auto part = parts[operands.size()];
            if (from.isUnpacked() && !sir::isContainer(part)) {
                for (const auto& member : from.elements())
                    self(member, self);
                return;
            }
            // Its index type has made the key what it is: an unsigned part
            // extends it with zeros, a wildcard array's too (7.8.1).
            auto one = from;
            if (one.isInteger() && !sir::isSigned(part)) one.integer().setSigned(false);
            operands.push_back(constantFrom(one, part, sl).op);
        };
        flatten(key, flatten);
        entries.push_back({std::move(operands), {constantFrom(value, element, sl)}});
    }
    std::vector<Val> fallback;
    if (!array.defaultValue.bad())
        fallback.push_back(constantFrom(array.defaultValue, element, sl));
    return associativeArrays({t}, entries, fallback, sl).front();
}

// The arrays with these entries and this default, one for each row. They are
// built in variables of their own, after every value is known, so that a
// pattern can read the array that it is assigned to.
std::vector<Val> Lowerer::associativeArrays(const std::vector<Type>& rows,
                                            const std::vector<AssociativeEntry>& entries,
                                            const std::vector<Val>& fallback,
                                            slang::SourceLocation sl) {
    std::vector<Val> result;
    result.reserve(rows.size());
    for (std::size_t k = 0; k < rows.size(); ++k) {
        const Operand row = Operand::typeRow(rows[k].detail);
        const auto made = newFrameVar(rows[k]);
        emitVoid(Op::Fstore, {Operand::frame(made), constant(rows[k], 0).op}, sl);
        const auto receiver =
            emit(Op::RefMake, sir::refType(rows[k].detail), {Operand::frame(made)}, sl).op;
        for (const auto& [key, values] : entries) {
            std::vector<Operand> operands{row, receiver};
            operands.insert(operands.end(), key.begin(), key.end());
            operands.push_back(values[k].op);
            emitVoid(Op::ContainerWrite, std::move(operands), sl);
        }
        // Last, and also without a default: the array then has the type's (7.8.6).
        std::vector<Operand> operands{row, receiver};
        if (!fallback.empty()) operands.push_back(fallback[k].op);
        emitVoid(Op::AssocDefault, std::move(operands), sl);
        result.push_back(emit(Op::Fload, rows[k], {Operand::frame(made)}, sl));
    }
    return result;
}

Val Lowerer::newArraySize(const ast::NewArrayExpression& e, slang::SourceLocation sl) {
    // The size is a longint (7.5.1), so its x and z bits become 0 (6.11.1)
    // before container.new takes it as four-state (SIR_SPEC.md).
    const Val size = coerce(lowerExpr(e.sizeExpr()), sir::s2(64), sl);
    return coerce(size, sir::s4(64), sl);
}

Type Lowerer::containerType(const ast::Type& type, slang::SourceLocation sl) {
    checkStack(sl);
    const auto& canonical = type.getCanonicalType();
    const bool queue = canonical.kind == ast::SymbolKind::QueueType;
    const auto& element = *canonical.getArrayElementType();
    std::optional<sir::FixedRow> fixed;
    const Type value = elementType(element, fixed, sl);
    if (!sir::isIntegral(value) && value.kind != sir::TypeKind::Real &&
        value.kind != sir::TypeKind::ShortReal && value.kind != sir::TypeKind::String &&
        value.kind != sir::TypeKind::Chandle && value.kind != sir::TypeKind::VirtualInterface &&
        !sir::isClass(value) && !sir::isContainer(value))
        unsupported(sl, "dynamic container element of type '" + element.toString() + "'");
    const auto bound = queue ? canonical.as<ast::QueueType>().maxBound : 0;
    const std::uint64_t capacity = bound == 0 ? 0 : std::uint64_t{bound} + 1;
    return containerRow(queue, value, capacity, fixed, ownElementDefault(element, value, sl), sl);
}

sir::ConstId Lowerer::ownElementDefault(const ast::Type& element, Type value,
                                        slang::SourceLocation sl) {
    // Only a union has a default of its own as a single value (7.3).
    if (!isOverlay(element) || !hasMemberDefaults(element)) return sir::kNone;
    return memberElementDefault({.path = "", .type = &element, .initialized = true, .own = true},
                                value, sl);
}

// The row of a queue (with its capacity, 0 for none) or a dynamic array (with
// the size of each value where they have one, heldRow, else 0) of an element
// type: also the member containers of a container of structures, with their
// element default (SIR_SPEC.md 4.3).
Type Lowerer::containerRow(bool queue, Type value, std::uint64_t capacity,
                           std::optional<sir::FixedRow> fixed, sir::ConstId preset,
                           slang::SourceLocation sl) {
    if (value.kind == sir::TypeKind::Event)
        unsupported(sl, "dynamic container element of type 'event'");
    const auto kind = queue ? sir::TypeEntryKind::Queue : sir::TypeEntryKind::DynArray;
    for (std::uint32_t i = 0; i < design_.types.size(); ++i) {
        const auto& row = design_.types[i];
        if (row.kind == kind && row.value == value &&
            (queue ? row.maxElements : row.fixedSize) == capacity && row.fixedRow == fixed &&
            sir::sameConstant(design_, row.elementDefault, preset))
            return queue ? sir::queueType(sir::TypeId{i}) : sir::dynarrayType(sir::TypeId{i});
    }
    sir::TypeEntry row;
    row.kind = kind;
    row.name = "$container" + std::to_string(design_.types.size());
    row.value = value;
    (queue ? row.maxElements : row.fixedSize) = capacity;
    row.fixedRow = std::move(fixed);
    row.elementDefault = preset;
    const sir::TypeId id{static_cast<std::uint32_t>(design_.types.size())};
    design_.types.push_back(std::move(row));
    return queue ? sir::queueType(id) : sir::dynarrayType(id);
}

// Queue bounds constrain writes to variables (7.10.5), not the temporary
// element sequence of a pattern or constructor. Ref formals can have bounds
// different from the actual destination, including at nested levels.
Type Lowerer::unboundedContainerType(Type type, slang::SourceLocation sl) {
    checkStack(sl);
    if (!sir::isContainer(type) || type.kind == sir::TypeKind::Assoc) return type;
    auto row = design_.types[type.detail.index()];
    row.value = unboundedContainerType(row.value, sl);
    row.maxElements = 0;
    for (std::uint32_t i = 0; i < design_.types.size(); ++i) {
        const auto& candidate = design_.types[i];
        if (candidate.kind == row.kind && candidate.value == row.value &&
            candidate.maxElements == 0 && candidate.fixedSize == row.fixedSize &&
            candidate.fixedRow == row.fixedRow &&
            sir::sameConstant(design_, candidate.elementDefault, row.elementDefault)) {
            type.detail = sir::TypeId{i};
            return type;
        }
    }
    row.name = "$container" + std::to_string(design_.types.size());
    type.detail = sir::TypeId{static_cast<std::uint32_t>(design_.types.size())};
    design_.types.push_back(std::move(row));
    return type;
}

// An unbounded queue of an element type, as containerType makes for a
// declared one: the messages of a mailbox (SIR_SPEC.md 7.8).
// Also the unbounded construction buffers, which preserve the complete operand
// sequence; language assignments apply the actual destination's bounds
// afterwards.
Type Lowerer::queueOf(Type element, slang::SourceLocation sl, sir::ConstId preset) {
    return containerRow(true, element, 0, std::nullopt, preset, sl);
}

std::optional<Record> recordContainer(const ast::Type& type, std::vector<ContainerLevel>* levels) {
    const ast::Type* t = &type.getCanonicalType();
    std::vector<ContainerLevel> found;
    for (;;) {
        if (t->kind == ast::SymbolKind::QueueType) {
            const auto& q = t->as<ast::QueueType>();
            found.push_back({ContainerLevel::Kind::Queue, nullptr, q.maxBound});
            t = &q.elementType.getCanonicalType();
        } else if (t->kind == ast::SymbolKind::DynamicArrayType) {
            found.push_back({ContainerLevel::Kind::DynArray, nullptr, 0});
            t = &t->as<ast::DynamicArrayType>().elementType.getCanonicalType();
        } else if (t->kind == ast::SymbolKind::AssociativeArrayType) {
            const auto& a = t->as<ast::AssociativeArrayType>();
            found.push_back({ContainerLevel::Kind::Assoc, a.indexType, 0});
            t = &a.elementType.getCanonicalType();
        } else
            break;
    }
    auto st = found.empty() ? std::nullopt : recordOf(*t);
    if (st && levels != nullptr) *levels = std::move(found);
    return st;
}

// A structure in a container whose member of a container type, or of an array
// that a container holds as one, has a default of its own (SIR_SPEC.md 4.2).
void Lowerer::refuseMemberDefault(const Leaf& leaf, slang::SourceLocation sl) {
    unsupported(sl, isFixedArray(*leaf.type)
                        ? "container of unpacked structures with array members of this type "
                          "that have a default"
                        : "container of unpacked structures with a default of a container "
                          "member");
}

// A member's type in the containers around a structure, innermost first
// (SIR_SPEC.md 4.2, dynamic containers of structures). The innermost row
// holds the member's default, so every element that a member container makes
// or reads without a value takes it, at every nesting (4.2, 4.3).
Type Lowerer::wrapLevels(const std::vector<ContainerLevel>& levels, const Leaf& leaf,
                         slang::SourceLocation sl) {
    if (leaf.preset) refuseMemberDefault(leaf, sl);
    std::vector<sir::ArrayDim> dims = leaf.dims;
    const auto& element = arrayElement(*leaf.type, dims);
    const auto row = heldRow(*leaf.type, sl);
    if (!dims.empty() && (!row || !leaf.dims.empty()))
        unsupported(sl, "container of unpacked structures with array members of this type");
    Type t = row ? row->value : typeOf(element, sl);
    // The outer container holds a row as a single member value. For
    // associative keys the declared bounds are consumed by the front's
    // selects and the entry holds the resulting integral value (4.2).
    std::optional<sir::FixedRow> fixed;
    if (row) fixed = row->row;
    sir::ConstId preset = memberElementDefault(leaf, t, sl);
    for (auto it = levels.rbegin(); it != levels.rend(); ++it) {
        if (it->kind == ContainerLevel::Kind::Assoc)
            t = associativeRow(it->key != nullptr ? *it->key : wildcardIndex(), t, std::nullopt, sl,
                               preset);
        else
            t = containerRow(it->kind == ContainerLevel::Kind::Queue, t,
                             it->bound == 0 ? 0 : std::uint64_t{it->bound} + 1, fixed, preset, sl);
        fixed.reset();
        preset = sir::kNone;
    }
    return t;
}

// The constant of a fixed-size array as the cell that holds it, of this many
// bits: its first element in the most significant ones, as packRow puts them.
std::optional<slang::ConstantValue> Lowerer::packedConstant(const slang::ConstantValue& array,
                                                            std::uint32_t width) {
    if (width > slang::SVInt::MAX_BITS) return std::nullopt;
    std::vector<slang::SVInt> elements;
    std::uint64_t bits = 0;
    const auto append = [&](auto&& self, const slang::ConstantValue& item) -> bool {
        if (item.isUnpacked())
            return std::ranges::all_of(item.elements(),
                                       [&](const auto& child) { return self(self, child); });
        if (!item.isInteger()) return false;
        bits += item.integer().getBitWidth();
        elements.push_back(item.integer());
        return true;
    };
    if (!append(append, array) || bits != width) return std::nullopt;
    return slang::SVInt::concat(elements);
}

std::vector<slang::ConstantValue> Lowerer::leafConstants(const ast::Type& type,
                                                         const slang::ConstantValue& value,
                                                         slang::SourceLocation sl) {
    const auto& t = type.getCanonicalType();
    std::vector<slang::ConstantValue> leaves;
    if (const auto record = recordOf(t)) {
        const auto parts = record->parts();
        if (record->tag() != nullptr || !value.isUnpacked() || value.size() != parts.size())
            unsupported(sl, "a constant of this structure");
        for (std::size_t k = 0; k < parts.size(); ++k)
            for (auto& leaf : leafConstants(parts[k].getType(), value.elements()[k], sl))
                leaves.push_back(std::move(leaf));
        return leaves;
    }
    if (!recordContainer(t)) return {value};
    // The same elements, or the same keys, in each member container.
    const auto& element = *t.getArrayElementType();
    leaves.assign(leafCount(t), value);
    const auto split = [&](const slang::ConstantValue& one, const auto& place) {
        if (one.bad()) return;
        const auto members = leafConstants(element, one, sl);
        for (std::size_t k = 0; k < leaves.size(); ++k)
            place(leaves[k]) = members[k];
    };
    if (value.isMap()) {
        for (const auto& [key, one] : *value.map())
            split(one, [&](slang::ConstantValue& leaf) -> auto& { return leaf.map()->at(key); });
        split(value.map()->defaultValue,
              [](slang::ConstantValue& leaf) -> auto& { return leaf.map()->defaultValue; });
    } else {
        for (std::size_t at = 0; at < value.size(); ++at)
            split(value.isQueue() ? (*value.queue())[at] : value.elements()[at],
                  [&](slang::ConstantValue& leaf) -> auto& {
                      return leaf.isQueue() ? (*leaf.queue())[at] : leaf.elements()[at];
                  });
    }
    return leaves;
}

// A member's default (7.2.2) as the element default of its container's row
// (SIR_SPEC.md 4.3): recorded only where it changes what an element holds, for
// a four-state member, whose own default --init-values replaces while a
// declared one it does not (CLI.md 2.2), or a value other than the type's
// own (Table 7-1). A handle's only constant is null, and "" is a string's own.
sir::ConstId Lowerer::memberElementDefault(const Leaf& leaf, Type member,
                                           slang::SourceLocation sl) {
    if (!leaf.initialized) return sir::kNone;
    if (leaf.value == nullptr && !leaf.own)
        unsupported(sl, "container of unpacked structures with a member default that is not a "
                        "constant");
    if (sir::isContainer(member)) refuseMemberDefault(leaf, sl);
    // A fixed member occupies one integral cell (SIR_SPEC.md 4.2, 4.3).
    // The first declared element occupies the high end, as in packRow.
    const auto given =
        storedConstant(*leaf.type, leaf.own ? leaf.type->getDefaultValue() : *leaf.value, sl);
    std::optional<slang::ConstantValue> packed;
    if (heldRow(*leaf.type, sl)) {
        packed = packedConstant(given, member.width);
        if (!packed) unsupported(sl, "a fixed array member default of this size or type");
    }
    const slang::ConstantValue& value = packed ? *packed : given;
    if (member.kind == sir::TypeKind::String) {
        if (!value.isString())
            unsupported(sl, "container of unpacked structures with a nonconstant string default");
        if (value.str().empty()) return sir::kNone;
        return stringConstant(value.str()).op.asConst();
    }
    if (!sir::isIntegral(member) && member.kind != sir::TypeKind::Real &&
        member.kind != sir::TypeKind::ShortReal) {
        if (value.isNullHandle()) return sir::kNone;
        unsupported(sl, "container of unpacked structures with a member default of this type");
    }
    // slang binds an initializer as assigned to its member (10.8), so the
    // value has the member's kind and folds without an instruction.
    const bool real = member.kind == sir::TypeKind::Real || member.kind == sir::TypeKind::ShortReal;
    if (real ? !value.isReal() && !value.isShortReal() : !value.isInteger())
        unsupported(sl, "container of unpacked structures with a member default that is not a "
                        "constant");
    const Val folded = constantFrom(value, member, sl);
    if (folded.op.kind != Operand::Kind::Const || folded.type != member)
        unsupported(sl, "container of unpacked structures with a member default that is not a "
                        "constant");
    const sir::ConstId id = folded.op.asConst();
    const auto& words = design_.constant(id).aWords;
    if (!sir::isFourState(member) && std::ranges::all_of(words, [](auto w) { return w == 0; }))
        return sir::kNone;
    return id;
}

Val Lowerer::snapshotValue(const Val& value, slang::SourceLocation sl) {
    return sir::isContainer(value.type) ? emit(Op::ContainerSnapshot, value.type, {value.op}, sl)
                                        : value;
}
Val Lowerer::copyValue(const Val& value, Type destination, slang::SourceLocation sl) {
    if (sir::isContainer(destination) && sir::isContainer(value.type))
        return copyContainer(value, destination, sl);
    return coerce(value, destination, sl);
}

// Associative arrays with equivalent indices can be assigned to each other
// (7.9.9), but the bound of a queue in the index is no part of its type's
// equivalence: entries of one array could be the same entry of the other.
void Lowerer::checkKeys(Type from, Type to, slang::SourceLocation sl) {
    while (sir::isContainer(from) && sir::isContainer(to)) {
        const auto &x = design_.typeEntry(from.detail), &y = design_.typeEntry(to.detail);
        if (x.keyParts != y.keyParts)
            unsupported(sl, "an assignment between associative arrays whose keys have "
                            "different bounds");
        from = x.value;
        to = y.value;
    }
}

// The one place that gives a container the type of another one. The heap
// copies between equivalent elements; a queue that elements were gathered in
// holds rows as plain values, which go to the rows of the array one by one.
Val Lowerer::copyContainer(const Val& value, Type want, slang::SourceLocation sl) {
    checkKeys(value.type, want, sl);
    const auto alike = [&](auto& self, Type a, Type b) -> bool {
        if (!sir::isContainer(a) || !sir::isContainer(b))
            return sir::isContainer(a) == sir::isContainer(b);
        const auto &x = design_.typeEntry(a.detail), &y = design_.typeEntry(b.detail);
        return sir::equivalentRows(x.fixedRow, y.fixedRow) && x.fixedSize == y.fixedSize &&
               self(self, x.value, y.value);
    };
    if (alike(alike, value.type, want)) return emit(Op::ContainerCopy, want, {value.op}, sl);
    const auto from = design_.typeEntry(value.type.detail), to = design_.typeEntry(want.detail);
    const bool apart = from.fixedRow && !to.fixedRow && sir::isContainer(to.value);
    if (to.fixedSize != 0)
        unsupported(sl, "conversion between arrays whose elements are arrays of different kinds");
    if (!apart && (from.fixedRow || !to.fixedRow || from.value != to.value) &&
        !(sir::isContainer(from.value) && sir::isContainer(to.value)))
        unsupported(sl, "conversion between arrays whose elements are arrays of different kinds");
    const bool queue = want.kind == sir::TypeKind::Queue;
    if (queue && to.maxElements != 0)
        // The bound applies to the whole value (7.10.5), as for other copies.
        return emit(
            Op::ContainerCopy, want,
            {copyContainer(value,
                           containerRow(true, to.value, 0, to.fixedRow, to.elementDefault, sl), sl)
                 .op},
            sl);
    const auto size = sir::u2(64);
    const auto count = emit(Op::ContainerSize, size, {value.op}, sl);
    const auto storage = newFrameVar(want);
    const auto made = queue ? constant(want, 0)
                            : emit(Op::ContainerNew, want,
                                   {coerce(count, sir::s4(64), sl).op, constant(want, 0).op}, sl);
    emitVoid(Op::Fstore, {Operand::frame(storage), made.op}, sl);
    const auto receiver =
        emit(Op::RefMake, sir::refType(want.detail), {Operand::frame(storage)}, sl);
    const auto index = newFrameVar(size);
    emitVoid(Op::Fstore, {Operand::frame(index), constant(size, 0).op}, sl);
    const auto head = newBlock(), body = newBlock(), done = newBlock();
    jump(head, sl);
    setBlock(head);
    const auto at = emit(Op::Fload, size, {Operand::frame(index)}, sl);
    const auto more = emit(Op::Lt, sir::u2(1), {at.op, count.op}, sl);
    terminate(Op::BrIf, {more.op, Operand::block(body), Operand::block(done)}, sl);
    setBlock(body);
    Val row = emit(Op::ContainerRead, from.value, {value.op, at.op}, sl);
    if (apart) {
        std::vector<Val> elements;
        unpackRow(row, from.fixedRow, elements, sl);
        std::vector<Operand> operands;
        operands.reserve(elements.size());
        for (const Val& element : elements)
            operands.push_back(element.op);
        row = emit(Op::ContainerPack, to.value, std::move(operands), sl);
    } else if (sir::isContainer(from.value))
        row = copyContainer(row, to.value, sl);
    if (queue)
        emitVoid(Op::QueuePushBack, {Operand::typeRow(want.detail), receiver.op, row.op}, sl);
    else
        emitVoid(Op::ContainerWrite, {Operand::typeRow(want.detail), receiver.op, at.op, row.op},
                 sl);
    const auto next = emit(Op::Add, size, {at.op, constant(size, 1).op}, sl);
    emitVoid(Op::Fstore, {Operand::frame(index), next.op}, sl);
    jump(head, sl);
    setBlock(done);
    return emit(Op::Fload, want, {Operand::frame(storage)}, sl);
}

Val Lowerer::selectedArray(const Place& place, slang::SourceLocation sl) {
    const bool frame = place.kind == Place::Kind::Frame ||
                       (place.kind == Place::Kind::Element && place.home == Place::Home::Frame);
    const bool slot = place.kind == Place::Kind::Slot ||
                      (place.kind == Place::Kind::Element && place.home == Place::Home::Slot);
    return referencePlace(place, false, sl,
                          (frame && b_.constants.contains(place.frame)) ||
                              (slot && constants_.contains(place.slot)));
}

Val Lowerer::referencePlace(const Place& place, bool isConst, slang::SourceLocation sl,
                            bool constant) {
    if (place.home == Place::Home::Object) return objectReference(place, isConst, sl);
    const auto type = sir::refTypeOf(place.type, isConst);
    if (place.home == Place::Home::Heap) {
        if (!place.receiver) throw std::logic_error("missing heap receiver in lowering");
        if (place.kind != Place::Kind::Element)
            unsupported(sl, "reference to a packed part of a dynamic element");
        if (place.container.kind == sir::TypeKind::Assoc) {
            // The element of the entry, created when missing (7.8.7; SIR_SPEC.md 5.8).
            std::vector<Operand> operands{Operand::typeRow(place.container.detail),
                                          place.receiver->op};
            operands.insert(operands.end(), place.indices.begin(), place.indices.end());
            return emit(Op::AssocCell, type, std::move(operands), sl);
        }
        return emit(
            Op::ContainerCell, type,
            {Operand::typeRow(place.container.detail), place.receiver->op, place.indices[0]}, sl);
    }
    const bool frame = place.kind == Place::Kind::Frame || place.kind == Place::Kind::Ref ||
                       (place.kind == Place::Kind::Element && place.home != Place::Home::Slot);
    if (place.kind != Place::Kind::Frame && place.kind != Place::Kind::Ref &&
        place.kind != Place::Kind::Slot && place.kind != Place::Kind::Element)
        unsupported(sl, "container receiver of this target");
    std::vector<Operand> args{frame ? Operand::frame(place.frame) : Operand::slot(place.slot)};
    args.insert(args.end(), place.indices.begin(), place.indices.end());
    if (constant) args.push_back(Operand::str("const"));
    if (place.virtualMember) {
        noteVirtual(place.frame, false, sl);
        if (!isConst) noteVirtual(place.frame, true, sl);
    }
    if (!frame) {
        noteRead(rangeOf(place));
        if (!isConst) noteWrite(rangeOf(place));
    }
    return emit(Op::RefMake, type, std::move(args), sl);
}

Val Lowerer::containerReference(const ast::Expression& e, bool isConst, slang::SourceLocation sl) {
    return referencePlace(placeOf(e, sl), isConst, sl);
}

Val Lowerer::indexContainer(const ast::Expression& e, slang::SourceLocation sl) {
    if (!recordContainer(*e.type)) return lowerExpr(e);
    // The first member has the same indices and keys as every other member.
    const auto members = storageOf(e, sl);
    if (!members) unsupported(sl, "indices of this container of unpacked structures");
    return loadStorage(*members, sl);
}

Val Lowerer::containerIndex(const ast::Expression& e, const Val& receiver, Type type,
                            slang::SourceLocation sl) {
    if (!namesLast(e) || substitutions_.contains(&e)) return lowerExpr(e);
    const auto value = receiver.type.kind == sir::TypeKind::Ref
                           ? emit(Op::LoadRef, type, {receiver.op}, sl)
                           : receiver;
    const auto size = emit(Op::ContainerSize, sir::u2(64), {value.op}, sl);
    queueLast_.push_back(emit(Op::Sub, sir::s4(64),
                              {coerce(size, sir::s4(64), sl).op, constant(sir::s4(64), 1).op}, sl));
    try {
        const auto index = lowerExpr(e);
        queueLast_.pop_back();
        return index;
    } catch (...) {
        queueLast_.pop_back();
        throw;
    }
}

void Lowerer::appendContainerSequence(Type buffer, const Val& receiver, const Val& source,
                                      slang::SourceLocation sl) {
    const auto count = emit(Op::ContainerSize, sir::u2(64), {source.op}, sl);
    appendContainerRange(buffer, receiver, source, constant(sir::u2(64), 0), count, sl);
}

void Lowerer::appendContainerRange(Type buffer, const Val& receiver, const Val& source,
                                   const Val& first, const Val& limit, slang::SourceLocation sl) {
    const auto element = design_.types[buffer.detail.index()].value;
    const auto from = design_.types[source.type.detail.index()].value;
    const auto index = newFrameVar(first.type);
    emitVoid(Op::Fstore, {Operand::frame(index), first.op}, sl);
    const auto condition = newBlock(), body = newBlock(), done = newBlock();
    jump(condition, sl);
    setBlock(condition);
    const auto current = emit(Op::Fload, first.type, {Operand::frame(index)}, sl);
    const auto test = emit(Op::Lt, sir::isFourState(first.type) ? sir::u4(1) : sir::u2(1),
                           {current.op, limit.op}, sl);
    terminate(Op::BrIf, {test.op, Operand::block(body), Operand::block(done)}, sl);
    setBlock(body);
    const auto value = emit(Op::ContainerRead, from, {source.op, current.op}, sl);
    emitVoid(Op::QueuePushBack,
             {Operand::typeRow(buffer.detail), receiver.op, coerce(value, element, sl).op}, sl);
    const auto next = emit(Op::Add, first.type, {current.op, constant(first.type, 1).op}, sl);
    emitVoid(Op::Fstore, {Operand::frame(index), next.op}, sl);
    jump(condition, sl);
    setBlock(done);
}

// Queue slices clamp signed bounds without truncating wide unsigned
// indices. Unknown comparisons take no loop iterations (7.10.1).
Val Lowerer::lowerQueueSlice(const ast::Expression& expression, slang::SourceLocation sl) {
    const auto& slice = expression.as<ast::RangeSelectExpression>();
    const auto type = unboundedContainerType(typeOf(*slice.type, sl), sl);
    return coerce(
        queueSlices(slice, {snapshotValue(lowerExpr(slice.value()), sl)}, {type}, sl).front(), type,
        sl);
}

std::vector<Val> Lowerer::queueSlices(const ast::RangeSelectExpression& slice,
                                      const std::vector<Val>& sources,
                                      const std::vector<Type>& types, slang::SourceLocation sl) {
    // The slices of one queue, or of the member queues of one of structures.
    if (slice.getSelectionKind() != ast::RangeSelectionKind::Simple)
        unsupported(sl, "indexed queue slice");
    const auto& source = sources.front();
    auto first = containerIndex(slice.left(), source, source.type, sl);
    auto last = containerIndex(slice.right(), source, source.type, sl);
    const auto width = std::max({65U, first.type.width + (sir::isSigned(first.type) ? 0U : 1U),
                                 last.type.width + (sir::isSigned(last.type) ? 0U : 1U)});
    const auto bound = sir::s4(width);
    first = coerce(first, bound, sl);
    last = coerce(last, bound, sl);
    const auto zero = constant(bound, 0), one = constant(bound, 1);
    const auto count = coerce(emit(Op::ContainerSize, sir::u2(64), {source.op}, sl), bound, sl);
    const auto end = emit(Op::Sub, bound, {count.op, one.op}, sl);
    const auto negative = emit(Op::Lt, sir::u4(1), {first.op, zero.op}, sl);
    first = emit(Op::Select, bound, {negative.op, zero.op, first.op}, sl);
    const auto excess = emit(Op::Gt, sir::u4(1), {last.op, end.op}, sl);
    last = emit(Op::Select, bound, {excess.op, end.op, last.op}, sl);
    const auto limit = emit(Op::Add, bound, {last.op, one.op}, sl);
    const auto buffers = elementBuffers(gatheringQueues(types, sl), sl);
    std::vector<Val> slices;
    slices.reserve(buffers.size());
    for (std::size_t k = 0; k < buffers.size(); ++k) {
        appendContainerRange(buffers[k].type, buffers[k].receiver, sources[k], first, limit, sl);
        slices.push_back(bufferValue(buffers[k], sl));
    }
    return slices;
}

// Conditional arrays compare complete elements with ==, keeping an element
// only when equality is definitely true (VALUE_SEMANTICS 3.9/3.14). Nested
// containers compare their contents, never the implementation's handles.
Val Lowerer::definitelyEqualValues(const Val& left, const Val& right, slang::SourceLocation sl,
                                   bool caseEquality) {
    checkStack(sl);
    if (!sir::isContainer(left.type)) {
        const auto equal = compareValues(
            caseEquality && sir::isIntegral(left.type) ? Op::Ceq : Op::Eq, left, right, sl);
        return emit(Op::Ceq, sir::u2(1), {equal.op, constant(equal.type, 1).op}, sl);
    }
    if (left.type.kind == sir::TypeKind::Assoc) {
        // Entries have keys, not positions: the comparison of whole arrays reads them.
        const auto whole = compareContainerValues({left}, {right}, caseEquality, sl);
        return emit(Op::Ceq, sir::u2(1), {whole.op, constant(whole.type, 1).op}, sl);
    }
    const auto element = design_.types[left.type.detail.index()].value;
    const auto indexType = sir::u2(64);
    const auto count = emit(Op::ContainerSize, indexType, {left.op}, sl);
    const auto other = emit(Op::ContainerSize, indexType, {right.op}, sl);
    const auto equalSize = emit(Op::Eq, sir::u2(1), {count.op, other.op}, sl);
    const auto index = newFrameVar(indexType);
    emitVoid(Op::Fstore, {Operand::frame(index), constant(indexType, 0).op}, sl);
    const auto head = newBlock(), body = newBlock(), advance = newBlock(), yes = newBlock(),
               no = newBlock(), done = newBlock();
    const auto result = blockParam(done, sir::u2(1));
    terminate(Op::BrIf, {equalSize.op, Operand::block(head), Operand::block(no)}, sl);
    setBlock(head);
    const auto current = emit(Op::Fload, indexType, {Operand::frame(index)}, sl);
    const auto more = emit(Op::Lt, sir::u2(1), {current.op, count.op}, sl);
    terminate(Op::BrIf, {more.op, Operand::block(body), Operand::block(yes)}, sl);
    setBlock(body);
    const auto a = emit(Op::ContainerRead, element, {left.op, current.op}, sl);
    const auto b = emit(Op::ContainerRead, element, {right.op, current.op}, sl);
    const auto same = definitelyEqualValues(a, b, sl, caseEquality);
    terminate(Op::BrIf, {same.op, Operand::block(advance), Operand::block(no)}, sl);
    setBlock(advance);
    const auto next = emit(Op::Add, indexType, {current.op, constant(indexType, 1).op}, sl);
    emitVoid(Op::Fstore, {Operand::frame(index), next.op}, sl);
    jump(head, sl);
    setBlock(yes);
    terminate(Op::Br, {Operand::block(done, 1), constant(sir::u2(1), 1).op}, sl);
    setBlock(no);
    terminate(Op::Br, {Operand::block(done, 1), constant(sir::u2(1), 0).op}, sl);
    setBlock(done);
    return result;
}

std::vector<Val> Lowerer::mergeContainerConditional(const std::vector<Val>& left,
                                                    const std::vector<Val>& right,
                                                    const std::vector<Val>& defaults,
                                                    slang::SourceLocation sl) {
    struct Member {
        Type element;
        Type buffer;
        sir::FrameVarId storage;
        Val receiver;
    };
    std::vector<Member> members;
    for (const Val& value : left) {
        const auto entry = design_.types[value.type.detail.index()];
        const auto element = entry.value;
        const auto buffer = queueOf(element, sl, entry.elementDefault);
        const auto storage = newFrameVar(buffer);
        emitVoid(Op::Fstore, {Operand::frame(storage), constant(buffer, 0).op}, sl);
        const auto receiver =
            emit(Op::RefMake, sir::refType(buffer.detail), {Operand::frame(storage)}, sl);
        members.push_back({element, buffer, storage, receiver});
    }
    const auto indexType = sir::u2(64);
    const auto count = emit(Op::ContainerSize, indexType, {left.front().op}, sl);
    const auto other = emit(Op::ContainerSize, indexType, {right.front().op}, sl);
    const auto equalSize = emit(Op::Eq, sir::u2(1), {count.op, other.op}, sl);
    const auto index = newFrameVar(indexType);
    emitVoid(Op::Fstore, {Operand::frame(index), constant(indexType, 0).op}, sl);
    const auto head = newBlock(), body = newBlock(), keep = newBlock(), fallback = newBlock(),
               append = newBlock(), done = newBlock();
    // Unequal lengths take the default value of the whole array: empty.
    terminate(Op::BrIf, {equalSize.op, Operand::block(head), Operand::block(done)}, sl);
    setBlock(head);
    const auto current = emit(Op::Fload, indexType, {Operand::frame(index)}, sl);
    const auto more = emit(Op::Lt, sir::u2(1), {current.op, count.op}, sl);
    terminate(Op::BrIf, {more.op, Operand::block(body), Operand::block(done)}, sl);
    setBlock(body);
    // An element is one value: a structure is kept only when every member is
    // equal (11.4.11).
    const auto n = static_cast<std::uint32_t>(members.size());
    std::vector<Operand> kept{Operand::block(append, n)}, initial{Operand::block(append, n)};
    Val equal{};
    for (std::size_t k = 0; k < members.size(); ++k) {
        const auto a = emit(Op::ContainerRead, members[k].element, {left[k].op, current.op}, sl);
        const auto b = emit(Op::ContainerRead, members[k].element, {right[k].op, current.op}, sl);
        const auto same = definitelyEqualValues(a, b, sl);
        equal = k == 0 ? same : emit(Op::And, sir::u2(1), {equal.op, same.op}, sl);
        kept.push_back(a.op);
    }
    std::vector<Val> values;
    values.reserve(members.size());
    for (const auto& member : members)
        values.push_back(blockParam(append, member.element));
    terminate(Op::BrIf, {equal.op, Operand::block(keep), Operand::block(fallback)}, sl);
    setBlock(keep);
    terminate(Op::Br, std::move(kept), sl);
    setBlock(fallback);
    for (std::size_t k = 0; k < members.size(); ++k) {
        const auto element = members[k].element;
        // A member's default has the bounds of its declaration, the elements
        // of the merge none: only the assignment applies them (7.10.5).
        initial.push_back((!defaults.empty() ? coerce(defaults[k], element, sl)
                           : element.kind == sir::TypeKind::String ? stringConstant("")
                           : sir::isFourState(element)             ? allXConstant(element)
                                                                   : constant(element, 0))
                              .op);
    }
    terminate(Op::Br, std::move(initial), sl);
    setBlock(append);
    for (std::size_t k = 0; k < members.size(); ++k)
        emitVoid(Op::QueuePushBack,
                 {Operand::typeRow(members[k].buffer.detail), members[k].receiver.op, values[k].op},
                 sl);
    const auto next = emit(Op::Add, indexType, {current.op, constant(indexType, 1).op}, sl);
    emitVoid(Op::Fstore, {Operand::frame(index), next.op}, sl);
    jump(head, sl);
    setBlock(done);
    std::vector<Val> merged;
    merged.reserve(members.size());
    for (std::size_t k = 0; k < members.size(); ++k)
        merged.push_back(
            coerce(emit(Op::Fload, members[k].buffer, {Operand::frame(members[k].storage)}, sl),
                   left[k].type, sl));
    return merged;
}

std::vector<Val> Lowerer::conditionalContainers(
    const ast::ConditionalExpression& expression, const std::vector<Type>& types,
    slang::function_ref<std::vector<Val>(const ast::Expression&)> evaluate,
    const std::vector<Val>& defaults, slang::SourceLocation sl) {
    auto condition = conditionalPredicate(expression);
    condition = emit(Op::Truth, sir::isFourState(condition.type) ? sir::u4(1) : sir::u2(1),
                     {condition.op}, sl);
    if (branchCoverage_) hitConditional(expression, condition);
    const auto first = newBlock(), notOne = newBlock(), second = newBlock(), both = newBlock(),
               done = newBlock();
    std::vector<Val> results;
    results.reserve(types.size());
    for (const Type& type : types)
        results.push_back(blockParam(done, type));
    const auto leave = [&](const std::vector<Val>& values) {
        std::vector<Operand> args{Operand::block(done, static_cast<std::uint32_t>(values.size()))};
        for (const Val& value : values)
            args.push_back(value.op);
        terminate(Op::Br, std::move(args), sl);
    };
    const auto branch = [&](const ast::Expression& e) {
        auto values = evaluate(e);
        for (std::size_t k = 0; k < values.size(); ++k)
            values[k] = snapshotValue(coerce(values[k], types[k], sl), sl);
        return values;
    };
    const auto one = emit(Op::Ceq, sir::u2(1), {condition.op, constant(condition.type, 1).op}, sl);
    terminate(Op::BrIf, {one.op, Operand::block(first), Operand::block(notOne)}, sl);
    setBlock(notOne);
    const auto zero = emit(Op::Ceq, sir::u2(1), {condition.op, constant(condition.type, 0).op}, sl);
    terminate(Op::BrIf, {zero.op, Operand::block(second), Operand::block(both)}, sl);
    setBlock(first);
    leave(branch(expression.left()));
    setBlock(second);
    leave(branch(expression.right()));
    setBlock(both);
    // Capture the entire left value before evaluating the right expression.
    const auto left = branch(expression.left());
    const auto right = branch(expression.right());
    if (types.front().kind == sir::TypeKind::Assoc) {
        // Associative arrays are not combined by element: equal ones are
        // kept, and others give an empty one (11.4.11, table 7-1).
        const auto same = compareContainerValues(left, right, false, sl);
        const auto equal = emit(Op::Ceq, sir::u2(1), {same.op, constant(same.type, 1).op}, sl);
        const auto keep = newBlock(), empty = newBlock();
        terminate(Op::BrIf, {equal.op, Operand::block(keep), Operand::block(empty)}, sl);
        setBlock(keep);
        leave(left);
        setBlock(empty);
        std::vector<Val> none;
        none.reserve(types.size());
        for (const Type& type : types)
            none.push_back(constant(type, 0));
        leave(none);
    } else if (sir::isIntegral(types.front())) {
        // Unions are equal or not as a whole (11.4.11).
        const auto same = emit(Op::Ceq, sir::u2(1), {left.front().op, right.front().op}, sl);
        leave(
            {emit(Op::Select, types.front(), {same.op, left.front().op, defaults.front().op}, sl)});
    } else
        leave(mergeContainerConditional(left, right, defaults, sl));
    setBlock(done);
    return results;
}

Val Lowerer::lowerContainerConditional(const ast::ConditionalExpression& expression,
                                       slang::SourceLocation sl) {
    // Expressions retain all values; only a language assignment applies the
    // actual destination's bounds, including the bounds of nested queues.
    const auto type = unboundedContainerType(typeOf(*expression.type, sl), sl);
    return conditionalContainers(
               expression, {type},
               [&](const ast::Expression& e) { return std::vector<Val>{lowerExpr(e)}; }, {}, sl)
        .front();
}

std::vector<Val> Lowerer::conditionalMembers(const ast::ConditionalExpression& expression,
                                             const Record& record, const std::vector<Type>& rows,
                                             slang::SourceLocation sl) {
    // The default of an element includes its members' own (7.2.2).
    std::vector<Val> defaults;
    const auto& element = *expression.type->getArrayElementType();
    if (!recordContainer(element).has_value()) {
        Stores stores;
        assignConstantAggregate(tempStorage(element, sl), element, element.getDefaultValue(),
                                stores, sl);
        for (const auto& [place, value] : stores)
            defaults.push_back(value);
        // One value for each member container, as the elements have.
        packMemberRows(record, defaults, sl);
    }
    std::vector<Type> types;
    types.reserve(rows.size());
    for (const Type& row : rows)
        types.push_back(unboundedContainerType(row, sl));
    auto values = conditionalContainers(
        expression, types,
        [&](const ast::Expression& e) { return memberContainers(e, record, types, sl); }, defaults,
        sl);
    for (std::size_t k = 0; k < rows.size(); ++k)
        values[k] = coerce(values[k], rows[k], sl);
    return values;
}

Val Lowerer::lowerContainerValue(const ast::Expression& e) {
    Val elements = containerElements(e);
    if (!appliesBounds(e)) return elements;
    const auto sl = e.sourceRange.start();
    return coerce(elements, typeOf(*e.type, sl), sl);
}

// The elements of such a value, all of them.
Val Lowerer::containerElements(const ast::Expression& e) {
    if (regroupsBits(e)) return castValue(e);
    const auto sl = e.sourceRange.start();
    const auto type = unboundedContainerType(typeOf(*e.type, sl), sl);
    const auto element = design_.types[type.detail.index()].value;
    if (e.kind == ast::ExpressionKind::NewArray) {
        const auto& array = e.as<ast::NewArrayExpression>();
        const auto size = newArraySize(array, sl);
        const auto init =
            array.initExpr() ? snapshotValue(lowerExpr(*array.initExpr()), sl) : constant(type, 0);
        return emit(Op::ContainerNew, type, {size.op, init.op}, sl);
    }
    if (isPattern(e)) {
        std::vector<Operand> values;
        for (const auto* item : patternElements(e))
            values.push_back(
                snapshotValue(elementValue(*item, *e.type->getArrayElementType(), element, sl), sl)
                    .op);
        return emit(Op::ContainerPack, type, std::move(values), sl);
    }
    if (e.kind == ast::ExpressionKind::Conversion) {
        const auto& source = e.as<ast::ConversionExpression>().operand();
        // A stream into a queue or dynamic array, or cast to such a type
        // (VALUE_SEMANTICS.md 8).
        if (const auto* stream = streamIn(source))
            return streamValue(streamBits(*stream, sl), type, sl);
        if (isDynamicContainer(*source.type)) return coerce(lowerExpr(source), type, sl);
        // The elements of rows are joined below.
        const bool rows =
            design_.typeEntry(type.detail).fixedRow.has_value() || rowSize(element) != 0;
        if (const auto array = rows ? std::nullopt : arrayTarget(source)) {
            std::vector<Place> elements;
            arrayPlaces(baseOf(*array), array->indices, elements);
            std::vector<Operand> values;
            values.reserve(elements.size());
            for (const auto& place : elements)
                values.push_back(snapshotValue(coerce(loadPlace(place, sl), element, sl), sl).op);
            return emit(Op::ContainerPack, type, std::move(values), sl);
        }
    }
    // A concatenation, or a fixed-size array that no single slot holds.
    const ast::Expression* source = &e;
    if (e.kind == ast::ExpressionKind::Conversion &&
        e.as<ast::ConversionExpression>().conversionKind != ast::ConversionKind::BitstreamCast &&
        e.as<ast::ConversionExpression>().operand().type->getCanonicalType().kind ==
            ast::SymbolKind::FixedSizeUnpackedArrayType)
        source = &e.as<ast::ConversionExpression>().operand();
    if (source != &e || e.kind == ast::ExpressionKind::Concatenation)
        return coerce(
            joinedElements(*source, *e.type->getArrayElementType(), gatheringQueues({type}, sl), sl)
                .front(),
            type, sl);
    unsupported(sl, "dynamic container value of this expression kind");
}

std::optional<Val> Lowerer::lowerContainerMethod(const ast::CallExpression& call,
                                                 slang::SourceLocation sl) {
    if (const auto array = lowerArrayMethod(call, sl)) return array;
    if (!call.isSystemCall() || call.arguments().empty()) return std::nullopt;
    const auto args = call.arguments();
    const auto& self = *methodReceiver(args[0]);
    const bool associative =
        self.type->getCanonicalType().kind == ast::SymbolKind::AssociativeArrayType;
    if (!associative && !isDynamicContainer(*self.type)) return std::nullopt;
    const std::string_view name = call.getSubroutineName();
    const auto& builtin = std::get<ast::CallExpression::SystemCallInfo>(call.subroutine);
    if (builtin.subroutine.get() !=
        builtin.scope->getCompilation().getSystemMethod(self.type->getCanonicalType().kind, name))
        return std::nullopt;
    if (const auto record = recordContainer(*self.type)) {
        // A container of structures: its member containers (SIR_SPEC.md 4.2).
        const auto st = storageOf(self, sl);
        if (!st) unsupported(sl, "method of this container of unpacked structures");
        std::vector<Storage> members;
        members.reserve(leafCount(record->type()));
        for (std::uint32_t k = 0; k < leafCount(record->type()); ++k)
            members.push_back(leafAt(*st, k));
        if (associative) return lowerAssociativeMethod(call, self, sl, &members);
        return lowerStructQueueMethod(call, *record, members, sl);
    }
    if (associative) return lowerAssociativeMethod(call, self, sl);
    const auto type = typeOf(*self.type, sl);
    const auto element = design_.types[type.detail.index()].value;
    if (name == "size" && args.size() == 1) {
        const auto value = lowerExpr(self);
        return coerce(emit(Op::ContainerSize, sir::u2(64), {value.op}, sl), typeOf(*call.type, sl),
                      sl);
    }
    if (name != "delete" && name != "insert" && name != "push_front" && name != "push_back" &&
        name != "pop_front" && name != "pop_back")
        unsupported(sl, "dynamic container method '" + std::string(name) + "'");
    const auto receiver = containerReference(self, false, sl);
    const auto argument = [&](const ast::Expression& e) {
        return snapshotValue(elementValue(e, *self.type->getArrayElementType(), element, sl), sl);
    };
    std::vector<Operand> operands{Operand::typeRow(type.detail), receiver.op};
    Op op = Op::ContainerClear;
    if (name == "delete") {
        if (args.size() == 2) {
            op = Op::QueueErase;
            operands.push_back(
                coerce(containerIndex(*args[1], receiver, type, sl), sir::s4(32), sl).op);
        }
    } else if (name == "insert") {
        op = Op::QueueInsert;
        // These methods take an integer formal (7.10.2), unlike a queue
        // element selector: truncate and sign the argument before bounds.
        operands.push_back(
            coerce(containerIndex(*args[1], receiver, type, sl), sir::s4(32), sl).op);
        operands.push_back(argument(*args[2]).op);
    } else if (name == "push_front" || name == "push_back") {
        op = name == "push_front" ? Op::QueuePushFront : Op::QueuePushBack;
        operands.push_back(argument(*args[1]).op);
    } else {
        op = name == "pop_front" ? Op::QueuePopFront : Op::QueuePopBack;
        return emit(op, element, std::move(operands), sl);
    }
    emitVoid(op, std::move(operands), sl);
    return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
}

// The built-in methods of an associative array (7.9; SIR_SPEC.md 5.8, "P5.1
// associative arrays with integral and string keys"). A key argument is
// converted to the key type; first, last, next and prev assign the key of
// the entry they find to their index variable and return 1, or -1 when the
// variable is integral and narrower than the key (7.9.8), and return 0 and
// leave it unchanged when there is no such entry.
Val Lowerer::lowerAssociativeMethod(const ast::CallExpression& call, const ast::Expression& self,
                                    slang::SourceLocation sl, const std::vector<Storage>* members) {
    const auto args = call.arguments();
    const std::string_view name = call.getSubroutineName();
    // For a container of structures, the member containers: the first
    // answers, and delete applies to every one (SIR_SPEC.md 4.2).
    const auto type = members != nullptr ? storageType(members->front()) : typeOf(*self.type, sl);
    // delete changes the array: it is evaluated once, as a reference that
    // the key is looked up through too.
    std::optional<Val> changed;
    if (name == "delete" && members == nullptr) changed = containerReference(self, false, sl);
    const auto selfValue = [&] {
        return members != nullptr ? loadStorage(members->front(), sl)
               : changed          ? emit(Op::LoadRef, type, {changed->op}, sl)
                                  : lowerExpr(self);
    };
    const auto parts = design_.typeEntry(type.detail).keyParts;
    const Type result = call.type->isVoid() ? sir::voidType() : typeOf(*call.type, sl);
    Val none{Operand::temp(sir::TempId{0}), sir::voidType()};
    // assoc.find with the receiver's value and the key an argument gives.
    const auto find = [&](const ast::Expression& key) {
        std::vector<Operand> operands{selfValue().op};
        const auto parts = associativeKey(key, *self.type, sl);
        operands.insert(operands.end(), parts.begin(), parts.end());
        return emit(Op::AssocFind, sir::s2(64), std::move(operands), sl);
    };
    if ((name == "num" || name == "size") && args.size() == 1)
        return coerce(emit(Op::ContainerSize, sir::u2(64), {selfValue().op}, sl), result, sl);
    if (name == "exists" && args.size() == 2) {
        const auto at = find(*args[1]);
        return coerce(emit(Op::Ge, sir::u2(1), {at.op, constant(sir::s2(64), 0).op}, sl), result,
                      sl);
    }
    if (name == "delete" && args.size() <= 2) {
        // Every member container holds the same keys in the same order, so
        // the entry is at the same position in each.
        const std::optional<Val> at =
            args.size() == 2 ? std::optional<Val>(find(*args[1])) : std::nullopt;
        const auto erase = [&](Type row, const Val& receiver) {
            if (at)
                emitVoid(Op::AssocErase, {Operand::typeRow(row.detail), receiver.op, at->op}, sl);
            else
                emitVoid(Op::ContainerClear, {Operand::typeRow(row.detail), receiver.op}, sl);
        };
        if (changed)
            erase(type, *changed);
        else
            for (const Storage& member : *members)
                erase(storageType(member), referencePlace(storagePlace(member), false, sl));
        return none;
    }
    const bool firstOrLast = name == "first" || name == "last";
    if ((!firstOrLast && name != "next" && name != "prev") || args.size() != 2)
        unsupported(sl, "associative array method '" + std::string(name) + "'");
    // The variable takes the whole key: a structure's or an array's in the
    // single places of its leaves.
    const auto& written = *methodReceiver(args[1]);
    std::optional<TargetCapture> target;
    std::vector<Place> places;
    if (isAggregate(*written.type)) {
        const auto storage = storageOf(written, sl);
        if (!storage) unsupported(sl, "this variable for an associative key");
        storagePlaces(*storage, *written.type, places, sl);
    } else
        target = captureTarget(written, sl);
    const auto variable = target ? typeOf(*written.type, sl) : sir::voidType();
    Val array, at, found;
    if (firstOrLast) {
        array = selfValue();
        const auto n = emit(Op::ContainerSize, sir::u2(64), {array.op}, sl);
        found = emit(Op::Ne, sir::u2(1), {n.op, constant(sir::u2(64), 0).op}, sl);
        at = name == "first" ? constant(sir::u2(64), 0)
                             : emit(Op::Sub, sir::u2(64), {n.op, constant(sir::u2(64), 1).op}, sl);
    } else {
        std::vector<Operand> search;
        if (target)
            search.push_back(keyValue(loadTarget(*target), parts[0], sl).op);
        else
            for (std::size_t k = 0; k < places.size(); ++k)
                search.push_back(keyValue(loadPlace(places[k], sl), parts[k], sl).op);
        array = selfValue();
        search.insert(search.begin(), array.op);
        const auto p = emit(name == "next" ? Op::AssocNext : Op::AssocPrev, sir::s2(64),
                            std::move(search), sl);
        found = emit(Op::Ge, sir::u2(1), {p.op, constant(sir::s2(64), 0).op}, sl);
        at = coerce(p, sir::u2(64), sl);
    }
    const bool narrower =
        sir::isIntegral(variable) && sir::isIntegral(parts[0]) && variable.width < parts[0].width;
    const auto assign = newBlock();
    const auto done = newBlock();
    const Val answer = blockParam(done, result);
    terminate(Op::BrIf,
              {found.op, Operand::block(assign), Operand::block(done, 1), constant(result, 0).op},
              sl);
    setBlock(assign);
    const auto key = [&](std::size_t k) {
        return emit(Op::ContainerRead, parts[k],
                    {array.op, Operand::str("key"), at.op, constant(sir::u2(32), k).op}, sl);
    };
    if (target) storeTarget(*target, copyValue(key(0), variable, sl), sl);
    for (std::size_t k = 0; k < places.size(); ++k)
        storePlace(places[k], copyValue(key(k), places[k].type, sl), false, sl);
    terminate(Op::Br,
              {Operand::block(done, 1), constant(result, narrower ? ~std::uint64_t{0} : 1).op}, sl);
    setBlock(done);
    return answer;
}

// The type of the container a storage leaf names, without lowering anything:
// a member container, or its element through the dynamic selects.
Type Lowerer::storageType(const Storage& st) {
    Type t = st.object ? design_.classes[st.field.declaring.index()].fields[st.field.index].type
             : st.frame
                 ? (frameVar(st.var).type.kind == sir::TypeKind::Ref ? frameVar(st.var).target
                                                                     : frameVar(st.var).type)
                 : design_.slot(st.slot).type;
    for (std::size_t k = 0; k < st.selects.size(); ++k)
        t = design_.typeEntry(t.detail).value;
    return t;
}

// The methods of a queue or dynamic array of structures (7.5.2, 7.10.2),
// applied to every member container (SIR_SPEC.md 4.2); size answers from the
// first. An element argument is taken apart into its members first.
Val Lowerer::lowerStructQueueMethod(const ast::CallExpression& call, const Record& record,
                                    const std::vector<Storage>& members, slang::SourceLocation sl) {
    const auto args = call.arguments();
    const std::string_view name = call.getSubroutineName();
    Val none{Operand::temp(sir::TempId{0}), sir::voidType()};
    if (name == "size" && args.size() == 1)
        return coerce(
            emit(Op::ContainerSize, sir::u2(64), {loadStorage(members.front(), sl).op}, sl),
            typeOf(*call.type, sl), sl);
    if (name != "delete" && name != "insert" && name != "push_front" && name != "push_back" &&
        name != "pop_front" && name != "pop_back")
        unsupported(sl, "dynamic container method '" + std::string(name) + "'");
    std::vector<Val> receivers;
    std::vector<Type> rows;
    for (const Storage& member : members) {
        rows.push_back(storageType(member));
        receivers.push_back(referencePlace(storagePlace(member), false, sl));
    }
    std::optional<Val> index;
    if ((name == "delete" && args.size() == 2) || name == "insert")
        index =
            coerce(containerIndex(*args[1], receivers.front(), rows.front(), sl), sir::s4(32), sl);
    std::vector<Val> values;
    if (name == "insert" || name == "push_front" || name == "push_back") {
        // One element: a structure, or a container of them.
        const auto& element = *methodReceiver(args[0])->type->getArrayElementType();
        values = elementMembers(*args[name == "insert" ? 2 : 1], element, record, rows, sl);
    }
    for (std::size_t k = 0; k < members.size(); ++k) {
        std::vector<Operand> operands{Operand::typeRow(rows[k].detail), receivers[k].op};
        const Type element = design_.typeEntry(rows[k].detail).value;
        if (name == "delete") {
            if (index) operands.push_back(index->op);
            emitVoid(index ? Op::QueueErase : Op::ContainerClear, std::move(operands), sl);
        } else if (name == "insert") {
            if (!index) throw std::logic_error("insert without an index");
            operands.push_back(index->op);
            operands.push_back(values[k].op);
            emitVoid(Op::QueueInsert, std::move(operands), sl);
        } else if (name == "push_front" || name == "push_back") {
            operands.push_back(values[k].op);
            emitVoid(name == "push_front" ? Op::QueuePushFront : Op::QueuePushBack,
                     std::move(operands), sl);
        } else
            emit(name == "pop_front" ? Op::QueuePopFront : Op::QueuePopBack, element,
                 std::move(operands), sl);
    }
    return none;
}

bool Lowerer::structContainerPop(const ast::Expression& e, std::vector<Val>& out,
                                 slang::SourceLocation sl) {
    // q.pop_front() or q.pop_back() of a queue of structures, as a value: the
    // element's members, taken out of every member container (7.10.2.6).
    if (e.kind != ast::ExpressionKind::Call) return false;
    const auto& call = e.as<ast::CallExpression>();
    const std::string_view name = call.getSubroutineName();
    if (!call.isSystemCall() || call.arguments().size() != 1 ||
        (name != "pop_front" && name != "pop_back"))
        return false;
    const auto& self = *methodReceiver(call.arguments()[0]);
    const auto record = recordContainer(*self.type);
    if (!record || self.type->getCanonicalType().kind != ast::SymbolKind::QueueType) return false;
    const auto st = storageOf(self, sl);
    if (!st) unsupported(sl, "method of this container of unpacked structures");
    for (std::uint32_t k = 0; k < leafCount(record->type()); ++k) {
        const Storage member = leafAt(*st, k);
        const Type row = storageType(member);
        const auto receiver = referencePlace(storagePlace(member), false, sl);
        const auto& entry = design_.typeEntry(row.detail);
        const auto value = emit(name == "pop_front" ? Op::QueuePopFront : Op::QueuePopBack,
                                entry.value, {Operand::typeRow(row.detail), receiver.op}, sl);
        unpackRow(value, entry.fixedRow, out, sl);
    }
    return true;
}

void Lowerer::allocateEntry(const Place& place, slang::SourceLocation sl) {
    // A read and a write in one statement (an increment, a compound
    // assignment) of a missing associative entry make it first, with the
    // element's default (7.8.7): assoc.cell, whose reference is not kept,
    // so that the read finds the entry and the write goes through its key.
    if (place.home != Place::Home::Heap || place.container.kind != sir::TypeKind::Assoc) return;
    Place element = place;
    element.kind = Place::Kind::Element;
    element.type = place.heapElement;
    referencePlace(element, false, sl);
}

Val Lowerer::objectReference(const Place& place, bool isConst, slang::SourceLocation sl) {
    // The one place that makes object.ref (SIR_SPEC.md 5.8): the cell of a
    // property, of a leaf of a structure property or of an element of either,
    // of any type but an event.
    if (place.kind != Place::Kind::Element) unsupported(sl, "reference to a part of a property");
    if (!place.receiver) throw std::logic_error("missing class receiver in lowering");
    const auto& field = design_.classes[place.container.object.index()].fields[place.leaf];
    const Type type = field.type;
    if (type.kind == sir::TypeKind::Event || field.constant)
        unsupported(sl, "reference to a class property of this type");
    std::vector<Operand> args{Operand::classField({place.container.object, place.leaf}),
                              place.receiver->op};
    args.insert(args.end(), place.indices.begin(), place.indices.end());
    // A fixed array is named by its first element, as in refTo.
    for (std::size_t d = place.indices.size(); d < field.dims.size(); ++d)
        args.push_back(
            constant(sir::s2(64), static_cast<std::uint64_t>(std::int64_t{field.dims[d].left})).op);
    return emit(Op::ObjectRef, sir::refTypeOf(type, isConst), std::move(args), sl);
}
}  // namespace kirimasim::front
