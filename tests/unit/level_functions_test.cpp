// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Level functions of static islands in the kernel (CODEGEN_SPEC.md, P15 M1;
// RUNTIME_ABI.md, service 24). Random designs run with every member as its
// own entry of the batch's heap, and again with level functions. The log of
// the processes outside, which name every slot each time they run, the
// counters and the slots at the end must agree.

#include <algorithm>
#include <array>
#include <bit>
#include <csignal>
#include <cstdint>
#include <map>
#include <random>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "fuzz.h"
#include "kirimasim/kernel/abi.h"
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/model_abi.h"

namespace {

namespace k = kirimasim::kernel;
using k::W4;

constexpr std::uint32_t kWidth = 8;
/// Where a slot keeps its values of kWidth bits. One that has several copies
/// can be wider than a word, with copies that cross from one word to the next.
struct Place {
    std::uint32_t copies = 1, shift = 0, elements = 1;
    [[nodiscard]] std::uint32_t width() const { return shift + copies * kWidth; }
    [[nodiscard]] bool word() const { return width() <= 64 && elements == 1; }
};
struct Range {
    std::uint32_t slot, lsb, width;
    std::uint32_t copy = 0, elem = 0;
    /// A write puts the value in every copy. A read waits for all copies of
    /// all elements, and reads one.
    bool all = false;
};

/// Writes the sum of what it reads, plus a constant, to each destination. In a
/// feedback loop it can take the AND or the OR instead, which often settles.
enum class Op : std::uint8_t { Sum, And, Or };
struct Member {
    std::uint32_t island = 0, level = 0;
    std::vector<Range> reads, writes;
    std::uint64_t salt = 0;
    bool leveled = false;
    std::uint32_t holds = UINT32_MAX;      ///< The slot that a member outside forces once.
    std::uint32_t component = UINT32_MAX;  ///< Its feedback loop.
    Op op = Op::Sum;
    /// It waits for these edges, of the first bit, and its writes are
    /// nonblocking. Otherwise it waits for any change of what it reads.
    std::vector<std::pair<std::uint32_t, k::Edge>> edges;
    std::uint64_t unknown = 0;  ///< The bits of the constant that are X or Z.
};
struct Watcher {
    /// Any change of a slot, or an edge of its first bit.
    std::vector<std::pair<std::uint32_t, k::Edge>> waits;
    std::uint64_t since = 0;   ///< When it starts to wait.
    std::uint32_t target = 0;  ///< The input it changes when it has run `after` times.
    std::uint32_t after = 0;
    std::uint32_t pause = 0;  ///< Every third time it rests for one step less than this.
    /// Bound waits are those of an always procedure. The others can be prepared.
    enum class Form : std::uint8_t { Event, Prepared, Bound } form = Form::Event;
    bool guarded = false;  ///< Its waits have a condition, which holds every other time.
    bool late = false;     ///< It changes the input with a nonblocking assignment.
};
struct Plan {
    std::uint32_t inputs = 0;
    std::vector<std::uint32_t> clocks;
    std::vector<k::Domain> slots;
    std::vector<Place> places;  ///< By slot; one word each when it is empty.
    std::vector<Member> members;
    std::vector<Watcher> watchers;
    std::vector<std::vector<std::pair<std::uint32_t, W4>>> steps;
    std::uint64_t interruptAt = 0;  ///< The evaluation of an ordinary member that is interrupted.
    std::uint32_t monitorAt = 0;    ///< The step before which $monitor starts; 0 for none.
    std::uint32_t monitored = 0;
    bool two = false;
    std::uint64_t maxRounds = 0;  ///< Of a feedback loop in one time step.
    std::uint64_t maxEvents = 0;  ///< In one time slot.
    [[nodiscard]] Place place(std::uint32_t slot) const {
        return places.empty() ? Place{} : places[slot];
    }
};

/// The bits that a range writes in its element, and their words.
struct Stored {
    std::uint32_t lsb = 0, width = 0;
    std::array<std::uint64_t, 8> words{};
};
Stored stored(const Plan& plan, const Range& range, W4 value) {
    const auto place = plan.place(range.slot);
    const auto copies = range.all ? place.copies : 1;
    const unsigned planes = plan.slots[range.slot] == k::Domain::Four ? 2 : 1;
    Stored result{place.shift + (range.all ? 0 : range.copy * kWidth) + range.lsb,
                  range.all ? copies * kWidth : range.width,
                  {}};
    for (std::uint32_t copy = 0; copy < copies; ++copy) {
        const auto at = copy * kWidth;
        k::writeField(result.words.data(), planes, at, range.width, value.a);
        if (planes == 2) k::writeField(result.words.data() + 1, planes, at, range.width, value.b);
    }
    return result;
}
/// The copy that a range names, in place.
W4 copyOf(const Plan& plan, const Range& range, const std::uint64_t* element) {
    const auto at = plan.place(range.slot).shift + range.copy * kWidth;
    const bool four = plan.slots[range.slot] == k::Domain::Four;
    return {k::readField(element, four ? 2 : 1, at, kWidth),
            four ? k::readField(element + 1, 2, at, kWidth) : 0};
}

struct Run;
struct Module;
struct Frame {
    Run* run = nullptr;
    std::uint32_t index = 0;
    k::ProcessId process = k::kNone;
    k::PreparedWait wait;
    std::uint32_t count = 0, asked = 0;
    bool resting = false;
};
// A context, so that a level function finds the run through its argument.
struct Run : k::Context {
    const Plan* plan = nullptr;
    const Module* module = nullptr;
    std::uint64_t levelEvaluations = 0;
    std::vector<k::SlotId> slots;
    std::vector<Frame> members, watchers;
    Frame driver, monitor;
    std::string log;
    volatile std::sig_atomic_t interrupt = 0;
    std::uint64_t evaluations = 0;
    std::string order;  ///< The members in the order in which they ran.

