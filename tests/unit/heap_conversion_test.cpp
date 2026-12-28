// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Value copies across equivalent nested queue types (6.22.2, 7.5, 7.10.5;
// SIR_SPEC 5.8, RUNTIME_ABI 6). These original inputs use kernel APIs only.
#include "kirimasim/kernel/heap.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory_resource>
#include <new>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

namespace {
using namespace kirimasim::kernel;

HeapLayoutId layout(Heap& h, std::span<const HeapWord> words) {
    const auto r = h.addLayout(words);
    EXPECT_TRUE(r);
    return r.value;
}
HeapTypeId type(Heap& h, ContainerKind kind, HeapLayoutId element, std::uint64_t capacity = 0) {
    const auto r = h.addType({kind, element, capacity});
    EXPECT_TRUE(r);
    return r.value;
}
HeapLayoutId nestedLayout(Heap& h, HeapTypeId child) {
    const std::array<HeapWord, 1> words{{{~std::uint64_t{0}, false, {0, 0}, child}}};
    return layout(h, words);
}
std::uint64_t length(Heap& h, HeapTypeId t, ContainerToken c) {
    const auto r = h.size(t, c);
    EXPECT_TRUE(r);
    return r.value;
}
ContainerToken child(Heap& h, HeapTypeId t, ContainerToken c, std::int64_t index) {
    std::array<W4, 1> out{};
    EXPECT_TRUE(h.read(t, c, index, out));
    EXPECT_EQ(out[0].b, 0U);
    return {out[0].a};
}
std::size_t kept(std::size_t size, std::uint64_t capacity) {
    return capacity == 0 ? size : std::min(size, static_cast<std::size_t>(capacity));
}

TEST(Heap, NestedBoundCopyMatrixPreservesValuesTypesAndIdentity) {
    for (unsigned width : {1U, 32U, 65U, 129U})
        for (bool four : {false, true})
            for (std::uint64_t sourceBound : {0U, 1U, 3U})
                for (std::uint64_t destinationBound : {0U, 1U, 3U})
                    for (auto sourceKind : {ContainerKind::DynamicArray, ContainerKind::Queue})
                        for (unsigned destination : {0U, 1U, 2U}) {
                            SCOPED_TRACE(::testing::Message()
                                         << width << '/' << four << '/' << sourceBound << '/'
                                         << destinationBound << '/' << static_cast<int>(sourceKind)
                                         << '/' << destination);
                            Heap h;
                            std::vector<HeapWord> words;
                            std::vector<W4> raw;
                            for (unsigned bit = 0; bit < width; bit += 64) {
                                const unsigned bits = std::min(64U, width - bit);
                                const std::uint64_t mask =
                                    bits == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
                                words.push_back(
                                    {mask, four, four ? W4{mask, mask} : W4{0, 0}, kNone});
                            }
                            for (unsigned element = 0; element < 3; ++element)
                                for (const auto& w : words)
                                    raw.push_back({(0xa5U + element) & w.mask,
                                                   four ? (0x12U + element) & w.mask : 0});
                            // Separate registrations exercise structural equivalence too.
                            const auto leafA = layout(h, words), leafB = layout(h, words);
                            const auto a = type(h, ContainerKind::Queue, leafA, sourceBound);
                            const auto b = type(h, ContainerKind::Queue, leafB, destinationBound);
                            const auto outerA = type(h, sourceKind, nestedLayout(h, a));
                            const auto outerB = type(h,
                                                     destination == 0 ? ContainerKind::DynamicArray
                                                                      : ContainerKind::Queue,
                                                     nestedLayout(h, b), destination == 2 ? 1 : 0);
                            const auto input = h.fromValues(a, raw);
                            ASSERT_TRUE(input);
                            const std::array<W4, 2> members{
                                {{input.value.bits, 0}, {input.value.bits, 0}}};
                            const auto original = h.fromValues(outerA, members);
                            ASSERT_TRUE(original);
                            const auto originalCell = h.cell(outerA, original.value, 0).value;
                            const auto originalChild = child(h, outerA, original.value, 0);
                            const auto copied = h.copy(outerB, original.value);
                            ASSERT_TRUE(copied) << static_cast<int>(copied.status.error);
                            const auto sourceCount = kept(3, sourceBound);
                            const auto targetCount = kept(sourceCount, destinationBound);
                            EXPECT_EQ(copied.status.warning,
                                      destination == 2 || targetCount != sourceCount
                                          ? HeapWarning::BoundExceeded
                                          : HeapWarning::None);
                            EXPECT_EQ(length(h, outerB, copied.value), destination == 2 ? 1U : 2U);
                            EXPECT_NE(copied.value, original.value);
                            EXPECT_NE(h.cell(outerB, copied.value, 0).value, originalCell);
                            const auto copiedChild = child(h, outerB, copied.value, 0);
                            EXPECT_NE(copiedChild, originalChild);
                            EXPECT_EQ(length(h, b, copiedChild), targetCount);
                            std::vector<W4> out(words.size());
                            for (std::size_t i = 0; i < targetCount; ++i) {
                                ASSERT_TRUE(
                                    h.read(b, copiedChild, static_cast<std::int64_t>(i), out));
                                for (std::size_t w = 0; w < words.size(); ++w) {
                                    EXPECT_EQ(out[w].a, raw[i * words.size() + w].a);
                                    EXPECT_EQ(out[w].b, raw[i * words.size() + w].b);
                                }
                            }
                            auto mutableOriginal = originalChild;
                            const std::vector<W4> zero(words.size(), {0, 0});
                            ASSERT_TRUE(h.write(a, mutableOriginal, 0, zero));
                            ASSERT_TRUE(h.read(b, copiedChild, 0, out));
                            EXPECT_EQ(out[0].a, raw[0].a);
                            const std::array<HeapRoot, 2> roots{
                                {HeapRoot::container(copied.value), HeapRoot::cell(originalCell)}};
                            ASSERT_TRUE(h.collect(roots));
                            EXPECT_EQ(length(h, a, originalChild), sourceCount);
                            EXPECT_EQ(length(h, b, copiedChild), targetCount);
                        }
}

TEST(Heap, NestedConversionRejectsDifferentElementShapesAndKinds) {
    Heap h;
    const std::array<HeapWord, 1> scalar{{{0xff, false, {0, 0}, kNone}}};
    const auto leaf = layout(h, scalar);
    const auto inner = type(h, ContainerKind::Queue, leaf);
    const auto outer = type(h, ContainerKind::Queue, nestedLayout(h, inner));
    const std::array<W4, 1> raw{{{7, 0}}};
    const auto first = h.fromValues(inner, raw);
    ASSERT_TRUE(first);
    const std::array<W4, 1> nested{{{first.value.bits, 0}}};
    const auto input = h.fromValues(outer, nested);
    ASSERT_TRUE(input);
    for (unsigned mismatch = 0; mismatch < 5; ++mismatch) {
        SCOPED_TRACE(mismatch);
        auto different = scalar;
        if (mismatch == 0) different[0].mask = 0xf;
        if (mismatch == 1) different[0].fourState = true;
        if (mismatch == 2) different[0].initial.a = 1;
        const auto l = layout(h, different);
        const auto t =
            type(h, mismatch == 3 ? ContainerKind::DynamicArray : ContainerKind::Queue, l);
        std::vector<HeapWord> fields{{~std::uint64_t{0}, false, {0, 0}, t}};
        if (mismatch == 4) fields.push_back({0xff, false, {0, 0}, kNone});
        const auto target = type(h, ContainerKind::Queue, layout(h, fields));
        const auto before = h.stats();
        EXPECT_EQ(h.copy(target, input.value).status.error, HeapError::InvalidHandle);
        if (mismatch < 4) {
            EXPECT_EQ(h.fromValues(target, nested).status.error, HeapError::InvalidHandle);
            ContainerToken empty;
            EXPECT_EQ(h.push(target, empty, false, nested).error, HeapError::InvalidHandle);
            EXPECT_EQ(empty.bits, 0U);
        }
        EXPECT_EQ(
            h.construct(type(h, ContainerKind::DynamicArray, layout(h, fields)), 1, input.value)
                .status.error,
            HeapError::InvalidHandle);
        EXPECT_EQ(h.stats().containers, before.containers);
        EXPECT_EQ(h.stats().cells, before.cells);
    }
}

TEST(Heap, AnArrayOfAFixedSizeHasThatManyElementsAlways) {
    // SIR_SPEC.md 5.8: a fixed-size array as the element of another container.
    Heap h;
    const std::array<HeapWord, 1> scalar{{{0xff, false, {9, 0}, kNone}}};
    const auto leaf = layout(h, scalar);
    const auto row = type(h, ContainerKind::DynamicArray, leaf, 3);
    const auto other = type(h, ContainerKind::DynamicArray, leaf, 2);
    const auto free = type(h, ContainerKind::DynamicArray, leaf);
    // A null value stands for the default elements, and gets them when one of
    // them is to change; an array sized at run time is empty and stays so.
    EXPECT_EQ(length(h, row, {}), 3U);
    EXPECT_EQ(length(h, free, {}), 0U);
    ContainerToken value;
    ASSERT_TRUE(h.materialize(free, value));
    EXPECT_EQ(value.bits, 0U);
    ASSERT_TRUE(h.materialize(row, value));
    ASSERT_NE(value.bits, 0U);
    EXPECT_EQ(length(h, row, value), 3U);
    std::array<W4, 1> word{};
    ASSERT_TRUE(h.read(row, value, 2, word));
    EXPECT_EQ(word[0].a, 9U);
    const auto made = value.bits;
    ASSERT_TRUE(h.materialize(row, value));
    EXPECT_EQ(value.bits, made);
    // No other size, however the value is made.
    for (const std::int64_t size : {0, 1, 2, 4})
        EXPECT_EQ(h.construct(row, size).status.error, HeapError::InvalidSize) << size;
    EXPECT_TRUE(h.construct(row, 3));
    const std::array<W4, 4> values{{{1, 0}, {2, 0}, {3, 0}, {4, 0}}};
    for (const std::size_t size : {0U, 1U, 2U, 4U})
        EXPECT_EQ(h.fromValues(row, std::span(values).first(size)).status.error,
                  HeapError::InvalidSize)
            << size;
    EXPECT_TRUE(h.fromValues(row, std::span(values).first(3)));
    // Arrays of two sizes are two types (6.22.2), also inside other containers.
    EXPECT_EQ(h.copy(other, value).status.error, HeapError::InvalidHandle);
    const auto rows = type(h, ContainerKind::Queue, nestedLayout(h, row));
    const auto others = type(h, ContainerKind::Queue, nestedLayout(h, other));
    const auto held = h.fromValues(rows, std::array<W4, 1>{{{value.bits, 0}}});
    ASSERT_TRUE(held);
    EXPECT_TRUE(h.copy(rows, held.value));
    EXPECT_EQ(h.copy(others, held.value).status.error, HeapError::InvalidHandle);
}

struct Conversion {
    HeapLayoutId targetLayout;
    HeapTypeId sourceInner, targetInner, sourceOuter, targetOuter;
    ContainerToken source, target, input;
};
Conversion conversion(Heap& h, bool dynamic = false) {
    Conversion f;
    const std::array<HeapWord, 1> scalar{{{~std::uint64_t{0}, false, {0, 0}, kNone}}};
    const auto leaf = layout(h, scalar);
    f.sourceInner = type(h, ContainerKind::Queue, leaf);
    f.targetInner = type(h, ContainerKind::Queue, leaf, 2);
    f.sourceOuter = type(h, ContainerKind::Queue, nestedLayout(h, f.sourceInner));
    f.targetLayout = nestedLayout(h, f.targetInner);
    f.targetOuter =
        type(h, dynamic ? ContainerKind::DynamicArray : ContainerKind::Queue, f.targetLayout);
    const std::array<W4, 3> raw{{{7, 0}, {11, 0}, {13, 0}}};
    const auto inner = h.fromValues(f.sourceInner, raw);
    EXPECT_TRUE(inner);
    f.input = inner.value;
    const std::array<W4, 2> members{{{f.input.bits, 0}, {f.input.bits, 0}}};
    const auto outer = h.fromValues(f.sourceOuter, members);
    EXPECT_TRUE(outer);
    f.source = outer.value;
    const std::array<W4, 2> empty{};
    const auto target = h.fromValues(f.targetOuter, empty);
    EXPECT_TRUE(target);
    f.target = target.value;
    return f;
}
HeapStatus convert(unsigned operation, Heap& h, Conversion& f) {
    const std::array<W4, 1> item{{{f.input.bits, 0}}};
    if (operation <= 2) {
        const auto made = operation == 0   ? h.construct(f.targetOuter, 3, f.source)
                          : operation == 1 ? h.copy(f.targetOuter, f.source)
                                           : h.fromValues(f.targetOuter, item);
        if (made) f.target = made.value;
        return made.status;
    }
    switch (operation) {
        case 3: return h.writeCell(f.targetLayout, h.cell(f.targetOuter, f.target, 0).value, item);
        case 4: return h.write(f.targetOuter, f.target, 0, item);
        case 5: return h.write(f.targetOuter, f.target, 2, item);
        case 6: return h.push(f.targetOuter, f.target, true, item);
        case 7: return h.push(f.targetOuter, f.target, false, item);
        default: return h.insert(f.targetOuter, f.target, 1, item);
    }
}

TEST(Heap, NestedConversionAndWarningsUseEveryValueEntry) {
    for (unsigned operation = 0; operation < 9; ++operation) {
        SCOPED_TRACE(operation);
        Heap h;
        auto f = conversion(h, operation == 0);
        const auto oldCell = h.cell(f.targetOuter, f.target, 0).value;
        const auto status = convert(operation, h, f);
        ASSERT_TRUE(status);
        EXPECT_EQ(status.warning, HeapWarning::BoundExceeded);
        const auto index = operation == 5 || operation == 7 ? 2 : operation == 8 ? 1 : 0;
        auto copied = child(h, f.targetOuter, f.target, index);
        EXPECT_EQ(length(h, f.targetInner, copied), 2U);
        std::array<W4, 1> out{};
        ASSERT_TRUE(h.read(f.targetInner, copied, 1, out));
        EXPECT_EQ(out[0].a, 11U);
        const std::array<W4, 1> zero{};
        ASSERT_TRUE(h.write(f.sourceInner, f.input, 0, zero));
        ASSERT_TRUE(h.read(f.targetInner, copied, 0, out));
        EXPECT_EQ(out[0].a, 7U);
        if (operation == 0) {
            EXPECT_EQ(length(h, f.targetOuter, f.target), 3U);
            EXPECT_EQ(child(h, f.targetOuter, f.target, 2).bits, 0U);
        }
        if (operation == 3 || operation == 4) {
            EXPECT_EQ(h.cell(f.targetOuter, f.target, 0).value, oldCell);
        }
        if (operation == 6) {
            EXPECT_EQ(h.cell(f.targetOuter, f.target, 1).value, oldCell);
        }
        if (operation >= 7) {
            EXPECT_EQ(h.cell(f.targetOuter, f.target, 0).value, oldCell);
        }
        const std::array<HeapRoot, 1> roots{{HeapRoot::container(f.target)}};
        ASSERT_TRUE(h.collect(roots));
        EXPECT_EQ(length(h, f.targetInner, copied), 2U);
    }
}

TEST(Heap, NestedBranchConversionPreservesScalarWordsAndDefaults) {
    Heap h;
    const std::array<HeapWord, 1> scalar{{{0xff, true, {0xff, 0xff}, kNone}}};
    const auto leaf = layout(h, scalar);
    const auto a = type(h, ContainerKind::Queue, leaf);
    const auto b = type(h, ContainerKind::Queue, leaf, 2);
    const auto c = type(h, ContainerKind::Queue, leaf, 1);
    std::array<HeapWord, 5> fields{{{0xff, true, {0xff, 0xff}, kNone},
                                    {~std::uint64_t{0}, false, {0, 0}, a},
                                    {~std::uint64_t{0}, false, {0, 0}, kNone},
                                    {~std::uint64_t{0}, false, {0, 0}, a},
                                    {~std::uint64_t{0}, false, {0, 0}, a}}};
    const auto source = type(h, ContainerKind::Queue, layout(h, fields));
    fields[1].nested = b;
    fields[3].nested = c;
    fields[4].nested = b;
    const auto target = type(h, ContainerKind::DynamicArray, layout(h, fields));
    const std::array<W4, 3> data{{{0xab, 0x12}, {0xcd, 0x34}, {0xef, 0x56}}};
    const auto inner = h.fromValues(a, data);
    ASSERT_TRUE(inner);
    const std::array<W4, 5> raw{
        {{0x54, 0x12}, {inner.value.bits, 0}, {42, 0}, {inner.value.bits, 0}, {0, 0}}};
    const auto input = h.fromValues(source, raw);
    ASSERT_TRUE(input);
    const auto copied = h.construct(target, 2, input.value);
    ASSERT_TRUE(copied);
    EXPECT_EQ(copied.status.warning, HeapWarning::BoundExceeded);
    std::array<W4, 5> out{};
    ASSERT_TRUE(h.read(target, copied.value, 0, out));
    EXPECT_EQ(out[0].a, raw[0].a);
    EXPECT_EQ(out[0].b, raw[0].b);
    EXPECT_EQ(out[2].a, 42U);
    EXPECT_EQ(out[2].b, 0U);
    EXPECT_EQ(out[4].a | out[4].b, 0U);
    EXPECT_EQ(length(h, b, ContainerToken{out[1].a}), 2U);
    EXPECT_EQ(length(h, c, ContainerToken{out[3].a}), 1U);
    EXPECT_NE(out[1].a, out[3].a);
    ASSERT_TRUE(h.collect(std::array<HeapRoot, 1>{{HeapRoot::container(copied.value)}}));
    std::array<W4, 1> first{};
    ASSERT_TRUE(h.read(b, ContainerToken{out[1].a}, 1, first));
    EXPECT_EQ(first[0].a, data[1].a);
    EXPECT_EQ(first[0].b, data[1].b);
    ASSERT_TRUE(h.read(target, copied.value, 1, out));
    EXPECT_EQ(out[0].a, 255U);
    EXPECT_EQ(out[0].b, 255U);
    for (std::size_t i = 1; i < out.size(); ++i)
        EXPECT_EQ(out[i].a | out[i].b, 0U);
}

TEST(Heap, SnapshotRetainsActualSourceBoundsAndIndependentCells) {
    for (std::uint64_t bound : {0U, 1U, 3U}) {
        SCOPED_TRACE(bound);
        Heap h;
        const std::array<HeapWord, 1> scalar{{{0xff, false, {0, 0}, kNone}}};
        const auto l = layout(h, scalar);
        const auto actual = type(h, ContainerKind::Queue, l, bound);
        const auto outer = type(h, ContainerKind::Queue, nestedLayout(h, actual));
        const std::array<W4, 3> raw{{{7, 0}, {11, 0}, {13, 0}}};
        const auto inner = h.fromValues(actual, raw);
        ASSERT_TRUE(inner);
        const std::array<W4, 1> member{{{inner.value.bits, 0}}};
        const auto input = h.fromValues(outer, member);
        ASSERT_TRUE(input);
        const auto snapshot = h.snapshot(input.value);
        ASSERT_TRUE(snapshot);
        EXPECT_EQ(snapshot.status.warning, HeapWarning::None);
        const auto saved = child(h, outer, snapshot.value, 0);
        EXPECT_NE(saved, child(h, outer, input.value, 0));
        EXPECT_EQ(length(h, actual, saved), kept(3, bound));
        auto original = input.value;
        ASSERT_TRUE(h.clear(outer, original));
        auto mutableSaved = saved;
        const std::array<W4, 1> extra{{{17, 0}}};
        const auto pushed = h.push(actual, mutableSaved, false, extra);
        ASSERT_TRUE(pushed);
        EXPECT_EQ(pushed.warning, bound == 0 ? HeapWarning::None : HeapWarning::BoundExceeded);
        EXPECT_EQ(length(h, actual, mutableSaved), bound == 0 ? 4U : bound);
        ASSERT_TRUE(h.collect(std::array<HeapRoot, 1>{{HeapRoot::container(snapshot.value)}}));
        EXPECT_EQ(length(h, actual, mutableSaved), bound == 0 ? 4U : bound);
    }
    Heap h;
    EXPECT_TRUE(h.snapshot({}));
    EXPECT_EQ(h.snapshot({}).value.bits, 0U);
    EXPECT_EQ(h.snapshot(ContainerToken{1}).status.error, HeapError::InvalidHandle);
    EXPECT_EQ(h.stats().containers, 0U);
}

class ConversionMemory final : public std::pmr::memory_resource {
public:
    std::optional<std::size_t> remaining;

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (remaining) {
            if (*remaining == 0) throw std::bad_alloc{};
            --*remaining;
        }
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }
    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
    }
    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        return this == &other;
    }
};

