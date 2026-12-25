// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// The elements of dynamic arrays, queues and associative arrays (VPI_SPEC.md,
// "Elements of containers"; IEEE 1800-2023 37.17 to 37.19, 37.22). An object
// keeps the way to its element, by places and indices, and finds the cell each
// time that it is asked: the place stays, and what is there can change.
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/wide.h"
#include "vpi_internal.h"
#include <algorithm>
#include <bit>
#include <charconv>
#include <limits>

namespace kirimasim::kernel {
namespace {
bool sameWords(std::span<const W4> a, std::span<const W4> b) {
    return std::ranges::equal(a, b, [](W4 x, W4 y) { return x.a == y.a && x.b == y.b; });
}
/// The words that an index takes at the front of the cell of an entry.
std::size_t keyWords(const VpiStep& step) {
    if (!step.key) return 0;
    return step.key->type.text ? 1 : wide::chunks(step.key->type.width);
}
/// A string as the source writes it (5.9), for the name of an element.
std::string asLiteral(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\')
            (out += '\\') += c;
        else if (byte >= 0x20 && byte < 0x7F)
            out += c;
        else
            for (const int shift : {-1, 6, 3, 0})
                out += shift < 0 ? '\\' : static_cast<char>('0' + ((byte >> shift) & 7));
    }
    return out + '"';
}
/// What such a name stands for.
std::string fromLiteral(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 == text.size()) {
            out += text[i];
            continue;
        }
        const char c = text[++i];
        const auto octal = [&](std::size_t at) {
            return at < text.size() && text[at] >= '0' && text[at] <= '7';
        };
        if (octal(i)) {
            unsigned byte = 0;
            for (int digits = 0; digits < 3 && octal(i); ++digits)
                byte = byte * 8 + static_cast<unsigned>(text[i++] - '0');
            --i;
            out += static_cast<char>(byte);
        } else
            out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
    }
    return out;
}
/// A number as an index of a type, or nothing for one that the type has not.
std::optional<VpiKey> keyOf(const VpiType& type, std::int64_t number) {
    if (type.text || type.real || type.width == 0) return std::nullopt;
    if (number < 0 && !type.signedValue) return std::nullopt;
    if (type.width < 64) {
        const auto top = std::int64_t{1} << (type.signedValue ? type.width - 1 : type.width);
        if (number >= top || (type.signedValue && number < -top)) return std::nullopt;
    }
    VpiKey key{type, std::vector<W4>(wide::chunks(type.width)), {}};
    for (std::size_t i = 0; i < key.words.size(); ++i) {
        const auto left = type.width - i * 64;
        const auto mask = left >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << left) - 1;
        const auto bits = i == 0       ? static_cast<std::uint64_t>(number)
                          : number < 0 ? ~std::uint64_t{0}
                                       : 0;
        key.words[i].a = bits & mask;
    }
    return key;
}
std::string keyName(const VpiKey& key) {
    if (key.type.text) return asLiteral(key.text);
    const auto low = key.words.front().a;
    const auto width = key.type.width;
    if (width <= 64) {
        if (!key.type.signedValue || ((low >> (width - 1)) & 1U) == 0) return std::to_string(low);
        return std::to_string(
            static_cast<std::int64_t>(width < 64 ? low | ~std::uint64_t{0} << width : low));
    }
    // One of more bits than a number of a name: as a hexadecimal literal.
    std::string digits;
    for (std::uint32_t bit = 0; bit < width; bit += 4)
        digits += "0123456789abcdef"[(key.words[bit / 64].a >> (bit % 64)) & 15U];
    while (digits.size() > 1 && digits.back() == '0')
        digits.pop_back();
    std::ranges::reverse(digits);
    return std::to_string(width) + "'h" + digits;
}
/// The index that such a hexadecimal literal is.
std::optional<VpiKey> wideKey(const VpiElements& level, std::string_view name) {
    if (!level.key || level.key->text || level.key->width <= 64) return std::nullopt;
    const auto prefix = std::to_string(level.key->width) + "'h";
    if (!name.starts_with(prefix) || name.size() == prefix.size()) return std::nullopt;
    VpiKey key{*level.key, std::vector<W4>(wide::chunks(level.key->width)), {}};
    std::uint32_t bit = 0;
    for (auto at = name.size(); at-- > prefix.size(); bit += 4) {
        const auto digit = std::string_view("0123456789abcdef").find(name[at]);
        if (digit == std::string_view::npos || bit >= key.type.width) return std::nullopt;
        key.words[bit / 64].a |= std::uint64_t{digit} << (bit % 64);
    }
    return key;
}
}  // namespace

