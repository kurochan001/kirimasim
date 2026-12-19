// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Array methods share typed traversal and value operations (VALUE_SEMANTICS 7.9).
// Source evaluation, traversal and stable ordering are determined here; the
// execution tier only transports ordinary SIR and the cell-value swap API.
#include "lowerer.h"

#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

std::optional<Val> Lowerer::lowerArrayMethod(const ast::CallExpression& call,
                                             slang::SourceLocation sl) {
    if (!call.isSystemCall() || call.arguments().empty()) return std::nullopt;
    const std::string_view name = call.getSubroutineName();
    const bool reduction =
        name == "sum" || name == "product" || name == "and" || name == "or" || name == "xor";
    const bool extrema = name == "min" || name == "max";
    const bool keyed = name == "sort" || name == "rsort";
    const bool ordering = keyed || name == "reverse" || name == "shuffle";
    const bool locator = name == "find" || name == "find_index" || name == "find_first" ||
                         name == "find_first_index" || name == "find_last" ||
                         name == "find_last_index" || name == "unique" || name == "unique_index";
    if (!reduction && !extrema && !ordering && !locator) return std::nullopt;
    const auto* self = call.arguments()[0];
    if (self->kind == ast::ExpressionKind::Assignment &&
        self->as<ast::AssignmentExpression>().isLValueArg())
        self = &self->as<ast::AssignmentExpression>().left();
    const auto& canonical = self->type->getCanonicalType();
    if (!canonical.isUnpackedArray()) return std::nullopt;
    const auto& builtin = std::get<ast::CallExpression::SystemCallInfo>(call.subroutine);
    if (builtin.subroutine.get() !=
        builtin.scope->getCompilation().getSystemMethod(canonical.kind, name))
        return std::nullopt;

    if (locator && canonical.kind == ast::SymbolKind::AssociativeArrayType)
        unsupported(sl, "array locator method of an associative array");
    if (const auto* record = structContainer(canonical)) {
        // A container of structures (VALUE_SEMANTICS.md 7.9): the indices
        // here; the elements only as an assignment to a container of
        // structures takes them (lowerAssignment).
        if (!locator || !name.ends_with("_index") || name.starts_with("unique"))
            unsupported(sl, "container of unpacked structures used as a whole here");
        return coerce(structLocator(call, *record, sl).front(), typeOf(*call.type, sl), sl);
    }
    const auto [with, item] = builtin.getIteratorInfo();
    const auto& elementType = *canonical.getArrayElementType();
    const bool fixedAggregate = ordering && isAggregate(elementType) &&
                                canonical.kind == ast::SymbolKind::FixedSizeUnpackedArrayType;
    if (fixedAggregate && !with && keyed)
        unsupported(sl, "ordering aggregate array elements without a scalar key");
    const auto element = fixedAggregate ? sir::voidType() : typeOf(elementType, sl);
    const auto result = ordering ? sir::voidType() : typeOf(*call.type, sl);
    const auto keyType = with ? typeOf(*with->type, sl) : element;
    const bool realResult =
        result.kind == sir::TypeKind::Real || result.kind == sir::TypeKind::ShortReal;
    const bool realKey =
        keyType.kind == sir::TypeKind::Real || keyType.kind == sir::TypeKind::ShortReal;
    if (reduction && !sir::isIntegral(result) &&
        !(realResult && (name == "sum" || name == "product")))
        unsupported(sl, "array reduction result of this type");
    if (!reduction && (keyed || !ordering) && !sir::isIntegral(keyType) && !realKey &&
        keyType.kind != sir::TypeKind::String && !(locator && sir::isClass(keyType)))
        unsupported(sl, "array method comparison key of this type");

    const auto indexType = sir::u2(64);
    const auto zero = constant(indexType, 0), one = constant(indexType, 1);
    const bool dynamic = isDynamicContainer(canonical);
    bool heapSource = dynamic;
    Val source{}, count{}, receiver{};
    std::optional<Storage> fixed;
    std::optional<slang::ConstantRange> range;
    if (dynamic) {
        const auto type = typeOf(canonical, sl);
        if (ordering) {
            receiver = containerReference(*self, false, sl);
            source = emit(sir::Op::LoadRef, type, {receiver.op}, sl);
        } else {
            source = lowerExpr(*self);
            // A container's value shows later writes of its elements, so a
            // with clause that may write needs a copy of it.
            if (extrema || (locator && with != nullptr && expressionHasSideEffects(*with)))
                source = snapshotValue(source, sl);
        }
        count = emit(sir::Op::ContainerSize, indexType, {source.op}, sl);
    } else {
        if (canonical.kind != ast::SymbolKind::FixedSizeUnpackedArrayType)
            unsupported(sl, "array method on this source representation");
        range = canonical.as<ast::FixedSizeUnpackedArrayType>().range;
        fixed = storageOf(*self, sl);
        if (!fixed) unsupported(sl, "array method on this source representation");
        count = constant(indexType, range->width());
    }
    const auto fixedElement = [&](const Val& index) {
        auto storage = *fixed;
        const auto base = constant(sir::s2(64), static_cast<std::uint64_t>(range->left));
        const auto offset = coerce(index, sir::s2(64), sl);
        const auto actual = emit(range->left <= range->right ? sir::Op::Add : sir::Op::Sub,
                                 sir::s2(64), {base.op, offset.op}, sl);
        storage.elem.push_back(actual.op);
        storage.dynamic = true;
        return storage;
    };
    const auto read = [&](const Val& index) {
        return heapSource ? emit(sir::Op::ContainerRead, element, {source.op, index.op}, sl)
                          : loadPlace(storagePlace(fixedElement(index)), sl);
    };
    const auto forRange = [&](const Val& first, const Val& limit, const auto& action) {
        const auto counter = newFrameVar(indexType);
        emitVoid(sir::Op::Fstore, {sir::Operand::frame(counter), first.op}, sl);
        const auto head = newBlock(), body = newBlock(), done = newBlock();
        jump(head, sl);
        setBlock(head);
        const auto current = emit(sir::Op::Fload, indexType, {sir::Operand::frame(counter)}, sl);
        const auto more = emit(sir::Op::Lt, sir::u2(1), {current.op, limit.op}, sl);
        terminate(sir::Op::BrIf, {more.op, sir::Operand::block(body), sir::Operand::block(done)},
                  sl);
        setBlock(body);
        action(current);
        const auto next = emit(sir::Op::Add, indexType, {current.op, one.op}, sl);
        emitVoid(sir::Op::Fstore, {sir::Operand::frame(counter), next.op}, sl);
        jump(head, sl);
        setBlock(done);
    };
    const auto buffer = [&](sir::Type valueType) {
        const auto type = queueOf(valueType, sl);
        const auto frame = newFrameVar(type);
        emitVoid(sir::Op::Fstore, {sir::Operand::frame(frame), constant(type, 0).op}, sl);
        return emit(sir::Op::RefMake, sir::refType(type.detail), {sir::Operand::frame(frame)}, sl);
    };
    const auto bufferType = [&](const Val& ref) { return sir::queueType(ref.type.detail); };
    const auto bufferValue = [&](const Val& ref) {
        return emit(sir::Op::LoadRef, bufferType(ref), {ref.op}, sl);
    };
    const auto push = [&](const Val& ref, const Val& value) {
        emitVoid(sir::Op::QueuePushBack, {sir::Operand::typeRow(ref.type.detail), ref.op, value.op},
                 sl);
    };
    const auto keyOf = [&](ArrayItem value) {
        if (!with) return std::get<Val>(value);
        const auto [binding, inserted] = iterators_.try_emplace(item, std::move(value));
        struct Restore {
            decltype(iterators_)& values;
            decltype(iterators_)::iterator binding;
            std::optional<ArrayItem> old;
            ~Restore() {
                if (old)
                    binding->second = std::move(*old);
                else
                    values.erase(binding);
            }
        } restore{iterators_, binding,
                  inserted ? std::nullopt : std::optional<ArrayItem>{std::move(binding->second)}};
        if (!inserted) binding->second = std::move(value);
        return lowerExpr(*with);
    };

    if (reduction) {
        const auto accumulator = newFrameVar(result);
        auto identity = realResult ? realConstant(result, name == "product" ? 1 : 0)
                                   : constant(result, name == "product" ? 1 : 0);
        if (name == "and") identity = emit(sir::Op::Not, result, {identity.op}, sl);
        emitVoid(sir::Op::Fstore, {sir::Operand::frame(accumulator), identity.op}, sl);
        const auto op = name == "sum"       ? sir::Op::Add
                        : name == "product" ? sir::Op::Mul
                        : name == "and"     ? sir::Op::And
                        : name == "or"      ? sir::Op::Or
                                            : sir::Op::Xor;
        forRange(zero, count, [&](const Val& index) {
            const auto value = coerce(keyOf(read(index)), result, sl);
            const auto first = newBlock(), next = newBlock(), join = newBlock();
            const auto isFirst = emit(sir::Op::Eq, sir::u2(1), {index.op, zero.op}, sl);
            terminate(sir::Op::BrIf,
                      {isFirst.op, sir::Operand::block(first), sir::Operand::block(next)}, sl);
            setBlock(first);
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(accumulator), value.op}, sl);
            jump(join, sl);
            setBlock(next);
            const auto old = emit(sir::Op::Fload, result, {sir::Operand::frame(accumulator)}, sl);
            const auto combined = emit(op, result, {old.op, value.op}, sl);
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(accumulator), combined.op}, sl);
            jump(join, sl);
            setBlock(join);
        });
        return emit(sir::Op::Fload, result, {sir::Operand::frame(accumulator)}, sl);
    }

    if (extrema) {
        if (!dynamic) {
            const auto captured = buffer(element);
            forRange(zero, count, [&](const Val& index) { push(captured, read(index)); });
            source = bufferValue(captured);
            heapSource = true;
        }
        const auto chosen = newFrameVar(element), best = newFrameVar(keyType);
        forRange(zero, count, [&](const Val& index) {
            const auto value = read(index), key = keyOf(value);
            const auto first = emit(sir::Op::Eq, sir::u2(1), {index.op, zero.op}, sl);
            const auto take = newBlock(), compare = newBlock(), next = newBlock();
            terminate(sir::Op::BrIf,
                      {first.op, sir::Operand::block(take), sir::Operand::block(compare)}, sl);
            setBlock(compare);
            const auto previous = emit(sir::Op::Fload, keyType, {sir::Operand::frame(best)}, sl);
            const auto better =
                compareValues(name == "min" ? sir::Op::Lt : sir::Op::Gt, key, previous, sl);
            terminate(sir::Op::BrIf,
                      {better.op, sir::Operand::block(take), sir::Operand::block(next)}, sl);
            setBlock(take);
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(chosen), value.op}, sl);
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(best), key.op}, sl);
            jump(next, sl);
            setBlock(next);
        });
        const auto output = buffer(element);
        const auto present = emit(sir::Op::Ne, sir::u2(1), {count.op, zero.op}, sl);
        const auto take = newBlock(), done = newBlock();
        terminate(sir::Op::BrIf, {present.op, sir::Operand::block(take), sir::Operand::block(done)},
                  sl);
        setBlock(take);
        push(output, emit(sir::Op::Fload, element, {sir::Operand::frame(chosen)}, sl));
        jump(done, sl);
        setBlock(done);
        return coerce(bufferValue(output), result, sl);
    }

    if (locator) {
        // The array locator methods (7.12.1; VALUE_SEMANTICS.md 7.9): the
        // receiver is captured once, as for min and max; each element's
        // `with` value is evaluated once, from the left bound or index 0
        // upward (from the last element down for find_last), and the search
        // of find_first and find_last stops at the first element it takes.
        // An element is found when its value is true in the sense of 12.4;
        // unique keeps the first element of each distinct value, in that
        // order (identical bits, so one X value is one value).
        if (!dynamic) {
            const auto captured = buffer(element);
            forRange(zero, count, [&](const Val& index) { push(captured, read(index)); });
            source = bufferValue(captured);
            heapSource = true;
        }
        const bool indices = name.ends_with("_index");
        const bool distinct = name.starts_with("unique");
        const bool stop = name.starts_with("find_first") || name.starts_with("find_last");
        const bool backward = name.starts_with("find_last");
        const auto output = buffer(indices ? sir::s2(32) : element);
        const auto seen = distinct ? std::optional<Val>(buffer(keyType)) : std::nullopt;
        const auto found = newFrameVar(sir::u2(1));
        emitVoid(sir::Op::Fstore, {sir::Operand::frame(found), constant(sir::u2(1), 0).op}, sl);
        const auto equal = [&](const Val& a, const Val& b) {
            return realKey ? emit(sir::Op::Eq, sir::u2(1), {a.op, b.op}, sl)
                           : compareValues(sir::Op::Ceq, a, b, sl);
        };
        const auto visit = [&](const Val& index) {
            const auto value = read(index);
            const auto key = keyOf(value);
            Val take;
            if (distinct) {
                // Whether an earlier element had this value.
                const auto earlier = newFrameVar(sir::u2(1));
                emitVoid(sir::Op::Fstore,
                         {sir::Operand::frame(earlier), constant(sir::u2(1), 0).op}, sl);
                const auto keys = bufferValue(*seen);
                const auto n = emit(sir::Op::ContainerSize, indexType, {keys.op}, sl);
                forRange(zero, n, [&](const Val& k) {
                    const auto other = emit(sir::Op::ContainerRead, keyType, {keys.op, k.op}, sl);
                    const auto same = equal(key, other);
                    const auto old =
                        emit(sir::Op::Fload, sir::u2(1), {sir::Operand::frame(earlier)}, sl);
                    emitVoid(sir::Op::Fstore,
                             {sir::Operand::frame(earlier),
                              emit(sir::Op::Or, sir::u2(1), {old.op, same.op}, sl).op},
                             sl);
                });
                const auto was =
                    emit(sir::Op::Fload, sir::u2(1), {sir::Operand::frame(earlier)}, sl);
                take = emit(sir::Op::Eq, sir::u2(1), {was.op, constant(sir::u2(1), 0).op}, sl);
            } else {
                const auto truth =
                    emit(sir::Op::Truth, sir::isFourState(key.type) ? sir::u4(1) : sir::u2(1),
                         {key.op}, sl);
                take = emit(sir::Op::Ceq, sir::u2(1), {truth.op, constant(truth.type, 1).op}, sl);
            }
            const auto yes = newBlock(), next = newBlock();
            terminate(sir::Op::BrIf, {take.op, sir::Operand::block(yes), sir::Operand::block(next)},
                      sl);
            setBlock(yes);
            // A fixed array's index counts from its left bound (7.4.1).
            const auto indexValue = [&] {
                auto at = coerce(index, sir::s2(32), sl);
                if (dynamic || (range->left == 0 && range->right >= 0)) return at;
                const auto left = constant(sir::s2(32), static_cast<std::uint64_t>(range->left));
                return emit(range->left <= range->right ? sir::Op::Add : sir::Op::Sub, sir::s2(32),
                            {left.op, at.op}, sl);
            };
            push(output, indices ? indexValue() : value);
            if (distinct) push(*seen, key);
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(found), constant(sir::u2(1), 1).op}, sl);
            jump(next, sl);
            setBlock(next);
        };
        // The positions in order, while nothing stops the search.
        const auto counter = newFrameVar(indexType);
        emitVoid(sir::Op::Fstore, {sir::Operand::frame(counter), zero.op}, sl);
        const auto head = newBlock(), body = newBlock(), done = newBlock();
        jump(head, sl);
        setBlock(head);
        const auto step = emit(sir::Op::Fload, indexType, {sir::Operand::frame(counter)}, sl);
        Val more = emit(sir::Op::Lt, sir::u2(1), {step.op, count.op}, sl);
        if (stop) {
            const auto got = emit(sir::Op::Fload, sir::u2(1), {sir::Operand::frame(found)}, sl);
            const auto none =
                emit(sir::Op::Eq, sir::u2(1), {got.op, constant(sir::u2(1), 0).op}, sl);
            more = emit(sir::Op::And, sir::u2(1), {more.op, none.op}, sl);
        }
        terminate(sir::Op::BrIf, {more.op, sir::Operand::block(body), sir::Operand::block(done)},
                  sl);
        setBlock(body);
        const auto position =
            backward ? emit(sir::Op::Sub, indexType,
                            {emit(sir::Op::Sub, indexType, {count.op, one.op}, sl).op, step.op}, sl)
                     : step;
        visit(position);
        emitVoid(
            sir::Op::Fstore,
            {sir::Operand::frame(counter), emit(sir::Op::Add, indexType, {step.op, one.op}, sl).op},
            sl);
        jump(head, sl);
        setBlock(done);
        return coerce(bufferValue(output), result, sl);
    }

    const auto swap = [&](const Val& first, const Val& second) {
        if (dynamic) {
            emitVoid(sir::Op::ContainerSwapValues,
                     {sir::Operand::typeRow(source.type.detail), receiver.op, first.op, second.op},
                     sl);
        } else {
            std::vector<Place> a, b;
            storagePlaces(fixedElement(first), elementType, a, sl);
            storagePlaces(fixedElement(second), elementType, b, sl);
            std::vector<Val> av, bv;
            for (std::size_t i = 0; i < a.size(); ++i) {
                av.push_back(loadPlace(a[i], sl));
                bv.push_back(loadPlace(b[i], sl));
            }
            // Capture both complete elements before moving their leaves. A move
            // preserves owned handles and the identity of the receiving cells.
            const auto move = [&](const Place& place, const Val& value) {
                std::vector<sir::Operand> args{place.home == Place::Home::Slot
                                                   ? sir::Operand::slot(place.slot)
                                                   : sir::Operand::frame(place.frame)};
                args.insert(args.end(), place.indices.begin(), place.indices.end());
                args.push_back(value.op);
                emitVoid(place.home == Place::Home::Ref ? sir::Op::StoreRefElem
                                                        : sir::Op::StoreElem,
                         std::move(args), sl);
                if (place.home == Place::Home::Slot) noteWrite(rangeOf(place));
            };
            for (std::size_t i = 0; i < a.size(); ++i) {
                move(a[i], bv[i]);
                move(b[i], av[i]);
            }
        }
    };
    if (name == "reverse") {
        const auto half = emit(sir::Op::Div, indexType, {count.op, constant(indexType, 2).op}, sl);
        forRange(zero, half, [&](const Val& index) {
            const auto last = emit(sir::Op::Sub, indexType, {count.op, one.op}, sl);
            swap(index, emit(sir::Op::Sub, indexType, {last.op, index.op}, sl));
        });
    } else if (name == "shuffle") {
        // From the last element down to the second, each changes places with
        // one drawn from those up to itself (7.12.2; SYSTEM_TASKS.md 13.3).
        const auto word = sir::u2(32);
        forRange(one, count, [&](const Val& step) {
            const auto index = emit(sir::Op::Sub, indexType, {count.op, step.op}, sl);
            const auto drawn = emit(sir::Op::Syscall, word,
                                    {sir::Operand::str("$urandom_range"),
                                     coerce(index, word, sl).op, constant(word, 0).op},
                                    sl);
            swap(index, coerce(drawn, indexType, sl));
        });
    } else {
        // Each key once, in order, before any value moves; a key's item is
        // the element at its position as the earlier keys left it
        // (VALUE_SEMANTICS.md 7.9).
        const auto live = [&](const Val& index) {
            if (!dynamic) return read(index);
            const auto now = emit(sir::Op::LoadRef, source.type, {receiver.op}, sl);
            return emit(sir::Op::ContainerRead, element, {now.op, index.op}, sl);
        };
        const auto keys = buffer(keyType);
        forRange(zero, count, [&](const Val& index) {
            const auto key = fixedAggregate ? keyOf(fixedElement(index)) : keyOf(live(index));
            push(keys, key);
        });
        const auto keyValues = bufferValue(keys);
        // Keys that changed the number of elements move no value.
        const auto moves = newBlock(), unmoved = newBlock();
        if (dynamic) {
            const auto now = emit(sir::Op::LoadRef, source.type, {receiver.op}, sl);
            const auto size = emit(sir::Op::ContainerSize, indexType, {now.op}, sl);
            const auto same = emit(sir::Op::Eq, sir::u2(1), {size.op, count.op}, sl);
            terminate(sir::Op::BrIf,
                      {same.op, sir::Operand::block(moves), sir::Operand::block(unmoved)}, sl);
        } else {
            jump(moves, sl);
        }
        setBlock(moves);
        forRange(one, count, [&](const Val& index) {
            const auto position = newFrameVar(indexType);
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(position), index.op}, sl);
            const auto head = newBlock(), compare = newBlock(), move = newBlock(),
                       done = newBlock();
            jump(head, sl);
            setBlock(head);
            const auto at = emit(sir::Op::Fload, indexType, {sir::Operand::frame(position)}, sl);
            const auto more = emit(sir::Op::Ne, sir::u2(1), {at.op, zero.op}, sl);
            terminate(sir::Op::BrIf,
                      {more.op, sir::Operand::block(compare), sir::Operand::block(done)}, sl);
            setBlock(compare);
            const auto before = emit(sir::Op::Sub, indexType, {at.op, one.op}, sl);
            const auto current = emit(sir::Op::ContainerRead, keyType, {keyValues.op, at.op}, sl);
            const auto previous =
                emit(sir::Op::ContainerRead, keyType, {keyValues.op, before.op}, sl);
            const auto precedes =
                compareValues(name == "sort" ? sir::Op::Lt : sir::Op::Gt, current, previous, sl);
            terminate(sir::Op::BrIf,
                      {precedes.op, sir::Operand::block(move), sir::Operand::block(done)}, sl);
            setBlock(move);
            swap(before, at);
            emitVoid(sir::Op::ContainerSwapValues,
                     {sir::Operand::typeRow(keys.type.detail), keys.op, before.op, at.op}, sl);
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(position), before.op}, sl);
            jump(head, sl);
            setBlock(done);
        });
        jump(unmoved, sl);
        setBlock(unmoved);
    }
    return Val{sir::Operand::temp(sir::TempId{0}), sir::voidType()};
}

