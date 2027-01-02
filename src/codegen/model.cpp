// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/codegen/model.h"
#include "bounded_loops.h"
#include "kirimasim/analysis/islands.h"
#include "kirimasim/analysis/values.h"
#include "kirimasim/sir/clock_domain.h"
#include "kirimasim/sir/constant_index.h"
#include "kirimasim/sir/frame_layout.h"
#include "kirimasim/sir/process_policy.h"
#include "kirimasim/sir/static_condition.h"
#include "kirimasim/sir/violations.h"
#include "known_values.h"

#include <algorithm>
#include <functional>
#include <map>
#include <numeric>
#include <optional>
#include <ranges>
#include <set>
#include <sstream>
#include <string_view>
#include <tuple>
#include <utility>

namespace kirimasim::codegen {
namespace {
using sir::Op;
using sir::Operand;

bool scalar(sir::Type type) { return sir::isIntegral(type) && type.width <= 64; }

// Bound compile-time enumeration and accept only literal level symbols.
bool smallLevelUdp(const sir::TypeEntry& t) {
    return t.kind == sir::TypeEntryKind::Udp && !t.sequential && t.inputs >= 1 && t.inputs <= 3 &&
           !t.rows.empty() && t.rows.size() <= 64 &&
           std::ranges::all_of(t.rows, [&](const auto& r) {
               return r.inputs.size() == t.inputs &&
                      r.inputs.find_first_not_of("01xb?") == std::string::npos && r.state == 0 &&
                      (r.output == '0' || r.output == '1' || r.output == 'x');
           });
}

// A function and the wide constants that a call passes to parameters that the
// function only reads. They are part of the function that is generated, so
// that its loops can count up to a member of a configuration.
struct FunctionKey {
    struct Constant {
        std::uint32_t param, number;
        std::uint64_t lsb;
        auto operator<=>(const Constant&) const = default;
    };
    std::uint32_t subroutine;
    std::vector<Constant> constants;
    auto operator<=>(const FunctionKey&) const = default;
    bool holds(std::size_t param) const {
        return std::ranges::contains(constants, param, &Constant::param);
    }
};
struct FunctionCode {
    const FunctionKey* key = nullptr;
    std::optional<std::uint32_t> returnedInput;
    std::string name, source;
    std::uint64_t steps = 0;  ///< At most, with the functions it calls. 0: only the VM runs it.
    bool branches = false;    ///< It or a function that it calls has several blocks.
    bool reports = false;     ///< It or a function that it calls reports violations.
    std::vector<const FunctionCode*> calls{};
};
struct FunctionTable {
    bool allowDefinitions;
    std::map<FunctionKey, FunctionCode> entries;
    std::vector<const FunctionCode*>
        order;  ///< Those that are generated, each after those it calls.
    std::map<const sir::Instr*, std::uint32_t> violations;  ///< By place (sir::violationSites).
};
constexpr std::size_t partSize = 192;
// A call checks for an interrupt only when it ends.
constexpr std::uint64_t mostSteps = 1U << 16U;

// The serialized order need not be a topological order. Acyclic
// control flow lets total instruction count bound every path.
bool acyclicBlocks(const std::vector<sir::BasicBlock>& blocks, const auto& omitEdges) {
    if (blocks.size() == 1 && blocks.front().instrs.back().op == Op::Ret) return true;
    std::vector<std::uint32_t> incoming(blocks.size());
    const auto edges = [&](std::uint32_t b, const auto& visit) {
        if (omitEdges(b)) return;
        for (const auto& o : blocks[b].instrs.back().operands)
            if (o.kind == Operand::Kind::Block) visit(o.id);
    };
    for (std::uint32_t b = 0; b < incoming.size(); ++b)
        edges(b, [&](auto dest) { ++incoming[dest]; });
    std::vector<std::uint32_t> ready;
    for (std::uint32_t b = 0; b < incoming.size(); ++b)
        if (!incoming[b]) ready.push_back(b);
    for (std::size_t i = 0; i < ready.size(); ++i)
        edges(ready[i], [&](auto dest) {
            if (!--incoming[dest]) ready.push_back(dest);
        });
    return ready.size() == blocks.size();
}

// Fork children share a verified process row, but each starts at entry and
// returns once, like an initial. A top-level general process can repeat.
bool waitingCallerKind(const sir::Process& p) {
    return p.kind == sir::ProcessKind::Initial ||
           (p.kind == sir::ProcessKind::General && p.parent.kind != sir::Owner::Kind::None);
}

// Bound all work between scheduler entries, including the interpreted task.
// Discard waiting edges when checking for an unbounded path. Caller SSA
// never lives across call.task.
bool waitingCaller(const sir::Design& d, const sir::Process& p, std::uint64_t maxSteps) {
    if (!waitingCallerKind(p) || !std::ranges::all_of(p.frame, supportsScalarField)) return false;
    bool found = false;
    std::uint64_t total = 0;
    const auto charge = [&](std::size_t n) {
        if (n > UINT64_MAX - total) return false;
        total += n;
        return !maxSteps || total <= maxSteps;
    };
    for (const auto& block : p.blocks) {
        if (!block.params.empty() || !charge(block.instrs.size())) return false;
        // SIR verification forbids SSA uses across call.task. The remaining
        // transfers in this caller are returns; the payload holds live locals.
        if (std::ranges::any_of(block.instrs, [](const auto& in) { return in.op == Op::Call; }))
            return false;
        const auto& end = block.instrs.back();
        if (end.op == Op::Ret) continue;
        if (end.op != Op::CallTask) return false;
        const auto& task = d.subroutine(end.operands.front().asSubroutine());
        if (!task.automatic || !task.mayWait || task.classRole != sir::ClassRole::None ||
            !std::ranges::all_of(task.params, [&](const auto& arg) {
                return arg.dir == sir::Direction::Input && arg.frameVar != sir::kNone &&
                       scalar(arg.type) && task.frame[arg.frameVar.index()].dims.empty();
            }))
            return false;
        if (!acyclicBlocks(task.blocks,
                           [&](auto b) { return sir::isWait(task.blocks[b].instrs.back()); }))
            return false;
        for (const auto& segment : task.blocks) {
            if (!charge(segment.instrs.size())) return false;
            for (const auto& in : segment.instrs) {
                switch (in.op) {
                    case Op::WaitDelay:
                        if (in.operands.front().kind != Operand::Kind::Const) return false;
                        break;
                    case Op::WaitEvent:
                        if (in.operands.size() != 2 || in.operands[0].kind != Operand::Kind::Slot)
                            return false;
                        break;
                    case Op::Br:
                    case Op::BrIf:
                    case Op::Load:
                    case Op::Store:
                    case Op::Nba:
                    case Op::Fload:
                    case Op::Fstore:
                    case Op::CodeHit:
                    case Op::CodeExpr:
                    case Op::Ret: break;
                    case Op::Add:
                    case Op::Sub:
                    case Op::Zext:
                    case Op::Sext:
                    case Op::Trunc: break;
                    default: return false;
                }
            }
        }
        found = true;
    }
    return found;
}

// A body that enters its own waits: an initial, a fork branch, or a
// top-level always whose entry runs after start (CODEGEN_SPEC, pillar 1).
bool ownWaitKind(const sir::Process& p) {
    return p.kind == sir::ProcessKind::Initial ||
           (p.kind == sir::ProcessKind::General && !p.armBeforeStart);
}

bool mixedKind(const sir::Process& p) { return waitingCallerKind(p) || ownWaitKind(p); }

// The steps of a constant delay. A constant with X/Z bits or set bits above
// the first word keeps the VM, which applies kernel::delayValue to it.
std::optional<std::uint64_t> fixedTicks(const sir::Design& d, const Operand& o) {
    if (o.kind != Operand::Kind::Const) return {};
    const auto& c = d.constant(o.asConst());
    if (std::ranges::any_of(c.bWords, [](auto w) { return w != 0; }) ||
        (c.aWords.size() > 1 &&
         std::any_of(c.aWords.begin() + 1, c.aWords.end(), [](auto w) { return w != 0; })))
        return {};
    return c.aWords.empty() ? 0 : c.aWords.front();
}

// One fixed slot range with its edge: no iff, expression watch or named event.
bool singleSlotEvent(const sir::Design& d, const sir::Instr& in) {
    return in.operands.size() == 2 && in.operands[0].kind == Operand::Kind::Slot &&
           d.slot(in.operands[0].asSlot()).type.kind != sir::TypeKind::Event;
}

bool admittedWait(const sir::Design& d, const sir::Instr& in) {
    return (in.op == Op::WaitDelay && fixedTicks(d, in.operands.front())) ||
           (in.op == Op::WaitEvent && singleSlotEvent(d, in));
}

// The entries of a body that waits or loops (CODEGEN_SPEC, entries).
// Token 0 is the body's entry and 1 + b the block b: the continuation of a
// wait, or the head of a loop that needs neither a wait nor the VM. The VM
// keeps the blocks that generated code cannot run. An entry's segment holds the
// other blocks that it reaches without passing a wait. Where it goes on to a
// kept block, generated code hands the body over to the VM, and the VM hands
// it back at the head of a loop.
class EntryPlan {
public:
    // Nothing when the VM runs the whole process.
    static std::optional<EntryPlan> of(const sir::Design& d, const sir::Process& p) {
        if (!ownWaitKind(p)) return {};
        EntryPlan plan{p};
        std::vector<bool> continues(p.blocks.size());
        for (std::uint32_t b = 0; b < p.blocks.size(); ++b) {
            for (const auto& in : p.blocks[b].instrs) {
                // The VM registers the other waits.
                if (sir::isWait(in) && !admittedWait(d, in))
                    plan.keep(b, std::string{"wait "} + sir::opName(in.op));
                for (const auto& o : in.operands)
                    if (o.kind == Operand::Kind::Frame && !reachable(p.frame[o.id]))
                        plan.keep(b, std::string{"instruction "} + sir::opName(in.op));
            }
            // The host finds a generated wait by its continuation.
            const auto& end = p.blocks[b].instrs.back();
            if (sir::isWait(end) && continues[end.operands.back().id])
                plan.keep(b, "shared continuation");
            if (sir::isWait(end)) continues[end.operands.back().id] = true;
        }
        plan.update();
        if (!plan.anyGenerated()) return {};
        return plan;
    }

    // The generator cannot run a block of this body.
    void exclude(std::uint32_t block, std::string reason) { keep(block, std::move(reason)); }
    // Follows a round of exclusions.
    void update() {
        const auto n = blocks_->size();
        // A value cannot cross a change of tier.
        const auto keepBefore = [&](std::uint32_t b) {
            for (std::uint32_t p = 0; p < n; ++p)
                if (std::ranges::contains(next_[p], b)) keep(p, std::string{reason_[b]});
        };
        for (bool again = true; again;) {
            again = false;
            for (std::uint32_t b = 0; b < n; ++b) {
                if (!carries_[b]) continue;
                if (reason_[b].empty() && head(b)) keep(b, "loop value");
                const auto before = kept_;
                if (!reason_[b].empty()) keepBefore(b);
                again = again || kept_ != before;
            }
        }
        tokens_.assign(n + 1, false);
        blocks.assign(n, 0);
        vmSegments_.clear();
        for (std::uint32_t t = 0; t <= n; ++t) {
            const auto b = t ? t - 1 : 0;
            const bool loop = t && head(b);
            if (!loop && !entry_[t]) continue;
            std::string_view reason = reason_[b];
            if (reason.empty() && !loop) {
                // An entry that ends in the VM pays only when it runs again
                // and again and does enough before.
                std::size_t work = 0;
                for (const auto at : segment(b)) {
                    work += (*blocks_)[at].instrs.size();
                    for (const auto to : next_[at])
                        if (reason.empty()) reason = reason_[to];
                }
                if (work >= kWorth && repeats(b)) reason = {};
            }
            if (!reason.empty()) {
                vmSegments_.push_back({b, std::string{reason}});
                continue;
            }
            tokens_[t] = true;
            for (const auto at : segment(b))
                blocks[at] = std::max<std::uint8_t>(blocks[at], 1);
            if (loop) blocks[b] = 2;
        }
    }

    // By token, whether the entry runs generated code.
    const std::vector<bool>& tokens() const { return tokens_; }
    // By block: 0 on the VM, 1 in generated code, 2 there and the head of a loop.
    std::vector<std::uint8_t> blocks;
    // The entries kept on the VM in block order (the body's entry first), and
    // the blocks where generated code hands the body over.
    std::vector<VmSegment> kept() const {
        auto rows = vmSegments_;
        for (std::uint32_t b = 0; b < blocks.size(); ++b)
            for (const auto to : next_[b])
                if (blocks[b] && !blocks[to] && !std::ranges::contains(rows, to, &VmSegment::block))
                    rows.push_back({to, reason_[to]});
        std::ranges::stable_sort(rows, {}, &VmSegment::block);
        return rows;
    }
    bool anyGenerated() const { return std::ranges::contains(tokens_, true); }

private:
    static constexpr std::size_t kWorth = 12;
    explicit EntryPlan(const sir::Process& p)
        : blocks_(&p.blocks), general_(p.kind == sir::ProcessKind::General),
          reason_(p.blocks.size()), next_(p.blocks.size()), entry_(p.blocks.size() + 1),
          target_(p.blocks.size()), carries_(p.blocks.size()) {
        const auto n = p.blocks.size();
        entry_[0] = true;
        std::vector<std::vector<std::uint32_t>> before(n);
        for (std::uint32_t b = 0; b < n; ++b) {
            const auto& end = p.blocks[b].instrs.back();
            carries_[b] = !p.blocks[b].params.empty();
            for (const auto& o : end.operands) {
                if (o.kind != Operand::Kind::Block) continue;
                if (sir::isWait(end))
                    entry_[o.id + 1] = true;
                else
                    next_[b].push_back(o.id), before[o.id].push_back(b);
            }
        }
        findLoops();
        // The blocks that a temporary enters from outside.
        std::map<std::uint32_t, std::uint32_t> made;
        for (std::uint32_t b = 0; b < n; ++b) {
            for (const auto& param : p.blocks[b].params)
                made[param.temp.index()] = b;
            for (const auto& in : p.blocks[b].instrs)
                if (in.result != sir::kNone) made[in.result.index()] = b;
        }
        for (std::uint32_t b = 0; b < n; ++b)
            for (const auto& in : p.blocks[b].instrs)
                for (const auto& o : in.operands) {
                    if (o.kind != Operand::Kind::Temp || made.at(o.id) == b) continue;
                    std::vector<bool> seen(n);
                    std::vector<std::uint32_t> todo{b};
                    while (!todo.empty()) {
                        const auto at = todo.back();
                        todo.pop_back();
                        if (at == made.at(o.id) || seen[at]) continue;
                        seen[at] = carries_[at] = true;
                        todo.insert(todo.end(), before[at].begin(), before[at].end());
                    }
                }
    }

    // A local that has a place in the frame both tiers share.
    static bool reachable(const sir::FrameVar& row) {
        return row.home == sir::FrameHome::Ordinary && sir::isIntegral(row.type) && !row.readonly;
    }
    void keep(std::uint32_t b, std::string reason) {
        if (!reason_[b].empty()) return;
        reason_[b] = std::move(reason);
        ++kept_;
    }
    // The targets of the edges that go back in a walk of the body. Every loop
    // holds one of them.
    void findLoops() {
        enum : std::uint8_t { New, Open, Done };
        std::vector<std::uint8_t> state(next_.size());
        std::vector<std::pair<std::uint32_t, std::size_t>> path;
        for (std::uint32_t t = 0; t < entry_.size(); ++t) {
            const auto root = t ? t - 1 : 0;
            if (!entry_[t] || state[root] != New) continue;
            path.emplace_back(root, 0);
            state[root] = Open;
            while (!path.empty()) {
                auto& [b, edge] = path.back();
                if (edge == next_[b].size()) {
                    state[b] = Done;
                    path.pop_back();
                    continue;
                }
                const auto to = next_[b][edge++];
                if (state[to] == Open) target_[to] = true;
                if (state[to] != New) continue;
                state[to] = Open;
                path.emplace_back(to, 0);
            }
        }
    }
    // The blocks from b on that the VM does not keep, up to the waits.
    std::vector<std::uint32_t> segment(std::uint32_t b) const {
        std::vector<bool> seen(next_.size());
        std::vector<std::uint32_t> found;
        const auto visit = [&](std::uint32_t at) {
            if (seen[at] || !reason_[at].empty()) return;
            seen[at] = true;
            found.push_back(at);
        };
        visit(b);
        for (std::size_t i = 0; i < found.size(); ++i)
            for (const auto to : next_[found[i]])
                visit(to);
        return found;
    }
    // Whether a loop starts at b and has a round without the VM.
    bool head(std::uint32_t b) const {
        return target_[b] && reason_[b].empty() && std::ranges::any_of(segment(b), [&](auto at) {
                   return std::ranges::contains(next_[at], b);
               });
    }
    // Whether the body comes back to b, through waits or the VM.
    bool repeats(std::uint32_t b) const {
        if (general_) return true;
        std::vector<bool> seen(next_.size());
        std::vector<std::uint32_t> todo{b};
        while (!todo.empty()) {
            const auto at = todo.back();
            todo.pop_back();
            for (const auto& o : (*blocks_)[at].instrs.back().operands) {
                if (o.kind != Operand::Kind::Block) continue;
                if (o.id == b) return true;
                if (!seen[o.id]) {
                    seen[o.id] = true;
                    todo.push_back(o.id);
                }
            }
        }
        return false;
    }

    const std::vector<sir::BasicBlock>* blocks_;
    bool general_;
    std::vector<std::string> reason_;               // By block, why the VM keeps it.
    std::vector<std::vector<std::uint32_t>> next_;  // By block, where it goes on without a wait.
    std::vector<bool> entry_;                       // By token: the entry and the continuations.
    std::vector<bool> target_, carries_;
    std::size_t kept_ = 0;
    std::vector<bool> tokens_;
    std::vector<VmSegment> vmSegments_;
};

bool nonblocking(const sir::Instr& in) {
    return in.op == Op::Nba || in.op == Op::NbaElem || in.op == Op::NbaBits;
}

std::uint64_t lowBits(std::uint32_t width) {
    return width >= 64 ? UINT64_MAX : (std::uint64_t{1} << width) - 1;
}

struct LevelMark {
    std::uint64_t bits;
    std::string targets;
};
using LevelMarks = std::vector<std::vector<LevelMark>>;

class Body {
public:
    Body(const sir::Design& design, const auto& body, const std::vector<std::uint32_t>& slots,
         bool bounds, const std::vector<bool>& known, std::vector<sir::SlotRange>* guard,
         bool approximateTwo, FunctionTable& functions, KnownValues constants = {})
        : folded_(std::move(constants)), d_(design), blocks_(body.blocks), frame_(body.frame),
          slots_(slots), bounds_(bounds), types_(body.numTemps), known_(known), guard_(guard),
          approximateTwo_(approximateTwo), functions_(functions) {
        for (const auto& block : blocks_) {
            for (const auto& param : block.params)
                types_[param.temp.index()] = param.type;
            for (const auto& in : block.instrs)
                if (in.result != sir::kNone) types_[in.result.index()] = in.type;
        }
        // A block can come before the one that makes its values.
        for (std::size_t before = SIZE_MAX; before != folded_.size();) {
            before = folded_.size();
            for (const auto& block : blocks_)
                for (const auto& in : block.instrs)
                    if (const auto v = knownResult(d_, in, folded_))
                        folded_.emplace(in.result.index(), *v);
        }
    }

    // A body that it shares with the VM (CODEGEN_SPEC, entries): emit only the
    // blocks of generated segments and serve only the generated entries, by
    // token. No temporary crosses a wait (SIR_SPEC 5.1) or a change of tier, so
    // the other blocks' temporaries are never read here.
    void share(const EntryPlan& plan) {
        roles_ = plan.blocks;
        tokens_ = plan.tokens();
        shared_ = true;
        emitted_.assign(roles_.begin(), roles_.end());
        for (std::size_t b = 0; b < blocks_.size(); ++b) {
            if (emitted_[b]) continue;
            for (const auto& param : blocks_[b].params)
                types_[param.temp.index()] = {};
            for (const auto& in : blocks_[b].instrs)
                if (in.result != sir::kNone) types_[in.result.index()] = {};
        }
    }

    // After a restricted emit failed: the blocks with an unsupported
    // instruction, each with its reason.
    const std::vector<std::pair<std::uint32_t, std::string>>& failedBlocks() const {
        return failed_;
    }

