// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The elements that the source of a whole-array assignment gives, from the
// left: an unpacked array concatenation (IEEE 1800-2023 10.10), or an array
// whose size is known only at run time (7.6). VALUE_SEMANTICS.md 3.13.

#include <algorithm>
#include <concepts>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;
using sir::Type;

bool isFixedArray(const ast::Type& type) {
    return type.getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType;
}

namespace {

/// Whether a container holds elements of this type in one cell each: arrays
/// of a fixed size, of any number of dimensions, of single values (5.8).
bool isHeldRow(const ast::Type& type) {
    const ast::Type* element = &type;
    while (isFixedArray(*element))
        element = element->getArrayElementType();
    return element != &type && !isOverlay(*element) && !recordOf(*element) &&
           !recordContainer(*element);
}

bool isQueueOrDynamic(const ast::Type& type) {
    const auto kind = type.getCanonicalType().kind;
    return kind == ast::SymbolKind::DynamicArrayType || kind == ast::SymbolKind::QueueType;
}

/// Whether an expression converts an array and gives its elements as they
/// are, each converted alone. A bit-stream cast (6.24.3) groups the bits anew,
/// a fixed size has to be checked, and a bounded queue drops elements.
const ast::ConversionExpression* elementwise(const ast::Expression& e) {
    if (e.kind != ast::ExpressionKind::Conversion) return nullptr;
    const auto& conversion = e.as<ast::ConversionExpression>();
    const auto& from = conversion.operand().type->getCanonicalType();
    const auto& to = e.type->getCanonicalType();
    if (conversion.conversionKind == ast::ConversionKind::BitstreamCast || appliesBounds(e) ||
        !from.isUnpackedArray() || (isFixedArray(to) && !isFixedArray(from)) ||
        (to.kind == ast::SymbolKind::QueueType && to.as<ast::QueueType>().maxBound != 0))
        return nullptr;
    return &conversion;
}

/// The array that an expression gives, without such conversions around it.
const ast::Expression& wholeArray(const ast::Expression& e) {
    const ast::Expression* r = &e;
    while (const auto* conversion = elementwise(*r))
        r = &conversion->operand();
    return *r;
}

/// The source of a fixed-size target: behind the conversion to its type the
/// array itself, whose size is then compared with the target's (7.6).
const ast::Expression& sourceOf(const ast::Expression& rhs) {
    const auto& source = wholeArray(rhs);
    if (source.kind != ast::ExpressionKind::Conversion) return source;
    const auto& conversion = source.as<ast::ConversionExpression>();
    return conversion.conversionKind != ast::ConversionKind::BitstreamCast &&
                   isQueueOrDynamic(*conversion.operand().type)
               ? wholeArray(conversion.operand())
               : source;
}

/// A slice of a queue or dynamic array whose type has a fixed size (7.4.6).
const ast::RangeSelectExpression* fixedSlice(const ast::Expression& e) {
    if (e.kind != ast::ExpressionKind::RangeSelect || !isFixedArray(*e.type)) return nullptr;
    const auto& slice = e.as<ast::RangeSelectExpression>();
    return isQueueOrDynamic(*slice.value().type) ? &slice : nullptr;
}

/// The items of a source: those of a concatenation, or the source itself.
std::vector<const ast::Expression*> itemsOf(const ast::Expression& source) {
    if (source.kind != ast::ExpressionKind::Concatenation) return {&source};
    const auto items = source.as<ast::ConcatenationExpression>().operands();
    return {items.begin(), items.end()};
}

/// Whether the number of elements that a source gives is known only at run
/// time.
bool sizedAtRunTime(const ast::Expression& source, const ast::Type& element) {
    return std::ranges::any_of(itemsOf(source), [&](const ast::Expression* item) {
        return !element.isEquivalent(*item->type) && !isFixedArray(*wholeArray(*item).type);
    });
}

/// Whether evaluating an expression can copy an array of another size into a
/// fixed-size one, outside the arguments of its calls.
bool copiesUnknownSize(const ast::Expression& e) {
    bool found = false;
    auto visitor = ast::makeVisitor(
        [&](auto& self, const std::derived_from<ast::Expression> auto& x) {
            if (found) return;
            if (isFixedArray(*x.type)) {
                const auto& source = sourceOf(x);
                found = (source.kind == ast::ExpressionKind::Concatenation ||
                         isQueueOrDynamic(*source.type)) &&
                        sizedAtRunTime(source, *x.type->getArrayElementType());
            }
            if (!found) self.visitDefault(x);
        },
        [&](auto& self, const ast::CallExpression& call) {
            if (call.isSystemCall()) self.visitDefault(call);
        });
    e.visit(visitor);
    return found;
}

}  // namespace

