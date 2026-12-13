// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "lib_create.h"

#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <vector>

#include "child_process.h"
#include "kirimasim/analysis/islands.h"
#include "kirimasim/embed/binding.h"
#include "kirimasim/embed/check.h"
#include "kirimasim/embed/generate.h"
#include "kirimasim/sir/text_v1.h"
#include "lib_toolchain.h"
#include "native_headers.h"
#include "native_model.h"

// `kirimasim lib-create` (CLI.md 1): the checks of LIB_EXPORT_SPEC.md 2 are
// embed's, and the entries are embed's generator's. What a direct run gives
// its VM beside the design (the binding) is the driver's, as in a direct
// run, and with --tier=native so are the generated modules. This file runs
// the compilers: the generated entries and modules are compiled, and linked
// with kirimasim's own archives into a shared library whose only visible
// symbols are the entries, and into a static library of one relocatable
// object with only the entries global (embedding M1 proposal 3).

namespace kirimasim::driver {
namespace {

namespace fs = std::filesystem;
namespace tools = lib_toolchain;

constexpr int kExitOk = 0;
constexpr int kExitInputError = 2;
constexpr int kExitInternalError = 3;

#ifdef __APPLE__
constexpr std::string_view kSharedSuffix = ".dylib";
#else
constexpr std::string_view kSharedSuffix = ".so";
#endif

/// A directory for the intermediate files inside the output directory, so
/// that the products move into place by renaming; removed with its files.
class WorkDirectory {
public:
    explicit WorkDirectory(const fs::path& parent) {
        std::string name = (parent / ".lib-create-XXXXXX").string();
        if (mkdtemp(name.data())) path = name;
    }
    ~WorkDirectory() {
        if (!path.empty()) {
            std::error_code error;
            fs::remove_all(path, error);
        }
    }
    WorkDirectory(const WorkDirectory&) = delete;
    WorkDirectory& operator=(const WorkDirectory&) = delete;
    fs::path path;
};

embed::PortDirection direction(front::TopPort::Direction d) {
    switch (d) {
        case front::TopPort::Direction::In: return embed::PortDirection::In;
        case front::TopPort::Direction::Out: return embed::PortDirection::Out;
        case front::TopPort::Direction::InOut: return embed::PortDirection::InOut;
        case front::TopPort::Direction::Ref: return embed::PortDirection::Ref;
        case front::TopPort::Direction::None: return embed::PortDirection::None;
    }
    return embed::PortDirection::None;
}

std::vector<embed::PortFacts> facts(std::span<const front::TopPort> ports) {
    std::vector<embed::PortFacts> out;
    out.reserve(ports.size());
    for (const auto& p : ports)
        out.push_back({p.name, p.loc, direction(p.direction), p.integral, p.width, p.fourState,
                       p.scalar, p.slot, p.spelling, p.isSigned});
    return out;
}

/// What the wrapper repeats of the top's definition, from the front's facts.
embed::WrapperShape wrapperShape(const front::TopModule& top, int precision) {
    embed::WrapperShape w{top.spelling, top.timeUnit, precision, {}, top.undeclared};
    for (const auto& p : top.parameters) {
        embed::ParameterShape::Kind kind = embed::ParameterShape::Kind::Integral;
        switch (p.kind) {
            case front::TopParameter::Kind::Integral: break;
            case front::TopParameter::Kind::Real: kind = embed::ParameterShape::Kind::Real; break;
            case front::TopParameter::Kind::ShortReal:
                kind = embed::ParameterShape::Kind::ShortReal;
                break;
            case front::TopParameter::Kind::String:
                kind = embed::ParameterShape::Kind::String;
                break;
        }
        w.parameters.push_back({p.name, p.spelling, kind,
                                p.typeFrom == front::TopParameter::TypeFrom::Value, p.signing,
                                p.width, p.isSigned, p.fourState, p.value, p.realBits});
    }
    return w;
}

void error(const std::string& message) {
    std::fprintf(stderr, "kirimasim: error: %s\n", message.c_str());
}

/// A refusal in the form of the frontend's diagnostics, at its position.
void printRefusal(const sir::Design& design, const embed::Refusal& r) {
    if (r.loc.line != 0 && r.loc.file < design.sources.size())
        std::fprintf(stderr, "%s:%u:%u: error: %s\n", design.sources[r.loc.file].c_str(),
                     r.loc.line, r.loc.column, r.message.c_str());
    else
        error(r.message);
}

bool writeText(const fs::path& path, std::string_view text) {
    std::ofstream out(path, std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    return static_cast<bool>(out);
}

/// Runs one step of the build. False, with the message written, when the
/// step fails.
bool run(std::vector<std::string> args, std::string_view what) {
    const std::string program = args.front();
    const auto child = invoke(std::move(args));
    if (child.error == 0 && child.status == 0) return true;
    error("cannot " + std::string(what) + " with " + program + ": " +
          (child.error != 0 ? std::string(std::strerror(child.error)) : child.output));
    return false;
}

std::vector<std::string> list(const char* const* items) {
    std::vector<std::string> out;
    for (; *items != nullptr; ++items)
        out.emplace_back(*items);
    return out;
}

void append(std::vector<std::string>& to, const std::vector<std::string>& items) {
    to.insert(to.end(), items.begin(), items.end());
}

/// The archives in link order; on Linux, as one group.
std::vector<std::string> archives() {
    std::vector<std::string> out;
#ifndef __APPLE__
    out.emplace_back("-Wl,--start-group");
#endif
    append(out, list(tools::kArchives));
#ifndef __APPLE__
    out.emplace_back("-Wl,--end-group");
#endif
    return out;
}

/// The names of the entries (LIB_EXPORT_SPEC.md 5).
std::vector<std::string> entryNames(std::string_view name) {
    std::vector<std::string> out;
    for (const char* suffix : {"_abi", "_create", "_eval", "_finish", "_destroy"})
        out.push_back("km_" + std::string(name) + suffix);
    return out;
}

/// The generated modules (tier 2) of a library, by the names of their
/// queries; their sources are <query>.cpp in the work directory.
std::vector<std::string> moduleQueries(embed::LinkedModules linked) {
    std::vector<std::string> out;
    if (linked.regular) out.emplace_back("kirima_embed_regular_table");
    if (linked.known) out.emplace_back("kirima_embed_known_table");
    return out;
}

/// Builds the libraries in `dir` from the generated entries and modules.
bool build(const fs::path& dir, const std::string& name, embed::LinkedModules linked) {
    const auto entries = entryNames(name);
    const std::string shared = "lib" + name + std::string(kSharedSuffix);
    const std::string object = (dir / (name + "_entries.o")).string();
    if (!run({tools::kCc, "-std=c11", "-O2", "-fPIC", "-ffp-contract=off", "-I" + dir.string(),
              "-c", (dir / (name + "_entries.c")).string(), "-o", object},
             "compile the entries"))
        return false;
    // A generated module is compiled as a direct run compiles it, with the
    // query of its table renamed: the library may hold two.
    std::vector<std::string> objects{object};
    for (const auto& query : moduleQueries(linked)) {
        objects.push_back((dir / (query + ".o")).string());
        std::vector<std::string> compile{tools::kCxx};
        append(compile, list(tools::kFlags));
        append(compile, nativeFlags(true));
        append(compile, {"-I", (dir / "include").string(), "-Dkirima_get_module_table=" + query,
                         (dir / (query + ".cpp")).string(), "-o", objects.back()});
        if (!run(std::move(compile), "compile the generated module")) return false;
    }

    // The shared library: only the entries are visible (RUNTIME_ABI.md 7).
    std::string exports;
#ifdef __APPLE__
    for (const auto& e : entries)
        exports += "_" + e + "\n";
#else
    exports = "{\n  global:\n";
    for (const auto& e : entries)
        exports += "    " + e + ";\n";
    exports += "  local: *;\n};\n";
#endif
    const auto exportFile = dir / "exports.txt";
    if (!writeText(exportFile, exports)) {
        error("cannot write " + exportFile.string());
        return false;
    }
    std::vector<std::string> link{tools::kCxx};
    append(link, list(tools::kFlags));
    append(link, {"-shared", "-fPIC", "-o", (dir / shared).string()});
    append(link, objects);
    append(link, archives());
    append(link, list(tools::kSystem));
#ifdef __APPLE__
    append(link, {"-Wl,-exported_symbols_list," + exportFile.string(),
                  "-Wl,-install_name,@rpath/" + shared});
#else
    append(link, {"-Wl,--version-script=" + exportFile.string(), "-Wl,-soname," + shared});
#endif
    if (!run(std::move(link), "link " + shared)) return false;

    // The static library: one relocatable object with only the entries
    // global. On macOS the linker keeps the export list in a relocatable
    // link; elsewhere objcopy makes the other symbols local.
    const std::string whole = (dir / (name + ".o")).string();
    std::vector<std::string> relocate{tools::kCxx, "-r", "-nostdlib", "-o", whole};
    append(relocate, objects);
    append(relocate, archives());
#ifdef __APPLE__
    relocate.push_back("-Wl,-exported_symbols_list," + exportFile.string());
#endif
    if (!run(std::move(relocate), "make the object of lib" + name + ".a")) return false;
#ifndef __APPLE__
    if (tools::kObjcopy.empty()) {
        error("cannot make lib" + name + ".a: no objcopy was found when kirimasim was built");
        return false;
    }
    std::string keep;
    for (const auto& e : entries)
        keep += e + "\n";
    const auto keepFile = dir / "keep.txt";
    if (!writeText(keepFile, keep)) {
        error("cannot write " + keepFile.string());
        return false;
    }
    if (!run({std::string(tools::kObjcopy), "--keep-global-symbols=" + keepFile.string(), whole},
             "keep only the entries global in lib" + name + ".a"))
        return false;
#endif
    return run({tools::kAr, "rcs", (dir / ("lib" + name + ".a")).string(), whole},
               "make lib" + name + ".a");
}

}  // namespace

int libCreate(const front::CompileResult& compiled, const LibCreateOptions& options) {
    if (!compiled.verified) return kExitInputError;
    const auto& design = compiled.verified->design();
    if (compiled.tops.size() != 1 || compiled.topModules.size() != 1) {
        error("lib-create needs exactly one top module, and the design has " +
              std::to_string(compiled.tops.size()) + " (name one with --top)");
        return kExitInputError;
    }
    const std::string name = options.libName.empty() ? compiled.tops.front() : options.libName;
    if (!embed::validLibraryName(name)) {
        error(options.libName.empty()
                  ? "the top's name '" + name + "' is not a C identifier; give --lib-name"
                  : "--lib-name needs a C identifier, not '" + name + "'");
        return kExitInputError;
    }

    // LIB_EXPORT_SPEC.md 2, every refusal at its position.
    auto refusals = embed::designRefusals(design);
    const auto ports = facts(compiled.topPorts);
    const auto shapes = embed::portShapes(design, ports, options.twoState, refusals);
    std::ranges::stable_sort(refusals, {}, [](const embed::Refusal& r) {
        return std::tuple(r.loc.file, r.loc.line, r.loc.column);
    });
    for (const auto& r : refusals)
        printRefusal(design, r);
    if (!refusals.empty()) return kExitInputError;

    const auto sir = sir::print1(*compiled.verified);
    if (!sir) {
        error("the design cannot be saved in SIR format 1, which a library holds");
        return kExitInputError;
    }
    // The library runs the design it holds, so what a direct run gives its
    // VM is computed on that design, read back from its text, as a direct
    // run computes it (LIB_EXPORT_SPEC.md 1).
    const auto saved = sir::parse1(*sir);
    if (!saved.verified) {
        error("internal error: the saved design does not verify");
        return kExitInternalError;
    }
    std::vector<analysis::IterationRow> iterations;
    // The library's tables carry the design digest, computed once (CODEGEN_SPEC, P7 W3).
    const auto digest = analysis::designDigest(*saved.verified);
    std::optional<analysis::TableData> table;
    if (digest) table = analysis::analyzeIslands(*saved.verified, &iterations, digest);
    embed::Binding binding;
    binding.limits = options.limits;
    binding.version = options.version;
    binding.waveFile = options.waveFile;
    binding.waveScopes = options.waveScopes;
    binding.waveGlitches = options.waveGlitches;
    IslandModules modules;
    if (table && digest) {
        binding.islands = islandMembers(saved.verified->design(), *table, iterations);
        if (options.native) {
            modules.emit(*saved.verified, *table, *digest,
                         {.tier = Tier::Native, .approximateTwoState = options.twoState},
                         options.limits.maxSteps, false, false, iterations);
            if (!modules.regular().bodies.empty()) {
                binding.native = true;
                binding.digest = *digest;
                binding.regular = nativeFacts(modules.regular());
            }
            if (binding.native && !modules.known().bodies.empty()) {
                binding.hasKnown = true;
                binding.known = nativeFacts(modules.known());
                binding.guards = modules.knownGuards();
            }
        }
    }
    const embed::LinkedModules linked{binding.native, binding.hasKnown};

    const fs::path out = options.outDir;
    std::error_code ec;
    fs::create_directories(out, ec);
    if (ec) {
        error("cannot create the directory " + out.string() + ": " + ec.message());
        return kExitInputError;
    }
    const WorkDirectory work(out);
    if (work.path.empty()) {
        error("cannot create a directory in " + out.string());
        return kExitInputError;
    }
    const auto& dir = work.path;
    const std::string header = name + ".h";
    const std::string wrapper = name + ".sv";
    bool written =
        writeText(dir / "svdpi.h", tools::kSvdpi) &&
        writeText(dir / (name + "_entries.c"),
                  embed::entrySource(name, shapes, *sir, options.seed, options.twoState,
                                     embed::bindingText(binding), linked)) &&
        writeText(dir / header, embed::entryHeader(name, shapes)) &&
        writeText(
            dir / wrapper,
            embed::wrapperSource(
                name, wrapperShape(compiled.topModules.front(), design.timePrecision), shapes));
    if (linked.regular) {
        const auto headers = dir / "include/kirimasim/kernel";
        fs::create_directories(headers, ec);
        written = written && !ec;
        for (const auto& h : kNativeHeaders)
            written = written && writeText(headers / h.name, h.text);
        const auto queries = moduleQueries(linked);
        written = written && writeText(dir / (queries[0] + ".cpp"), modules.regular().source);
        if (linked.known)
            written = written && writeText(dir / (queries[1] + ".cpp"), modules.known().source);
    }
    if (!written) {
        error("cannot write in " + dir.string());
        return kExitInputError;
    }
    if (!build(dir, name, linked)) return kExitInputError;
    for (const auto& file :
         {"lib" + name + std::string(kSharedSuffix), "lib" + name + ".a", header, wrapper}) {
        fs::rename(dir / file, out / file, ec);
        if (ec) {
            error("cannot write " + (out / file).string() + ": " + ec.message());
            return kExitInputError;
        }
    }
    return kExitOk;
}

}  // namespace kirimasim::driver
