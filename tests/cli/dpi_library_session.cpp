// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <cstdio>
#include <exception>
#include <type_traits>

#include "dpi_loader.h"
#include "kirimasim/kernel/vpi_host.h"
// Keep VPI first here and DPI first in the separately compiled C probe.
#include "svdpi.h"

static_assert(std::is_same_v<svLogicVecVal, s_vpi_vecval>);

int main(int argc, char** argv) try {
    if (argc != 2) return 1;
    const std::filesystem::path root(argv[1]);
    using kirimasim::driver::DpiLibrarySource;
    kirimasim::driver::DpiLibraries libraries;
    auto value = [&] {
        using Query = int (*)(svLogicVecVal*);
        const auto query = reinterpret_cast<Query>(libraries.find("common_answer"));
        if (!query || libraries.find("unknown_test_symbol")) return -1;
        svLogicVecVal word{1, 3};
        const auto id = query(&word);
        return word.aval == 0x80000001 && word.bval == 0x40000003 ? id : -1;
    };
    const std::vector<DpiLibrarySource> first{{root, "alpha"}, {root, "listed", true}};
    if (!libraries.load(first).empty() || value() != 2) return 2;
    const std::vector<DpiLibrarySource> broken{{root, "alpha"}, {root, "invalid"}};
    if (libraries.load(broken).empty() || value() != 2) return 3;
    const std::vector<DpiLibrarySource> second{{root, "alpha"}};
    if (!libraries.load(second).empty() || value() != 1) return 4;
    return !libraries.load({}).empty() || libraries.find("common_answer") ? 5 : 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "DPI library session: %s\n", error.what());
    return 1;
}
