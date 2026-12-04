// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/dpi_scopes.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

namespace kirimasim::kernel {
class Context;

/// A C import's private stack. Each export yields to its SV caller. Calls to
/// resume must be serialized, but can come from different host threads.
class DpiTask {
public:
    struct Request {
        std::string_view name, signature;
        std::span<std::uint64_t> arguments;
        svScope scope = nullptr;
    };
    using Entry = void (*)(void*) noexcept;
    static bool supported() noexcept;
    static std::unique_ptr<DpiTask> create(Context&, svScope, const char* file, std::uint32_t line,
                                           Entry, void*) noexcept;
    ~DpiTask();
    DpiTask(const DpiTask&) = delete;
    DpiTask& operator=(const DpiTask&) = delete;

    /// True when C requests an export. Its arguments remain live until resume.
    bool resume(std::uint64_t reply = 0) noexcept;
    void cancel() noexcept;
    const DpiScopes::DisableState& disableState() const noexcept { return disable_; }
    const Request& request() const noexcept { return request_; }

private:
    struct Stack {
        std::array<std::uint64_t, 24> registers{};
        const void* bottom = nullptr;
        std::size_t size = 0;
        void* fake = nullptr;
        void* identity = nullptr;
    };
    DpiTask(Context&, svScope, const char*, std::uint32_t, Entry, void*) noexcept;
    static void run(void*) noexcept;
    static std::uint64_t yield(void*, std::string_view, std::string_view, std::span<std::uint64_t>);
    static void transfer(Stack&, Stack&, bool finished, DpiTask* foreign) noexcept;
    void arrived() noexcept;

    Context& context_;
    svScope scope_;
    const char* file_;
    std::uint32_t line_;
    Entry entry_;
    void* argument_;
    void* mapping_ = nullptr;
    std::size_t mappedSize_ = 0;
    Stack stack_;
    Stack* caller_ = nullptr;
    Request request_;
    std::uint64_t reply_ = 0;
    bool started_ = false, done_ = false;
    DpiScopes::DisableState disable_;
};
}  // namespace kirimasim::kernel