    void ran(std::uint32_t member) {
        order += std::to_string(scheduler().time()) + ':' + std::to_string(member) + ' ';
    }
    std::string values() {
        std::string text;
        for (const auto slot : slots) {
            const auto& layout = store().layout(slot);
            const auto* words = store().element(slot, 0);
            const std::uint32_t planes = layout.domain == k::Domain::Four ? 2 : 1;
            for (std::uint32_t i = 0; i < layout.elements * layout.elemWords; i += planes) {
                text += ' ' + std::to_string(words[i]);
                if (planes == 2 && words[i + 1]) text += '/' + std::to_string(words[i + 1]);
            }
        }
        return text;
    }
};

template <class Read> W4 evaluate(const Member& m, Read read) {
    W4 sum{m.salt, m.unknown};
    for (const auto& range : m.reads) {
        const W4 word = read(range);
        const auto a = (word.a >> range.lsb) & k::mask(range.width);
        const auto b = (word.b >> range.lsb) & k::mask(range.width);
        switch (m.op) {
            case Op::Sum:
                sum.a += a;
                sum.b ^= b;
                break;
            case Op::And: sum.a &= a | ~k::mask(range.width); break;
            case Op::Or: sum.a |= a; break;
        }
    }
    return sum;
}

void writeLive(Run& run, const Range& range, W4 value) {
    const auto at = stored(*run.plan, range, value);
    run.scheduler().write({run.slots[range.slot], range.elem, at.lsb, at.width}, at.words.data());
}

W4 readLive(Run& run, const Range& range) {
    return copyOf(*run.plan, range, run.store().element(run.slots[range.slot], range.elem));
}

kirima_status resumeMember(kirima_context*, void* raw) {
    auto& f = *static_cast<Frame*>(raw);
    auto& run = *f.run;
    const auto& m = run.plan->members[f.index];
    auto& s = run.scheduler();
    run.ran(f.index);
    if (!m.leveled && ++run.evaluations == run.plan->interruptAt) run.interrupt = 1;
    if (m.holds != UINT32_MAX && ++f.count == 3) {
        // A held slot sends the rest of the batch to the ordinary path.
        const k::SlotPart part{run.slots[m.holds], 0, 1, run.plan->place(m.holds).shift, kWidth};
        const std::uint64_t words[] = {5, 0};
        s.markHeld(part.slot, false, false);
        s.hold(k::Hold::Force, f.process, part);
        s.writeHeld(k::Hold::Force, f.process, {part.slot, 0, part.lsb, part.width}, words);
    }
    for (const auto& range : m.writes) {
        const auto value = evaluate(m, [&](const auto& read) { return readLive(run, read); });
        if (m.edges.empty()) {
            writeLive(run, range, value);
        } else {
            const auto at = stored(*run.plan, range, value);
            s.scheduleNba(f.process, {run.slots[range.slot], range.elem, at.lsb, at.width},
                          at.words.data(), 0);
        }
        if (s.ending()) return KIRIMA_STOP;
    }
    s.waitPrepared(f.process, f.wait);
    return KIRIMA_WAITING;
}

// --- The generated side, as emitLevels writes it ------------------------------

struct Module {
    std::vector<std::vector<std::uint32_t>> rows;
    std::vector<kirima_level_function_v3> functions;
    std::vector<std::uint32_t> first;
    std::vector<kirima_level_mark_v3> marks;
    kirima_level_module_v3 table{};
};

bool storeLeveled(kirima_level_batch_v3& b, const Range& range, W4 value) {
    const auto& run = static_cast<const Run&>(k::fromC(b.ctx));
    const auto& module = *run.module;
    const bool four = run.plan->slots[range.slot] == k::Domain::Four;
    const auto slot = run.slots[range.slot].index();
    if (!run.plan->place(range.slot).word()) {
        // The kernel turns X and Z into 0 for two-state execution.
        const auto at = stored(*run.plan, range, value);
        b.kernel->write(b.ctx, slot, range.elem, at.lsb, at.width, at.words.data());
        return !b.kernel->ending(b.ctx);
    }
    if (four && run.plan->two) value = {value.a & ~value.b, 0};
    const auto at = stored(*run.plan, range, value);
    const auto bits = k::mask(at.width) << at.lsb;
    const auto x = at.words[0] << at.lsb, y = four ? at.words[1] << at.lsb : 0;
    auto* words = b.domains[four] + b.offsets[slot];
    const auto changed = ((x ^ words[0]) & bits) | (four ? (y ^ words[1]) & bits : 0);
    if (!changed) {
        ++b.writes;
        return true;
    }
    if (b.direct[slot] != b.island && b.direct[slot] != KIRIMA_LEVEL_UNWATCHED) {
        b.kernel->write(b.ctx, slot, 0, at.lsb, at.width, at.words.data());
        return !b.kernel->ending(b.ctx);
    }
    ++b.writes;
    ++b.changes;
    words[0] = (words[0] & ~bits) | x;
    if (four) words[1] = (words[1] & ~bits) | y;
    for (auto i = module.first[slot]; i < module.first[slot + 1]; ++i)
        if (changed & module.marks[i].bits)
            b.ready[module.marks[i].function] |= module.marks[i].members;
    return true;
}

bool assignLeveled(kirima_level_batch_v3& b, const Range& range, W4 value) {
    const auto& run = static_cast<const Run&>(k::fromC(b.ctx));
    const bool four = run.plan->slots[range.slot] == k::Domain::Four;
    if (four && run.plan->two) value = {value.a & ~value.b, 0};
    const auto at = stored(*run.plan, range, value);
    auto& nba = b.nbas[b.nba_count++];
    nba = {at.words[0], four ? at.words[1] : 0, run.slots[range.slot].index(), range.elem, at.lsb,
           at.width};
    if (at.width > 64) {
        nba.a = b.word_count;
        for (std::size_t i = 0; i < std::size_t{k::wordsFor(at.width)} * (four ? 2 : 1); ++i)
            b.words[b.word_count++] = at.words[i];
    }
    return true;
}

template <std::size_t F> std::uint64_t level(kirima_level_batch_v3* b, std::uint64_t members) {
    auto& run = static_cast<Run&>(k::fromC(b->ctx));
    const auto& rows = run.module->rows[F];
    const bool cyclic = run.module->functions[F].kind == KIRIMA_LEVEL_CYCLIC;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto due = cyclic ? b->ready[F] & b->window : members;
        if (!((due >> i) & 1U)) continue;
        if (cyclic) b->member = static_cast<std::uint32_t>(i);
        ++run.levelEvaluations;
        run.ran(rows[i]);
        const auto& m = run.plan->members[rows[i]];
        const auto read = [&](const Range& range) {
            const auto slot = run.slots[range.slot];
            const bool four = run.plan->slots[range.slot] == k::Domain::Four;
            return copyOf(*run.plan, range,
                          b->domains[four] + b->offsets[slot.index()] +
                              std::uint64_t{range.elem} * run.store().layout(slot).elemWords);
        };
        for (const auto& range : m.writes)
            if (!(m.edges.empty() ? storeLeveled : assignLeveled)(*b, range, evaluate(m, read)))
                return cyclic ? b->done : members & ~(UINT64_MAX << i);
        if (!cyclic) continue;
        b->ready[F] &= ~(UINT64_C(1) << i);
        b->done |= UINT64_C(1) << i;
    }
    return cyclic ? b->done : members;
}
template <std::size_t... F> constexpr auto levelTable(std::index_sequence<F...>) {
    return std::array{&level<F>...};
}
constexpr std::size_t kFunctions = 64;
constexpr auto kLevels = levelTable(std::make_index_sequence<kFunctions>{});

