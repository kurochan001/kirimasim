// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Approved class contract 1/3/5: canonical descriptors and ordinary lowering.
#include "extern_methods.h"
#include "lowerer.h"

#include "kirimasim/sir/classes.h"

#include <algorithm>
#include <type_traits>

#include "slang/ast/ASTVisitor.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "virtual_methods.h"

namespace kirimasim::front {
namespace {
using sir::Op;
using sir::Operand;
struct ClassPresence : ast::ASTVisitor<ClassPresence, ast::VisitFlags::Symbols> {
    bool found = false;
    void handle(const ast::ClassType& type) { found = found || type.getSyntax() != nullptr; }
    void handle(const ast::GenericClassDefSymbol& type) {
        found = found || type.getSyntax() != nullptr;
    }
};
const ast::ClassType* declaringClass(const ast::Symbol& symbol) {
    const auto* parent = symbol.getParentScope();
    return parent && parent->asSymbol().kind == ast::SymbolKind::ClassType
               ? &parent->asSymbol().as<ast::ClassType>()
               : nullptr;
}
/// Whether a method can override another one: it is not static (8.10) and has
/// the result and the arguments of the other (8.20). slang checks this, except
/// behind a member that hides the method (overriddenMethod).
bool canOverride(const ast::SubroutineSymbol& method, const ast::SubroutineSymbol& overridden) {
    const auto& result = method.getReturnType();
    const auto& wanted = overridden.getReturnType();
    if (method.flags.has(ast::MethodFlags::Static) ||
        method.subroutineKind != overridden.subroutineKind ||
        !(result.isMatching(wanted) || (wanted.isClass() && wanted.isAssignmentCompatible(result))))
        return false;
    return std::ranges::equal(method.getArguments(), overridden.getArguments(),
                              [](const auto* a, const auto* b) {
                                  return a->name == b->name && a->direction == b->direction &&
                                         a->getType().isMatching(b->getType());
                              });
}
}  // namespace

bool isProcessClass(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    return t.isClass() && t.as<ast::ClassType>().getSyntax() == nullptr &&
           t.toString() == "std::process";
}

bool isProcessSuspend(const ast::SubroutineSymbol& sub) {
    const auto& scope = sub.getParentScope()->asSymbol();
    return sub.name == "suspend" && scope.kind == ast::SymbolKind::ClassType &&
           isProcessClass(scope.as<ast::ClassType>());
}
bool isSemaphoreClass(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    return t.isClass() && t.as<ast::ClassType>().getSyntax() == nullptr &&
           t.toString() == "std::semaphore";
}
namespace {
/// What T of std::mailbox #(T) is, also when it is untyped (15.4.9).
const ast::Type* mailboxParameter(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    if (!t.isClass() || t.as<ast::ClassType>().getSyntax() != nullptr ||
        !t.toString().starts_with("std::mailbox#("))
        return nullptr;
    const auto* parameter = t.as<ast::ClassType>().find("T");
    if (parameter == nullptr || parameter->kind != ast::SymbolKind::TypeParameter) return nullptr;
    return &parameter->as<ast::TypeParameterSymbol>().targetType.getType();
}
}  // namespace
const ast::Type* mailboxElement(const ast::Type& type) {
    const auto* element = mailboxParameter(type);
    return element == nullptr || element->isUntypedType() ? nullptr : element;
}
bool isUntypedMailbox(const ast::Type& type) {
    const auto* element = mailboxParameter(type);
    return element != nullptr && element->isUntypedType();
}
const ast::Type* weakTarget(const ast::Type& type) {
    const auto& t = type.getCanonicalType();
    if (!t.isClass() || t.as<ast::ClassType>().getSyntax() != nullptr ||
        !t.toString().starts_with("std::weak_reference#("))
        return nullptr;
    const auto* parameter = t.as<ast::ClassType>().find("T");
    if (parameter == nullptr || parameter->kind != ast::SymbolKind::TypeParameter) return nullptr;
    const auto& target = parameter->as<ast::TypeParameterSymbol>().targetType.getType();
    return target.isClass() ? &target : nullptr;
}
bool isRuntimeClass(const ast::Type& type) {
    return isProcessClass(type) || isSemaphoreClass(type) || mailboxParameter(type) != nullptr ||
           weakTarget(type) != nullptr;
}

std::vector<sir::ClassField> Lowerer::messageFields(const ast::Type& element,
                                                    slang::SourceLocation sl) {
    std::vector<Leaf> leaves;
    structLeaves(element, "", leaves);
    std::vector<sir::ClassField> fields;
    for (const Leaf& leaf : leaves) {
        auto dims = leaf.dims;
        arrayElement(*leaf.type, dims);
        if (!dims.empty()) unsupported(sl, "mailbox of messages with fixed-size arrays");
        const auto queue = wrapLevels({{ContainerLevel::Kind::Queue, nullptr, 0}}, leaf, sl);
        fields.push_back({"messages" + leaf.path, queue, {}, sir::kNone, false, false});
    }
    return fields;
}

std::size_t Lowerer::messageKind(sir::ClassId mailbox, const ast::Type& type,
                                 slang::SourceLocation sl) {
    for (std::size_t k = 0; k < messageKinds_.size(); ++k)
        if (messageKinds_[k].type->isEquivalent(type)) return k;
    // A message is singular (15.4.3), so that one field holds it.
    auto fields = messageFields(type, sl);
    if (fields.size() != 1) unsupported(sl, "message of this type");
    const auto kind = messageKinds_.size();
    fields[0].name += "." + std::to_string(kind);
    auto& all = design_.classes[mailbox.index()].fields;
    messageKinds_.push_back({&type, static_cast<std::uint32_t>(all.size())});
    all.push_back(std::move(fields[0]));
    return kind;
}

sir::ClassId Lowerer::classOf(const ast::Type& type, slang::SourceLocation use) {
    const auto& canonical = type.getCanonicalType().as<ast::ClassType>();
    if (auto it = classIds_.find(&canonical); it != classIds_.end()) {
        // A mailbox that cannot hold its messages is reported at each use.
        const auto* element = use.valid() ? mailboxElement(canonical) : nullptr;
        if (element && design_.classes[it->second.index()].fields.empty())
            messageFields(*element, use);
        return it->second;
    }
    checkStack(canonical.location);
    if (!canonical.getSyntax() && !isRuntimeClass(canonical))
        unsupported(canonical.location, "type '" + canonical.toString() + "'");
    if (isRuntimeClass(canonical) && !runtimeClassUse_.valid() && use.valid() &&
        !sm_.getFileName(use).empty())
        runtimeClassUse_ = use;
    const sir::ClassId id{static_cast<std::uint32_t>(classTypes_.size())};
    classIds_.emplace(&canonical, id);
    classTypes_.push_back(&canonical);
    design_.classes.emplace_back();
    design_.classes[id.index()].name = canonical.toString();
    // slang keeps users from constructing a process; its objects come from the
    // runtime, which an abstract descriptor would refuse (SIR_SPEC.md 7.7).
    design_.classes[id.index()].abstract = canonical.isAbstract && !isRuntimeClass(canonical);
    design_.classes[id.index()].interfaceClass = canonical.isInterface;
    design_.classes[id.index()].final = canonical.isFinal;
    if (const auto* target = weakTarget(canonical)) {
        const auto referent = classOf(*target);
        design_.classes[id.index()].weakTarget = referent;
    }
    if (const auto* base = canonical.getBaseClass()) {
        if (weakTarget(*base))
            unsupported(canonical.location, "a class derived from std::weak_reference");
        // A built-in class has no place in the source but that of its use.
        const auto parent = classOf(*base, canonical.location);
        design_.classes[id.index()].base = parent;
    }
    for (const auto* interface : canonical.getDeclaredInterfaces()) {
        const auto parent = classOf(*interface);
        design_.classes[id.index()].interfaces.push_back(parent);
    }
    for (const auto& member : canonical.members()) {
        if (member.kind != ast::SymbolKind::ClassProperty) continue;
        const auto& property = member.as<ast::ClassPropertySymbol>();
        if (property.lifetime == ast::VariableLifetime::Static) {
            if (property.randMode != ast::RandMode::None)
                noteRandomUnsupported(id, property.location, "static rand variable");
            continue;
        }
        // A covergroup that extends one of a base class takes its place in
        // the object: every reference to either name is to one instance
        // (19.4.1).
        if (const auto* extended = extendedCovergroup(property)) {
            if (const auto field = classFields_.find(extended); field != classFields_.end())
                classFields_.emplace(&property, sir::ClassFieldId{field->second});
            continue;
        }
        const bool random =
            property.randMode != ast::RandMode::None && randomProperty(property, id);
        try {
            std::vector<sir::ArrayDim> dims;
            const auto& element = arrayElement(property.getType(), dims);
            std::vector<ContainerLevel> levels;
            if (const auto record = recordContainer(property.getType(), &levels)) {
                // A container of structures: one member container per leaf
                // (SIR_SPEC.md 4.2), each a field of its own.
                std::vector<Leaf> leaves;
                structLeaves(record->type(), "", leaves);
                std::vector<sir::ClassField> fields;
                fields.reserve(leaves.size());
                for (const Leaf& l : leaves)
                    fields.push_back({std::string(property.name) + l.path,
                                      wrapLevels(levels, l, property.location),
                                      {},
                                      sir::kNone,
                                      property.flags.has(ast::VariableFlags::Const),
                                      property.getInitializer() != nullptr});
                const sir::ClassFieldId first{
                    id, static_cast<std::uint32_t>(design_.classes[id.index()].fields.size())};
                classFields_.emplace(&property, first);
                for (auto& field : fields)
                    design_.classes[id.index()].fields.push_back(std::move(field));
                continue;
            }
            if (recordElement(property.getType()).has_value()) {
                // One field per leaf, named <property>.<member>, as a structure
                // in slots or frame variables has one per leaf (SIR_SPEC.md 4.2).
                // A leaf has an initializer when the property has one, when
                // a member declaration gives the leaf its default (7.2.2),
                // or when it is an event; the construction sets it
                // (beginClassConstructor).
                std::vector<Leaf> leaves;
                structLeaves(property.getType(), "", leaves);
                std::vector<sir::ClassField> fields;
                for (const Leaf& l : leaves) {
                    std::vector<sir::ArrayDim> leafDims = l.dims;
                    const auto& leaf = arrayElement(*l.type, leafDims);
                    const auto declared = memoryDeclType(leaf, leafDims, property.location);
                    fields.push_back({std::string(property.name) + l.path,
                                      storageLeafType(leaf, leafDims, l.path, property.location),
                                      std::move(leafDims), declared,
                                      property.flags.has(ast::VariableFlags::Const),
                                      property.getInitializer() != nullptr || l.initialized ||
                                          leaf.getCanonicalType().isEvent(),
                                      random && l.random != ast::RandMode::None});
                }
                const sir::ClassFieldId first{
                    id, static_cast<std::uint32_t>(design_.classes[id.index()].fields.size())};
                classFields_.emplace(&property, first);  // The first leaf's field.
                for (auto& field : fields)
                    design_.classes[id.index()].fields.push_back(std::move(field));
                continue;
            }
            const auto value = storageLeafType(element, dims, {}, property.location);
            const auto declared = memoryDeclType(element, dims, property.location);
            // The constructor of a class that extends the covergroup may
            // construct it too (19.4.1).
            const auto* group = element.getCanonicalType().as_if<ast::CovergroupType>();
            const bool extended = group && coverageMayBeExtended(*group);
            const bool embedded = group && group->getParentScope()->asSymbol().isType();
            const auto index =
                static_cast<std::uint32_t>(design_.classes[id.index()].fields.size());
            classFields_.emplace(&property, sir::ClassFieldId{id, index});
            design_.classes[id.index()].fields.push_back(
                {std::string(property.name), value, std::move(dims), declared,
                 property.flags.has(ast::VariableFlags::Const) && !extended,
                 property.getInitializer() != nullptr || hasMemberDefaults(property.getType()) ||
                     value.kind == sir::TypeKind::Event,
                 random, embedded});
        } catch (const Unsupported&) {
            // Reported at the property (CLI.md 5). Each property recovers, as
            // procedures and variables do, so one run lists every one reached.
            continue;
        }
    }
    declareRandomization(canonical, id);
    declareBlockEvents(canonical, id);
    // The process class may be met only after class discovery, which a
    // design without classes of its own skips: its wrapper is made now.
    if (const auto* element = mailboxElement(canonical)) {
        // The types first: lowering one may add classes, and so move the
        // descriptors that a reference taken before would point into.
        auto fields = messageFields(*element, use.valid() ? use : canonical.location);
        design_.classes[id.index()].fields = std::move(fields);
    }
    // An untyped one keeps the number of the type of each message in turn;
    // messageKind adds the fields of a type when a method first names it.
    if (isUntypedMailbox(canonical)) {
        const auto kinds = containerRow(true, sir::s2(32), 0, {}, sir::kNone, canonical.location);
        design_.classes[id.index()].fields.push_back(
            {"kinds", kinds, {}, sir::kNone, false, false});
    }
    if (isRuntimeClass(canonical)) implicitConstructor(id);
    return id;
}

void Lowerer::discoverClasses(const ast::RootSymbol& root) {
    ClassPresence presence;
    root.visit(presence);
    if (!presence.found) return;
    std::set<const ast::SubroutineSymbol*> scanned, requested;

    // Each discovered type is a unit of recovery (CLI.md 5): an unsupported
    // one is reported and discovery goes on. A built-in class has no place
    // in the source, so it is reported where the design uses it, as typeOf
    // does; a use inside slang's own std package has no file and is left to
    // the design's uses.
    const auto discoverType = [&](const ast::Type& type, slang::SourceLocation sl,
                                  auto& self) -> void {
        const auto& t = type.getCanonicalType();
        if (t.isClass()) {
            try {
                if (!t.as<ast::ClassType>().getSyntax() && !isRuntimeClass(t)) {
                    if (!sl.valid() || sm_.getFileName(sl).empty()) return;
                    unsupported(sl, "type '" + t.toString() + "'");
                }
                classOf(t, sl);
            } catch (const Unsupported&) {
                return;  // Reported where it was found; discovery goes on.
            }
            return;
        }
        if (t.isUnpackedArray()) self(t.getArrayElementType()->getCanonicalType(), sl, self);
        if (const auto record = recordOf(t))
            for (const auto* field : record->fields())
                self(field->getType(), sl, self);
    };
    VisitRandSequenceBlocks visitCode;
    auto visitor = ast::makeVisitor([&](auto& v, const auto& node) {
        using T = std::remove_cvref_t<decltype(node)>;
        if constexpr (std::is_same_v<T, ast::RandSequenceStatement>)
            visitCode(v, node);
        else if constexpr (std::is_same_v<T, ast::ClassType>)
            return;
        else {
            // A generate block that is not instantiated is not part of the
            // design (27.5): its classes and variables are not looked at, as
            // declareScope and lowerScope do not look at them.
            if constexpr (std::is_same_v<T, ast::GenerateBlockSymbol>)
                if (node.isUninstantiated) return;
            if constexpr (std::is_base_of_v<ast::Expression, T>) {
                checkStack(node.sourceRange.start());
                discoverType(*node.type, node.sourceRange.start(), discoverType);
            }
            if constexpr (std::is_same_v<T, ast::SubroutineSymbol>) {
                if (!requested.contains(&node)) {
                    auto staticStorage = ast::makeVisitor(
                        [&](auto&, const ast::VariableSymbol& variable) {
                            if (variable.lifetime == ast::VariableLifetime::Static)
                                variable.visit(v);
                        },
                        [&](auto&, const ast::Expression&) {});
                    node.getBody().visit(staticStorage);
                    return;
                }
                if (!scanned.insert(&node).second) return;
                discoverType(node.getReturnType(), node.location, discoverType);
            } else if constexpr (std::is_base_of_v<ast::VariableSymbol, T>)
                discoverType(node.getType(), node.location, discoverType);

            v.visitDefault(node);
            if constexpr (std::is_same_v<T, ast::CallExpression>) {
                if (!node.isSystemCall()) {
                    const auto* callee = std::get<0>(node.subroutine);
                    // A static method can be the only use of a built-in class.
                    if (const auto* owner = declaringClass(*callee);
                        owner && isRuntimeClass(*owner))
                        discoverType(*owner, node.sourceRange.start(), discoverType);
                    for (const auto* body : definitionsOf(*callee)) {
                        requested.insert(body);
                        body->visit(v);
                    }
                } else {
                    discoverNamedVariables(node);
                }
            }
        }
    });
    try {
        root.visit(visitor);
        for (std::size_t i = 0; i < classTypes_.size(); ++i) {
            const auto* type = classTypes_[i];
            if (const auto* base = type->getBaseConstructorCall()) base->visit(visitor);
            for (const auto& member : type->members()) {
                if (const auto* method = methodSymbol(member)) {
                    if (method->flags.has(ast::MethodFlags::BuiltIn)) continue;
                    if (isVirtualMethod(*method) ||
                        method->flags.has(ast::MethodFlags::Constructor))
                        requested.insert(method);
                    if (requested.contains(method)) method->visit(visitor);
                    try {
                        if (isVirtualMethod(*method)) virtualSlotOf(*method);
                    } catch (const Unsupported&) {
                        continue;  // Reported at the method; discovery goes on.
                    }
                } else if (member.kind == ast::SymbolKind::ClassProperty) {
                    if (const auto* init = member.as<ast::ClassPropertySymbol>().getInitializer())
                        init->visit(visitor);
                }
            }
        }
    } catch (const Unsupported&) {
        return;
    }
}

sir::VirtualSlotId Lowerer::virtualSlotOf(const ast::SubroutineSymbol& method) {
    const auto* root = &method;
    while (const auto* above = overriddenMethod(*root)) {
        if (root->getOverride() == nullptr && !canOverride(*root, *above))
            unsupported(root->location, "virtual method that differs from the virtual method '" +
                                            std::string(above->name) +
                                            "' of a class above it, which another member hides");
        root = above;
    }
    if (auto it = virtualSlots_.find(root); it != virtualSlots_.end()) return it->second;
    const auto* owner = declaringClass(*root);
    if (!owner) unsupported(method.location, "virtual method outside a class");
    const auto declaring = classOf(*owner);
    sir::VirtualSlot slot;
    slot.name = std::string(root->name);
    slot.declaring = declaring;
    slot.kind = root->subroutineKind == ast::SubroutineKind::Task ? sir::SubroutineKind::Task
                                                                  : sir::SubroutineKind::Function;
    const auto& ret = root->getReturnType();
    // An unpacked array or structure, or a container of structures, is
    // returned in hidden $return output arguments (SIR_SPEC.md 8), which the
    // slot lists after the others.
    const bool aggregateRet = returnsInArguments(ret);
    slot.result = ret.isVoid() || aggregateRet ? sir::voidType() : typeOf(ret, root->location);
    slot.mayWait = slot.kind == sir::SubroutineKind::Task;
    for (const auto* argument : root->getArguments()) {
        sir::ClassParameter parameter;
        switch (argument->direction) {
            case ast::ArgumentDirection::In: parameter.dir = sir::Direction::Input; break;
            case ast::ArgumentDirection::Out: parameter.dir = sir::Direction::Output; break;
            case ast::ArgumentDirection::InOut: parameter.dir = sir::Direction::Inout; break;
            case ast::ArgumentDirection::Ref:
                parameter.dir = argument->flags.has(ast::VariableFlags::Const)
                                    ? sir::Direction::ConstRef
                                    : sir::Direction::Ref;
                break;
        }
        parameter.refStatic = argument->flags.has(ast::VariableFlags::RefStatic);
        std::vector<sir::ArrayDim> outer;
        std::vector<ContainerLevel> levels;
        if (const auto record = recordContainer(argument->getType(), &levels)) {
            // One parameter per member container, as the method's own are
            // (SIR_SPEC.md 8).
            std::vector<Leaf> leaves;
            structLeaves(record->type(), "", leaves);
            for (const Leaf& l : leaves) {
                sir::ClassParameter leaf = parameter;
                leaf.type = wrapLevels(levels, l, argument->location);
                slot.parameters.push_back(std::move(leaf));
            }
            continue;
        }
        if (recordOf(arrayElement(argument->getType(), outer)).has_value()) {
            // One parameter per leaf, as the method's own parameters are
            // (SIR_SPEC.md 8), so that overrides compare leaf by leaf.
            std::vector<Leaf> leaves;
            structLeaves(argument->getType(), "", leaves);
            for (const Leaf& l : leaves) {
                sir::ClassParameter leaf = parameter;
                leaf.dims = l.dims;
                const auto& element = arrayElement(*l.type, leaf.dims);
                leaf.type = typeOf(element, argument->location);
                leaf.declType = memoryDeclType(element, leaf.dims, argument->location);
                slot.parameters.push_back(std::move(leaf));
            }
            continue;
        }
        const auto& element = arrayElement(argument->getType(), parameter.dims);
        parameter.type = typeOf(element, argument->location);
        parameter.declType = memoryDeclType(element, parameter.dims, argument->location);
        slot.parameters.push_back(std::move(parameter));
    }
    if (std::vector<ContainerLevel> levels; const auto record = recordContainer(ret, &levels)) {
        std::vector<Leaf> leaves;
        structLeaves(record->type(), "", leaves);
        for (const Leaf& l : leaves) {
            sir::ClassParameter leaf;
            leaf.dir = sir::Direction::Output;
            leaf.type = wrapLevels(levels, l, root->location);
            slot.parameters.push_back(std::move(leaf));
        }
    } else if (aggregateRet) {
        std::vector<Leaf> leaves;
        if (recordElement(ret).has_value())
            structLeaves(ret, "", leaves);
        else
            leaves.push_back({"", &ret, {}});
        for (const Leaf& l : leaves) {
            sir::ClassParameter leaf;
            leaf.dir = sir::Direction::Output;
            leaf.dims = l.dims;
            const auto& element = arrayElement(*l.type, leaf.dims);
            leaf.type = typeOf(element, root->location);
            leaf.declType = memoryDeclType(element, leaf.dims, root->location);
            slot.parameters.push_back(std::move(leaf));
        }
    }
    const sir::VirtualSlotId id{static_cast<std::uint32_t>(design_.virtualSlots.size())};
    virtualSlots_.emplace(root, id);
    virtualMethods_.push_back(root);
    design_.virtualSlots.push_back(std::move(slot));
    return id;
}

void Lowerer::lowerClassMembers(std::size_t i) {
    const auto* type = classTypes_[i];
    design_.classes[i].scope = declaringInstance(*type).value_or(instance_);
    for (const auto& member : type->members()) {
        if (member.kind != ast::SymbolKind::ClassProperty) continue;
        const auto& property = member.as<ast::ClassPropertySymbol>();
        if (property.lifetime != ast::VariableLifetime::Static) continue;
        try {
            const auto slot = recordElement(property.getType()).has_value()
                                  ? structSlots(property, property.location)
                              : recordContainer(property.getType()).has_value()
                                  ? structContainerSlots(property, property.location)
                                  : slotOf(property, property.location);
            design_.classes[i].statics.push_back({std::string(property.name), slot});
        } catch (const Unsupported&) {
            continue;
        }
    }
    if (type->isInterface) return;
    try {
        // The process class's built-in constructor has no body: its
        // wrapper is the implicit one (SIR_SPEC.md 7.7).
        if (const auto* constructor = type->getConstructor();
            constructor && declaringClass(*constructor) == type && !isRuntimeClass(*type)) {
            const auto id = subroutineOf(*constructor, constructor->location);
            design_.classes[i].constructor = id;
        } else
            implicitConstructor(sir::ClassId{static_cast<std::uint32_t>(i)});
    } catch (const Unsupported&) {
        return;
    }
}

void Lowerer::lowerClasses(std::vector<std::size_t>& filled) {
    // Slots are global; a class implements each applicable declaration by
    // slang's compile-time member binding, including inherited bodies. A
    // body lowered here can name a class or a virtual method not seen
    // before, which adds a slot; every class's table covers every slot, so
    // the tables are filled until no class or slot is added.
    while (filled.size() != classTypes_.size() || std::ranges::any_of(filled, [&](std::size_t n) {
               return n != virtualMethods_.size();
           })) {
        // A virtual body can introduce a class as well as a slot. Its
        // constructor and statics must be prepared even if nobody calls new.
        for (std::size_t i = filled.size(); i < classTypes_.size(); ++i)
            lowerClassMembers(i);
        filled.resize(classTypes_.size());
        for (std::size_t c = 0; c < filled.size(); ++c) {
            const std::size_t to = virtualMethods_.size();
            fillVirtualTable(c, filled[c], to);
            filled[c] = to;
        }
    }
}

void Lowerer::fillVirtualTable(std::size_t c, std::size_t from, std::size_t to) {
    design_.classes[c].virtualMethods.resize(design_.virtualSlots.size(),
                                             sir::SubroutineId{sir::kNone});
    for (std::size_t v = from; v < to; ++v) {
        const auto* declaration = virtualMethods_[v];
        if (declaration == nullptr) {
            // A method front makes for randomization (SIR_SPEC.md 5.11):
            // every class of the chain under its root implements it, or every
            // one that implements the interface class (8.26.9).
            const auto [kind, root] = madeSlotKinds_.at(static_cast<std::uint32_t>(v));
            if (design_.classes[c].interfaceClass ||
                !classTypes_[root.index()]->isAssignmentCompatible(*classTypes_[c]))
                continue;
            const auto id = madeMethod(kind, sir::ClassId{static_cast<std::uint32_t>(c)});
            design_.classes[c].virtualMethods[v] = id;
            continue;
        }
        const auto* declaring = declaringClass(*declaration);
        if (!declaring || !declaring->isAssignmentCompatible(*classTypes_[c])) continue;
        const auto* method = implementingMethod(*classTypes_[c], declaration->name);
        try {
            if (!method || method->flags.has(ast::MethodFlags::Pure)) {
                // slang reports a class that leaves a pure method without a
                // body (8.21), unless another member of the class hides it.
                const auto* hiding = classTypes_[c]->find(declaration->name);
                if (!classTypes_[c]->isAbstract && !classTypes_[c]->isInterface && hiding &&
                    !methodSymbol(*hiding))
                    declarationError(hiding->location,
                                     "class '" + std::string(classTypes_[c]->name) +
                                         "' is not abstract and does not implement the pure "
                                         "virtual method '" +
                                         std::string(declaration->name) + "'");
                continue;
            }
            const auto id = subroutineOf(*method, method->location);
            design_.classes[c].virtualMethods[v] = id;
            design_.subroutine(id).mayWait = design_.virtualSlots[v].mayWait;
        } catch (const Unsupported&) {
            continue;
        }
    }
}

bool Lowerer::hasClassReceiver() const {
    if (b_.defaultReceiver != nullptr || b_.coverageReceiver) return true;
    if (b_.classReceiverSymbol != nullptr && findFrameVar(*b_.classReceiverSymbol)) return true;
    if (!b_.isSub) return false;
    const auto& body = design_.subroutine(b_.sub);
    return body.classOwner != sir::kNone && body.classRole != sir::ClassRole::StaticMethod;
}

Val Lowerer::classReceiver(slang::SourceLocation sl) {
    if (b_.defaultReceiver) return *b_.defaultReceiver;
    if (b_.coverageReceiver) {
        const auto self = emit(Op::Syscall, sir::u2(64), {Operand::str("$coverage.self")}, sl);
        return emit(Op::Syscall, b_.receiverType, {Operand::str("$coverage.owner"), self.op}, sl);
    }
    if (b_.classReceiverSymbol) {
        if (const auto found = findFrameVar(*b_.classReceiverSymbol))
            return emit(Op::Fload, frameVar(*found).type, {Operand::frame(*found)}, sl);
    }
    if (!hasClassReceiver()) unsupported(sl, "instance class property outside a method");
    const auto& parameter = design_.subroutine(b_.sub).params[0];
    return emit(Op::Fload, parameter.type, {Operand::frame(parameter.frameVar)}, sl);
}

slang::SourceLocation Lowerer::declaredAt(const ast::ClassType& type) const {
    // A built-in class has no place in the source; what front makes for it,
    // such as the wrapper that only the runtime's objects have (SIR_SPEC.md
    // 7.7), is placed where one is first used.
    return sm_.getFileName(type.location).empty() ? runtimeClassUse_ : type.location;
}

void Lowerer::implicitConstructor(sir::ClassId id) {
    if (design_.classes[id.index()].constructor != sir::kNone) return;
    const auto* type = classTypes_[id.index()];
    const auto at = declaredAt(*type);
    const auto savedInstance = instance_;
    instance_ = declaringInstance(*type).value_or(instance_);
    const sir::SubroutineId method{static_cast<std::uint32_t>(design_.subroutines.size())};
    sir::Subroutine constructor;
    constructor.name = type->getHierarchicalPath() + ".new";
    constructor.instance = instance_;
    constructor.automatic = true;
    constructor.classOwner = id;
    constructor.classRole = sir::ClassRole::Constructor;
    constructor.loc = loc(at);
    constructor.params = {
        {"this", sir::Direction::Input, sir::classType(id), sir::kNone, sir::FrameVarId{0}}};
    constructor.frame = {{"this", sir::classType(id)}};
    constructor.blocks.resize(1);
    design_.subroutines.push_back(std::move(constructor));
    design_.classes[id.index()].constructor = method;
    Body saved = std::move(b_);
    const auto* eval = evalSymbol_;
    b_ = {};
    b_.isSub = true;
    b_.sub = method;
    b_.scale = timeScaleOf(*type);
    evalSymbol_ = type;
    try {
        beginClassConstructor(*type, at);
        lowerReturn(nullptr, at);
        finishLexical();
    } catch (...) {
        b_ = std::move(saved);
        evalSymbol_ = eval;
        instance_ = savedInstance;
        throw;
    }
    b_ = std::move(saved);
    evalSymbol_ = eval;
    instance_ = savedInstance;
}

void Lowerer::lowerBaseConstruction(const ast::ClassType& type, const ast::Type& base,
                                    slang::SourceLocation sl) {
    const auto parent = classOf(base);
    const ast::Expression* written = type.getBaseConstructorCall();
    if (written != nullptr && written->kind == ast::ExpressionKind::NewClass)
        written = written->as<ast::NewClassExpression>().constructorCall();
    if (written != nullptr) {
        lowerCallTo(written->as<ast::CallExpression>(), nullptr, parent, true);
        return;
    }
    // No arguments are written: the call is implied (8.7, 8.17). It is
    // super.new(default) when this constructor has the default keyword, which
    // passes on the arguments that keyword expanded to, and otherwise
    // super.new(), where each argument takes its default value (13.5.3).
    const auto* constructor = base.getCanonicalType().as<ast::ClassType>().getConstructor();
    if (constructor == nullptr || constructor->getArguments().empty()) {
        emitVoid(Op::ObjectBaseInit, {}, sl);
        return;
    }
    const auto* own = type.getConstructor();
    const bool forwarded = own != nullptr && own->flags.has(ast::MethodFlags::DefaultedSuperArg);
    const slang::SourceRange range{sl, sl};
    std::deque<ast::NamedValueExpression> names;
    std::vector<const ast::Expression*> arguments;
    for (const ast::FormalArgumentSymbol* formal : constructor->getArguments()) {
        if (!forwarded) {
            arguments.push_back(formal->getDefaultValue());
            continue;
        }
        const auto expanded =
            std::ranges::find(own->getArguments(), formal->name, &ast::FormalArgumentSymbol::name);
        if (expanded == own->getArguments().end())
            unsupported(sl, "default of this base constructor");
        arguments.push_back(&names.emplace_back(**expanded, range));
    }
    const ast::CallExpression call(constructor, constructor->getReturnType(), nullptr, arguments,
                                   ast::LookupLocation::max, range);
    lowerCallTo(call, nullptr, parent, true);
}

void Lowerer::beginClassConstructor(const ast::ClassType& type, slang::SourceLocation sl) {
    if (type.thisVar) {
        b_.frameVars[type.thisVar] = sir::FrameVarId{0};
        if (!b_.subSymbol) {
            b_.classReceiverSymbol = type.thisVar;
            ownFrame(*type.thisVar, sir::FrameVarId{0});
        }
    }
    if (const auto* base = type.getBaseClass()) lowerBaseConstruction(type, *base, sl);
    b_.classBaseEmitted = true;
    emitVoid(Op::ObjectStageBegin, {}, sl);
    const auto owner = classOf(type);
    for (const auto& member : type.members()) {
        if (member.kind != ast::SymbolKind::ClassProperty) continue;
        const auto& field = member.as<ast::ClassPropertySymbol>();
        if (field.lifetime == ast::VariableLifetime::Static) continue;
        const ast::Expression* init = field.getInitializer();
        const bool structure = recordElement(field.getType()).has_value();
        // An event without an initializer gets an event of its own when the
        // object is made (15.5, 6.8): a property, each element of an array
        // and each member of a structure.
        const auto newEvents = [&](sir::ClassFieldId id) {
            const sir::Type event{sir::TypeKind::Event, 0};
            std::vector<Operand> operands{Operand::classField(id)};
            auto n = sir::elementCount(design_.classes[owner.index()].fields[id.index]);
            for (; n != 0; --n)
                operands.push_back(emit(Op::EventNew, event, {}, field.location).op);
            emitVoid(Op::ObjectInit, std::move(operands), field.location);
        };
        const bool defaults = hasMemberDefaults(field.getType());
        if (init == nullptr && !defaults && !(structure && hasEventLeaves(field.getType()))) {
            std::vector<sir::ArrayDim> dims;
            if (const auto found = classFields_.find(&field);
                found != classFields_.end() && arrayElement(field.getType(), dims).isEvent())
                newEvents(found->second);
            continue;
        }
        const auto id = classFields_.at(&field);
        if (const auto record = recordContainer(field.getType())) {
            const auto values = memberContainers(
                *init, *record, containerRows(field.getType(), field.location), field.location);
            for (std::uint32_t k = 0; k < values.size(); ++k)
                emitVoid(Op::ObjectInit,
                         {Operand::classField({id.declaring, id.index + k}), values[k].op},
                         field.location);
            continue;
        }
        if (structure || (init == nullptr && defaults)) {
            // A structure's leaves, each initialized as a field of its own:
            // from the property's initializer, or else from its members'
            // defaults (7.2.2), which memberDefaults gives as it gives those
            // of a structure in slots or frame variables. The leaves that
            // classOf marked as having an initializer are exactly the ones
            // set; the others keep their type's default (Table 7-1).
            const auto storage = tempStorage(field.getType(), field.location);
            Stores stores;
            if (init != nullptr)
                assignAggregate(storage, field.getType(), *init, stores, field.location);
            else
                memberDefaults(storage, field.getType(), stores, field.location);
            flushStores(stores, false, field.location);
            std::vector<Leaf> leaves;
            structLeaves(field.getType(), "", leaves);
            for (std::uint32_t k = 0; k < leaves.size(); ++k) {
                const sir::ClassFieldId leaf{id.declaring, id.index + k};
                const auto metadata = design_.classes[owner.index()].fields[leaf.index];
                if (!metadata.hasInitializer) continue;
                if (init == nullptr && !leaves[k].initialized) {
                    newEvents(leaf);
                    continue;
                }
                std::vector<Place> places;
                if (metadata.dims.empty())
                    places.push_back(storagePlace(leafAt(storage, k)));
                else
                    arrayPlaces(storageBase(leafAt(storage, k)), {}, places);
                std::vector<Operand> operands{Operand::classField(leaf)};
                for (const Place& place : places)
                    operands.push_back(
                        coerce(loadPlace(place, field.location), metadata.type, field.location).op);
                emitVoid(Op::ObjectInit, std::move(operands), field.location);
            }
            continue;
        }
        std::vector<Operand> operands{Operand::classField(id)};
        const auto& metadata = design_.classes[owner.index()].fields[id.index];
        if (!metadata.dims.empty()) {
            const auto storage = tempStorage(field.getType(), field.location);
            Stores stores;
            assignAggregate(storage, field.getType(), *field.getInitializer(), stores,
                            field.location);
            flushStores(stores, false, field.location);
            std::vector<Place> places;
            storagePlaces(storage, field.getType(), places, field.location);
            for (const auto& place : places)
                operands.push_back(loadPlace(place, field.location).op);
        } else
            operands.push_back(
                coerce(lowerExpr(*field.getInitializer()), metadata.type, field.location).op);
        emitVoid(Op::ObjectInit, std::move(operands), field.location);
    }
    initializeModes(owner, sl);
    initializeBlockEvents(type, sl);
    emitVoid(Op::ObjectStageBody, {}, sl);
}

Val Lowerer::lowerClassNew(const ast::NewClassExpression& expression) {
    const auto sl = expression.sourceRange.start();
    if (expression.isSuperClass) {
        if (!b_.classBaseEmitted)
            unsupported(sl, "base construction outside a constructor prologue");
        return {Operand::temp(sir::TempId{0}), sir::voidType()};
    }
    const auto id = classOf(*expression.type);
    if (const auto* call = expression.constructorCall())
        return lowerCallTo(call->as<ast::CallExpression>(), nullptr, id);
    implicitConstructor(id);
    return emit(Op::ObjectNew, sir::classType(id), {}, sl);
}

Val Lowerer::lowerClassReference(const ast::Expression& expression) {
    const auto saved = b_.classReferenceDepth;
    ++b_.classReferenceDepth;
    try {
        auto value = lowerExpr(expression);
        b_.classReferenceDepth = saved;
        return value;
    } catch (...) {
        b_.classReferenceDepth = saved;
        throw;
    }
}

namespace {

/// What an expression names when it is a property, through the elements of
/// the property's unpacked arrays; property stays null otherwise.
struct PropertyAccess {
    const ast::ClassPropertySymbol* property = nullptr;
    const ast::Expression* object = nullptr;
    std::vector<const ast::Expression*> indices;
};

PropertyAccess propertyAccess(const ast::Expression& expression) {
    PropertyAccess access;
    const ast::Expression* root = &expression;
    while (root->kind == ast::ExpressionKind::ElementSelect &&
           root->as<ast::ElementSelectExpression>()
               .value()
               .type->getCanonicalType()
               .isUnpackedArray()) {
        access.indices.push_back(&root->as<ast::ElementSelectExpression>().selector());
        root = &root->as<ast::ElementSelectExpression>().value();
    }
    if (root->kind == ast::ExpressionKind::MemberAccess) {
        const auto& member = root->as<ast::MemberAccessExpression>();
        if (member.member.kind == ast::SymbolKind::ClassProperty) {
            access.property = &member.member.as<ast::ClassPropertySymbol>();
            access.object = &member.value();
        }
    } else if (const auto* symbol = namedSymbol(*root);
               symbol && symbol->kind == ast::SymbolKind::ClassProperty)
        access.property = &symbol->as<ast::ClassPropertySymbol>();
    return access;
}

}  // namespace

bool Lowerer::isObjectProperty(const ast::Expression& e) {
    const auto* property = propertyAccess(e).property;
    return property != nullptr && property->lifetime != ast::VariableLifetime::Static;
}

std::optional<Lowerer::Place> Lowerer::classPlace(const ast::Expression& expression,
                                                  slang::SourceLocation sl) {
    const auto [property, object, indices] = propertyAccess(expression);
    if (!property) return {};
    if (property->lifetime == ast::VariableLifetime::Static) {
        if (!object || isAggregate(*expression.type)) return {};
        const auto storage = storageOf(expression, sl);
        if (!storage) return {};
        return storagePlace(*storage);
    }
    // A structure property is its leaves (storageOf), not one place.
    if (recordElement(property->getType()).has_value() ||
        recordContainer(property->getType()).has_value())
        return {};
    const auto id = classFields_.at(property);
    const auto& field = design_.classes[id.declaring.index()].fields[id.index];
    // A select into the container a property holds is an element of that
    // container, whose receiver is the property (containerReference). The
    // object is not evaluated here then, as that receiver evaluates it.
    if (indices.size() > field.dims.size() && sir::isContainer(field.type)) return {};
    if (indices.size() != field.dims.size()) unsupported(sl, "whole class array property");
    Place place;
    place.home = Place::Home::Object;
    place.kind = Place::Kind::Element;
    place.container = sir::classType(id.declaring);
    place.leaf = id.index;
    place.receiver = object ? lowerClassReference(*object) : classReceiver(sl);
    place.frame = !object && !b_.defaultReceiver ? sir::FrameVarId{0} : sir::FrameVarId{sir::kNone};
    if (object && b_.isSub && !b_.defaultReceiver) {
        const auto* symbol = namedSymbol(*object);
        if (symbol && findFrameVar(*symbol) == sir::FrameVarId{0}) place.frame = sir::FrameVarId{0};
    }
    const ast::Type* type = &property->getType();
    for (auto it = indices.rbegin(); it != indices.rend(); ++it)
        addIndex(place, lowerClassReference(**it), type);
    place.type = design_.classes[id.declaring.index()].fields[id.index].type;
    return place;
}
namespace {
// Whether the types of a $cast alone say that it fails (6.24.2, 8.16). Between
// class handles the object decides, and null can always be assigned.
bool impossibleCast(const ast::CallExpression& call) {
    const ast::Type& to = *outputPlace(call.arguments()[0])->type;
    const ast::Type& from = *call.arguments()[1]->type;
    if (to.isClass()) return !from.isClass() && !from.isNull();
    return !to.isCastCompatible(from);
}
}  // namespace

Val Lowerer::failedCast(const ast::CallExpression& call, bool required) {
    // As a function a cast that fails gives 0. As a task it is a run-time
    // error whose result the standard gives, the destination as it was
    // (6.24.2), so it is reported and the run goes on (SCHEDULER_SPEC.md 16.2).
    if (required)
        emitVoid(sir::Op::Syscall,
                 {sir::Operand::str("$error"), scopeOperand(),
                  sir::Operand::str(outputPlace(call.arguments()[0])->type->isClass()
                                        ? "class $cast failed"
                                        : "$cast failed")},
                 call.sourceRange.start(), sir::ErrorOrigin::Explicit);
    return constant(sir::s2(32), 0);
}

Val Lowerer::lowerImpossibleCast(const ast::CallExpression& call, bool required) {
    discardValue(*call.arguments()[1], call.sourceRange.start());
    return failedCast(call, required);
}

Val Lowerer::lowerClassCast(const ast::CallExpression& call, bool required) {
    // Both forms capture the target before the source (class contract 5).
    // The required cast reports failure before any destination store.
    const auto sl = call.sourceRange.start();
    const auto& destination = *outputPlace(call.arguments()[0]);
    const auto target = captureTarget(destination, sl);
    if (impossibleCast(call)) return lowerImpossibleCast(call, required);
    const auto source = lowerExpr(*call.arguments()[1]);
    const auto type = typeOf(*destination.type, sl);
    const auto check = emit(sir::Op::ObjectCastCheck, sir::u2(1),
                            {sir::Operand::classRow(type.object), source.op}, sl);
    const auto success = newBlock(), failure = newBlock(), done = newBlock();
    terminate(sir::Op::BrIf, {check.op, sir::Operand::block(success), sir::Operand::block(failure)},
              sl);
    setBlock(success);
    storeTarget(target, emit(sir::Op::ObjectCast, type, {source.op}, sl), sl);
    jump(done, sl);
    setBlock(failure);
    failedCast(call, required);
    jump(done, sl);
    setBlock(done);
    return coerce(check, typeOf(*call.type, sl), sl);
}

bool Lowerer::derivesFrom(sir::ClassId derived, sir::ClassId base) const {
    // Handle views include implemented interfaces and their ancestors (8.26).
    return classTypes_[base.index()]->isAssignmentCompatible(*classTypes_[derived.index()]);
}

Val Lowerer::lowerValueCast(const ast::CallExpression& call, bool required) {
    // $cast to a non-class type (6.24.2; VALUE_SEMANTICS.md 7.4): the
    // types decide whether it is valid, and for an enumeration the value too.
    // A valid one assigns the source as T'(e) converts it. The target is
    // captured before the source, and both are evaluated in every case.
    const auto sl = call.sourceRange.start();
    const auto& destination = *outputPlace(call.arguments()[0]);
    const auto& expression = *call.arguments()[1];
    const auto& to = destination.type->getCanonicalType();
    const auto target = captureTarget(destination, sl);
    if (impossibleCast(call)) return lowerImpossibleCast(call, required);
    if (!to.isSingular()) {
        assignTarget(target, expression, sl);
        return constant(sir::s2(32), 1);
    }
    const sir::Type type = typeOf(to, sl);
    Val source = lowerExpr(expression);
    if (!to.isEnum()) {
        storeTarget(target, coerce(source, type, sl), sl);
        return constant(sir::s2(32), 1);
    }
    // Compare at one bit more than the wider width, extending each operand
    // by its own signedness. Case equality distinguishes X and Z (6.19,
    // 6.24.2, 12.5; VALUE_SEMANTICS 7.4).
    const auto& enumeration = to.as<ast::EnumType>();
    const sir::Type base = typeOf(enumeration.baseType, sl);
    if (!sir::isIntegral(source.type)) source = coerce(source, base, sl);
    const std::uint32_t width = std::max(source.type.width, base.width) + 1;
    const sir::Type common = sir::isFourState(source.type) ? sir::u4(width) : sir::u2(width);
    const Val value = coerce(source, common, sl);
    std::optional<Val> valid;
    for (const auto& item : enumeration.values()) {
        // A two-state source cannot match such an item. Converting the
        // item to two states before comparison would turn X and Z into 0.
        if (!sir::isFourState(source.type) && item.getValue().integer().hasUnknown()) continue;
        const Val member = coerce(constantFrom(item.getValue(), base, sl), common, sl);
        const Val same = emit(sir::Op::Ceq, sir::u2(1), {value.op, member.op}, sl);
        valid = valid ? emit(sir::Op::Or, sir::u2(1), {valid->op, same.op}, sl) : same;
    }
    if (!valid) valid = constant(sir::u2(1), 0);
    const auto success = newBlock(), failure = newBlock(), done = newBlock();
    terminate(sir::Op::BrIf,
              {valid->op, sir::Operand::block(success), sir::Operand::block(failure)}, sl);
    setBlock(success);
    storeTarget(target, coerce(source, type, sl), sl);
    jump(done, sl);
    setBlock(failure);
    failedCast(call, required);
    jump(done, sl);
    setBlock(done);
    return coerce(*valid, sir::s2(32), sl);
}

void Lowerer::checkClassExecutionSupport() {
    if (classTypes_.empty() || numErrors_ != 0) return;
    const auto at = classTypes_.front()->location;
    if (initValues_) {
        report(at, "source initialization overrides with class objects");
        return;
    }
    if (!sir::classExecutionShapeSupported(design_))
        report(at, "dependency observation or pattern formatting with class objects");
}
}  // namespace kirimasim::front
