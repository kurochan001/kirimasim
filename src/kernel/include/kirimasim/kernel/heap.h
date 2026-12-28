// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Context-owned typed containers and stable cells (RUNTIME_ABI.md 6).
// Tokens are local to one Context; they are never addresses into vectors.
// C++20, including the interface used by generated code.
#pragma once

#include <cstdint>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kirimasim/kernel/entry_list.h"
#include "kirimasim/kernel/id.h"
#include "kirimasim/kernel/objects.h"
#include "kirimasim/kernel/urandom.h"
#include "kirimasim/kernel/w4.h"

namespace kirimasim::kernel {

struct HeapTypeTag;
using HeapTypeId = Id<HeapTypeTag>;

template <class Tag> struct HeapToken {
    std::uint64_t bits = 0;
    friend bool operator==(HeapToken, HeapToken) = default;
};
struct ContainerTokenTag;
using ContainerToken = HeapToken<ContainerTokenTag>;
struct CellTokenTag;
using CellToken = HeapToken<CellTokenTag>;

enum class ContainerKind : std::uint8_t { DynamicArray, Queue };
enum class HeapError : std::uint8_t {
    None,
    InvalidType,
    InvalidHandle,
    InvalidSize,
    ResourceLimit
};
enum class HeapWarning : std::uint8_t {
    None,
    InvalidIndex,
    EmptyPop,
    BoundExceeded,
    InvalidQueueWrite
};

struct HeapStatus {
    HeapError error = HeapError::None;
    HeapWarning warning = HeapWarning::None;
    explicit operator bool() const { return error == HeapError::None; }
};
template <class T> struct HeapResult {
    T value{};
    HeapStatus status{};
    explicit operator bool() const { return static_cast<bool>(status); }
};

/// One word of a flattened element. Nested containers name a previously
/// registered container type; string marks a string-table tracing edge.
/// Other handles remain opaque and are never guessed to be tracing edges.
struct HeapWord {
    std::uint64_t mask = ~std::uint64_t{0};
    bool fourState = false;
    W4 initial{0, 0};
    HeapTypeId nested = kNone;
    bool string = false;
    ObjectClassId object = kNone;
    /// A managed event token: a root of the event registry while the cell
    /// exists (RUNTIME_ABI.md 6, event fields of objects).
    bool event = false;
};
class Strings;
/// The cell of an object field and its layout. A container receiver selects
/// one handle within this cell (SIR_SPEC.md 5.8, object.ref).
struct ObjectCell {
    CellToken cell;
    HeapLayoutId layout;
};
/// One value of a key, or of an element of a container that a key holds.
struct KeyPart {
    std::uint32_t width = 0;
    bool signedIntegral = false;
    bool string = false;
    bool object = false;  ///< A class handle, ordered by object identity, null first.
    bool handle = false;  ///< Another handle, ordered by its bits, null first.
    /// A container: the values of one of its elements, an associative one's
    /// key first. Containers are ordered by their elements from the first,
    /// and one that ends earlier comes before the longer one.
    std::span<const KeyPart> element;

