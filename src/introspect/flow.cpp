// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// SIR is in single assignment form, but slots and frame variables are not.
// The walk keeps their current value for each block. Where blocks merge, each
// two-way branch between the immediate dominator and the merge selects one of
// two values (the gating functions of gated single assignment form, Ottenstein,
// Ballance and MacCabe, PLDI 1990).

#include "flow.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <deque>
#include <functional>
#include <map>
#include <ranges>
#include <set>
#include <span>
#include <tuple>
#include <utility>
#include <variant>

namespace kirimasim::introspect {
namespace {
using sir::Op;
using sir::Operand;
using sir::SlotRange;
using Kind = sir::Operand::Kind;

struct Opaque {};  // Thrown at a construct that is not followed.

auto order(const SlotRange& r) {
    return std::tuple(r.slot.index(), r.firstElem, r.numElems, r.lsb, r.width);
}
struct Before {
    bool operator()(const SlotRange& a, const SlotRange& b) const { return order(a) < order(b); }
};
using Ranges = std::set<SlotRange, Before>;

SlotRange rangeOf(const Operand& o) {
    return {o.asSlot(), o.firstElem, o.numElems, o.lsb, o.width};
}
bool whole(const SlotRange& r) { return r.numElems == 0 && r.width == 0; }
/// What a process drives through the strength network of SIR: for each net all
/// bits between the first and the last one.
std::vector<SlotRange> strengthTargets(const sir::Design& design, const sir::Process& process) {
    std::vector<SlotRange> result;
    for (const auto id : process.strengthWrites) {
        const auto& bit =
            design.strengthNodes.at(design.strengthOrigins.at(id.index()).node).target;
        const auto& slot = design.slot(bit.slot);
        SlotRange range{.slot = bit.slot, .lsb = bit.lsb, .width = 1};
        if (!slot.dims.empty()) {
            range.firstElem = bit.firstElem;
            range.numElems = 1;
        }
        if (slot.type.width == 1) range.width = 0;
        const auto at = std::ranges::find(result, bit.slot, &SlotRange::slot);
        if (at == result.end())
            result.push_back(range);
        else
            *at = joined(*at, range, slot);
    }
    return result;
}

bool elementWrite(Op op) {
    return op == Op::StoreElem || op == Op::NbaElem || op == Op::NbaElemDelay;
}
bool bitWrite(Op op) { return op == Op::StoreBits || op == Op::NbaBits || op == Op::NbaBitsDelay; }
/// The operands of a write without its target and its delay.
std::span<const Operand> written(const sir::Instr& instr) {
    const bool delayed =
        instr.op == Op::NbaDelay || instr.op == Op::NbaElemDelay || instr.op == Op::NbaBitsDelay;
    auto rest = std::span(instr.operands).subspan(1);
    if (instr.op == Op::DriveDelay) {
        if (rest.size() != 4) throw Opaque{};
        return rest.first(1);
    }
    // Several targets, each with a value of its own.
    if (instr.op == Op::DriveWholeDelay && instr.operands.size() != 3) throw Opaque{};
    if (instr.op == Op::DriveWholeDelay) return rest.first(1);
    return rest.first(rest.size() - delayed);
}

/// Numbers and ranges that operands give with constants.
class Constants {
public:
    explicit Constants(const sir::Design& design) : design_(design) {}

    /// The blocks after this one. A constant condition leaves one.
    std::vector<std::uint32_t> next(const sir::BasicBlock& block) const {
        std::vector<std::uint32_t> result;
        const auto& last = block.instrs.back();
        for (const auto& o : last.operands)
            if (o.kind == Kind::Block) result.push_back(o.id);
        if (const auto choice = condition(block)) result = {result[*choice ? 0 : 1]};
        return result;
    }
    /// What decides the branch at the end of a block when constants do.
    std::optional<bool> condition(const sir::BasicBlock& block) const {
        const auto& last = block.instrs.back();
        if (last.op != Op::BrIf) return std::nullopt;
        return known(block, last.operands[0]).transform([](auto n) { return n != 0; });
    }
    /// The value of an operand when the block makes it from constants, as the
    /// conditions of parameters and the labels of a `case` over one.
    std::optional<std::int64_t> known(const sir::BasicBlock& block, const Operand& o) const {
        if (o.kind != Kind::Temp) return number(o);
        const auto at = std::ranges::find_if(block.instrs, [&](const auto& instr) {
            return instr.result != sir::kNone && instr.result.index() == o.id;
        });
        if (at == block.instrs.end()) return std::nullopt;
        const auto value = [&](std::size_t i) { return known(block, at->operands[i]); };
        const auto both = [&](auto combine) -> std::optional<std::int64_t> {
            const auto a = value(0);
            const auto b = a ? value(1) : std::nullopt;
            if (!b) return std::nullopt;
            return combine(*a, *b);
        };
        switch (at->op) {
            case Op::Truth: return value(0).transform([](auto n) { return std::int64_t{n != 0}; });
            case Op::Lnot: return value(0).transform([](auto n) { return std::int64_t{n == 0}; });
            case Op::Eq:
            case Op::Ceq:
            case Op::Weq: return both([](auto a, auto b) { return a == b; });
            case Op::Ne:
            case Op::Cne:
            case Op::Wne: return both([](auto a, auto b) { return a != b; });
            case Op::Lor: return both([](auto a, auto b) { return a != 0 || b != 0; });
            case Op::Land: return both([](auto a, auto b) { return a != 0 && b != 0; });
            case Op::Or: return both([](auto a, auto b) { return a | b; });
            case Op::And: return both([](auto a, auto b) { return a & b; });
            default: return std::nullopt;
        }
    }
    std::vector<char> reachable(const std::vector<sir::BasicBlock>& blocks) const {
        std::vector<char> result(blocks.size());
        std::vector<std::uint32_t> todo{0};
        while (!todo.empty()) {
            const auto block = todo.back();
            todo.pop_back();
            if (std::exchange(result[block], 1)) continue;
            const auto after = next(blocks[block]);
            todo.insert(todo.end(), after.begin(), after.end());
        }
        return result;
    }

    /// The value of a constant operand of at most 64 bits without x or z.
    std::optional<std::int64_t> number(const Operand& o) const {
        if (o.kind != Kind::Const) return std::nullopt;
        const auto& c = design_.constant(o.asConst());
        if (c.aWords.size() != 1 || std::ranges::any_of(c.bWords, [](auto w) { return w != 0; }))
            return std::nullopt;
        const auto unused = 64 - c.type.width;
        if (sir::isSigned(c.type))
            return static_cast<std::int64_t>(c.aWords[0] << unused) >> unused;
        return static_cast<std::int64_t>(c.aWords[0]);
    }

    /// The element that constant indices name, counted from the left bounds.
    std::optional<std::uint32_t> element(sir::SlotId slot, std::span<const Operand> indices) const {
        const auto& dims = design_.slot(slot).dims;
        if (indices.size() != dims.size()) return std::nullopt;
        std::uint64_t result = 0;
        for (std::size_t i = 0; i < dims.size(); ++i) {
            const auto index = number(indices[i]);
            const auto [low, high] = std::minmax(dims[i].left, dims[i].right);
            if (!index || *index < low || *index > high) return std::nullopt;
            const auto place = dims[i].left == low ? *index - low : high - *index;
            result = result * static_cast<std::uint64_t>(high - low + 1) + place;
        }
        return static_cast<std::uint32_t>(result);
    }