    std::string emit(sir::ProcessId id, std::uint64_t maxSteps, BodyEmission* record,
                     bool allowFrameLoops = false,
                     std::span<const sir::ProcessId> slotOwners = {}) {
        if (record) record->attempted = true;
        process_ = id;
        const auto reject = [&](std::string_view reason, std::string_view detail = {}) {
            if (record) {
                record->rejection = reason;
                if (!detail.empty()) {
                    record->rejection += ' ';
                    record->rejection += detail;
                }
            }
            return std::string{};
        };
        std::optional<BoundedLoops> loops;
        const bool hasFrame = !d_.process(id).frame.empty();
        const bool mixed = mixedKind(d_.process(id));
        waiting_ = mixed;
        if (hasFrame && mixed) {
            offsets_.resize(frame_.size());
            const auto place = [](void* raw, const sir::FrameVar&,
                                  const sir::FrameFieldLayout& field) {
                (*static_cast<std::vector<std::uint64_t>*>(raw))[field.id.index()] =
                    field.offset.value_or(0) / sir::kFrameCellBytes;
            };
            if (!sir::framePayloadLayout(frame_, place, &offsets_)) return reject("process-frame");
        }
        if (hasFrame && !mixed) {
            if (allowFrameLoops) loops = frameLoops(d_, id);
            if (!loops) return reject("process-frame");
        }
        if (blocks_.empty()) return reject("no-body");
        // A shared body counts its instructions and stops at the head of a loop.
        if (!shared_ && !acyclic(loops)) {
            if (mixed || slotOwners.empty() || hasFrame) return reject("cyclic-control-flow");
            loops = slotLoops(d_, id, slotOwners);
            if (!loops || !acyclic(loops)) return reject("cyclic-control-flow");
        }
        // A body that waits takes the interrupt at each branch, as tier 1 does.
        checkpoints_ = loops.has_value();
        for (std::size_t b = 0; b < blocks_.size(); ++b) {
            const auto op = blocks_[b].instrs.back().op;
            if (mixed && !shared_ && (op == Op::Br || op == Op::BrIf)) checkpoints_ = true;
        }
        if (bindCounter_ && loops && loops->slotCounter != sir::kNone &&
            std::ranges::all_of(blocks_, [&](const auto& block) {
                return block.instrs.size() <= partSize &&
                       std::ranges::all_of(block.instrs, [&](const auto& in) {
                           return std::ranges::all_of(in.operands, [&](const auto& op) {
                               return op.kind != Operand::Kind::Slot ||
                                      op.asSlot() != loops->slotCounter ||
                                      (!op.lsb && (!op.width || op.width == 32) && !op.firstElem &&
                                       !op.numElems && (in.op != Op::Load || in.type.width == 32));
                           });
                       });
            }))
            countedSlot_ = loops->slotCounter;
        if (!planPackedReads() && !planWideStorage()) {
            if (!emitted_.empty() && unstoredTemps()) return reject(failed_.front().second);
            return reject("temp-storage");
        }
        planRepeatedReads();
        std::uint64_t steps = 0;
        for (std::size_t b = 0; b < blocks_.size(); ++b) {
            if (!emits(b)) continue;
            const auto& block = blocks_[b];
            std::uint64_t cost = block.instrs.size();
            for (const auto& in : block.instrs) {
                if (in.op != Op::Call) continue;
                const auto& fn = function(in);
                if (!fn.steps) {
                    const auto& name = d_.subroutines[fn.key->subroutine].name;
                    if (!shared_) return reject("call", name);
                    failed_.emplace_back(b, "call " + name);
                    break;
                }
                countsCalls_ = countsCalls_ || !fn.returnedInput;
                if (!shared_ && !fn.returnedInput && (blocks_.size() > 1 || fn.branches))
                    checkpoints_ = true;
                const auto n = fn.steps;
                if (n > UINT64_MAX - cost) return reject("step-overflow");
                cost += n;
            }
            // Include every invocation of a callee inside a repeated block.
            const auto visits = 1U + (loops ? loops->extraVisits[b] : 0U);
            if (cost > (UINT64_MAX - steps) / visits) return reject("step-overflow");
            steps += cost * visits;
        }
        if (!failed_.empty()) return reject(failed_.front().second);
        // The host stops a shared body near the limit.
        if (!shared_ && maxSteps && steps > maxSteps) return reject("step-budget");
        // Bound the compiler's per-function optimization work on deep but
        // valid straight-line expressions. Each part consumes the same SSA
        // array and writes through the same kernel table in program order.
        const bool sites = !siteIndices_.empty();
        const std::string bindingArg = !sites ? "" : ",const kirima_site_binding_v1* binding";
        const std::string binding = !sites ? "" : ",binding";
        const auto bodyName = (sites ? "body_sites" : "body") + std::to_string(id.index());
        const auto name = [&](std::size_t b, std::size_t i) {
            return "part" + std::to_string(id.index()) + "_" + std::to_string(b) + "_" +
                   std::to_string(i);
        };
        // A body generated in part records every block with an unsupported
        // instruction, so that one more attempt leaves them all to the VM.
        const auto unsupported = [&](std::size_t b, const sir::Instr& in) {
            if (emitted_.empty()) return false;
            if (failed_.empty() || failed_.back().first != b)
                failed_.emplace_back(b, std::string{"instruction "} + sir::opName(in.op));
            return true;
        };
        inPart_ = true;
        for (std::size_t b = 0; b < blocks_.size(); ++b) {
            const auto& ins = blocks_[b].instrs;
            if (ins.size() <= partSize || !emits(b)) continue;
            for (std::size_t first = 0; first < ins.size() - 1; first += partSize) {
                out_
                    << "static void " << name(b, first)
                    << "(kirima_context* ctx,kirima_model_activation& f,kirima_status& result,W4* t"
                    << (wideWords_ ? ",uint64_t* w" : "") << bindingArg << ") {\n";
                if (hasFrame) out_ << "  auto* locals = static_cast<W4*>(f.payload);\n";
                for (auto i = first; i < std::min(first + partSize, ins.size() - 1); ++i)
                    if (!instruction(ins[i])) {
                        if (!unsupported(b, ins[i]))
                            return reject("instruction", sir::opName(ins[i].op));
                        break;
                    }
                out_ << "}\n";
            }
        }
        inPart_ = false;
        if (countedSlot_ != sir::kNone) {
            out_ << "template<unsigned Mode> static kirima_status counted" << id.index()
                 << "(kirima_context* ctx, void* raw, CountedSlot* counter" << bindingArg
                 << ") {\n";
        } else {
            out_ << "static kirima_status " << bodyName << "(kirima_context* ctx, void* raw"
                 << bindingArg << ") {\n";
        }
        out_ << "  auto& f = *static_cast<kirima_model_activation*>(raw);\n";
        if (hasFrame) out_ << "  auto* locals = static_cast<W4*>(f.payload);\n";
        if (checkpoints_ && blocks_.size() > 1) emitProcessService();
        if (shared_)
            out_ << "  auto& shared = *static_cast<kirima_shared_activation*>(raw);\n"
                    "  uint64_t n=0;\n";
        if (wideWords_) out_ << "  uint64_t w[" << wideWords_ << "];\n";
        declareTemps();
        if (mixed) {
            out_ << "  switch(f.continuation) {";
            std::set<std::uint32_t> returns;
            for (const auto& block : blocks_)
                if (block.instrs.back().op == Op::CallTask || sir::isWait(block.instrs.back()))
                    returns.insert(block.instrs.back().operands.back().id);
            // An entry kept on the VM has no case (CODEGEN_SPEC, entries).
            if (shared_) {
                returns.clear();
                for (std::uint32_t b = 0; b < blocks_.size(); ++b)
                    if (tokens_[b + 1]) returns.insert(b);
            }
            if (!shared_ || tokens_[0]) out_ << "case 0: goto b0;";
            for (auto target : returns)
                out_ << "case " << target + 1 << ": f.continuation=0; goto b" << target << ";";
            out_ << "default: return KIRIMA_ERROR;}\n";
        }
        for (std::size_t b = 0; b < blocks_.size(); ++b) {
            if (!emits(b)) continue;
            const auto& ins = blocks_[b].instrs;
            emittingBlock_ = b;
            out_ << "b" << b << ":\n";
            if (shared_) out_ << "  n+=" << ownSteps(blocks_[b]) << ";\n";
            if (ins.size() > partSize) {
                for (std::size_t first = 0; first < ins.size() - 1; first += partSize)
                    out_ << "  { kirima_status status = KIRIMA_DONE; " << name(b, first)
                         << "(ctx,f,status," << (types_.empty() ? "nullptr" : "t")
                         << (wideWords_ ? ",w" : "") << binding
                         << "); if (status != KIRIMA_DONE) return status; } if "
                            "(f.kernel->ending(ctx)) return KIRIMA_STOP;\n";
                if (!instruction(ins.back()) && !unsupported(b, ins.back()))
                    return reject("instruction", sir::opName(ins.back().op));
            } else {
                for (const auto& in : ins)
                    if (!instruction(in)) {
                        if (!unsupported(b, in)) return reject("instruction", sir::opName(in.op));
                        break;
                    }
            }
        }
        if (!failed_.empty()) return reject(failed_.front().second);
        out_ << "}\n";
        if (countedSlot_ != sir::kNone)
            out_ << "static kirima_status " << bodyName << "(kirima_context* ctx, void* raw"
                 << bindingArg << ") {\n  return run_counted<" << slots_[countedSlot_.index()]
                 << ", counted" << id.index() << "<0>, counted" << id.index() << "<1>, counted"
                 << id.index() << "<2>>(ctx,raw" << binding << ");\n}\n";
        if (!siteIndices_.empty())
            out_ << "static kirima_status body" << id.index()
                 << "(kirima_context* ctx, void* raw) {return " << bodyName
                 << "(ctx,raw,nullptr); }\n";
        return out_.str();
    }

    bool planVariableSites(sir::ProcessId id, std::vector<VariableSite>& sites, bool checking) {
        checkSites_ = checking;
        std::uint32_t ordinal = 0;
        for (const auto& block : blocks_) {
            for (const auto& in : block.instrs) {
                if (in.op != Op::Store && in.op != Op::StoreElem && in.op != Op::StoreBits)
                    continue;
                const auto n = ordinal++;
                if (in.op == Op::StoreBits) continue;
                const auto& at = in.operands.front();
                const auto& slot = d_.slot(at.asSlot());
                const auto& physical = d_.slot(sir::physicalSlot(d_, at.asSlot()));
                const auto width = at.width ? at.width : slot.type.width;
                const auto elem = element(in, slot);
                if (!elem || physical.kind != sir::SlotKind::Var ||
                    physical.driverOf != sir::kNone || !scalar(physical.type) ||
                    physical.type != slot.type || *elem >= sir::elementCount(physical) ||
                    at.lsb >= slot.type.width || width > slot.type.width - at.lsb)
                    continue;
                siteIndices_.emplace(&in, sites.size());
                sites.push_back({id.index(), n, at.id, *elem, at.lsb, width, slot.type.width,
                                 sir::isFourState(slot.type) ? 1u : 0u});
            }
        }
        return !siteIndices_.empty();
    }
    bool usesCheckpoints() const { return checkpoints_; }
    sir::SlotId countedSlot() const { return countedSlot_; }
    /// The kernel binds a loop counter only for a body outside islands.
    void keepCounterInStore() { bindCounter_ = false; }

    std::string emitFused(std::uint32_t member, const std::vector<std::uint32_t>& words,
                          bool covered) {
        fusedWords_ = &words;
        fusedMember_ = member;
        planRepeatedReads();
        out_ << "static void fused_member" << member << "("
             << (covered ? "kirima_context* ctx," : "") << "kirima_fusion_batch& batch) {\n";
        declareTemps();
        for (const auto& in : blocks_.front().instrs)
            if (in.op != Op::Ret && !instruction(in)) return {};
        out_ << "}\n";
        return out_.str();
    }

    // One member of a level function, with its branches. False from the
    // generated function reports that a write through the kernel ended the run.
    std::string emitLevel(sir::ProcessId id, const std::vector<std::uint32_t>& words,
                          const LevelMarks& marks, std::span<const sir::ProcessId> slotOwners,
                          bool looped) {
        std::optional<BoundedLoops> loops;
        const auto& frame = d_.process(id).frame;
        if (!frame.empty()) {
            loops = frameLoops(d_, id);
            if (!loops) return {};
        }
        if (!acyclic(loops)) {
            if (loops || slotOwners.empty()) return {};
            loops = slotLoops(d_, id, slotOwners);
            if (!loops || !acyclic(loops)) return {};
        }
        if (!planPackedReads() && !planWideStorage()) return {};
        process_ = id;
        fusedWords_ = &words;
        levelMarks_ = &marks;
        planRepeatedReads();
        std::uint64_t steps = 0, size = 0;
        for (std::size_t b = 0; b < blocks_.size(); ++b) {
            auto cost = blocks_[b].instrs.size();
            size += cost;
            for (const auto& in : blocks_[b].instrs) {
                if (in.op != Op::Call) continue;
                const auto n = function(in).steps;
                if (!n || n > mostSteps) return {};
                cost += n;
            }
            const auto visits = std::uint64_t{1} + (loops ? loops->extraVisits[b] : 0U);
            steps += cost * visits;
            if (steps > mostSteps) return {};
            for (const auto& in : blocks_[b].instrs) {
                if (!nonblocking(in)) continue;
                nbas_ += visits;
                const auto width = d_.slot(in.operands.front().asSlot()).type.width;
                if (width > 64) nbaWords_ += visits * 2 * ((std::size_t{width} + 63) / 64);
            }
            constexpr std::uint64_t mostNbas = 4096;
            if (nbas_ > mostNbas || nbaWords_ > 4 * mostNbas) return {};
        }
        out_ << (size > partSize ? "[[gnu::noinline]] " : "inline ") << "bool level_member"
             << id.index() << "(kirima_level_batch_v3& batch) {\n"
             << "  [[maybe_unused]] auto* ctx=batch.ctx;\n"
                "  [[maybe_unused]] kirima_model_activation f{batch.kernel,"
             << id.index() << ",0,nullptr,nullptr};\n";
        if (wideWords_) out_ << "  uint64_t w[" << wideWords_ << "];\n";
        // Each local has its value from its declaration on (SIR_SPEC 5.2).
        if (!frame.empty()) out_ << "  W4 locals[" << frame.size() << "]{};\n";
        declareTemps();
        for (std::size_t b = 0; b < blocks_.size(); ++b) {
            if (blocks_.size() > 1) out_ << "b" << b << ":;\n";
            for (const auto& in : blocks_[b].instrs)
                if (!instruction(in)) return {};
        }
        out_ << "}\n";
        // The kernel discards a member's reports before it calls the
        // function, which repeats the members of a loop without asking.
        if (looped && reports_) return {};
        return out_.str();
    }

    /// The functions that the emitted body calls.
    const std::vector<const FunctionCode*>& calls() const { return calls_; }
    /// The most assignments, and words of wide ones, that one call of the
    /// emitted level member records.
    std::uint64_t nbas() const { return nbas_; }
    std::uint64_t nbaWords() const { return nbaWords_; }

private:
    std::uint64_t nbas_ = 0, nbaWords_ = 0;
    std::vector<const FunctionCode*> calls_;
    bool reports_ = false;                    ///< The emitted body reports violations.
    KnownValues folded_;                      ///< Temporaries that need no code.
    const LevelMarks* levelMarks_ = nullptr;  ///< By kernel slot.
    // How a statement of the body gives up: the run has ended or failed.
    std::string leave(std::string_view status) const {
        if (levelMarks_) return "return false;";
        return "return " + std::string(status) + ";";
    }
    std::uint32_t elementWords(const sir::Slot& slot) const {
        return (slot.type.width + 63) / 64 * (sir::isFourState(slot.type) ? 2 : 1);
    }
    // A signal of one element and at most 64 bits, which a level function can
    // write itself.
    bool levelTarget(const Operand& target) const {
        const auto& slot = d_.slot(target.asSlot());
        return scalar(slot.type) && slot.dims.empty() && slot.viewOf == sir::kNone &&
               target.firstElem == 0 && target.numElems <= 1 &&
               (slot.kind == sir::SlotKind::Var || slot.kind == sir::SlotKind::Wire);
    }
    void levelStore(const Operand& target, std::string_view lsb, std::string_view width,
                    std::string_view v, std::uint64_t written = UINT64_MAX) {
        const auto index = fusedWords_->at(target.id);
        const auto& marks = (*levelMarks_)[index];
        // A part keeps its position; the marks depend only on the bits that
        // changed.
        out_ << "  {\n    uint64_t changed=0;\n    if (!level_store<"
             << sir::isFourState(d_.slot(target.asSlot()).type) << ',' << approximateTwo_
             << ">(batch," << index << ',' << lsb << ',' << width << ',' << v
             << ",changed)) return false;\n";
        // A fixed part select cannot change bits outside its range. Keep
        // the full table for kernel writes and for variable part selects.
        bool any = false;
        for (const auto& mark : marks) {
            if (!(mark.bits & written)) continue;
            if (!any) out_ << "    if (changed) {";
            any = true;
            out_ << "if (changed&" << mark.bits << "ULL) {" << mark.targets << "}";
        }
        if (any) out_ << "}\n";
        out_ << "  }\n";
    }
    std::vector<bool> emitted_;        ///< By block; empty emits every block.
    std::vector<bool> tokens_;         ///< By token; the entries that a shared body serves.
    std::vector<std::uint8_t> roles_;  ///< Of a shared body (EntryPlan::blocks).
    bool shared_ = false, countsCalls_ = false;
    std::vector<std::uint64_t> offsets_;  ///< Of the locals, in the frame shared with the VM.
    std::vector<std::pair<std::uint32_t, std::string>> failed_;
    bool emits(std::size_t b) const { return emitted_.empty() || emitted_[b]; }

    // A body generated in part leaves to the VM the blocks whose temporaries
    // have no storage here: first those of a type other than an integral
    // one, then those wider than a word.
    bool unstoredTemps() {
        for (const bool wide : {false, true}) {
            const auto unstored = [&](sir::Type t) {
                return t.kind != sir::TypeKind::Void && !scalar(t) && (wide || !sir::isIntegral(t));
            };
            for (std::size_t b = 0; b < blocks_.size(); ++b) {
                if (!emits(b)) continue;
                std::string reason;
                if (std::ranges::any_of(blocks_[b].params,
                                        [&](const auto& param) { return unstored(param.type); }))
                    reason = "temp-storage";
                for (const auto& in : blocks_[b].instrs)
                    if (reason.empty() && in.result != sir::kNone && unstored(in.type))
                        reason = std::string{"instruction "} + sir::opName(in.op);
                if (!reason.empty()) failed_.emplace_back(b, std::move(reason));
            }
            if (!failed_.empty()) return true;
        }
        return false;
    }
    bool checkSites_ = false;
    std::map<const sir::Instr*, std::size_t> siteIndices_;
    bool checkpoints_ = false;
    bool inPart_ = false;
    sir::ProcessId process_ = sir::kNone;  ///< Whose body this is, or none for a function.
    std::size_t emittingBlock_ = 0;
    bool waiting_ = false;
    sir::SlotId countedSlot_ = sir::kNone;
    bool bindCounter_ = true;
    const sir::Design& d_;
    const std::vector<sir::BasicBlock>& blocks_;
    const std::vector<sir::FrameVar>& frame_;
    const sir::Subroutine* function_ = nullptr;  ///< Whose body this is, or none for a process.
    const std::vector<std::uint32_t>& slots_;
    bool bounds_;
    std::vector<sir::Type> types_;
    const std::vector<bool>& known_;
    std::vector<sir::SlotRange>* guard_;
    bool approximateTwo_;
    FunctionTable& functions_;
    const std::vector<std::uint32_t>* fusedWords_ = nullptr;
    std::uint32_t fusedMember_ = 0;
    bool fourResult(sir::Type type) const { return !approximateTwo_ && sir::isFourState(type); }
    std::ostringstream out_;

    void emitProcessService() {
        out_ << "  [[maybe_unused]] const kirima_process_api* process = "
             << (function_ ? "Checks != 1 ? nullptr : " : "")
             << "static_cast<const kirima_process_api*>("
                "f.kernel->query_service(KIRIMA_SERVICE_PROCESS,KIRIMA_PROCESS_VERSION));\n";
    }
    const FunctionCode& function(const sir::Instr& call);
    FunctionCode emitFunction(const FunctionKey& key, const sir::Subroutine& sub, std::string name);

    // A wait ends an entry of a body that waits, so its continuation edge
    // closes no cycle within one entry.
    bool acyclic(const std::optional<BoundedLoops>& loops) const {
        return acyclicBlocks(blocks_, [&](auto b) {
            return (loops && loops->latch[b]) || !emits(b) ||
                   (waiting_ && sir::isWait(blocks_[b].instrs.back()));
        });
    }

    struct Projection {
        std::uint32_t dest, lsb, width;
        bool two;
    };
    std::vector<std::vector<Projection>> packedReads_;
    std::vector<std::uint32_t> readAlias_;

    // Keep the shared W4 array across branches, function splits and waits.
    // In one straight-line block each load or expression defines a fresh SSA
    // value. In approximate mode both paths clear the unknown bits first.
    bool integerLocals_ = false;
    bool canUseIntegerLocals() const {
        if (!approximateTwo_ || waiting_ || countedSlot_ != sir::kNone || blocks_.size() != 1)
            return false;
        const auto& block = blocks_.front();
        if (!block.params.empty() || block.instrs.size() > partSize ||
            block.instrs.back().op != Op::Ret)
            return false;
        return std::ranges::all_of(block.instrs, [&](const sir::Instr& in) {
            if (in.op == Op::Call) return false;
            if (in.result == sir::kNone) return true;
            if (in.op == Op::Load || in.op == Op::LoadElem) {
                // planPackedReads has proved that every use of a wide load is
                // a scalar projection at a fixed offset. There is no wide local.
                if (!scalar(in.type) && packedReads_.empty()) return false;
                if (in.op == Op::Load) return true;
                const auto& source = in.operands.front();
                return source.kind == Operand::Kind::Slot &&
                       element(in, d_.slot(source.asSlot())).has_value();
            }
            if (!scalar(in.type)) return false;
            // Dynamic array indices, calls, frame reads and what reads a wide
            // constant use the W4 path.
            return std::ranges::all_of(in.operands, [&](const auto& o) {
                return o.kind == Operand::Kind::Temp ||
                       (o.kind == Operand::Kind::Const && scalar(type(o)));
            });
        });
    }

    void declareTemps() {
        integerLocals_ = canUseIntegerLocals();
        if (!integerLocals_) {
            if (!types_.empty()) out_ << "  W4 t[" << types_.size() << "];\n";
        } else if (!fusedWords_ || levelMarks_) {
            // The host installs this table once for the activation. Reuse
            // its address, never a slot value or the result of ending().
            out_ << "  [[maybe_unused]] const auto* k=f.kernel;\n";
        }
    }

    void assignScalar(std::uint32_t dest, std::string_view rhs, bool two) {
        if (!integerLocals_) {
            out_ << "  t[" << dest << "] = " << (two ? "to2(" : "") << rhs << (two ? ")" : "")
                 << ";\n";
            return;
        }
        const auto width = types_[dest].width;
        const auto bits = width <= 8 ? 8 : width <= 16 ? 16 : width <= 32 ? 32 : 64;
        out_ << "  const uint" << bits << "_t t" << dest << " = narrow(" << rhs << "," << width
             << ");\n";
    }

    void planRepeatedReads() {
        // Within one basic block a plain load has no side effects. A kernel
        // write can invoke observers, so it invalidates even unrelated reads.
        readAlias_.resize(types_.size());
        std::iota(readAlias_.begin(), readAlias_.end(), 0U);
        for (std::size_t b = 0; b < blocks_.size(); ++b) {
            if (!emits(b)) continue;
            const auto& block = blocks_[b];
            using Key = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
                                   sir::TypeKind, std::uint32_t>;
            std::map<Key, std::uint32_t> reads;
            for (const auto& in : block.instrs) {
                if (in.op == Op::Store || in.op == Op::StoreElem || in.op == Op::StoreBits ||
                    in.op == Op::Nba || in.op == Op::NbaElem || in.op == Op::NbaBits) {
                    reads.clear();
                    continue;
                }
                if (in.op != Op::Load && in.op != Op::LoadElem) continue;
                if (!scalar(in.type) && packedReads_.empty()) continue;
                const auto& source = in.operands.front();
                if (source.kind != Operand::Kind::Slot) continue;
                const auto& slot = d_.slot(source.asSlot());
                const auto index = element(in, slot);
                if (!index) continue;
                const auto [it, inserted] =
                    reads.try_emplace({slots_[source.id], *index, source.lsb, source.width,
                                       in.type.kind, in.type.width},
                                      in.result.index());
                if (inserted) continue;
                readAlias_[in.result.index()] = it->second;
                if (!scalar(in.type)) {
                    auto& fields = packedReads_[it->second];
                    const auto& later = packedReads_[in.result.index()];
                    fields.insert(fields.end(), later.begin(), later.end());
                }
            }
        }
    }

