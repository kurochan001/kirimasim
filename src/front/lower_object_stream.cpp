// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Objects in streams of bits (VALUE_SEMANTICS.md 8; 11.4.14.1, 11.4.14.3). What
// an object puts into a stream, or takes from one, is found when the stream
// runs, by virtual methods that front makes for each class of a chain: its
// base's properties first, then its own. A null handle is skipped.
//
// Unpacking first measures the targets: the bits that their parts of a fixed
// size need, and the element that the first dynamically sized item has. The
// bits that are left over are the spare ones, which that item takes in whole
// elements; later ones are left empty (11.4.14.4).

#include <algorithm>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "lowerer.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;
using sir::Type;

namespace {

constexpr std::uint32_t kByte = 8;
constexpr Type kSize{sir::TypeKind::U2, 64};
constexpr Type kBit{sir::TypeKind::U2, 1};

/// Handles, or an array of nothing else.
bool onlyHandles(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    return t.isClass() || (t.isUnpackedArray() && onlyHandles(*t.getArrayElementType()));
}

/// The bits of an element of a dynamically sized item that is a target.
std::uint32_t elementWidth(const ast::Type& t) {
    return t.isString() ? kByte : t.getArrayElementType()->getBitWidth();
}

}  // namespace

bool Lowerer::streams(const ast::Type& type, bool target) {
    const auto& t = type.getCanonicalType();
    if (t.isIntegral() || t.isString() || t.isClass()) return true;
    if (isOverlay(t)) return hasStaticBits(firstMember(t)) && streams(firstMember(t), target);
    if (const auto record = recordOf(t))
        return std::ranges::all_of(
            record->parts(), [&](const auto& field) { return streams(field.getType(), target); });
    if (!t.isUnpackedArray()) return false;
    const auto& element = t.getArrayElementType()->getCanonicalType();
    if (t.hasFixedRange()) return streams(element, target);
    if (!target) return streams(element, false) && !(isAggregate(element) && hasOverlay(element));
    // Containers of structures or of containers cannot be made from bits yet.
    // Objects are not made, so that an array of handles keeps its size.
    return onlyHandles(t) ||
           (element.isIntegral() && t.kind != ast::SymbolKind::AssociativeArrayType);
}

void Lowerer::requireStreams(const ast::Type& type, bool target, slang::SourceLocation sl) {
    std::set<const ast::Type*> seen;
    const auto visit = [&](const auto& self, const ast::Type& of) -> void {
        const auto& t = of.getCanonicalType();
        if (!holdsHandles(t) || !seen.insert(&t).second) return;
        if (const auto record = recordOf(t)) {
            for (const auto& field : record->parts())
                self(self, field.getType());
            return;
        }
        if (!t.isClass()) return self(self, *t.getArrayElementType());
        const auto& type = t.as<ast::ClassType>();
        for (const auto& member : type.members()) {
            const auto* property = member.as_if<ast::ClassPropertySymbol>();
            if (property == nullptr || property->lifetime == ast::VariableLifetime::Static)
                continue;
            if (!streams(property->getType(), target) ||
                (target && property->flags.has(ast::VariableFlags::Const)))
                unsupported(sl, std::string(target ? "unpacking into" : "streaming of") +
                                    " property '" + std::string(property->name) + "' of class '" +
                                    std::string(type.name) + "'");
            self(self, property->getType());
        }
        if (const auto* base = type.getBaseClass()) self(self, *base);
    };
    visit(visit, type);
}

void Lowerer::withObject(const Val& handle, slang::function_ref<void()> body,
                         slang::SourceLocation sl) {
    const auto some = emit(Op::Ne, kBit, {handle.op, constant(handle.type, 0).op}, sl);
    const auto object = newBlock(), next = newBlock();
    terminate(Op::BrIf, {some.op, Operand::block(object), Operand::block(next)}, sl);
    setBlock(object);
    body();
    jump(next, sl);
    setBlock(next);
}

