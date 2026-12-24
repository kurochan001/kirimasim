// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "schematic.h"

#include <algorithm>
#include <functional>
#include <map>
#include <ranges>
#include <set>
#include <tuple>

#include "flow.h"

namespace kirimasim::introspect {
namespace {
using sir::SlotRange;

/// Whether `path` lies below `scope`, and what follows it there. An element
/// of an array is below the array.
std::optional<std::string_view> below(std::string_view path, std::string_view scope) {
    if (path.size() <= scope.size() || !path.starts_with(scope)) return std::nullopt;
    const auto rest = path.substr(scope.size());
    if (rest.front() == '.') return rest.substr(1);
    if (rest.front() == '[') return rest;
    return std::nullopt;
}

/// Bits of a constant as a literal of `width` bits, or as wide as they are.
std::string literal(const sir::Constant& c, const FlowOutput::Constant& part, std::uint32_t width) {
    if (!sir::isIntegral(c.type)) return {};
    const auto size = part.width ? part.width : c.type.width - part.lsb;
    const auto bit = [&](const std::vector<std::uint64_t>& words, std::uint32_t i) {
        if (i >= size) return false;
        i += part.lsb;
        return i / 64 < words.size() && (words[i / 64] >> (i % 64) & 1);
    };
    std::string digits;
    bool known = true;
    for (std::uint32_t i = 0; i < width; ++i)
        known &= !bit(c.bWords, i);
    if (known) {
        for (std::uint32_t low = 0; low < width; low += 4) {
            unsigned digit = 0;
            for (std::uint32_t i = 0; i < 4 && low + i < width; ++i)
                digit |= static_cast<unsigned>(bit(c.aWords, low + i)) << i;
            digits += "0123456789abcdef"[digit];
        }
        while (digits.size() > 1 && digits.back() == '0')
            digits.pop_back();
    } else {
        for (std::uint32_t i = 0; i < width; ++i)
            digits += "01zx"[2 * bit(c.bWords, i) + bit(c.aWords, i)];
    }
    std::ranges::reverse(digits);
    return std::to_string(width) + (known ? "'h" : "'b") + digits;
}

/// The part of a slot that two ranges share. They overlap.
SlotRange common(const SlotRange& a, const SlotRange& b) {
    auto result = b;
    if (result.numElems == 0) {
        result.firstElem = a.firstElem;
        result.numElems = a.numElems;
    } else if (a.numElems) {
        const auto end = std::min(a.firstElem + a.numElems, b.firstElem + b.numElems);
        result.firstElem = std::max(a.firstElem, b.firstElem);
        result.numElems = end - result.firstElem;
    }
    if (result.width == 0) {
        result.lsb = a.lsb;
        result.width = a.width;
    } else if (a.width) {
        const auto end = std::min(a.lsb + a.width, b.lsb + b.width);
        result.lsb = std::max(a.lsb, b.lsb);
        result.width = end - result.lsb;
    }
    return result;
}

/// The design with each view of a net replaced by the net.
sir::Design withoutViews(sir::Design design) {
    const auto resolve = [&](sir::SlotId& slot) {
        if (slot == sir::kNone) return;
        if (const auto net = design.slots[slot.index()].viewOf; net != sir::kNone) slot = net;
    };
    const auto resolveAll = [&](std::vector<sir::BasicBlock>& blocks) {
        for (auto& block : blocks)
            for (auto& instr : block.instrs)
                for (auto& o : instr.operands)
                    if (o.kind == sir::Operand::Kind::Slot) {
                        auto slot = o.asSlot();
                        resolve(slot);
                        o.id = slot.index();
                    }
    };
    for (auto& process : design.processes) {
        for (auto& trigger : process.triggers)
            resolve(trigger.range.slot);
        for (auto& range : process.writes)
            resolve(range.slot);
        resolveAll(process.blocks);
    }
    for (auto& routine : design.subroutines)
        resolveAll(routine.blocks);
    for (auto& name : design.names)
        resolve(name.slot);
    return design;
}

using RangeKey =
    std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>;
RangeKey keyOf(const SlotRange& r) {
    return {r.slot.index(), r.firstElem, r.numElems, r.lsb, r.width};
}

/// Items kept by the part of a slot that each belongs to.
template <class T> class ByRange {
public:
    using Entry = std::pair<SlotRange, T>;
    using Entries = std::vector<Entry>;

    void add(const SlotRange& range, T item) {
        rows_[range.slot].entries.emplace_back(range, std::move(item));
    }
    const auto& rows() const { return rows_; }
    Entries& of(sir::SlotId slot) { return rows_[slot].entries; }

    /// Prepares `meeting`, for which nothing can be added any more.
    void sort() {
        for (auto& [slot, row] : rows_) {
            for (std::uint32_t i = 0; i < row.entries.size(); ++i) {
                const auto& range = row.entries[i].first;
                if (range.numElems)
                    row.elements.add(range.firstElem, range.numElems, i);
                else if (range.width)
                    row.bits.add(range.lsb, range.width, i);
                else
                    row.whole.push_back(i);
            }
            std::ranges::sort(row.elements.starts);
            std::ranges::sort(row.bits.starts);
        }
    }
    /// The entries that share a bit with `range`, in the order of `add`.
    std::vector<const Entry*> meeting(const SlotRange& range) const {
        std::vector<const Entry*> result;
        const auto at = rows_.find(range.slot);
        if (at == rows_.end()) return result;
        const auto& row = at->second;
        auto found = row.whole;
        row.elements.near(range.firstElem, range.numElems, found);
        row.bits.near(range.lsb, range.width, found);
        std::ranges::sort(found);
        for (const auto i : found)
            if (overlap(row.entries[i].first, range)) result.push_back(&row.entries[i]);
        return result;
    }

private:
    /// Entries by their first element or bit.
    struct Places {
        std::vector<std::pair<std::uint32_t, std::uint32_t>> starts;
        std::uint32_t longest = 0;

        void add(std::uint32_t first, std::uint32_t count, std::uint32_t entry) {
            starts.emplace_back(first, entry);
            longest = std::max(longest, count);
        }
        /// Adds what can meet `count` places from `first`. Zero stands for all.
        void near(std::uint32_t first, std::uint32_t count, std::vector<std::uint32_t>& to) const {
            auto at = starts.begin();
            if (count && first > longest)
                at = std::ranges::lower_bound(starts, std::pair{first - longest, 0U});
            for (; at != starts.end() && (!count || at->first < std::uint64_t{first} + count); ++at)
                to.push_back(at->second);
        }
    };
    struct Row {
        Entries entries;
        Places elements, bits;
        std::vector<std::uint32_t> whole;
    };
    std::map<sir::SlotId, Row> rows_;
};

/// The nets behind the slots. A net with strengths or delays can have several:
/// one for each driver, one before its delay, and one on each side of a port,
/// which SIR joins bit by bit.
class Nets {
public:
    /// The same bits of two nets on the two sides of a port.
    struct Link {
        SlotRange a, b;
    };

