// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Exercise the actual pool under ThreadSanitizer. Each generated-style
// body can access only its private kernel table and the activation.
#include "kirimasim/kernel/context.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <thread>
#include <vector>

namespace {
namespace k = kirimasim::kernel;

enum class Case {
    Independent,
    Nba,
    Dependent,
    Reverse,
    SameOutput,
    Earlier,
    Stop,
    Changed,
    Fallback,
    Gap
};

template <Case mode> kirima_status body(kirima_context* ctx, void* raw) {
    const auto& frame = *static_cast<const kirima_model_activation*>(raw);
    const auto p = frame.process;
    const auto read = mode == Case::Dependent && p == 1 ? 1U
                      : mode == Case::Reverse && p == 0 ? 3U
                                                        : 2 * p;
    const auto target = mode == Case::SameOutput ? 1U : 2 * p + 1;
    const auto value = *frame.kernel->slot_words(ctx, read, 0) + 1;
    if constexpr (mode == Case::Nba)
        frame.kernel->schedule_nba(ctx, p, target, 0, 0, 32, &value, 0);
    else
        frame.kernel->write(ctx, target, 0, 0, 32, &value);
    return KIRIMA_DONE;
}

struct Frame {
    k::ProcessId id;
    k::ResumeFn evaluate;
    Case mode;
    std::vector<std::uint32_t>* order;
    std::thread::id owner;
};

kirima_status resume(kirima_context* ctx, void* data) {
    auto& context = k::fromC(ctx);
    auto& scheduler = context.scheduler();
    const auto& f = *static_cast<Frame*>(data);
    if (std::this_thread::get_id() != f.owner) return KIRIMA_ERROR;
    f.order->push_back(f.id.index());
    if (!scheduler.commitParallel(f.id, f.evaluate)) {
        kirima_model_activation activation{kirima_get_kernel_api(), f.id.index(), 0, nullptr,
                                           nullptr};
        if (f.evaluate(ctx, &activation) != KIRIMA_DONE) return KIRIMA_ERROR;
    }
    // Disturb the uncommitted suffix at the first serial resume boundary.
    if (f.id.index() == 0) {
        if (f.mode == Case::Earlier) scheduler.start(k::ProcessId{2});
        if (f.mode == Case::Stop) scheduler.requestEnd(k::EndReason::Finish, 0);
        if (f.mode == Case::Changed) *context.store().element(k::SlotId{2}, 0) = 100;
    }
    return KIRIMA_DONE;
}

bool exercise(Case mode, std::uint32_t threads, std::uint32_t count) {
    k::Context context;
    auto& scheduler = context.scheduler();
    auto& store = context.store();
    std::vector<Frame> frames;
    frames.reserve(count);
    std::vector<k::Scheduler::IndependentMember> members;
    std::vector<std::uint32_t> order;
    order.reserve(count);
    const auto fn = mode == Case::Dependent    ? &body<Case::Dependent>
                    : mode == Case::Reverse    ? &body<Case::Reverse>
                    : mode == Case::SameOutput ? &body<Case::SameOutput>
                    : mode == Case::Nba        ? &body<Case::Nba>
                                               : &body<Case::Independent>;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto input = store.add(k::Domain::Two, 32, 1, k::Init::Zero);
        const auto output = store.add(k::Domain::Two, 32, 1, k::Init::Zero);
        *store.element(input, 0) = i + 8;
        auto& f =
            frames.emplace_back(Frame{k::kNone, fn, mode, &order, std::this_thread::get_id()});
        f.id = scheduler.addIslandMember(&resume, &f, 0, mode == Case::Earlier && i == 1 ? 1 : 0,
                                         mode == Case::Nba, false);
        if (f.id.index() != i) return false;
        auto read = mode == Case::Dependent && i == 1 ? k::SlotId{1}
                    : mode == Case::Reverse && i == 0 ? k::SlotId{3}
                                                      : input;
        auto target = mode == Case::SameOutput ? k::SlotId{1} : output;
        // One unbound member prevents the first task from forming a group.
        // The independent pair after it must still take fresh snapshots.
        if (mode != Case::Gap || i != 1)
            members.push_back({f.id, target, {read}, fn, nullptr, mode == Case::Nba});
        if (mode != Case::Earlier || i != 2) scheduler.start(f.id);
    }
    const auto ready = [](void* data) { return *static_cast<Case*>(data) != Case::Fallback; };
    scheduler.bindParallel(threads, std::move(members), ready, &mode);
    const auto result = scheduler.run();
    const auto& activity = scheduler.parallelActivity();
    const auto value = [&](std::uint32_t i) { return *store.element(k::SlotId{2 * i + 1}, 0); };
    const bool stopped = mode == Case::Stop;
    if (result != (stopped ? k::EndReason::Finish : k::EndReason::Quiescent)) return false;
    if (order.size() != (stopped ? 1U : count)) return false;
    if (mode == Case::Earlier) {
        if (order != std::vector<std::uint32_t>{0, 2, 1}) return false;
    } else {
        for (std::uint32_t i = 0; i < order.size(); ++i)
            if (order[i] != i) return false;
    }
    const bool independent = mode != Case::SameOutput && mode != Case::Dependent &&
                             mode != Case::Reverse && mode != Case::Fallback;
    const bool parallel = independent && threads > 1 && std::thread::hardware_concurrency() > 1;
    if ((activity.workerEvaluations > 0) != parallel) return false;
    if (!parallel && (activity.committed || activity.discarded)) return false;
    if (parallel && (stopped || mode == Case::Earlier || mode == Case::Changed) &&
        !activity.discarded)
        return false;
    if (mode == Case::Gap && parallel &&
        (activity.dispatches != 1 || activity.committed != 2 || activity.discarded != 0))
        return false;
    if (mode == Case::SameOutput) return value(0) == 10 && value(1) == 0;
    if (mode == Case::Dependent) return value(0) == 9 && value(1) == 10;
    if (mode == Case::Reverse) return value(0) == 1 && value(1) == 10;
    if (mode == Case::Changed) return value(0) == 9 && value(1) == 101;
    if (stopped) return value(0) == 9 && value(1) == 0;
    for (std::uint32_t i = 0; i < count; ++i)
        if (value(i) != i + 9) return false;
    return true;
}

