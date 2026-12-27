// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Included within Interpreter: the memory file tasks (SYSTEM_TASKS.md 7).

/// Where the elements of the memory of a memory file task are
/// (SIR_SPEC.md 8): in a slot, in the frame, where a ref to either
/// points, or packed into the words of a heap cell, which are read once
/// and written back when all of them have their values.
struct MemoryPlace {
    enum class Home : std::uint8_t { Slot, Frame, FrameRef, Cell, None };
    Home home = Home::None;  ///< None: no such element (7.4.5).
    kernel::MemShape shape;
    sir::Type element;
    sir::SlotId slot{0};
    std::uint32_t base = 0;  ///< In the slot, the element that is the first.
    sir::FrameVarId frame{0};
    W4 reference{};
    std::vector<W4> cell;
    std::int64_t firstBit = 0;  ///< In the cell, of the first element.
    std::int64_t step = 0;      ///< From an element to the next.
    bool changed = false;
    /// A container, whose elements each have a cell: its receiver, its
    /// type and value, what one element holds, and the element in `cell`.
    bool container = false;
    kernel::HeapTypeId type = kernel::kNone;
    kernel::ContainerToken token;
    std::uint32_t row = 1;
    std::size_t keyWords = 0;
    sir::TypeId entry = sir::kNone;
    std::optional<std::int64_t> selected;
    std::int64_t position = 0;
    bool found = false;
};

/// Finds the memory that operand 2 names; false when the run stops.
bool openMemory(Frame& f, const sir::Instr& in, bool load, MemoryPlace& to) {
    const Operand& m = in.operands[2];
    const auto shape = [&](std::span<const sir::ArrayDim> dims) {
        for (const auto& d : dims)
            to.shape.dims.push_back({d.left, d.right});
    };
    if (m.kind == Operand::Kind::Slot) {
        to.home = MemoryPlace::Home::Slot;
        to.slot = m.asSlot();
        to.element = d_.slot(to.slot).type;
        shape(d_.slot(to.slot).dims);
        return true;
    }
    const bool container = m.kind != Operand::Kind::Frame;
    const sir::FrameVar* const frame =
        container ? nullptr : &bodyFrame(act_.body)[m.asFrame().index()];
    if (frame != nullptr) {
        shape(frame->dims);
        to.element = frame->type;
        to.frame = m.asFrame();
        to.home = MemoryPlace::Home::Frame;
        if (frame->type.kind != sir::TypeKind::Ref) return true;
        to.element = frame->target;
    }
    const W4 r = to.reference = container ? value(m) : frameVar(to.frame);
    if (load && readonlyRef(r)) {
        frameStatus(kernel::ActivationError::ReadOnly);
        return false;
    }
    if (container) return openContainer(f, in, typeOf(m).detail, to);
    if (isFrameRef(r)) {
        to.home = MemoryPlace::Home::FrameRef;
        return true;
    }
    if (!isHeapRef(r)) {
        to.home = MemoryPlace::Home::Slot;
        to.slot = refSlot(r);
        to.base = refElem(r);
        return true;
    }
    // A property's elements are consecutive words of its object. A row
    // of a container is packed, its first element in the highest bits.
    const auto layout = refLayout(r);
    if (missingContainer(r) || (r.a == 0 && layout == kernel::kNone)) {
        to.home = MemoryPlace::Home::None;
        return true;
    }
    to.home = MemoryPlace::Home::Cell;
    to.cell.resize(heap_.words(layout));
    const auto at = static_cast<std::int64_t>(refWord(r));
    if (isPropertyRef(r)) {
        to.firstBit = at * 64;
        to.step = std::int64_t{chunksOf(to.element)} * 64;
    } else {
        to.step = -std::int64_t{to.element.width};
        const auto last = static_cast<std::int64_t>(sir::elementCount(*frame)) - 1;
        const bool element = isRowElementRef(r) || (invalidQueueRef(r) && at != 0);
        to.firstBit = element ? at : at * 64 - to.step * last;
    }
    return heapStatus(f, in, heap_.readCell(layout, kernel::CellToken{r.a}, to.cell));
}