    Nets(const sir::Design& sir, const std::vector<bool>& named) : sir_(sir) {
        for (std::uint32_t i = 0; i < sir.slots.size(); ++i)
            net_.emplace_back(i);
        std::vector<Link> bits;
        for (std::uint32_t i = 0; i < sir.processes.size(); ++i) {
            const auto pairs = relayed(sir.processes[i]);
            for (const auto& pair : pairs) {
                const auto a = of(pair.a.slot), b = of(pair.b.slot);
                if (a == b) continue;
                if (!named[a.index()])
                    net_[a.index()] = b;
                else if (!named[b.index()])
                    net_[b.index()] = a;
                else
                    bits.push_back(pair);
            }
            if (!pairs.empty()) relays_.insert(i);
        }
        for (const auto& edge : sir.strengthEdges)
            if (edge.kind == sir::StrengthEdgeKind::Identity)
                bits.push_back({bitOf(sir.strengthNodes.at(edge.first).target),
                                bitOf(sir.strengthNodes.at(edge.second).target)});
        for (const auto& load : sir.loadPoints) {
            // The port around it on the same net, or the net itself.
            const auto& from = load.parent == sir::kNoLoadPoint
                                   ? sir.interconnectNets.at(load.net).bit
                                   : sir.loadPoints.at(load.parent).load;
            bits.push_back({bitOf(load.load), bitOf(from)});
        }
        join(std::move(bits));
    }

    sir::SlotId of(sir::SlotId slot) const {
        while (net_[slot.index()] != slot)
            slot = net_[slot.index()];
        return slot;
    }
    /// A range of a slot as one of its net.
    SlotRange of(SlotRange range) const {
        range.slot = of(range.slot);
        if (const auto driven = sir_.slot(range.slot).driverOf; driven != sir::kNone) {
            // Only the driver of a whole array can have a shape of its own.
            if (!sir_.slot(range.slot).driverElements.empty()) range = {};
            range.slot = driven;
            return of(range);
        }
        return range;
    }
    /// Whether a process only passes a net on.
    bool relay(std::uint32_t process) const { return relays_.contains(process); }
    /// The links of a slot. It is the first of each pair.
    const std::vector<Link>& links(sir::SlotId slot) const {
        static const std::vector<Link> none;
        const auto at = links_.find(slot);
        return at == links_.end() ? none : at->second;
    }
    bool linked() const { return !links_.empty(); }

private:
    /// One bit of a net as the range that a read of it would have.
    SlotRange bitOf(const SlotRange& target) const {
        const bool array = !sir_.slot(target.slot).dims.empty();
        return of(
            SlotRange{target.slot, array ? target.firstElem : 0, array ? 1U : 0U, target.lsb, 1});
    }
    std::uint64_t bitsOf(sir::SlotId slot) const {
        std::uint64_t result = sir_.slot(slot).type.width;
        for (const auto& dim : sir_.slot(slot).dims)
            result *= std::abs(dim.right - dim.left) + 1;
        return result;
    }
    /// Makes one net of two slots that share every bit, as SIR does for a port
    /// without strengths and delays, and links of the rest.
    void join(std::vector<Link> bits) {
        std::map<std::pair<sir::SlotId, sir::SlotId>, std::vector<Link>> pairs;
        for (auto& [a, b] : bits) {
            if (a.slot == b.slot || a.width != 1 || b.width != 1) continue;
            if (b.slot < a.slot) std::swap(a, b);
            pairs[{a.slot, b.slot}].push_back({a, b});
        }
        for (auto& [slots, both] : pairs) {
            std::ranges::sort(
                both, {}, [](const Link& link) { return std::pair{keyOf(link.a), keyOf(link.b)}; });
            const auto again = std::ranges::unique(
                both, [](const Link& x, const Link& y) { return x.a == y.a && x.b == y.b; });
            both.erase(again.begin(), again.end());
            const bool same = std::ranges::all_of(both, [](const Link& link) {
                return link.a.firstElem == link.b.firstElem && link.a.lsb == link.b.lsb;
            });
            const auto [a, b] = slots;
            if (!same || both.size() != bitsOf(a) || both.size() != bitsOf(b)) continue;
            if (const auto one = of(a), other = of(b); one != other) net_[other.index()] = one;
            both.clear();
        }
        for (const auto& [slots, both] : pairs) {
            std::vector<Link> parts;
            for (const auto& [a, b] : both) {
                const auto follows = [](const SlotRange& last, const SlotRange& bit) {
                    return last.firstElem == bit.firstElem && last.lsb + last.width == bit.lsb;
                };
                if (!parts.empty() && follows(parts.back().a, a) && follows(parts.back().b, b)) {
                    ++parts.back().a.width;
                    ++parts.back().b.width;
                } else {
                    parts.push_back({a, b});
                }
            }
            for (const auto& part : parts) {
                const auto a = of(part.a), b = of(part.b);
                if (a.slot == b.slot) continue;
                links_[a.slot].push_back({a, b});
                links_[b.slot].push_back({b, a});
            }
        }
    }
    /// The bits that a process passes on, when it does nothing else.
    std::vector<Link> relayed(const sir::Process& process) const {
        if (process.netResolver || process.strengthWrites.empty() || process.blocks.size() != 1)
            return {};
        std::map<std::uint32_t, SlotRange> loaded;
        std::vector<Link> result;
        for (const auto& instr : process.blocks[0].instrs) {
            const auto& o = instr.operands;
            if ((instr.op == sir::Op::StrengthLoad || instr.op == sir::Op::Load) && o.size() == 1 &&
                o[0].kind == sir::Operand::Kind::Slot &&
                (o[0].width == 1 || sir_.slot(o[0].asSlot()).type.width == 1)) {
                loaded[instr.result.index()] =
                    bitOf({o[0].asSlot(), o[0].firstElem, o[0].numElems, o[0].lsb, o[0].width});
            } else if (instr.op == sir::Op::StrengthMake && loaded.contains(o[0].id)) {
                loaded[instr.result.index()] = loaded[o[0].id];  // A variable has no strength.
            } else if (instr.op == sir::Op::StrengthDrive ||
                       instr.op == sir::Op::StrengthDriveDelay) {
                const auto from = loaded.find(o[1].id);
                if (from == loaded.end()) return {};
                const auto node = sir_.strengthOrigins.at(o[0].id).node;
                result.push_back({from->second, bitOf(sir_.strengthNodes.at(node).target)});
            } else if (instr.op != sir::Op::Ret) {
                return {};
            }
        }
        return result;
    }

