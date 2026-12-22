// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "kirimasim/kernel/dump.h"

namespace kirimasim::driver {
/// Own the private output until the writer has closed it. Only an
/// explicit request for waveform identity needs this extra pass.
class WaveCapture {
public:
    WaveCapture() = default;
    WaveCapture(const WaveCapture&) = delete;
    WaveCapture& operator=(const WaveCapture&) = delete;
    ~WaveCapture();
    void attach(kernel::Dump& dump, const std::string& result, const std::string& coverage,
                const std::string& log);
    /// Absent for a failed publication, empty for a published file without
    /// a digest, and otherwise the SHA-256 of the published bytes.
    std::optional<std::string> publish(const kernel::Dump& dump) const;

private:
    std::vector<std::string> reserved_;
    std::string directory_, file_, target_;
    std::string prepare(const std::string& name);
};

}  // namespace kirimasim::driver
