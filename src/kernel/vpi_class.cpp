// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The objects of classes (IEEE 1800-2023 37.33, 38.36.1; VPI_SPEC.md, "Objects
// of classes"). The heap has the objects and whoever runs the design knows
// their classes. A handle does not keep an object: it ends when the object is
// reclaimed.
#include <algorithm>

#include "kirimasim/kernel/context.h"
#include "vpi_internal.h"

namespace kirimasim::kernel {
namespace {
/// Whether each object of the class has one of its own.
bool ofEachObject(const VpiModelObject& member) {
    if (!variableType(member.type) && member.type != vpiArrayVar && member.type != vpiNamedEvent &&
        member.type != vpiNamedEventArray)
        return false;
    const auto lifetime =
        std::ranges::find(member.numbers, vpiAutomatic, &VpiModelNumber::property);
    return lifetime != member.numbers.end() && lifetime->value != 0;
}
}  // namespace

void Vpi::classes(const VpiClasses& source) {
    if (impl_) impl_->classes = source;
}

/// From now on the ends of objects are known.
void Vpi::Impl::watchObjects() {
    if (std::exchange(objectsWatched, true)) return;
    context.heap().setObserver({[](void* host, ObjectToken object) noexcept {
                                    auto& h = *static_cast<Impl*>(host);
                                    try {
                                        return h.heardUnused(object.bits);
                                    } catch (...) {
                                        h.resourceFailure = true;
                                        return false;
                                    }
                                },
                                [](void* host, ObjectToken object) noexcept {
                                    auto& h = *static_cast<Impl*>(host);
                                    try {
                                        h.told.erase(object.bits);
                                        h.endRunning(ofObject(object.bits),
                                                     {cbReclaimObj, cbEndOfObject});
                                    } catch (...) {
                                        h.resourceFailure = true;
                                    }
                                },
                                this});
}

/// Whether a callback hears of an object before it is reclaimed, and has not yet.
bool Vpi::Impl::heardUnused(std::uint64_t token) {
    const auto id = ofObject(token);
    const auto type = classes.type ? classes.type(classes.owner, token) : UINT32_MAX;
    for (const int reason : {cbReclaimObj, cbEndOfObject})
        if (const auto found = runningCallbacks.find(reason); found != runningCallbacks.end())
            for (const auto number : found->second)
                if (const auto& cb = *callbacks[number];
                    cb.live && (cb.running == id || (cb.type != UINT32_MAX && cb.type == type))) {
                    if (told.contains(token)) return false;
                    unused.push_back(token);
                    return true;
                }
    return false;
}

bool Vpi::objectsUnused() {
    if (!impl_ || impl_->unused.empty()) return false;
    auto& h = *impl_;
    const auto objects = std::exchange(h.unused, {});
    for (const auto token : objects) {
        if (context_.scheduler().ending()) return false;
        h.told.insert(token);
        const auto id = Impl::ofObject(token);
        const auto type = h.classes.type(h.classes.owner, token);
        for (const int reason : {cbReclaimObj, cbEndOfObject})
            h.tellRunning(reason, id, h.classObject(token), type);
        h.endRunning(id, {cbReclaimObj, cbEndOfObject});
    }
    return true;
}

void Vpi::objectMade(std::uint64_t object) {
    if (!impl_) return;
    auto& h = *impl_;
    h.tellRunning(cbCreateObj, Impl::ofObject(object), h.classObject(object),
                  h.classes.type(h.classes.owner, object));
}

std::optional<std::uint64_t> Vpi::Impl::heldObject(vpiHandle variable) {
    const auto at = info(variable);
    if (at.kind != vpiClassVar || !at.dimensions.empty()) {
        fail("a VPI class object requires a class variable");
        return std::nullopt;
    }
    return handleWord(at);
}

std::optional<std::int64_t> Vpi::Impl::objectIdentity(vpiHandle handle) {
    const auto* object = get(handle);
    if (!object) return std::nullopt;
    std::optional held{object->instance};
    if (object->kind != Kind::Running || object->info.kind != vpiClassObj)
        held = heldObject(handle);
    if (!held || *held == 0) return held;
    auto& heap = context.heap();
    const auto identity = heap.objectId({*held, &heap});
    if (!identity) {
        fail("invalid VPI class reference");
        return std::nullopt;
    }
    return static_cast<std::int64_t>(identity.value);
}

vpiHandle Vpi::Impl::classObject(std::uint64_t token) {
    auto& heap = context.heap();
    if (token == 0 || !heap.objectId({token, &heap})) return nullptr;
    watchObjects();
    auto& known = runningHandles[{ofObject(token), UINT32_MAX, 0}];
    if (known) return known;
    Object made;
    made.kind = Kind::Running;
    made.named = false;
    made.info.kind = vpiClassObj;
    made.instance = token;
    return known = add(std::move(made));
}

std::vector<std::uint32_t> Vpi::Impl::classChain(std::uint32_t type) {
    std::vector<std::uint32_t> chain;
    while (type < model.size()) {
        chain.push_back(type);
        type = linked(model[type], vpiExtends);
    }
    std::ranges::reverse(chain);
    return chain;
}

vpiHandle Vpi::Impl::objectMember(std::uint64_t token, std::uint32_t row, vpiHandle prefix) {
    const auto& source = model[row];
    const bool constraint = source.type == vpiConstraint;
    if (!constraint && !ofEachObject(source)) return modelHandle(row);
    auto& known = runningHandles[{ofObject(token), row, reinterpret_cast<std::uintptr_t>(prefix)}];
    if (known) return known;
    Object made;
    made.named = false;
    made.row = row;
    made.instance = token;
    made.prefix = prefix;
    if (!constraint) {
        const auto view = classes.property(classes.owner, token, row);
        return known = view ? storedVariable(row, *view, std::move(made)) : nullptr;
    }
    made.kind = Kind::Model;
    made.info.kind = source.type;
    made.info.line = source.line;
    if (source.file < modelFiles.size()) made.info.file = modelFiles[source.file];
    return known = add(std::move(made));
}

vpiHandle Vpi::Impl::memberNamed(vpiHandle variable, std::string_view name) {
    const auto held = heldObject(variable);
    if (!held || *held == 0) return nullptr;
    // The class that the variable was declared with says what the name is (8.15).
    const auto type = modelRelation(variable, vpiTypespec);
    if (!type || !*type) return nullptr;
    const auto chain = classChain(get(*type)->row);
    for (auto at = chain.rbegin(); at != chain.rend(); ++at)
        for (const auto& link : model[*at].links)
            if (link.relation == 0)
                for (const auto row : link.rows)
                    if (model[row].name == name) {
                        watchObjects();
                        return objectMember(*held, row, variable);
                    }
    return nullptr;
}

vpiHandle Vpi::Impl::prefixOf(vpiHandle handle) {
    for (auto at = handle; at;) {
        const auto* object = get(at);
        if (object->prefix) return object->prefix;
        if (const auto* source = object->instance == 0 ? modelOf(*object) : nullptr)
            if (const auto prefix = linked(*source, vpiPrefix); prefix != UINT32_MAX)
                return modelHandle(prefix);
        at = object->parent;
    }
    return nullptr;
}

std::optional<vpiHandle> Vpi::Impl::standsFor(vpiHandle expression) {
    const auto* object = get(expression);
    if (object->kind != Kind::Model) {
        // What a routine declares is only in a frame of it (37.3.8).
        const bool nowhere = object->info.automatic && object->holder() == 0;
        return nowhere ? vpiHandle{} : expression;
    }
    const auto& source = model[object->row];
    const auto prefix = linked(source, vpiPrefix), whole = linked(source, vpiParent);
    // One of a class typespec has none (37.32).
    if (prefix == UINT32_MAX) {
        if (whole == UINT32_MAX) return vpiHandle{};
        if (!modelSelect(expression) || get(expression)->items.empty()) return std::nullopt;
        return get(expression)->items.front();
    }
    if (whole != prefix) return std::nullopt;
    const auto before = standsFor(modelHandle(prefix));
    if (!before || !*before) return before;
    if (info(*before).kind == vpiClassVar) return memberNamed(*before, source.name);
    const auto actual = heldInterface(*before);
    return actual ? handleOf(info(actual).name + "." + source.name) : vpiHandle{};
}

std::string Vpi::Impl::expressionText(vpiHandle handle) {
    const auto* object = get(handle);
    auto leaf = info(handle).leafName;
    if (const auto* source = leaf.empty() ? modelOf(*object) : nullptr) leaf = source->name;
    const auto whole = object->parent ? object->parent : prefixOf(handle);
    if (!whole) return leaf;
    // The name of an element has that of its array, and a member has only its own.
    const auto before = get(whole)->info.leafName;
    const bool element = leaf.size() > before.size() && leaf.starts_with(before) &&
                         leaf[before.size()] == '[' && !before.empty();
    return expressionText(whole) + (element ? leaf.substr(before.size()) : "." + leaf);
}

std::optional<PLI_INT32> Vpi::Impl::prefixedNumber(vpiHandle handle, PLI_INT32 property) {
    const auto before = modelRelation(handle, vpiPrefix);
    if (!before) return std::nullopt;
    if (const auto prefix = *before) {
        const bool held = get(prefix)->info.kind != vpiClockingBlock;
        // 37.61, detail 2.
        if (property == vpiAllocScheme)
            return held ? std::optional(vpi_get(property, prefix)) : std::nullopt;
        if (!held) return 1;
        const auto variable = standsFor(prefix);
        if (!variable) return std::nullopt;
        return int(*variable && handleWord(info(*variable)).value_or(0) != 0);
    }
    // Part of a variable is where the variable is.
    const auto* object = get(handle);
    if (object->kind != Kind::Model || property != vpiHasActual) return std::nullopt;
    const auto whole = modelRelation(handle, vpiParent);
    return whole && *whole ? std::optional(vpi_get(property, *whole)) : std::nullopt;
}

std::vector<vpiHandle> Vpi::Impl::messages(std::uint64_t token, std::uint32_t type) {
    std::vector<vpiHandle> items;
    for (const auto one : classChain(type)) {
        const auto& numbers = model[one].numbers;
        const auto kind = std::ranges::find(numbers, vpiClassType, &VpiModelNumber::property);
        if (kind == numbers.end() || kind->value != vpiMailboxClass) continue;
        const auto row = linked(model[one], vpiMessages);
        const auto queue = row != UINT32_MAX ? objectMember(token, row, nullptr) : nullptr;
        const auto held = queue ? info(queue).elements : std::vector<VpiElements>{};
        // The mailbox says nothing of messages that are no numbers yet.
        if (held.empty() || held.front().type.width == 0 || held.front().type.real ||
            !held.front().dimensions.empty()) {
            fail("messages of this type have no VPI object");
            return items;
        }
        const auto count = containerSize(info(queue));
        for (std::uint64_t i = 0; i < count.value_or(0); ++i) {
            // One handle for each place, however often an application asks.
            auto& known = runningHandles[{ofObject(token), row, i + 1}];
            if (!known) known = vpi_handle_by_index(queue, static_cast<PLI_INT32>(i));
            items.push_back(known);
        }
    }
    return items;
}

bool Vpi::Impl::isMessage(const Object& object) {
    const auto* whole = object.instance != 0 && object.parent ? get(object.parent) : nullptr;
    return whole && whole->row < model.size() && model[whole->row].name.empty();
}
bool Vpi::Impl::nameless(const Object& object) {
    for (const auto* at = &object; at; at = at->parent ? get(at->parent) : nullptr)
        if (isMessage(*at)) return true;
    return false;
}

std::optional<std::vector<vpiHandle>> Vpi::Impl::objectItems(std::uint64_t token,
                                                             PLI_INT32 relation) {
    const auto type = classes.type ? classes.type(classes.owner, token) : UINT32_MAX;
    if (relation == vpiWaitingProcesses)
        return threadHandles(classes.waiting(classes.owner, token));
    if (relation == vpiMessages) return messages(token, type);
    if (relation != vpiVariables && relation != vpiMethods && relation != vpiConstraint &&
        relation != vpiParameter && relation != vpiVirtualInterfaceVar &&
        relation != vpiNamedEvent && relation != vpiNamedEventArray &&
        relation != vpiInternalScope && !variableType(relation))
        return std::nullopt;
    // 37.33, detail 7: each element of an array of virtual interfaces.
    const bool interfaces = relation == vpiVirtualInterfaceVar;
    std::vector<std::uint32_t> rows;
    for (const auto one : classChain(type))
        for (const auto target :
             modelTargets(model[one], nullptr, interfaces ? PLI_INT32{vpiVariables} : relation)) {
            const auto row = get(target)->row;
            // 8.20, 18.5.2: a derived class has its own instead.
            if (model[row].type == vpiTask || model[row].type == vpiFunction ||
                model[row].type == vpiConstraint)
                std::erase_if(rows, [&](std::uint32_t other) {
                    return model[other].type == model[row].type &&
                           model[other].name == model[row].name;
                });
            rows.push_back(row);
        }
    std::vector<vpiHandle> items;
    for (const auto row : rows) {
        const auto item = objectMember(token, row, nullptr);
        if (!item) continue;
        if (!interfaces) {
            items.push_back(item);
            continue;
        }
        if (elementType(info(item)) != relation && get(item)->info.kind != relation) continue;
        std::vector<vpiHandle> level{item};
        for (const auto& [left, right] : info(item).dimensions) {
            std::vector<vpiHandle> next;
            for (const auto whole : level)
                for (auto i = left;; i += left <= right ? 1 : -1) {
                    next.push_back(vpi_handle_by_index(whole, static_cast<PLI_INT32>(i)));
                    if (i == right) break;
                }
            level = std::move(next);
        }
        items.insert(items.end(), level.begin(), level.end());
    }
    return items;
}

std::optional<PLI_INT32> Vpi::Impl::objectNumber(const Object& object, PLI_INT32 property) {
    if (object.instance == 0) return std::nullopt;
    if (object.info.kind == vpiClassObj && object.kind == Kind::Running) {
        switch (property) {
            case vpiType: return vpiClassObj;
            case vpiAutomatic: return 1;
            case vpiAllocScheme: return vpiDynamicScheme;
            default: return std::nullopt;
        }
    }
    switch (property) {
        // 37.61, detail 2: behind a variable, the scheme of that variable.
        case vpiAllocScheme:
            return object.prefix ? vpi_get(property, object.prefix) : PLI_INT32{vpiDynamicScheme};
        case vpiHasActual: return 1;
        case vpiIsRandomized:
        case vpiIsConstraintEnabled:
            if ((property == vpiIsConstraintEnabled) != (object.info.kind == vpiConstraint) ||
                object.parent)
                return std::nullopt;
            // One without a mode is a variable that is not random, or a
            // constraint that is always active.
            return int(classes.active(classes.owner, object.instance, object.row)
                           .value_or(property == vpiIsConstraintEnabled));
        default: return std::nullopt;
    }
}

vpiHandle Vpi::Impl::registerObject(const s_cb_data& data, const Object& object) {
    std::uint64_t id = 0;
    std::uint32_t type = UINT32_MAX;
    if (object.kind == Kind::Running && object.info.kind == vpiClassObj &&
        data.reason != cbCreateObj)
        id = ofObject(object.instance);
    else if (object.info.kind == vpiClassTypespec)
        type = object.row;
    else {
        fail(data.reason == cbCreateObj ? "the callback needs a class typespec"
                                        : "the callback needs a class typespec or a class object");
        return nullptr;
    }
    watchObjects();
    if (data.reason == cbCreateObj && classes.watch) classes.watch(classes.owner);
    return addRunning(data, id, type);
}

void Vpi::propertyChanged(std::uint64_t cell) {
    if (!impl_) return;
    auto& h = *impl_;
    const auto count = h.propertyCallbacks.size();
    for (std::size_t i = 0; i < count; ++i) {
        auto& cb = *h.callbacks[h.propertyCallbacks[i]];
        if (!cb.live || cb.cell != cell) continue;
        if (cb.target.kind == vpiClassVar) {
            const auto held = h.handleWord(cb.target);
            if (held && std::exchange(cb.lastHandle, *held) != *held) h.invoke(cb);
            continue;
        }
        auto value = h.read(cb.target);
        if (std::ranges::equal(value.words, cb.last.words,
                               [](W4 a, W4 b) { return a.a == b.a && a.b == b.b; }))
            continue;
        cb.last = std::move(value);
        h.invoke(cb);
    }
}
}  // namespace kirimasim::kernel
