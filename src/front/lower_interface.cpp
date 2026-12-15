// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "lowerer.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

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

namespace {
/// The actuals of a call through a virtual interface in the instance whose
/// subroutine `callee` it calls. slang binds the call in the body of the
/// interface's type, which belongs to no instance, and an omitted argument
/// is a default bound there. A default is evaluated in the scope of its
/// declaration (13.5.3), here the instance called (25.9), so it is taken
/// from the same declaration in that instance's body: the subroutine's
/// formal, or the formal of the import prototype of the handle's modport,
/// whose default slang may use (25.7).
std::vector<const ast::Expression*> instanceActuals(const ast::CallExpression& call,
                                                    const ast::SubroutineSymbol& callee,
                                                    const ast::InstanceBodySymbol& body) {
    const auto& bound = *std::get<0>(call.subroutine);
    const auto args = call.arguments();
    std::vector<const ast::Expression*> actuals(args.begin(), args.end());
    // The declarations a default may come from, in the type's body and in
    // the instance's.
    std::vector<std::pair<std::span<const ast::FormalArgumentSymbol* const>,
                          std::span<const ast::FormalArgumentSymbol* const>>>
        formals{{bound.getArguments(), callee.getArguments()}};
    // The name map, as find() gives an import's subroutine in its place.
    const auto prototype = [&](const ast::Scope& modport) -> const ast::MethodPrototypeSymbol* {
        const auto& names = modport.getNameMap();
        const auto found = names.find(bound.name);
        return found != names.end() && found->second->kind == ast::SymbolKind::MethodPrototype
                   ? &found->second->as<ast::MethodPrototypeSymbol>()
                   : nullptr;
    };
    const auto& type = call.thisClass()->type->getCanonicalType().as<ast::VirtualInterfaceType>();
    if (type.modport != nullptr)
        if (const auto* from = prototype(*type.modport))
            if (const auto* own = body.find(type.modport->name);
                own != nullptr && own->kind == ast::SymbolKind::Modport)
                if (const auto* to = prototype(own->as<ast::ModportSymbol>()))
                    formals.emplace_back(from->getArguments(), to->getArguments());
    for (std::size_t i = 0; i < actuals.size(); ++i)
        for (const auto& [from, to] : formals)
            if (i < from.size() && i < to.size() && actuals[i] == from[i]->getDefaultValue() &&
                to[i]->getDefaultValue() != nullptr) {
                actuals[i] = to[i]->getDefaultValue();
                break;
            }
    return actuals;
}

/// Whether a virtual interface handle is reached through a class object,
/// whose references add nothing to an implicit sensitivity (9.2.2.2.1).
bool throughObject(const ast::Expression& e) {
    switch (e.kind) {
        case ast::ExpressionKind::NamedValue:
            return e.as<ast::NamedValueExpression>().symbol.kind == ast::SymbolKind::ClassProperty;
        case ast::ExpressionKind::MemberAccess: {
            const ast::Expression& value = e.as<ast::MemberAccessExpression>().value();
            return value.type->isClass() || throughObject(value);
        }
        case ast::ExpressionKind::ElementSelect:
            return throughObject(e.as<ast::ElementSelectExpression>().value());
        case ast::ExpressionKind::Conversion:
            return throughObject(e.as<ast::ConversionExpression>().operand());
        default: return false;
    }
}
}  // namespace

void Lowerer::virtualSensitivityError(const VirtualRead& read, std::string_view what,
                                      slang::SourceLocation procedure) {
    const std::string text = "a read through a virtual interface cannot be part of the implicit "
                             "sensitivity of " +
                             std::string(what) + " (IEEE 1800-2023 25.9)";
    if (!reported_.emplace(read.at.buffer().getId(), read.at.offset(), text).second) return;
    // A read in a called function names the procedure it reaches.
    const bool apart = read.at.buffer() != procedure.buffer() ||
                       sm_.getLineNumber(read.at) != sm_.getLineNumber(procedure);
    reportError(read.at, text, apart ? procedure : slang::SourceLocation{},
                "the implicit sensitivity of this " + std::string(what));
}

