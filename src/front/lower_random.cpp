// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of constrained randomization (RANDOMIZE_SPEC.md; SIR_SPEC.md
// 5.11): the rand flags of class fields, each class's constraint set and
// its hidden mode fields, and the mode methods of variables and blocks.

#include <algorithm>
#include <bit>
#include <iterator>
#include <string>
#include <tuple>

#include "kirimasim/sir/constraints.h"
#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/SystemSubroutine.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/syntax/AllSyntax.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;

namespace {
bool sequenceArray(const ast::Type& type) {
    const auto& base = type.getCanonicalType();
    return base.kind == ast::SymbolKind::FixedSizeUnpackedArrayType ||
           base.kind == ast::SymbolKind::DynamicArrayType || base.isQueue();
}
// Only reads that can be invalid need a presence bit. Check inner reads
// before evaluating the object or selector that uses their result.
std::vector<const ast::Expression*> checkedAccesses(const ast::Expression& expr) {
    std::vector<const ast::Expression*> checks;
    auto visitor = ast::makeVisitor(
        [&](auto& self, const ast::MemberAccessExpression& access) {
            self.visitDefault(access);
            const auto* property = access.member.as_if<ast::ClassPropertySymbol>();
            if (property && property->lifetime != ast::VariableLifetime::Static)
                checks.push_back(&access);
        },
        [&](auto& self, const ast::ElementSelectExpression& select) {
            self.visitDefault(select);
            if (sequenceArray(*select.value().type) || select.value().type->isIntegral())
                checks.push_back(&select);
        });
    expr.visit(visitor);
    return checks;
}
}  // namespace

void Lowerer::reportConstraintUnsupported(slang::SourceLocation sl, std::string_view what) {
    report(sl, what, "kirima-constraint-unsupported");
}

void Lowerer::constraintUnsupported(slang::SourceLocation sl, std::string_view what) {
    reportConstraintUnsupported(sl, what);
    throw Unsupported{};
}

std::string_view Lowerer::randomLimit(const ast::ClassPropertySymbol& property) {
    const auto& type = property.getType().getCanonicalType();
    if (property.randMode == ast::RandMode::RandC &&
        (!type.isIntegral() || type.getBitWidth() > 16))
        return "randc variable outside the scalar sixteen-bit limit";
    const bool array = sequenceArray(type);
    const auto& value = array ? type.getArrayElementType()->getCanonicalType() : type;
    if ((!value.isIntegral() && !value.isClass()) || (array && value.isEnum()))
        return "rand variable of this type in randomization";
    if (value.isIntegral() && value.getBitWidth() > 64) return "rand variable wider than 64 bits";
    return {};
}

bool Lowerer::randomProperty(const ast::ClassPropertySymbol& property, sir::ClassId owner) {
    const auto limit = randomLimit(property);
    if (!limit.empty()) noteRandomUnsupported(owner, property.location, std::string(limit));
    return limit.empty();
}

void Lowerer::noteRandomUnsupported(sir::ClassId owner, slang::SourceLocation sl,
                                    std::string what) {
    randomUnsupported_[owner.index()].emplace_back(sl, std::move(what));
}

namespace {
/// Whether a handle is reached from the object through rand handles only,
/// as declared: `this`, or rand class properties (18.4).
bool declaredRandomHandle(const ast::Expression& e) {
    switch (e.kind) {
        case ast::ExpressionKind::NamedValue: {
            const ast::Symbol& s = e.as<ast::NamedValueExpression>().symbol;
            if (const auto* p = s.as_if<ast::ClassPropertySymbol>())
                return p->randMode != ast::RandMode::None;
            return s.kind == ast::SymbolKind::Variable &&
                   s.as<ast::VariableSymbol>().flags.has(ast::VariableFlags::CompilerGenerated);
        }
        case ast::ExpressionKind::MemberAccess: {
            const auto& m = e.as<ast::MemberAccessExpression>();
            const auto* p = m.member.as_if<ast::ClassPropertySymbol>();
            return p != nullptr && p->randMode != ast::RandMode::None &&
                   declaredRandomHandle(m.value());
        }
        case ast::ExpressionKind::ElementSelect:
            return declaredRandomHandle(e.as<ast::ElementSelectExpression>().value());
        default: return false;
    }
}

/// Whether a constraint expression reads a random variable of its class as
/// declared, of any type: a rand or randc property that is no handle, read
/// directly or through rand handles only (18.4, 18.5.13.1). What kirimasim
/// does not randomize yet is reported where it is lowered.
bool readsDeclaredRandom(const ast::Expression& e) {
    bool found = false;
    const auto random = [](const ast::Symbol& s) {
        const auto* p = s.as_if<ast::ClassPropertySymbol>();
        return p != nullptr && p->randMode != ast::RandMode::None && !p->getType().isClass();
    };
    auto visitor = ast::makeVisitor(
        [&](auto& v, const ast::NamedValueExpression& n) {
            found = found || random(n.symbol);
            v.visitDefault(n);
        },
        [&](auto& v, const ast::MemberAccessExpression& m) {
            if (!m.value().type->isClass()) {
                v.visitDefault(m);
                return;
            }
            // A member of an object: random when the handle is reached
            // through rand handles; the handle itself is no value read.
            found = found || (random(m.member) && declaredRandomHandle(m.value()));
        });
    e.visit(visitor);
    return found;
}

/// The first `dist` that is only a part of a constraint expression, or null.
const ast::Expression* nestedDistribution(const ast::Expression& e) {
    const ast::Expression* found = nullptr;
    auto visitor = ast::makeVisitor([&](auto& v, const ast::DistExpression& dist) {
        if (&dist != &e && found == nullptr) found = &dist;
        v.visitDefault(dist);
    });
    e.visit(visitor);
    return found;
}
}  // namespace

void Lowerer::checkConstraint(const ast::Constraint& c) {
    switch (c.kind) {
        case ast::ConstraintKind::List:
            for (const auto* child : c.as<ast::ConstraintList>().list)
                checkConstraint(*child);
            return;
        case ast::ConstraintKind::Expression: {
            const auto& ec = c.as<ast::ExpressionConstraint>();
            if (ec.isSoft && !readsDeclaredRandom(ec.expr))
                constraintError(ec.expr.sourceRange.start(),
                                "a soft constraint must constrain a random variable, and this one "
                                "reads none (IEEE 1800-2023 18.5.13.1)");
            if (const auto* nested = nestedDistribution(ec.expr))
                constraintError(nested->sourceRange.start(),
                                "a dist is a whole constraint expression and no operand of "
                                "another one (IEEE 1800-2023 18.5.3, A.1.10)");
            return;
        }
        case ast::ConstraintKind::Implication:
            checkConstraint(c.as<ast::ImplicationConstraint>().body);
            return;
        case ast::ConstraintKind::Conditional: {
            const auto& cc = c.as<ast::ConditionalConstraint>();
            checkConstraint(cc.ifBody);
            if (cc.elseBody != nullptr) checkConstraint(*cc.elseBody);
            return;
        }
        case ast::ConstraintKind::Foreach:
            checkConstraint(c.as<ast::ForeachConstraint>().body);
            return;
        case ast::ConstraintKind::SolveBefore: {
            // The list holds constraint primaries, names of random
            // variables (A.1.10); slang sees through parentheses.
            if (c.syntax == nullptr ||
                c.syntax->kind != slang::syntax::SyntaxKind::SolveBeforeConstraint)
                return;
            const auto& syntax = c.syntax->as<slang::syntax::SolveBeforeConstraintSyntax>();
            for (const auto* list : {&syntax.beforeExpr, &syntax.afterExpr})
                for (const auto* item : *list)
                    if (item->kind == slang::syntax::SyntaxKind::ParenthesizedExpression)
                        constraintError(item->sourceRange().start(),
                                        "a solve before list names random variables, which are "
                                        "not written in parentheses (IEEE 1800-2023 18.5.9)");
            const auto& orders = c.as<ast::SolveBeforeConstraint>();
            for (const auto& list : {orders.solve, orders.after})
                for (const auto* variable : list)
                    if (!variable->bad() && !variable->type->isIntegral() &&
                        !variable->type->isFloating())
                        constraintError(variable->sourceRange.start(),
                                        "a solve before list names integral and real variables, "
                                        "and this one has type '" +
                                            variable->type->toString() +
                                            "' (IEEE 1800-2023 18.5.9)");
            return;
        }
        default: return;
    }
}

namespace {
/// What an item of a `solve ... before` list names (18.5.9): a variable,
/// through the handles that lead to it from the object, or an array for its
/// size, as no list names a whole array. None for the other expressions,
/// which are reported where the constraint is lowered.
using OrderedName = std::vector<const ast::Symbol*>;
std::optional<OrderedName> orderedName(const ast::Expression& e) {
    if (const auto* call = e.as_if<ast::CallExpression>()) {
        if (!call->isSystemCall() || call->getSubroutineName() != "size" ||
            call->arguments().empty())
            return {};
        return orderedName(*call->arguments()[0]);
    }
    if (const auto* name = e.as_if<ast::NamedValueExpression>()) {
        const auto* variable = name->symbol.as_if<ast::VariableSymbol>();
        const bool object =
            variable != nullptr && variable->flags.has(ast::VariableFlags::CompilerGenerated);
        return object ? OrderedName{} : OrderedName{&name->symbol};
    }
    if (const auto* member = e.as_if<ast::MemberAccessExpression>()) {
        auto name = orderedName(member->value());
        if (name) name->push_back(&member->member);
        return name;
    }
    return {};
}
void collectOrders(const ast::Constraint& c, std::vector<const ast::SolveBeforeConstraint*>& out) {
    if (const auto* list = c.as_if<ast::ConstraintList>())
        for (const auto* child : list->list)
            collectOrders(*child, out);
    else if (const auto* order = c.as_if<ast::SolveBeforeConstraint>())
        out.push_back(order);
}
}  // namespace

void Lowerer::checkOrdering(std::span<const ast::Constraint* const> constraints) {
    std::vector<const ast::SolveBeforeConstraint*> orders;
    for (const auto* c : constraints)
        collectOrders(*c, orders);
    std::map<OrderedName, std::uint32_t> names;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;
    for (const auto* order : orders) {
        for (const auto* first : order->solve)
            for (const auto* after : order->after) {
                const auto from = orderedName(*first), to = orderedName(*after);
                if (!from || !to) continue;
                const auto number = [&](const OrderedName& name) {
                    return names.try_emplace(name, names.size()).first->second;
                };
                edges.emplace_back(number(*from), number(*to));
            }
        if (sir::validConstraintOrdering(names.size(), edges)) continue;
        // At the ordering that closes the circle.
        constraintError(order->syntax != nullptr ? order->syntax->sourceRange().start()
                                                 : slang::SourceLocation{},
                        "circular solve-before ordering");
        return;
    }
}

void Lowerer::checkOrdering(const ast::ClassType& type) {
    // The blocks of an object of the class: one of a derived class takes the
    // place of the base's of the same name (18.5.2). Those of the base come
    // first, so the class that closes a circle is where it is reported.
    std::set<std::string_view> hidden;
    std::vector<const ast::Constraint*> constraints;
    for (const auto* c = &type; c != nullptr;) {
        std::vector<const ast::Constraint*> own;
        for (const auto& block : c->membersOfType<ast::ConstraintBlockSymbol>())
            if (hidden.insert(block.name).second &&
                !block.flags.has(ast::ConstraintBlockFlags::Pure))
                own.push_back(&block.getConstraints());
        constraints.insert(constraints.begin(), own.begin(), own.end());
        const auto* base = c->getBaseClass();
        c = base != nullptr ? base->getCanonicalType().as_if<ast::ClassType>() : nullptr;
    }
    checkOrdering(constraints);
}

void Lowerer::constraintError(slang::SourceLocation sl, std::string_view what) {
    if (reported_.emplace(sl.buffer().getId(), sl.offset(), std::string(what)).second)
        reportError(sl, what);
}

void Lowerer::declareRandomization(const ast::ClassType& type, sir::ClassId id) {
    std::vector<std::uint32_t> variables;
    {
        const auto& fields = design_.classes[id.index()].fields;
        for (std::uint32_t f = 0; f < fields.size(); ++f)
            if (fields[f].random) variables.push_back(f);
    }
    std::vector<const ast::ConstraintBlockSymbol*> blocks;
    for (const auto& member : type.members()) {
        if (member.kind != ast::SymbolKind::ConstraintBlock) continue;
        const auto& block = member.as<ast::ConstraintBlockSymbol>();
        // Checked whether or not the class is randomized (RANDOMIZE_SPEC.md,
        // "Checks of a class's constraint blocks").
        if (!block.flags.has(ast::ConstraintBlockFlags::Pure))
            checkConstraint(block.getConstraints());
        blocks.push_back(&block);
    }
    if (!blocks.empty()) checkOrdering(type);
    if (variables.empty() && blocks.empty()) return;
    // The modes of 18.8 and 18.9 are state of each object: one bit per
    // random variable and per block the class declares, in declaration
    // order, all ones when the object is made (SIR_SPEC.md 5.11).
    auto& cls = design_.classes[id.index()];
    sir::ConstraintSet set;
    set.owner = id;
    set.base = cls.base != sir::kNone ? design_.classes[cls.base.index()].constraints
                                      : sir::ConstraintSetId{sir::kNone};
    set.variables = variables;
    for (const auto& member : type.members()) {
        if (member.kind != ast::SymbolKind::ClassProperty) continue;
        const auto& property = member.as<ast::ClassPropertySymbol>();
        if (property.randMode != ast::RandMode::RandC) continue;
        const auto field = classFields_.find(&property);
        if (field == classFields_.end() || field->second.declaring != id) continue;
        const auto found = std::find(variables.begin(), variables.end(), field->second.index);
        if (found == variables.end()) continue;
        if (set.cycleStorage.empty()) set.cycleStorage.resize(variables.size(), sir::kNone);
        set.cycleStorage[static_cast<std::size_t>(found - variables.begin())] =
            static_cast<std::uint32_t>(cls.fields.size());
        const auto suffix = std::to_string(field->second.index);
        // The history of more than eight bits is made at the first draw.
        const auto width = cls.fields[field->second.index].type.width;
        const auto history =
            width <= 8 ? sir::u2(512) : queueOf(sir::u2(2U << width), property.location);
        cls.fields.push_back({"$randc." + suffix, history, {}, sir::kNone});
        cls.fields.push_back(
            {"$randc.constraints." + suffix, sir::Type{sir::TypeKind::String, 0}, {}, sir::kNone});
    }
    const auto bits = [](std::size_t n) {
        return sir::u2(static_cast<std::uint32_t>(std::max<std::size_t>(n, 1)));
    };
    set.randModeField = static_cast<std::uint32_t>(cls.fields.size());
    cls.fields.push_back({"$rand_mode", bits(variables.size()), {}, sir::kNone, false, true});
    set.constraintModeField = static_cast<std::uint32_t>(cls.fields.size());
    cls.fields.push_back({"$constraint_mode", bits(blocks.size()), {}, sir::kNone, false, true});
    for (std::uint32_t b = 0; b < blocks.size(); ++b) {
        sir::ConstraintBlock block{std::string(blocks[b]->name), b, {}};
        if (blocks[b]->flags.has(ast::ConstraintBlockFlags::Static)) {
            // One mode for all objects of the class (18.5.10).
            block.offSlot = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
            design_.slots.push_back(
                {type.getHierarchicalPath() + "." + block.name + ".$off", sir::u2(1)});
            design_.slot(block.offSlot).instance = declaringInstance(type).value_or(instance_);
        }
        set.blocks.push_back(std::move(block));
        constraintBlocks_[blocks[b]] = {id, b};
    }
    cls.constraints =
        sir::ConstraintSetId{static_cast<std::uint32_t>(design_.constraintSets.size())};
    design_.constraintSets.push_back(std::move(set));
}

