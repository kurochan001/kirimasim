// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The SIR of one design: slot table, name table, instances, type table,
// constants, subroutines and processes (SIR_SPEC.md sections 2 to 8).
//
// The structures are plain data. The front end builds them; the verifier
// (verify.h) checks them; the text writer (text.h) prints them. Results of
// analysis are not part of the SIR (SIR_SPEC.md 1).

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "kirimasim/sir/id.h"
#include "kirimasim/sir/timescale.h"
#include "kirimasim/sir/types.h"

namespace kirimasim::sir {

struct SlotTag;
using SlotId = Id<SlotTag>;
struct InstanceTag;
using InstanceId = Id<InstanceTag>;
struct PatternTag;
using PatternId = Id<PatternTag>;
struct NbaLayoutTag;
using NbaLayoutId = Id<NbaLayoutTag>;
struct NbaValueTag;
using NbaValueId = Id<NbaValueTag>;
struct ConstTag;
using ConstId = Id<ConstTag>;
struct TempTag;
using TempId = Id<TempTag>;
struct BlockTag;
using BlockId = Id<BlockTag>;
struct FrameVarTag;
using FrameVarId = Id<FrameVarTag>;
struct ActivationScopeTag;
using ActivationScopeId = Id<ActivationScopeTag>;
struct SubroutineTag;
using SubroutineId = Id<SubroutineTag>;
struct ProcessTag;
using ProcessId = Id<ProcessTag>;
struct StrengthOriginTag;
using StrengthOriginId = Id<StrengthOriginTag>;
struct StrengthEdgeTag;
using StrengthEdgeId = Id<StrengthEdgeTag>;
struct VirtualSlotTag;
using VirtualSlotId = Id<VirtualSlotTag>;
struct ConstraintExprTag;
using ConstraintExprId = Id<ConstraintExprTag>;
struct ConstraintSetTag;
using ConstraintSetId = Id<ConstraintSetTag>;
struct ClassFieldId {
    ClassId declaring;
    std::uint32_t index = 0;
    friend bool operator==(ClassFieldId, ClassFieldId) = default;
};

/// Every body starts at its block 0, as the text form numbers them (bb0).
inline constexpr BlockId kEntryBlock{0};

/// Position in the source. Line and column start at 1; 0 means "missing".
struct SourceLoc {
    std::uint32_t file = 0;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
};

/// Storage domain of a slot (SIR_SPEC.md 3.2). It follows from the declared
/// type alone; see domainOf().
enum class Domain : std::uint8_t { Two, Four, Real, Handle };

/// What a slot holds: a variable or a net of a given kind (SIR_SPEC.md 3.1).
enum class SlotKind : std::uint8_t {
    Var,
    Wire,
    Tri,
    Wand,
    Triand,
    Wor,
    Trior,
    Tri0,
    Tri1,
    Supply0,
    Supply1,
    Uwire,
    Trireg,   ///< P6 M5: holds charge (VALUE_SEMANTICS.md 5.7).
    Nettype,  ///< A net of a user-defined nettype, of any value type (SIR_SPEC.md 3.6).
};

/// Slot flags (SIR_SPEC.md 3.1).
enum SlotFlag : std::uint32_t {
    kObservable = 1U << 0,
    kForceTarget = 1U << 1,
    kMultiDriver = 1U << 2,
    kNeedsStrength = 1U << 3,
};

/// One dimension of a fixed-size unpacked array, as declared ([left:right]).
struct ArrayDim {
    std::int64_t left = 0;
    std::int64_t right = 0;
    bool operator==(const ArrayDim&) const = default;
};

/// A row of the slot table. A fixed-size unpacked array is one slot whose
/// `type` is the element's value type; its elements lie one after another
/// inside the slot, the rightmost dimension changing fastest (SIR_SPEC.md
/// 4.2).
struct Slot {
    std::string name;  ///< Hierarchical name; for diagnostics and the text only.
    Type type;         ///< Value type (of one element, for an array).
    SlotKind kind = SlotKind::Var;
    std::vector<ArrayDim> dims;
    std::uint32_t flags = 0;
    InstanceId instance{0};
    SubroutineId subroutine = kNone;  ///< Owning static subroutine, if any.
    TypeId declType = kNone;          ///< Type table row, when the value type is not enough.
    std::uint32_t offset = 0;         ///< Word offset inside the domain (assigned later).
    /// A driver slot: the net it drives, and the driver's strengths for 1
    /// and for 0, from 0 (highz) to 7 (supply) (SIR_SPEC.md 3.5,
    /// VALUE_SEMANTICS.md 5.3).
    SlotId driverOf = kNone;
    std::uint8_t strength1 = 6;
    std::uint8_t strength0 = 6;
    /// A whole-net alias view: own declared bounds, same physical elements
    /// in declaration order. The target is an earlier non-view net slot.
    SlotId viewOf = kNone;
    /// Compact array driver: private ordinal -> physical net ordinal.
    /// Empty for scalar drivers and ordinary slots.
    std::vector<std::uint32_t> driverElements;
    /// Eligible source variable storage with no declared initializer.
    /// Emitted only when nonstandard initialization is requested.
    bool defaultInit = false;
    /// A `trireg` net (P6 M5, VALUE_SEMANTICS.md 5.7): its charge strength
    /// on the scale of 5.2 (small 1, medium 2, large 4), and its decay time
    /// in global ticks, absent for a net that holds its charge forever.
    /// Zero and absent for every other slot.
    std::uint8_t charge = 0;
    std::optional<std::uint64_t> decay;
};

/// A row of the name table: a hierarchical name and the slot it denotes.
/// Folded ports keep both names as aliases of one slot (SIR_SPEC.md 3.5).
struct NameEntry {
    std::string path;
    SlotId slot{0};
};

/// What a row of the instance table is: an instance, or a package or a
/// compilation unit with variables or static subroutines (SIR_SPEC.md 2).
enum class InstanceKind : std::uint8_t { Module, Package, Unit, Program, Checker };
/// Whether the processes of such an instance belong to the reactive region set:
/// those of a program (24.3.1) and of a checker (17.7.3).
constexpr bool isReactive(InstanceKind kind) {
    return kind == InstanceKind::Program || kind == InstanceKind::Checker;
}
/// Whether it stands in the hierarchy, with a path of its own.
constexpr bool inHierarchy(InstanceKind kind) {
    return kind == InstanceKind::Module || isReactive(kind);
}

/// A row of the instance table.
struct Instance {
    std::string scopeName;   ///< Hierarchical name of the instance; a package's name, or $unit.
    std::string definition;  ///< Module name (with parameter values, if any).
    InstanceId parent = kNone;
    InstanceKind kind = InstanceKind::Module;
};

/// Kinds of type-table rows (SIR_SPEC.md 4.3).
enum class TypeEntryKind : std::uint8_t {
    Enum,
    PackedStruct,
    PackedUnion,
    UnpackedStruct,
    Array,
    Udp,  ///< The table of a user-defined primitive (VALUE_SEMANTICS.md 5.9).
    DynArray,
    Queue,
    Assoc,
};

/// A row of a UDP table, in slang's form: one symbol per input, an edge
/// written "(vw)" or as r, f, p, n or *; the state symbol (0 for a
/// combinational UDP); the output symbol, '-' for no change (table 29-1).
struct UdpRow {
    std::string inputs;
    char state = 0;
    char output = 'x';
};

/// An item of an enum: its name and value (a constant of the base type).
struct EnumItem {
    std::string name;
    ConstId value{0};
};

/// A field of a packed struct or union, or a member of an unpacked struct.
/// Packed fields have a bit position and width; unpacked members do not.
struct Field {
    std::string name;
    std::uint32_t lsb = 0;
    std::uint32_t width = 0;
    TypeId type = kNone;  ///< Type table row of the field, if it needs one.
};

/// Fixed unpacked row stored by value in one container cell (SIR_SPEC 5.8).
struct FixedRow {
    std::int32_t left = 0;
    std::int32_t right = 0;
    Type leaf;
    /// The dimensions of an element that has more than one. The range above
    /// then counts its leaves from 0.
    std::vector<ArrayDim> dims;
    friend bool operator==(const FixedRow&, const FixedRow&) = default;
};

/// A row of the type table (SIR_SPEC.md 4.3).
struct TypeEntry {
    TypeEntryKind kind = TypeEntryKind::Enum;
    std::string name;
    Type value;                   ///< Enum: base type. Packed: the whole vector.
    std::vector<EnumItem> items;  ///< Enum items in declaration order.
    std::vector<Field> fields;    ///< Packed fields or unpacked members.
    TypeId element = kNone;       ///< Array: the element's row, if it needs one.
    std::vector<ArrayDim> dims;   ///< Array: the dimensions.
    /// Udp: the number of inputs, whether it is sequential, its rows, and
    /// the initial state of a sequential one ('0', '1' or 'x').
    std::uint32_t inputs = 0;
    bool sequential = false;
    std::vector<UdpRow> rows;
    char initial = 'x';
    /// Container rows: value is the element type. Queue capacity, 0 for
    /// unbounded; dynamic arrays always use 0 (SIR_SPEC.md 4.2.1).
    std::uint64_t maxElements = 0;
    /// Dynamic arrays: the number of elements that every value of the type has, 0 where each
    /// has its own. It is the element of another container that is a fixed-size array, and
    /// its null value stands for that many default elements (SIR_SPEC.md 5.8).
    std::uint64_t fixedSize = 0;
    std::optional<FixedRow> fixedRow;
    PatternId keyLayout = kNone;
    std::vector<Type> keyParts;
    /// Container rows whose element is not a container: the constant that a new or missing
    /// element takes instead of its type's default, or none (SIR_SPEC.md 4.2, 4.3).
    ConstId elementDefault = kNone;
    // An associative declaration's default also suppresses the warning on a
    // valid missing key, even when the default equals the type's own (7.8.6).
    bool userDefault = false;
};

/// A constant: an integral value of any width (four-state if the type is),
/// a real, or a string. For integral constants, words hold 64 bits each,
/// least significant first, and bWords holds the b half of the (a, b)
/// encoding (kernel/w4.h) of a four-state constant, or is empty. Bits above
/// the width are 0. A real is the IEEE 754 bit pattern in aWords[0] (32 bits
/// for shortreal). A string constant keeps its bytes in `bytes`.
struct Constant {
    Type type;
    std::vector<std::uint64_t> aWords;
    std::vector<std::uint64_t> bWords;
    std::string bytes;
};

/// Formatting metadata selected by front (SYSTEM_TASKS 3.9). These are
/// presentation layouts, independent of the storage/type table.
struct PatternMember {
    std::string name;
    PatternId layout = kNone;  ///< None for a void member of a tagged union.
    bool escaped = false;
    std::uint32_t lsb = 0;  ///< Used only by packed record/union layouts.
};
struct PatternEnumerator {
    std::string name;
    ConstId value = kNone;
    bool escaped = false;
};
struct PatternLayout {
    enum class Kind {
        Integral,
        Real,
        String,
        Enumeration,
        Record,
        PackedRecord,
        Array,
        Union,
        PackedUnion,
        TaggedUnion,
        Container,
        Handle,  ///< A class handle: `<class name>@<ordinal>` or null (SIR_SPEC.md 5.9).
        /// A tagged union of which the tag says the member at run time: an
        /// unpacked one, its tag and every member, and a packed one, one
        /// vector with the tag in its upper bits (SIR_SPEC.md 5.9).
        Tagged,
        PackedTagged,
        /// A union that is neither packed nor tagged: one vector, of which
        /// the first member is shown (SIR_SPEC.md 4.5, 5.9).
        Overlay
    };
    Kind kind = Kind::Integral;
    Type value;
    std::vector<PatternEnumerator> enumerators;
    std::vector<PatternMember> members;
    PatternId element = kNone;
    std::uint64_t count = 0;  ///< Fixed-array count; containers use runtime size.
    std::string tag;
    bool tagEscaped = false;
};

/// Instruction opcodes (SIR_SPEC.md 5.2, 5.3 and 7.2).
enum class Op : std::uint8_t {
#define KIRIMASIM_SIR_OP(name, text, result, flow, operands, writeTarget, postponed) name,
#include "kirimasim/sir/ops.def"
#undef KIRIMASIM_SIR_OP
};

/// Whether a constant as operand k of a comparison says what to look for, so
/// that it keeps its x and z in approximate two-state execution (SIR_SPEC 5.2):
/// the mask on the right of a wildcard match, and either side of === and !==.
/// The control bits of $countbits are the same. Any other constant is data.
constexpr bool seeksConstant(Op op, std::size_t k) {
    if (op == Op::MatchMask || op == Op::Weq || op == Op::Wne) return k == 1;
    return (op == Op::Ceq || op == Op::Cne) && k < 2;
}

/// Edge of an event-control item.
enum class Edge : std::uint8_t { Any, Pos, Neg, Both };

/// An instruction operand.
///
/// A Block operand is followed by its `count` arguments. A Slot operand
/// covers bits [lsb, lsb + width) (width 0: all bits) of elements
/// [firstElem, firstElem + numElems) (numElems 0: all elements). A target
/// of a bit-write instruction may bound its parent with lsb/width; the
/// position is then relative to that range. Frame operands of bit writes
/// use the same parent-range fields (SIR_SPEC.md 5.3).
/// An item of wait.event is a Slot operand or the Subroutine operand of a watch,
/// either with its edge, and may be followed by the Subroutine operand of
/// a guard, its iff.
struct Operand {
    enum class Kind : std::uint8_t {
        Temp,
        Const,
        Slot,
        Block,
        Text,
        Frame,
        Subroutine,
        Process,
        Pattern,         ///< A formatting layout (!pN).
        NbaLayout,       ///< An event-NBA binding layout (!nN).
        Type,            ///< A row of the type table (!N).
        Scope,           ///< A named block that disable reaches (#N; SIR_SPEC.md 7.2).
        StrengthOrigin,  ///< A static physical output (!dN); never a language value.
        StrengthEdge,    ///< A static passive edge (!eN); never a language value.
        Class,           ///< A class descriptor (!cN).
        ClassField,      ///< A declaring class and its own field (!cN.fieldK).
        VirtualSlot,     ///< A design-wide virtual method signature (!vN).
        ConstraintSet,   ///< A constraint set (!kN; SIR_SPEC.md 5.11).
        Name,  ///< A hierarchical name of the design, in `text` (name "..."; SIR_SPEC.md 2).
    };
    Kind kind = Kind::Temp;
    Edge edge = Edge::Any;  ///< An item of wait.event: the edge to wait for.
    std::uint32_t id = 0;   ///< TempId, ConstId, SlotId, BlockId, FrameVarId, ...
    std::uint32_t lsb = 0;
    std::uint32_t width = 0;
    std::uint32_t firstElem = 0;
    std::uint32_t numElems = 0;
    std::uint32_t count = 0;   ///< Block: number of arguments that follow.
    std::uint32_t member = 0;  ///< ClassField: declaration-order field number.
    std::string text;          ///< Text: system task or method name, or a word.

