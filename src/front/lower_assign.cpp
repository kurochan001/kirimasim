// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of aggregate values and of assignments to SIR.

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

bool Lowerer::isAggregate(const ast::Type& t) {
    return recordOf(t).has_value() ||
           t.getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType;
}

void Lowerer::aggregateValues(const ast::Expression& e, const ast::Type& t, std::vector<Val>& out,
                              slang::SourceLocation sl) {
    // The values of an unpacked array or structure, single values in order:
    // array elements from the left bound, structure members in declaration
    // order, nested ones in turn (VALUE_SEMANTICS.md 3.14).
    const ast::Expression* r = &e;
    while (r->kind == ast::ExpressionKind::Conversion && !appliesBounds(*r) && !regroupsBits(*r) &&
           isAggregate(*r->as<ast::ConversionExpression>().operand().type))
        r = &r->as<ast::ConversionExpression>().operand();
    const ast::Type& ct = t.getCanonicalType();
    const auto st = recordOf(ct);
    if (isAggregate(ct) && isPattern(*r) && !appliesBounds(*r)) {
        const std::vector<const ast::Expression*> elems = patternElements(*r);
        if (st) {
            if (elems.size() != st->fields().size()) unsupported(sl, "pattern of this size");
            for (std::size_t i = 0; i < elems.size(); ++i)
                aggregateValues(*elems[i], st->fields()[i]->getType(), out, sl);
            return;
        }
        if (ct.kind != ast::SymbolKind::FixedSizeUnpackedArrayType)
            unsupported(sl, "comparison of this array");
        const auto& at = ct.as<ast::FixedSizeUnpackedArrayType>();
        if (elems.size() != at.range.width()) unsupported(sl, "pattern of this size");
        for (const ast::Expression* el : elems)
            aggregateValues(*el, at.elementType, out, sl);
        return;
    }
    if (r->kind == ast::ExpressionKind::TaggedUnion && st) return assignedValues(*r, ct, out, sl);
    if (!isAggregate(ct)) {
        out.push_back(coerce(soughtExpr(*r), typeOf(ct, sl), sl));
        return;
    }
    if (recordOf(ct).has_value() && structContainerPop(*r, out, sl)) return;
    if (recordElement(ct).has_value()) {
        const std::optional<Storage> src =
            r->kind == ast::ExpressionKind::ConditionalOp ? std::nullopt : storageOf(*r, sl, true);
        if (!src) return assignedValues(*r, ct, out, sl);
        if (!isAggregate(*r->type)) unsupported(sl, "comparison of this structure value");
        storageValues(*src, ct, out, sl);
        return;
    }
    const std::optional<ArrayTarget> a = arrayTarget(*r);
    if (!a) {
        // A slice (VALUE_SEMANTICS.md 3.13).
        const std::optional<Storage> src = storageOf(*r, sl, true);
        if (!src) return assignedValues(*r, ct, out, sl);
        storageValues(*src, ct, out, sl);
        return;
    }
    arrayValues(baseOf(*a), a->indices, out, sl);
}

void Lowerer::assignedValues(const ast::Expression& e, const ast::Type& t, std::vector<Val>& out,
                             slang::SourceLocation sl) {
    // The values that an assignment of it would give a variable of type t.
    Stores stores;
    assignAggregate(tempStorage(t, sl), t, e, stores, sl);
    for (const auto& [place, value] : stores)
        out.push_back(value);
}

void Lowerer::arrayValues(const ArrayBase& s, std::vector<std::int64_t> indices,
                          std::vector<Val>& out, slang::SourceLocation sl) {
    const std::vector<sir::ArrayDim>& dims = dimsOf(s);
    if (indices.size() == dims.size()) {
        const Place p = elementPlace(s, indices);
        out.push_back(loadPlace(p, sl));
        return;
    }
    const sir::ArrayDim d = dims[indices.size()];
    const std::int64_t step = d.left <= d.right ? 1 : -1;
    for (std::int64_t i = d.left;; i += step) {
        indices.push_back(i);
        arrayValues(s, indices, out, sl);
        indices.pop_back();
        if (i == d.right) break;
    }
}

