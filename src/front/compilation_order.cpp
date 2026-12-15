// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "compilation_order.h"
#include "first_diagnostic.h"

#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "slang/ast/Compilation.h"
#include "slang/ast/symbols/CompilationUnitSymbols.h"
#include "slang/syntax/AllSyntax.h"
#include "slang/syntax/SyntaxTree.h"
#include "slang/syntax/SyntaxVisitor.h"
#include "slang/text/SourceManager.h"

namespace kirimasim::front {

namespace {

namespace ast = slang::ast;
namespace syntax = slang::syntax;

/// The names written before `::` that may name a package (26.3), and the
/// names of the types that such a name may name instead (8.23): a class, a
/// typedef that may stand for one, a covergroup or a type parameter.
class PackageReferenceFinder : public syntax::SyntaxVisitor<PackageReferenceFinder> {
public:
    std::vector<std::pair<std::string_view, slang::SourceLocation>> imports;
    std::vector<std::pair<std::string_view, slang::SourceLocation>> scoped;
    std::set<std::string_view> typeNames;

    void handle(const syntax::PackageImportItemSyntax& item) {
        if (item.package.kind == slang::parsing::TokenKind::Identifier)
            imports.emplace_back(item.package.valueText(), item.package.location());
        visitDefault(item);
    }

    void handle(const syntax::ScopedNameSyntax& name) {
        if (name.separator.kind == slang::parsing::TokenKind::DoubleColon &&
            name.left->kind == syntax::SyntaxKind::IdentifierName) {
            const auto& identifier = name.left->as<syntax::IdentifierNameSyntax>().identifier;
            scoped.emplace_back(identifier.valueText(), identifier.location());
        }
        visitDefault(name);
    }

    void handle(const syntax::ClassDeclarationSyntax& node) { type(node.name, node); }
    void handle(const syntax::TypedefDeclarationSyntax& node) { type(node.name, node); }
    void handle(const syntax::ForwardTypedefDeclarationSyntax& node) { type(node.name, node); }
    void handle(const syntax::CovergroupDeclarationSyntax& node) { type(node.name, node); }
    void handle(const syntax::TypeAssignmentSyntax& node) { type(node.name, node); }

private:
    template <typename Node> void type(slang::parsing::Token name, const Node& node) {
        typeNames.insert(name.valueText());
        visitDefault(node);
    }
};

}  // namespace

CompilationOrder::CompilationOrder(const ast::Compilation& compilation)
    : sourceManager_(*compilation.getSourceManager()) {
    // slang reads the files in the order of the command line and gives
    // each buffer a sort key in that order, the key by which it orders
    // diagnostics too; neither the order of the syntax trees nor that of a
    // tree's buffers is the order of the files when a unit has several.
    for (const auto& syntaxTree : compilation.getSyntaxTrees()) {
        if (syntaxTree->isLibraryUnit) continue;
        for (const auto buffer : syntaxTree->getSourceBufferIds())
            files_.try_emplace(buffer.getId(), sourceManager_.getSortKey(buffer));
    }
}

std::optional<std::vector<std::uint64_t>> CompilationOrder::key(slang::SourceLocation at) const {
    if (!at.valid() || at == slang::SourceLocation::NoLocation) return std::nullopt;
    // The offsets from the innermost included file out to the file of the
    // command line, each at the place where slang reports it.
    std::vector<std::uint64_t> offsets;
    at = sourceManager_.getFileLoc(at);
    while (true) {
        offsets.push_back(at.offset());
        const auto includedFrom = sourceManager_.getIncludedFrom(at.buffer());
        if (!includedFrom.valid()) break;
        at = sourceManager_.getFileLoc(includedFrom);
    }
    const auto file = files_.find(at.buffer().getId());
    if (file == files_.end()) return std::nullopt;
    std::vector<std::uint64_t> key{file->second};
    key.insert(key.end(), offsets.rbegin(), offsets.rend());
    return key;
}

std::optional<bool> CompilationOrder::before(slang::SourceLocation first,
                                             slang::SourceLocation second) const {
    const auto a = key(first);
    const auto b = key(second);
    if (!a || !b) return std::nullopt;
    return *a < *b;
}

QueryCheckResult checkPackageReferences(const ast::Compilation& compilation) {
    PackageReferenceFinder finder;
    for (const auto& tree : compilation.getSyntaxTrees())
        tree->root().visit(finder);
    const CompilationOrder order(compilation);
    const auto& sourceManager = *compilation.getSourceManager();
    // Each reference once, in the order of compilation.
    std::map<std::vector<std::uint64_t>,
             std::tuple<slang::SourceLocation, std::string_view, slang::SourceLocation>>
        errors;
    const auto check = [&](std::string_view name, slang::SourceLocation at) {
        const auto* package = compilation.getPackage(name);
        if (package == nullptr || package->getSyntax() == nullptr) return;
        const auto declared = package->getSyntax()->sourceRange().start();
        if (order.before(at, declared).value_or(false))
            errors.try_emplace(*order.key(at), at, name, package->location);
    };
    for (const auto& [name, at] : finder.imports)
        check(name, at);
    // A name before `::` names a class rather than a package when lookup
    // finds a class (8.23); a name that some type of the design has is left
    // to that lookup.
    for (const auto& [name, at] : finder.scoped)
        if (!finder.typeNames.contains(name)) check(name, at);
    QueryCheckResult result;
    for (const auto& [_, error] : errors) {
        const auto& [at, name, declared] = error;
        const std::string message = "package '" + std::string(name) +
                                    "' is referenced before it is compiled: its declaration "
                                    "comes later in the order of compilation (IEEE 1800-2023 "
                                    "26.3, 3.12)";
        ++result.numErrors;
        rememberError(result.firstError, sourceManager, at, message);
        result.diagnostics += diagnosticPlace(sourceManager, at) + ": error: " + message + "\n";
        result.diagnostics += diagnosticPlace(sourceManager, declared) + ": note: package '" +
                              std::string(name) + "' is declared here\n";
    }
    return result;
}

}  // namespace kirimasim::front
