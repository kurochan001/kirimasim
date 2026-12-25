// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "fsm_pragmas.h"
#include "kirimasim/sir/code_coverage.h"
#include "lower_expr_helpers.h"
#include "slang/ast/symbols/SubroutineSymbols.h"

namespace kirimasim::front {
namespace {
using Expr = ast::Expression;
using Symbol = ast::Symbol;
using WordList = std::vector<std::uint64_t>;
struct UnsignedLess {
    bool operator()(const WordList& a, const WordList& b) const {
        return std::lexicographical_compare(a.rbegin(), a.rend(), b.rbegin(), b.rend());
    }
};
using Values = std::set<WordList, UnsignedLess>;

bool edgeControlled(const ast::ProceduralBlockSymbol& block) {
    using K = ast::ProceduralBlockKind;
    if (block.procedureKind == K::AlwaysFF) return true;
    if (block.procedureKind != K::Always) return false;
    const auto* timed = block.getBody().as_if<ast::TimedStatement>();
    if (!timed) return false;
    const auto edge = [](const ast::TimingControl* control) {
        const auto* event = control->as_if<ast::SignalEventControl>();
        return event && event->edge != ast::EdgeKind::None;
    };
    if (const auto* list = timed->timing.as_if<ast::EventListControl>())
        return std::ranges::any_of(list->events, edge);
    return edge(&timed->timing);
}

const Symbol* direct(const Expr& e) {
    const auto& value = e.unwrapImplicitConversions();
    if (const auto* name = value.as_if<ast::NamedValueExpression>()) return &name->symbol;
    return nullptr;
}

struct Target {
    const Symbol* symbol;
    bool partial;
};

Target target(const Expr& e) {
    const auto* x = &e.unwrapImplicitConversions();
    const auto* whole = x;
    for (;;) {
        if (const auto* select = x->as_if<ast::ElementSelectExpression>())
            x = &select->value();
        else if (const auto* part = x->as_if<ast::RangeSelectExpression>())
            x = &part->value();
        else if (const auto* member = x->as_if<ast::MemberAccessExpression>())
            x = &member->value();
        else
            return {direct(*x), whole != x};
        x = &x->unwrapImplicitConversions();
    }
}

struct Arm {
    const ast::CaseStatement* statement;
    std::size_t item;  // items.size() denotes default.
};

struct Path {
    std::vector<const Expr*> conditions;
    std::vector<Arm> cases;
    bool reads(const Symbol& q) const {
        bool found = false;
        auto find = ast::makeVisitor([&](auto&, const ast::NamedValueExpression& name) {
            if (&name.symbol == &q) found = true;
        });
        for (const auto* e : conditions) {
            e->visit(find);
            if (found) return true;
        }
        return false;
    }
    // Only the innermost matching selector restricts an arc's sources.
    const Arm* source(const Symbol& q) const {
        for (auto i = cases.rbegin(); i != cases.rend(); ++i)
            if (direct(i->statement->expr) == &q) return &*i;
        return nullptr;
    }
};

struct Write {
    const Expr* value;  // A compound update or increment is computed.
    bool edge, partial;
    Path path;
};

struct Signal {
    std::vector<Write> writes;
    std::vector<const ast::CaseStatement*> selectors;
    bool element = false;
};

// Collect syntax that survives elaboration, independently of the processes
// that the optimizer will retain. Keys are for lookup only.
struct Survey {
    std::vector<const ast::VariableSymbol*> declarations;
    std::map<const Symbol*, Signal> signals;
    Path path;
    bool edge = false;

    void write(const Expr& lhs, const Expr* rhs, bool part = false) {
        if (auto* concat = lhs.as_if<ast::ConcatenationExpression>()) {
            for (const auto* operand : concat->operands())
                write(*operand, rhs, true);
            return;
        }
        const auto [symbol, partial] = target(lhs);
        if (symbol) signals[symbol].writes.push_back({rhs, edge, partial || part, path});
    }

