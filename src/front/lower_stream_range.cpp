// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The with range of a stream expression (11.4.14.4; VALUE_SEMANTICS.md 8):
// which elements of the array it names, and where they are written. Packing
// and unpacking ask the same StreamRange.

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;
using sir::Type;

namespace {

constexpr Type kSize{sir::TypeKind::U2, 64};
constexpr Type kBit{sir::TypeKind::U2, 1};
/// The bits of the largest value (slang's limit for a stream).
constexpr std::uint64_t kLargest = INT32_MAX;

}  // namespace

void Lowerer::requireInStream(const Val& holds, std::string_view message,
                              slang::SourceLocation sl) {
    const auto error = newBlock(), next = newBlock();
    terminate(Op::BrIf, {holds.op, Operand::block(next), Operand::block(error)}, sl);
    setBlock(error);
    emitVoid(Op::DesignError, {Operand::str(std::string(message))}, sl);
    jump(next, sl);
    setBlock(next);
}

std::optional<std::uint64_t> Lowerer::knownLength(const StreamOperand& operand) {
    const auto* range = operand.withExpr->as_if<ast::RangeSelectExpression>();
    if (range == nullptr) {
        const auto& select = operand.withExpr->as<ast::ElementSelectExpression>();
        return constInt(select.selector()) ? std::optional<std::uint64_t>(1) : std::nullopt;
    }
    const auto left = constInt(range->left()), right = constInt(range->right());
    if (!left || !right) return std::nullopt;
    const auto& array = *operand.operand->type;
    const bool down = array.hasFixedRange() && array.getFixedRange().isDescending();
    const auto count = range->getSelectionKind() != ast::RangeSelectionKind::Simple ? *right
                       : down ? *left - *right + 1
                              : *right - *left + 1;
    // A reversed range of a variable-size array names nothing, as a queue
    // slice (7.10.1); slang rejects one of a fixed-size array.
    return static_cast<std::uint64_t>(std::max<std::int64_t>(count, 0));
}

bool Lowerer::staticRange(const StreamOperand& operand) {
    const auto length = knownLength(operand);
    return length && operand.constantWithWidth &&
           *length == std::uint64_t{*operand.constantWithWidth};
}

