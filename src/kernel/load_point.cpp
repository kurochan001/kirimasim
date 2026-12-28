// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Load points (P6 M6 steps 4 and 5, SIR_SPEC.md "load-point", 32.4.4): the
// one place that publishes the net outside an input port on it, or each of
// the net's sources apart, and that writes the interconnect delays of the
// port and of the load points inside it that take its delays.

#include <new>
#include <stdexcept>

#include "kirimasim/kernel/strength.h"

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/module_path.h"
#include "kirimasim/kernel/sim.h"

namespace kirimasim::kernel {

bool Scheduler::configureLoadPoints(std::span<const LoadPointSpec> points) noexcept {
    const auto& bank = ctx_.strengthDrivers();
    if (begun_ || !modulePathsConfigured_ || !bank.configured_ || !loadPoints_.empty() ||
        points.size() >= UINT32_MAX)
        return false;
    try {
        const auto memory = ctx_.heap().memoryResource();
        std::pmr::vector<LoadPointState> staged(memory);
        std::pmr::vector<std::uint32_t> drivers(memory);
        std::pmr::vector<PathSpan> children(points.size(), PathSpan{}, memory);
        std::pmr::vector<std::uint32_t> order(memory);
        std::pmr::vector<std::uint8_t> passing(modulePathOrigins_.size(), 0, memory);
        std::pmr::vector<PathSpan> components(bank.components_.size(), PathSpan{}, memory);
        std::pmr::vector<std::uint32_t> byComponent(memory);
        // The nodes joined to a load point's root, marked with its index.
        std::pmr::vector<std::uint32_t> joined(bank.nodes_.size(), UINT32_MAX, memory);
        std::pmr::vector<std::uint32_t> pending(memory);
        std::pmr::vector<std::uint32_t> ofNode(bank.nodes_.size(), UINT32_MAX, memory);
        staged.reserve(points.size());
        for (std::uint32_t i = 0; i < points.size(); ++i) {
            const auto& point = points[i];
            if (point.path >= modulePathPlace_.size() ||
                (point.parent != kNoParentLoadPoint && point.parent >= i) ||
                point.root >= bank.nodes_.size() || (point.whole && !point.drivers.empty()))
                return false;
            const auto& row = modulePaths_[modulePathPlace_[point.path]].spec;
            // The only row of its origin, unconditional and of any edge,
            // publishing on a node other than the one it reads.
            if (modulePathOrigins_[row.origin].count != 1 || passing[row.origin] != 0 ||
                row.enable != ModulePathEnable::Always || row.edge != ModulePathEdge::Any ||
                bank.origins_[row.origin].node == point.root)
                return false;
            passing[row.origin] = 1;
            ofNode[bank.origins_[row.origin].node] = i;
            // Its drivers are origins of the node it reads, or of the nodes
            // that identity edges join to it at any distance, all of wire or
            // tri nets with no other edge (ports not collapsed and aliases:
            // one net, P6 M8 step 2), whose drivers resolve together as on
            // one node. A component is no net: it holds every bit of a
            // vector.
            if (!point.drivers.empty()) {
                joined[point.root] = i;
                pending.assign(1, point.root);
                while (!pending.empty()) {
                    const auto n = pending.back();
                    pending.pop_back();
                    const auto kind = bank.nodes_[n].spec.kind;
                    if (kind != NetKind::Wire && kind != NetKind::Tri) return false;
                    // A network without edges has no adjacency.
                    if (bank.adjacencyOffsets_.empty()) continue;
                    for (auto a = bank.adjacencyOffsets_[n]; a < bank.adjacencyOffsets_[n + 1];
                         ++a) {
                        const auto& edge = bank.edges_[bank.adjacency_[a]].spec;
                        if (edge.transfer != StrengthTransfer::Identity) return false;
                        const auto other = edge.first == n ? edge.second : edge.first;
                        if (joined[other] == i) continue;
                        joined[other] = i;
                        pending.push_back(other);
                    }
                }
            }
            const auto first = static_cast<std::uint32_t>(drivers.size());
            for (const auto driver : point.drivers) {
                if (driver >= bank.origins_.size() || joined[bank.origins_[driver].node] != i)
                    return false;
                drivers.push_back(driver);
            }
            auto spec = point;
            spec.drivers = {};
            staged.push_back({spec, {first, static_cast<std::uint32_t>(point.drivers.size())}, {}});
            if (point.parent != kNoParentLoadPoint) ++children[point.parent].count;
            ++components[bank.nodes_[point.root].spec.component].count;
        }
        std::uint32_t next = 0;
        for (auto& span : children) {
            span.first = next;
            next += span.count;
            span.count = 0;
        }
        order.resize(next);
        for (std::uint32_t i = 0; i < points.size(); ++i)
            if (const auto parent = points[i].parent; parent != kNoParentLoadPoint) {
                auto& span = children[parent];
                order[span.first + span.count++] = i;
            }
        next = 0;
        for (auto& span : components) {
            span.first = next;
            next += span.count;
            span.count = 0;
        }
        byComponent.resize(next);
        for (std::uint32_t i = 0; i < points.size(); ++i) {
            auto& span = components[bank.nodes_[points[i].root].spec.component];
            byComponent[span.first + span.count++] = i;
        }
        loadPoints_.swap(staged);
        loadPointDrivers_.swap(drivers);
        componentLoadPoints_.swap(components);
        componentLoadOrder_.swap(byComponent);
        loadPointChildren_.swap(children);
        loadPointChildOrder_.swap(order);
        loadPointPassing_.swap(passing);
        loadPointOfNode_.swap(ofNode);
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    } catch (const std::length_error&) {
        return false;
    }
}

void Scheduler::publishLoadPoints(std::uint32_t component) noexcept {
    if (component >= componentLoadPoints_.size()) return;
    const auto span = componentLoadPoints_[component];
    for (std::uint32_t k = 0; k < span.count; ++k)
        publishLoadPoint(componentLoadOrder_[span.first + k]);
}

void Scheduler::publishLoadPointsInside(std::uint32_t point) noexcept {
    for (const auto inside : loadPointsInside(point)) {
        publishLoadPoint(inside);
        publishLoadPointsInside(inside);
    }
}

void Scheduler::publishLoadPoint(std::uint32_t index) noexcept {
    const auto& bank = ctx_.strengthDrivers();
    auto& point = loadPoints_[index];
    const auto root = point.spec.root;
    // A force on the net of a load point around this one stands between it
    // and the net outside them all (SCHEDULER_SPEC.md 14.4).
    const std::optional<StrengthRange>* around = nullptr;
    if (loadPointForced_)
        for (auto up = point.spec.parent; up != kNoParentLoadPoint && around == nullptr;
             up = loadPoints_[up].spec.parent) {
            const auto origin =
                modulePaths_[modulePathPlace_[loadPoints_[up].spec.path]].spec.origin;
            if (const auto& held = bank.forces_[bank.origins_[origin].node]) around = &held;
        }
    // A force or a deposit on the node reaches every source's load.
    const auto& forced = around != nullptr ? *around : bank.forces_[root];
    const auto& deposited = bank.deposits_[root];
    StrengthRange value;
    if (forced) {
        value = *forced;
    } else if (deposited) {
        value = *deposited;
    } else if (point.spec.whole) {
        value = bank.values_[root];
    } else {
        auto states = detail::stateBit(0, 1);
        for (std::uint32_t d = 0; d < point.drivers.count; ++d) {
            const auto& range =
                bank.origins_[loadPointDrivers_[point.drivers.first + d]].state.committed;
            states = detail::addRange(states, range.lo, range.hi);
        }
        value = detail::finishRange(bank.nodes_[root].spec.kind, states);
    }
    if (point.published == value) return;
    point.published = value;
    // A row's delays count from its own change (32.4.4; O17: each
    // source's contribution reaches the load after its own delays), not
    // from the root's last one, which a row of a source need not follow:
    // its drivers may change while the net keeps its value. A load
    // point's path has no edge (configureLoadPoints).
    auto& path = modulePaths_[modulePathPlace_[point.spec.path]];
    path.time = time_;
    path.eligible = true;
    const auto origin = path.spec.origin;
    const auto error = driveStrength(origin, value);
    if (error != StrengthError::None && error != StrengthError::ResourceLimit)
        requestEnd(EndReason::Internal, 1);
}

std::optional<std::uint32_t> Scheduler::loadPointPath(std::uint32_t point) const noexcept {
    if (point >= loadPoints_.size()) return std::nullopt;
    return loadPoints_[point].spec.path;
}

bool Scheduler::loadPointDelayed(std::uint32_t point) const noexcept {
    if (point >= loadPoints_.size()) return false;
    const auto origin = modulePaths_[modulePathPlace_[loadPoints_[point].spec.path]].spec.origin;
    return loadPointPassing_[origin] == 0;
}

StrengthError Scheduler::writeLoadPoint(std::uint32_t point, const ModulePathDelays& delays,
                                        const ModulePathTransitionLimits& limits) noexcept {
    if (point >= loadPoints_.size()) return StrengthError::InvalidTarget;
    const auto order = loadPoints_[point].spec.path;
    const auto error = writeModulePathDelays(std::span(&order, 1), delays, &limits);
    if (error != StrengthError::None) return error;
    loadPointPassing_[modulePaths_[modulePathPlace_[order]].spec.origin] = 0;
    return StrengthError::None;
}

std::span<const std::uint32_t> Scheduler::loadPointsInside(std::uint32_t point) const noexcept {
    if (point >= loadPointChildren_.size()) return {};
    const auto span = loadPointChildren_[point];
    return std::span(loadPointChildOrder_).subspan(span.first, span.count);
}

std::vector<std::uint32_t> Scheduler::loadPointsBelow(std::span<const std::uint32_t> points) const {
    std::vector<bool> seen(loadPoints_.size(), false);
    for (const auto point : points)
        if (point < seen.size()) seen[point] = true;
    std::vector<std::uint32_t> below;
    const auto enter = [&](std::uint32_t point) {
        for (const auto inside : loadPointsInside(point))
            if (!seen[inside]) {
                seen[inside] = true;
                below.push_back(inside);
            }
    };
    for (const auto point : points)
        enter(point);
    for (std::size_t k = 0; k < below.size(); ++k)
        enter(below[k]);
    return below;
}

}  // namespace kirimasim::kernel