void Lowerer::initializeModes(sir::ClassId id, slang::SourceLocation sl) {
    const auto setId = design_.classes[id.index()].constraints;
    if (setId == sir::kNone) return;
    const auto& set = design_.constraintSets[setId.index()];
    for (const auto field : {set.randModeField, set.constraintModeField}) {
        const auto type = design_.classes[id.index()].fields[field].type;
        const auto ones = emit(Op::Not, type, {constant(type, 0).op}, sl);
        emitVoid(Op::ObjectInit, {Operand::classField({id, field}), ones.op}, sl);
    }
}

/// The declaration a block overrides, followed to the first one of its name
/// in the class chain: a block hidden by one of the same name in a derived
/// class (18.5.2) shares the mode of the one it hides, so that the mode of
/// obj.c is the same through a handle of any class of the chain.
const ast::ConstraintBlockSymbol& firstDeclaration(const ast::ConstraintBlockSymbol& block) {
    const ast::ConstraintBlockSymbol* first = &block;
    const auto* scope = block.getParentScope();
    const auto* owner = scope ? &scope->asSymbol() : nullptr;
    const ast::Type* base = owner && owner->kind == ast::SymbolKind::ClassType
                                ? owner->as<ast::ClassType>().getBaseClass()
                                : nullptr;
    while (base != nullptr && base->getCanonicalType().isClass()) {
        const auto& cls = base->getCanonicalType().as<ast::ClassType>();
        const auto* found = cls.find(block.name);
        if (found == nullptr || found->kind != ast::SymbolKind::ConstraintBlock) break;
        first = &found->as<ast::ConstraintBlockSymbol>();
        const auto* parent = first->getParentScope();
        base = parent && parent->asSymbol().kind == ast::SymbolKind::ClassType
                   ? parent->asSymbol().as<ast::ClassType>().getBaseClass()
                   : nullptr;
    }
    return *first;
}

std::optional<Val> Lowerer::lowerModeMethod(const ast::CallExpression& call,
                                            slang::SourceLocation sl) {
    if (!call.isSystemCall()) return {};
    const auto name = call.getSubroutineName();
    const bool variable = name == "rand_mode";
    if (!variable && name != "constraint_mode") return {};
    const auto args = call.arguments();
    if (args.empty() || args.size() > 2) return {};
    // The subject: a rand property or a constraint block, of `this` or of
    // the object an expression gives.
    const ast::Expression& subject = *args[0];
    const ast::Symbol* symbol = nullptr;
    const ast::Expression* object = nullptr;
    if (subject.kind == ast::ExpressionKind::MemberAccess) {
        const auto& access = subject.as<ast::MemberAccessExpression>();
        symbol = &access.member;
        object = &access.value();
    } else if (subject.kind == ast::ExpressionKind::ArbitrarySymbol) {
        symbol = subject.as<ast::ArbitrarySymbolExpression>().symbol;
    } else {
        symbol = namedSymbol(subject);
    }
    sir::ClassId owner{sir::kNone};
    std::uint32_t bit = 0;
    if (variable) {
        if (symbol == nullptr || symbol->kind != ast::SymbolKind::ClassProperty)
            constraintUnsupported(sl, "rand_mode of an element of a random variable");
        const auto& property = symbol->as<ast::ClassPropertySymbol>();
        constexpr std::string_view outside = "rand_mode of a variable outside the first slice";
        const auto found = classFields_.find(&property);
        if (found == classFields_.end() || property.lifetime == ast::VariableLifetime::Static)
            constraintUnsupported(sl, outside);
        owner = found->second.declaring;
        const auto setId = design_.classes[owner.index()].constraints;
        if (setId == sir::kNone) constraintUnsupported(sl, outside);
        const auto& vars = design_.constraintSets[setId.index()].variables;
        const auto at = std::find(vars.begin(), vars.end(), found->second.index);
        if (at == vars.end()) constraintUnsupported(sl, outside);
        bit = static_cast<std::uint32_t>(at - vars.begin());
    } else {
        if (symbol == nullptr || symbol->kind != ast::SymbolKind::ConstraintBlock)
            unsupported(sl, "constraint_mode of this expression");
        const auto found =
            constraintBlocks_.find(&firstDeclaration(symbol->as<ast::ConstraintBlockSymbol>()));
        if (found == constraintBlocks_.end())
            unsupported(sl, "constraint_mode of this constraint block");
        std::tie(owner, bit) = found->second;
    }
    const auto& set = design_.constraintSets[design_.classes[owner.index()].constraints.index()];
    // The argument is converted as the bit argument of the object's method
    // rand_mode(bit on_off) is (18.8), its least significant bit.
    const auto given = [&] { return coerce(lowerExpr(*args[1]), sir::u2(1), sl); };
    if (!variable && set.blocks[bit].offSlot != sir::kNone) {
        const auto off = set.blocks[bit].offSlot;
        if (object != nullptr) (void)lowerClassReference(*object);
        const auto inverted = [&](const Val& value) {
            return emit(Op::Not, sir::u2(1), {value.op}, sl);
        };
        if (args.size() == 1)
            return coerce(inverted(emit(Op::Load, sir::u2(1), {Operand::slot(off)}, sl)),
                          typeOf(*call.type, sl), sl);
        const auto on = given();
        noteWrite({off, 0, 0, 0, 0});
        emitVoid(Op::Store, {Operand::slot(off), inverted(on).op}, sl);
        return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
    }
    const sir::ClassFieldId field{owner, variable ? set.randModeField : set.constraintModeField};
    const auto type = design_.classes[owner.index()].fields[field.index].type;
    const auto receiver = object ? lowerClassReference(*object) : classReceiver(sl);
    const auto modes = emit(Op::ObjectRead, type, {Operand::classField(field), receiver.op}, sl);
    if (args.size() == 1) {
        // The query gives 1 for an active variable or block, else 0 (int).
        const auto active =
            emit(Op::Partsel, sir::u2(1), {modes.op, constant(sir::u2(32), bit).op}, sl);
        return coerce(active, typeOf(*call.type, sl), sl);
    }
    const auto on = given();
    std::vector<Operand> parts;
    if (bit + 1 < type.width)
        parts.push_back(emit(Op::Partsel, sir::u2(type.width - bit - 1),
                             {modes.op, constant(sir::u2(32), bit + 1).op}, sl)
                            .op);
    parts.push_back(on.op);
    if (bit > 0)
        parts.push_back(
            emit(Op::Partsel, sir::u2(bit), {modes.op, constant(sir::u2(32), 0).op}, sl).op);
    const auto updated = parts.size() == 1 ? on : emit(Op::Concat, type, std::move(parts), sl);
    emitVoid(Op::ObjectWrite, {Operand::classField(field), receiver.op, updated.op}, sl);
    return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
}

}  // namespace kirimasim::front

