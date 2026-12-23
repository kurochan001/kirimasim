// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/front/front.h"

#include <algorithm>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "elaborate.h"
#include "first_diagnostic.h"
#include "foreign.h"
#include "lowerer.h"
#include "query_checks.h"
#include "slang/analysis/AnalysisManager.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/symbols/CompilationUnitSymbols.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/ParameterSymbols.h"
#include "slang/diagnostics/AnalysisDiags.h"
#include "slang/driver/Driver.h"
#include "slang/syntax/AllSyntax.h"
#include "slang/syntax/SyntaxTree.h"

namespace kirimasim::front {

bool setUpDriver(slang::driver::Driver& driver, std::span<const std::string> args) {
    driver.addStandardArgs();
    // CLI.md 2.1 uses the last --compat even inside an argument file. Slang
    // now keeps the first enum there. Its string callbacks still see every
    // occurrence in order, including nested -f and -F files.
    driver.cmdLine.addRenameCommand("--compat,--kirimasim-compat");
    driver.cmdLine.add(
        "--kirimasim-compat",
        [&driver](std::string_view mode) -> std::string {
            using slang::driver::CompatMode;
            if (mode == "default")
                driver.options.compat = CompatMode::Default;
            else if (mode == "vcs")
                driver.options.compat = CompatMode::Vcs;
            else if (mode == "all")
                driver.options.compat = CompatMode::All;
            else
                return "invalid value for --compat (expected default, vcs or all)";
            return {};
        },
        "Set the compatibility profile", "<mode>");
    std::vector<const char*> argv;
    argv.push_back("kirimasim");
    argv.push_back("--std=1800-2023");  // always IEEE 1800-2023 (CLI.md 2.1)
    // Code the standard forbids, which slang reports with warnings, is an
    // error, and the warning 13.4.1 asks for is on (CLI.md 2.1).
    argv.push_back("-Werror=constraint-solve-cycle");    // IEEE 1800-2023 18.5.9
    argv.push_back("-Werror=unsized-concat");            // 11.4.12
    argv.push_back("-Werror=negative-timing-limit");     // Tables 31-1 to 31-11
    argv.push_back("-Werror=invalid-clocking-delay");    // 14.3, 14.11
    argv.push_back("-Wisunbounded-param-arg");           // 20.6.3
    argv.push_back("-Werror=isunbounded-param-arg");     // 20.6.3
    argv.push_back("-Werror=format-multibit-strength");  // 21.2.1.4
    argv.push_back("-Werror=explicit-static");           // 6.21
    argv.push_back("-Werror=nonstandard-randomize");     // 18.12
    argv.push_back("-Wunused-result");                   // 13.4.1
    // kirimasim gives its own warnings for the bin values of 19.5.7, with
    // what each value does (UNSPECIFIED_BEHAVIOR.md L12; CLI.md 2.1).
    argv.push_back("-Wno-coverage-bin-value");
    // 1800-2023 gives each edge-sensitive path a form without a data source
    // (Syntax 30-4, A.7.2; 30.4.3), which slang reports as an error (CLI.md 2.1).
    argv.push_back("-Wno-edge-path-no-data-source");
    // slang's errors on code the standard allows are warnings (CLI.md 2.1),
    // before the user's options, so that -Werror=<name> wins.
    for (const char* allowed : {"-Wno-error=index-oob", "-Wno-error=range-oob",
                                "-Wno-error=string-int-concat", "-Wno-error=string-in-constraint"})
        argv.push_back(allowed);
    for (const auto& a : args)
        argv.push_back(a.c_str());
    if (!driver.parseCommandLine(static_cast<int>(argv.size()), argv.data())) return false;
    // The threads of slang's pool have the system's default stack, too
    // small for statements nested about 1000 deep on macOS (#35).
    driver.options.numThreads = 1;
    if (!driver.processOptions()) return false;
    // An always procedure that never waits deadlocks at time 0 (9.2.2.1),
    // which the standard describes but does not forbid: it runs as
    // initial forever does. slang's error for it has no option name.
    driver.diagEngine.setSeverity(slang::diag::AlwaysWithoutTimingControl,
                                  slang::DiagnosticSeverity::Ignored);
    return true;
}

bool chooseConfigTop(slang::driver::Driver& driver, std::string& diagnostics,
                     std::optional<InputError>& firstError) {
    namespace syntax = slang::syntax;
    std::vector<const syntax::ConfigDeclarationSyntax*> configs;
    for (const auto& tree : driver.syntaxTrees) {
        if (tree->isLibraryUnit || tree->root().kind != syntax::SyntaxKind::CompilationUnit)
            continue;
        for (const syntax::MemberSyntax* member :
             tree->root().as<syntax::CompilationUnitSyntax>().members) {
            if (member->kind == syntax::SyntaxKind::ConfigDeclaration)
                configs.push_back(&member->as<syntax::ConfigDeclarationSyntax>());
        }
    }
    if (configs.empty()) return true;

    // A config that another config uses (33.4.2) configures a part of the
    // design below its user; the others are the top configs.
    std::vector<std::string_view> used;
    for (const auto* config : configs) {
        for (const syntax::ConfigRuleSyntax* rule : config->rules) {
            const syntax::ConfigRuleClauseSyntax* clause = nullptr;
            if (rule->kind == syntax::SyntaxKind::InstanceConfigRule)
                clause = rule->as<syntax::InstanceConfigRuleSyntax>().ruleClause;
            else if (rule->kind == syntax::SyntaxKind::CellConfigRule)
                clause = rule->as<syntax::CellConfigRuleSyntax>().ruleClause;
            if (clause == nullptr || clause->kind != syntax::SyntaxKind::ConfigUseClause) continue;
            const auto& use = clause->as<syntax::ConfigUseClauseSyntax>();
            if (use.name != nullptr && use.config.valid() && !use.config.isMissing())
                used.push_back(use.name->cell.valueText());
        }
    }
    std::vector<const syntax::ConfigDeclarationSyntax*> tops;
    for (const auto* config : configs) {
        if (std::find(used.begin(), used.end(), config->name.valueText()) == used.end())
            tops.push_back(config);
    }

    // The second of two configs that fit, which the standard leaves open.
    const auto ambiguous = [&](const syntax::ConfigDeclarationSyntax& first,
                               const syntax::ConfigDeclarationSyntax& second, std::string_view why,
                               std::string_view ask) {
        const slang::SourceManager& sm = driver.sourceManager;
        const slang::SourceLocation sl = second.name.location();
        const std::string message = "a second config '" + std::string(second.name.valueText()) +
                                    "'" + std::string(why) + ", after '" +
                                    std::string(first.name.valueText()) +
                                    "'; name the one to use with " + std::string(ask);
        rememberError(firstError, sm, sl, message);
        diagnostics += diagnosticPlace(sm, sl) + ": error: " + message + "\n";
        return false;
    };

    auto& topModules = driver.options.topModules;
    if (topModules.empty()) {
        if (tops.size() > 1) return ambiguous(*tops[0], *tops[1], " in the sources", "--top");
        if (tops.size() == 1)
            topModules.push_back(std::string(tops[0]->name.valueText()) + ":config");
        return true;
    }
    // --top naming a module takes the top config whose design statement
    // names it, as putting that config among the sources gives it (33.5.4).
    for (std::string& top : topModules) {
        if (top.ends_with(":config")) continue;
        const syntax::ConfigDeclarationSyntax* chosen = nullptr;
        for (const auto* config : tops) {
            const bool names = std::any_of(config->topCells.begin(), config->topCells.end(),
                                           [&](const syntax::ConfigCellIdentifierSyntax* cell) {
                                               return cell->cell.valueText() == top;
                                           });
            if (!names) continue;
            if (chosen != nullptr) {
                return ambiguous(*chosen, *config, " names '" + top + "' in its design statement",
                                 "--top=<config>:config");
            }
            chosen = config;
        }
        if (chosen != nullptr) top = std::string(chosen->name.valueText()) + ":config";
    }
    // Two modules that one config names give it once.
    std::vector<std::string> unique;
    for (const std::string& top : topModules) {
        if (std::find(unique.begin(), unique.end(), top) == unique.end()) unique.push_back(top);
    }
    topModules = std::move(unique);
    return true;
}

std::size_t checkParameterOverrides(const slang::driver::Driver& driver,
                                    slang::ast::Compilation& compilation, std::string& diagnostics,
                                    std::optional<InputError>& firstError) {
    namespace ast = slang::ast;
    const auto& options = driver.options.paramOverrides;
    if (options.empty()) return 0;
    const auto tops = compilation.getRoot().topInstances;

    // Why -G<name> cannot override a parameter; empty if it can.
    const auto objection = [&](std::string_view name) -> std::string {
        bool found = false;
        for (const auto* top : tops) {
            for (const auto* parameter : top->body.getParameters()) {
                if (parameter->symbol.name != name) continue;
                const bool local = parameter->isLocalParam();
                if (local || parameter->symbol.kind == ast::SymbolKind::TypeParameter)
                    return "'" + std::string(name) + "' of top module '" + std::string(top->name) +
                           "' is a " + (local ? "localparam (6.20.4)" : "type parameter");
                found = true;
            }
        }
        return found ? "" : "no top module has a parameter '" + std::string(name) + "'";
    };
    std::size_t errors = 0;
    std::vector<std::string_view> seen;
    for (const std::string& option : options) {
        const std::string_view text = option;
        const auto equals = text.find('=');
        const auto name = text.substr(0, equals);
        std::string message;
        if (equals == std::string_view::npos || name.empty() || equals + 1 == text.size())
            message = "it needs the form -G<name>=<value>";
        else if (name.find('.') != std::string_view::npos)
            message = "a path is not allowed; name a parameter of a top module";
        else if (std::find(seen.begin(), seen.end(), name) != seen.end())
            message = "'" + std::string(name) + "' is given more than once";
        else
            message = objection(name);
        seen.push_back(name);
        if (message.empty()) continue;
        message.insert(0, "-G" + option + ": ");
        diagnostics.append("kirimasim: error: ").append(message).append("\n");
        if (!firstError) firstError.emplace(InputError{std::move(message)});
        ++errors;
    }
    return errors;
}

ParseResult parseAndElaborate(std::span<const std::string> files) {
    return elaborate(files, {}, {});
}

ParseResult elaborate(std::span<const std::string> files, std::span<const ForeignRoutine> routines,
                      const std::function<void(slang::ast::Compilation&)>& visit) {
    ParseResult result;
    result.numFiles = files.size();

    slang::driver::Driver driver;
    driver.diagEngine.addClient(std::make_shared<ResultDiagnosticClient>(result.firstError));
    if (!setUpDriver(driver, files)) {
        result.numErrors = driver.diagEngine.getNumErrors();
        result.numWarnings = driver.diagEngine.getNumWarnings();
        return result;
    }

    // Collect diagnostics into a string instead of letting slang print them.
    driver.diagEngine.removeClient(driver.textDiagClient);
    auto client = std::make_shared<TextDiagnostics>();
    driver.diagEngine.addClient(client);

    const bool parsed = driver.parseAllSources();
    result.numSyntaxTrees = driver.syntaxTrees.size();

    std::string configError;
    if (parsed && !chooseConfigTop(driver, configError, result.firstError)) {
        result.numErrors = driver.diagEngine.getNumErrors() + 1;
        result.numWarnings = driver.diagEngine.getNumWarnings();
        result.diagnostics = client->getString() + configError;
        return result;
    }
    bool compiled = false;
    std::size_t overrideErrors = 0;
    QueryCheckResult queries;
    if (parsed) {
        auto compilation = driver.createCompilation();
        std::string foreignError;
        if (!routines.empty() && !registerForeign(*compilation, routines, foreignError)) {
            result.firstError.emplace(InputError{foreignError});
            result.diagnostics = "kirimasim: error: " + foreignError + "\n";
            result.numErrors = 1;
            return result;
        }
        overrideErrors =
            checkParameterOverrides(driver, *compilation, result.diagnostics, result.firstError);
        driver.reportCompilation(*compilation, /* quiet */ true);
        driver.runAnalysis(*compilation);
        compiled = driver.reportDiagnostics(/* quiet */ true);
        if (compiled && overrideErrors == 0) {
            queries = checkElaboratedDeclarations(*compilation);
            if (visit && queries.numErrors == 0) visit(*compilation);
        }
    }

    if (!result.firstError) result.firstError = std::move(queries.firstError);
    result.numErrors = driver.diagEngine.getNumErrors() + queries.numErrors + overrideErrors;
    result.numWarnings = driver.diagEngine.getNumWarnings();
    result.diagnostics += client->getString() + queries.diagnostics;
    result.success = parsed && compiled && result.numErrors == 0;
    return result;
}

}  // namespace kirimasim::front
