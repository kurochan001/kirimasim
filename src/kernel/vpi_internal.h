// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "kirimasim/kernel/format.h"
#include "kirimasim/kernel/sim.h"
#include "kirimasim/kernel/strength_store.h"
#include "kirimasim/kernel/strings.h"
#include "kirimasim/kernel/vpi.h"
#include "kirimasim/kernel/vpi_host.h"
#include <algorithm>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>

/// The full name of an object as the source has it. The storage of variables
/// that share one, in blocks without a name, adds "~2", "~3" to it
/// (SIR_SPEC.md 3.1), which no identifier ends with. The second and later
/// compilation units are "$unit#2", "$unit#3" (7.1), and have one name for an
/// application (IEEE 1800-2023 37.10, detail 5).
inline std::string fullName(std::string_view name) {
    const auto end = name.find_last_not_of("0123456789");
    if (end != std::string_view::npos && end + 1 < name.size() && name[end] == '~')
        name = name.substr(0, end);
    if (!name.starts_with("$unit#")) return std::string(name);
    const auto rest = name.find("::");
    return "$unit" + std::string(rest == std::string_view::npos ? "" : name.substr(rest));
}

namespace kirimasim::kernel {
Context* vpiContext() noexcept;
/// An instance of a module, an interface or a program (37.10).
constexpr bool instanceType(int kind) noexcept {
    return kind == vpiModule || kind == vpiInterface || kind == vpiProgram;
}
constexpr bool primitiveType(int type) noexcept {
    return type == vpiGate || type == vpiSwitch || type == vpiUdp;
}
constexpr bool netType(int kind) noexcept {
    switch (kind) {
        case vpiNet:
        case vpiInterconnectNet:
        case vpiInterconnectArray:
        case vpiBitNet:
        case vpiByteNet:
        case vpiShortIntNet:
        case vpiIntNet:
        case vpiLongIntNet:
        case vpiIntegerNet:
        case vpiTimeNet:
        case vpiRealNet:
        case vpiShortRealNet:
        case vpiEnumNet:
        case vpiStructNet:
        case vpiUnionNet:
        case vpiPackedArrayNet: return true;
        default: return false;
    }
}
/// An interconnect net, and an array of them, packed or not (37.24).
constexpr bool interconnectType(int kind) noexcept {
    return kind == vpiInterconnectNet || kind == vpiInterconnectArray;
}
/// A structure or a union, packed or not.
constexpr bool structured(int kind) noexcept {
    return kind == vpiStructVar || kind == vpiStructNet || kind == vpiUnionVar ||
           kind == vpiUnionNet;
}
/// An object of a net, or of a part of one, that vpi_put_value writes. A port,
/// a terminal or a driver has the binding of its net too, but is none (38.34).
constexpr bool writableNet(int kind) noexcept {
    return netType(kind) || kind == vpiNetBit || kind == vpiBitSelect || kind == vpiPartSelect ||
           kind == vpiIndexedPartSelect;
}
/// A type of variable that a declaration gives (VPI_SPEC.md, "Objects and
/// iteration"); arrays, nets, bits and scopes are not.
constexpr bool variableType(int kind) noexcept {
    switch (kind) {
        case vpiReg:
        case vpiBitVar:
        case vpiByteVar:
        case vpiShortIntVar:
        case vpiIntVar:
        case vpiStringVar:
        case vpiClassVar:
        case vpiVirtualInterfaceVar:
        case vpiChandleVar:
        case vpiLongIntVar:
        case vpiIntegerVar:
        case vpiTimeVar:
        case vpiRealVar:
        case vpiShortRealVar:
        case vpiStructVar:
        case vpiUnionVar:
        case vpiPackedArrayVar:
        case vpiEnumVar: return true;
        default: return false;
    }
}
/// The type of an element of an array: the declared one, else vpiNet or
/// vpiLogicVar.
constexpr int elementType(const VpiObjectInfo& array) noexcept {
    return array.elementKind != 0 ? array.elementKind : array.binding.net ? vpiNet : vpiReg;
}
/// The scopes of the object model.
constexpr bool scopeRow(int type) noexcept {
    return instanceType(type) || type == vpiPackage || type == vpiGenScope || type == vpiBegin ||
           type == vpiNamedBegin || type == vpiFork || type == vpiNamedFork || type == vpiTask ||
           type == vpiFunction || type == vpiFor || type == vpiForeachStmt ||
           type == vpiClockingBlock || type == vpiClassDefn || type == vpiClassTypespec ||
           type == vpiConstrForEach;
}
/// The assertion statements of 37.50 and 37.70.
constexpr bool concurrentType(int type) noexcept {
    return type == vpiAssert || type == vpiAssume || type == vpiCover || type == vpiRestrict;
}
constexpr bool assertionType(int type) noexcept {
    return concurrentType(type) || type == vpiImmediateAssert || type == vpiImmediateAssume ||
           type == vpiImmediateCover;
}
constexpr bool processType(int type) noexcept {
    return type == vpiInitial || type == vpiAlways || type == vpiFinal;
}
/// The statements of 37.60, but for a randsequence.
constexpr bool statementType(int type) noexcept {
    switch (type) {
        case vpiBegin:
        case vpiNamedBegin:
        case vpiFork:
        case vpiNamedFork:
        case vpiIf:
        case vpiIfElse:
        case vpiCase:
        case vpiFor:
        case vpiForeachStmt:
        case vpiWhile:
        case vpiRepeat:
        case vpiDoWhile:
        case vpiForever:
        case vpiWait:
        case vpiWaitFork:
        case vpiOrderedWait:
        case vpiDelayControl:
        case vpiEventControl:
        case vpiEventStmt:
        case vpiAssignment:
        case vpiAssignStmt:
        case vpiDeassign:
        case vpiForce:
        case vpiRelease:
        case vpiDisable:
        case vpiDisableFork:
        case vpiNullStmt:
        case vpiReturnStmt:
        case vpiBreak:
        case vpiContinue:
        case vpiTaskCall:
        case vpiSysTaskCall:
        case vpiMethodTaskCall:
        case vpiFuncCall:
        case vpiSysFuncCall:
        case vpiMethodFuncCall:
        case vpiExpectStmt: return true;
        default: return assertionType(type);
    }
}
struct Vpi::Impl {
    /// Keeps the error of the request at hand from one made on the way.
    class Quiet {
    public:
        explicit Quiet(Impl& host)
            : host_(host), pending_(host.errorPending), text_(host.message), code_(host.code) {}
        ~Quiet() {
            host_.errorPending = pending_;
            host_.message = std::move(text_);
            host_.code = std::move(code_);
        }
        Quiet(const Quiet&) = delete;
        Quiet& operator=(const Quiet&) = delete;

