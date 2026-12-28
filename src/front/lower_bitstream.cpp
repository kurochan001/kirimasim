// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Values as streams of bits (VALUE_SEMANTICS.md 7.4; 6.24.3, 20.6.2): the bits
// of a value of any bit-stream type and their number, and a value of any such
// type made from them.
//
// A stream whose size is known is one integral value. Any other is a run-time
// queue of units: integral values of one width that divides the width of every
// part that has to be put in or taken out as a whole, so that bytes travel as
// bytes and not bit by bit.

#include <cstdint>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;
using sir::Type;

namespace {

constexpr std::uint32_t kByte = 8;
/// Up to this many units or elements are read or written one after another,
/// more of them in a loop.
constexpr std::uint64_t kUnrolled = 64;

constexpr Type kSize{sir::TypeKind::U2, 64};
constexpr Type kString{sir::TypeKind::String, 0};

/// The width of the units of streams between types: the greatest common
/// divisor of the runs of fixed-size parts and of the dynamic elements.
class UnitWidth {
public:
    void add(const ast::Type& type) {
        walk(type.getCanonicalType());
        cut();
    }
    std::uint32_t width() const { return static_cast<std::uint32_t>(unit_); }

private:
    void walk(const ast::Type& t) {
        if (hasStaticBits(t)) {
            run_ += streamWidth(t);
        } else if (t.isString()) {
            cut();
            unit_ = std::gcd(unit_, std::uint64_t{kByte});
        } else if (const auto record = recordOf(t)) {
            for (const auto& field : record->parts())
                walk(field.getType().getCanonicalType());
        } else if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
            // Twice: the end of an element and the start of the next one are
            // one run.
            for (int k = 0; k < 2; ++k)
                walk(t.getArrayElementType()->getCanonicalType());
        } else if (t.isClass()) {
            unit_ = 1;  // The streams of the objects are of single bits.
        } else {
            cut();
            walk(t.getArrayElementType()->getCanonicalType());
            cut();
        }
    }
    void cut() {
        unit_ = std::gcd(unit_, run_);
        run_ = 0;
    }
    std::uint64_t unit_ = 0, run_ = 0;
};

/// How a target shares out the bits (6.24.3): its fixed-size parts, and what
/// the first dynamically sized item takes when bits are left for it.
struct Layout {
    std::uint64_t fixed = 0;    ///< Of the target with that item empty.
    std::uint64_t within = 0;   ///< Fixed-size parts inside its one element.
    std::uint64_t element = 0;  ///< The elements that take the rest; 0: none.
};

void layOut(const ast::Type& type, Layout& out) {
    const auto& t = type.getCanonicalType();
    if (hasStaticBits(t)) {
        out.fixed += streamWidth(t);
    } else if (const auto record = recordOf(t)) {
        for (const auto& field : record->parts())
            layOut(field.getType(), out);
    } else if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        for (std::uint64_t k = 0; k < t.getFixedRange().width(); ++k)
            layOut(*t.getArrayElementType(), out);
    } else if (out.element != 0) {
        return;  // Later dynamically sized items are left empty.
    } else if (t.isString()) {
        out.element = kByte;
    } else {
        Layout inside;
        layOut(*t.getArrayElementType(), inside);
        out.within = inside.element == 0 ? 0 : inside.fixed + inside.within;
        out.element = inside.element == 0 ? inside.fixed : inside.element;
    }
}

}  // namespace

bool Lowerer::regroupsBits(const ast::Expression& e) {
    if (e.kind != ast::ExpressionKind::Conversion) return false;
    const auto& conversion = e.as<ast::ConversionExpression>();
    // slang has no kind of its own for a string that is cast to an array of
    // bytes.
    if (e.type->isByteArray() && conversion.operand().isImplicitString()) return true;
    if (conversion.conversionKind != ast::ConversionKind::BitstreamCast) return false;
    if (conversion.operand().kind != ast::ExpressionKind::Streaming)
        return !(conversion.operand().type->isIntegral() && e.type->isIntegral());
    // streamValue makes the single values and the arrays of them.
    return isAggregate(*e.type) ||
           (isDynamicContainer(*e.type) && !e.type->getArrayElementType()->isIntegral());
}

// --- A value into bits --------------------------------------------------------

class Lowerer::BitWriter {
public:
    /// `unit` is the type of the units.
    BitWriter(Lowerer& lower, Type unit, slang::SourceLocation sl)
        : lower_(lower), unit_(unit.width), element_(unit), sl_(sl) {}
    /// Appends to the queue that `stream` refers to.
    BitWriter(Lowerer& lower, const Val& stream, slang::SourceLocation sl)
        : BitWriter(lower, lower.design_.typeEntry(stream.type.detail).value, sl) {
        hasQueue_ = true;
        type_ = sir::queueType(stream.type.detail);
        queue_ = stream;
    }

