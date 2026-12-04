// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "svdpi.h"
#include <cstdint>

namespace kirimasim::driver {
enum class UvmHdl { Check, Read, Deposit, Force, Release, ReleaseRead };
/// Operates on a reflected design object. Width is the SV formal's bit width.
bool uvmHdl(UvmHdl operation, const char* path, svLogicVecVal* data, std::uint32_t width);
}  // namespace kirimasim::driver
