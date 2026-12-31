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
    std::string error =
        "usage: unr-targets [--with-properties] "
        "[[--skip-conditional] [--top-only | --with-children] | --toggle | --expression | --fsm] "
        "TOP CLOCK DUT.sv";
    kirimasim::targets::Options options;
    auto measure = Measure::Statements;
    int top = 1;
    for (; top < argc; ++top) {
        const std::string_view arg = argv[top];
        if (arg == "--with-properties" && !options.withProperties)
            options.withProperties = true;
        else if (arg == "--skip-conditional" && !options.skipConditional)
            options.skipConditional = true;
        else if (arg == "--top-only" && !options.topOnly)
            options.topOnly = true;
        else if (arg == "--with-children" && !options.withChildren)
            options.withChildren = true;
        else if (arg == "--toggle" && measure == Measure::Statements)
            measure = Measure::Toggles;
        else if (arg == "--expression" && measure == Measure::Statements)
            measure = Measure::Expressions;
        else if (arg == "--fsm" && measure == Measure::Statements)
            measure = Measure::Fsm;
        else
            break;
    }
    if (argc == top + 3) {
        std::ifstream input(argv[top + 2], std::ios::binary);
        std::ostringstream text;
        text << input.rdbuf();
        if (!input || !text) {
            error = "cannot read DUT";
        } else {
            const auto table = kirimasim::targets::generate(argv[top], argv[top + 1], text.str(),
                                                            measure, options);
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
