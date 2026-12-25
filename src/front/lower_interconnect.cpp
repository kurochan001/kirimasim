// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Nets declared interconnect (6.6.8, 23.3.3.7.1, 23.3.3.7.2; SIR_SPEC.md
// 3.7). Such a net has no type and no storage of its own. What it connects,
// through ports, aliases and other nets of its kind, is one net, which has
// the type of the nets with a type among them. So once all nets are declared,
// this pass finds the bits that each interconnect net stands for, and joins
// the typed ones as an alias would.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/PortSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/ast/types/NetType.h"
#include "slang/syntax/AllSyntax.h"

namespace kirimasim::front {

bool isInterconnect(const ast::Symbol& symbol) {
    return symbol.kind == ast::SymbolKind::Net &&
           symbol.as<ast::NetSymbol>().netType.netKind == ast::NetType::Interconnect;
}

bool namesInterconnect(const ast::Expression& e) {
    // All nets of such an expression are of this kind (6.6.8).
    const ast::Type* type = &e.type->getCanonicalType();
    while (type->kind == ast::SymbolKind::FixedSizeUnpackedArrayType)
        type = &type->getArrayElementType()->getCanonicalType();
    return type->isUntypedType();
}

namespace {

/// Where an instance is in the array that declares it: how many follow it to
/// the right, and how many there are (28.3.6).
std::pair<std::uint64_t, std::uint64_t> arrayPlace(const ast::Symbol& instance) {
    std::uint64_t position = 0, count = 1;
    const ast::Symbol* inner = &instance;
    for (const auto* scope = instance.getParentScope(); scope != nullptr;) {
        const auto* array = scope->asSymbol().as_if<ast::InstanceArraySymbol>();
        if (array == nullptr) break;
        const auto at = static_cast<std::uint64_t>(std::ranges::find(array->elements, inner) -
                                                   array->elements.begin());
        // The elements come from the lower bound of the range up.
        const bool falls = array->range.left >= array->range.right;
        position += (falls ? at : array->elements.size() - 1 - at) * count;
        count *= array->elements.size();
        inner = array;
        scope = array->getParentScope();
    }
    return {position, count};
}

/// The type of one element of a declaration with unpacked dimensions, and how
/// many elements it has.
std::pair<const ast::Type*, std::uint32_t> elementsOf(const ast::Type& declared) {
    const ast::Type* type = &declared;
    std::uint64_t count = 1;
    while (type->getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        count *= type->getFixedRange().width();
        type = type->getArrayElementType();
    }
    return {type, static_cast<std::uint32_t>(count)};
}

}  // namespace

/// The interconnect nets of a design, and what they connect.
class Lowerer::Interconnects {
public:
    explicit Interconnects(Lowerer& lowerer) : lowerer_(lowerer) {}

    void resolve(const ast::RootSymbol& root) {
        root.visit(ast::makeVisitor(
            [&](auto& visitor, const ast::GenerateBlockSymbol& block) {
                if (!block.isUninstantiated) visitor.visitDefault(block);
            },
            [&](auto& visitor, const ast::InstanceSymbol& instance) {
                for (const auto* connection : instance.getPortConnections())
                    guarded(instance, [&] { port(instance, *connection); });
                visitor.visitDefault(instance);
            },
            [&](auto&, const ast::NetAliasSymbol& alias) {
                guarded(alias, [&] { aliased(alias); });
            },
            [&](auto&, const ast::PrimitiveInstanceSymbol& gate) {
                guarded(gate, [&] { terminals(gate); });
            }));
        for (const auto* symbol : lowerer_.interconnectNets_)
            static_cast<void>(net(*symbol));
        size();
        joinLeaves();
        findTyped();
        if (lowerer_.numErrors_ != 0) return;
        for (const auto& value : values_)
            lowerer_.interconnectPorts_.emplace(value.connection, typedBits(value.parts));
        for (const auto& terminal : terminals_)
            lowerer_.interconnectTerminals_.emplace(std::pair{terminal.gate, terminal.expression},
                                                    typedBits(terminal.parts).front());
        delays();
        names();
    }

private:
    /// One element of a declaration: a value without a type, or, with packed
    /// dimensions, a vector of them.
    struct Cell {
        const ast::NetSymbol* net = nullptr;
        std::uint32_t ordinal = 0;
        std::uint64_t width = 0;  ///< 0 while nothing tells it.
        bool whole = false;       ///< One net of a user-defined nettype.
        std::uint32_t firstLeaf = 0;
    };
    struct Net {
        std::uint32_t firstCell = 0, cells = 1;
        const ast::Type* packed = nullptr;  ///< Of the packed dimensions, if any.
    };
    /// A cell, or some bits of one.
    struct Part {
        std::uint32_t cell = 0;
        const ast::Type* type = nullptr;  ///< Of the bits; none: all of a cell without dimensions.
        std::uint64_t lsb = 0;
    };
    using Parts = std::vector<Part>;  ///< From the left.
    /// One value of a connection: parts of interconnect nets on one side, and
    /// on the other such parts too, or a value of a type.
    struct Link {
        Parts parts, others;
        std::uint64_t width = 0;  ///< Of the value with a type.
        bool whole = false;       ///< A net of a nettype.
        slang::SourceLocation at;
    };
    /// The nets with a type of one connection, and the parts that they meet.
    struct Typed {
        Parts parts;
        std::vector<sir::SlotRange> bits;
        std::vector<std::uint32_t> nets;      ///< Of a nettype.
        bool elements = false;                ///< An array, whose elements the parts are.
        const ast::NetSymbol* net = nullptr;  ///< The net that they are all of, if one.
        const ast::Type* type = nullptr;
        slang::SourceLocation at;
    };
    /// An input port that an expression is connected to, which is a continuous
    /// assignment (23.3.3.2).
    struct Value {
        const ast::PortConnection* connection = nullptr;
        Parts parts;
    };
    struct Terminal {
        const ast::PrimitiveInstanceSymbol* gate = nullptr;
        const ast::Expression* expression = nullptr;
        Parts parts;
    };