Val Lowerer::compareAggregates(const ast::BinaryExpression& b, slang::SourceLocation sl) {
    // == is 0 if a pair is 0, else x if a pair is x, else 1: the AND of
    // the pairs' ==; === the AND of their ===; != and !== the negation
    // (VALUE_SEMANTICS.md 3.14). Both sides are evaluated, left first.
    using BO = ast::BinaryOperator;
    const bool caseEq = b.op == BO::CaseEquality || b.op == BO::CaseInequality;
    std::vector<Val> l;
    std::vector<Val> r;
    aggregateValues(b.left(), *b.left().type, l, sl);
    aggregateValues(b.right(), *b.left().type, r, sl);
    if (l.size() != r.size() || l.empty()) unsupported(sl, "comparison of these aggregates");
    const auto pair = [&](std::size_t i) {
        // Reals and strings have no x or z: their === is ==.
        if (sir::isContainer(l[i].type))
            return compareContainerValues({snapshotValue(l[i], sl)}, {snapshotValue(r[i], sl)},
                                          caseEq, sl);
        const bool bits = sir::isIntegral(l[i].type) && sir::isIntegral(r[i].type);
        return compareValues(caseEq && bits ? Op::Ceq : Op::Eq, l[i], r[i], sl);
    };
    Val all = pair(0);
    for (std::size_t i = 1; i < l.size(); ++i)
        all = bitOp(Op::And, all, pair(i), sl);
    if (b.op == BO::Inequality || b.op == BO::CaseInequality)
        all = emit(Op::Not, all.type, {all.op}, sl);
    return all;
}

Val Lowerer::compareContainers(const ast::BinaryExpression& b, slang::SourceLocation sl) {
    // Arrays of a dynamic size compare as other unpacked arrays do (7.4.6,
    // VALUE_SEMANTICS.md 3.14), element by element with the same operator;
    // two of different sizes are unequal. Both sides are evaluated, left
    // first, and captured before the elements are read.
    using BO = ast::BinaryOperator;
    const bool caseEq = b.op == BO::CaseEquality || b.op == BO::CaseInequality;
    const auto side = [&](const ast::Expression& e) {
        std::vector<Val> values;
        if (const auto record = recordContainer(*e.type))
            values = memberContainers(e, *record, containerRows(*e.type, sl), sl);
        else
            values = {lowerExpr(e)};
        for (Val& value : values)
            value = snapshotValue(value, sl);
        return values;
    };
    const auto left = side(b.left());
    const auto right = side(b.right());
    Val value = compareContainerValues(left, right, caseEq, sl);
    if (b.op == BO::Inequality || b.op == BO::CaseInequality)
        value = emit(Op::Not, value.type, {value.op}, sl);
    return value;
}