    /// The range that a write names with constants, or none.
    std::optional<SlotRange> target(const sir::Instr& instr,
                                    const std::vector<std::uint32_t>& widths) const {
        const auto& first = instr.operands[0];
        auto range = rangeOf(first);
        auto indices = written(instr);
        if (elementWrite(instr.op)) {
            indices = indices.first(indices.size() - 1);
        } else if (bitWrite(instr.op)) {
            // A parent range bounds the position. It is not followed.
            if (!whole(range)) return std::nullopt;
            const auto& value = indices.back();
            const auto position = number(indices[indices.size() - 2]);
            const auto width = value.kind == Kind::Temp
                                   ? widths[value.id]
                                   : design_.constant(value.asConst()).type.width;
            if (!position || *position < 0 ||
                *position + width > design_.slot(range.slot).type.width)
                return std::nullopt;
            range.lsb = static_cast<std::uint32_t>(*position);
            range.width = width;
            indices = indices.first(indices.size() - 2);
        } else {
            return range;
        }
        if (indices.empty()) return range;
        const auto index = element(range.slot, indices);
        if (!index) return std::nullopt;
        range.firstElem = *index;
        range.numElems = 1;
        return range;
    }

private:
    const sir::Design& design_;
};

std::vector<std::uint32_t> tempWidths(const std::vector<sir::BasicBlock>& blocks,
                                      std::uint32_t temps) {
    std::vector<std::uint32_t> result(temps);
    for (const auto& block : blocks) {
        for (const auto& param : block.params)
            result[param.temp.index()] = param.type.width;
        for (const auto& instr : block.instrs)
            if (instr.result != sir::kNone) result[instr.result.index()] = instr.type.width;
    }
    return result;
}

/// Which bits of a slot are known to be written: disjoint intervals in order.
class Cover {
public:
    static Cover all() {
        Cover result;
        result.parts_.emplace_back(0, UINT64_MAX);
        return result;
    }
    static Cover of(const SlotRange& range, const sir::Slot& slot) {
        if (whole(range)) return all();
        Cover result;
        const std::uint64_t width = slot.type.width;
        if (range.numElems == 0 && !slot.dims.empty()) return result;
        if (range.width == 0 || range.width == width)
            result.parts_.emplace_back(range.firstElem * width,
                                       (range.firstElem + std::max(range.numElems, 1U)) * width);
        else if (range.numElems <= 1)
            result.parts_.emplace_back(range.firstElem * width + range.lsb,
                                       range.firstElem * width + range.lsb + range.width);
        return result;
    }
    void add(const Cover& other) {
        for (const auto& part : other.parts_) {
            auto [low, high] = part;
            auto at = std::ranges::lower_bound(parts_, low, {}, &Part::second);
            while (at != parts_.end() && at->first <= high) {
                low = std::min(low, at->first);
                high = std::max(high, at->second);
                at = parts_.erase(at);
            }
            parts_.insert(at, {low, high});
        }
    }
    void keep(const Cover& other) {
        std::vector<Part> both;
        for (const auto& a : parts_)
            for (const auto& b : other.parts_)
                if (const auto low = std::max(a.first, b.first),
                    high = std::min(a.second, b.second);
                    low < high)
                    both.emplace_back(low, high);
        parts_ = std::move(both);
    }
    bool contains(const Cover& other) const {
        return std::ranges::all_of(other.parts_, [&](const auto& part) {
            return std::ranges::any_of(parts_, [&](const auto& mine) {
                return mine.first <= part.first && part.second <= mine.second;
            });
        });
    }
    bool complete(const sir::Slot& slot) const {
        std::uint64_t size = slot.type.width;
        for (const auto& dim : slot.dims)
            size *= std::abs(dim.right - dim.left) + 1;
        return parts_.size() == 1 && parts_[0].first == 0 && parts_[0].second >= size;
    }
    bool contains(const SlotRange& range, const sir::Slot& slot) const {
        const auto wanted = of(range, slot);
        return whole(range) || wanted.parts_.empty() ? complete(slot) : contains(wanted);
    }
    bool operator==(const Cover&) const = default;

private:
    using Part = std::pair<std::uint64_t, std::uint64_t>;
    std::vector<Part> parts_;
};

/// Everything that a process or subroutine reads and writes, itself or through
/// the subroutines it calls and the processes it forks.
struct Access {
    Ranges reads;   ///< Of code that can run, as `stores`.
    Ranges writes;  ///< Of processes, from their own tables.
    /// Of tasks, which those tables leave out (SIR_SPEC.md 7.1).
    Ranges taskWrites;
    Ranges stores;                  ///< Of all bodies, from the instructions.
    std::set<std::uint32_t> named;  ///< Slots in code that can run.
    bool objects = false;
};

/// The variable that a nonblocking assignment writes, unless a reference names it.
sir::SlotId targetSlot(const sir::NbaTarget& target) {
    return std::visit(
        []<typename T>(const T& t) {
            if constexpr (std::is_same_v<T, sir::NbaSlotTarget>)
                return t.part.slot;
            else if constexpr (std::is_same_v<T, sir::NbaBitsTarget>)
                return t.parent.slot;
            else if constexpr (std::is_same_v<T, sir::NbaElementTarget> ||
                               std::is_same_v<T, sir::NbaStringCharTarget>)
                return t.slot;
            else
                return sir::SlotId{sir::kNone};
        },
        target);
}

class Accesses {
public:
    explicit Accesses(const sir::Design& design) : design_(design), constants_(design) {}

    void process(sir::ProcessId id) {
        if (!processes_.insert(id.index()).second) return;
        const auto& process = design_.process(id);
        for (const auto& range : process.writes)
            result.writes.insert(range);
        for (const auto& range : strengthTargets(design_, process)) {
            result.writes.insert(range);
            result.named.insert(range.slot.index());
        }
        blocks(process.blocks);
    }
    void subroutine(sir::SubroutineId id) { todo_.emplace_back(id, inTask_); }
    void finish() {
        while (!todo_.empty()) {
            const auto [id, fromTask] = todo_.back();
            todo_.pop_back();
            if (!subroutines_.insert(id.index()).second) continue;
            const auto& routine = design_.subroutine(id);
            inTask_ = fromTask || routine.kind == sir::SubroutineKind::Task;
            blocks(routine.blocks);
        }
    }

    Access result;

private:
    /// The references that a body reads through or passes on. One that only
    /// writes use, as for a write through a virtual interface, reads nothing.
    static std::set<std::uint32_t> readReferences(const std::vector<sir::BasicBlock>& blocks) {
        const auto writes = [](Op op) {
            switch (op) {
                case Op::StoreRef:
                case Op::StoreRefElem:
                case Op::StoreRefBits:
                case Op::NbaRef:
                case Op::NbaRefDelay:
                case Op::NbaRefElem:
                case Op::NbaRefElemDelay:
                case Op::NbaRefBits:
                case Op::NbaRefBitsDelay: return true;
                default: return false;
            }
        };
        std::set<std::uint32_t> temps, frames;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> kept;  // A temporary, in a frame.
        for (const auto& block : blocks) {
            for (const auto& instr : block.instrs) {
                const auto& o = instr.operands;
                for (std::size_t i = 0; i < o.size(); ++i) {
                    if (i == 0 && writes(instr.op)) continue;
                    if (o[i].kind == Kind::Temp && instr.op == Op::Fstore)
                        kept.emplace_back(o[i].id, o[0].id);
                    else if (o[i].kind == Kind::Temp)
                        temps.insert(o[i].id);
                    else if (o[i].kind == Kind::Frame && (i > 0 || instr.op != Op::Fstore))
                        frames.insert(o[i].id);
                }
            }
        }
        for (const auto& [temp, frame] : kept)
            if (frames.contains(frame)) temps.insert(temp);
        return temps;
    }

    void blocks(const std::vector<sir::BasicBlock>& blocks) {
        const auto reachable = constants_.reachable(blocks);
        const auto references = readReferences(blocks);
        for (std::size_t b = 0; b < blocks.size(); ++b) {
            if (!reachable[b]) continue;
            for (const auto& instr : blocks[b].instrs) {
                result.objects |= sir::isObjectOp(instr.op) || instr.op == Op::Randomize ||
                                  instr.op == Op::RandomizeVars;
                if (instr.op == Op::WaitExpect) property(instr.operands[0].asConst());
                for (std::size_t i = 0; i < instr.operands.size(); ++i) {
                    const auto& operand = instr.operands[i];
                    if (operand.kind == Kind::Slot) {
                        result.named.insert(operand.id);
                        const bool written =
                            i == 0 && (sir::writesSlot(instr.op) || instr.op == Op::Trigger ||
                                       instr.op == Op::TriggerNb);
                        if (written) {
                            result.stores.insert(rangeOf(operand));
                            if (inTask_) result.taskWrites.insert(rangeOf(operand));
                        } else if (instr.op != Op::RefMake || i > 0 ||
                                   references.contains(instr.result.index())) {
                            result.reads.insert(rangeOf(operand));
                        }
                    } else if (operand.kind == Kind::Subroutine) {
                        todo_.emplace_back(operand.asSubroutine(), inTask_);
                    } else if (operand.kind == Kind::NbaLayout) {
                        events(design_.nbaLayouts[operand.id]);
                    } else if (operand.kind == Kind::Process && instr.op == Op::Fork) {
                        process(operand.asProcess());
                    }
                }
            }
        }
    }

    /// The process of the property that an `expect` waits for (16.17). What it
    /// reads decides how the waiting process goes on.
    void property(sir::ConstId site) {
        const auto& number = design_.constant(site).aWords;
        for (std::uint32_t i = 0; i < design_.processes.size(); ++i) {
            const auto& blocks = design_.processes[i].blocks;
            if (blocks.empty() || blocks[0].instrs.empty()) continue;
            const auto& instr = blocks[0].instrs[0];
            const auto& o = instr.operands;
            if (instr.op == Op::Syscall && o[0].text == "$assert.property" &&
                o[3].text == "expect" && std::ranges::any_of(o, [&](const auto& operand) {
                    return operand.kind == Kind::Const &&
                           design_.constant(operand.asConst()).aWords == number;
                }))
                process(sir::ProcessId{i});
        }
    }

    void events(const sir::NbaLayout& layout) {
        for (const auto& target : layout.targets)
            if (const auto slot = targetSlot(target); slot != sir::kNone)
                result.named.insert(slot.index());
        const auto follow = [&](sir::SubroutineId id) {
            if (id != sir::kNone) todo_.emplace_back(id, inTask_);
        };
        for (const auto& item : layout.events) {
            std::visit([&](const auto& event) { follow(event.guard); }, item);
            if (const auto* slot = std::get_if<sir::NbaSlotEvent>(&item))
                result.reads.insert(slot->part);
            if (const auto* watch = std::get_if<sir::NbaWatchEvent>(&item)) follow(watch->watch);
        }
    }