Module moduleFor(const Plan& plan, std::size_t perFunction) {
    Module module;
    std::vector<std::uint32_t> order;
    for (std::uint32_t i = 0; i < plan.members.size(); ++i)
        if (plan.members[i].leveled) order.push_back(i);
    const auto kind = [&](auto i) -> std::uint32_t {
        if (!plan.members[i].edges.empty()) return KIRIMA_LEVEL_CLOCKED;
        return plan.members[i].component != UINT32_MAX ? KIRIMA_LEVEL_CYCLIC : KIRIMA_LEVEL_PLAIN;
    };
    std::ranges::stable_sort(order, {}, [&](auto i) {
        return std::tuple{plan.members[i].island, plan.members[i].level, kind(i)};
    });
    std::vector<std::map<std::pair<std::uint32_t, std::uint64_t>, std::uint64_t>> marks(
        plan.slots.size());
    for (const auto i : order) {
        const auto& m = plan.members[i];
        if (module.functions.empty() || module.functions.back().island != m.island ||
            module.functions.back().level != m.level || module.functions.back().kind != kind(i) ||
            module.rows.back().size() == perFunction) {
            if (module.functions.size() == kFunctions) return {};
            module.functions.push_back(
                {m.island, m.level, 0, kind(i), nullptr, kLevels[module.functions.size()], 0, 0});
            module.rows.emplace_back();
        }
        const auto f = static_cast<std::uint32_t>(module.functions.size() - 1);
        const auto bit = UINT64_C(1) << module.rows.back().size();
        module.rows.back().push_back(i);
        if (!m.edges.empty()) {
            auto& function = module.functions.back();
            function.nbas += static_cast<std::uint32_t>(m.writes.size());
            for (const auto& range : m.writes)
                function.words += 2 * k::wordsFor(plan.place(range.slot).width());
            continue;
        }
        std::map<std::uint32_t, std::uint64_t> bits;
        for (const auto& range : m.reads)
            if (const auto place = plan.place(range.slot); place.word())
                bits[range.slot] |= range.all
                                        ? k::mask(place.width())
                                        : k::mask(range.width)
                                              << (place.shift + range.copy * kWidth + range.lsb);
        for (const auto& [slot, changed] : bits)
            marks[slot][{f, changed}] |= bit;
    }
    for (std::size_t f = 0; f < module.rows.size(); ++f) {
        module.functions[f].members = module.rows[f].data();
        module.functions[f].member_count = static_cast<std::uint32_t>(module.rows[f].size());
    }
    // The slots of a run are added in the order of the plan's.
    for (const auto& slot : marks) {
        module.first.push_back(static_cast<std::uint32_t>(module.marks.size()));
        for (const auto& [key, members] : slot)
            module.marks.push_back({key.second, members, key.first});
    }
    module.first.push_back(static_cast<std::uint32_t>(module.marks.size()));
    module.marks.push_back({});  // The table is there without a mark, too.
    return module;
}

