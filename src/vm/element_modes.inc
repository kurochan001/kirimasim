// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The modes of the elements of random arrays (IEEE 1800-2023 18.4 and 18.8;
// SIR_SPEC.md 5.11). Part of Interpreter, included in vm.cpp.

/// An array and each of its elements are active or not. An element has the
/// mode of the array, but for those that `others` marks by position.
struct ElementModes {
    bool array = true;  ///< That of the array, and so of its size.
    std::vector<bool> others;

    [[nodiscard]] bool of(std::uint64_t at) const {
        return array != (at < others.size() && others[at]);
    }
    /// Whether the array has anything that is random.
    [[nodiscard]] bool any() const { return array || std::ranges::contains(others, true); }
    void set(std::uint64_t at, bool on) {
        if (at >= others.size()) others.resize(at + 1);
        others[at] = on != array;
    }
    /// 18.4: an element that stays keeps its mode, and a new one is active.
    void resize(std::uint64_t kept, std::uint64_t size) {
        if (others.size() > kept) others.resize(kept);
        if (array) return;
        others.resize(kept);
        others.resize(size, true);
    }
};

/// Where the modes of a random array are: its bit in the field with those of
/// its class, and the field with the marks of its elements, if it has one.
struct ElementModePlace {
    sir::ClassFieldId bits, marks;
    std::uint32_t bit = 0;
};
[[nodiscard]] ElementModePlace elementModePlace(sir::ClassFieldId array) const {
    const auto& set = d_.constraintSets[d_.classes[array.declaring.index()].constraints.index()];
    const auto k = static_cast<std::size_t>(std::ranges::find(set.variables, array.index) -
                                            set.variables.begin());
    return {{array.declaring, set.randModeField},
            {array.declaring, k < set.elementModes.size() ? set.elementModes[k] : sir::kNone},
            static_cast<std::uint32_t>(k)};
}

bool readElementModes(Frame& f, const sir::Instr& in, kernel::ObjectToken object,
                      sir::ClassFieldId array, ElementModes& modes) {
    modes = {};
    const auto place = elementModePlace(array);
    const auto read = [&](sir::ClassFieldId id, std::vector<W4>& out) {
        out.assign(chunksOf(d_.classes[id.declaring.index()].fields[id.index].type), W4{});
        auto property = heapPlan().property(object, id);
        return objectStatus(f, in, property.error) &&
               objectStatus(f, in, property.value.read({out.data(), out.size()}));
    };
    std::vector<W4> words;
    if (!read(place.bits, words)) return false;
    modes.array = ((words[place.bit / 64].a >> (place.bit % 64)) & 1) != 0;
    if (place.marks.index == sir::kNone) return true;
    if (!read(place.marks, words)) return false;
    const auto type = elementModeQueue(place.marks);
    const kernel::ContainerToken marks{words[0].a};
    const auto size = heap_.size(type, marks);
    if (!heapStatus(f, in, size.status)) return false;
    modes.others.resize(size.value);
    for (std::uint64_t k = 0; k < size.value; ++k) {
        W4 mark{};
        if (!heapStatus(f, in, heap_.read(type, marks, static_cast<std::int64_t>(k), {&mark, 1})))
            return false;
        modes.others[k] = mark.a != 0;
    }
    return true;
}

bool writeElementModes(Frame& f, const sir::Instr& in, kernel::ObjectToken object,
                       sir::ClassFieldId array, const ElementModes& modes) {
    const auto place = elementModePlace(array);
    const auto type = elementModeQueue(place.marks);
    auto property = heapPlan().property(object, place.marks);
    W4 word{};
    if (!objectStatus(f, in, property.error) ||
        !objectStatus(f, in, property.value.read({&word, 1})))
        return false;
    kernel::ContainerToken marks{word.a};
    const auto now = heap_.size(type, marks);
    if (!heapStatus(f, in, now.status)) return false;
    // No mark is needed after the last one that is set.
    auto count = modes.others.size();
    while (count != 0 && !modes.others[count - 1])
        --count;
    W4 mark{};
    for (auto k = count; k < now.value; ++k)
        if (!heapStatus(f, in, heap_.pop(type, marks, false, {&mark, 1}))) return false;
    for (std::uint64_t k = 0; k < count; ++k) {
        mark = {modes.others[k] ? 1U : 0U, 0};
        const auto status =
            k < now.value ? heap_.write(type, marks, static_cast<std::int64_t>(k), {&mark, 1})
                          : heap_.push(type, marks, false, {&mark, 1});
        if (!heapStatus(f, in, status)) return false;
    }
    word = {marks.bits, 0};
    return objectStatus(f, in, property.value.write({&word, 1}));
}

