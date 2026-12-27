// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Unions that are neither packed nor tagged (SIR_SPEC.md 4.5): one vector in
// which every member begins at bit 0. The one place that says which bits a
// part of such a union is, and reads and writes them.

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/ValuePath.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/VariableSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/numeric/SVInt.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;
using sir::Type;

namespace {

const ast::FixedSizeUnpackedArrayType* fixedArray(const ast::Type& type) {
    return type.getCanonicalType().as_if<ast::FixedSizeUnpackedArrayType>();
}

bool hasFourStates(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    if (const auto* array = fixedArray(t)) return hasFourStates(array->elementType);
    const auto anyOf = [](const auto& fields) {
        return std::ranges::any_of(fields,
                                   [](const auto* f) { return hasFourStates(f->getType()); });
    };
    if (const auto* record = t.as_if<ast::UnpackedStructType>()) return anyOf(record->fields);
    if (const auto* overlay = t.as_if<ast::UnpackedUnionType>()) return anyOf(overlay->fields);
    return t.isFourState();
}

/// The range that gives the element at the left bound the lowest position:
/// positions of packed elements count from the right one.
slang::ConstantRange fromLeft(const slang::ConstantRange& range) {
    return {range.right, range.left};
}

/// The member or element select that `e` is, when it can name a part of a
/// union: what it selects from.
const ast::Expression* selectedFrom(const ast::Expression& e) {
    if (const auto* member = e.as_if<ast::MemberAccessExpression>())
        return member->member.kind == ast::SymbolKind::Field ? &member->value() : nullptr;
    const ast::Expression* from = nullptr;
    if (const auto* element = e.as_if<ast::ElementSelectExpression>())
        from = &element->value();
    else if (const auto* slice = e.as_if<ast::RangeSelectExpression>())
        from = &slice->value();
    return from != nullptr && fixedArray(*from->type) != nullptr ? from : nullptr;
}

}  // namespace

bool isOverlay(const ast::Type& type) {
    const auto* overlay = type.getCanonicalType().as_if<ast::UnpackedUnionType>();
    return overlay != nullptr && !overlay->isTagged;
}

const ast::Expression* overlayAround(const ast::Expression& part) {
    for (const ast::Expression* e = &part;;) {
        const ast::Expression* from = selectedFrom(*e);
        if (from == nullptr) return nullptr;
        if (isOverlay(*from->type)) return from;
        if (!fixedArray(*from->type) &&
            from->type->getCanonicalType().kind != ast::SymbolKind::UnpackedStructType)
            return nullptr;
        e = from;
    }
}

std::uint64_t overlaidBits(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    std::uint64_t width = 0;
    const auto fits = [](std::uint64_t bits) {
        return bits != 0 && bits <= slang::SVInt::MAX_BITS;
    };
    if (const auto* array = fixedArray(t)) {
        width = overlaidBits(array->elementType) * array->range.width();
    } else if (const auto* record = t.as_if<ast::UnpackedStructType>()) {
        for (const auto* field : record->fields) {
            const auto part = overlaidBits(field->getType());
            if (!fits(part)) return part;
            width += part;
        }
    } else if (isOverlay(t)) {
        for (const auto* field : t.as<ast::UnpackedUnionType>().fields) {
            const auto part = overlaidBits(field->getType());
            if (!fits(part)) return part;
            width = std::max(width, part);
        }
    } else if (t.isIntegral() || t.isFloating()) {
        width = t.getBitWidth();
    }
    return width;
}

std::uint64_t overlaidStart(const ast::FieldSymbol& member, const ast::Type& container) {
    // The members of a structure follow each other from the lowest bit, so
    // that structures which begin alike have these members at the same bits
    // (7.3); those of a union all begin at the lowest one.
    std::uint64_t offset = 0;
    if (const auto* record = container.getCanonicalType().as_if<ast::UnpackedStructType>())
        for (const auto* field : record->fields) {
            if (field == &member) break;
            offset += overlaidBits(field->getType());
        }
    return offset;
}