    const sir::Design& design_;
    Constants constants_;
    std::set<std::uint32_t> processes_, subroutines_;
    std::vector<std::pair<sir::SubroutineId, bool>> todo_;  // And whether a task calls it.
    bool inTask_ = false;
};

/// What every way through a body has written when it returns. A loop is taken
/// to run at least once, and to write all of a variable that it writes at an
/// index that is not constant, as one that sets one bit after another.
class Assignments {
public:
    using State = std::map<std::uint32_t, Cover>;
    /// Called for what a body reads before it has written it.
    using Report = std::function<void(sir::SlotId)>;

    explicit Assignments(const sir::Design& design) : design_(design), constants_(design) {}

    State process(const sir::Process& process, const Report& report) {
        return body(process.blocks, process.numTemps, {}, report);
    }
    State subroutine(sir::SubroutineId id, const Report& report) {
        const auto& routine = design_.subroutine(id);
        State entry;
        for (const auto& param : routine.params)
            if (param.slot != sir::kNone && param.dir != sir::Direction::Output)
                entry[param.slot.index()] = Cover::all();
        auto result = body(routine.blocks, routine.numTemps, std::move(entry), report);
        for (const auto& param : routine.params)
            if (param.slot != sir::kNone && param.dir != sir::Direction::Input &&
                !result[param.slot.index()].complete(design_.slot(param.slot)))
                report(param.slot);
        return result;
    }
    bool writes(const State& state, const SlotRange& range) const {
        const auto at = state.find(range.slot.index());
        return at != state.end() && at->second.contains(range, design_.slot(range.slot));
    }

private:
    /// A loop with its test at the start: its blocks, and those that end a turn.
    struct Loop {
        std::set<std::uint32_t> blocks;
        std::vector<std::uint32_t> ends;
    };
    std::map<std::uint32_t, Loop> findLoops(const std::vector<sir::BasicBlock>& blocks) const {
        std::map<std::uint32_t, Loop> result;
        std::vector<std::vector<std::uint32_t>> before(blocks.size());
        std::vector<char> state(blocks.size());
        std::vector<std::pair<std::uint32_t, std::size_t>> stack{{0, 0}};
        state[0] = 1;
        while (!stack.empty()) {
            const auto block = stack.back().first;
            const auto next = constants_.next(blocks[block]);
            if (stack.back().second == next.size()) {
                state[block] = 2;
                stack.pop_back();
                continue;
            }
            const auto target = next[stack.back().second++];
            before[target].push_back(block);
            if (state[target] == 1) result[target].ends.push_back(block);
            if (state[target] != 0) continue;
            state[target] = 1;
            stack.emplace_back(target, 0);
        }
        for (auto& [header, loop] : result) {
            loop.blocks.insert(header);
            auto todo = loop.ends;
            while (!todo.empty()) {
                const auto block = todo.back();
                todo.pop_back();
                if (loop.blocks.insert(block).second)
                    todo.insert(todo.end(), before[block].begin(), before[block].end());
            }
        }
        return result;
    }
    static void meet(State& state, const State& other) {
        std::erase_if(state, [&](auto& entry) {
            const auto at = other.find(entry.first);
            if (at == other.end()) return true;
            entry.second.keep(at->second);
            return false;
        });
    }
    static void join(State& state, const State& other) {
        for (const auto& [slot, cover] : other)
            state[slot].add(cover);
    }

    State body(const std::vector<sir::BasicBlock>& blocks, std::uint32_t temps, State entry,
               const Report& report) {
        const auto widths = tempWidths(blocks, temps);
        const auto loops = findLoops(blocks);
        std::vector<char> inLoop(blocks.size());
        for (const auto& [header, loop] : loops)
            for (const auto block : loop.blocks)
                inLoop[block] = 1;
        // Before and after each block, once a way has reached it.
        std::vector<State> before(blocks.size()), after(blocks.size());
        std::vector<char> reached(blocks.size()), left(blocks.size());
        before[0] = std::move(entry);
        reached[0] = 1;
        std::vector<std::uint32_t> todo{0};
        while (!todo.empty()) {
            const auto block = todo.back();
            todo.pop_back();
            auto end = before[block];
            pass(blocks[block], widths, inLoop[block], end, [](sir::SlotId) {});
            if (!std::exchange(left[block], 1) || after[block] != end)
                for (const auto& [header, loop] : loops)
                    if (std::ranges::contains(loop.ends, block)) todo.push_back(header);
            after[block] = end;
            for (const auto target : constants_.next(blocks[block])) {
                auto state = end;
                if (const auto loop = loops.find(block);
                    loop != loops.end() && !loop->second.blocks.contains(target)) {
                    const auto& ends = loop->second.ends;
                    if (std::ranges::any_of(ends, [&](auto b) { return !left[b]; }))
                        continue;  // The body comes first.
                    auto turn = after[ends.front()];
                    for (const auto last : ends)
                        meet(turn, after[last]);
                    join(state, turn);
                }
                if (std::exchange(reached[target], 1)) {
                    meet(state, before[target]);
                    if (state == before[target]) continue;
                }
                before[target] = std::move(state);
                todo.push_back(target);
            }
        }
        State result;
        bool returns = false;
        for (std::uint32_t block = 0; block < blocks.size(); ++block) {
            if (!reached[block]) continue;
            pass(blocks[block], widths, inLoop[block], before[block], report);
            if (!constants_.next(blocks[block]).empty()) continue;
            if (std::exchange(returns, true))
                meet(result, before[block]);
            else
                result = std::move(before[block]);
        }
        return result;
    }

    void pass(const sir::BasicBlock& block, const std::vector<std::uint32_t>& widths, bool inLoop,
              State& state, const Report& report) {
        for (const auto& instr : block.instrs) {
            const auto& o = instr.operands;
            const auto* called = instr.op == Op::Call || instr.op == Op::CallTask
                                     ? &design_.subroutine(o[0].asSubroutine())
                                     : nullptr;
            const bool writes = sir::writesSlot(instr.op) && o[0].kind == Kind::Slot;
            const auto dir = [&](std::size_t i) { return called->params.at(i - 1).dir; };
            for (std::size_t i = writes ? 1 : 0; i < o.size(); ++i) {
                if (o[i].kind != Kind::Slot) continue;
                if (called && dir(i) == sir::Direction::Output) continue;
                auto range = rangeOf(o[i]);
                if (instr.op == Op::LoadElem)
                    if (const auto index =
                            constants_.element(range.slot, std::span(o).subspan(1))) {
                        range.firstElem = *index;
                        range.numElems = 1;
                    }
                if (!this->writes(state, range)) report(range.slot);
            }
            if (writes) {
                const auto range = constants_.target(instr, widths);
                state[o[0].id].add(range    ? Cover::of(*range, design_.slot(range->slot))
                                   : inLoop ? Cover::all()
                                            : Cover{});
            }
            if (!called) continue;
            join(state, afterCall(o[0].asSubroutine()));
            for (std::size_t i = 1; i < o.size(); ++i)
                if (o[i].kind == Kind::Slot && dir(i) != sir::Direction::Input)
                    state[o[i].id].add(Cover::of(rangeOf(o[i]), design_.slot(o[i].asSlot())));
        }
    }
    /// A recursive call counts as one that writes nothing.
    const State& afterCall(sir::SubroutineId id) {
        const auto [at, added] = calls_.try_emplace(id.index());
        if (added) {
            auto state = subroutine(id, [](sir::SlotId) {});
            at->second = std::move(state);
        }
        return at->second;
    }

    const sir::Design& design_;
    Constants constants_;
    std::map<std::uint32_t, State> calls_;
};

/// The variables of blocks and of static functions and tasks that keep nothing
/// for a later run or call: each one writes them before it reads them.
class Temporaries {
public:
    Temporaries(const sir::Design& design, const std::vector<bool>& local)
        : design_(design), result_(design.slots.size()) {
        for (std::size_t i = 0; i < design.slots.size(); ++i)
            result_[i] = design.slots[i].subroutine != sir::kNone || local[i];
        if (std::ranges::none_of(result_, [](bool temporary) { return temporary; })) return;
        Assignments assignments(design);
        std::map<std::uint32_t, const sir::Process*> owners;
        for (const auto& process : design.processes) {
            // The list of `always @*` names what the process reads anyway.
            if (process.kind != sir::ProcessKind::Comb && process.kind != sir::ProcessKind::CombAt)
                for (const auto& trigger : process.triggers)
                    keep(trigger.range.slot);
            bool owns = false;
            for (const auto slot : outside(process.blocks, sir::kNone)) {
                const bool own =
                    owners.try_emplace(slot.index(), &process).first->second == &process;
                if (!own) keep(slot);
                owns |= own;
            }
            if (owns)
                assignments.process(process, [&](sir::SlotId slot) {
                    if (design.slot(slot).subroutine == sir::kNone) keep(slot);
                });
        }
        for (const auto& layout : design.nbaLayouts)
            for (const auto& target : layout.targets)
                keep(targetSlot(target));
        for (std::uint32_t i = 0; i < design.subroutines.size(); ++i) {
            const sir::SubroutineId id{i};
            outside(design.subroutine(id).blocks, id);
            if (design.subroutine(id).automatic) continue;
            assignments.subroutine(id, [&](sir::SlotId slot) {
                if (design.slot(slot).subroutine == id) keep(slot);
            });
        }
    }
    bool contains(sir::SlotId slot) const { return result_[slot.index()]; }

private:
    void keep(sir::SlotId slot) {
        if (slot != sir::kNone) result_[slot.index()] = false;
    }