void Lowerer::eachStreamed(MadeMethod kind, sir::ClassId owner, const Val& self,
                           slang::function_ref<void(const ast::Type&, const Storage&)> body,
                           slang::SourceLocation sl) {
    const bool target = kind != MadeMethod::Pack;
    for (const auto& member : classTypes_[owner.index()]->members()) {
        const auto* property = member.as_if<ast::ClassPropertySymbol>();
        if (property == nullptr || property->lifetime == ast::VariableLifetime::Static) continue;
        const auto& type = property->getType();
        if (!streams(type, target) || (target && property->flags.has(ast::VariableFlags::Const))) {
            // Only an object of a class that extends that of its handle gets
            // here: such a property is skipped, with an error (11.4.14.1).
            if (kind != MadeMethod::Measure)
                emitVoid(Op::Syscall,
                         {Operand::str("$error"), scopeOperand(),
                          Operand::str("a stream skips property '" + std::string(property->name) +
                                       "' of class '" +
                                       std::string(classTypes_[owner.index()]->name) + "'")},
                         sl, sir::ErrorOrigin::Explicit);
            continue;
        }
        const auto field = classFields_.find(property);
        if (field == classFields_.end()) continue;  // Reported at the property.
        Storage at;
        at.object = self;
        at.field = field->second;
        body(type, at);
    }
}

// --- What the targets need ----------------------------------------------------

class Lowerer::TargetMeasure {
public:
    /// `fixed` and `element` refer to numbers that this one adds to: the bits
    /// needed, and those of the first dynamically sized item's elements, 0 when
    /// there has been no such item.
    TargetMeasure(Lowerer& lower, const Val& fixed, const Val& element, slang::SourceLocation sl)
        : lower_(lower), fixed_(fixed), element_(element), sl_(sl) {}

    void add(std::uint64_t bits) { known_ += bits; }

    /// A target without objects.
    void add(const ast::Type& type) {
        const auto& t = type.getCanonicalType();
        if (hasStaticBits(t)) {
            known_ += streamWidth(t);
        } else if (const auto record = recordOf(t)) {
            for (const auto& field : record->parts())
                add(field.getType());
        } else if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
            for (std::uint64_t k = 0; k < t.getFixedRange().width(); ++k)
                add(*t.getArrayElementType());
        } else {
            const auto old = emit(Op::LoadRef, kSize, {element_.op});
            const auto none = emit(Op::Eq, kBit, {old.op, size(0).op});
            const auto now = emit(Op::Select, kSize, {none.op, size(elementWidth(t)).op, old.op});
            lower_.emitVoid(Op::StoreRef, {element_.op, now.op}, sl_);
        }
    }

    void add(const ast::Type& type, const ArrayItem& item) {
        const auto& t = type.getCanonicalType();
        if (!holdsHandles(t)) return add(t);
        if (t.isClass()) {
            const auto& object = std::get<Val>(item);
            lower_.withObject(
                object,
                [&] {
                    lower_.callMadeMethod(MadeMethod::Measure, object, {fixed_.op, element_.op},
                                          sl_);
                },
                sl_);
        } else if (const auto record = recordOf(t)) {
            std::uint32_t leaf = 0;
            for (const auto& field : record->parts()) {
                const auto at = leafAt(std::get<Storage>(item), leaf);
                add(field.getType(), lower_.itemAt(at, field.getType(), sl_));
                leaf += leafCount(field.getType());
            }
        } else {
            lower_.eachHandle(
                t, item, [&](const ast::Type& element, const ArrayItem& one) { add(element, one); },
                sl_);
        }
    }

    void finish() {
        if (known_ == 0) return;
        const auto old = emit(Op::LoadRef, kSize, {fixed_.op});
        const auto now = emit(Op::Add, kSize, {old.op, size(std::exchange(known_, 0)).op});
        lower_.emitVoid(Op::StoreRef, {fixed_.op, now.op}, sl_);
    }

private:
    Val emit(Op op, Type type, std::vector<Operand> operands) {
        return lower_.emit(op, type, std::move(operands), sl_);
    }
    Val size(std::uint64_t value) { return lower_.constant(kSize, value); }

    Lowerer& lower_;
    Val fixed_, element_;
    slang::SourceLocation sl_;
    std::uint64_t known_ = 0;  ///< The bits not yet added to `fixed`.
};