    /// The row `id` names, as the kind of row it is; the verifier checks
    /// that `kind` agrees.
    [[nodiscard]] BlockId asBlock() const { return BlockId{id}; }
    [[nodiscard]] SubroutineId asSubroutine() const { return SubroutineId{id}; }
    [[nodiscard]] ProcessId asProcess() const { return ProcessId{id}; }
    [[nodiscard]] TempId asTemp() const { return TempId{id}; }
    [[nodiscard]] ConstId asConst() const { return ConstId{id}; }
    [[nodiscard]] TypeId asType() const { return TypeId{id}; }
    [[nodiscard]] FrameVarId asFrame() const { return FrameVarId{id}; }
    [[nodiscard]] SlotId asSlot() const { return SlotId{id}; }

    static Operand of(Kind k, std::uint32_t id) {
        Operand o;
        o.kind = k;
        o.id = id;
        return o;
    }
    static Operand temp(TempId t) { return of(Kind::Temp, t.index()); }
    static Operand constant(ConstId c) { return of(Kind::Const, c.index()); }
    static Operand slot(SlotId s, std::uint32_t lsb = 0, std::uint32_t width = 0) {
        Operand o = of(Kind::Slot, s.index());
        o.lsb = lsb;
        o.width = width;
        return o;
    }
    static Operand event(SlotId s, Edge e) {
        Operand o = of(Kind::Slot, s.index());
        o.edge = e;
        return o;
    }
    static Operand block(BlockId b, std::uint32_t args = 0) {
        Operand o = of(Kind::Block, b.index());
        o.count = args;
        return o;
    }
    static Operand frame(FrameVarId f) { return of(Kind::Frame, f.index()); }
    static Operand subroutine(SubroutineId s) { return of(Kind::Subroutine, s.index()); }
    static Operand process(ProcessId p) { return of(Kind::Process, p.index()); }
    static Operand pattern(PatternId p) { return of(Kind::Pattern, p.index()); }
    static Operand nbaLayout(NbaLayoutId n) { return of(Kind::NbaLayout, n.index()); }
    static Operand typeRow(TypeId t) { return of(Kind::Type, t.index()); }
    /// A hierarchical name of the design that the front writes: the scope
    /// of a task's message or of `%m`. The root of the names may be renamed
    /// (renameRoot); user text is never a Name.
    static Operand name(std::string path) {
        Operand o = of(Kind::Name, 0);
        o.text = std::move(path);
        return o;
    }
    /// Whether this operand can stand where a name does: a name, or a text
    /// as in SIR saved before names (SIR_SPEC.md 5.14).
    [[nodiscard]] bool namesScope() const { return kind == Kind::Name || kind == Kind::Text; }
    static Operand scope(std::uint32_t n) { return of(Kind::Scope, n); }
    static Operand activation(ActivationScopeId s) { return of(Kind::Scope, s.index()); }
    static Operand strengthOrigin(StrengthOriginId id) {
        return of(Kind::StrengthOrigin, id.index());
    }
    static Operand strengthEdge(StrengthEdgeId id) { return of(Kind::StrengthEdge, id.index()); }
    static Operand classRow(ClassId id) { return of(Kind::Class, id.index()); }
    static Operand classField(ClassFieldId id) {
        auto o = of(Kind::ClassField, id.declaring.index());
        o.member = id.index;
        return o;
    }
    static Operand virtualSlot(VirtualSlotId id) { return of(Kind::VirtualSlot, id.index()); }
    static Operand constraintSet(ConstraintSetId id) { return of(Kind::ConstraintSet, id.index()); }
    static Operand str(std::string s) {
        Operand o = of(Kind::Text, 0);
        o.text = std::move(s);
        return o;
    }
};

// Operand also travels in each recursive lowering result. Keep the two
// byte-sized tags together, leaving room for field IDs in the same prefix.
static_assert(sizeof(Operand) <= sizeof(std::string) + 8 * sizeof(std::uint32_t));

enum class ErrorOrigin : std::uint8_t { Unknown, Explicit, DefaultAssertion };

/// One instruction. `result` is kNone for instructions without a value.
struct Instr {
    Op op = Op::Ret;
    Type type;  ///< Result type (void when there is no result).
    TempId result = kNone;
    std::vector<Operand> operands;
    SourceLoc loc;
    ErrorOrigin errorOrigin = ErrorOrigin::Unknown;
};

/// A typed parameter of a basic block (SIR_SPEC.md 5.1).
struct BlockParam {
    TempId temp{0};
    Type type;
};

/// A basic block: instructions ending with exactly one terminator. Values
/// that meet at the block arrive as its parameters.
struct BasicBlock {
    std::vector<BlockParam> params;
    std::vector<Instr> instrs;
};

/// The logical home of a frame row, independent of a physical frame ABI.
enum class FrameHome : std::uint8_t { Ordinary, Scoped, Capture };

/// A row of a frame-variable table (SIR_SPEC.md 7.4). A fixed-size
/// unpacked array has the dimensions and `type` is its element's. A ref
/// argument has type ref, and the value type (`target`) and dimensions of
/// what it refers to (SIR_SPEC.md 8).
struct FrameVar {
    std::string name;  ///< Declared name, or empty for a value the front end keeps.
    Type type;
    TypeId declType = kNone;
    std::vector<ArrayDim> dims;
    Type target;
    FrameHome home = FrameHome::Ordinary;
    ActivationScopeId activationScope = kNone;
    FrameVarId captureSource = kNone;  ///< Row in the immediate fork parent's frame.
    bool readonly = false;             ///< Binding access rights, not value snapshots.
    bool refStatic = false;            ///< Qualified borrowed ref to static storage.
    /// Implicit source default of fresh storage, never a copied capture.
    bool defaultInit = false;
};

/// Body-local lexical scope IDs are distinct from design-wide disable IDs.
/// Field order defines the immutable kernel layout, with no physical offsets.
struct ActivationScope {
    ActivationScopeId parent = kNone;
    std::vector<FrameVarId> fields;
};
struct ActivationInfo {
    std::vector<ActivationScope> scopes;
    ActivationScopeId root = kNone;  ///< Entered before parameter copy-in.
    /// Scopes of the immediate fork parent, resolved when it forks.
    std::vector<ActivationScopeId> extents;
    bool inheritCaptures = false;  ///< Forward the parent's inherited lexical extents.
};

/// Process kinds (SIR_SPEC.md 7.1).
enum class ProcessKind : std::uint8_t {
    Cont,
    Comb,
    Latch,
    CombAt,
    Ff,
    FfPlain,
    Initial,
    Final,
    General,
    StaticInit,  ///< The static variable initializers of an instance (SIR_SPEC.md 7.1).
    Override,    ///< A procedural assign or force; runs while it holds a target (5.6, 7.1).
    /// The display of one $strobe or $monitor; runs only in the Postponed
    /// region, from strobe and monitor (SIR_SPEC.md 7.1).
    Postponed,
};

/// A part of a slot: elements [firstElem, firstElem + numElems) (numElems
/// 0: all) and bits [lsb, lsb + width) of each (width 0: all bits).
struct SlotRange {
    SlotId slot{0};
    std::uint32_t firstElem = 0;
    std::uint32_t numElems = 0;
    std::uint32_t lsb = 0;
    std::uint32_t width = 0;

