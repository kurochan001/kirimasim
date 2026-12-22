// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once
#include "kirimasim/kernel/format.h"
#include "kirimasim/kernel/strength_store.h"
#include "kirimasim/kernel/vpi.h"
#include "kirimasim/kernel/vpi_host.h"
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace kirimasim::kernel {
Context* vpiContext() noexcept;
constexpr bool netType(int kind) noexcept { return kind == vpiNet || kind == vpiIntNet; }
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
        case vpiLongIntVar:
        case vpiIntegerVar:
        case vpiTimeVar:
        case vpiRealVar:
        case vpiShortRealVar:
        case vpiEnumVar: return true;
        default: return false;
    }
}
/// The type of an element of an array: the declared one, else vpiNet or
/// vpiLogicVar.
constexpr int elementType(const VpiObjectInfo& array) noexcept {
    return array.elementKind != 0 ? array.elementKind : array.binding.net ? vpiNet : vpiReg;
}
struct Vpi::Impl {
    enum class Kind {
        Object,
        Bound,
        Routine,
        Call,
        Argument,
        Iterator,
        Callback,
        Constant,
        Event,
        TimeQueue
    };
    struct Parameter {
        VpiValue value;
        int constantType;
        bool local;
        std::string text;
    };
    /// A path declaration or a timing check with the handles of its terms,
    /// or one term (P6 M7).
    struct Timing {
        VpiTimingObject object;
        std::vector<vpiHandle> inputs, outputs, data;
        vpiHandle reference = nullptr;
        VpiTerm term;
    };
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
        std::uint64_t ticks = 0;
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
    };
    struct Pending {
        VpiObjectInfo target;
        VpiValue value;
        std::uint64_t due = 0;  ///< the time the write is for
        bool live = true;
        std::uint64_t generation = 1;
    };
    Context& context;
    std::vector<std::pair<void*, void (*)(void*)>> libraries;
    std::vector<std::unique_ptr<Object>> objects;
    /// Where each object is in objects, by the handle the application gives
    /// back, so that a routine's cost does not grow with the handles made
    /// before it.
    // kirimasim: unordered-ok looked up by handle, never iterated
    std::unordered_map<vpiHandle, std::uint32_t> handles;
    /// The first variable or bound object of each name, and the first named
    /// one, for the lookups by name. Such objects are never released.
    // kirimasim: unordered-ok looked up by name, never iterated
    std::unordered_map<std::string, std::uint32_t> firstOfName, firstNamed;
    /// The objects of the design, in the order they were made.
    std::vector<std::uint32_t> designObjects;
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
    std::vector<std::pair<SlotId, std::uint32_t>> pendingForces;
    bool hasForceCallbacks = false;
    struct StringChange {
        SlotBits slot;
        std::string oldValue;
    };
    std::vector<StringChange> changingStrings;
    std::uint32_t notifying = 0;
    bool valueChangesStale = false;
    std::vector<std::uint32_t> nextTimeCallbacks;
    std::vector<Pending> pending;
    /// The pending writes that may still be live, in the order they were
    /// made; one done or canceled leaves at the next scheduled write.
    std::vector<std::uint32_t> waiting;
    std::vector<std::string> argv;
    std::vector<char*> argvPointers;
    std::string version, message, code, scratch, registrationMessage;
    std::string channelName;
    bool errorPending = false, resourceFailure = false;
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
    Object* get(vpiHandle);
    VpiObjectInfo info(vpiHandle);
    const VpiArgument* argument(Object&);
    static bool contains(const SlotLayout& layout, SlotBits at, std::uint32_t width) noexcept;
    std::optional<std::uint64_t> handleWord(const VpiObjectInfo&);
    std::optional<std::uint64_t> containerSize(const VpiObjectInfo&);
    void sizeChanged(Callback&);
    VpiValue read(vpiHandle);
    VpiValue read(const VpiObjectInfo&);
    bool transferArray(vpiHandle, p_vpi_arrayvalue, const PLI_INT32* indices, PLI_UINT32 count,
                       bool writing);
    bool write(const VpiObjectInfo&, const VpiValue&, int flag);
    bool convert(p_vpi_value, const VpiValue&, ValueStorage&, const VpiObjectInfo&);
    void strengths(const VpiObjectInfo&, const VpiValue&, std::vector<StrengthRange>&);
    static void strengthNotice(void* frame, SlotBits, std::span<const StrengthRange>,
                               std::span<const StrengthRange>) noexcept;
    std::optional<VpiValue> decode(p_vpi_value, VpiType);
    bool timeFormat(p_vpi_time);
    std::optional<std::uint64_t> delay(p_vpi_time, int unit);
    std::optional<std::uint64_t> callbackDelay(int reason, p_vpi_time, int unit);
    static std::optional<Region> callbackRegion(int reason) noexcept;
    void invoke(Callback&, vpiHandle object = nullptr, char* unresolved = nullptr);
};
}  // namespace kirimasim::kernel