namespace kirimasim::front {

namespace {

std::string_view randomMethodName(Lowerer::RandomMethod kind) {
    switch (kind) {
        case Lowerer::RandomMethod::RandModeAll: return "$rand_mode_all";
        case Lowerer::RandomMethod::ConstraintModeAll: return "$constraint_mode_all";
        case Lowerer::RandomMethod::PreRandomize: return "$pre_randomize_all";
        case Lowerer::RandomMethod::PostRandomize: return "$post_randomize_all";
        case Lowerer::RandomMethod::PreRandomizeOwn: return "$pre_randomize_own";
        case Lowerer::RandomMethod::PostRandomizeOwn: return "$post_randomize_own";
        case Lowerer::RandomMethod::CaptureState: return "$randomize_state";
    }
    return "";
}

bool takesMode(Lowerer::RandomMethod kind) {
    return kind == Lowerer::RandomMethod::RandModeAll ||
           kind == Lowerer::RandomMethod::ConstraintModeAll;
}

}  // namespace

sir::VirtualSlotId Lowerer::randomSlot(RandomMethod kind, sir::ClassId of,
                                       slang::SourceLocation sl) {
    sir::ClassId root = of;
    while (design_.classes[root.index()].base != sir::kNone)
        root = design_.classes[root.index()].base;
    // An interface class has no class chain of its own to implement it.
    if (design_.classes[root.index()].interfaceClass)
        constraintUnsupported(sl, "randomization through an interface class handle");
    const std::pair<std::uint8_t, std::uint32_t> key{static_cast<std::uint8_t>(kind), root.index()};
    if (const auto found = randomSlots_.find(key); found != randomSlots_.end())
        return found->second;
    sir::VirtualSlot slot;
    slot.name = std::string(randomMethodName(kind));
    slot.declaring = root;
    slot.kind = sir::SubroutineKind::Function;
    slot.result = sir::voidType();
    if (takesMode(kind)) slot.parameters.push_back({sir::Direction::Input, sir::u2(1), {}});
    const sir::VirtualSlotId id{static_cast<std::uint32_t>(design_.virtualSlots.size())};
    randomSlots_.emplace(key, id);
    randomSlotKinds_.emplace(id.index(), std::make_pair(kind, root));
    virtualMethods_.push_back(nullptr);
    design_.virtualSlots.push_back(std::move(slot));
    // Every class's table covers every slot; the classes of the chain get
    // their implementations now, and classes met later get theirs where
    // the tables are filled (fillVirtualTable).
    for (std::size_t c = 0; c < design_.classes.size(); ++c)
        design_.classes[c].virtualMethods.resize(design_.virtualSlots.size(),
                                                 sir::SubroutineId{sir::kNone});
    for (std::size_t c = 0; c < design_.classes.size(); ++c)
        fillVirtualTable(c, id.index(), id.index() + 1);
    return id;
}

sir::SubroutineId Lowerer::randomMethod(RandomMethod kind, sir::ClassId owner) {
    const std::pair<std::uint8_t, std::uint32_t> key{static_cast<std::uint8_t>(kind),
                                                     owner.index()};
    if (const auto found = randomMethods_.find(key); found != randomMethods_.end())
        return found->second;
    const auto* type = classTypes_[owner.index()];
    const auto at = type->location;
    const auto savedInstance = instance_;
    instance_ = declaringInstance(*type).value_or(instance_);
    sir::Subroutine method;
    method.name = type->getHierarchicalPath() + "." + std::string(randomMethodName(kind));
    method.instance = instance_;
    method.automatic = true;
    method.classOwner = owner;
    method.classRole = sir::ClassRole::Method;
    method.returnType = sir::voidType();
    method.loc = loc(at);
    method.params = {
        {"this", sir::Direction::Input, sir::classType(owner), sir::kNone, sir::FrameVarId{0}}};
    method.frame = {{"this", sir::classType(owner)}};
    if (takesMode(kind)) {
        method.params.push_back(
            {"on_off", sir::Direction::Input, sir::u2(1), sir::kNone, sir::FrameVarId{1}});
        method.frame.push_back({"on_off", sir::u2(1)});
    }
    method.blocks.resize(1);
    const sir::SubroutineId id{static_cast<std::uint32_t>(design_.subroutines.size())};
    design_.subroutines.push_back(std::move(method));
    randomMethods_.emplace(key, id);
    Body saved = std::move(b_);
    const auto* eval = evalSymbol_;
    b_ = {};
    b_.isSub = true;
    b_.sub = id;
    b_.scale = timeScaleOf(*type);
    evalSymbol_ = type;
    try {
        lowerRandomMethodBody(kind, owner, at);
        lowerReturn(nullptr, at);
        finishLexical();
    } catch (...) {
        b_ = std::move(saved);
        evalSymbol_ = eval;
        instance_ = savedInstance;
        throw;
    }
    b_ = std::move(saved);
    evalSymbol_ = eval;
    instance_ = savedInstance;
    return id;
}

const ast::SubroutineSymbol* Lowerer::nearestHook(const ast::ClassType& type,
                                                  std::string_view name) {
    for (const ast::Type* c = &type; c != nullptr;) {
        const auto& owner = c->getCanonicalType().as<ast::ClassType>();
        if (const auto* hook = owner.find(name);
            hook != nullptr && hook->kind == ast::SymbolKind::Subroutine &&
            !hook->as<ast::SubroutineSymbol>().flags.has(ast::MethodFlags::BuiltIn))
            return &hook->as<ast::SubroutineSymbol>();
        c = owner.getBaseClass();
    }
    return nullptr;
}

bool Lowerer::isHookPlaceholder(const ast::SubroutineSymbol& sym) {
    const auto* owner = sym.getParentScope();
    return sym.flags.has(ast::MethodFlags::BuiltIn) && owner != nullptr &&
           owner->asSymbol().kind == ast::SymbolKind::ClassType &&
           (sym.name == "pre_randomize" || sym.name == "post_randomize");
}

const ast::SubroutineSymbol* Lowerer::calledMethod(const ast::SubroutineSymbol* sym) {
    if (!isHookPlaceholder(*sym)) return sym;
    const auto& owner = sym->getParentScope()->asSymbol().as<ast::ClassType>();
    const auto* hook = nearestHook(owner, sym->name);
    return hook != nullptr ? hook : sym;
}

void Lowerer::callRandomMethod(RandomMethod kind, const Val& receiver, std::vector<Operand> actuals,
                               slang::SourceLocation sl) {
    const auto slot = randomSlot(kind, receiver.type.object, sl);
    virtualCalls_.push_back(
        {b_.isSub ? sir::Owner::of(b_.sub) : sir::Owner::of(b_.proc), slot, false});
    std::vector<Operand> ops{Operand::virtualSlot(slot), receiver.op};
    ops.insert(ops.end(), actuals.begin(), actuals.end());
    emitVoid(Op::ObjectCall, std::move(ops), sl);
}

Type Lowerer::randomElement(sir::ClassFieldId id) const {
    const auto& type = design_.classes[id.declaring.index()].fields[id.index].type;
    return type.kind == sir::TypeKind::Queue || type.kind == sir::TypeKind::DynArray
               ? design_.types[type.detail.index()].value
               : type;
}

void Lowerer::callObjects(RandomMethod kind, sir::ClassFieldId field,
                          slang::function_ref<Val()> object, slang::SourceLocation sl) {
    const auto member = design_.classes[field.declaring.index()].fields[field.index];
    const bool dynamic =
        member.type.kind == sir::TypeKind::Queue || member.type.kind == sir::TypeKind::DynArray;
    const auto handleType = randomElement(field);
    const auto callPresent = [&](const Val& handle) {
        const auto present = emit(Op::Ne, sir::u2(1), {handle.op, constant(handleType, 0).op}, sl);
        const auto call = newBlock(), next = newBlock();
        terminate(Op::BrIf, {present.op, Operand::block(call), Operand::block(next)}, sl);
        setBlock(call);
        callRandomMethod(kind, handle, {}, sl);
        jump(next, sl);
        setBlock(next);
    };
    const auto fieldId = Operand::classField(field);
    if (dynamic) {
        const auto array = emit(Op::ObjectRead, member.type, {fieldId, object().op}, sl);
        const auto count = emit(Op::ContainerSize, sir::u2(64), {array.op}, sl);
        countUp(
            constant(sir::u2(64), 0), count,
            [&](const Val& pos) {
                callPresent(emit(Op::ContainerRead, handleType, {array.op, pos.op}, sl));
            },
            sl);
    } else if (!member.dims.empty()) {
        const auto dim = member.dims.front();
        const auto count = static_cast<std::uint64_t>(std::int64_t{std::max(dim.left, dim.right)} -
                                                      std::min(dim.left, dim.right)) +
                           1;
        countUp(
            constant(sir::u2(64), 0), constant(sir::u2(64), count),
            [&](const Val& pos) {
                const auto index =
                    emit(dim.left <= dim.right ? Op::Add : Op::Sub, sir::s2(64),
                         {constant(sir::s2(64), static_cast<std::uint64_t>(dim.left)).op,
                          coerce(pos, sir::s2(64), sl).op},
                         sl);
                callPresent(emit(Op::ObjectRead, handleType, {fieldId, object().op, index.op}, sl));
            },
            sl);
    } else {
        callPresent(emit(Op::ObjectRead, handleType, {fieldId, object().op}, sl));
    }
}

void Lowerer::lowerRandomMethodBody(RandomMethod kind, sir::ClassId owner,
                                    slang::SourceLocation sl) {
    const auto self = [&] {
        return emit(Op::Fload, sir::classType(owner), {Operand::frame(sir::FrameVarId{0})}, sl);
    };
    // The classes of the chain, the owner first.
    std::vector<sir::ClassId> chain;
    for (sir::ClassId c = owner; c != sir::kNone; c = design_.classes[c.index()].base)
        chain.push_back(c);
    if (takesMode(kind)) {
        // Every mode bit of every class of the chain, of a hidden block's
        // first declaration too (18.8, 18.9).
        const auto on = emit(Op::Fload, sir::u2(1), {Operand::frame(sir::FrameVarId{1})}, sl);
        for (const auto c : chain) {
            const auto setId = design_.classes[c.index()].constraints;
            if (setId == sir::kNone) continue;
            const auto& set = design_.constraintSets[setId.index()];
            const bool random = kind == RandomMethod::RandModeAll;
            if ((random ? set.variables.size() : set.blocks.size()) == 0) continue;
            const auto field = random ? set.randModeField : set.constraintModeField;
            const auto type = design_.classes[c.index()].fields[field].type;
            const auto value =
                type.width == 1
                    ? on
                    : emit(Op::Repl, type, {constant(sir::u2(32), type.width).op, on.op}, sl);
            emitVoid(Op::ObjectWrite, {Operand::classField({c, field}), self().op, value.op}, sl);
            if (random) continue;
            const auto blocks = set.blocks;
            for (const auto& block : blocks) {
                if (block.offSlot == sir::kNone) continue;
                const auto off = emit(Op::Not, sir::u2(1), {on.op}, sl);
                noteWrite({block.offSlot, 0, 0, 0, 0});
                emitVoid(Op::Store, {Operand::slot(block.offSlot), off.op}, sl);
            }
        }
        return;
    }
    // Slang adds a built-in placeholder to each class that omits the hook.
    // For randomize(), the nearest user implementation on the object's
    // class chain runs once (18.6.2). Resolve the two hooks independently.
    const bool pre = kind == RandomMethod::PreRandomize || kind == RandomMethod::PreRandomizeOwn;
    if (kind != RandomMethod::CaptureState && !chain.empty())
        if (const auto* method = nearestHook(*classTypes_[chain.front().index()],
                                             pre ? "pre_randomize" : "post_randomize")) {
            const auto id = subroutineOf(*method, sl);
            callees_.add(b_, id);
            emitVoid(Op::ObjectCallDirect, {Operand::subroutine(id), self().op}, sl);
        }
    // Then those of the objects of the active rand handles that are not null
    // (18.4.1, 18.6.2, 18.8).
    const bool all = kind == RandomMethod::PreRandomize || kind == RandomMethod::PostRandomize;
    for (const auto c : chain) {
        if (!all) break;
        const auto setId = design_.classes[c.index()].constraints;
        if (setId == sir::kNone) continue;
        const auto set = design_.constraintSets[setId.index()];
        for (std::uint32_t k = 0; k < set.variables.size(); ++k) {
            const sir::ClassFieldId field{c, set.variables[k]};
            if (!sir::isClass(randomElement(field))) continue;
            const auto modes =
                emit(Op::ObjectRead, design_.classes[c.index()].fields[set.randModeField].type,
                     {Operand::classField({c, set.randModeField}), self().op}, sl);
            const auto active =
                emit(Op::Partsel, sir::u2(1), {modes.op, constant(sir::u2(32), k).op}, sl);
            const auto enter = newBlock(), done = newBlock();
            terminate(Op::BrIf, {active.op, Operand::block(enter), Operand::block(done)}, sl);
            setBlock(enter);
            callObjects(kind, field, self, sl);
            jump(done, sl);
            setBlock(done);
        }
    }
    if (kind != RandomMethod::PreRandomize && kind != RandomMethod::CaptureState) return;
    // Last, the values of the state the blocks of the chain read, taken
    // after every pre_randomize (18.5.11, 18.6.2; SIR_SPEC.md 5.11).
    for (const auto c : chain) {
        ensureConstraintBlocks(c);
        const auto found = stateFields_.find(c.index());
        if (found == stateFields_.end()) continue;
        const auto states = found->second;  // Lowering may add another class's.
        for (const auto& state : states) {
            if (state.thisVar != nullptr) b_.frameVars[state.thisVar] = sir::FrameVarId{0};
            const auto type = design_.classes[c.index()].fields[state.field].type;
            if (state.loop) {
                captureLoopState(state, c, self(), sl);
                continue;
            }
            const auto [value, valid] = captureCheckedState(*state.expr, state.checks, sl);
            emitVoid(Op::ObjectWrite,
                     {Operand::classField({c, state.field}), self().op, coerce(value, type, sl).op},
                     sl);
            if (state.validField != sir::kNone)
                emitVoid(Op::ObjectWrite,
                         {Operand::classField({c, state.validField}), self().op, valid.op}, sl);
        }
    }
}

std::pair<Val, Val> Lowerer::captureCheckedState(const ast::Expression& expr,
                                                 std::span<const ast::Expression* const> checks,
                                                 slang::SourceLocation sl) {
    const auto bit = sir::u2(1);
    if (checks.empty()) return {lowerExpr(expr), Val{}};
    const auto missing = newBlock(), join = newBlock();
    // Preserve bindings for an enclosing foreach. Each receiver and index is
    // evaluated once, also when more than one access is nested.
    struct RestoreBindings {
        decltype(substitutions_)& bindings;
        decltype(substitutions_) previous;
        ~RestoreBindings() { bindings = std::move(previous); }
    } restore{substitutions_, substitutions_};
    const auto bind = [&](const ast::Expression& term) {
        const auto value = lowerExpr(term);
        substitutions_.insert_or_assign(&term, value);
        return value;
    };
    const auto check = [&](const Val& condition) {
        const auto next = newBlock();
        terminate(Op::BrIf,
                  {coerce(condition, bit, sl).op, Operand::block(next), Operand::block(missing)},
                  sl);
        setBlock(next);
    };
    for (const auto* access : checks) {
        if (access->kind == ast::ExpressionKind::MemberAccess) {
            const auto handle = bind(access->as<ast::MemberAccessExpression>().value());
            check(emit(Op::Ne, bit, {handle.op, constant(handle.type, 0).op}, sl));
            continue;
        }
        const auto& select = access->as<ast::ElementSelectExpression>();
        const auto& array = select.value();
        const auto& type = array.type->getCanonicalType();
        const auto index = bind(select.selector());
        // One extra bit preserves the order of both signed and unsigned
        // selectors, including a negative index of a descending fixed array.
        const auto common = sir::s2(std::max<std::uint32_t>(65, index.type.width + 1));
        const auto position = coerce(index, common, sl);
        if (sir::isFourState(index.type))
            check(compareValues(Op::Ceq, index, coerce(position, index.type, sl), sl));
        if (type.isIntegral() || type.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
            const auto range = type.getFixedRange();
            const auto bound = [&](std::int32_t n) {
                return coerce(constant(sir::s2(32), static_cast<std::uint32_t>(n)), common, sl);
            };
            check(compareValues(Op::Ge, position, bound(std::min(range.left, range.right)), sl));
            check(compareValues(Op::Le, position, bound(std::max(range.left, range.right)), sl));
        } else {
            const auto size = emit(Op::ContainerSize, sir::u2(64), {bind(array).op}, sl);
            check(compareValues(Op::Ge, position, constant(common, 0), sl));
            check(compareValues(Op::Lt, position, coerce(size, common, sl), sl));
        }
    }
    const auto value = lowerExpr(expr);
    const auto saved = blockParam(join, value.type), present = blockParam(join, bit);
    terminate(Op::Br, {Operand::block(join, 2), value.op, constant(bit, 1).op}, sl);
    setBlock(missing);
    terminate(Op::Br, {Operand::block(join, 2), constant(value.type, 0).op, constant(bit, 0).op},
              sl);
    setBlock(join);
    return {saved, present};
}

void Lowerer::captureArguments(const ConstraintScope& scope, const std::optional<Val>& object,
                               std::vector<Operand>& operands, slang::SourceLocation sl) {
    std::vector<std::optional<Operand>> captured(scope.argumentCount);
    for (const auto& argument : scope.arguments) {
        if (argument.kind == ConstraintScope::ArgumentKind::Handle) {
            if (!object)
                constraintUnsupported(argument.expr->sourceRange.start(),
                                      "a handle outside randomize() with");
            // An unrelated class cannot hold the randomized object, and
            // nothing is read. A handle read through a null handle or an
            // invalid index names no object, so it is not the randomized
            // one; the state reads through it then meet the evaluation
            // error themselves (18.5.12).
            const auto type = typeOf(*argument.expr->type, sl);
            if (sir::isClass(type) && sir::isClass(object->type) &&
                !derivesFrom(type.object, object->type.object) &&
                !derivesFrom(object->type.object, type.object)) {
                captured[argument.index] = constant(sir::u2(1), 0).op;
                continue;
            }
            const auto [handle, valid] = captureCheckedState(*argument.expr, argument.checks, sl);
            auto match = compareValues(Op::Eq, handle, *object, sl);
            if (!argument.checks.empty()) match = bitOp(Op::And, valid, match, sl);
            captured[argument.index] = match.op;
            continue;
        }
        const auto [value, valid] = captureCheckedState(*argument.expr, argument.checks, sl);
        captured[argument.index] = coerce(value, typeOf(*argument.expr->type, sl), sl).op;
        if (argument.validIndex != sir::kNone) captured[argument.validIndex] = valid.op;
    }
    for (auto& operand : captured) {
        if (!operand) constraintUnsupported(sl, "a missing randomization argument");
        operands.push_back(std::move(*operand));
    }
}

void Lowerer::captureLoopState(const StateField& state, sir::ClassId c, const Val& object,
                               slang::SourceLocation sl) {
    const auto& array = state.selection ? state.selection->value() : state.loop->arrayRef;
    const auto& arrayType = array.type->getCanonicalType();
    const auto range = arrayType.kind == ast::SymbolKind::FixedSizeUnpackedArrayType
                           ? std::optional{arrayType.getFixedRange()}
                           : std::nullopt;
    const auto indexType = sir::u2(64);
    const auto count = range ? constant(indexType, range->width())
                             : emit(Op::ContainerSize, indexType, {lowerExpr(array).op}, sl);
    const auto emptyQueue = [&](std::uint32_t id) {
        const auto queue = design_.classes[c.index()].fields[id].type;
        const auto field = Operand::classField({c, id});
        emitVoid(Op::ObjectWrite, {field, object.op, constant(queue, 0).op}, sl);
        return emit(Op::ObjectRef, sir::refType(queue.detail), {field, object.op}, sl);
    };
    const auto ref = emptyQueue(state.field);
    const auto valid = state.validField == sir::kNone ? std::optional<Val>{}
                                                      : std::optional{emptyQueue(state.validField)};
    countUp(
        constant(indexType, 0), count,
        [&](const Val& pos) {
            const auto t = sir::s2(64);
            auto actual = coerce(pos, t, sl);
            if (range)
                actual =
                    emit(range->left <= range->right ? Op::Add : Op::Sub, t,
                         {constant(t, static_cast<std::uint64_t>(range->left)).op, actual.op}, sl);
            if (state.selection) {
                const auto& selector = state.selection->selector();
                substitutions_[&selector] = coerce(actual, typeOf(*selector.type, sl), sl);
            } else {
                const auto index = frameVarOf(*state.loop->loopDims.front().loopVar, sl);
                emitVoid(Op::Fstore,
                         {Operand::frame(index), coerce(actual, frameVar(index).type, sl).op}, sl);
            }
            try {
                const auto push = [&](const Val& queue, const Val& value) {
                    emitVoid(Op::QueuePushBack,
                             {Operand::typeRow(queue.type.detail), queue.op, value.op}, sl);
                };
                const auto [value, present] = captureCheckedState(*state.expr, state.checks, sl);
                push(ref, state.matchObject ? compareValues(Op::Eq, value, object, sl) : value);
                if (valid) push(*valid, present);
            } catch (...) {
                if (state.selection) substitutions_.erase(&state.selection->selector());
                throw;
            }
            if (state.selection) substitutions_.erase(&state.selection->selector());
        },
        sl);
}

std::optional<Val> Lowerer::lowerObjectModeMethod(const ast::CallExpression& call,
                                                  const ast::SubroutineSymbol& sym,
                                                  slang::SourceLocation sl) {
    const bool variables = sym.name == "rand_mode";
    if ((!variables && sym.name != "constraint_mode") || call.arguments().size() != 1) return {};
    // Every variable or block of the object, of its own class: the
    // front-made virtual method of the object's class chain (18.8, 18.9).
    const auto receiver =
        call.thisClass() ? lowerClassReference(*call.thisClass()) : classReceiver(sl);
    const auto on = coerce(lowerExpr(*call.arguments()[0]), sir::u2(1), sl);
    callRandomMethod(variables ? RandomMethod::RandModeAll : RandomMethod::ConstraintModeAll,
                     receiver, {on.op}, sl);
    return Val{Operand::temp(sir::TempId{0}), sir::voidType()};
}

}  // namespace kirimasim::front

