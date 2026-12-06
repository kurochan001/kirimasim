// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/embed/entry_abi.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/embed/core.h"
#include "kirimasim/kernel/c_vector.h"
#include "kirimasim/kernel/w4.h"
#include "svdpi.h"

// The values cross the boundary as DPI-C passes them (LIB_EXPORT_SPEC.md 5)
// and reach the core in kernel order; the kernel's own DPI conversions
// (toCVector, fromCVector) move the vectors, so that the layout of a DPI
// vector is decided in one place.

namespace kirimasim::embed {
namespace {

struct Shape {
    std::uint32_t width = 0;
    std::uint8_t flags = 0;
    std::size_t words = 0;  ///< In kernel order.
    [[nodiscard]] bool fourState() const { return (flags & KIRIMA_EMBED_PORT_FOUR_STATE) != 0; }
    [[nodiscard]] bool scalar() const { return (flags & KIRIMA_EMBED_PORT_SCALAR) != 0; }
    [[nodiscard]] std::size_t chunks() const { return (width + 31) / 32; }
};

struct Entry {
    std::unique_ptr<Instance> instance;
    std::vector<Shape> inputs;
    std::vector<Shape> outputs;
    std::vector<std::uint64_t> in;
    std::vector<std::uint64_t> out;
    std::vector<std::uint32_t> now;
    std::vector<std::uint32_t> after;
    std::vector<kernel::W4> scratch;
    std::FILE* err = nullptr;
};

/// One value from its DPI form into kernel order.
void toKernel(const void* value, const Shape& s, std::span<std::uint64_t> words,
              std::vector<kernel::W4>& scratch) {
    std::ranges::fill(words, 0U);
    if (s.scalar()) {
        const auto v = *static_cast<const svScalar*>(value);
        words[0] = v & 1U;
        if (s.fourState()) words[1] = (v >> 1) & 1U;
        return;
    }
    if (s.fourState()) {
        const std::span chunks(static_cast<const svLogicVecVal*>(value), s.chunks());
        const std::span w4(reinterpret_cast<kernel::W4*>(words.data()), words.size() / 2);
        kernel::fromCVector<svLogicVecVal>(chunks, s.width, w4);
        return;
    }
    scratch.assign(words.size(), {});
    const std::span chunks(static_cast<const svBitVecVal*>(value), s.chunks());
    kernel::fromCVector<svBitVecVal>(chunks, s.width, scratch);
    for (std::size_t i = 0; i < words.size(); ++i)
        words[i] = scratch[i].a;
}

/// One value from kernel order into its DPI form.
void toDpi(std::span<const std::uint64_t> words, const Shape& s, void* value,
           std::vector<kernel::W4>& scratch) {
    if (s.scalar()) {
        const auto a = words[0] & 1U;
        const auto b = s.fourState() ? words[1] & 1U : 0U;
        *static_cast<svScalar*>(value) = static_cast<svScalar>(a | (b << 1));
        return;
    }
    if (s.fourState()) {
        const std::span w4(reinterpret_cast<const kernel::W4*>(words.data()), words.size() / 2);
        kernel::toCVector<svLogicVecVal>(w4, s.width,
                                         std::span(static_cast<svLogicVecVal*>(value), s.chunks()));
        return;
    }
    scratch.assign(words.size(), {});
    for (std::size_t i = 0; i < words.size(); ++i)
        scratch[i].a = words[i];
    kernel::toCVector<svBitVecVal>(scratch, s.width,
                                   std::span(static_cast<svBitVecVal*>(value), s.chunks()));
}

/// The words a value of this shape takes in kernel order.
std::size_t kernelWords(const Shape& s) {
    const std::size_t n = (s.width + 63) / 64;
    return s.fourState() ? 2 * n : n;
}

}  // namespace
}  // namespace kirimasim::embed

using kirimasim::embed::Entry;
using kirimasim::embed::Shape;