    // Large snapshots need a negotiated frame, not unbounded stack.
    static constexpr std::size_t mostWideWords = 8192;
    std::vector<std::size_t> wideOffsets_;
    std::size_t wideWords_ = 0;
    bool wide_ = false;  ///< Values above 64 bits have a place, or need none.
    std::map<std::uint32_t, std::string> wideNames_;  ///< Temporaries that name another value.

    static std::size_t planeWords(sir::Type t) { return (std::size_t{t.width} + 63) / 64 * 2; }

    bool planWideStorage() {
        packedReads_.clear();
        wideOffsets_.resize(types_.size());
        for (std::size_t i = 0; i < types_.size(); ++i) {
            const auto t = types_[i];
            if (t.kind == sir::TypeKind::Void || scalar(t)) continue;
            if (!sir::isIntegral(t)) return false;
            wide_ = true;
            const auto id = static_cast<std::uint32_t>(i);
            if (folded_.contains(id) || wideNames_.contains(id)) continue;
            wideOffsets_[i] = wideWords_;
            wideWords_ += planeWords(t);
            if (wideWords_ > mostWideWords) return false;
        }
        return true;
    }

    std::string wideTemp(std::uint32_t id) const {
        const auto named = wideNames_.find(id);
        if (named != wideNames_.end()) return named->second;
        return "(w+" + std::to_string(wideOffsets_[id]) + ")";
    }

    std::string packedOperand(const Operand& operand, std::string_view name, bool pattern = false) {
        const auto constant = constantOf(operand);
        if (!constant) return wideTemp(operand.id);
        packedTable(name, *constant, approximateTwo_ && !pattern);
        return std::string{name};
    }

    // The constant that an operand is or that its temporary holds.
    std::optional<sir::Constant> constantOf(const Operand& operand) const {
        if (operand.kind == Operand::Kind::Const) return d_.constant(operand.asConst());
        const auto found = folded_.find(operand.id);
        if (found == folded_.end()) return {};
        const auto& known = found->second;
        if (known.words) return partOf(*known.words, known.lsb, known.type);
        return sir::Constant{known.type, {known.bits}, {0}, {}};
    }

    // Some bits of a constant, of the type of the instruction that takes them.
    static sir::Constant partOf(const sir::Constant& c, std::uint64_t lsb, sir::Type type) {
        sir::Constant part{type, {}, {}, {}};
        for (std::uint32_t bit = 0; bit < type.width; ++bit) {
            const auto from = lsb + bit;
            const auto put = [&](const auto& words, auto& to) {
                if (bit % 64 == 0) to.push_back(0);
                if (from / 64 < words.size())
                    to.back() |= (words[from / 64] >> from % 64 & 1U) << bit % 64;
            };
            put(c.aWords, part.aWords);
            put(c.bWords, part.bWords);
        }
        if (!sir::isFourState(type))
            for (std::size_t i = 0; i < part.aWords.size(); ++i)
                part.aWords[i] &= ~std::exchange(part.bWords[i], 0);
        return part;
    }

    // The words of a constant in a table, value and unknown bits in turn.
    void packedTable(std::string_view name, const sir::Constant& constant, bool normalize) {
        out_ << "    static constexpr uint64_t " << name << "[]={";
        const auto words = (std::size_t{constant.type.width} + 63) / 64;
        for (std::size_t i = 0; i < words; ++i) {
            const auto a = i < constant.aWords.size() ? constant.aWords[i] : 0;
            const auto b = i < constant.bWords.size() ? constant.bWords[i] : 0;
            out_ << (normalize ? a & ~b : a) << "ULL," << (normalize ? 0 : b) << "ULL,";
        }
        out_ << "};\n";
    }

    // Whether casex compares, which ignores unknown bits too.
    static bool ignoresX(const sir::Instr& in) { return in.operands[2].text == "casex"; }
    // The operands without the name of the statement that match.mask ends with.
    static std::span<const Operand> compared(const sir::Instr& in) {
        return std::span(in.operands).first(in.op == Op::MatchMask ? 2 : in.operands.size());
    }

    bool wideLogic(const sir::Instr& in) {
        std::string_view operation;
        switch (in.op) {
            case Op::And: operation = "and4(x,y)"; break;
            case Op::Or: operation = "or4(x,y)"; break;
            case Op::Xor: operation = "xor4(x,y)"; break;
            case Op::Xnor: operation = "xnor4(x,y,n)"; break;
            case Op::Not: operation = "not4(x,n)"; break;
            case Op::To2:
            case Op::To4: operation = "x"; break;
            case Op::Eq:
            case Op::Ne: operation = "eq4(x,y)"; break;
            case Op::Ceq:
            case Op::Cne: operation = "ceq4(x,y)"; break;
            case Op::Weq:
            case Op::Wne: operation = "weq4(x,y)"; break;
            case Op::MatchMask:
                operation = ignoresX(in) ? "caseMatch4(x,y,true)" : "caseMatch4(x,y,false)";
                break;
            default: return false;
        }
        const auto width = type(in.operands.front()).width;
        const bool equality = scalar(in.type);
        if (width <= 64 || (equality ? in.type.width != 1 : in.type.width != width)) return false;
        const auto values = compared(in);
        for (const auto& op : values)
            if ((op.kind != Operand::Kind::Temp && op.kind != Operand::Kind::Const) ||
                type(op).width != width)
                return false;
        const auto words = (std::size_t{width} + 63) / 64;
        if (words > 4096) return false;
        out_ << "  {\n";
        const auto left = packedOperand(in.operands[0], "left", sir::seeksConstant(in.op, 0));
        const auto right = values.size() == 2 ? packedOperand(in.operands[1], "right",
                                                              sir::seeksConstant(in.op, 1))
                                              : "";
        if (equality) out_ << "    W4 result=kW4One;\n";
        out_ << "    for (unsigned i=0;i<" << words * 2 << ";i+=2) { ";
        if (in.op == Op::Not || in.op == Op::Xnor)
            out_ << "const unsigned n=i==" << (words - 1) * 2 << "?" << ((width - 1) % 64 + 1)
                 << ":64; ";
        out_ << "const W4 x{" << left << "[i]," << left << "[i+1]}; ";
        if (!right.empty()) out_ << "const W4 y{" << right << "[i]," << right << "[i+1]}; ";
        if (equality) {
            out_ << "result=and4(result," << operation << "); }\n";
            const bool negate = in.op == Op::Ne || in.op == Op::Cne || in.op == Op::Wne;
            if (negate) out_ << "    result=negate1(result);\n";
            out_ << "    t[" << in.result.index()
                 << "]=" << (fourResult(in.type) ? "result" : "to2(result)") << "; }\n";
        } else {
            const auto dest = wideTemp(in.result.index());
            out_ << "const W4 v=" << (fourResult(in.type) ? "" : "to2(") << operation
                 << (fourResult(in.type) ? "" : ")") << "; " << dest << "[i]=v.a; " << dest
                 << "[i+1]=v.b; } }\n";
        }
        return true;
    }

    // Addition, multiplication, order, reduction, truth and shifts, whose
    // result bits depend on more than one word.
    bool wideArithmetic(const sir::Instr& in) {
        const auto& ops = in.operands;
        if (in.result == sir::kNone || ops.empty() ||
            !std::ranges::all_of(ops, [&](const auto& op) {
                return (op.kind == Operand::Kind::Temp || op.kind == Operand::Kind::Const) &&
                       sir::isIntegral(type(op));
            }))
            return false;
        const auto width = type(ops[0]).width;
        const auto bits = std::to_string(width);
        const bool sign = sir::isSigned(type(ops[0]));
        const auto two = std::to_string(!fourResult(in.type));
        const auto wide = [&](std::size_t i) {
            return packedOperand(ops[i], "x" + std::to_string(i));
        };
        const auto alike = [&] { return ops.size() == 2 && type(ops[1]).width == width; };
        const auto bit = [&](std::string_view v) {
            out_ << "t[" << in.result.index() << "] = " << (fourResult(in.type) ? "" : "to2(") << v
                 << (fourResult(in.type) ? "" : ")") << "; }\n";
            return true;
        };
        const auto word = [&](std::string_view call) {
            out_ << call << "," << bits << "," << two << "); }\n";
            return true;
        };
        const auto dest = [&] { return wideTemp(in.result.index()) + ","; };
        out_ << "  { ";
        switch (in.op) {
            case Op::Add:
            case Op::Sub: {
                if (scalar(in.type) || in.type.width != width || !alike()) return false;
                const auto x = wide(0), y = wide(1);
                return word((in.op == Op::Add ? "packed_sum<false>(" : "packed_sum<true>(") +
                            dest() + x + "," + y);
            }
            case Op::Mul: {
                if (scalar(in.type) || in.type.width != width || !alike()) return false;
                const auto x = wide(0), y = wide(1);
                return word("packed_product(" + dest() + x + "," + y);
            }
            case Op::Div:
            case Op::Mod: {
                const auto words = (std::size_t{width} + 63) / 64;
                if (scalar(in.type) || in.type.width != width || !alike() || words > 64)
                    return false;
                const auto x = wide(0), y = wide(1);
                return word("packed_divide<" + std::to_string(in.op == Op::Mod) + "," +
                            std::to_string(words) + ">(" + dest() + x + "," + y + "," +
                            std::to_string(sign));
            }
            case Op::Neg:
                if (scalar(in.type) || in.type.width != width) return false;
                return word("packed_sum<true>(" + dest() + "nullptr," + wide(0));
            case Op::Shl:
            case Op::Shr:
            case Op::Ashr: {
                if (scalar(in.type) || in.type.width != width || ops.size() != 2 ||
                    !scalar(type(ops[1])))
                    return false;
                const char* name = in.op == Op::Shl ? "packed_shift<true,false>("
                                   : in.op == Op::Ashr && sir::isSigned(in.type)
                                       ? "packed_shift<false,true>("
                                       : "packed_shift<false,false>(";
                return word(name + dest() + wide(0) + "," + value(ops[1]));
            }
            case Op::Lt:
            case Op::Le:
            case Op::Gt:
            case Op::Ge: {
                if (scalar(type(ops[0])) || !alike()) return false;
                const auto x = wide(0), y = wide(1);
                const bool less = in.op == Op::Lt || in.op == Op::Le;
                const bool equal = in.op == Op::Le || in.op == Op::Ge;
                return bit("packed_less(" + (less ? x + "," + y : y + "," + x) + "," + bits + "," +
                           std::to_string(sign) + "," + std::to_string(equal) + ")");
            }
            case Op::Rand: return bit("packed_all(" + wide(0) + "," + bits + ")");
            case Op::Rnand: return bit("negate1(packed_all(" + wide(0) + "," + bits + "))");
            case Op::Truth:
            case Op::Ror: return bit("packed_any(" + wide(0) + "," + bits + ")");
            case Op::Lnot:
            case Op::Rnor: return bit("negate1(packed_any(" + wide(0) + "," + bits + "))");
            case Op::Rxor: return bit("packed_parity(" + wide(0) + "," + bits + ")");
            case Op::Rxnor: return bit("negate1(packed_parity(" + wide(0) + "," + bits + "))");
            case Op::Land:
            case Op::Lor: {
                if (ops.size() != 2) return false;
                const auto truth = [&](std::size_t i) {
                    if (scalar(type(ops[i]))) return value(ops[i]);
                    return "packed_any(" + wide(i) + "," + std::to_string(type(ops[i]).width) + ")";
                };
                const auto x = truth(0), y = truth(1);
                return bit((in.op == Op::Land ? "land4(" : "lor4(") + x + "," + y + ")");
            }
            default: return false;
        }
    }

    // Conversions, concatenations and the conditional operator with a wide
    // result: whole parts move, and no carry passes between words.
    // The low bits of a wide value.
    bool wideTrunc(const sir::Instr& in) {
        const auto& source = in.operands[0];
        const auto width = in.type.width;
        if (scalar(type(source)) || width > type(source).width) return false;
        out_ << "  { ";
        const auto words = packedOperand(source, "source");
        if (scalar(in.type))
            out_ << "t[" << in.result.index() << "] = " << (fourResult(in.type) ? "" : "to2(")
                 << "W4{" << words << "[0]&mask(" << width << ")," << words << "[1]&mask(" << width
                 << ")}" << (fourResult(in.type) ? "" : ")") << "; }\n";
        else
            out_ << "packed_load(" << wideTemp(in.result.index()) << "," << words << ",2,0,"
                 << width << ",true," << !fourResult(in.type) << "); }\n";
        return true;
    }
    bool wideMove(const sir::Instr& in) {
        if (in.op == Op::Trunc) return wideTrunc(in);
        if (in.result == sir::kNone || scalar(in.type) || !sir::isIntegral(in.type) ||
            !std::ranges::all_of(in.operands, [&](const auto& op) {
                return (op.kind == Operand::Kind::Temp || op.kind == Operand::Kind::Const) &&
                       sir::isIntegral(type(op));
            }))
            return false;
        const auto dest = wideTemp(in.result.index());
        const auto width = in.type.width;
        const auto& ops = in.operands;
        const auto piece = [&](const Operand& op, std::string_view name) {
            return scalar(type(op)) ? value(op) : packedOperand(op, name);
        };
        const auto finish = [&] {
            if (!fourResult(in.type)) out_ << "    packed_known(" << dest << "," << width << ");\n";
            out_ << "  }\n";
            return true;
        };
        switch (in.op) {
            case Op::Zext:
            case Op::Sext: {
                out_ << "  {\n";
                const auto source = piece(ops[0], "source");
                out_ << "    packed_extend(" << dest << "," << width << "," << source << ","
                     << type(ops[0]).width << "," << (in.op == Op::Sext) << ");\n";
                return finish();
            }
            case Op::Select: {
                if (type(ops[1]).width != width || type(ops[2]).width != width) return false;
                if (!scalar(type(ops[0]))) return false;
                out_ << "  {\n";
                const auto left = packedOperand(ops[1], "left");
                const auto right = packedOperand(ops[2], "right");
                out_ << "    packed_choose(" << dest << "," << value(ops[0]) << "," << left << ","
                     << right << "," << width << ");\n";
                return finish();
            }
            case Op::Concat:
            case Op::Repl: {
                // The constant parts come from one table, and the others are
                // copied over it.
                const auto count = in.op == Op::Concat ? ops.size() : 0;
                std::vector<const Operand*> parts;  // From the lowest bit.
                for (std::size_t i = count; i--;)
                    parts.push_back(&ops[i]);
                if (in.op == Op::Repl) {
                    if (!type(ops[1]).width) return false;
                    parts.assign(width / type(ops[1]).width, &ops[1]);
                }
                std::vector<std::uint64_t> table((std::size_t{width} + 63) / 64 * 2);
                std::uint64_t total = 0;
                for (const auto* op : parts) {
                    const auto n = type(*op).width;
                    if (n > width - total) return false;
                    if (const auto c = constantOf(*op))
                        for (std::uint32_t bit = 0; bit < n; ++bit)
                            for (const auto plane : {0U, 1U}) {
                                const auto& from = plane ? c->bWords : c->aWords;
                                if (bit / 64 < from.size())
                                    table[(total + bit) / 64 * 2 + plane] |=
                                        (from[bit / 64] >> bit % 64 & 1U) << (total + bit) % 64;
                            }
                    total += n;
                }
                if (total != width) return false;
                out_ << "  {\n    static constexpr uint64_t base[]={";
                for (const auto word : table)
                    out_ << word << "ULL,";
                out_ << "};\n    for (unsigned i=0;i<" << table.size() << ";++i) " << dest
                     << "[i]=base[i];\n";
                const auto put = [&](std::string_view at, const Operand& op) {
                    out_ << "packed_put(" << dest << "," << at << "," << piece(op, "") << ","
                         << type(op).width << ");\n";
                };
                if (in.op == Op::Repl) {
                    if (!constantOf(ops[1])) {
                        out_ << "    for (unsigned at=0;at<" << width
                             << ";at+=" << type(ops[1]).width << ") ";
                        put("at", ops[1]);
                    }
                    return finish();
                }
                total = 0;
                for (const auto* op : parts) {
                    if (!constantOf(*op)) put(std::to_string(total), *op);
                    total += type(*op).width;
                }
                return finish();
            }
            default: return false;
        }
    }

    bool wideSelect(const sir::Instr& in) {
        if (bounds_ || !scalar(type(in.operands[1]))) return false;
        const auto& source = in.operands[0];
        const auto& index = in.operands[1];
        const auto xw = type(source).width, width = in.type.width;
        if (scalar(type(source))) return false;
        const auto finish = [&] {
            out_ << " }\n";
            return true;
        };
        const auto at = index.kind == Operand::Kind::Const && width > 64
                            ? sir::constantIndex(d_.constant(index.asConst()))
                            : std::nullopt;
        const bool inside = at && *at >= 0 && width <= xw && *at <= xw - width;
        if (width > 64 && !inside && in.op != Op::IdxPartsel) return false;
        out_ << "  { ";
        const auto words = packedOperand(source, "source");
        if (width <= 64) {
            out_ << "t[" << in.result.index() << "] = " << (fourResult(in.type) ? "" : "to2(")
                 << "packed_select(" << words << "," << xw << "," << value(index) << ","
                 << type(index).width << "," << sir::isSigned(type(index)) << "," << width << ")"
                 << (fourResult(in.type) ? "" : ")") << ";";
            return finish();
        }
        const auto dest = wideTemp(in.result.index());
        if (inside)
            out_ << "packed_load(" << dest << "," << words << ",2," << *at << "," << width
                 << ",true," << !fourResult(in.type) << ");";
        else
            out_ << "packed_select_wide(" << dest << "," << words << "," << xw << ","
                 << value(index) << "," << type(index).width << "," << sir::isSigned(type(index))
                 << "," << width << "," << !fourResult(in.type) << ");";
        return finish();
    }
    bool planPackedReads() {
        if (std::ranges::all_of(types_,
                                [](auto t) { return t.kind == sir::TypeKind::Void || scalar(t); }))
            return true;
        packedReads_.resize(types_.size());
        for (std::size_t b = 0; b < blocks_.size(); ++b) {
            if (!emits(b)) continue;
            const auto& block = blocks_[b];
            for (const auto& param : block.params)
                if (!scalar(param.type)) return false;
            for (const auto& in : block.instrs) {
                if (in.type.kind != sir::TypeKind::Void && !scalar(in.type) &&
                    (!sir::isIntegral(in.type) || (in.op != Op::Load && in.op != Op::LoadElem)))
                    return false;
                for (std::size_t i = 0; i < in.operands.size(); ++i) {
                    const auto& op = in.operands[i];
                    if (op.kind != Operand::Kind::Temp || scalar(type(op))) continue;
                    if (i != 0 || !scalar(in.type) ||
                        (in.op != Op::Bitsel && in.op != Op::Partsel && in.op != Op::IdxPartsel) ||
                        in.operands[1].kind != Operand::Kind::Const)
                        return false;
                    const auto pos = sir::constantIndex(d_.constant(in.operands[1].asConst()));
                    const auto bits = type(op).width;
                    if (!pos || *pos < 0 || in.type.width > bits || *pos > bits - in.type.width)
                        return false;
                    packedReads_[op.id].push_back({in.result.index(),
                                                   static_cast<std::uint32_t>(*pos), in.type.width,
                                                   !fourResult(in.type)});
                }
            }
        }
        return true;
    }

    void loadField(std::uint32_t dest, const Operand& target, std::uint32_t elem, std::uint32_t lsb,
                   std::uint32_t width, bool two, std::string_view data) {
        const bool four = sir::isFourState(d_.slot(target.asSlot()).type);
        if (guard_ && four)
            guard_->push_back(sir::physicalRange(d_, {target.asSlot(), elem, 1, lsb, width}));
        std::ostringstream rhs;
        rhs << "load(" << data << "," << lsb << "," << width << "," << (four ? 2 : 1) << ","
            << (!guard_ && four) << ")";
        assignScalar(dest, rhs.view(), two && four);
    }

