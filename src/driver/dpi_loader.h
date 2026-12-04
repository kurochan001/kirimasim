// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace kirimasim::driver {
struct DpiLibrarySource {
    std::filesystem::path root, path;
    bool list = false;
};
class DpiLibraries {
public:
    std::string load(std::span<const DpiLibrarySource> sources);
    [[nodiscard]] void* find(const char* symbol) const;

private:
    struct Close {
        void operator()(void* library) const;
    };
    std::vector<std::unique_ptr<void, Close>> handles_;
};
}  // namespace kirimasim::driver
