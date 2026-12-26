// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Includes every public kernel header so that they are compiled as C++20.
// Keep this list in sync with src/kernel/include/kirimasim/kernel/.

#include "kirimasim/kernel/code_coverage_abi.h"
#include <type_traits>
#include <utility>

#include "kirimasim/kernel/abi.h"
#include "kirimasim/kernel/activation.h"
#include "kirimasim/kernel/bits.h"
#include "kirimasim/kernel/c_vector.h"
#include "kirimasim/kernel/container_abi.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/counters.h"
#include "kirimasim/kernel/coverage.h"
#include "kirimasim/kernel/coverage_access.h"
#include "kirimasim/kernel/disable_plan.h"
#include "kirimasim/kernel/dpi_array.h"
#include "kirimasim/kernel/dpi_scopes.h"
#include "kirimasim/kernel/dpi_task.h"
#include "kirimasim/kernel/dump.h"
#include "kirimasim/kernel/dump_ports.h"
#include "kirimasim/kernel/edge.h"
#include "kirimasim/kernel/entry_list.h"
#include "kirimasim/kernel/event_abi.h"
#include "kirimasim/kernel/execution.h"
#include "kirimasim/kernel/execution_abi.h"
#include "kirimasim/kernel/files.h"
#include "kirimasim/kernel/foreign_abi.h"
#include "kirimasim/kernel/format.h"
#include "kirimasim/kernel/frame_value.h"
#include "kirimasim/kernel/heap.h"
#include "kirimasim/kernel/id.h"
#include "kirimasim/kernel/io_abi.h"
#include "kirimasim/kernel/job_queues.h"
#include "kirimasim/kernel/logic_array.h"
#include "kirimasim/kernel/managed_event.h"
#include "kirimasim/kernel/memfile.h"
#include "kirimasim/kernel/model_abi.h"
#include "kirimasim/kernel/model_place.h"
#include "kirimasim/kernel/model_references.h"
#include "kirimasim/kernel/model_resources.h"
#include "kirimasim/kernel/module_path.h"
#include "kirimasim/kernel/mos.h"
#include "kirimasim/kernel/nba.h"
#include "kirimasim/kernel/net_abi.h"
#include "kirimasim/kernel/object_abi.h"
#include "kirimasim/kernel/objects.h"
#include "kirimasim/kernel/observation_abi.h"
#include "kirimasim/kernel/pattern.h"
#include "kirimasim/kernel/place_abi.h"
#include "kirimasim/kernel/presentation_abi.h"
#include "kirimasim/kernel/process_abi.h"
#include "kirimasim/kernel/process_control.h"
#include "kirimasim/kernel/property_engine.h"
#include "kirimasim/kernel/random.h"
#include "kirimasim/kernel/reference_abi.h"
#include "kirimasim/kernel/resource_abi.h"
#include "kirimasim/kernel/run_policy.h"
#include "kirimasim/kernel/run_policy_abi.h"
#include "kirimasim/kernel/scalar_task_abi.h"
#include "kirimasim/kernel/scalar_value.h"
#include "kirimasim/kernel/scan.h"
#include "kirimasim/kernel/sdf.h"
#include "kirimasim/kernel/sdf_annotate.h"
#include "kirimasim/kernel/severity.h"
#include "kirimasim/kernel/severity_abi.h"
#include "kirimasim/kernel/shared_body_abi.h"
#include "kirimasim/kernel/signal_abi.h"
#include "kirimasim/kernel/sim.h"
#include "kirimasim/kernel/stack.h"
#include "kirimasim/kernel/store.h"
#include "kirimasim/kernel/strength.h"
#include "kirimasim/kernel/strength_drivers.h"
#include "kirimasim/kernel/strength_store.h"
#include "kirimasim/kernel/strength_value.h"
#include "kirimasim/kernel/strings.h"
#include "kirimasim/kernel/task_abi.h"
#include "kirimasim/kernel/text_abi.h"
#include "kirimasim/kernel/timing_check.h"
#include "kirimasim/kernel/udp.h"
#include "kirimasim/kernel/urandom.h"
#include "kirimasim/kernel/value_abi.h"
#include "kirimasim/kernel/variable_site_guard.h"
#include "kirimasim/kernel/violation_abi.h"
#include "kirimasim/kernel/vpi.h"
#include "kirimasim/kernel/w4.h"
#include "kirimasim/kernel/w4ops.h"
#include "kirimasim/kernel/waiting_task_abi.h"
#include "kirimasim/kernel/wide.h"

static_assert(__cplusplus == 202002L, "this file must be compiled as C++20");
// A C callback takes the global struct tag. Its C++ caller must use that same type.
static_assert(std::is_same_v<struct kirima_w4, kirimasim::kernel::W4>);

namespace {
using kirimasim::kernel::PatternValue;

// Recursive borrowed ranges must support every value-transfer operation in
// C++20, without allocating or copying the pointees.
constexpr bool patternValueTransfersBorrowedRanges() {
    const PatternValue children[1]{};
    const PatternValue keys[1]{};
    PatternValue original;
    original.kind = PatternValue::Kind::Associative;
    original.children = {children, 1};
    original.keys = {keys, 1};
    const PatternValue copied(original);
    PatternValue assigned;
    assigned = copied;
    PatternValue moved(std::move(original));
    PatternValue moveAssigned;
    moveAssigned = std::move(assigned);
    const PatternValue* views[]{&copied, &moved, &moveAssigned};
    for (const auto* view : views)
        if (view->kind != PatternValue::Kind::Associative || view->children.data() != children ||
            view->children.size() != 1 || view->keys.data() != keys || view->keys.size() != 1)
            return false;
    return true;
}
static_assert(patternValueTransfersBorrowedRanges());
static_assert(std::is_nothrow_copy_constructible_v<PatternValue>);
static_assert(std::is_nothrow_move_constructible_v<PatternValue>);
static_assert(std::is_nothrow_copy_assignable_v<PatternValue>);
static_assert(std::is_nothrow_move_assignable_v<PatternValue>);
static_assert(std::is_trivially_destructible_v<PatternValue>);
}  // namespace

// Probe public C++20 types/noexcept; MosStrength checks numeric semantics.
static_assert(std::is_same_v<decltype(kirimasim::kernel::mosStrength(
                                 kirimasim::kernel::MosKind::Rcmos, {7, 7}, {1, 0}, {0, 0})),
                             std::optional<kirimasim::kernel::StrengthRange>>);
static_assert(std::is_same_v<decltype(kirimasim::kernel::transferStrength(
                                 kirimasim::kernel::StrengthTransfer::Identity, {0, 0})),
                             std::optional<kirimasim::kernel::StrengthRange>>);
static_assert(noexcept(kirimasim::kernel::mosStrength(kirimasim::kernel::MosKind::Cmos, {0, 0},
                                                      {1, 1}, {0, 1})));
#include "kirimasim/kernel/vpi.h"
#include "vpi_user.h"
