// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The array methods of 7.12 (VALUE_SEMANTICS.md 7.9). One description, an
// ArrayWalk, says what the elements of an array are, in which order a method
// visits them and what index each has, for every kind of array; each method
// is one loop over it. Evaluation and order are decided here; the execution
// tiers only transport ordinary SIR and the swap of cell values.
#include <algorithm>
#include <stdexcept>

#include "lowerer.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;
using sir::Type;

namespace {

enum class MethodKind : std::uint8_t { Reduction, Extreme, Locator, Map, Ordering };

/// A call of an array method.
struct MethodCall {
    MethodKind kind{};
    std::string_view name;
    const ast::CallExpression* call = nullptr;
    const ast::Expression* self = nullptr;  ///< The array.
    const ast::Type* type = nullptr;        ///< Its canonical type.
    const ast::Expression* with = nullptr;
    const ast::Symbol* item = nullptr;  ///< The iterator of the with clause.
};

std::optional<MethodKind> methodKind(std::string_view name) {
    const auto among = [&](std::initializer_list<std::string_view> names) {
        return std::ranges::find(names, name) != names.end();
    };
    if (among({"sum", "product", "and", "or", "xor"})) return MethodKind::Reduction;
    if (among({"min", "max"})) return MethodKind::Extreme;
    if (among({"find", "find_index", "find_first", "find_first_index", "find_last",
               "find_last_index", "unique", "unique_index"}))
        return MethodKind::Locator;
    if (name == "map") return MethodKind::Map;
    if (among({"sort", "rsort", "reverse", "shuffle"})) return MethodKind::Ordering;
    return std::nullopt;
}

std::optional<MethodCall> methodCall(const ast::Expression& e) {
    if (e.kind != ast::ExpressionKind::Call) return std::nullopt;
    const auto& call = e.as<ast::CallExpression>();
    if (!call.isSystemCall() || call.arguments().empty()) return std::nullopt;
    MethodCall method;
    method.call = &call;
    method.name = call.getSubroutineName();
    const auto kind = methodKind(method.name);
    if (!kind) return std::nullopt;
    method.kind = *kind;
    method.self = call.arguments()[0];
    if (method.self->kind == ast::ExpressionKind::Assignment &&
        method.self->as<ast::AssignmentExpression>().isLValueArg())
        method.self = &method.self->as<ast::AssignmentExpression>().left();
    method.type = &method.self->type->getCanonicalType();
    if (!method.type->isUnpackedArray()) return std::nullopt;
    const auto& builtin = std::get<ast::CallExpression::SystemCallInfo>(call.subroutine);
    if (builtin.subroutine.get() !=
        builtin.scope->getCompilation().getSystemMethod(method.type->kind, method.name))
        return std::nullopt;
    const auto [with, item] = builtin.getIteratorInfo();
    method.with = with;
    method.item = item;
    return method;
}

bool isReal(const Type& type) {
    return type.kind == sir::TypeKind::Real || type.kind == sir::TypeKind::ShortReal;
}

}  // namespace

// --- The walk ----------------------------------------------------------------

Val Lowerer::ArrayWalk::declared(Lowerer& lower, const Val& position, Type as,
                                 slang::SourceLocation sl) const {
    const auto range = type->as<ast::FixedSizeUnpackedArrayType>().range;
    auto at = lower.coerce(position, as, sl);
    if (range.left == 0 && range.right >= 0) return at;
    const auto left = lower.constant(as, static_cast<std::uint64_t>(std::int64_t{range.left}));
    return lower.emit(range.left <= range.right ? Op::Add : Op::Sub, as, {left.op, at.op}, sl);
}

Lowerer::Storage Lowerer::ArrayWalk::place(Lowerer& lower, Storage array, const Val& position,
                                           slang::SourceLocation sl) const {
    addIndex(array, declared(lower, position, sir::s2(64), sl));
    return array;
}

std::vector<Operand> Lowerer::entryAt(const Val& container, const Val& position,
                                      slang::SourceLocation sl) {
    if (container.type.kind != sir::TypeKind::Assoc) return {position.op};
    // The parts of the key there, as foreach reads them (SIR_SPEC.md 5.8).
    const auto parts = design_.typeEntry(container.type.detail).keyParts;
    std::vector<Operand> key;
    key.reserve(parts.size());
    for (std::uint32_t k = 0; k < parts.size(); ++k)
        key.push_back(
            emit(Op::ContainerRead, parts[k],
                 {container.op, Operand::str("key"), position.op, constant(sir::u2(32), k).op}, sl)
                .op);
    return key;
}

std::vector<Operand> Lowerer::ArrayWalk::select(Lowerer& lower, const Val& position,
                                                slang::SourceLocation sl) const {
    return lower.entryAt(container, position, sl);
}

Lowerer::ArrayItem Lowerer::ArrayWalk::item(Lowerer& lower, const Val& position,
                                            slang::SourceLocation sl) const {
    if (members) {
        auto element = *members;
        element.selects.push_back(select(lower, position, sl));
        return element;
    }
    if (fixed) {
        auto element = place(lower, *fixed, position, sl);
        if (isAggregate(*type->getArrayElementType())) return element;
        return lower.loadPlace(lower.storagePlace(std::move(element)), sl);
    }
    const auto& held = *type->getArrayElementType();
    std::optional<sir::FixedRow> row;
    const auto element = lower.elementType(held, row, sl);
    auto operands = select(lower, position, sl);
    operands.insert(operands.begin(), container.op);
    auto value = lower.emit(Op::ContainerRead, element, std::move(operands), sl);
    if (!row) return value;
    // A fixed-size array in one cell (SIR_SPEC.md 5.8): the clause selects
    // from an array of its own.
    return lower.unpackedRow(value, held, sl);
}