template <typename Each>
void Lowerer::dispatchInterface(const Val& handle, slang::SourceLocation sl, Each&& each) {
    // One branch per instance of the type's binding table, which may be
    // empty. A handle that matches none of them is null: selecting through
    // it is the positioned fatal error (25.9; SIR_SPEC 3.2.3). $fatal ends
    // the run (20.10) and the process stops at the call, so the branch from
    // the error to the join is never taken; it keeps the join reachable
    // when no instance branch reaches it, and the code after the access
    // lowers the same whether the type has instances or not.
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
    emitVoid(sir::Op::Syscall,
             {sir::Operand::str("$fatal"), scopeOperand(), constant(sir::u2(32), 1).op,
              sir::Operand::str("null virtual interface")},
             sl);
    jump(join, sl);
    setBlock(join);
}

Lowerer::Place Lowerer::interfaceMember(const ast::MemberAccessExpression& member, bool writable,
                                        slang::SourceLocation sl) {
    // Through a modport, the port names the interface's own member (25.5).
    const ast::Symbol* target = &member.member;
    if (const auto* port = target->as_if<ast::ModportPortSymbol>()) target = port->internalSymbol;
    const auto& type = *member.type;
    // A clockvar is a member of its block, which is a member of the
    // interface (14.3); slang names the clockvar itself.
    const bool clockvar = target != nullptr && target->kind == ast::SymbolKind::ClockVar;
    if (target == nullptr ||
        (target->kind != ast::SymbolKind::Variable && target->kind != ast::SymbolKind::Net &&
         !clockvar) ||
        !(type.isIntegral() || type.isFloating() || type.isString() || type.isEvent() ||
          type.isClass()))
        unsupported(sl, "virtual interface member of this type");
    const std::string_view block = clockvar ? target->getParentScope()->asSymbol().name : "";
    const std::string name =
        clockvar ? std::string(block) + "." + std::string(target->name) : std::string(target->name);
    const auto receiver = lowerExpr(member.value());
    auto& iface = design_.interfaces.at(receiver.type.detail.index());
    auto it = std::ranges::find(iface.members, name, &sir::InterfaceMember::name);
    if (it == iface.members.end()) {
        sir::InterfaceMember m{name, typeOf(type, sl), {}};
        for (const auto id : iface.instances) {
            const auto& body = instanceSyms_[id.index()]->as<ast::InstanceSymbol>().body;
            const ast::Symbol* decl = nullptr;
            if (!clockvar)
                decl = body.find(m.name);
            else if (const auto* b = body.find(block);
                     b && b->kind == ast::SymbolKind::ClockingBlock)
                decl = b->as<ast::ClockingBlockSymbol>().find(target->name);
            if (!decl || !decl->isValue()) unsupported(sl, "unbound virtual interface member");
            m.slots.push_back(slotOf(decl->as<ast::ValueSymbol>(), sl));
        }
        iface.members.push_back(std::move(m));
        it = std::prev(iface.members.end());
    }
    Place p;
    p.kind = Place::Kind::Ref;
    p.home = Place::Home::Ref;
    p.type = typeOf(type, sl);
    // A class handle's reference names its class, as referencePlace makes it.
    p.frame = newFrameVar(sir::isClass(p.type) ? sir::classRefType(p.type.object, !writable)
                                               : sir::refType());
    p.virtualMember = true;
    p.virtualHandle = receiver;
    frameVar(p.frame).target = p.type;
    const auto& slots = it->slots;
    const auto& instances = iface.instances;
    // A member reached through a class object adds nothing to an implicit
    // sensitivity (9.2.2.2.1); any other read is one that cannot be in it
    // (25.9).
    const bool object = throughObject(member.value());
    if (!writable && !object) b_.virtualReads.push_back({sl, slots});
    const std::size_t firstRead = b_.reads.size();
    for (std::size_t i = 0; i < slots.size(); ++i)
        p.virtualSlots.emplace_back(std::uint64_t{instances[i].index()} + 1, slots[i]);
    dispatchInterface(receiver, sl, [&](std::uint64_t identity, sir::InstanceId) {
        const auto slot = std::ranges::find(p.virtualSlots, identity,
                                            &std::pair<std::uint64_t, sir::SlotId>::first)
                              ->second;
        const auto ref = referencePlace(placeOfSlot(slot), !writable, sl);
        emitVoid(sir::Op::Fstore, {sir::Operand::frame(p.frame), ref.op}, sl);
    });
    if (object) b_.reads.resize(firstRead);
    return p;
}

