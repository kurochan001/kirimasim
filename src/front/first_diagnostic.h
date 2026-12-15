// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "kirimasim/front/front.h"
#include "slang/diagnostics/DiagnosticClient.h"
#include "slang/diagnostics/DiagnosticEngine.h"
#include "slang/diagnostics/TextDiagnosticClient.h"
#include "slang/text/SourceManager.h"

#include <string>

namespace kirimasim::front {

/// The place a diagnostic of front names, `<file>:<line>:<column>`, in the
/// form of slang's own diagnostics (CLI.md 4) and at the place slang
/// chooses for them: out of every macro expansion, at the caller of the
/// macro, or where an argument's text is written.
inline std::string diagnosticPlace(const slang::SourceManager& sm, slang::SourceLocation at) {
    const slang::SourceLocation file = sm.getFileLoc(at);
    return std::string(sm.getFileName(file)) + ":" + std::to_string(sm.getLineNumber(file)) + ":" +
           std::to_string(sm.getColumnNumber(file));
}

inline void rememberError(std::optional<InputError>& first, const slang::SourceManager& sm,
                          slang::SourceLocation at, std::string_view message,
                          bool unsupported = false) {
    if (first) return;
    first.emplace();
    first->message = message;
    first->unsupported = unsupported;
    if (at.valid() && at != slang::SourceLocation::NoLocation) {
        const slang::SourceLocation file = sm.getFileLoc(at);
        first->file = sm.getFileName(file);
        first->line = sm.getLineNumber(file);
        first->column = sm.getColumnNumber(file);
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

/// slang's text form of its diagnostics, but an elaboration-time severity
/// task in kirimasim's form of SYSTEM_TASKS.md 10.1: the run-time form
/// without the time, `<file>:<line>: <fatal|error|warning|info>: <message>
/// [<hierarchical name of the calling scope>]` (20.10.1).
class TextDiagnostics final : public slang::DiagnosticClient {
public:
    void report(const slang::ReportedDiagnostic& diagnostic) override;
    [[nodiscard]] std::string getString() const { return out_; }

private:
    slang::TextDiagnosticClient text_;
    bool engineSet_ = false;
    std::string out_;
};

}  // namespace kirimasim::front
