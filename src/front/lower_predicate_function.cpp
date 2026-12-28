// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Static functions in the predicates of properties. IEEE 1800-2023 16.6 asks
// that a function called there be automatic or preserve no state information.
// One that preserves none gives what an automatic one would, and that is what
// the predicate calls: a copy whose variables live in its frame, since a
// predicate writes no slot (ASSERTION_COVERAGE_SPEC.md, "Sampled operands").
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "lowerer.h"

namespace kirimasim::front {
namespace {

using sir::Op;
using sir::Operand;

// Which bits of the function's own variables every path has written, one
// variable after the other.
using Bits = std::vector<bool>;

class StatelessCopy {
public:
    StatelessCopy(sir::Design& design, sir::SubroutineId id)
        : design_(design), copy_(design.subroutine(id)) {
        if (copy_.automatic) return;
        copy_.automatic = true;
        for (const auto& param : copy_.params)
            add(param.slot, id);
        for (const auto& block : copy_.blocks)
            for (const auto& in : block.instrs)
                for (const auto& operand : in.operands)
                    if (operand.kind == Operand::Kind::Slot) add(operand.asSlot(), id);
    }

    // The copy, or nothing if a call may read what an earlier one has left.
    std::optional<sir::Subroutine> make() {
        if (!simple_) return {};
        Bits entry(bits_);
        for (auto& param : copy_.params) {
            const auto found = variables_.find(param.slot);
            if (found == variables_.end()) continue;
            mark(entry, found->second, 0, found->second.width);
            param.slot = sir::kNone;
            param.frameVar = found->second.frame;
        }
        if (!writesBeforeReads(std::move(entry))) return {};
        for (auto& block : copy_.blocks)
            for (auto& in : block.instrs)
                if (!toFrame(in)) return {};
        return std::move(copy_);
    }

private:
    struct Variable {
        std::size_t first = 0;
        std::uint32_t width = 0;
        sir::FrameVarId frame;
    };

    void add(sir::SlotId id, sir::SubroutineId owner) {
        if (id == sir::kNone || variables_.contains(id)) return;
        const auto& slot = design_.slot(id);
        if (slot.subroutine != owner) return;
        const bool real =
            slot.type.kind == sir::TypeKind::Real || slot.type.kind == sir::TypeKind::ShortReal;
        if (!slot.dims.empty() || !(sir::isIntegral(slot.type) || real)) {
            simple_ = false;
            return;
        }
        // A real is read and written as a whole.
        const auto width = real ? 1 : slot.type.width;
        const sir::FrameVarId frame{static_cast<std::uint32_t>(copy_.frame.size())};
        variables_.emplace(id, Variable{bits_, width, frame});
        bits_ += width;
        sir::FrameVar row;
        row.name = slot.name.substr(slot.name.rfind('.') + 1);
        row.type = slot.type;
        row.declType = slot.declType;
        copy_.frame.push_back(std::move(row));
    }

    [[nodiscard]] const Variable* variable(const sir::Instr& in) const {
        if (in.operands.empty() || in.operands.front().kind != Operand::Kind::Slot) return nullptr;
        const auto found = variables_.find(in.operands.front().asSlot());
        return found == variables_.end() ? nullptr : &found->second;
    }

    static void mark(Bits& bits, const Variable& v, std::uint32_t lsb, std::uint32_t width) {
        std::fill_n(bits.begin() + static_cast<std::ptrdiff_t>(v.first + lsb), width, true);
    }

    bool writesBeforeReads(Bits entry) const {
        std::vector<std::optional<Bits>> written(copy_.blocks.size());
        written.front() = std::move(entry);
        std::vector<std::size_t> pending{0};
        while (!pending.empty()) {
            const auto at = pending.back();
            pending.pop_back();
            Bits bits = written[at].value_or(Bits(bits_));
            if (!walk(copy_.blocks[at], bits)) return false;
            for (const auto& in : copy_.blocks[at].instrs) {
                for (const auto& to : in.operands) {
                    if (to.kind == Operand::Kind::Block && meet(written[to.id], bits))
                        pending.push_back(to.id);
                }
            }
        }
        return true;
    }

    // Leaves in `known` what both have; true if that changes it.
    static bool meet(std::optional<Bits>& known, const Bits& other) {
        if (!known) {
            known = other;
            return true;
        }
        bool changed = false;
        for (std::size_t k = 0; k < other.size(); ++k) {
            if (!(*known)[k] || other[k]) continue;
            (*known)[k] = false;
            changed = true;
        }
        return changed;
    }

