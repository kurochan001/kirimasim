// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Tagged unions and pattern matching (SIR_SPEC.md 4.7).
//
// A value is matched against a pattern in one place, matchPattern, for the
// items of a case, the clauses of an if and those of a conditional operator
// (IEEE 1800-2023 12.6). The value is evaluated once, before the patterns.
// A match gives one two-state bit and the parts that the names of the
// pattern take; the caller stores them where the match has succeeded, before
// what reads them.
//
// A tagged union's member is read or written only while the tag names it
// (11.9): checkTag, for a value and for a target.

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/Patterns.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/statements/ConditionalStatements.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;
using sir::Type;

namespace {

/// The names of a pattern, in the order they are written.
void patternNames(const ast::Pattern& p, Lowerer::PatternNames& out) {
    switch (p.kind) {
        case ast::PatternKind::Variable:
            out.push_back(&p.as<ast::VariablePattern>().variable);
            return;
        case ast::PatternKind::Tagged:
            if (const auto* inner = p.as<ast::TaggedPattern>().valuePattern)
                patternNames(*inner, out);
            return;
        case ast::PatternKind::Structure:
            for (const auto& field : p.as<ast::StructurePattern>().patterns)
                patternNames(*field.pattern, out);
            return;
        case ast::PatternKind::Constant:
        case ast::PatternKind::Wildcard:
        case ast::PatternKind::Invalid: return;
    }
}

}  // namespace

// --- Tagged unions ---------------------------------------------------------------

// The tag of a packed tagged union: its upper bits, or no bits when it has
// one member (7.3.2).
std::optional<Val> Lowerer::packedTag(const Val& value, const ast::PackedUnionType& type,
                                      slang::SourceLocation sl) {
    if (type.tagBits == 0) return std::nullopt;
    return emit(Op::Partsel, integral(sir::isFourState(value.type), false, type.tagBits),
                {value.op, constant(sir::u2(32), type.bitWidth - type.tagBits).op}, sl);
}

Val Lowerer::lowerTagged(const ast::TaggedUnionExpression& e) {
    const auto sl = e.sourceRange.start();
    const auto& union_ = e.type->getCanonicalType();
    if (!union_.isIntegral()) unsupported(sl, "a tagged union used as a whole here");
    // The tag and the member's value, with undefined bits between them
    // (7.3.2): x, as slang gives them in a constant.
    const auto& packed = union_.as<ast::PackedUnionType>();
    const auto& member = e.member.as<ast::FieldSymbol>();
    const Type type = typeOf(*e.type, sl);
    const bool four = sir::isFourState(type);
    std::vector<Operand> parts;
    if (packed.tagBits != 0)
        parts.push_back(constant(integral(four, false, packed.tagBits), member.fieldIndex).op);
    const std::uint32_t used = e.valueExpr != nullptr ? member.getType().getBitWidth() : 0;
    if (const std::uint32_t gap = type.width - packed.tagBits - used; gap != 0) {
        const Type unused = integral(four, false, gap);
        parts.push_back((four ? allXConstant(unused) : constant(unused, 0)).op);
    }
    if (e.valueExpr != nullptr) {
        const Val value = coerce(lowerExpr(*e.valueExpr), typeOf(member.getType(), sl), sl);
        parts.push_back(coerce(value, integral(four, false, used), sl).op);
    }
    const Type bits = integral(four, false, type.width);
    return coerce(emit(Op::Concat, bits, std::move(parts), sl), type, sl);
}

// Ends the run when `tag` does not name the member (11.9).
void Lowerer::checkTag(const Val& tag, const ast::FieldSymbol& member, slang::SourceLocation sl) {
    const Val same =
        emit(Op::Ceq, sir::u2(1), {tag.op, constant(tag.type, member.fieldIndex).op}, sl);
    const sir::BlockId wrong = newBlock();
    const sir::BlockId next = newBlock();
    terminate(Op::BrIf, {same.op, Operand::block(next), Operand::block(wrong)}, sl);
    setBlock(wrong);
    emitVoid(Op::DesignError,
             {Operand::str("the tag of the union does not name its member '" +
                           std::string(member.name) + "'")},
             sl);
    jump(next, sl);
    setBlock(next);
}

void Lowerer::checkTag(Storage& whole, const ast::FieldSymbol& member, slang::SourceLocation sl) {
    // What is read here is read by the statement only when it reads the
    // member: `whole` keeps it until then.
    const auto first = b_.reads.size();
    const Val tag = loadStorage(leafAt(whole, 0), sl);
    whole.tags.assign(b_.reads.begin() + static_cast<std::ptrdiff_t>(first), b_.reads.end());
    b_.reads.resize(first);
    checkTag(tag, member, sl);
}

