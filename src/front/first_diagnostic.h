// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "kirimasim/front/front.h"
#include "slang/diagnostics/DiagnosticClient.h"
#include "slang/diagnostics/DiagnosticEngine.h"
#include "slang/text/SourceManager.h"

namespace kirimasim::front {

inline void rememberError(std::optional<InputError>& first, const slang::SourceManager& sm,
                          slang::SourceLocation at, std::string_view message,
                          bool unsupported = false) {
    if (first) return;
    first.emplace();
    first->message = message;
    first->unsupported = unsupported;
    if (at.valid() && at != slang::SourceLocation::NoLocation) {
        first->file = sm.getFileName(at);
        first->line = sm.getLineNumber(at);
        first->column = sm.getColumnNumber(at);
    }
}

class ResultDiagnosticClient final : public slang::DiagnosticClient {
public:
    explicit ResultDiagnosticClient(std::optional<InputError>& first) : first_(first) {}
    void report(const slang::ReportedDiagnostic& diagnostic) override {
        if (diagnostic.severity == slang::DiagnosticSeverity::Error ||
            diagnostic.severity == slang::DiagnosticSeverity::Fatal)
            rememberError(first_, *sourceManager, diagnostic.location, diagnostic.formattedMessage);
    }

private:
    std::optional<InputError>& first_;
};

}  // namespace kirimasim::front