    bool operator==(const SlotRange&) const = default;

    constexpr std::uint64_t endElem(std::uint64_t slotElements) const {
        return std::uint64_t{firstElem} + (numElems == 0 ? slotElements : numElems);
    }
    constexpr std::uint64_t endBit(std::uint32_t slotBits) const {
        return std::uint64_t{lsb} + (width == 0 ? slotBits : width);
    }
};

/// Slot declarations for one data member in instance-table order.
struct InterfaceMember {
    std::string name;
    Type type;
    std::vector<SlotId> slots;
};
struct InterfaceSpecialization {
    std::string definition;
    std::string specialization;
    std::vector<InstanceId> instances;
    std::vector<InterfaceMember> members;
};

/// One additional term of the same sampling clock (9.4.2.1, 16.9.3).
struct SampleEvent {
    SlotRange range;
    Edge edge = Edge::Pos;
    std::vector<SubroutineId> guards;
};

struct SampleClock {
    SlotRange range;
    Edge edge = Edge::Pos;
    SlotId previous = kNone;
    /// The samples of the clock events before `previous`, newest first:
    /// `$past(e, n)` reads `earlier[n - 2]` (16.9.3).
    std::vector<SlotId> earlier;
    /// Event iff followed by the optional third argument of $past.
    std::vector<SubroutineId> guards;
    std::vector<SampleEvent> alternatives;
};

struct SampledInput {
    InstanceId instance{0};
    std::uint32_t sourceDeclaration = kNone;  ///< Name table row of the logical declaration.
    SlotRange source;
    ConstId initial = kNone;
    SlotId current = kNone;
    std::optional<SampleClock> clock;
    /// Nonuniform defaults in declaration order. Empty repeats initial.
    std::vector<ConstId> elementInitials{};
};

struct ClockingInput {
    SlotRange source;
    SlotId target{0};
    /// The input skew in ticks; none for #1step (SCHEDULER_SPEC, "Approved
    /// clocking blocks (2026-12-05)").
    std::optional<std::uint64_t> skew;
    /// For an expression input source is {kNone}, with no coordinates.
    SubroutineId expression = kNone;
};
/// An output or the output half of an inout: the variable a synchronous
/// drive updates (for a net, a private variable that drives it), and the
/// output skew in ticks.
struct ClockingOutput {
    SlotRange target;
    std::uint64_t skew = 0;
    SourceLoc loc;
};
/// Another term of a clocking event (9.4.2.1). The first term is inline
/// in ClockingBlock for compatibility with single-event format 1 files.
struct ClockingEvent {
    SlotRange clock;
    Edge edge = Edge::Any;
    SubroutineId condition = kNone;
};

/// Static clocking: inputs sampled at their skews and published together
/// in Observed, and outputs that synchronous drives (clocking.drive)
/// update in Re-NBA. See the approved clocking-input proposal and the P5.4
/// clocking amendment.
struct ClockingBlock {
    SlotRange clock;
    Edge edge = Edge::Any;
    SlotId event{0};
    InstanceId instance{0};
    std::vector<ClockingInput> inputs;
    std::vector<ClockingOutput> outputs;
    SourceLoc loc;
    /// Optional iff on the first term, evaluated at the source change.
    SubroutineId condition = kNone;
    std::vector<ClockingEvent> alternatives;
};

/// Event-NBA layouts bind typed instruction values by ordinal, not SSA IDs.
/// Value 0 is instruction operand 2; operand 1 is the separately typed count.
/// Callback functions are automatic, nonwaiting functions with
/// no enclosing-frame binding; every invocation gets fresh local storage.
struct NbaSlotEvent {
    SlotRange part{SlotId{kNone}, 0, 0, 0, 0};
    Edge edge = Edge::Any;
    SubroutineId guard = kNone;
};
struct NbaNamedEvent {
    NbaValueId value = kNone;
    SubroutineId guard = kNone;
};
struct NbaWatchEvent {
    SubroutineId watch = kNone;
    Edge edge = Edge::Any;
    SubroutineId guard = kNone;
    /// Values of clocking input indices, in watch parameter order (14.15).
    std::vector<NbaValueId> indices{};
};
using NbaEventItem = std::variant<NbaSlotEvent, NbaNamedEvent, NbaWatchEvent>;
struct NbaSlotTarget {
    SlotRange part{SlotId{kNone}, 0, 0, 0, 0};
    NbaValueId value = kNone;
};
struct NbaElementTarget {
    SlotId slot = kNone;
    std::vector<NbaValueId> indices;
    NbaValueId value = kNone;
};
struct NbaBitsTarget {
    SlotRange parent{SlotId{kNone}, 0, 0, 0, 0};
    std::vector<NbaValueId> indices;
    NbaValueId position = kNone;
    NbaValueId value = kNone;
};
struct NbaRefTarget {
    NbaValueId reference = kNone;
    std::uint32_t leaf = 0;
    Type target;
    NbaValueId value = kNone;
    std::vector<ArrayDim> dims{};
    std::vector<NbaValueId> indices{};
};
struct NbaRefBitsTarget {
    NbaValueId reference = kNone;
    std::uint32_t leaf = 0;
    Type target;
    NbaValueId position = kNone;
    NbaValueId value = kNone;
    std::vector<ArrayDim> dims{};
    std::vector<NbaValueId> indices{};
    std::uint32_t windowLsb = 0;
    std::uint32_t windowWidth = 0;
};
/// A character of a string (SCHEDULER_SPEC.md 13): a string variable or an
/// element of a string array (`slot`), or the string a captured ref names
/// (`reference`, an element of it for a ref to an array). `position` is the
/// character's index and `value` the byte, written into the string held
/// when the update applies.
struct NbaStringCharTarget {
    SlotId slot{kNone};
    NbaValueId reference = kNone;
    std::vector<ArrayDim> dims{};
    std::vector<NbaValueId> indices{};
    NbaValueId position = kNone;
    NbaValueId value = kNone;
};
/// No write: the event that the update triggers, as ->> with an event control
/// does (15.5.1).
struct NbaTriggerTarget {
    NbaValueId value = kNone;
};
using NbaTarget = std::variant<NbaSlotTarget, NbaElementTarget, NbaBitsTarget, NbaRefTarget,
                               NbaRefBitsTarget, NbaStringCharTarget, NbaTriggerTarget>;
struct NbaLayout {
    std::vector<Type> values;
    std::vector<NbaEventItem> events;
    std::vector<NbaTarget> targets;
};

/// Complete published/physical-origin intervals, not a language storage type.
struct StrengthRange {
    std::int8_t lo = 0;
    std::int8_t hi = 0;
    bool operator==(const StrengthRange&) const = default;
};
/// Normalized physical scalar node (approved MOS/switch contract 1/6/7).
/// Every bit/element of a registered physical slot has exactly one row.
struct StrengthNode {
    SlotRange target;                ///< Exactly one element and one bit; no alias target.
    SlotKind kind = SlotKind::Wire;  ///< Effective tie kind, with implicit roots explicit.
    std::uint32_t component = 0;     ///< Dense component IDs, determined by the front end.
    StrengthRange initial;           ///< Published state before initial Active resolution.
    SourceLoc loc;
};
/// Load: a load point's publication (LoadPoint), which the kernel drives,
/// with no owner (P6 M6).
enum class StrengthOriginKind : std::uint8_t { Process, Pull, Supply, Load };
struct StrengthOrigin {
    std::uint32_t node = 0;
    ProcessId owner = kNone;  ///< Static cont process; none for an implicit root or a load.
    StrengthRange initial;
    StrengthOriginKind kind = StrengthOriginKind::Process;
    SourceLoc loc;
};

/// One pair of module-path terminals as written (P6 M1, SIR_SPEC.md 5):
/// source and destination ranges of any width, connected bit by bit from
/// their right ends (`=>`) or every bit with every bit (`*>`). An edge is
/// detected on the source's least significant bit, which is the rightmost
/// bit as written (30.4.3). The drivers inside the cell resolve on the
/// private net `functional`, of the destination's width and bits; the
/// relay `functionalOwner` publishes each of its bits as one origin, and
/// those of the destination bits are `origin` and the ones after it, from
/// the right end. No delay value means at least 2^64 global ticks, checked
/// when selected.
///
/// Pulse control (P6 M2, 30.7, UNSPECIFIED_BEHAVIOR.md O15): the reject and
/// error limits of each transition delay are percentages of it (the
/// options, 100 and 100 by default) or ticks (a PATHPULSE$, scaled and
/// rounded as delays are); `onDetect` and `showCancelled` are the style and
/// the showcancelled setting of the destination's bits, with the options
/// folded in. The rows of one destination bit agree on both flags.
enum class ModulePathEnable : std::uint8_t { Always, Condition, IfNone };
enum class ModulePathConnection : std::uint8_t { Parallel, Full };
enum class ModulePathPulseLimits : std::uint8_t { Percent, Ticks };
struct ModulePath {
    InstanceId instance{0};
    SlotRange source;
    SlotRange destination;
    SlotRange functional;
    StrengthOriginId origin = kNone;
    ProcessId functionalOwner = kNone;
    ModulePathConnection connection = ModulePathConnection::Parallel;
    Edge edge = Edge::Any;
    std::array<std::optional<std::uint64_t>, 12> delays{};
    SourceLoc loc;
    ModulePathEnable enable = ModulePathEnable::Always;
    SubroutineId condition = kNone;
    std::uint32_t group = UINT32_MAX;
    SlotId sourceDeclaration = kNone;
    SlotId destinationDeclaration = kNone;
    ModulePathPulseLimits pulseLimits = ModulePathPulseLimits::Percent;
    std::uint64_t pulseReject = 100;
    std::uint64_t pulseError = 100;
    bool onDetect = false;
    bool showCancelled = false;
    /// P6 M7: the path declaration it came from, with reflection on.
    std::uint32_t declaration = UINT32_MAX;
    /// P6 M6 (SIR_SPEC.md 6): with SDF annotation, the input and output
    /// terminals of that declaration that this row pairs.
    std::uint32_t input = 0;
    std::uint32_t output = 0;
};

/// The ticks of a delay or a limit with min:typ:max in it (11.11) as each of
/// the three. A design runs with one of them (Design::delayMember); the others
/// are what an application asks for (38.10).
struct DelayChoice {
    std::int64_t min = 0;
    std::int64_t typ = 0;
    std::int64_t max = 0;
    std::int64_t of(std::int32_t member) const {
        return member < 0 ? min : member == 0 ? typ : max;
    }
    bool operator==(const DelayChoice&) const = default;
};
/// P6 M7 (SIR_SPEC.md 6, VPI_SPEC.md): a terminal of a path declaration or a
/// timing check as written, for VPI: the declaration it names, and the bits:
/// all of them, one by its index, a part, or an expression that names none.
enum class TerminalSelect : std::uint8_t { Whole, Bit, Part, Expression };
enum class TerminalDirection : std::uint8_t { None, Input, Output, InOut };
struct WrittenTerminal {
    SlotId declaration = kNone;
    TerminalSelect select = TerminalSelect::Whole;
    std::int64_t index = 0;                                 ///< The index of a bit-select.
    TerminalDirection direction = TerminalDirection::None;  ///< Of the port it names.
    /// P6 M6, with SDF annotation: the declaration's name in its module, and
    /// the declared indices of the terminal's most and least significant
    /// bits (both 0 for a scalar).
    std::string name;
    std::int64_t msb = 0;
    std::int64_t lsb = 0;
    bool operator==(const WrittenTerminal&) const = default;
};
/// P6 M6 (SIR_SPEC.md 6, UNSPECIFIED_BEHAVIOR.md O17): a condition of a path
/// or a timing check as written, for matching SDF conditions: nodes in
/// prefix order, each followed by its `operands` operands. A Signal names a
/// declaration of the module by its name, whole, one bit or a part, with
/// declared indices; a Constant is an integer, `known` when it has no x or z
/// bits. Operators are those of IEEE 1497-2001 A.1.9; a unary and a binary
/// operator of one spelling share a value.
enum class ConditionNodeKind : std::uint8_t {
    Signal,
    Constant,
    Unary,
    Binary,
    Conditional,
    Concat,
    Replicate,
};
enum class ConditionOperator : std::uint8_t {
    None,
    Plus,
    Minus,
    LogicalNot,
    BitNot,
    And,
    Nand,
    Or,
    Nor,
    Xor,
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
struct ConditionNode {
    ConditionNodeKind kind = ConditionNodeKind::Signal;
    ConditionOperator op = ConditionOperator::None;
    std::uint32_t operands = 0;
    std::string name;
    TerminalSelect select = TerminalSelect::Whole;
    std::int64_t msb = 0;
    std::int64_t lsb = 0;
    std::uint64_t value = 0;
    bool known = true;
    bool operator==(const ConditionNode&) const = default;
};
enum class PathPolarity : std::uint8_t { Unknown, Positive, Negative };
/// One path declaration of one instance, made with reflection on; its
/// `module-path` rows name it.
struct PathDeclaration {
    InstanceId instance{0};
    SourceLoc loc;
    ModulePathConnection connection = ModulePathConnection::Parallel;
    ModulePathEnable enable = ModulePathEnable::Always;
    Edge edge = Edge::Any;
    PathPolarity polarity = PathPolarity::Unknown;
    PathPolarity dataPolarity = PathPolarity::Unknown;
    std::vector<WrittenTerminal> inputs;
    std::vector<WrittenTerminal> outputs;
    std::optional<WrittenTerminal> data;  ///< The data source of an edge-sensitive path.
    /// P6 M6: the condition of a conditional path, with SDF annotation.
    std::vector<ConditionNode> condition;
    /// With min:typ:max in them (11.11): the delays as written, and the
    /// reject and the error limit of the PATHPULSE$ that the path takes.
    std::vector<DelayChoice> delays;
    std::vector<DelayChoice> limits;
    std::uint32_t object = UINT32_MAX;  ///< Its row in the object model.
};

/// A delay declared on a net (P6 M1, UNSPECIFIED_BEHAVIOR.md O13, SIR_SPEC.md
/// 5). The net's drivers drive the private net `undelayed` instead; `relay`
/// publishes that net's resolved value bit by bit, from the least
/// significant, through consecutive origins from `origin` on the net, and
/// the kernel delays each publication by the rise, fall and turn-off delays
/// (28.16), selected, rounded and scaled. No value is a delay past the
/// largest time.
struct NetDelay {
    SlotId net;
    SlotId undelayed;
    StrengthOriginId origin = kNone;
    ProcessId relay = kNone;
    std::array<std::optional<std::uint64_t>, 3> delays{};
    SourceLoc loc;
};

/// The timing checks of 31.3 and 31.4 (P6 M3, SIR_SPEC.md 5).
enum class TimingCheckKind : std::uint8_t {
    Setup,
    Hold,
    SetupHold,
    Removal,
    Recovery,
    RecRem,
    Skew,
    TimeSkew,
    FullSkew,
    Period,
    Width,
    NoChange
};
/// The transitions of 31.5 an event matches, as bits; z counts as x.
inline constexpr std::uint8_t kTimingEdge01 = 1, kTimingEdge0x = 2, kTimingEdge10 = 4,
                              kTimingEdge1x = 8, kTimingEdgeX0 = 16, kTimingEdgeX1 = 32;
inline constexpr std::uint8_t kTimingPosedge = kTimingEdge01 | kTimingEdge0x | kTimingEdgeX1;
inline constexpr std::uint8_t kTimingNegedge = kTimingEdge10 | kTimingEdge1x | kTimingEdgeX0;
/// One event of a timing check: its terminal, the transitions it matches
/// (0: any change of any bit) and its `&&&` condition (31.7). `enable`
/// holds the values of the condition's least significant bit that enable
/// the event, as bits 0, 1, 2 (z) and 3 (x); with no condition it is 0.
struct TimingCheckEvent {
    SlotRange terminal{kNone, 0, 0, 0, 0};  ///< Physical storage.
    SlotId declaration = kNone;             ///< The local declaration.
    std::uint8_t edges = 0;
    SubroutineId condition = kNone;  ///< A path-condition evaluator.
    std::uint8_t enable = 0;
    std::string text;  ///< As a report names it, for example `posedge CLK`.
};
/// P6 M7, with reflection on: a timing check's limits as written, selected
/// and scaled, before O11 and O14 change them, and its terminals as written.
struct WrittenTimingCheck {
    std::array<std::int64_t, 2> limits{};
    WrittenTerminal reference;
    std::optional<WrittenTerminal> data;
    std::optional<WrittenTerminal> notifier;
    /// P6 M6, with SDF annotation: the conditions of the reference and data
    /// events (`&&&`), and the timestamp and timecheck conditions of
    /// `$setuphold` and `$recrem` (31.9.2), as written.
    std::vector<ConditionNode> referenceCondition;
    std::vector<ConditionNode> dataCondition;
    std::vector<ConditionNode> timestampCondition;
    std::vector<ConditionNode> timecheckCondition;
    std::vector<DelayChoice> choices;   ///< The limits, with min:typ:max in them.
    std::uint32_t object = UINT32_MAX;  ///< Its row in the object model.
    bool operator==(const WrittenTimingCheck&) const = default;
};
/// One timing check of one instance. `limits` are selected, scaled and
/// rounded global ticks: the one or two limits in the order of the
/// check's arguments, or `$nochange`'s start and end offsets.
struct TimingCheck {
    InstanceId instance{0};
    TimingCheckKind kind = TimingCheckKind::Setup;
    TimingCheckEvent reference;
    TimingCheckEvent data;  ///< None for `$width` and `$period`.
    std::array<std::int64_t, 2> limits{};
    std::uint64_t threshold = 0;
    bool eventBased = false;
    bool remainActive = false;
    /// The timestamp and timecheck conditions of `$setuphold` and `$recrem`
    /// (31.9.2), with their enabling values as an event's; none: kNone, 0.
    SubroutineId timestampCondition = kNone;
    std::uint8_t timestampEnable = 0;
    SubroutineId timecheckCondition = kNone;
    std::uint8_t timecheckEnable = 0;
    SlotRange notifier{kNone, 0, 0, 0, 0};  ///< A one-bit variable, or none.
    SourceLoc loc;
    /// P6 M7, with reflection on: the check as written.
    std::optional<WrittenTimingCheck> written;
    /// With negative timing checks (P6 M6 step 2b, 31.9.1): the delay lines
    /// (indices of Design::delayLines) of the reference's and the data's
    /// nets, for every check but the skew checks whose terminal net has
    /// one, and then the positions of the limit arguments, where O14's
    /// warnings point. The kernel solves O14 from `limits`, which keep
    /// their sign for `$setuphold` and `$recrem`.
    std::uint32_t referenceLine = UINT32_MAX;
    std::uint32_t dataLine = UINT32_MAX;
    std::vector<SourceLoc> limitLocs;
};

/// The delayed signal of a net that a `$setuphold` or `$recrem` of its
/// instance names, with negative timing checks (31.9.1, P6 M6 step 2b):
/// `original` is the net's storage; `queue` a private variable of its type
/// that a `comb` process updates bit by bit with `nba.delay` after each
/// bit's delay, read from `delays` (a two-state private variable of 64
/// bits per bit); `mask` (one two-state bit per bit) is 1 where the delay
/// is not 0; `delayed`, a private net of the original's type, takes each
/// bit from `queue` where the mask is 1 and from `original` elsewhere,
/// through a `cont` process. The kernel writes `delays` and `mask` from
/// its solve.
struct DelayLine {
    InstanceId instance{0};
    SlotId original{0};
    SlotId queue{0};
    SlotId delays{0};
    SlotId mask{0};
    SlotId delayed{0};
    SourceLoc loc;
};

/// P6 M6 step 3: an output or inout port of `instance` that a gate drives,
/// with the bits it drives by the port's declared indices, as an SDF
/// `DEVICE` item names it (Table 32-1).
struct GateDrive {
    InstanceId instance{0};
    std::string port;
    std::int64_t msb = 0;
    std::int64_t lsb = 0;
};

/// The bits of each delay in a gate's table (GateDelay::table): 2^64 is a
/// delay past the largest time.
inline constexpr std::uint32_t kGateDelayBits = 65;

/// P6 M6 step 3: a gate (a built-in gate, a switch or a UDP instance) of a
/// design that calls $sdf_annotate. The delayed writes of its process take
/// their rise, fall and turn-off delays (turn-on and turn-off for a
/// `tranif`) from `table`, a two-state variable of 3 * kGateDelayBits bits
/// in ticks, which the kernel may write. While `delayed` is false and the
/// kernel has not written the table, those writes take effect at once, as
/// their undelayed forms would (`store`, `strength.drive`, `strength.edge`).
struct GateDelay {
    std::string name;       ///< Hierarchical; empty for a gate without a name.
    std::string primitive;  ///< `and`, `bufif1`, `nmos`, `tranif0`, or a UDP's name.
    InstanceId instance{0};
    ProcessId process{0};
    SlotId table{0};
    bool delayed = false;  ///< Written with a delay.
    std::vector<GateDrive> drives;
    SourceLoc loc;
    std::uint32_t object = UINT32_MAX;  ///< Its row in the object model.
};

/// P6 M6 step 4 (32.4.4): a name SDF may give a bit of an interconnect
/// net: a net of `instance` (direction None) or a port of it, and the bit's
/// declared index there.
struct InterconnectName {
    InstanceId instance{0};
    std::string name;
    std::int64_t index = 0;
    TerminalDirection direction = TerminalDirection::None;
};

/// P6 M6 step 4: a bit of a net that load points (LoadPoint) are on, its
/// segments in every instance taken together: `bit`, the one bit outside
/// them all, whose drivers the load points publish, and its names.
/// `sources` counts its sources (32.4.4): the instances of its output and
/// inout ports, an instance with another inside it standing for that one.
struct InterconnectNet {
    SlotRange bit;
    std::vector<InterconnectName> names;
    std::uint32_t sources = 0;
};

/// No enclosing load point (LoadPoint::parent).
inline constexpr std::uint32_t kNoLoadPoint = UINT32_MAX;
/// What a load point publishes (LoadPoint::source): the resolved value of
/// its net's bit, or the drivers of that bit behind no source port.
inline constexpr std::uint32_t kWholeSource = UINT32_MAX;
inline constexpr std::uint32_t kRestSource = UINT32_MAX - 1;

/// P6 M6 steps 4 and 5 (docs/notes/p6-sdf-proposal.md section 8, 32.4.4):
/// a bit of an input port of `instance`, in a design that calls
/// $sdf_annotate, whose net inside is a net of its own (`load`), driven
/// only by the strength origins of its rows, of kind Load, which the
/// kernel drives. A bit has one row, publishing the value and strength of
/// its net's bit (InterconnectNet::bit; `source` kWholeSource), or, on a
/// net whose bit is a node alone with several sources, or with one and
/// drivers behind none, one row for each source with a driver, publishing
/// the resolution of `drivers`, the origins of that bit behind the source
/// port named by `source` (an index in its net's names), and one for the
/// drivers behind none (kRestSource), if any.
/// Until the kernel writes a row, a publication takes effect at once;
/// after, the kernel delays it as a module path's, by twelve transition
/// delays and their pulse limits, which start at the given percentages
/// and style. `parent` is the row of the same source of a load point of a
/// port outside it on the same net, whose delays it takes until it is
/// written itself.
struct LoadPoint {
    InstanceId instance{0};
    std::string port;
    std::int64_t index = 0;  ///< The bit's declared index in the port.
    SlotRange load;
    std::uint32_t net = 0;  ///< Its InterconnectNet.
    StrengthOriginId origin{0};
    std::uint32_t source = kWholeSource;
    std::vector<StrengthOriginId> drivers;
    std::uint32_t parent = kNoLoadPoint;
    std::uint64_t pulseReject = 100;
    std::uint64_t pulseError = 100;
    bool onDetect = false;
    bool showCancelled = false;
    SourceLoc loc;
};

/// Static passive connectivity and its one control/delay owner (contract 3/6/7).
/// Unconditional/identity edges have no owner; conditional edges start off.
enum class StrengthEdgeKind : std::uint8_t {
    Identity,
    Tran,
    Rtran,
    Tranif0,
    Tranif1,
    Rtranif0,
    Rtranif1
};
struct StrengthEdge {
    std::uint32_t first = 0;
    std::uint32_t second = 0;
    StrengthEdgeKind kind = StrengthEdgeKind::Tran;
    ProcessId owner = kNone;
    bool delayed = false;  ///< Conditional owner supplies exactly two normalized delays.
    SourceLoc loc;
};

/// One item of a process's sensitivity: a slot range, the edge, and the
/// iff guard, which reads the process's frame (SIR_SPEC.md 7.1, 7.2).
struct Trigger {
    SlotRange range;
    Edge edge = Edge::Any;
    SubroutineId guard = kNone;  ///< kNone: no iff.
    SubroutineId watch = kNone;  ///< Otherwise range is empty with slot kNone.
    /// The range is a part of two states in a value of four, so that its x
    /// and z bits read as 0 (7.2.1): only a change of what is read then
    /// counts. Of the implicit sensitivity of comb and latch processes.
    bool twoState = false;
    /// The range is of an event variable whose `triggered` the process reads
    /// (15.5.3): a trigger of the event that it holds counts, besides an
    /// assignment to it. Of an implicit sensitivity.
    bool triggered = false;
};

/// One static whole-container dependency, distinct from token-word triggers.
struct ImplicitContainerBinding {
    SlotId slot{0};
    TypeId type = kNone;
};

/// Which process or subroutine something belongs to.
struct Owner {
    enum class Kind : std::uint8_t { None, Process, Subroutine };
    Kind kind = Kind::None;
    std::uint32_t id = 0;  ///< A process or a subroutine, as kind says.