// The members that the tag does not name hold one value, whatever they held
// before, so that two unions with equal tags and equal members are equal leaf
// by leaf (SIR_SPEC.md 4.8).
void Lowerer::clearIdle(const Storage& dst, const ast::Type& type, Stores& out,
                        slang::SourceLocation sl) {
    std::vector<Place> places;
    storagePlaces(dst, type, places, sl);
    for (auto& place : places) {
        const Val none =
            place.type.kind == sir::TypeKind::String ? stringConstant("") : constant(place.type, 0);
        out.emplace_back(std::move(place), none);
    }
}

void Lowerer::assignTagged(const Storage& dst, const ast::TaggedUnionExpression& e, Stores& out,
                           slang::SourceLocation sl) {
    const Record type = theRecord(*e.type);
    std::uint32_t off = 0;
    for (const auto& part : type.parts()) {
        const Storage at = leafAt(dst, off);
        off += leafCount(part.getType());
        if (part.field == nullptr) {
            Place tag = storagePlace(at);
            const Val index = constant(tag.type, e.member.as<ast::FieldSymbol>().fieldIndex);
            out.emplace_back(std::move(tag), index);
        } else if (part.field == &e.member)
            assignAggregate(at, part.getType(), *e.valueExpr, out, sl);
        else
            clearIdle(at, part.getType(), out, sl);
    }
}

void Lowerer::assignTaggedConstant(const Storage& dst, const Record& type,
                                   const slang::ConstantValue& value, Stores& out,
                                   slang::SourceLocation sl) {
    const auto& held = value.unionVal();
    const ast::FieldSymbol* member =
        held->activeMember ? type.fields()[*held->activeMember] : nullptr;
    std::uint32_t off = 0;
    for (const auto& part : type.parts()) {
        const Storage at = leafAt(dst, off);
        off += leafCount(part.getType());
        if (part.field == nullptr) {
            Place tag = storagePlace(at);
            const Val index =
                member == nullptr ? allXConstant(tag.type) : constant(tag.type, member->fieldIndex);
            out.emplace_back(std::move(tag), index);
        } else if (part.field == member)
            assignConstantAggregate(at, part.getType(), held->value, out, sl);
        else
            clearIdle(at, part.getType(), out, sl);
    }
}

// --- Patterns --------------------------------------------------------------------

Lowerer::Subject Lowerer::matchSubject(const ast::Expression& e,
                                       ast::CaseStatementCondition condition) {
    const auto sl = e.sourceRange.start();
    if (isAggregate(*e.type)) {
        // A copy, so that what a filter or an item writes does not change it.
        const Storage held = tempStorage(*e.type, sl);
        Stores stores;
        assignAggregate(held, *e.type, e, stores, sl);
        flushStores(stores, false, sl);
        return {e.type, held};
    }
    return {e.type,
            condition == ast::CaseStatementCondition::Normal ? soughtExpr(e) : lowerExpr(e)};
}

Lowerer::Subject Lowerer::fieldOf(const Subject& whole, const ast::FieldSymbol& field,
                                  slang::SourceLocation sl) {
    const ast::Type& type = field.getType();
    if (const auto* st = std::get_if<Storage>(&whole.at)) {
        Storage at = leafAt(*st, leafOffset(theRecord(*whole.type), field));
        if (isAggregate(type)) return {&type, std::move(at)};
        return {&type, loadStorage(at, sl)};
    }
    const Val& bits = std::get<Val>(whole.at);
    const std::uint64_t lsb = whole.type->getCanonicalType().isPackedUnion() ? 0 : field.bitOffset;
    const Val part =
        emit(Op::Partsel, integral(sir::isFourState(bits.type), false, type.getBitWidth()),
             {bits.op, constant(sir::u2(32), lsb).op}, sl);
    return {&type, coerce(part, typeOf(type, sl), sl)};
}

// Whether two values of one integral type match in a case of this kind
// (12.5, 12.5.1): the one place, for an item and for a part of a pattern.
Val Lowerer::matchBits(const Val& value, const Val& item, ast::CaseStatementCondition condition,
                       slang::SourceLocation sl) {
    if (condition == ast::CaseStatementCondition::Normal)
        return emit(Op::Ceq, sir::u2(1), {value.op, item.op}, sl);
    const bool casex = condition == ast::CaseStatementCondition::WildcardXOrZ;
    return emit(Op::MatchMask, sir::u2(1),
                {value.op, item.op, Operand::str(casex ? "casex" : "casez")}, sl);
}

