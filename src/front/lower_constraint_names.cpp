// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// What the names in constraints are (RANDOMIZE_SPEC.md; SIR_SPEC.md 5.11): the
// places in the object tree with their indices, the loops over arrays that
// foreach, the reductions and unique make, and the domains of the variables.

#include <algorithm>
#include <array>

#include "constraint_rows.h"
#include "kirimasim/sir/constraints.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;

namespace {
const sir::ClassField& classField(const sir::Design& d, sir::ClassFieldId id) {
    return d.classes[id.declaring.index()].fields[id.index];
}

/// How many indices select one value of a field: its dimensions, or one for a
/// container of single values with a key that a constraint can hold. Nothing
/// for a field whose elements a constraint cannot name.
std::optional<std::size_t> rankOf(const sir::Design& d, const sir::ClassField& field) {
    if (!sir::isContainer(field.type)) return field.dims.size();
    const auto& row = d.typeEntry(field.type.detail);
    if (!field.dims.empty() || row.fixedRow || sir::isContainer(row.value)) return {};
    if (field.type.kind == sir::TypeKind::Assoc && !sir::constraintKey(row)) return {};
    return 1;
}

/// The type of the index of a field in this dimension, if it is a key.
std::optional<sir::Type> keyOf(const sir::Design& d, const sir::ClassField& field) {
    if (field.type.kind != sir::TypeKind::Assoc || !field.dims.empty()) return {};
    return d.typeEntry(field.type.detail).keyParts.front();
}
}  // namespace

// Whether the call reads the keys of an associative array, which are of the
// state whatever its elements are: no call of randomize() adds or removes any.
bool Lowerer::readsKeys(const ast::CallExpression& call) {
    if (!call.isSystemCall() || call.arguments().empty() ||
        !call.arguments().front()->type->isAssociativeArray())
        return false;
    const auto name = call.getSubroutineName();
    return name == "num" || name == "size" || name == "exists";
}

// Whether a constraint names a place by indices of its own, on the way to it
// or at its end.
bool Lowerer::ConstraintName::indexed() const {
    return std::ranges::any_of(indices, [](const auto& of) { return !of.empty(); });
}

bool Lowerer::ConstraintName::selectsOnTheWay() const {
    return indices.size() > 1 && std::any_of(indices.begin(), indices.end() - 1,
                                             [](const auto& of) { return !of.empty(); });
}

// Gives a name that has just got another end the type and the kind of what it
// names. `type`: that of the expression.
void Lowerer::describe(ConstraintName& name, const ast::Type& type,
                       const ConstraintScope& scope) const {
    const auto& d = design_;
    const auto last = name.path.back();
    const auto& field = classField(d, last);
    name.type = !name.indices.back().empty() && sir::isContainer(field.type)
                    ? d.typeEntry(field.type.detail).value
                    : field.type;
    name.random = false;
    for (std::uint32_t k = 0; k < leafCount(type); ++k) {
        const sir::ClassFieldId leaf{last.declaring, last.index + k};
        // A name of the call is the object's own property (18.11).
        name.random = name.random || classField(d, leaf).random ||
                      (name.path.size() == 1 && namedRandom(leaf, *name.property, scope));
    }
}

// A static random variable is the same one through every object and by its
// class's name (18.4), so its name needs no object.
std::optional<Lowerer::ConstraintName> Lowerer::staticName(const ast::Symbol& symbol) {
    const auto* property = symbol.as_if<ast::ClassPropertySymbol>();
    const auto* found = property != nullptr ? staticRandoms(*property) : nullptr;
    if (found == nullptr) return {};
    ConstraintName name;
    name.property = property;
    name.slot = found->first;
    name.type = design_.slot(*name.slot).type;
    name.random = !staticRandom(*property, 0, leafCount(property->getType())).empty();
    return name;
}