bool openContainer(Frame& f, const sir::Instr& in, sir::TypeId type, MemoryPlace& to) {
    const auto& entry = d_.typeEntry(type);
    to.home = MemoryPlace::Home::Cell;
    to.container = true;
    to.entry = type;
    const auto actual = receiverType(to.reference);
    if (!heapStatus(f, in, actual.status) || !readReceiver(f, in, to.reference, to.token))
        return false;
    to.type = actual.value;
    const auto described = heap_.describeType(to.type);
    if (!heapStatus(f, in, described.status)) return false;
    to.cell.resize(heap_.words(described.value.element));
    to.element = entry.value;
    to.shape.dims.push_back({0, 0});
    if (const auto& row = entry.fixedRow) {
        to.element = row->leaf;
        if (row->dims.empty()) to.shape.dims.push_back({row->left, row->right});
        for (const auto& d : row->dims)
            to.shape.dims.push_back({d.left, d.right});
        to.row = entry.value.width / to.element.width;
    }
    to.step = -std::int64_t{to.element.width};
    if (entry.kind == sir::TypeEntryKind::Assoc) {
        const auto key = entry.keyParts.front();
        to.shape.key = kernel::MemKey{key.width, sir::isSigned(key)};
        to.keyWords = chunksOf(key);
    } else {
        const auto size = heap_.size(to.type, to.token);
        if (!heapStatus(f, in, size.status)) return false;
        if (size.value > UINT32_MAX / to.row)
            return heapStatus(f, in, {kernel::HeapError::ResourceLimit});
        to.shape.empty = size.value == 0;
        to.shape.dims[0].right = static_cast<std::int64_t>(size.value) - 1;
    }
    to.firstBit = static_cast<std::int64_t>(to.keyWords) * 64 -
                  to.step * (std::int64_t{to.row} - 1);
    return true;
}

/// Writes the words of a cell back, when some changed.
bool flushMemory(Frame& f, const sir::Instr& in, MemoryPlace& at) {
    if (at.home != MemoryPlace::Home::Cell || !std::exchange(at.changed, false)) return true;
    if (!at.container)
        return heapStatus(f, in,
                          heap_.writeCell(refLayout(at.reference),
                                          kernel::CellToken{at.reference.a}, at.cell));
    const auto status = at.found ? heap_.write(at.type, at.token, at.position, at.cell)
                                 : heap_.insert(at.type, at.token, at.position, at.cell);
    at.found = true;
    return heapStatus(f, in, status);
}

/// Makes `cell` that of an element of a container: of a position, or of
/// an index of an associative array, which may have no entry yet.
bool selectMemory(Frame& f, const sir::Instr& in, MemoryPlace& at, std::int64_t index) {
    if (at.selected == index) return true;
    if (!flushMemory(f, in, at)) return false;
    at.selected = index;
    at.position = index;
    at.found = true;
    if (at.shape.key) {
        const auto width = at.shape.key->width;
        const W4 key{static_cast<std::uint64_t>(index) &
                         (width < 64 ? (std::uint64_t{1} << width) - 1 : ~std::uint64_t{0}),
                     0};
        const auto place = heap_.locateKey(at.type, at.token, strings_,
                                           heapPlan().keyParts(at.entry), {&key, 1}, at.cell);
        if (!heapStatus(f, in, place.status)) return false;
        at.position = place.value.index;
        at.found = place.value.found;
        if (!at.found) {
            if (!heapStatus(f, in, heap_.missing(at.type, at.token, at.cell).status))
                return false;
            at.cell[0] = key;
            return true;
        }
    }
    return heapStatus(f, in, heap_.read(at.type, at.token, at.position, at.cell));
}

/// The bits of an element in the cell.
static std::pair<std::size_t, unsigned> memoryBits(const MemoryPlace& at, std::uint32_t e) {
    const auto bit = static_cast<std::uint64_t>(at.firstBit + at.step * std::int64_t{e});
    return {bit / 64, static_cast<unsigned>(bit % 64)};
}