Val Lowerer::matchPattern(const ast::Pattern& p, const Subject& subject,
                          ast::CaseStatementCondition condition, Bindings& names) {
    const auto sl = p.sourceRange.start();
    const auto both = [&](const std::optional<Val>& a, const Val& b) {
        return a ? emit(Op::And, sir::u2(1), {a->op, b.op}, sl) : b;
    };
    switch (p.kind) {
        case ast::PatternKind::Wildcard: return constant(sir::u2(1), 1);
        case ast::PatternKind::Variable:
            names.emplace_back(&p.as<ast::VariablePattern>().variable, subject);
            return constant(sir::u2(1), 1);
        case ast::PatternKind::Constant: {
            const auto& expr = p.as<ast::ConstantPattern>().expr;
            const auto* value = std::get_if<Val>(&subject.at);
            if (value == nullptr || !sir::isIntegral(value->type) || !expr.type->isIntegral())
                error(sl, "a constant in a pattern must have an integral type (12.6)");
            // slang gives the constant four states, for the bits that casez
            // and casex ignore.
            const Val item = soughtExpr(expr);
            const Type type = integral(sir::isFourState(value->type) || sir::isFourState(item.type),
                                       sir::isSigned(value->type), value->type.width);
            return matchBits(coerce(*value, type, sl), coerce(item, type, sl), condition, sl);
        }
        case ast::PatternKind::Tagged: {
            const auto& tagged = p.as<ast::TaggedPattern>();
            const auto& type = subject.type->getCanonicalType();
            std::optional<Val> same;
            if (const auto tag =
                    type.isIntegral()
                        ? packedTag(std::get<Val>(subject.at), type.as<ast::PackedUnionType>(), sl)
                        : std::optional{loadStorage(leafAt(std::get<Storage>(subject.at), 0), sl)})
                same =
                    matchBits(*tag, constant(tag->type, tagged.member.fieldIndex), condition, sl);
            if (tagged.valuePattern != nullptr)
                same =
                    both(same, matchPattern(*tagged.valuePattern,
                                            fieldOf(subject, tagged.member, sl), condition, names));
            return same ? *same : constant(sir::u2(1), 1);
        }
        case ast::PatternKind::Structure: {
            std::optional<Val> all;
            for (const auto& part : p.as<ast::StructurePattern>().patterns) {
                if (part.pattern->kind == ast::PatternKind::Wildcard) continue;
                all = both(all, matchPattern(*part.pattern, fieldOf(subject, *part.field, sl),
                                             condition, names));
            }
            return all ? *all : constant(sir::u2(1), 1);
        }
        case ast::PatternKind::Invalid: break;
    }
    unsupported(sl, "a pattern of this kind");
}

// The variable of a pattern's name: a temporary while the clauses are
// evaluated, which the statement of the match copies into a variable of its
// own (lowerMatched).
Lowerer::Storage Lowerer::nameStorage(const ast::PatternVarSymbol& name, slang::SourceLocation sl) {
    const Storage held = tempStorage(name.getType(), sl);
    if (recordElement(name.getType()).has_value())
        b_.structFrames.insert_or_assign(&name, held.var);
    else
        b_.frameVars.insert_or_assign(&name, held.var);
    return held;
}

void Lowerer::bindNames(const Bindings& names, slang::SourceLocation sl) {
    Stores stores;
    for (const auto& [name, subject] : names) {
        const Storage to = nameStorage(*name, sl);
        if (const auto* from = std::get_if<Storage>(&subject.at)) {
            copyAggregate(to, *from, name->getType(), stores, sl);
            continue;
        }
        Place place = storagePlace(to);
        const Val value = snapshotValue(coerce(std::get<Val>(subject.at), place.type, sl), sl);
        stores.emplace_back(std::move(place), value);
    }
    flushStores(stores, false, sl);
}

Val Lowerer::matchItem(const Subject& subject, const ast::Pattern& pattern,
                       const ast::Expression* filter, ast::CaseStatementCondition condition) {
    const auto sl = pattern.sourceRange.start();
    Bindings names;
    Val matched = matchPattern(pattern, subject, condition, names);
    if (names.empty() && filter == nullptr) return matched;
    // The names take their values, then the filter is evaluated, only when
    // the pattern matches (12.6.1).
    const sir::BlockId bind = newBlock();
    const sir::BlockId done = newBlock();
    const Val result = blockParam(done, sir::u2(1));
    terminate(
        Op::BrIf,
        {matched.op, Operand::block(bind), Operand::block(done, 1), constant(sir::u2(1), 0).op},
        sl);
    setBlock(bind);
    bindNames(names, sl);
    Val selected = constant(sir::u2(1), 1);
    if (filter != nullptr) {
        const Val c = lowerCondition(*filter, "case", filter->sourceRange.start());
        selected = emit(Op::Ceq, sir::u2(1), {c.op, constant(c.type, 1).op}, sl);
    }
    terminate(Op::Br, {Operand::block(done, 1), selected.op}, sl);
    setBlock(done);
    return result;
}