Lowerer::StreamRange Lowerer::streamRange(const StreamOperand& operand, const Val& container,
                                          slang::SourceLocation sl) {
    const auto& type = operand.operand->type->getCanonicalType();
    StreamRange r;
    r.element = &type.getArrayElementType()->getCanonicalType();
    if (r.element->isUnpackedArray())
        error(operand.operand->sourceRange.start(),
              "the array before the with range of a stream has one dimension");
    // What a handle gives is found when the stream runs: here, some bit.
    r.width = holdsHandles(*r.element) ? 1 : static_cast<std::uint32_t>(streamWidth(*r.element));
    r.fixed = type.hasFixedRange();
    if (r.fixed) r.bounds = type.getFixedRange();
    r.down = r.fixed && r.bounds.isDescending();
    using Kind = ast::RangeSelectionKind;
    const auto& with = *operand.withExpr;
    const auto* range = with.as_if<ast::RangeSelectExpression>();
    const auto kind = range ? range->getSelectionKind() : Kind::Simple;
    const auto& left = range ? range->left() : with.as<ast::ElementSelectExpression>().selector();
    const auto& right = range ? range->right() : left;
    // From b +: n and b -: n: how far the first element is from b, for n of
    // them. The stream goes in the direction of the array.
    const bool back = range && kind != Kind::Simple && (kind == Kind::IndexedUp) == r.down;
    const auto a = constInt(left), b = constInt(right);
    if (kind != Kind::Simple && b && *b > 0) r.length = static_cast<std::uint64_t>(*b);
    const auto few = [&] {
        const auto most = kLargest / r.width;
        if (r.length && *r.length <= most) return;
        const auto holds = emit(Op::Le, kBit, {r.count.op, constant(r.count.type, most).op}, sl);
        requireInStream(holds, "the range of a stream has too many elements", sl);
    };
    if (const auto length = knownLength(operand); length && a && b) {
        r.length = length;
        observeRuntimeConstant(left);
        observeRuntimeConstant(right);
        const auto distance = static_cast<std::int64_t>(*r.length) - 1;
        r.at = !back ? *a : r.down ? *a + distance : *a - distance;
        r.first = constant(sir::s2(64), static_cast<std::uint64_t>(*r.at));
        r.count = constant(kSize, *r.length);
        if (!r.fixed && *length > 0 && *r.at < 0)
            requireInStream(constant(kBit, 0), "the range of a stream has a negative index", sl);
        few();
        return r;
    }
    const auto bound = [&](const ast::Expression& e) {
        const auto value =
            r.fixed ? lowerExpr(e) : containerIndex(e, container, container.type, sl);
        if (!sir::isIntegral(value.type)) unsupported(sl, "index of this type");
        return value;
    };
    const auto from = bound(left);
    const auto to = range ? bound(right) : from;
    // Two bits more hold every sum here, and the sign of an unsigned bound.
    const auto width = std::max(from.type.width, to.type.width) + 2;
    const auto index = sir::s2(std::max(64U, width));
    const auto four = sir::s4(index.width);
    const auto known = [&](const Val& value) {
        const auto wide = coerce(value, four, sl);
        const auto two = coerce(wide, index, sl);
        if (sir::isFourState(value.type))
            requireInStream(emit(Op::Ceq, kBit, {wide.op, coerce(two, four, sl).op}, sl),
                            "the range of a stream has an unknown bound", sl);
        return two;
    };
    const auto zero = constant(index, 0), one = constant(index, 1);
    const auto low = known(from);
    const auto high = range ? known(to) : low;
    Val count = one;
    r.first = low;
    if (range && kind == Kind::Simple) {
        const auto distance =
            emit(Op::Sub, index,
                 r.down ? std::vector{low.op, high.op} : std::vector{high.op, low.op}, sl);
        count = emit(Op::Add, index, {distance.op, one.op}, sl);
        const auto some = emit(Op::Gt, kBit, {count.op, zero.op}, sl);
        if (r.fixed)
            requireInStream(some, "the range of a stream runs against its array", sl);
        else  // Nothing, as a queue slice (7.10.1).
            count = emit(Op::Select, index, {some.op, count.op, zero.op}, sl);
    } else if (range) {
        count = high;
        requireInStream(emit(Op::Ge, kBit, {count.op, zero.op}, sl),
                        "the range of a stream has a negative width", sl);
        if (back) {
            const auto distance = emit(Op::Sub, index, {count.op, one.op}, sl);
            r.first = emit(r.down ? Op::Add : Op::Sub, index, {low.op, distance.op}, sl);
        }
    }
    if (!r.fixed) {
        const auto none = emit(Op::Eq, kBit, {count.op, zero.op}, sl);
        const auto valid = emit(Op::Ge, kBit, {r.first.op, zero.op}, sl);
        requireInStream(emit(Op::Or, kBit, {none.op, valid.op}, sl),
                        "the range of a stream has a negative index", sl);
    }
    r.count = r.length ? constant(kSize, *r.length) : count;
    few();
    r.count = coerce(r.count, kSize, sl);
    return r;
}

bool Lowerer::StreamRange::within() const {
    if (!fixed || !at || !length) return false;
    if (*length == 0) return true;
    const auto distance = static_cast<std::int64_t>(*length) - 1;
    const auto last = down ? *at - distance : *at + distance;
    return std::min(*at, last) >= bounds.lower() && std::max(*at, last) <= bounds.upper();
}

Val Lowerer::StreamRange::index(Lowerer& lower, const Element& k, slang::SourceLocation sl) const {
    return lower.emit(down ? Op::Sub : Op::Add, first.type,
                      {first.op, lower.coerce(k.at, first.type, sl).op}, sl);
}

Lowerer::Storage Lowerer::StreamRange::place(Lowerer& lower, Storage array, const Element& k,
                                             slang::SourceLocation sl) const {
    if (k.known && at && within()) {
        const auto distance = static_cast<std::int64_t>(*k.known);
        const auto index = down ? *at - distance : *at + distance;
        return lower.nthAt(std::move(array), std::abs(index - std::int64_t{bounds.left}), sl);
    }
    if (array.slice) lower.unsupported(sl, "a with range of a stream that leaves a slice");
    array.elem.push_back(index(lower, k, sl).op);
    array.dynamic = true;
    return array;
}

