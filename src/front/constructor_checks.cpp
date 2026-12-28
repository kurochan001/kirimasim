// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "constructor_checks.h"
#include "first_diagnostic.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "slang/ast/ASTVisitor.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/CoverSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

namespace {

namespace ast = slang::ast;

using Constants = std::set<const ast::ClassPropertySymbol*>;

/// The instance constant that a symbol is: a const property of an object. The
/// constructor sets it when it has no initial value (8.19).
const ast::ClassPropertySymbol* instanceConstant(const ast::Symbol& symbol) {
    const auto* property = symbol.as_if<ast::ClassPropertySymbol>();
    if (property == nullptr || !property->flags.has(ast::VariableFlags::Const) ||
        property->lifetime == ast::VariableLifetime::Static)
        return nullptr;
    return property;
}

/// The instance constants in the expressions of a covergroup's bins that are
/// a covergroup_expression (19.5). The condition after iff is none.
class BinConstants : public ast::ASTVisitor<BinConstants, ast::VisitFlags::AllGood> {
public:
    Constants found;

    void handle(const ast::CoverageBinSymbol& bin) {
        const auto look = [&](const auto* expression) {
            if (expression != nullptr) expression->visit(*this);
        };
        look(bin.getNumberOfBinsExpr());
        look(bin.getSetCoverageExpr());
        look(bin.getWithExpr());
        look(bin.getCrossSelectExpr());
        for (const auto* value : bin.getValues())
            look(value);
        for (const auto& set : bin.getTransList())
            for (const auto& range : set)
                range.visitExprs(*this);
    }

    void handle(const ast::CoverpointSymbol& point) { members(point); }
    void handle(const ast::CoverCrossSymbol& cross) { members(cross); }

    void handle(const ast::NamedValueExpression& name) { note(name.symbol); }

    void handle(const ast::MemberAccessExpression& access) {
        note(access.member);
        visitDefault(access);
    }

private:
    /// The bins, and not the expression that is sampled or the options.
    void members(const ast::Scope& scope) {
        for (const auto& member : scope.members())
            member.visit(*this);
    }

