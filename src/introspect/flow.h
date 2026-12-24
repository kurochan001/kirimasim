// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "kirimasim/sir/design.h"

namespace kirimasim::introspect {

/// One place that a process writes, and what its value depends on.
struct FlowOutput {
    struct Constant {
        sir::ConstId id;
        std::uint32_t lsb = 0, width = 0;  ///< A width of 0 is all of it.
    };
    /// Bits that are those of a constant or, without one, of `source`.
    struct Copy {
        sir::SlotRange target, source;
        std::optional<Constant> constant;
    };
    sir::SlotRange target;
    std::vector<sir::SlotRange> reads;  ///< In the order of slots and ranges, each once.
    std::optional<Constant> constant;
    std::vector<Copy> copies;  ///< All of the value, if it only passes bits on.
    bool held = false;         ///< A path through the process leaves the target as it was.
    sir::SourceLoc loc;
};

struct Flow {
    std::vector<FlowOutput> outputs;
    /// What the event list of the process waits for: its signals and what
    /// their expressions and `iff` conditions read. Without an edge in the
    /// list, only signals that the process does not read.
    std::vector<sir::SlotRange> events;
    /// The process uses class objects, whose fields and virtual methods are
    /// not followed. Reads can be missing.
    bool incomplete = false;
};

/// The values that a process writes, from the reads to the last write, also
/// through the functions and tasks it calls. A process with a loop, a wait or
/// a construct that is not followed gives every place it writes all that it
/// reads. The variables of a block and of a static function or task only appear
/// when something can read what an earlier run or call left there.
class FlowAnalysis {
public:
    /// `local` tells for each slot whether a block of a procedure declares it.
    FlowAnalysis(const sir::Design& design, const std::vector<bool>& local);
    ~FlowAnalysis();
    Flow operator()(const sir::Process& process) const;
    /// What functions read, such as the conditions of an event.
    std::vector<sir::SlotRange> reads(const std::vector<sir::SubroutineId>& routines) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};

bool overlap(const sir::SlotRange& a, const sir::SlotRange& b);
/// The smallest range of a slot that holds both.
sir::SlotRange joined(const sir::SlotRange& a, const sir::SlotRange& b, const sir::Slot& slot);

}  // namespace kirimasim::introspect
