// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Checks of the tables of constrained randomization (SIR_SPEC.md 5.11):
// typed acyclic expression rows with the widths their operators need,
// random-variable paths that follow rand handles to rand fields, and
// constraint sets that agree with the class table.

#include "kirimasim/sir/constraints.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>

namespace kirimasim::sir {
namespace {
using Kind = ConstraintExpr::Kind;
using CO = ConstraintOp;

bool condition(Type t) { return t == u2(1); }

// The fields that are not rand and that an inline set names (18.11).
using Named = std::set<std::pair<std::uint32_t, std::uint32_t>>;

bool canBeRandom(const Design& d, ClassFieldId id, const Named& named) {
    return d.classes[id.declaring.index()].fields[id.index].random ||
           named.contains({id.declaring.index(), id.index});
}

/// The container row of a field without dimensions whose elements a
/// constraint can name: of single values, by one index; else null.
const TypeEntry* containerOf(const Design& d, const ClassField& field) {
    if (!field.dims.empty() || !isContainer(field.type) ||
        field.type.detail.index() >= d.types.size())
        return nullptr;
    const auto& row = d.types[field.type.detail.index()];
    if (row.fixedRow || isContainer(row.value)) return nullptr;
    return field.type.kind != TypeKind::Assoc || constraintKey(row) ? &row : nullptr;
}

/// A field that a path names, and the operands that are the indices of its last field.
struct Place {
    const ClassField* field = nullptr;
    Type element;  ///< What the indices of its last field select.
    std::size_t first = 0, count = 0;
};

/// The place that the path of a row names, through handle fields that can be
/// random and their elements; nothing if it does not hold. `last`: the last
/// field has indices, too.
std::optional<Place> placeOf(const Design& d, const std::vector<ClassFieldId>& path,
                             const std::vector<std::uint32_t>& selects,
                             std::span<const ConstraintExprId> operands, bool last,
                             const Named& named) {
    if (path.empty() || (!selects.empty() && selects.size() != path.size())) return std::nullopt;
    Place place;
    for (std::size_t i = 0; i < path.size(); ++i) {
        const auto& at = path[i];
        if (at.declaring.index() >= d.classes.size()) return std::nullopt;
        const auto& cls = d.classes[at.declaring.index()];
        if (at.index >= cls.fields.size()) return std::nullopt;
        const auto& field = cls.fields[at.index];
        const bool end = i + 1 == path.size();
        place.field = &field;
        place.element = field.type;
        place.first += place.count;
        const auto* const row = containerOf(d, field);
        const auto rank = row != nullptr ? 1 : field.dims.size();
        place.count = end && !last ? 0 : rank;
        if ((!selects.empty() || (!end && rank != 0)) &&
            (selects.empty() || selects[i] != place.count))
            return std::nullopt;
        if (place.count != 0 && row != nullptr) place.element = row->value;
        if (!end && (!isClass(place.element) || !canBeRandom(d, at, named))) return std::nullopt;
        if (end && last && rank == 0) return std::nullopt;
        for (std::size_t k = 0; k < place.count; ++k) {
            if (place.first + k >= operands.size() ||
                operands[place.first + k].index() >= d.constraintExprs.size())
                return std::nullopt;
            const auto index = d.constraintExprs[operands[place.first + k].index()].type;
            const bool key = row != nullptr && field.type.kind == TypeKind::Assoc;
            if (key ? index != row->keyParts[0] : !isIntegral(index)) return std::nullopt;
        }
    }
    return place;
}

bool derivesFrom(const Design& d, ClassId c, ClassId base) {
    for (std::size_t step = 0; step <= d.classes.size() && c.index() < d.classes.size(); ++step) {
        if (c == base) return true;
        c = d.classes[c.index()].base;
    }
    return false;
}

// The array of one dimension that a path names, whose elements a loop or a
// reduction takes (RANDOMIZE_SPEC, the second slice).
const ClassField* loopedArray(const Design& d, const std::vector<ClassFieldId>& path,
                              const Named& named) {
    const auto place = placeOf(d, path, {}, {}, false, named);
    if (!place || (place->field->dims.size() != 1 && containerOf(d, *place->field) == nullptr))
        return nullptr;
    return place->field;
}

/// The type of the variable of a loop over an array.
Type loopVariable(const Design& d, const ClassField& array) {
    return array.type.kind == TypeKind::Assoc && array.dims.empty()
               ? d.types[array.type.detail.index()].keyParts[0]
               : s2(32);
}
}  // namespace

bool constraintKey(const TypeEntry& row) {
    if (row.keyParts.size() != 1) return false;
    const auto key = row.keyParts[0];
    return key.kind == TypeKind::String || (isIntegral(key) && key.width != 0 && key.width <= 64);
}

bool randomArrayElement(Type t) { return randomFieldType(t) || isClass(t); }

bool randomFieldType(Type t) { return isIntegral(t) && t.width != 0; }

Type wordType(Type value, std::uint32_t word) {
    if (!isIntegral(value) || value.width == 0 || word > (value.width - 1) / 64) return voidType();
    if (word == (value.width - 1) / 64) {
        value.width -= 64 * word;
        return value;
    }
    return isFourState(value) ? u4(64) : u2(64);
}

namespace {
/// What a random variable of an object can be: an integral value or a class
/// handle, or a fixed-size array or a container of them (SIR_SPEC.md 5.11).
bool randomField(const Design& d, const ClassField& f) {
    if (!f.dims.empty()) return randomArrayElement(f.type);
    if (const auto* row = containerOf(d, f)) return randomArrayElement(row->value);
    return randomFieldType(f.type) || isClass(f.type);
}

/// Whether the field that `s` names for the modes of the elements of its k-th
/// variable, an array with positions, can hold them.
bool elementModeField(const Design& d, const ClassDescriptor& cls, const ConstraintSet& s,
                      std::size_t k) {
    const auto variable = s.variables[k], at = s.elementModes[k];
    if (variable >= cls.fields.size() || at >= cls.fields.size()) return false;
    const auto& array = cls.fields[variable];
    const auto& modes = cls.fields[at];
    const auto* const row = containerOf(d, modes);
    const bool positions = !array.dims.empty() ||
                           (containerOf(d, array) != nullptr && array.type.kind != TypeKind::Assoc);
    return positions && row != nullptr && modes.type.kind == TypeKind::Queue &&
           row->value == u2(1) && row->maxElements == 0 && !modes.random &&
           modes.name == "$rand_mode." + std::to_string(variable);
}
}  // namespace

bool validConstraintOrdering(std::size_t variables,
                             std::span<const std::pair<std::uint32_t, std::uint32_t>> edges) {
    if (edges.empty()) return true;
    std::vector<std::size_t> incoming(variables);
    std::vector<std::vector<std::uint32_t>> successors(variables);
    for (const auto& [before, after] : edges) {
        if (before >= variables || after >= variables) return false;
        ++incoming[after];
        successors[before].push_back(after);
    }
    std::vector<std::uint32_t> ready;
    for (std::size_t i = 0; i < variables; ++i)
        if (!incoming[i]) ready.push_back(static_cast<std::uint32_t>(i));
    for (std::size_t i = 0; i < ready.size(); ++i)
        for (const auto next : successors[ready[i]])
            if (--incoming[next] == 0) ready.push_back(next);
    return ready.size() == variables;
}

std::string_view constraintOrderError(const Design& d, std::span<const ConstraintOrder> orders) {
    if (orders.empty()) return {};
    // Distinct expression rows can name the same variable. Member paths
    // retain every declaring class and field, including their receiver.
    using Path = std::vector<std::pair<std::uint32_t, std::uint32_t>>;
    std::map<std::tuple<Path, Kind, std::vector<std::uint64_t>>, std::uint32_t> ids;
    const auto variable = [&](const ConstraintExpr& expr) {
        Path path;
        for (const auto field : expr.path)
            path.emplace_back(field.declaring.index(), field.index);
        std::vector<std::uint64_t> index{!path.empty()             ? 0
                                         : expr.kind == Kind::Slot ? expr.slot.index()
                                                                   : expr.index};
        for (const auto operand : expr.operands)
            index.push_back(
                d.constants[d.constraintExprs[operand.index()].constant.index()].aWords[0]);
        return ids.try_emplace({std::move(path), expr.kind, std::move(index)}, ids.size())
            .first->second;
    };
    // A random variable, the size of an array (18.4), or an element of one
    // at constant indices.
    const auto orderable = [&](const ConstraintExpr& expr) {
        if (expr.kind != Kind::Random && expr.kind != Kind::Slot && expr.kind != Kind::Size &&
            (expr.kind != Kind::Element || expr.operands.empty()))
            return false;
        return std::ranges::all_of(expr.operands, [&](ConstraintExprId id) {
            if (id.index() >= d.constraintExprs.size()) return false;
            const auto& at = d.constraintExprs[id.index()];
            return at.kind == Kind::Constant && at.constant.index() < d.constants.size() &&
                   !d.constants[at.constant.index()].aWords.empty();
        });
    };
    std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;
    for (const auto& order : orders) {
        if (order.before.index() >= d.constraintExprs.size() ||
            order.after.index() >= d.constraintExprs.size())
            return "solve before names random-variable rows";
        const auto& before = d.constraintExprs[order.before.index()];
        const auto& after = d.constraintExprs[order.after.index()];
        if (!orderable(before) || !orderable(after))
            return "solve before names random-variable rows";
        edges.emplace_back(variable(before), variable(after));
    }
    if (!validConstraintOrdering(ids.size(), edges)) return "circular solve-before ordering";
    return {};
}

namespace {
/// The loop variables that the rows under one read are those of the loops
/// around it, whose types are given, and in a reduction the reduction's own,
/// which follows those around it.
template <class Bad>
void checkLoops(const Design& d, const ConstraintSet& set, ConstraintExprId from,
                const std::vector<Type>& around, const Named& named, const Bad& bad) {
    // The scopes met: the loops around, and one more for each reduction.
    std::vector<std::vector<Type>> scopes{around};
    std::vector<std::pair<ConstraintExprId, std::size_t>> todo{{from, 0}};
    std::set<std::pair<std::uint32_t, std::size_t>> seen;
    while (!todo.empty()) {
        const auto [id, scope] = todo.back();
        todo.pop_back();
        if (id.index() >= d.constraintExprs.size() || !seen.emplace(id.index(), scope).second)
            continue;
        const auto& e = d.constraintExprs[id.index()];
        if (e.kind == Kind::Loop &&
            (e.index >= scopes[scope].size() || scopes[scope][e.index] != e.type))
            bad("a loop variable needs a loop of its type around its item");
        if (e.kind == Kind::Field && e.path.empty() &&
            (set.owner.index() >= d.classes.size() || !derivesFrom(d, set.owner, e.type.object)))
            bad("the object of a block has a class of the block's");
        auto inner = scope;
        if (e.kind == Kind::Reduce) {
            if (e.index > scopes[scope].size()) {
                bad("a reduction's variable follows those of the loops around it");
                continue;
            }
            auto variables = scopes[scope];
            variables.resize(e.index);
            const auto* array = loopedArray(d, e.path, named);
            variables.push_back(array != nullptr ? loopVariable(d, *array) : s2(32));
            const auto found = std::ranges::find(scopes, variables);
            inner = static_cast<std::size_t>(found - scopes.begin());
            if (found == scopes.end()) scopes.push_back(std::move(variables));
        }
        // The count of a reduction, and the key that a Select looks for, are of
        // the loops around it.
        for (std::size_t k = 0; k < e.operands.size(); ++k)
            todo.emplace_back(e.operands[k], k < readForEach(e) ? inner : scope);
    }
}
}  // namespace

std::vector<VerifyError> verifyConstraints(const Design& d) {
    std::vector<VerifyError> errors;
    const auto& rows = d.constraintExprs;
    const auto bad = [&](const std::string& where, const std::string& message) {
        errors.push_back({where, message});
    };
    Named named;
    for (const auto& set : d.constraintSets)
        for (const auto id : set.fields)
            named.insert({id.declaring.index(), id.index});
    std::set<std::uint32_t> statics;  // The slots of the static random variables.
    for (const auto& set : d.constraintSets)
        for (const auto& variable : set.statics)
            statics.insert(variable.slot.index());
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& e = rows[i];
        const std::string where = "constraint expression " + std::to_string(i);
        // A call takes values of other types too: of the caller, and the
        // object whose block it is in. A key of an associative array can be
        // a string, that a loop or a call gives.
        const bool integral = isIntegral(e.type) && e.type.width != 0;
        const bool object = e.kind == Kind::Field && e.path.empty();
        const bool key =
            e.type.kind == TypeKind::String && (e.kind == Kind::Loop || e.kind == Kind::Call);
        if (!integral && !object && !key && e.kind != Kind::Argument)
            bad(where, "needs an integral type");
        // The indices of an element, whose types its array decides.
        const bool indexed = e.kind == Kind::Element || !e.selects.empty();
        for (const auto operand : e.operands) {
            if (operand.index() >= i)
                bad(where, "operands must be earlier rows");
            else if (const auto& o = rows[operand.index()];
                     e.kind != Kind::Call && (!isIntegral(o.type) || o.type.width == 0) &&
                     !(indexed && o.type.kind == TypeKind::String))
                bad(where, "only a call has operands that are not integral");
        }
        for (std::size_t k = 0; k < e.operands.size(); ++k) {
            if (e.operands[k].index() >= i || !isElementList(rows[e.operands[k].index()])) continue;
            const bool item = e.kind == Kind::Operation && e.op == CO::Inside && k != 0 &&
                              e.operands.size() % 2 == 1 &&
                              e.operands[k] == e.operands[k % 2 == 1 ? k + 1 : k - 1];
            if (!item && !(isElementList(e) && k == 0))
                bad(where, "the elements of an array are both bounds of an item of inside");
        }
        if (e.kind != Kind::Operation && e.kind != Kind::Element && e.kind != Kind::Reduce &&
            e.kind != Kind::Call && e.selects.empty() && !e.operands.empty())
            bad(where, "only an operation, an element, a reduction and a call have operands");
        if (!e.selects.empty() && e.kind != Kind::Random && e.kind != Kind::Field &&
            e.kind != Kind::Size && e.kind != Kind::Element)
            bad(where, "only a place in the object tree has indices on its path");
        if (e.kind != Kind::Call && e.subroutine != kNone) bad(where, "only a call has a function");
        if (e.op != CO::Dist && !e.spread.empty()) bad(where, "only dist has spreads");
        if (e.word != 0 && e.kind != Kind::Constant && e.kind != Kind::Random &&
            e.kind != Kind::Argument && e.kind != Kind::Field && e.kind != Kind::Slot &&
            e.kind != Kind::Element)
            bad(where, "only a value of the design or of the state has words");
        const auto operand = [&](std::size_t k) -> const ConstraintExpr* {
            if (k >= e.operands.size() || e.operands[k].index() >= i) return nullptr;
            return &rows[e.operands[k].index()];
        };
        switch (e.kind) {
            case Kind::Constant:
                if (e.constant.index() >= d.constants.size() ||
                    wordType(d.constants[e.constant.index()].type, e.word) != e.type)
                    bad(where, "a constant needs a constant of its type");
                break;
            case Kind::Random:
                if (!e.path.empty() || !e.selects.empty()) {
                    const auto p = placeOf(d, e.path, e.selects, e.operands, false, named);
                    if (!p || !p->field->dims.empty() || p->first != e.operands.size() ||
                        !canBeRandom(d, e.path.back(), named) || !randomFieldType(p->field->type) ||
                        wordType(p->field->type, e.word) != e.type)
                        bad(where, "a random variable needs a path to a rand field of its type");
                }
                break;
            case Kind::Field: {
                if (object) {
                    if (!isClass(e.type) || e.type.object.index() >= d.classes.size())
                        bad(where, "the object of a block has a class type");
                    break;
                }
                const auto p = placeOf(d, e.path, e.selects, e.operands, false, named);
                if (!p || !p->field->dims.empty() || p->first != e.operands.size() ||
                    wordType(p->field->type, e.word) != e.type)
                    bad(where, "a field needs a path to a field of its type");
                break;
            }
            case Kind::Slot:
                if (!statics.contains(e.slot.index()) || e.slot.index() >= d.slots.size() ||
                    wordType(d.slots[e.slot.index()].type, e.word) != e.type)
                    bad(where, "a slot is that of a static random variable of its type");
                break;
            case Kind::Argument: break;  // Typed by the instruction (randomizeArguments).
            case Kind::Size: {
                const auto p = placeOf(d, e.path, e.selects, e.operands, false, named);
                if (!p || e.type != s2(32) || !p->field->dims.empty() ||
                    p->first != e.operands.size() ||
                    (p->field->type.kind != TypeKind::DynArray &&
                     p->field->type.kind != TypeKind::Queue))
                    bad(where, "a size needs a path to a dynamic array or a queue, and type int");
                break;
            }
            case Kind::Element: {
                const auto p = placeOf(d, e.path, e.selects, e.operands, true, named);
                const auto indices = p ? p->first + p->count : 0;
                if (!p || wordType(p->element, e.word) != e.type ||
                    e.operands.size() > indices + 1) {
                    bad(where, "an element needs a path to an array of its type and an index for "
                               "each dimension");
                    break;
                }
                if (e.operands.size() == indices + 1 &&
                    (!operand(indices) || operand(indices)->type != u2(1)))
                    bad(where, "an element's presence flag must be a bit");
                break;
            }
            case Kind::Loop:
                if (e.type.kind != TypeKind::String && e.type.width > 64)
                    bad(where, "a loop variable has type int or that of a key");
                break;
            case Kind::Reduce: {
                const bool selects = e.op == CO::Select;
                const bool counted = e.path.empty() && hasCount(e);
                const auto n = e.operands.size() - (counted ? 1 : 0);
                if ((!counted && !loopedArray(d, e.path, named)) || n != (selects ? 3U : 1U) ||
                    operand(0) == nullptr || operand(0)->type != e.type ||
                    (counted && (operand(n) == nullptr || operand(n)->type != s2(32))) ||
                    (e.op != CO::Add && e.op != CO::Mul && e.op != CO::And && e.op != CO::Or &&
                     e.op != CO::Xor && e.op != CO::Concat && !selects))
                    bad(where, "a reduction needs a path to an array or a count, an operand of its "
                               "type, and add, mul, and, or, xor, concat or select");
                else if (selects && (operand(1) == nullptr || operand(2) == nullptr ||
                                     operand(1)->type != operand(2)->type))
                    bad(where, "a selection needs a key of the type of the one looked for");
                break;
            }
            case Kind::Call: {
                if (e.subroutine.index() >= d.subroutines.size()) {
                    bad(where, "a call needs a function");
                    break;
                }
                const auto& s = d.subroutine(e.subroutine);
                bool ok = s.kind == SubroutineKind::Function && s.returnType == e.type &&
                          s.params.size() == e.operands.size();
                for (std::size_t k = 0; ok && k < s.params.size(); ++k)
                    ok = operand(k) != nullptr && s.params[k].dir == Direction::Input &&
                         s.params[k].type == operand(k)->type &&
                         // The string that a function gives is a key and no input.
                         (operand(k)->kind != Kind::Call || isIntegral(operand(k)->type));
                if (!ok)
                    bad(where, "a call needs a function of its type whose inputs are its operands");
                break;
            }
            case Kind::Operation: {
                const auto n = e.operands.size();
                for (std::size_t k = 0; k < n; ++k)
                    if (operand(k) == nullptr) {
                        bad(where, "operand out of range");
                        break;
                    }
                const auto* a = operand(0);
                const auto* b = operand(1);
                const auto same = [&] {
                    return n == 2 && a && b && a->type.width == b->type.width;
                };
                switch (e.op) {
                    case CO::Add:
                    case CO::Sub:
                    case CO::Mul:
                    case CO::Div:
                    case CO::Mod:
                    case CO::And:
                    case CO::Or:
                    case CO::Xor:
                    case CO::Shl:
                    case CO::Shr:
                    case CO::AShr:
                        if (!same() || a->type.width != e.type.width)
                            bad(where, "operands need the result's width");
                        break;
                    case CO::Not:
                        if (n != 1 || !a || a->type.width != e.type.width)
                            bad(where, "not needs one operand of the result's width");
                        break;
                    case CO::Eq:
                    case CO::Ne:
                    case CO::Lt:
                    case CO::Le:
                    case CO::Gt:
                    case CO::Ge:
                        if (!same() || !condition(e.type))
                            bad(where,
                                "a comparison needs two operands of one width and gives u2<1>");
                        break;
                    case CO::Select: bad(where, "only a reduction selects an element"); break;
                    case CO::CheckedState:
                        if (n != 2 || !a || !b || a->type != e.type || !condition(b->type))
                            bad(where, "checked state needs its typed value and a u2<1> validity");
                        break;
                    case CO::BoolAnd:
                    case CO::BoolOr:
                    case CO::Implies:
                        if (n != 2 || !a || !b || !condition(a->type) || !condition(b->type) ||
                            !condition(e.type))
                            bad(where, "a Boolean operator takes and gives u2<1>");
                        break;
                    case CO::BoolNot:
                        if (n != 1 || !a || !condition(a->type) || !condition(e.type))
                            bad(where, "! takes and gives u2<1>");
                        break;
                    case CO::Conditional:
                        if (n != 3 || !a || !condition(a->type) || !operand(1) || !operand(2) ||
                            operand(1)->type.width != e.type.width ||
                            operand(2)->type.width != e.type.width)
                            bad(where, "the conditional needs a condition and two operands of the "
                                       "result's width");
                        break;
                    case CO::Extract:
                        if (n != 1 || !a || e.index + e.type.width > a->type.width)
                            bad(where, "a part selection must lie inside its operand");
                        break;
                    case CO::Concat: {
                        std::uint64_t width = 0;
                        for (std::size_t k = 0; k < n; ++k)
                            if (const auto* o = operand(k)) width += o->type.width;
                        if (n < 2 || width != e.type.width)
                            bad(where, "a concatenation's width is its operands' sum");
                        break;
                    }
                    case CO::ZeroExtend:
                    case CO::SignExtend:
                        if (n != 1 || !a || a->type.width > e.type.width)
                            bad(where, "an extension widens its operand");
                        break;
                    case CO::Inside: {
                        bool ok = n >= 3 && n % 2 == 1 && a && condition(e.type);
                        for (std::size_t k = 1; ok && k < n; ++k)
                            ok = operand(k) && operand(k)->type.width == a->type.width;
                        if (!ok)
                            bad(where,
                                "inside needs a subject and bounds of its width and gives u2<1>");
                        break;
                    }
                    case CO::Dist: {
                        bool ok = n >= 4 && (n - 1) % 3 == 0 && a && condition(e.type) &&
                                  e.spread.size() == (n - 1) / 3;
                        for (std::size_t k = 1; ok && k < n; ++k)
                            ok = operand(k) &&
                                 ((k % 3 == 0) || operand(k)->type.width == a->type.width);
                        bool rest = false;  // One item can be default, all of the type.
                        for (std::size_t k = 0; ok && k < e.spread.size(); ++k) {
                            ok = e.spread[k] <= 2;
                            if (e.spread[k] != 2) continue;
                            ok = !rest && operand(1 + 3 * k)->kind == Kind::Constant &&
                                 operand(2 + 3 * k)->kind == Kind::Constant;
                            rest = true;
                        }
                        if (!ok)
                            bad(where,
                                "dist needs a subject, bounds of its width and a weight per item");
                        break;
                    }
                }
                break;
            }
        }
    }
    const auto& sets = d.constraintSets;
    std::set<std::uint32_t> owned;  // The static variables of the sets before.
    for (std::size_t i = 0; i < sets.size(); ++i) {
        const auto& s = sets[i];
        const std::string where = "constraint set " + std::to_string(i);
        // No list of elements, which has no value.
        const auto row = [&](ConstraintExprId id) {
            return id.index() < rows.size() && !isElementList(rows[id.index()]) ? &rows[id.index()]
                                                                                : nullptr;
        };
        for (const auto& block : s.blocks)
            for (const auto& item : block.items) {
                if (const auto* e = row(item.expr); e == nullptr || !condition(e->type))
                    bad(where, "an item needs a condition row");
                // The types of the loop variables, outermost first.
                std::vector<Type> variables;
                const auto within = [&](ConstraintExprId from, const std::vector<Type>& around) {
                    checkLoops(d, s, from, around, named,
                               [&](const std::string& message) { bad(where, message); });
                };
                for (const auto& loop : item.loops) {
                    const auto* array =
                        loop.count == kNone ? loopedArray(d, loop.path, named) : nullptr;
                    const auto* count = loop.path.empty() ? row(loop.count) : nullptr;
                    if (array == nullptr && (count == nullptr || count->type != s2(32)))
                        bad(where, "a loop needs a path to an array or a count of type int");
                    if (count != nullptr) within(loop.count, variables);
                    variables.push_back(array != nullptr ? loopVariable(d, *array) : s2(32));
                }
                if (item.guards != 0) {
                    const auto* guarded = item.soft ? row(item.expr) : nullptr;
                    for (std::uint32_t k = 0; k < item.guards && guarded != nullptr; ++k)
                        guarded = guarded->kind == Kind::Operation && guarded->op == CO::Implies &&
                                          guarded->operands.size() == 2
                                      ? row(guarded->operands[1])
                                      : nullptr;
                    if (guarded == nullptr)
                        bad(where, "the conditions of a soft item are implications around it");
                }
                if (item.disables != kNone) {
                    const auto* target = row(item.disables);
                    if (item.soft || target == nullptr ||
                        (target->kind != Kind::Random && target->kind != Kind::Slot &&
                         target->kind != Kind::Size && target->kind != Kind::Element))
                        bad(where, "disable soft names a random variable, the size of an array or "
                                   "an element, and is not soft");
                }
                within(item.expr, variables);
                if (item.disables != kNone) within(item.disables, variables);
            }
        const auto checkOrders = [&](const auto& orders) {
            const auto message = constraintOrderError(d, orders);
            if (!message.empty()) bad(where, std::string(message));
        };
        checkOrders(s.orders);
        for (const auto& block : s.blocks) {
            if (s.owner == kNone && !block.orders.empty())
                bad(where, "block ordering needs a declaring class");
            if (block.offSlot != kNone &&
                (s.owner == kNone || block.offSlot.index() >= d.slots.size() ||
                 d.slots[block.offSlot.index()].type != u2(1) ||
                 !d.slots[block.offSlot.index()].dims.empty()))
                bad(where, "the mode of a static block is a scalar slot of a declaring class");
            checkOrders(block.orders);
        }
        // Domains: one per random variable, each none or a condition row.
        const auto count = s.owner != kNone ? s.variables.size()
                           : s.named        ? s.fields.size()
                                            : std::size_t{s.references};
        if (!s.domains.empty() && s.domains.size() != count)
            bad(where, "domains need one entry per random variable");
        for (std::size_t k = 0; k < s.domains.size(); ++k) {
            const auto id = s.domains[k];
            if (id == kNone) continue;
            if (const auto* e = row(id); e == nullptr || !condition(e->type))
                bad(where, "a domain needs a condition row");
            // Of an array: its loop variables are the indices of an element.
            std::vector<Type> indices;
            auto field = ClassFieldId{s.owner, k < s.variables.size() ? s.variables[k] : kNone};
            if (s.named && k < s.fields.size()) field = s.fields[k];
            if (field.declaring.index() < d.classes.size() &&
                field.index < d.classes[field.declaring.index()].fields.size()) {
                const auto& f = d.classes[field.declaring.index()].fields[field.index];
                indices.assign(f.dims.size(), s2(32));
                if (containerOf(d, f) != nullptr) indices.push_back(loopVariable(d, f));
            }
            checkLoops(d, s, id, indices, named,
                       [&](const std::string& message) { bad(where, message); });
        }
        if (!s.variableTypes.empty() &&
            (s.owner != kNone || s.variableTypes.size() != s.references))
            bad(where, "variable types belong to a variable set, one per reference");
        for (const auto t : s.variableTypes)
            if (!randomFieldType(t)) bad(where, "a variable of a variable set is integral");
        // The named variables of an inline set (18.11).
        if (s.named ? s.owner != kNone || s.references != 0 : !s.fields.empty())
            bad(where, "named variables belong to an inline set");
        for (std::size_t k = 0; k < s.fields.size(); ++k) {
            const auto id = s.fields[k];
            if (id.declaring.index() >= d.classes.size() ||
                id.index >= d.classes[id.declaring.index()].fields.size() ||
                !randomField(d, d.classes[id.declaring.index()].fields[id.index]))
                bad(where, "a named variable is a field that can be random");
            if (std::find(s.fields.begin(), s.fields.begin() + static_cast<std::ptrdiff_t>(k),
                          id) != s.fields.begin() + static_cast<std::ptrdiff_t>(k))
                bad(where, "a variable is named once");
        }
        std::set<std::uint32_t> inCall;  // The static variables of an inline set.
        if (s.owner == kNone && !s.named && !s.statics.empty())
            bad(where, "static random variables belong to a class or are named in the call");
        for (const auto& variable : s.statics) {
            const auto scalar = [&](SlotId slot) {
                return slot.index() < d.slots.size() && d.slots[slot.index()].dims.empty()
                           ? d.slots[slot.index()].type
                           : voidType();
            };
            const auto type = scalar(variable.slot);
            if (!randomFieldType(type) ||
                !(s.owner == kNone ? inCall : owned).insert(variable.slot.index()).second)
                bad(where, "a static random variable is an integral scalar slot of one class");
            if (s.owner == kNone) {
                // One that is declared rand is as its class has it.
                StaticRandom known{variable.slot, kNone, kNone, variable.domain};
                for (const auto& set : sets)
                    for (const auto& one : set.statics)
                        if (set.owner != kNone && one.slot == variable.slot) known = one;
                if (variable != known)
                    bad(where, "a named static variable is not as its class has it");
            } else if (scalar(variable.offSlot) != u2(1)) {
                bad(where, "the mode of a static random variable is a scalar slot of one bit");
            }
            if (variable.cycleSlot != kNone &&
                (type.width > 16 || scalar(variable.cycleSlot) != cycleSets(type) ||
                 scalar(SlotId{variable.cycleSlot.index() + 1}) != Type{TypeKind::String, 0}))
                bad(where, "a static randc variable needs slots for its history");
            if (variable.domain == kNone) continue;
            if (const auto* e = row(variable.domain); e == nullptr || !condition(e->type))
                bad(where, "a domain needs a condition row");
            checkLoops(d, s, variable.domain, {}, named,
                       [&](const std::string& message) { bad(where, message); });
        }
        if (s.owner == kNone) {
            if (!s.cycleStorage.empty()) bad(where, "cyclic history belongs to an object set");
            if (!s.elementModes.empty())
                bad(where, "the modes of elements belong to an object set");
            if (s.base != kNone || !s.variables.empty())
                bad(where, "an inline or variable set has no class part");
            continue;
        }
        if (s.owner.index() >= d.classes.size()) {
            bad(where, "owner out of range");
            continue;
        }
        const auto& cls = d.classes[s.owner.index()];
        if (cls.constraints != ConstraintSetId{static_cast<std::uint32_t>(i)})
            bad(where, "the owner names another set");
        const auto baseSet = cls.base != kNone && cls.base.index() < d.classes.size()
                                 ? d.classes[cls.base.index()].constraints
                                 : ConstraintSetId{kNone};
        if (s.base != baseSet) bad(where, "the base set must be the base class's");
        std::uint32_t declared = 0;
        for (std::uint32_t f = 0; f < cls.fields.size(); ++f)
            if (cls.fields[f].random) {
                if (declared >= s.variables.size() || s.variables[declared] != f)
                    bad(where, "the variables are the owner's rand fields in order");
                ++declared;
            }
        if (declared != s.variables.size())
            bad(where, "the variables are the owner's rand fields in order");
        const auto mode = [&](std::uint32_t field, std::size_t bits) {
            return field < cls.fields.size() &&
                   cls.fields[field].type ==
                       u2(static_cast<std::uint32_t>(std::max<std::size_t>(bits, 1))) &&
                   cls.fields[field].dims.empty() && !cls.fields[field].random;
        };
        if (!s.cycleStorage.empty()) {
            if (s.cycleStorage.size() != s.variables.size())
                bad(where, "cyclic history corresponds to the declared random fields");
            for (std::size_t k = 0; k < std::min(s.cycleStorage.size(), s.variables.size()); ++k) {
                const auto storage = s.cycleStorage[k];
                if (storage == kNone) continue;
                const auto variable = s.variables[k];
                // Two sets of its values and the text of its constraints. The
                // sets are in the field up to eight bits, else in the one
                // element of a queue. Those of an array of fixed size have its
                // dimensions, and those of a container are the elements of a
                // queue, or with the keys of an associative one.
                const auto valid = [&] {
                    if (variable >= cls.fields.size() || storage + 1U >= cls.fields.size())
                        return false;
                    const auto& random = cls.fields[variable];
                    const auto& history = cls.fields[storage];
                    const auto& text = cls.fields[storage + 1];
                    const auto* const row = containerOf(d, random);
                    const auto value = row != nullptr ? row->value : random.type;
                    const auto one = [&](const ClassField& field) -> std::optional<Type> {
                        if (!isContainer(field.type) || field.type.detail.index() >= d.types.size())
                            return std::nullopt;
                        return d.types[field.type.detail.index()].value;
                    };
                    const auto beside = [&](const ClassField& field) {
                        if (row == nullptr || !isContainer(field.type)) return false;
                        const auto& own = d.types[field.type.detail.index()];
                        return random.type.kind == TypeKind::Assoc
                                   ? field.type.kind == TypeKind::Assoc &&
                                         own.keyParts == row->keyParts
                                   : field.type.kind == TypeKind::Queue;
                    };
                    const Type string{TypeKind::String, 0};
                    if (!randomFieldType(value) || value.width > 16) return false;
                    const auto sets = cycleSets(value);
                    const bool held = row != nullptr     ? one(history) == sets && beside(history)
                                      : value.width <= 8 ? history.type == sets
                                                         : history.type.kind == TypeKind::Queue &&
                                                               one(history) == sets;
                    const bool told =
                        row != nullptr ? one(text) == string && beside(text) : text.type == string;
                    return held && told && history.dims == random.dims &&
                           text.dims == random.dims && !history.random && !text.random &&
                           storage != s.randModeField && storage != s.constraintModeField &&
                           history.name == "$randc." + std::to_string(variable) &&
                           text.name == "$randc.constraints." + std::to_string(variable);
                };
                if (!valid()) bad(where, "invalid cyclic variable or history field");
            }
        }
        if (!s.elementModes.empty() && s.elementModes.size() != s.variables.size())
            bad(where, "the modes of elements correspond to the declared random fields");
        for (std::size_t k = 0; k < std::min(s.elementModes.size(), s.variables.size()); ++k)
            if (s.elementModes[k] != kNone && !elementModeField(d, cls, s, k))
                bad(where, "the modes of elements are a queue of bits beside a random array");
        if (!mode(s.randModeField, s.variables.size()) ||
            !mode(s.constraintModeField, s.blocks.size()))
            bad(where, "the mode fields need one bit per variable and per block");
        for (std::size_t b = 0; b < s.blocks.size(); ++b)
            if (s.blocks[b].modeBit != b) bad(where, "block mode bits follow declaration order");
    }
    for (std::size_t c = 0; c < d.classes.size(); ++c) {
        const auto set = d.classes[c].constraints;
        if (set != kNone && (set.index() >= sets.size() ||
                             sets[set.index()].owner != ClassId{static_cast<std::uint32_t>(c)}))
            errors.push_back({"class " + std::to_string(c), "its constraint set must name it"});
        for (const auto& f : d.classes[c].fields) {
            if (!f.random) continue;
            const bool ok = randomField(d, f);
            if (!ok)
                errors.push_back({"class " + std::to_string(c),
                                  "a rand field must be integral or a class handle, or an array "
                                  "or a container of them"});
        }
    }
    return errors;
}