    sir::Type type(const Operand& o) const {
        if (o.kind == Operand::Kind::Temp) return types_[o.id];
        if (o.kind == Operand::Kind::Const) return d_.constant(o.asConst()).type;
        return {};
    }
    std::string value(const Operand& o, bool pattern = false) const {
        if (o.kind == Operand::Kind::Temp) {
            if (const auto known = folded_.find(o.id); known != folded_.end())
                return "W4{" + std::to_string(known->second.bits) + "ULL,0ULL}";
            const auto id = std::to_string(readAlias_[o.id]);
            return integerLocals_ ? "W4{t" + id + ",0}" : "t[" + id + "]";
        }
        const auto& c = d_.constant(o.asConst());
        const bool normalize = approximateTwo_ && !pattern;
        const auto a = c.aWords.empty() ? 0 : c.aWords[0];
        const auto b = c.bWords.empty() ? 0 : c.bWords[0];
        return "W4{" + std::to_string(normalize ? a & ~b : a) + "ULL," +
               std::to_string(normalize ? 0 : b) + "ULL}";
    }
    bool jump(const sir::Instr& in, std::size_t at) {
        const auto& edge = in.operands[at];
        const auto& params = blocks_[edge.id].params;
        const auto arg = [&](std::size_t i) -> const Operand& { return in.operands[at + 1 + i]; };
        // An argument can be another parameter of the same block, so that all
        // of them are read before the first is written.
        const bool crossed = std::ranges::any_of(
            std::views::iota(std::size_t{0}, params.size()), [&](std::size_t i) {
                return arg(i).kind == Operand::Kind::Temp &&
                       std::ranges::contains(params, arg(i).asTemp(), &sir::BlockParam::temp);
            });
        const auto copy = [&](std::string_view to, std::string_view from, std::uint32_t width) {
            out_ << "    for (unsigned i=0;i<" << (std::size_t{width} + 63) / 64 * 2 << ";++i) "
                 << to << "[i]=" << from << "[i];\n";
        };
        out_ << "{\n";
        for (std::size_t i = 0; i < params.size(); ++i) {
            const auto name = "a" + std::to_string(i);
            const auto width = params[i].type.width;
            if (scalar(params[i].type)) {
                out_ << "    const W4 " << name << " = " << value(arg(i)) << ";\n";
            } else {
                if (!wide_ || type(arg(i)).width != width) return false;
                const auto from = packedOperand(arg(i), "c" + std::to_string(i));
                if (!crossed) {
                    copy(wideTemp(params[i].temp.index()), from, width);
                    continue;
                }
                out_ << "    uint64_t " << name << "[" << (std::size_t{width} + 63) / 64 * 2
                     << "];\n";
                copy(name, from, width);
            }
        }
        for (std::size_t i = 0; i < params.size(); ++i) {
            const auto name = "a" + std::to_string(i);
            if (scalar(params[i].type))
                out_ << "    t[" << params[i].temp.index() << "] = " << name << ";\n";
            else if (crossed)
                copy(wideTemp(params[i].temp.index()), name, params[i].type.width);
        }
        out_ << "    ";
        if (shared_ && !roles_[edge.id])
            handOver(edge.id);
        else if (shared_ && roles_[edge.id] == 2)
            out_ << "if (n" << (countsCalls_ ? "+shared.steps" : "") << ">=shared.budget) { ",
                handOver(edge.id), out_ << " } ";
        if (!shared_ || roles_[edge.id]) out_ << "goto b" << edge.id << ";";
        out_ << "\n  }\n";
        return true;
    }
    // The VM or the host goes on at this block.
    void handOver(std::uint32_t block) {
        out_ << "f.continuation=" << block + 1 << "; shared.steps+=n; return KIRIMA_DONE;";
    }
    // The instructions of a block, with those of a call that only returns its
    // argument. The other functions count their own.
    std::uint64_t ownSteps(const sir::BasicBlock& block) {
        std::uint64_t n = block.instrs.size();
        for (const auto& in : block.instrs)
            if (in.op == Op::Call)
                if (const auto& fn = function(in); fn.returnedInput) n += fn.steps;
        return n;
    }
    std::optional<std::uint32_t> element(const sir::Instr& in, const sir::Slot& slot) const {
        if (in.op == Op::Store || in.op == Op::Load || in.op == Op::Nba)
            return in.operands[0].firstElem;
        return sir::constantElement(d_, slot.dims,
                                    std::span{in.operands}.subspan(1, slot.dims.size()));
    }
    // The rest of an access to the element `e` that moves more than 64 bits.
    void indexedWide(const sir::Instr& in, const sir::Slot& slot, std::uint32_t width, bool read,
                     bool bits, bool nba) {
        const auto& ops = in.operands;
        const auto& target = ops.front();
        const auto id = slots_[target.id];
        const bool four = sir::isFourState(slot.type);
        if (read && !wide_) {
            // Only parts at fixed positions of the element are used.
            out_ << "const uint64_t* words=e ? "
                 << (levelMarks_
                         ? "level_words(batch," + std::to_string(four) + "," + std::to_string(id) +
                               ",*e*uint64_t{" + std::to_string(elementWords(slot)) + "})"
                         : "f.kernel->slot_words(ctx," + std::to_string(id) + ",*e)")
                 << " : nullptr;\n";
            for (const auto& part : packedReads_[in.result.index()]) {
                const bool two = part.two || !fourResult(in.type);
                out_ << "    t[" << part.dest << "]=" << (two ? "to2(" : "")
                     << "words ? load(words," << target.lsb + part.lsb << "," << part.width << ","
                     << (four ? 2 : 1) << "," << four << ") : allX(" << part.width << ")"
                     << (two ? ")" : "") << ";\n";
            }
            out_ << "  }\n";
            return;
        }
        if (read) {
            const auto dest = wideTemp(in.result.index());
            out_ << "if(e) packed_load(" << dest << ","
                 << (levelMarks_
                         ? "level_words(batch," + std::to_string(four) + "," + std::to_string(id) +
                               ",*e*uint64_t{" + std::to_string(elementWords(slot)) + "})"
                         : "f.kernel->slot_words(ctx," + std::to_string(id) + ",*e)")
                 << "," << (four ? 2 : 1) << "," << target.lsb << "," << width << "," << four << ","
                 << !fourResult(in.type) << "); else packed_unknown(" << dest << "," << width << ","
                 << !fourResult(in.type) << "); }\n";
            return;
        }
        const auto& rhs = ops.back();
        const auto from = type(rhs).width;
        const auto most = (std::size_t{from} + 63) / 64;
        const bool two = !four || approximateTwo_;
        out_ << "if(e) { ";
        const auto words = packedOperand(rhs, "words");
        std::string lsb = std::to_string(target.lsb), n = std::to_string(width), skip = "0";
        if (bits) {
            const auto& index = ops[1 + slot.dims.size()];
            out_ << "auto pos=position4(" << value(index) << "," << type(index).width << ","
                 << sir::isSigned(type(index)) << "); if(pos) { auto at=inside(*pos," << from << ","
                 << slot.type.width << "," << target.lsb << "," << target.width << "); if(at) { ";
            lsb = "at->lo";
            n = "at->n";
            skip = "at->skip";
        }
        out_ << "uint64_t part[" << most * 2 << "]; packed_load(part," << words << ",2," << skip
             << "," << n << ",true," << two << "); ";
        if (!four) out_ << "for (unsigned i=0;i<" << most << ";++i) part[i]=part[2*i]; ";
        if (levelMarks_ && nba)
            out_ << "level_nba(batch," << id << ",*e," << lsb << "," << n << ",part,wordsFor(" << n
                 << ")*" << (four ? 2 : 1) << "); ";
        else
            out_ << "f.kernel->" << (nba ? "schedule_nba(ctx,f.process," : "write(ctx,") << id
                 << ",*e," << lsb << "," << n << ",part" << (nba ? ",0" : "")
                 << "); if(f.kernel->ending(ctx)) " << (inPart_ ? "return;" : leave("KIRIMA_STOP"));
        out_ << (bits ? " } }" : "") << " } }\n";
    }
    // Opens a scope with `e`, the element that the indices select, if any.
    void findElement(std::span<const Operand> ops, const auto& dims) {
        out_ << "  { std::optional<uint32_t> e=0; ";
        for (std::size_t i = 0; i < dims.size(); ++i) {
            const auto& index = ops[i + 1];
            const auto dim = dims[i];
            out_ << "e=element_at(e," << value(index) << "," << type(index).width << ","
                 << sir::isSigned(type(index)) << ",static_cast<int64_t>("
                 << static_cast<std::uint64_t>(dim.left) << "ULL),static_cast<int64_t>("
                 << static_cast<std::uint64_t>(dim.right) << "ULL)); ";
        }
    }
    bool indexedStorage(const sir::Instr& in, const sir::Slot& slot) {
        if (bounds_ || guard_ || !sir::isIntegral(slot.type)) return false;
        const auto& ops = in.operands;
        const auto& target = ops.front();
        const auto id = slots_[target.id];
        const auto width = target.width ? target.width : slot.type.width;
        const bool read = in.op == Op::LoadElem;
        const bool bits = in.op == Op::StoreBits || in.op == Op::NbaBits;
        const bool nba = in.op == Op::NbaElem || in.op == Op::NbaBits;
        const auto& rhs = ops.back();
        const bool wide = read ? !scalar(in.type) : !scalar(type(rhs));
        if (wide && read && (in.type.width != width || (!wide_ && packedReads_.empty())))
            return false;
        if (!wide && !bits && width > 64) return false;
        for (std::size_t i = 0; i < slot.dims.size(); ++i)
            if (!scalar(type(ops[i + 1]))) return false;
        if (bits && !scalar(type(ops[1 + slot.dims.size()]))) return false;
        findElement(ops, slot.dims);
        if (wide) {
            indexedWide(in, slot, width, read, bits, nba);
            return true;
        }
        if (read) {
            const bool four = sir::isFourState(slot.type);
            out_ << "t[" << in.result.index() << "]=" << (fourResult(in.type) ? "" : "to2(")
                 << "e ? load("
                 << (levelMarks_
                         ? "level_words(batch," + std::to_string(four) + "," + std::to_string(id) +
                               ",*e*uint64_t{" + std::to_string(elementWords(slot)) + "})"
                         : "ctx,f," + std::to_string(id) + ",*e")
                 << "," << target.lsb << "," << width << "," << (four ? 2 : 1) << "," << four
                 << ") : allX(" << in.type.width << ")" << (fourResult(in.type) ? "" : ")")
                 << "; }\n";
            return true;
        }
        out_ << "if(e) { W4 v=" << value(rhs) << "; ";
        std::string offset = std::to_string(target.lsb), span = std::to_string(target.width);
        if (bits) {
            const auto& index = ops[1 + slot.dims.size()];
            out_ << "auto pos=position4(" << value(index) << "," << type(index).width << ","
                 << sir::isSigned(type(index)) << "); if(pos) { auto at=inside(*pos,"
                 << type(rhs).width << "," << slot.type.width << "," << target.lsb << ","
                 << target.width
                 << "); if(at) { v={(v.a>>at->skip)&mask(at->n),"
                    "(v.b>>at->skip)&mask(at->n)}; ";
            offset = "at->lo";
            span = "at->n";
        }
        if (!sir::isFourState(slot.type) || approximateTwo_) out_ << "v=to2(v); ";
        if (levelMarks_ && in.op == Op::StoreBits && levelTarget(target)) {
            levelStore(target, offset, span, "v");
            out_ << " } } } }\n";
            return true;
        }
        if (levelMarks_ && nba) {
            if (!bits) span = std::to_string(width);
            out_ << "level_nba(batch," << id << ",*e," << offset << "," << span << ",v);";
        } else {
            out_ << "const uint64_t words[]={v.a,v.b}; f.kernel->"
                 << (nba ? "schedule_nba(ctx,f.process," : "write(ctx,") << id << ",*e," << offset
                 << "," << span << ",words" << (nba ? ",0" : "") << "); "
                 << "if(f.kernel->ending(ctx)) " << (inPart_ ? "return;" : leave("KIRIMA_STOP"));
        }
        out_ << (bits ? " } }" : "") << " } }\n";
        return true;
    }

