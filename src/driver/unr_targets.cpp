// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// unr-targets: writes the target table of a design for kirimasim-unr.

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "kirimasim/targets/targets.h"

int main(int argc, char** argv) try {
    std::string error = "usage: unr-targets TOP CLOCK DUT.sv";
    if (argc == 4) {
        std::ifstream input(argv[3], std::ios::binary);
        std::ostringstream text;
        text << input.rdbuf();
        if (!input || !text) {
            error = "cannot read DUT";
        } else {
            const auto table = kirimasim::targets::generate(argv[1], argv[2], text.str());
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
