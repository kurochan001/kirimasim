// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The lowering of slang's elaborated design to SIR (private to front).
//
// lower.cpp handles modules, variables and procedures, lower_stmt.cpp the
// statements and lower_expr.cpp, with lower_select.cpp, lower_stream.cpp,
// lower_assign.cpp, lower_scan.cpp, lower_place.cpp and lower_system.cpp, the
// expressions. A construct that is not
// supported yet is reported as an error "unsupported: ... (not implemented
// yet)" (CLI.md 5) and the procedure that contains it is dropped; nothing
// is silently skipped.

#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <variant>
#include <vector>

#include "constraint_words.h"
#include "coverage_ranges.h"
#include "coverage_real.h"
#include "fsm_pragmas.h"
#include "kirimasim/front/front.h"
#include "kirimasim/sir/coverage_cross.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/sir/timescale.h"
#include "randsequence.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/Patterns.h"
#include "slang/ast/Statement.h"
#include "slang/ast/TimingControl.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/LiteralExpressions.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/statements/ConditionalStatements.h"
#include "slang/ast/statements/LoopStatements.h"
#include "slang/ast/statements/MiscStatements.h"
#include "slang/ast/symbols/BlockSymbols.h"
#include "slang/ast/symbols/CheckerSymbols.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/CoverSymbols.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/ParameterSymbols.h"
#include "slang/ast/symbols/SpecifySymbols.h"
#include "slang/ast/symbols/VariableSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/numeric/ConstantValue.h"
#include "slang/text/SourceLocation.h"
#include "slang/text/SourceManager.h"
#include "stack.h"
#include "subroutine_effects.h"

namespace slang::analysis {
class AnalysisManager;
}

namespace slang::driver {
class Driver;
}

namespace kirimasim::front {

namespace ast = slang::ast;

/// Gives a table of bindings back as it was.
template <class Table> class Restore {
public:
    explicit Restore(Table& table) : table_(table), previous_(table) {}
    ~Restore() { table_ = std::move(previous_); }
    Restore(const Restore&) = delete;
    Restore& operator=(const Restore&) = delete;

private:
    Table& table_;
    Table previous_;
};

/// Thrown after an "unsupported" error has been reported, to drop the
/// procedure being lowered.
struct Unsupported {};

/// Puts the config that the sources give among the driver's top modules,
/// as "<name>:config", which slang looks up among configs only (33.5.4,
/// CLI.md 2.1), or "<library>.<name>:config" in a library of a map. The
/// top configs are the configs of the sources that no other config uses
/// with "use <cell>:config" (33.4.2); configs in map files and in files
/// read as libraries are not counted. Without --top, the one top config;
/// a --top that names a module (not "<name>:config") is replaced by the
/// one top config whose design statement names that module, and stays
/// when none does. Where two or more fit, the standard does not say which
/// is meant: an error at the second goes to `diagnostics`, and the result
/// is false (UNSPECIFIED_BEHAVIOR.md N9). Called after the sources are
/// parsed and before the compilation is made.
bool chooseConfigTop(slang::driver::Driver& driver, std::string& diagnostics,
                     std::optional<InputError>& firstError);

/// Checks the names in the -L and -G options against the libraries and the
/// parameters of the top modules (CLI.md 2.1), as slang lets names pass that
/// it does not find. Adds one error for each option at fault and returns
/// their number.
std::size_t checkInputOptions(const slang::driver::Driver& driver,
                              slang::ast::Compilation& compilation, std::string& diagnostics,
                              std::optional<InputError>& firstError);

/// The final profile after nested argument files have been parsed (CLI.md 2.1).
bool compatibilityExtensions(const slang::driver::Driver& driver);

/// Gives slang its command line: the files and options in `args`, always
/// with the IEEE 1800-2023 version (CLI.md 2.1), and all of slang's work
/// on the calling thread, whose stack the driver sizes, not on slang's
/// thread pool (RUNTIME_ABI.md 5). False when slang rejects the options.
bool setUpDriver(slang::driver::Driver& driver, std::span<const std::string> args);

/// The time unit and precision of a scope; 1ns/1ns when nothing sets them.
sir::TimeScale timeScaleOf(const ast::Scope& scope);
/// The exponent of a slang time value: 1ns is -9, 100ps is -10.
int exponentOf(const slang::TimeScaleValue& v);
/// Whether a statement may wait (unknown statements count as waiting).
/// Whether a statement may wait; `suspends`: or suspend the process that runs it.
bool mayWait(const ast::Statement& s, bool suspends = true);
bool hasWaitingDpiExport(ast::Compilation& compilation);

/// The symbol a simple or hierarchical name refers to, or nullptr for any
/// other expression.
const ast::Symbol* namedSymbol(const ast::Expression& e);
/// What a ref port stands for: the variable, the element or the member that
/// the instance connects, to which a reference to the port is one (23.3.3.2).
/// nullptr for any other symbol.
const ast::Expression* refConnection(const ast::Symbol& s);
/// The element or the member that an expression names through a ref port, or
/// nullptr. The name of a port of a whole variable has the variable's slots
/// (Lowerer::joinReference), and needs no other expression.
const ast::Expression* refPart(const ast::Expression& e);
/// The vpiConstType (37.59) of a number or time literal, which its spelling
/// tells (VPI_SPEC.md, "Constants"), and 0 for any other expression.
std::int32_t literalKind(const ast::Expression& e);
/// Whether a symbol is a net of a user-defined nettype (6.6.7).
bool isNettypeNet(const ast::Symbol& symbol);
/// Whether a net is declared interconnect (6.6.8), and whether an expression
/// names such nets, which have no type of their own.
bool isInterconnect(const ast::Symbol& symbol);
bool namesInterconnect(const ast::Expression& e);
/// A named event (15.5), or a sequence instance, whose end points are one
/// (9.4.2.4).
bool isNamedEvent(const ast::Expression& e);
/// The symbol of a variable an expression names, as namedSymbol, and also a
/// property of the object a method runs on written `this.property` (8.11),
/// which names the same variable as the property's own name.
const ast::Symbol* ownSymbol(const ast::Expression& e);
/// Whether a name refers to something kept in a slot: a net, or a static
/// variable or argument (SIR_SPEC.md 3.3). Automatic variables live in
/// frames.
bool inSlot(const ast::Symbol& s);

/// A variable, or a formal argument of a subroutine (also a variable).
bool isVariable(const ast::Symbol& s);
sir::Edge edgeOf(ast::EdgeKind k);
bool isDynamicContainer(const ast::Type& type);
/// Whether the type is an unpacked array of a fixed size (7.4.2).
bool isFixedArray(const ast::Type& type);
/// Whether a selector names the last element, `$` (7.10.1), of the container
/// it selects from.
bool namesLast(const ast::Expression& selector);
/// Whether e gives the value that a variable of its type would hold, and the
/// bound of a queue in that type can drop elements (7.10.5): a cast (6.24.1)
/// or an assignment pattern with a type (10.9). Every walk through the
/// conversions around an array stops here. The bound of an implicit
/// conversion is applied by the variable assigned to, which a ref formal
/// may know better (VALUE_SEMANTICS.md 7.4).
bool appliesBounds(const ast::Expression& e);
/// Whether a conversion that the source does not write goes between containers
/// that differ only in the bounds of queues (6.22.2). It changes no value: the
/// variable assigned to applies its own bounds (7.10.5).
bool changesOnlyBounds(const ast::Expression& e);
bool expressionHasSideEffects(const ast::Expression& expression,
                              SubroutineEffects* effects = nullptr);
/// Whether an expression changes something itself, its operands aside.
bool changesItself(const ast::Expression& expression, SubroutineEffects* effects);
/// The elements of an assignment pattern of any of its three forms, in
/// order: slang expands the defaults and the names of a structured one;
/// a replicated one repeats its elements its constant count of times
/// (10.9.1), or gives nothing when the count is not known.
std::vector<const ast::Expression*> patternElements(const ast::Expression& e);
/// Whether e is an assignment pattern.
bool isPattern(const ast::Expression& e);
/// The parts of a net_lvalue that is made of others (A.8.5), the most
/// significant first: the operands of a concatenation, or the lvalues of
/// the elements of an assignment pattern bound as an lvalue, which name
/// their bits in order as a concatenation of them does (10.11). Empty for
/// any other expression.
std::vector<const ast::Expression*> netLvalueParts(const ast::Expression& e);
/// The variable of which `e` is the whole or a selected part, or null.
const ast::Symbol* selectedVariable(const ast::Expression& e);
/// The lvalue an output or inout argument, or an output port connection,
/// names. slang binds one as an assignment to the lvalue of the formal,
/// an empty argument under the conversions to the lvalue's type; the copy
/// back is that assignment (SIR_SPEC.md 8, 4.9.7). Anything else is
/// returned as it is.
const ast::Expression* outputPlace(const ast::Expression* e);

/// The type of the value that an output connection takes from the port, or
/// null when `e` is not the assignment that slang makes of one.
const ast::Type* outputValueType(const ast::Expression& e);

/// The instance whose body `scope` is: of a module, interface or program, or
/// of a checker (clause 17). Null for any other scope.
const ast::InstanceSymbolBase* instanceOfBody(const ast::Symbol& scope);

/// The signals that the ports of a module connect, in order: a port made of
/// several, ".p({a, b})", gives each of them (23.2.2.1).
std::vector<const ast::PortSymbol*> connectedPorts(const ast::InstanceBodySymbol& body);
/// The net or variable of its module that a port stands for, whole or in part
/// (23.2.2.1); nullptr when it is made of several.
const ast::Symbol* portSymbol(const ast::PortSymbol& port);
/// The expression of a port that stands for a part of a net or variable or for
/// several of them (23.2.2.1, 23.2.2.2); nullptr for one that is a whole one.
const ast::Expression* portPart(const ast::PortSymbol& port);
/// The net or variable that a port is the whole of; nullptr for any other.
const ast::Symbol* wholePortSymbol(const ast::PortSymbol& port);
/// The net or variable that an expression names, whole or a part of it chosen
/// by selects and members; nullptr for any other expression.
const ast::Symbol* selectedSymbol(const ast::Expression& e);
/// A signal of a port in an extended VCD (WAVEFORM.md 9): of the module's own
/// net or variable `symbol`, or of the bits that `expression` names.
struct DumpedSignal {
    std::string_view name;
    ast::ArgumentDirection direction;
    const ast::Type* type;
    const ast::Expression* expression;
    const ast::Symbol* symbol;
};
/// The range that a waveform gives a value of the type: "[msb:lsb]", or
/// nothing (WAVEFORM.md 2).
std::string dumpRange(const ast::Type& type);

/// An unpacked-array element access: the array (a variable, a net or a
/// member of an unpacked structure) and the index expressions, outermost
/// dimension first.
struct ArrayAccess {
    const ast::Expression* base = nullptr;
    std::vector<const ast::Expression*> indices;
};
std::optional<ArrayAccess> arrayAccess(const ast::Expression& e);

/// The SIR kind of a net (SIR_SPEC.md 3.1), or nullopt for the kinds not
/// supported yet: interconnect.
std::optional<sir::SlotKind> netKindOf(const ast::NetSymbol& n);

/// Table 23-1, shared by whole-net collapse and partial identity components.
sir::SlotKind mergeNetKinds(sir::SlotKind internal, sir::SlotKind external);
/// Whether a net of this kind has a value or a charge of its own.
bool hasOwnValue(sir::SlotKind kind);

/// An unpacked structure, or an unpacked tagged union, whose storage is that
/// of a structure of its tag and its members (SIR_SPEC.md 4.8): the one
/// place that says what parts they have, and in which order.
class Record {
public:
    struct Part {
        const ast::FieldSymbol* field = nullptr;  ///< Null for the tag.
        const ast::Type* type = nullptr;
        const ast::Type& getType() const { return *type; }
        std::string_view name() const { return field != nullptr ? field->name : "$tag"; }
        /// A member's own initial value, which only structures have (7.2.2).
        const ast::Expression* getInitializer() const {
            return field != nullptr ? field->getInitializer() : nullptr;
        }
    };

    explicit Record(const ast::UnpackedStructType& type) : type_(&type), fields_(type.fields) {}
    explicit Record(const ast::UnpackedUnionType& type);

    /// The tag, if any, then the members that hold a value, in declaration
    /// order.
    std::vector<Part> parts() const;
    /// The members as they are declared, void ones too.
    std::span<const ast::FieldSymbol* const> fields() const { return fields_; }
    /// The tag's type, in the first leaf; null for a structure.
    const ast::Type* tag() const { return tag_; }
    const ast::Type& type() const { return *type_; }

private:
    const ast::Type* type_;
    std::span<const ast::FieldSymbol* const> fields_;
    const ast::Type* tag_ = nullptr;
};
/// Whether a type is a union that is neither packed nor tagged, which is one
/// vector (SIR_SPEC.md 4.5).
bool isOverlay(const ast::Type& type);
/// The bits that a value of a type takes in such a union, without gaps, and
/// where a member of a structure or a union begins in them (SIR_SPEC.md 4.5);
/// 0 for a type that none can have.
std::uint64_t overlaidBits(const ast::Type& type);
std::uint64_t overlaidStart(const ast::FieldSymbol& member, const ast::Type& container);
/// The innermost expression of such a type that `part` names a member of,
/// directly or through structures and fixed-size arrays; null for any other.
const ast::Expression* overlayAround(const ast::Expression& part);
const ast::Type& firstMember(const ast::Type& overlay);
/// Whether a type is such a union or has one in it.
bool hasOverlay(const ast::Type& type);
/// The bits that a fixed-size type has in a stream (11.4.14.1): of such a
/// union, those of its first member.
std::uint64_t streamWidth(const ast::Type& type);
/// Whether a value of the type holds class handles: how many bits it has in a
/// stream depends on the objects (11.4.14.1).
bool holdsHandles(const ast::Type& type);
/// Whether every value of the type has the same number of bits.
bool hasStaticBits(const ast::Type& type);
/// The unpacked structure or tagged union that a type is.
std::optional<Record> recordOf(const ast::Type& t);
/// The unpacked structure or tagged union that a type is, or that a
/// fixed-size unpacked array (of any dimensions) has as its elements.
std::optional<Record> recordElement(const ast::Type& t);
/// The same of a type that is known to have one.
Record theRecord(const ast::Type& t);
/// Whether a value contains an event, including array and unpacked-structure leaves.
bool hasEventLeaves(const ast::Type& t);
/// One container around the structure of a dynamic container of unpacked
/// structures, outermost first (SIR_SPEC.md 4.2).
struct ContainerLevel {
    enum class Kind { Queue, DynArray, Assoc } kind;
    const ast::Type* key = nullptr;  ///< The index type of an associative array.
    std::uint32_t bound = 0;         ///< A queue's bound; 0 for none.
};
/// An innermost member of an unpacked structure: its path from the
/// structure (".a.b"), its type, and the dimensions of the arrays of
/// structures around it, outermost first (SIR_SPEC.md 4.2). Anything else
/// is its own one leaf. leafStorage says what holds one.
struct Leaf {
    std::string path;
    const ast::Type* type = nullptr;
    std::vector<sir::ArrayDim> dims;
    /// Of a member of a structure in dynamic containers: these, outermost
    /// first, and the dimensions of the fixed-size arrays around them. The
    /// leaf is then one container, and `dims` are of arrays in its element.
    std::vector<ContainerLevel> levels = {};
    std::vector<sir::ArrayDim> outside = {};
    /// An enclosing member declaration supplies this leaf's initial value: in
    /// a container that of an element, and `filled` that of the container.
    bool initialized = false;
    bool filled = false;
    /// The same for a container inside an element of the outermost one.
    bool preset = false;
    /// When initialized, that value: the leaf's part of the structure's
    /// default value (7.2.2; slang's UnpackedStructType::getDefaultValue),
    /// held by the compilation. Null when slang did not fold the member's
    /// initializer to a constant, and when an initializer of an array of
    /// structures gives it, as that array's elements have no one value.
    const slang::ConstantValue* value = nullptr;
    /// When initialized, that it is the default value of a union's own type
    /// (7.3) and no enclosing declaration that gives the value.
    bool own = false;
    /// Whether the leaf is random in a structure that is, and how: every member
    /// on the way to it is declared rand, or the last one randc (18.4).
    ast::RandMode random = ast::RandMode::Rand;
    /// Whether a declaration gives what holds the leaf its initial value.
    [[nodiscard]] bool given() const { return levels.empty() ? initialized : filled; }
};
/// The leaves of a type, in declaration order (SIR_SPEC.md 4.2). `value` is
/// the constant that an enclosing member declaration gives `t`, if any.
void structLeaves(const ast::Type& t, const std::string& prefix, std::vector<Leaf>& out,
                  const std::vector<sir::ArrayDim>& outer = {}, bool initialized = false,
                  const slang::ConstantValue* value = nullptr,
                  ast::RandMode random = ast::RandMode::Rand);
/// The element type of a fixed-size unpacked array (of any dimensions), its
/// dimensions added to `dims` outermost first; any other type is itself.
const ast::Type& arrayElement(const ast::Type& type, std::vector<sir::ArrayDim>& dims);
/// The number of leaves of a type: 1 unless it is an unpacked structure, or a
/// fixed-size array or a dynamic container of them.
std::uint32_t leafCount(const ast::Type& t);
/// Whether a value of a type is kept leaf by leaf (SIR_SPEC.md 4.2): that of
/// such a type, however many leaves it has.
bool inLeaves(const ast::Type& t);
/// The number of leaves before member f of a structure.
std::uint32_t leafOffset(const Record& st, const ast::FieldSymbol& f);
/// Whether an unpacked structure type gives some member a default value
/// (7.2.2), itself or in a nested structure, or an untagged union its first
/// member (7.3). memberDefaults gives a variable of the type these values.
bool hasMemberDefaults(const ast::Type& t);
/// The structure of a dynamic container of unpacked structures, with the
/// containers around it; nothing for any other type.
std::optional<Record> recordContainer(const ast::Type& t,
                                      std::vector<ContainerLevel>* levels = nullptr);
/// Whether a type is the built-in std::process class (SCHEDULER_SPEC.md 10.6),
/// the one built-in class kirimasim supports (SIR_SPEC.md 7.7).
bool isProcessClass(const ast::Type& t);
/// process::suspend (9.7).
bool isProcessSuspend(const ast::SubroutineSymbol& sub);
/// std::semaphore, and the element type of a typed std::mailbox (else nullptr),
/// built-in classes of SIR_SPEC.md 7.8, and the class that a
/// std::weak_reference refers to (8.30; else nullptr). isRuntimeClass is any
/// of the built-in classes.
bool isSemaphoreClass(const ast::Type& t);
const ast::Type* mailboxElement(const ast::Type& t);
/// A mailbox without a type parameter, which takes messages of any type (15.4.9).
bool isUntypedMailbox(const ast::Type& t);
const ast::Type* weakTarget(const ast::Type& t);
bool isRuntimeClass(const ast::Type& t);
/// Whether two operands that are type operators name matching types (6.22.1,
/// 6.23), which elaboration decides; nullopt when they are not both types.
std::optional<bool> matchingTypes(const ast::Expression& a, const ast::Expression& b);
/// The declaration that a constraint block overrides, or itself (18.5.2).
const ast::ConstraintBlockSymbol& firstDeclaration(const ast::ConstraintBlockSymbol& block);

/// A value: an operand (a temp or a constant) and its type.
struct Val {
    sir::Operand op;
    sir::Type type;
};

/// Calls f on every element of type T (an instance or a primitive
/// instance) of an array of instances, the elements of nested arrays
/// included, in order (23.3.2, 28.3.6).
template <typename T, typename F>
void forEachArrayElement(const ast::InstanceArraySymbol& a, F&& f) {
    for (const ast::Symbol* e : a.elements) {
        if (e->kind == ast::SymbolKind::InstanceArray)
            forEachArrayElement<T>(e->as<ast::InstanceArraySymbol>(), f);
        else if (T::isKind(e->kind))
            f(e->as<T>());
    }
}

class Lowerer {
    friend class ObjectModel;
    friend class ExpressionJudge;

public:
    Lowerer(const slang::SourceManager& sm, slang::analysis::AnalysisManager& analysis,
            int precision, const CompileOptions& options, bool compatibility)
        : sm_(sm), analysis_(analysis), precision_(precision), codeKinds_(options.codeKinds),
          codeScopes_(options.codeScopes), condX_(options.condX), initValues_(options.initValues),
          omitConcurrentAssertions_(options.omitConcurrentAssertions),
          timingChecks_(options.timingChecks), negativeTimingChecks_(options.negativeTimingChecks),
          vpiDelays_(options.vpiDelays), pulses_(options.pulses), implicitFinish_(compatibility),
          isPublic_(options.isPublic) {}

    void lower(const ast::RootSymbol& root);
    void preservePortSlots();
    /// The ports of the top-level instances (front.h, TopPort).
    std::vector<TopPort> topPorts(const ast::RootSymbol& root);
    void buildForeignReflection();
    /// The named blocks of a task or a function, which are scopes (37.12).
    /// Every row of `foreignObjects` goes in by reflect(), which keeps the first
    /// of each name for reflected().
    void reflect(sir::ForeignObject row);
    bool reflectShape(sir::ForeignObject& row, const ast::Type& type);
    std::uint32_t reflectStructure(const sir::ForeignObject& place, const ast::Type& type,
                                   const std::string& name, std::vector<sir::ArrayDim> dims,
                                   sir::SlotId first, std::uint32_t containers = 0);
    std::string storedName(const ast::ValueSymbol& symbol, sir::SlotId first) const;
    std::string objectName(const ast::ValueSymbol& symbol, sir::SlotId first) const;
    std::string wholeObject(const ast::Symbol& symbol) const;
    static bool reflectable(const sir::Type& type);
    sir::ForeignObject* reflected(const std::string& name);
    void reflectBlocks(const ast::Scope& scope, const std::string& parent, sir::TimeScale scale);
    /// What the parts of an expression are in the function of the whole.
    // kirimasim: unordered-ok looked up only
    using Parts = std::unordered_map<const ast::Expression*, Val>;
    /// The rows of the VPI object model (object_model.cpp).
    void buildObjectModel(const ast::RootSymbol& root);
    /// The part of it that finds the members of structures by name.
    void buildStructureTypes(const ast::RootSymbol& root);
    /// What an expression that an application reaches is.
    struct Judgement {
        /// The state of the design alone gives it, outside any process: it
        /// names nothing automatic, no property of `this` and nothing of an
        /// attempt of an assertion.
        bool state = true;
        /// All of it may be evaluated whenever a part of it is wanted: that
        /// changes nothing, executes no statement and cannot fail.
        bool harmless = true;
        /// Evaluating it also changes something (37.3.5).
        bool effects = false;
    };
    // kirimasim: unordered-ok looked up only
    using Judgements = std::unordered_map<const ast::Expression*, Judgement>;
    /// Judges an expression and every part of it, in one walk.
    void judge(const ast::Expression& e, Judgements& into);
    /// The instance, or the row of the package, that a scope is in.
    std::optional<sir::InstanceId> instanceAround(const ast::Scope& scope) const;
    /// The function that gives this value, for a complete design; none for an
    /// expression without one (lower_vpi_value.cpp). A `$` in it is the last
    /// index of the queue.
    sir::SubroutineId stateFunction(const ast::Expression& e, const ast::Scope& scope,
                                    sir::InstanceId instance, Parts* parts,
                                    const ast::Expression* queue);
    sir::SubroutineId valueFunction(sir::Type type, slang::SourceLocation at,
                                    const ast::Scope& scope, sir::InstanceId instance, Parts* parts,
                                    slang::function_ref<Val()> value);
    /// The function of what a continuous assignment with a delay drives now
    /// (37.47): what its process has written to the target.
    sir::SubroutineId drivenFunction(const ast::Symbol& assign, const ast::Expression* target,
                                     const ast::Scope& scope, sir::InstanceId instance);
    void reflectParameters(const ast::Scope& scope, const std::string& name, sir::TimeScale scale);
    void prepareForeignNets();
    void setForeignRoutines(std::span<const ForeignRoutine> routines, bool enabled = false) {
        foreignEnabled_ = enabled || !routines.empty();
        foreignRoutines_ = routines;
    }
    std::optional<Val> lowerForeignCall(const ast::CallExpression&, slang::SourceLocation);

    sir::Design takeDesign() { return std::move(design_); }
    const std::string& diagnostics() const { return diags_; }
    const std::optional<InputError>& firstError() const { return firstError_; }
    std::size_t numErrors() const { return numErrors_; }
    std::size_t numWarnings() const { return numWarnings_; }

    // --- Used by the statement and expression lowering. ---

    /// Reports an unsupported construct and throws Unsupported.
    [[noreturn]] void unsupported(slang::SourceLocation sl, std::string_view what);
    /// Reports an unsupported construct without throwing.
    /// `name`, if any, is the diagnostic's kirima- name, printed after it.
    /// `note`, if any, follows on a line of its own at the same place.
    void report(slang::SourceLocation sl, std::string_view what, std::string_view name = {},
                std::string_view note = {});
    /// Reports an error in the design that slang does not find, with a note
    /// at `noteAt` if it is valid, and throws Unsupported, which drops the
    /// procedure.
    [[noreturn]] void error(slang::SourceLocation sl, std::string_view what,
                            slang::SourceLocation noteAt = {}, std::string_view note = {});
    /// Reports such an error once for each place and message, and throws:
    /// for a declaration that is lowered again at each use when it fails.
    [[noreturn]] void declarationError(slang::SourceLocation sl, std::string_view what);
    /// Reports such an error without throwing.
    void reportError(slang::SourceLocation sl, std::string_view what,
                     slang::SourceLocation noteAt = {}, std::string_view note = {});
    /// Stops lowering with an error at sl when the stack of this thread is
    /// nearly used up (RUNTIME_ABI.md 5). Each step of the recursion over
    /// the syntax, lowerStatement and lowerExpr, calls it first.
    void checkStack(slang::SourceLocation sl) {
        if (stack_.nearlyUsedUp()) error(sl, "nested too deeply for the stack of this thread");
    }
    /// Reports a warning, once for each source position however many
    /// instances lower it.
    void warning(slang::SourceLocation sl, std::string_view what);
    /// $sscanf and $value$plusargs: system functions with output arguments
    /// (SIR_SPEC.md 8).
    Val lowerJobQueue(const ast::CallExpression& call, slang::SourceLocation sl);
    void lowerLogicArray(const ast::CallExpression& call, slang::SourceLocation sl);
    /// The ticks of the caller's time unit, for `name`.
    std::uint64_t ticksPerUnit(const std::string& name, slang::SourceLocation sl);
    Val lowerScanCall(const ast::CallExpression& call, sir::Type rt, slang::SourceLocation sl);
    Val lowerFreadMemory(const ast::CallExpression& call, sir::Type rt, slang::SourceLocation sl);
    sir::SourceLoc loc(slang::SourceLocation sl);

    /// The SIR value type of a slang type; unsupported for anything other
    /// than integral types of 1 to 64 bits.
    sir::Type typeOf(const ast::Type& t, slang::SourceLocation sl);
    /// What holds a leaf in a slot, in a frame variable and in a class
    /// property, and what passes it to a subroutine: the one place that
    /// says so.
    struct LeafStorage {
        sir::Type type;
        std::vector<sir::ArrayDim> dims;
        sir::TypeId declType{sir::kNone};
    };
    LeafStorage leafStorage(const Leaf& leaf, slang::SourceLocation sl);
    /// A class of the source, one of std that the runtime has, or a made one.
    bool supportedClass(const ast::ClassType& type) const;
    // Canonical class discovery precedes executable lowering.
    // A class without a place in the source is reported at `use`.
    sir::ClassId classOf(const ast::Type& type, slang::SourceLocation use = {});
    /// The fields that hold the messages of a mailbox: a queue, or one for
    /// each member when they are unpacked structures (SIR_SPEC.md 4.2, 7.8).
    std::vector<sir::ClassField> messageFields(const ast::Type& element, slang::SourceLocation sl);
    /// A type of the messages of untyped mailboxes, and the field of the
    /// mailbox that holds those of a type equivalent to it (SIR_SPEC.md 7.8).
    struct MessageKind {
        const ast::Type* type;
        std::uint32_t field;
    };
    std::vector<MessageKind> messageKinds_;
    std::size_t messageKind(sir::ClassId mailbox, const ast::Type& type, slang::SourceLocation sl);
    /// The value of null before anything says which handle it is.
    Val nullHandle();
    void discoverClasses(const ast::RootSymbol& root);
    void lowerClassMembers(std::size_t index);
    void lowerClasses(std::vector<std::size_t>& filled);
    /// Slots [from, to) of class c's table of virtual methods.
    void fillVirtualTable(std::size_t c, std::size_t from, std::size_t to);
    void checkClassExecutionSupport();
    sir::VirtualSlotId virtualSlotOf(const ast::SubroutineSymbol& method);
    Val classReceiver(slang::SourceLocation sl);
    /// Whether the body has a `this` that classReceiver gives.
    bool hasClassReceiver() const;
    /// Evaluate a class-reference prefix without adding implicit sensitivity (6.3).
    Val lowerClassReference(const ast::Expression& expression);
    Val lowerClassNew(const ast::NewClassExpression& expression);
    Val lowerValueCast(const ast::CallExpression& call, bool required);
    /// The result of a $cast that fails for its types alone, which still
    /// evaluates its source.
    Val lowerImpossibleCast(const ast::CallExpression& call, bool required);
    /// The result of any $cast that fails.
    Val failedCast(const ast::CallExpression& call, bool required);
    Val lowerClassCast(const ast::CallExpression& call, bool required);
    /// The call of the base class's constructor, written or implied.
    void lowerBaseConstruction(const ast::ClassType& type, const ast::Type& base,
                               slang::SourceLocation sl);
    void beginClassConstructor(const ast::ClassType& type, slang::SourceLocation sl);
    void implicitConstructor(sir::ClassId id);
    /// Where a class is, for what front makes for it.
    slang::SourceLocation declaredAt(const ast::ClassType& type) const;
    // Constrained randomization (RANDOMIZE_SPEC.md; SIR_SPEC.md 5.11), in lower_random.cpp.
    /// A construct outside the first slice: kirima-constraint-unsupported
    /// (UNSPECIFIED_BEHAVIOR.md K4), reported at its place.
    void reportConstraintUnsupported(slang::SourceLocation sl, std::string_view what);
    [[noreturn]] void constraintUnsupported(slang::SourceLocation sl, std::string_view what);
    /// What keeps a property from being a random variable, or nothing.
    std::string_view randomLimit(const ast::ClassPropertySymbol& property);
    /// Whether a random variable can have values of the type.
    static bool randomValue(const sir::Type& type);
    /// Whether a rand property can be a random variable; notes it otherwise.
    bool randomProperty(const ast::ClassPropertySymbol& property, sir::ClassId owner);
    /// A construct outside the first slice in a class, reported when the
    /// class's randomization is reached (ensureConstraintBlocks), so that
    /// a class that is never randomized does not stop the compilation.
    void noteRandomUnsupported(sir::ClassId owner, slang::SourceLocation sl, std::string what);
    /// The items of a class's blocks and its state fields, once.
    void ensureConstraintBlocks(sir::ClassId id);
    static std::vector<const ast::Expression*> checkedAccesses(const ast::Expression& expr);
    struct StateField {
        const ast::Expression* expr;
        const ast::Symbol* thisVar;
        std::uint32_t field;
        const ast::ForeachConstraint* loop = nullptr;
        const ast::ElementSelectExpression* selection = nullptr;
        std::vector<const ast::Expression*> checks;  ///< Checked receivers and selects, inside out.
        std::uint32_t validField = sir::kNone;
        bool matchObject = false;
    };
    std::pair<Val, Val> captureCheckedState(const ast::Expression& expr,
                                            std::span<const ast::Expression* const> checks,
                                            slang::SourceLocation sl);
    void captureLoopState(const StateField& state, sir::ClassId owner, const Val& object,
                          slang::SourceLocation sl);
    /// A loop variable of an item of a constraint: its number and type, and
    /// for a loop that counts the elements of a range, that range.
    struct LoopVariable {
        std::uint32_t number = 0;
        sir::Type type;
        std::optional<slang::ConstantRange> range;
    };
    /// An index of a place: an expression, or a loop variable if it has none.
    struct ConstraintIndex {
        const ast::Expression* selector = nullptr;
        LoopVariable variable;
    };
    /// What a name in a constraint is: a field path from the randomized
    /// object (through rand handles), with the indices of each field, or the
    /// k-th variable of std::randomize.
    struct ConstraintName {
        std::vector<sir::ClassFieldId> path;
        std::vector<std::vector<ConstraintIndex>> indices;   ///< One entry for each field.
        const ast::ClassPropertySymbol* property = nullptr;  ///< That of the last field.
        std::optional<std::uint32_t> variable;
        /// A static random variable, which has no path: the slot of its first leaf.
        std::optional<sir::SlotId> slot;
        /// Inline: the row holding `handle == object` for this path.
        std::optional<sir::ConstraintExprId> handleMatch;
        bool random = false;
        bool iterated = false;  ///< Of the element of a reduction.
        sir::Type type;
        /// Inline: what the name is when that handle is of another object: the
        /// next handle on the way can be that of the randomized object.
        std::vector<ConstraintName> others;

