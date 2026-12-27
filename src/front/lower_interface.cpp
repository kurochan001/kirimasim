// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "extern_methods.h"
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

void Lowerer::numberLaterInterfaces() {
    // 23.6: a hierarchical name does not depend on the order of the instances.
    for (const auto& [value, instance, at] : laterInterfaces_) {
        const auto found = instanceIds_.find(instance);
        if (found != instanceIds_.end())
            design_.constant(value).aWords[0] = std::uint64_t{found->second.index()} + 1;
        else
            report(at, "symbol used as a value");
    }
    laterInterfaces_.clear();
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

Lowerer::Storage Lowerer::interfaceStorage(const ast::MemberAccessExpression& member,
                                           slang::SourceLocation sl) {
    // Through a modport, the port names the interface's own member (25.5).
    const ast::Symbol* target = &member.member;
    if (const auto* port = target->as_if<ast::ModportPortSymbol>()) target = port->internalSymbol;
    const auto& type = *member.type;
    // A clockvar is a member of its block, which is a member of the
    // interface (14.3); slang names the clockvar itself.
    const bool clockvar = target != nullptr && target->kind == ast::SymbolKind::ClockVar;
    if (target == nullptr || (target->kind != ast::SymbolKind::Variable &&
                              target->kind != ast::SymbolKind::Net && !clockvar))
        unsupported(sl, "virtual interface member of this type");
    const std::string_view block = clockvar ? target->getParentScope()->asSymbol().name : "";
    const std::string name =
        clockvar ? std::string(block) + "." + std::string(target->name) : std::string(target->name);
    const auto receiver = lowerExpr(member.value());
    const auto interface = receiver.type.detail.index();
    // One binding for each single variable the member is stored in, as a
    // static reference has (SIR_SPEC.md 3.2.3, 4.2).
    const auto record = recordContainer(type);
    std::vector<Leaf> leaves;
    if (record)
        structLeaves(record->type(), "", leaves);
    else
        structLeaves(type, "", leaves);
    const auto found = [&] {
        return std::ranges::find(design_.interfaces[interface].members, name + leaves.front().path,
                                 &sir::InterfaceMember::name);
    };
    if (found() == design_.interfaces[interface].members.end()) {
        std::vector<sir::SlotId> firsts;
        const auto ids = design_.interfaces[interface].instances;
        for (const auto id : ids) {
            const auto& body = instanceSyms_[id.index()]->as<ast::InstanceSymbol>().body;
            const ast::Symbol* decl = nullptr;
            if (!clockvar)
                decl = body.find(name);
            else if (const auto* b = body.find(block);
                     b && b->kind == ast::SymbolKind::ClockingBlock)
                decl = b->as<ast::ClockingBlockSymbol>().find(target->name);
            if (!decl || !decl->isValue()) unsupported(sl, "unbound virtual interface member");
            const auto& value = decl->as<ast::ValueSymbol>();
            firsts.push_back(record                            ? structContainerSlots(value, sl)
                             : recordElement(type).has_value() ? structSlots(value, sl)
                                                               : slotOf(value, sl));
        }
        for (std::uint32_t k = 0; k < leaves.size(); ++k) {
            sir::InterfaceMember m{name + leaves[k].path, {}, {}};
            for (const sir::SlotId first : firsts)
                m.slots.push_back(sir::SlotId{first.index() + k});
            std::vector<sir::ArrayDim> dims;
            if (!m.slots.empty())
                m.type = design_.slot(m.slots.front()).type;
            else if (!record)
                m.type = typeOf(arrayElement(*leaves[k].type, dims), sl);
            else
                unsupported(sl, "unbound virtual interface member");
            design_.interfaces[interface].members.push_back(std::move(m));
        }
    }
    const auto first =
        static_cast<std::size_t>(found() - design_.interfaces[interface].members.begin());
    const std::vector<sir::InstanceId> instances = design_.interfaces[interface].instances;
    Storage st;
    st.frame = true;
    st.var = sir::FrameVarId{static_cast<std::uint32_t>(frameVars().size())};
    // A member reached through a class object adds nothing to an implicit
    // sensitivity (9.2.2.2.1); any other read is one that cannot be in it
    // (25.9).
    const bool object = throughObject(member.value());
    for (std::uint32_t k = 0; k < leaves.size(); ++k) {
        const sir::InterfaceMember& m = design_.interfaces[interface].members[first + k];
        const auto dims =
            m.slots.empty() ? std::vector<sir::ArrayDim>{} : design_.slot(m.slots.front()).dims;
        // A class handle's reference names its class, as referencePlace makes it.
        const auto var =
            newFrameVar(sir::isClass(m.type) ? sir::classRefType(m.type.object, false)
                        : sir::isContainer(m.type) && dims.empty() ? sir::refType(m.type.detail)
                                                                   : sir::refType());
        frameVar(var).target = m.type;
        frameVar(var).dims = dims;
        if (!m.slots.empty()) frameVar(var).declType = design_.slot(m.slots.front()).declType;
        VirtualBinding binding{receiver, {}, object};
        for (std::size_t i = 0; i < m.slots.size(); ++i)
            binding.slots.emplace_back(std::uint64_t{instances[i].index()} + 1, m.slots[i]);
        b_.virtualRefs.insert_or_assign(var, std::move(binding));
    }
    const auto reads = b_.reads.size();
    dispatchInterface(receiver, sl, [&](std::uint64_t identity, sir::InstanceId) {
        for (std::uint32_t k = 0; k < leaves.size(); ++k) {
            const sir::FrameVarId var{st.var.index() + k};
            const auto slot = b_.virtualRefs.at(var).slotOf(identity);
            const Val ref =
                emit(sir::Op::RefMake, frameVar(var).type, {sir::Operand::slot(slot)}, sl);
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(var), ref.op}, sl);
        }
    });
    b_.reads.resize(reads);
    return st;
}

