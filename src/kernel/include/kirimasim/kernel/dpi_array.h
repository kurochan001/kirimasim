// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/w4.h"
#include "svdpi.h"
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace kirimasim::kernel {
struct DpiRange {
    int left, right;
    // Dynamic dimensions always grow up from zero, even when empty
    // (0 to -1) or a singleton (0 to 0). See 20.7 and H.12.
    bool dynamic = false;
    int increment() const noexcept { return !dynamic && left >= right ? 1 : -1; }
    int low() const noexcept { return increment() < 0 ? left : right; }
    int high() const noexcept { return increment() < 0 ? right : left; }
    std::size_t size() const noexcept {
        return static_cast<std::size_t>(std::int64_t{high()} - low() + 1);
    }
};

/// The size and the alignment of the C object of one value (H.7.4), by its
/// type code (SIR_SPEC.md, "DPI-C scalar function calls") and packed width,
/// or 0 for no such code.
std::size_t dpiObjectBytes(char code, std::uint32_t width) noexcept;
std::size_t dpiObjectAlignment(char code) noexcept;
/// Writes and reads such an object. The word of a string or a chandle is
/// its address.
void writeDpiObject(char code, std::uint32_t width, std::span<const W4> words,
                    std::byte* object) noexcept;
void readDpiObject(char code, std::uint32_t width, const std::byte* object,
                   std::span<W4> words) noexcept;

/// The place that C gives an element in one dimension, by its position in SV,
/// which runs from the declared left bound to the right one: C has the lowest
/// index first (H.7.6).
inline std::size_t dpiPosition(const DpiRange& range, std::size_t position) noexcept {
    return range.left <= range.right || range.dynamic ? position : range.size() - 1 - position;
}

/// Call-owned, suitably aligned C storage of the elements of an array, or of
/// one element without ranges. C dimensions run from low to high.
class DpiOpenArray {
public:
    DpiOpenArray(char element, std::uint32_t width, std::vector<DpiRange> ranges);
    /// Of structures of this size, which only their addresses reach (H.12.7).
    DpiOpenArray(std::size_t elementBytes, std::vector<DpiRange> ranges);
    int rank() const noexcept { return static_cast<int>(ranges_.size()); }
    const DpiRange* range(int dimension) const noexcept;
    int byteSize() const noexcept;
    void* data() noexcept;
    void* element(std::span<const int> indices) noexcept;
    void* element(int first, std::va_list& rest) noexcept;
    char code() const noexcept { return code_; }
    std::size_t elementBytes() const noexcept { return stride_; }

private:
    void allocate();
    char code_ = 0;  ///< 0 for a structure.
    DpiRange packed_{0, 0};
    std::vector<DpiRange> ranges_;
    std::size_t stride_ = 0;
    std::vector<std::byte> storage_;  ///< Aligned by operator new for any C object.
    template <class Next> void* locate(Next next) noexcept;
};
}  // namespace kirimasim::kernel