bool readMemory(Frame& f, const sir::Instr& in, MemoryPlace& at, std::uint32_t e,
                std::span<W4> out) {
    switch (at.home) {
        case MemoryPlace::Home::Slot:
            readSlotWide(at.slot, at.base + e, 0, 0, out.data());
            return true;
        case MemoryPlace::Home::Frame: readFrame(at.frame, e, out); return true;
        case MemoryPlace::Home::FrameRef:
            frameStatus(
                refPlace(at.reference, std::uint64_t{e} * out.size(), at.element.width)
                    .read(out));
            return true;
        case MemoryPlace::Home::None: fillDefault(out.data(), at.element); return true;
        case MemoryPlace::Home::Cell: break;
    }
    if (at.container && !at.shape.key) {
        if (!selectMemory(f, in, at, e / at.row)) return false;
        e %= at.row;
    }
    const auto [word, bit] = memoryBits(at, e);
    kernel::wide::bits(out.data(), at.element.width, at.cell.data() + word,
                       bit + at.element.width, bit);
    return true;
}

bool writeMemory(Frame& f, const sir::Instr& in, MemoryPlace& at, const kernel::MemWord& w) {
    auto e = w.elem;
    switch (at.home) {
        case MemoryPlace::Home::Slot:
            writeSlotWide(at.slot, at.base + e, 0, 0, w.value.data());
            return true;
        case MemoryPlace::Home::Frame: writeFrame(at.frame, e, w.value); return true;
        case MemoryPlace::Home::FrameRef:
            frameStatus(
                refPlace(at.reference, std::uint64_t{e} * w.value.size(), at.element.width)
                    .write(w.value));
            return true;
        case MemoryPlace::Home::None: return true;
        case MemoryPlace::Home::Cell: break;
    }
    if (at.container) {
        if (!selectMemory(f, in, at, at.shape.key ? w.address : e / at.row)) return false;
        e %= at.row;
    } else if (at.reference.a == 0) {
        // An element that its queue does not have.
        return !invalidQueueRef(at.reference) ||
               heapStatus(
                   f, in, {kernel::HeapError::None, kernel::HeapWarning::InvalidQueueWrite});
    }
    const auto [word, bit] = memoryBits(at, e);
    kernel::wide::put(at.cell.data() + word, bit, w.value.data(), at.element.width);
    at.changed = true;
    return true;
}

/// The text of $writememb or $writememh: one word a line, every digit of
/// the width (SYSTEM_TASKS.md 7.2).
bool memoryText(Frame& f, const sir::Instr& in, MemoryPlace& at, bool hex,
                std::span<const std::optional<std::int64_t>, 2> range, std::string& text) {
    const bool fourState = sir::isFourState(at.element);
    std::vector<W4> v(chunksOf(at.element));
    std::vector<std::uint64_t> words;
    kernel::FormatSpec spec;
    spec.conv = hex ? 'h' : 'b';
    const auto line = [&](std::uint32_t e) {
        if (!readMemory(f, in, at, e, v)) return false;
        words = packed(v.data(), static_cast<std::uint32_t>(v.size()), fourState);
        text += kernel::formatInt({words.data(), at.element.width, fourState, false}, spec);
        text += '\n';
        return true;
    };
    if (!at.shape.key)
        return std::ranges::all_of(kernel::dumpOrder(at.shape, range[0], range[1]), line);
    const auto size = heap_.size(at.type, at.token);
    if (!heapStatus(f, in, size.status)) return false;
    const auto key = *at.shape.key;
    std::vector<std::int64_t> indices(size.value);
    for (std::size_t k = 0; k < indices.size(); ++k) {
        if (!heapStatus(
                f, in,
                heap_.read(at.type, at.token, static_cast<std::int64_t>(k), at.cell)))
            return false;
        auto bits = at.cell[0].a;
        if (key.isSigned && key.width < 64 && ((bits >> (key.width - 1)) & 1U) != 0)
            bits |= ~std::uint64_t{0} << key.width;
        indices[k] = static_cast<std::int64_t>(bits);
    }
    const auto inner = kernel::dumpOrder(at.shape, 0, 0);
    return std::ranges::all_of(
        kernel::dumpKeys(key, indices, range[0], range[1]), [&](std::uint32_t k) {
            text += kernel::addressLine(key, indices[k]);
            return selectMemory(f, in, at, indices[k]) && std::ranges::all_of(inner, line);
        });
}

