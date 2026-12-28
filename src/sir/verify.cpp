// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/verify.h"
#include "kirimasim/sir/constant_index.h"
#include "kirimasim/sir/constraints.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "kirimasim/sir/classes.h"
#include "kirimasim/sir/code_coverage.h"
#include "kirimasim/sir/coverage_layout.h"
#include "kirimasim/sir/dpi.h"
#include "kirimasim/sir/frame_layout.h"
#include "kirimasim/sir/module_path.h"
#include "kirimasim/sir/nba.h"
#include "kirimasim/sir/pattern.h"
#include "kirimasim/sir/process_policy.h"
#include "kirimasim/sir/property_program.h"
#include "kirimasim/sir/static_condition.h"
#include "kirimasim/sir/strength.h"
#include "kirimasim/sir/systasks.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/timescale.h"
#include "kirimasim/sir/types.h"
#include "op_info.h"
#include "verify_syscall.h"

namespace kirimasim::sir {

namespace {
// A key operand fits a key part of its own type, and a 2-state integral key
// part also takes a 4-state operand of its width and sign, whose X or Z
// bits make the key invalid (SIR_SPEC.md 5.8; 7.8.4).
bool keyFits(Type operand, Type part) {
    if (operand == part) return true;
    if (part.kind != TypeKind::U2 && part.kind != TypeKind::S2) return false;
    return operand == Type(part.kind == TypeKind::S2 ? TypeKind::S4 : TypeKind::U4, part.width);
}

// The declared type of a reflected variable fits its storage (SIR_SPEC,
// the foreign object rows; VPI_SPEC.md, "Objects and iteration").
/// The bits of an `interconnect` net: how many an element with packed
/// dimensions has, else the first element.
std::uint64_t checkPlaces(const Design& design, const ForeignObject& row,
                          std::vector<VerifyError>& errors) {
    const auto wrong = [&](const char* what) { errors.push_back({"foreign objects", what}); };
    std::uint64_t elements = 1, packed = 1;
    const auto count = [&](const std::vector<ArrayDim>& dims, std::uint64_t& total) {
        for (const auto& dim : dims) {
            const bool fits = dim.left >= INT32_MIN && dim.left <= INT32_MAX &&
                              dim.right >= INT32_MIN && dim.right <= INT32_MAX;
            const auto span =
                fits ? static_cast<std::uint64_t>(std::abs(dim.left - dim.right)) + 1 : 0;
            if (span == 0 || total > UINT32_MAX / span)
                return wrong("invalid dimensions of an interconnect net");
            total *= span;
        }
    };
    count(row.dims, elements);
    count(row.packedRanges, packed);
    // Declared packed dimensions, or those of what one net is connected to.
    const bool vector = !row.packedRanges.empty();
    const bool declared = row.variable == ForeignVariableKind::InterconnectVector;
    if ((declared && !vector) || (!declared && vector && !row.dims.empty()) || row.automatic ||
        row.netWritable || row.integer)
        wrong("invalid interconnect net");
    std::uint64_t first = vector ? packed : 0, element = 0, end = 0;
    for (const auto& place : row.places) {
        if (place.element != element) end = 0;
        const auto& bits = place.bits;
        if (place.element < element || place.element >= elements || place.lsb < end ||
            bits.width == 0 || (vector && std::uint64_t{place.lsb} + bits.width > packed) ||
            bits.slot.index() >= design.slots.size() || bits.numElems != 1 ||
            design.slot(bits.slot).kind == SlotKind::Var ||
            bits.firstElem >= elementCount(design.slot(bits.slot)) ||
            std::uint64_t{bits.lsb} + bits.width > numberWidth(design.slot(bits.slot).type))
            wrong("invalid place of a bit of an interconnect net");
        element = place.element;
        end = std::uint64_t{place.lsb} + bits.width;
        if (element == 0 && !vector) first = end;
    }
    return first;
}
bool variableFits(ForeignVariableKind kind, const Type& type, bool integer) {
    using K = ForeignVariableKind;
    if (kind == K::None) return true;
    if (kind > K::PackedArray || (kind == K::Int || kind == K::Integer) != integer) return false;
    if (kind == K::Real || kind == K::ShortReal)
        return type.kind == TypeKind::Real || type.kind == TypeKind::ShortReal;
    if (!isIntegral(type) || type.width == 0) return false;
    // logic, integer and time are four-state; bit, byte, shortint, int and
    // longint two-state; an enumeration and what is made of parts take either.
    if (kind < K::Enum &&
        isFourState(type) != (kind == K::Logic || kind == K::Integer || kind == K::Time))
        return false;
    switch (kind) {
        case K::Byte: return type.width == 8;
        case K::ShortInt: return type.width == 16;
        case K::Int:
        case K::Integer: return type.width == 32;
        case K::LongInt:
        case K::Time: return type.width == 64;
        default: return true;
    }
}

// A member of an option structure (19.10): 1 for an int or bit member, 2
// for a string member, 0 for no member. Type options have their own list.
int coverageOptionKind(std::string_view name, bool type) {
    if (name == "comment") return 2;
    if (type)
        return name == "weight" || name == "goal" || name == "strobe" ||
                       name == "merge_instances" || name == "distribute_first"
                   ? 1
                   : 0;
    if (name == "name") return 2;
    return name == "weight" || name == "goal" || name == "at_least" || name == "auto_bin_max" ||
                   name == "cross_num_print_missing" || name == "cross_retain_auto_bins" ||
                   name == "detect_overlap" || name == "per_instance" || name == "get_inst_coverage"
               ? 1
               : 0;
}

// Compare typed pointers to members only when they belong to the same record
// and have the same type. records.def contains both type and operand rows.
template <typename A, typename B> constexpr bool sameSchemaKey(A a, B b) {
    if constexpr (std::is_same_v<A, B>) return a == b;
    return false;
}

template <typename Field>
constexpr bool typeEntryWrites(TypeEntryKind kind, Field TypeEntry::* member) {
#define KIRIMASIM_SIR_RECORD(Struct, tag)
#define KIRIMASIM_SIR_FIELD(Struct, field, mode)
#define KIRIMASIM_SIR_KIND(Struct, value, tag)
#define KIRIMASIM_SIR_KIND_FIELD(Struct, value, field)                                             \
    if (sameSchemaKey(kind, value) && sameSchemaKey(member, &Struct::field)) return true;
#include "kirimasim/sir/records.def"
#undef KIRIMASIM_SIR_RECORD
#undef KIRIMASIM_SIR_FIELD
#undef KIRIMASIM_SIR_KIND
#undef KIRIMASIM_SIR_KIND_FIELD
    return false;
}

/// Process kinds whose writes no other process may write (SIR_SPEC.md 10,
/// rule 6; SCHEDULER_SPEC.md 6.4).
bool exclusiveWriter(ProcessKind k) {
    return k == ProcessKind::Comb || k == ProcessKind::Latch || k == ProcessKind::Ff;
}

Type withWidth(Type t, std::uint32_t w) { return {t.kind, w}; }

/// A part of a slot is unsigned, like a part-select (11.5.1).
Type unsignedOf(Type t) {
    if (t.kind == TypeKind::S2) return {TypeKind::U2, t.width};
    if (t.kind == TypeKind::S4) return {TypeKind::U4, t.width};
    return t;
}

bool sameDomain(Type a, Type b) {
    return isIntegral(a) && isIntegral(b) && isFourState(a) == isFourState(b);
}

bool isReal(Type t) { return t.kind == TypeKind::Real || t.kind == TypeKind::ShortReal; }
bool isString(Type t) { return t.kind == TypeKind::String; }
bool width1(Type t) { return isIntegral(t) && t.width == 1; }

/// Whether a value of type `v` may be written to a place of type `p`: the
/// same type up to signedness (SIR_SPEC.md 5.1; conversions are explicit).
bool fits(Type p, Type v) { return v.kind != TypeKind::Void && unsignedOf(p) == unsignedOf(v); }

/// A set of write ranges, to look ranges up in.
class RangeSet {
public:
    explicit RangeSet(const std::vector<SlotRange>& ranges) {
        for (const SlotRange& r : ranges)
            keys_.insert(key(r));
    }
    bool contains(const SlotRange& r) const { return !keys_.empty() && keys_.contains(key(r)); }

private:
    using Key = std::tuple<std::size_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>;
    static Key key(const SlotRange& r) {
        return {r.slot.index(), r.firstElem, r.numElems, r.lsb, r.width};
    }
    std::set<Key> keys_;
};

/// The writers that rule 6 tells apart.
enum class Writer : std::uint8_t { Exclusive, Cont, Other };
constexpr std::size_t kWriters = 3;

/// The writer of a write range of p: a cont process writes as a continuous
/// assignment only what it drives; what the functions it calls write are
/// procedural writes (SIR_SPEC.md 3.4).
Writer writerOf(const Process& p, const SlotRange& r) {
    if (exclusiveWriter(p.kind)) return Writer::Exclusive;
    return p.kind == ProcessKind::Cont && std::ranges::find(p.drives, r) != p.drives.end()
               ? Writer::Cont
               : Writer::Other;
}

/// Whether rule 6 forbids two writers to write the same bits of a slot.
bool clash(Writer a, Writer b, SlotKind k) {
    return a == Writer::Exclusive || b == Writer::Exclusive || k == SlotKind::Uwire ||
           (a == Writer::Cont && b == Writer::Cont &&
            (k == SlotKind::Var || k == SlotKind::Nettype));
}

/// A write range of a process, with its elements and bits as half-open
/// intervals; a count or width of 0 means all, which overlaps everything.
struct WriteExtent {
    SlotId slot{0};
    std::uint64_t elemLo = 0, elemHi = 0, bitLo = 0, bitHi = 0;
    ProcessId process{0};
    std::uint32_t index = 0;  ///< Its place in the process's writes.
    Writer writer = Writer::Other;
};

std::pair<std::uint64_t, std::uint64_t> extent(std::uint32_t first, std::uint32_t count) {
    constexpr std::uint64_t kAll = std::uint64_t{1} << 33;  // past every first + count
    if (count == 0) return {0, kAll};
    return {first, std::uint64_t{first} + count};
}

/// Two writes that rule 6 forbids: processes first < second, and the places
/// of the ranges in their writes.
struct Clash {
    ProcessId first{0}, second{0};
    std::uint32_t firstIndex = 0, secondIndex = 0;
    SlotId slot{0};
};

/// Adds to `found` the pairs of writes whose bits overlap and that rule 6
/// forbids: one of `a` and one of `b`, or two of `a` when `b` is empty.
/// Each list is sorted by bitLo, and the elements of all overlap. The
/// writes still open are kept by writer, so a write looks only at those it
/// may clash with, and the time grows with the writes and the pairs found.
void sweepBits(std::span<const WriteExtent> a, std::span<const WriteExtent> b, SlotKind kind,
               std::vector<Clash>& found) {
    const bool within = b.empty();
    std::array<std::vector<const WriteExtent*>, 2 * kWriters> open;  // by side, then writer
    std::size_t ia = 0;
    std::size_t ib = 0;
    while (ia < a.size() || ib < b.size()) {
        const bool fromA = ib == b.size() || (ia < a.size() && a[ia].bitLo <= b[ib].bitLo);
        const WriteExtent& w = fromA ? a[ia++] : b[ib++];
        const std::size_t side = fromA ? 0 : 1;
        const std::size_t other = within ? 0 : 1 - side;
        for (std::size_t c = 0; c < kWriters; ++c) {
            if (!clash(w.writer, static_cast<Writer>(c), kind)) continue;
            std::vector<const WriteExtent*>& list = open[other * kWriters + c];
            for (std::size_t n = 0; n < list.size();) {
                const WriteExtent& q = *list[n];
                if (q.bitHi <= w.bitLo) {  // closed for this write and every later one
                    list[n] = list.back();
                    list.pop_back();
                    continue;
                }
                if (q.process != w.process) {
                    const bool qFirst = q.process < w.process;
                    const WriteExtent& x = qFirst ? q : w;
                    const WriteExtent& y = qFirst ? w : q;
                    found.push_back({x.process, y.process, x.index, y.index, w.slot});
                }
                ++n;
            }
        }
        open[side * kWriters + static_cast<std::size_t>(w.writer)].push_back(&w);
    }
}

/// Whether range `outer` covers all of `inner`.
/// What the verifier needs to know about a process or subroutine body.
struct Body {
    std::string where;
    Owner owner;
    const std::vector<BasicBlock>* blocks = nullptr;
    const std::vector<FrameVar>* frame = nullptr;  ///< A guard's is its owner's.
    std::uint32_t numTemps = 0;
    bool waitsAllowed = false;
    std::string kindText;
    const Subroutine* subroutine = nullptr;
    const Process* process = nullptr;
};

// A foreign net binding can expose read/observation capability, but may not
// become a language ref or a writable foreign variable. Check every SSA use,
// including branches, so the physical publisher cannot be bypassed.
bool readOnlyForeignNetReference(const Body& body, const Instr& in) {
    if (in.op != Op::RefMake || in.result == kNone || in.operands.size() < 2 ||
        in.operands.back().kind != Operand::Kind::Text || in.operands.back().text != "foreign")
        return false;
    for (const auto& block : *body.blocks)
        for (const auto& consumer : block.instrs)
            for (std::size_t i = 0; i < consumer.operands.size(); ++i) {
                const auto& use = consumer.operands[i];
                if (use.kind != Operand::Kind::Temp || use.id != in.result.index()) continue;
                const auto& args = consumer.operands;
                if (consumer.op != Op::Syscall || args.empty() ||
                    args[0].kind != Operand::Kind::Text || args[0].text != "$vpi.call" || i < 8 ||
                    (i - 8) % 5 != 0 || i + 3 >= args.size() ||
                    args[i + 3].kind != Operand::Kind::Text ||
                    (args[i + 3].text != "net" && args[i + 3].text != "net-whole" &&
                     args[i + 3].text != "net-part"))
                    return false;
            }
    return true;
}

/// A reference to a net that the body only reads through: a member of a virtual
/// interface (25.9), which a frame variable holds. No procedure assigns a net,
/// and an override names the slot itself.
bool readOnlyNetReference(const Body& body, const Instr& in) {
    if (in.op != Op::RefMake || in.result == kNone) return false;
    const auto reads = [](Op op) { return op == Op::LoadRef || op == Op::LoadRefElem; };
    std::vector<std::uint32_t> holders;
    bool used = false;
    const auto everyUse = [&](Operand::Kind kind, std::uint32_t id, const auto& allowed) {
        for (const auto& block : *body.blocks)
            for (const auto& consumer : block.instrs)
                for (std::size_t i = 0; i < consumer.operands.size(); ++i)
                    if (consumer.operands[i].kind == kind && consumer.operands[i].id == id &&
                        !allowed(consumer, i))
                        return false;
        return true;
    };
    return everyUse(Operand::Kind::Temp, in.result.index(),
                    [&](const Instr& use, std::size_t i) {
                        used = true;
                        if (use.op != Op::Fstore) return i == 0 && reads(use.op);
                        holders.push_back(use.operands[0].id);
                        return i == 1;
                    }) &&
           used && std::ranges::all_of(holders, [&](std::uint32_t frame) {
               return everyUse(Operand::Kind::Frame, frame, [&](const Instr& use, std::size_t i) {
                   return i == 0 && (use.op == Op::Fstore || reads(use.op));
               });
           });
}

/// What all declarations of one C name agree on (35.4): the codes, the sizes
/// that a declaration gives, and the number of dimensions of an open array.
struct DpiSignature {
    std::string_view codes;
    std::vector<std::uint32_t> packedWidths;
    std::vector<std::size_t> arrayRanks;
    std::vector<std::int64_t> fixedExtents;
    bool operator==(const DpiSignature&) const = default;

    /// Adds a value of a formal, of an element's type in these dimensions
    /// and `dynamic` ones that a container gives.
    void add(const DpiFormal& formal, const DpiLeaf& leaf, Type element,
             std::span<const ArrayDim> dims, std::size_t dynamic) {
        const auto rank = dims.size() - leaf.members;
        if (isDpiArray(formal.direction)) arrayRanks.push_back(rank + dynamic);
        for (const auto& dim : dims.subspan(isFixedDpiArray(formal.direction) ? 0 : rank)) {
            const auto [low, high] = std::minmax(dim.left, dim.right);
            fixedExtents.push_back(high - low + 1);
        }
        if (leaf.code == 'B' || leaf.code == 'L') packedWidths.push_back(element.width);
    }
};

/// Which blocks of a body are on every path from its entry, block 0, to a
/// block. The immediate dominators come from the passes over a reverse
/// postorder of Cooper, Harvey and Kennedy ("A Simple, Fast Dominance
/// Algorithm"); the places of a block in a walk of their tree answer each
/// question at once.
class Dominators {
public:
    using Block = std::uint32_t;

    /// `waits` has the blocks whose edges to their successors are waits.
    Dominators(const std::vector<std::vector<Block>>& successors, const std::vector<bool>& waits)
        : order_(successors.size(), kOutside), first_(successors.size()), last_(successors.size()),
          waited_(successors.size()) {
        // A block of its own is asked about no other.
        if (successors.size() < 2) return;
        const auto blocks = reversePostorder(successors);
        std::vector<std::vector<std::uint32_t>> before(blocks.size());
        for (std::uint32_t k = 0; k < blocks.size(); ++k)
            for (const Block s : successors[blocks[k]])
                before[order_[s]].push_back(k);
        // From here on a block is its number in the order.
        std::vector<std::uint32_t> parent(blocks.size(), kOutside);
        parent[0] = 0;
        for (bool changed = true; changed;) {
            changed = false;
            for (std::uint32_t k = 1; k < blocks.size(); ++k) {
                auto found = kOutside;
                for (auto other : before[k]) {
                    if (parent[other] == kOutside) continue;
                    while (found != kOutside && found != other) {
                        if (found > other)
                            found = parent[found];
                        else
                            other = parent[other];
                    }
                    found = other;
                }
                if (parent[k] != found) parent[k] = found, changed = true;
            }
        }
        // A parent has a smaller number than its children: sizes of the
        // subtrees from the end, then the places from the start.
        std::vector<std::uint32_t> size(blocks.size(), 1), next(blocks.size());
        for (auto k = static_cast<std::uint32_t>(blocks.size()) - 1; k > 0; --k)
            size[parent[k]] += size[k];
        for (std::uint32_t k = 0; k < blocks.size(); ++k) {
            const auto place = k == 0 ? 0 : next[parent[k]];
            if (k != 0) next[parent[k]] += size[k];
            next[k] = place + 1;
            first_[blocks[k]] = place;
            last_[blocks[k]] = place + size[k];
        }
        // Of the dominators of a block, the ones with a wait on the way are
        // all those from some depth up: a way from a dominator to the block
        // is the end of a way from each dominator above it. So the number of
        // the deepest one, plus one, says it for all. Over an edge, the
        // dominators of the source at or above the parent of the target stay.
        for (bool changed = true; changed;) {
            changed = false;
            for (std::uint32_t k = 1; k < blocks.size(); ++k) {
                auto& deepest = waited_[blocks[k]];
                for (const auto other : before[k]) {
                    const auto here = waits[blocks[other]] ? other + 1 : waited_[blocks[other]];
                    const auto found = std::min(here, parent[k] + 1);
                    if (found > deepest) deepest = found, changed = true;
                }
            }
        }
    }

    /// Whether every path from the entry to `to` goes through `block`; false
    /// when there is no path to one of them.
    bool operator()(Block block, Block to) const {
        return order_[block] != kOutside && order_[to] != kOutside && first_[block] <= first_[to] &&
               first_[to] < last_[block];
    }

    /// Whether a path from the end of `block`, which dominates `to`, reaches
    /// `to` over a wait without going through `block` again.
    bool crossesWait(Block block, Block to) const { return order_[block] < waited_[to]; }

private:
    static constexpr std::uint32_t kOutside = UINT32_MAX;

    std::vector<Block> reversePostorder(const std::vector<std::vector<Block>>& successors) {
        std::vector<Block> blocks;
        std::vector<std::pair<Block, std::size_t>> open{{0, 0}};
        std::vector<bool> seen(successors.size());
        seen[0] = true;
        while (!open.empty()) {
            const Block block = open.back().first;
            if (open.back().second == successors[block].size()) {
                blocks.push_back(block);
                open.pop_back();
                continue;
            }
            const Block next = successors[block][open.back().second++];
            if (!seen[next]) seen[next] = true, open.emplace_back(next, 0);
        }
        std::ranges::reverse(blocks);
        for (std::uint32_t k = 0; k < blocks.size(); ++k)
            order_[blocks[k]] = k;
        return blocks;
    }

    std::vector<std::uint32_t> order_, first_, last_, waited_;
};

class Verifier {
public:
    explicit Verifier(const Design& d) : d_(d) {}

    std::vector<VerifyError> run() {
        if (d_.delayMember < -1 || d_.delayMember > 1)
            errors_.push_back({"design", "the delays are none of min:typ:max", {}});
        if (d_.timePrecision < kMinTimeExponent || d_.timePrecision > kMaxTimeExponent)
            error("design", "time precision must be between 1fs and 100s");
        checkInstances();
        checkCodePoints();
        checkCoverageDefinitions();
        checkInterfaces();
        classes_ = validateClasses(d_);
        errors_.insert(errors_.end(), classes_.errors.begin(), classes_.errors.end());
        checkTypes();
        checkSlots();
        checkClocking();
        checkStrengthNetwork();
        const auto pathErrors = verifyModulePaths(d_);
        errors_.insert(errors_.end(), pathErrors.begin(), pathErrors.end());
        const auto delayErrors = verifyNetDelays(d_);
        errors_.insert(errors_.end(), delayErrors.begin(), delayErrors.end());
        const auto checkErrors = verifyTimingChecks(d_);
        errors_.insert(errors_.end(), checkErrors.begin(), checkErrors.end());
        const auto gateErrors = verifyGateDelays(d_);
        errors_.insert(errors_.end(), gateErrors.begin(), gateErrors.end());
        const auto loadErrors = verifyLoadPoints(d_);
        errors_.insert(errors_.end(), loadErrors.begin(), loadErrors.end());
        checkNames();
        checkConstants();
        for (const auto& pattern : d_.patterns)
            checkValueType(pattern.value, "pattern value type");
        patterns_ = validatePatterns(d_);
        errors_.insert(errors_.end(), patterns_.errors.begin(), patterns_.errors.end());
        const auto nbaErrors = verifyNbaLayouts(d_);
        errors_.insert(errors_.end(), nbaErrors.begin(), nbaErrors.end());
        for (const auto& layout : d_.nbaLayouts)
            for (const auto type : layout.values) {
                checkValueType(type, "nba capture type");
                if (type.kind == TypeKind::Void || type.kind == TypeKind::Strength ||
                    (isIntegral(type) && type.width == 0))
                    error("nba capture type", "needs a nonvoid ordinary value type");
            }
        for (const auto& layout : d_.nbaLayouts)
            for (const auto& item : layout.targets) {
                if (item.valueless_by_exception()) continue;  // Reported by verifyNbaLayouts.
                std::visit(
                    [&](const auto& target) {
                        using T = std::decay_t<decltype(target)>;
                        if constexpr (std::is_same_v<T, NbaRefTarget> ||
                                      std::is_same_v<T, NbaRefBitsTarget>)
                            checkValueType(target.target, "nba reference target type");
                    },
                    item);
            }
        checkDump();
        checkDumpPorts();
        // Subroutines and processes start instances of these.
        for (const auto& process : d_.processes)
            if (const auto* property = propertyOf(process)) {
                const auto& operands = property->operands;
                const auto parts = propertyOperands(operands);
                if (parts.site == parts.clocks) continue;
                const auto& site = operands[parts.site];
                if (site.kind == Operand::Kind::Const && site.id < d_.constants.size() &&
                    !d_.constants[site.id].aWords.empty())
                    propertyOfSite_.try_emplace(d_.constants[site.id].aWords[0], property);
            }
        for (std::size_t i = 0; i < d_.subroutines.size(); ++i)
            checkSubroutine(d_.subroutines[i], static_cast<SubroutineId>(i));
        for (std::size_t i = 0; i < d_.processes.size(); ++i)
            checkProcess(d_.processes[i], static_cast<ProcessId>(i));
        checkWriteConflicts();
        return std::move(errors_);
    }

private:
    PatternValidation patterns_;
    ClassValidation classes_;
    const Design& d_;
    std::vector<VerifyError> errors_;
    std::map<std::string_view, DpiSignature> dpiSignatures_;
    // The concurrent properties that a site names (5.12).
    std::map<std::uint64_t, const Instr*> propertyOfSite_;

    static const Instr* propertyOf(const Process& p) {
        const auto* in = propertyDescriptor(p);
        return in && in->operands.size() >= 9 ? in : nullptr;
    }

    bool staticEvent(SlotId id) const {
        if (id.index() >= d_.slots.size()) return false;
        const Slot& s = d_.slot(id);
        return s.type.kind == TypeKind::Event && s.dims.empty() && s.subroutine == kNone;
    }

    // The samples that a property keeps until the global clock ticks (16.9.4):
    // each has storage of its own, which only the property writes.
    void keepSamples(std::set<SlotId>& targets) {
        const auto samples = targets;
        const auto whole = [&](const Operand& o) {
            return o.kind == Operand::Kind::Slot && o.id < d_.slots.size() && !o.lsb && !o.width &&
                   !o.firstElem && !o.numElems;
        };
        for (const auto& process : d_.processes) {
            const auto* property = propertyOf(process);
            if (property == nullptr) continue;
            const auto all = std::span(property->operands);
            const auto ops = all.subspan(propertyOperands(all).future);
            if (ops.empty()) continue;
            const auto bad = [&](const char* message) {
                error("concurrent property", message, property->loc);
            };
            if (ops.size() < 2 || ops.size() % 2 != 0 ||
                !std::ranges::all_of(ops.subspan(1), whole) || !staticEvent(ops[1].asSlot())) {
                bad("`future` needs a static event and pairs of whole slots");
                continue;
            }
            for (std::size_t i = 2; i < ops.size(); i += 2) {
                const auto from = ops[i].asSlot(), to = ops[i + 1].asSlot();
                const auto &source = d_.slot(from), &kept = d_.slot(to);
                if (!samples.contains(from) || !isIntegral(source.type))
                    bad("a concurrent property keeps an integral sample");
                if (kept.type != source.type || kept.dims != source.dims ||
                    kept.instance != process.instance || kept.kind != SlotKind::Var ||
                    kept.flags != 0 || kept.subroutine != kNone || kept.driverOf != kNone ||
                    kept.viewOf != kNone || kept.defaultInit || !targets.insert(to).second ||
                    std::ranges::any_of(d_.names, [&](const auto& name) {
                        return name.slot.index() < d_.slots.size() &&
                               physicalSlot(d_, name.slot) == to;
                    }))
                    bad("a kept sample needs private storage of the type of the sample");
            }
        }
    }

    void checkClocking() {
        std::set<SlotId> targets, events;
        std::set<SlotId> sources, outputs;
        for (const auto& block : d_.clockingBlocks) {
            const auto bad = [&](const char* message) {
                error("clocking block", message, block.loc);
            };
            const auto source = [&](SlotRange r) {
                if (!validSlotRange(d_, r)) return false;
                const auto& s = d_.slot(r.slot);
                return isIntegral(s.type) && s.dims.empty() && s.subroutine == kNone &&
                       r.firstElem == 0 && r.numElems <= 1;
            };
            if (block.instance.index() >= d_.instances.size()) bad("invalid instance");
            // All reads of a static evaluator must be live sources,
            // never another private sample (SIR_SPEC 5.13).
            const auto addReads = [&](const Subroutine& evaluator) {
                for (const auto& body : evaluator.blocks)
                    for (const auto& ins : body.instrs)
                        for (const auto& arg : ins.operands)
                            if (arg.kind == Operand::Kind::Slot && arg.id < d_.slots.size())
                                sources.insert(physicalSlot(d_, arg.asSlot()));
            };
            const auto checkTerm = [&](const auto& term) {
                if (!source(term.clock))
                    bad("invalid static integral clock source");
                else
                    sources.insert(physicalSlot(d_, term.clock.slot));
                if (static_cast<unsigned>(term.edge) > static_cast<unsigned>(Edge::Both))
                    bad("invalid clock edge");
                if (term.condition != kNone) {
                    if (term.condition.index() >= d_.subroutines.size() ||
                        d_.subroutine(term.condition).kind != SubroutineKind::ClockingSource ||
                        d_.subroutine(term.condition).returnType != u4(1) ||
                        d_.subroutine(term.condition).instance != block.instance) {
                        bad("clocking iff needs its instance's one-bit source evaluator");
                    } else {
                        addReads(d_.subroutine(term.condition));
                    }
                }
            };
            checkTerm(block);
            for (const auto& term : block.alternatives)
                checkTerm(term);
            if (block.event.index() >= d_.slots.size())
                bad("invalid block event");
            else {
                const auto& s = d_.slot(block.event);
                if (s.type.kind != TypeKind::Event || !s.dims.empty() || s.subroutine != kNone ||
                    s.instance != block.instance || !events.insert(block.event).second)
                    bad("block event must be distinct static event storage owned by the instance");
            }
            for (const auto& in : block.inputs) {
                if (in.target.index() >= d_.slots.size()) {
                    bad("invalid clocking input storage");
                    continue;
                }
                const auto& dst = d_.slot(in.target);
                if (in.expression != kNone) {
                    if (in.source != SlotRange{kNone} ||
                        in.expression.index() >= d_.subroutines.size()) {
                        bad("invalid clocking input expression");
                        continue;
                    }
                    const auto& evaluator = d_.subroutine(in.expression);
                    if (evaluator.kind != SubroutineKind::ClockingSource ||
                        evaluator.instance != block.instance || evaluator.returnType != dst.type)
                        bad("clocking input needs its instance's typed source evaluator");
                    addReads(evaluator);
                } else {
                    if (!source(in.source)) {
                        bad("invalid clocking input storage");
                        continue;
                    }
                    sources.insert(physicalSlot(d_, in.source.slot));
                    const auto& src = d_.slot(in.source.slot);
                    const auto width = in.source.width == 0 ? src.type.width : in.source.width;
                    if (dst.type.width != width || isFourState(src.type) != isFourState(dst.type) ||
                        (in.source.width == 0 && src.type != dst.type) ||
                        (in.source.width != 0 && isSigned(dst.type)))
                        bad("clockvar must have the source type");
                }
                if (!isIntegral(dst.type) || !dst.dims.empty() || (dst.flags & ~kObservable) != 0 ||
                    dst.kind != SlotKind::Var || dst.viewOf != kNone || dst.driverOf != kNone ||
                    dst.subroutine != kNone || dst.instance != block.instance ||
                    !targets.insert(in.target).second)
                    bad("clockvar must be distinct typed variable storage owned by the instance");
            }
            for (const auto& out : block.outputs) {
                const auto& r = out.target;
                if (!validSlotRange(d_, r)) {
                    error("clocking block", "invalid clocking output storage", out.loc);
                    continue;
                }
                const auto& t = d_.slot(r.slot);
                if (!isIntegral(t.type) || !t.dims.empty() || t.kind != SlotKind::Var ||
                    t.subroutine != kNone || t.viewOf != kNone || t.driverOf != kNone ||
                    r.firstElem != 0 || r.numElems > 1)
                    error("clocking block",
                          "clocking output must be static integral variable storage", out.loc);
                outputs.insert(physicalSlot(d_, r.slot));
            }
        }
        for (const auto& input : d_.sampledInputs) {
            const auto bad = [&](const char* message) { error("sampled input", message); };
            const auto& r = input.source;
            if (input.instance.index() >= d_.instances.size()) bad("invalid instance");
            const TypeEntry* container = nullptr;
            if (r.slot.index() < d_.slots.size()) {
                const auto& slot = d_.slot(r.slot);
                const auto t = slot.type;
                if (slot.dims.empty() && isContainer(t) && t.detail.index() < d_.types.size()) {
                    const auto& row = d_.typeEntry(t.detail);
                    if (!row.fixedRow && isIntegral(row.value)) container = &row;
                }
            }
            const auto valued = [](Type t) { return isIntegral(t) || isReal(t); };
            if (!validSlotRange(d_, r) || (!container && !valued(d_.slot(r.slot).type)) ||
                r.firstElem != 0 || r.numElems > 1 ||
                (!d_.slot(r.slot).dims.empty() &&
                 (r.numElems != 0 || r.lsb != 0 || r.width != 0))) {
                bad("invalid packed source");
                continue;
            }
            const auto physical = physicalSlot(d_, r.slot);
            sources.insert(physical);
            if (input.sourceDeclaration >= d_.names.size() ||
                d_.names[input.sourceDeclaration].slot.index() >= d_.slots.size() ||
                physicalSlot(d_, d_.names[input.sourceDeclaration].slot) != physical)
                bad("source declaration differs from sampled storage");
            const auto base = d_.slot(r.slot).type;
            const auto type = r.width == 0 ? base : isFourState(base) ? u4(r.width) : u2(r.width);
            if (input.initial.index() >= d_.constants.size() ||
                d_.constant(input.initial).type != type)
                bad("invalid typed default sample");
            const auto& source = d_.slot(r.slot);
            if (container) {
                if (source.type.kind == TypeKind::Assoc && !input.elementInitials.empty())
                    bad("a sampled associative array starts empty");
                if ((container->maxElements &&
                     input.elementInitials.size() > container->maxElements) ||
                    std::ranges::any_of(input.elementInitials, [&](ConstId id) {
                        return id.index() >= d_.constants.size() ||
                               d_.constant(id).type != container->value;
                    }))
                    bad("invalid container default samples");
            } else if (!input.elementInitials.empty() &&
                       (source.dims.empty() ||
                        input.elementInitials.size() != elementCount(source) ||
                        input.elementInitials.front() != input.initial ||
                        std::ranges::any_of(input.elementInitials, [&](ConstId id) {
                            return id.index() >= d_.constants.size() ||
                                   d_.constant(id).type != type;
                        })))
                bad("invalid array default samples");
            const auto destination = [&](SlotId id) {
                if (id.index() >= d_.slots.size()) {
                    bad("invalid sample destination");
                    return;
                }
                const auto& dst = d_.slot(id);
                if (dst.type != type || dst.dims != source.dims || dst.instance != input.instance ||
                    dst.kind != SlotKind::Var || dst.flags != 0 || dst.subroutine != kNone ||
                    dst.driverOf != kNone || dst.viewOf != kNone || dst.defaultInit ||
                    !targets.insert(id).second ||
                    std::ranges::any_of(d_.names, [&](const auto& name) {
                        return name.slot.index() < d_.slots.size() &&
                               physicalSlot(d_, name.slot) == id;
                    }))
                    bad("sample destination must be private typed storage owned by the instance");
            };
            destination(input.current);
            if (input.clock.has_value()) {
                const auto& clock = *input.clock;
                destination(clock.previous);
                for (const auto slot : clock.earlier)
                    destination(slot);
                const auto checkTerm = [&](const auto& term) {
                    if (term.guards.size() > 2) bad("too many history clock conditions");
                    for (const auto id : term.guards) {
                        if (id.index() >= d_.subroutines.size()) {
                            bad("invalid history guard");
                            continue;
                        }
                        const auto& guard = d_.subroutine(id);
                        if (guard.kind != SubroutineKind::Guard ||
                            guard.instance != input.instance || !width1(guard.returnType))
                            bad("history needs a one-bit guard of its instance");
                        for (const auto& block : guard.blocks)
                            for (const auto& ins : block.instrs) {
                                if (!staticIntegralConditionOp(ins.op))
                                    bad("history guard must be a static integral condition");
                                for (const auto& arg : ins.operands) {
                                    if (arg.kind == Operand::Kind::Frame)
                                        bad("history guard cannot use a waiting frame");
                                    if (arg.kind != Operand::Kind::Slot) continue;
                                    if (arg.id >= d_.slots.size() ||
                                        !isIntegral(d_.slot(arg.asSlot()).type) ||
                                        d_.slot(arg.asSlot()).subroutine != kNone)
                                        bad("history guard needs static integral storage");
                                    else
                                        sources.insert(physicalSlot(d_, arg.asSlot()));
                                }
                            }
                    }
                    const auto& c = term.range;
                    if (events.contains(c.slot) || staticEvent(c.slot)) {
                        if (term.edge != Edge::Any || c != SlotRange{c.slot})
                            bad("history needs a whole unqualified event");
                        return;
                    }
                    if (!validSlotRange(d_, c) || !isIntegral(d_.slot(c.slot).type) ||
                        !d_.slot(c.slot).dims.empty() || c.firstElem != 0 || c.numElems > 1 ||
                        static_cast<unsigned>(term.edge) > static_cast<unsigned>(Edge::Both))
                        bad("invalid static packed history clock");
                    else
                        sources.insert(physicalSlot(d_, c.slot));
                };
                checkTerm(clock);
                for (const auto& term : clock.alternatives)
                    checkTerm(term);
            }
        }
        keepSamples(targets);
        targets.insert(events.begin(), events.end());
        for (const auto output : outputs)
            if (targets.contains(output))
                error("clocking block", "a clocking output cannot be a clockvar or a sample");
        for (const auto target : targets) {
            if (sources.contains(target))
                error("clocking block", "clockvar cannot be a sampling source");
            for (const auto& process : d_.processes)
                for (const auto& write : process.writes)
                    if (write.slot.index() < d_.slots.size() &&
                        physicalSlot(d_, write.slot) == target)
                        error("clocking block", "clockvar is read-only to procedures");
            for (const auto& sub : d_.subroutines)
                for (const auto& block : sub.blocks)
                    for (const auto& in : block.instrs)
                        if (writesSlot(in.op) && !in.operands.empty() &&
                            in.operands.front().kind == Operand::Kind::Slot &&
                            in.operands.front().id < d_.slots.size() &&
                            physicalSlot(d_, SlotId{in.operands.front().id}) == target)
                            error("clocking block", "clockvar is read-only to subroutines");
        }
    }

    void error(std::string where, std::string message, SourceLoc loc = {}) {
        errors_.push_back({std::move(where), std::move(message), loc});
    }

    static std::string processWhere(ProcessId i) { return "process @" + std::to_string(i.index()); }
    static std::string subroutineWhere(SubroutineId i) {
        return "subroutine @" + std::to_string(i.index());
    }

    bool typeRefOk(TypeId t) const { return t == kNone || t.index() < d_.types.size(); }
    bool enumElementOk(TypeId declared, Type element) const {
        return declared == kNone || declared.index() >= d_.types.size() ||
               d_.types[declared.index()].kind != TypeEntryKind::Enum ||
               d_.types[declared.index()].value == element;
    }

