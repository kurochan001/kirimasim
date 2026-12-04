// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/dpi_task.h"

#include "kirimasim/kernel/context.h"
#include <cstddef>
#include <new>
#include <utility>

#if defined(KIRIMASIM_DPI_FIBER)
#include <sys/mman.h>
#include <unistd.h>

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define KIRIMA_DPI_ASAN 1
#endif
#if __has_feature(thread_sanitizer)
#define KIRIMA_DPI_TSAN 1
#endif
#endif
#if defined(KIRIMA_DPI_ASAN) || defined(__SANITIZE_ADDRESS__)
#include <sanitizer/common_interface_defs.h>
#define KIRIMA_DPI_ASAN_SWITCH 1
#endif
#if defined(KIRIMA_DPI_TSAN) || defined(__SANITIZE_THREAD__)
#include <sanitizer/tsan_interface.h>
#define KIRIMA_DPI_TSAN_SWITCH 1
#endif
extern "C" void kirima_dpi_fiber_init(void*, void*, void*, void (*)(void*) noexcept);
extern "C" void kirima_dpi_fiber_swap(void*, void*);
#endif

namespace kirimasim::kernel {
DpiTask::DpiTask(Context& ctx, svScope scope, const char* file, std::uint32_t line, Entry entry,
                 void* arg) noexcept
    : context_(ctx), scope_(scope), file_(file), line_(line), entry_(entry), argument_(arg) {}

bool DpiTask::supported() noexcept {
#if defined(KIRIMASIM_DPI_FIBER)
    return true;
#else
    return false;
#endif
}

std::unique_ptr<DpiTask> DpiTask::create(Context& ctx, svScope scope, const char* file,
                                         std::uint32_t line, Entry entry, void* arg) noexcept {
    if (!supported() || !entry) return {};
    std::unique_ptr<DpiTask> task(new (std::nothrow) DpiTask(ctx, scope, file, line, entry, arg));
#if defined(KIRIMASIM_DPI_FIBER)
    if (!task) return {};
    const auto page = sysconf(_SC_PAGESIZE);
    if (page <= 0) return {};
    // Only C runs here. SV code remains on the scheduler's simulation stack.
    constexpr std::size_t stackSize = 8U << 20;
    const auto guard = static_cast<std::size_t>(page);
    task->mappedSize_ = guard + stackSize;
    void* base = mmap(nullptr, task->mappedSize_, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (base == MAP_FAILED) return {};
    task->mapping_ = base;
    auto* bottom = static_cast<std::byte*>(base) + guard;
    if (mprotect(bottom, stackSize, PROT_READ | PROT_WRITE) != 0) return {};
    task->stack_.bottom = bottom;
    task->stack_.size = stackSize;
#if defined(KIRIMA_DPI_TSAN_SWITCH)
    task->stack_.identity = __tsan_create_fiber(0);
#endif
    kirima_dpi_fiber_init(task->stack_.registers.data(), bottom + stackSize, task.get(), run);
#endif
    return task;
}

void DpiTask::cancel() noexcept {
    if (started_ && !done_ && !caller_) {
        // Let C release its local resources before unmapping its stack.
        disable_.disabled = true;
        resume(request_.signature.starts_with('T') ? 1 : 0);
    }
}

DpiTask::~DpiTask() {
    cancel();
#if defined(KIRIMA_DPI_TSAN_SWITCH)
    if (stack_.identity) __tsan_destroy_fiber(stack_.identity);
#endif
#if defined(KIRIMASIM_DPI_FIBER)
    if (mapping_) munmap(mapping_, mappedSize_);
#endif
}

void DpiTask::transfer([[maybe_unused]] Stack& from, [[maybe_unused]] Stack& to,
                       [[maybe_unused]] bool finished, [[maybe_unused]] DpiTask* foreign) noexcept {
#if defined(KIRIMASIM_DPI_FIBER)
#if defined(KIRIMA_DPI_ASAN_SWITCH)
    __sanitizer_start_switch_fiber(finished ? nullptr : &from.fake, to.bottom, to.size);
#endif
#if defined(KIRIMA_DPI_TSAN_SWITCH)
    __tsan_switch_to_fiber(to.identity, 0);
#endif
    kirima_dpi_fiber_swap(from.registers.data(), to.registers.data());
#if defined(KIRIMA_DPI_ASAN_SWITCH)
    if (foreign)
        foreign->arrived();
    else
        __sanitizer_finish_switch_fiber(from.fake, nullptr, nullptr);
#endif
#endif
}

void DpiTask::arrived() noexcept {
#if defined(KIRIMA_DPI_ASAN_SWITCH)
    // Arrival on C's stack discovers the bounds of this resume's caller.
    __sanitizer_finish_switch_fiber(stack_.fake, &caller_->bottom, &caller_->size);
#endif
}

void DpiTask::run(void* state) noexcept {
    auto& task = *static_cast<DpiTask*>(state);
    task.arrived();
    task.entry_(task.argument_);
    task.done_ = true;
    transfer(task.stack_, *task.caller_, true, &task);
    std::unreachable();  // A finished stack is never resumed.
}

bool DpiTask::resume(std::uint64_t reply) noexcept {
    if (done_ || caller_) return false;
    started_ = true;
    reply_ = reply;
    request_ = {};
    Stack host;
#if defined(KIRIMA_DPI_TSAN_SWITCH)
    host.identity = __tsan_get_current_fiber();
#endif
    DpiScopes::Entry enter(context_, scope_, file_, line_, this, yield, &disable_);
    caller_ = &host;
    transfer(host, stack_, false, nullptr);
    caller_ = nullptr;
    scope_ = context_.dpiScopes().caller().scope;
    return !done_;
}

std::uint64_t DpiTask::yield(void* state, std::string_view name, std::string_view signature,
                             std::span<std::uint64_t> args) {
    auto& task = *static_cast<DpiTask*>(state);
    task.request_ = {name, signature, args, task.context_.dpiScopes().caller().scope};
    transfer(task.stack_, *task.caller_, false, &task);
    return task.reply_;
}
}  // namespace kirimasim::kernel
