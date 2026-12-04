// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace kirimasim::kernel {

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
    AcceptOn,                 ///< sync_accept_on(pred) left
    RejectOn,                 ///< sync_reject_on(pred) left
};

inline constexpr std::uint64_t kPropertyUnbounded = UINT64_MAX;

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
    std::uint64_t lo = 0, hi = 0;
};

/// The attempts of one concurrent property, stepped once per clock event.
/// An attempt is a residual property, rewritten with the sampled values of
/// each event (ASSERTION_COVERAGE_SPEC, "Sequences and properties").
/// Attempts that reach the same residual share it.
class PropertyEngine {
public:
    enum class Outcome : std::uint8_t { Pass, Vacuous, Fail };
    struct Resolved {
        std::uint64_t attempt = 0;
        Outcome outcome = Outcome::Pass;
    };
    using Test = bool (*)(void*, std::uint32_t);

    static constexpr std::size_t kNodeLimit = 65536;

    /// Nullopt when the program is malformed. With `matches`, the root is a
    /// sequence whose every match resolves as a pass (`cover sequence`).
    /// `nodeLimit` bounds the live residual nodes (kNodeLimit in a run).
    static std::optional<PropertyEngine> compile(std::span<const PropertyNode> program,
                                                 std::uint32_t predicates, bool matches,
                                                 std::size_t nodeLimit = kNodeLimit);

    /// One clock event: starts an attempt if `start`, steps every live
    /// attempt with the predicates `test` gives, and appends what resolves,
    /// oldest attempt first. False when the live residuals pass the limit.
    bool step(Test test, void* context, bool start, std::vector<Resolved>& out);
    /// Ends every live attempt; returns how many there were.
    std::size_t disableAll();
    std::size_t live() const { return attempts_.size(); }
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
        PMark,
        PThen,
        PElse,
        PUntilStep,
    };
    struct Node {
        Kind kind = Kind::SEmpty;
        std::uint32_t a = 0, b = 0, pred = 0;
        bool flag = false;  ///< SBool: negated; PIf: has else; PUntil: with; PThen: held guard
        std::uint64_t lo = 0, hi = 0;
        std::vector<std::uint32_t> list;
        bool operator<(const Node& o) const;
    };
    struct Attempt {
        std::uint64_t serial = 0;
        std::uint32_t node = 0;
    };

    std::uint32_t make(Node n);
    std::uint32_t seq(Kind k, std::uint32_t a, std::uint32_t b = 0);
    std::uint32_t rep(std::uint32_t a, std::uint64_t lo, std::uint64_t hi);
    std::uint32_t orOf(std::vector<std::uint32_t> parts, Kind kind);
    std::uint32_t andOf(std::vector<std::uint32_t> parts);
    std::uint32_t propOr(std::vector<std::uint32_t> parts);
    std::uint32_t negate(std::uint32_t n);
    std::uint32_t mark(std::uint32_t n);
    std::uint32_t truth(bool value, bool nonvacuous);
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
    bool value(std::uint32_t pred);
    std::uint32_t derive(std::uint32_t n, bool top = false);
    bool viable(std::uint32_t n);
    std::uint32_t progress(std::uint32_t n);
    void collect();
    void scheduleCollect();

    std::vector<Node> nodes_;
    std::vector<bool> nullable_;
    std::map<Node, std::uint32_t> unique_;
    std::uint32_t empty_ = 0, eps_ = 0, true_ = 0;
    std::uint32_t trueV_ = 0, trueN_ = 0, falseV_ = 0, falseN_ = 0;
    std::uint32_t root_ = 0;
    std::uint32_t predicates_ = 0;
    bool matches_ = false;
    std::vector<Attempt> attempts_;
    std::uint64_t serial_ = 0;
    std::size_t collectAt_ = 4096;
    std::size_t nodeLimit_ = kNodeLimit;
    // Per clock event.
    Test test_ = nullptr;
    void* context_ = nullptr;
    std::vector<std::int8_t> values_;
    std::vector<std::uint32_t> derived_, progressed_;
    std::vector<std::uint64_t> derivedAt_, progressedAt_, knownAt_;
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