// --- Constraint expressions (SIR_SPEC.md 5.11) --------------------------------

namespace kirimasim::front {

namespace {

using CO = sir::ConstraintOp;
using Row = sir::ConstraintExprId;
using RowKind = sir::ConstraintExpr::Kind;

Row addRow(sir::Design& d, sir::ConstraintExpr row) {
    const Row id{static_cast<std::uint32_t>(d.constraintExprs.size())};
    d.constraintExprs.push_back(std::move(row));
    return id;
}

sir::Type rowType(const sir::Design& d, Row r) { return d.constraintExprs[r.index()].type; }

Row operation(sir::Design& d, CO op, sir::Type type, std::vector<Row> operands,
              std::uint32_t index = 0) {
    sir::ConstraintExpr row;
    row.kind = RowKind::Operation;
    row.type = type;
    row.op = op;
    row.operands = std::move(operands);
    row.index = index;
    return addRow(d, std::move(row));
}

Row underGuards(sir::Design& d, Row predicate, std::span<const Row> guards) {
    for (auto it = guards.rbegin(); it != guards.rend(); ++it)
        predicate = operation(d, CO::Implies, sir::u2(1), {*it, predicate});
    return predicate;
}

/// A row of another integral type: SystemVerilog's extension by the
/// operand's own signedness, or truncation (11.6, 11.8). Rows never convert
/// implicitly, so every change of width or type is a row of its own.
Row convertRow(sir::Design& d, Row r, sir::Type to) {
    const auto from = rowType(d, r);
    // Rows hold two-state values (18.3), so four-state types are kept only
    // to match the fields they name: a change of that alone is no row.
    if (from.width == to.width && sir::isSigned(from) == sir::isSigned(to)) return r;
    if (from.width < to.width)
        return operation(d, sir::isSigned(from) ? CO::SignExtend : CO::ZeroExtend, to, {r});
    return operation(d, CO::Extract, to, {r}, 0);  // The low bits: truncation or a new type.
}

/// A row that takes the type of the expression around it, as propagate does
/// outside constraints: it takes the sign of that type before it is extended,
/// so that it is sign-extended only when that type is signed (11.8.2).
Row propagateRow(sir::Design& d, Row r, sir::Type to) {
    const auto from = rowType(d, r);
    return convertRow(
        d, convertRow(d, r, integral(sir::isFourState(from), sir::isSigned(to), from.width)), to);
}

/// The row of a conversion that slang has put around an operand or that the
/// source writes.
Row conversionRow(sir::Design& d, Row r, const ast::Expression& e, sir::Type to) {
    return e.as<ast::ConversionExpression>().conversionKind == ast::ConversionKind::Propagated
               ? propagateRow(d, r, to)
               : convertRow(d, r, to);
}

/// The common type of the operands of a comparison or a set membership:
/// the widest width, signed only when every operand is (11.8.1).
sir::Type commonType(const sir::Design& d, const std::vector<Row>& rows) {
    std::uint32_t width = 0;
    bool four = false;
    bool isSigned = true;
    for (const auto r : rows) {
        const auto t = rowType(d, r);
        width = std::max(width, t.width);
        four = four || sir::isFourState(t);
        isSigned = isSigned && sir::isSigned(t);
    }
    return integral(four, isSigned, width);
}

}  // namespace

Row Lowerer::constantRow(sir::Type type, std::uint64_t value) {
    sir::ConstraintExpr row;
    row.kind = RowKind::Constant;
    row.type = type;
    row.constant = constant(type, value).op.asConst();
    return addRow(design_, std::move(row));
}

Row Lowerer::enumDomain(const ast::Type& type, Row variable, slang::SourceLocation sl) {
    const auto& canonical = type.getCanonicalType();
    if (!canonical.isEnum()) return Row{sir::kNone};
    const auto t = rowType(design_, variable);
    std::vector<Row> operands{variable};
    for (const auto& item : canonical.as<ast::EnumType>().values()) {
        sir::ConstraintExpr value;
        value.kind = RowKind::Constant;
        value.type = t;
        value.constant = constantFrom(item.getValue(), t, sl).op.asConst();
        const auto row = addRow(design_, std::move(value));
        operands.push_back(row);
        operands.push_back(row);
    }
    if (operands.size() < 3) return Row{sir::kNone};
    return operation(design_, CO::Inside, sir::u2(1), std::move(operands));
}

std::optional<Lowerer::ConstraintName> Lowerer::constraintName(const ast::Expression& e,
                                                               ConstraintScope& scope) {
    const auto& d = design_;
    if (scope.kind == ConstraintScope::Kind::Variables) {
        const auto* symbol = ownSymbol(e);
        if (symbol == nullptr) return {};
        const auto at = std::find(scope.variables.begin(), scope.variables.end(), symbol);
        if (at == scope.variables.end()) return {};
        ConstraintName name;
        name.variable = static_cast<std::uint32_t>(at - scope.variables.begin());
        name.random = true;
        name.type = typeOf(*e.type, e.sourceRange.start());
        return name;
    }
    if (e.kind == ast::ExpressionKind::NamedValue) {
        const auto& symbol = e.as<ast::NamedValueExpression>().symbol;
        if (&symbol == scope.thisVar) {
            ConstraintName name;  // The randomized object itself.
            name.type = sir::classType(scope.owner);
            return name;
        }
        if (symbol.kind != ast::SymbolKind::ClassProperty || !scope.implicitThis) return {};
        const auto& property = symbol.as<ast::ClassPropertySymbol>();
        if (property.lifetime == ast::VariableLifetime::Static) return {};
        const auto found = classFields_.find(&property);
        if (found == classFields_.end()) return {};
        const auto& field = d.classes[found->second.declaring.index()].fields[found->second.index];
        if (field.dims.size() > 1) return {};
        ConstraintName name;
        name.path = {found->second};
        name.random = field.random || namedRandom(property, scope);
        name.type = field.type;
        return name;
    }
    if (e.kind != ast::ExpressionKind::MemberAccess) return {};
    const auto& access = e.as<ast::MemberAccessExpression>();
    if (access.member.kind != ast::SymbolKind::ClassProperty) return {};
    const auto& property = access.member.as<ast::ClassPropertySymbol>();
    if (property.lifetime == ast::VariableLifetime::Static) return {};
    const auto found = classFields_.find(&property);
    if (found == classFields_.end()) return {};
    const auto& field = d.classes[found->second.declaring.index()].fields[found->second.index];
    if (field.dims.size() > 1) return {};
    const auto random = field.random || namedRandom(property, scope);
    const auto type = field.type;
    auto base = constraintName(access.value(), scope);
    if (base && !base->variable && !base->handleMatch && sir::isClass(base->type) &&
        (base->path.empty() || base->random)) {
        // The object itself or its syntactic rand handles: the remaining path
        // belongs to the object (18.4.1). A conditional handle is not followed:
        // the next member access has its own base handle to compare (18.7).
        base->path.push_back(found->second);
        // A name of the call is the object's own property.
        base->random = field.random || (base->path.size() == 1 && random);
        base->type = type;
        return base;
    }
    if (scope.kind != ConstraintScope::Kind::Inline || !scope.object ||
        !access.value().type->isClass())
        return {};
    const auto match = constraintHandleMatch(access.value(), scope);
    if (!match) return {};
    ConstraintName name;
    name.path = {found->second};
    name.random = random;
    name.type = type;
    name.handleMatch = match;
    return name;
}

std::optional<Row> Lowerer::constraintHandleMatch(const ast::Expression& handle,
                                                  ConstraintScope& scope) {
    const auto entry =
        std::find_if(scope.handleMatches.begin(), scope.handleMatches.end(),
                     [&](const auto& match) { return match.first->isEquivalentTo(handle); });
    if (entry != scope.handleMatches.end()) return entry->second;

    // Compare at the start of the call, where state values are taken (18.7,
    // 18.5.11). If the receiver uses a foreach index, capture a match for each
    // iteration using the same indexing as an ordinary state value.
    const auto bit = sir::u2(1);
    const auto loop = loopRead(handle, scope);
    Row match;
    if (loop) {
        // An unrelated class cannot alias the randomized object. Its properties
        // already have a per-iteration state capture.
        const auto handleClass = classOf(*handle.type);
        if (!derivesFrom(handleClass, scope.owner) && !derivesFrom(scope.owner, handleClass))
            return {};
        match = stateFieldRow(handle, scope, bit, loop, true);
    } else {
        const auto index = scope.argumentCount++;
        scope.arguments.push_back({&handle, checkedAccesses(handle),
                                   ConstraintScope::ArgumentKind::Handle, index, sir::kNone});
        sir::ConstraintExpr flag;
        flag.kind = RowKind::Argument;
        flag.type = bit;
        flag.index = index;
        match = addRow(design_, std::move(flag));
    }
    scope.handleMatches.emplace_back(&handle, match);
    return match;
}

std::optional<std::uint32_t> Lowerer::loopRead(const ast::Expression& e,
                                               const ConstraintScope& scope) {
    std::optional<std::uint32_t> result;
    auto visitor = ast::makeVisitor([&](auto&, const ast::NamedValueExpression& name) {
        for (std::uint32_t k = 0; k < scope.loops.size(); ++k)
            if (scope.loops[k]->loopDims.front().loopVar == &name.symbol) result = k;
    });
    e.visit(visitor);
    return result;
}

bool Lowerer::readsRandom(const ast::Expression& e, ConstraintScope& scope) {
    bool found = false;
    auto visitor = ast::makeVisitor([&](auto& self, const auto& node) {
        using T = std::remove_cvref_t<decltype(node)>;
        if constexpr (std::is_base_of_v<ast::Expression, T>) {
            if (found) return;
            if (const auto name = constraintName(node, scope);
                name && (name->handleMatch || name->random) &&
                (sir::isIntegral(name->type) || node.type->isUnpackedArray())) {
                found = true;
                return;
            }
        }
        self.visitDefault(node);
    });
    e.visit(visitor);
    return found;
}

Row Lowerer::stateRow(const ast::Expression& e, ConstraintScope& scope) {
    // A value that reads no random variable is taken when randomize()
    // starts, after pre_randomize (18.5.11, 18.6.2): a constant, a field of
    // the object tree, or the value of the expression computed then.
    const auto sl = e.sourceRange.start();
    const auto type = typeOf(*e.type, sl);
    if (!sir::isIntegral(type) || type.width == 0)
        constraintUnsupported(sl, "a value of this type in a constraint");
    if (type.width > 64) constraintUnsupported(sl, "a value wider than 64 bits in a constraint");
    // A conversion of a value of the state is the value's row converted,
    // so that a field the conversion reads stays a field.
    if (e.kind == ast::ExpressionKind::Conversion) {
        const auto& operand = e.as<ast::ConversionExpression>().operand();
        if (operand.type->isIntegral() && !constantValue(e))
            return conversionRow(design_, stateRow(operand, scope), e, type);
    }
    if (const auto cv = constantValue(e); cv && cv->isInteger()) {
        if (cv->integer().hasUnknown())
            error(sl, "a constraint takes only two-state values; this one has x or z bits (18.3)");
        sir::ConstraintExpr row;
        row.kind = RowKind::Constant;
        row.type = type;
        row.constant = constantFrom(*cv, type, sl).op.asConst();
        return addRow(design_, std::move(row));
    }
    if (scope.kind != ConstraintScope::Kind::Variables) {
        if (const auto name = constraintName(e, scope);
            name && !name->handleMatch && !name->path.empty() && sir::isIntegral(name->type)) {
            sir::ConstraintExpr row;
            row.kind = RowKind::Field;
            row.type = name->type;
            row.path = name->path;
            return convertRow(design_, addRow(design_, std::move(row)), type);
        }
    }
    const auto loop = loopRead(e, scope);
    if (scope.kind == ConstraintScope::Kind::Class ||
        (loop && scope.kind == ConstraintScope::Kind::Inline))
        return stateFieldRow(e, scope, type, loop);

    auto checks = checkedAccesses(e);
    sir::ConstraintExpr row;  // An extra operand of the instruction.
    row.kind = RowKind::Argument;
    row.type = type;
    const auto index = scope.argumentCount++;
    row.index = index;
    const auto value = addRow(design_, std::move(row));
    const auto validIndex = checks.empty() ? sir::kNone : scope.argumentCount++;
    scope.arguments.push_back(
        {&e, std::move(checks), ConstraintScope::ArgumentKind::State, index, validIndex});
    if (validIndex == sir::kNone) return value;
    sir::ConstraintExpr presence;
    presence.kind = RowKind::Argument;
    presence.type = sir::u2(1);
    presence.index = validIndex;
    return operation(design_, CO::CheckedState, type,
                     {value, addRow(design_, std::move(presence))});
}

// Whether a property that is not rand can be random, because a randomize()
// names it (18.11): in a block of its class any call, and in `with` that one.
bool Lowerer::namedRandom(const ast::ClassPropertySymbol& property,
                          const ConstraintScope& scope) const {
    if (scope.kind == ConstraintScope::Kind::Class) return namedProperties_.contains(&property);
    return std::find(scope.named.begin(), scope.named.end(), classFields_.at(&property)) !=
           scope.named.end();
}

void Lowerer::discoverNamedVariables(const ast::CallExpression& call) {
    const auto& info = std::get<1>(call.subroutine);
    if (info.subroutine->knownNameId != slang::parsing::KnownSystemName::Randomize) return;
    for (const auto* name : call.arguments()) {
        const auto* symbol =
            name->kind == ast::ExpressionKind::Assignment ? name->getSymbolReference() : nullptr;
        if (const auto* property = symbol ? symbol->as_if<ast::ClassPropertySymbol>() : nullptr;
            property != nullptr && property->randMode == ast::RandMode::None)
            namedProperties_.insert(property);
    }
}

Row Lowerer::stateFieldRow(const ast::Expression& e, ConstraintScope& scope, sir::Type type,
                           std::optional<std::uint32_t> loopIndex, bool matchObject) {
    auto checks = checkedAccesses(e);
    // A hidden field of the block's class, which its $pre_randomize_all
    // computes (SIR_SPEC.md 5.11).
    auto& fields = design_.classes[scope.owner.index()].fields;
    const auto field = static_cast<std::uint32_t>(fields.size());
    auto& states = scope.kind == ConstraintScope::Kind::Class ? stateFields_[scope.owner.index()]
                                                              : scope.inlineStates;
    const auto* loop = loopIndex ? scope.loops[*loopIndex] : nullptr;
    const auto storage = loop ? queueOf(type, e.sourceRange.start()) : type;
    fields.push_back(
        {(scope.kind == ConstraintScope::Kind::Class ? "$state" + std::to_string(states.size())
                                                     : "$inline_state" + std::to_string(field)),
         storage,
         {},
         sir::kNone,
         false,
         false});
    // The iterated random array may grow in the size phase. Capture a
    // state array's member by its own index and use the selector row at bind time.
    const ast::ElementSelectExpression* selection = nullptr;
    const auto* base = &e;
    while (base->kind == ast::ExpressionKind::MemberAccess)
        base = &base->as<ast::MemberAccessExpression>().value();
    if (loop && base->kind == ast::ExpressionKind::ElementSelect) {
        const auto& select = base->as<ast::ElementSelectExpression>();
        if (sequenceArray(*select.value().type) && !loopRead(select.value(), scope))
            selection = &select;
    }
    std::uint32_t validField = sir::kNone;
    if (!matchObject && !checks.empty()) {
        validField = static_cast<std::uint32_t>(fields.size());
        const auto name = fields[field].name + "$valid";
        fields.push_back({name,
                          loop ? queueOf(sir::u2(1), e.sourceRange.start()) : sir::u2(1),
                          {},
                          sir::kNone,
                          false,
                          false});
    }
    states.push_back(
        {&e, scope.thisVar, field, loop, selection, std::move(checks), validField, matchObject});
    sir::ConstraintExpr row;
    row.kind = RowKind::Field;
    row.type = type;
    row.path = {{scope.owner, field}};
    if (loopIndex) {
        row.kind = RowKind::Element;
        Row pos;
        if (selection) {
            pos = constraintRow(selection->selector(), scope);
        } else {
            sir::ConstraintExpr index;
            index.kind = RowKind::Loop;
            index.type = sir::s2(32);
            index.index = *loopIndex;
            pos = addRow(design_, std::move(index));
        }
        const auto& array = selection ? selection->value() : loop->arrayRef;
        if (array.type->getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
            const auto range = array.type->getFixedRange();
            pos = convertRow(design_, pos, sir::s2(64));
            const auto left = constantRow(sir::s2(64), static_cast<std::uint64_t>(range.left));
            pos = operation(design_, CO::Sub, sir::s2(64),
                            range.left <= range.right ? std::vector<Row>{pos, left}
                                                      : std::vector<Row>{left, pos});
        }
        row.operands = {pos};
        if (validField != sir::kNone) {
            sir::ConstraintExpr valid;
            valid.kind = RowKind::Element;
            valid.type = sir::u2(1);
            valid.path = {{scope.owner, validField}};
            valid.operands = {pos};
            row.operands.push_back(addRow(design_, std::move(valid)));
        }
    }
    const auto value = addRow(design_, std::move(row));
    if (loopIndex || validField == sir::kNone) return value;
    sir::ConstraintExpr presence;
    presence.kind = RowKind::Field;
    presence.type = sir::u2(1);
    presence.path = {{scope.owner, validField}};
    return operation(design_, CO::CheckedState, type,
                     {value, addRow(design_, std::move(presence))});
}

Row Lowerer::conditionRow(const ast::Expression& e, ConstraintScope& scope) {
    // The guard sifter must see a decisive operand even when the other
    // operand reads an invalid piece of state (18.5.12, Figure 18-3).
    if (e.kind == ast::ExpressionKind::BinaryOp) {
        const auto& binary = e.as<ast::BinaryExpression>();
        if (binary.op == ast::BinaryOperator::LogicalAnd ||
            binary.op == ast::BinaryOperator::LogicalOr) {
            const auto op = binary.op == ast::BinaryOperator::LogicalAnd ? CO::BoolAnd : CO::BoolOr;
            return operation(
                design_, op, sir::u2(1),
                {conditionRow(binary.left(), scope), conditionRow(binary.right(), scope)});
        }
    }
    if (e.kind == ast::ExpressionKind::UnaryOp) {
        const auto& unary = e.as<ast::UnaryExpression>();
        if (unary.op == ast::UnaryOperator::LogicalNot)
            return operation(design_, CO::BoolNot, sir::u2(1),
                             {conditionRow(unary.operand(), scope)});
    }
    const auto r = constraintRow(e, scope);
    const auto t = rowType(design_, r);
    if (t == sir::u2(1)) return r;
    return operation(design_, CO::Ne, sir::u2(1), {r, constantRow(t, 0)});
}

Row Lowerer::constraintRow(const ast::Expression& e, ConstraintScope& scope) {
    const auto sl = e.sourceRange.start();
    checkStack(sl);
    // A call of a subroutine of the design is a function in a constraint
    // (18.5.11), a later slice; system functions of state values are not.
    const ast::CallExpression* called = nullptr;
    auto finder = ast::makeVisitor([&](auto& self, const ast::CallExpression& call) {
        if (!call.isSystemCall() && called == nullptr) called = &call;
        self.visitDefault(call);
    });
    e.visit(finder);
    if (called != nullptr)
        constraintUnsupported(called->sourceRange.start(), "a function call in a constraint");
    if (const auto item = iterationRow(e, scope)) return *item;
    const auto loop = loopRead(e, scope);
    if (loop && namedSymbol(e) == scope.loops[*loop]->loopDims.front().loopVar) {
        sir::ConstraintExpr row;
        row.kind = RowKind::Loop;
        row.type = sir::s2(32);
        row.index = *loop;
        return addRow(design_, std::move(row));
    }
    const auto selectHandle = [&](const Lowerer::ConstraintName& name, Row objectRow,
                                  Row valueRow) {
        if (!name.handleMatch) return objectRow;
        return operation(design_, CO::Conditional, rowType(design_, objectRow),
                         {*name.handleMatch, objectRow, valueRow});
    };
    if (const auto name = constraintName(e, scope); name && name->handleMatch) {
        sir::ConstraintExpr objectRow;
        objectRow.kind = name->random ? RowKind::Random : RowKind::Field;
        objectRow.type = name->type;
        objectRow.path = name->path;
        objectRow.index = name->variable.value_or(0);
        return selectHandle(*name, addRow(design_, std::move(objectRow)), stateRow(e, scope));
    }
    if (e.kind == ast::ExpressionKind::ElementSelect) {
        const auto& select = e.as<ast::ElementSelectExpression>();
        if (sequenceArray(*select.value().type) && e.type->isIntegral()) {
            if (const auto name = constraintName(select.value(), scope);
                name && !name->path.empty()) {
                if (e.type->getBitWidth() > 64)
                    constraintUnsupported(sl, "an array element wider than 64 bits");
                sir::ConstraintExpr row;
                row.kind = RowKind::Element;
                row.type = typeOf(*e.type, sl);
                row.path = name->path;
                row.operands = {constraintRow(select.selector(), scope)};
                const auto objectRow = addRow(design_, std::move(row));
                return name->handleMatch ? selectHandle(*name, objectRow, stateRow(e, scope))
                                         : objectRow;
            }
        }
    }
    if (e.kind == ast::ExpressionKind::Call) {
        const auto& call = e.as<ast::CallExpression>();
        if (call.isSystemCall() && call.getSubroutineName() == "size" &&
            call.arguments().size() == 1) {
            const auto& array = *call.arguments().front();
            if (array.type->isQueue() ||
                array.type->getCanonicalType().kind == ast::SymbolKind::DynamicArrayType) {
                if (const auto name = constraintName(array, scope); name && !name->path.empty()) {
                    sir::ConstraintExpr row;
                    row.kind = RowKind::Size;
                    row.type = sir::s2(32);
                    row.path = name->path;
                    // A size row is never Select-wrapped: randomize() already
                    // reads the size of its own object's arrays in the first
                    // phase.  A handle argument that is not randomize()'s own
                    // receiver would randomize another object's array size,
                    // which the constraint solver does not support.
                    return addRow(design_, std::move(row));
                }
            }
        }
    }
    // What reads the element of a reduction has another value for each.
    bool iterated = false;
    if (!scope.iterations.empty()) {
        auto iterators = ast::makeVisitor([&](auto&, const ast::NamedValueExpression& name) {
            iterated = iterated || std::ranges::contains(scope.iterations, &name.symbol,
                                                         &ConstraintScope::Iteration::item);
        });
        e.visit(iterators);
    }
    if (!readsRandom(e, scope) && !iterated &&
        (!loop || e.kind == ast::ExpressionKind::MemberAccess)) {
        // Preserve a conditional choice inside, for example, a comparison
        // used as a guard. A snapshot of both arms would check an unused read.
        bool conditionalRead = false;
        if ((e.kind == ast::ExpressionKind::BinaryOp || e.kind == ast::ExpressionKind::UnaryOp ||
             e.kind == ast::ExpressionKind::Conversion ||
             e.kind == ast::ExpressionKind::ConditionalOp) &&
            !checkedAccesses(e).empty()) {
            auto findChoice = ast::makeVisitor(
                [&](auto&, const ast::ConditionalExpression&) { conditionalRead = true; },
                [&](auto& self, const ast::BinaryExpression& b) {
                    if (b.op == ast::BinaryOperator::LogicalAnd ||
                        b.op == ast::BinaryOperator::LogicalOr)
                        conditionalRead = true;
                    else
                        self.visitDefault(b);
                });
            e.visit(findChoice);
        }
        if (!conditionalRead) return stateRow(e, scope);
    }
    if (const auto name = constraintName(e, scope); name && name->random) {
        if (!sir::isIntegral(name->type) || name->type.width == 0)
            constraintUnsupported(sl, "a random variable of this type in an expression");
        sir::ConstraintExpr row;
        row.kind = RowKind::Random;
        row.type = name->type;
        row.path = name->path;
        row.index = name->variable.value_or(0);
        return addRow(design_, std::move(row));
    }
    const auto type = typeOf(*e.type, sl);
    if (!sir::isIntegral(type) || type.width == 0)
        constraintUnsupported(sl, "an expression of this type in a constraint");
    if (type.width > 64)
        constraintUnsupported(sl, "an expression wider than 64 bits in a constraint");
    auto& d = design_;
    const auto truth = [&](Row r) {
        const auto t = rowType(d, r);
        return t == sir::u2(1) ? r : operation(d, CO::Ne, sir::u2(1), {r, constantRow(t, 0)});
    };
    switch (e.kind) {
        case ast::ExpressionKind::Conversion: {
            const auto& operand = e.as<ast::ConversionExpression>().operand();
            if (!operand.type->isIntegral())
                constraintUnsupported(sl, "a conversion of this type in a constraint");
            return conversionRow(d, constraintRow(operand, scope), e, type);
        }
        case ast::ExpressionKind::UnaryOp: {
            const auto& u = e.as<ast::UnaryExpression>();
            const auto x = constraintRow(u.operand(), scope);
            const auto xt = rowType(d, x);
            switch (u.op) {
                case ast::UnaryOperator::Plus: return propagateRow(d, x, type);
                case ast::UnaryOperator::Minus:
                    return operation(d, CO::Sub, type,
                                     {constantRow(type, 0), propagateRow(d, x, type)});
                case ast::UnaryOperator::BitwiseNot:
                    return operation(d, CO::Not, type, {propagateRow(d, x, type)});
                case ast::UnaryOperator::LogicalNot:
                    return convertRow(d, operation(d, CO::BoolNot, sir::u2(1), {truth(x)}), type);
                case ast::UnaryOperator::BitwiseAnd:
                case ast::UnaryOperator::BitwiseNand: {
                    // &x: every bit set; ~&x: not every bit (11.4.9).
                    const auto ones = operation(d, CO::Not, xt, {constantRow(xt, 0)});
                    const auto all =
                        operation(d, u.op == ast::UnaryOperator::BitwiseAnd ? CO::Eq : CO::Ne,
                                  sir::u2(1), {x, ones});
                    return convertRow(d, all, type);
                }
                case ast::UnaryOperator::BitwiseOr:
                case ast::UnaryOperator::BitwiseNor:
                    return convertRow(
                        d,
                        operation(d, u.op == ast::UnaryOperator::BitwiseOr ? CO::Ne : CO::Eq,
                                  sir::u2(1), {x, constantRow(xt, 0)}),
                        type);
                case ast::UnaryOperator::BitwiseXor:
                case ast::UnaryOperator::BitwiseXnor: {
                    // The parity of the bits, one row per bit.
                    Row parity = operation(d, CO::Extract, sir::u2(1), {x}, 0);
                    for (std::uint32_t i = 1; i < xt.width; ++i)
                        parity = operation(d, CO::Xor, sir::u2(1),
                                           {parity, operation(d, CO::Extract, sir::u2(1), {x}, i)});
                    if (u.op == ast::UnaryOperator::BitwiseXnor)
                        parity = operation(d, CO::Not, sir::u2(1), {parity});
                    return convertRow(d, parity, type);
                }
                default: break;
            }
            break;
        }
        case ast::ExpressionKind::BinaryOp: {
            const auto& b = e.as<ast::BinaryExpression>();
            using BO = ast::BinaryOperator;
            const auto l = constraintRow(b.left(), scope);
            const auto r = constraintRow(b.right(), scope);
            const auto arithmetic = [&](CO op) {
                return operation(d, op, type, {propagateRow(d, l, type), propagateRow(d, r, type)});
            };
            const auto compare = [&](CO op) {
                const auto common = commonType(d, {l, r});
                return convertRow(
                    d,
                    operation(d, op, sir::u2(1),
                              {propagateRow(d, l, common), propagateRow(d, r, common)}),
                    type);
            };
            const auto logical = [&](CO op) {
                return convertRow(d, operation(d, op, sir::u2(1), {truth(l), truth(r)}), type);
            };
            switch (b.op) {
                case BO::Add: return arithmetic(CO::Add);
                case BO::Subtract: return arithmetic(CO::Sub);
                case BO::Multiply: return arithmetic(CO::Mul);
                case BO::Divide: return arithmetic(CO::Div);
                case BO::Mod: return arithmetic(CO::Mod);
                case BO::BinaryAnd: return arithmetic(CO::And);
                case BO::BinaryOr: return arithmetic(CO::Or);
                case BO::BinaryXor: return arithmetic(CO::Xor);
                case BO::BinaryXnor: return operation(d, CO::Not, type, {arithmetic(CO::Xor)});
                case BO::Equality: return compare(CO::Eq);
                case BO::Inequality: return compare(CO::Ne);
                case BO::GreaterThanEqual: return compare(CO::Ge);
                case BO::GreaterThan: return compare(CO::Gt);
                case BO::LessThanEqual: return compare(CO::Le);
                case BO::LessThan: return compare(CO::Lt);
                case BO::LogicalAnd: return logical(CO::BoolAnd);
                case BO::LogicalOr: return logical(CO::BoolOr);
                case BO::LogicalImplication: return logical(CO::Implies);
                case BO::LogicalEquivalence: return logical(CO::Eq);
                case BO::LogicalShiftLeft:
                case BO::ArithmeticShiftLeft:
                case BO::LogicalShiftRight:
                case BO::ArithmeticShiftRight: {
                    // The amount is unsigned and self-determined (11.4.10): a
                    // narrower one is widened; a wider one shifts everything
                    // out when it reaches the width.
                    const bool left =
                        b.op == BO::LogicalShiftLeft || b.op == BO::ArithmeticShiftLeft;
                    const bool fill = b.op == BO::ArithmeticShiftRight && sir::isSigned(type);
                    const auto op = left ? CO::Shl : fill ? CO::AShr : CO::Shr;
                    const auto value = propagateRow(d, l, type);
                    const auto rt = rowType(d, r);
                    const auto amount =
                        convertRow(d, r, integral(sir::isFourState(rt), false, rt.width));
                    if (rt.width <= type.width)
                        return operation(
                            d, op, type,
                            {value, convertRow(d, amount, integral(false, false, type.width))});
                    const auto low =
                        operation(d, CO::Extract, integral(false, false, type.width), {amount}, 0);
                    const auto shifted = operation(d, op, type, {value, low});
                    const auto beyond =
                        operation(d, CO::Ge, sir::u2(1),
                                  {amount, constantRow(rowType(d, amount), type.width)});
                    const auto out =
                        fill ? operation(d, CO::AShr, type,
                                         {value, constantRow(integral(false, false, type.width),
                                                             type.width - 1)})
                             : constantRow(type, 0);
                    return operation(d, CO::Conditional, type, {beyond, out, shifted});
                }
                default: break;
            }
            break;
        }
        case ast::ExpressionKind::ConditionalOp: {
            const auto& c = e.as<ast::ConditionalExpression>();
            if (c.conditions.size() != 1 || c.conditions[0].pattern != nullptr) break;
            const auto p = truth(constraintRow(*c.conditions[0].expr, scope));
            return operation(d, CO::Conditional, type,
                             {p, propagateRow(d, constraintRow(c.left(), scope), type),
                              propagateRow(d, constraintRow(c.right(), scope), type)});
        }
        case ast::ExpressionKind::Concatenation: {
            std::vector<Row> parts;
            for (const auto* operand : e.as<ast::ConcatenationExpression>().operands()) {
                if (operand->type->isVoid()) continue;  // A zero replication.
                parts.push_back(constraintRow(*operand, scope));
            }
            if (parts.size() == 1) return convertRow(d, parts[0], type);
            return operation(d, CO::Concat, type, std::move(parts));
        }
        case ast::ExpressionKind::Replication: {
            const auto& rep = e.as<ast::ReplicationExpression>();
            const auto n = constInt(rep.count());
            if (!n || *n <= 0) break;
            const auto part = constraintRow(rep.concat(), scope);
            if (*n == 1) return convertRow(d, part, type);
            return operation(d, CO::Concat, type,
                             std::vector<Row>(static_cast<std::size_t>(*n), part));
        }
        case ast::ExpressionKind::RangeSelect:
        case ast::ExpressionKind::ElementSelect:
        case ast::ExpressionKind::MemberAccess: return selectRow(e, scope);
        case ast::ExpressionKind::Inside: return convertRow(d, insideRow(e, scope), type);
        case ast::ExpressionKind::Call: {
            const auto& call = e.as<ast::CallExpression>();
            const auto args = call.arguments();
            if (const auto reduction = reductionRow(call, scope)) return *reduction;
            if (!call.isSystemCall() || call.getSubroutineName() != "$countones" ||
                args.size() != 1 || !args.front()->type->isIntegral())
                constraintUnsupported(sl, "a call to " + std::string(call.getSubroutineName()) +
                                              " in a constraint");

            // The argument is self-determined (20.9). Use enough bits to
            // count every one, then convert to the call's result type.
            const auto operand = constraintRow(*args.front(), scope);
            const auto width = rowType(d, operand).width;
            const auto countType = sir::u2(std::bit_width(width));
            const auto bitCount = [&](std::uint32_t bit) {
                return convertRow(d, operation(d, CO::Extract, sir::u2(1), {operand}, bit),
                                  countType);
            };
            Row sum = bitCount(0);
            for (std::uint32_t bit = 1; bit < width; ++bit)
                sum = operation(d, CO::Add, countType, {sum, bitCount(bit)});
            return convertRow(d, sum, type);
        }
        default: break;
    }
    constraintUnsupported(sl, "this expression in a constraint");
}

std::optional<Row> Lowerer::iterationRow(const ast::Expression& e, const ConstraintScope& scope) {
    const auto of = [&](const ast::Expression& name) {
        const auto* symbol = name.kind == ast::ExpressionKind::NamedValue
                                 ? &name.as<ast::NamedValueExpression>().symbol
                                 : nullptr;
        return std::ranges::find(scope.iterations, symbol, &ConstraintScope::Iteration::item);
    };
    const auto loopVariable = [&](const ConstraintScope::Iteration& iteration) {
        sir::ConstraintExpr row;
        row.kind = RowKind::Loop;
        row.type = sir::s2(32);
        row.index = iteration.loop;
        return addRow(design_, std::move(row));
    };
    if (const auto item = of(e); item != scope.iterations.end()) {
        sir::ConstraintExpr row;
        row.kind = RowKind::Element;
        row.type = item->element;
        row.path = item->path;
        row.operands = {loopVariable(*item)};
        return addRow(design_, std::move(row));
    }
    const auto* call = e.as_if<ast::CallExpression>();
    if (call == nullptr || !call->isSystemCall() || call->getSubroutineName() != "index" ||
        call->arguments().empty())
        return {};
    const auto item = of(*call->arguments().front());
    if (item == scope.iterations.end()) return {};
    return convertRow(design_, loopVariable(*item), typeOf(*e.type, e.sourceRange.start()));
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
    if (!name || name->path.empty() || !sequenceArray(*array.type) || !element->isIntegral() ||
        element->getBitWidth() > 64)
        constraintUnsupported(sl, "an array reduction over this array in a constraint");
    sir::ConstraintExpr row;
    row.kind = RowKind::Reduce;
    row.type = typeOf(*call.type, sl);
    row.op = method->second;
    row.path = name->path;
    row.index = static_cast<std::uint32_t>(scope.loopPaths.size());
    if (!scope.iterations.empty())
        row.index = std::max(row.index, scope.iterations.back().loop + 1);
    const auto* with =
        std::get_if<ast::CallExpression::IteratorCallInfo>(&std::get<1>(call.subroutine).extraInfo);
    scope.iterations.push_back(
        {with != nullptr ? with->iterVar : nullptr, name->path, typeOf(*element, sl), row.index});
    Row each{sir::kNone};
    if (with != nullptr && with->iterExpr != nullptr) {
        if (name->handleMatch && readsRandom(*with->iterExpr, scope))
            constraintUnsupported(sl, "an array reduction through a handle whose with clause reads "
                                      "a random variable");
        each = constraintRow(*with->iterExpr, scope);
    } else {
        sir::ConstraintExpr index;
        index.kind = RowKind::Loop;
        index.type = sir::s2(32);
        index.index = row.index;
        sir::ConstraintExpr value;
        value.kind = RowKind::Element;
        value.type = scope.iterations.back().element;
        value.path = name->path;
        value.operands = {addRow(design_, std::move(index))};
        each = addRow(design_, std::move(value));
    }
    scope.iterations.pop_back();
    row.operands = {convertRow(design_, each, row.type)};
    const auto type = row.type;
    const auto reduced = addRow(design_, std::move(row));
    if (!name->handleMatch) return reduced;
    return operation(design_, CO::Conditional, type,
                     {*name->handleMatch, reduced, stateRow(call, scope)});
}

Row Lowerer::selectRow(const ast::Expression& e, ConstraintScope& scope) {
    // A part of a packed value at a constant position (7.4, 11.5.1).
    const auto sl = e.sourceRange.start();
    const auto type = typeOf(*e.type, sl);
    const ast::Expression* value = nullptr;
    std::int64_t lsb = 0;
    if (e.kind == ast::ExpressionKind::MemberAccess) {
        const auto& access = e.as<ast::MemberAccessExpression>();
        const auto& vt = access.value().type->getCanonicalType();
        if (access.member.kind != ast::SymbolKind::Field || !vt.isIntegral())
            constraintUnsupported(sl, "this member in a constraint");
        value = &access.value();
        lsb = vt.isPackedUnion() ? 0 : access.member.as<ast::FieldSymbol>().bitOffset;
    } else {
        const auto& vt = (e.kind == ast::ExpressionKind::RangeSelect
                              ? e.as<ast::RangeSelectExpression>().value()
                              : e.as<ast::ElementSelectExpression>().value())
                             .type->getCanonicalType();
        if (!vt.isIntegral()) constraintUnsupported(sl, "a select of this value in a constraint");
        const slang::ConstantRange range = vt.getFixedRange();
        const std::int64_t ew = vt.getBitWidth() / range.width();
        const bool down = range.left >= range.right;
        const auto offset = [&](std::int64_t index) {
            return (down ? index - range.right : range.right - index) * ew;
        };
        if (e.kind == ast::ExpressionKind::ElementSelect) {
            const auto& es = e.as<ast::ElementSelectExpression>();
            const auto i = constInt(es.selector());
            if (!i || !range.containsPoint(static_cast<std::int32_t>(*i)))
                constraintUnsupported(sl, "a select at a position not fixed in a constraint");
            value = &es.value();
            lsb = offset(*i);
        } else {
            const auto& rs = e.as<ast::RangeSelectExpression>();
            value = &rs.value();
            const auto l = constInt(rs.left());
            const auto r = rs.getSelectionKind() == ast::RangeSelectionKind::Simple
                               ? constInt(rs.right())
                               : std::optional<std::int64_t>{0};
            if (!l || !r)
                constraintUnsupported(sl, "a select at a position not fixed in a constraint");
            const std::int64_t n = type.width / ew;
            std::int64_t near = 0;
            if (rs.getSelectionKind() == ast::RangeSelectionKind::Simple)
                near = down ? std::min(*l, *r) : std::max(*l, *r);
            else if (rs.getSelectionKind() == ast::RangeSelectionKind::IndexedUp)
                near = down ? *l : *l + n - 1;
            else
                near = down ? *l - n + 1 : *l;
            lsb = offset(near);
        }
    }
    if (const auto name = constraintName(*value, scope); name && name->handleMatch) {
        if (lsb < 0 || static_cast<std::uint64_t>(lsb) + type.width > name->type.width)
            constraintUnsupported(sl, "a select outside its value in a constraint");
        sir::ConstraintExpr objectRow;
        objectRow.kind = name->random ? RowKind::Random : RowKind::Field;
        objectRow.type = name->type;
        objectRow.path = name->path;
        const auto selected =
            operation(design_, CO::Extract, type, {addRow(design_, std::move(objectRow))},
                      static_cast<std::uint32_t>(lsb));
        return operation(design_, CO::Conditional, type,
                         {*name->handleMatch, selected, stateRow(e, scope)});
    }
    const auto whole = constraintRow(*value, scope);
    const auto wt = rowType(design_, whole);
    if (lsb < 0 || static_cast<std::uint64_t>(lsb) + type.width > wt.width)
        constraintUnsupported(sl, "a select outside its value in a constraint");
    return operation(design_, CO::Extract, type, {whole}, static_cast<std::uint32_t>(lsb));
}

Row Lowerer::rangeBoundRow(const ast::Expression& bound, bool high, Row subject,
                           ConstraintScope& scope) {
    if (bound.unwrapImplicitConversions().kind != ast::ExpressionKind::UnboundedLiteral)
        return constraintRow(bound, scope);
    // $ is the lowest or highest value of the subject's type (11.4.13).
    const auto type = rowType(design_, subject);
    if (!sir::isIntegral(type) || type.width == 0)
        constraintUnsupported(bound.sourceRange.start(), "a $ bound of a value of this type");
    const auto width = static_cast<slang::bitwidth_t>(type.width);
    const bool isSigned = sir::isSigned(type);
    slang::SVInt value = ~slang::SVInt(width, 0, false);
    if (isSigned)
        value = high ? value.lshr(1) : slang::SVInt(width, 1, false).shl(width - 1);
    else if (!high)
        value = slang::SVInt(width, 0, false);
    value.setSigned(isSigned);
    sir::ConstraintExpr row;
    row.kind = RowKind::Constant;
    row.type = type;
    row.constant =
        constantFrom(slang::ConstantValue(value), type, bound.sourceRange.start()).op.asConst();
    return addRow(design_, std::move(row));
}

std::pair<Row, Row> Lowerer::rangeRows(const ast::ValueRangeExpression& range, Row subject,
                                       ConstraintScope& scope) {
    if (range.rangeKind == ast::ValueRangeKind::Simple)
        return {rangeBoundRow(range.left(), false, subject, scope),
                rangeBoundRow(range.right(), true, subject, scope)};
    // [a +/- b] and [a +%- b], as toleranceMatch has them (VALUE_SEMANTICS.md
    // 3.10): the bounds are in a's own type and swapped if needed, and a
    // percentage of a is truncated.
    auto& d = design_;
    const auto center = constraintRow(range.left().unwrapImplicitConversions(), scope);
    auto tolerance = constraintRow(range.right(), scope);
    const auto type = rowType(d, center);
    if (range.rangeKind == ast::ValueRangeKind::RelativeTolerance) {
        const auto given = rowType(d, tolerance);
        if (type.width + given.width > 64)
            constraintUnsupported(range.sourceRange.start(),
                                  "a percentage of more than 64 bits in a constraint");
        const auto wide = integral(false, sir::isSigned(type) || sir::isSigned(given), 64);
        const auto product = operation(
            d, CO::Mul, wide, {convertRow(d, center, wide), convertRow(d, tolerance, wide)});
        tolerance = operation(d, CO::Div, wide, {product, constantRow(wide, 100)});
    }
    tolerance = convertRow(d, tolerance, type);
    const auto low = operation(d, CO::Sub, type, {center, tolerance});
    const auto high = operation(d, CO::Add, type, {center, tolerance});
    const auto swapped = operation(d, CO::Gt, sir::u2(1), {low, high});
    return {operation(d, CO::Conditional, type, {swapped, high, low}),
            operation(d, CO::Conditional, type, {swapped, low, high})};
}

Row Lowerer::insideRow(const ast::Expression& e, ConstraintScope& scope) {
    // x inside {v, [lo:hi], ...} (11.4.13, 18.5.4): the subject and every
    // bound at their common type, a value v as the range [v:v].
    const auto& inside = e.as<ast::InsideExpression>();
    const auto sl = e.sourceRange.start();
    std::vector<Row> rows{constraintRow(inside.left(), scope)};
    for (const auto* item : inside.rangeList()) {
        if (item->kind == ast::ExpressionKind::ValueRange) {
            const auto [low, high] =
                rangeRows(item->as<ast::ValueRangeExpression>(), rows[0], scope);
            rows.push_back(low);
            rows.push_back(high);
        } else {
            if (!item->type->isIntegral())
                constraintUnsupported(item->sourceRange.start(),
                                      "set membership in an array in a constraint");
            const auto v = constraintRow(*item, scope);
            rows.push_back(v);
            rows.push_back(v);
        }
    }
    if (rows.size() < 3) constraintUnsupported(sl, "this set membership in a constraint");
    const auto common = commonType(design_, rows);
    for (auto& r : rows)
        r = propagateRow(design_, r, common);
    return operation(design_, CO::Inside, sir::u2(1), std::move(rows));
}

Row Lowerer::distRow(const ast::Expression& e, ConstraintScope& scope) {
    // x dist {v := w, [lo:hi] :/ w, ...} (18.5.3): the subject, then a range
    // and a weight per item; spread 1 for :/, 0 for := (a missing weight
    // is := 1), 2 for default :/, the values that no other item has.
    const auto& dist = e.as<ast::DistExpression>();
    std::vector<Row> bounds{constraintRow(dist.left(), scope)};
    std::vector<Row> weights;
    std::vector<std::uint32_t> spread;
    const auto weightRow = [&](const ast::Expression& weight) {
        if (readsRandom(weight, scope))
            constraintUnsupported(weight.sourceRange.start(),
                                  "a weight that reads a random variable");
        return constraintRow(weight, scope);
    };
    for (const auto& item : dist.items()) {
        if (item.value.kind == ast::ExpressionKind::ValueRange) {
            const auto [low, high] =
                rangeRows(item.value.as<ast::ValueRangeExpression>(), bounds[0], scope);
            bounds.push_back(low);
            bounds.push_back(high);
        } else {
            if (!item.value.type->isIntegral())
                constraintUnsupported(item.value.sourceRange.start(),
                                      "a distribution over an array");
            const auto v = constraintRow(item.value, scope);
            bounds.push_back(v);
            bounds.push_back(v);
        }
        if (item.weight && item.weight->expr != nullptr) {
            weights.push_back(weightRow(*item.weight->expr));
            spread.push_back(item.weight->kind == ast::DistExpression::DistWeight::PerRange ? 1
                                                                                            : 0);
        } else {
            weights.push_back(constantRow(sir::u2(32), 1));
            spread.push_back(0);
        }
    }
    const auto common = commonType(design_, bounds);
    if (const auto* rest = dist.defaultWeight()) {
        const auto all =
            common.width >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << common.width) - 1;
        const auto lowest =
            sir::isSigned(common) ? std::uint64_t{1} << (common.width - 1) : std::uint64_t{0};
        bounds.push_back(constantRow(common, lowest));
        bounds.push_back(constantRow(common, all ^ lowest));
        weights.push_back(weightRow(*rest->expr));
        spread.push_back(2);
    }
    std::vector<Row> operands{propagateRow(design_, bounds[0], common)};
    for (std::size_t i = 0; i < weights.size(); ++i) {
        operands.push_back(propagateRow(design_, bounds[1 + 2 * i], common));
        operands.push_back(propagateRow(design_, bounds[2 + 2 * i], common));
        operands.push_back(weights[i]);
    }
    auto row = sir::ConstraintExpr{};
    row.kind = RowKind::Operation;
    row.type = sir::u2(1);
    row.op = CO::Dist;
    row.operands = std::move(operands);
    row.spread = std::move(spread);
    return addRow(design_, std::move(row));
}

