// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "foreign.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/Lookup.h"
#include "slang/ast/SystemSubroutine.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/types/Type.h"
#include "slang/syntax/AllSyntax.h"
#include "slang/syntax/SyntaxTree.h"
#include <memory>
#include <set>
#include <vector>
namespace kirimasim::front {
namespace {
// slang indexes built-ins both by name and by a token's known-name ID.
// addSystemSubroutine inserts without replacing. Give only overridden
// SystemName nodes an unspellable lookup key of the same length. The
// spelling in the source manager, token positions, trivia, and all other
// uses of the identifier (including strings) stay intact.
void bindOverrides(slang::syntax::SyntaxTree& tree, const std::set<std::string_view>& overrides) {
    using namespace slang::syntax;
    std::vector<SyntaxNode*> work{&tree.root()};
    while (!work.empty()) {
        auto* node = work.back();
        work.pop_back();
        if (node->kind == SyntaxKind::SystemName) {
            auto& token = node->as<SystemNameSyntax>().systemIdentifier;
            if (!overrides.contains(token.valueText())) continue;
            auto key = tree.allocator().copyFrom<char>(token.valueText());
            key.front() = '@';
            token =
                slang::parsing::Token(tree.allocator(), token.kind, token.trivia(),
                                      std::string_view(key.data(), key.size()), token.location(),
                                      slang::parsing::KnownSystemName::Unknown);
            continue;
        }
        for (std::size_t i = 0; i < node->getChildCount(); ++i)
            if (auto* child = node->childNode(i)) work.push_back(child);
    }
}

class Foreign final : public slang::ast::SystemSubroutine {
public:
    Foreign(std::string name, const slang::ast::Type& result, bool task)
        : SystemSubroutine(std::move(name), task ? slang::ast::SubroutineKind::Task
                                                 : slang::ast::SubroutineKind::Function),
          result_(result) {}
    const slang::ast::Expression& bindArgument(std::size_t index,
                                               const slang::ast::ASTContext& context,
                                               const slang::syntax::ExpressionSyntax& syntax,
                                               const Args& bound) const override {
        // VPI accepts scope and primitive names as arguments (37.42).
        // Bind ordinary expressions normally, including calls without parentheses.
        using namespace slang::ast;
        if (slang::syntax::NameSyntax::isKind(syntax.kind)) {
            const auto& name = syntax.as<slang::syntax::NameSyntax>();
            constexpr auto flags =
                LookupFlags::AllowUpwardInstances | LookupFlags::AllowRoot | LookupFlags::AllowUnit;
            LookupResult result;
            Lookup::name(name, context, flags, result);
            if (result.found && !result.hasError() && result.selectors.empty()) {
                switch (result.found->kind) {
                    case SymbolKind::Instance:
                    case SymbolKind::GenerateBlock:
                    case SymbolKind::StatementBlock:
                    case SymbolKind::PrimitiveInstance:
                        return ArbitrarySymbolExpression::fromSyntax(context.getCompilation(), name,
                                                                     context, flags);
                    default: break;
                }
            }
        }
        return SystemSubroutine::bindArgument(index, context, syntax, bound);
    }
    /// 37.42, detail 8: an argument can be left out of a call.
    bool allowEmptyArgument(std::size_t) const override { return true; }
    const slang::ast::Type& checkArguments(const slang::ast::ASTContext&, const Args&,
                                           slang::SourceRange,
                                           const slang::ast::Expression*) const override {
        return result_;
    }
    slang::ConstantValue eval(slang::ast::EvalContext& context, const Args&,
                              slang::SourceRange range,
                              const slang::ast::CallExpression::SystemCallInfo&) const override {
        notConst(context, range);
        return nullptr;
    }

private:
    const slang::ast::Type& result_;
};
}  // namespace
// Only a standalone task statement has an unambiguous void type. A function
// expression with no declaration must still be diagnosed by the compiler.
std::vector<ForeignRoutine> withUnresolvedTasks(slang::ast::Compilation& compilation,
                                                std::span<const ForeignRoutine> routines) {
    using namespace slang::syntax;
    std::vector<ForeignRoutine> result(routines.begin(), routines.end());
    std::set<std::string> names;
    for (const auto& routine : routines)
        names.insert(routine.name);
    for (const auto& tree : compilation.getSyntaxTrees()) {
        std::vector<const SyntaxNode*> pending{&tree->root()};
        while (!pending.empty()) {
            const auto* node = pending.back();
            pending.pop_back();
            if (node->kind == SyntaxKind::SystemName) {
                const SyntaxNode* statement = node->parent;
                if (statement && statement->kind == SyntaxKind::InvocationExpression)
                    statement = statement->parent;
                if (!statement || statement->kind != SyntaxKind::ExpressionStatement) continue;
                const auto name = node->as<SystemNameSyntax>().systemIdentifier.valueText();
                if (name.size() > 1 && name.front() == '$' &&
                    !compilation.getSystemSubroutine(name) && names.emplace(name).second)
                    result.push_back({std::string(name), sir::voidType()});
                continue;
            }
            for (auto i = node->getChildCount(); i != 0; --i)
                if (const auto* child = node->childNode(i - 1)) pending.push_back(child);
        }
    }
    return result;
}
bool registerForeign(slang::ast::Compilation& compilation, std::span<const ForeignRoutine> routines,
                     std::string& error) {
    std::set<std::string_view> registered, overrides;
    for (const auto& routine : routines) {
        if (!registered.insert(routine.name).second) {
            error = "duplicate VPI system routine '" + routine.name + "'";
            return false;
        }
        std::string key = routine.name;
        if (compilation.getSystemSubroutine(key)) {
            overrides.insert(routine.name);
            key.front() = '@';
        }
        const slang::ast::Type* result = &compilation.getVoidType();
        if (routine.result.kind == sir::TypeKind::Real)
            result = &compilation.getRealType();
        else if (sir::isIntegral(routine.result)) {
            slang::bitmask<slang::ast::IntegralFlags> flags = slang::ast::IntegralFlags::FourState;
            if (sir::isSigned(routine.result)) flags |= slang::ast::IntegralFlags::Signed;
            result = &compilation.getType(routine.result.width, flags);
        }
        compilation.addSystemSubroutine(std::make_shared<Foreign>(
            std::move(key), *result, routine.result.kind == sir::TypeKind::Void));
    }
    if (!overrides.empty())
        for (const auto& tree : compilation.getSyntaxTrees())
            bindOverrides(*tree, overrides);
    return true;
}
}  // namespace kirimasim::front
