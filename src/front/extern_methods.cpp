// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "extern_methods.h"

#include <algorithm>

#include "slang/ast/ASTContext.h"
#include "slang/ast/Lookup.h"
#include "slang/ast/Scope.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/syntax/AllSyntax.h"

namespace kirimasim::front {

namespace ast = slang::ast;

namespace {

/// The prototype in the interface, or null for a method with a body.
const ast::MethodPrototypeSymbol* externPrototype(const ast::SubroutineSymbol& method) {
    return isExternMethod(method) ? method.getPrototype() : nullptr;
}

/// The interface port, or the interface instance of its own, through which a
/// module defines the method: `task port.name;`.
const ast::Symbol* definedThrough(const ast::SubroutineSymbol& definition) {
    const auto* syntax = definition.getSyntax();
    const auto* scope = definition.getParentScope();
    if (syntax == nullptr || scope == nullptr) return nullptr;
    const auto& written = syntax->as<slang::syntax::FunctionDeclarationSyntax>();
    return ast::Lookup::unqualified(*scope, written.prototype->name->getFirstToken().valueText());
}

}  // namespace

bool isExternMethod(const ast::SubroutineSymbol& method) {
    return method.flags.has(ast::MethodFlags::InterfaceExtern);
}

bool isBroadcast(const ast::SubroutineSymbol& method) {
    const auto* prototype = externPrototype(method);
    return prototype != nullptr && prototype->flags.has(ast::MethodFlags::ForkJoin);
}

std::vector<const ast::SubroutineSymbol*> definitionsOf(const ast::SubroutineSymbol& method) {
    if (!isExternMethod(method)) return {&method};
    std::vector<const ast::SubroutineSymbol*> found;
    if (const auto* prototype = externPrototype(method))
        for (const auto* one = prototype->getFirstExternImpl(); one != nullptr;
             one = one->getNextImpl())
            found.push_back(one->impl);
    // slang puts each definition that it meets before the others.
    std::ranges::reverse(found);
    return found;
}

const ast::SubroutineSymbol& definitionOf(const ast::SubroutineSymbol& method) {
    const auto all = definitionsOf(method);
    return all.empty() ? method : *all.front();
}

const ast::SubroutineSymbol*
definitionThrough(const ast::SubroutineSymbol& method,
                  std::span<const ast::HierarchicalReference::Element> path) {
    const auto all = definitionsOf(method);
    // The name through an instance of the interface is the interface's own.
    for (const auto& element : path)
        if (element.symbol->kind == ast::SymbolKind::InterfacePort)
            for (const auto* definition : all)
                if (element.symbol == definedThrough(*definition)) return definition;
    return nullptr;
}

const ast::SubroutineSymbol* definitionNamed(const ast::CallExpression& call,
                                             const ast::Symbol& place) {
    // slang keeps no path in a call, so the name is looked up again.
    const auto* name = call.syntax;
    if (name != nullptr && name->kind == slang::syntax::SyntaxKind::InvocationExpression)
        name = name->as<slang::syntax::InvocationExpressionSyntax>().left.get();
    const auto* const* called = std::get_if<const ast::SubroutineSymbol*>(&call.subroutine);
    if (name == nullptr || !slang::syntax::NameSyntax::isKind(name->kind) || called == nullptr)
        return nullptr;
    const auto* scope = place.isScope() ? &place.as<ast::Scope>() : place.getParentScope();
    ast::LookupResult result;
    ast::Lookup::name(name->as<slang::syntax::NameSyntax>(),
                      ast::ASTContext(*scope, ast::LookupLocation::max), ast::LookupFlags::None,
                      result);
    return result.found == *called ? definitionThrough(**called, result.path) : nullptr;
}

}  // namespace kirimasim::front