    const Type* containerElement(Type t) const {
        if (!isContainer(t) || t.width != 0 || containerValueType(d_, t.detail) != t)
            return nullptr;
        return &d_.types[t.detail.index()].value;
    }
    bool matchingContainerElements(Type a, Type b) const {
        const auto* x = containerElement(a);
        const auto* y = containerElement(b);
        // Copy the entries, keeping the destination's own default (7.9.9).
        // A nested container still has to agree at every level.
        if (a.kind == TypeKind::Assoc || b.kind == TypeKind::Assoc)
            return x && y && a.kind == b.kind &&
                   d_.typeEntry(a.detail).keyParts == d_.typeEntry(b.detail).keyParts &&
                   equivalentRows(d_.typeEntry(a.detail).fixedRow,
                                  d_.typeEntry(b.detail).fixedRow) &&
                   equivalentValueTypes(d_, *x, *y);
        return x && y &&
               equivalentRows(d_.typeEntry(a.detail).fixedRow, d_.typeEntry(b.detail).fixedRow) &&
               d_.typeEntry(a.detail).fixedSize == d_.typeEntry(b.detail).fixedSize &&
               sameConstant(d_, d_.typeEntry(a.detail).elementDefault,
                            d_.typeEntry(b.detail).elementDefault) &&
               equivalentValueTypes(d_, *x, *y);
    }
    void checkValueType(Type t, const std::string& where, SourceLoc loc = {},
                        bool strengthSsa = false) {
        if (t.readOnlyRef && (t.kind != TypeKind::Ref || t.object == kNone))
            error(where, "read-only reference permission needs a typed class ref", loc);
        if (isClass(t) || (t.kind == TypeKind::Ref && t.object != kNone)) {
            if (t.width != 0 || t.detail != kNone || t.object.index() >= d_.classes.size())
                error(where, "class value or ref needs its class descriptor", loc);
            return;
        }
        if (t.object != kNone) error(where, "only class values and refs carry a class view", loc);
        if (t.kind == TypeKind::Strength) {
            if (!strengthSsa) error(where, "strength is SSA-only metadata", loc);
            if (t.width == 0 || t.detail != kNone)
                error(where, "strength needs positive width and no descriptor", loc);
            return;
        }
        if (t.kind == TypeKind::VirtualInterface) {
            if (t.detail.index() >= d_.interfaces.size() || t.width != 0)
                error(where, "invalid virtual interface specialization", loc);
            return;
        }
        if (static_cast<unsigned>(t.kind) > static_cast<unsigned>(TypeKind::VirtualInterface)) {
            error(where, "unknown value type", loc);
            return;
        }
        if (isContainer(t)) {
            if (!containerElement(t))
                error(where, "container type needs its matching descriptor", loc);
        } else if (t.detail != kNone) {
            if (t.kind != TypeKind::Ref || t.width != 0 ||
                containerValueType(d_, t.detail).kind == TypeKind::Void)
                error(where, "only container values and refs may name a container descriptor", loc);
        }
    }

    void checkInterfaces() {
        std::set<InstanceId> seen;
        for (const auto& iface : d_.interfaces) {
            if (iface.definition.empty() || iface.specialization.empty())
                error("virtual interface", "missing interface specialization");
            for (const auto id : iface.instances)
                if (id.index() >= d_.instances.size() || !seen.insert(id).second ||
                    d_.instance(id).definition != iface.definition)
                    error("virtual interface", "invalid or duplicate concrete instance");
            std::set<std::string> members;
            for (const auto& m : iface.members) {
                // Members of the types a static reference supports in one
                // slot (SIR_SPEC.md 3.2.3).
                const bool shape =
                    (isIntegral(m.type) && m.type.width != 0) || m.type.kind == TypeKind::Real ||
                    m.type.kind == TypeKind::ShortReal || m.type.kind == TypeKind::String ||
                    m.type.kind == TypeKind::Event || isClass(m.type) || isContainer(m.type);
                if (!shape || m.name.empty() || !members.insert(m.name).second ||
                    m.slots.size() != iface.instances.size()) {
                    error("virtual interface", "invalid member shape");
                    continue;
                }
                for (std::size_t i = 0; i < m.slots.size(); ++i) {
                    const auto slot = m.slots[i];
                    const auto id = iface.instances[i];
                    if (slot.index() >= d_.slots.size() || id.index() >= d_.instances.size() ||
                        d_.slot(slot).type != m.type ||
                        !std::ranges::equal(d_.slot(slot).dims, d_.slot(m.slots.front()).dims,
                                            [](const ArrayDim& a, const ArrayDim& b) {
                                                return a.left == b.left && a.right == b.right;
                                            })) {
                        error("virtual interface", "invalid member storage");
                        continue;
                    }
                    const auto path = d_.instance(id).scopeName + "." + m.name;
                    if (!std::ranges::any_of(d_.names, [&](const auto& n) {
                            return n.path == path && n.slot.index() < d_.slots.size() &&
                                   physicalSlot(d_, n.slot) == physicalSlot(d_, slot);
                        }))
                        error("virtual interface",
                              "slot differs from the instance member declaration");
                }
            }
        }
    }
    void checkInstances() {
        for (std::size_t i = 0; i < d_.instances.size(); ++i) {
            const InstanceKind kind = d_.instances[i].kind;
            if (kind != InstanceKind::Module && kind != InstanceKind::Package &&
                kind != InstanceKind::Unit && !isReactive(kind))
                error("instance " + std::to_string(i), "invalid instance kind");
            const InstanceId p = d_.instances[i].parent;
            if (p != kNone && p.index() >= i)
                error("instance " + std::to_string(i), "parent must come before the child");
        }
    }

    void checkCodePoints() {
        if (d_.codeKinds.empty()) {
            if (!d_.codeScopes.empty() || !d_.codePoints.empty() || !d_.codeToggles.empty() ||
                !d_.codeExpressions.empty() || !d_.codeFsms.empty() || !d_.codeAssertions.empty())
                error("code coverage", "missing selection");
            return;
        }
        const bool line = std::ranges::contains(d_.codeKinds, std::string_view{"line"});
        const bool branch = std::ranges::contains(d_.codeKinds, std::string_view{"branch"});
        std::vector<std::string> kinds;
        if (line) kinds.emplace_back("line");
        if (branch) kinds.emplace_back("branch");
        const bool toggle = std::ranges::contains(d_.codeKinds, std::string_view{"toggle"});
        if (toggle) kinds.emplace_back("toggle");
        const bool expression = std::ranges::contains(d_.codeKinds, std::string_view{"expression"});
        if (expression) kinds.emplace_back("expression");
        const bool fsm = std::ranges::contains(d_.codeKinds, std::string_view{"fsm"});
        if (fsm) kinds.emplace_back("fsm");
        const bool assertion = std::ranges::contains(d_.codeKinds, std::string_view{"assertion"});
        if (assertion) kinds.emplace_back("assertion");
        if (kinds != d_.codeKinds) error("code coverage", "invalid kinds");
        const auto scopes = selectCodeScopes(d_, d_.codeScopes);
        if (!scopes.error.empty() || scopes.roots != d_.codeScopes)
            error("code coverage", "invalid scope roots");
        std::set<std::string_view> selected;
        for (std::size_t i = 0; i < d_.instances.size(); ++i)
            if (scopes.selected[i] && (d_.instances[i].scopeName.empty() ||
                                       !selected.insert(d_.instances[i].scopeName).second))
                error("code coverage", "missing or ambiguous instance path");
        using Key = std::tuple<std::string_view, std::string_view, std::uint32_t, std::uint32_t,
                               std::uint32_t>;
        std::map<Key, std::size_t> next;
        for (std::size_t i = 0; i < d_.codePoints.size(); ++i) {
            const auto& p = d_.codePoints[i];
            const auto where = "code point " + std::to_string(i);
            if (p.loc.file >= d_.sources.size() || !p.loc.line || !p.loc.column)
                error(where, "invalid source position");
            if (next[{p.kind, p.instance, p.loc.file, p.loc.line, p.loc.column}]++ != p.ordinal)
                error(where, "invalid ordinal");
            const bool outside = p.instance.empty();
            if ((outside != (p.reason == "no-instance")) ||
                (!outside && !selected.contains(p.instance)))
                error(where, "invalid instance");
            if (p.kind == "line" && line) {
                if (!p.arm.empty() || (!outside && !p.reason.empty() && p.reason != "continuous" &&
                                       p.reason != "initializer"))
                    error(where, "invalid statement point");
            } else if (p.kind == "branch" && branch) {
                const bool item = !p.arm.empty() && (p.arm.size() == 1 || p.arm[0] != '0') &&
                                  p.arm.find_first_not_of("0123456789") == std::string::npos;
                const bool loop = p.reason == "loop" || (outside && p.arm.empty());
                if (loop ? !p.arm.empty()
                         : ((!outside && !p.reason.empty() && p.reason != "constant-folded") ||
                            (!item && p.arm != "true" && p.arm != "false" && p.arm != "default")))
                    error(where, "invalid decision point");
            } else if (p.kind == "toggle" && toggle) {
                if (!p.reason.empty() &&
                    (!p.arm.empty() ||
                     (!outside && p.reason != "automatic" && p.reason != "unpacked" &&
                      p.reason != "non-integral" && p.reason != "no-storage")))
                    error(where, "invalid unmeasured toggle");
            } else if (p.kind == "expression" && expression) {
                if (!p.reason.empty() && p.reason != "constant" &&
                    (!p.arm.empty() ||
                     (!outside && p.reason != "constant-folded" && p.reason != "timing-control")))
                    error(where, "invalid unmeasured expression");
            } else if (p.kind == "fsm" && fsm) {
                if (outside ||
                    (!p.reason.empty() &&
                     (!p.arm.empty() ||
                      (p.reason != "array" && p.reason != "mixed" && p.reason != "partial" &&
                       p.reason != "computed" && p.reason != "no-self" && p.reason != "one-value" &&
                       p.reason != "no-state" && p.reason != "no-storage"))))
                    error(where, "invalid unmeasured FSM");
            } else if (p.kind == "assertion" && assertion) {
                if (outside && !p.arm.empty()) error(where, "invalid unmeasured assertion");
            } else
                error(where, "unselected kind");
        }
        checkToggleBindings();
        checkExpressionBindings();
        checkFsmBindings();
        checkAssertionBindings();
    }

    // The measured rows come in sixes, one for each count of an assertion; a
    // site counts at the first of six, and several sites can be one assertion.
    void checkAssertionBindings() {
        std::set<std::uint32_t> firsts;
        for (std::size_t i = 0; i < d_.codePoints.size(); ++i) {
            const auto& first = d_.codePoints[i];
            if (first.kind != "assertion" || !first.reason.empty()) continue;
            for (std::size_t k = 0; k < kAssertionArms.size(); ++k) {
                const auto* p = i + k < d_.codePoints.size() ? &d_.codePoints[i + k] : nullptr;
                if (p == nullptr || p->kind != "assertion" || !p->reason.empty() ||
                    p->arm != kAssertionArms[k] || p->instance != first.instance ||
                    p->loc.file != first.loc.file || p->loc.line != first.loc.line ||
                    p->loc.column != first.loc.column) {
                    error("code coverage", "invalid assertion point sequence");
                    return;
                }
            }
            firsts.insert(static_cast<std::uint32_t>(i));
            i += kAssertionArms.size() - 1;
        }
        for (std::size_t i = 0; i < d_.codeAssertions.size(); ++i) {
            const auto& a = d_.codeAssertions[i];
            if (a.site >= d_.assertionSites.size() || !firsts.contains(a.first) ||
                (i != 0 && d_.codeAssertions[i - 1].site >= a.site)) {
                error("code coverage", "invalid assertion binding");
                return;
            }
        }
    }

    void checkCoverageDefinitions() {
        std::set<InstanceId> known;
        const auto& definitions = d_.coverageDefinitions;
        for (std::size_t i = 0; i < definitions.size(); ++i) {
            const auto& definition = definitions[i];
            const auto where = "coverage definition " + std::to_string(i);
            if (definition.name.empty() || (i != 0 && definitions[i - 1].name >= definition.name))
                error(where, "the names must ascend");
            for (std::size_t k = 0; k < definition.instances.size(); ++k) {
                const auto id = definition.instances[k];
                if (id.index() >= d_.instances.size() ||
                    (k != 0 && definition.instances[k - 1] >= id) || !known.insert(id).second)
                    error(where, "invalid instance");
            }
        }
    }

    void checkFsmBindings() {
        std::size_t pos = 0;
        const auto advance = [&] {
            while (pos < d_.codePoints.size()) {
                const auto& p = d_.codePoints[pos];
                if (p.kind == "fsm" && p.reason.empty()) break;
                ++pos;
            }
        };
        std::set<SlotId> bound;
        for (const auto& f : d_.codeFsms) {
            advance();
            const bool whole = f.parts.empty();
            if (pos != f.first ||
                (whole ? f.slot.index() >= d_.slots.size() || !bound.insert(f.slot).second
                       : f.slot != kNone)) {
                error("code coverage", "invalid FSM binding");
                return;
            }
            const auto parts = fsmParts(d_, f);
            const auto n = f.states.size();
            std::uint64_t bits = 0;
            bool storage = true, four = false;
            for (const auto& part : parts) {
                if (part.slot.index() >= d_.slots.size()) {
                    error("code coverage", "invalid FSM part");
                    return;
                }
                const auto& slot = d_.slot(part.slot);
                storage = storage && isIntegral(slot.type) && slot.kind == SlotKind::Var &&
                          slot.dims.empty() && slot.driverOf == kNone &&
                          slot.instance.index() < d_.instances.size() &&
                          slot.instance == d_.slot(parts.front().slot).instance &&
                          part.width != 0 && part.width <= slot.type.width &&
                          part.offset <= slot.type.width - part.width;
                four = four || isFourState(slot.type);
                bits += part.width;
            }
            const auto width =
                static_cast<std::uint32_t>(std::min<std::uint64_t>(bits, UINT32_MAX));
            if (!storage || bits >= UINT32_MAX || n == 0 || f.unknown != four ||
                f.other != (width >= 32 || n < (UINT32_C(1) << width))) {
                error("code coverage", "invalid FSM storage or flags");
                return;
            }
            // Bound each part before indexing a row or following the state ids.
            const auto available =
                std::min<std::size_t>(d_.codePoints.size() - pos, UINT32_MAX - f.first);
            if (n > available || f.arcs.size() > available - n ||
                available - n - f.arcs.size() < 1U + f.other + f.unknown) {
                error("code coverage", "invalid FSM row range");
                return;
            }
            const std::vector<std::uint64_t>* previous = nullptr;
            for (const auto id : f.states) {
                if (id.index() >= d_.constants.size()) {
                    error("code coverage", "invalid FSM state index");
                    return;
                }
                const auto& state = d_.constant(id);
                const auto& bits = state.aWords;
                if (!isIntegral(state.type) || state.type.width != width ||
                    bits.size() != integralWords(width) ||
                    std::ranges::any_of(state.bWords, [](auto b) { return b != 0; }) ||
                    (previous && !std::lexicographical_compare(previous->rbegin(), previous->rend(),
                                                               bits.rbegin(), bits.rend()))) {
                    error("code coverage", "invalid or unordered FSM state");
                    return;
                }
                previous = &bits;
            }
            for (std::size_t i = 0; i < f.arcs.size(); ++i) {
                const auto& arc = f.arcs[i];
                if (arc.from >= n || arc.to >= n || arc.from == arc.to ||
                    (i && !(f.arcs[i - 1] < arc))) {
                    error("code coverage", "invalid or unordered FSM arc");
                    return;
                }
            }
            const auto& at = d_.codePoints[pos].loc;
            const auto& path = d_.instance(d_.slot(parts.front().slot).instance).scopeName;
            for (const auto& arm : fsmRows(d_, f)) {
                const auto& row = d_.codePoints[pos++];
                if (row.kind != "fsm" || !row.reason.empty() || row.instance != path ||
                    row.loc.file != at.file || row.loc.line != at.line ||
                    row.loc.column != at.column || row.arm != arm) {
                    error("code coverage", "invalid FSM point sequence");
                    return;
                }
            }
        }
        advance();
        if (pos != d_.codePoints.size()) error("code coverage", "unbound FSM point");
    }

    void checkExpressionBindings() {
        std::size_t pos = 0;
        const auto advance = [&] {
            while (pos < d_.codePoints.size()) {
                const auto& p = d_.codePoints[pos];
                if (p.kind == "expression" && (p.reason.empty() || p.reason == "constant")) break;
                ++pos;
            }
        };
        for (const auto& binding : d_.codeExpressions) {
            advance();
            const auto skips = expressionSkips(binding.shape);
            if (!skips || skips->size() != binding.terms.size() ||
                std::ranges::all_of(binding.terms, &CodeTerm::constant)) {
                error("code coverage", "invalid expression shape or term count");
                return;
            }
            for (std::size_t i = 0; i < skips->size(); ++i)
                if ((*skips)[i] != binding.terms[i].maySkip) {
                    error("code coverage", "invalid short-circuit flag");
                    return;
                }
            if (pos != binding.first || binding.terms.size() > d_.codePoints.size() - pos) {
                error("code coverage", "invalid expression binding");
                return;
            }
            const auto rows = expressionRows(binding.terms);
            if (rows.size() > d_.codePoints.size() - pos ||
                rows.size() > UINT32_MAX - binding.first) {
                error("code coverage", "invalid expression row range");
                return;
            }
            const auto& first = d_.codePoints[pos];
            for (const auto& row : rows) {
                const auto& point = d_.codePoints[pos++];
                if (point.kind != "expression" || point.instance != first.instance ||
                    point.loc.file != first.loc.file || point.loc.line != first.loc.line ||
                    point.loc.column != first.loc.column || point.arm != row.arm ||
                    point.reason != row.reason) {
                    error("code coverage", "invalid expression row");
                    return;
                }
            }
        }
        advance();
        if (pos != d_.codePoints.size()) error("code coverage", "missing expression binding");
    }

    // Walk both ordered lists once. The first measured row after a binding
    // must start the next binding, even when other kinds occur in between.
    void checkToggleBindings() {
        std::size_t pos = 0;
        const auto advance = [&] {
            while (pos < d_.codePoints.size()) {
                const auto& point = d_.codePoints[pos];
                if (point.kind == "toggle" && point.reason.empty()) break;
                ++pos;
            }
        };
        for (const auto& item : d_.codeToggles) {
            advance();
            if (pos != item.first || item.slot.index() >= d_.slots.size()) {
                error("code coverage", "invalid toggle binding");
                return;
            }
            const auto& slot = d_.slot(item.slot);
            const auto width = slot.type.width;
            if (!isIntegral(slot.type) || !width || !slot.dims.empty() || slot.driverOf != kNone ||
                slot.instance.index() >= d_.instances.size() ||
                width > (d_.codePoints.size() - pos) / 2 || width > (UINT32_MAX - item.first) / 2) {
                error("code coverage", "invalid toggle slot or range");
                return;
            }
            const auto& path = d_.codePoints[pos].instance;
            // Collapsed net ports can name storage belonging to a different
            // instance. The name table records the inner port in that case.
            if (path != d_.instance(slot.instance).scopeName &&
                !std::ranges::any_of(d_.names, [&](const NameEntry& alias) {
                    const auto dot = alias.path.rfind('.');
                    return alias.slot == item.slot && dot == path.size() &&
                           alias.path.starts_with(path);
                })) {
                error("code coverage", "toggle instance does not own the signal");
                return;
            }
            const auto& at = d_.codePoints[pos].loc;
            for (std::uint32_t bit = 0; bit < width; ++bit) {
                for (const auto* prefix : {"rise@", "fall@"}) {
                    const auto& p = d_.codePoints[pos++];
                    if (p.kind != "toggle" || !p.reason.empty() || p.instance != path ||
                        p.loc.file != at.file || p.loc.line != at.line ||
                        p.loc.column != at.column || p.arm != prefix + std::to_string(bit)) {
                        error("code coverage", "invalid toggle point sequence");
                        return;
                    }
                }
            }
        }
        advance();
        if (pos != d_.codePoints.size()) error("code coverage", "unbound toggle point");
    }

    // Rule 10: the type table.
    void checkTypes() {
        for (std::size_t i = 0; i < d_.types.size(); ++i) {
            const TypeEntry& t = d_.types[i];
            const std::string where = "type !" + std::to_string(i);
            checkValueType(t.value, where);
            checkOwnData(t, where);
            checkElementDefault(t, where);
            for (const Field& f : t.fields)
                if (!typeRefOk(f.type)) error(where, "field type out of range");
            switch (t.kind) {
                case TypeEntryKind::Enum: {
                    if (!isIntegral(t.value)) error(where, "enum base type is not integral");
                    if (t.items.empty()) error(where, "enum has no items");
                    std::set<std::string> names;
                    for (const EnumItem& item : t.items) {
                        if (!names.insert(item.name).second)
                            error(where, "enum item name is not unique");
                        if (item.value.index() >= d_.constants.size() ||
                            d_.constant(item.value).type != t.value)
                            error(where, "enum item value does not have the base type");
                    }
                    break;
                }
                case TypeEntryKind::PackedStruct:
                case TypeEntryKind::PackedUnion:
                    if (!isIntegral(t.value)) error(where, "packed type is not integral");
                    for (const Field& f : t.fields) {
                        if (f.width == 0 || f.lsb + f.width > t.value.width ||
                            f.lsb + f.width < f.lsb)
                            error(where, "field is outside the vector");
                        if (t.kind == TypeEntryKind::PackedUnion && f.lsb != 0)
                            error(where, "union field does not start at bit 0");
                    }
                    break;
                case TypeEntryKind::UnpackedStruct:
                    if (t.fields.empty()) error(where, "struct has no members");
                    break;
                case TypeEntryKind::Array:
                    if (t.dims.empty()) error(where, "array has no dimensions");
                    if (!typeRefOk(t.element)) error(where, "element type out of range");
                    break;
                case TypeEntryKind::Assoc: {
                    if (t.keyParts.empty() ||
                        (!isIntegral(t.value) && !isReal(t.value) && !isString(t.value) &&
                         t.value.kind != TypeKind::Chandle && !isClass(t.value) &&
                         !(t.value.kind == TypeKind::VirtualInterface &&
                           t.value.detail.index() < d_.interfaces.size()) &&
                         !(isContainer(t.value) && t.value.detail.index() < i))) {
                        error(where, "invalid associative key or element type");
                        break;
                    }
                    checkFixedRow(t, where);
                    bool printed = true;
                    for (const auto part : t.keyParts) {
                        checkValueType(part, where);
                        if (!isKeyPart(part) || (isIntegral(part) && part.width == 0) ||
                            (isContainer(part) && part.detail.index() >= i))
                            error(where, "invalid associative key component");
                        printed = printed && part.kind != TypeKind::Event &&
                                  part.kind != TypeKind::Chandle;
                    }
                    // A class key has no pattern layout, and neither has a key
                    // with a value that no format prints (SIR_SPEC.md 5.8).
                    if (t.keyLayout == kNone) {
                        if (printed && !(t.keyParts.size() == 1 && isClass(t.keyParts[0])))
                            error(where, "invalid associative key or element type");
                        break;
                    }
                    if (!printed || (t.keyParts.size() == 1 && isClass(t.keyParts[0])))
                        error(where, "a class key has no pattern layout");
                    if (t.keyLayout.index() >= d_.patterns.size())
                        error(where, "invalid associative key or element type");
                    else if (patternKeyParts(d_, t.keyLayout) != t.keyParts)
                        error(where, "associative key layout differs from its fields");
                    break;
                }
                case TypeEntryKind::Udp: checkUdp(t, where); break;
                case TypeEntryKind::DynArray:
                case TypeEntryKind::Queue: {
                    checkFixedRow(t, where);
                    const Type e = t.value;
                    const bool scalar = (isIntegral(e) && e.width != 0) || isReal(e) ||
                                        e.kind == TypeKind::String || e.kind == TypeKind::Chandle ||
                                        isClass(e) ||
                                        (e.kind == TypeKind::VirtualInterface &&
                                         e.detail.index() < d_.interfaces.size());
                    if ((!scalar && !containerElement(e)) || (!isIntegral(e) && e.width != 0))
                        error(where, "container element must be an implemented value type");
                    if (isContainer(e) && e.detail.index() >= i)
                        error(where, "nested container descriptor must precede its parent");
                    if (t.fixedSize != 0 && (t.fixedRow || t.elementDefault != kNone))
                        error(where, "a dynamic array of a fixed size holds single values");
                    break;
                }
                default: error(where, "unknown type table kind"); break;
            }
        }
    }

    /// The fixed-size array that each element of a container is (SIR_SPEC 5.8).
    void checkFixedRow(const TypeEntry& t, const std::string& where) {
        const auto& row = t.fixedRow;
        if (!row) return;
        checkValueType(row->leaf, where);
        const auto count =
            static_cast<std::uint64_t>(std::abs(std::int64_t{row->left} - row->right)) + 1;
        if (!isIntegral(row->leaf) || row->leaf.width == 0 || !isIntegral(t.value) ||
            isSigned(t.value) || isFourState(t.value) != isFourState(row->leaf) ||
            count * row->leaf.width != t.value.width)
            error(where, "invalid fixed container row width or leaf type");
        if (row->dims.empty()) return;
        std::uint64_t leaves = 1;
        for (const auto& d : row->dims) {
            const auto size =
                static_cast<std::uint64_t>(std::abs(std::int64_t{d.left} - d.right)) + 1;
            if (size > count / leaves)
                return error(where, "invalid fixed container row dimensions");
            leaves *= size;
        }
        if (row->dims.size() < 2 || row->left != 0 || row->right < 0 || leaves != count)
            error(where, "invalid fixed container row dimensions");
    }

    /// Only fields of the selected record kind can survive interchange (SIR_SPEC 4.3, 9).
    void checkOwnData(const TypeEntry& t, const std::string& where) {
        const auto omitted = [&](auto field) { return !typeEntryWrites(t.kind, field); };
        if (t.value != voidType() && omitted(&TypeEntry::value))
            error(where, "struct, array and UDP rows have no value type");
        if (t.maxElements != 0 && omitted(&TypeEntry::maxElements))
            error(where, "only a queue descriptor has a capacity");
        if (t.fixedSize != 0 && omitted(&TypeEntry::fixedSize))
            error(where, "only a dynamic array descriptor has a fixed size");
        if (t.elementDefault != kNone && omitted(&TypeEntry::elementDefault))
            error(where, "only a container descriptor has an element default");
        if (t.userDefault && omitted(&TypeEntry::userDefault))
            error(where, "only an associative descriptor has a user default");
        if ((t.keyLayout != kNone && omitted(&TypeEntry::keyLayout)) ||
            (!t.keyParts.empty() && omitted(&TypeEntry::keyParts)) ||
            (t.fixedRow && omitted(&TypeEntry::fixedRow)) ||
            (!t.items.empty() && omitted(&TypeEntry::items)) ||
            (!t.fields.empty() && omitted(&TypeEntry::fields)) ||
            (t.element != kNone && omitted(&TypeEntry::element)) ||
            (!t.dims.empty() && omitted(&TypeEntry::dims)) ||
            (t.inputs != 0 && omitted(&TypeEntry::inputs)) ||
            (t.sequential && omitted(&TypeEntry::sequential)) ||
            (!t.rows.empty() && omitted(&TypeEntry::rows)) ||
            (t.initial != 'x' && omitted(&TypeEntry::initial))) {
            const bool container =
                t.kind == TypeEntryKind::DynArray || t.kind == TypeEntryKind::Queue;
            error(where, container ? "container descriptor has unrelated aggregate data"
                                   : "row holds data of another kind of row");
        }
    }

    /// The element default of a container row (SIR_SPEC.md 4.3): held by the innermost row, a
    /// constant of exactly its element value type, integral, real, shortreal or string, held only
    /// where it changes an element: unlike the type's default, or of a four-state element.
    void checkElementDefault(const TypeEntry& t, const std::string& where) {
        if (t.elementDefault == kNone || !typeEntryWrites(t.kind, &TypeEntry::elementDefault))
            return;
        const Type e = t.value;
        if (isContainer(e)) {
            error(where, "a container of containers has no element default");
            return;
        }
        if (t.elementDefault.index() >= d_.constants.size()) {
            error(where, "element default out of range");
            return;
        }
        const Constant& c = d_.constant(t.elementDefault);
        if (c.type != e) {
            error(where, "element default does not have the element type");
            return;
        }
        if (!(isIntegral(e) && e.width != 0) && !isReal(e) && e.kind != TypeKind::String) {
            error(where, "element default must be integral, real, shortreal or string");
            return;
        }
        const bool redundant =
            e.kind == TypeKind::String
                ? c.bytes.empty()
                : !isFourState(e) && std::ranges::all_of(c.aWords, [](auto w) { return w == 0; });
        if (redundant) error(where, "element default equals the default of its type");
    }

    /// A UDP table (SIR_SPEC.md 4.3): rows of one symbol of table 29-1 per
    /// input, at most one edge, a state symbol exactly when sequential.
    void checkUdp(const TypeEntry& t, const std::string& where) {
        if (t.inputs == 0) error(where, "a UDP needs at least one input");
        if (t.initial != '0' && t.initial != '1' && t.initial != 'x')
            error(where, "initial state must be 0, 1 or x");
        const auto level = [](char c) {
            return c == '0' || c == '1' || c == 'x' || c == '?' || c == 'b';
        };
        for (const UdpRow& r : t.rows) {
            std::uint32_t fields = 0;
            std::uint32_t edges = 0;
            bool ok = true;
            for (std::size_t i = 0; ok && i < r.inputs.size(); ++i, ++fields) {
                const char c = r.inputs[i];
                if (c == '(') {
                    ok = i + 3 < r.inputs.size() && level(r.inputs[i + 1]) &&
                         level(r.inputs[i + 2]) && r.inputs[i + 3] == ')';
                    i += 3;
                    ++edges;
                } else if (c == 'r' || c == 'f' || c == 'p' || c == 'n' || c == '*') {
                    ++edges;
                } else {
                    ok = level(c);
                }
            }
            const bool stateOk = t.sequential ? level(r.state) : r.state == 0;
            const bool outOk = r.output == '0' || r.output == '1' || r.output == 'x' ||
                               (t.sequential && r.output == '-');
            if (!ok || fields != t.inputs || !stateOk || !outOk || edges > (t.sequential ? 1U : 0U))
                error(where, "row \"" + r.inputs + "\" is not a row of this UDP");
        }
    }

    void checkSlots() {
        std::set<std::string> seen;
        for (std::size_t i = 0; i < d_.slots.size(); ++i) {
            const Slot& s = d_.slots[i];
            const std::string where = "slot %s" + std::to_string(i);
            if (s.name.empty()) error(where, "slot has no name");
            if (!seen.insert(s.name).second) error(where, "slot name is not unique");
            if (s.instance.index() >= d_.instances.size()) error(where, "instance out of range");
            if (s.subroutine != kNone && s.subroutine.index() >= d_.subroutines.size())
                error(where, "subroutine out of range");
            if (!typeRefOk(s.declType)) error(where, "type out of range");
            if (!enumElementOk(s.declType, s.type))
                error(where, "enum declaration differs from slot element type");
            checkValueType(s.type, where);
            if (isContainer(s.type) && s.kind != SlotKind::Var)
                error(where, "a container slot must be a variable");
            if (s.type.kind == TypeKind::Void) error(where, "slot has type void");
            if (isClass(s.type) && s.kind != SlotKind::Var)
                error(where, "class handles require variable storage");
            if (isIntegral(s.type) && s.type.width == 0) error(where, "integral slot has width 0");
            if (s.defaultInit && (!isFourState(s.type) || s.kind != SlotKind::Var ||
                                  s.viewOf != kNone || s.driverOf != kNone))
                error(where, "source default initialization needs four-state variable storage");
            if (s.viewOf != kNone) {
                bool ok = s.viewOf.index() < i && s.kind != SlotKind::Var && s.driverOf == kNone &&
                          (isIntegral(s.type) || s.type.kind == TypeKind::Real ||
                           s.type.kind == TypeKind::ShortReal || s.type.kind == TypeKind::String ||
                           s.type.kind == TypeKind::Chandle);
                if (ok) {
                    const Slot& root = d_.slot(s.viewOf);
                    ok = root.viewOf == kNone && root.driverOf == kNone &&
                         root.kind != SlotKind::Var && root.type == s.type &&
                         root.dims.size() == s.dims.size();
                    for (std::size_t k = 0; ok && k < s.dims.size(); ++k) {
                        Slot a, b;
                        a.dims = {s.dims[k]};
                        b.dims = {root.dims[k]};
                        ok = elementCount(a) == elementCount(b);
                    }
                }
                if (!ok) error(where, "a net view must match an earlier physical net's shape");
            }
            if (s.driverOf != kNone) {
                bool ok = s.driverOf.index() < d_.slots.size() && s.viewOf == kNone;
                if (ok) {
                    const Slot& net = d_.slot(s.driverOf);
                    const bool scalar = s.dims.empty() && net.dims.empty() &&
                                        s.driverElements.empty() && s.type == net.type;
                    bool array =
                        !net.dims.empty() && s.dims.size() == 1 && s.dims[0].left == 0 &&
                        elementCount(s) == s.driverElements.size() && !s.driverElements.empty() &&
                        isIntegral(net.type) &&
                        s.type == (isFourState(net.type) ? net.type : otherDomain(net.type));
                    for (std::size_t k = 0; array && k < s.driverElements.size(); ++k)
                        array = s.driverElements[k] < elementCount(net) &&
                                (k == 0 || s.driverElements[k - 1] < s.driverElements[k]);
                    // A driver of a net of a user-defined nettype has the
                    // net's own shape and no strength (SIR_SPEC.md 3.6).
                    const bool whole = net.kind == SlotKind::Nettype && s.kind == net.kind &&
                                       s.type == net.type && s.dims == net.dims &&
                                       s.driverElements.empty() && s.strength1 == 6 &&
                                       s.strength0 == 6;
                    ok = net.kind != SlotKind::Var && net.viewOf == kNone &&
                         net.driverOf == kNone &&
                         (net.kind == SlotKind::Nettype ? whole : scalar || array);
                }
                if (!ok)
                    error(where, "a driver slot drives a net of its own type and valid coverage");
                if (s.strength1 > 7 || s.strength0 > 7) error(where, "strength out of range");
            } else if (!s.driverElements.empty()) {
                error(where, "driver elements require a driver net");
            }
            if (elementCount(s) == 0 || elementCount(s) > 0xffffffffULL)
                error(where, "array is too large");
        }
    }

    void checkStrengthNetwork() {
        const auto range = [](StrengthRange value) {
            return value.lo >= -7 && value.hi <= 7 && value.lo <= value.hi;
        };
        const auto coreKind = [](SlotKind kind) {
            return kind == SlotKind::Wire || kind == SlotKind::Tri || kind == SlotKind::Wand ||
                   kind == SlotKind::Triand || kind == SlotKind::Wor || kind == SlotKind::Trior ||
                   kind == SlotKind::Uwire || kind == SlotKind::Trireg;
        };
        std::set<std::tuple<SlotId, std::uint32_t, std::uint32_t>> targets;
        std::vector<std::uint64_t> covered(d_.slots.size());
        std::vector<std::uint32_t> roots(d_.strengthNodes.size());
        std::vector<bool> components(d_.strengthNodes.size());
        std::uint32_t maxComponent = 0;
        for (std::size_t i = 0; i < d_.strengthNodes.size(); ++i) {
            const auto& node = d_.strengthNodes[i];
            const auto& at = node.target;
            const auto where = "strength node !n" + std::to_string(i);
            if (node.loc.line == 0 || node.loc.column == 0 || node.loc.file >= d_.sources.size())
                error(where, "invalid source location", node.loc);
            if (!range(node.initial)) error(where, "invalid initial strength range", node.loc);
            if (!coreKind(node.kind))
                error(where, "implicit roots must be explicit origins", node.loc);
            if (node.component >= components.size())
                error(where, "component ID out of range", node.loc);
            else {
                components[node.component] = true;
                maxComponent = std::max(maxComponent, node.component);
            }
            if (at.slot.index() >= d_.slots.size()) {
                error(where, "net slot out of range", node.loc);
                continue;
            }
            const auto& slot = d_.slot(at.slot);
            if (at.firstElem >= elementCount(slot) || at.lsb >= slot.type.width ||
                at.numElems != 1 || at.width != 1 || slot.viewOf != kNone ||
                slot.driverOf != kNone || slot.kind == SlotKind::Var ||
                static_cast<unsigned>(slot.kind) > static_cast<unsigned>(SlotKind::Trireg) ||
                !isFourState(slot.type) || !isIntegral(slot.type) ||
                (slot.flags & kNeedsStrength) == 0)
                error(where, "needs an eligible normalized physical net bit", node.loc);
            // P6 M5: a trireg bit is a trireg node, and only a trireg bit is.
            if ((node.kind == SlotKind::Trireg) != (slot.kind == SlotKind::Trireg))
                error(where, "a trireg node needs a trireg net bit", node.loc);
            if (!targets.emplace(at.slot, at.firstElem, at.lsb).second)
                error(where, "duplicate physical node target", node.loc);
            ++covered[at.slot.index()];
        }
        if (!d_.strengthNodes.empty())
            for (std::uint32_t c = 0; c <= maxComponent; ++c)
                if (!components[c]) error("strength network", "component IDs must be dense");
        for (std::size_t i = 0; i < d_.slots.size(); ++i) {
            const auto& slot = d_.slots[i];
            // P6 M5 (VALUE_SEMANTICS.md 5.7): only a trireg holds charge, and
            // it always does, as a strength net.
            const bool trireg = slot.kind == SlotKind::Trireg;
            if (trireg != (slot.charge != 0) || (slot.decay && !trireg) ||
                (trireg && ((slot.charge != 1 && slot.charge != 2 && slot.charge != 4) ||
                            (slot.flags & kNeedsStrength) == 0)))
                error("slot %s" + std::to_string(i),
                      "a trireg needs a charge of 1, 2 or 4 and strength nodes, and only a "
                      "trireg has a charge or a decay time");
            if ((slot.flags & kNeedsStrength) == 0) continue;
            const auto expected = std::uint64_t{slot.type.width} * elementCount(slot);
            if (slot.viewOf != kNone || slot.driverOf != kNone || slot.kind == SlotKind::Var ||
                !isFourState(slot.type) || !isIntegral(slot.type) || expected == 0 ||
                covered[i] != expected)
                error("slot %s" + std::to_string(i),
                      "strength nodes must cover the eligible physical net completely");
        }
        for (std::size_t i = 0; i < d_.strengthOrigins.size(); ++i) {
            const auto& origin = d_.strengthOrigins[i];
            const auto where = "strength origin !d" + std::to_string(i);
            if (origin.loc.line == 0 || origin.loc.column == 0 ||
                origin.loc.file >= d_.sources.size())
                error(where, "invalid source location", origin.loc);
            if (!range(origin.initial)) error(where, "invalid initial strength range", origin.loc);
            if (origin.node >= d_.strengthNodes.size())
                error(where, "node out of range", origin.loc);
            else if (++roots[origin.node] > 1 &&
                     d_.strengthNodes[origin.node].kind == SlotKind::Uwire)
                error(where, "uwire has multiple physical origins", origin.loc);
            if (origin.kind == StrengthOriginKind::Process) {
                if (origin.owner.index() >= d_.processes.size()) {
                    error(where, "process owner out of range", origin.loc);
                    continue;
                }
                const auto& owner = d_.process(origin.owner);
                if (owner.kind != ProcessKind::Cont || owner.parent.kind != Owner::Kind::None ||
                    std::ranges::find(owner.strengthWrites,
                                      StrengthOriginId{static_cast<std::uint32_t>(i)}) ==
                        owner.strengthWrites.end())
                    error(where, "origin needs its static cont owner's declared write", origin.loc);
            } else if (origin.kind == StrengthOriginKind::Load) {
                // A load point's row names it (verifyLoadPoints).
                if (origin.owner != kNone) error(where, "load origin has an owner", origin.loc);
            } else {
                const int rank = origin.kind == StrengthOriginKind::Pull     ? 5
                                 : origin.kind == StrengthOriginKind::Supply ? 7
                                                                             : 0;
                if (rank == 0 || origin.owner != kNone || origin.initial.lo != origin.initial.hi ||
                    (origin.initial.lo != rank && origin.initial.lo != -rank))
                    error(where, "implicit origin needs no owner and a fixed pull/supply point",
                          origin.loc);
            }
        }
        std::vector<std::uint32_t> parent(d_.strengthNodes.size());
        std::iota(parent.begin(), parent.end(), 0U);
        const auto find = [&](std::uint32_t node) {
            auto root = node;
            while (parent[root] != root)
                root = parent[root];
            while (parent[node] != node) {
                const auto next = parent[node];
                parent[node] = root;
                node = next;
            }
            return root;
        };
        for (std::size_t i = 0; i < d_.strengthEdges.size(); ++i) {
            const auto& edge = d_.strengthEdges[i];
            const auto where = "strength edge !e" + std::to_string(i);
            if (edge.loc.line == 0 || edge.loc.column == 0 || edge.loc.file >= d_.sources.size())
                error(where, "invalid source location", edge.loc);
            if (static_cast<unsigned>(edge.kind) >
                static_cast<unsigned>(StrengthEdgeKind::Rtranif1))
                error(where, "invalid passive edge kind", edge.loc);
            if (edge.first >= d_.strengthNodes.size() || edge.second >= d_.strengthNodes.size())
                error(where, "passive endpoint out of range", edge.loc);
            else {
                if (d_.strengthNodes[edge.first].component !=
                    d_.strengthNodes[edge.second].component)
                    error(where, "passive endpoints need the same publication component", edge.loc);
                parent[find(edge.first)] = find(edge.second);
            }
            if (conditionalStrengthEdge(edge.kind)) {
                if (edge.owner.index() >= d_.processes.size())
                    error(where, "conditional edge needs a static cont owner", edge.loc);
                else {
                    const auto& owner = d_.process(edge.owner);
                    if (owner.kind != ProcessKind::Cont || owner.parent.kind != Owner::Kind::None ||
                        std::ranges::find(owner.strengthEdgeWrites,
                                          StrengthEdgeId{static_cast<std::uint32_t>(i)}) ==
                            owner.strengthEdgeWrites.end())
                        error(where,
                              "conditional edge needs its static cont owner's declared write",
                              edge.loc);
                }
            } else if (edge.owner != kNone || edge.delayed)
                error(where, "unconditional edge has neither control owner nor delay", edge.loc);
        }
        if (!d_.strengthEdges.empty()) {
            std::vector<std::uint64_t> possible(d_.strengthNodes.size());
            for (const auto& origin : d_.strengthOrigins)
                if (origin.node < parent.size()) ++possible[find(origin.node)];
            for (std::uint32_t n = 0; n < d_.strengthNodes.size(); ++n)
                if (d_.strengthNodes[n].kind == SlotKind::Uwire && possible[find(n)] > 1)
                    error("strength node !n" + std::to_string(n),
                          "uwire has multiple potential physical origins", d_.strengthNodes[n].loc);
        }
    }

