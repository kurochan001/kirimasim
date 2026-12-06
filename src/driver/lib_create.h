// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "kirimasim/embed/binding.h"
#include "kirimasim/front/front.h"

namespace kirimasim::driver {

/// The options of `kirimasim lib-create` beyond the input options (CLI.md 1).
struct LibCreateOptions {
    std::string outDir;      ///< --out-dir
    std::string libName;     ///< --lib-name; empty for the top's name
    bool twoState = false;   ///< --state=2
    std::uint64_t seed = 0;  ///< --seed
    bool native = false;     ///< --tier=native
    /// The limits of a direct run without options (CLI.md 2.6), which the
    /// library keeps.
    embed::RunLimits limits;
    /// "kirimasim <version>", and --wave, --wave-scope and --wave-glitches,
    /// which the library keeps for its dumps (WAVEFORM.md 8).
    std::string version;
    std::string waveFile;
    std::vector<std::string> waveScopes;
    bool waveGlitches = false;
};

/// The products of `kirimasim lib-create` for a compiled design (CLI.md 1,
/// LIB_EXPORT_SPEC.md 1): checks the design against LIB_EXPORT_SPEC.md 2,
/// and writes `<name>.h`, the shared library and `lib<name>.a` into the
/// output directory. Writes its messages on stderr and returns the exit
/// code of CLI.md 5.
[[nodiscard]] int libCreate(const front::CompileResult& compiled, const LibCreateOptions& options);

}  // namespace kirimasim::driver
