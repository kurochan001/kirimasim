// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lists whose cost for one more entry does not grow with their length.

#pragma once

#include <algorithm>
#include <cstddef>
#include <memory_resource>
#include <type_traits>
#include <vector>

namespace kirimasim::kernel {

/// Makes room for `count` more entries, so that adding them allocates
/// nothing. A call of reserve() with just the size that is needed would move
/// all the entries at every call; this one makes the list longer by half.
template <class List> void reserveMore(List& list, std::size_t count = 1) {
    if (list.capacity() - list.size() < count)
        list.reserve(list.size() + std::max(count, list.size() / 2));
}

/// The entries of a queue or of an associative array, in order. An entry
/// comes in or goes out at either end in amortized constant time; elsewhere
/// the shorter side makes the room or closes the gap.
template <class T> class EntryList {
    static_assert(std::is_trivially_copyable_v<T>);

public:
    explicit EntryList(std::pmr::memory_resource* memory) : entries_(memory) {}

    [[nodiscard]] std::size_t size() const noexcept { return entries_.size() - head_; }
    [[nodiscard]] bool empty() const noexcept { return size() == 0; }
    [[nodiscard]] const T* begin() const noexcept { return entries_.data() + head_; }
    [[nodiscard]] const T* end() const noexcept { return entries_.data() + entries_.size(); }
    [[nodiscard]] const T& operator[](std::size_t at) const noexcept { return begin()[at]; }
    [[nodiscard]] const T& front() const noexcept { return *begin(); }
    [[nodiscard]] const T& back() const noexcept { return entries_.back(); }

    /// Room for `count` entries in all, for a list that is filled at once.
    void reserve(std::size_t count) { entries_.reserve(head_ + count); }

    void push_back(T value) { insert(size(), value); }

    /// Puts `value` before the entry `at`, or at the end. When the memory
    /// runs out it throws and the list stays as it was.
    void insert(std::size_t at, T value) {
        const std::size_t count = size();
        if (at < count - at) {
            if (head_ == 0) {
                const std::size_t gap = count / 2 + 1;
                reserveMore(entries_, gap);
                entries_.insert(entries_.begin(), gap, T{});
                head_ = gap;
            }
            T* const first = entries_.data() + head_;
            std::copy(first, first + at, first - 1);
            --head_;
            entries_[head_ + at] = value;
            return;
        }
        // A list that only gives at its front what it takes at its end uses
        // the room at the front again once half of the entries fit there.
        if (entries_.size() == entries_.capacity() && head_ > count / 2) closeFront();
        reserveMore(entries_);
        entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(head_ + at), value);
    }

    void erase(std::size_t at) noexcept {
        const std::size_t count = size();
        if (at < count - 1 - at) {
            T* const first = entries_.data() + head_;
            std::copy_backward(first, first + at, first + at + 1);
            ++head_;
        } else {
            entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(head_ + at));
        }
        if (empty()) {
            entries_.clear();
            head_ = 0;
        }
    }

    /// Keeps the first `count` entries.
    void truncate(std::size_t count) noexcept {
        if (count >= size()) return;
        while (size() > count)
            entries_.pop_back();
        if (count == 0) closeFront();
    }

private:
    void closeFront() noexcept {
        entries_.erase(entries_.begin(), entries_.begin() + static_cast<std::ptrdiff_t>(head_));
        head_ = 0;
    }

    std::pmr::vector<T> entries_;  ///< The unused room at the front, then the entries.
    std::size_t head_ = 0;         ///< How many entries that room has.
};

}  // namespace kirimasim::kernel
