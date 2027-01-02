// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/code_coverage.h"
#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/text/SourceManager.h"

#include <algorithm>
#include <string_view>
#include <type_traits>

namespace kirimasim::front {
char Lowerer::logicalOperator(const ast::Expression& e) {
    if (auto* unary = e.as_if<ast::UnaryExpression>())
        return unary->op == ast::UnaryOperator::LogicalNot ? '!' : 0;
    if (auto* binary = e.as_if<ast::BinaryExpression>()) {
        using B = ast::BinaryOperator;
        switch (binary->op) {
            case B::LogicalAnd: return '&';
            case B::LogicalOr: return '|';
            case B::LogicalImplication: return '>';
            case B::LogicalEquivalence: return '=';
            default: break;
        }
    }
    return 0;
}

Val Lowerer::logicalOperand(const ast::Expression& e, std::vector<Val>* terms) {
    if (!terms) return lowerExpr(e);
    checkStack(e.sourceRange.start());
    const char op = logicalOperator(e);
    if (op == '!') return lowerUnary(e, terms);
    if (op) return lowerBinary(e, terms);
    const Val term = lowerCondition(e);
    terms->push_back(term);
    return term;
}

Val Lowerer::lowerCoveredExpression(const ast::Expression& e, std::uint32_t index) {
    const auto sl = e.sourceRange.start();
    std::vector<Val> terms;
    const Val result = logicalOperand(e, &terms);
    std::vector<sir::Operand> args{constant(sir::u2(32), index).op};
    for (const auto& term : terms)
        args.push_back(term.op);
    if (b_.checkOnly) {
        const auto probe = newBlock(), next = newBlock();
        terminate(sir::Op::BrIf,
                  {b_.checkOnly->op, sir::Operand::block(next), sir::Operand::block(probe)}, sl);
        setBlock(probe);
        emitVoid(sir::Op::CodeExpr, std::move(args), sl);
        terminate(sir::Op::Br, {sir::Operand::block(next)}, sl);
        setBlock(next);
    } else
        emitVoid(sir::Op::CodeExpr, std::move(args), sl);
    return result;
}

namespace {
/// The assertions of clause 16: `restrict property` does nothing in a simulation (16.14.4).
bool isAssertion(const ast::Statement& s) {
    if (s.kind == ast::StatementKind::ImmediateAssertion) return true;
    const auto* concurrent = s.as_if<ast::ConcurrentAssertionStatement>();
    return concurrent != nullptr && concurrent->assertionKind != ast::AssertionKind::Restrict;
}
}  // namespace

// What happens at the site of an assertion counts at its points.
void Lowerer::coverAssertion(const ast::Statement& s, std::uint32_t site) {
    const auto owner = codeSites_.find(instance_);
    if (owner == codeSites_.end()) return;
    const auto found = owner->second.assertions.find(&s);
    if (found != owner->second.assertions.end())
        design_.codeAssertions.push_back({site, found->second});
}

// $coverage_control and the others (40.3.2; ASSERTION_COVERAGE_SPEC, "The
// coverage functions"). A scope is a string, or an instance by its row.
Val Lowerer::lowerCoverageFunction(std::string_view name,
                                   std::span<const ast::Expression* const> args,
                                   slang::SourceLocation sl) {
    namesDefinitions_ = true;
    std::vector<sir::Operand> ops;
    const auto integer = [&](const ast::Expression& e) {
        ops.push_back(coerce(lowerExpr(e), sir::s2(32), e.sourceRange.start()).op);
    };
    const auto text = [&](const ast::Expression& e) {
        ops.push_back(coerce(lowerExpr(e), Type{sir::TypeKind::String, 0}, sl).op);
    };
    if (name == "$coverage_save" || name == "$coverage_merge") {
        ops.push_back(
            sir::Operand::str(name == "$coverage_save" ? "$coverage.save" : "$coverage.merge"));
        integer(*args[0]);
        text(*args[1]);
        return emit(sir::Op::Syscall, sir::s2(32), std::move(ops), sl);
    }
    if (name == "$coverage_control") {
        ops.push_back(sir::Operand::str("$coverage.control"));
        integer(*args[0]);
        args = args.subspan(1);
    } else {
        ops.push_back(sir::Operand::str("$coverage.items"));
        ops.push_back(constant(sir::u2(1), name == "$coverage_get" ? 1 : 0).op);
    }
    integer(*args[0]);
    integer(*args[1]);
    const auto* named = args[2]->as_if<ast::ArbitrarySymbolExpression>();
    const ast::Symbol* symbol = named != nullptr ? named->symbol.get() : nullptr;
    if (symbol == nullptr) {
        text(*args[2]);
    } else if (symbol->isValue()) {
        // The name of a string variable is no expression for slang here.
        const auto& value = symbol->as<ast::ValueSymbol>();
        ops.push_back(lowerExpr(ast::NamedValueExpression(value, args[2]->sourceRange)).op);
    } else {
        sir::InstanceId row = sir::kNone;
        if (const auto* instance = symbol->as_if<ast::InstanceSymbol>())
            row = instanceIds_.at(instance);
        ops.push_back(constant(sir::u2(32), row.index()).op);
    }
    return emit(sir::Op::Syscall, sir::s2(32), std::move(ops), sl);
}

// What the string of a scope can name: definitions, a nested one after the one
// that it is in, and packages, which are never instantiated.
void Lowerer::listCoverageDefinitions() {
    std::map<const ast::DefinitionSymbol*, std::vector<sir::InstanceId>> instances;
    for (std::size_t i = 0; i < instanceSyms_.size(); ++i)
        if (const auto* instance = instanceSyms_[i]->as_if<ast::InstanceSymbol>())
            instances[&instance->getDefinition()].push_back(static_cast<sir::InstanceId>(i));
    std::map<std::string, std::vector<sir::InstanceId>> named;
    for (const auto* symbol : root_->getCompilation().getDefinitions()) {
        const auto* definition = symbol->as_if<ast::DefinitionSymbol>();
        if (definition == nullptr || definition->name.empty()) continue;
        std::string name(definition->name);
        for (const auto* scope = definition->getParentScope();
             scope != nullptr && scope->asSymbol().kind == ast::SymbolKind::InstanceBody;
             scope = scope->asSymbol().getParentScope())
            name.insert(0, ".").insert(0, scope->asSymbol().name);
        auto& rows = named[name];
        const auto& found = instances[definition];
        rows.insert(rows.end(), found.begin(), found.end());
    }
    // A package can hold only functions, and then it has no row of its own.
    for (const auto* package : root_->getCompilation().getPackages())
        if (!package->name.empty() && package->name != "std") named[std::string(package->name)];
    for (auto& [name, rows] : named) {
        std::ranges::sort(rows);
        design_.coverageDefinitions.push_back({name, std::move(rows)});
    }
}

bool Lowerer::containsCoveredExpression(const ast::Expression& e) const {
    const auto sites = codeSites_.find(instance_);
    if (sites == codeSites_.end() || sites->second.logical.empty()) return false;
    bool found = false;
    auto visitor = ast::makeVisitor([&](auto& self, const auto& node) {
        if constexpr (std::is_base_of_v<ast::Expression, std::remove_cvref_t<decltype(node)>>)
            found |= sites->second.logical.contains(&node);
        if (!found) self.visitDefault(node);
    });
    e.visit(visitor);
    return found;
}

void Lowerer::beginCodeCoverage() {
    design_.codeKinds.assign(codeKinds_.begin(), codeKinds_.end());
    lineCoverage_ = design_.codeKinds.front() == "line";
    branchCoverage_ = std::ranges::contains(design_.codeKinds, std::string_view{"branch"});
    toggleCoverage_ = std::ranges::contains(design_.codeKinds, std::string_view{"toggle"});
    expressionCoverage_ = std::ranges::contains(design_.codeKinds, std::string_view{"expression"});
    assertionCoverage_ = std::ranges::contains(design_.codeKinds, std::string_view{"assertion"});
    // A package can contain only functions, in which case it need not
    // have storage (or even an instance table row) of its own.
    if (codeScopes_.empty()) {
        CodeSites detached;
        for (const auto* unit : root_->compilationUnits)
            collectCode(*unit, {}, detached);
    }
}

void Lowerer::prepareCodeCoverage() {
    auto scopes = sir::selectCodeScopes(design_, codeScopes_);
    if (!scopes.error.empty()) error({}, scopes.error);
    design_.codeScopes = std::move(scopes.roots);
    if (!expressionCoverage_) beginCodeCoverage();
    // A declaration can have several elaborations. Visit each one's own
    // body, even if no call or live control path will reach it.
    for (std::size_t i = 0; i < instanceSyms_.size(); ++i) {
        const auto id = static_cast<sir::InstanceId>(i);
        const auto& sym = *instanceSyms_[i];
        if (scopes.selected[i] && !codeSites_.contains(id)) {
            collectCode(sym.as<ast::InstanceSymbol>().body, design_.instances[i].scopeName,
                        codeSites_[id]);
        }
    }
    using Position =
        std::tuple<std::string_view, std::string_view, std::uint32_t, std::uint32_t, std::uint32_t>;
    std::map<Position, std::uint32_t> next;
    for (auto& p : design_.codePoints)
        p.ordinal = next[{p.kind, p.instance, p.loc.file, p.loc.line, p.loc.column}]++;
}

bool Lowerer::countedStatement(const ast::Statement& s) {
    using K = ast::StatementKind;
    return s.kind != K::VariableDeclaration && s.kind != K::List && s.kind != K::Block &&
           s.kind != K::Empty && s.kind != K::Invalid && startOf(s).valid();
}

void Lowerer::collectCode(const ast::Scope& scope, const std::string& path, CodeSites& sites) {
    const auto point = [&](slang::SourceLocation sl, std::string kind, std::string arm = {},
                           std::string reason = {}) {
        const auto index = static_cast<std::uint32_t>(design_.codePoints.size());
        design_.codePoints.push_back({std::move(kind), path, loc(sl), 0, std::move(arm),
                                      path.empty() ? "no-instance" : std::move(reason)});
        return index;
    };
    const auto logical = [&](const ast::Expression& root, bool timing) {
        if (!logicalOperator(root) || sites.logicalNodes.contains(&root)) return;
        const auto sl = root.sourceRange.start();
        if (!sl.valid()) return;
        sir::CodeExpression binding;
        const auto collect = [&](auto&& self, const ast::Expression& e) -> void {
            checkStack(e.sourceRange.start());
            const auto op = logicalOperator(e);
            if (!op) {
                binding.shape += 't';
                binding.terms.push_back(
                    {constantValue(e).has_value(), e.type->isFourState(), false});
                return;
            }
            sites.logicalNodes.insert(&e);
            if (op == '!')
                self(self, e.as<ast::UnaryExpression>().operand());
            else {
                const auto& bin = e.as<ast::BinaryExpression>();
                self(self, bin.left());
                self(self, bin.right());
            }
            binding.shape += op;
        };
        collect(collect, root);
        if (binding.terms.size() < 2) return;
        if (path.empty() || timing || constantValue(root) ||
            std::ranges::all_of(binding.terms, &sir::CodeTerm::constant)) {
            point(sl, "expression", {}, timing ? "timing-control" : "constant-folded");
            return;
        }
        const auto skips = sir::expressionSkips(binding.shape);
        for (std::size_t i = 0; i < binding.terms.size(); ++i)
            binding.terms[i].maySkip = (*skips)[i];
        binding.first = static_cast<std::uint32_t>(design_.codePoints.size());
        for (const auto& row : sir::expressionRows(binding.terms))
            point(sl, "expression", row.arm, row.reason);
        sites.logical.emplace(&root, static_cast<std::uint32_t>(design_.codeExpressions.size()));
        design_.codeExpressions.push_back(std::move(binding));
    };
    const auto toggle = [&](const ast::ValueSymbol& symbol) {
        // Implicit class methods can have named formal arguments with
        // NoLocation. They have no source declaration to report.
        if (!toggleCoverage_ || !symbol.location.valid() ||
            symbol.location == slang::SourceLocation::NoLocation || symbol.name.empty())
            return;
        if (isVariable(symbol) &&
            symbol.as<ast::VariableSymbol>().flags.has(ast::VariableFlags::CompilerGenerated))
            return;
        toggleDeclarations_.emplace_back(&symbol, path);
    };
    const auto initializer = [&](const ast::VariableSymbol& var) {
        toggle(var);
        if (lineCoverage_ && var.location.valid() &&
            !var.flags.has(ast::VariableFlags::CompilerGenerated) && var.getInitializer())
            point(var.location, "line", {}, "initializer");
    };
    // No procedure enters a concurrent assertion that is an item of a scope
    // (16.14.5); the engine evaluates it.
    const ast::Statement* item = nullptr;
    const auto statement = [&](const ast::Statement& s) {
        using K = ast::StatementKind;
        if (s.kind == K::VariableDeclaration) {
            initializer(s.as<ast::VariableDeclStatement>().symbol);
            return;
        }
        const auto sl = startOf(s);
        checkStack(sl);
        if (!countedStatement(s)) return;
        if (lineCoverage_ && &s != item) sites.lines.emplace(&s, point(sl, "line"));
        if (assertionCoverage_ && isAssertion(s)) {
            sites.assertions.emplace(&s, static_cast<std::uint32_t>(design_.codePoints.size()));
            if (path.empty())
                point(sl, "assertion");
            else
                for (const auto arm : sir::kAssertionArms)
                    point(sl, "assertion", std::string(arm));
        }
        if (!branchCoverage_) return;
        switch (s.kind) {
            case K::Conditional:
                sites.decisions.emplace(&s, point(sl, "branch", "true"));
                point(sl, "branch", "false");
                break;
            case K::Case:
            case K::PatternCase: {
                sites.decisions.emplace(&s, static_cast<std::uint32_t>(design_.codePoints.size()));
                const auto items = s.kind == K::Case
                                       ? s.as<ast::CaseStatement>().items.size()
                                       : s.as<ast::PatternCaseStatement>().items.size();
                for (std::size_t i = 0; i < items; ++i)
                    point(sl, "branch", std::to_string(i));
                point(sl, "branch", "default");
                break;
            }
            case K::ForLoop:
            case K::ForeachLoop:
            case K::WhileLoop:
            case K::DoWhileLoop:
            case K::RepeatLoop:
            case K::ForeverLoop: point(sl, "branch", {}, "loop"); break;
            default: break;
        }
    };
    // A select in a sequence or a property has no row: the engine evaluates
    // it, and no process passes there (ASSERTION_COVERAGE_SPEC.md, "Code
    // points in the coverage file"). The actions are procedural statements.
    std::uint32_t properties = 0;
    bool timing = false;
    bool expressionsOnly = false;
    auto visitor = ast::makeVisitor([&](auto& self, const auto& node) {
        using T = std::remove_cvref_t<decltype(node)>;
        if constexpr (std::is_base_of_v<ast::AssertionExpr, T> ||
                      std::is_same_v<T, ast::AssertionInstanceExpression>) {
            ++properties;
            self.visitDefault(node);
            --properties;
            return;
        }
        if constexpr (std::is_base_of_v<ast::Statement, T>) {
            if (omitAssertion(node)) return;
            statement(node);
        }
        if (expressionCoverage_ && properties == 0) {
            if constexpr (std::is_same_v<T, ast::WaitStatement>) {
                const auto outer = timing;
                timing = true;
                node.cond.visit(self);
                timing = outer;
                node.stmt.visit(self);
                return;
            }
            if constexpr (std::is_same_v<T, ast::CallExpression>) {
                // A $past gate qualifies the clock like an event iff.
                // Its logic runs inside the scheduler's event test.
                if (node.isSystemCall() && node.getSubroutineName() == "$past" &&
                    node.arguments().size() >= 3) {
                    const auto outer = timing;
                    const auto args = node.arguments();
                    for (std::size_t i = 0; i < args.size(); ++i) {
                        timing = outer || i >= 2;
                        args[i]->visit(self);
                    }
                    timing = outer;
                    return;
                }
                visitEvaluatedArguments(self, node);
                return;
            }
            if constexpr (std::is_same_v<T, ast::SignalEventControl>) {
                const auto outer = timing;
                timing = true;
                self.visitDefault(node);
                timing = outer;
                return;
            }
            if constexpr (std::is_same_v<T, ast::VariableDeclStatement>) {
                const bool outer = expressionsOnly;
                expressionsOnly = true;
                if (const auto* init = node.symbol.getInitializer()) init->visit(self);
                expressionsOnly = outer;
            }
            if constexpr (std::is_base_of_v<ast::Expression, T>) logical(node, timing);
        }
        if constexpr (std::is_same_v<T, ast::ConditionalExpression>) {
            if (branchCoverage_ && properties == 0 && node.opLoc.valid() && !expressionsOnly &&
                !sites.expressions.contains(&node)) {
                // Only a run-time select turns this into a measured pair.
                sites.expressions.emplace(&node,
                                          point(node.opLoc, "branch", "true", "constant-folded"));
                point(node.opLoc, "branch", "false", "constant-folded");
            }
        }
        self.visitDefault(node);
        if constexpr (std::is_same_v<T, ast::RandSequenceStatement>) {
            for (const auto& production : node.productions)
                for (const auto* arg : production.symbol->arguments)
                    toggle(*arg);
            for (const auto* code : randSequenceCode(node))
                code->visit(self);
        }
    });
    const auto expression = [&](const ast::Expression* e) {
        if (!e) return;
        expressionsOnly = true;
        e->visit(visitor);
        expressionsOnly = false;
    };
    using S = ast::SymbolKind;
    for (const auto& member : scope.members()) {
        if (expressionCoverage_) {
            switch (member.kind) {
                case S::ClassProperty:
                case S::Variable:
                case S::Net: expression(member.as<ast::ValueSymbol>().getInitializer()); break;
                case S::ContinuousAssign:
                    expression(&member.as<ast::ContinuousAssignSymbol>().getAssignment());
                    break;
                case S::Instance:
                    for (const auto* connection :
                         member.as<ast::InstanceSymbol>().getPortConnections())
                        expression(connection->getExpression());
                    break;
                case S::InstanceArray:
                    collectCode(member.as<ast::InstanceArraySymbol>(), path, sites);
                    break;
                default: break;
            }
        }
        switch (member.kind) {
            case S::Package:
            case S::AnonymousProgram:
            case S::ClassType: {
                CodeSites detached;
                collectCode(member.as<ast::Scope>(), {}, detached);
                break;
            }
            case S::ProceduralBlock: {
                const auto& block = member.as<ast::ProceduralBlockSymbol>();
                item = block.isFromAssertion ? moduleAssertion(block.getBody())
                                                   ->as_if<ast::ConcurrentAssertionStatement>()
                                             : nullptr;
                block.getBody().visit(visitor);
                item = nullptr;
                break;
            }
            case S::Subroutine: {
                const auto& sub = member.as<ast::SubroutineSymbol>();
                if (toggleCoverage_)
                    for (const auto* arg : sub.getArguments())
                        toggle(*arg);
                sub.getBody().visit(visitor);
                break;
            }
            case S::ClassProperty:
                toggle(member.as<ast::ClassPropertySymbol>());
                if (lineCoverage_ && member.as<ast::ClassPropertySymbol>().getInitializer())
                    point(member.location, "line", {}, "initializer");
                break;
            case S::Variable: initializer(member.as<ast::VariableSymbol>()); break;
            case S::Net:
                toggle(member.as<ast::NetSymbol>());
                if (lineCoverage_ && member.as<ast::NetSymbol>().getInitializer())
                    point(member.location, "line", {}, "continuous");
                break;
            case S::ContinuousAssign:
                if (lineCoverage_) point(member.location, "line", {}, "continuous");
                break;
            case S::GenerateBlock: {
                const auto& g = member.as<ast::GenerateBlockSymbol>();
                if (!g.isUninstantiated) collectCode(g, path, sites);
                break;
            }
            case S::GenerateBlockArray:
                for (const auto* g : member.as<ast::GenerateBlockArraySymbol>().entries)
                    if (!g->isUninstantiated) collectCode(*g, path, sites);
                break;
            default: break;
        }
    }
}

// Procedural statics acquire storage while their enclosing bodies are lowered.
// Iterate declarations in source order only after all storage and port aliases
// are known. Never introduce a slot to instrument a declaration.
void Lowerer::bindToggleDeclarations() {
    using Position = std::tuple<std::string_view, std::uint32_t, std::uint32_t, std::uint32_t>;
    std::map<Position, std::uint32_t> next;
    for (const auto& [symbol, path] : toggleDeclarations_) {
        const auto sl = symbol->location;
        const auto at = loc(sl);
        auto& ordinal = next[{path, at.file, at.line, at.column}];
        const auto it = slots_.find(symbol);
        const auto reason = [&]() -> std::string {
            if (path.empty()) return "no-instance";
            if (isVariable(*symbol) &&
                symbol->as<ast::VariableSymbol>().lifetime == ast::VariableLifetime::Automatic)
                return "automatic";
            const auto& type = symbol->getType().getCanonicalType();
            if (type.isUnpackedArray()) return "unpacked";
            if (!type.isIntegral()) return "non-integral";
            if (it == slots_.end()) return "no-storage";
            return {};
        }();
        auto& points = design_.codePoints;
        if (!reason.empty()) {
            points.push_back({"toggle", path, at, ordinal++, {}, reason});
            continue;
        }
        const auto slot = it->second;
        const auto width = design_.slot(slot).type.width;
        if (points.size() > UINT32_MAX || width > (UINT32_MAX - points.size()) / 2) {
            error(sl, "toggle coverage exceeds the point index range");
            return;
        }
        design_.codeToggles.push_back({slot, static_cast<std::uint32_t>(points.size())});
        for (std::uint32_t bit = 0; bit < width; ++bit) {
            const auto suffix = std::to_string(bit);
            points.push_back({"toggle", path, at, ordinal++, "rise@" + suffix, {}});
            points.push_back({"toggle", path, at, ordinal++, "fall@" + suffix, {}});
        }
    }
}

void Lowerer::hitStatement(const ast::Statement& s, std::optional<std::size_t> arm) {
    const auto owner = codeSites_.find(instance_);
    if (owner == codeSites_.end()) return;
    const auto& indices = arm ? owner->second.decisions : owner->second.lines;
    const auto site = indices.find(&s);
    if (site == indices.end()) return;
    const auto index = site->second + arm.value_or(0);
    if (!design_.codePoints[index].reason.empty()) return;
    emitVoid(sir::Op::CodeHit, {constant(sir::u2(32), index).op}, startOf(s));
}

void Lowerer::hitConditional(const ast::ConditionalExpression& expr, const Val& condition) {
    const auto owner = codeSites_.find(instance_);
    if (owner == codeSites_.end()) return;
    const auto site = owner->second.expressions.find(&expr);
    if (site == owner->second.expressions.end()) return;
    const auto index = site->second;
    if (design_.codePoints[index].instance.empty()) return;
    design_.codePoints[index].reason.clear();
    design_.codePoints[index + 1].reason.clear();
    emitVoid(sir::Op::CodeHit,
             {constant(sir::u2(32), index).op, constant(sir::u2(32), index + 1).op, condition.op},
             expr.opLoc);
}

// A fixed subscription is initially armed before simulation. Its body
// returns to the control only on completion, never on wake-up.
void Lowerer::hitFixedControl(const ast::Statement& s) {
    if (!codeSites_.contains(instance_) || !codeSites_.at(instance_).lines.contains(&s)) return;
    if (!b_.dead) hitStatement(s);
    ensureStaticInit(*b_.procedure, startOf(s));
    std::swap(b_, staticBody_.at(instance_));
    hitStatement(s);
    std::swap(b_, staticBody_.at(instance_));
}
}  // namespace kirimasim::front
