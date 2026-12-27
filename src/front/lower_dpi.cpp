// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "base_type.h"
#include "elaborate.h"
#include "kirimasim/sir/dpi.h"
#include "lowerer.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/syntax/AllSyntax.h"
#include <algorithm>
#include <expected>
#include <ranges>

namespace kirimasim::front {
namespace {
char dpiTypeCode(const ast::Type& formal) {
    const auto& type = baseType(formal);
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

/// A type as a signature writes it (SIR_SPEC.md, "DPI-C scalar function
/// calls"): a code, or the members of an unpacked structure. Empty for a
/// type that no formal can have (35.5.6).
std::string dpiType(const ast::Type& formal) {
    const auto* structure = formal.getCanonicalType().as_if<ast::UnpackedStructType>();
    if (structure == nullptr) {
        const char code = dpiTypeCode(formal);
        return code == 0 || code == 'v' ? std::string{} : std::string(1, code);
    }
    std::string text = "(";
    for (const auto* field : structure->fields) {
        std::vector<sir::ArrayDim> dims;
        const auto member = dpiType(arrayElement(field->getType(), dims));
        if (member.empty()) return {};
        text.append(dims.size(), '[');
        text += member;
    }
    return text + ")";
}

/// The type of a formal without its unpacked dimensions, and these: the
/// ranges of the sized ones (35.5.6.1).
struct DpiShape {
    const ast::Type* element = nullptr;
    std::vector<std::optional<sir::ArrayDim>> dims;
    bool openPacked = false;
    bool open() const {
        return openPacked || std::ranges::any_of(dims, [](const auto& d) { return !d; });
    }
};

DpiShape dpiShape(const ast::Type& formal) {
    DpiShape shape{&formal.getCanonicalType(), {}};
    while (true) {
        if (const auto* open = shape.element->as_if<ast::DPIOpenArrayType>()) {
            shape.openPacked = open->isPacked;
            if (!open->isPacked) shape.dims.emplace_back();
            shape.element = &open->elementType.getCanonicalType();
        } else if (const auto* sized = shape.element->as_if<ast::FixedSizeUnpackedArrayType>()) {
            shape.dims.emplace_back(sir::ArrayDim{sized->range.left, sized->range.right});
            shape.element = &sized->elementType.getCanonicalType();
        } else {
            return shape;
        }
    }
}

/// The direction code of a formal, by its shape.
char dpiDirectionOf(ast::ArgumentDirection direction, const DpiShape& shape) {
    const std::string_view codes = shape.open() ? "IOM" : shape.dims.empty() ? "iom" : "rwu";
    switch (direction) {
        case ast::ArgumentDirection::In: return codes[0];
        case ast::ArgumentDirection::Out: return codes[1];
        case ast::ArgumentDirection::InOut: return codes[2];
        default: return 0;
    }
}

/// A formal in a signature, or nothing for one that no signature has.
std::optional<std::string> dpiFormal(const ast::FormalArgumentSymbol& formal) {
    const auto shape = dpiShape(formal.getType());
    const char direction = dpiDirectionOf(formal.direction, shape);
    auto type = dpiType(*shape.element);
    if (shape.openPacked && !type.empty()) type = shape.element->isFourState() ? "Q" : "P";
    if (direction == 0 || type.empty()) return std::nullopt;
    return direction + type;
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
        const auto formal = dpiFormal(*arg);
        if (!formal) return std::unexpected("this DPI-C export argument");
        signature += *formal;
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
        // The opaque packed buffer of a "DPI" function import uses
        // the same words as DPI-C here (H.14.2, RUNTIME_ABI).
        const auto formal = dpiFormal(*arg);
        if (!formal) return {};
        const auto shape = dpiShape(arg->getType());
        if (!canonical && !shape.dims.empty() && !shape.open()) return {};
        signature += *formal;
    }
    return signature;
}

// The type of the variables that hold an actual during the call: the
// formal's, with the sizes that it leaves open from the actual (35.5.6.1).
const ast::Type* Lowerer::dpiHeldType(const ast::Type& formal, const ast::Type& actual,
                                      slang::SourceLocation sl) {
    const auto shape = dpiShape(formal);
    if (!shape.open()) return &formal;
    std::vector<slang::ConstantRange> ranges;
    const auto* given = &actual.getCanonicalType();
    for (const auto& dim : shape.dims) {
        const auto* array = given->as_if<ast::FixedSizeUnpackedArrayType>();
        if (array == nullptr)
            unsupported(sl, "DPI-C open array of " + std::string(given->isUnpackedArray()
                                                                     ? "an array of this kind"
                                                                     : "another rank"));
        ranges.push_back(dim ? slang::ConstantRange{static_cast<std::int32_t>(dim->left),
                                                    static_cast<std::int32_t>(dim->right)}
                             : array->range);
        given = &array->elementType.getCanonicalType();
    }
    auto& compilation = root_->getCompilation();
    const auto* type = shape.element;
    if (shape.openPacked) {
        auto flags = given->getIntegralFlags() & ~slang::bitmask{ast::IntegralFlags::FourState};
        if (shape.element->isFourState()) flags |= ast::IntegralFlags::FourState;
        type = &compilation.getType(given->getBitWidth(), flags);
    }
    for (const auto& range : ranges | std::views::reverse)
        type = compilation.emplace<ast::FixedSizeUnpackedArrayType>(
            *type, range, type->getSelectableWidth() * range.width(),
            type->getBitstreamWidth() * range.width());
    return type;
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
        /// The type that the frame variables from `frame` on hold a value of.
        const ast::Type* aggregate = nullptr;
    };
    std::vector<CopyBack> outputs;
    const auto args = call.arguments();
    const auto formals = sub.getArguments();
    for (std::size_t i = 0; i < args.size(); ++i) {
        const auto& formal = formals[i]->getType();
        const auto shape = dpiShape(formal);
        const char direction = dpiDirectionOf(formals[i]->direction, shape);
        const char code = dpiTypeCode(*shape.element);
        const auto dir = sir::dpiDirection(direction);
        const auto& actual = dir == 'i' ? *args[i] : *outputPlace(args[i]);
        if (shape.dims.empty() && code != 0) {
            // A single value. C has a vector of any width through a handle,
            // so it is in a variable though it is an input.
            const auto type = typeOf(*dpiHeldType(formal, *actual.type, sl), sl);
            if (dir == 'i' && !shape.open()) {
                ops.push_back(coerce(lowerExpr(actual), type, sl).op);
                continue;
            }
            const auto frame = newFrameVar(type);
            if (dir != 'o') {
                const auto input = coerce(lowerExpr(actual), type, sl);
                emitVoid(Op::Fstore, {Operand::frame(frame), input.op}, sl);
            }
            if (dir != 'i') outputs.push_back({actual, type, frame, std::nullopt});
            ops.push_back(Operand::frame(frame));
            continue;
        }
        // An array whose actual has a frame of the same dimensions, or is a
        // container that takes the place of one: of values that are no
        // structures, all its dimensions sized or all open.
        const bool plain =
            code != 0 &&
            std::ranges::all_of(
                shape.dims,
                [&](const auto& d) { return d.has_value() == shape.dims.front().has_value(); }) &&
            !(shape.openPacked && shape.dims.front());
        if (plain && isDynamicContainer(*actual.type)) {
            if (shape.open()) {
                // 7.7 excludes output at elaboration. Capture the inout
                // destination once before evaluating the next argument.
                const auto type = typeOf(*actual.type, sl);
                const auto& row = design_.typeEntry(type.detail);
                if (row.fixedRow || sir::isContainer(row.value))
                    unsupported(sl, "DPI-C open array of nested containers or fixed rows");
                if (shape.openPacked && sir::isFourState(row.value) != shape.element->isFourState())
                    unsupported(sl, "DPI-C open array of a container of other states");
                const auto frame = newFrameVar(type);
                std::optional<Place> place;
                if (dir != 'i') place = placeOf(actual, sl);
                const auto value = place ? loadPlace(*place, sl) : lowerExpr(actual);
                emitVoid(Op::Fstore, {Operand::frame(frame), snapshotValue(value, sl).op}, sl);
                if (place) outputs.push_back({actual, type, frame, std::nullopt, std::move(place)});
                ops.push_back(Operand::frame(frame));
                continue;
            }
            // A fully sized import uses the formal layout (35.6.1.1). Use the
            // ordinary assignment path for a run-time source length,
            // including the size check in 7.6.
            std::vector<sir::ArrayDim> dims;
            const auto element = typeOf(arrayElement(formal, dims), sl);
            if (dims.size() != 1) unsupported(sl, "DPI-C fixed array conversion of another rank");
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
        const auto target = plain && !shape.openPacked ? arrayTarget(actual) : std::nullopt;
        if (!target) {
            // The formal's own copy, in one variable for each value inside.
            const auto& type = *dpiHeldType(formal, *actual.type, sl);
            const auto held = tempStorage(type, sl);
            if (dir != 'o') {
                Stores stores;
                assignAggregate(held, type, actual, stores, sl);
                flushStores(stores, false, sl);
            }
            for (std::uint32_t k = 0; k < leafCount(type); ++k)
                ops.push_back(Operand::frame(leafAt(held, k).var));
            if (dir != 'i')
                outputs.push_back(
                    {actual, sir::voidType(), held.var, std::nullopt, std::nullopt, &type});
            continue;
        }
        const auto base = baseOf(*target);
        const auto& dims = dimsOf(base);
        // The copy walks both arrays in declaration order. The buffer
        // uses the ranges of the formal for sized dimensions (H.7.6).
        std::vector<sir::ArrayDim> held;
        auto type = elemTypeOf(base);
        if (sir::isFixedDpiArray(direction)) {
            type = typeOf(arrayElement(formal, held), sl);
            if (target->indices.size() + held.size() != dims.size())
                unsupported(sl, "DPI-C fixed array actual of another rank");
        } else {
            held.assign(dims.begin() + target->indices.size(), dims.end());
        }
        const auto frame = newFrameVar(type);
        frameVar(frame).dims = held;
        const ArrayBase temp{Place::Home::Frame, frame};
        if (dir != 'o') {
            Stores stores;
            copyArray(temp, {}, base, target->indices, stores, sl);
            flushStores(stores, false, sl);
        }
        if (dir != 'i') outputs.push_back({actual, type, frame, target});
        ops.push_back(Operand::frame(frame));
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
        if (output.aggregate != nullptr) {
            Storage from;
            from.frame = true;
            from.var = output.frame;
            storeTarget(output.actual, from, *output.aggregate, sl);
            continue;
        }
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