    void add(const ast::Type& type, const ArrayItem& item) {
        lower_.checkStack(sl_);
        const auto& t = type.getCanonicalType();
        if (isOverlay(t)) {
            for (const auto& value : lower_.firstMemberValues(std::get<Val>(item), t, sl_)) {
                if (!sir::isIntegral(value.type))
                    lower_.unsupported(sl_, "streaming of a value of this type");
                run_.push_back(value);
            }
        } else if (const auto* value = std::get_if<Val>(&item);
                   value && sir::isIntegral(value->type)) {
            if (hasOverlay(t)) lower_.unsupported(sl_, "streaming of this array of unions");
            // Also a fixed-size array that an element of a container packs.
            run_.push_back(lower_.coerce(
                *value, integral(sir::isFourState(value->type), false, value->type.width), sl_));
        } else if (const auto record = recordOf(t)) {
            std::uint32_t leaf = 0;
            for (const auto& field : record->parts()) {
                add(field.getType(), part(leafAt(std::get<Storage>(item), leaf), field.getType()));
                leaf += leafCount(field.getType());
            }
        } else if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
            const auto& element = *t.getArrayElementType();
            for (std::int64_t k = 0; k < std::int64_t{t.getFixedRange().width()}; ++k)
                add(element, part(lower_.nthAt(std::get<Storage>(item), k, sl_), element));
        } else if (t.isString()) {
            addString(std::get<Val>(item));
        } else if (t.isUnpackedArray()) {
            addContainer(t, item);
        } else if (t.isClass()) {
            flush();
            const auto& object = std::get<Val>(item);
            lower_.withObject(
                object, [&] { lower_.callMadeMethod(MadeMethod::Pack, object, {queue_.op}, sl_); },
                sl_);
        } else {
            lower_.unsupported(sl_, "streaming of a value of this type");
        }
    }

    /// The bits of the elements that a with range names (11.4.14.4): of
    /// elements that do not exist, the value of 7.4.5. When their number is
    /// known and `apart`, no queue is needed.
    void addRange(const StreamOperand& operand, bool apart = false) {
        const auto& type = operand.operand->type->getCanonicalType();
        const auto held = lower_.bitOperand(*operand.operand, sl_);
        const auto walk = type.hasFixedRange() ? ArrayWalk{} : lower_.arrayWalk(type, held, sl_);
        const auto range = lower_.streamRange(operand, walk.container, sl_);
        if (!apart) flush();
        range.each(
            lower_, apart,
            [&](const StreamRange::Element& k) {
                addElement(range, walk, held, k);
                if (!apart) flush();
            },
            sl_);
    }

    /// The bits of another stream, a queue of units of this one's width.
    void addUnits(const Val& queue) {
        flush();
        const auto unit = lower_.design_.typeEntry(queue.type.detail).value;
        const auto count = lower_.emit(Op::ContainerSize, kSize, {queue.op}, sl_);
        lower_.countUp(
            lower_.constant(kSize, 0), count,
            [&](const Val& k) {
                push(lower_.emit(Op::ContainerRead, unit, {queue.op, k.op}, sl_));
            },
            sl_);
    }

    /// The bits added; always as a queue when `queued`.
    BitSource finish(bool queued = false) {
        if (!hasQueue_ && !queued) return {.value = joined()};
        flush();
        return lower_.unitsIn(lower_.emit(Op::LoadRef, type_, {queue_.op}, sl_), unit_, sl_);
    }

private:
    void addElement(const StreamRange& range, const ArrayWalk& walk, const ArrayItem& array,
                    const StreamRange::Element& k) {
        const auto& type = *range.element;
        if (!range.fixed) {
            add(type, walk.item(lower_, range.index(lower_, k, sl_), sl_));
        } else if (const auto* at = std::get_if<Storage>(&array)) {
            add(type, part(range.place(lower_, *at, k, sl_), type));
        } else {
            // The packed value of an element of a container.
            const auto& whole = std::get<Val>(array);
            add(type, lower_.emit(Op::IdxPartsel,
                                  integral(sir::isFourState(whole.type), false, range.width),
                                  {whole.op, range.bit(lower_, k, sl_).op}, sl_));
        }
    }

    ArrayItem part(const Storage& at, const ast::Type& type) {
        return lower_.itemAt(at, type, sl_);
    }

    /// The fixed-size values added since the last dynamic item, as one.
    Val joined() {
        if (run_.size() == 1) return std::exchange(run_, {}).front();
        std::vector<Operand> operands;
        std::uint64_t width = 0;
        bool four = false;
        for (const auto& value : run_) {
            operands.push_back(value.op);
            width += value.type.width;
            four = four || sir::isFourState(value.type);
        }
        run_.clear();
        if (width == 0 || width > UINT32_MAX)
            lower_.unsupported(sl_, "a bit stream of this many bits");
        return lower_.emit(Op::Concat, integral(four, false, static_cast<std::uint32_t>(width)),
                           std::move(operands), sl_);
    }

    void makeQueue() {
        if (hasQueue_) return;
        hasQueue_ = true;
        type_ = lower_.queueOf(element_, sl_);
        const auto frame = lower_.newFrameVar(type_);
        lower_.emitVoid(Op::Fstore, {Operand::frame(frame), lower_.constant(type_, 0).op}, sl_);
        queue_ = lower_.emit(Op::RefMake, sir::refType(type_.detail), {Operand::frame(frame)}, sl_);
    }

    void push(const Val& unit) {
        const auto value = lower_.coerce(unit, element_, sl_);
        lower_.emitVoid(Op::QueuePushBack, {Operand::typeRow(type_.detail), queue_.op, value.op},
                        sl_);
    }

    void flush() {
        makeQueue();
        if (run_.empty()) return;
        const auto value = joined();
        const auto type = integral(sir::isFourState(value.type), false, unit_);
        const auto width = value.type.width;
        const std::uint32_t units = width / unit_;
        if (units == 1) return push(value);
        if (units <= kUnrolled) {
            for (std::uint32_t k = 1; k <= units; ++k)
                push(lower_.emit(Op::Partsel, type,
                                 {value.op, lower_.constant(sir::u2(32), width - k * unit_).op},
                                 sl_));
            return;
        }
        lower_.countUp(
            lower_.constant(kSize, 1), lower_.constant(kSize, std::uint64_t{units} + 1),
            [&](const Val& k) {
                const auto taken =
                    lower_.emit(Op::Mul, kSize, {k.op, lower_.constant(kSize, unit_).op}, sl_);
                const auto low =
                    lower_.emit(Op::Sub, kSize, {lower_.constant(kSize, width).op, taken.op}, sl_);
                push(lower_.emit(Op::IdxPartsel, type, {value.op, low.op}, sl_));
            },
            sl_);
    }

    void addString(const Val& text) {
        flush();
        const auto length =
            lower_.emit(Op::Builtin, sir::s2(32), {Operand::str("len"), text.op}, sl_);
        lower_.countUp(
            lower_.constant(kSize, 0), lower_.coerce(length, kSize, sl_),
            [&](const Val& k) {
                run_.push_back(lower_.emit(Op::StrGet, sir::u2(kByte),
                                           {text.op, lower_.coerce(k, sir::s2(32), sl_).op}, sl_));
                flush();
            },
            sl_);
    }

    void addContainer(const ast::Type& t, const ArrayItem& item) {
        flush();
        const auto walk = lower_.arrayWalk(t, item, sl_);
        lower_.countUp(
            lower_.constant(kSize, 0), walk.count,
            [&](const Val& k) {
                // An element that is a fixed-size array is packed in one value.
                const auto& row = lower_.design_.typeEntry(walk.container.type.detail);
                if (!walk.members && row.fixedRow)
                    run_.push_back(
                        lower_.emit(Op::ContainerRead, row.value, {walk.container.op, k.op}, sl_));
                else
                    add(*t.getArrayElementType(), walk.item(lower_, k, sl_));
                flush();
            },
            sl_);
    }

    Lowerer& lower_;
    std::uint32_t unit_;
    Type element_;
    slang::SourceLocation sl_;
    std::vector<Val> run_;
    bool hasQueue_ = false;
    Val queue_{};  ///< A reference to the queue.
    Type type_{};
};

