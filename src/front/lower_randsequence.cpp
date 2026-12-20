// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// randsequence (IEEE 1800-2023 18.17; SYSTEM_TASKS.md 13.3).
//
// The productions of a statement stay in the body that runs it: one used once
// where it is used, one used more often once with a variable that says where to
// go on. A production that generates itself, or that has a ref argument, is an
// automatic subroutine. What its code uses of the variables around the
// statement it takes by reference, as the place that generates it passes
// everything: arguments, the variable of the value, and the flag of a break.
#include <algorithm>
#include <cmath>
#include <deque>

#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/LiteralExpressions.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/syntax/AllSyntax.h"

namespace kirimasim::front {

namespace {

using Grammar = ast::RandSequenceStatement;
using Production = ast::RandSeqProductionSymbol;
using Kind = Grammar::ProdKind;
using sir::Op;
using sir::Operand;
using sir::Type;
using slang::SourceLocation;

/// The rules of a production belong to the statement that declares it. A
/// nested statement can generate a production of one around it, so they are
/// found by the production's symbol.
std::span<const Grammar::Rule> rulesOf(const Production& production) {
    const auto& owner = production.getParentScope()->asSymbol().as<ast::StatementBlockSymbol>();
    const auto& block = owner.tryGetStatement()->as<ast::BlockStatement>();
    for (const auto& p : block.body.as<Grammar>().productions)
        if (p.symbol.get() == &production) return p.rules;
    return {};
}

/// The items of a rule that generate a production, in written order.
template <typename Use> void eachTarget(const Grammar::Rule& rule, Use use) {
    const auto& syntax = rule.ruleBlock->getSyntax()->as<slang::syntax::RsRuleSyntax>();
    for (std::size_t i = 0; i < rule.prods.size(); ++i) {
        const Grammar::ProdBase& item = *rule.prods[i];
        switch (item.kind) {
            case Kind::Item: use(item.as<Grammar::ProdItem>()); break;
            case Kind::CodeBlock: break;
            case Kind::IfElse: {
                const auto& choice = item.as<Grammar::IfElseProd>();
                use(choice.ifItem);
                if (choice.elseItem) use(*choice.elseItem);
                break;
            }
            case Kind::Repeat: use(item.as<Grammar::RepeatProd>().item); break;
            case Kind::Case: {
                // slang keeps the default apart; the syntax has its place.
                const auto& choice = item.as<Grammar::CaseProd>();
                const Grammar::ProdItem* const rest =
                    choice.defaultItem ? &*choice.defaultItem : nullptr;
                std::size_t next = 0;
                for (const auto* arm : syntax.prods[i]->as<slang::syntax::RsCaseSyntax>().items) {
                    if (arm->kind != slang::syntax::SyntaxKind::DefaultRsCaseItem)
                        use(choice.items[next++].item);
                    else if (rest != nullptr)
                        use(*rest);
                }
                break;
            }
        }
    }
}

/// The code blocks of a rule. The one after the weight comes last.
template <typename Use> void eachBlock(const Grammar::Rule& rule, Use use) {
    for (const auto* item : rule.prods)
        if (const auto* code = item->as_if<Grammar::CodeBlockProd>())
            use(*code->block->tryGetStatement());
    if (rule.codeBlock) use(*rule.codeBlock->block->tryGetStatement());
}

/// The variable that holds the values of a production that a rule generates
/// (18.17.7), which slang declares in the rule's block, or null for a void one.
const ast::VariableSymbol* valueIn(const Grammar::Rule& rule, const Production& p) {
    const auto* found = rule.ruleBlock->find(p.name);
    const auto* v = found != nullptr ? found->as_if<ast::VariableSymbol>() : nullptr;
    return v != nullptr && v->flags.has(ast::VariableFlags::CompilerGenerated) ? v : nullptr;
}

/// Those variables, each once, in the order of the text. The order of the
/// block's members follows addresses, which must not order the SIR.
template <typename Use> void eachValue(const Grammar::Rule& rule, Use use) {
    std::set<const Production*> seen;
    eachTarget(rule, [&](const Grammar::ProdItem& item) {
        if (item.target == nullptr || !seen.insert(item.target).second) return;
        if (const auto* v = valueIn(rule, *item.target)) use(*v);
    });
}

bool isInside(const ast::Symbol& symbol, const ast::Symbol& scope) {
    if (&symbol == &scope) return true;
    for (const auto* s = symbol.getParentScope(); s != nullptr; s = s->asSymbol().getParentScope())
        if (&s->asSymbol() == &scope) return true;
    return false;
}

/// What the text of one production says.
struct Facts {
    const Production* production = nullptr;
    std::vector<const Production*> generates;      ///< By its rules, in order.
    std::vector<const Production*> starts;         ///< By randsequence statements in its code.
    std::vector<const ast::VariableSymbol*> uses;  ///< Automatic variables from around it.
    bool breaks = false;                           ///< Its own code ends the sequence.
    bool leaves = false;                           ///< Its code disables something outside it.
    bool forks = false;
    bool called = false;             ///< It is a subroutine.
    std::size_t index = 0, low = 0;  ///< For the search of cycles.
    bool open = false;
};

/// The productions that a statement can reach from its first one.
class Productions {
public:
    Productions(Lowerer& lower, const Production& start) : lower_(lower) { visit(start); }

    Facts& operator[](const Production& p) { return facts_.at(&p); }

    /// Whether generating p can end the sequence.
    bool breaks(const Production& p) {
        std::set<const Production*> seen;
        return any(p, seen, [](const Facts& f) { return f.breaks; });
    }
    /// Whether generating p can end a block or task around it.
    bool leaves(const Production& p) {
        std::set<const Production*> seen;
        return any(p, seen, [](const Facts& f) { return f.leaves; }, true);
    }
    /// Whether any production that a jump cannot leave ends the sequence.
    template <typename Test> bool anyBreaks(Test called) {
        return std::ranges::any_of(order_,
                                   [&](const Production* p) { return called(*p) && breaks(*p); });
    }

    /// The automatic variables from around p that its code, or the code of a
    /// production it generates, uses, in the order of the text.
    std::vector<const ast::VariableSymbol*> outer(const Production& p) {
        if (outer_.empty()) {
            for (const auto* q : order_)
                outer_[q].insert(facts_.at(q).uses.begin(), facts_.at(q).uses.end());
            for (bool more = true; more;) {
                more = false;
                for (const auto* q : order_) {
                    auto& mine = outer_[q];
                    const auto take = [&](const Production* from) {
                        for (const auto* v : outer_[from])
                            if (!isInside(*v, *q)) more = mine.insert(v).second || more;
                    };
                    std::ranges::for_each(facts_.at(q).generates, take);
                    std::ranges::for_each(facts_.at(q).starts, take);
                }
            }
        }
        std::vector<const ast::VariableSymbol*> found;
        for (const auto* q : order_)
            for (const auto* v : facts_.at(q).uses)
                if (outer_[&p].contains(v) && std::ranges::find(found, v) == found.end())
                    found.push_back(v);
        return found;
    }

private:
    Lowerer& lower_;
    std::map<const Production*, Facts> facts_;
    std::map<const Production*, std::set<const ast::VariableSymbol*>> outer_;
    std::vector<const Production*> order_;  ///< As found: pointers must not order the SIR.
    std::vector<Facts*> path_;

    /// `nested`: also what the statements in its code generate.
    template <typename Test>
    bool any(const Production& p, std::set<const Production*>& seen, Test test,
             bool nested = false) {
        if (!seen.insert(&p).second) return false;
        const Facts& f = facts_.at(&p);
        const auto inner = [&](const Production* q) { return any(*q, seen, test, nested); };
        return test(f) || std::ranges::any_of(f.generates, inner) ||
               (nested && std::ranges::any_of(f.starts, inner));
    }