TEST(Heap, EquivalentLayoutRegistrationFailureIsAtomic) {
    bool completed = false;
    for (std::size_t point = 0; point < 10; ++point) {
        SCOPED_TRACE(point);
        ConversionMemory memory;
        Heap h(&memory);
        const std::array<HeapWord, 1> scalar{{{0xff, false, {0, 0}, kNone}}};
        const auto leaf = layout(h, scalar);
        const auto a = type(h, ContainerKind::Queue, leaf);
        const auto b = type(h, ContainerKind::Queue, leaf, 1);
        const auto outerA = type(h, ContainerKind::Queue, nestedLayout(h, a));
        const std::array<W4, 2> raw{{{7, 0}, {11, 0}}};
        const auto inner = h.fromValues(a, raw);
        ASSERT_TRUE(inner);
        const std::array<W4, 1> item{{{inner.value.bits, 0}}};
        const auto original = h.fromValues(outerA, item);
        ASSERT_TRUE(original);
        const auto before = h.stats();
        const std::array<HeapWord, 1> next{{{~std::uint64_t{0}, false, {0, 0}, b}}};
        memory.remaining = point;
        const auto attempted = h.addLayout(next);
        // Null snapshots need no memory, even while the allocator fails.
        EXPECT_TRUE(h.snapshot({}));
        memory.remaining.reset();
        const auto registered = attempted ? attempted : h.addLayout(next);
        ASSERT_TRUE(registered);
        EXPECT_EQ(registered.value.index(), 2U);
        if (!attempted) {
            EXPECT_EQ(attempted.status.error, HeapError::ResourceLimit);
        }
        const auto outerB = type(h, ContainerKind::Queue, registered.value);
        const auto copied = h.copy(outerB, original.value);
        ASSERT_TRUE(copied);
        EXPECT_EQ(copied.status.warning, HeapWarning::BoundExceeded);
        EXPECT_EQ(length(h, b, child(h, outerB, copied.value, 0)), 1U);
        EXPECT_EQ(length(h, a, child(h, outerA, original.value, 0)), 2U);
        ASSERT_TRUE(h.collect(std::array<HeapRoot, 2>{
            {HeapRoot::container(original.value), HeapRoot::container(inner.value)}}));
        EXPECT_EQ(h.stats().containers, before.containers);
        EXPECT_EQ(h.stats().cells, before.cells);
        EXPECT_EQ(h.snapshot(copied.value).status.error, HeapError::InvalidHandle);
        if (attempted) {
            completed = true;
            EXPECT_GT(point, 0U);
            break;
        }
    }
    EXPECT_TRUE(completed);
}