std::uint32_t Lowerer::overlaidWidth(const ast::Type& type, slang::SourceLocation sl) {
    const auto width = overlaidBits(type);
    if (width == 0) {
        // The member that has none.
        const ast::Type* at = &type.getCanonicalType();
        for (;;) {
            if (const auto* array = fixedArray(*at)) {
                at = &array->elementType.getCanonicalType();
                continue;
            }
            const auto* scope =
                at->isUnpackedStruct() || at->isUnpackedUnion() ? &at->as<ast::Scope>() : nullptr;
            if (scope == nullptr) break;
            for (const auto& field : scope->membersOfType<ast::FieldSymbol>())
                if (overlaidBits(field.getType()) == 0) {
                    at = &field.getType().getCanonicalType();
                    break;
                }
        }
        unsupported(sl, "a union with a member of type '" + at->toString() + "'");
    }
    if (width > slang::SVInt::MAX_BITS) unsupported(sl, "a union of this size");
    return static_cast<std::uint32_t>(width);
}

Type Lowerer::overlayType(const ast::Type& type, slang::SourceLocation sl) {
    return integral(hasFourStates(type), false, overlaidWidth(type, sl));
}

Lowerer::Place Lowerer::overlaidPart(const ast::Expression& part, Place overlay,
                                     slang::SourceLocation sl) {
    // From the union to the part, with the indices evaluated from the left.
    const auto& from = *selectedFrom(part);
    Place around =
        isOverlay(*from.type) ? std::move(overlay) : overlaidPart(from, std::move(overlay), sl);
    const auto width = overlaidWidth(*part.type, sl);
    const auto at = [&](const Val& position) {
        // An index outside the array names no bits of the union.
        if (position.op.kind == Operand::Kind::Const) {
            const auto lsb = design_.constant(position.op.asConst()).aWords[0];
            if (lsb + width <= overlaidWidth(*from.type, sl))
                return narrow(std::move(around), static_cast<std::int64_t>(lsb), width, sl);
        }
        return narrowRuntime(std::move(around), position, width, sl);
    };
    if (const auto* member = part.as_if<ast::MemberAccessExpression>())
        around = narrow(std::move(around),
                        static_cast<std::int64_t>(
                            overlaidStart(member->member.as<ast::FieldSymbol>(), *from.type)),
                        width, sl);
    else if (const auto* element = part.as_if<ast::ElementSelectExpression>())
        around = at(bitPosition(element->selector(), fromLeft(from.type->getFixedRange()), width));
    else
        unsupported(sl, "a slice of an array in a union here");
    if (part.type->isFloating()) around.type = typeOf(*part.type, sl);
    return around;
}

Lowerer::Place Lowerer::overlaidPlace(const ast::Expression& part, slang::SourceLocation sl) {
    return overlaidPart(part, placeOf(*overlayAround(part), sl), sl);
}

Lowerer::Place Lowerer::heldPlace(const Val& whole) {
    // A place that holds what has been read, to find bits of it.
    Place held;
    held.kind = Place::Kind::Element;
    held.home = Place::Home::Heap;
    held.type = held.heapElement = whole.type;
    return held;
}

Lowerer::Place Lowerer::overlaidValue(const ast::Expression& part, Val& whole,
                                      slang::SourceLocation sl) {
    // The bits of the value of the union, found as those of a place.
    const auto& overlay = *overlayAround(part);
    const auto firstRead = b_.reads.size();
    whole = lowerExpr(overlay);
    const auto afterRead = b_.reads.size();
    Place held = overlaidPart(part, heldPlace(whole), sl);
    if (afterRead != firstRead && readsStaticPrefix(part, overlay)) {
        // An implicit sensitivity takes the longest static prefix (11.5.3):
        // the part, or what is around an index that is known at run time.
        auto& read = b_.reads[afterRead - 1];
        if (!held.pos && held.lsb >= 0) {
            read.lsb += held.windowLsb + static_cast<std::uint32_t>(held.lsb);
            read.width = held.width;
            read.twoState =
                !part.type->isFourState() && sir::isFourState(design_.slot(read.slot).type);
        } else if (held.windowWidth != 0) {
            read.lsb += held.windowLsb;
            read.width = held.windowWidth;
        }
    }
    return held;
}

Val Lowerer::lowerOverlaid(const ast::Expression& part, slang::SourceLocation sl) {
    Val whole;
    const Place place = overlaidValue(part, whole, sl);
    return coerce(selectedBits(place, whole, sl), typeOf(*part.type, sl), sl);
}