Lowerer::ArrayWalk Lowerer::arrayWalk(const ast::Type& type, const ArrayItem& item,
                                      slang::SourceLocation sl) {
    ArrayWalk walk;
    walk.type = &type.getCanonicalType();
    if (const auto* value = std::get_if<Val>(&item)) {
        walk.container = *value;
    } else {
        const auto& from = std::get<Storage>(item);
        const auto count = leafCount(type);
        std::vector<Val> values;
        values.reserve(count);
        for (std::uint32_t k = 0; k < count; ++k)
            values.push_back(loadStorage(leafAt(from, k), sl));
        Storage members;
        members.frame = true;
        for (std::uint32_t k = 0; k < count; ++k) {
            const auto at = newFrameVar(values[k].type);
            if (k == 0) members.var = at;
            emitVoid(Op::Fstore, {Operand::frame(at), values[k].op}, sl);
        }
        members.selectsAt = sl;
        walk.members = std::move(members);
        walk.container = values.front();
    }
    walk.count = emit(Op::ContainerSize, kSize, {walk.container.op}, sl);
    return walk;
}

Lowerer::ArrayItem Lowerer::itemAt(const Storage& at, const ast::Type& type,
                                   slang::SourceLocation sl) {
    if (isAggregate(type) || recordContainer(type).has_value()) return at;
    return loadStorage(at, sl);
}

Lowerer::ArrayItem Lowerer::bitOperand(const ast::Expression& e, slang::SourceLocation sl) {
    requireStreams(*e.type, false, sl);
    if (!isAggregate(*e.type) && !recordContainer(*e.type).has_value()) return lowerExpr(e);
    if (auto at = storageOf(e, sl, true)) return *at;
    if (const auto record = recordContainer(*e.type)) {
        // The elements that a method or a concatenation gives.
        const auto rows = containerRows(*e.type, sl);
        const auto values = memberContainers(e, *record, rows, sl);
        Storage held = rowStorage(rows);
        for (std::uint32_t k = 0; k < rows.size(); ++k)
            storePlace(storagePlace(leafAt(held, k)), values[k], false, sl);
        return held;
    }
    auto held = tempStorage(*e.type, sl);
    Stores stores;
    assignAggregate(held, *e.type, e, stores, sl);
    flushStores(stores, false, sl);
    return held;
}

Lowerer::Storage Lowerer::rowStorage(std::span<const Type> rows) {
    Storage held;
    held.frame = true;
    for (std::size_t k = 0; k < rows.size(); ++k) {
        const auto at = newFrameVar(rows[k]);
        if (k == 0) held.var = at;
    }
    return held;
}

// --- Bits into a value --------------------------------------------------------

class Lowerer::BitReader {
public:
    BitReader(Lowerer& lower, BitSource source, slang::SourceLocation sl)
        : lower_(lower), source_(std::move(source)), sl_(sl) {
        if (source_.known()) return;
        position_ = lower_.newFrameVar(kSize);
        lower_.emitVoid(Op::Fstore, {Operand::frame(position_), lower_.constant(kSize, 0).op}, sl_);
    }