TEST(Heap, NestedConversionAllocationFailureLeavesEveryEntryUnchanged) {
    for (unsigned operation = 0; operation < 10; ++operation) {
        bool completed = false;
        for (std::size_t point = 0; point < 300; ++point) {
            SCOPED_TRACE(::testing::Message() << operation << '/' << point);
            ConversionMemory memory;
            Heap h(&memory);
            auto f = conversion(h, operation == 0);
            const auto before = h.stats();
            const auto oldTarget = f.target;
            const auto oldCell = h.cell(f.targetOuter, f.target, 0).value;
            const auto oldChild = child(h, f.sourceOuter, f.source, 0);
            memory.remaining = point;
            const auto status =
                operation == 9 ? h.snapshot(f.source).status : convert(operation, h, f);
            memory.remaining.reset();
            if (status) {
                completed = true;
                EXPECT_GT(point, 5U);
                break;
            }
            EXPECT_EQ(status.error, HeapError::ResourceLimit);
            EXPECT_EQ(status.warning, HeapWarning::None);
            EXPECT_EQ(f.target, oldTarget);
            EXPECT_EQ(h.cell(f.targetOuter, f.target, 0).value, oldCell);
            EXPECT_EQ(child(h, f.targetOuter, f.target, 0).bits, 0U);
            EXPECT_EQ(child(h, f.sourceOuter, f.source, 0), oldChild);
            EXPECT_EQ(length(h, f.sourceInner, oldChild), 3U);
            EXPECT_EQ(h.stats().containers, before.containers);
            EXPECT_EQ(h.stats().cells, before.cells);
            // Reuse rolled-back entries before any collection.
            const auto retry = h.snapshot(f.source);
            ASSERT_TRUE(retry);
            ASSERT_TRUE(h.collect(std::array<HeapRoot, 3>{{HeapRoot::container(f.source),
                                                           HeapRoot::container(f.target),
                                                           HeapRoot::container(f.input)}}));
            EXPECT_EQ(h.stats().containers, before.containers);
            EXPECT_EQ(h.stats().cells, before.cells);
        }
        EXPECT_TRUE(completed);
    }
}