    template <class Node> void scan(const Node& root) {
        auto visitor = ast::makeVisitor(
            [&](auto&, const ast::ProceduralAssignStatement&) {
                // A force overrides the stored value. It is sampled at run time.
            },
            [&](auto& self, const ast::AssignmentExpression& a) {
                write(a.left(), a.isCompound() ? nullptr : &a.right());
                self.visitDefault(a);
            },
            [&](auto& self, const ast::UnaryExpression& u) {
                using U = ast::UnaryOperator;
                if (u.op == U::Preincrement || u.op == U::Predecrement ||
                    u.op == U::Postincrement || u.op == U::Postdecrement)
                    write(u.operand(), nullptr);
                self.visitDefault(u);
            },
            [&](auto& self, const ast::ConditionalStatement& s) {
                const auto size = path.conditions.size();
                for (const auto& c : s.conditions)
                    path.conditions.push_back(c.expr);
                self.visitDefault(s);
                path.conditions.resize(size);
            },
            [&](auto& self, const ast::PatternCaseStatement& s) {
                // Its items are not values of a state: they only make the
                // writes depend on the expression.
                const auto size = path.conditions.size();
                path.conditions.push_back(&s.expr);
                self.visitDefault(s);
                path.conditions.resize(size);
            },
            [&](auto& self, const ast::CaseStatement& s) {
                const auto [symbol, part] = target(s.expr);
                if (symbol) {
                    signals[symbol].element |= part;
                    signals[symbol].selectors.push_back(&s);
                }
                const auto size = path.conditions.size();
                s.expr.visit(self);
                path.conditions.push_back(&s.expr);
                for (std::size_t i = 0; i < s.items.size(); ++i) {
                    for (const auto* e : s.items[i].expressions) {
                        e->visit(self);
                        path.conditions.push_back(e);
                    }
                    path.cases.push_back({&s, i});
                    s.items[i].stmt->visit(self);
                    path.cases.pop_back();
                    path.conditions.resize(size + 1);
                }
                if (s.defaultCase) {
                    path.cases.push_back({&s, s.items.size()});
                    s.defaultCase->visit(self);
                    path.cases.pop_back();
                }
                path.conditions.resize(size);
            });
        root.visit(visitor);
    }

    void collect(const ast::Scope& scope) {
        using S = ast::SymbolKind;
        for (const auto& m : scope.members()) {
            switch (m.kind) {
                case S::Variable: {
                    const auto& v = m.as<ast::VariableSymbol>();
                    if (v.lifetime == ast::VariableLifetime::Static &&
                        !v.flags.has(ast::VariableFlags::CompilerGenerated))
                        declarations.push_back(&v);
                    break;
                }
                case S::ProceduralBlock: {
                    const auto& block = m.as<ast::ProceduralBlockSymbol>();
                    edge = edgeControlled(block);
                    scan(block.getBody());
                    edge = false;
                    break;
                }
                case S::ContinuousAssign:
                    scan(m.as<ast::ContinuousAssignSymbol>().getAssignment());
                    break;
                case S::Net:
                    if (const auto* init = m.as<ast::NetSymbol>().getInitializer())
                        signals[&m].writes.push_back({init, false, false, {}});
                    break;
                case S::Subroutine: scan(m.as<ast::SubroutineSymbol>().getBody()); break;
                case S::GenerateBlock: {
                    const auto& g = m.as<ast::GenerateBlockSymbol>();
                    if (!g.isUninstantiated) collect(g);
                    break;
                }
                case S::GenerateBlockArray:
                    for (const auto* g : m.as<ast::GenerateBlockArraySymbol>().entries)
                        if (!g->isUninstantiated) collect(*g);
                    break;
                default: break;
            }
        }
    }
};

WordList words(const slang::SVInt& value, std::uint32_t width) {
    const auto sized = value.resize(width);
    return {sized.getRawPtr(), sized.getRawPtr() + (width - 1) / 64 + 1};
}

/// A machine with these states and no arcs yet.
sir::CodeFsm catalog(sir::Design& design, const Values& states, std::uint32_t width, bool four) {
    sir::CodeFsm f;
    f.other = width >= 32 || states.size() < (UINT32_C(1) << width);
    f.unknown = four;
    for (const auto& bits : states) {
        f.states.emplace_back(static_cast<std::uint32_t>(design.constants.size()));
        design.constants.push_back({sir::u2(width), bits, {}});
    }
    return f;
}

struct ConstantWrite {
    WordList value;
    const Arm* source;
};

struct Machine {
    const ast::VariableSymbol& q;
    const Signal& signal;
    std::uint32_t width;
    const Symbol* next = nullptr;
    bool computed = false;
    bool readsSelf = false;
    Values written;
    std::vector<ConstantWrite> assignments;

