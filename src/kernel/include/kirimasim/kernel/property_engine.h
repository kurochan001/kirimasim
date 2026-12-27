// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace kirimasim::kernel {

/// The numbers of the rows of a table, found by the content of a row. It is
/// an open hash table that holds the numbers alone, so a row is stored once,
/// and nothing goes through it in its order.
class RowIndex {
public:
    static constexpr std::uint32_t kNone = UINT32_MAX;
    /// The number of a row with this hash that `same` holds for, or kNone.
    template <typename Same> std::uint32_t find(std::uint32_t hash, Same&& same) const {
        if (slots_.empty()) return kNone;
        for (auto at = hash & (slots_.size() - 1);; at = (at + 1) & (slots_.size() - 1)) {
            const auto& slot = slots_[at];
            if (slot.row == kNone || (slot.hash == hash && same(slot.row))) return slot.row;
        }
    }
    /// Adds a row that find() does not give.
    void add(std::uint32_t hash, std::uint32_t row) {
        if (2 * (used_ + 1) > slots_.size()) {
            const std::vector<Slot> old = std::exchange(
                slots_, std::vector<Slot>(std::max<std::size_t>(16, 2 * slots_.size())));
            for (const auto& slot : old)
                if (slot.row != kNone) place(slot);
        }
        place({hash, row});
        ++used_;
    }
    void clear() {
        slots_.clear();
        used_ = 0;
    }

private:
    struct Slot {
        std::uint32_t hash = 0, row = kNone;
    };
    void place(Slot slot) {
        auto at = slot.hash & (slots_.size() - 1);
        while (slots_[at].row != kNone)
            at = (at + 1) & (slots_.size() - 1);
        slots_[at] = slot;
    }
    std::vector<Slot> slots_;  ///< A power of two of them, at most half used.
    std::size_t used_ = 0;
};

/// The operators of a concurrent property program in source form
/// (SIR_SPEC, "A module-scope concurrent property"; IEEE 1800-2023 16.9 and
/// 16.12). The first group builds sequences, the second properties.
enum class PropertyOp : std::uint8_t {
    Bool,            ///< predicate `pred`, `negated` for its complement
    True,            ///< 1'b1
    Delay,           ///< left ##[lo:hi] right
    Repeat,          ///< left[*lo:hi]
    Goto,            ///< pred[->lo:hi]
    NonConsecutive,  ///< pred[=lo:hi]
    And,             ///< left and right
    Or,              ///< left or right
    Intersect,       ///< left intersect right
    Within,          ///< left within right
    Throughout,      ///< pred throughout right
    FirstMatch,      ///< first_match(left)
    Sequence,        ///< a sequence property; `strong` for strong(left)
    Not,
    PropAnd,
    PropOr,
    Implies,
    Iff,
    Overlapped,               ///< left |-> right
    NonOverlapped,            ///< left |=> right
    FollowedBy,               ///< left #-# right
    NonOverlappedFollowedBy,  ///< left #=# right
    If,                       ///< if (pred) left [else right]
    Nexttime,                 ///< nexttime[lo] left; `strong` for s_nexttime
    Always,                   ///< always[lo:hi] left
    Eventually,               ///< eventually[lo:hi] left
    Until,                    ///< left until right; `with` for until_with
    AcceptOn,                 ///< sync_accept_on(pred) left; `async` for accept_on
    RejectOn,                 ///< sync_reject_on(pred) left; `async` for reject_on
    Named,                    ///< left, which Again of the same `lo` begins again
    Again,                    ///< the property Named `lo` around it (16.12.17)
    // Local variables (16.10, 16.11, 16.13.6; F.5.4, F.5.5).
    Assign,  ///< (1, local lo = item pred): a sequence of length one
    Call,    ///< (1, call pred): a sequence of length one that calls
    Scope,   ///< locals lo to hi declared around the sequence left
    Detect,  ///< the detector of sequence left, its end points in locals lo and hi; then right
    /// A sequence of length one: the matches of the detector whose end point
    /// is local lo, each giving the locals that flow out of it (16.10).
    Ends,
};

inline constexpr std::uint64_t kPropertyUnbounded = UINT64_MAX;
/// The most clocks of one program (16.13).
inline constexpr std::uint32_t kPropertyMaxClocks = 64;