    void checkNames() {
        std::set<std::string> seen;
        for (const NameEntry& n : d_.names) {
            if (n.slot.index() >= d_.slots.size()) error("name " + n.path, "slot out of range");
            if (!seen.insert(n.path).second) error("name " + n.path, "name is not unique");
        }
    }

    // Rule 10: the dump table (SIR_SPEC.md 2, WAVEFORM.md 2), and the
    // assertion sites, whose scopes are its rows (SIR_SPEC.md 5.12).
    void checkDump() {
        for (std::size_t i = 0; i < d_.assertionSites.size(); ++i) {
            const AssertionSite& s = d_.assertionSites[i];
            const std::string where = "assertion site " + std::to_string(i);
            // Neither a violation report nor an expect has a directive.
            const bool report = s.type == 16 || s.type == 32 || s.type == 64 || s.type == 128;
            const bool assertion = s.type == 1 || s.type == 2 || s.type == 4 || s.type == 8;
            if (!report && !assertion) error(where, "type is no value of Table 20-6");
            if (report ? s.directive != 0
                       : s.directive != 1 && s.directive != 2 && s.directive != 4)
                error(where, "directive does not fit the type");
            if (s.scope != kNone && s.scope >= d_.dumpScopes.size())
                error(where, "scope out of range");
        }
        for (std::size_t i = 0; i < d_.dumpScopes.size(); ++i) {
            const DumpScope& s = d_.dumpScopes[i];
            const std::string where = "dump scope " + std::to_string(i);
            if (s.name.empty() || s.path.empty()) error(where, "scope has no name");
            if (s.parent != kNone && s.parent >= i)
                error(where, "the scope around it must come before it");
        }
        for (std::size_t i = 0; i < d_.dumpVars.size(); ++i) {
            const DumpVar& v = d_.dumpVars[i];
            const std::string where = "dump variable " + std::to_string(i);
            if (v.scope >= d_.dumpScopes.size()) error(where, "scope out of range");
            if (i > 0 && v.scope < d_.dumpVars[i - 1].scope)
                error(where, "variables must come in the order of their scopes");
            if (v.name.empty()) error(where, "variable has no name");
            if (v.slot.index() >= d_.slots.size()) {
                error(where, "slot out of range");
                continue;
            }
            const Slot& s = d_.slot(v.slot);
            if (!s.dims.empty()) error(where, "an unpacked array is not dumped");
            const bool real = v.type == DumpType::Real || v.type == DumpType::Realtime;
            const bool realSlot =
                s.type.kind == TypeKind::Real || s.type.kind == TypeKind::ShortReal;
            if (real                        ? !realSlot
                : v.type == DumpType::Event ? s.type.kind != TypeKind::Event
                                            : !isIntegral(s.type) || v.width != s.type.width)
                error(where, "the VCD type or size does not fit the slot");
        }
    }

    void checkDumpPorts() {
        for (std::size_t i = 0; i < d_.dumpPorts.size(); ++i) {
            const DumpPort& port = d_.dumpPorts[i];
            const std::string where = "dump port " + std::to_string(i);
            if (port.scope >= d_.dumpScopes.size() ||
                d_.dumpScopes[port.scope].kind != DumpScopeKind::Module)
                error(where, "its scope is no module of the dump table");
            if (i > 0 && port.scope < d_.dumpPorts[i - 1].scope)
                error(where, "ports must come in the order of their scopes");
            if (port.name.empty()) error(where, "port has no name");
            if (port.direction != Direction::Input && port.direction != Direction::Output &&
                port.direction != Direction::Inout)
                error(where, "port has no direction of the port dump table");
            std::uint64_t width = 0;
            bool valid = !port.at.empty();
            for (const auto& at : port.at) {
                if (at.slot.index() >= d_.slots.size()) {
                    valid = false;
                    break;
                }
                const Slot& slot = d_.slot(at.slot);
                if (slot.type.kind == TypeKind::Real || slot.type.kind == TypeKind::ShortReal) {
                    valid = valid && port.at.size() == 1 && slot.dims.empty();
                    continue;
                }
                valid = valid && isIntegral(slot.type) && at.numElems == 1 &&
                        at.firstElem < elementCount(slot) && at.width != 0 &&
                        std::uint64_t{at.lsb} + at.width <= slot.type.width;
                width += at.width;
            }
            if (!valid) error(where, "its bits are not those of a slot");
            for (std::size_t k = 0; k < port.drivers.size(); ++k) {
                const auto& driver = port.drivers[k];
                if (port.direction != Direction::Inout || driver.bit >= width ||
                    driver.origin.index() >= d_.strengthOrigins.size() ||
                    (k > 0 && driver.bit < port.drivers[k - 1].bit)) {
                    error(where, "a driver is none of an inout port's bits in order");
                    break;
                }
            }
        }
    }

    void checkConstants() {
        for (std::size_t i = 0; i < d_.constants.size(); ++i) {
            const Constant& c = d_.constants[i];
            const std::string where = "const #" + std::to_string(i);
            checkValueType(c.type, where);
            if (isContainer(c.type)) {
                if (c.aWords.size() != 1 || c.aWords[0] != 0 || !c.bWords.empty() ||
                    !c.bytes.empty())
                    error(where, "a container constant must be empty");
                continue;
            }
            if (isString(c.type)) {
                if (!c.aWords.empty() || !c.bWords.empty())
                    error(where, "string constant has words");
                continue;
            }
            if (!c.bytes.empty()) error(where, "only string constants have bytes");
            if (c.type.kind == TypeKind::Event) {
                // Event identities are created by event.new or loaded from
                // typed storage; a constant cannot forge a registry token.
                if (c.aWords.size() != 1 || c.aWords[0] != 0 || !c.bWords.empty())
                    error(where, "an event constant must be null");
                continue;
            }
            if (c.type.kind == TypeKind::VirtualInterface) {
                if (c.type.detail.index() >= d_.interfaces.size() || c.aWords.size() != 1 ||
                    !c.bWords.empty() ||
                    (c.aWords[0] != 0 &&
                     (c.aWords[0] > d_.instances.size() ||
                      !std::ranges::contains(
                          d_.interfaces[c.type.detail.index()].instances,
                          InstanceId{static_cast<std::uint32_t>(c.aWords[0] - 1)}))))
                    error(where, "invalid virtual interface identity");
                continue;
            }
            if (c.type.kind == TypeKind::Chandle) {
                // Only null (VALUE_SEMANTICS.md 7.8).
                if (c.aWords.size() != 1 || c.aWords[0] != 0 || !c.bWords.empty())
                    error(where, "a chandle constant is null");
                continue;
            }
            if (isClass(c.type)) {
                if (c.aWords.size() != 1 || c.aWords[0] != 0 || !c.bWords.empty())
                    error(where, "a class constant must be null");
                continue;
            }
            if (isReal(c.type)) {
                if (c.aWords.size() != 1 || !c.bWords.empty())
                    error(where, "real constant needs exactly one word");
                else if (c.type.kind == TypeKind::ShortReal && (c.aWords[0] >> 32) != 0)
                    error(where, "shortreal constant has more than 32 bits");
                continue;
            }
            if (!isIntegral(c.type) || c.type.width == 0) {
                error(where, "constant has no value type");
                continue;
            }
            const std::size_t words = integralWords(c.type.width);
            if (c.aWords.size() != words) error(where, "wrong number of words");
            if (isFourState(c.type) ? c.bWords.size() != words : !c.bWords.empty())
                error(where, "wrong number of b words");
            const std::uint32_t used = c.type.width % 64;
            if (used == 0) continue;
            const std::uint64_t spare = ~((std::uint64_t{1} << used) - 1);
            if ((!c.aWords.empty() && (c.aWords.back() & spare) != 0) ||
                (!c.bWords.empty() && (c.bWords.back() & spare) != 0))
                error(where, "bits above the width are not 0");  // rule 8
        }
    }

    // Rule 2: a slot range lies inside its slot.
    bool rangeOk(SlotId s, std::uint32_t firstElem, std::uint32_t numElems, std::uint32_t lsb,
                 std::uint32_t width) const {
        return validSlotRange(d_, {s, firstElem, numElems, lsb, width});
    }
    bool rangeOk(const SlotRange& r) const {
        return rangeOk(r.slot, r.firstElem, r.numElems, r.lsb, r.width);
    }
    bool rangeOk(const Operand& o) const {
        return rangeOk(o.asSlot(), o.firstElem, o.numElems, o.lsb, o.width);
    }

    /// "assign" or "force", the levels of SIR_SPEC.md 5.6.
    static bool levelOk(const Operand& o) {
        return o.kind == Operand::Kind::Text && (o.text == "assign" || o.text == "force");
    }
    /// A target of assign or force: bits of an integral slot marked as a
    /// force target, in one element of an array (SIR_SPEC.md 5.6).
    bool heldOk(const Operand& o) const {
        if (!rangeOk(o)) return false;
        const Slot& s = d_.slots[o.id];
        return (isIntegral(s.type) || (isReal(s.type) && o.width == 0)) &&
               (s.flags & kForceTarget) != 0 && (s.dims.empty() || o.numElems == 1);
    }
    /// The bits of one element a slot operand covers.
    std::uint32_t rangeWidth(const Operand& o) const {
        return o.width == 0 ? d_.slots[o.id].type.width : o.width;
    }

    /// The number of elements of an array argument, or 0 for one that is
    /// not an array.
    std::uint64_t paramElements(const Subroutine& s, const Param& p) const {
        if (p.slot != kNone && p.slot.index() < d_.slots.size())
            return d_.slot(p.slot).dims.empty() ? 0 : elementCount(d_.slot(p.slot));
        if (p.frameVar.index() < s.frame.size())
            return s.frame[p.frameVar.index()].dims.empty()
                       ? 0
                       : elementCount(s.frame[p.frameVar.index()]);
        return 0;
    }
    /// The number of elements an array actual argument covers: a whole
    /// array slot, a run of its elements, or an array frame variable.
    std::uint64_t argElements(const Body& body, const Operand& o) const {
        if (o.kind == Operand::Kind::Slot) {
            if (!rangeOk(o) || d_.slots[o.id].dims.empty() || o.lsb != 0 || o.width != 0) return 0;
            return o.numElems != 0 ? o.numElems : elementCount(d_.slots[o.id]);
        }
        if (o.kind == Operand::Kind::Frame && o.id < body.frame->size())
            return (*body.frame)[o.id].dims.empty() ? 0 : elementCount((*body.frame)[o.id]);
        return 0;
    }
    /// The element type of an array slot or frame variable operand.
    Type elemType(const Body& body, const Operand& o) const {
        if (o.kind == Operand::Kind::Slot && o.id < d_.slots.size()) return d_.slots[o.id].type;
        if (o.kind == Operand::Kind::Frame && o.id < body.frame->size())
            return (*body.frame)[o.id].type;
        return voidType();
    }

    /// The value type of a slot operand: one element (or the whole slot if
    /// it is not an array), or a part of it. Void for a range that is not
    /// one value (several elements of an array).
    Type slotValueType(const Operand& o) const {
        if (!rangeOk(o)) return voidType();
        const Slot& s = d_.slots[o.id];
        if (!s.dims.empty() && o.numElems != 1) return voidType();
        return o.width == 0 ? s.type : unsignedOf(withWidth(s.type, o.width));
    }

    void checkSubroutine(const Subroutine& s, SubroutineId id) {
        const std::string where = subroutineWhere(id) + " " + s.name;
        if (s.instance.index() >= d_.instances.size()) error(where, "instance out of range", s.loc);
        Body body;
        body.where = where;
        body.owner = Owner::of(id);
        body.blocks = &s.blocks;
        body.frame = &s.frame;
        body.numTemps = s.numTemps;
        body.subroutine = &s;
        body.kindText = kindName(s.kind);
        body.waitsAllowed = s.kind == SubroutineKind::Task && s.mayWait;
        checkValueType(s.returnType, where, s.loc);
        if (s.returnType.kind == TypeKind::Ref && s.returnType.object != kNone)
            error(where, "subroutines do not return class-variable references", s.loc);
        if (s.mayWait && s.kind != SubroutineKind::Task) error(where, "only tasks may wait", s.loc);
        if (s.kind == SubroutineKind::Task && s.returnType.kind != TypeKind::Void)
            error(where, "a task returns no value", s.loc);
        for (const FrameVar& f : s.frame) {
            if (!typeRefOk(f.declType)) error(where, "frame variable type out of range");
            if (!enumElementOk(f.declType, f.type.kind == TypeKind::Ref ? f.target : f.type))
                error(where, "enum declaration differs from frame element type");
            if (isIntegral(f.type) && f.type.width == 0)
                error(where, "integral frame variable has width 0");
            if (f.defaultInit &&
                (!isFourState(f.type) || f.home == FrameHome::Capture || f.readonly || f.refStatic))
                error(where, "source default initialization needs fresh four-state storage");
            if (f.defaultInit && f.home == FrameHome::Scoped &&
                (s.activation.root == kNone || f.activationScope != s.activation.root))
                error(where, "scoped source default initialization needs the root activation");
        }
        if (readsWaiterFrame(s.kind)) {
            const std::string a = std::string("a ") + kindName(s.kind);
            if (!s.params.empty()) error(where, a + " has no arguments", s.loc);
            if (s.kind == SubroutineKind::Guard && !width1(s.returnType))
                error(where, "a guard returns a 1-bit value", s.loc);
            // A watch returns the value of an event expression (SIR_SPEC.md 7.2),
            // or that of an item of a property, which alone may be real (5.12).
            if (s.kind == SubroutineKind::Watch && !isIntegral(s.returnType) &&
                !isReal(s.returnType) && s.returnType.kind != TypeKind::String &&
                s.returnType.kind != TypeKind::VirtualInterface)
                error(where, "a watch returns an integral value, a string or a virtual interface",
                      s.loc);
            if (s.kind == SubroutineKind::VpiArgument &&
                (!s.frame.empty() || (!isIntegral(s.returnType) && !isReal(s.returnType) &&
                                      s.returnType.kind != TypeKind::String)))
                error(where, "a VPI argument must return a value and use only its caller's frame",
                      s.loc);
            const Owner& o = s.frameOf;
            if (o.kind == Owner::Kind::Process && o.id < d_.processes.size()) {
                body.frame = &d_.processes[o.id].frame;
            } else if (o.kind == Owner::Kind::Subroutine && o.id < d_.subroutines.size() &&
                       o.id != id.index()) {
                body.frame = &d_.subroutines[o.id].frame;
            } else {
                error(where, a + " needs the process or subroutine whose frame it reads", s.loc);
            }
        } else if (s.frameOf.kind != Owner::Kind::None) {
            error(where, "only guards read another frame", s.loc);
        }
        for (const Param& p : s.params) {
            checkValueType(p.type, where, s.loc);
            const bool inSlot = p.slot != kNone;
            const bool inFrame = p.frameVar != kNone;
            if (inSlot == inFrame) {
                error(where, "argument '" + p.name + "' needs exactly one place", s.loc);
            } else if (inSlot != !s.automatic) {
                error(where,
                      "argument '" + p.name + "' of a " + (s.automatic ? "automatic" : "static") +
                          " subroutine is in the " + (inSlot ? "slot table" : "frame"),
                      s.loc);
            } else if (inSlot) {
                if (p.slot.index() >= d_.slots.size() || !fits(d_.slot(p.slot).type, p.type) ||
                    p.dir == Direction::Ref || p.dir == Direction::ConstRef)
                    error(where, "argument '" + p.name + "' slot is invalid", s.loc);
            } else if (p.frameVar.index() >= s.frame.size()) {
                error(where, "argument '" + p.name + "' frame variable is invalid", s.loc);
            } else {
                const FrameVar& f = s.frame[p.frameVar.index()];
                const bool ref = p.dir == Direction::Ref || p.dir == Direction::ConstRef;
                const bool badRef =
                    f.type.kind != TypeKind::Ref ||
                    (f.type.detail != kNone && f.target != p.type) ||
                    (isClass(p.type) &&
                     f.type != classRefType(p.type.object, p.dir == Direction::ConstRef)) ||
                    (isContainer(p.type) &&
                     f.type != (f.dims.empty() ? refType(p.type.detail) : refType()));
                if (ref ? badRef : !fits(f.type, p.type))
                    error(where, "argument '" + p.name + "' frame variable is invalid", s.loc);
            }
        }
        checkBody(body);
    }

    void checkProcess(const Process& p, ProcessId id) {
        const std::string where = processWhere(id) + " " + p.name;
        if (p.instance.index() >= d_.instances.size()) error(where, "instance out of range", p.loc);
        if (p.netResolver && (p.kind != ProcessKind::Cont || p.parent.kind != Owner::Kind::None))
            error(where, "a net resolver must be a top-level cont process", p.loc);
        if (p.armBeforeStart) {
            if (p.kind != ProcessKind::General || p.parent.kind != Owner::Kind::None ||
                !p.triggers.empty() || !p.strengthTriggers.empty() || !p.implicitContainers.empty())
                error(where, "arm-before-start needs a top-level general process without triggers",
                      p.loc);
            if (p.blocks.empty() || p.blocks[0].instrs.size() != 1 ||
                p.blocks[0].instrs[0].op != Op::WaitEvent)
                error(where, "arm-before-start entry must contain only wait.event", p.loc);
        }
        if (p.outermostScope) {
            if (*p.outermostScope >= d_.numScopes)
                error(where, "outermost scope out of range", p.loc);
            if (p.kind == ProcessKind::Cont || p.kind == ProcessKind::StaticInit ||
                p.kind == ProcessKind::Override || p.kind == ProcessKind::Postponed)
                error(where, "outermost scope needs a procedure or fork process", p.loc);
            bool entered = false;
            for (const auto& block : p.blocks)
                for (const auto& in : block.instrs)
                    entered = entered || (in.op == Op::ScopeEnter && !in.operands.empty() &&
                                          in.operands[0].kind == Operand::Kind::Scope &&
                                          in.operands[0].id == *p.outermostScope);
            if (!entered) error(where, "outermost scope has no entry in the process", p.loc);
        }
        for (const Trigger& t : p.triggers) {
            if (t.watch == kNone) {
                if (!rangeOk(t.range))
                    error(where, "trigger slot range is invalid");
                else if (t.twoState &&
                         ((p.kind != ProcessKind::Comb && p.kind != ProcessKind::Latch) ||
                          t.edge != Edge::Any || t.guard != kNone ||
                          !isFourState(d_.slot(t.range.slot).type)))
                    error(where, "two-state trigger needs comb or latch and a four-state slot",
                          p.loc);
                else if (t.triggered &&
                         ((p.kind != ProcessKind::Comb && p.kind != ProcessKind::Latch &&
                           p.kind != ProcessKind::CombAt && p.kind != ProcessKind::Cont) ||
                          t.edge != Edge::Any || t.guard != kNone || !p.strengthTriggers.empty() ||
                          d_.slot(t.range.slot).type.kind != TypeKind::Event))
                    error(where,
                          "a triggered state needs an implicit sensitivity and an event slot",
                          p.loc);
            } else {
                if (t.triggered)
                    error(where, "expression trigger is marked as a triggered state", p.loc);
                if (t.twoState) error(where, "expression trigger is marked two-state", p.loc);
                if (p.kind != ProcessKind::Ff && p.kind != ProcessKind::FfPlain)
                    error(where, "expression trigger needs ff or ff-plain", p.loc);
                if (t.range.slot != kNone || t.range.firstElem != 0 || t.range.numElems != 0 ||
                    t.range.lsb != 0 || t.range.width != 0)
                    error(where, "expression trigger also names a slot range", p.loc);
                const std::string w = "trigger watch @" + std::to_string(t.watch.index());
                if (t.watch.index() >= d_.subroutines.size() ||
                    d_.subroutine(t.watch).kind != SubroutineKind::Watch)
                    error(where, w + " is not a watch", p.loc);
                else if (isReal(d_.subroutine(t.watch).returnType))
                    error(where, "an event expression has no real value", p.loc);
                else if (const Owner& owner = d_.subroutine(t.watch).frameOf;
                         owner.kind != Owner::Kind::Process || owner.asProcess() != id)
                    error(where, w + " reads another frame", p.loc);
            }
            if (t.guard == kNone) continue;
            // An iff guard reads the frame of the process (SIR_SPEC.md 7.2).
            const std::string g = "trigger iff @" + std::to_string(t.guard.index());
            if (t.guard.index() >= d_.subroutines.size() ||
                d_.subroutine(t.guard).kind != SubroutineKind::Guard)
                error(where, g + " is not a guard", p.loc);
            else if (const Owner& o = d_.subroutine(t.guard).frameOf;
                     o.kind != Owner::Kind::Process || o.asProcess() != id)
                error(where, g + " reads another frame", p.loc);
        }
        std::set<SlotId> containerBindings;
        for (const auto& binding : p.implicitContainers) {
            const bool kind = p.kind == ProcessKind::Comb || p.kind == ProcessKind::Latch ||
                              p.kind == ProcessKind::CombAt || p.kind == ProcessKind::Cont;
            bool valid = kind && p.parent.kind == Owner::Kind::None && p.strengthTriggers.empty() &&
                         binding.slot.index() < d_.slots.size();
            if (valid) {
                const auto& slot = d_.slot(binding.slot);
                const auto* element = containerElement(slot.type);
                valid = slot.kind == SlotKind::Var && slot.dims.empty() &&
                        slot.type.detail == binding.type && element != nullptr &&
                        isIntegral(*element) && element->width != 0;
            }
            if (!valid) error(where, "invalid typed implicit container binding", p.loc);
            if (!containerBindings.insert(binding.slot).second)
                error(where, "duplicate implicit container binding", p.loc);
            for (const auto& trigger : p.triggers)
                if (trigger.watch == kNone && trigger.range.slot == binding.slot)
                    error(where, "implicit container also has a token-word trigger", p.loc);
        }
        for (const SlotRange& w : p.writes) {
            if (!rangeOk(w)) error(where, "write range is invalid");
            if (isStrengthNet(d_, w.slot) && p.kind != ProcessKind::Override)
                error(where, "only the component publisher writes a strength net", p.loc);
        }
        for (const auto& trigger : p.strengthTriggers)
            if (p.kind != ProcessKind::Cont || !rangeOk(trigger) ||
                !isStrengthNet(d_, trigger.slot))
                error(where, "strength sensitivity needs a cont process and registered net range",
                      p.loc);
        std::set<StrengthOriginId> origins;
        for (const auto origin : p.strengthWrites) {
            if (!origins.insert(origin).second) error(where, "duplicate strength write", p.loc);
            if (origin.index() >= d_.strengthOrigins.size() ||
                d_.strengthOrigins[origin.index()].kind != StrengthOriginKind::Process ||
                d_.strengthOrigins[origin.index()].owner != id)
                error(where, "strength write does not name an owned process origin", p.loc);
        }
        std::set<StrengthEdgeId> edges;
        for (const auto edge : p.strengthEdgeWrites) {
            if (!edges.insert(edge).second) error(where, "duplicate strength edge write", p.loc);
            if (edge.index() >= d_.strengthEdges.size() ||
                !conditionalStrengthEdge(d_.strengthEdges[edge.index()].kind) ||
                d_.strengthEdges[edge.index()].owner != id)
                error(where, "strength edge write does not name an owned conditional edge", p.loc);
        }
        // Only a cont process drives, and only what it writes (SIR_SPEC.md
        // 3.4, 10).
        for (const SlotRange& w : p.drives)
            if (p.kind != ProcessKind::Cont)
                error(where, "only a cont process drives", p.loc);
            else if (std::ranges::find(p.writes, w) == p.writes.end())
                error(where, "drives a range it does not write", p.loc);
        if (!p.through.empty()) {
            const RangeSet writes(p.writes);
            for (const SlotRange& r : p.through)
                if (!writes.contains(r))
                    error(where, "writes through an interface a range it does not write", p.loc);
        }
        if (p.kind == ProcessKind::Ff && p.triggers.empty())
            error(where, "always_ff needs exactly one event control", p.loc);
        // A postponed process runs when $strobe or $monitor asks; a write
        // it makes is the design's run-time error, which the run reports
        // (SCHEDULER_SPEC.md 2.2).
        if (p.kind == ProcessKind::Postponed && !p.triggers.empty())
            error(where, "a postponed process has no triggers", p.loc);
        for (const FrameVar& f : p.frame) {
            if (!typeRefOk(f.declType)) error(where, "frame variable type out of range");
            if (!enumElementOk(f.declType, f.type.kind == TypeKind::Ref ? f.target : f.type))
                error(where, "enum declaration differs from frame element type");
            if (isIntegral(f.type) && f.type.width == 0)
                error(where, "integral frame variable has width 0");
            if (f.defaultInit &&
                (!isFourState(f.type) || f.home == FrameHome::Capture || f.readonly || f.refStatic))
                error(where, "source default initialization needs fresh four-state storage");
            if (f.defaultInit && f.home == FrameHome::Scoped &&
                (p.activation.root == kNone || f.activationScope != p.activation.root))
                error(where, "scoped source default initialization needs the root activation");
        }
        switch (p.parent.kind) {
            case Owner::Kind::None: break;
            case Owner::Kind::Process:
            case Owner::Kind::Subroutine: {
                const std::size_t n = p.parent.kind == Owner::Kind::Process ? d_.processes.size()
                                                                            : d_.subroutines.size();
                if (p.parent.id >= n) error(where, "parent out of range", p.loc);
                if (p.kind != ProcessKind::General)
                    error(where, "a forked process must be of kind general", p.loc);
                break;
            }
        }
        Body body;
        body.where = where;
        body.owner = Owner::of(id);
        body.blocks = &p.blocks;
        body.frame = &p.frame;
        body.numTemps = p.numTemps;
        body.process = &p;
        body.kindText = std::string(kindName(p.kind)) + " process";
        body.waitsAllowed = !waitsForbidden(p.kind);
        checkBody(body);
    }

    void checkBody(const Body& body) {
        if (!framePayloadLayout(*body.frame))
            error(body.where, "frame layout exceeds the address space");
        for (const FrameVar& f : *body.frame) {
            checkValueType(f.type, body.where);
            checkValueType(f.target, body.where);
            if (f.type.kind == TypeKind::Ref && (f.type.object != kNone || isClass(f.target)) &&
                f.type != (isClass(f.target) ? classRefType(f.target.object, f.type.readOnlyRef)
                                             : refType()))
                error(body.where, "class ref target differs from its static view");
            if (f.type.kind == TypeKind::Ref && (f.type.detail != kNone || isContainer(f.target)) &&
                ((f.type.detail != kNone && f.target != containerValueType(d_, f.type.detail)) ||
                 f.type != (isContainer(f.target) && f.dims.empty() ? refType(f.target.detail)
                                                                    : refType())))
                error(body.where, "container ref target differs from its descriptor");
        }
        const auto& blocks = *body.blocks;
        if (blocks.empty()) {
            error(body.where, "has no blocks");
            return;
        }
        const std::size_t nb = blocks.size();
        const auto bw = [&](std::size_t b) { return body.where + " bb" + std::to_string(b); };
        if (!blocks[0].params.empty()) error(bw(0), "the entry block has parameters");

        // The graph below numbers the blocks as plain indices into its own
        // vectors; a BlockId of an operand becomes one only here.
        using Block = std::uint32_t;

        // Rule 3: each block ends with exactly one terminator; targets exist.
        // waitEdge[b] is set when b ends with a wait, so every edge out of
        // b crosses a wait.
        std::vector<std::vector<Block>> succ(nb);
        std::vector<bool> waitEdge(nb, false);
        for (std::size_t b = 0; b < nb; ++b) {
            const auto& instrs = blocks[b].instrs;
            if (instrs.empty() || !isTerminator(instrs.back().op))
                error(bw(b), "block does not end with a terminator");
            const auto samePair = [](const Instr& first, const Instr& last) {
                return std::ranges::equal(first.operands, last.operands,
                                          [](const Operand& x, const Operand& y) {
                                              return x.kind == y.kind && x.id == y.id;
                                          });
            };
            const Instr* joined = nullptr;  // The writes.begin that is open (5.3).
            for (std::size_t k = 0; k < instrs.size(); ++k) {
                const Instr& in = instrs[k];
                if (in.op == Op::WritesBegin || in.op == Op::WritesEnd) {
                    const bool begins = in.op == Op::WritesBegin;
                    if (begins == (joined != nullptr) || (!begins && !samePair(*joined, in)))
                        error(bw(b), std::string(opName(in.op)) + " without its pair", in.loc);
                    joined = begins ? &in : nullptr;
                } else if (joined != nullptr && (isTerminator(in.op) || isWait(in))) {
                    error(bw(b), std::string(opName(in.op)) + " among the writes of an assignment",
                          in.loc);
                }
                if (in.errorOrigin != ErrorOrigin::Unknown &&
                    ((in.errorOrigin != ErrorOrigin::Explicit &&
                      in.errorOrigin != ErrorOrigin::DefaultAssertion) ||
                     in.op != Op::Syscall || in.operands.empty() ||
                     in.operands.front().kind != Operand::Kind::Text ||
                     in.operands.front().text != "$error"))
                    error(bw(b), "invalid errorOrigin on instruction", in.loc);
                if (isTerminator(in.op) && k + 1 != instrs.size())
                    error(bw(b), std::string(opName(in.op)) + " is not the last instruction",
                          in.loc);
                if (isWait(in)) {
                    waitEdge[b] = true;
                    if (!body.waitsAllowed)  // rule 5
                        error(bw(b), std::string(opName(in.op)) + " in a " + body.kindText, in.loc);
                }
                for (const Operand& o : in.operands) {
                    if (o.kind != Operand::Kind::Block) continue;
                    if (o.id >= nb)
                        error(bw(b), "branch target out of range", in.loc);
                    else
                        succ[b].push_back(o.id);
                }
            }
        }
        std::vector<bool> reach(nb, false);
        std::vector<Block> work{0};
        reach[0] = true;
        while (!work.empty()) {
            const Block b = work.back();
            work.pop_back();
            for (const Block s : succ[b])
                if (!reach[s]) reach[s] = true, work.push_back(s);
        }
        for (std::size_t b = 0; b < nb; ++b)
            if (!reach[b]) error(bw(b), "block is unreachable");

        const Dominators dominates(succ, waitEdge);

        // Rule 4 (SSA): one definition per temp (a block parameter or an
        // instruction result), before every use. defIndex -1 is a parameter.
        const std::uint32_t nt = body.numTemps;
        std::vector<int> defBlock(nt, -1);
        std::vector<long> defIndex(nt, 0);
        std::vector<Type> tempType(nt);
        const auto define = [&](TempId t, std::size_t b, long k, Type ty, SourceLoc loc) {
            if (t.index() >= nt) {
                error(bw(b), "temp %t" + std::to_string(t.index()) + " out of range", loc);
            } else if (defBlock[t.index()] >= 0) {
                error(bw(b), "temp %t" + std::to_string(t.index()) + " is defined twice", loc);
            } else {
                defBlock[t.index()] = static_cast<int>(b);
                defIndex[t.index()] = k;
                tempType[t.index()] = ty;
            }
        };
        for (std::size_t b = 0; b < nb; ++b) {
            for (const BlockParam& prm : blocks[b].params) {
                if (prm.type.kind == TypeKind::Void) error(bw(b), "parameter has type void");
                checkValueType(prm.type, bw(b), {}, true);
                define(prm.temp, b, -1, prm.type, {});
            }
            const auto& instrs = blocks[b].instrs;
            for (std::size_t k = 0; k < instrs.size(); ++k)
                if (instrs[k].result != kNone)
                    define(instrs[k].result, b, static_cast<long>(k), instrs[k].type,
                           instrs[k].loc);
        }

        const auto definition = [&](const Operand& o) -> const Instr* {
            if (o.kind != Operand::Kind::Temp || o.id >= nt || defBlock[o.id] < 0 ||
                defIndex[o.id] < 0)
                return nullptr;
            return &blocks[static_cast<std::size_t>(defBlock[o.id])]
                        .instrs[static_cast<std::size_t>(defIndex[o.id])];
        };
        for (std::size_t b = 0; b < nb; ++b)
            for (const auto& in : blocks[b].instrs) {
                const bool foreign = in.op == Op::Syscall && !in.operands.empty() &&
                                     in.operands[0].text == "$vpi.call";
                for (std::size_t i = 0; i < in.operands.size(); ++i) {
                    const auto* source = definition(in.operands[i]);
                    if (!source || source->op != Op::RefMake || source->operands.empty()) continue;
                    const bool nullable = source->operands.back().kind == Operand::Kind::Text &&
                                          source->operands.back().text == "foreign";
                    if (nullable && (!foreign || i < 8 || (i - 8) % 5 != 0))
                        error(bw(b), "nullable foreign reference escapes its VPI binding", in.loc);
                }
                if (!foreign || in.operands.size() < 7 || (in.operands.size() - 7) % 5 != 0)
                    continue;
                for (std::size_t i = 7; i < in.operands.size(); i += 5) {
                    if (in.operands[i + 1].kind == Operand::Kind::Text) continue;
                    const auto* source = definition(in.operands[i + 1]);
                    if (!source || source->op != Op::RefMake || source->operands.empty()) {
                        error(bw(b), "VPI binding needs a direct numeric reference", in.loc);
                        continue;
                    }
                    const auto& base = source->operands.front();
                    Type storage = base.kind == Operand::Kind::Slot && base.id < d_.slots.size()
                                       ? d_.slots[base.id].type
                                       : operandType(body, base, tempType);
                    if (base.kind == Operand::Kind::Frame && base.id < body.frame->size() &&
                        storage.kind == TypeKind::Ref)
                        storage = (*body.frame)[base.id].target;
                    const auto value = operandType(body, in.operands[i], tempType);
                    // A net of a user-defined nettype is written whole.
                    const bool netValue = base.kind == Operand::Kind::Slot &&
                                                  base.id < d_.slots.size() &&
                                                  d_.slots[base.id].kind == SlotKind::Nettype
                                              ? value == storage
                                              : isFourState(value);
                    if (in.operands[i + 4].text == "net-part" &&
                        (base.kind != Operand::Kind::Slot || !isNetWriteSlot(d_, base.asSlot()) ||
                         source->operands.back().text != "foreign" || !netValue))
                        error(bw(b), "VPI net-part capability differs from physical storage",
                              in.loc);
                    if (in.operands[i + 4].text == "net-whole") {
                        const auto& offset = in.operands[i + 2];
                        const bool zero = offset.kind == Operand::Kind::Const &&
                                          offset.id < d_.constants.size() &&
                                          std::ranges::all_of(
                                              d_.constants[offset.id].aWords,
                                              [](auto word) { return word == 0; }) &&
                                          std::ranges::all_of(
                                              d_.constants[offset.id].bWords,
                                              [](auto word) { return word == 0; });
                        if (base.kind != Operand::Kind::Slot ||
                            !isNetWriteSlot(d_, base.asSlot()) || !zero ||
                            source->operands.size() != 2 ||
                            source->operands.back().text != "foreign" ||
                            storage.width != value.width || !netValue)
                            error(bw(b), "VPI whole-net capability differs from physical storage",
                                  in.loc);
                    }
                    if ((!isIntegral(storage) && !isReal(storage)) ||
                        ((isReal(storage) || isReal(value)) && storage.kind != value.kind))
                        error(bw(b), "VPI binding differs from numeric storage", in.loc);
                    if (base.kind == Operand::Kind::Slot && base.id < d_.slots.size() &&
                        ((d_.slots[base.id].kind == SlotKind::Var) !=
                         (in.operands[i + 4].text == "variable")))
                        error(bw(b), "VPI access kind differs from slot", in.loc);
                }
            }

        for (std::size_t b = 0; b < nb; ++b) {
            const auto& instrs = blocks[b].instrs;
            const auto where = bw(b);
            for (std::size_t k = 0; k < instrs.size(); ++k) {
                const Instr& in = instrs[k];
                for (const Operand& o : in.operands) {
                    if (o.kind != Operand::Kind::Temp) continue;
                    const auto t = [&] { return "temp %t" + std::to_string(o.id); };
                    if (o.id >= nt || defBlock[o.id] < 0) {
                        error(where, "use of undefined " + t(), in.loc);
                        continue;
                    }
                    const auto from = static_cast<Block>(defBlock[o.id]);
                    const auto to = static_cast<Block>(b);
                    const bool ok =
                        from == to ? defIndex[o.id] < static_cast<long>(k) : dominates(from, to);
                    if (!ok) {
                        error(where, t() + " is not defined before use", in.loc);
                    } else if (from != to && dominates.crossesWait(from, to)) {
                        // SIR_SPEC.md 5.1
                        error(where, t() + " is used after a wait", in.loc);
                    }
                }
                checkInstr(body, where, in, tempType, k ? &instrs[k - 1] : nullptr);
            }
        }
    }