Val Lowerer::ArrayWalk::index(Lowerer& lower, const Val& position, slang::SourceLocation sl) const {
    if (fixed) return declared(lower, position, sir::s2(32), sl);
    if (!type->isAssociativeArray()) return lower.coerce(position, sir::s2(32), sl);
    const auto& parts = lower.design_.typeEntry(container.type.detail).keyParts;
    if (parts.size() != 1) lower.unsupported(sl, "array method index of an unpacked structure key");
    const auto part = parts[0];
    return {select(lower, position, sl)[0], part};
}

// --- The methods ---------------------------------------------------------------

/// One call of an array method.
class Lowerer::ArrayMethod {
public:
    ArrayMethod(Lowerer& lower, const MethodCall& method, slang::SourceLocation sl)
        : lower_(lower), method_(method), element_(*method.type->getArrayElementType()), sl_(sl),
          position_(isFixedArray(*method.type) ? sir::s2(64) : size_),
          zero_(lower.constant(position_, 0)), one_(lower.constant(position_, 1)) {}

    /// The result as one value: a reduction, a container of single values,
    /// or nothing for the ordering methods.
    Val value() {
        if (method_.kind == MethodKind::Ordering) {
            order();
            return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
        }
        if (method_.kind == MethodKind::Reduction) return reduce();
        if (isFixedArray(*method_.call->type))
            lower_.unsupported(sl_, "an unpacked array as a value");
        if (recordContainer(*method_.call->type).has_value())
            lower_.unsupported(sl_, "container of unpacked structures used as a whole here");
        return containers().front();
    }

    /// The result of a method that gives a container: its value, or one value
    /// for each member container of a container of structures.
    std::vector<Val> containers() {
        switch (method_.kind) {
            case MethodKind::Extreme: return extreme();
            case MethodKind::Locator: return locate();
            default: return map();
        }
    }

    /// `map` of a fixed array: the storage that holds the result.
    Storage mapFixed() {
        capture();
        const auto result = lower_.tempStorage(*method_.call->type, sl_);
        each([&](const Val& position) {
            const auto item = walk_.item(lower_, position, sl_);
            bound(walk_, item, position, [&] {
                Stores stores;
                lower_.assignAggregate(walk_.place(lower_, result, position, sl_),
                                       *method_.with->type, *method_.with, stores, sl_);
                lower_.flushStores(stores, false, sl_);
            });
        });
        return result;
    }

    /// The call as a statement: its effects only (13.4.1).
    void discard() {
        if (method_.kind == MethodKind::Map && isFixedArray(*method_.type))
            (void)mapFixed();
        else if (method_.kind == MethodKind::Reduction || method_.kind == MethodKind::Ordering)
            (void)value();
        else
            (void)containers();
    }

private:
    /// The containers that a method fills: one, or one for each member.
    struct Output {
        std::vector<Type> rows;  ///< The types of the results.
        std::vector<Val> refs;   ///< References to what is filled.
    };

    Lowerer& lower_;
    const MethodCall& method_;
    const ast::Type& element_;
    const slang::SourceLocation sl_;
    const Type size_ = sir::u2(64);  ///< Of the number of elements of a container.
    /// Positions count in the type that selects the elements.
    const Type position_;
    const Type bit_ = sir::u2(1);
    const Val zero_, one_;
    ArrayWalk walk_;
    std::optional<Val> receiver_;  ///< Ordering: the container that changes.
    std::optional<Place> row_;     ///< Ordering: the cell of the array that changes.

    Val emit(Op op, Type type, std::vector<Operand> operands) {
        return lower_.emit(op, type, std::move(operands), sl_);
    }
    void branch(const Val& condition, sir::BlockId yes, sir::BlockId no) {
        lower_.terminate(Op::BrIf, {condition.op, Operand::block(yes), Operand::block(no)}, sl_);
    }
    sir::FrameVarId variable(const Val& initial) {
        const auto at = lower_.newFrameVar(initial.type);
        store(at, initial);
        return at;
    }
    void store(sir::FrameVarId at, const Val& value) {
        lower_.emitVoid(Op::Fstore, {Operand::frame(at), value.op}, sl_);
    }
    Val load(sir::FrameVarId at) {
        return emit(Op::Fload, lower_.frameVar(at).type, {Operand::frame(at)});
    }

