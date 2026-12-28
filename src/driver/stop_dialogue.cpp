// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "stop_dialogue.h"

#include <unistd.h>

#include <optional>
#include <string>
#include <string_view>

namespace kirimasim::driver {
namespace {

/// The next line without its end, or nothing at the end of the input. The
/// design reads the same stream, so no more than the line is taken.
std::optional<std::string> nextLine(std::FILE* in) {
    std::string line;
    int c = std::getc(in);
    if (c == EOF) return std::nullopt;
    for (; c != EOF && c != '\n'; c = std::getc(in))
        line += static_cast<char>(c);
    return line;
}

std::string_view trimmed(std::string_view text) {
    constexpr std::string_view kBlank = " \t\r";
    const auto first = text.find_first_not_of(kBlank);
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(kBlank) - first + 1);
}

}  // namespace

bool StopDialogue::resumes() {
    const bool asks = isatty(fileno(in_)) != 0;
    for (;;) {
        if (asks) std::fputs("kirimasim> ", stderr);
        const auto line = nextLine(in_);
        if (!line) return false;
        const auto command = trimmed(*line);
        if (command == "continue" || command == "c") return true;
        if (command == "finish" || command == "f") return false;
        if (!command.empty())
            std::fprintf(stderr,
                         "kirimasim: warning: '%s' is no command of a suspended run; "
                         "'continue' goes on and 'finish' ends it\n",
                         std::string(command.substr(0, 80)).c_str());
    }
}

}  // namespace kirimasim::driver