    /// The type of a value operand, or void if it has none or is invalid.
    Type operandType(const Body& body, const Operand& o, const std::vector<Type>& tempType) const {
        switch (o.kind) {
            case Operand::Kind::Temp: return o.id < tempType.size() ? tempType[o.id] : voidType();
            case Operand::Kind::Const:
                return o.id < d_.constants.size() ? d_.constants[o.id].type : voidType();
            case Operand::Kind::Slot: return slotValueType(o);
            case Operand::Kind::Frame:
                return o.id < body.frame->size() ? (*body.frame)[o.id].type : voidType();
            default: return voidType();
        }
    }

    /// The value of a constant operand used as an index or a position, or
    /// nullopt if it is not a constant without x or z bits.
    std::optional<std::int64_t> constIndex(const Operand& o) const {
        if (o.kind != Operand::Kind::Const || o.id >= d_.constants.size()) return std::nullopt;
        const Constant& c = d_.constants[o.id];
        if (!isIntegral(c.type) || c.type.width == 0 || c.type.width > 64 || c.aWords.empty())
            return std::nullopt;
        for (const std::uint64_t b : c.bWords)
            if (b != 0) return std::nullopt;
        std::uint64_t v = c.aWords[0];
        const std::uint32_t w = c.type.width;
        if (isSigned(c.type) && w < 64 && ((v >> (w - 1)) & 1U) != 0) v |= ~std::uint64_t{0} << w;
        return static_cast<std::int64_t>(v);
    }

    /// What an element or bit write (store.elem, store.bits and their NBA
    /// forms) writes, as the write set records it (SIR_SPEC.md 3.4): the
    /// element and bits when the indices and the position are constants,
    /// the element when only the indices are, else the whole slot.
    SlotRange elementTarget(const Body& body, const Instr& in,
                            const std::vector<Type>& tempType) const {
        const auto& ops = in.operands;
        const SlotRange whole{ops[0].asSlot(), 0, 0, 0, 0};
        if (ops[0].id >= d_.slots.size()) return whole;
        const Slot& slot = d_.slots[ops[0].id];
        const bool bits =
            in.op == Op::StoreBits || in.op == Op::NbaBits || in.op == Op::NbaBitsDelay;
        const bool delayed = in.op == Op::NbaElemDelay || in.op == Op::NbaBitsDelay;
        // slot, indices..., [position,] value
        const std::size_t extra = (bits ? 3U : 2U) + (delayed ? 1U : 0U);
        if (ops.size() < extra) return whole;
        const std::size_t nIdx = ops.size() - extra;
        if (nIdx != slot.dims.size()) return whole;
        std::uint64_t elem = 0;
        for (std::size_t d = 0; d < nIdx; ++d) {
            const std::optional<std::int64_t> c = constIndex(ops[1 + d]);
            if (!c) return whole;
            const std::int64_t l = slot.dims[d].left;
            const std::int64_t r = slot.dims[d].right;
            const auto n = static_cast<std::uint64_t>((l < r ? r - l : l - r) + 1);
            const std::int64_t off = l <= r ? *c - l : l - *c;
            if (off < 0 || static_cast<std::uint64_t>(off) >= n) return whole;
            elem = elem * n + static_cast<std::uint64_t>(off);
        }
        SlotRange t{ops[0].asSlot(), static_cast<std::uint32_t>(elem), nIdx == 0 ? 0U : 1U,
                    bits ? ops[0].lsb : 0, bits ? ops[0].width : 0};
        if (bits) {
            const std::optional<std::int64_t> pos = constIndex(ops[1 + nIdx]);
            const std::uint32_t w =
                operandType(body, ops[ops.size() - (delayed ? 2 : 1)], tempType).width;
            const std::uint32_t limit = ops[0].width ? ops[0].width : slot.type.width;
            if (pos && *pos >= 0 && w != 0 && *pos <= limit && w <= limit - *pos) {
                t.lsb = ops[0].lsb + static_cast<std::uint32_t>(*pos);
                t.width = w;
            }
        }
        return t;
    }

    /// The type of the values a coverpoint's bin groups compare with: one
    /// integral type of 1 to 64 bits for every bound, wildcard pattern and
    /// value with x or z; void when the groups name no range.
    Type coverageRangeType(const CoverageRangeList& list, Type& subject, const char*& why) const {
        for (const auto& range : list) {
            const auto type =
                range.low->id < d_.constants.size() ? d_.constants[range.low->id].type : voidType();
            if (range.kind == CoverageRangeOperands::Kind::Range) {
                const auto highType = d_.constants[range.high->id].type;
                const auto lo = constIndex(*range.low);
                const auto hi = constIndex(*range.high);
                if (!lo || !hi || type != highType || !isIntegral(type) || type.width > 64) {
                    why = "coverage bounds require known constants of the point type";
                    return subject;
                }
                if (isSigned(type)
                        ? *lo > *hi
                        : static_cast<std::uint64_t>(*lo) > static_cast<std::uint64_t>(*hi)) {
                    why = "coverage range is reversed";
                    return subject;
                }
                if (subject == voidType()) subject = type;
                if (type != subject) why = "coverage bin groups need one point type";
            } else if (type.kind != TypeKind::U4 || type.width > 64 ||
                       (subject != voidType() && type.width != subject.width)) {
                why = "a coverage pattern is four-state and as wide as the point";
            }
        }
        return subject;
    }

    /// The counted bins of an item as a cross sees them.
    struct CrossPoint {
        bool point = false;                 ///< Not a cross.
        std::optional<std::uint32_t> bins;  ///< Nothing if a construction lays them out.
        std::uint32_t declarations = 0;     ///< That it lays out.
    };
    /// The number of tuples of a cross whose points are among `items`, or
    /// nothing if its points or the boxes of its bins are invalid or a cross
    /// with bins of its own has too many tuples. A point whose bins are not
    /// known counts as one, and has no bins that a cross could name.
    static std::optional<std::uint64_t> crossTuples(const CoverageItemGroups& groups,
                                                    std::uint32_t left, std::uint32_t right,
                                                    const std::vector<CrossPoint>& items) {
        std::vector<std::uint32_t> points{left, right};
        if (!groups.crossPoints.empty()) {
            if (groups.crossPoints[0] != left || groups.crossPoints[1] != right) return {};
            points = groups.crossPoints;
        }
        std::uint64_t product = 1;
        std::vector<std::uint32_t> sizes;
        sizes.reserve(points.size());
        for (std::size_t k = 0; k < points.size(); ++k) {
            const auto p = points[k];
            if (p >= items.size() || !items[p].point ||
                std::find(points.begin(), points.begin() + k, p) != points.begin() + k)
                return {};
            if (!items[p].bins && !groups.crossBins.empty()) return {};
            sizes.push_back(items[p].bins.value_or(1));
            product *= sizes.back();
            if (product > UINT32_MAX) return {};
        }
        if (!groups.crossBins.empty() && product > kCoverageCrossTuples) return {};
        for (const auto& bin : groups.crossBins)
            for (const auto& box : bin.boxes) {
                if (box.size() != points.size()) return {};
                for (std::size_t k = 0; k < box.size(); ++k)
                    for (const auto& range : box[k])
                        if (range.second >= sizes[k]) return {};
            }
        return product;
    }

    /// Whether an operand is a queue or dynamic array of values of a type.
    bool isArrayOf(Type array, Type element) const {
        return (array.kind == TypeKind::DynArray || array.kind == TypeKind::Queue) &&
               d_.types[array.detail.index()].value == element &&
               !d_.types[array.detail.index()].fixedRow;
    }

    /// A select expression over the points of a cross, whose types the
    /// constants `types` have.
    template <typename TypeOf>
    const char* crossSelectError(const std::vector<CoverageItemGroups::DeclaredSelect>& select,
                                 const std::vector<const Operand*>& types,
                                 const std::vector<CrossPoint>& points,
                                 const TypeOf& typeOf) const {
        using Op = CoverageItemGroups::DeclaredSelect::Op;
        const auto counted = [&](std::size_t k) {
            const auto type = typeOf(*types[k]);
            return isIntegral(type) && type.width != 0 && type.width <= 64;
        };
        static constexpr const char* kPointType =
            "declared coverage bins need a point type of 1 to 64 bits";
        for (const auto& step : select) {
            if (step.need && !isIntegral(typeOf(*step.need)))
                return "a matches count of declared cross bins must be integral";
            if (step.op == Op::Ordinals) {
                // Bins that the record counts.
                for (const auto& range : step.ordinals)
                    if (range.second >= points[step.point].bins.value_or(0))
                        return "declared cross bins name bins that a point lacks";
            } else if (step.op == Op::Bins) {
                if (step.declaration != UINT32_MAX &&
                    step.declaration >= points[step.point].declarations)
                    return "declared cross bins name a declaration that a point lacks";
                if (!step.intersects) continue;
                if (!counted(step.point)) return kPointType;
                Type subject = typeOf(*types[step.point]);
                if (const auto* error = declaredValuesError(step.values, typeOf, subject))
                    return error;
            } else if (step.op == Op::With || step.op == Op::Values) {
                for (std::size_t k = 0; k < types.size(); ++k)
                    if (!counted(k)) return kPointType;
                if (step.op == Op::With && !isArrayOf(typeOf(*step.kept), u2(1)))
                    return "the with clause of declared cross bins needs an array of bits";
                for (std::size_t k = 0; k < step.elements.size(); ++k)
                    if (!isArrayOf(typeOf(*step.elements[k]), typeOf(*types[k])))
                        return "the value tuples of declared cross bins need arrays of the types "
                               "of the points";
            }
        }
        return nullptr;
    }

    /// The bins of a cross that a construction lays out, whose points are
    /// among `items`, and valid.
    template <typename TypeOf>
    const char* declaredCrossError(const CoverageItemGroups::DeclaredCross& declared,
                                   const CoverageItemGroups& groups, std::uint32_t left,
                                   std::uint32_t right, const std::vector<CrossPoint>& items,
                                   const TypeOf& typeOf) const {
        std::vector<CrossPoint> points;
        for (const auto p :
             groups.crossPoints.empty() ? std::vector{left, right} : groups.crossPoints)
            points.push_back(items[p]);
        if (!groups.names.empty()) return "declared cross bins have names of their own";
        for (const auto& bin : declared.bins) {
            if (bin.source[0] >= d_.sources.size()) return "source file out of range";
            if (const auto* error = crossSelectError(bin.select, declared.types, points, typeOf))
                return error;
        }
        return nullptr;
    }

    template <typename TypeOf>
    const char* declaredValuesError(const std::vector<CoverageItemGroups::DeclaredValue>& values,
                                    const TypeOf& typeOf, Type& subject) const {
        const char* why = nullptr;
        for (const auto& value : values) {
            if (value.kind == CoverageItemGroups::DeclaredValue::Kind::Held) {
                coverageRangeType({value.held}, subject, why);
                if (why) return why;
            } else if (value.source[0] >= d_.sources.size()) {
                return "source file out of range";
            } else if (value.ofElements()) {
                const auto array = typeOf(*value.low);
                if ((array.kind != TypeKind::DynArray && array.kind != TypeKind::Queue) ||
                    !isIntegral(d_.types[array.detail.index()].value) ||
                    d_.types[array.detail.index()].fixedRow)
                    return "the elements of declared coverage bins must be integral";
            } else if (!isIntegral(typeOf(*value.low)) ||
                       (value.high && !isIntegral(typeOf(*value.high)))) {
                return "a value of declared coverage bins must be integral";
            }
        }
        return nullptr;
    }

    /// The declarations that a construction lays out: `typeOf` gives the type
    /// of an operand's value.
    template <typename TypeOf>
    const char* declaredBinsError(const CoverageItemGroups& groups,
                                  const CoverageItemGroups::Declared& declared, std::uint32_t bins,
                                  const TypeOf& typeOf, Type& subject) const {
        subject = typeOf(*declared.type);
        if (!isIntegral(subject) || subject.width == 0 || subject.width > 64)
            return "declared coverage bins need a point type of 1 to 64 bits";
        if (bins != 0 || !groups.sets.empty() || !groups.valueBins.empty() ||
            !groups.transitions.empty() || !groups.defaults.empty())
            return "declared coverage bins must be all the bins of the item";
        for (const auto& [value, name] : declared.constants)
            if (typeOf(*value) != subject || !constIndex(*value))
                return "a named value of declared coverage bins needs the point type";
        for (const auto& bin : declared.bins) {
            if (bin.source[0] >= d_.sources.size()) return "source file out of range";
            if (bin.size && !isIntegral(typeOf(*bin.size)))
                return "the size of declared coverage bins must be integral";
            if (const auto* error = declaredValuesError(bin.values, typeOf, subject)) return error;
            if (bin.kept) {
                if (!isArrayOf(typeOf(*bin.kept), u2(1)))
                    return "the with clause of declared coverage bins needs an array of bits";
            }
            for (const auto& alternative : bin.alternatives)
                for (const auto& step : alternative) {
                    if (!isIntegral(typeOf(*step.min)) || !isIntegral(typeOf(*step.max)))
                        return "a repetition of declared coverage bins must be integral";
                    if (const auto* error = declaredValuesError(step.values, typeOf, subject))
                        return error;
                }
        }
        return nullptr;
    }

    template <typename TypeOf>
    const char* coverageGroupsError(const CoverageItemGroups& groups, std::uint32_t bins,
                                    const TypeOf& typeOf) const {
        const char* why = nullptr;
        Type subject = voidType();
        if (groups.declared)
            if (const auto* error =
                    declaredBinsError(groups, *groups.declared, bins, typeOf, subject))
                return error;
        // Bounds fix the type; patterns are only checked against its width.
        for (int pass = 0; pass < 2 && !why; ++pass) {
            for (const auto& set : groups.sets)
                coverageRangeType(set, subject, why);
            for (const auto& d : groups.defaults)
                for (const auto& set : d.sets)
                    coverageRangeType(set, subject, why);
        }
        if (why) return why;
        if (!groups.valueBins.empty() && groups.countedValues() != bins)
            return "kernel-matched value bins must be all the value bins of the item";
        for (const auto& d : groups.defaults) {
            if (d.kind == CoverageItemGroups::DefaultKind::Array)
                for (const auto& set : d.sets)
                    for (const auto& range : set)
                        if (range.kind != CoverageRangeOperands::Kind::Range)
                            return "a default bin array holds known values";
        }
        return nullptr;
    }

    const char* coverageWatchError(const Body& body, const Instr& in,
                                   const std::vector<Type>& temps, const Instr* constructor) const {
        const auto& ops = in.operands;
        if (ops.size() < 7 || !constructor || constructor->op != Op::Syscall ||
            constructor->operands.size() < 11 ||
            constructor->operands[0].kind != Operand::Kind::Text ||
            constructor->operands[0].text != "$coverage.new" ||
            ops[1].kind != Operand::Kind::Temp || ops[1].asTemp() != constructor->result)
            return "clock registration must follow construction of its instance";
        const auto& definition = constructor->operands;
        const CoverageConstructorLayout layout(definition);
        const bool owned = layout.name == 2;
        const auto owner = owned ? operandType(body, definition[1], temps) : voidType();
        const auto binding = [&](const Operand& op) {
            Type type = voidType();
            if (op.kind == Operand::Kind::ClassField && isClass(owner) &&
                op.id < d_.classes.size() && op.member < d_.classes[op.id].fields.size() &&
                classes_.assignable(owner.object, ClassId{op.id})) {
                const auto& field = d_.classes[op.id].fields[op.member];
                if (field.dims.empty()) type = field.type;
            } else if (op.kind == Operand::Kind::Slot && op.id < d_.slots.size() && !op.lsb &&
                       !op.width && !op.firstElem && !op.numElems && d_.slots[op.id].dims.empty()) {
                type = d_.slots[op.id].type;
            } else if (op.kind == Operand::Kind::Const && op.id < d_.constants.size()) {
                type = d_.constants[op.id].type;
            }
            return isIntegral(type) && type.width >= 1 && type.width <= 64 ? type : voidType();
        };
        if (ops[2].kind != Operand::Kind::Text ||
            (ops[2].text != "posedge" && ops[2].text != "negedge") || binding(ops[3]).width != 1 ||
            ops[3].kind == Operand::Kind::Const)
            return "coverage clock requires an edge and a one-bit storage binding";
        std::size_t cur = 4;
        const auto count = [&]() -> std::optional<std::uint32_t> {
            if (cur >= ops.size() || binding(ops[cur]) != u2(32)) return {};
            const auto n = constIndex(ops[cur++]);
            if (!n || *n < 0 || static_cast<std::uint64_t>(*n) > UINT32_MAX) return {};
            return static_cast<std::uint32_t>(*n);
        };
        const auto operandU32 = [&](const Operand& o) -> std::optional<std::uint32_t> {
            const auto n = constIndex(o);
            if (!n || binding(o) != u2(32)) return {};
            return static_cast<std::uint32_t>(*n);
        };
        const auto operandS64 = [&](const Operand& o) -> std::optional<std::int64_t> {
            return binding(o) == s2(64) ? constIndex(o) : std::nullopt;
        };
        const char* why = nullptr;
        const auto records = parseCoverageItems(definition, layout, operandU32, operandS64, why);
        if (!records) return "clock registration must follow construction of its instance";
        for (const auto& record : *records) {
            if (record.groups.declared) return "a clocked coverage item needs constant bins";
            const auto decl = record.at;
            if (ops.size() - cur < 3) return "truncated clocked coverage item";
            if (binding(ops[cur++]).width != 1) return "clocked coverage guard must be one bit";
            const auto& input = ops[cur++];
            const auto subject = binding(input);
            const auto bins = count();
            if (!isIntegral(subject) || !bins || constIndex(definition[decl + 4]) != *bins)
                return "clocked coverage bin count must match its construction item";
            if (constIndex(definition[decl + 7]) != UINT32_MAX && constIndex(input) != 0)
                return "a clocked cross needs a zero subject";
            Type ranges = voidType();
            const char* rangeWhy = nullptr;
            for (const auto& set : record.groups.sets)
                coverageRangeType(set, ranges, rangeWhy);
            for (const auto& d : record.groups.defaults)
                for (const auto& set : d.sets)
                    coverageRangeType(set, ranges, rangeWhy);
            if (ranges != voidType() && ranges != subject)
                return "clocked coverage bin groups need the subject type";
            const auto rangeError = [&]() -> const char* {
                if (cur + 1 < ops.size() && ops[cur].kind == Operand::Kind::Text &&
                    ops[cur].text == "iff") {
                    if (binding(ops[cur + 1]).width != 1)
                        return "clocked bin guard must be one bit";
                    cur += 2;
                }
                const auto ranges = count();
                if (!ranges || !*ranges || *ranges > (ops.size() - cur) / 2)
                    return "invalid clocked coverage bin ranges";
                for (std::uint32_t r = 0; r < *ranges; ++r) {
                    const auto& left = ops[cur++];
                    const auto& right = ops[cur++];
                    if (left.kind == Operand::Kind::Text &&
                        (left.text == "wildcard" || left.text == "exact")) {
                        if (right.kind != Operand::Kind::Const ||
                            binding(right) != u4(subject.width))
                            return "clocked wildcard bin requires a four-state pattern of the "
                                   "subject width";
                        continue;
                    }
                    const auto lo = constIndex(left);
                    const auto hi = constIndex(right);
                    if (!lo || !hi || binding(left) != subject || binding(right) != subject)
                        return "clocked coverage bounds require known constants of the subject "
                               "type";
                    if (isSigned(subject)
                            ? *lo > *hi
                            : static_cast<std::uint64_t>(*lo) > static_cast<std::uint64_t>(*hi))
                        return "clocked coverage range is reversed";
                }
                return nullptr;
            };
            for (std::uint32_t b = 0; b < *bins; ++b)
                if (const auto* why = rangeError()) return why;
            while (cur < ops.size() && ops[cur].kind == Operand::Kind::Text &&
                   ops[cur].text == "illegal") {
                if (ops.size() - cur < 2 || ops[cur + 1].kind != Operand::Kind::Text ||
                    ops[cur + 1].text.empty() || constIndex(definition[decl + 7]) != UINT32_MAX)
                    return "invalid clocked illegal bin name or subject";
                cur += 2;
                if (const auto* why = rangeError()) return why;
            }
            const auto guards = record.groups.guards;
            if (guards) {
                if (cur >= ops.size() || ops[cur].kind != Operand::Kind::Text ||
                    ops[cur].text != "guards" || ops.size() - cur - 1 < guards)
                    return "clocked coverage needs a binding for each bin guard";
                ++cur;
                for (std::uint32_t g = 0; g < guards; ++g)
                    if (binding(ops[cur++]).width != 1) return "clocked bin guard must be one bit";
            }
            if (!record.groups.empty() && subject.width > 64)
                return "clocked coverage bin groups need a subject of at most 64 bits";
        }
        return cur == ops.size() ? nullptr : "unexpected trailing clocked coverage item";
    }