std::optional<Lowerer::ConstraintName> Lowerer::constraintName(const ast::Expression& e,
                                                               ConstraintScope& scope) {
    if (scope.kind == ConstraintScope::Kind::Variables) {
        const auto* symbol = ownSymbol(e);
        const auto at = std::find(scope.variables.begin(), scope.variables.end(), symbol);
        if (symbol != nullptr && at != scope.variables.end()) {
            ConstraintName name;
            name.variable = static_cast<std::uint32_t>(at - scope.variables.begin());
            name.random = true;
            name.type = typeOf(*e.type, e.sourceRange.start());
            return name;
        }
        return {};
    }
    const auto property = [&](const ast::Symbol& symbol) -> const ast::ClassPropertySymbol* {
        const auto* found = symbol.as_if<ast::ClassPropertySymbol>();
        return found != nullptr && found->lifetime != ast::VariableLifetime::Static &&
                       classFields_.contains(found)
                   ? found
                   : nullptr;
    };
    const auto step = [&](ConstraintName name, const ast::ClassPropertySymbol& to) {
        name.path.push_back(classFields_.at(&to));
        name.indices.emplace_back();
        name.property = &to;
        describe(name, to.getType(), scope);
        return name;
    };
    if (!scope.members.empty()) {
        const auto at = std::ranges::find(scope.variables, ownSymbol(e));
        if (at != scope.variables.end())
            return step({}, *scope.members[static_cast<std::size_t>(at - scope.variables.begin())]);
    }
    if (e.kind == ast::ExpressionKind::NamedValue) {
        const auto& symbol = e.as<ast::NamedValueExpression>().symbol;
        const auto item =
            std::ranges::find(scope.iterations, &symbol, &ConstraintScope::Iteration::item);
        if (item != scope.iterations.end()) return item->element;
        if (&symbol == scope.thisVar) {
            ConstraintName name;  // The randomized object itself.
            name.type = sir::classType(scope.owner);
            return name;
        }
        if (auto shared = staticName(symbol)) return shared;
        const auto* own = property(symbol);
        if (own == nullptr || !scope.implicitThis) return {};
        return step({}, *own);
    }
    if (const auto* select = e.as_if<ast::ElementSelectExpression>()) {
        if (!select->value().type->isUnpackedArray()) return {};
        auto base = constraintName(select->value(), scope);
        if (!base || base->path.empty()) return {};
        const auto rank = rankOf(design_, classField(design_, base->path.back()));
        if (!rank || base->indices.back().size() >= *rank) return {};
        const auto index = [&](ConstraintName& name) {
            name.indices.back().push_back({&select->selector(), {}});
            describe(name, *e.type, scope);
        };
        index(*base);
        std::ranges::for_each(base->others, index);
        return base;
    }
    const auto* access = e.as_if<ast::MemberAccessExpression>();
    if (access == nullptr) return {};
    if (const auto* member = access->member.as_if<ast::FieldSymbol>()) {
        // A member of an unpacked structure: one of the fields of the object
        // that hold it (SIR_SPEC.md 4.2).
        const auto record = recordOf(*access->value().type);
        if (!record || record->tag() != nullptr) return {};
        auto base = constraintName(access->value(), scope);
        if (base && base->slot) {
            const auto first = staticRandoms(*base->property)->first.index();
            base->slot = sir::SlotId{base->slot->index() + leafOffset(*record, *member)};
            base->type = design_.slot(*base->slot).type;
            base->random = !staticRandom(*base->property, base->slot->index() - first,
                                         leafCount(member->getType()))
                                .empty();
            return base;
        }
        if (!base || base->path.empty()) return {};
        const auto part = [&](ConstraintName& name) {
            name.path.back().index += leafOffset(*record, *member);
            describe(name, member->getType(), scope);
        };
        part(*base);
        std::ranges::for_each(base->others, part);
        return base;
    }
    if (auto shared = staticName(access->member)) return shared;
    const auto* named = property(access->member);
    if (named == nullptr) return {};
    auto base = constraintName(access->value(), scope);
    if (!access->value().type->isClass()) return {};
    // The object itself or its rand handles: the remaining path belongs to the
    // object (18.4.1).
    const auto follows = [](const ConstraintName& name) {
        return !name.variable && (name.path.empty() || name.random);
    };
    if (base && !base->handleMatch && follows(*base)) return step(std::move(*base), *named);
    // The elements of a reduction over an array of the state are of the state.
    if (scope.kind != ConstraintScope::Kind::Inline || !scope.object || (base && base->iterated))
        return {};
    // Any other handle can be that of the object, and so can one before it,
    // from which its rand handles lead on (18.7).
    std::vector<ConstraintName> names;
    if (base && base->handleMatch) {
        auto others = std::exchange(base->others, {});
        others.insert(others.begin(), std::move(*base));
        for (auto& name : others)
            if (follows(name)) names.push_back(step(std::move(name), *named));
    }
    if (const auto match = constraintHandleMatch(access->value(), scope)) {
        ConstraintName name;
        name.handleMatch = match;
        names.push_back(step(std::move(name), *named));
    }
    if (names.empty()) return {};
    auto first = std::move(names.front());
    first.others.assign(std::make_move_iterator(names.begin() + 1),
                        std::make_move_iterator(names.end()));
    return first;
}

// What a name through handles gives: of the first of them that is of the
// randomized object, what `made` makes, and otherwise the value of the state.
Row Lowerer::matchedRow(const ConstraintName& name, Row otherwise,
                        slang::function_ref<Row(const ConstraintName&)> made) {
    auto result = otherwise;
    const auto choose = [&](const ConstraintName& of) {
        const auto row = made(of);
        result =
            operation(rows_, CO::Conditional, rowType(rows_, row), {*of.handleMatch, row, result});
    };
    for (auto of = name.others.rbegin(); of != name.others.rend(); ++of)
        choose(*of);
    if (name.handleMatch) choose(name);
    return result;
}

// --- Loops ---------------------------------------------------------------------