void publish(Module& module) {
    module.table.function_count = static_cast<std::uint32_t>(module.functions.size());
    module.table.slot_count = static_cast<std::uint32_t>(module.first.size() - 1);
    module.table.functions = module.functions.data();
    module.table.first = module.first.data();
    module.table.marks = module.marks.data();
}

// --- Processes outside the islands --------------------------------------------

std::vector<k::WaitItem> watched(Run& run, Frame& f) {
    const auto& w = run.plan->watchers[f.index];
    std::vector<k::WaitItem> items;
    items.reserve(w.waits.size());
    for (const auto& [slot, edge] : w.waits) {
        k::WaitItem item{{.slot = run.slots[slot]}, edge};
        if (edge != k::Edge::Any)
            item.part = {run.slots[slot], 0, 1, run.plan->place(slot).shift, 1};
        if (w.guarded) {
            item.guard = [](kirima_context*, void* raw) -> std::int32_t {
                return static_cast<Frame*>(raw)->asked++ % 2;
            };
            item.guardFrame = &f;
        }
        items.push_back(item);
    }
    return items;
}

kirima_status resumeWatcher(kirima_context*, void* raw) {
    auto& f = *static_cast<Frame*>(raw);
    auto& run = *f.run;
    auto& s = run.scheduler();
    const auto& w = run.plan->watchers[f.index];
    if (std::exchange(f.resting, false)) {
        // It waits again.
    } else if (f.count++) {
        run.log += std::to_string(f.index) + '@' + std::to_string(s.time()) + run.values() + '\n';
        if (f.count == w.after) {
            const W4 value{(std::uint64_t{f.count} * 3 + s.time()) & k::mask(kWidth), 0};
            const Range target{w.target, 0, kWidth};
            const auto at = stored(*run.plan, target, value);
            if (w.late)
                s.scheduleNba(f.process, {run.slots[w.target], 0, at.lsb, at.width},
                              at.words.data(), 0);
            else
                writeLive(run, target, value);
        }
        if (w.pause && f.count % 3 == 0) {
            f.resting = true;
            s.waitDelay(f.process, w.pause - 1);
            return KIRIMA_WAITING;
        }
    } else if (s.time() < w.since) {
        f.count = 0;
        s.waitDelay(f.process, w.since - s.time());
        return KIRIMA_WAITING;
    }
    if (w.form == Watcher::Form::Event)
        s.waitEvent(f.process, watched(run, f));
    else
        s.waitPrepared(f.process, f.wait);
    return KIRIMA_WAITING;
}

kirima_status showMonitor(kirima_context*, void* raw) {
    auto& run = *static_cast<Frame*>(raw)->run;
    run.log += "monitor@" + std::to_string(run.scheduler().time()) + run.values() + '\n';
    return KIRIMA_DONE;
}

kirima_status resumeDriver(kirima_context*, void* raw) {
    auto& f = *static_cast<Frame*>(raw);
    auto& run = *f.run;
    if (f.count) {
        if (f.count > run.plan->steps.size()) return KIRIMA_DONE;
        const k::SlotPart part{.slot = run.slots[run.plan->monitored]};
        if (f.count == run.plan->monitorAt)
            run.scheduler().setMonitor(run.monitor.process, {&part, 1});
        for (const auto& [slot, value] : run.plan->steps[f.count - 1])
            writeLive(run, {.slot = slot, .lsb = 0, .width = kWidth, .all = value.a % 2 != 0},
                      value);
    }
    ++f.count;
    run.scheduler().waitDelay(f.process, 1);
    return KIRIMA_WAITING;
}