    void checkInstr(const Body& body, const std::string& bw, const Instr& in,
                    const std::vector<Type>& tempType, const Instr* previous) {
        const auto bad = [&](const std::string& why) {
            error(bw, std::string(opName(in.op)) + ": " + why, in.loc);
        };
        const auto* info = opInfo(in.op);
        if (!info) {
            bad("unknown opcode");
            return;
        }
        // Rule 9: every instruction has a source location.
        if (in.loc.line == 0)
            bad("no source location");
        else if (in.loc.file >= d_.sources.size())
            bad("source file out of range");

        checkValueType(in.type, bw, in.loc, true);
        if (info->result == OpResult::None) {
            if (in.result != kNone || in.type.kind != TypeKind::Void) bad("must not have a result");
        } else if ((in.result == kNone) != (in.type.kind == TypeKind::Void)) {
            bad("result and result type must come together");
        } else if (in.result == kNone && info->result == OpResult::Required) {
            bad("needs a result");
        } else if (in.result != kNone && isIntegral(in.type) && in.type.width == 0) {
            bad("the result has width 0");
        }

        const auto& ops = in.operands;
        const auto ty = [&](std::size_t i) { return operandType(body, ops[i], tempType); };
        const auto checkDpiSignature = [&] {
            DpiSignature signature{ops[2].text, {}, {}, {}};
            std::size_t next = 3;
            // Held by name: in C++20, and in the compilers before GCC 15 and
            // Clang 19, a range that is part of a temporary does not live on.
            const auto formals = dpiFormals(ops[2].text);
            if (!formals) return;
            for (const auto& formal : *formals)
                for (const auto& leaf : dpiLeaves(formal.type)) {
                    const auto& op = ops[next++];
                    if (!usesDpiFrames(formal)) {
                        signature.add(formal, leaf, ty(next - 1), {}, 0);
                        continue;
                    }
                    const auto& field = (*body.frame)[op.id];
                    const auto element = dpiArrayElement(d_, field, formal);
                    signature.add(formal, leaf, element, field.dims, isContainer(field.type));
                }
            const auto [it, inserted] =
                dpiSignatures_.try_emplace(ops[1].text, std::move(signature));
            if (!inserted && it->second != signature)
                bad("conflicting DPI signatures for one C linkage name");
        };
        const auto isValue = [&](std::size_t i) {
            const auto k = ops[i].kind;
            return k == Operand::Kind::Temp || k == Operand::Kind::Const;
        };
        const auto rawValue = [&](std::size_t i) {
            const auto& o = ops[i];
            return isValue(i) && o.edge == Edge::Any && o.firstElem == 0 && o.numElems == 0 &&
                   o.lsb == 0 && o.width == 0 && o.count == 0 && o.text.empty() && o.member == 0;
        };
        const auto nOps = [&](std::size_t n) {
            if (ops.size() != n) bad("expects " + std::to_string(n) + " operands");
            return ops.size() == n;
        };
        // Whether the instruction is all that a static initial process holds:
        // what it says is bound before the run (5.12).
        const auto descriptor = [&] {
            const auto* p = body.process;
            return p && p->kind == ProcessKind::Initial && p->blocks.size() == 1 &&
                   p->blocks[0].instrs.size() == 2 && &p->blocks[0].instrs[0] == &in &&
                   p->blocks[0].instrs[1].op == Op::Ret && p->parent.kind == Owner::Kind::None;
        };
        // A u2(32) constant naming a row of the assertion sites (5.12).
        const auto assertionSite = [&](const Operand& o) {
            if (o.kind != Operand::Kind::Const || o.id >= d_.constants.size() ||
                operandType(body, o, tempType) != u2(32))
                return false;
            const auto& c = d_.constants[o.id];
            return c.aWords.size() == 1 && c.aWords[0] < d_.assertionSites.size();
        };
        const Type rt = in.type;
        const auto eventTarget = [&](std::size_t i) {
            if (ty(i) != Type{TypeKind::Event, 0}) return false;
            if (ops[i].kind == Operand::Kind::Slot) return true;
            const auto& o = ops[i];
            return isValue(i) && o.edge == Edge::Any && o.firstElem == 0 && o.numElems == 0 &&
                   o.lsb == 0 && o.width == 0 && o.count == 0;
        };
        // A delay counts ticks, an integral value of any width; 2^64 or more
        // takes the time past the largest time when it runs (SIR_SPEC.md 1).
        const auto delayOk = [&](std::size_t i) { return isIntegral(ty(i)); };

        // Rule 2: slot operands refer to valid slots and ranges; frame,
        // subroutine and process operands are in their tables.
        for (const Operand& o : ops) {
            if (o.kind != Operand::Kind::ClassField && o.member != 0)
                bad("only class field IDs carry member numbers");
            const bool coverageField =
                o.kind == Operand::Kind::ClassField && in.op == Op::Syscall && !ops.empty() &&
                ops[0].kind == Operand::Kind::Text && ops[0].text == "$coverage.watch";
            if (!coverageField && !isObjectOp(in.op) &&
                (o.kind == Operand::Kind::Class || o.kind == Operand::Kind::ClassField ||
                 o.kind == Operand::Kind::VirtualSlot))
                bad("class metadata is not an ordinary value operand");
            switch (o.kind) {
                case Operand::Kind::Class:
                    if (o.id >= d_.classes.size()) bad("class out of range");
                    break;
                case Operand::Kind::ClassField:
                    if (o.id >= d_.classes.size() || o.member >= d_.classes[o.id].fields.size())
                        bad("class field out of range");
                    break;
                case Operand::Kind::VirtualSlot:
                    if (o.id >= d_.virtualSlots.size()) bad("virtual slot out of range");
                    break;
                case Operand::Kind::Slot:
                    if (!rangeOk(o)) bad("slot range is invalid");
                    break;
                case Operand::Kind::Frame:
                    if (o.id >= body.frame->size()) bad("frame variable out of range");
                    break;
                case Operand::Kind::Subroutine:
                    if (o.id >= d_.subroutines.size()) bad("subroutine out of range");
                    break;
                case Operand::Kind::Process:
                    if (o.id >= d_.processes.size()) bad("process out of range");
                    break;
                case Operand::Kind::NbaLayout:
                    if (o.id >= d_.nbaLayouts.size()) bad("NBA layout out of range");
                    break;
                case Operand::Kind::Pattern:
                    if (o.id >= d_.patterns.size()) bad("pattern layout out of range");
                    break;
                case Operand::Kind::Type:
                    if (o.id >= d_.types.size()) bad("type out of range");
                    break;
                case Operand::Kind::Const:
                    if (o.id >= d_.constants.size()) bad("constant out of range");
                    break;
                default: break;
            }
        }

        // Complete strength values are owned SSA metadata, not ordinary
        // operands, storage, handles or a new arithmetic state domain.
        if (rt.kind == TypeKind::Strength && in.op != Op::StrengthMake &&
            in.op != Op::StrengthMos && in.op != Op::StrengthLoad)
            bad("only strength.make/mos/load produce strength metadata");
        for (std::size_t i = 0; i < ops.size(); ++i) {
            if (ty(i).kind != TypeKind::Strength) continue;
            const auto& o = ops[i];
            if (o.kind != Operand::Kind::Temp || o.edge != Edge::Any || o.firstElem != 0 ||
                o.numElems != 0 || o.lsb != 0 || o.width != 0 || o.count != 0)
                bad("strength operands must be whole SSA values");
            if (in.op != Op::StrengthValue && in.op != Op::StrengthMos &&
                in.op != Op::StrengthDrive && in.op != Op::StrengthDriveDelay && in.op != Op::Br &&
                in.op != Op::BrIf &&
                !(in.op == Op::Syscall && !ops.empty() && ops[0].kind == Operand::Kind::Text &&
                  ((ops[0].text == "$strength.format" && i == 1) ||
                   (ops[0].text == "$sformatf.runtime.strength" && i >= 9 && (i - 9) % 5 == 0))))
                bad("strength metadata is not an ordinary operand");
        }

        for (std::size_t i = 0; i < ops.size(); ++i) {
            const auto& operand = ops[i];
            if (operand.kind == Operand::Kind::NbaLayout && (in.op != Op::NbaEvent || i != 0))
                bad("NBA layout IDs are only the first operand of nba.event");
            if (operand.kind == Operand::Kind::StrengthOrigin &&
                ((in.op != Op::StrengthDrive && in.op != Op::StrengthDriveDelay) || i != 0))
                bad("physical origin IDs are not ordinary operands");
            if (operand.kind == Operand::Kind::StrengthEdge &&
                ((in.op != Op::StrengthEdge && in.op != Op::StrengthEdgeDelay) || i != 0))
                bad("passive edge IDs are not ordinary operands");
            if (operand.kind != Operand::Kind::Slot || !isStrengthNet(d_, operand.asSlot()))
                continue;
            bool readOnly = in.op == Op::Load || in.op == Op::LoadElem ||
                            in.op == Op::StrengthLoad || in.op == Op::WaitEvent;
            if (i == 0 && (readOnlyForeignNetReference(body, in) || readOnlyNetReference(body, in)))
                readOnly = true;
            if ((in.op == Op::Call || in.op == Op::CallTask) && !ops.empty() &&
                ops[0].kind == Operand::Kind::Subroutine && ops[0].id < d_.subroutines.size() &&
                i > 0 && i <= d_.subroutines[ops[0].id].params.size()) {
                const auto dir = d_.subroutines[ops[0].id].params[i - 1].dir;
                readOnly = dir == Direction::Input || dir == Direction::ConstRef;
            }
            if (in.op == Op::Syscall && !ops.empty() && ops[0].kind == Operand::Kind::Text) {
                const auto& name = ops[0].text;
                static constexpr std::string_view calls[]{
                    "$display", "$displayb", "$displayo", "$displayh", "$write", "$writeb",
                    "$writeo", "$writeh", "$fdisplay", "$fdisplayb", "$fdisplayo", "$fdisplayh",
                    "$fwrite", "$fwriteb", "$fwriteo", "$fwriteh", "$sformatf", "$dumpvars",
                    "$dumpports",
                    // The clock of a property and the event of a covergroup.
                    "$assert.property", "$coverage.watch"};
                readOnly = std::ranges::find(calls, name) != std::end(calls);
            }
            if ((in.op == Op::OverrideStart && i >= 2) || (in.op == Op::OverrideStop && i >= 1) ||
                (in.op == Op::StoreOverride && i == 1))
                readOnly =
                    !ops.empty() && ops[0].kind == Operand::Kind::Text && ops[0].text == "force";
            if (!readOnly)
                bad("a strength net operand must be read-only; only its component publishes it");
        }

        // Rule 6, first half: a process declares every slot it writes.
        if (writesSlot(in.op) && body.process != nullptr && !ops.empty() &&
            ops[0].kind == Operand::Kind::Slot) {
            const Operand& o = ops[0];
            SlotRange target{o.asSlot(), o.firstElem, o.numElems, o.lsb, o.width};
            // A string character is written into the whole string of the
            // slot when the NBA applies.
            if (in.op != Op::Store && in.op != Op::Nba && in.op != Op::NbaDelay &&
                in.op != Op::DriveDelay && in.op != Op::DriveWholeDelay &&
                in.op != Op::NbaStrChar && in.op != Op::NbaStrCharDelay)
                target = elementTarget(body, in, tempType);
            bool covered = false;
            for (const SlotRange& w : body.process->writes)
                covered = covered || rangeCovered(d_.slots[o.id], w, target);
            if (!covered) bad("writes %s" + std::to_string(o.id) + " outside the write set");
        }

        // Element operations: the slot is an array and there is one index
        // per dimension (rule 11). Returns the number of indices.
        const auto elemSlot = [&]() -> const Slot* {
            if (ops.empty() || ops[0].kind != Operand::Kind::Slot || ops[0].id >= d_.slots.size())
                return nullptr;
            const Operand& o = ops[0];
            const bool bits =
                in.op == Op::StoreBits || in.op == Op::NbaBits || in.op == Op::NbaBitsDelay;
            if ((!bits && (o.lsb != 0 || o.width != 0)) || o.firstElem != 0 || o.numElems != 0)
                return nullptr;
            return &d_.slots[o.id];
        };
        // The element type and dimensions of the first operand of an
        // element or bit operation: a whole slot, or a frame variable
        // (SIR_SPEC.md 5.3, 7.4). A ref argument gives the dimensions of
        // what it refers to and no type.
        struct Base {
            Type type;
            const std::vector<ArrayDim>* dims = nullptr;
            bool frame = false;
        };
        const auto elemBase = [&]() -> std::optional<Base> {
            if (const Slot* s = elemSlot()) return Base{s->type, &s->dims, false};
            if (ops.empty() || ops[0].kind != Operand::Kind::Frame ||
                ops[0].id >= body.frame->size())
                return std::nullopt;
            const FrameVar& f = (*body.frame)[ops[0].id];
            return Base{f.type, &f.dims, true};
        };
        const auto indicesOk = [&](std::size_t first, std::size_t n) {
            for (std::size_t i = first; i < first + n; ++i)
                if (!isIntegral(ty(i))) return false;
            return true;
        };
        const auto windowOk = [&](Type t) {
            const Operand& o = ops[0];
            const std::uint32_t width = o.width ? o.width : t.width;
            return o.firstElem == 0 && o.numElems == 0 && o.lsb <= t.width &&
                   width <= t.width - o.lsb;
        };

        // A block operand at position i with its arguments: the target's
        // parameters must match (rule 3). Returns the position after them.
        const auto blockArgs = [&](std::size_t i, bool continuation) -> std::size_t {
            if (i >= ops.size() || ops[i].kind != Operand::Kind::Block) {
                bad("needs a block");
                return ops.size();
            }
            const Operand& o = ops[i];
            const std::size_t end = i + 1 + o.count;
            if (end > ops.size()) {
                bad("block arguments are missing");
                return ops.size();
            }
            if (o.id >= body.blocks->size()) return end;
            const auto& params = (*body.blocks)[o.id].params;
            if (continuation && (o.count != 0 || !params.empty())) {
                bad("the block after a wait takes no arguments");
                return end;
            }
            if (params.size() != o.count) {
                bad("bb" + std::to_string(o.id) + " takes " + std::to_string(params.size()) +
                    " arguments");
                return end;
            }
            for (std::size_t a = 0; a < o.count; ++a)
                if (ty(i + 1 + a) != params[a].type)
                    bad("argument " + std::to_string(a) + " of bb" + std::to_string(o.id) +
                        " has the wrong type");
            return end;
        };
        // The last operand is the block after a wait.
        const auto continuation = [&]() {
            if (ops.empty()) {
                bad("needs a block");
                return;
            }
            blockArgs(ops.size() - 1, true);
        };
        // The site of a property and the values one attempt of it keeps:
        // pairs of a local and its value in [at, end).
        const auto propertyInstance = [&](std::size_t site, std::size_t at, std::size_t end,
                                          std::string_view kind) {
            if (site >= ops.size() || !assertionSite(ops[site]) || at > end ||
                (end - at) % 2 != 0) {
                bad("needs an assertion site and pairs of a local and a value");
                return;
            }
            const auto found = propertyOfSite_.find(d_.constants[ops[site].id].aWords[0]);
            if (found == propertyOfSite_.end() ||
                !found->second->operands[3].text.starts_with(kind)) {
                bad("needs the site of a property that such instances start");
                return;
            }
            std::vector<SlotId> locals;
            const auto parts = propertyOperands(found->second->operands);
            for (auto i = parts.locals; i < parts.site; ++i)
                locals.push_back(found->second->operands[i].asSlot());
            for (; at < end; at += 2) {
                const bool constant = ops[at].kind == Operand::Kind::Const && ty(at) == u2(32) &&
                                      !d_.constants[ops[at].id].aWords.empty();
                const auto local = constant ? d_.constants[ops[at].id].aWords[0] : locals.size();
                if (local >= locals.size() || locals[local].index() >= d_.slots.size() ||
                    !(isIntegral(ty(at + 1)) || isReal(ty(at + 1))) ||
                    d_.slot(locals[local]).type != ty(at + 1))
                    bad("needs pairs of a local of the property and a value of its type");
            }
        };
        const auto implicitReceivers = classes_.receivers(body.owner);
        const auto receiverTarget = [&](const Operand& operand) {
            return operand.kind == Operand::Kind::Frame &&
                   std::binary_search(implicitReceivers.begin(), implicitReceivers.end(),
                                      operand.asFrame());
        };
        if (!ops.empty() && receiverTarget(ops[0]) &&
            (in.op == Op::Fstore || in.op == Op::StoreElem || in.op == Op::StoreBits ||
             (in.op == Op::RefMake && !rt.readOnlyRef)))
            bad("the implicit class receiver is not assignable or a mutable reference target");
        if (!ops.empty() && ops[0].kind == Operand::Kind::Frame && ops[0].id < body.frame->size()) {
            const auto& field = (*body.frame)[ops[0].id];
            if (field.type.kind == TypeKind::Ref && field.type.object != kNone &&
                field.type.readOnlyRef &&
                (in.op == Op::StoreRefElem || in.op == Op::StoreRefBits ||
                 in.op == Op::NbaRefElem || in.op == Op::NbaRefElemDelay ||
                 in.op == Op::NbaRefBits || in.op == Op::NbaRefBitsDelay))
                bad("cannot write through a read-only class reference");
            if (in.op == Op::Fstore && ops.size() == 2 && field.type.kind == TypeKind::Ref &&
                field.type.object != kNone &&
                !classReferenceShape(d_, *body.frame, *body.blocks, ops[1], field.dims))
                bad("class reference storage changes its declared shape");
        }
        const auto checkArgs = [&](const Subroutine& callee, std::size_t first, std::size_t end,
                                   std::size_t skip = 0) {
            if (skip > callee.params.size() || end < first ||
                end - first != callee.params.size() - skip) {
                bad("expects " +
                    std::to_string(callee.params.size() - std::min(skip, callee.params.size())) +
                    " arguments");
                return;
            }
            for (std::size_t a = skip; a < callee.params.size(); ++a) {
                const Param& prm = callee.params[a];
                const std::size_t i = first + a - skip;
                if (a == 0 && callee.classRole == ClassRole::Method && isClass(ty(i)) &&
                    classes_.assignable(ty(i).object, callee.classOwner))
                    continue;
                const bool place =
                    ops[i].kind == Operand::Kind::Slot || ops[i].kind == Operand::Kind::Frame;
                if ((prm.dir == Direction::Output || prm.dir == Direction::Inout) &&
                    receiverTarget(ops[i]))
                    bad("copyback cannot rebind the implicit class receiver");
                if (prm.dir == Direction::Ref || prm.dir == Direction::ConstRef) {
                    // A ref made by ref.make (SIR_SPEC.md 8).
                    if (!isValue(i) || ty(i).kind != TypeKind::Ref ||
                        (isClass(prm.type) && ty(i) != classRefType(prm.type.object) &&
                         (prm.dir != Direction::ConstRef ||
                          ty(i) != classRefType(prm.type.object, true))) ||
                        (isContainer(prm.type) && paramElements(callee, prm) == 0 &&
                         !equivalentValueTypes(d_, ty(i), refType(prm.type.detail))))
                        bad("argument '" + prm.name + "' must be a ref");
                    if (isClass(prm.type)) {
                        const auto* shape = prm.frameVar.index() < callee.frame.size()
                                                ? &callee.frame[prm.frameVar.index()].dims
                                                : nullptr;
                        if (!shape ||
                            !classReferenceShape(d_, *body.frame, *body.blocks, ops[i], *shape))
                            bad("class ref argument has the wrong shape or no typed origin");
                    }
                    continue;
                }
                if (paramElements(callee, prm) != 0) {
                    // A fixed-size unpacked array: a whole array slot, a
                    // run of its elements, or an array frame variable, with
                    // as many elements of the formal's type.
                    if (!place || argElements(body, ops[i]) != paramElements(callee, prm) ||
                        !fits(prm.type, elemType(body, ops[i])))
                        bad("argument '" + prm.name + "' must be an array of its shape");
                    continue;
                }
                const bool want = prm.dir != Direction::Input;
                if (want && receiverTarget(ops[i]))
                    bad("copyback cannot rebind the implicit class receiver");
                if (want ? !place : !isValue(i))
                    bad("argument '" + prm.name + "' must be " +
                        (want ? "a slot or frame variable" : "a value"));
                else if (!fits(prm.type, ty(i)))
                    bad("argument '" + prm.name + "' has the wrong type");
            }
        };

        if (isClass(rt)) {
            const bool producer =
                in.op == Op::ObjectNew || in.op == Op::ObjectCopy || in.op == Op::ObjectView ||
                in.op == Op::ObjectCast || in.op == Op::ObjectCastRequired ||
                in.op == Op::ObjectRead || in.op == Op::ObjectCall ||
                in.op == Op::ObjectCallDirect || in.op == Op::ObjectWeakNew ||
                in.op == Op::ObjectWeakLock || in.op == Op::Load || in.op == Op::LoadElem ||
                in.op == Op::Fload || in.op == Op::LoadRef || in.op == Op::LoadRefElem ||
                in.op == Op::ContainerRead || in.op == Op::QueuePopFront ||
                in.op == Op::QueuePopBack || in.op == Op::Call || in.op == Op::Select ||
                in.op == Op::ProcessSelf ||
                (in.op == Op::Syscall && !ops.empty() && ops[0].kind == Operand::Kind::Text &&
                 ops[0].text == "$coverage.owner");
            if (!producer) bad("instruction cannot manufacture a class handle");
        }
        if (rt.kind == TypeKind::Ref && rt.object != kNone && in.op != Op::RefMake &&
            in.op != Op::Fload && in.op != Op::ObjectRef && in.op != Op::ContainerCell &&
            in.op != Op::AssocCell)
            bad("instruction cannot manufacture a class reference");
        if (isObjectOp(in.op)) {
            std::vector<Type> types;
            types.reserve(ops.size());
            // An array argument has the type of its elements, in a slot as in a
            // frame variable; checkArgs compares how many there are.
            for (std::size_t i = 0; i < ops.size(); ++i)
                types.push_back(argElements(body, ops[i]) != 0 ? elemType(body, ops[i]) : ty(i));
            for (const auto& e : verifyObjectInstruction(d_, classes_, body.subroutine, in, types))
                bad(e.message);
            if (in.op == Op::ObjectNew && isClass(rt) && rt.object.index() < d_.classes.size()) {
                const auto constructor = d_.classes[rt.object.index()].constructor;
                if (constructor.index() < d_.subroutines.size())
                    checkArgs(d_.subroutines[constructor.index()], 0, ops.size(), 1);
            }
            if (in.op == Op::ObjectBaseInit && body.subroutine &&
                body.subroutine->classOwner.index() < d_.classes.size()) {
                const auto base = d_.classes[body.subroutine->classOwner.index()].base;
                if (base.index() < d_.classes.size() &&
                    d_.classes[base.index()].constructor.index() < d_.subroutines.size())
                    checkArgs(d_.subroutines[d_.classes[base.index()].constructor.index()], 0,
                              ops.size(), 1);
            }
            const bool direct = in.op == Op::ObjectCallDirect || in.op == Op::ObjectCallTaskDirect;
            const bool virtualCall = in.op == Op::ObjectCall || in.op == Op::ObjectCallTask;
            const bool task = in.op == Op::ObjectCallTask || in.op == Op::ObjectCallTaskDirect;
            if (direct && !ops.empty() && ops[0].kind == Operand::Kind::Subroutine &&
                ops[0].id < d_.subroutines.size())
                checkArgs(d_.subroutines[ops[0].id], 1, ops.size() - (task ? 1 : 0));
            if (virtualCall && !ops.empty() && ops[0].kind == Operand::Kind::VirtualSlot &&
                ops[0].id < d_.virtualSlots.size())
                checkArgs(virtualSignature(d_.virtualSlots[ops[0].id]), 1,
                          ops.size() - (task ? 1 : 0));
            if (task) continuation();
            return;
        }

        // SIR_SPEC 5.1: these instructions consume SSA values (temps or constants).
        // The schema gives their arity; their individual type relations follow.
        if (info->operands != OpOperands::Custom) {
            for (std::size_t i = 0; i < ops.size(); ++i) {
                if (!isValue(i)) {
                    bad("operands must be values");
                    break;
                }
            }
            if (!nOps(static_cast<std::size_t>(info->operands))) return;
        }

        // Rule 1: operand and result types.
        switch (in.op) {
            case Op::ObjectNew:
            case Op::ObjectCopy:
            case Op::ObjectView:
            case Op::ObjectCastCheck:
            case Op::ObjectCast:
            case Op::ObjectCastRequired:
            case Op::ObjectId:
            case Op::ObjectSeed:
            case Op::ObjectRandstate:
            case Op::ObjectRandstateSet:
            case Op::ObjectElementMode:
            case Op::ObjectElementModeSet:
            case Op::ObjectElementModeResize:
            case Op::ObjectRead:
            case Op::ObjectWrite:
            case Op::ObjectRef:
            case Op::ObjectInit:
            case Op::ObjectStageBegin:
            case Op::ObjectStageBody:
            case Op::ObjectStageEnd:
            case Op::ObjectBaseInit:
            case Op::ObjectCall:
            case Op::ObjectCallDirect:
            case Op::ObjectCallTask:
            case Op::ObjectCallTaskDirect:
            case Op::ObjectWeakNew:
            case Op::ObjectWeakLock:
            case Op::ObjectWeakClear: break;  // Checked above with class descriptors.
            case Op::SemaphoreNew:
            case Op::SemaphorePut:
            case Op::SemaphoreTryget:
            case Op::SemaphoreGet:
            case Op::MailboxNew:
            case Op::MailboxBound:
            case Op::MailboxWait:
            case Op::MailboxNotify: {
                // SIR_SPEC.md 7.8: handles of the built-in semaphore and mailbox classes.
                const bool semaphore = in.op == Op::SemaphoreNew || in.op == Op::SemaphorePut ||
                                       in.op == Op::SemaphoreTryget || in.op == Op::SemaphoreGet;
                const auto ofClass = [&](Type t) {
                    if (!isClass(t) || t.object.index() >= d_.classes.size()) return false;
                    const auto& name = d_.classes[t.object.index()].name;
                    return semaphore ? name == "std::semaphore"
                                     : name.starts_with("std::mailbox#(");
                };
                const bool counted = in.op == Op::SemaphoreNew || in.op == Op::SemaphorePut ||
                                     in.op == Op::SemaphoreTryget || in.op == Op::SemaphoreGet ||
                                     in.op == Op::MailboxNew;
                const bool waits = in.op == Op::SemaphoreGet || in.op == Op::MailboxWait;
                if (!nOps(1 + (counted ? 1 : 0) + (waits ? 1 : 0))) break;
                if (!isValue(0) || !ofClass(ty(0)))
                    bad(semaphore ? "needs a semaphore handle" : "needs a mailbox handle");
                if (counted && (!isValue(1) || ty(1) != s2(32))) bad("needs an s2<32> count");
                if ((in.op == Op::SemaphoreTryget || in.op == Op::MailboxBound) && rt != s2(32))
                    bad("gives s2<32>");
                if (waits) continuation();
                break;
            }
            case Op::Randomize:
            case Op::RandomizeVars: {
                // SIR_SPEC.md 5.11: a set, the object or the references, then
                // the values the set's Argument rows read; result s2<32>.
                if (rt != s2(32)) bad("gives s2<32>");
                if (ops.empty() || ops[0].kind != Operand::Kind::ConstraintSet) {
                    bad("needs a constraint set");
                    break;
                }
                const auto setId = ConstraintSetId{ops[0].id};
                const bool none = setId == kNone;
                if (!none && ops[0].id >= d_.constraintSets.size()) {
                    bad("constraint set out of range");
                    break;
                }
                const ConstraintSet* set = none ? nullptr : &d_.constraintSets[ops[0].id];
                std::size_t first = 1;
                if (in.op == Op::Randomize) {
                    if (set != nullptr && set->owner != kNone) bad("an inline set has no class");
                    if (ops.size() < 2 || !isValue(1) || !isClass(ty(1))) {
                        bad("needs a class value");
                        break;
                    }
                    if (set != nullptr)
                        for (const auto field : set->fields) {
                            auto c = ty(1).object;
                            while (c != kNone && c.index() < d_.classes.size() &&
                                   c != field.declaring)
                                c = d_.classes[c.index()].base;
                            if (c != field.declaring)
                                bad("a named variable belongs to another class");
                        }
                    first = 2;
                } else {
                    if (set == nullptr || set->owner != kNone) {
                        bad("needs a variable set");
                        break;
                    }
                    first = 1 + set->references;
                    if (ops.size() < first) {
                        bad("needs a reference per variable");
                        break;
                    }
                    for (std::size_t k = 1; k < first; ++k)
                        if (!isValue(k) || ty(k).kind != TypeKind::Ref)
                            bad("variables are references");
                }
                std::vector<Type> given;
                for (std::size_t k = first; k < ops.size(); ++k)
                    given.push_back(isValue(k) ? ty(k) : voidType());
                if (std::ranges::contains(given, voidType())) bad("an argument is a value");
                const auto wrong = randomizeArgumentError(d_, setId, given);
                if (!wrong.empty()) bad(std::string(wrong));
                break;
            }
            case Op::ClockingDrive: {
                // SIR_SPEC.md 5.13: the block's event slot, a u2(32)
                // constant naming its output, the value of the selected
                // bits, a u2(64) cycle count and, for a select, the
                // position of its low bit in the output.
                if (ops.size() != 4 && ops.size() != 5) {
                    bad("needs a block, an output, a value, a cycle count and a position");
                    break;
                }
                const ClockingBlock* block = nullptr;
                if (ops[0].kind == Operand::Kind::Slot && ops[0].lsb == 0 && ops[0].width == 0 &&
                    ops[0].firstElem == 0 && ops[0].numElems == 0)
                    for (const auto& b : d_.clockingBlocks)
                        if (b.event.index() == ops[0].id) block = &b;
                const auto& c = ops[1];
                if (block == nullptr || c.kind != Operand::Kind::Const ||
                    c.id >= d_.constants.size() || ty(1) != u2(32) ||
                    d_.constants[c.id].aWords.size() != 1 ||
                    d_.constants[c.id].aWords[0] >= block->outputs.size()) {
                    bad("needs the event slot of a clocking block and the number of its output");
                    break;
                }
                const auto& target = block->outputs[d_.constants[c.id].aWords[0]].target;
                if (!validSlotRange(d_, target)) break;  // Reported with the block.
                const Type t = d_.slot(target.slot).type;
                const auto width = target.width == 0 ? t.width : target.width;
                const Type v = ty(2);
                if (!isValue(2) || !isIntegral(v) || !sameDomain(v, t) || v.width > width ||
                    (ops.size() == 4 && v.width != width))
                    bad("value must be integral, in the output's domain and as wide as the "
                        "output or its select");
                if (!isValue(3) || ty(3) != u2(64)) bad("the cycle count must be u2(64)");
                if (ops.size() == 5 && (!isValue(4) || !isIntegral(ty(4))))
                    bad("the position must be integral");
                break;
            }
            case Op::DesignError:
                // SIR_SPEC.md 5.10: one text operand, the message.
                if (!nOps(1)) break;
                if (ops[0].kind != Operand::Kind::Text || ops[0].text.empty())
                    bad("needs the text of the error");
                break;
            case Op::ProcessSelf:
            case Op::ProcessStatus:
            case Op::ProcessKill:
            case Op::ProcessAwait:
            case Op::ProcessRandstate:
            case Op::ProcessRandstateSet:
            case Op::ProcessSrandom:
            case Op::ProcessSuspend:
            case Op::ProcessSuspendOther:
            case Op::ProcessResume: {
                // SIR_SPEC.md 7.7: handles of the built-in process class.
                const auto processClass = [&](Type t) {
                    return isClass(t) && t.object.index() < d_.classes.size() &&
                           d_.classes[t.object.index()].name == "std::process";
                };
                if (in.op == Op::ProcessSelf) {
                    nOps(0);
                    if (!processClass(rt)) bad("process.self needs a result of the process class");
                    break;
                }
                const bool wait = in.op == Op::ProcessAwait || in.op == Op::ProcessSuspend;
                const bool second =
                    wait || in.op == Op::ProcessRandstateSet || in.op == Op::ProcessSrandom;
                if (!nOps(second ? 2 : 1)) break;
                if (!isValue(0) || !processClass(ty(0))) bad("needs a handle of the process class");
                if (in.op == Op::ProcessStatus && rt != s2(32)) bad("process.status gives s2<32>");
                if (in.op == Op::ProcessRandstate && rt != Type{TypeKind::String, 0})
                    bad("process.randstate gives a string");
                if (in.op == Op::ProcessRandstateSet &&
                    (!isValue(1) || ty(1) != Type{TypeKind::String, 0}))
                    bad("process.randstate.set needs a string");
                if (in.op == Op::ProcessSrandom && (!isValue(1) || ty(1) != u2(32)))
                    bad("process.srandom needs an i2<32> seed");
                if (wait) continuation();
                break;
            }
            case Op::FormatPattern: {
                if (rt != Type{TypeKind::String, 0}) bad("pattern result must be string");
                if (ops.size() < 2 || ops[0].kind != Operand::Kind::Pattern ||
                    ops[0].id >= d_.patterns.size() || ops[1].kind != Operand::Kind::Text ||
                    (ops[1].text != "named" && ops[1].text != "positional")) {
                    bad("pattern needs a layout and named/positional mode");
                    break;
                }
                std::vector<Type> actual;
                for (std::size_t i = 2; i < ops.size(); ++i) {
                    if (!isValue(i)) bad("pattern payload must be a value");
                    actual.push_back(ty(i));
                }
                if (patterns_.errors.empty() &&
                    !patternArguments(d_, PatternId{ops[0].id}, patterns_.shapes, actual))
                    bad("pattern payload does not match the layout");
                break;
            }
            case Op::ContainerNew:
            case Op::ContainerCopy:
            case Op::ContainerSnapshot:
            case Op::ContainerPack: {
                const Type* element = containerElement(rt);
                if (!element) {
                    bad("result needs a container descriptor");
                    break;
                }
                if (rt.kind == TypeKind::Assoc && in.op == Op::ContainerPack) {
                    bad("associative literal requires keys");
                    break;
                }
                if (in.op == Op::ContainerPack) {
                    for (std::size_t i = 0; i < ops.size(); ++i)
                        if (!isValue(i) || !equivalentValueTypes(d_, ty(i), *element))
                            bad("packed value must have the container element type");
                    if (const auto size = d_.typeEntry(rt.detail).fixedSize;
                        size != 0 && size != ops.size())
                        bad("a dynamic array of a fixed size takes that many values");
                    break;
                }
                const bool make = in.op == Op::ContainerNew;
                if (make && d_.typeEntry(rt.detail).fixedSize != 0)
                    bad("a dynamic array of a fixed size has no other size");
                if (!nOps(make ? 2 : 1)) break;
                const std::size_t source = make ? 1 : 0;
                if (!isValue(source) || !matchingContainerElements(ty(source), rt))
                    bad("source must be a container with the same element type");
                if (in.op == Op::ContainerSnapshot && rt != ty(0))
                    bad("snapshot must preserve its source value type");
                if (make && (rt.kind != TypeKind::DynArray || !isValue(0) || ty(0) != s4(64)))
                    bad("construction needs a dynamic array and a signed four-state 64-bit size");
                break;
            }
            case Op::ContainerSize:
            case Op::ContainerRead: {
                const bool read = in.op == Op::ContainerRead;
                if (read && !ops.empty() && isValue(0) && ty(0).kind == TypeKind::Assoc &&
                    containerElement(ty(0))) {
                    const auto& assoc = d_.typeEntry(ty(0).detail);
                    if (ops.size() > 1 && ops[1].kind == Operand::Kind::Text) {
                        if (!nOps(4)) break;
                        if (ops[1].text != "key" || !isValue(2) || ty(2) != u2(64) ||
                            ops[3].kind != Operand::Kind::Const ||
                            ops[3].id >= d_.constants.size()) {
                            bad("invalid associative iterator binding");
                            break;
                        }
                        const auto& field = d_.constants[ops[3].id];
                        if (field.type != u2(32) || field.aWords.size() != 1 ||
                            field.aWords[0] >= assoc.keyParts.size() ||
                            rt != assoc.keyParts[field.aWords[0]])
                            bad("invalid associative iterator component");
                    } else if (nOps(assoc.keyParts.size() + 1)) {
                        for (std::size_t j = 0; j < assoc.keyParts.size(); ++j)
                            if (!isValue(j + 1) || !keyFits(ty(j + 1), assoc.keyParts[j]))
                                bad("invalid associative key component");
                        if (rt != assoc.value) bad("invalid associative read result");
                    }
                    break;
                }
                if (!nOps(read ? 2 : 1)) break;
                const Type* element = containerElement(ty(0));
                if (!isValue(0) || !element) {
                    bad("needs a container value");
                    break;
                }
                if (rt != (read ? *element : u2(64))) bad("incorrect container result type");
                if (read && (!isValue(1) || !isIntegral(ty(1)) || ty(1).width == 0))
                    bad("element index must be integral");
                break;
            }
            case Op::AssocFind:
            case Op::AssocNext:
            case Op::AssocPrev: {
                // %r:s2<64> = assoc.find|next|prev <assoc value>, <key part>...
                if (ops.empty() || !isValue(0) || ty(0).kind != TypeKind::Assoc) {
                    bad("needs an associative array value");
                    break;
                }
                const auto& assoc = d_.typeEntry(ty(0).detail);
                if (!nOps(1 + assoc.keyParts.size())) break;
                for (std::size_t j = 0; j < assoc.keyParts.size(); ++j)
                    if (!isValue(1 + j) || !keyFits(ty(1 + j), assoc.keyParts[j]))
                        bad("invalid associative key component");
                if (rt != s2(64)) bad("incorrect associative position type");
                break;
            }
            case Op::AssocErase: {
                // assoc.erase !T, <receiver ref>, <position>
                if (!nOps(3)) break;
                if (ops[0].kind != Operand::Kind::Type ||
                    containerValueType(d_, ops[0].asType()).kind != TypeKind::Assoc) {
                    bad("needs an associative array type row");
                    break;
                }
                if (!isValue(1) || ty(1) != refType(ops[0].asType()))
                    bad("invalid associative receiver");
                if (!isValue(2) || !isIntegral(ty(2)) || ty(2).width == 0)
                    bad("element position must be integral");
                break;
            }
            case Op::ContainerCell:
            case Op::ContainerAssign:
            case Op::ContainerWrite:
            case Op::ContainerClear:
            case Op::ContainerSwapValues:
            case Op::QueueInsert:
            case Op::QueuePushFront:
            case Op::QueuePushBack:
            case Op::QueuePopFront:
            case Op::QueuePopBack:
            case Op::QueueErase:
            case Op::AssocDefault:
            case Op::AssocCell: {
                const bool indexed = in.op == Op::ContainerCell || in.op == Op::ContainerWrite ||
                                     in.op == Op::QueueInsert || in.op == Op::QueueErase;
                const bool writes = in.op == Op::ContainerWrite || in.op == Op::QueueInsert ||
                                    in.op == Op::QueuePushFront || in.op == Op::QueuePushBack;
                const bool assign = in.op == Op::ContainerAssign;
                const bool swap = in.op == Op::ContainerSwapValues;
                if (!ops.empty() && ops[0].kind == Operand::Kind::Type &&
                    containerValueType(d_, ops[0].asType()).kind == TypeKind::Assoc) {
                    const auto id = ops[0].asType();
                    const auto& assoc = d_.typeEntry(id);
                    if (in.op == Op::ContainerWrite) {
                        if (!nOps(3 + assoc.keyParts.size())) break;
                        for (std::size_t j = 0; j < assoc.keyParts.size(); ++j)
                            if (!isValue(2 + j) || !keyFits(ty(2 + j), assoc.keyParts[j]))
                                bad("invalid associative key component");
                        if (!isValue(ops.size() - 1) ||
                            !equivalentValueTypes(d_, ty(ops.size() - 1), assoc.value))
                            bad("invalid associative element");
                    } else if (assign) {
                        if (!nOps(3)) break;
                        if (!isValue(2) || !matchingContainerElements(ty(2), assocType(id)))
                            bad("incompatible associative source");
                    } else if (in.op == Op::ContainerClear) {
                        if (!nOps(2)) break;
                    } else if (in.op == Op::AssocDefault) {
                        // The element that a missing key gives, or none for the type's default.
                        if (ops.size() != 2 && !nOps(3)) break;
                        if (ops.size() == 3 &&
                            (!isValue(2) || !equivalentValueTypes(d_, ty(2), assoc.value)))
                            bad("invalid associative element");
                    } else if (in.op == Op::AssocCell) {
                        // The element of an entry, created when missing (SIR_SPEC.md 5.8).
                        if (!nOps(2 + assoc.keyParts.size())) break;
                        for (std::size_t j = 0; j < assoc.keyParts.size(); ++j)
                            if (!isValue(2 + j) || !keyFits(ty(2 + j), assoc.keyParts[j]))
                                bad("invalid associative key component");
                        if (rt != refTypeOf(assoc.value, rt.readOnlyRef))
                            bad("cell ref result must describe the element target");
                    } else {
                        bad("invalid associative array operation");
                        break;
                    }
                    if (!isValue(1) || ty(1) != refType(id)) bad("invalid associative receiver");
                    break;
                }
                const std::size_t n = swap ? 4 : 2 + (indexed ? 1 : 0) + (writes || assign ? 1 : 0);
                if (!nOps(n)) break;
                if (ops[0].kind != Operand::Kind::Type) {
                    bad("needs a container type row");
                    break;
                }
                const Type receiver = containerValueType(d_, ops[0].asType());
                const Type* element = containerElement(receiver);
                if (!element) {
                    bad("needs a container type row");
                    break;
                }
                if (!isValue(1) || ty(1) != refType(receiver.detail))
                    bad("receiver must be a captured ref to this container type");
                const bool queue = in.op != Op::ContainerCell && in.op != Op::ContainerWrite &&
                                   in.op != Op::ContainerClear && !assign && !swap;
                if (queue && receiver.kind != TypeKind::Queue) bad("method needs a queue receiver");
                if (indexed && (!isValue(2) || !isIntegral(ty(2)) || ty(2).width == 0))
                    bad("element index must be integral");
                if (swap)
                    for (std::size_t i = 2; i < 4; ++i)
                        if (!isValue(i) || !isIntegral(ty(i)) || ty(i).width == 0)
                            bad("swap index must be integral");
                if (assign) {
                    if (!isValue(2) || !matchingContainerElements(ty(2), receiver))
                        bad("assignment source must have an equivalent element type");
                }
                if (writes && (!isValue(n - 1) || !equivalentValueTypes(d_, ty(n - 1), *element)))
                    bad("written value must have the container element type");
                if (in.op == Op::ContainerCell) {
                    if (rt != refTypeOf(*element, rt.readOnlyRef))
                        bad("cell ref result must describe the element target");
                } else if ((in.op == Op::QueuePopFront || in.op == Op::QueuePopBack) &&
                           rt != *element) {
                    bad("pop result must have the container element type");
                }
                break;
            }
            case Op::Load:
                if (!nOps(1)) break;
                if (ops[0].kind != Operand::Kind::Slot)
                    bad("bad operands");
                else if (ty(0) != rt)
                    bad("result type differs from the slot range " + toString(ty(0)));
                break;
            case Op::Store:
            case Op::Nba:
                if (nOps(2)) {
                    if (ops[0].kind != Operand::Kind::Slot || !isValue(1))
                        bad("bad operands");
                    else if (!fits(ty(0), ty(1)))
                        bad("value type " + toString(ty(1)) + " does not fit " + toString(ty(0)));
                }
                break;
            case Op::NbaEvent: {
                if (ops.size() < 2 || ops[0].kind != Operand::Kind::NbaLayout ||
                    ops[0].id >= d_.nbaLayouts.size()) {
                    bad("needs a valid NBA layout and a typed repeat count");
                    break;
                }
                const auto& layout = d_.nbaLayouts[ops[0].id];
                if (!rawValue(1) || !isIntegral(ty(1)) || ty(1).width == 0)
                    bad("repeat count must be a captured integral value");
                if (ops.size() != layout.values.size() + 2) {
                    bad("captured operand count differs from layout");
                    break;
                }
                for (std::size_t i = 0; i < layout.values.size(); ++i)
                    if (!rawValue(i + 2) || ty(i + 2) != layout.values[i])
                        bad("captured value type differs from layout");
                if (body.process != nullptr)
                    for (const auto& target : nbaWrites(layout)) {
                        if (target.slot.index() >= d_.slots.size()) continue;
                        bool covered = false;
                        for (const auto& write : body.process->writes)
                            covered = covered || rangeCovered(d_.slot(target.slot), write, target);
                        if (!covered) bad("NBA target is outside the write set");
                    }
                break;
            }
            case Op::NbaDelay:
                if (nOps(3)) {
                    if (ops[0].kind != Operand::Kind::Slot || !isValue(1) || !isValue(2))
                        bad("bad operands");
                    else if (!fits(ty(0), ty(1)))
                        bad("value type " + toString(ty(1)) + " does not fit " + toString(ty(0)));
                    else if (!delayOk(2))
                        bad("the delay must be integral");
                }
                break;
            case Op::DriveDelay: {
                if (body.process == nullptr || body.process->kind != ProcessKind::Cont)
                    bad("only a cont process writes with it");
                if (ops.size() < 5 || (ops.size() - 5) % 2 != 0) {
                    bad("expects five operands followed by complete side target/value pairs");
                    break;
                }
                if (ops[0].kind != Operand::Kind::Slot || !isValue(1) || !fits(ty(0), ty(1)) ||
                    !isIntegral(ty(0)) || !delayOk(2) || !delayOk(3) || !delayOk(4))
                    bad("needs an integral slot range, a value of its type and three integral "
                        "delays");
                for (std::size_t i = 5; i + 1 < ops.size(); i += 2) {
                    const auto& o = ops[i];
                    if (o.kind != Operand::Kind::Slot || o.id >= d_.slots.size()) {
                        bad("side target must be a scalar two-state slot bit");
                        continue;
                    }
                    const Slot& slot = d_.slots[o.id];
                    if (!slot.dims.empty() || !isIntegral(slot.type) || isFourState(slot.type) ||
                        o.width != 1 || o.firstElem != 0 || o.numElems > 1 || !isValue(i + 1) ||
                        !fits(ty(i), ty(i + 1)))
                        bad("side target/value must be a fitting scalar two-state bit");
                    const SlotRange side{o.asSlot(), o.firstElem, o.numElems, o.lsb, o.width};
                    for (std::size_t j = 0; j < i; j = j == 0 ? 5 : j + 2) {
                        const auto& other = ops[j];
                        if (other.kind != Operand::Kind::Slot || other.id != o.id) continue;
                        if (overlaps(slot, side,
                                     {other.asSlot(), other.firstElem, other.numElems, other.lsb,
                                      other.width}))
                            bad("side target overlaps the primary or another side target");
                    }
                    bool covered = false;
                    if (body.process)
                        for (const SlotRange& w : body.process->writes)
                            covered = covered || rangeCovered(slot, w, side);
                    if (!covered) bad("side target writes outside the write set");
                }
                break;
            }
            case Op::DriveWholeDelay: {
                // The fields of one net of a user-defined nettype, or of one
                // driver of it, with one delay (SIR_SPEC.md 5.4).
                if (body.process == nullptr || body.process->kind != ProcessKind::Cont)
                    bad("only a cont process writes with it");
                if (ops.size() < 3 || ops.size() % 2 == 0) {
                    bad("expects a target, a value and a delay, and further target/value pairs");
                    break;
                }
                if (!delayOk(2)) bad("the delay must be integral");
                std::vector<SlotRange> targets;
                for (std::size_t i = 0; i < ops.size(); i += i == 0 ? 3 : 2) {
                    const auto& o = ops[i];
                    if (o.kind != Operand::Kind::Slot || o.id >= d_.slots.size() ||
                        d_.slots[o.id].kind != SlotKind::Nettype) {
                        bad("target must be a net of a user-defined nettype");
                        continue;
                    }
                    const Slot& slot = d_.slots[o.id];
                    if (!isValue(i + 1) || !fits(ty(i), ty(i + 1)))
                        bad("value type " + toString(ty(i + 1)) + " does not fit " +
                            toString(ty(i)));
                    if (elementCount(slot) > 1 && o.numElems != 1)
                        bad("target must be one element");
                    const SlotRange range{o.asSlot(), o.firstElem, o.numElems, o.lsb, o.width};
                    if (std::ranges::any_of(
                            targets, [&](const auto& t) { return overlaps(slot, t, range); }))
                        bad("targets overlap");
                    if (body.process &&
                        std::ranges::none_of(body.process->writes, [&](const SlotRange& w) {
                            return rangeCovered(slot, w, range);
                        }))
                        bad("target writes outside the write set");
                    targets.push_back(range);
                }
                break;
            }
            case Op::WritesBegin:
            case Op::WritesEnd:
                // The kind of the writes and their delay (SIR_SPEC.md 5.3);
                // checkJoinedWrites has the pairs.
                if (ops.size() > 2 ||
                    (!ops.empty() && (ops[0].kind != Operand::Kind::Text || ops[0].text != "nba")))
                    bad("expects no operand, or \"nba\" and a delay");
                else if (ops.size() == 2 && !delayOk(1))
                    bad("the delay must be integral");
                break;
            case Op::NbaStrChar:
            case Op::NbaStrCharDelay: {
                // A string variable slot or a ref to a string, an index per
                // dimension, the character's index, the byte and, delayed,
                // the delay (SIR_SPEC.md 5.3; SCHEDULER_SPEC.md 13).
                const bool delayed = in.op == Op::NbaStrCharDelay;
                const std::vector<ArrayDim>* dims = nullptr;
                Type target{};
                if (!ops.empty() && ops[0].kind == Operand::Kind::Slot &&
                    ops[0].id < d_.slots.size() && ops[0].lsb == 0 && ops[0].width == 0 &&
                    ops[0].firstElem == 0 && ops[0].numElems == 0 &&
                    d_.slots[ops[0].id].kind == SlotKind::Var) {
                    target = d_.slots[ops[0].id].type;
                    dims = &d_.slots[ops[0].id].dims;
                } else if (!ops.empty() && ops[0].kind == Operand::Kind::Frame &&
                           ops[0].id < body.frame->size() &&
                           (*body.frame)[ops[0].id].type.kind == TypeKind::Ref) {
                    target = (*body.frame)[ops[0].id].target;
                    dims = &(*body.frame)[ops[0].id].dims;
                }
                if (dims == nullptr || target.kind != TypeKind::String) {
                    bad("needs a string variable slot or a ref to a string");
                    break;
                }
                const std::size_t n = dims->size();
                if (ops.size() != n + 3 + (delayed ? 1 : 0)) {
                    bad(delayed
                            ? "needs one index per dimension, the character's index, a byte "
                              "and a delay"
                            : "needs one index per dimension, the character's index and a byte");
                    break;
                }
                if (!indicesOk(1, n + 1)) bad("indices must be integral");
                if (!isValue(n + 2) || !isIntegral(ty(n + 2)) || ty(n + 2).width != 8)
                    bad("the byte must be an 8-bit integral value");
                if (delayed && !delayOk(ops.size() - 1)) bad("the delay must be integral");
                break;
            }
            case Op::LoadElem:
            case Op::StoreElem:
            case Op::NbaElem:
            case Op::NbaElemDelay: {
                const bool delayed = in.op == Op::NbaElemDelay;
                // An automatic variable takes no NBA (10.4.2).
                const std::optional<Base> s = elemBase();
                if (!s || s->dims->empty() || s->type.kind == TypeKind::Ref ||
                    (s->frame && in.op != Op::StoreElem && in.op != Op::LoadElem)) {
                    bad("needs a whole unpacked array slot or frame variable");
                    break;
                }
                const std::size_t n = s->dims->size();
                const std::size_t want =
                    1 + n + (in.op == Op::LoadElem ? 0 : 1) + (delayed ? 1 : 0);
                if (ops.size() != want) {
                    bad("needs one index per dimension");  // rule 11
                    break;
                }
                if (!indicesOk(1, n)) bad("indices must be integral");
                if (in.op == Op::LoadElem) {
                    if (rt != s->type) bad("result must have the element type");
                } else if (!isValue(n + 1) || !fits(s->type, ty(n + 1))) {
                    bad("value does not fit the element type");
                }
                if (delayed && !delayOk(n + 2)) bad("the delay must be integral");
                break;
            }
            case Op::StoreBits:
            case Op::NbaBits:
            case Op::NbaBitsDelay: {
                const bool delayed = in.op == Op::NbaBitsDelay;
                const std::optional<Base> s = elemBase();
                if (!s || !isIntegral(s->type) || (s->frame && in.op != Op::StoreBits)) {
                    bad("needs a whole integral slot or frame variable");
                    break;
                }
                if (!windowOk(s->type)) bad("invalid packed parent range");
                const std::size_t n = s->dims->size();
                if (ops.size() != n + 3 + (delayed ? 1 : 0)) {
                    bad("needs one index per dimension, a position and a value");  // rule 11
                    break;
                }
                if (!indicesOk(1, n + 1)) bad("indices and the position must be integral");
                const Type v = ty(n + 2);
                if (!isValue(n + 2) || !sameDomain(v, s->type) || v.width > s->type.width)
                    bad("value must be integral, in the slot's domain and not wider");
                if (delayed && !delayOk(n + 3)) bad("the delay must be integral");
                break;
            }
            case Op::Fload:
                if (nOps(1) &&
                    (ops[0].kind != Operand::Kind::Frame || ty(0) != rt ||
                     (!(*body.frame)[ops[0].id].dims.empty() && rt.kind != TypeKind::Ref)))
                    bad("needs a frame variable of the result type that is not an array");
                break;
            case Op::Fstore:
                if (nOps(2) &&
                    (ops[0].kind != Operand::Kind::Frame || !isValue(1) || !fits(ty(0), ty(1)) ||
                     (!(*body.frame)[ops[0].id].dims.empty() && ty(0).kind != TypeKind::Ref)))
                    bad("needs a frame variable that is not an array and a value of its type");
                break;
            case Op::RefMake: {
                // A slot or a frame variable, and an index per dimension
                // of it when it selects an element (SIR_SPEC.md 8).
                if (ops.empty() || rt.kind != TypeKind::Ref) {
                    bad("needs a slot or frame variable and a ref result");
                    break;
                }
                const std::optional<Base> s = elemBase();
                if (!s) {
                    bad("needs a whole slot or frame variable");
                    break;
                }
                const bool marked = ops.back().kind == Operand::Kind::Text;
                const bool foreign = marked && ops.back().text == "foreign";
                const std::size_t n = ops.size() - 1 - (marked ? 1 : 0);
                if (marked && !foreign && (ops.back().text != "const" || !isContainer(s->type)))
                    bad("a ref is marked foreign, or const when it is one to a container");
                if ((n != 0 && n != s->dims->size()) || !indicesOk(1, n))
                    bad("needs no index or one per dimension");
                Type target = s->type;
                if (s->frame && target.kind == TypeKind::Ref)
                    target = (*body.frame)[ops[0].id].target;
                if (foreign && !isIntegral(target) && !isReal(target))
                    bad("foreign ref requires scalar numeric storage");
                const bool single = s->dims->empty() || n == s->dims->size();
                const Type want =
                    isClass(target)
                        ? classRefType(
                              target.object,
                              rt.readOnlyRef || receiverTarget(ops[0]) ||
                                  (s->frame && ((*body.frame)[ops[0].id].readonly ||
                                                (*body.frame)[ops[0].id].type.readOnlyRef)))
                    : isContainer(target) && single ? refType(target.detail)
                                                    : refType();
                if (rt != want) bad("ref result does not describe its target");
                break;
            }
            case Op::NbaRefDelay: {
                if (ops.size() != 3 && ops.size() != 4) {
                    bad("needs a ref, an optional constant leaf, a value and an integral delay");
                    break;
                }
                const auto valueAt = ops.size() - 2;
                const bool leaf = ops.size() == 4;
                const auto selectedLeaf =
                    leaf ? constIndex(ops[1]) : std::optional<std::int64_t>{0};
                if (ty(0).kind != TypeKind::Ref || !selectedLeaf || *selectedLeaf < 0 ||
                    static_cast<std::uint64_t>(*selectedLeaf) > UINT32_MAX || !isValue(valueAt) ||
                    !delayOk(ops.size() - 1))
                    bad("needs a ref, an optional constant leaf, a value and an integral delay");
                else if (ty(valueAt).kind == TypeKind::Event || ty(valueAt).kind == TypeKind::Ref ||
                         ty(valueAt).kind == TypeKind::Strength ||
                         ty(valueAt).kind == TypeKind::Void)
                    bad("delayed reference NBA needs an ordinary non-event value");
                else if (ty(0).detail != kNone &&
                         (leaf || ty(valueAt) != containerValueType(d_, ty(0).detail)))
                    bad("container ref access must use its target type without a leaf");
                if (ops.size() >= 3 && (ty(0).object != kNone || isClass(ty(valueAt))) &&
                    (leaf || !isClass(ty(valueAt)) || ty(0) != classRefType(ty(valueAt).object)))
                    bad("class ref access must use its static view without a leaf");
                break;
            }
            case Op::LoadRef:
            case Op::StoreRef:
            case Op::NbaRef: {
                // The ref, a constant leaf number when it is not 0, and the
                // value written.
                const bool load = in.op == Op::LoadRef;
                const std::size_t n = ops.size() - (load ? 0 : 1);
                const bool ok = !ops.empty() && (n == 1 || n == 2) && ty(0).kind == TypeKind::Ref &&
                                (n == 1 || constIndex(ops[1])) &&
                                (load ? rt.kind != TypeKind::Void && rt.kind != TypeKind::Ref
                                      : isValue(ops.size() - 1));
                if (!ok)
                    bad("needs a ref, an optional constant leaf and a value");
                else if (ty(0).detail != kNone &&
                         (n != 1 ||
                          (load ? rt : ty(ops.size() - 1)) != containerValueType(d_, ty(0).detail)))
                    bad("container ref access must use its target type without a leaf");
                if (ok) {
                    const auto value = load ? rt : ty(ops.size() - 1);
                    if ((ty(0).object != kNone || isClass(value)) &&
                        (n != 1 || !isClass(value) ||
                         ty(0) != classRefType(value.object, load && ty(0).readOnlyRef)))
                        bad("class ref access must use its static view without a leaf");
                    // A ref argument to one value, without a leaf, names what
                    // it refers to in its frame variable (SIR_SPEC.md 8): a
                    // read has its type, and a write fits it as a store to
                    // the source does.
                    const bool plain =
                        n == 1 && ops[0].kind == Operand::Kind::Frame && body.frame != nullptr &&
                        ops[0].id < body.frame->size() && (*body.frame)[ops[0].id].dims.empty() &&
                        ty(0).detail == kNone && ty(0).object == kNone && !isClass(value);
                    if (plain && !load && !fits((*body.frame)[ops[0].id].target, value))
                        bad("value must fit what the ref refers to");
                    if (plain && load && rt != (*body.frame)[ops[0].id].target)
                        bad("result must have the type of what the ref refers to");
                }
                break;
            }
            case Op::NbaRefElemDelay:
            case Op::NbaRefBitsDelay:
            case Op::NbaRefElem:
            case Op::NbaRefBits: {
                // The same operands with and without the delay, which comes
                // last (SIR_SPEC.md 5.3).
                const bool bits = in.op == Op::NbaRefBitsDelay || in.op == Op::NbaRefBits;
                const bool delayed = in.op == Op::NbaRefElemDelay || in.op == Op::NbaRefBitsDelay;
                const auto base = elemBase();
                if (!base || !base->frame || base->type.kind != TypeKind::Ref) {
                    bad("needs a ref argument");
                    break;
                }
                const auto n = base->dims->size();
                if (ops.size() != n + (bits ? 3 : 2) + (delayed ? 1 : 0) || (!bits && n == 0)) {
                    bad(delayed ? "needs one index per dimension, a value and a delay"
                                : "needs one index per dimension and a value");
                    break;
                }
                const auto target = (*body.frame)[ops[0].id].target;
                const auto valueAt = ops.size() - (delayed ? 2 : 1);
                if (!indicesOk(1, n + (bits ? 1 : 0)))
                    bad("indices and the position must be integral");
                if (delayed && !delayOk(ops.size() - 1)) bad("the delay must be integral");
                if (bits) {
                    if (!windowOk(target)) bad("invalid packed parent range");
                    if (!isValue(valueAt) || !sameDomain(target, ty(valueAt)) ||
                        ty(valueAt).width > target.width)
                        bad("value must be integral, in the target's domain and not wider");
                } else {
                    if (ops[0].lsb != 0 || ops[0].width != 0 || ops[0].firstElem != 0 ||
                        ops[0].numElems != 0)
                        bad("needs a whole reference array");
                    if (!isValue(valueAt) || !fits(target, ty(valueAt)) ||
                        target.kind == TypeKind::Event || target.kind == TypeKind::Ref ||
                        target.kind == TypeKind::Strength || target.kind == TypeKind::Void)
                        bad("value must fit the non-event reference element type");
                }
                break;
            }
            case Op::LoadRefElem:
            case Op::StoreRefElem:
            case Op::StoreRefBits: {
                // A ref argument (a frame variable that knows the shape of
                // what it refers to), its indices, a position for bits, and
                // the value written.
                const std::optional<Base> s = elemBase();
                if (!s || !s->frame || s->type.kind != TypeKind::Ref) {
                    bad("needs a ref argument");
                    break;
                }
                const std::size_t n = s->dims->size();
                const std::size_t want = 1 + n +
                                         (in.op == Op::LoadRefElem    ? 0
                                          : in.op == Op::StoreRefElem ? 1
                                                                      : 2);
                if (ops.size() != want || (in.op != Op::StoreRefBits && n == 0)) {
                    bad("needs one index per dimension of what it refers to");
                    break;
                }
                if (!indicesOk(1, in.op == Op::StoreRefBits ? n + 1 : n))
                    bad("indices and the position must be integral");
                const Type target = (*body.frame)[ops[0].id].target;
                if (in.op == Op::StoreRefBits && !windowOk(target))
                    bad("invalid packed parent range");
                if (in.op != Op::LoadRefElem && !isValue(want - 1)) bad("needs a value");
                if (in.op == Op::LoadRefElem && rt != target)
                    bad("result must have the type of what the ref refers to");
                if (in.op == Op::StoreRefBits && !isIntegral(target))
                    bad("needs a ref to an integral value");
                // A write through a ref is a write to its source (SIR_SPEC.md
                // 8): the element fits as it does for nba.ref.elem, and the
                // bits as they do for store.bits and nba.ref.bits.
                if (in.op == Op::StoreRefElem && isValue(want - 1) &&
                    (!fits(target, ty(want - 1)) || target.kind == TypeKind::Event ||
                     target.kind == TypeKind::Ref || target.kind == TypeKind::Strength ||
                     target.kind == TypeKind::Void))
                    bad("value must fit the non-event reference element type");
                if (in.op == Op::StoreRefBits && isIntegral(target) && isValue(want - 1) &&
                    (!sameDomain(target, ty(want - 1)) || ty(want - 1).width > target.width))
                    bad("value must be integral, in the target's domain and not wider");
                break;
            }
            case Op::Add:
            case Op::Sub:
            case Op::Mul:
            case Op::Div:
                if (!(isIntegral(rt) || isReal(rt)) || ty(0) != rt || ty(1) != rt)
                    bad("operands and result must have the same integral type (or the same real "
                        "type)");
                break;
            case Op::Pow:
                // The exponent of an integral power is self-determined and
                // may have any integral type (VALUE_SEMANTICS.md 3.2).
                if (!(isIntegral(rt) || isReal(rt)) || ty(0) != rt ||
                    (isReal(rt) ? ty(1) != rt : !isIntegral(ty(1))))
                    bad("base and result must have the same integral type with an integral "
                        "exponent (or the same real type)");
                break;
            case Op::Mod:
            case Op::And:
            case Op::Or:
            case Op::Xor:
            case Op::Xnor:
                if (!isIntegral(rt) || ty(0) != rt || ty(1) != rt)
                    bad("operands and result must have the same integral type");
                break;
            case Op::Neg:
                if (!(isIntegral(rt) || isReal(rt)) || ty(0) != rt)
                    bad("operand and result must have the same integral type (or the same real "
                        "type)");
                break;
            case Op::Not:
                if (!isIntegral(rt) || ty(0) != rt)
                    bad("operand and result must have the same integral type");
                break;
            case Op::Lt:
            case Op::Le:
            case Op::Gt:
            case Op::Ge:
            case Op::Eq:
            case Op::Ne: {
                const Type t = ty(0);
                if (!(isIntegral(t) || isReal(t) || isString(t) || t.kind == TypeKind::Chandle ||
                      (t.kind == TypeKind::Event && (in.op == Op::Eq || in.op == Op::Ne)) ||
                      ((isClass(t) || t.kind == TypeKind::VirtualInterface) &&
                       (in.op == Op::Eq || in.op == Op::Ne))) ||
                    t != ty(1))
                    bad("operands must have one integral, real, string or chandle type");
                else if (t.kind == TypeKind::Chandle && in.op != Op::Eq && in.op != Op::Ne)
                    bad("chandles compare only for equality (6.14)");
                else if (!width1(rt) || isFourState(rt) != isFourState(t))
                    bad("result must be 1 bit in the operands' domain");
                break;
            }
            case Op::Weq:
            case Op::Wne: {
                if (!isIntegral(ty(0)) || ty(0) != ty(1))
                    bad("operands must have one type");
                else if (!width1(rt) || isFourState(rt) != isFourState(ty(0)))
                    bad("result must be 1 bit in the operands' domain");
                break;
            }
            case Op::MatchMask:
                if (nOps(3)) {
                    if (!isIntegral(ty(0)) || ty(0) != ty(1))
                        bad("operands must have one type");
                    else if (ops[2].kind != Operand::Kind::Text ||
                             (ops[2].text != "casez" && ops[2].text != "casex"))
                        bad("the kind must be casez or casex");
                    else if (!width1(rt) || isFourState(rt))
                        bad("result must be i2<1>");
                }
                break;
            case Op::Ceq:
            case Op::Cne: {
                if (!(isIntegral(ty(0)) || isClass(ty(0))) || ty(0) != ty(1))
                    bad("operands must have one type");
                else if (!width1(rt) || isFourState(rt))
                    bad("result must be i2<1>");
                break;
            }
            case Op::Lnot:
            case Op::Truth:
                if (!(isIntegral(ty(0)) || isReal(ty(0)) || ty(0).kind == TypeKind::Chandle ||
                      isClass(ty(0))) ||
                    !width1(rt) || isFourState(rt) != isFourState(ty(0)))
                    bad("needs an integral, real or chandle operand and a 1-bit result in its "
                        "domain");
                break;
            case Op::Rand:
            case Op::Rnand:
            case Op::Ror:
            case Op::Rnor:
            case Op::Rxor:
            case Op::Rxnor:
                if (!isIntegral(ty(0)) || !width1(rt) || isFourState(rt) != isFourState(ty(0)))
                    bad("needs an integral operand and a 1-bit result in its domain");
                break;
            case Op::Land:
            case Op::Lor:
            case Op::Limp:
            case Op::Leqv: {
                const Type a = ty(0);
                const Type b = ty(1);
                if (!(isIntegral(a) || isReal(a)) || !(isIntegral(b) || isReal(b)) || !width1(rt) ||
                    isFourState(rt) != (isFourState(a) || isFourState(b)))
                    bad("needs integral or real operands and a 1-bit result");
                break;
            }
            case Op::Shl:
            case Op::Shr:
            case Op::Ashr:
                if (!isIntegral(rt) || ty(0) != rt || !isIntegral(ty(1)))
                    bad("value must have the result type; the amount must be integral");
                break;
            case Op::StrengthLoad: {
                const auto shape = strengthLoadShape(d_, in);
                if (!shape) {
                    bad("needs a registered net window, strength result and captured selectors");
                    break;
                }
                for (std::size_t i = 1; i < ops.size(); ++i)
                    if (!rawValue(i) || !isIntegral(ty(i)) || ty(i).width == 0)
                        bad("strength selectors must be captured integral values");
                break;
            }
            case Op::StrengthEdge:
            case Op::StrengthEdgeDelay: {
                const bool delayed = in.op == Op::StrengthEdgeDelay;
                if (!nOps(delayed ? 4U : 2U)) break;
                const auto& target = ops[0];
                bool valid = target.kind == Operand::Kind::StrengthEdge &&
                             target.id < d_.strengthEdges.size() && target.edge == Edge::Any &&
                             target.firstElem == 0 && target.numElems == 0 && target.lsb == 0 &&
                             target.width == 0 && target.count == 0 && target.text.empty() &&
                             body.process != nullptr && body.process->kind == ProcessKind::Cont &&
                             body.owner.kind == Owner::Kind::Process && rawValue(1) &&
                             isIntegral(ty(1)) && ty(1).width == 1;
                if (valid) {
                    const auto& edge = d_.strengthEdges[target.id];
                    valid = conditionalStrengthEdge(edge.kind) && edge.delayed == delayed &&
                            edge.owner == body.owner.asProcess() &&
                            std::ranges::find(body.process->strengthEdgeWrites,
                                              StrengthEdgeId{target.id}) !=
                                body.process->strengthEdgeWrites.end();
                }
                for (std::size_t i = 2; i < ops.size(); ++i)
                    valid = valid && rawValue(i) && delayOk(i);
                if (!valid)
                    bad("needs an owned declared conditional edge, captured scalar control and "
                        "matching normalized delays");
                break;
            }
            case Op::StrengthDrive:
            case Op::StrengthDriveDelay: {
                const auto count = in.op == Op::StrengthDrive ? 2U : 5U;
                if (!nOps(count)) break;
                const auto& target = ops[0];
                bool valid = target.kind == Operand::Kind::StrengthOrigin &&
                             target.id < d_.strengthOrigins.size() && target.edge == Edge::Any &&
                             target.firstElem == 0 && target.numElems == 0 && target.lsb == 0 &&
                             target.width == 0 && target.count == 0 && target.text.empty() &&
                             body.process != nullptr && body.process->kind == ProcessKind::Cont &&
                             body.owner.kind == Owner::Kind::Process && rawValue(1) &&
                             ty(1) == strengthType(1);
                if (valid) {
                    const auto& origin = d_.strengthOrigins[target.id];
                    valid = origin.kind == StrengthOriginKind::Process &&
                            origin.owner == body.owner.asProcess() &&
                            std::ranges::find(body.process->strengthWrites,
                                              StrengthOriginId{target.id}) !=
                                body.process->strengthWrites.end();
                }
                for (std::size_t i = 2; i < ops.size(); ++i)
                    valid = valid && rawValue(i) && delayOk(i);
                if (!valid)
                    bad("needs an owned declared physical origin, captured strength<1> and "
                        "normalized delays");
                break;
            }
            case Op::StrengthMake: {
                bool ok = (ops.size() == 3 || ops.size() == 4) && rt.kind == TypeKind::Strength;
                if (ok) ok = isValue(0) && isFourState(ty(0)) && ty(0).width == rt.width;
                for (std::size_t i = 1; ok && i <= 2; ++i) {
                    ok = ops[i].kind == Operand::Kind::Const && isIntegral(ty(i)) &&
                         ty(i).width != 0;
                    if (ok) {
                        const auto& rank = d_.constants[ops[i].id];
                        ok = !rank.aWords.empty() && rank.aWords[0] <= 7 &&
                             std::all_of(rank.aWords.begin() + 1, rank.aWords.end(),
                                         [](auto word) { return word == 0; }) &&
                             std::all_of(rank.bWords.begin(), rank.bWords.end(),
                                         [](auto word) { return word == 0; });
                        if (ok && isSigned(rank.type) && rank.type.width <= 3)
                            ok = ((rank.aWords[0] >> (rank.type.width - 1)) & 1U) == 0;
                    }
                }
                if (ok && ops.size() == 4)
                    ok = isValue(3) && isIntegral(ty(3)) && !isFourState(ty(3)) &&
                         std::uint64_t{ty(3).width} == std::uint64_t{rt.width} * 2;
                if (!ok)
                    bad("needs strength<w>, a captured 4-state value of width w, two static "
                        "ranks 0..7 and an optional 2-state side of width 2w");
                break;
            }
            case Op::StrengthValue:
                if (nOps(1) &&
                    (!isValue(0) || ty(0).kind != TypeKind::Strength || rt != u4(ty(0).width)))
                    bad("needs strength<w> and returns i4<w>");
                break;
            case Op::StrengthMos: {
                static constexpr std::string_view kinds[] = {"nmos",  "pmos", "rnmos",
                                                             "rpmos", "cmos", "rcmos"};
                bool ok =
                    !ops.empty() && ops[0].kind == Operand::Kind::Text &&
                    std::find(std::begin(kinds), std::end(kinds), ops[0].text) != std::end(kinds);
                if (ok) {
                    const bool parallel = ops[0].text == "cmos" || ops[0].text == "rcmos";
                    ok = ops.size() == (parallel ? 4U : 3U) && rt.kind == TypeKind::Strength;
                }
                if (ok) ok = isValue(1) && ty(1) == rt;
                for (std::size_t i = 2; ok && i < ops.size(); ++i)
                    ok = isValue(i) && width1(ty(i));
                if (!ok)
                    bad("needs a legal MOS kind, strength<w> input/result and scalar controls");
                break;
            }
            case Op::Resolve: {
                // A net kind, then for each driver a value of the result
                // type, two constant strengths from 0 to 7 and, for a
                // driver with a side slot, a 2-state value of twice the
                // width (SIR_SPEC.md 3.5).
                static constexpr std::string_view kKinds[] = {
                    "wire", "tri",  "wand",    "triand",  "wor",  "trior",
                    "tri0", "tri1", "supply0", "supply1", "uwire"};
                bool ok = !ops.empty() && ops[0].kind == Operand::Kind::Text &&
                          std::find(std::begin(kKinds), std::end(kKinds), ops[0].text) !=
                              std::end(kKinds) &&
                          isIntegral(rt) && isFourState(rt);
                for (std::size_t i = 1; ok && i < ops.size();) {
                    ok = i + 2 < ops.size() && ty(i) == rt;
                    for (std::size_t j = i + 1; ok && j < i + 3; ++j) {
                        ok = ops[j].kind == Operand::Kind::Const && isIntegral(ty(j));
                        if (ok) {
                            const Constant& c = d_.constants[ops[j].id];
                            ok = (c.bWords.empty() || c.bWords[0] == 0) &&
                                 (c.aWords.empty() || c.aWords[0] <= 7);
                        }
                    }
                    i += 3;
                    if (ok && i < ops.size() && !isFourState(ty(i))) {
                        ok = isIntegral(ty(i)) && ty(i).width == 2 * rt.width;
                        ++i;
                    }
                }
                if (!ok)
                    bad("needs a net kind, then a 4-state value of the result type, two "
                        "constant strengths from 0 to 7 and an optional 2-state side of twice "
                        "the width for each driver");
                break;
            }
            case Op::Select:
                if (!width1(ty(0)) || rt.kind == TypeKind::Void || ty(1) != rt || ty(2) != rt)
                    bad("needs a 1-bit condition and two values of the result type");
                break;
            case Op::Bitsel:
                if (!isIntegral(ty(0)) || !isIntegral(ty(1)) || !width1(rt) || isSigned(rt) ||
                    isFourState(rt) != isFourState(ty(0)))
                    bad("needs an integral value and index and an unsigned 1-bit result");
                break;
            case Op::Partsel: {
                const Type v = ty(0);
                if (!isIntegral(v) || ops[1].kind != Operand::Kind::Const || !isIntegral(ty(1)) ||
                    !isIntegral(rt) || isSigned(rt) || isFourState(rt) != isFourState(v) ||
                    rt.width > v.width) {
                    bad("needs an integral value, a constant position and a narrower "
                        "unsigned result");
                } else {
                    const Constant& c = d_.constants[ops[1].id];
                    const bool known = c.bWords.empty() || c.bWords[0] == 0;
                    const std::uint64_t lsb = c.aWords.empty() ? 0 : c.aWords[0];
                    if (!known || c.type.width > 64 || lsb > v.width || rt.width > v.width - lsb)
                        bad("part is outside the value");
                }
                break;
            }
            case Op::IdxPartsel:
                if (!isIntegral(ty(0)) || !isIntegral(ty(1)) || !isIntegral(rt) || isSigned(rt) ||
                    isFourState(rt) != isFourState(ty(0)))
                    bad("needs an integral value and position and an unsigned result");
                break;
            case Op::Concat: {
                if (ops.empty()) {
                    bad("needs at least one operand");
                    break;
                }
                if (isString(rt)) {
                    for (std::size_t i = 0; i < ops.size(); ++i)
                        if (!isValue(i) || !isString(ty(i))) bad("operands must be strings");
                    break;
                }
                std::uint64_t width = 0;
                bool four = false;
                bool ok = isIntegral(rt) && !isSigned(rt);
                for (std::size_t i = 0; i < ops.size() && ok; ++i) {
                    const Type t = ty(i);
                    ok = isValue(i) && isIntegral(t);
                    width += t.width;
                    four = four || isFourState(t);
                }
                if (!ok || width != rt.width || four != isFourState(rt))
                    bad("result must be unsigned, as wide as the operands together, and "
                        "four-state if any operand is");
                break;
            }
            case Op::Repl:
                if (isString(rt)) {
                    if (!isIntegral(ty(0)) || !isString(ty(1)))
                        bad("needs an integral count and a string");
                } else if (ops[0].kind != Operand::Kind::Const || !isIntegral(ty(0)) ||
                           !isIntegral(ty(1)) || !isIntegral(rt) || isSigned(rt) ||
                           isFourState(rt) != isFourState(ty(1))) {
                    bad("needs a constant count and an integral value");
                } else {
                    // The count is known and fits 64 bits; the product is
                    // compared by division, which cannot wrap.
                    const Constant& c = d_.constants[ops[0].id];
                    const std::uint64_t n = c.aWords.empty() ? 0 : c.aWords[0];
                    const std::uint32_t w = ty(1).width;
                    const auto zero = [](const std::vector<std::uint64_t>& v, std::size_t from) {
                        for (std::size_t i = from; i < v.size(); ++i)
                            if (v[i] != 0) return false;
                        return true;
                    };
                    if (n == 0 || !zero(c.aWords, 1) || !zero(c.bWords, 0) || w == 0 ||
                        rt.width % w != 0 || n != rt.width / w)
                        bad("result width must be count times the value's width");
                }
                break;
            case Op::Zext:
            case Op::Sext:
                if (!sameDomain(ty(0), rt) || rt.width < ty(0).width)
                    bad("must widen within one domain");
                break;
            case Op::Trunc:
                if (!sameDomain(ty(0), rt) || rt.width > ty(0).width)
                    bad("must narrow within one domain");
                break;
            case Op::To2:
                if (!isFourState(ty(0)) || otherDomain(ty(0)) != rt)
                    bad("must convert a four-state value to the same two-state type");
                break;
            case Op::To4:
                if (!isIntegral(ty(0)) || isFourState(ty(0)) || otherDomain(ty(0)) != rt)
                    bad("must convert a two-state value to the same four-state type");
                break;
            case Op::Itor:
                if (!isIntegral(ty(0)) || !isReal(rt))
                    bad("must convert an integral value to a real");
                break;
            case Op::Rtoi:
                if (!isReal(ty(0)) || !isIntegral(rt))
                    bad("must convert a real to an integral value");
                break;
            case Op::Rconv:
                if (!isReal(ty(0)) || !isReal(rt) || ty(0) == rt)
                    bad("must convert between real and shortreal");
                break;
            case Op::Itos:
                if (!isIntegral(ty(0)) || !isString(rt))
                    bad("must convert an integral value to a string");
                break;
            case Op::Stoi:
                if (!isString(ty(0)) || !isIntegral(rt))
                    bad("must convert a string to an integral value");
                break;
            case Op::StrGet:
                if (!isString(ty(0)) || !isIntegral(ty(1)) || !isIntegral(rt) || isFourState(rt) ||
                    rt.width != 8)
                    bad("needs a string and an index, and gives a two-state byte");
                break;
            case Op::EventNew:
                if (nOps(0) && rt != Type{TypeKind::Event, 0}) bad("must return an event value");
                break;
            case Op::Trigger:
                if (nOps(1) && !eventTarget(0)) bad("needs an event slot");
                break;
            case Op::TriggerNb:
                if (ops.empty() || ops.size() > 2 || !eventTarget(0) ||
                    (ops.size() == 2 && !delayOk(1)))
                    bad("needs an event slot and an optional integral delay");
                break;
            case Op::Disable:
                if (nOps(1) && ops[0].kind != Operand::Kind::Process &&
                    ops[0].kind != Operand::Kind::Subroutine && ops[0].kind != Operand::Kind::Text)
                    bad("needs a process, a subroutine or a block name");
                break;
            case Op::DisableFork: nOps(0); break;
            case Op::ScopeEnter:
                if (nOps(2) && (ops[0].kind != Operand::Kind::Scope || ops[0].id >= d_.numScopes ||
                                ops[1].kind != Operand::Kind::Block || ops[1].count != 0))
                    bad("needs a scope and its exit block");
                break;
            case Op::ActivationEnter:
            case Op::ActivationLeave:
                if (nOps(1) && ops[0].kind != Operand::Kind::Scope)
                    bad("needs a body-local automatic scope");
                break;
            case Op::ScopeLeave:
            case Op::DisableScope:
            case Op::ReportCancel:
                if (nOps(1) && (ops[0].kind != Operand::Kind::Scope || ops[0].id >= d_.numScopes))
                    bad("needs a scope");
                break;
            case Op::DisableTask:
                if (nOps(1) && (ops[0].kind != Operand::Kind::Subroutine ||
                                ops[0].id >= d_.subroutines.size() ||
                                d_.subroutines[ops[0].id].kind != SubroutineKind::Task))
                    bad("needs a task");
                break;
            case Op::Strobe:
            case Op::Monitor:
                // With a descriptor for $fstrobe and $fmonitor (SIR_SPEC.md 7.1).
                if (ops.size() != 1 && ops.size() != 2) {
                    bad("expects 1 or 2 operands");
                } else if (ops[0].kind != Operand::Kind::Process ||
                           ops[0].id >= d_.processes.size() ||
                           d_.processes[ops[0].id].kind != ProcessKind::Postponed) {
                    bad("needs a postponed process");
                } else if (ops.size() == 2 && (!isValue(1) || !isIntegral(ty(1)))) {
                    bad("the descriptor must be an integral value");
                }
                break;
            case Op::Udp:
            case Op::UdpSeq: {
                // A UDP table, then the state and the previous inputs of a
                // sequential one, then the inputs: 1-bit values. The result
                // is a 4-state bit (SIR_SPEC.md 5.5).
                const bool seq = in.op == Op::UdpSeq;
                const bool table = !ops.empty() && ops[0].kind == Operand::Kind::Type &&
                                   ops[0].id < d_.types.size() &&
                                   d_.types[ops[0].id].kind == TypeEntryKind::Udp &&
                                   d_.types[ops[0].id].sequential == seq;
                if (!table) {
                    bad(std::string("needs a ") + (seq ? "sequential" : "combinational") +
                        " UDP table");
                    break;
                }
                const std::uint64_t n = d_.types[ops[0].id].inputs;
                if (ops.size() != 1 + (seq ? 1 + 2 * n : n)) {
                    bad("needs one value per input" +
                        std::string(seq ? ", twice, and the state" : ""));
                    break;
                }
                for (std::size_t i = 1; i < ops.size(); ++i)
                    if (!isValue(i) || !width1(ty(i))) bad("values must be 1-bit");
                if (rt != u4(1)) bad("result must be i4<1>");
                break;
            }
            case Op::OverrideStart:
            case Op::OverrideStop: {
                // A level, the override process (start), then the targets:
                // whole slots, elements or constant bit ranges.
                const std::size_t first = in.op == Op::OverrideStart ? 2 : 1;
                bool ok = ops.size() > first && levelOk(ops[0]);
                if (ok && in.op == Op::OverrideStart)
                    ok = ops[1].kind == Operand::Kind::Process && ops[1].id < d_.processes.size() &&
                         d_.processes[ops[1].id].kind == ProcessKind::Override;
                for (std::size_t i = first; ok && i < ops.size(); ++i)
                    ok = ops[i].kind == Operand::Kind::Slot && heldOk(ops[i]);
                if (!ok)
                    bad("needs \"assign\" or \"force\", " +
                        std::string(in.op == Op::OverrideStart ? "an override process, " : "") +
                        "and slot ranges of numbers marked as force targets");
                break;
            }
            case Op::StoreOverride: {
                if (body.process == nullptr || body.process->kind != ProcessKind::Override) {
                    bad("only an override process writes with it");
                    break;
                }
                if (!nOps(3)) break;
                const auto valueOk = [&] {
                    const Type held = d_.slots[ops[1].id].type;
                    return isReal(held) ? ty(2) == held
                                        : isIntegral(ty(2)) && ty(2).width == rangeWidth(ops[1]);
                };
                if (!levelOk(ops[0]) || ops[1].kind != Operand::Kind::Slot || !heldOk(ops[1]) ||
                    !valueOk()) {
                    bad("needs \"assign\" or \"force\", a slot range marked as a force target "
                        "and a value of its width");
                    break;
                }
                const Operand& o = ops[1];
                const SlotRange target{o.asSlot(), o.firstElem, o.numElems, o.lsb, o.width};
                bool covered = false;
                for (const SlotRange& w : body.process->writes)
                    covered = covered || rangeCovered(d_.slots[o.id], w, target);
                if (!covered) bad("writes %s" + std::to_string(o.id) + " outside the write set");
                break;
            }
            case Op::ReportCall:
            case Op::ReportCallNamed: {
                // A function of input arguments, called with values of
                // their types (SIR_SPEC.md 5.7).
                // An optional constant site follows the timing (5.12).
                const std::size_t site =
                    ops.size() > 1 && ops[1].kind == Operand::Kind::Const ? 1 : 0;
                if (site && !assertionSite(ops[1])) bad("names no assertion site");
                const std::size_t callee = (in.op == Op::ReportCallNamed ? 2 : 1) + site;
                const std::size_t first = callee + 1;
                if (ops.size() < first || ops[0].kind != Operand::Kind::Text ||
                    (ops[0].text != "#0" && ops[0].text != "final") ||
                    ops[callee].kind != Operand::Kind::Subroutine ||
                    ops[callee].id >= d_.subroutines.size()) {
                    bad("needs \"#0\" or \"final\" and a function");
                    break;
                }
                if (in.op == Op::ReportCallNamed && (ops[callee - 1].kind != Operand::Kind::Scope ||
                                                     ops[callee - 1].id >= d_.numScopes)) {
                    bad("needs a valid static assertion identity");
                    break;
                }
                const Subroutine& s = d_.subroutines[ops[callee].id];
                if (s.classRole == ClassRole::Constructor || s.classRole == ClassRole::Method)
                    bad("deferred reports call wrappers, not instance methods or constructors");
                if (s.kind != SubroutineKind::Function || s.params.size() != ops.size() - first) {
                    bad("needs a function and one value per argument");
                    break;
                }
                for (std::size_t i = 0; i < s.params.size(); ++i)
                    if (s.params[i].dir != Direction::Input || !isValue(i + first) ||
                        !fits(s.params[i].type, ty(i + first)))
                        bad("argument " + std::to_string(i) + " needs a value of its input's type");
                break;
            }
            case Op::CodeExpr: {
                if (ops.empty() || ops[0].kind != Operand::Kind::Const ||
                    ops[0].id >= d_.constants.size() || !rawValue(0) || ty(0) != u2(32)) {
                    bad("expected an expression index");
                    break;
                }
                const auto& c = d_.constants[ops[0].id];
                if (c.aWords.size() != 1 || !c.bWords.empty() ||
                    c.aWords.front() >= d_.codeExpressions.size()) {
                    bad("invalid expression index");
                    break;
                }
                const auto& terms = d_.codeExpressions[c.aWords.front()].terms;
                if (ops.size() - 1 != terms.size()) {
                    bad("expected one truth value per term");
                    break;
                }
                for (std::size_t i = 1; i < ops.size(); ++i) {
                    if (!rawValue(i) || !isIntegral(ty(i)) || ty(i).width != 1 ||
                        (!terms[i - 1].fourState && isFourState(ty(i))))
                        bad("expected a one-bit truth value in the term's domain");
                }
                break;
            }
            case Op::CodeHit: {
                if (ops.size() != 1 && ops.size() != 3) {
                    bad("expected one or three operands");
                    break;
                }
                const auto point = [&](std::size_t i) -> const CodePoint* {
                    const auto& op = ops[i];
                    if (op.kind != Operand::Kind::Const || op.id >= d_.constants.size() ||
                        !rawValue(i) || ty(i) != u2(32))
                        return nullptr;
                    const auto& c = d_.constants[op.id];
                    if (c.aWords.size() != 1 || !c.bWords.empty() ||
                        c.aWords.front() >= d_.codePoints.size())
                        return nullptr;
                    const auto& row = d_.codePoints[c.aWords.front()];
                    return row.reason.empty() && (row.kind == "line" || row.kind == "branch")
                               ? &row
                               : nullptr;
                };
                const auto* first = point(0);
                if (!first) bad("expected a measured code point");
                if (ops.size() == 3) {
                    const auto* second = point(1);
                    if (!first || !second || second != first + 1 || first->arm != "true" ||
                        second->arm != "false" || first->instance != second->instance ||
                        first->loc.file != second->loc.file ||
                        first->loc.line != second->loc.line ||
                        first->loc.column != second->loc.column ||
                        first->ordinal + 1 != second->ordinal)
                        bad("expected a true/false code point pair");
                    if (!rawValue(2) || !isIntegral(ty(2)) || ty(2).width != 1)
                        bad("expected a one-bit predicate");
                }
                break;
            }
            case Op::CondX:
                if (nOps(2) &&
                    (ops[0].kind != Operand::Kind::Text ||
                     (ops[0].text != "if" && ops[0].text != "?:" && ops[0].text != "case") ||
                     !rawValue(1) || !isIntegral(ty(1)) || ty(1).width == 0))
                    bad("needs if, ?: or case and an integral value");
                break;
            case Op::DefaultInit:
                if (nOps(0) && !isFourState(in.type)) bad("needs a four-state integral result");
                break;
            case Op::ReportDefer: {
                static constexpr std::string_view kConstructs[] = {"unique case",   "unique0 case",
                                                                   "priority case", "unique if",
                                                                   "unique0 if",    "priority if"};
                static constexpr std::string_view kContents[] = {
                    "no item matches", "more than one item matches", "no condition is true",
                    "more than one condition is true"};
                const auto among = [](std::string_view s, const auto& set) {
                    for (const std::string_view t : set)
                        if (s == t) return true;
                    return false;
                };
                if (ops.size() == 4 && !assertionSite(ops[3])) {
                    bad("names no assertion site");
                } else if ((ops.size() == 4 || nOps(3)) &&
                           (ops[0].kind != Operand::Kind::Text ||
                            ops[1].kind != Operand::Kind::Text || !ops[2].namesScope() ||
                            !among(ops[0].text, kConstructs) || !among(ops[1].text, kContents) ||
                            ops[2].text.empty()))
                    bad("needs a construct and a content of SYSTEM_TASKS.md 10.4 and a scope");
                break;
            }
            case Op::Call: {
                if (ops.empty() || ops[0].kind != Operand::Kind::Subroutine ||
                    ops[0].id >= d_.subroutines.size()) {
                    bad("first operand must be a subroutine");
                    break;
                }
                const Subroutine& callee = d_.subroutines[ops[0].id];
                if (callee.classRole == ClassRole::Constructor ||
                    callee.classRole == ClassRole::Method)
                    bad("instance methods and constructors need their class operation");
                if (readsWaiterFrame(callee.kind) || isStaticEvaluator(callee.kind))
                    bad(std::string("a ") + kindName(callee.kind) + " is not called");
                if (callee.mayWait) bad("a task that may wait is called with call.task");
                if (rt != callee.returnType) bad("result type differs from the return type");
                checkArgs(callee, 1, ops.size());
                break;
            }
            case Op::Syscall: {
                const std::size_t reported = errors_.size();
                if (ops.empty() || ops[0].kind != Operand::Kind::Text || ops[0].text.empty() ||
                    ops[0].text[0] != '$') {
                    bad("first operand must be the system task name");
                } else if (ops[0].text == "$assert.property") {
                    if (ops.size() < 9 || !descriptor()) {
                        bad("concurrent property needs a dedicated static initial process");
                        break;
                    }
                    const auto word = [&](std::size_t i, std::string_view text) {
                        return ops[i].kind == Operand::Kind::Text && ops[i].text == text;
                    };
                    // The leading clock, and those of the other parts at the end
                    // (16.13): a slot and the event of it that ticks.
                    const auto clockAt = [&](std::size_t i) {
                        const auto& clock = ops[i];
                        if (clock.kind != Operand::Kind::Slot || clock.id >= d_.slots.size() ||
                            clock.lsb || clock.width || clock.firstElem || clock.numElems ||
                            !d_.slots[clock.id].dims.empty() ||
                            !(word(i + 1, "posedge")
                                  ? isIntegral(ty(i)) && ty(i).width == 1
                                  : word(i + 1, "event") && staticEvent(clock.asSlot())))
                            bad("concurrent property needs a whole one-bit posedge clock or a "
                                "static event");
                    };
                    clockAt(1);
                    const auto parts = propertyOperands(ops);
                    if ((parts.future - parts.clocks) % 2 != 0) {
                        bad("concurrent property local must be a whole integral slot");
                        break;
                    }
                    for (std::size_t i = parts.clocks; i < parts.future; i += 2)
                        clockAt(i);
                    const auto clocks = 1 + (parts.future - parts.clocks) / 2;
                    if (clocks > kPropertyMaxClocks) bad("concurrent property has too many clocks");
                    const auto directive = [&](std::string_view text) {
                        return word(3, text) || word(3, "queued " + std::string(text));
                    };
                    // The attempts of `expect` belong to processes that wait
                    // (16.17); the matches of `detect` trigger an event.
                    const bool waits = word(3, "expect"), detects = word(3, "detect");
                    if (!directive("cover") && !directive("assert") && !directive("assume") &&
                        !waits && !detects)
                        bad("invalid concurrent property kind");
                    const bool sited = parts.site != parts.clocks;
                    if ((waits && (!word(6, "none") || !word(7, "none") || !sited)) ||
                        (detects && (!word(7, "none") || ops[6].kind != Operand::Kind::Slot ||
                                     !staticEvent(ops[6].asSlot()))))
                        bad("invalid result of a concurrent property");
                    // The global clock, and where the samples of the clock
                    // event stay until it ticks (16.9.4).
                    const bool future = parts.future < ops.size();
                    if (future && (waits || detects))
                        bad("a concurrent property of this kind reads no future samples");
                    // Guards and items, then the slots of the local variables
                    // (16.10), then an optional constant site (5.12).
                    const std::size_t end = parts.site;
                    if (sited && !assertionSite(ops[parts.site]))
                        bad("concurrent property names no assertion site");
                    std::vector<SlotId> kept;
                    for (std::size_t i = parts.future + 3; i < ops.size(); i += 2)
                        if (ops[i].kind == Operand::Kind::Slot) kept.push_back(ops[i].asSlot());
                    const std::size_t localsAt = parts.locals;
                    const auto subroutines = static_cast<std::uint32_t>(localsAt - 8);
                    std::vector<SlotId> locals;
                    for (std::size_t i = localsAt; i < end; ++i) {
                        const auto& op = ops[i];
                        if (op.kind != Operand::Kind::Slot || op.id >= d_.slots.size() || op.lsb ||
                            op.width || op.firstElem || op.numElems ||
                            !d_.slots[op.id].dims.empty() ||
                            !(isIntegral(d_.slots[op.id].type) || isReal(d_.slots[op.id].type)) ||
                            d_.slots[op.id].subroutine != kNone) {
                            bad("concurrent property local must be a whole integral or real slot");
                            continue;
                        }
                        locals.push_back(op.asSlot());
                    }
                    if (locals.size() > kPropertyMaxLocals)
                        bad("concurrent property has too many local variables");
                    // What each guard or item is to the program: 1 a predicate,
                    // 2 the value of a local, 3 a call (16.11).
                    std::vector<std::uint8_t> role(subroutines, 0);
                    std::vector<std::uint32_t> assigned(subroutines, 0);
                    if (ops[4].kind != Operand::Kind::Text) {
                        bad("concurrent property needs a program");
                    } else {
                        std::string why;
                        const auto program =
                            parsePropertyProgram(ops[4].text, subroutines, &why,
                                                 static_cast<std::uint32_t>(locals.size()),
                                                 static_cast<std::uint32_t>(clocks));
                        if (!program) {
                            bad("invalid concurrent property program: " + why);
                        } else {
                            if (detects ? !program->sequence
                                        : program->sequence && !directive("cover"))
                                bad("a sequence program is for a cover directive or a detector");
                            std::vector<std::uint64_t> ends;
                            for (const auto& n : program->nodes)
                                if (n.word == PropertyWord::Detect) {
                                    ends.push_back(n.lo);
                                    ends.push_back(n.hi);
                                }
                            if (future && std::ranges::any_of(program->nodes, [](const auto& n) {
                                    return n.word == PropertyWord::Aaccept ||
                                           n.word == PropertyWord::Areject;
                                }))
                                bad("a concurrent property with an asynchronous abort reads no "
                                    "future samples");
                            for (const auto& n : program->nodes) {
                                std::uint8_t r = 0;
                                if (n.word == PropertyWord::Ends &&
                                    std::ranges::find(ends, n.lo) == ends.end())
                                    bad("a concurrent property reads the matches of no detector");
                                switch (n.word) {
                                    case PropertyWord::B:
                                    case PropertyWord::Goto:
                                    case PropertyWord::Ncons:
                                    case PropertyWord::Thru:
                                    case PropertyWord::If:
                                    case PropertyWord::IfElse:
                                    case PropertyWord::Accept:
                                    case PropertyWord::Reject:
                                    case PropertyWord::Aaccept:
                                    case PropertyWord::Areject: r = 1; break;
                                    case PropertyWord::Assign:
                                        r = 2;
                                        if (role[n.pred] == 2 && assigned[n.pred] != n.lo)
                                            bad("a concurrent property item assigns two locals");
                                        assigned[n.pred] = static_cast<std::uint32_t>(n.lo);
                                        break;
                                    case PropertyWord::Call: r = 3; break;
                                    case PropertyWord::Detect:
                                        if (d_.slot(locals[n.lo]).type.width != 1 ||
                                            d_.slot(locals[n.hi]).type.width != 1)
                                            bad("a sequence method's end point is one bit");
                                        break;
                                    default: break;
                                }
                                if (r == 0) continue;
                                if (role[n.pred] != 0 && role[n.pred] != r)
                                    bad("a concurrent property guard or item has two roles");
                                role[n.pred] = r;
                            }
                        }
                    }
                    for (std::size_t i = 5; i < localsAt; ++i) {
                        if (i < 8 && (word(i, "none") || (i == 6 && detects))) continue;
                        const auto& op = ops[i];
                        if (op.kind != Operand::Kind::Subroutine ||
                            op.id >= d_.subroutines.size()) {
                            bad("concurrent property requires a declared guard or action");
                            continue;
                        }
                        const std::uint8_t r = i >= 8 ? role[i - 8] : 0;
                        if (i != 6 && i != 7 && r != 3) {
                            if (r == 2) {
                                checkWaiter(body, op, SubroutineKind::Watch, bad);
                                if (d_.subroutines[op.id].returnType !=
                                    d_.slot(locals[assigned[i - 8]]).type)
                                    bad("a concurrent property item has the type of its local");
                            } else {
                                checkGuard(body, op, bad);
                            }
                            const bool containers =
                                i >= 8 && propertyContainerReads(d_.subroutines[op.id]);
                            for (const auto& block : d_.subroutines[op.id].blocks) {
                                for (const auto& ins : block.instrs) {
                                    const bool call =
                                        ins.op == Op::Call && !ins.operands.empty() &&
                                        ins.operands.front().kind == Operand::Kind::Subroutine &&
                                        propertyFunction(d_, ins.operands.front().asSubroutine());
                                    const bool container =
                                        containers &&
                                        (propertyContainerOp(ins) || ins.op == Op::DesignError);
                                    if (!staticIntegralConditionOp(ins.op) && !countsBits(ins) &&
                                        !propertyTime(ins) && !propertyMathOp(ins) &&
                                        !propertyImport(ins) && !call && !container)
                                        bad("concurrent property guard must be a pure expression");
                                    // Such a property takes a step later.
                                    if (future && propertyTime(ins))
                                        bad("a concurrent property with the time of its step "
                                            "reads no future samples");
                                    if (i >= 8 && (ins.op == Op::Load || ins.op == Op::LoadElem) &&
                                        (ins.operands.empty() ||
                                         ins.operands[0].kind != Operand::Kind::Slot ||
                                         (!std::ranges::contains(locals,
                                                                 ins.operands[0].asSlot()) &&
                                          !std::ranges::contains(kept, ins.operands[0].asSlot()) &&
                                          !isClockingInput(d_, ins.operands[0].asSlot()) &&
                                          std::ranges::none_of(
                                              d_.sampledInputs, [&](const auto& sample) {
                                                  const auto slot = ins.operands[0].asSlot();
                                                  return sample.current == slot ||
                                                         (sample.clock &&
                                                          (sample.clock->previous == slot ||
                                                           std::ranges::contains(
                                                               sample.clock->earlier, slot)));
                                              }))))
                                        bad("concurrent property operand needs a Preponed sampled "
                                            "input or a local variable");
                                }
                            }
                            continue;
                        }
                        const auto& fn = d_.subroutines[op.id];
                        if (fn.kind != SubroutineKind::Function ||
                            fn.frameOf.kind != Owner::Kind::None || fn.returnType != voidType() ||
                            !fn.params.empty() || !fn.automatic ||
                            fn.classRole != ClassRole::None || fn.mayWait ||
                            fn.instance != body.process->instance || (i == 7 && directive("cover")))
                            bad(r == 3 ? "invalid concurrent property call item"
                                       : "invalid concurrent property action");
                    }
                } else if (ops[0].text.starts_with("$coverage.")) {
                    const auto name = ops[0].text;
                    const auto u32 = [&](std::size_t i) -> std::optional<std::uint32_t> {
                        if (i >= ops.size() || ops[i].kind != Operand::Kind::Const ||
                            ops[i].id >= d_.constants.size() || ty(i) != u2(32))
                            return {};
                        const auto& c = d_.constants[ops[i].id];
                        if (c.aWords.size() != 1 || c.aWords[0] > UINT32_MAX) return {};
                        return static_cast<std::uint32_t>(c.aWords[0]);
                    };
                    const auto val = [&](std::size_t i, Type t) {
                        return i < ops.size() && rawValue(i) && ty(i) == t;
                    };
                    const auto operandU32 = [&](const Operand& o) -> std::optional<std::uint32_t> {
                        if (o.kind != Operand::Kind::Const || o.id >= d_.constants.size() ||
                            d_.constants[o.id].type != u2(32))
                            return {};
                        const auto& c = d_.constants[o.id];
                        if (c.aWords.size() != 1 || c.aWords[0] > UINT32_MAX) return {};
                        return static_cast<std::uint32_t>(c.aWords[0]);
                    };
                    const auto typeOfOperand = [&](const Operand& o) {
                        const auto at = static_cast<std::size_t>(&o - ops.data());
                        return rawValue(at) ? ty(at) : voidType();
                    };
                    const auto operandS64 = [&](const Operand& o) -> std::optional<std::int64_t> {
                        if (o.kind != Operand::Kind::Const || o.id >= d_.constants.size() ||
                            d_.constants[o.id].type != s2(64))
                            return {};
                        const auto& c = d_.constants[o.id];
                        if (c.aWords.size() != 1) return {};
                        return static_cast<std::int64_t>(c.aWords[0]);
                    };
                    // The records of the items of a covergroup, for the crosses
                    // over them, and their eight constant fields.
                    const auto crossPointOf = [&](const CoverageItemRecord& record) {
                        const auto bins = u32(record.at + 4), left = u32(record.at + 7);
                        CrossPoint item;
                        item.point = bins && left == UINT32_MAX;
                        if (item.point && !record.groups.declared)
                            item.bins = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                                *bins + std::uint64_t{record.groups.counted()}, UINT32_MAX));
                        if (record.groups.declared)
                            item.declarations =
                                static_cast<std::uint32_t>(record.groups.declared->bins.size());
                        return item;
                    };
                    const auto itemFields = [&](const CoverageItemRecord& record) {
                        std::array<std::uint32_t, 8> fields{};
                        for (std::size_t j = 0; j < fields.size(); ++j) {
                            const auto n = u32(record.at + 1 + j);
                            if (!n)
                                bad("coverage definition needs constant item fields");
                            else
                                fields[j] = *n;
                        }
                        if (fields[0] >= d_.sources.size() || !fields[1] || !fields[2] ||
                            !fields[4])
                            bad("invalid coverage item location or threshold");
                        return fields;
                    };
                    if (name == "$coverage.new") {
                        const CoverageConstructorLayout layout(ops);
                        const auto nameIndex = layout.name;
                        if (nameIndex == 2 && (!rawValue(1) || !isClass(ty(1))))
                            bad("coverage constructor needs a class receiver");
                        if (layout.typed && (!u32(nameIndex + 1) || !u32(nameIndex + 2)))
                            bad("coverage constructor needs a declaration and constant weight");
                        if (layout.merged) {
                            // Bit 0 merges the instances; bit 1 keeps the
                            // instance query individual.
                            const auto flags = u32(nameIndex + 3);
                            if (!flags || *flags > 3) bad("invalid merged coverage query flags");
                            if (!u32(nameIndex + 4))
                                bad("coverage declaration needs a constant group type weight");
                        }
                        const char* why = nullptr;
                        const auto records =
                            ops[nameIndex].namesScope() && !ops[nameIndex].text.empty()
                                ? parseCoverageItems(ops, layout, operandU32, operandS64, why)
                                : std::nullopt;
                        if (!records) {
                            bad(why ? why
                                    : "coverage definition needs a group name and whole item "
                                      "records");
                            break;
                        }
                        std::vector<CrossPoint> crossed;
                        for (const auto& record : *records)
                            crossed.push_back(crossPointOf(record));
                        std::uint64_t totalBins = 0;
                        for (const auto& record : *records) {
                            const auto i = record.at;
                            if (layout.merged && !u32(i + 9))
                                bad("coverage declaration needs a constant item type weight");
                            const auto [file, line, column, bins, threshold, weight, left, right] =
                                itemFields(record);
                            const auto& groups = record.groups;
                            const auto counted = bins + std::uint64_t{groups.counted()};
                            if (left == UINT32_MAX && right == UINT32_MAX) {
                                if (!groups.crossPoints.empty() || !groups.crossBins.empty() ||
                                    groups.declaredCross || groups.withoutAutomatic)
                                    bad("cross bins need a cross");
                                else if (const auto* error =
                                             coverageGroupsError(groups, bins, typeOfOperand))
                                    bad(error);
                                totalBins += counted + groups.defaultCounters();
                            } else if (const auto product =
                                           crossTuples(groups, left, right, crossed);
                                       product && bins == 0 && !groups.declared &&
                                       groups.sets.empty() && groups.valueBins.empty() &&
                                       groups.transitions.empty() && groups.defaults.empty()) {
                                // At most one counter per bin of its own and per tuple.
                                totalBins += *product + groups.crossBins.size();
                                if (groups.declaredCross) {
                                    totalBins += groups.declaredCross->bins.size();
                                    if (const auto* error =
                                            declaredCrossError(*groups.declaredCross, groups, left,
                                                               right, crossed, typeOfOperand))
                                        bad(error);
                                }
                            } else {
                                bad("invalid coverage bins or cross targets");
                            }
                            if (groups.onlyInCrosses && left != UINT32_MAX)
                                bad("only a point can be only in crosses");
                            // Every counter has a name, or none has; a cross
                            // names the bins that it declares.
                            const auto own = std::ranges::count(
                                groups.crossBins, CoverageItemGroups::Role::Counted,
                                &CoverageItemGroups::CrossBin::role);
                            if (!groups.names.empty() &&
                                groups.named() != (left == UINT32_MAX
                                                       ? counted + groups.defaultCounters()
                                                       : static_cast<std::uint64_t>(own)))
                                bad("coverage bin names must be those of all the bins");
                            if (totalBins > UINT32_MAX || counted > UINT32_MAX)
                                bad("coverage definition exceeds bin limit");
                        }
                    } else if (name == "$coverage.members") {
                        const auto members = parseCoverageMembers(ops, operandU32);
                        Type subject = members ? typeOfOperand(*members->type) : voidType();
                        if (!members)
                            bad("coverage members need a point type and whole values");
                        else if (!isIntegral(subject) || subject.width == 0 || subject.width > 64)
                            bad("declared coverage bins need a point type of 1 to 64 bits");
                        else if (const auto* error =
                                     declaredValuesError(members->values, typeOfOperand, subject))
                            bad(error);
                        else if (in.type.kind == TypeKind::Queue &&
                                 (d_.types[in.type.detail.index()].value != subject ||
                                  d_.types[in.type.detail.index()].fixedRow))
                            bad("coverage members are a queue of the type of the point");
                    } else if (name == "$coverage.tuples") {
                        const auto tuples = parseCoverageTuples(ops, operandU32, operandS64);
                        if (!tuples) {
                            bad("coverage tuples need the points of a cross and whole selections");
                            break;
                        }
                        std::vector<CrossPoint> points;
                        for (const auto& record : tuples->points) {
                            points.push_back(crossPointOf(record));
                            const auto& groups = record.groups;
                            if (const auto fields = itemFields(record);
                                !points.back().point || fields[7] != UINT32_MAX ||
                                !groups.crossPoints.empty() || !groups.crossBins.empty() ||
                                groups.declaredCross || groups.withoutAutomatic)
                                bad("coverage tuples are of coverpoints");
                            else if (const auto* error =
                                         coverageGroupsError(groups, fields[3], typeOfOperand))
                                bad(error);
                        }
                        for (const auto* type : tuples->types)
                            if (const auto t = typeOfOperand(*type);
                                !isIntegral(t) || t.width == 0 || t.width > 64)
                                bad("declared coverage bins need a point type of 1 to 64 bits");
                        if (const auto* error = crossSelectError(tuples->select, tuples->types,
                                                                 points, typeOfOperand))
                            bad(error);
                        if (in.type.kind == TypeKind::Queue && !isArrayOf(in.type, u4(64)))
                            bad("coverage tuples are a queue of 64 four-state bits");
                    } else if (name == "$coverage.self") {
                        // Only a sampling process reads the instance it samples.
                        // Its guards and watches read it in its frame.
                        const Process* sampling = body.process;
                        if (const auto* s = body.subroutine;
                            s && readsWaiterFrame(s->kind) &&
                            s->frameOf.kind == Owner::Kind::Process &&
                            s->frameOf.id < d_.processes.size())
                            sampling = &d_.processes[s->frameOf.id];
                        if (ops.size() != 1 || !sampling ||
                            sampling->kind != ProcessKind::General ||
                            sampling->parent.kind == Owner::Kind::None)
                            bad("coverage self needs a sampling process");
                    } else if (name == "$coverage.strobed") {
                        if (ops.size() != 1 || !body.process ||
                            body.process->kind != ProcessKind::Postponed)
                            bad("coverage strobed needs a postponed process");
                    } else if (name == "$coverage.type_percent" || name == "$coverage.type_count") {
                        const bool count = name == "$coverage.type_count";
                        if (ops.size() != (count ? 4U : 3U) || !u32(1) || !u32(2) ||
                            (count && !val(3, u2(1))))
                            bad("invalid coverage type query");
                    } else if (name == "$coverage.type_option" ||
                               name == "$coverage.set_type_option") {
                        // declaration, item, member, declared or written value.
                        const bool set = name == "$coverage.set_type_option";
                        const int kind = ops.size() == 5 && ops[3].kind == Operand::Kind::Text
                                             ? coverageOptionKind(ops[3].text, true)
                                             : 0;
                        const Type want = kind == 2 ? Type{TypeKind::String} : s2(32);
                        if (!kind || !u32(1) || !u32(2) || !isValue(4) || ty(4) != want ||
                            (set ? in.type != voidType() : in.type != want))
                            bad("invalid coverage type option");
                    } else if (name == "$coverage.overall") {
                        // $get_coverage (ASSERTION_COVERAGE_SPEC, "Results of P5.5").
                        if (ops.size() != 1 || in.type.kind != TypeKind::Real)
                            bad("invalid overall coverage query");
                    } else if (name == "$coverage.database" || name == "$coverage.load") {
                        // $set_coverage_db_name and $load_coverage_db: one string, void.
                        if (ops.size() != 2 || !isValue(1) || ty(1) != Type{TypeKind::String} ||
                            in.type != voidType())
                            bad("invalid coverage file name");
                    } else if (name == "$coverage.control" || name == "$coverage.items") {
                        // The control or, for the items, whether only the covered
                        // ones count; the type, the extent, and what is named: a
                        // string, or the row of an instance, none for $root.
                        const auto first = name == "$coverage.items" ? u2(1) : s2(32);
                        const auto instance = u32(4);
                        if (ops.size() != 5 || d_.coverageDefinitions.empty() ||
                            in.type != s2(32) || !val(1, first) || !val(2, s2(32)) ||
                            !val(3, s2(32)) ||
                            (instance ? *instance != kNone && *instance >= d_.instances.size()
                                      : !isValue(4) || ty(4) != Type{TypeKind::String}))
                            bad("invalid coverage control or query");
                    } else if (name == "$coverage.save" || name == "$coverage.merge") {
                        if (ops.size() != 3 || d_.coverageDefinitions.empty() ||
                            in.type != s2(32) || !val(1, s2(32)) || !isValue(2) ||
                            ty(2) != Type{TypeKind::String})
                            bad("invalid coverage data name");
                    } else if (!val(1, u2(64)))
                        bad("coverage method needs an instance");
                    else if (name == "$coverage.option" || name == "$coverage.set_option") {
                        // handle, item, member[, value].
                        const bool set = name == "$coverage.set_option";
                        const int kind =
                            ops.size() == (set ? 5U : 4U) && ops[3].kind == Operand::Kind::Text
                                ? coverageOptionKind(ops[3].text, false)
                                : 0;
                        const Type want = kind == 2 ? Type{TypeKind::String} : s2(32);
                        if (!kind || !u32(2) ||
                            (set ? !isValue(4) || ty(4) != want || in.type != voidType()
                                 : in.type != want))
                            bad("invalid coverage option");
                    } else if (name == "$coverage.item_enable") {
                        if (ops.size() != 4 || !u32(2) || !val(3, u2(1)))
                            bad("coverage item enable needs an item and one bit");
                    } else if (name == "$coverage.watch") {
                        if (const auto* why = coverageWatchError(body, in, tempType, previous))
                            bad(why);
                    } else if (name == "$coverage.sample") {
                        if (ops.size() < 4) bad("coverage sample needs a point");
                        for (std::size_t i = 2; i < ops.size();) {
                            auto count = u32(i++);
                            if (!count || i >= ops.size() || *count > ops.size() - i - 1) {
                                bad("coverage sample length exceeds record");
                                break;
                            }
                            if (!val(i++, u2(1))) bad("coverage sample needs a guard");
                            for (std::size_t j = 0; j < *count; ++j)
                                if (!val(i++, u2(1))) bad("coverage bin match needs one bit");
                            while (i < ops.size() && ops[i].kind == Operand::Kind::Text) {
                                if (ops[i].text == "guards") {
                                    // The guards of a cross's bins.
                                    const auto guards = u32(i + 1);
                                    if (!guards || *guards > ops.size() - i - 2) {
                                        bad("invalid coverage cross guards");
                                        i = ops.size();
                                        break;
                                    }
                                    for (std::uint32_t g = 0; g < *guards; ++g)
                                        if (!val(i + 2 + g, u2(1)))
                                            bad("coverage bin guard needs one bit");
                                    i += 2 + *guards;
                                    break;
                                }
                                if (ops[i].text == "value") {
                                    // The sampled value and the guards of the bins
                                    // the kernel matches.
                                    const auto guards = u32(i + 2);
                                    const auto valueType = i + 1 < ops.size() && rawValue(i + 1)
                                                               ? ty(i + 1)
                                                               : voidType();
                                    if (!isIntegral(valueType) || valueType.width > 64 || !guards ||
                                        *guards > ops.size() - i - 3) {
                                        bad("invalid coverage sample value");
                                        i = ops.size();
                                        break;
                                    }
                                    for (std::uint32_t g = 0; g < *guards; ++g)
                                        if (!val(i + 3 + g, u2(1)))
                                            bad("coverage bin guard needs one bit");
                                    i += 3 + *guards;
                                    break;
                                }
                                if (ops.size() - i < 3 || ops[i].text != "illegal" ||
                                    ops[i + 1].kind != Operand::Kind::Text ||
                                    ops[i + 1].text.empty() || !val(i + 2, u2(1))) {
                                    bad("invalid illegal bin name or match bit");
                                    i = ops.size();
                                    break;
                                }
                                i += 3;
                            }
                        }
                    } else if (name == "$coverage.sampler") {
                        // A process of its own, started with the instance and
                        // forked by nothing (ASSERTION_COVERAGE_SPEC, "Sampling").
                        const bool ok =
                            ops.size() == 3 && ops[2].kind == Operand::Kind::Process &&
                            ops[2].id < d_.processes.size() &&
                            d_.processes[ops[2].id].kind == ProcessKind::General &&
                            d_.processes[ops[2].id].parent.kind == body.owner.kind &&
                            d_.processes[ops[2].id].parent.id == body.owner.id &&
                            std::ranges::none_of(
                                d_.processes[ops[2].id].frame,
                                [](const auto& v) { return v.home == FrameHome::Capture; });
                        if (!ok)
                            bad("coverage sampler needs a general child process without captures");
                    } else if (name == "$coverage.strobe") {
                        // The process that samples at the end of the slot.
                        if (ops.size() != 3 || ops[2].kind != Operand::Kind::Process ||
                            ops[2].id >= d_.processes.size() ||
                            d_.processes[ops[2].id].kind != ProcessKind::Postponed)
                            bad("coverage strobe needs a postponed process");
                    } else if (name == "$coverage.bind") {
                        // The actuals of the constructor's formals, in order: an
                        // integral value of at most 64 bits, a real one, or a
                        // ref (19.3).
                        for (std::size_t i = 2; i < ops.size(); ++i) {
                            const auto t = ty(i);
                            if (!(t.kind == TypeKind::Ref || (coverageNumber(t) && rawValue(i))))
                                bad("coverage arguments are numbers or refs");
                        }
                    } else if (name == "$coverage.argument") {
                        if (ops.size() != 3 || !u32(2) || !coverageNumber(in.type))
                            bad("coverage argument needs a constant index and a number as result");
                    } else if (name == "$coverage.owner") {
                        if (ops.size() != 2 || !isClass(in.type))
                            bad("coverage owner requires a class result");
                    } else if (name == "$coverage.active") {
                        if (ops.size() != 2) bad("coverage active takes only its receiver");
                    } else if (name == "$coverage.enable") {
                        if (ops.size() != 3 || !val(2, u2(1))) bad("coverage enable needs one bit");
                    } else if (name == "$coverage.percent" || name == "$coverage.count") {
                        const bool count = name == "$coverage.count";
                        if (ops.size() != (count ? 4U : 3U) || !u32(2) || (count && !val(3, u2(1))))
                            bad("invalid coverage query");
                    } else
                        bad("unknown coverage operation");
                } else if (ops[0].text == "$vpi.call") {
                    if (ops.size() < 7 || (ops.size() - 7) % 5 != 0) {
                        bad("VPI call needs a prefix and argument quintuples");
                        break;
                    }
                    for (const std::size_t i : {std::size_t{1}, std::size_t{3}})
                        if (ops[i].kind != Operand::Kind::Const || !isValue(i) || ty(i) != u2(32))
                            bad("VPI identifiers must be 32-bit constants");
                    if (ops[2].kind != Operand::Kind::Text || ops[2].text.empty() ||
                        ops[2].text[0] != '$' || !ops[4].namesScope())
                        bad("VPI call needs registered name and scope");
                    for (const std::size_t i : {std::size_t{5}, std::size_t{6}})
                        if (ops[i].kind != Operand::Kind::Const || !isValue(i) || ty(i) != s2(32))
                            bad("VPI time scale must be signed 32-bit constants");
                    if (rt.kind != TypeKind::Void && !isIntegral(rt) && rt.kind != TypeKind::Real)
                        bad("unsupported VPI result type");
                    for (std::size_t i = 7; i < ops.size(); i += 5) {
                        const bool deferred = ops[i].kind == Operand::Kind::Subroutine;
                        if (deferred) {
                            checkWaiter(body, ops[i], SubroutineKind::VpiArgument, bad);
                        } else if (!isValue(i) || (!isIntegral(ty(i)) && !isReal(ty(i)) &&
                                                   !(isContainer(ty(i)) && i + 4 < ops.size() &&
                                                     ops[i + 4].text == "container"))) {
                            bad("unsupported VPI argument type");
                        }
                        const bool unbound =
                            ops[i + 1].kind == Operand::Kind::Text && ops[i + 1].text.empty();
                        if (!unbound && (!isValue(i + 1) || ty(i + 1).kind != TypeKind::Ref))
                            bad("VPI argument needs a typed reference or empty marker");
                        if (!isValue(i + 2) || ty(i + 2) != u4(64) ||
                            ops[i + 3].kind != Operand::Kind::Text ||
                            ops[i + 4].kind != Operand::Kind::Text)
                            bad("invalid VPI argument offset or metadata");
                        const auto& access = ops[i + 4].text;
                        const bool bound = access == "variable" || access == "net" ||
                                           access == "net-whole" || access == "net-part";
                        const bool expression = access == "system-function" ||
                                                access == "function" || access == "operation" ||
                                                access == "select" || access == "variable-value" ||
                                                access == "parameter-value";
                        const bool real = access == "real-literal" || access == "time-literal";
                        const bool bits = access == "string-literal" ||
                                          access == "decimal-literal" ||
                                          access == "binary-literal" || access == "octal-literal" ||
                                          access == "hex-literal";
                        const bool literal = real || bits || access == "parameter" ||
                                             access == "container" || access == "scope" ||
                                             access == "object" || access == "empty" ||
                                             access == "null";
                        if (access == "scope" &&
                            (!isValue(i) || ty(i) != u2(1) ||
                             !std::ranges::any_of(d_.foreignObjects, [&](const auto& row) {
                                 return row.name == ops[i + 3].text &&
                                        (isInstance(row.scopeKind) ||
                                         row.scopeKind == ForeignScopeKind::Generate);
                             })))
                            bad("VPI scope argument requires a reflected module or generate scope");
                        if (access == "object" &&
                            (!isValue(i) || ty(i) != u2(1) ||
                             !std::ranges::any_of(d_.foreignObjects, [&](const auto& row) {
                                 return row.name == ops[i + 3].text &&
                                        (row.slot != kNone || !row.members.empty());
                             })))
                            bad("VPI object argument requires a reflected net or variable");
                        if (!bound && !expression && !literal && access != "value")
                            bad("invalid VPI argument access kind");
                        if (unbound == bound || deferred != expression)
                            bad("VPI access kind differs from binding");
                        const bool held = access == "container" && isValue(i) && isContainer(ty(i));
                        if (literal && !held && ops[i].kind != Operand::Kind::Const)
                            bad("VPI literal or object metadata requires a constant");
                        if ((bits || access == "container") && !held &&
                            (!isValue(i) || !isIntegral(ty(i))))
                            bad("VPI string, number or container needs integral data");
                        if (real && (!isValue(i) || ty(i).kind != TypeKind::Real))
                            bad("VPI real or time literal needs a real value");
                        if (ops[3].kind == Operand::Kind::Const &&
                            ops[3].id < d_.constants.size() &&
                            !d_.constants[ops[3].id].aWords.empty())
                            for (const auto& declaration : d_.foreignArguments) {
                                if (declaration.site != d_.constants[ops[3].id].aWords[0] ||
                                    declaration.argument != (i - 7) / 5)
                                    continue;
                                // A variable without a binding is read by its evaluator.
                                const bool property = access == "variable-value" && deferred &&
                                                      ops[i].id < d_.subroutines.size();
                                if (!property && !isValue(i)) {
                                    bad("VPI argument declaration needs a variable");
                                    continue;
                                }
                                const Type held =
                                    property ? d_.subroutines[ops[i].id].returnType : ty(i);
                                const auto span = declaration.left >= declaration.right
                                                      ? std::uint64_t(declaration.left) -
                                                            std::uint64_t(declaration.right)
                                                      : std::uint64_t(declaration.right) -
                                                            std::uint64_t(declaration.left);
                                const auto* offset = ops[i + 2].kind == Operand::Kind::Const &&
                                                             ops[i + 2].id < d_.constants.size()
                                                         ? &d_.constants[ops[i + 2].id]
                                                         : nullptr;
                                if (declaration.left < INT32_MIN || declaration.left > INT32_MAX ||
                                    declaration.right < INT32_MIN ||
                                    declaration.right > INT32_MAX || !isIntegral(held) ||
                                    held.width == 0 || span != held.width - 1 ||
                                    unbound != property ||
                                    (!property && ops[i + 4].text != "variable" &&
                                     !(declaration.partSelect &&
                                       (ops[i + 4].text == "net" ||
                                        ops[i + 4].text == "net-part"))) ||
                                    (!property && ops[i + 3].text.empty()) || !offset ||
                                    offset->aWords.empty() ||
                                    (!declaration.partSelect && offset->aWords[0] != 0) ||
                                    (declaration.partSelect &&
                                     (declaration.scalar || declaration.integer ||
                                      declaration.variable != ForeignVariableKind::None)) ||
                                    std::ranges::any_of(offset->bWords,
                                                        [](auto w) { return w != 0; }) ||
                                    (declaration.scalar &&
                                     (declaration.integer || held.width != 1)) ||
                                    (declaration.integer && held.width != 32) ||
                                    !variableFits(declaration.variable, held, declaration.integer))
                                    bad("invalid VPI argument declaration metadata");
                            }
                    }
                } else if (ops[0].text == "$strength.format") {
                    if (ops.size() != 2 || rt != Type{TypeKind::String, 0} || !isValue(1) ||
                        ty(1).kind != TypeKind::Strength)
                        bad("strength format needs one complete strength value and a string "
                            "result");
                } else if (ops[0].text == "$sformatf.runtime.pattern" ||
                           ops[0].text == "$sformatf.runtime.strength") {
                    const Type stringType{TypeKind::String, 0};
                    const bool strength = ops[0].text == "$sformatf.runtime.strength";
                    const std::size_t stride = strength ? 5 : 4;
                    if (ops.size() < 5 || (ops.size() - 5) % stride != 0) {
                        bad("runtime pattern format needs a prefix and argument quartets");
                        break;
                    }
                    if ((!isIntegral(rt) && rt != stringType) || !ops[1].namesScope() ||
                        ops[2].kind != Operand::Kind::Text || !isValue(3) || ty(3) != u2(64) ||
                        !isValue(4) || (!isIntegral(ty(4)) && ty(4) != stringType))
                        bad("invalid runtime pattern format prefix or result type");
                    for (std::size_t i = 5; i < ops.size(); i += stride) {
                        if (ops[i].kind == Operand::Kind::Text) {
                            for (std::size_t j = i; j < i + stride; ++j)
                                if (ops[j].kind != Operand::Kind::Text || !ops[j].text.empty())
                                    bad("an empty format argument needs four empty markers");
                            continue;
                        }
                        if (ops[i].kind != Operand::Kind::Pattern ||
                            ops[i].id >= d_.patterns.size()) {
                            bad("runtime format argument needs a valid pattern layout");
                            continue;
                        }
                        const Type raw = d_.patterns[ops[i].id].value;
                        // The vector of a union prints only as its pattern.
                        const bool scalar =
                            d_.patterns[ops[i].id].kind != PatternLayout::Kind::Overlay &&
                            (isIntegral(raw) || raw == stringType || raw.kind == TypeKind::Real ||
                             raw.kind == TypeKind::ShortReal);
                        if (scalar) {
                            if (!isValue(i + 1) || ty(i + 1) != raw)
                                bad("runtime format scalar differs from its pattern type");
                        } else if (ops[i + 1].kind != Operand::Kind::Text ||
                                   !ops[i + 1].text.empty()) {
                            bad("runtime format aggregate needs an empty scalar marker");
                        }
                        if (strength) {
                            const auto& metadata = ops[i + 4];
                            const bool absent =
                                metadata.kind == Operand::Kind::Text && metadata.text.empty();
                            if (!absent && (!isValue(i + 4) || !isIntegral(raw) ||
                                            ty(i + 4) != strengthType(raw.width)))
                                bad("runtime strength metadata differs from its raw scalar");
                        }
                        for (std::size_t j = i + 2; j < i + 4; ++j)
                            if (!isValue(j) || ty(j) != stringType)
                                bad("runtime format presentations must be string values");
                    }
                } else if (ops[0].text == "$assertcontrol") {
                    // Four integral values, then "scope" and a row of the
                    // dump table (kNone for none) or "site" and a site (5.12).
                    for (std::size_t i = 1; i < 5 && i < ops.size(); ++i)
                        if (!isValue(i) || !isIntegral(ty(i)) || ty(i).width > 64)
                            bad("needs four integral values");
                    for (std::size_t i = 5; i < ops.size(); i += 2) {
                        const bool scope =
                            ops[i].kind == Operand::Kind::Text && ops[i].text == "scope";
                        const bool site =
                            ops[i].kind == Operand::Kind::Text && ops[i].text == "site";
                        const bool row =
                            scope && i + 1 < ops.size() &&
                            ops[i + 1].kind == Operand::Kind::Const &&
                            ops[i + 1].id < d_.constants.size() &&
                            d_.constants[ops[i + 1].id].aWords.size() == 1 &&
                            (d_.constants[ops[i + 1].id].aWords[0] == kNone ||
                             d_.constants[ops[i + 1].id].aWords[0] < d_.dumpScopes.size());
                        if (!row && !(site && i + 1 < ops.size() && assertionSite(ops[i + 1]))) {
                            bad("names a scope or assertion that is no row of its table");
                            break;
                        }
                    }
                    if (in.result != kNone) bad("is a task");
                } else if (ops[0].text == "$assert.queue") {
                    // The site of a queued property, an optional identity for
                    // `disable`, then pairs of a local and its value (5.12).
                    std::size_t at = 2;
                    if (at < ops.size() && ops[at].kind == Operand::Kind::Scope) ++at;
                    propertyInstance(1, at, ops.size(), "queued ");
                    if (in.result != kNone) bad("is a task");
                } else if (ops[0].text == "$checker.free") {
                    // The active free variables of a checker instance, then
                    // the sites of its assume set (5.12; 17.7.2).
                    if (!descriptor()) {
                        bad("the free variables of a checker need a dedicated static initial "
                            "process");
                        break;
                    }
                    std::size_t i = 1;
                    for (; i < ops.size() && ops[i].kind == Operand::Kind::Slot; ++i) {
                        const auto& op = ops[i];
                        if (op.id >= d_.slots.size() || op.lsb || op.width ||
                            !isIntegral(d_.slots[op.id].type) || d_.slots[op.id].type.width == 0 ||
                            d_.slots[op.id].subroutine != kNone ||
                            d_.slots[op.id].kind != SlotKind::Var)
                            bad("a free variable is whole elements of an integral variable");
                    }
                    if (i == 1) bad("names no free variable");
                    for (; i < ops.size(); ++i) {
                        const auto found =
                            assertionSite(ops[i])
                                ? propertyOfSite_.find(d_.constants[ops[i].id].aWords[0])
                                : propertyOfSite_.end();
                        if (found == propertyOfSite_.end() ||
                            !found->second->operands[3].text.ends_with("assume"))
                            bad("an assume set is of assumptions");
                    }
                    if (in.result != kNone) bad("is a task");
                } else if (ops[0].text == "$assert.result") {
                    // The site, its timing, an optional identity for `disable`,
                    // and the condition (5.12).
                    const std::size_t at =
                        ops.size() > 3 && ops[3].kind == Operand::Kind::Scope ? 4 : 3;
                    if (nOps(at + 1)) {
                        if (!assertionSite(ops[1])) bad("names no assertion site");
                        if (ops[2].kind != Operand::Kind::Text ||
                            (ops[2].text != "simple" && ops[2].text != "#0" &&
                             ops[2].text != "final"))
                            bad("needs \"simple\", \"#0\" or \"final\"");
                        if (ty(at) != u2(1)) bad("needs a condition of type u2(1)");
                    }
                    if (in.result != kNone) bad("is a task");
                } else if (ops[0].text == "$assert.site") {
                    if (nOps(2) && !assertionSite(ops[1])) bad("names no assertion site");
                    if (in.result == kNone || rt != u2(4)) bad("returns the site's state as u2(4)");
                } else if (ops[0].text == "$monitor" || ops[0].text == "$dumpvars") {
                    // Rule 7: these may not follow automatic variables (13.3.2).
                    for (const Operand& o : ops)
                        if (o.kind == Operand::Kind::Frame)
                            bad("may not refer to an automatic variable");
                    // The levels, then what to dump as rows of the dump
                    // table (SIR_SPEC.md 2): "scope" or "var" and the row,
                    // kNone for something that is not dumped.
                    for (std::size_t i = 2; ops[0].text == "$dumpvars" && i < ops.size(); i += 2) {
                        const bool scope =
                            ops[i].kind == Operand::Kind::Text && ops[i].text == "scope";
                        const bool var = ops[i].kind == Operand::Kind::Text && ops[i].text == "var";
                        const std::uint64_t n = scope ? d_.dumpScopes.size() : d_.dumpVars.size();
                        if ((!scope && !var) || i + 1 >= ops.size() ||
                            ops[i + 1].kind != Operand::Kind::Const ||
                            ops[i + 1].id >= d_.constants.size() ||
                            d_.constants[ops[i + 1].id].aWords.empty() ||
                            (d_.constants[ops[i + 1].id].aWords[0] >= n &&
                             d_.constants[ops[i + 1].id].aWords[0] != kNone)) {
                            bad("names a scope or variable that is no row of the dump table");
                            break;
                        }
                    }
                }
                // systasks.def is the one list of the names a syscall may
                // have, and of the operands each name's handler reads by
                // position (SIR_SPEC.md 8). It adds an error only when the
                // instruction's own checks found none.
                if (errors_.size() == reported) {
                    const auto task = sysTask(ops[0].text);
                    if (!task)
                        bad("names no system task of systasks.def");
                    else if (ops.size() < task->minOperands)
                        bad("has fewer operands than its system task reads");
                    else if (task->kind == SysTaskKind::Time ||
                             task->kind == SysTaskKind::Realtime) {
                        // The time is divided by this operand, the ticks of
                        // the caller's time unit (SIR_SPEC.md 8).
                        const Operand& unit = ops[1];
                        const bool constant =
                            unit.kind == Operand::Kind::Const && unit.id < d_.constants.size();
                        const auto any = [](const std::vector<std::uint64_t>& words) {
                            return std::ranges::any_of(words,
                                                       [](std::uint64_t w) { return w != 0; });
                        };
                        if (!constant || !any(d_.constants[unit.id].aWords) ||
                            any(d_.constants[unit.id].bWords))
                            bad("the time unit must be a constant that is not zero");
                    }
                    if (task && errors_.size() == reported) {
                        const auto message =
                            syscallContractError(d_, *body.frame, tempType, in, *task);
                        if (!message.empty()) {
                            bad(std::string(message));
                        } else if (task->kind == SysTaskKind::DpiCall) {
                            checkDpiSignature();
                        } else if (task->kind == SysTaskKind::ReadMem) {
                            const auto& memory = ops[2];
                            if (body.process && memory.kind == Operand::Kind::Slot) {
                                const SlotRange whole{SlotId{memory.id}, 0, 0, 0, 0};
                                if (std::ranges::none_of(
                                        body.process->writes, [&](const auto& write) {
                                            return covers(d_.slots[memory.id], write, whole);
                                        }))
                                    bad("read-memory process needs a whole-memory write range");
                            }
                            if (body.subroutine && memory.kind == Operand::Kind::Frame &&
                                std::ranges::any_of(body.subroutine->params, [&](const auto& p) {
                                    return p.frameVar == FrameVarId{memory.id} &&
                                           p.dir == Direction::ConstRef;
                                }))
                                bad("read-memory destination is a const ref argument");
                        }
                    }
                }
                break;
            }
            case Op::Builtin:
                if (ops.empty() || ops[0].kind != Operand::Kind::Text || ops[0].text.empty())
                    bad("first operand must be the method name");
                else if (const auto* signature = methodSignature(ops[0].text)) {
                    if (!matchesMethodValue(rt, signature->result))
                        bad("result type differs from the built-in method signature");
                    const auto& values = signature->values;
                    const auto count = static_cast<std::size_t>(
                        std::ranges::find(values, MethodValue::None) - values.begin());
                    if (nOps(count + 1))
                        for (std::size_t i = 0; i < count; ++i)
                            if (!isValue(i + 1) || !matchesMethodValue(ty(i + 1), values[i]))
                                bad("operand differs from the built-in method signature");
                } else
                    bad("names no method of systasks.def");
                break;
            case Op::Br:
                if (blockArgs(0, false) != ops.size()) bad("has extra operands");
                break;
            case Op::BrIf:
                if (ops.empty() || !width1(ty(0))) {
                    bad("needs a 1-bit condition");
                    break;
                }
                if (blockArgs(blockArgs(1, false), false) != ops.size()) bad("has extra operands");
                break;
            case Op::Ret: {
                const Type want =
                    body.subroutine != nullptr ? body.subroutine->returnType : voidType();
                if (want.kind == TypeKind::Void)
                    nOps(0);
                else if (nOps(1) && (!isValue(0) || !fits(want, ty(0))))
                    bad("needs a value of the return type " + toString(want));
                break;
            }
            case Op::WaitDelay:
                if (nOps(2) && !delayOk(0)) bad("needs an integral delay");
                continuation();
                break;
            case Op::WaitEvent: {
                if (ops.size() < 2) {
                    bad("needs at least one event and a block");
                    break;
                }
                // Slot ranges, watches and loaded event values each have an
                // optional iff guard (SIR_SPEC 7.2; capture contract 5/7).
                bool afterItem = false;
                for (std::size_t i = 0; i + 1 < ops.size(); ++i) {
                    const Operand& o = ops[i];
                    const bool watch = o.kind == Operand::Kind::Subroutine &&
                                       o.id < d_.subroutines.size() &&
                                       d_.subroutines[o.id].kind == SubroutineKind::Watch;
                    const bool eventValue = isValue(i) && ty(i) == Type{TypeKind::Event, 0};
                    if (o.kind == Operand::Kind::Slot || watch || eventValue) {
                        if (watch) checkWaiter(body, o, SubroutineKind::Watch, bad);
                        if (watch && isReal(d_.subroutines[o.id].returnType))
                            bad("an event expression has no real value");
                        if (o.kind == Operand::Kind::Slot && ty(i).kind == TypeKind::Event &&
                            (o.edge != Edge::Any || o.lsb != 0 || o.width != 0))
                            bad("named event items have no edge or packed range");
                        if (eventValue && !eventTarget(i))
                            bad("named event values have no edge, range or argument count");
                        afterItem = true;
                        continue;
                    }
                    if (o.kind == Operand::Kind::Subroutine && afterItem) {
                        checkGuard(body, o, bad);
                        afterItem = false;
                        continue;
                    }
                    bad("events must be slot ranges or watches, each with an optional iff guard");
                }
                continuation();
                break;
            }
            case Op::WaitCond:
                if (nOps(2)) {
                    if (ops[0].kind != Operand::Kind::Subroutine)
                        bad("needs a guard");
                    else
                        checkGuard(body, ops[0], bad);
                }
                continuation();
                break;
            case Op::WaitNamed:
                if (nOps(2) && !eventTarget(0)) bad("needs an event slot");
                continuation();
                break;
            case Op::WaitExpect:
                // The site and the values its attempt keeps, then the blocks
                // after a success, a failure and neither (16.17).
                if (ops.size() < 4) {
                    bad("needs an assertion site and three blocks");
                    break;
                }
                propertyInstance(0, 1, ops.size() - 3, "expect");
                blockArgs(ops.size() - 3, true);
                blockArgs(ops.size() - 2, true);
                continuation();
                break;
            case Op::WaitOrder:
                // The events, then the blocks after a success and a failure.
                if (ops.size() < 3) {
                    bad("needs events and two blocks");
                    break;
                }
                for (std::size_t i = 0; i + 2 < ops.size(); ++i)
                    if (!eventTarget(i)) bad("needs event slots or values");
                blockArgs(ops.size() - 2, true);
                continuation();
                break;
            case Op::Fork: {
                if (ops.size() < 3) {
                    bad("needs processes, a join kind and a block");
                    break;
                }
                const Operand& join = ops[ops.size() - 2];
                if (join.kind != Operand::Kind::Text ||
                    (join.text != "join" && join.text != "join_any" && join.text != "join_none"))
                    bad("join kind must be join, join_any or join_none");
                for (std::size_t i = 0; i + 2 < ops.size(); ++i) {
                    const Operand& o = ops[i];
                    if (o.kind != Operand::Kind::Process || o.id >= d_.processes.size()) {
                        bad("children must be processes");
                        continue;
                    }
                    const Owner& parent = d_.processes[o.id].parent;
                    if (parent.kind != body.owner.kind || parent.id != body.owner.id)
                        bad("child @" + std::to_string(o.id) + " has another parent");
                }
                continuation();
                break;
            }
            case Op::WaitDpi: {
                continuation();
                if (ops.size() < 5 || ops[0].kind != Operand::Kind::Text ||
                    ops[0].text != "$dpi.call" || ops[2].kind != Operand::Kind::Text ||
                    !ops[2].text.starts_with('T') || !dpiFormals(ops[2].text) ||
                    ops.size() != 5 + dpiOperandCount(*dpiFormals(ops[2].text))) {
                    bad("needs a context imported task, arguments, scope and continuation");
                    break;
                }
                auto call = in;
                call.op = Op::Syscall;
                call.operands.pop_back();
                const auto contract = sysTask("$dpi.call");
                if (contract) {
                    const auto error =
                        syscallContractError(d_, *body.frame, tempType, call, *contract);
                    if (!error.empty())
                        bad(std::string(error));
                    else
                        checkDpiSignature();
                }
                break;
            }
            case Op::WaitFork:
                nOps(1);
                continuation();
                break;
            case Op::CallTask: {
                if (ops.size() < 2 || ops[0].kind != Operand::Kind::Subroutine ||
                    ops[0].id >= d_.subroutines.size()) {
                    bad("needs a task and a block");
                    break;
                }
                const Subroutine& callee = d_.subroutines[ops[0].id];
                if (callee.kind != SubroutineKind::Task || !callee.mayWait)
                    bad("calls only tasks that may wait");
                if (callee.classRole == ClassRole::Constructor ||
                    callee.classRole == ClassRole::Method)
                    bad("instance methods and constructors need their class operation");
                checkArgs(callee, 1, ops.size() - 1);
                continuation();
                break;
            }
        }
    }