Lowerer::Storage Lowerer::overlaidCopy(const ast::Expression& part, slang::SourceLocation sl) {
    Val whole;
    const Place place = overlaidValue(part, whole, sl);
    std::vector<Place> from, to;
    overlaidPlaces(place, *part.type, from, sl);
    Storage copy = tempStorage(*part.type, sl);
    storagePlaces(copy, *part.type, to, sl);
    if (from.size() != to.size()) throw std::logic_error("shape of a part of a union");
    for (std::size_t k = 0; k < to.size(); ++k)
        storePlace(to[k], coerce(selectedBits(from[k], whole, sl), to[k].type, sl), false, sl);
    copy.copied = true;
    return copy;
}

void Lowerer::overlaidPlaces(const Place& whole, const ast::Type& type, std::vector<Place>& out,
                             slang::SourceLocation sl, bool first) {
    // The single values of a part, in the order of storagePlaces; of a union
    // in it all bits, or when `first` those of its first member.
    const auto width = [&](const ast::Type& t) { return overlaidWidth(t, sl); };
    if (const auto* array = fixedArray(type)) {
        const auto step = width(array->elementType);
        for (std::uint64_t k = 0; k < array->range.width(); ++k)
            overlaidPlaces(narrow(whole, static_cast<std::int64_t>(k * step), step, sl),
                           array->elementType, out, sl, first);
        return;
    }
    if (const auto* record = type.getCanonicalType().as_if<ast::UnpackedStructType>()) {
        std::int64_t lsb = 0;
        for (const auto* field : record->fields) {
            const auto step = width(field->getType());
            overlaidPlaces(narrow(whole, lsb, step, sl), field->getType(), out, sl, first);
            lsb += step;
        }
        return;
    }
    if (first && isOverlay(type)) {
        const auto& member = firstMember(type);
        return overlaidPlaces(narrow(whole, 0, width(member), sl), member, out, sl, first);
    }
    out.push_back(whole);
    if (type.isFloating()) out.back().type = typeOf(type, sl);
}

void Lowerer::overlaidPlaces(const ast::Expression& part, std::vector<Place>& out,
                             slang::SourceLocation sl) {
    const auto* slice = part.as_if<ast::RangeSelectExpression>();
    if (slice == nullptr) return overlaidPlaces(overlaidPlace(part, sl), *part.type, out, sl);
    // The elements of a slice, from its left end (7.4.6).
    const auto& array = slice->value();
    const auto range = array.type->getFixedRange();
    const auto& element = fixedArray(*array.type)->elementType;
    const Place whole = overlaidPlace(array, sl);
    const auto selected = sliceOf(*slice, {range.left, range.right}, sl);
    const auto step = overlaidWidth(element, sl);
    const auto width = std::int64_t{range.width()};
    const auto direction = range.left <= range.right ? 1 : -1;
    for (std::int64_t k = 0; k < selected.count; ++k) {
        if (selected.leftAt) {
            const auto index = movedPosition(*selected.leftAt, direction * k, sl);
            const auto at = indexPosition(index, fromLeft(range), step, sl);
            overlaidPlaces(narrowRuntime(whole, at, step, sl), element, out, sl);
            continue;
        }
        const auto at = direction * (selected.left - range.left) + k;
        if (at < 0 || at >= width)
            unsupported(sl, "a slice of an array in a union that leaves the array");
        overlaidPlaces(narrow(whole, at * step, step, sl), element, out, sl);
    }
}

// --- The first member ----------------------------------------------------------
// A stream, %u, %z and $fread take a union as its first member (11.4.14.1,
// 21.2.1.1, 21.3.4.4).

const ast::Type& firstMember(const ast::Type& overlay) {
    return overlay.getCanonicalType().as<ast::UnpackedUnionType>().fields.front()->getType();
}

std::uint64_t streamWidth(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    if (isOverlay(t)) return streamWidth(firstMember(t));
    if (const auto* array = fixedArray(t))
        return streamWidth(array->elementType) * array->range.width();
    if (const auto* record = t.as_if<ast::UnpackedStructType>()) {
        std::uint64_t width = 0;
        for (const auto* field : record->fields)
            width += streamWidth(field->getType());
        return width;
    }
    return t.getBitstreamWidth();
}

bool holdsHandles(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    if (t.isClass()) return true;
    if (isOverlay(t)) return holdsHandles(firstMember(t));
    if (t.isUnpackedArray()) return holdsHandles(*t.getArrayElementType());
    const auto* record = t.as_if<ast::UnpackedStructType>();
    return record != nullptr && std::ranges::any_of(record->fields, [](const auto* field) {
               return holdsHandles(field->getType());
           });
}