TEST(Heap, DeepBoundConversionUsesNoNativeRecursion) {
    Heap h;
    const std::array<HeapWord, 1> scalar{{{0xff, false, {0, 0}, kNone}}};
    const auto leaf = layout(h, scalar);
    auto source = type(h, ContainerKind::Queue, leaf, 3);
    auto target = type(h, ContainerKind::Queue, leaf, 1);
    std::vector<HeapTypeId> targets{target};
    const std::array<W4, 3> raw{{{7, 0}, {11, 0}, {13, 0}}};
    auto value = h.fromValues(source, raw).value;
    constexpr unsigned depth = 2500;
    for (unsigned i = 0; i < depth; ++i) {
        source = type(h, ContainerKind::Queue, nestedLayout(h, source), 3);
        target = type(h, ContainerKind::Queue, nestedLayout(h, target), 1);
        targets.push_back(target);
        const std::array<W4, 1> item{{{value.bits, 0}}};
        const auto next = h.fromValues(source, item);
        ASSERT_TRUE(next);
        value = next.value;
        ASSERT_TRUE(h.collect(std::array<HeapRoot, 1>{{HeapRoot::container(value)}}));
    }
    const auto converted = h.copy(target, value);
    ASSERT_TRUE(converted);
    EXPECT_EQ(converted.status.warning, HeapWarning::BoundExceeded);
    ASSERT_TRUE(h.collect(std::array<HeapRoot, 1>{{HeapRoot::container(converted.value)}}));
    EXPECT_EQ(h.stats().containers, depth + 1U);
    EXPECT_EQ(h.stats().cells, depth + 1U);
    auto current = converted.value;
    for (std::size_t i = targets.size() - 1; i > 0; --i) {
        EXPECT_EQ(length(h, targets[i], current), 1U);
        current = child(h, targets[i], current, 0);
    }
    EXPECT_EQ(length(h, targets[0], current), 1U);
    std::array<W4, 1> out{};
    ASSERT_TRUE(h.read(targets[0], current, 0, out));
    EXPECT_EQ(out[0].a, 7U);
}

