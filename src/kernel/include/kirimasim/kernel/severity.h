// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "kirimasim/kernel/severity_abi.h"

namespace kirimasim::kernel {

struct ReportSite {
    std::string_view file, scope;
    std::uint32_t line = 0, column = 0;
};

struct FirstError {
    kirima_report_kind kind;
    std::string message, file, scope;
    std::uint32_t line, column;
    std::uint64_t time;
};

struct SeverityReports {
    std::uint64_t info = 0, warning = 0, error = 0, fatal = 0, assertionFailures = 0;
    bool assertionFailuresKnown = true;
    std::optional<FirstError> first;
    void recordFirst(kirima_report_kind kind, ReportSite site, std::string_view message,
                     std::uint64_t time);
};

}  // namespace kirimasim::kernel
