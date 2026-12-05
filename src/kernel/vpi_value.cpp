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
#include <cmath>
#include <limits>

namespace kirimasim::kernel {
bool Vpi::Impl::convert(p_vpi_value target, const VpiValue& input,
                        std::vector<s_vpi_vecval>& storage, std::string& text,
                        const VpiObjectInfo& object) {
    if (!target) {
        fail("missing VPI value output");
        return false;
    }
    if (target->format == vpiSuppressVal) return true;
    if (target->format == vpiObjTypeVal)
        target->format = input.type.real                ? vpiRealVal
                         : object.kind == vpiIntegerVar ? vpiIntVal
                         : object.scalar                ? vpiScalarVal
                                                        : vpiVectorVal;
    if (input.words.empty()) {
        fail("VPI object has no readable value");
        return false;
    }
    if (target->format == vpiRealVal) {
        target->value.real = input.type.real ? std::bit_cast<double>(input.words[0].a)
                                             : wide::toReal(input.words.data(), input.type.width,
                                                            input.type.signedValue);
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
        return true;
    }
    if (target->format == vpiVectorVal) {
        storage.assign((value.type.width - 1) / 32 + 1, {});
        toCVector<s_vpi_vecval>(value.words, value.type.width, storage);
        target->value.vector = storage.data();
        return true;
    }
    if (target->format == vpiStringVal) {
        text = wide::toText(value.words.data(), value.type.width);
        target->value.str = text.data();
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
    text = formatInt({words.data(), value.type.width, true, value.type.signedValue}, spec);
    target->value.str = text.data();
    return true;
}
std::optional<VpiValue> Vpi::Impl::decode(p_vpi_value input, VpiType type) {
    if (!input || type.width == 0) {
        fail("missing VPI value or writable type");
        return std::nullopt;
    }
    VpiValue out{type, std::vector<W4>(wide::chunks(type.width))};
    if (type.real) {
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
            if (v != vpi0 && v != vpi1 && v != vpiX && v != vpiZ) {
                fail("invalid VPI scalar encoding");
                return std::nullopt;
            }
            out.words[0] = {static_cast<std::uint64_t>(v == vpi1 || v == vpiX),
                            static_cast<std::uint64_t>(v == vpiX || v == vpiZ)};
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