void Lowerer::eachHandle(const ast::Type& type, const ArrayItem& item,
                         slang::function_ref<void(const ast::Type&, const ArrayItem&)> body,
                         slang::SourceLocation sl) {
    const auto& t = type.getCanonicalType();
    const auto& element = *t.getArrayElementType();
    if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        for (std::int64_t k = 0; k < std::int64_t{t.getFixedRange().width()}; ++k)
            body(element, itemAt(nthAt(std::get<Storage>(item), k, sl), element, sl));
        return;
    }
    const auto walk = arrayWalk(t, item, sl);
    countUp(
        constant(kSize, 0), walk.count,
        [&](const Val& k) { body(element, walk.item(*this, k, sl)); }, sl);
}

// --- The bits into the targets ------------------------------------------------

class Lowerer::TargetReader {
public:
    /// `position` and `spare` refer to the next bit of the queue `bits` and the
    /// bits that no target of a fixed size needs.
    TargetReader(Lowerer& lower, const Val& bits, const Val& position, const Val& spare,
                 slang::SourceLocation sl)
        : lower_(lower), bits_(bits), position_(position), spare_(spare), sl_(sl) {}

    void fill(const ast::Type& type, const ArrayItem& item) {
        const auto& t = type.getCanonicalType();
        if (t.isClass()) {
            const auto& object = std::get<Val>(item);
            lower_.withObject(
                object,
                [&] {
                    lower_.callMadeMethod(MadeMethod::Unpack, object,
                                          {bits_.op, position_.op, spare_.op}, sl_);
                },
                sl_);
        } else if (hasStaticBits(t)) {
            std::vector<Place> places;
            lower_.storagePlaces(std::get<Storage>(item), t, places, sl_);
            lower_.firstMemberPlaces(places, 0, t, sl_);
            fixed(std::move(places));
        } else if (const auto record = recordOf(t)) {
            std::uint32_t leaf = 0;
            for (const auto& field : record->parts()) {
                part(field.getType(), leafAt(std::get<Storage>(item), leaf));
                leaf += leafCount(field.getType());
            }
        } else if (onlyHandles(t)) {
            lower_.eachHandle(
                t, item,
                [&](const ast::Type& element, const ArrayItem& one) { fill(element, one); }, sl_);
        } else if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
            for (std::int64_t k = 0; k < std::int64_t{t.getFixedRange().width()}; ++k)
                part(*t.getArrayElementType(), lower_.nthAt(std::get<Storage>(item), k, sl_));
        } else {
            greedy(t, lower_.storagePlace(std::get<Storage>(item)));
        }
    }

    /// The part of a target at `at`; only handles are read.
    void part(const ast::Type& type, const Storage& at) {
        if (onlyHandles(type))
            fill(type, lower_.itemAt(at, type, sl_));
        else
            fill(type, ArrayItem(at));
    }

    /// Targets of a fixed size.
    void fixed(std::vector<Place> places) {
        std::uint64_t width = 0;
        for (const auto& place : places)
            width += place.type.width;
        if (width == 0 || width > UINT32_MAX) lower_.unsupported(sl_, "unpacking this stream");
        const auto at = emit(Op::LoadRef, kSize, {position_.op});
        const auto value =
            lower_.bitsAt(bits_, at, size(width), static_cast<std::uint32_t>(width), sl_);
        lower_.storePlace(lower_.concatPlace(std::move(places), value.type, sl_), value, false,
                          sl_);
        move(at, size(width));
    }

    /// A dynamically sized item: the spare bits, in whole elements.
    void greedy(const ast::Type& type, const Place& place) {
        const auto width = elementWidth(type);
        const auto at = emit(Op::LoadRef, kSize, {position_.op});
        const auto spare = emit(Op::LoadRef, kSize, {spare_.op});
        const auto count = emit(Op::Div, kSize, {spare.op, size(width).op});
        const auto value = lower_.elementsAt(type, bits_, at, count, width, sl_);
        lower_.storePlace(place, value, false, sl_);
        move(at, emit(Op::Mul, kSize, {count.op, size(width).op}));
        lower_.emitVoid(Op::StoreRef, {spare_.op, size(0).op}, sl_);
    }

private:
    Val emit(Op op, Type type, std::vector<Operand> operands) {
        return lower_.emit(op, type, std::move(operands), sl_);
    }
    Val size(std::uint64_t value) { return lower_.constant(kSize, value); }
    void move(const Val& from, const Val& bits) {
        const auto next = emit(Op::Add, kSize, {from.op, bits.op});
        lower_.emitVoid(Op::StoreRef, {position_.op, next.op}, sl_);
    }

    Lowerer& lower_;
    Val bits_, position_, spare_;
    slang::SourceLocation sl_;
};