    /// Another body that names the variable, or a reference to it, can read
    /// what a run left there. Gives the variables of `self` that `blocks` name.
    std::vector<sir::SlotId> outside(const std::vector<sir::BasicBlock>& blocks,
                                     sir::SubroutineId self) {
        std::vector<sir::SlotId> result;
        for (const auto& block : blocks) {
            for (const auto& instr : block.instrs) {
                for (const auto& o : instr.operands) {
                    if (o.kind != Kind::Slot || !result_[o.id]) continue;
                    if (design_.slot(o.asSlot()).subroutine != self || instr.op == Op::RefMake)
                        keep(o.asSlot());
                    else
                        result.push_back(o.asSlot());
                }
            }
        }
        return result;
    }

    const sir::Design& design_;
    std::vector<bool> result_;
};

using ValueId = std::uint32_t;

/// The values of `care` bits that a test looks for.
struct Pattern {
    std::uint64_t care = 0, bits = 0;
};
/// Whether a value fits one of some patterns.
struct Test {
    ValueId of;
    std::vector<Pattern> patterns;
};
/// Whether every value without x and z fits one of the patterns.
bool exhaustive(const std::vector<Pattern>& patterns) {
    if (patterns.empty()) return false;
    if (std::ranges::any_of(patterns, [](const auto& p) { return p.care == 0; })) return true;
    const auto bit = patterns.front().care & -patterns.front().care;
    for (const auto value : {std::uint64_t{0}, bit}) {
        std::vector<Pattern> rest;
        for (const auto& p : patterns)
            if (!(p.care & bit) || (p.bits & bit) == value) rest.push_back({p.care & ~bit, p.bits});
        if (!exhaustive(rest)) return false;
    }
    return true;
}

struct Value {
    enum class Kind : std::uint8_t {
        Read,    ///< `range`.
        Held,    ///< What `range` had before the process wrote it.
        Const,   ///< `range` is a part of the constant numbered by its slot, or kNone when unset.
        Select,  ///< args: condition, value if true, value if false.
        Write,   ///< args: the old value, then positions and the part's new value.
        Join,    ///< args: parts, whose first bits are `starts`.
        Op,
    };
    Kind kind = Kind::Op;
    SlotRange range{.slot = sir::SlotId{sir::kNone}};
    std::uint32_t width = 0;
    std::vector<ValueId> args;
    std::vector<std::uint32_t> starts;
    std::optional<Test> test;
    Cover cover;  ///< Of a Write, and of a Select of one: what is new in the slot.
};

struct Key {
    enum class Kind : std::uint8_t { Now, Later, Frame };  // Later: a nonblocking write.
    Kind kind;
    SlotRange range;  // For a frame variable the slot is its number.
    bool operator<(const Key& other) const {
        return std::tuple(kind, order(range)) < std::tuple(other.kind, order(other.range));
    }
};
using Values = std::map<Key, ValueId>;

struct Edge {
    std::uint32_t target;
    std::size_t firstArg;  // In the operands of the terminator.
};

/// What the branches on the way to a block have excluded for a value.
struct Fact {
    ValueId of;
    Pattern pattern;
    double share;  ///< The part of all values that the facts so far exclude, at most.
    const Fact* before;
};
/// How control arrives at a block.
struct Way {
    const Fact* facts = nullptr;
    /// Only possible when a value that was tested has x or z bits.
    bool unknown = false;
};

/// The body of the process, or of a subroutine at one of its calls.
struct Body {
    const std::vector<sir::BasicBlock>& blocks;
    std::uint32_t frame;  ///< The number of its first frame variable.
    std::vector<std::uint32_t> widths;
    std::vector<ValueId> temps;
    std::vector<std::vector<Edge>> successors;
    std::vector<std::vector<Way>> ways;  ///< Of each block and successor.
    std::optional<ValueId> returned;
};

class Walker {
public:
    Walker(const sir::Design& design, const Temporaries& temporaries, const sir::Process& process)
        : design_(design), temporaries_(temporaries), constants_(design), process_(process) {}

    std::vector<FlowOutput> run() {
        std::set<std::uint32_t> planned;
        plan(process_.blocks, process_.numTemps, planned);
        for (const auto& range : strengthTargets(design_, process_))
            written_[range.slot.index()].insert(range);
        for (const auto& [slot, written] : written_)
            for (const auto& range : written)
                addGroup(groups_[slot], range);
        auto body = enter(process_.blocks, process_.numTemps, process_.frame.size());
        const auto values = walk(body, {});
        std::vector<FlowOutput> outputs;
        for (const auto& [key, value] : values)
            if (key.kind != Key::Kind::Frame && !temporaries_.contains(key.range.slot))
                outputs.push_back(output(key, value));
        return outputs;
    }

    /// Whether some instruction writes a part of the range, also one that a
    /// constant condition switches off.
    bool writes(const SlotRange& range) const {
        const auto at = written_.find(range.slot.index());
        return at != written_.end() &&
               std::ranges::any_of(at->second, [&](const auto& r) { return overlap(r, range); });
    }

private:
    struct Arrival {
        std::uint32_t block, successor;
    };
    static constexpr std::size_t kInlined = 1U << 18;  ///< Instructions of followed calls.

    Body enter(const std::vector<sir::BasicBlock>& blocks, std::uint32_t temps, std::size_t frame) {
        Body body{.blocks = blocks,
                  .frame = frames_,
                  .widths = tempWidths(blocks, temps),
                  .temps = std::vector<ValueId>(temps)};
        frames_ += static_cast<std::uint32_t>(frame);
        for (const auto& block : blocks)
            body.successors.push_back(successors(block));
        body.successors.emplace_back();
        body.ways.resize(blocks.size());
        return body;
    }

    /// The values after every return, from those at the entry.
    Values walk(Body& body, Values entry) {
        auto* const caller = std::exchange(body_, &body);
        const struct Restore {
            Walker& walker;
            Body* caller;
            ~Restore() { walker.body_ = caller; }
        } restore{*this, caller};
        const auto order = blockOrder();
        const auto end = static_cast<std::uint32_t>(body.blocks.size());
        std::vector<std::uint32_t> place(body.blocks.size() + 1);
        for (std::size_t i = 0; i < order.size(); ++i)
            place[order[i]] = i;
        place[end] = order.size();
        std::vector<std::vector<Arrival>> before(body.blocks.size() + 1);
        for (const auto block : order) {
            if (body.successors[block].empty()) body.successors[block].push_back({end, 0});
            for (std::uint32_t k = 0; k < body.successors[block].size(); ++k)
                before[body.successors[block][k].target].push_back({block, k});
        }
        std::vector<std::uint32_t> dominator(body.blocks.size() + 1);
        std::vector<Values> after(body.blocks.size() + 1);
        std::vector<Way> at(body.blocks.size() + 1);
        const auto visit = [&](std::uint32_t block) {
            const auto& arrivals = before[block];
            if (arrivals.empty()) return;
            auto top = arrivals.front().block;
            for (const auto& arrival : arrivals) {
                auto other = arrival.block;
                while (top != other) {
                    if (place[top] > place[other])
                        top = dominator[top];
                    else
                        other = dominator[other];
                }
            }
            dominator[block] = top;
            const auto way = [&](const Arrival& a) { return body.ways[a.block][a.successor]; };
            at[block] = arrivals.size() == 1
                            ? way(arrivals.front())
                            : Way{at[top].facts, std::ranges::all_of(arrivals, [&](const auto& a) {
                                      return way(a).unknown;
                                  })};
            after[block] = merge(block, top, arrivals, after);
        };
        after[order.front()] = std::move(entry);
        for (const auto block : order) {
            visit(block);
            execute(body.blocks[block], after[block]);
            body.ways[block] = leave(block, at[block]);
        }
        visit(end);
        return std::move(after[end]);
    }

    /// The successors of a block. A constant condition leaves one.
    std::vector<Edge> successors(const sir::BasicBlock& block) const {
        const auto& last = block.instrs.back();
        if (last.op == Op::Ret) return {};
        if (last.op != Op::Br && last.op != Op::BrIf) throw Opaque{};
        std::vector<Edge> result;
        for (std::size_t i = last.op == Op::Br ? 0 : 1; i < last.operands.size();
             i += 1 + last.operands[i].count)
            result.push_back({last.operands[i].id, i + 1});
        if (const auto choice = constants_.condition(block)) result = {result[*choice ? 0 : 1]};
        return result;
    }

