// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <map>
#include <memory>
#include <string>
#include <utility>

#include "dpi_loader.h"
#include "kirimasim/vm/dpi.h"
// kirimasim: banned-ok the header of the --uvm-dpi provider (CLI.md 2.2)
#include "uvm_dpi.h"

namespace kirimasim::driver {
class DpiCalls final : public vm::DpiImports {
public:
    explicit DpiCalls(const DpiLibraries& libraries, bool uvm = false)
        : libraries_(libraries), uvm_(uvm ? std::make_unique<UvmDpi>() : nullptr) {}
    const vm::DpiFunction* bind(std::string_view name, std::string_view signature) override;

private:
    const DpiLibraries& libraries_;
    std::unique_ptr<UvmDpi> uvm_;
    std::map<std::pair<std::string, std::string>, std::unique_ptr<vm::DpiFunction>> bound_;
};
}  // namespace kirimasim::driver
