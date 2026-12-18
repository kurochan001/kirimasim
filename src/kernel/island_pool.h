// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "kirimasim/kernel/sim.h"

#include <array>
#include <atomic>
#include <memory>
#include <semaphore>
#include <thread>
#include <vector>

namespace kirimasim::kernel {

// A speculative group never crosses an Active entry. Only the owner examines
// the scheduler and store. Workers get private values and a recording ABI.
class Scheduler::IslandPool {
public:
    IslandPool(Scheduler& owner, std::vector<IndependentMember> members, bool (*ready)(void*),
               void* host);
    ~IslandPool();
    IslandPool(const IslandPool&) = delete;
    IslandPool& operator=(const IslandPool&) = delete;
    bool start(std::uint32_t threads);
    bool beginBatch(std::uint32_t island);
    void prepare(std::span<const DirtyMember> dirty, bool ordered);
    bool commit(ProcessId id, ResumeFn body);
    void discard() noexcept;
    bool evaluateFused(const kirima_fusion_body& body, kirima_fusion_batch& view);

private:
    // Bound scratch space independent of both the input size and the CLI
    // limit. Larger groups continue with another window of the same heap.
    static constexpr std::size_t kWindow = 256;
    // The generated fusion ABI still uses a 64-bit ready mask.
    static constexpr std::size_t kFused = 64;
    static constexpr std::size_t kContinuous = 16;
    static constexpr std::size_t kLaneWork = 256;
    // Each island samples independently, in simulation order. A run of
    // unproductive searches backs off for a bounded number of Active entries.
    struct History {
        unsigned misses = 0, skip = 0;
        bool sampled = false;
        bool enter();
        bool admit(bool qualified, std::size_t work);
    };
    struct Plan {
        std::size_t members = 0, minimum = kContinuous, work = 0;
        History history;
    };
    struct Binding {
        const IndependentMember* member = nullptr;
        std::uint32_t group = 0;
    };
    using Value = std::array<std::uint64_t, 2>;
    struct Task {
        const IndependentMember* member = nullptr;
        DirtyMember entry{};
        ResumeFn body = nullptr;
        std::vector<Value> inputs;
        Value output{}, invalidRead{};
        std::uint32_t lsb = 0, width = 0;
        bool four = false, recorded = false, failed = false;
        void record(bool nba, std::uint32_t slot, std::uint32_t elem, std::uint32_t offset,
                    std::uint32_t bits, const std::uint64_t* value) noexcept;
        void evaluate(const kirima_kernel_api& api) noexcept;
    };
    struct alignas(64) Worker {
        std::binary_semaphore start{0};
        std::thread thread;
        bool stop = false;
    };
    struct Lane {
        std::vector<std::uint64_t> words;
        kirima_fusion_batch batch{};
    };
    // Each lane sees only a compact snapshot of the validated slots.
    // The calling thread alone propagates changes to dependent members.
    struct Fused {
        const kirima_fusion_body* active = nullptr;
        std::vector<Lane> lanes;
        std::vector<std::uint64_t> offsets;
        std::array<kirima_fusion_step, kFused> noEdges{};
        std::array<std::uint64_t, kFused> conflicts{};
        std::array<std::uint32_t, kFused> outputs{};
        std::uint64_t eligible = 0;
        History history;
    };
    std::unique_ptr<Fused> fused_;
    void bindFused();
    static std::size_t lanes(std::size_t count, std::size_t work);
    void dispatch(std::size_t count, std::size_t participants);
    static bool conflict(const IndependentMember& a, const IndependentMember& b);
    Scheduler& owner_;
    std::vector<IndependentMember> members_;
    std::vector<Binding> byProcess_;
    std::vector<Plan> plans_;
    Plan* plan_ = nullptr;
    bool (*ready_)(void*);
    void* host_;
    kirima_kernel_api api_{};
    std::array<Task, kWindow> tasks_;
    // Keep the size with the allocation. Some libc++ versions misread
    // the array cookie of over-aligned types in unique_ptr<T[]>::operator[].
    std::vector<Worker> workers_;
    std::atomic<std::size_t> remaining_{0};
    std::binary_semaphore finished_{0};
    bool oneGroup_ = false;
    std::size_t created_ = 0, participants_ = 0, next_ = 0, count_ = 0;
    void snapshot(Task& task) const;
    bool allowed() const;
    bool current(const DirtyMember& entry) const;
    bool append(const DirtyMember& entry);
    void evaluate(std::size_t rank) noexcept;
};
}  // namespace kirimasim::kernel
