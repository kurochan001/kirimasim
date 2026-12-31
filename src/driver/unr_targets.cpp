// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// unr-targets: writes the target table of a design for kirimasim-unr.

#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kirimasim/targets/targets.h"

namespace {
std::optional<std::string> readFile(const char* path) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream text;
    text << input.rdbuf();
    if (!input || !text) return std::nullopt;
    return std::move(text).str();
}
}  // namespace

int main(int argc, char** argv) try {
    using kirimasim::targets::Measure;
    std::string error =
        "usage: unr-targets [--check-table=FILE] [--with-properties] "
        "[[--skip-conditional] [--top-only | --with-children] | --toggle | --expression | --fsm] "
        "TOP CLOCK DUT.sv\n"
        "       unr-targets [--check-table=FILE] --top-only [--single-unit] [--with-properties] "
        "[--skip-conditional] "
        "TOP CLOCK FIRST.sv SECOND.sv ...";
    kirimasim::targets::Options options;
    auto measure = Measure::Statements;
    constexpr std::string_view check = "--check-table=";
    const char* expected = nullptr;
    int top = 1;
    for (; top < argc; ++top) {
        const std::string_view arg = argv[top];
        if (arg.starts_with(check) && arg.size() > check.size() && !expected)
            expected = argv[top] + check.size();
        else if (arg == "--with-properties" && !options.withProperties)
            options.withProperties = true;
        else if (arg == "--skip-conditional" && !options.skipConditional)
            options.skipConditional = true;
        else if (arg == "--top-only" && !options.topOnly)
            options.topOnly = true;
        else if (arg == "--with-children" && !options.withChildren)
            options.withChildren = true;
        else if (arg == "--single-unit" && !options.singleUnit)
            options.singleUnit = true;
        else if (arg == "--toggle" && measure == Measure::Statements)
            measure = Measure::Toggles;
        else if (arg == "--expression" && measure == Measure::Statements)
            measure = Measure::Expressions;
        else if (arg == "--fsm" && measure == Measure::Statements)
            measure = Measure::Fsm;
        else
            break;
    }
    if (top + 2 < argc && !std::string_view(argv[top]).starts_with('-') &&
        (argc == top + 3 || options.topOnly)) {
        std::vector<std::string> texts;
        std::vector<kirimasim::targets::SourceFile> files;
        texts.reserve(static_cast<size_t>(argc - top - 2));  // The file views refer to these.
        for (int i = top + 2; i < argc; ++i) {
            auto text = readFile(argv[i]);
            if (!text) {
                std::fprintf(stderr, "unr-targets: cannot read DUT file %s\n", argv[i]);
                return 2;
            }
            texts.push_back(std::move(*text));
            files.push_back({argv[i], texts.back()});
        }
        const auto table =
            kirimasim::targets::generateFiles(argv[top], argv[top + 1], files, measure, options);
        error = table.error;
        if (error.empty()) {
            if (expected) {
                // Compare the entire producer output, including every input
                // digest, the order, the compilation mode and all targets.
                const auto previous = readFile(expected);
                if (!previous)
                    error = "cannot read target table: " + std::string(expected);
                else if (*previous != table.json)
                    error = "target table differs from regenerated output";
            } else if (std::fputs(table.json.c_str(), stdout) < 0 || std::fflush(stdout))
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