struct Result {
    std::string log, order, counters, values, note;
    std::uint64_t leveled = 0;
    bool agrees = true;
    k::EndReason end{};
};

Result simulate(const Plan& plan, const Module* module) {
    Run run;
    run.plan = &plan;
    run.module = module;
    auto& s = run.scheduler();
    run.store().setApproximateTwoState(plan.two);
    s.setLimits({.maxSlotEvents = plan.maxEvents, .maxSccIter = plan.maxRounds});
    for (std::uint32_t i = 0; i < plan.slots.size(); ++i)
        run.slots.push_back(run.store().add(plan.slots[i], plan.place(i).width(),
                                            plan.place(i).elements, k::Init::Zero));
    run.members.resize(plan.members.size());
    run.watchers.resize(plan.watchers.size());
    if (plan.interruptAt) s.setInterruptFlag(&run.interrupt);
    std::vector<k::ProcessId> rows;
    for (std::uint32_t i = 0; i < plan.members.size(); ++i) {
        const auto& m = plan.members[i];
        auto& f = run.members[i];
        f = {&run, i, k::kNone, {}, 0};
        f.process = s.addIslandMember(&resumeMember, &f, m.island, m.level, !m.edges.empty(), false,
                                      m.component);
        std::vector<k::WaitItem> items;
        items.reserve(m.reads.size() + m.edges.size());
        for (const auto& [slot, edge] : m.edges)
            items.push_back({{run.slots[slot], 0, 1, plan.place(slot).shift, 1}, edge});
        if (m.edges.empty())
            for (const auto& range : m.reads) {
                k::SlotPart part{.slot = run.slots[range.slot]};
                const auto lsb = plan.place(range.slot).shift + range.copy * kWidth + range.lsb;
                if (!range.all) part = {run.slots[range.slot], range.elem, 1, lsb, range.width};
                items.push_back({part, k::Edge::Any});
            }
        f.wait = s.prepareWait(items);
        s.bindPreparedWait(f.process, f.wait);
        rows.push_back(f.process);
    }
    for (std::uint32_t i = 0; i < plan.watchers.size(); ++i) {
        auto& f = run.watchers[i];
        f = {&run, i, k::kNone, {}, 0};
        f.process = s.addProcess(&resumeWatcher, &f, k::Group::Active);
        if (plan.watchers[i].form != Watcher::Form::Event) f.wait = s.prepareWait(watched(run, f));
        if (plan.watchers[i].form == Watcher::Form::Bound) s.bindPreparedWait(f.process, f.wait);
        s.start(f.process);
    }
    run.driver = {&run, 0, k::kNone, {}, 0};
    run.driver.process = s.addProcess(&resumeDriver, &run.driver, k::Group::Active);
    s.start(run.driver.process);
    run.monitor = {&run, 0, k::kNone, {}, 0};
    run.monitor.process = s.addProcess(&showMonitor, &run.monitor, k::Group::Active);
    for (const auto& f : run.members)
        s.start(f.process);
    Result result;
    if (module) {
        s.bindLevels(module->table, rows, [](void*) { return true; }, nullptr, true);
        s.enableFusedEvals();
    }
    result.end = s.run();
    // A run that ends early may not have looked at the tables while it could.
    if (module && result.end != k::EndReason::ZeroTimeLimit) result.agrees = s.levelsAgree();
    std::uint64_t counted = 0;
    for (const auto& f : run.members)
        counted += s.fusedEvals(f.process);
    EXPECT_EQ(counted, run.levelEvaluations);
    result.leveled = run.levelEvaluations;
    result.log = run.log;
    result.order = run.order;
    result.counters = run.counters().toJson();
    result.values = run.values();
    result.note = s.endNote();
    return result;
}