    /// Evaluates the array, once. A method that returns a value uses the
    /// array as it was then (VALUE_SEMANTICS.md 7.9): a container's value
    /// and a variable's storage show later writes, so a with clause that may
    /// write something needs a copy.
    void capture() {
        const bool ordering = method_.kind == MethodKind::Ordering;
        const bool keep =
            !ordering && method_.with != nullptr && lower_.effects_.mayWrite(*method_.with);
        walk_.type = method_.type;
        if (const auto record = recordContainer(*method_.type)) {
            const auto from = lower_.storageOf(*method_.self, sl_);
            if (ordering || !from)
                lower_.unsupported(sl_, "container of unpacked structures used as a whole here");
            captureMembers(*from, leafCount(record->type()), keep);
        } else if (isFixedArray(*method_.type)) {
            if (lower_.isRow(*method_.self))
                captureRow(ordering);
            else
                walk_.fixed = lower_.storageOf(*method_.self, sl_);
            if (!walk_.fixed) lower_.unsupported(sl_, "array method on this source representation");
            walk_.count = lower_.constant(
                position_, method_.type->as<ast::FixedSizeUnpackedArrayType>().range.width());
            if (keep) copyFixed();
            return;
        } else if (ordering) {
            receiver_ = lower_.containerReference(*method_.self, false, sl_);
            walk_.container = emit(Op::LoadRef, lower_.typeOf(*method_.type, sl_), {receiver_->op});
        } else {
            if (!isDynamicContainer(*method_.type) && !method_.type->isAssociativeArray())
                lower_.unsupported(sl_, "array method on this source representation");
            walk_.container = lower_.lowerExpr(*method_.self);
            if (keep) walk_.container = lower_.snapshotValue(walk_.container, sl_);
        }
        walk_.count = emit(Op::ContainerSize, size_, {walk_.container.op});
    }

    /// A fixed-size array that a container holds in one cell (SIR_SPEC.md
    /// 5.8): the method walks a copy, which an ordering method writes back.
    void captureRow(bool ordering) {
        if (!ordering) {
            walk_.fixed =
                lower_.unpackedRow(lower_.rowValue(*method_.self, sl_), *method_.type, sl_);
            return;
        }
        // The copy would hide what a clause writes to the array itself.
        if (method_.with != nullptr && lower_.effects_.mayWrite(*method_.with))
            lower_.unsupported(sl_, "ordering an array of a container by a clause that may write");
        row_ = lower_.placeOf(*method_.self, sl_);
        walk_.fixed = lower_.unpackedRow(lower_.loadPlace(*row_, sl_), *method_.type, sl_);
    }

    /// The member containers of a container of structures (SIR_SPEC.md 4.2),
    /// in frame variables next to each other, which the item reads.
    void captureMembers(const Storage& from, std::uint32_t members, bool keep) {
        std::vector<Val> values;
        values.reserve(members);
        for (std::uint32_t k = 0; k < members; ++k)
            values.push_back(lower_.loadStorage(leafAt(from, k), sl_));
        Storage captured;
        captured.frame = true;
        for (std::uint32_t k = 0; k < members; ++k) {
            if (keep) values[k] = lower_.snapshotValue(values[k], sl_);
            const auto at = variable(values[k]);
            if (k == 0) captured.var = at;
            if (at.index() != captured.var.index() + k)
                throw std::logic_error("member frame variables are not consecutive");
        }
        captured.familyFirst = captured.var.index();
        captured.family = members;
        captured.selectsAt = sl_;
        walk_.members = std::move(captured);
        walk_.container = values.front();
    }

    void copyFixed() {
        const auto copy = lower_.tempStorage(*method_.type, sl_);
        each([&](const Val& position) {
            Stores stores;
            lower_.copyAggregate(walk_.place(lower_, copy, position, sl_),
                                 walk_.place(lower_, *walk_.fixed, position, sl_), element_, stores,
                                 sl_);
            lower_.flushStores(stores, false, sl_);
        });
        walk_.fixed = copy;
    }

    /// Positions from first up to limit, while `stop` does not hold.
    template <typename Action>
    void loop(const Val& first, const Val& limit, const Action& action,
              std::optional<sir::FrameVarId> stop = std::nullopt) {
        const auto counter = variable(first);
        const auto head = lower_.newBlock(), body = lower_.newBlock(), done = lower_.newBlock();
        lower_.jump(head, sl_);
        lower_.setBlock(head);
        const auto current = load(counter);
        auto more = emit(Op::Lt, bit_, {current.op, limit.op});
        if (stop) {
            const auto none = emit(Op::Eq, bit_, {load(*stop).op, lower_.constant(bit_, 0).op});
            more = emit(Op::And, bit_, {more.op, none.op});
        }
        branch(more, body, done);
        lower_.setBlock(body);
        action(current);
        store(counter, emit(Op::Add, first.type, {current.op, lower_.constant(first.type, 1).op}));
        lower_.jump(head, sl_);
        lower_.setBlock(done);
    }
    template <typename Action> void each(const Action& action) { loop(zero_, walk_.count, action); }
    template <typename Action> void when(const Val& condition, const Action& action) {
        const auto yes = lower_.newBlock(), next = lower_.newBlock();
        branch(condition, yes, next);
        lower_.setBlock(yes);
        action();
        lower_.jump(next, sl_);
        lower_.setBlock(next);
    }

    // Elements and the values of the with clause.

    /// Runs an action, which lowers the with clause, while the iterator
    /// stands for an element; what it stood for before is put back, also
    /// when the clause has a form that is refused.
    template <typename Action>
    void bound(const ArrayWalk& walk, const ArrayItem& item, const Val& position,
               const Action& action) {
        struct Restore {
            Lowerer& lower;
            decltype(Lowerer::iterators_) iterators;
            decltype(Lowerer::positions_) positions;
            ~Restore() {
                lower.iterators_.swap(iterators);
                lower.positions_.swap(positions);
            }
        } restore{lower_, lower_.iterators_, lower_.positions_};
        lower_.iterators_.insert_or_assign(method_.item, item);
        lower_.positions_.insert_or_assign(method_.item, WalkPosition{&walk, position});
        action();
    }

