// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <algorithm>

#include "kirimasim/front/front.h"
#include "kirimasim/kernel/shared_body_abi.h"
#include "kirimasim/kernel/waiting_task_abi.h"
#include "kirimasim/vm/vm.h"

namespace {
namespace k = kirimasim::kernel;
namespace vm = kirimasim::vm;
enum class Fault { None, Site, Token, Count, Process };

template <Fault fault> kirima_status caller(kirima_context* ctx, void* raw) {
    auto& a = *static_cast<kirima_model_activation*>(raw);
    if (a.continuation == 2) {
        a.continuation = 0;
        return KIRIMA_DONE;
    }
    const auto* service = static_cast<const kirima_waiting_task_api_v1*>(
        a.kernel->query_service(KIRIMA_SERVICE_WAITING_TASK, KIRIMA_WAITING_TASK_VERSION));
    a.continuation = fault == Fault::Token ? 1 : 2;
    const kirima_w4 extra{};
    return service->call(ctx, a.process + (fault == Fault::Process), fault == Fault::Site ? 1 : 0,
                         fault == Fault::Count ? &extra : nullptr, fault == Fault::Count ? 1 : 0);
}

void dispose(kirima_context* ctx, kirima_model_activation*) {
    auto& counts = k::fromC(ctx).counters();
    counts.increment(counts.add("test.dispose"));
}

// own_wait.sv as a generated body would run it: #3 ends block 0, and the
// continuation is one plus block 1 (RUNTIME_ABI.md 4.3). The faults name a
// block outside the body or a block that no wait continues to. A host that
// wrongly resumes a fault completes it, so the check fails without hanging.
enum class Token { Good, Outside, NotWait };
template <Token token> kirima_status ownWait(kirima_context* ctx, void* raw) {
    auto& shared = *static_cast<kirima_shared_activation*>(raw);
    auto& a = shared.base;
    if (a.continuation != 0) {
        a.continuation = 0;
        shared.steps += 2;
        const std::uint64_t one[2]{1, 0};
        a.kernel->write(ctx, 0, 0, 0, 0, one);
        return KIRIMA_DONE;
    }
    a.continuation = token == Token::Outside ? 7 : token == Token::NotWait ? 1 : 2;
    shared.steps += 1;
    a.kernel->wait_delay(ctx, a.process, 3);
    return KIRIMA_WAITING;
}

// Both entries of own_wait.sv run generated code.
void bindOwnWait(vm::RunOptions& options, const kirima_model_body& body) {
    options.waitingCallers = {&body};
    options.sharedBodies = {{{true, false, true}, {1, 1}}};
}

bool checkOwnWait() {
    const std::array<std::string, 1> files{"own_wait.sv"};
    const auto input = kirimasim::front::compile(files);
    if (!input.verified || input.verified->design().processes.size() != 1) return false;
    const auto completed = [](k::Context& context) {
        return context.store().element(k::SlotId{0}, 0)[0];
    };
    const auto disposals = [](k::Context& context) {
        return context.counters().value(context.counters().add("test.dispose"));
    };
    for (bool check : {false, true}) {
        for (auto resume : {ownWait<Token::Outside>, ownWait<Token::NotWait>}) {
            k::Context context;
            const kirima_model_body body{{}, resume, dispose};
            vm::RunOptions options;
            bindOwnWait(options, body);
            options.tierCheck = check;
            const auto result = vm::run(*input.verified, context, options);
            if (result.reason != k::EndReason::Internal || context.scheduler().time() != 0 ||
                completed(context) || disposals(context) != 1)
                return false;
        }
        k::Context context;
        const kirima_model_body body{{}, ownWait<Token::Good>, dispose};
        vm::RunOptions options;
        bindOwnWait(options, body);
        options.tierCheck = check;
        const auto result = vm::run(*input.verified, context, options);
        if (result.reason != k::EndReason::Quiescent || context.scheduler().time() != 3 ||
            completed(context) != 1 || disposals(context) != 1)
            return false;
    }
    // Two Contexts each hold process 0 waiting in the same generated body.
    // Killing one cancels only its wait; the other resumes and completes.
    const kirima_model_body body{{}, ownWait<Token::Good>, dispose};
    vm::RunOptions options;
    bindOwnWait(options, body);
    vm::RunResult result;
    auto first = std::make_unique<k::Context>();
    auto second = std::make_unique<k::Context>();
    auto* left = first.get();
    auto* right = second.get();
    auto a = vm::Model::create(*input.verified, result, options, std::move(first));
    auto b = vm::Model::create(*input.verified, result, options, std::move(second));
    if (!a || !b || !a->advanceTo(0) || !b->advanceTo(0)) return false;
    left->scheduler().kill(k::ProcessId{0});
    if (!a->advanceTo(4) || !b->advanceTo(4) || completed(*left) || completed(*right) != 1 ||
        left->scheduler().waitListEntries() || right->scheduler().waitListEntries())
        return false;
    return a->finish().reason == k::EndReason::Quiescent &&
           b->finish().reason == k::EndReason::Quiescent;
}

bool checkCancelledFork() {
    const std::array<std::string, 1> files{"cancel_waiting_task.sv"};
    const auto input = kirimasim::front::compile(files);
    if (!input.verified) return false;
    const auto& processes = input.design().processes;
    const auto child = std::ranges::find_if(processes, [](const auto& p) {
        return p.parent.kind != kirimasim::sir::Owner::Kind::None;
    });
    if (child == processes.end()) return false;
    const kirima_model_body body{{}, caller<Fault::None>, dispose};
    vm::RunOptions options;
    options.waitingCallers.resize(processes.size());
    options.waitingCallers[static_cast<std::size_t>(child - processes.begin())] = &body;
    for (bool check : {false, true}) {
        options.tierCheck = check;
        auto context = std::make_unique<k::Context>();
        auto& scheduler = context->scheduler();
        auto& counters = context->counters();
        const auto disposed = counters.add("test.dispose");
        vm::RunResult result;
        auto model = vm::Model::create(*input.verified, result, options, std::move(context));
        if (!model) return false;
        // Each previous child has passed both possible wake times. Inspect
        // disposal during simulation, before the final Context cleanup.
        for (std::uint64_t round = 0; round <= 8; ++round) {
            if (!model->advanceTo(7 * round) || counters.value(disposed) != round) return false;
        }
        if (scheduler.waitListEntries() || model->finish().reason != k::EndReason::Quiescent ||
            counters.value(disposed) != 8)
            return false;
    }
    return true;
}
}  // namespace