/// Registers of one or two clocks, which are inputs or come from a member, and
/// members that read them, also of the other islands.
void addClocked(std::mt19937_64& random, Plan& plan, std::uint32_t islands,
                std::vector<std::pair<std::uint32_t, std::uint32_t>>& written) {
    const auto below = [&](std::uint64_t n) { return static_cast<std::uint32_t>(random() % n); };
    const auto add = [&](std::uint32_t level, std::uint32_t island) {
        plan.slots.push_back(below(3) ? k::Domain::Four : k::Domain::Two);
        written.push_back({level, island});
        return static_cast<std::uint32_t>(plan.slots.size() - 1);
    };
    written.resize(plan.slots.size(), {0, UINT32_MAX});
    const auto range = [&](std::uint32_t slot) {
        const auto lsb = below(2) ? 0 : below(kWidth);
        return Range{slot, lsb, lsb ? 1 + below(kWidth - lsb) : kWidth};
    };
    std::vector<std::uint32_t> registers;
    for (auto n = 1 + below(5); n; --n)
        registers.push_back(add(0, UINT32_MAX));
    std::vector<std::uint32_t> sources;
    for (auto clocks = 1 + below(2); clocks; --clocks) {
        const auto island = below(islands);
        // The second time, the same clock can wake registers without functions.
        const bool same = !sources.empty() && below(4) == 0;
        if (!same) sources.clear();
        for (auto n = same ? 0 : 1 + below(2); n; --n)
            sources.push_back(below(2) ? below(plan.inputs) : below(plan.slots.size()));
        plan.clocks.insert(plan.clocks.end(), sources.begin(), sources.end());
        for (auto n = 2 + below(12); n; --n) {
            Member m;
            m.island = island;
            m.salt = random() & 0xff;
            m.leveled = !same && below(8) != 0;
            for (const auto source : sources) {
                if (!m.edges.empty() && below(2)) break;
                m.edges.emplace_back(source, below(6)   ? k::Edge::Pos
                                             : below(3) ? k::Edge::Neg
                                                        : k::Edge::Both);
                if (written[source].second == island)
                    m.level = std::max(m.level, written[source].first + 1);
            }
            for (auto r = below(3); r; --r)
                m.reads.push_back(range(below(plan.slots.size())));
            for (auto w = 1 + below(3); w; --w)
                m.writes.push_back(range(registers[below(registers.size())]));
            plan.members.push_back(std::move(m));
        }
    }
    for (auto n = below(12); n; --n) {
        Member m;
        m.island = below(islands);
        m.salt = random() & 0xff;
        m.leveled = below(6) != 0;
        m.reads = {range(registers[below(registers.size())])};
        if (below(2)) m.reads.push_back(range(below(plan.slots.size())));
        for (const auto& r : m.reads)
            if (written[r.slot].second == m.island)
                m.level = std::max(m.level, written[r.slot].first + 1);
        const auto level = m.level, island = m.island;
        m.writes = {{add(level, island), 0, kWidth}};
        plan.members.push_back(std::move(m));
    }
}