    /// The single values of an element, in the order of its leaves.
    std::vector<Val> valuesOf(const ArrayItem& item) {
        if (const auto* value = std::get_if<Val>(&item)) return {*value};
        const auto& storage = std::get<Storage>(item);
        std::vector<Val> values;
        if (!storage.selects.empty()) {
            for (std::uint32_t k = 0; k < storage.family; ++k)
                values.push_back(lower_.loadStorage(leafAt(storage, k), sl_));
            return values;
        }
        return cellsOf(storage, element_);
    }

    /// The values of a structure or a fixed-size array as the cells that a
    /// container has for one: an array is a row in one cell (SIR_SPEC.md 5.8).
    std::vector<Val> cellsOf(const Storage& storage, const ast::Type& type) {
        std::vector<Place> places;
        lower_.storagePlaces(storage, type, places, sl_);
        std::vector<Val> values;
        values.reserve(places.size());
        for (const auto& place : places)
            values.push_back(lower_.loadPlace(place, sl_));
        if (const auto record = recordOf(type)) lower_.packMemberRows(*record, values, sl_);
        if (!isFixedArray(type)) return values;
        const auto row = lower_.packedRow(type, sl_);
        if (!row) lower_.unsupported(sl_, "elements of this type found by an array method");
        return {lower_.packRow(values, row->value, sl_)};
    }

    /// The type of the value that a method compares or folds. Aggregates
    /// have no relational operators (11.4.4), so they need a with clause that
    /// gives a value that has them (7.12.1, 7.12.2).
    Type keyType() {
        const auto& type = method_.with != nullptr ? *method_.with->type : element_;
        const bool single = !isAggregate(type) && !isOverlay(type);
        if (!single && method_.kind == MethodKind::Locator)
            lower_.error(sl_, "'" + std::string(method_.name) +
                                  "' needs a 'with' expression whose type has the relational "
                                  "operators (7.12.1)");
        if (!single) lower_.unsupported(sl_, "array method comparison key of this type");
        const auto key = lower_.typeOf(type, sl_);
        if (!sir::isIntegral(key) && !isReal(key) && key.kind != sir::TypeKind::String &&
            !(method_.kind == MethodKind::Locator && sir::isClass(key)))
            lower_.unsupported(sl_, "array method comparison key of this type");
        return key;
    }

    /// That value for an element: of the with clause, or else the element.
    Val keyOf(const ArrayWalk& walk, const ArrayItem& item, const Val& position) {
        if (method_.with != nullptr) {
            Val key{};
            bound(walk, item, position, [&] { key = lower_.lowerExpr(*method_.with); });
            return key;
        }
        const auto* value = std::get_if<Val>(&item);
        if (value == nullptr) lower_.unsupported(sl_, "array method comparison key of this type");
        return *value;
    }

    // Results.

    Output output() {
        Output out{lower_.containerRows(*method_.call->type, sl_), {}};
        out.refs.reserve(out.rows.size());
        for (const auto& row : out.rows) {
            const auto entry = lower_.design_.typeEntry(row.detail);
            // Entries are stored by key into an associative array, and
            // pushed in order for every other kind.
            const auto type = row.kind == sir::TypeKind::Assoc
                                  ? row
                                  : lower_.containerRow(true, entry.value, 0, entry.fixedRow,
                                                        entry.elementDefault, sl_);
            const auto at = variable(lower_.constant(type, 0));
            out.refs.push_back(emit(Op::RefMake, sir::refType(type.detail), {Operand::frame(at)}));
        }
        return out;
    }
    Val buffer(const Type& element) {
        const auto type = lower_.queueOf(element, sl_);
        const auto at = variable(lower_.constant(type, 0));
        return emit(Op::RefMake, sir::refType(type.detail), {Operand::frame(at)});
    }
    void push(const Val& queue, const Val& value) {
        lower_.emitVoid(Op::QueuePushBack,
                        {Operand::typeRow(queue.type.detail), queue.op, value.op}, sl_);
    }
    void push(const Output& out, const std::vector<Val>& values) {
        if (values.size() != out.refs.size())
            lower_.unsupported(sl_, "elements of this type found by an array method");
        for (std::size_t k = 0; k < values.size(); ++k)
            push(out.refs[k], values[k]);
    }
    Val bufferValue(const Val& queue) {
        return emit(Op::LoadRef, sir::queueType(queue.type.detail), {queue.op});
    }
    std::vector<Val> results(const Output& out) {
        std::vector<Val> values;
        values.reserve(out.refs.size());
        for (std::size_t k = 0; k < out.refs.size(); ++k)
            values.push_back(out.rows[k].kind == sir::TypeKind::Assoc
                                 ? emit(Op::LoadRef, out.rows[k], {out.refs[k].op})
                                 : lower_.coerce(bufferValue(out.refs[k]), out.rows[k], sl_));
        return values;
    }

    // The methods.

