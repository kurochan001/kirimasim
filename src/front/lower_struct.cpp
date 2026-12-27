// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of unpacked structures and arrays of them (SIR_SPEC.md 4.2).
//
// A variable of an unpacked structure type has one slot, or one frame
// variable when it is automatic, for each innermost member (a leaf), in
// declaration order. An array of structures has the same slots with the
// array's dimensions in front: a[i].x is element i of the slot of x. A
// member is then read and written like a variable of its own type, inside
// the element its indices choose. A whole structure or array of them is
// assigned member by member and element by element: from an assignment
// pattern, whose elements slang gives in order, or from another one of
// the same type, leaf by leaf; every value first, then every write
// (VALUE_SEMANTICS.md 3.13).

#include <cstdint>
#include <deque>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/SubroutineSymbols.h"

namespace kirimasim::front {

namespace {

/// The expression without the conversions slang puts around an aggregate.
const ast::Expression& unwrapAggregate(const ast::Expression& e) {
    const ast::Expression* r = &e;
    while (r->kind == ast::ExpressionKind::Conversion && !appliesBounds(*r) &&
           !Lowerer::regroupsBits(*r) &&
           Lowerer::isAggregate(*r->as<ast::ConversionExpression>().operand().type))
        r = &r->as<ast::ConversionExpression>().operand();
    return *r;
}

}  // namespace

bool hasMemberDefaults(const ast::Type& t) {
    // A union begins with the default value of its first member (7.3).
    std::vector<sir::ArrayDim> dims;
    const auto& element = arrayElement(t, dims).getCanonicalType();
    if (isOverlay(element))
        return hasMemberDefaults(element.as<ast::UnpackedUnionType>().fields.front()->getType());
    const auto st = recordElement(t);
    if (!st) return false;
    for (const auto& f : st->parts())
        if (f.getInitializer() != nullptr || hasMemberDefaults(f.getType())) return true;
    return false;
}

bool Lowerer::isUnpackedMember(const ast::Expression& e) {
    // A member of a structure in an untagged union is a part of that union,
    // which has no storage of its own (SIR_SPEC.md 4.5).
    return e.kind == ast::ExpressionKind::MemberAccess &&
           recordOf(*e.as<ast::MemberAccessExpression>().value().type).has_value() &&
           overlayAround(e) == nullptr;
}

Lowerer::Storage Lowerer::leafAt(Storage s, std::uint32_t off) {
    // The leaves of a structure are consecutive slots, or consecutive frame
    // variables (SIR_SPEC.md 4.2): the one place a leaf's number is counted.
    for (auto& missed : s.missed)
        missed.leaf += off;
    if (s.object)
        s.field.index += off;
    else if (s.frame)
        s.var = sir::FrameVarId{s.var.index() + off};
    else
        s.slot = sir::SlotId{s.slot.index() + off};
    return s;
}

Lowerer::Storage Lowerer::selectMember(Storage s, const ast::Type& container,
                                       std::vector<sir::Operand> select, slang::SourceLocation sl) {
    if (s.selects.empty()) {
        s.selectsAt = sl;
        s.family = containerLeaves(container);
        s.familyFirst = s.object ? s.field.index : s.frame ? s.var.index() : s.slot.index();
    }
    s.selects.push_back(std::move(select));
    return s;
}

Lowerer::Storage Lowerer::withIndex(Storage s, std::int64_t index) {
    const bool dynamic = s.dynamic;
    addIndex(s, constant(sir::s2(64), static_cast<std::uint64_t>(index)));
    s.dynamic = dynamic;
    s.constIdx.push_back(index);
    return s;
}

std::int64_t Lowerer::lengthAt(const Storage& s) {
    if (s.slice) return s.slice->count;
    const sir::ArrayDim d = dimsOf(storageBase(s))[s.elem.size()];
    return (d.left <= d.right ? d.right - d.left : d.left - d.right) + 1;
}

// The position that begins or ends an indexed slice, in a signed type that
// also holds those of the slice's elements: an index outside the array must
// not wrap around into it (7.4.6, 11.5.1).
Val Lowerer::slicePosition(const ast::Expression& index, slang::SourceLocation sl) {
    const Val position = lowerExpr(index);
    if (!sir::isIntegral(position.type)) unsupported(sl, "index of this type");
    const std::uint32_t width = position.type.width;
    const bool fits = width < 64 || (width == 64 && sir::isSigned(position.type));
    const std::uint32_t wide = fits ? 64 : width + 2;
    return coerce(position, sir::isFourState(position.type) ? sir::s4(wide) : sir::s2(wide), sl);
}

Val Lowerer::movedPosition(const Val& at, std::int64_t elements, slang::SourceLocation sl) {
    if (elements == 0) return at;
    // constant() sets the low word alone, which is a negative number only in
    // a type of one word.
    const bool back = elements < 0 && at.type.width > 64;
    const auto distance = static_cast<std::uint64_t>(back ? -elements : elements);
    return emit(back ? sir::Op::Sub : sir::Op::Add, at.type,
                {at.op, constant(at.type, distance).op}, sl);
}

Lowerer::Storage Lowerer::nthAt(Storage s, std::int64_t k, slang::SourceLocation sl) {
    // The one place an array is walked from its left end, in the direction
    // of its own dimension (7.6), or a slice of it (VALUE_SEMANTICS.md 3.13).
    const sir::ArrayDim d = dimsOf(storageBase(s))[s.elem.size()];
    const std::int64_t step = d.left <= d.right ? k : -k;
    if (!s.slice) return withIndex(std::move(s), d.left + step);
    const Storage::Slice slice = *s.slice;
    s.slice.reset();
    if (!slice.leftAt) return elementAt(std::move(s), slice.left + step, d, *slice.element);
    return elementAt(std::move(s), movedPosition(*slice.leftAt, step, sl), d, *slice.element);
}

bool Lowerer::isArrayLeaf(const Storage& s) {
    // Dimensions left beyond the indices: the leaf of an element of an
    // array of structures, in a slot or behind a ref, is not an array.
    if (!s.selects.empty()) return false;  // Leaves without dimensions.
    return dimsOf(storageBase(s)).size() > s.elem.size();
}

Lowerer::ArrayBase Lowerer::storageBase(const Storage& s) {
    if (s.object) return {*s.object, s.field};
    if (!s.frame) return s.slot;
    const bool ref = frameVar(s.var).type.kind == sir::TypeKind::Ref;
    return {ref ? Place::Home::Ref : Place::Home::Frame, s.var};
}

std::vector<std::int64_t> Lowerer::fixedIndices(const Storage& s, slang::SourceLocation sl) {
    if (s.dynamic) unsupported(sl, "an array member of an element chosen at run time");
    return s.constIdx;
}

// An outer array or structure still expects one type per storage leaf.
// A container of records needs one column per record leaf (SIR_SPEC 4.2).
// Diagnose that boundary before typeOf can lose the enclosing declaration.
sir::Type Lowerer::storageLeafType(const ast::Type& element, std::span<const sir::ArrayDim> dims,
                                   std::string_view member, slang::SourceLocation sl) {
    if (!member.empty() || !dims.empty()) {
        std::vector<ContainerLevel> levels;
        if (recordContainer(element, &levels)) {
            std::string why;
            if (!member.empty()) {
                if (member.starts_with('.')) member.remove_prefix(1);
                why = "unpacked structure member '" + std::string(member) + "' containing ";
            } else {
                why = "a fixed-size array of ";
            }
            for (const auto& level : levels) {
                switch (level.kind) {
                    case ContainerLevel::Kind::Queue: why += "queues of "; break;
                    case ContainerLevel::Kind::DynArray: why += "dynamic arrays of "; break;
                    case ContainerLevel::Kind::Assoc: why += "associative arrays of "; break;
                }
            }
            unsupported(sl, why + "unpacked structures");
        }
    }
    return typeOf(element, sl);
}

std::vector<sir::Type> Lowerer::structContainerTypes(const ast::ValueSymbol& v,
                                                     std::vector<Leaf>& leaves,
                                                     slang::SourceLocation sl) {
    std::vector<ContainerLevel> levels;
    if (const auto record = recordContainer(v.getType(), &levels))
        structLeaves(record->type(), "", leaves);
    std::vector<sir::Type> types;
    types.reserve(leaves.size());
    for (auto& leaf : leaves) {
        types.push_back(wrapLevels(levels, leaf, sl));
        leaf.value = nullptr;
    }
    return types;
}

// The member containers of a dynamic container of structures (SIR_SPEC.md
// 4.2), named <variable>.<member> as the slots of a structure are.
sir::SlotId Lowerer::structContainerSlots(const ast::ValueSymbol& v, slang::SourceLocation sl) {
    if (auto it = structSlots_.find(&v); it != structSlots_.end()) return it->second;
    std::vector<Leaf> leaves;
    const auto types = structContainerTypes(v, leaves, sl);
    const auto first = static_cast<sir::SlotId>(design_.slots.size());
    for (std::size_t k = 0; k < leaves.size(); ++k)
        newSlot(v, leaves[k].path, *leaves[k].type, {}, sl, false, &types[k]);
    structSlots_.emplace(&v, first);
    return first;
}

sir::FrameVarId Lowerer::structContainerFrameVars(const ast::VariableSymbol& v,
                                                  slang::SourceLocation sl) {
    if (auto it = b_.structFrames.find(&v); it != b_.structFrames.end()) return it->second;
    std::vector<Leaf> leaves;
    const auto types = structContainerTypes(v, leaves, sl);
    const auto first = static_cast<sir::FrameVarId>(frameVars().size());
    for (std::size_t k = 0; k < leaves.size(); ++k)
        frameVars().push_back({std::string(v.name) + leaves[k].path, types[k], sir::kNone, {}, {}});
    b_.structFrames.emplace(&v, first);
    ownFrame(v, first, static_cast<std::uint32_t>(leaves.size()));
    return first;
}

sir::FrameVarId Lowerer::structFrameVars(const ast::VariableSymbol& v, slang::SourceLocation sl) {
    if (auto it = b_.structFrames.find(&v); it != b_.structFrames.end()) return it->second;
    std::vector<Leaf> leaves;
    structLeaves(v.getType(), "", leaves);
    const auto first = static_cast<sir::FrameVarId>(frameVars().size());
    for (const Leaf& l : leaves) {
        // A leaf of an array of structures has the array's dimensions in
        // front (SIR_SPEC.md 4.2).
        std::vector<sir::ArrayDim> dims = l.dims;
        const ast::Type& element = arrayElement(*l.type, dims);
        const sir::Type t = storageLeafType(element, dims, l.path, sl);
        frameVars().push_back({std::string(v.name) + l.path,
                               t,
                               memoryDeclType(element, dims, sl),
                               std::move(dims),
                               {}});
    }
    b_.structFrames.emplace(&v, first);
    ownFrame(v, first, static_cast<std::uint32_t>(leaves.size()));
    return first;
}

std::optional<Lowerer::Storage> Lowerer::storageOf(const ast::Expression& e,
                                                   slang::SourceLocation sl, bool slices) {
    std::optional<Storage> st = storageAt(e, sl, slices);
    // What a read of it adds to the implicit sensitivity, for every
    // expression that names unpacked storage in slots (sensitivityOf).
    if (st) {
        st->reads.clear();
        // Only the selected leaf has a private sample. Keep its indices,
        // which were lowered at the same history depth as the leaf.
        if (const auto sample = boundSampleSlot(e))
            st->slot = *sample;
        else if (!st->frame && !st->object && st->selects.empty())
            if (auto ranges = sensitivityOf(e, st->slot)) st->reads = std::move(*ranges);
    }
    return st;
}

Lowerer::Storage::Slice Lowerer::sliceOf(const ast::RangeSelectExpression& rs, sir::ArrayDim d,
                                         slang::SourceLocation sl) {
    const bool up = d.left <= d.right;
    Storage::Slice slice;
    slice.count = static_cast<std::int64_t>(rs.type->getCanonicalType().getFixedRange().width());
    slice.element = rs.type->getArrayElementType();
    const std::int64_t back = slice.count - 1;
    if (rs.getSelectionKind() == ast::RangeSelectionKind::Simple) {
        const std::optional<std::int64_t> left = constInt(rs.left());
        const std::optional<std::int64_t> right = constInt(rs.right());
        if (!left || !right || (*left != *right && (*left <= *right) != up))
            unsupported(sl, "a slice of this range");
        slice.left = *left;
        return slice;
    }
    // The left end of b+:w and b-:w, in the dimension's direction.
    const bool plus = rs.getSelectionKind() == ast::RangeSelectionKind::IndexedUp;
    const std::int64_t offset = plus ? (up ? 0 : back) : (up ? -back : 0);
    if (const std::optional<std::int64_t> b = constInt(rs.left())) {
        observeRuntimeConstant(rs.left());
        slice.left = *b + offset;
    } else {
        slice.leftAt = movedPosition(slicePosition(rs.left(), sl), offset, sl);
    }
    return slice;
}

std::optional<Lowerer::Storage> Lowerer::storageAt(const ast::Expression& e,
                                                   slang::SourceLocation sl, bool slices) {
    if (const auto* part = refPart(e)) return storageAt(*part, sl, slices);
    if (e.kind == ast::ExpressionKind::Call && !e.as<ast::CallExpression>().isSystemCall()) {
        // A function's value in arguments: the frame variables that receive it,
        // the call made now (SIR_SPEC.md 8).
        const auto& c = e.as<ast::CallExpression>();
        const ast::Type& rt = std::get<0>(c.subroutine)->getReturnType();
        if (!returnsInArguments(rt)) return std::nullopt;
        return callAggregate(c);
    }
    if (e.kind == ast::ExpressionKind::Call) return arrayMethodStorage(e, sl);
    if (regroupsBits(e) && (isAggregate(*e.type) || recordContainer(*e.type).has_value()))
        return castStorage(e);
    if (isAggregate(*e.type) && appliesBounds(e)) {
        // A fixed-size array of bounded queues, held in variables of its type.
        const auto& type = e.type->getCanonicalType();
        Storage held = tempStorage(type, sl);
        Stores stores;
        if (isPattern(e)) {
            const auto elements = patternElements(e);
            if (static_cast<std::int64_t>(elements.size()) != lengthAt(held))
                unsupported(sl, "assignment pattern of this size");
            for (std::size_t k = 0; k < elements.size(); ++k)
                assignAggregate(nthAt(held, static_cast<std::int64_t>(k), sl),
                                *type.getArrayElementType(), *elements[k], stores, sl);
        } else
            assignAggregate(held, type, e.as<ast::ConversionExpression>().operand(), stores, sl);
        flushStores(stores, false, sl);
        return held;
    }
    if (e.kind != ast::ExpressionKind::RangeSelect && overlayAround(e) != nullptr) {
        if (!isAggregate(*e.type)) return std::nullopt;
        return overlaidCopy(e, sl);
    }
    if (isUnpackedMember(e)) {
        // A member: the structure's leaves, from the member's first one.
        const auto& m = e.as<ast::MemberAccessExpression>();
        if (m.member.kind != ast::SymbolKind::Field) return std::nullopt;
        std::optional<Storage> base = storageOf(m.value(), sl);
        if (!base) return std::nullopt;
        const auto& field = m.member.as<ast::FieldSymbol>();
        const Record whole = theRecord(*m.value().type);
        if (whole.tag() != nullptr) checkTag(*base, field, sl);
        return leafAt(std::move(*base), leafOffset(whole, field));
    }
    if (e.kind == ast::ExpressionKind::ElementSelect) {
        std::vector<ContainerLevel> levels;
        if (recordContainer(*e.as<ast::ElementSelectExpression>().value().type, &levels)) {
            // An element of a container of structures: the same select in
            // every member container (SIR_SPEC.md 4.2), evaluated now.
            const auto& es = e.as<ast::ElementSelectExpression>();
            std::optional<Storage> base = storageOf(es.value(), sl);
            if (!base) return std::nullopt;
            std::vector<sir::Operand> select;
            if (levels.front().kind == ContainerLevel::Kind::Assoc)
                select = associativeKey(es.selector(), *es.value().type, sl);
            else if (namesLast(es.selector()) && !substitutions_.contains(&es.selector())) {
                // All member queues have the same indices (SIR_SPEC 4.2).
                // Use the first one for $ and share the index across the leaves.
                const auto member = loadStorage(*base, sl);
                select = {containerIndex(es.selector(), member, member.type, sl).op};
            } else
                select = {lowerExpr(es.selector()).op};
            return selectMember(std::move(*base), *es.value().type, std::move(select), sl);
        }
    }
    if (e.kind == ast::ExpressionKind::ElementSelect) {
        // An element of an array of structures: the array's leaves with one
        // more index, evaluated now.
        const auto& es = e.as<ast::ElementSelectExpression>();
        const ast::Type& vt = es.value().type->getCanonicalType();
        if (vt.kind != ast::SymbolKind::FixedSizeUnpackedArrayType) return std::nullopt;
        std::optional<Storage> base = storageOf(es.value(), sl);
        if (!base) return std::nullopt;
        const auto range = vt.getFixedRange();
        const sir::ArrayDim dim{range.left, range.right};
        if (const std::optional<std::int64_t> c = constInt(es.selector())) {
            observeRuntimeConstant(es.selector());
            return elementAt(std::move(*base), *c, dim, *e.type);
        }
        const Val iv = lowerExpr(es.selector());
        if (!sir::isIntegral(iv.type)) unsupported(sl, "index of this type");
        return elementAt(std::move(*base), iv, dim, *e.type);
    }
    if (slices && e.kind == ast::ExpressionKind::RangeSelect &&
        e.as<ast::RangeSelectExpression>().value().type->getCanonicalType().kind ==
            ast::SymbolKind::FixedSizeUnpackedArrayType) {
        // A slice of a fixed-size array: the array's storage with its next
        // dimension cut to the elements selected, the position evaluated
        // now (VALUE_SEMANTICS.md 3.13).
        const auto& rs = e.as<ast::RangeSelectExpression>();
        std::optional<Storage> base = storageOf(rs.value(), sl);
        if (!base) return std::nullopt;
        const std::vector<sir::ArrayDim>& dims = dimsOf(storageBase(*base));
        if (base->elem.size() >= dims.size()) return std::nullopt;
        base->slice = sliceOf(rs, dims[base->elem.size()], sl);
        return base;
    }
    if (e.kind == ast::ExpressionKind::MemberAccess &&
        e.as<ast::MemberAccessExpression>().value().type->isVirtualInterface())
        return interfaceStorage(e.as<ast::MemberAccessExpression>(), sl);
    const ast::Symbol* sym = namedSymbol(e);
    if (const auto item = iterators_.find(sym); item != iterators_.end()) {
        if (const auto* storage = std::get_if<Storage>(&item->second)) return *storage;
        return std::nullopt;
    }
    const ast::Symbol* named = e.kind == ast::ExpressionKind::MemberAccess
                                   ? &e.as<ast::MemberAccessExpression>().member
                                   : sym;
    if (named != nullptr && named->kind == ast::SymbolKind::ClassProperty &&
        named->as<ast::ClassPropertySymbol>().lifetime != ast::VariableLifetime::Static &&
        (isAggregate(named->as<ast::ClassPropertySymbol>().getType()) ||
         recordContainer(named->as<ast::ClassPropertySymbol>().getType()).has_value())) {
        // A structure or a fixed-size array held by a class property: its
        // field, or its leaf fields, in the object the expression names, or
        // in this object inside a method.
        const auto& property = named->as<ast::ClassPropertySymbol>();
        const auto found = classFields_.find(&property);
        if (found == classFields_.end()) return std::nullopt;
        Storage st;
        if (e.kind == ast::ExpressionKind::MemberAccess)
            st.object = lowerClassReference(e.as<ast::MemberAccessExpression>().value());
        else
            st.object = classReceiver(sl);
        st.field = found->second;
        return st;
    }
    if (e.kind == ast::ExpressionKind::MemberAccess) {
        const auto& member = e.as<ast::MemberAccessExpression>();
        if ((member.member.kind == ast::SymbolKind::ClassProperty &&
             member.member.as<ast::ClassPropertySymbol>().lifetime ==
                 ast::VariableLifetime::Static) ||
            member.member.kind == ast::SymbolKind::Parameter) {
            // Static members and value parameters (8.5) alias their
            // declaring slot, including through null. Preserve receiver
            // effects without dereferencing it (8.9).
            lowerExpr(member.value());
            sym = &member.member;
        }
    }
    if (sym != nullptr && sym->kind == ast::SymbolKind::Parameter &&
        isAggregate(sym->as<ast::ParameterSymbol>().getType())) {
        Storage st;
        st.slot = paramSlot(sym->as<ast::ParameterSymbol>(), sl);
        return st;
    }
    if (const auto it = b_.structFrames.find(sym); it != b_.structFrames.end())
        return Storage{.frame = true, .var = it->second};
    if (sym == nullptr) return std::nullopt;
    // The value that an attempt of an assertion has (16.10).
    if (const auto it = assertionLocals_.find(sym); it != assertionLocals_.end())
        return Storage{.slot = it->second};
    if (const std::optional<sir::FrameVarId> f = findFrameVar(*sym))
        return Storage{.frame = true, .var = *f};
    if (!isVariable(*sym) && sym->kind != ast::SymbolKind::Net) return std::nullopt;
    const auto& v = sym->as<ast::ValueSymbol>();
    Storage st;
    if (recordElement(v.getType()).has_value()) {
        if (!inSlot(*sym)) unsupported(sl, "automatic variable '" + std::string(v.name) + "' here");
        st.slot = structSlots(v, sl);
        return st;
    }
    if (recordContainer(v.getType()).has_value()) {
        if (!inSlot(*sym)) unsupported(sl, "automatic variable '" + std::string(v.name) + "' here");
        st.slot = structContainerSlots(v, sl);
        return st;
    }
    if (!inSlot(*sym)) return std::nullopt;
    st.slot = slotOf(v, sl);
    return st;
}

Lowerer::Place Lowerer::storagePlace(Storage st) {
    // One single leaf: a frame variable, a whole slot, the element of an
    // array of structures, or a field of an object.
    if (!st.selects.empty()) {
        // The element of a member container (SIR_SPEC.md 4.2), as a write
        // target: each select goes through the container that the previous
        // one names, by references that create associative entries (7.8.7).
        const auto sl = st.selectsAt;
        const auto chain = [&](Storage member) {
            auto selects = std::move(member.selects);
            member.selects.clear();
            Place p = storagePlace(std::move(member));
            for (auto& select : selects) {
                Place q;
                q.kind = Place::Kind::Element;
                q.home = Place::Home::Heap;
                q.container = p.type;
                q.receiver = referencePlace(p, false, sl);
                q.indices = std::move(select);
                q.type = q.heapElement = design_.typeEntry(p.type.detail).value;
                p = std::move(q);
            }
            return p;
        };
        // A write creates the associative entry in every member container,
        // so that all of them keep the same keys.
        const std::uint32_t own = st.object  ? st.field.index
                                  : st.frame ? st.var.index()
                                             : st.slot.index();
        for (std::uint32_t k = 0; k < st.family; ++k) {
            if (st.familyFirst + k == own) continue;
            const Place sibling = chain(leafAt(st, st.familyFirst + k - own));
            if (sibling.container.kind != sir::TypeKind::Assoc) continue;
            if (!sir::isClass(sibling.type)) {
                referencePlace(sibling, false, sl);  // assoc.cell creates it
                continue;
            }
            // An element of a class type has no reference (SIR_SPEC.md 5.8):
            // the entry is written with null when it is missing.
            if (!sibling.receiver) throw std::logic_error("missing heap receiver in lowering");
            const Val container =
                emit(sir::Op::LoadRef, sibling.container, {sibling.receiver->op}, sl);
            std::vector<sir::Operand> find{container.op};
            find.insert(find.end(), sibling.indices.begin(), sibling.indices.end());
            const Val at = emit(sir::Op::AssocFind, sir::s2(64), std::move(find), sl);
            const Val missing =
                emit(sir::Op::Lt, sir::u2(1), {at.op, constant(sir::s2(64), 0).op}, sl);
            const sir::BlockId make = newBlock();
            const sir::BlockId done = newBlock();
            terminate(sir::Op::BrIf,
                      {missing.op, sir::Operand::block(make), sir::Operand::block(done)}, sl);
            setBlock(make);
            storePlace(sibling, constant(sibling.type, 0), false, sl);
            jump(done, sl);
            setBlock(done);
        }
        return chain(std::move(st));
    }
    Place p;
    p.tags = std::move(st.tags);
    p.copied = st.copied;
    p.missed = std::move(st.missed);
    if (st.object) {
        p.home = Place::Home::Object;
        p.kind = Place::Kind::Element;
        p.container = sir::classType(st.field.declaring);
        p.leaf = st.field.index;
        p.receiver = st.object;
        p.type = design_.classes[st.field.declaring.index()].fields[st.field.index].type;
        p.indices = std::move(st.elem);
        return p;
    }
    if (st.frame) {
        // An automatic variable, or what a ref argument refers to (SIR_SPEC.md 8).
        const sir::FrameVar& fv = frameVar(st.var);
        const bool ref = fv.type.kind == sir::TypeKind::Ref;
        p.kind = ref ? Place::Kind::Ref : Place::Kind::Frame;
        p.frame = st.var;
        p.type = ref ? fv.target : fv.type;
        if (!fv.dims.empty()) {
            p.kind = Place::Kind::Element;
            p.home = ref ? Place::Home::Ref : Place::Home::Frame;
            p.indices = std::move(st.elem);
        } else if (ref)
            p.home = Place::Home::Ref;
        throughInterface(p);
        return p;
    }
    const sir::Slot& slot = design().slot(st.slot);
    p.slot = st.slot;
    p.type = slot.type;
    p.reads = std::move(st.reads);
    if (st.elem.empty()) {
        p.kind = Place::Kind::Slot;
        return p;
    }
    p.kind = Place::Kind::Element;
    p.indices = std::move(st.elem);
    if (!st.dynamic) p.elem = constElementOf(slot, st.constIdx);
    return p;
}

void Lowerer::assignStruct(Storage dst, const ast::Type& t, const ast::Expression& rhs, Stores& out,
                           slang::SourceLocation sl) {
    const Record st = theRecord(t);
    const ast::Expression& r = unwrapAggregate(rhs);
    if (r.kind == ast::ExpressionKind::TaggedUnion)
        return assignTagged(dst, r.as<ast::TaggedUnionExpression>(), out, sl);
    if (isPattern(r)) {
        // One element per member, in declaration order (10.9.2).
        const std::vector<const ast::Expression*> elems = patternElements(r);
        if (elems.size() != st.fields().size()) unsupported(sl, "assignment pattern of this size");
        std::uint32_t off = 0;
        for (std::size_t i = 0; i < elems.size(); ++i) {
            const ast::Type& ft = st.fields()[i]->getType();
            assignAggregate(leafAt(dst, off), ft, *elems[i], out, sl);
            off += leafCount(ft);
        }
        return;
    }
    // An element popped from a queue of structures (7.10.2.6).
    if (std::vector<Val> popped; structContainerPop(r, popped, sl)) {
        std::vector<Place> places;
        storagePlaces(dst, t, places, sl);
        if (places.size() != popped.size()) throw std::logic_error("popped structure shape");
        for (std::size_t k = 0; k < places.size(); ++k) {
            const sir::Type type = places[k].type;
            out.emplace_back(std::move(places[k]), snapshotValue(coerce(popped[k], type, sl), sl));
        }
        return;
    }
    // Another structure of the same type (6.22.2): leaf by leaf.
    const std::optional<Storage> src =
        recordOf(*r.type).has_value() ? storageOf(r, sl) : std::nullopt;
    if (!src) unsupported(sl, "assignment of this unpacked structure value");
    copyAggregate(std::move(dst), *src, t, out, sl);
}

void Lowerer::assignAggregate(Storage dst, const ast::Type& t, const ast::Expression& rhs,
                              Stores& out, slang::SourceLocation sl) {
    const ast::Expression& expression = unwrapAggregate(rhs);
    if (!dst.selects.empty() &&
        t.getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        auto whole = storagePlace(std::move(dst));
        const auto value = elementValue(rhs, t, whole.type, sl);
        out.emplace_back(std::move(whole), value);
        return;
    }
    if (regroupsBits(expression) && castToPlaces(dst, expression, out)) return;
    // A structure is one element of its own: with an X condition and
    // unequal branches it takes its type's default (11.4.11, Table 7-1).
    const bool record = recordOf(t).has_value();
    if ((t.getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType || record) &&
        expression.kind == ast::ExpressionKind::ConditionalOp) {
        const auto& conditional = expression.as<ast::ConditionalExpression>();
        Val condition = conditionalPredicate(conditional);
        if (condition.type.width != 1 || sir::isSigned(condition.type))
            condition =
                emit(sir::Op::Truth, sir::isFourState(condition.type) ? sir::u4(1) : sir::u2(1),
                     {condition.op}, sl);
        if (branchCoverage_) hitConditional(conditional, condition);
        const auto first = newBlock(), notOne = newBlock(), second = newBlock(), both = newBlock(),
                   join = newBlock();
        const auto one =
            emit(sir::Op::Ceq, sir::u2(1), {condition.op, constant(condition.type, 1).op}, sl);
        terminate(sir::Op::BrIf, {one.op, sir::Operand::block(first), sir::Operand::block(notOne)},
                  sl);
        setBlock(notOne);
        const auto zero =
            emit(sir::Op::Ceq, sir::u2(1), {condition.op, constant(condition.type, 0).op}, sl);
        terminate(sir::Op::BrIf, {zero.op, sir::Operand::block(second), sir::Operand::block(both)},
                  sl);
        setBlock(first);
        Stores left;
        assignAggregate(dst, t, conditional.left(), left, sl);
        const auto branch = [&](const Stores& values) {
            std::vector<sir::Operand> args{
                sir::Operand::block(join, static_cast<std::uint32_t>(values.size()))};
            for (const auto& [place, value] : values)
                args.push_back(value.op);
            terminate(sir::Op::Br, std::move(args), sl);
        };
        for (const auto& [place, value] : left)
            out.emplace_back(place, blockParam(join, value.type));
        branch(left);
        setBlock(second);
        Stores right;
        assignAggregate(dst, t, conditional.right(), right, sl);
        branch(right);
        setBlock(both);
        left.clear();
        right.clear();
        assignAggregate(dst, t, conditional.left(), left, sl);
        assignAggregate(dst, t, conditional.right(), right, sl);
        // 11.4.11 combines complete array elements, not their individual
        // bits. A differing element takes its Table 7-1 value. The stored
        // leaves are ordered by outer element, including arrays/structures
        // nested within it, so one unequal leaf defaults that whole element.
        const ast::Type& elementType =
            record ? t : t.getCanonicalType().as<ast::FixedSizeUnpackedArrayType>().elementType;
        const auto count =
            record ? 1 : t.getCanonicalType().as<ast::FixedSizeUnpackedArrayType>().range.width();
        if (count == 0 || left.size() != right.size() || left.size() % count != 0)
            unsupported(sl, "conditional array branches of different shapes");
        const auto leaves = left.size() / count;
        // The type's default includes declared member defaults (7.2.2),
        // including those of nested structures and fixed arrays.
        const auto defaultValue = storedConstant(elementType, elementType.getDefaultValue(), sl);
        std::vector<const slang::ConstantValue*> defaults;
        std::deque<slang::ConstantValue> initial;
        const auto flattenDefault = [&](const ast::Type& type, const slang::ConstantValue& value,
                                        auto& self) -> void {
            const auto& canonical = type.getCanonicalType();
            if (canonical.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
                const auto& element = canonical.as<ast::FixedSizeUnpackedArrayType>().elementType;
                for (const auto& child : value.elements())
                    self(element, child, self);
            } else if (const auto structure = recordOf(canonical)) {
                // A tagged union's default has no member (7.3.2): the
                // values its leaves have at first.
                std::size_t field = 0;
                for (const auto& member : structure->parts())
                    if (structure->tag() == nullptr)
                        self(member.getType(), value.elements()[field++], self);
                    else
                        self(member.getType(),
                             initial.emplace_back(member.getType().getDefaultValue()), self);
            } else {
                defaults.push_back(&value);
            }
        };
        flattenDefault(elementType, defaultValue, flattenDefault);
        if (defaults.size() != leaves)
            unsupported(sl, "the default value of this conditional array element");
        for (std::size_t element = 0; element < count; ++element) {
            const auto start = element * leaves;
            auto equal = constant(sir::u2(1), 1);
            for (std::size_t k = start; k < start + leaves; ++k) {
                const auto same = definitelyEqualValues(left[k].second, right[k].second, sl);
                equal = emit(sir::Op::And, sir::u2(1), {equal.op, same.op}, sl);
            }
            const auto keep = newBlock(), fallback = newBlock(), merged = newBlock();
            terminate(sir::Op::BrIf,
                      {equal.op, sir::Operand::block(keep), sir::Operand::block(fallback)}, sl);
            setBlock(keep);
            std::vector<sir::Operand> args{
                sir::Operand::block(merged, static_cast<std::uint32_t>(leaves))};
            for (std::size_t k = start; k < start + leaves; ++k)
                args.push_back(left[k].second.op);
            terminate(sir::Op::Br, std::move(args), sl);
            setBlock(fallback);
            args = {sir::Operand::block(merged, static_cast<std::uint32_t>(leaves))};
            for (std::size_t k = start; k < start + leaves; ++k) {
                const auto type = left[k].second.type;
                const auto value = type.kind == sir::TypeKind::Chandle
                                       ? constant(type, 0)
                                       : constantFrom(*defaults[k - start], type, sl);
                args.push_back(value.op);
            }
            terminate(sir::Op::Br, std::move(args), sl);
            setBlock(merged);
            for (std::size_t k = start; k < start + leaves; ++k)
                left[k].second = blockParam(merged, left[k].second.type);
        }
        branch(left);
        setBlock(join);
        return;
    }
    if (recordOf(t).has_value()) {
        assignStruct(std::move(dst), t, rhs, out, sl);
        return;
    }
    const ast::Type& ct = t.getCanonicalType();
    if (ct.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        // One dimension at a time: a pattern's elements from the left bound
        // (10.9.1), or those of another source (7.6, 10.10).
        const auto& at = ct.as<ast::FixedSizeUnpackedArrayType>();
        const ast::Expression& r = unwrapAggregate(rhs);
        if (!isPattern(r) || appliesBounds(r)) return assignElements(dst, ct, r, out, sl);
        const std::vector<const ast::Expression*> elems = patternElements(r);
        if (static_cast<std::int64_t>(elems.size()) != lengthAt(dst))
            unsupported(sl, "assignment pattern of this size");
        for (std::size_t k = 0; k < elems.size(); ++k)
            assignAggregate(nthAt(dst, static_cast<std::int64_t>(k), sl), at.elementType, *elems[k],
                            out, sl);
        return;
    }
    Place p = storagePlace(std::move(dst));
    const Val v = snapshotValue(coerce(lowerExpr(rhs), p.type, sl), sl);
    out.emplace_back(std::move(p), v);
}

void Lowerer::copyAggregate(Storage dst, const Storage& src, const ast::Type& t, Stores& out,
                            slang::SourceLocation sl) {
    const ast::Type& ct = t.getCanonicalType();
    if (const auto st = recordOf(ct)) {
        std::uint32_t off = 0;
        for (const auto& f : st->parts()) {
            copyAggregate(leafAt(dst, off), leafAt(src, off), f.getType(), out, sl);
            off += leafCount(f.getType());
        }
        return;
    }
    if (recordElement(ct).has_value()) {
        // Assignment-compatible arrays can have different declared bounds.
        // Match their elements by position, preserving runtime prefixes (7.6).
        const auto& at = ct.as<ast::FixedSizeUnpackedArrayType>();
        const std::vector<sir::ArrayDim> td = dimsOf(storageBase(dst));
        const std::vector<sir::ArrayDim> sd = dimsOf(storageBase(src));
        if (dst.elem.size() >= td.size() || src.elem.size() >= sd.size())
            unsupported(sl, "assignment of an array of structures of another shape");
        if (lengthAt(dst) != lengthAt(src))
            unsupported(sl, "assignment of an array of structures of another shape");
        for (std::int64_t k = 0; k < lengthAt(dst); ++k)
            copyAggregate(nthAt(dst, k, sl), nthAt(src, k, sl), at.elementType, out, sl);
        return;
    }
    if (ct.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        if (!dst.selects.empty() || !src.selects.empty()) {
            // A member row and an ordinary array can have different
            // bounds. Pair elements from the left in declaration order.
            std::vector<Val> values;
            std::vector<Place> places;
            storageValues(src, t, values, sl);
            storagePlaces(dst, t, places, sl);
            if (values.size() != places.size())
                unsupported(sl, "assignment of an unpacked array of another shape");
            for (std::size_t k = 0; k < values.size(); ++k)
                out.emplace_back(places[k], coerce(values[k], places[k].type, sl));
            return;
        }
        copyArrayStorage(std::move(dst), src, out, sl);
        return;
    }
    const Val v = snapshotValue(loadStorage(src, sl), sl);
    out.emplace_back(storagePlace(std::move(dst)), v);
}

void Lowerer::copyArrayStorage(Storage dst, const Storage& src, Stores& out,
                               slang::SourceLocation sl) {
    // The prefix may contain runtime indices, evaluated once by storageOf.
    // Walk the remaining dimensions from each side's own left bound (7.6).
    const std::vector<sir::ArrayDim> td = dimsOf(storageBase(dst));
    const std::vector<sir::ArrayDim> sd = dimsOf(storageBase(src));
    if (dst.elem.size() > td.size() || src.elem.size() > sd.size() ||
        td.size() - dst.elem.size() != sd.size() - src.elem.size())
        unsupported(sl, "assignment of an unpacked array of another shape");
    if (dst.elem.size() == td.size()) {
        const Place to = storagePlace(std::move(dst));
        const Val value = snapshotValue(coerce(loadStorage(src, sl), to.type, sl), sl);
        out.emplace_back(to, value);
        return;
    }
    if (lengthAt(dst) != lengthAt(src))
        unsupported(sl, "assignment of an unpacked array of another shape");
    for (std::int64_t k = 0; k < lengthAt(dst); ++k)
        copyArrayStorage(nthAt(dst, k, sl), nthAt(src, k, sl), out, sl);
}

void Lowerer::storageValues(const Storage& s, const ast::Type& t, std::vector<Val>& out,
                            slang::SourceLocation sl) {
    const ast::Type& ct = t.getCanonicalType();
    if (const auto st = recordOf(ct)) {
        std::uint32_t off = 0;
        for (const auto& f : st->parts()) {
            storageValues(leafAt(s, off), f.getType(), out, sl);
            off += leafCount(f.getType());
        }
        return;
    }
    if (recordElement(ct).has_value() ||
        ((s.slice || s.dynamic) && ct.kind == ast::SymbolKind::FixedSizeUnpackedArrayType)) {
        const auto& at = ct.as<ast::FixedSizeUnpackedArrayType>();
        for (std::int64_t k = 0; k < lengthAt(s); ++k)
            storageValues(nthAt(s, k, sl), at.elementType, out, sl);
        return;
    }
    if (ct.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        noteTags(s.tags);
        if (!s.selects.empty()) {
            const auto row = packedRow(ct, sl);
            if (!row) unsupported(sl, "array member of this type");
            unpackRow(loadStorage(s, sl), row->row, out, sl);
            return;
        }
        arrayValues(storageBase(s), fixedIndices(s, sl), out, sl);
        return;
    }
    out.push_back(loadStorage(s, sl));
}

void Lowerer::storeValues(const Storage& s, const ast::Type& t, std::span<const Val>& values,
                          slang::SourceLocation sl) {
    const ast::Type& ct = t.getCanonicalType();
    if (const auto st = recordOf(ct)) {
        std::uint32_t off = 0;
        for (const auto& f : st->parts()) {
            storeValues(leafAt(s, off), f.getType(), values, sl);
            off += leafCount(f.getType());
        }
        return;
    }
    if (ct.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        const auto& at = ct.as<ast::FixedSizeUnpackedArrayType>();
        for (std::int64_t k = 0; k < std::int64_t{at.range.width()}; ++k)
            storeValues(nthAt(s, k, sl), at.elementType, values, sl);
        return;
    }
    storePlace(storagePlace(s), values.front(), false, sl);
    values = values.subspan(1);
}

void Lowerer::singleTypes(const ast::Type& t, std::vector<sir::Type>& out,
                          slang::SourceLocation sl) {
    const ast::Type& ct = t.getCanonicalType();
    if (const auto st = recordOf(ct)) {
        for (const auto& f : st->parts())
            singleTypes(f.getType(), out, sl);
        return;
    }
    if (ct.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        const auto& at = ct.as<ast::FixedSizeUnpackedArrayType>();
        for (std::uint64_t k = 0; k < at.range.width(); ++k)
            singleTypes(at.elementType, out, sl);
        return;
    }
    out.push_back(typeOf(ct, sl));
}

Val Lowerer::loadStorage(const Storage& st, slang::SourceLocation sl) {
    if (st.selects.empty()) return loadPlace(storagePlace(st), sl);
    // A read of a member container's element goes through values, and so
    // creates no associative entry (SIR_SPEC.md 4.2; 7.8.6).
    Storage member = st;
    member.selects.clear();
    Val v = loadPlace(storagePlace(std::move(member)), sl);
    for (const auto& select : st.selects) {
        std::vector<sir::Operand> operands{v.op};
        operands.insert(operands.end(), select.begin(), select.end());
        v = emit(sir::Op::ContainerRead, design_.typeEntry(v.type.detail).value,
                 std::move(operands), sl);
    }
    return v;
}

void Lowerer::storagePlaces(const Storage& s, const ast::Type& t, std::vector<Place>& out,
                            slang::SourceLocation sl) {
    // The single places of the leaves at s, in the order of storageValues.
    const ast::Type& ct = t.getCanonicalType();
    if (const auto st = recordOf(ct)) {
        std::uint32_t off = 0;
        for (const auto& f : st->parts()) {
            storagePlaces(leafAt(s, off), f.getType(), out, sl);
            off += leafCount(f.getType());
        }
        return;
    }
    if (ct.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        if (!s.selects.empty()) return rowPlaces(storagePlace(s), t, out, sl);
        // Keep runtime prefixes of array members captured by storageOf;
        // remaining dimensions follow this array's declared order, or the
        // slice's.
        const auto& at = ct.as<ast::FixedSizeUnpackedArrayType>();
        for (std::int64_t k = 0; k < lengthAt(s); ++k)
            storagePlaces(nthAt(s, k, sl), at.elementType, out, sl);
        return;
    }
    out.push_back(storagePlace(s));
}

void Lowerer::memberDefaults(const Storage& dst, const ast::Type& t, Stores& out,
                             slang::SourceLocation sl) {
    // A member's own initial value (7.2.2); the members of a nested
    // structure that has none get theirs; in an array of structures, in
    // every element.
    const ast::Type& ct = t.getCanonicalType();
    if (!hasMemberDefaults(ct)) return;
    if (isOverlay(ct)) return assignConstantAggregate(dst, ct, ct.getDefaultValue(), out, sl);
    if (ct.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        const auto& at = ct.as<ast::FixedSizeUnpackedArrayType>();
        const std::int64_t step = at.range.left <= at.range.right ? 1 : -1;
        for (std::int64_t i = at.range.left;; i += step) {
            memberDefaults(withIndex(dst, i), at.elementType, out, sl);
            if (i == at.range.right) break;
        }
        return;
    }
    const auto st = recordOf(ct);
    if (!st) return;
    std::uint32_t off = 0;
    for (const auto& f : st->parts()) {
        const Storage at = leafAt(dst, off);
        if (const ast::Expression* init = f.getInitializer()) {
            // These expressions are constant (7.2.2). Keep their elaborated
            // value even when a function's runtime defaults are overridden.
            if (initValues_ && init->getConstant() != nullptr)
                assignConstantAggregate(at, f.getType(), *init->getConstant(), out, sl);
            else
                assignAggregate(at, f.getType(), *init, out, sl);
        } else
            memberDefaults(at, f.getType(), out, sl);
        off += leafCount(f.getType());
    }
}

void Lowerer::assignConstantAggregate(const Storage& dst, const ast::Type& t,
                                      const slang::ConstantValue& value, Stores& out,
                                      slang::SourceLocation sl) {
    const ast::Type& ct = t.getCanonicalType();
    if (ct.kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        const auto& at = ct.as<ast::FixedSizeUnpackedArrayType>();
        const std::int64_t step = at.range.left <= at.range.right ? 1 : -1;
        std::int64_t index = at.range.left;
        for (const auto& child : value.elements()) {
            assignConstantAggregate(withIndex(dst, index), at.elementType, child, out, sl);
            index += step;
        }
        return;
    }
    const auto st = recordOf(ct);
    if (st && st->tag() != nullptr) return assignTaggedConstant(dst, *st, value, out, sl);
    if (st) {
        std::uint32_t off = 0;
        std::size_t field = 0;
        for (const auto& member : st->parts()) {
            assignConstantAggregate(leafAt(dst, off), member.getType(), value.elements()[field++],
                                    out, sl);
            off += leafCount(member.getType());
        }
        return;
    }
    Place place = storagePlace(dst);
    if (place.type.kind == sir::TypeKind::Event) {
        if (!value.isNullHandle()) unsupported(sl, "a non-null event constant");
        const auto null = constant(place.type, 0);
        out.emplace_back(std::move(place), null);
        return;
    }
    const Val v = place.type.kind == sir::TypeKind::Chandle
                      ? constant(place.type, 0)
                      : constantFrom(storedConstant(ct, value, sl), place.type, sl);
    out.emplace_back(std::move(place), v);
}

}  // namespace kirimasim::front
