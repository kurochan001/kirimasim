// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/front/front.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/vm/vm.h"
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <pthread.h>

extern "C" int dpi_resume_dispatch(int seed, int* result);
extern "C" pthread_t dpi_resume_thread_id() { return pthread_self(); }
extern "C" int dpi_resume_tick(int seed, int* value) {
    std::array<std::uint64_t, 2> args{static_cast<unsigned>(seed),
                                      std::bit_cast<std::uintptr_t>(value)};
    return static_cast<int>(
        kirimasim::kernel::DpiScopes::invokeExport("tick", "Tiioi", args.data(), args.size()));
}

namespace {
namespace vm = kirimasim::vm;
namespace k = kirimasim::kernel;
void check(bool correct) {
    if (!correct) std::abort();
}
struct Imports final : vm::DpiImports, vm::DpiFunction {
    const vm::DpiFunction* bind(std::string_view name, std::string_view sig) override {
        return name == "dispatch" && sig == "Tiioi" ? this : nullptr;
    }
    vm::DpiValue call(std::span<vm::DpiValue> args) const override {
        int result = -1;
        int status = dpi_resume_dispatch(static_cast<int>(args[0].bits), &result);
        args[1].bits = static_cast<unsigned>(result);
        return {.bits = static_cast<unsigned>(status)};
    }
};
}  // namespace
int main() try {
    const std::array<std::string, 1> files{"dpi_resume.sv"};
    auto compiled = kirimasim::front::compile(files);
    if (!compiled.verified) std::abort();
    Imports imports;
    vm::RunOptions options;
    options.dpi = &imports;
    vm::RunResult run;
    k::Context hostA, hostB;
    const auto outerA = hostA.dpiScopes().declare("A");
    const auto outerB = hostB.dpiScopes().declare("B");
    auto ctx = std::make_unique<k::Context>();
    auto& simulation = *ctx;
    auto model = vm::Model::create(*compiled.verified, run, options, std::move(ctx));
    check(static_cast<bool>(model));
    const auto visits = model->bind("top.visits"), result = model->bind("top.result");
    if (!visits || !result) std::abort();
    const auto value = [&](auto slot) {
        return simulation.store().element(k::SlotId{slot.index()}, 0)[0];
    };
    {
        k::DpiScopes::Entry owner(hostA, outerA, nullptr, 0);
        check(model->advanceTo(0) && value(*visits) == 1 && value(*result) == 0);
        check(svGetScope() == outerA);
        auto onWorker = [&] {
            check(!svGetScope());
            {
                k::DpiScopes::Entry owner(hostB, outerB, nullptr, 0);
                check(model->advanceTo(2) && value(*visits) == 2 && value(*result) == 0);
                check(svGetScope() == outerB);
            }
            check(!svGetScope());
        };
        pthread_attr_t attr;
        check(pthread_attr_init(&attr) == 0);
        // The language-call guard reserves 1 MiB on the host stack.
        check(pthread_attr_setstacksize(&attr, 8U << 20) == 0);
        pthread_t worker;
        check(pthread_create(
                  &worker, &attr,
                  [](void* arg) -> void* {
                      (*static_cast<decltype(onWorker)*>(arg))();
                      return nullptr;
                  },
                  &onWorker) == 0);
        check(pthread_attr_destroy(&attr) == 0 && pthread_join(worker, nullptr) == 0);
        check(model->advanceTo(4) && value(*visits) == 2 && value(*result) == 810);
        check(model->finish().reason == k::EndReason::Quiescent && svGetScope() == outerA);
    }
    check(!svGetScope());
    std::puts("SV delay resumed a live C import on A, B and A at 0, 2 and 4 ns");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