        bool indexed() const;
        bool selectsOnTheWay() const;
    };
    /// How the names of a constraint resolve, and where its rows go.
    struct ConstraintScope {
        enum class Kind : std::uint8_t { Class, Inline, Variables } kind = Kind::Class;
        /// Class: the class of the block; Inline: the object's static class.
        sir::ClassId owner{sir::kNone};
        const ast::Symbol* thisVar = nullptr;  ///< The block's `this`.
        /// Whether a property named alone is the randomized object's: in its
        /// class's blocks and in `randomize() with` inside its methods, not
        /// in `obj.randomize() with`, whose object is named through thisVar.
        bool implicitThis = true;
        std::vector<const ast::Symbol*> variables;  ///< Those of std::randomize.
        /// Inline: the properties of the object that stand for them, if one does.
        std::vector<const ast::ClassPropertySymbol*> members;
        enum class ArgumentKind : std::uint8_t { State, Handle, Aggregate };
        struct Argument {
            const ast::Expression* expr;
            std::vector<const ast::Expression*> checks;
            ArgumentKind kind = ArgumentKind::State;
            std::uint32_t index = 0;
            std::uint32_t validIndex = sir::kNone;
            std::optional<Val> value;  ///< One that is there already, without an expression.
        };
        std::vector<Argument> arguments;  ///< Inline, Variables: captured operands.
        /// The operands of the caller's arrays and structures, one for each value.
        std::vector<std::pair<const ast::Symbol*, std::vector<sir::ConstraintExprId>>> aggregates;
        std::uint32_t argumentCount = 0;
        /// Inline: the object bound once before pre_randomize (18.7).
        std::optional<Val> object;
        std::vector<std::pair<const ast::Expression*, sir::ConstraintExprId>> handleMatches;
        std::vector<sir::ConstraintOrder> orders;
        /// The variables of the foreach around the expression, outermost first,
        /// and the loop that each of them has in the item.
        struct Loop {
            const ast::Symbol* symbol;
            LoopVariable variable;
            /// The foreach over a whole array, which a snapshot of the state
            /// goes over too.
            const ast::ForeachConstraint* simple = nullptr;
        };
        std::vector<Loop> loops;
        std::vector<sir::ConstraintLoop> loopPaths;
        std::vector<StateField> inlineStates;
        std::vector<sir::ClassFieldId> named;  ///< Inline: the call's variables (18.11).
        /// The priorities so far, of the soft items and of `disable soft` (18.5.13).
        std::uint32_t softs = 0;
        /// The array reductions around the expression, outermost first
        /// (18.5.7.2): the iterator, and the element that it stands for.
        struct Iteration {
            const ast::Symbol* item;
            ConstraintName element;
            LoopVariable variable;
        };
        std::vector<Iteration> iterations;
        /// Whether a function reads what a handle leads to as of the state,
        /// for when it is not that of the randomized object (18.7).
        bool asState = false;
        /// The row of `this` for the functions of the constraints (18.5.11).
        std::optional<sir::ConstraintExprId> receiver;
    };
    void captureArguments(const ConstraintScope& scope, const std::optional<Val>& object,
                          std::vector<sir::Operand>& operands, slang::SourceLocation sl);
    // The names in constraints and their loops, in lower_constraint_names.cpp.
    std::optional<ConstraintName> constraintName(const ast::Expression& e, ConstraintScope& scope);
    void describe(ConstraintName& name, const ast::Type& type, const ConstraintScope& scope) const;
    sir::ConstraintExprId indexRow(const ConstraintIndex& index, std::optional<sir::Type> key,
                                   ConstraintScope& scope);
    sir::ConstraintExprId placeRow(const ConstraintName& name, sir::ConstraintExpr::Kind kind,
                                   ConstraintScope& scope);
    sir::ConstraintExprId valueRow(const ConstraintName& name, ConstraintScope& scope);
    sir::ConstraintExprId loopRow(const LoopVariable& variable);
    static std::uint32_t nextLoop(const ConstraintScope& scope);
    std::pair<sir::ConstraintLoop, LoopVariable> dimensionLoop(const ConstraintName& name,
                                                               std::uint32_t number,
                                                               ConstraintScope& scope,
                                                               slang::SourceLocation sl);
    std::size_t enterForeach(const ast::ForeachConstraint& f, ConstraintScope& scope,
                             slang::SourceLocation sl);
    const ast::Expression& elementOf(const ast::Expression& array, const ast::ValueSymbol& index);
    /// The elements of an array in the list of an inside: the row of one, and
    /// the loops over the dimensions with their numbers, outermost first.
    struct ElementList {
        sir::ConstraintExprId element;
        std::vector<std::pair<std::uint32_t, sir::ConstraintLoop>> loops;
    };
    ElementList elementList(const ast::Expression& array, ConstraintScope& scope);
    /// The select on the way to a value whose index a random variable decides:
    /// the outermost of them, or none.
    const ast::ElementSelectExpression* randomSelect(const ast::Expression& e,
                                                     ConstraintScope& scope);
    const ast::Expression& withIndex(const ast::Expression& e,
                                     const ast::ElementSelectExpression& select,
                                     const ast::ValueSymbol& index);
    std::optional<sir::ConstraintExprId> chosenRow(const ast::Expression& e,
                                                   ConstraintScope& scope);
    /// An index as an s2<64>, and whether it is one, if its type has others.
    std::pair<sir::ConstraintExprId, std::optional<sir::ConstraintExprId>>
    positionRow(const ast::Expression& index, ConstraintScope& scope);
    sir::ConstraintExprId elementListRow(const ElementList& list, sir::ConstraintExprId element);
    sir::ConstraintExprId dynamicSizeRow(const ast::ForeachConstraint& f, std::size_t dimension,
                                         ConstraintScope& scope, slang::SourceLocation sl);
    sir::ConstraintExprId precedesRow(std::span<const LoopVariable> before,
                                      std::span<const LoopVariable> after,
                                      slang::SourceLocation sl);
    std::pair<sir::ConstraintExprId, sir::ConstraintExprId>
    sliceRows(const ast::RangeSelectExpression& slice, ConstraintScope& scope,
              slang::SourceLocation sl);
    sir::ConstraintExprId fieldDomain(sir::ClassFieldId field, const ast::Type& type,
                                      slang::SourceLocation sl);
    static bool readsKeys(const ast::CallExpression& call);
    static bool hasIterator(const ast::CallExpression& call);
    sir::ConstraintExprId
    matchedRow(const ConstraintName& name, sir::ConstraintExprId otherwise,
               slang::function_ref<sir::ConstraintExprId(const ConstraintName&)> made);
    std::optional<sir::ConstraintExprId> sizeRow(const ast::CallExpression& call,
                                                 ConstraintScope& scope);
    static bool snapshotOf(const ast::Expression& e, std::uint32_t loop,
                           const ConstraintScope& scope);
    bool integralOperation(const ast::Expression& e);
    sir::ConstraintExprId movingSelectRow(const ast::Expression& e, const ast::Expression& value,
                                          const ast::Expression& index, std::int64_t offset,
                                          ConstraintScope& scope);
    static bool readsIteration(const ast::Expression& e, const ConstraintScope& scope);
    std::optional<sir::ConstraintExprId> constraintHandleMatch(const ast::Expression& handle,
                                                               ConstraintScope& scope);
    /// The loops of foreach whose variables an expression reads.
    static std::vector<std::uint32_t> loopsRead(const ast::Expression& e,
                                                const ConstraintScope& scope);
    /// The index of the element of an array reduction, or nothing.
    std::optional<sir::ConstraintExprId> iterationRow(const ast::Expression& e,
                                                      const ConstraintScope& scope);
    /// An array reduction method over an array of the object (18.5.7.2).
    std::optional<sir::ConstraintExprId> reductionRow(const ast::CallExpression& call,
                                                      ConstraintScope& scope);
    /// The bounds of a value range of `inside` or `dist` (11.4.13).
    std::pair<sir::ConstraintExprId, sir::ConstraintExprId>
    rangeRows(const ast::ValueRangeExpression& range, sir::ConstraintExprId subject,
              ConstraintScope& scope);
    /// Whether an expression reads a random variable; or with `outsideCalls`,
    /// one that is no argument of a function of the design, or an element of a
    /// reduction.
    bool readsRandom(const ast::Expression& e, ConstraintScope& scope, bool outsideCalls = false);
    bool namedRandom(sir::ClassFieldId field, const ast::ClassPropertySymbol& property,
                     const ConstraintScope& scope) const;
    /// The parts of a property that a random variable can be: itself, or the
    /// members of an unpacked structure that are declared rand, each with its
    /// type (18.4) and its place among the leaves of the property.
    struct RandomPart {
        std::uint32_t leaf;
        const ast::Type* type;
        bool cyclic;
    };
    std::vector<RandomPart> randomParts(const ast::ClassPropertySymbol& property) const;
    /// The fields that hold them.
    struct RandomLeaf {
        sir::ClassFieldId field;
        const ast::Type* type;
        bool cyclic;
    };
    std::vector<RandomLeaf> randomLeaves(const ast::ClassPropertySymbol& property) const;
    /// The static random variables that a class declares (18.4), which are in
    /// slots: one for all its objects.
    std::vector<sir::StaticRandom> declareStaticRandom(const ast::ClassType& type, sir::ClassId id);
    /// The random variables of a static property: the slot of its first leaf,
    /// and those of its leaves that can be random.
    struct StaticRandoms {
        sir::SlotId first;
        std::vector<sir::StaticRandom> variables;
    };
    StaticRandoms makeStaticRandoms(const ast::ClassPropertySymbol& property);
    static std::string_view staticRandomLimit(std::span<const RandomPart> parts);
    /// Null for a property that is not static, or that is neither declared rand
    /// nor named by a call.
    const StaticRandoms* staticRandoms(const ast::ClassPropertySymbol& property);
    /// Those of `count` leaves of a static property from `first` on.
    std::vector<sir::StaticRandom> staticRandom(const ast::ClassPropertySymbol& property,
                                                std::uint32_t first, std::uint32_t count);
    /// The name of a static random variable, or nothing for another property.
    std::optional<ConstraintName> staticName(const ast::Symbol& symbol);
    /// rand_mode() of a static property, or of a member of one.
    Val lowerStaticMode(const ast::CallExpression& call, const ast::ClassPropertySymbol& property,
                        std::uint32_t member, slang::SourceLocation sl);
    void writeStaticMode(const sir::StaticRandom& variable, const Val& on,
                         slang::SourceLocation sl);
    void declareCycle(sir::ClassDescriptor& cls, const RandomLeaf& leaf, slang::SourceLocation sl);
    /// Notes the properties that a call of randomize() names and that are not rand.
    void discoverNamedVariables(const ast::CallExpression& call);
    /// Checks a constraint of a class's block for what slang does not
    /// (RANDOMIZE_SPEC.md, "Checks of a class's constraint blocks").
    void checkConstraint(const ast::Constraint& c);
    /// Reports a circular `solve ... before` ordering of a class's blocks, or
    /// of the constraints given (18.5.9): of variables and of sizes.
    void checkOrdering(const ast::ClassType& type);
    void checkOrdering(std::span<const ast::Constraint* const> constraints);
    /// Reports an error in a constraint once for each place.
    void constraintError(slang::SourceLocation sl, std::string_view what);
    void lowerConstraintBlock(const ast::Constraint&, ConstraintScope&,
                              std::vector<sir::ConstraintItem>&);
    void lowerConstraint(const ast::Constraint& c, ConstraintScope& scope,
                         std::vector<sir::ConstraintExprId>& guards,
                         std::vector<sir::ConstraintItem>& items);
    void lowerUnique(std::span<const ast::Expression* const> operands, ConstraintScope& scope,
                     std::span<const sir::ConstraintExprId> guards,
                     std::vector<sir::ConstraintItem>& items, slang::SourceLocation sl);
    sir::ConstraintExprId constraintRow(const ast::Expression& e, ConstraintScope& scope);
    sir::ConstraintExprId conditionRow(const ast::Expression& e, ConstraintScope& scope);
    sir::ConstraintExprId stateRow(const ast::Expression& e, ConstraintScope& scope);
    /// An expression with a call of a function of the design (18.5.11,
    /// lower_constraint_call.cpp), and what its function gets: the rows of its
    /// inputs, after that of `this` if it is a method, and their expressions.
    struct ConstraintFunction {
        bool method = false;
        std::vector<const ast::Expression*> inputs;
        std::vector<sir::ConstraintExprId> operands;
        /// What can be invalid is checked first, inside out, but for a part that
        /// a condition can leave out: evaluating it is the function's own
        /// (18.5.12).
        std::vector<const ast::Expression*> checks;
    };
    ConstraintFunction constraintInputs(const ast::Expression& e, ConstraintScope& scope);
    bool localAggregate(const ast::Expression& e, ConstraintScope& scope,
                        ConstraintFunction& function);
    static bool readsAggregate(const ast::Expression& e, const ast::Expression* input);
    sir::ConstraintExprId functionCall(const ConstraintFunction& function, sir::Type result,
                                       const ConstraintScope& scope, slang::SourceLocation sl,
                                       slang::function_ref<Val()> gives);
    sir::ConstraintExprId validityRow(const ConstraintFunction& function,
                                      const ConstraintScope& scope, slang::SourceLocation sl);
    static bool callsDesign(const ast::Expression& e);
    std::optional<sir::ConstraintExprId> constraintInput(const ast::Expression& e,
                                                         ConstraintScope& scope);
    std::optional<sir::ConstraintExprId> constraintReceiver(ConstraintScope& scope,
                                                            slang::SourceLocation sl);
    sir::ConstraintExprId constraintCallRow(const ast::Expression& e, ConstraintScope& scope);
    /// The row of what `body` gives for an expression, once what the
    /// expression reads through handles and indices is there.
    sir::ConstraintExprId constraintFunctionRow(const ast::Expression& e, sir::Type type,
                                                ConstraintScope& scope,
                                                slang::function_ref<Val()> body);
    /// Whether a handle that only a run can select is that of the randomized
    /// object.
    sir::ConstraintExprId objectMatchRow(const ast::Expression& handle, ConstraintScope& scope);
    /// Whether one string is before another.
    sir::ConstraintExprId stringOrderRow(sir::ConstraintExprId left, sir::ConstraintExprId right,
                                         slang::SourceLocation sl);
    sir::SubroutineId constraintFunction(const ConstraintFunction& function, sir::Type result,
                                         const ConstraintScope* scope, slang::SourceLocation sl,
                                         slang::function_ref<Val()> body);
    /// Whether an expression reads through a handle or an index, so that
    /// there can be nothing to read (18.5.12).
    static bool canBeInvalid(const ast::Expression& e);
    /// One bit: whether what the expressions read through is there. A block
    /// that is reached when it is not is `missing`.
    Val accessesHold(std::span<const ast::Expression* const> checks, slang::SourceLocation sl);
    void checkAccesses(std::span<const ast::Expression* const> checks, sir::BlockId missing,
                       slang::SourceLocation sl);
    sir::ConstraintExprId stateFieldRow(const ast::Expression& e, ConstraintScope& scope,
                                        sir::Type type, std::optional<std::uint32_t> loopIndex,
                                        bool matchObject = false);
    sir::ConstraintExprId distRow(const ast::Expression& e, ConstraintScope& scope);
    sir::ConstraintExprId insideRow(const ast::Expression& e, ConstraintScope& scope);
    /// A bound of a range of inside or dist whose subject is the row
    /// `subject`: $ is the lowest (`high` false) or highest value of the
    /// subject's type (11.4.13, 18.5.3).
    sir::ConstraintExprId rangeBoundRow(const ast::Expression& bound, bool high,
                                        sir::ConstraintExprId subject, ConstraintScope& scope);
    sir::ConstraintExprId selectRow(const ast::Expression& e, ConstraintScope& scope);
    sir::ConstraintExprId constantRow(sir::Type type, std::uint64_t value);
    /// The named values of an enumeration as an inside row of a random
    /// variable's row (18.3); kNone for another type.
    sir::ConstraintExprId enumDomain(const ast::Type& type, sir::ConstraintExprId variable,
                                     slang::SourceLocation sl);
    /// obj.randomize(), randomize() with {...} and std::randomize(v...)
    /// (18.6, 18.7, 18.12); nothing for other calls.
    std::optional<Val> lowerRandomize(const ast::CallExpression& call, slang::SourceLocation sl);
    void whenMet(const Val& result, slang::function_ref<void()> then, slang::SourceLocation sl);
    Val randomizeObject(const Val& object, sir::ConstraintSet set,
                        const ast::Constraint* constraints, ConstraintScope scope,
                        slang::function_ref<void()> then, slang::SourceLocation sl);
    // std::randomize, in lower_scope_random.cpp.
    Val lowerScopeRandomize(const ast::CallExpression& call, const ast::Constraint* constraints,
                            slang::SourceLocation sl);
    Val randomizeVariables(const ast::CallExpression& call,
                           std::span<const ast::Expression* const> targets,
                           const ast::Constraint* constraints, ConstraintScope scope,
                           slang::SourceLocation sl);
    const ast::ClassType& classOfVariables(const ast::CallExpression& call, ConstraintScope& scope);
    /// The class's constraint set and hidden mode fields, after its own fields.
    void declareRandomization(const ast::ClassType& type, sir::ClassId id);
    /// The modes' initial all-ones values, last in a constructor's own stage.
    void initializeModes(sir::ClassId id, slang::SourceLocation sl);
    /// v.rand_mode(...) and c.constraint_mode(...) (18.8, 18.9); nothing for other calls.
    std::optional<Val> lowerModeMethod(const ast::CallExpression& call, slang::SourceLocation sl);
    void alignElementModes(sir::ClassId owner, std::uint32_t first, std::uint32_t count,
                           const Val& object, const Val& on, slang::SourceLocation sl);
    /// The virtual methods that front makes, for randomization and streams
    /// (SIR_SPEC.md 5.11; lower_made_method.cpp): one slot per root of a class
    /// chain, implemented by every class of it.
    enum class MadeMethod : std::uint8_t {
        RandModeAll,        ///< obj.rand_mode(on_off) (18.8)
        ConstraintModeAll,  ///< obj.constraint_mode(on_off) (18.9)
        PreRandomize,       ///< pre_randomize, the rand handles', then the state (18.6.2)
        PostRandomize,      ///< post_randomize, then the rand handles' (18.6.2)
        // The parts of a call that names its variables (18.11):
        PreRandomizeOwn,   ///< pre_randomize of the object alone
        PostRandomizeOwn,  ///< post_randomize of the object alone
        CaptureState,      ///< the state that the constraint blocks read
        // Objects in streams of bits (11.4.14.1, 11.4.14.3):
        Pack,     ///< appends the bits of the properties to a stream
        Measure,  ///< adds what the properties need from a stream
        Unpack,   ///< gives the properties their bits of a stream
        /// An operation on an embedded covergroup that a derived class may
        /// extend (19.4.1); `which` numbers it in coverageOperations_.
        Covergroup,
    };
    /// A made method, and which one of its kind where a kind has several.
    struct MadeOperation {
        MadeMethod kind;
        std::uint32_t which = 0;
        MadeOperation(MadeMethod k, std::uint32_t w = 0) : kind(k), which(w) {}
    };
    struct MadeParameter {
        std::string_view name;
        sir::Direction dir;
        sir::Type type;
    };
    /// What such a method has besides the object.
    std::vector<MadeParameter> madeParameters(MadeOperation made, slang::SourceLocation sl);
    std::string_view madeMethodName(MadeOperation made) const;
    sir::Type madeResult(MadeOperation made) const;
    sir::VirtualSlotId madeSlot(MadeOperation made, sir::ClassId of, slang::SourceLocation sl);
    sir::SubroutineId madeMethod(MadeOperation made, sir::ClassId owner);
    void lowerRandomMethodBody(MadeMethod kind, sir::ClassId owner, slang::SourceLocation sl);
    /// The type of a random field, or of its elements when it is an array.
    sir::Type randomElement(sir::ClassFieldId id) const;
    /// Calls the method on each object that a field of handles holds.
    void callObjects(MadeMethod kind, sir::ClassFieldId field, slang::function_ref<Val()> object,
                     slang::SourceLocation sl);
    void callHooks(bool pre, const Val& object, const sir::ConstraintSet& set,
                   slang::SourceLocation sl);
    void nameVariables(std::span<const slang::ast::Expression* const> names, sir::ClassId owner,
                       sir::ConstraintSet& set);
    /// The nearest user implementation of pre_randomize or post_randomize from
    /// `type` upward, nullptr when no class of the chain has one (18.6.2).
    static const ast::SubroutineSymbol* nearestHook(const ast::ClassType& type,
                                                    std::string_view name);
    /// slang's empty stand-in for a hook that a class does not define.
    static bool isHookPlaceholder(const ast::SubroutineSymbol& sym);
    /// The method that an explicit call of `sym` runs: for the stand-in of a
    /// hook, the nearest user implementation, or the stand-in itself, which
    /// does nothing, when there is none (18.6.2). Any other `sym` unchanged.
    static const ast::SubroutineSymbol* calledMethod(const ast::SubroutineSymbol* sym);
    /// The virtual call of one of them on a class value.
    Val callMadeMethod(MadeOperation made, const Val& receiver, std::vector<sir::Operand> actuals,
                       slang::SourceLocation sl);
    /// obj.rand_mode(b) and obj.constraint_mode(b); nothing for other methods.
    std::optional<Val> lowerObjectModeMethod(const ast::CallExpression& call,
                                             const ast::SubroutineSymbol& sym,
                                             slang::SourceLocation sl);
    sir::Type associativeType(const ast::Type& type, slang::SourceLocation sl);
    /// The index type of an associative array: the declared one, or that of
    /// every array with a wildcard (lower_key.cpp).
    const ast::Type& indexType(const ast::Type& array);
    const ast::Type& wildcardIndex();
    const ast::Type* wildcardIndex_ = nullptr;  ///< Made by wildcardIndex.
    /// The parts of a key of this index type (SIR_SPEC.md 5.8), and whether
    /// an assignment pattern can show it.
    std::vector<sir::Type> keyParts(const ast::Type& index, slang::SourceLocation sl);
    static bool printsKey(const ast::Type& index);
    /// The value of an index of `array`, one operand for each part.
    std::vector<sir::Operand> associativeKey(const ast::Expression& key, const ast::Type& array,
                                             slang::SourceLocation sl);
    /// The key of an integral index expression for a key part of type
    /// `part`, with the X and Z bits that an implicit conversion to the
    /// index type would clear (7.8.4).
    Val integralKey(const ast::Expression& key, sir::Type part, slang::SourceLocation sl);
    Val keyValue(const Val& value, sir::Type part, slang::SourceLocation sl);
    void checkKeys(sir::Type from, sir::Type to, slang::SourceLocation sl);
    sir::Type interfaceType(const ast::Type& type, slang::SourceLocation sl);
    void bindInterfaceInstances();
    void numberLaterInterfaces();
    sir::Type containerType(const ast::Type& t, slang::SourceLocation sl);
    Val copyValue(const Val& value, sir::Type destination, slang::SourceLocation sl);
    Val copyContainer(const Val& value, sir::Type want, slang::SourceLocation sl);
    sir::Type unboundedContainerType(sir::Type, slang::SourceLocation);
    Val snapshotValue(const Val& value, slang::SourceLocation sl);
    Val lowerContainerValue(const ast::Expression& e);
    Val containerElements(const ast::Expression& e);
    Val lowerQueueSlice(const ast::Expression&, slang::SourceLocation);
    std::vector<Val> queueSlices(const ast::RangeSelectExpression& slice,
                                 const std::vector<Val>& sources,
                                 const std::vector<sir::Type>& types, slang::SourceLocation sl);
    Val lowerContainerConditional(const ast::ConditionalExpression&, slang::SourceLocation);
    Val definitelyEqualValues(const Val&, const Val&, slang::SourceLocation,
                              bool caseEquality = false);
    std::vector<Val> mergeContainerConditional(const std::vector<Val>& left,
                                               const std::vector<Val>& right,
                                               const std::vector<Val>& defaults,
                                               slang::SourceLocation sl);
    std::vector<Val>
    conditionalContainers(const ast::ConditionalExpression& expression,
                          const std::vector<sir::Type>& types,
                          slang::function_ref<std::vector<Val>(const ast::Expression&)> evaluate,
                          const std::vector<Val>& defaults, slang::SourceLocation sl);
    std::vector<Val> conditionalMembers(const ast::ConditionalExpression& expression,
                                        const Record& record, const std::vector<sir::Type>& rows,
                                        slang::SourceLocation sl);
    void appendContainerSequence(sir::Type buffer, const Val& receiver, const Val& source,
                                 slang::SourceLocation sl);
    void appendContainerRange(sir::Type buffer, const Val& receiver, const Val& source,
                              const Val& first, const Val& limit, slang::SourceLocation sl);
    std::optional<Val> lowerContainerMethod(const ast::CallExpression& call,
                                            slang::SourceLocation sl);
    /// A method of 7.12 as one value (VALUE_SEMANTICS.md 7.9); nothing for
    /// another call.
    std::optional<Val> lowerArrayMethod(const ast::CallExpression& call, slang::SourceLocation sl);
    /// Such a call as a statement; false for another call.
    bool discardArrayMethod(const ast::CallExpression& call, slang::SourceLocation sl);
    /// item.index in a with clause (7.12.4).
    std::optional<Val> lowerIteratorIndex(const ast::CallExpression& call,
                                          slang::SourceLocation sl);
    /// The container rows of a type: one, or one for each member of a
    /// container of unpacked structures (SIR_SPEC.md 4.2).
    std::vector<sir::Type> containerRows(const ast::Type& t, slang::SourceLocation sl);
    /// The values of an expression that is a container of unpacked
    /// structures, one for each member container, for a target with these
    /// rows: the one place that says what such a container is as a value.
    std::vector<Val> memberContainers(const ast::Expression& e, const Record& record,
                                      const std::vector<sir::Type>& rows, slang::SourceLocation sl);
    /// One element of such a container, taken apart into the elements of the
    /// member containers `rows`.
    std::vector<Val> elementMembers(const ast::Expression& item, const ast::Type& element,
                                    const Record& record, const std::vector<sir::Type>& rows,
                                    slang::SourceLocation sl);
    /// Whether two containers are equal, each given as its value or as its
    /// member containers (VALUE_SEMANTICS.md 3.14).
    Val compareContainerValues(const std::vector<Val>& left, const std::vector<Val>& right,
                               bool caseEq, slang::SourceLocation sl);
    /// The single values that an assignment of `e` would give a variable of
    /// type `t`.
    void assignedValues(const ast::Expression& e, const ast::Type& t, std::vector<Val>& out,
                        slang::SourceLocation sl);
    Val lowerProcessMethod(const ast::CallExpression& call, const ast::SubroutineSymbol& sym,
                           slang::SourceLocation sl);
    /// The methods of std::weak_reference, and its construction (8.30).
    Val lowerWeakMethod(const ast::CallExpression& call, const ast::SubroutineSymbol& sym,
                        std::optional<sir::ClassId> construction, slang::SourceLocation sl);
    Val lowerSyncMethod(const ast::CallExpression& call, const ast::SubroutineSymbol& sym,
                        std::optional<sir::ClassId> construction, bool baseConstruction,
                        slang::SourceLocation sl);
    /// The unbounded queue of `element`, with the element default `preset`
    /// (SIR_SPEC.md 4.3).
    sir::Type queueOf(sir::Type element, slang::SourceLocation sl,
                      sir::ConstId preset = sir::kNone);
    /// The rows of a queue or dynamic array and of an associative array of an
    /// element type, interned with their element default `preset`, compared by
    /// value (SIR_SPEC.md 4.3).
    sir::Type containerRow(bool queue, sir::Type value, std::uint64_t capacity,
                           std::optional<sir::FixedRow> fixed, sir::ConstId preset,
                           slang::SourceLocation sl);
    sir::Type associativeRow(const ast::Type& index, sir::Type element,
                             std::optional<sir::FixedRow> fixed, slang::SourceLocation sl,
                             sir::ConstId preset = sir::kNone);
    /// The arrays, one for each of `rows`, that an assignment pattern for an
    /// associative array gives (7.9.11); `record` for one of structures.
    std::vector<Val> associativePattern(const ast::Expression& e,
                                        const std::optional<Record>& record,
                                        const std::vector<sir::Type>& rows);
    Val associativeConstant(const slang::AssociativeArray& array, sir::Type t,
                            slang::SourceLocation sl);
    /// The parts of a key, and the element for each row.
    using AssociativeEntry = std::pair<std::vector<sir::Operand>, std::vector<Val>>;
    std::vector<Val> associativeArrays(const std::vector<sir::Type>& rows,
                                       const std::vector<AssociativeEntry>& entries,
                                       const std::vector<Val>& fallback, slang::SourceLocation sl);
    /// The associative rows made so far, each with its key type.
    std::vector<std::pair<sir::TypeId, const ast::Type*>> associativeKeys_;
    /// The type of a member container of a container of structures: the
    /// leaf's type in the containers around the structure, whose innermost
    /// row holds the leaf's default (SIR_SPEC.md 4.2, 4.3). Every place that
    /// makes a member container's type comes here.
    sir::Type wrapLevels(const std::vector<ContainerLevel>& levels, const Leaf& leaf,
                         slang::SourceLocation sl);
    [[noreturn]] void refuseMemberDefault(const Leaf& leaf, slang::SourceLocation sl);
    /// The element default of a member container of type `member` that holds
    /// `leaf`, or none: the leaf's default (7.2.2), held only where it changes
    /// what an element holds (SIR_SPEC.md 4.3).
    sir::ConstId memberElementDefault(const Leaf& leaf, sir::Type member, slang::SourceLocation sl);
    /// The same of a container whose elements are single values.
    sir::ConstId ownElementDefault(const ast::Type& element, sir::Type value,
                                   slang::SourceLocation sl);
    /// The members' values that pop_front or pop_back of a queue of structures
    /// takes out (SIR_SPEC.md 4.2); false when the call is no such pop.
    bool structContainerPop(const ast::Expression& e, std::vector<Val>& out,
                            slang::SourceLocation sl);
    Val containerReference(const ast::Expression& e, bool isConst, slang::SourceLocation sl);
    Val containerIndex(const ast::Expression& e, const Val& receiver, sir::Type type,
                       slang::SourceLocation sl);
    /// A container with the indices or keys of the given expression (SIR_SPEC 4.2).
    Val indexContainer(const ast::Expression& e, slang::SourceLocation sl);