    const sir::Design& sir_;
    std::vector<sir::SlotId> net_;
    std::map<sir::SlotId, std::vector<Link>> links_;
    std::set<std::uint32_t> relays_;
};

/// The names of the nets.
class Names {
public:
    /// Lowering names some of its own slots, such as `u.$state`. An escaped
    /// name, which ends in a space, is one of the source.
    static bool written(std::string_view path) {
        return path.find(".$") == std::string_view::npos || path.back() == ' ';
    }
    Names(const sir::Design& sir, const Nets& nets) : names_(sir.slots.size()) {
        for (const auto& name : sir.names)
            if (written(name.path))
                names_[nets.of({.slot = name.slot}).slot.index()].push_back(name.path);
        for (auto& names : names_)
            std::ranges::sort(names);
    }

    /// All names of a net, sorted.
    const std::vector<std::string>& of(sir::SlotId slot) const { return names_[slot.index()]; }
    /// Calls `visit` for each name below a scope with what follows the scope.
    void below(sir::SlotId slot, std::string_view scope, const auto& visit) const {
        const auto& names = names_[slot.index()];
        for (const char separator : {'.', '['}) {
            const auto prefix = std::string(scope) + separator;
            for (auto at = std::ranges::lower_bound(names, prefix);
                 at != names.end() && at->starts_with(prefix); ++at)
                visit(*at, introspect::below(*at, scope).value_or(""));
        }
    }

private:
    std::vector<std::vector<std::string>> names_;
};

/// What the graphs of all instances share.
struct Shared {
    Shared(Design& design, const sir::Design& sir)
        : design(design), sir(sir), nets(sir, namedSlots(sir)), names(sir, nets) {
        for (const auto& name : sir.names)
            slots.emplace(name.path, nets.of({.slot = name.slot}).slot);
        processes.resize(sir.instances.size());
        for (std::uint32_t i = 0; i < sir.instances.size(); ++i)
            rows.emplace(sir.instances[i].scopeName, i);
        std::vector<bool> local(sir.slots.size());
        for (const auto& name : sir.names)
            if (const auto at = design.signals.find(name.path); at != design.signals.end())
                local[name.slot.index()] = at->second.inBlock;
        const auto named = namedSlots(sir);
        const FlowAnalysis analyze(sir, local);
        std::map<sir::SlotId, const sir::SampledInput*> samples;
        for (const auto& input : sir.sampledInputs) {
            samples.emplace(input.current, &input);
            if (!input.clock) continue;
            samples.emplace(input.clock->previous, &input);
            for (const auto slot : input.clock->earlier)
                samples.emplace(slot, &input);
        }
        // A sampled value, as of $past or $rose, stands for what it samples.
        // Another clock than the one of the process decides which value it is.
        const auto sampled = [&](const SlotRange& range) { return samples.contains(range.slot); };
        // The part of the source that a part of its sample holds.
        const auto origin = [&](SlotRange part, const SlotRange& source) {
            if (source.slot == sir::kNone) return source;
            const auto &from = sir.slot(source.slot), &sample = sir.slot(part.slot);
            if (source.numElems == 0 && source.width == 0 && from.dims == sample.dims &&
                from.type.width == sample.type.width) {
                part.slot = source.slot;
                return part;
            }
            const auto width = source.width ? source.width : from.type.width;
            if (!sample.dims.empty() || sample.type.width != width || part.width == 0)
                return source;
            auto result = source;
            result.lsb += part.lsb;
            result.width = part.width;
            return result;
        };
        const auto sources = [&](std::vector<SlotRange>& reads, const Flow& flow) {
            const auto rest = std::ranges::stable_partition(reads, std::not_fn(sampled));
            const std::vector<SlotRange> taken(rest.begin(), rest.end());
            reads.erase(rest.begin(), rest.end());
            const auto read = [&](const SlotRange& range) {
                if (range.slot != sir::kNone && !std::ranges::contains(reads, range))
                    reads.push_back(range);
            };
            const auto decides = [&](const SlotRange& range) {
                if (std::ranges::none_of(flow.events, [&](const auto& event) {
                        return overlap(nets.of(event), nets.of(range));
                    }))
                    read(range);
            };
            for (const auto& range : taken) {
                const auto& input = *samples.at(range.slot);
                read(origin(range, input.source));
                if (!input.clock) continue;
                const auto clock = [&](const SlotRange& event, const auto& guards) {
                    if (event.slot != sir::kNone) decides(event);
                    std::ranges::for_each(analyze.reads(guards), decides);
                };
                clock(input.clock->range, input.clock->guards);
                for (const auto& event : input.clock->alternatives)
                    clock(event.range, event.guards);
            }
        };
        flows.reserve(sir.processes.size());
        for (std::uint32_t i = 0; i < sir.processes.size(); ++i) {
            const auto& process = sir.processes[i];
            processes[process.instance.index()].push_back(i);
            flows.push_back(omitted(process) || passes(i) ? Flow{} : analyze(process));
            // A private slot that carries the strength of a gate's output.
            const auto side = [&](const SlotRange& range) {
                return !named[range.slot.index()] &&
                       sir.slot(range.slot).name.find(".$side") != std::string::npos;
            };
            std::erase_if(flows.back().outputs,
                          [&](const auto& output) { return side(output.target); });
            for (auto& output : flows.back().outputs) {
                std::erase_if(output.reads, side);
                sources(output.reads, flows.back());
                if (std::ranges::any_of(output.copies, [&](const auto& copy) {
                        return !copy.constant && sampled(copy.source);
                    }))
                    output.copies.clear();
                output.target = nets.of(output.target);
                for (auto& copy : output.copies) {
                    copy.target = nets.of(copy.target);
                    if (!copy.constant) copy.source = nets.of(copy.source);
                }
                for (auto& range : output.reads)
                    range = nets.of(range);
            }
            for (auto& range : flows.back().events)
                range = nets.of(range);
            if (process.name.find(".$port.") != std::string::npos) connections(i);
        }
        children.resize(design.instances.size());
        for (std::size_t i = 0; i < design.instances.size(); ++i)
            if (const auto parent = design.instances[i].parent) children[*parent].push_back(i);
        for (std::uint32_t i = 0; i < sir.slots.size(); ++i) {
            const auto& all = names.of(sir::SlotId{i});
            const auto shortest = std::ranges::min_element(all, {}, &std::string::size);
            shortNames.push_back(shortest == all.end() ? std::string() : *shortest);
            signals.push_back(all.empty() ? signal(sir.slots[i].name) : nullptr);
            for (const auto& name : all)
                if (!signals.back()) signals.back() = signal(name);
        }
    }

