// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/kernel/managed_event.h"
#include "kirimasim/kernel/store.h"
#include "kirimasim/kernel/strength.h"
#include "kirimasim/kernel/vpi_host.h"
#include "kirimasim/kernel/w4.h"
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace kirimasim::kernel {
class Context;
struct TimeFormat;
struct SlotPart;
enum class Region : std::uint8_t;

struct HeapRoot;
struct VpiType {
    std::uint32_t width = 0;
    bool four = false, signedValue = false, real = false;
    bool text = false;  ///< A string: the value is its handle, and the width 0.
    friend bool operator==(VpiType, VpiType) = default;
};
struct VpiValue {
    VpiType type;
    std::vector<W4> words;
    /// Of a scalar that an application writes with a strength (38.34).
    std::optional<StrengthRange> strength{};
};
/// Captured access capability behind opaque public handles; no SIR/slang type.
struct VpiBinding {
    SlotBits slot;
    bool isSlot = false, writable = false, net = false;
    std::uint32_t rootWidth = 0;
    void* owner = nullptr;
    std::uint64_t first = 0, second = 0;
    bool (*read)(const VpiBinding&, std::span<W4>) = nullptr;
    bool (*write)(const VpiBinding&, std::span<const W4>) = nullptr;
    bool netWritable = false;      ///< A net, or a part or an element of one, that VPI may write.
    bool atomic = false;           ///< A net of a user-defined nettype, written only whole (6.6.7).
    std::uint64_t generation = 0;  ///< Owner-checked activation generation for transient views.
    /// Compare live activation locations without evaluating an argument or reading the value.
    bool (*sameActivation)(const VpiBinding&, const VpiBinding&) = nullptr;
};
struct VpiDeclaration {
    std::int64_t left = 0, right = 0;
    bool scalar = false, integer = false;
    int kind = 0;  ///< VPI type of the declared variable; 0 derives it from `integer`.
};
/// What a dynamic array, a queue or an associative array holds (IEEE 1800-2023
/// 37.17). A declaration has one for each of these arrays, outermost first.
struct VpiElements {
    VpiType type;  ///< Of one element, or of one in the row that an element is.
    int kind = 0;  ///< The VPI type of elements that are no numbers.
    /// The dimensions of a fixed array that each element is.
    std::vector<std::pair<std::int64_t, std::int64_t>> dimensions;
    bool associative = false;
    /// The type of the index, nothing for one that VPI has no value of.
    std::optional<VpiType> key;
};
struct VpiArgument {
    VpiValue value;
    VpiBinding binding;
    std::string name;
    bool available = true;
    std::optional<VpiDeclaration> declaration;
    int kind = 0, constantType = 0;
    int operation = 0;  ///< The operator of one left out of the call, vpiNullOp.
    // Only the current call owns this evaluation context. It is neither
    // a writable binding nor a capability for a callback to retain.
    void* context = nullptr;
    std::uint32_t evaluator = 0;
    bool (*evaluate)(void*, std::uint32_t, std::span<W4>) = nullptr;
    /// The argument is the object of that name, a scope or a declaration
    /// without one value.
    bool reflected = false;
    /// It is a variable, also without a name or a binding.
    bool variable = false;
    /// What a dynamic array, a queue or an associative array holds, whose
    /// handle the binding reads.
    std::vector<VpiElements> elements;
};
/// What the interpreter knows of a frame (IEEE 1800-2023 37.43), by the rows
/// of the object model, UINT32_MAX without one.
struct VpiFrameView {
    std::uint32_t scope = UINT32_MAX;      ///< Its procedure, routine or block.
    std::uint32_t origin = UINT32_MAX;     ///< The call, block or scope that activated it.
    std::uint32_t statement = UINT32_MAX;  ///< Its active statement.
    bool known = true;                     ///< Whether that is known here.
    std::vector<std::uint32_t> automatics;
};
/// And of a thread (37.44). Threads and frames have numbers that are never
/// used again, and are not 0.
struct VpiThreadView {
    std::uint64_t parent = 0;
    std::uint32_t origin = UINT32_MAX;  ///< Its outermost statement.
    bool active = false;
    bool known = true;                  ///< Whether its frames are known here.
    std::vector<std::uint64_t> frames;  ///< The outermost first.
};
/// The index of an element of an associative array.
struct VpiKey {
    VpiType type;
    std::vector<W4> words;
    std::string text;
};
/// An element of such an array, on the way from a variable to a part of it:
/// the place, or the index of an associative array.
struct VpiStep {
    std::int64_t place = 0;
    std::optional<VpiKey> key;
    friend bool operator==(const VpiStep& a, const VpiStep& b);
};
/// The storage of an automatic variable of a frame.
struct VpiVariableView {
    VpiType type;
    VpiBinding binding;
    std::vector<std::pair<std::int64_t, std::int64_t>> dimensions;
    int kind = 0;  ///< The VPI type of one that is a handle.
    std::vector<VpiElements> elements;
};
enum class VpiThreadEvent : std::uint8_t { Created, Entered, Ends, FrameBegins, FrameEnds };
/// How the kernel asks the interpreter for them. `watch` comes first.
struct VpiThreads {
    void* owner = nullptr;
    void (*watch)(void*) = nullptr;
    std::uint64_t (*running)(void*) = nullptr;
    /// The threads that one started, or all from 0.
    std::vector<std::uint64_t> (*threads)(void*, std::uint64_t parent) = nullptr;
    std::optional<VpiThreadView> (*thread)(void*, std::uint64_t) = nullptr;
    std::optional<VpiFrameView> (*frame)(void*, std::uint64_t thread, std::uint64_t) = nullptr;
    std::optional<VpiVariableView> (*variable)(void*, std::uint64_t thread, std::uint64_t frame,
                                               std::uint32_t row) = nullptr;
    /// The threads that wait for a named event (37.27).
    std::vector<std::uint64_t> (*waiting)(void*, EventId) = nullptr;
};
namespace sdf {
struct Design;
}
/// What the kernel asks of the delays of the design: the nets between modules
/// whose loads can have delays of their own (32.4.4), for input ports and the
/// paths between modules (37.13, 37.37), null without one; and which one of
/// min:typ:max it runs with (0, 1 or 2).
struct VpiDelays {
    void* owner = nullptr;
    const sdf::Design* (*design)(void*) = nullptr;
    unsigned member = 1;
};
class CoverageAccess;
/// How the kernel asks the interpreter for the coverage that an application
/// reads and controls (40.5), made when it is first asked for.
struct VpiCoverage {
    void* owner = nullptr;
    CoverageAccess& (*access)(void*) = nullptr;
};
/// The minimum, the typical and the maximum of a delay or a limit in ticks,
/// with a min:typ:max in what the source gives (11.11).
using VpiDelayChoice = std::array<std::int64_t, 3>;
/// How the kernel asks the interpreter for the objects of classes (37.33),
/// each by its token in the heap.
struct VpiClasses {
    void* owner = nullptr;
    /// From now on, it tells of each object that is made.
    void (*watch)(void*) = nullptr;
    /// The row of the class typespec of an object, UINT32_MAX without one.
    std::uint32_t (*type)(void*, std::uint64_t object) = nullptr;
    /// The storage of a property of an object, by the row of the property. In
    /// its binding, `first` is the object, and `second` the number of the class
    /// that declares the field, in the upper half, and that of the field.
    std::optional<VpiVariableView> (*property)(void*, std::uint64_t object,
                                               std::uint32_t row) = nullptr;
    /// Whether a random property or a constraint is active (18.8, 18.9), or
    /// nothing for one that has no mode.
    std::optional<bool> (*active)(void*, std::uint64_t object, std::uint32_t row) = nullptr;
    /// The threads that wait on a mailbox or a semaphore (37.33, detail 3).
    std::vector<std::uint64_t> (*waiting)(void*, std::uint64_t object) = nullptr;
};
struct VpiUdpDriver {
    SlotBits output;
    std::uint32_t delayed = UINT32_MAX;
};
/// An unpacked structure or tagged union, whose members have the storage
/// (SIR_SPEC.md 4.2): the declared object of each, NULL for one that holds
/// nothing; the dimensions and elements of the array that the declaration
/// is, those of arrays around it included; and the number of its slots.
struct VpiStructure {
    std::vector<vpiHandle> members;
    std::size_t dimensions = 0;
    std::uint64_t elements = 1;
    std::uint32_t slots = 0;
};
/// The VPI type of a variable or a net of a type, by the number of its
/// typespec (IEEE 1800-2023 37.16, 37.17).
[[nodiscard]] int vpiDeclaredType(int typespec, bool net) noexcept;
/// The part-select [left:right] of a vector (11.5.1) as an object that has a
/// value, for the HDL access functions of UVM. The names of VPI have none. NULL
/// where the declaration has no such part.
[[nodiscard]] vpiHandle vpiPartOf(vpiHandle whole, std::int64_t left, std::int64_t right);
/// Where some bits of an element of an interconnect net are (IEEE 1800-2023
/// 6.6.8): in a net with a type.
struct VpiNetPlace {
    std::uint32_t element = 0, lsb = 0;
    SlotBits bits;
    VpiType type;           ///< Of the element of the storage that they are in.
    bool writable = false;  ///< VPI may write that net.
    bool atomic = false;    ///< It is of a user-defined nettype.
    int netType = 0;        ///< As `VpiObjectInfo::netType`.
};
/// The part of an interconnect net that an object is.
struct VpiInterconnect {
    static constexpr std::uint32_t kNone = UINT32_MAX;
    std::uint32_t net = kNone;  ///< Which one, kNone for another object.
    std::uint32_t element = 0, lsb = 0;
    [[nodiscard]] bool is() const noexcept { return net != kNone; }
};
struct VpiObjectInfo {
    std::string name, file, scopeName, parentName, leafName;
    std::uint32_t line = 0;
    int kind = vpiReg, unit = -9, precision = -9;
    VpiType type;
    VpiBinding binding;
    std::vector<std::pair<std::int64_t, std::int64_t>> dimensions;
    std::int64_t left = 0, right = 0;
    std::int64_t index = 0;
    bool indexed = false;
    bool selected = false;  ///< Given as what 37.19 calls it, a vpiVarSelect.
    bool entry = false;     ///< An element of an associative array, by the last step.
    bool scalar = false;    ///< Declaration metadata, independent of packed width.
    int elementKind = 0;    ///< VPI type of an array's elements; 0 for vpiReg or vpiNet.
    std::string definition;
    bool cell = false, automatic = false, expanded = false;
    int portDirection = 0, portIndex = 0;
    std::vector<std::pair<std::int64_t, std::int64_t>> packedRanges;
    bool packedSelection = false;
    /// What a dynamic array, a queue or an associative array holds, and the
    /// elements of such arrays on the way from the binding to the object.
    std::vector<VpiElements> elements;
    std::vector<VpiStep> steps;
    bool unitScope = false;
    bool virtualMethod = false;
    bool localParameter = false;
    bool managed = false;  ///< Opaque handle slot, never readable or writable as bits.
    std::string generateArray;
    std::int32_t generateIndex = 0;
    std::optional<VpiUdpDriver> udp;
    std::optional<VpiStructure> structure;
    /// A member of the structures in an array: the name has no index, and the
    /// object is reached through an element only.
    bool inArray = false;
    bool owned = false;  ///< In an object of a class: no full name (37.17, detail 25).
    /// A union that is not packed, or a structure in one: its members are bits
    /// of its storage, and it has no value itself. An array in one has its
    /// elements there, that of the left bound lowest.
    bool overlaid = false;
    VpiInterconnect interconnect;
    /// The vpiNetType of what a net is one with (23.3.3.7), 0 if not known.
    int netType = 0;
    /// A net that is one with the net before its port, where a value written
    /// here shows too.
    bool throughPort = false;
    /// To the element that is so many further in an array.
    void advance(std::uint32_t elements, bool inUnion) noexcept {
        if (inUnion) {
            binding.slot.lsb += elements * type.width;
            interconnect.lsb += elements * type.width;
        } else {
            binding.slot.elem += elements;
            interconnect.element += elements;
        }
    }
    [[nodiscard]] const VpiKey* keyed() const noexcept {
        if (!entry || !steps.back().key) return nullptr;
        return &*steps.back().key;
    }
};
/// P6 M7 (VPI_SPEC.md, "Module paths, timing checks and their delays"): a
/// terminal as written: the full name of the object it names and the bits.
enum class VpiTermSelect : std::uint8_t { Whole, Bit, Part, Expression };
struct VpiTerm {
    std::string object;  ///< The full name of the net or variable it names.
    VpiTermSelect select = VpiTermSelect::Whole;
    std::int64_t index = 0;  ///< The index of a bit-select.
    int direction = 0;       ///< A path term's vpiInput, vpiOutput or vpiInout.
    int edge = 0;            ///< vpiNoEdge, or the bits of vpiEdge01 to vpiEdgex0.
};
/// A path declaration (vpiModPath) or a timing check (vpiTchk) of one
/// module instance: `info` holds its type, its instance as `scopeName`, its
/// position and its time scale.
struct VpiTimingObject {
    VpiObjectInfo info;
    int pathType = 0, polarity = 0, dataPolarity = 0;  ///< A path's properties.
    bool ifNone = false;
    std::vector<VpiTerm> inputs, outputs;  ///< A path's terms.
    std::optional<VpiTerm> data;           ///< A path's data source, or a check's data term.
    int checkType = 0;                     ///< A check's vpiTchkType.
    std::optional<VpiTerm> reference;      ///< A check's reference term.
    std::string notifier;                  ///< A check's notifier variable; empty with none.
    std::vector<std::uint32_t> rows;       ///< Kernel module path rows, or the check's index.
    std::array<std::int64_t, 2> limits{};  ///< A check's limits as written.
    unsigned limitCount = 0;
    /// The delays or the limits, and a path's pulse limits, with min:typ:max.
    std::vector<VpiDelayChoice> delays, pulses;
    std::uint32_t model = UINT32_MAX;  ///< Its row in the object model.
};
/// An object of the object model (VPI_SPEC.md, "The object model"): types,
/// properties and relations by their numbers in the public headers.
struct VpiModelNumber {
    int property = 0;
    std::int64_t value = 0;
};
struct VpiModelText {
    int property = 0;
    std::string value;
};
struct VpiModelLink {
    int relation = 0;  ///< 0: found by the type of the target, or its class.
    std::vector<std::uint32_t> rows;
    std::uint32_t copies = 0;  ///< The one row stands for so many like objects.
};
struct VpiModelAssertion {
    std::uint32_t site = 0;
    std::vector<std::uint32_t> predicates;  ///< UINT32_MAX: without a row.
};
struct VpiModelObject {
    int type = 0;
    std::string declared;  ///< The full name of an object that reflection may know.
    std::string name;
    std::uint32_t scope = UINT32_MAX, reads = UINT32_MAX, site = UINT32_MAX;
    std::uint32_t file = 0, line = 0;
    std::optional<VpiValue> value;
    std::optional<std::string> string;  ///< The value of a string constant.
    std::vector<VpiModelNumber> numbers;
    std::vector<VpiModelText> texts;
    std::vector<VpiModelLink> links;
    std::vector<VpiModelAssertion> asserts;  ///< The sites that it is.
    bool executes = false;                   ///< It is a statement with code.
    bool computes = false;                ///< It is an expression that the design can evaluate now.
    bool effects = false;                 ///< Evaluating it changes something (37.3.5).
    std::vector<VpiDelayChoice> delays;   ///< Its delays, with min:typ:max.
    std::uint32_t gate = UINT32_MAX;      ///< The kernel's table of its delays.
    bool coverable = false;               ///< It is one item of coverage (40.5.2).
    std::uint32_t point = UINT32_MAX;     ///< The code point that counts it.
    std::uint32_t outcomes = UINT32_MAX;  ///< The first of an assertion's six code points.
};
/// Who evaluates the expressions among the rows of the object model.
struct VpiExpressions {
    void* owner = nullptr;
    /// Its value now, and the text of one that is a string.
    bool (*evaluate)(void*, std::uint32_t row, VpiValue& value, std::string& text) = nullptr;
    /// The parts of the design that its value depends on; false when it
    /// depends on something else too, such as an element of a queue.
    bool (*reads)(void*, std::uint32_t row, std::vector<SlotPart>& parts) = nullptr;
};
struct VpiRoutine {
    std::string name;
    VpiType result;
    bool task = true;
};

/// Annex M.2 assigns mode numbers to the five older editions.
enum class VpiEdition : PLI_INT32 {
    SV = 0,
    V1995 = vpiMode1364v1995,
    V2001 = vpiMode1364v2001,
    V2005 = vpiMode1364v2005,
    SV2005 = vpiMode1800v2005,
    SV2009 = vpiMode1800v2009
};

class Vpi {
public:
    explicit Vpi(Context&);
    ~Vpi();
    Vpi(const Vpi&) = delete;
    Vpi& operator=(const Vpi&) = delete;
    class Entry {
    public:
        explicit Entry(Context&) noexcept;
        ~Entry();
        Entry(const Entry&) = delete;
        Entry& operator=(const Entry&) = delete;

    private:
        Context* previous_;
    };
    [[nodiscard]] bool enabled() const noexcept;
    /// Select the edition for unversioned calls before loading any application.
    void setDefaultEdition(VpiEdition edition);
    bool startup(void (**routines)());
    void ownLibrary(void*, void (*close)(void*));
    [[nodiscard]] std::vector<VpiRoutine> routines() const;
    [[nodiscard]] bool observesUnresolvedTasks() const noexcept;
    std::uint32_t unresolvedTask(std::string_view name);
    [[nodiscard]] std::string error() const;
    [[nodiscard]] vpiHandle interactiveScope() const noexcept;
    [[nodiscard]] bool registrationFailed() const;
    void reportError(std::string);
    void configure(std::vector<std::string> argv, std::string version, int precision,
                   bool observe = true);
    vpiHandle object(VpiObjectInfo);
    /// A declared interconnect net and where its bits are, by element and bit.
    vpiHandle interconnect(VpiObjectInfo, std::vector<VpiNetPlace>);
    void attribute(vpiHandle owner, std::string name, VpiValue value);
    /// The declared members of a structure, after all of them are objects.
    void structure(vpiHandle whole, std::vector<vpiHandle> members);
    vpiHandle parameter(VpiObjectInfo, VpiValue, int constantType, bool local, std::string text);
    /// A path declaration or a timing check, with its terms (P6 M7).
    vpiHandle timingObject(VpiTimingObject);
    /// Who gives the rows of the object model and the names of the source
    /// files. They are asked for at the first request of an application after
    /// every object is reflected, so one that never asks pays nothing.
    using ModelSource = void (*)(void* owner, std::vector<VpiModelObject>& rows,
                                 std::vector<std::string>& files);
    /// Whether the procedural assign or force of a row holds a target now, or
    /// a bit of the part of it.
    using ModelEffect = bool (*)(void* owner, std::uint32_t row, const SlotPart* part);
    /// The full name of the instance that a virtual interface holds; none for
    /// null.
    using ModelInstance = std::string (*)(void* owner, std::uint64_t handle);
    /// The statement of a row has a callback from now on, or no longer: one
    /// before it executes, or one after. While it has one, whoever runs it
    /// says so each time.
    using ModelWatch = void (*)(void* owner, std::uint32_t row, bool after, bool on);
    void model(ModelSource source, ModelEffect effect, ModelInstance instance, ModelWatch watch,
               void* owner);
    /// The statement of a row is about to execute, or has executed (38.36.1).
    void atStatement(std::uint32_t row, bool after);
    /// Who knows the threads, and what happens to one or to a frame of it.
    void threads(const VpiThreads& source);
    void classes(const VpiClasses& source);
    void delays(const VpiDelays& source);
    void coverage(const VpiCoverage& source);
    void expressions(const VpiExpressions& source);
    /// An object has been constructed or copied.
    void objectMade(std::uint64_t object);
    /// Tells of the objects that the last collection found unused, if there
    /// are any to tell of. The next collection takes them.
    [[nodiscard]] bool objectsUnused();
    void atThread(VpiThreadEvent event, std::uint64_t thread, std::uint64_t frame);
    bool compileCall(std::uint32_t site, std::uint32_t routine, std::string scope,
                     std::span<const VpiArgument>, VpiType result, int unit = -9,
                     int precision = -9, std::string file = {}, std::uint32_t line = 0);
    [[nodiscard]] bool acceptsArguments(std::uint32_t site,
                                        std::span<const VpiArgument>) const noexcept;
    VpiValue call(std::uint32_t site, std::span<const VpiArgument>);
    void detachBindings(void* owner) noexcept;
    [[nodiscard]] bool lastCallStopped() const noexcept;
    [[nodiscard]] bool endCompile();
    void beginRuntime();
    void start();
    void finish();
    void timeFormatCall(const TimeFormat&, bool hasArguments);
    void timingViolation(std::uint32_t check) noexcept;
    /// $stop suspends the run, or it goes on after that (38.36.3).
    void interactive(bool entered) noexcept;
    void errorReport(std::string_view message, std::string_view file, std::uint32_t line);
    [[nodiscard]] bool watches(SlotId) const noexcept;
    /// A container, or the cell of an element or of a property, has changed.
    void heapChanged(HeapRoot root);
    void propertyChanged(std::uint64_t cell);
    void changed(SlotId, std::uint32_t element, const std::uint64_t* words);
    /// A named event has been triggered (15.5.1).
    void triggered(EventId event);
    /// After a strength publication: the vpiStrengthVal value-change
    /// callbacks whose net's strengths it changed (VPI_SPEC.md, "Strength
    /// values").
    void strengthsPublished();
    /// The same for an element of a net outside the strength network, whose
    /// strengths only VPI gives.
    void strengthsChanged(SlotId, std::uint32_t element);
    void nextTime();
    [[nodiscard]] bool scheduledLive(std::uint32_t, std::uint64_t) const noexcept;
    void dispatch(std::uint32_t id, std::uint64_t generation);
    struct Impl;
    Impl& implementation();

private:
    static void linkApi() noexcept;
    void tellAction(int reason, vpiHandle object) noexcept;
    Context& context_;
    std::unique_ptr<Impl> impl_;
};
}  // namespace kirimasim::kernel