Val Lowerer::compareContainerValues(const std::vector<Val>& left, const std::vector<Val>& right,
                                    bool caseEq, slang::SourceLocation sl) {
    checkStack(sl);
    // Whether a pair of single values can be x.
    const auto fourState = [&](auto& self, Type t) -> bool {
        return sir::isContainer(t) ? self(self, design_.typeEntry(t.detail).value)
                                   : sir::isIntegral(t) && sir::isFourState(t);
    };
    const Type result =
        !caseEq && std::ranges::any_of(left,
                                       [&](const Val& v) { return fourState(fourState, v.type); })
            ? sir::u4(1)
            : sir::u2(1);
    const auto size = sir::u2(64);
    const bool assoc = left.front().type.kind == sir::TypeKind::Assoc;
    const auto nl = emit(Op::ContainerSize, size, {left.front().op}, sl);
    const auto nr = emit(Op::ContainerSize, size, {right.front().op}, sl);
    const auto all = newFrameVar(result);
    emitVoid(
        Op::Fstore,
        {Operand::frame(all), coerce(emit(Op::Eq, sir::u2(1), {nl.op, nr.op}, sl), result, sl).op},
        sl);
    const auto counter = newFrameVar(size);
    emitVoid(Op::Fstore, {Operand::frame(counter), constant(size, 0).op}, sl);
    const auto head = newBlock(), body = newBlock(), done = newBlock();
    jump(head, sl);
    setBlock(head);
    const auto i = emit(Op::Fload, size, {Operand::frame(counter)}, sl);
    const auto same = emit(Op::Eq, sir::u2(1), {nl.op, nr.op}, sl);
    const auto inside = emit(Op::Lt, sir::u2(1), {i.op, nl.op}, sl);
    const auto more = emit(Op::And, sir::u2(1), {same.op, inside.op}, sl);
    terminate(Op::BrIf, {more.op, Operand::block(body), Operand::block(done)}, sl);
    setBlock(body);
    const auto add = [&](const Val& pair) {
        const auto old = emit(Op::Fload, result, {Operand::frame(all)}, sl);
        emitVoid(Op::Fstore,
                 {Operand::frame(all), bitOp(Op::And, old, coerce(pair, result, sl), sl).op}, sl);
    };
    // Each side is read at its own keys: they differ when the arrays do.
    std::vector<Operand> leftKeys, rightKeys;
    if (assoc) {
        // The entries in the order of their keys: the keys, then the elements.
        const auto parts = design_.typeEntry(left.front().type.detail).keyParts;
        for (std::uint32_t part = 0; part < parts.size(); ++part) {
            const auto key = [&](const Val& from) {
                return emit(Op::ContainerRead, parts[part],
                            {from.op, Operand::str("key"), i.op, constant(sir::u2(32), part).op},
                            sl);
            };
            const Val a = key(left.front()), c = key(right.front());
            leftKeys.push_back(a.op);
            rightKeys.push_back(c.op);
            // An equal key has no X or Z: which equality is asked makes no difference.
            add(sir::isContainer(parts[part])
                    ? compareContainerValues({a}, {c}, true, sl)
                    : compareValues(sir::isIntegral(parts[part]) ? Op::Ceq : Op::Eq, a, c, sl));
        }
    }
    std::vector<Val> nestedLeft, nestedRight;
    for (std::size_t k = 0; k < left.size(); ++k) {
        const Type element = design_.typeEntry(left[k].type.detail).value;
        const auto read = [&](const Val& from, const std::vector<Operand>& keys) {
            std::vector<Operand> operands{from.op};
            if (assoc)
                operands.insert(operands.end(), keys.begin(), keys.end());
            else
                operands.push_back(i.op);
            return emit(Op::ContainerRead, element, std::move(operands), sl);
        };
        const auto a = read(left[k], leftKeys);
        const auto c = read(right[k], rightKeys);
        if (sir::isContainer(element)) {
            nestedLeft.push_back(a);
            nestedRight.push_back(c);
            continue;
        }
        add(compareValues(caseEq && sir::isIntegral(element) ? Op::Ceq : Op::Eq, a, c, sl));
    }
    if (!nestedLeft.empty()) add(compareContainerValues(nestedLeft, nestedRight, caseEq, sl));
    emitVoid(Op::Fstore,
             {Operand::frame(counter), emit(Op::Add, size, {i.op, constant(size, 1).op}, sl).op},
             sl);
    jump(head, sl);
    setBlock(done);
    return emit(Op::Fload, result, {Operand::frame(all)}, sl);
}

// --- Assignments -------------------------------------------------------------

Val Lowerer::lowerStreamAssignment(const ast::AssignmentExpression& a,
                                   const ast::StreamingConcatenationExpression& stream,
                                   const ast::TimingControl* event) {
    const auto sl = a.sourceRange.start();
    Val st = lowerStream(stream, sl);
    const auto count = event ? std::optional{eventNbaCount(*event, sl)} : std::nullopt;
    EventNbaCapture capture;
    std::vector<Place> places;
    bitstreamPlaces(a.left(), places, sl);
    const Place all = concatPlace(std::move(places), st.type, sl);
    if (st.type.width > all.width) unsupported(sl, "stream wider than its target");
    if (st.type.width < all.width)
        st = emit(Op::Concat, integral(sir::isFourState(st.type), false, all.width),
                  {st.op, constant(sir::u2(all.width - st.type.width), 0).op}, sl);
    storePlace(all, st, a.isNonBlocking(), sl, std::nullopt, event ? &capture : nullptr);
    if (event != nullptr && count.has_value()) finishEventNba(capture, *event, *count, sl);
    return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
}

void Lowerer::checkNonblockingTargets(const ast::Expression& target) {
    // slang checks every target but the elements of a pattern.
    for (const ast::Expression* part : netLvalueParts(target)) {
        checkNonblockingTargets(*part);
        const ast::Expression* root = part;
        for (;;) {
            if (const auto* element = root->as_if<ast::ElementSelectExpression>())
                root = &element->value();
            else if (const auto* range = root->as_if<ast::RangeSelectExpression>())
                root = &range->value();
            else if (const auto* member = root->as_if<ast::MemberAccessExpression>();
                     member != nullptr && member->member.kind == ast::SymbolKind::Field)
                root = &member->value();
            else
                break;
        }
        if (root->kind != ast::ExpressionKind::NamedValue) continue;
        const ast::ValueSymbol& symbol = root->as<ast::NamedValueExpression>().symbol;
        const auto* variable = symbol.as_if<ast::VariableSymbol>();
        if (variable != nullptr && variable->kind != ast::SymbolKind::ClassProperty &&
            variable->lifetime == ast::VariableLifetime::Automatic &&
            !variable->flags.has(ast::VariableFlags::RefStatic))
            error(part->sourceRange.start(), "nonblocking assignment to automatic variable '" +
                                                 std::string(variable->name) + "' is not allowed");
    }
}