    // Statements (lower_stmt.cpp).
    void lowerStatement(const ast::Statement& s);
    void lowerExecuted(const ast::Statement& s);
    void lowerIf(const ast::ConditionalStatement& s);
    void lowerImmediateAssertion(const ast::ImmediateAssertionStatement& s);
    /// A new site of the assertion control tasks, as a u2(32) constant.
    Val assertionSite(std::uint32_t type, std::uint32_t directive, const ast::Symbol* label);
    /// The scopes of the sites and the sites that $assertcontrol names.
    void resolveAssertionSites();
    bool lowerAssertControl(const std::string& name, std::span<const ast::Expression* const> args,
                            slang::SourceLocation sl);
    /// report.call for an action of a deferred assertion, a single
    /// subroutine call, or for $error when `action` is null (SIR_SPEC.md
    /// 5.7).
    void deferAction(const ast::Statement* action, bool final, slang::SourceLocation sl,
                     const sir::Operand& site);
    /// The $error that an assert or assume with no else calls when it
    /// fails (16.3), with its message (SYSTEM_TASKS.md 10.1).
    std::vector<sir::Operand> defaultFailure() const;
    /// The calling scope as an operand (SIR_SPEC.md 5.14): a name in the
    /// hierarchy of instances, a text in a package or in $unit, whose bare
    /// name is not a hierarchical name and can be the top's.
    sir::Operand scopeOperand() const;
    // $typename (type_name.cpp, SYSTEM_TASKS.md 8).
    std::string typeName(const ast::Type& type, slang::SourceLocation sl);
    /// The typedef that declares a structure, union or enumeration, if any.
    const ast::TypeAliasType* aliasDeclaring(const ast::Type& t);
    /// The name of an anonymous structure, union or enumeration.
    std::string anonymousName(const ast::Type& t);
    /// Associates the process with its outermost named disable target,
    /// looking through leading timing controls.
    void associateOutermostScope(const ast::Statement& s);
    /// Whether an expression names an automatic variable.
    bool readsAutomatic(const ast::Expression& e) const;
    /// What a branch of a fork runs: a statement, or a call that the source
    /// has once for several branches.
    using ForkCode = std::variant<const ast::Statement*, const ast::Expression*>;
    struct ForkBranch {
        std::string name;            ///< After the name of the process around it.
        slang::SourceLocation at;    ///< Where its code is.
        slang::SourceLocation fork;  ///< Where the fork is.
        std::string scope;
        bool automatic;  ///< The lifetime of what it declares.
        bool waits;      ///< The parent waits for its end.
    };
    /// Makes the process of a branch (SIR_SPEC.md 7.5); `body` lowers its code.
    sir::ProcessId forkChild(ForkCode code, const ForkBranch& branch,
                             slang::function_ref<void()> body);
    void lowerFork(const ast::BlockStatement& b);
    /// Where a statement starts: a block at its first token (begin, fork or
    /// its label), as slang gives a block the range of its body, which is
    /// the one statement's when it has one.
    static slang::SourceLocation startOf(const ast::Statement& s);
    /// One target of assign, force, deassign or release: a slot range and
    /// the type of its value (SIR_SPEC.md 5.6).
    struct HeldTarget {
        sir::Operand range;
        sir::Type type;
    };
    void lowerOverride(const ast::ProceduralAssignStatement& s);
    void lowerOverride(const ast::ProceduralAssignStatement& s,
                       const std::vector<HeldTarget>& targets);
    /// The processes of each procedural assign and force, with reflection on.
    std::map<const ast::Statement*, std::vector<sir::ProcessId>> overrides_;
    void lowerUniqueIf(const ast::ConditionalStatement& s);
    /// The violation checks of unique, unique0 and priority on the 1-bit
    /// two-state match of each item or condition (SCHEDULER_SPEC.md 15.1).
    void reportViolations(const std::vector<Val>& matches, ast::UniquePriorityCheck check,
                          bool hasElse, bool isCase, slang::SourceLocation sl);
    /// An item of a case: its tests, each a 1-bit two-state value at the
    /// position it is written, and what runs when one of them is 1.
    struct ChoiceArm {
        std::vector<std::pair<slang::SourceLocation, std::function<Val()>>> tests;
        std::function<void()> body;
    };
    /// The choice among items (12.5, 12.6.1), with the checks of unique,
    /// unique0 and priority (SCHEDULER_SPEC.md 15.1).
    void lowerChoice(ast::UniquePriorityCheck check, const std::vector<ChoiceArm>& arms,
                     const std::function<void()>& otherwise, bool hasDefault,
                     slang::SourceLocation sl);
    void lowerCase(const ast::CaseStatement& s);
    /// One item of a case: its expressions, and what runs when one matches.
    struct CaseArm {
        std::span<const ast::Expression* const> expressions;
        std::function<void()> body;
    };
    /// The choice of a case, for the statement and for the items of a
    /// randsequence production (12.5, 18.17.3).
    void lowerCaseArms(const ast::Expression& expr, ast::CaseStatementCondition condition,
                       ast::UniquePriorityCheck check, const std::vector<CaseArm>& arms,
                       const std::function<void()>& otherwise, bool hasDefault,
                       slang::SourceLocation sl);
    void lowerPatternCase(const ast::PatternCaseStatement& s);
    /// randcase (18.16, SYSTEM_TASKS.md 13.3).
    Val drawBelow(const Val& total, slang::SourceLocation sl);
    void lowerRandCase(const ast::RandCaseStatement& s);
    Val lowerSampled(const ast::CallExpression& call);
    /// The sampled-value function of 16.9.3 that a call is, also when it is
    /// one of the global clocking past functions, which are the same on
    /// `@$global_clock` (16.9.4). Empty for any other call.
    static std::string_view sampledFunction(const ast::CallExpression& call);
    /// The one place that reads an event control: its terms, those of lists
    /// inside it too (an event formal of a checker can stand for a list), and
    /// in place of a checker's `$inferred_clock` those of the clock in effect
    /// where the checker is instantiated (16.14.7, 17.3). Empty when a term is
    /// not an event.
    std::vector<const ast::SignalEventControl*> eventTerms(const ast::TimingControl& timing);
    std::deque<ast::SignalEventControl> gatedEvents_;  ///< Those made with an `iff` of a list.
    const ast::CheckerInstanceBodySymbol* checkerOfDefault(const ast::Expression& e) const;
    static bool isInferredDisable(const ast::Expression& e);
    /// The default disable condition of a scope (16.15), or null.
    const ast::Expression* disableAt(const ast::Scope* scope);
    /// What `$inferred_disable` stands for, or null when it is false.
    const ast::Expression* inferredDisable(const ast::Expression& call);
    /// The assertion that is a module item, under its label.
    static const ast::Statement* moduleAssertion(const ast::Statement& body);
    bool omitAssertion(const ast::Statement& s) const;
    bool lowerConcurrentModule(const ast::Statement& body);
    sir::Operand propertyAction(const ast::Statement* action, bool defaultFailure,
                                slang::SourceLocation sl);
    sir::Operand matchItemCall(const ast::CallExpression& call, slang::SourceLocation sl);
    sir::SlotId sampleStorage(sir::SlotId source, sir::InstanceId);
    std::optional<sir::SlotId> boundSampleSlot(const ast::Expression& e);
    const sir::SampledInput& sampledInput(const ast::ValueSymbol& source,
                                          std::span<const ast::FieldSymbol* const> fields,
                                          const std::optional<sir::SampleClock>& clock,
                                          slang::SourceLocation sl);
    std::optional<sir::SampleClock> sampleClock(const ast::CallExpression& call);
    sir::SampleClock historyClock(const ast::TimingControl& timing, slang::SourceLocation sl);
    void lowerRandSequence(const ast::RandSequenceStatement& s);
    /// A production of a randsequence statement that is a subroutine: one
    /// that generates itself, or that has a ref argument. Its parameters are
    /// `this`, when it has a receiver, then references: the automatic
    /// variables around it that it uses, its arguments, its value, and the
    /// flag that says that a break ended the sequence.
    struct ProductionSub {
        sir::SubroutineId id{0};
        const ast::VariableSymbol* receiver = nullptr;
        std::vector<const ast::VariableSymbol*> outer;
        bool breaks = false;
        bool leaves = false;  ///< A disable in it ends something around it.
        bool waits = false;
    };
    const ProductionSub* findProduction(const ast::Symbol& production) const;
    /// Makes the subroutine of a production with these parameters by
    /// reference; `body` lowers what it does.
    const ProductionSub& makeProduction(const ast::Symbol& production, ProductionSub made,
                                        const std::vector<const ast::VariableSymbol*>& parameters,
                                        const std::function<void()>& body);
    void callProduction(const ProductionSub& sub, std::vector<sir::Operand> references,
                        slang::SourceLocation sl);
    /// `return` in a code block: the end of its production (18.17.6).
    void lowerProductionReturn(const ast::Expression* e, slang::SourceLocation sl);
    /// Gives an automatic variable its place in the frame.
    void reserveFrame(const ast::VariableSymbol& v, slang::SourceLocation sl);
    /// Syntax for what the source implies without a name of its own: the
    /// variables that pass the arguments and values of productions.
    struct MadeSyntax {
        slang::BumpAllocator storage;
        std::deque<ast::VariableSymbol> variables;
        std::deque<ast::NamedValueExpression> names;
        std::deque<ast::ConversionExpression> conversions;
        std::deque<ast::IntegerLiteral> numbers;
        std::deque<ast::ElementSelectExpression> selects;
    };
    MadeSyntax& made() { return made_; }
    void lowerTiming(const ast::TimingControl& t);
    /// disable of a named block or a task (9.6.2, SIR_SPEC.md 7.2).
    void lowerDisable(const ast::DisableStatement& d);
    /// Finds the named blocks that disable reaches, and those it reaches
    /// from outside the block's body or that start processes or call
    /// tasks, before anything is lowered.
    void scanDisables(const ast::RootSymbol& root);
    /// Whether a subroutine, or one it calls, has a fork.
    bool mayFork(const ast::SubroutineSymbol& sub);
    /// The scope number of a named block, made on first use.
    std::uint32_t scopeOf(const ast::Symbol& block);
    /// scope.leave for the scoped named blocks from number `from` of the
    /// body's named blocks on, innermost first.
    void leaveScopes(std::size_t from, slang::SourceLocation sl);
    /// wait (expr): the condition becomes a guard that reads the frame of
    /// the body that waits (SIR_SPEC.md 7.2).
    void lowerWait(const ast::WaitStatement& w);
    void lowerWaitOrder(const ast::WaitOrderStatement& w);
    /// A guard: a subroutine that reads the frame of the body being
    /// lowered and returns the truth of `cond` (SIR_SPEC.md 7.2), named
    /// after `what` ("wait" or "iff").
    sir::SubroutineId guardOf(const ast::Expression& cond, const char* what,
                              slang::SourceLocation sl);
    /// A watch: the same, returning the value of an event control's
    /// expression (SIR_SPEC.md 7.2).
    struct EventNbaCapture;
    struct DetachedWatch {
        EventNbaCapture& capture;
        std::vector<sir::NbaValueId>& indices;
    };
    sir::SubroutineId watchOf(const ast::Expression& e, slang::SourceLocation sl,
                              std::span<const ast::Expression* const> indices,
                              std::optional<DetachedWatch> detached = {});
    /// What a watch of e returns: its value, or the identity of the object
    /// when it is a class handle. Any other type is reported.
    sir::Type watchedType(const ast::Expression& e, slang::SourceLocation sl);
    /// A real value as such a watch compares it.
    Val watchedReal(const Val& value, slang::SourceLocation sl);
    sir::Operand signalOperand(const ast::Expression& e, slang::SourceLocation sl);
    /// A guard or a watch (kind) of the body being lowered, computing e.
    sir::SubroutineId waiterOf(sir::SubroutineKind kind, const ast::Expression& e, const char* what,
                               slang::SourceLocation sl, bool detached = false);
    /// waiterOf with the value lowered by `value` in the new subroutine.
    sir::SubroutineId waiterWith(sir::SubroutineKind kind, sir::Type returnType, const char* what,
                                 slang::SourceLocation sl, bool detached,
                                 const std::function<Val()>& value);
    /// Whether a subroutine, or one it calls, writes a slot that is not a
    /// variable or argument of a subroutine.
    bool writesOutside(sir::SubroutineId id, std::set<sir::SubroutineId>& seen) const;
    void lowerDynamicForeach(const ast::ForeachLoopStatement&, std::size_t, slang::SourceLocation);
    void lowerMixedForeach(const ast::ForeachLoopStatement&, std::size_t dimension,
                           std::size_t owner, slang::SourceLocation);
    Val foreachHas(const Val& container, const ast::VariableSymbol& iterator,
                   slang::SourceLocation sl);
    template <class ContainerAt>
    void foreachHolders(const ast::ForeachLoopStatement& f, std::size_t dimension,
                        sir::BlockId absent, slang::SourceLocation sl, ContainerAt containerAt);
    Val foreachElement(const Val& container, const ast::VariableSymbol& iterator,
                       slang::SourceLocation sl);
    Val foreachContainerAt(const ast::ForeachLoopStatement&, std::size_t dimension,
                           slang::SourceLocation);
    void lowerForeach(const std::vector<const ast::ForeachLoopStatement::LoopDim*>& dims,
                      std::size_t k, const ast::Statement& body, slang::SourceLocation sl);
    /// The exit and continue blocks of loop number `loop`, made on first use.
    sir::BlockId breakTarget(std::size_t loop);
    sir::BlockId continueTarget(std::size_t loop);
    /// Ends loop number `loop`: carries on at its exit, or marks the code
    /// after it unreachable when nothing leaves it.
    void endLoop(std::size_t loop);
    /// br to a block, unless the current point is unreachable.
    void jump(sir::BlockId to, slang::SourceLocation sl);

    // Expressions (lower_expr.cpp and the files listed at the top).
    Val lowerExpr(const ast::Expression& e);
    /// The value itself, which lowerExpr also keeps for VPI.
    Val lowerValue(const ast::Expression& e);
    /// The `Call` case of lowerExpr, kept out of its frame.
    Val lowerCallExpression(const ast::Expression& e, slang::SourceLocation sl);
    /// Array queries retain declared ranges; only a selected dynamic first dimension reads storage.
    Val lowerArrayQuery(const ast::Expression& queried, const ast::Expression* dimension,
                        std::string_view name, sir::Type result, slang::SourceLocation sl);
    /// Narrow the base value's read to its static storage prefix, without
    /// changing the emitted value operations or selector reads.
    void narrowRead(const ast::Expression& e, const ast::Expression& base, std::size_t firstRead);
    /// Whether a read of `e`, a part of `base`, takes only a part of what a
    /// read of `base` adds to an implicit sensitivity (11.5.3).
    bool readsStaticPrefix(const ast::Expression& e, const ast::Expression& base);
    /// Whether an expression selects a part of a member of a tagged union.
    static bool throughTag(const ast::Expression& e);
    /// The read of a leaf of an unpacked variable in slots, selected by
    /// indices and members, taken by its longest static prefix (11.5.3):
    /// the element a static path selects, or every leaf under the prefix
    /// that the first index that is not a constant ends. `leaf` is the
    /// slot the read was made in.
    void staticPrefixRead(const ast::Expression& e, sir::SlotId leaf, std::size_t firstRead);
    /// The slot ranges that a read of `e` adds to the implicit sensitivity
    /// of the process being lowered, in place of each leaf's own range, when
    /// `e` is an unpacked variable in slots or a select from one and `first`
    /// is its first leaf: for always_comb and always_latch, and a function
    /// they may call, every leaf under the longest static prefix that an
    /// index that is not a constant ends (9.2.2.2.1, 11.5.3); for @*, every
    /// leaf of the variable, its identifier (9.4.2.2). Nothing when each
    /// leaf's own range stands.
    std::optional<std::vector<sir::SlotRange>> sensitivityOf(const ast::Expression& e,
                                                             sir::SlotId first);
    /// 1 when an event is not null, or 0 then when `set` is false.
    Val eventIsSet(const Val& event, bool set, slang::SourceLocation sl);
    Val lowerElementSelect(const ast::Expression& e);
    Val lowerRangeSelect(const ast::Expression& e);
    Val lowerUnary(const ast::Expression& e, std::vector<Val>* terms = nullptr);
    Val lowerBinary(const ast::Expression& e, std::vector<Val>* terms = nullptr);
    static char logicalOperator(const ast::Expression& e);
    Val logicalOperand(const ast::Expression& e, std::vector<Val>* terms);
    Val lowerCoveredExpression(const ast::Expression& e, std::uint32_t index);
    bool containsCoveredExpression(const ast::Expression& e) const;
    /// The type a run-time bit position is computed in, for an index of
    /// type `index`, and a constant of it, sign-extended.
    static sir::Type positionType(sir::Type index);
    Val positionConstant(sir::Type t, std::int64_t k);
    /// The bit position, from the least significant bit, of element `idx`
    /// of a packed range whose elements are `elemWidth` bits wide. A
    /// constant past the end when a constant index is outside the range.
    Val bitPosition(const ast::Expression& selector, const slang::ConstantRange& r,
                    std::uint32_t elemWidth);
    /// The same of an index that has been evaluated.
    Val indexPosition(Val index, const slang::ConstantRange& r, std::uint32_t elemWidth,
                      slang::SourceLocation sl);
    /// The position, from the left, that a select from a fixed-size array
    /// names in the container that holds the array.
    Val rowPosition(const ast::ElementSelectExpression& select);
    /// The bits a part-select covers: a run-time position, or a constant
    /// lsb, and the width.
    struct Part {
        std::optional<Val> pos;
        std::int64_t lsb = 0;
        std::uint32_t width = 0;
        bool aligned = false;  ///< Every known runtime position is a multiple of width.
    };
    Part partOf(const ast::Expression& e, bool checkAlignment = false);
    std::optional<std::uint64_t> indexResidue(const ast::Expression& e, std::uint64_t mask,
                                              unsigned depth);
    /// The value of an index that is a constant without x and z bits.
    std::optional<std::int64_t> constantIndex(const sir::Operand& o) const;
    /// The number of the element that constant declared indices select in an
    /// unpacked array slot (SIR_SPEC.md 4.2), or nothing when one is outside
    /// its range.
    static std::optional<std::uint32_t> constElementOf(const sir::Slot& slot,
                                                       const std::vector<std::int64_t>& indices);
    /// Converts a value to another integral type (VALUE_SEMANTICS.md 2).
    Val coerce(Val v, sir::Type want, slang::SourceLocation sl);
    /// Converts an operand of a context-determined expression to the type
    /// propagated to it (11.8.2): an integral one is extended by that
    /// type's sign, not its own; anything else as coerce converts it.
    Val propagate(Val v, sir::Type want, slang::SourceLocation sl);
    /// lowerExpr, then the truth value as a 1-bit value for br.if.
    Val lowerCondition(const ast::Expression& e, std::string_view construct = {},
                       slang::SourceLocation at = {});
    /// A clause of the predicate of an if or a conditional operator (12.6.2,
    /// 12.6.3): a filter, or an expression and the pattern it is matched with.
    struct Clause {
        const ast::Expression* expr;
        const ast::Pattern* pattern;
    };
    /// The clauses of a predicate that is more than one condition, or none.
    template <class Conditions> static std::vector<Clause> clausesOf(const Conditions& conditions) {
        std::vector<Clause> out;
        if (conditions.size() == 1 && conditions[0].pattern == nullptr) return out;
        for (const auto& c : conditions)
            out.push_back({c.expr, c.pattern});
        return out;
    }
    /// The value of such a predicate, in one bit; its names are bound where
    /// it is not 0.
    Val lowerPredicate(const std::vector<Clause>& clauses, std::string_view construct,
                       slang::SourceLocation at);
    /// The condition of a conditional operator, before its truth value.
    Val conditionalPredicate(const ast::ConditionalExpression& e);
    using PatternNames = std::vector<const ast::PatternVarSymbol*>;
    static PatternNames namesOf(const std::vector<Clause>& clauses);
    /// The statement that runs after a match, with the names of its patterns
    /// as variables of its own.
    void lowerMatched(const PatternNames& names, const ast::Statement& body);
    /// Only runtime-evaluated language conditions are marked, before truth conversion.
    void markCondition(const Val& value, std::string_view construct, slang::SourceLocation at);
    /// Whether runtime folding would erase an instrumented conditional subtree.
    bool hasConditionChecks(const ast::Expression& expression) const;
    bool containsConditional(const ast::Expression& expression) const;
    /// Evaluate an otherwise folded runtime constant only when its checks are observable.
    void observeRuntimeConstant(const ast::Expression& expression);
    std::optional<slang::ConstantValue> runtimeConstantValue(const ast::Expression& expression);
    /// Writes a value to an lvalue expression with a blocking or
    /// nonblocking assignment.
    void lowerStore(const ast::Expression& lhs, const Val& v, bool nonblocking,
                    slang::SourceLocation sl);
    /// The state of the procedure being lowered.
    /// What a read adds to an implicit sensitivity, and whether it is a part
    /// of two states in a value of four, whose x and z read as 0 (7.2.1), or
    /// the triggered state of the event that the slot holds (15.5.3).
    struct ReadRange : sir::SlotRange {
        bool twoState = false;
        bool triggered = false;
    };
    /// A read, and whether a virtual interface leads to it: the variable is
    /// then one of any instance's (SIR_SPEC.md 3.4).
    struct NotedRead : ReadRange {
        bool throughHandle = false;
    };
    /// An index that may name no element of a type whose members declare
    /// initial values, which a read then gives (lower_missing.cpp): the
    /// index, the dimension, the type, which leaf of it this is, and the
    /// indices that came after.
    struct MissedIndex {
        Val index;
        sir::ArrayDim dim;
        const ast::Type* element = nullptr;
        std::uint32_t leaf = 0;
        std::vector<Val> indices;
    };
    /// An assignment target with its indices and positions evaluated, so
    /// that it can be read and written without evaluating them again
    /// (11.4.1, 11.4.2).
    struct Place {
        enum class Kind : std::uint8_t {
            Frame,       ///< An automatic variable.
            Slot,        ///< A whole net or static variable.
            Ref,         ///< What ref argument `frame` refers to (SIR_SPEC.md 8).
            Element,     ///< An element of an unpacked array.
            Bits,        ///< Bits of a variable or of an element.
            StringChar,  ///< A character of a string (base[0]).
            Concat,      ///< A concatenation of the places in base (11.4.12).
        };
        void preparePackedSelect();
        Kind kind = Kind::Slot;
        /// Where the variable of an Element or Bits place lives: in slot
        /// `slot`, in frame variable `frame`, or where ref argument `frame`
        /// refers to (SIR_SPEC.md 5.3, 7.4, 8).
        enum class Home : std::uint8_t { Slot, Frame, Ref, Heap, Object };
        Home home = Home::Slot;
        sir::FrameVarId frame{0};
        std::uint32_t leaf = 0;  ///< Ref: the leaf of a structure it refers to.
        sir::SlotId slot{0};
        std::vector<sir::Operand> indices;  ///< Of an array element; of the character.
        std::optional<std::uint32_t> elem;  ///< The element, when the indices are constant.
        std::optional<Val> pos;             ///< Bits: a position known at run time,
        std::int64_t lsb = 0;               ///< or a constant one;
        std::uint32_t width = 0;            ///< and the width.
        std::uint32_t windowLsb = 0;        ///< Parent packed range of a nested select.
        std::uint32_t windowWidth = 0;      ///< 0: the whole storage element.
        std::vector<Place> base;            ///< StringChar: the string; Concat: the parts.
        sir::Type type;                     ///< The type of the value there.
        std::optional<Val> receiver;        ///< Heap: captured container-variable binding.
        sir::Type container;                ///< Heap: the container descriptor.
        bool virtualMember = false;
        /// A member through a virtual interface: the handle, and the
        /// member's slot in each instance it may hold (identity, slot).
        std::optional<Val> virtualHandle;
        std::vector<std::pair<std::uint64_t, sir::SlotId>> virtualSlots;
        sir::Type heapElement;  ///< Heap: original value before a packed select.
        /// Slot: what a read adds in place of its own range, when the place
        /// comes from a Storage that has it (sensitivityOf).
        std::vector<sir::SlotRange> reads;
        /// The tags of the tagged unions around it, which a read of it
        /// reads as well (11.9) and a write does not.
        std::vector<NotedRead> tags;
        /// One of the single values of a fixed-size array that is an element
        /// of a container (rowPlaces), numbered from the left: the rest names
        /// that element. An Element place; a Bits one also has its bits.
        struct RowPart {
            std::uint32_t row = 0;  ///< Which call of rowPlaces made it.
            std::uint32_t at = 0, count = 0;
            friend bool operator==(const RowPart&, const RowPart&) = default;
        };
        std::optional<RowPart> part;
        bool copied = false;              ///< Of a Storage that is a copy: not a target.
        std::vector<MissedIndex> missed;  ///< As of a Storage.
        /// The frame variable, or ref argument, that an Element or Bits
        /// place of home Frame or Ref lives in.
        [[nodiscard]] sir::FrameVarId frameHome() const { return frame; }
    };
    /// A read of an interface member through a virtual interface, not
    /// through a class object: where it is, and the member's slot in each
    /// instance of the type (interfaceMember). None may be part of an
    /// implicit sensitivity (25.9, SCHEDULER_SPEC.md 6.3).
    struct VirtualRead {
        slang::SourceLocation at;
        std::vector<sir::SlotId> slots;
    };
    /// What a frame variable of interfaceStorage refers to: the handle, and
    /// the member's slot in each instance by the identity a handle has.
    struct VirtualBinding {
        Val handle;
        std::vector<std::pair<std::uint64_t, sir::SlotId>> slots;
        bool object = false;  ///< Reached through a class object (9.2.2.2.1).
        [[nodiscard]] sir::SlotId slotOf(std::uint64_t identity) const {
            return std::ranges::find(slots, identity, &std::pair<std::uint64_t, sir::SlotId>::first)
                ->second;
        }
    };
    /// Reports a read through a virtual interface that is part of the
    /// implicit sensitivity of `what` at `procedure` (25.9), once for each
    /// place.
    void virtualSensitivityError(const VirtualRead& read, std::string_view what,
                                 slang::SourceLocation procedure);
    /// The place of a member through a virtual interface.
    Place interfaceMember(const ast::MemberAccessExpression& member, slang::SourceLocation sl);
    /// Gives a place in what a variable of interfaceStorage refers to the
    /// handle and the slot in each instance.
    void throughInterface(Place& p) const;
    void noteVirtual(sir::FrameVarId var, bool write, slang::SourceLocation sl);
    /// Branch on a virtual interface handle over the instances bound to its
    /// type: `each(identity, instance)` runs in the branch of each one, and
    /// a null handle (or one of no instance) is the fatal error of 25.9.
    template <typename Each>
    void dispatchInterface(const Val& handle, slang::SourceLocation sl, Each&& each);
    Place overridePlace(const ast::Expression& lhs, slang::SourceLocation sl);
    std::vector<HeldTarget> heldTargets(const Place& place, slang::SourceLocation sl);
    /// `each(targets)` with the targets that the statement holds. A virtual
    /// interface in them is one of its instances when the statement executes,
    /// so `each` is lowered in the branch of every instance (25.9).
    void withHeldTargets(const ast::Expression& lhs, slang::SourceLocation sl,
                         const std::function<void(const std::vector<HeldTarget>&)>& each);
    /// The place p of a member through a virtual interface in the instance
    /// that the handle names by `identity`, with the same selects.
    Place inInstance(const Place& p, std::uint64_t identity);
    /// A deferred update through a virtual interface: the static update of
    /// the instance the handle holds now (SIR_SPEC.md 3.2.3).
    void storeVirtual(const Place& p, const Val& v, bool nonblocking, slang::SourceLocation sl,
                      std::optional<Val> delay);
    /// Set while lowering the call of one instance's subroutine in place of
    /// the symbol that slang bound, with the call's actuals in that
    /// instance (lowerInterfaceCall).
    const ast::SubroutineSymbol* interfaceCallee_ = nullptr;
    std::vector<const ast::Expression*> interfaceActuals_;
    /// Set while lowering the call of one definition of a broadcast.
    const ast::SubroutineSymbol* broadcastTo_ = nullptr;
    std::optional<Place> classPlace(const ast::Expression& expression, slang::SourceLocation sl);
    Place placeOf(const ast::Expression& lhs, slang::SourceLocation sl);
    Val referencePlace(const Place& place, bool isConst, slang::SourceLocation sl,
                       bool constant = false);
    /// The array that a select of one of its elements names. A reference to an
    /// element adds no entry to a constant one (UNSPECIFIED_BEHAVIOR J15).
    Val selectedArray(const Place& place, slang::SourceLocation sl);
    /// The place of a whole slot.
    Place placeOfSlot(sir::SlotId s) {
        Place p;
        p.slot = s;
        p.type = design_.slot(s).type;
        return p;
    }
    /// Bits lsb .. lsb + width - 1 of an integral place: a member of a
    /// packed structure, or a part of a member or part.
    Place narrow(Place base, std::int64_t lsb, std::uint32_t width, slang::SourceLocation sl);
    Place narrowRuntime(Place base, const Val& pos, std::uint32_t width, slang::SourceLocation sl);
    Val loadPlace(const Place& p, slang::SourceLocation sl);
    /// The selected bits of `all`, the whole value that a Bits place is in.
    Val selectedBits(const Place& p, Val all, slang::SourceLocation sl);
    /// `all` with `bits` in place of those that a Bits place at a constant
    /// position selects; a bit outside the value goes nowhere (11.5.1).
    Val replacedBits(const Place& p, const Val& all, const Val& bits, slang::SourceLocation sl);
    struct EventNbaCapture {
        sir::NbaLayout layout;
        std::vector<sir::Operand> values;
    };
    sir::Type operandType(const sir::Operand& operand);
    sir::NbaValueId captureNbaValue(EventNbaCapture&, const Val&, slang::SourceLocation);
    void captureNbaWrite(EventNbaCapture&, const Place&, const Val&, slang::SourceLocation);
    void captureNbaStringChar(EventNbaCapture&, const Place&, const Val&, slang::SourceLocation);
    Val eventNbaCount(const ast::TimingControl&, slang::SourceLocation);
    /// ->> with an event control (15.5.1), an update that writes nothing.
    void lowerEventNbTrigger(const ast::EventTriggerStatement& trigger, slang::SourceLocation sl);
    void finishEventNba(EventNbaCapture&, const ast::TimingControl&, const Val&,
                        slang::SourceLocation);
    Val lowerEventNba(const ast::AssignmentExpression&);
    void resizeElementModes(const ast::AssignmentExpression& a, const Place& target,
                            const Val& made, slang::SourceLocation sl);
    void storePlace(const Place& p, const Val& v, bool nonblocking, slang::SourceLocation sl,
                    std::optional<Val> delay = std::nullopt, EventNbaCapture* event = nullptr);
    /// What a read or write of a place covers (SIR_SPEC.md 3.4).
    sir::SlotRange rangeOf(const Place& p) const;
    Val lowerAssignment(const ast::AssignmentExpression& a);
    /// An unpacked array in a slot, or a sub-array of one selected by
    /// constant indices (declared index values).
    struct ArrayTarget {
        sir::SlotId slot{0};  ///< When home is Slot.
        std::vector<std::int64_t> indices;
        Place::Home home = Place::Home::Slot;
        sir::FrameVarId frame{0};   ///< When home is Frame or Ref.
        std::optional<Val> object;  ///< When home is Object: the object,
        sir::ClassFieldId field{};  ///< and its field.
        [[nodiscard]] sir::FrameVarId frameHome() const { return frame; }
    };
    /// An unpacked array: a slot, an array frame variable, or what an array
    /// ref argument refers to.
    struct ArrayBase {
        ArrayBase(sir::SlotId s)
            : slot(s) {}  // NOLINT(google-explicit-constructor): the usual base
        ArrayBase(Place::Home h, sir::FrameVarId f) : home(h), frame(f) {}
        ArrayBase(const Val& o, sir::ClassFieldId f)
            : home(Place::Home::Object), object(o), field(f) {}
        Place::Home home = Place::Home::Slot;
        sir::SlotId slot{0};        ///< When home is Slot.
        sir::FrameVarId frame{0};   ///< When home is Frame or Ref.
        std::optional<Val> object;  ///< When home is Object: the object,
        sir::ClassFieldId field{};  ///< and its field.
    };
    static ArrayBase baseOf(const ArrayTarget& a) {
        if (a.object) return {*a.object, a.field};
        return a.home == Place::Home::Slot ? ArrayBase{a.slot} : ArrayBase{a.home, a.frame};
    }
    const std::vector<sir::ArrayDim>& dimsOf(const ArrayBase& b);
    sir::Type elemTypeOf(const ArrayBase& b);
    /// The value type of the variable an Element or Bits place is in (one
    /// element of an array).
    sir::Type homeType(const Place& p);
    std::optional<ArrayTarget> arrayTarget(const ast::Expression& e);
    /// The writes of an aggregate assignment: each place with the value it
    /// gets, all computed before any is written (VALUE_SEMANTICS.md 3.13).
    using Stores = std::vector<std::pair<Place, Val>>;
    /// Whether these are delayed writes of a net of a user-defined nettype,
    /// which one instruction makes (SIR_SPEC.md 5.4).
    bool writesNettype(const Stores& stores) const;
    void driveWhole(const Stores& stores, slang::SourceLocation sl);
    /// Lowers the several writes of one assignment, `writes`, as writes that
    /// belong together: an event control sees all of them or none (10.4,
    /// 11.4.12; SIR_SPEC.md 5.3).
    template <typename Writes>
    void asOneWrite(bool nonblocking, const std::optional<Val>& delay, const EventNbaCapture* event,
                    slang::SourceLocation sl, Writes&& writes) {
        // The kernel joins the writes of an update after an event.
        if (b_.joinsWrites || b_.dead || event != nullptr) return writes();
        std::vector<sir::Operand> kind;
        if (nonblocking || delay) kind.push_back(sir::Operand::str("nba"));
        if (delay) kind.push_back(delay->op);
        const auto first = b_.block;
        const auto at = block(first).instrs.size();
        const auto withdraw = [&] {
            b_.joinsWrites = false;
            auto& instrs = block(first).instrs;
            instrs.erase(instrs.begin() + static_cast<std::ptrdiff_t>(at));
        };
        emitVoid(sir::Op::WritesBegin, kind, sl);
        b_.joinsWrites = true;
        try {
            writes();
        } catch (...) {  // A write that is reported; the other statements go on.
            withdraw();
            throw;
        }
        if (b_.block != first || b_.dead) return withdraw();
        b_.joinsWrites = false;
        emitVoid(sir::Op::WritesEnd, std::move(kind), sl);
        joinedWrites_ = true;
    }
    /// Takes the marks of asOneWrite out again where no expression of an
    /// event control reads two of the writes.
    void dropJoinedWrites();
    bool joinedWrites_ = false;
    void flushStores(const Stores& stores, bool nonblocking, slang::SourceLocation sl,
                     const std::optional<Val>& delay = std::nullopt,
                     EventNbaCapture* event = nullptr);
    /// The element of array s at constant declared indices.
    Place elementPlace(const ArrayBase& s, const std::vector<std::int64_t>& indices);
    /// Computes an unpacked array value for the (sub-)array of s at
    /// `indices`, element by element: here a pattern or another array, and
    /// with assignAggregate what else can be a source.
    void assignArray(const ArrayBase& s, std::vector<std::int64_t> indices,
                     const ast::Expression& rhs, Stores& out, slang::SourceLocation sl);
    void copyArray(const ArrayBase& to, std::vector<std::int64_t> toIndices, const ArrayBase& from,
                   std::vector<std::int64_t> fromIndices, Stores& out, slang::SourceLocation sl);
    /// The number of the element at the given declared indices
    /// (SIR_SPEC.md 4.2).
    std::uint32_t elementNumber(const sir::Slot& slot,
                                const std::vector<std::int64_t>& indices) const;