    bool storage(const sir::Instr& in) {
        const auto& target = in.operands[0];
        if (target.kind != Operand::Kind::Slot) return false;
        const auto& slot = d_.slot(target.asSlot());
        const auto width = target.width ? target.width : slot.type.width;
        if (!sir::isIntegral(slot.type)) return false;
        if (levelMarks_ && in.op == Op::Store && levelTarget(target)) {
            levelStore(target, std::to_string(target.lsb), std::to_string(width),
                       value(in.operands.back()), lowBits(width) << target.lsb);
            return true;
        }
        if (fusedWords_ && !levelMarks_) {
            const auto index = fusedWords_->at(target.id);
            if (in.op == Op::Load) {
                const auto plane = sir::isFourState(slot.type) ? '1' : '0';
                loadField(in.result.index(), target, 0, target.lsb, width, !fourResult(in.type),
                          "batch.domains[" + std::string(1, plane) + "]+batch.offsets[" +
                              std::to_string(index) + "]");
            } else {
                out_ << "  fused_store<" << width << ',' << sir::isFourState(slot.type) << ','
                     << approximateTwo_ << ">(batch," << index << ',' << fusedMember_ << ','
                     << value(in.operands.back()) << ");\n";
            }
            return true;
        }
        if (in.op == Op::StoreBits || in.op == Op::NbaBits) return indexedStorage(in, slot);
        const auto elem = element(in, slot);
        if (!elem) return indexedStorage(in, slot);
        const std::string where = std::to_string(slots_[target.id]) + "," + std::to_string(*elem);
        if (in.op == Op::Load || in.op == Op::LoadElem) {
            const std::string words =
                levelMarks_
                    ? "level_words(batch," + std::to_string(sir::isFourState(slot.type)) + "," +
                          std::to_string(slots_[target.id]) + "," +
                          std::to_string(std::uint64_t{*elem} * elementWords(slot)) + ")"
                    : (integerLocals_ ? "k" : "f.kernel") + ("->slot_words(ctx," + where) + ")";
            const std::string source =
                levelMarks_ ? words : (integerLocals_ ? "ctx,k," : "ctx,f,") + where;
            if (width <= 64) {
                if (countedSlot_ == target.asSlot()) {
                    out_ << "  if constexpr (Mode != 0) t[" << in.result.index() << "] = "
                         << (fourResult(in.type) ? "counter->value" : "to2(counter->value)")
                         << "; else ";
                }
                loadField(in.result.index(), target, *elem, target.lsb, width, !fourResult(in.type),
                          source);
            } else {
                if (wide_) {
                    if (in.type.width != width) return false;
                    const bool four = sir::isFourState(slot.type);
                    if (guard_ && four)
                        for (std::uint32_t bit = 0; bit < width; bit += 64)
                            guard_->push_back(
                                sir::physicalRange(d_, {target.asSlot(), *elem, 1, target.lsb + bit,
                                                        std::min<std::uint32_t>(64, width - bit)}));
                    out_ << "  packed_load(" << wideTemp(in.result.index()) << "," << words << ","
                         << (four ? 2 : 1) << "," << target.lsb << "," << width << ","
                         << (four && !guard_) << "," << !fourResult(in.type) << ");\n";
                    return true;
                }
                if (packedReads_.empty() || scalar(in.type)) return false;
                // Capture at the load, before an intervening store or NBA.
                const auto& fields = packedReads_[in.result.index()];
                if (fields.empty()) return true;
                std::string data = source;
                if (fields.size() > 1) {
                    // Projected locals must stay in scope for their consumers.
                    // Other bodies can branch past the load, so keep a block.
                    if (integerLocals_) {
                        data = "words" + std::to_string(in.result.index());
                        out_ << "  const auto* " << data << " = " << words << ";\n";
                    } else {
                        data = "words";
                        out_ << "  { const auto* words = " << words << ";\n";
                    }
                }
                for (const auto& projection : fields)
                    loadField(projection.dest, target, *elem, target.lsb + projection.lsb,
                              projection.width, projection.two || !fourResult(in.type), data);
                if (fields.size() > 1 && !integerLocals_) out_ << "  }\n";
            }
            return true;
        }
        const bool nba = in.op == Op::Nba || in.op == Op::NbaElem;
        const auto kernel = integerLocals_ ? "k" : "f.kernel";
        const auto checkEnd = std::string("if (") + kernel + "->ending(ctx)) " +
                              (inPart_ ? "return;" : leave("KIRIMA_STOP"));
        const auto& rhs = in.operands.back();
        if (width > 64) {
            if ((rhs.kind == Operand::Kind::Temp && !wide_) || type(rhs).width != width)
                return false;
            out_ << "  { ";
            auto words = packedOperand(rhs, "source");
            if (!sir::isFourState(slot.type)) {
                const auto n = (std::size_t{width} + 63) / 64;
                out_ << "uint64_t known[" << n << "]; for (unsigned i=0;i<" << n
                     << ";++i) known[i]=" << words << "[2*i]&~" << words << "[2*i+1]; ";
                words = "known";
            }
            if (levelMarks_ && nba) {
                out_ << "level_nba(batch," << where << "," << target.lsb << "," << width << ","
                     << words << ","
                     << (std::size_t{width} + 63) / 64 * (sir::isFourState(slot.type) ? 2 : 1)
                     << "); }\n";
                return true;
            }
            out_ << "f.kernel->" << (nba ? "schedule_nba(ctx,f.process," : "write(ctx,") << where
                 << "," << target.lsb << "," << target.width << "," << words << (nba ? ",0" : "")
                 << "); " << checkEnd << " }\n";
            return true;
        }
        const auto word = value(rhs);
        if (levelMarks_ && nba) {
            out_ << "  level_nba(batch," << where << "," << target.lsb << "," << width << ","
                 << (sir::isFourState(slot.type) && !approximateTwo_ ? word : "to2(" + word + ")")
                 << ");\n";
            return true;
        }
        if (countedSlot_ == target.asSlot()) {
            out_ << "  if constexpr (Mode != 0) { if (!counter->store<Mode == 2," << approximateTwo_
                 << ">(ctx," << word << ")) return KIRIMA_ERROR; } else ";
        }
        out_ << "  { const W4 v=" << (sir::isFourState(slot.type) ? word : "to2(" + word + ")")
             << "; const uint64_t words[]={v.a,v.b}; ";
        const auto it = siteIndices_.find(&in);
        const bool witness = checkSites_ && it != siteIndices_.end();
        if (it != siteIndices_.end()) {
            // The site chooses an element of the binding at runtime. Sites
            // with the same slice and state can share a specialization.
            out_ << (witness ? "const bool skipped=" : "if (!") << "equal_site<" << target.lsb
                 << ',' << width << ',' << sir::isFourState(slot.type) << ',' << approximateTwo_
                 << ">(binding," << it->second << ",v)"
                 << (witness ? "; const int receipt=" : ") ");
        }
        out_ << kernel << "->" << (nba ? "schedule_nba(ctx,f.process," : "write(ctx,") << where
             << "," << target.lsb << "," << target.width << ",words" << (nba ? ",0" : "") << ")";
        if (witness)
            out_ << "; if (binding && int(skipped) != receipt) "
                 << (inPart_ ? "{result=KIRIMA_ERROR; return;}" : "return KIRIMA_ERROR;");
        out_ << "; " << checkEnd << " }\n";
        return true;
    }
    std::string knownExpression(const sir::Instr& in) const {
        // A two-state destination alone does not justify integer arithmetic:
        // both inputs must have no X/Z before the operation.
        std::string_view op;
        switch (in.op) {
            case Op::Add: op = "+"; break;
            case Op::Sub: op = "-"; break;
            case Op::Mul: op = "*"; break;
            case Op::And: op = "&"; break;
            case Op::Or: op = "|"; break;
            case Op::Xor: op = "^"; break;
            default: return {};
        }
        const auto known = [&](const Operand& o) {
            if (guard_ || approximateTwo_) return true;
            if (o.kind == Operand::Kind::Temp) return known_[o.id] || folded_.contains(o.id);
            const auto& c = d_.constant(o.asConst());
            return std::ranges::all_of(c.bWords, [](auto w) { return w == 0; });
        };
        if (!std::ranges::all_of(in.operands, known)) return {};
        const auto word = [&](const Operand& o) {
            // In C++, two uint16_t operands can promote to signed int.
            if (integerLocals_ && o.kind == Operand::Kind::Temp && !folded_.contains(o.id))
                return "uint64_t{t" + std::to_string(readAlias_[o.id]) + "}";
            return value(o) + ".a";
        };
        return word(in.operands[0]) + " " + std::string(op) + " " + word(in.operands[1]);
    }
    std::string expression(const sir::Instr& in) const {
        const auto& ops = in.operands;
        const auto v = [&](std::size_t i) { return value(ops[i], sir::seeksConstant(in.op, i)); };
        const auto w = std::to_string(in.type.width);
        const auto inputWidth = std::to_string(type(ops[0]).width);
        const auto signedInput = sir::isSigned(type(ops[0])) ? "true" : "false";
        const auto two = [&](const std::string& name) {
            return name + "(" + v(0) + "," + v(1) + ")";
        };
        const auto arithmetic = [&](const std::string& name) {
            return name + "(" + v(0) + "," + v(1) + "," + w + ")";
        };
        const auto compare = [&](const std::string& name) {
            return name + "(" + v(0) + "," + v(1) + "," + inputWidth + "," + signedInput + ")";
        };
        switch (in.op) {
            case Op::Add: return arithmetic("add4");
            case Op::Sub: return arithmetic("sub4");
            case Op::Mul: return arithmetic("mul4");
            case Op::Div: return compare("div4");
            case Op::Mod: return compare("mod4");
            case Op::Gt: return compare("gt4");
            case Op::Ge: return compare("ge4");
            case Op::Lt: return compare("lt4");
            case Op::Le: return compare("le4");
            case Op::Eq: return two("eq4");
            case Op::Ne: return two("ne4");
            case Op::Ceq: return two("ceq4");
            case Op::Cne: return two("cne4");
            case Op::Weq: return two("weq4");
            case Op::Wne: return two("wne4");
            case Op::MatchMask:
                return "caseMatch4(" + v(0) + "," + v(1) + (ignoresX(in) ? ",true)" : ",false)");
            case Op::And: return two("and4");
            case Op::Or: return two("or4");
            case Op::Xor: return two("xor4");
            case Op::Xnor: return arithmetic("xnor4");
            case Op::Shl: return arithmetic("shl4");
            case Op::Shr: return arithmetic("shr4");
            case Op::Ashr: return compare("ashr4");
            case Op::Lor: return two("lor4");
            case Op::Land: return two("land4");
            case Op::Neg: return "neg4(" + v(0) + "," + w + ")";
            case Op::Not: return "not4(" + v(0) + "," + w + ")";
            case Op::Lnot: return "lnot4(" + v(0) + ")";
            case Op::Rand: return "redAnd4(" + v(0) + "," + inputWidth + ")";
            case Op::Rnand: return "redNand4(" + v(0) + "," + inputWidth + ")";
            case Op::Ror: return "redOr4(" + v(0) + ")";
            case Op::Rnor: return "redNor4(" + v(0) + ")";
            case Op::Rxor: return "redXor4(" + v(0) + ")";
            case Op::Rxnor: return "redXnor4(" + v(0) + ")";
            case Op::Truth: return "truth4(" + v(0) + ")";
            case Op::Sext: return "sext4(" + v(0) + "," + inputWidth + "," + w + ")";
            case Op::Trunc: return "trunc4(" + v(0) + "," + w + ")";
            case Op::Zext:
            case Op::To2:
            case Op::To4: return v(0);
            case Op::Select: return "select4(" + v(0) + "," + v(1) + "," + v(2) + "," + w + ")";
            case Op::Concat: {
                std::ostringstream result;
                for (std::size_t i = 0; i < ops.size(); ++i)
                    result << "concat4(";
                result << "W4{0,0}";
                for (const auto& op : ops)
                    result << ',' << value(op) << ',' << type(op).width << ')';
                return result.str();
            }
            case Op::Repl:
                return "repl4(" + v(1) + "," + std::to_string(type(ops[1]).width) + "," + v(0) +
                       ".a)";
            case Op::Partsel:
            case Op::Bitsel:
            case Op::IdxPartsel:
                if (bounds_) return {};
                return "select_bits(" + v(0) + "," + inputWidth + "," + v(1) + "," +
                       std::to_string(type(ops[1]).width) + "," +
                       (sir::isSigned(type(ops[1])) ? "true" : "false") + "," + w + ")";
            default: return {};
        }
    }
    bool closedOverKnownInputs(const sir::Instr& in) const {
        for (const auto& o : in.operands)
            if (o.kind == Operand::Kind::Const &&
                std::ranges::any_of(d_.constant(o.asConst()).bWords,
                                    [](auto word) { return word != 0; }))
                return false;
        if (in.op == Op::Div || in.op == Op::Mod) {
            const auto& divisor = in.operands[1];
            return divisor.kind == Operand::Kind::Const &&
                   std::ranges::any_of(d_.constant(divisor.asConst()).aWords,
                                       [](auto word) { return word != 0; });
        }
        if (in.op == Op::Bitsel || in.op == Op::IdxPartsel || in.op == Op::Partsel) {
            const auto& selector = in.operands[1];
            if (selector.kind != Operand::Kind::Const) return false;
            const auto pos = sir::constantIndex(d_.constant(selector.asConst()));
            const auto width = type(in.operands[0]).width;
            return pos && *pos >= 0 && in.type.width <= width && *pos <= width - in.type.width;
        }
        return true;
    }
    void emitProbeFailure() {
        if (fusedWords_)
            out_ << "{reinterpret_cast<kirima_code_coverage_batch_v1*>(&batch)->failed=1;"
                    "return;}";
        else
            out_ << (inPart_ ? "{result=KIRIMA_ERROR;return;}" : "return KIRIMA_ERROR;");
        out_ << "\n";
    }
    void emitExpressionHit(const sir::Instr& in) {
        const auto& args = in.operands;
        out_ << "  { const auto* coverage = ";
        if (fusedWords_)
            out_ << "reinterpret_cast<const kirima_code_coverage_api_v2*>("
                    "reinterpret_cast<kirima_code_coverage_batch_v1*>(&batch)->coverage)";
        else
            out_ << "static_cast<const kirima_code_coverage_api_v2*>(f.kernel->query_service("
                    "KIRIMA_SERVICE_CODE_COVERAGE,KIRIMA_CODE_COVERAGE_EXPR_VERSION))";
        out_ << ";\n    uint64_t states[" << (args.size() - 1 + 31) / 32 << "]{};\n";
        for (std::size_t i = 0; i < args.size() - 1; ++i) {
            out_ << "    { const W4 term = " << value(args[i + 1]) << "; states[" << i / 32
                 << "] |= (term.b ? 2ULL : (term.a & 1ULL)) << " << 2 * (i % 32) << "; }\n";
        }
        out_ << "    if (coverage->expr(ctx," << d_.constant(args.front().asConst()).aWords.front()
             << "u,states) != KIRIMA_DONE) ";
        emitProbeFailure();
        out_ << "  }\n";
    }
    // The verifier has already resolved each target to a measured row.
    // Read the existing truth value once, including its unknown plane.
    void emitHit(const sir::Instr& in) {
        const auto& args = in.operands;
        out_ << "  { const auto* coverage = ";
        if (fusedWords_)
            out_ << "reinterpret_cast<kirima_code_coverage_batch_v1*>(&batch)->coverage";
        else
            out_ << "static_cast<const kirima_code_coverage_api_v1*>(f.kernel->query_service("
                    "KIRIMA_SERVICE_CODE_COVERAGE,KIRIMA_CODE_COVERAGE_VERSION))";
        out_ << ";\n";
        if (args.size() == 3) out_ << "    const W4 pred = " << value(args[2]) << ";\n";
        const auto emitIndex = [&](std::size_t i) {
            out_ << "    if (";
            if (args.size() == 3)
                out_ << (i == 0 ? "(pred.b || pred.a) && " : "(pred.b || !pred.a) && ");
            out_ << "coverage->hit(ctx," << d_.constant(args[i].asConst()).aWords.front()
                 << "u) != KIRIMA_DONE) ";
            emitProbeFailure();
        };
        emitIndex(0);
        if (args.size() == 3) emitIndex(1);
        out_ << "  }\n";
    }
    // The place of a local. Only a function keeps a local above 64 bits.
    void countShared() {
        if (shared_) out_ << "  shared.steps+=n;\n";
    }
    std::string local(std::uint32_t id) const {
        if (!offsets_.empty()) {
            const auto place = "locals[" + std::to_string(offsets_[id]) + "]";
            return scalar(frame_[id].type) ? place : "(&" + place + ".a)";
        }
        return scalar(frame_[id].type) ? "locals[" + std::to_string(id) + "]"
                                       : "l" + std::to_string(id);
    }
    void copyWords(std::string_view to, std::string_view from, sir::Type t) {
        out_ << "for (unsigned i=0;i<" << planeWords(t) << ";++i) " << to << "[i]=" << from
             << "[i];";
    }
    bool loadLocal(const sir::Instr& in) {
        const auto id = in.operands[0].id;
        if (scalar(in.type)) {
            out_ << "  t[" << in.result.index() << "] = " << local(id) << ";\n";
        } else if (!wideNames_.contains(in.result.index())) {
            out_ << "  ";
            copyWords(wideTemp(in.result.index()), local(id), in.type);
            out_ << "\n";
        }
        return true;
    }
    bool storeLocal(const sir::Instr& in) {
        const auto id = in.operands[0].id;
        if (scalar(frame_[id].type)) {
            out_ << "  " << local(id) << " = " << value(in.operands[1]) << ";\n";
            return true;
        }
        if (type(in.operands[1]) != frame_[id].type) return false;
        out_ << "  { ";
        copyWords(local(id), packedOperand(in.operands[1], "source"), frame_[id].type);
        out_ << " }\n";
        return true;
    }
    // A part of a local at a place that may be known only at run time.
    bool localPart(const sir::Instr& in) {
        if (in.operands.size() != 3) return false;
        return partAt(in, 1, scalar(frame_[in.operands[0].id].type), local(in.operands[0].id));
    }
    bool partAt(const sir::Instr& in, std::size_t at, bool narrow, std::string_view to) {
        const auto& ops = in.operands;
        const auto& whole = frame_[ops[0].id].type;
        const auto& part = ops[at + 1];
        if (bounds_ || !scalar(type(ops[at])) || (narrow && !scalar(type(part)))) return false;
        const auto place = value(ops[at]) + "," + std::to_string(type(ops[at]).width) + "," +
                           std::to_string(sir::isSigned(type(ops[at])));
        const auto range = std::to_string(type(part).width) + "," + std::to_string(whole.width) +
                           "," + std::to_string(ops[0].lsb) + "," + std::to_string(ops[0].width);
        if (narrow) {
            out_ << "  put_bits(" << to << "," << place << "," << value(part) << "," << range
                 << ");\n";
            return true;
        }
        out_ << "  { ";
        std::string from = "part";
        if (scalar(type(part)))
            out_ << "const W4 v=" << value(part) << "; const uint64_t part[]={v.a,v.b}; ";
        else
            from = packedOperand(part, "part");
        out_ << "packed_put_bits(" << to << "," << place << "," << from << "," << range << "); }\n";
        return true;
    }
    // An element of an array in the frame that the VM shares.
    bool localElement(const sir::Instr& in) {
        const auto& ops = in.operands;
        const auto& row = frame_[ops[0].id];
        const auto n = row.dims.size();
        const bool bits = in.op == Op::StoreBits, read = in.op == Op::LoadElem;
        if (offsets_.empty() || bounds_ ||
            ops.size() != n + (read   ? 1
                               : bits ? 3
                                      : 2) ||
            (!bits && (ops[0].lsb || ops[0].width)))
            return false;
        for (std::size_t i = 1; i <= n; ++i)
            if (!scalar(type(ops[i]))) return false;
        const bool narrow = scalar(row.type);
        const auto cell = "locals[" + std::to_string(offsets_[ops[0].id]) + "+*e*size_t{" +
                          std::to_string(planeWords(row.type) / 2) + "}]";
        const auto place = narrow ? cell : "(&" + cell + ".a)";
        if ((read ? in.type : type(ops[n + 1])).width != row.type.width && !bits) return false;
        findElement(ops, row.dims);
        if (read) {
            const auto to = in.result.index();
            if (narrow) {
                out_ << "t[" << to << "]=e ? " << cell << " : "
                     << (fourResult(in.type) ? "allX(" + std::to_string(in.type.width) + ")"
                                             : "W4{}")
                     << "; }\n";
                return true;
            }
            out_ << "if(e) {";
            copyWords(wideTemp(to), place, in.type);
            out_ << "} else packed_unknown(" << wideTemp(to) << "," << in.type.width << ","
                 << !fourResult(in.type) << "); }\n";
            return true;
        }
        out_ << "if(e) {";
        if (bits) {
            if (!partAt(in, n + 1, narrow, place)) return false;
        } else if (narrow) {
            out_ << cell << "=" << value(ops[n + 1]) << ";";
        } else {
            copyWords(place, packedOperand(ops[n + 1], "source"), row.type);
        }
        out_ << "} }\n";
        return true;
    }
    // The process that a report belongs to. A function gets it from its caller.
    std::string member() const { return function_ ? "member" : std::to_string(process_.index()); }
    // The host queues it for this process (SCHEDULER_SPEC 15.3).
    bool emitViolation(const sir::Instr& in) {
        if (guard_ || (process_ == sir::kNone && !function_)) return false;
        reports_ = true;
        out_ << "  if (violation(ctx,f.kernel," << member() << "," << functions_.violations.at(&in)
             << ") != KIRIMA_DONE) ";
        if (levelMarks_)
            out_ << "return false;\n";
        else
            emitProbeFailure();
        return true;
    }
    // $countbits (20.9): the control bits name the values to count.
    bool countBits(const sir::Instr& in) {
        const auto& counted = in.operands[1];
        if (!sir::isIntegral(type(counted))) return false;
        unsigned fixed = 0;  // By value: 0, 1, z and x.
        std::string chosen;
        for (const auto& control : std::span(in.operands).subspan(2)) {
            if (const auto c = constantOf(control)) {
                fixed |= 1U << ((c->aWords.front() & 1U) |
                                (c->bWords.empty() ? 0 : c->bWords.front() & 1U) << 1U);
                continue;
            }
            const auto v = value(control, true);
            chosen.append("|1U<<((").append(v).append(".a&1U)|(").append(v).append(".b&1U)<<1U)");
        }
        const auto width = type(counted).width;
        out_ << "  { const unsigned which=" << fixed << "U" << chosen << "; ";
        const auto words =
            scalar(type(counted)) ? std::string{"words"} : packedOperand(counted, "words");
        if (scalar(type(counted)))
            out_ << "const W4 v=" << value(counted) << "; const uint64_t words[]={v.a,v.b}; ";
        out_ << "t[" << in.result.index() << "]={packed_count(" << words << "," << width
             << ",which),0}; }\n";
        return true;
    }
    bool instruction(const sir::Instr& in) {
        if (in.op == Op::CodeExpr) {
            emitExpressionHit(in);
            return true;
        }
        if (in.op == Op::CodeHit) {
            emitHit(in);
            return true;
        }
        if (in.op == Op::ReportDefer) return emitViolation(in);
        if (in.op == Op::Call) return emitCall(in);
        if (sir::countsBits(in)) return countBits(in);
        if (in.result != sir::kNone && (readAlias_[in.result.index()] != in.result.index() ||
                                        folded_.contains(in.result.index())))
            return true;
        if (guard_ && !closedOverKnownInputs(in)) return false;
        const bool branches = in.op == Op::Br || in.op == Op::BrIf;  // Their arguments can be wide.
        const auto wideOperand = [&](Operand::Kind kind) {
            return std::ranges::any_of(
                in.operands, [&](const auto& o) { return o.kind == kind && !scalar(type(o)); });
        };
        if (in.op == Op::Fload) return loadLocal(in);
        if (in.op == Op::Fstore) return storeLocal(in);
        if ((in.op == Op::StoreBits || in.op == Op::LoadElem || in.op == Op::StoreElem) &&
            in.operands.front().kind == Operand::Kind::Frame)
            return frame_[in.operands.front().id].dims.empty() ? localPart(in) : localElement(in);
        if (in.op == Op::Ret && function_) return emitReturn(in);
        if (!branches &&
            (wide_ || (wideOperand(Operand::Kind::Const) && !wideOperand(Operand::Kind::Temp)))) {
            if (wideOperand(Operand::Kind::Temp) || wideOperand(Operand::Kind::Const) ||
                (in.result != sir::kNone && !scalar(in.type))) {
                switch (in.op) {
                    case Op::Bitsel:
                    case Op::Partsel:
                    case Op::IdxPartsel: return wideSelect(in);
                    case Op::Load:
                    case Op::LoadElem:
                    case Op::Store:
                    case Op::StoreElem:
                    case Op::Nba:
                    case Op::NbaElem:
                    case Op::NbaBits:
                    case Op::StoreBits: return storage(in);
                    case Op::Add:
                    case Op::Sub:
                    case Op::Mul:
                    case Op::Div:
                    case Op::Mod:
                    case Op::Neg:
                    case Op::Shl:
                    case Op::Shr:
                    case Op::Ashr:
                    case Op::Lt:
                    case Op::Le:
                    case Op::Gt:
                    case Op::Ge:
                    case Op::Rand:
                    case Op::Rnand:
                    case Op::Ror:
                    case Op::Rnor:
                    case Op::Rxor:
                    case Op::Rxnor:
                    case Op::Truth:
                    case Op::Lnot:
                    case Op::Land:
                    case Op::Lor: return wideArithmetic(in);
                    default: return wideLogic(in) || wideMove(in);
                }
            }
        }
        if (!packedReads_.empty() &&
            (in.op == Op::Bitsel || in.op == Op::Partsel || in.op == Op::IdxPartsel) &&
            in.operands[0].kind == Operand::Kind::Temp && !scalar(type(in.operands[0])))
            return true;
        if (!branches && (wideOperand(Operand::Kind::Const) || wideOperand(Operand::Kind::Temp)))
            return false;
        if (checkpoints_ && (in.op == Op::Br || in.op == Op::BrIf))
            out_
                << (function_ ? "  if constexpr (Checks == 1)" : " ")
                << " { uint32_t taken; if (process->checkpoint(ctx,KIRIMA_TAKE_INTERRUPT,&taken)"
                   " != KIRIMA_PROCESS_OK) return KIRIMA_ERROR; if (taken) return KIRIMA_STOP; }\n";
        switch (in.op) {
            case Op::Udp: {
                const auto id = in.operands.front().id;
                if (!smallLevelUdp(d_.types[id])) return false;
                out_ << "  t[" << in.result.index() << "] = " << (approximateTwo_ ? "to2(" : "")
                     << "udp_value(udp" << id << "[";
                for (std::size_t i = 1; i < in.operands.size(); ++i) {
                    if (i > 1) out_ << " | ";
                    out_ << "(udp_digit(" << value(in.operands[i]) << ") << " << 2 * (i - 1) << ")";
                }
                out_ << "])" << (fourResult(in.type) ? "" : ")") << ";\n";
                return true;
            }
            case Op::CallTask: {
                if (!waiting_ || shared_) return false;
                const auto& sub = d_.subroutine(in.operands.front().asSubroutine());
                const auto target = in.operands.back().id;
                out_ << "  { ";
                if (!sub.params.empty()) {
                    out_ << "const W4 args[]={";
                    for (std::size_t i = 0; i < sub.params.size(); ++i) {
                        const auto& arg = in.operands[i + 1];
                        if (type(arg) != sub.params[i].type) return false;
                        out_ << value(arg) << ",";
                    }
                    out_ << "}; ";
                }
                out_ << "f.continuation=" << target + 1
                     << "; const auto* service="
                        "static_cast<const kirima_waiting_task_api_v1*>(f.kernel->query_service("
                        "KIRIMA_SERVICE_WAITING_TASK,KIRIMA_WAITING_TASK_VERSION)); "
                        "auto status=service->call(ctx,f.process,"
                     << emittingBlock_ << "," << (sub.params.empty() ? "nullptr" : "args") << ","
                     << sub.params.size()
                     << "); if(status!=KIRIMA_DONE) return status; f.continuation=0; goto b"
                     << target << "; }\n";
                return true;
            }
            case Op::WaitDelay: {
                const auto ticks = fixedTicks(d_, in.operands.front());
                if (!waiting_ || !ticks) return false;
                countShared();
                out_ << "  f.continuation=" << in.operands.back().id + 1
                     << "; f.kernel->wait_delay(ctx,f.process," << *ticks
                     << "ULL); return KIRIMA_WAITING;\n";
                return true;
            }
            case Op::WaitEvent: {
                if (!waiting_ || !singleSlotEvent(d_, in)) return false;
                const auto& item = in.operands.front();
                const char* edge = item.edge == sir::Edge::Pos    ? "KIRIMA_EDGE_POS"
                                   : item.edge == sir::Edge::Neg  ? "KIRIMA_EDGE_NEG"
                                   : item.edge == sir::Edge::Both ? "KIRIMA_EDGE_BOTH"
                                                                  : "KIRIMA_EDGE_ANY";
                countShared();
                out_ << "  { const kirima_wait_item item{{" << slots_[item.id] << "u,"
                     << item.firstElem << "u," << item.numElems << "u," << item.lsb << "u,"
                     << item.width << "u}," << edge
                     << ",nullptr,nullptr}; f.continuation=" << in.operands.back().id + 1
                     << "; f.kernel->wait_event(ctx,f.process,&item,1); return KIRIMA_WAITING; }\n";
                return true;
            }
            case Op::Ret:
                countShared();
                out_ << (levelMarks_ ? "  return true;\n" : "  return KIRIMA_DONE;\n");
                return true;
            case Op::Br: return jump(in, 0);
            case Op::BrIf:
                out_ << "  if ((" << value(in.operands[0]) << ".a & ~" << value(in.operands[0])
                     << ".b & 1u) != 0) ";
                if (!jump(in, 1)) return false;
                return jump(in, 2 + in.operands[1].count);
            case Op::Load:
            case Op::LoadElem:
            case Op::Store:
            case Op::StoreElem:
            case Op::Nba:
            case Op::NbaElem:
            case Op::StoreBits:
            case Op::NbaBits: return storage(in);
            default: break;
        }
        return scalarExpression(in);
    }

    bool emitCall(const sir::Instr& in) {
        const auto& fn = function(in);
        const auto& sub = d_.subroutines[fn.key->subroutine];
        const bool returns = sub.returnType.kind != sir::TypeKind::Void;
        if (!fn.steps || guard_ || in.type != sub.returnType ||
            returns != (in.result != sir::kNone))
            return false;
        calls_.push_back(&fn);
        if (fn.returnedInput) {
            const auto& input = in.operands[*fn.returnedInput + 1];
            if (type(input) != sub.returnType) return false;
            // The only remaining effects of this straight-line copy
            // are its probes, in the callee's original order.
            if (!d_.codeKinds.empty())
                for (const auto& op : sub.blocks.front().instrs)
                    if (op.op == Op::CodeHit) emitHit(op);
            out_ << "  t[" << in.result.index() << "] = " << value(input) << ";\n";
            return true;
        }
        reports_ = reports_ || fn.reports;
        out_ << "  { ";
        std::string args = "ctx,f";
        if (fn.reports) args += "," + member();
        if (returns)
            args += "," + (scalar(in.type) ? "t[" + std::to_string(in.result.index()) + "]"
                                           : wideTemp(in.result.index()));
        for (std::size_t i = 0; i < sub.params.size(); ++i) {
            const auto& param = sub.params[i];
            const auto& actual = in.operands[i + 1];
            if (param.dir != sir::Direction::Input) {
                if (actual.kind != Operand::Kind::Frame || frame_[actual.id].type != param.type)
                    return false;
                args += "," + local(actual.id);
                continue;
            }
            if (type(actual) != param.type) return false;
            if (scalar(param.type))
                args += "," + value(actual);
            else if (!fn.key->holds(i))
                args += "," + packedOperand(actual, "arg" + std::to_string(i));
        }
        out_ << "const auto status = " << fn.name << "<"
             << (levelMarks_ ? "0"
                 : function_ ? "Checks"
                 : shared_   ? "2"
                             : "1")
             << ">(" << args << "); if (status != KIRIMA_DONE) "
             << (inPart_ ? "{result=status; return;}" : leave("status")) << " }\n";
        return true;
    }

    // The end of a function: its value, and then its outputs (13.5.1).
    bool emitReturn(const sir::Instr& in) {
        const bool returns = function_->returnType.kind != sir::TypeKind::Void;
        if (in.operands.size() != (returns ? 1U : 0U)) return false;
        out_ << "  { ";
        if (returns) {
            const auto& from = in.operands[0];
            if (type(from) != function_->returnType) return false;
            if (scalar(function_->returnType))
                out_ << "result = " << value(from) << "; ";
            else
                copyWords("result", packedOperand(from, "source"), function_->returnType);
        }
        for (std::size_t i = 0; i < function_->params.size(); ++i) {
            const auto& param = function_->params[i];
            if (param.dir == sir::Direction::Input) continue;
            const auto to = "arg" + std::to_string(i), from = local(param.frameVar.index());
            if (scalar(param.type))
                out_ << to << " = " << from << "; ";
            else
                copyWords(to, from, param.type);
        }
        out_ << "return KIRIMA_DONE; }\n";
        return true;
    }

