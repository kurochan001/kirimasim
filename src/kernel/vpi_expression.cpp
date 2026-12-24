// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// The values of expressions (VPI_SPEC.md, "Values of expressions"; IEEE
// 1800-2023 37.3.5, 38.15, 38.36.1). The design evaluates them: here is only
// who asks, and when.
#include "kirimasim/kernel/context.h"
#include "vpi_internal.h"
#include <algorithm>
#include <utility>

namespace kirimasim::kernel {
void Vpi::expressions(const VpiExpressions& source) { implementation().expressions = source; }

std::optional<Vpi::Impl::Computed> Vpi::Impl::computed(vpiHandle handle) {
    const auto* object = get(handle);
    if (!object || object->kind != Kind::Model) return std::nullopt;
    Computed found{.row = object->row, .bit = {}};
    if (object->info.kind == vpiContAssignBit) {
        // 37.47: a bit of what the assignment drives.
        const auto* whole = get(object->parent);
        if (!whole || whole->kind != Kind::Model) return std::nullopt;
        found = {.row = whole->row, .bit = static_cast<std::uint32_t>(object->constant)};
    }
    // An assignment, a terminal and the like have the value of an expression,
    // which can be a variable or a net.
    const auto own = found.row;
    while (!model[found.row].computes && model[found.row].reads < model.size())
        found.row = model[found.row].reads;
    const auto type = model[own].type;
    const bool other = found.row != own && (type == vpiContAssign || type == vpiPrimTerm);
    return model[found.row].computes || other ? std::optional(found) : std::nullopt;
}

std::optional<Vpi::Impl::Evaluated> Vpi::Impl::evaluate(const Computed& at) {
    Evaluated now;
    if (!model[at.row].computes) {
        now.value = read(modelHandle(at.row));
        if (errorPending || now.value.words.empty()) return std::nullopt;
    } else if (!expressions.evaluate ||
               !expressions.evaluate(expressions.owner, at.row, now.value, now.text)) {
        // A null handle, for example, is no error of the run here.
        fail(now.text.empty() ? "the expression cannot be evaluated now" : now.text);
        return std::nullopt;
    }
    if (at.bit) {
        const auto word = now.value.words[*at.bit / 64];
        const auto shift = *at.bit % 64;
        now.value.words.assign(1, {(word.a >> shift) & 1U, (word.b >> shift) & 1U});
        now.value.type = {.width = 1, .four = now.value.type.four};
    }
    return now;
}

bool Vpi::Impl::watched(std::uint32_t row, std::vector<SlotPart>& parts) {
    const auto& source = model[row];
    if (source.computes) return expressions.reads(expressions.owner, row, parts);
    if (source.value) return true;
    const auto storage = info(modelHandle(row));
    if (errorPending || storage.managed || !storage.binding.isSlot || !storage.dimensions.empty())
        return false;
    const auto& at = storage.binding.slot;
    parts.push_back({at.slot, at.elem, 1, at.lsb, at.width});
    return true;
}

bool Vpi::Impl::watchExpression(Callback& cb, const Computed& at) {
    if (model[at.row].effects) {
        fail("a value callback on an expression with side effects");
        return false;
    }
    if (!watched(at.row, cb.parts)) {
        fail("a value callback on an expression that reads more than variables and nets");
        return false;
    }
    auto now = evaluate(at);
    if (!now) return false;
    if (now->value.type.text) {
        fail("a value callback on a string");  // 38.36.1 leaves strings out.
        return false;
    }
    cb.expression = at;
    cb.last = std::move(now->value);
    return true;
}

bool Vpi::Impl::reads(const Callback& cb, SlotId slot) noexcept {
    return std::ranges::contains(cb.parts, slot, &SlotPart::slot);
}

void Vpi::Impl::expressionChanged(Callback& cb, SlotId slot, std::uint32_t element) {
    if (!cb.expression || std::ranges::none_of(cb.parts, [&](const SlotPart& part) {
            return part.slot == slot && element >= part.firstElem &&
                   (part.numElems == 0 || element - part.firstElem < part.numElems);
        }))
        return;
    // An error of the application's last call is not one of this value.
    const bool earlier = std::exchange(errorPending, false);
    auto now = evaluate(*cb.expression);
    errorPending = earlier;
    if (!now || std::ranges::equal(now->value.words, cb.last.words,
                                   [](W4 a, W4 b) { return a.a == b.a && a.b == b.b; }))
        return;
    cb.last = std::move(now->value);
    invoke(cb);
}
}  // namespace kirimasim::kernel