    Val reduce() {
        const auto result = lower_.typeOf(*method_.call->type, sl_);
        const auto name = method_.name;
        if (!sir::isIntegral(result) && !(isReal(result) && (name == "sum" || name == "product")))
            lower_.unsupported(sl_, "array reduction result of this type");
        capture();
        auto identity = isReal(result) ? lower_.realConstant(result, name == "product" ? 1 : 0)
                                       : lower_.constant(result, name == "product" ? 1 : 0);
        if (name == "and") identity = emit(Op::Not, result, {identity.op});
        const auto accumulator = variable(identity);
        const auto op = name == "sum"       ? Op::Add
                        : name == "product" ? Op::Mul
                        : name == "and"     ? Op::And
                        : name == "or"      ? Op::Or
                                            : Op::Xor;
        each([&](const Val& position) {
            const auto item = walk_.item(lower_, position, sl_);
            const auto value = lower_.coerce(keyOf(walk_, item, position), result, sl_);
            const auto first = lower_.newBlock(), next = lower_.newBlock(),
                       join = lower_.newBlock();
            branch(emit(Op::Eq, bit_, {position.op, zero_.op}), first, next);
            lower_.setBlock(first);
            store(accumulator, value);
            lower_.jump(join, sl_);
            lower_.setBlock(next);
            store(accumulator, emit(op, result, {load(accumulator).op, value.op}));
            lower_.jump(join, sl_);
            lower_.setBlock(join);
        });
        return load(accumulator);
    }

    /// min and max: the first element whose key no other key is definitely
    /// before, in a queue of one; nothing for an empty array.
    std::vector<Val> extreme() {
        const auto type = keyType();
        capture();
        const auto chosen = variable(zero_);
        const auto best = lower_.newFrameVar(type);
        each([&](const Val& position) {
            const auto key = keyOf(walk_, walk_.item(lower_, position, sl_), position);
            const auto take = lower_.newBlock(), compare = lower_.newBlock(),
                       next = lower_.newBlock();
            branch(emit(Op::Eq, bit_, {position.op, zero_.op}), take, compare);
            lower_.setBlock(compare);
            branch(
                lower_.compareValues(method_.name == "min" ? Op::Lt : Op::Gt, key, load(best), sl_),
                take, next);
            lower_.setBlock(take);
            store(chosen, position);
            store(best, key);
            lower_.jump(next, sl_);
            lower_.setBlock(next);
        });
        const auto out = output();
        when(emit(Op::Ne, bit_, {walk_.count.op, zero_.op}),
             [&] { push(out, valuesOf(walk_.item(lower_, load(chosen), sl_))); });
        return results(out);
    }

    /// The locators. An element is found when its value is true in the sense
    /// of 12.4, and the search of find_first and find_last stops there;
    /// unique keeps the first element of each distinct value, in that order
    /// (identical bits, so one X value is one value).
    std::vector<Val> locate() {
        const bool indices = method_.name.ends_with("_index");
        const bool distinct = method_.name.starts_with("unique");
        const bool backward = method_.name.starts_with("find_last");
        const bool stops = backward || method_.name.starts_with("find_first");
        const auto type = keyType();
        capture();
        const auto out = output();
        const auto found = variable(lower_.constant(bit_, 0));
        const auto seen = distinct ? std::optional(buffer(type)) : std::nullopt;
        const auto visit = [&](const Val& step) {
            const auto position =
                backward ? emit(Op::Sub, position_,
                                {emit(Op::Sub, position_, {walk_.count.op, one_.op}).op, step.op})
                         : step;
            const auto item = walk_.item(lower_, position, sl_);
            const auto key = keyOf(walk_, item, position);
            when(seen ? isNew(key, *seen) : isTrue(key), [&] {
                if (indices)
                    push(out, {walk_.index(lower_, position, sl_)});
                else
                    push(out, valuesOf(item));
                if (seen) push(*seen, key);
                store(found, lower_.constant(bit_, 1));
            });
        };
        loop(zero_, walk_.count, visit, stops ? std::optional(found) : std::nullopt);
        return results(out);
    }
    Val isTrue(const Val& value) {
        const auto truth =
            emit(Op::Truth, sir::isFourState(value.type) ? sir::u4(1) : bit_, {value.op});
        return emit(Op::Ceq, bit_, {truth.op, lower_.constant(truth.type, 1).op});
    }
    /// Whether no earlier element had this key.
    Val isNew(const Val& key, const Val& seen) {
        const auto earlier = variable(lower_.constant(bit_, 0));
        const auto keys = bufferValue(seen);
        const auto count = emit(Op::ContainerSize, size_, {keys.op});
        loop(lower_.constant(size_, 0), count, [&](const Val& at) {
            const auto other = emit(Op::ContainerRead, key.type, {keys.op, at.op});
            const auto same = isReal(key.type) ? emit(Op::Eq, bit_, {key.op, other.op})
                                               : lower_.compareValues(Op::Ceq, key, other, sl_);
            store(earlier, emit(Op::Or, bit_, {load(earlier).op, same.op}));
        });
        return emit(Op::Eq, bit_, {load(earlier).op, lower_.constant(bit_, 0).op});
    }