    /// Tarjan's search of strongly connected components: productions that
    /// generate each other become subroutines.
    Facts& visit(const Production& p) {
        lower_.checkStack(p.location);
        const auto [at, fresh] = facts_.try_emplace(&p);
        Facts& f = at->second;
        if (!fresh) return f;
        f.production = &p;
        f.index = f.low = order_.size();
        f.open = true;
        order_.push_back(&p);
        path_.push_back(&f);
        read(f);
        f.called = std::ranges::any_of(p.arguments, [](const ast::FormalArgumentSymbol* a) {
            return a->direction == ast::ArgumentDirection::Ref;
        });
        for (const auto* list : {&f.generates, &f.starts}) {
            for (const auto* q : *list) {
                if (q == &p) f.called = true;
                const Facts& g = visit(*q);
                if (g.open) f.low = std::min(f.low, g.low);
            }
        }
        if (f.low != f.index) return f;
        const auto first = std::ranges::find(path_, &f);
        for (auto it = first; it != path_.end(); ++it) {
            (*it)->open = false;
            if (path_.end() - first > 1) (*it)->called = true;
        }
        path_.erase(first, path_.end());
        return f;
    }

    void read(Facts& f) {
        const Production& p = *f.production;
        unsigned loops = 0, nested = 0;
        auto visitor = ast::makeVisitor([&](auto& v, const auto& node) {
            using T = std::remove_cvref_t<decltype(node)>;
            if constexpr (std::is_base_of_v<ast::Statement, T> ||
                          std::is_base_of_v<ast::Expression, T>)
                lower_.checkStack(node.sourceRange.start());
            if constexpr (std::is_same_v<T, Grammar>) {
                if (node.firstProduction != nullptr) f.starts.push_back(node.firstProduction);
                ++nested;
                node.visitExprs(v);
                for (const auto* s : randSequenceCode(node))
                    s->visit(v);
                --nested;
                return;
            } else if constexpr (std::is_same_v<T, ast::NamedValueExpression>) {
                const auto* variable = node.symbol.template as_if<ast::VariableSymbol>();
                if (variable != nullptr && variable->kind != ast::SymbolKind::ClassProperty &&
                    variable->lifetime == ast::VariableLifetime::Automatic &&
                    variable->getParentScope() != nullptr && !isInside(*variable, p) &&
                    std::ranges::find(f.uses, variable) == f.uses.end())
                    f.uses.push_back(variable);
            } else if constexpr (std::is_same_v<T, ast::BreakStatement>) {
                if (loops == 0 && nested == 0) f.breaks = true;
            } else if constexpr (std::is_same_v<T, ast::BlockStatement>) {
                if (node.blockKind != ast::StatementBlockKind::Sequential) f.forks = true;
            } else if constexpr (std::is_same_v<T, ast::DisableStatement>) {
                const auto* target = node.target.template as_if<ast::ArbitrarySymbolExpression>();
                if (target == nullptr || !isInside(*target->symbol, p)) f.leaves = true;
            }
            constexpr bool loop = std::is_same_v<T, ast::ForLoopStatement> ||
                                  std::is_same_v<T, ast::ForeachLoopStatement> ||
                                  std::is_same_v<T, ast::RepeatLoopStatement> ||
                                  std::is_same_v<T, ast::WhileLoopStatement> ||
                                  std::is_same_v<T, ast::DoWhileLoopStatement> ||
                                  std::is_same_v<T, ast::ForeverLoopStatement>;
            if constexpr (loop) ++loops;
            v.visitDefault(node);
            if constexpr (loop) --loops;
        });
        for (const auto& rule : rulesOf(p)) {
            if (rule.weightExpr != nullptr) rule.weightExpr->visit(visitor);
            if (rule.randJoinExpr != nullptr) rule.randJoinExpr->visit(visitor);
            for (const auto* item : rule.prods) {
                if (const auto* choice = item->as_if<Grammar::IfElseProd>())
                    choice->expr->visit(visitor);
                else if (const auto* times = item->as_if<Grammar::RepeatProd>())
                    times->expr->visit(visitor);
                else if (const auto* which = item->as_if<Grammar::CaseProd>()) {
                    which->expr->visit(visitor);
                    for (const auto& arm : which->items)
                        for (const auto* e : arm.expressions)
                            e->visit(visitor);
                }
            }
            eachTarget(rule, [&](const Grammar::ProdItem& item) {
                if (item.target == nullptr) return;
                f.generates.push_back(item.target);
                for (const auto* arg : item.args)
                    arg->visit(visitor);
            });
            eachBlock(rule, [&](const ast::Statement& s) { s.visit(visitor); });
        }
    }
};

/// The statements of code blocks that a production can reach.
std::vector<const ast::Statement*> blocksFrom(const Production& start) {
    std::vector<const ast::Statement*> blocks;
    std::vector<const Production*> pending{&start};
    std::set<const Production*> seen;
    for (std::size_t i = 0; i < pending.size(); ++i) {
        const Production& p = *pending[i];
        if (!seen.insert(&p).second) continue;
        for (const auto& rule : rulesOf(p)) {
            eachTarget(rule, [&](const Grammar::ProdItem& item) {
                if (item.target != nullptr) pending.push_back(item.target);
            });
            eachBlock(rule, [&](const ast::Statement& s) { blocks.push_back(&s); });
        }
    }
    return blocks;
}

}  // namespace

std::vector<const ast::Statement*> randSequenceCode(const ast::RandSequenceStatement& sequence) {
    std::vector<const ast::Statement*> blocks;
    for (const auto& production : sequence.productions)
        for (const auto& rule : production.rules)
            eachBlock(rule, [&](const ast::Statement& s) { blocks.push_back(&s); });
    return blocks;
}

std::vector<const ast::Statement*> randSequenceBlocks(const ast::RandSequenceStatement& sequence) {
    return sequence.firstProduction != nullptr ? blocksFrom(*sequence.firstProduction)
                                               : std::vector<const ast::Statement*>{};
}

namespace {

/// One statement, or the body of one production that is a subroutine.
class Sequence {
public:
    Sequence(Lowerer& lower, const Production& start)
        : lower_(lower), start_(start), productions_(lower, start) {}

    /// The whole statement, where it stands.
    void run() {
        const auto sl = start_.location;
        count(start_);
        const auto base = beginEnd();
        if (productions_.anyBreaks([&](const Production& p) {
                return productions_[p].called || bodies_[&p].callers > 1;
            })) {
            broke_ = &variable("break", compilation().getBitType(), sl);
            declare(*broke_);
        }
        std::vector<const ast::Expression*> defaults;
        for (const auto* formal : start_.arguments)
            defaults.push_back(formal->getDefaultValue());
        generate(start_, defaults, discard(start_), sl);
        finishShared();
        const auto exit = endOf(base);
        if (exit == sir::kNone) return;
        lower_.jump(exit, sl);
        lower_.setBlock(exit);
    }

    /// The body of the subroutine of `start`, whose arguments, value and flag
    /// have these names in it.
    void runCalled(const std::vector<const ast::VariableSymbol*>& passed,
                   const ast::VariableSymbol* value, const ast::VariableSymbol* broke) {
        const auto sl = start_.location;
        for (const auto& rule : rulesOf(start_))
            countRule(rule);
        broke_ = broke;
        const auto base = beginEnd();
        body(start_, passed, value != nullptr ? &name(*value) : nullptr);
        finishShared();
        endCalled(endOf(base), sl);
    }

private:
    using Frames = std::array<std::vector<std::pair<const ast::Symbol*, sir::FrameVarId>>, 2>;

    /// A production compiled in this body.
    struct InBody {
        std::size_t callers = 0;
        sir::BlockId entry = sir::kNone;
        sir::BlockId exit = sir::kNone;
        sir::FrameVarId selector = sir::kNone;
        std::vector<sir::BlockId> continuations;
        /// Outside the production: what its callers store its arguments in,
        /// and where it leaves its value.
        std::vector<const ast::VariableSymbol*> passed;
        const ast::VariableSymbol* value = nullptr;
    };

    Lowerer& lower_;
    const Production& start_;
    Productions productions_;
    std::map<const Production*, InBody> bodies_;
    std::vector<const Production*> shared_;
    std::set<const Production*> joined_;          ///< Being interleaved around this point.
    const ast::VariableSymbol* broke_ = nullptr;  ///< Set when a production called broke off.
    std::size_t depth_ = 0;                       ///< Lexical scopes around the statement.
    std::size_t named_ = 0;                       ///< Named blocks around the statement.
    const Type u32_ = sir::u2(32);
    const Type u64_ = sir::u2(64);
    const Type bit_ = sir::u2(1);