Plan randomPlan(std::mt19937_64& random) {
    const auto below = [&](std::uint64_t n) { return static_cast<std::uint32_t>(random() % n); };
    Plan plan;
    plan.two = below(3) == 0;
    plan.inputs = 2 + below(3);
    const auto addSlot = [&] {
        plan.slots.push_back(below(3) ? k::Domain::Four : k::Domain::Two);
        return static_cast<std::uint32_t>(plan.slots.size() - 1);
    };
    for (std::uint32_t i = 0; i < plan.inputs; ++i)
        addSlot();
    const auto islands = 1 + below(2);
    const auto count = 4 + below(24);
    // The level of the member that writes a slot, by slot, and its island.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> written(plan.slots.size(),
                                                                 {0, UINT32_MAX});
    std::vector<Range> halves;  // Upper halves whose slot has a writer of the lower one.
    std::uint32_t loops = 0;
    plan.maxRounds = 1 + below(24);
    for (std::uint32_t i = 0; i < count; ++i) {
        Member m;
        m.island = below(islands);
        m.salt = random() & 0xff;
        m.leveled = below(4) != 0;
        for (auto n = 1 + below(3); n; --n) {
            const auto slot = below(plan.slots.size());
            const auto lsb = below(3) ? 0 : below(kWidth);
            m.reads.push_back({slot, lsb, lsb ? 1 + below(kWidth - lsb) : kWidth});
            if (written[slot].second == m.island)
                m.level = std::max(m.level, written[slot].first + 1);
        }
        const auto write = [&](Range range) {
            m.writes.push_back(range);
            written.resize(plan.slots.size(), {0, UINT32_MAX});
            written[range.slot] = {m.level, m.island};
        };
        // A feedback loop: neighbours of one level that read what they write.
        if (below(6) == 0) {
            const auto first = static_cast<std::uint32_t>(plan.slots.size());
            const auto size = 1 + below(5);
            for (std::uint32_t n = 0; n < size; ++n) {
                addSlot();
                written.push_back({m.level, m.island});
            }
            for (std::uint32_t n = 0; n < size; ++n) {
                auto next = m;
                next.component = loops;
                next.leveled = below(4) != 0;
                next.op = below(12) ? below(2) ? Op::And : Op::Or : Op::Sum;
                next.salt = next.op == Op::And ? 0xff : random() & 0x11;
                for (auto r = 1 + below(2); r; --r)
                    next.reads.push_back({first + below(size), 2 * below(2), 6});
                next.writes = {{first + n, 0, kWidth}};
                if (below(4) == 0) next.writes.insert(next.writes.begin(), {first + n, 1, 3});
                plan.members.push_back(std::move(next));
            }
            ++loops;
            continue;
        }
        const auto half = halves.empty() || below(2) ? halves.end() : halves.begin();
        // The two writers of a slot are of one level, and the second reads only
        // older slots: no design has a loop.
        if (half != halves.end() && written[half->slot].second == m.island &&
            written[half->slot].first == m.level &&
            std::ranges::all_of(m.reads, [&](const auto& r) { return r.slot < half->slot; })) {
            write(*half);
            halves.erase(half);
        } else if (below(3)) {
            write({addSlot(), 0, kWidth});
        } else {
            const auto slot = addSlot();
            write({slot, 0, 4});
            halves.push_back({slot, 4, 4});
        }
        if (below(4) == 0) write({addSlot(), below(4), 3});
        // A body that reads what it writes does not wait while it runs.
        if (below(4) == 0) m.reads.push_back(m.writes[below(m.writes.size())]);
        plan.members.push_back(std::move(m));
    }
    if (below(3)) addClocked(random, plan, islands, written);
    // A register can make its own clock and never settle.
    plan.maxEvents = below(4) ? 400 : 5 + below(100);
    for (auto& m : plan.members)
        if (!m.leveled && below(12) == 0) m.holds = below(plan.slots.size());
    for (auto n = below(4); n; --n) {
        Watcher w;
        for (auto r = 1 + below(3); r; --r) {
            const bool clock = !plan.clocks.empty() && below(2);
            constexpr k::Edge edges[] = {k::Edge::Pos, k::Edge::Neg, k::Edge::Both};
            w.waits.emplace_back(clock ? plan.clocks[below(plan.clocks.size())]
                                       : below(plan.slots.size()),
                                 below(2) ? k::Edge::Any : edges[below(3)]);
        }
        w.pause = below(3) ? 0 : 1 + below(3);
        w.form = std::array{Watcher::Form::Event, Watcher::Form::Prepared,
                            Watcher::Form::Bound}[below(3)];
        w.guarded = w.form == Watcher::Form::Event && below(4) == 0;
        w.late = below(3) == 0;
        w.since = below(3) ? 0 : 1 + below(12);
        w.target = below(plan.inputs);
        w.after = below(2) ? 0 : 2 + below(6);
        plan.watchers.push_back(std::move(w));
    }
    for (auto n = 6 + below(14); n; --n) {
        auto& step = plan.steps.emplace_back();
        for (auto writes = 1 + below(3); writes; --writes)
            step.push_back(
                {below(plan.inputs), W4{random() & 0xff, below(3) ? 0 : random() & 0xff}});
    }
    // Some slots are wider than a word, or arrays.
    if (below(3)) {
        for (std::size_t i = 0; i < plan.slots.size(); ++i) {
            constexpr std::uint32_t copies[] = {1, 2, 8, 9, 17, 20};
            plan.places.push_back(
                below(2) ? Place{}
                         : Place{copies[below(6)], below(2) ? 0 : below(20), 1 + below(3)});
        }
        const auto choose = [&](Range& range) {
            const auto place = plan.places[range.slot];
            range.copy = below(3) ? 0 : below(place.copies);
            range.elem = below(3) ? 0 : below(place.elements);
            range.all = range.width == kWidth && !place.word() && below(3) == 0;
        };
        for (auto& m : plan.members) {
            std::ranges::for_each(m.reads, choose);
            std::ranges::for_each(m.writes, choose);
        }
    }
    if (below(4) == 0)
        for (auto& m : plan.members)
            if (m.component == UINT32_MAX && below(4) == 0) m.unknown = random() & 0xff;
    if (below(8) == 0) plan.interruptAt = 1 + below(30);
    if (below(6) == 0) {
        plan.monitorAt = 1 + below(plan.steps.size());
        plan.monitored = !plan.clocks.empty() && below(3) ? plan.clocks[below(plan.clocks.size())]
                                                          : below(plan.slots.size());
    }
    return plan;
}

/// The text around the first difference, which gtest would cut off.
std::string difference(const std::string& a, const std::string& b) {
    const auto at = static_cast<std::size_t>(std::ranges::mismatch(a, b).in1 - a.begin());
    const auto from = at < 160 ? 0 : at - 160;
    return a.substr(from, 240) + "\nagainst\n" + b.substr(std::min(from, b.size()), 240);
}

TEST(LevelFunctions, RandomDesignsMatchTheHeap) {
    std::mt19937_64 random(kirimasim::test::fuzzSeed(213813));
    const auto rounds = 10000 * kirimasim::test::fuzzScale();
    std::uint64_t used = 0, events = 0, unsettled = 0;
    for (std::uint64_t round = 0; round < rounds; ++round) {
        SCOPED_TRACE(round);
        const auto plan = randomPlan(random);
        auto module = moduleFor(plan, 1 + random() % 64);
        if (module.functions.empty()) continue;
        publish(module);
        const auto heap = simulate(plan, nullptr);
        const auto levels = simulate(plan, &module);
        EXPECT_TRUE(levels.agrees);
        EXPECT_EQ(heap.end, levels.end);
        EXPECT_EQ(heap.note, levels.note);
        ASSERT_TRUE(heap.order == levels.order) << difference(heap.order, levels.order);
        ASSERT_TRUE(heap.log == levels.log) << difference(heap.log, levels.log);
        ASSERT_TRUE(heap.counters == levels.counters) << difference(heap.counters, levels.counters);
        ASSERT_EQ(heap.values, levels.values);
        used += levels.leveled > 0;
        unsettled += !heap.note.empty();
        events += static_cast<std::uint64_t>(std::ranges::count(heap.log, '\n'));
    }
    // The comparison would say nothing about designs that never got there.
    EXPECT_GT(used * 10, rounds * 7);
    EXPECT_GT(events, rounds);
    EXPECT_GT(unsettled * 50, rounds);
    EXPECT_LT(unsettled * 2, rounds);
}

