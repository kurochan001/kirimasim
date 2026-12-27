// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/heap.h"
#include "kirimasim/kernel/strings.h"
#include <algorithm>
#include <limits>
#include <new>
#include <stdexcept>
#include <vector>

namespace kirimasim::kernel {
namespace {

std::size_t wordsOf(const KeyPart& part) {
    const bool word = part.string || part.object || part.handle || !part.element.empty();
    return word ? 1 : wordsFor(part.width);
}

/// Compares keys value by value (IEEE 7.8.3 to 7.8.5). What a key's containers
/// hold is read through the heap; the first failure of a read stays in `status`.
class KeyOrder {
public:
    KeyOrder(const Heap& heap, const Strings& strings) : heap_(heap), strings_(strings) {}

    /// Whether the values fill `count` words.
    static bool fits(std::span<const KeyPart> parts, std::size_t count) {
        std::size_t words = 0;
        for (const auto& part : parts) {
            const auto n = wordsOf(part);
            if (n == 0 || n > count - words) return false;
            words += n;
        }
        return words == count;
    }

    /// Whether no value has an X or Z bit.
    bool known(std::span<const KeyPart> parts, const W4* words) {
        for (const auto& part : parts) {
            const auto count = wordsOf(part);
            if (!part.element.empty()) {
                const Elements all(*this, words->a);
                std::vector<W4> element;
                for (std::uint64_t k = 0; k < all.size && status; ++k)
                    if (all.read(k, element) && !known(part.element, element.data())) return false;
            } else if (!part.string && !part.object && !part.handle &&
                       std::any_of(words, words + count, [](W4 w) { return w.b != 0; }))
                return false;
            words += count;
        }
        return true;
    }

    int compare(std::span<const KeyPart> parts, const W4* x, const W4* y) {
        for (const auto& part : parts) {
            const auto count = wordsOf(part);
            if (const int order = compare(part, x, y, count); order != 0) return order;
            x += count;
            y += count;
        }
        return 0;
    }

    HeapStatus status;

private:
    /// The elements of a container that a key holds; null is an empty one.
    struct Elements {
        Elements(KeyOrder& in, std::uint64_t bits) : order(in), token{bits} {
            if (bits == 0) return;
            const auto actual = order.heap_.actualType(token);
            order.note(actual.status);
            if (!actual) return;
            type = actual.value;
            const auto count = order.heap_.size(type, token);
            const auto shape = order.heap_.describeType(type);
            order.note(count.status);
            order.note(shape.status);
            if (!count || !shape) return;
            size = count.value;
            words = order.heap_.words(shape.value.element);
        }
        bool read(std::uint64_t at, std::vector<W4>& out) const {
            out.resize(words);
            order.note(order.heap_.read(type, token, static_cast<std::int64_t>(at), out));
            return static_cast<bool>(order.status);
        }
        KeyOrder& order;
        ContainerToken token;
        HeapTypeId type;
        std::uint64_t size = 0;
        std::size_t words = 0;
    };

    int compare(const KeyPart& part, const W4* x, const W4* y, std::size_t count) {
        if (part.object) {
            // Identities are never reused; null has identity 0 and comes first.
            const auto identity = [&](std::uint64_t bits) {
                const auto id = heap_.objectId({bits, bits != 0 ? &heap_ : nullptr});
                if (id.error != ObjectError::None) note({HeapError::InvalidType});
                return id.value;
            };
            return sign(identity(x->a), identity(y->a));
        }
        if (part.string) return strings_.get(x->a).compare(strings_.get(y->a));
        if (part.handle) return sign(x->a, y->a);
        if (!part.element.empty()) {
            if (x->a == y->a) return 0;
            const Elements left(*this, x->a), right(*this, y->a);
            std::vector<W4> a, b;
            for (std::uint64_t k = 0; k < std::min(left.size, right.size); ++k) {
                if (!left.read(k, a) || !right.read(k, b)) return 0;
                if (const int order = compare(part.element, a.data(), b.data()); order != 0)
                    return order;
            }
            return sign(left.size, right.size);
        }
        // Flipping the sign bit maps signed numerical order onto unsigned order.
        const auto top = part.signedIntegral ? std::uint64_t{1} << ((part.width - 1) % 64) : 0;
        for (std::size_t j = count; j > 0; --j) {
            const auto flip = j == count ? top : 0;
            if (x[j - 1].a != y[j - 1].a) return sign(x[j - 1].a ^ flip, y[j - 1].a ^ flip);
        }
        return 0;
    }
    static int sign(std::uint64_t x, std::uint64_t y) { return x == y ? 0 : x < y ? -1 : 1; }
    void note(HeapStatus result) {
        if (status) status = result;
    }

    const Heap& heap_;
    const Strings& strings_;
};

}  // namespace

HeapResult<KeyPosition> Heap::locateKey(HeapTypeId type, ContainerToken value,
                                        const Strings& strings, std::span<const KeyPart> parts,
                                        std::span<const W4> key,
                                        std::span<W4> cell) const noexcept {
    if (parts.empty() || key.size() >= cell.size() || !KeyOrder::fits(parts, key.size()))
        return {{}, {HeapError::InvalidType}};
    try {
        KeyOrder order(*this, strings);
        const bool known = order.known(parts, key.data());
        if (!order.status) return {{}, order.status};
        if (!known) return {};  // An invalid index (7.8.5, 7.8.6).
        if (const HeapError e = check(type, value); e != HeapError::None) return {{}, {e}};
        const Container* c = containers_.get(value.bits);
        if (c) recordRead(HeapRoot::container(value));
        if (!c || c->cells.empty()) return {{0, false, true}, {}};
        // The keys are compared where they are. An entry that is not the one
        // looked for tells nothing but its key, which never changes.
        const auto layout = types_[type.index()].element;
        if (words(layout) != cell.size()) return {{}, {HeapError::InvalidType}};
        const auto place = c->cells.find([&](CellToken token) {
            const Cell* entry = cells_.get(token.bits);
            if (!entry || entry->layout != layout) {
                order.status = {HeapError::InvalidHandle};
                return 0;
            }
            const int found = order.compare(parts, entry->words.data(), key.data());
            return order.status ? found : 0;
        });
        if (!order.status) return {{}, order.status};
        if (place.at > std::numeric_limits<std::int64_t>::max())
            return {{}, {HeapError::ResourceLimit}};
        const auto index = static_cast<std::int64_t>(place.at);
        if (place.exact)
            if (const auto status = readCellWords(layout, c->cells[place.at], 0, cell); !status)
                return {{}, status};
        return {{index, place.exact, true}, {}};
    } catch (const std::bad_alloc&) {
        return {{}, {HeapError::ResourceLimit}};
    } catch (const std::length_error&) {
        return {{}, {HeapError::ResourceLimit}};
    }
}
}  // namespace kirimasim::kernel