    /// Reverse postorder of the reachable blocks. A loop is not followed.
    std::vector<std::uint32_t> blockOrder() const {
        std::vector<std::uint32_t> result;
        std::vector<char> state(body_->blocks.size());
        std::vector<std::pair<std::uint32_t, std::size_t>> stack{{0, 0}};
        state[0] = 1;
        while (!stack.empty()) {
            auto& [block, next] = stack.back();
            if (next < body_->successors[block].size()) {
                const auto target = body_->successors[block][next++].target;
                if (state[target] == 1) throw Opaque{};
                if (state[target] == 0) {
                    state[target] = 1;
                    stack.emplace_back(target, 0);
                }
            } else {
                state[block] = 2;
                result.push_back(block);
                stack.pop_back();
            }
        }
        std::ranges::reverse(result);
        return result;
    }

    // --- values ---

    ValueId make(Value value) {
        values_.push_back(std::move(value));
        return static_cast<ValueId>(values_.size() - 1);
    }
    ValueId operation(std::vector<ValueId> args, std::uint32_t width,
                      std::optional<Test> test = std::nullopt) {
        return make({.width = width, .args = std::move(args), .test = std::move(test)});
    }
    /// Reads and constants that are the same are one value, so that a branch
    /// with equal sides adds no condition.
    ValueId leaf(Value::Kind kind, const SlotRange& range, std::uint32_t width) {
        const auto [at, added] = leaves_.try_emplace(std::tuple(kind, order(range), width), 0);
        if (added) at->second = make({.kind = kind, .range = range, .width = width});
        return at->second;
    }
    std::uint32_t widthOf(const SlotRange& range) const {
        return range.width ? range.width : design_.slot(range.slot).type.width;
    }
    ValueId read(const SlotRange& range) { return leaf(Value::Kind::Read, range, widthOf(range)); }
    ValueId constant(sir::ConstId id, std::uint32_t width) {
        return leaf(Value::Kind::Const, {.slot = sir::SlotId{id.index()}}, width);
    }
    ValueId unset() { return constant(sir::kNone, 0); }

    /// Bits [low, low + width) of a value.
    ValueId cut(ValueId id, std::uint32_t low, std::uint32_t width) {
        const auto value = values_[id];
        if (low == 0 && (width == 0 || width == value.width)) return id;
        if ((value.kind == Value::Kind::Read ||
             (value.kind == Value::Kind::Const && value.range.slot != sir::kNone)) &&
            low + width <= value.width) {
            auto range = value.range;
            range.lsb += low;
            range.width = width;
            return leaf(value.kind, range, width);
        }
        if (value.kind == Value::Kind::Join) {
            for (std::size_t i = 0; i < value.args.size(); ++i) {
                const auto start = value.starts[i];
                if (start <= low && low + width <= start + values_[value.args[i]].width)
                    return cut(value.args[i], low - start, width);
            }
        }
        return operation({id}, width);
    }

    ValueId operand(const Operand& o) {
        if (o.kind == Kind::Temp) return body_->temps[o.id];
        if (o.kind == Kind::Const)
            return constant(o.asConst(), design_.constant(o.asConst()).type.width);
        throw Opaque{};
    }

    /// What a chain of writes and selections is about.
    SlotRange subject(ValueId id) const {
        const auto kind = values_[id].kind;
        return kind == Value::Kind::Held || kind == Value::Kind::Write ||
                       kind == Value::Kind::Select
                   ? values_[id].range
                   : SlotRange{.slot = sir::SlotId{sir::kNone}};
    }
    Cover coverOf(ValueId id) const {
        const auto& value = values_[id];
        if (value.kind == Value::Kind::Held) return {};
        return subject(id).slot == sir::kNone ? Cover::all() : value.cover;
    }
    ValueId choice(ValueId condition, ValueId yes, ValueId no) {
        Value value{.kind = Value::Kind::Select,
                    .width = std::max(values_[yes].width, values_[no].width),
                    .args = {condition, yes, no}};
        const auto a = subject(yes), b = subject(no);
        if (a.slot == sir::kNone || b.slot == sir::kNone || a == b) {
            value.range = a.slot == sir::kNone ? b : a;
            value.cover = coverOf(yes);
            value.cover.keep(coverOf(no));
        }
        return make(std::move(value));
    }

    // --- control flow ---

    ValueId initial(const Key& key) {
        if (key.kind == Key::Kind::Frame) return unset();
        return leaf(Value::Kind::Held, key.range, widthOf(key.range));
    }

    /// What holds after each branch of a block. A condition that is not true
    /// excludes the patterns that it looks for.
    std::vector<Way> leave(std::uint32_t block, const Way& way) {
        const auto& last = body_->blocks[block].instrs.back();
        std::vector<Way> result(body_->successors[block].size(), way);
        if (last.op != Op::BrIf || result.size() != 2) return result;
        const auto condition = operand(last.operands[0]);
        if (values_[condition].width == 1) exclude(result[1], {condition, {{1, 1}}});
        if (const auto& test = values_[condition].test) exclude(result[1], *test);
        return result;
    }
    void exclude(Way& way, const Test& test) {
        for (const auto& pattern : test.patterns) {
            const auto* last = way.facts;
            while (last && last->of != test.of)
                last = last->before;
            const auto share = std::ldexp(1.0, -std::popcount(pattern.care));
            way.facts = &facts_.emplace_back(
                Fact{test.of, pattern, share + (last ? last->share : 0), way.facts});
        }
        if (test.patterns.empty() || way.facts->share < 0.999 || way.unknown) return;
        std::vector<Pattern> all;
        for (const auto* fact = way.facts; fact; fact = fact->before)
            if (fact->of == test.of) all.push_back(fact->pattern);
        way.unknown = exhaustive(all);
    }

    using Arriving = std::map<std::pair<std::uint32_t, std::uint32_t>, std::optional<ValueId>>;

    Values merge(std::uint32_t block, std::uint32_t top, const std::vector<Arrival>& arrivals,
                 const std::vector<Values>& after) {
        Values result;
        for (const auto& arrival : arrivals)
            for (const auto& [key, value] : after[arrival.block])
                result.try_emplace(key, value);
        Arriving arriving;
        for (auto& [key, value] : result) {
            for (const auto& arrival : arrivals) {
                const auto& values = after[arrival.block];
                const auto at = values.find(key);
                auto& mine = arriving[{arrival.block, arrival.successor}];
                mine = at == values.end() ? initial(key) : at->second;
                // Bits that are not known choose no item of a full case, and
                // do not make its target a latch.
                if (values_[*mine].kind == Value::Kind::Held &&
                    body_->ways[arrival.block][arrival.successor].unknown)
                    mine.reset();
            }
            value = select(block, top, arriving).value_or(initial(key));
        }
        const auto arguments = [&](auto&& argument) {
            for (const auto& arrival : arrivals)
                arriving[{arrival.block, arrival.successor}] =
                    argument(body_->blocks[arrival.block].instrs.back(),
                             body_->successors[arrival.block][arrival.successor]);
            return select(block, top, arriving).value();
        };
        if (block == body_->blocks.size()) {
            const auto& last = body_->blocks[arrivals.front().block].instrs.back();
            if (!last.operands.empty())
                body_->returned = arguments(
                    [&](const auto& ret, const auto&) { return operand(ret.operands.at(0)); });
            return result;
        }
        for (std::size_t i = 0; i < body_->blocks[block].params.size(); ++i)
            body_->temps[body_->blocks[block].params[i].temp.index()] =
                arguments([&](const auto& last, const auto& edge) {
                    return operand(last.operands[edge.firstArg + i]);
                });
        return result;
    }

    /// The value that reaches a block, chosen by the branches from top on.
    std::optional<ValueId> select(std::uint32_t block, std::uint32_t top,
                                  const Arriving& arriving) {
        std::optional<ValueId> only;
        bool same = true;
        for (const auto& [from, value] : arriving) {
            if (!value) continue;
            same &= !only || *only == *value;
            only = value;
        }
        if (same) return only;
        std::map<std::uint32_t, std::optional<ValueId>> done;  // Empty: never reaches the block.
        std::vector<std::uint32_t> stack{top};
        while (!stack.empty()) {
            const auto at = stack.back();
            if (done.contains(at)) {
                stack.pop_back();
                continue;
            }
            const auto& edges = body_->successors[at];
            bool ready = true;
            for (const auto& edge : edges) {
                if (edge.target == block || done.contains(edge.target)) continue;
                stack.push_back(edge.target);
                ready = false;
            }
            if (!ready) continue;
            stack.pop_back();
            const auto side = [&](std::uint32_t k) {
                return edges[k].target == block ? arriving.at({at, k}) : done.at(edges[k].target);
            };
            auto& value = done[at];
            if (edges.empty()) continue;
            value = side(0);
            if (edges.size() == 1) continue;
            const auto other = side(1);
            if (!value)
                value = other;
            else if (other && *other != *value)
                value =
                    choice(operand(body_->blocks[at].instrs.back().operands[0]), *value, *other);
        }
        const auto& result = done.at(top);
        if (!result) throw Opaque{};
        return result;
    }