TEST(Heap, DescriptorQueriesAndOwnedNestedTransportKeepIdentity) {
    Heap h;
    const std::array<HeapWord, 1> scalar{{{0xff, false, {0, 0}, kNone}}};
    const auto leaf = layout(h, scalar);
    const auto a = type(h, ContainerKind::Queue, leaf, 1);
    const auto b = type(h, ContainerKind::Queue, leaf, 3);
    const auto nested = nestedLayout(h, a);
    const auto outer = type(h, ContainerKind::Queue, nested);
    const std::array<W4, 1> empty{};
    const auto parent = h.fromValues(outer, empty);
    ASSERT_TRUE(parent);
    const auto cell = h.cell(outer, parent.value, 0);
    ASSERT_TRUE(cell);
    const std::array<W4, 1> data{{{7, 0}}};
    const auto owned = h.fromValues(a, data), different = h.fromValues(b, data);
    ASSERT_TRUE(owned);
    ASSERT_TRUE(different);
    EXPECT_EQ(h.actualType(owned.value).value, a);
    EXPECT_EQ(h.actualType({}).value, kNone);
    auto descriptor = h.describeType(a);
    ASSERT_TRUE(descriptor);
    EXPECT_EQ(descriptor.value.element, leaf);
    EXPECT_EQ(descriptor.value.maxElements, 1U);
    descriptor.value.maxElements = 99;
    EXPECT_EQ(h.describeType(a).value.maxElements, 1U);
    auto word = h.describeWord(nested, 0);
    ASSERT_TRUE(word);
    EXPECT_EQ(word.value.nested, a);
    word.value.nested = b;
    EXPECT_EQ(h.describeWord(nested, 0).value.nested, a);
    const auto before = h.stats();
    ASSERT_TRUE(h.storeNested(nested, cell.value, owned.value));
    EXPECT_EQ(child(h, outer, parent.value, 0), owned.value);
    EXPECT_EQ(h.stats().containers, before.containers);
    EXPECT_EQ(h.stats().cells, before.cells);
    EXPECT_EQ(h.storeNested(nested, cell.value, different.value).error, HeapError::InvalidHandle);
    EXPECT_EQ(child(h, outer, parent.value, 0), owned.value);
    EXPECT_EQ(h.storeNested(leaf, cell.value, owned.value).error, HeapError::InvalidType);
    EXPECT_EQ(h.describeType(HeapTypeId{kNone}).status.error, HeapError::InvalidType);
    EXPECT_EQ(h.describeWord(nested, 1).status.error, HeapError::InvalidType);
    EXPECT_EQ(h.describeWord(HeapLayoutId{kNone}, 0).status.error, HeapError::InvalidType);
    ASSERT_TRUE(h.collect(std::array<HeapRoot, 1>{{HeapRoot::container(parent.value)}}));
    EXPECT_EQ(h.actualType(different.value).status.error, HeapError::InvalidHandle);
    EXPECT_EQ(h.actualType(owned.value).value, a);
    ASSERT_TRUE(h.storeNested(nested, cell.value, {}));
    EXPECT_EQ(child(h, outer, parent.value, 0).bits, 0U);
}