bool operator==(const VpiStep& a, const VpiStep& b) {
    if (a.key.has_value() != b.key.has_value()) return false;
    if (!a.key) return a.place == b.place;
    return a.key->type == b.key->type && a.key->text == b.key->text &&
           sameWords(a.key->words, b.key->words);
}

/// The place of an element among those that the array has now.
std::optional<std::int64_t> Vpi::Impl::placeOf(HeapTypeId type, ContainerToken in,
                                               const VpiStep& step) {
    auto& heap = context.heap();
    if (!step.key) {
        const auto size = heap.size(type, in);
        return size && static_cast<std::uint64_t>(step.place) < size.value
                   ? std::optional(step.place)
                   : std::nullopt;
    }
    const auto& key = *step.key;
    const auto described = heap.describeType(type);
    if (!described) return std::nullopt;
    const W4 text{key.type.text ? context.strings().intern(key.text) : 0, 0};
    const KeyPart part{key.type.width, key.type.signedValue, key.type.text};
    std::vector<W4> cell(heap.words(described.value.element));
    const auto found =
        heap.locateKey(type, in, context.strings(), {&part, 1},
                       key.type.text ? std::span(&text, 1) : std::span<const W4>(key.words), cell);
    return found && found.value.found ? std::optional(found.value.index) : std::nullopt;
}

std::optional<Vpi::Impl::Element> Vpi::Impl::element(const VpiObjectInfo& info,
                                                     std::vector<HeapRoot>* path) {
    const auto root = rootWord(info);
    if (!root) return std::nullopt;
    auto& heap = context.heap();
    ContainerToken in{*root};
    Element at;
    for (const auto& step : info.steps) {
        if (in.bits == 0) return std::nullopt;
        if (path) path->push_back(HeapRoot::container(in));
        const auto type = heap.actualType(in);
        if (!type) return std::nullopt;
        const auto place = placeOf(type.value, in, step);
        const auto described = heap.describeType(type.value);
        if (!place || !described) return std::nullopt;
        const auto cell = heap.cell(type.value, in, place);
        if (!cell || cell.value.bits == 0) return std::nullopt;
        at = {described.value.element, cell.value, keyWords(step)};
        if (path) path->push_back(HeapRoot::cell(at.cell));
        if (&step == &info.steps.back()) break;
        const auto nested = heap.readNested(at.layout, at.cell, at.first);
        if (!nested) return std::nullopt;
        in = nested.value;
    }
    return at;
}

/// Its words now, those of the index left out.
std::optional<std::vector<W4>> Vpi::Impl::elementWords(const VpiObjectInfo& info) {
    const auto at = element(info);
    if (at) {
        auto& heap = context.heap();
        std::vector<W4> words(heap.words(at->layout));
        if (heap.readCell(at->layout, at->cell, words)) {
            words.erase(words.begin(), words.begin() + static_cast<std::ptrdiff_t>(at->first));
            return words;
        }
    }
    if (!errorPending) fail("VPI dynamic array element unavailable");
    return std::nullopt;
}

