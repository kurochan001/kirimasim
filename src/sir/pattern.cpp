// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/pattern.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace kirimasim::sir {
namespace {
using Kind = PatternLayout::Kind;
bool tagged(Kind k) { return k == Kind::Tagged || k == Kind::PackedTagged; }
bool packed(Kind k) {
    return k == Kind::PackedRecord || k == Kind::PackedUnion || k == Kind::PackedTagged;
}
bool record(Kind k) {
    return k == Kind::Record || k == Kind::Union || k == Kind::Tagged || k == Kind::Overlay ||
           packed(k);
}
bool columns(Kind k) { return k == Kind::Record || k == Kind::Tagged; }
bool oneValue(Kind k) {
    return k == Kind::Integral || k == Kind::Real || k == Kind::String || k == Kind::Enumeration ||
           k == Kind::Container || k == Kind::Handle || k == Kind::Overlay || packed(k);
}
bool nameOk(const std::string& s, bool escaped) {
    if (s.empty()) return false;
    const auto first = [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    if (!escaped && !first(static_cast<unsigned char>(s.front()))) return false;
    for (const unsigned char c : s)
        if (c < 33 || c > 126 || (!escaped && !first(c) && c != '$' && (c < '0' || c > '9')))
            return false;
    return true;
}
// Columns of one record: the same kind and the same keys.
bool sameContainer(const Design& d, const Type& a, const Type& b) {
    return a.kind == b.kind && a.width == 0 && a.detail.index() < d.types.size() &&
           b.detail.index() < d.types.size() &&
           (a.kind != TypeKind::Assoc ||
            d.types[a.detail.index()].keyParts == d.types[b.detail.index()].keyParts);
}
// One column per leaf of a record in a container (SIR_SPEC 4.2, 5.9).
// A fixed row consumes one cell. The type table checks its bounds,
// state and total width separately.
struct RecordLeaf {
    Type type;
    std::uint64_t count = 0;
    /// The containers between the column's own and the leaf, outermost first.
    std::vector<Type> around;
    Type cellType() const {
        if (count == 0) return type;
        const auto width = static_cast<std::uint32_t>(count * type.width);
        return isFourState(type) ? u4(width) : u2(width);
    }
    bool matches(const Design& d, const TypeEntry& outermost) const {
        const auto* innermost = &outermost;
        for (const auto& level : around) {
            const auto& at = innermost->value;
            if (innermost->fixedRow || !sameContainer(d, at, level)) return false;
            innermost = &d.types[at.detail.index()];
        }
        const auto& column = *innermost;
        if (column.kind == TypeEntryKind::Assoc) return column.value == cellType();
        if (count == 0) return !column.fixedRow && column.value == type;
        return column.fixedRow && column.fixedRow->leaf == type && type.width != 0 &&
               count == column.value.width / type.width && column.value.width % type.width == 0;
    }
};
// A nested fixed member still occupies exactly one column. Check both
// cycles and size arithmetic before the verifier has visited every layout.
RecordLeaf fixedLeaf(const Design& d, PatternId id) {
    std::uint64_t count = 1;
    for (std::size_t depth = 0; depth < d.patterns.size() && id.index() < d.patterns.size();
         ++depth) {
        const auto& p = d.patterns[id.index()];
        if (p.kind != Kind::Array) {
            if (!oneValue(p.kind) || !isIntegral(p.value) || p.value.width == 0 ||
                count > UINT32_MAX / p.value.width)
                break;
            return {p.value, count};
        }
        if (!p.count || count > UINT32_MAX / p.count) break;
        count *= p.count;
        id = p.element;
    }
    return {voidType()};
}
/// Whether a layout shows one element of a container: a value of its type, or
/// the fixed-size array that the descriptor says it is.
bool showsElement(const Design& d, const TypeEntry& t, PatternId element) {
    const auto& p = d.patterns[element.index()];
    if (p.kind != Kind::Array) return oneValue(p.kind) && p.value == t.value;
    const auto leaf = fixedLeaf(d, element);
    return t.kind == TypeEntryKind::Assoc && t.fixedRow && leaf.count != 0 &&
           leaf.type == t.fixedRow->leaf && leaf.cellType() == t.value;
}
std::vector<RecordLeaf> recordLeaves(const Design& d, PatternId id) {
    struct Work {
        PatternId id;
        std::vector<Type> around;
    };
    std::vector<RecordLeaf> leaves;
    std::vector<Work> stack{{id, {}}};
    // A bound on the steps, so that a cyclic layout, reported apart, ends.
    for (std::size_t steps = 0; !stack.empty(); ++steps) {
        if (steps > (std::size_t{1} << 20)) return {};
        auto [at, around] = std::move(stack.back());
        stack.pop_back();
        if (at.index() >= d.patterns.size()) return {};
        const auto& p = d.patterns[at.index()];
        if (columns(p.kind)) {
            if (p.kind == Kind::Tagged) leaves.push_back({patternTagType(p), 0, around});
            for (auto i = p.members.rbegin(); i != p.members.rend(); ++i)
                if (!tagged(p.kind) || i->layout != kNone) stack.push_back({i->layout, around});
            continue;
        }
        if (p.kind == Kind::Container && patternOfColumns(d, p.element)) {
            if (around.size() > d.patterns.size()) return {};
            around.push_back(p.value);
            stack.push_back({p.element, std::move(around)});
            continue;
        }
        if (p.kind == Kind::Array) {
            auto leaf = fixedLeaf(d, at);
            if (leaf.count == 0) return {};
            leaf.around = std::move(around);
            leaves.push_back(std::move(leaf));
            continue;
        }
        if (!oneValue(p.kind)) return {};
        leaves.push_back({p.value, 0, std::move(around)});
    }
    return leaves;
}
// The single values of a layout in their order, those of a record's members
// and of an array's elements in turn; empty when one is not `part` of what is
// looked for.
template <class Part>
std::vector<Type> partsInOrder(const Design& d, PatternId id, const Part& part) {
    constexpr std::size_t kMost = std::size_t{1} << 20;
    std::vector<Type> parts;
    std::vector<PatternId> stack{id};
    // A bound on the steps, so that a cyclic layout, reported apart, ends.
    for (std::size_t steps = 0; !stack.empty(); ++steps) {
        const auto at = stack.back();
        stack.pop_back();
        if (steps > kMost || at.index() >= d.patterns.size()) return {};
        const auto& p = d.patterns[at.index()];
        if (p.kind == Kind::Record) {
            for (auto i = p.members.rbegin(); i != p.members.rend(); ++i)
                stack.push_back(i->layout);
        } else if (p.kind == Kind::Array) {
            if (p.count > kMost - std::min(kMost, stack.size())) return {};
            stack.insert(stack.end(), static_cast<std::size_t>(p.count), p.element);
        } else if (oneValue(p.kind) && part(p.value)) {
            parts.push_back(p.value);
        } else
            return {};
    }
    return parts;
}
std::vector<PatternId> children(const PatternLayout& layout) {
    std::vector<PatternId> result;
    if (record(layout.kind))
        for (const auto& member : layout.members) {
            if (tagged(layout.kind) && member.layout == kNone) continue;
            result.push_back(member.layout);
        }
    else if (layout.kind == Kind::Array || layout.kind == Kind::TaggedUnion ||
             layout.kind == Kind::Container)
        result.push_back(layout.element);
    return result;
}
}  // namespace

std::uint32_t patternTagWidth(const PatternLayout& layout) {
    return layout.members.empty()
               ? 0
               : static_cast<std::uint32_t>(std::bit_width(layout.members.size() - 1));
}

Type patternTagType(const PatternLayout& layout) {
    return u4(std::max(1U, patternTagWidth(layout)));
}

bool patternOfColumns(const Design& d, PatternId element) {
    // A bound on the steps, so that a cyclic layout, reported apart, ends.
    for (std::size_t depth = 0; depth <= d.patterns.size(); ++depth) {
        if (element.index() >= d.patterns.size()) return false;
        const auto& p = d.patterns[element.index()];
        if (p.kind != Kind::Container) return columns(p.kind);
        element = p.element;
    }
    return false;
}

std::size_t patternColumns(const Design& d, PatternId element) {
    return recordLeaves(d, element).size();
}

Type patternCellType(const Design& d, PatternId id) {
    const auto& p = d.patterns[id.index()];
    return p.kind == Kind::Array ? fixedLeaf(d, id).cellType() : p.value;
}

std::vector<Type> patternKeyParts(const Design& d, PatternId id) {
    return partsInOrder(d, id, [](Type type) { return isKeyPart(type); });
}

std::uint32_t overlaidWidth(Type part) {
    if (part.kind == TypeKind::Real) return 64;
    if (part.kind == TypeKind::ShortReal) return 32;
    return isIntegral(part) ? part.width : 0;
}

std::vector<Type> patternOverlaidParts(const Design& d, const PatternLayout& overlay) {
    if (overlay.members.empty()) return {};
    return partsInOrder(d, overlay.members.front().layout,
                        [](Type type) { return overlaidWidth(type) != 0; });
}

PatternProjection projectPattern(const PatternLayout& layout) {
    std::uint64_t count = 0;
    switch (layout.kind) {
        case Kind::PackedRecord:
        case Kind::Tagged:
        case Kind::PackedTagged:
        case Kind::Record: count = layout.members.size(); break;
        case Kind::PackedUnion:
        case Kind::TaggedUnion:
        case Kind::Overlay:
        case Kind::Union: count = 1; break;
        case Kind::Array: count = layout.count; break;
        default: break;
    }
    return {oneValue(layout.kind) || layout.kind == Kind::Tagged, packed(layout.kind),
            record(layout.kind), count};
}

PatternValidation validatePatterns(const Design& d) {
    PatternValidation result;
    result.shapes.resize(d.patterns.size());
    const auto bad = [&](std::size_t i, const std::string& message) {
        result.errors.push_back({"pattern !p" + std::to_string(i), message, {}});
    };
    for (std::size_t i = 0; i < d.patterns.size(); ++i) {
        const auto& p = d.patterns[i];
        if (!record(p.kind) && !p.members.empty()) bad(i, "unexpected members");
        if (p.kind != Kind::Enumeration && !p.enumerators.empty()) bad(i, "unexpected enumerators");
        if (p.kind != Kind::Array && p.count != 0) bad(i, "unexpected array count");
        if (p.kind != Kind::TaggedUnion && (!p.tag.empty() || p.tagEscaped))
            bad(i, "unexpected tag");
        const bool element =
            p.kind == Kind::Array || p.kind == Kind::TaggedUnion || p.kind == Kind::Container;
        if (!element && p.element != kNone) bad(i, "unexpected element layout");
        if (element && p.element.index() >= d.patterns.size())
            bad(i, "element layout out of range");
        const bool primitive = p.kind == Kind::Integral || p.kind == Kind::Enumeration ||
                               p.kind == Kind::Overlay || packed(p.kind);
        if (primitive) {
            if (!isIntegral(p.value) || p.value.width == 0 || p.value.detail != kNone)
                bad(i, "integral layout needs an integral value type");
        } else if (p.kind == Kind::Real) {
            if ((p.value.kind != TypeKind::Real && p.value.kind != TypeKind::ShortReal) ||
                p.value.width != 0 || p.value.detail != kNone)
                bad(i, "real layout needs a real value type");
        } else if (p.kind == Kind::String) {
            if (p.value != Type{TypeKind::String, 0}) bad(i, "string layout needs string");
        } else if (p.kind == Kind::Container) {
            if (!isContainer(p.value) || p.value.width != 0 ||
                p.value.detail.index() >= d.types.size()) {
                bad(i, "container layout needs a valid container type");
            } else {
                const auto& t = d.types[p.value.detail.index()];
                const bool assoc = p.value.kind == TypeKind::Assoc;
                const auto want = assoc                             ? TypeEntryKind::Assoc
                                  : p.value.kind == TypeKind::Queue ? TypeEntryKind::Queue
                                                                    : TypeEntryKind::DynArray;
                if (assoc && t.keyLayout.index() >= d.patterns.size())
                    bad(i, "associative arrays need a key layout");
                if (t.kind != want) bad(i, "container descriptor kind differs");
                if (patternOfColumns(d, p.element)) {
                    // A container of records: one member container per leaf,
                    // the first described by the layout's value (SIR_SPEC.md 5.9).
                    const auto leaves = recordLeaves(d, p.element);
                    if (leaves.empty() || !leaves.front().matches(d, t))
                        bad(i, "container of records needs a container of its first leaf");
                } else if (p.element.index() < d.patterns.size() &&
                           !showsElement(d, t, p.element)) {
                    bad(i, "container element layout differs from element value type");
                }
            }
        } else if (p.kind == Kind::Handle) {
            const bool object = isClass(p.value) && p.value.object.index() < d.classes.size();
            const bool iface = p.value.kind == TypeKind::VirtualInterface &&
                               p.value.detail.index() < d.interfaces.size();
            if (!object && !iface) bad(i, "handle layout needs a class or virtual interface type");
        } else if (p.value != voidType()) {
            bad(i, "aggregate layout must not carry a scalar value type");
        }
        switch (p.kind) {
            case Kind::Integral:
            case Kind::Real:
            case Kind::String:
            case Kind::Enumeration:
            case Kind::Record:
            case Kind::PackedRecord:
            case Kind::Array:
            case Kind::Union:
            case Kind::PackedUnion:
            case Kind::TaggedUnion:
            case Kind::Container:
            case Kind::Tagged:
            case Kind::PackedTagged:
            case Kind::Overlay:
            case Kind::Handle: break;
            default: bad(i, "unknown layout kind"); break;
        }
        if ((p.kind == Kind::Union || p.kind == Kind::PackedUnion) && p.members.empty())
            bad(i, "union needs a first member");
        if (tagged(p.kind) && p.members.empty()) bad(i, "tagged union needs a member");
        if (p.kind == Kind::Overlay) {
            std::uint64_t width = 0;
            for (const auto part : patternOverlaidParts(d, p))
                width += overlaidWidth(part);
            if (p.members.size() != 1 || width == 0 || width > p.value.width)
                bad(i, "overlay needs one member of single values that fits its value");
        }
        const auto tagBits = p.kind == Kind::PackedTagged ? patternTagWidth(p) : 0;
        if (tagBits > p.value.width) bad(i, "tagged union needs a wider value");
        if (p.kind == Kind::TaggedUnion && !nameOk(p.tag, p.tagEscaped)) bad(i, "invalid tag");
        for (const auto& e : p.enumerators) {
            if (!nameOk(e.name, e.escaped)) bad(i, "invalid enumerator name");
            if (e.value.index() >= d.constants.size() ||
                d.constants[e.value.index()].type != p.value)
                bad(i, "enumerator constant needs the layout's value type");
        }
        for (const auto& m : p.members) {
            if (!nameOk(m.name, m.escaped)) bad(i, "invalid member name");
            if (tagged(p.kind) && m.layout == kNone) continue;
            if (m.layout.index() >= d.patterns.size()) {
                bad(i, "member layout out of range");
            } else if (packed(p.kind)) {
                const auto& child = d.patterns[m.layout.index()];
                if ((!isIntegral(child.value) ||
                     (child.kind != Kind::Integral && child.kind != Kind::Enumeration &&
                      !packed(child.kind))) ||
                    m.lsb > p.value.width ||
                    child.value.width > p.value.width - m.lsb - std::min(tagBits, p.value.width))
                    bad(i, "packed member needs an in-range integral layout");
            } else if (m.lsb != 0) {
                bad(i, "unpacked member has a packed offset");
            }
        }
    }
    std::vector<std::uint8_t> state(d.patterns.size(), 0);
    struct Visit {
        std::size_t id;
        std::vector<PatternId> children;
        std::size_t next = 0;
    };
    std::vector<Visit> stack;
    for (std::size_t root = 0; root < d.patterns.size(); ++root) {
        if (state[root] != 0) continue;
        state[root] = 1;
        stack.push_back({root, children(d.patterns[root])});
        while (!stack.empty()) {
            auto& at = stack.back();
            if (at.next < at.children.size()) {
                const auto child = at.children[at.next++].index();
                if (child >= d.patterns.size()) continue;
                if (state[child] == 1) bad(at.id, "cyclic layout reference");
                if (state[child] != 0) continue;
                state[child] = 1;
                stack.push_back({child, children(d.patterns[child])});
                continue;
            }
            const auto id = at.id;
            const auto& p = d.patterns[id];
            PatternShape shape{projectPattern(p).operand ? 1U : 0U, 1, p.kind == Kind::Container};
            // A container of records takes one operand per member container.
            if (p.kind == Kind::Container && patternOfColumns(d, p.element))
                shape.leaves = patternColumns(d, p.element);
            const auto add = [&](std::uint64_t& target, std::uint64_t value, std::uint64_t count) {
                const auto max = std::numeric_limits<std::uint64_t>::max();
                if (count != 0 && value > (max - target) / count) {
                    bad(id, "layout size arithmetic overflows");
                    return;
                }
                target += value * count;
            };
            if (p.kind != Kind::Container) {
                const auto n = (p.kind == Kind::Union || p.kind == Kind::PackedUnion)
                                   ? std::min<std::size_t>(1, at.children.size())
                                   : at.children.size();
                for (std::size_t j = 0; j < n; ++j) {
                    const auto child = at.children[j].index();
                    if (child >= result.shapes.size()) continue;
                    const auto count = p.kind == Kind::Array ? p.count : 1;
                    if (count != 0) shape.heap = shape.heap || result.shapes[child].heap;
                    if (!oneValue(p.kind)) add(shape.leaves, result.shapes[child].leaves, count);
                    add(shape.nodes, result.shapes[child].nodes, count);
                }
            }
            result.shapes[id] = shape;
            state[id] = 2;
            stack.pop_back();
        }
    }
    return result;
}

bool patternArguments(const Design& d, PatternId root, const std::vector<PatternShape>& shapes,
                      const std::vector<Type>& actual) {
    if (root.index() >= d.patterns.size() || root.index() >= shapes.size() ||
        shapes[root.index()].leaves != actual.size())
        return false;
    struct Work {
        PatternId id;
        std::uint64_t count;
    };
    std::vector<Work> stack{{root, 1}};
    std::size_t next = 0;
    while (!stack.empty()) {
        const auto item = stack.back();
        stack.pop_back();
        if (item.count == 0 || shapes[item.id.index()].leaves == 0) continue;
        if (item.count > 1) stack.push_back({item.id, item.count - 1});
        const auto& p = d.patterns[item.id.index()];
        if (p.kind == Kind::Container && patternOfColumns(d, p.element)) {
            // Member containers of the layout's kind, each of its leaf's type.
            for (const auto& leaf : recordLeaves(d, p.element)) {
                if (next >= actual.size()) return false;
                const auto& member = actual[next++];
                if (!sameContainer(d, member, p.value) ||
                    !leaf.matches(d, d.types[member.detail.index()]))
                    return false;
            }
        } else if (oneValue(p.kind)) {
            if (next >= actual.size() || actual[next++] != p.value) return false;
        } else if (p.kind == Kind::Array) {
            stack.push_back({p.element, p.count});
        } else if (p.kind == Kind::TaggedUnion) {
            stack.push_back({p.element, 1});
        } else if (p.kind == Kind::Union) {
            stack.push_back({p.members.front().layout, 1});
        } else {
            if (p.kind == Kind::Tagged &&
                (next >= actual.size() || actual[next++] != patternTagType(p)))
                return false;
            for (auto i = p.members.rbegin(); i != p.members.rend(); ++i)
                if (p.kind != Kind::Tagged || i->layout != kNone) stack.push_back({i->layout, 1});
        }
    }
    return next == actual.size();
}
}  // namespace kirimasim::sir
