// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/vm/native_module.h"
#include "kirimasim/kernel/code_coverage_abi.h"

#include <algorithm>
#include <cstddef>
#include <tuple>

#include "kirimasim/kernel/abi.h"
#include "kirimasim/kernel/waiting_task_abi.h"
#include "kirimasim/sir/clock_domain.h"
#include "kirimasim/sir/frame_layout.h"

namespace kirimasim::vm {

namespace {
const kirima_clock_domain_v2* attachClock(const sir::Design& d, const kirima_module_table* base) {
    const auto* api = kirima_get_kernel_api();
    if (base->table_bytes < sizeof(kirima_clock_module_v2) || !api->query_service) return nullptr;
    const auto& ext = *reinterpret_cast<const kirima_clock_module_v2*>(base);
    if (ext.service.id != KIRIMA_SERVICE_FUSION || ext.service.version != KIRIMA_CLOCK_VERSION ||
        ext.domain_count != 1 || !ext.domains || ext.prefix.prefix.service.id ||
        ext.prefix.prefix.service.version)
        return nullptr;
    const auto* service = static_cast<const kirima_clock_api_v2*>(
        api->query_service(KIRIMA_SERVICE_FUSION, KIRIMA_CLOCK_VERSION));
    if (!service || service->table_bytes < sizeof(*service)) return nullptr;
    const auto plan = sir::directClockDomain(d);
    const auto& domain = *ext.domains;
    if (!plan || !domain.evaluate || !domain.clocked || !domain.targets || !domain.comb ||
        domain.clocked_count != plan->clocked.size() || domain.nba_count != domain.clocked_count ||
        domain.comb_count != plan->fanout.size())
        return nullptr;
    for (std::size_t i = 0; i < plan->clocked.size(); ++i)
        if (domain.clocked[i] != plan->clocked[i].process.index() ||
            domain.targets[i] != plan->clocked[i].output.index())
            return nullptr;
    for (std::size_t i = 0; i < plan->fanout.size(); ++i)
        if (domain.comb[i] != plan->fanout[i].process.index()) return nullptr;
    return &domain;
}

// The kernel compares the tables with the waits of the run when it first uses
// them (Scheduler::bindLevels).
const kirima_level_module_v2* attachLevels(const kirima_module_table* base) {
    const auto* api = kirima_get_kernel_api();
    if (base->table_bytes < sizeof(kirima_level_module_v2) || !api->query_service) return nullptr;
    const auto& ext = *reinterpret_cast<const kirima_level_module_v2*>(base);
    return ext.service.id == KIRIMA_SERVICE_LEVEL && ext.service.version == KIRIMA_LEVEL_VERSION &&
                   ext.function_count && ext.functions && ext.first && ext.marks
               ? &ext
               : nullptr;
}
}  // namespace

std::string attachModule(const sir::VerifiedDesign& verified, const NativeFacts& facts,
                         const kirima_module_table* descriptor,
                         const std::array<std::uint8_t, 32>& digest, AttachedModule& out) {
    if (descriptor == nullptr) return "native module has no model table";
    const auto* api = kirima_get_kernel_api();
    kirima_model_identity identity{1, KIRIMA_MODEL_LAYOUT_64_V1, {}};
    std::ranges::copy(digest, identity.design_sha256);
    std::vector<kirima_model_layout> layouts;
    layouts.reserve(facts.bodies.size());
    std::vector<std::vector<kirima_model_field>> fields(facts.bodies.size());
    for (const auto id : facts.bodies) {
        const auto& frame = verified.design().process(id).frame;
        auto& rows = fields[layouts.size()];
        const auto collect = [](void* raw, const sir::FrameVar&, const sir::FrameFieldLayout& f) {
            static_cast<std::vector<kirima_model_field>*>(raw)->push_back(
                {f.offset.value_or(UINT64_MAX), f.logicalOffset, f.size, f.elements, f.id.index(),
                 f.chunksPerElement});
        };
        const auto layout = sir::framePayloadLayout(frame, collect, &rows);
        if (!layout) return "unrecognized native frame layout";
        layouts.push_back({KIRIMA_MODEL_PROCESS, id.index(),
                           static_cast<std::uint32_t>(rows.size()), sir::kFrameCellAlignment,
                           layout->bytes, layout->logicalBytes, rows.data()});
    }
    if (kirima_validate_module(api, descriptor, &identity, layouts.data(),
                               static_cast<std::uint32_t>(layouts.size())) != KIRIMA_MODULE_OK)
        return "native module identity or layout mismatch";
    const auto expectedCoverage = facts.expressionCoverage ? KIRIMA_CODE_COVERAGE_EXPR_VERSION
                                  : facts.codeCoverage     ? KIRIMA_CODE_COVERAGE_VERSION
                                                           : 0u;
    std::uint32_t coverage = 0;
    for (std::uint32_t i = 0; i < descriptor->service_count; ++i)
        if (descriptor->services[i].id == KIRIMA_SERVICE_CODE_COVERAGE)
            coverage = descriptor->services[i].version;
    if (coverage != expectedCoverage || (coverage && verified.design().codeKinds.empty()))
        return "native module code coverage service mismatch";
    if (facts.callsWaitingTasks &&
        (!descriptor->services ||
         std::none_of(descriptor->services, descriptor->services + descriptor->service_count,
                      [](const auto& r) {
                          return r.id == KIRIMA_SERVICE_WAITING_TASK &&
                                 r.version == KIRIMA_WAITING_TASK_VERSION;
                      })))
        return "waiting caller missing required service";
    const kirima_fusion_body* fusion = nullptr;
    if (facts.hasFusion && descriptor->table_bytes >= sizeof(kirima_fusion_module)) {
        const auto& extension = *reinterpret_cast<const kirima_fusion_module*>(descriptor);
        const auto& body = extension.fusion;
        const auto* capability = api->query_service
                                     ? static_cast<const kirima_fusion_api*>(api->query_service(
                                           KIRIMA_SERVICE_FUSION, KIRIMA_FUSION_VERSION))
                                     : nullptr;
        if (extension.service.id == KIRIMA_SERVICE_FUSION &&
            extension.service.version == KIRIMA_FUSION_VERSION && capability &&
            capability->table_bytes >= sizeof(kirima_fusion_api) && body.evaluate && body.slots &&
            body.members && body.slot_count && body.slot_count <= verified.design().slots.size() &&
            body.member_count >= 2 && body.member_count <= 64)
            fusion = &body;
    }
    const kirima_site_module_v1* sites = nullptr;
    if (!facts.variableSites.empty() && descriptor->table_bytes >= sizeof(kirima_site_module_v1)) {
        const auto& prefix = *reinterpret_cast<const kirima_fusion_module*>(descriptor);
        const bool v1 = prefix.service.id == KIRIMA_SERVICE_FUSION &&
                        prefix.service.version == KIRIMA_FUSION_VERSION;
        const bool absent = !prefix.service.id && !prefix.service.version;
        const auto* capability =
            api->query_service ? static_cast<const kirima_site_api_v1*>(api->query_service(
                                     KIRIMA_SERVICE_VARIABLE_SITE, KIRIMA_VARIABLE_SITE_VERSION))
                               : nullptr;
        if ((v1 || absent) && capability && capability->table_bytes >= sizeof(*capability)) {
            const auto& ext = *reinterpret_cast<const kirima_site_module_v1*>(descriptor);
            if (ext.site_service.id == KIRIMA_SERVICE_VARIABLE_SITE &&
                ext.site_service.version == KIRIMA_VARIABLE_SITE_VERSION) {
                if (ext.site_count != facts.variableSites.size() || !ext.sites || !ext.entries)
                    return "invalid native variable site table";
                for (std::size_t i = 0; i < ext.site_count; ++i) {
                    const auto& site = ext.sites[i];
                    const auto& expected = facts.variableSites[i];
                    if (std::tie(site.process_row, site.store_ordinal, site.sir_slot, site.element,
                                 site.lsb, site.width, site.element_width, site.domain) !=
                        std::tie(expected.process, expected.ordinal, expected.slot,
                                 expected.element, expected.lsb, expected.width,
                                 expected.elementWidth, expected.domain))
                        return "native variable site disagrees with verified store";
                }
                sites = &ext;
            }
        }
    }
    out = {descriptor, fusion, sites, sites ? attachClock(verified.design(), descriptor) : nullptr,
           attachLevels(descriptor)};
    return {};
}

void bindModules(RunOptions& run, const NativeFacts& regular, const AttachedModule& four,
                 const NativeFacts* known, const AttachedModule* two,
                 const std::vector<KnownIsland>& guards) {
    if (four.descriptor == nullptr) return;
    const bool alternate = known != nullptr && two != nullptr && two->descriptor != nullptr;
    run.variableModule = four.sites;
    run.clockDomain = four.clock;
    run.combFusion = four.fusion;
    run.levels = four.levels;
    if (alternate) {
        run.knownCombFusion = two->fusion;
        run.knownIslands.reserve(guards.size());
        for (const auto& guard : guards)
            run.knownIslands.push_back(guard);
    }
    std::size_t first = 0, second = 0;
    for (auto& member : run.islands) {
        if (first < regular.bodies.size() && regular.bodies[first] == member.process)
            member.native = four.descriptor->bodies[first++].resume;
        if (alternate && second < known->bodies.size() && known->bodies[second] == member.process)
            member.nativeKnown = two->descriptor->bodies[second++].resume;
    }
    // Ordinary processes follow the island members in the generated descriptor.
    // Their own VM frames retain the original wait and notification order.
    if (run.tierCheck) run.checkpointBodies = regular.checkpointBodies;
    for (const auto& [process, slot] : regular.countedLoopSlots) {
        if (run.countedLoopSlots.size() <= process.index())
            run.countedLoopSlots.resize(std::size_t{process.index()} + 1, sir::kNone);
        run.countedLoopSlots[process.index()] = slot;
    }
    // A body that enters its own waits runs its other entries on the VM.
    for (const auto& [process, tokens] : regular.waitEntries) {
        if (run.generatedEntries.size() <= process.index())
            run.generatedEntries.resize(std::size_t{process.index()} + 1);
        run.generatedEntries[process.index()] = tokens;
    }
    for (; first < regular.bodies.size(); ++first) {
        const auto process = regular.bodies[first].index();
        const auto& body = four.descriptor->bodies[first];
        if (std::ranges::binary_search(regular.waitingCallers, regular.bodies[first])) {
            if (run.waitingCallers.size() <= process)
                run.waitingCallers.resize(std::size_t{process} + 1);
            run.waitingCallers[process] = &body;
        } else {
            if (run.combinationalBodies.size() <= process)
                run.combinationalBodies.resize(std::size_t{process} + 1);
            run.combinationalBodies[process] = body.resume;
        }
    }
}

}  // namespace kirimasim::vm