std::vector<std::uint32_t> Lowerer::loopsRead(const ast::Expression& e,
                                              const ConstraintScope& scope) {
    std::vector<std::uint32_t> read;
    auto visitor = ast::makeVisitor([&](auto&, const ast::NamedValueExpression& name) {
        for (std::uint32_t k = 0; k < scope.loops.size(); ++k)
            if (scope.loops[k].symbol == &name.symbol && !std::ranges::contains(read, k))
                read.push_back(k);
    });
    e.visit(visitor);
    return read;
}

bool Lowerer::readsIteration(const ast::Expression& e, const ConstraintScope& scope) {
    bool found = false;
    if (scope.iterations.empty()) return found;
    auto visitor = ast::makeVisitor([&](auto&, const ast::NamedValueExpression& name) {
        found = found || std::ranges::contains(scope.iterations, &name.symbol,
                                               &ConstraintScope::Iteration::item);
    });
    e.visit(visitor);
    return found;
}

// The index that a loop variable is: the variable itself, or for a loop that
// counts the elements of a range, the one at that count.
Row Lowerer::loopRow(const LoopVariable& variable) {
    sir::ConstraintExpr row;
    row.kind = RowKind::Loop;
    row.type = variable.type;
    row.index = variable.number;
    const auto count = addRow(rows_, std::move(row));
    if (!variable.range || (variable.range->left == 0 && variable.range->right >= 0)) return count;
    const auto left =
        constantRow(variable.type, static_cast<std::uint64_t>(std::int64_t{variable.range->left}));
    return operation(rows_, variable.range->left <= variable.range->right ? CO::Add : CO::Sub,
                     variable.type, {left, count});
}

// The next loop variable inside the loops and the reductions of the scope.
std::uint32_t Lowerer::nextLoop(const ConstraintScope& scope) {
    auto next = static_cast<std::uint32_t>(scope.loopPaths.size());
    if (!scope.iterations.empty())
        next = std::max(next, scope.iterations.back().variable.number + 1);
    if (!scope.loops.empty()) next = std::max(next, scope.loops.back().variable.number + 1);
    return next;
}

// The loop over the next dimension of a named array. The elements of a whole
// array of one dimension are a loop of their own, whose variable is the index;
// those of others are counted.
std::pair<sir::ConstraintLoop, Lowerer::LoopVariable>
Lowerer::dimensionLoop(const ConstraintName& name, std::uint32_t number, ConstraintScope& scope,
                       slang::SourceLocation sl) {
    const auto field = classField(design_, name.path.back());
    const auto key = keyOf(design_, field);
    LoopVariable variable{number, key.value_or(sir::s2(32)), {}};
    if (field.dims.size() <= 1 && !name.selectsOnTheWay())
        return {{name.path, sir::kNone}, variable};
    if (key) constraintUnsupported(sl, "a loop over an associative array of an array of objects");
    if (field.dims.empty()) return {{{}, placeRow(name, RowKind::Size, scope)}, variable};
    const auto dim = field.dims[name.indices.back().size()];
    variable.range = slang::ConstantRange{static_cast<std::int32_t>(dim.left),
                                          static_cast<std::int32_t>(dim.right)};
    return {{{}, constantRow(sir::s2(32), variable.range->width())}, variable};
}

// --- Rows ----------------------------------------------------------------------

// The row of an index of a place: of a key, in the type of the keys.
Row Lowerer::indexRow(const ConstraintIndex& index, std::optional<sir::Type> key,
                      ConstraintScope& scope) {
    if (index.selector == nullptr) return loopRow(index.variable);
    if (key && key->kind == sir::TypeKind::String) {
        const auto* symbol = namedSymbol(*index.selector);
        const auto loop = std::ranges::find(scope.loops, symbol, &ConstraintScope::Loop::symbol);
        if (symbol != nullptr && loop != scope.loops.end()) return loopRow(loop->variable);
        if (const auto item = iterationRow(*index.selector, scope)) return *item;
        return constraintCallRow(*index.selector, scope);
    }
    const auto row = constraintRow(*index.selector, scope);
    if (!key || rowType(rows_, row) == *key) return row;
    const auto converted = convertRow(rows_, row, *key);
    if (rowType(rows_, converted) == *key) return converted;
    return operation(rows_, CO::Extract, *key, {converted}, 0);
}

// The row of a place, with the indices of every array on the way to it.
Row Lowerer::placeRow(const ConstraintName& name, RowKind kind, ConstraintScope& scope) {
    sir::ConstraintExpr row;
    row.kind = kind;
    row.type = kind == RowKind::Size ? sir::s2(32) : name.type;
    row.path = name.path;
    row.index = name.variable.value_or(0);
    const bool onTheWay = name.selectsOnTheWay();
    for (std::size_t i = 0; i < name.indices.size(); ++i) {
        const auto key = keyOf(design_, classField(design_, name.path[i]));
        for (const auto& index : name.indices[i])
            row.operands.push_back(indexRow(index, key, scope));
        if (onTheWay) row.selects.push_back(static_cast<std::uint32_t>(name.indices[i].size()));
    }
    if (kind != RowKind::Size && !name.indices.empty() && !name.indices.back().empty())
        row.kind = RowKind::Element;
    return addRow(rows_, std::move(row));
}

