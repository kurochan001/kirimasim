// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/job_queues.h"

#include <algorithm>
#include <new>
#include <stdexcept>

namespace kirimasim::kernel {

QueueStatus JobQueues::create(QueueWord id, QueueWord type, QueueWord length) noexcept {
    const auto number = id.number();
    if (!number) return QueueStatus::Undefined;
    const auto kind = type.number();
    if (kind != 1 && kind != 2) return QueueStatus::BadType;
    const auto most = length.number();
    if (!most || *most <= 0) return QueueStatus::BadLength;
    if (queues_.contains(*number)) return QueueStatus::Duplicate;
    try {
        auto& made = queues_[*number];
        made.lastFirst = kind == 2;
        made.length = static_cast<std::uint32_t>(*most);
    } catch (const std::bad_alloc&) {
        return QueueStatus::NoMemory;
    }
    return QueueStatus::Ok;
}

QueueStatus JobQueues::add(QueueWord id, QueueWord job, QueueWord inform,
                           std::uint64_t now) noexcept {
    auto* queue = find(queues_, id);
    if (queue == nullptr) return QueueStatus::Undefined;
    if (queue->jobs.size() >= queue->length) return QueueStatus::Full;
    try {
        queue->jobs.push_back({job, inform, now});
    } catch (const std::bad_alloc&) {
        return QueueStatus::NoMemory;
    } catch (const std::length_error&) {
        return QueueStatus::NoMemory;
    }
    if (queue->arrivals++ == 0) queue->first = now;
    queue->last = now;
    queue->longest = std::max(queue->longest, static_cast<std::uint32_t>(queue->jobs.size()));
    return QueueStatus::Ok;
}

QueueStatus JobQueues::remove(QueueWord id, QueueWord& job, QueueWord& inform,
                              std::uint64_t now) noexcept {
    job = inform = QueueWord::unknown();
    auto* queue = find(queues_, id);
    if (queue == nullptr) return QueueStatus::Undefined;
    if (queue->jobs.empty()) return QueueStatus::Empty;
    const auto entry = queue->lastFirst ? queue->jobs.back() : queue->jobs.front();
    if (queue->lastFirst)
        queue->jobs.pop_back();
    else
        queue->jobs.pop_front();
    const auto wait = now - entry.added;
    queue->shortestWait = queue->removed++ == 0 ? wait : std::min(queue->shortestWait, wait);
    queue->waited += static_cast<double>(wait);
    job = entry.job;
    inform = entry.inform;
    return QueueStatus::Ok;
}

QueueStatus JobQueues::full(QueueWord id, bool& answer) const noexcept {
    answer = false;
    const auto* queue = find(queues_, id);
    if (queue == nullptr) return QueueStatus::Undefined;
    answer = queue->jobs.size() >= queue->length;
    return QueueStatus::Ok;
}

QueueStatus JobQueues::exam(QueueWord id, QueueWord code, std::uint64_t unit, std::uint64_t now,
                            QueueWord& value) const noexcept {
    value = QueueWord::unknown();
    const auto* queue = find(queues_, id);
    if (queue == nullptr) return QueueStatus::Undefined;
    const auto count = [&](std::uint64_t n) { value = {static_cast<std::uint32_t>(n), 0}; };
    // `ticks` for each of `among`, in the caller's units.
    const auto time = [&](double ticks, std::uint64_t among) {
        const double units = ticks / (static_cast<double>(among) * static_cast<double>(unit));
        count(static_cast<std::uint64_t>(std::min(units + 0.5, 0x1p63)));
    };
    switch (code.number().value_or(0)) {
        case 1: count(queue->jobs.size()); break;
        case 2:
            if (queue->arrivals > 1)
                time(static_cast<double>(queue->last - queue->first), queue->arrivals - 1);
            break;
        case 3: count(queue->longest); break;
        case 4:
            if (queue->removed != 0) time(static_cast<double>(queue->shortestWait), 1);
            break;
        case 5:
            // Jobs leave at either end, so the first has always waited longest.
            if (!queue->jobs.empty()) time(static_cast<double>(now - queue->jobs.front().added), 1);
            break;
        case 6: {
            // Of every job that has come, those in the queue up to now.
            double ticks = queue->waited;
            for (const auto& job : queue->jobs)
                ticks += static_cast<double>(now - job.added);
            if (queue->arrivals != 0) time(ticks, queue->arrivals);
            break;
        }
        default: break;
    }
    return QueueStatus::Ok;
}

}  // namespace kirimasim::kernel