    // Subroutines (lower_sub.cpp).
    /// The subroutine row of a function or task for the current instance,
    /// lowered on its first call.
    sir::SubroutineId subroutineOf(const ast::SubroutineSymbol& sym, slang::SourceLocation sl);
    /// The subroutine that declares a symbol, if any (within its instance).
    static const ast::SubroutineSymbol* declaringSubroutine(const ast::Symbol& s);
    struct CoveragePoint {
        const ast::Symbol* symbol = nullptr;
        const ast::Expression* expression = nullptr;
        const ast::Expression* guard = nullptr;
        struct IllegalBin {
            std::string name;
            std::vector<CoverageRange> ranges;
            const ast::Expression* guard = nullptr;
        };
        std::vector<CoverageBin> bins;
        std::vector<IllegalBin> illegal;
        std::uint32_t threshold = 1, weight = 1, typeWeight = 1;
        std::uint32_t left = UINT32_MAX, right = UINT32_MAX;
        // The bins the kernel matches against the sampled value (SIR_SPEC,
        // "Functional covergroup records in format 1").
        using Step = sir::TransitionLayout<slang::SVInt>::Step;
        struct Transition {
            const char* marker = "transition bin";
            std::string name;
            std::uint32_t guard = UINT32_MAX;
            std::vector<std::vector<Step>> alternatives;
            /// The bins declaration, and the values of the last items, which a
            /// cross's binsof reads (19.6.1).
            const ast::Symbol* symbol = nullptr;
            std::vector<CoverageRange> last;
            /// Of a counted bin (19.5.2).
            CoverageBinName binName{};
        };
        struct Default {
            const char* marker = "default bin";
            std::string name;
            std::uint32_t guard = UINT32_MAX;
            std::vector<std::vector<CoverageRange>> sets;
            /// Of each counter.
            std::vector<CoverageBinName> binNames{};
        };
        /// A value or a bound of a bin as the source writes it: a constant, or
        /// an expression that each construction evaluates.
        struct RunBound {
            std::optional<slang::SVInt> value;
            const ast::Expression* expression = nullptr;
        };
        /// The values of an entry of a list: constant ones as the point holds
        /// them, or the operands of a `value`, a `range`, a `pattern` or, for a
        /// set expression, the `elements` or `pattern elements`.
        struct RunValue {
            const char* kind = nullptr;
            std::vector<CoverageRange> held;
            RunBound low, high;
            slang::SourceLocation at;
        };
        /// An item of a transition: its repetition and its values.
        struct RunStep {
            std::uint32_t kind = 0;
            RunBound min, max;
            std::vector<RunValue> values;
        };
        struct RunBin {
            const ast::Symbol* symbol = nullptr;
            const char* kind = "bins";
            std::string name;
            slang::SourceLocation at;
            std::uint32_t guard = UINT32_MAX;
            std::uint32_t form = 0;  ///< One bin, one for each value, or `size` bins.
            RunBound size;
            std::vector<RunValue> values;
            /// A `with` clause that the construction asks about each value,
            /// and its `item`, if it names it.
            const ast::Expression* with = nullptr;
            const ast::Symbol* iterator = nullptr;
            std::vector<std::vector<RunStep>> alternatives;  ///< Of transitions.
        };
        /// All bins of a point some of which read values of the run; `bins`,
        /// `illegal`, `sets`, `transitions` and `defaults` are then empty.
        std::vector<RunBin> run;
        /// Of `run`: type_option.distribute_first (19.7.1).
        bool distributesFirst = false;
        std::vector<std::vector<CoverageRange>> sets;
        std::vector<Transition> transitions;
        std::vector<Default> defaults;
        std::vector<const ast::Expression*> guards;
        /// A coverpoint's type: the values its bins hold (19.5.7). A real
        /// one has the places of its numbers (coverage_real.h), and only the
        /// numbers of a shortreal if it is one.
        std::uint32_t width = 0;
        bool isSigned = false, fourState = false;
        bool real = false, shortReal = false;
        void setType(const ast::Type& type);
        /// A value of a bin as the point's type has it.
        slang::ConstantValue memberValue(const slang::SVInt& value) const;
        /// A cross of more than two points: all of them, `left` and `right`
        /// first. Its bins of its own, as boxes of the points' bin ordinals.
        std::vector<std::uint32_t> points;
        /// The points of any cross.
        std::vector<std::uint32_t> crossed() const {
            return points.empty() ? std::vector{left, right} : points;
        }
        using Box = std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>>;
        /// A step of a select expression that the construction evaluates, as
        /// SIR_SPEC's "declared cross" has it.
        struct RunSelect {
            const char* step = "all";
            std::uint32_t point = 0;  ///< Its ordinal in the cross.
            sir::CrossRanges ordinals;
            std::uint32_t declaration = UINT32_MAX;
            bool intersects = false;
            std::vector<RunValue> values;
            /// Of a `with` clause and a set expression: the expression, where
            /// it is, and how many value tuples it needs, or nothing for all.
            const ast::Expression* expression = nullptr;
            std::optional<RunBound> need;
            /// Of a clause: the first step of what it filters, and the
            /// iterators that it reads, by the ordinals of their points.
            std::size_t first = 0;
            std::map<std::uint32_t, const ast::ValueSymbol*> reads;
        };
        struct CrossBin {
            const char* marker = "cross bin";
            std::string name;
            std::uint32_t guard = UINT32_MAX;
            std::vector<Box> boxes;
            slang::SourceLocation at;
            std::vector<RunSelect> run;
        };
        std::vector<CrossBin> crossBins;
        /// Whether `crossBins` have `run` and no boxes: some of them depend on
        /// values of the run.
        bool runCross = false;
        /// cross_retain_auto_bins of a cross and detect_overlap of a point (19.7).
        bool retainAutomatic = true, detectOverlap = false;
        /// Not a point that a derived covergroup overrides and that only a
        /// cross of its base still reads (19.4.1).
        bool counted = true;
        bool matchesValues() const { return !transitions.empty() || !defaults.empty(); }
        /// The value sets that the kernel matches: those of the transitions,
        /// then those of the default bins.
        std::vector<std::span<const CoverageRange>> matchedSets() const;
        /// The kernel matches values of at most 64 bits. For a wider point it
        /// takes one bit for each set instead, which tells whether the value
        /// is in the set (SIR_SPEC, the same section).
        bool matchesBySets() const { return width > 64 && matchesValues(); }
        /// The names of the counters, as the record has them (SIR_SPEC,
        /// "Functional covergroup records in format 1").
        std::vector<CoverageBinName> counterNames() const;
    };
    /// An instance option that a construction sets (19.7): a constant, or
    /// an expression that new evaluates. at_least and weight are in the
    /// layout when they are constant.
    struct CoverageOptionInit {
        std::uint32_t item = UINT32_MAX;  ///< UINT32_MAX: the covergroup.
        std::string_view name;
        const ast::Expression* expression = nullptr;  ///< Set when not constant.
        slang::ConstantValue value;
    };
    struct CoverageLayout {
        std::vector<CoveragePoint> items;
        std::vector<CoverageOptionInit> options;
        std::uint32_t ordinal = 0, weight = 1;
        /// The group's type_option.weight (19.7.1).
        std::uint32_t typeWeight = 1;
        bool mergeInstances = false, individualQueries = false;
        /// The group or an item has a type_option.weight other than 1.
        bool typeWeights = false;
        /// A covergroup with constructor arguments, or whose bins read
        /// constants of an object: each construction lays out its own bins,
        /// and the kernel matches every value bin (19.3).
        bool perInstance = false;
        /// type_option.strobe and type_option.distribute_first (19.7.1).
        bool strobe = false, distributeFirst = false;
    };
    /// The constant values of the actual arguments of one construction, by
    /// formal; a formal whose actual is not constant has none.
    struct CoverageBinding {
        std::vector<std::pair<const ast::ValueSymbol*, slang::ConstantValue>> values;
        std::string key;
        slang::SourceLocation site;
    };
    const CoverageBinding* coverageBinding_ = nullptr;
    /// Gives the formals of the construction being laid out their values.
    void bindCoverageArguments(ast::EvalContext& context) const;
    std::map<std::pair<const ast::CovergroupType*, std::string>, CoverageLayout> coverageLayouts_;
    std::map<const ast::CovergroupType*, CoverageLayout> coverageShapes_;
    /// Of covergroups without arguments: whether bins read values of the run.
    std::map<const ast::CovergroupType*, bool> coverageRuns_;
    // Bins that read values of the run (lower_declared_bins.cpp).
    /// Whether a value of a covergroup is not constant because of the
    /// arguments or the constants of an object that it reads.
    bool readsRunValue(const ast::CovergroupType& group, const ast::Expression& e) const;
    /// Whether an expression of a covergroup names an argument or a property,
    /// or calls a method of an object, whose value it reads.
    bool namesRunValue(const ast::CovergroupType& group, const ast::Expression& e) const;
    /// The type of an argument that each instance keeps for the expressions
    /// that read it when it samples: a number. Nothing for others, which only
    /// a construction reads.
    std::optional<sir::Type> keptCoverageArgument(const ast::FormalArgumentSymbol& formal,
                                                  slang::SourceLocation sl);
    /// CoverageLayout::perInstance of a covergroup.
    bool laysOutAtConstruction(const ast::CovergroupType& group);
    /// A constant value as written, before its cast to the point's type
    /// (19.5.7); '0, '1, 'x and 'z fill the point (5.7.1).
    slang::SVInt writtenCoverageBound(const ast::CovergroupType& group, const ast::Expression& e,
                                      const CoveragePoint& point);
    /// Refuses values of the run in the bins of a point that has none.
    void checkRunPoint(const CoveragePoint& point, slang::SourceLocation at);
    /// An entry of a bin's list that reads values of the run, or nothing.
    std::optional<CoveragePoint::RunValue> runCoverageValue(const ast::CovergroupType& group,
                                                            const ast::Expression& entry,
                                                            const CoveragePoint& point,
                                                            bool wildcard);
    /// The same for a set expression (19.5.1.2) that does.
    CoveragePoint::RunValue runCoverageSet(const ast::CoverageBinSymbol& bin,
                                           const ast::Expression& set, const CoveragePoint& point);
    /// The elements of a set expression as a queue, for the construction.
    Val coverageSetElements(const ast::Expression& set);
    /// Which members of a list of values a `with` clause keeps (19.5.1.1): a
    /// queue with one bit for each. `values` is the list as operands of the
    /// record.
    Val keptCoverageMembers(const CoveragePoint::RunBin& bin, sir::Type type,
                            std::span<const sir::Operand> values);
    /// A size of an array of bins or a repetition of a transition.
    CoveragePoint::RunBound runCoverageCount(const ast::CovergroupType& group,
                                             const ast::Expression& e);
    /// The bins of a point some of which read values of the run, as the
    /// record has them: `bins` has the entries of the lists of `symbols`,
    /// whose constant parts are in `declarations`. Takes the automatic bins
    /// of `item` over.
    std::vector<CoveragePoint::RunBin>
    declaredRunBins(const ast::CovergroupType& group, CoveragePoint& item,
                    const std::vector<const ast::CoverageBinSymbol*>& symbols,
                    const std::vector<sir::DeclaredBins<slang::SVInt>>& declarations,
                    std::vector<CoveragePoint::RunBin> bins,
                    const std::vector<const ast::CoverageBinSymbol*>& defaults,
                    bool distributeFirst);
    /// Appends the group `declared bins` of a point to a constructor's
    /// record, and the guards that it names to `guards`.
    void appendDeclaredBins(const CoveragePoint& item, slang::SourceLocation site,
                            std::vector<sir::Operand>& args, std::set<std::uint32_t>& guards);
    /// One bit for each of `count` positions: whether a `with` clause is
    /// true with the iterators that `bind` sets there.
    Val keptBits(const Val& count, const ast::Expression& clause,
                 slang::function_ref<void(const Val&)> bind);
    /// The same as appendDeclaredBins for the group `declared cross` of a
    /// cross. `records` has the operands of each point's record.
    void appendDeclaredCross(const CoverageLayout& layout, const CoveragePoint& item,
                             slang::SourceLocation site,
                             const std::vector<std::vector<sir::Operand>>& records,
                             std::vector<sir::Operand>& args, std::set<std::uint32_t>& guards);
    /// The values of a list as entries of a declaration. `site` is the place of
    /// the construction.
    void appendRunValues(const std::vector<CoveragePoint::RunValue>& values, sir::Type type,
                         slang::SourceLocation site, std::vector<sir::Operand>& args);
    void appendRunBound(const CoveragePoint::RunBound& bound, slang::SourceLocation at,
                        slang::SourceLocation site, std::vector<sir::Operand>& args);
    /// Reports an argument that has no value at a construction.
    void checkCoverageActuals(const ast::Expression& e, slang::SourceLocation site);
    /// The covergroups whose declarations checkCoverageDeclaration has
    /// checked, and whether each kept the rules.
    std::map<const ast::CovergroupType*, bool> coverageChecked_;
    /// What the functions that covergroup expressions call do besides
    /// computing their results (19.5).
    SubroutineEffects effects_;
    std::map<const ast::CovergroupType*, std::uint32_t> coverageOrdinals_;
    /// detect_overlap: a warning for each pair of value bins of a point
    /// that hold a common value (19.7).
    void warnCoverageOverlaps(const ast::CoverpointSymbol& symbol, const CoveragePoint& point);
    /// The items of a covergroup with arguments as every construction has
    /// them: expressions and guards, without bins.
    const CoverageLayout& coverageShape(const ast::CovergroupType& group);
    /// The guards of the bins of a coverpoint or cross, in declaration order.
    static std::vector<const ast::Expression*> coverageGuards(const ast::Symbol& item);
    /// The type of the values of a point, for the rules of its bins.
    static CoverageBinType coverageBinType(const ast::Type& type);
    void automaticCoverageBins(CoveragePoint& point, const ast::CoverpointSymbol& symbol,
                               std::uint32_t maximum);
    /// A constant value of a covergroup declaration, with the arguments of
    /// the construction being laid out; `what` names one that is not constant.
    slang::ConstantValue coverageConstant(const ast::CovergroupType& group,
                                          const ast::Expression& e, const char* what);
    /// The value of a type_option.real_interval.
    double coverageInterval(const ast::CovergroupType& group, const ast::Expression& e);
    /// An integral one.
    slang::SVInt coverageInteger(const ast::CovergroupType& group, const ast::Expression& e);
    /// A size of an array of bins or the number that an option gives.
    std::uint64_t coverageCount(const ast::CovergroupType& group, const ast::Expression& e);
    /// What part of a bin value or range a point's type does not hold (19.5.7).
    enum class CoverageLoss : std::uint8_t { None, Value, Range, Unknown };
    /// The covergroup name of an instance in the coverage file.
    static std::string coverageTypeName(const ast::CovergroupType& group);
    /// The type of the values that the bins of a point are compared with, and
    /// the value of a sample in it: of a real point the place of its number.
    sir::Type coverageType(const CoveragePoint& point, slang::SourceLocation sl);
    Val coverageValue(const CoveragePoint& point, slang::SourceLocation sl);
    /// The bits of matchesBySets, x for a value with x or z bits. `matchOf`
    /// gives whether the value is in some ranges.
    static sir::Type coverageSetsType(const CoveragePoint& point);
    Val coverageSetsOf(const CoveragePoint& point, const Val& value,
                       const std::function<Val(std::span<const CoverageRange>)>& matchOf,
                       slang::SourceLocation sl);
    /// Appends the values that a value or a range of a bins declaration or
    /// an intersect list gives a point (19.5.7; a `$` bound is a limit of its
    /// type, 11.4.13).
    CoverageLoss coverageEntry(const ast::CovergroupType& group, const ast::Expression& entry,
                               const CoveragePoint& point, std::vector<CoverageRange>& out);
    /// The same for a real point, a range as its intervals of this size.
    CoverageLoss realCoverageEntry(const ast::CovergroupType& group, const ast::Expression& entry,
                                   const CoveragePoint& point, double interval,
                                   std::vector<RealCoverageMember>& out);
    /// The points of a cross and its bins of its own (19.6.1 to 19.6.3).
    void coverageCross(const ast::CovergroupType& group, const CoverageLayout& layout,
                       CoveragePoint& item, const ast::CoverCrossSymbol& cross);
    const CoverageLayout& coverageLayout(const ast::CovergroupType& group,
                                         const CoverageBinding* binding = nullptr);
    /// Appends the operands of each range, two for one.
    void appendHeldRanges(std::vector<sir::Operand>& out, const std::vector<CoverageRange>& ranges,
                          sir::Type type, slang::SourceLocation sl);
    void appendCoverageRanges(std::vector<sir::Operand>& out,
                              const std::vector<CoverageRange>& ranges, sir::Type type,
                              slang::SourceLocation sl);
    Val lowerCoverageNew(const ast::NewCovergroupExpression& expression);
    /// The construction of an instance of `group`, which is that of the
    /// expression or extends it. `given` has the values of the actuals, by
    /// formal, when they are evaluated already; one that the instance does
    /// not keep has no type.
    Val constructCoverage(const ast::CovergroupType& group,
                          const ast::NewCovergroupExpression& expression,
                          const std::vector<Val>* given);

    // Covergroups that extend others (19.4.1; lower_covergroup_inheritance.cpp).
    /// An item of a covergroup, its own or inherited.
    struct CoverageMember {
        const ast::Symbol* symbol = nullptr;
        /// False for a point that only a cross of the base still reads.
        bool counted = true;
    };
    /// The points and crosses of a covergroup. Those of its base come first
    /// and in the same places, where an item of the same name replaces one,
    /// so that an ordinal of the base is one of every covergroup that
    /// extends it; the points that do not count come last.
    static std::vector<CoverageMember> coverageItems(const ast::CovergroupType& group);
    /// The options of a covergroup and those of its base that it does not
    /// give itself.
    static std::vector<const ast::CoverageOptionSetter*>
    coverageOptions(const ast::CovergroupType& group);
    static const ast::CovergroupType* coverageBase(const ast::CovergroupType& group);
    static bool extendsCoverage(const ast::CovergroupType& group, const ast::CovergroupType& base);
    /// Whether a class may extend the covergroup: which one an object has
    /// then follows its class, which only the run knows.
    bool coverageMayBeExtended(const ast::CovergroupType& group);
    std::optional<std::set<std::string_view>> extendedCoverage_;
    /// The property of the base class whose covergroup that of `property`
    /// extends: the two are one property of the object. None for others.
    static const ast::ClassPropertySymbol*
    extendedCovergroup(const ast::ClassPropertySymbol& property);
    /// The object whose covergroup the expression names.
    Val coverageObject(const ast::Expression& handle, slang::SourceLocation sl);
    /// What a made method does with the covergroup of the object's class.
    struct CoverageOperation {
        enum class Kind : std::uint8_t {
            New,
            Sample,
            Percent,         ///< get_coverage
            Covered,         ///< its count of covered bins
            Defined,         ///< its count of all bins
            TypeOption,      ///< reads type_option.member
            StoreTypeOption  ///< writes it
        };
        Kind kind = Kind::New;
        const ast::CovergroupType* group = nullptr;  ///< As the source names it.
        const ast::Symbol* item = nullptr;
        std::string_view member;                                ///< Of type_option.
        const ast::NewCovergroupExpression* created = nullptr;  ///< Of New.
        const ast::SubroutineSymbol* method = nullptr;          ///< Of Sample.
        bool operator==(const CoverageOperation&) const = default;
    };
    std::vector<CoverageOperation> coverageOperations_;
    /// The call of the made method that does `operation` for the object.
    Val dispatchCoverage(const CoverageOperation& operation, const Val& object,
                         std::vector<sir::Operand> actuals, slang::SourceLocation sl);
    std::vector<MadeParameter> coverageParameters(const CoverageOperation& operation,
                                                  slang::SourceLocation sl);
    static sir::Type coverageResult(const CoverageOperation& operation);
    /// Its body in one class: what it returns.
    Val lowerCoverageOperation(const CoverageOperation& operation, sir::ClassId owner,
                               slang::SourceLocation sl);
    /// Gives the formals of sample() their values (19.8.1).
    void bindSampleFormals(const ast::CovergroupType& group, const ast::SubroutineSymbol& method,
                           std::span<const Val> actuals, slang::SourceLocation sl);
    /// One sample of an instance: its guards, values and bins (19.3, 19.8).
    void lowerCoverageSample(const ast::CovergroupType& group, const CoverageLayout& layout,
                             const Val& handle, slang::SourceLocation sl);
    /// The process that samples an instance at each occurrence of the
    /// covergroup's event, when the kernel does not watch it (19.3).
    /// What makes a covergroup sample: an event and its `iff`, if any.
    struct SamplingTerm {
        sir::Operand event;
        const ast::Expression* iff = nullptr;
        slang::SourceLocation at;
    };
    /// The begin (first) and the end of a block, a task, a function or a method
    /// that a covergroup samples at (19.3; lower_block_event.cpp).
    struct BlockEvent {
        bool anywhere = false;  ///< In every activation: the event is `slot`.
        bool ofObject = false;  ///< In the calls of one object: its hidden `field`.
        sir::SlotId slot{sir::kNone};
        sir::ClassFieldId field{sir::kNone, 0};
    };
    std::map<const ast::Symbol*, std::array<BlockEvent, 2>> blockEvents_;
    void noteBlockEvents(const ast::CovergroupType& group);
    void declareBlockEvents(const ast::ClassType& type, sir::ClassId id);
    void initializeBlockEvents(const ast::ClassType& type, slang::SourceLocation sl);
    sir::SlotId blockEventSlot(BlockEvent& noted);
    void triggerBlockEvent(const ast::Symbol* symbol, bool begin, slang::SourceLocation sl);
    std::vector<SamplingTerm> blockEventTerms(const ast::CovergroupType& group,
                                              const ast::BlockEventListControl& list);
    /// The Postponed process that takes the samples of a strobed covergroup.
    sir::ProcessId coverageStrobe(const ast::CovergroupType& group, const CoverageLayout& layout,
                                  slang::SourceLocation sl);
    sir::ProcessId coverageSampler(const ast::CovergroupType& group, const CoverageLayout& layout,
                                   const ast::TimingControl& event, slang::SourceLocation sl);
    std::optional<Val> lowerCoverageMethod(const ast::CallExpression& call);
    /// A member of the option or type_option structure of a covergroup,
    /// coverpoint or cross (19.7, 19.10).
    struct CoverageOptionAccess {
        const ast::CovergroupType* group = nullptr;
        const ast::Symbol* item = nullptr;          ///< A point or cross; none for the group.
        const ast::Expression* instance = nullptr;  ///< The covergroup handle, if named.
        bool type = false;
        std::string_view member;
        const ast::Type* valueType = nullptr;
    };
    static std::optional<CoverageOptionAccess> coverageOptionAccess(const ast::Expression& e);
    struct OptionRead {
        slang::SourceLocation at;
        bool type = false;  ///< Of type_option, not of an instance's option.
    };
    /// Refuses the reads of options that a process waits on (9.4, 10.3.2):
    /// the coverage runtime tells nobody that an option changed.
    void
    refuseOptionWaits(const std::map<sir::ProcessId, std::set<sir::SubroutineId>>& implicitCallees);
    /// Whether a symbol is the option or type_option structure that slang
    /// declares in a covergroup, point or cross (19.7). The coverage runtime
    /// holds its members, so it has no storage of its own.
    static bool isCoverageOptions(const ast::Symbol& symbol);
    Val lowerCoverageOption(const CoverageOptionAccess& access, slang::SourceLocation sl);
    void lowerCoverageOptionInits(const ast::CovergroupType& group, const CoverageLayout& layout,
                                  const Val& handle, slang::SourceLocation sl);
    Val lowerCoverageOptionStore(const CoverageOptionAccess& access,
                                 const ast::AssignmentExpression& a);
    std::uint32_t coverageItemOrdinal(const ast::CovergroupType& group, const ast::Symbol* item,
                                      slang::SourceLocation sl);
    void checkTransitionLengths(const ast::CoverageBinSymbol& bin);
    void checkCoverageDeclaration(const ast::CovergroupType& group);
    /// The bins of a cross of its own, in order.
    static std::vector<const ast::CoverageBinSymbol*>
    coverageCrossBins(const ast::CoverCrossSymbol& cross);
    /// Whether a select expression reads a value of the run.
    bool selectReadsRunValue(const ast::CovergroupType& group, const ast::BinsSelectExpr& e) const;
    std::optional<std::uint64_t> coverageMatches(const ast::CovergroupType& group,
                                                 const ast::Expression* e);
    /// The value of a type option as the declaration gives it (19.7.1).
    Val declaredTypeOption(const CoverageOptionAccess& access);
    Val lowerCall(const ast::CallExpression& call);
    /// A ref to the actual of a ref argument (SIR_SPEC.md 8), or to the
    /// element of it that `index` selects.
    Val refOf(const ast::Expression& actual, bool isConst, slang::SourceLocation sl,
              const std::optional<Val>& index = {});
    /// The memory operand of a memory file task whose address arguments are
    /// `addresses` (SIR_SPEC.md 8).
    sir::Operand memoryOperand(const ast::Expression& memory,
                               std::span<const ast::Expression* const> addresses, bool loads,
                               const std::string& task, slang::SourceLocation sl);
    void lowerMemoryFile(const ast::CallExpression& call, slang::SourceLocation sl);
    /// The operand of a fixed-size unpacked array argument (SIR_SPEC.md 8).
    sir::Operand arrayArgument(const ast::Expression& actual, const sir::Param& prm,
                               const std::vector<sir::ArrayDim>& dims, sir::TypeId declared,
                               slang::SourceLocation sl);
    void lowerReturn(const ast::Expression* e, slang::SourceLocation sl);
    /// The parameters of a variable passed by reference to the subroutine
    /// being lowered, which its symbol names there: the first and how many.
    std::pair<std::uint32_t, std::uint32_t> refParams(const ast::VariableSymbol& v);
    /// The operands that pass `actual` by reference to a formal of type
    /// `formal`, in the order of refParams.
    void refArguments(const ast::Expression& actual, const ast::Type& formal, bool isConst,
                      std::vector<sir::Operand>& ops, slang::SourceLocation sl);
    /// The format and value arguments of $display, $write and $sformatf.
    /// `radix` is how values without a specifier print: 'd', or 'b', 'o'
    /// or 'h' for the forms with that suffix (SYSTEM_TASKS.md 3.1).
    /// `formatOf` names the task when the first of `args` is its format
    /// whatever its form ($sformat and $sformatf, SYSTEM_TASKS.md 3.13);
    /// it is empty for the tasks that take only string literals as formats.
    void lowerFormatArgs(std::span<const ast::Expression* const> args,
                         std::vector<sir::Operand>& ops, slang::SourceLocation sl, char radix = 'd',
                         std::string_view formatOf = {}, std::vector<Val>* observed = nullptr);
    /// The body of a $monitor or $fmonitor process: the arguments are
    /// evaluated once, compared with the values shown last, and printed
    /// when one differs or nothing was shown yet (SYSTEM_TASKS.md 4).
    void lowerMonitor(std::span<const ast::Expression* const> args, char radix,
                      slang::SourceLocation sl);
    struct StrengthArgument {
        Val value;
        std::optional<Val> strength;
    };
    StrengthArgument captureStrengthArgument(const ast::Expression& expression);
    Val strengthPresentation(const StrengthArgument&, slang::SourceLocation);
    struct PatternArgument {
        sir::PatternId layout;
        std::vector<Val> values;
        std::optional<Val> scalar;
        std::optional<Val> strength;
    };
    sir::PatternId patternLayout(const ast::Type& type, slang::SourceLocation sl);
    /// The layout of an element of a container.
    sir::PatternId elementLayout(const ast::Type& element, slang::SourceLocation sl);
    /// The layout of a value that is text.
    sir::PatternId textLayout();
    PatternArgument capturePatternArgument(const ast::Expression& expression,
                                           bool strength = false);
    Val formatPatternArgument(const PatternArgument& argument, bool positional,
                              slang::SourceLocation sl);
    /// A call used as a statement, by a match item (16.11) or by a deferred
    /// assertion (16.4): of a method, a subroutine or a system task.
    void lowerCallStatement(const ast::CallExpression& call, bool voidCast,
                            slang::SourceLocation sl);
    /// Whether an argument is given its value when the call is reached: not an
    /// output, an inout or a ref, nor the object of a built-in method.
    static bool passedByValue(const ast::CallExpression& call, std::size_t argument);
    /// A system task call used as a statement.
    void lowerSystemTask(const ast::CallExpression& call);
    /// $strobe and $monitor and their b, o and h forms, and with file the
    /// same of $fstrobe and $fmonitor: a postponed process that displays,
    /// started by strobe or monitor (SIR_SPEC.md 7.1, 7.2).
    void lowerPostponed(const ast::CallExpression& call, bool monitor, bool file, char radix);
    /// The descriptor of a file task, as a 4-state 32-bit value (SYSTEM_TASKS.md 6).
    Val lowerDescriptor(const ast::Expression& e, slang::SourceLocation sl);

    // Constants.
    /// The value of an expression slang can evaluate as a constant.
    std::optional<slang::ConstantValue> constantValue(const ast::Expression& e,
                                                      const ast::Symbol* scope = nullptr);
    /// An operand that says what a comparison looks for (SIR_SPEC.md 5.2): a
    /// constant expression with x or z is one constant, whose x and z
    /// approximate two-state execution keeps (sir::seeksConstant).
    Val soughtExpr(const ast::Expression& e);
    /// The same as a 64-bit integer, if it is one without x or z bits.
    std::optional<std::int64_t> constInt(const ast::Expression& e);
    Val constant(sir::Type t, std::uint64_t a, std::uint64_t b = 0);
    /// A four-state constant of x in every bit, at any width.
    Val allXConstant(sir::Type t);
    /// A constant of any width, least significant word first.
    Val constantWords(sir::Type t, std::vector<std::uint64_t> a, std::vector<std::uint64_t> b);
    Val realConstant(sir::Type t, double d);
    /// The IEEE 754 bits of a real value, as $realtobits gives them, and back.
    Val bitsOfReal(const Val& real, slang::SourceLocation sl);
    Val realOfBits(const Val& bits, sir::Type real, slang::SourceLocation sl);
    Val stringConstant(std::string bytes);
    /// Lowers a string method call (6.16) or a call of $sformatf.
    std::optional<Val> lowerStringCall(const ast::CallExpression& call, slang::SourceLocation sl);
    /// Lowers an enumeration method call (6.19.5).
    std::optional<Val> lowerEnumCall(const ast::CallExpression& call, slang::SourceLocation sl);
    Val constantFrom(const slang::ConstantValue& cv, sir::Type t, slang::SourceLocation sl);

    // Building blocks.
    sir::TempId newTemp() { return sir::TempId{numTemps()++}; }
    sir::BlockId newBlock();
    /// A new argument of block b (SIR_SPEC.md 5.1), where values join.
    Val blockParam(sir::BlockId b, sir::Type t);
    void setBlock(sir::BlockId b) {
        b_.block = b;
        b_.dead = false;
        if (!b_.statements.empty()) placeStatement(b_.statements.back(), Mark::Resume);
    }
    Val emit(sir::Op op, sir::Type t, std::vector<sir::Operand> ops, slang::SourceLocation sl);
    void emitVoid(sir::Op op, std::vector<sir::Operand> ops, slang::SourceLocation sl,
                  sir::ErrorOrigin origin = sir::ErrorOrigin::Unknown);
    /// Emits a terminator into the current block and marks the code after
    /// it unreachable until setBlock().
    void terminate(sir::Op op, std::vector<sir::Operand> ops, slang::SourceLocation sl);
    void emitInto(sir::BlockId b, sir::Op op, std::vector<sir::Operand> ops,
                  slang::SourceLocation sl);

    sir::Process& proc() { return design_.process(b_.proc); }
    /// The process or subroutine whose body is being lowered.
    sir::Owner bodyOwner() const {
        return b_.isSub ? sir::Owner::of(b_.sub) : sir::Owner::of(b_.proc);
    }
    // The parts of the body being lowered, a process or a subroutine.
    std::vector<sir::BasicBlock>& blocks() {
        return b_.isSub ? design_.subroutine(b_.sub).blocks : proc().blocks;
    }
    sir::BasicBlock& block(sir::BlockId b) { return blocks()[b.index()]; }
    std::vector<sir::FrameVar>& frameVars() {
        if (!b_.isSub) return proc().frame;
        sir::Subroutine& s = design_.subroutine(b_.sub);
        // A guard or a watch reads the frame of the body that waits (SIR_SPEC.md 7.2).
        if (!sir::readsWaiterFrame(s.kind)) return s.frame;
        return s.frameOf.kind == sir::Owner::Kind::Process
                   ? design_.process(s.frameOf.asProcess()).frame
                   : design_.subroutine(s.frameOf.asSubroutine()).frame;
    }
    sir::FrameVar& frameVar(sir::FrameVarId f) { return frameVars()[f.index()]; }
    std::uint32_t& numTemps() {
        return b_.isSub ? design_.subroutine(b_.sub).numTemps : proc().numTemps;
    }
    sir::Design& design() { return design_; }
    int precision() const { return precision_; }

    /// The design element of $timeunit, $timeprecision and $printtimescale:
    /// that of the caller, or the instance, `$unit` or `$root` that the call
    /// names, whose scale is the simulation's time unit (20.4.1, 20.4.2).
    struct ScaledElement {
        std::string name;
        sir::TimeScale scale;
    };
    ScaledElement scaledElement(const slang::ast::CallExpression& call, slang::SourceLocation sl);
    sir::TimeScale timeScale() const { return b_.scale; }