// The value of a place, which is random or not.
Row Lowerer::valueRow(const ConstraintName& name, ConstraintScope& scope) {
    if (name.slot) {
        sir::ConstraintExpr row;
        row.kind = RowKind::Slot;
        row.type = name.type;
        row.slot = *name.slot;
        return addRow(rows_, std::move(row));
    }
    return placeRow(name, name.random ? RowKind::Random : RowKind::Field, scope);
}

bool Lowerer::readsRandom(const ast::Expression& e, ConstraintScope& scope, bool outsideCalls) {
    bool found = false;
    auto visitor = ast::makeVisitor([&](auto& self, const auto& node) {
        using T = std::remove_cvref_t<decltype(node)>;
        if (found) return;
        if constexpr (std::is_same_v<T, ast::CallExpression>) {
            if (outsideCalls && !node.isSystemCall()) {
                if (node.thisClass() != nullptr) node.thisClass()->visit(self);
                return;
            }
            // The index of an element (7.12.4) is one of a loop.
            if (node.isSystemCall() && node.getSubroutineName() == "index") return;
            if (readsKeys(node)) {
                if (const auto name = constraintName(*node.arguments().front(), scope)) {
                    for (const auto& of : name->indices)
                        for (const auto& index : of)
                            if (index.selector != nullptr) index.selector->visit(self);
                    for (const auto* argument : node.arguments().subspan(1))
                        argument->visit(self);
                    return;
                }
            }
        }
        if constexpr (std::is_base_of_v<ast::Expression, T>) {
            if (const auto name = constraintName(node, scope)) {
                // A handle is of the state; what its object holds is chosen.
                // An array of them can also be asked for its size.
                found = !node.type->isClass() && (name->random || name->handleMatch) &&
                        (sir::isIntegral(name->type) || isAggregate(*node.type) ||
                         node.type->isUnpackedArray());
                for (const auto& of : name->indices)
                    for (const auto& index : of)
                        if (!found && index.selector != nullptr) index.selector->visit(self);
                return;
            }
        }
        self.visitDefault(node);
    });
    e.visit(visitor);
    return found;
}

// The index of the element of a reduction (7.12.4), or nothing.
std::optional<Row> Lowerer::iterationRow(const ast::Expression& e, const ConstraintScope& scope) {
    const auto* call = e.as_if<ast::CallExpression>();
    if (call == nullptr || !call->isSystemCall() || call->getSubroutineName() != "index" ||
        call->arguments().empty())
        return {};
    const auto* symbol = namedSymbol(*call->arguments().front());
    const auto item =
        std::ranges::find(scope.iterations, symbol, &ConstraintScope::Iteration::item);
    if (symbol == nullptr || item == scope.iterations.end()) return {};
    const auto row = loopRow(item->variable);
    const auto type = typeOf(*e.type, e.sourceRange.start());
    return sir::isIntegral(type) ? convertRow(rows_, row, type) : row;
}

std::optional<Row> Lowerer::reductionRow(const ast::CallExpression& call, ConstraintScope& scope) {
    if (!call.isSystemCall() || call.arguments().empty()) return {};
    static constexpr std::array<std::pair<std::string_view, CO>, 5> kMethods{{{"sum", CO::Add},
                                                                              {"product", CO::Mul},
                                                                              {"and", CO::And},
                                                                              {"or", CO::Or},
                                                                              {"xor", CO::Xor}}};
    const auto method = std::ranges::find(kMethods, call.getSubroutineName(),
                                          &decltype(kMethods)::value_type::first);
    const auto& array = *call.arguments().front();
    if (method == kMethods.end() || !array.type->isUnpackedArray()) return {};
    const auto sl = call.sourceRange.start();
    const auto name = constraintName(array, scope);
    const auto* element = array.type->getArrayElementType();
    const auto* with =
        std::get_if<ast::CallExpression::IteratorCallInfo>(&std::get<1>(call.subroutine).extraInfo);
    const auto* each = with != nullptr ? with->iterExpr : nullptr;
    if (!name || name->path.empty() || !rankOf(design_, classField(design_, name->path.back())) ||
        (each == nullptr && !element->isIntegral()))
        constraintUnsupported(sl, "an array reduction over this array in a constraint");
    if (!name->others.empty())
        constraintUnsupported(sl, "an array reduction through several handles");
    if (name->handleMatch && each != nullptr) {
        // Of another object, the elements are values of the state.
        auto item = *name;
        item.random = false;
        item.handleMatch.reset();
        scope.iterations.push_back({with->iterVar, item, {}});
        const bool random = readsRandom(*each, scope);
        scope.iterations.pop_back();
        if (random)
            constraintUnsupported(sl, "an array reduction through a handle whose with clause "
                                      "reads a random variable");
    }
    const auto [loop, variable] = dimensionLoop(*name, nextLoop(scope), scope, sl);
    auto item = *name;
    item.handleMatch.reset();
    item.iterated = true;
    item.indices.back().push_back({nullptr, variable});
    describe(item, *element, scope);
    scope.iterations.push_back({with != nullptr ? with->iterVar : nullptr, item, variable});
    const auto value = each != nullptr ? constraintRow(*each, scope) : valueRow(item, scope);
    scope.iterations.pop_back();
    sir::ConstraintExpr row;
    row.kind = RowKind::Reduce;
    row.type = typeOf(*call.type, sl);
    row.op = method->second;
    row.path = loop.path;
    row.index = variable.number;
    if (row.type.width > 64 && (row.op == CO::Add || row.op == CO::Mul))
        constraintUnsupported(sl, "a sum or a product of more than 64 bits in a constraint");
    row.operands = {convertRow(rows_, value, row.type)};
    if (loop.count != sir::kNone) row.operands.push_back(loop.count);
    const auto type = row.type;
    const auto reduced = addRow(rows_, std::move(row));
    if (!name->handleMatch) return reduced;
    return operation(rows_, CO::Conditional, type,
                     {*name->handleMatch, reduced, stateRow(call, scope)});
}