    constexpr KeyPart() = default;
    constexpr KeyPart(std::uint32_t bits, bool isSigned, bool isString,
                      bool isObject = false) noexcept
        : width(bits), signedIntegral(isSigned), string(isString), object(isObject) {}
    constexpr KeyPart(const KeyPart&) noexcept;
    constexpr KeyPart(KeyPart&&) noexcept;
    constexpr KeyPart& operator=(const KeyPart&) noexcept;
    constexpr KeyPart& operator=(KeyPart&&) noexcept;
};

// Defined only after KeyPart is complete, for libc++ 18 (see PatternValue).
inline constexpr KeyPart::KeyPart(const KeyPart&) noexcept = default;
inline constexpr KeyPart::KeyPart(KeyPart&&) noexcept = default;
inline constexpr KeyPart& KeyPart::operator=(const KeyPart&) noexcept = default;
inline constexpr KeyPart& KeyPart::operator=(KeyPart&&) noexcept = default;

struct KeyPosition {
    std::int64_t index = 0;
    bool found = false;
    bool valid = false;
};
struct HeapType {
    ContainerKind kind = ContainerKind::DynamicArray;
    HeapLayoutId element;
    /// Queue capacity, 0: unbounded. Dynamic arrays: the size of every value, whose
    /// null one stands for that many default elements; 0: each has its own.
    std::uint64_t maxElements = 0;
    bool associative = false;  ///< An unbounded queue of key-value entries (SIR 5.8).
};
struct HeapRoot {
    enum class Kind : std::uint8_t { Container, Cell, Object };
    Kind kind = Kind::Container;
    std::uint64_t bits = 0;
    const Heap* owner = nullptr;
    static HeapRoot container(ContainerToken t) { return {Kind::Container, t.bits}; }
    static HeapRoot cell(CellToken t) { return {Kind::Cell, t.bits}; }
    static HeapRoot object(ObjectToken t) { return {Kind::Object, t.bits, t.owner}; }
    friend bool operator==(HeapRoot, HeapRoot) = default;
};
/// Hears of the objects that a collection has not reached. `keeps` may say that
/// one stays until the next, as somebody has to look at it first; `goes` is
/// told of each that does not. Neither may change the heap.
struct HeapObserver {
    bool (*keeps)(void*, ObjectToken) noexcept = nullptr;
    void (*goes)(void*, ObjectToken) noexcept = nullptr;
    void* frame = nullptr;
};
/// A container dependency means its element sequence/size; a cell
/// dependency means its value. Observers do not own or root their tokens.
/// Callbacks must not throw; allocation failure in an observer belongs to
/// that observer's caller. Changes are announced only after commit.
/// Observers may inspect values but must not mutate or collect this heap.
struct HeapHook {
    void (*fn)(void*, HeapRoot) noexcept = nullptr;
    void* frame = nullptr;
};
/// What Heap::checkPools found (deep checks).
struct HeapPoolCheck {
    std::string_view pool;
    std::string_view problem;
};
struct HeapStats {
    std::uint64_t containers = 0;
    std::uint64_t cells = 0;
    std::uint64_t containerEntries = 0;
    std::uint64_t cellEntries = 0;
};
/// Typed string leaves encountered during a complete heap mark. Failure
/// aborts marking before any heap object is swept.
struct HeapStringRoots {
    bool (*mark)(void*, std::uint64_t) noexcept = nullptr;
    void* frame = nullptr;
};
/// Supplies known bits for newly constructed four-state element words.
/// Called only after all allocations succeed, once per fresh word, in
/// element/word order. It must not throw, mutate or collect this heap.
struct HeapFreshInit {
    std::uint64_t (*word)(void*) noexcept = nullptr;
    void* frame = nullptr;
};

class Heap {
public:
    /// The optional allocation source also permits deterministic allocation
    /// failure checks. It must outlive this heap. No allocation at construction.
    explicit Heap(std::pmr::memory_resource* memory = std::pmr::new_delete_resource());
    Heap(const Heap&) = delete;
    Heap& operator=(const Heap&) = delete;