// --- Sizes that differ (7.6) -------------------------------------------------

Lowerer::SizeCheck::SizeCheck(Lowerer& lower, const ast::Expression& source,
                              slang::SourceLocation sl)
    : lower_(lower), outer_(lower.b_.sizesFit) {
    if (copiesUnknownSize(source)) {
        const auto type = sir::u2(1);
        fits_ = lower.newFrameVar(type);
        lower.emitVoid(Op::Fstore, {Operand::frame(*fits_), lower.constant(type, 1).op}, sl);
    }
    lower.b_.sizesFit = fits_;
}

void Lowerer::SizeCheck::branch(sir::FrameVarId fits, sir::BlockId write, sir::BlockId skip,
                                slang::SourceLocation sl) {
    const auto flag = lower_.emit(Op::Fload, sir::u2(1), {Operand::frame(fits)}, sl);
    lower_.terminate(Op::BrIf, {flag.op, Operand::block(write), Operand::block(skip)}, sl);
}

// The one place that compares the sizes. An assignment that waits for the
// answer skips its writes (SizeCheck); without one, the variable being made
// gets the default value of each element.
void Lowerer::checkSourceSize(std::vector<Val>& containers, std::int64_t length,
                              slang::SourceLocation sl) {
    const auto size = sir::u2(64);
    const auto count = emit(Op::ContainerSize, size, {containers.front().op}, sl);
    const auto same = emit(Op::Eq, sir::u2(1),
                           {count.op, constant(size, static_cast<std::uint64_t>(length)).op}, sl);
    const auto error = newBlock(), next = newBlock();
    terminate(Op::BrIf, {same.op, Operand::block(next), Operand::block(error)}, sl);
    setBlock(error);
    emitVoid(Op::Syscall,
             {Operand::str("$error"), scopeOperand(),
              Operand::str("the source array has not as many elements as its fixed-size target")},
             sl, sir::ErrorOrigin::Explicit);
    if (b_.sizesFit)
        emitVoid(Op::Fstore, {Operand::frame(*b_.sizesFit), constant(sir::u2(1), 0).op}, sl);
    jump(next, sl);
    setBlock(next);
    if (b_.sizesFit) return;
    for (auto& container : containers)
        container = emit(Op::Select, container.type,
                         {same.op, container.op, constant(container.type, 0).op}, sl);
}

// --- Elements that are fixed-size arrays -------------------------------------

std::optional<Lowerer::HeldRow> Lowerer::heldRow(const ast::Type& element,
                                                 slang::SourceLocation sl) {
    if (!isFixedArray(element)) return std::nullopt;
    std::vector<sir::ArrayDim> dims;
    const auto& scalar = arrayElement(element, dims);
    if (!scalar.isIntegral() && !isOverlay(scalar)) {
        if (!isHeldRow(element)) return std::nullopt;
        const auto& item = *element.getArrayElementType();
        const auto inner = heldRow(item, sl);
        const auto value = inner ? inner->value : typeOf(item, sl);
        const std::size_t size = element.getFixedRange().width();
        const auto each = inner ? inner->count : 1;
        if (each > UINT32_MAX / size) return std::nullopt;
        return HeldRow{.row = std::nullopt,
                       .value = containerRow(false, value, size, std::nullopt, sir::kNone, sl),
                       .count = size * each};
    }
    const auto leaf = typeOf(scalar, sl);
    std::uint64_t width = leaf.width;
    for (const auto& d : dims) {
        const auto size = std::max(d.left, d.right) - std::min(d.left, d.right) + 1;
        if (width == 0 || width > UINT32_MAX / static_cast<std::uint64_t>(size))
            return std::nullopt;
        width *= static_cast<std::uint64_t>(size);
    }
    // Each member column contains a single value in declaration order.
    // A multidimensional member uses a linear descriptor for its leaves.
    // The AST supplies each original range at a select or reference.
    const auto count = width / leaf.width;
    if (dims.size() > 1 && count > INT32_MAX) return std::nullopt;
    const auto range = element.getFixedRange();
    const auto left = dims.size() == 1 ? range.left : 0;
    const auto right = dims.size() == 1 ? range.right : static_cast<std::int32_t>(count - 1);
    return HeldRow{.row = sir::FixedRow{left, right, leaf},
                   .value = {sir::isFourState(leaf) ? sir::u4(static_cast<std::uint32_t>(width))
                                                    : sir::u2(static_cast<std::uint32_t>(width))},
                   .count = static_cast<std::size_t>(count)};
}

