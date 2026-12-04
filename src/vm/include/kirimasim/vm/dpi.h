// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace kirimasim::vm {
/// Scalar storage for one call. A real carries its IEEE bits and a logic
/// carries its H.10.1.1 code. String and handle pointers live through the call.
struct DpiValue {
    std::uint64_t bits = 0;
    const char* text = nullptr;
    void* handle = nullptr;
    std::uint32_t width = 0;  ///< Packed vector width when handle points to its canonical words.
};

class DpiFunction {
public:
    virtual ~DpiFunction() = default;
    virtual DpiValue call(std::span<DpiValue> args) const = 0;
};

class DpiImports {
public:
    virtual ~DpiImports() = default;
    /// A successful binding remains valid for this run.
    virtual const DpiFunction* bind(std::string_view name, std::string_view signature) = 0;
};
}  // namespace kirimasim::vm