/// One node of a program. Children are indices of earlier nodes; the last
/// node is the root.
struct PropertyNode {
    PropertyOp op = PropertyOp::True;
    std::uint32_t pred = 0;
    std::uint32_t left = 0, right = 0;
    bool hasRight = false;  ///< If: an else branch
    bool negated = false;
    bool strong = false;
    bool with = false;
    bool async = false;
    std::uint64_t lo = 0, hi = 0;
    std::uint32_t clock = 0;  ///< Its clock; for Detect, the one that reads the matches.
};

/// The attempts of one concurrent property, stepped once per clock event.
/// A program on several clocks is stepped at each instant at which one of them
/// ticks, and a node waits while its own does not (16.13, F.5.1). With an
/// asynchronous abort, it is also stepped with no tick at a time step in which
/// a condition of `asyncAborts` holds (16.12.14).
/// An attempt is a residual property, rewritten with the sampled values of
/// each event (ASSERTION_COVERAGE_SPEC, "Sequences and properties").
/// Attempts that reach the same residual share it.
///
/// With local variables, a residual carries the local variable contexts of
/// its threads (F.5.5): a valuation is a word whose bit i says that local i
/// is assigned, then each local's chunks as a and b words.
class PropertyEngine {
public:
    enum class Outcome : std::uint8_t { Pass, Vacuous, Fail };
    struct Resolved {
        std::uint64_t attempt = 0;
        Outcome outcome = Outcome::Pass;
        /// The valuation the attempt began with; empty for one without.
        std::vector<std::uint64_t> captured{};
    };
    /// The attempts that begin at a clock event.
    struct Starts {
        std::size_t plain = 0;  ///< Without captured values.
        /// One attempt for each: the valuation it begins with, the values a
        /// procedural assertion had when it was reached (16.14.6.1).
        std::span<const std::vector<std::uint64_t>> captured{};
        /// Only these attempts step. Their instances matured after the
        /// clock event of the same time step (16.14.6).
        bool late = false;
        std::size_t count() const { return plain + captured.size(); }
    };
    using Test = bool (*)(void*, std::uint32_t);
    /// A predicate under a valuation.
    using TestIn = bool (*)(void*, std::uint32_t, std::span<const std::uint64_t>);
    /// The value of an assignment item under a valuation, in the chunks of
    /// its local.
    using Apply = void (*)(void*, std::uint32_t, std::span<const std::uint64_t>,
                           std::span<std::uint64_t>);
    struct Hooks {
        Test test = nullptr;
        TestIn testIn = nullptr;
        Apply apply = nullptr;
        void* context = nullptr;
        /// The clocks that tick at this instant, a bit for each.
        std::uint64_t ticks = ~std::uint64_t{0};
    };
    /// A subroutine call of a match item that an attempt reached at this
    /// event, with the valuation its arguments read (16.11).
    struct Call {
        std::uint64_t attempt = 0;
        std::uint32_t item = 0;
        std::vector<std::uint64_t> valuation;
    };
    /// What one attempt did at this event, for VPI (39.4.2; VPI_SPEC.md,
    /// "Callbacks and controls of assertions").
    struct Step {
        std::uint64_t attempt = 0;
        /// The predicates it read, in their order, and whether each let it
        /// go on.
        std::vector<std::pair<std::uint32_t, bool>> read;
        /// 0 before its first event, 1 when it has succeeded, or else the
        /// number of what is left of it. A failure goes nowhere.
        std::uint32_t from = 0, to = 0;
        /// It ended without the match that `cover sequence` looks for.
        bool unmatched = false;
    };

    static constexpr std::size_t kNodeLimit = 65536;
    static constexpr std::uint32_t kMaxLocals = 64;

    /// Nullopt when the program is malformed. With `matches`, the root is a
    /// sequence whose every match resolves as a pass (`cover sequence`).
    /// `nodeLimit` bounds the live residual nodes (kNodeLimit in a run).
    /// `localChunks` gives the 64-bit chunks of each local variable.
    static std::optional<PropertyEngine> compile(std::span<const PropertyNode> program,
                                                 std::uint32_t predicates, bool matches,
                                                 std::size_t nodeLimit = kNodeLimit,
                                                 std::span<const std::uint32_t> localChunks = {},
                                                 std::uint32_t clocks = 1);

