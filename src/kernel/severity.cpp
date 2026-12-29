// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/context.h"

#include "../diagnostic_time.h"
#include "abi_boundary.h"
#include "abi_views.h"
#include "service_tables.h"

namespace kirimasim::kernel {

void SeverityReports::recordError(kirima_report_kind kind, ReportSite site,
                                  std::string_view message, std::uint64_t time) {
    const auto make = [&] {
        return FirstError{kind,
                          std::string(message),
                          std::string(site.file),
                          std::string(site.scope),
                          site.line,
                          site.column,
                          time};
    };
    if (!first) {
        first.emplace(make());
        return;
    }
    if (!places) return;
    // Messages may carry values that change at every report. Record only
    // the first one and its time, even when the table has filled up.
    const auto counted = [&](FirstError& entry) {
        if (entry.kind != kind || entry.line != site.line || entry.column != site.column ||
            entry.file != site.file || entry.scope != site.scope)
            return false;
        ++entry.count;
        return true;
    };
    if (counted(*first)) return;
    for (auto& other : places->others)
        if (counted(other)) return;
    constexpr std::size_t limit = 100;
    if (1 + places->others.size() < limit)
        places->others.push_back(make());
    else
        ++places->omitted;
}

void Scheduler::runtimeError(std::string_view message, ReportSite site) {
    try {
        ctx_.reports_.recordError(KIRIMA_REPORT_RUNTIME, site, message, time());
    } catch (const std::bad_alloc&) {
        outOfMemory();
        return;
    } catch (const std::length_error&) {
        outOfMemory();
        return;
    }
    requestEnd(EndReason::Error, 1);
}

void Context::report(kirima_report_kind kind, unsigned fatalLevel, ReportSite site,
                     std::string_view message, bool knownErrorOrigin) {
    if (requestError_ != nullptr &&
        (kind == KIRIMA_REPORT_RUNTIME || kind == KIRIMA_REPORT_FATAL)) {
        *requestError_ = message;
        return;
    }
    const auto ticks = scheduler_.time();
    const char* label = "error";
    switch (kind) {
        case KIRIMA_REPORT_INFO: label = "info"; break;
        case KIRIMA_REPORT_WARNING: label = "warning"; break;
        case KIRIMA_REPORT_FATAL: label = "fatal"; break;
        default: break;
    }
    // Finish allocations before publishing any effect of this report.
    std::string line(site.file.empty() ? "?" : site.file);
    line.push_back(':');
    line.append(std::to_string(site.line));
    if (site.showColumn) line.append(":").append(std::to_string(site.column));
    line.append(": ").append(label).append(": ");
    line.append(message).append(" [").append(site.scope).append(" @ ");
    line.append(time::diagnosticTime(ticks, reportPrecision_)).push_back(']');
    switch (kind) {
        case KIRIMA_REPORT_DEFAULT_ASSERT_ERROR:
        case KIRIMA_REPORT_ERROR:
            reports_.recordError(KIRIMA_REPORT_ERROR, site, message, ticks);
            ++reports_.error;
            reports_.assertionFailuresKnown &= knownErrorOrigin;
            if (kind == KIRIMA_REPORT_DEFAULT_ASSERT_ERROR) ++reports_.assertionFailures;
            break;
        case KIRIMA_REPORT_FATAL:
            reports_.recordError(kind, site, message, ticks);
            ++reports_.fatal;
            break;
        case KIRIMA_REPORT_WARNING: ++reports_.warning; break;
        case KIRIMA_REPORT_INFO: ++reports_.info; break;
        case KIRIMA_REPORT_RUNTIME: reports_.recordError(kind, site, message, ticks); break;
    }
    output_.message(line);
    if (kind == KIRIMA_REPORT_ERROR || kind == KIRIMA_REPORT_DEFAULT_ASSERT_ERROR ||
        kind == KIRIMA_REPORT_FATAL || kind == KIRIMA_REPORT_RUNTIME)
        vpi_.errorReport(message, site.file, site.line);
    if (kind == KIRIMA_REPORT_FATAL)
        scheduler_.requestEnd(EndReason::Fatal, static_cast<int>(fatalLevel));
    else if (kind == KIRIMA_REPORT_RUNTIME)
        scheduler_.requestEnd(EndReason::Error, 1);
}

namespace {
std::uint32_t report(kirima_context* ctx, std::uint32_t kind, std::uint32_t level,
                     kirima_report_site site, kirima_bytes message) {
    if (!ctx || kind > KIRIMA_REPORT_RUNTIME || level > 2 ||
        (kind != KIRIMA_REPORT_FATAL && level != 0) || !abi::valid(site.file) ||
        !abi::valid(site.scope) || !abi::valid(message) || (site.line && !site.file.size) ||
        (site.column && !site.line))
        return KIRIMA_VALUE_INVALID;
    fromC(ctx).report(static_cast<kirima_report_kind>(kind), level,
                      {abi::view(site.file), abi::view(site.scope), site.line, site.column},
                      abi::view(message));
    return KIRIMA_VALUE_OK;
}
}  // namespace
const void* severityService() noexcept {
    static constexpr kirima_severity_api_v1 api{Boundary<report>::call};
    return &api;
}

}  // namespace kirimasim::kernel