    Lowerer& lowerer_;
    std::map<const ast::NetSymbol*, Net> nets_;
    std::vector<Cell> cells_;
    std::vector<Link> links_;
    std::vector<Typed> typed_;
    std::vector<Value> values_;
    std::vector<Terminal> terminals_;
    /// For each bit of a cell, or whole cell of a nettype, one it is the same
    /// as; and for a root of these, its bit or net with a type.
    std::vector<std::uint32_t> same_;
    std::map<std::uint32_t, std::vector<sir::SlotRange>> bitsOf_;
    std::map<std::uint32_t, std::uint32_t> netOf_;
    /// The slots that whole nets have.
    std::map<sir::SlotId, InterconnectView> views_;
    /// The type of what is one, by the roots of its bits.
    std::map<std::vector<std::uint32_t>, const ast::Type*> types_;

    template <typename F> static void guarded(F&& lower) {
        try {
            lower();
        } catch (const Unsupported&) {
            return;  // reported
        }
    }
    /// The same for a member, where the constants of its selects are found:
    /// slang keeps none for a select without a type.
    template <typename F> void guarded(const ast::Symbol& member, F&& lower) {
        const auto outside = std::exchange(lowerer_.evalSymbol_, &member);
        guarded(std::forward<F>(lower));
        lowerer_.evalSymbol_ = outside;
    }

    // --- The parts that an expression names ----------------------------------

    const Net& net(const ast::NetSymbol& symbol) {
        const auto [at, added] = nets_.try_emplace(&symbol);
        if (!added) return at->second;
        auto& row = at->second;
        row.firstCell = static_cast<std::uint32_t>(cells_.size());
        row.cells = elementsOf(symbol.getType()).second;
        // slang checks the packed dimensions, and its type has none.
        const auto* syntax = symbol.getDeclaredType()->getTypeSyntax();
        if (const auto* implicit =
                syntax == nullptr ? nullptr : syntax->as_if<slang::syntax::ImplicitTypeSyntax>();
            implicit != nullptr && !implicit->dimensions.empty()) {
            const auto& scope = *symbol.getParentScope();
            const ast::ASTContext context(scope, ast::LookupLocation::before(symbol));
            row.packed = &scope.getCompilation().getType(*implicit, context);
        }
        for (std::uint32_t k = 0; k < row.cells; ++k)
            cells_.push_back(
                {&symbol, k, row.packed == nullptr ? 0 : row.packed->getBitWidth(), false, 0});
        return row;
    }

    Parts partsOf(const ast::NetSymbol& symbol) {
        const auto& row = net(symbol);
        Parts parts;
        for (std::uint32_t k = 0; k < row.cells; ++k)
            parts.push_back({row.firstCell + k, row.packed, 0});
        return parts;
    }

    Parts partsOf(const ast::Expression& e) {
        const auto sl = e.sourceRange.start();
        const auto other = [&]() -> Parts {
            lowerer_.unsupported(sl, "an interconnect net in an expression of this form");
        };
        switch (e.kind) {
            case ast::ExpressionKind::NamedValue:
            case ast::ExpressionKind::HierarchicalValue: {
                const auto& symbol = e.as<ast::ValueExpressionBase>().symbol;
                return isInterconnect(symbol) ? partsOf(symbol.as<ast::NetSymbol>()) : other();
            }
            case ast::ExpressionKind::Conversion:
                return partsOf(e.as<ast::ConversionExpression>().operand());
            case ast::ExpressionKind::Concatenation: {
                Parts parts;
                for (const auto* operand : e.as<ast::ConcatenationExpression>().operands())
                    for (const auto& part : partsOf(*operand))
                        parts.push_back(part);
                return parts;
            }
            case ast::ExpressionKind::ElementSelect: {
                const auto& select = e.as<ast::ElementSelectExpression>();
                const auto at = lowerer_.constInt(select.selector());
                return at ? selected(partsOf(select.value()), select.value(), *at, *at, true, sl)
                          : other();
            }
            case ast::ExpressionKind::RangeSelect: {
                const auto& select = e.as<ast::RangeSelectExpression>();
                const auto first = lowerer_.constInt(select.left());
                auto last = lowerer_.constInt(select.right());
                if (!first || !last) return other();
                if (select.getSelectionKind() != ast::RangeSelectionKind::Simple)
                    last = select.getSelectionKind() == ast::RangeSelectionKind::IndexedUp
                               ? *first + *last - 1
                               : *first - *last + 1;
                return selected(partsOf(select.value()), select.value(), *first, *last, false, sl);
            }
            default: return other();
        }
    }