std::vector<const ast::Expression*> Lowerer::patternTargets(const ast::Expression& pattern) {
    std::vector<const ast::Expression*> elements = patternElements(pattern);
    for (const ast::Expression* element : elements) {
        // The elements of a nested pattern are checked when it is taken apart.
        if (!isPattern(*element) && !element->type->isBitstreamType())
            error(element->sourceRange.start(),
                  "an element of an assignment pattern that is assigned to must have a "
                  "bit-stream type");
    }
    return elements;
}

void Lowerer::targetPlaces(const ast::Expression& e, std::vector<Place>& out,
                           slang::SourceLocation sl) {
    checkStack(e.sourceRange.start());
    if (!isAggregate(*e.type)) {
        out.push_back(placeOf(e, sl));
        return;
    }
    if (isPattern(e)) {
        for (const ast::Expression* element : patternTargets(e))
            targetPlaces(*element, out, sl);
        return;
    }
    if (isRow(e)) return rowPlaces(e, out, sl);
    if (overlayAround(e) != nullptr) return overlaidPlaces(e, out, sl);
    const auto storage = storageOf(e, sl, true);
    if (!storage) unsupported(sl, "aggregate assignment target");
    storagePlaces(*storage, *e.type, out, sl);
}

void Lowerer::targetStores(const ast::Expression& target, const Storage& from, const ast::Type& t,
                           Stores& out, slang::SourceLocation sl) {
    if (!isPattern(target) && !isRow(target) && overlayAround(target) == nullptr) {
        const auto to = storageOf(target, sl, true);
        if (!to) unsupported(sl, "aggregate assignment target");
        copyAggregate(*to, from, t, out, sl);
        return;
    }
    std::vector<Place> places;
    targetPlaces(target, places, sl);
    std::vector<Val> values;
    storageValues(from, t, values, sl);
    if (places.size() != values.size()) throw std::logic_error("pattern target shapes differ");
    for (std::size_t i = 0; i < places.size(); ++i)
        out.emplace_back(std::move(places[i]), values[i]);
}

void Lowerer::storeTarget(const ast::Expression& target, const Storage& from, const ast::Type& t,
                          slang::SourceLocation sl) {
    Stores stores;
    targetStores(target, from, t, stores, sl);
    flushStores(stores, false, sl);
}

Val Lowerer::lowerAggregateAssignment(const ast::AssignmentExpression& a,
                                      const ast::Expression* delay,
                                      const ast::TimingControl* event) {
    const slang::SourceLocation sl = a.sourceRange.start();
    // A fixed layout emits no runtime target evaluation and can be reused
    // as pending stores. Other targets use a private layout until every
    // RHS value is captured (VALUE_SEMANTICS 3.1, 3.13; SIR_SPEC.md 7.3).
    const auto fixedTarget = [&](const ast::Expression& e, auto&& self) -> bool {
        checkStack(e.sourceRange.start());
        if (e.kind == ast::ExpressionKind::NamedValue ||
            e.kind == ast::ExpressionKind::HierarchicalValue)
            return true;
        if (isUnpackedMember(e)) return self(e.as<ast::MemberAccessExpression>().value(), self);
        if (e.kind == ast::ExpressionKind::ElementSelect) {
            const auto& select = e.as<ast::ElementSelectExpression>();
            return select.value().type->getCanonicalType().kind ==
                       ast::SymbolKind::FixedSizeUnpackedArrayType &&
                   !hasConditionChecks(select.selector()) &&
                   constInt(select.selector()).has_value() && self(select.value(), self);
        }
        return false;
    };
    std::optional<Storage> dst =
        fixedTarget(a.left(), fixedTarget) ? storageOf(a.left(), sl) : std::nullopt;
    Stores values;
    SizeCheck sizes(*this, a.right(), sl);
    assignAggregate(dst ? *dst : tempStorage(*a.left().type, sl), *a.left().type, a.right(), values,
                    sl);
    const std::optional<Val> ticks =
        delay != nullptr ? std::optional{delayValue(*delay, sl)} : std::nullopt;
    const auto count = event ? std::optional{eventNbaCount(*event, sl)} : std::nullopt;
    EventNbaCapture capture;
    if (dst) {
        sizes.whenFits(sl, [&] {
            flushStores(values, a.isNonBlocking(), sl, ticks, event ? &capture : nullptr);
            if (event != nullptr && count.has_value()) finishEventNba(capture, *event, *count, sl);
        });
        return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
    }
    std::vector<Place> targets;
    targetPlaces(a.left(), targets, sl);
    if (targets.size() != values.size())
        throw std::logic_error("aggregate capture and target shapes differ");
    sizes.whenFits(sl, [&] {
        for (std::size_t i = 0; i < targets.size(); ++i)
            storePlace(targets[i], values[i].second, a.isNonBlocking(), sl, ticks,
                       event ? &capture : nullptr);
        if (event != nullptr && count.has_value()) finishEventNba(capture, *event, *count, sl);
    });
    return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
}