// The size of a dynamic array or a queue that has a name, or nothing.
std::optional<Row> Lowerer::sizeRow(const ast::CallExpression& call, ConstraintScope& scope) {
    if (!call.isSystemCall() || call.getSubroutineName() != "size" || call.arguments().size() != 1)
        return {};
    const auto& array = *call.arguments().front();
    if (!array.type->isQueue() &&
        array.type->getCanonicalType().kind != ast::SymbolKind::DynamicArrayType)
        return {};
    const auto name = constraintName(array, scope);
    if (!name || name->path.empty() || !name->indices.back().empty()) return {};
    const auto size = [&](const ConstraintName& of) { return placeRow(of, RowKind::Size, scope); };
    if (!name->handleMatch) return size(*name);
    return matchedRow(*name, stateRow(call, scope), size);
}

// --- foreach (18.5.7.1) ---------------------------------------------------------

// Puts the loops of a foreach around the scope, one for each of its variables,
// and gives their number.
std::size_t Lowerer::enterForeach(const ast::ForeachConstraint& f, ConstraintScope& scope,
                                  slang::SourceLocation sl) {
    // Without a path for an array that is no property of the object.
    const auto name = constraintName(f.arrayRef, scope).value_or(ConstraintName{});
    const auto* field = !name.path.empty() ? &classField(design_, name.path.back()) : nullptr;
    const auto rank = field != nullptr ? rankOf(design_, *field) : std::nullopt;
    const bool container = field != nullptr && sir::isContainer(field->type);
    // The loop over a whole array of one dimension.
    const bool whole = rank == 1 && f.loopDims.size() == 1 && name.indices.back().empty() &&
                       !name.selectsOnTheWay() &&
                       !(name.handleMatch && (container || !name.others.empty()));
    std::size_t entered = 0;
    for (std::size_t d = 0; d < f.loopDims.size(); ++d) {
        const auto& dim = f.loopDims[d];
        if (dim.loopVar == nullptr) continue;
        const auto number = nextLoop(scope);
        ConstraintScope::Loop loop{dim.loopVar, {number, sir::s2(32), {}}, nullptr};
        sir::ConstraintLoop over;
        if (whole) {
            std::tie(over, loop.variable) = dimensionLoop(name, number, scope, sl);
            const auto& element = *f.arrayRef.type->getArrayElementType();
            if (!keyOf(design_, *field) && !recordElement(element)) loop.simple = &f;
        } else if (dim.range) {
            over.count = constantRow(sir::s2(32), dim.range->width());
            loop.variable.range = dim.range;
        } else if (d == 0 && rank && container && name.indices.back().empty() &&
                   !name.handleMatch) {
            std::tie(over, loop.variable) = dimensionLoop(name, number, scope, sl);
        } else {
            const bool outer = std::exchange(scope.asState, true);
            const auto size = dynamicSizeRow(f, d, scope, sl);
            scope.asState = outer;
            over.count = d == 0 && rank && container
                             ? matchedRow(name, size,
                                          [&](const ConstraintName& of) {
                                              return placeRow(of, RowKind::Size, scope);
                                          })
                             : size;
        }
        scope.loops.push_back(loop);
        scope.loopPaths.push_back(std::move(over));
        ++entered;
    }
    return entered;
}

// The element of an array that a loop variable selects.
const ast::Expression& Lowerer::elementOf(const ast::Expression& array,
                                          const ast::ValueSymbol& index) {
    auto& compilation = root_->getCompilation();
    const auto& at = *compilation.emplace<ast::NamedValueExpression>(index, array.sourceRange);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): slang's node keeps it as given.
    auto& value = const_cast<ast::Expression&>(array);
    return *compilation.emplace<ast::ElementSelectExpression>(*array.type->getArrayElementType(),
                                                              value, at, array.sourceRange);
}