void Lowerer::lowerUnique(std::span<const ast::Expression* const> operands, ConstraintScope& scope,
                          std::span<const Row> guards, std::vector<sir::ConstraintItem>& items,
                          slang::SourceLocation sl) {
    auto& d = design_;
    // Represent an array operand by an iteration, so its length can be
    // chosen at run time by the size phase (18.4, 18.5.4).
    struct Member {
        Row scalar{sir::kNone};
        std::vector<sir::ClassFieldId> path;
        sir::Type type;
        std::optional<std::pair<std::int64_t, std::int64_t>> slice;
    };
    std::vector<Member> members;
    for (const auto* item : operands) {
        Member m{};
        if (item->type->isIntegral()) {
            m.scalar = constraintRow(*item, scope);
        } else {
            const ast::Expression* array = item;
            if (item->kind == ast::ExpressionKind::RangeSelect) {
                const auto& selection = item->as<ast::RangeSelectExpression>();
                const auto left = constInt(selection.left());
                const auto right = constInt(selection.right());
                if (!left || !right ||
                    selection.getSelectionKind() != ast::RangeSelectionKind::Simple)
                    constraintUnsupported(sl, "this uniqueness array slice");
                m.slice = std::minmax(*left, *right);
                array = &selection.value();
            }
            const auto name = constraintName(*array, scope);
            const auto* element = array->type->getArrayElementType();
            if (!sequenceArray(*array->type) || !element || !element->isIntegral() ||
                element->getBitWidth() > 64 || !name || name->path.empty())
                constraintUnsupported(sl, "this uniqueness array");
            m.type = typeOf(*element, sl);
            m.path = name->path;
        }
        members.push_back(std::move(m));
    }

    for (std::size_t i = 0; i < members.size(); ++i) {
        for (std::size_t j = 0; j <= i; ++j) {
            if (i == j && members[i].path.empty()) continue;
            auto loops = scope.loopPaths;
            std::vector<Row> conditions(guards.begin(), guards.end());
            const auto memberValue = [&](const Member& m, Row& index) {
                if (m.path.empty()) return m.scalar;
                sir::ConstraintExpr iterator;
                iterator.kind = RowKind::Loop;
                iterator.type = sir::s2(32);
                iterator.index = static_cast<std::uint32_t>(loops.size());
                index = addRow(d, std::move(iterator));
                loops.push_back({m.path});
                if (m.slice) {
                    const auto [lo, hi] = *m.slice;
                    conditions.push_back(
                        operation(d, CO::Inside, sir::u2(1),
                                  {index, constantRow(sir::s2(32), static_cast<std::uint64_t>(lo)),
                                   constantRow(sir::s2(32), static_cast<std::uint64_t>(hi))}));
                }
                sir::ConstraintExpr element;
                element.kind = RowKind::Element;
                element.type = m.type;
                element.path = m.path;
                element.operands = {index};
                return addRow(d, std::move(element));
            };
            Row leftIndex{sir::kNone}, rightIndex{sir::kNone};
            const auto left = memberValue(members[j], leftIndex);
            const auto right = memberValue(members[i], rightIndex);
            if (i == j)
                conditions.push_back(operation(d, CO::Lt, sir::u2(1), {leftIndex, rightIndex}));
            const Row ne = operation(d, CO::Ne, sir::u2(1), {left, right});
            items.push_back({underGuards(d, ne, conditions), false, 0, std::move(loops)});
        }
    }
}