    private:
        Impl& host_;
        bool pending_;
        std::string text_, code_;
    };
    enum class Kind {
        Object,
        Bound,
        Routine,
        Call,
        Argument,
        Iterator,
        InterfaceReference,  ///< The pre-2012 view of an iterated virtual interface.
        Callback,
        Constant,
        Event,
        TimeQueue,
        Model,
        Running  ///< A thread, a frame or an object of a class.
    };
    struct Parameter {
        VpiValue value;
        int constantType;
        bool local;
        std::string text;
    };
    /// A path declaration or a timing check with the handles of its terms,
    /// or one term (P6 M7).
    /// The load points of the bits of an input port (32.4.4), and why a bit
    /// has none, which is without a delay.
    struct Loads {
        std::vector<std::uint32_t> points;
        const char* missing = nullptr;
    };
    struct Timing {
        VpiTimingObject object;
        std::vector<vpiHandle> inputs, outputs, data;
        vpiHandle reference = nullptr;
        VpiTerm term;
        Loads loads;
    };
    /// The number under which the parts of an object of a class are kept,
    /// apart from those of threads and frames.
    static constexpr std::uint64_t ofObject(std::uint64_t token) noexcept {
        return token | std::uint64_t{1} << 63U;
    }
    struct Object {
        Kind kind = Kind::Object;
        VpiObjectInfo info;
        bool live = true;
        bool named = true;
        vpiHandle parent = nullptr;
        std::uint32_t site = 0, argument = 0;
        std::uint32_t selector = 0;  ///< Dimension of a range, or relation of a bound constant.
        std::vector<vpiHandle> items;
        std::size_t cursor = 0;
        std::int64_t constant = 0;
        std::uint32_t row = UINT32_MAX;     ///< Of the object model.
        std::uint32_t member = UINT32_MAX;  ///< The row of its vpiTypespecMember.
        std::uint64_t ticks = 0;
        std::uint64_t thread = 0, frame = 0;     ///< What it is, or is a part of.
        std::uint64_t instance = 0;              ///< The same for an object of a class.
        vpiHandle interfaceReference = nullptr;  ///< Cached for the lifetime of this variable.
        vpiHandle prefix = nullptr;              ///< The class variable that led to a property.
        /// The number of what it ends with, or 0.
        [[nodiscard]] std::uint64_t holder() const noexcept {
            return frame != 0      ? frame
                   : thread != 0   ? thread
                   : instance != 0 ? ofObject(instance)
                                   : 0;
        }
        std::unique_ptr<Parameter> parameter;
        std::unique_ptr<Timing> timing;
    };
    struct Routine {
        vpiHandle handle = nullptr;
        s_vpi_systf_data data{};
        VpiRoutine description;
    };
    struct Site {
        vpiHandle handle = nullptr;
        void* userData = nullptr;
        std::uint32_t routine = 0;
        std::vector<VpiArgument> arguments;
        std::vector<vpiHandle> handles;
        VpiType result;
    };
    struct Invocation {
        std::uint32_t site;
        std::span<const VpiArgument> arguments;
        VpiValue result;
    };
    /// What a value returned through s_vpi_value points to, valid until the
    /// next conversion into the same storage (IEEE 1800-2023 38.15).
    struct ValueStorage {
        std::vector<s_vpi_vecval> vector;
        std::string text;
        s_vpi_time time{};
        std::vector<s_vpi_strengthval> strengths;
    };
    /// A row that computes a value, or a bit of what a continuous assignment
    /// drives.
    struct Computed {
        std::uint32_t row = UINT32_MAX;
        std::optional<std::uint32_t> bit;
    };
    struct Callback {
        vpiHandle handle = nullptr;
        std::uint32_t ordinal = 0;
        s_cb_data data{};
        s_vpi_time time{};
        s_vpi_value value{};
        VpiObjectInfo target;
        VpiValue last;
        std::uint64_t lastHandle = 0;
        std::uint64_t lastSize = 0;
        std::string lastString;
        ValueStorage storage;
        bool live = true, globalTime = false;
        std::uint64_t generation = 1;
        // A vpiStrengthVal value-change callback on a net of the strength
        // network: its watch, the strengths it last reported, and whether a
        // publication changed them since.
        Impl* host = nullptr;
        std::optional<StrengthWatchToken> watch;
        std::vector<StrengthRange> strengths;
        bool strengthDue = false;
        /// Of one assertion (39.4.2), with the row of its object.
        struct Assertion {
            vpi_assertion_callback_func* routine = nullptr;
            std::uint32_t row = UINT32_MAX;
        };
        std::optional<Assertion> assertion;
        bool onStatements = false;
        std::vector<std::uint32_t> statements;  ///< Their rows.
        bool onRunning = false;
        std::uint64_t running = 0;        ///< The one thread, frame or object, or 0 for all.
        std::uint32_t type = UINT32_MAX;  ///< The row of the class of the objects.
        std::uint64_t cell = 0;           ///< Of the property whose changes it hears of.
        /// Of an array, of which each element that changes is told (38.36.1):
        /// the range on the right of its declaration, and how many elements.
        std::optional<std::pair<std::int64_t, std::int64_t>> range;
        std::uint64_t elements = 1;
        /// The last values of the elements of an array of nets: the resolution
        /// of a net tells of each of its bits.
        std::vector<W4> told;
        /// Of an expression: what computes it, its handle, and the parts of
        /// the design that it reads.
        std::optional<Computed> expression;
        std::vector<SlotPart> parts;
        /// Of an element of a container: what the way to it goes through.
        std::vector<HeapRoot> path;
    };
    struct Pending {
        VpiObjectInfo target;
        VpiValue value;
        std::uint64_t due = 0;  ///< the time the write is for
        Strings::Pin text{};    ///< Of the value of a string.
        bool live = true;
        std::uint64_t generation = 1;
    };
    Context& context;
    std::vector<std::pair<void*, void (*)(void*)>> libraries;
    std::vector<std::unique_ptr<Object>> objects;
    /// Where each object is in objects, by the handle the application gives
    /// back, so that a routine's cost does not grow with the handles made
    /// before it. An object that goes before the end of the run leaves its
    /// place to another, but its handle is never used again.
    // kirimasim: unordered-ok looked up by handle, never iterated
    std::unordered_map<vpiHandle, std::uint32_t> handles;
    std::vector<std::uint32_t> freePlaces;
    std::uintptr_t passing = 1;  ///< The last handle of such an object.
    /// The first variable or bound object of each name, and the first named
    /// one, for the lookups by name. Such objects are never released.
    // kirimasim: unordered-ok looked up by name, never iterated
    std::unordered_map<std::string, std::uint32_t> firstOfName, firstNamed;
    /// The objects of the design, in the order they were made.
    std::vector<std::uint32_t> designObjects;
    /// The object model, the handles made of its rows, and the row of each
    /// declared object.
    ModelSource modelSource = nullptr;  ///< Until the rows are here.
    ModelEffect modelEffect = nullptr;
    ModelInstance modelInstance = nullptr;
    ModelWatch modelWatch = nullptr;
    void* modelOwner = nullptr;
    std::vector<VpiModelObject> model;
    std::vector<std::string> modelFiles;
    std::vector<vpiHandle> modelHandles;
    std::vector<std::uint32_t> modelSites;  ///< The row of each call site.
    /// The automatic variables of each scope with a name, of which reflection
    /// knows nothing, as they have no storage of their own.
    std::map<std::uint32_t, std::vector<std::uint32_t>> modelAutomatics;
    std::vector<std::uint32_t> modelOwners;  ///< The row that holds each row, once asked.
    // kirimasim: unordered-ok looked up by name, never iterated
    std::unordered_map<std::string, std::uint32_t> modelNames;
    const VpiModelObject* modelOf(const Object&);
    vpiHandle modelMake(std::uint32_t row);
    vpiHandle modelHandle(std::uint32_t row);
    vpiHandle modelNamed(std::string_view path);
    /// The object that a full name stands for, NULL without one.
    vpiHandle handleOf(std::string path);
    std::vector<vpiHandle> modelTargets(const VpiModelObject&, vpiHandle self, PLI_INT32 relation);
    /// 37.11: an instance has arrows both to the arrays of instances that it
    /// holds and to the one that it is an element of; which one `target` is.
    std::optional<bool> holdsArray(const VpiModelObject& source, vpiHandle target);
    /// The object at the end of an arrow, NULL for none, or nothing when the
    /// object has no such arrow; the same for many objects.
    std::optional<vpiHandle> modelRelation(vpiHandle, PLI_INT32 relation);
    std::optional<std::vector<vpiHandle>> modelItems(vpiHandle, PLI_INT32 relation);
    /// What a select reads and writes now, or nothing for another object.
    /// The object that a select is now. Only a value may be asked for of one
    /// whose index has side effects (37.3.5).
    std::optional<VpiObjectInfo> modelSelect(vpiHandle, bool effects = false);
    vpiHandle selectedNow(vpiHandle, bool effects);
    VpiValue indexNow(vpiHandle, bool effects);
    /// Whether an object is in a scope that its full name does not show.
    void modelLoad();
    bool modelHidden(const VpiModelObject&) const;
    /// The process that holds a statement.
    vpiHandle modelProcess(const VpiModelObject&);
    vpiHandle modelElement(vpiHandle array, std::span<const PLI_INT32> indices);
    static bool simple(int kind) noexcept;
    std::optional<PLI_INT32> modelNumber(const Object&, PLI_INT32 property);
    std::optional<std::string> modelText(const Object&, PLI_INT32 property);
    /// One of the like objects that a row stands for, such as a bit.
    vpiHandle modelCopy(std::uint32_t row, vpiHandle owner, std::uint32_t position);
    // Structures, unions and packed arrays (vpi_aggregate.cpp).
    /// A row of the table of a primitive, as text or as the characters of its
    /// symbols (37.36, 38.15).
    bool tableEntryValue(const Object&, s_vpi_value&);
    /// The row of the typespec of an object, UINT32_MAX without one.
    std::uint32_t typeOf(vpiHandle);
    /// That of the type without its leftmost dimension.
    std::uint32_t elementOf(vpiHandle);
    /// Whether an element of a packed array, by the row of the array's type, is
    /// signed: its type is, and is not only a part of a signed vector (7.4.1).
    bool signedElement(std::uint32_t array) const;
    /// The ranges or the members of a typespec, in order.
    std::vector<std::uint32_t> typeParts(std::uint32_t type, int kind) const;
    std::pair<std::int64_t, std::int64_t> bounds(std::uint32_t range) const;
    /// What an object is a member as, UINT32_MAX for any other object.
    std::uint32_t typespecMember(const Object&);
    bool fourState(std::uint32_t type) const;
    /// The kind and the bounds of a packed part, whose width is known.
    void shape(VpiObjectInfo&, std::uint32_t type);
    std::uint32_t innermost(std::uint32_t type) const;
    bool separate(std::uint32_t type) const;
    /// What a part of an object has as its parent: an argument is that of this
    /// call only, so its parts follow its storage.
    vpiHandle lasting(vpiHandle);
    vpiHandle packedMember(vpiHandle whole, std::uint32_t field);
    vpiHandle partOf(vpiHandle whole, std::int64_t left, std::int64_t right);
    vpiHandle storedMember(vpiHandle whole, std::size_t position, std::uint32_t field);
    /// The members, or the one of a name; nothing for what can have none.
    std::optional<std::vector<vpiHandle>> members(vpiHandle, std::string_view only = {});
    std::optional<std::vector<vpiHandle>> elements(vpiHandle);
    std::vector<vpiHandle> ranges(vpiHandle);
    std::optional<PLI_INT32> aggregateNumber(vpiHandle, PLI_INT32 property);
    /// Where a net or a variable, or a part of one, meets an assignment, a
    /// primitive or a port (VPI_SPEC.md, "Connections").
    struct Use {
        enum class Side : std::uint8_t { Written, Read, Terminal, Above, Below };
        std::uint32_t root = 0;        ///< The row of the whole declared object.
        std::uint32_t owner = 0;       ///< The row of what it meets.
        std::uint32_t expression = 0;  ///< The row of the part.
        Side side = Side::Read;
        bool drives = false, loads = false;
        /// The part is these bits of the owner's side, from the LSB; without
        /// it, the part is somewhere in an expression.
        bool exact = false;
        std::uint32_t offset = 0, width = 0;
    };
    std::vector<Use> uses;  ///< By root, once asked.
    /// An expression of a statement, an assignment, a terminal or a port that
    /// names an object or a part of one (37.58).
    struct Named {
        std::uint32_t root = 0, expression = 0, owner = 0;
    };
    std::vector<Named> named;  ///< By root, once asked.
    bool namedKnown = false;
    void namedLoad();
    /// Whether a row of this type is a part of an expression.
    static bool inExpression(int type) noexcept;
    bool usesKnown = false;
    struct Place;
    struct Connections;
    void useLoad();
    /// The row of what a ref port or a part of one stands for (37.15), and
    /// any other row itself.
    std::uint32_t actualRow(std::uint32_t row) const;
    /// The object whose value, shape and elements a handle has: what a
    /// reference stands for, and any other object itself.
    vpiHandle referred(vpiHandle handle);
    std::optional<std::vector<vpiHandle>> referenceUses(std::uint32_t row, PLI_INT32 relation);
    Place placeOf(std::uint32_t row);
    bool useParts(std::uint32_t row, std::vector<Use>& parts, std::uint32_t& offset,
                  std::vector<std::uint32_t>* others = nullptr);
    std::uint32_t portWidth(std::uint32_t row);
    vpiHandle moduleOf(std::uint32_t row);
    std::optional<std::vector<vpiHandle>> connections(vpiHandle, PLI_INT32 relation);
    std::vector<vpiHandle> timingTerms(vpiHandle, const VpiObjectInfo&, PLI_INT32 relation);
    /// The path from an output port, or a bit of one, to an input port that
    /// it reaches through nothing but ports (37.37, 38.22).
    struct PortBits {
        std::uint32_t row = UINT32_MAX, first = 0, width = 0;
    };
    VpiExpressions expressions;
    struct Evaluated {
        VpiValue value;
        std::string text;  ///< Of a string.
    };
    std::optional<Computed> computed(vpiHandle);
    /// The value now of an expression among the rows (vpi_expression.cpp).
    std::optional<Evaluated> evaluate(const Computed&);
    /// The parts of the design whose changes can change the value.
    bool watched(std::uint32_t row, std::vector<SlotPart>& parts);
    bool watchExpression(Callback&, const Computed&);
    static bool reads(const Callback&, SlotId) noexcept;
    void expressionChanged(Callback&, SlotId, std::uint32_t element);
    std::map<std::array<std::uint32_t, 5>, vpiHandle> pathHandles;
    std::optional<PortBits> portBits(vpiHandle);
    bool reaches(const PortBits& from, const PortBits& to);
    vpiHandle pathBetween(vpiHandle from, vpiHandle to);
    /// The loads at a port of what `from` publishes, or of every source.
    void findLoads(Loads& made, const PortBits& to, const PortBits* from);
    // Delays (vpi_delay.cpp).
    VpiDelays delaySource;
    // Coverage (vpi_coverage.cpp).
    VpiCoverage coverageSource;
    struct Covered;
    /// What an object holds for coverage, or nothing for one that holds nothing.
    std::optional<Covered> coveredBy(vpiHandle);
    void coveredStatements(std::uint32_t row, Covered&);
    void coveredRow(std::uint32_t row, Covered&);
    /// The scope of the coverage functions that an instance is.
    std::optional<std::uint32_t> coverageScope(vpiHandle);
    /// A property of 40.5.2, or nothing for another one.
    std::optional<PLI_INT32> coverageNumber(vpiHandle, PLI_INT32 property);
    /// What vpi_control returns, or nothing for an operation of something else.
    std::optional<PLI_INT32> controlCoverage(PLI_INT32 operation, va_list& args);
    std::map<std::array<std::uint32_t, 3>, std::optional<Loads>> portLoads;
    /// A value for each of min:typ:max; those of a limit have a sign.
    using DelayMembers = std::array<std::uint64_t, 3>;
    /// What holds the delays in use: rows of module paths, tables of
    /// primitives, timing checks, or nothing but the source.
    enum class DelayTable : std::uint8_t { Path, Gate, Check, Source };
    struct DelayTimes {
        DelayMembers delay{}, reject{}, error{};
        bool operator==(const DelayTimes&) const = default;
    };
    /// The three that an application gave to a row, while it was written so
    /// often: what else writes the row knows one value.
    struct KeptDelays {
        std::uint64_t writes = 0;
        std::vector<DelayTimes> times;  ///< Of each transition.
    };
    std::map<std::pair<DelayTable, std::uint32_t>, KeptDelays> keptDelays;
    struct DelaySubject {
        DelayTable table = DelayTable::Source;
        std::vector<std::uint32_t> rows;          ///< Of the table.
        std::vector<std::uint32_t> points;        ///< The load points of the rows.
        bool alike = false;                       ///< One row speaks for all.
        std::vector<DelayMembers> given, limits;  ///< By the source.
        unsigned counts = 0;                      ///< A bit for each number of delays.
        const char* wrongCount = nullptr;
        const char* noPulses = nullptr;  ///< Why it has no pulse limits.
        const char* refused = nullptr;   ///< Why it has no delays now.
        const char* fixed = nullptr;     ///< Why nothing can write them.
        int unit = -9;
    };
    std::optional<DelaySubject> delaySubject(vpiHandle);
    /// The delays of an assignment and the like now, in the unit of its scope.
    std::vector<double> writtenDelays(vpiHandle);
    std::uint64_t delayWrites(DelayTable, std::uint32_t row) const;
    /// Those of one transition now, nothing past the largest time.
    std::optional<DelayTimes> delayTimes(const DelaySubject&, std::uint32_t row,
                                         unsigned transition);
    bool delayForm(const DelaySubject&, p_vpi_delay request);
    std::optional<std::uint64_t> delayGiven(const DelaySubject&, const s_vpi_time&, int type);
    void getDelays(vpiHandle, p_vpi_delay);
    void putDelays(vpiHandle, p_vpi_delay);
    void writeDelays(const DelaySubject&, std::span<const DelayMembers> all,
                     std::span<const DelayMembers> reject, std::span<const DelayMembers> error,
                     bool three);
    /// These give the reason when nothing is written.
    const char* writePathDelays(std::span<const std::uint32_t> rows,
                                std::span<const std::uint32_t> points,
                                std::span<const DelayMembers> all,
                                std::span<const DelayMembers> reject,
                                std::span<const DelayMembers> error);
    const char* writeGateDelays(std::uint32_t gate, std::span<const DelayMembers> all);
    const char* writeLimits(std::uint32_t check, std::span<const DelayMembers> all);
    /// The connection above or below one bit of a port.
    vpiHandle portBitConnection(vpiHandle bit, PLI_INT32 relation);
    vpiHandle portBit(vpiHandle port, std::span<const PLI_INT32> indices);
    /// The value of a property that a net or a port has without a row or
    /// a number of its own.
    std::optional<PLI_INT32> modelUsual(vpiHandle, PLI_INT32 property);
    bool nettypePart(vpiHandle part, const Object& net);
    // Interconnect nets (vpi_interconnect.cpp).
    struct InterconnectNet {
        std::vector<VpiNetPlace> places;
        vpiHandle declaration = nullptr;
    };
    std::vector<InterconnectNet> interconnects;
    std::vector<VpiNetPlace> placesOf(const VpiInterconnect&) const;
    /// The type of an element without packed dimensions, UINT32_MAX for one
    /// that is connected to nothing.
    std::uint32_t connectedType(const VpiInterconnect&);
    /// A net without dimensions has those of the unpacked array it is
    /// connected to, or is made of members as the structure is.
    void connectedShape(vpiHandle, VpiObjectInfo&);
    /// What an element that was selected is, and the storage of its bits.
    void connect(VpiObjectInfo& part, vpiHandle whole);
    void connectStorage(VpiObjectInfo&) const;
    std::optional<vpiHandle> interconnectTypespec(const Object&);
    std::optional<std::vector<vpiHandle>> interconnectElements(vpiHandle);
    /// 37.16, detail 20: the declared net with a type that the nets are one
    /// with, by storage: the slot, the element, the bit, the width and the
    /// number of elements.
    std::map<std::uint32_t, std::vector<std::uint32_t>> simulatedNets;
    void prepareSimulatedNets();
    const VpiObjectInfo* storageIn(const VpiObjectInfo& declared, SlotId slot);
    vpiHandle partAt(vpiHandle whole, vpiHandle net);
    vpiHandle simulated(vpiHandle net);
    std::vector<vpiHandle> parts(vpiHandle whole);
    /// Two handles of one part of one net.
    bool sameNet(vpiHandle, vpiHandle);
    /// The kind of an object, for an interconnect net that of what it is
    /// connected to.
    int typedKind(vpiHandle);
    vpiHandle heldInterface(vpiHandle);
    vpiHandle modelClass(vpiHandle, const VpiModelObject&, PLI_INT32 relation);
    std::vector<vpiHandle> modelAll(PLI_INT32 type);
    /// For identity and relations, a ref port passed to a system task is
    /// the reference in the design. Its value still uses the call's binding.
    vpiHandle writtenReference(vpiHandle handle, bool comparing = false);
    /// Whether a row is the object that it reads, at one place that names it,
    /// and the handle of the object itself.
    bool occurrence(std::uint32_t row) const;
    vpiHandle modelWhole(vpiHandle handle);
    /// The assertions of the design or of a scope (37.12, 37.49), or nothing
    /// from another object.
    std::optional<std::vector<vpiHandle>> modelAssertions(vpiHandle reference, bool concurrent);
    std::vector<std::uint32_t> modelAssertionRows;
    bool modelAssertionsKnown = false;
    // The callbacks on statements (vpi_statement.cpp).
    /// By row, the callbacks before or after a statement, in order.
    std::map<std::pair<std::uint32_t, bool>, std::vector<std::uint32_t>> statementCallbacks;
    /// A reason of 38.36.1 that is about statements: cbValueChange is about one
    /// when its object is an event statement.
    bool aboutStatement(const s_cb_data& data);
    vpiHandle registerStatement(const s_cb_data& data);
    std::optional<std::vector<std::uint32_t>> statementsOf(const s_cb_data& data);
    bool statementIn(std::uint32_t row, std::uint32_t whole);
    std::vector<vpiHandle> leftSide(std::uint32_t statement);
    std::pair<VpiObjectInfo, VpiValue> leftValue(std::uint32_t statement);
    void removeStatement(std::uint32_t callback);
    /// The row whose arrow leads to a statement, for a statement that has one.
    std::uint32_t holderOf(std::uint32_t row);
    // The threads and their frames (vpi_running.cpp).
    VpiThreads running;
    bool runningWanted = false, runningWatched = false;
    /// The handles of a thread, a frame or an object, with UINT32_MAX, and of
    /// its variables, by their rows and the variable that led to them.
    std::map<std::tuple<std::uint64_t, std::uint32_t, std::uintptr_t>, vpiHandle> runningHandles;
    /// All that goes with a thread, a frame or an object.
    std::map<std::uint64_t, std::vector<vpiHandle>> runningParts;
    std::map<int, std::vector<std::uint32_t>> runningCallbacks;  ///< By reason, in order.
    bool aboutRunning(const s_cb_data& data);
    void watchRunning();
    vpiHandle runningHandle(std::uint64_t thread, std::uint64_t frame);
    std::vector<vpiHandle> threadHandles(const std::vector<std::uint64_t>& threads);
    vpiHandle runningVariable(std::uint64_t thread, std::uint64_t frame, std::uint32_t row);
    /// A variable with the declaration of a row and the storage of a view.
    vpiHandle storedVariable(std::uint32_t row, const VpiVariableView& view, Object made);
    void releaseRunning(std::uint64_t id);
    /// Calls the callbacks for a reason on this thread, frame or object.
    void tellRunning(int reason, std::uint64_t id, vpiHandle object, std::uint32_t type);
    /// Nothing more happens to it.
    void endRunning(std::uint64_t id, std::initializer_list<int> reasons);
    vpiHandle registerRunning(const s_cb_data& data);
    std::optional<vpiHandle> runningRelation(vpiHandle, PLI_INT32 relation);
    std::optional<std::vector<vpiHandle>> runningItems(vpiHandle, PLI_INT32 relation);
    std::optional<PLI_INT32> runningNumber(const Object&, PLI_INT32 property);
    // The objects of classes (vpi_class.cpp).
    VpiClasses classes;
    bool objectsWatched = false;
    std::vector<std::uint64_t> unused;  ///< Those to tell of before they go.
    std::set<std::uint64_t> told;       ///< Those told of, which the next collection takes.
    std::vector<std::uint32_t> propertyCallbacks;  ///< On the values of properties.
    void watchObjects();
    /// The token in a class variable, 0 for null.
    std::optional<std::uint64_t> heldObject(vpiHandle variable);
    std::optional<std::int64_t> objectIdentity(vpiHandle);
    vpiHandle classObject(std::uint64_t token);
    /// The rows of a class and of those that it extends, the first of them first.
    std::vector<std::uint32_t> classChain(std::uint32_t type);
    /// A property or a constraint of an object, or the row itself for what the
    /// class has once.
    vpiHandle objectMember(std::uint64_t token, std::uint32_t row, vpiHandle prefix);
    /// The member that a name behind a class variable stands for.
    vpiHandle memberNamed(vpiHandle variable, std::string_view name);
    /// The name of the declaration that an object is, or is a part of.
    std::string declaredName(std::string name) const;
    /// The class variable, the virtual interface or the clocking block before the
    /// name of an object in the source (37.61).
    vpiHandle prefixOf(vpiHandle);
    /// The variable that an expression of members stands for now, or null. There
    /// is no answer for one with an index that a run gives.
    std::optional<vpiHandle> standsFor(vpiHandle expression);
    std::optional<PLI_INT32> prefixedNumber(vpiHandle, PLI_INT32 property);
    /// How the source writes a variable, a net or a part of one in its scope.
    std::string expressionText(vpiHandle);
    std::optional<std::vector<vpiHandle>> objectItems(std::uint64_t token, PLI_INT32 relation);
    /// What a mailbox holds, each by its place in the queue (37.33, detail 4).
    std::vector<vpiHandle> messages(std::uint64_t token, std::uint32_t type);
    /// Whether the object is a message. The source does not name the queue that
    /// has it, so nothing is said of that queue or of the place in it.
    bool isMessage(const Object&);
    /// A message or a part of one.
    bool nameless(const Object&);
    std::optional<PLI_INT32> objectNumber(const Object&, PLI_INT32 property);
    vpiHandle registerObject(const s_cb_data& data, const Object& object);
    vpiHandle addRunning(const s_cb_data& data, std::uint64_t id, std::uint32_t type);
    bool heardUnused(std::uint64_t token);
    // The callbacks and controls of assertions (vpi_assertion.cpp).
    /// By site, the callbacks on the assertion that it is, in order.
    std::vector<std::vector<std::uint32_t>> assertionCallbacks;
    std::uint32_t tellingAssertion = 0;
    /// The assertion system tells that it is initialized; it has told so; it
    /// was turned off; it has ended.
    bool assertionsReady = false, assertionsBegun = false, assertionsOff = false,
         assertionsEnded = false;
    static bool assertionSystemReason(PLI_INT32 reason) noexcept;
    static void tellAssertion(void* host, const AssertionEvent&);
    void assertionEvent(const AssertionEvent&);
    void assertionCallback(const AssertionEvent&, PLI_INT32 reason);
    void watchAssertion(std::uint32_t site);
    void startAssertions();
    void finishAssertions();
    void endAssertions();
    /// Of these assertions, the callbacks on steps or, at the end, all.
    void dropAssertionCallbacks(std::span<const std::uint32_t> sites, bool all);
    std::vector<std::uint32_t> assertionSites(vpiHandle scope);
    vpiHandle registerAssertion(vpiHandle, PLI_INT32 reason, vpi_assertion_callback_func*,
                                PLI_BYTE8* userData);
    /// What vpi_control returns, or nothing for an operation of something else.
    std::optional<PLI_INT32> controlAssertion(PLI_INT32 operation, va_list& args);
    /// A statement, whose name is its label if it has one.
    bool unlabelled(const Object&) const;
    std::deque<Routine> routines;
    std::vector<Site> sites;
    std::vector<Invocation*> stack;
    std::vector<std::unique_ptr<Callback>> callbacks;
    std::vector<vpiHandle> timingChecks;
    vpiHandle activeTimeFormat = nullptr;
    vpiHandle interactiveScope = nullptr;
    std::optional<TimeFormat> timeFormatSnapshot;
    bool timeFormatArguments = false;
    vpiHandle timeFormatHandle();
    std::vector<int> observedSignals;
    bool observeSignal(int number);
    void releaseSignal(int number) noexcept;
    void pollSignals();
    void clearSignals() noexcept;
    void action(int reason, vpiHandle object = nullptr);
    void notifyError(int reason, std::string_view text, std::string_view file = {},
                     std::uint32_t line = 0);
    unsigned apiDepth = 0;
    bool notifyingError = false;
    int errorState = 0;
    std::string errorFile;
    std::uint32_t errorLine = 0;
    s_vpi_time queryTime{};
    s_vpi_value queryValue{};
    /// The value-change callbacks not removed, in the order they were
    /// registered. One removed while they are being told of a change leaves
    /// the list when the telling ends.
    std::vector<std::uint32_t> valueChanges;
    std::vector<std::uint32_t> sizeChanges;
    std::vector<std::uint32_t> elementCallbacks;  ///< On the values of elements of containers.
    std::vector<std::uint32_t> eventCallbacks;    ///< On named events and arrays of them.
    struct StringChange {
        SlotBits slot;
        std::string oldValue;
    };
    std::vector<StringChange> changingStrings;
    std::uint32_t notifying = 0;
    bool valueChangesStale = false;
    /// A callback removed while the list is walked leaves it afterwards; one
    /// registered meanwhile hears of the next change.
    struct Telling {
        Impl& host;
        explicit Telling(Impl& h) : host(h) { ++host.notifying; }
        Telling(const Telling&) = delete;
        Telling& operator=(const Telling&) = delete;
        ~Telling() {
            if (--host.notifying != 0 || !host.valueChangesStale) return;
            host.valueChangesStale = false;
            for (auto& ids : {std::ref(host.valueChanges), std::ref(host.elementCallbacks),
                              std::ref(host.eventCallbacks)})
                std::erase_if(ids.get(),
                              [&](std::uint32_t id) { return !host.callbacks[id]->live; });
        }
    };
    std::vector<std::uint32_t> nextTimeCallbacks;
    std::vector<Pending> pending;
    /// The pending writes that may still be live, in the order they were
    /// made; one done or canceled leaves at the next scheduled write.
    std::vector<std::uint32_t> waiting;
    VpiEdition defaultEdition = VpiEdition::SV;
    std::vector<std::string> argv;
    std::vector<char*> argvPointers;
    std::string version, message, code, scratch, registrationMessage;
    std::string channelName;
    bool errorPending = false, resourceFailure = false;
    /// The nets of which the warning for a net that is one with the net before
    /// its port has been given (VpiObjectInfo::throughPort).
    std::set<std::uint32_t> shownBefore;
    ValueStorage values;
    // Kept apart from scalar query results and callback conversion buffers.
    struct ArrayStorage {
        std::vector<PLI_INT16> shorts;
        std::vector<PLI_INT32> integers;
        std::vector<PLI_INT64> longs;
        std::vector<PLI_BYTE8> bytes;
        std::vector<s_vpi_vecval> vectors;
        std::vector<s_vpi_time> times;
        std::vector<double> reals;
        std::vector<float> floats;
    } arrayValues;
    std::vector<std::uint32_t> strengthDue;
    bool observing = true;
    int precision = -9;
    bool compileEnded = false, runtime = false, finished = false, stoppedCall = false;
    std::uint64_t controlSerial = 0;
    int startCallbacks = 0;  ///< cbAtStartOfSimTime callbacks running now
    explicit Impl(Context& c) : context(c) {}
    ~Impl();
    void fail(std::string text, std::string id = "VPI-INVALID");
    void runtimeFailure(std::string text, const VpiObjectInfo* site = nullptr);
    void registrationError(std::string);
    vpiHandle add(Object);
    void release(vpiHandle);
    Object* get(vpiHandle);
    VpiObjectInfo info(vpiHandle);
    VpiObjectInfo described(vpiHandle);
    const VpiArgument* argument(const Object&, bool activeOnly = false);
    std::optional<VpiObjectInfo> argumentElement(Object&);
    vpiHandle argumentObject(vpiHandle);
    void nameSelect(VpiObjectInfo& argument, const VpiModelObject& written);
    static void nameReference(VpiObjectInfo& argument, const VpiModelObject& written);
    static bool contains(const SlotLayout& layout, SlotBits at, std::uint32_t width) noexcept;
    std::optional<std::uint64_t> handleWord(const VpiObjectInfo&);
    std::optional<std::uint64_t> rootWord(const VpiObjectInfo&);
    // Elements of containers (vpi_container.cpp).
    /// A dynamic array, a queue or an associative array that has elements to go to.
    static bool container(const VpiObjectInfo& info) noexcept {
        return info.kind == vpiArrayVar && info.dimensions.empty() && !info.elements.empty();
    }
    /// The cell of an element, and where its words begin after those of the index.
    struct Element {
        HeapLayoutId layout;
        CellToken cell;
        std::size_t first = 0;
    };
    std::optional<std::int64_t> placeOf(HeapTypeId, ContainerToken, const VpiStep&);
    /// Nothing without the element. The path gets what the way goes through.
    std::optional<Element> element(const VpiObjectInfo&, std::vector<HeapRoot>* path = nullptr);
    std::optional<std::vector<W4>> elementWords(const VpiObjectInfo&);
    bool writeElement(const VpiObjectInfo&, const VpiValue&, int flag);
    void descend(VpiObjectInfo&, VpiStep, std::uint32_t type);
    vpiHandle containerElement(vpiHandle whole, VpiStep);
    /// Whether a container has the element now.
    bool holds(const VpiObjectInfo&, const VpiStep&);
    /// The step to the element that an index of the source selects now.
    std::optional<VpiStep> stepNow(const VpiElements&, vpiHandle index, bool effects);
    std::optional<std::string> textNow(vpiHandle);
    vpiHandle elementAt(vpiHandle whole, std::int64_t index);
    /// By an index as a name has it, a number or a string in quotes.
    vpiHandle elementNamed(vpiHandle whole, std::string_view index);
    std::vector<vpiHandle> containerElements(vpiHandle whole);
    vpiHandle keyConstant(const VpiKey&);
    void watchElement(Callback&);
    /// Notes what the way to the target of a callback goes through; whether
    /// the target is there.
    bool watchWay(Callback&);
    /// The target is a property of an object, or a part of one, and the
    /// callback goes with that object (38.36.1).
    bool watchProperty(Callback&, std::uint64_t object);
    bool watchEvent(Callback&, vpiHandle event);
    /// Whether a value callback on an element is possible; it is then watched.
    bool monitorElement(Callback&);
    void elementChanged(Callback&);
    /// The value of an argument that is a string without storage of its own.
    std::optional<std::string> argumentText(const VpiArgument&);
    std::optional<std::uint64_t> containerSize(const VpiObjectInfo&);
    void sizeChanged(Callback&);
    VpiValue read(vpiHandle);
    VpiValue read(const VpiObjectInfo&);
    VpiValue slotValue(const VpiObjectInfo&, const std::uint64_t* words);
    static void present(const VpiType& type, VpiValue& out);
    bool transferArray(vpiHandle, p_vpi_arrayvalue, const PLI_INT32* indices, PLI_UINT32 count,
                       bool writing);
    bool write(const VpiObjectInfo&, const VpiValue&, int flag);
    /// Whether the bits are all of an element of a slot.
    bool wholeElement(const SlotBits&) const;
    bool writesNet(const VpiObjectInfo&) const;
    const char* unforceable(const VpiObjectInfo&);
    void writeConcatenation(vpiHandle, p_vpi_value, PLI_INT32 mode);
    bool writeQuietly(const VpiObjectInfo&, const VpiValue&);
    bool convert(p_vpi_value, const VpiValue&, ValueStorage&, const VpiObjectInfo&);
    void strengths(const VpiObjectInfo&, const VpiValue&, std::vector<StrengthRange>&);
    /// Tells a strength callback of a new value if the strengths are others.
    void tellStrengths(Callback&, VpiValue);
    static void strengthNotice(void* frame, SlotBits, std::span<const StrengthRange>,
                               std::span<const StrengthRange>) noexcept;
    std::optional<VpiValue> decode(p_vpi_value, VpiType);
    bool timeFormat(p_vpi_time);
    std::optional<std::uint64_t> delay(p_vpi_time, int unit);
    std::optional<std::uint64_t> callbackDelay(int reason, p_vpi_time, int unit);
    static std::optional<Region> callbackRegion(int reason) noexcept;
    void invoke(Callback&, vpiHandle object = nullptr, char* unresolved = nullptr);
};
/// The first slot of a variable. A structure in containers is known by its last.
inline std::uint32_t firstSlot(const VpiObjectInfo& info) noexcept {
    const auto slot = info.binding.slot.slot.index();
    return info.managed && info.structure ? slot + 1 - info.structure->slots : slot;
}
/// The bits of a shortreal variable for a value, which VPI has as a double.
inline std::uint64_t binary32(std::uint64_t number) {
    return std::bit_cast<std::uint32_t>(static_cast<float>(std::bit_cast<double>(number)));
}
/// The first row that an arrow of a row leads to, or UINT32_MAX.
inline std::uint32_t linked(const VpiModelObject& row, int relation) {
    const auto found = std::ranges::find(row.links, relation, &VpiModelLink::relation);
    return found == row.links.end() ? UINT32_MAX : found->rows.front();
}
}  // namespace kirimasim::kernel