    /// Splits the outputs of a port connection into the ones that only pass
    /// bits on, joined where they follow each other, and the rest.
    void connections(std::uint32_t process) {
        auto& parts = ports[process];
        std::erase_if(flows[process].outputs, [&](const FlowOutput& output) {
            parts.insert(parts.end(), output.copies.begin(), output.copies.end());
            return !output.copies.empty();
        });
        const auto full = [&](SlotRange range) {
            if (range.width == 0) range.width = sir.slot(range.slot).type.width - range.lsb;
            return range;
        };
        const auto follows = [](const SlotRange& last, const SlotRange& next) {
            return last.slot == next.slot && last.firstElem == next.firstElem &&
                   last.numElems == next.numElems && last.lsb + last.width == next.lsb;
        };
        for (auto& part : parts) {
            part.target = full(part.target);
            if (!part.constant) part.source = full(part.source);
        }
        std::ranges::stable_sort(parts, {}, [](const auto& part) { return keyOf(part.target); });
        std::vector<FlowOutput::Copy> all;
        for (const auto& part : parts) {
            if (!all.empty() && !part.constant && !all.back().constant &&
                follows(all.back().target, part.target) &&
                follows(all.back().source, part.source)) {
                all.back().target.width += part.target.width;
                all.back().source.width += part.source.width;
            } else {
                all.push_back(part);
            }
        }
        const auto whole = [&](SlotRange& range) {
            if (range.width == sir.slot(range.slot).type.width) range.lsb = range.width = 0;
        };
        for (auto& part : all) {
            whole(part.target);
            if (!part.constant) whole(part.source);
        }
        parts = std::move(all);
    }

    static std::vector<bool> namedSlots(const sir::Design& sir) {
        std::vector<bool> result(sir.slots.size());
        for (const auto& name : sir.names)
            if (Names::written(name.path)) result[name.slot.index()] = true;
        return result;
    }
    /// Whether a process of SIR only passes a net on or joins its drivers.
    bool passes(std::uint32_t process) const {
        return nets.relay(process) || sir.processes[process].netResolver;
    }
    /// The declaration that a path belongs to. A net of a structure has a slot
    /// for each member, and a clocking block has slots without a name.
    const Signal* signal(std::string path) const {
        if (path.starts_with("$unit#")) path.erase(5, path.find(':') - 5);
        while (true) {
            const auto at = design.signals.find(path);
            if (at != design.signals.end()) return &at->second;
            const auto end = path.find_last_of(".[");
            if (end == std::string::npos) return nullptr;
            path.resize(end);
        }
    }

    /// Whether lowering made the process from a concurrent assertion that
    /// writes no variable in its actions.
    static bool asserts(const sir::Process& process) {
        return process.writes.empty() && std::ranges::any_of(process.blocks, [](const auto& block) {
                   return std::ranges::any_of(block.instrs, [](const auto& instr) {
                       return instr.op == sir::Op::Syscall &&
                              instr.operands[0].text == "$assert.property";
                   });
               });
    }
    /// Why a process has no node, or null.
    static const char* omitted(const sir::Process& process) {
        if (process.parent.kind != sir::Owner::Kind::None) return "forked";
        switch (process.kind) {
            case sir::ProcessKind::Initial: return asserts(process) ? "no_output" : "initial";
            case sir::ProcessKind::Final: return "final";
            case sir::ProcessKind::StaticInit: return "declaration";
            case sir::ProcessKind::Override: return "override";
            case sir::ProcessKind::Postponed: return "postponed";
            default: return nullptr;
        }
    }