bool Vpi::Impl::writeElement(const VpiObjectInfo& target, const VpiValue& value, int flag) {
    if (flag != vpiNoDelay) {
        fail("an element of a dynamic array, a queue or an associative array takes no force");
        return false;
    }
    if (target.managed && !value.type.text) {
        fail("VPI writes no handle");
        return false;
    }
    if (!target.binding.writable) {
        fail("VPI write to readonly or unsupported net target");
        return false;
    }
    const auto at = element(target);
    if (!at) {
        if (!errorPending) fail("VPI dynamic array element unavailable");
        return false;
    }
    auto& heap = context.heap();
    std::vector<W4> words(heap.words(at->layout));
    bool written = static_cast<bool>(heap.readCell(at->layout, at->cell, words));
    if (written) {
        const auto data = std::span(words).subspan(at->first);
        auto given = value.words;
        if (value.type.real && value.type.width == 32) given.front().a = binary32(given.front().a);
        if (value.type.text)
            data.front() = given.front();
        else
            for (std::uint32_t bit = 0; bit < value.type.width; ++bit) {
                const auto to = target.binding.slot.lsb + bit;
                const auto one = std::uint64_t{1} << (to % 64);
                auto& word = data[to / 64];
                word.a = (word.a & ~one) | (((given[bit / 64].a >> (bit % 64)) & 1U) << (to % 64));
                word.b = (word.b & ~one) | (((given[bit / 64].b >> (bit % 64)) & 1U) << (to % 64));
            }
        written = static_cast<bool>(heap.writeCell(at->layout, at->cell, words));
    }
    if (!written) {
        fail("VPI could not write the element");
        return false;
    }
    return !context.scheduler().ending();
}

/// Makes what is said of a container what is said of one of its elements.
void Vpi::Impl::descend(VpiObjectInfo& part, VpiStep step, std::uint32_t type) {
    const auto held = std::move(part.elements.front());
    part.elements.erase(part.elements.begin());
    part.steps.push_back(std::move(step));
    part.managed = held.kind != 0 && !part.structure;
    if (part.structure && !part.elements.empty()) part.managed = true;
    part.type = held.type;
    part.dimensions = held.dimensions;
    part.binding.slot.lsb = 0;
    part.binding.rootWidth = part.binding.slot.width = part.managed ? 64 : held.type.width;
    part.scalar = false;
    part.elementKind = held.kind;
    if (held.kind == 0) {
        for (; type < model.size() && model[type].type == vpiArrayTypespec;
             type = linked(model[type], vpiElemTypespec)) {
            // An associative array has the array that an entry is as one
            // number, whose bounds only the declaration knows (4.2).
            if (!held.dimensions.empty()) continue;
            for (const auto row : typeParts(type, vpiRange)) {
                const auto [left, right] = part.dimensions.emplace_back(bounds(row));
                part.type.width /= static_cast<std::uint32_t>(std::abs(left - right)) + 1;
            }
        }
        part.binding.slot.width = part.type.width;
        shape(part, type);
        part.elementKind = part.kind;
    }
    part.kind = part.dimensions.empty() ? part.elementKind : int{vpiArrayVar};
}

vpiHandle Vpi::Impl::containerElement(vpiHandle whole, VpiStep step) {
    auto part = info(whole);
    const auto type = elementOf(whole);
    const auto index = "[" + (step.key ? keyName(*step.key) : std::to_string(step.place)) + "]";
    part.indexed = true;
    part.index = step.place;
    part.entry = step.key.has_value();
    part.parentName = part.name;
    part.name += index;
    part.leafName += index;
    descend(part, std::move(step), type);
    Object made;
    made.kind = Kind::Bound;
    made.parent = lasting(whole);
    made.named = false;
    made.info = std::move(part);
    return add(std::move(made));
}

vpiHandle Vpi::Impl::elementAt(vpiHandle whole, std::int64_t index) {
    const auto at = info(whole);
    const auto& level = at.elements.front();
    VpiStep step;
    if (!level.associative)
        step.place = index;
    else if (!level.key || level.key->text) {
        fail(level.key ? "an element with a string as its index is found by its name"
                       : "VPI finds no element by an index of this type");
        return nullptr;
    } else if (auto key = keyOf(*level.key, index))
        step.key = std::move(key);
    else
        return nullptr;
    return holds(at, step) ? containerElement(whole, std::move(step)) : nullptr;
}