[[nodiscard]] kernel::HeapTypeId elementModeQueue(sir::ClassFieldId marks) {
    const auto& field = d_.classes[marks.declaring.index()].fields[marks.index];
    return heapPlan().containers()[field.type.detail.index()];
}

/// 18.4: a random array got another size, by randomize() or new[].
bool resizeElementModes(Frame& f, const sir::Instr& in, kernel::ObjectToken object,
                        sir::ClassFieldId array, std::uint64_t kept, std::uint64_t size) {
    if (elementModePlace(array).marks.index == sir::kNone) return true;
    ElementModes modes;
    if (!readElementModes(f, in, object, array, modes)) return false;
    if (modes.array && modes.others.empty()) return true;
    modes.resize(kept, size);
    return writeElementModes(f, in, object, array, modes);
}

/// object.elementmode, object.elementmode.set and object.elementmode.resize.
Exit elementModeInstruction(Frame& f, const sir::Instr& in, kernel::ObjectToken object) {
    const auto& ops = in.operands;
    const sir::ClassFieldId id{sir::ClassId{ops[0].id}, ops[0].member};
    const auto& field = d_.classes[ops[0].id].fields[ops[0].member];
    if (!prepareHeap(f, in)) return Exit::Error;
    std::uint64_t size = 0;
    if (field.dims.empty()) {
        W4 word{};
        auto property = heapPlan().property(object, id);
        if (!objectStatus(f, in, property.error) ||
            !objectStatus(f, in, property.value.read({&word, 1})))
            return Exit::Error;
        const auto now = heap_.size(heapPlan().containers()[field.type.detail.index()],
                                    kernel::ContainerToken{word.a});
        if (!heapStatus(f, in, now.status)) return Exit::Error;
        size = now.value;
    }
    if (in.op == Op::ObjectElementModeResize) {
        const auto made = static_cast<std::uint64_t>(value(ops[2]).a);
        const auto kept = value(ops[3]).a != 0 ? std::min(size, made) : 0;
        return resizeElementModes(f, in, object, id, kept, made) ? Exit::Ret : Exit::Error;
    }
    // The elements that the indices name: one, or all under some dimensions.
    const std::size_t first = in.op == Op::ObjectElementMode ? 2 : 3;
    const auto given = ops.size() - first;
    std::optional<std::uint64_t> at = 0;
    std::uint64_t count = 1;
    if (!field.dims.empty()) {
        const auto rest = field.dims.begin() + static_cast<std::ptrdiff_t>(given);
        at = elementOf({field.dims.begin(), rest}, ops, first);
        for (const auto& dim : std::span(rest, field.dims.end()))
            count *= static_cast<std::uint64_t>(std::abs(dim.left - dim.right)) + 1;
        if (at) *at *= count;
    } else if (given != 0) {
        const auto index = indexOf(ops[first]);
        if (index && *index >= 0 && static_cast<std::uint64_t>(*index) < size)
            at = static_cast<std::uint64_t>(*index);
        else
            at.reset();
    }
    if (!at) {
        warnOnce(in, "rand_mode of an element that the array does not have " +
                         std::string(first == 2 ? "gives 0" : "is ignored"));
        if (first == 2) temp(in.result) = {0, 0};
        return Exit::Ret;
    }
    ElementModes modes;
    if (given != 0 && !readElementModes(f, in, object, id, modes)) return Exit::Error;
    if (in.op == Op::ObjectElementMode) {
        temp(in.result) = {modes.of(*at) ? 1U : 0U, 0};
        return Exit::Ret;
    }
    // Without an index every element has the mode of the array again.
    for (std::uint64_t k = 0; given != 0 && k < count; ++k)
        modes.set(*at + k, value(ops[2]).a != 0);
    return writeElementModes(f, in, object, id, modes) ? Exit::Ret : Exit::Error;
}