void Lowerer::measureRange(const StreamOperand& operand, TargetMeasure& measure,
                           slang::SourceLocation sl) {
    RangeTarget target(*this, operand, sl);
    measure.finish();  // What came before is no part of a loop.
    target.range().each(
        *this, false,
        [&](const StreamRange::Element& k) {
            measure.add(*target.range().element, target.item(k));
            measure.finish();
        },
        sl);
}

void Lowerer::unpackTargets(const ast::StreamingConcatenationExpression& s, Val bits,
                            slang::SourceLocation sl) {
    const auto number = [&](const Val& value) {
        const auto held = newFrameVar(kSize);
        emitVoid(Op::Fstore, {Operand::frame(held), value.op}, sl);
        return emit(Op::RefMake, sir::refTypeOf(kSize), {Operand::frame(held)}, sl);
    };
    const auto size = [&](std::uint64_t value) { return constant(kSize, value); };
    const auto fixed = number(size(0)), element = number(size(0));
    // The handles are read once, before anything is written.
    std::vector<std::optional<ArrayItem>> objects;
    TargetMeasure measure(*this, fixed, element, sl);
    bool measured = true;  // The bits of every range are known now.
    for (const auto& target : s.streams()) {
        const auto& e = *target.operand;
        const auto& type = e.type->getCanonicalType();
        auto& object = objects.emplace_back();
        if (e.kind == ast::ExpressionKind::Streaming)
            unsupported(sl, "unpacking a nested stream with dynamically sized data");
        if (target.withExpr != nullptr && !holdsHandles(type)) {
            const auto length = knownLength(target);
            measure.add(streamWidth(*type.getArrayElementType()) * length.value_or(0));
            measured = measured && length.has_value();
            continue;
        }
        if (!streams(type, true)) unsupported(sl, "unpacking into this target");
        requireStreams(type, true, sl);
        if (target.withExpr != nullptr) {
            if (knownLength(target))
                measureRange(target, measure, sl);
            else
                measured = false;
            continue;
        }
        if (!holdsHandles(type)) {
            measure.add(type);
            continue;
        }
        if (isAggregate(type)) {
            auto at = storageOf(e, sl);
            if (!at) unsupported(sl, "unpacking into this target");
            object = std::move(*at);
        } else {
            object = lowerExpr(e);
        }
        measure.add(type, *object);
    }
    measure.finish();
    const auto count = emit(Op::ContainerSize, kSize, {bits.op}, sl);
    const auto need = emit(Op::LoadRef, kSize, {fixed.op}, sl);
    const auto enough = emit(Op::Ge, kBit, {count.op, need.op}, sl);
    requireInStream(enough, "stream has fewer bits than its targets need", sl);
    const auto over = emit(Op::Sub, kSize, {count.op, need.op}, sl);
    const auto left = emit(Op::Select, kSize, {enough.op, over.op, size(0).op}, sl);
    if (s.getSliceSize() != 0) {
        // The bits used: those needed and the whole elements of the first
        // dynamically sized item; when the bits of a range are not known yet,
        // all.
        Val used = count;
        if (measured) {
            const auto width = emit(Op::LoadRef, kSize, {element.op}, sl);
            const auto none = emit(Op::Eq, kBit, {width.op, size(0).op}, sl);
            const auto by = emit(Op::Select, kSize, {none.op, size(1).op, width.op}, sl);
            const auto rest = emit(Op::Mod, kSize, {left.op, by.op}, sl);
            const auto whole = emit(Op::Sub, kSize, {left.op, rest.op}, sl);
            const auto taken = emit(Op::Select, kSize, {none.op, size(0).op, whole.op}, sl);
            used = emit(Op::Add, kSize, {need.op, taken.op}, sl);
        }
        bits = reorderBits(bits, used, s.getSliceSize(), false, sl);
    }
    const auto position = number(size(0)), spare = number(left);
    TargetReader reader(*this, bits, position, spare, sl);
    for (std::size_t k = 0; k < objects.size(); ++k) {
        const auto& target = s.streams()[k];
        const auto& object = objects[k];
        const auto& e = *target.operand;
        const auto& type = e.type->getCanonicalType();
        if (target.withExpr != nullptr && holdsHandles(type)) {
            if (!knownLength(target)) {
                // Its objects need some of the bits that are left over.
                const auto needed = number(size(0)), other = number(size(0));
                TargetMeasure range(*this, needed, other, sl);
                measureRange(target, range, sl);
                const auto rest = emit(Op::LoadRef, kSize, {spare.op}, sl);
                const auto bits = emit(Op::LoadRef, kSize, {needed.op}, sl);
                requireInStream(emit(Op::Ge, kBit, {rest.op, bits.op}, sl),
                                "stream has fewer bits than its targets need", sl);
                emitVoid(Op::StoreRef, {spare.op, emit(Op::Sub, kSize, {rest.op, bits.op}, sl).op},
                         sl);
            }
            RangeTarget range(*this, target, sl);
            range.prepare();
            range.range().each(
                *this, false,
                [&](const StreamRange::Element& k) {
                    reader.fill(*range.range().element, range.item(k));
                },
                sl);
        } else if (target.withExpr != nullptr) {
            const auto at = emit(Op::LoadRef, kSize, {position.op}, sl);
            const auto rest = emit(Op::LoadRef, kSize, {spare.op}, sl);
            const auto known = knownLength(target);
            // What the targets after it need: all but the spare bits.
            const auto behind = emit(Op::Sub, kSize, {count.op, at.op}, sl);
            const auto after = emit(Op::Sub, kSize, {behind.op, rest.op}, sl);
            const auto next = unpackRange(target, bits, at, count, after, sl);
            emitVoid(Op::StoreRef, {position.op, next.op}, sl);
            if (known) continue;
            const auto taken = emit(Op::Sub, kSize, {next.op, at.op}, sl);
            emitVoid(Op::StoreRef, {spare.op, emit(Op::Sub, kSize, {rest.op, taken.op}, sl).op},
                     sl);
        } else if (object) {
            reader.fill(type, *object);
        } else if (hasStaticBits(type)) {
            std::vector<Place> places;
            bitstreamPlaces(e, places, sl);
            reader.fixed(std::move(places));
        } else if (isAggregate(type)) {
            const auto at = storageOf(e, sl);
            if (!at) unsupported(sl, "unpacking into this target");
            reader.fill(type, *at);
        } else {
            reader.greedy(type, placeOf(e, sl));
        }
    }
}

