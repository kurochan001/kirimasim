// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <cstdint>
#include <exception>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "elaborate.h"
#include "native_model.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/symbols/BlockSymbols.h"
#include "slang/ast/symbols/CompilationUnitSymbols.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/VariableSymbols.h"

namespace {
using namespace kirimasim;
namespace ast = slang::ast;

// Walk the elaborated hierarchy independently of lowering. Port symbols are
// represented by their internal nets or variables. Walk every instance body,
// including repetitions that share a canonical body in slang.
using Counts = std::map<std::string, unsigned>;
struct Declarations {
    Counts paths;
    std::map<std::string, Counts> automatic;

    void collect(const ast::Symbol& symbol, const std::string& instance = {},
                 std::string owner = {}) {
        using enum ast::SymbolKind;
        if (symbol.kind == GenerateBlock && symbol.as<ast::GenerateBlockSymbol>().isUninstantiated)
            return;
        if (symbol.kind == Instance) {
            collect(symbol.as<ast::InstanceSymbol>().body, symbol.getHierarchicalPath());
            return;
        }
        // Subroutine rows use the declaring instance and the routine's
        // simple name. Multiple generated copies can have the same key.
        if (symbol.kind == Subroutine) owner = instance + "." + std::string(symbol.name);
        if (symbol.kind == Variable || symbol.kind == FormalArgument) {
            const auto& variable = symbol.as<ast::VariableSymbol>();
            if (variable.flags.has(ast::VariableFlags::CompilerGenerated)) return;
            if (variable.lifetime == ast::VariableLifetime::Automatic) {
                ++automatic[owner][std::string(symbol.name)];
                return;
            }
            ++paths[symbol.getHierarchicalPath()];
        }
        if (symbol.kind == Net) ++paths[symbol.getHierarchicalPath()];
        if (symbol.isScope())
            for (const auto& child : symbol.as<ast::Scope>().members())
                collect(child, instance, owner);
    }
};

// Automatic variables are not public slots. Check their frame names and
// multiplicity separately (SIR_SPEC 7.4). A function used only in a constant
// expression has no run-time subroutine, hence no frame to bind.
bool checkFrames(const sir::Design& design, const Declarations& declarations) {
    std::map<std::string, Counts> frames;
    const auto add = [](const auto& body, Counts& counts) {
        for (const auto& row : body.frame)
            if (!row.name.empty() && row.home != sir::FrameHome::Capture) ++counts[row.name];
    };
    for (const auto& process : design.processes)
        add(process, frames[""]);
    for (const auto& sub : design.subroutines)
        add(sub, frames[sub.name]);
    unsigned total = 0;
    bool ok = true;
    for (const auto& [owner, variables] : declarations.automatic) {
        if (!owner.empty() && !frames.contains(owner)) {
            std::cout << "no run-time body for " << owner << '\n';
            continue;
        }
        for (const auto& [name, count] : variables) {
            total += count;
            const auto found = frames[owner][name];
            if (found < count) {
                std::cerr << owner << "." << name << ": " << found << " frame rows for " << count
                          << " automatic declarations\n";
                ok = false;
            }
        }
    }
    std::cout << "automatic declarations in run-time bodies=" << total << '\n';
    return ok;
}

// As in the driver with islands enabled, prepare and attach generated
// modules before creating the model. --dump-sir alone skips this path.
bool check(const sir::VerifiedDesign& input, const Counts& paths,
           const driver::NativeOptions& options) {
    const bool native = options.tier == driver::Tier::Native;
    const auto digest = analysis::designDigest(input);
    if (!digest) {
        std::cerr << "could not compute design digest\n";
        return false;
    }
    std::vector<analysis::IterationRow> iterations;
    const auto table = analysis::analyzeIslands(input, &iterations, digest);
    driver::IslandModules modules;
    vm::RunOptions run;
    run.islands = driver::islandMembers(input.design(), table, iterations);
    if (native) {
        const auto error = modules.prepare(input, table, *digest, options, driver::kDefaultMaxSteps,
                                           false, false, iterations);
        if (!error.empty()) {
            std::cerr << error << '\n';
            return false;
        }
        modules.bind(run);
    }
    vm::RunResult result;
    const auto model = vm::Model::create(input, result, run);
    if (!model) {
        std::cerr << "model creation failed: " << result.error << '\n';
        return false;
    }
    const char* tier = native ? "native" : "vm";
    unsigned total = 0, missing = 0;
    for (const auto& [base, count] : paths) {
        // Disambiguate unnamed block locals as specified in SIR_SPEC 3.1.
        for (unsigned i = 1; i <= count; ++i) {
            ++total;
            const auto name = i == 1 ? base : base + "~" + std::to_string(i);
            const auto slot = model->bind(name);
            if (!slot) {
                std::cerr << tier << " missing " << name << '\n';
                ++missing;
            } else if (sir::isIntegral(input.design().slot(*slot).type)) {
                std::vector<std::uint64_t> words(model->words(*slot));
                if (words.empty() || !model->read(*slot, words)) {
                    std::cerr << tier << " unreadable " << name << '\n';
                    ++missing;
                }
            }
        }
    }
    std::cout << tier << " declarations=" << total << " missing=" << missing
              << " native_loaded=" << modules.loaded() << '\n';
    return missing == 0 && total > 0;
}
}  // namespace

int main(int argc, char** argv) try {
    if (argc < 4) return 2;
    const std::vector<std::string> args(argv + 3, argv + argc);
    Declarations declarations;
    const auto result = kirimasim::front::elaborate(args, {}, [&](slang::ast::Compilation& comp) {
        for (const auto* top : comp.getRoot().topInstances)
            declarations.collect(*top);
    });
    if (!result.success) {
        std::cerr << result.diagnostics;
        return 1;
    }
    const auto compiled = kirimasim::front::compile(args);
    if (!compiled.verified) {
        std::cerr << compiled.diagnostics << compiled.verifyErrors;
        return 1;
    }
    const auto& input = *compiled.verified;
    const bool framesOk = checkFrames(input.design(), declarations);
    kirimasim::driver::NativeOptions options;
    options.cache = argv[1];
    options.compiler = argv[2];
    const bool vmOk = check(input, declarations.paths, options);
    options.tier = kirimasim::driver::Tier::Native;
    const bool nativeOk = check(input, declarations.paths, options);
    return framesOk && vmOk && nativeOk ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