// The type of the cell of a container's element. One that is a fixed-size array
// is in a single cell, and `fixed` says what it holds (SIR_SPEC.md 5.8).
Type Lowerer::elementType(const ast::Type& element, std::optional<sir::FixedRow>& fixed,
                          slang::SourceLocation sl) {
    if (!isFixedArray(element)) return typeOf(element, sl);
    const auto held = isHeldRow(element) ? heldRow(element, sl) : std::nullopt;
    if (!held) unsupported(sl, "fixed dynamic-array row with this size or element type");
    fixed = held->row;
    std::vector<sir::ArrayDim> dims;
    arrayElement(element, dims);
    if (fixed && dims.size() > 1) fixed->dims = std::move(dims);
    return held->value;
}

// The element at the left bound comes first in a container, and is in the most
// significant bits of a packed value, where a select from the row finds it.
Val Lowerer::packRow(std::span<const Val> elements, Type value, slang::SourceLocation sl) {
    if (const auto size = rowSize(value); size != 0) {
        const auto item = design_.typeEntry(value.detail).value;
        if (elements.empty() || elements.size() % size != 0)
            unsupported(sl,
                        "conversion between arrays whose elements are arrays of different kinds");
        const auto each = elements.size() / static_cast<std::size_t>(size);
        std::vector<Operand> items;
        for (std::size_t at = 0; at < elements.size(); at += each)
            items.push_back((rowSize(item) != 0 ? packRow(elements.subspan(at, each), item, sl)
                                                : copyValue(elements[at], item, sl))
                                .op);
        return emit(Op::ContainerPack, value, std::move(items), sl);
    }
    std::vector<Operand> bits;
    bits.reserve(elements.size());
    for (const auto& element : elements) {
        if (!sir::isIntegral(element.type))
            unsupported(sl,
                        "conversion between arrays whose elements are arrays of different kinds");
        const auto width = element.type.width;
        bits.push_back(
            coerce(element, sir::isFourState(value) ? sir::u4(width) : sir::u2(width), sl).op);
    }
    if (bits.size() == 1) return coerce(elements.front(), value, sl);
    return emit(Op::Concat, value, std::move(bits), sl);
}

void Lowerer::unpackRow(const Val& value, const std::optional<sir::FixedRow>& row,
                        std::vector<Val>& out, slang::SourceLocation sl) {
    if (!row) {
        const auto size = rowSize(value.type);
        if (size == 0) {
            out.push_back(value);
            return;
        }
        const auto item = design_.typeEntry(value.type.detail).value;
        for (std::uint64_t at = 0; at < size; ++at)
            unpackRow(emit(Op::ContainerRead, item, {value.op, constant(sir::u2(64), at).op}, sl),
                      std::nullopt, out, sl);
        return;
    }
    const auto width = row->leaf.width;
    const auto bits = sir::isFourState(row->leaf) ? sir::u4(width) : sir::u2(width);
    for (auto lsb = value.type.width; lsb != 0;) {
        lsb -= width;
        out.push_back(coerce(emit(Op::Partsel, bits, {value.op, constant(sir::u2(32), lsb).op}, sl),
                             row->leaf, sl));
    }
}

Lowerer::Storage Lowerer::unpackedRow(const Val& value, const ast::Type& type,
                                      slang::SourceLocation sl) {
    const auto row = heldRow(type, sl);
    if (!row) unsupported(sl, "an unpacked array as a value");
    const auto storage = tempStorage(type, sl);
    std::vector<Val> values;
    std::vector<Place> places;
    unpackRow(value, row->row, values, sl);
    storagePlaces(storage, type, places, sl);
    for (std::size_t k = 0; k < values.size(); ++k)
        storePlace(places[k], values[k], false, sl);
    return storage;
}