    // The arms of a select are separate writes under the select condition.
    template <class Eval>
    void examine(const Write& w, const Expr* rhs, bool toNext, bool reads, Eval& eval) {
        if (!rhs) {
            computed = true;
            return;
        }
        const auto& e = rhs->unwrapImplicitConversions();
        if (const auto* select = e.as_if<ast::ConditionalExpression>()) {
            Path condition;
            for (const auto& item : select->conditions)
                condition.conditions.push_back(item.expr);
            reads = reads || condition.reads(q);
            examine(w, &select->left(), toNext, reads, eval);
            examine(w, &select->right(), toNext, reads, eval);
            return;
        }
        if (const auto cv = eval(*rhs); cv && cv->isInteger()) {
            if (reads || w.path.reads(q)) readsSelf = true;
            if (!cv->integer().hasUnknown()) {
                const auto value = words(cv->integer(), width);
                written.insert(value);
                assignments.push_back({value, w.path.source(q)});
            }
            return;
        }
        const auto* source = direct(e);
        if (source == &q || (source && source == next)) return;
        if (!source || toNext || next)
            computed = true;
        else
            next = source;
    }

    template <class Eval> std::string recognize(const Survey& survey, Eval& eval) {
        if (signal.element || q.getType().isUnpackedArray() || !q.getType().isIntegral() ||
            (q.getType().isPackedArray() && (q.getType().getArrayElementType()->isEnum() ||
                                             q.getType().getArrayElementType()->isPackedArray())))
            return "array";
        if (std::ranges::any_of(signal.writes, [](const auto& w) { return !w.edge; }))
            return "mixed";
        if (std::ranges::any_of(signal.writes, &Write::partial)) return "partial";
        for (const auto& w : signal.writes)
            examine(w, w.value, false, false, eval);
        if (next) {
            const auto it = survey.signals.find(next);
            if (it == survey.signals.end() || it->second.writes.empty()) return "computed";
            const auto& writes = it->second.writes;
            if (std::ranges::any_of(writes, &Write::partial)) return "partial";
            if (std::ranges::any_of(writes, &Write::edge)) return "computed";
            readsSelf = false;
            for (const auto& w : writes)
                examine(w, w.value, true, false, eval);
        }
        if (computed) return "computed";
        if (!readsSelf) return "no-self";
        if (written.size() < 2) return "one-value";
        return {};
    }

    // What the writes give, for a register whose states a pragma names: some
    // of them can have computed values.
    template <class Eval> void follow(const Survey& survey, const Symbol* nextState, Eval& eval) {
        next = nextState;
        const auto all = [&](const Signal& s, bool toNext) {
            for (const auto& w : s.writes)
                if (!w.partial) examine(w, w.value, toNext, false, eval);
        };
        all(signal, false);
        if (const auto it = survey.signals.find(next); next && it != survey.signals.end())
            all(it->second, true);
    }