    // Syntax made for variables that the source does not name.

    ast::Compilation& compilation() { return start_.getParentScope()->getCompilation(); }

    ast::VariableSymbol& variable(std::string_view text, const ast::Type& type, SourceLocation sl) {
        auto& v = lower_.made().variables.emplace_back(text, sl, ast::VariableLifetime::Automatic);
        v.setParent(*start_.getParentScope());
        v.setType(type);
        return v;
    }
    ast::Expression& name(const ast::VariableSymbol& v) {
        return lower_.made().names.emplace_back(v, slang::SourceRange{v.location, v.location});
    }
    /// The variable that takes the value of a production when no rule reads it.
    const ast::Expression* discard(const Production& p) {
        if (p.getReturnType().isVoid()) return nullptr;
        const auto& v = variable(p.name, p.getReturnType(), p.location);
        declare(v);
        return &name(v);
    }

    void declare(const ast::VariableSymbol& v) {
        const ast::VariableDeclStatement statement(v, {v.location, v.location});
        lower_.lowerStatement(statement);
    }
    void declare(ast::VariableSymbol& v, const ast::Expression* init) {
        // A container of structures takes no initializer.
        const bool assigned = init != nullptr && structContainer(v.getType()) != nullptr;
        if (init != nullptr && !assigned) v.setInitializer(*init);
        declare(v);
        if (assigned) assign(name(v), *init, v.location);
    }

    /// left = right, with the conversion that an assignment makes (10.8).
    void assign(const ast::Expression& left, const ast::Expression& right, SourceLocation sl) {
        const slang::SourceRange range{sl, sl};
        // The nodes take references to change; the lowering only reads them.
        auto* from = const_cast<ast::Expression*>(&right);
        if (!left.type->isMatching(*right.type))
            from = &lower_.made().conversions.emplace_back(
                *left.type, ast::ConversionKind::Implicit, *from, range);
        const ast::AssignmentExpression statement(std::nullopt, false, *left.type,
                                                  const_cast<ast::Expression&>(left), *from,
                                                  nullptr, range);
        lower_.lowerAssignment(statement);
    }

    // The names of the frame: a production may be compiled twice in a body, and
    // each time its variables are others.

    Frames take(const Production& p) {
        Frames taken;
        auto& b = lower_.body();
        std::size_t i = 0;
        for (auto* frames : {&b.frameVars, &b.structFrames}) {
            for (auto it = frames->begin(); it != frames->end();) {
                if (!isInside(*it->first, p)) {
                    ++it;
                    continue;
                }
                taken[i].push_back(*it);
                it = frames->erase(it);
            }
            ++i;
        }
        return taken;
    }
    void put(const Frames& frames) {
        auto& b = lower_.body();
        for (const auto& [symbol, field] : frames[0])
            b.frameVars.insert_or_assign(symbol, field);
        for (const auto& [symbol, field] : frames[1])
            b.structFrames.insert_or_assign(symbol, field);
    }
    void alias(const ast::Symbol& symbol, const ast::Symbol& other) {
        auto& b = lower_.body();
        if (const auto it = b.frameVars.find(&other); it != b.frameVars.end())
            b.frameVars.insert_or_assign(&symbol, it->second);
        if (const auto it = b.structFrames.find(&other); it != b.structFrames.end())
            b.structFrames.insert_or_assign(&symbol, it->second);
    }

    // Control flow.

    std::size_t beginEnd() {
        // A break outside a loop ends the sequence (18.17.6): the statement
        // is the loop that it leaves.
        auto& b = lower_.body();
        lower_.ensureLexical();
        depth_ = b.lexicalStack.size();
        named_ = b.named.size();
        b.loops.push_back(Lowerer::Loop{.named = b.named.size(), .lexicalDepth = depth_});
        return b.loops.size() - 1;
    }
    sir::BlockId endOf(std::size_t loop) {
        auto& b = lower_.body();
        const auto exit = b.loops[loop].breakTo;
        b.loops.resize(loop);
        return exit;
    }
    /// Says that the sequence ended, where no jump can say it.
    void endCalled(sir::BlockId exit, SourceLocation sl) {
        if (exit == sir::kNone) return;
        const auto after = lower_.newBlock();
        lower_.jump(after, sl);
        lower_.setBlock(exit);
        lower_.lowerStore(name(*broke_), lower_.constant(bit_, 1), false, sl);
        lower_.jump(after, sl);
        lower_.setBlock(after);
    }
    /// Goes on with the end of the sequence when the production called before
    /// this point said so.
    void checkEnd(const Production& p, SourceLocation sl) {
        if (lower_.body().dead || !productions_.breaks(p)) return;
        const auto leave = lower_.newBlock(), stay = lower_.newBlock();
        const Val broke = lower_.lowerExpr(name(*broke_));
        lower_.terminate(Op::BrIf, {broke.op, Operand::block(leave), Operand::block(stay)}, sl);
        lower_.setBlock(leave);
        auto& b = lower_.body();
        const auto loop = b.loops.size() - 1;
        lower_.unwindLexical(b.loops[loop].lexicalDepth, sl);
        lower_.terminate(Op::Br, {Operand::block(lower_.breakTarget(loop))}, sl);
        lower_.setBlock(stay);
    }
    /// A value that the standard does not allow ends the run.
    void refuse(const Val& bad, const char* what, SourceLocation sl) {
        const auto failed = lower_.newBlock(), fine = lower_.newBlock();
        lower_.terminate(Op::BrIf, {bad.op, Operand::block(failed), Operand::block(fine)}, sl);
        lower_.setBlock(failed);
        lower_.emitVoid(Op::DesignError, {Operand::str(what)}, sl);
        lower_.jump(fine, sl);
        lower_.setBlock(fine);
    }
    Val test(Op op, const Val& a, const Val& b, SourceLocation sl) {
        return lower_.emit(op, bit_, {a.op, b.op}, sl);
    }
    Val load(sir::FrameVarId f, SourceLocation sl) {
        return lower_.emit(Op::Fload, u32_, {Operand::frame(f)}, sl);
    }
    void store(sir::FrameVarId f, const Val& v, SourceLocation sl) {
        lower_.emitVoid(Op::Fstore, {Operand::frame(f), v.op}, sl);
    }
    Val number(std::uint64_t n) { return lower_.constant(u32_, n); }
    /// $urandom_range(last): the draws of SYSTEM_TASKS.md 13.3.
    Val draw(const Val& last, SourceLocation sl) {
        return lower_.emit(Op::Syscall, u32_,
                           {Operand::str("$urandom_range"), last.op, number(0).op}, sl);
    }
    void branch(const Val& condition, sir::BlockId target, SourceLocation sl) {
        const auto next = lower_.newBlock();
        lower_.terminate(Op::BrIf, {condition.op, Operand::block(target), Operand::block(next)},
                         sl);
        lower_.setBlock(next);
    }
    /// Goes on after alternatives that end at these blocks.
    void meet(const std::vector<sir::BlockId>& exits, SourceLocation sl) {
        if (exits.empty()) {
            lower_.body().dead = true;
            return;
        }
        if (exits.size() == 1) {
            lower_.setBlock(exits.front());
            return;
        }
        const auto join = lower_.newBlock();
        for (const auto exit : exits)
            lower_.emitInto(exit, Op::Br, {Operand::block(join)}, sl);
        lower_.setBlock(join);
    }

    // How often each production is compiled into this body.

    void count(const Production& p) {
        lower_.checkStack(p.location);
        if (productions_[p].called || ++bodies_[&p].callers > 1) return;
        for (const auto& rule : rulesOf(p))
            countRule(rule);
    }
    void countRule(const Grammar::Rule& rule) {
        eachTarget(rule, [&](const Grammar::ProdItem& item) {
            const Production& p = *item.target;
            if (!rule.isRandJoin) {
                count(p);
                return;
            }
            // The rules of an interleaved production stand where it is.
            lower_.checkStack(p.location);
            if (!joined_.insert(&p).second)
                lower_.unsupported(rule.ruleBlock->location, "a rand join that interleaves itself");
            for (const auto& r : rulesOf(p))
                countRule(r);
            joined_.erase(&p);
        });
    }