vpiHandle Vpi::Impl::elementNamed(vpiHandle whole, std::string_view index) {
    if (index.starts_with('"')) {
        const auto at = info(whole);
        if (at.elements.empty() || !at.dimensions.empty() || !at.elements.front().key ||
            !at.elements.front().key->text)
            return nullptr;
        VpiStep step;
        step.key =
            VpiKey{*at.elements.front().key, {}, fromLiteral(index.substr(1, index.size() - 2))};
        return holds(at, step) ? containerElement(whole, std::move(step)) : nullptr;
    }
    if (const auto mark = index.find("'h"); mark != std::string_view::npos) {
        // An index of more bits than a number of a name, as keyName has it.
        const auto at = info(whole);
        VpiStep step;
        if (container(at)) step.key = wideKey(at.elements.front(), index);
        return step.key && holds(at, step) ? containerElement(whole, std::move(step)) : nullptr;
    }
    std::int64_t number = 0;
    const auto parsed = std::from_chars(index.begin(), index.end(), number);
    if (parsed.ec != std::errc{} || parsed.ptr != index.end()) return nullptr;
    const auto at = info(whole);
    if (container(at))
        return at.elements.front().key && at.elements.front().key->text ? nullptr
                                                                        : elementAt(whole, number);
    if (number < std::numeric_limits<PLI_INT32>::min() ||
        number > std::numeric_limits<PLI_INT32>::max())
        return nullptr;
    return vpi_handle_by_index(whole, static_cast<PLI_INT32>(number));
}

bool Vpi::Impl::holds(const VpiObjectInfo& at, const VpiStep& step) {
    const auto held = handleWord(at);
    if (!held || *held == 0) return false;
    const auto type = context.heap().actualType({*held});
    return type && placeOf(type.value, {*held}, step).has_value();
}

/// The text of an expression that is a string.
std::optional<std::string> Vpi::Impl::textNow(vpiHandle expression) {
    if (const auto row = computed(expression)) {
        auto now = evaluate(*row);
        return now && now->value.type.text ? std::optional(std::move(now->text)) : std::nullopt;
    }
    const auto* object = get(expression);
    if (object->kind == Kind::Model && model[object->row].string) return model[object->row].string;
    if (object->parameter && object->parameter->constantType == vpiStringConst)
        return object->parameter->text;
    const auto at = info(expression);
    const auto held = at.managed && at.kind == vpiStringVar ? handleWord(at) : std::nullopt;
    return held ? std::optional(std::string(context.strings().get(*held))) : std::nullopt;
}

std::optional<VpiStep> Vpi::Impl::stepNow(const VpiElements& level, vpiHandle index, bool effects) {
    VpiStep step;
    if (level.associative && !level.key) return std::nullopt;
    if (level.key && level.key->text) {
        auto text = textNow(index);
        if (!text) return std::nullopt;
        step.key = VpiKey{*level.key, {}, *std::move(text)};
        return step;
    }
    const auto value = indexNow(index, effects);
    if (errorPending || value.words.empty() || value.type.real ||
        std::ranges::any_of(value.words, [](W4 word) { return word.b != 0; }))
        return std::nullopt;
    // The index is converted to the type of the declaration (7.8).
    const auto type = level.key.value_or(VpiType{64, false, true, false});
    std::vector<W4> words(wide::chunks(type.width));
    wide::resize(words.data(), type.width, value.words.data(), value.type.width,
                 value.type.signedValue);
    if (level.key)
        step.key = VpiKey{type, std::move(words), {}};
    else
        step.place = static_cast<std::int64_t>(words.front().a);
    return step;
}

std::vector<vpiHandle> Vpi::Impl::containerElements(vpiHandle whole) {
    std::vector<vpiHandle> found;
    const auto at = info(whole);
    const auto held = handleWord(at);
    if (!held || *held == 0) return found;
    auto& heap = context.heap();
    const ContainerToken in{*held};
    const auto type = heap.actualType(in);
    const auto size = type ? heap.size(type.value, in) : HeapResult<std::uint64_t>{};
    const auto& level = at.elements.front();
    if (level.associative && !level.key) {
        fail("VPI finds no element by an index of this type");
        return found;
    }
    std::vector<W4> cell;
    if (level.key) cell.resize(heap.words(heap.describeType(type.value).value.element));
    for (std::uint64_t i = 0; size && i < size.value; ++i) {
        VpiStep step{static_cast<std::int64_t>(i), {}};
        if (level.key) {
            if (!heap.read(type.value, in, step.place, cell)) break;
            VpiKey key{*level.key, {}, {}};
            if (key.type.text)
                key.text = context.strings().get(cell.front().a);
            else
                key.words.assign(cell.begin(), cell.begin() + static_cast<std::ptrdiff_t>(
                                                                  wide::chunks(key.type.width)));
            step.key = std::move(key);
        }
        found.push_back(containerElement(whole, std::move(step)));
    }
    return found;
}