    /// Finds what the first dynamically sized item of a target gets, and
    /// reports a source that the target cannot take (6.24.3).
    void share(const ast::Type& target) {
        Layout layout;
        layOut(target, layout);
        element_ = layout.element;
        whole_ = !source_.known() && layout.fixed == 0 && layout.within == 0 &&
                 isDynamicContainer(target);
        if (source_.known()) {
            const std::uint64_t spare = source_.value.type.width - layout.fixed;
            if (source_.value.type.width < layout.fixed ||
                (spare != 0 && (element_ == 0 || spare < layout.within ||
                                (spare - layout.within) % element_ != 0)))
                throw std::logic_error("bit-stream cast of sizes that slang rejects");
            some_ = spare != 0;
            count_ = element_ == 0 || spare == 0 ? 0 : (spare - layout.within) / element_;
            return;
        }
        const std::uint32_t unit = source_.unit;
        const auto fixed = size(layout.fixed / unit);
        if (element_ == 0) {
            requireThat(Op::Eq, source_.units, fixed);
            return;
        }
        requireThat(Op::Ge, source_.units, fixed);
        const auto spare = emit(Op::Sub, kSize, {source_.units.op, fixed.op});
        const auto within = size(layout.within / unit);
        const auto width = size(element_ / unit);
        spare_ = emit(Op::Ne, sir::u2(1), {spare.op, size(0).op});
        if (layout.within != 0) {
            const auto enough = emit(Op::Ge, sir::u2(1), {spare.op, within.op});
            const auto none = emit(Op::Eq, sir::u2(1), {spare.op, size(0).op});
            requireThat(Op::Eq, emit(Op::Or, sir::u2(1), {enough.op, none.op}),
                        lower_.constant(sir::u2(1), 1));
        }
        const auto rest = emit(Op::Sub, kSize, {spare.op, within.op});
        const auto left = emit(Op::Select, kSize, {spare_.op, rest.op, size(0).op});
        if (element_ != unit)
            requireThat(Op::Eq, emit(Op::Mod, kSize, {left.op, width.op}), size(0));
        elements_ = element_ == unit ? left : emit(Op::Div, kSize, {left.op, width.op});
    }

    /// Fills the leaves of type `type` at `at`, all of them.
    void fill(const ast::Type& type, const Storage& at) {
        const auto& t = type.getCanonicalType();
        if (hasStaticBits(t)) {
            const auto from = run_.size();
            lower_.storagePlaces(at, t, run_, sl_);
            lower_.firstMemberPlaces(run_, from, t, sl_);
        } else if (const auto record = recordOf(t)) {
            std::uint32_t leaf = 0;
            for (const auto& field : record->parts()) {
                fill(field.getType(), leafAt(at, leaf));
                leaf += leafCount(field.getType());
            }
        } else if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
            for (std::int64_t k = 0; k < std::int64_t{t.getFixedRange().width()}; ++k)
                fill(*t.getArrayElementType(), lower_.nthAt(at, k, sl_));
        } else {
            flush();
            const auto rows = lower_.containerRows(t, sl_);
            const auto values = sized(t, rows);
            for (std::uint32_t k = 0; k < rows.size(); ++k)
                lower_.storePlace(lower_.storagePlace(leafAt(at, k)), values[k], false, sl_);
        }
    }

    /// Stores the bits of the fixed-size leaves filled since the last
    /// dynamically sized item, read as one.
    void flush() {
        if (run_.empty()) return;
        std::uint64_t width = 0;
        for (const auto& place : run_)
            width += place.type.width;
        const auto value = take(width);
        if (run_.size() == 1)
            lower_.storePlace(run_.front(), value, false, sl_);
        else
            lower_.storePlace(lower_.concatPlace(std::move(run_), value.type, sl_), value, false,
                              sl_);
        run_.clear();
    }

    /// The next bits.
    Val take(std::uint64_t width) {
        if (width == 0 || width > UINT32_MAX)
            lower_.unsupported(sl_, "a bit stream of this many bits");
        const auto bits = static_cast<std::uint32_t>(width);
        if (source_.known()) {
            taken_ += width;
            return staticBits(source_.value.type.width - taken_, bits);
        }
        const auto at = emit(Op::Fload, kSize, {Operand::frame(position_)});
        const auto value = unitsAt(at, bits);
        lower_.emitVoid(Op::Fstore,
                        {Operand::frame(position_),
                         emit(Op::Add, kSize, {at.op, size(width / source_.unit).op}).op},
                        sl_);
        return value;
    }