Val Lowerer::StreamRange::bit(Lowerer& lower, const Element& k, slang::SourceLocation sl) const {
    const auto at = index(lower, k, sl);
    const auto right = lower.positionConstant(at.type, bounds.right);
    const auto elements = lower.emit(
        Op::Sub, at.type, down ? std::vector{at.op, right.op} : std::vector{right.op, at.op}, sl);
    return lower.emit(Op::Mul, at.type, {elements.op, lower.constant(at.type, width).op}, sl);
}

// --- The elements as targets -------------------------------------------------

Lowerer::RangeTarget::RangeTarget(Lowerer& lower, const StreamOperand& operand,
                                  slang::SourceLocation sl)
    : lower_(lower), array_(*operand.operand), sl_(sl) {
    const auto& type = array_.type->getCanonicalType();
    Val container{};
    if (type.hasFixedRange()) {
        if (lower_.isRow(array_)) {
            whole_ = lower.placeOf(array_, sl);
        } else {
            storage_ = lower.storageOf(array_, sl);
            if (!storage_) lower.unsupported(sl, "unpacking into this array");
        }
    } else if (recordContainer(type)) {
        storage_ = lower.storageOf(array_, sl);
        if (!storage_) lower.unsupported(sl, "unpacking into this array");
        // Its size is no value that a target reads (9.2.2.2.1).
        const auto reads = lower.b_.reads.size();
        container = lower.loadStorage(*storage_, sl);
        lower.b_.reads.resize(reads);
    } else {
        whole_ = lower.placeOf(array_, sl);
        receiver_ = lower.referencePlace(whole_, false, sl);
        container = lower.emit(Op::LoadRef, whole_.type, {receiver_->op}, sl);
    }
    range_ = lower.streamRange(operand, container, sl);
}

void Lowerer::RangeTarget::prepare() {
    if (range_.within()) return;
    const auto reads = lower_.b_.reads.size();
    resize();
    lower_.b_.reads.resize(reads);
}

void Lowerer::RangeTarget::resize() {
    const auto& type = array_.type->getCanonicalType();
    const auto index = range_.first.type;
    const auto some =
        lower_.emit(Op::Ne, kBit, {range_.count.op, lower_.constant(kSize, 0).op}, sl_);
    const auto when = [&](const Val& condition, const auto& body) {
        const auto yes = lower_.newBlock(), next = lower_.newBlock();
        lower_.terminate(Op::BrIf, {condition.op, Operand::block(yes), Operand::block(next)}, sl_);
        lower_.setBlock(yes);
        body();
        lower_.jump(next, sl_);
        lower_.setBlock(next);
    };
    const auto last = range_.index(
        lower_,
        {lower_.emit(Op::Sub, kSize, {range_.count.op, lower_.constant(kSize, 1).op}, sl_), {}},
        sl_);
    if (range_.fixed) {
        // Only the elements that the array has are written (11.4.14.4).
        const auto lower = lower_.positionConstant(index, range_.bounds.lower());
        const auto upper = lower_.positionConstant(index, range_.bounds.upper());
        const auto below =
            lower_.emit(Op::Lt, kBit, {(range_.down ? last : range_.first).op, lower.op}, sl_);
        const auto above =
            lower_.emit(Op::Gt, kBit, {(range_.down ? range_.first : last).op, upper.op}, sl_);
        const auto outside = lower_.emit(Op::Or, kBit, {below.op, above.op}, sl_);
        when(lower_.emit(Op::And, kBit, {some.op, outside.op}, sl_), [&] {
            lower_.emitVoid(
                Op::Syscall,
                {Operand::str("$error"), lower_.scopeOperand(),
                 Operand::str("the range of a stream names elements that its array does not have")},
                sl_, sir::ErrorOrigin::Explicit);
        });
        return;
    }
    // A variable-size array grows to hold the range (11.4.14.4).
    std::vector<Place> members;
    if (storage_)
        for (std::uint32_t k = 0; k < containerLeaves(type); ++k)
            members.push_back(lower_.storagePlace(leafAt(*storage_, k)));
    else
        members.push_back(whole_);
    const auto size = lower_.coerce(
        lower_.emit(Op::ContainerSize, kSize, {lower_.loadPlace(members.front(), sl_).op}, sl_),
        index, sl_);
    const auto beyond = lower_.emit(Op::Ge, kBit, {last.op, size.op}, sl_);
    const auto fits =
        lower_.emit(Op::Lt, kBit, {last.op, lower_.constant(index, kLargest).op}, sl_);
    const auto none = lower_.emit(Op::Xor, kBit, {some.op, lower_.constant(kBit, 1).op}, sl_);
    lower_.requireInStream(lower_.emit(Op::Or, kBit, {none.op, fits.op}, sl_),
                           "the range of a stream has too many elements", sl_);
    when(lower_.emit(Op::And, kBit, {some.op, beyond.op}, sl_), [&] {
        const auto queue = type.isQueue();
        // The elements of the range are appended when they are written, which
        // handles are not.
        const auto needed =
            queue && !holdsHandles(*range_.element)
                ? range_.first
                : lower_.emit(Op::Add, index, {last.op, lower_.constant(index, 1).op}, sl_);
        for (const auto& member : members) {
            const auto old = lower_.loadPlace(member, sl_);
            if (!queue) {
                lower_.storePlace(member,
                                  lower_.emit(Op::ContainerNew, member.type,
                                              {lower_.coerce(needed, sir::s4(64), sl_).op, old.op},
                                              sl_),
                                  false, sl_);
                continue;
            }
            const auto reference = lower_.referencePlace(member, false, sl_);
            const auto value = lower_.design_.typeEntry(member.type.detail).value;
            when(lower_.emit(Op::Gt, kBit, {needed.op, size.op}, sl_), [&] {
                // An entry that does not exist has the default value (7.4.5).
                const auto fill = lower_.emit(Op::ContainerRead, value, {old.op, size.op}, sl_);
                lower_.countUp(
                    lower_.coerce(size, kSize, sl_), lower_.coerce(needed, kSize, sl_),
                    [&](const Val&) {
                        lower_.emitVoid(
                            Op::QueuePushBack,
                            {Operand::typeRow(member.type.detail), reference.op, fill.op}, sl_);
                    },
                    sl_);
            });
        }
    });
}