// Exercise independent members across successive Active entries. The
// controller runs after the previous batch and checks every committed result.
struct Rounds {
    std::uint32_t size, limit, round = 0;
    k::ProcessId driver{k::kNone};
    bool interrupt;
    std::vector<std::uint32_t> order;
};

struct RepeatedMember {
    Rounds* rounds;
    k::ProcessId id;
};

kirima_status repeatMember(kirima_context* ctx, void* raw) {
    auto& member = *static_cast<RepeatedMember*>(raw);
    auto& rounds = *member.rounds;
    auto& scheduler = k::fromC(ctx).scheduler();
    rounds.order.push_back(member.id.index());
    const auto eval = &body<Case::Independent>;
    if (!scheduler.commitParallel(member.id, eval)) {
        kirima_model_activation activation{kirima_get_kernel_api(), member.id.index(), 0, nullptr,
                                           nullptr};
        if (eval(ctx, &activation) != KIRIMA_DONE) return KIRIMA_ERROR;
    }
    // Insert a higher priority entry into an already partly consumed batch.
    if (rounds.interrupt && !member.id.index()) scheduler.start(k::ProcessId{rounds.size - 1});
    return KIRIMA_WAITING;
}

kirima_status driveRound(kirima_context* ctx, void* raw) {
    auto& r = *static_cast<Rounds*>(raw);
    auto& context = k::fromC(ctx);
    auto& scheduler = context.scheduler();
    if (r.round) {
        if (r.order.size() != r.size || scheduler.parallelPending()) return KIRIMA_ERROR;
        for (std::uint32_t i = 0; i < r.size; ++i) {
            const auto expected = !r.interrupt || i == 0 ? i : i == 1 ? r.size - 1 : i - 1;
            if (r.order[i] != expected ||
                *context.store().element(k::SlotId{2 * i + 1}, 0) != r.round + i)
                return KIRIMA_ERROR;
        }
    }
    if (r.round == r.limit) return KIRIMA_DONE;
    r.order.clear();
    for (std::uint32_t i = 0; i < r.size; ++i) {
        *context.store().element(k::SlotId{2 * i}, 0) = r.round + i;
        // Alternate an ordered suffix and a nontrivial live heap.
        const auto p = !r.interrupt && r.round % 2 ? r.size - 1 - i : i;
        if (!r.interrupt || i + 1 < r.size) scheduler.start(k::ProcessId{p});
    }
    ++r.round;
    scheduler.waitDelay(r.driver, 1);
    return KIRIMA_WAITING;
}