private:
    Val emit(Op op, Type type, std::vector<Operand> operands) {
        return lower_.emit(op, type, std::move(operands), sl_);
    }
    /// The elements of a container, when they are no packed arrays.
    std::optional<Type> rowValue(Type container) {
        const auto& row = lower_.design_.typeEntry(container.detail);
        return row.fixedRow || row.elementDefault != sir::kNone || lower_.rowSize(row.value) != 0
                   ? std::nullopt
                   : std::optional(row.value);
    }
    Val size(std::uint64_t value) { return lower_.constant(kSize, value); }

    void requireThat(Op comparison, const Val& left, const Val& right) {
        lower_.checkBitstreamSize(comparison, left, right, sl_);
    }

    Val staticBits(std::uint64_t low, std::uint32_t width) {
        const auto& value = source_.value;
        if (width == value.type.width) return value;
        return emit(Op::Partsel, integral(sir::isFourState(value.type), false, width),
                    {value.op, lower_.constant(sir::u2(32), low).op});
    }

    /// `width` bits from a unit on.
    Val unitsAt(const Val& first, std::uint32_t width) {
        const auto unit = lower_.design_.types[source_.value.type.detail.index()].value;
        const std::uint64_t units = width / source_.unit;
        const auto type = integral(sir::isFourState(unit), false, width);
        const auto read = [&](const Val& at) {
            return lower_.coerce(emit(Op::ContainerRead, unit, {source_.value.op, at.op}),
                                 integral(sir::isFourState(unit), false, unit.width), sl_);
        };
        if (units == 1) return read(first);
        if (units <= kUnrolled) {
            std::vector<Operand> operands;
            operands.reserve(units);
            for (std::uint64_t k = 0; k < units; ++k)
                operands.push_back(
                    read(k == 0 ? first : emit(Op::Add, kSize, {first.op, size(k).op})).op);
            return emit(Op::Concat, type, std::move(operands));
        }
        const auto value = lower_.newFrameVar(type);
        lower_.emitVoid(Op::Fstore, {Operand::frame(value), lower_.constant(type, 0).op}, sl_);
        lower_.countUp(
            size(0), size(units),
            [&](const Val& k) {
                const auto next = read(emit(Op::Add, kSize, {first.op, k.op}));
                const auto old = emit(Op::Fload, type, {Operand::frame(value)});
                const auto low =
                    emit(Op::Partsel, integral(sir::isFourState(unit), false, width - unit.width),
                         {old.op, lower_.constant(sir::u2(32), 0).op});
                lower_.emitVoid(
                    Op::Fstore,
                    {Operand::frame(value), emit(Op::Concat, type, {low.op, next.op}).op}, sl_);
            },
            sl_);
        return emit(Op::Fload, type, {Operand::frame(value)});
    }

    /// The value of a dynamically sized item: one for each member container.
    /// The elements are gathered in queues; copyContainer makes the rest.
    std::vector<Val> sized(const ast::Type& t, const std::vector<Type>& rows) {
        std::vector<Val> values;
        if (done_) {
            for (const auto& row : rows)
                values.push_back(t.isString() ? lower_.stringConstant("")
                                              : lower_.constant(row, 0));
            return values;
        }
        if (t.isString()) {
            done_ = true;
            return {text()};
        }
        const auto& element = t.getArrayElementType()->getCanonicalType();
        if (whole_ && rows.size() == 1 && rowValue(rows[0]) == rowValue(source_.value.type)) {
            // The queue has the elements of the target.
            done_ = true;
            return {lower_.coerce(source_.value, rows[0], sl_)};
        }
        std::vector<Val> buffers;
        std::vector<sir::FrameVarId> frames;
        for (const auto& row : rows) {
            const auto type = lower_.queueOf(lower_.design_.typeEntry(row.detail).value, sl_);
            const auto frame = lower_.newFrameVar(type);
            lower_.emitVoid(Op::Fstore, {Operand::frame(frame), lower_.constant(type, 0).op}, sl_);
            frames.push_back(frame);
            buffers.push_back(
                emit(Op::RefMake, sir::refType(type.detail), {Operand::frame(frame)}));
        }
        const auto push = [&](const std::vector<Val>& items) {
            for (std::size_t k = 0; k < buffers.size(); ++k) {
                const auto type = lower_.design_.types[buffers[k].type.detail.index()].value;
                lower_.emitVoid(Op::QueuePushBack,
                                {Operand::typeRow(buffers[k].type.detail), buffers[k].op,
                                 lower_.coerce(items[k], type, sl_).op},
                                sl_);
            }
        };
        if (!hasStaticBits(element)) {
            // One element takes everything that is left, if anything is.
            const auto one = [&] {
                const auto inner = elementRows(element);
                const auto held = lower_.rowStorage(inner);
                fillElement(element, held);
                std::vector<Val> items;
                items.reserve(inner.size());
                for (std::uint32_t k = 0; k < inner.size(); ++k)
                    items.push_back(
                        lower_.snapshotValue(lower_.loadStorage(leafAt(held, k), sl_), sl_));
                push(items);
            };
            if (source_.known()) {
                if (some_) one();
            } else {
                const auto yes = lower_.newBlock(), next = lower_.newBlock();
                lower_.terminate(Op::BrIf, {spare_.op, Operand::block(yes), Operand::block(next)},
                                 sl_);
                lower_.setBlock(yes);
                one();
                lower_.jump(next, sl_);
                lower_.setBlock(next);
            }
        } else {
            const auto width = static_cast<std::uint32_t>(streamWidth(element));
            each(width, [&](const Val& bits) { push(split(element, bits)); });
        }
        done_ = true;
        for (std::size_t k = 0; k < rows.size(); ++k) {
            const auto& type = lower_.frameVar(frames[k]).type;
            values.push_back(
                lower_.coerce(emit(Op::Fload, type, {Operand::frame(frames[k])}), rows[k], sl_));
        }
        return values;
    }

    /// The types of the values that an element of a container has.
    std::vector<Type> elementRows(const ast::Type& t) {
        if (const auto record = recordOf(t)) {
            std::vector<Type> rows;
            for (const auto& field : record->parts())
                for (const auto& row : elementRows(field.getType().getCanonicalType()))
                    rows.push_back(row);
            return rows;
        }
        return lower_.containerRows(t, sl_);
    }

    void fillElement(const ast::Type& t, const Storage& held) {
        fill(t, held);
        flush();
    }

    /// The single values of an element of a container, given its bits.
    std::vector<Val> split(const ast::Type& t, const Val& bits) {
        std::vector<Leaf> leaves;
        if (hasOverlay(t)) lower_.unsupported(sl_, "unpacking into this target");
        if (!recordOf(t).has_value()) return {bits};
        structLeaves(t, "", leaves);
        std::vector<Val> values;
        std::uint32_t low = bits.type.width;
        for (const auto& leaf : leaves) {
            const auto width = static_cast<std::uint32_t>(streamWidth(*leaf.type));
            low -= width;
            values.push_back(emit(Op::Partsel, integral(sir::isFourState(bits.type), false, width),
                                  {bits.op, lower_.constant(sir::u2(32), low).op}));
        }
        return values;
    }

    /// Runs `body` with each of the elements that the first dynamically sized
    /// item takes.
    template <typename Body> void each(std::uint32_t width, const Body& body) {
        if (!source_.known()) {
            const auto first = emit(Op::Fload, kSize, {Operand::frame(position_)});
            const std::uint64_t step = width / source_.unit;
            lower_.countUp(
                size(0), elements_,
                [&](const Val& k) {
                    const auto moved = step == 1 ? k : emit(Op::Mul, kSize, {k.op, size(step).op});
                    body(unitsAt(emit(Op::Add, kSize, {first.op, moved.op}), width));
                },
                sl_);
            const auto all =
                step == 1 ? elements_ : emit(Op::Mul, kSize, {elements_.op, size(step).op});
            lower_.emitVoid(
                Op::Fstore,
                {Operand::frame(position_), emit(Op::Add, kSize, {first.op, all.op}).op}, sl_);
            return;
        }
        if (count_ <= kUnrolled) {
            for (std::uint64_t k = 0; k < count_; ++k)
                body(take(width));
            return;
        }
        const auto& value = source_.value;
        const std::uint64_t top = value.type.width - taken_;
        lower_.countUp(
            size(1), size(count_ + 1),
            [&](const Val& k) {
                const auto low =
                    emit(Op::Sub, kSize,
                         {size(top).op, emit(Op::Mul, kSize, {k.op, size(width).op}).op});
                body(emit(Op::IdxPartsel, integral(sir::isFourState(value.type), false, width),
                          {value.op, low.op}));
            },
            sl_);
        taken_ += count_ * width;
    }

    /// The bytes that are left, as a string, which holds no zero bytes.
    Val text() {
        const auto result = lower_.newFrameVar(kString);
        lower_.emitVoid(Op::Fstore, {Operand::frame(result), lower_.stringConstant("").op}, sl_);
        each(kByte, [&](const Val& byte) {
            const auto old = emit(Op::Fload, kString, {Operand::frame(result)});
            const auto added = emit(Op::Itos, kString, {byte.op});
            lower_.emitVoid(
                Op::Fstore,
                {Operand::frame(result), emit(Op::Concat, kString, {old.op, added.op}).op}, sl_);
        });
        return emit(Op::Fload, kString, {Operand::frame(result)});
    }

    Lowerer& lower_;
    BitSource source_;
    slang::SourceLocation sl_;
    sir::FrameVarId position_{};  ///< The next unit of a queue.
    std::uint64_t taken_ = 0;     ///< The bits taken from a value.
    std::vector<Place> run_;
    /// The first dynamically sized item: the bits of its elements, whether any
    /// bits are left for it, and how many elements they make.
    std::uint64_t element_ = 0;
    bool some_ = false;
    bool whole_ = false;  ///< The target is a container that takes the queue.
    std::uint64_t count_ = 0;
    Val spare_{}, elements_{};  ///< The same of a queue.
    bool done_ = false;
};