    /// One clock event: begins the attempts of `starts`, steps every live
    /// attempt with the predicates `test` gives, and appends what resolves,
    /// oldest attempt first. False when the live residuals pass the limit.
    bool step(Test test, void* context, bool start, std::vector<Resolved>& out) {
        return step(Hooks{test, nullptr, nullptr, context}, Starts{start ? 1U : 0U}, out, nullptr);
    }
    /// The same with local variables; appends the calls the attempts reach,
    /// oldest attempt first, and with `steps` what each attempt did.
    bool step(const Hooks& hooks, const Starts& starts, std::vector<Resolved>& out,
              std::vector<Call>* calls, std::vector<Step>* steps = nullptr);
    /// A clock event at which no attempt steps: only the detectors of the
    /// sequence methods do (16.13.6).
    bool idle(const Hooks& hooks);
    /// Ends every live attempt; returns how many there were.
    std::size_t disableAll();
    bool live(std::uint64_t attempt) const;
    /// Ends one attempt; false when it is not live.
    bool disable(std::uint64_t attempt);
    bool detects() const { return !detectors_.empty(); }
    /// The conditions of the asynchronous aborts.
    std::span<const std::uint32_t> asyncAborts() const { return asyncAborts_; }
    std::size_t live() const { return attempts_.size(); }
    std::vector<std::uint64_t> liveAttempts() const;
    /// The attempt number the next attempt started takes.
    std::uint64_t nextAttempt() const { return serial_; }
    /// The number of the oldest live attempt; nextAttempt() with none.
    std::uint64_t oldestAttempt() const {
        return attempts_.empty() ? serial_ : attempts_.front().serial;
    }
    /// The most distinct residuals the live attempts held after one event.
    std::size_t residualsPeak() const { return residualsPeak_; }
    std::size_t nodes() const { return nodes_.size(); }

private:
    enum class Kind : std::uint8_t {
        SEmpty,
        SEps,
        SBool,
        STrue,
        SCat,
        SFuse,
        SOr,
        SIsect,
        SFirst,
        SRep,
        TrueV,
        TrueN,
        FalseV,
        FalseN,
        PSeq,
        PNot,
        PAnd,
        POr,
        PImp,
        PImplies,
        PIff,
        PIf,
        PShift,
        PAlways,
        PEventually,
        PUntil,
        PAccept,
        PReject,
        PAgain,  ///< The code of the property lo, begun with env
        PMark,
        PThen,
        PElse,
        PUntilStep,
        SItem,   ///< pred an item; lo its local, or flag for a call
        SMask,   ///< a with its contexts restricted to the locals lo
        SScope,  ///< code: the locals lo declared around a
        SExit,   ///< a begun in a scope of the locals lo, entered with env
        SEnds,   ///< pred a detector; flag its matches before; lo the locals they give
        /// The matches of each of list, as many times as its weight
        /// (`cover sequence`; UNSPECIFIED_BEHAVIOR L18).
        SSum,
    };
    struct Node {
        Kind kind = Kind::SEmpty;
        std::uint32_t a = 0, b = 0, pred = 0;
        /// SBool: negated; PIf: has else; PUntil: with; PThen: held guard;
        /// SCat: a must match nonempty; SItem: a call.
        bool flag = false;
        std::uint64_t lo = 0, hi = 0;  ///< SIsect: the masks of a and b
        std::uint32_t env = 0;         ///< The context of a begun leaf
        std::uint32_t clock = 0;       ///< The clock it waits for, or kAnyClock
        std::vector<std::uint32_t> list;
        std::vector<std::uint64_t> weights;  ///< SSum: the weight of each of list
        bool operator==(const Node& o) const = default;
    };
    struct Attempt {
        std::uint64_t serial = 0;
        std::uint32_t node = 0;
        std::uint32_t env = 0;  ///< The captured values it began with.
        bool matched = false;   ///< Of `cover sequence`: it has a match.
    };
    struct Flow {
        std::uint64_t flow = 0, block = 0, sample = 0;
    };
    struct Detector {
        std::uint32_t code = 0, residual = 0, triggered = 0, matched = 0;
        /// The clock of the place that reads the matches.
        std::uint32_t clock = 0;
        /// Whether a match ends at this instant; whether one did since the
        /// tick of `clock` before; and what that was at its last tick, which
        /// `matched` gives (16.13.5).
        bool now = false, held = false, before = false;
        /// The locals that flow out of the sequence's end (F.5.4), and the
        /// distinct valuations of them that these matches ended with (16.10).
        std::uint64_t outs = 0;
        std::vector<std::vector<std::uint64_t>> nowEnds, heldEnds, beforeEnds;
    };
    /// Code begun with a context.
    struct Started {
        std::uint32_t code = 0, env = 0, node = 0;
    };
    using Effect = std::pair<std::uint32_t, std::uint32_t>;  ///< env, item
    /// With this bit, an item is a predicate that was read, and env its result.
    static constexpr std::uint32_t kRead = 0x80000000U;
    using Weighted = std::pair<std::uint32_t, std::uint64_t>;  ///< node or env, weight
    /// Of a node that waits for no clock: it steps at every instant.
    static constexpr std::uint32_t kAnyClock = UINT32_MAX;

