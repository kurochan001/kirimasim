// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of functions and tasks, their calls and return (SIR_SPEC.md 8).
//
// A subroutine is lowered once per instance that calls it, when it is first
// called. Static subroutines keep their arguments and variables in slots,
// automatic ones in the frame of each call (SIR_SPEC.md 3.3). Arguments are
// passed by value: inputs are copied in, outputs and inouts copied back
// after the call like blocking assignments (4.9.7). An output whose actual
// is not a whole variable of the formal's type goes through a frame
// variable of the caller, then is assigned with the usual store.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "extern_methods.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/statements/LoopStatements.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/Type.h"
#include "slang/syntax/AllSyntax.h"
#include "slang/util/ScopeGuard.h"
#include "virtual_methods.h"

namespace kirimasim::front {

namespace {

using sir::Op;
using sir::Operand;
using sir::Type;

sir::Direction directionOf(ast::ArgumentDirection d) {
    switch (d) {
        case ast::ArgumentDirection::In: return sir::Direction::Input;
        case ast::ArgumentDirection::Out: return sir::Direction::Output;
        case ast::ArgumentDirection::InOut: return sir::Direction::Inout;
        case ast::ArgumentDirection::Ref: return sir::Direction::Ref;
    }
    return sir::Direction::Input;
}

}  // namespace

sir::SubroutineId Lowerer::subroutineOf(const ast::SubroutineSymbol& sym,
                                        slang::SourceLocation sl) {
    if (isExternMethod(sym))
        error(sl,
              "no module defines '" + std::string(sym.name) +
                  "', which its interface only declares (IEEE 1800-2023 25.7)",
              sym.location, "declared here");
    // A subroutine of a package or compilation unit is one in the design
    // and belongs to its row (SIR_SPEC.md 3.3); the others, to the instance
    // that declares them, whichever scope calls them, so that one called
    // by a hierarchical name is the same subroutine with the same static
    // variables (6.21).
    const std::optional<sir::InstanceId> row = rowOf(sym);
    const sir::InstanceId owner = declaringInstance(sym).value_or(instance_);
    const auto key = std::make_pair(owner, static_cast<const ast::Symbol*>(&sym));
    if (auto it = subs_.find(key); it != subs_.end()) return it->second;
    if (complete_) throw Unsupported{};
    // Its body is not SystemVerilog: a call stops here, the import reported.
    if (reportDpiImport(sym)) throw Unsupported{};

    const auto* parent = sym.getParentScope();
    const auto* classType = parent && parent->asSymbol().kind == ast::SymbolKind::ClassType
                                ? &parent->asSymbol().as<ast::ClassType>()
                                : nullptr;
    const bool constructor = classType && sym.flags.has(ast::MethodFlags::Constructor);
    // What slang writes itself is at its class, which has a place.
    const auto at =
        isHookPlaceholder(sym) || isInheritedConstructor(sym) ? classType->location : sym.location;
    const bool instanceMethod = classType && !sym.flags.has(ast::MethodFlags::Static);
    sir::Subroutine s;
    s.name = design_.instance(owner).scopeName + (row ? "::" : ".") + std::string(sym.name);
    s.kind = sym.subroutineKind == ast::SubroutineKind::Function ? sir::SubroutineKind::Function
                                                                 : sir::SubroutineKind::Task;
    s.automatic = classType || sym.defaultLifetime == ast::VariableLifetime::Automatic;
    if (classType && (instanceMethod || classIds_.contains(classType))) {
        s.classOwner = classOf(*classType);
        s.classRole = constructor      ? sir::ClassRole::Constructor
                      : instanceMethod ? sir::ClassRole::Method
                                       : sir::ClassRole::StaticMethod;
        if (instanceMethod) {
            s.params.push_back({"this", sir::Direction::Input, sir::classType(s.classOwner),
                                sir::kNone, sir::FrameVarId{0}});
            s.frame.push_back({"this", sir::classType(s.classOwner)});
        }
    }
    s.instance = owner;
    s.loc = loc(at);
    s.blocks.resize(1);
    const ast::Type& ret = sym.getReturnType();
    // An unpacked structure or array, or a container of structures, comes back
    // through $return (SIR_SPEC.md 8).
    const bool aggregateRet = returnsInArguments(ret);
    s.returnType = constructor || ret.isVoid() || aggregateRet ? sir::voidType() : typeOf(ret, sl);
    // A task that may wait is called with call.task (SIR_SPEC.md 7.2, 8).
    s.mayWait =
        s.kind == sir::SubroutineKind::Task && (isVirtualMethod(sym) || mayWait(sym.getBody()));
    const auto id = static_cast<sir::SubroutineId>(design_.subroutines.size());
    design_.subroutines.push_back(std::move(s));
    subs_.emplace(key, id);  // before the body, so that recursion finds it
    if (constructor) design_.classes[design_.subroutine(id).classOwner.index()].constructor = id;

    Body saved = std::move(b_);
    const ast::Symbol* savedEval = evalSymbol_;
    const sir::InstanceId savedInstance = instance_;
    instance_ = owner;
    b_ = Body{};
    b_.isSub = true;
    b_.subSymbol = &sym;
    b_.sub = id;
    b_.scale = timeScaleOf(*sym.getParentScope());
    b_.scope = sym.getHierarchicalPath();  // its own scope, also when called from elsewhere
    evalSymbol_ = &sym;
    if (instanceMethod && sym.thisVar) {
        b_.classReceiverSymbol = sym.thisVar;
        b_.frameVars[sym.thisVar] = sir::FrameVarId{0};
        ownFrame(*sym.thisVar, sir::FrameVarId{0});
    }
    try {
        std::vector<std::pair<std::uint32_t, std::uint32_t>> shape;
        std::vector<std::pair<const ast::VariableSymbol*, Storage>> memberInitializers;
        // An output formal or a return variable whose members have defaults.
        const auto withDefaults = [&](const ast::VariableSymbol& v, std::uint32_t first) {
            if (!hasMemberDefaults(v.getType())) return;
            Storage storage;
            storage.frame = v.lifetime == ast::VariableLifetime::Automatic;
            if (storage.frame)
                storage.var = sir::FrameVarId{first};
            else
                storage.slot = sir::SlotId{first};
            memberInitializers.emplace_back(&v, std::move(storage));
        };
        // The arguments of an unpacked structure: one per leaf, named
        // <argument>.<member> (SIR_SPEC.md 8).
        const auto leafParams = [&](const ast::VariableSymbol& v, const std::string& name,
                                    sir::Direction dir) {
            std::vector<Leaf> leaves;
            structLeaves(v.getType(), "", leaves);
            const bool automatic = v.lifetime == ast::VariableLifetime::Automatic;
            const std::uint32_t first = automatic ? structFrameVars(v, v.location).index()
                                                  : structSlots(v, v.location).index();
            const auto at = static_cast<std::uint32_t>(design_.subroutine(id).params.size());
            for (std::size_t k = 0; k < leaves.size(); ++k) {
                sir::Param prm;
                prm.name = name + leaves[k].path;
                prm.dir = dir;
                const auto leaf = static_cast<std::uint32_t>(first + k);
                if (automatic) {
                    prm.frameVar = sir::FrameVarId{leaf};
                    prm.type = frameVar(prm.frameVar).type;
                    frameVar(prm.frameVar).defaultInit =
                        initValues_ && dir == sir::Direction::Output &&
                        sir::isFourState(prm.type) && !leaves[k].initialized;
                } else {
                    prm.slot = sir::SlotId{leaf};
                    prm.type = design_.slots[leaf].type;
                    noteWrite({sir::SlotId{leaf}, 0, 0, 0, 0});
                }
                design_.subroutine(id).params.push_back(std::move(prm));
            }
            if (dir == sir::Direction::Output) withDefaults(v, first);
            return std::make_pair(at, static_cast<std::uint32_t>(leaves.size()));
        };
        for (const ast::FormalArgumentSymbol* a : sym.getArguments()) {
            if (a->direction == ast::ArgumentDirection::Ref) {
                shape.push_back(refParams(*a));
                continue;
            }
            sir::Param prm;
            prm.name = std::string(a->name);
            prm.dir = directionOf(a->direction);
            // A fixed-size unpacked array is passed element by element; its
            // type here is its element's (SIR_SPEC.md 8).
            std::vector<sir::ArrayDim> dims;
            const ast::Type& et = arrayElement(a->getType(), dims);
            std::vector<ContainerLevel> levels;
            if (const auto record = recordContainer(a->getType(), &levels)) {
                // A container of structures: one argument per member
                // container, with the formal's direction (SIR_SPEC.md 8).
                std::vector<Leaf> leaves;
                structLeaves(record->type(), "", leaves);
                const auto at = static_cast<std::uint32_t>(design_.subroutine(id).params.size());
                const auto count = static_cast<std::uint32_t>(leaves.size());
                const bool automatic = a->lifetime == ast::VariableLifetime::Automatic;
                const std::uint32_t first = automatic
                                                ? structContainerFrameVars(*a, a->location).index()
                                                : structContainerSlots(*a, a->location).index();
                for (std::uint32_t k = 0; k < count; ++k) {
                    sir::Param leaf;
                    leaf.name = prm.name + leaves[k].path;
                    leaf.dir = prm.dir;
                    if (automatic) {
                        leaf.frameVar = sir::FrameVarId{first + k};
                        leaf.type = frameVar(leaf.frameVar).type;
                    } else {
                        leaf.slot = sir::SlotId{first + k};
                        leaf.type = design_.slots[first + k].type;
                        noteWrite({leaf.slot, 0, 0, 0, 0});  // written by every call
                    }
                    design_.subroutine(id).params.push_back(std::move(leaf));
                }
                shape.emplace_back(at, count);
                continue;
            }
            if (recordOf(et).has_value()) {
                // A structure, or an array of them whose leaves have its
                // dimensions in front (SIR_SPEC.md 4.2, 8).
                shape.push_back(leafParams(*a, prm.name, prm.dir));
                continue;
            }
            shape.emplace_back(static_cast<std::uint32_t>(design_.subroutine(id).params.size()),
                               1U);
            prm.type = typeOf(et, a->location);
            if (a->lifetime == ast::VariableLifetime::Automatic) {
                prm.frameVar = frameVarOf(*a, a->location);
                frameVar(prm.frameVar).defaultInit =
                    initValues_ && prm.dir == sir::Direction::Output && sir::isFourState(prm.type);
            } else {
                prm.slot = slotOf(*a, a->location);
                noteWrite({prm.slot, 0, 0, 0, 0});  // written by every call (copy-in)
            }
            if (prm.dir == sir::Direction::Output)
                withDefaults(*a,
                             prm.frameVar != sir::kNone ? prm.frameVar.index() : prm.slot.index());
            design_.subroutine(id).params.push_back(std::move(prm));
        }
        if (sym.returnValVar != nullptr && aggregateRet) {
            // The named return variable follows the function's lifetime
            // (6.21, 13.4.1). $return transfers its value to the caller;
            // static storage belongs to the declaration, not to a call.
            const ast::VariableSymbol& rv = *sym.returnValVar;
            const bool automatic = design_.subroutine(id).automatic;
            // A structure, or an array of them, per leaf (SIR_SPEC.md 4.2);
            // a container of structures, per member container.
            const bool isStruct = recordElement(ret).has_value();
            const auto record = recordContainer(ret);
            Storage held;
            held.frame = rv.lifetime == ast::VariableLifetime::Automatic;
            if (held.frame)
                held.var = record     ? structContainerFrameVars(rv, rv.location)
                           : isStruct ? structFrameVars(rv, rv.location)
                                      : frameVarOf(rv, rv.location);
            else
                held.slot = record     ? structContainerSlots(rv, rv.location)
                            : isStruct ? structSlots(rv, rv.location)
                                       : slotOf(rv, rv.location);
            std::vector<Leaf> leaves;
            if (isStruct || record)
                structLeaves(record ? record->type() : ret, "", leaves);
            else
                leaves.push_back({"", &ret, {}});
            const auto at = static_cast<std::uint32_t>(design_.subroutine(id).params.size());
            for (std::size_t k = 0; k < leaves.size(); ++k) {
                sir::Param prm;
                prm.name = "$return" + leaves[k].path;
                prm.dir = sir::Direction::Output;
                const auto leaf = static_cast<std::uint32_t>(k);
                prm.type = held.frame ? frameVar(sir::FrameVarId{held.var.index() + leaf}).type
                                      : design_.slot(sir::SlotId{held.slot.index() + leaf}).type;
                if (held.frame)
                    frameVar(sir::FrameVarId{held.var.index() + leaf}).defaultInit =
                        initValues_ && sir::isFourState(prm.type) && !leaves[k].initialized;
                if (automatic) {
                    prm.frameVar = sir::FrameVarId{held.var.index() + leaf};
                } else {
                    prm.slot = newSlot(rv, "$return" + leaves[k].path, *leaves[k].type,
                                       record ? std::vector<sir::ArrayDim>{} : leaves[k].dims,
                                       rv.location, false, record ? &prm.type : nullptr);
                    if (k == 0) b_.retSlots = prm.slot;
                }
                design_.subroutine(id).params.push_back(std::move(prm));
            }
            shape.emplace_back(at, static_cast<std::uint32_t>(leaves.size()));
            b_.retAggregate = held;
            b_.retAggregateType = &ret;
            if (hasMemberDefaults(ret)) {
                memberInitializers.emplace_back(&rv, held);
            }
        } else if (sym.returnValVar != nullptr && !ret.isVoid()) {
            // The function's own name as a variable (13.4.1).
            const ast::VariableSymbol& rv = *sym.returnValVar;
            if (rv.lifetime == ast::VariableLifetime::Automatic) {
                b_.retFrame = frameVarOf(rv, rv.location);
                frameVar(*b_.retFrame).defaultInit =
                    initValues_ && sir::isFourState(frameVar(*b_.retFrame).type);
            } else
                b_.retSlot = slotOf(rv, rv.location);
            withDefaults(rv, b_.retFrame ? b_.retFrame->index() : b_.retSlot->index());
        }
        argParams_[id] = std::move(shape);
        if (std::any_of(design_.subroutine(id).params.begin(), design_.subroutine(id).params.end(),
                        [](const auto& param) { return param.refStatic; }))
            qualifyReferenceBindings();
        // The default of an event is a new event (table 6-7), also for the
        // automatic output formals and the implicit return variable, whenever
        // execution enters the subroutine (13.3.2, 13.4.1).
        std::vector<sir::FrameVarId> own;
        for (const auto& p : design_.subroutine(id).params)
            if (p.dir == sir::Direction::Output && p.frameVar != sir::kNone)
                own.push_back(p.frameVar);
        if (b_.retFrame) own.push_back(*b_.retFrame);
        for (const auto var : own) {
            const Type event = frameVar(var).type;
            if (event.kind != sir::TypeKind::Event) continue;
            const auto made = [&] { return emit(Op::EventNew, event, {}, at); };
            if (frameVar(var).dims.empty()) {
                emitVoid(Op::Fstore, {Operand::frame(var), made().op}, at);
                continue;
            }
            Stores stores;
            std::vector<Place> places;
            arrayPlaces({Place::Home::Frame, var}, {}, places);
            for (Place& e : places)
                stores.emplace_back(std::move(e), made());
            flushStores(stores, false, at);
        }
        // A structure member's declaration initializer is its type default
        // (7.2.2), also for output formals and the implicit return variable.
        for (const auto& [variable, storage] : memberInitializers) {
            if (!storage.frame) {
                lowerStaticInit(*variable, storage.slot, variable->location, true);
                continue;
            }
            Stores stores;
            memberDefaults(storage, variable->getType(), stores, variable->location);
            flushStores(stores, false, variable->location);
        }
        if (constructor) {
            const auto* base = classType->getBaseConstructorCall();
            const auto& body = sym.getBody();
            if (base && base->kind == ast::ExpressionKind::NewClass &&
                body.kind == ast::StatementKind::List) {
                for (const auto* statement : body.as<ast::StatementList>().list) {
                    if (statement->kind != ast::StatementKind::VariableDeclaration) break;
                    lowerStatement(*statement);
                    b_.classPrologueDeclarations.push_back(statement);
                }
            }
            beginClassConstructor(*classType, at);
        }
        b_.beginning = b_.beginningOf = &sym;
        lowerStatement(sym.getBody());
        beginDeclared();
        if (!b_.dead) lowerReturn(nullptr, at);
        finishLexical();
    } catch (const Unsupported&) {
        b_ = std::move(saved);
        evalSymbol_ = savedEval;
        instance_ = savedInstance;
        throw;
    }
    subReads_[id] = readsOf(b_.reads, false);
    subHandleReads_[id] = readsOf(b_.reads, true);
    subVirtualReads_[id] = b_.virtualReads;
    b_ = std::move(saved);
    evalSymbol_ = savedEval;
    instance_ = savedInstance;
    return id;
}

std::pair<std::uint32_t, std::uint32_t> Lowerer::refParams(const ast::VariableSymbol& v) {
    // A ref argument: a frame variable that holds a ref to the actual, with
    // the type and shape of what it refers to (SIR_SPEC.md 8). An unpacked
    // structure, an array of them or a container of them has one per leaf or
    // member container, named <argument>.<member>.
    if (v.lifetime != ast::VariableLifetime::Automatic)
        unsupported(v.location,
                    "ref argument '" + std::string(v.name) + "' of a static subroutine");
    const bool isConst = v.flags.has(ast::VariableFlags::Const);
    const auto first = static_cast<sir::FrameVarId>(frameVars().size());
    const auto at = static_cast<std::uint32_t>(design_.subroutine(b_.sub).params.size());
    const auto add = [&](const std::string& path, sir::Type type,
                         const std::vector<sir::ArrayDim>& dims, const ast::Type& element) {
        sir::Param prm;
        prm.name = std::string(v.name) + path;
        prm.dir = isConst ? sir::Direction::ConstRef : sir::Direction::Ref;
        prm.type = type;
        prm.frameVar = static_cast<sir::FrameVarId>(frameVars().size());
        prm.refStatic = v.flags.has(ast::VariableFlags::RefStatic);
        frameVars().push_back(
            {prm.name,
             sir::isClass(type)
                 ? sir::classRefType(type.object, isConst)
                 : sir::refType(sir::isContainer(type) && dims.empty() ? type.detail
                                                                       : sir::TypeId{sir::kNone}),
             memoryDeclType(element, dims, v.location), dims, type});
        design_.subroutine(b_.sub).params.push_back(std::move(prm));
    };
    std::vector<sir::ArrayDim> outer;
    const ast::Type& et = arrayElement(v.getType(), outer);
    std::vector<ContainerLevel> levels;
    const auto record = recordContainer(v.getType(), &levels);
    if (!record && !recordOf(et).has_value()) {
        add("", typeOf(et, v.location), outer, et);
        b_.frameVars.insert_or_assign(&v, first);
        ownFrame(v, first);
        return {at, 1};
    }
    std::vector<Leaf> leaves;
    structLeaves(record ? record->type() : v.getType(), "", leaves);
    for (const Leaf& l : leaves) {
        std::vector<sir::ArrayDim> dims = l.dims;
        const ast::Type& element = arrayElement(*l.type, dims);
        // The dimensions of a member row belong to the element. The
        // argument is the single container that holds those rows (4.2).
        if (record) dims.clear();
        add(l.path, record ? wrapLevels(levels, l, v.location) : typeOf(element, v.location), dims,
            element);
    }
    const auto count = static_cast<std::uint32_t>(leaves.size());
    b_.structFrames.insert_or_assign(&v, first);
    ownFrame(v, first, count);
    return {at, count};
}

void Lowerer::refArguments(const ast::Expression& actual, const ast::Type& formal, bool isConst,
                           std::vector<Operand>& ops, slang::SourceLocation sl) {
    if (const auto record = recordContainer(formal)) {
        // A container of structures: a reference to each member container
        // (SIR_SPEC.md 8).
        const std::optional<Storage> st = storageOf(actual, sl);
        if (!st) unsupported(sl, "a container of structures argument of this actual");
        for (std::uint32_t k = 0; k < leafCount(record->type()); ++k) {
            const auto member = leafAt(*st, k);
            ops.push_back(referencePlace(storagePlace(member), isConst, sl).op);
        }
        return;
    }
    if (recordElement(formal).has_value()) {
        // A reference to each leaf of the actual, whose indices are
        // evaluated once (SIR_SPEC.md 8).
        const std::optional<Storage> st = storageOf(actual, sl);
        if (!st) unsupported(sl, "a ref argument of this actual");
        for (std::uint32_t k = 0; k < leafCount(formal); ++k)
            ops.push_back(refTo(leafAt(*st, k), isConst, sl).op);
        return;
    }
    ops.push_back(refOf(actual, isConst, sl).op);
}

void Lowerer::lowerReturn(const ast::Expression* e, slang::SourceLocation sl) {
    if (!b_.generated.empty()) {
        lowerProductionReturn(e, sl);
        return;
    }
    if (!b_.isSub) unsupported(sl, "return outside a subroutine");
    const auto finishReturn = [&] {
        leaveScopes(0, sl);
        triggerBlockEvent(b_.subSymbol, false, sl);
        if (design_.subroutine(b_.sub).classRole == sir::ClassRole::Constructor)
            emitVoid(Op::ObjectStageEnd, {}, sl);
    };
    const Type rt = design_.subroutine(b_.sub).returnType;
    if (b_.retAggregate && b_.retAggregateType != nullptr) {
        // The value goes to $return like an aggregate assignment
        // (SIR_SPEC.md 8, VALUE_SEMANTICS.md 3.13).
        const Storage held = *b_.retAggregate;
        const auto record = recordContainer(*b_.retAggregateType);
        if (e != nullptr && record) {
            storeMembers(held, *record, *e, sl);
        } else if (e != nullptr) {
            Stores stores;
            assignAggregate(held, *b_.retAggregateType, *e, stores, sl);
            flushStores(stores, false, sl);
        }
        if (b_.retSlots) {
            // A static function's $return slots.
            Storage out;
            out.slot = *b_.retSlots;
            Stores stores;
            for (std::uint32_t k = 0; record && k < leafCount(record->type()); ++k)
                stores.emplace_back(storagePlace(leafAt(out, k)), loadStorage(leafAt(held, k), sl));
            if (!record) copyAggregate(out, held, *b_.retAggregateType, stores, sl);
            flushStores(stores, false, sl);
        }
        finishReturn();
        terminate(Op::Ret, {}, sl);
        return;
    }
    if (rt.kind == sir::TypeKind::Void) {
        finishReturn();
        terminate(Op::Ret, {}, sl);
        return;
    }
    Val v;
    if (e != nullptr) {
        v = coerce(lowerExpr(*e), rt, sl);
    } else if (b_.retFrame) {
        v = emit(Op::Fload, frameVar(*b_.retFrame).type, {Operand::frame(*b_.retFrame)}, sl);
    } else if (b_.retSlot) {
        v = emit(Op::Load, design_.slot(*b_.retSlot).type, {Operand::slot(*b_.retSlot)}, sl);
    } else {
        unsupported(sl, "function without a return value");
    }
    const Val result = copyValue(v, rt, sl);
    finishReturn();
    terminate(Op::Ret, {result.op}, sl);
}

Val Lowerer::refOf(const ast::Expression& actual, bool isConst, slang::SourceLocation sl,
                   const std::optional<Val>& index) {
    // A random variable that a function in a constraint takes as const ref.
    if (const auto held = heldValues_.find(&actual); held != heldValues_.end()) {
        Place place;
        place.kind = Place::Kind::Frame;
        std::tie(place.frame, place.type) = held->second;
        return referencePlace(place, isConst, sl);
    }
    const auto* element = actual.as_if<ast::ElementSelectExpression>();
    if (element != nullptr && !index &&
        (isDynamicContainer(*element->value().type) || element->value().type->isAssociativeArray()))
        return containerReference(actual, isConst, sl);
    if (element != nullptr || index) {
        const auto* base = index ? &actual : &element->value();
        if (isRow(*base)) {
            // Bind the cell once. Each prefix selects a subarray in
            // declaration order, just as for ordinary frame storage.
            std::vector<const ast::Expression*> indices;
            if (!index) indices.push_back(&element->selector());
            while (isRowElement(*base)) {
                const auto& select = base->as<ast::ElementSelectExpression>();
                indices.push_back(&select.selector());
                base = &select.value();
            }
            const auto row = packedRow(*base->type, sl);
            if (!row) unsupported(sl, "reference to an element of this fixed-size array");
            const auto cell = containerReference(*base, isConst, sl);
            const auto local = newFrameVar(cell.type);
            frameVar(local).target = row->row.leaf;
            arrayElement(*base->type, frameVar(local).dims);
            emitVoid(Op::Fstore, {Operand::frame(local), cell.op}, sl);
            Storage bound{.frame = true, .var = local};
            for (auto it = indices.rbegin(); it != indices.rend(); ++it)
                bound.elem.push_back(lowerExpr(**it).op);
            if (index) bound.elem.push_back(index->op);
            return refTo(bound, isConst, sl);
        }
    }
    if (isRow(actual)) return containerReference(actual, isConst, sl);
    // Calls and mailbox outputs name the same cells, including the ones
    // the caller keeps while the callee waits (SIR_SPEC.md 5.8).
    if (isDynamicContainer(*actual.type) || actual.type->isAssociativeArray() ||
        (isObjectProperty(actual) && !isAggregate(*actual.type)))
        return referencePlace(placeOf(actual, sl), isConst, sl);
    // The variable a ref argument refers to: a variable, an element of an
    // unpacked array, or a member of an unpacked structure (13.5.2), with
    // the indices evaluated now (SIR_SPEC.md 8).
    std::vector<const ast::Expression*> indices;
    const ast::Expression* base = &actual;
    if (const std::optional<ArrayAccess> acc = arrayAccess(actual)) {
        base = acc->base;
        indices = acc->indices;
    }
    std::optional<Storage> st = storageOf(*base, sl);
    if (!st) unsupported(sl, "a ref argument of this actual");
    for (const ast::Expression* ix : indices) {
        const Val iv = lowerExpr(*ix);
        if (!sir::isIntegral(iv.type)) unsupported(sl, "index of this type");
        st->elem.push_back(iv.op);
    }
    if (index) st->elem.push_back(index->op);
    return refTo(*st, isConst, sl);
}

// The built-in methods of std::process (SIR_SPEC.md 7.7; SCHEDULER_SPEC.md
// 10.6): one instruction each, but two for suspend, which stops a process
// that suspends itself where that process can wait.
Val Lowerer::lowerProcessMethod(const ast::CallExpression& call, const ast::SubroutineSymbol& sym,
                                slang::SourceLocation sl) {
    const std::string_view name = sym.name;
    const auto args = call.arguments();
    Val none{Operand::temp(sir::TempId{0}), sir::voidType()};
    const auto process = typeOf(sym.getParentScope()->asSymbol().as<ast::ClassType>(), sl);
    if (name == "self") return emit(Op::ProcessSelf, process, {}, sl);
    if (!call.thisClass()) unsupported(sl, "process method '" + std::string(name) + "'");
    const auto handle = coerce(lowerClassReference(*call.thisClass()), process, sl);
    if (name == "status")
        return coerce(emit(Op::ProcessStatus, sir::s2(32), {handle.op}, sl), typeOf(*call.type, sl),
                      sl);
    if (name == "kill") {
        emitVoid(Op::ProcessKill, {handle.op}, sl);
        return none;
    }
    if (name == "await") {
        const auto cont = newBlock();
        terminate(Op::ProcessAwait, {handle.op, Operand::block(cont)}, sl);
        setBlock(cont);
        return none;
    }
    if (name == "suspend") {
        const bool waits =
            b_.isSub ? design_.subroutine(b_.sub).mayWait : !sir::waitsForbidden(proc().kind);
        if (!waits) {
            emitVoid(Op::ProcessSuspendOther, {handle.op}, sl);
            return none;
        }
        const auto cont = newBlock();
        terminate(Op::ProcessSuspend, {handle.op, Operand::block(cont)}, sl);
        setBlock(cont);
        return none;
    }
    if (name == "resume") {
        emitVoid(Op::ProcessResume, {handle.op}, sl);
        return none;
    }
    if (name == "get_randstate")
        return emit(Op::ProcessRandstate, sir::Type{sir::TypeKind::String, 0}, {handle.op}, sl);
    if (name == "set_randstate" && args.size() == 1) {
        const auto text = coerce(lowerExpr(*args[0]), sir::Type{sir::TypeKind::String, 0}, sl);
        emitVoid(Op::ProcessRandstateSet, {handle.op, text.op}, sl);
        return none;
    }
    if (name == "srandom" && args.size() == 1) {
        emitVoid(Op::ProcessSrandom, {handle.op, coerce(lowerExpr(*args[0]), sir::u2(32), sl).op},
                 sl);
        return none;
    }
    unsupported(sl, "process method '" + std::string(name) + "'");
}

// A weak reference is an object whose referent does not count as held
// (IEEE 1800-2023 8.30, SIR_SPEC.md 7.9). The identity that get_id gives is
// that of the object, whatever class its handle has.
Val Lowerer::lowerWeakMethod(const ast::CallExpression& call, const ast::SubroutineSymbol& sym,
                             std::optional<sir::ClassId> construction, slang::SourceLocation sl) {
    const std::string_view name = sym.name;
    const auto args = call.arguments();
    const auto type =
        sir::classType(classOf(sym.getParentScope()->asSymbol().as<ast::ClassType>()));
    const auto target = sir::classType(design_.classes[type.object.index()].weakTarget);
    const auto referent = [&] { return coerce(lowerExpr(*args[0]), target, sl); };
    if (construction) return emit(Op::ObjectWeakNew, type, {referent().op}, sl);
    if (name == "get_id")
        return coerce(emit(Op::ObjectId, sir::u2(64), {referent().op}, sl), sir::s2(64), sl);
    if (!call.thisClass() || (name != "get" && name != "clear"))
        unsupported(sl, "weak_reference method '" + std::string(name) + "'");
    const auto handle = coerce(lowerClassReference(*call.thisClass()), type, sl);
    if (name == "get") return emit(Op::ObjectWeakLock, target, {handle.op}, sl);
    emitVoid(Op::ObjectWeakClear, {handle.op}, sl);
    return {Operand::temp(sir::TempId{0}), sir::voidType()};
}

// The built-in methods of std::semaphore and std::mailbox #(T) (SIR_SPEC.md
// 7.8): a semaphore's are instructions; a mailbox's are queue operations on
// its message fields with mailbox.wait in a loop that tests again after each
// wake-up, and mailbox.notify after each change. Values used after a wait
// live in frame variables (SIR_SPEC.md 5.1).
Val Lowerer::lowerSyncMethod(const ast::CallExpression& call, const ast::SubroutineSymbol& sym,
                             std::optional<sir::ClassId> construction, bool baseConstruction,
                             slang::SourceLocation sl) {
    const std::string_view name = sym.name;
    const auto args = call.arguments();
    Val none{Operand::temp(sir::TempId{0}), sir::voidType()};
    const auto& owner = sym.getParentScope()->asSymbol().as<ast::ClassType>();
    const auto cls = classOf(owner);
    const auto handleType = sir::classType(cls);
    const bool semaphore = isSemaphoreClass(owner);
    const auto count = [&](std::size_t i) {
        return i < args.size() ? coerce(lowerExpr(*args[i]), sir::s2(32), sl)
                               : constant(sir::s2(32), semaphore && name != "new" ? 1 : 0);
    };
    if (construction) {
        // super.new of a class that extends it makes its part of `this` (8.17).
        const auto first = count(0);
        if (baseConstruction) emitVoid(Op::ObjectBaseInit, {}, sl);
        const auto handle = baseConstruction ? coerce(classReceiver(sl), handleType, sl)
                                             : emit(Op::ObjectNew, handleType, {}, sl);
        emitVoid(semaphore ? Op::SemaphoreNew : Op::MailboxNew, {handle.op, first.op}, sl);
        return handle;
    }
    const auto handle =
        coerce(call.thisClass() ? lowerClassReference(*call.thisClass()) : classReceiver(sl),
               handleType, sl);
    const Type result = call.type->isVoid() ? sir::voidType() : typeOf(*call.type, sl);
    if (semaphore) {
        if (name == "put") {
            emitVoid(Op::SemaphorePut, {handle.op, count(0).op}, sl);
            return none;
        }
        if (name == "try_get")
            return coerce(emit(Op::SemaphoreTryget, sir::s2(32), {handle.op, count(0).op}, sl),
                          result, sl);
        if (name == "get") {
            const auto cont = newBlock();
            terminate(Op::SemaphoreGet, {handle.op, count(0).op, Operand::block(cont)}, sl);
            setBlock(cont);
            return none;
        }
        unsupported(sl, "semaphore method '" + std::string(name) + "'");
    }
    // A mailbox: its messages are its fields, a queue of T or, when T is an
    // unpacked structure, one queue for each member (SIR_SPEC.md 4.2).
    struct Part {
        sir::ClassFieldId field;
        Type queue, element;
    };
    std::vector<Part> parts;
    const auto addParts = [&](std::uint32_t first, std::size_t count) {
        const auto& fields = design_.classes[cls.index()].fields;
        for (auto k = first; k < first + count; ++k)
            parts.push_back(
                {{cls, k}, fields[k].type, design_.typeEntry(fields[k].type.detail).value});
    };
    // One without a type parameter takes a message of any type, with the
    // number of its type; a variable takes one of an equivalent type, and
    // the variable of a handle null (15.4.5 to 15.4.9; UNSPECIFIED_BEHAVIOR J14).
    const bool untyped = isUntypedMailbox(owner);
    const ast::Type& messageType = !untyped       ? *mailboxElement(owner)
                                   : args.empty() ? *call.type
                                                  : *args[0]->type;
    addParts(0, untyped ? 1 : design_.classes[cls.index()].fields.size());
    // classOf has reported the type of the messages.
    if (parts.empty()) unsupported(sl, "mailbox of this type of message");
    const Part counted = parts.front();
    const bool structure = recordOf(messageType).has_value();
    // null has no fields: its number says all of it.
    constexpr auto nullKind = ~std::uint64_t{0};
    auto kind = nullKind;
    const auto& canonicalType = messageType.getCanonicalType();
    const bool handles =
        untyped && (canonicalType.isClass() || canonicalType.isEvent() ||
                    canonicalType.isCHandle() || canonicalType.isVirtualInterface());
    if (untyped && name != "num") {
        parts.clear();
        if (!canonicalType.isNull()) {
            kind = messageKind(cls, messageType, sl);
            addParts(messageKinds_[kind].field, 1);
        }
    }
    const auto keep = [&](const Val& v) {
        const auto var = newFrameVar(v.type);
        emitVoid(Op::Fstore, {Operand::frame(var), v.op}, sl);
        return var;
    };
    const auto load = [&](sir::FrameVarId var) {
        return emit(Op::Fload, frameVar(var).type, {Operand::frame(var)}, sl);
    };
    const auto size = [&](const Val& h) {
        const auto value =
            emit(Op::ObjectRead, counted.queue, {Operand::classField(counted.field), h.op}, sl);
        return emit(Op::ContainerSize, sir::u2(64), {value.op}, sl);
    };
    // Whether a message may go in: no bound, or fewer messages than it.
    const auto room = [&](const Val& h) {
        const auto bound = emit(Op::MailboxBound, sir::s2(32), {h.op}, sl);
        const auto unbounded =
            emit(Op::Eq, sir::u2(1), {bound.op, constant(sir::s2(32), 0).op}, sl);
        const auto below =
            emit(Op::Lt, sir::u2(1), {size(h).op, coerce(bound, sir::u2(64), sl).op}, sl);
        return emit(Op::Or, sir::u2(1), {unbounded.op, below.op}, sl);
    };
    const auto nonEmpty = [&](const Val& h) {
        return emit(Op::Ne, sir::u2(1), {size(h).op, constant(sir::u2(64), 0).op}, sl);
    };
    if (name == "num") return coerce(size(handle), result, sl);
    const bool put = name == "put" || name == "try_put";
    const bool take = name == "get" || name == "try_get";
    const bool peek = name == "peek" || name == "try_peek";
    if ((!put && !take && !peek) || args.size() != 1)
        unsupported(sl, "mailbox method '" + std::string(name) + "'");
    const bool waits = name == "put" || name == "get" || name == "peek";
    // What goes in, evaluated once; or the places a message goes to.
    std::vector<sir::FrameVarId> message, targets;
    if (put) {
        std::vector<Val> values;
        if (structure)
            aggregateValues(*args[0], messageType, values, sl);
        else if (!parts.empty())
            values.push_back(lowerExpr(*args[0]));
        if (values.size() != parts.size())
            throw std::logic_error("mailbox message of another shape");
        for (std::size_t k = 0; k < parts.size(); ++k)
            message.push_back(keep(copyValue(values[k], parts[k].element, sl)));
    } else {
        const ast::Expression& target = *outputPlace(args[0]);
        std::vector<Val> refs;
        if (structure) {
            const auto st = storageOf(target, sl);
            if (!st) unsupported(sl, "a ref argument of this actual");
            std::vector<Place> places;
            storagePlaces(*st, messageType, places, sl);
            for (const Place& place : places)
                refs.push_back(referencePlace(place, false, sl));
        } else
            refs.push_back(refOf(target, false, sl));
        for (std::size_t k = 0; k < parts.size(); ++k) {
            targets.push_back(newFrameVar(refs.at(k).type));
            frameVar(targets[k]).target = parts[k].element;
            emitVoid(Op::Fstore, {Operand::frame(targets[k]), refs[k].op}, sl);
        }
    }
    const auto held = keep(handle);
    const auto check = newBlock();
    const auto act = newBlock();
    const auto done = newBlock();
    const Val answer = waits ? none : blockParam(done, result);
    jump(check, sl);
    setBlock(check);
    {
        const auto h = load(held);
        const auto ready = put ? room(h) : nonEmpty(h);
        if (waits) {
            const auto wait = newBlock();
            terminate(Op::BrIf, {ready.op, Operand::block(act), Operand::block(wait)}, sl);
            setBlock(wait);
            terminate(Op::MailboxWait, {h.op, Operand::block(check)}, sl);
        } else {
            terminate(
                Op::BrIf,
                {ready.op, Operand::block(act), Operand::block(done, 1), constant(result, 0).op},
                sl);
        }
    }
    setBlock(act);
    {
        const auto h = load(held);
        const auto receiver = [&](const Part& part) {
            return emit(Op::ObjectRef, sir::refType(part.queue.detail),
                        {Operand::classField(part.field), h.op}, sl);
        };
        const auto first = [&](const Part& part) {
            const auto all =
                emit(Op::ObjectRead, part.queue, {Operand::classField(part.field), h.op}, sl);
            return emit(Op::ContainerRead, part.element, {all.op, constant(sir::s2(32), 0).op}, sl);
        };
        const auto pop = [&](const Part& part) {
            const auto from = receiver(part);
            return emit(Op::QueuePopFront, part.element,
                        {Operand::typeRow(part.queue.detail), from.op}, sl);
        };
        const auto push = [&](const Part& part, const Val& value) {
            const auto to = receiver(part);
            emitVoid(Op::QueuePushBack, {Operand::typeRow(part.queue.detail), to.op, value.op}, sl);
        };
        const auto give = [&](std::size_t k, const Val& value) {
            Place to;
            to.kind = Place::Kind::Ref;
            to.frame = targets[k];
            to.type = parts[k].element;
            storePlace(to, copyValue(value, to.type, sl), false, sl);
        };
        const auto number = [&](std::uint64_t k) { return constant(sir::s2(32), k); };
        if (put) {
            if (untyped) push(counted, number(kind));
            for (std::size_t k = 0; k < parts.size(); ++k)
                push(parts[k], load(message[k]));
        } else {
            const auto taken = newBlock();
            if (untyped) {
                // The type of the message, before anything changes (15.4.5).
                const auto had = first(counted);
                const auto is = [&](std::uint64_t k) {
                    return emit(Op::Eq, sir::u2(1), {had.op, number(k).op}, sl);
                };
                const auto fits = newBlock(), other = newBlock();
                terminate(Op::BrIf, {is(kind).op, Operand::block(fits), Operand::block(other)}, sl);
                setBlock(other);
                if (handles) {
                    const auto isNull = newBlock(), wrong = newBlock();
                    terminate(Op::BrIf,
                              {is(nullKind).op, Operand::block(isNull), Operand::block(wrong)}, sl);
                    setBlock(isNull);
                    give(0, coerce(nullHandle(), parts[0].element, sl));
                    jump(taken, sl);
                    setBlock(wrong);
                }
                if (waits) {
                    emitVoid(Op::DesignError,
                             {Operand::str("the type of the message is not equivalent to '" +
                                           messageType.toString() +
                                           "', the type of the variable (IEEE 1800-2023 15.4.5)")},
                             sl);
                    jump(done, sl);
                } else
                    terminate(Op::Br,
                              {Operand::block(done, 1), constant(result, ~std::uint64_t{0}).op},
                              sl);
                setBlock(fits);
            }
            for (std::size_t k = 0; k < parts.size(); ++k)
                give(k, take ? pop(parts[k]) : first(parts[k]));
            jump(taken, sl);
            setBlock(taken);
            if (untyped && take) (void)pop(counted);
        }
        if (put || take) emitVoid(Op::MailboxNotify, {h.op}, sl);
        if (waits)
            jump(done, sl);
        else
            terminate(Op::Br, {Operand::block(done, 1), constant(result, 1).op}, sl);
    }
    setBlock(done);
    return answer;
}

Val Lowerer::refTo(const Storage& st, bool isConst, slang::SourceLocation sl) {
    // The one place a reference is made: to a slot or frame variable, or to
    // the element its indices, evaluated already, choose; for a structure,
    // to one of its leaves (SIR_SPEC.md 8). The call writes what it refers
    // to, unless the argument is const. Both an object field and an element
    // of a member container already have a place (SIR_SPEC.md 4.2, 5.8, 8).
    if (st.copied) unsupported(sl, "a ref argument of a part of a union");
    if (st.object || !st.selects.empty()) return referencePlace(storagePlace(st), isConst, sl);
    std::vector<Operand> ops{st.frame ? Operand::frame(st.var) : Operand::slot(st.slot)};
    ops.insert(ops.end(), st.elem.begin(), st.elem.end());
    // A selected element can itself be a fixed array. The reference names
    // its first element in declaration order; the formal retains the
    // remaining dimensions (13.5.2, SIR_SPEC.md 8). Complete the coordinates
    // here so every tier sees the same ordinary ref.make operation.
    const std::vector<sir::ArrayDim>& dims =
        st.frame ? frameVar(st.var).dims : design_.slot(st.slot).dims;
    const bool whole = st.elem.empty() && !dims.empty();
    if (!st.elem.empty()) {
        for (std::size_t d = st.elem.size(); d < dims.size(); ++d)
            ops.push_back(constant(sir::s2(64), static_cast<std::uint64_t>(dims[d].left)).op);
    }
    if (!st.frame) {
        noteRead({st.slot, 0, 0, 0, 0});
        if (!isConst) noteWrite({st.slot, 0, 0, 0, 0});
    } else {
        noteVirtual(st.var, false, sl);
        if (!isConst) noteVirtual(st.var, true, sl);
    }
    // A ref formal passed on stands for the variable it refers to, so the
    // reference has that variable's type.
    sir::Type value = st.frame ? frameVar(st.var).type : design_.slot(st.slot).type;
    if (value.kind == sir::TypeKind::Ref) value = frameVar(st.var).target;
    // A reference to one container names its descriptor; one to an array of
    // containers does not, as the formal has it.
    const Type type =
        whole && sir::isContainer(value) ? sir::refType() : sir::refTypeOf(value, isConst);
    return emit(Op::RefMake, type, std::move(ops), sl);
}

namespace {
/// Whether an expression selects from what an object or a virtual interface
/// handle holds, so that naming it evaluates the handle.
bool heldElsewhere(const ast::Expression& e) {
    switch (e.kind) {
        case ast::ExpressionKind::NamedValue: {
            const auto& symbol = e.as<ast::NamedValueExpression>().symbol;
            return symbol.kind == ast::SymbolKind::ClassProperty &&
                   symbol.as<ast::ClassPropertySymbol>().lifetime != ast::VariableLifetime::Static;
        }
        case ast::ExpressionKind::MemberAccess: {
            const auto& value = e.as<ast::MemberAccessExpression>().value();
            return value.type->isClass() || value.type->isVirtualInterface() ||
                   heldElsewhere(value);
        }
        case ast::ExpressionKind::ElementSelect:
            return heldElsewhere(e.as<ast::ElementSelectExpression>().value());
        case ast::ExpressionKind::RangeSelect:
            return heldElsewhere(e.as<ast::RangeSelectExpression>().value());
        default: return false;
    }
}
}  // namespace

Operand Lowerer::arrayArgument(const ast::Expression& actual, const sir::Param& prm,
                               const std::vector<sir::ArrayDim>& dims, sir::TypeId declared,
                               slang::SourceLocation sl) {
    // A fixed-size unpacked array argument is passed as the whole array, or
    // a run of elements of one, and copied element by element (SIR_SPEC.md
    // 8). An input that is not a variable is first computed into an array
    // of the caller's frame.
    const std::optional<ArrayTarget> a = arrayTarget(actual);
    if (a && a->home == Place::Home::Slot && !sir::isContainer(prm.type)) {
        const sir::Slot& slot = design_.slot(a->slot);
        Operand o = Operand::slot(a->slot);
        if (!a->indices.empty()) {
            // The elements of a sub-array lie together, from its left bounds.
            std::vector<std::int64_t> first = a->indices;
            std::uint32_t count = 1;
            for (std::size_t d = a->indices.size(); d < slot.dims.size(); ++d) {
                first.push_back(slot.dims[d].left);
                count *= static_cast<std::uint32_t>((slot.dims[d].left <= slot.dims[d].right
                                                         ? slot.dims[d].right - slot.dims[d].left
                                                         : slot.dims[d].left - slot.dims[d].right) +
                                                    1);
            }
            o.firstElem = elementNumber(slot, first);
            o.numElems = count;
        }
        const sir::SlotRange r{a->slot, o.firstElem, o.numElems, 0, 0};
        if (prm.dir != sir::Direction::Input) noteWrite(r);
        if (prm.dir != sir::Direction::Output) noteRead(r);
        return o;
    }
    if (a && a->home == Place::Home::Frame && a->indices.empty() && !sir::isContainer(prm.type))
        return Operand::frame(a->frameHome());
    if (prm.dir != sir::Direction::Input)
        unsupported(sl, "an output or inout array argument of this actual");
    const auto fv = static_cast<sir::FrameVarId>(frameVars().size());
    frameVars().push_back({"", prm.type, declared, dims, {}});
    Stores stores;
    // What arrayTarget found is copied from: lowering the actual again
    // would evaluate it twice, a function's value calling the function
    // again (4.9.7: an input is evaluated once, at the call).
    if (a)
        copyArray(ArrayBase{Place::Home::Frame, fv}, {}, baseOf(*a), a->indices, stores, sl);
    else
        assignArray(ArrayBase{Place::Home::Frame, fv}, {}, actual, stores, sl);
    flushStores(stores, false, sl);
    return Operand::frame(fv);
}

Val Lowerer::lowerCall(const ast::CallExpression& call) {
    if (auto coverage = lowerCoverageMethod(call)) return *coverage;
    const auto& sym = *std::get<0>(call.subroutine);
    const ast::Type& ret = sym.getReturnType();
    if (returnsInArguments(ret)) {
        // Such a value not used: it still needs a place to go.
        (void)callAggregate(call);
        return {Operand::temp(sir::TempId{0}), sir::voidType()};
    }
    return lowerCallTo(call, nullptr);
}

Lowerer::Storage Lowerer::tempStorage(const ast::Type& t, slang::SourceLocation sl) {
    Storage st;
    st.frame = true;
    st.var = sir::FrameVarId{static_cast<std::uint32_t>(frameVars().size())};  // the next one
    std::vector<Leaf> leaves;
    structLeaves(t, "", leaves);
    for (const Leaf& leaf : leaves) {
        std::vector<sir::ArrayDim> dims = leaf.dims;
        const ast::Type& element = arrayElement(*leaf.type, dims);
        frameVars().push_back(
            {"", typeOf(element, sl), memoryDeclType(element, dims, sl), std::move(dims), {}});
    }
    return st;
}

Lowerer::Storage Lowerer::callAggregate(const ast::CallExpression& call) {
    const slang::SourceLocation sl = call.sourceRange.start();
    const Storage tmp = valueStorage(std::get<0>(call.subroutine)->getReturnType(), sl);
    (void)lowerCallTo(call, &tmp);
    return tmp;
}

std::optional<Lowerer::LaterWork> Lowerer::laterWork(const ast::SubroutineSymbol& f) {
    if (const auto it = laterWork_.find(&f); it != laterWork_.end()) return it->second;
    laterWork_[&f] = std::nullopt;  // a recursive call adds nothing
    std::optional<LaterWork> found;
    const auto take = [&](slang::SourceLocation at, const std::string& what) {
        if (!found) found = LaterWork{at, what + " in '" + std::string(f.name) + "'"};
    };
    // A blocking ->, $strobe, $monitor and deferred assertions do not
    // count (SCHEDULER_SPEC.md 6.5), nor the initial value of a static
    // variable, which static initialization runs, not the call.
    auto visitor = ast::makeVisitor(
        VisitRandSequenceBlocks{},
        [&](auto& v, const ast::VariableSymbol& s) {
            if (s.lifetime == ast::VariableLifetime::Automatic) v.visitDefault(s);
        },
        [&](auto& v, const ast::AssignmentExpression& a) {
            if (a.isNonBlocking()) take(a.sourceRange.start(), "a nonblocking assignment");
            v.visitDefault(a);
        },
        [&](auto& v, const ast::EventTriggerStatement& t) {
            if (t.isNonBlocking) take(t.sourceRange.start(), "a nonblocking event trigger");
            v.visitDefault(t);
        },
        [&](auto& v, const ast::BlockStatement& b) {
            if (b.blockKind == ast::StatementBlockKind::JoinNone)
                take(startOf(b), "a fork with join_none");
            v.visitDefault(b);
        },
        [&](auto& v, const ast::CallExpression& c) {
            if (!c.isSystemCall()) {
                const ast::SubroutineSymbol& callee = *std::get<0>(c.subroutine);
                if (callee.subroutineKind == ast::SubroutineKind::Function)
                    if (const std::optional<LaterWork> inner = laterWork(definitionOf(callee));
                        inner && !found)
                        found = inner;
            }
            v.visitDefault(c);
        });
    f.visit(visitor);  // its declarations and its body
    laterWork_[&f] = found;
    return found;
}

void Lowerer::lowerBroadcast(const ast::CallExpression& call, const ast::SubroutineSymbol& task,
                             const ast::SubroutineSymbol* through,
                             const std::vector<const ast::Expression*>& actuals) {
    const slang::SourceLocation sl = call.sourceRange.start();
    const auto callOf = [&](const ast::SubroutineSymbol* definition) {
        interfaceCallee_ = through;
        interfaceActuals_ = actuals;
        broadcastTo_ = definition;
        (void)lowerCallTo(call, nullptr);
    };
    if (through == nullptr && evalSymbol_ != nullptr)
        if (const auto* one = definitionNamed(call, *evalSymbol_)) return callOf(one);
    const auto definitions = definitionsOf(task);
    if (definitions.empty()) {
        // An error with the result that the standard gives, nothing
        // (SCHEDULER_SPEC.md 16.2).
        emitVoid(Op::Syscall,
                 {Operand::str("$error"), scopeOperand(),
                  Operand::str("no module defines the task '" + std::string(task.name) + "'")},
                 sl, sir::ErrorOrigin::Explicit);
        return;
    }
    promoteLexical();
    const auto fork = "fork" + std::to_string(b_.forks++) + ".";
    std::vector<Operand> ops;
    for (const auto* definition : definitions) {
        const ForkBranch branch{.name = fork + std::to_string(ops.size()),
                                .at = sl,
                                .fork = sl,
                                .scope = b_.scope,
                                .automatic = true,
                                .waits = true};
        ops.push_back(Operand::process(forkChild(&call, branch, [&] { callOf(definition); })));
    }
    ops.push_back(Operand::str("join"));
    const auto after = newBlock();
    ops.push_back(Operand::block(after));
    terminate(Op::Fork, std::move(ops), sl);
    setBlock(after);
}

Val Lowerer::lowerCallTo(const ast::CallExpression& call, const Storage* retTo,
                         std::optional<sir::ClassId> construction, bool baseConstruction) {
    const slang::SourceLocation sl = call.sourceRange.start();
    const SizeCheck arguments(*this);
    // A call through a virtual interface goes to the subroutine of the
    // instance the handle holds (25.9; SIR_SPEC.md 3.2.3): slang binds the
    // one of the interface's type, which belongs to no instance.
    const auto* const callee = std::exchange(interfaceCallee_, nullptr);
    const std::vector<const ast::Expression*> instanceActuals =
        std::exchange(interfaceActuals_, {});
    if (callee == nullptr && !construction && call.thisClass() != nullptr &&
        call.thisClass()->type->isVirtualInterface())
        return lowerInterfaceCall(call, retTo);
    const auto& called = callee != nullptr ? *callee : *std::get<0>(call.subroutine);
    const auto* const branch = std::exchange(broadcastTo_, nullptr);
    if (branch == nullptr && isBroadcast(called)) {
        lowerBroadcast(call, called, callee, instanceActuals);
        return {Operand::temp(sir::TempId{0}), sir::voidType()};
    }
    // A method that the interface only declares runs in the module that
    // defines it (25.7).
    const auto& sym = *calledMethod(branch != nullptr ? branch : &definitionOf(called));
    if (sym.flags.has(ast::MethodFlags::DPIImport)) {
        if (auto signature = dpiSignature(sym); !signature.empty())
            return lowerDpiCall(call, sym, std::move(signature));
    }
    if (sym.flags.has(ast::MethodFlags::BuiltIn) && !isHookPlaceholder(sym) &&
        !isInheritedConstructor(sym)) {
        if (const auto* owner = sym.getParentScope();
            owner != nullptr && owner->asSymbol().kind == ast::SymbolKind::ClassType) {
            const auto& type = owner->asSymbol().as<ast::ClassType>();
            if (isProcessClass(type)) return lowerProcessMethod(call, sym, sl);
            if (weakTarget(type) != nullptr) return lowerWeakMethod(call, sym, construction, sl);
            if (isSemaphoreClass(type) || mailboxElement(type) != nullptr || isUntypedMailbox(type))
                return lowerSyncMethod(call, sym, construction, baseConstruction, sl);
        }
        if (auto mode = lowerObjectModeMethod(call, sym, sl)) return *mode;
        if (sym.name == "srandom" && call.arguments().size() == 1) {
            const auto receiver =
                call.thisClass() ? lowerClassReference(*call.thisClass()) : classReceiver(sl);
            const auto seed = coerce(lowerExpr(*call.arguments()[0]), sir::u2(32), sl);
            emitVoid(Op::ObjectSeed, {receiver.op, seed.op}, sl);
            return {Operand::temp(sir::TempId{0}), sir::voidType()};
        }
        // The random state of an object (RANDOMIZE_SPEC.md; 18.13.4, 18.13.5).
        const sir::Type text{sir::TypeKind::String, 0};
        if (sym.name == "get_randstate" && call.arguments().empty()) {
            const auto receiver =
                call.thisClass() ? lowerClassReference(*call.thisClass()) : classReceiver(sl);
            return emit(Op::ObjectRandstate, text, {receiver.op}, sl);
        }
        if (sym.name == "set_randstate" && call.arguments().size() == 1) {
            const auto receiver =
                call.thisClass() ? lowerClassReference(*call.thisClass()) : classReceiver(sl);
            const auto state = coerce(lowerExpr(*call.arguments()[0]), text, sl);
            emitVoid(Op::ObjectRandstateSet, {receiver.op, state.op}, sl);
            return {Operand::temp(sir::TempId{0}), sir::voidType()};
        }
        unsupported(sl, "class built-in method '" + std::string(sym.name) + "'");
    }
    // A function that schedules work after it returns may be called only
    // from a thread of an initial or always procedure (13.4.4,
    // SCHEDULER_SPEC.md 6.5); a call inside a function counts where that
    // function is called.
    if (!b_.isSub && sym.subroutineKind == ast::SubroutineKind::Function) {
        const sir::ProcessKind k = proc().kind;
        const char* caller =
            k == sir::ProcessKind::StaticInit ? "the initial value of a static variable"
            : k == sir::ProcessKind::Cont     ? "a continuous assignment"
            : k == sir::ProcessKind::Final    ? "a final procedure"
            : k == sir::ProcessKind::Override ? "the right side of a procedural assign or force"
                                              : nullptr;
        if (caller != nullptr)
            if (const std::optional<LaterWork> w = laterWork(sym))
                error(sl,
                      "'" + std::string(sym.name) +
                          "' schedules work that runs after it returns, so it can be called only "
                          "from an initial or always procedure, not from " +
                          caller,
                      w->at, w->what);
    }
    const auto* methodScope = sym.getParentScope();
    const bool method = !construction && methodScope &&
                        methodScope->asSymbol().kind == ast::SymbolKind::ClassType &&
                        !sym.flags.has(ast::MethodFlags::Static);
    std::optional<Val> receiver;
    if (method)
        receiver = call.thisClass() ? lowerClassReference(*call.thisClass()) : classReceiver(sl);
    else if (!construction && call.thisClass() && callee == nullptr)
        static_cast<void>(lowerClassReference(*call.thisClass()));
    const bool pure = method && sym.flags.has(ast::MethodFlags::Pure);
    std::optional<sir::Subroutine> interfaceSignature;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> shape;
    sir::SubroutineId id{sir::kNone};
    if (pure) {
        const auto slot = virtualSlotOf(sym);
        const auto& contract = design_.virtualSlots[slot.index()];
        auto& signature = interfaceSignature.emplace();
        signature.returnType = contract.result;
        signature.mayWait = contract.mayWait;
        signature.params.push_back({"this", sir::Direction::Input,
                                    sir::classType(contract.declaring), sir::kNone,
                                    sir::FrameVarId{0}});
        signature.frame.push_back({"this", sir::classType(contract.declaring)});
        // One shape entry per source argument, covering its parameters: one,
        // or one per leaf of an unpacked structure (SIR_SPEC.md 8), as the
        // slot lists them (virtualSlotOf).
        std::size_t next = 0;
        for (const auto* formal : sym.getArguments()) {
            std::uint32_t count = 1;
            std::vector<sir::ArrayDim> outer;
            if (const auto record = recordContainer(formal->getType())) {
                count = leafCount(record->type());  // One per member container.
            } else if (recordOf(arrayElement(formal->getType(), outer)).has_value()) {
                std::vector<Leaf> leaves;
                structLeaves(formal->getType(), "", leaves);
                count = static_cast<std::uint32_t>(leaves.size());
            }
            const auto at = static_cast<std::uint32_t>(signature.params.size());
            for (std::uint32_t k = 0; k < count; ++k) {
                if (next == contract.parameters.size())
                    unsupported(sl, "call with this argument list");
                const auto& parameter = contract.parameters[next++];
                sir::Param argument;
                argument.type = parameter.type;
                argument.dir = parameter.dir;
                argument.refStatic = parameter.refStatic;
                argument.frameVar =
                    sir::FrameVarId{static_cast<std::uint32_t>(signature.params.size())};
                signature.params.push_back(std::move(argument));
                signature.frame.push_back({"", parameter.type, parameter.declType, parameter.dims});
            }
            shape.emplace_back(at, count);
        }
        // The hidden $return arguments of an aggregate result follow.
        if (const auto at = static_cast<std::uint32_t>(signature.params.size());
            next < contract.parameters.size() && returnsInArguments(sym.getReturnType())) {
            for (; next < contract.parameters.size(); ++next) {
                const auto& parameter = contract.parameters[next];
                sir::Param result;
                result.type = parameter.type;
                result.dir = parameter.dir;
                result.frameVar =
                    sir::FrameVarId{static_cast<std::uint32_t>(signature.params.size())};
                signature.params.push_back(std::move(result));
                signature.frame.push_back({"", parameter.type, parameter.declType, parameter.dims});
            }
            shape.emplace_back(at, static_cast<std::uint32_t>(signature.params.size()) - at);
        }
        if (next != contract.parameters.size()) unsupported(sl, "call with this argument list");
    } else {
        id = subroutineOf(sym, sl);
        if (sampleReads_ != nullptr) id = predicateFunction(id).value_or(id);
        callees_.add(b_, id, callee != nullptr);
        // Instance methods and constructors contribute their actuals, not
        // their bodies, to implicit sensitivity. Static methods remain ordinary calls.
        // Nor does a call inside the expression of a timing control: the body is
        // looked into as if it stood at the call, where a name is no part of the
        // sensitivity (9.2.2.2.1 c; SCHEDULER_SPEC.md 6.3, amended 2026-12-16).
        if (!method && !construction && sym.subroutineKind == ast::SubroutineKind::Function &&
            b_.actions == 0 && b_.classReferenceDepth == 0 && b_.timingControls == 0)
            readCallees_.add(b_, id, callee != nullptr);
        shape = argParams_[id];
    }
    const auto signature = [&]() -> const sir::Subroutine& {
        return interfaceSignature ? *interfaceSignature : design_.subroutine(id);
    };
    const std::vector<sir::Param> params = signature().params;
    const Type rt = signature().returnType;
    const bool waits = signature().mayWait;
    // Through a virtual interface, the actuals in the instance called,
    // whose defaults are its own (lowerInterfaceCall).
    const std::span<const ast::Expression* const> args =
        callee != nullptr ? std::span<const ast::Expression* const>(instanceActuals)
                          : call.arguments();
    const auto formals = sym.getArguments();
    if (args.size() != formals.size() || shape.size() < args.size())
        unsupported(sl, "call with this argument list");

    bool qualified = false;
    if (call.syntax && call.syntax->kind == slang::syntax::SyntaxKind::InvocationExpression) {
        const slang::syntax::SyntaxNode* name =
            call.syntax->as<slang::syntax::InvocationExpressionSyntax>().left.get();
        if (name->kind == slang::syntax::SyntaxKind::ScopedName) {
            const auto& scoped = name->as<slang::syntax::ScopedNameSyntax>();
            qualified = scoped.separator.kind == slang::parsing::TokenKind::DoubleColon;
            while (name->kind == slang::syntax::SyntaxKind::ScopedName) {
                const auto& part = name->as<slang::syntax::ScopedNameSyntax>();
                qualified = qualified || part.right->getFirstToken().kind ==
                                             slang::parsing::TokenKind::SuperKeyword;
                name = part.left.get();
            }
        }
        qualified =
            qualified || name->getFirstToken().kind == slang::parsing::TokenKind::SuperKeyword;
    }
    bool dynamic = method && isVirtualMethod(sym) && !qualified;
    const auto slot = dynamic ? virtualSlotOf(sym) : sir::VirtualSlotId{sir::kNone};
    if (dynamic)
        virtualCalls_.push_back({b_.isSub ? sir::Owner::of(b_.sub) : sir::Owner::of(b_.proc), slot,
                                 false});  // Virtual instance bodies add no implicit reads (6.3).
    std::vector<Operand> ops;
    if (!construction) {
        ops.push_back(dynamic ? Operand::virtualSlot(slot) : Operand::subroutine(id));
        if (receiver) ops.push_back(receiver->op);
    }
    const bool callWaits = dynamic ? design_.virtualSlots[slot.index()].mayWait : waits;
    const auto abiReturn = dynamic ? design_.virtualSlots[slot.index()].result : rt;
    struct CopyBack {
        const ast::Expression* place;
        sir::FrameVarId fv;
        Type type;
    };
    std::vector<CopyBack> copies;
    /// Structures given back through frame variables: the actual, whose
    /// storage is found on return (SIR_SPEC.md 8), the frame variables and
    /// the formal's type.
    struct StructOut {
        const ast::Expression* place;
        Storage from;
        const ast::Type* type;
    };
    std::vector<StructOut> structOuts;
    /// Arrays given back through a frame array: the actual, found on
    /// return, and the frame variable.
    std::vector<std::pair<const ast::Expression*, sir::FrameVarId>> arrayOuts;
    /// Member containers given back through frame variables: the actual,
    /// found on return, the member, the frame variable and its type.
    struct MemberOut {
        const ast::Expression* place;
        std::uint32_t member;
        sir::FrameVarId fv;
        Type type;
    };
    std::vector<MemberOut> memberOuts;
    for (std::size_t i = 0; i < args.size(); ++i) {
        // A default is bound in the called method's scope (13.5.3).
        // An explicit actual, including one nested in a default, keeps its
        // enclosing receiver. The call target has already been evaluated.
        const auto* savedReceiver = b_.defaultReceiver;
        slang::ScopeGuard restoreReceiver([&] { b_.defaultReceiver = savedReceiver; });
        if (receiver && args[i] == formals[i]->getDefaultValue()) b_.defaultReceiver = &*receiver;
        const auto [first, count] = shape[i];
        const sir::Param& prm = params[first];
        const ast::Type& ft = formals[i]->getType();
        if (prm.dir == sir::Direction::Ref || prm.dir == sir::Direction::ConstRef) {
            refArguments(*outputPlace(args[i]), ft, prm.dir == sir::Direction::ConstRef, ops, sl);
            continue;
        }
        if (const auto record = recordContainer(ft)) {
            // A container of structures: one operand per member container
            // (SIR_SPEC.md 8): a copy of each, or a frame variable copied
            // back to each on return.
            const ast::Expression& actual = *outputPlace(args[i]);
            const std::optional<Storage> st = storageOf(actual, sl);
            if (!st && prm.dir == sir::Direction::Input) {
                // Any other value that can be assigned to the formal.
                std::vector<Type> rows;
                rows.reserve(count);
                for (std::uint32_t k = 0; k < count; ++k)
                    rows.push_back(params[first + k].type);
                const auto members = memberContainers(actual, *record, rows, sl);
                for (std::uint32_t k = 0; k < count; ++k)
                    ops.push_back(copyValue(members[k], rows[k], sl).op);
                continue;
            }
            if (!st) unsupported(sl, "a container of structures argument of this actual");
            for (std::uint32_t k = 0; k < count; ++k) {
                const sir::Param& member = params[first + k];
                const Storage leaf = leafAt(*st, k);
                if (prm.dir == sir::Direction::Input) {
                    ops.push_back(copyValue(loadStorage(leaf, sl), member.type, sl).op);
                    continue;
                }
                const auto fv = newFrameVar(member.type);
                if (prm.dir == sir::Direction::Inout)
                    emitVoid(
                        Op::Fstore,
                        {Operand::frame(fv), copyValue(loadStorage(leaf, sl), member.type, sl).op},
                        sl);
                ops.push_back(Operand::frame(fv));
                memberOuts.push_back({&actual, k, fv, member.type});
            }
            continue;
        }
        if (recordElement(ft).has_value()) {
            // One operand per leaf (SIR_SPEC.md 8): the values of an input,
            // frame variables for an output or inout, copied back after.
            Storage tmp = tempStorage(ft, sl);
            if (prm.dir != sir::Direction::Output) {
                Stores stores;
                assignAggregate(tmp, ft, *outputPlace(args[i]), stores, sl);
                flushStores(stores, false, sl);
            }
            for (std::uint32_t k = 0; k < count; ++k) {
                const Storage leaf = leafAt(tmp, k);
                if (prm.dir == sir::Direction::Input && frameVar(leaf.var).dims.empty())
                    ops.push_back(coerce(loadStorage(leaf, sl), params[first + k].type, sl).op);
                else
                    ops.push_back(Operand::frame(leaf.var));
            }
            if (prm.dir != sir::Direction::Input)
                structOuts.push_back({outputPlace(args[i]), tmp, &ft});
            continue;
        }
        const sir::Subroutine& callee = signature();
        const std::vector<sir::ArrayDim> dims = prm.frameVar != sir::kNone
                                                    ? callee.frame[prm.frameVar.index()].dims
                                                    : design_.slot(prm.slot).dims;
        if (!dims.empty()) {
            const auto declared = prm.frameVar != sir::kNone
                                      ? callee.frame[prm.frameVar.index()].declType
                                      : design_.slot(prm.slot).declType;
            const ast::Expression& actual = *outputPlace(args[i]);
            const auto handedOver = [&] {
                if (sir::isContainer(prm.type) || heldElsewhere(actual)) return false;
                const auto a = arrayTarget(actual);
                return a && (a->home == Place::Home::Slot ||
                             (a->home == Place::Home::Frame && a->indices.empty()));
            };
            if (prm.dir != sir::Direction::Input && !handedOver()) {
                // A slice, or an array an index chosen at run time leads to:
                // a frame array, read from the actual at the call for an
                // inout and copied back on return (SIR_SPEC.md 8;
                // VALUE_SEMANTICS.md 3.13).
                const auto fv = static_cast<sir::FrameVarId>(frameVars().size());
                frameVars().push_back({"", prm.type, declared, dims, {}});
                Storage local;
                local.frame = true;
                local.var = fv;
                if (prm.dir == sir::Direction::Inout) {
                    Stores stores;
                    assignAggregate(local, *actual.type, actual, stores, sl);
                    flushStores(stores, false, sl);
                }
                ops.push_back(Operand::frame(fv));
                arrayOuts.emplace_back(&actual, fv);
                continue;
            }
            ops.push_back(arrayArgument(actual, prm, dims, declared, sl));
            continue;
        }
        if (prm.dir == sir::Direction::Input) {
            ops.push_back(copyValue(lowerExpr(*args[i]), prm.type, sl).op);
            continue;
        }
        if (sir::isContainer(prm.type)) {
            const auto fv = newFrameVar(prm.type);
            const auto* actual = outputPlace(args[i]);
            if (prm.dir == sir::Direction::Inout)
                emitVoid(Op::Fstore,
                         {Operand::frame(fv), copyValue(lowerExpr(*actual), prm.type, sl).op}, sl);
            ops.push_back(Operand::frame(fv));
            copies.push_back({actual, fv, prm.type});
            continue;
        }
        // An output or inout: a whole variable of the formal's type is
        // passed as it is; anything else through a frame variable.
        const ast::Expression& place = *outputPlace(args[i]);
        if (place.kind == ast::ExpressionKind::NamedValue) {
            const ast::Symbol& v = place.as<ast::NamedValueExpression>().symbol;
            if (const std::optional<sir::FrameVarId> f = findFrameVar(v)) {
                if (frameVar(*f).type == prm.type) {
                    ops.push_back(Operand::frame(*f));
                    continue;
                }
            } else if (isVariable(v) && inSlot(v)) {
                const sir::SlotId s = slotOf(v.as<ast::VariableSymbol>(), sl);
                if (design_.slot(s).dims.empty() && design_.slot(s).type == prm.type) {
                    ops.push_back(Operand::slot(s));
                    noteWrite({s, 0, 0, 0, 0});
                    continue;
                }
            }
        }
        const sir::FrameVarId fv = newFrameVar(prm.type);
        if (prm.dir == sir::Direction::Inout) {
            const Val cur = coerce(lowerExpr(place), prm.type, sl);
            emitVoid(Op::Fstore, {Operand::frame(fv), cur.op}, sl);
        }
        ops.push_back(Operand::frame(fv));
        copies.push_back({&place, fv, prm.type});
    }
    if (shape.size() > args.size()) {
        // $return: the frame variables that receive the value.
        if (retTo == nullptr || !retTo->frame) unsupported(sl, "call of this function here");
        const auto [first, count] = shape[args.size()];
        (void)first;
        for (std::uint32_t k = 0; k < count; ++k)
            ops.push_back(Operand::frame(leafAt(*retTo, k).var));
    }
    Val result{Operand::temp(sir::TempId{0}), sir::voidType()};
    placeStatement(&call, Mark::Call);
    if (construction) {
        if (baseConstruction)
            emitVoid(Op::ObjectBaseInit, std::move(ops), sl);
        else
            result = emit(Op::ObjectNew, sir::classType(*construction), std::move(ops), sl);
    } else if (callWaits) {
        if (b_.isSub) design_.subroutine(b_.sub).mayWait = true;
        // call.task ends the block; the caller goes on in a new one.
        const sir::BlockId cont = newBlock();
        ops.push_back(Operand::block(cont));
        terminate(method ? (dynamic ? Op::ObjectCallTask : Op::ObjectCallTaskDirect) : Op::CallTask,
                  std::move(ops), sl);
        setBlock(cont);
    } else if (rt.kind == sir::TypeKind::Void) {
        emitVoid(method ? (dynamic ? Op::ObjectCall : Op::ObjectCallDirect) : Op::Call,
                 std::move(ops), sl);
    } else {
        result = emit(method ? (dynamic ? Op::ObjectCall : Op::ObjectCallDirect) : Op::Call,
                      abiReturn, std::move(ops), sl);
        if (dynamic && sir::isClass(rt) && rt != abiReturn)
            result = emit(Op::ObjectCast, rt, {result.op}, sl);
    }
    for (const CopyBack& c : copies) {
        const Val v = emit(Op::Fload, c.type, {Operand::frame(c.fv)}, sl);
        lowerStore(*c.place,
                   sir::isContainer(v.type) ? v : coerce(v, typeOf(*c.place->type, sl), sl), false,
                   sl);
    }
    for (const MemberOut& o : memberOuts) {
        // The target is found when the copy back runs (SIR_SPEC.md 8).
        const std::optional<Storage> st = storageOf(*o.place, sl);
        if (!st) unsupported(sl, "a container of structures argument of this actual");
        storePlace(storagePlace(leafAt(*st, o.member)),
                   emit(Op::Fload, o.type, {Operand::frame(o.fv)}, sl), false, sl);
    }
    for (const StructOut& o : structOuts) {
        // Like a blocking assignment on return, the target's indices found
        // now (SIR_SPEC.md 8; 4.9.7).
        storeTarget(*o.place, o.from, *o.type, sl);
    }
    for (const auto& [place, fv] : arrayOuts) {
        Storage from;
        from.frame = true;
        from.var = fv;
        storeTarget(*place, from, *place->type, sl);
    }
    return result;
}

}  // namespace kirimasim::front
