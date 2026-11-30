// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The C function table of abi.h. Every entry forwards to the C++ API, so
// the table and the API have one meaning (RUNTIME_ABI.md 4.2).

#include "kirimasim/kernel/abi.h"

#include <new>
#include <span>
#include <stdexcept>
#include <vector>

#include "kirimasim/kernel/context.h"
#include "service_tables.h"

namespace kirimasim::kernel {

namespace {

static_assert(static_cast<int>(Status::Waiting) == KIRIMA_WAITING);
static_assert(static_cast<int>(Status::Done) == KIRIMA_DONE);
static_assert(static_cast<int>(Status::Killed) == KIRIMA_KILLED);
static_assert(static_cast<int>(Status::Error) == KIRIMA_ERROR);
static_assert(static_cast<int>(Status::Stop) == KIRIMA_STOP);
static_assert(static_cast<int>(Edge::Both) == KIRIMA_EDGE_BOTH);
static_assert(static_cast<int>(Group::Reactive) == KIRIMA_GROUP_REACTIVE);
static_assert(static_cast<int>(Domain::Four) == KIRIMA_DOMAIN_FOUR);
static_assert(sizeof(kirima_slot_part) == sizeof(SlotPart));

Scheduler& sched(kirima_context* c) { return fromC(c).scheduler(); }

SlotPart partOf(const kirima_slot_part& p) {
    return {SlotId{p.slot}, p.first_elem, p.num_elems, p.lsb, p.width};
}

std::vector<WaitItem> itemsOf(const kirima_wait_item* items, std::uint32_t n) {
    std::vector<WaitItem> v;
    v.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i)
        v.push_back({partOf(items[i].part), static_cast<Edge>(items[i].edge), items[i].guard,
                     items[i].guard_frame});
    return v;
}

MonitorSpec specOf(const kirima_monitor& m) {
    MonitorSpec spec;
    for (std::uint32_t i = 0; i < m.num_slots; ++i)
        spec.slots.push_back(partOf(m.slots[i]));
    for (std::uint32_t i = 0; i < m.num_events; ++i)
        spec.events.push_back(EventId{m.events[i]});
    spec.eval = m.eval;
    spec.frame = m.frame;
    spec.domain = static_cast<Domain>(m.domain);
    spec.width = m.width;
    spec.edge = static_cast<Edge>(m.edge);
    spec.untilTrue = m.until_true != 0;
    return spec;
}

std::vector<MonitorSpec> monitorItemsOf(const kirima_monitor_item* items, std::uint32_t n) {
    std::vector<MonitorSpec> specs;
    specs.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        specs.push_back(specOf(items[i].monitor));
        specs.back().guard = items[i].guard;
        specs.back().guardFrame = items[i].guard_frame;
    }
    return specs;
}