Lowerer::BitSource Lowerer::unitsIn(const Val& queue, std::uint32_t unit,
                                    slang::SourceLocation sl) {
    return {.value = queue, .unit = unit, .units = emit(Op::ContainerSize, kSize, {queue.op}, sl)};
}

Lowerer::BitSource Lowerer::bitsOf(const ast::Expression& e, const ast::Type& target,
                                   slang::SourceLocation sl) {
    if (e.kind == ast::ExpressionKind::Streaming) {
        const auto& stream = e.as<ast::StreamingConcatenationExpression>();
        if (!dynamicStream(stream)) return {.value = lowerStream(stream, sl)};
        return unitsIn(streamBits(stream, sl), 1, sl);
    }
    if (e.type->isIntegral() && hasStaticBits(target) && e.isImplicitString() &&
        target.isByteArray()) {
        // Left-justified, cut off or filled with zero bytes (5.9).
        const auto width = static_cast<std::uint32_t>(streamWidth(target));
        const auto text = lowerExpr(e);
        if (text.type.width > width)
            return {.value =
                        emit(Op::Partsel, integral(sir::isFourState(text.type), false, width),
                             {text.op, constant(sir::u2(32), text.type.width - width).op}, sl)};
        if (text.type.width < width)
            return {.value = emit(Op::Concat, integral(sir::isFourState(text.type), false, width),
                                  {text.op, constant(sir::u2(width - text.type.width), 0).op}, sl)};
        return {.value = text};
    }
    UnitWidth unit;
    unit.add(*e.type);
    unit.add(target);
    // Elements that are units themselves need no queue of their own.
    const auto units = [&](const ast::Type& type) -> std::optional<Type> {
        if (!isDynamicContainer(type) || !type.getArrayElementType()->isIntegral() ||
            type.getArrayElementType()->getBitWidth() != unit.width())
            return std::nullopt;
        return typeOf(*type.getArrayElementType(), sl);
    };
    if (units(*e.type)) return unitsIn(lowerExpr(e), unit.width(), sl);
    const auto single =
        units(target).value_or(integral(e.type->isFourState(), false, unit.width()));
    BitWriter writer(*this, holdsHandles(*e.type) ? sir::u4(1) : single, sl);
    writer.add(*e.type, bitOperand(e, sl));
    return writer.finish();
}

Val Lowerer::streamBits(const ast::StreamingConcatenationExpression& s, slang::SourceLocation sl) {
    BitWriter writer(*this, sir::u4(1), sl);
    for (const auto& se : s.streams()) {
        if (se.withExpr != nullptr)
            writer.addRange(se);
        else if (se.operand->kind == ast::ExpressionKind::Streaming)
            writer.addUnits(
                streamBits(se.operand->as<ast::StreamingConcatenationExpression>(), sl));
        else
            writer.add(*se.operand->type, bitOperand(*se.operand, sl));
    }
    const auto bits = writer.finish(true);
    if (s.getSliceSize() == 0) return bits.value;
    return reorderBits(bits.value, bits.units, s.getSliceSize(), true, sl);
}