Val Lowerer::lowerDelayedAssignment(const ast::AssignmentExpression& a) {
    // a = #d b and a = @(e) b compute b first and assign it when the delay
    // or event comes, the target's indices then; a <= #d b decides both
    // now and updates in the NBA region d later (SCHEDULER_SPEC.md 8, 13;
    // 9.4.5). The value lives in a frame variable across the wait.
    const slang::SourceLocation sl = a.sourceRange.start();
    const ast::TimingControl& t = *a.timingControl;
    if (a.isNonBlocking() && t.kind != ast::TimingControlKind::Delay) return lowerEventNba(a);
    if (a.isNonBlocking() && t.kind == ast::TimingControlKind::Delay &&
        a.left().kind == ast::ExpressionKind::Streaming) {
        lowerUnpack(a.left().as<ast::StreamingConcatenationExpression>(), a.right(), true, sl,
                    &t.as<ast::DelayControl>().expr);
        return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
    }
    const bool aggregate = isAggregate(*a.left().type);
    if (aggregate && a.isNonBlocking() && !a.isCompound() &&
        t.kind == ast::TimingControlKind::Delay)
        return lowerAggregateAssignment(a, &t.as<ast::DelayControl>().expr);
    if (aggregate && !a.isNonBlocking() && !a.isCompound()) {
        // Only private frame storage survives this wait. Capture all RHS
        // leaves now and choose the actual target after the control (8).
        const Storage saved = tempStorage(*a.left().type, sl);
        Stores captured;
        SizeCheck sizes(*this, a.right(), sl);
        assignAggregate(saved, *a.left().type, a.right(), captured, sl);
        flushStores(captured, false, sl);
        lowerTiming(t);
        Stores resumed;
        targetStores(a.left(), saved, *a.left().type, resumed, sl);
        sizes.whenFits(sl, [&] { flushStores(resumed, false, sl); });
        return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
    }
    if (a.isCompound() || recordOf(*a.left().type).has_value() || isAggregate(*a.left().type) ||
        a.left().kind == ast::ExpressionKind::Streaming)
        unsupported(sl, "intra-assignment timing control on this assignment");
    const Type lt = typeOf(*a.left().type, sl);
    SizeCheck sizes(*this, a.right(), sl);
    Val v = sir::isContainer(lt) ? snapshotValue(lowerExpr(a.right()), sl)
                                 : coerce(lowerExpr(a.right()), lt, sl);
    if (a.isNonBlocking()) {
        if (t.kind != ast::TimingControlKind::Delay)
            unsupported(sl, "nonblocking assignment with an event control");
        const Val ticks = delayValue(t.as<ast::DelayControl>().expr, sl);
        // Capture every target index now; storePlace handles the same
        // places as an undelayed write (SIR_SPEC.md 5.3, 7.3).
        const Place p = placeOf(a.left(), sl);
        sizes.whenFits(sl, [&] { storePlace(p, v, true, sl, ticks); });
        return v;
    }
    const sir::FrameVarId f = newFrameVar(v.type);
    emitVoid(Op::Fstore, {Operand::frame(f), v.op}, sl);
    lowerTiming(t);
    const Val later = emit(Op::Fload, v.type, {Operand::frame(f)}, sl);
    const auto target = placeOf(a.left(), sl);
    sizes.whenFits(sl, [&] { storePlace(target, later, false, sl); });
    return later;
}

