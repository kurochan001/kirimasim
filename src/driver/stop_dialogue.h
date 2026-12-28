// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The commands of a run that $stop suspends (--stop=suspend; CLI.md 2.2,
// SCHEDULER_SPEC.md 16.2).
#pragma once

#include <cstdio>

#include "kirimasim/kernel/sim.h"

namespace kirimasim::driver {

/// Reads one command per line from a stream, that of STDIN: `continue` goes
/// on, `finish` ends the run, and so does the end of the input.
class StopDialogue final : public kernel::StopDialogue {
public:
    explicit StopDialogue(std::FILE* in) : in_(in) {}
    bool resumes() override;

private:
    std::FILE* in_;
};

}  // namespace kirimasim::driver