    Design& design;
    const sir::Design& sir;
    Nets nets;
    Names names;
    std::map<std::string, sir::SlotId, std::less<>> slots;
    std::map<std::string, std::uint32_t, std::less<>> rows;  // Path -> instance of SIR.
    std::vector<std::vector<std::uint32_t>> processes;       // Of each instance of SIR.
    std::vector<Flow> flows;
    std::map<std::uint32_t, std::vector<FlowOutput::Copy>> ports;  // Of each port process.
    std::vector<std::vector<std::size_t>> children;
    std::vector<std::string> shortNames;  // The shortest name of each net.
    std::vector<const Signal*> signals;   // The declaration of each net.
};

class Builder {
public:
    Builder(const Shared& shared, std::size_t instance)
        : s_(shared), instance_(shared.design.instances[instance]) {
        graph_.definition = instance_.definition;
        // They have no direction, so no line can show them.
        if (instance_.switches) graph_.omitted["switch"] = instance_.switches;
        const auto row = s_.rows.find(instance_.path);
        if (row != s_.rows.end()) row_ = row->second;
        for (const auto& port : instance_.ports)
            ownPort(port);
        for (const auto child : s_.children[instance])
            childNode(s_.design.instances[child]);
        for (const auto child : s_.children[instance])
            childPorts(s_.design.instances[child]);
        if (!row_) return;
        for (const auto process : s_.processes[*row_])
            addProcess(process);
        joinPorts();
        joinDrivers();
        drivers_.sort();
        // A signal of an interface or of a child that this module drives.
        for (const auto& [slot, row] : drivers_.rows()) {
            const auto& pin = view(slot).pin;
            if (const auto at = pins_.find(slot); !pin || (at != pins_.end() && at->second.reads))
                continue;  // The ports of the children already read theirs.
            for (const auto& [range, driver] : row.entries)
                if (driver.end ? pin->node != driver.end->node : !pins_.contains(slot))
                    readers_.push_back({*pin, {range, range}});
        }
        for (const auto& reader : readers_)
            connect(reader);
    }

    Schematic take() {
        // The order of the slots differs between the instances of a module.
        sortSignals();
        std::ranges::sort(graph_.edges, {}, [](const SchematicEdge& e) {
            return std::tie(e.from, e.fromPin, e.to, e.toPin, e.signal, e.select);
        });
        return std::move(graph_);
    }

private:
    /// Puts the signals, which come last, in the order of their declarations.
    void sortSignals() {
        std::vector<std::size_t> from;
        from.reserve(sources_.size());
        for (const auto& [slot, node] : sources_)
            from.push_back(node);
        const auto first = graph_.nodes.size() - from.size();
        std::ranges::sort(from, {}, [&](std::size_t i) {
            const auto& node = graph_.nodes[i];
            return std::tuple{node.position ? node.position->file : std::string(),
                              node.position ? node.position->line : 0,
                              node.position ? node.position->column : 0, node.name};
        });
        std::vector<SchematicNode> nodes;
        std::vector<std::size_t> to(from.size());
        for (const auto i : from) {
            to[i - first] = first + nodes.size();
            nodes.push_back(std::move(graph_.nodes[i]));
        }
        std::ranges::move(nodes, graph_.nodes.begin() + static_cast<std::ptrdiff_t>(first));
        for (auto& edge : graph_.edges)
            if (edge.from >= first) edge.from = to[edge.from - first];
    }

    struct End {
        std::size_t node;
        std::string pin;
    };
    /// A range that is read, and the one whose name its edge gets.
    struct Step {
        SlotRange range, label;
    };
    struct Use {
        End end;
        Step read;
    };
    /// A node or a pin, or the signal that a port connection passes on.
    struct Driver {
        std::optional<End> end;
        SlotRange source;
    };
    /// A net as this module sees it.
    struct View {
        std::string name;
        bool own = false;  // Declared here.
        const Signal* declared = nullptr;
        std::optional<End> pin;  // Of the child or interface port that has it.
    };

    std::size_t node(std::string kind, std::string name, std::optional<Position> position) {
        graph_.nodes.push_back(
            {.kind = std::move(kind), .name = std::move(name), .position = std::move(position)});
        return graph_.nodes.size() - 1;
    }
    std::optional<Position> position(const sir::SourceLoc& loc) const {
        if (loc.line == 0) return std::nullopt;
        return Position{s_.sir.sources[loc.file], loc.line, loc.column};
    }
    /// A slot that lowering made for itself, such as the state of a primitive.
    /// What reads it is shown to depend on what its writer reads.
    bool hidden(sir::SlotId slot) const {
        return s_.names.of(slot).empty() && !s_.signals[slot.index()];
    }

    // --- names ---

    /// The name of a net is its own one here, that of a member of an interface
    /// port, or the shortest full path.
    const View& view(sir::SlotId slot) const {
        const auto [at, added] = views_.try_emplace(slot);
        auto& result = at->second;
        if (!added) return result;
        // The first of the shortest names, whatever the order of lowering is.
        const auto offer = [&](std::string name) {
            if (result.name.empty() ||
                std::pair{name.size(), name} < std::pair{result.name.size(), result.name})
                result.name = std::move(name);
        };
        s_.names.below(slot, instance_.path, [&](const auto& name, std::string_view rest) {
            if (childOf(name)) return;
            result.own = true;
            offer(std::string(rest));
            if (!result.declared) result.declared = s_.signal(name);
        });
        if (!result.declared) result.declared = s_.signals[slot.index()];
        if (result.own) return result;
        const auto pin = [&](End end) {
            if (!result.pin || std::pair{end.pin.size(), end.pin} <
                                   std::pair{result.pin->pin.size(), result.pin->pin})
                result.pin = std::move(end);
        };
        for (const auto& [target, port] : interfaces_)
            s_.names.below(slot, target, [&](const auto&, std::string_view rest) {
                offer(graph_.nodes[port].name + (rest.front() == '[' ? "" : ".") +
                      std::string(rest));
                pin({port, std::string(rest)});
            });
        const bool interface = !result.name.empty();
        s_.names.below(slot, instance_.path, [&](const auto& name, std::string_view rest) {
            if (interface) return;
            offer(std::string(rest));
            pin(*childOf(name));
        });
        if (result.name.empty()) result.name = s_.shortNames[slot.index()];
        if (result.name.empty()) {
            const std::string_view full = s_.sir.slot(slot).name;
            const auto written = full.substr(0, full.find(".$"));
            result.name = below(written, instance_.path).value_or(written);
        }
        return result;
    }