    /// The states are `named`, or else those that the values, the type and the
    /// selections of the register show.
    template <class Eval>
    sir::CodeFsm binding(sir::Design& design, sir::SlotId slot, const Values& named,
                         Eval& eval) const {
        auto states = named.empty() ? written : named;
        if (const auto* type = q.getType().getCanonicalType().as_if<ast::EnumType>();
            type && named.empty()) {
            for (const auto& member : type->values()) {
                const auto& cv = member.getValue();
                if (cv.isInteger() && !cv.integer().hasUnknown())
                    states.insert(words(cv.integer(), width));
            }
        }
        struct Items {
            Values named;
            std::vector<std::optional<Values>> byArm;
        };
        std::map<const ast::CaseStatement*, Items> choices;
        for (const auto* s : signal.selectors) {
            auto& items = choices[s];
            for (const auto& item : s->items) {
                Values known;
                bool all = true;
                for (const auto* expr : item.expressions) {
                    const auto cv = eval(*expr);
                    if (!cv || !cv->isInteger() || cv->integer().hasUnknown()) {
                        all = false;
                        continue;
                    }
                    known.insert(words(cv->integer(), width));
                }
                items.named.insert(known.begin(), known.end());
                if (all)
                    items.byArm.emplace_back(std::move(known));
                else
                    items.byArm.emplace_back(std::nullopt);
            }
            if (named.empty()) states.insert(items.named.begin(), items.named.end());
        }

        auto f = catalog(design, states, width, sir::isFourState(design.slot(slot).type));
        f.slot = slot;
        std::map<WordList, std::uint32_t, UnsignedLess> index;
        for (const auto& bits : states)
            index.emplace(bits, static_cast<std::uint32_t>(index.size()));
        std::set<sir::CodeArc> arcs;
        for (const auto& write : assignments) {
            const auto found = index.find(write.value);
            if (found == index.end()) continue;  // Not one of the named states.
            const auto to = found->second;
            const auto* arm = write.source;
            const auto* items = arm ? &choices.at(arm->statement) : nullptr;
            for (const auto& [bits, from] : index) {
                if (from == to) continue;
                if (items) {
                    if (arm->item == items->byArm.size()) {
                        if (items->named.contains(bits)) continue;
                    } else {
                        const auto& selected = items->byArm[arm->item];
                        if (selected && !selected->contains(bits)) continue;
                    }
                }
                arcs.insert({from, to});
            }
        }
        f.arcs.assign(arcs.begin(), arcs.end());
        return f;
    }
};

bool enumElement(const ast::Type& type) {
    const auto* t = &type;
    while (t->isArray())
        t = t->getArrayElementType();
    return t->isEnum();
}
/// The machines that the pragmas of a definition describe (IEEE 1800-2023 40.4)
/// in one of its instances.
template <class Found, class SlotOf, class Eval, class Warn> struct Described {
    sir::Design& design;
    const ast::InstanceBodySymbol& body;
    const FsmPragmas& pragmas;
    const Survey& survey;
    SlotOf& slotOf;  ///< The slot of a variable, or nothing.
    Eval& eval;
    Warn& warn;
    std::set<const Symbol*> whole;  ///< The registers that a pragma named as they are.

    std::optional<Found> machine(const StateVectorPragma& pragma) {
        Found found;
        found.name = pragma.name.empty() ? pragma.signals.front() : pragma.name;
        found.place = pragma.location;
        const ast::VariableSymbol* q = nullptr;
        std::uint32_t width = 0;
        bool four = false;
        for (const auto name : pragma.signals) {
            q = nullptr;
            if (const Symbol* symbol = body.find(name)) q = symbol->as_if<ast::VariableSymbol>();
            if (q == nullptr) {
                warn(pragma, "names no variable '" + std::string(name) + "' of this scope");
                return {};
            }
            if (!q->getType().isIntegral()) {
                found.reason = "array";
                continue;
            }
            found.registers.push_back(q);
            if (pragma.range)
                found.range = slang::ConstantRange(static_cast<std::int32_t>(pragma.range->first),
                                                   static_cast<std::int32_t>(pragma.range->second));
            auto part = bitsOf(*q, pragma);
            if (!part) {
                warn(pragma, "selects bits that '" + std::string(name) + "' does not have");
                return {};
            }
            const auto slot = slotOf(*q);
            if (!slot || design.slot(*slot).kind != sir::SlotKind::Var ||
                design.slot(*slot).driverOf != sir::kNone) {
                found.reason = "no-storage";
                continue;
            }
            part->slot = *slot;
            four = four || sir::isFourState(design.slot(*slot).type);
            width += part->width;
            found.fsm.parts.push_back(*part);
        }
        const bool alone = pragma.signals.size() == 1 && !pragma.range;
        // Another pragma names this register already.
        if (alone && !whole.insert(q).second) return {};
        const auto enumeration = enumerationOf(pragma, alone ? q : nullptr);
        if (enumeration.empty())
            warn(pragma, "has no enumeration name, and no declaration gives it");
        if (alone) found.place = q->location;
        if (!found.reason.empty()) return found;
        const auto states = valuesOf(enumeration, width);
        if (states.empty()) {
            found.reason = "no-state";
        } else if (alone) {
            const auto it = survey.signals.find(q);
            const Signal unwritten;
            Machine writes{*q, it == survey.signals.end() ? unwritten : it->second, width};
            writes.follow(survey, nextOf(*q, enumeration), eval);
            found.fsm = writes.binding(design, found.fsm.parts.front().slot, states, eval);
        } else {
            auto parts = std::move(found.fsm.parts);
            found.fsm = catalog(design, states, width, four);
            found.fsm.parts = std::move(parts);
        }
        return found;
    }

private:
    /// The bits of a register that the pragma names; its slot is not set.
    static std::optional<sir::CodeFsmPart> bitsOf(const ast::VariableSymbol& q,
                                                  const StateVectorPragma& pragma) {
        const auto& type = q.getType();
        if (!pragma.range) return sir::CodeFsmPart{sir::kNone, 0, type.getBitWidth()};
        const auto range = type.getFixedRange();
        const slang::ConstantRange select(static_cast<std::int32_t>(pragma.range->first),
                                          static_cast<std::int32_t>(pragma.range->second));
        if (!range.contains(select) ||
            (select.left != select.right && select.isDescending() != range.isDescending()))
            return {};
        // An element of a packed array has more than one bit.
        const auto element = static_cast<std::uint32_t>(type.getBitWidth() / range.width());
        return sir::CodeFsmPart{
            sir::kNone, static_cast<std::uint32_t>(range.translateIndex(select.right)) * element,
            static_cast<std::uint32_t>(select.width()) * element};
    }

    // The declaration of the register gives the name that the pragma leaves out (40.4.1).
    std::string_view enumerationOf(const StateVectorPragma& pragma, const Symbol* q) const {
        if (!pragma.enumeration.empty() || q == nullptr) return pragma.enumeration;
        for (const auto& d : pragmas.declarations)
            if (d.first == q->name || d.second == q->name) return d.enumeration;
        return {};
    }

    /// The signal declared with the register, or with its enumeration name (40.4.4, 40.4.6).
    const Symbol* nextOf(const Symbol& q, std::string_view enumeration) const {
        for (const auto& d : pragmas.declarations) {
            if (d.enumeration != enumeration) continue;
            const auto other = d.first == q.name ? d.second : d.first;
            if (!other.empty() && other != q.name) return body.find(other);
        }
        return nullptr;
    }

    /// The parameters of an enumeration name, without the values that the
    /// register cannot hold (40.4.5).
    Values valuesOf(std::string_view enumeration, std::uint32_t width) const {
        Values values;
        const auto named = pragmas.states.find(enumeration);
        if (enumeration.empty() || named == pragmas.states.end()) return values;
        for (const auto name : named->second) {
            const Symbol* symbol = body.find(name);
            const auto* parameter = symbol ? symbol->as_if<ast::ParameterSymbol>() : nullptr;
            if (parameter == nullptr || !parameter->getValue().isInteger()) continue;
            const auto& value = parameter->getValue().integer();
            const auto bits =
                value.isNegative() ? value.getMinRepresentedBits() : value.getActiveBits();
            if (!value.hasUnknown() && bits <= width) values.insert(words(value, width));
        }
        return values;
    }
};

}  // namespace

std::vector<Lowerer::StateMachine>& Lowerer::stateMachines(sir::InstanceId id) {
    const auto [known, added] = stateMachines_.try_emplace(id);
    auto& machines = known->second;
    const auto* instance = instanceSyms_[id.index()]->as_if<ast::InstanceSymbol>();
    if (!added || instance == nullptr) return machines;
    Survey survey;
    survey.collect(instance->body);
    const auto* saved = std::exchange(evalSymbol_, instance);
    const auto eval = [&](const Expr& e) { return constantValue(e); };
    const auto* text = instance->getDefinition().getSyntax();
    auto described = fsmPragmas_.find(text);
    if (described == fsmPragmas_.end())
        described = fsmPragmas_.emplace(text, text ? findFsmPragmas(*text) : FsmPragmas{}).first;
    const auto& pragmas = described->second;
    for (const auto& pragma : pragmas.vectors)
        if (pragma.malformed)
            warning(pragma.location, "this comment is no state_vector pragma (IEEE 1800-2023 "
                                     "40.4.1 to 40.4.3)");
    // Pragmas take the place of what kirimasim finds itself (40.4).
    if (!std::ranges::all_of(pragmas.vectors, &StateVectorPragma::malformed)) {
        const auto slotOf = [&](const Symbol& q) -> std::optional<sir::SlotId> {
            const auto it = slots_.find(&q);
            return it == slots_.end() ? std::nullopt : std::optional(it->second);
        };
        const auto warn = [&](const StateVectorPragma& pragma, const std::string& what) {
            warning(pragma.location, "the state_vector pragma " + what);
        };
        Described<StateMachine, decltype(slotOf), decltype(eval), decltype(warn)> from{
            design_, instance->body, pragmas, survey, slotOf, eval, warn, {}};
        for (const auto& pragma : pragmas.vectors)
            if (!pragma.malformed)
                if (auto found = from.machine(pragma)) machines.push_back(std::move(*found));
        evalSymbol_ = saved;
        return machines;
    }
    for (const auto* symbol : survey.declarations) {
        const auto it = survey.signals.find(symbol);
        if (it == survey.signals.end()) continue;
        const auto& s = it->second;
        if ((!enumElement(symbol->getType()) && s.selectors.empty()) ||
            !std::ranges::any_of(s.writes, &Write::edge))
            continue;
        Machine machine{*symbol, s, symbol->getType().getBitWidth()};
        auto& found = machines.emplace_back();
        found.name = symbol->name;
        found.place = symbol->location;
        found.registers.push_back(symbol);
        found.reason = machine.recognize(survey, eval);
        const auto slot = slots_.find(symbol);
        if (found.reason.empty() && slot == slots_.end()) found.reason = "no-storage";
        if (found.reason.empty()) found.fsm = machine.binding(design_, slot->second, {}, eval);
    }
    evalSymbol_ = saved;
    return machines;
}

void Lowerer::bindFsmDeclarations() {
    using Position = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;
    auto& points = design_.codePoints;
    for (const auto& [id, sites] : codeSites_) {
        const auto& path = design_.instances[id.index()].scopeName;
        std::map<Position, std::uint32_t> ordinals;
        // The rows of each machine, or the reason why there are none.
        for (auto& machine : stateMachines(id)) {
            const auto at = loc(machine.place);
            auto& ordinal = ordinals[{at.file, at.line, at.column}];
            if (!machine.reason.empty()) {
                points.push_back({"fsm", path, at, ordinal++, {}, machine.reason});
                continue;
            }
            const auto rows = sir::fsmRows(design_, machine.fsm);
            if (rows.size() > UINT32_MAX || points.size() > UINT32_MAX - rows.size()) {
                error(machine.place, "FSM coverage exceeds the point index range");
                break;
            }
            machine.point = static_cast<std::uint32_t>(points.size());
            machine.fsm.first = machine.point;
            for (const auto& arm : rows)
                points.push_back({"fsm", path, at, ordinal++, arm, {}});
            design_.codeFsms.push_back(machine.fsm);
        }
    }
}
}  // namespace kirimasim::front