void Lowerer::storeMembers(const Storage& dst, const Record& record, const ast::Expression& rhs,
                           slang::SourceLocation sl) {
    std::vector<Type> rows;
    rows.reserve(leafCount(record.type()));
    for (std::uint32_t k = 0; k < leafCount(record.type()); ++k)
        rows.push_back(storageType(leafAt(dst, k)));
    SizeCheck sizes(*this, rhs, sl);
    const auto values = memberContainers(rhs, record, rows, sl);
    sizes.whenFits(sl, [&] {
        for (std::uint32_t k = 0; k < leafCount(record.type()); ++k)
            storePlace(storagePlace(leafAt(dst, k)), values[k], false, sl);
    });
}

Val Lowerer::lowerAssignment(const ast::AssignmentExpression& a) {
    const slang::SourceLocation sl = a.sourceRange.start();
    if (a.isNonBlocking()) checkNonblockingTargets(a.left());
    if (const auto option = coverageOptionAccess(a.left()))
        return lowerCoverageOptionStore(*option, a);
    if (const auto* clockvar = drivenClockvar(a.left())) return lowerClockingDrive(a, *clockvar);
    if (a.timingControl != nullptr) return lowerDelayedAssignment(a);
    if (const auto record = recordContainer(*a.left().type)) {
        // A whole container of structures, member container by member
        // container (SIR_SPEC.md 4.2): d = new[n], d = new[n](e), and a copy
        // of another container of the same structure (7.5.1, 7.6, 7.9.9).
        // Every value is taken before any member container is written.
        if (a.isCompound() || a.isNonBlocking())
            unsupported(sl, "container of unpacked structures used as a whole here");
        const auto st = storageOf(a.left(), sl);
        if (!st) unsupported(sl, "container of unpacked structures used as a whole here");
        storeMembers(*st, *record, a.right(), sl);
        return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
    }
    // A whole container: the target is cleared and gets a copy of every
    // element or entry of the source (7.6, 7.9.9).
    if (isDynamicContainer(*a.left().type) || a.left().type->isAssociativeArray()) {
        if (a.isCompound()) unsupported(sl, "compound assignment to a dynamic container value");
        SizeCheck sizes(*this, a.right(), sl);
        const auto value = snapshotValue(lowerExpr(a.right()), sl);
        const auto target = placeOf(a.left(), sl);
        sizes.whenFits(sl, [&] { storePlace(target, value, a.isNonBlocking(), sl); });
        return a.isNonBlocking() ? value : loadPlace(target, sl);
    }
    if (a.left().kind == ast::ExpressionKind::Streaming) {
        lowerUnpack(a.left().as<ast::StreamingConcatenationExpression>(), a.right(),
                    a.isNonBlocking(), sl);
        return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
    }
    if (a.isCompound()) {
        // a op= b is a = a op (b) with the indices of a evaluated once
        // (11.4.1): the target's indices, its value, then b. slang gives
        // the right side as `<lvalue> op b`, the lvalue as an
        // LValueReference.
        const Place p = placeOf(a.left(), sl);
        allocateEntry(p, sl);
        b_.lvalueRefs.push_back(loadPlace(p, sl));
        const Val v = coerce(lowerExpr(a.right()), typeOf(*a.left().type, sl), sl);
        b_.lvalueRefs.pop_back();
        storePlace(p, v, a.isNonBlocking(), sl);
        return v;
    }
    if (isAggregate(*a.left().type)) {
        // A stream into an unpacked array or structure: left-aligned, zeros
        // on the right, then its bits from the left into the single places
        // in order (11.4.14).
        const ast::Expression* r = &a.right();
        if (r->kind == ast::ExpressionKind::Conversion &&
            r->as<ast::ConversionExpression>().conversionKind ==
                ast::ConversionKind::StreamingConcat)
            r = &r->as<ast::ConversionExpression>().operand();
        if (r->kind == ast::ExpressionKind::Streaming) {
            return lowerStreamAssignment(a, r->as<ast::StreamingConcatenationExpression>());
        }
        return lowerAggregateAssignment(a, nullptr);
    }
    const Val v = coerce(lowerExpr(a.right()), typeOf(*a.left().type, sl), sl);
    lowerStore(a.left(), v, a.isNonBlocking(), sl);
    return v;
}

