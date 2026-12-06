// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// SDF files (IEEE 1497-2001) as $sdf_annotate reads them (P6 M6,
// SYSTEM_TASKS.md 16, docs/notes/p6-sdf-proposal.md section 3): the one
// reader of the file, which checks the syntax of Annex A and the rules on
// the file itself before anything is annotated.
//
// This header is part of the kernel's public interface and must stay
// compilable as C++20.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace kirimasim::kernel::sdf {

/// A place in the file: line and column, both from 1 (columns count bytes).
struct Position {
    std::uint32_t line = 0;
    std::uint32_t column = 0;
};

/// A value, rvalue or triple (1497 3.2.9, A.1.4): its minimum, typical and
/// maximum members, each absent when not written. A single number gives all
/// three; empty parentheses give none.
struct Value {
    std::array<std::optional<double>, 3> members{};
    bool triple = false;  ///< Written as a triple.
    Position at;
    bool empty() const noexcept { return !members[0] && !members[1] && !members[2]; }
};

/// A delval (1497 5.4.1): a delay, and the reject and error limits that one,
/// two or three rvalues give.
struct DelayValue {
    Value delay, reject, error;
    std::uint8_t count = 1;  ///< The rvalues written: 1, 2 or 3.
};

/// An edge identifier (A.1.3).
enum class Edge : std::uint8_t { None, Posedge, Negedge, E01, E10, E0z, Ez1, E1z, Ez0 };

/// A port or net (A.1.3): the instances below the cell's region, the name,
/// and the bits, [msb] or [msb:lsb]. Names are kept without their escapes.
struct Port {
    std::vector<std::string> path;
    std::string name;
    std::optional<std::int64_t> msb, lsb;
    Position at;
};

struct PortSpec {
    Port port;
    Edge edge = Edge::None;
};

/// Operators of conditions (A.1.9). A unary and a binary operator of the
/// same spelling share a value; `^~` and `~^` are one operator.
enum class Operator : std::uint8_t {
    None,
    Plus,
    Minus,
    LogicalNot,
    BitNot,
    And,  ///< Reduction or bit-wise.
    Nand,
    Or,  ///< Reduction or bit-wise.
    Nor,
    Xor,  ///< Reduction or bit-wise.
    Xnor,
    Multiply,
    Divide,
    Modulo,
    ShiftLeft,
    ShiftRight,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    Equal,
    NotEqual,
    CaseEqual,
    CaseNotEqual,
    LogicalAnd,
    LogicalOr,
};

/// A node of a condition's tree, in prefix order: a node is followed by its
/// `operands` operand trees.
enum class NodeKind : std::uint8_t {
    Signal,
    Constant,
    Unary,
    Binary,
    Conditional,
    Concat,
    Replicate
};
struct Node {
    NodeKind kind = NodeKind::Signal;
    Operator op = Operator::None;
    std::uint32_t operands = 0;
    Port signal;              ///< Signal.
    std::uint64_t value = 0;  ///< Constant: 0 or 1.
    /// A Signal spelled `b0`, `B0`, `b1` or `B1`, which A.1.8 also makes a
    /// constant of `value`: it names a signal of the cell when the cell has
    /// one of that name, and is the constant otherwise.
    bool constantName = false;
};
using Expression = std::vector<Node>;

/// A condition with its optional symbolic name (1497 5.4.8), which
/// kirimasim reads and does not use.
struct Condition {
    Expression expression;
    Position at;
};

enum class DelayKind : std::uint8_t {
    IoPath,
    Port,
    Interconnect,
    NetDelay,
    Device,
    PathPulse,
    PathPulsePercent,
};
enum class PathCondition : std::uint8_t { None, Cond, CondElse };

/// One del_def, PATHPULSE or PATHPULSEPERCENT (1497 5.4).
struct Delay {
    DelayKind kind = DelayKind::IoPath;
    bool increment = false;  ///< Inside INCREMENT; PATHPULSE has neither.
    PathCondition condition = PathCondition::None;
    Condition cond;  ///< COND.
    /// IOPATH's input, INTERCONNECT's source, PATHPULSE's input.
    PortSpec from;
    /// IOPATH's output, INTERCONNECT's load, PORT's, NETDELAY's and
    /// DEVICE's port or net, PATHPULSE's output.
    Port to;
    bool ports = true;               ///< False for DEVICE and PATHPULSE without ports.
    bool retain = false;             ///< IOPATH had RETAIN.
    std::vector<DelayValue> values;  ///< delval_list, as written.
    std::array<Value, 2> pulse{};    ///< PATHPULSE: one or two values.
    std::uint8_t pulseCount = 0;
    Position at;
};

enum class CheckKind : std::uint8_t {
    Setup,
    Hold,
    SetupHold,
    Recovery,
    Removal,
    RecRem,
    Skew,
    BidirectSkew,
    Width,
    Period,
    NoChange,
};

/// A port_tchk (1497 5.5.1): a port with its edge and its condition.
struct CheckPort {
    PortSpec spec;
    std::optional<Condition> cond;
};

/// One tchk_def (1497 5.5).
struct Check {
    CheckKind kind = CheckKind::Setup;
    CheckPort first;
    std::optional<CheckPort> second;  ///< None for WIDTH and PERIOD.
    std::array<Value, 2> limits{};
    std::uint8_t count = 1;
    std::optional<Condition> scond, ccond;
    Position at;
};

/// One lbl_def (1497 5.6), read and not annotated.
struct Label {
    bool increment = false;
    std::string name;
    Position at;
};

using Item = std::variant<Delay, Check, Label>;

enum class InstanceForm : std::uint8_t { Path, Region, All };

struct Cell {
    std::string type;
    InstanceForm form = InstanceForm::Path;
    std::vector<std::string> instance;
    std::vector<Item> items;  ///< In file order.
    Position at, instanceAt;
};

struct File {
    std::string version;  ///< "1.0", "2.0", "2.1", "3.0" or "4.0".
    char divider = '.';
    /// The unit of every value: 10^timescale seconds (1 ns by default).
    int timescale = -9;
    std::vector<Cell> cells;
};

/// The file, or the first error: its place and its text.
struct ReadResult {
    std::optional<File> file;
    Position at;
    std::string error;
};

/// Read an SDF file. Never throws: running out of memory is an error too.
ReadResult read(std::string_view text) noexcept;

}  // namespace kirimasim::kernel::sdf
