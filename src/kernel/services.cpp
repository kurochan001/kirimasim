// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/code_coverage_abi.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/shared_body_abi.h"
#include "kirimasim/kernel/violation_abi.h"
#include "kirimasim/kernel/waiting_task_abi.h"
#include "service_tables.h"

#include "kirimasim/kernel/container_abi.h"
#include "kirimasim/kernel/event_abi.h"
#include "kirimasim/kernel/execution_abi.h"
#include "kirimasim/kernel/foreign_abi.h"
#include "kirimasim/kernel/io_abi.h"
#include "kirimasim/kernel/model_abi.h"
#include "kirimasim/kernel/net_abi.h"
#include "kirimasim/kernel/object_abi.h"
#include "kirimasim/kernel/observation_abi.h"
#include "kirimasim/kernel/place_abi.h"
#include "kirimasim/kernel/presentation_abi.h"
#include "kirimasim/kernel/process_abi.h"
#include "kirimasim/kernel/reference_abi.h"
#include "kirimasim/kernel/run_policy_abi.h"
#include "kirimasim/kernel/scalar_task_abi.h"
#include "kirimasim/kernel/severity_abi.h"
#include "kirimasim/kernel/signal_abi.h"
#include "kirimasim/kernel/task_abi.h"
#include "kirimasim/kernel/text_abi.h"
#include "kirimasim/kernel/value_abi.h"

