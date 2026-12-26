// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "native_model.h"
#include "kirimasim/kernel/code_coverage_abi.h"
#include "kirimasim/kernel/violation_abi.h"
#include "kirimasim/kernel/waiting_task_abi.h"
#include "kirimasim/sir/frame_layout.h"
#include "native_headers.h"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <fstream>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#include "child_process.h"

namespace kirimasim::driver {
namespace fs = std::filesystem;
namespace {
class TemporaryDirectory {
public:
    explicit TemporaryDirectory(const fs::path& parent) {
        std::string name = (parent / ".build-XXXXXX").string();
        if (mkdtemp(name.data())) path = name;
    }
    ~TemporaryDirectory() {
        if (!path.empty()) {
            std::error_code error;
            fs::remove_all(path, error);
        }
    }
    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;
    fs::path path;
};
bool writeFile(const fs::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    return static_cast<bool>(out);
}
std::string hex(const analysis::Digest& bytes) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string s;
    for (auto byte : bytes) {
        s += digits[byte >> 4];
        s += digits[byte & 15];
    }
    return s;
}
bool privateDirectory(const fs::path& path) {
    struct stat st{};
    return lstat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == geteuid() &&
           (st.st_mode & (S_IWGRP | S_IWOTH)) == 0;
}
// The cache root and its generated-code subdirectory must satisfy the same
// ownership and mode checks on the first run as on a cache hit. Request
// owner-only access when creating them, independently of the caller's umask.
bool ensurePrivateDirectory(const fs::path& path) {
    if (mkdir(path.c_str(), S_IRWXU) == 0) return true;
    if (errno == EEXIST) return privateDirectory(path);
    if (errno != ENOENT) return false;
    // Create missing ancestors without changing shared or existing directories.
    const fs::path parent =
        path.has_filename() ? path.parent_path() : path.parent_path().parent_path();
    if (parent.empty() || parent == path) return false;
    std::error_code ec;
    fs::create_directories(parent, ec);
    if (ec) return false;
    return mkdir(path.c_str(), S_IRWXU) == 0 || (errno == EEXIST && privateDirectory(path));
}

// The compiler creates the file in our private temporary directory. Publish
// it with group and other write access removed, regardless of its default mode.
bool protectCompiledModule(const fs::path& path) {
    const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return false;
    struct stat st{};
    const bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
                    ((st.st_mode & (S_IWGRP | S_IWOTH)) == 0 ||
                     fchmod(fd, st.st_mode & ~(S_IWGRP | S_IWOTH)) == 0);
    close(fd);
    return ok;
}
NativeBuild openModel(const fs::path& file, const sir::VerifiedDesign& verified,
                      const codegen::Model& model, const analysis::Digest& digest) {
    struct stat st{};
    if (lstat(file.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_mode & (S_IWGRP | S_IWOTH)) != 0)
        return {{}, "cannot open cached native module as an owned regular file"};
    int flags = RTLD_NOW | RTLD_LOCAL;
#ifdef __APPLE__
    // A compiler runtime can register thread-exit callbacks when dyld loads
    // it. The CLI's simulation thread exits after the module handle closes.
    flags |= RTLD_NODELETE;
#endif
    NativeModule::Library library(dlopen(file.c_str(), flags), dlclose);
    if (!library) return {{}, dlerror()};
    auto query =
        reinterpret_cast<kirima_module_query_fn>(dlsym(library.get(), "kirima_get_module_table"));
    if (!query) return {{}, "native module has no model query"};
    const auto* api = kirima_get_kernel_api();
    const auto* descriptor = query(api->abi_major, api->abi_minor);
    for (auto id : model.bodies) {
        const auto& frame = verified.design().process(id).frame;
        if (!std::ranges::all_of(frame, codegen::supportsScalarField))
            return {{}, "unrecognized native frame layout"};
    }
    vm::AttachedModule attached;
    if (auto error = vm::attachModule(verified, nativeFacts(model), descriptor, digest, attached);
        !error.empty())
        return {{}, std::move(error)};
    return {NativeModule{std::move(library), attached}, {}};
}
}  // namespace
vm::NativeFacts nativeFacts(const codegen::Model& model) {
    vm::NativeFacts facts;
    facts.bodies = model.bodies;
    facts.waitingCallers = model.waitingCallers;
    facts.callsWaitingTasks = model.callsWaitingTasks;
    facts.hasFusion = model.hasFusion;
    facts.codeCoverage = model.codeCoverage;
    facts.expressionCoverage = model.expressionCoverage;
    facts.variableSites.reserve(model.variableSites.size());
    for (const auto& s : model.variableSites)
        facts.variableSites.push_back(
            {s.process, s.ordinal, s.slot, s.element, s.lsb, s.width, s.elementWidth, s.domain});
    facts.waitEntries.reserve(model.waitEntries.size());
    for (const auto& w : model.waitEntries)
        facts.waitEntries.emplace_back(w.process, w.generated);
    facts.countedLoopSlots.reserve(model.countedLoopSlots.size());
    for (const auto& c : model.countedLoopSlots)
        facts.countedLoopSlots.emplace_back(c.process, c.slot);
    facts.checkpointBodies = model.checkpointBodies;
    return facts;
}
std::vector<vm::IslandMember> islandMembers(const sir::Design& design,
                                            const analysis::TableData& table,
                                            std::span<const analysis::IterationRow> iterations) {
    std::vector<vm::IslandMember> members;
    members.reserve(table.members.size());
    for (const auto& member : table.members) {
        members.push_back({member.process, member.island, member.level,
                           analysis::islandSensitivity(design, design.process(member.process))});
        if (!iterations.empty())
            members.back().component = iterations[member.process.index()].component;
    }
    return members;
}
std::vector<std::string> nativeFlags(bool library) {
    // A direct run's module keeps the order of its flags, which name its
    // cache entry.
    return {"-std=c++20",
            "-O2",
            "-fPIC",
            library ? "-c" : "-shared",
            "-fno-exceptions",
            "-fno-rtti",
            "-ffp-contract=off",
            "-fno-fast-math"};
}
fs::path defaultNativeCache() {
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg)
        return fs::path(xdg) / "kirimasim";
    if (const char* home = std::getenv("HOME"); home && *home)
        return fs::path(home) / ".cache/kirimasim";
    return {};
}
std::string compileDpiAdapter(std::string_view source, const NativeOptions& options,
                              void*& library) {
    if (options.cache.empty() || !ensurePrivateDirectory(options.cache))
        return "cannot use DPI export adapter directory";
    TemporaryDirectory work(options.cache);
    if (work.path.empty()) return "cannot create DPI export adapter directory";
    const auto input = work.path / "exports.cpp", file = work.path / "exports.so";
    if (!writeFile(input, source)) return "cannot write DPI export adapter";
    std::vector<std::string> args{options.compiler,      "-std=c++20", "-shared",      "-fPIC",
                                  "-fvisibility=hidden", "-O2",        input.string(), "-o",
                                  file.string()};
    const auto compiled = invoke(std::move(args));
    if (compiled.error || compiled.status)
        return "cannot compile DPI export adapter with " + options.compiler + ": " +
               (compiled.error ? std::string(strerror(compiled.error)) : compiled.output);
    library = dlopen(file.c_str(), RTLD_NOW | RTLD_GLOBAL);
    return library ? std::string{} : std::string(dlerror());
}

