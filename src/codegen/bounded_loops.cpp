// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "bounded_loops.h"
#include "kirimasim/codegen/model.h"
#include "known_values.h"
#include <algorithm>
#include <array>
#include <utility>

namespace kirimasim::codegen {
namespace {
using sir::Op;
using sir::Operand;
using Edges = std::vector<std::vector<std::size_t>>;
using Blocks = std::vector<sir::BasicBlock>;

// The counter of a loop: a whole local, or a whole variable of the module.
struct Counter {
    Operand::Kind kind;
    std::uint32_t id;
    bool stored(const sir::Instr& in) const {
        return in.op == (kind == Operand::Kind::Frame ? Op::Fstore : Op::Store) &&
               names(in.operands[0]);
    }
    bool loaded(const sir::Instr& in) const {
        return in.op == (kind == Operand::Kind::Frame ? Op::Fload : Op::Load) &&
               names(in.operands[0]);
    }
    bool names(const Operand& op) const { return op.kind == kind && op.id == id; }
};

// The value of a loop counter, followed through the blocks that test and step
// it. A loop whose test needs a value that is not known has no known number of
// rounds.
class CounterWalk {
public:
    CounterWalk(const sir::Design& design, Counter counter, const KnownValues& constants)
        : d_(design), counter_(counter), constants_(constants) {}