    template <typename Bad>
    void checkGuard(const Body& body, const Operand& o, const Bad& bad) const {
        checkWaiter(body, o, SubroutineKind::Guard, bad);
    }

    /// o names a guard or a watch (kind) of the frame of the body that waits.
    template <typename Bad>
    void checkWaiter(const Body& body, const Operand& o, SubroutineKind kind,
                     const Bad& bad) const {
        if (o.id >= d_.subroutines.size()) return;
        const Subroutine& g = d_.subroutines[o.id];
        if (g.kind != kind)
            bad("@" + std::to_string(o.id) + " is not a " + kindName(kind));
        else if (g.frameOf.kind != body.owner.kind || g.frameOf.id != body.owner.id)
            bad(std::string(kindName(kind)) + " @" + std::to_string(o.id) + " reads another frame");
    }

    bool rangeCovered(const Slot& shape, SlotRange outer, SlotRange inner) const {
        const auto canonical = [&](SlotId id) {
            if (id.index() >= d_.slots.size()) return id;
            const SlotId view = d_.slot(id).viewOf;
            return view != kNone && view.index() < d_.slots.size() ? view : id;
        };
        outer.slot = canonical(outer.slot);
        inner.slot = canonical(inner.slot);
        return covers(shape, outer, inner);
    }