static NativeBuild loadNativeModel(const sir::VerifiedDesign& verified, const codegen::Model& model,
                                   const analysis::TableKey& analysis, const NativeOptions& options,
                                   std::string_view stateMode, std::uint64_t maxSteps, bool bounds,
                                   bool vpi) {
    // A generated model exists only for a table that matched the run's digest.
    if (!analysis.design) return {{}, "internal error: native model without design digest"};
    const auto& digest = *analysis.design;
    const auto& cxx = options.compiler;
    const auto& cache = options.cache;
    const auto version = invoke({cxx, "--version"});
    if (version.error || version.status)
        return {{}, "cannot query C++ compiler " + cxx, version.error == ENOENT};
    if (cache.empty()) return {{}, "no native cache directory"};
    std::error_code ec;
    if (!ensurePrivateDirectory(cache)) return {{}, "cannot use native cache " + cache.string()};
    // Versioned root avoids collision with other kirimasim cache users.
    const auto root = cache / "native-v1";
    if (!ensurePrivateDirectory(root)) return {{}, "cannot use native module directory"};
    struct utsname host{};
    if (uname(&host) < 0) return {{}, "cannot determine native build target"};
    const auto flags = nativeFlags(false);
    std::string identity;
    const auto append = [&](std::string_view s) {
        identity += std::to_string(s.size()) + "#";
        identity += s;
    };
    for (const auto& flag : flags)
        append(flag);
    append(cxx);
    append(version.output);
    append(host.sysname);
    append(host.machine);
    append(std::to_string(KIRIMA_ABI_MAJOR));
    append(std::to_string(KIRIMA_ABI_MINOR));
    append(kPublicHeadersDigest);
    if (!model.variableSites.empty()) {
        append("variable-site-emitter-v1");
        append(std::to_string(KIRIMA_SERVICE_VARIABLE_SITE));
        append(std::to_string(KIRIMA_VARIABLE_SITE_VERSION));
    }
    if (model.callsWaitingTasks) {
        append("waiting-task-emitter-v1");
        append(std::to_string(KIRIMA_SERVICE_WAITING_TASK));
        append(std::to_string(KIRIMA_WAITING_TASK_VERSION));
    }
    if (model.reportsViolations) {
        append(std::to_string(KIRIMA_SERVICE_VIOLATION));
        append(std::to_string(KIRIMA_VIOLATION_VERSION));
    }
    if (model.codeCoverage) {
        append(std::to_string(KIRIMA_SERVICE_CODE_COVERAGE));
        append(std::to_string(model.expressionCoverage ? KIRIMA_CODE_COVERAGE_EXPR_VERSION
                                                       : KIRIMA_CODE_COVERAGE_VERSION));
        append(hex(digest));
        append(options.check ? "check" : "execute");
    }
    if (model.ownWaits) append("own-wait-emitter-v2");
    if (model.hasLevels) {
        append("level-emitter-v1");
        append(std::to_string(KIRIMA_SERVICE_LEVEL));
        append(std::to_string(KIRIMA_LEVEL_VERSION));
    }
    if (model.hasFusion || !model.variableSites.empty() || !model.waitingCallers.empty()) {
        append("fusion-emitter-v1");
        append(hex(digest));
        append(hex(analysis.options));
        append(analysis.producer);
        append(analysis.layout);
        append(std::to_string(analysis.sirVersion));
        append(std::to_string(analysis.schemaVersion));
        append(std::to_string(KIRIMA_MODEL_LAYOUT_64_V1));
        append(std::to_string(KIRIMA_SERVICE_FUSION));
        append(std::to_string(KIRIMA_FUSION_VERSION));
        if (model.hasClock) append(std::to_string(KIRIMA_CLOCK_VERSION));
        append(stateMode);
        append(options.check ? "check" : "execute");
        append(std::to_string(maxSteps));
        append(bounds ? "bounds" : "no-bounds");
        append(vpi ? "vpi" : "no-vpi");
    }
    append(model.source);
    const auto key = hex(analysis::contentDigest(identity));
    const auto final = root / key;
    if (fs::exists(final / "model.so", ec))
        return openModel(final / "model.so", verified, model, digest);
    TemporaryDirectory work(root);
    if (work.path.empty()) return {{}, "cannot create native build directory"};
    const auto headers = work.path / "include/kirimasim/kernel";
    fs::create_directories(headers, ec);
    if (ec) return {{}, ec.message()};
    for (const auto& h : kNativeHeaders)
        if (!writeFile(headers / h.name, h.text)) return {{}, "cannot write native kernel headers"};
    if (!writeFile(work.path / "model.cpp", model.source))
        return {{}, "cannot write generated C++"};
    std::vector<std::string> args{cxx};
    args.insert(args.end(), flags.begin(), flags.end());
    args.insert(args.end(),
                {"-I", (work.path / "include").string(), (work.path / "model.cpp").string(), "-o",
                 (work.path / "model.so").string()});
    const auto compiled = invoke(std::move(args));
    if (compiled.error || compiled.status)
        return {{}, "native compiler failed: " + compiled.output};
    // Validate the completed temporary file before making this key visible.
    const auto modulePath = work.path / "model.so";
    if (!protectCompiledModule(modulePath)) return {{}, "cannot protect compiled native module"};
    auto opened = openModel(modulePath, verified, model, digest);
    if (!opened.module) return opened;
    fs::remove_all(work.path / "include", ec);
    fs::rename(work.path, final, ec);
    if (ec) {
        if (fs::exists(final / "model.so"))
            return openModel(final / "model.so", verified, model, digest);
        return {{}, ec.message()};
    }
    work.path.clear();
    return opened;
}
void IslandModules::emit(const sir::VerifiedDesign& design, const analysis::TableData& table,
                         const analysis::Digest& digest, const NativeOptions& options,
                         std::uint64_t maxSteps, bool bounds, bool vpi,
                         std::span<const analysis::IterationRow> iterations) {
    const auto* api = kirima_get_kernel_api();
    if (!design.design().codeKinds.empty()) {
        const auto* service =
            api->query_service ? static_cast<const kirima_code_coverage_api_v1*>(api->query_service(
                                     KIRIMA_SERVICE_CODE_COVERAGE, KIRIMA_CODE_COVERAGE_VERSION))
                               : nullptr;
        if (!service || service->table_bytes < sizeof(*service) || !service->hit) {
            generated_ = {};
            known_ = {};
            return;
        }
    }
    const auto* task = api->query_service
                           ? static_cast<const kirima_waiting_task_api_v1*>(api->query_service(
                                 KIRIMA_SERVICE_WAITING_TASK, KIRIMA_WAITING_TASK_VERSION))
                           : nullptr;
    // With a custom finite instruction budget, preserve whole-island
    // fallback, including the VM's exact prefix on a mid-member stop.
    if (maxSteps && maxSteps != kDefaultMaxSteps) iterations = {};
    generated_ = codegen::emitModel(
        design, table, maxSteps, bounds,
        {.includeOrdinary = !vpi && !design.design().foreignReflection,
         .allowWaitingTasks = task && task->table_bytes >= sizeof(*task) && task->call,
         .allowFrameLoops = !vpi,
         .allowScalarFunctions = !vpi,
         .approximateTwoState = options.approximateTwoState,
         .reportEmissions = options.reportEmissions,
         .checkFusion = options.check,
         .iterations = iterations,
         .design = &digest});
    known_ = {};
    if (generated_.bodies.empty() || vpi || options.approximateTwoState) return;
    known_ = codegen::emitKnownModel(design, table, maxSteps, bounds, options.check, &digest);
}
std::string IslandModules::prepare(const sir::VerifiedDesign& design,
                                   const analysis::TableData& table, const analysis::Digest& digest,
                                   const NativeOptions& options, std::uint64_t maxSteps,
                                   bool bounds, bool vpi,
                                   std::span<const analysis::IterationRow> iterations) {
    emit(design, table, digest, options, maxSteps, bounds, vpi, iterations);
    if (generated_.bodies.empty()) return {};
    const auto load = [&](const auto& model, std::string_view mode) {
        return loadNativeModel(design, model, table.key, options, mode, maxSteps, bounds, vpi);
    };
    auto regular = load(generated_, options.approximateTwoState ? "approximate-two" : "four");
    if (!regular.module) {
        if (options.tier == Tier::Auto && !options.check && regular.compilerMissing) return {};
        return regular.error;
    }
    four_ = std::move(regular.module);
    if (known_.model.bodies.empty()) return {};
    auto alternate = load(known_.model, "known-two");
    if (!alternate.module) return alternate.error;
    two_ = std::move(alternate.module);
    return {};
}
std::vector<vm::KnownIsland> IslandModules::knownGuards() const {
    std::vector<vm::KnownIsland> guards;
    guards.reserve(known_.guards.size());
    for (const auto& guard : known_.guards)
        guards.push_back({guard.island, guard.inputs});
    return guards;
}
void IslandModules::bind(vm::RunOptions& run) const {
    if (!four_) return;
    const auto regular = nativeFacts(generated_);
    const auto known = nativeFacts(known_.model);
    vm::bindModules(run, regular, four_->attached, two_ ? &known : nullptr,
                    two_ ? &two_->attached : nullptr, knownGuards());
}
}  // namespace kirimasim::driver