    static Owner of(ProcessId p) { return {Kind::Process, p.index()}; }
    static Owner of(SubroutineId s) { return {Kind::Subroutine, s.index()}; }
    /// id as the number it is, once kind is known.
    [[nodiscard]] ProcessId asProcess() const { return ProcessId{id}; }
    [[nodiscard]] SubroutineId asSubroutine() const { return SubroutineId{id}; }
};

/// A process. Block 0 is the entry block.
struct Process {
    std::string name;
    ProcessKind kind = ProcessKind::Initial;
    InstanceId instance{0};
    std::vector<Trigger> triggers;
    std::vector<ImplicitContainerBinding> implicitContainers;
    std::vector<SlotRange> writes;  ///< Everything the process may write (SIR_SPEC.md 3.4).
    /// What a cont process's own instructions write, the targets of its
    /// continuous assignment, each one of `writes`; not what the functions
    /// it calls write (SIR_SPEC.md 3.4). Empty for other kinds.
    std::vector<SlotRange> drives;
    /// Those of `writes` that only a virtual interface leads to: each run
    /// writes the variable of one of the instances, so they are no
    /// conflict with what another process writes (SIR_SPEC.md 3.4).
    std::vector<SlotRange> through;
    std::vector<FrameVar> frame;
    std::vector<BasicBlock> blocks;
    std::uint32_t numTemps = 0;
    Owner parent;  ///< The process or task that forks this one, if any.
    SourceLoc loc;
    ActivationInfo activation;
    std::vector<SlotRange> strengthTriggers;  ///< Internal full-range sensitivity, separate from @.
    std::vector<StrengthOriginId>
        strengthWrites;  ///< Owned physical contributions, not net writes.
    std::vector<StrengthEdgeId> strengthEdgeWrites;  ///< Owned conditional conduction updates.
    /// Synthetic net resolution follows the updating evaluation set instead
    /// of the net declaration's instance. Ordinary cont processes do not.
    bool netResolver = false;
    /// The named outermost block, when it is a disable target. Its deferred
    /// reports can be flushed even after the block's activation has ended.
    std::optional<std::uint32_t> outermostScope;
    /// Internal diagnostic lowering of fixed triggers: arm the entry's
    /// sole wait.event before scheduled time-zero processes run.
    bool armBeforeStart = false;
};

/// Kinds of subroutines (SIR_SPEC.md 8). A guard is the iff condition of a
/// wait.event item or the expression of a wait.cond; a watch is the
/// expression of a wait.event item and returns its value (SIR_SPEC.md 7.2).
/// Both read the frame of the process or subroutine that waits (their
/// `frameOf`).
enum class SubroutineKind : std::uint8_t {
    Function,
    Task,
    Guard,
    Watch,
    PathCondition,
    VpiArgument,
    ClockingSource
};

inline bool isStaticEvaluator(SubroutineKind kind) {
    return kind == SubroutineKind::PathCondition || kind == SubroutineKind::ClockingSource;
}

/// The subroutine uses the frame of its owner instead of allocating its own.
inline bool readsWaiterFrame(SubroutineKind k) {
    return k == SubroutineKind::Guard || k == SubroutineKind::Watch ||
           k == SubroutineKind::VpiArgument;
}

/// Argument directions.
enum class Direction : std::uint8_t { Input, Output, Inout, Ref, ConstRef };

/// A formal argument: static ones live in a slot, automatic ones in a frame
/// variable.
struct Param {
    std::string name;
    Direction dir = Direction::Input;
    Type type;
    SlotId slot = kNone;
    FrameVarId frameVar = kNone;
    bool refStatic = false;
};
enum class ClassRole : std::uint8_t { None, Constructor, Method, StaticMethod };

/// A row of the subroutine table. Block 0 is the entry block.
struct Subroutine {
    std::string name;
    SubroutineKind kind = SubroutineKind::Function;
    bool automatic = false;
    bool mayWait = false;  ///< Only tasks; called with call.task when set.
    InstanceId instance{0};
    std::vector<Param> params;
    Type returnType;  ///< void for tasks and void functions.
    std::vector<FrameVar> frame;
    std::vector<BasicBlock> blocks;
    std::uint32_t numTemps = 0;
    Owner frameOf;  ///< Guard: whose frame it reads.
    SourceLoc loc;
    ActivationInfo activation;
    ClassId classOwner = kNone;
    ClassRole classRole = ClassRole::None;
    std::string dpiExport;  ///< C linkage name, when the subroutine is exported.
    std::string dpiScope;
    std::string dpiSignature;
};

/// Only fields declared here; inherited and hidden fields keep their owner.
/// Each element has an ordinary value type; fixed unpacked dimensions retain
/// declaration order. Declaration initializer writes are one whole-field op.
struct ClassField {
    std::string name;
    Type type;
    std::vector<ArrayDim> dims;
    TypeId declType = kNone;  ///< Declared type of one element; dimensions are separate.
    bool constant = false;
    bool hasInitializer = false;
    bool random = false;  ///< Declared `rand` (SIR_SPEC.md 5.11).
    /// A copy of the object has the default of the type here, and not the
    /// value of the original: the handle of an embedded covergroup (8.12).
    bool uncopied = false;
};
struct ClassParameter {
    Direction dir = Direction::Input;
    Type type;
    std::vector<ArrayDim> dims;
    TypeId declType = kNone;
    bool refStatic = false;
};
/// Signature excludes the implicit receiver. Interface and base views use
/// these same design-wide numeric slots, independent of implementation IDs.
struct VirtualSlot {
    std::string name;
    ClassId declaring;
    SubroutineKind kind = SubroutineKind::Function;
    Type result;
    std::vector<ClassParameter> parameters;
    bool mayWait = false;
};
struct ClassStatic {
    std::string name;
    SlotId slot = kNone;
};
struct ClassDescriptor {
    std::string name;
    InstanceId scope{0};
    ClassId base = kNone;
    std::vector<ClassId> interfaces;
    std::vector<ClassField> fields;
    std::vector<ClassStatic> statics;
    SubroutineId constructor = kNone;
    std::vector<SubroutineId>
        virtualMethods;  ///< One entry per design virtual slot; kNone = absent.
    bool abstract = false;
    bool interfaceClass = false;
    bool final = false;
    ClassId weakTarget = kNone;
    ConstraintSetId constraints = kNone;  ///< Its constraint set (SIR_SPEC.md 5.11).
    SourceLoc loc;
};

/// The operators of constraint expressions (SIR_SPEC.md 5.11), at fixed
/// widths: comparisons and division are signed when their operands' types
/// are. Inside's operands are the subject, then a low and a high bound per
/// item; dist's add a weight per item, with `spread` 1 for `:/`.
enum class ConstraintOp : std::uint8_t {
    Add,
    Sub,
    Mul,
    Div,
    Mod,
    And,
    Or,
    Xor,
    Not,
    Shl,
    Shr,
    AShr,
    Eq,
    Ne,
    Lt,
    Le,
    Gt,
    Ge,
    BoolAnd,
    BoolOr,
    BoolNot,
    Implies,
    Conditional,
    Extract,
    Concat,
    ZeroExtend,
    SignExtend,
    Inside,
    Dist,
    CheckedState,  ///< Captured state and its one-bit validity (18.5.12).
    Select,        ///< Of a Reduce alone: the element whose key is the one looked for.
};

/// A row of the design's table of constraint expressions (SIR_SPEC.md 5.11).
/// It has 64 bits at most: a value of more is given word by word.
struct ConstraintExpr {
    enum class Kind : std::uint8_t {
        Constant,   ///< constant
        Random,     ///< a random variable: `path` from the object, or variable `index`
        Argument,   ///< the instruction's extra operand `index`
        Field,      ///< a field of the object tree that is not random: `path`
        Slot,       ///< a static variable that can be random, in `slot` (StaticRandom)
        Operation,  ///< `op` over `operands`
        Size,       ///< the size of the array at `path` (int; RANDOMIZE_SPEC, second slice)
        Element,    ///< array element at the indices `operands`, one for each dimension, and
                    ///< an optional state presence bit after them
        Loop,       ///< loop variable `index` of the item's loops, outermost first: int, or the
                    ///< key of an associative array
        Reduce,  ///< `op` over operands[0] for each element of `path`, as Loop `index` (18.5.7.2);
                 ///< without a path, for each count from 0 below its last operand. By Concat
                 ///< it lists the elements, as both bounds of an item of an Inside (11.4.13).
                 ///< By Select it is operands[0] of the element whose operands[1] is equal to
                 ///< operands[2], a row outside the loop, and no value when there is none
        Call,    ///< the value that `subroutine` returns for `operands` (18.5.11)
    };
    Kind kind = Kind::Constant;
    /// Integral; a condition is u2<1>. An operand of a Call can have another
    /// type: an Argument, or the object of the block, a Field with no path.
    Type type;
    ConstId constant = kNone;
    std::vector<ClassFieldId> path;  ///< `rand` handle fields followed, then the field.
    std::uint32_t index = 0;         ///< A variable or argument number; Extract's low bit.
    SlotId slot = kNone;
    ConstraintOp op = ConstraintOp::Add;
    std::vector<ConstraintExprId> operands;
    /// Dist: per item, 1 for `:/`, 0 for `:=`, and 2 for `default :/`, whose
    /// range is the whole type and holds the values that no other item has.
    std::vector<std::uint32_t> spread;
    SubroutineId subroutine = kNone;  ///< Call: a function of input arguments.
    /// Random, Field, Size, Element: how many of the operands, in order, are
    /// the indices of each field of the path. Empty when no field but the last
    /// has any.
    std::vector<std::uint32_t> selects;
    /// Constant, Random, Argument, Field, Slot, Element: which word of the value
    /// the row gives, of 64 bits each, 0 the lowest. Its type is that of the word.
    std::uint32_t word = 0;
};

/// An item of a constraint block: a condition, soft or not; among soft
/// items a higher priority wins (18.5.13).
/// A foreach (18.5.7.1): the item is bound once for each index of the
/// array at `path`, a random array or an array of the state, or without a
/// path for each count from 0 below `count`, a row that no variable but the
/// size of an array decides and that can read the loops outside it.
struct ConstraintLoop {
    std::vector<ClassFieldId> path;
    ConstraintExprId count = kNone;
};
struct ConstraintItem {
    ConstraintExprId expr = kNone;
    bool soft = false;
    std::uint32_t priority = 0;
    std::vector<ConstraintLoop> loops;  ///< The foreach loops around it, outermost first.
    /// A soft item: how many implications around its own expression are the
    /// conditions it stands under (18.5.13.2).
    std::uint32_t guards = 0;
    /// `disable soft` of this variable where `expr` holds: the soft items of
    /// lower priority that read it are left out of the call (18.5.13.2).
    ConstraintExprId disables = kNone;
};
/// `solve before ... after`: two random-variable rows.
struct ConstraintOrder {
    ConstraintExprId before = kNone;
    ConstraintExprId after = kNone;
};
struct ConstraintBlock {
    std::string name;
    std::uint32_t modeBit = 0;  ///< Its bit in the owner's `$constraint_mode`.
    std::vector<ConstraintItem> items;
    std::vector<ConstraintOrder> orders;  ///< Active with this block (18.9).
    /// A static block: the one-bit slot that is 1 while constraint_mode has
    /// turned it off for all objects (18.5.10); its bit in the owner's field
    /// is then not used.
    SlotId offSlot = kNone;
};
/// A static random variable of a class (18.4, 18.8): one variable, whichever
/// object is randomized. Its value, its mode and the state of its permutation
/// are in slots.
struct StaticRandom {
    SlotId slot = kNone;  ///< The variable: a scalar slot of an integral type.
    /// One bit, 1 while rand_mode has turned it off. None for a variable that
    /// is not declared rand and that an inline set names.
    SlotId offSlot = kNone;
    /// A randc variable: the first of two slots, the values that its
    /// permutation has given with those that its domain had, and the text of
    /// its constraints (18.4.2).
    SlotId cycleSlot = kNone;
    ConstraintExprId domain = kNone;  ///< As an entry of ConstraintSet::domains.