    // Generating a production.

    void generate(const Production& p, std::span<const ast::Expression* const> args,
                  const ast::Expression* value, SourceLocation sl) {
        lower_.checkStack(p.location);
        if (productions_[p].called)
            call(p, args, value, sl);
        else if (bodies_[&p].callers == 1)
            inPlace(p, args, value, sl);
        else
            jumpTo(p, args, value, sl);
    }

    /// Stores the arguments, evaluated in order, in variables of the caller.
    std::vector<const ast::VariableSymbol*>
    pass(const Production& p, std::span<const ast::Expression* const> args, SourceLocation sl) {
        std::vector<const ast::VariableSymbol*> passed;
        for (std::size_t i = 0; i < p.arguments.size(); ++i) {
            auto& v = variable(p.arguments[i]->name, p.arguments[i]->getType(), sl);
            declare(v, incoming(*p.arguments[i], args[i]));
            passed.push_back(&v);
        }
        return passed;
    }
    /// What an argument starts with, or nothing for an output.
    static const ast::Expression* incoming(const ast::FormalArgumentSymbol& formal,
                                           const ast::Expression* actual) {
        return formal.direction == ast::ArgumentDirection::Out ? nullptr : outputPlace(actual);
    }
    /// Gives the output and inout arguments back.
    void giveBack(const Production& p, std::span<const ast::Expression* const> args,
                  const std::vector<const ast::VariableSymbol*>& passed, SourceLocation sl) {
        if (lower_.body().dead) return;
        for (std::size_t i = 0; i < p.arguments.size(); ++i)
            if (p.arguments[i]->direction == ast::ArgumentDirection::Out ||
                p.arguments[i]->direction == ast::ArgumentDirection::InOut)
                assign(*outputPlace(args[i]), name(*passed[i]), sl);
    }

    void inPlace(const Production& p, std::span<const ast::Expression* const> args,
                 const ast::Expression* value, SourceLocation sl) {
        if (p.arguments.empty()) {
            body(p, {}, value);
            return;
        }
        lower_.pushLexical(true, std::nullopt, sl);
        const auto passed = pass(p, args, sl);
        body(p, passed, value, false);
        giveBack(p, args, passed, sl);
        lower_.popLexical(sl);
    }

    /// A production used at several places is compiled once. The variable that
    /// says where to go on belongs to one use at a time, as the production does
    /// not generate itself.
    void jumpTo(const Production& p, std::span<const ast::Expression* const> args,
                const ast::Expression* value, SourceLocation) {
        const auto sl = p.location;
        InBody& b = bodies_[&p];
        const bool first = b.entry == sir::kNone;
        if (first) {
            b.entry = lower_.newBlock();
            b.selector = lower_.newFrameVar(u32_);
            shared_.push_back(&p);
            // They belong to no use: they are declared around all of them.
            outside([&] {
                for (const auto* formal : p.arguments)
                    b.passed.push_back(&variable(formal->name, formal->getType(), sl));
                if (value != nullptr) b.value = &variable(p.name, p.getReturnType(), sl);
                for (const auto* v : b.passed)
                    lower_.reserveFrame(*v, sl);
                if (b.value != nullptr) lower_.reserveFrame(*b.value, sl);
            });
        }
        for (std::size_t i = 0; i < p.arguments.size(); ++i) {
            declare(*b.passed[i]);
            if (const auto* actual = incoming(*p.arguments[i], args[i]))
                assign(name(*b.passed[i]), *actual, sl);
        }
        if (value != nullptr) assign(name(*b.value), *value, sl);
        store(b.selector, number(b.continuations.size()), sl);
        lower_.jump(b.entry, sl);
        if (first) {
            lower_.setBlock(b.entry);
            outside([&] {
                const auto base = beginShared();
                body(p, b.passed, b.value != nullptr ? &name(*b.value) : nullptr);
                endCalled(endOf(base), sl);
            });
            if (!lower_.body().dead) b.exit = lower_.body().block;
        }
        if (b.exit == sir::kNone) {
            lower_.body().dead = true;
            return;
        }
        b.continuations.push_back(lower_.newBlock());
        lower_.setBlock(b.continuations.back());
        checkEnd(p, sl);
        if (value != nullptr) assign(*value, name(*b.value), sl);
        giveBack(p, args, b.passed, sl);
    }
    std::size_t beginShared() {
        auto& b = lower_.body();
        b.loops.push_back(Lowerer::Loop{.named = b.named.size(), .lexicalDepth = depth_});
        return b.loops.size() - 1;
    }
    /// Runs something with only the scopes and named blocks around the
    /// statement.
    template <typename Run> void outside(Run run) {
        const auto cut = [](auto& stack, std::size_t depth) {
            const auto from =
                stack.begin() + static_cast<std::ptrdiff_t>(std::min(depth, stack.size()));
            std::remove_cvref_t<decltype(stack)> inner(from, stack.end());
            stack.erase(from, stack.end());
            return inner;
        };
        auto& b = lower_.body();
        const auto scopes = cut(b.lexicalStack, depth_);
        const auto named = cut(b.named, named_);
        run();
        b.lexicalStack.insert(b.lexicalStack.end(), scopes.begin(), scopes.end());
        b.named.insert(b.named.end(), named.begin(), named.end());
    }
    void finishShared() {
        const auto end = lower_.body().block;
        const bool dead = lower_.body().dead;
        // In the order found: pointers must not order the SIR.
        for (const Production* p : shared_) {
            const InBody& b = bodies_[p];
            if (b.exit == sir::kNone) continue;
            lower_.setBlock(b.exit);
            const Val selector = load(b.selector, p->location);
            for (std::size_t i = 0; i + 1 < b.continuations.size(); ++i)
                branch(test(Op::Eq, selector, number(i), p->location), b.continuations[i],
                       p->location);
            lower_.jump(b.continuations.back(), p->location);
        }
        lower_.setBlock(end);
        lower_.body().dead = dead;
    }

    void call(const Production& p, std::span<const ast::Expression* const> args,
              const ast::Expression* value, SourceLocation sl) {
        const Lowerer::ProductionSub& sub = subroutine(p);
        std::vector<const ast::VariableSymbol*> passed;
        const bool scoped = std::ranges::any_of(
            p.arguments, [](const auto* a) { return a->direction != ast::ArgumentDirection::Ref; });
        if (scoped) lower_.pushLexical(true, std::nullopt, sl);
        std::vector<Operand> ops;
        for (std::size_t i = 0; i < p.arguments.size(); ++i) {
            const auto& formal = *p.arguments[i];
            if (formal.direction == ast::ArgumentDirection::Ref) {
                passed.push_back(nullptr);
                continue;
            }
            auto& v = variable(formal.name, formal.getType(), sl);
            declare(v, incoming(formal, args[i]));
            passed.push_back(&v);
        }
        const auto reference = [&](const ast::Expression& actual, const ast::VariableSymbol& v) {
            lower_.refArguments(actual, v.getType(), v.flags.has(ast::VariableFlags::Const),
                                sub.waits, ops, sl);
        };
        for (const auto* v : sub.outer)
            reference(name(*v), *v);
        for (std::size_t i = 0; i < p.arguments.size(); ++i)
            reference(passed[i] != nullptr ? name(*passed[i]) : *outputPlace(args[i]),
                      passed[i] != nullptr ? *passed[i] : *p.arguments[i]);
        if (value != nullptr) lower_.refArguments(*value, *value->type, false, sub.waits, ops, sl);
        if (sub.breaks) reference(name(*broke_), *broke_);
        lower_.callProduction(sub, std::move(ops), sl);
        checkEnd(p, sl);
        giveBack(p, args, passed, sl);
        if (scoped) lower_.popLexical(sl);
    }

