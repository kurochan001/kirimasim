// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/kernel/property_engine.h"

#include <algorithm>
#include <tuple>
#include <utility>

namespace kirimasim::kernel {

// A residual is a node of one graph per property. Sequences step by their
// derivative: derive(r) is r after one clock event, and a nullable residual
// has matched (IEEE 1800-2023 16.9, Annex F.5.2). Properties step by
// progression to a residual or to one of four constants, true or false,
// each vacuous or not (16.14.8, F.5.3.3). ASSERTION_COVERAGE_SPEC,
// "Sequences and properties", gives the rules.

namespace {
constexpr std::uint32_t kNone = UINT32_MAX;
constexpr std::uint64_t kInf = kPropertyUnbounded;
std::uint64_t less1(std::uint64_t v) { return v == kInf ? kInf : v - 1; }
}  // namespace

bool PropertyEngine::Node::operator<(const Node& o) const {
    return std::tie(kind, a, b, pred, flag, lo, hi, list) <
           std::tie(o.kind, o.a, o.b, o.pred, o.flag, o.lo, o.hi, o.list);
}

std::uint32_t PropertyEngine::make(Node n) {
    if (const auto found = unique_.find(n); found != unique_.end()) return found->second;
    const auto id = static_cast<std::uint32_t>(nodes_.size());
    bool null = false;
    switch (n.kind) {
        case Kind::SEps: null = true; break;
        case Kind::SCat: null = nullable_[n.a] && nullable_[n.b]; break;
        case Kind::SOr:
            null = std::ranges::any_of(n.list, [&](auto c) { return bool{nullable_[c]}; });
            break;
        case Kind::SIsect: null = nullable_[n.a] && nullable_[n.b]; break;
        case Kind::SFirst: null = nullable_[n.a]; break;
        case Kind::SRep: null = n.lo == 0 || nullable_[n.a]; break;
        default: break;
    }
    nodes_.push_back(n);
    nullable_.push_back(null);
    unique_.emplace(std::move(n), id);
    return id;
}

std::uint32_t PropertyEngine::seq(Kind k, std::uint32_t a, std::uint32_t b) {
    switch (k) {
        case Kind::SCat:
            if (a == empty_ || b == empty_) return empty_;
            if (a == eps_) return b;  // a matched before this event: b starts now
            break;
        case Kind::SFuse:
            if (a == empty_ || a == eps_ || b == empty_) return empty_;
            break;
        case Kind::SIsect:
            if (a == empty_ || b == empty_) return empty_;
            if (a == b) return a;
            if (a == eps_) return nullable_[b] ? eps_ : empty_;
            if (b == eps_) return nullable_[a] ? eps_ : empty_;
            break;
        case Kind::SFirst:
            if (a == empty_ || a == eps_) return a;
            break;
        default: break;
    }
    Node n;
    n.kind = k;
    n.a = a;
    n.b = b;
    return make(std::move(n));
}

std::uint32_t PropertyEngine::rep(std::uint32_t a, std::uint64_t lo, std::uint64_t hi) {
    if (hi == 0) return eps_;
    if (a == empty_) return lo == 0 ? eps_ : empty_;
    Node n;
    n.kind = Kind::SRep;
    n.a = a;
    n.lo = lo;
    n.hi = hi;
    return make(std::move(n));
}

std::uint32_t PropertyEngine::orOf(std::vector<std::uint32_t> parts, Kind kind) {
    std::vector<std::uint32_t> flat;
    for (const auto p : parts) {
        if (p == empty_) continue;
        if (nodes_[p].kind == kind)
            flat.insert(flat.end(), nodes_[p].list.begin(), nodes_[p].list.end());
        else
            flat.push_back(p);
    }
    std::ranges::sort(flat);
    flat.erase(std::unique(flat.begin(), flat.end()), flat.end());
    if (flat.empty()) return empty_;
    if (flat.size() == 1) return flat[0];
    Node n;
    n.kind = kind;
    n.list = std::move(flat);
    return make(std::move(n));
}

std::uint32_t PropertyEngine::truth(bool value, bool nonvacuous) {
    return value ? (nonvacuous ? trueN_ : trueV_) : (nonvacuous ? falseN_ : falseV_);
}
bool PropertyEngine::isConst(std::uint32_t n) const {
    return n == trueV_ || n == trueN_ || n == falseV_ || n == falseN_;
}
bool PropertyEngine::isTrue(std::uint32_t n) const { return n == trueV_ || n == trueN_; }
bool PropertyEngine::isNonvacuous(std::uint32_t n) const { return n == trueN_ || n == falseN_; }
bool PropertyEngine::nullable(std::uint32_t n) const { return nullable_[n]; }
// The nonvacuity of a residual at this event, by the rules of 16.14.8 with
// what is known now: a pending part neither holds nor fails, and a part not
// yet begun is vacuous (UNSPECIFIED_BEHAVIOR L7). A pending sequence is
// nonvacuous (16.14.8 a).
bool PropertyEngine::known(std::uint32_t id) {
    if (isConst(id)) return isNonvacuous(id);
    if (id < knownAt_.size() && knownAt_[id] == event_) return known_[id] != 0;
    const Node n = nodes_[id];
    bool r = false;
    switch (n.kind) {
        case Kind::PMark:
        case Kind::PSeq: r = true; break;
        case Kind::PNot:
        case Kind::PAccept:
        case Kind::PReject: r = known(n.a); break;
        case Kind::PAnd:
        case Kind::POr: r = std::ranges::any_of(n.list, [&](auto c) { return known(c); }); break;
        case Kind::PImplies: r = n.a == trueN_ && known(n.b); break;
        case Kind::PIff: r = known(n.a) || known(n.b); break;
        case Kind::PThen: r = known(n.a) || (!n.flag && known(n.b)); break;
        case Kind::PElse: r = known(n.a) || known(n.b); break;
        case Kind::PUntilStep: {
            const auto q = n.list[0], p = n.list[1];
            const bool qHeld = isConst(q) && isTrue(q), pHeld = isConst(p) && isTrue(p);
            r = (!n.flag && known(q)) || known(p) || (!qHeld && pHeld && known(n.list[2]));
            break;
        }
        default: break;  // PImp, PShift, PIf, PAlways, PEventually, PUntil: not begun
    }
    if (knownAt_.size() <= id) {
        knownAt_.resize(nodes_.size(), UINT64_MAX);
        known_.resize(nodes_.size());
    }
    knownAt_[id] = event_;
    known_[id] = r ? 1 : 0;
    return r;
}
std::uint32_t PropertyEngine::markIf(bool nonvacuous, std::uint32_t n) {
    return nonvacuous ? mark(n) : n;
}

// x and then y: true when both are; nonvacuous when x is, or when y is and x
// has not failed (`held`: and x has held). A part pending when the whole is
// decided neither holds nor fails, and counts as vacuous (L7).
std::uint32_t PropertyEngine::then(std::uint32_t x, std::uint32_t y, bool held) {
    if (isConst(x)) return isTrue(x) ? markIf(isNonvacuous(x), y) : x;
    if (isConst(y)) {
        if (!isTrue(y)) return truth(false, known(x) || (!held && isNonvacuous(y)));
        if (y == trueV_) return x;
    } else if (nodes_[y].kind == Kind::PThen && nodes_[y].a == x && nodes_[y].flag == held) {
        return y;
    }
    Node m;
    m.kind = Kind::PThen;
    m.a = x;
    m.b = y;
    m.flag = held;
    return make(std::move(m));
}

// x or else y: true when either is; nonvacuous when x is, or when y is and x
// has not held.
std::uint32_t PropertyEngine::orElse(std::uint32_t x, std::uint32_t y) {
    if (isConst(x)) return isTrue(x) ? x : markIf(isNonvacuous(x), y);
    if (isConst(y)) {
        if (isTrue(y)) return truth(true, known(x) || isNonvacuous(y));
        if (y == falseV_) return x;
    } else if (nodes_[y].kind == Kind::PElse && nodes_[y].a == x) {
        return y;
    }
    Node m;
    m.kind = Kind::PElse;
    m.a = x;
    m.b = y;
    return make(std::move(m));
}

// One event of p until q (`with`: until_with), with q and p begun at this
// event and `rest` the same from the next. until is nonvacuous when q or p
// is, or when rest is and q has not held and p has; until_with counts p and
// not q.
std::uint32_t PropertyEngine::untilStep(std::uint32_t q, std::uint32_t p, std::uint32_t rest,
                                        bool with) {
    const auto t = [&](std::uint32_t x) -> int { return isConst(x) ? (isTrue(x) ? 1 : 0) : -1; };
    const auto and3 = [](int a, int b) { return a == 0 || b == 0 ? 0 : a == 1 && b == 1 ? 1 : -1; };
    const auto or3 = [](int a, int b) { return a == 1 || b == 1 ? 1 : a == 0 && b == 0 ? 0 : -1; };
    const int tq = t(q), tp = t(p), tr = t(rest);
    const int whole = with ? and3(tp, or3(tq, tr)) : or3(tq, and3(tp, tr));
    if (whole >= 0) {
        const bool later = tq != 1 && tp == 1 && known(rest);
        return truth(whole == 1, (!with && known(q)) || known(p) || later);
    }
    if (!with) {
        if (tq == 0) return markIf(isNonvacuous(q), then(p, rest, true));
        if (tp == 0) return markIf(isNonvacuous(p), q);
        if (tp == 1) return markIf(isNonvacuous(p), orElse(q, rest));
    } else {
        if (tq == 0) return then(p, rest, true);
    }
    Node m;
    m.kind = Kind::PUntilStep;
    m.list = {q, p, rest};
    m.flag = with;
    return make(std::move(m));
}

std::uint32_t PropertyEngine::mark(std::uint32_t n) {
    if (n == trueV_) return trueN_;
    if (n == falseV_) return falseN_;
    if (isConst(n) || nodes_[n].kind == Kind::PMark) return n;
    Node m;
    m.kind = Kind::PMark;
    m.a = n;
    return make(std::move(m));
}

std::uint32_t PropertyEngine::negate(std::uint32_t n) {
    if (isConst(n)) return truth(!isTrue(n), isNonvacuous(n));
    const auto& node = nodes_[n];
    if (node.kind == Kind::PNot) return node.a;
    if (node.kind == Kind::PMark) return mark(negate(node.a));
    Node m;
    m.kind = Kind::PNot;
    m.a = n;
    return make(std::move(m));
}

// The conjunction of decided and pending parts. A false part decides it; a
// nonvacuous part makes the whole nonvacuous (16.14.8 f); a part still
// pending when it is decided counts as vacuous (UNSPECIFIED_BEHAVIOR L7).
std::uint32_t PropertyEngine::andOf(std::vector<std::uint32_t> parts) {
    bool nonvacuous = false, failed = false;
    std::vector<std::uint32_t> pending;
    for (const auto p : parts) {
        if (isConst(p)) {
            nonvacuous |= isNonvacuous(p);
            failed |= !isTrue(p);
        } else if (nodes_[p].kind == Kind::PMark) {
            nonvacuous = true;
            pending.push_back(nodes_[p].a);
        } else if (nodes_[p].kind == Kind::PAnd) {
            pending.insert(pending.end(), nodes_[p].list.begin(), nodes_[p].list.end());
        } else {
            pending.push_back(p);
        }
    }
    if (failed)
        return truth(false,
                     nonvacuous || std::ranges::any_of(pending, [&](auto p) { return known(p); }));
    if (pending.empty()) return truth(true, nonvacuous);
    std::ranges::sort(pending);
    pending.erase(std::unique(pending.begin(), pending.end()), pending.end());
    std::uint32_t node = pending[0];
    if (pending.size() > 1) {
        Node n;
        n.kind = Kind::PAnd;
        n.list = std::move(pending);
        node = make(std::move(n));
    }
    return nonvacuous ? mark(node) : node;
}

// The disjunction: a true part decides it (16.14.8 e).
std::uint32_t PropertyEngine::propOr(std::vector<std::uint32_t> parts) {
    bool nonvacuous = false, held = false;
    std::vector<std::uint32_t> pending;
    for (const auto p : parts) {
        if (isConst(p)) {
            nonvacuous |= isNonvacuous(p);
            held |= isTrue(p);
        } else if (nodes_[p].kind == Kind::PMark) {
            nonvacuous = true;
            pending.push_back(nodes_[p].a);
        } else if (nodes_[p].kind == Kind::POr) {
            pending.insert(pending.end(), nodes_[p].list.begin(), nodes_[p].list.end());
        } else {
            pending.push_back(p);
        }
    }
    if (held)
        return truth(true,
                     nonvacuous || std::ranges::any_of(pending, [&](auto p) { return known(p); }));
    if (pending.empty()) return truth(false, nonvacuous);
    std::ranges::sort(pending);
    pending.erase(std::unique(pending.begin(), pending.end()), pending.end());
    std::uint32_t node = pending[0];
    if (pending.size() > 1) {
        Node n;
        n.kind = Kind::POr;
        n.list = std::move(pending);
        node = make(std::move(n));
    }
    return nonvacuous ? mark(node) : node;
}

std::optional<std::uint32_t> PropertyEngine::lowerSequence(std::span<const PropertyNode> p,
                                                           std::uint32_t i) {
    const auto& n = p[i];
    const auto child = [&](std::uint32_t c) -> std::optional<std::uint32_t> {
        if (c >= i) return {};
        return lowerSequence(p, c);
    };
    const auto boolean = [&](bool negated) -> std::optional<std::uint32_t> {
        if (n.pred >= predicates_) return {};
        Node b;
        b.kind = Kind::SBool;
        b.pred = n.pred;
        b.flag = negated;
        return make(std::move(b));
    };
    const auto anyTail = [&] { return rep(true_, 0, kInf); };
    const bool ranged = n.lo <= n.hi;
    switch (n.op) {
        case PropertyOp::Bool: return boolean(n.negated);
        case PropertyOp::True: return true_;
        case PropertyOp::Delay: {
            const auto l = child(n.left), r = child(n.right);
            if (!l || !r || !ranged) return {};
            // r ##[m:n] s is r ##1 1[*m-1:n-1] ##1 s; ##0 is fusion (16.9.2.1).
            std::vector<std::uint32_t> parts;
            if (n.lo == 0) parts.push_back(seq(Kind::SFuse, *l, *r));
            if (n.hi >= 1) {
                const auto gap = rep(true_, n.lo == 0 ? 0 : n.lo - 1, less1(n.hi));
                parts.push_back(seq(Kind::SCat, *l, seq(Kind::SCat, gap, *r)));
            }
            return orOf(std::move(parts), Kind::SOr);
        }
        case PropertyOp::Repeat: {
            const auto l = child(n.left);
            if (!l || !ranged) return {};
            return rep(*l, n.lo, n.hi);
        }
        case PropertyOp::Goto:
        case PropertyOp::NonConsecutive: {
            if (!ranged) return {};
            const auto b = boolean(false), notB = boolean(true);
            if (!b || !notB) return {};
            // b[->m:n] is (!b[*0:$] ##1 b)[*m:n]; b[=m:n] adds ##1 !b[*0:$].
            const auto go = rep(seq(Kind::SCat, rep(*notB, 0, kInf), *b), n.lo, n.hi);
            if (n.op == PropertyOp::Goto) return go;
            return seq(Kind::SCat, go, rep(*notB, 0, kInf));
        }
        case PropertyOp::And: {
            const auto l = child(n.left), r = child(n.right);
            if (!l || !r) return {};
            // The composite ends at the later of the two ends (16.9.5).
            return orOf({seq(Kind::SIsect, seq(Kind::SCat, *l, anyTail()), *r),
                         seq(Kind::SIsect, *l, seq(Kind::SCat, *r, anyTail()))},
                        Kind::SOr);
        }
        case PropertyOp::Or: {
            const auto l = child(n.left), r = child(n.right);
            if (!l || !r) return {};
            return orOf({*l, *r}, Kind::SOr);
        }
        case PropertyOp::Intersect: {
            const auto l = child(n.left), r = child(n.right);
            if (!l || !r) return {};
            return seq(Kind::SIsect, *l, *r);
        }
        case PropertyOp::Within: {
            const auto l = child(n.left), r = child(n.right);
            if (!l || !r) return {};
            return seq(Kind::SIsect, seq(Kind::SCat, anyTail(), seq(Kind::SCat, *l, anyTail())),
                       *r);
        }
        case PropertyOp::Throughout: {
            const auto b = boolean(false), r = child(n.right);
            if (!b || !r) return {};
            return seq(Kind::SIsect, rep(*b, 0, kInf), *r);
        }
        case PropertyOp::FirstMatch: {
            const auto l = child(n.left);
            if (!l) return {};
            return seq(Kind::SFirst, *l);
        }
        default: return {};
    }
}

std::optional<std::uint32_t> PropertyEngine::lowerProperty(std::span<const PropertyNode> p,
                                                           std::uint32_t i) {
    const auto& n = p[i];
    const auto prop = [&](std::uint32_t c) -> std::optional<std::uint32_t> {
        if (c >= i) return {};
        return lowerProperty(p, c);
    };
    const auto sequence = [&](std::uint32_t c) -> std::optional<std::uint32_t> {
        if (c >= i) return {};
        return lowerSequence(p, c);
    };
    const auto unary = [&](Kind k, std::uint32_t a, std::uint32_t b = 0) {
        Node m;
        m.kind = k;
        m.a = a;
        m.b = b;
        return make(std::move(m));
    };
    const auto shift = [&](std::uint32_t a, std::uint64_t by) {
        if (by == 0) return a;
        Node m;
        m.kind = Kind::PShift;
        m.a = a;
        m.lo = by;
        return make(std::move(m));
    };
    const auto binary = [&](auto&& f) -> std::optional<std::uint32_t> {
        const auto l = prop(n.left), r = prop(n.right);
        if (!l || !r) return {};
        return f(*l, *r);
    };
    switch (n.op) {
        case PropertyOp::Sequence: {
            const auto s = sequence(n.left);
            if (!s) return {};
            return unary(Kind::PSeq, *s);
        }
        case PropertyOp::Not: {
            const auto l = prop(n.left);
            if (!l) return {};
            return negate(*l);
        }
        case PropertyOp::PropAnd: return binary([&](auto l, auto r) { return andOf({l, r}); });
        case PropertyOp::PropOr: return binary([&](auto l, auto r) { return propOr({l, r}); });
        case PropertyOp::Implies:
            return binary([&](auto l, auto r) { return unary(Kind::PImplies, l, r); });
        case PropertyOp::Iff:
            return binary([&](auto l, auto r) { return unary(Kind::PIff, l, r); });
        case PropertyOp::Overlapped:
        case PropertyOp::NonOverlapped:
        case PropertyOp::FollowedBy:
        case PropertyOp::NonOverlappedFollowedBy: {
            auto s = sequence(n.left);
            const auto q = prop(n.right);
            if (!s || !q) return {};
            // s |=> p is (s ##1 1) |-> p; s #-# p is not (s |-> not p) (F.3.4.3).
            const bool next =
                n.op == PropertyOp::NonOverlapped || n.op == PropertyOp::NonOverlappedFollowedBy;
            if (next) s = seq(Kind::SCat, *s, true_);
            const bool follows =
                n.op == PropertyOp::FollowedBy || n.op == PropertyOp::NonOverlappedFollowedBy;
            if (!follows) return unary(Kind::PImp, *s, *q);
            return negate(unary(Kind::PImp, *s, negate(*q)));
        }
        case PropertyOp::If: {
            if (n.pred >= predicates_) return {};
            const auto l = prop(n.left);
            const auto r = n.hasRight ? prop(n.right) : std::optional<std::uint32_t>{trueV_};
            if (!l || !r) return {};
            Node m;
            m.kind = Kind::PIf;
            m.pred = n.pred;
            m.a = *l;
            m.b = *r;
            m.flag = n.hasRight;
            return make(std::move(m));
        }
        case PropertyOp::Nexttime: {
            const auto l = prop(n.left);
            if (!l) return {};
            return shift(*l, n.lo);
        }
        case PropertyOp::Always:
        case PropertyOp::Eventually: {
            const auto l = prop(n.left);
            if (!l || n.lo > n.hi) return {};
            Node m;
            m.kind = n.op == PropertyOp::Always ? Kind::PAlways : Kind::PEventually;
            m.a = *l;
            m.lo = n.hi == kInf ? kInf : n.hi - n.lo;
            return shift(make(std::move(m)), n.lo);
        }
        case PropertyOp::Until: {
            const auto l = prop(n.left), r = prop(n.right);
            if (!l || !r) return {};
            Node m;
            m.kind = Kind::PUntil;
            m.a = *l;
            m.b = *r;
            m.flag = n.with;
            return make(std::move(m));
        }
        case PropertyOp::AcceptOn:
        case PropertyOp::RejectOn: {
            const auto l = prop(n.left);
            if (!l || n.pred >= predicates_) return {};
            Node m;
            m.kind = n.op == PropertyOp::AcceptOn ? Kind::PAccept : Kind::PReject;
            m.a = *l;
            m.pred = n.pred;
            return make(std::move(m));
        }
        default: return {};
    }
}

std::optional<PropertyEngine> PropertyEngine::compile(std::span<const PropertyNode> program,
                                                      std::uint32_t predicates, bool matches,
                                                      std::size_t nodeLimit) {
    if (program.empty() || program.size() >= kNone) return {};
    PropertyEngine e;
    e.nodeLimit_ = nodeLimit;
    e.predicates_ = predicates;
    e.matches_ = matches;
    const auto constant = [&](Kind k) {
        Node n;
        n.kind = k;
        return e.make(std::move(n));
    };
    e.empty_ = constant(Kind::SEmpty);
    e.eps_ = constant(Kind::SEps);
    e.true_ = constant(Kind::STrue);
    e.trueV_ = constant(Kind::TrueV);
    e.trueN_ = constant(Kind::TrueN);
    e.falseV_ = constant(Kind::FalseV);
    e.falseN_ = constant(Kind::FalseN);
    const auto root = static_cast<std::uint32_t>(program.size() - 1);
    const auto lowered = matches ? e.lowerSequence(program, root) : e.lowerProperty(program, root);
    if (!lowered) return {};
    e.root_ = *lowered;
    e.scheduleCollect();
    return e;
}

bool PropertyEngine::value(std::uint32_t pred) {
    auto& v = values_[pred];
    if (v < 0) v = test_(context_, pred) ? 1 : 0;
    return v != 0;
}

// `top`: the derivative with every Boolean true and first_match dropped,
// used only to judge whether a residual can still match (viable).
std::uint32_t PropertyEngine::derive(std::uint32_t id, bool top) {
    if (top ? id < topDerived_.size() && topDerived_[id] != kNone
            : id < derivedAt_.size() && derivedAt_[id] == event_)
        return top ? topDerived_[id] : derived_[id];
    const Node n = nodes_[id];  // copy: make() may grow nodes_
    std::uint32_t r = empty_;
    switch (n.kind) {
        case Kind::SBool: r = top || value(n.pred) != n.flag ? eps_ : empty_; break;
        case Kind::STrue: r = eps_; break;
        case Kind::SCat: {
            std::vector<std::uint32_t> parts{seq(Kind::SCat, derive(n.a, top), n.b)};
            if (nullable_[n.a]) parts.push_back(derive(n.b, top));
            r = orOf(std::move(parts), Kind::SOr);
            break;
        }
        case Kind::SFuse: {
            const auto first = derive(n.a, top);
            std::vector<std::uint32_t> parts{seq(Kind::SFuse, first, n.b)};
            if (nullable_[first]) parts.push_back(derive(n.b, top));
            r = orOf(std::move(parts), Kind::SOr);
            break;
        }
        case Kind::SOr: {
            std::vector<std::uint32_t> parts;
            for (const auto c : n.list)
                parts.push_back(derive(c, top));
            r = orOf(std::move(parts), Kind::SOr);
            break;
        }
        case Kind::SIsect: r = seq(Kind::SIsect, derive(n.a, top), derive(n.b, top)); break;
        case Kind::SFirst: {
            if (top) {
                r = derive(n.a, true);
                break;
            }
            // An operand that has matched has its first match: nothing follows.
            if (nullable_[n.a]) break;
            const auto d = derive(n.a);
            r = nullable_[d] ? eps_ : seq(Kind::SFirst, d);
            break;
        }
        case Kind::SRep:
            r = seq(Kind::SCat, derive(n.a, top), rep(n.a, n.lo ? n.lo - 1 : 0, less1(n.hi)));
            break;
        default: r = empty_; break;  // SEmpty, SEps
    }
    if (top) {
        if (topDerived_.size() <= id) topDerived_.resize(nodes_.size(), kNone);
        topDerived_[id] = r;
        return r;
    }
    // A residual that can match on no continuation is no match now
    // (ASSERTION_COVERAGE_SPEC, "Sequences and properties").
    if (r != empty_ && !viable(r)) r = empty_;
    if (derivedAt_.size() <= id) {
        derivedAt_.resize(nodes_.size(), UINT64_MAX);
        derived_.resize(nodes_.size());
    }
    derivedAt_[id] = event_;
    derived_[id] = r;
    return r;
}

// Whether a residual sequence can still match, judged with every later
// Boolean true and first_match taken as its operand. Making a Boolean true
// or dropping first_match never removes a match, so a residual judged
// unable to match cannot match on any trace. The walk follows the
// derivatives until a match, no residual or a repeated residual; a walk
// longer than kViableSteps keeps the residual.
bool PropertyEngine::viable(std::uint32_t id) {
    constexpr std::size_t kViableSteps = 4096;
    std::vector<std::uint32_t> chain;
    bool result = true;
    for (auto at = id;; at = derive(at, true)) {
        if (at == empty_ || std::ranges::find(chain, at) != chain.end()) {
            result = false;
            break;
        }
        if (nullable_[at] || chain.size() >= kViableSteps) break;
        if (at < viable_.size() && viable_[at] != 0) {
            result = viable_[at] == 2;
            break;
        }
        chain.push_back(at);
    }
    if (viable_.size() < nodes_.size()) viable_.resize(nodes_.size(), 0);
    for (const auto c : chain)
        viable_[c] = result ? 2 : 1;
    return result;
}

std::uint32_t PropertyEngine::progress(std::uint32_t id) {
    if (isConst(id)) return id;
    if (id < progressedAt_.size() && progressedAt_[id] == event_) return progressed_[id];
    const Node n = nodes_[id];
    std::uint32_t r = id;
    switch (n.kind) {
        case Kind::PSeq: {
            const auto d = derive(n.a);
            if (nullable_[d]) {
                r = trueN_;
            } else if (d == empty_) {
                r = falseN_;
            } else {
                Node m;
                m.kind = Kind::PSeq;
                m.a = d;
                r = make(std::move(m));
            }
            break;
        }
        case Kind::PNot: r = negate(progress(n.a)); break;
        case Kind::PMark: r = mark(progress(n.a)); break;
        case Kind::PAnd: {
            std::vector<std::uint32_t> parts;
            for (const auto c : n.list)
                parts.push_back(progress(c));
            r = andOf(std::move(parts));
            break;
        }
        case Kind::POr: {
            std::vector<std::uint32_t> parts;
            for (const auto c : n.list)
                parts.push_back(progress(c));
            r = propOr(std::move(parts));
            break;
        }
        case Kind::PImp: {
            // Each end point of the antecedent starts the consequent at this
            // event; an empty match is no end point (16.12.7).
            const auto d = derive(n.a);
            std::vector<std::uint32_t> parts;
            if (d != empty_ && d != eps_) {
                Node m;
                m.kind = Kind::PImp;
                m.a = d;
                m.b = n.b;
                parts.push_back(make(std::move(m)));
            }
            if (nullable_[d]) parts.push_back(progress(n.b));
            r = andOf(std::move(parts));
            break;
        }
        case Kind::PImplies: {
            const auto l = progress(n.a), q = progress(n.b);
            // 16.14.8 z: nonvacuous only when the antecedent holds nonvacuously.
            if (isConst(l) && !isTrue(l))
                r = trueV_;
            else if (isConst(q) && (isTrue(q) || isConst(l)))
                r = truth(isTrue(q), l == trueN_ && isNonvacuous(q));
            else {
                Node m;
                m.kind = Kind::PImplies;
                m.a = l;
                m.b = q;
                r = make(std::move(m));
            }
            break;
        }
        case Kind::PIff: {
            const auto l = progress(n.a), q = progress(n.b);
            if (isConst(l) && isConst(q))
                r = truth(isTrue(l) == isTrue(q), known(l) || known(q));
            else {
                Node m;
                m.kind = Kind::PIff;
                m.a = l;
                m.b = q;
                r = make(std::move(m));
            }
            break;
        }
        case Kind::PIf:
            // Without an else, a false condition is a vacuous success (16.14.8 g).
            r = value(n.pred) ? progress(n.a) : n.flag ? progress(n.b) : trueV_;
            break;
        case Kind::PShift:
            if (n.lo <= 1)
                r = n.a;
            else {
                Node m;
                m.kind = Kind::PShift;
                m.a = n.a;
                m.lo = n.lo - 1;
                r = make(std::move(m));
            }
            break;
        case Kind::PAlways:
        case Kind::PEventually: {
            // always p is p now, then always p from the next event; its
            // vacuity looks at later events only while p has not failed
            // (16.14.8 p, q, r). eventually looks only while p has not held
            // (16.14.8 s, t, u).
            const bool always = n.kind == Kind::PAlways;
            std::uint32_t rest = always ? trueV_ : falseV_;
            if (n.lo > 0) {
                Node m;
                m.kind = n.kind;
                m.a = n.a;
                m.lo = less1(n.lo);
                rest = make(std::move(m));
            }
            const auto now = progress(n.a);
            r = always ? then(now, rest, false) : orElse(now, rest);
            break;
        }
        case Kind::PUntil:
            // p until q is q now, or p now and p until q from the next event;
            // until_with is p now, and q now or the same from the next event
            // (16.12.12; vacuity 16.14.8 v to y).
            r = untilStep(progress(n.b), progress(n.a), id, n.flag);
            break;
        case Kind::PThen: r = then(progress(n.a), progress(n.b), n.flag); break;
        case Kind::PElse: r = orElse(progress(n.a), progress(n.b)); break;
        case Kind::PUntilStep:
            r = untilStep(progress(n.list[0]), progress(n.list[1]), progress(n.list[2]), n.flag);
            break;
        case Kind::PAccept:
        case Kind::PReject: {
            if (value(n.pred)) {
                r = n.kind == Kind::PAccept ? trueV_ : falseV_;
                break;
            }
            const auto p = progress(n.a);
            if (isConst(p)) {
                r = p;
                break;
            }
            Node m;
            m.kind = n.kind;
            m.a = p;
            m.pred = n.pred;
            r = make(std::move(m));
            break;
        }
        default: break;
    }
    if (progressedAt_.size() <= id) {
        progressedAt_.resize(nodes_.size(), UINT64_MAX);
        progressed_.resize(nodes_.size());
    }
    progressedAt_[id] = event_;
    progressed_[id] = r;
    return r;
}

bool PropertyEngine::step(Test test, void* context, bool start, std::vector<Resolved>& out) {
    test_ = test;
    context_ = context;
    values_.assign(predicates_, -1);
    ++event_;
    if (start) attempts_.push_back({serial_++, root_});
    std::size_t kept = 0, distinct = 0;
    const auto keep = [&](std::uint64_t serial, std::uint32_t node) {
        if (keptAt_.size() <= node) keptAt_.resize(nodes_.size(), UINT64_MAX);
        if (keptAt_[node] != event_) {
            keptAt_[node] = event_;
            ++distinct;
        }
        attempts_[kept++] = {serial, node};
    };
    for (auto& a : attempts_) {
        if (matches_) {
            const auto d = derive(a.node);
            if (nullable_[d]) out.push_back({a.serial, Outcome::Pass});
            if (d == empty_ || d == eps_) continue;
            keep(a.serial, d);
            continue;
        }
        const auto r = progress(a.node);
        if (isConst(r)) {
            out.push_back({a.serial, !isTrue(r)    ? Outcome::Fail
                                     : r == trueN_ ? Outcome::Pass
                                                   : Outcome::Vacuous});
            continue;
        }
        keep(a.serial, r);
    }
    attempts_.resize(kept);
    residualsPeak_ = std::max(residualsPeak_, distinct);
    if (nodes_.size() >= collectAt_) collect();
    return nodes_.size() <= nodeLimit_;
}

std::size_t PropertyEngine::disableAll() {
    const auto n = attempts_.size();
    attempts_.clear();
    return n;
}

// Keeps the nodes the live attempts and the root reach. Children have smaller
// identities than their parents, so one ascending pass renumbers them.
void PropertyEngine::collect() {
    std::vector<bool> live(nodes_.size(), false);
    std::vector<std::uint32_t> stack{root_, empty_, eps_, true_, trueV_, trueN_, falseV_, falseN_};
    for (const auto& a : attempts_)
        stack.push_back(a.node);
    while (!stack.empty()) {
        const auto id = stack.back();
        stack.pop_back();
        if (live[id]) continue;
        live[id] = true;
        const auto& n = nodes_[id];
        switch (n.kind) {
            case Kind::SCat:
            case Kind::SFuse:
            case Kind::SIsect:
            case Kind::PImp:
            case Kind::PImplies:
            case Kind::PIff:
            case Kind::PIf:
            case Kind::PUntil:
            case Kind::PThen:
            case Kind::PElse:
                stack.push_back(n.a);
                stack.push_back(n.b);
                break;
            case Kind::SFirst:
            case Kind::SRep:
            case Kind::PSeq:
            case Kind::PNot:
            case Kind::PShift:
            case Kind::PAlways:
            case Kind::PEventually:
            case Kind::PAccept:
            case Kind::PReject:
            case Kind::PMark: stack.push_back(n.a); break;
            case Kind::SOr:
            case Kind::PAnd:
            case Kind::POr:
            case Kind::PUntilStep: stack.insert(stack.end(), n.list.begin(), n.list.end()); break;
            default: break;
        }
    }
    std::vector<std::uint32_t> renumber(nodes_.size(), kNone);
    std::vector<Node> old = std::move(nodes_);
    nodes_.clear();
    nullable_.clear();
    unique_.clear();
    for (std::uint32_t id = 0; id < old.size(); ++id) {
        if (!live[id]) continue;
        Node n = std::move(old[id]);
        const auto map = [&](std::uint32_t& c) { c = renumber[c]; };
        switch (n.kind) {
            case Kind::SCat:
            case Kind::SFuse:
            case Kind::SIsect:
            case Kind::PImp:
            case Kind::PImplies:
            case Kind::PIff:
            case Kind::PIf:
            case Kind::PUntil:
            case Kind::PThen:
            case Kind::PElse:
                map(n.a);
                map(n.b);
                break;
            case Kind::SFirst:
            case Kind::SRep:
            case Kind::PSeq:
            case Kind::PNot:
            case Kind::PShift:
            case Kind::PAlways:
            case Kind::PEventually:
            case Kind::PAccept:
            case Kind::PReject:
            case Kind::PMark: map(n.a); break;
            case Kind::SOr:
            case Kind::PAnd:
            case Kind::POr:
            case Kind::PUntilStep:
                for (auto& c : n.list)
                    map(c);
                break;
            default: break;
        }
        renumber[id] = make(std::move(n));
    }
    for (auto* c : {&root_, &empty_, &eps_, &true_, &trueV_, &trueN_, &falseV_, &falseN_})
        *c = renumber[*c];
    for (auto& a : attempts_)
        a.node = renumber[a.node];
    derived_.clear();
    derivedAt_.clear();
    progressed_.clear();
    progressedAt_.clear();
    known_.clear();
    knownAt_.clear();
    topDerived_.clear();
    viable_.clear();
    keptAt_.clear();
    scheduleCollect();
}

// Collects when the graph has doubled, and always before the limit is
// judged, so that only live nodes count toward it.
void PropertyEngine::scheduleCollect() {
    collectAt_ = std::min(std::max<std::size_t>(4096, 2 * nodes_.size()), nodeLimit_ + 1);
}

}  // namespace kirimasim::kernel
