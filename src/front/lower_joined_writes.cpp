// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The writes of one assignment (SIR_SPEC.md 5.3). An assignment to a
// structure, an array or a concatenation is several writes, and an event
// control that is evaluated between two of them sees a value that the design
// never gave. asOneWrite puts a mark before the first and after the last;
// here the marks that nothing can tell from their absence go again, so the
// bodies that no such event control reads stay as they are.
#include "kirimasim/sir/monitor_reads.h"
#include "lowerer.h"
#include <algorithm>
#include <map>
#include <span>
#include <vector>

namespace kirimasim::front {
namespace {
using sir::Op;
using sir::Operand;

/// What one item of an event control reads, with its condition.
struct Reader {
    std::vector<sir::SlotRange> slots;
    bool objects = false;  ///< Reads through references or handles too.
};

class Readers {
public:
    explicit Readers(const sir::Design& design) : design_(design) {
        for (const auto& process : design.processes) {
            for (const auto& trigger : process.triggers) {
                if (trigger.watch != sir::kNone) add(trigger.watch, {});
                if (trigger.guard == sir::kNone) continue;
                if (trigger.watch != sir::kNone)
                    add(trigger.guard, slots(trigger.watch));
                else
                    add(trigger.guard, {trigger.range});
            }
            scan(process.blocks);
        }
        for (const auto& subroutine : design.subroutines)
            scan(subroutine.blocks);
        // What is evaluated from the tables of the design: the clocks and
        // conditions of properties and covergroups. The event that such a
        // condition goes with is not looked for.
        for (std::uint32_t i = 0; i < design.subroutines.size(); ++i) {
            const auto kind = design.subroutines[i].kind;
            if (seen_.contains(i) ||
                (kind != sir::SubroutineKind::Watch && kind != sir::SubroutineKind::Guard))
                continue;
            add(sir::SubroutineId{i}, {});
            loose_ = loose_ || kind == sir::SubroutineKind::Guard;
        }
    }

    /// Whether an item reads two of these places. A place without a slot is
    /// one that a reference or a handle names.
    [[nodiscard]] bool see(std::span<const sir::SlotRange> written) const {
        return std::ranges::any_of(readers_, [&](const Reader& reader) {
            const auto read = std::ranges::count_if(written, [&](const auto& place) {
                if (place.slot == sir::kNone) return true;
                return std::ranges::any_of(reader.slots, [&](const auto& range) {
                    return range.slot == place.slot &&
                           sir::overlaps(design_.slot(place.slot), range, place);
                });
            });
            return read >= (loose_ ? 1 : 2);
        });
    }

private:
    [[nodiscard]] std::vector<sir::SlotRange> slots(sir::SubroutineId evaluator) const {
        return sir::monitorReads(design_, sir::Owner::of(evaluator), {}).reads;
    }
    void add(sir::SubroutineId evaluator, std::vector<sir::SlotRange> event) {
        seen_.insert(evaluator.index());
        Reader reader{slots(evaluator)};
        reader.slots.insert(reader.slots.end(), event.begin(), event.end());
        readers_.push_back(std::move(reader));
    }
    void scan(const std::vector<sir::BasicBlock>& blocks) {
        for (const auto& block : blocks)
            for (const auto& in : block.instrs) {
                if (!sir::isWait(in) && in.op != Op::NbaEvent) continue;
                std::vector<sir::SlotRange> event;
                for (const auto& o : in.operands) {
                    if (o.kind == Operand::Kind::Slot) {
                        event = {{o.asSlot(), o.firstElem, o.numElems, o.lsb, o.width}};
                    } else if (o.kind == Operand::Kind::Subroutine) {
                        const auto id = o.asSubroutine();
                        const auto kind = design_.subroutine(id).kind;
                        if (kind == sir::SubroutineKind::Watch) {
                            add(id, {});
                            event = slots(id);
                        } else if (kind == sir::SubroutineKind::Guard) {
                            add(id, std::exchange(event, {}));
                        }
                    }
                }
            }
    }

    const sir::Design& design_;
    std::vector<Reader> readers_;
    std::set<std::uint32_t> seen_;
    bool loose_ = false;
};

/// The place that an instruction writes, if it is one that others can see.
std::optional<sir::SlotRange> writtenBy(const sir::Instr& in) {
    switch (in.op) {
        case Op::Store:
        case Op::Nba:
        case Op::NbaDelay: {
            const auto& o = in.operands[0];
            return sir::SlotRange{o.asSlot(), o.firstElem, o.numElems, o.lsb, o.width};
        }
        case Op::StoreElem:
        case Op::StoreBits:
            if (in.operands[0].kind != Operand::Kind::Slot) return std::nullopt;
            [[fallthrough]];
        case Op::NbaElem:
        case Op::NbaElemDelay:
        case Op::NbaBits:
        case Op::NbaBitsDelay: return sir::SlotRange{in.operands[0].asSlot(), 0, 0, 0, 0};
        case Op::Fstore: return std::nullopt;
        default: break;
    }
    // Through a reference or a handle.
    if (in.result == sir::kNone && in.type.kind == sir::TypeKind::Void)
        return sir::SlotRange{sir::kNone, 0, 0, 0, 0};
    return std::nullopt;
}
}  // namespace

void Lowerer::dropJoinedWrites() {
    const Readers readers(design_);
    // The instructions that go, by the block they are in.
    std::map<std::tuple<sir::Owner::Kind, std::uint32_t, std::uint32_t>, std::vector<std::uint32_t>>
        gone;
    const auto drop = [&](sir::Owner body, std::vector<sir::BasicBlock>& blocks) {
        for (std::uint32_t b = 0; b < blocks.size(); ++b) {
            auto& instrs = blocks[b].instrs;
            std::vector<std::uint32_t> marks;
            for (std::uint32_t i = 0; i < instrs.size(); ++i) {
                if (instrs[i].op != Op::WritesBegin) continue;
                std::vector<sir::SlotRange> written;
                const auto begin = i;
                while (instrs[++i].op != Op::WritesEnd)
                    if (const auto place = writtenBy(instrs[i])) written.push_back(*place);
                if (!readers.see(written)) marks.insert(marks.end(), {begin, i});
            }
            if (marks.empty()) continue;
            std::uint32_t at = 0;
            std::erase_if(instrs,
                          [&](const auto&) { return std::ranges::binary_search(marks, at++); });
            gone.emplace(std::tuple{body.kind, body.id, b}, std::move(marks));
        }
    };
    for (std::uint32_t i = 0; i < design_.processes.size(); ++i)
        drop(sir::Owner::of(sir::ProcessId{i}), design_.processes[i].blocks);
    for (std::uint32_t i = 0; i < design_.subroutines.size(); ++i)
        drop(sir::Owner::of(sir::SubroutineId{i}), design_.subroutines[i].blocks);
    for (auto& [statement, executions] : statementPlaces_)
        for (auto& places : executions.marks)
            for (auto& place : places) {
                if (place.instr == sir::ModelPlace::kStart) continue;
                const auto found = gone.find({place.body.kind, place.body.id, place.block.index()});
                if (found != gone.end())
                    place.instr -= static_cast<std::uint32_t>(
                        std::ranges::lower_bound(found->second, place.instr) -
                        found->second.begin());
            }
}
}  // namespace kirimasim::front
