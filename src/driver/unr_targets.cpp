// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// unr-targets: writes the target table of a design for kirimasim-unr.

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#include "kirimasim/targets/targets.h"

int main(int argc, char** argv) try {
    using kirimasim::targets::Measure;
    std::string error = "usage: unr-targets [--toggle|--expression|--fsm] TOP CLOCK DUT.sv";
    const std::string_view option = argc > 1 ? argv[1] : "";
    const auto measure = option == "--toggle"       ? Measure::Toggles
                         : option == "--expression" ? Measure::Expressions
                         : option == "--fsm"        ? Measure::Fsm
                                                    : Measure::Statements;
    const int top = measure == Measure::Statements ? 1 : 2;
    if (argc == top + 3) {
        std::ifstream input(argv[top + 2], std::ios::binary);
        std::ostringstream text;
        text << input.rdbuf();
        if (!input || !text) {
            error = "cannot read DUT";
        } else {
            const auto table =
                kirimasim::targets::generate(argv[top], argv[top + 1], text.str(), measure);
            error = table.error;
            if (error.empty() &&
                (std::fputs(table.json.c_str(), stdout) < 0 || std::fflush(stdout)))
                error = "cannot write the table";
        }
    }
    if (error.empty()) return 0;
    std::fprintf(stderr, "unr-targets: %s\n", error.c_str());
    return 2;
} catch (...) {
    std::fputs("unr-targets: internal error\n", stderr);
    return 3;
}
