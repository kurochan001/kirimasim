// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/valsem/passive.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace kirimasim::valsem {
Conduction passiveConduction(Logic control, bool activeHigh) {
    switch (control) {
        case Logic::Zero: return activeHigh ? Conduction::Off : Conduction::On;
        case Logic::One: return activeHigh ? Conduction::On : Conduction::Off;
        case Logic::X:
        case Logic::Z: return Conduction::Uncertain;
    }
    return Conduction::Uncertain;
}

namespace {
bool core(NetKind kind) {
    switch (kind) {
        case NetKind::Wire:
        case NetKind::Tri:
        case NetKind::Wand:
        case NetKind::Triand:
        case NetKind::Wor:
        case NetKind::Trior:
        case NetKind::Uwire:
        case NetKind::Trireg: return true;
        default: return false;
    }
}
}  // namespace
std::optional<std::vector<Signal>> resolvePassive(std::span<const NetKind> kinds,
                                                  std::span<const PassiveRoot> roots,
                                                  std::span<const PassiveEdge> edges) {
    return resolvePassive(kinds, roots, edges, {});
}

std::optional<std::vector<Signal>> resolvePassive(std::span<const NetKind> kinds,
                                                  std::span<const PassiveRoot> underlying,
                                                  std::span<const PassiveEdge> edges,
                                                  std::span<const std::optional<Logic>> forced) {
    if (kinds.empty() || !std::ranges::all_of(kinds, core)) return std::nullopt;
    if (!forced.empty() && forced.size() != kinds.size()) return std::nullopt;
    const auto isForced = [&](std::size_t n) { return !forced.empty() && forced[n].has_value(); };
    const auto forceSignal = [&](std::size_t n) -> std::optional<Signal> {
        switch (*forced[n]) {
            case Logic::Zero: return Signal{-6, -6};
            case Logic::One: return Signal{6, 6};
            case Logic::X: return Signal{-6, 6};
            case Logic::Z: return Signal{0, 0};
        }
        return std::nullopt;
    };
    for (std::size_t n = 0; n < kinds.size(); ++n)
        if (isForced(n) && !forceSignal(n)) return std::nullopt;
    for (const auto& root : underlying)
        if (root.node >= kinds.size() || root.value.lo < -7 || root.value.hi > 7 ||
            root.value.lo > root.value.hi)
            return std::nullopt;
    for (const auto& edge : edges)
        if (edge.first >= kinds.size() || edge.second >= kinds.size() ||
            !transferStrength(edge.transfer, {1, 1}) ||
            (edge.state != Conduction::Off && edge.state != Conduction::On &&
             edge.state != Conduction::Uncertain))
            return std::nullopt;
    // Independent slow reachability check for static uwire ownership.
    for (std::size_t n = 0; n < kinds.size(); ++n) {
        if (kinds[n] != NetKind::Uwire) continue;
        std::vector<bool> seen(kinds.size());
        std::vector<std::size_t> work{n};
        seen[n] = true;
        while (!work.empty()) {
            const auto from = work.back();
            work.pop_back();
            for (const auto& edge : edges) {
                if (edge.first != from && edge.second != from) continue;
                const auto to = edge.first == from ? edge.second : edge.first;
                if (!seen[to]) {
                    seen[to] = true;
                    work.push_back(to);
                }
            }
        }
        unsigned count = 0;
        for (const auto& root : underlying)
            if (seen[root.node]) ++count;
        if (count > 1) return std::nullopt;
    }
    // Keep the original physical-root validation above, then form this
    // world's sources. A force replaces roots located at its node, not
    // the node's connectivity or roots that merely pass through it.
    std::vector<PassiveRoot> roots;
    roots.reserve(underlying.size() + forced.size());
    for (const auto& root : underlying)
        if (!isForced(root.node)) roots.push_back(root);
    for (std::size_t n = 0; n < kinds.size(); ++n)
        if (isForced(n)) roots.push_back({static_cast<std::uint32_t>(n), *forceSignal(n)});
    std::vector<Signal> result(kinds.size(), {8, -8});
    std::vector<bool> world(edges.size());
    std::vector<int> choices;
    choices.reserve(roots.size());
    for (const auto& root : roots)
        choices.push_back(root.value.lo);
    bool moreWorlds = true;
    while (moreWorlds) {
        for (std::size_t r = 0; r < roots.size(); ++r)
            choices[r] = roots[r].value.lo;
        bool morePoints = true;
        while (morePoints) {
            std::vector<std::vector<Signal>> contributions(kinds.size());
            for (std::size_t r = 0; r < roots.size(); ++r) {
                std::vector<int> best(kinds.size());
                std::vector<bool> visited(kinds.size());
                const auto visit = [&](auto&& self, std::uint32_t from, int rank) -> void {
                    best[from] = std::max(best[from], rank);
                    visited[from] = true;
                    for (std::size_t e = 0; e < edges.size(); ++e) {
                        const auto& edge = edges[e];
                        if (edge.state == Conduction::Off ||
                            (edge.state == Conduction::Uncertain && !world[e]))
                            continue;
                        if (edge.first != from && edge.second != from) continue;
                        const auto to = edge.first == from ? edge.second : edge.first;
                        if (visited[to]) continue;
                        const auto mapped = transferStrength(edge.transfer, {rank, rank});
                        if (mapped) self(self, to, mapped->lo);
                    }
                    visited[from] = false;
                };
                const int point = choices[r];
                visit(visit, roots[r].node, point < 0 ? -point : point);
                for (std::size_t n = 0; n < kinds.size(); ++n) {
                    const int value = point < 0 ? -best[n] : best[n];
                    contributions[n].push_back({value, value});
                }
            }
            for (std::size_t n = 0; n < kinds.size(); ++n) {
                const auto value = resolveSignals(kinds[n], contributions[n]);
                result[n].lo = std::min(result[n].lo, value.lo);
                result[n].hi = std::max(result[n].hi, value.hi);
            }
            morePoints = false;
            for (std::size_t r = 0; r < roots.size(); ++r) {
                if (choices[r] < roots[r].value.hi) {
                    ++choices[r];
                    morePoints = true;
                    break;
                }
                choices[r] = roots[r].value.lo;
            }
        }
        moreWorlds = false;
        for (std::size_t e = 0; e < edges.size(); ++e) {
            if (edges[e].state != Conduction::Uncertain) continue;
            world[e] = !world[e];
            if (world[e]) {
                moreWorlds = true;
                break;
            }
        }
    }
    for (std::size_t n = 0; n < kinds.size(); ++n)
        if (isForced(n)) result[n] = *forceSignal(n);
    return result;
}

