// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/c_vector.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/format.h"
#include "kirimasim/kernel/scan.h"
#include "kirimasim/kernel/wide.h"
#include "vpi_internal.h"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <limits>

namespace kirimasim::kernel {
namespace {
// The strength of one bit's range as s_vpi_strengthval reads it: the
// four-state value, the code of the range's 0 end and of its 1 end, each
// 1 << level (Annex K: vpiHiZ 0x01 for level 0 to vpiSupplyDrive 0x80 for
// 7), and 0 for a side the range does not reach (VPI_SPEC.md, "Strength
// values"; the readings of Icarus Verilog 13.0 on the cases probed).
s_vpi_strengthval strengthOf(StrengthRange range) {
    const auto bit = strengthValue(range);
    const PLI_INT32 logic = bit.b ? (bit.a ? vpiX : vpiZ) : (bit.a ? vpi1 : vpi0);
    const auto code = [](int level) { return PLI_INT32{1} << level; };
    return {logic,
            range.lo < 0    ? code(-range.lo)
            : range.lo == 0 ? vpiHiZ
                            : 0,
            range.hi > 0    ? code(range.hi)
            : range.hi == 0 ? vpiHiZ
                            : 0};
}
/// The range that an application gives, the same table read backwards: the
/// strength of the side that the value is on, both for x. H and L reach from
/// highz to one side.
std::optional<StrengthRange> rangeOf(const s_vpi_strengthval& given) {
    const auto level = [](PLI_INT32 code) -> std::optional<int> {
        for (int i = 0; i < 8; ++i)
            if (code == 1 << i) return i;
        return std::nullopt;
    };
    const auto low = level(given.s0), high = level(given.s1);
    const auto range = [](int lo, int hi) {
        return StrengthRange{static_cast<std::int8_t>(-lo), static_cast<std::int8_t>(hi)};
    };
    switch (given.logic) {
        case vpiZ: return StrengthRange{};
        case vpi0:
            if (low.value_or(0) != 0) return range(*low, -*low);
            break;
        case vpi1:
            if (high.value_or(0) != 0) return range(-*high, *high);
            break;
        case vpiX:
            if (low && high && *low + *high != 0) return range(*low, *high);
            break;
        case vpiL:
            if (low.value_or(0) != 0) return range(*low, 0);
            break;
        case vpiH:
            if (high.value_or(0) != 0) return range(0, *high);
            break;
        default: break;
    }
    return std::nullopt;
}
}  // namespace
// The strength range of each bit: from the strength network for a net in
// it, else strong for 0, 1 and x and highz for z, as a variable reads, or
// what VPI gave a net together with its value.
void Vpi::Impl::strengths(const VpiObjectInfo& object, const VpiValue& value,
                          std::vector<StrengthRange>& out) {
    const auto width = value.type.width;
    out.assign(width, StrengthRange{});
    auto at = object.binding.slot;
    at.width = width;
    if (object.binding.net && object.binding.isSlot && context.strengths().registered(at.slot) &&
        context.strengths().read(at, out) == StrengthError::None)
        return;
    constexpr std::int8_t strong = 6;
    for (std::uint32_t bit = 0; bit < width && bit / 64 < value.words.size(); ++bit) {
        const auto a = (value.words[bit / 64].a >> (bit % 64)) & 1U;
        const auto b = (value.words[bit / 64].b >> (bit % 64)) & 1U;
        out[bit] = b ? (a ? StrengthRange{-strong, strong} : StrengthRange{})
                     : (a ? StrengthRange{strong, strong} : StrengthRange{-strong, -strong});
    }
    if (object.binding.net && object.binding.isSlot) context.scheduler().heldStrengths(at, out);
}
bool Vpi::Impl::convert(p_vpi_value target, const VpiValue& input, ValueStorage& storage,
                        const VpiObjectInfo& object) {
    if (!target) {
        fail("missing VPI value output");
        return false;
    }
    if (target->format == vpiSuppressVal) return true;
    // The closest format of the object's type (38.15): integers read as
    // vpiIntVal and time variables as vpiTimeVal.
    if (target->format == vpiObjTypeVal)
        target->format =
            input.type.real                                            ? vpiRealVal
            : object.kind == vpiIntegerVar || object.kind == vpiIntVar ? vpiIntVal
            : object.kind == vpiAttribute && input.type.signedValue && input.type.width == 32
                ? vpiIntVal
            : object.kind == vpiTimeVar ? vpiTimeVal
            : object.scalar             ? vpiScalarVal
                                        : vpiVectorVal;
    if (input.words.empty()) {
        fail("VPI object has no readable value");
        return false;
    }
    if (target->format == vpiStrengthVal) {
        if (input.type.real) {
            fail("VPI strength value of a real object");
            return false;
        }
        std::vector<StrengthRange> ranges;
        strengths(object, input, ranges);
        storage.strengths.clear();
        for (const auto range : ranges)
            storage.strengths.push_back(strengthOf(range));
        target->value.strength = storage.strengths.data();
        return true;
    }
    if (target->format == vpiTimeVal) {
        // The value as two 32-bit integers, x and z bits as 0, as
        // vpiIntVal reads them (VPI_SPEC.md, "Time values").
        if (input.type.real || input.type.width > 64) {
            fail("VPI time value of a real object or one wider than 64 bits");
            return false;
        }
        const auto bits = input.words[0].a & ~input.words[0].b;
        storage.time = {vpiSimTime, static_cast<PLI_UINT32>(bits >> 32),
                        static_cast<PLI_UINT32>(bits), 0.0};
        target->value.time = &storage.time;
        return true;
    }
    if (target->format == vpiRealVal) {
        target->value.real = input.type.real ? std::bit_cast<double>(input.words[0].a)
                                             : wide::toReal(input.words.data(), input.type.width,
                                                            input.type.signedValue);
        return true;
    }
    if (input.type.real && target->format == vpiStringVal) {
        char text[64];
        const auto number = std::bit_cast<double>(input.words[0].a);
        const auto result =
            std::to_chars(text, text + sizeof text, number, std::chars_format::general, 16);
        if (result.ec != std::errc{}) {
            fail("cannot format a real VPI value");
            return false;
        }
        storage.text.assign(text, result.ptr);
        target->value.str = storage.text.data();
        return true;
    }
    VpiValue value = input;
    if (value.type.real) {
        value.type = {64, false, true, false};
        value.words.resize(1);
        wide::fromReal(value.words.data(), 64, std::bit_cast<double>(input.words[0].a), false);
    }
    if (target->format == vpiIntVal) {
        auto bits = static_cast<std::uint32_t>(value.words[0].a & ~value.words[0].b);
        if (value.type.signedValue && value.type.width < 32 &&
            ((bits >> (value.type.width - 1)) & 1U) != 0)
            bits |= ~static_cast<std::uint32_t>(mask(value.type.width));
        target->value.integer = static_cast<std::int32_t>(bits);
        return true;
    }
    if (target->format == vpiScalarVal) {
        const auto a = value.words[0].a & 1U, b = value.words[0].b & 1U;
        target->value.scalar = b ? (a ? vpiX : vpiZ) : (a ? vpi1 : vpi0);
        if (target->value.scalar == vpiX && object.binding.net) {
            // An x that reaches from highz to one side only (28.11).
            std::vector<StrengthRange> ranges;
            strengths(object, input, ranges);
            if (ranges.front().lo == 0) target->value.scalar = vpiH;
            if (ranges.front().hi == 0) target->value.scalar = vpiL;
        }
        return true;
    }
    if (target->format == vpiVectorVal) {
        storage.vector.assign((value.type.width - 1) / 32 + 1, {});
        toCVector<s_vpi_vecval>(value.words, value.type.width, storage.vector);
        target->value.vector = storage.vector.data();
        return true;
    }
    if (target->format == vpiStringVal) {
        storage.text = wide::toText(value.words.data(), value.type.width);
        target->value.str = storage.text.data();
        return true;
    }
    char conversion = 0;
    switch (target->format) {
        case vpiBinStrVal: conversion = 'b'; break;
        case vpiOctStrVal: conversion = 'o'; break;
        case vpiHexStrVal: conversion = 'h'; break;
        case vpiDecStrVal: conversion = 'd'; break;
        default: fail("unsupported VPI value format"); return false;
    }
    std::vector<std::uint64_t> words;
    words.reserve(value.words.size() * 2);
    for (const auto w : value.words) {
        words.push_back(w.a);
        words.push_back(w.b);
    }
    FormatSpec spec;
    spec.conv = conversion;
    spec.width = conversion == 'd' ? 0 : -1;
    storage.text = formatInt({words.data(), value.type.width, true, value.type.signedValue}, spec);
    target->value.str = storage.text.data();
    return true;
}
std::optional<VpiValue> Vpi::Impl::decode(p_vpi_value input, VpiType type) {
    if (type.text) {
        // The only value of a string is its text (38.15).
        if (!input || input->format != vpiStringVal || !input->value.str) {
            fail("a string takes a value of vpiStringVal");
            return std::nullopt;
        }
        return VpiValue{type, {{context.strings().intern(input->value.str), 0}}};
    }
    if (!input || type.width == 0) {
        fail("missing VPI value or writable type");
        return std::nullopt;
    }
    VpiValue out{type, std::vector<W4>(wide::chunks(type.width))};
    if (input->format == vpiStrengthVal) {
        // 38.34: not of a vector.
        if (type.real || type.width != 1 || !input->value.strength) {
            fail("vpiStrengthVal writes a scalar only");
            return std::nullopt;
        }
        out.strength = rangeOf(*input->value.strength);
        if (!out.strength) {
            fail("the value and the strengths of a vpiStrengthVal do not agree");
            return std::nullopt;
        }
        out.words[0] = strengthValue(*out.strength);
        if (!type.four) out.words[0] = {out.words[0].a & ~out.words[0].b, 0};
        return out;
    }
    if (input->format == vpiTimeVal) {
        // A vpiSimTime number cut to the object's width (VPI_SPEC.md,
        // "Time values").
        if (type.real || type.width > 64 || !input->value.time ||
            input->value.time->type != vpiSimTime) {
            fail(
                "VPI time value needs a vpiSimTime time and an integral object of 64 bits or less");
            return std::nullopt;
        }
        out.words[0].a = (std::uint64_t{input->value.time->high} << 32) | input->value.time->low;
        out.words[0].a &= mask(type.width);
        return out;
    }
    if (type.real) {
        if (input->format == vpiStringVal) {
            fail("VPI string write to a real object");
            return std::nullopt;
        }
        if (input->format == vpiRealVal)
            out.words[0].a = std::bit_cast<std::uint64_t>(input->value.real);
        else {
            auto integral = decode(input, {64, true, true, false});
            if (!integral) return std::nullopt;
            out.words[0].a =
                std::bit_cast<std::uint64_t>(wide::toReal(integral->words.data(), 64, true));
        }
        return out;
    }
    switch (input->format) {
        case vpiIntVal: {
            const auto value = static_cast<std::int64_t>(input->value.integer);
            for (auto& word : out.words)
                word.a = value < 0 ? UINT64_MAX : 0;
            out.words[0].a = static_cast<std::uint64_t>(value);
            break;
        }
        case vpiScalarVal: {
            const auto v = input->value.scalar;
            const bool weak = v == vpiH || v == vpiL;
            if (v != vpi0 && v != vpi1 && v != vpiX && v != vpiZ && !weak) {
                fail("invalid VPI scalar encoding");
                return std::nullopt;
            }
            out.words[0] = {static_cast<std::uint64_t>(v == vpi1 || v == vpiX || weak),
                            static_cast<std::uint64_t>(v == vpiX || v == vpiZ || weak)};
            if (weak && type.width == 1)
                out.strength = rangeOf({v, vpiStrongDrive, vpiStrongDrive});
            break;
        }
        case vpiVectorVal: {
            if (!input->value.vector) {
                fail("missing VPI vector buffer");
                return std::nullopt;
            }
            fromCVector<s_vpi_vecval>({input->value.vector, (type.width - 1U) / 32U + 1U},
                                      type.width, out.words);
            break;
        }
        case vpiRealVal:
            wide::fromReal(out.words.data(), type.width, input->value.real, type.four);
            break;
        case vpiStringVal:
            if (!input->value.str) {
                fail("missing VPI string");
                return std::nullopt;
            }
            wide::fromText(out.words.data(), type.width, input->value.str);
            break;
        case vpiBinStrVal:
        case vpiOctStrVal:
        case vpiDecStrVal:
        case vpiHexStrVal: {
            if (!input->value.str) {
                fail("missing VPI numeric string");
                return std::nullopt;
            }
            const char conv = input->format == vpiBinStrVal   ? 'b'
                              : input->format == vpiOctStrVal ? 'o'
                              : input->format == vpiDecStrVal ? 'd'
                                                              : 'h';
            // The whole string is the number: the scanner below stops at
            // the first character it cannot take, so a string with one
            // further on would give the digits before it (VPI_SPEC.md).
            const std::string_view text = input->value.str;
            const std::string_view digits = conv == 'b'   ? "01"
                                            : conv == 'o' ? "01234567"
                                            : conv == 'd' ? "0123456789"
                                                          : "0123456789abcdefABCDEF";
            const auto belongs = [&](char c) {
                return digits.find(c) != std::string_view::npos ||
                       std::string_view("xXzZ?_").find(c) != std::string_view::npos;
            };
            const std::string_view body =
                conv == 'd' && !text.empty() && (text[0] == '-' || text[0] == '+') ? text.substr(1)
                                                                                   : text;
            if (body.empty() || !std::ranges::all_of(body, belongs)) {
                fail("invalid VPI numeric string");
                return std::nullopt;
            }
            std::vector<ScanValue> values;
            const std::uint32_t width = type.width;
            if (scanString(input->value.str, std::string("%") + conv, values,
                           std::span(&width, 1)) != 1) {
                fail("invalid VPI numeric string");
                return std::nullopt;
            }
            const auto& value = values[0];
            if (value.fill) {
                std::fill(out.words.begin(), out.words.end(), value.bits);
            } else {
                std::copy_n(value.wide.begin(), std::min(value.wide.size(), out.words.size()),
                            out.words.begin());
                if (value.negative) wide::neg(out.words.data(), out.words.data(), type.width);
            }
            break;
        }
        default: fail("unsupported VPI input value format"); return std::nullopt;
    }
    if (!type.four)
        for (auto& word : out.words) {
            word.a &= ~word.b;
            word.b = 0;
        }
    out.words.back().a &= mask(type.width % 64 == 0 ? 64 : type.width % 64);
    out.words.back().b &= mask(type.width % 64 == 0 ? 64 : type.width % 64);
    return out;
}
bool Vpi::Impl::timeFormat(p_vpi_time time) {
    if (!time) {
        fail("VPI time request needs a time descriptor");
        return false;
    }
    if (time->type != vpiSimTime && time->type != vpiScaledRealTime) {
        fail("unsupported or suppressed VPI time type");
        return false;
    }
    return true;
}
std::optional<std::uint64_t> Vpi::Impl::delay(p_vpi_time time, int unit) {
    if (!timeFormat(time)) return std::nullopt;
    if (time->type == vpiSimTime) return (std::uint64_t{time->high} << 32) | time->low;
    const long double ticks =
        static_cast<long double>(time->real) * std::pow(10.0L, unit - precision);
    const auto rounded = std::round(ticks);
    if (!std::isfinite(ticks) || rounded < 0 || rounded >= std::ldexp(1.0L, 64)) {
        runtimeFailure("VPI scaled time overflow");
        return std::nullopt;
    }
    return static_cast<std::uint64_t>(rounded);
}
// The region of each time callback (VPI_SPEC.md, "Time callbacks in every
// region"; IEEE 1800-2023 4.4 and 38.36.2).
std::optional<Region> Vpi::Impl::callbackRegion(int reason) noexcept {
    switch (reason) {
        case cbAfterDelay:
        case cbAtStartOfSimTime: return Region::PreActive;
        case cbNBASynch: return Region::PreNba;
        case cbReadWriteSynch: return Region::PostNba;
        case cbAtEndOfSimTime: return Region::PrePostponed;
        case cbReadOnlySynch: return Region::Postponed;
        default: return std::nullopt;
    }
}
// The delay from now of a time callback, or nothing with the reason set.
// Start and end of a time slot take an absolute time, the others a delay;
// the one place that decides which callbacks can no longer run.
std::optional<std::uint64_t> Vpi::Impl::callbackDelay(int reason, p_vpi_time time, int unit) {
    auto ticks = delay(time, unit);
    if (!ticks) return std::nullopt;
    const auto& scheduler = context.scheduler();
    if (reason == cbAtStartOfSimTime || reason == cbAtEndOfSimTime) {
        if (*ticks < scheduler.time()) {
            fail("VPI callback time earlier than the current time");
            return std::nullopt;
        }
        *ticks -= scheduler.time();
    }
    if (*ticks != 0) return ticks;
    if (scheduler.inPostponed()) {
        fail("same-slot VPI callback from read-only region");
        return std::nullopt;
    }
    if (reason == cbAtStartOfSimTime && scheduler.slotBegun() && startCallbacks == 0) {
        fail("start-of-time-slot VPI callback after the time slot began");
        return std::nullopt;
    }
    return ticks;
}
}  // namespace kirimasim::kernel
