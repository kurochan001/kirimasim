// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "lowerer.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/syntax/AllSyntax.h"

namespace kirimasim::front {
namespace {
char dpiTypeCode(const ast::Type& formal) {
    const auto& type = formal.getCanonicalType();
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
            default: break;
        }
    }
    return 0;
}
}  // namespace

std::string Lowerer::dpiSignature(const ast::SubroutineSymbol& sub) {
    if (!sub.flags.has(ast::MethodFlags::DPIImport) ||
        sub.subroutineKind != ast::SubroutineKind::Function)
        return {};
    const char result = dpiTypeCode(sub.getReturnType());
    if (!result || result == 'B' || result == 'L') return {};
    const auto& decl = sub.getSyntax()->as<slang::syntax::DPIImportSyntax>();
    const bool canonical = decl.specString.valueText() == "DPI-C";
    std::string signature(1, result);
    for (const auto* arg : sub.getArguments()) {
        const char code = dpiTypeCode(arg->getType());
        if (!code || code == 'v' || (!canonical && (code == 'B' || code == 'L'))) return {};
        switch (arg->direction) {
            case ast::ArgumentDirection::In: signature += 'i'; break;
            case ast::ArgumentDirection::Out: signature += 'o'; break;
            case ast::ArgumentDirection::InOut: signature += 'm'; break;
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
    };
    std::vector<CopyBack> outputs;
    const auto args = call.arguments();
    const auto formals = sub.getArguments();
    for (std::size_t i = 0; i < args.size(); ++i) {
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
            outputs.push_back({actual, type, frame});
            ops.push_back(Operand::frame(frame));
        }
    }
    if (sub.flags.has(ast::MethodFlags::DPIContext)) {
        foreignEnabled_ = true;
        const auto& owner = sub.getParentScope()->asSymbol();
        std::string scope = owner.getHierarchicalPath();
        if (owner.kind == ast::SymbolKind::Package) scope = owner.name;
        if (owner.kind == ast::SymbolKind::CompilationUnit) scope = "$unit";
        ops.push_back(Operand::str(std::move(scope)));
    }
    Val result{Operand::temp(sir::TempId{0}), sir::voidType()};
    if (sub.getReturnType().isVoid())
        emitVoid(Op::Syscall, std::move(ops), sl);
    else
        result = emit(Op::Syscall, typeOf(sub.getReturnType(), sl), std::move(ops), sl);
    for (const auto& output : outputs) {
        const auto v = emit(Op::Fload, output.type, {Operand::frame(output.frame)}, sl);
        lowerStore(output.actual, coerce(v, typeOf(*output.actual.type, sl), sl), false, sl);
    }
    return result;
}
}  // namespace kirimasim::front