TEST(Heap, CollectionChangeFlagTracksGraphMutationsAndFailedMarking) {
    ConversionMemory memory;
    Heap h(&memory);
    const std::array<HeapWord, 1> fields{{{0xff, false, {0, 0}, kNone}}};
    const auto q = type(h, ContainerKind::Queue, layout(h, fields));
    EXPECT_FALSE(h.needsCollection());
    const std::array<W4, 1> data{{{7, 0}}};
    auto value = h.fromValues(q, data).value;
    EXPECT_TRUE(h.needsCollection());
    const auto roots = std::array<HeapRoot, 1>{{HeapRoot::container(value)}};
    ASSERT_TRUE(h.collect(roots));
    EXPECT_FALSE(h.needsCollection());
    ASSERT_TRUE(h.write(q, value, 0, data));
    EXPECT_TRUE(h.needsCollection());
    memory.remaining = 0;
    EXPECT_EQ(h.collect(roots).error, HeapError::ResourceLimit);
    memory.remaining.reset();
    EXPECT_TRUE(h.needsCollection());
    EXPECT_EQ(length(h, q, value), 1U);
    ASSERT_TRUE(h.collect(roots));
    EXPECT_FALSE(h.needsCollection());
    ASSERT_TRUE(h.erase(q, value, 0));
    EXPECT_TRUE(h.needsCollection());
    ASSERT_TRUE(h.collect(roots));
    EXPECT_FALSE(h.needsCollection());
    EXPECT_EQ(h.erase(q, value, 0).warning, HeapWarning::InvalidIndex);
    EXPECT_FALSE(h.needsCollection());
    ASSERT_TRUE(h.clear(q, value));
    EXPECT_TRUE(h.needsCollection());
    ASSERT_TRUE(h.collect({}));
    EXPECT_FALSE(h.needsCollection());
    EXPECT_EQ(h.stats().containers, 0U);
    EXPECT_EQ(h.stats().cells, 0U);
}

struct HeapNotices {
    std::array<HeapRoot, 128> values{};
    std::size_t count = 0;
    bool overflow = false;
    static void record(void* frame, HeapRoot root) noexcept {
        auto& n = *static_cast<HeapNotices*>(frame);
        if (n.count == n.values.size()) {
            n.overflow = true;
            return;
        }
        n.values[n.count++] = root;
    }
    std::vector<HeapRoot> take() {
        EXPECT_FALSE(overflow);
        std::vector<HeapRoot> out(values.begin(), values.begin() + count);
        count = 0;
        return out;
    }
};

TEST(Heap, ReadObservationDistinguishesStructureValuesAndMissingElements) {
    for (const auto kind : {ContainerKind::DynamicArray, ContainerKind::Queue}) {
        Heap h;
        const auto l = layout(h, std::array<HeapWord, 1>{{{0xff, true}}});
        const auto t = type(h, kind, l);
        auto value = h.fromValues(t, std::array<W4, 2>{{{7, 0x20}, {9, 0x40}}});
        ASSERT_TRUE(value);
        const auto first = h.cell(t, value.value, 0);
        ASSERT_TRUE(first);
        const auto second = h.cell(t, value.value, 1);
        ASSERT_TRUE(second);
        HeapNotices reads;
        EXPECT_EQ(h.setReadHook({&HeapNotices::record, &reads}).fn, nullptr);
        ASSERT_TRUE(h.size(t, value.value));
        EXPECT_EQ(reads.take(), (std::vector<HeapRoot>{HeapRoot::container(value.value)}));
        std::array<W4, 1> out{};
        ASSERT_TRUE(h.read(t, value.value, 0, out));
        EXPECT_EQ(reads.take(), (std::vector<HeapRoot>{HeapRoot::container(value.value),
                                                       HeapRoot::cell(first.value)}));
        for (const auto index : {std::optional<std::int64_t>{}, std::optional<std::int64_t>{-1},
                                 std::optional<std::int64_t>{2}}) {
            ASSERT_TRUE(h.read(t, value.value, index, out));
            EXPECT_EQ(reads.take(), (std::vector<HeapRoot>{HeapRoot::container(value.value)}));
        }
        const auto array = type(h, ContainerKind::DynamicArray, l);
        for (unsigned operation : {0U, 1U, 2U}) {
            const auto copied = operation == 0   ? h.copy(t, value.value)
                                : operation == 1 ? h.snapshot(value.value)
                                                 : h.construct(array, 2, value.value);
            ASSERT_TRUE(copied);
            EXPECT_EQ(reads.take(), (std::vector<HeapRoot>{HeapRoot::container(value.value),
                                                           HeapRoot::cell(first.value),
                                                           HeapRoot::cell(second.value)}));
        }
        ASSERT_TRUE(h.clear(t, value.value));
        reads.take();
        ASSERT_TRUE(h.readCell(l, first.value, out));
        EXPECT_EQ(reads.take(), (std::vector<HeapRoot>{HeapRoot::cell(first.value)}));
        ASSERT_TRUE(h.readCell(l, {}, out));
        ASSERT_TRUE(h.read(t, {}, 0, out));
        ASSERT_TRUE(h.size(t, {}));
        EXPECT_TRUE(reads.take().empty());
        ASSERT_TRUE(h.describeType(t));
        ASSERT_TRUE(h.describeWord(l, 0));
        EXPECT_TRUE(reads.take().empty());
        // Observations are weak identities, not roots. Reuse must not make
        // the old observation refer to a new cell of the same pool entry.
        ASSERT_TRUE(h.collect({}));
        EXPECT_EQ(h.readCell(l, first.value, out).error, HeapError::InvalidHandle);
        EXPECT_TRUE(reads.take().empty());
        ASSERT_TRUE(h.fromValues(t, std::array<W4, 1>{{{1, 0}}}));
        EXPECT_EQ(h.readCell(l, first.value, out).error, HeapError::InvalidHandle);
        EXPECT_TRUE(reads.take().empty());
    }
}

struct CommittedCellNotice {
    Heap& heap;
    HeapLayoutId layout;
    HeapNotices notices;
    std::array<W4, 3> value{};
    std::size_t words;
    bool valid = true;
    static void record(void* frame, HeapRoot root) noexcept {
        auto& s = *static_cast<CommittedCellNotice*>(frame);
        HeapNotices::record(&s.notices, root);
        s.valid =
            s.valid && root.kind == HeapRoot::Kind::Cell &&
            static_cast<bool>(s.heap.readCell(s.layout, {root.bits}, {s.value.data(), s.words}));
    }
};