    /// Class runtime (approved class contract 1, 3–6, 8–10). Registration
    /// is atomic and allowed once, before object allocation.
    ObjectError addClasses(std::span<const ObjectClass> classes) noexcept;
    [[nodiscard]] bool assignable(ObjectClassId dynamic, ObjectClassId view) const noexcept;
    ObjectResult<ObjectPin> newObject(ObjectClassId type, Rng& parent) noexcept;
    ObjectResult<ObjectPin> copyObject(ObjectToken source) noexcept;
    ObjectResult<ObjectPin> pinObject(ObjectToken value) noexcept;
    ObjectResult<ObjectInfo> objectInfo(ObjectToken value) const noexcept;
    ObjectResult<std::uint64_t> objectId(ObjectToken value) const noexcept;
    ObjectResult<bool> equalObjects(ObjectToken left, ObjectToken right) const noexcept;
    ObjectResult<bool> objectTruth(ObjectToken value) const noexcept;
    ObjectResult<ObjectToken> selectObject(W4 condition, ObjectToken yes,
                                           ObjectToken no) const noexcept;
    /// Test a class cast without changing its destination. Literal null
    /// has source kNone; a typed null retains its static source class.
    /// A required mismatch returns CastFailure for the task form.
    ObjectResult<bool> castObject(ObjectToken value, ObjectClassId source,
                                  ObjectClassId destination, bool required = false) const noexcept;
    ObjectError seedObject(ObjectToken value, std::uint32_t seed) noexcept;
    /// Gives an object's generator a state that get_randstate gave
    /// (RANDOMIZE_SPEC.md, the format of the random state).
    ObjectError setObjectRandomState(ObjectToken value, std::uint64_t state) noexcept;
    ObjectResult<std::uint32_t> virtualMethod(ObjectToken value, ObjectClassId view,
                                              std::uint32_t slot) const noexcept;
    ObjectResult<ObjectRef> objectRef(ObjectToken value, ObjectFieldId field,
                                      bool readonly = false) const noexcept;
    ObjectResult<ObjectCell> objectCell(ObjectToken value, ObjectFieldId field) const noexcept;
    /// Recover a writable element of a field cell for an NBA: one without
    /// tracing edges, or with `handle` a word that names a string or an object.
    /// Containers and events cannot be destinations.
    ObjectResult<ObjectRef> nbaProperty(ObjectCell field, std::size_t first, std::uint32_t width,
                                        bool fourState, bool handle) const noexcept;
    ObjectError readObject(ObjectRef ref, std::span<W4> output) const noexcept;
    ObjectError writeObject(ObjectRef ref, std::span<const W4> input,
                            const ObjectStage* stage = nullptr) noexcept;
    ObjectResult<ObjectBitRef> selectObjectBits(ObjectRef ref, std::uint64_t lsb,
                                                std::uint64_t width) const noexcept;
    ObjectResult<ObjectBitRef> selectObjectBits(ObjectBitRef ref, std::uint64_t lsb,
                                                std::uint64_t width) const noexcept;
    ObjectError readObject(ObjectBitRef ref, std::span<W4> output) const noexcept;
    ObjectError writeObject(ObjectBitRef ref, std::span<const W4> input,
                            const ObjectStage* stage = nullptr) noexcept;
    ObjectResult<ObjectStage> beginObjectStage(ObjectToken value, ObjectClassId declaring) noexcept;
    ObjectError beginObjectBody(ObjectStage& stage) noexcept;
    ObjectError finishObjectStage(ObjectStage& stage) noexcept;
    ObjectResult<ObjectPin> newWeakObject(ObjectClassId type, ObjectToken target,
                                          Rng& parent) noexcept;
    ObjectResult<ObjectPin> lockWeakObject(ObjectToken weak) noexcept;
    ObjectError clearWeakObject(ObjectToken weak) noexcept;
    [[nodiscard]] ObjectStats objectStats() const noexcept;
    /// Typed transport for object-valued words; the b word is an owner
    /// validation tag, never four-state bits or an observable identity.
    [[nodiscard]] W4 objectWord(ObjectToken value) const noexcept;
    [[nodiscard]] ObjectResult<ObjectToken> wordObject(W4 value, ObjectClassId view) const noexcept;

    HeapHook setReadHook(HeapHook hook) noexcept;
    HeapHook setChangeHook(HeapHook hook) noexcept;
    /// Successful allocations, after commit and before caller-visible changes.
    /// Rolled-back objects are never announced. Observers may only inspect.
    HeapHook setAllocationHook(HeapHook hook) noexcept;
    void setObserver(HeapObserver observer) noexcept { observer_ = observer; }
    /// During a change hook, this is the last root of one committed operation.
    /// A swap announces both cells without treating them as separate writes.
    [[nodiscard]] bool lastChangeInBatch() const noexcept { return lastChange_; }
    [[nodiscard]] std::pmr::memory_resource* memoryResource() const noexcept { return memory_; }

    /// Nonzero string defaults must name live entries in the collecting
    /// string table. They are roots even when no cell has this layout.
    HeapResult<HeapLayoutId> addLayout(std::span<const HeapWord> words,
                                       const Strings* strings = nullptr) noexcept;
    HeapResult<HeapTypeId> addType(HeapType type) noexcept;
    [[nodiscard]] std::size_t words(HeapLayoutId layout) const noexcept;
    HeapResult<HeapTypeId> actualType(ContainerToken value) const noexcept;
    HeapResult<HeapType> describeType(HeapTypeId type) const noexcept;
    HeapResult<HeapWord> describeWord(HeapLayoutId layout, std::size_t word) const noexcept;