    // Rule 6, second half: what an always_comb, always_latch or always_ff
    // writes, no other process writes; a uwire has one driver; a variable
    // has at most one continuous assignment. The writes of each slot are
    // sorted by place and swept, rather than every pair of processes
    // compared; the errors come in the order of the processes and of their
    // writes, first by the earlier process.
    void checkWriteConflicts() {
        const auto& ps = d_.processes;
        std::vector<WriteExtent> writes;
        for (std::size_t i = 0; i < ps.size(); ++i) {
            // Initial values of declarations are written by no process
            // (6.8). assign and force hold a target over its other writers
            // (SCHEDULER_SPEC.md 14).
            if (ps[i].kind == ProcessKind::StaticInit || ps[i].kind == ProcessKind::Override)
                continue;
            // What only a virtual interface leads to: another instance's
            // variable may be the one that is written (SIR_SPEC.md 3.4).
            const RangeSet through(ps[i].through);
            for (std::size_t k = 0; k < ps[i].writes.size(); ++k) {
                const SlotRange& r = ps[i].writes[k];
                if (through.contains(r)) continue;
                // A static subroutine's variables and arguments: a call
                // copies into them, and slang reports the assignments
                // inside the function (SIR_SPEC.md 10).
                if (r.slot.index() >= d_.slots.size() || d_.slot(r.slot).subroutine != kNone)
                    continue;
                const auto [elemLo, elemHi] = extent(r.firstElem, r.numElems);
                const auto [bitLo, bitHi] = extent(r.lsb, r.width);
                const SlotId view = d_.slot(r.slot).viewOf;
                const SlotId physical =
                    view != kNone && view.index() < d_.slots.size() ? view : r.slot;
                writes.push_back({physical, elemLo, elemHi, bitLo, bitHi, static_cast<ProcessId>(i),
                                  static_cast<std::uint32_t>(k), writerOf(ps[i], r)});
            }
        }
        std::ranges::sort(writes, [](const WriteExtent& x, const WriteExtent& y) {
            return std::tie(x.slot, x.elemLo, x.elemHi, x.bitLo) <
                   std::tie(y.slot, y.elemLo, y.elemHi, y.bitLo);
        });
        std::vector<Clash> found;
        for (std::size_t b = 0; b < writes.size();) {
            std::size_t e = b;
            while (e < writes.size() && writes[e].slot == writes[b].slot)
                ++e;
            sweepSlot(std::span(writes).subspan(b, e - b), found);
            b = e;
        }
        std::ranges::sort(found, [](const Clash& x, const Clash& y) {
            return std::tie(x.first, x.second, x.firstIndex, x.secondIndex) <
                   std::tie(y.first, y.second, y.firstIndex, y.secondIndex);
        });
        for (const Clash& c : found)
            error(processWhere(c.second) + " " + d_.process(c.second).name,
                  "writes %s" + std::to_string(c.slot.index()) + " (" + d_.slot(c.slot).name +
                      "), which " + processWhere(c.first) + " also writes",
                  d_.process(c.second).loc);
    }

