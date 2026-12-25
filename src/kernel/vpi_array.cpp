// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Contiguous static array reads and writes (IEEE 1800-2023 38.16, 38.35).
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/c_vector.h"
#include "kirimasim/kernel/context.h"
#include "vpi_internal.h"
#include <algorithm>
#include <bit>
#include <limits>

namespace kirimasim::kernel {
namespace {
// The binding of a subarray already includes the indices to its left.
// A section is contiguous in slot order, even across descending ranges.
bool locate(VpiObjectInfo& target, const PLI_INT32* indices, std::uint32_t count,
            const SlotLayout& layout) {
    if (!indices || !count || target.dimensions.empty() || !target.type.width) return false;
    auto& slot = target.binding.slot;
    // An array in a union has its elements side by side in one of the slot.
    const std::uint64_t held = !target.overlaid ? layout.elements
                               : slot.lsb < layout.width
                                   ? (layout.width - slot.lsb) / target.type.width
                                   : 0;
    const std::uint64_t first = target.overlaid ? 0 : slot.elem;
    std::uint64_t total = 1, offset = 0;
    for (const auto& [left, right] : target.dimensions) {
        const std::int64_t index = *indices++;
        if (index < std::min(left, right) || index > std::max(left, right)) return false;
        const auto distance = [](std::int64_t a, std::int64_t b) {
            return static_cast<std::uint64_t>(std::max(a, b)) -
                   static_cast<std::uint64_t>(std::min(a, b));
        };
        const auto span = distance(left, right);
        if (span >= held / total) return false;
        total *= span + 1;
        offset = offset * (span + 1) + distance(index, left);
    }
    if (count > total - offset || first > held - total ||
        !Vpi::Impl::contains(layout, slot, target.type.width))
        return false;
    target.advance(static_cast<std::uint32_t>(offset), target.overlaid);
    target.kind = elementType(target);
    target.dimensions.clear();
    return true;
}

bool supports(const VpiObjectInfo& target, PLI_UINT32 format) {
    const int kind = target.kind;
    switch (format) {
        case vpiIntVal: return !target.type.real && target.type.width <= 32;
        case vpiShortIntVal: return kind == vpiShortIntVar || kind == vpiByteVar;
        case vpiLongIntVal:
            return kind == vpiLongIntVar || kind == vpiShortIntVar || kind == vpiByteVar;
        case vpiTimeVal: return kind == vpiTimeVar;
        case vpiRealVal: return kind == vpiRealVar;
        case vpiShortRealVal: return kind == vpiShortRealVar;
        case vpiVectorVal:
        case vpiRawTwoStateVal:
        case vpiRawFourStateVal: return !target.type.real;
        default: return false;
    }
}

std::size_t stride(PLI_UINT32 format, std::uint32_t width) {
    switch (format) {
        case vpiVectorVal: return (width - 1) / 32 + 1;
        case vpiRawTwoStateVal: return bytesFor(width);
        case vpiRawFourStateVal: return std::size_t{2} * bytesFor(width);
        default: return 1;
    }
}

bool buffer(Vpi::Impl::ArrayStorage& storage, s_vpi_arrayvalue& data, std::size_t count,
            bool allocate) {
    const auto bind = [=]<class T>(T*& pointer, std::vector<T>& space) {
        if (count > space.max_size()) return false;
        if (allocate) {
            space.resize(count);
            pointer = space.data();
        }
        return pointer != nullptr;
    };
    auto& out = data.value;
    switch (data.format) {
        case vpiIntVal: return bind(out.integers, storage.integers);
        case vpiShortIntVal: return bind(out.shortints, storage.shorts);
        case vpiLongIntVal: return bind(out.longints, storage.longs);
        case vpiTimeVal: return bind(out.times, storage.times);
        case vpiRealVal: return bind(out.reals, storage.reals);
        case vpiShortRealVal: return bind(out.shortreals, storage.floats);
        case vpiVectorVal: return bind(out.vectors, storage.vectors);
        case vpiRawTwoStateVal:
        case vpiRawFourStateVal: return bind(out.rawvals, storage.bytes);
        default: return false;
    }
}

void emit(s_vpi_arrayvalue& data, std::size_t offset, const VpiValue& value) {
    const auto first = value.words.front();
    auto bits = first.a & ~first.b;
    const auto width = value.type.width;
    if (value.type.signedValue && width < 64 && (bits >> (width - 1))) bits |= ~mask(width);
    auto& out = data.value;
    switch (data.format) {
        case vpiIntVal: out.integers[offset] = static_cast<PLI_INT32>(bits); break;
        case vpiShortIntVal: out.shortints[offset] = static_cast<PLI_INT16>(bits); break;
        case vpiLongIntVal: out.longints[offset] = static_cast<PLI_INT64>(bits); break;
        case vpiTimeVal:
            out.times[offset] = {vpiSimTime, static_cast<PLI_UINT32>(bits >> 32),
                                 static_cast<PLI_UINT32>(bits), 0.0};
            break;
        case vpiRealVal: out.reals[offset] = std::bit_cast<double>(bits); break;
        case vpiShortRealVal:
            out.shortreals[offset] = static_cast<float>(std::bit_cast<double>(bits));
            break;
        case vpiVectorVal:
            toCVector<s_vpi_vecval>(value.words, width,
                                    {out.vectors + offset, stride(data.format, width)});
            break;
        default: {
            const auto bytes = bytesFor(width);
            for (std::size_t i = 0; i < bytes; ++i) {
                const auto w = value.words[i / 8];
                const auto shift = 8 * (i % 8);
                out.rawvals[offset + i] = static_cast<PLI_BYTE8>(w.a >> shift);
                if (data.format == vpiRawFourStateVal)
                    out.rawvals[offset + bytes + i] = static_cast<PLI_BYTE8>(w.b >> shift);
            }
            break;
        }
    }
}

std::optional<VpiValue> take(Vpi::Impl& host, const s_vpi_arrayvalue& data, std::size_t offset,
                             VpiType type) {
    const auto& in = data.value;
    s_vpi_value scalar{};
    scalar.format = static_cast<int>(data.format);
    switch (data.format) {
        case vpiIntVal: scalar.value.integer = in.integers[offset]; break;
        case vpiShortIntVal:
            scalar.format = vpiIntVal;
            scalar.value.integer = in.shortints[offset];
            break;
        case vpiLongIntVal: {
            const auto n = static_cast<std::uint64_t>(in.longints[offset]);
            return VpiValue{type, {{n & mask(type.width), 0}}};
        }
        case vpiTimeVal: scalar.value.time = in.times + offset; break;
        case vpiRealVal: scalar.value.real = in.reals[offset]; break;
        case vpiShortRealVal:
            scalar.format = vpiRealVal;
            scalar.value.real = in.shortreals[offset];
            break;
        case vpiVectorVal: scalar.value.vector = in.vectors + offset; break;
        default: {
            VpiValue value{type, std::vector<W4>(wordsFor(type.width))};
            const auto bytes = bytesFor(type.width);
            for (std::size_t i = 0; i < bytes; ++i) {
                auto& word = value.words[i / 8];
                const auto group = [&](std::size_t base) {
                    return std::uint64_t{static_cast<PLI_UBYTE8>(in.rawvals[base + i])}
                           << (8 * (i % 8));
                };
                word.a |= group(offset);
                if (type.four && data.format == vpiRawFourStateVal) word.b |= group(offset + bytes);
            }
            const auto keep = mask((type.width - 1) % 64 + 1);
            value.words.back().a &= keep;
            value.words.back().b &= keep;
            return value;
        }
    }
    return host.decode(&scalar, type);
}
}  // namespace

bool Vpi::Impl::transferArray(vpiHandle handle, p_vpi_arrayvalue data, const PLI_INT32* indices,
                              PLI_UINT32 count, bool writing) {
    auto target = info(handle);
    if (errorPending) return false;
    const auto reject = [&](const char* reason) {
        fail(reason);
        return false;
    };
    const auto& at = target.binding.slot;
    if (!data || !target.binding.isSlot || at.slot.index() >= context.store().size() ||
        !locate(target, indices, count, context.store().layout(at.slot)))
        return reject("invalid VPI static array section");
    if (separate(innermost(typeOf(handle))))
        return reject("an unpacked structure or union has no value of its own");
    // From here on the target is one element.
    const bool inUnion = std::exchange(target.overlaid, false);
    if (!supports(target, data->format))
        return reject("VPI array format does not match the element type");
    const bool writable = target.binding.writable || target.binding.netWritable;
    if (writing && (!runtime || !writable || context.scheduler().inPostponed()))
        return reject("VPI array is not writable in this region");
    const PLI_UINT32 allowed =
        writing ? vpiNoDelay | vpiOneValue | vpiPropagateOff : vpiUserAllocFlag;
    if ((data->flags & ~allowed) != 0) return reject("unsupported VPI array flags");
    const auto step = stride(data->format, target.type.width);
    const auto n = (data->flags & vpiOneValue) != 0 ? 1U : count;
    if (n > std::numeric_limits<std::size_t>::max() / step ||
        !buffer(arrayValues, *data, n * step, !writing && data->flags == 0))
        return reject("invalid VPI array buffer");
    // A later invalid input must not leave a partially updated array. A
    // callback during a write may also reuse the application's input buffer.
    std::vector<VpiValue> inputs;
    if (writing) {
        inputs.reserve(n);
        for (std::uint32_t i = 0; i < n; ++i) {
            auto value = take(*this, *data, i * step, target.type);
            if (!value) return false;
            inputs.push_back(std::move(*value));
        }
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        if (writing) {
            const auto& value = inputs[n == 1 ? 0 : i];
            if ((data->flags & vpiPropagateOff) != 0 ? !writeQuietly(target, value)
                                                     : !write(target, value, vpiNoDelay))
                return false;
        } else {
            const auto value = read(target);
            if (errorPending) return false;
            emit(*data, i * step, value);
        }
        target.advance(1, inUnion);
    }
    return true;
}
}  // namespace kirimasim::kernel
