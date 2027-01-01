// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "result.h"

#include <array>
#include <charconv>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <unistd.h>

#include "../json_string.h"
#include "build_info.h"
#include "kirimasim/sir/timescale.h"

namespace kirimasim::driver {
namespace {
std::string jsonText(std::string_view text) {
    std::string out;
    appendJsonString(out, text);
    return out;
}

// Seconds of the host with six decimals. std::to_string(double) gives these
// in C++23, but the shortest form, such as 1e-05, in C++26 (P2587).
std::string secondsJson(double seconds) {
    std::array<char, 64> buf{};  // 64 bits of microseconds need 21
    const auto r =
        std::to_chars(buf.data(), buf.data() + buf.size(), seconds, std::chars_format::fixed, 6);
    return std::string(buf.data(), r.ptr);
}

std::string timeJson(std::uint64_t ticks, int precision) {
    return "{\"steps\":" + jsonText(std::to_string(ticks)) +
           ",\"precision\":" + jsonText(sir::timeExponentText(precision)) +
           ",\"text\":" + jsonText(sir::timeText(ticks, precision)) + "}";
}

std::string_view reportKind(kirima_report_kind kind) {
    if (kind == KIRIMA_REPORT_FATAL) return "fatal";
    if (kind == KIRIMA_REPORT_ERROR) return "error";
    return "runtime";
}

// The first error and the per-place records use the same coordinates
// and keep the same fields absent when the source is unknown.
void appendError(std::string& out, std::string_view kind, const auto& error, std::string_view scope,
                 std::optional<std::uint64_t> when, int precision,
                 std::optional<std::uint64_t> count = std::nullopt) {
    out += "{\"kind\":" + jsonText(kind) + ",\"message\":" + jsonText(error.message);
    if (!error.file.empty()) out += ",\"file\":" + jsonText(error.file);
    if (error.line) out += ",\"line\":" + std::to_string(error.line);
    if (error.column) out += ",\"column\":" + std::to_string(error.column);
    if (!scope.empty()) out += ",\"scope\":" + jsonText(scope);
    if (when) out += ",\"time\":" + timeJson(*when, precision);
    if (count) out += ",\"count\":" + std::to_string(*count);
    out += '}';
}

void appendPlaces(std::string& out, const kernel::SeverityReports& reports, int precision) {
    const auto append = [&](const kernel::FirstError& e) {
        appendError(out, reportKind(e.kind), e, e.scope, e.time, precision, e.count);
    };
    out += ",\"error_places\":[";
    if (reports.first) append(*reports.first);
    if (reports.places)
        for (const auto& other : reports.places->others) {
            out += ',';
            append(other);
        }
    out += ']';
    if (reports.places && reports.places->omitted)
        out += ",\"error_reports_omitted\":" + std::to_string(reports.places->omitted);
}

}  // namespace

bool writeReportFile(const std::string& path, const std::string& text) {
    const auto temp = path + ".tmp";
    // Exclusive creation also protects a simultaneous writer's file.
    auto* file = std::fopen(temp.c_str(), "wbx");
    if (!file) return false;
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    if (std::fclose(file) == 0 && written && std::rename(temp.c_str(), path.c_str()) == 0)
        return true;
    std::remove(temp.c_str());
    return false;
}

void RunResult::observe(const front::ParseResult& parsed) {
    stage = "elaboration";
    diagnostics.emplace(parsed.numErrors, parsed.numWarnings);
    first = parsed.firstError;
    errorKind = "input";
}

void RunResult::observe(const front::CompileResult& compiled) {
    stage = compiled.success || compiled.unsupported || !compiled.verifyErrors.empty()
                ? "lowering"
                : "elaboration";
    diagnostics.emplace(compiled.numErrors, compiled.numWarnings);
    first = compiled.firstError;
    errorKind = !compiled.verifyErrors.empty() ? "internal"
                : first && first->unsupported  ? "unsupported"
                                               : "input";
    if (!compiled.verifyErrors.empty()) remember("internal", compiled.verifyErrors);
}

void RunResult::remember(std::string_view kind, std::string_view message) {
    if (first) return;
    errorKind = kind;
    first.emplace();
    first->message = message;
}

void RunResult::error(const char* format, ...) {
    std::va_list args;
    va_start(args, format);
    std::va_list copy;
    va_copy(copy, args);
    const int size = std::vsnprintf(nullptr, 0, format, copy);
    va_end(copy);
    if (size >= 0) {
        std::string message(static_cast<std::size_t>(size) + 1, '\0');
        std::vsnprintf(message.data(), message.size(), format, args);
        message.pop_back();
        std::fprintf(stderr, "kirimasim: error: %s\n", message.c_str());
        const auto kind = stage == "command_line" || stage == "native_build" ? stage : "input";
        remember(kind, message);
    }
    va_end(args);
}

bool RunResult::directoryWritable() const {
    auto dir = std::filesystem::path(path).parent_path();
    if (dir.empty()) dir = ".";
    std::error_code ec;
    return std::filesystem::is_directory(dir, ec) && ::access(dir.c_str(), W_OK | X_OK) == 0;
}

int RunResult::finish(int code, std::span<const std::string> args, std::uint64_t seed,
                      kernel::Context* context) const {
    if (path.empty()) return code;
    std::string out =
        "{\"schema\":\"kirimasim.result/1\",\"tool\":{\"name\":\"kirimasim\",\"version\":" +
        jsonText(kVersion) + ",\"commit\":" + jsonText(kCommit) +
        ",\"slang\":" + jsonText(kSlangPin) + "},\"args\":[";
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i) out += ',';
        appendJsonString(out, args[i]);
    }
    out += "],\"seed\":" + std::to_string(seed) + ",\"stage\":" + jsonText(stage) +
           ",\"exit_code\":" + std::to_string(code);
    std::optional<front::InputError> problem = first;
    auto kind = errorKind;
    std::string scope;
    std::optional<std::uint64_t> when;
    if (context && stage == "simulation") {
        const auto& scheduler = context->scheduler();
        const auto& r = context->reports();
        const auto ticks = scheduler.time();
        const std::string_view end = kernel::endReasonName(reason);
        out += ",\"end\":{\"reason\":" + jsonText(end) + ",\"time\":" + timeJson(ticks, precision) +
               "},\"reports\":{\"info\":" + std::to_string(r.info) +
               ",\"warning\":" + std::to_string(r.warning) +
               ",\"error\":" + std::to_string(r.error) + ",\"fatal\":" + std::to_string(r.fatal) +
               ",\"assertion_failures\":" +
               (r.assertionFailuresKnown ? std::to_string(r.assertionFailures) : "null");
        // Only for a design with timing checks (CLI.md 4, P6 M3).
        if (scheduler.timingChecksConfigured())
            out += ",\"timing_violations\":" + std::to_string(scheduler.timingViolations());
        out += '}';
        if (r.first) {
            const auto& e = *r.first;
            kind = reportKind(e.kind);
            problem = front::InputError{e.message, e.file, e.line, e.column};
            scope = e.scope;
            when = e.time;
        } else if (reason == kernel::EndReason::TimeLimit ||
                   reason == kernel::EndReason::WallTimeLimit ||
                   reason == kernel::EndReason::ZeroTimeLimit ||
                   reason == kernel::EndReason::ResourceLimit) {
            kind = "limit";
            problem = front::InputError{scheduler.endNote().empty() ? std::string(end)
                                                                    : scheduler.endNote()};
            when = ticks;
        } else if (code && reason != kernel::EndReason::Interrupted && !problem) {
            kind = code == 3 ? "internal" : "runtime";
            problem = front::InputError{std::string(end)};
            when = ticks;
        }
        if (problem && !when) when = ticks;
    }
    if (code == 3 && problem && (!context || !context->reports().first)) kind = "internal";
    if (code == 6 && !problem) {
        kind = "limit";
        problem.emplace();
        problem->message = "the memory for the run ran out";
    }
    if (diagnostics)
        out += ",\"diagnostics\":{\"errors\":" + std::to_string(diagnostics->first) +
               ",\"warnings\":" + std::to_string(diagnostics->second) + "}";
    if (problem) {
        out += ",\"first_error\":";
        appendError(out, kind, *problem, scope, when, precision);
    }
    if (context && stage == "simulation") appendPlaces(out, context->reports(), precision);
    out += ",\"files\":{\"waveforms\":[";
    if (waveform) {
        if (!waveform->path.empty()) appendJsonString(out, waveform->path);
        out += "],\"waveforms_sha256\":[";
        if (!waveform->path.empty()) {
            if (waveform->sha256.empty())
                out += "null";
            else
                appendJsonString(out, waveform->sha256);
        }
    } else if (context && !context->dump().writtenPath().empty()) {
        appendJsonString(out, context->dump().writtenPath());
    }
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start_;
    out += "],\"coverage\":[";
    for (std::size_t i = 0; i < coverageFiles.size(); ++i) {
        if (i) out += ',';
        appendJsonString(out, coverageFiles[i].path);
    }
    if (!coverageFiles.empty()) {
        out += "],\"coverage_sha256\":[";
        for (std::size_t i = 0; i < coverageFiles.size(); ++i) {
            if (i) out += ',';
            appendJsonString(out, coverageFiles[i].sha256);
        }
    }
    out += "]},\"timing\":{\"wall_s\":" + secondsJson(elapsed.count()) + ",\"cpu_s\":" +
           secondsJson(static_cast<double>(std::clock() - cpuStart_) / CLOCKS_PER_SEC) + "}}\n";
    if (writeReportFile(path, out)) return code;
    std::fprintf(stderr, "kirimasim: error: cannot write result file %s\n", path.c_str());
    return code ? code : 2;
}

}  // namespace kirimasim::driver