extern "C" void* kirima_embed_create(const unsigned char* sir, size_t size, size_t ports,
                                     const char* const* names, const uint32_t* widths,
                                     const uint8_t* flags, const char* scope, uint64_t seed,
                                     FILE* out, FILE* err) {
    (void)scope;  // The root of the names (rule 8) comes with M1 step 1b.
    try {
        auto entry = std::make_unique<Entry>();
        entry->err = err;
        std::vector<kirimasim::embed::Port> list;
        for (std::size_t i = 0; i < ports; ++i) {
            const Shape shape{widths[i], flags[i], 0};
            const bool output = (flags[i] & KIRIMA_EMBED_PORT_OUTPUT) != 0;
            list.push_back({names[i], output});
            (output ? entry->outputs : entry->inputs).push_back(shape);
        }
        std::string error;
        entry->instance = kirimasim::embed::Instance::create(
            std::string_view(reinterpret_cast<const char*>(sir), size), list, {seed, out, err},
            error);
        if (!entry->instance) {
            std::fprintf(err, "kirimasim: cannot make the embedded model: %s\n", error.c_str());
            std::fflush(err);
            return nullptr;
        }
        // The shapes of the entries must be the shapes of the design's ports.
        std::size_t index = 0;
        for (auto* group : {&entry->inputs, &entry->outputs})
            for (auto& shape : *group) {
                const auto& instance = *entry->instance;
                shape.words = instance.words(index);
                const bool fits = shape.width == instance.width(index) &&
                                  shape.fourState() == instance.fourState(index) &&
                                  shape.words == kirimasim::embed::kernelWords(shape) &&
                                  (!shape.scalar() || shape.width == 1);
                ++index;
                if (!fits) {
                    std::fprintf(err,
                                 "kirimasim: port %zu of the embedded model does not have the "
                                 "shape of its entry\n",
                                 index - 1);
                    std::fflush(err);
                    return nullptr;
                }
            }
        for (const auto& s : entry->inputs)
            entry->in.resize(entry->in.size() + s.words);
        for (const auto& s : entry->outputs)
            entry->out.resize(entry->out.size() + s.words);
        entry->now.assign((entry->outputs.size() + 31) / 32, 0);
        entry->after.assign(entry->now.size(), 0);
        return entry.release();
    } catch (const std::exception& e) {
        std::fprintf(err, "kirimasim: cannot make the embedded model: %s\n", e.what());
        std::fflush(err);
        return nullptr;
    }
}

extern "C" int kirima_embed_eval(void* model, int64_t t, const void* const* inputs,
                                 void* const* outputs, uint32_t* now, uint32_t* after_nba) {
    auto& entry = *static_cast<Entry*>(model);
    try {
        std::size_t at = 0;
        for (std::size_t i = 0; i < entry.inputs.size(); ++i) {
            const auto& s = entry.inputs[i];
            kirimasim::embed::toKernel(inputs[i], s, std::span(entry.in).subspan(at, s.words),
                                       entry.scratch);
            at += s.words;
        }
        const auto state = entry.instance->eval(t < 0 ? 0 : static_cast<std::uint64_t>(t), entry.in,
                                                entry.out, entry.now, entry.after);
        at = 0;
        for (std::size_t i = 0; i < entry.outputs.size(); ++i) {
            const auto& s = entry.outputs[i];
            kirimasim::embed::toDpi(std::span(entry.out).subspan(at, s.words), s, outputs[i],
                                    entry.scratch);
            at += s.words;
        }
        std::ranges::copy(entry.now, now);
        std::ranges::copy(entry.after, after_nba);
        return static_cast<int>(state);
    } catch (const std::exception& e) {
        std::fprintf(entry.err, "kirimasim: the embedded model failed: %s\n", e.what());
        std::fflush(entry.err);
        return static_cast<int>(kirimasim::embed::State::Fatal);
    }
}

extern "C" void kirima_embed_finish(void* model) {
    auto& entry = *static_cast<Entry*>(model);
    try {
        entry.instance->finish();
    } catch (const std::exception& e) {
        std::fprintf(entry.err, "kirimasim: the embedded model failed: %s\n", e.what());
        std::fflush(entry.err);
    }
}

extern "C" void kirima_embed_destroy(void* model) { delete static_cast<Entry*>(model); }