// The elements of an array in the list of an inside (11.4.13), down to the
// values of a nested one: a foreach over all its dimensions.
Lowerer::ElementList Lowerer::elementList(const ast::Expression& array, ConstraintScope& scope) {
    const auto sl = array.sourceRange.start();
    auto& compilation = root_->getCompilation();
    std::vector<ast::ForeachLoopStatement::LoopDim> dims;
    const auto* element = &array;
    while (element->type->isUnpackedArray()) {
        const auto& type = element->type->getCanonicalType();
        const auto* key = type.getAssociativeIndexType();
        if (type.isAssociativeArray() && key == nullptr)
            constraintUnsupported(sl, "set membership in this array in a constraint");
        const auto& index = *compilation.emplace<ast::IteratorSymbol>(
            std::string_view{}, sl, type, key != nullptr ? *key : compilation.getIntType());
        dims.push_back(
            {type.hasFixedRange() ? std::optional{type.getFixedRange()} : std::nullopt, &index});
        element = &elementOf(*element, index);
    }
    const std::span<const ast::Constraint* const> none;
    const auto& loops = *compilation.emplace<ast::ForeachConstraint>(
        array, compilation.copyFrom(std::span<const ast::ForeachLoopStatement::LoopDim>{dims}),
        *compilation.emplace<ast::ConstraintList>(none));
    const auto outerLoops = scope.loops.size(), outerPaths = scope.loopPaths.size();
    enterForeach(loops, scope, sl);
    ElementList made{constraintRow(*element, scope), {}};
    for (auto k = outerLoops; k < scope.loops.size(); ++k)
        made.loops.emplace_back(scope.loops[k].variable.number,
                                scope.loopPaths[outerPaths + k - outerLoops]);
    scope.loops.resize(outerLoops);
    scope.loopPaths.resize(outerPaths);
    return made;
}

// The row of a list, whose elements have been given their type.
Row Lowerer::elementListRow(const ElementList& list, Row element) {
    for (auto loop = list.loops.rbegin(); loop != list.loops.rend(); ++loop) {
        sir::ConstraintExpr row;
        row.kind = RowKind::Reduce;
        row.type = rowType(rows_, element);
        row.op = CO::Concat;
        row.path = loop->second.path;
        row.index = loop->first;
        row.operands = {element};
        if (loop->second.count != sir::kNone) row.operands.push_back(loop->second.count);
        element = addRow(rows_, std::move(row));
    }
    return element;
}

// The outermost one is of an array that no other of them selects.
const ast::ElementSelectExpression* Lowerer::randomSelect(const ast::Expression& e,
                                                          ConstraintScope& scope) {
    const ast::ElementSelectExpression* found = nullptr;
    for (const auto* at = &e;;) {
        if (const auto* select = at->as_if<ast::ElementSelectExpression>()) {
            if (!select->value().type->isUnpackedArray()) return found;
            if (readsRandom(select->selector(), scope)) found = select;
            at = &select->value();
        } else if (const auto* access = at->as_if<ast::MemberAccessExpression>()) {
            at = &access->value();
        } else {
            return found;
        }
    }
}

// The value `e` with a variable as the index of the select on the way to it.
const ast::Expression& Lowerer::withIndex(const ast::Expression& e,
                                          const ast::ElementSelectExpression& select,
                                          const ast::ValueSymbol& index) {
    if (&e == &select) return elementOf(select.value(), index);
    auto& compilation = root_->getCompilation();
    const auto inner = [&](const ast::Expression& value) -> ast::Expression& {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): slang's node keeps it as given.
        return const_cast<ast::Expression&>(withIndex(value, select, index));
    };
    if (const auto* access = e.as_if<ast::MemberAccessExpression>())
        return *compilation.emplace<ast::MemberAccessExpression>(*e.type, inner(access->value()),
                                                                 access->member, e.sourceRange);
    const auto& outer = e.as<ast::ElementSelectExpression>();
    return *compilation.emplace<ast::ElementSelectExpression>(*e.type, inner(outer.value()),
                                                              outer.selector(), e.sourceRange);
}

std::pair<Row, std::optional<Row>> Lowerer::positionRow(const ast::Expression& index,
                                                        ConstraintScope& scope) {
    const auto wide = sir::s2(64), bit = sir::u2(1);
    const auto row = constraintRow(index, scope);
    const auto type = rowType(rows_, row);
    const auto position = convertRow(rows_, row, wide);
    constexpr std::uint64_t sign = std::uint64_t{1} << 63;
    if (!sir::isSigned(type)) {
        if (type.width < 64) return {position, {}};
        return {position, operation(rows_, CO::Lt, bit, {row, constantRow(type, sign)})};
    }
    if (type.width <= 64) return {position, {}};
    return {position, operation(rows_, CO::Inside, bit,
                                {row, propagateRow(rows_, constantRow(wide, sign), type),
                                 propagateRow(rows_, constantRow(wide, sign - 1), type)})};
}