namespace {
bool mayBeZ(Signal s) {
    return (s.lo == 0 && s.hi == 0) || (s.lo < 0 && s.hi == 0) || (s.lo == 0 && s.hi > 0);
}
Logic logicOf(Signal s) {
    if (s.lo == 0 && s.hi == 0) return Logic::Z;
    if (s.hi < 0) return Logic::Zero;
    if (s.lo > 0) return Logic::One;
    return Logic::X;
}
std::optional<Signal> chargeSignal(const Charge& c) {
    const int s = c.size;
    switch (c.stored) {
        case Logic::Zero: return Signal{-s, -s};
        case Logic::One: return Signal{s, s};
        case Logic::X: return Signal{-s, s};
        case Logic::Z: return std::nullopt;
    }
    return std::nullopt;
}
}  // namespace

std::optional<ChargedNetwork> resolveCharged(std::span<const NetKind> kinds,
                                             std::span<const Charge> charges,
                                             std::span<const PassiveRoot> roots,
                                             std::span<const PassiveEdge> edges,
                                             std::span<const std::optional<Logic>> forced) {
    if (!charges.empty() && charges.size() != kinds.size()) return std::nullopt;
    for (std::size_t n = 0; n < charges.size(); ++n) {
        const auto size = charges[n].size;
        if ((size != 0) != (kinds[n] == NetKind::Trireg) ||
            (size != 0 && size != 1 && size != 2 && size != 4))
            return std::nullopt;
    }
    if (std::ranges::any_of(kinds, [](NetKind k) { return k == NetKind::Trireg; }) &&
        charges.empty())
        return std::nullopt;
    ChargedNetwork out{std::vector<Signal>(kinds.size(), {8, -8}),
                       std::vector<Logic>(kinds.size(), Logic::Z), std::vector<bool>(kinds.size())};
    std::vector<PassiveEdge> fixed(edges.begin(), edges.end());
    std::vector<bool> world(edges.size());
    bool more = true;
    while (more) {
        for (std::size_t e = 0; e < edges.size(); ++e)
            if (edges[e].state == Conduction::Uncertain)
                fixed[e].state = world[e] ? Conduction::On : Conduction::Off;
        const auto physical = resolvePassive(kinds, roots, fixed, forced);
        if (!physical) return std::nullopt;
        // Charge moves only among nodes that nothing may drive.
        // A forced node is driven: it holds the forced value, adds no charge
        // and shows its force, while charge may still pass through it, as
        // remote roots do (approved MOS/switch contract 5).
        const auto isForced = [&](std::size_t n) { return !forced.empty() && forced[n]; };
        std::vector<PassiveRoot> sources;
        for (std::size_t n = 0; n < charges.size(); ++n) {
            if (charges[n].size == 0 || isForced(n) || !mayBeZ((*physical)[n])) continue;
            if (const auto signal = chargeSignal(charges[n]))
                sources.push_back({static_cast<std::uint32_t>(n), *signal});
        }
        std::vector<PassiveEdge> open;
        for (const auto& edge : fixed)
            if (mayBeZ((*physical)[edge.first]) && mayBeZ((*physical)[edge.second]))
                open.push_back(edge);
        // Uwire ownership is a property of the drivers, checked above; the
        // charge pass resolves the uwire nodes it reaches as wires.
        std::vector<NetKind> chargeKinds(kinds.begin(), kinds.end());
        for (auto& kind : chargeKinds)
            if (kind == NetKind::Uwire) kind = NetKind::Wire;
        const auto charge = resolvePassive(chargeKinds, sources, open);
        if (!charge) return std::nullopt;
        for (std::size_t n = 0; n < kinds.size(); ++n) {
            const auto p = (*physical)[n];
            const auto c = (*charge)[n];
            Signal value = p;
            if (isForced(n))
                value = p;
            else if (p.lo == 0 && p.hi == 0)
                value = c;
            else if (mayBeZ(p) && !(c.lo == 0 && c.hi == 0)) {
                const Signal driven = p.hi == 0 ? Signal{p.lo, -1} : Signal{1, p.hi};
                value = {std::min(driven.lo, c.lo), std::max(driven.hi, c.hi)};
            }
            out.values[n].lo = std::min(out.values[n].lo, value.lo);
            out.values[n].hi = std::max(out.values[n].hi, value.hi);
            if (isForced(n) || !(p.lo == 0 && p.hi == 0)) out.driven[n] = true;
        }
        more = false;
        for (std::size_t e = 0; e < edges.size(); ++e) {
            if (edges[e].state != Conduction::Uncertain) continue;
            world[e] = !world[e];
            if (world[e]) {
                more = true;
                break;
            }
        }
    }
    for (std::size_t n = 0; n < kinds.size(); ++n)
        out.stored[n] = charges.empty() || charges[n].size == 0 ? Logic::Z : logicOf(out.values[n]);
    return out;
}
}  // namespace kirimasim::valsem
