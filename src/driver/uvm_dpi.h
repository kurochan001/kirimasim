// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/vm/dpi.h"
#include <memory>

namespace kirimasim::driver {
/// State of the optional UVM foreign functions for a single run.
class UvmDpi {
public:
    UvmDpi();
    ~UvmDpi();
    std::unique_ptr<vm::DpiFunction> bind(std::string_view name, std::string_view signature);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}  // namespace kirimasim::driver
