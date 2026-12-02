// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of streaming operators and concatenation targets to SIR.

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/ValuePath.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/LiteralExpressions.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/ParameterSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/numeric/SVInt.h"

namespace kirimasim::front {

Val Lowerer::lowerStream(const ast::StreamingConcatenationExpression& s, slang::SourceLocation sl) {
    // The bits of the operands from the left (11.4.14.1); four-state if any
    // operand is. Then, for <<, the blocks of the slice size from the right
    // in reverse order (11.4.14.2).
    std::vector<Operand> ops;
    std::uint32_t width = 0;
    bool four = false;
    for (const auto& se : s.streams()) {
        if (se.withExpr != nullptr) unsupported(sl, "streaming with a with clause");
        const ast::Expression& op = *se.operand;
        Val v;
        if (op.kind == ast::ExpressionKind::Streaming)
            v = lowerStream(op.as<ast::StreamingConcatenationExpression>(), sl);
        else
            v = bitstreamOf(op, sl);
        ops.push_back(v.op);
        width += v.type.width;
        four = four || sir::isFourState(v.type);
    }
    if (width == 0) unsupported(sl, "a value of no bits");
    Val stream = emit(Op::Concat, integral(four, false, width), std::move(ops), sl);
    if (s.getSliceSize() == 0) return stream;
    return reverseBlocks(stream, s.getSliceSize(), true, sl);
}

Val Lowerer::reverseBlocks(const Val& v, std::uint64_t size, bool fromRight,
                           slang::SourceLocation sl) {
    // Blocks of `size` bits, sliced from the right end (packing) or from
    // the left end (unpacking, its inverse); the last block may be short.
    // The result has them in the reverse order.
    const std::uint32_t w = v.type.width;
    if (size >= w) return v;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> blocks;  // lsb, width
    if (fromRight) {
        for (std::uint32_t lsb = 0; lsb < w; lsb += static_cast<std::uint32_t>(size))
            blocks.emplace_back(lsb,
                                static_cast<std::uint32_t>(std::min<std::uint64_t>(size, w - lsb)));
    } else {
        for (std::uint32_t msb = w; msb > 0;) {
            const auto bw = static_cast<std::uint32_t>(std::min<std::uint64_t>(size, msb));
            msb -= bw;
            blocks.emplace_back(msb, bw);
        }
        std::reverse(blocks.begin(), blocks.end());
    }
    // From the right: the lowest block becomes the most significant; from
    // the left, the reversed list puts the last block first.
    std::vector<Operand> parts;
    parts.reserve(blocks.size());
    for (const auto& [lsb, bw] : blocks)
        parts.push_back(emit(Op::Partsel, integral(sir::isFourState(v.type), false, bw),
                             {v.op, constant(sir::u2(32), lsb).op}, sl)
                            .op);
    return emit(Op::Concat, integral(sir::isFourState(v.type), false, w), std::move(parts), sl);
}

void Lowerer::lowerUnpack(const ast::StreamingConcatenationExpression& s,
                          const ast::Expression& rhs, bool nonblocking, slang::SourceLocation sl,
                          const ast::Expression* delay, const ast::TimingControl* event) {
    // The source's leftmost bits, as many as the targets take; for << the
    // inverse reordering; then the targets from the left like a
    // concatenation (11.4.14.3). The value comes before the targets'
    // indices, as in any assignment.
    const auto* source = streamIn(rhs);
    if (dynamicStream(s) || dynamicallySized(*rhs.type) ||
        (source != nullptr && dynamicStream(*source))) {
        // Dynamically sized data (VALUE_SEMANTICS.md 8).
        if (nonblocking || delay != nullptr || event != nullptr)
            unsupported(sl, "nonblocking unpacking with dynamically sized data");
        lowerDynamicUnpack(s, rhs, sl);
        return;
    }
    Val src = bitstreamOf(rhs, sl);
    const std::optional<Val> ticks =
        delay ? std::optional<Val>(delayValue(*delay, sl)) : std::nullopt;
    const std::uint64_t w = s.getBitstreamWidth();
    if (w == 0 || w > UINT32_MAX || src.type.width < w) unsupported(sl, "unpacking this stream");
    if (src.type.width > w)
        src = emit(Op::Partsel,
                   integral(sir::isFourState(src.type), false, static_cast<std::uint32_t>(w)),
                   {src.op, constant(sir::u2(32), src.type.width - w).op}, sl);
    else
        src = coerce(src, integral(sir::isFourState(src.type), false, src.type.width), sl);
    // <<: the inverse of packing, also with a short last block
    // (VALUE_SEMANTICS.md 8).
    if (s.getSliceSize() != 0) src = reverseBlocks(src, s.getSliceSize(), false, sl);
    const auto count = event ? std::optional{eventNbaCount(*event, sl)} : std::nullopt;
    EventNbaCapture capture;
    std::vector<Place> places;
    std::vector<Val> parts;
    unpackParts(s, src, places, parts, sl);
    if (parts.size() > 1) {
        // A stream inside the target reordered its own share: the pieces,
        // leftmost first, make the value of the targets.
        std::vector<Operand> ops;
        ops.reserve(parts.size());
        for (const Val& part : parts)
            ops.push_back(part.op);
        src = emit(Op::Concat, src.type, std::move(ops), sl);
    } else {
        src = parts.front();
    }
    Place all = concatPlace(std::move(places), src.type, sl);
    storePlace(all, src, nonblocking, sl, ticks, event ? &capture : nullptr);
    if (event != nullptr && count.has_value()) finishEventNba(capture, *event, *count, sl);
}

void Lowerer::unpackParts(const ast::StreamingConcatenationExpression& s, const Val& src,
                          std::vector<Place>& places, std::vector<Val>& parts,
                          slang::SourceLocation sl) {
    // The targets of s from the left, given src, already reordered by s.
    // A stream among them takes its share of the bits, which it reorders
    // itself and gives to its own targets: the inverse of packing, level
    // by level (11.4.14.3, VALUE_SEMANTICS.md 8).
    const bool nested = std::any_of(s.streams().begin(), s.streams().end(), [](const auto& se) {
        return se.operand->kind == ast::ExpressionKind::Streaming;
    });
    if (!nested) {
        // The whole value, to the targets as one concatenation.
        for (const auto& se : s.streams()) {
            if (se.withExpr != nullptr) unsupported(sl, "streaming with a with clause");
            bitstreamPlaces(*se.operand, places, sl);
        }
        parts.push_back(src);
        return;
    }
    std::uint32_t taken = 0;
    for (const auto& se : s.streams()) {
        if (se.withExpr != nullptr) unsupported(sl, "streaming with a with clause");
        const ast::Expression& op = *se.operand;
        const std::size_t first = places.size();
        std::uint32_t width = 0;
        if (op.kind == ast::ExpressionKind::Streaming) {
            const auto& inner = op.as<ast::StreamingConcatenationExpression>();
            width = static_cast<std::uint32_t>(inner.getBitstreamWidth());
        } else {
            bitstreamPlaces(op, places, sl);
            for (std::size_t k = first; k < places.size(); ++k)
                width += places[k].type.width;
        }
        Val share = emit(Op::Partsel, integral(sir::isFourState(src.type), false, width),
                         {src.op, constant(sir::u2(32), src.type.width - taken - width).op}, sl);
        taken += width;
        if (op.kind != ast::ExpressionKind::Streaming) {
            parts.push_back(share);
            continue;
        }
        const auto& inner = op.as<ast::StreamingConcatenationExpression>();
        if (inner.getSliceSize() != 0)
            share = reverseBlocks(share, inner.getSliceSize(), false, sl);
        unpackParts(inner, share, places, parts, sl);
    }
}

Val Lowerer::bitstreamOf(const ast::Expression& e, slang::SourceLocation sl) {
    // An integral value as its bits; an unpacked array or structure as the
    // concatenation of its single values in order (11.4.14.1,
    // VALUE_SEMANTICS.md 8).
    std::vector<Val> vals;
    if (isAggregate(*e.type))
        aggregateValues(e, *e.type, vals, sl);
    else
        vals.push_back(lowerExpr(e));
    std::vector<Operand> ops;
    std::uint32_t width = 0;
    bool four = false;
    for (Val& v : vals) {
        if (!sir::isIntegral(v.type)) unsupported(sl, "streaming of a value of this type");
        v = coerce(v, integral(sir::isFourState(v.type), false, v.type.width), sl);
        ops.push_back(v.op);
        width += v.type.width;
        four = four || sir::isFourState(v.type);
    }
    if (width == 0) unsupported(sl, "a value of no bits");
    if (ops.size() == 1) return vals[0];
    return emit(Op::Concat, integral(four, false, width), std::move(ops), sl);
}

void Lowerer::bitstreamPlaces(const ast::Expression& e, std::vector<Place>& out,
                              slang::SourceLocation sl) {
    // The single places of a target, in the order of bitstreamOf.
    if (structElement(*e.type) != nullptr) {
        const std::optional<Storage> st = storageOf(e, sl);
        if (!st) unsupported(sl, "unpacking into this target");
        storagePlaces(*st, *e.type, out, sl);
        return;
    }
    if (e.type->getCanonicalType().isUnpackedArray()) {
        const std::optional<ArrayTarget> a = arrayTarget(e);
        if (!a) unsupported(sl, "unpacking into this array");
        arrayPlaces(baseOf(*a), a->indices, out);
        return;
    }
    if (!e.type->isIntegral()) unsupported(sl, "unpacking into this target");
    out.push_back(placeOf(e, sl));
}

void Lowerer::arrayPlaces(ArrayBase s, std::vector<std::int64_t> indices, std::vector<Place>& out) {
    const std::vector<sir::ArrayDim>& dims = dimsOf(s);
    if (indices.size() == dims.size()) {
        out.push_back(elementPlace(s, indices));
        return;
    }
    const sir::ArrayDim d = dims[indices.size()];
    const std::int64_t step = d.left <= d.right ? 1 : -1;
    for (std::int64_t i = d.left;; i += step) {
        indices.push_back(i);
        arrayPlaces(s, indices, out);
        indices.pop_back();
        if (i == d.right) break;
    }
}

Lowerer::Place Lowerer::concatPlace(std::vector<Place> parts, Type like, slang::SourceLocation sl) {
    Place all;
    all.kind = Place::Kind::Concat;
    for (Place& part : parts) {
        if (!sir::isIntegral(part.type)) unsupported(sl, "unpacking into a target of this type");
        all.width += part.type.width;
        all.base.push_back(std::move(part));
    }
    if (all.width == 0) unsupported(sl, "a value of no bits");
    all.type = integral(sir::isFourState(like), false, all.width);
    return all;
}

// --- Streaming with dynamically sized data ------------------------------------
// VALUE_SEMANTICS.md 8 (approved 2026-12-02; 11.4.14 to 11.4.14.4, 6.24.3):
// such a stream is a run-time queue of 1-bit values. Operands append their
// bits, the most significant first; `<<` reorders the queue by blocks;
// targets take bits from it.

bool Lowerer::dynamicallySized(const ast::Type& t) {
    const auto& c = t.getCanonicalType();
    return c.isString() || c.isQueue() || c.kind == ast::SymbolKind::DynamicArrayType ||
           c.kind == ast::SymbolKind::AssociativeArrayType;
}

bool Lowerer::dynamicStream(const ast::StreamingConcatenationExpression& s) {
    return std::any_of(s.streams().begin(), s.streams().end(), [](const auto& se) {
        const ast::Expression& op = *se.operand;
        if (op.kind == ast::ExpressionKind::Streaming)
            return dynamicStream(op.as<ast::StreamingConcatenationExpression>());
        return dynamicallySized(*op.type);
    });
}

const ast::StreamingConcatenationExpression* Lowerer::streamIn(const ast::Expression& e) {
    if (e.kind == ast::ExpressionKind::Streaming)
        return &e.as<ast::StreamingConcatenationExpression>();
    if (e.kind == ast::ExpressionKind::Conversion)
        return streamIn(e.as<ast::ConversionExpression>().operand());
    return nullptr;
}

template <class F>
void Lowerer::countUp(const Val& first, const Val& limit, F&& body, slang::SourceLocation sl) {
    const auto index = sir::u2(64);
    const auto counter = newFrameVar(index);
    emitVoid(Op::Fstore, {Operand::frame(counter), first.op}, sl);
    const auto head = newBlock(), loop = newBlock(), done = newBlock();
    jump(head, sl);
    setBlock(head);
    const auto at = emit(Op::Fload, index, {Operand::frame(counter)}, sl);
    const auto more = emit(Op::Lt, sir::u2(1), {at.op, limit.op}, sl);
    terminate(Op::BrIf, {more.op, Operand::block(loop), Operand::block(done)}, sl);
    setBlock(loop);
    body(at);
    const auto next = emit(Op::Add, index, {at.op, constant(index, 1).op}, sl);
    emitVoid(Op::Fstore, {Operand::frame(counter), next.op}, sl);
    jump(head, sl);
    setBlock(done);
}

Val Lowerer::bitQueue(slang::SourceLocation sl) {
    const auto type = sequenceBufferType(sir::u4(1));
    const auto frame = newFrameVar(type);
    emitVoid(Op::Fstore, {Operand::frame(frame), constant(type, 0).op}, sl);
    return emit(Op::RefMake, sir::refType(type.detail), {Operand::frame(frame)}, sl);
}

void Lowerer::appendBits(const Val& queue, const Val& value, slang::SourceLocation sl) {
    const auto index = sir::u2(64);
    const std::uint32_t w = value.type.width;
    const Val v = coerce(value, sir::u4(w), sl);
    countUp(
        constant(index, 0), constant(index, w),
        [&](const Val& i) {
            const auto at = emit(Op::Sub, index, {constant(index, w - 1).op, i.op}, sl);
            const auto bit = emit(Op::IdxPartsel, sir::u4(1), {v.op, at.op}, sl);
            emitVoid(Op::QueuePushBack, {Operand::typeRow(queue.type.detail), queue.op, bit.op},
                     sl);
        },
        sl);
}

void Lowerer::appendStreamOperand(const Val& queue, const ast::Expression& e,
                                  slang::SourceLocation sl) {
    const auto index = sir::u2(64);
    const auto appendString = [&](const Val& text) {
        // A string is a dynamic array of bytes (6.24.3).
        const auto length = emit(Op::Builtin, sir::s2(32), {Operand::str("len"), text.op}, sl);
        countUp(
            constant(index, 0), coerce(length, index, sl),
            [&](const Val& i) {
                appendBits(
                    queue,
                    emit(Op::StrGet, sir::u2(8), {text.op, coerce(i, sir::s2(32), sl).op}, sl), sl);
            },
            sl);
    };
    const auto appendAll = [&](const Val& bits) {
        const auto size = emit(Op::ContainerSize, index, {bits.op}, sl);
        countUp(
            constant(index, 0), size,
            [&](const Val& i) {
                const auto bit = emit(Op::ContainerRead, sir::u4(1), {bits.op, i.op}, sl);
                emitVoid(Op::QueuePushBack, {Operand::typeRow(queue.type.detail), queue.op, bit.op},
                         sl);
            },
            sl);
    };
    if (e.kind == ast::ExpressionKind::Streaming) {
        appendAll(streamBits(e.as<ast::StreamingConcatenationExpression>(), sl));
        return;
    }
    const auto& type = e.type->getCanonicalType();
    if (type.isString()) {
        appendString(lowerExpr(e));
        return;
    }
    if (!dynamicallySized(type)) {
        appendBits(queue, bitstreamOf(e, sl), sl);
        return;
    }
    if (type.kind == ast::SymbolKind::AssociativeArrayType)
        unsupported(sl, "streaming of a value of this type");
    // A queue or dynamic array: its elements in index order (11.4.14.1).
    const auto& elementType = type.getArrayElementType()->getCanonicalType();
    if (!elementType.isIntegral() && !elementType.isString())
        unsupported(sl, "streaming of a value of this type");
    const Val container = snapshotValue(lowerExpr(e), sl);
    const auto element = design_.types[container.type.detail.index()].value;
    const auto size = emit(Op::ContainerSize, index, {container.op}, sl);
    countUp(
        constant(index, 0), size,
        [&](const Val& i) {
            const auto value = emit(Op::ContainerRead, element, {container.op, i.op}, sl);
            if (elementType.isString())
                appendString(value);
            else
                appendBits(queue, value, sl);
        },
        sl);
}

Val Lowerer::streamBits(const ast::StreamingConcatenationExpression& s, slang::SourceLocation sl) {
    const auto queue = bitQueue(sl);
    for (const auto& se : s.streams()) {
        if (se.withExpr != nullptr) unsupported(sl, "streaming with a with clause");
        appendStreamOperand(queue, *se.operand, sl);
    }
    Val bits = emit(Op::LoadRef, sir::queueType(queue.type.detail), {queue.op}, sl);
    if (s.getSliceSize() == 0) return bits;
    const auto size = emit(Op::ContainerSize, sir::u2(64), {bits.op}, sl);
    return reorderBits(bits, size, s.getSliceSize(), true, sl);
}

Val Lowerer::reorderBits(const Val& bits, const Val& count, std::uint64_t slice, bool packing,
                         slang::SourceLocation sl) {
    // Packing takes the blocks from the right end, the leftmost one short
    // when count is not a multiple of slice; unpacking cuts them from the
    // left end. Either way the blocks come out in reverse order, each one's
    // bits as they were (VALUE_SEMANTICS.md 8).
    const auto index = sir::u2(64);
    const auto k = constant(index, slice);
    const auto out = bitQueue(sl);
    const auto blocks =
        emit(Op::Div, index,
             {emit(Op::Add, index, {count.op, constant(index, slice - 1).op}, sl).op, k.op}, sl);
    countUp(
        constant(index, 0), blocks,
        [&](const Val& m) {
            Val lo, hi;
            if (packing) {
                hi =
                    emit(Op::Sub, index, {count.op, emit(Op::Mul, index, {m.op, k.op}, sl).op}, sl);
                const auto longer = emit(Op::Gt, sir::u2(1), {hi.op, k.op}, sl);
                lo = emit(
                    Op::Select, index,
                    {longer.op, emit(Op::Sub, index, {hi.op, k.op}, sl).op, constant(index, 0).op},
                    sl);
            } else {
                const auto last = emit(Op::Sub, index, {blocks.op, constant(index, 1).op}, sl);
                lo = emit(Op::Mul, index, {emit(Op::Sub, index, {last.op, m.op}, sl).op, k.op}, sl);
                const auto end = emit(Op::Add, index, {lo.op, k.op}, sl);
                const auto inside = emit(Op::Lt, sir::u2(1), {end.op, count.op}, sl);
                hi = emit(Op::Select, index, {inside.op, end.op, count.op}, sl);
            }
            countUp(
                lo, hi,
                [&](const Val& b) {
                    const auto bit = emit(Op::ContainerRead, sir::u4(1), {bits.op, b.op}, sl);
                    emitVoid(Op::QueuePushBack, {Operand::typeRow(out.type.detail), out.op, bit.op},
                             sl);
                },
                sl);
        },
        sl);
    return emit(Op::LoadRef, sir::queueType(out.type.detail), {out.op}, sl);
}

Val Lowerer::bitsAt(const Val& bits, const Val& first, const Val& count, std::uint32_t width,
                    slang::SourceLocation sl) {
    const auto index = sir::u2(64);
    const auto type = sir::u4(width);
    const auto value = newFrameVar(type);
    emitVoid(Op::Fstore, {Operand::frame(value), constant(type, 0).op}, sl);
    countUp(
        constant(index, 0), count,
        [&](const Val& i) {
            const auto at = emit(Op::Add, index, {first.op, i.op}, sl);
            const auto bit = emit(Op::ContainerRead, sir::u4(1), {bits.op, at.op}, sl);
            Val next = bit;
            if (width > 1) {
                const auto old = emit(Op::Fload, type, {Operand::frame(value)}, sl);
                const auto low = emit(Op::Partsel, sir::u4(width - 1),
                                      {old.op, constant(sir::u2(32), 0).op}, sl);
                next = emit(Op::Concat, type, {low.op, bit.op}, sl);
            }
            emitVoid(Op::Fstore, {Operand::frame(value), next.op}, sl);
        },
        sl);
    // Left-aligned: the bits not given are zeros on the right.
    const auto shift = emit(Op::Sub, index, {constant(index, width).op, count.op}, sl);
    return emit(Op::Shl, type, {emit(Op::Fload, type, {Operand::frame(value)}, sl).op, shift.op},
                sl);
}

Val Lowerer::streamValue(const Val& bits, sir::Type want, slang::SourceLocation sl) {
    const auto index = sir::u2(64);
    const auto count = emit(Op::ContainerSize, index, {bits.op}, sl);
    const auto minimum = [&](const Val& a, const Val& b) {
        return emit(Op::Select, index, {emit(Op::Lt, sir::u2(1), {a.op, b.op}, sl).op, a.op, b.op},
                    sl);
    };
    if (sir::isIntegral(want)) {
        // A fixed-size target: wider streams are an error (11.4.14).
        const auto wide = emit(Op::Gt, sir::u2(1), {count.op, constant(index, want.width).op}, sl);
        const auto error = newBlock(), fits = newBlock();
        terminate(Op::BrIf, {wide.op, Operand::block(error), Operand::block(fits)}, sl);
        setBlock(error);
        emitVoid(Op::DesignError, {Operand::str("stream is wider than its target")}, sl);
        jump(fits, sl);
        setBlock(fits);
        return coerce(bitsAt(bits, constant(index, 0), minimum(count, constant(index, want.width)),
                             want.width, sl),
                      want, sl);
    }
    if (want.kind == sir::TypeKind::String) {
        // Bytes in order; a zero byte adds nothing, as in 7.6.
        const auto text = sir::Type{sir::TypeKind::String, 0};
        const auto result = newFrameVar(text);
        emitVoid(Op::Fstore, {Operand::frame(result), stringConstant("").op}, sl);
        const auto bytes = emit(
            Op::Div, index,
            {emit(Op::Add, index, {count.op, constant(index, 7).op}, sl).op, constant(index, 8).op},
            sl);
        countUp(
            constant(index, 0), bytes,
            [&](const Val& i) {
                const auto first = emit(Op::Mul, index, {i.op, constant(index, 8).op}, sl);
                const auto left = emit(Op::Sub, index, {count.op, first.op}, sl);
                const auto byte = bitsAt(bits, first, minimum(left, constant(index, 8)), 8, sl);
                const auto old = emit(Op::Fload, text, {Operand::frame(result)}, sl);
                const auto added =
                    emit(Op::Concat, text, {old.op, emit(Op::Itos, text, {byte.op}, sl).op}, sl);
                emitVoid(Op::Fstore, {Operand::frame(result), added.op}, sl);
            },
            sl);
        return emit(Op::Fload, text, {Operand::frame(result)}, sl);
    }
    if (!sir::isContainer(want) || want.kind == sir::TypeKind::Assoc)
        unsupported(sl, "streaming into this target");
    // A queue or dynamic array: as few elements as hold the stream, zeros on
    // the right (11.4.14).
    const auto element = design_.types[want.detail.index()].value;
    if (!sir::isIntegral(element)) unsupported(sl, "streaming into this target");
    const auto ew = constant(index, element.width);
    const auto out = sequenceBufferType(element);
    const auto frame = newFrameVar(out);
    emitVoid(Op::Fstore, {Operand::frame(frame), constant(out, 0).op}, sl);
    const auto receiver = emit(Op::RefMake, sir::refType(out.detail), {Operand::frame(frame)}, sl);
    const auto elements = emit(
        Op::Div, index,
        {emit(Op::Add, index, {count.op, constant(index, element.width - 1).op}, sl).op, ew.op},
        sl);
    countUp(
        constant(index, 0), elements,
        [&](const Val& i) {
            const auto first = emit(Op::Mul, index, {i.op, ew.op}, sl);
            const auto left = emit(Op::Sub, index, {count.op, first.op}, sl);
            const auto value =
                coerce(bitsAt(bits, first, minimum(left, ew), element.width, sl), element, sl);
            emitVoid(Op::QueuePushBack, {Operand::typeRow(out.detail), receiver.op, value.op}, sl);
        },
        sl);
    return coerce(emit(Op::LoadRef, sir::queueType(out.detail), {receiver.op}, sl), want, sl);
}

void Lowerer::lowerDynamicUnpack(const ast::StreamingConcatenationExpression& s,
                                 const ast::Expression& rhs, slang::SourceLocation sl) {
    // The source's bits first, then the targets from the left (11.4.14.3).
    // The first dynamically sized target takes the bits that the fixed-size
    // targets after it do not need, in whole elements; later ones are left
    // empty (11.4.14.4; VALUE_SEMANTICS.md 8).
    const auto index = sir::u2(64);
    Val bits;
    if (const auto* stream = streamIn(rhs)) {
        bits = streamBits(*stream, sl);
    } else {
        const auto queue = bitQueue(sl);
        appendStreamOperand(queue, rhs, sl);
        bits = emit(Op::LoadRef, sir::queueType(queue.type.detail), {queue.op}, sl);
    }
    struct Target {
        const ast::Expression* e;
        std::uint32_t width;  ///< Fixed: its bits; dynamic: an element's.
        bool dynamic;
    };
    std::vector<Target> targets;
    std::uint64_t fixed = 0;
    for (const auto& se : s.streams()) {
        if (se.withExpr != nullptr) unsupported(sl, "streaming with a with clause");
        const auto& op = *se.operand;
        if (op.kind == ast::ExpressionKind::Streaming)
            unsupported(sl, "unpacking a nested stream with dynamically sized data");
        const auto& type = op.type->getCanonicalType();
        if (!dynamicallySized(type)) {
            const auto w = type.getBitstreamWidth();
            if (w == 0 || w > UINT32_MAX) unsupported(sl, "unpacking this stream");
            targets.push_back({&op, static_cast<std::uint32_t>(w), false});
            fixed += w;
            continue;
        }
        if (type.kind == ast::SymbolKind::AssociativeArrayType)
            unsupported(sl, "unpacking into this target");
        if (type.isString()) {
            targets.push_back({&op, 8, true});
            continue;
        }
        const auto& element = type.getArrayElementType()->getCanonicalType();
        if (!element.isIntegral()) unsupported(sl, "unpacking into this target");
        targets.push_back({&op, static_cast<std::uint32_t>(element.getBitWidth()), true});
    }
    const auto count = emit(Op::ContainerSize, index, {bits.op}, sl);
    const auto need = constant(index, fixed);
    const auto shortStream = emit(Op::Lt, sir::u2(1), {count.op, need.op}, sl);
    const auto error = newBlock(), enough = newBlock();
    terminate(Op::BrIf, {shortStream.op, Operand::block(error), Operand::block(enough)}, sl);
    setBlock(error);
    emitVoid(Op::DesignError, {Operand::str("stream has fewer bits than its targets need")}, sl);
    jump(enough, sl);
    setBlock(enough);
    const auto spare = emit(
        Op::Select, index,
        {shortStream.op, constant(index, 0).op, emit(Op::Sub, index, {count.op, need.op}, sl).op},
        sl);
    // The bits used: the fixed-size targets' and the first dynamic target's
    // whole elements.
    Val used = need;
    std::optional<Val> share;  // The first dynamic target's element count.
    for (const auto& target : targets)
        if (target.dynamic) {
            share = emit(Op::Div, index, {spare.op, constant(index, target.width).op}, sl);
            used =
                emit(Op::Add, index,
                     {need.op,
                      emit(Op::Mul, index, {share->op, constant(index, target.width).op}, sl).op},
                     sl);
            break;
        }
    if (s.getSliceSize() != 0) bits = reorderBits(bits, used, s.getSliceSize(), false, sl);
    const auto position = newFrameVar(index);
    emitVoid(Op::Fstore, {Operand::frame(position), constant(index, 0).op}, sl);
    bool first = true;
    for (const auto& target : targets) {
        const auto at = emit(Op::Fload, index, {Operand::frame(position)}, sl);
        const auto& type = target.e->type->getCanonicalType();
        if (!target.dynamic) {
            const auto value = bitsAt(bits, at, constant(index, target.width), target.width, sl);
            std::vector<Place> places;
            bitstreamPlaces(*target.e, places, sl);
            const Place all = concatPlace(std::move(places), value.type, sl);
            storePlace(all, value, false, sl);
            emitVoid(Op::Fstore,
                     {Operand::frame(position),
                      emit(Op::Add, index, {at.op, constant(index, target.width).op}, sl).op},
                     sl);
            continue;
        }
        const auto want = typeOf(type, sl);
        // The first dynamic target has the share; the loop above set it.
        const auto elements = first && share ? *share : constant(index, 0);
        first = false;
        Val value;
        const auto ew = constant(index, target.width);
        if (type.isString()) {
            const auto text = sir::Type{sir::TypeKind::String, 0};
            const auto result = newFrameVar(text);
            emitVoid(Op::Fstore, {Operand::frame(result), stringConstant("").op}, sl);
            countUp(
                constant(index, 0), elements,
                [&](const Val& i) {
                    const auto from = emit(Op::Add, index,
                                           {at.op, emit(Op::Mul, index, {i.op, ew.op}, sl).op}, sl);
                    const auto byte = bitsAt(bits, from, ew, 8, sl);
                    const auto old = emit(Op::Fload, text, {Operand::frame(result)}, sl);
                    emitVoid(Op::Fstore,
                             {Operand::frame(result),
                              emit(Op::Concat, text,
                                   {old.op, emit(Op::Itos, text, {byte.op}, sl).op}, sl)
                                  .op},
                             sl);
                },
                sl);
            value = emit(Op::Fload, text, {Operand::frame(result)}, sl);
        } else {
            const auto element = design_.types[want.detail.index()].value;
            const auto out = sequenceBufferType(element);
            const auto frame = newFrameVar(out);
            emitVoid(Op::Fstore, {Operand::frame(frame), constant(out, 0).op}, sl);
            const auto receiver =
                emit(Op::RefMake, sir::refType(out.detail), {Operand::frame(frame)}, sl);
            countUp(
                constant(index, 0), elements,
                [&](const Val& i) {
                    const auto from = emit(Op::Add, index,
                                           {at.op, emit(Op::Mul, index, {i.op, ew.op}, sl).op}, sl);
                    const auto item = coerce(bitsAt(bits, from, ew, target.width, sl), element, sl);
                    emitVoid(Op::QueuePushBack,
                             {Operand::typeRow(out.detail), receiver.op, item.op}, sl);
                },
                sl);
            value = coerce(emit(Op::LoadRef, sir::queueType(out.detail), {receiver.op}, sl),
                           unboundedContainerType(want, sl), sl);
        }
        storePlace(placeOf(*target.e, sl), value, false, sl);
        emitVoid(
            Op::Fstore,
            {Operand::frame(position),
             emit(Op::Add, index, {at.op, emit(Op::Mul, index, {elements.op, ew.op}, sl).op}, sl)
                 .op},
            sl);
    }
}

}  // namespace kirimasim::front