    const Lowerer::ProductionSub& subroutine(const Production& p) {
        if (const auto* made = lower_.findProduction(p)) return *made;
        Lowerer::ProductionSub sub;
        for (const auto* v : productions_.outer(p))
            if (v != lower_.body().classReceiverSymbol) sub.outer.push_back(v);
        sub.breaks = productions_.breaks(p);
        sub.leaves = productions_.leaves(p);
        sub.waits = std::ranges::any_of(blocksFrom(p), [](const auto* s) { return mayWait(*s); });
        std::vector<const ast::VariableSymbol*> passed;
        for (const auto* formal : p.arguments)
            passed.push_back(formal->direction == ast::ArgumentDirection::Ref
                                 ? static_cast<const ast::VariableSymbol*>(formal)
                                 : &variable(formal->name, formal->getType(), p.location));
        const auto* value =
            p.getReturnType().isVoid() ? nullptr : &variable(p.name, p.getReturnType(), p.location);
        const auto* broke =
            sub.breaks ? &variable("break", compilation().getBitType(), p.location) : nullptr;
        auto parameters = sub.outer;
        parameters.insert(parameters.end(), passed.begin(), passed.end());
        if (value != nullptr) parameters.push_back(value);
        if (broke != nullptr) parameters.push_back(broke);
        return lower_.makeProduction(p, std::move(sub), parameters,
                                     [&] { Sequence(lower_, p).runCalled(passed, value, broke); });
    }

    /// A production with its arguments in these variables. `copies`: they live
    /// longer than one use, so code that may start processes gets its own.
    void body(const Production& p, const std::vector<const ast::VariableSymbol*>& passed,
              const ast::Expression* value, bool copies = true) {
        const auto sl = p.location;
        const Frames around = take(p);
        std::vector<const ast::VariableSymbol*> own = passed;
        const bool scoped = copies && !passed.empty() && productions_[p].forks;
        if (scoped) lower_.pushLexical(true, std::nullopt, sl);
        for (std::size_t i = 0; i < passed.size(); ++i) {
            const auto& formal = *p.arguments[i];
            if (formal.direction == ast::ArgumentDirection::Ref) {
                // It names the parameter of the subroutine itself.
                Frames mine;
                for (std::size_t k = 0; k < mine.size(); ++k)
                    std::ranges::copy_if(around[k], std::back_inserter(mine[k]),
                                         [&](const auto& e) { return e.first == &formal; });
                put(mine);
                continue;
            }
            if (scoped) {
                auto& copy = variable(formal.name, formal.getType(), sl);
                declare(copy, &name(*passed[i]));
                own[i] = &copy;
            }
            alias(formal, *own[i]);
        }
        auto& b = lower_.body();
        b.generated.push_back({value, std::nullopt, b.lexicalStack.size()});
        choose(p, [&](std::size_t i) { generateRule(rulesOf(p)[i]); }, [] {});
        const auto exit = b.generated.back().exit;
        b.generated.pop_back();
        if (exit) {
            lower_.jump(*exit, sl);
            lower_.setBlock(*exit);
        }
        if (scoped) {
            for (std::size_t i = 0; i < passed.size() && !lower_.body().dead; ++i)
                if (p.arguments[i]->direction == ast::ArgumentDirection::Out ||
                    p.arguments[i]->direction == ast::ArgumentDirection::InOut)
                    assign(name(*passed[i]), name(*own[i]), sl);
            lower_.popLexical(sl);
        }
        take(p);
        put(around);
    }

    /// The choice of a rule (SYSTEM_TASKS.md 13.3).
    void choose(const Production& p, const std::function<void(std::size_t)>& alternative,
                const std::function<void()>& nothing) {
        const auto rules = rulesOf(p);
        const auto sl = p.location;
        if (rules.size() == 1) {
            alternative(0);
            return;
        }
        std::vector<sir::BlockId> bodies, exits;
        std::vector<std::optional<std::uint64_t>> fixed;
        bool constant = true;
        for (const auto& rule : rules) {
            fixed.emplace_back(1);
            if (rule.weightExpr == nullptr) continue;
            const auto weight = lower_.constInt(*rule.weightExpr);
            fixed.back() = weight && *weight >= 0
                               ? std::optional(static_cast<std::uint64_t>(*weight))
                               : std::nullopt;
            constant = constant && fixed.back();
        }
        if (constant) {
            std::vector<std::uint64_t> limits;
            std::uint64_t total = 0;
            for (std::size_t i = 0; i < rules.size(); ++i) {
                const std::uint64_t weight = fixed[i].value_or(0);
                if (weight > UINT32_MAX - total)
                    lower_.error(rules[i].weightExpr != nullptr
                                     ? rules[i].weightExpr->sourceRange.start()
                                     : rules[i].ruleBlock->location,
                                 "the weights of a randsequence production add up to more than "
                                 "32 bits");
                limits.push_back(total += weight);
            }
            if (total == 0) {
                nothing();
                return;
            }
            const Val r = draw(number(total - 1), sl);
            for (std::size_t i = 0; i + 1 < rules.size(); ++i) {
                bodies.push_back(lower_.newBlock());
                branch(test(Op::Lt, r, number(limits[i]), sl), bodies.back(), sl);
            }
        } else {
            const auto none = lower_.newBlock();
            const auto limits = runTimeLimits(rules, fixed, sl);
            branch(test(Op::Eq, limits.back(), number(0), sl), none, sl);
            const Val r =
                draw(lower_.emit(Op::Sub, u32_, {limits.back().op, number(1).op}, sl), sl);
            for (std::size_t i = 0; i + 1 < rules.size(); ++i) {
                bodies.push_back(lower_.newBlock());
                branch(test(Op::Lt, r, limits[i], sl), bodies.back(), sl);
            }
            const auto last = lower_.body().block;
            lower_.setBlock(none);
            nothing();
            if (!lower_.body().dead) exits.push_back(lower_.body().block);
            lower_.setBlock(last);
        }
        bodies.push_back(lower_.body().block);
        for (std::size_t i = 0; i < rules.size(); ++i) {
            lower_.setBlock(bodies[i]);
            alternative(i);
            if (!lower_.body().dead) exits.push_back(lower_.body().block);
        }
        meet(exits, sl);
    }

    /// The weight of each rule with those before it, as numbers of 32 bits.
    std::vector<Val> runTimeLimits(std::span<const Grammar::Rule> rules,
                                   const std::vector<std::optional<std::uint64_t>>& fixed,
                                   SourceLocation sl) {
        const char* const tooLarge =
            "the weights of a randsequence production add up to more than 32 bits";
        std::vector<Val> limits;
        Val total = lower_.constant(u64_, 0);
        std::uint64_t most = 0;  // what the sum can reach
        for (std::size_t i = 0; i < rules.size(); ++i) {
            Val weight = lower_.constant(u64_, fixed[i].value_or(0));
            std::uint64_t bound = fixed[i].value_or(0);
            if (!fixed[i]) {
                const auto& e = *rules[i].weightExpr;
                const auto at = e.sourceRange.start();
                const Val v = lower_.lowerExpr(e);
                const auto width = v.type.width;
                if (sir::isSigned(v.type)) {
                    const Val known = lower_.coerce(v, sir::s2(width), at);
                    refuse(test(Op::Lt, known, lower_.constant(sir::s2(width), 0), at),
                           "a randsequence weight is negative", at);
                }
                const Val known = lower_.coerce(v, sir::u2(width), at);
                bound = width < 32 ? (std::uint64_t{1} << width) - 1 : UINT32_MAX;
                if (width > 32)
                    refuse(test(Op::Gt, known, lower_.constant(sir::u2(width), UINT32_MAX), at),
                           tooLarge, at);
                weight = lower_.coerce(known, u64_, at);
            }
            most += std::min<std::uint64_t>(bound, UINT32_MAX);
            if (bound > UINT32_MAX) most = std::max<std::uint64_t>(most, bound);
            total = lower_.emit(Op::Add, u64_, {total.op, weight.op}, sl);
            limits.push_back(total);
        }
        if (most > UINT32_MAX)
            refuse(test(Op::Gt, total, lower_.constant(u64_, UINT32_MAX), sl), tooLarge, sl);
        for (Val& limit : limits)
            limit = lower_.coerce(limit, u32_, sl);
        return limits;
    }

    // Rules and items.

    void generateRule(const Grammar::Rule& rule) {
        const auto sl = rule.ruleBlock->location;
        // The variables of the values are made at each run of the rule.
        bool values = false;
        eachValue(rule, [&](const ast::VariableSymbol& v) {
            if (!std::exchange(values, true)) lower_.pushLexical(true, std::nullopt, sl);
            declare(v);
        });
        if (rule.isRandJoin)
            interleave(rule);
        else
            for (const auto* item : rule.prods)
                generateItem(rule, *item);
        if (rule.codeBlock && !lower_.body().dead)
            lower_.lowerStatement(*rule.codeBlock->block->tryGetStatement());
        if (values) lower_.popLexical(sl);
    }

