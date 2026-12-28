// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/text.h"
#include "kirimasim/sir/module_path.h"
#include "kirimasim/sir/pattern.h"
#include "kirimasim/sir/strength.h"

#include <array>
#include <bit>
#include <charconv>
#include <cstdint>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "kirimasim/sir/timescale.h"
#include "kirimasim/sir/types.h"

namespace kirimasim::sir {

namespace {

bool bitOf(const std::vector<std::uint64_t>& words, std::uint32_t i) {
    const std::size_t w = i / 64;
    return w < words.size() && ((words[w] >> (i % 64)) & 1U) != 0;
}

std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    const auto u = static_cast<unsigned char>(c);
                    out += "\\x";
                    out += kHex[u >> 4];
                    out += kHex[u & 15U];
                } else {
                    out += c;
                }
                break;
        }
    }
    out += '"';
    return out;
}

std::string rangeText(std::uint32_t firstElem, std::uint32_t numElems, std::uint32_t lsb,
                      std::uint32_t width) {
    std::string out;
    if (numElems == 1) {
        out += "{" + std::to_string(firstElem) + "}";
    } else if (numElems != 0) {
        out +=
            "{" + std::to_string(firstElem) + ".." + std::to_string(firstElem + numElems - 1) + "}";
    }
    if (width != 0) {
        out += "[" + std::to_string(lsb + width - 1) + ":" + std::to_string(lsb) + "]";
    }
    return out;
}

std::string slotRef(const SlotRange& r) {
    return "%s" + std::to_string(r.slot.index()) +
           rangeText(r.firstElem, r.numElems, r.lsb, r.width);
}

std::string operandText(const Design& d, const Operand& o) {
    switch (o.kind) {
        case Operand::Kind::Temp: return "%t" + std::to_string(o.id);
        case Operand::Kind::Const:
            if (o.id < d.constants.size()) {
                const Constant& c = d.constants[o.id];
                return "const " + toString(c.type) + " " + constantText(c);
            }
            return "const ?" + std::to_string(o.id);
        case Operand::Kind::Slot: {
            std::string out = o.edge == Edge::Any ? "" : std::string(edgeName(o.edge)) + " ";
            return out + "%s" + std::to_string(o.id) +
                   rangeText(o.firstElem, o.numElems, o.lsb, o.width);
        }
        case Operand::Kind::Block: return "bb" + std::to_string(o.id);
        case Operand::Kind::Text: return quoted(o.text);
        case Operand::Kind::Frame:
            return "%f" + std::to_string(o.id) + rangeText(0, 0, o.lsb, o.width);
        case Operand::Kind::Subroutine:
            // A watch in wait.event has its edge.
            return (o.edge == Edge::Any ? "" : std::string(edgeName(o.edge)) + " ") + "@" +
                   std::to_string(o.id);
        case Operand::Kind::Process: return "@" + std::to_string(o.id);
        case Operand::Kind::Pattern: return "!p" + std::to_string(o.id);
        case Operand::Kind::NbaLayout: return "!n" + std::to_string(o.id);
        case Operand::Kind::Type: return "!" + std::to_string(o.id);
        case Operand::Kind::Scope: return "#" + std::to_string(o.id);
        case Operand::Kind::StrengthOrigin: return "!d" + std::to_string(o.id);
        case Operand::Kind::StrengthEdge: return "!e" + std::to_string(o.id);
        case Operand::Kind::Class: return "!c" + std::to_string(o.id);
        case Operand::Kind::ClassField:
            return "!c" + std::to_string(o.id) + ".field" + std::to_string(o.member);
        case Operand::Kind::VirtualSlot: return "!v" + std::to_string(o.id);
        case Operand::Kind::ConstraintSet:
            return o.id == kNone ? std::string("!k-") : "!k" + std::to_string(o.id);
        case Operand::Kind::Name: return "name " + quoted(o.text);
    }
    return "?";
}

/// The operands of an instruction: block arguments go in parentheses after
/// their block, and an iff guard of wait.event follows its event item.
std::string operandsText(const Design& d, const Instr& in) {
    std::string out;
    const auto& ops = in.operands;
    for (std::size_t k = 0; k < ops.size(); ++k) {
        const Operand& o = ops[k];
        if (in.op == Op::WaitEvent && o.kind == Operand::Kind::Subroutine &&
            o.id < d.subroutines.size() && d.subroutines[o.id].kind == SubroutineKind::Guard) {
            out += " iff " + operandText(d, o);
            continue;
        }
        out += (k == 0 ? " " : ", ") + operandText(d, o);
        if (o.kind != Operand::Kind::Block || o.count == 0) continue;
        out += '(';
        for (std::uint32_t a = 0; a < o.count && k + 1 < ops.size(); ++a)
            out += (a == 0 ? "" : ", ") + operandText(d, ops[++k]);
        out += ')';
    }
    return out;
}

std::string locText(const SourceLoc& loc) {
    if (loc.line == 0) return "";
    return "  ; " + std::to_string(loc.file) + ":" + std::to_string(loc.line) + ":" +
           std::to_string(loc.column);
}

std::string slotFlags(std::uint32_t f) {
    static constexpr struct {
        std::uint32_t bit;
        const char* name;
    } kNames[] = {{kObservable, "observable"},
                  {kForceTarget, "force"},
                  {kMultiDriver, "multi-driver"},
                  {kNeedsStrength, "strength"}};
    std::string out;
    for (const auto& n : kNames) {
        if ((f & n.bit) == 0) continue;
        if (!out.empty()) out += ',';
        out += n.name;
    }
    return out.empty() ? "" : " flags(" + out + ")";
}

std::string ownerText(const Owner& o) {
    switch (o.kind) {
        case Owner::Kind::None: return "-";
        case Owner::Kind::Process: return "process @" + std::to_string(o.id);
        case Owner::Kind::Subroutine: return "subroutine @" + std::to_string(o.id);
    }
    return "?";
}

std::string typeRef(TypeId t) { return t == kNone ? "-" : "!" + std::to_string(t.index()); }

std::string dimsText(const std::vector<ArrayDim>& dims) {
    std::string out;
    for (const ArrayDim& dim : dims)
        out += " [" + std::to_string(dim.left) + ":" + std::to_string(dim.right) + "]";
    return out;
}

