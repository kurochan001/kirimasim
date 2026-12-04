// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "native_model.h"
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

#include "process_environment.h"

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
struct Child {
    int error = 0;
    int status = 0;
    std::string output;
};
// Separate arguments reach the compiler even when the cache path contains spaces.
Child invoke(std::vector<std::string> args) {
    int fds[2];
    if (pipe(fds) != 0) return {errno, 0, {}};
    posix_spawn_file_actions_t actions;
    int err = posix_spawn_file_actions_init(&actions);
    const bool initialized = err == 0;
    if (!err) err = posix_spawn_file_actions_addclose(&actions, fds[0]);
    if (!err) err = posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
    if (!err) err = posix_spawn_file_actions_adddup2(&actions, fds[1], STDERR_FILENO);
    if (!err) err = posix_spawn_file_actions_addclose(&actions, fds[1]);
    pid_t pid{};
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& s : args)
        argv.push_back(s.data());
    argv.push_back(nullptr);
    if (!err) err = posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), childEnvironment());
    if (initialized) posix_spawn_file_actions_destroy(&actions);
    close(fds[1]);
    std::string log;
    char buffer[4096];
    while (!err) {
        const auto count = read(fds[0], buffer, sizeof(buffer));
        if (count == 0) break;
        if (count < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (log.size() < 65536)
            log.append(buffer, std::min<std::size_t>(count, 65536 - log.size()));
    }
    close(fds[0]);
    int status = 0;
    if (!err) {
        while (waitpid(pid, &status, 0) < 0) {
            if (errno != EINTR) {
                err = errno;
                break;
            }
        }
    }
    return {err, WIFEXITED(status) ? WEXITSTATUS(status) : 1, std::move(log)};
}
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
    kirima_model_identity identity{1, KIRIMA_MODEL_LAYOUT_64_V1, {}};
    std::ranges::copy(digest, identity.design_sha256);
    std::vector<kirima_model_layout> layouts;
    layouts.reserve(model.bodies.size());
    std::vector<std::vector<kirima_model_field>> fields(model.bodies.size());
    for (auto id : model.bodies) {
        const auto& frame = verified.design().process(id).frame;
        if (!std::ranges::all_of(frame, std::ranges::binary_search(model.waitingCallers, id)
                                            ? codegen::supportsWaitingField
                                            : codegen::supportsLoopField))
            return {{}, "unrecognized native frame layout"};
        auto& rows = fields[layouts.size()];
        const auto collect = [](void* raw, const sir::FrameVar&, const sir::FrameFieldLayout& f) {
            static_cast<std::vector<kirima_model_field>*>(raw)->push_back(
                {f.offset.value_or(UINT64_MAX), f.logicalOffset, f.size, f.elements, f.id.index(),
                 f.chunksPerElement});
        };
        const auto layout = sir::framePayloadLayout(frame, collect, &rows);
        if (!layout) return {{}, "unrecognized native frame layout"};
        layouts.push_back({KIRIMA_MODEL_PROCESS, id.index(),
                           static_cast<std::uint32_t>(rows.size()), sir::kFrameCellAlignment,
                           layout->bytes, layout->logicalBytes, rows.data()});
    }
    if (kirima_validate_module(api, descriptor, &identity, layouts.data(),
                               static_cast<std::uint32_t>(layouts.size())) != KIRIMA_MODULE_OK)
        return {{}, "native module identity or layout mismatch"};
    if (model.callsWaitingTasks &&
        (!descriptor->services ||
         std::none_of(descriptor->services, descriptor->services + descriptor->service_count,
                      [](const auto& r) {
                          return r.id == KIRIMA_SERVICE_WAITING_TASK &&
                                 r.version == KIRIMA_WAITING_TASK_VERSION;
                      })))
        return {{}, "waiting caller missing required service"};
    const kirima_fusion_body* fusion = nullptr;
    if (model.hasFusion && descriptor->table_bytes >= sizeof(kirima_fusion_module)) {
        const auto& extension = *reinterpret_cast<const kirima_fusion_module*>(descriptor);
        const auto& body = extension.fusion;
        const auto* capability = api->query_service
                                     ? static_cast<const kirima_fusion_api*>(api->query_service(
                                           KIRIMA_SERVICE_FUSION, KIRIMA_FUSION_VERSION))
                                     : nullptr;
        if (extension.service.id == KIRIMA_SERVICE_FUSION &&
            extension.service.version == KIRIMA_FUSION_VERSION && capability &&
            capability->table_bytes >= sizeof(kirima_fusion_api) && body.evaluate && body.slots &&
            body.members && body.slot_count && body.slot_count <= verified.design().slots.size() &&
            body.member_count >= 2 && body.member_count <= 64)
            fusion = &body;
    }
    const kirima_site_module_v1* sites = nullptr;
    if (!model.variableSites.empty() && descriptor->table_bytes >= sizeof(kirima_site_module_v1)) {
        const auto& prefix = *reinterpret_cast<const kirima_fusion_module*>(descriptor);
        const bool v1 = prefix.service.id == KIRIMA_SERVICE_FUSION &&
                        prefix.service.version == KIRIMA_FUSION_VERSION;
        const bool absent = !prefix.service.id && !prefix.service.version;
        const auto* capability =
            api->query_service ? static_cast<const kirima_site_api_v1*>(api->query_service(
                                     KIRIMA_SERVICE_VARIABLE_SITE, KIRIMA_VARIABLE_SITE_VERSION))
                               : nullptr;
        if ((v1 || absent) && capability && capability->table_bytes >= sizeof(*capability)) {
            const auto& ext = *reinterpret_cast<const kirima_site_module_v1*>(descriptor);
            if (ext.site_service.id == KIRIMA_SERVICE_VARIABLE_SITE &&
                ext.site_service.version == KIRIMA_VARIABLE_SITE_VERSION) {
                if (ext.site_count != model.variableSites.size() || !ext.sites || !ext.entries)
                    return {{}, "invalid native variable site table"};
                for (std::size_t i = 0; i < ext.site_count; ++i) {
                    const auto& site = ext.sites[i];
                    const auto& expected = model.variableSites[i];
                    if (std::tie(site.process_row, site.store_ordinal, site.sir_slot, site.element,
                                 site.lsb, site.width, site.element_width, site.domain) !=
                        std::tie(expected.process, expected.ordinal, expected.slot,
                                 expected.element, expected.lsb, expected.width,
                                 expected.elementWidth, expected.domain))
                        return {{}, "native variable site disagrees with verified store"};
                }
                sites = &ext;
            }
        }
    }
    return {NativeModule{std::move(library), descriptor, fusion, sites}, {}};
}
}  // namespace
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
    const auto& digest = analysis.design;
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
    const std::vector<std::string> flags{
        "-std=c++20",        "-O2",           "-fPIC", "-shared", "-fno-exceptions", "-fno-rtti",
        "-ffp-contract=off", "-fno-fast-math"};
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
    if (model.ownWaits) append("own-wait-emitter-v2");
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
std::string IslandModules::prepare(const sir::VerifiedDesign& design,
                                   const analysis::TableData& table, const NativeOptions& options,
                                   std::uint64_t maxSteps, bool bounds, bool vpi) {
    const auto* api = kirima_get_kernel_api();
    const auto* task = api->query_service
                           ? static_cast<const kirima_waiting_task_api_v1*>(api->query_service(
                                 KIRIMA_SERVICE_WAITING_TASK, KIRIMA_WAITING_TASK_VERSION))
                           : nullptr;
    generated_ = codegen::emitModel(
        design, table, maxSteps, bounds,
        {.includeOrdinary = !vpi && !design.design().foreignReflection,
         .allowWaitingTasks = task && task->table_bytes >= sizeof(*task) && task->call,
         .allowFrameLoops = !vpi,
         .allowScalarFunctions = !vpi,
         .approximateTwoState = options.approximateTwoState,
         .reportEmissions = options.reportEmissions,
         .checkFusion = options.check});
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
    if (vpi || options.approximateTwoState) return {};
    known_ = codegen::emitKnownModel(design, table, maxSteps, bounds, options.check);
    if (known_.model.bodies.empty()) return {};
    auto alternate = load(known_.model, "known-two");
    if (!alternate.module) return alternate.error;
    two_ = std::move(alternate.module);
    return {};
}
void IslandModules::bind(vm::RunOptions& run) const {
    if (!four_) return;
    run.variableModule = four_->sites;
    run.combFusion = four_->fusion;
    if (two_) run.knownCombFusion = two_->fusion;
    if (two_) {
        run.knownIslands.reserve(known_.guards.size());
        for (const auto& guard : known_.guards)
            run.knownIslands.push_back({guard.island, guard.inputs});
    }
    std::size_t regular = 0, alternate = 0;
    for (auto& member : run.islands) {
        if (regular < generated_.bodies.size() && generated_.bodies[regular] == member.process)
            member.native = four_->descriptor->bodies[regular++].resume;
        if (two_ && alternate < known_.model.bodies.size() &&
            known_.model.bodies[alternate] == member.process)
            member.nativeKnown = two_->descriptor->bodies[alternate++].resume;
    }
    // Ordinary processes follow the island members in the generated descriptor.
    // Their own VM frames retain the original wait and notification order.
    if (run.tierCheck) run.checkpointBodies = generated_.checkpointBodies;
    for (const auto& [process, slot] : generated_.countedLoopSlots) {
        if (run.countedLoopSlots.size() <= process.index())
            run.countedLoopSlots.resize(std::size_t{process.index()} + 1, sir::kNone);
        run.countedLoopSlots[process.index()] = slot;
    }
    // A body that enters its own waits runs its other entries on the VM.
    for (const auto& [process, tokens] : generated_.waitEntries) {
        if (run.generatedEntries.size() <= process.index())
            run.generatedEntries.resize(std::size_t{process.index()} + 1);
        run.generatedEntries[process.index()] = tokens;
    }
    for (; regular < generated_.bodies.size(); ++regular) {
        const auto process = generated_.bodies[regular].index();
        const auto& body = four_->descriptor->bodies[regular];
        if (std::ranges::binary_search(generated_.waitingCallers, generated_.bodies[regular])) {
            if (run.waitingCallers.size() <= process)
                run.waitingCallers.resize(std::size_t{process} + 1);
            run.waitingCallers[process] = &body;
        } else {
            if (run.combinationalBodies.size() <= process)
                run.combinationalBodies.resize(std::size_t{process} + 1);
            run.combinationalBodies[process] = body.resume;
        }
    }
}
}  // namespace kirimasim::driver