    Parts selected(Parts from, const ast::Expression& value, std::int64_t first, std::int64_t last,
                   bool element, slang::SourceLocation sl) {
        const auto outside = [&](const slang::ConstantRange& range) {
            if (range.containsPoint(static_cast<std::int32_t>(first)) &&
                range.containsPoint(static_cast<std::int32_t>(last)))
                return;
            lowerer_.unsupported(sl, "an element that the interconnect net does not have");
        };
        const auto place = [](const slang::ConstantRange& range, std::int64_t index) {
            return static_cast<std::size_t>(range.left <= range.right ? index - range.left
                                                                      : range.left - index);
        };
        if (value.type->getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
            const auto range = value.type->getFixedRange();
            outside(range);
            const auto each = from.size() / range.width();
            const auto low = std::min(place(range, first), place(range, last));
            const auto high = std::max(place(range, first), place(range, last));
            return Parts(from.begin() + static_cast<std::ptrdiff_t>(low * each),
                         from.begin() + static_cast<std::ptrdiff_t>((high + 1) * each));
        }
        // Bits of a cell with packed dimensions.
        if (from.size() != 1 || from.front().type == nullptr ||
            !from.front().type->getCanonicalType().isPackedArray())
            lowerer_.unsupported(sl, "a select of an interconnect net with no such dimension");
        auto part = from.front();
        const auto& packed = part.type->getCanonicalType().as<ast::PackedArrayType>();
        const auto range = packed.range;
        outside(range);
        const auto& of = packed.elementType;
        const auto each = of.getBitWidth();
        const auto low = std::max(place(range, first), place(range, last));
        const auto count = low - std::min(place(range, first), place(range, last)) + 1;
        part.lsb += (range.width() - 1 - low) * each;
        if (element) {
            part.type = &of;
            return {part};
        }
        // A part-select is a vector of what it selects.
        auto& compilation = cells_[part.cell].net->getParentScope()->getCompilation();
        part.type =
            &compilation.getType(static_cast<slang::bitwidth_t>(count * each),
                                 slang::bitmask<ast::IntegralFlags>(ast::IntegralFlags::FourState));
        return {part};
    }

    std::uint64_t widthOf(const Part& part) const {
        return part.type == nullptr ? cells_[part.cell].width : part.type->getBitWidth();
    }
    bool wholeCell(const Part& part) const {
        return part.lsb == 0 && widthOf(part) == cells_[part.cell].width;
    }

    // --- The connections -----------------------------------------------------

    /// What one element of an array of instances takes of a packed net: the
    /// bit in its place, from the right (28.3.6).
    void divide(Parts& parts, const ast::Symbol& instance, const ast::Expression& given,
                std::uint64_t width, slang::SourceLocation sl) {
        // An element that slang took for the instance (elementsFor) has no
        // syntax of its own.
        if (given.kind == ast::ExpressionKind::ElementSelect && given.syntax == nullptr) return;
        const auto [position, count] = arrayPlace(instance);
        if (count == 1) return;
        std::uint64_t total = 0;
        for (const auto& part : parts)
            total += std::max<std::uint64_t>(widthOf(part), 1);
        if (total == width && total != 1) return;  // each instance takes it whole
        if (total != count || width > 1) {
            if (position == 0)  // Once for all the instances.
                lowerer_.reportError(sl, "an interconnect net of width " + std::to_string(total) +
                                             " is connected to an array of " +
                                             std::to_string(count) +
                                             " instances; the two must be the same (28.3.6)");
            throw Unsupported{};
        }
        auto at = position;
        for (auto part = parts.rbegin(); part != parts.rend(); ++part) {
            const auto bits = std::max<std::uint64_t>(widthOf(*part), 1);
            if (at >= bits) {
                at -= bits;
                continue;
            }
            auto bit = *part;
            if (bit.type != nullptr) {
                bit.lsb += at;
                bit.type = &cells_[bit.cell].net->getParentScope()->getCompilation().getLogicType();
            }
            parts = {bit};
            return;
        }
    }

    /// What one element of an array of instances takes of an array of nets:
    /// the leftmost elements for the leftmost instance (23.3.3.5). slang has
    /// divided the array where it knows the type of the port.
    Parts elementsFor(Parts from, const ast::Symbol& instance, const ast::PortSymbol& port,
                      std::size_t wanted, bool array, slang::SourceLocation sl) {
        const auto [position, count] = arrayPlace(instance);
        if (count > 1 && from.size() == wanted * count) {
            const auto first =
                from.begin() + static_cast<std::ptrdiff_t>((count - 1 - position) * wanted);
            return Parts(first, first + static_cast<std::ptrdiff_t>(wanted));
        }
        if (!array)
            lowerer_.unsupported(sl, "an array of interconnect nets connected to the port '" +
                                         std::string(port.name) + "'");
        return from;
    }

