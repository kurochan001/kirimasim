// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The list behind queues and associative arrays against std::vector, and
// what one more entry costs in both and in the heap (#396).

#include "kirimasim/kernel/entry_list.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <memory_resource>
#include <random>
#include <vector>

#include "kirimasim/kernel/heap.h"

namespace {

using kirimasim::kernel::EntryBlocks;
using kirimasim::kernel::EntryList;
using kirimasim::kernel::EntryRun;
using kirimasim::kernel::reserveMore;

/// Adds up what is asked for.
class CountingMemory : public std::pmr::memory_resource {
public:
    std::uint64_t bytes = 0, calls = 0;

private:
    void* do_allocate(std::size_t size, std::size_t alignment) override {
        bytes += size;
        ++calls;
        return std::pmr::new_delete_resource()->allocate(size, alignment);
    }
    void do_deallocate(void* p, std::size_t size, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, size, alignment);
    }
    [[nodiscard]] bool do_is_equal(const memory_resource& other) const noexcept override {
        return this == &other;
    }
};

/// The list with its usual limits stays a run here; the small ones make blocks.
template <class List> void doesWhatAVectorDoes() {
    std::mt19937 random(1);  // NOLINT(bugprone-random-generator-seed)
    const auto below = [&](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    // How often of 8 an entry comes in, and which places are preferred.
    for (const unsigned in : {3U, 4U, 5U, 7U})
        for (const int place : {0, 1, 2, 3}) {
            SCOPED_TRACE(testing::Message() << "in " << in << " place " << place);
            List list(std::pmr::new_delete_resource());
            std::vector<std::uint64_t> model;
            for (std::uint64_t step = 0; step < 4000; ++step) {
                const bool adds = model.empty() || below(8) < in;
                const std::size_t places = model.size() + (adds ? 1 : 0);
                const std::size_t ends[] = {0, places - 1, below(places),
                                            below(2) ? 0 : places - 1};
                const std::size_t at = ends[place];
                if (adds) {
                    list.insert(at, step);
                    model.insert(model.begin() + static_cast<std::ptrdiff_t>(at), step);
                } else if (below(100) == 0) {
                    list.truncate(at);
                    model.resize(at);
                } else {
                    list.erase(at);
                    model.erase(model.begin() + static_cast<std::ptrdiff_t>(at));
                }
                ASSERT_EQ(list.size(), model.size());
                ASSERT_EQ(list.empty(), model.empty());
                ASSERT_TRUE(std::equal(list.begin(), list.end(), model.begin(), model.end()));
                if (model.empty()) continue;
                ASSERT_EQ(list.front(), model.front());
                ASSERT_EQ(list.back(), model.back());
                const std::size_t some = below(model.size());
                ASSERT_EQ(list[some], model[some]);
            }
        }
}

TEST(EntryList, DoesWhatAVectorDoes) { doesWhatAVectorDoes<EntryList<std::uint64_t>>(); }
TEST(EntryList, DoesWhatAVectorDoesInBlocks) {
    doesWhatAVectorDoes<EntryList<std::uint64_t, 1, 4>>();
    doesWhatAVectorDoes<EntryList<std::uint64_t, 1, 8>>();
    doesWhatAVectorDoes<EntryList<std::uint64_t, 6, 16>>();
}

TEST(EntryList, AChangeInTheMiddleMovesFewEntries) {
    constexpr std::uint64_t kEntries = 100000, kChanges = 40;
    for (const bool adds : {true, false}) {
        EntryList<std::uint64_t> list(std::pmr::new_delete_resource());
        for (std::uint64_t i = 0; i < kEntries; ++i)
            list.push_back(i);
        for (std::uint64_t k = 0; k < kChanges; ++k) {
            // By their value, as each value is there once.
            std::vector<const std::uint64_t*> places(kEntries + kChanges);
            for (const auto& entry : list)
                places[entry] = &entry;
            const std::size_t at = (k + 5) * kEntries / 50;
            if (adds)
                list.insert(at, kEntries + k);
            else
                list.erase(at);
            if (k == 0) continue;  // This one takes the run apart.
            std::size_t moved = 0;
            for (const auto& entry : list)
                if (places[entry] != nullptr && places[entry] != &entry) ++moved;
            EXPECT_LE(moved, 512U) << adds << ' ' << k;
        }
    }
}

TEST(EntryList, BlocksAreFullWhereEntriesFollowAndFewWhereTheyGo) {
    constexpr std::size_t kBlock = 16;
    auto* const memory = std::pmr::new_delete_resource();
    EntryRun<std::uint64_t> run(memory);
    run.insert(0, 0);
    for (const bool front : {false, true}) {
        EntryBlocks<std::uint64_t, kBlock> blocks(run, memory);
        for (std::uint64_t i = 1; i < 1600; ++i)
            blocks.insert(front ? 0 : blocks.size(), i);
        EXPECT_LE(blocks.blocks(), 101U) << front;
        // Two neighbours hold more than half of a block together.
        std::mt19937 random(3);  // NOLINT(bugprone-random-generator-seed)
        while (blocks.size() > 160)
            blocks.erase(random() % blocks.size());
        EXPECT_LE(blocks.blocks(), std::size_t{2} * 160 / (kBlock / 2) + 1) << front;
    }
}

template <class List> void findsWhatIsThere() {
    for (std::size_t size = 0; size < 60; ++size) {
        List list(std::pmr::new_delete_resource());
        for (std::uint64_t i = 0; i < size; ++i)
            list.insert(i / 2, 0);
        while (!list.empty())
            list.erase(list.size() / 2);  // A run again, whatever it was.
        std::vector<std::uint64_t> model;
        for (std::uint64_t i = 0; i < size; ++i) {
            // In an order that puts entries at both ends and in the middle.
            const std::uint64_t value = 2 * ((i * 37) % size) + 1;
            const auto place = list.find([&](std::uint64_t entry) {
                return entry < value ? -1 : entry > value ? 1 : 0;
            });
            const auto expected = std::lower_bound(model.begin(), model.end(), value);
            ASSERT_EQ(place.at, static_cast<std::size_t>(expected - model.begin()));
            ASSERT_EQ(place.exact, expected != model.end() && *expected == value);
            if (place.exact) continue;
            list.insert(place.at, value);
            model.insert(expected, value);
        }
        for (std::uint64_t value = 0; value <= 2 * size + 1; ++value) {
            const auto place = list.find([&](std::uint64_t entry) {
                return entry < value ? -1 : entry > value ? 1 : 0;
            });
            const auto expected = std::lower_bound(model.begin(), model.end(), value);
            ASSERT_EQ(place.at, static_cast<std::size_t>(expected - model.begin())) << value;
            ASSERT_EQ(place.exact, expected != model.end() && *expected == value) << value;
        }
    }
}
TEST(EntryList, FindsWhatIsThere) {
    findsWhatIsThere<EntryList<std::uint64_t>>();
    findsWhatIsThere<EntryList<std::uint64_t, 1, 4>>();
    findsWhatIsThere<EntryList<std::uint64_t, 3, 8>>();
}

/// Has room for some allocations only.
class LimitedMemory : public std::pmr::memory_resource {
public:
    std::uint64_t left = 0;
    std::int64_t blocks = 0;

private:
    void* do_allocate(std::size_t size, std::size_t alignment) override {
        if (left == 0) throw std::bad_alloc{};
        --left;
        ++blocks;
        return std::pmr::new_delete_resource()->allocate(size, alignment);
    }
    void do_deallocate(void* p, std::size_t size, std::size_t alignment) override {
        --blocks;
        std::pmr::new_delete_resource()->deallocate(p, size, alignment);
    }
    [[nodiscard]] bool do_is_equal(const memory_resource& other) const noexcept override {
        return this == &other;
    }
};
TEST(EntryList, StaysAsItWasWhenTheMemoryRunsOut) {
    LimitedMemory memory;
    {
        EntryList<std::uint64_t, 4, 8> list(&memory);
        std::vector<std::uint64_t> model;
        std::mt19937 random(2);  // NOLINT(bugprone-random-generator-seed)
        for (std::uint64_t step = 0; step < 3000; ++step) {
            const std::size_t at = random() % (model.size() + 1);
            // Now and then there is enough to take the run apart.
            memory.left = step % 50 == 49 ? 1000 : step % 4;
            bool added = true;
            try {
                list.insert(at, step);
            } catch (const std::bad_alloc&) {
                added = false;
            }
            if (added) model.insert(model.begin() + static_cast<std::ptrdiff_t>(at), step);
            if (step % 5 == 0 && !model.empty()) {
                // An entry goes out without any memory.
                memory.left = 0;
                const std::size_t out = random() % model.size();
                list.erase(out);
                model.erase(model.begin() + static_cast<std::ptrdiff_t>(out));
            }
            ASSERT_TRUE(std::equal(list.begin(), list.end(), model.begin(), model.end())) << step;
        }
        EXPECT_GT(model.size(), 1000U);
    }
    EXPECT_EQ(memory.blocks, 0);
}

TEST(EntryList, AllocatesInProportionToItsEntries) {
    constexpr std::uint64_t kEntries = 20000;
    for (const bool front : {false, true}) {
        CountingMemory memory;
        EntryList<std::uint64_t> list(&memory);
        for (std::uint64_t i = 0; i < kEntries; ++i)
            list.insert(front ? 0 : list.size(), i);
        EXPECT_LE(memory.bytes, 8 * kEntries * sizeof(std::uint64_t)) << front;
        EXPECT_LE(memory.calls, 64U) << front;
    }
}

TEST(EntryList, KeepsItsEntriesInPlaceWhenAnEndGoes) {
    EntryList<std::uint64_t> list(std::pmr::new_delete_resource());
    for (std::uint64_t i = 0; i < 1000; ++i)
        list.push_back(i);
    const auto* const middle = &list[500];
    for (int i = 0; i < 400; ++i) {
        list.erase(0);
        list.erase(list.size() - 1);
    }
    EXPECT_EQ(&list[100], middle);
    EXPECT_EQ(*middle, 500U);
    // The room that they left takes others.
    for (std::uint64_t i = 0; i < 300; ++i)
        list.insert(0, i);
    EXPECT_EQ(&list[400], middle);
    EXPECT_EQ(*middle, 500U);
}

TEST(EntryList, UsesTheRoomAtItsFrontAgain) {
    CountingMemory memory;
    EntryList<std::uint64_t> list(&memory);
    for (std::uint64_t i = 0; i < 1000; ++i)
        list.push_back(i);
    for (std::uint64_t i = 1000; i < 100000; ++i) {
        list.push_back(i);
        ASSERT_EQ(list.front(), i - 1000);
        list.erase(0);
    }
    EXPECT_LE(memory.bytes, 16000 * sizeof(std::uint64_t));
}

TEST(EntryList, ReserveMoreGivesTheRoomAndGrowsByHalf) {
    CountingMemory memory;
    std::pmr::vector<std::uint64_t> list(&memory);
    for (std::uint64_t i = 0; i < 20000; ++i) {
        reserveMore(list);
        const auto before = memory.calls;
        list.push_back(i);
        ASSERT_EQ(memory.calls, before);
    }
    EXPECT_LE(memory.calls, 64U);
    reserveMore(list, 100000);
    EXPECT_GE(list.capacity() - list.size(), 100000U);
}

TEST(EntryList, FillingAQueueOfTheHeapAllocatesInProportion) {
    using namespace kirimasim::kernel;
    const auto bytes = [](std::int64_t entries, bool front) {
        CountingMemory memory;
        Heap heap(&memory);
        const HeapWord word;
        const auto layout = heap.addLayout(std::span(&word, 1));
        const auto type = heap.addType({ContainerKind::Queue, layout.value});
        ContainerToken queue;
        const W4 value{1, 0};
        for (std::int64_t i = 0; i < entries; ++i)
            EXPECT_TRUE(heap.push(type.value, queue, front, std::span(&value, 1)));
        EXPECT_EQ(heap.size(type.value, queue).value, static_cast<std::uint64_t>(entries));
        return memory.bytes;
    };
    for (const bool front : {false, true})
        EXPECT_LE(bytes(16000, front), 6 * bytes(4000, front)) << front;
}

}  // namespace