    bool ticks(std::uint32_t clock) const {
        return clock == kAnyClock || ((hooks_.ticks >> clock) & 1) != 0;
    }
    std::uint32_t tick(std::uint32_t clock);

    std::uint32_t make(Node n);
    std::uint32_t seq(Kind k, std::uint32_t a, std::uint32_t b = 0);
    std::uint32_t code(Kind k, std::uint32_t a, std::uint32_t b = 0);
    std::uint32_t rep(std::uint32_t a, std::uint64_t lo, std::uint64_t hi);
    std::uint32_t orOf(const std::vector<std::uint32_t>& parts, Kind kind, bool keep = false);
    std::uint32_t sumOf(const std::vector<Weighted>& parts);
    std::uint32_t andOf(const std::vector<std::uint32_t>& parts);
    std::uint32_t propOr(const std::vector<std::uint32_t>& parts);
    std::uint32_t negate(std::uint32_t n);
    std::uint32_t mark(std::uint32_t n);
    std::uint32_t truth(bool value, bool nonvacuous);
    std::uint32_t cat(std::uint32_t a, std::uint32_t b, bool nonempty = false);
    std::uint32_t isect(std::uint32_t a, std::uint32_t b, std::uint64_t ma, std::uint64_t mb);
    std::uint32_t isectWeighted(std::uint32_t a, std::uint32_t b, std::uint64_t ma,
                                std::uint64_t mb);
    std::uint32_t eps(std::uint32_t env);
    std::uint32_t mask(std::uint64_t keep, std::uint32_t a);
    std::uint32_t scoped(std::uint64_t locals, std::uint32_t env, std::uint32_t a);
    std::uint32_t epsPart(std::uint32_t n);
    std::uint32_t epsPartWeighted(std::uint32_t n);
    bool finished(std::uint32_t n) const;
    template <typename F> void forNull(std::uint32_t n, F&& f);
    std::vector<std::uint32_t> nullEnvs(std::uint32_t n);
    std::vector<Weighted> nullWeights(std::uint32_t n);
    std::uint32_t start(std::uint32_t code, std::uint32_t env);
    std::uint32_t startProperty(std::uint32_t code, std::uint32_t env);
    Flow flowOf(std::uint32_t code);
    std::uint64_t flowFrom(std::uint64_t in, std::uint32_t code);
    std::uint32_t intern(std::vector<std::uint64_t> words);
    const Started* findStarted(std::uint32_t code, std::uint32_t env) const;
    void keepStarted(std::uint32_t code, std::uint32_t env, std::uint32_t node);
    std::uint64_t domain(std::uint32_t env) const { return envs_[env][0]; }
    std::uint32_t narrow(std::uint32_t env, std::uint64_t keep);
    std::uint32_t merge(std::uint32_t x, std::uint64_t mx, std::uint32_t y, std::uint64_t my);
    std::uint32_t assign(std::uint32_t item, std::uint32_t local, std::uint32_t env);
    const std::vector<std::uint64_t>& valuation(std::uint32_t env);
    void note(std::uint32_t n);
    /// The value of a predicate that decides how an attempt goes on.
    bool read(std::uint32_t pred, std::uint32_t env, bool negated);
    bool keepsEffects() const { return calls_ || reading_; }
    std::uint32_t stateOf(std::uint32_t n);
    void keepEffects(std::uint32_t n, std::vector<Effect>&& mine);
    void begin(const Hooks& hooks, bool detect = true);
    std::uint32_t deriveNode(std::uint32_t n, bool top);
    std::uint32_t progressNode(std::uint32_t n);
    bool nullable(std::uint32_t n) const;
    bool isConst(std::uint32_t n) const;
    bool isTrue(std::uint32_t n) const;
    bool isNonvacuous(std::uint32_t n) const;
    bool known(std::uint32_t n);
    std::uint32_t markIf(bool nonvacuous, std::uint32_t n);
    std::uint32_t then(std::uint32_t x, std::uint32_t y, bool held);
    std::uint32_t orElse(std::uint32_t x, std::uint32_t y);
    std::uint32_t untilStep(std::uint32_t q, std::uint32_t p, std::uint32_t rest, bool with);
    std::optional<std::uint32_t> lowerSequence(std::span<const PropertyNode> p, std::uint32_t i);
    std::optional<std::uint32_t> lowerProperty(std::span<const PropertyNode> p, std::uint32_t i);
    bool value(std::uint32_t pred, std::uint32_t env = 0);
    std::uint32_t derive(std::uint32_t n, bool top = false);
    bool viable(std::uint32_t n);
    std::uint32_t progress(std::uint32_t n);
    void collect();
    void scheduleCollect();