    /// The variable, or the element of one, that takes the value of an item.
    const ast::Expression* valueOf(const Grammar::Rule& rule, const Grammar::ProdItem& item) {
        if (item.target->getReturnType().isVoid()) return nullptr;
        std::int32_t before = 0, uses = 0;
        eachTarget(rule, [&](const Grammar::ProdItem& other) {
            if (other.target != item.target) return;
            ++uses;
            if (&other < &item || &other > &item) return;
            before = uses;
        });
        const auto* holder = valueIn(rule, *item.target);
        ast::Expression& whole = name(*holder);
        if (uses == 1) return &whole;
        auto& made = lower_.made();
        const slang::SourceRange range{holder->location, holder->location};
        const auto& index = made.numbers.emplace_back(
            made.storage, compilation().getIntType(),
            slang::SVInt(32, static_cast<std::uint64_t>(before), true), true, range);
        return &made.selects.emplace_back(item.target->getReturnType(), whole, index, range);
    }

    void generateTarget(const Grammar::Rule& rule, const Grammar::ProdItem& item) {
        generate(*item.target, item.args, valueOf(rule, item), rule.ruleBlock->location);
    }

    void generateItem(const Grammar::Rule& rule, const Grammar::ProdBase& item) {
        if (lower_.body().dead) return;
        const auto sl = rule.ruleBlock->location;
        switch (item.kind) {
            case Kind::Item: generateTarget(rule, item.as<Grammar::ProdItem>()); return;
            case Kind::CodeBlock:
                lower_.lowerStatement(*item.as<Grammar::CodeBlockProd>().block->tryGetStatement());
                return;
            case Kind::IfElse: {
                const auto& choice = item.as<Grammar::IfElseProd>();
                const auto at = choice.expr->sourceRange.start();
                const Val c = lower_.lowerCondition(*choice.expr, "if", at);
                const auto yes = lower_.newBlock(), no = lower_.newBlock();
                lower_.terminate(Op::BrIf, {c.op, Operand::block(yes), Operand::block(no)}, at);
                std::vector<sir::BlockId> exits;
                lower_.setBlock(yes);
                generateTarget(rule, choice.ifItem);
                if (!lower_.body().dead) exits.push_back(lower_.body().block);
                lower_.setBlock(no);
                if (choice.elseItem) generateTarget(rule, *choice.elseItem);
                if (!lower_.body().dead) exits.push_back(lower_.body().block);
                meet(exits, sl);
                return;
            }
            case Kind::Repeat: repeat(rule, item.as<Grammar::RepeatProd>()); return;
            case Kind::Case: {
                const auto& choice = item.as<Grammar::CaseProd>();
                std::vector<Lowerer::CaseArm> arms;
                for (const auto& arm : choice.items)
                    arms.push_back(
                        {arm.expressions, [this, &rule, &arm] { generateTarget(rule, arm.item); }});
                lower_.lowerCaseArms(
                    *choice.expr, ast::CaseStatementCondition::Normal,
                    ast::UniquePriorityCheck::None, arms,
                    [&] {
                        if (choice.defaultItem) generateTarget(rule, *choice.defaultItem);
                    },
                    choice.defaultItem.has_value(), choice.expr->sourceRange.start());
                return;
            }
        }
    }

    void repeat(const Grammar::Rule& rule, const Grammar::RepeatProd& item) {
        // The count is evaluated once. One with x or z bits is 0, as in a
        // repeat statement (12.7.2): gt gives x, which br.if takes as false.
        const auto sl = item.expr->sourceRange.start();
        const Val n = lower_.lowerExpr(*item.expr);
        const Type truth = sir::isFourState(n.type) ? sir::u4(1) : bit_;
        const Val zero = lower_.constant(n.type, 0);
        if (const auto fixed = lower_.constInt(*item.expr);
            sir::isSigned(n.type) && (!fixed || *fixed < 0))
            refuse(lower_.emit(Op::Lt, truth, {n.op, zero.op}, sl),
                   "the count of a randsequence repeat is negative", sl);
        const auto left = lower_.newFrameVar(n.type);
        store(left, n, sl);
        const auto next = lower_.newBlock(), once = lower_.newBlock(), done = lower_.newBlock();
        lower_.jump(next, sl);
        lower_.setBlock(next);
        const Val now = lower_.emit(Op::Fload, n.type, {Operand::frame(left)}, sl);
        const Val more = lower_.emit(Op::Gt, truth, {now.op, zero.op}, sl);
        lower_.terminate(Op::BrIf, {more.op, Operand::block(once), Operand::block(done)}, sl);
        lower_.setBlock(once);
        store(left, lower_.emit(Op::Sub, n.type, {now.op, lower_.constant(n.type, 1).op}, sl), sl);
        generateTarget(rule, item.item);
        lower_.jump(next, sl);
        lower_.setBlock(done);
    }

    // rand join (18.17.5, SYSTEM_TASKS.md 13.3).

    /// An item of an interleaved rule with the code blocks that belong to it.
    struct Step {
        const Grammar::Rule* rule;
        std::vector<const Grammar::ProdBase*> items;
        bool whole = false;  ///< All of a rule that is a rand join itself.
        bool last = false;
    };
    struct Strand {
        const Grammar::ProdItem* item;
        std::vector<const ast::VariableSymbol*> passed;
        Frames frames;             ///< The names of its production.
        sir::FrameVarId at, left;  ///< The next step, and how many there are.
        std::vector<Step> steps;   ///< Of all rules, one rule after the other.
    };

    static std::vector<Step> stepsOf(const Grammar::Rule& rule) {
        if (rule.isRandJoin) return {{&rule, {}, true, true}};
        std::vector<Step> steps(1, Step{&rule, {}, false, false});
        bool filled = false;
        for (const auto* item : rule.prods) {
            const bool code = item->kind == Kind::CodeBlock;
            if (!code && std::exchange(filled, true)) steps.push_back({&rule, {}, false, false});
            steps.back().items.push_back(item);
        }
        steps.back().last = true;
        return steps;
    }

    void interleave(const Grammar::Rule& rule) {
        const auto sl = rule.ruleBlock->location;
        const Bias bias = biasOf(rule);
        // One scope holds the names of all strands, which overlap in time.
        lower_.pushLexical(true, std::nullopt, sl);
        std::deque<Strand> strands;
        eachTarget(rule, [&](const Grammar::ProdItem& item) {
            strands.push_back({&item, {}, {}, {}, {}, {}});
            begin(strands.back(), sl);
        });
        const auto pick = lower_.newBlock(), done = lower_.newBlock();
        lower_.jump(pick, sl);
        lower_.setBlock(pick);
        std::vector<sir::BlockId> enter;
        enter.reserve(strands.size());
        for (std::size_t i = 0; i < strands.size(); ++i)
            enter.push_back(lower_.newBlock());
        pickStrand(strands, bias, enter, done, sl);
        for (std::size_t i = 0; i < strands.size(); ++i)
            runStrand(rule, strands[i], enter[i], pick, sl);
        lower_.setBlock(done);
        lower_.popLexical(sl);
    }