    bool scalarExpression(const sir::Instr& in) {
        if (in.result == sir::kNone || in.operands.empty() ||
            !std::ranges::all_of(compared(in), [](const auto& o) {
                return o.kind == Operand::Kind::Temp || o.kind == Operand::Kind::Const;
            }))
            return false;
        auto rhs = knownExpression(in);
        if (rhs.empty()) {
            rhs = expression(in);
            if (rhs.empty()) return false;
        } else if (!integerLocals_) {
            rhs = "W4{(" + rhs + ") & mask(" + std::to_string(in.type.width) + "),0}";
        }
        assignScalar(in.result.index(), rhs, !fourResult(in.type));
        return true;
    }
};

// Whether a function only reads a parameter.
bool readOnly(const sir::Subroutine& sub, const sir::Param& param) {
    return param.dir == sir::Direction::Input && param.frameVar != sir::kNone &&
           std::ranges::all_of(sub.blocks, [&](const auto& block) {
               return std::ranges::all_of(block.instrs, [&](const auto& in) {
                   return in.op == Op::Fload ||
                          std::ranges::none_of(in.operands, [&](const auto& arg) {
                              return arg.kind == Operand::Kind::Frame &&
                                     arg.id == param.frameVar.index();
                          });
               });
           });
}

// The function that a call runs, generated at its first use. While that goes
// on, a function has no steps, so that one that calls itself stays on the VM.
const FunctionCode& Body::function(const sir::Instr& call) {
    const auto id = call.operands.front().asSubroutine();
    const auto& sub = d_.subroutine(id);
    FunctionKey key{id.index(), {}};
    KnownValues constants;
    for (std::uint32_t i = 0; i < sub.params.size(); ++i) {
        const auto& param = sub.params[i];
        if (scalar(param.type) || !sir::isIntegral(param.type)) continue;
        const auto v = knownOperand(d_, call.operands[i + 1], folded_);
        if (!v || !v->words || v->type != param.type || !readOnly(sub, param)) continue;
        const auto number = static_cast<std::uint32_t>(v->words - d_.constants.data());
        key.constants.push_back({i, number, v->lsb});
        for (const auto& block : sub.blocks)
            for (const auto& in : block.instrs)
                if (in.op == Op::Fload && in.operands[0].id == param.frameVar.index())
                    constants.emplace(in.result.index(), *v);
    }
    const auto [it, inserted] = functions_.entries.try_emplace(std::move(key));
    auto& fn = it->second;
    if (!inserted) return fn;
    fn.key = &it->first;
    auto name = "fn" + std::to_string(functions_.entries.size() - 1);
    if (d_.foreignReflection) return fn;
    if (auto input = sir::returnedScalarInput(sub, true)) {
        fn.returnedInput = input;
        fn.steps = sub.blocks.front().instrs.size();
    } else if (functions_.allowDefinitions) {
        // Value facts in the caller do not describe the callee's temporaries.
        const std::vector<bool> unknown(sub.numTemps);
        Body callee(d_, sub, slots_, bounds_, unknown, nullptr, approximateTwo_, functions_,
                    std::move(constants));
        fn = callee.emitFunction(it->first, sub, std::move(name));
        fn.key = &it->first;
        if (fn.steps) functions_.order.push_back(&fn);
    }
    return fn;
}

// A function without static variables that neither waits nor reaches a signal
// or the frame of another activation (CODEGEN_SPEC, functions).
FunctionCode Body::emitFunction(const FunctionKey& key, const sir::Subroutine& sub,
                                std::string name) {
    constexpr std::size_t mostInstructions = 16 * partSize;
    const auto integral = [](sir::Type t) { return sir::isIntegral(t) && t.width; };
    if ((sub.kind != sir::SubroutineKind::Function && sub.kind != sir::SubroutineKind::Task) ||
        !sub.automatic || sub.mayWait || sub.classRole != sir::ClassRole::None ||
        sub.frameOf.kind != sir::Owner::Kind::None || !sub.activation.scopes.empty() ||
        !sub.activation.extents.empty() || sub.activation.inheritCaptures ||
        (sub.returnType.kind != sir::TypeKind::Void && !integral(sub.returnType)) ||
        sub.params.size() > partSize || types_.size() > mostInstructions || blocks_.empty() ||
        !std::ranges::all_of(sub.frame, [&](const auto& field) {
            return field.home == sir::FrameHome::Ordinary && !field.defaultInit &&
                   field.dims.empty() && integral(field.type) &&
                   field.captureSource == sir::kNone && field.activationScope == sir::kNone;
        }))
        return {};
    function_ = &sub;
    FunctionCode code{.name = std::move(name), .branches = blocks_.size() > 1};
    const auto loops = functionLoops(d_, sub, folded_);
    if (!loops || !acyclic(loops)) return {};
    // Count the original instructions, including the input loads and returns,
    // toward --max-steps.
    std::size_t size = 0;
    for (std::size_t b = 0; b < blocks_.size(); ++b) {
        std::uint64_t cost = blocks_[b].instrs.size();
        size += cost;
        for (const auto& in : blocks_[b].instrs) {
            if (std::ranges::contains(in.operands, Operand::Kind::Slot, &Operand::kind)) return {};
            code.reports = code.reports || in.op == Op::ReportDefer;
            if (in.op != Op::Call) continue;
            const auto& callee = function(in);
            if (!callee.steps) return {};
            cost += callee.steps;
            code.branches = code.branches || callee.branches;
            code.reports = code.reports || callee.reports;
        }
        code.steps += cost * (std::uint64_t{1} + loops->extraVisits[b]);
        if (size > mostInstructions || code.steps > mostSteps) return {};
    }

    std::vector<std::optional<std::size_t>> parameter(frame_.size());
    std::ostringstream args;
    if (code.reports) args << ",uint32_t member";
    if (sub.returnType.kind != sir::TypeKind::Void)
        args << (scalar(sub.returnType) ? ",W4& result" : ",uint64_t* result");
    for (std::size_t i = 0; i < sub.params.size(); ++i) {
        const auto& p = sub.params[i];
        const bool input = p.dir == sir::Direction::Input;
        if ((!input && p.dir != sir::Direction::Output && p.dir != sir::Direction::Inout) ||
            p.frameVar == sir::kNone || frame_[p.frameVar.index()].type != p.type ||
            parameter[p.frameVar.index()])
            return {};
        parameter[p.frameVar.index()] = i;
        if (key.holds(i)) continue;
        args << (scalar(p.type) ? input ? ",W4 arg" : ",W4& arg"
                 : input        ? ",const uint64_t* arg"
                                : ",uint64_t* arg")
             << i;
        if (scalar(p.type) || !readOnly(sub, p)) continue;
        for (const auto& block : blocks_)
            for (const auto& in : block.instrs)
                if (in.op == Op::Fload && in.operands[0].id == p.frameVar.index())
                    wideNames_.emplace(in.result.index(), "arg" + std::to_string(i));
    }
    if (!planWideStorage()) return {};
    out_ << "template<unsigned Checks> " << (size > partSize ? "[[gnu::noinline]] " : "")
         << "static kirima_status " << code.name
         << "([[maybe_unused]] kirima_context* ctx,"
            "[[maybe_unused]] kirima_model_activation& f"
         << args.view() << ") {\n";
    if (wideWords_) out_ << "  uint64_t w[" << wideWords_ << "];\n";
    if (!frame_.empty()) out_ << "  [[maybe_unused]] W4 locals[" << frame_.size() << "];\n";
    std::size_t words = wideWords_;
    for (std::uint32_t i = 0; i < frame_.size(); ++i) {
        // A local begins with the default of its type (SIR_SPEC 3.2).
        const auto t = frame_[i].type;
        const auto& p = parameter[i];
        const bool passed = p && sub.params[*p].dir != sir::Direction::Output;
        const auto arg = p ? "arg" + std::to_string(*p) : "";
        if (scalar(t)) {
            out_ << "  " << local(i) << " = "
                 << (passed          ? arg
                     : fourResult(t) ? "allX(" + std::to_string(t.width) + ")"
                                     : "W4{}")
                 << ";\n";
            continue;
        }
        if (p && readOnly(sub, sub.params[*p])) continue;
        words += planeWords(t);
        if (words > mostWideWords) return {};
        out_ << "  uint64_t " << local(i) << "[" << planeWords(t) << "]; ";
        if (passed)
            copyWords(local(i), arg, t);
        else
            out_ << "packed_unknown(" << local(i) << "," << t.width << "," << !fourResult(t)
                 << ");";
        out_ << "\n";
    }
    checkpoints_ = blocks_.size() > 1;
    if (checkpoints_) emitProcessService();
    if (!types_.empty()) out_ << "  [[maybe_unused]] W4 t[" << types_.size() << "];\n";
    planRepeatedReads();
    for (std::size_t b = 0; b < blocks_.size(); ++b) {
        if (blocks_.size() > 1) out_ << "b" << b << ":;\n";
        // A body that is shared with the VM counts what its functions run.
        out_
            << "  if constexpr (Checks == 2) reinterpret_cast<kirima_shared_activation&>(f).steps+="
            << ownSteps(blocks_[b]) << ";\n";
        for (const auto& in : blocks_[b].instrs)
            if (!instruction(in)) return {};
    }
    out_ << "}\n";
    code.source = out_.str();
    code.calls = std::move(calls_);
    return code;
}

std::string emitFusion(const sir::Design& d, std::vector<analysis::IslandMember> members,
                       const std::vector<std::uint32_t>& slots,
                       const std::vector<std::vector<bool>>& known, bool knownOnly,
                       bool checkBounds, bool approximateTwo, bool checkFusion,
                       FunctionTable& functions) {
    // Reuse the kernel's bounded combinational group. Leave all other bodies
    // in the original module, including these members' ordinary entries.
    if (members.size() < 2 || members.size() > 64) return {};
    std::ranges::sort(members, {}, [](const auto& m) { return std::pair{m.level, m.process}; });
    std::vector<sir::ProcessId> outputs(d.slots.size(), sir::kNone);
    std::set<sir::SlotId> used;
    bool covered = false;
    for (const auto& m : members) {
        const auto& proc = d.process(m.process);
        if ((proc.kind != sir::ProcessKind::Comb && proc.kind != sir::ProcessKind::CombAt) ||
            !proc.frame.empty() || proc.writes.size() != 1 || proc.blocks.size() != 1)
            return {};
        const auto output = proc.writes.front().slot;
        if (outputs[output.index()] != sir::kNone) return {};
        outputs[output.index()] = m.process;
        std::size_t size = 0;
        for (const auto& in : proc.blocks.front().instrs) {
            if (in.op == Op::CodeHit || in.op == Op::CodeExpr) {
                covered = true;
                continue;
            }
            if (++size > partSize) return {};
            if (in.op == Op::Ret) continue;
            if (in.op != Op::Load && in.op != Op::Store) {
                if (in.result == sir::kNone ||
                    !std::ranges::all_of(in.operands, [](const auto& arg) {
                        return arg.kind == Operand::Kind::Const || arg.kind == Operand::Kind::Temp;
                    }))
                    return {};
                continue;
            }
            const auto& arg = in.operands.front();
            const auto id = arg.asSlot();
            const auto& slot = d.slot(id);
            if (!scalar(slot.type) || !slot.dims.empty() || slot.viewOf != sir::kNone ||
                arg.firstElem != 0 || arg.numElems > 1)
                return {};
            if (in.op == Op::Store && (id != output || slot.kind != sir::SlotKind::Var || arg.lsb ||
                                       (arg.width && arg.width != slot.type.width)))
                return {};
            used.insert(id);
        }
    }
    for (std::uint32_t p = 0; p < d.processes.size(); ++p)
        for (const auto& write : d.processes[p].writes) {
            const auto owner = outputs[write.slot.index()];
            if (owner != sir::kNone && owner != sir::ProcessId{p}) return {};
        }
    std::ostringstream out;
    std::vector<std::uint32_t> wordIndices(d.slots.size(), UINT32_MAX);
    std::uint32_t index = 0;
    out << "constexpr kirima_fusion_slot fused_slots[]={\n";
    for (const auto id : used) {
        wordIndices[id.index()] = index++;
        const auto type = d.slot(id).type;
        out << '{' << slots[id.index()] << ',' << type.width << ','
            << (sir::isFourState(type) ? 2 : 1) << "},\n";
    }
    out << "};\nconstexpr uint32_t fused_members[]={";
    for (const auto& m : members)
        out << m.process.index() << ',';
    out << "};\n";
    out << R"(
template<unsigned Width, bool Four, bool Approximate>
void fused_store(kirima_fusion_batch& batch, unsigned slot, unsigned member, W4 value) {
    const auto a = (Four && !Approximate ? value.a : to2(value).a) & mask(Width);
    const auto b = Four && !Approximate ? value.b & mask(Width) : 0;
    auto* words = batch.domains[Four] + batch.offsets[slot];
    const auto changed = (a ^ words[0]) | (Four ? b ^ words[1] : 0);
)";
    if (checkFusion) {
        out << R"(    if (auto* trace = batch.trace) {
        if (trace->count < trace->capacity) {
            trace->records[trace->count++] = {member, fused_slots[slot].slot,
                words[0], Four ? words[1] : 0, a, b};
        } else {
            trace->count = trace->capacity + 1;
        }
    }
)";
    }
    out << R"(    ++batch.writes;
    if (!changed) return;
    ++batch.changes;
    words[0] = a;
    if constexpr (Four) words[1] = b;
    const auto& step = batch.steps[member];
    batch.ready |= step.consumers;
    for (uint32_t i=0; i<step.partial_count; ++i)
        if (changed & step.partial[i].bits) batch.ready |= step.partial[i].members;
}
)";
    for (std::uint32_t i = 0; i < members.size(); ++i) {
        const auto id = members[i].process;
        std::vector<sir::SlotRange> guard;
        Body generator(d, d.process(id), slots, checkBounds, known[id.index()],
                       knownOnly ? &guard : nullptr, approximateTwo, functions);
        const auto body = generator.emitFused(i, wordIndices, covered);
        if (body.empty()) return {};
        out << body;
    }
    out << "void fused_evaluate(kirima_context*" << (covered ? " ctx" : "")
        << ", kirima_fusion_batch* raw) {\n"
           "    auto& batch = *raw;\n"
           "    const auto* interrupt = batch.interrupt;\n";
    for (std::uint32_t i = 0; i < members.size(); ++i) {
        const auto bit = std::uint64_t{1} << i;
        out << "    if (batch.ready & " << bit << "ULL) {\n"
            << "        fused_member" << i << "(" << (covered ? "ctx," : "") << "batch);\n";
        if (covered)
            out << "        if (reinterpret_cast<kirima_code_coverage_batch_v1*>(&batch)->failed) "
                   "return;\n";
        out << "        batch.visited |= " << bit << "ULL;\n"
            << "        if (interrupt && *interrupt) return;\n"
               "    }\n";
    }
    out << "}\n";
    return out.str();
}

// kirima_level_kind: the order in which one level runs its functions.
enum class LevelKind : std::uint8_t { Plain, Clocked, Cyclic };

bool clockedMember(const sir::Process& p) {
    return p.kind == sir::ProcessKind::Ff || p.kind == sir::ProcessKind::FfPlain;
}

// Whether a member may enter a level function (CODEGEN_SPEC, level functions
// in a static island). The body generator rejects a loop and any instruction
// that it cannot translate.
bool levelMember(const sir::Design& d, const sir::Process& p,
                 std::span<const sir::Trigger> triggers) {
    const bool clocked = clockedMember(p);
    if ((!clocked && p.kind != sir::ProcessKind::Cont && p.kind != sir::ProcessKind::Comb &&
         p.kind != sir::ProcessKind::CombAt) ||
        triggers.empty())
        return false;
    for (const auto& trigger : triggers) {
        // The marks of a level function compare stored bits, not what a part
        // of two states reads.
        if ((trigger.edge != sir::Edge::Any) != clocked || trigger.guard != sir::kNone ||
            trigger.watch != sir::kNone || trigger.twoState)
            return false;
        // A procedural member does not wait while it runs, so that its own
        // stores do not wake it. A continuous assignment has no such rule.
        if (p.kind != sir::ProcessKind::Cont) continue;
        const auto wait = sir::physicalRange(d, trigger.range);
        for (const auto& write : p.writes) {
            const auto range = sir::physicalRange(d, write);
            if (range.slot == wait.slot && sir::overlaps(d.slot(wait.slot), range, wait))
                return false;
        }
    }
    // The tier check copies what a member reads.
    constexpr std::uint64_t kMostWords = 4096;
    std::size_t size = 0;
    for (const auto& block : p.blocks) {
        if (!std::ranges::all_of(block.params,
                                 [](const auto& q) { return sir::isIntegral(q.type); }))
            return false;
        for (const auto& in : block.instrs) {
            if (++size > 16 * partSize) return false;
            if (in.op == Op::Ret || in.op == Op::Br || in.op == Op::BrIf) continue;
            // The function holds the locals itself, and the body generator
            // decides about calls and reports.
            if (in.op == Op::Fload || in.op == Op::Fstore || in.op == Op::Call ||
                in.op == Op::ReportDefer ||
                (in.op == Op::StoreBits && in.operands[0].kind == Operand::Kind::Frame))
                continue;
            const bool access =
                in.op == Op::Load || in.op == Op::LoadElem ||
                (clocked ? nonblocking(in)
                         : in.op == Op::Store || in.op == Op::StoreElem || in.op == Op::StoreBits);
            if (!access && (in.result == sir::kNone || !sir::isIntegral(in.type))) return false;
            for (std::size_t i = 0; i < in.operands.size(); ++i) {
                const auto& arg = in.operands[i];
                if (arg.kind == Operand::Kind::Temp || arg.kind == Operand::Kind::Const) continue;
                if (in.op == Op::MatchMask) continue;  // The name of the statement.
                if (i || !access || arg.kind != Operand::Kind::Slot) return false;
                const auto& slot = d.slot(arg.asSlot());
                if (!sir::isIntegral(slot.type) || slot.viewOf != sir::kNone ||
                    std::uint64_t{sir::elementCount(slot)} * ((slot.type.width + 63) / 64) >
                        kMostWords)
                    return false;
            }
        }
    }
    return true;
}

// The level functions of the static islands and the marks of their members,
// or nothing when no member qualifies (CODEGEN_SPEC, P15 M1; service 24).
std::string emitLevels(const sir::Design& d, const analysis::TableData& table,
                       std::span<const analysis::IterationRow> iterations,
                       std::span<const sir::ProcessId> generated,
                       const std::vector<std::uint32_t>& slots,
                       const std::vector<std::vector<bool>>& known, bool approximateTwo,
                       FunctionTable& functions, std::span<const sir::ProcessId> slotOwners) {
    if (iterations.size() != d.processes.size()) return {};
    struct Candidate {
        const analysis::IslandMember* row;
        std::vector<sir::Trigger> triggers;
    };
    const auto slotCount = slots.empty() ? 0 : *std::ranges::max_element(slots) + 1;
    const LevelMarks unmarked(slotCount);
    // A member without an entry of its own stays outside, in the VM.
    std::vector<bool> entered(d.processes.size());
    for (const auto id : generated)
        entered[id.index()] = true;
    std::vector<Candidate> members;
    for (const auto& row : table.members) {
        if (!entered[row.process.index()]) continue;
        const auto& p = d.process(row.process);
        auto triggers = analysis::islandSensitivity(d, p);
        // The body generator decides about every instruction, as it does for
        // the member's ordinary entry. The marks do not matter for that.
        const bool looped = iterations[row.process.index()].component != UINT32_MAX;
        if (levelMember(d, p, triggers) &&
            !Body(d, p, slots, false, known[row.process.index()], nullptr, approximateTwo,
                  functions)
                 .emitLevel(row.process, slots, unmarked, slotOwners, looped)
                 .empty())
            members.push_back({&row, std::move(triggers)});
    }
    // The kernel runs the clocked members of one clock together, and for a few
    // of them that costs more than it saves (Scheduler::Levels::bindClock).
    constexpr std::size_t kFewest = 4;
    std::vector<std::size_t> clocked(slotCount);
    const auto clockOf = [&](const sir::Trigger& t) {
        return slots[sir::physicalRange(d, t.range).slot.index()];
    };
    for (const auto& m : members)
        if (clockedMember(d.process(m.row->process)))
            for (const auto& t : m.triggers)
                ++clocked[clockOf(t)];
    std::erase_if(members, [&](const Candidate& m) {
        return clockedMember(d.process(m.row->process)) &&
               std::ranges::none_of(m.triggers,
                                    [&](const auto& t) { return clocked[clockOf(t)] >= kFewest; });
    });
    // As for whole-design fusion: one member alone has no other to wake here.
    if (members.size() < 2) return {};
    // Of one level, the members of feedback loops come last: they repeat, in
    // process order, until no store wakes one of them.
    const auto kindOf = [&](const Candidate& m) {
        if (clockedMember(d.process(m.row->process))) return LevelKind::Clocked;
        return iterations[m.row->process.index()].component != UINT32_MAX ? LevelKind::Cyclic
                                                                          : LevelKind::Plain;
    };
    std::ranges::sort(members, {}, [&](const auto& m) {
        return std::tuple{m.row->island, m.row->level, kindOf(m), m.row->process};
    });
    struct Function {
        std::uint32_t island, level;
        LevelKind kind;
        std::vector<sir::ProcessId> rows;
    };
    std::vector<Function> levels;
    // For each slot, the members that a change of these bits wakes.
    std::vector<std::map<std::uint64_t, std::map<std::size_t, std::uint64_t>>> wakes(slotCount);
    for (const auto& m : members) {
        if (levels.empty() || levels.back().island != m.row->island ||
            levels.back().level != m.row->level || levels.back().kind != kindOf(m) ||
            levels.back().rows.size() == 64)
            levels.push_back({m.row->island, m.row->level, kindOf(m), {}});
        const auto member = std::uint64_t{1} << levels.back().rows.size();
        levels.back().rows.push_back(m.row->process);
        if (levels.back().kind == LevelKind::Clocked) continue;  // The kernel finds the edges.
        std::map<std::uint32_t, std::uint64_t> bits;
        for (const auto& trigger : m.triggers) {
            const auto range = sir::physicalRange(d, trigger.range);
            const auto& slot = d.slot(range.slot);
            // Match the kernel's compareMarks, including one-element arrays.
            if (!scalar(slot.type) || sir::elementCount(slot) != 1) continue;
            const auto width = range.width ? range.width : slot.type.width;
            bits[slots[range.slot.index()]] |= lowBits(width) << range.lsb;
        }
        for (const auto& [slot, changed] : bits)
            wakes[slot][changed][levels.size() - 1] |= member;
    }
    LevelMarks marks(slotCount);
    std::ostringstream first, rows;
    std::size_t count = 0;
    for (std::uint32_t s = 0; s < slotCount; ++s) {
        first << count << ',';
        for (const auto& [bits, targets] : wakes[s]) {
            std::string set;
            for (const auto& [function, woken] : targets) {
                rows << '{' << bits << "ULL," << woken << "ULL," << function << "},\n";
                ++count;
                set += "batch.ready[" + std::to_string(function) + "]|=" + std::to_string(woken) +
                       "ULL;";
            }
            marks[s].push_back({bits, std::move(set)});
        }
    }
    first << count;
    std::ostringstream out;
    out << R"(inline const uint64_t* level_words(const kirima_level_batch_v3& b, bool four, unsigned slot,
                                    uint64_t at) {
    return b.domains[four] + b.offsets[slot] + at;
}
template<bool Four, bool Approximate>
inline bool level_store(kirima_level_batch_v3& b, unsigned slot, unsigned lsb, unsigned width,
                        W4 v, uint64_t& changed) {
    const auto bits = mask(width) << lsb;
    const auto x = ((Four && !Approximate ? v.a : to2(v).a) << lsb) & bits;
    const auto y = Four && !Approximate ? (v.b << lsb) & bits : 0;
    auto* words = b.domains[Four] + b.offsets[slot];
    const auto differ = ((x ^ words[0]) & bits) | (Four ? (y ^ words[1]) & bits : 0);
    if (!differ) {
        ++b.writes;
        return true;
    }
    if (b.direct[slot] != b.island && b.direct[slot] != KIRIMA_LEVEL_UNWATCHED) {
        const uint64_t value[] = {x >> lsb, y >> lsb};
        b.kernel->write(b.ctx,slot,0,lsb,width,value);
        return !b.kernel->ending(b.ctx);
    }
    ++b.writes;
    ++b.changes;
    words[0] = (words[0] & ~bits) | x;
    if constexpr (Four) words[1] = (words[1] & ~bits) | y;
    changed = differ;
    return true;
}
inline void level_nba(kirima_level_batch_v3& b, unsigned slot, unsigned elem, unsigned lsb,
                      unsigned width, W4 v) {
    b.nbas[b.nba_count++] = {v.a, v.b, slot, elem, lsb, width};
}
inline void level_nba(kirima_level_batch_v3& b, unsigned slot, unsigned elem, unsigned lsb,
                      unsigned width, const uint64_t* value, unsigned words) {
    // A part that ends past the element can keep 64 bits or fewer.
    if (width <= 64)
        return level_nba(b, slot, elem, lsb, width, W4{value[0], words == 2 ? value[1] : 0});
    b.nbas[b.nba_count++] = {b.word_count, 0, slot, elem, lsb, width};
    for (unsigned i = 0; i < words; ++i) b.words[b.word_count++] = value[i];
}
)";
    std::vector<std::pair<std::uint64_t, std::uint64_t>> sizes(levels.size());
    for (std::size_t i = 0; i < levels.size(); ++i)
        for (const auto id : levels[i].rows) {
            Body generator(d, d.process(id), slots, false, known[id.index()], nullptr,
                           approximateTwo, functions);
            out << generator.emitLevel(id, slots, marks, slotOwners,
                                       levels[i].kind == LevelKind::Cyclic);
            sizes[i].first += generator.nbas();
            sizes[i].second += generator.nbaWords();
        }
    for (std::size_t i = 0; i < levels.size(); ++i) {
        out << "constexpr uint32_t level_rows" << i << "[]={";
        for (const auto id : levels[i].rows)
            out << id.index() << ',';
        out << "};\nuint64_t level" << i << "(kirima_level_batch_v3* b,"
            << (levels[i].kind == LevelKind::Cyclic ? "uint64_t" : "uint64_t members") << ") {\n";
        for (std::size_t m = 0; m < levels[i].rows.size(); ++m) {
            const auto bit = std::uint64_t{1} << m;
            if (levels[i].kind == LevelKind::Cyclic) {
                // A store may add a later member to this call, or leave an
                // earlier one for the next round. A member's own stores do
                // not wake it.
                out << "  if (b->ready[" << i << "] & b->window & " << bit
                    << "ULL) {\n    b->member=" << m << ";\n    if (!level_member"
                    << levels[i].rows[m].index() << "(*b)) return b->done;\n    b->ready[" << i
                    << "]&=~" << bit << "ULL;\n    b->done|=" << bit << "ULL;\n  }\n";
            } else {
                out << "  if ((members & " << bit << "ULL) && !level_member"
                    << levels[i].rows[m].index() << "(*b)) return members & " << bit - 1
                    << "ULL;\n";
            }
        }
        out << (levels[i].kind == LevelKind::Cyclic ? "  return b->done;\n}\n"
                                                    : "  return members;\n}\n");
    }
    out << "constexpr kirima_level_function_v3 level_functions[]={\n";
    for (std::size_t i = 0; i < levels.size(); ++i)
        out << '{' << levels[i].island << ',' << levels[i].level << ',' << levels[i].rows.size()
            << ',' << static_cast<unsigned>(levels[i].kind) << ",level_rows" << i << ",level" << i
            << ',' << sizes[i].first << ',' << sizes[i].second << "},\n";
    out << "};\nconstexpr uint32_t level_first[]={" << first.str()
        << "};\nconstexpr kirima_level_mark_v3 level_marks[]={\n"
        << rows.str() << "{0,0,0}};\n";
    return out.str();
}