// The element that a random index selects (RANDOMIZE_SPEC.md, "Random
// indexes"): of those that a loop over the array goes through, the one with
// that index. Nothing for a value without a random index on the way.
std::optional<Row> Lowerer::chosenRow(const ast::Expression& e, ConstraintScope& scope) {
    if (!e.type->isIntegral()) return {};
    const auto* select = randomSelect(e, scope);
    if (select == nullptr) return {};
    const auto sl = e.sourceRange.start();
    auto& compilation = root_->getCompilation();
    const auto& array = select->value();
    const auto& type = array.type->getCanonicalType();
    const auto* key = type.getAssociativeIndexType();
    if (type.isAssociativeArray() && (key == nullptr || !key->isIntegral()))
        constraintUnsupported(sl, "a random index of this array in a constraint");
    const auto& index = *compilation.emplace<ast::IteratorSymbol>(
        std::string_view{}, sl, type, key != nullptr ? *key : compilation.getIntType());
    const std::array dims{ast::ForeachLoopStatement::LoopDim{
        type.hasFixedRange() ? std::optional{type.getFixedRange()} : std::nullopt, &index}};
    const std::span<const ast::Constraint* const> none;
    const auto& loops = *compilation.emplace<ast::ForeachConstraint>(
        array, compilation.copyFrom(std::span<const ast::ForeachLoopStatement::LoopDim>{dims}),
        *compilation.emplace<ast::ConstraintList>(none));
    std::optional<Row> held;
    Row wanted{sir::kNone};
    if (key != nullptr)
        wanted = indexRow({&select->selector(), {}}, typeOf(*key, sl), scope);
    else
        std::tie(wanted, held) = positionRow(select->selector(), scope);
    enterForeach(loops, scope, sl);
    const auto variable = scope.loops.back().variable;
    const auto over = scope.loopPaths.back();
    const auto each = loopRow(variable);
    const auto own = key != nullptr ? each : convertRow(rows_, each, sir::s2(64));
    const auto value = constraintRow(withIndex(e, *select, index), scope);
    scope.loops.pop_back();
    scope.loopPaths.pop_back();
    sir::ConstraintExpr row;
    row.kind = RowKind::Reduce;
    row.type = rowType(rows_, value);
    row.op = CO::Select;
    row.path = over.path;
    row.index = variable.number;
    row.operands = {value, own, wanted};
    if (over.count != sir::kNone) row.operands.push_back(over.count);
    const auto result = row.type;
    const auto chosen = addRow(rows_, std::move(row));
    return held ? operation(rows_, CO::CheckedState, result, {chosen, *held}) : chosen;
}

// The number of elements in a dimension of an array of the state whose size
// only a run gives: of the array that the variables of the dimensions before
// it select.
Row Lowerer::dynamicSizeRow(const ast::ForeachConstraint& f, std::size_t dimension,
                            ConstraintScope& scope, slang::SourceLocation sl) {
    const auto* array = &f.arrayRef;
    for (std::size_t d = 0; d <= dimension; ++d) {
        if (array->type->isAssociativeArray() ||
            (d < dimension &&
             (f.loopDims[d].loopVar == nullptr || !array->type->isUnpackedArray())))
            constraintUnsupported(sl, "a loop over this array in a constraint");
        if (d < dimension) array = &elementOf(*array, *f.loopDims[d].loopVar);
    }
    return constraintFunctionRow(*array, sir::s2(32), scope, [&] {
        const auto value = lowerExpr(*array);
        const auto count = value.type.kind == sir::TypeKind::String
                               ? emit(Op::Builtin, sir::s2(32), {Operand::str("len"), value.op}, sl)
                               : emit(Op::ContainerSize, sir::u2(64), {value.op}, sl);
        return coerce(count, sir::s2(32), sl);
    });
}

// --- unique (18.5.4) ------------------------------------------------------------