/// in -> a, b (level 0) -> c (level 1), all in one island.
Plan smallPlan() {
    Plan plan;
    plan.inputs = 1;
    plan.slots.assign(4, k::Domain::Four);
    plan.members = {{0, 0, {{0, 0, 8}}, {{1, 0, 8}}, 1, true},
                    {0, 0, {{0, 2, 3}}, {{2, 0, 8}}, 2, true},
                    {0, 1, {{1, 0, 8}, {2, 0, 4}}, {{3, 0, 8}}, 3, true}};
    plan.watchers.push_back({.waits = {{3, k::Edge::Any}}});
    for (std::uint64_t i = 1; i < 6; ++i)
        plan.steps.push_back({{0, W4{i * 37 % 256, 0}}});
    return plan;
}

TEST(LevelFunctions, DisagreeingTablesKeepTheOrdinaryEntries) {
    const auto plan = smallPlan();
    const auto heap = simulate(plan, nullptr);
    using Change = void (*)(Module&);
    const std::pair<const char*, Change> changes[] = {
        {"mark missing", [](Module& m) { m.marks[0].members = 0; }},
        {"mark of another member", [](Module& m) { m.marks[0].members ^= 3; }},
        {"mark of other bits", [](Module& m) { m.marks[0].bits >>= 1; }},
        {"mark of an unknown function", [](Module& m) { m.marks[0].function = 9; }},
        {"positions out of order", [](Module& m) { m.first[0] = 5; }},
        {"level", [](Module& m) { m.functions[0].level = 1; }},
        {"loop", [](Module& m) { m.functions[0].kind = KIRIMA_LEVEL_CYCLIC; }},
        {"clocked", [](Module& m) { m.functions[0].kind = KIRIMA_LEVEL_CLOCKED; }},
        {"island", [](Module& m) { m.functions[0].island = 4; }},
        {"order of members", [](Module& m) { std::swap(m.rows[0][0], m.rows[0][1]); }},
        {"member twice", [](Module& m) { m.rows[0][1] = m.rows[0][0]; }},
        {"unknown member", [](Module& m) { m.rows[0][0] = 77; }},
        {"no members", [](Module& m) { m.functions[1].member_count = 0; }},
        {"too many members", [](Module& m) { m.functions[1].member_count = 65; }},
        {"no entry", [](Module& m) { m.functions[1].evaluate = nullptr; }},
        {"order of functions", [](Module& m) { std::swap(m.functions[0], m.functions[1]); }},
        {"slots", [](Module& m) { m.table.slot_count = 1000; }},
        {"no functions", [](Module& m) { m.table.function_count = 0; }},
    };
    auto same = moduleFor(plan, 64);
    publish(same);
    const auto levels = simulate(plan, &same);
    EXPECT_TRUE(levels.agrees);
    EXPECT_GT(levels.leveled, 0U);
    EXPECT_EQ(levels.log, heap.log);
    for (const auto& [name, change] : changes) {
        SCOPED_TRACE(name);
        auto module = moduleFor(plan, 64);
        publish(module);
        change(module);
        const auto result = simulate(plan, &module);
        EXPECT_FALSE(result.agrees);
        EXPECT_EQ(result.leveled, 0U);
        EXPECT_EQ(result.log, heap.log);
        EXPECT_EQ(result.counters, heap.counters);
    }
}

// An island whose table disagrees leaves the other islands their functions.
TEST(LevelFunctions, IslandsAreDeclinedOneByOne) {
    auto plan = smallPlan();
    auto second = plan.members;
    for (auto& m : second) {
        m.island = 1;
        for (auto& range : m.reads)
            range.slot += 4;
        for (auto& range : m.writes)
            range.slot += 4;
        plan.members.push_back(m);
    }
    plan.slots.resize(8, k::Domain::Two);
    // The islands wake one after the other.
    for (const auto steps = plan.steps; auto step : steps) {
        step[0].first = 4;
        plan.steps.push_back(step);
    }
    auto module = moduleFor(plan, 64);
    publish(module);
    const auto both = simulate(plan, &module);
    // The last mark belongs to the second island.
    module.marks[module.marks.size() - 2].bits = 1;
    const auto one = simulate(plan, &module);
    const auto heap = simulate(plan, nullptr);
    EXPECT_TRUE(both.agrees);
    EXPECT_FALSE(one.agrees);
    EXPECT_GT(one.leveled, 0U);
    EXPECT_EQ(one.leveled * 2, both.leveled);
    EXPECT_EQ(one.log, heap.log);
    EXPECT_EQ(one.counters, heap.counters);
}

}  // namespace
