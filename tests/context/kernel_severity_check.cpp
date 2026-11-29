// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <array>
#include <cstdio>
#include <memory>
#include <string>

#include "kirimasim/front/front.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/vm/vm.h"

extern "C" int check_c_severity(const kirima_kernel_api*, kirima_context*, kirima_context*);

namespace {
std::string contents(std::FILE* f) {
    std::rewind(f);
    std::string result;
    for (int c; (c = std::fgetc(f)) != EOF;)
        result += static_cast<char>(c);
    return result;
}
}  // namespace
bool checkNativeSeverity(const kirima_kernel_api& api) {
    namespace k = kirimasim::kernel;
    using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;
    File cLog(std::tmpfile(), std::fclose), vmLog(std::tmpfile(), std::fclose),
        otherLog(std::tmpfile(), std::fclose);
    if (!cLog || !vmLog || !otherLog) return false;
    k::Context c({cLog.get(), cLog.get()}), vm({vmLog.get(), vmLog.get()}),
        other({otherLog.get(), otherLog.get()});
    if (!check_c_severity(&api, k::toC(c), k::toC(other))) return false;
    const std::array<std::string, 1> files{"severity.sv"};
    auto input = kirimasim::front::compile(files);
    if (!input.verified || kirimasim::vm::run(*input.verified, vm).reason != k::EndReason::Fatal)
        return false;
    for (const auto* ctx : {&c, &vm}) {
        const auto& r = ctx->reports();
        if (r.error != 1 || r.fatal != 1 || r.warning != 1 || r.info != 1 || r.assertionFailures ||
            !r.first || r.first->kind != KIRIMA_REPORT_ERROR || r.first->message != "same" ||
            r.first->file != "severity.sv" || r.first->scope != "top" || r.first->line != 5 ||
            r.first->column != 3 || r.first->time ||
            ctx->scheduler().reason() != k::EndReason::Fatal || ctx->scheduler().level() != 2)
            return false;
    }
    // A kernel-originated design failure can have its own diagnostic channel.
    // Capture structured details at the failing tick without adding a severity line.
    k::Context runtime({otherLog.get(), otherLog.get()});
    if (!runtime.scheduler().runThrough(11)) return false;
    const auto before = contents(otherLog.get());
    runtime.scheduler().runtimeError("bad write", {"device.sv", "top.d", 7, 9});
    const auto& failure = runtime.reports().first;
    if (!failure || failure->time != 11 || failure->kind != KIRIMA_REPORT_RUNTIME ||
        failure->file != "device.sv" || failure->line != 7 || failure->column != 9 ||
        failure->scope != "top.d" || failure->message != "bad write" || runtime.reports().error ||
        runtime.scheduler().reason() != k::EndReason::Error || contents(otherLog.get()) != before)
        return false;
    const auto& r = other.reports();
    return r.error == 2 && r.assertionFailures == 1 && r.first &&
           r.first->kind == KIRIMA_REPORT_ERROR && r.fatal == 0 &&
           other.scheduler().reason() == k::EndReason::Error &&
           contents(cLog.get()) == contents(vmLog.get());
}
