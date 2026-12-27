// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "dpi_loader.h"

#include "kirimasim/kernel/dpi_scopes.h"
#include "kirimasim/sir/dpi.h"
#include "native_model.h"
#include <map>

namespace kirimasim::driver {
namespace {
std::string_view scalarType(char code) {
    switch (code) {
        case 'v': return "void";
        case 'b':
        case 'l':
        case 'C': return "unsigned char";
        case 'c': return "char";
        case 'h': return "short";
        case 'H': return "unsigned short";
        case 'T':
        case 'i': return "int";
        case 'I': return "unsigned int";
        case 'j': return "long long";
        case 'J': return "unsigned long long";
        case 'f': return "float";
        case 'd': return "double";
        case 'B': return "std::uint32_t";
        case 'L': return "t_vpi_vecval";
        case 's': return "const char*";
        case 'p': return "void*";
        default: return {};
    }
}
}  // namespace

std::string DpiLibraries::prepareExports(const sir::VerifiedDesign& design,
                                         const NativeOptions& options) {
    Exports entries;
    for (const auto& sub : design.design().subroutines)
        if (!sub.dpiExport.empty()) entries.emplace(sub.dpiExport, sub.dpiSignature);
    return prepareExports(entries, options);
}

std::string DpiLibraries::prepareExports(const Exports& entries, const NativeOptions& options) {
    // A combined VPI/DPI library may already hold addresses from the
    // first load. Never unload or replace that adapter after registration.
    if (adapter_)
        return entries == boundExports_ ? "" : "DPI export signatures changed during VPI startup";
    if (entries.empty()) return {};
    // Use a private C++ spelling and a verified C linkage label. An SV
    // linkage name can also be a C++ keyword.
    std::string source = R"(#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>
struct t_vpi_vecval;
using Dispatch = std::uint64_t (*)(const char*, const char*, std::uint64_t*, std::size_t);
template<class T> std::uint64_t encode(T x) {
    if constexpr (std::is_pointer_v<T>) return reinterpret_cast<std::uintptr_t>(x);
    else if constexpr (std::is_same_v<T,float>) return std::bit_cast<std::uint32_t>(x);
    else if constexpr (std::is_same_v<T,double>) return std::bit_cast<std::uint64_t>(x);
    else return static_cast<std::make_unsigned_t<T>>(x);
}
template<class T> T decode(std::uint64_t x) {
    if constexpr (std::is_pointer_v<T>) return reinterpret_cast<T>(static_cast<std::uintptr_t>(x));
    else if constexpr (std::is_same_v<T,float>) return std::bit_cast<float>(static_cast<std::uint32_t>(x));
    else if constexpr (std::is_same_v<T,double>) return std::bit_cast<double>(x);
    else return static_cast<T>(x);
}
#if defined(__APPLE__)
#define DPIDECORATE(s) "_" s
#else
#define DPIDECORATE(s) s
#endif
)";
    // This per-run module is built in a private temporary directory, loaded
    // immediately, then unlinked. Bind the host entry without reserving a C
    // symbol that an SV design or another library might also export.
    const auto entry = reinterpret_cast<std::uintptr_t>(&kernel::DpiScopes::invokeExport);
    source +=
        "static const auto dispatch = reinterpret_cast<Dispatch>(static_cast<std::uintptr_t>(" +
        std::to_string(entry) + "ULL));\n";
    std::size_t index = 0;
    for (const auto& [name, sig] : entries) {
        const auto formals = sir::dpiFormals(sig).value_or(std::vector<sir::DpiFormal>{});
        const auto count = formals.size();
        std::string prototype(scalarType(sig.front()));
        prototype += " export_" + std::to_string(index++) + "(";
        std::string inputs;
        for (std::size_t i = 0; i < count; ++i) {
            if (i) {
                prototype += ',';
                inputs += ',';
            }
            const auto arg = "arg" + std::to_string(i);
            const auto& formal = formals[i];
            const auto dir = sir::dpiDirection(formal.direction), code = formal.code();
            // Only the address of an array or a structure matters here.
            const bool memory = formal.structure() || sir::isDpiArray(formal.direction);
            const bool packed = code == 'B' || code == 'L';
            if ((memory || packed) && dir == 'i') prototype += "const ";
            prototype += memory ? "void" : scalarType(code);
            if (memory || packed || dir != 'i') prototype += '*';
            prototype += " " + arg;
            inputs += "encode(" + arg + ")";
        }
        prototype += ')';
        source += "extern \"C\" __attribute__((visibility(\"default\"))) ";
        source += prototype;
        source += " __asm__(DPIDECORATE(\"";
        source += name;
        source += "\"));\n";
        source += prototype;
        source += "{\n";
        if (count) source += "std::uint64_t cells[]={" + inputs + "};\n";
        const auto dispatch = "dispatch(\"" + std::string(name) + "\",\"" + std::string(sig) +
                              "\"," + (count ? "cells" : "nullptr") + "," + std::to_string(count) +
                              ")";
        if (sig.front() == 'v')
            source += dispatch + ";\n}\n";
        else
            source += "return decode<" + std::string(scalarType(sig.front())) + ">(" + dispatch +
                      ");\n}\n";
    }
    void* library = nullptr;
    auto error = compileDpiAdapter(source, options, library);
    if (library) boundExports_ = entries;
    adapter_.reset(library);
    return error;
}
}  // namespace kirimasim::driver