void Lowerer::packMemberRows(const Record& record, std::vector<Val>& values,
                             slang::SourceLocation sl) {
    std::vector<Leaf> leaves;
    structLeaves(record.type(), "", leaves);
    std::size_t first = 0;
    std::vector<Val> members;
    members.reserve(leaves.size());
    for (const auto& leaf : leaves) {
        const auto row = memberRow(leaf, sl);
        const std::size_t count = row ? row->count : 1U;
        if (count > values.size() - first) unsupported(sl, "structure value of another shape");
        members.push_back(row ? packRow(std::span(values).subspan(first, count), row->value, sl)
                              : values[first]);
        first += count;
    }
    if (first != values.size()) unsupported(sl, "structure value of another shape");
    values.swap(members);
}

bool Lowerer::isRow(const ast::Expression& e) const {
    if (!isFixedArray(*e.type)) return false;
    // A fixed member of a selected record uses its own member container.
    // Walk nested unpacked members to find the enclosing selection.
    if (isUnpackedMember(e)) {
        const auto* base = &e;
        while (isUnpackedMember(*base))
            base = &base->as<ast::MemberAccessExpression>().value();
        // What an array method's iterator stands for (7.12).
        if (const auto* named = base->as_if<ast::NamedValueExpression>()) {
            const auto item = iterators_.find(&named->symbol);
            const auto* storage =
                item == iterators_.end() ? nullptr : std::get_if<Storage>(&item->second);
            return storage != nullptr && !storage->selects.empty();
        }
        const auto* selected = base->as_if<ast::ElementSelectExpression>();
        return selected && recordContainer(*selected->value().type);
    }
    if (e.kind == ast::ExpressionKind::Call && e.as<ast::CallExpression>().isSystemCall()) {
        const auto name = e.as<ast::CallExpression>().getSubroutineName();
        return (name == "pop_front" || name == "pop_back") && isHeldRow(*e.type);
    }
    if (e.kind != ast::ExpressionKind::ElementSelect) return false;
    const auto& from = *e.as<ast::ElementSelectExpression>().value().type;
    if (isFixedArray(from)) return isRow(e.as<ast::ElementSelectExpression>().value());
    return (isQueueOrDynamic(from) || from.isAssociativeArray()) && isHeldRow(*e.type);
}

bool Lowerer::isRowElement(const ast::Expression& e) const {
    return e.kind == ast::ExpressionKind::ElementSelect &&
           isRow(e.as<ast::ElementSelectExpression>().value());
}

Val Lowerer::rowValue(const ast::Expression& e, slang::SourceLocation sl) {
    if (isUnpackedMember(e)) {
        const auto member = storageOf(e, sl);
        if (!member) unsupported(sl, "array member of this structure");
        return loadStorage(*member, sl);
    }
    return e.kind == ast::ExpressionKind::Call ? lowerExpr(e) : lowerElementSelect(e);
}

void Lowerer::rowValues(const ast::Expression& e, std::vector<Val>& out, slang::SourceLocation sl) {
    const auto row = heldRow(*e.type, sl);
    if (!row) unsupported(sl, "an unpacked array as a value");
    unpackRow(rowValue(e, sl), row->row, out, sl);
}

void Lowerer::rowPlaces(const ast::Expression& e, std::vector<Place>& out,
                        slang::SourceLocation sl) {
    rowPlaces(placeOf(e, sl), *e.type, out, sl);
}