void Lowerer::lowerUnique(std::span<const ast::Expression* const> operands, ConstraintScope& scope,
                          std::span<const Row> guards, std::vector<sir::ConstraintItem>& items,
                          slang::SourceLocation sl) {
    const auto& design = design_;
    auto& d = rows_;
    // Represent an array operand by an iteration, so its length can be
    // chosen at run time by the size phase (18.4, 18.5.4).
    struct Member {
        Row scalar{sir::kNone};
        std::optional<ConstraintName> array;
        std::optional<std::pair<Row, Row>> slice;  ///< The lowest and the highest index.
    };
    std::vector<Member> members;
    for (const auto* item : operands) {
        Member m{};
        if (item->type->isIntegral()) {
            m.scalar = constraintRow(*item, scope);
        } else {
            const ast::Expression* array = item;
            if (const auto* selection = item->as_if<ast::RangeSelectExpression>()) {
                m.slice = sliceRows(*selection, scope, sl);
                array = &selection->value();
            }
            const auto name = constraintName(*array, scope).value_or(ConstraintName{});
            const auto* field =
                !name.path.empty() ? &classField(design, name.path.back()) : nullptr;
            if (field == nullptr || !rankOf(design, *field) || name.handleMatch ||
                inLeaves(*array->type) ||
                !randomValue(sir::isContainer(field->type)
                                 ? design.typeEntry(field->type.detail).value
                                 : field->type))
                constraintUnsupported(sl, "this uniqueness array");
            m.array = name;
        }
        members.push_back(std::move(m));
    }

    for (std::size_t i = 0; i < members.size(); ++i) {
        for (std::size_t j = 0; j <= i; ++j) {
            if (i == j && !members[i].array) continue;
            auto loops = scope.loopPaths;
            std::vector<Row> conditions(guards.begin(), guards.end());
            const auto memberValue = [&](const Member& m, std::vector<LoopVariable>& position) {
                if (!m.array) return m.scalar;
                auto name = *m.array;
                const auto rank = rankOf(design, classField(design, name.path.back())).value_or(0);
                while (name.indices.back().size() < rank) {
                    const auto number = static_cast<std::uint32_t>(loops.size());
                    const auto [loop, variable] = dimensionLoop(name, number, scope, sl);
                    loops.push_back(loop);
                    name.indices.back().push_back({nullptr, variable});
                    if (m.slice && position.empty())
                        conditions.push_back(
                            operation(d, CO::Inside, sir::u2(1),
                                      {loopRow(variable), m.slice->first, m.slice->second}));
                    position.push_back({number, variable.type, {}});
                }
                if (sir::isContainer(name.type))
                    name.type = design.typeEntry(name.type.detail).value;
                return placeRow(name, RowKind::Element, scope);
            };
            std::vector<LoopVariable> before, after;
            const auto left = memberValue(members[j], before);
            const auto right = memberValue(members[i], after);
            if (i == j) conditions.push_back(precedesRow(before, after, sl));
            const Row ne = operation(d, CO::Ne, sir::u2(1), {left, right});
            items.push_back({underGuards(d, ne, conditions), false, 0, std::move(loops)});
        }
    }
}

// Whether one position in an array is before another, the first index first.
Row Lowerer::precedesRow(std::span<const LoopVariable> before, std::span<const LoopVariable> after,
                         slang::SourceLocation sl) {
    auto& d = rows_;
    const auto bit = sir::u2(1);
    Row result{sir::kNone};
    for (std::size_t k = before.size(); k-- > 0;) {
        const auto left = loopRow(before[k]), right = loopRow(after[k]);
        const auto less = before[k].type.kind == sir::TypeKind::String
                              ? stringOrderRow(left, right, sl)
                              : operation(d, CO::Lt, bit, {left, right});
        if (result == sir::kNone) {
            result = less;
            continue;
        }
        const auto same = operation(d, CO::Eq, bit, {left, right});
        result =
            operation(d, CO::BoolOr, bit, {less, operation(d, CO::BoolAnd, bit, {same, result})});
    }
    return result;
}

// The indices that a slice takes: as written, or from a base and a width.
std::pair<Row, Row> Lowerer::sliceRows(const ast::RangeSelectExpression& slice,
                                       ConstraintScope& scope, slang::SourceLocation sl) {
    const auto type = sir::s2(32);
    const auto constant = [&](std::int64_t value) {
        return constantRow(type, static_cast<std::uint64_t>(value));
    };
    const auto left = constInt(slice.left()), right = constInt(slice.right());
    if (slice.getSelectionKind() == ast::RangeSelectionKind::Simple) {
        if (!left || !right) constraintUnsupported(sl, "this uniqueness array slice");
        const auto [low, high] = std::minmax(*left, *right);
        return {constant(low), constant(high)};
    }
    if (!right || readsRandom(slice.left(), scope))
        constraintUnsupported(sl, "this uniqueness array slice");
    const bool up = slice.getSelectionKind() == ast::RangeSelectionKind::IndexedUp;
    const auto base =
        left ? constant(*left) : convertRow(rows_, constraintRow(slice.left(), scope), type);
    const auto other = operation(rows_, up ? CO::Add : CO::Sub, type, {base, constant(*right - 1)});
    return up ? std::pair{base, other} : std::pair{other, base};
}

// --- Domains (18.3) -------------------------------------------------------------

// The named values of a variable of an enumeration type, or of each element of
// an array of them, whose indices are the loop variables of the row.
Row Lowerer::fieldDomain(sir::ClassFieldId field, const ast::Type& type, slang::SourceLocation sl) {
    std::vector<sir::ArrayDim> dims;
    const auto* element = &arrayElement(type, dims).getCanonicalType();
    if (element->isUnpackedArray()) element = &element->getArrayElementType()->getCanonicalType();
    if (!element->isEnum()) return Row{sir::kNone};
    const auto& declared = classField(design_, field);
    const auto rank = rankOf(design_, declared);
    if (!rank) return Row{sir::kNone};
    ConstraintName name;
    name.path = {field};
    name.indices.resize(1);
    for (std::uint32_t k = 0; k < *rank; ++k)
        name.indices.back().push_back(
            {nullptr, {k, keyOf(design_, declared).value_or(sir::s2(32)), {}}});
    name.type = sir::isContainer(declared.type) ? design_.typeEntry(declared.type.detail).value
                                                : declared.type;
    ConstraintScope none;
    return enumDomain(*element, placeRow(name, RowKind::Random, none), sl);
}

}  // namespace kirimasim::front