    /// A missing (X/Z) or negative construction size gives InvalidSize.
    /// Construction and whole-value copying always make independent cells,
    /// even on same-size resize and self-assignment. On failure, no token is
    /// published and all newly allocated objects are rolled back.
    /// Equivalent nested queue types may differ in capacity. Each level uses
    /// its destination capacity; any retained value that is truncated reports
    /// BoundExceeded. Source-language type checking remains the tier's job.
    /// The optional initializer changes only fresh four-state words after
    /// the copied prefix. Copying and invalid reads retain declared defaults.
    HeapResult<ContainerToken> construct(HeapTypeId type, std::optional<std::int64_t> size,
                                         ContainerToken initializer = {},
                                         HeapFreshInit fresh = {}) noexcept;
    /// A copy for a new variable: assigned() with no array there yet.
    HeapResult<ContainerToken> copy(HeapTypeId destination, ContainerToken source) noexcept;
    /// A copy for a variable that holds `current`. The default for missing keys
    /// of an associative array comes along when `source` is the value of an
    /// assignment pattern (IEEE 7.9.11); any other array gives its entries only
    /// (7.9.9), and the variable keeps the default it has. Elements and fields
    /// that are such arrays follow the same rule when they are written.
    HeapResult<ContainerToken> assigned(HeapTypeId destination, ContainerToken current,
                                        ContainerToken source) noexcept;
    /// Capture the actual source type and bounds, without a destination-type
    /// conversion. Used before later expression side effects can replace it.
    HeapResult<ContainerToken> snapshot(ContainerToken source) noexcept;
    HeapResult<ContainerToken> fromValues(HeapTypeId type, std::span<const W4> values) noexcept;
    /// Lower bound of a key in sorted cells (IEEE 7.8.3-7.8.6). Integral parts
    /// compare numerically, strings by bytes, class handles by object identity,
    /// other handles by their bits and containers by their elements. An X or Z
    /// bit anywhere in the key, also in a container, makes it invalid (7.8.5).
    HeapResult<KeyPosition> locateKey(HeapTypeId type, ContainerToken value, const Strings& strings,
                                      std::span<const KeyPart> parts, std::span<const W4> key,
                                      std::span<W4> cell) const noexcept;
    HeapResult<std::uint64_t> size(HeapTypeId type, ContainerToken value) const noexcept;

    /// Reads expose values, never mutable storage. A nested token read here
    /// is borrowed: copy it before placing it in another mutable variable.
    /// Unknown/out-of-range indices read the declared default and writes do
    /// nothing. Invalid queue writes also return InvalidQueueWrite (7.10.1).
    /// A queue write at its current size appends (7.4.5).
    HeapStatus read(HeapTypeId type, ContainerToken value, std::optional<std::int64_t> index,
                    std::span<W4> out) const noexcept;
    HeapStatus write(HeapTypeId type, ContainerToken& value, std::optional<std::int64_t> index,
                     std::span<const W4> data) noexcept;
    HeapResult<CellToken> cell(HeapTypeId type, ContainerToken value,
                               std::optional<std::int64_t> index) const noexcept;
    /// Check a stable cell binding without announcing a language-level read.
    [[nodiscard]] bool validCell(HeapLayoutId, CellToken) const noexcept;
    using ModelRoots = void (*)(const void*, std::pmr::vector<HeapRoot>&);
    using ModelRootsEmpty = bool (*)(const void*) noexcept;
    /// The optional predicate proves the provider has no roots when it returns true.
    void setModelRoots(ModelRoots append, const void* frame,
                       ModelRootsEmpty empty = nullptr) noexcept {
        appendModelRoots_ = append;
        modelFrame_ = frame;
        modelRootsEmpty_ = empty;
    }
    /// Calls fn with each nonzero event word of every cell, live or not yet
    /// collected: a superset of the event tokens that objects hold, which
    /// the event registry takes as roots (RUNTIME_ABI.md 6).
    void visitEventWords(void (*fn)(void*, std::uint64_t), void* frame) const noexcept;
    HeapStatus readCell(HeapLayoutId layout, CellToken cell, std::span<W4> out) const noexcept;
    HeapStatus writeCell(HeapLayoutId layout, CellToken cell, std::span<const W4> data) noexcept;
    /// Borrow one nested handle without copying the other words of an array field.
    HeapResult<ContainerToken> readNested(HeapLayoutId layout, CellToken cell,
                                          std::size_t word) const noexcept;
    /// Transport an already-owned nested value into a single-container cell.
    /// This is raw handle storage, not a language value assignment: callers
    /// perform copy/snapshot first. The actual destination type must match.
    HeapStatus storeNested(HeapLayoutId layout, CellToken cell, ContainerToken value) noexcept;
    /// The same for the nested word `word` of a cell with several words, such as the
    /// element of an associative entry after its key (SIR_SPEC.md 5.8, assoc.cell).
    HeapStatus storeNested(HeapLayoutId layout, CellToken cell, std::size_t word,
                           ContainerToken value) noexcept;

