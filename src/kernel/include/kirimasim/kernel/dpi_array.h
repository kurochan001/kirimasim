// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/w4.h"
#include "svdpi.h"
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>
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

/// Call-owned, suitably aligned C storage. C dimensions run from low to high;
/// SV storage runs from the declared left bound to the right bound.
class DpiOpenArray {
public:
    DpiOpenArray(char element, std::uint32_t width, std::vector<DpiRange> ranges);
    int rank() const noexcept { return static_cast<int>(ranges_.size()); }
    const DpiRange* range(int dimension) const noexcept;
    int byteSize() const noexcept;
    void* data() noexcept;
    void* element(std::span<const int> indices) noexcept;
    void* element(int first, std::va_list& rest) noexcept;
    char code() const noexcept { return code_; }
    std::size_t elementBytes() const noexcept { return stride_; }
    void setFromSV(std::size_t svIndex, std::span<const W4> words);
    void getForSV(std::size_t svIndex, std::span<W4> words);

private:
    char code_;
    DpiRange packed_;
    std::vector<DpiRange> ranges_;
    std::size_t stride_ = 0, bytes_ = 0;
    using Storage =
        std::variant<std::vector<std::uint8_t>, std::vector<std::uint16_t>,
                     std::vector<std::uint32_t>, std::vector<std::uint64_t>, std::vector<float>,
                     std::vector<double>, std::vector<svLogicVecVal>>;
    Storage storage_;
    std::byte* fromSVIndex(std::size_t index);
    template <class Next> void* locate(Next next) noexcept;
};
}  // namespace kirimasim::kernel