    /// The selected part of a slot in the numbers of its declaration.
    std::string select(const SlotRange& range) const {
        const auto& row = s_.sir.slot(range.slot);
        std::string result;
        if (range.numElems) {
            std::uint64_t size = 1;
            for (const auto& dim : row.dims)
                size *= std::abs(dim.right - dim.left) + 1;
            std::uint64_t first = range.firstElem, count = range.numElems;
            for (const auto& dim : row.dims) {
                const auto step = size / (std::abs(dim.right - dim.left) + 1);
                if (count == size) break;
                const auto at = [&](std::uint64_t place) {
                    const auto offset = static_cast<std::int64_t>(place);
                    return std::to_string(dim.left <= dim.right ? dim.left + offset
                                                                : dim.left - offset);
                };
                result += "[" + at(first / step);
                if (count > step) {
                    result += ":" + at((first + count - 1) / step) + "]";
                    break;
                }
                result += ']';
                first %= step;
                size = step;
            }
        }
        const auto width = row.type.width;
        if (range.width == 0 || range.width == width) return result;
        const auto* declared = view(range.slot).declared;
        const auto bit = [&](std::uint32_t offset) {
            if (!declared || !declared->range) return std::to_string(offset);
            const auto left = declared->range->left, right = declared->range->right;
            return std::to_string(left >= right ? right + offset : right - std::int64_t{offset});
        };
        result += "[" + bit(range.lsb + range.width - 1);
        if (range.width > 1) result += ":" + bit(range.lsb);
        return result + "]";
    }

    // --- ports and instances ---

    std::vector<SlotRange> slotsOf(const Port& port) const {
        const auto& path = port.internal ? port.internal->path : port.low;
        const auto at = s_.slots.find(path);
        if (at == s_.slots.end()) {
            std::vector<SlotRange> members;
            for (auto member = s_.slots.lower_bound(path);
                 !path.empty() && member != s_.slots.end() && member->first.starts_with(path);
                 ++member)
                if (below(member->first, path)) members.push_back({.slot = member->second});
            return members;
        }
        SlotRange range{.slot = at->second};
        if (port.internal && s_.sir.slot(at->second).dims.empty()) {
            range.lsb = static_cast<std::uint32_t>(port.internal->lsb);
            range.width = static_cast<std::uint32_t>(port.internal->width);
            if (range.width == s_.sir.slot(at->second).type.width) range.width = 0;
        }
        return {range};
    }

    /// A port made of several signals, `.p({a, b})`, is one port.
    static void eachPart(const Port& port, const auto& visit) {
        if (port.parts.empty()) return visit(port);
        for (const auto& part : port.parts)
            eachPart(part, visit);
    }

    void ownPort(const Port& port) {
        if (port.kind == "null") return;
        const auto at = node(port.kind == "interface" ? "interface" : "port",
                             port.name.empty() ? port.low : port.name, port.position);
        graph_.nodes[at].direction = port.direction;
        if (port.kind == "interface") {
            if (!port.interfacePath.empty()) interfaces_.emplace_back(port.interfacePath, at);
        } else {
            eachPart(port, [&](const Port& part) {
                for (const auto& range : slotsOf(part))
                    attach({at, ""}, range, part.direction != "output", part.direction != "input");
            });
        }
    }

    void childNode(const Instance& child) {
        const auto name = below(child.path, instance_.path);
        const auto at = node("instance", std::string(name.value_or(child.path)), child.position);
        graph_.nodes[at].definition = child.definition;
        children_.emplace(child.path, at);
    }

    void childPorts(const Instance& child) {
        const auto at = children_.find(child.path)->second;
        for (std::size_t i = 0; i < child.ports.size(); ++i) {
            const auto& port = child.ports[i];
            const auto pin = port.name.empty() ? port.low : port.name;
            if (port.kind == "interface") {
                bindInterface({at, pin}, port.interfacePath);
                continue;
            }
            eachPart(port, [&](const Port& part) {
                for (const auto& range : slotsOf(part)) {
                    auto& known = pins_.try_emplace(range.slot, Pin{at}).first->second;
                    known.drives |= part.direction != "input";
                    known.reads |= part.direction != "output";
                    attach({at, pin}, range, part.direction != "input", part.direction != "output");
                }
            });
        }
    }

    void attach(End end, const SlotRange& range, bool drives, bool reads) {
        if (drives) drivers_.add(range, {end, {}});
        if (reads) readers_.push_back({std::move(end), {range, range}});
    }

    /// Connects an interface port of a child with the interface it is given:
    /// an instance here, the elements of an array, or an own port.
    void bindInterface(const End& end, const std::string& path) {
        if (path.empty()) return;
        const auto name = below(path, instance_.path);
        const auto bind = [&](std::size_t from) {
            addEdge({.from = from,
                     .to = end.node,
                     .toPin = end.pin,
                     .signal = name ? std::string(*name) : graph_.nodes[from].name});
        };
        if (const auto at = children_.find(path); at != children_.end()) bind(at->second);
        const auto elements = path + '[';
        for (auto at = children_.lower_bound(elements);
             at != children_.end() && at->first.starts_with(elements); ++at)
            bind(at->second);
        for (const auto& [target, from] : interfaces_)
            if (target == path || target.starts_with(elements) || below(path, target)) bind(from);
    }

    // --- processes ---

    void addProcess(std::uint32_t index) {
        const auto& process = s_.sir.processes[index];
        if (const auto* why = Shared::omitted(process)) {
            // Lowering also initializes slots of its own.
            if (process.kind != sir::ProcessKind::StaticInit ||
                std::ranges::any_of(process.writes, [&](const auto& range) {
                    return !s_.names.of(range.slot).empty();
                }))
                ++graph_.omitted[why];
            return;
        }
        if (s_.passes(index)) return;
        const auto& flow = s_.flows[index];
        const bool port = process.name.find(".$port.") != std::string::npos;
        if (port)
            for (const auto& [target, source, constant] : s_.ports.at(index)) {
                if (!constant) {
                    drivers_.add(target, {std::nullopt, source});
                    continue;
                }
                const auto at =
                    node("assign", view(target.slot).name + select(target), position(process.loc));
                graph_.nodes[at].value = value(*constant, target);
                drivers_.add(target, {End{at, ""}, {}});
            }
        bool shown = false;
        for (const auto& output : flow.outputs) {
            shown = true;
            if (hidden(output.target.slot)) {
                hidden_[output.target.slot].push_back(output);
                continue;
            }
            const auto at =
                node(kindOf(process, output), view(output.target.slot).name + select(output.target),
                     position(output.loc.line ? output.loc : process.loc));
            auto& made = graph_.nodes[at];
            made.incomplete = flow.incomplete;
            if (output.constant) made.value = value(*output.constant, output.target);
            for (const auto& range : output.reads)
                readers_.push_back({{at, ""}, {range, range}});
            for (const auto& range : flow.events)
                readers_.push_back({{at, "event"}, {range, range}});
            drivers_.add(output.target, {End{at, ""}, {}});
        }
        // SIR's own processes for ports and for the control of switches are no code.
        if (!shown && !port && process.strengthEdgeWrites.empty()) ++graph_.omitted["no_output"];
    }

