// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The queues of the stochastic analysis tasks $q_initialize, $q_add,
// $q_remove, $q_full and $q_exam (IEEE 1800-2023 20.15; SYSTEM_TASKS.md 17).
//
// This header is part of the kernel's public interface and must stay
// compilable as C++20.

#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <optional>

namespace kirimasim::kernel {

/// The status codes of Table 20-11.
enum class QueueStatus : std::uint8_t {
    Ok,
    Full,
    Undefined,
    Empty,
    BadType,
    BadLength,
    Duplicate,
    NoMemory
};

/// A 32-bit integer of four states, as the tasks get and give them.
struct QueueWord {
    std::uint32_t a = 0, b = 0;
    static constexpr QueueWord unknown() { return {~std::uint32_t{0}, ~std::uint32_t{0}}; }
    /// The number it is, unless a bit is x or z.
    [[nodiscard]] std::optional<std::int32_t> number() const {
        if (b != 0) return std::nullopt;
        return static_cast<std::int32_t>(a);
    }
    bool operator==(const QueueWord&) const = default;
};

/// The queues of one simulation. Times are in ticks of the design's
/// precision.
class JobQueues {
public:
    QueueStatus create(QueueWord id, QueueWord type, QueueWord length) noexcept;
    QueueStatus add(QueueWord id, QueueWord job, QueueWord inform, std::uint64_t now) noexcept;
    /// `job` and `inform` get x unless an entry is given.
    QueueStatus remove(QueueWord id, QueueWord& job, QueueWord& inform, std::uint64_t now) noexcept;
    QueueStatus full(QueueWord id, bool& answer) const noexcept;
    /// The value of a statistic of Table 20-10, times in units of `unit`
    /// ticks and rounded to the nearest; x for one that has no value yet
    /// and for an unknown code.
    QueueStatus exam(QueueWord id, QueueWord code, std::uint64_t unit, std::uint64_t now,
                     QueueWord& value) const noexcept;

private:
    struct Job {
        QueueWord job, inform;
        std::uint64_t added = 0;
    };
    struct Queue {
        bool lastFirst = false;
        std::uint32_t length = 0;
        std::deque<Job> jobs;  ///< In the order of their arrival.
        std::uint32_t longest = 0;
        std::uint64_t arrivals = 0, first = 0, last = 0;
        std::uint64_t removed = 0, shortestWait = 0;
        double waited = 0;  ///< The ticks that the removed jobs waited.
    };
    /// The queue of `id` in `queues`, or null.
    template <typename Queues>
    [[nodiscard]] static auto* find(Queues& queues, QueueWord id) noexcept {
        const auto number = id.number();
        const auto at = number ? queues.find(*number) : queues.end();
        return at == queues.end() ? nullptr : &at->second;
    }
    std::map<std::int32_t, Queue> queues_;
};

}  // namespace kirimasim::kernel