    /// Gives a null value of a dynamic array type of a fixed size its
    /// elements, so that one of them can be changed; any other value stays.
    HeapStatus materialize(HeapTypeId type, ContainerToken& value) noexcept;
    /// Queue movement preserves retained cell tokens. Removed cells remain
    /// usable through rooted references until an exact collection frees them.
    HeapStatus insert(HeapTypeId type, ContainerToken& value, std::optional<std::int64_t> index,
                      std::span<const W4> data) noexcept;
    HeapStatus push(HeapTypeId type, ContainerToken& value, bool front,
                    std::span<const W4> data) noexcept;
    HeapStatus pop(HeapTypeId type, ContainerToken& value, bool front, std::span<W4> out) noexcept;
    HeapStatus erase(HeapTypeId type, ContainerToken& value,
                     std::optional<std::int64_t> index) noexcept;
    /// Removes the elements; the default for missing keys stays (7.9.2).
    HeapStatus clear(HeapTypeId type, ContainerToken& value) noexcept;
    /// Makes `value` the value of an assignment pattern. A missing key gives
    /// `element`, a whole cell whose key words are ignored, or, when it is
    /// empty, the default of the type (7.9.11).
    HeapStatus setDefault(HeapTypeId type, ContainerToken& value,
                          std::span<const W4> element) noexcept;
    /// The cell that a missing key gives; true when the array has a default of
    /// its own, false when it is the one of the type.
    HeapResult<bool> missing(HeapTypeId type, ContainerToken value,
                             std::span<W4> out) const noexcept;

    /// Exchange values without changing element-cell identities or size.
    /// Nested owned values move intact. Invalid/equal indices do nothing.
    HeapStatus swapValues(HeapTypeId type, ContainerToken value, std::optional<std::int64_t> first,
                          std::optional<std::int64_t> second) noexcept;