// --- The methods --------------------------------------------------------------

void Lowerer::lowerStreamMethodBody(MadeMethod kind, sir::ClassId owner, slang::SourceLocation sl) {
    const auto self =
        emit(Op::Fload, sir::classType(owner), {Operand::frame(sir::FrameVarId{0})}, sl);
    std::vector<Val> given;
    std::uint32_t frame = 1;
    for (const auto& parameter : madeParameters(kind, sl)) {
        const auto at = Operand::frame(sir::FrameVarId{frame++});
        given.push_back(parameter.dir == sir::Direction::Ref
                            ? emit(Op::RefMake, sir::refTypeOf(parameter.type), {at}, sl)
                            : emit(Op::Fload, parameter.type, {at}, sl));
    }
    // The members of the base class come first (11.4.14.1).
    if (const auto base = design_.classes[owner.index()].base; base != sir::kNone) {
        const auto id = madeMethod(kind, base);
        callees_.add(b_, id);
        std::vector<Operand> operands{Operand::subroutine(id), self.op};
        for (const auto& value : given)
            operands.push_back(value.op);
        emitVoid(Op::ObjectCallDirect, std::move(operands), sl);
    }
    if (kind == MadeMethod::Pack) return packProperties(owner, self, given[0], sl);
    if (kind == MadeMethod::Measure) {
        TargetMeasure measure(*this, given[0], given[1], sl);
        eachStreamed(
            kind, owner, self,
            [&](const ast::Type& type, const Storage& at) {
                if (holdsHandles(type))
                    measure.add(type, itemAt(at, type, sl));
                else
                    measure.add(type);
            },
            sl);
        return measure.finish();
    }
    TargetReader reader(*this, given[0], given[1], given[2], sl);
    eachStreamed(
        kind, owner, self, [&](const ast::Type& type, const Storage& at) { reader.part(type, at); },
        sl);
}

}  // namespace kirimasim::front
