// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/sir/violations.h"

namespace kirimasim::sir {
std::vector<const Instr*> violationSites(const Design& d) {
    std::vector<const Instr*> sites;
    const auto add = [&](const auto& bodies) {
        for (const auto& body : bodies)
            for (const auto& block : body.blocks)
                for (const auto& in : block.instrs)
                    if (in.op == Op::ReportDefer) sites.push_back(&in);
    };
    add(d.processes);
    add(d.subroutines);
    return sites;
}
}  // namespace kirimasim::sir
