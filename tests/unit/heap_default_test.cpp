// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The default for missing keys that an associative array holds (7.8.6, 7.9.9,
// 7.9.11; SIR_SPEC 4.3). The cells of these arrays have a key word and an
// element word, as the VM lays them out.
#include "kirimasim/kernel/heap.h"

#include <array>
#include <cstdint>
#include <optional>

#include <gtest/gtest.h>

namespace {
using namespace kirimasim::kernel;

/// Arrays of integers, arrays of those arrays, and a class with one field of each.
struct Maps {
    Heap h;
    HeapTypeId inner, outer;

    Maps() {
        inner = add({{{~std::uint64_t{0}, false, {0, 0}, kNone},
                      {~std::uint64_t{0}, false, {0, 0}, kNone}}});
        outer = add({{{~std::uint64_t{0}, false, {0, 0}, kNone},
                      {~std::uint64_t{0}, false, {0, 0}, inner}}});
    }
    HeapTypeId add(std::array<HeapWord, 2> words) {
        const auto layout = h.addLayout(words);
        EXPECT_TRUE(layout);
        const auto type = h.addType({ContainerKind::Queue, layout.value, 0});
        EXPECT_TRUE(type);
        return type.value;
    }
    static std::array<W4, 2> cell(std::uint64_t key, std::uint64_t value) {
        return {{{key, 0}, {value, 0}}};
    }
    /// The value of a pattern with one entry, and a default if there is one.
    ContainerToken pattern(HeapTypeId type, std::uint64_t key, std::uint64_t value,
                           std::optional<std::uint64_t> fallback) {
        ContainerToken made;
        EXPECT_TRUE(h.push(type, made, false, cell(key, value)));
        if (fallback) {
            EXPECT_TRUE(h.setDefault(type, made, cell(0, *fallback)));
        } else {
            EXPECT_TRUE(h.setDefault(type, made, {}));
        }
        return made;
    }
    /// What a missing key gives: the default of the array, or none.
    std::optional<std::uint64_t> missing(HeapTypeId type, ContainerToken value) {
        std::array<W4, 2> out{};
        const auto own = h.missing(type, value, out);
        EXPECT_TRUE(own);
        if (!own.value) {
            EXPECT_EQ(out[1].a, 0U);
            return std::nullopt;
        }
        return out[1].a;
    }
    std::uint64_t entry(HeapTypeId type, ContainerToken value, std::int64_t at = 0) {
        std::array<W4, 2> out{};
        EXPECT_TRUE(h.read(type, value, at, out));
        return out[1].a;
    }
    std::uint64_t size(HeapTypeId type, ContainerToken value) {
        const auto n = h.size(type, value);
        EXPECT_TRUE(n);
        return n.value;
    }
    ContainerToken assign(HeapTypeId type, ContainerToken current, ContainerToken source) {
        const auto made = h.assigned(type, current, source);
        EXPECT_TRUE(made);
        return made.value;
    }
};

using Default = std::optional<std::uint64_t>;

// The value of a pattern replaces the default, any other array leaves it.
TEST(HeapDefault, OnlyAPatternChangesTheDefaultOfTheVariable) {
    for (const Default before : {Default{}, Default{3}})
        for (const Default given : {Default{}, Default{8}})
            for (const bool pattern : {false, true}) {
                SCOPED_TRACE(::testing::Message()
                             << before.value_or(0) << '/' << given.value_or(0) << '/' << pattern);
                Maps m;
                const auto old = m.assign(m.inner, {}, m.pattern(m.inner, 1, 10, before));
                auto source = m.pattern(m.inner, 2, 20, given);
                // Once in a variable, the value is an array like any other.
                if (!pattern) source = m.assign(m.inner, {}, source);
                EXPECT_EQ(m.missing(m.inner, source), given);
                const auto now = m.assign(m.inner, old, source);
                EXPECT_EQ(m.missing(m.inner, now), pattern ? given : before);
                EXPECT_EQ(m.size(m.inner, now), 1U);
                EXPECT_EQ(m.entry(m.inner, now), 20U);
                // A new variable has only what a pattern gives it.
                const auto fresh = m.h.copy(m.inner, source);
                ASSERT_TRUE(fresh);
                EXPECT_EQ(m.missing(m.inner, fresh.value), pattern ? given : Default{});
                // A snapshot is still what its source was.
                const auto saved = m.h.snapshot(source);
                ASSERT_TRUE(saved);
                EXPECT_EQ(m.missing(m.inner, m.assign(m.inner, old, saved.value)),
                          pattern ? given : before);
            }
}

TEST(HeapDefault, AnEmptyArrayHoldsAndKeepsADefault) {
    Maps m;
    ContainerToken made;
    ASSERT_TRUE(m.h.setDefault(m.inner, made, Maps::cell(0, 5)));
    EXPECT_NE(made.bits, 0U);
    EXPECT_EQ(m.size(m.inner, made), 0U);
    auto array = m.assign(m.inner, {}, made);
    EXPECT_EQ(m.missing(m.inner, array), Default{5});
    // The assignment of an empty array, and the removal of all entries.
    array = m.assign(m.inner, array, {});
    EXPECT_EQ(m.missing(m.inner, array), Default{5});
    ASSERT_TRUE(m.h.push(m.inner, array, false, Maps::cell(1, 2)));
    ASSERT_TRUE(m.h.clear(m.inner, array));
    EXPECT_EQ(m.size(m.inner, array), 0U);
    EXPECT_EQ(m.missing(m.inner, array), Default{5});
    // Cleared, the value of a pattern is no longer one.
    auto pattern = m.pattern(m.inner, 1, 2, 9);
    ASSERT_TRUE(m.h.clear(m.inner, pattern));
    EXPECT_EQ(m.missing(m.inner, m.assign(m.inner, array, pattern)), Default{5});
    // Without a default an empty array needs no container.
    ASSERT_TRUE(m.h.clear(m.inner, made = m.pattern(m.inner, 1, 2, std::nullopt)));
    EXPECT_EQ(made.bits, 0U);
}

TEST(HeapDefault, ElementsAreCopiedWithTheirDefaultsAndKeepThemWhenWritten) {
    Maps m;
    const auto inside = m.pattern(m.inner, 1, 10, 11);
    const auto outer = m.assign(m.outer, {}, m.pattern(m.outer, 7, inside.bits, std::nullopt));
    EXPECT_EQ(m.missing(m.inner, {m.entry(m.outer, outer)}), Default{11});
    // The array around it is copied: its element comes along as it is.
    auto other = m.assign(m.outer, {}, outer);
    const ContainerToken element{m.entry(m.outer, other)};
    EXPECT_NE(element.bits, m.entry(m.outer, outer));
    EXPECT_EQ(m.missing(m.inner, element), Default{11});
    // The element is assigned: the rule of a variable.
    const auto plain = m.assign(m.inner, {}, m.pattern(m.inner, 3, 30, 33));
    ASSERT_TRUE(m.h.write(m.outer, other, 0, Maps::cell(7, plain.bits)));
    EXPECT_EQ(m.entry(m.inner, {m.entry(m.outer, other)}), 30U);
    EXPECT_EQ(m.missing(m.inner, {m.entry(m.outer, other)}), Default{11});
    const auto pattern = m.pattern(m.inner, 4, 40, 44);
    ASSERT_TRUE(m.h.write(m.outer, other, 0, Maps::cell(7, pattern.bits)));
    EXPECT_EQ(m.missing(m.inner, {m.entry(m.outer, other)}), Default{44});
    EXPECT_EQ(m.missing(m.inner, {m.entry(m.outer, outer)}), Default{11});
}

TEST(HeapDefault, ANewEntryBeginsWithTheArraysOfTheDefault) {
    Maps m;
    const auto fallback = m.pattern(m.inner, 1, 10, 12);
    ContainerToken made;
    ASSERT_TRUE(m.h.setDefault(m.outer, made, Maps::cell(0, fallback.bits)));
    auto array = m.assign(m.outer, {}, made);
    std::array<W4, 2> cell{};
    ASSERT_TRUE(m.h.missing(m.outer, array, cell));
    cell[0] = {6, 0};
    ASSERT_TRUE(m.h.insert(m.outer, array, 0, cell));
    const ContainerToken entry{m.entry(m.outer, array)};
    EXPECT_NE(entry.bits, cell[1].a);
    EXPECT_EQ(m.entry(m.inner, entry), 10U);
    EXPECT_EQ(m.missing(m.inner, entry), Default{12});
}

TEST(HeapDefault, CollectionKeepsTheDefaultAndWhatItHolds) {
    Maps m;
    const auto inside = m.pattern(m.inner, 1, 10, 12);
    ContainerToken made;
    ASSERT_TRUE(m.h.setDefault(m.outer, made, Maps::cell(0, inside.bits)));
    const auto array = m.assign(m.outer, {}, made);
    const std::array<HeapRoot, 1> roots{{HeapRoot::container(array)}};
    ASSERT_TRUE(m.h.collect(roots));
    EXPECT_FALSE(m.h.size(m.inner, inside));
    const ContainerToken held{m.missing(m.outer, array).value_or(0)};
    ASSERT_NE(held.bits, 0U);
    EXPECT_EQ(m.entry(m.inner, held), 10U);
    EXPECT_EQ(m.missing(m.inner, held), Default{12});
    const auto reached = m.h.reaches(roots, HeapRoot::container(held));
    ASSERT_TRUE(reached);
    EXPECT_TRUE(reached.value);
    ASSERT_TRUE(m.h.collect({}));
    EXPECT_FALSE(m.h.size(m.inner, held));
}

TEST(HeapDefault, InvalidValuesAreRejected) {
    Maps m;
    auto array = m.pattern(m.inner, 1, 10, 11);
    std::array<W4, 2> out{};
    EXPECT_FALSE(m.h.assigned(m.inner, {99}, array));
    EXPECT_FALSE(m.h.setDefault(m.outer, array, {}));
    EXPECT_FALSE(m.h.missing(m.outer, array, out));
    EXPECT_FALSE(m.h.setDefault(m.inner, array, std::span<const W4>(out).first(1)));
    EXPECT_EQ(m.missing(m.inner, array), Default{11});
}
}  // namespace
