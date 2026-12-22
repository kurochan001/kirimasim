// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/sir/strength.h"
#include "lowerer.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include <algorithm>
namespace kirimasim::front {
namespace {
struct DeclarationShape {
    std::int64_t left = 0, right = 0;
    bool scalar = false, integer = false;
    sir::ForeignVariableKind variable = sir::ForeignVariableKind::None;
};
// The declared data type that gives a variable its VPI type (37.17, Annex
// M; VPI_SPEC.md, "Objects and iteration"). Packed structures, unions and
// arrays of more than one dimension are the logic or bit vector they are
// stored as until their members are reflected.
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
        case ast::SymbolKind::ScalarType:
        case ast::SymbolKind::PackedArrayType:
        case ast::SymbolKind::PackedStructType:
        case ast::SymbolKind::PackedUnionType: return type.isFourState() ? V::Logic : V::Bit;
        default: return V::None;
    }
}
DeclarationShape declarationShape(const ast::Type& source, sir::Type value) {
    DeclarationShape shape;
    shape.left = value.kind == sir::TypeKind::Real        ? 63
                 : value.kind == sir::TypeKind::ShortReal ? 31
                                                          : value.width - 1;
    const ast::Type* type = &source.getCanonicalType();
    while (type->kind == ast::SymbolKind::FixedSizeUnpackedArrayType)
        type = &type->as<ast::FixedSizeUnpackedArrayType>().elementType.getCanonicalType();
    shape.scalar = type->isScalar();
    if (type->kind == ast::SymbolKind::PackedArrayType) {
        const auto& array = type->as<ast::PackedArrayType>();
        shape.left = array.range.left;
        shape.right = array.range.right;
    }
    if (type->kind == ast::SymbolKind::PredefinedIntegerType) {
        const auto kind = type->as<ast::PredefinedIntegerType>().integerKind;
        shape.integer =
            kind == ast::PredefinedIntegerType::Int || kind == ast::PredefinedIntegerType::Integer;
    }
    shape.variable = variableKind(*type);
    return shape;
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
            declarations.emplace(symbol->getHierarchicalPath(),
                                 std::pair{id, loc(symbol->location)});
    for (const auto& [name, declaration] : declarations) {
        (void)name;
        const auto root = sir::physicalSlot(design_, declaration.first);
        const auto& slot = design_.slot(root);
        if (slot.kind != sir::SlotKind::Var && slot.driverOf == sir::kNone && slot.dims.empty() &&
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
        const auto& declared = symbol.getType();
        const auto type = typeOf(declared, symbol.location);
        sir::ForeignObject row;
        row.name = symbol.getHierarchicalPath();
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
        design_.foreignObjects.push_back(std::move(row));
    }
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
        // P6 M6: what SDF names exists only when the design calls
        // $sdf_annotate, so SIR without it stays as it was.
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
    std::map<std::uint32_t, const ast::Symbol*> scopes;
    for (const auto& [symbol, row] : dumpScopeRows_)
        if (!symbol->isValue()) scopes.emplace(row, symbol);
    for (std::uint32_t i = 0; i < design_.dumpScopes.size(); ++i) {
        const auto found = scopes.find(i);
        if (found == scopes.end()) continue;
        const auto& symbol = *found->second;
        const auto& scope = design_.dumpScopes[i];
        sir::ForeignObject row;
        row.name = scope.path;
        row.leafName = symbol.name;
        row.location = loc(symbol.location);
        if (scope.parent != sir::kNone) row.scope = design_.dumpScopes[scope.parent].path;
        if (symbol.kind == ast::SymbolKind::Instance)
            row.scale = timeScaleOf(symbol.as<ast::InstanceSymbol>().body);
        else if (symbol.isScope())
            row.scale = timeScaleOf(symbol.as<ast::Scope>());
        switch (scope.kind) {
            case sir::DumpScopeKind::Module: row.scopeKind = sir::ForeignScopeKind::Module; break;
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
        if (std::none_of(design_.foreignObjects.begin(), design_.foreignObjects.end(),
                         [&](const auto& existing) { return existing.name == row.name; }))
            design_.foreignObjects.push_back(std::move(row));
        if (symbol.kind == ast::SymbolKind::Instance) {
            const auto& body = symbol.as<ast::InstanceSymbol>().body;
            reflectParameters(body, scope.path, timeScaleOf(body));
        } else if (symbol.kind == ast::SymbolKind::GenerateBlock) {
            const auto& block = symbol.as<ast::Scope>();
            reflectParameters(block, scope.path, timeScaleOf(block));
        }
    }

    std::map<std::string, const ast::Symbol*> symbols;
    for (const auto& [symbol, slot] : slots_) {
        (void)slot;
        if (symbol->isValue()) symbols.emplace(symbol->getHierarchicalPath(), symbol);
    }
    for (const auto& name : design_.names) {
        const auto found = symbols.find(name.path);
        if (found == symbols.end()) continue;
        const auto& symbol = found->second->as<ast::ValueSymbol>();
        const auto& slot = design_.slot(name.slot);
        if (!sir::isIntegral(slot.type) && slot.type.kind != sir::TypeKind::Real &&
            slot.type.kind != sir::TypeKind::ShortReal)
            continue;
        sir::ForeignObject row;
        row.name = name.path;
        row.leafName = symbol.name;
        row.scope = symbol.getParentScope()->asSymbol().getHierarchicalPath();
        row.slot = name.slot;
        row.netWritable = sir::isNetWriteSlot(design_, name.slot);
        row.location = loc(symbol.location);
        row.scale = timeScaleOf(*symbol.getParentScope());
        const auto shape = declarationShape(symbol.getType(), slot.type);
        row.left = shape.left;
        row.right = shape.right;
        row.scalar = shape.scalar;
        row.integer = shape.integer;
        if (slot.kind == sir::SlotKind::Var) row.variable = shape.variable;
        design_.foreignObjects.push_back(std::move(row));
    }
}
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
    if (b_.isSub && b_.subSymbol &&
        std::none_of(design_.foreignObjects.begin(), design_.foreignObjects.end(),
                     [&](const auto& object) { return object.name == b_.scope; })) {
        sir::ForeignObject scope;
        scope.name = b_.scope;
        scope.leafName = b_.subSymbol->name;
        scope.scope = b_.subSymbol->getParentScope()->asSymbol().getHierarchicalPath();
        scope.location = loc(b_.subSymbol->location);
        scope.scale = timeScale();
        scope.scopeKind = design_.subroutine(b_.sub).kind == sir::SubroutineKind::Task
                              ? sir::ForeignScopeKind::Task
                              : sir::ForeignScopeKind::Function;
        design_.foreignObjects.push_back(std::move(scope));
    }
    const auto id = static_cast<std::uint32_t>(found - foreignRoutines_.begin());
    const auto site = foreignSites_++;
    std::vector<sir::Operand> operands{
        sir::Operand::str("$vpi.call"),
        constant(sir::u2(32), id).op,
        sir::Operand::str(std::string(name)),
        constant(sir::u2(32), site).op,
        scopeOperand(),
        constant(sir::s2(32), static_cast<std::uint64_t>(timeScale().unit)).op,
        constant(sir::s2(32), static_cast<std::uint64_t>(timeScale().precision)).op};
    for (const auto* actual : call.arguments()) {
        if (actual->kind == ast::ExpressionKind::ArbitrarySymbol)
            unsupported(actual->sourceRange.start(), "VPI scope or primitive argument");
        const ast::Expression* expression = actual;
        while (expression->kind == ast::ExpressionKind::Conversion &&
               expression->as<ast::ConversionExpression>().isImplicit())
            expression = &expression->as<ast::ConversionExpression>().operand();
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
        sir::Operand reference = sir::Operand::str("");
        Val offset = constant(sir::u4(64), 0);
        Val value;
        std::string spelling, kind = "value";
        using E = ast::ExpressionKind;
        // A container may be passed for its handle. Do not load the
        // container or expose a packed representation of a heap reference.
        if (symbol && expression == root && isVariable(*symbol) &&
            (isDynamicContainer(*expression->type) || expression->type->isString())) {
            kind = "container";
            spelling = symbol->getHierarchicalPath();
            value = constant(sir::u2(1), expression->type->isString() ? 1 : 0);
        } else if (symbol && (isVariable(*symbol) || symbol->kind == ast::SymbolKind::Net) &&
                   (expression == root || !expressionHasSideEffects(*expression, &effects_)) &&
                   !isAggregate(*expression->type) && !isDynamicContainer(*expression->type)) {
            const auto place = placeOf(*expression, sl);
            if (place.home == Place::Home::Heap || place.home == Place::Home::Object)
                unsupported(sl, "VPI binding to this storage");
            value = loadPlace(place, sl);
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
            if (!frame) {
                spelling = design_.slot(place.slot).name;
                kind = design_.slot(place.slot).kind == sir::SlotKind::Var ? "variable" : "net";
                if (kind == "net" && expression == root && design_.slot(place.slot).dims.empty())
                    kind = "net-whole";
                noteRead(rangeOf(place));
                if (kind == "variable") noteWrite(rangeOf(place));
            } else {
                spelling = std::string(symbol->name);
                kind = "variable";
                if (expression == root && sir::isIntegral(value.type)) {
                    const auto shape = declarationShape(*expression->type, value.type);
                    const auto span = shape.left >= shape.right
                                          ? std::uint64_t(shape.left) - std::uint64_t(shape.right)
                                          : std::uint64_t(shape.right) - std::uint64_t(shape.left);
                    // Keep multidimensional packed selections outside the
                    // existing one-dimensional VPI bit-view contract.
                    if (span == value.type.width - 1)
                        design_.foreignArguments.push_back(
                            {site, static_cast<std::uint32_t>((operands.size() - 7) / 5),
                             shape.left, shape.right, shape.scalar, shape.integer, shape.variable});
                }
            }
        } else if (expression == root && symbol && symbol->kind == ast::SymbolKind::Parameter) {
            kind = "parameter";
            spelling = symbol->getHierarchicalPath();
            value = lowerExpr(*actual);
        } else if (expression->kind == E::StringLiteral || expression->kind == E::IntegerLiteral ||
                   expression->kind == E::RealLiteral ||
                   expression->kind == E::UnbasedUnsizedIntegerLiteral) {
            if (expression->kind == E::StringLiteral) kind = "string-literal";
            value = lowerExpr(*actual);
        } else {
            // 37.42: lowering the argument into the caller would evaluate
            // it even if the application never asks for its value.
            if (expression->kind == E::Call) {
                const auto& callee = expression->as<ast::CallExpression>();
                spelling = callee.getSubroutineName();
                kind = callee.isSystemCall() ? "system-function" : "function";
            } else {
                kind = expression == root ? "operation" : "select";
            }
            const auto type = typeOf(*actual->type, sl);
            if (!sir::isIntegral(type) && type.kind != sir::TypeKind::Real)
                unsupported(sl, "VPI argument of this type");
            const auto evaluator = waiterOf(sir::SubroutineKind::VpiArgument, *actual, "argument",
                                            actual->sourceRange.start(), false);
            value = Val{sir::Operand::subroutine(evaluator), type};
        }
        if (!sir::isIntegral(value.type) && value.type.kind != sir::TypeKind::Real)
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