bool hasStaticBits(const ast::Type& type) { return type.isFixedSize() && !holdsHandles(type); }

bool hasOverlay(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    if (isOverlay(t)) return true;
    if (const auto* element = t.getArrayElementType(); element != nullptr && t.isUnpackedArray())
        return hasOverlay(*element);
    if (const auto record = recordOf(t))
        return std::ranges::any_of(record->parts(),
                                   [](const auto& part) { return hasOverlay(part.getType()); });
    return false;
}

std::vector<Val> Lowerer::firstMemberValues(const Val& whole, const ast::Type& overlay,
                                            slang::SourceLocation sl) {
    std::vector<Place> parts;
    overlaidPlaces(heldPlace(whole), overlay, parts, sl, true);
    std::vector<Val> values;
    values.reserve(parts.size());
    for (const Place& part : parts)
        values.push_back(coerce(selectedBits(part, whole, sl), part.type, sl));
    return values;
}

void Lowerer::firstMemberPlaces(std::vector<Place>& places, std::size_t from, const ast::Type& type,
                                slang::SourceLocation sl) {
    // `places` has from `from` on those of the single values of a type, in
    // the order of storagePlaces. A union among them gives way to the places
    // of its first member.
    if (!hasOverlay(type)) return;
    std::vector<Place> all(
        std::make_move_iterator(places.begin() + static_cast<std::ptrdiff_t>(from)),
        std::make_move_iterator(places.end()));
    places.resize(from);
    std::size_t next = 0;
    const auto walk = [&](const ast::Type& part, const auto& self) -> void {
        const auto& t = part.getCanonicalType();
        if (const auto* array = fixedArray(t)) {
            for (std::uint64_t k = 0; k < array->range.width(); ++k)
                self(array->elementType, self);
        } else if (const auto record = recordOf(t)) {
            for (const auto& field : record->parts())
                self(field.getType(), self);
        } else if (isOverlay(t)) {
            overlaidPlaces(all.at(next++), t, places, sl, true);
        } else {
            places.push_back(std::move(all.at(next++)));
        }
    };
    walk(type, walk);
    if (next != all.size()) throw std::logic_error("shape of a value with unions");
}

Val Lowerer::rawMembers(const ast::Expression& e, slang::SourceLocation sl) {
    // %u and %z write the members one after the other, each in words of 32
    // bits, the lowest word first (21.2.1.1): one value whose lowest words
    // are the first member.
    std::vector<Val> members;
    const auto add = [&](const Val& value, const ast::Type& type) {
        if (!isOverlay(type)) return members.push_back(value);
        for (const Val& one : firstMemberValues(value, type, sl))
            members.push_back(one);
    };
    if (isOverlay(*e.type)) {
        add(lowerExpr(e), *e.type);
    } else {
        std::vector<Val> values;
        aggregateValues(e, *e.type, values, sl);
        std::size_t next = 0;
        const auto walk = [&](const ast::Type& type, const auto& self) -> void {
            const auto& t = type.getCanonicalType();
            if (const auto* array = fixedArray(t)) {
                for (std::uint64_t k = 0; k < array->range.width(); ++k)
                    self(array->elementType, self);
            } else if (const auto* record = t.as_if<ast::UnpackedStructType>()) {
                for (const auto* field : record->fields)
                    self(field->getType(), self);
            } else {
                add(values.at(next++), t);
            }
        };
        walk(*e.type, walk);
        if (next != values.size()) unsupported(sl, "unformatted data of this type");
    }
    std::vector<Operand> words;
    std::uint64_t width = 0;
    bool four = false;
    for (auto value = members.rbegin(); value != members.rend(); ++value) {
        if (!sir::isIntegral(value->type)) unsupported(sl, "unformatted data of this type");
        const bool states = sir::isFourState(value->type);
        const Val plain = coerce(*value, integral(states, false, value->type.width), sl);
        const auto padded = (std::uint64_t{plain.type.width} + 31) / 32 * 32;
        width += padded;
        four = four || states;
        words.push_back(
            coerce(plain, integral(states, false, static_cast<std::uint32_t>(padded)), sl).op);
    }
    if (width > UINT32_MAX) unsupported(sl, "unformatted data of this size");
    return emit(Op::Concat, integral(four, false, static_cast<std::uint32_t>(width)),
                std::move(words), sl);
}

// --- Constants and conditions ------------------------------------------------