constexpr kirima_kernel_api kApi = {
    KIRIMA_ABI_MAJOR,
    KIRIMA_ABI_MINOR,
    [](kirima_context* c, kirima_resume_fn fn, void* frame, std::uint32_t group) {
        return sched(c).addProcess(fn, frame, static_cast<Group>(group)).index();
    },
    [](kirima_context* c, std::uint32_t p) { sched(c).start(ProcessId{p}); },
    // Waits keep the VM's failure paths: generated code has no exceptions, so
    // an allocation failure ends the run as the VM's resume would.
    [](kirima_context* c, std::uint32_t p, std::uint64_t ticks) {
        try {
            sched(c).waitDelay(ProcessId{p}, ticks);
        } catch (const std::bad_alloc&) {
            sched(c).outOfMemory();
        } catch (const std::length_error&) {
            sched(c).outOfMemory();
        }
    },
    // The VM's event control registers through waitAnyValues, which also
    // cancels the wait of an ending run and maps its own allocation failure
    // to the resource limit (RUNTIME_ABI.md 4.3).
    [](kirima_context* c, std::uint32_t p, const kirima_wait_item* items, std::uint32_t n) {
        try {
            const auto list = itemsOf(items, n);
            static_cast<void>(sched(c).waitAnyValues(ProcessId{p}, list, {}, {}));
        } catch (const std::bad_alloc&) {
            sched(c).outOfMemory();
        } catch (const std::length_error&) {
            sched(c).outOfMemory();
        }
    },
    [](kirima_context* c, std::uint32_t p, const kirima_monitor* m) {
        sched(c).waitMonitor(ProcessId{p}, specOf(*m));
    },
    [](kirima_context* c, std::uint32_t p, std::uint32_t e) {
        sched(c).waitNamed(ProcessId{p}, EventId{e});
    },
    [](kirima_context* c, std::uint32_t s, std::uint32_t elem, std::uint32_t lsb,
       std::uint32_t width, const std::uint64_t* value) {
        return sched(c).write({.slot = SlotId{s}, .elem = elem, .lsb = lsb, .width = width}, value)
                   ? 1
                   : 0;
    },
    [](kirima_context* c, std::uint32_t p, std::uint32_t s, std::uint32_t elem, std::uint32_t lsb,
       std::uint32_t width, const std::uint64_t* value, std::uint64_t delay) {
        sched(c).scheduleNba(ProcessId{p},
                             {.slot = SlotId{s}, .elem = elem, .lsb = lsb, .width = width}, value,
                             delay);
    },
    [](kirima_context* c, std::uint32_t e) { sched(c).trigger(EventId{e}); },
    [](kirima_context* c, std::uint32_t p, std::uint32_t e, std::uint64_t delay) {
        sched(c).triggerNb(ProcessId{p}, EventId{e}, delay);
    },
    [](kirima_context* c, std::uint32_t e) { return sched(c).triggered(EventId{e}) ? 1 : 0; },
    [](kirima_context* c) { return sched(c).time(); },
    [](kirima_context* c, std::uint32_t reason, std::int32_t level) {
        sched(c).requestEnd(static_cast<EndReason>(reason), level);
    },
    [](kirima_context* c) { return sched(c).ending() ? 1 : 0; },
    [](kirima_context* c, const char* message) { sched(c).fail(message); },
    [](kirima_context* c, std::uint32_t s, std::uint32_t elem) {
        return fromC(c).store().element(SlotId{s}, elem);
    },
    [](kirima_context* c, std::uint32_t p, const kirima_wait_item* items, std::uint32_t n,
       const kirima_monitor_item* monitors, std::uint32_t m) {
        sched(c).waitAny(ProcessId{p}, itemsOf(items, n), monitorItemsOf(monitors, m));
    },
    [](kirima_context* c, std::uint32_t p, const kirima_wait_item* items, std::uint32_t n,
       const kirima_monitor_item* monitors, std::uint32_t m, const kirima_named_wait_item* named,
       std::uint32_t count) {
        std::vector<NamedWaitItem> events;
        events.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i)
            events.push_back({EventId{named[i].event}, named[i].guard, named[i].guard_frame});
        sched(c).waitAny(ProcessId{p}, itemsOf(items, n), monitorItemsOf(monitors, m), events);
    },
    [](kirima_context* c, std::uint32_t slot, kirima_slot_layout* out) {
        if (c == nullptr || out == nullptr || slot >= fromC(c).store().size()) return 0;
        const auto& layout = fromC(c).store().layout(SlotId{slot});
        *out = {static_cast<std::uint32_t>(layout.domain), layout.width, layout.elements,
                layout.elemWords, layout.offset};
        return 1;
    },
    [](kirima_context* c, std::uint32_t domain, std::uint64_t* count) -> const std::uint64_t* {
        if (count == nullptr) return nullptr;
        *count = 0;
        if (c == nullptr || domain > KIRIMA_DOMAIN_HANDLE) return nullptr;
        const auto words = fromC(c).store().domainWords(static_cast<Domain>(domain));
        *count = words.size();
        return words.empty() ? nullptr : words.data();
    },
    queryService,
};

}  // namespace

}  // namespace kirimasim::kernel

extern "C" const kirima_kernel_api* kirima_get_kernel_api(void) { return &kirimasim::kernel::kApi; }

extern "C" const kirima_kernel_api* kirima_query_kernel_api(std::uint32_t major,
                                                            std::uint32_t minimum_minor) {
    const auto* api = kirima_get_kernel_api();
    return major == api->abi_major && minimum_minor <= api->abi_minor ? api : nullptr;
}
