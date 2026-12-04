// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/dpi_task.h"
#include <cfenv>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <pthread.h>
#include <thread>

extern "C" int dpi_task_model(int seed, int cancel);
// Read the current thread in a separate translation unit from the C caller.
extern "C" pthread_t dpi_host_thread() { return pthread_self(); }
extern "C" std::uint64_t dpi_test_export(const char* name, const char* signature,
                                         std::uint64_t* args, unsigned count) {
    return kirimasim::kernel::DpiScopes::invokeExport(name, signature, args, count);
}
namespace {
using namespace kirimasim::kernel;
void check(bool passed) {
    if (!passed) std::abort();
}
struct Trial {
    int seed, cancel, result = -1;
    static void run(void* state) noexcept {
        auto& t = *static_cast<Trial*>(state);
        t.result = dpi_task_model(t.seed, t.cancel);
    }
};
void exercise(int seed) {
    Context simulation, hostA, hostB;
    const auto declaring = simulation.dpiScopes().declare("top");
    const auto selected = simulation.dpiScopes().declare("top.worker");
    const auto outerA = hostA.dpiScopes().declare("hostA");
    const auto outerB = hostB.dpiScopes().declare("hostB");
    const int rounding = std::fegetround();
    check(!svGetScope());
    DpiScopes::Entry outer(hostA, outerA, nullptr, 0);
    Trial kept{seed, 0}, stopped{seed + 100, 1};
    auto start = [&](Trial& t) {
        auto fiber = DpiTask::create(simulation, declaring, "handoff.sv", 23, Trial::run, &t);
        check(fiber && fiber->resume());
        const auto& r = fiber->request();
        check(r.name == "step" && r.signature == "Tiimi" && r.scope == selected &&
              r.arguments.size() == 2 && r.arguments[0] == static_cast<unsigned>(t.seed) &&
              r.arguments[1] == static_cast<unsigned>(t.seed + 1));
        check(t.result == -1 && svGetScope() == outerA && std::fegetround() == rounding);
        return fiber;
    };
    auto live = start(kept);
    auto cancelled = start(stopped);
    cancelled->cancel();
    check(cancelled->disableState().disabled && cancelled->disableState().calledExport);
    cancelled.reset();
    check(stopped.result == 0 && kept.result == -1 && svGetScope() == outerA);
    live->request().arguments[1] += 16;
    std::thread worker([&] {
        check(!svGetScope() && std::fesetround(FE_UPWARD) == 0);
        {
            DpiScopes::Entry outer(hostB, outerB, nullptr, 0);
            check(live->resume(0));
            const auto& r = live->request();
            check(r.scope == selected && r.name == "value" && r.signature == "iiiii" &&
                  r.arguments.size() == 2 &&
                  r.arguments[0] == static_cast<unsigned>(2 * seed + 17));
            check(svGetScope() == outerB && kept.result == -1 && std::fegetround() == FE_UPWARD);
        }
        check(!svGetScope());
    });
    worker.join();
    check(!live->resume(live->request().arguments[0] + 1) && !live->resume() && kept.result == 0);
    check(svGetScope() == outerA && std::fegetround() == rounding);
}
}  // namespace
int main() try {
    for (int i = 0; i < 16; ++i)
        exercise(i);
    std::puts("16 A-B-A handoffs, interleaved C stacks, cancellation and host scope restoration");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
}