    // --- slots and frame variables ---

    /// Collects the ranges that the process and the subroutines it calls
    /// write. Ranges that meet share one value, for all that lies between
    /// their ends, and the others have one each.
    void plan(const std::vector<sir::BasicBlock>& blocks, std::uint32_t temps,
              std::set<std::uint32_t>& planned) {
        const auto widths = tempWidths(blocks, temps);
        for (const auto& block : blocks) {
            for (const auto& instr : block.instrs) {
                const auto& o = instr.operands;
                if (sir::writesSlot(instr.op) && o[0].kind == Kind::Slot)
                    written_[o[0].id].insert(constants_.target(instr, widths)
                                                 .value_or(SlotRange{.slot = o[0].asSlot()}));
                if (instr.op != Op::Call) continue;
                const auto& routine = design_.subroutine(o[0].asSubroutine());
                for (std::size_t i = 1; i < o.size(); ++i)
                    if (o[i].kind == Kind::Slot &&
                        routine.params.at(i - 1).dir != sir::Direction::Input)
                        written_[o[i].id].insert(rangeOf(o[i]));
                for (const auto& param : routine.params)
                    if (param.slot != sir::kNone)
                        written_[param.slot.index()].insert({.slot = param.slot});
                if (planned.insert(o[0].id).second) plan(routine.blocks, routine.numTemps, planned);
            }
        }
    }

    /// One of the drivers of a net, which all count.
    void drive(Values& values, const sir::Instr& instr) {
        const auto& origin = design_.strengthOrigins.at(instr.operands[0].id);
        const auto slot = design_.strengthNodes.at(origin.node).target.slot;
        const Key key{Key::Kind::Now, groups_.at(slot.index()).front()};
        auto value = operand(instr.operands[1]);
        if (const auto other = values.find(key); other != values.end())
            value = operation({other->second, value}, widthOf(key.range));
        values[key] = value;
        firstWrite_.try_emplace(key, instr.loc);
    }

    void addGroup(std::vector<SlotRange>& groups, SlotRange range) const {
        for (auto at = groups.begin(); at != groups.end();) {
            if (!overlap(*at, range)) {
                ++at;
                continue;
            }
            range = joined(*at, range, design_.slot(range.slot));
            groups.erase(at);
            at = groups.begin();  // It can meet one that it did not meet before.
        }
        groups.push_back(range);
    }
    static bool later(Op op) {
        return op == Op::Nba || op == Op::NbaDelay || op == Op::NbaElem || op == Op::NbaElemDelay ||
               op == Op::NbaBits || op == Op::NbaBitsDelay;
    }

    ValueId load(const Values& values, const SlotRange& range) {
        std::vector<std::pair<SlotRange, ValueId>> held;
        const Key first{Key::Kind::Now, {.slot = range.slot}};
        for (auto at = values.lower_bound(first);
             at != values.end() && at->first.kind == Key::Kind::Now &&
             at->first.range.slot == range.slot;
             ++at) {
            if (at->first.range == range) return at->second;
            if (overlap(at->first.range, range)) held.emplace_back(at->first.range, at->second);
        }
        if (held.empty()) return read(range);
        const auto& part = held.front().first;
        if (part.firstElem == range.firstElem && part.numElems == range.numElems &&
            part.lsb <= range.lsb && range.width &&
            part.lsb + widthOf(part) >= range.lsb + range.width)
            return cut(held.front().second, range.lsb - part.lsb, range.width);
        if (whole(part))
            return range.numElems ? operation({held.front().second}, widthOf(range))
                                  : cut(held.front().second, range.lsb, range.width);
        if (range.numElems || std::ranges::any_of(held, [&](const auto& part) {
                return part.first.numElems || part.first.lsb < range.lsb;
            })) {
            // The parts and, for the rest, what the slot had before.
            std::vector<ValueId> args{read(range)};
            for (const auto& [part, value] : held)
                args.push_back(value);
            return operation(std::move(args), widthOf(range));
        }
        Value join{.kind = Value::Kind::Join, .width = widthOf(range)};
        auto low = range.lsb;
        const auto high = low + widthOf(range);
        const auto unwritten = [&](std::uint32_t end) {
            if (low >= end) return;
            join.starts.push_back(low - range.lsb);
            join.args.push_back(read({.slot = range.slot, .lsb = low, .width = end - low}));
        };
        for (const auto& [part, value] : held) {
            unwritten(part.lsb);
            join.starts.push_back(part.lsb - range.lsb);
            join.args.push_back(value);
            low = part.lsb + part.width;
        }
        unwritten(high);
        return make(std::move(join));
    }

    void write(Values& values, const sir::Instr& instr) {
        if (instr.op == Op::NbaStrChar || instr.op == Op::NbaStrCharDelay) throw Opaque{};
        std::vector<ValueId> rest;
        for (const auto& o : written(instr))
            rest.push_back(operand(o));
        const auto& to = instr.operands[0];
        if (to.kind == Kind::Frame) return storeFrame(values, to, std::move(rest), true);
        store(values, later(instr.op) ? Key::Kind::Later : Key::Kind::Now, to.asSlot(),
              constants_.target(instr, body_->widths), std::move(rest), instr.loc);
    }

    /// Writes the last of `rest` to a range of a slot. Without a range the
    /// others are the positions, and the whole slot depends on them.
    void store(Values& values, Key::Kind kind, sir::SlotId slot,
               const std::optional<SlotRange>& range, std::vector<ValueId> rest,
               const sir::SourceLoc& loc) {
        const auto& group = *std::ranges::find_if(groups_.at(slot.index()), [&](const auto& g) {
            return overlap(g, range.value_or(SlotRange{.slot = slot}));
        });
        const Key key{kind, group};
        const auto cover = range ? Cover::of(*range, design_.slot(slot)) : Cover{};
        auto value = rest.back();
        if (group != range && !cover.contains(group, design_.slot(slot))) {
            const auto old = values.find(key);
            const auto before = old == values.end() ? initial(key) : old->second;
            Value next{.kind = Value::Kind::Write, .range = group, .width = widthOf(group)};
            next.cover = coverOf(before);
            next.cover.add(cover);
            next.args = {before};
            next.args.insert(next.args.end(), rest.begin(), rest.end());
            value = make(std::move(next));
        }
        values[key] = value;
        auto [at, added] = firstWrite_.try_emplace(key, loc);
        const auto place = [](const sir::SourceLoc& l) {
            return std::tuple(l.file, l.line, l.column);
        };
        if (!added && place(loc) < place(at->second)) at->second = loc;
    }

    Key frame(const Operand& o) const { return frame(o.id); }
    Key frame(std::uint32_t id) const {
        return {Key::Kind::Frame, {.slot = sir::SlotId{body_->frame + id}}};
    }
    ValueId loadFrame(const Values& values, const Key& key) {
        const auto at = values.find(key);
        return at == values.end() ? unset() : at->second;
    }
    void storeFrame(Values& values, const Operand& to, std::vector<ValueId> rest, bool part) {
        const auto key = frame(to);
        auto value = rest.back();
        if (part || to.width) {
            rest.insert(rest.begin(), loadFrame(values, key));
            value = operation(std::move(rest), 0);
        }
        values[key] = value;
    }

    // --- instructions ---