    /// Caller supplies ALL roots at a permitted safe point, outside DPI.
    /// Marking failure leaves all objects alive. Tokens include generations;
    /// reclaimed entries can be reused without making old tokens valid again.
    HeapStatus collect(std::span<const HeapRoot> roots, HeapStringRoots strings = {}) noexcept;
    /// Tells the change hook of the weak references whose referents went with
    /// the collections since the last call: apart, as what waits for one may
    /// run, once the caller has done with its own part of the collection.
    void announceCleared() noexcept;
    /// Read-only graph query for monitor ownership filtering. Observations
    /// are not tracing roots and querying does not invoke the read hook.
    HeapResult<bool> reaches(std::span<const HeapRoot> roots, HeapRoot target) const noexcept;
    /// The heap graph changed since successful collection. The caller
    /// must also compare its root set: dropping a root needs no heap write.
    [[nodiscard]] bool needsCollection() const noexcept { return changed_; }
    [[nodiscard]] bool underPressure() const noexcept { return allocated_ >= nextCollection_; }
    /// Present when a caller can compare a completed trace with the current heap.
    [[nodiscard]] std::optional<std::uint64_t> collectionRevision() const noexcept {
        if (changed_ || collecting_ || hasModelRoots() || collectedWithModelRoots_ ||
            collectionRevision_ == 0 || collectionRevision_ == UINT64_MAX)
            return std::nullopt;
        return collectionRevision_;
    }
    [[nodiscard]] HeapStats stats() const noexcept;
    /// Deep checks (docs/notes/deep-checks.md): the first broken invariant of
    /// the pools, as the pool's name and what is wrong, or two empty texts.
    /// Reads only; its marks may throw std::bad_alloc.
    [[nodiscard]] HeapPoolCheck checkPools() const;

private:
    [[nodiscard]] bool hasModelRoots() const noexcept {
        return appendModelRoots_ && (!modelRootsEmpty_ || !modelRootsEmpty_(modelFrame_));
    }
    ModelRoots appendModelRoots_ = nullptr;
    ModelRootsEmpty modelRootsEmpty_ = nullptr;
    const void* modelFrame_ = nullptr;
    friend class Scheduler;
    friend class ObjectPin;
    friend class ObjectStage;
    struct Layout {
        std::pmr::vector<HeapWord> words;
        HeapLayoutId equivalent;  ///< First layout of this shape, ignoring nested queue bounds.
        std::pmr::vector<std::size_t> heapRoots;
        std::pmr::vector<std::size_t> eventRoots;
    };
    struct Cell {
        HeapLayoutId layout;
        std::pmr::vector<W4> words;
        std::uint64_t objectOwner = 0;
    };
    struct Container {
        HeapTypeId type;
        EntryList<CellToken> cells;
        CellToken fallback{};  ///< What a missing key gives; never changed in place, so shared.
        bool pattern = false;  ///< The value of an assignment pattern, not yet in a variable.
    };
    struct Class {
        explicit Class(std::pmr::memory_resource* memory)
            : name(memory), ancestors(memory), stages(memory), fields(memory), flatFields(memory),
              virtualMethods(memory) {}
        std::pmr::string name;
        ObjectClassId base = kNone;
        std::pmr::vector<ObjectClassId> ancestors;
        std::pmr::vector<ObjectClassId> stages;
        std::pmr::vector<ObjectField> fields;
        std::pmr::vector<ObjectFieldId> flatFields;
        std::size_t firstField = 0;  ///< The place of its own fields in flatFields.
        std::pmr::vector<std::uint32_t> virtualMethods;
        std::uint64_t ordinal = 0;
        bool abstract = false;
        bool interfaceClass = false;
        ObjectClassId weakTarget = kNone;
    };
    struct Object {
        ObjectClassId type;
        std::pmr::vector<CellToken> fields;
        std::pmr::vector<std::uint8_t> initialized;
        std::uint64_t identity = 0, ordinal = 0, randomState = 0, pins = 0;
        std::uint64_t stageSerial = 0;
        std::size_t nextStage = 0;
        bool body = false, abandoned = false;
        ObjectToken weakTarget;
    };
    template <class T> struct Entry {
        std::optional<T> value;
        std::uint32_t generation = 1;
        bool marked = false;
        std::uint64_t watchers = 0;
    };
    template <class T> struct Pool {
        explicit Pool(std::pmr::memory_resource* memory) : entries(memory), free(memory) {}
        std::pmr::vector<Entry<T>> entries;
        std::pmr::vector<std::uint32_t> free;
        std::size_t freeCount = 0;
        T* get(std::uint64_t token) noexcept {
            return const_cast<T*>(std::as_const(*this).get(token));
        }
        const T* get(std::uint64_t token) const noexcept {
            const auto low = static_cast<std::uint32_t>(token);
            if (low == 0 || low > entries.size()) return nullptr;
            const Entry<T>& e = entries[low - 1];
            if (e.generation != token >> 32 || !e.value) return nullptr;
            return &*e.value;
        }
        std::uint64_t* watcherCount(std::uint64_t token) noexcept;
        std::uint64_t add(T value, std::pmr::vector<std::uint32_t>& allocated);
        void release(std::uint32_t index) noexcept;
    };
    struct Transaction {
        explicit Transaction(Heap& heap);
        ~Transaction();
        Heap& heap;
        std::pmr::vector<std::uint32_t> containers;
        std::pmr::vector<std::uint32_t> cells;
        std::pmr::vector<std::uint32_t> objects;
        bool committed = false;
        bool truncated = false;
        [[nodiscard]] HeapWarning warning() const noexcept {
            return truncated ? HeapWarning::BoundExceeded : HeapWarning::None;
        }
    };