std::string frameText(const std::vector<FrameVar>& frame) {
    std::string out;
    for (std::size_t i = 0; i < frame.size(); ++i) {
        const FrameVar& f = frame[i];
        out += "  frame %f" + std::to_string(i) + " " + quoted(f.name) + " : " + toString(f.type);
        if (f.type.kind == TypeKind::Ref && f.type.detail == kNone)
            out += "<" + toString(f.target) + ">";
        out += dimsText(f.dims);
        if (f.declType != kNone) out += " type=" + typeRef(f.declType);
        if (f.home == FrameHome::Scoped)
            out += " home=activation#" + std::to_string(f.activationScope.index());
        if (f.home == FrameHome::Capture)
            out += " home=capture%f" + std::to_string(f.captureSource.index());
        if (f.readonly) out += " readonly";
        if (f.refStatic) out += " ref-static";
        if (f.defaultInit) out += " default-init";
        out += '\n';
    }
    return out;
}

std::string activationText(const ActivationInfo& info) {
    std::string out;
    for (std::size_t i = 0; i < info.scopes.size(); ++i) {
        const auto& scope = info.scopes[i];
        out += "  activation #" + std::to_string(i);
        if (info.root.index() == i) out += " root";
        if (scope.parent != kNone) out += " parent=#" + std::to_string(scope.parent.index());
        out += " fields=(";
        for (std::size_t f = 0; f < scope.fields.size(); ++f) {
            if (f != 0) out += ", ";
            out += "%f" + std::to_string(scope.fields[f].index());
        }
        out += ")\n";
    }
    if (!info.extents.empty() || info.inheritCaptures) {
        out += "  capture.extents";
        for (auto scope : info.extents)
            out += " #" + std::to_string(scope.index());
        if (info.inheritCaptures) out += " inherited";
        out += '\n';
    }
    return out;
}

std::string blocksText(const Design& d, const std::vector<BasicBlock>& blocks) {
    std::string out;
    for (std::size_t b = 0; b < blocks.size(); ++b) {
        out += "bb" + std::to_string(b);
        const auto& params = blocks[b].params;
        if (!params.empty()) {
            out += '(';
            for (std::size_t i = 0; i < params.size(); ++i) {
                out += (i == 0 ? "%t" : ", %t") + std::to_string(params[i].temp.index()) + ": " +
                       toString(params[i].type);
            }
            out += ')';
        }
        out += ":\n";
        for (const Instr& in : blocks[b].instrs) {
            std::string line = "  ";
            if (in.result != kNone) line += "%t" + std::to_string(in.result.index()) + " = ";
            line += opName(in.op);
            if (in.type.kind != TypeKind::Void) line += " " + toString(in.type);
            out += line + operandsText(d, in) + locText(in.loc) + "\n";
        }
    }
    return out;
}

std::string nbaLayoutText(const NbaLayout& layout) {
    const auto value = [](NbaValueId id) { return "$" + std::to_string(id.index()); };
    const auto call = [](SubroutineId id) { return "@" + std::to_string(id.index()); };
    std::string out = " captures=(";
    for (std::size_t i = 0; i < layout.values.size(); ++i)
        out += (i == 0 ? "" : ", ") + toString(layout.values[i]);
    out += ") {\n";
    const auto indices = [&](const std::vector<NbaValueId>& ids) {
        out += " indices=(";
        for (std::size_t i = 0; i < ids.size(); ++i)
            out += (i == 0 ? "" : ", ") + value(ids[i]);
        out += ')';
    };
    for (const auto& item : layout.events)
        std::visit(
            [&](const auto& event) {
                using T = std::decay_t<decltype(event)>;
                if constexpr (std::is_same_v<T, NbaSlotEvent>)
                    out += "  event.slot " + slotRef(event.part);
                else if constexpr (std::is_same_v<T, NbaNamedEvent>)
                    out += "  event.named " + value(event.value);
                else {
                    out += "  event.watch " + call(event.watch);
                    if (!event.indices.empty()) indices(event.indices);
                }
                if constexpr (!std::is_same_v<T, NbaNamedEvent>)
                    out += " edge=" + std::string(edgeName(event.edge));
                if (event.guard != kNone) out += " iff=" + call(event.guard);
                out += '\n';
            },
            item);
    for (const auto& item : layout.targets)
        std::visit(
            [&](const auto& target) {
                using T = std::decay_t<decltype(target)>;
                if constexpr (std::is_same_v<T, NbaStringCharTarget>) {
                    out += "  write.str.char " + (target.slot != kNone
                                                      ? "%s" + std::to_string(target.slot.index())
                                                      : value(target.reference));
                    if (!target.dims.empty()) out += " shape=" + dimsText(target.dims).substr(1);
                    indices(target.indices);
                    out += " position=" + value(target.position) + " value=" + value(target.value) +
                           "\n";
                    return;
                }
                if constexpr (std::is_same_v<T, NbaTriggerTarget>)
                    out += "  trigger";
                else if constexpr (std::is_same_v<T, NbaSlotTarget>)
                    out += "  write.slot " + slotRef(target.part);
                else if constexpr (std::is_same_v<T, NbaElementTarget>)
                    out += "  write.elem %s" + std::to_string(target.slot.index());
                else if constexpr (std::is_same_v<T, NbaBitsTarget>)
                    out += "  write.bits " + slotRef(target.parent);
                else if constexpr (std::is_same_v<T, NbaRefTarget>)
                    out += "  write.ref " + value(target.reference);
                else
                    out += "  write.ref.bits " + value(target.reference);
                if constexpr (std::is_same_v<T, NbaElementTarget> ||
                              std::is_same_v<T, NbaBitsTarget>)
                    indices(target.indices);
                if constexpr (std::is_same_v<T, NbaBitsTarget> ||
                              std::is_same_v<T, NbaRefBitsTarget>)
                    out += " position=" + value(target.position);
                if constexpr (std::is_same_v<T, NbaRefTarget> ||
                              std::is_same_v<T, NbaRefBitsTarget>) {
                    out +=
                        " leaf=" + std::to_string(target.leaf) + " type=" + toString(target.target);
                    if (!target.dims.empty()) {
                        out += " shape=" + dimsText(target.dims).substr(1);
                        indices(target.indices);
                    }
                }
                if constexpr (std::is_same_v<T, NbaRefBitsTarget>)
                    if (target.windowWidth != 0)
                        out += " parent=" + std::to_string(target.windowLsb) + "+" +
                               std::to_string(target.windowWidth);
                out += " value=" + value(target.value) + "\n";
            },
            item);
    return out + "}\n";
}

