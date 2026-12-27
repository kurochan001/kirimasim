// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "dpi_layout.h"
#include "kirimasim/kernel/c_vector.h"
#include "kirimasim/kernel/dpi_array.h"
#include "kirimasim/kernel/dpi_task.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/vm/dpi.h"
#include <deque>
#include <exception>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace kirimasim::vm::detail {
using kernel::W4;
struct DpiVector {
    std::vector<svBitVecVal> two;
    std::vector<svLogicVecVal> four;

    void* prepare(char code, unsigned width, std::span<const W4> source) {
        const auto count = (width - 1U) / 32U + 1U;
        if (code == 'B') {
            two.resize(count);
            if (!source.empty()) kernel::toCVector<svBitVecVal>(source, width, two);
            return two.data();
        }
        four.resize(count);
        if (!source.empty()) kernel::toCVector<svLogicVecVal>(source, width, four);
        return four.data();
    }
    std::vector<W4> result(unsigned width) const {
        std::vector<W4> words(kernel::wordsFor(width));
        if (!two.empty())
            kernel::fromCVector<svBitVecVal>(two, width, words);
        else
            kernel::fromCVector<svLogicVecVal>(four, width, words);
        return words;
    }
};

struct DpiArguments {
    const std::vector<DpiArgument>* formals = nullptr;
    std::vector<DpiValue> values;
    // Own the source strings through copy-out. C may return an argument
    // pointer, and interning another string can relocate the kernel pool.
    std::deque<std::string> strings;
    std::vector<DpiVector> vectors;
    std::vector<std::optional<kernel::DpiOpenArray>> arrays;
    std::vector<DpiLayout> dynamic;  ///< Of arguments whose size this call gives.

    const DpiLayout& layout(std::size_t i) const {
        const auto& fixed = (*formals)[i].layout;
        return fixed.known() ? fixed : dynamic[i];
    }
};
// The C ABI runs on the foreign stack. Dispatch each SV export on the
// scheduler stack, including when another import is nested in its body.
struct ForeignTaskCall {
    const DpiFunction& function;
    std::span<DpiValue> arguments;
    DpiValue result{};
    std::exception_ptr error{};
    static void run(void* opaque) noexcept {
        auto& call = *static_cast<ForeignTaskCall*>(opaque);
        try {
            call.result = call.function.call(call.arguments);
        } catch (...) {
            call.error = std::current_exception();
        }
    }
};

// The exported SV activation owns its suspended importer. Destruction unwinds
// the C frame while its argument arrays and returned strings are still live.
struct PendingDpi {
    PendingDpi(const sir::Instr& in, const DpiFunction& function, const char* fileName)
        : site(in), file(fileName), call{function, {}} {}
    const sir::Instr& site;
    const char* file;
    DpiArguments arguments;
    ForeignTaskCall call;
    std::set<std::string, std::less<>> returnedStrings;
    std::unique_ptr<kernel::DpiTask> fiber;
};
}  // namespace kirimasim::vm::detail