/// 37.17, detail 5: the index of an element of an associative array.
vpiHandle Vpi::Impl::keyConstant(const VpiKey& key) {
    Object made;
    made.kind = Kind::Constant;
    made.named = false;
    made.info.kind = vpiConstant;
    VpiValue value{key.type, key.words};
    if (key.type.text) {
        value.type = {static_cast<std::uint32_t>(std::max<std::size_t>(1, key.text.size()) * 8),
                      false, false, false};
        value.words.assign(wide::chunks(value.type.width), {});
        wide::fromText(value.words.data(), value.type.width, key.text);
    }
    made.info.type = value.type;
    made.parameter = std::make_unique<Parameter>(Parameter{
        std::move(value), key.type.text ? vpiStringConst : vpiBinaryConst, false, key.text});
    return add(std::move(made));
}

bool Vpi::Impl::monitorElement(Callback& cb) {
    if (!cb.target.dimensions.empty() || (cb.target.managed && cb.target.kind != vpiClassVar) ||
        cb.target.structure) {
        fail("a value callback needs an element that is a number or a class variable");
        return false;
    }
    watchElement(cb);
    context.scheduler().observeVpiContainers();
    return true;
}

bool Vpi::Impl::watchProperty(Callback& cb, std::uint64_t object) {
    const auto& at = cb.target.binding;
    auto& heap = context.heap();
    const auto cell = heap.objectCell({object, &heap},
                                      {ObjectClassId{static_cast<std::uint32_t>(at.second >> 32U)},
                                       static_cast<std::uint32_t>(at.second)});
    if (!cell) {
        fail("the property has no value to watch");
        return false;
    }
    cb.cell = cell.value.cell.bits;
    cb.running = ofObject(object);
    return true;
}

bool Vpi::Impl::watchWay(Callback& cb) {
    cb.path.clear();
    if (cb.cell != 0) cb.path.push_back(HeapRoot::cell({cb.cell}));
    return cb.target.steps.empty() || element(cb.target, &cb.path);
}

void Vpi::Impl::watchElement(Callback& cb) {
    const Quiet quiet(*this);
    if (!watchWay(cb)) return;
    if (cb.target.managed)
        cb.lastHandle = handleWord(cb.target).value_or(0);
    else
        cb.last = read(cb.target);
}

/// 38.36.1: the element that a callback names may be another now, or gone.
void Vpi::Impl::elementChanged(Callback& cb) {
    const auto handle = cb.lastHandle;
    const auto words = cb.last.words;
    watchElement(cb);
    if (cb.target.managed ? cb.lastHandle != handle : !sameWords(cb.last.words, words)) invoke(cb);
}

void Vpi::heapChanged(HeapRoot root) {
    if (!impl_ || root.bits == 0) return;
    auto& h = *impl_;
    const Impl::Telling telling(h);
    const auto holds = [&](const Impl::Callback& cb) {
        if (root.kind != HeapRoot::Kind::Container) return false;
        const Impl::Quiet quiet(h);
        return h.handleWord(cb.target) == root.bits;
    };
    const auto sizes = h.sizeChanges.size();
    const auto count = h.elementCallbacks.size();
    for (std::size_t i = 0; i < sizes; ++i) {
        auto& cb = *h.callbacks[h.sizeChanges[i]];
        if (cb.live && cb.target.kind == vpiArrayVar &&
            (std::ranges::contains(cb.path, root) || holds(cb)))
            h.sizeChanged(cb);
    }
    for (std::size_t i = 0; i < count; ++i) {
        auto& cb = *h.callbacks[h.elementCallbacks[i]];
        if (cb.live && std::ranges::contains(cb.path, root)) h.elementChanged(cb);
    }
    if (root.kind == HeapRoot::Kind::Cell) propertyChanged(root.bits);
}
}  // namespace kirimasim::kernel