    std::vector<Node> nodes_;
    std::vector<bool> nullable_;
    RowIndex unique_;  ///< Of nodes_.
    std::uint32_t empty_ = 0, eps_ = 0;
    std::uint32_t trueV_ = 0, trueN_ = 0, falseV_ = 0, falseN_ = 0;
    std::uint32_t code_ = 0;  ///< The property or sequence, not begun.
    std::uint32_t root_ = 0;  ///< Begun without captured values.
    std::uint32_t predicates_ = 0;
    /// With one clock and no asynchronous abort, every instant is a tick.
    std::uint32_t clocks_ = 1, any_ = 0;
    std::map<std::uint64_t, std::uint32_t> named_;  ///< The code of each Named.
    bool matches_ = false;
    bool locals_ = false, calls_ = false, inDetector_ = false;
    std::vector<std::uint32_t> chunks_, offsets_;
    std::vector<std::vector<std::uint64_t>> envs_;
    RowIndex envIds_;  ///< Of envs_.
    std::vector<Detector> detectors_;
    std::vector<std::uint32_t> asyncAborts_;
    std::uint64_t statusLocals_ = 0;
    std::vector<std::uint32_t> zero_{0};
    // Until the next collection: begun code, flows and contexts of matches.
    std::vector<Started> started_;
    RowIndex startedIds_;
    std::vector<Flow> flows_;
    std::vector<std::uint8_t> flowKnown_;
    std::vector<std::vector<std::uint32_t>> nulls_;
    std::vector<std::uint8_t> nullsKnown_;
    std::vector<std::vector<Weighted>> nullWeights_;
    std::vector<std::uint8_t> nullWeightsKnown_;
    std::vector<Attempt> attempts_;
    std::uint64_t serial_ = 0;
    std::size_t collectAt_ = 4096;
    std::size_t nodeLimit_ = kNodeLimit;
    // Per clock event.
    Hooks hooks_;
    std::vector<std::int8_t> values_;
    std::map<std::pair<std::uint32_t, std::uint32_t>, bool> valuesIn_;
    std::vector<std::uint64_t> valuation_;
    std::vector<std::vector<Effect>> effects_;
    std::vector<std::uint64_t> effectsAt_;
    std::vector<Effect>* collecting_ = nullptr;
    bool reading_ = false;  ///< Reads are effects too, at this event.
    /// The numbers of the residuals that a Step has named.
    std::map<std::uint32_t, std::uint32_t> states_;
    std::uint32_t nextState_ = 2;
    std::vector<std::uint32_t> derived_, progressed_;
    std::vector<std::uint64_t> derivedAt_, progressedAt_, knownAt_;
    /// The derivatives of a `cover sequence` attempt keep the multiplicity
    /// of its matches (L18): derived with weights, kept apart.
    bool weighted_ = false;
    std::vector<std::uint32_t> weightedDerived_;
    std::vector<std::uint64_t> weightedDerivedAt_;
    std::vector<std::uint8_t> known_;
    std::uint64_t event_ = 0;
    // Until the next collection: derivatives with every Boolean true, and
    // whether a residual can still match (0 not known, 1 no, 2 yes).
    std::vector<std::uint32_t> topDerived_;
    std::vector<std::uint8_t> viable_;
    std::vector<std::uint64_t> keptAt_;  ///< The event a residual was last kept at.
    std::size_t residualsPeak_ = 0;
};

}  // namespace kirimasim::kernel