    void execute(const sir::BasicBlock& block, Values& values) {
        for (const auto& instr : block.instrs) {
            const auto& o = instr.operands;
            const auto width = instr.type.width;
            std::optional<ValueId> value;
            switch (instr.op) {
                case Op::Br:
                case Op::BrIf:
                case Op::Ret:
                case Op::CondX:
                case Op::CodeHit:
                case Op::CodeExpr:
                case Op::ReportDefer:
                case Op::ReportCall:
                case Op::ReportCallNamed:
                case Op::ReportCancel:
                case Op::ScopeEnter:
                case Op::ScopeLeave:
                case Op::ActivationEnter:
                case Op::ActivationLeave: continue;
                case Op::Load: value = load(values, rangeOf(o[0])); break;
                case Op::LoadElem: {
                    const auto indices = std::span(o).subspan(1);
                    std::vector<ValueId> args;
                    if (o[0].kind == Kind::Frame) {
                        args.push_back(loadFrame(values, frame(o[0])));
                    } else if (const auto index = constants_.element(o[0].asSlot(), indices)) {
                        value = load(values,
                                     {.slot = o[0].asSlot(), .firstElem = *index, .numElems = 1});
                        break;
                    } else {
                        args.push_back(load(values, {.slot = o[0].asSlot()}));
                    }
                    for (const auto& index : indices)
                        args.push_back(operand(index));
                    value = operation(std::move(args), width);
                    break;
                }
                case Op::Fload:
                    value = cut(loadFrame(values, frame(o[0])), o[0].lsb, o[0].width);
                    break;
                case Op::Fstore: storeFrame(values, o[0], {operand(o[1])}, false); continue;
                case Op::To2:
                case Op::To4:
                case Op::Zext: value = operand(o[0]); break;
                case Op::Trunc: value = cut(operand(o[0]), 0, width); break;
                case Op::Truth: {
                    const auto a = operand(o[0]);
                    value = values_[a].width == 1 ? a : operation({a}, 1);
                    break;
                }
                case Op::Bitsel:
                case Op::Partsel:
                case Op::IdxPartsel:
                    if (const auto low = constants_.number(o[1]); low && *low >= 0) {
                        value = cut(operand(o[0]), static_cast<std::uint32_t>(*low), width);
                        break;
                    }
                    value = general(instr, values);
                    break;
                case Op::Select:
                    value = choice(operand(o[0]), operand(o[1]), operand(o[2]));
                    values_[*value].width = width;
                    break;
                case Op::Concat: value = concatenation(instr, values); break;
                case Op::Call: value = call(instr, values); break;
                case Op::StrengthDrive:
                case Op::StrengthDriveDelay: drive(values, instr); continue;
                case Op::WritesBegin:
                case Op::WritesEnd: continue;
                default:
                    if (sir::writesSlot(instr.op) &&
                        (o[0].kind == Kind::Slot || o[0].kind == Kind::Frame)) {
                        write(values, instr);
                        continue;
                    }
                    value = general(instr, values);
            }
            if (instr.result != sir::kNone)
                body_->temps[instr.result.index()] = value.value_or(unset());
        }
    }

    /// The parts of a concatenation, whose last operand holds the first bits.
    ValueId concatenation(const sir::Instr& instr, const Values& values) {
        Value join{.kind = Value::Kind::Join, .width = instr.type.width};
        std::uint32_t start = 0;
        for (const auto& o : std::views::reverse(instr.operands)) {
            if (o.kind != Kind::Temp && o.kind != Kind::Const) return general(instr, values);
            join.args.push_back(operand(o));
            join.starts.push_back(start);
            const auto width = values_[join.args.back()].width;
            if (width == 0) return general(instr, values);
            start += width;
        }
        return start == instr.type.width ? make(std::move(join)) : general(instr, values);
    }

    /// An operation whose value only depends on its operands.
    ValueId general(const sir::Instr& instr, const Values& values) {
        const bool followed =
            (instr.op >= Op::Add && instr.op <= Op::StrGet) || instr.op == Op::Resolve ||
            instr.op == Op::Udp || instr.op == Op::UdpSeq || instr.op == Op::FormatPattern ||
            instr.op == Op::DefaultInit || instr.op == Op::Syscall || instr.op == Op::Builtin;
        if (!followed) throw Opaque{};
        std::vector<ValueId> args;
        for (const auto& o : instr.operands) {
            switch (o.kind) {
                case Kind::Slot: args.push_back(load(values, rangeOf(o))); break;
                case Kind::Temp:
                case Kind::Const: args.push_back(operand(o)); break;
                case Kind::Text:
                case Kind::Name:
                case Kind::Type:
                case Kind::Pattern: break;
                default: throw Opaque{};
            }
        }
        auto test = testOf(instr);
        return operation(std::move(args), instr.type.width, std::move(test));
    }

    /// The patterns that a comparison with a constant looks for.
    std::optional<Test> testOf(const sir::Instr& instr) {
        const auto& o = instr.operands;
        const auto test = [&](std::size_t i) { return values_[operand(o[i])].test; };
        switch (instr.op) {
            case Op::Lnot:
            case Op::Not:
                if (instr.type.width != 1) return std::nullopt;
                return Test{operand(o[0]), {{1, 0}}};
            case Op::Or:
            case Op::Lor: {
                if (instr.type.width != 1) return std::nullopt;
                auto a = test(0);
                const auto b = test(1);
                if (!a || !b || a->of != b->of) return std::nullopt;
                a->patterns.insert(a->patterns.end(), b->patterns.begin(), b->patterns.end());
                return a;
            }
            case Op::Eq:
            case Op::Ceq:
            case Op::Weq:
            case Op::MatchMask: break;
            default: return std::nullopt;
        }
        if (o[0].kind != Kind::Temp || o[1].kind != Kind::Const) return std::nullopt;
        const auto of = operand(o[0]);
        const auto width = values_[of].width;
        const auto& c = design_.constant(o[1].asConst());
        if (c.aWords.size() != 1 || width == 0 || width > 64) return std::nullopt;
        const auto a = c.aWords[0], b = c.bWords.empty() ? 0 : c.bWords[0];
        // An x is a one in both words, a z only in the second.
        std::uint64_t any = 0;
        if (instr.op == Op::Weq) any = b;
        if (instr.op == Op::MatchMask) any = o.at(2).text == "casex" ? b : b & ~a;
        const auto mask = ~std::uint64_t{0} >> (64 - width);
        const auto bits = a & ~any;
        if ((b & ~any) || (bits & ~mask)) return Test{of, {}};
        return Test{of, {{mask & ~any, bits}}};
    }

    /// Follows the body of a subroutine at its call. One that cannot be
    /// followed, but writes nothing else, gives values that depend on all
    /// that it is given and reads.
    std::optional<ValueId> call(const sir::Instr& instr, Values& values) {
        const auto id = instr.operands[0].id;
        const auto& routine = design_.subroutine(instr.operands[0].asSubroutine());
        const auto actuals = std::span(instr.operands).subspan(1);
        if (actuals.size() != routine.params.size()) throw Opaque{};
        std::vector<ValueId> given;
        for (std::size_t i = 0; i < actuals.size(); ++i) {
            const auto dir = routine.params[i].dir;
            if (dir == sir::Direction::Ref || dir == sir::Direction::ConstRef) throw Opaque{};
            given.push_back(dir == sir::Direction::Output ? unset() : actual(actuals[i], values));
        }
        std::vector<ValueId> results(actuals.size());
        std::optional<ValueId> returned;
        if (!follow(id, routine, given, values, results, returned)) {
            Accesses accesses(design_);
            accesses.subroutine(sir::SubroutineId{id});
            accesses.finish();
            for (const auto& range : accesses.result.stores)
                if (!temporaries_.contains(range.slot)) throw Opaque{};
            for (const auto& range : accesses.result.reads)
                if (!temporaries_.contains(range.slot)) given.push_back(load(values, range));
            const auto result = operation(std::move(given), instr.type.width);
            returned = result;
            std::ranges::fill(results, result);
        }
        for (std::size_t i = 0; i < actuals.size(); ++i) {
            if (routine.params[i].dir == sir::Direction::Input) continue;
            const auto& to = actuals[i];
            if (to.kind == Kind::Frame)
                storeFrame(values, to, {results[i]}, false);
            else
                store(values, Key::Kind::Now, to.asSlot(), rangeOf(to), {results[i]}, instr.loc);
        }
        return returned;
    }
    ValueId actual(const Operand& o, const Values& values) {
        if (o.kind == Kind::Slot) return load(values, rangeOf(o));
        if (o.kind == Kind::Frame) return cut(loadFrame(values, frame(o)), o.lsb, o.width);
        return operand(o);
    }

    bool follow(std::uint32_t id, const sir::Subroutine& routine, const std::vector<ValueId>& given,
                Values& values, std::vector<ValueId>& results, std::optional<ValueId>& returned) {
        std::size_t size = 0;
        for (const auto& block : routine.blocks)
            size += block.instrs.size();
        if (inlined_ + size > kInlined || !active_.insert(id).second) return false;
        inlined_ += size;
        const struct Leave {
            std::set<std::uint32_t>& active;
            std::uint32_t id;
            ~Leave() { active.erase(id); }
        } leave{active_, id};
        try {
            auto body = enter(routine.blocks, routine.numTemps, routine.frame.size());
            const auto place = [&](const sir::Param& param) {
                return param.slot != sir::kNone
                           ? Key{Key::Kind::Now, {.slot = param.slot}}
                           : Key{Key::Kind::Frame,
                                 {.slot = sir::SlotId{body.frame + param.frameVar.index()}}};
            };
            auto inner = values;
            for (std::size_t i = 0; i < given.size(); ++i) {
                const auto& param = routine.params[i];
                // An output keeps what an earlier call left in its slot.
                if (param.dir == sir::Direction::Output && param.slot != sir::kNone) continue;
                inner[place(param)] = given[i];
            }
            inner = walk(body, std::move(inner));
            for (std::size_t i = 0; i < given.size(); ++i) {
                const auto& param = routine.params[i];
                results[i] = param.slot != sir::kNone ? load(inner, {.slot = param.slot})
                                                      : loadFrame(inner, place(param));
            }
            std::erase_if(inner, [&](const auto& entry) {
                const auto& [kind, range] = entry.first;
                return kind == Key::Kind::Frame
                           ? range.slot.index() >= body.frame
                           : temporaries_.contains(range.slot) &&
                                 design_.slot(range.slot).subroutine == sir::SubroutineId{id};
            });
            values = std::move(inner);
            returned = body.returned;
            return true;
        } catch (const Opaque&) {
            return false;
        }
    }

