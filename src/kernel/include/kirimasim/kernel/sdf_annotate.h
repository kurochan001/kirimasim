// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// SDF back-annotation (P6 M6, SYSTEM_TASKS.md 16, docs/notes/p6-sdf-proposal.md
// sections 2 to 10): the one annotator of a file that sdf::read gave, over a
// model of the design that the tier running $sdf_annotate makes from SIR.
// It writes through the scheduler's writes that VPI uses too.
//
// This header is part of the kernel's public interface and must stay
// compilable as C++20.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kirimasim/kernel/sdf.h"
#include "kirimasim/kernel/timing_check.h"

namespace kirimasim::kernel {
class Scheduler;
}

namespace kirimasim::kernel::sdf {

/// The member of each triple that the run uses (mtm_spec, 32.9).
enum class Member : std::uint8_t { Minimum, Typical, Maximum };
/// scale_type (32.9): each member by its own factor, or one member as the
/// base of all three.
enum class ScaleType : std::uint8_t { FromMtm, FromMinimum, FromTypical, FromMaximum };

struct Options {
    Member member = Member::Typical;
    std::array<double, 3> scale{1.0, 1.0, 1.0};
    ScaleType scaleType = ScaleType::FromMtm;
};

/// Read $sdf_annotate's mtm_spec, scale_factors and scale_type (section 2):
/// empty strings take the defaults, `TOOL_CONTROL` takes `tool`, the member
/// that --mintypmax chooses. Gives the text of the error for a malformed one.
std::optional<std::string> readOptions(std::string_view mtm, std::string_view factors,
                                       std::string_view type, Member tool, Options& out);

/// An instance of a module, as SIR's instance table has it.
struct DesignInstance {
    std::string name;        ///< Hierarchical, with slang's escapes (`top.\e[1] `).
    std::string definition;  ///< The module's name.
    std::uint32_t parent = UINT32_MAX;
    int precision = -9;  ///< The module's time precision, as a power of ten.
};

/// A terminal of a path declaration: the declaration's name in its module,
/// and the declared indices of its most and least significant bits.
struct DesignTerminal {
    std::string name;
    std::int64_t msb = 0, lsb = 0;
    bool select = false;  ///< Written with a bit or part select.
};

/// A node of a condition as the module writes it (SIR's ConditionNode).
struct DesignNode {
    NodeKind kind = NodeKind::Signal;
    Operator op = Operator::None;
    std::uint32_t operands = 0;
    std::string name;
    enum class Select : std::uint8_t { Whole, Bit, Part } select = Select::Whole;
    std::int64_t msb = 0, lsb = 0;
    std::uint64_t value = 0;
    bool known = true;
};

enum class PathEdge : std::uint8_t { Any, Pos, Neg, Both };
enum class PathEnable : std::uint8_t { Always, Condition, IfNone };

/// One kernel row of a path declaration: a pair of bits, by their declared
/// indices in the declaration's terminals `input` and `output`.
struct DesignPathRow {
    std::uint32_t order = 0;  ///< The row's order in configureModulePaths.
    std::uint32_t input = 0, output = 0;
    std::int64_t source = 0, destination = 0;
};

struct DesignPath {
    std::uint32_t instance = 0;
    std::vector<DesignTerminal> inputs, outputs;
    PathEdge edge = PathEdge::Any;
    PathEnable enable = PathEnable::Always;
    /// The condition, in prefix order; empty with Condition when the module
    /// writes one that SDF's syntax cannot (it matches no COND).
    std::vector<DesignNode> condition;
    std::vector<DesignPathRow> rows;
};

/// A timing check of an instance (section 7): its kind, terminals, edges
/// (kTimingEdge01 and the others) and conditions as written, and its place
/// in configureTimingChecks.
struct DesignCheck {
    std::uint32_t instance = 0;
    std::uint32_t order = 0;
    TimingCheckKind kind = TimingCheckKind::Setup;
    DesignTerminal reference;
    std::optional<DesignTerminal> data;  ///< None for `$width` and `$period`.
    std::uint8_t referenceEdges = 0, dataEdges = 0;
    /// The `&&&` conditions of the events, and the timestamp and timecheck
    /// conditions of `$setuphold` and `$recrem`, in prefix order; empty
    /// when not written.
    std::vector<DesignNode> referenceCondition, dataCondition;
    std::vector<DesignNode> timestampCondition, timecheckCondition;
    bool referenceConditioned = false, dataConditioned = false;
    bool timestampConditioned = false, timecheckConditioned = false;
    /// The events as reports name them, for the log.
    std::string referenceText, dataText;
};

/// An output or inout port that a gate drives (SIR's GateDrive), with its
/// bits by their declared indices.
struct DesignDrive {
    std::uint32_t instance = 0;
    std::string port;
    std::int64_t msb = 0, lsb = 0;
};

/// A gate whose delays a table holds (P6 M6 step 3), in the order of
/// Scheduler::configureGateDelays.
struct DesignGate {
    std::string name;  ///< Hierarchical, as instances' names; empty without one.
    std::string primitive;
    std::uint32_t instance = 0;  ///< The module instance that holds it.
    std::vector<DesignDrive> drives;
};

/// How a name meets a bit of an interconnect net (SIR's InterconnectName):
/// a net of the instance, or a port of it.
enum class NetName : std::uint8_t { Net, Input, Output, InOut };
struct DesignNetName {
    std::uint32_t instance = 0;
    std::string name;
    std::int64_t index = 0;  ///< The bit's declared index.
    NetName kind = NetName::Net;
};
/// A bit of a net that load points are on (P6 M6 step 4), with its names
/// and the number of its sources (32.4.4; SIR's InterconnectNet).
struct DesignNet {
    std::vector<DesignNetName> names;
    std::uint32_t sources = 0;
};
/// What a load point's row publishes (SIR's LoadPoint::source).
inline constexpr std::uint32_t kLoadWhole = UINT32_MAX;
inline constexpr std::uint32_t kLoadRest = UINT32_MAX - 1;
/// A load point's row (P6 M6 steps 4 and 5): a bit of an input port, by
/// its declared index, publishing its net's whole value (kLoadWhole), the
/// drivers behind the source port that the net's name `source` names, or
/// the drivers behind none (kLoadRest), in the order of
/// Scheduler::configureLoadPoints.
struct DesignLoad {
    std::uint32_t instance = 0;
    std::string port;
    std::int64_t index = 0;
    std::uint32_t net = 0;
    std::uint32_t source = kLoadWhole;
};

struct Design {
    std::vector<DesignInstance> instances;
    std::vector<DesignPath> paths;
    std::vector<DesignCheck> checks;
    std::vector<DesignGate> gates;
    std::vector<DesignNet> nets;
    std::vector<DesignLoad> loads;
    int precision = -9;  ///< The global precision: the unit of ticks.
    /// --pulse-reject and --pulse-error, the limits of a delay given alone.
    std::uint64_t pulseReject = 100, pulseError = 100;
};

/// Whether the row of a load point publishes what reaches it from the port
/// that name `name` of its net is (32.4.4). A row for the whole value does.
/// Of the rows apart, a port beside the load or below it has those of the
/// sources at it or inside it, whose drivers lie behind it; one around the
/// load those of the sources outside it, and the one for the drivers behind
/// no source port, which reach the load from above it.
bool publishes(const Design& design, std::uint32_t load, std::uint32_t name);

/// A warning or the error, at a place in the SDF file.
struct Message {
    Position at;
    std::string text;
};

struct Result {
    /// The error that stopped the call; nothing was annotated (section 3).
    std::optional<Message> error;
    std::vector<Message> warnings;  ///< In the order they arose.
    /// The lines of the log file after the file's name (section 10): each
    /// value annotated and each warning, in order.
    std::vector<std::string> log;
};

/// Annotate `file` below the instance `scope` (section 4 on). Never throws:
/// running out of memory is an error, possibly after some items took effect.
Result annotate(const Design& design, std::uint32_t scope, const File& file, const Options& options,
                Scheduler& scheduler) noexcept;

}  // namespace kirimasim::kernel::sdf
