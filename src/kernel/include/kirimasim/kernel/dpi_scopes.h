// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/vpi.h"
#include "svdpi.h"
#include <map>
#include <span>
#include <string_view>

namespace kirimasim::kernel {
class Context;

class DpiScopes {
public:
    using ExportCall = std::uint64_t (*)(void*, std::string_view, std::string_view,
                                         std::span<std::uint64_t>);
    struct DisableState {
        bool disabled = false;
        bool acknowledged = false;
        bool calledExport = false;
    };
    struct Caller {
        svScope scope = nullptr;
        const char* file = nullptr;
        int line = 0;
        void* activation = nullptr;
        ExportCall invoke = nullptr;
        DisableState* disable = nullptr;
    };

    /// Installs a declaring scope for this call and restores the enclosing caller on return.
    class Entry {
    public:
        Entry(Context&, svScope, const char* file, std::uint32_t line, void* activation = nullptr,
              ExportCall invoke = nullptr, DisableState* disable = nullptr);
        ~Entry();
        Entry(const Entry&) = delete;
        Entry& operator=(const Entry&) = delete;

    private:
        Vpi::Entry active_;
        DpiScopes& scopes_;
        Caller previous_;
    };

    static std::uint64_t invokeExport(const char* name, const char* signature, std::uint64_t* args,
                                      std::size_t count);
    svScope declare(std::string_view);
    void reflect(std::string_view, vpiHandle);
    vpiHandle reflected(svScope) const;
    svScope lookup(std::string_view);
    const char* name(svScope) const;
    svScope select(svScope);
    bool put(svScope, void* key, void* value);
    void* get(svScope, void* key) const;
    [[nodiscard]] const Caller& caller() const { return caller_; }

private:
    struct Scope {
        const std::string* name;
        vpiHandle object = nullptr;
        std::map<void*, void*> userData;
    };
    std::map<std::string, Scope, std::less<>> names_;
    std::map<svScope, Scope*> handles_;
    Caller caller_;
};
}  // namespace kirimasim::kernel