/// $readmemb, $readmemh, $writememb and $writememh (file, memory[,
/// start[, finish]]): the kernel decides which elements of the memory
/// get which words (SIR_SPEC.md 8, SYSTEM_TASKS.md 7). A file that
/// cannot be opened, and one with text that is no word, are run-time
/// errors of the design; an address out of the range and a count of
/// words that does not match give warnings.
bool memoryFile(Frame& f, const sir::Process& p, const sir::Instr& in, bool load) {
    const auto& ops = in.operands;
    const std::string_view task = ops[0].text;
    const bool hex = task.back() == 'h';
    const std::string name(strings_.get(value(ops[1]).a));
    const bool heap = ops[2].kind == Operand::Kind::Temp ||
                      (ops[2].kind == Operand::Kind::Frame &&
                       bodyFrame(act_.body)[ops[2].asFrame().index()].type.kind ==
                           sir::TypeKind::Ref &&
                       isHeapRef(frameVar(ops[2].asFrame())));
    if (heap && !prepareHeap(f, in)) return false;
    MemoryPlace memory;
    if (!openMemory(f, in, load, memory)) return false;
    // A memory of an enumerated type: its row, then the addresses
    // (SIR_SPEC.md 8).
    const bool isEnum = ops.size() > 3 && ops[3].kind == Operand::Kind::Type;
    const std::size_t first = isEnum ? 4 : 3;
    std::array<std::optional<std::int64_t>, 2> address;
    for (std::size_t k = 0; k < 2 && first + k < ops.size(); ++k) {
        const W4 a = value(ops[first + k]);
        if (a.b != 0) {
            designErrorIn(p, in, std::string(task) + ": an address argument has x or z bits");
            return true;
        }
        address[k] = static_cast<std::int64_t>(a.a);
    }
    if (!load) {
        std::string text;
        if (!memoryText(f, in, memory, hex, address, text)) return false;
        const auto outcome = kernel::writeMemoryFile(files_.path(name, true), text);
        if (outcome == kernel::MemoryWrite::OpenError)
            designErrorIn(p, in,
                          std::string(task) + ": cannot open \"" + name + "\" for writing");
        else if (outcome == kernel::MemoryWrite::WriteError)
            designErrorIn(p, in, std::string(task) + ": cannot write \"" + name + "\"");
        return true;
    }
    bool readError = false;
    const auto text = kernel::readFile(files_.path(name, false), &readError);
    if (!text) {
        designErrorIn(p, in,
                      std::string(task) +
                          (readError ? ": cannot read \"" : ": cannot open \"") + name + "\"");
        return true;
    }
    const auto et = memory.element;
    std::vector<std::vector<W4>> items;
    if (isEnum)
        for (const sir::EnumItem& item : d_.types[ops[3].id].items) {
            const std::uint32_t o = constOff_[item.value.index()];
            items.emplace_back(consts_.begin() + o, consts_.begin() + o + chunksOf(et));
        }
    const kernel::MemLoad l =
        kernel::loadMemory(*text, hex, memory.shape, et.width, address[0], address[1],
                           options_.approximateTwoState || !sir::isFourState(et), items);
    for (const kernel::MemWord& w : l.words)
        if (!writeMemory(f, in, memory, w)) return false;
    if (!flushMemory(f, in, memory)) return false;
    if (memory.container && !l.words.empty() &&
        !storeReceiver(f, in, memory.reference, memory.token))
        return false;
    // An address in the file outside the range ends the load, which
    // the standard makes an error (21.4, SYSTEM_TASKS.md 7.1).
    if (!l.address.empty())
        designErrorWithResultIn(p, in, std::string(task) + ": " + l.address);
    if (!l.range.empty()) warnOnce(in, std::string(task) + ": " + l.range);
    if (!l.count.empty()) warnOnce(in, std::string(task) + ": " + l.count);
    if (!l.error.empty())
        designErrorIn(p, in, std::string(task) + ": \"" + name + "\" " + l.error);
    return true;
}