    // Adds what the block writes; false if it reads bits that some path to it
    // has not written.
    bool walk(const sir::BasicBlock& block, Bits& bits) const {
        for (const auto& in : block.instrs) {
            const auto* v = variable(in);
            if (v == nullptr) continue;
            const auto& place = in.operands.front();
            const auto width = place.width == 0 ? v->width : place.width;
            if (in.op == Op::Store) {
                mark(bits, *v, place.lsb, width);
            } else if (in.op == Op::Load) {
                const auto from = bits.begin() + static_cast<std::ptrdiff_t>(v->first + place.lsb);
                if (std::find(from, from + width, false) != from + width) return false;
            }
        }
        return true;
    }

    // The same instruction on the frame, where only `store.bits` names a part.
    bool toFrame(sir::Instr& in) {
        const auto* v = variable(in);
        if (v == nullptr) return true;
        const auto place = in.operands.front();
        const bool whole = place.width == 0 || place.width == v->width;
        in.operands.front() = Operand::frame(v->frame);
        if (in.op == Op::Load && whole) {
            in.op = Op::Fload;
        } else if (in.op == Op::Store && whole) {
            in.op = Op::Fstore;
        } else if (in.op == Op::Store) {
            const sir::ConstId position{static_cast<std::uint32_t>(design_.constants.size())};
            sir::Constant c;
            c.type = sir::s2(64);
            c.aWords = {place.lsb};
            design_.constants.push_back(std::move(c));
            in.op = Op::StoreBits;
            in.operands.insert(in.operands.begin() + 1, Operand::constant(position));
        } else if (in.op == Op::StoreBits) {
            in.operands.front().lsb = place.lsb;
            in.operands.front().width = place.width;
        } else {
            return false;
        }
        return true;
    }

    sir::Design& design_;
    sir::Subroutine copy_;
    std::map<sir::SlotId, Variable> variables_;
    std::size_t bits_ = 0;
    bool simple_ = true;
};

// The functions that a body calls.
std::vector<sir::SubroutineId> calledBy(const sir::Subroutine& fn) {
    std::vector<sir::SubroutineId> called;
    for (const auto& block : fn.blocks)
        for (const auto& in : block.instrs)
            for (const auto& operand : in.operands)
                if (operand.kind == Operand::Kind::Subroutine)
                    called.push_back(operand.asSubroutine());
    return called;
}

// Whether a function that a predicate would call is static, and whether one
// names a variable of another, which a copy would not write.
struct Reached {
    bool isStatic = false;
    bool foreign = false;
};
Reached reachedFrom(const sir::Design& design, sir::SubroutineId root) {
    Reached found;
    std::vector<sir::SubroutineId> all{root};
    for (std::size_t k = 0; k < all.size(); ++k) {
        const auto id = all[k];
        const auto& fn = design.subroutine(id);
        found.isStatic = found.isStatic || !fn.automatic;
        for (const auto& block : fn.blocks)
            for (const auto& in : block.instrs)
                for (const auto& operand : in.operands)
                    if (operand.kind == Operand::Kind::Slot) {
                        const auto owner = design.slot(operand.asSlot()).subroutine;
                        found.foreign = found.foreign || (owner != sir::kNone && owner != id);
                    }
        for (const auto called : calledBy(fn))
            if (std::ranges::find(all, called) == all.end()) all.push_back(called);
    }
    return found;
}

}  // namespace

std::optional<sir::SubroutineId> Lowerer::predicateFunction(sir::SubroutineId id) {
    // While its copy is made, a function has none: a static function that calls
    // itself shares its variables with the inner call.
    const auto [known, first] = predicateFunctions_.try_emplace(id);
    if (!first) return known->second;
    const auto reached = reachedFrom(design_, id);
    if (!reached.isStatic) {
        predicateFunctions_[id] = id;
        return id;
    }
    if (reached.foreign) return {};
    std::map<sir::SubroutineId, sir::SubroutineId> callees;
    for (const auto called : calledBy(design_.subroutine(id))) {
        const auto copy = predicateFunction(called);
        if (!copy) return {};
        callees.emplace(called, *copy);
    }
    auto made = StatelessCopy(design_, id).make();
    if (!made) return {};
    for (auto& block : made->blocks)
        for (auto& in : block.instrs)
            for (auto& operand : in.operands)
                if (operand.kind == Operand::Kind::Subroutine)
                    operand = Operand::subroutine(callees.at(operand.asSubroutine()));
    made->name += ".$predicate";
    const sir::SubroutineId copy{static_cast<std::uint32_t>(design_.subroutines.size())};
    design_.subroutines.push_back(std::move(*made));
    argParams_[copy] = argParams_[id];
    predicateFunctions_[id] = copy;
    return copy;
}

}  // namespace kirimasim::front