std::optional<Lowerer::ArrayTarget> Lowerer::arrayTarget(const ast::Expression& e) {
    // A whole unpacked array in a slot, or a sub-array of one selected by
    // constant indices.
    if (e.kind == ast::ExpressionKind::ElementSelect) {
        const auto& es = e.as<ast::ElementSelectExpression>();
        if (!es.value().type->getCanonicalType().isUnpackedArray()) return std::nullopt;
        const std::optional<std::int64_t> i = constInt(es.selector());
        // Discover a runtime prefix before lowering its base: the shared
        // storage path must evaluate that base only once.
        if (!i) return std::nullopt;
        std::optional<ArrayTarget> t = arrayTarget(es.value());
        if (!t) return std::nullopt;
        observeRuntimeConstant(es.selector());
        t->indices.push_back(*i);
        return t;
    }
    // An array member of an element of an array of structures is the
    // sub-array of its slot at the element's indices.
    if (!e.type->getCanonicalType().isUnpackedArray() || recordElement(*e.type).has_value())
        return std::nullopt;
    const std::optional<Storage> st = storageOf(e, e.sourceRange.start());
    if (!st || st->dynamic || !isArrayLeaf(*st)) return std::nullopt;
    if (st->object) {
        ArrayTarget t;
        t.indices = st->constIdx;
        t.home = Place::Home::Object;
        t.object = st->object;
        t.field = st->field;
        return t;
    }
    if (!st->frame) return ArrayTarget{st->slot, st->constIdx};
    // An automatic array, or what an array ref argument refers to.
    const bool ref = frameVar(st->var).type.kind == sir::TypeKind::Ref;
    return ArrayTarget{{}, st->constIdx, ref ? Place::Home::Ref : Place::Home::Frame, st->var};
}

const std::vector<sir::ArrayDim>& Lowerer::dimsOf(const ArrayBase& b) {
    if (b.home == Place::Home::Object)
        return design_.classes[b.field.declaring.index()].fields[b.field.index].dims;
    return b.home == Place::Home::Slot ? design().slot(b.slot).dims : frameVar(b.frame).dims;
}

Type Lowerer::elemTypeOf(const ArrayBase& b) {
    switch (b.home) {
        case Place::Home::Slot: return design().slot(b.slot).type;
        case Place::Home::Frame: return frameVar(b.frame).type;
        case Place::Home::Ref: return frameVar(b.frame).target;
        case Place::Home::Object:
            return design_.classes[b.field.declaring.index()].fields[b.field.index].type;
        case Place::Home::Heap: return sir::voidType();
    }
    return sir::voidType();
}

Type Lowerer::homeType(const Place& p) {
    if (p.home == Place::Home::Object)
        return design_.classes[p.container.object.index()].fields[p.leaf].type;
    if (p.home == Place::Home::Heap) return p.heapElement;
    return elemTypeOf(p.home == Place::Home::Slot ? ArrayBase{p.slot} : ArrayBase{p.home, p.frame});
}

void Lowerer::flushStores(const Stores& stores, bool nonblocking, slang::SourceLocation sl,
                          const std::optional<Val>& delay, EventNbaCapture* event) {
    // The writes of an aggregate assignment, after every value of its right
    // side (VALUE_SEMANTICS.md 3.13). A net of a user-defined nettype
    // changes whole after its delay (6.6.7, 10.3.3).
    if (writesNettype(stores)) return driveWhole(stores, sl);
    const auto writes = [&] {
        for (const auto& [place, value] : stores)
            storePlace(place, value, nonblocking, sl, delay, event);
    };
    if (stores.size() < 2) return writes();
    asOneWrite(nonblocking, delay, event, sl, writes);
}

Lowerer::Place Lowerer::elementPlace(const ArrayBase& s, const std::vector<std::int64_t>& indices) {
    Place p;
    p.kind = Place::Kind::Element;
    p.home = s.home;
    p.slot = s.slot;
    p.frame = s.frame;
    if (s.object) {
        p.receiver = s.object;
        p.container = sir::classType(s.field.declaring);
        p.leaf = s.field.index;
        p.frame = sir::FrameVarId{sir::kNone};
    }
    for (const std::int64_t i : indices)
        p.indices.push_back(constant(sir::s2(64), static_cast<std::uint64_t>(i)).op);
    if (s.home == Place::Home::Slot) p.elem = elementNumber(design().slot(s.slot), indices);
    p.type = elemTypeOf(s);
    return p;
}

