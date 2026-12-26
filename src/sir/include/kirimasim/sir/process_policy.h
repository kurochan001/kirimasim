// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/sir/design.h"

namespace kirimasim::sir {

/// Derived from the verified process, hierarchy and trigger records. These
/// decisions are available to any execution tier without extending the wire.
enum class ProcessStart {
    Invalid,
    Child,
    StaticInit,
    Postponed,
    Continuous,
    Always,
    Initial,
    Combinational,
    ArmNow,
    ArmAfterRegistration,
    RunEntryBeforeStart,
    Final,
    Override
};
enum class ProcessRegistration { Active, Reactive, ProgramInitial, NetResolver };
struct ProcessPolicy {
    ProcessStart start;
    ProcessRegistration registration;
    bool procedureRng;
};
/// The `$assert.property` call of a process that describes a concurrent
/// property (SIR_SPEC 5.12), or nullptr. The front writes such a process as an
/// initial one, but it is no initial procedure (IEEE 1800-2023 24.3).
const Instr* propertyDescriptor(const Process& process) noexcept;
/// With approximateTwoState (--state=2) no input changes from x at time 0,
/// so an always @* also starts at step 7 (SCHEDULER_SPEC 6.1). One with an
/// empty sensitivity never starts (UNSPECIFIED_BEHAVIOR A3).
ProcessPolicy processPolicy(const Design& design, const Process& process,
                            bool approximateTwoState = false);
/// Continuous drivers and active procedural overrides track input changes
/// during execution; other procedures re-arm after executing their body.
inline bool sensitiveDuringExecution(ProcessKind kind, bool holding) {
    return kind == ProcessKind::Cont || (kind == ProcessKind::Override && holding);
}
/// Formal storage and copy-out policy (SIR_SPEC 7.4). Arrays passed by ref
/// use the referenced storage; an output is copied back only on normal return.
/// For a verified scalar function whose only work copies ordinary locals,
/// return the input returned without conversion. Callers retain resource limits
/// and any observable initialization of its automatic storage.
/// Only callers that emit every unconditional probe at the call site can
/// use this shortcut for an instrumented body.
std::optional<std::uint32_t> returnedScalarInput(const Subroutine&, bool emitsProbes = false);
bool isArrayParam(const Subroutine&, const Param&, const Design&);
inline bool isRefParam(const Param& param) noexcept {
    return param.dir == Direction::Ref || param.dir == Direction::ConstRef;
}
inline bool copiesOutput(const Param& param) noexcept {
    return param.dir == Direction::Output || param.dir == Direction::Inout;
}
}  // namespace kirimasim::sir