std::string typeEntryText(const Design& d, const TypeEntry& t) {
    std::string out = std::string(kindName(t.kind)) + " " + quoted(t.name);
    if (t.value.kind != TypeKind::Void) out += " : " + toString(t.value);
    if (t.kind == TypeEntryKind::Array) out += " elem=" + typeRef(t.element) + dimsText(t.dims);
    if (t.kind == TypeEntryKind::Queue) out += " capacity=" + std::to_string(t.maxElements);
    if (t.fixedSize != 0) out += " size=" + std::to_string(t.fixedSize);
    if (t.userDefault) out += " user-default";
    if (t.elementDefault != kNone)
        out += " default=" + (t.elementDefault.index() < d.constants.size()
                                  ? constantText(d.constant(t.elementDefault))
                                  : std::string("?"));
    if (t.kind == TypeEntryKind::Udp) {
        out += " inputs=" + std::to_string(t.inputs);
        if (t.sequential) out += " seq init=" + std::string(1, t.initial);
        out += " {";
        for (std::size_t i = 0; i < t.rows.size(); ++i) {
            const UdpRow& r = t.rows[i];
            const std::string row = r.inputs +
                                    (r.state != 0 ? std::string(" : ") + r.state : std::string()) +
                                    " : " + r.output;
            out += (i == 0 ? " " : ", ") + quoted(row);
        }
        out += " }";
    }
    if (t.kind == TypeEntryKind::Enum) {
        out += " {";
        for (std::size_t i = 0; i < t.items.size(); ++i) {
            const EnumItem& item = t.items[i];
            out += (i == 0 ? " " : ", ") + quoted(item.name) + " = " +
                   (item.value.index() < d.constants.size() ? constantText(d.constant(item.value))
                                                            : "?");
        }
        out += " }";
    } else if (!t.fields.empty()) {
        const bool packed = t.kind != TypeEntryKind::UnpackedStruct;
        out += " {";
        for (std::size_t i = 0; i < t.fields.size(); ++i) {
            const Field& f = t.fields[i];
            out += (i == 0 ? " " : ", ") + quoted(f.name);
            if (packed)
                out +=
                    " [" + std::to_string(f.lsb + f.width - 1) + ":" + std::to_string(f.lsb) + "]";
            if (f.type != kNone) out += " " + typeRef(f.type);
        }
        out += " }";
    }
    return out;
}

}  // namespace

std::string constantText(const Constant& c) {
    if (isContainer(c.type)) return "empty";
    if (c.type.kind == TypeKind::VirtualInterface) return std::to_string(c.aWords.at(0));
    if (c.type.kind == TypeKind::Chandle || c.type.kind == TypeKind::Event || isClass(c.type))
        return "null";
    if (c.type.kind == TypeKind::String) return quoted(c.bytes);
    if (c.type.kind == TypeKind::Real || c.type.kind == TypeKind::ShortReal) {
        const std::uint64_t bits = c.aWords.empty() ? 0 : c.aWords[0];
        std::array<char, 64> buf{};
        std::to_chars_result r{};
        if (c.type.kind == TypeKind::Real) {
            r = std::to_chars(buf.data(), buf.data() + buf.size(), std::bit_cast<double>(bits));
        } else {
            r = std::to_chars(buf.data(), buf.data() + buf.size(),
                              std::bit_cast<float>(static_cast<std::uint32_t>(bits)));
        }
        return std::string(buf.data(), r.ptr);
    }
    if (!isIntegral(c.type)) return "?";
    const std::uint32_t w = c.type.width;
    bool hasXz = false;
    for (std::uint32_t i = 0; i < w && !hasXz; ++i)
        hasXz = bitOf(c.bWords, i);
    std::string digits;
    if (!hasXz) {
        static constexpr char kHex[] = "0123456789abcdef";
        for (std::uint32_t i = 0; i < w; i += 4) {
            unsigned v = 0;
            for (std::uint32_t k = 0; k < 4 && i + k < w; ++k)
                v |= (bitOf(c.aWords, i + k) ? 1U : 0U) << k;
            digits.insert(digits.begin(), kHex[v]);
        }
        return std::to_string(w) + "'h" + digits;
    }
    for (std::uint32_t i = 0; i < w; ++i) {
        const bool a = bitOf(c.aWords, i);
        const bool b = bitOf(c.bWords, i);
        digits.insert(digits.begin(), b ? (a ? 'x' : 'z') : (a ? '1' : '0'));
    }
    return std::to_string(w) + "'b" + digits;
}

std::string patternLayoutText(const Design& d, const PatternLayout& p) {
    using Kind = PatternLayout::Kind;
    std::string out;
    switch (p.kind) {
        case Kind::Integral: out = "integral"; break;
        case Kind::Real: out = "real"; break;
        case Kind::String: out = "string"; break;
        case Kind::Enumeration: out = "enum"; break;
        case Kind::Record: out = "record"; break;
        case Kind::PackedRecord: out = "packed-record"; break;
        case Kind::Array: out = "array"; break;
        case Kind::Union: out = "union"; break;
        case Kind::PackedUnion: out = "packed-union"; break;
        case Kind::TaggedUnion: out = "tagged-union"; break;
        case Kind::Container: out = "container"; break;
        case Kind::Handle: out = "handle"; break;
        case Kind::Tagged: out = "tagged"; break;
        case Kind::PackedTagged: out = "packed-tagged"; break;
        case Kind::Overlay: out = "overlay"; break;
    }
    if (p.value != voidType()) out += " " + toString(p.value);
    if (p.element != kNone) out += " !p" + std::to_string(p.element.index());
    if (p.kind == Kind::Array) out += " count=" + std::to_string(p.count);
    if (!p.tag.empty()) out += " tag=" + quoted(p.tag) + (p.tagEscaped ? " escaped" : "");
    for (const auto& e : p.enumerators) {
        out += " enum " + quoted(e.name) + (e.escaped ? " escaped=" : "=");
        out +=
            e.value.index() < d.constants.size() ? constantText(d.constants[e.value.index()]) : "?";
    }
    for (const auto& m : p.members) {
        out += " member " + quoted(m.name) + (m.escaped ? " escaped:" : ":");
        out += m.layout == kNone
                   ? std::string("void")
                   : "!p" + std::to_string(m.layout.index()) + "@" + std::to_string(m.lsb);
    }
    return out;
}