    void link(const Parts& parts, const Parts& others, bool elements, slang::SourceLocation sl) {
        // Element by element, for each may be a net of another type (6.6.8).
        if (!elements) {
            links_.push_back({parts, others, 0, false, sl});
            return;
        }
        if (parts.size() != others.size())
            lowerer_.unsupported(sl, "interconnect arrays of different shapes");
        for (std::size_t k = 0; k < parts.size(); ++k)
            links_.push_back({{parts[k]}, {others[k]}, 0, false, sl});
    }

    void linkTyped(Typed typed, const ast::Type& type, bool elements) {
        // The width of each element; how many a declaration has is slang's
        // check of the connection.
        typed.elements = elements;
        typed.type = &type;
        const auto count = elements ? typed.parts.size() : 1;
        const bool whole = !typed.nets.empty();
        const auto size = whole ? typed.nets.size() : typed.bits.size();
        if (whole ? size != count : size == 0 || size % count != 0)
            lowerer_.unsupported(typed.at, "an interconnect net connected to a net of type '" +
                                               type.toString() + "'");
        if (elements)
            for (const auto& part : typed.parts)
                links_.push_back({{part}, {}, whole ? 0 : size / count, whole, typed.at});
        else
            links_.push_back({typed.parts, {}, whole ? 0 : size, whole, typed.at});
        typed_.push_back(std::move(typed));
    }

    static bool isArray(const ast::Expression& e) {
        return e.type->getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType;
    }

    void port(const ast::InstanceSymbol& child, const ast::PortConnection& connection) {
        const auto* port = connection.port.as_if<ast::PortSymbol>();
        const auto* given = connection.getExpression();
        if (port == nullptr || given == nullptr) return;
        const auto& outer = *outputPlace(given);
        const auto* internal = portSymbol(*port);
        const auto* inner = internal == nullptr ? nullptr : internal->as_if<ast::NetSymbol>();
        const auto* select = port->getInternalExpr();
        const bool within = inner != nullptr && isInterconnect(*inner);
        const bool around = namesInterconnect(outer);
        if (!within && !around) return;
        const auto sl = given->sourceRange.start();
        if (within) {
            Parts parts = select != nullptr ? partsOf(*select) : partsOf(*inner);
            const bool elements = inner->getType().isUnpackedArray();
            if (!around) return outside(connection, *port, outer, std::move(parts), elements);
            Parts others = partsOf(outer);
            std::uint64_t width = 0;
            for (const auto& part : parts)
                width += std::max<std::uint64_t>(widthOf(part), 1);
            if (!isArray(outer))
                divide(others, child, outer, width, sl);
            else
                others = elementsFor(std::move(others), child, *port, parts.size(), elements, sl);
            link(parts, others, elements && isArray(outer), sl);
            return;
        }
        Typed typed;
        typed.at = sl;
        typed.parts = partsOf(outer);
        const auto& type = port->getType();
        const bool elements = isArray(outer) && type.isUnpackedArray();
        if (inner != nullptr && isNettypeNet(*inner) && select == nullptr) {
            const auto& nets = lowerer_.nettypeNet(*inner, sl);
            typed.nets.resize(nets.nodes);
            std::iota(typed.nets.begin(), typed.nets.end(), nets.firstNode);
        } else if (select != nullptr) {
            take(typed, *select);
        } else if (inner != nullptr) {
            auto place = lowerer_.staticPlace(*inner, true);
            if (!place || !lowerer_.placeBits(type, *place, typed.bits)) typed.bits.clear();
            typed.net = inner;
        }
        if (typed.bits.empty() && typed.nets.empty())
            lowerer_.unsupported(sl, "an interconnect net connected to the port '" +
                                         std::string(port->name) + "'");
        if (!isArray(outer))
            divide(typed.parts, child, outer, typed.nets.empty() ? typed.bits.size() : 1, sl);
        else
            typed.parts = elementsFor(std::move(typed.parts), child, *port, elementsOf(type).second,
                                      elements, sl);
        linkTyped(std::move(typed), type, elements);
    }

    /// The nets that an expression with types names, if it does.
    bool take(Typed& typed, const ast::Expression& e) {
        if (auto nets = lowerer_.nettypeNodes(e)) {
            typed.nets = std::move(*nets);
            return true;
        }
        if (auto bits = lowerer_.staticNetBits(e)) {
            typed.bits = std::move(*bits);
            const auto* named = e.as_if<ast::ValueExpressionBase>();
            typed.net = named == nullptr ? nullptr : named->symbol.as_if<ast::NetSymbol>();
            return true;
        }
        return false;
    }

    /// An interconnect port with a net or an expression with a type outside.
    void outside(const ast::PortConnection& connection, const ast::PortSymbol& port,
                 const ast::Expression& outer, Parts parts, bool elements) {
        const auto sl = outer.sourceRange.start();
        Typed typed;
        typed.at = sl;
        typed.parts = parts;
        if (take(typed, outer)) return linkTyped(std::move(typed), *outer.type, elements);
        if (elements || !outer.type->isIntegral() || port.direction != ast::ArgumentDirection::In)
            lowerer_.unsupported(sl, "an interconnect port with this connection");
        links_.push_back({parts, {}, outer.type->getBitWidth(), false, sl});
        values_.push_back({&connection, std::move(parts)});
    }