void Lowerer::lowerConstraintBlock(const ast::Constraint& c, ConstraintScope& scope,
                                   std::vector<sir::ConstraintItem>& items) {
    std::vector<Row> guards;
    lowerConstraint(c, scope, guards, items);
    // Those of a class are checked where it is declared.
    const auto* const constraint = &c;
    if (scope.kind != ConstraintScope::Kind::Class) checkOrdering({&constraint, 1});
}

void Lowerer::lowerConstraint(const ast::Constraint& c, ConstraintScope& scope,
                              std::vector<Row>& guards, std::vector<sir::ConstraintItem>& items) {
    // Each item is one condition row; an implication's or a conditional's
    // items are the body's under its condition (18.5.6, 18.5.7).
    const auto sl = c.syntax != nullptr ? c.syntax->sourceRange().start() : slang::SourceLocation{};
    auto& d = design_;
    switch (c.kind) {
        case ast::ConstraintKind::Invalid:
            // A prototype that no block completes, which slang has warned of,
            // is an empty constraint (18.5.1).
            if (c.syntax == nullptr && c.as<ast::InvalidConstraint>().child == nullptr) return;
            constraintUnsupported(sl, "this constraint");
        case ast::ConstraintKind::List:
            for (const auto* child : c.as<ast::ConstraintList>().list)
                lowerConstraint(*child, scope, guards, items);
            return;
        case ast::ConstraintKind::Expression: {
            const auto& ec = c.as<ast::ExpressionConstraint>();
            const Row row = ec.expr.kind == ast::ExpressionKind::Dist
                                ? distRow(ec.expr, scope)
                                : conditionRow(ec.expr, scope);
            items.push_back({underGuards(d, row, guards), ec.isSoft, ec.isSoft ? scope.softs++ : 0,
                             scope.loopPaths,
                             ec.isSoft ? static_cast<std::uint32_t>(guards.size()) : 0});
            return;
        }
        case ast::ConstraintKind::Implication: {
            const auto& ic = c.as<ast::ImplicationConstraint>();
            guards.push_back(conditionRow(ic.predicate, scope));
            lowerConstraint(ic.body, scope, guards, items);
            guards.pop_back();
            return;
        }
        case ast::ConstraintKind::Conditional: {
            const auto& cc = c.as<ast::ConditionalConstraint>();
            const auto p = conditionRow(cc.predicate, scope);
            guards.push_back(p);
            lowerConstraint(cc.ifBody, scope, guards, items);
            guards.pop_back();
            if (cc.elseBody != nullptr) {
                guards.push_back(operation(d, CO::BoolNot, sir::u2(1), {p}));
                lowerConstraint(*cc.elseBody, scope, guards, items);
                guards.pop_back();
            }
            return;
        }
        case ast::ConstraintKind::SolveBefore: {
            const auto& sb = c.as<ast::SolveBeforeConstraint>();
            if (!guards.empty()) constraintUnsupported(sl, "solve before under a condition");
            const auto variable = [&](const ast::Expression& v) {
                const auto r = constraintRow(v, scope);
                const auto kind = d.constraintExprs[r.index()].kind;
                if (kind != RowKind::Random && kind != RowKind::Size)
                    constraintUnsupported(v.sourceRange.start(), "solve before of this expression");
                return r;
            };
            for (const auto* first : sb.solve)
                for (const auto* after : sb.after)
                    scope.orders.push_back({variable(*first), variable(*after)});
            return;
        }
        case ast::ConstraintKind::Uniqueness:
            lowerUnique(c.as<ast::UniquenessConstraint>().items, scope, guards, items, sl);
            return;
        case ast::ConstraintKind::DisableSoft: {
            // Every soft item of lower priority that reads the variable is
            // left out, whether it could be met or not (18.5.13.2).
            const auto& target = c.as<ast::DisableSoftConstraint>().target;
            sir::ConstraintItem item;
            item.disables = constraintRow(target, scope);
            const auto kind = d.constraintExprs[item.disables.index()].kind;
            if (kind != RowKind::Random && kind != RowKind::Size && kind != RowKind::Element)
                constraintUnsupported(target.sourceRange.start(),
                                      "disable soft of this expression");
            item.expr = constantRow(sir::u2(1), 1);
            for (const auto guard : guards)
                item.expr = operation(d, CO::BoolAnd, sir::u2(1), {item.expr, guard});
            item.priority = scope.softs++;
            item.loops = scope.loopPaths;
            items.push_back(std::move(item));
            return;
        }
        case ast::ConstraintKind::Foreach: {
            const auto& f = c.as<ast::ForeachConstraint>();
            const auto array = constraintName(f.arrayRef, scope);
            if (!array || array->path.empty() || !sequenceArray(*f.arrayRef.type) ||
                f.arrayRef.type->getArrayElementType()->isUnpackedArray() ||
                f.loopDims.size() != 1 || f.loopDims.front().loopVar == nullptr ||
                (!scope.loops.empty() && !array->random))
                constraintUnsupported(sl, "a foreach constraint over this array");
            scope.loops.push_back(&f);
            scope.loopPaths.push_back({array->path});
            lowerConstraint(f.body, scope, guards, items);
            scope.loopPaths.pop_back();
            scope.loops.pop_back();
            return;
        }
        default: constraintUnsupported(sl, "this constraint");
    }
}