    /// The arguments of one production and the choice of its rule.
    void begin(Strand& s, SourceLocation sl) {
        const Production& p = *s.item->target;
        if (std::ranges::any_of(p.arguments, [](const auto* a) {
                return a->direction == ast::ArgumentDirection::Ref;
            }))
            lower_.unsupported(sl, "a rand join of a production with a ref argument");
        s.at = lower_.newFrameVar(u32_);
        s.left = lower_.newFrameVar(u32_);
        s.passed = pass(p, s.item->args, sl);
        std::vector<std::pair<std::size_t, std::size_t>> steps;  // of each rule: first, number
        for (const auto& r : rulesOf(p)) {
            const auto mine = stepsOf(r);
            steps.emplace_back(s.steps.size(), mine.size());
            s.steps.insert(s.steps.end(), mine.begin(), mine.end());
        }
        const Frames around = take(p);
        for (std::size_t i = 0; i < s.passed.size(); ++i)
            alias(*p.arguments[i], *s.passed[i]);
        choose(
            p,
            [&](std::size_t i) {
                if (!rulesOf(p)[i].isRandJoin)
                    eachValue(rulesOf(p)[i], [&](const ast::VariableSymbol& v) { declare(v); });
                store(s.at, number(steps[i].first), sl);
                store(s.left, number(steps[i].second), sl);
            },
            [&] { store(s.left, number(0), sl); });
        s.frames = take(p);
        put(around);
        // With no rule to generate, its arguments go back at once.
        if (std::ranges::any_of(p.arguments, [](const auto* a) {
                return a->direction != ast::ArgumentDirection::In;
            })) {
            const auto none = lower_.newBlock(), some = lower_.newBlock();
            lower_.terminate(Op::BrIf,
                             {test(Op::Eq, load(s.left, sl), number(0), sl).op,
                              Operand::block(none), Operand::block(some)},
                             sl);
            lower_.setBlock(none);
            giveBack(p, s.item->args, s.passed, sl);
            lower_.jump(some, sl);
            lower_.setBlock(some);
        }
    }

    /// How the lengths of the sequences count: a constant, or a value.
    struct Bias {
        std::optional<double> fixed;
        Val low, even, certain,
            share;  ///< Unless fixed: b < 0.5, b == 0.5, b is 0 or 1, |2b - 1| * 2^32.
    };
    std::optional<double> constantBias(const ast::Expression& e) const {
        const auto value = lower_.runtimeConstantValue(e);
        if (!value || value->bad()) return std::nullopt;
        const auto real = value->convertToReal();
        return real.isReal() ? std::optional<double>(real.real()) : std::nullopt;
    }
    Bias biasOf(const Grammar::Rule& rule) {
        if (rule.randJoinExpr == nullptr) return {0.5, {}, {}, {}, {}};
        const auto& e = *rule.randJoinExpr;
        const auto sl = e.sourceRange.start();
        if (const auto fixed = constantBias(e); fixed && *fixed >= 0.0 && *fixed <= 1.0)
            return {fixed, {}, {}, {}, {}};
        const Type real{sir::TypeKind::Real, 0};
        const auto n = [&](double d) { return lower_.realConstant(real, d); };
        const auto both = [&](Op op, const Val& a, const Val& b) {
            return lower_.emit(op, bit_, {a.op, b.op}, sl);
        };
        const Val b = lower_.coerce(lower_.lowerExpr(e), real, sl);
        // A NaN is no number in the range.
        refuse(lower_.emit(
                   Op::Not, bit_,
                   {both(Op::And, test(Op::Ge, b, n(0.0), sl), test(Op::Le, b, n(1.0), sl)).op},
                   sl),
               "the bias of a rand join is outside 0.0 to 1.0", sl);
        Bias bias;
        bias.low = test(Op::Lt, b, n(0.5), sl);
        bias.even = test(Op::Eq, b, n(0.5), sl);
        bias.certain = both(Op::Or, test(Op::Eq, b, n(0.0), sl), test(Op::Eq, b, n(1.0), sl));
        const Val twice = lower_.emit(Op::Mul, real, {b.op, n(2.0).op}, sl);
        const Val up = lower_.emit(Op::Sub, real, {twice.op, n(1.0).op}, sl);
        const Val down = lower_.emit(Op::Sub, real, {n(1.0).op, twice.op}, sl);
        const Val size = lower_.emit(Op::Select, real, {bias.low.op, down.op, up.op}, sl);
        bias.share = lower_.emit(Op::Mul, real, {size.op, n(4294967296.0).op}, sl);
        return bias;
    }

    /// Chooses an unfinished strand, or goes to `done`.
    void pickStrand(const std::deque<Strand>& strands, const Bias& bias,
                    const std::vector<sir::BlockId>& enter, sir::BlockId done, SourceLocation sl) {
        const auto both = [&](const Val& a, const Val& b) {
            return lower_.emit(Op::And, bit_, {a.op, b.op}, sl);
        };
        const auto either = [&](const Val& a, const Val& b) {
            return lower_.emit(Op::Or, bit_, {a.op, b.op}, sl);
        };
        const auto select = [&](const Val& c, const Val& a, const Val& b) {
            return lower_.emit(Op::Select, a.type, {c.op, a.op, b.op}, sl);
        };
        const auto add = [&](const Val& a, const Val& b) {
            return lower_.emit(Op::Add, u32_, {a.op, lower_.coerce(b, u32_, sl).op}, sl);
        };
        std::vector<Val> left, alive;
        Val living = number(0);
        for (const Strand& s : strands) {
            left.push_back(load(s.left, sl));
            alive.push_back(test(Op::Ne, left.back(), number(0), sl));
            living = add(living, alive.back());
        }
        branch(test(Op::Eq, living, number(0), sl), done, sl);
        std::vector<Val> candidate = alive;
        if (!bias.fixed || *bias.fixed != 0.5) {
            // The shortest, with a finished one as the longest of all, or the
            // longest.
            const auto extreme = [&](bool shortest) {
                std::optional<Val> found;
                for (std::size_t i = 0; i < strands.size(); ++i) {
                    const Val mine =
                        shortest ? select(alive[i], left[i], number(UINT32_MAX)) : left[i];
                    found = found ? select(test(shortest ? Op::Lt : Op::Gt, mine, *found, sl), mine,
                                           *found)
                                  : mine;
                }
                return *found;
            };
            const Val length = bias.fixed ? extreme(*bias.fixed < 0.5)
                                          : select(bias.low, extreme(true), extreme(false));
            std::vector<Val> preferred;
            Val number1 = number(0);
            for (std::size_t i = 0; i < strands.size(); ++i) {
                preferred.push_back(both(alive[i], test(Op::Eq, left[i], length, sl)));
                number1 = add(number1, preferred.back());
            }
            if (bias.fixed && (*bias.fixed == 0.0 || *bias.fixed == 1.0)) {
                candidate = preferred;
            } else {
                // Within the preferred ones or among all. Where that makes no
                // difference, nothing is drawn.
                const auto within = lower_.newFrameVar(bit_);
                store(within, lower_.constant(bit_, 0), sl);
                const auto chosen = lower_.newBlock(), toss = lower_.newBlock();
                Val same = test(Op::Eq, number1, living, sl);
                if (!bias.fixed) {
                    same = either(same, bias.even);
                    branch(same, chosen, sl);
                    store(within, lower_.constant(bit_, 1), sl);
                    branch(bias.certain, chosen, sl);
                    lower_.jump(toss, sl);
                } else {
                    lower_.terminate(Op::BrIf,
                                     {same.op, Operand::block(chosen), Operand::block(toss)}, sl);
                }
                lower_.setBlock(toss);
                const Val r = lower_.emit(Op::Syscall, u32_, {Operand::str("$urandom")}, sl);
                Val less;
                if (bias.fixed) {
                    const double share =
                        std::floor(std::fabs(2.0 * *bias.fixed - 1.0) * 4294967296.0);
                    less = test(Op::Lt, lower_.coerce(r, u64_, sl),
                                lower_.constant(u64_, static_cast<std::uint64_t>(share)), sl);
                } else {
                    // r < floor(share) is r + 1 <= share, without rounding.
                    const Type real{sir::TypeKind::Real, 0};
                    const Val next = lower_.emit(
                        Op::Add, real,
                        {lower_.coerce(r, real, sl).op, lower_.realConstant(real, 1.0).op}, sl);
                    less = test(Op::Le, next, bias.share, sl);
                }
                store(within, less, sl);
                lower_.jump(chosen, sl);
                lower_.setBlock(chosen);
                const Val all = lower_.emit(
                    Op::Not, bit_, {lower_.emit(Op::Fload, bit_, {Operand::frame(within)}, sl).op},
                    sl);
                for (std::size_t i = 0; i < strands.size(); ++i)
                    candidate[i] = both(alive[i], either(preferred[i], all));
            }
        }
        std::vector<Val> before;  // how many candidates stand before each
        Val candidates = number(0);
        for (const Val& c : candidate) {
            before.push_back(candidates);
            candidates = add(candidates, c);
        }
        const auto which = lower_.newFrameVar(u32_);
        store(which, number(0), sl);
        const auto known = lower_.newBlock();
        branch(test(Op::Eq, candidates, number(1), sl), known, sl);
        store(which, draw(lower_.emit(Op::Sub, u32_, {candidates.op, number(1).op}, sl), sl), sl);
        lower_.jump(known, sl);
        lower_.setBlock(known);
        const Val w = load(which, sl);
        for (std::size_t i = 0; i + 1 < strands.size(); ++i)
            branch(both(candidate[i], test(Op::Eq, w, before[i], sl)), enter[i], sl);
        lower_.jump(enter.back(), sl);
    }