// All clocked inputs are sampled before the call. Even an NBA that
// reads another target sees its old value. Only the fan-out sees the
// sampled producer as the new value, and only on a change.
void emitClock(std::ostream& out, const sir::ClockDomain& domain) {
    out << "constexpr uint32_t clock_rows[]={";
    for (const auto& m : domain.clocked)
        out << m.process.index() << ',';
    out << "};\nconstexpr uint32_t clock_targets[]={";
    for (const auto& m : domain.clocked)
        out << m.output.index() << ',';
    out << "};\nconstexpr uint32_t clock_comb[]={";
    for (const auto& m : domain.fanout)
        out << m.process.index() << ',';
    out << "};\n"
           "void clock_evaluate(kirima_clock_batch_v2* b) {\n"
           "  const auto push=[&](kirima_clock_record_v2 record) {\n"
           "    if (b->interrupt && *b->interrupt) { b->status=KIRIMA_CLOCK_INTERRUPTED; return "
           "false; }\n"
           "    if (b->count>=b->capacity) { b->status=KIRIMA_CLOCK_OVERFLOW; return false; }\n"
           "    b->records[b->count++]=record;\n"
           "    return true;\n"
           "  };\n";
    const auto emit = [&](const sir::ClockCopy& m, std::size_t input) {
        out << "  if (!push({" << m.process.index() << ',' << m.output.index() << ",0," << m.width
            << ",b->inputs[" << input << "].a,b->inputs[" << input << "].b})) return;\n";
    };
    for (std::size_t i = 0; i < domain.clocked.size(); ++i)
        emit(domain.clocked[i], i);
    out << "  const auto value=b->inputs[" << domain.producer
        << "];\n"
           "  if (value.a!=b->previous.a || value.b!=b->previous.b) {\n";
    for (const auto& m : domain.fanout)
        emit(m, domain.producer);
    out << "  }\n";
    out << "  if (b->interrupt && *b->interrupt) b->status=KIRIMA_CLOCK_INTERRUPTED;\n"
           "}\nconstexpr kirima_clock_domain_v2 clock_domains[]={{"
        << domain.clocked.size() << ',' << domain.clocked.size() << "," << domain.fanout.size()
        << ",clock_rows,clock_targets,clock_comb,clock_evaluate}};\n";
}