    /// The hierarchical name of the scope a symbol is declared in, for %m
    /// (SYSTEM_TASKS.md 3.8).
    std::string scopeNameOf(const ast::Symbol& sym) const;
    /// The slot of a net or static variable, created on first use.
    sir::SlotId slotOf(const ast::ValueSymbol& v, slang::SourceLocation sl);
    /// The slots of a static variable of an unpacked structure type, one
    /// per leaf in order, created on first use: the first one.
    sir::SlotId structSlots(const ast::ValueSymbol& v, slang::SourceLocation sl);
    /// Its first slot, whatever the type; the same of an automatic variable.
    sir::SlotId firstSlot(const ast::ValueSymbol& v, slang::SourceLocation sl);
    sir::FrameVarId firstFrameVar(const ast::VariableSymbol& v, slang::SourceLocation sl);
    /// The slot that holds an unpacked array parameter read at an index
    /// known when it runs, filled by the static-init of the scope it is
    /// declared in (SIR_SPEC.md 6); made on first use.
    sir::SlotId paramSlot(const ast::ParameterSymbol& p, slang::SourceLocation sl);
    /// The instance whose body declares a symbol: a package or compilation
    /// unit's row, or else the nearest instance body above it (slang gives
    /// every instance a body of its own). Nothing for a symbol outside both.
    std::optional<sir::InstanceId> declaringInstance(const ast::Symbol& s);
    /// A new slot for a leaf of variable v; {"", &type} is v itself.
    sir::SlotId newSlot(const ast::ValueSymbol& v, const Leaf& leaf, slang::SourceLocation sl,
                        bool defaultEligible = true);
    /// The frame variables of an automatic variable of a type that is kept
    /// leaf by leaf, one per leaf in order: the first one.
    sir::FrameVarId structFrameVars(const ast::VariableSymbol& v, slang::SourceLocation sl);
    /// Where the value an expression names lives: a frame variable or a
    /// slot. For an unpacked structure, its first leaf, the others
    /// following in order (SIR_SPEC.md 4.2).
    struct Storage {
        bool frame = false;
        sir::SlotId slot{0};     ///< Unless frame: the slot, or a structure's first leaf's.
        sir::FrameVarId var{0};  ///< When frame: the frame variable, or the first leaf's.
        /// In an array of structures: the indices of the element, outermost
        /// first, evaluated once (SIR_SPEC.md 4.2), and their values when
        /// all are constant.
        std::vector<sir::Operand> elem;
        bool dynamic = false;
        std::vector<std::int64_t> constIdx;
        /// A slice of the array dimension after `elem` (VALUE_SEMANTICS.md
        /// 3.13): the index of its left element, or the value that holds
        /// it when decided at run time, and how many elements it has, in
        /// the direction of the dimension.
        struct Slice {
            std::int64_t left = 0;
            std::optional<Val> leftAt;
            std::int64_t count = 0;
            const ast::Type* element = nullptr;  ///< Their type.
        };
        std::optional<Slice> slice;
        std::vector<MissedIndex> missed;
        /// A structure held by a class property: the object, evaluated once,
        /// and the field of the leaf (the first leaf's for the structure).
        std::optional<Val> object;
        sir::ClassFieldId field{};
        /// Element selects into the member containers of a dynamic
        /// container of structures, outermost first (SIR_SPEC.md 4.2): an
        /// index, or the key parts, each; and where they are written.
        std::vector<std::vector<sir::Operand>> selects;
        slang::SourceLocation selectsAt;
        /// The member containers selected together: the slot, frame variable
        /// or field index of the first one, how many there are, and how many
        /// of the selects from the first are into all of them. One entry for
        /// each container that is a member of the last one's elements.
        struct Family {
            std::uint32_t first = 0;
            std::uint32_t count = 0;
            std::size_t selects = 0;
        };
        std::vector<Family> families;
        /// In slots: what a read of any of its leaves adds to the implicit
        /// sensitivity, when not each leaf's own range (sensitivityOf).
        std::vector<sir::SlotRange> reads;
        /// The tags of the tagged unions around it, which a read of it
        /// reads as well (11.9) and a write does not.
        std::vector<NotedRead> tags;
        /// A copy of a part of an untagged union, which can only be read
        /// (SIR_SPEC.md 4.5).
        bool copied = false;
    };
    /// The one place a storage gets an index that is evaluated already, and
    /// its element at an index as written, which may be outside.
    static void addIndex(Storage& s, const Val& index);
    Storage elementAt(Storage s, std::int64_t index, const sir::ArrayDim& dim,
                      const ast::Type& element);
    static Storage elementAt(Storage s, const Val& index, const sir::ArrayDim& dim,
                             const ast::Type& element);
    /// The same for a place of an element, whose `array` becomes the element.
    static void addIndex(Place& p, const Val& index, const ast::Type*& array);
    static void addMissed(std::vector<MissedIndex>& missed, const Val& index,
                          const sir::ArrayDim& dim, const ast::Type& element);
    /// Whether an index is known and inside a dimension, as one bit.
    Val namesElement(const Val& index, const sir::ArrayDim& dim, slang::SourceLocation sl);
    /// What a read gives where an index named nothing (7.4.5, Table 7-1), and
    /// the declared initial value of a leaf of a type, if it has one (7.2.2).
    Val orDefault(const std::vector<MissedIndex>& missed, Val value, slang::SourceLocation sl);
    std::optional<Val> declaredDefault(const ast::Type& type, std::uint32_t leaf,
                                       std::span<const Val> indices, slang::SourceLocation sl);
    Val constantLeaf(const ast::Type& type, const slang::ConstantValue& value, std::uint32_t leaf,
                     std::span<const Val> indices, slang::SourceLocation sl);
    /// The value that a variable of a type has before any assignment.
    Val unassigned(sir::Type type);
    /// The elements that a slice of an array of dimension `d` names.
    Storage::Slice sliceOf(const ast::RangeSelectExpression& e, sir::ArrayDim d,
                           slang::SourceLocation sl);
    // Untagged unions that are not packed (SIR_SPEC.md 4.5): one value of
    // the width of the widest member, which every member reads from bit 0.
    /// The type of the vector, and how many bits a type takes in it.
    sir::Type overlayType(const ast::Type& type, slang::SourceLocation sl);
    std::uint32_t overlaidWidth(const ast::Type& type, slang::SourceLocation sl);
    /// The bits of the union's place that an expression names a part of; those
    /// of its value, which is evaluated now; and the value of such a part.
    Place overlaidPart(const ast::Expression& part, Place overlay, slang::SourceLocation sl);
    Place overlaidPlace(const ast::Expression& part, slang::SourceLocation sl);
    Place overlaidValue(const ast::Expression& part, Val& whole, slang::SourceLocation sl);
    Val lowerOverlaid(const ast::Expression& part, slang::SourceLocation sl);
    /// A structure or an array in a union: variables with a copy of its
    /// values, to read, and the places of its single values, to write.
    Storage overlaidCopy(const ast::Expression& part, slang::SourceLocation sl);
    void overlaidPlaces(const ast::Expression& part, std::vector<Place>& out,
                        slang::SourceLocation sl);
    void overlaidPlaces(const Place& whole, const ast::Type& type, std::vector<Place>& out,
                        slang::SourceLocation sl, bool first = false);
    static Place heldPlace(const Val& whole);
    /// The single values of the first member of a union's value; and in the
    /// places of the single values of a type, those of the first member in
    /// place of each union.
    std::vector<Val> firstMemberValues(const Val& whole, const ast::Type& overlay,
                                       slang::SourceLocation sl);
    void firstMemberPlaces(std::vector<Place>& places, std::size_t from, const ast::Type& type,
                           slang::SourceLocation sl);
    /// What %u and %z write of a structure, a fixed-size array or a union.
    Val rawMembers(const ast::Expression& e, slang::SourceLocation sl);
    /// slang's constant of a type with each untagged union in it, itself or an
    /// element of an array, as the vector that holds the active member; and
    /// the value that such a constant is.
    slang::ConstantValue storedConstant(const ast::Type& type, const slang::ConstantValue& value,
                                        slang::SourceLocation sl);
    void overlaidConstant(const ast::Type& type, const slang::ConstantValue& value,
                          std::uint64_t lsb, slang::SVInt& out, slang::SourceLocation sl);
    Val constantOf(const ast::Type& type, const slang::ConstantValue& value,
                   slang::SourceLocation sl);
    /// What a union holds before anything is written to it.
    Val overlayDefault(const ast::Type& type, slang::SourceLocation sl);
    Val lowerOverlayConditional(const ast::ConditionalExpression& e, slang::SourceLocation sl);
    /// Frame variables with a reference to each single variable that a
    /// member is stored in, in the instance that the handle names.
    Storage interfaceStorage(const ast::MemberAccessExpression& member, slang::SourceLocation sl);
    /// Writes the member containers of a container of structures, its
    /// initial value or the value of an assignment.
    void storeMembers(const Storage& dst, const Record& record, const ast::Expression& rhs,
                      slang::SourceLocation sl);
    /// What the iterator of a with clause stands for: a value, or where the
    /// leaves of a structure or fixed array are.
    using ArrayItem = std::variant<Val, Storage>;
    /// Evaluates an actual that a construction passes by value, as its
    /// formal's type (19.3, 13.5.1). Returns a value that expressions of the
    /// covergroup can read, a number or an array of integral elements, and
    /// nothing for others. A constant that nothing reads (`read`) needs no
    /// evaluation unless the instance keeps it.
    std::optional<ArrayItem> coverageActual(const ast::FormalArgumentSymbol& formal,
                                            const ast::Expression& actual, bool read);
    /// What an array method goes through (VALUE_SEMANTICS.md 7.9), evaluated
    /// once: the one description of the elements of an array, their order
    /// and their indices. A position counts them from 0, in the order in
    /// which the methods visit them.
    struct ArrayWalk {
        const ast::Type* type = nullptr;  ///< The array's canonical type.
        Val count;                        ///< How many elements it has.
        /// Queues, dynamic and associative arrays: the value; of structures,
        /// that of the first member container.
        Val container{};
        /// Containers of structures: the frame variables with the values of
        /// their member containers.
        std::optional<Storage> members;
        /// Fixed arrays: where the array is.
        std::optional<Storage> fixed;

        ArrayItem item(Lowerer& lower, const Val& position, slang::SourceLocation sl) const;
        /// The index that item.index gives (7.12.4).
        Val index(Lowerer& lower, const Val& position, slang::SourceLocation sl) const;
        /// The operands that select the element in its container: the
        /// position, or the parts of the key there.
        std::vector<sir::Operand> select(Lowerer& lower, const Val& position,
                                         slang::SourceLocation sl) const;
        /// The element at a position of a fixed array of this one's range.
        Storage place(Lowerer& lower, Storage array, const Val& position,
                      slang::SourceLocation sl) const;

    private:
        Val declared(Lowerer& lower, const Val& position, sir::Type as,
                     slang::SourceLocation sl) const;
    };
    using StreamOperand = ast::StreamingConcatenationExpression::StreamExpression;
    /// Values as streams of bits (VALUE_SEMANTICS.md 7.4; lower_bitstream.cpp).
    /// Whether an expression is a cast that takes a value as its bits and
    /// groups them anew (6.24.3).
    static bool regroupsBits(const ast::Expression& e);
    /// The bits of a value: one integral value, or a run-time queue of units.
    struct BitSource {
        Val value{};
        std::uint32_t unit = 0;  ///< The width of a unit; 0 for one value.
        Val units{};             ///< How many units the queue has.
        bool known() const { return unit == 0; }
    };
    BitSource unitsIn(const Val& queue, std::uint32_t unit, slang::SourceLocation sl);
    class BitWriter;
    class BitReader;
    /// The bits of an expression, in units that the parts of `target` have too.
    BitSource bitsOf(const ast::Expression& e, const ast::Type& target, slang::SourceLocation sl);
    /// Frame variables that hold the value of such a cast, evaluated now: the
    /// leaves of an aggregate, the member containers of a container of
    /// structures, or the one value.
    Storage castStorage(const ast::Expression& e);
    Val castValue(const ast::Expression& e);
    static const ast::Expression* singleElementCast(const ast::Expression& e);
    void checkBitstreamSize(sir::Op, const Val&, const Val&, slang::SourceLocation);
    /// The writes of such a cast between fixed sizes to `dst`; false for others.
    bool castToPlaces(const Storage& dst, const ast::Expression& e, Stores& out);
    /// An operand whose bits are taken, evaluated now: where it is, when it
    /// has more than one value.
    ArrayItem bitOperand(const ast::Expression& e, slang::SourceLocation sl);
    /// The value at `at`, or `at` itself when it has more than one.
    ArrayItem itemAt(const Storage& at, const ast::Type& type, slang::SourceLocation sl);
    ArrayWalk arrayWalk(const ast::Type& type, const ArrayItem& item, slang::SourceLocation sl);
    Storage rowStorage(std::span<const sir::Type> rows);
    /// How many bits such a value has now (20.6.2), as a u2(64) value.
    Val bitCount(const ast::Type& type, const ArrayItem& item, slang::SourceLocation sl);
    /// The storage that holds the result of an array method that gives a
    /// fixed array (`map`, 7.12.5), evaluated now; nothing for another
    /// expression.
    std::optional<Storage> arrayMethodStorage(const ast::Expression& e, slang::SourceLocation sl);
    /// A call of a function that returns its value in arguments: the frame
    /// variables in the caller that receive it (SIR_SPEC.md 8).
    Storage callAggregate(const ast::CallExpression& call);
    /// Frame variables of the running body that hold a value of an
    /// unpacked structure or array type, made now.
    Storage tempStorage(const ast::Type& t, slang::SourceLocation sl);
    /// What a pattern is matched with: a value, or the storage of an unpacked
    /// structure or array (lower_match.cpp).
    struct Subject {
        const ast::Type* type;
        std::variant<Val, Storage> at;
    };
    /// The parts that the names of a pattern take.
    using Bindings = std::vector<std::pair<const ast::PatternVarSymbol*, Subject>>;
    /// The expression, evaluated once, before the patterns.
    Subject matchSubject(const ast::Expression& e, ast::CaseStatementCondition condition);
    Subject fieldOf(const Subject& whole, const ast::FieldSymbol& field, slang::SourceLocation sl);
    Val matchBits(const Val& value, const Val& item, ast::CaseStatementCondition condition,
                  slang::SourceLocation sl);
    Val matchPattern(const ast::Pattern& p, const Subject& subject,
                     ast::CaseStatementCondition condition, Bindings& names);
    Val matchItem(const Subject& subject, const ast::Pattern& pattern,
                  const ast::Expression* filter, ast::CaseStatementCondition condition);
    Storage nameStorage(const ast::PatternVarSymbol& name, slang::SourceLocation sl);
    void bindNames(const Bindings& names, slang::SourceLocation sl);
    std::optional<Val> packedTag(const Val& value, const ast::PackedUnionType& type,
                                 slang::SourceLocation sl);
    /// A tagged union expression (11.9).
    Val lowerTagged(const ast::TaggedUnionExpression& e);
    /// A run-time error unless the tag names the member that is accessed.
    void checkTag(const Val& tag, const ast::FieldSymbol& member, slang::SourceLocation sl);
    /// The same for an unpacked one, before a member of it is read or
    /// written there.
    void checkTag(Storage& whole, const ast::FieldSymbol& member, slang::SourceLocation sl);
    /// The values that a tagged union expression, or a constant, gives the
    /// leaves of an unpacked tagged union (SIR_SPEC.md 4.8).
    void assignTagged(const Storage& dst, const ast::TaggedUnionExpression& e, Stores& out,
                      slang::SourceLocation sl);
    void assignTaggedConstant(const Storage& dst, const Record& type,
                              const slang::ConstantValue& value, Stores& out,
                              slang::SourceLocation sl);
    /// Stores in the leaves of `type` what they hold while the tag names
    /// another member.
    void clearIdle(const Storage& dst, const ast::Type& type, Stores& out,
                   slang::SourceLocation sl);
    /// The call itself; `ret` receives an aggregate return value.
    /// A call of an interface's task or function through a handle.
    Val lowerInterfaceCall(const ast::CallExpression& call, const Storage* retTo);
    /// A call of an `extern forkjoin` task: a fork-join of the calls of its
    /// definitions, or the one that the name leads to (25.7.4). `through` is
    /// the task of the instance that a virtual interface names, or null.
    void lowerBroadcast(const ast::CallExpression& call, const ast::SubroutineSymbol& task,
                        const ast::SubroutineSymbol* through,
                        const std::vector<const ast::Expression*>& actuals);
    Val lowerCallTo(const ast::CallExpression& call, const Storage* ret,
                    std::optional<sir::ClassId> construction = {}, bool baseConstruction = false);
    /// A statement of a function that schedules work to run after the
    /// function returns: where it is, and what it is.
    struct LaterWork {
        slang::SourceLocation at;
        std::string what;
    };
    /// The first such statement in `f` or in a function it calls, if any
    /// (13.4.4, SCHEDULER_SPEC.md 6.5).
    std::optional<LaterWork> laterWork(const ast::SubroutineSymbol& f);
    /// The storage `off` leaves after s, in the same element.
    static Storage leafAt(Storage s, std::uint32_t off);
    /// The number of its slot, frame variable or class field.
    static std::uint32_t firstNumber(const Storage& s) {
        return s.object ? s.field.index : s.frame ? s.var.index() : s.slot.index();
    }
    /// The reference a ref argument passes, to `st` (SIR_SPEC.md 8).
    Val refTo(const Storage& st, bool isConst, slang::SourceLocation sl);
    /// The element of a container of structures that `select` names in each
    /// of its member containers (SIR_SPEC.md 4.2).
    static Storage selectMember(Storage s, const ast::Type& container,
                                std::vector<sir::Operand> select, slang::SourceLocation sl);
    /// s with one more constant element index.
    Storage withIndex(Storage s, std::int64_t index);
    /// How many elements the array dimension after s's indices has, or its
    /// slice.
    std::int64_t lengthAt(const Storage& s);
    /// The position given by the index of an indexed slice, and the one that
    /// many elements after it (before it, if negative).
    Val slicePosition(const ast::Expression& index, slang::SourceLocation sl);
    Val movedPosition(const Val& at, std::int64_t elements, slang::SourceLocation sl);
    /// s with the index of the k-th of those elements from the left end.
    Storage nthAt(Storage s, std::int64_t k, slang::SourceLocation sl);
    /// Whether the leaf at s is an unpacked array beyond its element indices.
    bool isArrayLeaf(const Storage& s);
    /// The array at s, a leaf that is one.
    ArrayBase storageBase(const Storage& s);
    /// The constant element indices of s; reported when they are not.
    std::vector<std::int64_t> fixedIndices(const Storage& s, slang::SourceLocation sl);
    /// Copy remaining array dimensions while retaining evaluated prefixes.
    void copyArrayStorage(Storage dst, const Storage& src, Stores& out, slang::SourceLocation sl);
    /// The element of an unpacked array named by base and indices, its
    /// indices evaluated in order.
    Place arrayElementPlace(const ast::Expression& base,
                            const std::vector<const ast::Expression*>& indices,
                            slang::SourceLocation sl);
    /// The storage of a variable, a net or a member of an unpacked
    /// structure; nothing for other expressions. A slice of a fixed-size
    /// array only when `slices`, for the walks that take one.
    std::optional<Storage> storageOf(const ast::Expression& e, slang::SourceLocation sl,
                                     bool slices = false);
    std::optional<Storage> storageAt(const ast::Expression& e, slang::SourceLocation sl,
                                     bool slices = false);
    /// Whether an expression is a member of an unpacked structure.
    static bool isUnpackedMember(const ast::Expression& e);
    /// Whether an expression is an instance property of an object, or an
    /// element of one that is an unpacked array.
    static bool isObjectProperty(const ast::Expression& e);
    /// The place of one leaf: a frame variable or a whole slot.
    Place storagePlace(Storage st);
    /// The value of a leaf: through container.read values for the dynamic
    /// selects of a container of structures, which create nothing.
    Val loadStorage(const Storage& st, slang::SourceLocation sl);
    /// A target that may get no value from a cast, input function or
    /// associative traversal. Its indices, keys and handles are evaluated here,
    /// once, and its place is made only where it is written, so a write that
    /// does not happen makes no associative entry (7.8.7).
    struct TargetCapture {
        const ast::Expression* target = nullptr;
        std::map<const ast::Expression*, Val> values;
        std::map<const ast::Expression*, std::vector<sir::Operand>> keys;
    };
    TargetCapture captureTarget(const ast::Expression& target, slang::SourceLocation sl);
    void captureSelectors(const ast::Expression& e, slang::SourceLocation sl);
    Val loadTarget(const TargetCapture& capture);
    void storeTarget(const TargetCapture& capture, const Val& value, slang::SourceLocation sl);
    /// target = e for an unpacked type (7.6), the value taken first.
    void assignTarget(const TargetCapture& capture, const ast::Expression& e,
                      slang::SourceLocation sl);
    /// Evaluates an expression of any type whose value is not used.
    void discardValue(const ast::Expression& e, slang::SourceLocation sl);
    [[nodiscard]] bool derivesFrom(sir::ClassId derived, sir::ClassId base) const;
    /// The type a storage leaf holds, through its dynamic selects.
    sir::Type storageType(const Storage& st);
    /// The built-in methods of an associative array; of the member containers
    /// of an associative array of structures when `members` is given.
    Val lowerAssociativeMethod(const ast::CallExpression& call, const ast::Expression& self,
                               slang::SourceLocation sl,
                               const std::vector<Storage>* members = nullptr);
    /// The methods of a queue or dynamic array of structures, per member.
    Val lowerStructQueueMethod(const ast::CallExpression& call, const Record& record,
                               const std::vector<Storage>& members, slang::SourceLocation sl);
    /// object.ref for a variable field, including references across waits.
    Val objectReference(const Place& place, bool isConst, slang::SourceLocation sl);
    /// Makes a missing associative entry that a read-modify-write names (7.8.7).
    void allocateEntry(const Place& place, slang::SourceLocation sl);
    /// An assignment with a delay or event control inside it (9.4.5).
    Val lowerDelayedAssignment(const ast::AssignmentExpression& a);
    /// Capture aggregate values before target effects (VALUE_SEMANTICS 3.1, 3.13).
    Val lowerAggregateAssignment(const ast::AssignmentExpression& a,
                                 const ast::TimingControl* delay,
                                 const ast::TimingControl* event = nullptr);
    Val lowerStreamAssignment(const ast::AssignmentExpression&,
                              const ast::StreamingConcatenationExpression&,
                              const ast::TimingControl* event = nullptr);
    /// The stream of a streaming concatenation used as a value (11.4.14).
    Val lowerStream(const ast::StreamingConcatenationExpression& s, slang::SourceLocation sl);
    /// v with its blocks of `size` bits in reverse order, sliced from the
    /// right (packing) or from the left (unpacking).
    Val reverseBlocks(const Val& v, std::uint64_t size, bool fromRight, slang::SourceLocation sl);
    /// An integral value, or an unpacked array or structure, as a stream of
    /// bits (11.4.14.1).
    Val bitstreamOf(const ast::Expression& e, slang::SourceLocation sl);
    /// The places of a streaming target from the left and the pieces of
    /// src they take, a stream inside it reordering its own share.
    void unpackParts(const ast::StreamingConcatenationExpression& s, const Val& src,
                     std::vector<Place>& places, std::vector<Val>& parts, slang::SourceLocation sl);
    /// The single places of a target, in the order of storagePlaces: of an
    /// assignment pattern those of its elements, by position (10.9), and of
    /// any other target its own. Indices are evaluated now, from the left.
    void targetPlaces(const ast::Expression& target, std::vector<Place>& out,
                      slang::SourceLocation sl);
    /// The elements of an assignment pattern that is a target. Each has a
    /// bit-stream type (10.9).
    std::vector<const ast::Expression*> patternTargets(const ast::Expression& pattern);
    /// The writes that give the target the values of type t at from: the
    /// target's indices and the values are read now.
    void targetStores(const ast::Expression& target, const Storage& from, const ast::Type& t,
                      Stores& out, slang::SourceLocation sl);
    /// Stores the values of type t at from in the target, now.
    void storeTarget(const ast::Expression& target, const Storage& from, const ast::Type& t,
                     slang::SourceLocation sl);
    /// Reports an automatic variable in a pattern that is the target of a
    /// nonblocking assignment (10.4.2).
    void checkNonblockingTargets(const ast::Expression& target);
    /// The single places of an operand of a target of a known size.
    void streamPlaces(const StreamOperand& operand, std::vector<Place>& out,
                      slang::SourceLocation sl);
    /// Unpacks the elements that a range names from `bits`, which has `count`
    /// of them, starting at `at`; the targets after it need `after` more.
    /// Where the next target starts.
    Val unpackRange(const StreamOperand& operand, const Val& bits, const Val& at, const Val& count,
                    const Val& after, slang::SourceLocation sl);
    /// The single places of a target in the order of bitstreamOf.
    void bitstreamPlaces(const ast::Expression& e, std::vector<Place>& out,
                         slang::SourceLocation sl);
    /// The element places of the (sub-)array of s at indices, in order.
    void arrayPlaces(const ArrayBase& s, std::vector<std::int64_t> indices,
                     std::vector<Place>& out);
    /// The single places of the leaves of type t at s, in order.
    void storagePlaces(const Storage& s, const ast::Type& t, std::vector<Place>& out,
                       slang::SourceLocation sl);
    /// The places of a foreach loop's variable that takes a key, one for
    /// each part, and the key there as one of `array` (lower_key.cpp).
    std::vector<Place> keyPlaces(const ast::VariableSymbol& iterator, slang::SourceLocation sl);
    std::vector<sir::Operand> currentKey(const std::vector<Place>& key, sir::Type array,
                                         slang::SourceLocation sl);
    template <class ReadContainer, class LowerBody, class Holders>
    void lowerAssocForeach(const std::vector<Place>& key, const Val& initial, std::size_t owner,
                           slang::SourceLocation sl, ReadContainer readContainer,
                           LowerBody lowerBody, Holders holders);
    /// The places $fread reads of a structure at s of type t, its members'
    /// in declaration order (21.3.4.4); reported when one is not integral.
    void freadPlaces(const Storage& s, const ast::Type& t, std::vector<Place>& out,
                     slang::SourceLocation sl);
    /// Reads each place as $fread of an integral variable, adding the bytes
    /// to `total`; goes to `stop` at the first place not read whole.
    Val lowerFreadRecord(const ast::CallExpression& call, sir::Type rt, slang::SourceLocation sl);
    void freadLeaves(const std::vector<Place>& places, const Val& desc, sir::FrameVarId total,
                     sir::BlockId stop, slang::SourceLocation sl);
    /// The concatenation of integral places, four-state like `like`.
    Place concatPlace(std::vector<Place> parts, sir::Type like, slang::SourceLocation sl);
    /// The elements of an array that the with range of a stream expression
    /// names, in the order of the stream (11.4.14.4; VALUE_SEMANTICS.md 8).
    struct StreamRange {
        const ast::Type* element = nullptr;
        std::uint32_t width = 0;      ///< The bits of an element.
        bool fixed = false;           ///< The array has a fixed size,
        slang::ConstantRange bounds;  ///< these bounds,
        bool down = false;            ///< and its left bound is the higher one.
        Val first{};                  ///< The index of the first element, signed,
        Val count{};                  ///< and how many there are, u2<64>.
        /// The same when they are known before the run.
        std::optional<std::int64_t> at;
        std::optional<std::uint64_t> length;

        /// One of them: how many come before it, also when known now.
        struct Element {
            Val at{};
            std::optional<std::uint64_t> known;
        };
        /// Whether the array has all of them, as known now.
        bool within() const;
        Val index(Lowerer& lower, const Element& k, slang::SourceLocation sl) const;
        /// The element in a fixed-size array.
        Storage place(Lowerer& lower, Storage array, const Element& k,
                      slang::SourceLocation sl) const;
        /// Its lowest bit in the packed value of a fixed-size array.
        Val bit(Lowerer& lower, const Element& k, slang::SourceLocation sl) const;
        /// Runs body with each of them, from the left: one after another, if
        /// they are few or `apart`, or else in a loop.
        template <class F>
        void each(Lowerer& lower, bool apart, F&& body, slang::SourceLocation sl) const;
    };
    /// How many elements the with range of an operand names, when that and
    /// which ones are known now.
    std::optional<std::uint64_t> knownLength(const StreamOperand& operand);
    /// Whether slang has counted them in the width of the stream, too.
    bool staticRange(const StreamOperand& operand);
    /// The range of an operand, evaluated and checked now; `container` is the
    /// array when its size is not fixed, for `$`.
    StreamRange streamRange(const StreamOperand& operand, const Val& container,
                            slang::SourceLocation sl);
    /// The bits of the elements that a range of a known width names.
    Val rangeBits(const StreamOperand& operand, slang::SourceLocation sl);
    /// Such elements as the target of a stream: the array is evaluated now,
    /// once.
    class RangeTarget {
    public:
        RangeTarget(Lowerer& lower, const StreamOperand& operand, slang::SourceLocation sl);
        const StreamRange& range() const { return range_; }
        /// Grows a variable-size array to hold them, and reports those that a
        /// fixed-size one does not have.
        void prepare();
        /// The places of the k-th of them, as storagePlaces gives them.
        void places(const StreamRange::Element& k, std::vector<Place>& out);
        /// The k-th of them, which holds handles.
        ArrayItem item(const StreamRange::Element& k);

    private:
        void resize();