void Lowerer::overlaidConstant(const ast::Type& type, const slang::ConstantValue& value,
                               std::uint64_t lsb, slang::SVInt& out, slang::SourceLocation sl) {
    const auto& t = type.getCanonicalType();
    if (value.isUnpacked()) {
        const auto* array = fixedArray(t);
        std::size_t k = 0;
        for (const auto& child : value.elements()) {
            const auto& part = array != nullptr
                                   ? array->elementType
                                   : t.as<ast::UnpackedStructType>().fields[k]->getType();
            overlaidConstant(part, child, lsb, out, sl);
            lsb += overlaidWidth(part, sl);
            ++k;
        }
        return;
    }
    if (value.isUnion()) {
        const auto& held = value.unionVal();
        if (held->activeMember)
            overlaidConstant(t.as<ast::UnpackedUnionType>().fields[*held->activeMember]->getType(),
                             held->value, lsb, out, sl);
        return;
    }
    if (!t.isIntegral() && !t.isFloating()) unsupported(sl, "a constant of this union");
    const auto width = overlaidWidth(t, sl);
    const auto real = [&] { return static_cast<double>(value.convertToReal().real()); };
    const auto bits =
        t.isIntegral() ? value.convertToInt(width, false, true).integer()
        : width == 32
            ? slang::SVInt(32, std::bit_cast<std::uint32_t>(static_cast<float>(real())), false)
            : slang::SVInt(64, std::bit_cast<std::uint64_t>(real()), false);
    out.set(static_cast<std::int32_t>(lsb + width - 1), static_cast<std::int32_t>(lsb), bits);
}

slang::ConstantValue Lowerer::storedConstant(const ast::Type& type,
                                             const slang::ConstantValue& value,
                                             slang::SourceLocation sl) {
    const auto& t = type.getCanonicalType();
    if (isOverlay(t)) {
        // The bits that the member does not have are those of a variable that
        // has no value yet: x, or 0 in a union of two states.
        const Type held = overlayType(t, sl);
        auto bits = sir::isFourState(held) ? slang::SVInt::createFillX(held.width, false)
                                           : slang::SVInt(held.width, 0, false);
        overlaidConstant(t, value, 0, bits, sl);
        return bits;
    }
    if (!hasOverlay(t)) return value;
    if (const auto* record = t.as_if<ast::UnpackedStructType>(); record && value.isUnpacked()) {
        slang::ConstantValue::Elements members;
        for (const auto* field : record->fields)
            members.push_back(
                storedConstant(field->getType(), value.elements()[members.size()], sl));
        return members;
    }
    const ast::Type* element = t.getArrayElementType();
    if (element == nullptr) return value;
    const auto stored = [&](const slang::ConstantValue& one) {
        return one.bad() ? one : storedConstant(*element, one, sl);
    };
    if (value.isUnpacked()) {
        slang::ConstantValue::Elements elements;
        for (const auto& one : value.elements())
            elements.push_back(stored(one));
        return elements;
    }
    if (value.isQueue()) {
        slang::SVQueue queue = *value.queue();
        for (auto& one : queue)
            one = stored(one);
        return queue;
    }
    if (value.isMap()) {
        slang::AssociativeArray map = *value.map();
        for (auto& [key, one] : map)
            one = stored(one);
        map.defaultValue = stored(map.defaultValue);
        return map;
    }
    return value;
}

Val Lowerer::constantOf(const ast::Type& type, const slang::ConstantValue& value,
                        slang::SourceLocation sl) {
    return constantFrom(storedConstant(type, value, sl), typeOf(type, sl), sl);
}

Val Lowerer::overlayDefault(const ast::Type& type, slang::SourceLocation sl) {
    // The default of the first member (7.3). Without one that is declared,
    // the type's own, which that member reads as its own default.
    const Type t = overlayType(type, sl);
    if (hasMemberDefaults(type)) return constantOf(type, type.getDefaultValue(), sl);
    return sir::isFourState(t) ? allXConstant(t) : constant(t, 0);
}

Val Lowerer::lowerOverlayConditional(const ast::ConditionalExpression& e,
                                     slang::SourceLocation sl) {
    return conditionalContainers(
               e, {overlayType(*e.type, sl)},
               [&](const ast::Expression& side) { return std::vector{lowerExpr(side)}; },
               {overlayDefault(*e.type, sl)}, sl)
        .front();
}

}  // namespace kirimasim::front
