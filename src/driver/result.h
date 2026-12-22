// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <chrono>
#include <ctime>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kirimasim/front/front.h"
#include "kirimasim/kernel/context.h"

namespace kirimasim::driver {

bool writeReportFile(const std::string& path, const std::string& text);

struct RunResult {
    // Absence keeps the legacy result. A requested capture can have no
    // published file or an unavailable digest (CLI.md 2.8).
    struct WaveIdentity {
        std::string path;
        std::string sha256;
    };
    std::optional<WaveIdentity> waveform;
    // Keep each path and the digest of its published bytes together (CLI.md 2.8).
    struct CoverageFile {
        std::string path;
        std::string sha256;
    };
    std::vector<CoverageFile> coverageFiles;
    bool coverageWriteFailed = false;
    std::string path;
    std::string_view stage = "command_line";
    std::optional<std::pair<std::size_t, std::size_t>> diagnostics;
    std::string_view errorKind;
    std::optional<front::InputError> first;
    int precision = 0;
    kernel::EndReason reason = kernel::EndReason::Quiescent;

    void observe(const front::ParseResult& parsed);
    void observe(const front::CompileResult& compiled);
    void remember(std::string_view kind, std::string_view message);
    void error(const char* format, ...) __attribute__((format(printf, 2, 3)));
    bool directoryWritable() const;
    int finish(int code, std::span<const std::string> args, std::uint64_t seed,
               kernel::Context* context = nullptr) const;

private:
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
    std::clock_t cpuStart_ = std::clock();
};

}  // namespace kirimasim::driver