    void aliased(const ast::NetAliasSymbol& alias) {
        const auto refs = alias.getNetReferences();
        if (std::ranges::none_of(refs, [](const auto* e) { return namesInterconnect(*e); })) return;
        // Members with a type meet through the first interconnect member.
        const auto* first =
            *std::ranges::find_if(refs, [](const auto* e) { return namesInterconnect(*e); });
        const auto parts = partsOf(*first);
        for (const auto* ref : refs) {
            if (ref == first) continue;
            if (namesInterconnect(*ref)) {
                link(parts, partsOf(*ref), isArray(*first) && isArray(*ref), alias.location);
                continue;
            }
            Typed typed;
            typed.at = alias.location;
            typed.parts = parts;
            if (!take(typed, *ref))
                lowerer_.unsupported(alias.location,
                                     "an alias of an interconnect net and this member");
            linkTyped(std::move(typed), *ref->type, isArray(*first));
        }
    }

    void terminals(const ast::PrimitiveInstanceSymbol& gate) {
        // 23.3.3.7.2: as if connected to a scalar wire.
        for (const auto* connection : gate.getPortConnections()) {
            const auto& e = *outputPlace(connection);
            if (!namesInterconnect(e)) continue;
            auto parts = partsOf(e);
            divide(parts, gate, e, 1, gate.location);
            links_.push_back({parts, {}, 1, false, gate.location});
            terminals_.push_back({&gate, &e, std::move(parts)});
        }
    }

    // --- The bits ------------------------------------------------------------

    void size() {
        // What each cell without packed dimensions is, from what it meets.
        const auto total = [&](const Parts& parts, std::size_t& open) {
            std::uint64_t width = 0;
            for (const auto& part : parts) {
                width += widthOf(part);
                if (widthOf(part) == 0) ++open;
            }
            return width;
        };
        bool changed = false;
        const auto fill = [&](const Parts& parts, std::uint64_t width) {
            std::size_t open = 0;
            const auto known = total(parts, open);
            if (open == 0 || width <= known || (width - known) % open != 0) return;
            for (const auto& part : parts)
                if (widthOf(part) == 0) cells_[part.cell].width = (width - known) / open;
            changed = true;
        };
        const auto whole = [&](const Parts& parts) {
            if (parts.size() != 1) return;
            auto& cell = cells_[parts.front().cell];
            if (cell.whole || (cell.width != 0 && !wholeCell(parts.front()))) return;
            cell.whole = changed = true;
        };
        do {
            changed = false;
            for (const auto& each : links_) {
                if (each.whole) whole(each.parts);
                if (each.width != 0) fill(each.parts, each.width);
                if (each.others.empty()) continue;
                for (const auto& [to, from] :
                     {std::pair{&each.parts, &each.others}, std::pair{&each.others, &each.parts}}) {
                    std::size_t open = 0;
                    const auto width = total(*from, open);
                    if (open == 0) fill(*to, width);
                    if (from->size() == 1 && cells_[from->front().cell].whole &&
                        (widthOf(from->front()) == 0 || wholeCell(from->front())))
                        whole(*to);
                }
            }
        } while (changed);
        std::uint32_t leaves = 0;
        for (auto& cell : cells_) {
            cell.firstLeaf = leaves;
            leaves += cell.whole ? 1 : static_cast<std::uint32_t>(cell.width);
        }
        same_.resize(leaves);
        std::iota(same_.begin(), same_.end(), 0U);
    }

    std::uint32_t rootOf(std::uint32_t leaf) {
        while (same_[leaf] != leaf)
            leaf = same_[leaf] = same_[same_[leaf]];
        return leaf;
    }

    /// The leaves of some parts from the least significant bit.
    std::vector<std::uint32_t> leavesOf(const Parts& parts) {
        std::vector<std::uint32_t> leaves;
        for (auto part = parts.rbegin(); part != parts.rend(); ++part) {
            const auto& cell = cells_[part->cell];
            if (cell.whole) {
                leaves.push_back(cell.firstLeaf);
                continue;
            }
            for (std::uint64_t bit = 0; bit < widthOf(*part); ++bit)
                leaves.push_back(cell.firstLeaf + static_cast<std::uint32_t>(part->lsb + bit));
        }
        return leaves;
    }

    [[noreturn]] void mismatch(const Parts& parts, slang::SourceLocation sl) {
        const auto& symbol = *cells_[parts.front().cell].net;
        lowerer_.unsupported(sl, "a connection of the interconnect net '" +
                                     std::string(symbol.name) +
                                     "', which connects nets of different types");
    }