    // Runs one block. False when it stores a value into the counter that is
    // not known.
    bool run(const sir::BasicBlock& block) {
        values_ = constants_;
        test_.reset();
        for (const auto& in : block.instrs) {
            if (counter_.stored(in)) {
                counterValue_ = knownOperand(d_, in.operands[1], values_);
            } else if (in.op == Op::BrIf) {
                if (const auto v = knownOperand(d_, in.operands[0], values_); v && !v->words)
                    test_ = v->bits != 0;
            } else if (in.result != sir::kNone) {
                const auto v = counter_.loaded(in) ? counterValue_ : knownResult(d_, in, values_);
                if (v) values_.emplace(in.result.index(), *v);
            }
        }
        return counterValue_.has_value();
    }
    // Whether the branch at the end of the block is taken, when it is known.
    std::optional<bool> test() const { return test_; }

private:
    const sir::Design& d_;
    Counter counter_;
    const KnownValues& constants_;  ///< Values that are known wherever they are used.
    std::optional<KnownValue> counterValue_;
    std::optional<bool> test_;
    KnownValues values_;
};

// The edges that close a cycle, as pairs of latch and header, found by a walk
// in depth from the entry.
std::vector<std::pair<std::size_t, std::size_t>> backEdges(const Edges& outgoing) {
    enum : std::uint8_t { New, Open, Done };
    std::vector<std::uint8_t> state(outgoing.size(), New);
    std::vector<std::pair<std::size_t, std::size_t>> path{{0, 0}}, found;
    state[0] = Open;
    while (!path.empty()) {
        auto& [block, next] = path.back();
        if (next == outgoing[block].size()) {
            state[block] = Done;
            path.pop_back();
            continue;
        }
        const auto to = outgoing[block][next++];
        if (state[to] == Open) found.emplace_back(block, to);
        if (state[to] == New) {
            state[to] = Open;
            path.emplace_back(to, 0);
        }
    }
    return found;
}

// The blocks of the loop that a back edge closes, or nothing when other code
// can enter the loop past its header.
std::vector<std::size_t> loopBlocks(const Edges& incoming, std::size_t latch, std::size_t header) {
    std::vector<bool> member(incoming.size());
    std::vector<std::size_t> region{header};
    member[header] = true;
    if (latch != header) {
        member[latch] = true;
        region.push_back(latch);
    }
    for (std::size_t i = 1; i < region.size(); ++i) {
        if (!region[i]) return {};
        for (const auto from : incoming[region[i]])
            if (!member[from]) {
                member[from] = true;
                region.push_back(from);
            }
    }
    return region;
}

// The rounds of a loop that counts in one variable, at most `kMostRounds`.
struct Rounds {
    Counter counter;
    std::uint32_t count;
};
constexpr std::uint32_t kMostRounds = 4096;
std::optional<Rounds> rounds(const sir::Design& design, const Blocks& blocks,
                             const KnownValues& constants, const Edges& incoming, std::size_t latch,
                             std::size_t header, const std::vector<std::size_t>& region) {
    if (!header || latch == header || incoming[header].size() != 2 ||
        blocks[header].instrs.back().op != Op::BrIf || blocks[latch].instrs.back().op != Op::Br ||
        !blocks[header].params.empty())
        return {};
    const auto before = incoming[header][incoming[header][0] == latch ? 1 : 0];
    if (before == latch || std::ranges::contains(region, before)) return {};
    // One branch of the test stays in the loop and the other leaves it.
    const auto& branch = blocks[header].instrs.back();
    const bool stays = std::ranges::contains(region, std::size_t{branch.operands[1].id});
    if (stays == std::ranges::contains(region, std::size_t{branch.operands[2].id})) return {};
    // The latch steps the counter, and nothing else in the loop writes it.
    std::optional<Counter> counter;
    for (const auto& in : blocks[latch].instrs)
        if (in.op == Op::Fstore || in.op == Op::Store) {
            if (counter) return {};
            counter = Counter{in.operands[0].kind, in.operands[0].id};
        }
    if (!counter) return {};
    for (const auto b : region)
        if (b != latch && std::ranges::any_of(blocks[b].instrs,
                                              [&](const auto& in) { return counter->stored(in); }))
            return {};
    CounterWalk walk(design, *counter, constants);
    if (!walk.run(blocks[before])) return {};
    for (std::uint32_t round = 0; round <= kMostRounds; ++round) {
        walk.run(blocks[header]);
        if (!walk.test()) return {};
        if (*walk.test() != stays) return Rounds{*counter, round};
        if (!walk.run(blocks[latch])) return {};
    }
    return {};
}

bool edges(const Blocks& blocks, Edges& incoming, Edges& outgoing) {
    for (std::size_t b = 0; b < blocks.size(); ++b) {
        const auto& block = blocks[b];
        if (block.instrs.empty() || std::ranges::any_of(block.params, [](const auto& p) {
                return !sir::isIntegral(p.type);
            }))
            return false;
        for (const auto& arg : block.instrs.back().operands)
            if (arg.kind == Operand::Kind::Block) {
                outgoing[b].push_back(arg.id);
                incoming[arg.id].push_back(b);
            }
    }
    return true;
}

// Whether a local can be a loop counter, by number: it is read and written
// as a whole, and by loads and stores only. Nothing is returned for a body
// that reaches a local in a way that generated code does not follow.
std::optional<std::vector<bool>> counters(const Blocks& blocks, std::size_t locals) {
    std::vector<bool> whole(locals, true);
    for (const auto& block : blocks)
        for (const auto& in : block.instrs)
            for (std::size_t i = 0; i < in.operands.size(); ++i) {
                const auto& arg = in.operands[i];
                if (arg.kind != Operand::Kind::Frame) continue;
                if (in.op == Op::StoreBits && !i)
                    whole[arg.id] = false;
                else if (arg.lsb || arg.width)
                    return {};
                else if (in.op == Op::Call)  // An output of the function.
                    whole[arg.id] = false;
                else if (i || (in.op != Op::Fload && in.op != Op::Fstore))
                    return {};
            }
    return whole;
}

// The loops of a body that count in one of its locals.
std::optional<BoundedLoops> localLoops(const sir::Design& design, const Blocks& blocks,
                                       std::size_t locals, const KnownValues& constants) {
    const auto whole = counters(blocks, locals);
    if (!whole) return {};
    const auto count = blocks.size();
    Edges incoming(count), outgoing(count);
    if (!edges(blocks, incoming, outgoing)) return {};
    BoundedLoops plan(count);
    std::vector<std::uint64_t> visits(count, 1);
    for (const auto& [latch, header] : backEdges(outgoing)) {
        const auto region = loopBlocks(incoming, latch, header);
        if (region.empty()) return {};
        const auto n = rounds(design, blocks, constants, incoming, latch, header, region);
        if (!n || n->counter.kind != Operand::Kind::Frame || !(*whole)[n->counter.id]) return {};
        for (const auto b : region) {
            // A nested loop repeats its rounds in each round of the outer one.
            visits[b] *= std::uint64_t{n->count} + (b == header ? 1 : 0);
            if (visits[b] > std::uint64_t{1} << 24U) return {};
        }
        plan.latch[latch] = true;
    }
    for (std::size_t b = 0; b < count; ++b)
        plan.extraVisits[b] = static_cast<std::uint32_t>(visits[b] ? visits[b] - 1 : 0);
    return plan;
}
}  // namespace

std::optional<BoundedLoops> functionLoops(const sir::Design& design, const sir::Subroutine& sub,
                                          const KnownValues& constants) {
    return localLoops(design, sub.blocks, sub.frame.size(), constants);
}

std::optional<BoundedLoops> frameLoops(const sir::Design& design, sir::ProcessId id) {
    const auto& process = design.process(id);
    const bool combinational =
        process.kind == sir::ProcessKind::Comb || process.kind == sir::ProcessKind::CombAt;
    const bool clocked =
        process.kind == sir::ProcessKind::Ff || process.kind == sir::ProcessKind::FfPlain;
    if ((!combinational && !clocked) || process.frame.empty() ||
        !process.activation.scopes.empty() || !process.activation.extents.empty() ||
        process.activation.inheritCaptures || process.parent.kind != sir::Owner::Kind::None ||
        design.foreignReflection || !design.foreignObjects.empty())
        return {};
    for (const auto& trigger : process.triggers)
        if (trigger.guard != sir::kNone || trigger.watch != sir::kNone) return {};
    if (!std::ranges::all_of(process.frame, supportsScalarField)) return {};
    for (const auto& block : process.blocks)
        for (const auto& in : block.instrs)
            if (clocked &&
                (in.op == Op::Store || in.op == Op::StoreElem || in.op == Op::StoreBits) &&
                in.operands[0].kind != Operand::Kind::Frame)
                return {};
    const auto ownsFrame = [&](sir::Owner owner) {
        return owner.kind == sir::Owner::Kind::Process && owner.asProcess() == id;
    };
    if (std::ranges::any_of(design.subroutines,
                            [&](const auto& sub) { return ownsFrame(sub.frameOf); }) ||
        std::ranges::any_of(design.processes,
                            [&](const auto& child) { return ownsFrame(child.parent); }))
        return {};
    return localLoops(design, process.blocks, process.frame.size(), {});
}

std::vector<sir::ProcessId> exclusiveSlotOwners(const sir::Design& d) {
    // These tables can bind storage without an instruction's direct slot
    // operand (sampled inputs, late NBA lvalues and interface/reflection).
    if (d.foreignReflection || !d.foreignObjects.empty() || !d.foreignArguments.empty() ||
        !d.nbaLayouts.empty() || !d.clockingBlocks.empty() || !d.sampledInputs.empty() ||
        !d.interfaces.empty() || !d.classes.empty() || !d.strengthNodes.empty() ||
        !d.strengthOrigins.empty() || !d.strengthEdges.empty() || !d.modulePaths.empty() ||
        !d.timingChecks.empty())
        return {};
    std::vector<sir::ProcessId> owners(d.slots.size(), sir::kNone);
    std::vector<bool> shared(d.slots.size());
    const auto use = [&](sir::SlotId slot, sir::ProcessId process) {
        if (slot == sir::kNone) return;
        auto& owner = owners[slot.index()];
        if (process == sir::kNone || (owner != sir::kNone && owner != process))
            shared[slot.index()] = true;
        else
            owner = process;
    };
    const auto operands = [&](const auto& blocks, sir::ProcessId pid) {
        for (const auto& block : blocks)
            for (const auto& in : block.instrs)
                for (const auto& arg : in.operands)
                    if (arg.kind == Operand::Kind::Slot) use(arg.asSlot(), pid);
    };
    for (std::uint32_t p = 0; p < d.processes.size(); ++p) {
        const auto& proc = d.processes[p];
        const sir::ProcessId id{p};
        operands(proc.blocks, id);
        for (const auto& range : proc.writes)
            use(range.slot, id);
        for (const auto& trigger : proc.triggers)
            use(trigger.range.slot, id);
    }
    for (const auto& sub : d.subroutines) {
        operands(sub.blocks, sir::kNone);
        for (const auto& param : sub.params)
            use(param.slot, sir::kNone);
    }
    for (const auto& slot : d.slots) {
        use(slot.viewOf, sir::kNone);
        use(slot.driverOf, sir::kNone);
    }
    std::vector<bool> named(d.slots.size());
    for (const auto& name : d.names) {
        if (named[name.slot.index()]) shared[name.slot.index()] = true;
        named[name.slot.index()] = true;
    }
    for (std::size_t i = 0; i < owners.size(); ++i) {
        const auto& slot = d.slots[i];
        if (shared[i] || slot.kind != sir::SlotKind::Var || slot.flags || !slot.dims.empty() ||
            slot.viewOf != sir::kNone || slot.driverOf != sir::kNone ||
            slot.subroutine != sir::kNone)
            owners[i] = sir::kNone;
    }
    return owners;
}

std::optional<BoundedLoops> slotLoops(const sir::Design& d, sir::ProcessId id,
                                      std::span<const sir::ProcessId> owners) {
    const auto& p = d.process(id);
    if (owners.empty() || p.kind != sir::ProcessKind::CombAt || !p.frame.empty() ||
        p.parent.kind != sir::Owner::Kind::None || !p.activation.scopes.empty() ||
        !p.activation.extents.empty() || p.activation.inheritCaptures)
        return {};
    const auto count = p.blocks.size();
    Edges incoming(count), outgoing(count);
    if (!edges(p.blocks, incoming, outgoing)) return {};
    // One loop, which the caller takes out of the control flow.
    const auto back = backEdges(outgoing);
    if (back.size() != 1) return {};
    const auto [latch, header] = back.front();
    const auto region = loopBlocks(incoming, latch, header);
    if (region.empty()) return {};
    const auto loop = rounds(d, p.blocks, {}, incoming, latch, header, region);
    if (!loop || loop->counter.kind != Operand::Kind::Slot || owners[loop->counter.id] != id)
        return {};
    const auto type = d.slots[loop->counter.id].type;
    if (type != sir::s4(32) && type != sir::u4(32)) return {};
    // Other accesses of the counter, such as a store of one of its parts or a
    // reference to it, would leave the number of rounds open.
    for (const auto& block : p.blocks)
        for (const auto& in : block.instrs)
            for (const auto& op : in.operands)
                if (loop->counter.names(op) && (op.lsb || op.width || op.firstElem || op.numElems ||
                                                (in.op != Op::Load && !loop->counter.stored(in))))
                    return {};
    BoundedLoops plan(count);
    plan.slotCounter = sir::SlotId{loop->counter.id};
    plan.latch[latch] = true;
    for (const auto b : region)
        plan.extraVisits[b] = loop->count;
    return plan;
}
}  // namespace kirimasim::codegen
