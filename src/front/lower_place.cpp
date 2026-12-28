// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Places: where a read or a write of an expression goes, and how it is done.

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/ValuePath.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/LiteralExpressions.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/ParameterSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/numeric/SVInt.h"

namespace kirimasim::front {
// --- Places ------------------------------------------------------------------

std::optional<ArrayAccess> arrayAccess(const ast::Expression& e) {
    ArrayAccess acc;
    const ast::Expression* cur = &e;
    while (cur->kind == ast::ExpressionKind::ElementSelect) {
        const auto& es = cur->as<ast::ElementSelectExpression>();
        if (!isFixedArray(*es.value().type)) break;
        acc.indices.push_back(&es.selector());
        cur = &es.value();
    }
    if (acc.indices.empty()) return std::nullopt;
    const ast::Symbol* sym = namedSymbol(*cur);
    // A value parameter of a class selected through a handle is that
    // parameter (8.5); storageOf reads its slot.
    if (const auto* member = cur->as_if<ast::MemberAccessExpression>();
        member != nullptr && member->member.kind == ast::SymbolKind::Parameter)
        sym = &member->member;
    // A parameter is read from its slot (SIR_SPEC.md 6).
    if (!Lowerer::isUnpackedMember(*cur) &&
        (sym == nullptr || (!isVariable(*sym) && sym->kind != ast::SymbolKind::Net &&
                            sym->kind != ast::SymbolKind::Parameter)))
        return std::nullopt;
    acc.base = cur;
    std::reverse(acc.indices.begin(), acc.indices.end());
    return acc;
}

Lowerer::Place Lowerer::placeOf(const ast::Expression& lhs, slang::SourceLocation sl) {
    if (auto property = classPlace(lhs, sl)) return *property;
    if (overlayAround(lhs) != nullptr) return overlaidPlace(lhs, sl);
    if (const auto terminal = interconnectTerminal(lhs)) return *terminal;
    Place p;
    switch (lhs.kind) {
        case ast::ExpressionKind::NamedValue:
        case ast::ExpressionKind::HierarchicalValue: {
            const ast::Symbol& sym = lhs.as<ast::ValueExpressionBase>().symbol;
            if (sym.kind == ast::SymbolKind::ModportPort) {
                // What the modport port connects to (25.5, 25.5.4).
                const ast::Expression* c = sym.as<ast::ModportPortSymbol>().getConnectionExpr();
                if (c == nullptr) unsupported(sl, "modport port with no connection");
                return placeOf(*c, sl);
            }
            if (const auto* part = refPart(lhs)) return placeOf(*part, sl);
            // The value that an attempt of an assertion has (16.10).
            if (const auto it = assertionLocals_.find(&sym); it != assertionLocals_.end()) {
                p.slot = it->second;
                p.type = design_.slot(p.slot).type;
                return p;
            }
            if (const std::optional<sir::FrameVarId> f = findFrameVar(sym)) {
                const sir::FrameVar& fv = frameVar(*f);
                if (!fv.dims.empty()) unsupported(sl, "assignment to a whole unpacked array");
                const bool ref = fv.type.kind == sir::TypeKind::Ref;
                p.kind = ref ? Place::Kind::Ref : Place::Kind::Frame;
                p.frame = *f;
                p.type = ref ? fv.target : fv.type;
                return p;
            }
            if (!isVariable(sym) && sym.kind != ast::SymbolKind::Net)
                unsupported(sl, "assignment to a " + std::string(ast::toString(sym.kind)));
            if (!inSlot(sym))
                unsupported(sl, "automatic variable '" + std::string(sym.name) + "' here");
            p.slot = slotOf(sym.as<ast::ValueSymbol>(), sl);
            if (!design().slot(p.slot).dims.empty())
                unsupported(sl, "assignment to a whole unpacked array");
            p.type = design().slot(p.slot).type;
            return p;
        }
        case ast::ExpressionKind::ElementSelect:
        case ast::ExpressionKind::RangeSelect: {
            const bool element = lhs.kind == ast::ExpressionKind::ElementSelect;
            const ast::Expression& base = element ? lhs.as<ast::ElementSelectExpression>().value()
                                                  : lhs.as<ast::RangeSelectExpression>().value();
            if (element && base.type->isString()) {
                // s[i] is written as s.putc(i, c) (6.16.2).
                p.kind = Place::Kind::StringChar;
                p.base.push_back(placeOf(base, sl));
                if (p.base.back().container.kind == sir::TypeKind::Assoc)
                    unsupported(sl, "partial write to an associative array element");
                p.indices.push_back(
                    lowerExpr(lhs.as<ast::ElementSelectExpression>().selector()).op);
                p.type = sir::u2(8);
                return p;
            }
            if (element && base.type->isAssociativeArray()) {
                p.kind = Place::Kind::Element;
                p.home = Place::Home::Heap;
                p.container = typeOf(*base.type, sl);
                p.receiver = selectedArray(placeOf(base, sl), sl);
                p.indices = associativeKey(lhs.as<ast::ElementSelectExpression>().selector(),
                                           *base.type, sl);
                p.type = p.heapElement = design_.typeEntry(p.container.detail).value;
                return p;
            }
            if (element && isDynamicContainer(*base.type)) {
                p.kind = Place::Kind::Element;
                p.home = Place::Home::Heap;
                p.container = typeOf(*base.type, sl);
                p.receiver = selectedArray(placeOf(base, sl), sl);
                p.indices = {containerIndex(lhs.as<ast::ElementSelectExpression>().selector(),
                                            *p.receiver, p.container, sl)
                                 .op};
                p.type = p.heapElement = design_.typeEntry(p.container.detail).value;
                return p;
            }
            if (element && isRowElement(lhs)) {
                p = placeOf(base, sl);
                if (rowSize(p.type) != 0)
                    return containerElement(p, rowPosition(lhs.as<ast::ElementSelectExpression>()),
                                            sl);
                const auto inner = heldRow(*lhs.type, sl);
                const auto type = inner ? inner->value : typeOf(*lhs.type, sl);
                const auto pos = bitPosition(lhs.as<ast::ElementSelectExpression>().selector(),
                                             base.type->getFixedRange(), type.width);
                p = narrowRuntime(std::move(p), pos, type.width, sl);
                p.type = type;
                return p;
            }
            if (element && base.type->isUnpackedArray()) {
                if (inLeaves(*lhs.type)) unsupported(sl, "unpacked structure used as a whole here");
                const std::optional<ArrayAccess> acc = arrayAccess(lhs);
                if (!acc) {
                    const std::optional<Storage> st = storageOf(lhs, sl);
                    if (!st || isArrayLeaf(*st))
                        unsupported(sl, "assignment to an element of this array");
                    return storagePlace(*st);
                }
                return arrayElementPlace(*acc->base, acc->indices, sl);
            }
            if (base.kind == ast::ExpressionKind::ElementSelect &&
                (isDynamicContainer(*base.as<ast::ElementSelectExpression>().value().type) ||
                 base.as<ast::ElementSelectExpression>().value().type->isAssociativeArray())) {
                p = placeOf(base, sl);
                p.kind = Place::Kind::Bits;
                p.width = lhs.type->getBitWidth();
                // Selected bits are unsigned whatever the element's type
                // (11.8.1), as for the other homes below.
                p.type = integral(sir::isFourState(typeOf(*lhs.type, sl)), false, p.width);
                if (element) {
                    p.pos = bitPosition(lhs.as<ast::ElementSelectExpression>().selector(),
                                        base.type->getFixedRange(), p.width);
                } else {
                    const auto part = partOf(lhs);
                    p.pos = part.pos;
                    p.lsb = part.lsb;
                }
                return p;
            }
            // Bits of a packed variable, or of an element of an array.
            const ast::Type& bt = base.type->getCanonicalType();
            if (!bt.isIntegral()) unsupported(sl, "assignment to a part of this type");
            p.kind = Place::Kind::Bits;
            const bool property = isObjectProperty(base);
            if (!property && (namedSymbol(base) != nullptr || isUnpackedMember(base))) {
                const std::optional<Storage> st = storageOf(base, sl);
                if (!st) unsupported(sl, "assignment to a part of this variable");
                if (isArrayLeaf(*st)) unsupported(sl, "assignment to a part of an unpacked array");
                // A member of an element of an array of structures is an
                // element of its slot, and one of a container of structures
                // an element of its member container.
                const Place leaf = storagePlace(*st);
                if (leaf.kind == Place::Kind::Frame || leaf.kind == Place::Kind::Ref) {
                    // Bits of an automatic variable, or of what a ref
                    // argument refers to (SIR_SPEC.md 7.4, 8).
                    p.home = leaf.kind == Place::Kind::Ref ? Place::Home::Ref : Place::Home::Frame;
                    p.frame = leaf.frame;
                } else {
                    // An element, of a slot, or of an array a ref argument
                    // refers to: a leaf of a ref structure behind an array
                    // of structures (SIR_SPEC.md 8).
                    p.home = leaf.home;
                    p.slot = leaf.slot;
                    p.frame = leaf.frame;
                    p.leaf = leaf.leaf;
                    p.indices = leaf.indices;
                    p.elem = leaf.elem;
                    p.receiver = leaf.receiver;
                    p.container = leaf.container;
                    p.heapElement = leaf.heapElement;
                }
            } else if (const std::optional<ArrayAccess> acc =
                           property || isRowElement(base) ? std::nullopt : arrayAccess(base)) {
                const Place el = arrayElementPlace(*acc->base, acc->indices, sl);
                p.home = el.home;
                p.slot = el.slot;
                p.frame = el.frame;
                p.leaf = el.leaf;
                p.indices = el.indices;
                p.elem = el.elem;
                p.receiver = el.receiver;
                p.container = el.container;
            } else {
                // A part of a member or of another part: the bits of
                // that place (narrow).
                Place inner = placeOf(base, sl);
                const std::uint32_t w = lhs.type->getBitWidth();
                if (element) {
                    const Val pos = bitPosition(lhs.as<ast::ElementSelectExpression>().selector(),
                                                bt.getFixedRange(), w);
                    if (pos.op.kind != Operand::Kind::Const)
                        return narrowRuntime(std::move(inner), pos, w, sl);
                    return narrow(
                        std::move(inner),
                        static_cast<std::int64_t>(design().constants[pos.op.id].aWords[0]), w, sl);
                }
                const Part part = partOf(lhs, inner.pos.has_value());
                if (part.pos) {
                    // An aligned part tiles this parent like an element;
                    // narrowRuntime can reject a whole invalid selection.
                    if (inner.pos && (!part.aligned || inner.width % w != 0))
                        unsupported(sl, "a runtime part-select of a parent chosen at run time");
                    return narrowRuntime(std::move(inner), *part.pos, w, sl);
                }
                return narrow(std::move(inner), part.lsb, w, sl);
            }
            const std::uint32_t w = lhs.type->getBitWidth();
            if (element) {
                const Val pos = bitPosition(lhs.as<ast::ElementSelectExpression>().selector(),
                                            bt.getFixedRange(), w);
                if (pos.op.kind == Operand::Kind::Const)
                    p.lsb = static_cast<std::int64_t>(design().constants[pos.op.id].aWords[0]);
                else
                    p.pos = pos;
            } else {
                const Part part = partOf(lhs);
                p.pos = part.pos;
                p.lsb = part.lsb;
            }
            p.width = w;
            p.type = integral(sir::isFourState(homeType(p)), false, w);
            throughInterface(p);
            return p;
        }
        case ast::ExpressionKind::MemberAccess: {
            const auto& member = lhs.as<ast::MemberAccessExpression>();
            // A clockvar is driven, not written (14.16; storeVirtual).
            if (member.value().type->isVirtualInterface()) return interfaceMember(member, sl);
            if (isUnpackedMember(lhs)) {
                // A member of an unpacked structure: its own slot or frame
                // variable (SIR_SPEC.md 4.2).
                if (inLeaves(*lhs.type)) unsupported(sl, "unpacked structure used as a whole here");
                const std::optional<Storage> st = storageOf(lhs, sl);
                if (!st) unsupported(sl, "assignment to a member of this structure");
                if (isArrayLeaf(*st)) unsupported(sl, "assignment to a whole unpacked array");
                return storagePlace(*st);
            }
            // A member of a packed structure or union: its bits (7.2.1,
            // 7.3.1; SIR_SPEC.md 4.2).
            const auto& m = lhs.as<ast::MemberAccessExpression>();
            const ast::Type& vt = m.value().type->getCanonicalType();
            if (!vt.isIntegral() || m.member.kind != ast::SymbolKind::Field)
                unsupported(sl, "assignment to a member of this type");
            Place whole = placeOf(m.value(), sl);
            if (vt.isTaggedUnion()) {
                // The tag is checked, not read by the statement: it adds
                // nothing to an implicit sensitivity.
                const auto reads = b_.reads.size();
                const auto tag = packedTag(loadPlace(whole, sl), vt.as<ast::PackedUnionType>(), sl);
                b_.reads.resize(reads);
                if (tag) checkTag(*tag, m.member.as<ast::FieldSymbol>(), sl);
            }
            const std::int64_t lsb =
                vt.isPackedUnion()
                    ? 0
                    : static_cast<std::int64_t>(m.member.as<ast::FieldSymbol>().bitOffset);
            return narrow(std::move(whole), lsb, lhs.type->getBitWidth(), sl);
        }
        case ast::ExpressionKind::Concatenation: {
            // One packed vector (11.4.12): the parts from the most
            // significant one, their indices evaluated from the left.
            p.kind = Place::Kind::Concat;
            for (const ast::Expression* op : lhs.as<ast::ConcatenationExpression>().operands()) {
                p.base.push_back(placeOf(*op, sl));
                p.virtualMember |= p.base.back().virtualMember;
                if (!sir::isIntegral(p.base.back().type))
                    unsupported(sl, "a concatenation target of this type");
                p.width += p.base.back().type.width;
            }
            p.type = typeOf(*lhs.type, sl);
            return p;
        }
        case ast::ExpressionKind::SimpleAssignmentPattern: {
            // Of a packed type: its elements, like a concatenation (10.9).
            p.kind = Place::Kind::Concat;
            for (const ast::Expression* element : patternTargets(lhs)) {
                p.base.push_back(placeOf(*element, sl));
                p.virtualMember |= p.base.back().virtualMember;
                if (!sir::isIntegral(p.base.back().type))
                    unsupported(sl, "a pattern target of this type");
                p.width += p.base.back().type.width;
            }
            p.type = typeOf(*lhs.type, sl);
            return p;
        }
        default: unsupported(sl, "assignment to this kind of target");
    }
}

Lowerer::TargetCapture Lowerer::captureTarget(const ast::Expression& target,
                                              slang::SourceLocation sl) {
    // The values join the bindings while the rest of the target is walked,
    // as `$` in a later selector reads the container in front of it.
    const Restore values(substitutions_);
    const Restore keys(capturedKeys_);
    captureSelectors(target, sl);
    return {&target, substitutions_, capturedKeys_};
}

void Lowerer::captureSelectors(const ast::Expression& e, slang::SourceLocation sl) {
    // What placeOf and storageOf evaluate, from the left, by the same
    // functions, which then find the value here.
    switch (e.kind) {
        case ast::ExpressionKind::ElementSelect: {
            const auto& select = e.as<ast::ElementSelectExpression>();
            const auto& selector = select.selector();
            const auto& type = *select.value().type;
            captureSelectors(select.value(), sl);
            if (type.isAssociativeArray())
                capturedKeys_.insert_or_assign(&selector, associativeKey(selector, type, sl));
            else if (namesLast(selector)) {
                const auto receiver = indexContainer(select.value(), sl);
                substitutions_.insert_or_assign(
                    &selector, containerIndex(selector, receiver, receiver.type, sl));
            } else if (!constInt(selector))
                substitutions_.insert_or_assign(&selector, lowerExpr(selector));
            return;
        }
        case ast::ExpressionKind::RangeSelect: {
            const auto& select = e.as<ast::RangeSelectExpression>();
            captureSelectors(select.value(), sl);
            if (!constInt(select.left()))
                substitutions_.insert_or_assign(&select.left(), lowerExpr(select.left()));
            return;
        }
        case ast::ExpressionKind::MemberAccess: {
            const auto& value = e.as<ast::MemberAccessExpression>().value();
            if (value.type->isClass())
                substitutions_.insert_or_assign(&value, lowerClassReference(value));
            else if (value.type->isVirtualInterface())
                substitutions_.insert_or_assign(&value, lowerExpr(value));
            else
                captureSelectors(value, sl);
            return;
        }
        case ast::ExpressionKind::Concatenation:
            for (const auto* operand : e.as<ast::ConcatenationExpression>().operands())
                captureSelectors(*operand, sl);
            return;
        default: return;
    }
}

Val Lowerer::loadTarget(const TargetCapture& capture) {
    const Restore values(substitutions_);
    const Restore keys(capturedKeys_);
    substitutions_.insert(capture.values.begin(), capture.values.end());
    capturedKeys_.insert(capture.keys.begin(), capture.keys.end());
    return lowerExpr(*capture.target);
}

void Lowerer::storeTarget(const TargetCapture& capture, const Val& value,
                          slang::SourceLocation sl) {
    const Restore values(substitutions_);
    const Restore keys(capturedKeys_);
    substitutions_.insert(capture.values.begin(), capture.values.end());
    capturedKeys_.insert(capture.keys.begin(), capture.keys.end());
    if (value.type.kind == sir::TypeKind::String && capture.target->type->isByteArray())
        storeText(*capture.target, value, sl);
    else
        lowerStore(*capture.target, value, false, sl);
}

void Lowerer::assignTarget(const TargetCapture& capture, const ast::Expression& e,
                           slang::SourceLocation sl) {
    const Restore values(substitutions_);
    const Restore keys(capturedKeys_);
    substitutions_.insert(capture.values.begin(), capture.values.end());
    capturedKeys_.insert(capture.keys.begin(), capture.keys.end());
    const auto& target = *capture.target;
    SizeCheck sizes(*this, e, sl);
    if (const auto record = recordContainer(*target.type)) {
        const auto st = storageOf(target, sl);
        if (!st) unsupported(sl, "container of unpacked structures used as a whole here");
        storeMembers(*st, *record, e, sl);
    } else if (isAggregate(*target.type)) {
        Stores stores;
        assignAggregate(tempStorage(*target.type, sl), *target.type, e, stores, sl);
        std::vector<Place> places;
        targetPlaces(target, places, sl);
        if (places.size() != stores.size())
            throw std::logic_error("aggregate value and target shapes differ");
        for (std::size_t k = 0; k < places.size(); ++k)
            stores[k].first = std::move(places[k]);
        sizes.whenFits(sl, [&] { storeEach(stores, false, sl); });
    } else {
        // slang converts the source of an assignment to the type of its
        // target; the source of $cast has its own, which may be a fixed-size
        // array.
        const Type type = typeOf(*target.type, sl);
        const bool joined = isDynamicContainer(*target.type) && !isDynamicContainer(*e.type);
        const Val taken = joined ? joinedElements(e, *target.type->getArrayElementType(),
                                                  gatheringQueues({type}, sl), sl)
                                       .front()
                                 : lowerExpr(e);
        const Val value = snapshotValue(coerce(taken, type, sl), sl);
        sizes.whenFits(sl, [&] { storePlace(placeOf(target, sl), value, false, sl); });
    }
}

void Lowerer::discardValue(const ast::Expression& e, slang::SourceLocation sl) {
    if (isAggregate(*e.type)) {
        Stores stores;
        assignAggregate(tempStorage(*e.type, sl), *e.type, e, stores, sl);
    } else if (const auto record = recordContainer(*e.type)) {
        (void)memberContainers(e, *record, containerRows(*e.type, sl), sl);
    } else {
        lowerExpr(e);
    }
}

// Constant and run-time selects share a storage home. In particular,
// keep the captured handle and reference of an interface member (25.9).
void Lowerer::Place::preparePackedSelect() {
    if (kind == Kind::Frame || kind == Kind::Ref) {
        // Bits of an automatic variable or of what a ref argument refers to.
        home = kind == Kind::Ref ? Home::Ref : Home::Frame;
        kind = Kind::Slot;
    }
}

Lowerer::Place Lowerer::narrowRuntime(Place base, const Val& pos, std::uint32_t width,
                                      slang::SourceLocation sl) {
    base.preparePackedSelect();
    if (base.kind == Place::Kind::Slot || base.kind == Place::Kind::Element) {
        // A select of what is whole here, a property of an object or a static
        // one through a handle, as of a whole variable.
        base.kind = Place::Kind::Bits;
        base.pos = pos;
        base.lsb = 0;
        base.width = width;
        base.type = integral(sir::isFourState(homeType(base)), false, width);
        return base;
    }
    if (base.kind == Place::Kind::Bits && base.pos) {
        // A parent chosen at run time: the child's position from the
        // parent's, made x, which selects nothing, when the child lies
        // outside the parent, so an invalid index never reaches a
        // neighbouring element (7.4.5, 11.5.1; VALUE_SEMANTICS.md 3.11). An
        // invalid parent element already lies outside what holds it.
        const Type pt = integral(true, true, std::max({64U, base.pos->type.width, pos.type.width}));
        const Val parent = coerce(*base.pos, pt, sl);
        const Val child = coerce(pos, pt, sl);
        const Val low = emit(Op::Ge, sir::u4(1), {child.op, positionConstant(pt, 0).op}, sl);
        const Val high =
            emit(Op::Le, sir::u4(1), {child.op, positionConstant(pt, base.width - width).op}, sl);
        const Val valid = emit(Op::Land, sir::u4(1), {low.op, high.op}, sl);
        const Val sum = emit(Op::Add, pt, {parent.op, child.op}, sl);
        // Keep the invalid position unknown in four-state execution. After
        // two-state conversion its one known bit still puts it beyond every
        // SIR storage width (uint32_t), so the write cannot reach bit zero.
        constexpr auto beyondStorage = std::uint64_t{1} << 32;
        const Val invalid = constant(pt, ~std::uint64_t{0}, ~beyondStorage);
        base.pos = emit(Op::Select, pt, {valid.op, sum.op, invalid.op}, sl);
        base.width = width;
        base.type = integral(sir::isFourState(homeType(base)), false, width);
        return base;
    }
    // Keep the parent's boundary instead of merely adding its offset:
    // an invalid child index must never reach a neighbouring member.
    if (base.kind != Place::Kind::Bits || base.pos || base.lsb < 0 ||
        base.lsb + base.width > (base.windowWidth ? base.windowWidth : homeType(base).width))
        unsupported(sl, "a runtime select of this parent packed range");
    base.windowLsb += static_cast<std::uint32_t>(base.lsb);
    base.windowWidth = base.width;
    base.pos = pos;
    base.lsb = 0;
    base.width = width;
    base.type = integral(sir::isFourState(homeType(base)), false, width);
    return base;
}

Lowerer::Place Lowerer::narrow(Place base, std::int64_t lsb, std::uint32_t width,
                               slang::SourceLocation sl) {
    // Bits lsb .. lsb + width - 1 of an integral place. A select outside
    // the place would reach other bits of its slot, so it is reported.
    base.preparePackedSelect();
    if (base.kind != Place::Kind::Slot && base.kind != Place::Kind::Element &&
        base.kind != Place::Kind::Bits)
        unsupported(sl, "assignment to a part of this target");
    const std::uint32_t outer = base.kind == Place::Kind::Bits ? base.width : base.type.width;
    if (lsb < 0 || lsb + width > outer) unsupported(sl, "a select outside a member or a part");
    if (base.kind == Place::Kind::Bits) {
        if (base.pos)
            base.pos = emit(
                Op::Add, base.pos->type,
                {base.pos->op, constant(base.pos->type, static_cast<std::uint64_t>(lsb)).op}, sl);
        else
            base.lsb += lsb;
    } else {
        base.lsb = lsb;
    }
    base.kind = Place::Kind::Bits;
    base.width = width;
    base.type = integral(sir::isFourState(homeType(base)), false, width);
    return base;
}

sir::SlotRange Lowerer::rangeOf(const Place& p) const {
    // The longest static prefix (11.5.3): the bits when the element and
    // the part are constant, else the element or the whole slot.
    if (!p.indices.empty() && !p.elem) return {p.slot, 0, 0, 0, 0};
    const std::uint32_t elem = p.elem.value_or(0);
    const std::uint32_t count = p.elem ? 1 : 0;
    if (p.windowWidth != 0) {
        if (!p.pos && p.lsb >= 0 && p.lsb + p.width <= p.windowWidth)
            return {p.slot, elem, count, p.windowLsb + static_cast<std::uint32_t>(p.lsb), p.width};
        return {p.slot, elem, count, p.windowLsb, p.windowWidth};
    }
    if (p.kind == Place::Kind::Bits && !p.pos && p.lsb >= 0 &&
        p.lsb + p.width <= design_.slot(p.slot).type.width)
        return {p.slot, elem, count, static_cast<std::uint32_t>(p.lsb), p.width};
    return {p.slot, elem, count, 0, 0};
}

Val Lowerer::selectedBits(const Place& p, Val all, slang::SourceLocation sl) {
    if (p.windowWidth != 0)
        all = emit(Op::Partsel, integral(sir::isFourState(all.type), false, p.windowWidth),
                   {all.op, constant(sir::u2(32), p.windowLsb).op}, sl);
    const Val pos = p.pos ? *p.pos : constant(sir::s2(64), static_cast<std::uint64_t>(p.lsb));
    const auto select = [&](Type bits) {
        return emit(p.width == 1 ? Op::Bitsel : Op::IdxPartsel, bits, {all.op, pos.op}, sl);
    };
    // A real member of a union (SIR_SPEC.md 4.5).
    if (isReal(p.type))
        return realOfBits(select(integral(sir::isFourState(all.type), false, p.width)), p.type, sl);
    // The bits are unsigned (11.8.1). An element of a row (SIR_SPEC.md 4.3)
    // has the sign of its type.
    return coerce(select(integral(sir::isFourState(p.type), false, p.width)), p.type, sl);
}

Val Lowerer::replacedBits(const Place& p, const Val& all, const Val& bits,
                          slang::SourceLocation sl) {
    if (p.kind != Place::Kind::Bits || p.pos || !sir::isIntegral(p.type))
        unsupported(sl, "a change of this part of a value");
    const std::int64_t width = all.type.width;
    const std::int64_t low = p.windowLsb, high = p.windowWidth ? low + p.windowWidth : width;
    const auto lsb = low + p.lsb;
    const auto from = std::max(lsb, low), to = std::min(lsb + p.width, high);
    if (from >= to) return all;
    const bool four = sir::isFourState(all.type);
    std::vector<Operand> parts;
    const auto add = [&](const Val& value, std::int64_t at, std::int64_t end) {
        if (end <= at) return;
        parts.push_back(
            emit(Op::Partsel, integral(four, false, static_cast<std::uint32_t>(end - at)),
                 {value.op, constant(sir::u2(32), static_cast<std::uint64_t>(at)).op}, sl)
                .op);
    };
    add(all, to, width);
    add(coerce(bits, integral(four, false, p.width), sl), from - lsb, to - lsb);
    add(all, 0, from);
    return coerce(emit(Op::Concat, integral(four, false, all.type.width), std::move(parts), sl),
                  all.type, sl);
}

Val Lowerer::loadPlace(const Place& p, slang::SourceLocation sl) {
    // A read of a slot: its own range, or what its storage says the
    // implicit sensitivity takes (sensitivityOf).
    const auto noteSlotRead = [&] {
        if (p.reads.empty()) noteRead(rangeOf(p), !p.pos && !sir::isFourState(p.type));
        for (const sir::SlotRange& r : p.reads)
            noteRead(r);
    };
    noteTags(p.tags);
    if (p.part && p.kind == Place::Kind::Element) {
        std::vector<Val> values;
        unpackRow(loadPlace(rowOf(p), sl), std::nullopt, values, sl);
        return values[p.part->at];
    }
    if (p.virtualMember && p.kind != Place::Kind::Concat) noteVirtual(p.frame, false, sl);
    if (p.home == Place::Home::Object) {
        if (!p.receiver) throw std::logic_error("missing class receiver in lowering");
        std::vector<Operand> ops{Operand::classField({p.container.object, p.leaf}), p.receiver->op};
        ops.insert(ops.end(), p.indices.begin(), p.indices.end());
        const Val all =
            orDefault(p.missed, emit(Op::ObjectRead, homeType(p), std::move(ops), sl), sl);
        return p.kind == Place::Kind::Bits ? selectedBits(p, all, sl) : all;
    }
    if (p.home == Place::Home::Heap) {
        if (!p.receiver) throw std::logic_error("missing heap receiver in lowering");
        const auto container = emit(Op::LoadRef, p.container, {p.receiver->op}, sl);
        auto args = p.indices;
        args.insert(args.begin(), container.op);
        const auto value = emit(Op::ContainerRead, p.heapElement, std::move(args), sl);
        return p.kind == Place::Kind::Bits ? selectedBits(p, value, sl) : value;
    }
    // The variable an Element or Bits place is in: a slot, a frame
    // variable, or what a ref argument refers to (SIR_SPEC.md 5.3, 7.4, 8).
    const auto home = [&](Op slotOp, Op frameOp, Op refOp) {
        std::vector<Operand> ops{p.home == Place::Home::Slot ? Operand::slot(p.slot)
                                                             : Operand::frame(p.frameHome())};
        ops.insert(ops.end(), p.indices.begin(), p.indices.end());
        if (p.home == Place::Home::Slot) noteSlotRead();
        const Op op = p.home == Place::Home::Slot    ? slotOp
                      : p.home == Place::Home::Frame ? frameOp
                                                     : refOp;
        return orDefault(p.missed, emit(op, homeType(p), std::move(ops), sl), sl);
    };
    switch (p.kind) {
        case Place::Kind::Frame: return emit(Op::Fload, p.type, {Operand::frame(p.frame)}, sl);
        case Place::Kind::Ref: {
            std::vector<Operand> ops{Operand::frame(p.frame)};
            if (p.leaf != 0) ops.push_back(constant(sir::u2(32), p.leaf).op);
            return emit(Op::LoadRef, p.type, std::move(ops), sl);
        }
        case Place::Kind::Slot:
            noteSlotRead();
            return emit(Op::Load, p.type, {Operand::slot(p.slot)}, sl);
        case Place::Kind::StringChar: {
            // Outside the string: 0 (table 6-9).
            const Val str = loadPlace(p.base[0], sl);
            return emit(Op::StrGet, p.type, {str.op, p.indices[0]}, sl);
        }
        case Place::Kind::Element: return home(Op::LoadElem, Op::LoadElem, Op::LoadRefElem);
        case Place::Kind::Concat: {
            std::vector<Operand> ops;
            ops.reserve(p.base.size());
            for (const Place& part : p.base)
                ops.push_back(loadPlace(part, sl).op);
            return emit(Op::Concat, p.type, std::move(ops), sl);
        }
        case Place::Kind::Bits: {
            const bool whole = p.indices.empty();
            const Val all = home(whole ? Op::Load : Op::LoadElem, whole ? Op::Fload : Op::LoadElem,
                                 whole ? Op::LoadRef : Op::LoadRefElem);
            return selectedBits(p, all, sl);
        }
    }
    unsupported(sl, "reading this target");
}

void Lowerer::storePlace(const Place& p, const Val& v, bool nonblocking, slang::SourceLocation sl,
                         std::optional<Val> delay, EventNbaCapture* event) {
    if (p.copied) unsupported(sl, "a write to this part of a union");
    if (p.part && p.kind == Place::Kind::Element)
        return storePlace(rowItem(p, sl), v, nonblocking, sl, std::move(delay), event);
    if (p.kind == Place::Kind::Bits && isReal(p.type)) {
        // A real member of a union (SIR_SPEC.md 4.5).
        Place bits = p;
        bits.type = integral(sir::isFourState(homeType(p)), false, p.width);
        storePlace(bits, coerce(bitsOfReal(coerce(v, p.type, sl), sl), bits.type, sl), nonblocking,
                   sl, std::move(delay), event);
        return;
    }
    // Each part of a concatenation is a target of its own (11.4.12).
    if (p.virtualMember && p.kind != Place::Kind::Concat && (nonblocking || delay || event)) {
        if (event != nullptr) {
            // The reference names the member of the instance that the handle
            // holds now; which one is known when the update runs.
            noteVirtual(p.frame, true, sl);
            captureNbaWrite(*event, p, v, sl);
            return;
        }
        storeVirtual(p, v, nonblocking, sl, std::move(delay));
        return;
    }
    if (p.virtualMember && p.kind != Place::Kind::Concat) noteVirtual(p.frame, true, sl);
    if (p.home == Place::Home::Object) {
        if (!p.receiver) throw std::logic_error("missing class receiver in lowering");
        const auto field = sir::ClassFieldId{p.container.object, p.leaf};
        const auto& metadata = design_.classes[field.declaring.index()].fields[field.index];
        if (nonblocking || delay || event) {
            // object.ref fixes the receiver and unpacked indices now, of a
            // property of any type but a container or an event. A packed
            // selection still goes through the ordinary ref NBA, so it
            // merges into the value present at delivery (10.4.2, 8.29).
            const auto type = metadata.type;
            if (metadata.constant || sir::isContainer(type) || type.kind == sir::TypeKind::Event)
                unsupported(sl, "class property nonblocking or delayed target");
            Place element = p;
            element.kind = Place::Kind::Element;
            element.type = type;
            const auto ref = objectReference(element, false, sl);
            const auto local = newFrameVar(ref.type);
            frameVar(local).target = type;
            emitVoid(Op::Fstore, {Operand::frame(local), ref.op}, sl);
            Place target = p;
            target.home = Place::Home::Ref;
            if (target.kind != Place::Kind::Bits) target.kind = Place::Kind::Ref;
            target.frame = local;
            target.leaf = 0;
            target.indices.clear();
            target.elem.reset();
            target.receiver.reset();
            storePlace(target, v, nonblocking, sl, delay, event);
            return;
        }
        if (p.kind == Place::Kind::Bits) {
            // The whole property goes through a private copy, so store.bits
            // decides what an invalid position writes, as for any variable
            // (11.5.1; VALUE_SEMANTICS.md 3.11). Nothing waits in between, so
            // other processes see one write.
            if (metadata.constant) unsupported(sl, "instance const property initialization target");
            Place element = p;
            element.kind = Place::Kind::Element;
            element.type = homeType(p);
            element.pos.reset();
            element.lsb = 0;
            element.width = 0;
            element.windowLsb = 0;
            element.windowWidth = 0;
            const sir::FrameVarId copy = newFrameVar(element.type);
            emitVoid(Op::Fstore, {Operand::frame(copy), loadPlace(element, sl).op}, sl);
            Place bits = p;
            bits.home = Place::Home::Frame;
            bits.frame = copy;
            bits.indices.clear();
            bits.elem.reset();
            bits.receiver.reset();
            storePlace(bits, v, false, sl);
            storePlace(element, emit(Op::Fload, element.type, {Operand::frame(copy)}, sl), false,
                       sl);
            return;
        }
        std::vector<Operand> ops{Operand::classField(field)};
        if (metadata.constant) {
            if (!b_.isSub || design_.subroutine(b_.sub).classRole != sir::ClassRole::Constructor ||
                design_.subroutine(b_.sub).classOwner != field.declaring || p.frame == sir::kNone ||
                !p.indices.empty())
                unsupported(sl, "instance const property initialization target");
            // A leaf with an initializer is set before the body runs
            // (beginClassConstructor), and a constant is set once (8.19):
            // for a leaf that a member default gives, the body's write
            // would be a second one.
            if (metadata.hasInitializer)
                unsupported(sl,
                            "constructor write to a const class property member with a default");
        } else {
            ops.push_back(p.receiver->op);
            ops.insert(ops.end(), p.indices.begin(), p.indices.end());
        }
        ops.push_back(coerce(v, p.type, sl).op);
        emitVoid(metadata.constant ? Op::ObjectInit : Op::ObjectWrite, std::move(ops), sl);
        return;
    }
    if (p.home == Place::Home::Slot && clockvars_.contains(p.slot))
        unsupported(sl, "write to a read-only clocking input");
    if (sir::isContainer(p.type) && !nonblocking && p.home != Place::Home::Heap) {
        checkKeys(v.type, p.type, sl);
        const auto ref = referencePlace(p, false, sl);
        emitVoid(Op::ContainerAssign, {Operand::typeRow(p.type.detail), ref.op, v.op}, sl);
        return;
    }
    if (p.home == Place::Home::Heap) {
        if (!p.receiver) throw std::logic_error("missing heap receiver in lowering");
        if (nonblocking)
            error(sl, "nonblocking assignment to a dynamically sized array element is illegal");
        if (p.kind == Place::Kind::Bits) {
            const auto ref = referencePlace(Place{.kind = Place::Kind::Element,
                                                  .home = Place::Home::Heap,
                                                  .indices = p.indices,
                                                  .type = p.heapElement,
                                                  .receiver = p.receiver,
                                                  .container = p.container,
                                                  .heapElement = p.heapElement},
                                            false, sl);
            const auto local = newFrameVar(sir::refType());
            frameVar(local).target = p.heapElement;
            emitVoid(Op::Fstore, {Operand::frame(local), ref.op}, sl);
            auto target = Operand::frame(local);
            target.lsb = p.windowLsb;
            target.width = p.windowWidth;
            const auto pos =
                p.pos ? *p.pos : constant(sir::s2(64), static_cast<std::uint64_t>(p.lsb));
            emitVoid(Op::StoreRefBits, {target, pos.op, coerce(v, p.type, sl).op}, sl);
        } else {
            const auto value = sir::isContainer(p.heapElement) ? v : coerce(v, p.heapElement, sl);
            std::vector<Operand> args{Operand::typeRow(p.container.detail), p.receiver->op};
            args.insert(args.end(), p.indices.begin(), p.indices.end());
            args.push_back(value.op);
            emitVoid(Op::ContainerWrite, std::move(args), sl);
        }
        return;
    }
    if (event != nullptr && p.kind != Place::Kind::Concat && p.kind != Place::Kind::StringChar) {
        captureNbaWrite(*event, p, v, sl);
        return;
    }
    const auto write = [&](Op blocking, Op nba, Op delayed, std::vector<Operand> ops) {
        if (delay) ops.push_back(delay->op);
        emitVoid(delay ? delayed : nonblocking ? nba : blocking, std::move(ops), sl);
    };
    // An automatic variable takes no NBA (10.4.2): not through a ref either,
    // unless the ref names a whole static variable (nba.ref).
    const auto noNba = [&] {
        if (nonblocking) unsupported(sl, "nonblocking assignment to an automatic variable");
    };
    // A delayed continuous assignment, gate or UDP output writes a slot
    // range with drive.delay (SIR_SPEC.md 5.4).
    if (b_.delays) {
        // A whole slot or constant bits of one; the other places have no
        // slot to look up.
        const bool whole = p.kind == Place::Kind::Slot;
        const bool bits = p.kind == Place::Kind::Bits && p.home == Place::Home::Slot && !p.pos &&
                          (p.indices.empty() || p.elem.has_value());
        const bool element =
            p.kind == Place::Kind::Element && p.home == Place::Home::Slot && p.elem.has_value();
        if (!whole && !bits && !element) unsupported(sl, "a delayed write of this target");
        const sir::Slot& slot = design().slot(p.slot);
        const bool part = bits && p.lsb >= 0 && p.lsb + p.width <= slot.type.width;
        if (!whole && !part && !element) unsupported(sl, "a delayed write of this target");
        if (slot.kind == sir::SlotKind::Nettype && !part && writesNettype({{p, v}}))
            return driveWhole({{p, v}}, sl);
        const Val dv = coerce(v, p.type, sl);
        Operand target = part ? Operand::slot(p.slot, static_cast<std::uint32_t>(p.lsb), p.width)
                              : Operand::slot(p.slot);
        if (p.elem) {
            target.firstElem = *p.elem;
            target.numElems = 1;
        }
        emitVoid(Op::DriveDelay,
                 {target, dv.op, (*b_.delays)[0].op, (*b_.delays)[1].op, (*b_.delays)[2].op}, sl);
        noteWrite(rangeOf(p));
        return;
    }
    switch (p.kind) {
        case Place::Kind::Frame: {
            noNba();
            const Val fv = coerce(v, p.type, sl);
            emitVoid(Op::Fstore, {Operand::frame(p.frame), fv.op}, sl);
            return;
        }
        case Place::Kind::Ref: {
            std::vector<Operand> ops{Operand::frame(p.frame)};
            if (p.leaf != 0) ops.push_back(constant(sir::u2(32), p.leaf).op);
            ops.push_back(coerce(v, p.type, sl).op);
            write(Op::StoreRef, Op::NbaRef, Op::NbaRefDelay, std::move(ops));
            return;
        }
        case Place::Kind::Slot: {
            const Val sv = coerce(v, p.type, sl);
            write(Op::Store, Op::Nba, Op::NbaDelay, {Operand::slot(p.slot), sv.op});
            noteWrite(rangeOf(p));
            return;
        }
        case Place::Kind::StringChar: {
            const Val c = coerce(v, sir::u2(8), sl);
            if (event != nullptr) {
                captureNbaStringChar(*event, p, c, sl);
                return;
            }
            if (nonblocking || delay) {
                // An NBA keeps the string, the character's index and the
                // byte, and writes the byte into the string held when it
                // applies, not the whole string as it is now
                // (SCHEDULER_SPEC.md 13).
                const Place& str = p.base[0];
                std::vector<Operand> ops;
                if (str.kind == Place::Kind::Slot ||
                    (str.kind == Place::Kind::Element && str.home == Place::Home::Slot)) {
                    ops.push_back(Operand::slot(str.slot));
                    ops.insert(ops.end(), str.indices.begin(), str.indices.end());
                    noteWrite(sir::SlotRange{str.slot, 0, 0, 0, 0});
                } else if ((str.kind == Place::Kind::Ref && str.leaf == 0) ||
                           (str.kind == Place::Kind::Element && str.home == Place::Home::Ref)) {
                    ops.push_back(
                        Operand::frame(str.kind == Place::Kind::Ref ? str.frame : str.frameHome()));
                    ops.insert(ops.end(), str.indices.begin(), str.indices.end());
                } else {
                    noNba();
                    unsupported(sl, "nonblocking assignment to this string character");
                }
                ops.push_back(p.indices[0]);
                ops.push_back(c.op);
                if (delay) ops.push_back(delay->op);
                emitVoid(delay ? Op::NbaStrCharDelay : Op::NbaStrChar, std::move(ops), sl);
                return;
            }
            // s[i] = c is s.putc(i, c) (6.16.2): the new string to s.
            const Type st{sir::TypeKind::String, 0};
            const Val str = loadPlace(p.base[0], sl);
            const Val n =
                emit(Op::Builtin, st, {Operand::str("putc"), str.op, p.indices[0], c.op}, sl);
            storePlace(p.base[0], n, nonblocking, sl, delay, event);
            return;
        }
        case Place::Kind::Concat: {
            // Each part gets its bits of the value, the most significant
            // part the most significant bits.
            const Val all = coerce(v, p.type, sl);
            asOneWrite(nonblocking, delay, event, sl, [&] {
                std::uint32_t lsb = p.width;
                Stores parts;
                for (const Place& part : p.base) {
                    const std::uint32_t w = part.type.width;
                    lsb -= w;
                    parts.emplace_back(part, emit(Op::Partsel,
                                                  integral(sir::isFourState(all.type), false, w),
                                                  {all.op, constant(sir::u2(32), lsb).op}, sl));
                }
                storeEach(parts, nonblocking, sl, delay, event);
            });
            return;
        }
        case Place::Kind::Element: {
            const Val ev = coerce(v, p.type, sl);
            if (p.home != Place::Home::Slot) {
                // Through a ref, an NBA with or without a delay goes to the
                // static variable it names (nba.ref.elem, checked at run
                // time); a frame's own element takes none (10.4.2).
                const bool refNba = p.home == Place::Home::Ref && (nonblocking || delay);
                if (!refNba) noNba();
                std::vector<Operand> ops{Operand::frame(p.frameHome())};
                ops.insert(ops.end(), p.indices.begin(), p.indices.end());
                ops.push_back(ev.op);
                if (refNba) {
                    if (delay) ops.push_back(delay->op);
                    emitVoid(delay ? Op::NbaRefElemDelay : Op::NbaRefElem, std::move(ops), sl);
                    return;
                }
                emitVoid(p.home == Place::Home::Frame ? Op::StoreElem : Op::StoreRefElem,
                         std::move(ops), sl);
                return;
            }
            std::vector<Operand> ops{Operand::slot(p.slot)};
            ops.insert(ops.end(), p.indices.begin(), p.indices.end());
            ops.push_back(ev.op);
            write(Op::StoreElem, Op::NbaElem, Op::NbaElemDelay, std::move(ops));
            noteWrite(rangeOf(p));
            return;
        }
        case Place::Kind::Bits: {
            const Val pv = coerce(v, p.type, sl);
            Operand target =
                p.home == Place::Home::Slot ? Operand::slot(p.slot) : Operand::frame(p.frameHome());
            target.lsb = p.windowLsb;
            target.width = p.windowWidth;
            const Val pos =
                p.pos ? *p.pos : constant(sir::s2(64), static_cast<std::uint64_t>(p.lsb));
            if (p.home != Place::Home::Slot) {
                const bool refNba = p.home == Place::Home::Ref && (nonblocking || delay);
                if (!refNba) noNba();
                std::vector<Operand> ops{target};
                ops.insert(ops.end(), p.indices.begin(), p.indices.end());
                ops.push_back(pos.op);
                ops.push_back(pv.op);
                if (refNba) {
                    if (delay) ops.push_back(delay->op);
                    emitVoid(delay ? Op::NbaRefBitsDelay : Op::NbaRefBits, std::move(ops), sl);
                    return;
                }
                emitVoid(p.home == Place::Home::Frame ? Op::StoreBits : Op::StoreRefBits,
                         std::move(ops), sl);
                return;
            }
            const sir::Slot& slot = design().slot(p.slot);
            if (!p.pos && p.indices.empty() && p.windowWidth == 0) {
                // A constant part of a whole variable: an ordinary store to a
                // slot range. A part wholly outside writes nothing (3.11).
                if (p.lsb >= static_cast<std::int64_t>(slot.type.width) ||
                    p.lsb + static_cast<std::int64_t>(p.width) <= 0)
                    return;
                if (p.lsb >= 0 && p.lsb + p.width <= slot.type.width) {
                    write(
                        Op::Store, Op::Nba, Op::NbaDelay,
                        {Operand::slot(p.slot, static_cast<std::uint32_t>(p.lsb), p.width), pv.op});
                    noteWrite(rangeOf(p));
                    return;
                }
            }
            std::vector<Operand> ops{target};
            ops.insert(ops.end(), p.indices.begin(), p.indices.end());
            ops.push_back(pos.op);
            ops.push_back(pv.op);
            write(Op::StoreBits, Op::NbaBits, Op::NbaBitsDelay, std::move(ops));
            noteWrite(rangeOf(p));
            return;
        }
    }
}

}  // namespace kirimasim::front