Val Lowerer::bitstreamOf(const ast::Expression& e, slang::SourceLocation sl) {
    if (!hasStaticBits(*e.type)) unsupported(sl, "streaming of a value of this type");
    BitWriter writer(*this, sir::u4(1), sl);
    writer.add(*e.type, bitOperand(e, sl));
    return writer.finish().value;
}

Val Lowerer::rangeBits(const StreamOperand& operand, slang::SourceLocation sl) {
    BitWriter writer(*this, sir::u4(1), sl);
    writer.addRange(operand, true);
    return writer.finish().value;
}

Val Lowerer::wholeBits(const ast::Expression& e, slang::SourceLocation sl) {
    BitWriter writer(*this, sir::u4(1), sl);
    writer.add(*e.type, bitOperand(e, sl));
    return writer.finish(true).value;
}

void Lowerer::packProperties(sir::ClassId owner, const Val& self, const Val& stream,
                             slang::SourceLocation sl) {
    BitWriter writer(*this, stream, sl);
    eachStreamed(
        MadeMethod::Pack, owner, self,
        [&](const ast::Type& type, const Storage& at) { writer.add(type, itemAt(at, type, sl)); },
        sl);
    writer.finish(true);
}

Lowerer::Storage Lowerer::castStorage(const ast::Expression& e) {
    const auto sl = e.sourceRange.start();
    const auto& operand = e.as<ast::ConversionExpression>().operand();
    BitReader reader(*this, bitsOf(operand, *e.type, sl), sl);
    reader.share(*e.type);
    const auto held = tempStorage(*e.type, sl);
    reader.fill(*e.type, held);
    reader.flush();
    return held;
}

bool Lowerer::castToPlaces(const Storage& dst, const ast::Expression& e, Stores& out) {
    const auto& operand = e.as<ast::ConversionExpression>().operand();
    if (!hasStaticBits(*e.type) || !hasStaticBits(*operand.type) ||
        operand.kind == ast::ExpressionKind::Streaming)
        return false;
    const auto sl = e.sourceRange.start();
    BitReader reader(*this, bitsOf(operand, *e.type, sl), sl);
    std::vector<Place> places;
    storagePlaces(dst, *e.type, places, sl);
    for (auto& place : places) {
        const auto type = place.type;
        if (!sir::isIntegral(type)) unsupported(sl, "streaming of a value of this type");
        out.emplace_back(std::move(place), coerce(reader.take(type.width), type, sl));
    }
    return true;
}

Val Lowerer::bytesAsText(const ast::Expression& e, slang::SourceLocation sl) {
    // The characters from the left bound (21.2.1.7, 21.3.3, 21.3.4.3); a
    // string holds no zero bytes (6.16).
    const auto source = bitsOf(e, *e.type, sl);
    return source.known() ? coerce(source.value, kString, sl) : textOfBytes(source.value, sl);
}

Val Lowerer::countInUnits(const Val& units, std::vector<Operand> call, slang::SourceLocation sl) {
    const auto result = newFrameVar(sir::s2(32));
    emitVoid(Op::Fstore, {Operand::frame(result), constant(sir::s2(32), 0).op}, sl);
    const auto unit = design_.typeEntry(units.type.detail).value;
    countUp(
        constant(kSize, 0), emit(Op::ContainerSize, kSize, {units.op}, sl),
        [&](const Val& k) {
            call[1] = emit(Op::ContainerRead, unit, {units.op, k.op}, sl).op;
            const auto more = emit(Op::Syscall, sir::s2(32), call, sl);
            const auto old = emit(Op::Fload, sir::s2(32), {Operand::frame(result)}, sl);
            emitVoid(Op::Fstore,
                     {Operand::frame(result), emit(Op::Add, sir::s2(32), {old.op, more.op}, sl).op},
                     sl);
        },
        sl);
    return emit(Op::Fload, sir::s2(32), {Operand::frame(result)}, sl);
}

Val Lowerer::textOfBytes(const Val& bytes, slang::SourceLocation sl) {
    const auto result = newFrameVar(kString);
    emitVoid(Op::Fstore, {Operand::frame(result), stringConstant("").op}, sl);
    const auto unit = design_.typeEntry(bytes.type.detail).value;
    countUp(
        constant(kSize, 0), emit(Op::ContainerSize, kSize, {bytes.op}, sl),
        [&](const Val& k) {
            const auto byte = emit(Op::ContainerRead, unit, {bytes.op, k.op}, sl);
            const auto old = emit(Op::Fload, kString, {Operand::frame(result)}, sl);
            const auto added = emit(Op::Itos, kString, {coerce(byte, sir::u2(kByte), sl).op}, sl);
            emitVoid(Op::Fstore,
                     {Operand::frame(result), emit(Op::Concat, kString, {old.op, added.op}, sl).op},
                     sl);
        },
        sl);
    return emit(Op::Fload, kString, {Operand::frame(result)}, sl);
}

