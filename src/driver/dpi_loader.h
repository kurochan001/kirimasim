// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace kirimasim::sir {
class VerifiedDesign;
}
namespace kirimasim::driver {
struct NativeOptions;
struct DpiLibrarySource {
    std::filesystem::path root, path;
    bool list = false;
};
class DpiLibraries {
public:
    using Exports = std::map<std::string, std::string>;
    std::string prepareExports(const Exports&, const NativeOptions&);
    std::string prepareExports(const sir::VerifiedDesign&, const NativeOptions&);
    std::string load(std::span<const DpiLibrarySource> sources);
    [[nodiscard]] void* find(const char* symbol) const;

private:
    struct Close {
        void operator()(void* library) const;
    };
    Exports boundExports_;
    std::unique_ptr<void, Close> adapter_;  ///< Outlives all libraries bound to the exports.
    std::vector<std::unique_ptr<void, Close>> handles_;
    // Keep a partial load alive through simulation thread exit, without
    // exposing any of its symbols to find() if a later library fails.
    std::vector<std::unique_ptr<void, Close>> opening_;
};
}  // namespace kirimasim::driver