        Lowerer& lower_;
        const ast::Expression& array_;
        slang::SourceLocation sl_;
        StreamRange range_;
        std::optional<Storage> storage_;  ///< Of structures, or of a fixed size.
        Place whole_;                     ///< Any other array, and
        std::optional<Val> receiver_;     ///< a reference to it when it can grow.
    };
    /// Ends the run with a design error unless `holds`.
    void requireInStream(const Val& holds, std::string_view message, slang::SourceLocation sl);
    // Streaming with dynamically sized data (VALUE_SEMANTICS.md 8, approved
    // 2026-12-02): the stream as a run-time queue of 1-bit values.
    /// Whether the number of a value's bits is known only at run time: with
    /// strings, objects, queues or dynamic or associative arrays.
    static bool dynamicallySized(const ast::Type& t);
    // Objects in streams of bits (lower_object_stream.cpp).
    void lowerStreamMethodBody(MadeMethod kind, sir::ClassId owner, slang::SourceLocation sl);
    void packProperties(sir::ClassId owner, const Val& self, const Val& stream,
                        slang::SourceLocation sl);
    /// Runs body with each property of an object that the class itself
    /// declares and that a stream takes; the others are reported when it runs.
    void eachStreamed(MadeMethod kind, sir::ClassId owner, const Val& self,
                      slang::function_ref<void(const ast::Type&, const Storage&)> body,
                      slang::SourceLocation sl);
    /// Whether a value of this type is taken as bits, or given its bits. An
    /// object is: its class decides about its properties.
    static bool streams(const ast::Type& type, bool target);
    /// Reports a class, or one that its properties lead to, with a property
    /// that is not.
    void requireStreams(const ast::Type& type, bool target, slang::SourceLocation sl);
    /// Runs body unless the handle is null: a stream skips a null handle.
    void withObject(const Val& handle, slang::function_ref<void()> body, slang::SourceLocation sl);
    /// Runs body with each element of an array whose elements hold handles.
    void eachHandle(const ast::Type& type, const ArrayItem& item,
                    slang::function_ref<void(const ast::Type&, const ArrayItem&)> body,
                    slang::SourceLocation sl);
    class TargetMeasure;
    class TargetReader;
    /// Adds what the objects need that a range of a target names.
    void measureRange(const StreamOperand& operand, TargetMeasure& measure,
                      slang::SourceLocation sl);
    /// Unpacks a queue of bits into targets with objects, or with dynamically
    /// sized items inside structures and arrays.
    void unpackTargets(const ast::StreamingConcatenationExpression& s, Val bits,
                       slang::SourceLocation sl);
    /// The value of a string, queue or dynamic array of `count` elements of
    /// `width` bits each, from the bit `at` of a queue of bits on.
    Val elementsAt(const ast::Type& type, const Val& bits, const Val& at, const Val& count,
                   std::uint32_t width, slang::SourceLocation sl);
    /// Whether the bits of s, at any depth, are known only at run time.
    bool dynamicStream(const ast::StreamingConcatenationExpression& s);
    /// The streaming concatenation that e is, through conversions, if any.
    static const ast::StreamingConcatenationExpression* streamIn(const ast::Expression& e);
    /// The bits of a value, one by one, as a queue value.
    Val wholeBits(const ast::Expression& e, slang::SourceLocation sl);
    /// The sum of a $countbits call, whose operand 1 is the bits, over the
    /// units of a queue of bits.
    Val countInUnits(const Val& units, std::vector<sir::Operand> call, slang::SourceLocation sl);
    /// The bits of s, reordered by its operator, as a queue value.
    Val streamBits(const ast::StreamingConcatenationExpression& s, slang::SourceLocation sl);
    /// What a target of type `want` gets from a stream given as such bits.
    Val streamValue(const Val& bits, sir::Type want, slang::SourceLocation sl);
    /// Unpacking with a dynamically sized target or source (11.4.14.4).
    void lowerDynamicUnpack(const ast::StreamingConcatenationExpression& s,
                            const ast::Expression& rhs, slang::SourceLocation sl);
    /// A reference to a new empty queue of 1-bit values.
    Val bitQueue(slang::SourceLocation sl);
    /// The first `count` bits of a queue of bits, with blocks of `slice` bits
    /// reordered as packing (from the right) or unpacking (from the left)
    /// reorders them (VALUE_SEMANTICS.md 8).
    Val reorderBits(const Val& bits, const Val& count, std::uint64_t slice, bool packing,
                    slang::SourceLocation sl);
    /// `count` bits of a queue of bits from `first`, as a value of `width`
    /// bits, left-aligned and filled with zeros on the right.
    Val bitsAt(const Val& bits, const Val& first, const Val& count, std::uint32_t width,
               slang::SourceLocation sl);
    /// Runs body with each index from first up to limit (u2<64> values).
    template <class F>
    void countUp(const Val& first, const Val& limit, F&& body, slang::SourceLocation sl);
    /// A streaming concatenation as the target of an assignment (11.4.14.3).
    void lowerUnpack(const ast::StreamingConcatenationExpression& s, const ast::Expression& rhs,
                     bool nonblocking, slang::SourceLocation sl,
                     const ast::TimingControl* delay = nullptr,
                     const ast::TimingControl* event = nullptr);
    /// Whether a type is an unpacked array or structure (11.2.2).
    static bool isAggregate(const ast::Type& t);
    /// Whether a function returns a value of the type in hidden arguments, one
    /// per leaf or member container (SIR_SPEC.md 8): an unpacked array or
    /// structure, or a container of structures.
    static bool returnsInArguments(const ast::Type& t);
    /// The hierarchical name of a scope, as %m prints it: slang's path,
    /// with a named block of statements written as an escaped identifier
    /// when its name is one (SYSTEM_TASKS.md 3.8).
    static std::string hierarchicalName(const ast::Symbol& s);
    /// The name of a named block of statements as a part of such a name.
    static std::string blockName(std::string_view name);
    /// The scope of the statements in a block of the current scope: a named
    /// block, a named fork or the label of a statement (9.3.5) adds its name,
    /// and a block without one (or none at all) adds nothing.
    std::string scopeInside(const ast::Symbol* block) const;
    /// What an unsupported construct is called in a report: words of the
    /// language for the kinds that have them here, else `category 'kind'`
    /// with slang's name of the kind.
    static std::string kindWords(std::string_view category, std::string_view kind);
    /// The initial value a variable is declared with. That of an output
    /// port that is a variable is written on the port, "output logic y =
    /// 1", and slang keeps it there (23.2.2.1, 23.2.2.2); an input port's
    /// is its default value, not an initial value (23.2.2.4).
    static const ast::Expression* declaredInitializer(const ast::ValueSymbol& v);
    /// The single values of an aggregate expression of type t, in order.
    void aggregateValues(const ast::Expression& e, const ast::Type& t, std::vector<Val>& out,
                         slang::SourceLocation sl);
    /// The elements of the (sub-)array of s at indices, in order.
    void arrayValues(const ArrayBase& s, std::vector<std::int64_t> indices, std::vector<Val>& out,
                     slang::SourceLocation sl);
    /// ==, !=, === and !== of unpacked arrays and structures (3.14).
    Val compareAggregates(const ast::BinaryExpression& b, slang::SourceLocation sl);
    Val compareContainers(const ast::BinaryExpression& b, slang::SourceLocation sl);
    /// a op b for a comparison op of values of any types that compare:
    /// strings, reals, or integral values at their common type. 1 bit.
    Val compareValues(sir::Op op, Val l, Val r, slang::SourceLocation sl);
    /// a op b for two 1-bit values (And, Or).
    Val bitOp(sir::Op op, const Val& a, const Val& b, slang::SourceLocation sl);
    /// Whether v is a member of the set of an inside operator or a case
    /// inside item (11.4.13, 12.5.4): 1, 0 or x.
    Val lowerInside(const Val& v, std::span<const ast::Expression* const> set,
                    slang::SourceLocation sl);
    Val toleranceMatch(const Val& v, const ast::ValueRangeExpression& range,
                       slang::SourceLocation sl);
    Val insideMatch(const Val& v, const ast::Expression& e, slang::SourceLocation sl);
    /// Whether v matches the single value m, a listed member of its set or
    /// an element of an array in it (11.4.13): m is compared at v's type,
    /// the set's common type, as an operand that takes it (11.8.2).
    Val memberMatch(const Val& v, Val m, slang::SourceLocation sl);
    /// The operands that select the entry at a position of a container: the
    /// position, or the parts of the key there in an associative array.
    std::vector<sir::Operand> entryAt(const Val& container, const Val& position,
                                      slang::SourceLocation sl);
    /// Whether v matches some element of a dynamic array, a queue or an
    /// associative array.
    Val containerMatch(const Val& v, const Val& container, slang::SourceLocation sl);
    /// Whether v matches an element of the (sub-)array of s at indices.
    Val arrayMatch(const Val& v, const ArrayBase& s, std::vector<std::int64_t> indices,
                   slang::SourceLocation sl);
    /// Computes an unpacked structure value for the leaves at dst, member
    /// by member (SIR_SPEC.md 4.2).
    void assignStruct(Storage dst, const ast::Type& t, const ast::Expression& rhs, Stores& out,
                      slang::SourceLocation sl);
    /// Computes a value of type t, a structure, an array of them, an array
    /// or a single value, for the leaves at dst.
    void assignAggregate(Storage dst, const ast::Type& t, const ast::Expression& rhs, Stores& out,
                         slang::SourceLocation sl);
    /// Such a value for a fixed-size array, from a source that is no pattern:
    /// another array, an unpacked array concatenation (10.10), or a queue or
    /// dynamic array (7.6).
    void assignElements(const Storage& dst, const ast::Type& t, const ast::Expression& rhs,
                        Stores& out, slang::SourceLocation sl);
    /// One item of such a source, evaluated once (VALUE_SEMANTICS.md 3.13).
    struct SourceItem {
        /// One element, lowered where its value goes.
        const ast::Expression* single = nullptr;
        /// Or an array: the type of its elements, and where a fixed-size one
        /// is, or a slice of one.
        const ast::Type* element = nullptr;
        std::optional<Storage> fixed;
        /// The value of a queue, dynamic or associative array, one for each
        /// leaf of an element, and its type.
        std::vector<Val> containers;
        const ast::Type* type = nullptr;
        /// Where a slice of fixed size of the container begins.
        std::optional<Val> first;
        /// The number of elements, when it is known before the run.
        std::optional<std::int64_t> count;
    };
    SourceItem sourceItem(const ast::Expression& e, const ast::Type& element,
                          slang::SourceLocation sl);
    /// The values of the leaves of element k of an item with a known count.
    void sourceValues(const SourceItem& item, std::int64_t k, const ast::Type& element,
                      std::vector<Val>& out, slang::SourceLocation sl);
    /// Pushes the values of an associative array in the order of its keys.
    void appendAssociative(sir::Type buffer, const Val& receiver, const ast::Type& type,
                           const Val& source, slang::SourceLocation sl);
    /// A fixed-size array as one element of a container, in one cell
    /// (SIR_SPEC.md 5.8): the type of its value, the number of single values
    /// in it and, when they are integral and so packed in one value, what it
    /// holds; other values are in a container of that fixed size, one for
    /// each dimension. Nullopt for an element of another kind.
    struct HeldRow {
        std::optional<sir::FixedRow> row;
        sir::Type value;
        std::size_t count = 0;
    };
    std::optional<HeldRow> heldRow(const ast::Type& element, slang::SourceLocation sl);
    /// The size that every value of a container type has, or 0.
    std::uint64_t rowSize(sir::Type type) const {
        return sir::isContainer(type) ? design_.typeEntry(type.detail).fixedSize : 0;
    }
    /// The same of a member of the structures in a container: nothing for one
    /// that is in a container of its own.
    std::optional<HeldRow> memberRow(const Leaf& leaf, slang::SourceLocation sl) {
        return leaf.levels.empty() ? heldRow(*leaf.type, sl) : std::nullopt;
    }
    /// A constant of a type as one for each leaf: that of a container of
    /// structures as one for each member container (SIR_SPEC.md 4.2).
    std::vector<slang::ConstantValue> leafConstants(const ast::Type& type,
                                                    const slang::ConstantValue& value,
                                                    slang::SourceLocation sl);
    static std::optional<slang::ConstantValue> packedConstant(const slang::ConstantValue& array,
                                                              std::uint32_t width);
    sir::Type elementType(const ast::Type& element, std::optional<sir::FixedRow>& fixed,
                          slang::SourceLocation sl);
    /// The value that holds such an array, from its elements in the order from
    /// the left, and those elements again.
    Val packRow(std::span<const Val> elements, sir::Type value, slang::SourceLocation sl);
    /// The array of a cell in a storage of its own.
    Storage unpackedRow(const Val& value, const ast::Type& type, slang::SourceLocation sl);
    void unpackRow(const Val& value, const std::optional<sir::FixedRow>& row, std::vector<Val>& out,
                   slang::SourceLocation sl);
    /// One value per member container (4.2), including a fixed row as a
    /// single packed value (5.8). Aggregate expressions supply each leaf.
    void packMemberRows(const Record& record, std::vector<Val>& values, slang::SourceLocation sl);
    /// Whether an expression is such an array as an element of a container
    /// (SIR_SPEC.md 5.8): its values, and its places as a target.
    bool isRow(const ast::Expression& e) const;
    /// Whether an expression is one element of such an array.
    bool isRowElement(const ast::Expression& e) const;
    Val rowValue(const ast::Expression& e, slang::SourceLocation sl);
    void rowValues(const ast::Expression& e, std::vector<Val>& out, slang::SourceLocation sl);
    void rowPlaces(const ast::Expression& e, std::vector<Place>& out, slang::SourceLocation sl);
    void rowPlaces(const Place& whole, const ast::Type& type, std::vector<Place>& out,
                   slang::SourceLocation sl);
    /// The element of a container that a part of it (Place::part) is in, and
    /// the place of the part itself when the element is a container.
    static Place rowOf(const Place& part);
    Place rowItem(const Place& part, slang::SourceLocation sl);
    std::uint32_t rowsPlaced_ = 0;
    /// The element at a position of a queue or dynamic array.
    Place containerElement(const Place& array, const Val& position, slang::SourceLocation sl);
    /// Writes values to places, those of a whole fixed-size array in a
    /// container as one element: at the end of a queue they add it (7.10.1).
    void storeEach(const Stores& stores, bool nonblocking, slang::SourceLocation sl,
                   const std::optional<Val>& delay = std::nullopt,
                   EventNbaCapture* event = nullptr);
    /// The characters of an array of bytes, also of one that is already a
    /// value, and text put into such an array (SYSTEM_TASKS.md 3.13).
    Val bytesAsText(const ast::Expression& e, slang::SourceLocation sl);
    Val textOfBytes(const Val& bytes, slang::SourceLocation sl);
    void storeText(const ast::Expression& target, const Val& text, slang::SourceLocation sl);
    /// One element of a container from an expression of the element's type.
    Val elementValue(const ast::Expression& e, const ast::Type& element, sir::Type value,
                     slang::SourceLocation sl);
    /// Queues that take elements one by one, one for each leaf of an element,
    /// or one for elements that are packed rows.
    struct ElementBuffer {
        sir::Type type;
        sir::FrameVarId storage;
        Val receiver;
    };
    /// Runs `body` for each position from 0 up to `count`, a u2(64) value.
    void eachPosition(const Val& count, slang::function_ref<void(const Val&)> body,
                      slang::SourceLocation sl);
    std::vector<ElementBuffer> elementBuffers(const std::vector<sir::Type>& queues,
                                              slang::SourceLocation sl);
    /// The types of queues that gather elements for containers.
    std::vector<sir::Type> gatheringQueues(const std::vector<sir::Type>& containers,
                                           slang::SourceLocation sl);
    void pushElement(const std::vector<ElementBuffer>& buffers, const ast::Type& element,
                     std::vector<Val> values, slang::SourceLocation sl);
    Val bufferValue(const ElementBuffer& buffer, slang::SourceLocation sl);
    /// The elements of every item of a source in queues.
    std::vector<Val> joinedElements(const ast::Expression& source, const ast::Type& element,
                                    const std::vector<sir::Type>& queues, slang::SourceLocation sl);
    /// Reports an array whose size differs from that of its fixed-size
    /// target (7.6; SCHEDULER_SPEC.md 16.2).
    void checkSourceSize(std::vector<Val>& containers, std::int64_t length,
                         slang::SourceLocation sl);
    /// An assignment statement or port connection around the lowering of its
    /// source: when an array in the source has not the size of its fixed-size
    /// target, nothing is assigned (7.6).
    class SizeCheck {
    public:
        SizeCheck(Lowerer& lower, const ast::Expression& source, slang::SourceLocation sl);
        /// For the arguments of a call, which are no part of the assignment
        /// around it.
        explicit SizeCheck(Lowerer& lower)
            : lower_(lower), outer_(std::exchange(lower.b_.sizesFit, std::nullopt)) {}
        ~SizeCheck() { lower_.b_.sizesFit = outer_; }
        SizeCheck(const SizeCheck&) = delete;
        SizeCheck& operator=(const SizeCheck&) = delete;
        /// Lowers the writes, skipped when a size differed.
        template <typename Write> void whenFits(slang::SourceLocation sl, const Write& write) {
            if (!fits_) return write();
            const auto yes = lower_.newBlock(), done = lower_.newBlock();
            branch(*fits_, yes, done, sl);
            lower_.setBlock(yes);
            write();
            lower_.jump(done, sl);
            lower_.setBlock(done);
        }

    private:
        void branch(sir::FrameVarId fits, sir::BlockId write, sir::BlockId skip,
                    slang::SourceLocation sl);
        Lowerer& lower_;
        std::optional<sir::FrameVarId> outer_, fits_;
    };
    /// Copies the leaves of type t at src to those at dst.
    void copyAggregate(Storage dst, const Storage& src, const ast::Type& t, Stores& out,
                       slang::SourceLocation sl);
    /// The single values of the leaves of type t at s, in order (3.14).
    void storageValues(const Storage& s, const ast::Type& t, std::vector<Val>& out,
                       slang::SourceLocation sl);
    /// Stores single values, in that order, from the first one of `values`,
    /// which it takes away.
    void storeValues(const Storage& s, const ast::Type& t, std::span<const Val>& values,
                     slang::SourceLocation sl);
    /// The types of the single values of a type, in that order.
    void singleTypes(const ast::Type& t, std::vector<sir::Type>& out, slang::SourceLocation sl);
    /// The default values (7.2.2) of the members of an unpacked structure
    /// at dst, where the type has them.
    void memberDefaults(const Storage& dst, const ast::Type& t, Stores& out,
                        slang::SourceLocation sl);
    /// Stores a constant aggregate without evaluating its source expressions.
    void assignConstantAggregate(const Storage& dst, const ast::Type& t,
                                 const slang::ConstantValue& value, Stores& out,
                                 slang::SourceLocation sl);
    /// A frame variable for an automatic variable, created on first use.
    sir::FrameVarId frameVarOf(const ast::VariableSymbol& v, slang::SourceLocation sl);
    std::optional<sir::FrameVarId> findFrameVar(const ast::Symbol& s) const;
    /// A frame variable the front end needs for itself (no name).
    sir::FrameVarId newFrameVar(sir::Type t);

    /// The slot range of a fixed signal: a static variable or net, or an
    /// element, bit, part or member of one at a constant position.
    std::optional<sir::SlotRange> staticRange(const ast::Expression& e);
    /// The same for an event control, where a change of the bits is one of
    /// the expression (9.4.2).
    std::optional<sir::SlotRange> eventSlot(const ast::Expression& e);
    /// The operand of the casts around `e` that keep every value and bit.
    static const ast::Expression* keptValue(const ast::Expression& e);
    /// A compact static slot element or a loaded typed named-event value.
    sir::Operand eventOperand(const ast::Expression& e, slang::SourceLocation sl);
    /// The event that a trigger names. The statement reads only its index, not
    /// the event itself (9.4.2.2, 15.5.1).
    sir::Operand triggeredEvent(const ast::Expression& e, slang::SourceLocation sl);
    /// `ev.triggered` (15.5.3).
    Val lowerTriggered(const ast::Expression& ev, sir::Type rt, slang::SourceLocation sl);
    /// The ticks of a constant delay (9.4.1).
    std::optional<std::uint64_t> delayTicks(const ast::Expression& e, slang::SourceLocation sl);
    std::optional<std::uint64_t> delayTicks(const slang::ConstantValue& value,
                                            slang::SourceLocation sl);
    /// Whether a control is a delay of one value, `#1step` included (3.14.3),
    /// and the ticks of a constant one.
    static bool isDelay(const ast::TimingControl& t);
    std::optional<std::uint64_t> delayTicks(const ast::TimingControl& t, slang::SourceLocation sl);
    /// What a constant with a min:typ:max (11.11), also in the declaration of
    /// a parameter or specparam that it names, is with `member` of it: -1, 0
    /// or 1. None for another constant, and for one that computes with it.
    std::optional<slang::ConstantValue> delayMember(const ast::Expression& e, std::int32_t member);
    /// The three values of each of these delays, or none when no delay has a
    /// min:typ:max. `ticks` gives those of a constant, or none past 2^63.
    static std::optional<std::int64_t> signedTicks(std::optional<std::uint64_t> ticks);
    using DelayTicks = std::function<std::optional<std::int64_t>(const slang::ConstantValue&)>;
    std::vector<sir::DelayChoice> delayChoices(std::span<const ast::Expression* const> delays,
                                               const DelayTicks& ticks);
    std::vector<sir::DelayChoice> delayChoices(const ast::TimingControl& delay,
                                               const ast::Scope& place);
    /// The operand of a constant delay of `ticks`, or of 2^64 for one past
    /// the largest time (nothing).
    Val delayConstant(std::optional<std::uint64_t> ticks);
    /// A delay in ticks as an integral value, of 64 bits or as many more as
    /// it may need: a constant one converted now, another converted when it
    /// runs (SIR_SPEC.md 1, 7.2).
    Val delayValue(const ast::Expression& e, slang::SourceLocation sl);
    Val delayValue(const ast::TimingControl& t, slang::SourceLocation sl);

    /// Puts the initializer of a static variable into the static-init
    /// process of the current instance (SIR_SPEC.md 7.1).
    void lowerStaticInit(const ast::ValueSymbol& v, sir::SlotId slot, slang::SourceLocation sl,
                         bool membersOnly = false);
    /// The warning on initial values that may read a static variable
    /// before its initial value is set (SCHEDULER_SPEC.md 3, step 1), once
    /// every static-init process is complete.
    void checkStaticInitOrder();

    // The dump table (lower_dump.cpp; SIR_SPEC.md 2, WAVEFORM.md 2).
    /// Makes the table once the design is lowered, and gives the arguments
    /// of each $dumpvars their rows.
    void buildDumpTable();
    /// Adds a scope row for s, named by its path below `parent`'s.
    std::uint32_t addDumpScope(const ast::Symbol& s, std::string path, sir::DumpScopeKind kind,
                               std::uint32_t parent);
    /// The extended VCD tasks (WAVEFORM.md 9), when `name` is one.
    bool lowerDumpPorts(const std::string& name, std::span<const ast::Expression* const> args,
                        const ast::CallExpression& call, slang::SourceLocation sl);
    /// The bits of a port's signal from the least significant one, or the slot
    /// of a real one; nothing for one that an extended VCD leaves out.
    std::optional<std::vector<sir::SlotRange>> dumpedBits(const DumpedSignal& signal);
    void noteDumpedPorts(const ast::InstanceSymbol& instance, slang::SourceLocation sl);
    /// Makes the port dump table (SIR_SPEC.md 2).
    void finishDumpPorts();
    void dumpInstance(const ast::InstanceSymbolBase& inst, const ast::Scope& body,
                      std::uint32_t parent);
    /// The members of a scope at `row`: its variables (unless it is an
    /// unnamed block, `named` false), then the scopes in it.
    void dumpMembers(const ast::Scope& scope, std::uint32_t row, bool named);
    void dumpVariable(const ast::ValueSymbol& v, std::uint32_t row);
    /// An unpacked structure variable: a fork scope of its members.
    void dumpStruct(const ast::ValueSymbol& v, std::uint32_t row);
    /// `net` is the VCD type of the integral members of a net.
    void dumpFields(const Record& st, sir::SlotId first, std::uint32_t row,
                    std::optional<sir::DumpType> net);
    /// The text of a range of the source as written, or "" when it is not
    /// in one file.
    std::string sourceText(slang::SourceRange r) const;

    void noteWrite(const sir::SlotRange& r);
    void noteRead(const sir::SlotRange& r, bool twoState = false, bool triggered = false);
    void noteTags(const std::vector<NotedRead>& tags);
    /// While it lives, the body lowers a timing control: what is read then is
    /// in no implicit sensitivity (9.2.2.2.1, 9.4.2.2).
    class TimingReads {
    public:
        explicit TimingReads(Lowerer& lowerer) : lowerer_(lowerer) { ++lowerer.b_.timingControls; }
        TimingReads(const TimingReads&) = delete;
        TimingReads& operator=(const TimingReads&) = delete;
        ~TimingReads() { --lowerer_.b_.timingControls; }

    private:
        Lowerer& lowerer_;
    };
    /// An expression of a timing control, such as a delay value or the
    /// count of a repeat event control: its value, with nothing it reads
    /// taken for an implicit sensitivity (9.2.2.2.1, 9.4.2.2).
    Val lowerTimingExpr(const ast::Expression& e);

    struct Loop {
        sir::BlockId breakTo = sir::kNone;
        sir::BlockId continueTo = sir::kNone;
        std::size_t named =
            0;  ///< Named blocks around the loop: break and continue leave the others.
        std::size_t lexicalDepth = 0;
        std::optional<std::size_t> breakOwner;  ///< All dimensions of one foreach share its exit.
    };

    static std::vector<ReadRange> readsOf(const std::vector<NotedRead>& reads, bool throughHandle);
    /// Whether a subscription to `outer` wakes whenever one to `inner` does.
    [[nodiscard]] bool wakesFor(const ReadRange& outer, const ReadRange& inner) const;
    /// What happens to a statement, block or routine at an instruction
    /// (SIR_SPEC.md, "Object model rows"): it executes, has executed, goes on,
    /// has initialized its declarations, or is called.
    enum class Mark : std::uint8_t { Start, End, Resume, Begin, Call };
    struct Body {
        // A previous choice matched. The remaining comparisons only check uniqueness.
        std::optional<Val> checkOnly;
        const ast::ProceduralBlockSymbol* procedure = nullptr;
        const ast::VariableSymbol* classReceiverSymbol = nullptr;
        const Val* defaultReceiver =
            nullptr;  ///< Receiver borrowed while lowering a method default.
        /// The sampling process of an embedded covergroup and its waiters
        /// have no `this` formal: they find the object through the
        /// covergroup instance they sample (19.4).
        bool coverageReceiver = false;
        sir::Type receiverType{};
        bool classBaseEmitted = false;
        std::vector<const ast::Statement*> classPrologueDeclarations;
        sir::ProcessId proc{0};    ///< The process, unless isSub.
        sir::SubroutineId sub{0};  ///< The subroutine, when isSub.
        sir::BlockId block = sir::kEntryBlock;
        bool dead = false;         ///< The current point is unreachable.
        bool joinsWrites = false;  ///< Inside asOneWrite.
        std::map<const ast::Symbol*, sir::FrameVarId> frameVars;
        std::map<const ast::Symbol*, sir::FrameVarId> structFrames;  ///< The first leaf's.
        struct Lexical {
            std::size_t parent = 0;
            bool defaultAutomatic = false, automatic = false;
            sir::ActivationScopeId scope = sir::kNone;
            std::optional<std::uint32_t> control;
            std::vector<sir::FrameVarId> fields;
            const void* statement = nullptr;  ///< The block that this scope is.
        };
        struct LexicalEdit {
            sir::BlockId block;
            std::size_t position, lexical;
            bool enter;
            sir::SourceLoc loc;
        };
        std::vector<Lexical> lexical;
        std::vector<std::size_t> lexicalStack;
        std::vector<LexicalEdit> lexicalEdits;
        /// Where a statement executes, or has executed: like an edit, and
        /// after as many of them.
        struct Place {
            const void* statement;
            Mark mark;
            sir::BlockId block;
            std::size_t position, edits;
        };
        std::vector<Place> places;
        /// The statements around the current point, innermost last, and the
        /// block or routine whose declarations come next.
        std::vector<const void*> statements;
        const void* beginning = nullptr;
        /// The block or subroutine that `beginning` is, for its block event.
        const ast::Symbol* beginningOf = nullptr;
        std::vector<Loop> loops;
        /// The named blocks around the current point, innermost last, for
        /// disable (9.6.2): the block, its end once a disable jumps there,
        /// and whether it starts processes it does not wait for.
        struct Named {
            const ast::Symbol* sym = nullptr;
            std::optional<sir::BlockId> exit;
            bool spawns = false;
            /// Its scope number, when disable reaches it with
            /// disable.scope (SIR_SPEC.md 7.2).
            std::optional<std::uint32_t> scope;
            std::size_t lexicalDepth = 0;
        };
        std::vector<Named> named;
        /// The productions of randsequence statements around the current
        /// point, innermost last: where the value of each goes, and its end
        /// once a `return` jumps there.
        struct Generated {
            const ast::Expression* value = nullptr;
            std::optional<sir::BlockId> exit;
            std::size_t lexicalDepth = 0;
        };
        std::vector<Generated> generated;
        /// References to variables that may end before a process that this
        /// body starts without waiting for it.
        std::set<sir::FrameVarId> borrowed;
        /// The frame variables of constants (6.20.6).
        std::set<sir::FrameVarId> constants;
        /// Whether the arrays in the source of the assignment being lowered
        /// had the sizes of their fixed-size targets (SizeCheck).
        std::optional<sir::FrameVarId> sizesFit;
        std::optional<std::uint32_t> reportIdentity;
        sir::TimeScale scale;
        std::vector<NotedRead> reads;           ///< For the sensitivity of always_comb.
        std::vector<VirtualRead> virtualReads;  ///< For the same, to reject them.
        std::map<sir::FrameVarId, VirtualBinding> virtualRefs;  ///< interfaceStorage.
        bool throughHandle = false;    ///< What is noted may be another instance's.
        std::set<sir::SlotId> locals;  ///< Static variables declared by this body.
        std::uint32_t forks = 0;       ///< Fork statements so far, for child names.
        std::uint32_t guards = 0;      ///< Guards so far (wait and iff), for their names.
        std::uint32_t deferred = 0;    ///< Deferred assertion actions so far, for their names.
        /// Assertion action blocks being lowered: what they read and call is
        /// no part of an always_comb's sensitivity (SCHEDULER_SPEC.md 6.3).
        std::uint32_t actions = 0;
        /// Expressions of timing controls being lowered (a delay value, the
        /// count of a repeat event control): a name read only there is no
        /// part of an implicit sensitivity (SCHEDULER_SPEC.md 6.3, 9.2).
        std::uint32_t timingControls = 0;
        std::uint32_t implicitWaits = 0;  ///< The statements of @* around (lowerImplicitWait).
        /// Class-reference prefixes are evaluated, but only method arguments
        /// contribute implicit reads (SCHEDULER_SPEC 6.3, class contract 7).
        std::uint32_t classReferenceDepth = 0;
        bool fromAssertion = false;  ///< A procedure for an assertion written as a module item.
        /// A disable of this process's outermost block must run through the
        /// scoped path, including when the disable is inside the block.
        const ast::Symbol* outermostBlock = nullptr;
        bool isSub = false;                       ///< The body is a subroutine's (sub).
        const ast::Symbol* subSymbol = nullptr;   ///< The subroutine, when isSub.
        std::optional<sir::FrameVarId> retFrame;  ///< A function's return variable, automatic.
        /// A function's return variable of an unpacked structure or array
        /// type: its storage and type ($return, SIR_SPEC.md 8).
        std::optional<Storage> retAggregate;  ///< Its first leaf's slot or frame variable.
        const ast::Type* retAggregateType = nullptr;
        std::optional<sir::SlotId> retSlots;  ///< A static function's $return, the first slot.
        std::optional<sir::SlotId> retSlot;   ///< The same, static.
        std::vector<Val> lvalueRefs;          ///< The targets' values of the assignment operators.
        /// The hierarchical name of the scope being lowered, for the
        /// messages of $error and the like (SYSTEM_TASKS.md 10.1).
        std::string scope;
        /// The rise, fall and turn-off delays of a cont process whose
        /// writes are delayed (drive.delay; SIR_SPEC.md 5.4).
        std::optional<std::array<Val, 3>> delays;
    };
    Body& body() { return b_; }