bool Lowerer::structLocatorCall(const ast::Expression& e) {
    if (e.kind != ast::ExpressionKind::Call) return false;
    const auto& call = e.as<ast::CallExpression>();
    if (!call.isSystemCall() || call.arguments().empty()) return false;
    const auto name = call.getSubroutineName();
    if (name != "find" && name != "find_first" && name != "find_last") return false;
    const auto* self = call.arguments()[0];
    if (self->kind == ast::ExpressionKind::Assignment &&
        self->as<ast::AssignmentExpression>().isLValueArg())
        self = &self->as<ast::AssignmentExpression>().left();
    return structContainer(*self->type) != nullptr;
}

std::vector<Val> Lowerer::structLocator(const ast::CallExpression& call,
                                        const ast::UnpackedStructType& record,
                                        slang::SourceLocation sl) {
    using sir::Op;
    using sir::Operand;
    // The rules of the locator methods (VALUE_SEMANTICS.md 7.9) with `item`
    // bound to the element: the member containers, captured once, at the
    // element's index (SIR_SPEC.md 4.2).
    const auto name = call.getSubroutineName();
    const bool indices = name.ends_with("_index");
    const bool stop = name.starts_with("find_first") || name.starts_with("find_last");
    const bool backward = name.starts_with("find_last");
    const auto* self = call.arguments()[0];
    if (self->kind == ast::ExpressionKind::Assignment &&
        self->as<ast::AssignmentExpression>().isLValueArg())
        self = &self->as<ast::AssignmentExpression>().left();
    if (self->type->getCanonicalType().kind == ast::SymbolKind::AssociativeArrayType)
        unsupported(sl, "array locator method of an associative array");
    const auto& builtin = std::get<ast::CallExpression::SystemCallInfo>(call.subroutine);
    const auto [with, item] = builtin.getIteratorInfo();
    if (with == nullptr) unsupported(sl, "array locator method without a with clause");
    const std::optional<Storage> receiver = storageOf(*self, sl);
    if (!receiver) unsupported(sl, "container of unpacked structures used as a whole here");
    const std::uint32_t members = leafCount(record);
    // The receiver once: each member container's value, in frame variables
    // next to each other, which `item` reads.
    std::vector<Val> captured;
    captured.reserve(members);
    for (std::uint32_t k = 0; k < members; ++k)
        captured.push_back(snapshotValue(loadStorage(leafAt(*receiver, k), sl), sl));
    const auto first = newFrameVar(captured[0].type);
    for (std::uint32_t k = 1; k < members; ++k)
        if (newFrameVar(captured[k].type).index() != first.index() + k)
            throw std::logic_error("member frame variables are not consecutive");
    for (std::uint32_t k = 0; k < members; ++k)
        emitVoid(Op::Fstore, {Operand::frame(sir::FrameVarId{first.index() + k}), captured[k].op},
                 sl);
    Storage element;
    element.frame = true;
    element.var = first;
    element.familyFirst = first.index();
    element.family = members;
    element.selectsAt = sl;
    const auto index = sir::u2(64);
    const auto count = emit(Op::ContainerSize, index, {captured[0].op}, sl);
    // The outputs: one queue of indices, or one queue per member.
    std::vector<Val> outputs;
    // A member's queue has its member container's element default, so that
    // it copies into a container of the same structure (SIR_SPEC.md 4.3).
    const auto output = [&](sir::Type value, sir::ConstId preset) {
        const auto type = queueOf(value, sl, preset);
        const auto frame = newFrameVar(type);
        emitVoid(Op::Fstore, {Operand::frame(frame), constant(type, 0).op}, sl);
        outputs.push_back(
            emit(Op::RefMake, sir::refType(type.detail), {Operand::frame(frame)}, sl));
    };
    if (indices)
        output(sir::s2(32), sir::kNone);
    else
        for (const auto& value : captured)
            output(design_.typeEntry(value.type.detail).value,
                   design_.typeEntry(value.type.detail).elementDefault);
    const auto found = newFrameVar(sir::u2(1));
    emitVoid(Op::Fstore, {Operand::frame(found), constant(sir::u2(1), 0).op}, sl);
    const auto counter = newFrameVar(index);
    emitVoid(Op::Fstore, {Operand::frame(counter), constant(index, 0).op}, sl);
    const auto head = newBlock(), body = newBlock(), done = newBlock();
    jump(head, sl);
    setBlock(head);
    const auto step = emit(Op::Fload, index, {Operand::frame(counter)}, sl);
    Val more = emit(Op::Lt, sir::u2(1), {step.op, count.op}, sl);
    if (stop) {
        const auto open = emit(Op::Eq, sir::u2(1),
                               {emit(Op::Fload, sir::u2(1), {Operand::frame(found)}, sl).op,
                                constant(sir::u2(1), 0).op},
                               sl);
        more = emit(Op::And, sir::u2(1), {more.op, open.op}, sl);
    }
    terminate(Op::BrIf, {more.op, Operand::block(body), Operand::block(done)}, sl);
    setBlock(body);
    const auto at =
        backward
            ? emit(Op::Sub, index,
                   {emit(Op::Sub, index, {count.op, constant(index, 1).op}, sl).op, step.op}, sl)
            : step;
    Storage current = element;
    current.selects.push_back({at.op});
    Val key;
    {
        const auto [binding, inserted] = iterators_.try_emplace(item, current);
        std::optional<ArrayItem> old;
        if (!inserted) old = std::exchange(binding->second, ArrayItem{current});
        key = lowerExpr(*with);
        if (old)
            binding->second = std::move(*old);
        else
            iterators_.erase(binding);
    }
    const auto truth =
        emit(Op::Truth, sir::isFourState(key.type) ? sir::u4(1) : sir::u2(1), {key.op}, sl);
    const auto take = emit(Op::Ceq, sir::u2(1), {truth.op, constant(truth.type, 1).op}, sl);
    const auto yes = newBlock(), next = newBlock();
    terminate(Op::BrIf, {take.op, Operand::block(yes), Operand::block(next)}, sl);
    setBlock(yes);
    const auto push = [&](const Val& queue, const Val& value) {
        emitVoid(Op::QueuePushBack, {Operand::typeRow(queue.type.detail), queue.op, value.op}, sl);
    };
    if (indices) {
        push(outputs[0], coerce(at, sir::s2(32), sl));
    } else {
        for (std::uint32_t k = 0; k < members; ++k) {
            const auto row = design_.typeEntry(captured[k].type.detail).value;
            push(outputs[k], emit(Op::ContainerRead, row, {captured[k].op, at.op}, sl));
        }
    }
    emitVoid(Op::Fstore, {Operand::frame(found), constant(sir::u2(1), 1).op}, sl);
    jump(next, sl);
    setBlock(next);
    emitVoid(
        Op::Fstore,
        {Operand::frame(counter), emit(Op::Add, index, {step.op, constant(index, 1).op}, sl).op},
        sl);
    jump(head, sl);
    setBlock(done);
    std::vector<Val> results;
    results.reserve(outputs.size());
    for (const auto& queue : outputs)
        results.push_back(emit(Op::LoadRef, sir::queueType(queue.type.detail), {queue.op}, sl));
    return results;
}

}  // namespace kirimasim::front