TEST(Heap, ValueNotificationsFollowCommittedNormalizedChangesAcrossEntries) {
    for (unsigned width : {1U, 32U, 64U, 65U, 129U})
        for (bool four : {false, true})
            for (const auto kind : {ContainerKind::DynamicArray, ContainerKind::Queue})
                for (bool direct : {false, true}) {
                    SCOPED_TRACE(::testing::Message()
                                 << width << '/' << four << '/' << static_cast<unsigned>(kind)
                                 << '/' << direct);
                    Heap h;
                    std::vector<HeapWord> fields;
                    for (unsigned w = 0; w * 64 < width; ++w) {
                        const auto bits = std::min(64U, width - w * 64);
                        fields.push_back(
                            {bits == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1,
                             four});
                    }
                    const auto l = layout(h, fields);
                    const auto t = type(h, kind, l);
                    std::vector<W4> data(fields.size(), {1, 0});
                    auto value = h.fromValues(t, data);
                    ASSERT_TRUE(value);
                    const auto cell = h.cell(t, value.value, 0);
                    ASSERT_TRUE(cell);
                    CommittedCellNotice changes{h, l, {}, {}, fields.size()};
                    h.setChangeHook({&CommittedCellNotice::record, &changes});
                    const auto write = [&](const std::vector<W4>& words) {
                        return direct ? h.writeCell(l, cell.value, words)
                                      : h.write(t, value.value, 0, words);
                    };
                    ASSERT_TRUE(write(data));
                    EXPECT_TRUE(changes.notices.take().empty());
                    data[0] = four ? W4{0, 1} : W4{0, 0};
                    ASSERT_TRUE(write(data));
                    EXPECT_TRUE(changes.valid);
                    EXPECT_EQ(changes.notices.take(),
                              (std::vector<HeapRoot>{HeapRoot::cell(cell.value)}));
                    for (std::size_t w = 0; w < data.size(); ++w) {
                        EXPECT_EQ(changes.value[w].a, data[w].a);
                        EXPECT_EQ(changes.value[w].b, data[w].b);
                    }
                    ASSERT_TRUE(write(data));
                    EXPECT_TRUE(changes.notices.take().empty());
                    if (!four) {
                        // X/Z clear on a two-state write before comparison.
                        data[0] = {1, 1};
                        ASSERT_TRUE(write(data));
                        EXPECT_TRUE(changes.notices.take().empty());
                    }
                    std::vector<W4> out(fields.size());
                    ASSERT_TRUE(h.readCell(l, cell.value, out));
                    EXPECT_EQ(out[0].a, 0U);
                    EXPECT_EQ(out[0].b, four ? 1U : 0U);
                }
}

TEST(Heap, QueueNotificationsDistinguishStructuralChangesFromNoOps) {
    for (unsigned bound : {0U, 1U, 3U}) {
        Heap h;
        const auto l = layout(h, std::array<HeapWord, 1>{{{0xff, false}}});
        const auto q = type(h, ContainerKind::Queue, l, bound);
        ContainerToken value;
        HeapNotices changes;
        h.setChangeHook({&HeapNotices::record, &changes});
        const std::array<W4, 1> data{{{7, 0}}};
        std::array<W4, 1> out{};
        ASSERT_TRUE(h.push(q, value, false, data));
        EXPECT_EQ(changes.take(), (std::vector<HeapRoot>{HeapRoot::container(value)}));
        const auto original = value;
        EXPECT_EQ(h.insert(q, value, -1, data).warning, HeapWarning::InvalidIndex);
        EXPECT_EQ(h.insert(q, value, {}, data).warning, HeapWarning::InvalidIndex);
        EXPECT_TRUE(changes.take().empty());
        if (bound == 1) {
            EXPECT_EQ(h.push(q, value, false, data).warning, HeapWarning::BoundExceeded);
            EXPECT_TRUE(changes.take().empty());
        }
        // Even at capacity, pushing at the front moves/replaces stable cells.
        ASSERT_TRUE(h.push(q, value, true, data));
        EXPECT_EQ(changes.take(), (std::vector<HeapRoot>{HeapRoot::container(value)}));
        ASSERT_TRUE(h.pop(q, value, false, out));
        EXPECT_EQ(changes.take(), (std::vector<HeapRoot>{HeapRoot::container(value)}));
        if (bound != 1) {
            ASSERT_TRUE(h.erase(q, value, 0));
            EXPECT_EQ(changes.take(), (std::vector<HeapRoot>{HeapRoot::container(value)}));
        }
        EXPECT_EQ(h.pop(q, value, false, out).warning, HeapWarning::EmptyPop);
        EXPECT_EQ(h.erase(q, value, 0).warning, HeapWarning::InvalidIndex);
        EXPECT_TRUE(changes.take().empty());
        ASSERT_TRUE(h.clear(q, value));
        // Clearing a variable does not mutate the object old refs still name.
        // Its slot/frame publisher is responsible for the binding change.
        EXPECT_TRUE(changes.take().empty());
        EXPECT_EQ(length(h, q, original), 0U);
    }
}

TEST(Heap, NestedTransportNotifiesOnlyTheChangedCellAndPreservesOtherHooks) {
    Heap h;
    const auto leaf = layout(h, std::array<HeapWord, 1>{{{0xff, true}}});
    const auto q = type(h, ContainerKind::Queue, leaf);
    const auto nested = layout(h, std::array<HeapWord, 1>{{{~std::uint64_t{0}, false, {0, 0}, q}}});
    const auto outer = type(h, ContainerKind::DynamicArray, nested);
    const auto a = h.fromValues(q, std::array<W4, 1>{{{7, 0}}});
    const auto b = h.fromValues(q, std::array<W4, 1>{{{11, 0}}});
    const auto parent = h.construct(outer, 1);
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    ASSERT_TRUE(parent);
    const auto cell = h.cell(outer, parent.value, 0);
    ASSERT_TRUE(cell);
    HeapNotices reads, changes, temporary;
    h.setReadHook({&HeapNotices::record, &reads});
    h.setChangeHook({&HeapNotices::record, &changes});
    ASSERT_TRUE(h.storeNested(nested, cell.value, a.value));
    EXPECT_EQ(changes.take(), (std::vector<HeapRoot>{HeapRoot::cell(cell.value)}));
    ASSERT_TRUE(h.storeNested(nested, cell.value, a.value));
    EXPECT_TRUE(changes.take().empty());
    const auto old = h.setChangeHook({&HeapNotices::record, &temporary});
    ASSERT_TRUE(h.storeNested(nested, cell.value, b.value));
    EXPECT_TRUE(changes.take().empty());
    EXPECT_EQ(temporary.take(), (std::vector<HeapRoot>{HeapRoot::cell(cell.value)}));
    EXPECT_EQ(h.setChangeHook(old).frame, &temporary);
    std::array<W4, 1> out{};
    ASSERT_TRUE(h.readCell(nested, cell.value, out));
    EXPECT_EQ(reads.take(), (std::vector<HeapRoot>{HeapRoot::cell(cell.value)}));
    ASSERT_TRUE(h.read(q, {out[0].a}, 0, out));
    const auto selected = h.cell(q, b.value, 0);
    ASSERT_TRUE(selected);
    EXPECT_EQ(reads.take(),
              (std::vector<HeapRoot>{HeapRoot::container(b.value), HeapRoot::cell(selected.value),
                                     HeapRoot::container(b.value)}));
    ASSERT_TRUE(h.writeCell(leaf, selected.value, std::array<W4, 1>{{{9, 0}}}));
    EXPECT_EQ(changes.take(), (std::vector<HeapRoot>{HeapRoot::cell(selected.value)}));
    const auto saved = h.setReadHook({});
    ASSERT_TRUE(h.size(q, b.value));
    EXPECT_TRUE(reads.take().empty());
    EXPECT_EQ(h.setReadHook(saved).fn, nullptr);
}