    // Compiler-only lexical bookkeeping. Edits are materialized only when a
    // real fork extends an automatic scope; unchanged bodies keep their text.
    void ensureLexical();
    void initLexical(bool automatic);
    void pushLexical(bool automatic, std::optional<std::uint32_t> control, slang::SourceLocation sl,
                     const void* block = nullptr);
    void popLexical(slang::SourceLocation sl);
    void ownFrame(const ast::VariableSymbol& symbol, sir::FrameVarId first,
                  std::uint32_t count = 1);
    void promoteLexical();
    void qualifyReferenceBindings();
    void unwindLexical(std::size_t depth, slang::SourceLocation sl);
    /// The same for a jump that is no disable: the named blocks end (19.3).
    void jumpOut(std::size_t depth, slang::SourceLocation sl);
    void finishLexical();
    void placeStatement(const void* statement, Mark mark = Mark::Start);
    /// The declarations of the block or routine that waits for it are done.
    void beginDeclared();
    /// Makes the instructions of a statement. The one around it goes on after
    /// them.
    template <typename Make> void executing(const void* statement, const Make& make) {
        const auto around = b_.statements.size();
        b_.statements.push_back(statement);
        make();
        b_.statements.resize(around);
        if (around != 0) placeStatement(b_.statements.back(), Mark::Resume);
    }
    void endFixedControl(const ast::Statement& control, slang::SourceLocation at);
    /// `waits`: the parent waits for the child, so that it can use variables
    /// that the parent has only by reference.
    void captureForkEnvironment(ForkCode code, sir::Process& child, Body& next, bool waits);
    sir::ActivationInfo& activationInfo();

private:
    const slang::SourceManager& sm_;
    slang::analysis::AnalysisManager& analysis_;
    int precision_;
    // Keys are used only for lookup. Table order follows the elaborated tree.
    struct CodeSites {
        std::map<const ast::Statement*, std::uint32_t> lines, decisions, assertions;
        std::map<const ast::ConditionalExpression*, std::uint32_t> expressions;
        std::map<const ast::Expression*, std::uint32_t> logical;
        std::set<const ast::Expression*> logicalNodes;
    };
    std::map<sir::InstanceId, CodeSites> codeSites_;
    bool lineCoverage_ = false, branchCoverage_ = false, toggleCoverage_ = false;
    bool expressionCoverage_ = false, assertionCoverage_ = false;
    std::vector<std::pair<const ast::ValueSymbol*, std::string>> toggleDeclarations_;
    /// A design that calls the functions of clause 40 names its definitions.
    bool namesDefinitions_ = false;
    void listCoverageDefinitions();
    Val lowerCoverageFunction(std::string_view name, std::span<const ast::Expression* const> args,
                              slang::SourceLocation sl);
    void coverAssertion(const ast::Statement& s, std::uint32_t site);
    void bindToggleDeclarations();
    /// A state machine of an instance, for its coverage and for VPI (IEEE
    /// 1800-2023 40.4, 40.5.2).
    struct StateMachine {
        std::string name;  ///< Of its register, or the one that a pragma gives.
        slang::SourceLocation place;
        /// What holds the state, the most significant register first, or bits of one.
        std::vector<const ast::VariableSymbol*> registers;
        std::optional<slang::ConstantRange> range;
        sir::CodeFsm fsm;
        std::string reason;                ///< Why its states are not known.
        std::uint32_t point = UINT32_MAX;  ///< The first of its code points, if it is measured.
    };
    std::map<sir::InstanceId, std::vector<StateMachine>> stateMachines_;
    std::map<const slang::syntax::SyntaxNode*, FsmPragmas> fsmPragmas_;
    std::vector<StateMachine>& stateMachines(sir::InstanceId instance);
    void bindFsmDeclarations();
    std::span<const std::string> codeKinds_, codeScopes_;
    void beginCodeCoverage();
    void prepareCodeCoverage();
    void collectCode(const ast::Scope& scope, const std::string& path, CodeSites& sites);
    /// Whether statement coverage counts this node of slang: a block and a
    /// declaration are none of the statements in it, and nothing executes a
    /// null statement.
    static bool countedStatement(const ast::Statement& s);
    void hitStatement(const ast::Statement& s, std::optional<std::size_t> arm = {});
    void hitConditional(const ast::ConditionalExpression& expr, const Val& condition);
    void hitFixedControl(const ast::Statement& s);
    bool condX_;
    bool initValues_;
    bool omitConcurrentAssertions_;
    /// --timing-checks (CLI.md 2.2): until P6 M3, `on` reports each check.
    bool timingChecks_;
    bool negativeTimingChecks_;  ///< --negative-timing-checks=on (31.9, P6 M4)
    bool vpiDelays_;             ///< --vpi-delays (37.13, 37.35, 37.37, 38.32)
    PulseOptions pulses_;        ///< The pulse options (30.7, P6 M2)
    bool implicitFinish_;        ///< A run-time $fatal may start with a message (CLI.md 2.1).
    /// The stack of the thread front runs on, read when front starts;
    /// each step of the recursion over the syntax checks what is left
    /// (RUNTIME_ABI.md 5; checkStack).
    const StackRange stack_ = StackRange::ofThisThread();
    sir::Design design_;
    ConstraintRows rows_{design_};  ///< Its rows of constraints.
    std::span<const ForeignRoutine> foreignRoutines_;
    bool foreignEnabled_ = false;
    /// P6 M6: the design calls $sdf_annotate, so SIR keeps what SDF names
    /// (the terminals' names and bits, the rows' terminals, conditions) and
    /// gates take their delays from tables (gateTable). Set by scanDisables,
    /// before anything is lowered.
    bool sdfAnnotate_ = false;
    /// P6 M6 step 3: the gates given tables, made into gate-delay rows at
    /// the end (finishGateDelays).
    struct GateRow {
        const ast::PrimitiveInstanceSymbol* gate = nullptr;
        sir::ProcessId process{0};
        sir::SlotId table{0};
    };
    std::vector<GateRow> gateRows_;
    /// The rows of the design that a gate, a path declaration or a timing
    /// check has, for the object model.
    std::map<const ast::Symbol*, std::uint32_t> gateOf_, pathOf_, checkOf_;
    // Resolve driver destinations after net splitting and port collapse.
    std::vector<sir::ForeignObject> foreignUdps_;
    std::uint32_t foreignSites_ = 0;
    /// The site of each call to a registered routine, for the object model.
    // kirimasim: unordered-ok looked up by name only
    std::unordered_map<std::string, std::size_t> foreignNames_;
    std::map<const ast::Expression*, std::uint32_t> foreignSiteOf_;
    std::map<const ast::Type*, sir::PatternId> patternLayouts_, rowLayouts_;
    std::string diags_;
    /// The unsupported diagnostics already given: buffer, offset, text.
    std::set<std::tuple<std::uint32_t, std::size_t, std::string>> reported_;
    std::optional<InputError> firstError_;
    std::size_t numErrors_ = 0;
    std::size_t numWarnings_ = 0;
    std::vector<slang::SourceLocation> warned_;
    /// slang's number of a buffer and the name in force there -> SIR file number.
    std::map<std::pair<std::uint32_t, std::string_view>, std::uint32_t> fileIds_;
    /// The line of a file buffer that loc gave last: its text and its place.
    struct Line {
        std::uint32_t buffer = 0;
        std::size_t begin = 0, end = 0;
        std::uint32_t file = 0, number = 0;
    };
    Line line_;
    std::map<const ast::ClassType*, sir::ClassId> classIds_;
    std::set<const ast::ClassType*> madeClasses_;  ///< Those of classOfVariables.
    std::vector<const ast::ClassType*> classTypes_;
    std::map<const ast::ClassPropertySymbol*, sir::ClassFieldId> classFields_;
    std::map<const ast::ClassPropertySymbol*, StaticRandoms> staticRandoms_;
    /// Where a built-in class is first used (declaredAt).
    slang::SourceLocation runtimeClassUse_;
    std::map<const ast::SubroutineSymbol*, sir::VirtualSlotId> virtualSlots_;
    /// A constraint block's class and its bit in that class's $constraint_mode.
    std::map<const ast::ConstraintBlockSymbol*, std::pair<sir::ClassId, std::uint32_t>>
        constraintBlocks_;
    /// The slots of MadeMethod by (kind, which, root class), what each slot
    /// is, and the implementations by (kind, which, class). virtualMethods_
    /// holds null for these slots.
    using MadeKey = std::tuple<std::uint8_t, std::uint32_t, std::uint32_t>;
    static MadeKey madeKey(MadeOperation made, sir::ClassId of) {
        return {static_cast<std::uint8_t>(made.kind), made.which, of.index()};
    }
    std::map<MadeKey, sir::VirtualSlotId> madeSlots_;
    std::map<std::uint32_t, std::pair<MadeOperation, sir::ClassId>> madeSlotKinds_;
    std::map<MadeKey, sir::SubroutineId> madeMethods_;
    /// A class's state fields: the expression, the `this` it names, the field.
    std::map<std::uint32_t, std::vector<StateField>> stateFields_;
    /// The properties that are not rand and that some randomize() names: a
    /// constraint block of their class takes them for random variables.
    std::set<const ast::ClassPropertySymbol*> namedProperties_;
    std::set<std::uint32_t> constraintsLowered_;
    std::map<std::uint32_t, std::vector<std::pair<slang::SourceLocation, std::string>>>
        randomUnsupported_;
    std::vector<const ast::SubroutineSymbol*> virtualMethods_;
    struct VirtualCall {
        sir::Owner owner;
        sir::VirtualSlotId slot;
        bool reads;
    };
    std::vector<VirtualCall> virtualCalls_;
    std::map<const ast::Symbol*, sir::SlotId> slots_;
    std::map<const ast::Symbol*, sir::SlotId> structSlots_;  ///< The first leaf's slot.
    /// Declaration visits only; never iterated to assign storage identities.
    std::set<const ast::ClassType*> declaredClassStatics_;
    std::vector<const ast::GenericClassDefSymbol*> genericClassStatics_;
    /// The row whose static-init initializes a generic class's specializations.
    std::map<const ast::GenericClassDefSymbol*, sir::InstanceId> genericRows_;
    /// The values of the iterators of the with clauses being lowered, and
    /// where in their arrays those of array methods are.
    std::map<const ast::Symbol*, ArrayItem> iterators_;
    struct WalkPosition {
        const ArrayWalk* walk;
        Val position;
    };
    std::map<const ast::Symbol*, WalkPosition> positions_;
    class ArrayMethod;
    std::map<std::string, std::uint32_t> slotNames_;  ///< Uses of each slot name.
    sir::InstanceId instance_{0};
    std::map<const ast::InstanceSymbolBase*, sir::InstanceId> instanceIds_;
    /// Row of the instance table -> its symbol: an instance, a package or
    /// a compilation unit.
    std::vector<const ast::Symbol*> instanceSyms_;
    std::vector<const ast::InstanceBodySymbol*> interfaceBodies_;
    bool instancesDeclared_ = false;
    /// The design is complete: what it does not have already is not made.
    bool complete_ = false;
    /// The processes of the continuous assignments with a delay, for VPI.
    std::map<const ast::Symbol*, sir::ProcessId> delayedAssigns_;
    std::vector<std::uint32_t> writers_;  ///< How many processes write each slot.
    Parts* parts_ = nullptr;              ///< The parts of an expression, while they are wanted.
    /// An instance that a static initializer names before its own declaration,
    /// and the constant that is to hold its number.
    struct LaterInterface {
        sir::ConstId value;
        const ast::InstanceSymbolBase* instance;
        slang::SourceLocation at;
    };
    std::vector<LaterInterface> laterInterfaces_;
    /// Packages and compilation units -> their rows (SIR_SPEC.md 2).
    std::map<const ast::Symbol*, sir::InstanceId> scopeRows_;
    std::uint32_t units_ = 0;  ///< Compilation units with rows so far.
    /// The cont processes whose drive strength is not (strong1, strong0):
    /// process -> (strength1, strength0).
    std::map<sir::ProcessId, std::pair<std::uint8_t, std::uint8_t>> strengths_;
    /// The cont processes of port connections between nets.
    std::set<sir::ProcessId> netPorts_;
    /// The processes that copy an output variable out through its port, by
    /// the variable's slot (23.3.3): where a module path delays a variable
    /// destination (P6 M1, O12).
    std::map<sir::SlotId, std::vector<sir::ProcessId>> outputVariablePorts_;
    struct NetPortCandidate {
        sir::ProcessId carrier;
        sir::SlotId inner;
        const ast::NetSymbol* innerNet = nullptr;  ///< The net inside, unless innerExpr.
        const ast::Expression* outer = nullptr;
        sir::SourceLoc loc;
        const ast::PortSymbol* inout = nullptr;  ///< No directed value carrier.
        /// A port declared by a port expression (23.2.2.1): its bits, in
        /// place of the whole slot `inner`.
        const ast::Expression* innerExpr = nullptr;
        /// P6 M6 step 4: an input port that mergePorts left to be a load
        /// point, of `instance`.
        const ast::PortSymbol* load = nullptr;
        sir::InstanceId instance{0};
        bool output = false;  ///< The carrier carries the value out.
    };
    std::vector<NetPortCandidate> netPortCandidates_;
    /// P6 M6 step 4 (32.4.4): the input ports that mergePorts leaves to be
    /// load points, and the load points made of them, which
    /// finishLoadPoints completes.
    std::set<const ast::PortConnection*> loadPorts_;
    struct LoadPortBits {
        const NetPortCandidate* port;
        /// (inner bit, outer bit), from the least significant bit.
        std::vector<std::pair<sir::SlotRange, sir::SlotRange>> pairs;
        bool joined = false;
    };
    struct PendingLoadPoint {
        sir::LoadPoint row;
        sir::SlotRange source;
        std::uint32_t depth = 0;
    };
    /// A load port's net inside, whose bits load origins publish, and for
    /// each bit the bit of the net outside them all (makeLoadPoints).
    struct LoadRelay {
        sir::SlotId target;
        std::vector<sir::SlotRange> sources;
        sir::SourceLoc loc;
    };
    std::vector<LoadRelay> loadRelays_;
    /// The load origin of each bit of a load port's net (finishStrengthNets).
    std::map<std::pair<sir::SlotId, std::uint32_t>, sir::StrengthOriginId> loadOrigins_;
    std::vector<PendingLoadPoint> loadRows_;
    void makeLoadPoints(const std::vector<LoadPortBits>& ports);
    void finishLoadPoints();
    /// What a load point on a net publishes, one row each (finishLoadPoints).
    struct LoadGroup {
        std::uint32_t source = sir::kWholeSource;
        std::vector<sir::StrengthOriginId> drivers;
    };
    std::vector<LoadGroup> loadGroups(std::uint32_t net);
    using NetBit = std::tuple<sir::SlotId, std::uint32_t, std::uint32_t>;
    /// The bits of every load port's net inside, each with the bit of the
    /// net outside them all that it is part of.
    std::map<NetBit, NetBit> loadRoots_;
    /// P6 M8 step 2: the bits that a port not collapsed connects, (inner,
    /// outer), whether an identity edge joins them or the port's continuous
    /// assignment carries the value; not those of a load point's port.
    std::vector<std::pair<NetBit, NetBit>> portLinks_;
    struct PortBit {
        sir::SlotKind kind;
        bool implicitOwner = false;
        bool written = false;
    };
    std::map<NetBit, PortBit> portBits_;
    /// Storage that constant selects choose whole: the first leaf's slot,
    /// and the elements chosen, from the left bound of each dimension.
    struct StaticPlace {
        sir::SlotId first;
        std::vector<std::uint32_t> elements;
    };
    std::optional<StaticPlace> staticPlace(const ast::Symbol&, bool netsOnly);
    std::optional<StaticPlace> staticPlace(const ast::Expression&, bool netsOnly);
    bool placeBits(const ast::Type&, StaticPlace&, std::vector<sir::SlotRange>& bits,
                   std::uint64_t first = 0, std::uint64_t count = kAllBits);
    /// The bits of nets that an expression names with constant selects, of a
    /// value of any type: from the least significant bit of a vector, and
    /// value by value in the order of declaration of an unpacked type.
    std::optional<std::vector<sir::SlotRange>> staticNetBits(const ast::Expression&,
                                                             bool netsOnly = true);
    static constexpr auto kAllBits = std::numeric_limits<std::uint64_t>::max();
    /// The same for count bits from the bit at first alone, or for all from it.
    std::optional<std::vector<sir::SlotRange>>
    staticNetBits(const ast::Expression&, bool netsOnly, std::uint64_t first, std::uint64_t count);
    std::map<const ast::Symbol*, sir::SlotId> clockingEvents_;
    std::map<const ast::ProceduralBlockSymbol*, const ast::TimingControl*> inferredClocks_;
    using HistoryTermKey = std::tuple<sir::SlotId, std::uint32_t, std::uint32_t, sir::Edge,
                                      std::vector<sir::SubroutineId>>;
    std::map<std::tuple<sir::InstanceId, sir::SlotId, std::vector<HistoryTermKey>>, std::size_t>
        sampleBindings_;
    std::set<sir::SlotId> clockvars_;
    /// Each output or inout clockvar: its block's event slot and its number
    /// among the block's outputs (SIR_SPEC.md 5.13).
    std::map<const ast::Symbol*, std::pair<sir::SlotId, std::uint32_t>> clockingOutputs_;
    void declareClocking(const ast::ClockingBlockSymbol&);
    /// The global clocking in effect at the place being lowered (14.14).
    const ast::ClockingBlockSymbol* globalClocking() const;
    void lowerClocking(const ast::ClockingBlockSymbol&);
    sir::SlotRange clockingRange(const ast::Expression&, sir::SubroutineId* expression = nullptr,
                                 bool clock = false);
    sir::SlotId clockTick(const ast::SignalEventControl& term, slang::SourceLocation at);
    std::map<std::pair<sir::InstanceId, const ast::SignalEventControl*>, sir::SlotId> clockTicks_;
    void clockingTerms(const ast::TimingControl&, slang::SourceLocation, sir::ClockingBlock&);
    std::optional<sir::SlotId> clockingEvent(const ast::Expression&) const;
    /// The output or inout clockvar a write names, through selects.
    static const ast::ClockVarSymbol* drivenClockvar(const ast::Expression&);
    /// The continuous driver, of strength (strong0, strong1), of net `target`
    /// from the private variable `implicit` of a clocking output (14.16).
    void clockingNetDriver(const ast::ClockingBlockSymbol& block, const ast::Expression& target,
                           sir::SlotId implicit, std::uint32_t width, slang::SourceLocation sl);
    /// A synchronous drive `cb.x <= [##n] e` (14.16).
    Val lowerClockingDrive(const ast::AssignmentExpression&, const ast::ClockVarSymbol&);
    /// The count of `##n`, evaluated once, as u2<64>; a count with x or z
    /// bits or below zero ends the run with `error` (B7).
    Val cycleCount(const ast::Expression& count, std::string_view error, slang::SourceLocation sl);
    /// `##n` as a statement or a statement's timing control (14.11, 14.12).
    void lowerCycleDelay(const ast::CycleDelayControl&, slang::SourceLocation sl);
    /// `@(v.cb)`: the block of the instance the handle holds (14.3, 25.9).
    void waitVirtualClocking(const ast::MemberAccessExpression&, slang::SourceLocation sl);
    /// A synchronous drive through a handle: clocking.drive with these
    /// operands after the event and the output of the instance's block.
    void driveVirtualClocking(const Place& p, const std::vector<sir::Operand>& operands,
                              slang::SourceLocation sl);
    /// Each output or inout clockvar slot: its block's event slot and its
    /// number among the block's outputs, for drives through a handle.
    std::map<sir::SlotId, std::pair<sir::SlotId, std::uint32_t>> clockingOutputSlots_;
    void connectPartialNetPorts();
    /// The side computation of a three-state gate (SIR_SPEC.md 3.5):
    /// instructions [first, first + count) of its process's entry block,
    /// which store to a side slot not made yet (kNone). resolveNets points
    /// them at the side slot of the gate's driver when its net resolves,
    /// and removes them when it does not. `known` is false when the output
    /// is a place whose bits are not fixed; resolving it is unsupported.
    struct GateSide {
        std::size_t first = 0;
        std::size_t count = 0;
        bool known = true;
        sir::BlockId block{0};
    };
    std::map<sir::ProcessId, GateSide> sides_;
    /// The side slot of a three-state gate, of twice the width of the slot it
    /// drives (SIR_SPEC.md 3.5), or none for another driver.
    sir::SlotId gateSideSlot(sir::ProcessId process, sir::SlotId driver, std::string name);
    struct MosOutput {
        sir::SlotRange target;
        sir::SourceLoc loc;
    };
    struct PassiveConnection {
        sir::SlotRange first, second;
        sir::StrengthEdgeKind kind = sir::StrengthEdgeKind::Tran;
        sir::ProcessId owner = sir::kNone;
        bool delayed = false;
        sir::SourceLoc loc;
    };
    std::vector<PassiveConnection> passiveConnections_;
    /// The bits that alias statements join one to one (aliasNets), by the
    /// place of the statement.
    struct AliasJoin {
        sir::SlotRange first, second;
        slang::SourceLocation loc;
    };
    std::vector<AliasJoin> aliasJoins_;
    // Nets of user-defined nettypes (lower_nettype.cpp; SIR_SPEC.md 3.6).
    /// A declaration with storage: that of a variable of the data type of
    /// the nettype. Nets that ports or aliases make one share it. An array
    /// of nets has one for each element, numbered over the design.
    struct NettypeNet {
        const ast::NetSymbol* symbol = nullptr;
        sir::InstanceId instance{0};
        sir::SlotId first{0};
        std::uint32_t leaves = 0;
        std::vector<std::uint32_t> extents;
        std::uint32_t firstNode = 0;
        std::uint32_t nodes = 1;
    };
    std::vector<NettypeNet> nettypeNets_;
    std::map<sir::SlotId, std::uint32_t> nettypeOfSlot_;
    std::uint32_t nettypeNodes_ = 0;
    /// Two nets that are one: always, or while the flag `on` is 1.
    struct NettypeJoin {
        std::uint32_t a = 0, b = 0;
        sir::SlotId on{sir::kNone};
        slang::SourceLocation loc;
    };
    std::vector<NettypeJoin> nettypeJoins_;
    /// A process that drives nets of one declaration, and the storage that
    /// it writes when they are resolved.
    struct NettypeDriver {
        sir::ProcessId process{0};
        std::uint32_t net = 0;
        std::vector<std::uint32_t> nodes;
        sir::SlotId storage{sir::kNone};
    };
    /// The nets that one process resolves. Each member is the nets that are
    /// always one; the switches join members.
    struct NettypeGroup {
        struct Driver {
            std::uint32_t index = 0, node = 0, member = 0;
        };
        std::vector<std::vector<std::uint32_t>> members;
        std::vector<NettypeJoin> switches;
        std::vector<Driver> drivers;
        bool resolved = false;
    };
    void noteNettypeNet(const ast::NetSymbol& net, sir::SlotId first, std::uint32_t leaves);
    const NettypeNet& nettypeNet(const ast::NetSymbol& net, slang::SourceLocation sl);
    std::optional<std::vector<std::uint32_t>> nettypeNodes(const ast::Expression& e);
    /// The storage of one net, if its value is a number.
    std::optional<sir::SlotRange> nettypeBits(std::uint32_t node) const;
    /// Whether an expression is one net with one value.
    bool wholeNettype(const ast::Expression& e);
    bool shareNettype(const ast::NetSymbol& net, const ast::NetSymbol& with,
                      slang::SourceLocation sl);
    void joinNettypes(std::span<const std::uint32_t> a, std::span<const std::uint32_t> b,
                      slang::SourceLocation sl);
    /// These say whether the port, the alias or the switch is one between
    /// nets of nettypes, and join them.
    bool joinNettypePort(const ast::PortSymbol& port, const ast::Expression& outer);
    bool aliasNettypes(const ast::NetAliasSymbol& alias);
    bool joinNettypeSwitch(const ast::PrimitiveInstanceSymbol& gate, const std::string& name,
                           std::optional<bool> onAt);
    Storage nettypeStorage(const NettypeNet& net, sir::SlotId first, std::uint32_t node,
                           slang::SourceLocation sl);
    std::vector<NettypeDriver> nettypeDrivers() const;
    void separateDriver(NettypeDriver& driver, std::uint32_t number);
    std::vector<Val> switchedNets(std::uint32_t count, std::span<const NettypeJoin> switches,
                                  slang::SourceLocation sl);
    Storage callResolution(const ast::SubroutineSymbol& function,
                           const std::vector<ElementBuffer>& drivers, slang::SourceLocation sl);
    void resolveNettypeGroup(const NettypeGroup& group, const std::vector<NettypeDriver>& drivers);
    /// Once every driver is lowered: the storage of the drivers and the
    /// processes that resolve the nets (6.6.7).
    void resolveNettypes();
    // Nets declared interconnect (lower_interconnect.cpp; SIR_SPEC.md 3.7).
    class Interconnects;
    /// The bit that such a net at a terminal of a gate stands for, and the
    /// bits, from the least significant, that one at a port meets when the
    /// other side of the port is a variable or an expression.
    std::map<std::pair<const ast::PrimitiveInstanceSymbol*, const ast::Expression*>, sir::SlotRange>
        interconnectTerminals_;
    std::map<const ast::PortConnection*, std::vector<sir::SlotRange>> interconnectPorts_;
    const ast::PrimitiveInstanceSymbol* gate_ = nullptr;  ///< Being lowered.
    /// What those that are whole nets show in a waveform and to VPI: a type,
    /// and the net whose storage they have, null for one of their own.
    struct InterconnectView {
        const ast::Type* type = nullptr;
        const ast::NetSymbol* net = nullptr;
    };
    std::map<const ast::Symbol*, InterconnectView> interconnectViews_;
    /// The declarations of such nets, where the bits of each are, and the
    /// types of its elements without packed dimensions, null for one that is
    /// connected to nothing.
    struct InterconnectNet {
        const ast::NetSymbol* symbol = nullptr;
        const ast::Type* packed = nullptr;  ///< Of the packed dimensions, if any.
        std::vector<sir::ForeignPlace> places;
        std::vector<const ast::Type*> types;
    };
    std::vector<const ast::NetSymbol*> interconnectNets_;
    std::map<const ast::Symbol*, InterconnectNet> interconnects_;
    void reflectInterconnect(const InterconnectNet& net);
    void reflectDeclaration(sir::ForeignObject& row, const ast::ValueSymbol& symbol);
    sir::ConstId attributeValue(const ast::AttributeSymbol& attribute);
    const ast::Type& shownType(const ast::ValueSymbol& symbol) const {
        const auto at = interconnectViews_.find(&symbol);
        return at == interconnectViews_.end() ? symbol.getType() : *at->second.type;
    }
    void resolveInterconnects(const ast::RootSymbol& root);
    std::optional<Place> interconnectTerminal(const ast::Expression& e);
    void lowerInterconnectPort(const ast::InstanceSymbol& child, const ast::PortSymbol& port,
                               const ast::Expression& outer,
                               const std::vector<sir::SlotRange>& bits);
    Place placeOfBits(const sir::SlotRange& at);
    void lowerPassive(const ast::PrimitiveInstanceSymbol&, const std::string& prefix);
    std::map<sir::ProcessId, MosOutput> mosOutputs_;
    /// The relays of module-path destinations (P6 M1): each publishes every
    /// bit of the private net of the drivers inside its cell (`inside`) as
    /// one driver of that bit of `target`, the destination or, when the cell
    /// is nested in another that delays it too, the outer private net.
    /// For a variable destination, `inside` is the variable, read as its
    /// value with strong strength, and `target` the private net that its
    /// port copies out.
    struct PathRelay {
        sir::SlotId inside;
        sir::SlotId target;
        sir::SourceLoc loc;
        bool variable = false;
        /// The bit of `inside` and that of `target` of each publication, in
        /// order; every bit of two nets of one shape when empty.
        std::vector<std::pair<std::uint32_t, std::uint32_t>> bits;
    };
    std::map<sir::ProcessId, PathRelay> pathRelays_;
    /// The code of a relay: the strength of each of these bits of a net, one
    /// publication after the other.
    void publishBits(sir::Process& relay, sir::SlotId inside, std::span<const std::uint32_t> bits,
                     sir::SourceLoc where);
    /// Makes the carrier of a port that a force keeps apart carry strengths
    /// (connectPartialNetPorts).
    void relayPort(sir::ProcessId carrier,
                   const std::vector<std::pair<sir::SlotRange, sir::SlotRange>>& bits,
                   sir::SourceLoc where);
    std::map<sir::SlotId, sir::SourceLoc> strengthNets_;
    std::map<sir::SlotId, sir::ProcessId> netResolvers_;
    std::set<sir::SlotId> newlyResolvedStrengthNets_;
    std::map<sir::SlotId, sir::SlotId> initialSideValidity_;
    std::map<sir::SlotId, std::vector<sir::StrengthRange>> strengthInitial_;
    void lowerMos(const ast::PrimitiveInstanceSymbol&, const std::string& prefix);
    /// Makes each net that a driver with a highz strength drives a strength
    /// net, so that the value it drives there is z (10.3.4, 28.3.2).
    void noteHighzDrivers();
    void prepareStrengthNets();
    void finishStrengthNets();
    std::vector<std::pair<const ast::SpecifyBlockSymbol*, sir::InstanceId>> specifyBlocks_;
    struct PendingModulePath {
        sir::ModulePath row;
        const ast::TimingPathSymbol* symbol = nullptr;
    };
    std::vector<PendingModulePath> modulePaths_;
    /// The local declaration of each net that a module path or timing check
    /// of an instance names, by instance: a member of an interface instance
    /// reached through ports of several modules has one in each.
    std::map<std::pair<sir::InstanceId, const ast::ValueSymbol*>, sir::SlotId>
        modulePathDeclarations_;
    /// The places in the design's names by the hash of the path, as far as
    /// they were read. Names are only added.
    // kirimasim: unordered-ok looked up only, and every match gets the same slot
    std::unordered_multimap<std::size_t, std::size_t> namePlaces_;
    std::size_t namesRead_ = 0;
    sir::SlotId modulePathDeclaration(const ast::ValueSymbol&);
    void prescanModulePaths(const ast::InstanceSymbol&, sir::InstanceId);
    void prepareModulePaths();
    /// P6 M2 (30.7, UNSPECIFIED_BEHAVIOR.md O15): the pulse controls of one
    /// instance's module, from all of its specify blocks.
    struct PulseControls {
        /// PATHPULSE$ without a path: (reject, error) in ticks.
        std::optional<std::pair<std::uint64_t, std::uint64_t>> module;
        /// PATHPULSE$<input>$<output>, by its terminals' symbols.
        std::map<std::pair<const ast::Symbol*, const ast::Symbol*>,
                 std::pair<std::uint64_t, std::uint64_t>>
            paths;
        /// The limits as each of min:typ:max, of the declaration that gave
        /// each: with the path's terminals, or with none.
        std::map<std::pair<const ast::Symbol*, const ast::Symbol*>, std::vector<sir::DelayChoice>>
            choices;
        /// The declared style and showcancelled setting of destination bits.
        std::map<std::pair<sir::SlotId, std::uint32_t>, bool> onDetect, showCancelled;
    };
    PulseControls pulseControls(std::span<const ast::SpecifyBlockSymbol* const> blocks);
    /// A PATHPULSE$ limit in ticks: scaled and rounded as a path delay; a
    /// negative value, or one with x or z, is 0.
    std::uint64_t pulseLimitTicks(const slang::ConstantValue& value, slang::SourceLocation at);
    /// A path delay in ticks (30.5.1): a negative one is 0.
    std::optional<std::uint64_t> pathDelayTicks(const slang::ConstantValue& value,
                                                slang::SourceLocation at);
    enum class ConditionUse { Specify, Clocking, ClockingInput };
    sir::SubroutineId staticCondition(const ast::Expression&, slang::SourceLocation, ConditionUse);
    void checkModulePathDrivers();
    void delayVariablePort(sir::InstanceId cell, sir::SlotId variable,
                           const std::vector<std::size_t>& members, slang::SourceLocation at,
                           sir::SourceLoc where);
    void finishModulePaths();
    /// Nets declared with a delay of their own (28.16; P6 M1, O13).
    struct DelayedNet {
        sir::SlotId slot;
        const ast::NetSymbol* symbol = nullptr;
    };
    std::vector<DelayedNet> delayedNets_;
    std::set<sir::SlotId> constants_;  ///< The slots of constants (6.20.6).
    /// The nets that inout ports collapse with others, each with the net whose
    /// delay the collapsed net takes, or null (23.3.3.7). Known before any net
    /// has a slot, as what a port becomes depends on it.
    std::map<const ast::NetSymbol*, const ast::NetSymbol*> collapsedDelays_;
    void collapseDelays(const ast::RootSymbol& root);

    /// The names that C code may force (CompileOptions).
    std::function<bool(std::string_view)> isPublic_;
    /// Whether such a name is that of a net, or of a member of it.
    bool publicNet(const ast::NetSymbol& net);
    /// The nets that force statements name, a member of a virtual interface
    /// as that net of each instance, and those that C code may force
    /// (scanDisables, separateForcedPorts).
    std::set<const ast::NetSymbol*> forcedNets_;
    /// The directed ports between whole nets that stay continuous
    /// assignments, as a force would otherwise show on the net that gives
    /// the value (SCHEDULER_SPEC.md 14.4).
    std::set<const ast::PortConnection*> separatePorts_;
    /// The ports between whole nets on which a force shows and that are no
    /// load points: something inside drives the net or gives it a kind, so
    /// the two nets are one, or are kept apart as without load points.
    std::set<const ast::PortConnection*> unloadedPorts_;
    std::optional<std::set<sir::SlotId>> forcedSlots_;
    void noteForce(const ast::ProceduralAssignStatement& force);
    void separateForcedPorts(const ast::RootSymbol& root);
    /// The kind of a net, with its charge when it is a trireg.
    struct NetKind {
        sir::SlotKind kind = sir::SlotKind::Wire;
        std::uint8_t charge = 0;
    };
    static NetKind mergeKinds(NetKind inner, NetKind outer);
    /// The nets that such ports connect, in groups with the kind of the one
    /// net that each would be (Table 23-1).
    struct KindGroup {
        NetKind kind;
        std::vector<sir::SlotId> nets;
        sir::SourceLoc loc;  ///< Of its first port.
    };
    std::vector<KindGroup> kindGroups_;
    std::map<sir::SlotId, std::size_t> kindGroupOf_;
    /// The nets that give a net its value through such ports.
    std::map<sir::SlotId, std::vector<sir::SlotId>> netsBefore_;
    void keepKind(sir::SlotId outer, sir::SlotId inner, bool innerGives, sir::SourceLoc at);
    void meetKind(sir::SlotId net, NetKind inner);
    void settleNetKinds();
    /// The nets that take their value from another net through an input or
    /// output port and are one net with it: a force of theirs shows there too.
    std::set<const ast::NetSymbol*> netsThroughPorts() const;
    /// The same of the parts of nets that ports join (connectPartialNetPorts).
    std::set<sir::SlotId> partsThroughPorts_;
    /// Whether the net of a slot is one of forcedNets_, so that its ports
    /// have been looked at.
    bool forceNoted(sir::SlotId physical);
    /// The net whose delay a net has, its own or that of the net that it is
    /// collapsed with, or null.
    const ast::NetSymbol* delayOf(const ast::NetSymbol& net) const;
    /// The drivers of each delayed net drive a private net, and a relay
    /// publishes its resolved value through a net-delay row.
    void delayNets();
    /// The origins of the net-delay rows, once the relays have theirs.
    void finishNetDelays();
    /// A row of design_.timingChecks before the delays of negative timing
    /// checks: the nets of its terminals, and its limits as written (with
    /// --negative-timing-checks=on, those of $setuphold and $recrem may be
    /// negative).
    struct PendingTimingCheck {
        sir::TimingCheck row;
        const ast::SystemTimingCheckSymbol* symbol = nullptr;
        const ast::ValueSymbol* reference = nullptr;
        const ast::ValueSymbol* data = nullptr;
    };
    /// The row of a check of instance `instance` (P6 M3).
    PendingTimingCheck lowerTimingCheck(const ast::SystemTimingCheckSymbol&,
                                        sir::InstanceId instance, const ast::InstanceSymbol& cell);
    /// Adds the rows of one instance's checks to the design, after
    /// planNegativeTimingChecks with --negative-timing-checks=on.
    void finishTimingChecks(std::vector<PendingTimingCheck>& checks);
    /// A numeric timing-check limit in global ticks after scaling and
    /// rounding (30.5.1, 3.14.1), or none past the largest time; `negative`
    /// says that it was below 0, and the result is then its magnitude.
    std::optional<std::int64_t> timingLimit(const slang::ConstantValue& value, bool& negative);

