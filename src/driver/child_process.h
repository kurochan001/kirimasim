// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <string>
#include <vector>

namespace kirimasim::driver {

/// The end of a child process: `error` is the errno of a failure to start
/// or wait for it, `status` its exit code, and `output` the first 64 KiB of
/// its standard output and standard error together.
struct Child {
    int error = 0;
    int status = 0;
    std::string output;
};

/// Runs `args` (the program, found on PATH, then its arguments) and waits
/// for it. Separate arguments reach the program even when a path contains
/// spaces.
Child invoke(std::vector<std::string> args);

}  // namespace kirimasim::driver
