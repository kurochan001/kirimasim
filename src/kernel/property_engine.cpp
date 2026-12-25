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
//
// With local variables (16.10, F.5.4, F.5.5), the program is code, and a
// residual is code begun with a context: start() gives the leaves it reaches
// that context, while what follows a concatenation stays code until its left
// part matches, and then begins with the context of that match. The matches
// of a residual have contexts (nullEnvs). Contexts are interned; context 0
// assigns no local. Without local variables start() changes nothing.

namespace {
constexpr std::uint32_t kNone = UINT32_MAX;
constexpr std::uint64_t kInf = kPropertyUnbounded;
std::uint64_t less1(std::uint64_t v) { return v == kInf ? kInf : v - 1; }
std::uint64_t bit(std::uint64_t i) { return std::uint64_t{1} << i; }
// Weights saturate: a count past it is past every limit that reads it.
constexpr std::uint64_t kWeightCap = std::uint64_t{1} << 62;
std::uint64_t addWeights(std::uint64_t x, std::uint64_t y) { return std::min(x + y, kWeightCap); }
std::uint64_t mulWeights(std::uint64_t x, std::uint64_t y) {
    return x != 0 && y > kWeightCap / x ? kWeightCap : std::min(x * y, kWeightCap);
}
}  // namespace

bool PropertyEngine::Node::operator<(const Node& o) const {
    return std::tie(kind, a, b, pred, flag, lo, hi, env, clock, list, weights) <
           std::tie(o.kind, o.a, o.b, o.pred, o.flag, o.lo, o.hi, o.env, o.clock, o.list,
                    o.weights);
}

std::uint32_t PropertyEngine::make(Node n) {
    if (const auto found = unique_.find(n); found != unique_.end()) return found->second;
    const auto id = static_cast<std::uint32_t>(nodes_.size());
    bool null = false;
    switch (n.kind) {
        case Kind::SEps: null = true; break;
        case Kind::SCat: null = !n.flag && nullable_[n.a] && nullable_[n.b]; break;
        case Kind::SOr:
        case Kind::SSum:
            null = std::ranges::any_of(n.list, [&](auto c) { return bool{nullable_[c]}; });
            break;
        case Kind::SIsect: null = nullable_[n.a] && nullable_[n.b]; break;
        case Kind::SFirst:
        case Kind::SMask:
        case Kind::SScope:
        case Kind::SExit: null = nullable_[n.a]; break;
        case Kind::SRep: null = n.lo == 0 || nullable_[n.a]; break;
        default: break;
    }
    nodes_.push_back(n);
    nullable_.push_back(null);
    unique_.emplace(std::move(n), id);
    return id;
}

// A begun sequence: the simplifications keep its matches and their contexts.
// A sequence of length one that every tick of the clock matches.
std::uint32_t PropertyEngine::tick(std::uint32_t clock) {
    Node n;
    n.kind = Kind::STrue;
    n.clock = clock;
    return make(std::move(n));
}

std::uint32_t PropertyEngine::seq(Kind k, std::uint32_t a, std::uint32_t b) {
    switch (k) {
        case Kind::SCat: return cat(a, b);
        case Kind::SIsect: return isect(a, b, 0, 0);
        case Kind::SFuse:
            if (a == empty_ || b == empty_ || nodes_[a].kind == Kind::SEps) return empty_;
            break;
        case Kind::SFirst:
            if (a == empty_ || nodes_[a].kind == Kind::SEps) return a;
            break;
        default: break;
    }
    Node n;
    n.kind = k;
    n.a = a;
    n.b = b;
    return make(std::move(n));
}

