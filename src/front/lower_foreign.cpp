// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "base_type.h"
#include "kirimasim/sir/strength.h"
#include "kirimasim/sir/verify.h"
#include "lowerer.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/AttributeSymbol.h"
#include "slang/ast/symbols/BlockSymbols.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/ParameterSymbols.h"
#include "slang/ast/symbols/PortSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/NetType.h"
#include "slang/syntax/AllSyntax.h"
#include "vpi_numbers.h"
#include <algorithm>
namespace kirimasim::front {
namespace {
// slang makes a block for the label of an assertion.
bool assertionLabel(const ast::Symbol& symbol) {
    const auto* syntax =
        symbol.kind == ast::SymbolKind::StatementBlock ? symbol.getSyntax() : nullptr;
    return syntax != nullptr &&
           (slang::syntax::ConcurrentAssertionStatementSyntax::isKind(syntax->kind) ||
            slang::syntax::ImmediateAssertionStatementSyntax::isKind(syntax->kind));
}
struct DeclarationShape {
    std::int64_t left = 0, right = 0;
    bool scalar = false, integer = false;
    sir::ForeignVariableKind variable = sir::ForeignVariableKind::None;
};
// The declared data type that gives a variable or a net its VPI type (37.16,
// 37.17, Annex M; VPI_SPEC.md, "Structures, unions and packed arrays").
sir::ForeignVariableKind variableKind(const ast::Type& type) {
    using V = sir::ForeignVariableKind;
    switch (type.kind) {
        case ast::SymbolKind::PredefinedIntegerType:
            switch (type.as<ast::PredefinedIntegerType>().integerKind) {
                case ast::PredefinedIntegerType::Byte: return V::Byte;
                case ast::PredefinedIntegerType::ShortInt: return V::ShortInt;
                case ast::PredefinedIntegerType::Int: return V::Int;
                case ast::PredefinedIntegerType::LongInt: return V::LongInt;
                case ast::PredefinedIntegerType::Integer: return V::Integer;
                case ast::PredefinedIntegerType::Time: return V::Time;
            }
            return V::None;
        case ast::SymbolKind::FloatingType:
            return type.as<ast::FloatingType>().floatKind == ast::FloatingType::ShortReal
                       ? V::ShortReal
                       : V::Real;
        case ast::SymbolKind::EnumType: return V::Enum;
        case ast::SymbolKind::ScalarType: return type.isFourState() ? V::Logic : V::Bit;
        case ast::SymbolKind::PackedArrayType: {
            // Bits with any number of dimensions keep their own type.
            const auto* element = &type;
            while (element->isPackedArray())
                element = &element->getArrayElementType()->getCanonicalType();
            return element->isScalar() ? variableKind(*element) : V::PackedArray;
        }
        case ast::SymbolKind::PackedStructType: return V::Struct;
        case ast::SymbolKind::PackedUnionType:
        case ast::SymbolKind::UnpackedUnionType: return V::Union;
        default: return V::None;
    }
}
DeclarationShape declarationShape(const ast::Type& source, sir::Type value) {
    DeclarationShape shape;
    shape.left = value.kind == sir::TypeKind::Real        ? 63
                 : value.kind == sir::TypeKind::ShortReal ? 31
                 : value.width                            ? value.width - 1
                                                          : 0;
    const ast::Type* type = &source.getCanonicalType();
    while (type->kind == ast::SymbolKind::FixedSizeUnpackedArrayType)
        type = &type->as<ast::FixedSizeUnpackedArrayType>().elementType.getCanonicalType();
    shape.variable = variableKind(*type);
    type = &baseType(*type);
    shape.scalar = type->isScalar();
    if (type->kind == ast::SymbolKind::PackedArrayType) {
        const auto& array = type->as<ast::PackedArrayType>();
        shape.left = array.range.left;
        shape.right = array.range.right;
    }
    if (type->kind == ast::SymbolKind::PredefinedIntegerType &&
        shape.variable != sir::ForeignVariableKind::Enum) {
        const auto kind = type->as<ast::PredefinedIntegerType>().integerKind;
        shape.integer =
            kind == ast::PredefinedIntegerType::Int || kind == ast::PredefinedIntegerType::Integer;
    }
    return shape;
}
/// The packed dimensions of a type, if it has more than one.
void packedRangesOf(sir::ForeignObject& row, const ast::Type& type) {
    const ast::Type* packed = &type.getCanonicalType();
    while (packed->kind == ast::SymbolKind::FixedSizeUnpackedArrayType)
        packed = &packed->getArrayElementType()->getCanonicalType();
    while (packed->kind == ast::SymbolKind::PackedArrayType) {
        const auto& dimension = packed->as<ast::PackedArrayType>();
        row.packedRanges.push_back({dimension.range.left, dimension.range.right});
        packed = &dimension.elementType.getCanonicalType();
    }
    if (!row.packedRanges.empty() && packed->getBitWidth() > 1)
        row.packedRanges.push_back({packed->getBitWidth() - 1, 0});
    if (row.packedRanges.size() == 1) row.packedRanges.clear();
}
}  // namespace
void Lowerer::prepareForeignNets() {
    if (!foreignEnabled_) return;
    // A net that one driver or none writes, with no pull or supply of its
    // own and no driver of another strength than (strong0, strong1), takes
    // VPI writes through held storage (sir::isHeldNetWriteSlot) and reads
    // as strong. The others need the strength network: a deposit lasts
    // until a driver's contribution changes, and vpiStrengthVal reads the
    // drivers' strengths (VPI_SPEC.md, held net-write amendment).
    const auto drivers = netDrivers();
    const auto resolved = [&](sir::SlotId net) {
        const auto found = drivers.find(net);
        const auto& writes = found != drivers.end() ? found->second : NetWrites{};
        return resolvedNet(net, writes) || std::ranges::any_of(writes, [&](const auto& write) {
                   return strengths_.contains(write.first);
               });
    };
    // Source-name order only discovers declarations; numeric physical slots
    // still determine network IDs. No runtime name lookup is introduced.
    std::map<std::string, std::pair<sir::SlotId, sir::SourceLoc>> declarations;
    for (const auto& [symbol, id] : slots_)
        if (symbol->kind == ast::SymbolKind::Net)
            declarations.emplace(foreignPath(*symbol), std::pair{id, loc(symbol->location)});
    for (const auto& [symbol, net] : interconnects_)
        for (const auto& place : net.places)
            declarations.emplace(design_.slot(place.bits.slot).name,
                                 std::pair{place.bits.slot, loc(symbol->location)});
    // Each member of a net of an unpacked structure is a net (6.7.1).
    for (const auto& [symbol, first] : structSlots_)
        if (symbol->kind == ast::SymbolKind::Net && !isNettypeNet(*symbol))
            for (std::uint32_t k = 0; k < leafCount(symbol->as<ast::NetSymbol>().getType()); ++k) {
                const sir::SlotId member{first.index() + k};
                declarations.emplace(design_.slot(member).name,
                                     std::pair{member, loc(symbol->location)});
            }
    for (const auto& [name, declaration] : declarations) {
        (void)name;
        const auto root = sir::physicalSlot(design_, declaration.first);
        const auto& slot = design_.slot(root);
        if (slot.kind != sir::SlotKind::Var && slot.driverOf == sir::kNone &&
            sir::isIntegral(slot.type) && sir::isFourState(slot.type) && resolved(root))
            strengthNets_.try_emplace(root, declaration.second);
    }
}

void Lowerer::reflectParameters(const ast::Scope& scope, const std::string& name,
                                sir::TimeScale scale) {
    for (const auto& symbol : scope.membersOfType<ast::ParameterSymbol>()) {
        const auto& value = symbol.getValue();
        if (!value.isInteger() && !value.isReal() && !value.isShortReal() && !value.isString())
            continue;
        auto path = foreignPath(symbol);
        if (reflected(path) != nullptr) continue;
        const auto& declared = symbol.getType();
        const auto type = typeOf(declared, symbol.location);
        sir::ForeignObject row;
        row.name = std::move(path);
        row.leafName = symbol.name;
        row.scope = name;
        row.scale = scale;
        row.location = loc(symbol.location);
        row.localParameter = symbol.isLocalParam();
        if (value.isString() || symbol.isImplicitString({})) {
            row.parameter = stringConstant(value.convertToStr().str()).op.asConst();
        } else if (value.isReal() || value.isShortReal()) {
            const double n = value.isReal() ? double(value.real()) : double(value.shortReal());
            row.parameter = realConstant(type, n).op.asConst();
        } else {
            const auto shape = declarationShape(declared, type);
            row.left = shape.left;
            row.right = shape.right;
            row.scalar = shape.scalar;
            row.integer = shape.integer;
            row.parameter = constantFrom(value, type, symbol.location).op.asConst();
        }
        reflect(std::move(row));
    }
}

void Lowerer::reflect(sir::ForeignObject row) {
    foreignNames_.try_emplace(row.name, design_.foreignObjects.size());
    design_.foreignObjects.push_back(std::move(row));
}
sir::ForeignObject* Lowerer::reflected(const std::string& name) {
    const auto found = foreignNames_.find(name);
    return found != foreignNames_.end() ? &design_.foreignObjects[found->second] : nullptr;
}
void Lowerer::buildForeignReflection() {
    if (!foreignEnabled_) {
        // P6 M7: the paths and checks as written exist only with reflection.
        for (auto& path : design_.modulePaths) {
            path.declaration = UINT32_MAX;
            path.input = path.output = 0;
        }
        for (auto& check : design_.timingChecks)
            check.written.reset();
        return;
    }
    if (!sdfAnnotate_) {
        // Without $sdf_annotate retain only metadata used by VPI.
        const auto plain = [](sir::WrittenTerminal& t) {
            t.name.clear();
            t.msb = t.lsb = 0;
        };
        for (auto& path : design_.modulePaths)
            path.input = path.output = 0;
        for (auto& declared : pathDeclarations_) {
            for (auto& t : declared.inputs)
                plain(t);
            for (auto& t : declared.outputs)
                plain(t);
            if (auto& data = declared.data) plain(*data);
            // Keep the simple signal link for vpiCondition even without SDF.
            if (declared.condition.size() != 1 ||
                declared.condition.front().kind != sir::ConditionNodeKind::Signal ||
                declared.condition.front().select != sir::TerminalSelect::Whole)
                declared.condition.clear();
        }
        for (auto& check : design_.timingChecks)
            if (check.written) {
                plain(check.written->reference);
                if (check.written->data) plain(*check.written->data);
                if (check.written->notifier) plain(*check.written->notifier);
                check.written->referenceCondition.clear();
                check.written->dataCondition.clear();
                check.written->timestampCondition.clear();
                check.written->timecheckCondition.clear();
            }
    }
    design_.foreignReflection = true;
    design_.pathDeclarations = std::move(pathDeclarations_);
    // Declarations exist independently of call sites and activation records.
    std::map<const ast::Symbol*, std::pair<std::string, std::int32_t>> generateElements;
    // One definition per declaring scope. Specializations share the
    // declaration's parameters and methods, not the values of its parameters.
    const auto reflectClass = [&](const ast::ClassType& type, const std::string& owner,
                                  sir::TimeScale scale) {
        for (const auto& item : type.members()) {
            if (item.name.empty()) continue;
            sir::ForeignObject row;
            if (const auto* method = item.as_if<ast::SubroutineSymbol>()) {
                if (!method->getSyntax() || method->flags.has(ast::MethodFlags::Constructor))
                    continue;
                row.scopeKind = method->subroutineKind == ast::SubroutineKind::Task
                                    ? sir::ForeignScopeKind::Task
                                    : sir::ForeignScopeKind::Function;
                row.virtualMethod = method->isVirtual();
                row.automatic = method->defaultLifetime == ast::VariableLifetime::Automatic;
            } else if (const auto* parameter = item.as_if<ast::ParameterSymbol>()) {
                row.scopeKind = sir::ForeignScopeKind::ClassParameter;
                row.localParameter = parameter->isLocalParam();
            } else
                continue;
            row.leafName = item.name;
            row.scope = owner;
            row.name = owner + "::" + row.leafName;
            // A call to a task of an application made the row of its method.
            if (auto* present = reflected(row.name)) {
                present->virtualMethod = row.virtualMethod;
                present->automatic = row.automatic;
                continue;
            }
            row.location = loc(item.location);
            row.scale = scale;
            reflect(std::move(row));
        }
    };
    const auto reflectMembers = [&](const ast::Scope& owner, const std::string& parent,
                                    sir::TimeScale scale) {
        for (const auto& member : owner.members()) {
            // 27.6: a generate block without a name has one all the same.
            const auto* loop = member.as_if<ast::GenerateBlockArraySymbol>();
            const auto leaf = loop != nullptr && loop->isUnnamed ? loop->getExternalName()
                                                                 : std::string(member.name);
            if (leaf.empty()) continue;
            sir::ForeignObject row;
            switch (member.kind) {
                case ast::SymbolKind::ClassType:
                    row.scopeKind = sir::ForeignScopeKind::Class;
                    reflectClass(member.as<ast::ClassType>(), foreignPath(member), scale);
                    break;
                case ast::SymbolKind::GenericClassDef: {
                    row.scopeKind = sir::ForeignScopeKind::Class;
                    const auto types = member.as<ast::GenericClassDefSymbol>().specializations();
                    if (!types.empty() && types.front()->kind == ast::SymbolKind::ClassType)
                        reflectClass(types.front()->as<ast::ClassType>(), foreignPath(member),
                                     scale);
                    break;
                }
                case ast::SymbolKind::Property:
                    row.scopeKind = sir::ForeignScopeKind::Property;
                    break;
                case ast::SymbolKind::ClockingBlock:
                    row.scopeKind = sir::ForeignScopeKind::Clocking;
                    break;
                case ast::SymbolKind::NetType:
                    row.scopeKind = sir::ForeignScopeKind::Nettype;
                    break;
                case ast::SymbolKind::GenerateBlockArray:
                    row.scopeKind = sir::ForeignScopeKind::GenerateArray;
                    for (const auto* block : member.as<ast::GenerateBlockArraySymbol>().entries) {
                        if (block->isUninstantiated) continue;
                        if (const auto* index = block->getArrayIndex())
                            if (const auto number = index->as<std::int32_t>())
                                generateElements.emplace(
                                    block, std::make_pair(foreignPath(member), *number));
                    }
                    break;
                default: continue;
            }
            row.name = foreignPath(member);
            row.leafName = leaf;
            row.scope = parent;
            row.scale = scale;
            row.location = loc(member.location);
            reflect(std::move(row));
        }
    };
    const auto reflectSubroutines = [&](const ast::Scope& owner, const std::string& parent,
                                        sir::TimeScale scale) {
        for (const auto& sub : owner.membersOfType<ast::SubroutineSymbol>()) {
            if (sub.name.empty()) continue;
            const auto name = foreignPath(sub);
            auto* present = reflected(name);
            const bool automatic = sub.defaultLifetime == ast::VariableLifetime::Automatic;
            if (present != nullptr) {
                present->automatic = automatic;
            } else {
                sir::ForeignObject row;
                row.name = name;
                row.leafName = sub.name;
                row.scope = parent;
                row.scale = scale;
                row.location = loc(sub.location);
                row.scopeKind = sub.subroutineKind == ast::SubroutineKind::Task
                                    ? sir::ForeignScopeKind::Task
                                    : sir::ForeignScopeKind::Function;
                row.automatic = automatic;
                reflect(std::move(row));
                reflectParameters(sub, name, scale);
                reflectBlocks(sub, name, scale);
            }
            for (const auto& local : sub.membersOfType<ast::VariableSymbol>()) {
                if (local.kind != ast::SymbolKind::Variable || local.name.empty() ||
                    local.name == sub.name || local.lifetime != ast::VariableLifetime::Automatic ||
                    !local.getType().isIntegral())
                    continue;
                const auto type = sir::u4(local.getType().getBitWidth());
                const auto shape = declarationShape(local.getType(), type);
                if (shape.variable == sir::ForeignVariableKind::None) continue;
                sir::ForeignObject row;
                row.name = foreignPath(local);
                row.scope = name;
                row.leafName = local.name;
                row.location = loc(local.location);
                row.scale = scale;
                row.automatic = true;
                row.variable = shape.variable;
                row.left = shape.left;
                row.right = shape.right;
                row.scalar = shape.scalar;
                row.integer = shape.integer;
                reflect(std::move(row));
            }
        }
    };
    std::map<std::uint32_t, const ast::Symbol*> scopes;
    for (const auto& [symbol, row] : dumpScopeRows_)
        if (!symbol->isValue()) scopes.emplace(row, symbol);
    // A checker and what it holds are no objects of VPI yet.
    std::vector<bool> hidden(design_.dumpScopes.size());
    for (std::uint32_t i = 0; i < design_.dumpScopes.size(); ++i) {
        const auto found = scopes.find(i);
        const auto parent = design_.dumpScopes[i].parent;
        hidden[i] =
            (parent != sir::kNone && hidden[parent]) ||
            (found != scopes.end() && found->second->kind == ast::SymbolKind::CheckerInstance);
        // The object model has the assertions, and their labels are no scopes.
        if (found == scopes.end() || hidden[i] || assertionLabel(*found->second)) continue;
        const auto& symbol = *found->second;
        const auto& scope = design_.dumpScopes[i];
        sir::ForeignObject row;
        row.name = scope.path;
        if (const auto it = generateElements.find(&symbol); it != generateElements.end()) {
            row.generateArray = it->second.first;
            row.generateIndex = it->second.second;
        }
        const auto* unnamed = symbol.as_if<ast::GenerateBlockSymbol>();
        row.leafName = unnamed != nullptr && unnamed->isUnnamed && row.generateArray.empty()
                           ? unnamed->getExternalName()
                           : std::string(symbol.name);
        row.location = loc(symbol.location);
        auto around = scope.parent;
        while (around != sir::kNone && scopes.contains(around) &&
               assertionLabel(*scopes.at(around)))
            around = design_.dumpScopes[around].parent;
        if (around != sir::kNone) row.scope = design_.dumpScopes[around].path;
        if (symbol.kind == ast::SymbolKind::Instance) {
            const auto& instance = symbol.as<ast::InstanceSymbol>();
            row.scale = timeScaleOf(instance.body);
            row.cell = instance.getDefinition().cellDefine;
            row.automatic =
                instance.getDefinition().defaultLifetime == ast::VariableLifetime::Automatic;
            std::uint32_t ordinal = 0;
            for (const auto* member : instance.body.getPortList()) {
                const auto index = ordinal++;
                const auto* port = member->as_if<ast::PortSymbol>();
                if (!port || port->direction == ast::ArgumentDirection::Ref) continue;
                const auto direction =
                    port->direction == ast::ArgumentDirection::In    ? sir::Direction::Input
                    : port->direction == ast::ArgumentDirection::Out ? sir::Direction::Output
                                                                     : sir::Direction::Inout;
                row.ports.push_back(
                    {std::string(port->name), direction, port->getType().getBitWidth(), index});
            }
        } else if (symbol.isScope())
            row.scale = timeScaleOf(symbol.as<ast::Scope>());
        switch (scope.kind) {
            case sir::DumpScopeKind::Module: {
                // A dump calls each of them a module (21.7.2.1); VPI does not.
                using D = ast::DefinitionKind;
                const auto kind =
                    symbol.kind == ast::SymbolKind::Instance
                        ? symbol.as<ast::InstanceSymbol>().getDefinition().definitionKind
                        : D::Module;
                row.scopeKind = kind == D::Interface ? sir::ForeignScopeKind::Interface
                                : kind == D::Program ? sir::ForeignScopeKind::Program
                                                     : sir::ForeignScopeKind::Module;
                break;
            }
            case sir::DumpScopeKind::Begin:
                row.scopeKind = symbol.kind == ast::SymbolKind::GenerateBlock
                                    ? sir::ForeignScopeKind::Generate
                                    : sir::ForeignScopeKind::Begin;
                break;
            case sir::DumpScopeKind::Fork: row.scopeKind = sir::ForeignScopeKind::Fork; break;
            case sir::DumpScopeKind::Task: row.scopeKind = sir::ForeignScopeKind::Task; break;
            case sir::DumpScopeKind::Function:
                row.scopeKind = sir::ForeignScopeKind::Function;
                break;
        }
        if (reflected(row.name) == nullptr) reflect(std::move(row));
        if (symbol.kind == ast::SymbolKind::Instance) {
            const auto& body = symbol.as<ast::InstanceSymbol>().body;
            reflectParameters(body, scope.path, timeScaleOf(body));
            reflectMembers(body, scope.path, timeScaleOf(body));
            reflectSubroutines(body, scope.path, timeScaleOf(body));
        } else if (symbol.kind == ast::SymbolKind::GenerateBlock) {
            const auto& block = symbol.as<ast::Scope>();
            reflectParameters(block, scope.path, timeScaleOf(block));
            reflectMembers(block, scope.path, timeScaleOf(block));
            reflectSubroutines(block, scope.path, timeScaleOf(block));
        } else if (symbol.isScope())
            reflectParameters(symbol.as<ast::Scope>(), scope.path,
                              timeScaleOf(symbol.as<ast::Scope>()));
    }
    for (std::size_t i = 0; i < design_.instances.size() && i < instanceSyms_.size(); ++i)
        if (design_.instances[i].kind == sir::InstanceKind::Package ||
            design_.instances[i].kind == sir::InstanceKind::Unit) {
            const auto& package = instanceSyms_[i]->as<ast::Scope>();
            const auto name = design_.instances[i].scopeName;
            reflectParameters(package, name, timeScaleOf(package));
            reflectMembers(package, name, timeScaleOf(package));
            reflectSubroutines(package, name, timeScaleOf(package));
        }

    for (auto& row : foreignUdps_) {
        auto& udp = *row.udp;
        if (auto drive = sir::sequentialUdpDrive(design_, udp.process, udp.state)) {
            udp.driver = drive->target;
            reflect(std::move(row));
        }
    }
    // The storage of a constant array, which an index of the run reads, is no
    // variable: a parameter is an object of its own (37.28), whose value no
    // application changes.
    const auto variable = [](const ast::Symbol& symbol) {
        return symbol.isValue() && symbol.kind != ast::SymbolKind::Parameter;
    };
    std::map<std::string, const ast::Symbol*> symbols;
    for (const auto& [symbol, slot] : slots_)
        if (variable(*symbol) &&
            design_.instance(design_.slot(slot).instance).kind != sir::InstanceKind::Checker)
            symbols.emplace(storedName(symbol->as<ast::ValueSymbol>(), slot), symbol);
    // The declarations whose members have storage, by the name of the first.
    std::map<std::string, const ast::ValueSymbol*> structures;
    for (const auto& [symbol, slot] : structSlots_) {
        const auto* value = symbol->as_if<ast::ValueSymbol>();
        if (value == nullptr || !variable(*symbol) || !inLeaves(value->getType()) ||
            design_.instance(design_.slot(slot).instance).kind == sir::InstanceKind::Checker)
            continue;
        structures.emplace(storedName(*value, slot), value);
    }
    const auto through = netsThroughPorts();
    for (const auto& name : design_.names) {
        const auto found = symbols.find(name.path);
        const auto whole = found == symbols.end() ? structures.find(name.path) : structures.end();
        if (found == symbols.end() && whole == structures.end()) continue;
        const auto& symbol =
            whole == structures.end() ? found->second->as<ast::ValueSymbol>() : *whole->second;
        if (interconnects_.contains(&symbol)) continue;
        const auto& slot = design_.slot(name.slot);
        sir::ForeignObject row;
        const bool unit = design_.instance(slot.instance).kind == sir::InstanceKind::Unit;
        row.name = unit ? sir::reflectedName(design_, name.slot) : name.path;
        row.slot = name.slot;
        // An element of an array that a net of a user-defined nettype holds
        // is a part of the net (6.6.7).
        row.netWritable = sir::isNetWriteSlot(design_, name.slot) &&
                          !(isNettypeNet(symbol) &&
                            isAggregate(symbol.as<ast::NetSymbol>().netType.getDataType()));
        reflectDeclaration(row, symbol);
        if (const auto* net = symbol.as_if<ast::NetSymbol>())
            row.throughPort = through.contains(net) ||
                              partsThroughPorts_.contains(sir::physicalSlot(design_, name.slot));
        if (whole != structures.end()) {
            row.slot = sir::kNone;
            row.netWritable = symbol.kind == ast::SymbolKind::Net && !isNettypeNet(symbol);
            reflectStructure(row, symbol.getType(), objectName(symbol, name.slot), {}, name.slot);
            continue;
        }
        if (symbol.kind == ast::SymbolKind::Net)
            row.expanded = symbol.as<ast::NetSymbol>().expansionHint == ast::NetSymbol::Scalared;
        if (reflectShape(row, symbol.getType())) reflect(std::move(row));
    }
    for (const auto* symbol : interconnectNets_)
        if (const auto net = interconnects_.find(symbol); net != interconnects_.end())
            reflectInterconnect(net->second);
}
/// What a declaration gives a row whatever its type: the name, the scope and
/// the place in the source.
void Lowerer::reflectDeclaration(sir::ForeignObject& row, const ast::ValueSymbol& symbol) {
    row.leafName = symbol.name;
    row.scope = foreignPath(symbol.getParentScope()->asSymbol());
    row.location = loc(symbol.location);
    row.scale = timeScaleOf(*symbol.getParentScope());
}
/// The value of an attribute (5.12), kNone for one that has none here.
sir::ConstId Lowerer::attributeValue(const ast::AttributeSymbol& attribute) {
    using Spec = slang::syntax::AttributeSpecSyntax;
    const auto* syntax = attribute.getSyntax();
    if (const auto* spec = syntax != nullptr ? syntax->as_if<Spec>() : nullptr;
        spec != nullptr && spec->value != nullptr)
        if (const auto* text = spec->value->expr->as_if<slang::syntax::LiteralExpressionSyntax>();
            text != nullptr && text->literal.kind == slang::parsing::TokenKind::StringLiteral)
            return stringConstant(std::string(text->literal.valueText())).op.asConst();
    const auto& value = attribute.getValue();
    if (value.isInteger()) {
        const auto& bits = value.integer();
        const auto type =
            bits.isSigned() ? sir::s4(bits.getBitWidth()) : sir::u4(bits.getBitWidth());
        return constantFrom(value, type, attribute.location).op.asConst();
    }
    if (value.isReal() || value.isShortReal()) {
        const double n = value.isReal() ? double(value.real()) : double(value.shortReal());
        return realConstant({sir::TypeKind::Real, 0}, n).op.asConst();
    }
    if (value.isString()) return stringConstant(value.str()).op.asConst();
    return sir::kNone;
}
/// 6.6.8, 37.24: an interconnect net has the shape of its declaration, and
/// one without dimensions that of what it is connected to.
void Lowerer::reflectInterconnect(const InterconnectNet& net) {
    using V = sir::ForeignVariableKind;
    sir::ForeignObject row;
    row.name = net.symbol->getHierarchicalPath();
    reflectDeclaration(row, *net.symbol);
    row.places = net.places;
    row.variable = net.packed != nullptr ? V::InterconnectVector : V::Interconnect;
    const ast::Type* type = &net.symbol->getType();
    for (; type->getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType;
         type = type->getArrayElementType()) {
        const auto range = type->getFixedRange();
        row.dims.push_back({range.left, range.right});
    }
    const auto* shown = net.packed != nullptr ? net.packed
                        : row.dims.empty()    ? net.types.front()
                                              : nullptr;
    if (shown != nullptr && shown->isIntegral()) {
        const auto shape = declarationShape(*shown, sir::u4(shown->getBitWidth()));
        row.left = shape.left;
        row.right = shape.right;
        row.scalar = shape.scalar;
        packedRangesOf(row, *shown);
    }
    if (net.packed != nullptr && row.packedRanges.empty())
        row.packedRanges.push_back({row.left, row.right});
    reflect(std::move(row));
}
namespace {
/// What follows the name of a variable in that of its first member with storage.
std::string memberSuffix(const ast::Type& type) {
    if (!inLeaves(type)) return {};
    std::vector<Leaf> leaves;
    structLeaves(type, "", leaves);
    return leaves.front().path;
}
}  // namespace
/// The row of design_.names of a declaration, or of its first member with
/// storage (SIR_SPEC.md 3.1). Declarations that ports join share their storage,
/// and each has a name of its own.
std::string Lowerer::storedName(const ast::ValueSymbol& symbol, sir::SlotId first) const {
    const auto& storage = design_.slot(first);
    if (design_.instance(storage.instance).kind == sir::InstanceKind::Unit) return storage.name;
    // Variables of blocks without a name can share one path; the storage of
    // each has its own name, "~2" and so on for a later one.
    const auto path = symbol.getHierarchicalPath();
    const auto* parent = symbol.getParentScope();
    const bool block = parent != nullptr && parent->asSymbol().name.empty() &&
                       parent->asSymbol().kind == ast::SymbolKind::StatementBlock;
    return block && storage.name.starts_with(path + "~") ? storage.name
                                                         : path + memberSuffix(symbol.getType());
}
/// The name in VPI of a declaration with that storage.
std::string Lowerer::objectName(const ast::ValueSymbol& symbol, sir::SlotId first) const {
    auto name = storedName(symbol, first);
    if (name == design_.slot(first).name) name = sir::reflectedName(design_, first);
    const auto member = memberSuffix(symbol.getType());
    return name.erase(name.size() - member.size());
}
/// Whether a VPI object can stand for storage of a type.
bool Lowerer::reflectable(const sir::Type& type) {
    using K = sir::TypeKind;
    return sir::isIntegral(type) || sir::isContainer(type) || type.kind == K::Real ||
           type.kind == K::ShortReal || type.kind == K::Class || type.kind == K::Event ||
           type.kind == K::VirtualInterface || type.kind == K::String || type.kind == K::Chandle;
}
/// The bounds and the kind of a declaration that has a slot; false for one
/// that no VPI object can stand for.
bool Lowerer::reflectShape(sir::ForeignObject& row, const ast::Type& type) {
    const auto& slot = design_.slot(row.slot);
    if (!reflectable(slot.type)) return false;
    // The elements of a container have the shape of their typespec, and the
    // slot has none.
    if (sir::isContainer(slot.type)) return true;
    packedRangesOf(row, type);
    const auto shape = declarationShape(type, slot.type);
    row.left = shape.left;
    row.right = shape.right;
    row.scalar = shape.scalar;
    row.integer = shape.integer;
    row.variable = shape.variable;
    return true;
}
/// The rows of an unpacked structure or tagged union and of its members
/// (37.26). `place` says what they share: the scope, the position, the time
/// scale and whether VPI writes the members of the net. Gives the number of
/// the row, UINT32_MAX without one.
std::uint32_t Lowerer::reflectStructure(const sir::ForeignObject& place, const ast::Type& type,
                                        const std::string& name, std::vector<sir::ArrayDim> dims,
                                        sir::SlotId first, std::uint32_t containers) {
    auto row = place;
    row.name = name;
    const auto index = static_cast<std::uint32_t>(design_.foreignObjects.size());
    const auto& element = arrayElement(type, dims);
    std::vector<ContainerLevel> levels;
    const auto held = recordContainer(element, &levels);
    const auto record = held ? held : recordOf(element);
    containers += static_cast<std::uint32_t>(levels.size());
    if (!record) {
        row.slot = first;
        row.netWritable = place.netWritable && sir::isNetWriteSlot(design_, first);
        if (!reflectShape(row, type)) return UINT32_MAX;
        reflect(std::move(row));
        return index;
    }
    row.variable = record->tag() != nullptr ? sir::ForeignVariableKind::Union
                                            : sir::ForeignVariableKind::Struct;
    row.netWritable = false;
    row.dims = dims;
    row.containers = containers;
    if (containers != 0) row.slot = sir::SlotId{first.index() + leafCount(record->type()) - 1};
    reflect(std::move(row));
    std::vector<std::uint32_t> members;
    auto part = place;
    for (const auto* field : record->fields()) {
        part.leafName = field->name;
        members.push_back(
            field->getType().isVoid()
                ? UINT32_MAX
                : reflectStructure(part, field->getType(), name + "." + std::string(field->name),
                                   dims, sir::SlotId{first.index() + leafOffset(*record, *field)},
                                   containers));
    }
    design_.foreignObjects[index].members = std::move(members);
    return index;
}
void Lowerer::reflectBlocks(const ast::Scope& scope, const std::string& parent,
                            sir::TimeScale scale) {
    for (const auto& block : scope.membersOfType<ast::StatementBlockSymbol>()) {
        if (block.name.empty() || assertionLabel(block)) {
            reflectBlocks(block, parent, scale);
            continue;
        }
        sir::ForeignObject row;
        row.name = foreignPath(block);
        row.leafName = block.name;
        row.scope = parent;
        row.location = loc(block.location);
        row.scale = scale;
        row.scopeKind = block.blockKind == ast::StatementBlockKind::Sequential
                            ? sir::ForeignScopeKind::Begin
                            : sir::ForeignScopeKind::Fork;
        const auto name = row.name;
        reflect(std::move(row));
        reflectParameters(block, name, scale);
        reflectBlocks(block, name, scale);
    }
}
/// The full name of a static array, structure, string, event, class variable or
/// virtual interface, which has a VPI object and no packed value; empty for any
/// other declaration.
std::string Lowerer::wholeObject(const ast::Symbol& symbol) const {
    const auto* value = symbol.as_if<ast::ValueSymbol>();
    if (value == nullptr) return {};
    const auto& type = value->getType();
    if (!isAggregate(type) && !isOverlay(type) && !isDynamicContainer(type) &&
        !type.isAssociativeArray() && !type.isString() && !type.isClass() && !type.isEvent() &&
        !type.isVirtualInterface() && !type.isCHandle())
        return {};
    const auto slot = slots_.find(value), first = structSlots_.find(value);
    const auto id = slot != slots_.end()          ? slot->second
                    : first != structSlots_.end() ? first->second
                                                  : sir::SlotId{sir::kNone};
    if (id == sir::kNone ||
        design_.instance(design_.slot(id).instance).kind == sir::InstanceKind::Checker)
        return {};
    return first != structSlots_.end() || reflectable(design_.slot(id).type)
               ? objectName(*value, id)
               : std::string{};
}
namespace {
/// Whether an expression selects from a class object, a container or a string,
/// whose storage no VPI object has.
bool inObject(const ast::Expression& expression) {
    for (const auto* at = &expression;;) {
        const auto* base = at->kind == ast::ExpressionKind::ElementSelect
                               ? &at->as<ast::ElementSelectExpression>().value()
                           : at->kind == ast::ExpressionKind::RangeSelect
                               ? &at->as<ast::RangeSelectExpression>().value()
                           : at->kind == ast::ExpressionKind::MemberAccess
                               ? &at->as<ast::MemberAccessExpression>().value()
                               : nullptr;
        if (base == nullptr) {
            const auto* symbol = namedSymbol(*at);
            const auto* property = symbol ? symbol->as_if<ast::ClassPropertySymbol>() : nullptr;
            return property && property->lifetime != ast::VariableLifetime::Static;
        }
        if (base->type->isClass() || base->type->isString() || base->type->isAssociativeArray() ||
            isDynamicContainer(*base->type))
            return true;
        at = base;
    }
}
/// The access kind of a literal argument (SIR_SPEC.md, "VPI argument
/// evaluation"), from literalKind.
std::string_view literalAccess(std::int32_t kind) {
    switch (kind) {
        case vpi::DecConst: return "decimal-literal";
        case vpi::BinaryConst: return "binary-literal";
        case vpi::OctConst: return "octal-literal";
        case vpi::HexConst: return "hex-literal";
        case vpi::RealConst: return "real-literal";
        case vpi::TimeConst: return "time-literal";
        default: return "string-literal";
    }
}
}  // namespace
std::optional<Val> Lowerer::lowerForeignCall(const ast::CallExpression& call,
                                             slang::SourceLocation sl) {
    // Restore the registered name for overridden system calls (foreign.cpp).
    const auto key = call.getSubroutineName();
    const auto found =
        std::find_if(foreignRoutines_.begin(), foreignRoutines_.end(), [&](const auto& routine) {
            return key.starts_with('@') ? key.substr(1) == std::string_view(routine.name).substr(1)
                                        : routine.name == key;
        });
    if (found == foreignRoutines_.end()) return std::nullopt;
    const auto& name = found->name;
    if (const auto path = b_.isSub && b_.subSymbol ? foreignPath(*b_.subSymbol) : std::string{};
        !path.empty() && reflected(path) == nullptr) {
        sir::ForeignObject scope;
        scope.name = path;
        scope.leafName = b_.subSymbol->name;
        scope.scope = foreignPath(b_.subSymbol->getParentScope()->asSymbol());
        scope.location = loc(b_.subSymbol->location);
        scope.scale = timeScale();
        scope.scopeKind = design_.subroutine(b_.sub).kind == sir::SubroutineKind::Task
                              ? sir::ForeignScopeKind::Task
                              : sir::ForeignScopeKind::Function;
        reflect(std::move(scope));
        if (const auto* routine = b_.subSymbol->as_if<ast::SubroutineSymbol>()) {
            reflectParameters(*routine, path, timeScale());
            reflectBlocks(*routine, path, timeScale());
        }
    }
    // Where the call is; `%m` has no name for a unit (SYSTEM_TASKS.md 3.8).
    auto from = scopeOperand();
    if (const auto& owner = design_.instance(instance_); owner.kind == sir::InstanceKind::Unit)
        from.text = owner.scopeName + "::" + from.text;
    const auto id = static_cast<std::uint32_t>(found - foreignRoutines_.begin());
    const auto site = foreignSites_++;
    foreignSiteOf_.emplace(&call, site);
    std::vector<sir::Operand> operands{
        sir::Operand::str("$vpi.call"),
        constant(sir::u2(32), id).op,
        sir::Operand::str(std::string(name)),
        constant(sir::u2(32), site).op,
        std::move(from),
        constant(sir::s2(32), static_cast<std::uint64_t>(timeScale().unit)).op,
        constant(sir::s2(32), static_cast<std::uint64_t>(timeScale().precision)).op};
    const auto valued = [](const sir::Type& type) {
        return sir::isIntegral(type) || type.kind == sir::TypeKind::Real ||
               type.kind == sir::TypeKind::ShortReal || type.kind == sir::TypeKind::String;
    };
    for (const auto* actual : call.arguments()) {
        if (actual->kind == ast::ExpressionKind::ArbitrarySymbol) {
            const auto* symbol = actual->as<ast::ArbitrarySymbolExpression>().symbol.get();
            if (!symbol || (symbol->kind != ast::SymbolKind::GenerateBlock &&
                            !(symbol->kind == ast::SymbolKind::Instance &&
                              symbol->as<ast::InstanceSymbol>().getDefinition().definitionKind ==
                                  ast::DefinitionKind::Module)))
                unsupported(actual->sourceRange.start(), "VPI scope or primitive argument");
            // A scope occupies the same five operands, with no value or binding.
            operands.push_back(constant(sir::u2(1), 0).op);
            operands.push_back(sir::Operand::str(""));
            operands.push_back(constant(sir::u4(64), 0).op);
            operands.push_back(sir::Operand::str(symbol->getHierarchicalPath()));
            operands.push_back(sir::Operand::str("scope"));
            continue;
        }
        const ast::Expression* expression = actual;
        while (expression->kind == ast::ExpressionKind::Conversion &&
               expression->as<ast::ConversionExpression>().isImplicit())
            expression = &expression->as<ast::ConversionExpression>().operand();
        // An argument that has no value of its own (37.42, detail 8).
        const auto bare = [&](const char* what) {
            operands.push_back(constant(sir::u2(1), 0).op);
            operands.push_back(sir::Operand::str(""));
            operands.push_back(constant(sir::u4(64), 0).op);
            operands.push_back(sir::Operand::str(""));
            operands.push_back(sir::Operand::str(what));
        };
        if (expression->kind == ast::ExpressionKind::EmptyArgument) {
            bare("empty");
            continue;
        }
        if (expression->kind == ast::ExpressionKind::NullLiteral) {
            bare("null");
            continue;
        }
        const ast::Expression* root = expression;
        for (;;) {
            if (root->kind == ast::ExpressionKind::ElementSelect)
                root = &root->as<ast::ElementSelectExpression>().value();
            else if (root->kind == ast::ExpressionKind::RangeSelect)
                root = &root->as<ast::RangeSelectExpression>().value();
            else if (root->kind == ast::ExpressionKind::MemberAccess)
                root = &root->as<ast::MemberAccessExpression>().value();
            else
                break;
        }
        const auto* symbol = namedSymbol(*root);
        if (const auto* access = expression->as_if<ast::MemberAccessExpression>();
            access != nullptr && symbol != nullptr && root == &access->value() &&
            symbol->name == "this") {
            // `this.m` is the property m (8.11).
            root = expression;
            symbol = &access->member;
        }
        // A variable: a declared one, an element of an array or a member (37.17).
        const bool variable = [&] {
            if (expression == root) return symbol != nullptr && isVariable(*symbol);
            if (expression->kind == ast::ExpressionKind::MemberAccess)
                return !expression->as<ast::MemberAccessExpression>().value().type->isIntegral();
            if (expression->kind != ast::ExpressionKind::ElementSelect) return false;
            const auto& from = *expression->as<ast::ElementSelectExpression>().value().type;
            return !from.isIntegral() && !from.isString();
        }();
        // The bounds and the kind of the declaration that the argument is.
        const auto declare = [&](const sir::Type& type) {
            const auto shape = declarationShape(*expression->type, type);
            const auto span = shape.left >= shape.right
                                  ? std::uint64_t(shape.left) - std::uint64_t(shape.right)
                                  : std::uint64_t(shape.right) - std::uint64_t(shape.left);
            // Keep multidimensional packed selections outside the
            // existing one-dimensional VPI bit-view contract.
            if (span == type.width - 1)
                design_.foreignArguments.push_back(
                    {site, static_cast<std::uint32_t>((operands.size() - 7) / 5), shape.left,
                     shape.right, shape.scalar, shape.integer, shape.variable});
        };
        sir::Operand reference = sir::Operand::str("");
        Val offset = constant(sir::u4(64), 0);
        Val value;
        std::string spelling, kind = "value";
        using E = ast::ExpressionKind;
        if (const auto whole = expression == root && symbol ? wholeObject(*symbol) : std::string{};
            !whole.empty()) {
            kind = "object";
            spelling = whole;
            value = constant(sir::u2(1), 0);
        } else if (symbol && expression == root && isVariable(*symbol) &&
                   (isDynamicContainer(*expression->type) ||
                    expression->type->isAssociativeArray())) {
            // One of an activation or of an object: its handle tells which it is.
            kind = "container";
            spelling = symbol->kind == ast::SymbolKind::ClassProperty ? std::string(symbol->name)
                                                                      : foreignPath(*symbol);
            value = lowerExpr(*expression);
        } else if (expression != root && variable &&
                   (isAggregate(*expression->type) || isDynamicContainer(*expression->type) ||
                    expression->type->isAssociativeArray() || expression->type->isClass() ||
                    expression->type->isCHandle())) {
            // A part that is several values, or a handle: the source tells
            // which it is.
            kind = "container";
            value = constant(sir::u2(1), 0);
        } else if (symbol && !expression->type->isString() && !inObject(*expression) &&
                   // 14.13: nothing but its clocking event gives one a value.
                   symbol->kind != ast::SymbolKind::ClockVar &&
                   (isVariable(*symbol) || symbol->kind == ast::SymbolKind::Net) &&
                   (expression == root || !expressionHasSideEffects(*expression, &effects_)) &&
                   !isAggregate(*expression->type) && !isDynamicContainer(*expression->type)) {
            const auto place = placeOf(*expression, sl);
            if (place.home == Place::Home::Heap || place.home == Place::Home::Object)
                unsupported(sl, "VPI binding to this storage");
            // A member can be signed (11.8.1), and the bits at its place are not.
            value = coerce(loadPlace(place, sl), typeOf(*expression->type, sl), sl);
            const bool frame = place.kind == Place::Kind::Frame || place.kind == Place::Kind::Ref ||
                               place.home == Place::Home::Frame || place.home == Place::Home::Ref;
            if (place.leaf != 0 && frame)
                unsupported(sl, "VPI binding to a non-first aggregate ref leaf");
            std::vector<sir::Operand> target{frame ? sir::Operand::frame(place.frame)
                                                   : sir::Operand::slot(place.slot)};
            target.insert(target.end(), place.indices.begin(), place.indices.end());
            target.push_back(sir::Operand::str("foreign"));
            reference = emit(sir::Op::RefMake, sir::refType(), std::move(target), sl).op;
            if (place.kind == Place::Kind::Bits) {
                offset = constant(sir::u4(64), static_cast<std::uint64_t>(place.lsb));
                if (place.pos)
                    offset = emit(sir::Op::Add, sir::u4(64),
                                  {offset.op, coerce(*place.pos, sir::u4(64), sl).op}, sl);
            }
            if (expression->kind == E::RangeSelect && place.kind == Place::Kind::Bits &&
                !place.pos) {
                const auto& selection = expression->as<ast::RangeSelectExpression>();
                if (selection.getSelectionKind() == ast::RangeSelectionKind::Simple) {
                    const auto left = constInt(selection.left()),
                               right = constInt(selection.right());
                    if (left && right && std::abs(*left - *right) + 1 == value.type.width)
                        design_.foreignArguments.push_back(
                            {site, static_cast<std::uint32_t>((operands.size() - 7) / 5), *left,
                             *right, false, false, sir::ForeignVariableKind::None, true});
                }
            }
            if (!frame) {
                spelling = sir::reflectedName(design_, place.slot);
                kind = design_.slot(place.slot).kind == sir::SlotKind::Var ? "variable" : "net";
                // Both held and resolved whole-net writes require four-state storage.
                // One of a user-defined nettype is written whole.
                if (kind == "net" &&
                    (design_.slot(place.slot).kind == sir::SlotKind::Nettype
                         ? wholeNettype(*expression)
                         : sir::isIntegral(value.type) && sir::isFourState(value.type)))
                    kind = expression == root && design_.slot(place.slot).dims.empty() ? "net-whole"
                                                                                       : "net-part";
                noteRead(rangeOf(place));
                if (kind == "variable") noteWrite(rangeOf(place));
            } else {
                spelling = std::string(symbol->name);
                kind = "variable";
                if (expression == root && sir::isIntegral(value.type)) declare(value.type);
            }
        } else if (expression == root && symbol && symbol->kind == ast::SymbolKind::Parameter &&
                   !expression->type->isString()) {
            kind = "parameter";
            spelling = foreignPath(*symbol);
            value = lowerExpr(*actual);
        } else if (expression->kind == E::StringLiteral || literalKind(*expression) != 0) {
            kind = literalAccess(literalKind(*expression));
            value = lowerExpr(*actual);
        } else {
            // 37.42: lowering the argument into the caller would evaluate
            // it even if the application never asks for its value.
            if (expression->kind == E::Call) {
                const auto& callee = expression->as<ast::CallExpression>();
                spelling = callee.getSubroutineName();
                kind = callee.isSystemCall() ? "system-function" : "function";
            } else if (variable) {
                // One that no VPI object stands for, read as it is then.
                kind = "variable-value";
                if (symbol != nullptr && expression == root)
                    spelling = symbol->kind == ast::SymbolKind::ClockVar
                                   ? foreignPath(*symbol)
                                   : std::string(symbol->name);
            } else if (expression == root && symbol && symbol->kind == ast::SymbolKind::Parameter) {
                kind = "parameter-value";
                spelling = foreignPath(*symbol);
            } else {
                kind = expression == root ? "operation" : "select";
            }
            const auto type = typeOf(*actual->type, sl);
            if (!valued(type)) unsupported(sl, "VPI argument of this type");
            if (kind == "variable-value" && sir::isIntegral(type)) declare(type);
            const auto evaluator = waiterOf(sir::SubroutineKind::VpiArgument, *actual, "argument",
                                            actual->sourceRange.start(), false);
            value = Val{sir::Operand::subroutine(evaluator), type};
        }
        if (!valued(value.type) && kind != "container")
            unsupported(sl, "VPI argument of this type");
        operands.push_back(value.op);
        operands.push_back(std::move(reference));
        operands.push_back(offset.op);
        operands.push_back(sir::Operand::str(std::move(spelling)));
        operands.push_back(sir::Operand::str(std::move(kind)));
    }
    if (found->result.kind == sir::TypeKind::Void) {
        emitVoid(sir::Op::Syscall, std::move(operands), sl);
        return Val{{}, found->result};
    }
    return emit(sir::Op::Syscall, found->result, std::move(operands), sl);
}
}  // namespace kirimasim::front