    /// The single values of the with clause for an element, in the order of
    /// the leaves of its type.
    std::vector<Val> clauseValues(const ArrayItem& item, const Val& position) {
        const auto& type = *method_.with->type;
        if (recordContainer(type).has_value())
            lower_.unsupported(sl_, "container of unpacked structures used as a whole here");
        std::vector<Val> values;
        bound(walk_, item, position, [&] {
            if (!isAggregate(type)) {
                values.push_back(lower_.lowerExpr(*method_.with));
                return;
            }
            Stores stores;
            const auto made = lower_.tempStorage(type, sl_);
            lower_.assignAggregate(made, type, *method_.with, stores, sl_);
            lower_.flushStores(stores, false, sl_);
            values = cellsOf(made, type);
        });
        return values;
    }

    /// `map` of a container: the whole result is made before it is used.
    std::vector<Val> map() {
        capture();
        const auto out = output();
        each([&](const Val& position) {
            auto values = clauseValues(walk_.item(lower_, position, sl_), position);
            if (values.size() != out.rows.size())
                lower_.unsupported(sl_, "array method result of this type");
            // Storing an element copies it, so a later write in the clause
            // does not reach a container taken before.
            for (std::size_t k = 0; k < values.size(); ++k)
                values[k] = lower_.coerce(values[k],
                                          lower_.design_.typeEntry(out.rows[k].detail).value, sl_);
            if (!method_.type->isAssociativeArray()) {
                push(out, values);
                return;
            }
            const auto key = walk_.select(lower_, position, sl_);
            for (std::size_t k = 0; k < values.size(); ++k) {
                Place entry;
                entry.kind = Place::Kind::Element;
                entry.home = Place::Home::Heap;
                entry.container = out.rows[k];
                entry.receiver = out.refs[k];
                entry.type = entry.heapElement = values[k].type;
                entry.indices = key;
                lower_.storePlace(entry, values[k], false, sl_);
            }
        });
        return results(out);
    }

    /// Exchanges the values of two elements, whose cells stay.
    void exchange(const Val& first, const Val& second) {
        if (receiver_) {
            lower_.emitVoid(
                Op::ContainerSwapValues,
                {Operand::typeRow(walk_.container.type.detail), receiver_->op, first.op, second.op},
                sl_);
            return;
        }
        if (!walk_.fixed) throw std::logic_error("an exchange without an array");
        std::vector<Place> a, b;
        lower_.storagePlaces(walk_.place(lower_, *walk_.fixed, first, sl_), element_, a, sl_);
        lower_.storagePlaces(walk_.place(lower_, *walk_.fixed, second, sl_), element_, b, sl_);
        std::vector<Val> av, bv;
        for (std::size_t i = 0; i < a.size(); ++i) {
            av.push_back(lower_.loadPlace(a[i], sl_));
            bv.push_back(lower_.loadPlace(b[i], sl_));
        }
        // Capture both complete elements before moving their leaves. A move
        // preserves owned handles and the identity of the receiving cells; an
        // object's field takes a new copy, so a value taken from it stays.
        const auto move = [&](const Place& place, const Val& value) {
            if (place.home == Place::Home::Object) {
                lower_.storePlace(place, value, false, sl_);
                return;
            }
            std::vector<Operand> args{place.home == Place::Home::Slot
                                          ? Operand::slot(place.slot)
                                          : Operand::frame(place.frame)};
            args.insert(args.end(), place.indices.begin(), place.indices.end());
            args.push_back(value.op);
            lower_.emitVoid(place.home == Place::Home::Ref ? Op::StoreRefElem : Op::StoreElem,
                            std::move(args), sl_);
            if (place.home == Place::Home::Slot) lower_.noteWrite(lower_.rangeOf(place));
            if (place.virtualMember) lower_.noteVirtual(place.frame, true, sl_);
        };
        for (std::size_t i = 0; i < a.size(); ++i) {
            move(a[i], bv[i]);
            move(b[i], av[i]);
        }
    }

    void order() {
        const bool keyed = method_.name == "sort" || method_.name == "rsort";
        if (keyed) {
            if (method_.with == nullptr && isAggregate(element_))
                lower_.unsupported(sl_, "ordering aggregate array elements without a scalar key");
            (void)keyType();
        }
        capture();
        const auto& count = walk_.count;
        if (method_.name == "reverse") {
            const auto half =
                emit(Op::Div, position_, {count.op, lower_.constant(position_, 2).op});
            loop(zero_, half, [&](const Val& position) {
                const auto last = emit(Op::Sub, position_, {count.op, one_.op});
                exchange(position, emit(Op::Sub, position_, {last.op, position.op}));
            });
        } else if (method_.name == "shuffle") {
            // From the last element down to the second, each changes places
            // with one drawn from those up to itself (7.12.2; SYSTEM_TASKS.md
            // 13.3).
            const auto word = sir::u2(32);
            loop(one_, count, [&](const Val& step) {
                const auto position = emit(Op::Sub, position_, {count.op, step.op});
                const auto drawn =
                    emit(Op::Syscall, word,
                         {Operand::str("$urandom_range"), lower_.coerce(position, word, sl_).op,
                          lower_.constant(word, 0).op});
                exchange(position, lower_.coerce(drawn, position_, sl_));
            });
        } else {
            sort();
        }
        if (row_ && walk_.fixed)
            lower_.storePlace(*row_, cellsOf(*walk_.fixed, *method_.type)[0], false, sl_);
    }