    bool operator==(const StaticRandom&) const = default;
};
/// The constraint set of a class, an inline `with`, or `std::randomize`.
struct ConstraintSet {
    ClassId owner = kNone;  ///< kNone for an inline or a variable set.
    ConstraintSetId base = kNone;
    /// The owner's hidden fields (field indices of the owner): one bit per
    /// random variable it declares, one per block it declares.
    std::uint32_t randModeField = 0;
    std::uint32_t constraintModeField = 0;
    std::vector<std::uint32_t> variables;  ///< The owner's random fields, in order.
    std::uint32_t references = 0;          ///< A variable set: how many variables.
    std::vector<ConstraintBlock> blocks;
    std::vector<ConstraintOrder> orders;
    /// An inline set of `randomize(v, ...)` (18.11): only these fields of the
    /// object are random in the call, declared so or not and whatever their
    /// modes. `randomize(null)` names none.
    bool named = false;
    std::vector<ClassFieldId> fields;
    /// Per random variable (of variables, of fields, or of the references), a
    /// condition row that holds while the variable is active, or kNone: the
    /// named values of an enumeration (18.3). Empty when there is none. That of
    /// an array holds for each element, whose indices are its loop variables.
    std::vector<ConstraintExprId> domains;
    /// A variable set: the type of each referenced variable.
    std::vector<Type> variableTypes;
    /// An object set with cyclic fields has one entry per variable. Each entry
    /// names the first of the bitmap and bound-constraint fields, or kNone.
    std::vector<std::uint32_t> cycleStorage;
    /// An object set with random arrays has one entry per variable: the field
    /// that says of each element whether its mode is another than that of the
    /// array (18.8), a queue of bits in the order of the elements, or kNone.
    std::vector<std::uint32_t> elementModes;
    /// The static random variables that the owner declares, in order, or those
    /// that an inline set of `randomize(v, ...)` names (18.11).
    std::vector<StaticRandom> statics;
};

/// The kind of a scope of the dump table (WAVEFORM.md 2).
enum class DumpScopeKind : std::uint8_t { Module, Begin, Fork, Task, Function };

/// The VCD type of a variable of the dump table (WAVEFORM.md 2, 21.7.2.3).
enum class DumpType : std::uint8_t {
    Reg,
    Integer,
    Time,
    Real,
    Realtime,
    Event,
    Wire,
    Tri,
    Wand,
    Triand,
    Wor,
    Trior,
    Tri0,
    Tri1,
    Supply0,
    Supply1,
};

/// A scope of the dump table (SIR_SPEC.md 2). The rows are in depth-first
/// order, each after the scope around it.
/// A site of the assertion control tasks (20.11; ASSERTION_COVERAGE_SPEC,
/// "Assertion control"): an assertion, or a unique, unique0 or priority
/// construct whose violation reports the tasks control.
/// The bits of the state that $assert.site returns (SIR_SPEC.md 5.12): the
/// site is on, its pass action runs on a nonvacuous success, on a vacuous
/// one, and its fail action runs.
inline constexpr std::uint64_t kSiteOn = 1, kSitePass = 2, kSiteVacuousPass = 4, kSiteFail = 8;
struct AssertionSite {
    std::uint32_t type = 0;       ///< 1, 2, 4, 8, 16, 32, 64 or 128 (Table 20-6).
    std::uint32_t directive = 0;  ///< 1, 2 or 4 (Table 20-7); 0 for a violation report.
    std::uint32_t scope = kNone;  ///< The innermost row of the dump table holding it.
};

struct DumpScope {
    std::string name;  ///< Its own name, as a VCD writes it.
    std::string path;  ///< Its hierarchical name.
    DumpScopeKind kind = DumpScopeKind::Module;
    std::uint32_t parent = kNone;  ///< kNone for a top module.
};

/// A variable of the dump table (SIR_SPEC.md 2): the rows of a scope come
/// in the order of declaration. Names that are one net share its slot.
struct DumpVar {
    std::uint32_t scope = 0;
    std::string name;
    std::string range;  ///< "[msb:lsb]", or empty (WAVEFORM.md 2).
    DumpType type = DumpType::Reg;
    std::uint32_t width = 1;  ///< The size the VCD gives.
    SlotId slot{0};
};

/// One driver of one bit of an inout port of the port dump table. `inside`:
/// its process is in the port's instance or below it.
struct DumpPortDriver {
    std::uint32_t bit = 0;
    StrengthOriginId origin{kNone};
    bool inside = false;
};

/// A port of the port dump table (SIR_SPEC.md 2, WAVEFORM.md 9): the ports of
/// the instances that a $dumpports names. The rows of a scope come in the
/// order of the module's port list, and the scopes in that of their rows.
struct DumpPort {
    std::uint32_t scope = 0;  ///< The instance's row of the dump table.
    std::string name;
    std::string range;  ///< "[msb:lsb]", or empty (IEEE 1800-2023 21.7.4.2).
    Direction direction = Direction::Input;
    /// Its bits from the least significant one, or the whole of a real slot.
    std::vector<SlotRange> at;
    std::vector<DumpPortDriver> drivers;  ///< Of an inout port, in the order of the bits.
};

/// Optional static reflection metadata, emitted only for foreign interfaces.
enum class ForeignScopeKind : std::uint8_t {
    None,
    Module,
    Begin,
    Fork,
    Task,
    Function,
    Generate,
    GenerateArray,
    Clocking,
    Nettype,
    Property,
    Assertion,  ///< Of earlier versions; the object model has the assertions now.
    Class,
    ClassParameter,
    Interface,
    Program
};
/// An instance of a definition: a module, an interface or a program.
constexpr bool isInstance(ForeignScopeKind kind) noexcept {
    return kind == ForeignScopeKind::Module || kind == ForeignScopeKind::Interface ||
           kind == ForeignScopeKind::Program;
}
/// The declared data type of a reflected variable, which gives its VPI type
/// (VPI_SPEC.md, "Objects and iteration"); None keeps the older meaning.
enum class ForeignVariableKind : std::uint8_t {
    None,
    Logic,
    Bit,
    Byte,
    ShortInt,
    Int,
    LongInt,
    Integer,
    Time,
    Real,
    ShortReal,
    Enum,
    Struct,
    Union,
    PackedArray,  ///< Of enumerations, structures or unions (IEEE 1800-2023 37.18).
    /// An `interconnect` net, which has no type (6.6.8), and one with packed
    /// dimensions, an array of such nets (37.24).
    Interconnect,
    InterconnectVector,
};
struct ForeignPort {
    std::string name;
    Direction direction = Direction::Input;
    std::uint32_t width = 0;
    std::uint32_t index = 0;
};
struct ForeignAttribute {
    std::string name;
    ConstId value = kNone;
};
/// The private state and the actual output contribution of a sequential UDP.
/// The driver may be a bit of a net or an input to its resolver.
struct ForeignUdp {
    ProcessId process = kNone;
    SlotId state = kNone;
    SlotRange driver;
    bool operator==(const ForeignUdp&) const = default;
};
/// Where some bits of an element of an `interconnect` net are.
struct ForeignPlace {
    std::uint32_t element = 0;  ///< In the order of the declaration.
    std::uint32_t lsb = 0;      ///< Of the element.
    SlotRange bits;             ///< Of a net with a type.
    bool operator==(const ForeignPlace&) const = default;
};
struct ForeignObject {
    std::string name;
    std::string scope;
    std::string leafName;
    ForeignScopeKind scopeKind = ForeignScopeKind::None;
    SlotId slot = kNone;
    SourceLoc location;
    TimeScale scale;
    std::int64_t left = 0;
    std::int64_t right = 0;
    bool integer = false;
    bool scalar = false;        ///< Declared scalar; a one-bit packed array is a vector.
    bool netWritable = false;   ///< Verified complete public physical-net capability.
    ConstId parameter = kNone;  ///< Effective elaboration-time value, independent of runtime slots.
    bool localParameter = false;
    ForeignVariableKind variable = ForeignVariableKind::None;
    bool cell = false;
    bool automatic = false;
    bool expanded = false;
    /// A net that is one net with the one before the input or output port that
    /// gives its value: what C code writes to it shows there too (3.5).
    bool throughPort = false;
    std::vector<ForeignPort> ports;
    std::vector<ForeignAttribute> attributes;
    std::vector<ArrayDim> packedRanges;
    std::string generateArray;
    std::int32_t generateIndex = 0;
    bool virtualMethod = false;
    std::optional<ForeignUdp> udp;
    /// An unpacked structure or tagged union has no storage of its own: the
    /// row of each member in declared order, UINT32_MAX for one that holds
    /// nothing, and the dimensions of the array that it is an element of,
    /// those around it included. The rows of members carry the name of the
    /// declaration, without an index.
    std::vector<std::uint32_t> members;
    std::vector<ArrayDim> dims;
    /// How many dynamic arrays, queues and associative arrays hold the
    /// structure, one in the other. Each member then has them around its own
    /// value (4.2), and `slot` is the last member's, which an operation on
    /// the whole changes last.
    std::uint32_t containers = 0;
    /// An `interconnect` net has no storage of its own (6.6.8): the places of
    /// its bits, by element and bit. A bit that is connected to nothing has
    /// none. `dims` are then those of its declaration.
    std::vector<ForeignPlace> places;
};
/// The bits of a number of a type: 0 for a value that is none.
inline std::uint32_t numberWidth(const Type& type) noexcept {
    return type.kind == TypeKind::Real        ? 64
           : type.kind == TypeKind::ShortReal ? 32
           : isIntegral(type)                 ? type.width
                                              : 0;
}
inline bool isInterconnect(const ForeignObject& row) noexcept {
    return row.variable == ForeignVariableKind::Interconnect ||
           row.variable == ForeignVariableKind::InterconnectVector;
}
/// Declaration metadata for a whole integral actual, independent of storage
/// lifetime. Call arguments keep their existing numeric access capabilities.
struct ForeignArgument {
    std::uint32_t site = 0;
    std::uint32_t argument = 0;
    std::int64_t left = 0;
    std::int64_t right = 0;
    bool scalar = false;
    bool integer = false;
    ForeignVariableKind variable = ForeignVariableKind::None;
    bool partSelect = false;
};
/// One object of the VPI object model (VPI_SPEC.md, "The object model"): its
/// type, properties and relations by their numbers in IEEE 1800-2023 Annexes
/// K and M. The front end makes the rows, and only VPI reads them.
struct ModelNumber {
    std::int32_t property = 0;
    std::int64_t value = 0;
    bool operator==(const ModelNumber&) const = default;
};
struct ModelText {
    std::int32_t property = 0;
    std::string value;
    bool operator==(const ModelText&) const = default;
};
struct ModelLink {
    std::int32_t relation = 0;  ///< 0: an arrow of the diagram without a label.
    std::vector<std::uint32_t> rows;
    std::uint32_t copies = 0;  ///< The one row stands for so many like objects.
    bool operator==(const ModelLink&) const = default;
};
/// An assertion site that a statement became, for the callbacks and controls
/// of clause 39, and the rows of what its predicates test.
struct ModelAssertion {
    std::uint32_t site = 0;
    std::vector<std::uint32_t> predicates;  ///< UINT32_MAX for one without a row.
    bool operator==(const ModelAssertion&) const = default;
};
/// An instruction before which a statement is about to execute, or has just
/// executed (38.36.1).
struct ModelPlace {
    /// Instead of an instruction, for an event control that is the triggers of
    /// its process: the start of the simulation, where the process waits at it.
    static constexpr std::uint32_t kStart = UINT32_MAX;
    Owner body;
    BlockId block{0};
    std::uint32_t instr = 0;
};
/// Where an automatic variable is in the frame variables of a body.
struct ModelHome {
    Owner body;
    FrameVarId variable{0};
};
struct ModelObject {
    std::int32_t type = 0;
    /// The hierarchical name of an object that reflection knows by its name;
    /// the row then adds to that object.
    std::string declared;
    std::string name;
    std::uint32_t scope = UINT32_MAX;  ///< The row of the enclosing scope.
    std::uint32_t reads = UINT32_MAX;  ///< The row whose value this object has.
    std::uint32_t site = UINT32_MAX;   ///< The `$vpi.call` site that this call is.
    /// The override processes of a procedural assign or force; one of them
    /// holds a target while the statement is in effect.
    std::vector<ProcessId> overrides;
    ConstId value = kNone;
    /// The function without arguments that gives the value now (37.3.5): what
    /// it returns, or else a temporary of its entry block. Whether evaluating
    /// the expression, with this or without it, changes something.
    SubroutineId evaluator = kNone;
    TempId temporary = kNone;
    bool effects = false;
    SourceLoc location;
    std::vector<ModelNumber> numbers;
    std::vector<ModelText> texts;
    std::vector<ModelLink> links;
    std::vector<ModelAssertion> asserts;  ///< The sites that this assertion is.
    std::vector<DelayChoice> delays;      ///< Its delays, with min:typ:max in them.
    /// One statement or one state of a machine for coverage (IEEE 1800-2023
    /// 40.5.2), and the code point that counts it, if one does.
    bool coverable = false;
    std::uint32_t point = UINT32_MAX;
    std::uint32_t outcomes = UINT32_MAX;  ///< The first of an assertion's six code points.
};
/// Where a row of the object model is in the bodies: a statement, a scope, a
/// call or an automatic variable.
struct ModelExecution {
    std::uint32_t row = 0;
    std::vector<ModelPlace> places;  ///< Where the statement executes.
    /// Where an event trigger or an assign, deassign, force or release has
    /// executed, or the block ends. For a disable, the instruction that ends
    /// the block or task.
    std::vector<ModelPlace> ends;
    /// Where the statement goes on after one in it, or in another block.
    std::vector<ModelPlace> resumes;
    /// Where the procedure, routine or block has initialized its declarations.
    std::vector<ModelPlace> begins;
    std::vector<ModelPlace> calls;  ///< The instructions that are the call.
    std::vector<ModelHome> homes;   ///< Where the automatic variable is.
};
/// A row and the place, in a class, of what it stands for.
struct ModelMember {
    std::uint32_t row = 0;
    std::uint32_t index = 0;
};
/// The row of a class typespec whose objects a run can make, and those of
/// what each of these objects has of its own.
struct ModelClass {
    ClassId type{0};
    std::uint32_t row = 0;
    std::vector<ModelMember> fields;       ///< Properties, by their fields.
    std::vector<ModelMember> constraints;  ///< By the blocks of its constraint set.
};
/// A source coverage point. Counts live in the executing Context.
struct CodePoint {
    std::string kind;
    std::string instance;
    SourceLoc loc;
    std::uint32_t ordinal = 0;
    std::string arm;
    std::string reason;
};

/// One rise/fall pair per bit of a measured slot, least significant bit first.
struct CodeToggle {
    SlotId slot{kNone};
    std::uint32_t first = 0;
};

struct CodeTerm {
    bool constant = false;
    bool fourState = false;
    bool maySkip = false;
};

struct CodeArc {
    std::uint32_t from = 0;
    std::uint32_t to = 0;
    auto operator<=>(const CodeArc&) const = default;
};

/// Bits that hold a part of a state (IEEE 1800-2023 40.4.2, 40.4.3).
struct CodeFsmPart {
    SlotId slot = kNone;
    std::uint32_t offset = 0;
    std::uint32_t width = 0;
};

struct CodeFsm {
    SlotId slot = kNone;
    std::uint32_t first = 0;
    std::vector<ConstId> states;
    std::vector<CodeArc> arcs;
    bool other = false;
    bool unknown = false;
    /// The state from its most significant bits down, instead of `slot`.
    std::vector<CodeFsmPart> parts;
};

/// The six points of an assertion statement, which a site counts at.
struct CodeAssertion {
    std::uint32_t site = 0;
    std::uint32_t first = 0;
};

/// A module, interface or program that the coverage functions can name.
struct CoverageDefinition {
    std::string name;
    std::vector<InstanceId> instances;  ///< Ascending; none when nothing instantiates it.
};

struct CodeExpression {
    std::string shape;  // Postfix, t for a term and ! & | > = for logical operators.
    std::vector<CodeTerm> terms;
    std::uint32_t first = 0;
};

/// The SIR of one design.
struct Design {
    std::vector<ForeignObject> foreignObjects;
    std::vector<ForeignArgument> foreignArguments;
    std::vector<ModelObject> objectModel;  ///< With reflection on.
    /// Of the rows that are in a body, in their order.
    std::vector<ModelExecution> modelExecutions;
    std::vector<ModelClass> modelClasses;  ///< In the order of the classes.
    std::vector<PatternLayout> patterns;
    std::vector<NbaLayout> nbaLayouts;
    /// The global time precision, as a power of ten of a second (-9 is
    /// 1 ns): the smallest precision of all design elements. Delays and
    /// the simulation time count steps of it (SCHEDULER_SPEC.md 1).
    int timePrecision = -9;
    /// The one of min:typ:max that the design runs with (11.11): -1, 0 or 1.
    std::int32_t delayMember = 0;
    std::vector<std::string> sources;  ///< File number -> path.
    std::vector<Instance> instances;
    std::vector<Slot> slots;
    std::vector<NameEntry> names;
    std::vector<TypeEntry> types;
    std::vector<Constant> constants;
    std::vector<Subroutine> subroutines;
    std::vector<Process> processes;
    std::uint32_t numScopes = 0;  ///< Named blocks that disable reaches (#N).
    /// The dump table (SIR_SPEC.md 2, WAVEFORM.md 2): read when dumping
    /// starts, never while the design runs. The text form leaves it out.
    std::vector<DumpScope> dumpScopes;
    std::vector<DumpVar> dumpVars;
    std::vector<DumpPort> dumpPorts;  ///< With $dumpports.
    std::vector<StrengthNode> strengthNodes;
    std::vector<StrengthOrigin> strengthOrigins;
    std::vector<ModulePath> modulePaths;
    std::vector<PathDeclaration> pathDeclarations;  ///< P6 M7, with reflection on.
    std::vector<TimingCheck> timingChecks;
    std::vector<DelayLine> delayLines;
    std::vector<GateDelay> gateDelays;              ///< P6 M6 step 3, with $sdf_annotate.
    std::vector<InterconnectNet> interconnectNets;  ///< P6 M6 step 4, with $sdf_annotate.
    std::vector<LoadPoint> loadPoints;              ///< P6 M6 step 4, with $sdf_annotate.
    std::vector<NetDelay> netDelays;
    std::vector<StrengthEdge> strengthEdges;
    std::vector<ClockingBlock> clockingBlocks;
    std::vector<SampledInput> sampledInputs;
    std::vector<InterfaceSpecialization> interfaces;
    std::vector<ClassDescriptor> classes;
    std::vector<VirtualSlot> virtualSlots;
    std::vector<ConstraintExpr> constraintExprs;
    std::vector<ConstraintSet> constraintSets;
    std::vector<AssertionSite> assertionSites;  ///< Indexed by the site operands.

