// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "virtual_methods.h"

#include "slang/ast/types/AllTypes.h"

namespace kirimasim::front {

namespace ast = slang::ast;

namespace {

const ast::ClassType* baseOf(const ast::ClassType& type) {
    const auto* base = type.getBaseClass();
    return base != nullptr && base->getCanonicalType().isClass()
               ? &base->getCanonicalType().as<ast::ClassType>()
               : nullptr;
}

}  // namespace

const ast::SubroutineSymbol* methodSymbol(const ast::Symbol& symbol) {
    if (symbol.kind == ast::SymbolKind::Subroutine) return &symbol.as<ast::SubroutineSymbol>();
    if (symbol.kind == ast::SymbolKind::MethodPrototype)
        return symbol.as<ast::MethodPrototypeSymbol>().getSubroutine();
    return nullptr;
}

const ast::SubroutineSymbol* overriddenMethod(const ast::SubroutineSymbol& method) {
    if (const auto* known = method.getOverride()) return known;
    if (method.flags.has(ast::MethodFlags::Constructor | ast::MethodFlags::BuiltIn)) return nullptr;
    const auto* scope = method.getParentScope();
    if (scope == nullptr || scope->asSymbol().kind != ast::SymbolKind::ClassType) return nullptr;
    const auto* base = baseOf(scope->asSymbol().as<ast::ClassType>());
    return base != nullptr ? implementingMethod(*base, method.name) : nullptr;
}

bool isInheritedConstructor(const ast::SubroutineSymbol& method) {
    return method.flags.has(ast::MethodFlags::BuiltIn) &&
           method.flags.has(ast::MethodFlags::Constructor) &&
           method.flags.has(ast::MethodFlags::DefaultedSuperArg);
}

bool isVirtualMethod(const ast::SubroutineSymbol& method) {
    return method.isVirtual() || overriddenMethod(method) != nullptr;
}

const ast::SubroutineSymbol* implementingMethod(const ast::ClassType& type, std::string_view name) {
    for (const auto* at = &type; at != nullptr; at = baseOf(*at)) {
        // Members of the classes above are found here too, unless hidden.
        const auto* symbol = at->find(name);
        const auto* method = symbol != nullptr ? methodSymbol(*symbol) : nullptr;
        if (method != nullptr && isVirtualMethod(*method)) return method;
    }
    return nullptr;
}

}  // namespace kirimasim::front