    void sort() {
        // Each key once, in order, before any value moves; a key's item is
        // the element at its position as the earlier keys left it
        // (VALUE_SEMANTICS.md 7.9).
        const auto type = keyType();
        const auto& count = walk_.count;
        const auto keys = buffer(type);
        each([&](const Val& position) {
            auto now = walk_;
            if (receiver_) now.container = emit(Op::LoadRef, walk_.container.type, {receiver_->op});
            push(keys, keyOf(now, now.item(lower_, position, sl_), position));
        });
        const auto keyValues = bufferValue(keys);
        // Keys that changed the number of elements move no value.
        const auto moves = lower_.newBlock(), unmoved = lower_.newBlock();
        if (receiver_) {
            const auto now = emit(Op::LoadRef, walk_.container.type, {receiver_->op});
            const auto size = emit(Op::ContainerSize, size_, {now.op});
            branch(emit(Op::Eq, bit_, {size.op, count.op}), moves, unmoved);
        } else {
            lower_.jump(moves, sl_);
        }
        lower_.setBlock(moves);
        loop(one_, count, [&](const Val& position) {
            const auto moving = variable(position);
            const auto head = lower_.newBlock(), compare = lower_.newBlock(),
                       move = lower_.newBlock(), done = lower_.newBlock();
            lower_.jump(head, sl_);
            lower_.setBlock(head);
            const auto at = load(moving);
            branch(emit(Op::Ne, bit_, {at.op, zero_.op}), compare, done);
            lower_.setBlock(compare);
            const auto before = emit(Op::Sub, position_, {at.op, one_.op});
            const auto here = lower_.coerce(at, size_, sl_),
                       there = lower_.coerce(before, size_, sl_);
            const auto current = emit(Op::ContainerRead, type, {keyValues.op, here.op});
            const auto previous = emit(Op::ContainerRead, type, {keyValues.op, there.op});
            branch(lower_.compareValues(method_.name == "sort" ? Op::Lt : Op::Gt, current, previous,
                                        sl_),
                   move, done);
            lower_.setBlock(move);
            exchange(before, at);
            lower_.emitVoid(Op::ContainerSwapValues,
                            {Operand::typeRow(keys.type.detail), keys.op, there.op, here.op}, sl_);
            store(moving, before);
            lower_.jump(head, sl_);
            lower_.setBlock(done);
        });
        lower_.jump(unmoved, sl_);
        lower_.setBlock(unmoved);
    }
};

// --- The entries -----------------------------------------------------------------

std::optional<Val> Lowerer::lowerArrayMethod(const ast::CallExpression& call,
                                             slang::SourceLocation sl) {
    const auto method = methodCall(call);
    if (!method) return std::nullopt;
    return ArrayMethod(*this, *method, sl).value();
}

bool Lowerer::discardArrayMethod(const ast::CallExpression& call, slang::SourceLocation sl) {
    const auto method = methodCall(call);
    if (method) ArrayMethod(*this, *method, sl).discard();
    return method.has_value();
}

std::optional<Lowerer::Storage> Lowerer::arrayMethodStorage(const ast::Expression& e,
                                                            slang::SourceLocation sl) {
    const auto method = methodCall(e);
    if (!method || method->kind != MethodKind::Map || !isFixedArray(*method->type))
        return std::nullopt;
    return ArrayMethod(*this, *method, sl).mapFixed();
}

std::optional<Val> Lowerer::lowerIteratorIndex(const ast::CallExpression& call,
                                               slang::SourceLocation sl) {
    if (!call.isSystemCall() || call.getSubroutineName() != "index" || call.arguments().empty())
        return std::nullopt;
    const auto at = positions_.find(namedSymbol(*call.arguments()[0]));
    if (at == positions_.end()) return std::nullopt;
    // The iterator walks the first dimension (VALUE_SEMANTICS.md 7.9).
    if (call.arguments().size() > 1 && constInt(*call.arguments()[1]) != 1)
        unsupported(sl, "the index of another dimension of an array method's item");
    const auto& [walk, position] = at->second;
    return coerce(walk->index(*this, position, sl), typeOf(*call.type, sl), sl);
}

std::vector<Type> Lowerer::containerRows(const ast::Type& t, slang::SourceLocation sl) {
    std::vector<ContainerLevel> levels;
    const auto record = recordContainer(t, &levels);
    if (!record) return {typeOf(t, sl)};
    std::vector<Leaf> leaves;
    structLeaves(record->type(), "", leaves);
    std::vector<Type> rows;
    rows.reserve(leaves.size());
    for (const auto& leaf : leaves)
        rows.push_back(wrapLevels(levels, leaf, sl));
    return rows;
}

// One element of a container of structures, taken apart into the elements of
// the member containers `rows`.
std::vector<Val> Lowerer::elementMembers(const ast::Expression& item, const ast::Type& element,
                                         const Record& record, const std::vector<Type>& rows,
                                         slang::SourceLocation sl) {
    std::vector<Type> inner;
    inner.reserve(rows.size());
    for (const auto& row : rows)
        inner.push_back(design_.typeEntry(row.detail).value);
    std::vector<Val> members;
    if (recordContainer(element).has_value()) {
        members = memberContainers(item, record, inner, sl);
    } else {
        aggregateValues(item, element, members, sl);
        packMemberRows(record, members, sl);
    }
    if (members.size() != rows.size())
        unsupported(sl, "container of unpacked structures used as a whole here");
    for (std::size_t k = 0; k < rows.size(); ++k)
        members[k] = snapshotValue(coerce(members[k], inner[k], sl), sl);
    return members;
}