    std::string value(const FlowOutput::Constant& constant, const SlotRange& target) const {
        return literal(s_.sir.constant(constant.id), constant,
                       target.width ? target.width : s_.sir.slot(target.slot).type.width);
    }
    static std::string kindOf(const sir::Process& process, const FlowOutput& output) {
        // `always @(a or b)` has the shape of a register but no edge.
        const bool edge = std::ranges::any_of(
            process.triggers, [](const auto& trigger) { return trigger.edge != sir::Edge::Any; });
        switch (process.kind) {
            case sir::ProcessKind::Cont: return "assign";
            case sir::ProcessKind::Comb:
            case sir::ProcessKind::CombAt: return output.held ? "latch" : "comb";
            case sir::ProcessKind::Latch: return "latch";
            case sir::ProcessKind::Ff: return "register";
            case sir::ProcessKind::FfPlain:
                return edge ? "register" : output.held ? "latch" : "comb";
            default: return "process";
        }
    }

    // --- edges ---

    /// The port of a child that a path below it names.
    std::optional<End> childOf(std::string_view path) const {
        for (auto dot = path.find('.', instance_.path.size()); dot != std::string_view::npos;
             dot = path.find('.', dot + 1))
            if (const auto child = children_.find(path.substr(0, dot)); child != children_.end())
                return End{child->second, std::string(path.substr(dot + 1))};
        return std::nullopt;
    }

    /// Adds the port connections whose two sides SIR joins bit by bit.
    void joinPorts() {
        if (!s_.nets.linked()) return;
        for (const auto& [slot, pin] : pins_) {
            if (view(slot).own) continue;  // The other side gives the direction.
            for (const auto& [inside, outside] : s_.nets.links(slot)) {
                const auto& other = view(outside.slot);
                if (!other.own && !pins_.contains(outside.slot) &&
                    (!other.pin || other.pin->node == pin.node))
                    continue;  // A net further inside or outside.
                if (pin.reads) drivers_.add(inside, {std::nullopt, outside});
                if (pin.drives) drivers_.add(outside, {std::nullopt, inside});
            }
        }
    }

