// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "first_diagnostic.h"
#include "slang/ast/Scope.h"
#include "slang/ast/Symbol.h"
#include "slang/ast/symbols/BlockSymbols.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/diagnostics/DeclarationsDiags.h"

#include <string>
#include <string_view>
#include <variant>

namespace kirimasim::front {

namespace {

namespace ast = slang::ast;

const char* taskSeverity(slang::DiagCode code) {
    if (code == slang::diag::FatalTask) return "fatal";
    if (code == slang::diag::ErrorTask) return "error";
    if (code == slang::diag::WarningTask) return "warning";
    if (code == slang::diag::InfoTask) return "info";
    return nullptr;
}

// The scope of the elaboration task at `at` inside `scope`, through the
// generate blocks elaboration kept.
const ast::Symbol* taskScope(const ast::Scope& scope, slang::SourceLocation at) {
    for (const ast::Symbol& member : scope.members()) {
        if (member.kind == ast::SymbolKind::ElabSystemTask && member.location == at)
            return &scope.asSymbol();
        const ast::Symbol* found = nullptr;
        if (member.kind == ast::SymbolKind::GenerateBlock &&
            !member.as<ast::GenerateBlockSymbol>().isUninstantiated)
            found = taskScope(member.as<ast::GenerateBlockSymbol>(), at);
        else if (member.kind == ast::SymbolKind::GenerateBlockArray)
            found = taskScope(member.as<ast::GenerateBlockArraySymbol>(), at);
        if (found != nullptr) return found;
    }
    return nullptr;
}

}  // namespace

void TextDiagnostics::report(const slang::ReportedDiagnostic& diagnostic) {
    const slang::Diagnostic& d = diagnostic.originalDiagnostic;
    const char* severity = taskSeverity(d.code);
    if (severity == nullptr) {
        if (!engineSet_) {
            text_.setEngine(*engine);
            engineSet_ = true;
        }
        text_.report(diagnostic);
        out_ += text_.getString();
        text_.clear();
        return;
    }
    const slang::SourceLocation file = sourceManager->getFileLoc(diagnostic.location);
    out_ += std::string(sourceManager->getFileName(file)) + ":" +
            std::to_string(sourceManager->getLineNumber(file)) + ": " + severity + ": ";
    // slang puts ": " before a message that is not empty.
    if (!d.args.empty())
        if (const auto* message = std::get_if<std::string>(&d.args[0]))
            out_ += std::string_view(*message).substr(message->starts_with(": ") ? 2 : 0);
    // slang names the instance, not the scope, of a call that only some
    // instances of a module make, and gives their number (with those that
    // share its elaboration).
    const ast::Symbol* scope = d.symbol;
    if (scope != nullptr && scope->kind == ast::SymbolKind::Instance)
        if (const ast::Symbol* inner =
                taskScope(scope->as<ast::InstanceSymbol>().body, diagnostic.location))
            scope = inner;
    if (scope != nullptr) {
        out_ += " [" + scope->getHierarchicalPath();
        if (d.coalesceCount && *d.coalesceCount > 1)
            out_ += ", in " + std::to_string(*d.coalesceCount) + " instances";
        out_ += ']';
    }
    out_ += '\n';
}

}  // namespace kirimasim::front
