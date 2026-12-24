// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "builder.h"

#include <charconv>
#include <set>
#include <utility>

#include "slang/ast/Compilation.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/ValuePath.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/BlockSymbols.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/CompilationUnitSymbols.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/ParameterSymbols.h"
#include "slang/ast/symbols/PortSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/syntax/AllSyntax.h"
#include "slang/text/SourceManager.h"

namespace kirimasim::introspect {
namespace {
using namespace slang;
using namespace slang::ast;

std::string direction(ArgumentDirection value) {
    switch (value) {
        case ArgumentDirection::In: return "input";
        case ArgumentDirection::Out: return "output";
        case ArgumentDirection::InOut: return "inout";
        case ArgumentDirection::Ref: return "ref";
    }
    return {};
}

TypeSpec copyType(const Type& type) {
    TypeSpec result;
    result.text = type.toString();
    if (const auto width = type.getBitstreamWidth()) result.size = width;
    const Type* current = &type;
    const Type* element = &type;
    for (;;) {
        if (result.alias.empty() && current->kind == SymbolKind::TypeAlias)
            result.alias = current->name;
        const auto& canonical = current->getCanonicalType();
        if (canonical.kind == SymbolKind::FixedSizeUnpackedArrayType) {
            const auto& array = canonical.as<FixedSizeUnpackedArrayType>();
            result.unpacked.push_back({array.range.left, array.range.right});
            current = element = &array.elementType;
        } else if (canonical.kind == SymbolKind::PackedArrayType) {
            const auto& array = canonical.as<PackedArrayType>();
            result.packed.push_back({array.range.left, array.range.right});
            current = &array.elementType;
        } else {
            if (canonical.isIntegral()) {
                result.signedness = element->isSigned();
                result.fourState = element->isFourState();
            }
            return result;
        }
    }
}

std::string sourceText(SourceRange range, const SourceManager& manager) {
    const auto start = range.start(), end = range.end();
    if (!start || !end || start.buffer() != end.buffer() || start.offset() >= end.offset())
        return {};
    const auto source = manager.getSourceText(start.buffer());
    if (end.offset() > source.size()) return {};
    return std::string(source.substr(start.offset(), end.offset() - start.offset()));
}

std::optional<Connection> highConnection(const PortConnection* port, const SourceManager& manager,
                                         bool fromPart = false) {
    const auto* expr = port ? port->getExpression() : nullptr;
    if (!expr) return std::nullopt;
    if (expr->kind == ExpressionKind::Assignment) expr = &expr->as<AssignmentExpression>().left();
    for (;;) {
        if (expr->kind == ExpressionKind::Conversion &&
            expr->as<ConversionExpression>().isImplicit())
            expr = &expr->as<ConversionExpression>().operand();
        else if (fromPart && !expr->syntax && expr->kind == ExpressionKind::ElementSelect)
            expr = &expr->as<ElementSelectExpression>().value();
        else if (fromPart && !expr->syntax && expr->kind == ExpressionKind::RangeSelect)
            expr = &expr->as<RangeSelectExpression>().value();
        else
            break;
    }
    Connection result{sourceText(expr->sourceRange, manager), {}};
    if (expr->kind == ExpressionKind::NamedValue || expr->kind == ExpressionKind::HierarchicalValue)
        if (const auto* target = expr->getSymbolReference()) {
            result.object = target->getHierarchicalPath();
            // An implicit connection has a source range for the port
            // syntax (possibly .*), but no source expression.
            if (!expr->syntax || result.text.empty()) result.text = target->name;
        }
    if (result.text.empty()) return std::nullopt;
    return result;
}

// For an interface array slang remaps the indices to the port's range
// using temporary array symbols. The elements still belong to the actual
// declaration. Follow their scopes back to the connected array or subarray.
std::string interfacePath(const Symbol& target) {
    const auto* element = &target;
    std::size_t dimensions = 0;
    while (element->kind == SymbolKind::InstanceArray) {
        const auto& array = element->as<InstanceArraySymbol>();
        if (array.elements.empty()) return {};
        element = array.elements.front();
        ++dimensions;
    }
    for (std::size_t i = 0; i < dimensions; ++i) {
        const auto* parent = element->getParentScope();
        if (!parent) return {};
        element = &parent->asSymbol();
    }
    return element->getHierarchicalPath();
}

// Text expanded from a macro is placed at the outermost invocation, as in SIR.
std::optional<Position> position(slang::SourceLocation location, const SourceManager& manager) {
    if (!location) return std::nullopt;
    location = manager.getFullyExpandedLoc(location);
    return Position{std::string(manager.getFileName(location)), manager.getLineNumber(location),
                    manager.getColumnNumber(location)};
}

// INTROSPECTION_SPEC 2. slang places a port of a non-ANSI header at its
// declaration in the body, also when the header names it or only gives an
// expression. Such a header has one entry for each port, empty ones included.
slang::SourceLocation portLocation(const InstanceSymbol& instance, const Symbol& port,
                                   size_t index) {
    const auto* syntax = instance.getDefinition().getSyntax();
    const auto* module = syntax ? syntax->as_if<syntax::ModuleDeclarationSyntax>() : nullptr;
    const auto* list = module && module->header->ports
                           ? module->header->ports->as_if<syntax::NonAnsiPortListSyntax>()
                           : nullptr;
    if (!list || index >= list->ports.size()) return port.location;
    const auto& entry = *list->ports[index];
    if (const auto* named = entry.as_if<syntax::ExplicitNonAnsiPortSyntax>())
        return named->name.location();
    return port.name.empty() ? entry.getFirstToken().location() : port.location;
}

Port copyPort(const InstanceSymbol& instance, const Symbol& symbol, const SourceManager& manager,
              std::optional<size_t> index) {
    Port result;
    result.name = symbol.name;
    result.kind = "null";
    if (symbol.kind != SymbolKind::Port || !symbol.as<PortSymbol>().isNullPort)
        result.position =
            position(index ? portLocation(instance, symbol, *index) : symbol.location, manager);
    switch (symbol.kind) {
        case SymbolKind::Port: {
            const auto& port = symbol.as<PortSymbol>();
            if (port.isNullPort) return result;
            result.kind = "data";
            result.direction = direction(port.direction);
            result.type = copyType(port.getType());
            if (const auto* expr = port.getInternalExpr()) {
                result.lowKind = "expression";
                result.low = sourceText(expr->sourceRange, manager);
                EvalContext context(instance.body);
                const ValuePath path(*expr, context);
                if (const auto* root = path.rootSymbol(); root && path.isFullyStatic())
                    result.internal = Selection{root->getHierarchicalPath(), path.lspBounds.first,
                                                path.lspBounds.second - path.lspBounds.first + 1};
                if (result.low.empty() && port.getSyntax())
                    result.low = sourceText(port.getSyntax()->sourceRange(), manager);
            } else if (port.internalSymbol) {
                result.lowKind = port.isNetPort() ? "net" : "variable";
                result.low = port.internalSymbol->getHierarchicalPath();
            }
            if (index) result.high = highConnection(instance.getPortConnection(port), manager);
            break;
        }
        case SymbolKind::MultiPort: {
            const auto& port = symbol.as<MultiPortSymbol>();
            result.kind = "multi";
            result.direction = direction(port.direction);
            result.type = copyType(port.getType());
            for (const auto* part : port.ports) {
                result.parts.push_back(copyPort(instance, *part, manager, std::nullopt));
                if (!result.high)
                    result.high = highConnection(instance.getPortConnection(*part), manager, true);
            }
            if (const auto* syntax = symbol.getSyntax()) {
                result.lowKind = "expression";
                result.low = sourceText(syntax->sourceRange(), manager);
            }
            break;
        }
        case SymbolKind::InterfacePort: {
            const auto& port = symbol.as<InterfacePortSymbol>();
            result.kind = "interface";
            const auto [target, modport] = port.getConnection();
            if (target) result.interfacePath = interfacePath(*target);
            result.modport = modport ? modport->name : port.modport;
            if (const auto dims = port.getDeclaredRange())
                for (const auto& range : *dims)
                    result.interfaceRanges.push_back({range.left, range.right});
            break;
        }
        default: break;
    }
    return result;
}

std::string realText(auto value) {
    char buffer[64];
    const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (error != std::errc()) return {};
    return std::string(buffer, end);
}

Parameter copyParameter(const ParameterSymbolBase& source) {
    Parameter result;
    const auto& symbol = source.symbol;
    result.name = symbol.name;
    result.path = symbol.getHierarchicalPath();
    result.local = source.isLocalParam();
    if (symbol.kind == SymbolKind::TypeParameter) {
        const auto& parameter = symbol.as<TypeParameterSymbol>();
        result.origin = parameter.isOverridden() ? "assignment" : "none";
        result.type = copyType(parameter.targetType.getType());
        return result;
    }
    const auto& parameter = symbol.as<ParameterSymbol>();
    result.origin = parameter.isOverridden() ? "assignment" : "none";
    const auto& value = parameter.getValue();
    if (value.isInteger()) {
        result.constantKind = "integral";
        const auto& integer = value.integer();
        for (auto bit = integer.getBitWidth(); bit != 0; --bit)
            result.value += integer[static_cast<int32_t>(bit - 1)].toChar();
        if (!integer.hasUnknown())
            result.knownDecimal = integer.toString(LiteralBase::Decimal, false);
    } else if (value.isReal() || value.isShortReal()) {
        result.constantKind = "real";
        result.value = value.isReal() ? realText(value.real().v) : realText(value.shortReal().v);
    } else if (value.isString()) {
        result.constantKind = "string";
        result.value = value.str();
    } else {
        result.constantKind = "other";
        result.value = value.toString();
    }
    return result;
}

void walk(const Symbol& symbol, std::optional<std::size_t> parent, std::vector<Instance>& model,
          std::set<std::string>& overrides) {
    switch (symbol.kind) {
        case SymbolKind::Instance: {
            const auto& instance = symbol.as<InstanceSymbol>();
            const auto& definition = instance.getDefinition();
            const auto& manager = *instance.body.getCompilation().getSourceManager();
            Instance row;
            row.path = instance.getHierarchicalPath();
            row.definition = definition.name;
            row.kind = instance.isModule()      ? "module"
                       : instance.isInterface() ? "interface"
                                                : "program";
            if (definition.location)
                row.location = SourceLocation{std::string(manager.getFileName(definition.location)),
                                              manager.getLineNumber(definition.location)};
            if (parent) row.position = position(instance.location, manager);
            row.library = definition.sourceLibrary.name;
            if (definition.timeScale) row.timescale = definition.timeScale->toString();
            row.fromBind = instance.body.flags.has(InstanceFlags::FromBind);
            row.boundAncestor = instance.body.flags.has(InstanceFlags::ParentFromBind);
            row.parent = parent;
            for (const auto* port : instance.body.getPortList())
                row.ports.push_back(copyPort(instance, *port, manager, row.ports.size()));
            for (const auto* parameter : instance.body.getParameters())
                row.parameters.push_back(copyParameter(*parameter));
            const auto index = model.size();
            model.push_back(std::move(row));
            for (const auto& child : instance.body.members())
                walk(child, index, model, overrides);
            break;
        }
        case SymbolKind::InstanceArray: {
            const auto& array = symbol.as<InstanceArraySymbol>();
            const auto range = array.range;
            // slang indexes elements from the lower bound. Walk the declared
            // range from its left end, including for multidimensional arrays.
            const auto step = range.isDescending() ? -1 : 1;
            for (std::int64_t index = range.left;; index += step) {
                walk(*array.elements[static_cast<std::size_t>(index - range.lower())], parent,
                     model, overrides);
                if (index == range.right) break;
            }
            break;
        }
        case SymbolKind::PrimitiveInstance:
            // `tran`, `tranif0`, `rtranif1` and the others of their kind.
            if (const auto& type = symbol.as<PrimitiveInstanceSymbol>().primitiveType;
                parent && type.primitiveKind != PrimitiveSymbol::UserDefined &&
                type.name.contains("tran"))
                ++model[*parent].switches;
            break;
        case SymbolKind::GenerateBlock: {
            const auto& block = symbol.as<GenerateBlockSymbol>();
            if (!block.isUninstantiated)
                for (const auto& child : block.members())
                    walk(child, parent, model, overrides);
            break;
        }
        case SymbolKind::GenerateBlockArray:
            for (const auto* child : symbol.as<GenerateBlockArraySymbol>().entries)
                walk(*child, parent, model, overrides);
            break;
        case SymbolKind::DefParam:
            if (const auto* target = symbol.as<DefParamSymbol>().getTarget())
                overrides.insert(target->getHierarchicalPath());
            break;
        default: break;
    }
}

using Signals = decltype(Design::signals);

void collectSignals(const Scope& scope, const SourceManager& manager, Signals& signals,
                    bool inBlock = false) {
    for (const auto& member : scope.members()) {
        switch (member.kind) {
            case SymbolKind::Variable:
            case SymbolKind::FormalArgument:
            case SymbolKind::Net: {
                Signal signal{.position = position(member.location, manager), .inBlock = inBlock};
                const auto type = copyType(member.as<ValueSymbol>().getType());
                if (type.packed.size() == 1 && type.size) {
                    const auto [left, right] = type.packed.front();
                    if (static_cast<std::uint64_t>(std::abs(left - right)) + 1 == *type.size)
                        signal.range = type.packed.front();
                }
                signals.emplace(member.getHierarchicalPath(), std::move(signal));
                break;
            }
            case SymbolKind::Parameter:
            case SymbolKind::ClassProperty:
            case SymbolKind::ClockVar:
                signals.emplace(member.getHierarchicalPath(),
                                Signal{.position = position(member.location, manager)});
                break;
            case SymbolKind::ClockingBlock:
                signals.emplace(member.getHierarchicalPath(),
                                Signal{.position = position(member.location, manager)});
                collectSignals(member.as<Scope>(), manager, signals);
                break;
            case SymbolKind::Instance:
                collectSignals(member.as<InstanceSymbol>().body, manager, signals);
                break;
            case SymbolKind::GenerateBlock:
                if (member.as<GenerateBlockSymbol>().isUninstantiated) break;
                [[fallthrough]];
            case SymbolKind::ClassType:
            case SymbolKind::GenerateBlockArray:
            case SymbolKind::InstanceArray:
            case SymbolKind::Subroutine:
                collectSignals(member.as<Scope>(), manager, signals);
                break;
            case SymbolKind::StatementBlock:
                collectSignals(member.as<Scope>(), manager, signals, true);
                break;
            case SymbolKind::GenericClassDef:
                for (const auto* type : member.as<GenericClassDefSymbol>().specializations())
                    collectSignals(type->getCanonicalType().as<ClassType>(), manager, signals);
                break;
            default: break;
        }
    }
}

}  // namespace

Design build(slang::ast::Compilation& compilation, bool signals) {
    Design result;
    std::set<std::string> overrides;
    for (const auto* top : compilation.getRoot().topInstances)
        walk(*top, {}, result.instances, overrides);

    // A defparam can follow its target and need not set isOverridden().
    // Match the elaborated target, including its instance, after the walk.
    if (!overrides.empty()) {
        for (auto& instance : result.instances)
            for (auto& parameter : instance.parameters)
                if (overrides.contains(parameter.path)) parameter.origin = "defparam";
    }
    if (signals) {
        const auto& manager = *compilation.getSourceManager();
        for (const auto* package : compilation.getPackages())
            collectSignals(*package, manager, result.signals);
        for (const auto* unit : compilation.getCompilationUnits()) {
            Signals own;
            collectSignals(*unit, manager, own);
            // SIR numbers the units by their first use. A name that two of them
            // declare stays without a position.
            for (auto& [name, signal] : own) {
                const auto [at, added] = result.signals.emplace("$unit::" + name, signal);
                if (!added) at->second = {};
            }
            result.signals.merge(own);
        }
        for (const auto* top : compilation.getRoot().topInstances)
            collectSignals(top->body, manager, result.signals);
    }
    return result;
}

}  // namespace kirimasim::introspect