void Lowerer::waitVirtualClocking(const ast::MemberAccessExpression& member,
                                  slang::SourceLocation sl) {
    // @(v.cb) waits for the event of the block of the instance the handle
    // holds when the statement executes (SCHEDULER_SPEC, "Approved clocking
    // blocks (2026-12-05)"); a modport may name the block (25.5).
    const ast::Symbol* named = &member.member;
    if (const auto* port = named->as_if<ast::ModportClockingSymbol>()) named = port->target;
    if (named == nullptr || named->kind != ast::SymbolKind::ClockingBlock)
        unsupported(sl, "this event through a virtual interface");
    const auto receiver = lowerExpr(member.value());
    const auto& iface = design_.interfaces.at(receiver.type.detail.index());
    std::vector<sir::SlotId> events;
    for (const auto id : iface.instances) {
        const auto& body = instanceSyms_[id.index()]->as<ast::InstanceSymbol>().body;
        const auto* block = body.find(named->name);
        const auto found = block ? clockingEvents_.find(block) : clockingEvents_.end();
        if (found == clockingEvents_.end()) unsupported(sl, "unbound virtual interface member");
        events.push_back(found->second);
    }
    dispatchInterface(receiver, sl, [&](std::uint64_t, sir::InstanceId instance) {
        const auto at = std::ranges::find(iface.instances, instance) - iface.instances.begin();
        const auto resumed = newBlock();
        terminate(sir::Op::WaitNamed,
                  {sir::Operand::slot(events[static_cast<std::size_t>(at)]),
                   sir::Operand::block(resumed)},
                  sl);
        setBlock(resumed);
    });
}

void Lowerer::driveVirtualClocking(const Place& p, const std::vector<sir::Operand>& operands,
                                   slang::SourceLocation sl) {
    // The drive goes to the block of the instance the handle holds now,
    // with the value, count and position already evaluated (14.16).
    if (!p.virtualHandle) unsupported(sl, "this select of a clockvar");
    dispatchInterface(*p.virtualHandle, sl, [&](std::uint64_t identity, sir::InstanceId) {
        const auto slot = std::ranges::find(p.virtualSlots, identity,
                                            &std::pair<std::uint64_t, sir::SlotId>::first)
                              ->second;
        const auto [event, index] = clockingOutputSlots_.at(slot);
        std::vector<sir::Operand> ops{sir::Operand::slot(event), constant(sir::u2(32), index).op};
        ops.insert(ops.end(), operands.begin(), operands.end());
        emitVoid(sir::Op::ClockingDrive, std::move(ops), sl);
    });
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
    // A plain Id with kNone, not std::optional: GCC 13 at -O1 warns that the
    // optional's payload may be read uninitialized inside the lambda.
    const sir::FrameVarId result = value ? newFrameVar(type) : sir::FrameVarId{sir::kNone};
    dispatchInterface(handle, sl, [&](std::uint64_t, sir::InstanceId instance) {
        const auto& body = instanceSyms_[instance.index()]->as<ast::InstanceSymbol>().body;
        const auto* found = body.find(sym.name);
        if (found == nullptr || found->kind != ast::SymbolKind::Subroutine)
            unsupported(sl, "call of this subroutine through a virtual interface");
        interfaceCallee_ = &found->as<ast::SubroutineSymbol>();
        interfaceActuals_ = instanceActuals(call, *interfaceCallee_, body);
        const Val r = lowerCallTo(call, retTo);
        if (value)
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(result), coerce(r, type, sl).op}, sl);
    });
    if (value) return emit(sir::Op::Fload, type, {sir::Operand::frame(result)}, sl);
    return {sir::Operand::temp(sir::TempId{0}), sir::voidType()};
}
}  // namespace kirimasim::front