    std::pmr::memory_resource* memory_;
    std::pmr::vector<Layout> layouts_;
    std::pmr::vector<HeapType> types_;
    Pool<Container> containers_;
    Pool<Cell> cells_;
    bool eventWords_ = false;  ///< Whether a registered layout has an event word.
    bool stringDefaults_ = false;
    std::pmr::vector<Class> classes_;
    Pool<Object> objects_;
    std::uint64_t nextObjectId_ = 1, nextObjectStage_ = 1;
    bool classesReady_ = false;
    bool changed_ = false;
    bool collecting_ = false;
    bool collectedWithModelRoots_ = false;
    std::pmr::vector<ObjectToken> cleared_;  ///< Weak references to announce.
    std::uint64_t collectionRevision_ = 0;
    std::uint64_t allocated_ = 0, nextCollection_ = 1024;
    HeapHook readHook_, changeHook_, allocationHook_;
    HeapObserver observer_;
    mutable bool lastChange_ = true;
    void recordRead(HeapRoot root) const noexcept;
    void recordChange(HeapRoot root) const noexcept;
    void recordChanges(std::span<const HeapRoot> roots) const noexcept;
    void watch(HeapRoot root, bool on) noexcept;
    bool watched(HeapRoot root) noexcept;

    /// Internal observer snapshot: no source reads, allocations of language
    /// values, or owning roots. Output replacement is transactional.
    HeapStatus integralObservation(HeapTypeId type, ContainerToken value,
                                   std::pmr::vector<W4>& words,
                                   std::pmr::vector<HeapRoot>& dependencies) const noexcept;

    const HeapType* typeOf(HeapTypeId id) const noexcept;
    const Layout* layoutOf(HeapLayoutId id) const noexcept;
    bool equivalentLayouts(HeapLayoutId a, HeapLayoutId b) const noexcept;
    bool equivalentTypes(HeapTypeId a, HeapTypeId b) const noexcept;
    bool matchingWords(std::span<const HeapWord> a, std::span<const HeapWord> b,
                       bool compareDefaults) const noexcept;
    bool copyableElements(const HeapType& src, const HeapType& dst) const noexcept;
    HeapError check(HeapTypeId type, ContainerToken value) const noexcept;
    HeapError checkData(HeapLayoutId layout, std::span<const W4> data) const noexcept;
    HeapStatus readCellWords(HeapLayoutId layout, CellToken cell, std::size_t first,
                             std::span<W4> out) const noexcept;
    /// `current` in these: the words of the place that the copy goes to, whose
    /// arrays keep their defaults; none for a new place.
    CellToken cloneCell(Transaction& tx, HeapLayoutId layout, std::span<const W4> data,
                        std::span<const W4> current);
    std::pmr::vector<W4> cloneWords(Transaction& tx, HeapLayoutId layout, std::span<const W4> data,
                                    std::span<const W4> current);
    /// A word of a place that holds no container, as the place keeps it.
    static W4 leafWord(const HeapWord& w, W4 value) noexcept;
    std::pmr::vector<W4> cloneWordValues(Transaction& tx, std::span<const HeapWord> words,
                                         std::span<const W4> data, std::span<const W4> current);
    /// The elements; the default of the outermost array is the caller's.
    ContainerToken clone(Transaction& tx, HeapTypeId type, ContainerToken source,
                         std::uint64_t count);
    /// The one place of the rule of assigned().
    ContainerToken placed(Transaction& tx, HeapTypeId type, ContainerToken source,
                          std::uint64_t count, ContainerToken current);
    ContainerToken withDefault(Transaction& tx, HeapTypeId type, ContainerToken value,
                               CellToken fallback, bool pattern);
    void defaults(HeapLayoutId layout, std::span<W4> out) const noexcept;
    ObjectError checkObject(ObjectToken value) const noexcept;
    ObjectResult<std::size_t> objectField(ObjectToken value, ObjectFieldId field) const noexcept;
    std::uint64_t makeObject(Transaction& tx, ObjectClassId type, ObjectToken copy);
    ObjectResult<ObjectPin> allocateObject(ObjectClassId type, Rng* parent, ObjectToken copy,
                                           ObjectToken weak) noexcept;
    void unpinObject(ObjectToken value) noexcept;
    void abandonObjectStage(ObjectStage& stage) noexcept;
    bool validObjectStage(const ObjectStage& stage, const Object& object) const noexcept;
};

}  // namespace kirimasim::kernel