void Lowerer::storeText(const ast::Expression& target, const Val& text, slang::SourceLocation sl) {
    // By the rule of a string literal (5.9): from the left bound, cut off or
    // filled with zero bytes, which is what a character past the end is.
    if (!target.type->isFixedSize()) {
        // An array of a dynamic size takes that of the text.
        const auto bytes = queueOf(typeOf(*target.type->getArrayElementType(), sl), sl);
        const auto storage = newFrameVar(bytes);
        emitVoid(Op::Fstore, {Operand::frame(storage), constant(bytes, 0).op}, sl);
        const auto receiver =
            emit(Op::RefMake, sir::refType(bytes.detail), {Operand::frame(storage)}, sl);
        const auto unit = design_.typeEntry(bytes.detail).value;
        countUp(
            constant(kSize, 0),
            coerce(emit(Op::Builtin, sir::s2(32), {Operand::str("len"), text.op}, sl), kSize, sl),
            [&](const Val& k) {
                const auto byte =
                    emit(Op::StrGet, sir::u2(kByte), {text.op, coerce(k, sir::s2(32), sl).op}, sl);
                emitVoid(Op::QueuePushBack,
                         {Operand::typeRow(bytes.detail), receiver.op, coerce(byte, unit, sl).op},
                         sl);
            },
            sl);
        const auto value = emit(Op::Fload, bytes, {Operand::frame(storage)}, sl);
        const Place place = placeOf(target, sl);
        return storePlace(place, coerce(value, place.type, sl), false, sl);
    }
    std::vector<Place> places;
    targetPlaces(target, places, sl);
    std::uint64_t k = 0;
    for (const Place& place : places)
        storePlace(
            place,
            coerce(emit(Op::StrGet, sir::u2(kByte), {text.op, constant(sir::s2(32), k++).op}, sl),
                   place.type, sl),
            false, sl);
}

void Lowerer::checkBitstreamSize(Op comparison, const Val& left, const Val& right,
                                 slang::SourceLocation sl) {
    const auto holds = emit(comparison, sir::u2(1), {left.op, right.op}, sl);
    const auto error = newBlock(), next = newBlock();
    terminate(Op::BrIf, {holds.op, Operand::block(next), Operand::block(error)}, sl);
    setBlock(error);
    emitVoid(Op::DesignError,
             {Operand::str("the source of this bit-stream cast has not the size of its type")}, sl);
    jump(next, sl);
    setBlock(next);
}

// A queue or dynamic array can supply exactly one packed element to
// this cast. No bit cursor or temporary frame is needed, including in
// the stateless guard of a concurrent assertion (6.24.3, 16.8.1).
const ast::Expression* Lowerer::singleElementCast(const ast::Expression& e) {
    if (!e.type->isIntegral() || e.kind != ast::ExpressionKind::Conversion) return nullptr;
    const auto& cast = e.as<ast::ConversionExpression>();
    const auto& source = cast.operand();
    if (cast.conversionKind != ast::ConversionKind::BitstreamCast ||
        !isDynamicContainer(*source.type))
        return nullptr;
    const auto& element = *source.type->getArrayElementType();
    return element.isIntegral() && element.getBitWidth() == e.type->getBitWidth() ? &source
                                                                                  : nullptr;
}

Val Lowerer::castValue(const ast::Expression& e) {
    const auto sl = e.sourceRange.start();
    if (const auto* source = singleElementCast(e)) {
        const auto value = lowerExpr(*source);
        const auto count = emit(Op::ContainerSize, kSize, {value.op}, sl);
        checkBitstreamSize(Op::Eq, count, constant(kSize, 1), sl);
        const auto element = design_.typeEntry(value.type.detail).value;
        const auto first = emit(Op::ContainerRead, element, {value.op, constant(kSize, 0).op}, sl);
        return coerce(first, typeOf(*e.type, sl), sl);
    }
    return coerce(loadStorage(castStorage(e), sl), typeOf(*e.type, sl), sl);
}

// --- The size of a value ------------------------------------------------------

Val Lowerer::bitCount(const ast::Type& type, const ArrayItem& item, slang::SourceLocation sl) {
    const auto& t = type.getCanonicalType();
    if (hasStaticBits(t)) return constant(kSize, streamWidth(t));
    if (holdsHandles(t)) {
        BitWriter writer(*this, sir::u4(1), sl);
        writer.add(t, item);
        return writer.finish(true).units;
    }
    if (t.isString()) {
        const auto length =
            emit(Op::Builtin, sir::s2(32), {Operand::str("len"), std::get<Val>(item).op}, sl);
        return emit(Op::Mul, kSize, {coerce(length, kSize, sl).op, constant(kSize, kByte).op}, sl);
    }
    const auto part = [&](Storage at, const ast::Type& of) -> ArrayItem {
        if (hasStaticBits(of) || isAggregate(of) || recordContainer(of).has_value()) return at;
        return loadStorage(at, sl);
    };
    Val sum = constant(kSize, 0);
    const auto add = [&](const Val& more) { sum = emit(Op::Add, kSize, {sum.op, more.op}, sl); };
    if (const auto record = recordOf(t)) {
        std::uint32_t leaf = 0;
        for (const auto& field : record->parts()) {
            add(bitCount(field.getType(),
                         part(leafAt(std::get<Storage>(item), leaf), field.getType()), sl));
            leaf += leafCount(field.getType());
        }
        return sum;
    }
    const auto& element = *t.getArrayElementType();
    if (t.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        for (std::int64_t k = 0; k < std::int64_t{t.getFixedRange().width()}; ++k)
            add(bitCount(element, part(nthAt(std::get<Storage>(item), k, sl), element), sl));
        return sum;
    }
    const auto walk = arrayWalk(t, item, sl);
    if (hasStaticBits(element))
        return emit(Op::Mul, kSize, {walk.count.op, constant(kSize, streamWidth(element)).op}, sl);
    const auto total = newFrameVar(kSize);
    emitVoid(Op::Fstore, {Operand::frame(total), sum.op}, sl);
    countUp(
        constant(kSize, 0), walk.count,
        [&](const Val& k) {
            const auto more = bitCount(element, walk.item(*this, k, sl), sl);
            const auto old = emit(Op::Fload, kSize, {Operand::frame(total)}, sl);
            emitVoid(Op::Fstore,
                     {Operand::frame(total), emit(Op::Add, kSize, {old.op, more.op}, sl).op}, sl);
        },
        sl);
    return emit(Op::Fload, kSize, {Operand::frame(total)}, sl);
}

}  // namespace kirimasim::front