Model makeModel(const sir::VerifiedDesign& verified, const analysis::TableData& table,
                std::uint64_t maxSteps, bool checkBounds, std::vector<KnownIsland>* guards,
                EmissionOptions options) {
    Model result;
    if (!analysis::matchesIslandAnalysis(verified, table, options.design)) return result;
    const auto& d = verified.design();
    if (options.reportEmissions) result.emissions.resize(d.processes.size());
    const auto record = [&](sir::ProcessId id) -> BodyEmission* {
        return options.reportEmissions ? &result.emissions[id.index()] : nullptr;
    };
    std::vector<std::uint32_t> slots;
    slots.reserve(d.slots.size());
    std::uint32_t count = 0;
    for (const auto& s : d.slots)
        slots.push_back(s.viewOf == sir::kNone ? count++ : slots[s.viewOf.index()]);
    std::vector<std::vector<bool>> known(d.processes.size());
    for (const auto& row : table.members)
        known[row.process.index()].resize(d.process(row.process).numTemps);
    std::vector<sir::ProcessId> ordinary;
    std::map<std::uint32_t, EntryPlan> entryPlans;  // Bodies that enter their own waits.
    if (options.includeOrdinary && !guards) {
        for (std::uint32_t p = 0; p < d.processes.size(); ++p) {
            const auto& proc = d.processes[p];
            if (options.allowWaitingTasks && waitingCaller(d, proc, maxSteps)) {
                ordinary.emplace_back(p);
                known[p].resize(proc.numTemps);
                continue;
            }
            if (auto plan = EntryPlan::of(d, proc)) {
                entryPlans.emplace(p, std::move(*plan));
                ordinary.emplace_back(p);
                known[p].resize(proc.numTemps);
                continue;
            }
            if (proc.kind == sir::ProcessKind::CombAt && !proc.triggers.empty() &&
                !std::ranges::binary_search(table.members, sir::ProcessId{p}, {},
                                            &analysis::IslandMember::process) &&
                proc.implicitContainers.empty() && proc.strengthTriggers.empty() &&
                sir::processPolicy(d, proc).start == sir::ProcessStart::ArmNow &&
                std::ranges::none_of(proc.triggers,
                                     [](const auto& t) { return t.guard != sir::kNone; })) {
                ordinary.emplace_back(p);
                known[p].resize(proc.numTemps);
            }
        }
    }
    if (!guards)
        for (const auto& fact : analysis::analyzeValues(verified, false)) {
            const auto& site = fact.site;
            if (site.owner != sir::Owner::Kind::Process || known[site.row].empty() ||
                fact.noX == analysis::NoXProof::Unknown)
                continue;
            const auto& block = d.processes[site.row].blocks[site.block];
            if (site.kind == analysis::SiteKind::Result)
                known[site.row][block.instrs[site.instruction].result.index()] = true;
            else if (site.kind == analysis::SiteKind::BlockParameter)
                known[site.row][block.params[site.index].temp.index()] = true;
        }
    FunctionTable functions{options.allowScalarFunctions && !guards, {}, {}, {}};
    for (const auto* site : sir::violationSites(d))
        functions.violations.emplace(site, static_cast<std::uint32_t>(functions.violations.size()));
    std::vector<bool> checkpoints(d.processes.size());
    // Loops counted in a module variable, inside islands and outside.
    const bool stars = std::ranges::any_of(
        d.processes, [](const auto& p) { return p.kind == sir::ProcessKind::CombAt; });
    const auto slotOwners =
        stars && !checkBounds ? exclusiveSlotOwners(d) : std::vector<sir::ProcessId>{};
    std::vector<std::string> bodies;
    bodies.reserve(table.members.size());
    std::vector<std::vector<const FunctionCode*>> calls;  // Of each member.
    std::set<const FunctionCode*> called;
    std::vector<bool> supported;
    for (const auto& row : table.members) {
        if (supported.size() <= row.island) supported.resize(row.island + 1, true);
        if (guards && guards->size() <= row.island) guards->resize(row.island + 1);
        auto* guard = guards ? &(*guards)[row.island] : nullptr;
        if (guard) guard->island = row.island;
        Body generator(d, d.process(row.process), slots, checkBounds, known[row.process.index()],
                       guard ? &guard->inputs : nullptr, options.approximateTwoState, functions);
        generator.keepCounterInStore();
        bodies.push_back(generator.emit(
            row.process, maxSteps, record(row.process), options.allowFrameLoops && !guard,
            guard ? std::span<const sir::ProcessId>{} : std::span{slotOwners}));
        calls.push_back(generator.calls());
        checkpoints[row.process.index()] = generator.usesCheckpoints();
        if (bodies.back().empty()) supported[row.island] = false;
    }
    if (guards) {
        std::erase_if(*guards, [&](const auto& guard) { return !supported[guard.island]; });
        for (auto& guard : *guards) {
            const auto key = [](const sir::SlotRange& r) {
                return std::tie(r.slot, r.firstElem, r.lsb, r.width);
            };
            std::ranges::sort(guard.inputs, {}, key);
            guard.inputs.erase(std::unique(guard.inputs.begin(), guard.inputs.end()),
                               guard.inputs.end());
        }
    }
    // Selection changes only the body called by executeMember. The kernel
    // enters each iteration and checks the limit before dispatch, including
    // when a cyclic component contains both generated and VM members.
    // Fusion and the guarded alternate still require complete islands.
    const bool canMix = !guards && options.iterations.size() == d.processes.size();
    std::vector<std::string> emitted;
    for (std::size_t i = 0; i < table.members.size(); ++i) {
        const auto& member = table.members[i];
        const auto p = member.process.index();
        if (!supported[member.island] && (!canMix || bodies[i].empty())) {
            result.fallbackMembers.push_back(member.process);
            continue;
        }
        result.bodies.push_back(member.process);
        if (checkpoints[p]) result.checkpointBodies.push_back(member.process);
        called.insert(calls[i].begin(), calls[i].end());
        emitted.push_back(std::move(bodies[i]));
    }
    // The blocks generated for each body that enters its own waits.
    std::map<std::uint32_t, std::vector<bool>> emittedBlocks;
    for (auto id : ordinary) {
        std::optional<Body> generator;
        std::string body;
        const auto make = [&] {
            generator.emplace(d, d.process(id), slots, checkBounds, known[id.index()], nullptr,
                              options.approximateTwoState, functions);
        };
        const auto plan = entryPlans.find(id.index());
        if (plan == entryPlans.end()) {
            make();
            body = generator->emit(id, maxSteps, record(id), false, slotOwners);
        } else {
            // Leave the unsupported blocks to the VM and emit the rest again;
            // each attempt leaves at least one more block out (CODEGEN_SPEC,
            // entries).
            auto& entries = plan->second;
            auto* report = record(id);
            for (;;) {
                if (!entries.anyGenerated()) {
                    if (report) {
                        report->attempted = true;
                        report->rejection = entries.kept().front().reason;
                    }
                    break;
                }
                make();
                generator->share(entries);
                body = generator->emit(id, maxSteps, report, false, slotOwners);
                if (!body.empty() || generator->failedBlocks().empty()) break;
                for (const auto& [block, reason] : generator->failedBlocks())
                    entries.exclude(block, reason);
                entries.update();
            }
            if (!body.empty()) {
                if (report) {
                    report->rejection.clear();
                    report->vmSegments = entries.kept();
                }
                result.sharedBodies.push_back({id, entries.tokens(), entries.blocks});
                emittedBlocks.emplace(
                    id.index(), std::vector<bool>(entries.blocks.begin(), entries.blocks.end()));
            }
        }
        if (!body.empty()) {
            result.bodies.push_back(id);
            if (mixedKind(d.process(id))) {
                result.waitingCallers.push_back(id);
                for (const auto& block : d.process(id).blocks) {
                    const auto& end = block.instrs.back();
                    if (plan == entryPlans.end() && end.op == Op::CallTask)
                        result.callsWaitingTasks = true;
                }
            }
            if (generator->countedSlot() != sir::kNone)
                result.countedLoopSlots.push_back({id, generator->countedSlot()});
            if (generator->usesCheckpoints()) result.checkpointBodies.push_back(id);
            called.insert(generator->calls().begin(), generator->calls().end());
            emitted.push_back(std::move(body));
        }
    }
    if (result.bodies.empty()) return result;
    std::set<sir::ProcessId> siteBodies;
    if (!guards) {
        for (std::size_t i = 0; i < result.bodies.size(); ++i) {
            const auto id = result.bodies[i];
            Body generator(d, d.process(id), slots, checkBounds, known[id.index()], nullptr,
                           options.approximateTwoState, functions);
            if (mixedKind(d.process(id))) continue;
            if (!generator.planVariableSites(id, result.variableSites, options.checkFusion))
                continue;
            const bool ordinaryBody = d.process(id).kind == sir::ProcessKind::CombAt &&
                                      std::ranges::binary_search(ordinary, id);
            if (!ordinaryBody) generator.keepCounterInStore();
            auto source = generator.emit(id, maxSteps, nullptr,
                                         !ordinaryBody && options.allowFrameLoops, slotOwners);
            if (source.empty()) return {};
            emitted[i] = std::move(source);
            siteBodies.insert(id);
        }
    }
    std::string fusion;
    if (!table.members.empty() && table.members.size() <= 64 &&
        std::ranges::all_of(supported, [](bool ok) { return ok; }))
        fusion = emitFusion(d, table.members, slots, known, guards != nullptr, checkBounds,
                            options.approximateTwoState, options.checkFusion, functions);
    result.hasFusion = !fusion.empty();
    // A function comes after those that it calls.
    for (const auto* fn : functions.order | std::views::reverse)
        if (called.contains(fn)) called.insert(fn->calls.begin(), fn->calls.end());
    std::set<std::uint32_t> udpTypes;
    const auto probe = [&](Op op) {
        if (op == Op::CodeHit || op == Op::CodeExpr) result.codeCoverage = true;
        if (op == Op::CodeExpr) result.expressionCoverage = true;
    };
    for (const auto id : result.bodies) {
        const auto& blocks = d.process(id).blocks;
        const auto only = emittedBlocks.find(id.index());
        for (std::size_t b = 0; b < blocks.size(); ++b) {
            if (only != emittedBlocks.end() && !only->second[b]) continue;
            for (const auto& ins : blocks[b].instrs) {
                probe(ins.op);
                if (ins.op == Op::ReportDefer) result.reportsViolations = true;
                if (ins.op == Op::Udp) udpTypes.insert(ins.operands.front().id);
            }
        }
    }
    std::ostringstream out;
    for (const auto* fn : called) {
        result.reportsViolations = result.reportsViolations || fn->reports;
        for (const auto& block : d.subroutines[fn->key->subroutine].blocks)
            for (const auto& in : block.instrs)
                probe(in.op);
    }
    const bool needsProcessService = !result.checkpointBodies.empty();
    // The functions name both records, whoever calls them.
    const bool countsSteps = !result.sharedBodies.empty() || !called.empty();
    if (result.codeCoverage) out << "#include \"kirimasim/kernel/code_coverage_abi.h\"\n";
    if (result.callsWaitingTasks) out << "#include \"kirimasim/kernel/waiting_task_abi.h\"\n";
    if (result.reportsViolations) out << "#include \"kirimasim/kernel/violation_abi.h\"\n";
    if (countsSteps) out << "#include \"kirimasim/kernel/shared_body_abi.h\"\n";
    if (needsProcessService || !called.empty())
        out << "#include \"kirimasim/kernel/process_abi.h\"\n";
    if (!result.countedLoopSlots.empty()) out << "#include \"kirimasim/kernel/signal_abi.h\"\n";
    if (!udpTypes.empty()) out << "#include \"kirimasim/kernel/udp.h\"\n";
    out << R"(#include "kirimasim/kernel/model_abi.h"
#include "kirimasim/kernel/bits.h"
namespace {
using namespace kirimasim::kernel;
W4 load(const uint64_t* p,unsigned lsb,unsigned width,unsigned stride,bool readUnknown) {
    return {readField(p,stride,lsb,width),readUnknown ? readField(p+1,stride,lsb,width) : 0};
}
W4 load(kirima_context* ctx,kirima_model_activation& f,unsigned slot,unsigned elem,
        unsigned lsb,unsigned width,unsigned stride,bool readUnknown) {
    return load(f.kernel->slot_words(ctx,slot,elem),lsb,width,stride,readUnknown);
}
void put_bits(W4& to,W4 index,unsigned iw,bool sign,W4 v,unsigned width,unsigned whole,
              unsigned lsb,unsigned limit) {
    const auto pos=position4(index,iw,sign);
    const auto at=pos ? inside(*pos,width,whole,lsb,limit) : std::nullopt;
    if (!at) return;
    const auto bits=mask(at->n)<<at->lo;
    to={(to.a&~bits)|((v.a>>at->skip<<at->lo)&bits),(to.b&~bits)|((v.b>>at->skip<<at->lo)&bits)};
}
void packed_put_bits(uint64_t* to,W4 index,unsigned iw,bool sign,const uint64_t* v,unsigned width,
                     unsigned whole,unsigned lsb,unsigned limit) {
    const auto pos=position4(index,iw,sign);
    const auto at=pos ? inside(*pos,width,whole,lsb,limit) : std::nullopt;
    if (!at) return;
    for (unsigned i=0;i<at->n;i+=64) {
        const unsigned n=at->n-i<64 ? at->n-i : 64;
        for (unsigned plane=0;plane<2;++plane)
            writeField(to+plane,2,at->lo+i,n,readField(v+plane,2,at->skip+i,n));
    }
}
std::optional<uint32_t> element_at(std::optional<uint32_t> prior,W4 index,unsigned width,
                                   bool sign,int64_t left,int64_t right) {
    if (!prior) return {};
    const auto pos=position4(index,width,sign);
    if (!pos || *pos < (left<right ? left : right) || *pos > (left<right ? right : left)) return {};
    const uint64_t first=static_cast<uint64_t>(left), last=static_cast<uint64_t>(right);
    const uint64_t at=static_cast<uint64_t>(*pos);
    const auto length=(left<right ? last-first : first-last)+1;
    const auto offset=left<right ? at-first : first-at;
    return static_cast<uint32_t>(*prior*length+offset);
}
void packed_load(uint64_t* dst,const uint64_t* src,unsigned stride,unsigned lsb,unsigned width,
                 bool four,bool two) {
    for (unsigned bit=0;bit<width;bit+=64) {
        const unsigned n = width-bit<64 ? width-bit : 64;
        W4 x{readField(src,stride,lsb+bit,n),four ? readField(src+1,stride,lsb+bit,n) : 0};
        if (two) x=to2(x);
        dst[bit/64*2]=x.a;
        dst[bit/64*2+1]=x.b;
    }
}
W4 packed_select(const uint64_t* src,unsigned xw,W4 index,unsigned iw,bool sign,unsigned width) {
    const auto pos=position4(index,iw,sign);
    const auto at=pos ? inside(*pos,width,xw) : std::nullopt;
    if (!at) return allX(width);
    const auto outside=mask(width) & ~(mask(at->n)<<at->skip);
    return {outside | (readField(src,2,at->lo,at->n)<<at->skip),
            outside | (readField(src+1,2,at->lo,at->n)<<at->skip)};
}
void packed_select_wide(uint64_t* dst,const uint64_t* src,unsigned xw,W4 index,unsigned iw,
                        bool sign,unsigned width,bool two) {
    const auto pos=position4(index,iw,sign);
    const auto at=pos ? inside(*pos,width,xw) : std::nullopt;
    if (at && at->n==width) {
        packed_load(dst,src,2,at->lo,width,true,two);
        return;
    }
    // Fill outside bits with X, then copy just the intersection. Wide
    // temporaries have disjoint storage, even for a partial selection.
    for (unsigned bit=0;bit<width;bit+=64) {
        const auto fill=mask(width-bit<64 ? width-bit : 64);
        dst[bit/64*2]=dst[bit/64*2+1]=fill;
    }
    if (at) {
        copyBits(dst,2,at->skip,src,2,at->lo,at->n);
        copyBits(dst+1,2,at->skip,src+1,2,at->lo,at->n);
    }
    if (two) {
        for (unsigned i=0;i<wordsFor(width)*2;i+=2) {
            dst[i]&=~dst[i+1];
            dst[i+1]=0;
        }
    }
}
void packed_known(uint64_t* dst,unsigned width) {
    for (unsigned i=0;i<wordsFor(width)*2;i+=2) {
        dst[i]&=~dst[i+1];
        dst[i+1]=0;
    }
}
void packed_unknown(uint64_t* dst,unsigned width,bool two) {
    for (unsigned bit=0;bit<width;bit+=64)
        dst[bit/64*2]=dst[bit/64*2+1]=two ? 0 : mask(width-bit<64 ? width-bit : 64);
}
// Whether a bit of one of the values is X or Z. x can be null.
bool packed_doubt(const uint64_t* x,const uint64_t* y,unsigned width) {
    uint64_t doubt=0;
    for (unsigned i=1;i<wordsFor(width)*2;i+=2) doubt|=(x ? x[i] : 0)|y[i];
    return doubt!=0;
}
// x+y, or x-y as x+~y+1. A null x is 0.
template<bool Subtract>
void packed_sum(uint64_t* dst,const uint64_t* x,const uint64_t* y,unsigned width,bool two) {
    if (packed_doubt(x,y,width)) return packed_unknown(dst,width,two);
    uint64_t carry=Subtract;
    for (unsigned bit=0;bit<width;bit+=64) {
        const auto i=bit/64*2;
        const uint64_t p=x ? x[i] : 0, q=Subtract ? ~y[i] : y[i];
        const uint64_t part=p+q, sum=part+carry;
        carry=(part<q)|(sum<part);
        dst[i]=sum&mask(width-bit<64 ? width-bit : 64);
        dst[i+1]=0;
    }
}
void packed_product(uint64_t* dst,const uint64_t* x,const uint64_t* y,unsigned width,bool two) {
    if (packed_doubt(x,y,width)) return packed_unknown(dst,width,two);
    const unsigned n=wordsFor(width);
    for (unsigned i=0;i<2*n;++i) dst[i]=0;
    // By halves of words: a product of two halves and two more halves fits
    // in a word.
    const auto half=[](const uint64_t* v,unsigned i) { return v[i/2*2]>>(i%2*32)&0xffffffffU; };
    for (unsigned i=0;i<2*n;++i) {
        uint64_t carry=0;
        for (unsigned j=0;i+j<2*n;++j) {
            const auto at=i+j;
            const auto sum=half(x,i)*half(y,j)+half(dst,at)+carry;
            const auto shift=at%2*32;
            dst[at/2*2]=(dst[at/2*2]&~(uint64_t{0xffffffffU}<<shift))|(sum&0xffffffffU)<<shift;
            carry=sum>>32;
        }
    }
    dst[2*n-2]&=mask(width-64*(n-1));
}
// The quotient or the remainder, whose sign is that of x: by digits of 32 bits
// for a short divisor, and else bit by bit.
template<bool Remainder,unsigned Words>
void packed_divide(uint64_t* dst,const uint64_t* x,const uint64_t* y,bool sign,unsigned width,
        bool two) {
    if (packed_doubt(x,y,width)) return packed_unknown(dst,width,two);
    const uint64_t last=mask(width-64*(Words-1));
    const auto magnitude=[&](uint64_t* out,const uint64_t* in,unsigned step,bool negative) {
        uint64_t carry=negative;
        for (unsigned i=0;i<Words;++i) {
            out[i*step]=(negative ? ~in[2*i] : in[2*i])+carry;
            carry&=out[i*step]==0;
        }
        out[(Words-1)*step]&=last;
    };
    const bool minus=sign && bitAt(x,2,width-1), other=sign && bitAt(y,2,width-1);
    uint64_t left[Words], by[Words], rest[Words]={}, high=0;
    magnitude(left,x,1,minus);
    magnitude(by,y,1,other);
    for (unsigned i=1;i<Words;++i) high|=by[i];
    if (!high && !by[0]) return packed_unknown(dst,width,two);
    if (!high && by[0]>>32==0) {
        for (unsigned i=Words;i--;) {
            const uint64_t upper=rest[0]<<32|left[i]>>32;
            const uint64_t lower=upper%by[0]<<32|(left[i]&0xffffffffU);
            left[i]=upper/by[0]<<32|lower/by[0];
            rest[0]=lower%by[0];
        }
    } else {
        for (unsigned bit=width;bit--;) {
            for (unsigned i=Words;--i;) rest[i]=rest[i]<<1|rest[i-1]>>63;
            rest[0]=rest[0]<<1|(left[bit/64]>>bit%64&1U);
            unsigned at=Words-1;
            while (at && rest[at]==by[at]) --at;
            const uint64_t one=uint64_t{1}<<bit%64;
            left[bit/64]&=~one;
            if (rest[at]<by[at]) continue;
            left[bit/64]|=one;
            uint64_t borrow=0;
            for (unsigned i=0;i<Words;++i) {
                const uint64_t less=rest[i]-by[i], next=(rest[i]<by[i])|(less<borrow);
                rest[i]=less-borrow;
                borrow=next;
            }
        }
    }
    uint64_t result[2*Words]={};
    for (unsigned i=0;i<Words;++i) result[2*i]=Remainder ? rest[i] : left[i];
    magnitude(dst,result,2,Remainder ? minus : minus!=other);
    for (unsigned i=0;i<Words;++i) dst[2*i+1]=0;
}
uint64_t packed_count(const uint64_t* x,unsigned width,unsigned which) {
    uint64_t n=0;
    for (unsigned bit=0;bit<width;bit+=64)
        n+=countBits4({x[bit/64*2],x[bit/64*2+1]},width-bit<64 ? width-bit : 64,which&1U,
            which>>1&1U,which>>2&1U,which>>3&1U);
    return n;
}
template<bool Left,bool Sign>
void packed_shift(uint64_t* dst,const uint64_t* x,W4 amount,unsigned width,bool two) {
    if (amount.b) return packed_unknown(dst,width,two);
    const unsigned n=amount.a<width ? static_cast<unsigned>(amount.a) : width;
    for (unsigned plane=0;plane<2;++plane) {
        const bool fill=Sign && bitAt(x+plane,2,width-1);
        for (unsigned bit=0;bit<width;bit+=64)
            dst[bit/64*2+plane]=fill ? mask(width-bit<64 ? width-bit : 64) : 0;
        copyBits(dst+plane,2,Left ? n : 0,x+plane,2,Left ? 0 : n,width-n);
    }
}
// x<y, or x<=y.
W4 packed_less(const uint64_t* x,const uint64_t* y,unsigned width,bool sign,bool equal) {
    if (packed_doubt(x,y,width)) return kW4X;
    uint64_t flip=sign ? uint64_t{1}<<(width-1)%64 : 0;
    for (unsigned i=wordsFor(width);i--;flip=0) {
        const uint64_t p=x[2*i]^flip, q=y[2*i]^flip;
        if (p!=q) return {p<q,0};
    }
    return {equal,0};
}
W4 packed_any(const uint64_t* x,unsigned width) {
    uint64_t one=0;
    for (unsigned i=0;i<wordsFor(width)*2;i+=2) one|=x[i]&~x[i+1];
    return one ? kW4One : packed_doubt(nullptr,x,width) ? kW4X : kW4Zero;
}
W4 packed_all(const uint64_t* x,unsigned width) {
    for (unsigned bit=0;bit<width;bit+=64)
        if (~x[bit/64*2]&~x[bit/64*2+1]&mask(width-bit<64 ? width-bit : 64)) return kW4Zero;
    return packed_doubt(nullptr,x,width) ? kW4X : kW4One;
}
W4 packed_parity(const uint64_t* x,unsigned width) {
    if (packed_doubt(nullptr,x,width)) return kW4X;
    uint64_t v=0;
    for (unsigned i=0;i<wordsFor(width)*2;i+=2) v^=x[i];
    return redXor4({v,0});
}
void packed_put(uint64_t* dst,unsigned at,const uint64_t* src,unsigned width) {
    copyBits(dst,2,at,src,2,0,width);
    copyBits(dst+1,2,at,src+1,2,0,width);
}
void packed_put(uint64_t* dst,unsigned at,W4 v,unsigned width) {
    const uint64_t words[]={v.a,v.b};
    packed_put(dst,at,words,width);
}
void packed_extend(uint64_t* dst,unsigned width,const uint64_t* src,unsigned from,bool sign) {
    const auto top=(from-1)/64*2, shift=(from-1)%64;
    const uint64_t a=sign && (src[top]>>shift&1U) ? ~uint64_t{0} : 0;
    const uint64_t b=sign && (src[top+1]>>shift&1U) ? ~uint64_t{0} : 0;
    for (unsigned bit=0;bit<width;bit+=64) {
        const auto used=mask(width-bit<64 ? width-bit : 64);
        const auto i=bit/64*2;
        const auto copied=bit>=from ? 0 : mask(from-bit<64 ? from-bit : 64);
        dst[i]=((copied ? src[i]&copied : 0)|(a&~copied))&used;
        dst[i+1]=((copied ? src[i+1]&copied : 0)|(b&~copied))&used;
    }
}
void packed_extend(uint64_t* dst,unsigned width,W4 v,unsigned from,bool sign) {
    const uint64_t words[]={v.a,v.b};
    packed_extend(dst,width,words,from,sign);
}
void packed_choose(uint64_t* dst,W4 cond,const uint64_t* x,const uint64_t* y,unsigned width) {
    for (unsigned bit=0;bit<width;bit+=64) {
        const auto i=bit/64*2;
        const auto v=select4(cond,{x[i],x[i+1]},{y[i],y[i+1]},width-bit<64 ? width-bit : 64);
        dst[i]=v.a;
        dst[i+1]=v.b;
    }
}
W4 select_bits(W4 v,unsigned width,W4 index,unsigned indexWidth,bool sign,unsigned n) {
    const auto pos = position4(index,indexWidth,sign);
    return pos ? bits4(v,width,*pos,n) : allX(n);
}
)";
    if (result.reportsViolations)
        out << R"([[gnu::cold,gnu::noinline]] kirima_status violation(kirima_context* ctx,
        const kirima_kernel_api* kernel,uint32_t process,uint32_t site) {
    return static_cast<const kirima_violation_api_v1*>(kernel->query_service(
        KIRIMA_SERVICE_VIOLATION,KIRIMA_VIOLATION_VERSION))->report(ctx,process,site);
}
)";
    if (options.approximateTwoState) {
        out << R"(uint64_t narrow(uint64_t value,unsigned width) { return value & mask(width); }
uint64_t narrow(W4 value,unsigned width) { return narrow(to2(value).a,width); }
W4 load(kirima_context* ctx,const kirima_kernel_api* k,unsigned slot,unsigned elem,
        unsigned lsb,unsigned width,unsigned stride,bool readUnknown) {
    return load(k->slot_words(ctx,slot,elem),lsb,width,stride,readUnknown);
}
)";
    }
    if (!udpTypes.empty()) {
        out << "unsigned udp_digit(W4 v) { return (v.a & 1U) | ((v.b & 1U) << 1U); }\n"
               "W4 udp_value(unsigned code) { return code == kUdpX ? W4{1,1} : W4{code,0}; }\n";
        for (auto id : udpTypes) {
            const auto& t = d.types[id];
            out << "constexpr char udp_rows" << id << "[][" << t.inputs + 2 << "] = {";
            for (const auto& row : t.rows)
                out << '\"' << row.inputs << row.output << "\",";
            out << "};\nconstexpr auto udp" << id << " = udpLevelLookup<" << t.inputs
                << ">(udp_rows" << id << ");\n";
        }
    }
    if (!result.countedLoopSlots.empty())
        out << R"(struct CountedSlot {
    const kirima_signal_api_v2* api;
    kirima_counted_slot token{};
    W4 value{};
    uint64_t writes=0, changes=0;
    template<bool Check, bool Two> bool store(kirima_context* ctx, W4 raw) {
        if constexpr (Check) {
            if (api->check_counted_write(ctx,token,{raw.a,raw.b}) != KIRIMA_COUNTED_SLOT_OK)
                return false;
        }
        const W4 next = Two ? to2(raw) : raw;
        ++writes;
        changes += value.a != next.a || value.b != next.b;
        value=next;
        return true;
    }
};
template<unsigned Slot, auto Direct, auto Grouped, auto Check, class... Args>
kirima_status run_counted(kirima_context* ctx, void* raw, Args... args) {
    const auto& f = *static_cast<kirima_model_activation*>(raw);
    const auto* api = f.kernel->query_service ? static_cast<const kirima_signal_api_v2*>(
        f.kernel->query_service(KIRIMA_SERVICE_SIGNAL,KIRIMA_SIGNAL_COUNTED_VERSION)) : nullptr;
    if (!api) return Direct(ctx,raw,nullptr,args...);
    CountedSlot counter{api};
    kirima_w4 initial{};
    const auto prepared=api->prepare_counted_slot(ctx,f.process,Slot,&counter.token,&initial);
    if (prepared == KIRIMA_COUNTED_SLOT_DECLINED) return Direct(ctx,raw,nullptr,args...);
    if (prepared != KIRIMA_COUNTED_SLOT_OK) return KIRIMA_ERROR;
    counter.value={initial.a,initial.b};
    const auto status=api->check_counted_write ? Check(ctx,raw,&counter,args...) : Grouped(ctx,raw,&counter,args...);
    if (counter.writes && api->commit_counted_slot(ctx,counter.token,
            {counter.value.a,counter.value.b},counter.writes,counter.changes) != KIRIMA_COUNTED_SLOT_OK)
        return KIRIMA_ERROR;
    return status;
}
)";
    if (!result.variableSites.empty()) {
        out << R"(template<unsigned Lsb, unsigned Width, bool Four, bool Two>
bool equal_site(const kirima_site_binding_v1* binding, unsigned site, W4 v) {
    if (!binding || !binding->generation || binding->generation != binding->bound_generation) return false;
    const auto* words = binding->elements[site];
    if (!words) return false;
    const auto bits = mask(Width);
    if constexpr (Four && Two) v = to2(v);
    if (((words[0] >> Lsb) ^ v.a) & bits) return false;
    if constexpr (Four) if (((words[1] >> Lsb) ^ v.b) & bits) return false;
    ++*binding->logical_slot_writes;
    return true;
}
)";
        out << "constexpr kirima_site_v1 sites[]={\n";
        for (const auto& s : result.variableSites)
            out << '{' << s.process << ',' << s.ordinal << ',' << s.slot << ',' << s.element << ','
                << s.lsb << ',' << s.width << ',' << s.elementWidth << ',' << s.domain << "},\n";
        out << "};\n";
    }
    for (const auto* fn : functions.order)
        if (called.contains(fn)) out << fn->source;
    for (const auto& body : emitted)
        out << body;
    out << fusion;

    std::vector<sir::FramePayloadSize> payloads;
    for (auto id : result.bodies) {
        const auto& frame = d.process(id).frame;
        if (!frame.empty()) out << "constexpr kirima_model_field fields" << id.index() << "[]={\n";
        const auto writeField = [](void* raw, const sir::FrameVar&,
                                   const sir::FrameFieldLayout& field) {
            auto& os = *static_cast<std::ostringstream*>(raw);
            os << '{' << field.offset.value_or(UINT64_MAX) << "ULL," << field.logicalOffset
               << "ULL," << field.size << "ULL," << field.elements << "ULL," << field.id.index()
               << ',' << field.chunksPerElement << "},\n";
        };
        const auto size = sir::framePayloadLayout(frame, writeField, &out);
        if (!size) return {};
        payloads.push_back(*size);
        if (!frame.empty()) out << "};\n";
    }
    out << "constexpr kirima_model_body bodies[] = {\n";
    for (std::size_t i = 0; i < result.bodies.size(); ++i) {
        const auto id = result.bodies[i];
        const auto count = d.process(id).frame.size();
        out << "  {{KIRIMA_MODEL_PROCESS," << id.index() << ',' << count << ','
            << sir::kFrameCellAlignment << ',' << payloads[i].bytes << "ULL,"
            << payloads[i].logicalBytes << "ULL,"
            << (count ? "fields" + std::to_string(id.index()) : "nullptr") << "},body" << id.index()
            << ",nullptr},\n";
    }
    out << "};\n";
    const auto serviceCount = unsigned(needsProcessService) + unsigned(result.callsWaitingTasks) +
                              unsigned(result.codeCoverage) + unsigned(result.reportsViolations) +
                              unsigned(!result.sharedBodies.empty());
    if (serviceCount) {
        out << "constexpr kirima_service_requirement services[] = {";
        if (result.expressionCoverage)
            out << "{KIRIMA_SERVICE_CODE_COVERAGE,KIRIMA_CODE_COVERAGE_EXPR_VERSION},";
        else if (result.codeCoverage)
            out << "{KIRIMA_SERVICE_CODE_COVERAGE,KIRIMA_CODE_COVERAGE_VERSION},";
        if (needsProcessService) out << "{KIRIMA_SERVICE_PROCESS,KIRIMA_PROCESS_VERSION},";
        if (result.callsWaitingTasks)
            out << "{KIRIMA_SERVICE_WAITING_TASK,KIRIMA_WAITING_TASK_VERSION},";
        if (result.reportsViolations) out << "{KIRIMA_SERVICE_VIOLATION,KIRIMA_VIOLATION_VERSION},";
        if (!result.sharedBodies.empty())
            out << "{KIRIMA_SERVICE_SHARED_BODY,KIRIMA_SHARED_BODY_VERSION},";
        out << "};\n";
    }
    if (!siteBodies.empty()) {
        if (!checkBounds && !result.hasFusion && !guards &&
            std::ranges::all_of(supported, [](bool ok) { return ok; })) {
            if (const auto plan = sir::directClockDomain(d);
                plan && plan->clocked.size() + plan->fanout.size() == table.members.size()) {
                emitClock(out, *plan);
                result.hasClock = true;
            }
        }
        out << "constexpr kirima_site_resume_v1 site_entries[]={";
        for (auto id : result.bodies)
            out << (siteBodies.contains(id) ? "body_sites" + std::to_string(id.index()) : "nullptr")
                << ',';
        out << "};\n";
    }
    if (!checkBounds && !result.hasFusion && !result.hasClock && !guards && d.codeKinds.empty()) {
        const auto levels = emitLevels(d, table, options.iterations, result.bodies, slots, known,
                                       options.approximateTwoState, functions, slotOwners);
        result.hasLevels = !levels.empty();
        out << levels;
    }
    // Each optional tail embeds the descriptor before it, with zero fields for
    // a service the module does not use (RUNTIME_ABI, services 19, 20 and 24).
    const char* type = result.hasLevels      ? "kirima_level_module_v3"
                       : result.hasClock     ? "kirima_clock_module_v2"
                       : !siteBodies.empty() ? "kirima_site_module_v1"
                       : result.hasFusion    ? "kirima_fusion_module"
                                             : "kirima_module_table";
    std::ostringstream descriptor;
    descriptor << "{KIRIMA_MODULE_DESCRIPTOR,sizeof(" << type
               << "),KIRIMA_ABI_MAJOR,KIRIMA_ABI_MINOR,{1,KIRIMA_MODEL_LAYOUT_64_V1,{";
    // makeModel matched the table, so its key carries the design digest.
    for (auto byte : *table.key.design)
        descriptor << static_cast<unsigned>(byte) << ",";
    descriptor << "}}," << result.bodies.size() << "," << serviceCount
               << (serviceCount ? ",bodies,services}" : ",bodies,nullptr}");
    std::string model = descriptor.str(), base = "extension";
    const auto wrap = [&](std::string_view tail) {
        model = "{" + model + "," + std::string(tail) + "}";
    };
    const bool sites = !siteBodies.empty() || result.hasLevels;
    if (result.hasFusion || sites) {
        wrap(result.hasFusion ? "{KIRIMA_SERVICE_FUSION,KIRIMA_FUSION_VERSION},"
                                "{sizeof(fused_slots)/sizeof(*fused_slots),"
                                "sizeof(fused_members)/sizeof(*fused_members),fused_slots,"
                                "fused_members,fused_evaluate}"
                              : "{},{}");
        base += ".base";
    }
    if (sites) {
        wrap(siteBodies.empty() ? "{},0,nullptr,nullptr"
                                : "{KIRIMA_SERVICE_VARIABLE_SITE,KIRIMA_VARIABLE_SITE_VERSION},"
                                  "sizeof(sites)/sizeof(*sites),sites,site_entries");
        base.insert(std::string_view("extension").size(), ".prefix");
    }
    if (result.hasClock || result.hasLevels) {
        wrap(result.hasClock ? "{KIRIMA_SERVICE_FUSION,KIRIMA_CLOCK_VERSION},1,clock_domains"
                             : "{},0,nullptr");
        base.insert(std::string_view("extension").size(), ".prefix");
    }
    if (result.hasLevels) {
        wrap("{KIRIMA_SERVICE_LEVEL,KIRIMA_LEVEL_VERSION},"
             "sizeof(level_functions)/sizeof(*level_functions),"
             "sizeof(level_first)/sizeof(*level_first)-1,level_functions,level_first,level_marks");
        base.insert(std::string_view("extension").size(), ".prefix");
    }
    out << "constexpr " << type << " extension" << model
        << ";\nconstexpr const auto& model=" << base << ";\n";
    out << "}\n"
           "extern \"C\" KIRIMA_MODULE_EXPORT const kirima_module_table* "
           "kirima_get_module_table(uint32_t major,uint32_t minor) {\n"
           "  return major == model.abi_major && minor >= model.minimum_minor ? &model : "
           "nullptr;\n}\n";
    result.source = out.str();
    return result;
}
}  // namespace

Model emitModel(const sir::VerifiedDesign& verified, const analysis::TableData& table,
                std::uint64_t maxSteps, bool checkBounds, EmissionOptions options) {
    return makeModel(verified, table, maxSteps, checkBounds, nullptr, options);
}
KnownModel emitKnownModel(const sir::VerifiedDesign& verified, const analysis::TableData& table,
                          std::uint64_t maxSteps, bool checkBounds, bool checkFusion,
                          const analysis::Digest* design) {
    const auto& d = verified.design();
    // Foreign calls and synchronous guard/watch/path callbacks may write a
    // value between two ordinary instructions in the same island evaluation;
    // a timing check's terminal commits its changes through the kernel.
    if (d.foreignReflection || !d.foreignObjects.empty() || !d.strengthNodes.empty() ||
        !d.modulePaths.empty() || !d.timingChecks.empty() ||
        std::ranges::any_of(d.processes, [](const auto& p) { return p.netResolver; }) ||
        std::ranges::any_of(d.subroutines, [](const auto& sub) {
            return sir::readsWaiterFrame(sub.kind) || sir::isStaticEvaluator(sub.kind);
        }))
        return {};
    KnownModel result;
    result.model = makeModel(verified, table, maxSteps, checkBounds, &result.guards,
                             {.checkFusion = checkFusion, .design = design});
    return result;
}
}  // namespace kirimasim::codegen