bool repeated(std::uint32_t size, std::uint32_t rounds, std::uint32_t work, bool interrupt) {
    k::Context context;
    auto& scheduler = context.scheduler();
    Rounds r{size, rounds, 0, k::ProcessId{k::kNone}, interrupt, {}};
    r.order.reserve(size);
    std::vector<RepeatedMember> frames;
    frames.reserve(size);
    std::vector<k::Scheduler::IndependentMember> members;
    for (std::uint32_t i = 0; i < size; ++i) {
        auto input = context.store().add(k::Domain::Two, 32, 1, k::Init::Zero);
        auto output = context.store().add(k::Domain::Two, 32, 1, k::Init::Zero);
        auto& frame = frames.emplace_back(RepeatedMember{&r, k::ProcessId{i}});
        auto level = interrupt && i && i + 1 < size ? 1U : 0U;
        if (scheduler.addIslandMember(repeatMember, &frame, 0, level, false, true) != frame.id)
            return false;
        members.push_back(
            {frame.id, output, {input}, &body<Case::Independent>, nullptr, false, work});
    }
    r.driver = scheduler.addProcess(driveRound, &r, k::Group::Active);
    scheduler.bindParallel(4, std::move(members), [](void*) { return true; }, nullptr);
    scheduler.start(r.driver);
    if (scheduler.run() != k::EndReason::Quiescent || r.round != rounds) return false;
    const auto& a = scheduler.parallelActivity();
    if (std::thread::hardware_concurrency() < 2) return !a.dispatches;
    if (size < 16) return !a.searches && !a.dispatches;
    if (!a.workerEvaluations || !a.certifiedPairs) return false;
    if (interrupt) return a.discarded > 0 && a.largestGroup > 64;
    if (a.discarded) return false;
    if (work == 1) {
        // At least one new dispatch after the first backoff interval.
        return a.skippedBatches && a.searches < rounds && a.dispatches >= 2 &&
               a.dispatches < a.searches && a.workerStarts == a.dispatches;
    }
    if (std::thread::hardware_concurrency() > 2 && a.workerStarts <= a.dispatches) return false;
    return a.largestGroup > 64 && a.committed == std::uint64_t{size} * rounds && !a.skippedBatches;
}

bool matrix() try {
    if (!repeated(15, 4, 1, false) || !repeated(17, 600, 1, false) ||
        !repeated(300, 8, 32, false) || !repeated(257, 4, 32, true)) {
        std::fprintf(stderr, "repeated island batches failed\n");
        return false;
    }
    for (auto threads : {1U, 2U, UINT32_MAX}) {
        for (auto mode :
             {Case::Independent, Case::Nba, Case::Dependent, Case::Reverse, Case::SameOutput,
              Case::Earlier, Case::Stop, Case::Changed, Case::Fallback}) {
            if (!exercise(mode, threads, mode == Case::Earlier ? 3 : 2)) {
                std::fprintf(stderr, "worker case %d failed with %u threads\n",
                             static_cast<int>(mode), threads);
                return false;
            }
        }
        if (!exercise(Case::Gap, threads, 4)) return false;
        if (!exercise(Case::Independent, threads, 131)) return false;
    }
    return true;
} catch (const std::exception& error) {
    std::fprintf(stderr, "worker test: %s\n", error.what());
    return false;
}
}  // namespace

int main() try {
    bool second = false;
    std::thread other([&] { second = matrix(); });
    const bool first = matrix();
    other.join();
    return first && second ? 0 : 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "concurrent Contexts: %s\n", error.what());
    return 1;
}