    void joinLeaves() {
        for (const auto& each : links_)
            guarded([&] {
                const auto leaves = leavesOf(each.parts);
                const bool whole = std::ranges::any_of(
                    each.parts, [&](const auto& part) { return cells_[part.cell].whole; });
                if (each.others.empty()) {
                    // No type anywhere is findTyped's error.
                    if (whole != each.whole || (!whole && leaves.size() != each.width))
                        mismatch(each.parts, each.at);
                    return;
                }
                const auto others = leavesOf(each.others);
                if (leaves.size() != others.size()) mismatch(each.parts, each.at);
                for (std::size_t k = 0; k < leaves.size(); ++k)
                    same_[rootOf(others[k])] = rootOf(leaves[k]);
            });
    }

    void findTyped() {
        if (lowerer_.numErrors_ != 0) return;
        for (const auto& typed : typed_)
            guarded([&] { joinTyped(typed); });
        // A gate or an expression alone makes a net a wire (23.3.3.7.2).
        const auto own = [&](const Parts& parts) {
            for (const auto& part : parts) {
                const auto& cell = cells_[part.cell];
                if (!cell.whole && std::ranges::any_of(leavesOf({part}), [&](auto leaf) {
                        return !bitsOf_.contains(rootOf(leaf));
                    }))
                    wire(part.cell);
            }
        };
        for (const auto& terminal : terminals_)
            own(terminal.parts);
        for (const auto& value : values_)
            own(value.parts);
        // 23.3.3.7.1: a net that is still without a type is illegal. One that
        // nothing is connected to stands for no net.
        std::vector<bool> open(cells_.size());
        std::vector<std::uint32_t> group(cells_.size());
        std::iota(group.begin(), group.end(), 0U);
        const auto first = [&](std::uint32_t cell) {
            while (group[cell] != cell)
                cell = group[cell];
            return cell;
        };
        for (const auto& each : links_)
            for (const auto* parts : {&each.parts, &each.others})
                for (const auto& part : *parts) {
                    const auto& cell = cells_[part.cell];
                    open[part.cell] =
                        open[part.cell] ||
                        (!cell.whole &&
                         (cell.width == 0 || std::ranges::any_of(leavesOf({part}), [&](auto leaf) {
                              return !bitsOf_.contains(rootOf(leaf));
                          })));
                    group[first(part.cell)] = first(each.parts.front().cell);
                }
        // Once for what is connected, at the outermost declaration.
        std::map<std::uint32_t, const ast::NetSymbol*> left;
        for (std::uint32_t k = 0; k < cells_.size(); ++k) {
            if (!open[k]) continue;
            auto& shown = left[first(k)];
            if (shown == nullptr ||
                lowerer_.declaringInstance(*cells_[k].net) < lowerer_.declaringInstance(*shown))
                shown = cells_[k].net;
        }
        for (const auto& [root, net] : left)
            lowerer_.reportError(net->location,
                                 "the interconnect net '" + std::string(net->name) +
                                     "' is connected to no net that has a type (23.3.3.7.1)");
    }

    void joinTyped(const Typed& typed) {
        // In the order of staticNetBits: the elements of an array from the
        // left, and the bits of a value from the least significant.
        std::vector<std::uint32_t> leaves;
        if (typed.elements)
            for (const auto& part : typed.parts)
                for (const auto leaf : leavesOf({part}))
                    leaves.push_back(leaf);
        else
            leaves = leavesOf(typed.parts);
        if (leaves.size() != (typed.nets.empty() ? typed.bits.size() : typed.nets.size()))
            mismatch(typed.parts, typed.at);
        if (typed.elements)
            for (const auto& part : typed.parts)
                typeOf(part, *elementsOf(*typed.type).first);
        else if (typed.parts.size() == 1)
            typeOf(typed.parts.front(), *typed.type);
        if (!typed.nets.empty()) {
            for (std::size_t k = 0; k < typed.nets.size(); ++k) {
                const auto [at, added] = netOf_.try_emplace(rootOf(leaves[k]), typed.nets[k]);
                if (!added)
                    lowerer_.nettypeJoins_.push_back(
                        {at->second, typed.nets[k], sir::SlotId{sir::kNone}, typed.at});
            }
            return;
        }
        for (std::size_t k = 0; k < typed.bits.size(); ++k)
            joinBit(leaves[k], typed.bits[k], typed.at);
        if (typed.net != nullptr && !typed.bits.empty())
            views_.try_emplace(typed.bits.front().slot,
                               InterconnectView{&typed.net->getType(), typed.net});
    }

    std::vector<std::uint32_t> rootsOf(std::uint32_t cell) {
        auto roots = leavesOf({{cell, nullptr, 0}});
        for (auto& leaf : roots)
            leaf = rootOf(leaf);
        return roots;
    }
    void typeOf(const Part& part, const ast::Type& type) {
        if (cells_[part.cell].whole || wholeCell(part))
            types_.try_emplace(rootsOf(part.cell), &type);
    }

    void joinBit(std::uint32_t leaf, const sir::SlotRange& bit, slang::SourceLocation sl) {
        auto& known = bitsOf_[rootOf(leaf)];
        if (std::ranges::find(known, bit) != known.end()) return;
        known.push_back(bit);
        if (known.size() == 1) return;
        const auto& first = known.front();
        if (lowerer_.design_.slot(first.slot).kind == sir::SlotKind::Uwire ||
            lowerer_.design_.slot(bit.slot).kind == sir::SlotKind::Uwire)
            lowerer_.unsupported(sl, "an interconnect net that connects a uwire net");
        lowerer_.aliasJoins_.push_back({bit, first, sl});
    }

