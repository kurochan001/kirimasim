// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include "kirimasim/kernel/sim.h"

#include <array>
#include <memory>
#include <semaphore>
#include <thread>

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
    void prepare(const std::vector<DirtyMember>& dirty);
    bool commit(ProcessId id, ResumeFn body);
    void discard() noexcept;
    bool evaluateFused(const kirima_fusion_body& body, kirima_fusion_batch& view);

private:
    // Bound scratch space independent of both the input size and the CLI
    // limit. Larger groups continue with another window of the same heap.
    static constexpr std::size_t kWindow = 64;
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
    struct Worker {
        std::binary_semaphore start{0}, finished{0};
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
        std::array<kirima_fusion_step, kWindow> noEdges{};
        std::array<std::uint64_t, kWindow> conflicts{};
        std::array<std::uint32_t, kWindow> outputs{};
        std::uint64_t eligible = 0;
    };
    std::unique_ptr<Fused> fused_;
    void bindFused();
    void dispatch(std::size_t count);
    static bool conflict(const IndependentMember& a, const IndependentMember& b);
    Scheduler& owner_;
    std::vector<IndependentMember> members_;
    std::vector<const IndependentMember*> byProcess_;
    bool (*ready_)(void*);
    void* host_;
    kirima_kernel_api api_{};
    std::array<Task, kWindow> tasks_;
    std::unique_ptr<Worker[]> workers_;
    std::size_t created_ = 0, participants_ = 0, next_ = 0, count_ = 0;
    void snapshot(Task& task) const;
    bool allowed() const;
    bool current(const DirtyMember& entry) const;
    bool append(const DirtyMember& entry);
    void evaluate(std::size_t rank) noexcept;
};
}  // namespace kirimasim::kernel