void Lowerer::rowPlaces(const Place& whole, const ast::Type& array, std::vector<Place>& out,
                        slang::SourceLocation sl) {
    // The elements are parts of the packed value, or elements of the container
    // that is the value, from its left end. storeEach writes all of them as
    // the one element of the container that they are.
    const auto row = heldRow(array, sl);
    if (!row) unsupported(sl, "an unpacked array as a target");
    const bool cell = whole.kind == Place::Kind::Element && whole.home == Place::Home::Heap;
    const auto count = static_cast<std::uint32_t>(row->count);
    ++rowsPlaced_;
    if (!row->row) {
        if (!cell) unsupported(sl, "an unpacked array as a target");
        auto leaf = row->value;
        while (rowSize(leaf) != 0)
            leaf = design_.typeEntry(leaf.detail).value;
        for (std::uint32_t at = 0; at < count; ++at) {
            Place part = whole;
            part.type = leaf;
            part.part = {rowsPlaced_, at, count};
            out.push_back(std::move(part));
        }
        return;
    }
    const auto type = row->row->leaf;
    const auto width = type.width;
    for (std::uint32_t at = 0; at < count; ++at) {
        Place part = narrow(whole, std::int64_t{count - at - 1} * width, width, sl);
        part.type = sir::isFourState(type) ? sir::u4(width) : sir::u2(width);
        if (cell) part.part = {rowsPlaced_, at, count};
        out.push_back(std::move(part));
    }
}

Lowerer::Place Lowerer::rowOf(const Place& part) {
    Place whole;
    whole.kind = Place::Kind::Element;
    whole.home = Place::Home::Heap;
    whole.indices = part.indices;
    whole.type = whole.heapElement = part.heapElement;
    whole.receiver = part.receiver;
    whole.container = part.container;
    return whole;
}

Lowerer::Place Lowerer::rowItem(const Place& part, slang::SourceLocation sl) {
    if (!part.part) throw std::logic_error("a place that is no part of a row");
    Place item = rowOf(part);
    auto at = part.part->at, left = part.part->count;
    while (const auto size = static_cast<std::uint32_t>(rowSize(item.type))) {
        left /= size;
        item = containerElement(item, constant(sir::u2(64), at / left), sl);
        at %= left;
    }
    return item;
}

Lowerer::Place Lowerer::containerElement(const Place& array, const Val& position,
                                         slang::SourceLocation sl) {
    Place item;
    item.kind = Place::Kind::Element;
    item.home = Place::Home::Heap;
    item.container = array.type;
    item.receiver = selectedArray(array, sl);
    item.indices = {position.op};
    item.type = item.heapElement = design_.typeEntry(array.type.detail).value;
    return item;
}

void Lowerer::storeEach(const Stores& stores, bool nonblocking, slang::SourceLocation sl,
                        const std::optional<Val>& delay, EventNbaCapture* event) {
    // The number of stores from `first` on that write a whole array, or 0.
    const auto wholeRow = [&](std::size_t first) -> std::size_t {
        const auto& part = stores[first].first.part;
        if (!part || part->count > stores.size() - first) return 0;
        for (std::uint32_t at = 0; at < part->count; ++at)
            if (stores[first + at].first.part != Place::RowPart{part->row, at, part->count})
                return 0;
        return part->count;
    };
    for (std::size_t at = 0; at < stores.size();) {
        const auto& [place, value] = stores[at];
        const auto count = wholeRow(at);
        if (count == 0) {
            storePlace(place, value, nonblocking, sl, delay, event);
            ++at;
            continue;
        }
        std::vector<Val> values;
        values.reserve(count);
        for (std::size_t k = 0; k < count; ++k)
            values.push_back(coerce(stores[at + k].second, stores[at + k].first.type, sl));
        storePlace(rowOf(place), packRow(values, place.heapElement, sl), nonblocking, sl, delay,
                   event);
        at += count;
    }
}

Val Lowerer::elementValue(const ast::Expression& e, const ast::Type& element, Type value,
                          slang::SourceLocation sl) {
    if (!isFixedArray(element))
        return sir::isContainer(value) ? lowerExpr(e) : coerce(lowerExpr(e), value, sl);
    std::vector<Val> values;
    Stores stores;
    assignAggregate(tempStorage(element, sl), element, e, stores, sl);
    for (const auto& store : stores)
        values.push_back(store.second);
    return packRow(values, value, sl);
}

// --- The items ---------------------------------------------------------------

