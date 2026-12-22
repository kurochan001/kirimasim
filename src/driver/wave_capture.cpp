// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "wave_capture.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <unistd.h>
#include <utility>

#include "kirimasim/analysis/tables.h"

namespace kirimasim::driver {
namespace {
// Check again at publication in case a destination has changed since
// $dumpvars. A device, pipe or link must not be replaced by rename.
bool regularDestination(const std::filesystem::path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    return status.type() == std::filesystem::file_type::not_found ||
           (std::filesystem::is_regular_file(status) && ::access(path.c_str(), W_OK) == 0);
}

// Read in bounded chunks after the writer has made its final seeks and
// closed the private file, before another run can reuse the output path.
std::string waveDigest(const std::string& file) {
    std::unique_ptr<std::FILE, decltype(&std::fclose)> in(std::fopen(file.c_str(), "rb"),
                                                          std::fclose);
    if (!in) return {};
    analysis::Sha256 hash;
    std::array<char, 65536> bytes;
    while (const auto n = std::fread(bytes.data(), 1, bytes.size(), in.get()))
        hash.update({bytes.data(), n});
    if (!std::feof(in.get()) || std::ferror(in.get())) return {};
    constexpr std::string_view hex = "0123456789abcdef";
    std::string result;
    for (const auto byte : hash.finish()) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

}  // namespace

WaveCapture::~WaveCapture() {
    if (!file_.empty()) std::remove(file_.c_str());
    if (!directory_.empty()) ::rmdir(directory_.c_str());
}

void WaveCapture::attach(kernel::Dump& dump, const std::string& result, const std::string& coverage,
                         const std::string& log) {
    for (const auto& path : {result, result + ".tmp", coverage, log}) {
        if (path.empty()) continue;
        std::error_code ec;
        auto absolute = std::filesystem::absolute(path, ec);
        if (ec) continue;
        auto canonical = std::filesystem::weakly_canonical(absolute, ec);
        if (!ec) reserved_.push_back(canonical.string());
    }
    dump.setWriterPath(
        [](void* frame, const std::string& name) {
            return static_cast<WaveCapture*>(frame)->prepare(name);
        },
        this);
}

std::string WaveCapture::prepare(const std::string& name) {
    namespace fs = std::filesystem;
    if (name.empty() || !directory_.empty()) return {};
    std::error_code ec;
    const auto path = fs::absolute(name, ec);
    if (ec || path.filename().empty() || !regularDestination(path)) return {};
    const auto parent = fs::canonical(path.parent_path(), ec);
    if (ec) return {};
    target_ = (parent / path.filename()).string();
    if (std::ranges::find(reserved_, target_) != reserved_.end()) return {};
    auto pattern = (parent / ".kirimasim-wave-XXXXXX").string();
    if (!mkdtemp(pattern.data())) return {};
    directory_ = std::move(pattern);
    file_ = (fs::path(directory_) / "trace").string();
    return file_;
}

std::optional<std::string> WaveCapture::publish(const kernel::Dump& dump) const {
    if (dump.writtenPath().empty()) return std::nullopt;
    std::string hash;
    if (dump.finalized() && !dump.limited()) {
        hash = waveDigest(file_);
        if (hash.empty())
            std::fprintf(stderr, "kirimasim: warning: cannot hash waveform '%s'\n",
                         target_.c_str());
    }
    if (!dump.finalized() || !regularDestination(target_) ||
        std::rename(file_.c_str(), target_.c_str()) != 0) {
        std::fprintf(stderr, "kirimasim: warning: cannot publish waveform '%s'\n", target_.c_str());
        return std::nullopt;
    }
    return hash;
}

}  // namespace kirimasim::driver