void Lowerer::ensureConstraintBlocks(sir::ClassId id) {
    if (!constraintsLowered_.insert(id.index()).second) return;
    // What the class has outside the first slice is reported now that its
    // randomization is reached (K4).
    if (const auto found = randomUnsupported_.find(id.index()); found != randomUnsupported_.end())
        for (const auto& [at, what] : found->second)
            reportConstraintUnsupported(at, what);
    const auto setId = design_.classes[id.index()].constraints;
    if (setId == sir::kNone) return;
    const auto* type = classTypes_[id.index()];
    // The domains of the random variables of enumeration types (18.3).
    {
        std::vector<sir::ConstraintExprId> domains(
            design_.constraintSets[setId.index()].variables.size(),
            sir::ConstraintExprId{sir::kNone});
        bool any = false;
        for (const auto& member : type->members()) {
            if (member.kind != ast::SymbolKind::ClassProperty) continue;
            const auto& property = member.as<ast::ClassPropertySymbol>();
            const auto found = classFields_.find(&property);
            if (found == classFields_.end()) continue;
            const auto& vars = design_.constraintSets[setId.index()].variables;
            const auto at = std::find(vars.begin(), vars.end(), found->second.index);
            if (at == vars.end()) continue;
            const auto& field = design_.classes[id.index()].fields[found->second.index];
            if (!sir::isIntegral(field.type) || !field.dims.empty()) continue;
            sir::ConstraintExpr variable;
            variable.kind = sir::ConstraintExpr::Kind::Random;
            variable.type = field.type;
            variable.path = {found->second};
            const auto row = addRow(design_, std::move(variable));
            const auto domain = enumDomain(property.getType(), row, property.location);
            if (domain == sir::kNone) continue;
            domains[static_cast<std::size_t>(at - vars.begin())] = domain;
            any = true;
        }
        if (any) design_.constraintSets[setId.index()].domains = std::move(domains);
    }
    const auto* eval = evalSymbol_;
    evalSymbol_ = type;
    std::uint32_t softs = 0;
    for (const auto& member : type->members()) {
        if (member.kind != ast::SymbolKind::ConstraintBlock) continue;
        const auto& block = member.as<ast::ConstraintBlockSymbol>();
        const auto found = constraintBlocks_.find(&block);
        if (found == constraintBlocks_.end() || block.flags.has(ast::ConstraintBlockFlags::Pure))
            continue;
        ConstraintScope scope;
        scope.owner = id;
        scope.thisVar = block.thisVar;
        scope.softs = softs;
        std::vector<sir::ConstraintItem> items;
        try {
            lowerConstraintBlock(block.getConstraints(), scope, items);
        } catch (const Unsupported&) {
            continue;  // Reported at its place; the other blocks go on.
        }
        softs = scope.softs;
        auto& set = design_.constraintSets[setId.index()];
        auto& lowered = set.blocks[found->second.second];
        lowered.items = std::move(items);
        lowered.orders = std::move(scope.orders);
    }
    evalSymbol_ = eval;
}

}  // namespace kirimasim::front