    void runStrand(const Grammar::Rule& rule, Strand& s, sir::BlockId enter, sir::BlockId pick,
                   SourceLocation sl) {
        const Production& p = *s.item->target;
        lower_.setBlock(enter);
        std::vector<sir::BlockId> blocks;
        const Val at = load(s.at, sl);
        for (std::size_t i = 0; i + 1 < s.steps.size(); ++i) {
            blocks.push_back(lower_.newBlock());
            branch(test(Op::Eq, at, number(i), sl), blocks.back(), sl);
        }
        blocks.push_back(lower_.body().block);
        auto& b = lower_.body();
        b.generated.push_back({valueOf(rule, *s.item), std::nullopt, b.lexicalStack.size()});
        const Frames around = take(p);
        put(s.frames);
        std::vector<sir::BlockId> ends;
        for (std::size_t i = 0; i < s.steps.size(); ++i) {
            const Step& step = s.steps[i];
            lower_.setBlock(blocks[i]);
            if (step.whole) {
                generateRule(*step.rule);
            } else {
                for (const auto* item : step.items)
                    generateItem(*step.rule, *item);
                if (step.last && step.rule->codeBlock && !lower_.body().dead)
                    lower_.lowerStatement(*step.rule->codeBlock->block->tryGetStatement());
            }
            if (lower_.body().dead) continue;
            if (step.last) {
                ends.push_back(lower_.body().block);
                continue;
            }
            store(s.at, number(i + 1), sl);
            store(s.left, lower_.emit(Op::Sub, u32_, {load(s.left, sl).op, number(1).op}, sl), sl);
            lower_.jump(pick, sl);
        }
        take(p);
        put(around);
        const auto exit = lower_.body().generated.back().exit;
        lower_.body().generated.pop_back();
        if (exit) ends.push_back(*exit);
        meet(ends, sl);
        if (lower_.body().dead) return;
        giveBack(p, s.item->args, s.passed, sl);
        store(s.left, number(0), sl);
        lower_.jump(pick, sl);
    }
};

}  // namespace

void Lowerer::lowerRandSequence(const ast::RandSequenceStatement& s) {
    if (s.firstProduction != nullptr) Sequence(*this, *s.firstProduction).run();
}

void Lowerer::lowerProductionReturn(const ast::Expression* e, SourceLocation sl) {
    // `return` ends the production that holds the code block; its value goes
    // to the variable that the rule generating it declares (18.17.6, 18.17.7).
    auto& production = b_.generated.back();
    if (e != nullptr && production.value != nullptr) {
        auto& to = const_cast<ast::Expression&>(*production.value);
        const ast::AssignmentExpression value(std::nullopt, false, *to.type, to,
                                              const_cast<ast::Expression&>(*e), nullptr,
                                              e->sourceRange);
        lowerAssignment(value);
    }
    if (!production.exit) production.exit = newBlock();
    unwindLexical(production.lexicalDepth, sl);
    terminate(Op::Br, {Operand::block(*production.exit)}, sl);
}

void Lowerer::reserveFrame(const ast::VariableSymbol& v, SourceLocation sl) {
    if (structContainer(v.getType()) != nullptr)
        structContainerFrameVars(v, sl);
    else if (structElement(v.getType()) != nullptr)
        structFrameVars(v, sl);
    else
        frameVarOf(v, sl);
}

const Lowerer::ProductionSub* Lowerer::findProduction(const ast::Symbol& production) const {
    const auto it = productionSubs_.find({instance_, &production});
    return it != productionSubs_.end() ? &it->second : nullptr;
}

const Lowerer::ProductionSub&
Lowerer::makeProduction(const ast::Symbol& production, ProductionSub made,
                        const std::vector<const ast::VariableSymbol*>& parameters,
                        const std::function<void()>& body) {
    sir::Subroutine s;
    s.name = (b_.isSub ? design_.subroutine(b_.sub).name : proc().name) + "." +
             std::string(production.name) + std::to_string(b_.guards++);
    // A function cannot end what is around its call (9.6.2).
    const bool task = made.waits || made.leaves;
    if (task && b_.isSub && design_.subroutine(b_.sub).kind == sir::SubroutineKind::Function)
        unsupported(production.location,
                    "a disable of a block around a randsequence production that generates itself, "
                    "in a function");
    s.kind = task ? sir::SubroutineKind::Task : sir::SubroutineKind::Function;
    s.automatic = true;
    s.mayWait = made.waits;
    s.instance = b_.isSub ? design_.subroutine(b_.sub).instance : proc().instance;
    s.returnType = sir::voidType();
    s.loc = loc(production.location);
    s.blocks.resize(1);
    const auto id = static_cast<sir::SubroutineId>(design_.subroutines.size());
    const auto* receiver = b_.classReceiverSymbol;
    if (receiver != nullptr) {
        if (const auto held = findFrameVar(*receiver)) {
            made.receiver = receiver;
            s.params.push_back({"this", sir::Direction::Input, frameVar(*held).type, sir::kNone,
                                sir::FrameVarId{0}});
            s.frame.push_back({"this", frameVar(*held).type});
        }
    }
    made.id = id;
    productionIds_.insert(id);
    design_.subroutines.push_back(std::move(s));
    // Before the body, so that the production finds itself there.
    const ProductionSub& result =
        productionSubs_.emplace(std::pair{instance_, &production}, std::move(made)).first->second;
    Body saved = std::move(b_);
    b_ = Body{};
    b_.isSub = true;
    b_.sub = id;
    b_.procedure = saved.procedure;
    b_.scale = saved.scale;
    b_.scope = saved.scope;
    b_.reportIdentity = saved.reportIdentity;
    b_.receiverType = saved.receiverType;
    try {
        if (result.receiver != nullptr) {
            b_.classReceiverSymbol = result.receiver;
            b_.frameVars[result.receiver] = sir::FrameVarId{0};
            ownFrame(*result.receiver, sir::FrameVarId{0});
        }
        for (const auto* v : parameters) {
            const auto first = static_cast<std::uint32_t>(frameVars().size());
            refParams(*v);
            if (v->flags.has(ast::VariableFlags::RefStatic)) continue;
            for (auto i = first; i < frameVars().size(); ++i)
                b_.borrowed.insert(sir::FrameVarId{i});
        }
        body();
        if (!b_.dead) terminate(Op::Ret, {}, production.location);
        finishLexical();
    } catch (const Unsupported&) {
        b_ = std::move(saved);
        throw;
    }
    subReads_[id] = readsOf(b_.reads, false);
    subHandleReads_[id] = readsOf(b_.reads, true);
    subVirtualReads_[id] = b_.virtualReads;
    b_ = std::move(saved);
    return result;
}

void Lowerer::callProduction(const ProductionSub& sub, std::vector<Operand> references,
                             SourceLocation sl) {
    std::vector<Operand> ops{Operand::subroutine(sub.id)};
    if (sub.receiver != nullptr) ops.push_back(classReceiver(sl).op);
    ops.insert(ops.end(), references.begin(), references.end());
    callees_.add(b_, sub.id);
    if (b_.actions == 0 && b_.timingControls == 0) readCallees_.add(b_, sub.id);
    if (!sub.waits) {
        emitVoid(Op::Call, std::move(ops), sl);
        return;
    }
    if (b_.isSub) design_.subroutine(b_.sub).mayWait = true;
    const auto next = newBlock();
    ops.push_back(Operand::block(next));
    terminate(Op::CallTask, std::move(ops), sl);
    setBlock(next);
}

}  // namespace kirimasim::front
