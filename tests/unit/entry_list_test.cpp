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

using kirimasim::kernel::EntryList;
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

TEST(EntryList, DoesWhatAVectorDoes) {
    std::mt19937 random(1);  // NOLINT(bugprone-random-generator-seed)
    const auto below = [&](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    // How often of 8 an entry comes in, and which places are preferred.
    for (const unsigned in : {3U, 4U, 5U, 7U})
        for (const int place : {0, 1, 2, 3}) {
            SCOPED_TRACE(testing::Message() << "in " << in << " place " << place);
            EntryList<std::uint64_t> list(std::pmr::new_delete_resource());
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
