// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lists whose cost for one more entry does not grow with their length.

#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <type_traits>
#include <utility>
#include <vector>

namespace kirimasim::kernel {

/// Makes room for `count` more entries, so that adding them allocates
/// nothing. A call of reserve() with just the size that is needed would move
/// all the entries at every call; this one makes the list longer by half.
template <class List> void reserveMore(List& list, std::size_t count = 1) {
    if (list.capacity() - list.size() < count)
        list.reserve(list.size() + std::max(count, list.size() / 2));
}

/// Entries in order, side by side. An entry comes in or goes out at either
/// end in amortized constant time; elsewhere the shorter side makes the room
/// or closes the gap.
template <class T> class EntryRun {
    static_assert(std::is_trivially_copyable_v<T>);

public:
    explicit EntryRun(std::pmr::memory_resource* memory) : entries_(memory) {}

    [[nodiscard]] std::size_t size() const noexcept { return entries_.size() - head_; }
    [[nodiscard]] bool empty() const noexcept { return size() == 0; }
    [[nodiscard]] const T* begin() const noexcept { return entries_.data() + head_; }
    [[nodiscard]] const T* end() const noexcept { return entries_.data() + entries_.size(); }
    [[nodiscard]] const T& operator[](std::size_t at) const noexcept { return begin()[at]; }
    [[nodiscard]] const T& front() const noexcept { return *begin(); }
    [[nodiscard]] const T& back() const noexcept { return entries_.back(); }

    /// Room for `count` entries in all, for a list that is filled at once.
    void reserve(std::size_t count) { entries_.reserve(head_ + count); }

    /// With a list of the same memory.
    void swap(EntryRun& other) noexcept {
        entries_.swap(other.entries_);
        std::swap(head_, other.head_);
    }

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

/// A place in a list, and whether the entry there is the one looked for.
struct EntryPlace {
    std::size_t at = 0;
    bool exact = false;
};
/// Looks for an entry among those that `order` sorts: it is negative for an
/// entry before the one looked for, 0 for that one and positive after it.
/// Without it, the place is the one where it would be.
template <class T, class Order>
EntryPlace findEntry(const T* entries, std::size_t count, Order& order) {
    std::size_t low = 0, high = count;
    while (low < high) {
        const std::size_t mid = low + (high - low) / 2;
        const int found = order(entries[mid]);
        if (found == 0) return {mid, true};
        if (found < 0)
            low = mid + 1;
        else
            high = mid;
    }
    return {low, false};
}

/// Entries in order, in blocks of up to kBlock. An entry that comes in or goes
/// out moves at most half of a block, and one number for each block on the
/// shorter side. A place is found by a search among the blocks.
template <class T, std::size_t kBlock> class EntryBlocks {
    static_assert(kBlock >= 4 && kBlock % 4 == 0);

public:
    /// The entries of a run, in blocks that are half full.
    EntryBlocks(const EntryRun<T>& run, std::pmr::memory_resource* memory)
        : blocks_(memory), ends_(memory) {
        constexpr std::size_t kEach = kBlock / 2;
        blocks_.reserve(run.size() / kEach + 2);
        ends_.reserve(run.size() / kEach + 2);
        for (std::size_t at = 0; at < run.size(); at += kEach) {
            Block& block = blocks_.emplace_back(memory);
            block.count = std::min(kEach, run.size() - at);
            std::copy_n(run.begin() + at, block.count, block.entries.data());
            ends_.push_back(start_ + at + block.count);
        }
    }

    [[nodiscard]] std::size_t size() const noexcept { return ends_.back() - start_; }
    [[nodiscard]] const T& operator[](std::size_t at) const noexcept {
        const std::size_t block = blockOf(at);
        return blocks_[block].begin()[at - firstOf(block)];
    }
    /// How many blocks there are, and the entries of one of them.
    [[nodiscard]] std::size_t blocks() const noexcept { return blocks_.size(); }
    [[nodiscard]] const T* begin(std::size_t block) const noexcept {
        return blocks_[block].begin();
    }
    [[nodiscard]] const T* end(std::size_t block) const noexcept { return blocks_[block].end(); }

    template <class Order> [[nodiscard]] EntryPlace find(Order& order) const {
        // The last block whose first entry is not after the one looked for.
        std::size_t low = 0, high = blocks_.size();
        while (low < high) {
            const std::size_t mid = low + (high - low) / 2;
            const int found = order(*blocks_[mid].begin());
            if (found == 0) return {firstOf(mid), true};
            if (found < 0)
                low = mid + 1;
            else
                high = mid;
        }
        if (low == 0) return {};
        const Block& block = blocks_[low - 1];
        EntryPlace place = findEntry(block.begin(), block.count, order);
        place.at += firstOf(low - 1);
        return place;
    }

    /// When the memory runs out it throws and the entries stay as they were.
    void insert(std::size_t at, T value) {
        std::size_t block = at == 0 ? 0 : blockOf(at - 1);
        if (blocks_[block].count == kBlock) {
            // Half of a full block goes into a new one. At an end the full
            // one stays as it is, and the entries that follow go into the new.
            const std::size_t in = at - firstOf(block);
            const bool last = in == kBlock && block + 1 == blocks_.size();
            const std::size_t keep = in == 0 ? 0 : last ? kBlock : kBlock / 2;
            addBlock(block, keep);
            if (in > keep || last) ++block;
        }
        blocks_[block].insert(at - firstOf(block), value);
        noteCount(block, true);
    }

    /// Not for the only entry.
    void erase(std::size_t at) noexcept {
        std::size_t block = blockOf(at);
        blocks_[block].erase(at - firstOf(block));
        noteCount(block, false);
        if (blocks_[block].count == 0) {
            dropBlock(block);
            return;
        }
        if (blocks_[block].count >= kBlock / 4 || blocks_.size() == 1) return;
        // A block with few entries joins the next one, the last one the one before.
        if (block + 1 == blocks_.size()) --block;
        if (blocks_[block].count + blocks_[block + 1].count > kBlock / 2) return;
        blocks_[block].append(blocks_[block + 1]);
        ends_[block] = ends_[block + 1];
        dropBlock(block + 1);
    }

    /// Keeps the first `count` entries, at least one.
    void truncate(std::size_t count) noexcept {
        const std::size_t block = blockOf(count - 1);
        while (blocks_.size() > block + 1)
            dropBlock(blocks_.size() - 1);
        blocks_[block].count = count - firstOf(block);
        ends_[block] = start_ + count;
    }

private:
    /// Up to kBlock entries, side by side somewhere in its memory.
    struct Block {
        explicit Block(std::pmr::memory_resource* memory) : entries(kBlock, T{}, memory) {}
        // The blocks of a list have one memory, so one takes the place of
        // another by a swap, which allocates nothing.
        Block(Block&&) noexcept = default;
        Block& operator=(Block&& other) noexcept {
            entries.swap(other.entries);
            first = other.first;
            count = other.count;
            return *this;
        }
        [[nodiscard]] const T* begin() const noexcept { return entries.data() + first; }
        [[nodiscard]] const T* end() const noexcept { return begin() + count; }

        void insert(std::size_t at, T value) noexcept {
            T* const from = entries.data() + first;
            if (first > 0 && (at < count - at || first + count == kBlock)) {
                std::copy(from, from + at, from - 1);
                --first;
            } else {
                std::copy_backward(from + at, from + count, from + count + 1);
            }
            entries[first + at] = value;
            ++count;
        }
        void erase(std::size_t at) noexcept {
            T* const from = entries.data() + first;
            if (at < count - 1 - at) {
                std::copy_backward(from, from + at, from + at + 1);
                ++first;
            } else {
                std::copy(from + at + 1, from + count, from + at);
            }
            --count;
        }
        void append(const Block& other) noexcept {
            if (first + count + other.count > kBlock) {
                std::copy(begin(), end(), entries.data());
                first = 0;
            }
            std::copy(other.begin(), other.end(), entries.data() + first + count);
            count += other.count;
        }

        std::pmr::vector<T> entries;
        std::size_t first = 0, count = 0;
    };

    [[nodiscard]] std::size_t blockOf(std::size_t at) const noexcept {
        return static_cast<std::size_t>(std::upper_bound(ends_.begin(), ends_.end(), start_ + at) -
                                        ends_.begin());
    }
    /// The place in the list of the first entry of a block.
    [[nodiscard]] std::size_t firstOf(std::size_t block) const noexcept {
        return block == 0 ? 0 : ends_[block - 1] - start_;
    }
    /// A block has one entry more, or one less.
    void noteCount(std::size_t block, bool more) noexcept {
        const std::size_t by = more ? 1 : static_cast<std::size_t>(-1);
        if (block < ends_.size() / 2) {
            for (std::size_t i = 0; i < block; ++i)
                ends_[i] -= by;
            start_ -= by;
        } else {
            for (std::size_t i = block; i < ends_.size(); ++i)
                ends_[i] += by;
        }
    }
    /// A new block after `block` for all but its first `keep` entries. A block
    /// that keeps none has its room at the front, for others before them.
    void addBlock(std::size_t block, std::size_t keep) {
        reserveMore(blocks_);
        reserveMore(ends_);
        Block next(blocks_.get_allocator().resource());
        Block& old = blocks_[block];
        next.count = old.count - keep;
        std::copy(old.begin() + keep, old.end(), next.entries.data());
        old.count = keep;
        if (keep == 0) old.first = kBlock;
        const std::size_t end = ends_[block];
        ends_[block] = end - next.count;
        const auto after = static_cast<std::ptrdiff_t>(block + 1);
        ends_.insert(ends_.begin() + after, end);
        blocks_.insert(blocks_.begin() + after, std::move(next));
    }
    void dropBlock(std::size_t block) noexcept {
        blocks_.erase(blocks_.begin() + static_cast<std::ptrdiff_t>(block));
        ends_.erase(ends_.begin() + static_cast<std::ptrdiff_t>(block));
    }

    std::pmr::vector<Block> blocks_;      ///< Not empty, and none of them is.
    std::pmr::vector<std::size_t> ends_;  ///< Where the entries of each block end.
    /// Where the first entry begins in `ends_`: far from both ends of the
    /// range, as entries at the front count it down.
    std::size_t start_ = std::size_t{1} << (sizeof(std::size_t) * 8 - 2);
};

/// The entries of a queue or of an associative array, in order: a run, until
/// an entry in its middle would move `kMoves` others. They stand in blocks
/// from then on, as long as the list has entries.
template <class T, std::size_t kMoves = 2048, std::size_t kBlock = 1024> class EntryList {
    using Blocks = EntryBlocks<T, kBlock>;

public:
    explicit EntryList(std::pmr::memory_resource* memory)
        : run_(memory), blocks_(nullptr, Free{memory}) {}

    /// Goes over the entries in order.
    class Iterator {
    public:
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using pointer = const T*;
        using reference = const T&;
        using iterator_category = std::forward_iterator_tag;

        Iterator() = default;
        reference operator*() const noexcept { return *at_; }
        pointer operator->() const noexcept { return at_; }
        Iterator& operator++() noexcept {
            if (++at_ == end_ && blocks_ != nullptr && next_ < blocks_->blocks()) enter();
            return *this;
        }
        Iterator operator++(int) noexcept {
            Iterator old = *this;
            ++*this;
            return old;
        }
        friend bool operator==(const Iterator& a, const Iterator& b) noexcept {
            return a.at_ == b.at_ && a.next_ == b.next_;
        }

    private:
        friend class EntryList;
        void enter() noexcept {
            at_ = blocks_->begin(next_);
            end_ = blocks_->end(next_);
            ++next_;
        }
        const T* at_ = nullptr;
        const T* end_ = nullptr;
        const Blocks* blocks_ = nullptr;
        std::size_t next_ = 0;  ///< The block after the one of `at_`.
    };

    [[nodiscard]] std::size_t size() const noexcept {
        return blocks_ ? blocks_->size() : run_.size();
    }
    [[nodiscard]] bool empty() const noexcept { return size() == 0; }
    [[nodiscard]] Iterator begin() const noexcept {
        Iterator it;
        it.blocks_ = blocks_.get();
        if (blocks_) {
            it.enter();
        } else {
            it.at_ = run_.begin();
            it.end_ = run_.end();
        }
        return it;
    }
    [[nodiscard]] Iterator end() const noexcept {
        Iterator it;
        it.next_ = blocks_ ? blocks_->blocks() : 0;
        it.at_ = blocks_ ? blocks_->end(it.next_ - 1) : run_.end();
        return it;
    }
    [[nodiscard]] const T& operator[](std::size_t at) const noexcept {
        return blocks_ ? (*blocks_)[at] : run_[at];
    }
    [[nodiscard]] const T& front() const noexcept { return *begin(); }
    [[nodiscard]] const T& back() const noexcept { return (*this)[size() - 1]; }
    /// See findEntry().
    template <class Order> [[nodiscard]] EntryPlace find(Order&& order) const {
        return blocks_ ? blocks_->find(order) : findEntry(run_.begin(), run_.size(), order);
    }

    /// Room for `count` entries in all, for a list that is filled at once.
    void reserve(std::size_t count) {
        if (!blocks_) run_.reserve(count);
    }

    void push_back(T value) { insert(size(), value); }

    /// Puts `value` before the entry `at`, or at the end. When the memory
    /// runs out it throws and the list stays as it was.
    void insert(std::size_t at, T value) {
        if (!blocks_ && std::min(at, run_.size() - at) >= kMoves) split();
        if (blocks_)
            blocks_->insert(at, value);
        else
            run_.insert(at, value);
    }

    void erase(std::size_t at) noexcept {
        if (!blocks_ && std::min(at, run_.size() - 1 - at) >= kMoves) split();
        if (!blocks_)
            run_.erase(at);
        else if (blocks_->size() == 1)
            blocks_.reset();
        else
            blocks_->erase(at);
    }

    /// Keeps the first `count` entries.
    void truncate(std::size_t count) noexcept {
        if (count >= size()) return;
        if (!blocks_)
            run_.truncate(count);
        else if (count == 0)
            blocks_.reset();
        else
            blocks_->truncate(count);
    }

private:
    struct Free {
        std::pmr::memory_resource* memory;
        void operator()(Blocks* blocks) const noexcept {
            std::pmr::polymorphic_allocator<>(memory).delete_object(blocks);
        }
    };
    /// The run stays when there is no memory for the blocks: it does the same.
    void split() noexcept {
        auto* const memory = blocks_.get_deleter().memory;
        try {
            blocks_.reset(
                std::pmr::polymorphic_allocator<>(memory).new_object<Blocks>(run_, memory));
            EntryRun<T>(memory).swap(run_);
        } catch (...) {
            blocks_.reset();
        }
    }

    EntryRun<T> run_;  ///< The entries, while there are no blocks.
    std::unique_ptr<Blocks, Free> blocks_;
};

}  // namespace kirimasim::kernel
