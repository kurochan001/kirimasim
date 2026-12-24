// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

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

    template <class Eval>
    sir::CodeFsm binding(sir::Design& design, sir::SlotId slot, Eval& eval) const {
        auto states = written;
        if (const auto* type = q.getType().getCanonicalType().as_if<ast::EnumType>()) {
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
            states.insert(items.named.begin(), items.named.end());
        }

        sir::CodeFsm f;
        f.slot = slot;
        f.first = static_cast<std::uint32_t>(design.codePoints.size());
        f.other = width >= 32 || states.size() < (UINT32_C(1) << width);
        f.unknown = sir::isFourState(design.slot(slot).type);
        std::map<WordList, std::uint32_t, UnsignedLess> index;
        for (const auto& bits : states) {
            index.emplace(bits, static_cast<std::uint32_t>(index.size()));
            f.states.emplace_back(static_cast<std::uint32_t>(design.constants.size()));
            design.constants.push_back({sir::u2(width), bits, {}});
        }
        std::set<sir::CodeArc> arcs;
        for (const auto& write : assignments) {
            const auto to = index.at(write.value);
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
}  // namespace

void Lowerer::bindFsmDeclarations() {
    for (const auto& [id, sites] : codeSites_) {
        const auto& instance = instanceSyms_[id.index()]->as<ast::InstanceSymbol>();
        const auto& path = design_.instances[id.index()].scopeName;
        Survey survey;
        survey.collect(instance.body);
        std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, std::uint32_t> ordinals;
        const auto* saved = evalSymbol_;
        evalSymbol_ = &instance;
        const auto eval = [&](const Expr& e) { return constantValue(e); };
        for (const auto* symbol : survey.declarations) {
            const auto it = survey.signals.find(symbol);
            if (it == survey.signals.end()) continue;
            const auto& s = it->second;
            if ((!enumElement(symbol->getType()) && s.selectors.empty()) ||
                !std::ranges::any_of(s.writes, &Write::edge))
                continue;
            const auto sl = symbol->location;
            const auto at = loc(sl);
            auto& ordinal = ordinals[{at.file, at.line, at.column}];
            Machine machine{*symbol, s, symbol->getType().getBitWidth()};
            auto reason = machine.recognize(survey, eval);
            const auto found = slots_.find(symbol);
            if (reason.empty() && found == slots_.end()) reason = "no-storage";
            auto& points = design_.codePoints;
            if (!reason.empty()) {
                points.push_back({"fsm", path, at, ordinal++, {}, std::move(reason)});
                continue;
            }
            auto f = machine.binding(design_, found->second, eval);
            const auto rows = sir::fsmRows(design_, f);
            if (rows.size() > UINT32_MAX || points.size() > UINT32_MAX - rows.size()) {
                error(sl, "FSM coverage exceeds the point index range");
                break;
            }
            for (const auto& arm : rows)
                points.push_back({"fsm", path, at, ordinal++, arm, {}});
            design_.codeFsms.push_back(std::move(f));
        }
        evalSymbol_ = saved;
    }
}
}  // namespace kirimasim::front