// The one place that says what an item is: one element, or an array that
// gives its elements from the left (10.10).
Lowerer::SourceItem Lowerer::sourceItem(const ast::Expression& e, const ast::Type& element,
                                        slang::SourceLocation sl) {
    SourceItem item;
    // slang has converted single elements, nested arrays among them, to the
    // target's element type.
    if (element.isEquivalent(*e.type)) {
        item.single = &e;
        item.count = 1;
        return item;
    }
    const auto& source = wholeArray(e);
    if (!source.type->getCanonicalType().isUnpackedArray())
        unsupported(sl, "unpacked concatenation operand of this form");
    item.element = source.type->getArrayElementType();
    if (isFixedArray(*source.type))
        item.count =
            static_cast<std::int64_t>(source.type->getCanonicalType().getFixedRange().width());
    if (const auto* slice = fixedSlice(source); slice != nullptr && item.count) {
        const bool down = slice->getSelectionKind() == ast::RangeSelectionKind::IndexedDown;
        item.first =
            movedPosition(slicePosition(slice->left(), sl), down ? 1 - *item.count : 0, sl);
        const auto& array = slice->value();
        if (const auto record = recordContainer(*array.type))
            item.containers = memberContainers(array, *record, containerRows(*array.type, sl), sl);
        else
            item.containers = {lowerExpr(array)};
        return item;
    }
    if (isFixedArray(*source.type)) {
        item.fixed = storageOf(source, e.sourceRange.start(), true);
        if (!item.fixed) {
            // A value that no variable holds, such as a typed pattern.
            item.fixed = tempStorage(*source.type, sl);
            Stores stores;
            assignAggregate(*item.fixed, *source.type, source, stores, sl);
            flushStores(stores, false, sl);
        }
        return item;
    }
    if (const auto record = recordContainer(*source.type)) {
        item.containers = memberContainers(source, *record, containerRows(*source.type, sl), sl);
    } else {
        item.containers = {lowerExpr(source)};
    }
    item.type = source.type;
    return item;
}

void Lowerer::sourceValues(const SourceItem& item, std::int64_t k, const ast::Type& element,
                           std::vector<Val>& out, slang::SourceLocation sl) {
    if (item.single != nullptr) {
        if (!isAggregate(element)) {
            out.push_back(lowerExpr(*item.single));
            return;
        }
        Stores stores;
        assignAggregate(tempStorage(element, sl), element, *item.single, stores, sl);
        for (const auto& store : stores)
            out.push_back(store.second);
    } else if (item.fixed) {
        storageValues(nthAt(*item.fixed, k, sl), *item.element, out, sl);
    } else if (item.first) {
        const auto at = movedPosition(*item.first, k, sl);
        for (const auto& from : item.containers) {
            const auto entry = design_.typeEntry(from.type.detail);
            unpackRow(emit(Op::ContainerRead, entry.value, {from.op, at.op}, sl), entry.fixedRow,
                      out, sl);
        }
    }
}

void Lowerer::eachPosition(const Val& count, slang::function_ref<void(const Val&)> body,
                           slang::SourceLocation sl) {
    const auto size = sir::u2(64);
    const auto position = newFrameVar(size);
    emitVoid(Op::Fstore, {Operand::frame(position), constant(size, 0).op}, sl);
    const auto head = newBlock(), inside = newBlock(), done = newBlock();
    jump(head, sl);
    setBlock(head);
    const auto at = emit(Op::Fload, size, {Operand::frame(position)}, sl);
    const auto more = emit(Op::Lt, sir::u2(1), {at.op, count.op}, sl);
    terminate(Op::BrIf, {more.op, Operand::block(inside), Operand::block(done)}, sl);
    setBlock(inside);
    body(at);
    const auto next = emit(Op::Add, size, {at.op, constant(size, 1).op}, sl);
    emitVoid(Op::Fstore, {Operand::frame(position), next.op}, sl);
    jump(head, sl);
    setBlock(done);
}

void Lowerer::appendAssociative(Type buffer, const Val& receiver, const ast::Type& type,
                                const Val& source, slang::SourceLocation sl) {
    ArrayWalk walk;
    walk.type = &type.getCanonicalType();
    walk.container = source;
    walk.count = emit(Op::ContainerSize, sir::u2(64), {source.op}, sl);
    eachPosition(
        walk.count,
        [&](const Val& at) {
            // The elements of the array, or those of one member of its structures.
            auto entry = walk.select(*this, at, sl);
            entry.insert(entry.begin(), source.op);
            const auto element =
                emit(Op::ContainerRead, design_.typeEntry(source.type.detail).value,
                     std::move(entry), sl);
            const auto value = coerce(element, design_.typeEntry(buffer.detail).value, sl);
            emitVoid(Op::QueuePushBack, {Operand::typeRow(buffer.detail), receiver.op, value.op},
                     sl);
        },
        sl);
}