Val Lowerer::lowerPredicate(const std::vector<Clause>& clauses, std::string_view construct,
                            slang::SourceLocation at) {
    // The clauses from the left, until one is not true: that one gives the
    // predicate its value, which a filter can make x (12.6.2, 12.6.3).
    const bool filters =
        std::ranges::any_of(clauses, [](const Clause& c) { return c.pattern == nullptr; });
    const Type type = filters ? sir::u4(1) : sir::u2(1);
    const sir::BlockId done = newBlock();
    const Val result = blockParam(done, type);
    bool unknown = false;
    for (std::size_t k = 0; k < clauses.size(); ++k) {
        const auto& [expr, pattern] = clauses[k];
        const auto sl = expr->sourceRange.start();
        const bool last = k + 1 == clauses.size();
        if (pattern == nullptr) {
            const Val c = coerce(lowerCondition(*expr, construct, at), type, sl);
            if (last) {
                terminate(Op::Br, {Operand::block(done, 1), c.op}, sl);
                break;
            }
            const sir::BlockId next = newBlock();
            const Val one = emit(Op::Ceq, sir::u2(1), {c.op, constant(type, 1).op}, sl);
            // An x also evaluates the left side of a conditional operator,
            // which can read the names of the later clauses: their defaults.
            if (!unknown) {
                Stores defaults;
                for (std::size_t j = k + 1; j < clauses.size(); ++j) {
                    PatternNames names;
                    if (clauses[j].pattern != nullptr) patternNames(*clauses[j].pattern, names);
                    for (const auto* name : names)
                        assignConstantAggregate(nameStorage(*name, sl), name->getType(),
                                                name->getType().getDefaultValue(), defaults, sl);
                }
                flushStores(defaults, false, sl);
                unknown = true;
            }
            terminate(Op::BrIf, {one.op, Operand::block(next), Operand::block(done, 1), c.op}, sl);
            setBlock(next);
            continue;
        }
        Bindings names;
        const Subject subject = matchSubject(*expr, ast::CaseStatementCondition::Normal);
        const Val matched =
            matchPattern(*pattern, subject, ast::CaseStatementCondition::Normal, names);
        if (last && names.empty()) {
            terminate(Op::Br, {Operand::block(done, 1), coerce(matched, type, sl).op}, sl);
            break;
        }
        const sir::BlockId next = newBlock();
        terminate(Op::BrIf,
                  {matched.op, Operand::block(next), Operand::block(done, 1), constant(type, 0).op},
                  sl);
        setBlock(next);
        bindNames(names, sl);
        if (last) terminate(Op::Br, {Operand::block(done, 1), constant(type, 1).op}, sl);
    }
    setBlock(done);
    return result;
}

Lowerer::PatternNames Lowerer::namesOf(const std::vector<Clause>& clauses) {
    PatternNames names;
    for (const Clause& clause : clauses)
        if (clause.pattern != nullptr) patternNames(*clause.pattern, names);
    return names;
}

void Lowerer::lowerMatched(const PatternNames& names, const ast::Statement& body) {
    if (names.empty()) {
        lowerStatement(body);
        return;
    }
    // The names are variables of the statement (12.6.1, 12.6.2): new ones
    // each time, which a process that it starts keeps (6.21, 9.3.2).
    const auto sl = startOf(body);
    pushLexical(true, std::nullopt, sl);
    Stores stores;
    for (const auto* name : names) {
        const bool record = recordElement(name->getType()).has_value();
        auto& frames = record ? b_.structFrames : b_.frameVars;
        const Storage from{.frame = true, .var = frames.at(name)};
        frames.erase(name);
        const Storage to{.frame = true,
                         .var = record ? structFrameVars(*name, sl) : frameVarOf(*name, sl)};
        copyAggregate(to, from, name->getType(), stores, sl);
    }
    flushStores(stores, false, sl);
    lowerStatement(body);
    popLexical(sl);
}

void Lowerer::lowerPatternCase(const ast::PatternCaseStatement& s) {
    const Subject subject = matchSubject(s.expr, s.condition);
    std::vector<ChoiceArm> arms;
    arms.reserve(s.items.size());
    for (std::size_t g = 0; g < s.items.size(); ++g) {
        const auto& item = s.items[g];
        ChoiceArm arm;
        arm.tests.emplace_back(item.pattern->sourceRange.start(), [this, &s, &subject, &item] {
            return matchItem(subject, *item.pattern, item.filter, s.condition);
        });
        arm.body = [this, &s, &item, g] {
            if (branchCoverage_) hitStatement(s, g);
            PatternNames names;
            patternNames(*item.pattern, names);
            lowerMatched(names, *item.stmt);
        };
        arms.push_back(std::move(arm));
    }
    const auto otherwise = [&] {
        if (branchCoverage_) hitStatement(s, s.items.size());
        if (s.defaultCase != nullptr) lowerStatement(*s.defaultCase);
    };
    lowerChoice(s.check, arms, otherwise, s.defaultCase != nullptr, s.sourceRange.start());
}

}  // namespace kirimasim::front