    // --- results ---

    static std::optional<FlowOutput::Constant> constant(const Value& value) {
        if (value.kind != Value::Kind::Const || value.range.slot == sir::kNone) return std::nullopt;
        return FlowOutput::Constant{sir::ConstId{value.range.slot.index()}, value.range.lsb,
                                    value.range.width};
    }
    /// Lists where the bits of a value come from, unless something computes them.
    bool copies(ValueId id, const SlotRange& target, std::vector<FlowOutput::Copy>& to) const {
        const auto& value = values_[id];
        if (value.kind == Value::Kind::Read) {
            to.push_back({target, value.range, std::nullopt});
            return true;
        }
        if (value.kind == Value::Kind::Const) {
            to.push_back({target, {}, constant(value)});
            return to.back().constant.has_value();
        }
        if (value.kind != Value::Kind::Join) return false;
        for (std::size_t i = 0; i < value.args.size(); ++i) {
            auto part = target;
            part.lsb += value.starts[i];
            part.width = values_[value.args[i]].width;
            if (part.width == 0 || !copies(value.args[i], part, to)) return false;
        }
        return true;
    }

    FlowOutput output(const Key& key, ValueId root) const {
        FlowOutput result{.target = key.range, .loc = firstWrite_.at(key)};
        const auto& value = values_[root];
        if (value.width == widthOf(key.range) && !copies(root, key.range, result.copies))
            result.copies.clear();
        result.constant = constant(value);
        // The old value of the target itself is held, not read, where nothing
        // but selections and writes of parts stand between the two. Writes
        // that make up the whole slot leave nothing of it.
        struct Visit {
            ValueId id;
            bool direct, covered;
            auto operator<=>(const Visit&) const = default;
        };
        Ranges reads;
        std::set<Visit> seen;
        std::vector<Visit> todo{{root, true, false}};
        while (!todo.empty()) {
            auto visit = todo.back();
            todo.pop_back();
            if (!seen.insert(visit).second) continue;
            const auto& v = values_[visit.id];
            const bool chain = v.kind == Value::Kind::Select || v.kind == Value::Kind::Write;
            if (v.kind == Value::Kind::Held) {
                if (visit.covered) continue;
                if (visit.direct && v.range == key.range)
                    result.held = true;
                else
                    reads.insert(v.range);
            } else if (v.kind == Value::Kind::Read) {
                reads.insert(v.range);
            } else if (chain && v.range.slot != sir::kNone) {
                visit.covered |= v.cover.contains(v.range, design_.slot(v.range.slot));
            }
            for (std::size_t i = 0; i < v.args.size(); ++i) {
                const bool passes = chain && (v.kind == Value::Kind::Select ? i > 0 : i == 0);
                todo.push_back({v.args[i], visit.direct && passes, visit.covered && passes});
            }
        }
        for (const auto& range : reads)
            if (!temporaries_.contains(range.slot)) result.reads.push_back(range);
        return result;
    }

    const sir::Design& design_;
    const Temporaries& temporaries_;
    Constants constants_;
    const sir::Process& process_;
    Body* body_ = nullptr;
    std::uint32_t frames_ = 0;
    std::size_t inlined_ = 0;
    std::set<std::uint32_t> active_;
    std::vector<Value> values_;
    std::map<std::tuple<Value::Kind, decltype(order(SlotRange{})), std::uint32_t>, ValueId> leaves_;
    std::deque<Fact> facts_;
    std::map<std::uint32_t, Ranges> written_;
    std::map<std::uint32_t, std::vector<SlotRange>> groups_;
    std::map<Key, sir::SourceLoc> firstWrite_;
};

}  // namespace

SlotRange joined(const SlotRange& a, const SlotRange& b, const sir::Slot& slot) {
    if (a == b) return a;
    if (whole(a) || whole(b) || (a.numElems == 0) != (b.numElems == 0)) return {.slot = a.slot};
    auto result = a;
    if (a.firstElem != b.firstElem || a.numElems != b.numElems) {
        result.firstElem = std::min(a.firstElem, b.firstElem);
        result.numElems =
            std::max(a.firstElem + a.numElems, b.firstElem + b.numElems) - result.firstElem;
        result.lsb = result.width = 0;
    } else if (a.width == 0 || b.width == 0) {
        result.lsb = result.width = 0;
    } else {
        result.lsb = std::min(a.lsb, b.lsb);
        result.width = std::max(a.lsb + a.width, b.lsb + b.width) - result.lsb;
        if (result.width == slot.type.width) result.lsb = result.width = 0;
    }
    return result;
}

bool overlap(const SlotRange& a, const SlotRange& b) {
    const auto meet = [](std::uint64_t first, std::uint64_t size, std::uint64_t otherFirst,
                         std::uint64_t otherSize) {
        return size == 0 || otherSize == 0 ||
               (first < otherFirst + otherSize && otherFirst < first + size);
    };
    return a.slot == b.slot && meet(a.firstElem, a.numElems, b.firstElem, b.numElems) &&
           meet(a.lsb, a.width, b.lsb, b.width);
}

struct FlowAnalysis::State {
    State(const sir::Design& design, const std::vector<bool>& local)
        : design(design), temporaries(design, local), assignments(design) {}
    const sir::Design& design;
    Temporaries temporaries;
    Assignments assignments;
};
FlowAnalysis::FlowAnalysis(const sir::Design& design, const std::vector<bool>& local)
    : state_(std::make_unique<State>(design, local)) {}
FlowAnalysis::~FlowAnalysis() = default;

std::vector<SlotRange> FlowAnalysis::reads(const std::vector<sir::SubroutineId>& routines) const {
    Accesses accesses(state_->design);
    for (const auto routine : routines)
        accesses.subroutine(routine);
    accesses.finish();
    std::vector<SlotRange> result;
    for (const auto& range : accesses.result.reads)
        if (!state_->temporaries.contains(range.slot)) result.push_back(range);
    return result;
}

Flow FlowAnalysis::operator()(const sir::Process& process) const {
    auto& [design, temporaries, assignments] = *state_;
    const auto lasting = [&](const SlotRange& range) {
        return !temporaries.contains(range.slot) &&
               design.slot(range.slot).type.kind != sir::TypeKind::Event;
    };
    Accesses accesses(design);
    accesses.process(
        sir::ProcessId{static_cast<std::uint32_t>(&process - design.processes.data())});
    accesses.finish();
    auto& all = accesses.result;
    for (const auto& range : all.taskWrites)
        if (std::ranges::none_of(all.writes,
                                 [&](const auto& other) { return overlap(other, range); }))
            all.writes.insert(range);
    std::erase_if(all.writes, [&](const auto& range) { return !lasting(range); });
    std::erase_if(all.reads, [&](const auto& range) { return temporaries.contains(range.slot); });
    Flow result{.incomplete = all.objects};
    try {
        Walker walker(design, temporaries, process);
        result.outputs = walker.run();
        // A write that the walk did not see, such as one by a system task.
        if (!std::ranges::all_of(all.writes, [&](const auto& r) { return walker.writes(r); }))
            throw Opaque{};
    } catch (const Opaque&) {
        result.outputs.clear();
        // Registers and processes with waits hold their values anyway.
        const bool combinational = process.kind == sir::ProcessKind::Comb ||
                                   process.kind == sir::ProcessKind::CombAt ||
                                   process.kind == sir::ProcessKind::FfPlain;
        const auto written =
            combinational ? assignments.process(process, [](sir::SlotId) {}) : Assignments::State{};
        for (const auto& range : all.writes)
            if (all.named.contains(range.slot.index()))
                result.outputs.push_back(
                    {.target = range,
                     .reads = {all.reads.begin(), all.reads.end()},
                     .held = combinational && !assignments.writes(written, range),
                     .loc = process.loc});
    }
    // An event list with an edge, or with a signal that nothing else shows.
    Accesses events(design);
    const bool edge = std::ranges::any_of(
        process.triggers, [](const auto& trigger) { return trigger.edge != sir::Edge::Any; });
    const bool listed =
        process.kind == sir::ProcessKind::Ff || process.kind == sir::ProcessKind::FfPlain;
    for (const auto& trigger : process.triggers) {
        if (trigger.guard != sir::kNone) events.subroutine(trigger.guard);
        if (trigger.watch != sir::kNone) events.subroutine(trigger.watch);
        if (trigger.range.slot != sir::kNone && listed &&
            (edge || std::ranges::none_of(all.reads, [&](const auto& range) {
                 return overlap(range, trigger.range);
             })))
            events.result.reads.insert(trigger.range);
    }
    events.finish();
    for (const auto& range : events.result.reads)
        if (!temporaries.contains(range.slot)) result.events.push_back(range);
    return result;
}

}  // namespace kirimasim::introspect