void Lowerer::assignArray(const ArrayBase& s, std::vector<std::int64_t> indices,
                          const ast::Expression& rhs, Stores& out, slang::SourceLocation sl) {
    const ast::Expression* r = &rhs;
    while (r->kind == ast::ExpressionKind::Conversion && !appliesBounds(*r) &&
           r->as<ast::ConversionExpression>().operand().type->getCanonicalType().isUnpackedArray())
        r = &r->as<ast::ConversionExpression>().operand();
    const std::vector<sir::ArrayDim> dims = dimsOf(s);
    const std::size_t level = indices.size();
    if (level == dims.size()) {
        // One element: its value, for its constant indices (SIR_SPEC.md 5.3).
        const Type type = elemTypeOf(s);
        const Val v = snapshotValue(coerce(lowerExpr(*r), type, sl), sl);
        out.emplace_back(elementPlace(s, indices), v);
        return;
    }
    const sir::ArrayDim d = dims[level];
    const std::int64_t step = d.left <= d.right ? 1 : -1;
    const auto count =
        static_cast<std::size_t>((d.left <= d.right ? d.right - d.left : d.left - d.right) + 1);
    if (isPattern(*r) && !appliesBounds(*r)) {
        // The elements of the pattern, from the left bound (10.9.1).
        const std::vector<const ast::Expression*> elems = patternElements(*r);
        if (elems.size() != count) unsupported(sl, "an assignment pattern of this size");
        for (std::size_t k = 0; k < count; ++k) {
            indices.push_back(d.left + static_cast<std::int64_t>(k) * step);
            assignArray(s, indices, *elems[k], out, sl);
            indices.pop_back();
        }
        return;
    }
    if (const std::optional<ArrayTarget> src = arrayTarget(*r)) {
        // Another array of the same shape: element by element, from the
        // left bounds (7.6).
        const std::vector<sir::ArrayDim>& sdims = dimsOf(baseOf(*src));
        if (sdims.size() - src->indices.size() != dims.size() - level)
            unsupported(sl, "assignment of an unpacked array of another shape");
        copyArray(s, std::move(indices), baseOf(*src), src->indices, out, sl);
        return;
    }
    // Every other source (assignElements).
    Storage dst;
    dst.frame = s.home == Place::Home::Frame || s.home == Place::Home::Ref;
    dst.slot = s.slot;
    dst.var = s.frame;
    dst.object = s.object;
    dst.field = s.field;
    for (const std::int64_t i : indices)
        dst = withIndex(std::move(dst), i);
    assignAggregate(std::move(dst), *rhs.type, rhs, out, sl);
}

void Lowerer::copyArray(const ArrayBase& to, std::vector<std::int64_t> toIndices,
                        const ArrayBase& from, std::vector<std::int64_t> fromIndices, Stores& out,
                        slang::SourceLocation sl) {
    const std::vector<sir::ArrayDim> td = dimsOf(to);
    const std::vector<sir::ArrayDim> fd = dimsOf(from);
    if (toIndices.size() == td.size()) {
        const Val v = snapshotValue(
            coerce(loadPlace(elementPlace(from, fromIndices), sl), elemTypeOf(to), sl), sl);
        out.emplace_back(elementPlace(to, toIndices), v);
        return;
    }
    const sir::ArrayDim t = td[toIndices.size()];
    const sir::ArrayDim f = fd[fromIndices.size()];
    const auto count = [](sir::ArrayDim a) {
        return (a.left <= a.right ? a.right - a.left : a.left - a.right) + 1;
    };
    if (count(t) != count(f)) unsupported(sl, "assignment of an unpacked array of another shape");
    for (std::int64_t k = 0; k < count(t); ++k) {
        toIndices.push_back(t.left + (t.left <= t.right ? k : -k));
        fromIndices.push_back(f.left + (f.left <= f.right ? k : -k));
        copyArray(to, toIndices, from, fromIndices, out, sl);
        toIndices.pop_back();
        fromIndices.pop_back();
    }
}

std::uint32_t Lowerer::elementNumber(const sir::Slot& slot,
                                     const std::vector<std::int64_t>& indices) const {
    // Elements are numbered from the left bound, the rightmost dimension
    // fastest (SIR_SPEC.md 4.2).
    std::uint64_t n = 0;
    for (std::size_t d = 0; d < slot.dims.size(); ++d) {
        const std::int64_t l = slot.dims[d].left;
        const std::int64_t r = slot.dims[d].right;
        const auto size = static_cast<std::uint64_t>((l <= r ? r - l : l - r) + 1);
        const auto off = static_cast<std::uint64_t>(l <= r ? indices[d] - l : l - indices[d]);
        n = n * size + off;
    }
    return static_cast<std::uint32_t>(n);
}

void Lowerer::lowerStore(const ast::Expression& lhs, const Val& v, bool nonblocking,
                         slang::SourceLocation sl) {
    // The value is computed before the indices of the target (SIR_SPEC.md
    // 7.3); the callers lower it first.
    storePlace(placeOf(lhs, sl), v, nonblocking, sl);
}

}  // namespace kirimasim::front
