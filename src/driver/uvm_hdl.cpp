// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "uvm_hdl.h"
#include "kirimasim/kernel/vpi.h"
#include "kirimasim/kernel/vpi_host.h"
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace kirimasim::driver {
namespace {
int dataWidth(vpiHandle object) {
    // The integral nets and variables, by their types (VPI_SPEC.md,
    // "Objects and iteration"), and their bits.
    switch (vpi_get(vpiType, object)) {
        case vpiReg:
        case vpiNet:
        case vpiBitNet:
        case vpiByteNet:
        case vpiShortIntNet:
        case vpiIntNet:
        case vpiLongIntNet:
        case vpiIntegerNet:
        case vpiTimeNet:
        case vpiEnumNet:
        case vpiStructNet:
        case vpiUnionNet:
        case vpiPackedArrayNet:
        case vpiMemoryWord:
        case vpiIntegerVar:
        case vpiBitVar:
        case vpiByteVar:
        case vpiShortIntVar:
        case vpiIntVar:
        case vpiLongIntVar:
        case vpiTimeVar:
        case vpiEnumVar:
        case vpiPackedArrayVar:
        case vpiRegBit:
        case vpiNetBit: return vpi_get(vpiSize, object);
        // An unpacked one has no value of its own.
        case vpiStructVar:
        case vpiUnionVar: return vpi_get(vpiVector, object) ? vpi_get(vpiSize, object) : 0;
        default: return 0;
    }
}
bool transfer(UvmHdl op, vpiHandle object, svLogicVecVal* data, std::uint32_t width) {
    if (op == UvmHdl::Check) return true;
    const int size = dataWidth(object);
    if (size <= 0 || (op != UvmHdl::Release && (!data || std::cmp_greater(size, width))))
        return false;
    s_vpi_value value{};
    value.format = vpiVectorVal;
    if (op != UvmHdl::Read) {
        const bool release = op == UvmHdl::Release || op == UvmHdl::ReleaseRead;
        value.value.vector = data;
        vpi_put_value(object, release ? nullptr : &value, nullptr,
                      release               ? vpiReleaseFlag
                      : op == UvmHdl::Force ? vpiForceFlag
                                            : vpiNoDelay);
        if (vpi_chk_error(nullptr)) return false;
    }
    if (op == UvmHdl::Read || op == UvmHdl::ReleaseRead) {
        vpi_get_value(object, &value);
        if (vpi_chk_error(nullptr) || !value.value.vector) return false;
        const auto words = SV_PACKED_DATA_NELEMS(size);
        std::copy_n(value.value.vector, words, data);
        std::fill(data + words, data + SV_PACKED_DATA_NELEMS(width), svLogicVecVal{});
    }
    return true;
}
/// The object of a path, whose last index may be a part-select. Such a name is
/// none of VPI's, so the vector is found by its name and the part by its bounds.
vpiHandle named(std::string path) {
    const auto open = path.rfind('['), colon = path.rfind(':');
    if (!path.ends_with(']') || open == std::string::npos || colon == std::string::npos ||
        colon < open)
        return vpi_handle_by_name(path.data(), nullptr);
    std::int64_t left = 0, right = 0;
    const auto number = [&](std::size_t from, std::size_t to, std::int64_t& value) {
        const auto* last = path.data() + to;
        const auto [end, error] = std::from_chars(path.data() + from, last, value);
        return error == std::errc{} && end == last;
    };
    if (!number(open + 1, colon, left) || !number(colon + 1, path.size() - 1, right))
        return nullptr;
    path.resize(open);
    const auto whole = vpi_handle_by_name(path.data(), nullptr);
    const auto part = whole ? kernel::vpiPartOf(whole, left, right) : nullptr;
    if (whole) vpi_release_handle(whole);
    return part;
}
}  // namespace

bool uvmHdl(UvmHdl operation, const char* path, svLogicVecVal* data, std::uint32_t width) {
    if (!path || !*path) return false;
    if (std::string_view{path}.starts_with("$root.")) path += 6;
    const auto object = named(path);
    if (!object) return false;
    const bool ok = transfer(operation, object, data, width);
    vpi_release_handle(object);
    return ok;
}
}  // namespace kirimasim::driver