std::string_view randomizeArgumentError(const Design& d, ConstraintSetId set,
                                        std::span<const Type> operands) {
    if (set == kNone) return {};
    constexpr std::string_view mismatch = "the set's arguments do not match the operands";
    if (set.index() >= d.constraintSets.size()) return mismatch;
    std::vector<bool> seen(d.constraintExprs.size(), false);
    std::vector<ConstraintExprId> pending;
    const auto& s = d.constraintSets[set.index()];
    for (const auto& block : s.blocks)
        for (const auto& item : block.items) {
            pending.push_back(item.expr);
            if (item.disables != kNone) pending.push_back(item.disables);
            for (const auto& loop : item.loops)
                if (loop.count != kNone) pending.push_back(loop.count);
        }
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        if (id.index() >= seen.size() || seen[id.index()]) continue;
        seen[id.index()] = true;
        const auto& e = d.constraintExprs[id.index()];
        if (e.kind == ConstraintExpr::Kind::Argument) {
            if (e.index >= operands.size()) return mismatch;
            // An operand of a function is a whole value of any type.
            const auto type = operands[e.index];
            if (type != e.type && (!isIntegral(type) || wordType(type, e.word) != e.type))
                return "an argument has another type than the set reads";
        }
        for (const auto o : e.operands)
            pending.push_back(o);
    }
    return {};
}

}  // namespace kirimasim::sir