bool checkWaitingTask(const kirima_kernel_api& api) {
    if (api.query_service(KIRIMA_SERVICE_WAITING_TASK, 2)) return false;
    const auto* service = static_cast<const kirima_waiting_task_api_v1*>(
        api.query_service(KIRIMA_SERVICE_WAITING_TASK, KIRIMA_WAITING_TASK_VERSION));
    if (!service || service->table_bytes < sizeof(*service) || !service->call) return false;
    const std::array<std::string, 1> files{"waiting_task.sv"};
    const auto input = kirimasim::front::compile(files);
    if (!input.verified || input.verified->design().processes.size() != 1) return false;

    for (auto resume : {caller<Fault::Site>, caller<Fault::Token>, caller<Fault::Count>,
                        caller<Fault::Process>}) {
        for (bool check : {false, true}) {
            k::Context context;
            const kirima_model_body body{{}, resume, dispose};
            vm::RunOptions options;
            options.waitingCallers = {&body};
            options.tierCheck = check;
            const auto result = vm::run(*input.verified, context, options);
            if (result.reason != k::EndReason::Internal || context.scheduler().time() != 0 ||
                context.store().element(k::SlotId{0}, 0)[0] ||
                context.counters().value(context.counters().add("test.dispose")) != 1)
                return false;
        }
    }
    const kirima_model_body body{{}, caller<Fault::None>, dispose};
    vm::RunOptions options;
    options.waitingCallers = {&body};
    vm::RunResult result;
    auto first = std::make_unique<k::Context>();
    auto second = std::make_unique<k::Context>();
    auto* left = first.get();
    auto* right = second.get();
    auto a = vm::Model::create(*input.verified, result, options, std::move(first));
    auto b = vm::Model::create(*input.verified, result, options, std::move(second));
    if (!a || !b || !a->advanceTo(0) || !b->advanceTo(0)) return false;
    // Both processes have ID 0. No transfer may be started while either sleeps.
    if (service->call(k::toC(*left), 0, 0, nullptr, 0) != KIRIMA_ERROR ||
        service->call(k::toC(*right), 0, 0, nullptr, 0) != KIRIMA_ERROR)
        return false;
    left->scheduler().kill(k::ProcessId{0});
    if (!a->advanceTo(4) || !b->advanceTo(4)) return false;
    std::uint64_t killed = 1, completed = 0;
    const auto slot = a->bind("top.completed");
    if (!slot || !a->read(*slot, {&killed, 1}) || !b->read(*slot, {&completed, 1}) || killed != 0 ||
        completed != 1)
        return false;
    return a->finish().reason == k::EndReason::Quiescent &&
           b->finish().reason == k::EndReason::Quiescent && checkCancelledFork() && checkOwnWait();
}