// --- The targets -------------------------------------------------------------

std::vector<Type> Lowerer::gatheringQueues(const std::vector<Type>& containers,
                                           slang::SourceLocation sl) {
    // A missing element keeps the default of the container that the elements
    // go to (SIR_SPEC.md 4.2, "Element defaults").
    std::vector<Type> queues;
    queues.reserve(containers.size());
    for (const auto& container : containers) {
        const auto row = design_.typeEntry(container.detail);
        queues.push_back(queueOf(row.value, sl, row.elementDefault));
    }
    return queues;
}

std::vector<Lowerer::ElementBuffer> Lowerer::elementBuffers(const std::vector<Type>& queues,
                                                            slang::SourceLocation sl) {
    std::vector<ElementBuffer> buffers;
    buffers.reserve(queues.size());
    for (const auto& type : queues) {
        const auto storage = newFrameVar(type);
        emitVoid(Op::Fstore, {Operand::frame(storage), constant(type, 0).op}, sl);
        buffers.push_back(
            {type, storage,
             emit(Op::RefMake, sir::refType(type.detail), {Operand::frame(storage)}, sl)});
    }
    return buffers;
}

void Lowerer::pushElement(const std::vector<ElementBuffer>& buffers, const ast::Type& element,
                          std::vector<Val> values, slang::SourceLocation sl) {
    // The values of the element's leaves, a fixed row among them packed.
    if (heldRow(element, sl).has_value())
        values = {packRow(values, design_.typeEntry(buffers.front().type.detail).value, sl)};
    else if (const auto record = recordOf(element))
        packMemberRows(*record, values, sl);
    if (values.size() != buffers.size())
        unsupported(sl, "unpacked concatenation operand of this form");
    for (std::size_t k = 0; k < buffers.size(); ++k) {
        const auto row = buffers[k].type.detail;
        emitVoid(Op::QueuePushBack,
                 {Operand::typeRow(row), buffers[k].receiver.op,
                  coerce(values[k], design_.typeEntry(row).value, sl).op},
                 sl);
    }
}

Val Lowerer::bufferValue(const ElementBuffer& buffer, slang::SourceLocation sl) {
    return emit(Op::Fload, buffer.type, {Operand::frame(buffer.storage)}, sl);
}

std::vector<Val> Lowerer::joinedElements(const ast::Expression& source, const ast::Type& element,
                                         const std::vector<Type>& queues,
                                         slang::SourceLocation sl) {
    const auto buffers = elementBuffers(queues, sl);
    for (const auto* expression : itemsOf(source)) {
        const auto item = sourceItem(*expression, element, sl);
        if (!item.count) {
            if (item.containers.size() != buffers.size())
                unsupported(sl, "unpacked concatenation operand of this form");
            for (std::size_t k = 0; k < buffers.size(); ++k) {
                const auto& [type, storage, receiver] = buffers[k];
                const auto from = snapshotValue(item.containers[k], sl);
                if (item.type->isAssociativeArray())
                    appendAssociative(type, receiver, *item.type, from, sl);
                else
                    appendContainerSequence(type, receiver, from, sl);
            }
            continue;
        }
        for (std::int64_t at = 0; at < *item.count; ++at) {
            std::vector<Val> values;
            sourceValues(item, at, element, values, sl);
            pushElement(buffers, element, std::move(values), sl);
        }
    }
    std::vector<Val> joined;
    joined.reserve(buffers.size());
    for (const auto& buffer : buffers)
        joined.push_back(bufferValue(buffer, sl));
    return joined;
}