void Lowerer::noteVirtual(sir::FrameVarId var, bool write, slang::SourceLocation sl) {
    // What a read or write through such a reference covers: the member in
    // every instance the handle can name.
    const auto found = b_.virtualRefs.find(var);
    if (found == b_.virtualRefs.end()) return;
    std::vector<sir::SlotId> slots;
    const bool outer = std::exchange(b_.throughHandle, true);
    for (const auto& [identity, slot] : found->second.slots) {
        slots.push_back(slot);
        if (write)
            noteWrite({slot, 0, 0, 0, 0});
        else if (!found->second.object)
            noteRead({slot, 0, 0, 0, 0});
    }
    b_.throughHandle = outer;
    if (!write && !found->second.object) b_.virtualReads.push_back({sl, std::move(slots)});
}

void Lowerer::throughInterface(Place& p) const {
    if (p.home != Place::Home::Ref) return;
    const auto bound = b_.virtualRefs.find(p.frame);
    if (bound == b_.virtualRefs.end()) return;
    p.virtualMember = true;
    p.virtualHandle = bound->second.handle;
    p.virtualSlots = bound->second.slots;
}

Lowerer::Place Lowerer::interfaceMember(const ast::MemberAccessExpression& member,
                                        slang::SourceLocation sl) {
    if (recordElement(*member.type).has_value())
        unsupported(sl, "unpacked structure used as a whole here");
    return storagePlace(interfaceStorage(member, sl));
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

Lowerer::Place Lowerer::inInstance(const Place& p, std::uint64_t identity) {
    Place q = p;
    q.virtualMember = false;
    q.virtualHandle.reset();
    q.virtualSlots.clear();
    if (q.kind == Place::Kind::Ref) q.kind = Place::Kind::Slot;
    q.home = Place::Home::Slot;
    q.slot =
        std::ranges::find(p.virtualSlots, identity, &std::pair<std::uint64_t, sir::SlotId>::first)
            ->second;
    // Constant indices select the same element in every instance.
    std::vector<std::int64_t> fixed;
    for (const auto& index : q.indices) {
        const auto known = constantIndex(index);
        if (!known) return q;
        fixed.push_back(*known);
    }
    if (!fixed.empty()) q.elem = constElementOf(design_.slot(q.slot), fixed);
    return q;
}

void Lowerer::storeVirtual(const Place& p, const Val& v, bool nonblocking, slang::SourceLocation sl,
                           std::optional<Val> delay) {
    // The instance is the one the handle holds now; each branch makes the
    // static update of that instance's member, with the same selects.
    if (!p.virtualHandle) unsupported(sl, "update through a virtual interface");
    dispatchInterface(p.virtualHandle.value(), sl, [&](std::uint64_t identity, sir::InstanceId) {
        const bool outer = std::exchange(b_.throughHandle, true);
        storePlace(inInstance(p, identity), v, nonblocking, sl, delay);
        b_.throughHandle = outer;
    });
}

void Lowerer::withHeldTargets(const ast::Expression& lhs, slang::SourceLocation sl,
                              const std::function<void(const std::vector<HeldTarget>&)>& each) {
    Place place = overridePlace(lhs, sl);
    const auto firstVirtual = [](Place& p, const auto& self) -> Place* {
        if (p.virtualHandle) return &p;
        if (p.kind != Place::Kind::Concat) return nullptr;
        for (Place& part : p.base)
            if (Place* const found = self(part, self)) return found;
        return nullptr;
    };
    const auto resolve = [&](const auto& self) -> void {
        Place* const member = firstVirtual(place, firstVirtual);
        if (member == nullptr) return each(heldTargets(place, sl));
        const Place through = *member;
        dispatchInterface(*through.virtualHandle, sl, [&](std::uint64_t identity, sir::InstanceId) {
            *member = inInstance(through, identity);
            self(self);
        });
        *member = through;
    };
    resolve(resolve);
}

Val Lowerer::lowerInterfaceCall(const ast::CallExpression& call, const Storage* retTo) {
    const slang::SourceLocation sl = call.sourceRange.start();
    const auto& sym = *std::get<0>(call.subroutine);
    const auto handle = lowerExpr(*call.thisClass());
    const ast::Type& ret = sym.getReturnType();
    // A result in arguments (SIR_SPEC.md 8) always has a place, retTo.
    const bool value = !ret.isVoid() && retTo == nullptr;
    const sir::Type type = value ? typeOf(ret, sl) : sir::voidType();
    // A plain Id with kNone, not std::optional: GCC 13 at -O1 warns that the
    // optional's payload may be read uninitialized inside the lambda.
    const sir::FrameVarId result = value ? newFrameVar(type) : sir::FrameVarId{sir::kNone};
    dispatchInterface(handle, sl, [&](std::uint64_t, sir::InstanceId instance) {
        const auto& body = instanceSyms_[instance.index()]->as<ast::InstanceSymbol>().body;
        const auto* found = body.find(sym.name);
        if (found == nullptr || found->kind != ast::SymbolKind::Subroutine)
            unsupported(sl, "call of this subroutine through a virtual interface");
        const auto& method = found->as<ast::SubroutineSymbol>();
        if (!isBroadcast(method) && isExternMethod(definitionOf(method))) {
            // Nothing says what the call does then (25.7), so it ends the run
            // as one through a null handle does.
            emitVoid(sir::Op::Syscall,
                     {sir::Operand::str("$fatal"), scopeOperand(), constant(sir::u2(32), 1).op,
                      sir::Operand::str("no module defines '" + std::string(method.name) + "'")},
                     sl);
            return;
        }
        interfaceCallee_ = &method;
        interfaceActuals_ = instanceActuals(call, *interfaceCallee_, body);
        const Val r = lowerCallTo(call, retTo);
        if (value)
            emitVoid(sir::Op::Fstore, {sir::Operand::frame(result), coerce(r, type, sl).op}, sl);
    });
    if (value) return emit(sir::Op::Fload, type, {sir::Operand::frame(result)}, sl);
    return {sir::Operand::temp(sir::TempId{0}), sir::voidType()};
}
}  // namespace kirimasim::front
