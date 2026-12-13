// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "kirimasim/analysis/islands.h"
#include "kirimasim/codegen/model.h"
#include "kirimasim/kernel/model_abi.h"
#include "kirimasim/vm/native_module.h"
#include "kirimasim/vm/vm.h"
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace kirimasim::driver {
struct NativeModule {
    using Library = std::unique_ptr<void, int (*)(void*)>;
    Library library;
    vm::AttachedModule attached;
};
struct NativeBuild {
    std::optional<NativeModule> module;
    std::string error;
    bool compilerMissing = false;
};
std::filesystem::path defaultNativeCache();
enum class Tier { Vm, Auto, Native };
inline constexpr std::uint64_t kDefaultMaxSteps = 1000000000;
struct NativeOptions {
    Tier tier = Tier::Vm;
    bool check = false;
    bool approximateTwoState = false;
    bool reportEmissions = false;
    std::string compiler = "c++";
    std::filesystem::path cache = defaultNativeCache();
};

/// The facts of a generated model that attaching and binding it need.
vm::NativeFacts nativeFacts(const codegen::Model& model);

/// The island members of a run as the analysis lists them, with their
/// sensitivities: what a direct run and a library give the VM.
std::vector<vm::IslandMember> islandMembers(const sir::Design& design,
                                            const analysis::TableData& table,
                                            std::span<const analysis::IterationRow> iterations);

/// The flags of the compiler for generated code (CODEGEN_SPEC.md, "Floating
/// point"): a shared module that a direct run loads, or an object that a
/// library links (`library`).
std::vector<std::string> nativeFlags(bool library);

std::string compileDpiAdapter(std::string_view source, const NativeOptions&, void*& library);

/// Own the loaded libraries until every registered process has finished.
class IslandModules {
public:
    /// Generates the modules without building them: the module of the
    /// eligible bodies, and the module of known two-state values beside it
    /// when the run can use one.
    /// design is the digest the run computed once for the design
    /// (CODEGEN_SPEC, P7 W3), which the table is checked against.
    void emit(const sir::VerifiedDesign&, const analysis::TableData&,
              const analysis::Digest& design, const NativeOptions&, std::uint64_t maxSteps,
              bool bounds, bool vpi, std::span<const analysis::IterationRow> iterations);
    /// Generates the modules, then builds and loads them.
    std::string prepare(const sir::VerifiedDesign&, const analysis::TableData&,
                        const analysis::Digest& design, const NativeOptions&,
                        std::uint64_t maxSteps, bool bounds, bool vpi,
                        std::span<const analysis::IterationRow> iterations);
    void bind(vm::RunOptions&) const;
    const codegen::Model& regular() const { return generated_; }
    const codegen::Model& known() const { return known_.model; }
    /// The guards of the islands of the module of known two-state values.
    std::vector<vm::KnownIsland> knownGuards() const;
    const auto& fallbackMembers() const { return generated_.fallbackMembers; }
    const auto& emissions() const { return generated_.emissions; }
    bool loaded() const { return four_.has_value(); }

private:
    codegen::Model generated_;
    codegen::KnownModel known_;
    std::optional<NativeModule> four_, two_;
};
}  // namespace kirimasim::driver
