// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The callbacks on statements (IEEE 1800-2023 38.36.1; VPI_SPEC.md, "Callbacks
// on statements"). Whoever runs the design tells which statement is about to
// execute or has executed, and only of those that this file asked about.
#include <algorithm>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/wide.h"
#include "vpi_internal.h"

namespace kirimasim::kernel {
namespace {
/// The statement that a reason is about, for the reasons whose value is that
/// of its left-hand side.
constexpr int resultOf(int reason) noexcept {
    return reason == cbForce      ? vpiForce
           : reason == cbRelease  ? vpiRelease
           : reason == cbAssign   ? vpiAssignStmt
           : reason == cbDeassign ? vpiDeassign
                                  : 0;
}
}  // namespace

bool Vpi::Impl::aboutStatement(const s_cb_data& data) {
    if (data.reason == cbValueChange) {
        const auto* object = data.obj ? get(data.obj) : nullptr;
        return object && object->row < model.size() && model[object->row].type == vpiEventStmt;
    }
    return data.reason == cbStmt || data.reason == cbDisable || resultOf(data.reason) != 0;
}

void Vpi::atStatement(std::uint32_t row, bool after) {
    if (!impl_) return;
    auto& h = *impl_;
    const auto found = h.statementCallbacks.find({row, after});
    if (found == h.statementCallbacks.end()) return;
    // One that a callback places here waits for the next execution.
    const auto placed = found->second;
    for (const auto id : placed)
        if (auto& cb = *h.callbacks[id]; cb.live)
            h.invoke(cb, cb.data.reason == cbDisable ? cb.data.obj : h.modelHandle(row));
}

/// Whether the arrows of the statements lead from one up to an object, without
/// going out of an instance (38.36.1.3).
bool Vpi::Impl::statementIn(std::uint32_t row, std::uint32_t whole) {
    // No design is deeper than it has rows.
    for (std::size_t steps = 0; steps < model.size() && row != whole; ++steps) {
        if (row >= model.size() || instanceType(model[row].type)) return false;
        const auto owner = holderOf(row);
        row = owner < model.size() ? owner : model[row].scope;
    }
    return row == whole;
}

/// What the left-hand side of an assign, deassign, force or release names.
std::vector<vpiHandle> Vpi::Impl::leftSide(std::uint32_t statement) {
    std::vector<vpiHandle> parts;
    const auto add = [&](const auto& self, std::uint32_t row, int relation) -> void {
        for (const auto& link : model[row].links)
            if (link.relation == relation)
                for (const auto part : link.rows) {
                    if (model[part].type == vpiOperation)
                        self(self, part, vpiOperand);
                    else
                        parts.push_back(modelHandle(part));
                }
    };
    add(add, statement, vpiLhs);
    return parts;
}

std::pair<VpiObjectInfo, VpiValue> Vpi::Impl::leftValue(std::uint32_t statement) {
    const auto parts = leftSide(statement);
    if (parts.size() == 1) return {info(parts.front()), read(parts.front())};
    // A concatenation, its last part in the lowest bits (11.4.12).
    std::pair<VpiObjectInfo, VpiValue> whole;
    auto& [object, value] = whole;
    for (auto part = parts.rbegin(); part != parts.rend(); ++part) {
        const auto one = read(*part);
        if (errorPending) return whole;
        const auto low = value.type.width;
        value.type.width += one.type.width;
        value.type.four = value.type.four || one.type.four;
        value.words.resize(wide::chunks(value.type.width));
        for (std::uint32_t bit = 0; bit < one.type.width; ++bit) {
            const auto at = low + bit;
            const auto& from = one.words[bit / 64];
            value.words[at / 64].a |= ((from.a >> (bit % 64)) & 1U) << (at % 64);
            value.words[at / 64].b |= ((from.b >> (bit % 64)) & 1U) << (at % 64);
        }
    }
    object.kind = vpiOperation;
    object.type = value.type;
    return whole;
}

/// The statements that a registration is about; none after an error.
std::optional<std::vector<std::uint32_t>> Vpi::Impl::statementsOf(const s_cb_data& data) {
    const auto refuse = [&](const char* why) {
        if (!errorPending) fail(why);
        return std::nullopt;
    };
    const auto* object = data.obj ? get(data.obj) : nullptr;
    if (data.obj && !object) return std::nullopt;
    const auto whole = object ? object->row : UINT32_MAX;
    const int type = whole < model.size() ? model[whole].type : 0;
    std::vector<std::uint32_t> on;
    const auto every = [&](auto&& test) {
        for (std::uint32_t row = 0; row < model.size(); ++row)
            if (test(row)) on.push_back(row);
        return on;
    };
    if (data.reason == cbStmt) {
        if (statementType(type)) return std::vector{whole};
        if (!processType(type) && !scopeRow(type))
            return refuse("a statement callback needs a statement, or what holds statements");
        return every(
            [&](std::uint32_t row) { return model[row].executes && statementIn(row, whole); });
    }
    if (data.reason == cbValueChange) return std::vector{whole};  // An event statement.
    if (data.reason == cbDisable) {
        const bool call = type == vpiSysTaskCall || type == vpiSysFuncCall;
        if (!call && type != vpiNamedBegin && type != vpiNamedFork && type != vpiTask &&
            type != vpiFunction)
            return refuse("a disable callback needs a named block, a task or a system task call");
        return every([&](std::uint32_t row) {
            if (model[row].type != vpiDisable) return false;
            const auto& links = model[row].links;
            const auto named = std::ranges::find(links, vpiExpr, &VpiModelLink::relation);
            if (named == links.end()) return false;
            const auto target = named->rows.front();
            return call ? statementIn(whole, target) : whole == target;
        });
    }
    const int statement = resultOf(data.reason);
    if (!object) {
        if (data.reason != cbForce && data.reason != cbRelease)
            return refuse("an assign or deassign callback needs an object");
        return every([&](std::uint32_t row) { return model[row].type == statement; });
    }
    if (type == statement) return std::vector{whole};
    if (statementType(type)) return refuse("this statement never has the reason of the callback");
    const auto target = info(data.obj);
    if (errorPending) return std::nullopt;
    if (!target.binding.isSlot || !target.dimensions.empty() || target.structure)
        return refuse("the callback needs a statement or a whole signal");
    if (target.kind == vpiRegBit || target.kind == vpiBitSelect)
        return refuse("a bit-select of a variable has no force, release or disable callback");
    return every([&](std::uint32_t row) {
        if (model[row].type != statement) return false;
        return std::ranges::any_of(leftSide(row), [&](vpiHandle part) {
            const Quiet quiet(*this);
            const auto other = info(part);
            const auto& a = target.binding.slot;
            const auto& b = other.binding.slot;
            return !errorPending && other.binding.isSlot && a.slot == b.slot && a.elem == b.elem &&
                   a.lsb < b.lsb + other.type.width && b.lsb < a.lsb + target.type.width;
        });
    });
}

vpiHandle Vpi::Impl::registerStatement(const s_cb_data& data) {
    if (data.time && data.time->type != vpiSuppressTime && data.time->type != vpiSimTime &&
        data.time->type != vpiScaledRealTime) {
        fail("invalid statement callback time format");
        return nullptr;
    }
    auto on = statementsOf(data);
    if (!on) return nullptr;
    if (callbacks.size() >= 0x80000000U) {
        context.scheduler().resourceLimit();
        return nullptr;
    }
    const auto id = static_cast<std::uint32_t>(callbacks.size());
    auto cb = std::make_unique<Callback>();
    cb->ordinal = id;
    cb->data = data;
    if (data.time) {
        cb->time = *data.time;
        cb->data.time = &cb->time;
    }
    cb->data.value = nullptr;
    if (data.value && resultOf(data.reason) != 0) {
        cb->value.format = data.value->format;
        cb->data.value = &cb->value;
    }
    cb->target.unit = precision;
    if (data.obj) {
        cb->target = info(data.obj);
        if (const auto row = get(data.obj)->row; row < model.size())
            if (const auto module = moduleOf(row)) cb->target.unit = info(module).unit;
    }
    cb->onStatements = true;
    cb->statements = std::move(*on);
    callbacks.push_back(std::move(cb));
    const bool after = data.reason != cbStmt;
    for (const auto row : callbacks[id]->statements) {
        auto& placed = statementCallbacks[{row, after}];
        placed.push_back(id);
        if (placed.size() == 1) modelWatch(modelOwner, row, after, true);
    }
    Object handle;
    handle.kind = Kind::Callback;
    handle.site = id;
    return callbacks[id]->handle = add(std::move(handle));
}

void Vpi::Impl::removeStatement(std::uint32_t callback) {
    const bool after = callbacks[callback]->data.reason != cbStmt;
    for (const auto row : callbacks[callback]->statements) {
        const auto found = statementCallbacks.find({row, after});
        std::erase(found->second, callback);
        if (!found->second.empty()) continue;
        statementCallbacks.erase(found);
        modelWatch(modelOwner, row, after, false);
    }
    callbacks[callback]->statements.clear();
}
}  // namespace kirimasim::kernel
