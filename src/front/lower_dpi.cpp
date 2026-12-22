// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "elaborate.h"
#include "kirimasim/sir/dpi.h"
#include "lowerer.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/syntax/AllSyntax.h"
#include <expected>

namespace kirimasim::front {
namespace {
char dpiTypeCode(const ast::Type& formal) {
    const auto& canonical = formal.getCanonicalType();
    const auto& type =
        canonical.isEnum() ? canonical.as<ast::EnumType>().baseType.getCanonicalType() : canonical;
    if (type.isVoid()) return 'v';
    if (type.isString()) return 's';
    if (type.isCHandle()) return 'p';
    if (type.isScalar()) return type.isFourState() ? 'l' : 'b';
    if (type.isPackedArray() || type.kind == ast::SymbolKind::PackedStructType ||
        type.isPackedUnion())
        return type.isFourState() ? 'L' : 'B';
    if (type.isFloating())
        return type.as<ast::FloatingType>().floatKind == ast::FloatingType::ShortReal ? 'f' : 'd';
    if (type.kind == ast::SymbolKind::PredefinedIntegerType) {
        switch (type.as<ast::PredefinedIntegerType>().integerKind) {
            case ast::PredefinedIntegerType::Byte: return type.isSigned() ? 'c' : 'C';
            case ast::PredefinedIntegerType::ShortInt: return type.isSigned() ? 'h' : 'H';
            case ast::PredefinedIntegerType::Int: return type.isSigned() ? 'i' : 'I';
            case ast::PredefinedIntegerType::LongInt: return type.isSigned() ? 'j' : 'J';
            case ast::PredefinedIntegerType::Integer:
            case ast::PredefinedIntegerType::Time: return 'L';
            default: break;
        }
    }
    return 0;
}

std::expected<std::string, std::string_view>
exportSignature(const ast::Compilation::DPIExport& item) {
    const auto& sub = *item.subroutine;
    const bool task = sub.subroutineKind == ast::SubroutineKind::Task;
    if (item.syntax->specString.valueText() != "DPI-C" ||
        (!task && sub.subroutineKind != ast::SubroutineKind::Function))
        return std::unexpected("this DPI export declaration");
    const char result = task ? 'T' : dpiTypeCode(sub.getReturnType());
    if (!result || result == 'B' || result == 'L')
        return std::unexpected("this DPI-C function export result");
    std::string signature(1, result);
    for (auto* arg : sub.getArguments()) {
        const char code = dpiTypeCode(arg->getType());
        if (!code || code == 'v') return std::unexpected("this DPI-C export argument");
        switch (arg->direction) {
            case ast::ArgumentDirection::In: signature += 'i'; break;
            case ast::ArgumentDirection::Out: signature += 'o'; break;
            case ast::ArgumentDirection::InOut: signature += 'm'; break;
            default: return std::unexpected("this DPI-C export argument direction");
        }
        signature += code;
    }
    return signature;
}
}  // namespace

DpiExports discoverDpiExports(ast::Compilation& compilation) {
    // Slang resolves export names when collecting semantic diagnostics.
    // System calls may still depend on registrations made by this library.
    (void)compilation.getAllDiagnostics();
    DpiExports entries;
    for (const auto& item : compilation.getDPIExports()) {
        const auto signature = exportSignature(item);
        if (!signature || !sir::validDpiLinkageName(item.cIdentifier)) return {};
        const auto [it, inserted] = entries.emplace(item.cIdentifier, *signature);
        if (!inserted && it->second != *signature) return {};
    }
    return entries;
}

void Lowerer::lowerDpiExports(const ast::RootSymbol& root) {
    for (const auto& item : root.getCompilation().getDPIExports()) {
        const auto& sub = *item.subroutine;
        const auto at = item.syntax->name.location();
        auto signature = exportSignature(item);
        if (!signature) unsupported(at, signature.error());
        const auto id = subroutineOf(sub, at);
        auto& body = design_.subroutine(id);
        const auto& owner = sub.getParentScope()->asSymbol();
        body.dpiExport = item.cIdentifier;
        body.dpiScope = owner.kind == ast::SymbolKind::Package ? std::string(owner.name)
                        : owner.kind == ast::SymbolKind::CompilationUnit
                            ? "$unit"
                            : owner.getHierarchicalPath();
        body.dpiSignature = std::move(*signature);
        foreignEnabled_ = true;
    }
}

std::string Lowerer::dpiSignature(const ast::SubroutineSymbol& sub) {
    if (!sub.flags.has(ast::MethodFlags::DPIImport)) return {};
    const auto& decl = sub.getSyntax()->as<slang::syntax::DPIImportSyntax>();
    const bool canonical = decl.specString.valueText() == "DPI-C";
    const bool task = sub.subroutineKind == ast::SubroutineKind::Task;
    if (task && !canonical) return {};
    const char result = task ? 'T' : dpiTypeCode(sub.getReturnType());
    if (!result || result == 'B' || result == 'L') return {};
    std::string signature(1, result);
    for (const auto* arg : sub.getArguments()) {
        const ast::Type* element = &arg->getType().getCanonicalType();
        bool open = false;
        while (const auto* dim = element->as_if<ast::DPIOpenArrayType>()) {
            if (dim->isPacked) return {};
            open = true;
            element = &dim->elementType.getCanonicalType();
        }
        std::vector<sir::ArrayDim> dims;
        element = &arrayElement(*element, dims);
        const bool fixed = !dims.empty();
        if (fixed && (open || !canonical)) return {};
        const char code = dpiTypeCode(*element);
        if ((open || fixed) && (code == 's' || code == 'p')) return {};
        // The opaque packed buffer of a "DPI" function import uses
        // the same words as DPI-C here (H.14.2, RUNTIME_ABI).
        if (!code || code == 'v') return {};
        switch (arg->direction) {
            case ast::ArgumentDirection::In: signature += fixed ? 'r' : open ? 'I' : 'i'; break;
            case ast::ArgumentDirection::Out: signature += fixed ? 'w' : open ? 'O' : 'o'; break;
            case ast::ArgumentDirection::InOut: signature += fixed ? 'u' : open ? 'M' : 'm'; break;
            default: return {};
        }
        signature += code;
    }
    return signature;
}

Val Lowerer::lowerDpiCall(const ast::CallExpression& call, const ast::SubroutineSymbol& sub,
                          std::string signature) {
    using sir::Op;
    using sir::Operand;
    const auto sl = call.sourceRange.start();
    const auto& decl = sub.getSyntax()->as<slang::syntax::DPIImportSyntax>();
    const auto name = decl.c_identifier ? decl.c_identifier.valueText() : sub.name;
    std::vector<Operand> ops{Operand::str("$dpi.call"), Operand::str(std::string(name)),
                             Operand::str(std::move(signature))};
    struct CopyBack {
        const ast::Expression& actual;
        sir::Type type;
        sir::FrameVarId frame;
        std::optional<ArrayTarget> array;
        std::optional<Place> container = std::nullopt;
    };
    std::vector<CopyBack> outputs;
    const auto args = call.arguments();
    const auto formals = sub.getArguments();
    for (std::size_t i = 0; i < args.size(); ++i) {
        const char direction = ops[2].text[2 * i + 1];
        if (sir::isDpiArray(direction)) {
            const auto dir = sir::dpiDirection(direction);
            const auto& actual = dir == 'i' ? *args[i] : *outputPlace(args[i]);
            if (!sir::isFixedDpiArray(direction) && isDynamicContainer(*actual.type)) {
                // 7.7 excludes output at elaboration. Capture the inout
                // destination once before evaluating the next argument.
                const auto type = typeOf(*actual.type, sl);
                const auto& row = design_.typeEntry(type.detail);
                if (row.fixedRow || sir::isContainer(row.value))
                    unsupported(sl, "DPI-C open array of nested containers or fixed rows");
                const auto frame = newFrameVar(type);
                std::optional<Place> place;
                if (dir != 'i') place = placeOf(actual, sl);
                const auto value = place ? loadPlace(*place, sl) : lowerExpr(actual);
                emitVoid(Op::Fstore, {Operand::frame(frame), snapshotValue(value, sl).op}, sl);
                if (place) outputs.push_back({actual, type, frame, std::nullopt, std::move(place)});
                ops.push_back(Operand::frame(frame));
                continue;
            }
            const auto target = arrayTarget(actual);
            if (!target && sir::isFixedDpiArray(direction) &&
                (dir == 'i' || isDynamicContainer(*actual.type))) {
                // A fully sized import uses the formal layout (35.6.1.1).
                // Use the ordinary assignment path for a run-time source
                // length, including the size check in 7.6.
                const auto& formal = formals[i]->getType();
                std::vector<sir::ArrayDim> dims;
                const auto element = typeOf(arrayElement(formal, dims), sl);
                if (dims.size() != 1)
                    unsupported(sl, "DPI-C fixed array conversion of another rank");
                const auto frame = newFrameVar(element);
                frameVar(frame).dims = dims;
                if (dir != 'o') {
                    Storage temp;
                    temp.frame = true;
                    temp.var = frame;
                    Stores stores;
                    assignAggregate(temp, formal, actual, stores, sl);
                    flushStores(stores, false, sl);
                }
                if (dir != 'i') {
                    const auto type = typeOf(*actual.type, sl);
                    const auto& row = design_.typeEntry(type.detail);
                    if (row.fixedRow || sir::isContainer(row.value))
                        unsupported(sl, "DPI-C fixed array with a nested target");
                    outputs.push_back({actual, type, frame, std::nullopt});
                }
                ops.push_back(Operand::frame(frame));
                continue;
            }
            if (!target)
                unsupported(sl, sir::isFixedDpiArray(direction)
                                    ? "DPI-C fixed array actual without fixed unpacked storage"
                                    : "DPI-C open array actual without fixed unpacked storage");
            const auto base = baseOf(*target);
            const auto& dims = dimsOf(base);
            // The copy walks both arrays in declaration order. The buffer
            // uses the ranges of the formal for sized dimensions (H.7.6).
            std::vector<sir::ArrayDim> shape;
            auto type = elemTypeOf(base);
            if (sir::isFixedDpiArray(direction)) {
                type = typeOf(arrayElement(formals[i]->getType(), shape), sl);
                if (target->indices.size() + shape.size() != dims.size())
                    unsupported(sl, "DPI-C fixed array actual of another rank");
            } else {
                shape.assign(dims.begin() + target->indices.size(), dims.end());
            }
            const auto frame = newFrameVar(type);
            frameVar(frame).dims = shape;
            const ArrayBase temp{Place::Home::Frame, frame};
            if (dir != 'o') {
                Stores stores;
                copyArray(temp, {}, base, target->indices, stores, sl);
                flushStores(stores, false, sl);
            }
            if (dir != 'i') outputs.push_back({actual, type, frame, target});
            ops.push_back(Operand::frame(frame));
            continue;
        }
        const auto type = typeOf(formals[i]->getType(), sl);
        if (formals[i]->direction == ast::ArgumentDirection::In) {
            ops.push_back(coerce(lowerExpr(*args[i]), type, sl).op);
        } else {
            const auto frame = newFrameVar(type);
            const auto& actual = *outputPlace(args[i]);
            if (formals[i]->direction == ast::ArgumentDirection::InOut) {
                const auto input = coerce(lowerExpr(actual), type, sl);
                emitVoid(Op::Fstore, {Operand::frame(frame), input.op}, sl);
            }
            outputs.push_back({actual, type, frame, std::nullopt});
            ops.push_back(Operand::frame(frame));
        }
    }
    if (sub.flags.has(ast::MethodFlags::DPIContext)) {
        foreignEnabled_ = true;
        const auto& owner = sub.getParentScope()->asSymbol();
        // An instance's scope is a name of the hierarchy; a package's and
        // the compilation unit's are not (SIR_SPEC.md 2, "name").
        if (owner.kind == ast::SymbolKind::Package)
            ops.push_back(Operand::str(std::string(owner.name)));
        else if (owner.kind == ast::SymbolKind::CompilationUnit)
            ops.push_back(Operand::str("$unit"));
        else
            ops.push_back(Operand::name(owner.getHierarchicalPath()));
    }
    Val result{Operand::temp(sir::TempId{0}), sir::voidType()};
    if (sub.subroutineKind == ast::SubroutineKind::Task &&
        sub.flags.has(ast::MethodFlags::DPIContext) &&
        hasWaitingDpiExport(sub.getParentScope()->getCompilation())) {
        const auto cont = newBlock();
        ops.push_back(Operand::block(cont));
        terminate(Op::WaitDpi, std::move(ops), sl);
        setBlock(cont);
    } else if (sub.getReturnType().isVoid())
        emitVoid(Op::Syscall, std::move(ops), sl);
    else
        result = emit(Op::Syscall, typeOf(sub.getReturnType(), sl), std::move(ops), sl);
    for (const auto& output : outputs) {
        if (output.array) {
            Stores stores;
            copyArray(baseOf(*output.array), output.array->indices,
                      {Place::Home::Frame, output.frame}, {}, stores, sl);
            flushStores(stores, false, sl);
            continue;
        }
        if (!frameVar(output.frame).dims.empty()) {
            // Copy a fixed formal to a queue or dynamic array in
            // declaration order. An output can start out empty.
            std::vector<Val> values;
            arrayValues({Place::Home::Frame, output.frame}, {}, values, sl);
            const auto element = design_.typeEntry(output.type.detail).value;
            std::vector<Operand> items;
            items.reserve(values.size());
            for (const auto& value : values)
                items.push_back(coerce(value, element, sl).op);
            const auto copy = emit(Op::ContainerPack, output.type, std::move(items), sl);
            lowerStore(output.actual, copy, false, sl);
            continue;
        }
        const auto v = emit(Op::Fload, output.type, {Operand::frame(output.frame)}, sl);
        if (output.container)
            storePlace(*output.container, v, false, sl);
        else
            lowerStore(output.actual, coerce(v, typeOf(*output.actual.type, sl), sl), false, sl);
    }
    return result;
}
}  // namespace kirimasim::front