void Lowerer::assignElements(const Storage& dst, const ast::Type& t, const ast::Expression& rhs,
                             Stores& out, slang::SourceLocation sl) {
    const auto& source = sourceOf(rhs);
    const auto& element = *t.getArrayElementType();
    const bool joined = source.kind == ast::ExpressionKind::Concatenation;
    if (isRow(source)) {
        // An element of a dynamic array, kept in one cell.
        std::vector<Place> places;
        std::vector<Val> values;
        storagePlaces(dst, t, places, sl);
        rowValues(source, values, sl);
        if (places.size() != values.size())
            unsupported(sl, "assignment of an unpacked array of another shape");
        for (std::size_t k = 0; k < places.size(); ++k) {
            const auto type = places[k].type;
            out.emplace_back(std::move(places[k]), snapshotValue(coerce(values[k], type, sl), sl));
        }
        return;
    }
    if (!joined && isFixedArray(*source.type) && fixedSlice(source) == nullptr) {
        // Another array, or a slice of one.
        const auto from = storageOf(source, sl, true);
        if (!from)
            unsupported(sl, recordElement(t).has_value()
                                ? "assignment of this array of structures"
                                : "assignment of this unpacked array value");
        copyAggregate(dst, *from, t, out, sl);
        return;
    }
    const auto length = lengthAt(dst);
    const auto otherShape = [&] {
        unsupported(sl, "assignment of an unpacked array of another shape");
    };
    if (!sizedAtRunTime(source, element)) {
        // Each element goes straight to its place.
        std::int64_t at = 0;
        for (const auto* expression : itemsOf(source)) {
            const auto item = sourceItem(*expression, element, sl);
            const auto count = item.count.value_or(0);
            if (count > length - at) otherShape();
            for (std::int64_t k = 0; k < count; ++k) {
                const auto to = nthAt(dst, at++, sl);
                if (item.single != nullptr) {
                    assignAggregate(to, element, *item.single, out, sl);
                    continue;
                }
                std::vector<Place> places;
                std::vector<Val> values;
                storagePlaces(to, element, places, sl);
                sourceValues(item, k, element, values, sl);
                if (places.size() != values.size()) otherShape();
                for (std::size_t leaf = 0; leaf < places.size(); ++leaf) {
                    const auto type = places[leaf].type;
                    out.emplace_back(std::move(places[leaf]),
                                     snapshotValue(coerce(values[leaf], type, sl), sl));
                }
            }
        }
        if (at != length) otherShape();
        return;
    }
    std::vector<Place> places;
    for (std::int64_t k = 0; k < length; ++k)
        storagePlaces(nthAt(dst, k, sl), element, places, sl);
    const auto leaves = places.size() / static_cast<std::size_t>(length);
    // The source has one container per member. The fixed destination
    // has one place per scalar, including each element of a row (7.6).
    std::vector<std::optional<HeldRow>> rows;
    if (const auto record = recordOf(element)) {
        std::vector<Leaf> members;
        structLeaves(record->type(), "", members);
        for (const auto& leaf : members)
            rows.push_back(memberRow(leaf, sl));
    } else if (const auto row = heldRow(element, sl)) {
        rows.push_back(row);
    } else {
        rows.resize(leaves);
    }
    std::vector<Type> types;
    std::size_t count = 0;
    for (const auto& row : rows) {
        if (count >= leaves) otherShape();
        types.push_back(queueOf(row ? row->value : places[count].type, sl));
        count += row ? row->count : 1U;
    }
    if (count != leaves) otherShape();
    // One queue or dynamic array is read where it is; several items are
    // joined in a queue first.
    auto containers = joined ? joinedElements(source, element, types, sl)
                             : sourceItem(source, element, sl).containers;
    if (containers.size() != types.size()) otherShape();
    checkSourceSize(containers, length, sl);
    const auto read = [&](const Val& from, std::size_t at) {
        return emit(Op::ContainerRead, design_.typeEntry(from.type.detail).value,
                    {from.op, constant(sir::u2(64), at).op}, sl);
    };
    std::vector<Val> values;
    std::size_t next = 0;
    for (std::int64_t at = 0; at < length; ++at) {
        values.clear();
        for (std::size_t k = 0; k < containers.size(); ++k) {
            const auto value = read(containers[k], static_cast<std::size_t>(at));
            if (const auto& row = rows[k]) {
                if (value.type != row->value) otherShape();
                unpackRow(value, row->row, values, sl);
            } else {
                values.push_back(value);
            }
        }
        for (const auto& value : values) {
            auto& place = places[next++];
            const auto type = place.type;
            out.emplace_back(std::move(place), snapshotValue(coerce(value, type, sl), sl));
        }
    }
}

}  // namespace kirimasim::front
