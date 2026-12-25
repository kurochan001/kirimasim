// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Private Interpreter methods: the objects of classes for VPI (IEEE 1800-2023
// 37.33, 38.36.1; VPI_SPEC.md, "Objects of classes").

/// The rows of the object model by the classes, once an application asks.
struct ObjectRows {
    struct Member {
        sir::ClassId declaring;
        std::uint32_t index = 0;
        bool constraint = false;
    };
    std::vector<std::uint32_t> types;  ///< By class.
    std::map<std::uint32_t, Member> members;
};
std::optional<ObjectRows> objectRows_;
/// An application hears of the objects that are made.
bool tellsObjects_ = false;

const ObjectRows& objectRows() {
    if (objectRows_) return *objectRows_;
    auto& rows = objectRows_.emplace();
    rows.types.assign(d_.classes.size(), sir::kNone);
    for (const auto& one : d_.modelClasses) {
        rows.types[one.type.index()] = one.row;
        for (const auto& field : one.fields)
            rows.members.emplace(field.row, ObjectRows::Member{one.type, field.index, false});
        for (const auto& block : one.constraints)
            rows.members.emplace(block.row, ObjectRows::Member{one.type, block.index, true});
    }
    return rows;
}
std::uint32_t objectType(std::uint64_t object) {
    const auto held = heap_.objectInfo({object, &heap_});
    return held ? objectRows().types[held.value.dynamicClass.index()] : std::uint32_t{sir::kNone};
}
/// What a binding to a property names in the heap.
kernel::ObjectResult<kernel::ObjectRef> propertyOf(const kernel::VpiBinding& binding) const {
    auto found =
        heap_.objectRef({binding.first, &heap_},
                        {kernel::ObjectClassId{static_cast<std::uint32_t>(binding.second >> 32U)},
                         static_cast<std::uint32_t>(binding.second)});
    if (!found) return found;
    const auto chunks = kernel::wide::chunks(binding.rootWidth);
    const auto first = std::size_t{binding.slot.elem} * chunks;
    if (first > found.value.count || chunks > found.value.count - first)
        return {{}, kernel::ObjectError::InvalidField};
    found.value.first = first;
    found.value.count = chunks;
    return found;
}
/// Text, handles and events are whole words.
bool wholeWords(kernel::ObjectFieldId field) const {
    return managedKind(d_.classes[field.declaring.index()].fields[field.index].type) != 0;
}
static bool readProperty(const kernel::VpiBinding& binding, std::span<W4> out) {
    const auto& vm = *static_cast<const Interpreter*>(binding.owner);
    const auto at = vm.propertyOf(binding);
    if (!at) return false;
    if (vm.wholeWords(at.value.field))
        return vm.heap_.readObject(at.value, out) == kernel::ObjectError::None;
    return vm.heap_.readObject({at.value, binding.slot.lsb, binding.slot.width}, out) ==
           kernel::ObjectError::None;
}
static bool writeProperty(const kernel::VpiBinding& binding, std::span<const W4> value) {
    auto& vm = *static_cast<Interpreter*>(binding.owner);
    const auto at = vm.propertyOf(binding);
    if (!at) return false;
    if (vm.wholeWords(at.value.field))
        return vm.heap_.writeObject(at.value, value) == kernel::ObjectError::None;
    return vm.heap_.writeObject({at.value, binding.slot.lsb, binding.slot.width}, value) ==
           kernel::ObjectError::None;
}
static bool sameProperty(const kernel::VpiBinding& a, const kernel::VpiBinding& b) {
    return a.first == b.first && a.second == b.second;
}
std::optional<kernel::VpiVariableView> propertyView(std::uint64_t object, std::uint32_t row) {
    const auto& members = objectRows().members;
    const auto member = members.find(row);
    if (member == members.end() || member->second.constraint) return std::nullopt;
    const auto [declaring, index, constraint] = member->second;
    const auto& field = d_.classes[declaring.index()].fields[index];
    auto view = storageView(field.type, field.dims, field.constant);
    auto& b = view.binding;
    b.read = &readProperty;
    b.write = &writeProperty;
    b.sameActivation = &sameProperty;
    b.first = object;
    b.second = std::uint64_t{declaring.index()} << 32U | index;
    return view;
}
/// 18.8, 18.9: each object has a bit for each of its random variables and
/// constraints.
std::optional<bool> memberActive(std::uint64_t object, std::uint32_t row) {
    const auto& members = objectRows().members;
    const auto member = members.find(row);
    if (member == members.end()) return std::nullopt;
    const auto [declaring, index, constraint] = member->second;
    const auto id = d_.classes[declaring.index()].constraints;
    if (id == sir::kNone) return std::nullopt;
    const auto& set = d_.constraintSets[id.index()];
    auto bit = index;
    if (!constraint) {
        const auto at = std::ranges::find(set.variables, index);
        if (at == set.variables.end()) return std::nullopt;
        bit = static_cast<std::uint32_t>(at - set.variables.begin());
    } else if (const auto off = set.blocks[bit].offSlot; off != sir::kNone) {
        // A static block has one mode for all objects (18.5.10).
        return (readSlot(off, 0, 0, 0).a & 1) == 0;
    }
    const auto modes = heap_.objectRef({object, &heap_},
                                       {kernel::ObjectClassId{declaring.index()},
                                        constraint ? set.constraintModeField : set.randModeField});
    W4 mode{};
    if (!modes || heap_.readObject({modes.value, bit, 1}, {&mode, 1}) != kernel::ObjectError::None)
        return std::nullopt;
    return mode.a != 0;
}
/// 15.3, 15.4: who waits for a key, for a message or for room.
std::vector<std::uint64_t> waitingOn(std::uint64_t object) {
    watchThreads();
    std::vector<std::uint64_t> threads;
    const auto identity = heap_.objectId({object, &heap_});
    const auto state = identity ? syncStates_.find(identity.value) : syncStates_.end();
    if (state == syncStates_.end()) return threads;
    for (const auto& waiter : state->second.waiters)
        if (isThread(*waiter.frame)) threads.push_back(waiter.frame->thread);
    if (state->second.changed != kernel::kNone) {
        const auto changed = threadsWaiting(state->second.changed);
        threads.insert(threads.end(), changed.begin(), changed.end());
    }
    return threads;
}
/// The run has made an object, or a copy of one.
[[gnu::noinline, gnu::cold]] bool objectMade(Frame& f, const sir::Instr& in, std::uint64_t object) {
    const At at(*this, here(f, in));
    vpi_.objectMade(object);
    return !sched_.ending();
}
kernel::VpiClasses vpiClasses() {
    return {
        .owner = this,
        .watch = [](void* vm) { static_cast<Interpreter*>(vm)->tellsObjects_ = true; },
        .type = [](void* vm,
                   std::uint64_t id) { return static_cast<Interpreter*>(vm)->objectType(id); },
        .property =
            [](void* vm, std::uint64_t id, std::uint32_t row) {
                return static_cast<Interpreter*>(vm)->propertyView(id, row);
            },
        .active =
            [](void* vm, std::uint64_t id, std::uint32_t row) {
                return static_cast<Interpreter*>(vm)->memberActive(id, row);
            },
        .waiting = [](void* vm,
                      std::uint64_t id) { return static_cast<Interpreter*>(vm)->waitingOn(id); }};
}