    std::vector<std::string> codeKinds;
    std::vector<std::string> codeScopes;
    std::vector<CodePoint> codePoints;
    std::vector<CodeToggle> codeToggles;
    std::vector<CodeExpression> codeExpressions;
    std::vector<CodeFsm> codeFsms;
    std::vector<CodeAssertion> codeAssertions;
    /// Every definition, in a design that calls the functions of clause 40.
    std::vector<CoverageDefinition> coverageDefinitions;
    /// Number of concurrent checks left out at lowering (CLI.md 2.2).
    std::uint64_t omittedConcurrentAssertions = 0;

    /// Optional information requested from the producer when it lowered this design.
    bool condXInstrumentation = false;
    bool initValuesInstrumentation = false;
    bool foreignReflection = false;

    /// The rows the typed numbers name.
    Slot& slot(SlotId s) { return slots[s.index()]; }
    const Slot& slot(SlotId s) const { return slots[s.index()]; }
    Process& process(ProcessId p) { return processes[p.index()]; }
    const Process& process(ProcessId p) const { return processes[p.index()]; }
    Subroutine& subroutine(SubroutineId s) { return subroutines[s.index()]; }
    const Subroutine& subroutine(SubroutineId s) const { return subroutines[s.index()]; }
    Instance& instance(InstanceId i) { return instances[i.index()]; }
    const Instance& instance(InstanceId i) const { return instances[i.index()]; }
    TypeEntry& typeEntry(TypeId t) { return types[t.index()]; }
    const TypeEntry& typeEntry(TypeId t) const { return types[t.index()]; }
    Constant& constant(ConstId c) { return constants[c.index()]; }
    const Constant& constant(ConstId c) const { return constants[c.index()]; }
};

/// Whether a declared element/bit range lies inside its slot.
bool validSlotRange(const Design& design, SlotRange range);

/// The storage domain of a value type (SIR_SPEC.md 3.2).
Domain domainOf(Type t);

/// The value a four-state slot holds before anything writes it.
enum class InitValue : std::uint8_t { Zero, One, X, Z };
/// The initial value of each bit of a four-state slot of kind `k`: x for a
/// variable (VALUE_SEMANTICS.md 1.4); for a net, the value with no driver:
/// 0 for tri0 and supply0, 1 for tri1 and supply1 (6.6.5, 28.15.3), z for
/// the others (6.7.1). Every tier starts slots from this.
InitValue initialValue(SlotKind k);
/// The parts of nets and driver slots that start at x instead: the bits
/// that cont processes write, which their drivers drive as x until they
/// first write (VALUE_SEMANTICS.md 5.3, SIR_SPEC.md 3.5). Every tier
/// starts them so.
std::vector<SlotRange> unknownAtStart(const Design& d);
/// Number of elements (1 for a scalar); 0 when the product overflows.
std::uint64_t elementCount(const Slot& s);
/// Physical storage of a verified slot; views point directly to a root.
SlotId physicalSlot(const Design& d, SlotId s);
/// The full name of a slot in reflection: that of what a compilation unit
/// declares, at any depth, begins with the name of the unit (SIR_SPEC.md 7.1).
std::string reflectedName(const Design& d, SlotId s);
/// Canonicalize a range without changing declaration-order ordinals.
SlotRange physicalRange(const Design& d, SlotRange r);
/// Number of elements of a frame variable (1 if it is not an array).
std::uint64_t elementCount(const FrameVar& f);
std::uint64_t elementCount(const ClassField& field);
/// Whether range `outer` holds every bit of range `inner`, both of slot s
/// (SIR_SPEC.md 3.4). A count or width of 0 means all of them, so a range
/// of every bit, given by its width or by 0, is the same range.
bool covers(const Slot& s, const SlotRange& outer, const SlotRange& inner);
/// The same test with the slot's element count and bit width already known.
inline bool covers(std::uint64_t elements, std::uint32_t bits, const SlotRange& outer,
                   const SlotRange& inner) {
    return outer.slot == inner.slot && outer.firstElem <= inner.firstElem &&
           outer.lsb <= inner.lsb && inner.endElem(elements) <= outer.endElem(elements) &&
           inner.endBit(bits) <= outer.endBit(bits);
}
/// Whether two ranges of slot s share a bit.
bool overlaps(const Slot& s, const SlotRange& a, const SlotRange& b);

/// Text name of an opcode in the SIR text format (load, br.if, ...).
const char* opName(Op op);
/// Value type of a container descriptor, or void for other rows and invalid IDs.
Type containerValueType(const Design& design, TypeId id);
/// Physical value-type equivalence; queue capacities do not distinguish
/// equivalent ref targets (6.22.2, 13.5.2), element defaults do, at every
/// level (SIR_SPEC.md 4.3). Nested containers are iterative.
bool equivalentValueTypes(const Design& design, Type a, Type b);
/// Whether two descriptions of fixed-size rows are equivalent: the same leaf
/// type and number of elements (6.22.2). Their bounds may differ.
bool equivalentRows(const std::optional<FixedRow>& a, const std::optional<FixedRow>& b);
/// Whether two constant IDs give the same value: the same ID (none included),
/// or constants of one type with the same words and bytes. Container rows
/// compare their element defaults so (SIR_SPEC.md 4.3), as equal defaults
/// need not share a constant.
bool sameConstant(const Design& design, ConstId a, ConstId b);
bool isContainerOp(Op op);
/// A container mutation changes the receiver through operand 1 (a ref),
/// rather than publishing an updated handle as an instruction result.
bool isContainerMutation(Op op);

/// Resolve the static write provenance once. For a reference, the tier
/// supplies the provenance of the current reference at execution time.
enum class PostponedAccess : std::uint8_t { Local, External, Ref0, Ref1 };
PostponedAccess postponedAccess(const Design& design, const Instr& in);
template <class IsLocal> bool changesPostponedState(PostponedAccess access, IsLocal isLocal) {
    switch (access) {
        case PostponedAccess::Local: return false;
        case PostponedAccess::External: return true;
        case PostponedAccess::Ref0: return !isLocal(0);
        case PostponedAccess::Ref1: return !isLocal(1);
    }
    return true;
}
bool isObjectOp(Op op);
/// Whether the instruction ends a basic block.
bool isTerminator(Op op);
/// Whether the instruction writes the slot of its first operand
/// (SIR_SPEC.md 3.4, 5.3).
bool writesSlot(Op op);
/// Whether the terminator can suspend the process (SIR_SPEC.md 7.2). A
/// fork is a wait unless it is join_none.
bool isWait(const Instr& in);
/// Process kinds whose body may not contain wait instructions. The leading
/// edge wait of ff and ff-plain is held in the process's triggers, so the
/// body of those kinds has no waits either (SIR_SPEC.md 10, rule 5).
bool waitsForbidden(ProcessKind k);
/// Text name of a process kind (cont, comb, ff-plain, ...).
const char* kindName(ProcessKind k);
/// Text name of a slot kind (var, wire, ...).
const char* kindName(SlotKind k);
/// Text name of a subroutine kind (function, task, guard).
const char* kindName(SubroutineKind k);
/// Text name of a type-table kind (enum, struct.packed, ...).
const char* kindName(TypeEntryKind k);
/// Text name of an argument direction (input, output, ...).
const char* directionName(Direction d);
/// Text name of an edge (any, posedge, negedge, edge).
const char* edgeName(Edge e);

}  // namespace kirimasim::sir
