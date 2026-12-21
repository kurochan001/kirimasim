// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/dpi_scopes.h"
#include "kirimasim/kernel/context.h"
#include "vpi_internal.h"
#include <limits>
#include <stdexcept>
#include <utility>

namespace kirimasim::kernel {
svScope DpiScopes::declare(std::string_view name) {
    if (const auto existing = names_.find(name); existing != names_.end()) return &existing->second;
    auto it = names_.try_emplace(std::string(name)).first;
    it->second.name = &it->first;
    try {
        handles_.emplace(&it->second, &it->second);
    } catch (...) {
        names_.erase(it);
        throw;
    }
    return &it->second;
}
void DpiScopes::reflect(std::string_view name, vpiHandle object) {
    auto* scope = static_cast<Scope*>(declare(name));
    scope->object = object;
}
vpiHandle DpiScopes::reflected(svScope scope) const {
    const auto target = handles_.find(scope);
    return target == handles_.end() ? nullptr : target->second->object;
}
svScope DpiScopes::lookup(std::string_view key) {
    const auto name = names_.find(key);
    return name == names_.end() ? nullptr : &name->second;
}
const char* DpiScopes::name(svScope scope) const {
    const auto target = handles_.find(scope);
    return target == handles_.end() ? nullptr : target->second->name->c_str();
}
svScope DpiScopes::select(svScope scope) {
    if (!handles_.contains(scope)) return nullptr;
    return std::exchange(caller_.scope, scope);
}
bool DpiScopes::put(svScope scope, void* key, void* value) {
    const auto target = handles_.find(scope);
    if (target == handles_.end() || !value) return false;
    target->second->userData.insert_or_assign(key, value);
    return true;
}
void* DpiScopes::get(svScope scope, void* key) const {
    const auto target = handles_.find(scope);
    if (target == handles_.end()) return nullptr;
    const auto& data = target->second->userData;
    const auto it = data.find(key);
    return it == data.end() ? nullptr : it->second;
}
DpiScopes::Entry::Entry(Context& context, svScope scope, const char* file, std::uint32_t line,
                        void* activation, ExportCall invoke, DisableState* disable)
    : active_(context), scopes_(context.dpiScopes()), previous_(scopes_.caller_) {
    scopes_.caller_ = {
        scope,      file,   line <= std::numeric_limits<int>::max() ? static_cast<int>(line) : 0,
        activation, invoke, disable};
}
DpiScopes::Entry::~Entry() { scopes_.caller_ = previous_; }
// Private entry used by the generated C linkage adapters. A foreign
// callback can reenter SV only while its import activation still exists.
std::uint64_t DpiScopes::invokeExport(const char* name, const char* signature, std::uint64_t* args,
                                      std::size_t count) {
    const auto ctx = vpiContext();
    if (!ctx || !name || !signature || (!args && count)) return 0;
    const auto caller = ctx->dpiScopes().caller();
    if (caller.disable && caller.disable->disabled) {
        caller.disable->calledExport = true;
        return signature[0] == 'T' ? 1 : 0;
    }
    return caller.invoke ? caller.invoke(caller.activation, name, signature, {args, count}) : 0;
}

}  // namespace kirimasim::kernel

using kirimasim::kernel::vpiContext;

extern "C" const char* svDpiVersion(void) { return "1800-2005"; }
extern "C" svScope svGetScope(void) {
    const auto ctx = vpiContext();
    return ctx ? ctx->dpiScopes().caller().scope : nullptr;
}
extern "C" svScope svSetScope(svScope target) {
    const auto ctx = vpiContext();
    return ctx ? ctx->dpiScopes().select(target) : nullptr;
}
extern "C" const char* svGetNameFromScope(svScope target) {
    const auto ctx = vpiContext();
    return ctx ? ctx->dpiScopes().name(target) : nullptr;
}
extern "C" svScope svGetScopeFromName(const char* name) {
    const auto ctx = vpiContext();
    return ctx && name ? ctx->dpiScopes().lookup(name) : nullptr;
}
namespace {
// H.13. Keep the reflected object as the only source of scope time
// information. The null scope always denotes the simulation unit.
bool timeScope(svScope scope, vpiHandle& handle) {
    const auto ctx = vpiContext();
    if (!ctx) return false;
    handle = scope ? ctx->dpiScopes().reflected(scope) : nullptr;
    return !scope || handle;
}
int timeProperty(svScope scope, std::int32_t* result, PLI_INT32 property) {
    vpiHandle handle{};
    if (!result || !timeScope(scope, handle)) return -1;
    const auto value = vpi_get(property, handle);
    if (vpi_chk_error(nullptr)) return -1;
    *result = value;
    return 0;
}
}  // namespace

extern "C" int svGetTime(svScope scope, svTimeVal* time) {
    vpiHandle handle{};
    if (!time || (time->type != sv_sim_time && time->type != sv_scaled_real_time) ||
        !timeScope(scope, handle))
        return -1;
    svTimeVal result{};
    result.type = time->type;
    vpi_get_time(handle, &result);
    if (vpi_chk_error(nullptr)) return -1;
    *time = result;
    return 0;
}

extern "C" int svGetTimeUnit(svScope scope, std::int32_t* unit) {
    return timeProperty(scope, unit, vpiTimeUnit);
}

extern "C" int svGetTimePrecision(svScope scope, std::int32_t* precision) {
    return timeProperty(scope, precision, vpiTimePrecision);
}

extern "C" int svPutUserData(svScope scope, void* key, void* value) {
    const auto ctx = vpiContext();
    if (!ctx) return -1;
    try {
        return ctx->dpiScopes().put(scope, key, value) ? 0 : -1;
    } catch (const std::bad_alloc&) {
        ctx->scheduler().outOfMemory();
    } catch (const std::length_error&) {
        ctx->scheduler().resourceLimit();
    }
    return -1;
}
extern "C" void* svGetUserData(svScope scope, void* key) {
    const auto ctx = vpiContext();
    return ctx ? ctx->dpiScopes().get(scope, key) : nullptr;
}
extern "C" int svGetCallerInfo(const char** file, int* line) {
    const auto ctx = vpiContext();
    if (!ctx || !file || !line) return 0;
    const auto& caller = ctx->dpiScopes().caller();
    if (!caller.scope || !caller.file || !caller.line) return 0;
    *file = caller.file;
    *line = caller.line;
    return 1;
}
extern "C" int svIsDisabledState(void) {
    const auto ctx = vpiContext();
    const auto state = ctx ? ctx->dpiScopes().caller().disable : nullptr;
    return state && state->disabled;
}
extern "C" void svAckDisabledState(void) {
    const auto ctx = vpiContext();
    if (const auto state = ctx ? ctx->dpiScopes().caller().disable : nullptr)
        state->acknowledged = state->disabled;
}