    void wire(std::uint32_t at) {
        const auto& cell = cells_[at];
        sir::Slot slot;
        slot.name = cell.net->getHierarchicalPath();
        if (nets_.at(cell.net).cells > 1) slot.name += "[" + std::to_string(cell.ordinal) + "]";
        slot.type = sir::u4(static_cast<std::uint32_t>(cell.width));
        slot.kind = sir::SlotKind::Wire;
        slot.instance = lowerer_.declaringInstance(*cell.net).value_or(lowerer_.instance_);
        const auto id = static_cast<sir::SlotId>(lowerer_.design_.slots.size());
        lowerer_.design_.slots.push_back(std::move(slot));
        views_.emplace(id, InterconnectView{&bitsType(cell), nullptr});
        for (std::uint32_t bit = 0; bit < cell.width; ++bit)
            joinBit(cell.firstLeaf + bit, {id, 0, 1, bit, 1}, cell.net->location);
    }

    /// The type of the bits of a cell of which nothing more is known.
    static const ast::Type& bitsType(const Cell& cell) {
        auto& compilation = cell.net->getParentScope()->getCompilation();
        return cell.width == 1 ? compilation.getLogicType()
                               : compilation.getType(static_cast<slang::bitwidth_t>(cell.width),
                                                     slang::bitmask<ast::IntegralFlags>(
                                                         ast::IntegralFlags::FourState));
    }

    std::vector<sir::SlotRange> typedBits(const Parts& parts) {
        std::vector<sir::SlotRange> bits;
        for (const auto leaf : leavesOf(parts))
            if (const auto at = bitsOf_.find(rootOf(leaf)); at != bitsOf_.end())
                bits.push_back(at->second.front());
        return bits;
    }

    // --- What a declaration gives to the nets ----------------------------------

    void delays() {
        // What is connected is one net (23.3.3.7.1), so every net with a type
        // in it shows the delay of the declaration.
        for (const auto& cell : cells_) {
            if (cell.net->getDelay() == nullptr) continue;
            guarded([&] {
                if (cell.whole)
                    lowerer_.unsupported(cell.net->location,
                                         "a delay on an interconnect net of a nettype");
                std::map<sir::SlotId, std::size_t> covered;
                for (std::uint32_t bit = 0; bit < cell.width; ++bit)
                    if (const auto at = bitsOf_.find(rootOf(cell.firstLeaf + bit));
                        at != bitsOf_.end())
                        for (const auto& range : at->second)
                            ++covered[range.slot];
                for (const auto& [slot, count] : covered)
                    delayedBits_[{cell.net, slot}] += count;
            });
        }
        for (const auto& [at, count] : delayedBits_) {
            const auto& [net, slot] = at;
            guarded([&] {
                const auto& shape = lowerer_.design_.slot(slot);
                if (count != sir::elementCount(shape) * shape.type.width)
                    lowerer_.unsupported(net->location,
                                         "a delay on an interconnect net connected to a part of a "
                                         "net");
                if (std::ranges::any_of(lowerer_.delayedNets_, [&](const auto& other) {
                        return sir::physicalSlot(lowerer_.design_, other.slot) ==
                               sir::physicalSlot(lowerer_.design_, slot);
                    }))
                    lowerer_.unsupported(net->location,
                                         "an interconnect net that connects nets with delays");
                lowerer_.delayedNets_.push_back({slot, net});
            });
        }
    }

    void names() {
        // One that is a whole net has the storage of the net, by which a
        // waveform and VPI find it.
        for (const auto* symbol : lowerer_.interconnectNets_) {
            const auto& row = nets_.at(symbol);
            places(*symbol, row);
            const auto& first = cells_[row.firstCell];
            if (first.whole || first.width == 0) continue;
            const auto at = bitsOf_.find(rootOf(first.firstLeaf));
            if (at == bitsOf_.end()) continue;
            const auto slot = at->second.front().slot;
            const auto& shape = lowerer_.design_.slot(slot);
            const auto view = views_.find(slot);
            if (view == views_.end() || shape.type.width != first.width ||
                sir::elementCount(shape) != row.cells)
                continue;
            bool same = true;
            for (std::uint32_t leaf = 0; leaf < row.cells * first.width && same; ++leaf) {
                const auto here = bitsOf_.find(rootOf(first.firstLeaf + leaf));
                same = here != bitsOf_.end() &&
                       here->second.front() == sir::SlotRange{slot, leaf / shape.type.width, 1,
                                                              leaf % shape.type.width, 1};
            }
            if (!same) continue;
            lowerer_.slots_.emplace(symbol, slot);
            lowerer_.design_.names.push_back({symbol->getHierarchicalPath(), slot});
            auto shown = view->second;
            if (row.packed != nullptr && row.cells == 1) shown.type = row.packed;
            lowerer_.interconnectViews_.emplace(symbol, shown);
        }
    }