// --- The calls (18.6, 18.7, 18.12) ---------------------------------------------

namespace kirimasim::front {

// The variables that `randomize(v, ...)` names (18.11): the only random ones of
// the object in the call. slang has checked that they are properties of it, or
// one null, which names none.
void Lowerer::nameVariables(std::span<const ast::Expression* const> names, sir::ClassId owner,
                            sir::ConstraintSet& set) {
    set.named = true;
    std::vector<sir::ConstraintExprId> domains;
    std::vector<std::tuple<std::uint32_t, sir::ClassFieldId, sir::ConstraintExprId>> found;
    for (const auto* name : names) {
        if (name->type->isNull()) continue;
        const auto sl = name->sourceRange.start();
        const auto& property = name->getSymbolReference()->as<ast::ClassPropertySymbol>();
        const auto at = classFields_.find(&property);
        if (property.lifetime == ast::VariableLifetime::Static || at == classFields_.end())
            constraintUnsupported(sl, "randomize() of a static property");
        if (const auto limit = randomLimit(property); !limit.empty())
            constraintUnsupported(sl, limit);
        const auto id = at->second;
        if (std::any_of(found.begin(), found.end(),
                        [&](const auto& f) { return std::get<1>(f) == id; }))
            continue;
        const auto& field = design_.classes[id.declaring.index()].fields[id.index];
        sir::ConstraintExprId domain{sir::kNone};
        if (!field.random) {
            // The class's set has no row for it. Its blocks can have taken it
            // for a value of the state if the call was not found before.
            if (!namedProperties_.contains(&property))
                constraintUnsupported(sl, "randomize() of a property that is not rand here");
            if (sir::isIntegral(field.type) && field.dims.empty()) {
                sir::ConstraintExpr variable;
                variable.kind = RowKind::Random;
                variable.type = field.type;
                variable.path = {id};
                domain = enumDomain(property.getType(), addRow(design_, std::move(variable)), sl);
            }
        }
        std::uint32_t depth = 0;
        for (auto c = owner; c != id.declaring && c != sir::kNone;
             c = design_.classes[c.index()].base)
            ++depth;
        found.emplace_back(depth, id, domain);
    }
    // In the order of the hooks of a call without names, whatever the order here.
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return std::pair{std::get<0>(a), std::get<1>(a).index} <
               std::pair{std::get<0>(b), std::get<1>(b).index};
    });
    for (const auto& [depth, id, domain] : found) {
        set.fields.push_back(id);
        domains.push_back(domain);
    }
    if (std::any_of(domains.begin(), domains.end(), [](const auto id) { return id != sir::kNone; }))
        set.domains = std::move(domains);
}

// The hooks of a call (18.6.2): the object's, then those of the objects that its
// random handles hold, and before the solve the state that its blocks read.
void Lowerer::callHooks(bool pre, const Val& object, const sir::ConstraintSet& set,
                        slang::SourceLocation sl) {
    const auto all = pre ? RandomMethod::PreRandomize : RandomMethod::PostRandomize;
    if (!set.named) {
        callRandomMethod(all, object, {}, sl);
        return;
    }
    callRandomMethod(pre ? RandomMethod::PreRandomizeOwn : RandomMethod::PostRandomizeOwn, object,
                     {}, sl);
    for (const auto field : set.fields)
        if (sir::isClass(randomElement(field))) callObjects(all, field, [&] { return object; }, sl);
    if (pre) callRandomMethod(RandomMethod::CaptureState, object, {}, sl);
}

std::optional<Val> Lowerer::lowerRandomize(const ast::CallExpression& call,
                                           slang::SourceLocation sl) {
    if (!call.isSystemCall()) return {};
    const auto& info = std::get<1>(call.subroutine);
    if (info.subroutine->knownNameId != slang::parsing::KnownSystemName::Randomize) return {};
    const bool method = info.subroutine.get() == info.scope->getCompilation().getSystemMethod(
                                                     ast::SymbolKind::ClassType, "randomize");
    const auto* extra = std::get_if<ast::CallExpression::RandomizeCallInfo>(&info.extraInfo);
    const ast::Constraint* constraints = extra ? extra->inlineConstraints : nullptr;
    const auto args = call.arguments();
    const auto rt = typeOf(*call.type, sl);
    auto& d = design_;
    if (method) {
        // obj.randomize() or randomize() in a method: the object's own
        // class chain (18.5, 18.6). The first argument is the object when a
        // handle is given; the others name its random variables (18.11).
        const bool handle = !args.empty() && args[0]->kind != ast::ExpressionKind::Assignment &&
                            args[0]->type->isClass();
        const auto names = args.subspan(handle ? 1 : 0);
        const auto object = handle ? lowerExpr(*args[0]) : classReceiver(sl);
        const auto owner = object.type.object;
        // The object is bound once (RandomizeCallInfo): the names of the
        // inline constraints that are its members are read through it.
        if (extra != nullptr && extra->thisVar != nullptr) {
            const auto bound = newFrameVar(object.type);
            emitVoid(Op::Fstore, {Operand::frame(bound), object.op}, sl);
            b_.frameVars[extra->thisVar] = bound;
        }
        sir::ConstraintSet set;
        if (!names.empty()) nameVariables(names, owner, set);
        callHooks(true, object, set, sl);
        std::vector<Operand> ops{Operand::constraintSet(sir::ConstraintSetId{sir::kNone}),
                                 object.op};
        const auto place = [&] {
            ops[0] = Operand::constraintSet(
                sir::ConstraintSetId{static_cast<std::uint32_t>(d.constraintSets.size())});
            d.constraintSets.push_back(set);
        };
        if (constraints != nullptr) {
            ConstraintScope scope;
            scope.kind = ConstraintScope::Kind::Inline;
            scope.owner = owner;
            scope.thisVar = extra->thisVar;
            scope.implicitThis = extra->thisVar == nullptr;
            scope.object = object;
            scope.named = set.fields;
            std::vector<sir::ConstraintItem> items;
            lowerConstraintBlock(*constraints, scope, items);
            set.blocks = {{"", 0, std::move(items)}};
            set.orders = std::move(scope.orders);
            place();
            for (const auto& state : scope.inlineStates)
                captureLoopState(state, owner, object, sl);
            // The caller's values and handle matches, taken after pre_randomize
            // (18.6.2, 18.7).
            captureArguments(scope, object, ops, sl);
        }
        if (constraints == nullptr && set.named) place();
        const auto result = emit(Op::Randomize, sir::s2(32), std::move(ops), sl);
        // post_randomize only after a success (18.6.2).
        const auto ok = emit(Op::Ne, sir::u2(1), {result.op, constant(sir::s2(32), 0).op}, sl);
        const auto post = newBlock(), done = newBlock();
        terminate(Op::BrIf, {ok.op, Operand::block(post), Operand::block(done)}, sl);
        setBlock(post);
        callHooks(false, object, set, sl);
        terminate(Op::Br, {Operand::block(done)}, sl);
        setBlock(done);
        return coerce(result, rt, sl);
    }
    // std::randomize(v...) with {...} (18.12): the variables are the random
    // ones; there is no object and no pre_randomize or post_randomize.
    ConstraintScope scope;
    scope.kind = ConstraintScope::Kind::Variables;
    std::vector<Operand> refs;
    std::vector<sir::Type> types;
    std::vector<const ast::Type*> declared;
    for (const auto* arg : args) {
        const ast::Expression* target = arg;
        if (arg->kind == ast::ExpressionKind::Assignment)
            target = &arg->as<ast::AssignmentExpression>().left();
        const auto* symbol = ownSymbol(*target);
        const auto type = typeOf(*target->type, sl);
        if (symbol == nullptr || !sir::isIntegral(type) || type.width == 0)
            constraintUnsupported(target->sourceRange.start(),
                                  "std::randomize of a variable of this kind");
        if (type.width > 64)
            constraintUnsupported(target->sourceRange.start(),
                                  "std::randomize of a variable wider than 64 bits");
        scope.variables.push_back(symbol);
        types.push_back(type);
        declared.push_back(target->type);
        refs.push_back(referencePlace(placeOf(*target, sl), false, sl).op);
    }
    std::vector<sir::ConstraintItem> items;
    if (constraints != nullptr) lowerConstraintBlock(*constraints, scope, items);
    sir::ConstraintSet set;
    set.references = static_cast<std::uint32_t>(refs.size());
    set.variableTypes = types;
    bool any = false;
    std::vector<sir::ConstraintExprId> domains;
    for (std::uint32_t k = 0; k < types.size(); ++k) {
        sir::ConstraintExpr variable;
        variable.kind = RowKind::Random;
        variable.type = types[k];
        variable.index = k;
        const auto domain = enumDomain(*declared[k], addRow(d, std::move(variable)), sl);
        any = any || domain != sir::kNone;
        domains.push_back(domain);
    }
    if (any) set.domains = std::move(domains);
    if (constraints != nullptr) set.blocks = {{"", 0, std::move(items)}};
    set.orders = std::move(scope.orders);
    const sir::ConstraintSetId setId{static_cast<std::uint32_t>(d.constraintSets.size())};
    d.constraintSets.push_back(std::move(set));
    std::vector<Operand> ops{Operand::constraintSet(setId)};
    ops.insert(ops.end(), refs.begin(), refs.end());
    captureArguments(scope, std::nullopt, ops, sl);
    return coerce(emit(Op::RandomizeVars, sir::s2(32), std::move(ops), sl), rt, sl);
}

}  // namespace kirimasim::front
