// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The threads of a run and their frames (IEEE 1800-2023 37.43, 37.44, 38.36.1;
// VPI_SPEC.md, "Threads and frames"). Whoever runs the design knows them, and
// tells when one begins or ends once this file has asked for them. An object
// here lives as long as what it stands for.
#include <algorithm>
#include <array>

#include "kirimasim/kernel/context.h"
#include "vpi_internal.h"

namespace kirimasim::kernel {
bool Vpi::Impl::aboutRunning(const s_cb_data& data) {
    switch (data.reason) {
        case cbStartOfThread:
        case cbEndOfThread:
        case cbEnterThread:
        case cbStartOfFrame:
        case cbEndOfFrame:
        case cbCreateObj:
        case cbReclaimObj: return true;
        case cbEndOfObject: {
            const auto* object = data.obj ? get(data.obj) : nullptr;
            return object && object->kind == Kind::Running;
        }
        default: return false;
    }
}

/// From now on the interpreter knows the threads. A request before it has the
/// design is done when the simulation starts.
void Vpi::Impl::watchRunning() {
    runningWanted = true;
    if (runningWatched || !running.watch) return;
    runningWatched = true;
    running.watch(running.owner);
}

vpiHandle Vpi::Impl::runningHandle(std::uint64_t thread, std::uint64_t frame) {
    auto& known = runningHandles[{frame != 0 ? frame : thread, UINT32_MAX, 0}];
    if (known) return known;
    Object made;
    made.kind = Kind::Running;
    made.named = false;
    made.info.kind = frame != 0 ? vpiFrame : vpiThread;
    made.thread = thread;
    made.frame = frame;
    return known = add(std::move(made));
}

/// A variable of a frame has the declaration of its row and a value of its own.
vpiHandle Vpi::Impl::runningVariable(std::uint64_t thread, std::uint64_t frame, std::uint32_t row) {
    auto& known = runningHandles[{frame, row, 0}];
    if (known) return known;
    const auto view = running.variable(running.owner, thread, frame, row);
    if (!view) return nullptr;
    Object made;
    made.thread = thread;
    made.frame = frame;
    return known = storedVariable(row, *view, std::move(made));
}

vpiHandle Vpi::Impl::storedVariable(std::uint32_t row, const VpiVariableView& view, Object made) {
    const auto& source = model[row];
    const auto declared = modelHandle(row);
    made.info = get(declared)->info;
    made.kind = Kind::Bound;
    made.named = false;
    made.row = row;
    auto& info = made.info;
    info.leafName = source.name;
    if (info.name.empty()) info.name = source.name;
    info.automatic = true;
    info.binding = view.binding;
    info.type = view.type;
    info.managed = view.kind != 0;
    info.elements = view.elements;
    info.dimensions = view.dimensions;
    if (info.managed)
        info.elementKind = view.kind;
    else {
        // The type of an element is below the dimensions of the array.
        auto type = linked(source, vpiTypespec);
        while (type < model.size() && model[type].type == vpiArrayTypespec)
            type = linked(model[type], vpiElemTypespec);
        shape(info, type);
        info.elementKind = info.kind;
    }
    info.kind = info.dimensions.empty() ? info.elementKind : source.type;
    return add(std::move(made));
}

/// What a thread, a frame or an object of a class has gone with.
void Vpi::Impl::releaseRunning(std::uint64_t id) {
    if (const auto parts = runningParts.find(id); parts != runningParts.end()) {
        const auto gone = std::move(parts->second);
        runningParts.erase(parts);
        for (const auto handle : gone)
            release(handle);
    }
    runningHandles.erase(runningHandles.lower_bound({id, 0, 0}),
                         runningHandles.upper_bound({id, UINT32_MAX, UINTPTR_MAX}));
}

void Vpi::Impl::tellRunning(int reason, std::uint64_t id, vpiHandle object, std::uint32_t type) {
    const auto found = runningCallbacks.find(reason);
    if (found == runningCallbacks.end()) return;
    // One that a callback places here waits for the next.
    const auto placed = found->second;
    for (const auto number : placed) {
        auto& cb = *callbacks[number];
        if (!cb.live || (cb.running != 0 && cb.running != id) ||
            (cb.type != UINT32_MAX && cb.type != type))
            continue;
        invoke(cb, object);
        if (context.scheduler().ending()) return;
    }
}

void Vpi::Impl::endRunning(std::uint64_t id, std::initializer_list<int> reasons) {
    for (const int reason : reasons)
        if (const auto found = runningCallbacks.find(reason); found != runningCallbacks.end())
            std::erase_if(found->second, [&](std::uint32_t number) {
                auto& cb = *callbacks[number];
                if (cb.running != id) return !cb.live;
                cb.live = false;
                return true;
            });
    for (auto& ids : {std::ref(propertyCallbacks), std::ref(elementCallbacks),
                      std::ref(sizeChanges), std::ref(eventCallbacks)})
        std::erase_if(ids.get(), [&](std::uint32_t number) {
            auto& cb = *callbacks[number];
            if (cb.running == id) cb.live = false;
            return !cb.live;
        });
    releaseRunning(id);
}

void Vpi::threads(const VpiThreads& source) {
    if (impl_) impl_->running = source;
}

void Vpi::atThread(VpiThreadEvent event, std::uint64_t thread, std::uint64_t frame) {
    if (!impl_) return;
    auto& h = *impl_;
    const auto id = frame != 0 ? frame : thread;
    const auto tell = [&](int reason) {
        if (h.runningCallbacks.contains(reason))
            h.tellRunning(reason, id, h.runningHandle(thread, frame), UINT32_MAX);
    };
    const auto end = [&](int reason) {
        tell(reason);
        tell(cbEndOfObject);
        h.endRunning(id, {reason, cbEndOfObject});
    };
    switch (event) {
        case VpiThreadEvent::Created: tell(cbStartOfThread); break;
        case VpiThreadEvent::Entered: tell(cbEnterThread); break;
        case VpiThreadEvent::Ends: end(cbEndOfThread); break;
        case VpiThreadEvent::FrameBegins: tell(cbStartOfFrame); break;
        case VpiThreadEvent::FrameEnds: end(cbEndOfFrame); break;
    }
}

vpiHandle Vpi::Impl::registerRunning(const s_cb_data& data) {
    if (data.time && data.time->type != vpiSuppressTime && data.time->type != vpiSimTime &&
        data.time->type != vpiScaledRealTime) {
        fail("invalid thread callback time format");
        return nullptr;
    }
    std::uint64_t id = 0;
    if (data.reason == cbCreateObj || data.reason == cbReclaimObj) {
        if (!data.obj) {
            fail("the callback needs a class typespec");
            return nullptr;
        }
        const auto* object = get(data.obj);
        return object ? registerObject(data, *object) : nullptr;
    }
    if (data.obj) {
        const auto* object = get(data.obj);
        if (!object) return nullptr;
        if (object->instance != 0) return registerObject(data, *object);
        const int kind = object->kind == Kind::Running ? object->info.kind : 0;
        const bool ofFrame = data.reason == cbStartOfFrame || data.reason == cbEndOfFrame;
        if (data.reason == cbStartOfThread || data.reason == cbStartOfFrame) {
            fail("a callback on the start of threads or frames has no object");
            return nullptr;
        }
        if (kind == 0 || (data.reason != cbEndOfObject && (kind == vpiFrame) != ofFrame)) {
            fail(ofFrame ? "the callback needs a frame" : "the callback needs a thread");
            return nullptr;
        }
        id = object->holder();
    }
    watchRunning();
    return addRunning(data, id, UINT32_MAX);
}

vpiHandle Vpi::Impl::addRunning(const s_cb_data& data, std::uint64_t id, std::uint32_t type) {
    if (callbacks.size() >= 0x80000000U) {
        context.scheduler().resourceLimit();
        return nullptr;
    }
    const auto number = static_cast<std::uint32_t>(callbacks.size());
    auto cb = std::make_unique<Callback>();
    cb->ordinal = number;
    cb->data = data;
    cb->data.value = nullptr;
    if (data.time) {
        cb->time = *data.time;
        cb->data.time =
            data.reason == cbEndOfObject || data.reason == cbReclaimObj ? nullptr : &cb->time;
    }
    cb->target.unit = precision;
    cb->onRunning = true;
    cb->running = id;
    cb->type = type;
    callbacks.push_back(std::move(cb));
    runningCallbacks[data.reason].push_back(number);
    Object handle;
    handle.kind = Kind::Callback;
    handle.site = number;
    return callbacks[number]->handle = add(std::move(handle));
}

std::optional<vpiHandle> Vpi::Impl::runningRelation(vpiHandle reference, PLI_INT32 relation) {
    const auto innermost = [&](std::uint64_t thread) {
        const auto view = thread != 0 ? running.thread(running.owner, thread) : std::nullopt;
        if (view && !view->known) fail("the frames of the running thread are not known here");
        return !view || view->frames.empty() ? vpiHandle{}
                                             : runningHandle(thread, view->frames.back());
    };
    if (!reference) {
        if (relation != vpiFrame) return std::nullopt;
        watchRunning();
        return running.running ? innermost(running.running(running.owner)) : vpiHandle{};
    }
    const auto* object = get(reference);
    if (!object) return std::nullopt;
    if (object->instance != 0) {
        const bool whole = object->kind == Kind::Running;
        if (whole && relation == vpiClassTypespec)
            return modelHandle(classes.type(classes.owner, object->instance));
        if (!whole && object->kind != Kind::Iterator) {
            // 37.17, detail 26, 37.34 and 37.61: what led to it.
            if (relation == vpiPrefix) return prefixOf(reference);
            if (relation == vpiParent && isMessage(*object)) return vpiHandle{};
            if (relation == vpiParent && !object->parent)
                return object->info.kind == vpiConstraint ? classObject(object->instance)
                                                          : object->prefix;
        }
    }
    if (object->kind == Kind::Running && object->info.kind == vpiClassObj) return std::nullopt;
    if (object->kind != Kind::Running) {
        const int kind = object->info.kind;
        if (relation != vpiFrame || object->kind == Kind::Argument || object->timing ||
            (!variableType(kind) && kind != vpiArrayVar && kind != vpiNamedEvent &&
             kind != vpiNamedEventArray))
            return std::nullopt;
        // The declaration of a variable is in no frame.
        return object->frame != 0 ? runningHandle(object->thread, object->frame) : vpiHandle{};
    }
    const auto thread = object->thread, frame = object->frame;
    const auto view = running.thread(running.owner, thread);
    if (!view) return vpiHandle{};
    if (frame == 0) switch (relation) {
            case vpiParent: return view->parent != 0 ? runningHandle(view->parent, 0) : vpiHandle{};
            case vpiFrame: return innermost(thread);
            case vpiOrigin: return modelHandle(view->origin);
            default: return std::nullopt;
        }
    const auto about = running.frame(running.owner, thread, frame);
    if (!about) return vpiHandle{};
    switch (relation) {
        case vpiParent: {
            const auto at = std::ranges::find(view->frames, frame);
            return at == view->frames.begin() || at == view->frames.end()
                       ? vpiHandle{}
                       : runningHandle(thread, *std::prev(at));
        }
        case vpiThread: return runningHandle(thread, 0);
        case vpiOrigin: return modelHandle(about->origin);
        case vpiStmt:
            if (!about->known) fail("the active statement is not known here");
            return modelHandle(about->statement);
        default: return std::nullopt;
    }
}

std::vector<vpiHandle> Vpi::Impl::threadHandles(const std::vector<std::uint64_t>& threads) {
    std::vector<vpiHandle> items;
    items.reserve(threads.size());
    for (const auto id : threads)
        items.push_back(runningHandle(id, 0));
    return items;
}

std::optional<std::vector<vpiHandle>> Vpi::Impl::runningItems(vpiHandle reference,
                                                              PLI_INT32 relation) {
    const auto* object = reference ? get(reference) : nullptr;
    if (object && relation == vpiWaitingProcesses && info(reference).kind == vpiNamedEvent) {
        // 37.27, detail 1. An event that is null has nobody.
        const auto word = handleWord(info(reference));
        const auto event = context.scheduler().resolveEventValue({word.value_or(0)});
        return event && running.waiting ? threadHandles(running.waiting(running.owner, event.value))
                                        : std::vector<vpiHandle>{};
    }
    if (reference ? !object || object->kind != Kind::Running : relation != vpiThread)
        return std::nullopt;
    if (object && object->instance != 0) return objectItems(object->instance, relation);
    std::vector<vpiHandle> items;
    const auto thread = object ? object->thread : 0, frame = object ? object->frame : 0;
    if (relation == vpiThread && frame == 0) {
        watchRunning();
        if (running.threads) return threadHandles(running.threads(running.owner, thread));
        return items;
    }
    if (relation != vpiAutomatics || frame == 0) return std::nullopt;
    if (const auto about = running.frame(running.owner, thread, frame))
        for (const auto row : about->automatics)
            if (const auto variable = runningVariable(thread, frame, row))
                items.push_back(variable);
    return items;
}

std::optional<PLI_INT32> Vpi::Impl::runningNumber(const Object& object, PLI_INT32 property) {
    if (object.instance != 0) return objectNumber(object, property);
    if (object.kind != Kind::Running) return std::nullopt;
    if (property == vpiType) return object.info.kind;
    if (property != vpiActive) return std::nullopt;
    const auto view = running.thread(running.owner, object.thread);
    if (!view) return 0;
    if (object.frame == 0) return int(view->active);
    return int(!view->frames.empty() && view->frames.back() == object.frame);
}
}  // namespace kirimasim::kernel