    /// Where the bits of a declaration are, for VPI.
    void places(const ast::NetSymbol& symbol, const Net& row) {
        auto& shown = lowerer_.interconnects_[&symbol];
        shown.symbol = &symbol;
        shown.packed = row.packed;
        for (std::uint32_t k = 0; k < row.cells; ++k) {
            const auto at = row.firstCell + k;
            const auto& cell = cells_[at];
            const auto first = shown.places.size();
            if (cell.whole) {
                if (const auto net = netOf_.find(rootOf(cell.firstLeaf)); net != netOf_.end())
                    if (const auto bits = lowerer_.nettypeBits(net->second))
                        shown.places.push_back({k, 0, *bits});
            } else
                for (std::uint32_t bit = 0; bit < cell.width; ++bit) {
                    const auto found = bitsOf_.find(rootOf(cell.firstLeaf + bit));
                    if (found == bitsOf_.end()) continue;
                    const auto& here = found->second.front();
                    if (shown.places.size() > first) {
                        auto& [element, lsb, bits] = shown.places.back();
                        if (bits.slot == here.slot && bits.firstElem == here.firstElem &&
                            bits.lsb + bits.width == here.lsb && lsb + bits.width == bit) {
                            ++bits.width;
                            continue;
                        }
                    }
                    shown.places.push_back({k, bit, here});
                }
            const auto type = types_.find(rootsOf(at));
            shown.types.push_back(type != types_.end()           ? type->second
                                  : shown.places.size() == first ? nullptr
                                                                 : &bitsType(cell));
        }
    }

    std::map<std::pair<const ast::NetSymbol*, sir::SlotId>, std::uint64_t> delayedBits_;
};

void Lowerer::resolveInterconnects(const ast::RootSymbol& root) {
    if (interconnectNets_.empty()) return;
    Interconnects(*this).resolve(root);
}

Lowerer::Place Lowerer::placeOfBits(const sir::SlotRange& at) {
    // Bits of one element, or of a slot that is no array.
    const auto type = design_.slot(at.slot).type;
    const auto dims = design_.slot(at.slot).dims;
    auto p = placeOfSlot(at.slot);
    if (!dims.empty()) {
        std::vector<std::int64_t> index(dims.size());
        std::uint64_t rest = at.firstElem;
        for (std::size_t k = dims.size(); k-- > 0;) {
            const auto extent =
                static_cast<std::uint64_t>(std::abs(dims[k].left - dims[k].right)) + 1;
            const auto offset = static_cast<std::int64_t>(rest % extent);
            index[k] =
                dims[k].left <= dims[k].right ? dims[k].left + offset : dims[k].left - offset;
            rest /= extent;
        }
        Storage st;
        st.slot = at.slot;
        for (std::size_t k = 0; k < dims.size(); ++k)
            st = withIndex(std::move(st), index[k]);
        p = storagePlace(std::move(st));
    }
    if (type.width == at.width) return p;
    p.kind = Place::Kind::Bits;
    p.lsb = at.lsb;
    p.width = at.width;
    p.type = sir::isFourState(type) ? sir::u4(at.width) : sir::u2(at.width);
    return p;
}

std::optional<Lowerer::Place> Lowerer::interconnectTerminal(const ast::Expression& e) {
    // 23.3.3.7.2: at a terminal of a gate, the net is a scalar wire.
    if (interconnectTerminals_.empty()) return std::nullopt;
    const auto at = interconnectTerminals_.find({gate_, &e});
    if (at == interconnectTerminals_.end()) return std::nullopt;
    return placeOfBits(at->second);
}

void Lowerer::lowerInterconnectPort(const ast::InstanceSymbol& child, const ast::PortSymbol& port,
                                    const ast::Expression& outer,
                                    const std::vector<sir::SlotRange>& bits) {
    // A continuous assignment of the expression that is connected to the
    // input port (23.3.3.2).
    const auto sl = outer.sourceRange.start();
    std::vector<sir::SlotRange> parts;
    for (const auto& bit : bits)
        if (!parts.empty() && parts.back().slot == bit.slot &&
            parts.back().firstElem == bit.firstElem &&
            parts.back().lsb + parts.back().width == bit.lsb)
            ++parts.back().width;
        else
            parts.push_back(bit);
    const std::size_t before = design_.processes.size();
    const auto width = static_cast<std::uint32_t>(bits.size());
    lowerCont(design_.instance(instanceIds_.at(&child)).scopeName + ".$port." +
                  std::string(port.name),
              sl, child, [&] {
                  const auto value = coerce(lowerExpr(outer), sir::u4(width), sl);
                  std::uint32_t lsb = 0;
                  for (const auto& part : parts) {
                      const auto place = placeOfBits(part);
                      const auto piece = parts.size() == 1
                                             ? value
                                             : emit(sir::Op::Partsel, sir::u4(part.width),
                                                    {value.op, constant(sir::u2(32), lsb).op}, sl);
                      storePlace(place, coerce(piece, place.type, sl), false, sl);
                      lsb += part.width;
                  }
              });
    setProgramOutputOwner(child, port, before);
}

}  // namespace kirimasim::front
