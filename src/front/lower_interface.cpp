// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "lowerer.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>

namespace kirimasim::front {
sir::Type Lowerer::interfaceType(const ast::Type& type, slang::SourceLocation sl) {
    // A selected modport is part of the type that slang checks (25.9); the
    // handle names the same instance and members, so it shares the entry.
    const auto& vi = type.getCanonicalType().as<ast::VirtualInterfaceType>();
    static_cast<void>(sl);
    const auto& body = vi.iface.body;
    for (std::uint32_t i = 0; i < interfaceBodies_.size(); ++i)
        if (body.hasSameType(*interfaceBodies_[i]))
            return {sir::TypeKind::VirtualInterface, 0, sir::TypeId{i}};
    const auto id = sir::TypeId{static_cast<std::uint32_t>(interfaceBodies_.size())};
    interfaceBodies_.push_back(&body);
    design_.interfaces.push_back({std::string(body.getDefinition().name), type.toString()});
    if (instancesDeclared_) bindInterfaceInstances();
    return {sir::TypeKind::VirtualInterface, 0, id};
}

void Lowerer::bindInterfaceInstances() {
    for (std::size_t i = 0; i < interfaceBodies_.size(); ++i) {
        auto& ids = design_.interfaces[i].instances;
        ids.clear();
        for (std::uint32_t j = 0; j < instanceSyms_.size(); ++j)
            if (const auto* inst = instanceSyms_[j]->as_if<ast::InstanceSymbol>();
                inst && inst->body.hasSameType(*interfaceBodies_[i]))
                ids.push_back(sir::InstanceId{j});
    }
}

template <typename Each>
void Lowerer::dispatchInterface(const Val& handle, slang::SourceLocation sl, Each&& each) {
    const auto& instances = design_.interfaces.at(handle.type.detail.index()).instances;
    const auto join = newBlock();
    for (const auto instance : instances) {
        const std::uint64_t identity = std::uint64_t{instance.index()} + 1;
        const auto matches =
            emit(sir::Op::Eq, sir::u2(1), {handle.op, constant(handle.type, identity).op}, sl);
        const auto take = newBlock(), next = newBlock();
        terminate(sir::Op::BrIf, {matches.op, sir::Operand::block(take), sir::Operand::block(next)},
                  sl);
        setBlock(take);
        each(identity, instance);
        jump(join, sl);
        setBlock(next);
    }
    const auto failure = newBlock();
    jump(failure, sl);
    setBlock(failure);
    emitVoid(sir::Op::Syscall,
             {sir::Operand::str("$fatal"), sir::Operand::str(b_.scope), constant(sir::u2(32), 1).op,
              sir::Operand::str("null virtual interface")},
             sl);
    jump(failure, sl);
    setBlock(join);
}

Lowerer::Place Lowerer::interfaceMember(const ast::MemberAccessExpression& member, bool writable,
                                        slang::SourceLocation sl) {
    // Through a modport, the port names the interface's own member (25.5).
    const ast::Symbol* target = &member.member;
    if (const auto* port = target->as_if<ast::ModportPortSymbol>()) target = port->internalSymbol;
    const auto& type = *member.type;
    if (target == nullptr ||
        (target->kind != ast::SymbolKind::Variable && target->kind != ast::SymbolKind::Net) ||
        !(type.isIntegral() || type.isFloating() || type.isString() || type.isEvent()))
        unsupported(sl, "virtual interface member of this type");
    const auto receiver = lowerExpr(member.value());
    auto& iface = design_.interfaces.at(receiver.type.detail.index());
    auto it = std::ranges::find(iface.members, target->name, &sir::InterfaceMember::name);
    if (it == iface.members.end()) {
        sir::InterfaceMember m{std::string(target->name), typeOf(type, sl), {}};
        for (const auto id : iface.instances) {
            const auto& body = instanceSyms_[id.index()]->as<ast::InstanceSymbol>().body;
            const auto* decl = body.find(m.name);
            if (!decl || !decl->isValue()) unsupported(sl, "unbound virtual interface member");
            m.slots.push_back(slotOf(decl->as<ast::ValueSymbol>(), sl));
        }
        iface.members.push_back(std::move(m));
        it = std::prev(iface.members.end());
    }
    Place p;
    p.kind = Place::Kind::Ref;
    p.home = Place::Home::Ref;
    p.frame = newFrameVar(sir::refType());
    p.type = typeOf(type, sl);
    p.virtualMember = true;
    p.virtualHandle = receiver;
    frameVar(p.frame).target = p.type;
    const auto& slots = it->slots;
    const auto& instances = iface.instances;
    for (std::size_t i = 0; i < slots.size(); ++i)
        p.virtualSlots.emplace_back(std::uint64_t{instances[i].index()} + 1, slots[i]);
    dispatchInterface(receiver, sl, [&](std::uint64_t identity, sir::InstanceId) {
        const auto slot = std::ranges::find(p.virtualSlots, identity,
                                            &std::pair<std::uint64_t, sir::SlotId>::first)
                              ->second;
        const auto ref = referencePlace(placeOfSlot(slot), !writable, sl);
        emitVoid(sir::Op::Fstore, {sir::Operand::frame(p.frame), ref.op}, sl);
    });
    return p;
}

void Lowerer::storeVirtual(const Place& p, const Val& v, bool nonblocking, slang::SourceLocation sl,
                           std::optional<Val> delay) {
    // The instance is the one the handle holds now; each branch makes the
    // static update of that instance's member, with the same selects.
    if (!p.virtualHandle) unsupported(sl, "update through a virtual interface");
    dispatchInterface(p.virtualHandle.value(), sl, [&](std::uint64_t identity, sir::InstanceId) {
        const auto slot = std::ranges::find(p.virtualSlots, identity,
                                            &std::pair<std::uint64_t, sir::SlotId>::first)
                              ->second;
        Place q = p;
        q.virtualMember = false;
        q.virtualHandle.reset();
        q.virtualSlots.clear();
        if (q.kind == Place::Kind::Ref) q.kind = Place::Kind::Slot;
        q.home = Place::Home::Slot;
        q.slot = slot;
        storePlace(q, v, nonblocking, sl, delay);
    });
}

Val Lowerer::lowerInterfaceCall(const ast::CallExpression& call, const Storage* retTo) {
    const slang::SourceLocation sl = call.sourceRange.start();
    const auto& sym = *std::get<0>(call.subroutine);
    const auto handle = lowerExpr(*call.thisClass());
    const ast::Type& ret = sym.getReturnType();
    const bool value = !ret.isVoid() && !isAggregate(ret) && retTo == nullptr;
    const sir::Type type = value ? typeOf(ret, sl) : sir::voidType();
    const auto result = value ? std::optional(newFrameVar(type)) : std::nullopt;
    dispatchInterface(handle, sl, [&](std::uint64_t, sir::InstanceId instance) {
        const auto& body = instanceSyms_[instance.index()]->as<ast::InstanceSymbol>().body;
        const auto* found = body.find(sym.name);
        if (found == nullptr || found->kind != ast::SymbolKind::Subroutine)
            unsupported(sl, "call of this subroutine through a virtual interface");
        interfaceCallee_ = &found->as<ast::SubroutineSymbol>();
        const Val r = lowerCallTo(call, retTo);
        if (result)
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(*result), coerce(r, type, sl).op}, sl);
    });
    if (result) return emit(sir::Op::Fload, type, {sir::Operand::frame(*result)}, sl);
    return {sir::Operand::temp(sir::TempId{0}), sir::voidType()};
}
}  // namespace kirimasim::front