Lowerer::ArrayItem Lowerer::RangeTarget::item(const StreamRange::Element& k) {
    if (range_.fixed && storage_)
        return lower_.itemAt(range_.place(lower_, *storage_, k, sl_), *range_.element, sl_);
    if (!receiver_) lower_.unsupported(sl_, "unpacking into a range of objects in structures");
    const auto container = lower_.emit(Op::LoadRef, whole_.type, {receiver_->op}, sl_);
    const auto walk = lower_.arrayWalk(array_.type->getCanonicalType(), container, sl_);
    return walk.item(lower_, range_.index(lower_, k, sl_), sl_);
}

void Lowerer::RangeTarget::places(const StreamRange::Element& k, std::vector<Place>& out) {
    const auto from = out.size();
    if (storage_) {
        auto element = *storage_;
        if (range_.fixed)
            element = range_.place(lower_, std::move(element), k, sl_);
        else
            element = lower_.selectMember(std::move(element), *array_.type,
                                          {range_.index(lower_, k, sl_).op}, sl_);
        lower_.storagePlaces(element, *range_.element, out, sl_);
        lower_.firstMemberPlaces(out, from, *range_.element, sl_);
        return;
    }
    if (range_.fixed) {
        // Elements in the packed value of an element of a container.
        if (hasOverlay(*range_.element))
            lower_.unsupported(sl_, "streaming of this array of unions");
        auto part = lower_.narrowRuntime(whole_, range_.bit(lower_, k, sl_), range_.width, sl_);
        part.type = integral(range_.element->isFourState(), false, range_.width);
        out.push_back(std::move(part));
        return;
    }
    Place element;
    element.kind = Place::Kind::Element;
    element.home = Place::Home::Heap;
    element.container = whole_.type;
    element.receiver = receiver_;
    element.indices = {range_.index(lower_, k, sl_).op};
    element.type = element.heapElement = lower_.design_.typeEntry(element.container.detail).value;
    out.push_back(std::move(element));
    lower_.firstMemberPlaces(out, from, *range_.element, sl_);
}

}  // namespace kirimasim::front
