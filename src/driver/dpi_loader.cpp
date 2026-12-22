// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "dpi_loader.h"
#include <cerrno>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <set>
#include <string_view>
#include <sys/stat.h>
#include <utility>

namespace kirimasim::driver {
namespace {
namespace fs = std::filesystem;
#ifdef __APPLE__
constexpr std::string_view suffix = ".dylib";
#else
constexpr std::string_view suffix = ".so";
#endif
using Paths = std::vector<fs::path>;
std::string readList(const DpiLibrarySource& source, Paths& entries) {
    const auto path = source.root / source.path;
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return "cannot open DPI library list '" + path.string() + "'";
    unsigned number = 0;
    auto error = [&](const char* text) {
        return path.string() + ":" + std::to_string(number ? number : 1) + ": " + text;
    };
    std::string line;
    while (std::getline(stream, line)) {
        ++number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (number == 1) {
            const std::string_view header(line);
            const auto name = header.find_first_not_of(" \t", 2);
            if (!header.starts_with("#!") || name == header.npos ||
                header.substr(name) != "SV_LIBRARIES")
                return error("expected #!SV_LIBRARIES");
            continue;
        }
        const auto first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] == '#') continue;
        if (first == 0) return error("expected an indented library path");
        if (line.find('\0') != std::string::npos) return error("NUL in library path");
        const auto last = line.find_last_not_of(" \t");
        entries.push_back(source.root / line.substr(first, last - first + 1));
    }
    if (stream.bad()) return error("cannot read DPI library list");
    if (!number) return error("expected #!SV_LIBRARIES");
    return {};
}
}  // namespace
void DpiLibraries::Close::operator()(void* library) const { (void)dlclose(library); }

std::string DpiLibraries::load(std::span<const DpiLibrarySource> sources) {
    Paths entries;
    for (const auto& source : sources) {
        if (!source.list) continue;
        if (auto error = readList(source, entries); !error.empty()) return error;
    }
    for (const auto& source : sources)
        if (!source.list) entries.push_back(source.root / source.path);
    Paths ordered;
    std::set<std::pair<dev_t, ino_t>> seen;
    for (auto& path : entries) {
        path += suffix;
        struct stat state{};
        if (stat(path.c_str(), &state) != 0)
            return "cannot open DPI library '" + path.string() + "': " + std::strerror(errno);
        if (!S_ISREG(state.st_mode))
            return "DPI library is not a regular file: '" + path.string() + "'";
        if (seen.emplace(state.st_dev, state.st_ino).second) ordered.push_back(std::move(path));
    }
    opening_.clear();
    opening_.reserve(ordered.size());
    for (const auto& path : ordered) {
        std::unique_ptr<void, Close> handle(dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL));
        if (!handle) {
            const char* error = dlerror();
            return "cannot load DPI library '" + path.string() +
                   "': " + (error ? error : "loader error");
        }
        opening_.push_back(std::move(handle));
    }
    handles_ = std::move(opening_);
    return {};
}
void* DpiLibraries::find(const char* symbol) const {
    for (const auto& library : handles_)
        if (void* address = dlsym(library.get(), symbol)) return address;
    return nullptr;
}
}  // namespace kirimasim::driver