namespace {
std::string variableText(ForeignVariableKind kind) {
    static constexpr std::array<const char*, 17> names{
        "",        "logic",   "bit",          "byte",         "shortint",           "int",
        "longint", "integer", "time",         "real",         "shortreal",          "enum",
        "struct",  "union",   "packed array", "interconnect", "interconnect vector"};
    const auto i = static_cast<std::size_t>(kind);
    return i == 0 || i >= names.size() ? std::string{} : std::string(" var ") + names[i];
}
}  // namespace
std::string toText(const Design& d) {
    std::string out = "; sir format 0\n";
    out += "precision " + timeExponentText(d.timePrecision) + "\n";
    if (d.delayMember != 0)
        out += std::string("delays ") + (d.delayMember < 0 ? "min" : "max") + "\n";
    // The delays of an object as minimum:typical:maximum, and its row.
    const auto choices = [](const char* word, const std::vector<DelayChoice>& delays) {
        std::string text;
        for (const auto& one : delays)
            text += (text.empty() ? std::string(" ") + word + "=(" : ",") +
                    std::to_string(one.min) + ":" + std::to_string(one.typ) + ":" +
                    std::to_string(one.max);
        return text.empty() ? text : text + ")";
    };
    const auto objectText = [](std::uint32_t row) {
        return row == UINT32_MAX ? std::string() : " object=" + std::to_string(row);
    };
    for (std::size_t i = 0; i < d.sources.size(); ++i)
        out += "source " + std::to_string(i) + " " + quoted(d.sources[i]) + "\n";
    for (const auto& object : d.foreignObjects) {
        out +=
            "foreign.object " + quoted(object.name) + " scope " + quoted(object.scope) + " leaf " +
            quoted(object.leafName) + " kind " +
            std::to_string(static_cast<unsigned>(object.scopeKind)) + " " +
            (object.slot == kNone ? "-" : "%s" + std::to_string(object.slot.index())) + " bounds " +
            std::to_string(object.left) + ":" + std::to_string(object.right) + " scale " +
            std::to_string(object.scale.unit) + ":" + std::to_string(object.scale.precision) +
            " loc " + std::to_string(object.location.file) + ":" +
            std::to_string(object.location.line) + ":" + std::to_string(object.location.column) +
            (object.integer  ? " integer"
             : object.scalar ? " scalar"
                             : " vector") +
            variableText(object.variable) + (object.cell ? " cell" : "") +
            (object.automatic ? " automatic" : "") + (object.expanded ? " expanded" : "") +
            (object.throughPort ? " through-port" : "") +
            (object.parameter == kNone
                 ? ""
                 : " parameter #c" + std::to_string(object.parameter.index())) +
            (object.localParameter ? " local" : "") + (object.netWritable ? " net-write\n" : "\n");
        if (const auto& udp = object.udp)
            out += "foreign.udp " + quoted(object.name) + " process @" +
                   std::to_string(udp->process.index()) + " state %s" +
                   std::to_string(udp->state.index()) + " driver " + slotRef(udp->driver) + "\n";
        if (!object.generateArray.empty())
            out += "foreign.generate " + quoted(object.generateArray) + " index " +
                   std::to_string(object.generateIndex) + " " + quoted(object.name) + "\n";
        if (isInterconnect(object)) {
            out += "foreign.places " + quoted(object.name);
            for (const auto& dim : object.dims)
                out += " [" + std::to_string(dim.left) + ":" + std::to_string(dim.right) + "]";
            for (const auto& place : object.places)
                out += " " + std::to_string(place.element) + "." + std::to_string(place.lsb) + "=" +
                       slotRef(place.bits);
            out += '\n';
        }
        if (!object.members.empty()) {
            out += "foreign.members " + quoted(object.name);
            if (object.containers != 0) out += " in " + std::to_string(object.containers);
            for (const auto& dim : object.dims)
                out += " [" + std::to_string(dim.left) + ":" + std::to_string(dim.right) + "]";
            for (const auto member : object.members)
                out += member == UINT32_MAX ? std::string(" -")
                                            : " " + quoted(member < d.foreignObjects.size()
                                                               ? d.foreignObjects[member].leafName
                                                               : std::string("?"));
            out += '\n';
        }
        for (const auto& attribute : object.attributes)
            out += "foreign.attribute " + quoted(object.name) + " " + quoted(attribute.name) +
                   " #c" + std::to_string(attribute.value.index()) + "\n";
        for (const auto& port : object.ports)
            out += "foreign.port " + quoted(object.name) + " " + quoted(port.name) + " index " +
                   std::to_string(port.index) + " direction " +
                   std::to_string(static_cast<unsigned>(port.direction)) + " width " +
                   std::to_string(port.width) + "\n";
    }
    for (const auto& argument : d.foreignArguments)
        out += "foreign.argument site " + std::to_string(argument.site) + " index " +
               std::to_string(argument.argument) + " bounds " + std::to_string(argument.left) +
               ":" + std::to_string(argument.right) +
               (argument.integer  ? " integer"
                : argument.scalar ? " scalar"
                                  : " vector") +
               variableText(argument.variable) + (argument.partSelect ? " part-select" : "") + "\n";
    for (std::size_t i = 0; i < d.objectModel.size(); ++i) {
        const auto& row = d.objectModel[i];
        const auto reference = [&](const char* word, std::uint32_t target) {
            if (target != UINT32_MAX) out += word + std::to_string(target);
        };
        out += "foreign.model " + std::to_string(i) + " type " + std::to_string(row.type);
        if (!row.declared.empty()) out += " declared " + quoted(row.declared);
        if (!row.name.empty()) out += " name " + quoted(row.name);
        reference(" scope ", row.scope);
        reference(" reads ", row.reads);
        reference(" site ", row.site);
        for (const auto process : row.overrides)
            out += " override " + std::to_string(process.index());
        if (row.value != kNone) out += " value #c" + std::to_string(row.value.index());
        if (row.evaluator != kNone)
            out += " evaluator @" + std::to_string(row.evaluator.index()) +
                   (row.temporary != kNone ? " %t" + std::to_string(row.temporary.index()) : "");
        if (row.effects) out += " effects";
        out += choices("delays", row.delays);
        out += " loc " + std::to_string(row.location.file) + ":" +
               std::to_string(row.location.line) + ":" + std::to_string(row.location.column);
        for (const auto& number : row.numbers)
            out += " " + std::to_string(number.property) + "=" + std::to_string(number.value);
        for (const auto& text : row.texts)
            out += " " + std::to_string(text.property) + "=" + quoted(text.value);
        for (const auto& link : row.links) {
            out += " " + std::to_string(link.relation) + "->";
            for (std::size_t r = 0; r < link.rows.size(); ++r)
                out += (r == 0 ? "" : ",") + std::to_string(link.rows[r]);
            if (link.copies != 0) out += "*" + std::to_string(link.copies);
        }
        for (const auto& assertion : row.asserts) {
            out += " asserts " + std::to_string(assertion.site) + "(";
            for (std::size_t p = 0; p < assertion.predicates.size(); ++p)
                out += (p == 0 ? "" : ",") + (assertion.predicates[p] == UINT32_MAX
                                                  ? std::string("-")
                                                  : std::to_string(assertion.predicates[p]));
            out += ')';
        }
        out += '\n';
    }
    for (const auto& execution : d.modelExecutions) {
        out += "foreign.execution " + std::to_string(execution.row);
        const auto body = [](const Owner& owner) {
            return (owner.kind == Owner::Kind::Process ? " p" : " s") + std::to_string(owner.id);
        };
        const auto places = [&](const char* word, const std::vector<ModelPlace>& at) {
            for (const auto& place : at)
                out += word + body(place.body) + ":bb" + std::to_string(place.block.index()) + ":" +
                       (place.instr == ModelPlace::kStart ? "start" : std::to_string(place.instr));
        };
        places(" at", execution.places);
        places(" after", execution.ends);
        places(" resumes", execution.resumes);
        places(" begins", execution.begins);
        places(" calls", execution.calls);
        for (const auto& home : execution.homes)
            out += " home" + body(home.body) + ":" + std::to_string(home.variable.index());
        out += '\n';
    }
    for (const auto& one : d.modelClasses) {
        out += "foreign.class " + std::to_string(one.row) + " c" + std::to_string(one.type.index());
        const auto members = [&](const char* word, const std::vector<ModelMember>& held) {
            for (const auto& member : held)
                out += word + std::to_string(member.row) + ":" + std::to_string(member.index);
        };
        members(" field ", one.fields);
        members(" constraint ", one.constraints);
        out += '\n';
    }
    for (std::size_t i = 0; i < d.instances.size(); ++i) {
        const Instance& inst = d.instances[i];
        out += "instance " + std::to_string(i) + " " + quoted(inst.scopeName) +
               " def=" + quoted(inst.definition) +
               " parent=" + (inst.parent == kNone ? "-" : std::to_string(inst.parent.index())) +
               (inst.kind == InstanceKind::Package   ? " package"
                : inst.kind == InstanceKind::Unit    ? " unit"
                : inst.kind == InstanceKind::Program ? " program"
                : inst.kind == InstanceKind::Checker ? " checker"
                                                     : "") +
               "\n";
    }
    for (std::size_t i = 0; i < d.types.size(); ++i)
        out += "type !" + std::to_string(i) + " " + typeEntryText(d, d.types[i]) + "\n";
    for (std::size_t i = 0; i < d.classes.size(); ++i) {
        const auto& type = d.classes[i];
        out += "class !c" + std::to_string(i) + " " + quoted(type.name) +
               " scope=" + std::to_string(type.scope.index());
        if (type.base != kNone) out += " base=!c" + std::to_string(type.base.index());
        if (type.abstract) out += " abstract";
        if (type.interfaceClass) out += " interface";
        if (type.final) out += " final";
        if (type.weakTarget != kNone)
            out += " weak-target=!c" + std::to_string(type.weakTarget.index());
        if (type.constructor != kNone)
            out += " constructor=@" + std::to_string(type.constructor.index());
        out += " {" + locText(type.loc) + "\n";
        for (const auto parent : type.interfaces)
            out += "  implements !c" + std::to_string(parent.index()) + "\n";
        for (std::size_t field = 0; field < type.fields.size(); ++field) {
            const auto& member = type.fields[field];
            out += "  field " + std::to_string(field) + " " + quoted(member.name) + " : " +
                   toString(member.type) + dimsText(member.dims);
            if (member.declType != kNone) out += " type=" + typeRef(member.declType);
            if (member.constant) out += " const";
            if (member.hasInitializer) out += " initializer";
            if (member.uncopied) out += " uncopied";
            out += '\n';
        }
        for (const auto& member : type.statics)
            out += "  static " + quoted(member.name) + " -> %s" +
                   std::to_string(member.slot.index()) + "\n";
        for (std::size_t slot = 0; slot < type.virtualMethods.size(); ++slot)
            if (type.virtualMethods[slot] != kNone)
                out += "  virtual !v" + std::to_string(slot) + " -> @" +
                       std::to_string(type.virtualMethods[slot].index()) + "\n";
        out += "}\n";
    }
    for (std::size_t i = 0; i < d.virtualSlots.size(); ++i) {
        const auto& slot = d.virtualSlots[i];
        out += "virtual !v" + std::to_string(i) + " " + quoted(slot.name) + " owner=!c" +
               std::to_string(slot.declaring.index()) + " " + kindName(slot.kind);
        if (slot.mayWait) out += " may-wait";
        out += " ret=" + toString(slot.result) + " {\n";
        for (const auto& param : slot.parameters) {
            out += "  param " + std::string(directionName(param.dir)) + " : " +
                   toString(param.type) + dimsText(param.dims);
            if (param.declType != kNone) out += " type=" + typeRef(param.declType);
            if (param.refStatic) out += " ref-static";
            out += '\n';
        }
        out += "}\n";
    }
    for (std::size_t i = 0; i < d.patterns.size(); ++i)
        out += "pattern !p" + std::to_string(i) + " " + patternLayoutText(d, d.patterns[i]) + "\n";
    for (std::size_t i = 0; i < d.nbaLayouts.size(); ++i)
        out += "nba.layout !n" + std::to_string(i) + nbaLayoutText(d.nbaLayouts[i]);
    for (std::size_t i = 0; i < d.slots.size(); ++i) {
        const Slot& s = d.slots[i];
        out += "slot %s" + std::to_string(i) + " " + quoted(s.name) + " : " + toString(s.type) +
               dimsText(s.dims) + " " + kindName(s.kind) +
               " inst=" + std::to_string(s.instance.index());
        if (s.subroutine != kNone) out += " sub=@" + std::to_string(s.subroutine.index());
        if (s.declType != kNone) out += " type=" + typeRef(s.declType);
        if (s.driverOf != kNone)
            out += " driver-of=%s" + std::to_string(s.driverOf.index()) + " strength=(" +
                   std::to_string(s.strength1) + "," + std::to_string(s.strength0) + ")";
        if (s.viewOf != kNone) out += " view-of=%s" + std::to_string(s.viewOf.index());
        if (!s.driverElements.empty()) {
            out += " driver-elements=[";
            for (std::size_t k = 0; k < s.driverElements.size(); ++k) {
                if (k != 0) out += ',';
                out += std::to_string(s.driverElements[k]);
            }
            out += ']';
        }
        if (s.defaultInit) out += " default-init";
        if (s.charge != 0) out += " charge=" + std::to_string(s.charge);
        if (s.decay) out += " decay=" + std::to_string(*s.decay);
        out += slotFlags(s.flags) + "\n";
    }
    for (std::size_t i = 0; i < d.strengthNodes.size(); ++i) {
        const auto& node = d.strengthNodes[i];
        out += "strength-node !n" + std::to_string(i) + " " + slotRef(node.target) +
               " kind=" + kindName(node.kind) + " component=" + std::to_string(node.component) +
               " initial=(" + std::to_string(node.initial.lo) + "," +
               std::to_string(node.initial.hi) + ")" + locText(node.loc) + "\n";
    }
    for (std::size_t i = 0; i < d.strengthOrigins.size(); ++i) {
        const auto& origin = d.strengthOrigins[i];
        const char* kind = origin.kind == StrengthOriginKind::Process ? "process"
                           : origin.kind == StrengthOriginKind::Pull  ? "pull"
                           : origin.kind == StrengthOriginKind::Load  ? "load"
                                                                      : "supply";
        out += "strength-origin !d" + std::to_string(i) + " node=!n" + std::to_string(origin.node) +
               " kind=" + kind + " owner=" +
               (origin.owner == kNone ? "-" : "@" + std::to_string(origin.owner.index())) +
               " initial=(" + std::to_string(origin.initial.lo) + "," +
               std::to_string(origin.initial.hi) + ")" + locText(origin.loc) + "\n";
    }
    for (std::size_t i = 0; i < d.strengthEdges.size(); ++i) {
        const auto& edge = d.strengthEdges[i];
        out += "strength-edge !e" + std::to_string(i) + " nodes=(!n" + std::to_string(edge.first) +
               ",!n" + std::to_string(edge.second) + ") kind=" + strengthEdgeName(edge.kind) +
               " owner=" + (edge.owner == kNone ? "-" : "@" + std::to_string(edge.owner.index())) +
               (edge.delayed ? " delayed" : "") + locText(edge.loc) + "\n";
    }
    // P6 M7: a terminal as written, for VPI (SIR_SPEC.md 6).
    const auto written = [](const WrittenTerminal& t) {
        std::string text = t.select == TerminalSelect::Expression
                               ? std::string("expression")
                               : "%s" + std::to_string(t.declaration.index());
        if (t.select == TerminalSelect::Bit) text += "[" + std::to_string(t.index) + "]";
        if (t.select == TerminalSelect::Part) text += "[part]";
        switch (t.direction) {
            case TerminalDirection::Input: text += ":in"; break;
            case TerminalDirection::Output: text += ":out"; break;
            case TerminalDirection::InOut: text += ":inout"; break;
            case TerminalDirection::None: break;
        }
        return text;
    };
    const auto writtenList = [&](const std::vector<WrittenTerminal>& terminals) {
        std::string text = "(";
        for (std::size_t k = 0; k < terminals.size(); ++k)
            text += (k != 0 ? "," : "") + written(terminals[k]);
        return text + ")";
    };
    const auto polarityText = [](PathPolarity p) {
        return p == PathPolarity::Positive ? "+" : p == PathPolarity::Negative ? "-" : "?";
    };
    for (std::size_t i = 0; i < d.pathDeclarations.size(); ++i) {
        const auto& path = d.pathDeclarations[i];
        out += "path-declaration !q" + std::to_string(i) +
               " inst=" + std::to_string(path.instance.index()) +
               " inputs=" + writtenList(path.inputs) + " outputs=" + writtenList(path.outputs) +
               " polarity=" + polarityText(path.polarity);
        if (path.data)
            out += " data=" + written(*path.data) +
                   " data-polarity=" + polarityText(path.dataPolarity);
        if (path.connection == ModulePathConnection::Full) out += " full";
        out += path.edge == Edge::Pos    ? " edge=pos"
               : path.edge == Edge::Neg  ? " edge=neg"
               : path.edge == Edge::Both ? " edge=both"
                                         : "";
        out += path.enable == ModulePathEnable::IfNone      ? " ifnone"
               : path.enable == ModulePathEnable::Condition ? " conditional"
                                                            : "";
        out += choices("delays", path.delays) + choices("limits", path.limits) +
               objectText(path.object) + locText(path.loc) + "\n";
    }
    for (std::size_t i = 0; i < d.modulePaths.size(); ++i) {
        const auto& path = d.modulePaths[i];
        out += "module-path !p" + std::to_string(i) +
               " inst=" + std::to_string(path.instance.index()) +
               " source=" + slotRef(path.source) + " destination=" + slotRef(path.destination) +
               " functional=" + slotRef(path.functional) + " writer=@" +
               std::to_string(path.functionalOwner.index()) + " origin=!d" +
               std::to_string(path.origin.index()) + " edge=" +
               (path.edge == Edge::Pos    ? "pos"
                : path.edge == Edge::Neg  ? "neg"
                : path.edge == Edge::Both ? "both"
                                          : "any") +
               " delays=[";
        for (std::size_t k = 0; k < path.delays.size(); ++k) {
            if (k != 0) out += ',';
            out += path.delays[k] ? std::to_string(*path.delays[k]) : "overflow";
        }
        out += ']';
        if (path.connection == ModulePathConnection::Full) out += " full";
        const bool percent = path.pulseLimits == ModulePathPulseLimits::Percent;
        if (!percent || path.pulseReject != 100 || path.pulseError != 100)
            out += " pulse=(" + std::to_string(path.pulseReject) + (percent ? "%," : ",") +
                   std::to_string(path.pulseError) + (percent ? "%)" : ")");
        if (path.onDetect) out += " on-detect";
        if (path.showCancelled) out += " showcancelled";
        if (path.sourceDeclaration != kNone)
            out += " declarations=(%s" + std::to_string(path.sourceDeclaration.index()) + ",%s" +
                   std::to_string(path.destinationDeclaration.index()) + ')';
        if (path.enable != ModulePathEnable::Always)
            out += " group=" + std::to_string(path.group) +
                   (path.enable == ModulePathEnable::IfNone
                        ? " ifnone"
                        : " condition=@" + std::to_string(path.condition.index()));
        if (path.declaration != UINT32_MAX)
            out += " declaration=!q" + std::to_string(path.declaration);
        out += locText(path.loc) + "\n";
    }
    for (std::size_t i = 0; i < d.netDelays.size(); ++i) {
        const auto& row = d.netDelays[i];
        out += "net-delay !n" + std::to_string(i) + " net=%s" + std::to_string(row.net.index()) +
               " undelayed=%s" + std::to_string(row.undelayed.index()) + " relay=@" +
               std::to_string(row.relay.index()) + " origin=!d" +
               std::to_string(row.origin.index()) + " delays=[";
        for (std::size_t k = 0; k < row.delays.size(); ++k) {
            if (k != 0) out += ',';
            out += row.delays[k] ? std::to_string(*row.delays[k]) : "overflow";
        }
        out += ']' + locText(row.loc) + "\n";
    }
    for (std::size_t i = 0; i < d.timingChecks.size(); ++i) {
        const auto& check = d.timingChecks[i];
        const auto event = [&](std::string_view role, const TimingCheckEvent& e) {
            std::string text = std::string(" ") + std::string(role) + "=" + slotRef(e.terminal);
            if (e.edges != 0) text += " " + std::string(role) + "-edges=" + std::to_string(e.edges);
            if (e.condition != kNone)
                text += " " + std::string(role) + "-condition=@" +
                        std::to_string(e.condition.index()) + "/" + std::to_string(e.enable);
            return text + " " + std::string(role) + "-text=" + quoted(e.text);
        };
        out += "timing-check !c" + std::to_string(i) +
               " inst=" + std::to_string(check.instance.index()) +
               " kind=" + std::string(timingCheckName(check.kind)) +
               event("reference", check.reference);
        if (check.data.terminal.slot != kNone) out += event("data", check.data);
        out += " limits=(" + std::to_string(check.limits[0]) + "," +
               std::to_string(check.limits[1]) + ")";
        if (check.threshold != 0) out += " threshold=" + std::to_string(check.threshold);
        if (check.eventBased) out += " event-based";
        if (check.remainActive) out += " remain-active";
        if (check.timestampCondition != kNone)
            out += " timestamp-condition=@" + std::to_string(check.timestampCondition.index()) +
                   "/" + std::to_string(check.timestampEnable);
        if (check.timecheckCondition != kNone)
            out += " timecheck-condition=@" + std::to_string(check.timecheckCondition.index()) +
                   "/" + std::to_string(check.timecheckEnable);
        if (check.notifier.slot != kNone) out += " notifier=" + slotRef(check.notifier);
        if (const auto& w = check.written) {
            out += " written=(" + std::to_string(w->limits[0]) + "," +
                   std::to_string(w->limits[1]) + ") written-reference=" + written(w->reference);
            if (w->data) out += " written-data=" + written(*w->data);
            if (w->notifier) out += " written-notifier=" + written(*w->notifier);
            out += choices("written-choices", w->choices) + objectText(w->object);
        }
        if (check.referenceLine != UINT32_MAX || check.dataLine != UINT32_MAX) {
            const auto line = [](std::uint32_t l) {
                return l == UINT32_MAX ? std::string("-") : "!l" + std::to_string(l);
            };
            out += " lines=(" + line(check.referenceLine) + "," + line(check.dataLine) + ")";
        }
        if (!check.limitLocs.empty()) {
            out += " limit-at=(";
            for (std::size_t k = 0; k < check.limitLocs.size(); ++k) {
                if (k != 0) out += ',';
                out += std::to_string(check.limitLocs[k].line) + ":" +
                       std::to_string(check.limitLocs[k].column);
            }
            out += ')';
        }
        out += locText(check.loc) + "\n";
    }
    for (std::size_t i = 0; i < d.delayLines.size(); ++i) {
        const auto& line = d.delayLines[i];
        const auto slot = [](SlotId s) { return "%s" + std::to_string(s.index()); };
        out += "delay-line !l" + std::to_string(i) +
               " inst=" + std::to_string(line.instance.index()) +
               " original=" + slot(line.original) + " queue=" + slot(line.queue) +
               " delays=" + slot(line.delays) + " mask=" + slot(line.mask) +
               " delayed=" + slot(line.delayed) + locText(line.loc) + "\n";
    }
    for (std::size_t i = 0; i < d.gateDelays.size(); ++i) {
        const auto& gate = d.gateDelays[i];
        out += "gate-delay !g" + std::to_string(i) + " " + quoted(gate.name) + " " +
               quoted(gate.primitive) + " inst=" + std::to_string(gate.instance.index()) +
               " process=" + std::to_string(gate.process.index()) + " table=%s" +
               std::to_string(gate.table.index()) + (gate.delayed ? " delayed" : "");
        for (const auto& drive : gate.drives)
            out += " drives=(" + std::to_string(drive.instance.index()) + "," + quoted(drive.port) +
                   "," + std::to_string(drive.msb) + ":" + std::to_string(drive.lsb) + ")";
        out += objectText(gate.object) + locText(gate.loc) + "\n";
    }
    for (std::size_t i = 0; i < d.interconnectNets.size(); ++i) {
        const auto& net = d.interconnectNets[i];
        out += "interconnect-net !c" + std::to_string(i) + " " + slotRef(net.bit);
        for (const auto& name : net.names) {
            static constexpr std::array<const char*, 4> kinds{"net", "input", "output", "inout"};
            out += " " + std::string(kinds.at(static_cast<std::size_t>(name.direction))) + "=(" +
                   std::to_string(name.instance.index()) + "," + quoted(name.name) + "," +
                   std::to_string(name.index) + ")";
        }
        out += " sources=" + std::to_string(net.sources) + "\n";
    }
    for (std::size_t i = 0; i < d.loadPoints.size(); ++i) {
        const auto& point = d.loadPoints[i];
        out += "load-point !l" + std::to_string(i) +
               " inst=" + std::to_string(point.instance.index()) + " " + quoted(point.port) + "[" +
               std::to_string(point.index) + "] load=" + slotRef(point.load) + " net=!c" +
               std::to_string(point.net) + " origin=!d" + std::to_string(point.origin.index());
        if (point.source == kRestSource)
            out += " source=rest";
        else if (point.source != kWholeSource)
            out += " source=" + std::to_string(point.source);
        for (std::size_t k = 0; k < point.drivers.size(); ++k)
            out += (k == 0 ? " drivers=!d" : ",!d") + std::to_string(point.drivers[k].index());
        if (point.parent != kNoLoadPoint) out += " parent=!l" + std::to_string(point.parent);
        out += " reject=" + std::to_string(point.pulseReject) +
               "% error=" + std::to_string(point.pulseError) + "%" +
               (point.onDetect ? " ondetect" : "") + (point.showCancelled ? " showcancelled" : "") +
               locText(point.loc) + "\n";
    }
    for (const NameEntry& n : d.names) {
        if (n.slot.index() < d.slots.size() && n.path == d.slot(n.slot).name) continue;
        out += "alias " + quoted(n.path) + " -> %s" + std::to_string(n.slot.index()) + "\n";
    }
    for (std::size_t i = 0; i < d.subroutines.size(); ++i) {
        const Subroutine& sub = d.subroutines[i];
        out += "\nsubroutine @" + std::to_string(i) + " " + quoted(sub.name) + " " +
               kindName(sub.kind) + (sub.automatic ? " automatic" : " static") +
               (sub.mayWait ? " may-wait" : "") + " inst=" + std::to_string(sub.instance.index()) +
               " ret=" + toString(sub.returnType);
        if (sub.frameOf.kind != Owner::Kind::None) out += " frame-of=" + ownerText(sub.frameOf);
        if (sub.classOwner != kNone) {
            out += " class=!c" + std::to_string(sub.classOwner.index());
            out += sub.classRole == ClassRole::Constructor ? " constructor"
                   : sub.classRole == ClassRole::Method    ? " method"
                                                           : " static-method";
        }
        out += " {" + locText(sub.loc) + "\n";
        for (const Param& prm : sub.params) {
            out += "  param " + std::string(directionName(prm.dir)) + " " + quoted(prm.name) +
                   " : " + toString(prm.type) + " -> " +
                   (prm.slot != kNone ? "%s" + std::to_string(prm.slot.index())
                                      : "%f" + std::to_string(prm.frameVar.index())) +
                   (prm.refStatic ? " ref-static" : "") + "\n";
        }
        out += activationText(sub.activation) + frameText(sub.frame) + blocksText(d, sub.blocks) +
               "}\n";
    }
    for (std::size_t i = 0; i < d.processes.size(); ++i) {
        const Process& p = d.processes[i];
        out += "\nprocess @" + std::to_string(i) + " " + quoted(p.name) +
               " kind=" + kindName(p.kind) + " inst=" + std::to_string(p.instance.index());
        if (p.parent.kind != Owner::Kind::None) out += " parent=" + ownerText(p.parent);
        if (p.armBeforeStart) out += " arm-before-start";
        if (!p.triggers.empty()) {
            out += " trigger=";
            for (std::size_t k = 0; k < p.triggers.size(); ++k) {
                const Trigger& t = p.triggers[k];
                if (k != 0) out += ',';
                out += std::string(edgeName(t.edge)) + "(";
                out += t.watch == kNone ? slotRef(t.range)
                                        : "watch @" + std::to_string(t.watch.index());
                out += t.twoState ? " two-state)" : t.triggered ? " triggered)" : ")";
                if (t.guard != kNone) out += " iff @" + std::to_string(t.guard.index());
            }
        }
        if (!p.implicitContainers.empty()) {
            out += " implicit-container=";
            for (std::size_t k = 0; k < p.implicitContainers.size(); ++k) {
                const auto& binding = p.implicitContainers[k];
                out += (k == 0 ? "%s" : ",%s") + std::to_string(binding.slot.index()) + ":!t" +
                       std::to_string(binding.type.index());
            }
        }
        if (!p.strengthTriggers.empty()) {
            out += " strength-trigger=";
            for (std::size_t k = 0; k < p.strengthTriggers.size(); ++k)
                out += (k == 0 ? "" : ",") + slotRef(p.strengthTriggers[k]);
        }
        if (!p.strengthWrites.empty()) {
            out += " strength-writes=";
            for (std::size_t k = 0; k < p.strengthWrites.size(); ++k)
                out += (k == 0 ? "!d" : ",!d") + std::to_string(p.strengthWrites[k].index());
        }
        if (!p.strengthEdgeWrites.empty()) {
            out += " strength-edge-write=";
            for (std::size_t k = 0; k < p.strengthEdgeWrites.size(); ++k)
                out += (k == 0 ? "!e" : ",!e") + std::to_string(p.strengthEdgeWrites[k].index());
        }
        if (!p.writes.empty()) {
            out += " writes=";
            for (std::size_t k = 0; k < p.writes.size(); ++k)
                out += (k == 0 ? "" : ",") + slotRef(p.writes[k]);
        }
        if (!p.through.empty()) {
            out += " through=";
            for (std::size_t k = 0; k < p.through.size(); ++k)
                out += (k == 0 ? "" : ",") + slotRef(p.through[k]);
        }
        // What a cont process drives, when it is not all it writes (SIR_SPEC.md
        // 9); no other process drives.
        if (p.kind == ProcessKind::Cont ? p.drives != p.writes : !p.drives.empty()) {
            out += " drives=";
            for (std::size_t k = 0; k < p.drives.size(); ++k)
                out += (k == 0 ? "" : ",") + slotRef(p.drives[k]);
        }
        out += " {" + locText(p.loc) + "\n" + activationText(p.activation) + frameText(p.frame) +
               blocksText(d, p.blocks) + "}\n";
    }
    return out;
}

}  // namespace kirimasim::sir
