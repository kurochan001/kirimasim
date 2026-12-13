// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/code_coverage.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/text/SourceManager.h"

#include <algorithm>
#include <type_traits>

namespace kirimasim::front {
void Lowerer::prepareCodeCoverage(const CompileOptions& options) {
    auto scopes = sir::selectCodeScopes(design_, options.codeScopes);
    if (!scopes.error.empty()) error({}, scopes.error);
    design_.codeKinds.assign(options.codeKinds.begin(), options.codeKinds.end());
    design_.codeScopes = std::move(scopes.roots);
    lineCoverage_ = design_.codeKinds.front() == "line";
    branchCoverage_ = design_.codeKinds.back() == "branch";
    // A package can contain only functions, in which case it need not
    // have storage (or even an instance table row) of its own.
    if (options.codeScopes.empty()) {
        CodeSites detached;
        for (const auto* unit : root_->compilationUnits)
            collectCode(*unit, {}, detached);
    }
    // A declaration can have several elaborations. Visit each one's own
    // body, even if no call or live control path will reach it.
    for (std::size_t i = 0; i < instanceSyms_.size(); ++i) {
        const auto id = static_cast<sir::InstanceId>(i);
        const auto& sym = *instanceSyms_[i];
        if (scopes.selected[i]) {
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

void Lowerer::collectCode(const ast::Scope& scope, const std::string& path, CodeSites& sites) {
    const auto point = [&](slang::SourceLocation sl, std::string kind, std::string arm = {},
                           std::string reason = {}) {
        const auto index = static_cast<std::uint32_t>(design_.codePoints.size());
        design_.codePoints.push_back({std::move(kind), path, loc(sm_.getFullyExpandedLoc(sl)), 0,
                                      std::move(arm),
                                      path.empty() ? "no-instance" : std::move(reason)});
        return index;
    };
    const auto initializer = [&](const ast::VariableSymbol& var) {
        if (lineCoverage_ && var.location.valid() &&
            !var.flags.has(ast::VariableFlags::CompilerGenerated) && var.getInitializer())
            point(var.location, "line", {}, "initializer");
    };
    const auto statement = [&](const ast::Statement& s) {
        using K = ast::StatementKind;
        if (s.kind == K::VariableDeclaration) {
            initializer(s.as<ast::VariableDeclStatement>().symbol);
            return;
        }
        if (s.kind == K::List || s.kind == K::Block || s.kind == K::Empty || s.kind == K::Invalid)
            return;
        const auto sl = startOf(s);
        checkStack(sl);
        if (!sl.valid()) return;
        if (lineCoverage_) sites.lines.emplace(&s, point(sl, "line"));
        if (!branchCoverage_) return;
        switch (s.kind) {
            case K::Conditional:
                sites.decisions.emplace(&s, point(sl, "branch", "true"));
                point(sl, "branch", "false");
                break;
            case K::Case: {
                sites.decisions.emplace(&s, static_cast<std::uint32_t>(design_.codePoints.size()));
                for (std::size_t i = 0; i < s.as<ast::CaseStatement>().items.size(); ++i)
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
    auto visitor = ast::makeVisitor([&](auto& self, const auto& node) {
        using T = std::remove_cvref_t<decltype(node)>;
        if constexpr (std::is_base_of_v<ast::Statement, T>) statement(node);
        if constexpr (std::is_same_v<T, ast::ConditionalExpression>) {
            if (branchCoverage_ && node.opLoc.valid() && !sites.expressions.contains(&node)) {
                // Only a run-time select turns this into a measured pair.
                sites.expressions.emplace(&node,
                                          point(node.opLoc, "branch", "true", "constant-folded"));
                point(node.opLoc, "branch", "false", "constant-folded");
            }
        }
        self.visitDefault(node);
    });
    using S = ast::SymbolKind;
    for (const auto& member : scope.members()) {
        switch (member.kind) {
            case S::Package:
            case S::AnonymousProgram:
            case S::ClassType: {
                CodeSites detached;
                collectCode(member.as<ast::Scope>(), {}, detached);
                break;
            }
            case S::ProceduralBlock:
                member.as<ast::ProceduralBlockSymbol>().getBody().visit(visitor);
                break;
            case S::Subroutine: member.as<ast::SubroutineSymbol>().getBody().visit(visitor); break;
            case S::ClassProperty:
                if (lineCoverage_ && member.as<ast::ClassPropertySymbol>().getInitializer())
                    point(member.location, "line", {}, "initializer");
                break;
            case S::Variable: initializer(member.as<ast::VariableSymbol>()); break;
            case S::Net:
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