namespace kirimasim::kernel {
namespace {
constexpr kirima_clock_api_v2 clockApi{sizeof(kirima_clock_api_v2)};
constexpr kirima_fusion_api fusionApi{sizeof(kirima_fusion_api)};
}  // namespace

const void* queryService(std::uint32_t id, std::uint32_t version) noexcept {
    switch (id) {
        case KIRIMA_SERVICE_VALUE:
            return version == KIRIMA_VALUE_VERSION ? valueService() : nullptr;
        case KIRIMA_SERVICE_IO: return version == KIRIMA_IO_VERSION ? ioService() : nullptr;
        case KIRIMA_SERVICE_REFERENCE:
            return version == KIRIMA_REFERENCE_VERSION ? referenceService() : nullptr;
        case KIRIMA_SERVICE_PROCESS:
            return version == KIRIMA_PROCESS_VERSION ? processService() : nullptr;
        case KIRIMA_SERVICE_SCALAR_TASK:
            return version == KIRIMA_SCALAR_TASK_VERSION ? scalarTaskService() : nullptr;
        case KIRIMA_SERVICE_PRESENTATION:
            return version == KIRIMA_PRESENTATION_VERSION ? presentationService() : nullptr;
        case KIRIMA_SERVICE_CONTAINER:
            return version == KIRIMA_CONTAINER_VERSION ? containerService() : nullptr;
        case KIRIMA_SERVICE_OBJECT:
            return version == KIRIMA_OBJECT_VERSION ? objectService() : nullptr;
        case KIRIMA_SERVICE_EVENT:
            return version == KIRIMA_EVENT_VERSION ? eventService() : nullptr;
        case KIRIMA_SERVICE_SIGNAL: return signalService(version);
        case KIRIMA_SERVICE_TASK: return version == KIRIMA_TASK_VERSION ? taskService() : nullptr;
        case KIRIMA_SERVICE_OBSERVATION:
            return version == KIRIMA_OBSERVATION_VERSION ? observationService() : nullptr;
        case KIRIMA_SERVICE_NET: return version == KIRIMA_NET_VERSION ? netService() : nullptr;
        case KIRIMA_SERVICE_TEXT: return version == KIRIMA_TEXT_VERSION ? textService() : nullptr;
        case KIRIMA_SERVICE_FOREIGN:
            return version == KIRIMA_FOREIGN_VERSION ? foreignService() : nullptr;
        case KIRIMA_SERVICE_PLACE:
            return version == KIRIMA_PLACE_VERSION ? placeService() : nullptr;
        case KIRIMA_SERVICE_EXECUTION:
            return version == KIRIMA_EXECUTION_VERSION ? executionService() : nullptr;
        case KIRIMA_SERVICE_RUN_POLICY:
            return version == KIRIMA_RUN_POLICY_VERSION ? runPolicyService() : nullptr;
        case KIRIMA_SERVICE_VARIABLE_SITE: {
            static constexpr kirima_site_api_v1 api{sizeof(kirima_site_api_v1)};
            return version == KIRIMA_VARIABLE_SITE_VERSION ? &api : nullptr;
        }
        case KIRIMA_SERVICE_LEVEL: {
            static constexpr kirima_level_api_v3 api{sizeof(kirima_level_api_v3)};
            return version == KIRIMA_LEVEL_VERSION ? &api : nullptr;
        }
        case KIRIMA_SERVICE_CODE_COVERAGE: {
            static constexpr kirima_code_coverage_api_v1 api{
                sizeof(kirima_code_coverage_api_v1), [](kirima_context* ctx, uint32_t point) {
                    if (!ctx || !fromC(ctx).coverage().measured(point)) return KIRIMA_ERROR;
                    fromC(ctx).coverage().hitCode(point);
                    return KIRIMA_DONE;
                }};
            if (version == KIRIMA_CODE_COVERAGE_VERSION) return &api;
            static constexpr kirima_code_coverage_api_v2 expressions{
                {sizeof(kirima_code_coverage_api_v2), api.hit},
                [](kirima_context* ctx, uint32_t expression, const uint64_t* states) {
                    if (!ctx || !states) return KIRIMA_ERROR;
                    auto& coverage = fromC(ctx).coverage();
                    const auto words = coverage.expressionWords(expression);
                    return words && coverage.hitExpression(expression, {states, words})
                               ? KIRIMA_DONE
                               : KIRIMA_ERROR;
                }};
            return version == KIRIMA_CODE_COVERAGE_EXPR_VERSION ? &expressions : nullptr;
        }
        case KIRIMA_SERVICE_WAITING_TASK: {
            static constexpr kirima_waiting_task_api_v1 api{
                sizeof(kirima_waiting_task_api_v1),
                [](kirima_context* ctx, uint32_t process, uint32_t block, const kirima_w4* inputs,
                   uint32_t count) {
                    if (!ctx || (count && !inputs)) return KIRIMA_ERROR;
                    const auto dispatch = fromC(ctx).waitingTask;
                    return dispatch.call
                               ? dispatch.call(dispatch.frame, process, block, inputs, count)
                               : KIRIMA_ERROR;
                }};
            return version == KIRIMA_WAITING_TASK_VERSION ? &api : nullptr;
        }
        case KIRIMA_SERVICE_VIOLATION: {
            static constexpr kirima_violation_api_v1 api{
                sizeof(kirima_violation_api_v1),
                [](kirima_context* ctx, uint32_t process, uint32_t site) {
                    if (!ctx) return KIRIMA_ERROR;
                    const auto dispatch = fromC(ctx).violation;
                    return dispatch.call ? dispatch.call(dispatch.frame, process, site)
                                         : KIRIMA_ERROR;
                }};
            return version == KIRIMA_VIOLATION_VERSION ? &api : nullptr;
        }
        case KIRIMA_SERVICE_SHARED_BODY: {
            static constexpr kirima_shared_body_api_v1 api{sizeof(kirima_shared_body_api_v1),
                                                           sizeof(kirima_shared_activation)};
            return version == KIRIMA_SHARED_BODY_VERSION ? &api : nullptr;
        }
        case KIRIMA_SERVICE_SEVERITY:
            return version == KIRIMA_SEVERITY_VERSION ? severityService() : nullptr;
        case KIRIMA_SERVICE_FUSION:
            if (version == KIRIMA_CLOCK_VERSION) return &clockApi;
            return version == KIRIMA_FUSION_VERSION ? &fusionApi : nullptr;
        default: return nullptr;
    }
}
}  // namespace kirimasim::kernel