    /// The writes of one slot, sorted by elements and then bits. Writes
    /// with the same elements form a group; each group is swept on its own
    /// and with each earlier group whose elements overlap its own.
    void sweepSlot(std::span<const WriteExtent> slotWrites, std::vector<Clash>& found) const {
        const SlotKind kind = d_.slot(slotWrites.front().slot).kind;
        struct Group {
            std::span<const WriteExtent> writes;
            std::array<bool, kWriters> has{};
        };
        std::vector<Group> open;
        for (std::size_t b = 0; b < slotWrites.size();) {
            std::size_t e = b;
            while (e < slotWrites.size() && slotWrites[e].elemLo == slotWrites[b].elemLo &&
                   slotWrites[e].elemHi == slotWrites[b].elemHi)
                ++e;
            Group g{slotWrites.subspan(b, e - b), {}};
            for (const WriteExtent& w : g.writes)
                g.has[static_cast<std::size_t>(w.writer)] = true;
            const std::uint64_t elemLo = g.writes.front().elemLo;
            std::erase_if(open, [&](const Group& h) { return h.writes.front().elemHi <= elemLo; });
            for (const Group& h : open) {
                bool may = false;
                for (std::size_t x = 0; x < kWriters; ++x)
                    for (std::size_t y = 0; y < kWriters; ++y)
                        may = may || (h.has[x] && g.has[y] &&
                                      clash(static_cast<Writer>(x), static_cast<Writer>(y), kind));
                if (may) sweepBits(h.writes, g.writes, kind, found);
            }
            sweepBits(g.writes, {}, kind, found);
            open.push_back(g);
            b = e;
        }
    }
};

}  // namespace

namespace {
// Resolve only a single statically addressed bit. Keep the rewritten
// driver slot, including its private array ordinal on a resolved net.
std::optional<SlotRange> udpTarget(const Design& d, const Instr& in) {
    const auto& ops = in.operands;
    const auto& target = ops.front();
    if (target.kind != Operand::Kind::Slot || target.id >= d.slots.size()) return {};
    const auto& out = d.slot(target.asSlot());
    if (!isIntegral(out.type) || !isFourState(out.type)) return {};
    SlotRange range{target.asSlot(), target.firstElem, target.numElems, target.lsb, target.width};
    if (in.op == Op::StoreElem || in.op == Op::StoreBits) {
        const bool bits = in.op == Op::StoreBits;
        if (ops.size() != 2 + out.dims.size() + unsigned(bits)) return {};
        const auto selection = std::span(ops).subspan(1, ops.size() - 2);
        for (const auto& index : selection)
            if (index.kind != Operand::Kind::Const || index.id >= d.constants.size() ||
                d.constants[index.id].type.width == 0)
                return {};
        if (!out.dims.empty()) {
            const auto element = constantElement(d, out.dims, selection.first(out.dims.size()));
            if (!element) return {};
            range.firstElem = *element;
            range.numElems = 1;
        }
        if (bits) {
            const auto pos = constantIndex(d.constant(selection.back().asConst()));
            if (!pos || *pos < 0 || *pos >= out.type.width ||
                (target.width && (*pos < target.lsb || static_cast<std::uint64_t>(*pos) >=
                                                           range.endBit(out.type.width))))
                return {};
            range.lsb = static_cast<std::uint32_t>(*pos);
            range.width = 1;
        }
    } else if (ops.size() != (in.op == Op::Store ? 2U : 5U))
        return {};
    if (!validSlotRange(d, range) || (range.width ? range.width : out.type.width) != 1 ||
        (!out.dims.empty() && range.numElems != 1))
        return {};
    return range;
}
// The rows of the object model of VPI (SIR_SPEC.md, "Object model rows"): every
// reference is to a row or a constant there is, and climbing from a row to its
// scope or to the row it reads always ends.
void verifyObjectModel(const Design& design, std::vector<VerifyError>& errors) {
    const auto& rows = design.objectModel;
    const auto fail = [&](std::size_t row, const char* what) {
        errors.push_back({"object model row " + std::to_string(row), what, rows[row].location});
    };
    if (!rows.empty() && !design.foreignReflection) fail(0, "an object model without reflection");
    const auto known = [&](std::uint32_t row) { return row == UINT32_MAX || row < rows.size(); };
    std::set<std::uint32_t> sites;
    bool whole = true;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        if (row.type <= 0) fail(i, "the type is no type of VPI");
        if (!known(row.scope) || !known(row.reads)) {
            fail(i, "a row out of range");
            whole = false;
        }
        if (row.value != kNone && row.value.index() >= design.constants.size())
            fail(i, "a constant out of range");
        if (row.evaluator == kNone) {
            if (row.temporary != kNone) fail(i, "a value without an evaluator");
        } else if (row.evaluator.index() >= design.subroutines.size()) {
            fail(i, "an evaluator out of range");
        } else {
            const auto& body = design.subroutine(row.evaluator);
            const auto valued = [](Type type) {
                return isIntegral(type) || type.kind == TypeKind::Real ||
                       type.kind == TypeKind::ShortReal || type.kind == TypeKind::String;
            };
            if (body.kind != SubroutineKind::Function || !body.automatic || !body.params.empty() ||
                body.classOwner != kNone || !valued(body.returnType))
                fail(i, "an evaluator that is no function of a value without arguments");
            // Every call defines the temporaries of the entry block.
            if (row.temporary != kNone &&
                (row.effects || body.blocks.empty() ||
                 std::ranges::none_of(body.blocks.front().instrs, [&](const Instr& in) {
                     return in.result == row.temporary && valued(in.type);
                 })))
                fail(i, "a value that its evaluator does not have after each call");
        }
        if (row.delays.size() > 3) fail(i, "more than three delays");
        const auto* point =
            row.point < design.codePoints.size() ? &design.codePoints[row.point] : nullptr;
        if (row.point != UINT32_MAX &&
            (!row.coverable || point == nullptr || (point->kind != "line" && point->kind != "fsm")))
            fail(i, "a code point that does not count this row");
        // The six of an assertion are together (ASSERTION_COVERAGE_SPEC).
        if (row.outcomes != UINT32_MAX &&
            (row.outcomes >= design.codePoints.size() ||
             design.codePoints[row.outcomes].kind != "assertion" ||
             design.codePoints[row.outcomes].arm != kAssertionArms.front()))
            fail(i, "no six code points of an assertion");
        if (row.site != UINT32_MAX && !sites.insert(row.site).second)
            fail(i, "a second row for one call");
        for (const auto process : row.overrides)
            if (process.index() >= design.processes.size() ||
                design.process(process).kind != ProcessKind::Override)
                fail(i, "a statement in effect without an override process");
        for (const auto& link : row.links) {
            if (link.relation < 0 || link.rows.empty()) fail(i, "an empty relation");
            if (link.copies != 0 && (link.rows.size() != 1 || link.copies > INT32_MAX))
                fail(i, "copies need one row");
            if (!std::ranges::all_of(link.rows, [&](auto target) { return target < rows.size(); }))
                fail(i, "a related row out of range");
        }
        for (const auto& assertion : row.asserts) {
            if (assertion.site >= design.assertionSites.size())
                fail(i, "an assertion site out of range");
            if (!std::ranges::all_of(assertion.predicates, known))
                fail(i, "the row of a predicate out of range");
        }
    }
    const auto exists = [&](const ModelPlace& place) {
        const auto* blocks =
            place.body.kind == Owner::Kind::Process && place.body.id < design.processes.size()
                ? &design.process(place.body.asProcess()).blocks
            : place.body.kind == Owner::Kind::Subroutine &&
                    place.body.id < design.subroutines.size()
                ? &design.subroutine(place.body.asSubroutine()).blocks
                : nullptr;
        return blocks != nullptr && place.block.index() < blocks->size() &&
               place.instr < (*blocks)[place.block.index()].instrs.size();
    };
    const auto starts = [&](const ModelPlace& place) {
        return place.instr == ModelPlace::kStart
                   ? place.body.kind == Owner::Kind::Process &&
                         place.body.id < design.processes.size() && place.block == kEntryBlock
                   : exists(place);
    };
    const auto held = [&](const ModelHome& home) {
        const auto* frame =
            home.body.kind == Owner::Kind::Process && home.body.id < design.processes.size()
                ? &design.process(home.body.asProcess()).frame
            : home.body.kind == Owner::Kind::Subroutine && home.body.id < design.subroutines.size()
                ? &design.subroutine(home.body.asSubroutine()).frame
                : nullptr;
        return frame != nullptr && home.variable.index() < frame->size();
    };
    for (std::size_t i = 0; i < design.modelExecutions.size(); ++i) {
        const auto& execution = design.modelExecutions[i];
        if (execution.row >= rows.size() ||
            (i != 0 && design.modelExecutions[i - 1].row >= execution.row)) {
            errors.push_back(
                {"object model", "the executions are not in the order of the rows", {}});
            break;
        }
        const auto all = [&](const auto& places) { return std::ranges::all_of(places, exists); };
        if (!std::ranges::all_of(execution.places, starts) || !all(execution.ends) ||
            !all(execution.resumes) || !all(execution.begins) || !all(execution.calls))
            fail(execution.row, "a statement at an instruction that does not exist");
        if (!std::ranges::all_of(execution.homes, held))
            fail(execution.row, "a variable that no frame has");
    }
    for (std::size_t i = 0; i < design.modelClasses.size(); ++i) {
        const auto& one = design.modelClasses[i];
        if (one.type.index() >= design.classes.size() || one.row >= rows.size() ||
            (i != 0 && design.modelClasses[i - 1].type.index() >= one.type.index())) {
            errors.push_back({"object model", "the classes are not in their order", {}});
            break;
        }
        const auto& type = design.classes[one.type.index()];
        const auto set = type.constraints;
        const auto blocks = set != kNone && set.index() < design.constraintSets.size()
                                ? design.constraintSets[set.index()].blocks.size()
                                : 0;
        const auto held = [&](const auto& members, std::size_t count) {
            return std::ranges::all_of(members, [&](const ModelMember& member) {
                return member.row < rows.size() && member.index < count;
            });
        };
        if (!held(one.fields, type.fields.size()) || !held(one.constraints, blocks))
            fail(one.row, "a member that the class does not have");
    }
    if (!whole) return;
    for (const auto next : {&ModelObject::scope, &ModelObject::reads}) {
        // 0: not seen, 1: on the way up from the row at hand, 2: ends.
        std::vector<std::uint8_t> state(rows.size());
        std::vector<std::uint32_t> way;
        for (std::uint32_t i = 0; i < rows.size(); ++i) {
            way.clear();
            auto at = i;
            for (; at != UINT32_MAX && state[at] == 0; at = rows[at].*next) {
                state[at] = 1;
                way.push_back(at);
            }
            if (at != UINT32_MAX && state[at] == 1) {
                fail(i, "a row that is above itself");
                return;
            }
            for (const auto row : way)
                state[row] = 2;
        }
    }
}
}  // namespace

std::optional<UdpDrive> sequentialUdpDrive(const Design& d, ProcessId id, SlotId state) {
    if (id.index() >= d.processes.size() || state.index() >= d.slots.size()) return std::nullopt;
    const auto& process = d.process(id);
    const auto& storage = d.slot(state);
    if (process.kind != ProcessKind::Cont || storage.instance != process.instance ||
        storage.kind != SlotKind::Var || storage.type != u4(1) || !storage.dims.empty() ||
        storage.driverOf != kNone || storage.viewOf != kNone || storage.subroutine != kNone)
        return std::nullopt;

    // A sequential primitive stores one transition both into its state and
    // into its output. The initial drive (if any) consumes a load instead.
    std::optional<UdpDrive> drive;
    bool stored = false;
    TempId transition = kNone, output = kNone;
    for (std::size_t b = 0; b < process.blocks.size(); ++b) {
        const auto& body = process.blocks[b].instrs;
        for (std::size_t i = 0; i < body.size(); ++i) {
            const auto& in = body[i];
            const auto& ops = in.operands;
            if (in.op == Op::UdpSeq) {
                if (transition != kNone || in.result == kNone || ops.size() < 2 ||
                    ops[1].kind != Operand::Kind::Temp)
                    return std::nullopt;
                const auto load = std::ranges::find(body, ops[1].asTemp(), &Instr::result);
                if (load == body.end() || load->op != Op::Load || load->operands.size() != 1 ||
                    load->operands[0].kind != Operand::Kind::Slot ||
                    load->operands[0].asSlot() != state)
                    return std::nullopt;
                transition = output = in.result;
                continue;
            }
            if (transition == kNone) continue;
            // A signed scalar port changes signedness without changing the bit.
            if ((in.op == Op::Zext || in.op == Op::Sext) && in.type.width == 1 && ops.size() == 1 &&
                ops[0].kind == Operand::Kind::Temp && ops[0].asTemp() == transition) {
                output = in.result;
                continue;
            }
            if (ops.size() < 2 || (in.op != Op::Store && in.op != Op::DriveDelay &&
                                   in.op != Op::StoreElem && in.op != Op::StoreBits))
                continue;
            const auto& value = in.op == Op::DriveDelay ? ops[1] : ops.back();
            if (value.kind != Operand::Kind::Temp) continue;
            if (ops.front().kind == Operand::Kind::Slot && ops.front().asSlot() == state) {
                if (stored || in.op != Op::Store || value.asTemp() != transition) return {};
                stored = true;
            } else if (value.asTemp() == output) {
                auto target = udpTarget(d, in);
                if (drive || !target) return {};
                drive = UdpDrive{*target, b, i};
            }
        }
    }
    return stored ? drive : std::nullopt;
}

std::vector<VerifyError> verify(const Design& design) {
    auto errors = Verifier(design).run();
    auto constraints = verifyConstraints(design);
    errors.insert(errors.end(), std::make_move_iterator(constraints.begin()),
                  std::make_move_iterator(constraints.end()));
    auto activation = verifyActivationScopes(design);
    errors.insert(errors.end(), std::make_move_iterator(activation.begin()),
                  std::make_move_iterator(activation.end()));
    // A generate block belongs to its enclosing elaborated instance. Package
    // and compilation-unit scopes already have their own instance rows.
    std::optional<std::map<std::string_view, std::string_view>> generateParents;
    const auto ownsScope = [&](const Subroutine& sub) {
        if (sub.instance.index() >= design.instances.size()) return false;
        const auto& instance = design.instances[sub.instance.index()].scopeName;
        std::string_view scope = sub.dpiScope;
        if (scope == instance) return true;
        if (!generateParents) {
            generateParents.emplace();
            for (const auto& object : design.foreignObjects)
                if (object.scopeKind == ForeignScopeKind::Generate)
                    generateParents->emplace(object.name, object.scope);
        }
        while (scope != instance) {
            const auto it = generateParents->find(scope);
            if (it == generateParents->end() || it->second.size() >= scope.size()) return false;
            scope = it->second;
        }
        return true;
    };
    std::map<std::string_view, DpiSignature> exportSignatures;
    std::set<std::pair<std::string_view, std::string_view>> exportScopes;
    for (const auto& sub : design.subroutines) {
        if (sub.dpiExport.empty() && sub.dpiScope.empty() && sub.dpiSignature.empty()) continue;
        if (!validDpiExport(design, sub) || !ownsScope(sub) ||
            !exportScopes.emplace(sub.dpiScope, sub.dpiExport).second) {
            errors.push_back({"DPI exports", "invalid or conflicting scoped DPI export"});
            continue;
        }
        DpiSignature signature{sub.dpiSignature, {}, {}, {}};
        std::size_t next = 0;
        const auto formals = dpiFormals(sub.dpiSignature);
        if (!formals) continue;  // refused by validDpiExport
        for (const auto& formal : *formals)
            for (const auto& leaf : dpiLeaves(formal.type)) {
                const auto& param = sub.params[next++];
                signature.add(formal, leaf, param.type,
                              param.frameVar != kNone ? sub.frame[param.frameVar.index()].dims
                                                      : design.slot(param.slot).dims,
                              0);
            }
        const auto [it, inserted] =
            exportSignatures.try_emplace(sub.dpiExport, std::move(signature));
        if (!inserted && it->second != signature)
            errors.push_back({"DPI exports", "invalid or conflicting scoped DPI export"});
    }
    verifyObjectModel(design, errors);
    std::map<std::string, std::string> generateArrays;
    std::set<std::pair<std::string, std::int32_t>> generateIndices;
    for (const auto& object : design.foreignObjects)
        if (object.scopeKind == ForeignScopeKind::GenerateArray)
            generateArrays.emplace(object.name, object.scope);
    // The containers around a structure are around each of its members, with
    // the same dimensions around them, the same kinds and the same indices
    // (4.2), and its slot is that of its last member with a value.
    const auto containerAt = [&](const ForeignObject& row, std::uint32_t level) {
        const TypeEntry* entry = nullptr;
        if (row.slot == kNone || row.slot.index() >= design.slots.size()) return entry;
        const auto& slot = design.slot(row.slot);
        if (slot.kind != SlotKind::Var) return entry;
        auto type = slot.type;
        for (std::uint32_t i = 0; i <= level; ++i) {
            if (!isContainer(type) || type.detail.index() >= design.types.size())
                return static_cast<const TypeEntry*>(nullptr);
            entry = &design.types[type.detail.index()];
            type = entry->value;
        }
        return entry;
    };
    const auto inContainers = [&](const ForeignObject& row) {
        for (std::uint32_t level = 0; level < row.containers; ++level) {
            const auto* whole = containerAt(row, level);
            if (!whole || design.slot(row.slot).dims != row.dims) return false;
            for (const auto member : row.members) {
                if (member >= design.foreignObjects.size()) continue;
                const auto& part = design.foreignObjects[member];
                const auto* held = containerAt(part, level);
                if (!held || design.slot(part.slot).dims != row.dims || held->kind != whole->kind ||
                    held->keyParts != whole->keyParts ||
                    (!part.members.empty() && part.containers < row.containers))
                    return false;
            }
        }
        const auto last =
            std::ranges::find_if(row.members.rbegin(), row.members.rend(), [&](auto member) {
                return member < design.foreignObjects.size();
            });
        return row.containers == 0 || last == row.members.rend() ||
               design.foreignObjects[*last].slot == row.slot;
    };
    std::set<std::string> foreignNames;
    std::set<std::uint32_t> foreignMembers;
    for (const auto& object : design.foreignObjects) {
        if (!object.generateArray.empty()) {
            const auto owner = generateArrays.find(object.generateArray);
            if (object.scopeKind != ForeignScopeKind::Generate || owner == generateArrays.end() ||
                owner->second != object.scope ||
                !generateIndices.emplace(object.generateArray, object.generateIndex).second)
                errors.push_back({"foreign objects", "invalid generate array member"});
        } else if (object.generateIndex != 0)
            errors.push_back({"foreign objects", "generate index without an array"});
        if (const auto& udp = object.udp) {
            const auto drive = sequentialUdpDrive(design, udp->process, udp->state);
            if (!drive || drive->target != udp->driver ||
                design.process(udp->process).name != object.name || object.automatic ||
                object.variable != ForeignVariableKind::None || object.netWritable ||
                object.integer)
                errors.push_back({"foreign objects", "invalid sequential UDP state or driver"});
        }
        const bool automaticDeclaration = object.automatic && object.slot == kNone &&
                                          !isInterconnect(object) &&
                                          object.variable != ForeignVariableKind::None;
        if (automaticDeclaration &&
            (object.left < INT32_MIN || object.left > INT32_MAX || object.right < INT32_MIN ||
             object.right > INT32_MAX || std::abs(object.left - object.right) >= INT32_MAX ||
             (object.scalar && object.left != object.right) ||
             object.variable > ForeignVariableKind::PackedArray))
            errors.push_back({"foreign objects", "invalid automatic declaration"});
        const bool interconnect = isInterconnect(object);
        const auto width = interconnect ? checkPlaces(design, object, errors) : 0;
        const bool structure = !object.members.empty();
        if (structure) {
            // A member's row follows, belongs to no other structure, and has
            // the dimensions around it before its own.
            const auto row = static_cast<std::size_t>(&object - design.foreignObjects.data());
            for (const auto member : object.members) {
                if (member == UINT32_MAX) continue;
                if (member <= row || member >= design.foreignObjects.size() ||
                    !foreignMembers.insert(member).second) {
                    errors.push_back({"foreign objects", "invalid member of a structure"});
                    continue;
                }
                const auto& part = design.foreignObjects[member];
                const auto& dims = part.slot != kNone && part.slot.index() < design.slots.size()
                                       ? design.slot(part.slot).dims
                                       : part.dims;
                if (part.scope != object.scope || dims.size() < object.dims.size() ||
                    !std::equal(object.dims.begin(), object.dims.end(), dims.begin()))
                    errors.push_back({"foreign objects", "a member is not of its structure"});
            }
            if (object.variable != ForeignVariableKind::Struct &&
                object.variable != ForeignVariableKind::Union)
                errors.push_back({"foreign objects", "only a structure or a union has members"});
            if (!inContainers(object))
                errors.push_back({"foreign objects", "a structure is not in its containers"});
        } else if ((!object.dims.empty() && !interconnect) || object.containers != 0)
            errors.push_back({"foreign objects", "dimensions without a structure"});
        if (!object.places.empty() && !interconnect)
            errors.push_back({"foreign objects", "places of bits without an interconnect net"});
        if (!object.packedRanges.empty()) {
            Type type{};
            if (object.slot != kNone && object.slot.index() < design.slots.size())
                type = design.slot(object.slot).type;
            if ((type.kind == TypeKind::DynArray || type.kind == TypeKind::Queue) &&
                type.detail.index() < design.types.size())
                type = design.types[type.detail.index()].value;
            std::uint64_t remaining = interconnect ? width : isIntegral(type) ? type.width : 0;
            for (const auto& dim : object.packedRanges) {
                if (dim.left < INT32_MIN || dim.left > INT32_MAX || dim.right < INT32_MIN ||
                    dim.right > INT32_MAX) {
                    remaining = 0;
                    break;
                }
                const auto span = static_cast<std::uint64_t>(std::abs(dim.left - dim.right)) + 1;
                remaining = remaining % span ? 0 : remaining / span;
            }
            if (remaining != 1) errors.push_back({"foreign objects", "invalid packed dimensions"});
        }
        std::set<std::string> attributeNames;
        for (const auto& attribute : object.attributes) {
            if (attribute.name.empty() || !attributeNames.emplace(attribute.name).second ||
                attribute.value.index() >= design.constants.size() ||
                (object.slot == kNone && !interconnect)) {
                errors.push_back({"foreign objects", "invalid declaration attribute"});
                continue;
            }
            const auto type = design.constant(attribute.value).type;
            if (!isIntegral(type) && type.kind != TypeKind::Real)
                errors.push_back({"foreign objects", "invalid attribute constant type"});
        }
        for (std::size_t p = 0; p < object.ports.size(); ++p) {
            const auto& port = object.ports[p];
            if (!isInstance(object.scopeKind) || port.direction > Direction::Inout ||
                port.width > INT32_MAX || port.index > INT32_MAX ||
                (p && object.ports[p - 1].index >= port.index))
                errors.push_back({"foreign objects", "invalid reflected port"});
        }
        if ((object.cell && !isInstance(object.scopeKind)) ||
            (object.expanded &&
             (object.slot == kNone || object.slot.index() >= design.slots.size() ||
              design.slot(object.slot).kind == SlotKind::Var)))
            errors.push_back({"foreign objects", "invalid instance or net property"});
        if (object.throughPort &&
            (object.slot == kNone ? object.members.empty()
                                  : object.slot.index() >= design.slots.size() ||
                                        design.slot(object.slot).kind == SlotKind::Var))
            errors.push_back({"foreign objects", "only a net takes its value through a port"});
        if (object.virtualMethod && object.scopeKind != ForeignScopeKind::Task &&
            object.scopeKind != ForeignScopeKind::Function)
            errors.push_back({"foreign objects", "invalid virtual method"});
        if (object.name.empty() ? object.scopeKind != ForeignScopeKind::Assertion
                                : !foreignNames.insert(object.name).second)
            errors.push_back({"foreign objects", "empty or duplicate reflected name"});
        if (object.slot != kNone && object.slot.index() >= design.slots.size())
            errors.push_back({"foreign objects", "reflected slot is out of range"});
        if (static_cast<unsigned>(object.scopeKind) >
                static_cast<unsigned>(ForeignScopeKind::Program) ||
            (int(object.slot != kNone && object.containers == 0) +
                 int(object.scopeKind != ForeignScopeKind::None) + int(object.parameter != kNone) +
                 int(automaticDeclaration) + int(object.udp.has_value()) + int(structure) +
                 int(interconnect) !=
             1))
            errors.push_back({"foreign objects", "reflected scope kind does not match storage"});
        const Constant* parameter = nullptr;
        if (object.parameter != kNone) {
            if (object.parameter.index() >= design.constants.size())
                errors.push_back({"foreign objects", "parameter constant is out of range"});
            else {
                parameter = &design.constant(object.parameter);
                const auto type = parameter->type;
                if (!isIntegral(type) && type.kind != TypeKind::Real &&
                    type.kind != TypeKind::ShortReal && type.kind != TypeKind::String)
                    errors.push_back({"foreign objects", "unsupported parameter type"});
                if (parameter->bytes.size() > std::uint32_t(INT32_MAX) / 8U)
                    errors.push_back(
                        {"foreign objects", "parameter string exceeds VPI size range"});
            }
        } else if (object.localParameter && object.scopeKind != ForeignScopeKind::ClassParameter)
            errors.push_back({"foreign objects", "local parameter flag requires a parameter"});
        if (object.slot != kNone && object.slot.index() < design.slots.size() &&
            !isIntegral(design.slot(object.slot).type) &&
            design.slot(object.slot).type.kind != TypeKind::Real &&
            design.slot(object.slot).type.kind != TypeKind::ShortReal &&
            design.slot(object.slot).type.kind != TypeKind::Class &&
            design.slot(object.slot).type.kind != TypeKind::Event &&
            design.slot(object.slot).type.kind != TypeKind::VirtualInterface &&
            design.slot(object.slot).type.kind != TypeKind::Chandle &&
            design.slot(object.slot).type.kind != TypeKind::String &&
            !isContainer(design.slot(object.slot).type))
            errors.push_back({"foreign objects", "unsupported storage for reflected value"});
        if (object.netWritable && !isNetWriteSlot(design, object.slot))
            errors.push_back({"foreign objects",
                              "net-write capability needs a whole public net, registered or held"});
        const Type* valueType = parameter ? &parameter->type : nullptr;
        if (object.slot != kNone && object.slot.index() < design.slots.size())
            valueType = &design.slot(object.slot).type;
        if (object.scalar && !automaticDeclaration && !interconnect &&
            (object.integer || !valueType || !isIntegral(*valueType) || valueType->width != 1))
            errors.push_back(
                {"foreign objects", "reflected scalar requires one-bit integral storage"});
        if (!automaticDeclaration && !structure && !interconnect &&
            object.variable != ForeignVariableKind::None &&
            (!valueType || object.slot == kNone ||
             !variableFits(object.variable, *valueType, object.integer)))
            errors.push_back({"foreign objects", "declared variable type does not fit storage"});
        if (object.scale.unit < kMinTimeExponent || object.scale.unit > kMaxTimeExponent ||
            object.scale.precision < kMinTimeExponent || object.scale.precision > object.scale.unit)
            errors.push_back({"foreign objects", "invalid reflected time scale"});
        if (object.location.line != 0 && object.location.file >= design.sources.size())
            errors.push_back({"foreign objects", "invalid reflected source location"});
    }
    std::set<std::uint32_t> callSites;
    std::map<std::uint32_t, std::size_t> callArguments;
    const auto foreignCalls = [&](const auto& bodies) {
        for (const auto& body : bodies)
            for (const auto& block : body.blocks)
                for (const auto& in : block.instrs) {
                    if (in.op != Op::Syscall || in.operands.size() < 7 ||
                        in.operands[0].text != "$vpi.call")
                        continue;
                    const auto& site = in.operands[3];
                    if (site.kind != Operand::Kind::Const || site.id >= design.constants.size())
                        continue;
                    const auto& constant = design.constants[site.id];
                    if (constant.aWords.empty() || constant.aWords[0] > UINT32_MAX) continue;
                    if (!callSites.insert(static_cast<std::uint32_t>(constant.aWords[0])).second)
                        errors.push_back({"foreign calls", "duplicate VPI call site identifier"});
                    callArguments.emplace(static_cast<std::uint32_t>(constant.aWords[0]),
                                          (in.operands.size() - 7) / 5);
                }
    };
    foreignCalls(design.processes);
    foreignCalls(design.subroutines);
    std::set<std::pair<std::uint32_t, std::uint32_t>> argumentDeclarations;
    for (const auto& declaration : design.foreignArguments) {
        const auto found = callArguments.find(declaration.site);
        if (found == callArguments.end() || declaration.argument >= found->second ||
            !argumentDeclarations.emplace(declaration.site, declaration.argument).second)
            errors.push_back(
                {"foreign calls", "missing or duplicate VPI argument declaration target"});
    }
    if (!callSites.empty() && *callSites.rbegin() != callSites.size() - 1)
        errors.push_back({"foreign calls", "VPI call site identifiers must be contiguous"});
    return errors;
}

}  // namespace kirimasim::sir