// A sequence of code: begun only by start().
std::uint32_t PropertyEngine::code(Kind k, std::uint32_t a, std::uint32_t b) {
    if (!locals_) return seq(k, a, b);
    switch (k) {
        case Kind::SCat:
            if (a == eps_) return b;
            [[fallthrough]];
        case Kind::SIsect:
            if (a == empty_ || b == empty_) return empty_;
            break;
        case Kind::SFuse:
            if (a == empty_ || a == eps_ || b == empty_) return empty_;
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

// a then b (##1): b is code, begun with the context of each match of a.
// `nonempty`: the empty matches of a are not matches here.
std::uint32_t PropertyEngine::cat(std::uint32_t a, std::uint32_t b, bool nonempty) {
    if (a == empty_ || b == empty_) return empty_;
    // a matched before this event: b starts now.
    if (nodes_[a].kind == Kind::SEps) return nonempty ? empty_ : start(b, nodes_[a].env);
    Node n;
    n.kind = Kind::SCat;
    n.a = a;
    n.b = b;
    n.flag = nonempty;
    return make(std::move(n));
}

// a intersect b, whose contexts keep the locals ma of a and mb of b (F.5.5).
std::uint32_t PropertyEngine::isect(std::uint32_t a, std::uint32_t b, std::uint64_t ma,
                                    std::uint64_t mb) {
    if (a == empty_ || b == empty_) return empty_;
    if (!locals_ && a == b) return a;
    const bool doneA = nodes_[a].kind == Kind::SEps, doneB = nodes_[b].kind == Kind::SEps;
    if (doneA || doneB) {
        const auto other = doneA ? b : a;
        if (!nullable_[other]) return empty_;
        if (!locals_) return eps_;
        const auto env = nodes_[doneA ? a : b].env;
        std::vector<std::uint32_t> parts;
        forNull(other, [&](std::uint32_t e) {
            parts.push_back(eps(doneA ? merge(env, ma, e, mb) : merge(e, ma, env, mb)));
        });
        return orOf(parts, Kind::SOr);
    }
    Node n;
    n.kind = Kind::SIsect;
    n.a = a;
    n.b = b;
    n.lo = ma;
    n.hi = mb;
    return make(std::move(n));
}

// a intersect b with the multiplicity of their matches (L18): each pair of
// matches that end together is one match.
std::uint32_t PropertyEngine::isectWeighted(std::uint32_t a, std::uint32_t b, std::uint64_t ma,
                                            std::uint64_t mb) {
    if (a == empty_ || b == empty_) return empty_;
    const bool doneA = nodes_[a].kind == Kind::SEps, doneB = nodes_[b].kind == Kind::SEps;
    if (doneA || doneB) {
        const auto other = doneA ? b : a;
        const auto env = nodes_[doneA ? a : b].env;
        std::vector<Weighted> parts;
        for (const auto& [e, k] : nullWeights(other))
            parts.emplace_back(eps(doneA ? merge(env, ma, e, mb) : merge(e, ma, env, mb)), k);
        return sumOf(parts);
    }
    Node n;
    n.kind = Kind::SIsect;
    n.a = a;
    n.b = b;
    n.lo = ma;
    n.hi = mb;
    return make(std::move(n));
}

std::uint32_t PropertyEngine::eps(std::uint32_t env) {
    if (env == 0) return eps_;
    Node n;
    n.kind = Kind::SEps;
    n.env = env;
    return make(std::move(n));
}

// a with the contexts of its matches restricted to the locals `keep`.
std::uint32_t PropertyEngine::mask(std::uint64_t keep, std::uint32_t a) {
    if (a == empty_) return a;
    const Node n = nodes_[a];
    if (n.kind == Kind::SEps) return eps(narrow(n.env, keep));
    if (n.kind == Kind::SMask) {
        keep &= n.lo;
        a = n.a;
    }
    Node m;
    m.kind = Kind::SMask;
    m.lo = keep;
    m.a = a;
    return make(std::move(m));
}

// a, begun in a scope of `locals` entered with context env: at each match
// the locals take back their values in env (F.5.5, ( t v; R )).
std::uint32_t PropertyEngine::scoped(std::uint64_t locals, std::uint32_t env, std::uint32_t a) {
    if (a == empty_) return a;
    if (nodes_[a].kind == Kind::SEps) return eps(merge(env, locals, nodes_[a].env, ~locals));
    Node m;
    m.kind = Kind::SExit;
    m.lo = locals;
    m.env = env;
    m.a = a;
    return make(std::move(m));
}

// The matches of a nullable residual, as residuals that match now only.
std::uint32_t PropertyEngine::epsPart(std::uint32_t n) {
    if (!nullable_[n]) return empty_;
    if (!locals_) return eps_;
    std::vector<std::uint32_t> parts;
    forNull(n, [&](std::uint32_t e) { parts.push_back(eps(e)); });
    return orOf(parts, Kind::SOr);
}

// The same with the multiplicity of the matches (L18).
std::uint32_t PropertyEngine::epsPartWeighted(std::uint32_t n) {
    std::vector<Weighted> parts;
    for (const auto& [e, k] : nullWeights(n))
        parts.emplace_back(eps(e), k);
    return sumOf(parts);
}

// Whether a residual can match no longer after this event.
// A mask or a scope over such a residual is one too: they change the
// contexts of its matches, not when they come.
bool PropertyEngine::finished(std::uint32_t n) const {
    const Node& node = nodes_[n];
    if (n == empty_) return true;
    switch (node.kind) {
        case Kind::SEps: return true;
        case Kind::SOr:
        case Kind::SSum: return std::ranges::all_of(node.list, [&](auto c) { return finished(c); });
        case Kind::SMask:
        case Kind::SExit: return finished(node.a);
        default: return false;
    }
}

template <typename F> void PropertyEngine::forNull(std::uint32_t n, F&& f) {
    if (!nullable_[n]) return;
    if (!locals_) {
        f(std::uint32_t{0});
        return;
    }
    for (const auto e : nullEnvs(n))
        f(e);
}

// The contexts of the matches of a begun residual now.
std::vector<std::uint32_t> PropertyEngine::nullEnvs(std::uint32_t id) {
    if (!nullable_[id]) return {};
    if (!locals_) return zero_;
    if (id < nullsKnown_.size() && nullsKnown_[id] != 0) return nulls_[id];
    const Node n = nodes_[id];
    std::vector<std::uint32_t> out;
    switch (n.kind) {
        case Kind::SEps: out.push_back(n.env); break;
        case Kind::SCat:
            for (const auto e : nullEnvs(n.a))
                for (const auto f : nullEnvs(start(n.b, e)))
                    out.push_back(f);
            break;
        case Kind::SOr:
        case Kind::SSum:
            for (const auto c : n.list)
                for (const auto f : nullEnvs(c))
                    out.push_back(f);
            break;
        case Kind::SMask:
            for (const auto f : nullEnvs(n.a))
                out.push_back(narrow(f, n.lo));
            break;
        case Kind::SExit:
            for (const auto f : nullEnvs(n.a))
                out.push_back(merge(n.env, n.lo, f, ~n.lo));
            break;
        case Kind::SIsect: {
            const auto xs = nullEnvs(n.a), ys = nullEnvs(n.b);
            for (const auto x : xs)
                for (const auto y : ys)
                    out.push_back(merge(x, n.lo, y, n.hi));
            break;
        }
        case Kind::SFirst: out = nullEnvs(n.a); break;
        default: break;
    }
    std::ranges::sort(out);
    out.erase(std::unique(out.begin(), out.end()), out.end());
    if (nullsKnown_.size() <= id) {
        nullsKnown_.resize(nodes_.size(), 0);
        nulls_.resize(nodes_.size());
    }
    nullsKnown_[id] = 1;
    nulls_[id] = out;
    return out;
}

// The contexts of the matches of a begun residual now, each with the number
// of its matches that end with it (L18): a pair of matches of the operands of
// a concatenation or an intersection is one match, a repetition whose
// iterations left all match the empty sequence matches once.
std::vector<PropertyEngine::Weighted> PropertyEngine::nullWeights(std::uint32_t id) {
    if (!nullable_[id]) return {};
    if (id < nullWeightsKnown_.size() && nullWeightsKnown_[id] != 0) return nullWeights_[id];
    const Node n = nodes_[id];
    std::vector<Weighted> out;
    switch (n.kind) {
        case Kind::SEps:
        case Kind::SRep: out.emplace_back(n.env, 1); break;
        case Kind::SCat:
            for (const auto& [e, k] : nullWeights(n.a))
                for (const auto& [f, v] : nullWeights(start(n.b, e)))
                    out.emplace_back(f, mulWeights(k, v));
            break;
        case Kind::SOr:
            for (const auto c : n.list) {
                const auto part = nullWeights(c);
                out.insert(out.end(), part.begin(), part.end());
            }
            break;
        case Kind::SSum:
            for (std::size_t i = 0; i < n.list.size(); ++i)
                for (const auto& [f, v] : nullWeights(n.list[i]))
                    out.emplace_back(f, mulWeights(n.weights[i], v));
            break;
        case Kind::SMask:
            for (const auto& [f, v] : nullWeights(n.a))
                out.emplace_back(narrow(f, n.lo), v);
            break;
        case Kind::SExit:
            for (const auto& [f, v] : nullWeights(n.a))
                out.emplace_back(merge(n.env, n.lo, f, ~n.lo), v);
            break;
        case Kind::SIsect: {
            const auto xs = nullWeights(n.a), ys = nullWeights(n.b);
            for (const auto& [x, k] : xs)
                for (const auto& [y, v] : ys)
                    out.emplace_back(merge(x, n.lo, y, n.hi), mulWeights(k, v));
            break;
        }
        case Kind::SFirst: out = nullWeights(n.a); break;
        default: break;
    }
    std::ranges::sort(out);
    std::vector<Weighted> merged;
    for (const auto& [e, k] : out) {
        if (!merged.empty() && merged.back().first == e)
            merged.back().second = addWeights(merged.back().second, k);
        else
            merged.emplace_back(e, k);
    }
    if (nullWeightsKnown_.size() <= id) {
        nullWeightsKnown_.resize(nodes_.size(), 0);
        nullWeights_.resize(nodes_.size());
    }
    nullWeightsKnown_[id] = 1;
    nullWeights_[id] = merged;
    return merged;
}

// sample, block and flow({}, R) of code R as masks of locals (F.5.4). Then
// flow(X, R) is (X | flow({}, R)) - block(R), by the remark of F.5.4.
PropertyEngine::Flow PropertyEngine::flowOf(std::uint32_t id) {
    if (id < flowKnown_.size() && flowKnown_[id] != 0) return flows_[id];
    const Node n = nodes_[id];
    Flow f;
    switch (n.kind) {
        case Kind::SItem:
            if (!n.flag) f = {bit(n.lo), 0, bit(n.lo)};
            break;
        case Kind::SEnds: f.flow = n.lo; break;
        case Kind::SCat:
        case Kind::SFuse: {
            const Flow x = flowOf(n.a), y = flowOf(n.b);
            f.sample = x.sample | y.sample;
            f.block = (x.block & ~y.flow) | y.block;
            f.flow = (x.flow | y.flow) & ~y.block;
            break;
        }
        case Kind::SOr:
            f.flow = ~std::uint64_t{0};
            for (const auto c : n.list) {
                const Flow x = flowOf(c);
                f.sample |= x.sample;
                f.block |= x.block;
                f.flow &= x.flow;
            }
            break;
        case Kind::SIsect: {
            const Flow x = flowOf(n.a), y = flowOf(n.b);
            f.sample = x.sample | y.sample;
            f.block = x.block | y.block | (x.sample & y.sample);
            f.flow = (x.flow | y.flow) & ~f.block;
            break;
        }
        case Kind::SFirst: f = flowOf(n.a); break;
        case Kind::SRep:
            f = flowOf(n.a);
            if (n.lo == 0) f.flow = 0;  // R[*0] or R[*1:n]
            break;
        case Kind::SScope:
            f = flowOf(n.a);
            f.sample &= ~n.lo;
            f.block &= ~n.lo;
            f.flow &= ~n.lo;
            break;
        default: break;
    }
    if (flowKnown_.size() <= id) {
        flowKnown_.resize(nodes_.size(), 0);
        flows_.resize(nodes_.size());
    }
    flowKnown_[id] = 1;
    flows_[id] = f;
    return f;
}

std::uint64_t PropertyEngine::flowFrom(std::uint64_t in, std::uint32_t code) {
    const Flow f = flowOf(code);
    return (in | f.flow) & ~f.block;
}

// Code begun with context env.
std::uint32_t PropertyEngine::start(std::uint32_t code, std::uint32_t env) {
    if (!locals_) return code;
    const auto key = std::pair{code, env};
    if (const auto found = started_.find(key); found != started_.end()) return found->second;
    const Node n = nodes_[code];
    std::uint32_t r = code;
    switch (n.kind) {
        case Kind::SEps: r = eps(env); break;
        case Kind::SBool:
        case Kind::STrue:
        case Kind::SItem:
        case Kind::SEnds: {
            Node m = n;
            m.env = env;
            r = make(std::move(m));
            break;
        }
        case Kind::SCat: r = cat(start(n.a, env), n.b, n.flag); break;
        case Kind::SFuse: r = seq(Kind::SFuse, start(n.a, env), n.b); break;
        case Kind::SOr: {
            // The contexts leave with the locals that flow out of every
            // branch (F.5.5, or).
            const auto in = domain(env);
            std::vector<std::uint32_t> parts;
            std::uint64_t keep = ~std::uint64_t{0};
            bool differ = false;
            for (std::size_t i = 0; i < n.list.size(); ++i) {
                parts.push_back(start(n.list[i], env));
                const auto out = flowFrom(in, n.list[i]);
                differ |= i > 0 && out != keep;
                keep &= out;
            }
            // A branch repeated is a match repeated in `cover sequence`.
            r = orOf(parts, Kind::SOr, matches_);
            if (differ) r = mask(keep, r);
            break;
        }
        case Kind::SIsect: {
            const auto in = domain(env);
            const Flow x = flowOf(n.a), y = flowOf(n.b);
            const auto block = x.block | y.block | (x.sample & y.sample);
            r = isect(start(n.a, env), start(n.b, env), flowFrom(in, n.a) & ~(block | y.sample),
                      flowFrom(in, n.b) & ~(block | x.sample));
            break;
        }
        case Kind::SFirst: r = seq(Kind::SFirst, start(n.a, env)); break;
        case Kind::SRep: {
            // Nonempty iterations of R; with none, or with empty ones only,
            // the context leaves without the locals R blocks, and every
            // match leaves with the locals of that case (F.5.4, R[*0]).
            const Flow f = flowOf(n.a);
            const bool none = n.lo == 0 || nullable_[n.a];
            std::vector<std::uint32_t> parts;
            if (none) parts.push_back(eps(narrow(env, ~f.block)));
            if (n.hi >= 1)
                parts.push_back(
                    cat(start(n.a, env), rep(n.a, n.lo == 0 ? 0 : n.lo - 1, less1(n.hi)), true));
            r = orOf(parts, Kind::SOr);
            const auto in = domain(env);
            if (none && (f.flow & ~in) != 0) r = mask(in & ~f.block, r);
            break;
        }
        case Kind::SScope: r = scoped(n.lo, env, start(n.a, narrow(env, ~n.lo))); break;
        default: break;  // SEmpty
    }
    started_.emplace(key, r);
    return r;
}

// Property code begun with context env: its operands all have env, and the
// consequent of an implication begins with each match of its antecedent.
std::uint32_t PropertyEngine::startProperty(std::uint32_t code, std::uint32_t env) {
    if (!locals_ || isConst(code)) return code;
    const auto key = std::pair{code, env};
    if (const auto found = started_.find(key); found != started_.end()) return found->second;
    const Node n = nodes_[code];
    const auto p = [&](std::uint32_t c) { return startProperty(c, env); };
    Node m = n;
    std::uint32_t r = code;
    switch (n.kind) {
        case Kind::PSeq:
        case Kind::PImp:
            m.a = start(n.a, env);
            r = make(std::move(m));
            break;
        case Kind::PNot: r = negate(p(n.a)); break;
        case Kind::PMark: r = mark(p(n.a)); break;
        case Kind::PAnd:
        case Kind::POr: {
            std::vector<std::uint32_t> parts;
            parts.reserve(n.list.size());
            for (const auto c : n.list)
                parts.push_back(p(c));
            r = n.kind == Kind::PAnd ? andOf(parts) : propOr(parts);
            break;
        }
        case Kind::PImplies:
        case Kind::PIff:
        case Kind::PUntil:
            m.a = p(n.a);
            m.b = p(n.b);
            r = make(std::move(m));
            break;
        case Kind::PIf:
            m.env = env;
            m.a = p(n.a);
            m.b = p(n.b);
            r = make(std::move(m));
            break;
        case Kind::PShift:
        case Kind::PAlways:
        case Kind::PEventually:
            m.a = p(n.a);
            r = make(std::move(m));
            break;
        case Kind::PAccept:
        case Kind::PReject:
            m.env = env;
            m.a = p(n.a);
            r = make(std::move(m));
            break;
        case Kind::PAgain:
            m.env = env;
            r = make(std::move(m));
            break;
        default: break;
    }
    started_.emplace(key, r);
    return r;
}

std::uint32_t PropertyEngine::intern(std::vector<std::uint64_t> words) {
    if (const auto found = envIds_.find(words); found != envIds_.end()) return found->second;
    const auto id = static_cast<std::uint32_t>(envs_.size());
    envs_.push_back(words);
    envIds_.emplace(std::move(words), id);
    return id;
}

// env without the locals outside `keep`.
std::uint32_t PropertyEngine::narrow(std::uint32_t env, std::uint64_t keep) {
    const auto drop = domain(env) & ~keep;
    if (drop == 0) return env;
    auto words = envs_[env];
    words[0] &= keep;
    for (std::uint32_t i = 0; i < chunks_.size(); ++i)
        if ((drop & bit(i)) != 0) std::fill_n(words.begin() + offsets_[i], 2 * chunks_[i], 0);
    return intern(std::move(words));
}

// The locals mx of x and, of the rest, the locals my of y.
std::uint32_t PropertyEngine::merge(std::uint32_t x, std::uint64_t mx, std::uint32_t y,
                                    std::uint64_t my) {
    const auto fromX = domain(x) & mx, fromY = domain(y) & my & ~fromX;
    if (fromY == 0 && fromX == domain(x)) return x;
    std::vector<std::uint64_t> words(envs_[x].size(), 0);
    words[0] = fromX | fromY;
    for (std::uint32_t i = 0; i < chunks_.size(); ++i) {
        const auto* from = (fromX & bit(i)) != 0   ? &envs_[x]
                           : (fromY & bit(i)) != 0 ? &envs_[y]
                                                   : nullptr;
        if (from)
            std::copy_n(from->begin() + offsets_[i], 2 * chunks_[i], words.begin() + offsets_[i]);
    }
    return intern(std::move(words));
}

// (1, v = e): env with local v the item's value under env.
std::uint32_t PropertyEngine::assign(std::uint32_t item, std::uint32_t local, std::uint32_t env) {
    auto words = envs_[env];
    std::vector<std::uint64_t> value(2 * std::size_t{chunks_[local]}, 0);
    hooks_.apply(hooks_.context, item, valuation(env), value);
    std::ranges::copy(value, words.begin() + offsets_[local]);
    words[0] |= bit(local);
    return intern(std::move(words));
}

// The valuation a guard reads: env, with the end points of the detectors.
const std::vector<std::uint64_t>& PropertyEngine::valuation(std::uint32_t env) {
    valuation_ = envs_[env];
    for (const auto& d : detectors_) {
        valuation_[offsets_[d.triggered]] = d.now ? 1 : 0;
        valuation_[offsets_[d.matched]] = d.before ? 1 : 0;
    }
    valuation_[0] |= statusLocals_;
    return valuation_;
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

// `keep`: a part repeated stays repeated, so that a weighted derivative
// counts its matches as often (L18).
std::uint32_t PropertyEngine::orOf(const std::vector<std::uint32_t>& parts, Kind kind, bool keep) {
    std::vector<std::uint32_t> flat;
    for (const auto p : parts) {
        if (p == empty_) continue;
        if (nodes_[p].kind == kind)
            flat.insert(flat.end(), nodes_[p].list.begin(), nodes_[p].list.end());
        else
            flat.push_back(p);
    }
    std::ranges::sort(flat);
    if (!keep) flat.erase(std::unique(flat.begin(), flat.end()), flat.end());
    if (flat.empty()) return empty_;
    if (flat.size() == 1) return flat[0];
    Node n;
    n.kind = kind;
    n.list = std::move(flat);
    return make(std::move(n));
}

// The matches of each part, as many times as its weight (L18). An `or` of
// parts is the sum of them, each once for each time the list holds it.
std::uint32_t PropertyEngine::sumOf(const std::vector<Weighted>& parts) {
    std::vector<Weighted> flat;
    for (const auto& [p, k] : parts) {
        if (p == empty_ || k == 0) continue;
        const Node& n = nodes_[p];
        if (n.kind == Kind::SSum)
            for (std::size_t i = 0; i < n.list.size(); ++i)
                flat.emplace_back(n.list[i], mulWeights(k, n.weights[i]));
        else if (n.kind == Kind::SOr)
            for (const auto c : n.list)
                flat.emplace_back(c, k);
        else
            flat.emplace_back(p, k);
    }
    std::ranges::sort(flat);
    Node n;
    n.kind = Kind::SSum;
    for (const auto& [p, k] : flat) {
        if (!n.list.empty() && n.list.back() == p) {
            n.weights.back() = addWeights(n.weights.back(), k);
            continue;
        }
        n.list.push_back(p);
        n.weights.push_back(k);
    }
    if (n.list.empty()) return empty_;
    if (n.list.size() == 1 && n.weights[0] == 1) return n.list[0];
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
std::uint32_t PropertyEngine::andOf(const std::vector<std::uint32_t>& parts) {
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
std::uint32_t PropertyEngine::propOr(const std::vector<std::uint32_t>& parts) {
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
        b.clock = n.clock;
        return make(std::move(b));
    };
    const bool ranged = n.lo <= n.hi;
    switch (n.op) {
        case PropertyOp::Bool: return boolean(n.negated);
        case PropertyOp::True: return tick(n.clock);
        case PropertyOp::Delay: {
            const auto l = child(n.left), r = child(n.right);
            if (!l || !r || !ranged) return {};
            // r ##[m:n] s is r ##1 1[*m-1:n-1] ##1 s; ##0 is fusion (16.9.2.1).
            std::vector<std::uint32_t> parts;
            if (n.lo == 0) parts.push_back(code(Kind::SFuse, *l, *r));
            if (n.hi >= 1) {
                const auto gap = rep(tick(n.clock), n.lo == 0 ? 0 : n.lo - 1, less1(n.hi));
                parts.push_back(code(Kind::SCat, *l, code(Kind::SCat, gap, *r)));
            }
            return orOf(parts, Kind::SOr);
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
            const auto go = rep(code(Kind::SCat, rep(*notB, 0, kInf), *b), n.lo, n.hi);
            if (n.op == PropertyOp::Goto) return go;
            return code(Kind::SCat, go, rep(*notB, 0, kInf));
        }
        case PropertyOp::And: {
            const auto l = child(n.left), r = child(n.right);
            if (!l || !r) return {};
            // The composite ends at the later of the two ends (16.9.5): the
            // pairs where r ends last or with l, then those where l ends
            // last, so that each pair is one match (L18). What follows the end
            // of one operand waits for no clock.
            const auto after = [&](std::uint64_t least) { return rep(tick(any_), least, kInf); };
            return orOf({code(Kind::SIsect, code(Kind::SCat, *l, after(0)), *r),
                         code(Kind::SIsect, *l, code(Kind::SCat, *r, after(1)))},
                        Kind::SOr);
        }
        case PropertyOp::Or: {
            const auto l = child(n.left), r = child(n.right);
            if (!l || !r) return {};
            // Each match of each operand is a match (16.9.7), also when the
            // operands are the same.
            return orOf({*l, *r}, Kind::SOr, matches_);
        }
        case PropertyOp::Intersect: {
            const auto l = child(n.left), r = child(n.right);
            if (!l || !r) return {};
            return code(Kind::SIsect, *l, *r);
        }
        case PropertyOp::Within: {
            const auto l = child(n.left), r = child(n.right);
            if (!l || !r) return {};
            const auto gap = rep(tick(n.clock), 0, kInf);
            return code(Kind::SIsect, code(Kind::SCat, gap, code(Kind::SCat, *l, gap)), *r);
        }
        case PropertyOp::Throughout: {
            const auto b = boolean(false), r = child(n.right);
            if (!b || !r) return {};
            return code(Kind::SIsect, rep(*b, 0, kInf), *r);
        }
        case PropertyOp::FirstMatch: {
            const auto l = child(n.left);
            if (!l) return {};
            return code(Kind::SFirst, *l);
        }
        case PropertyOp::Assign:
        case PropertyOp::Call: {
            const bool call = n.op == PropertyOp::Call;
            if (n.pred >= predicates_ || (call && inDetector_)) return {};
            calls_ |= call;
            Node m;
            m.kind = Kind::SItem;
            m.pred = n.pred;
            m.flag = call;
            m.lo = call ? 0 : n.lo;
            m.clock = n.clock;
            return make(std::move(m));
        }
        case PropertyOp::Ends:
            // A detector lowered before this node: one whose rest holds it.
            for (std::uint32_t d = 0; d < detectors_.size(); ++d)
                if (detectors_[d].triggered == n.lo || detectors_[d].matched == n.lo) {
                    Node m;
                    m.kind = Kind::SEnds;
                    m.pred = d;
                    m.flag = detectors_[d].matched == n.lo;
                    m.lo = detectors_[d].outs;
                    m.clock = n.clock;
                    return make(std::move(m));
                }
            return {};
        case PropertyOp::Scope: {
            const auto l = child(n.left);
            if (!l) return {};
            std::uint64_t locals = 0;
            for (auto v = n.lo; v <= n.hi; ++v)
                locals |= bit(v);
            Node m;
            m.kind = Kind::SScope;
            m.lo = locals;
            m.a = *l;
            return make(std::move(m));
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
    // With several clocks, a begins at the tick of this one that is `by`
    // ticks later, also when a is on another clock.
    const auto shift = [&](std::uint32_t a, std::uint64_t by) {
        if (by == 0 && any_ == 0) return a;
        Node m;
        m.kind = Kind::PShift;
        m.a = a;
        m.lo = by;
        m.clock = n.clock;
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
            const auto number = implications_++;
            auto s = sequence(n.left);
            const auto q = prop(n.right);
            if (!s || !q) return {};
            // s |=> p is (s ##1 @(1) 1) |-> p: p begins at the next instant, and
            // waits for its clock; s #-# p is not (s |-> not p) (F.3.4.3).
            const bool next =
                n.op == PropertyOp::NonOverlapped || n.op == PropertyOp::NonOverlappedFollowedBy;
            if (next) s = code(Kind::SCat, *s, tick(any_));
            const bool follows =
                n.op == PropertyOp::FollowedBy || n.op == PropertyOp::NonOverlappedFollowedBy;
            Node m;
            m.kind = Kind::PImp;
            m.a = *s;
            m.b = follows ? negate(*q) : *q;
            m.pred = number;
            m.flag = next;
            const auto implies = make(std::move(m));
            return follows ? negate(implies) : implies;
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
            m.clock = n.clock;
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
            m.clock = n.clock;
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
            m.clock = n.clock;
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
            m.clock = n.async ? kAnyClock : n.clock;
            return make(std::move(m));
        }
        case PropertyOp::Named: {
            const auto l = prop(n.left);
            if (!l || !named_.emplace(n.lo, *l).second) return {};
            return l;
        }
        case PropertyOp::Again: {
            Node m;
            m.kind = Kind::PAgain;
            m.lo = n.lo;
            return make(std::move(m));
        }
        default: return {};
    }
}

std::optional<PropertyEngine> PropertyEngine::compile(std::span<const PropertyNode> program,
                                                      std::uint32_t predicates, bool matches,
                                                      std::size_t nodeLimit,
                                                      std::span<const std::uint32_t> localChunks,
                                                      std::uint32_t clocks) {
    if (program.empty() || program.size() >= kNone || localChunks.size() > kMaxLocals ||
        clocks == 0 || clocks > kPropertyMaxClocks ||
        std::ranges::any_of(program, [&](const auto& n) { return n.clock >= clocks; }))
        return {};
    const auto locals = static_cast<std::uint32_t>(localChunks.size());
    // The end points of the detectors are read, never assigned or scoped.
    std::uint64_t status = 0;
    for (const auto& n : program)
        if (n.op == PropertyOp::Detect) {
            if (n.lo >= locals || n.hi >= locals || n.lo == n.hi || localChunks[n.lo] != 1 ||
                localChunks[n.hi] != 1 || (status & (bit(n.lo) | bit(n.hi))) != 0)
                return {};
            status |= bit(n.lo) | bit(n.hi);
        }
    for (const auto& n : program) {
        if (n.op == PropertyOp::Assign && (n.lo >= locals || (status & bit(n.lo)) != 0)) return {};
        if (n.op == PropertyOp::Ends && (n.lo >= locals || (status & bit(n.lo)) == 0)) return {};
        if (n.op == PropertyOp::Scope && (n.lo > n.hi || n.hi >= locals ||
                                          (status & ((bit(n.hi) - bit(n.lo)) | bit(n.hi))) != 0))
            return {};
    }
    PropertyEngine e;
    for (const auto& n : program) {
        if (n.async) e.asyncAborts_.push_back(n.pred);
        if (n.op == PropertyOp::Again && std::ranges::none_of(program, [&](const auto& other) {
                return other.op == PropertyOp::Named && other.lo == n.lo;
            }))
            return {};
    }
    e.nodeLimit_ = nodeLimit;
    e.predicates_ = predicates;
    e.matches_ = matches;
    e.clocks_ = clocks;
    e.any_ = clocks == 1 && e.asyncAborts_.empty() ? 0 : kAnyClock;
    e.locals_ = locals != 0;
    e.statusLocals_ = status;
    std::size_t words = 1;
    for (const auto c : localChunks) {
        if (c == 0 || c > (std::size_t{1} << 24)) return {};
        e.chunks_.push_back(c);
        e.offsets_.push_back(static_cast<std::uint32_t>(words));
        words += 2 * std::size_t{c};
    }
    e.envs_.emplace_back(words, 0);
    e.envIds_.emplace(e.envs_[0], 0);
    const auto constant = [&](Kind k) {
        Node n;
        n.kind = k;
        return e.make(std::move(n));
    };
    e.empty_ = constant(Kind::SEmpty);
    e.eps_ = constant(Kind::SEps);
    e.trueV_ = constant(Kind::TrueV);
    e.trueN_ = constant(Kind::TrueN);
    e.falseV_ = constant(Kind::FalseV);
    e.falseN_ = constant(Kind::FalseN);
    // The detectors of the sequence methods, outermost first, then the root.
    auto root = static_cast<std::uint32_t>(program.size() - 1);
    while (program[root].op == PropertyOp::Detect) {
        const auto& d = program[root];
        if (d.left >= root || d.right >= root) return {};
        e.inDetector_ = true;
        const auto detector = e.lowerSequence(program, d.left);
        e.inDetector_ = false;
        if (!detector) return {};
        e.detectors_.push_back({*detector, e.empty_, static_cast<std::uint32_t>(d.lo),
                                static_cast<std::uint32_t>(d.hi)});
        e.detectors_.back().clock = d.clock;
        e.detectors_.back().outs = e.flowFrom(0, *detector) & ~status;
        root = d.right;
    }
    const auto lowered = matches ? e.lowerSequence(program, root) : e.lowerProperty(program, root);
    if (!lowered) return {};
    e.code_ = *lowered;
    e.root_ = matches ? e.start(*lowered, 0) : e.startProperty(*lowered, 0);
    e.scheduleCollect();
    return e;
}

bool PropertyEngine::value(std::uint32_t pred, std::uint32_t env) {
    if (!locals_) {
        auto& v = values_[pred];
        if (v < 0) v = hooks_.test(hooks_.context, pred) ? 1 : 0;
        return v != 0;
    }
    const auto key = std::pair{pred, env};
    if (const auto found = valuesIn_.find(key); found != valuesIn_.end()) return found->second;
    const bool v = hooks_.testIn(hooks_.context, pred, valuation(env));
    valuesIn_.emplace(key, v);
    return v;
}

bool PropertyEngine::read(std::uint32_t pred, std::uint32_t env, bool negated) {
    const bool holds = value(pred, env) != negated;
    if (reading_ && collecting_) collecting_->emplace_back(holds ? 1U : 0U, pred | kRead);
    return holds;
}

std::uint32_t PropertyEngine::stateOf(std::uint32_t n) {
    const auto [entry, made] = states_.try_emplace(n, nextState_);
    if (made) ++nextState_;
    return entry->second;
}

// The calls a derivation or progression reaches, kept per residual for the
// event so that each attempt that reaches a residual makes them (16.11), and
// the predicates it reads.
void PropertyEngine::note(std::uint32_t n) {
    if (collecting_ && n < effectsAt_.size() && effectsAt_[n] == event_)
        collecting_->insert(collecting_->end(), effects_[n].begin(), effects_[n].end());
}
void PropertyEngine::keepEffects(std::uint32_t n, std::vector<Effect>&& mine) {
    if (mine.empty()) return;
    std::ranges::sort(mine);
    mine.erase(std::unique(mine.begin(), mine.end()), mine.end());
    if (effectsAt_.size() <= n) {
        effectsAt_.resize(nodes_.size(), UINT64_MAX);
        effects_.resize(nodes_.size());
    }
    effectsAt_[n] = event_;
    effects_[n] = std::move(mine);
    note(n);
}

// `top`: the derivative with every Boolean true and first_match dropped,
// used only to judge whether a residual can still match (viable).
std::uint32_t PropertyEngine::derive(std::uint32_t id, bool top) {
    auto& at = weighted_ ? weightedDerivedAt_ : derivedAt_;
    auto& cache = weighted_ ? weightedDerived_ : derived_;
    if (top) {
        if (id < topDerived_.size() && topDerived_[id] != kNone) return topDerived_[id];
    } else if (id < at.size() && at[id] == event_) {
        if (keepsEffects()) note(id);
        return cache[id];
    }
    auto* outer = collecting_;
    std::vector<Effect> mine;
    collecting_ = keepsEffects() && !top ? &mine : nullptr;
    auto r = deriveNode(id, top);
    if (top) {
        collecting_ = outer;
        if (topDerived_.size() <= id) topDerived_.resize(nodes_.size(), kNone);
        topDerived_[id] = r;
        return r;
    }
    // A residual that can match on no continuation is no match now
    // (ASSERTION_COVERAGE_SPEC, "Sequences and properties").
    if (r != empty_ && !viable(r)) r = empty_;
    collecting_ = outer;
    if (at.size() <= id) {
        at.resize(nodes_.size(), UINT64_MAX);
        cache.resize(nodes_.size());
    }
    at[id] = event_;
    cache[id] = r;
    if (keepsEffects()) keepEffects(id, std::move(mine));
    return r;
}

// With weighted_, a derivative keeps the multiplicity of the matches (L18):
// the residuals reached in more than one way are summed with their weights.
// The derivative with every Boolean true, which only judges whether a match
// can come, is never weighted.
std::uint32_t PropertyEngine::deriveNode(std::uint32_t id, bool top) {
    const Node n = nodes_[id];  // copy: make() may grow nodes_
    const bool weighted = weighted_ && !top;
    switch (n.kind) {
        // A leaf waits for its clock; that every one comes is taken for `top`.
        case Kind::SBool:
            if (!top && !ticks(n.clock)) return id;
            return top || read(n.pred, n.env, n.flag) ? eps(n.env) : empty_;
        case Kind::STrue: return top || ticks(n.clock) ? eps(n.env) : id;
        case Kind::SEnds: {
            if (!top && !ticks(n.clock)) return id;
            // One thread per valuation of the matches of the detector, its
            // locals replacing those of the thread (16.10).
            if (top) return eps(n.env);
            const auto& d = detectors_[n.pred];
            std::vector<std::uint32_t> parts;
            for (const auto& words : n.flag ? d.beforeEnds : d.nowEnds)
                parts.push_back(eps(merge(n.env, ~n.lo, intern(words), n.lo)));
            return orOf(parts, Kind::SOr);
        }
        case Kind::SItem:
            // A call is made when its thread reaches it (16.11).
            if (top) return eps(n.env);
            if (!ticks(n.clock)) return id;
            if (n.flag) {
                if (collecting_) collecting_->emplace_back(n.env, n.pred);
                return eps(n.env);
            }
            return eps(assign(n.pred, static_cast<std::uint32_t>(n.lo), n.env));
        case Kind::SCat: {
            if (weighted) {
                std::vector<Weighted> parts{{cat(derive(n.a), n.b), 1}};
                if (!n.flag)
                    for (const auto& [e, k] : nullWeights(n.a))
                        parts.emplace_back(derive(start(n.b, e)), k);
                return sumOf(parts);
            }
            std::vector<std::uint32_t> parts{cat(derive(n.a, top), n.b)};
            if (!n.flag)
                forNull(n.a, [&](std::uint32_t e) { parts.push_back(derive(start(n.b, e), top)); });
            return orOf(parts, Kind::SOr);
        }
        case Kind::SFuse: {
            const auto first = derive(n.a, top);
            if (weighted) {
                std::vector<Weighted> parts{{seq(Kind::SFuse, first, n.b), 1}};
                for (const auto& [e, k] : nullWeights(first))
                    parts.emplace_back(derive(start(n.b, e)), k);
                return sumOf(parts);
            }
            std::vector<std::uint32_t> parts{seq(Kind::SFuse, first, n.b)};
            forNull(first, [&](std::uint32_t e) { parts.push_back(derive(start(n.b, e), top)); });
            return orOf(parts, Kind::SOr);
        }
        case Kind::SOr:
        case Kind::SSum: {
            if (weighted) {
                std::vector<Weighted> parts;
                parts.reserve(n.list.size());
                for (std::size_t i = 0; i < n.list.size(); ++i)
                    parts.emplace_back(derive(n.list[i]), n.kind == Kind::SSum ? n.weights[i] : 1);
                return sumOf(parts);
            }
            std::vector<std::uint32_t> parts;
            parts.reserve(n.list.size());
            for (const auto c : n.list)
                parts.push_back(derive(c, top));
            return orOf(parts, Kind::SOr);
        }
        case Kind::SIsect:
            if (weighted) return isectWeighted(derive(n.a), derive(n.b), n.lo, n.hi);
            return isect(derive(n.a, top), derive(n.b, top), n.lo, n.hi);
        case Kind::SMask: return mask(n.lo, derive(n.a, top));
        case Kind::SExit: return scoped(n.lo, n.env, derive(n.a, top));
        case Kind::SFirst: {
            if (top) return derive(n.a, true);
            // An operand that has matched has its first match: nothing follows.
            if (nullable_[n.a]) return empty_;
            const auto d = derive(n.a);
            if (!nullable_[d]) return seq(Kind::SFirst, d);
            // Every match that ends with the earliest is one (16.9.8).
            return weighted ? epsPartWeighted(d) : epsPart(d);
        }
        case Kind::SRep: return cat(derive(n.a, top), rep(n.a, n.lo ? n.lo - 1 : 0, less1(n.hi)));
        default: return empty_;  // SEmpty, SEps
    }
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
    if (id < progressedAt_.size() && progressedAt_[id] == event_) {
        if (keepsEffects()) note(id);
        return progressed_[id];
    }
    auto* outer = collecting_;
    std::vector<Effect> mine;
    if (keepsEffects()) collecting_ = &mine;
    const auto r = progressNode(id);
    collecting_ = outer;
    if (progressedAt_.size() <= id) {
        progressedAt_.resize(nodes_.size(), UINT64_MAX);
        progressed_.resize(nodes_.size());
    }
    progressedAt_[id] = event_;
    progressed_[id] = r;
    if (keepsEffects()) keepEffects(id, std::move(mine));
    return r;
}

// Whether a match of the antecedent ends at this event, from what the event
// left of it. For |=> that is of `s ##1 @(1) 1`: s has matched where only the
// tick is left, or where a residual of s that has matched is before the tick.
bool PropertyEngine::antecedentEnds(std::uint32_t derived, bool next) const {
    if (!next) return nullable_[derived];
    const auto ends = [&](std::uint32_t n) {
        return nodes_[n].kind == Kind::STrue ||
               (nodes_[n].kind == Kind::SCat && nullable_[nodes_[n].a]);
    };
    const Node& d = nodes_[derived];
    return d.kind == Kind::SOr ? std::ranges::any_of(d.list, ends) : ends(derived);
}

std::uint32_t PropertyEngine::progressNode(std::uint32_t id) {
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
            parts.reserve(n.list.size());
            for (const auto c : n.list)
                parts.push_back(progress(c));
            r = andOf(parts);
            break;
        }
        case Kind::POr: {
            std::vector<std::uint32_t> parts;
            parts.reserve(n.list.size());
            for (const auto c : n.list)
                parts.push_back(progress(c));
            r = propOr(parts);
            break;
        }
        case Kind::PImp: {
            // Each end point of the antecedent starts the consequent at this
            // event; an empty match is no end point (16.12.7).
            // The consequent begins with the context of each match.
            const auto d = derive(n.a);
            if (reading_ && collecting_ && antecedentEnds(d, n.flag))
                collecting_->emplace_back(n.pred, kAntecedent);
            std::vector<std::uint32_t> parts;
            if (!finished(d)) {
                Node m;
                m.kind = Kind::PImp;
                m.pred = n.pred;
                m.flag = n.flag;
                m.a = d;
                m.b = n.b;
                parts.push_back(make(std::move(m)));
            }
            forNull(d, [&](std::uint32_t e) { parts.push_back(progress(startProperty(n.b, e))); });
            r = andOf(parts);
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
            // Both branches begin at the tick that reads the condition
            // (16.13.2).
            if (!ticks(n.clock)) break;
            // Without an else, a false condition is a vacuous success (16.14.8 g).
            r = read(n.pred, n.env, false) ? progress(n.a) : n.flag ? progress(n.b) : trueV_;
            break;
        case Kind::PShift:
            if (!ticks(n.clock)) break;
            if (n.lo == 0)
                r = progress(n.a);
            else if (n.lo == 1 && any_ == 0)
                r = n.a;
            else {
                Node m = n;
                --m.lo;
                r = make(std::move(m));
            }
            break;
        case Kind::PAlways:
        case Kind::PEventually: {
            // always p is p now, then always p from the next event; its
            // vacuity looks at later events only while p has not failed
            // (16.14.8 p, q, r). eventually looks only while p has not held
            // (16.14.8 s, t, u).
            if (!ticks(n.clock)) break;
            const bool always = n.kind == Kind::PAlways;
            std::uint32_t rest = always ? trueV_ : falseV_;
            if (n.lo > 0) {
                Node m = n;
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
            if (!ticks(n.clock)) break;
            r = untilStep(progress(n.b), progress(n.a), id, n.flag);
            break;
        case Kind::PThen: r = then(progress(n.a), progress(n.b), n.flag); break;
        case Kind::PElse: r = orElse(progress(n.a), progress(n.b)); break;
        case Kind::PUntilStep:
            r = untilStep(progress(n.list[0]), progress(n.list[1]), progress(n.list[2]), n.flag);
            break;
        case Kind::PAccept:
        case Kind::PReject: {
            if (ticks(n.clock) && read(n.pred, n.env, false)) {
                r = n.kind == Kind::PAccept ? trueV_ : falseV_;
                break;
            }
            const auto p = progress(n.a);
            if (isConst(p)) {
                r = p;
                break;
            }
            Node m = n;
            m.a = p;
            r = make(std::move(m));
            break;
        }
        case Kind::PAgain: r = progress(startProperty(named_.find(n.lo)->second, n.env)); break;
        default: break;
    }
    return r;
}

// The detectors of the sequence methods step at every instant, before the
// attempts read them: each is 1[*0:$] ##1 s with an empty context, and a match
// that ends at this instant is an end point (16.13.6, F.6.1). `matched` keeps
// the matches until the first tick after them of the clock that reads it.
void PropertyEngine::begin(const Hooks& hooks, bool detect) {
    hooks_ = hooks;
    values_.assign(predicates_, -1);
    valuesIn_.clear();
    ++event_;
    collecting_ = nullptr;
    if (!detect) return;
    for (auto& d : detectors_) {
        const auto r = derive(orOf({d.residual, start(d.code, 0)}, Kind::SOr));
        if (ticks(d.clock)) {
            d.before = std::exchange(d.held, false);
            d.beforeEnds = std::exchange(d.heldEnds, {});
        }
        d.now = nullable_[r];
        d.held |= d.now;
        d.nowEnds.clear();
        if (d.outs != 0 && d.now) {
            const auto sorted = [](auto& ends) {
                std::ranges::sort(ends);
                ends.erase(std::unique(ends.begin(), ends.end()), ends.end());
            };
            for (const auto e : nullEnvs(r))
                d.nowEnds.push_back(envs_[narrow(e, d.outs)]);
            sorted(d.nowEnds);
            d.heldEnds.insert(d.heldEnds.end(), d.nowEnds.begin(), d.nowEnds.end());
            sorted(d.heldEnds);
        }
        d.residual = finished(r) ? empty_ : r;
    }
}

bool PropertyEngine::step(const Hooks& hooks, const Starts& starts, std::vector<Resolved>& out,
                          std::vector<Call>* calls, std::vector<Step>* steps) {
    reading_ = steps != nullptr;
    begin(hooks, !starts.late);
    const std::size_t begun = attempts_.size();
    const std::size_t first = starts.late ? begun : 0;
    for (std::size_t i = 0; i < starts.plain; ++i)
        attempts_.push_back({serial_++, root_, 0});
    for (const auto& valuation : starts.captured) {
        const auto env = intern(valuation);
        attempts_.push_back(
            {serial_++, matches_ ? this->start(code_, env) : startProperty(code_, env), env});
    }
    std::size_t kept = first, distinct = 0;
    const auto keep = [&](std::uint64_t serial, std::uint32_t node, std::uint32_t env,
                          bool matched) {
        if (keptAt_.size() <= node) keptAt_.resize(nodes_.size(), UINT64_MAX);
        if (keptAt_[node] != event_) {
            keptAt_[node] = event_;
            ++distinct;
        }
        attempts_[kept++] = {serial, node, env, matched};
    };
    std::vector<Effect> mine;
    bool over = false;
    for (std::size_t i = first; i < attempts_.size(); ++i) {
        const auto [serial, node, env, matched] = attempts_[i];
        mine.clear();
        collecting_ = (calls_ && calls) || steps ? &mine : nullptr;
        std::optional<Outcome> outcome;
        std::uint32_t next = kNone;
        std::uint64_t passes = 1;
        if (matches_) {
            // Each match passes once, with its multiplicity (16.14.3, L18).
            weighted_ = true;
            const auto d = derive(node);
            weighted_ = false;
            if (nullable_[d]) {
                outcome = Outcome::Pass;
                passes = 0;
                for (const auto& [env, k] : nullWeights(d))
                    passes = addWeights(passes, k);
                if (passes > nodeLimit_) {
                    over = true;
                    passes = nodeLimit_;
                }
            }
            if (!finished(d)) next = d;
        } else {
            const auto r = progress(node);
            if (isConst(r))
                outcome = !isTrue(r)    ? Outcome::Fail
                          : r == trueN_ ? Outcome::Pass
                                        : Outcome::Vacuous;
            else
                next = r;
        }
        collecting_ = nullptr;
        if (steps) {
            Step step{serial, {}, i >= begun ? 0 : stateOf(node)};
            const auto reads = std::ranges::partition(
                mine, [](const Effect& effect) { return (effect.second & kRead) == 0; });
            for (const auto& [holds, item] : reads)
                step.read.emplace_back(item & ~kRead, holds != 0);
            for (const auto& [number, item] : mine)
                if (item == kAntecedent) step.antecedents.push_back(number);
            std::ranges::sort(step.antecedents);
            step.antecedents.erase(std::ranges::unique(step.antecedents).begin(),
                                   step.antecedents.end());
            std::ranges::sort(step.read);
            step.read.erase(std::ranges::unique(step.read).begin(), step.read.end());
            mine.erase(reads.begin(), reads.end());
            std::erase_if(mine, [](const Effect& e) { return e.second == kAntecedent; });
            const bool passes = outcome && *outcome != Outcome::Fail;
            step.to = passes ? 1 : next != kNone ? stateOf(next) : step.from;
            step.unmatched = matches_ && !outcome && !matched && next == kNone;
            steps->push_back(std::move(step));
        }
        // Calls in the order of their items, and for each, of the values of
        // their contexts (UNSPECIFIED.md L9), whatever order they were
        // interned in.
        std::ranges::sort(mine, [&](const Effect& x, const Effect& y) {
            if (x.second != y.second) return x.second < y.second;
            return envs_[x.first] < envs_[y.first];
        });
        mine.erase(std::unique(mine.begin(), mine.end()), mine.end());
        for (const auto& [at, item] : mine)
            if (calls) calls->push_back({serial, item, valuation(at)});
        if (outcome) {
            Resolved resolved{serial, *outcome};
            if (env != 0) resolved.captured = envs_[env];
            out.insert(out.end(), passes, resolved);
        }
        if (next != kNone) keep(serial, next, env, matched || outcome);
    }
    attempts_.resize(kept);
    residualsPeak_ = std::max(residualsPeak_, distinct);
    if (nodes_.size() >= collectAt_) collect();
    return !over && nodes_.size() <= nodeLimit_;
}

bool PropertyEngine::idle(const Hooks& hooks) {
    begin(hooks);
    if (nodes_.size() >= collectAt_) collect();
    return nodes_.size() <= nodeLimit_;
}

std::size_t PropertyEngine::disableAll() {
    const auto n = attempts_.size();
    attempts_.clear();
    return n;
}

std::vector<std::uint64_t> PropertyEngine::liveAttempts() const {
    std::vector<std::uint64_t> live;
    live.reserve(attempts_.size());
    for (const auto& attempt : attempts_)
        live.push_back(attempt.serial);
    return live;
}

bool PropertyEngine::live(std::uint64_t attempt) const {
    return std::ranges::find(attempts_, attempt, &Attempt::serial) != attempts_.end();
}

bool PropertyEngine::disable(std::uint64_t attempt) {
    return std::erase_if(attempts_, [&](const Attempt& a) { return a.serial == attempt; }) != 0;
}

// Keeps the nodes the live attempts and the root reach. Children have smaller
// identities than their parents, so one ascending pass renumbers them.
void PropertyEngine::collect() {
    std::vector<bool> live(nodes_.size(), false);
    std::vector<std::uint32_t> stack{code_, root_, empty_, eps_, trueV_, trueN_, falseV_, falseN_};
    for (const auto& [number, property] : named_)
        stack.push_back(property);
    for (const auto& a : attempts_)
        stack.push_back(a.node);
    for (const auto& d : detectors_) {
        stack.push_back(d.code);
        stack.push_back(d.residual);
    }
    std::vector<bool> liveEnv(envs_.size(), false);
    liveEnv[0] = true;
    for (const auto& a : attempts_)
        liveEnv[a.env] = true;
    while (!stack.empty()) {
        const auto id = stack.back();
        stack.pop_back();
        if (live[id]) continue;
        live[id] = true;
        const auto& n = nodes_[id];
        liveEnv[n.env] = true;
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
            case Kind::PMark:
            case Kind::SMask:
            case Kind::SScope:
            case Kind::SExit: stack.push_back(n.a); break;
            case Kind::SOr:
            case Kind::SSum:
            case Kind::PAnd:
            case Kind::POr:
            case Kind::PUntilStep: stack.insert(stack.end(), n.list.begin(), n.list.end()); break;
            default: break;
        }
    }
    // The contexts the live nodes hold, in their order.
    std::vector<std::uint32_t> envNumber(envs_.size(), kNone);
    std::vector<std::vector<std::uint64_t>> oldEnvs = std::move(envs_);
    envs_.clear();
    envIds_.clear();
    for (std::uint32_t e = 0; e < oldEnvs.size(); ++e)
        if (liveEnv[e]) envNumber[e] = intern(std::move(oldEnvs[e]));
    std::vector<std::uint32_t> renumber(nodes_.size(), kNone);
    std::vector<Node> old = std::move(nodes_);
    nodes_.clear();
    nullable_.clear();
    unique_.clear();
    for (std::uint32_t id = 0; id < old.size(); ++id) {
        if (!live[id]) continue;
        Node n = std::move(old[id]);
        n.env = envNumber[n.env];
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
            case Kind::PMark:
            case Kind::SMask:
            case Kind::SScope:
            case Kind::SExit: map(n.a); break;
            case Kind::SOr:
            case Kind::SSum:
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
    for (auto* c : {&code_, &root_, &empty_, &eps_, &trueV_, &trueN_, &falseV_, &falseN_})
        *c = renumber[*c];
    for (auto& [number, property] : named_)
        property = renumber[property];
    for (auto& a : attempts_) {
        a.node = renumber[a.node];
        a.env = envNumber[a.env];
    }
    for (auto& d : detectors_) {
        d.code = renumber[d.code];
        d.residual = renumber[d.residual];
    }
    // What is reached again after no attempt had it has a new number.
    std::map<std::uint32_t, std::uint32_t> states;
    for (const auto& [node, number] : states_)
        if (live[node]) states.emplace(renumber[node], number);
    states_ = std::move(states);
    started_.clear();
    flows_.clear();
    flowKnown_.clear();
    nulls_.clear();
    nullsKnown_.clear();
    nullWeights_.clear();
    nullWeightsKnown_.clear();
    effects_.clear();
    effectsAt_.clear();
    valuesIn_.clear();
    derived_.clear();
    derivedAt_.clear();
    weightedDerived_.clear();
    weightedDerivedAt_.clear();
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