    static auto keyOf(const ByRange<Driver>::Entry& entry) {
        const auto& [range, driver] = entry;
        const auto end = driver.end.value_or(End{});
        return std::tuple{introspect::keyOf(range), introspect::keyOf(driver.source), end.node,
                          end.pin};
    }
    /// Gives a node to each place of a net where several drivers meet.
    void joinDrivers() {
        struct Place {
            SlotRange range;
            std::vector<std::size_t> drivers;
        };
        std::vector<Place> places;
        for (const auto& [slot, row] : drivers_.rows()) {
            if (row.entries.size() < 2 || !view(slot).own) continue;
            std::vector<Place> here;
            // A connection can be there both as a process and as links.
            std::set<std::tuple<RangeKey, RangeKey, std::size_t, std::string>> known;
            for (std::size_t i = 0; i < row.entries.size(); ++i)
                if (continuous(row.entries[i].second) && known.insert(keyOf(row.entries[i])).second)
                    here.push_back({row.entries[i].first, {i}});
            for (std::size_t before = 0; before != here.size();) {
                before = here.size();
                here = merged(std::move(here));
            }
            for (auto& place : here)
                if (place.drivers.size() > 1) places.push_back(std::move(place));
        }
        // The order of the slots differs between the instances of a module.
        const auto order = [&](const Place& place) {
            const auto& net = view(place.range.slot);
            const auto at = net.declared ? net.declared->position : std::nullopt;
            return std::tuple{at ? at->line : 0, at ? at->column : 0, net.name,
                              place.range.firstElem, place.range.lsb};
        };
        std::ranges::sort(places, {}, order);
        std::map<sir::SlotId, std::set<std::size_t>> taken;
        for (const auto& [range, drivers] : places) {
            const auto& net = view(range.slot);
            const auto at = node("net", net.name + select(range),
                                 net.declared ? net.declared->position : std::nullopt);
            auto& entries = drivers_.of(range.slot);
            for (const auto i : drivers) {
                const auto& [part, driver] = entries[i];
                if (driver.end)
                    connect(*driver.end, {at, ""}, part);
                else
                    readers_.push_back(
                        {{at, ""},
                         {driver.source, view(driver.source.slot).own ? driver.source : part}});
                taken[range.slot].insert(i);
            }
            for (const auto& [part, driver] : entries)
                if (driver.end && port(*driver.end) && overlap(part, range))
                    connect(*driver.end, {at, ""}, common(part, range));
            entries.emplace_back(range, Driver{End{at, ""}, {}});
        }
        for (const auto& [slot, indices] : taken) {
            auto& entries = drivers_.of(slot);
            for (const auto i : std::views::reverse(indices))
                entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    bool port(const End& end) const { return graph_.nodes[end.node].kind == "port"; }
    /// Whether a driver can share a net with others. Two processes that write
    /// one variable do not, and an own port only shows what is outside.
    bool continuous(const Driver& driver) const {
        if (!driver.end) return true;
        const auto& kind = graph_.nodes[driver.end->node].kind;
        return kind == "assign" || kind == "instance";
    }
    /// Places that overlap as one that spans them.
    template <class Place> std::vector<Place> merged(std::vector<Place> places) const {
        ByRange<std::size_t> index;
        std::vector<std::size_t> group(places.size());
        for (std::size_t i = 0; i < places.size(); ++i) {
            index.add(places[i].range, i);
            group[i] = i;
        }
        index.sort();
        const auto root = [&](std::size_t i) {
            while (group[i] != i)
                i = group[i] = group[group[i]];
            return i;
        };
        for (std::size_t i = 0; i < places.size(); ++i)
            for (const auto* other : index.meeting(places[i].range)) {
                const auto a = root(i), b = root(other->second);
                group[std::max(a, b)] = std::min(a, b);
            }
        std::vector<Place> result;
        std::map<std::size_t, std::size_t> made;
        for (std::size_t i = 0; i < places.size(); ++i) {
            const auto [at, added] = made.try_emplace(root(i), result.size());
            if (added) {
                result.push_back(std::move(places[i]));
                continue;
            }
            auto& place = result[at->second];
            place.range = joined(place.range, places[i].range, s_.sir.slot(place.range.slot));
            place.drivers.insert(place.drivers.end(), places[i].drivers.begin(),
                                 places[i].drivers.end());
        }
        return result;
    }

    void connect(const Use& reader) {
        // A connection to a child is named by the signal on this side of it.
        std::vector<Step> todo{reader.read};
        std::set<RangeKey> seen;
        while (!todo.empty()) {
            const auto [range, shown] = todo.back();
            todo.pop_back();
            if (!seen.insert(introspect::keyOf(range)).second) continue;
            if (hidden(range.slot)) {
                if (const auto at = hidden_.find(range.slot); at != hidden_.end())
                    for (const auto& output : at->second)
                        if (overlap(output.target, range))
                            for (const auto& read : output.reads)
                                todo.push_back({read, read});
                continue;
            }
            const auto drivers = drivers_.meeting(range);
            // Where the drivers of a net meet, its port is one of them.
            const auto joined = [&](const SlotRange& part) {
                return std::ranges::any_of(drivers, [&](const auto* entry) {
                    const auto& [place, driver] = *entry;
                    return driver.end && graph_.nodes[driver.end->node].kind == "net" &&
                           overlap(place, part) && common(place, part) == common(part, part);
                });
            };
            for (const auto* entry : drivers) {
                const auto& [target, driver] = *entry;
                if (driver.end && port(*driver.end) && joined(common(target, range))) continue;
                if (driver.end) {
                    connect(*driver.end, reader.end,
                            shown == range ? common(target, range) : shown);
                    continue;
                }
                const auto source = through(entry->first, driver.source, range);
                const bool named = !view(source.slot).own && view(range.slot).own;
                todo.push_back({source, named ? common(target, range) : source});
            }
            if (!drivers.empty()) continue;
            if (const auto& pin = view(range.slot).pin) {
                // An input of a child that nothing drives stays open.
                if (pin->node != reader.end.node) connect(*pin, reader.end, shown);
            } else if (graph_.nodes[reader.end.node].kind != "port" || reader.end.pin.empty()) {
                connect({source(range.slot), ""}, reader.end, shown);
            }
        }
    }

    std::size_t source(sir::SlotId slot) {
        const auto [at, added] = sources_.try_emplace(slot, 0);
        if (added) {
            const auto& net = view(slot);
            at->second =
                node("signal", net.name, net.declared ? net.declared->position : std::nullopt);
        }
        return at->second;
    }

    /// The part of a connection's source that a read of its target needs.
    static SlotRange through(const SlotRange& target, const SlotRange& source,
                             const SlotRange& read) {
        auto result = source;
        if (read.width == 0 || read.firstElem != target.firstElem ||
            read.numElems != target.numElems)
            return result;
        const auto low = std::max(read.lsb, target.lsb);
        auto high = read.lsb + read.width;
        if (target.width) high = std::min(high, target.lsb + target.width);
        result.lsb += low - target.lsb;
        result.width = high - low;
        return result;
    }

    void connect(const End& from, const End& to, const SlotRange& range) {
        if (from.node == to.node && from.pin == to.pin &&
            !graph_.nodes[from.node].definition.empty())
            return;  // An inout port meets itself.
        const auto& kind = graph_.nodes[from.node].kind;
        if (from.node == to.node && (kind == "port" || kind == "net")) return;
        const auto width = range.width ? range.width : s_.sir.slot(range.slot).type.width;
        addEdge({.from = from.node,
                 .to = to.node,
                 .fromPin = from.pin,
                 .toPin = to.pin,
                 .signal = view(range.slot).name,
                 .select = select(range),
                 .width = width});
    }
    void addEdge(SchematicEdge edge) {
        if (edges_.emplace(edge.from, edge.fromPin, edge.to, edge.toPin, edge.signal, edge.select)
                .second)
            graph_.edges.push_back(std::move(edge));
    }

    /// The port of a child behind a net.
    struct Pin {
        std::size_t node = 0;
        bool reads = false, drives = false;
    };

    const Shared& s_;
    const Instance& instance_;
    std::optional<std::uint32_t> row_;  // Of the instance table of SIR.
    Schematic graph_;
    std::vector<std::pair<std::string, std::size_t>> interfaces_;  // Path -> node.
    std::map<std::string, std::size_t, std::less<>> children_;
    std::map<sir::SlotId, Pin> pins_;
    ByRange<Driver> drivers_;
    std::map<sir::SlotId, std::vector<FlowOutput>> hidden_;
    std::map<sir::SlotId, std::size_t> sources_;
    std::vector<Use> readers_;
    mutable std::map<sir::SlotId, View> views_;
    std::set<
        std::tuple<std::size_t, std::string, std::size_t, std::string, std::string, std::string>>
        edges_;
};

}  // namespace

void addSchematics(Design& design, const sir::Design& sir) {
    std::optional<sir::Design> resolved;
    if (std::ranges::any_of(sir.slots, [](const auto& slot) { return slot.viewOf != sir::kNone; }))
        resolved = withoutViews(sir);
    const Shared shared(design, resolved ? *resolved : sir);
    auto& graphs = design.graphs.emplace();
    std::map<std::string, std::size_t> known;
    for (std::size_t i = 0; i < design.instances.size(); ++i) {
        auto graph = Builder(shared, i).take();
        std::string text;
        renderSchematic(graph, text);
        const auto [at, added] = known.try_emplace(std::move(text), graphs.size());
        if (added) graphs.push_back(std::move(graph));
        design.instances[i].graph = at->second;
    }
}

}  // namespace kirimasim::introspect
