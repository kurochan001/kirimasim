// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The SIR verifier (SIR_SPEC.md section 10).
//
// All the rules: 1 (types), 2 (slot ranges and table references), 3
// (control-flow shape, block arguments, reachability), 4 (SSA, and no temp
// used after a wait), 5 (where waits may appear), 6 (write sets and write
// restrictions), 7 (automatic variables; mostly kept by the form of SIR,
// since NBAs and event controls take only slots), 8 (unused high bits of
// constants), 9 (source locations), 10 (type, frame, subroutine and process
// tables, and the time precision) and 11 (one index per array dimension).

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "kirimasim/sir/design.h"

namespace kirimasim::sir {

/// One violation found by the verifier.
struct VerifyError {
    std::string where;    ///< Process and block, or table and row.
    std::string message;  ///< What is wrong.
    SourceLoc loc;        ///< Source location, when there is one.
};

/// The output instruction consuming the same UDP transition as the state
/// store. Its position identifies the delay queue even with an initial drive.
struct UdpDrive {
    SlotRange target;
    std::size_t block, instruction;
};
std::optional<UdpDrive> sequentialUdpDrive(const Design&, ProcessId, SlotId);

/// Checks the design and returns every violation found (empty if none).
std::vector<VerifyError> verify(const Design& design);
/// The shared metadata/ownership checks also protect execution adapters
/// loading hand-built SIR. They do not select a physical frame ABI.
std::vector<VerifyError> verifyActivationScopes(const Design& design);
bool hasActivationMetadata(const Design& design);

}  // namespace kirimasim::sir