    void note(const ast::Symbol& symbol) {
        if (const auto* constant = instanceConstant(symbol)) found.insert(constant);
    }
};

/// One arm of a statement: of an if, a case and the like only one is taken; a
/// loop and a fork-join_none have one.
struct Arm {
    const ast::Statement* statement;
    std::size_t index;
    const char* repeats;  ///< "loop" or "fork-join_none", and null for the others.
};

/// A constructor's assignments to instance constants and its constructions of
/// covergroups, in the order of the text.
class ConstructorSteps
    : public ast::ASTVisitor<ConstructorSteps,
                             ast::VisitFlags::Statements | ast::VisitFlags::Expressions> {
public:
    struct Step {
        const ast::ClassPropertySymbol* constant;  ///< Null for a construction.
        const ast::CovergroupType* group;
        slang::SourceLocation at;
        std::vector<Arm> arms;
    };
    std::vector<Step> steps;

    void handle(const ast::AssignmentExpression& assignment) {
        visitDefault(assignment);
        written(assignment.left(), assignment.sourceRange.start());
    }

    void handle(const ast::NewCovergroupExpression& construction) {
        visitDefault(construction);
        if (const auto* group = construction.type->getCanonicalType().as_if<ast::CovergroupType>())
            steps.push_back({nullptr, group, construction.sourceRange.start(), arms_});
    }

    void handle(const ast::ConditionalStatement& choice) {
        for (const auto& condition : choice.conditions)
            condition.expr->visit(*this);
        arm(choice, 0, nullptr, choice.ifTrue);
        if (choice.ifFalse != nullptr) arm(choice, 1, nullptr, *choice.ifFalse);
    }

    void handle(const ast::CaseStatement& choice) { alternatives(choice); }
    void handle(const ast::PatternCaseStatement& choice) { alternatives(choice); }

    void handle(const ast::RandCaseStatement& choice) {
        std::size_t index = 0;
        for (const auto& item : choice.items)
            arm(choice, index++, nullptr, *item.stmt);
    }

    void handle(const ast::ForLoopStatement& loop) { repeated(loop); }
    void handle(const ast::RepeatLoopStatement& loop) { repeated(loop); }
    void handle(const ast::ForeachLoopStatement& loop) { repeated(loop); }
    void handle(const ast::WhileLoopStatement& loop) { repeated(loop); }
    void handle(const ast::DoWhileLoopStatement& loop) { repeated(loop); }
    void handle(const ast::ForeverLoopStatement& loop) { repeated(loop); }

    void handle(const ast::BlockStatement& block) {
        if (block.blockKind == ast::StatementBlockKind::JoinNone)
            arm(block, 0, "fork-join_none", block.body);
        else
            visitDefault(block);
    }

private:
    void arm(const ast::Statement& statement, std::size_t index, const char* repeats,
             const ast::Statement& body) {
        arms_.push_back({&statement, index, repeats});
        body.visit(*this);
        arms_.pop_back();
    }

    template <typename Loop> void repeated(const Loop& loop) { arm(loop, 0, "loop", loop.body); }

    template <typename Choice> void alternatives(const Choice& choice) {
        std::size_t index = 0;
        for (const auto& item : choice.items)
            arm(choice, index++, nullptr, *item.stmt);
        if (choice.defaultCase != nullptr) arm(choice, index, nullptr, *choice.defaultCase);
    }

    /// The constant that the left side of an assignment names or has a part of.
    void written(const ast::Expression& target, slang::SourceLocation at) {
        const ast::Symbol* symbol = nullptr;
        if (const auto* parts = target.as_if<ast::ConcatenationExpression>()) {
            for (const auto* part : parts->operands())
                written(*part, at);
        } else if (const auto* element = target.as_if<ast::ElementSelectExpression>()) {
            written(element->value(), at);
        } else if (const auto* range = target.as_if<ast::RangeSelectExpression>()) {
            written(range->value(), at);
        } else if (const auto* member = target.as_if<ast::MemberAccessExpression>()) {
            symbol = &member->member;
            if (instanceConstant(*symbol) == nullptr) written(member->value(), at);
        } else if (const auto* name = target.as_if<ast::NamedValueExpression>()) {
            symbol = &name->symbol;
        }
        if (symbol == nullptr) return;
        if (const auto* constant = instanceConstant(*symbol))
            steps.push_back({constant, nullptr, at, arms_});
    }

    std::vector<Arm> arms_;
};

/// What is wrong with an assignment of a constant that a covergroup reads, or
/// null.
std::optional<std::string> misplaced(const ConstructorSteps::Step& assignment,
                                     const ConstructorSteps::Step& construction, bool after) {
    const auto& a = assignment.arms;
    const auto& b = construction.arms;
    std::size_t depth = 0;
    for (; depth < a.size() && depth < b.size() && a[depth].statement == b[depth].statement;
         ++depth) {
        if (a[depth].index != b[depth].index) return std::nullopt;  // Only one of them runs.
        if (a[depth].repeats != nullptr)
            return "in the body of the " + std::string(a[depth].repeats) + " that constructs";
    }
    if (after) return "after the construction of";
    return std::nullopt;
}

class ConstructorVisitor : public ast::ASTVisitor<ConstructorVisitor, ast::VisitFlags::AllGood> {
public:
    std::map<slang::SourceLocation, std::string> errors;

    void handle(const ast::SubroutineSymbol& subroutine) {
        if (!subroutine.flags.has(ast::MethodFlags::Constructor)) return;
        ConstructorSteps constructor;
        subroutine.getBody().visit(constructor);
        const auto& steps = constructor.steps;
        for (std::size_t g = 0; g < steps.size(); ++g) {
            if (steps[g].group == nullptr) continue;
            const auto& constants = constantsOf(*steps[g].group);
            for (std::size_t c = 0; c < steps.size(); ++c) {
                if (!constants.contains(steps[c].constant)) continue;
                if (const auto where = misplaced(steps[c], steps[g], c > g))
                    errors.try_emplace(steps[c].at, "the instance constant '" +
                                                        std::string(steps[c].constant->name) +
                                                        "' is set " + *where +
                                                        " a covergroup whose bins read it "
                                                        "(IEEE 1800-2023 19.5)");
            }
        }
    }

private:
    const Constants& constantsOf(const ast::CovergroupType& group) {
        const auto [at, added] = constants_.try_emplace(&group);
        if (added) {
            BinConstants bins;
            for (const auto& member : group.getBody().members())
                member.visit(bins);
            at->second = std::move(bins.found);
        }
        return at->second;
    }

    std::map<const ast::CovergroupType*, Constants> constants_;
};

}  // namespace

QueryCheckResult checkCovergroupConstants(ast::Compilation& compilation) {
    ConstructorVisitor constructors;
    compilation.getRoot().visit(constructors);
    QueryCheckResult result;
    const auto& sourceManager = *compilation.getSourceManager();
    for (const auto& [at, message] : constructors.errors) {
        ++result.numErrors;
        rememberError(result.firstError, sourceManager, at, message);
        result.diagnostics += diagnosticPlace(sourceManager, at) + ": error: " + message + "\n";
    }
    return result;
}

}  // namespace kirimasim::front