    // Negative timing checks (P6 M4, M6 step 2b, 31.9; UNSPECIFIED_BEHAVIOR O14).
    /// The delay line (an index of design_.delayLines) of each net that a
    /// $setuphold or $recrem names (Lowerer::planNegativeTimingChecks makes
    /// it and the processes that drive it).
    std::map<const ast::ValueSymbol*, std::uint32_t> delayedSignals_;
    /// With --negative-timing-checks=on, for the checks of one instance: a
    /// delay line for each net of the terminals of its $setuphold and
    /// $recrem, and each check but the skew checks pointed at the lines of
    /// its terminals' nets. The kernel solves O14 from them.
    void planNegativeTimingChecks(std::vector<PendingTimingCheck>& checks);
    /// A terminal named in a timing check: a net or variable, whole or
    /// with a constant select. kind 0 is whole, 1 a bit, 2 a range, 3 an
    /// indexed range up and 4 one down.
    struct TerminalKey {
        const ast::Symbol* symbol = nullptr;
        std::int64_t left = 0, right = 0;
        int kind = 0;
        auto operator<=>(const TerminalKey&) const = default;
    };
    std::optional<TerminalKey> terminalKey(const ast::Expression& e);
    /// P6 M6: the declared indices of the most and least significant bits
    /// that a terminal names.
    std::pair<std::int64_t, std::int64_t> declaredBits(const TerminalKey& key);
    /// A terminal of a specify block in the current instance: a four-state
    /// integral net, whole or a constant select of a simple vector (30.4.2,
    /// 31.8). `bits` are the bits it names in its physical net, from the
    /// least significant, which is the rightmost as written; `declaration`
    /// is its local declaration (modulePathDeclaration). `what` names the
    /// terminal in the reports of unsupported forms. With `interfacePorts`,
    /// the net may be a member of the interface instance that a port of the
    /// current instance connects; with `variables`, the terminal may be a
    /// variable (P6 M1, O12).
    struct SpecifyTerminal {
        const ast::ValueSymbol* symbol = nullptr;
        sir::SlotRange bits;
        sir::SlotId declaration;
        bool throughInterfacePort = false;
    };
    SpecifyTerminal specifyTerminal(const ast::Expression& e, std::string_view what,
                                    bool interfacePorts = false, bool variables = false);
    /// P6 M7: a terminal as written, for VPI: `declaration` with the select
    /// of `e`, or an expression (SIR_SPEC.md 6).
    sir::WrittenTerminal writtenTerminal(const ast::Expression& e, sir::SlotId declaration);
    /// P6 M6 (docs/notes/p6-sdf-proposal.md section 9): a condition as
    /// SDF can match it, in prefix order; empty when SDF's syntax cannot
    /// write it.
    std::vector<sir::ConditionNode> conditionTree(const ast::Expression& e);
    /// P6 M7: the path declarations, kept for reflection (buildForeignReflection).
    std::vector<sir::PathDeclaration> pathDeclarations_;
    /// The delayed signal of each copy made so far, and its original.
    std::map<TerminalKey, TerminalKey> delayedCopies_;
    /// The delayed signals of $setuphold and $recrem as zero-delay copies
    /// of their originals, one per pair (31.9.4, UNSPECIFIED_BEHAVIOR O7).
    void lowerDelayedSignals(const ast::SpecifyBlockSymbol& block, const std::string& prefix);
    void addStrengthSideValidity(sir::ProcessId process, sir::SlotId driver);
    /// The type-table rows of the UDP tables made so far.
    std::map<const ast::PrimitiveSymbol*, sir::TypeId> udpTables_;
    /// The type-table rows of the enumerated types made so far.
    std::map<const ast::EnumType*, sir::TypeId> enumRows_;
    /// The port connections whose nets are merged (mergePorts), and the
    /// slots they share.
    std::set<const ast::PortConnection*> mergedPorts_;
    std::set<sir::SlotId> mergedSlots_;
    /// Process names used so far, "<scope>.<kind>" -> the next number.
    std::map<std::string, std::uint32_t> nameCounts_;
    std::map<sir::InstanceId, sir::ProcessId>
        staticInit_;                              ///< Instance -> its static-init process.
    std::map<sir::InstanceId, Body> staticBody_;  ///< Its lowering state.
    std::map<sir::InstanceId, slang::SourceLocation> staticLoc_;  ///< Its first initializer.
    /// The static variables put into static-init processes, in the order of
    /// their stores there: each with its process.
    std::vector<std::pair<const ast::VariableSymbol*, sir::ProcessId>> staticInits_;
    /// What the subroutines a cont process calls write, by process, until
    /// finishDrives adds them to its writes.
    std::map<sir::ProcessId, std::vector<sir::SlotRange>> callWrites_;
    /// Subroutines lowered so far, per instance and symbol.
    std::map<std::pair<sir::InstanceId, const ast::Symbol*>, sir::SubroutineId> subs_;
    /// The same for productions of randsequence statements.
    std::map<std::pair<sir::InstanceId, const ast::Symbol*>, ProductionSub> productionSubs_;
    std::set<sir::SubroutineId> productionIds_;
    MadeSyntax made_;
    /// laterWork of each function looked at so far.
    std::map<const ast::SubroutineSymbol*, std::optional<LaterWork>> laterWork_;
    std::map<sir::SubroutineId, std::vector<sir::SlotRange>> subWrites_;
    /// What a body writes through virtual interfaces: the member in every
    /// instance that the handle can name (SIR_SPEC.md 3.4).
    std::map<sir::SubroutineId, std::vector<sir::SlotRange>> subHandleWrites_;
    std::map<sir::ProcessId, std::vector<sir::SlotRange>> handleWrites_;
    /// Each formal argument's SIR arguments: the first and how many; an
    /// unpacked structure has one per leaf. An aggregate return value's
    /// ($return) come after them (SIR_SPEC.md 8).
    std::map<sir::SubroutineId, std::vector<std::pair<std::uint32_t, std::uint32_t>>> argParams_;
    std::map<sir::SubroutineId, std::vector<ReadRange>> subReads_, subHandleReads_;
    std::map<sir::SubroutineId, std::vector<VirtualRead>> subVirtualReads_;
    /// Event-object reads need named-event sensitivity, not slot changes.
    std::set<sir::SubroutineId> triggeredReaders_;
    /// The reads of covergroup options in each body (lowerCoverageOption).
    std::map<sir::ProcessId, std::vector<OptionRead>> optionReads_;
    std::map<sir::SubroutineId, std::vector<OptionRead>> subOptionReads_;
    /// What processes wait on apart from their triggers: the conditions of
    /// waits, the expressions of event controls and the $monitor processes.
    std::set<sir::SubroutineId> waitedOn_;
    std::set<sir::ProcessId> monitors_;
    /// The subroutines each body calls, by process and by subroutine.
    struct Calls {
        std::map<sir::ProcessId, std::vector<sir::SubroutineId>> byProcess;
        std::map<sir::SubroutineId, std::vector<sir::SubroutineId>> bySubroutine;
        /// The list of the body being lowered.
        std::vector<sir::SubroutineId>& of(const Body& b) {
            return b.isSub ? bySubroutine[b.sub] : byProcess[b.proc];
        }
    };
    /// The calls, and those through a virtual interface apart: the handle
    /// may name any instance, and each call is of one of them (SIR_SPEC.md
    /// 3.4). A body can call one subroutine in both ways.
    struct CallGraph {
        Calls all, direct, handle;
        void add(const Body& caller, sir::SubroutineId callee, bool throughHandle = false) {
            all.of(caller).push_back(callee);
            (throughHandle ? handle : direct).of(caller).push_back(callee);
        }
    };
    /// Calls made by each body.
    CallGraph callees_;
    /// The functions each body calls outside assertion action blocks, whose
    /// reads are an always_comb's too (SCHEDULER_SPEC.md 6.3).
    CallGraph readCallees_;
    /// The functions that run deferred assertions' actions (deferAction),
    /// with where each assertion is. Like tasks, what they write is not
    /// their caller's (SIR_SPEC.md 3.4).
    std::map<sir::SubroutineId, slang::SourceLocation> actions_;
    /// The reads of each always_comb and always_latch, for its sensitivity.
    std::map<sir::ProcessId, std::vector<ReadRange>> combReads_;
    std::map<sir::ProcessId, std::vector<VirtualRead>> combVirtualReads_;
    std::map<sir::ProcessId, std::set<sir::SlotId>> combLocals_;
    std::map<sir::ProcessId, slang::SourceLocation> implicitLocations_;
    /// Selected container reads require a later longest-static-prefix form.
    /// The key is (subroutine, body index); @* still uses whole identifiers.
    std::map<std::pair<bool, std::uint32_t>, std::set<sir::SlotId>> containerSelections_;
    /// From scanDisables: the named blocks and tasks a disable names, the
    /// blocks reached from outside their body, and the blocks that start
    /// processes they do not wait for or call tasks.
    std::set<const ast::Symbol*> disableTargets_;
    std::set<const ast::Symbol*> assertionLabels_;
    std::set<const ast::Symbol*> disabledFromOutside_;
    std::set<const ast::Symbol*> blocksThatSpawn_;
    std::map<const ast::SubroutineSymbol*, bool> mayFork_;
    std::map<const ast::Symbol*, std::uint32_t> scopeIds_;
    /// Expressions that stand for values already evaluated: the arguments
    /// of a deferred assertion's action inside its function.
    std::map<const ast::Expression*, Val> substitutions_;
    /// The same for the keys of associative arrays, which may have several
    /// parts (captureTarget).
    std::map<const ast::Expression*, std::vector<sir::Operand>> capturedKeys_;
    /// Expressions whose value a frame variable holds. The indices that an
    /// event control evaluates once, when it executes (14.15): the watch reads
    /// a frame variable of the waiting body or, for a detached watch, an input
    /// in its own frame. And the inputs of a function that a constraint calls.
    std::map<const ast::Expression*, std::pair<sir::FrameVarId, sir::Type>> heldValues_;
    /// The indices in `e` that are not constants, of selects of clocking
    /// inputs and inouts.
    std::vector<const ast::Expression*> clockvarIndices(const ast::Expression& e);
    /// Evaluates the operand of a replication by zero for its side effects
    /// (11.4.12.1).
    void zeroReplicationEffects(const ast::Expression& e);
    /// The size of new[], as a longint (7.5.1).
    Val newArraySize(const ast::NewArrayExpression& e, slang::SourceLocation sl);
    /// The sampled input row of each bound read, and which sample to read:
    /// 0 the current one, n the one n clock events before (16.9.3).
    struct SampleReads {
        std::map<const ast::Expression*, std::size_t> bindings;
        unsigned depth = 0;
        bool future = false;  ///< Those of the next tick of the global clock (16.9.4).
    };
    sir::SubroutineId historyGuard(const ast::Expression& e);
    /// A const cast of what is no constant: its current value, never a sample
    /// (16.5.1).
    bool currentCast(const ast::Expression& e);
    Val currentValue(const ast::Expression& cast);
    /// What a predicate calls for a function: the function itself, a copy with
    /// automatic variables of a static one, or nothing for one that may keep a
    /// value between calls (16.6; lower_predicate_function.cpp).
    std::optional<sir::SubroutineId> predicateFunction(sir::SubroutineId id);
    std::map<sir::SubroutineId, std::optional<sir::SubroutineId>> predicateFunctions_;
    void bindSampleReads(const ast::Expression&, const std::optional<sir::SampleClock>&,
                         SampleReads*, bool property = false);
    const SampleReads* sampleReads_ = nullptr;
    /// While an operand of a property with a function of the next global tick
    /// (16.9.4) is lowered: the slot where the property keeps each sample, as
    /// its steps are taken at that tick.
    std::map<sir::SlotId, sir::SlotId>* keptSamples_ = nullptr;
    /// A function of the next global tick in a property, or none.
    static const ast::CallExpression* futureFunction(const ast::AssertionExpr& property);
    /// Adds the sample that `e` reads, a variable or net under the selects in
    /// `bases`, to `reads`.
    void bindSampledName(const ast::Expression& e,
                         const std::map<const ast::Expression*, const ast::Expression*>& bases,
                         const std::optional<sir::SampleClock>& clock, SampleReads& reads);
    /// The reads of an always_ff of a checker, which are of sampled values
    /// but for the variables of its event control (17.5).
    void bindCheckerReads(const ast::Statement& body, SampleReads& reads);
    /// The clock of the concurrent property being lowered: a clocking event,
    /// or the event of a clocking block. Sampled-value functions in the
    /// property count on it (16.9.3).
    struct PropertyClock {
        const ast::TimingControl* timing = nullptr;
        const ast::ClockingBlockSymbol* block = nullptr;
        slang::SourceLocation at;
        std::optional<sir::SampleClock> history;  ///< Made for the first such function.
        /// An operand that a clocking block samples, which it updates in
        /// Observed (14.13, 16.18).
        bool readsClockvar = false;
        const ast::TimingControl& event() const { return block ? block->getEvent() : *timing; }
    };
    /// Of the part of a property that is being lowered (16.13.3), or none.
    PropertyClock* propertyClock_ = nullptr;
    /// The values that an instance of a procedural assertion takes when it
    /// is reached: automatic variables of the procedure and const casts
    /// (16.14.6.1). Each has a hidden slot among the property's locals.
    struct Captures {
        struct Value {
            const ast::Expression* value;
            sir::SlotId slot;
            std::uint32_t local;  ///< Its place among the property's locals.
        };
        const Body* procedure = nullptr;
        std::vector<Value> values;
    };
    std::map<const ast::Expression*, sir::SlotId> capturedCasts_;
    /// What starts the attempts of a property, and what their ends do.
    enum class PropertyUse : std::uint8_t {
        Static,  ///< Each clock event; the actions (16.14.5).
        Queued,  ///< Each instance that a procedure queues; the actions (16.14.6).
        Expect,  ///< Each process that waits, which goes on (16.17).
        Detect,  ///< Each clock event; every match triggers an event (9.4.2.4).
    };
    struct PropertyStatement {
        const ast::AssertionExpr& property;
        ast::AssertionKind kind;
        slang::SourceLocation at;
        PropertyUse use = PropertyUse::Static;
        const ast::Statement* ifTrue = nullptr;
        const ast::Statement* ifFalse = nullptr;
        const ast::Symbol* label = nullptr;
        const ast::Statement* written = nullptr;  ///< None for a detector.
        sir::SlotId event{};                      ///< Of a detector.
        /// The clock of the property whose action holds this one, if any.
        const PropertyClock* around = nullptr;
    };
    /// The clock of a property or sequence that writes none, and the value of
    /// `$inferred_clock` (16.14.7): that of the property around it, that of
    /// the procedure, or the default clocking.
    PropertyClock clockFrom(const PropertyClock* around, bool procedural);
    /// Whether two clocks of a property are one: written alike, or the same
    /// edge of the same signal.
    bool sameClock(const PropertyClock& a, const PropertyClock& b);
    /// The clock that a clocking event of a property names, or none when it
    /// keeps the one that flows to it ($inferred_clock).
    std::optional<PropertyClock> writtenClock(const ast::ClockingAssertionExpr& e) const;
    /// The semantic leading clocks of a sequence or property (16.16.1), where
    /// none is the inherited one.
    std::vector<std::optional<PropertyClock>> leadingClocks(const ast::AssertionExpr& e) const;
    /// The clock of a sequence or property that a clocking block declares,
    /// the block's event (14.3).
    static std::optional<PropertyClock> blockClock(const ast::AssertionInstanceExpression& inst);
    /// Clocks where `clock` is the inherited one.
    static std::vector<std::optional<PropertyClock>>
    inheriting(std::vector<std::optional<PropertyClock>> clocks,
               const std::optional<PropertyClock>& clock);
    std::vector<std::optional<PropertyClock>> sequenceClocks(const ast::AssertionExpr& e) const;
    /// Whether an assertion expression to which `clock` flows is a sequence
    /// rather than a property (16.9, 16.12): Booleans, concatenation,
    /// repetition, first_match and the sequence operators, through named
    /// sequences and properties.
    bool isSequence(const ast::AssertionExpr& e, const PropertyClock& clock);
    /// The clock that flows out of the end of the left operand of an
    /// implication or a followed-by to the right one (16.13.3), or none when
    /// it is the one that flows in.
    std::optional<PropertyClock> clockAfter(const ast::AssertionExpr& e) const;
    /// One `$assert.property` in the process being lowered; returns the
    /// constant of its site, which has no meaning for a detector. With
    /// `captures`, a procedure starts the attempts.
    sir::Operand lowerProperty(const PropertyStatement& statement, Captures* captures);
    /// The same in a static process of its own beside the body being lowered.
    sir::Operand declareProperty(const PropertyStatement& statement, Captures* captures);
    /// The operands of the values an attempt takes from the procedure.
    void captureOperands(const Captures& captures, std::vector<sir::Operand>& ops,
                         slang::SourceLocation sl);
    void lowerProceduralProperty(const ast::ConcurrentAssertionStatement& s);
    void lowerExpect(const ast::ConcurrentAssertionStatement& s);
    /// The hidden event that the end points of a sequence instance trigger,
    /// for event controls and `triggered` in procedures (9.4.2.4, 16.13.6).
    sir::SlotId sequenceEvent(const ast::AssertionInstanceExpression& instance);
    std::map<std::tuple<sir::InstanceId, const void*, const void*, const void*>, sir::SlotId>
        sequenceEvents_;
    /// Adds what a property reads to the reads of the procedure that holds
    /// it, as the conditions of an immediate assertion are (9.2.2.2.1).
    void notePropertyReads(const ast::AssertionExpr& property);
    /// The clock that a procedure gives (16.14.6), or null.
    const ast::TimingControl* inferredClock(const ast::ProceduralBlockSymbol* procedure);
    /// That of the place of a checker instance: of the procedure that holds
    /// it, or the default clocking (16.14.7).
    const ast::TimingControl* clockAround(const ast::CheckerInstanceBodySymbol& checker);
    std::map<const ast::CheckerInstanceBodySymbol*, const ast::ProceduralBlockSymbol*>
        checkerProcedures_;
    /// The innermost checker that a scope is in, or null.
    static const ast::CheckerInstanceBodySymbol* checkerAround(const ast::Scope& scope);
    /// The free variables of checkers (17.7), as they are declared, and what
    /// the assumptions in checkers name (17.7.2).
    std::vector<std::pair<sir::InstanceId, const ast::VariableSymbol*>> freeVariables_;
    struct Assumption {
        sir::InstanceId checker{sir::kNone};
        sir::Operand site;
        std::vector<sir::SlotRange> reads;
        /// What an assume set cannot have, and where.
        std::optional<std::pair<slang::SourceLocation, std::string_view>> outside;
    };
    std::vector<Assumption> assumptions_;
    static bool isFreeVariable(const ast::ValueSymbol& v);
    void declareFreeVariable(const ast::VariableSymbol& v);
    /// Its slots: one, or one for each leaf of a structure.
    std::pair<sir::SlotId, std::uint32_t> slotsOf(const ast::ValueSymbol& v) const;
    void randomInitial(const ast::VariableSymbol& v, slang::SourceLocation sl);
    void lowerFreeVariables();
    /// The longest static prefix of a name or select (11.5.3), as it lies in slots.
    template <class Note> void staticPrefix(const ast::Expression& e, const Note& note);
    /// The same of every name that a property reads, except in its clocks.
    template <class Note> void propertyReads(const ast::AssertionExpr& property, const Note& note);
    /// Whether the scope is in a checker that a procedure instantiates,
    /// whatever the checkers between.
    static bool inProcedure(const ast::Scope& scope);
    void lowerProceduralChecker(const ast::ProceduralCheckerStatement& s);
    /// The static assertions of a checker, where a procedure instantiates it.
    void lowerStaticAssertions(const ast::Scope& scope, const std::string& prefix);
    /// Puts the body and the property being lowered aside, to lower a process
    /// of its own in the middle of them.
    class Aside {
    public:
        explicit Aside(Lowerer& lowerer);
        ~Aside();
        Aside(const Aside&) = delete;
        Aside& operator=(const Aside&) = delete;
        const Body& body() const { return body_; }

    private:
        Lowerer& lowerer_;
        Body body_;
        PropertyClock* clock_;
        std::map<const ast::Symbol*, sir::SlotId> locals_;
        std::map<std::pair<const ast::Expression*, const PropertyClock*>, sir::SlotId> methods_;
        std::map<const ast::Expression*, sir::SlotId> casts_;
        const SampleReads* reads_;
        std::map<sir::SlotId, sir::SlotId>* kept_;
        const ast::Symbol* eval_;
        sir::InstanceId instance_;
    };
    /// The clock and event operands of `$assert.property`. A `direct` clock
    /// is a posedge of a whole signal, which needs no clocking event.
    std::pair<sir::Operand, std::string_view> propertyClockOperands(const PropertyClock& clock,
                                                                    bool direct);
    /// The named events that clock a property: the property follows the
    /// event object that each names at the start.
    std::vector<std::pair<sir::SlotId, slang::SourceLocation>> propertyEvents_;
    void checkPropertyEvents();
    std::optional<sir::SlotId> staticEvent(const ast::Expression& e);
    /// The hidden slots of the local variables of the property being
    /// lowered (16.10), and of the end points of its sequence methods
    /// (16.13.6), which its guards and items read unsampled.
    std::map<const ast::Symbol*, sir::SlotId> assertionLocals_;
    /// Where a property reads the method of a call, on each clock.
    std::map<std::pair<const ast::Expression*, const PropertyClock*>, sir::SlotId> sequenceMethods_;
    std::vector<Val> queueLast_;  ///< The current queue selector's $ value.
    const ast::RootSymbol* root_ = nullptr;
    /// An argument of $dumpvars: the constant that gets its row of the dump
    /// table, which is made last (buildDumpTable), and what it names.
    struct DumpRef {
        sir::ConstId constant{0};
        const ast::Symbol* symbol = nullptr;
        bool scope = false;
    };
    std::vector<DumpRef> dumpRefs_;
    /// The instances that a $dumpports names.
    std::set<const ast::InstanceSymbol*> dumpedPorts_;
    /// The driver slot whose value a resolver publishes on an origin.
    std::map<sir::StrengthOriginId, sir::SlotId> originDrivers_;
    /// With reflection on, what the property of a concurrent assertion and the
    /// statement of an immediate one became: a site for each time it was
    /// lowered, with the expressions of its predicates.
    struct LoweredAssertion {
        std::uint32_t site = 0;
        std::vector<const ast::Expression*> predicates;
    };
    std::map<const void*, std::vector<LoweredAssertion>> loweredAssertions_;
    /// With reflection on, the places where each statement executes: of a
    /// statement, or of an assignment in the header of a for loop by its
    /// expression or variable. And where those that VPI is told of afterwards
    /// have executed (38.36.1).
    struct Executions {
        std::array<std::vector<sir::ModelPlace>, 5> marks;
        std::vector<sir::ModelPlace>& operator[](Mark mark) { return marks[std::size_t(mark)]; }
        const std::vector<sir::ModelPlace>& operator[](Mark mark) const {
            return marks[std::size_t(mark)];
        }
    };
    std::map<const void*, Executions> statementPlaces_;
    /// The frame variables that a source variable is, in every body that has it.
    std::map<const ast::Symbol*, std::vector<sir::ModelHome>> homes_;
    /// The scope name of each assertion site, the site of each assertion
    /// label, and the operands of $assertcontrol that name a label.
    std::vector<std::string> siteScopes_;
    std::map<const ast::Symbol*, std::uint32_t> labelSites_;
    std::vector<std::pair<sir::ConstId, const ast::Symbol*>> siteRefs_;
    /// The label of the immediate assertion being lowered, if it has one.
    const ast::Symbol* assertionLabel_ = nullptr;
    std::map<const ast::Symbol*, std::uint32_t> dumpScopeRows_;
    std::map<const ast::Symbol*, std::uint32_t> dumpVarRows_;
    /// For $typename: the typedefs that declare structures, unions and
    /// enumerations, and the anonymous ones of each namespace in order.
    std::map<const ast::Type*, const ast::TypeAliasType*> typeAliases_;
    bool aliasesScanned_ = false;
    std::map<const ast::Scope*, std::vector<const ast::Type*>> anonymous_;
    const ast::Symbol* evalSymbol_ = nullptr;  ///< Where constants are evaluated.
    Body b_;

    // The instance tree is walked twice, depth first and in source order
    // (SIR_SPEC.md 1): first for the instance table, the slots of nets and
    // variables and the static initializers, then for the processes.
    sir::InstanceId addInstance(const ast::InstanceSymbolBase& inst, std::string_view definition,
                                sir::InstanceId parent, sir::InstanceKind kind);
    void declareInstance(const ast::InstanceSymbol& inst, sir::InstanceId parent);
    /// A checker instance has its own variables, as a module instance has (17.3).
    void declareChecker(const ast::CheckerInstanceSymbol& inst, sir::InstanceId parent);
    /// Reports a program instance or an anonymous program as unsupported.
    /// Program code runs in the reactive region set (24.3.1), which comes
    /// with programs in P4 (SCHEDULER_SPEC.md, part 4); until then a program
    /// is not run like a module.
    /// Whether s is a DPI-C import, which is not implemented yet (P4,
    /// 35.5): one is reported at its declaration, once, whether it is
    /// called or not (CLI.md 5), and never lowered to a body.
    void lowerDpiExports(const ast::RootSymbol& root);
    static std::string dpiSignature(const ast::SubroutineSymbol& sub);
    const ast::Type* dpiHeldType(const ast::Type& formal, const ast::Type& actual,
                                 slang::SourceLocation sl);
    Val lowerDpiCall(const ast::CallExpression& call, const ast::SubroutineSymbol& sub,
                     std::string signature);
    bool reportDpiImport(const ast::Symbol& s);
    /// The rows of the packages and compilation units that hold variables,
    /// nets or subroutines, in source order, with their slots and static
    /// initializers, before any instance (SIR_SPEC.md 2, 3.3, 7.1).
    void declarePackages(const ast::RootSymbol& root);
    static bool hasStaticReturnDefaults(const ast::Symbol& symbol);
    /// The package or compilation unit a symbol is declared in, if any.
    static const ast::Symbol* packageOf(const ast::Symbol& s);
    /// The row of the package or compilation unit a symbol is declared in,
    /// if it is declared in one; made on first use.
    std::optional<sir::InstanceId> rowOf(const ast::Symbol& s);
    /// The row of a package or compilation unit, made on first use.
    sir::InstanceId rowFor(const ast::Symbol& scope);
    /// The full name that reflection has for a declaration, as
    /// sir::reflectedName is that of storage. A compilation unit gives no name
    /// to what it declares (3.12.1), so two of them can declare one name: here
    /// that of the unit's row comes first (37.10, detail 5).
    std::string foreignPath(const ast::Symbol& symbol);
    void declareScope(const ast::Scope& scope);
    bool hasClassStatics(const ast::ClassType& type);
    bool hasGenericClassStatics(const ast::GenericClassDefSymbol& type);
    void declareSpecializationStatics(const ast::GenericClassDefSymbol& generic);
    void declareLateSpecializationStatics(std::vector<std::size_t>& filled);
    void declareClassStatics(const ast::ClassType& type);
    /// The nets of an alias statement share one slot (SIR_SPEC.md 3.5).
    void aliasNets(const ast::NetAliasSymbol& alias);
    void lowerInstance(const ast::InstanceSymbolBase& inst, const ast::Scope& body);
    void lowerChecker(const ast::CheckerInstanceSymbol& inst);
    /// Assigns an output port, or an output argument of a checker, to its connection.
    void storeOutput(const ast::ValueSymbol& inner, const ast::Expression& ext,
                     slang::SourceLocation sl);
    void lowerScope(const ast::Scope& scope, const std::string& prefix);
    /// The implicit continuous assignments of a child's port connections
    /// (4.9.6, SIR_SPEC.md 3.5).
    void lowerPorts(const ast::InstanceSymbol& child);
    void setProgramOutputOwner(const ast::InstanceSymbol& child, const ast::PortSymbol& port,
                               std::size_t first);
    /// The pull on an input port of `child` left unconnected where
    /// `unconnected_drive is in effect (22.9, VALUE_SEMANTICS.md 5.3); a
    /// variable port is not pulled (UNSPECIFIED_BEHAVIOR.md N10).
    /// The implicit continuous assignment of a port whose variable is an
    /// unpacked structure or an array of them (23.3.3).
    /// The implicit continuous assignment of a port whose expression inside
    /// the module is a bit or part of a vector (23.2.2.1).
    void lowerPortExpression(const ast::InstanceSymbol& child, const ast::PortSymbol& ps,
                             const ast::Expression& inner, const ast::Expression& ext,
                             const std::string& name);
    void lowerStructPort(const ast::InstanceSymbol& child, const ast::PortSymbol& ps,
                         const ast::Expression& ext, const std::string& name);
    void pullUnconnected(const ast::InstanceSymbol& child, const ast::PortSymbol& ps);
    /// The name of a gate or UDP instance, with the indices of its element
    /// when it is part of an array.
    std::string primitiveName(const ast::PrimitiveInstanceSymbol& g, const std::string& prefix,
                              std::string_view kind);
    /// A built-in gate or pull (VALUE_SEMANTICS.md 5.8), or one element of an
    /// array of them.
    void lowerPrimitive(const ast::PrimitiveInstanceSymbol& g, const std::string& prefix);
    /// A user-defined primitive instance (VALUE_SEMANTICS.md 5.9).
    void lowerUdp(const ast::PrimitiveInstanceSymbol& g, const std::string& prefix);
    /// The type-table row of a UDP's table, made on first use.
    sir::TypeId udpTable(const ast::PrimitiveSymbol& prim, slang::SourceLocation sl);
    /// The type-table row of an enumerated type, made on first use.
    sir::TypeId memoryDeclType(const ast::Type& element, const std::vector<sir::ArrayDim>& dims,
                               slang::SourceLocation sl);
    sir::TypeId enumRow(const ast::EnumType& et, slang::SourceLocation sl);
    /// The static-init process of the current instance, made on first use.
    void ensureStaticInit(const ast::Symbol& at, slang::SourceLocation sl);
    /// Merges the child's nets with the parent's where a port connects
    /// whole nets of the same type (SIR_SPEC.md 3.5, 23.3.3.7).
    void mergePorts(const ast::InstanceSymbol& child);
    /// A ref port names the variable that it is connected to (23.3.3.2): a
    /// whole variable shares its slots with the port's name. The name of a
    /// port that is connected to an element or a member is read, written and
    /// waited on through that expression (refConnection).
    void joinReference(const ast::PortSymbol& port, const ast::ValueSymbol& inner,
                       const ast::Expression& outer);
    /// A cont process (SIR_SPEC.md 7.1): `body` lowers the right-hand side
    /// and the store; the process waits on what it reads.
    /// `strength` is the drive strength for 1 and for 0 (VALUE_SEMANTICS.md
    /// 5.3), used when the net it drives needs resolution.
    /// With `table`, the writes take their delays from that gate table
    /// instead of `delay` (P6 M6 step 3).
    void lowerCont(const std::string& name, slang::SourceLocation sl, const ast::Symbol& evalAt,
                   slang::function_ref<void()> body,
                   std::pair<std::uint8_t, std::uint8_t> strength = {6, 6},
                   const ast::TimingControl* delay = nullptr,
                   std::optional<sir::SlotId> table = std::nullopt);
    /// P6 M6 step 3: in a design that calls $sdf_annotate, the table of a
    /// gate's delays (SIR_SPEC.md, gate-delay rows), which the instance's
    /// static initializer fills with the delays the gate was written with;
    /// none elsewhere, and for primitives that take no delay.
    std::optional<sir::SlotId> gateTable(const ast::PrimitiveInstanceSymbol& g,
                                         const std::string& name, slang::SourceLocation sl);
    /// The three delays of a gate table, read in the body being lowered;
    /// the table never wakes the process.
    std::array<Val, 3> tableDelays(sir::SlotId table, slang::SourceLocation sl);
    /// The gate-delay rows, each with the ports its gate drives.
    void finishGateDelays();
    /// The output and inout ports that a gate's outputs are, or a part of,
    /// in its instance and up through each instance whose port connects a
    /// net or a constant select of one (O18).
    std::vector<sir::GateDrive> gateDrives(const ast::PrimitiveInstanceSymbol& g);
    /// The rise, fall and turn-off delays of a continuous assignment, gate
    /// or UDP in ticks: one delay for all, two with the lesser for
    /// turn-off, or three (10.3.3, 28.16).
    std::array<Val, 3> delaysOf(const ast::TimingControl& t, slang::SourceLocation sl);
    /// The ticks of a delay3: rise, fall and turn-off (28.16, 10.3.3).
    std::array<std::optional<std::uint64_t>, 3> delayTicks3(const ast::TimingControl& t,
                                                            slang::SourceLocation sl);
    /// Makes the process wait on what its body read, not on what the
    /// subroutines it calls read inside: the operands of a continuous
    /// assignment (10.3.2) and the implicit sensitivity of @* (9.4.2.2,
    /// SCHEDULER_SPEC.md 9.2).
    void triggerOnReads(slang::SourceLocation);
    /// `@* statement` as a wait of its own, for a statement that may wait too
    /// or is no whole procedure (9.4.2.2, SIR_SPEC.md 7.2).
    void lowerImplicitWait(const slang::ast::TimedStatement& s);
    /// An item of an event control that occurs when an event variable, a
    /// slot or an element of one, no longer holds what it held at the end of
    /// `wait`, the block that is to have the control.
    sir::Operand anotherEvent(sir::BlockId wait, const sir::Operand& variable,
                              slang::SourceLocation sl);
    /// The next process name for a kind of process in a scope.
    std::string processName(const std::string& prefix, const std::string& kind);
    /// Drops the processes from number `first` on, after an unsupported
    /// construct, with the static-init processes made meanwhile.
    void dropProcesses(sir::ProcessId first);
    /// "<file>:<line>:<column>" of a SIR source position.
    void reportUnsupportedNet(sir::SourceLoc where, const std::string& reason);
    std::string whereOf(const sir::SourceLoc& l) const;
    /// The nets that need resolution (VALUE_SEMANTICS.md 5.5) get a driver
    /// slot per driver and a process that resolves them (SIR_SPEC.md 3.5).
    void resolveNets();
    using NetWrites = std::vector<std::pair<sir::ProcessId, sir::SlotRange>>;
    /// The drivers of each net: the cont processes that write it.
    std::map<sir::SlotId, NetWrites> netDrivers() const;
    /// Whether the drivers of a net are resolved: several of them write a
    /// bit, or the net has a pull or supply of its own (VALUE_SEMANTICS.md 5.5).
    bool resolvedNet(sir::SlotId net, const NetWrites& writes) const;
    void resolveArrayNet(sir::SlotId net, const NetWrites& writes,
                         const std::vector<sir::ProcessId>& drivers, sir::SourceLoc where);
    /// After every body is lowered: the write sets and the always_comb
    /// sensitivity, including what called subroutines read and write.
    void finishDesign();
    /// After the nets are resolved: what each cont process drives, and then
    /// what the functions it calls write (SIR_SPEC.md 3.4).
    void finishDrives();
    void lowerProcedure(const ast::ProceduralBlockSymbol& pb, const std::string& prefix);
};

template <class F>
void Lowerer::countUp(const Val& first, const Val& limit, F&& body, slang::SourceLocation sl) {
    const auto index = sir::u2(64);
    const auto counter = newFrameVar(index);
    emitVoid(sir::Op::Fstore, {sir::Operand::frame(counter), first.op}, sl);
    const auto head = newBlock(), loop = newBlock(), done = newBlock();
    jump(head, sl);
    setBlock(head);
    const auto at = emit(sir::Op::Fload, index, {sir::Operand::frame(counter)}, sl);
    const auto more = emit(sir::Op::Lt, sir::u2(1), {at.op, limit.op}, sl);
    terminate(sir::Op::BrIf, {more.op, sir::Operand::block(loop), sir::Operand::block(done)}, sl);
    setBlock(loop);
    body(at);
    const auto next = emit(sir::Op::Add, index, {at.op, constant(index, 1).op}, sl);
    emitVoid(sir::Op::Fstore, {sir::Operand::frame(counter), next.op}, sl);
    jump(head, sl);
    setBlock(done);
}

template <class F>
void Lowerer::StreamRange::each(Lowerer& lower, bool apart, F&& body,
                                slang::SourceLocation sl) const {
    constexpr std::uint64_t kFew = 64;
    const auto size = sir::u2(64);
    if (length && (apart || *length <= kFew)) {
        for (std::uint64_t k = 0; k < *length; ++k)
            body(Element{lower.constant(size, k), k});
        return;
    }
    lower.countUp(lower.constant(size, 0), count, [&](const Val& k) { body(Element{k, {}}); }, sl);
}

}  // namespace kirimasim::front