std::vector<Val> Lowerer::memberContainers(const ast::Expression& e, const Record& record,
                                           const std::vector<Type>& rows,
                                           slang::SourceLocation sl) {
    const ast::Expression* r = &e;
    while (r->kind == ast::ExpressionKind::Conversion && !appliesBounds(*r) &&
           r->as<ast::ConversionExpression>().conversionKind !=
               ast::ConversionKind::BitstreamCast &&
           r->as<ast::ConversionExpression>().operand().type->getCanonicalType().isUnpackedArray())
        r = &r->as<ast::ConversionExpression>().operand();
    const auto sameRecord = [&](const ast::Type& type) {
        const auto other = recordContainer(type);
        return other && &other->type() == &record.type();
    };
    const auto sourceOf = [&](const ast::Expression& source) {
        std::optional<Storage> from;
        if (sameRecord(*source.type)) from = storageOf(source, sl);
        if (!from) unsupported(sl, "container of unpacked structures used as a whole here");
        return *from;
    };
    std::vector<Val> values;
    if (regroupsBits(*r)) {
        const Storage from = castStorage(*r);
        for (std::uint32_t k = 0; k < rows.size(); ++k)
            values.push_back(coerce(loadStorage(leafAt(from, k), sl), rows[k], sl));
    } else if (r->kind == ast::ExpressionKind::Conversion && appliesBounds(*r) &&
               sameRecord(*r->type)) {
        const auto bounded = containerRows(*r->type, sl);
        values =
            memberContainers(r->as<ast::ConversionExpression>().operand(), record, bounded, sl);
        for (std::size_t k = 0; k < rows.size(); ++k)
            values[k] = coerce(coerce(values[k], bounded[k], sl), rows[k], sl);
    } else if (r->kind == ast::ExpressionKind::RangeSelect && sameRecord(*r->type)) {
        // A slice of a queue (7.10.1).
        const auto& slice = r->as<ast::RangeSelectExpression>();
        const auto& queue = slice.value();
        values = queueSlices(
            slice, memberContainers(queue, record, containerRows(*queue.type, sl), sl), rows, sl);
        for (std::size_t k = 0; k < rows.size(); ++k)
            values[k] = coerce(values[k], rows[k], sl);
    } else if (const auto method = methodCall(*r); method && sameRecord(*r->type)) {
        // The elements that an array method gives (VALUE_SEMANTICS.md 7.9).
        values = ArrayMethod(*this, *method, r->sourceRange.start()).containers();
        for (std::size_t k = 0; k < rows.size(); ++k)
            values[k] = coerce(values[k], rows[k], sl);
    } else if (r->kind == ast::ExpressionKind::Concatenation ||
               r->type->getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        // The elements of a concatenation (10.10) or a fixed-size array (7.6).
        values = joinedElements(*r, *e.type->getArrayElementType(), gatheringQueues(rows, sl), sl);
        for (std::size_t k = 0; k < rows.size(); ++k)
            values[k] = coerce(values[k], rows[k], sl);
    } else if (isPattern(*r) && r->type->isAssociativeArray()) {
        values = associativePattern(*r, record, rows);
    } else if (isPattern(*r) && isDynamicContainer(*r->type)) {
        // Each element of the pattern taken apart into its members.
        const auto& element = *r->type->getArrayElementType();
        std::vector<std::vector<Operand>> leaves(rows.size());
        for (const auto* item : patternElements(*r)) {
            const auto members = elementMembers(*item, element, record, rows, sl);
            for (std::size_t k = 0; k < rows.size(); ++k)
                leaves[k].push_back(members[k].op);
        }
        for (std::size_t k = 0; k < rows.size(); ++k)
            values.push_back(emit(Op::ContainerPack, rows[k], std::move(leaves[k]), sl));
    } else if (r->kind == ast::ExpressionKind::ConditionalOp) {
        values = conditionalMembers(r->as<ast::ConditionalExpression>(), record, rows, sl);
    } else if (r->kind == ast::ExpressionKind::NewArray) {
        const auto& made = r->as<ast::NewArrayExpression>();
        const auto size = newArraySize(made, sl);
        const auto from = made.initExpr() != nullptr
                              ? std::optional<Storage>(sourceOf(*made.initExpr()))
                              : std::nullopt;
        for (std::uint32_t k = 0; k < rows.size(); ++k) {
            const Val init =
                from ? snapshotValue(loadStorage(leafAt(*from, k), sl), sl) : constant(rows[k], 0);
            values.push_back(emit(Op::ContainerNew, rows[k], {size.op, init.op}, sl));
        }
    } else if (sameRecord(*r->type) && structContainerPop(*r, values, sl)) {
        // An element that is a container itself, taken out of a queue.
        for (std::size_t k = 0; k < rows.size(); ++k)
            values[k] = coerce(values[k], rows[k], sl);
    } else {
        const Storage from = sourceOf(*r);
        for (std::uint32_t k = 0; k < rows.size(); ++k)
            values.push_back(snapshotValue(loadStorage(leafAt(from, k), sl), sl));
    }
    return values;
}

}  // namespace kirimasim::front
