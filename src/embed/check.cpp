// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/embed/check.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "kirimasim/kernel/scalar_value.h"
#include "kirimasim/kernel/w4.h"
#include "kirimasim/sir/types.h"

// LIB_EXPORT_SPEC.md 2 refuses a design that would schedule an event at a
// later time than the present: M runs only when the host calls it, so an
// event at a later time would wait for a call that may never come. The
// check reads the SIR, where every container of a construct (a module's
// process, a task, a class method, a fork branch) has become the same
// instructions; a delay is accepted only when it is a constant whose value
// as a delay (kernel::delayValue, 9.4.1) is 0, as that stays in the time
// slot. The embedded core checks the same at run time after each call.

namespace kirimasim::embed {
namespace {

constexpr std::string_view kRule = " (LIB_EXPORT_SPEC.md 2)";

/// The value of a constant as a delay in ticks, as the kernel reads it
/// (kernel::delayValue): 0 when a bit is x or z (9.4.1), nothing past the
/// largest time.
std::optional<std::uint64_t> constantDelay(const sir::Design& d, sir::ConstId id) {
    const auto& c = d.constants[id.index()];
    std::vector<kernel::W4> words;
    words.reserve(c.aWords.size());
    for (std::size_t i = 0; i < c.aWords.size(); ++i)
        words.push_back({c.aWords[i], i < c.bWords.size() ? c.bWords[i] : 0U});
    return kernel::delayValue(words);
}

bool wholeSlot(const sir::Operand& o) {
    return o.kind == sir::Operand::Kind::Slot && o.lsb == 0 && o.width == 0 && o.firstElem == 0 &&
           o.numElems == 0;
}

/// The constants that a slot can hold, for a private slot (one with no name
/// in the name table) that no instruction writes except by storing a
/// constant into all of it, and that nothing but a load reads: the front
/// keeps a constant delay of a MOS gate in such a slot. Nothing for any
/// other slot: a variable of the design, which has a name, holds what is
/// written at run time, whatever writes it (LIB_EXPORT_SPEC.md 2, `#d`
/// with `d` a variable).
class ConstantSlots {
public:
    explicit ConstantSlots(const sir::Design& d) : stored_(d.slots.size()), other_(d.slots.size()) {
        for (const auto& name : d.names)
            if (name.slot.index() < other_.size()) other_[name.slot.index()] = true;
        const auto scan = [&](const std::vector<sir::BasicBlock>& blocks) {
            for (const auto& block : blocks)
                for (const auto& in : block.instrs)
                    for (std::size_t k = 0; k < in.operands.size(); ++k) {
                        const auto& o = in.operands[k];
                        if (o.kind != sir::Operand::Kind::Slot || o.id >= other_.size()) continue;
                        if (in.op == sir::Op::Load && k == 0 && wholeSlot(o)) continue;
                        if (in.op == sir::Op::Store && k == 0 && wholeSlot(o) &&
                            in.operands.size() == 2 &&
                            in.operands[1].kind == sir::Operand::Kind::Const) {
                            stored_[o.id].push_back(in.operands[1].asConst());
                            continue;
                        }
                        other_[o.id] = true;
                    }
        };
        for (const auto& process : d.processes)
            scan(process.blocks);
        for (const auto& subroutine : d.subroutines)
            scan(subroutine.blocks);
    }
    [[nodiscard]] const std::vector<sir::ConstId>* constants(sir::SlotId slot) const {
        if (slot.index() >= other_.size() || other_[slot.index()]) return nullptr;
        return &stored_[slot.index()];
    }

private:
    std::vector<std::vector<sir::ConstId>> stored_;
    std::vector<bool> other_;
};

enum class Delay : std::uint8_t { Zero, Later, RunTime };

/// What a delay operand of an instruction in `blocks` can be.
Delay delayOf(const sir::Design& d, const ConstantSlots& slots,
              const std::vector<sir::BasicBlock>& blocks, const sir::Operand& o) {
    if (o.kind == sir::Operand::Kind::Const)
        return constantDelay(d, o.asConst()) == std::optional<std::uint64_t>{0} ? Delay::Zero
                                                                                : Delay::Later;
    if (o.kind != sir::Operand::Kind::Temp) return Delay::RunTime;
    // A temp has one defining instruction in its process or subroutine.
    for (const auto& block : blocks)
        for (const auto& in : block.instrs) {
            if (in.result != o.asTemp()) continue;
            if (in.op != sir::Op::Load || in.operands.empty() || !wholeSlot(in.operands[0]))
                return Delay::RunTime;
            const auto* constants = slots.constants(in.operands[0].asSlot());
            if (constants == nullptr) return Delay::RunTime;
            for (const auto c : *constants)
                if (constantDelay(d, c) != std::optional<std::uint64_t>{0}) return Delay::Later;
            return Delay::Zero;
        }
    return Delay::RunTime;
}

struct DelayOperands {
    std::string_view what;
    std::size_t first = 0;  ///< The first delay operand, from the end when `fromEnd`.
    std::size_t count = 1;
    bool fromEnd = false;
};

/// The delay operands of an instruction, if it has any.
std::optional<DelayOperands> delayOperands(const sir::Instr& in) {
    using sir::Op;
    switch (in.op) {
        case Op::WaitDelay: return DelayOperands{"a delay control", 0, 1, false};
        case Op::NbaDelay:
        case Op::NbaElemDelay:
        case Op::NbaBitsDelay:
        case Op::NbaRefDelay:
        case Op::NbaRefElemDelay:
        case Op::NbaRefBitsDelay:
        case Op::NbaStrCharDelay: return DelayOperands{"an intra-assignment delay", 1, 1, true};
        case Op::DriveDelay:
            return DelayOperands{"a delay of a continuous assignment or a gate", 2, 3, false};
        case Op::StrengthDriveDelay:
            return DelayOperands{"a delay of a continuous assignment or a gate", 2, 3, false};
        case Op::DriveWholeDelay:
            return DelayOperands{"a delay of a net or of a continuous assignment", 2, 1, false};
        case Op::StrengthEdgeDelay: return DelayOperands{"a delay of a switch", 2, 2, false};
        case Op::TriggerNb:
            if (in.operands.size() < 2) return std::nullopt;
            return DelayOperands{"a delay of a nonblocking event trigger", 1, 1, false};
        default: return std::nullopt;
    }
}

void checkInstruction(const sir::Design& d, const ConstantSlots& slots,
                      const std::vector<sir::BasicBlock>& blocks, const sir::Instr& in,
                      std::vector<Refusal>& out) {
    if (const auto delay = delayOperands(in)) {
        const auto n = in.operands.size();
        if (delay->first + delay->count > n) return;  // the verifier keeps the shapes
        const std::size_t first = delay->fromEnd ? n - delay->first : delay->first;
        for (std::size_t i = first; i < first + delay->count; ++i) {
            const auto value = delayOf(d, slots, blocks, in.operands[i]);
            if (value == Delay::Zero) continue;
            out.push_back(
                {in.loc, "a library cannot have " + std::string(delay->what) +
                             (value == Delay::Later ? " that is not 0"
                                                    : " whose value is known only at run time") +
                             std::string(kRule)});
            return;
        }
        return;
    }
    if (in.op == sir::Op::WaitDpi) {
        out.push_back({in.loc, "a library cannot call a DPI-C import" + std::string(kRule)});
        return;
    }
    if (in.op != sir::Op::Syscall || in.operands.empty()) return;
    const auto& name = in.operands.front().text;
    if (name == "$dpi.call")
        out.push_back({in.loc, "a library cannot call a DPI-C import" + std::string(kRule)});
    else if (name == "$vpi.call")
        out.push_back(
            {in.loc, "a library cannot call a VPI system task or function" + std::string(kRule)});
    else if (name == "$sdf_annotate")
        out.push_back(
            {in.loc, "a library cannot annotate delays with $sdf_annotate" + std::string(kRule)});
}

void checkBlocks(const sir::Design& d, const ConstantSlots& slots,
                 const std::vector<sir::BasicBlock>& blocks, std::vector<Refusal>& out) {
    for (const auto& block : blocks)
        for (const auto& in : block.instrs)
            checkInstruction(d, slots, blocks, in, out);
}

bool isZero(const std::optional<std::uint64_t>& delay) { return delay && *delay == 0; }

std::string inQuotes(std::string_view name) { return "'" + std::string(name) + "'"; }

}  // namespace

std::vector<PortShape> portShapes(const sir::Design& design, std::span<const PortFacts> ports,
                                  bool twoState, std::vector<Refusal>& refusals) {
    std::vector<PortShape> shapes;
    for (const auto& p : ports) {
        const auto refuse = [&](std::string_view why) {
            refusals.push_back({p.loc, "port " + inQuotes(p.name) + " " + std::string(why) +
                                           "; a library's ports are inputs and outputs of "
                                           "integral types" +
                                           std::string(kRule)});
        };
        switch (p.direction) {
            case PortDirection::InOut: refuse("is an inout port"); continue;
            case PortDirection::Ref: refuse("is a ref port"); continue;
            case PortDirection::None: refuse("is not one input or output"); continue;
            case PortDirection::In:
            case PortDirection::Out: break;
        }
        if (!p.integral || p.width == 0) {
            refuse("is not of an integral type");
            continue;
        }
        if (!p.slot || p.slot->index() >= design.slots.size()) {
            refuse("is not one variable or net of the top");
            continue;
        }
        const auto& slot = design.slot(*p.slot);
        if (!slot.dims.empty() || !sir::isIntegral(slot.type) || slot.type.width != p.width) {
            refuse("is not one variable or net of the top");
            continue;
        }
        shapes.push_back({p.name, slot.name, p.width, p.direction == PortDirection::Out,
                          p.fourState && !twoState, p.scalar,
                          p.spelling.empty() ? p.name : p.spelling, p.isSigned});
    }
    return shapes;
}

std::vector<Refusal> designRefusals(const sir::Design& design) {
    std::vector<Refusal> out;
    const ConstantSlots slots(design);
    for (const auto& process : design.processes)
        checkBlocks(design, slots, process.blocks, out);
    for (const auto& subroutine : design.subroutines) {
        checkBlocks(design, slots, subroutine.blocks, out);
        if (!subroutine.dpiExport.empty())
            out.push_back({subroutine.loc, "a library cannot export " + inQuotes(subroutine.name) +
                                               " through DPI-C" + std::string(kRule)});
    }
    for (const auto& net : design.netDelays)
        if (!std::ranges::all_of(net.delays, isZero))
            out.push_back(
                {net.loc, "a library cannot have a net delay that is not 0" + std::string(kRule)});
    // A trireg net's charge decays after its decay time (28.16.2): the
    // slot that holds the charge has it, and its delay row the position.
    for (std::size_t i = 0; i < design.slots.size(); ++i) {
        if (!design.slots[i].decay) continue;
        sir::SourceLoc loc;
        for (const auto& net : design.netDelays)
            if (net.net.index() == i || net.undelayed.index() == i) loc = net.loc;
        out.push_back(
            {loc, "a library cannot have a trireg net whose charge decays" + std::string(kRule)});
    }
    for (const auto& path : design.modulePaths)
        out.push_back({path.loc, "a library cannot have a module path" + std::string(kRule)});
    for (const auto& check : design.timingChecks)
        out.push_back({check.loc, "a library cannot have a timing check" + std::string(kRule)});
    for (const auto& block : design.clockingBlocks)
        for (const auto& output : block.outputs)
            if (output.skew != 0)
                out.push_back({output.loc, "a library cannot have a clocking output skew that "
                                           "is not 0" +
                                               std::string(kRule)});
    std::ranges::stable_sort(
        out, {}, [](const Refusal& r) { return std::tuple(r.loc.file, r.loc.line, r.loc.column); });
    const auto [first, last] = std::ranges::unique(out, [](const Refusal& a, const Refusal& b) {
        return a.loc.file == b.loc.file && a.loc.line == b.loc.line &&
               a.loc.column == b.loc.column && a.message == b.message;
    });
    out.erase(first, last);
    return out;
}

}  // namespace kirimasim::embed