TEST(Heap, FailedMutationsPublishNoChangesAndObserversBelongToOneHeap) {
    unsigned failures = 0;
    for (unsigned operation : {0U, 1U, 2U}) {
        bool completed = false;
        for (std::size_t point = 0; point < 50; ++point) {
            ConversionMemory memory;
            Heap h(&memory), unrelated;
            const auto l = layout(h, std::array<HeapWord, 1>{{{0xff, true}}});
            const auto q = type(h, ContainerKind::Queue, l);
            const std::array<W4, 1> first{{{7, 0}}}, second{{{11, 0x20}}};
            auto value = h.fromValues(q, first);
            ASSERT_TRUE(value);
            const auto token = h.cell(q, value.value, 0);
            ASSERT_TRUE(token);
            HeapNotices changes, other;
            h.setChangeHook({&HeapNotices::record, &changes});
            unrelated.setChangeHook({&HeapNotices::record, &other});
            memory.remaining = point;
            std::array<W4, 1> out{};
            const auto status = operation == 0   ? h.writeCell(l, token.value, second)
                                : operation == 1 ? h.push(q, value.value, true, second)
                                                 : h.pop(q, value.value, false, out);
            memory.remaining.reset();
            EXPECT_TRUE(other.take().empty());
            if (status) {
                EXPECT_EQ(changes.take(), (std::vector<HeapRoot>{
                                              operation == 0 ? HeapRoot::cell(token.value)
                                                             : HeapRoot::container(value.value)}));
                completed = true;
                break;
            }
            ++failures;
            EXPECT_EQ(status.error, HeapError::ResourceLimit);
            EXPECT_TRUE(changes.take().empty());
            EXPECT_EQ(length(h, q, value.value), 1U);
            ASSERT_TRUE(h.readCell(l, token.value, out));
            EXPECT_EQ(out[0].a, 7U);
            EXPECT_EQ(out[0].b, 0U);
        }
        EXPECT_TRUE(completed);
    }
    EXPECT_GT(failures, 3U);
}

TEST(Heap, ReachabilityQueriesAreWeakReadOnlyAndHandleSharedNestedValuesAndFailures) {
    ConversionMemory memory;
    Heap h(&memory);
    const auto leaf = layout(h, std::array<HeapWord, 1>{{{0xff, true}}});
    const auto q = type(h, ContainerKind::Queue, leaf);
    const auto nested = layout(h, std::array<HeapWord, 1>{{{~std::uint64_t{0}, false, {0, 0}, q}}});
    const auto outer = type(h, ContainerKind::DynamicArray, nested);
    const auto child = h.fromValues(q, std::array<W4, 1>{{{7, 0}}});
    const auto parent = h.construct(outer, 2);
    ASSERT_TRUE(child);
    ASSERT_TRUE(parent);
    const auto a = h.cell(outer, parent.value, 0), b = h.cell(outer, parent.value, 1);
    const auto cell = h.cell(q, child.value, 0);
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    ASSERT_TRUE(cell);
    ASSERT_TRUE(h.storeNested(nested, a.value, child.value));
    ASSERT_TRUE(h.storeNested(nested, b.value, child.value));
    const auto unrelated = h.fromValues(q, std::array<W4, 1>{{{11, 0}}});
    ASSERT_TRUE(unrelated);
    const std::array<HeapRoot, 1> roots{{HeapRoot::container(parent.value)}};
    ASSERT_TRUE(
        h.collect(std::array<HeapRoot, 2>{{roots[0], HeapRoot::container(unrelated.value)}}));
    EXPECT_FALSE(h.needsCollection());
    HeapNotices reads;
    h.setReadHook({&HeapNotices::record, &reads});
    for (const auto target : {roots[0], HeapRoot::cell(a.value), HeapRoot::cell(b.value),
                              HeapRoot::container(child.value), HeapRoot::cell(cell.value)}) {
        const auto found = h.reaches(roots, target);
        ASSERT_TRUE(found);
        EXPECT_TRUE(found.value);
    }
    const auto absent = h.reaches(roots, HeapRoot::container(unrelated.value));
    ASSERT_TRUE(absent);
    EXPECT_FALSE(absent.value);
    EXPECT_TRUE(reads.take().empty());
    EXPECT_FALSE(h.needsCollection());
    memory.remaining = 0;
    EXPECT_EQ(h.reaches(roots, HeapRoot::cell(cell.value)).status.error, HeapError::ResourceLimit);
    memory.remaining.reset();
    ASSERT_TRUE(h.collect({}));
    EXPECT_EQ(h.reaches(roots, roots[0]).status.error, HeapError::InvalidHandle);
    const HeapRoot invalid{static_cast<HeapRoot::Kind>(99), 1};
    EXPECT_EQ(h.reaches({&invalid, 1}, invalid).status.error, HeapError::InvalidType);
    EXPECT_EQ(h.stats().containers, 0U);
    EXPECT_EQ(h.stats().cells, 0U);
}

}  // namespace
