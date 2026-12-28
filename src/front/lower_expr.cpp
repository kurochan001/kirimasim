// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of expressions to SIR. Selects are in lower_select.cpp, streaming
// in lower_stream.cpp, assignments in lower_assign.cpp, the scanning tasks in
// lower_scan.cpp, places in lower_place.cpp and system tasks in
// lower_system.cpp.
//
// Integral values of 1 to 64 bits only, so far. slang has already applied
// the SystemVerilog rules for expression widths and signedness: operands
// arrive converted (ConversionExpression), so most operators map to one
// instruction. coerce() turns a value into the type an instruction needs.

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "lower_expr_helpers.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/ValuePath.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/LiteralExpressions.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/ParameterSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/numeric/SVInt.h"
#include "slang/syntax/AllSyntax.h"

namespace kirimasim::front {

namespace {

std::uint64_t maskOf(std::uint32_t w) {
    return w >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << w) - 1;
}

/// The real functions of 20.8 with one argument, and with two.
constexpr std::string_view kRealMath1[] = {
    "$ln",   "$log10", "$exp",  "$sqrt", "$floor", "$ceil", "$sin",   "$cos",   "$tan",
    "$asin", "$acos",  "$atan", "$sinh", "$cosh",  "$tanh", "$asinh", "$acosh", "$atanh"};

/// System functions that only compute a value.
bool isPureSystemFunction(std::string_view n) {
    static constexpr std::string_view kPure[] = {"$time",
                                                 "$stime",
                                                 "$timeunit",
                                                 "$timeprecision",
                                                 "$realtime",
                                                 "$signed",
                                                 "$unsigned",
                                                 "$itor",
                                                 "$sformatf",
                                                 "$psprintf",
                                                 "len",
                                                 "getc",
                                                 "toupper",
                                                 "tolower",
                                                 "compare",
                                                 "icompare",
                                                 "substr",
                                                 "atoi",
                                                 "atohex",
                                                 "atooct",
                                                 "atobin",
                                                 "atoreal",
                                                 "$rtoi",
                                                 "$realtobits",
                                                 "$bitstoreal",
                                                 "$shortrealtobits",
                                                 "$bitstoshortreal",
                                                 "$clog2",
                                                 "$countbits",
                                                 "$countones",
                                                 "$onehot",
                                                 "$onehot0",
                                                 "$isunknown",
                                                 "$bits",
                                                 "$isunbounded",
                                                 "$left",
                                                 "$right",
                                                 "$low",
                                                 "$high",
                                                 "$increment",
                                                 "$size",
                                                 "$dimensions",
                                                 "$unpacked_dimensions"};
    return among(n, kPure) || among(n, kRealMath1) || among(n, kRealMath2);
}

/// The bytes of an integral value as a string (6.16): the most significant
/// byte first, zero bytes dropped.
std::string integerToString(const std::vector<std::uint64_t>& a,
                            const std::vector<std::uint64_t>& b, std::uint32_t width) {
    std::string s;
    for (std::uint32_t k = sir::integralBytes(width); k-- > 0;) {
        const std::size_t word = k / 8;
        const std::uint64_t known =
            (word < a.size() ? a[word] : 0) & ~(word < b.size() ? b[word] : 0);
        const auto c = static_cast<char>((known >> (k % 8 * 8)) & 0xffU);
        if (c != 0) s.push_back(c);
    }
    return s;
}

// shortreal is C's float and real C's double (VALUE_SEMANTICS.md 1, 7.4). A
// double out of float's range becomes an infinity, as IEEE 754 rounds it;
// C++ leaves that to the implementation only when the infinities are
// values of float, which they are with IEEE 754.
static_assert(std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559,
              "shortreal and real need IEEE 754 float and double");

/// The bits a real constant keeps: a double, or a float for shortreal
/// (SIR_SPEC.md 6).
std::uint64_t realBits(double d, Type t) {
    if (t.kind == sir::TypeKind::ShortReal)
        return std::bit_cast<std::uint32_t>(static_cast<float>(d));
    return std::bit_cast<std::uint64_t>(d);
}

double realValue(const sir::Constant& c) {
    const std::uint64_t a = c.aWords.empty() ? 0 : c.aWords[0];
    if (c.type.kind == sir::TypeKind::ShortReal)
        return std::bit_cast<float>(static_cast<std::uint32_t>(a));
    return std::bit_cast<double>(a);
}

/// Integer to real (1.5): x and z bits count as 0; signed if the type is.
double integerToReal(std::uint64_t a, std::uint64_t b, Type t) {
    a &= ~b;
    if (sir::isSigned(t)) {
        const unsigned s = 64 - t.width;
        return static_cast<double>(static_cast<std::int64_t>(a << s) >> s);
    }
    return static_cast<double>(a);
}

/// Integer to shortreal, the same way, rounded once to the nearest float.
float integerToShortReal(std::uint64_t a, std::uint64_t b, Type t) {
    a &= ~b;
    if (sir::isSigned(t)) {
        const unsigned s = 64 - t.width;
        return static_cast<float>(static_cast<std::int64_t>(a << s) >> s);
    }
    return static_cast<float>(a);
}

/// Whether an expression contains something whose slang constant is not
/// used and that is computed at run time instead, where kirimasim reads the
/// standard otherwise than slang (SIR_SPEC.md 6): a conversion of a real to
/// an integer (VALUE_SEMANTICS.md 7.4: NaN and the infinities), a unary
/// plus of a four-state value (3.2: x or z makes every bit x), atoi, atohex,
/// atooct and atobin (7.6: an underscore before the first digit), and a member
/// of an untagged union other than the one written last (SIR_SPEC.md 4.5).
bool untrustedConstant(const ast::Expression& e) {
    // slang's visitor walks every operand of every kind of expression, as
    // in sideEffects below, so an operand inside a pattern or inside is
    // looked at too.
    bool found = false;
    auto finder = ast::makeVisitor(
        [&](auto& v, const ast::CallExpression& call) {
            const auto name = call.getSubroutineName();
            if (call.isSystemCall() && !call.arguments().empty() &&
                call.arguments()[0]->type->isString() &&
                (name == "atoi" || name == "atohex" || name == "atooct" || name == "atobin"))
                found = true;  // slang needs a digit before any underscore.
            else if (call.isSystemCall() && !call.arguments().empty() &&
                     call.arguments()[0]->type->isUnpackedArray() &&
                     (name == "sum" || name == "product" || name == "and" || name == "or" ||
                      name == "xor" || name == "min" || name == "max"))
                found = true;  // The approved runtime rules also govern constant call expressions.
            else
                v.visitDefault(call);
        },
        [&](auto& v, const ast::UnaryExpression& u) {
            // slang folds +v as v; x or z makes every bit x
            // (VALUE_SEMANTICS.md 3.2).
            if (u.op == ast::UnaryOperator::Plus && u.type->isFourState())
                found = true;
            else
                v.visitDefault(u);
        },
        [&](auto& v, const ast::ConversionExpression& c) {
            if (c.operand().type->isFloating() && c.type->isIntegral())
                found = true;
            else
                v.visitDefault(c);
        },
        [&](auto& v, const ast::MemberAccessExpression& m) {
            // slang keeps the member written last and gives another one its
            // default, not the bits of that one (SIR_SPEC.md 4.5).
            const auto* cv = isOverlay(*m.value().type) ? m.value().getConstant() : nullptr;
            if (isOverlay(*m.value().type) &&
                (cv == nullptr || !cv->isUnion() ||
                 cv->unionVal()->activeMember != m.member.as<ast::FieldSymbol>().fieldIndex))
                found = true;
            else
                v.visitDefault(m);
        });
    e.visit(finder);
    return found;
}

/// The same of what selects a part: the indices, and what the part is of.
bool untrustedPath(const ast::Expression& e) {
    const ast::Expression* x = &e;
    for (;;) {
        if (const auto* element = x->as_if<ast::ElementSelectExpression>()) {
            if (untrustedConstant(element->selector())) return true;
            x = &element->value();
        } else if (const auto* range = x->as_if<ast::RangeSelectExpression>()) {
            if (untrustedConstant(range->left()) || untrustedConstant(range->right())) return true;
            x = &range->value();
        } else if (const auto* member = x->as_if<ast::MemberAccessExpression>()) {
            x = &member->value();
        } else {
            return untrustedConstant(*x);
        }
    }
}

/// Whether evaluating an expression can change anything. slang's visitor
/// walks every operand of every kind of expression (inside, patterns,
/// streaming and the rest), so a kind added later is walked too: the
/// operators that skip an operand rely on this (VALUE_SEMANTICS.md 3.1,
/// 3.9).
bool sideEffects(const ast::Expression& e, SubroutineEffects* effects = nullptr) {
    bool found = false;
    const auto visit = [&](auto& v, const auto& at) {
        if (changesItself(at, effects))
            found = true;
        else
            v.visitDefault(at);
    };
    auto finder =
        ast::makeVisitor([&](auto& v, const ast::AssignmentExpression& a) { visit(v, a); },
                         [&](auto& v, const ast::NewClassExpression& n) { visit(v, n); },
                         [&](auto& v, const ast::CallExpression& c) { visit(v, c); },
                         [&](auto& v, const ast::UnaryExpression& u) { visit(v, u); });
    e.visit(finder);
    return found;
}

/// Operations that can report diagnostics even though they do not modify a value.
/// Bounds warnings are chosen when the VM runs the already-lowered design.
bool mayDiagnose(const ast::Expression& e) {
    bool found = false;
    const auto inRange = [](const ast::Expression& value, const ast::Expression& index) {
        if (!value.type->hasFixedRange()) return false;
        const auto contains = [&](const slang::SVInt& bits) {
            if (!bits.isSigned() && bits.getMinRepresentedBits() > 31) return false;
            const auto n = bits.as<std::int32_t>();
            return n && value.type->getFixedRange().containsPoint(*n);
        };
        if (const auto* c = index.getConstant(); c && c->isInteger()) return contains(c->integer());
        return index.kind == ast::ExpressionKind::IntegerLiteral &&
               contains(index.as<ast::IntegerLiteral>().getValue());
    };
    auto finder = ast::makeVisitor(
        [&](auto& v, const ast::ElementSelectExpression& select) {
            if (!inRange(select.value(), select.selector()))
                found = true;
            else
                v.visitDefault(select);
        },
        [&](auto& v, const ast::RangeSelectExpression& select) {
            if (select.getSelectionKind() != ast::RangeSelectionKind::Simple ||
                !inRange(select.value(), select.left()) || !inRange(select.value(), select.right()))
                found = true;
            else
                v.visitDefault(select);
        },
        [&](auto& v, const ast::CallExpression& call) {
            const auto name = call.getSubroutineName();
            if (call.isSystemCall() && (name == "$sformatf" || name == "$psprintf"))
                found = true;
            else
                v.visitDefault(call);
        },
        [&](auto& v, const ast::MemberAccessExpression& m) {
            // A null handle, or a union whose tag names another member (11.9).
            if (m.value().type->isClass() || m.value().type->isTaggedUnion())
                found = true;
            else
                v.visitDefault(m);
        });
    e.visit(finder);
    return found;
}

/// Whether an operand that an operator skips has to stay unevaluated: it
/// changes something, or it can fail (VALUE_SEMANTICS.md 3.1, 3.9: a run-time
/// error of an operand that short-circuiting skips does not happen).
bool skippable(const ast::Expression& e) { return sideEffects(e) || mayDiagnose(e); }

}  // namespace

bool isPattern(const ast::Expression& e) {
    return e.kind == ast::ExpressionKind::SimpleAssignmentPattern ||
           e.kind == ast::ExpressionKind::StructuredAssignmentPattern ||
           e.kind == ast::ExpressionKind::ReplicatedAssignmentPattern;
}

const ast::Symbol* selectedVariable(const ast::Expression& e) {
    const ast::Expression* root = &e;
    for (;;) {
        if (const auto* element = root->as_if<ast::ElementSelectExpression>())
            root = &element->value();
        else if (const auto* range = root->as_if<ast::RangeSelectExpression>())
            root = &range->value();
        else if (const auto* member = root->as_if<ast::MemberAccessExpression>();
                 member != nullptr && member->member.kind == ast::SymbolKind::Field)
            root = &member->value();
        else
            break;
    }
    return root->kind == ast::ExpressionKind::NamedValue
               ? &root->as<ast::NamedValueExpression>().symbol
               : nullptr;
}

std::vector<const ast::Expression*> netLvalueParts(const ast::Expression& e) {
    if (e.kind == ast::ExpressionKind::Concatenation) {
        const auto operands = e.as<ast::ConcatenationExpression>().operands();
        return {operands.begin(), operands.end()};
    }
    std::vector<const ast::Expression*> parts;
    if (e.kind == ast::ExpressionKind::SimpleAssignmentPattern &&
        e.as<ast::SimpleAssignmentPatternExpression>().isLValue) {
        // slang binds each element as an assignment to its lvalue from an
        // empty argument (outputPlace).
        for (const ast::Expression* element :
             e.as<ast::SimpleAssignmentPatternExpression>().elements())
            parts.push_back(outputPlace(element));
    }
    return parts;
}

std::vector<const ast::Expression*> patternElements(const ast::Expression& e) {
    switch (e.kind) {
        case ast::ExpressionKind::SimpleAssignmentPattern: {
            // slang wraps each element of a pattern that is a target.
            std::vector<const ast::Expression*> out;
            for (const auto* el : e.as<ast::SimpleAssignmentPatternExpression>().elements())
                out.push_back(outputPlace(el));
            return out;
        }
        case ast::ExpressionKind::StructuredAssignmentPattern: {
            const auto el = e.as<ast::StructuredAssignmentPatternExpression>().elements();
            return {el.begin(), el.end()};
        }
        default: {
            const auto& r = e.as<ast::ReplicatedAssignmentPatternExpression>();
            const ast::Expression& countExpr = r.count();
            const slang::ConstantValue* cv = countExpr.getConstant();
            std::vector<const ast::Expression*> out;
            if (cv == nullptr || !cv->isInteger()) return out;
            const std::optional<std::int64_t> n = cv->integer().as<std::int64_t>();
            for (std::int64_t k = 0; n && k < *n; ++k)
                out.insert(out.end(), r.elements().begin(), r.elements().end());
            return out;
        }
    }
}

bool isVariable(const ast::Symbol& s) {
    return s.kind == ast::SymbolKind::Variable || s.kind == ast::SymbolKind::FormalArgument ||
           s.kind == ast::SymbolKind::ClassProperty || s.kind == ast::SymbolKind::ClockVar ||
           s.kind == ast::SymbolKind::PatternVar;
}

namespace {
/// Whether a defparam gave the parameter a value in place of its initializer's
/// (23.10.1). slang keeps the value, and not how it was written.
bool valueReplaced(const ast::Symbol& symbol) {
    const auto* parameter = symbol.as_if<ast::ParameterSymbol>();
    const auto* scope = symbol.getParentScope();
    if (parameter == nullptr || scope == nullptr || parameter->isLocalParam()) return false;
    const auto* node = ast::HierarchyOverrideNode::find(*scope);
    if (node == nullptr || parameter->isFromConfig()) return false;
    const auto found = node->paramOverrides.find(symbol.getSyntax());
    return found != node->paramOverrides.end() && found->second.expr == nullptr;
}
}  // namespace

bool expressionHasSideEffects(const ast::Expression& e, SubroutineEffects* effects) {
    return sideEffects(e, effects);
}

bool changesItself(const ast::Expression& e, SubroutineEffects* effects) {
    switch (e.kind) {
        case ast::ExpressionKind::Assignment:
        case ast::ExpressionKind::NewClass: return true;  // The latter runs a constructor.
        case ast::ExpressionKind::Call: {
            const auto& c = e.as<ast::CallExpression>();
            return c.isSystemCall() ? !isPureSystemFunction(c.getSubroutineName())
                                    : effects == nullptr ||
                                          forbiddenEffect(effects->of(*std::get<0>(c.subroutine)),
                                                          false, false) != nullptr;
        }
        case ast::ExpressionKind::UnaryOp:
            switch (e.as<ast::UnaryExpression>().op) {
                case ast::UnaryOperator::Preincrement:
                case ast::UnaryOperator::Predecrement:
                case ast::UnaryOperator::Postincrement:
                case ast::UnaryOperator::Postdecrement: return true;
                default: return false;
            }
        default: return false;
    }
}

// --- Constants and conversions -----------------------------------------------

std::optional<slang::ConstantValue> Lowerer::constantValue(const ast::Expression& e,
                                                           const ast::Symbol* scope) {
    if (sideEffects(e) || untrustedConstant(e)) return std::nullopt;
    if (const slang::ConstantValue* cv = e.getConstant()) return *cv;
    if (scope == nullptr) scope = evalSymbol_;
    if (scope == nullptr) return std::nullopt;
    // A specparam is a constant here (6.20.5); slang already rejects it
    // where a constant expression decides a type or a range.
    ast::EvalContext ctx(*scope, ast::EvalFlags::SpecparamsAllowed);
    slang::ConstantValue cv = e.eval(ctx);
    if (cv.bad()) return std::nullopt;
    return cv;
}

Val Lowerer::soughtExpr(const ast::Expression& e) {
    if (e.type->isIntegral() && e.type->isFourState() && !hasConditionChecks(e))
        if (const auto value = constantValue(e);
            value && value->isInteger() && value->integer().hasUnknown())
            return constantFrom(*value, typeOf(*e.type, e.sourceRange.start()),
                                e.sourceRange.start());
    return lowerExpr(e);
}

std::optional<std::int64_t> Lowerer::constInt(const ast::Expression& e) {
    const std::optional<slang::ConstantValue> cv = constantValue(e);
    if (!cv || !cv->isInteger() || cv->integer().hasUnknown()) return std::nullopt;
    return cv->integer().as<std::int64_t>();
}

bool Lowerer::hasConditionChecks(const ast::Expression& e) const {
    return condX_ && containsConditional(e);
}

bool Lowerer::containsConditional(const ast::Expression& e) const {
    bool found = false;
    auto finder = ast::makeVisitor([&](auto&, const ast::ConditionalExpression&) { found = true; },
                                   [&](auto& visitor, const ast::CallExpression& call) {
                                       visitEvaluatedArguments(visitor, call);
                                   });
    e.visit(finder);
    return found;
}

void Lowerer::observeRuntimeConstant(const ast::Expression& e) {
    if (hasConditionChecks(e)) static_cast<void>(lowerExpr(e));
}

std::optional<slang::ConstantValue> Lowerer::runtimeConstantValue(const ast::Expression& e) {
    return hasConditionChecks(e) ? std::nullopt : constantValue(e);
}

void Lowerer::markCondition(const Val& value, std::string_view construct,
                            slang::SourceLocation at) {
    if (condX_ && !construct.empty() && sir::isIntegral(value.type))
        emitVoid(Op::CondX, {Operand::str(std::string(construct)), value.op}, at);
}

Val Lowerer::realConstant(Type t, double d) {
    sir::Constant c;
    c.type = t;
    c.aWords = {realBits(d, t)};
    const auto id = static_cast<sir::ConstId>(design().constants.size());
    design().constants.push_back(std::move(c));
    return {Operand::constant(id), t};
}

Val Lowerer::realOfBits(const Val& bits, Type real, slang::SourceLocation sl) {
    const bool shorter = real.kind == sir::TypeKind::ShortReal;
    const Type raw = sir::u2(shorter ? 32 : 64);
    return emit(
        Op::Syscall, real,
        {Operand::str(shorter ? "$bitstoshortreal" : "$bitstoreal"), coerce(bits, raw, sl).op}, sl);
}

Val Lowerer::bitsOfReal(const Val& real, slang::SourceLocation sl) {
    const bool shorter = real.type.kind == sir::TypeKind::ShortReal;
    return emit(Op::Syscall, sir::u2(shorter ? 32 : 64),
                {Operand::str(shorter ? "$shortrealtobits" : "$realtobits"), real.op}, sl);
}

Val Lowerer::stringConstant(std::string bytes) {
    sir::Constant c;
    c.type = Type{sir::TypeKind::String, 0};
    c.bytes = std::move(bytes);
    const auto id = static_cast<sir::ConstId>(design().constants.size());
    design().constants.push_back(std::move(c));
    return {Operand::constant(id), Type{sir::TypeKind::String, 0}};
}

Val Lowerer::constantFrom(const slang::ConstantValue& cv, Type t, slang::SourceLocation sl) {
    if ((sir::isClass(t) || t.kind == sir::TypeKind::VirtualInterface) && cv.isNullHandle())
        return constant(t, 0);
    if (sir::isContainer(t)) {
        if (cv.isMap()) return associativeConstant(*cv.map(), t, sl);
        const auto element = design_.types[t.detail.index()].value;
        std::vector<Operand> values;
        if (cv.isUnpacked()) {
            for (const auto& value : cv.elements())
                values.push_back(constantFrom(value, element, sl).op);
        } else if (cv.isQueue()) {
            for (const auto& value : *cv.queue())
                values.push_back(constantFrom(value, element, sl).op);
        } else {
            unsupported(sl, "container constant of this kind");
        }
        return emit(Op::ContainerPack, t, std::move(values), sl);
    }
    if (cv.isString()) {
        if (!isString(t)) unsupported(sl, "a string constant as a value of this type");
        return stringConstant(cv.str());
    }
    if (cv.isReal() || cv.isShortReal()) {
        const double d =
            cv.isReal() ? static_cast<double>(cv.real()) : static_cast<double>(cv.shortReal());
        return coerce(realConstant(Type{sir::TypeKind::Real, 0}, d), t, sl);
    }
    // An element of a container that is a fixed-size array (SIR_SPEC.md 5.8).
    if (cv.isUnpacked() && sir::isIntegral(t))
        if (const auto packed = packedConstant(cv, t.width)) return constantFrom(*packed, t, sl);
    if (!cv.isInteger()) unsupported(sl, "a constant of this kind");
    if (isReal(t)) {
        // An integer constant used as a real: the integer first, then 1.5.
        const slang::SVInt& v = cv.integer();
        const std::uint32_t w = v.getBitWidth();
        if (w == 0) unsupported(sl, "a value of no bits");
        const Type it = v.hasUnknown() ? (v.isSigned() ? sir::s4(w) : sir::u4(w))
                                       : (v.isSigned() ? sir::s2(w) : sir::u2(w));
        return coerce(constantFrom(cv, it, sl), t, sl);
    }
    const slang::SVInt& v = cv.integer();
    std::vector<std::uint64_t> a(sir::integralWords(t.width), 0);
    std::vector<std::uint64_t> b(a.size(), 0);
    const std::uint32_t have = v.getBitWidth();
    for (std::uint32_t i = 0; i < t.width; ++i) {
        // Bits beyond the constant's width extend it (they should not occur).
        const std::uint32_t k = i < have ? i : have - 1;
        const slang::logic_t bit =
            (i < have || v.isSigned()) ? v[static_cast<std::int32_t>(k)] : slang::logic_t(0);
        const bool x = bit.value == slang::logic_t::X_VALUE;
        const bool z = bit.value == slang::logic_t::Z_VALUE;
        if (bit.value == 1 || x) a[i / 64] |= std::uint64_t{1} << (i % 64);
        if (x || z) b[i / 64] |= std::uint64_t{1} << (i % 64);
    }
    if (!sir::isFourState(t)) std::fill(b.begin(), b.end(), 0);
    return constantWords(t, std::move(a), std::move(b));
}

Val Lowerer::coerce(Val v, Type want, slang::SourceLocation sl) {
    if (v.type == want) return v;
    if (want.kind == sir::TypeKind::VirtualInterface) {
        if (v.type.kind == sir::TypeKind::Chandle && v.op.kind == Operand::Kind::Const)
            return constant(want, 0);
        unsupported(sl, "conversion to this virtual interface specialization");
    }
    if (sir::isClass(want)) {
        if (v.type.kind == sir::TypeKind::Chandle && v.op.kind == Operand::Kind::Const)
            return constant(want, 0);
        if (sir::isClass(v.type)) return emit(Op::ObjectView, want, {v.op}, sl);
    }
    if (want.kind == sir::TypeKind::Event && v.type.kind == sir::TypeKind::Chandle &&
        v.op.kind == Operand::Kind::Const)
        return constant(want, 0);  // null (15.5.5.2)
    // A handle of a covergroup is a number, 0 for null (19.3); slang lets
    // null, and no other handle, have the type of one.
    if (want == sir::u2(64) && v.type.kind == sir::TypeKind::Chandle &&
        v.op.kind == Operand::Kind::Const)
        return constant(want, 0);
    if (sir::isContainer(v.type) && sir::isContainer(want)) return copyContainer(v, want, sl);
    if (isString(want) && sir::isIntegral(v.type)) {
        // Integer to string: its bytes, zero bytes dropped (6.16).
        if (v.op.kind == Operand::Kind::Const) {
            const sir::Constant& c = design().constants[v.op.id];
            return stringConstant(integerToString(c.aWords, c.bWords, c.type.width));
        }
        return emit(Op::Itos, want, {v.op}, sl);
    }
    if (isString(v.type) && sir::isIntegral(want)) return emit(Op::Stoi, want, {v.op}, sl);
    if ((isReal(v.type) || isReal(want)) && (sir::isIntegral(v.type) || isReal(v.type)) &&
        (sir::isIntegral(want) || isReal(want))) {
        // Between reals, and between reals and integers (VALUE_SEMANTICS.md
        // 1.5, 7.4). A constant to a real is converted here; a real to an
        // integer always by the instruction, whose meaning the kernel and
        // valsem keep (7.4).
        if (v.op.kind == Operand::Kind::Const && isReal(want) &&
            (isReal(v.type) || v.type.width <= 64)) {
            const sir::Constant& c = design().constants[v.op.id];
            const std::uint64_t a = c.aWords.empty() ? 0 : c.aWords[0];
            const std::uint64_t b = c.bWords.empty() ? 0 : c.bWords[0];
            // An integer to shortreal rounds once, to the nearest float
            // (1.5), not through a double.
            const double d = isReal(c.type) ? realValue(c)
                             : want.kind == sir::TypeKind::ShortReal
                                 ? integerToShortReal(a, b, c.type)
                                 : integerToReal(a, b, c.type);
            return realConstant(want, d);
        }
        if (isReal(v.type) && isReal(want)) return emit(Op::Rconv, want, {v.op}, sl);
        return emit(isReal(want) ? Op::Itor : Op::Rtoi, want, {v.op}, sl);
    }
    if (!sir::isIntegral(v.type) || !sir::isIntegral(want))
        unsupported(sl, "conversion from " + sir::toString(v.type) + " to " + sir::toString(want));
    // A constant is converted here rather than by an instruction, when it
    // fits in a word.
    if (v.op.kind == Operand::Kind::Const && v.type.width <= 64 && want.width <= 64) {
        const sir::Constant& c = design().constants[v.op.id];
        std::uint64_t a = c.aWords.empty() ? 0 : c.aWords[0];
        std::uint64_t b = c.bWords.empty() ? 0 : c.bWords[0];
        const std::uint32_t w = v.type.width;
        if (want.width > w && sir::isSigned(v.type)) {
            const std::uint64_t fill = maskOf(want.width) & ~maskOf(w);
            if (((a >> (w - 1)) & 1U) != 0) a |= fill;
            if (((b >> (w - 1)) & 1U) != 0) b |= fill;
        }
        if (!sir::isFourState(want)) {
            a &= ~b;  // x and z become 0
            b = 0;
        }
        return constant(want, a, b);
    }
    // Width and signedness first, in the value's domain; then the domain.
    const Type sized = integral(sir::isFourState(v.type), sir::isSigned(want), want.width);
    if (sized != v.type) {
        const Op op = want.width < v.type.width                            ? Op::Trunc
                      : want.width > v.type.width && sir::isSigned(v.type) ? Op::Sext
                                                                           : Op::Zext;
        v = emit(op, sized, {v.op}, sl);
    }
    if (v.type != want) v = emit(sir::isFourState(want) ? Op::To4 : Op::To2, want, {v.op}, sl);
    return v;
}

Val Lowerer::propagate(Val v, Type want, slang::SourceLocation sl) {
    // An integral operand takes the sign of the type before it is
    // extended, so that it is sign-extended only when that type is
    // signed (11.8.2).
    if (sir::isIntegral(v.type) && sir::isIntegral(want))
        v = coerce(v, integral(sir::isFourState(v.type), sir::isSigned(want), v.type.width), sl);
    return coerce(v, want, sl);
}

Val Lowerer::lowerCondition(const ast::Expression& e, std::string_view construct,
                            slang::SourceLocation at) {
    Val v = lowerExpr(e);
    markCondition(v, construct, at);
    if (v.type.kind == sir::TypeKind::Event) return eventIsSet(v, true, e.sourceRange.start());
    // 0.0 is false, anything else true (VALUE_SEMANTICS.md 7.5); a chandle
    // is false when null (7.8).
    if (isReal(v.type) || v.type.kind == sir::TypeKind::Chandle || sir::isClass(v.type))
        return emit(Op::Truth, sir::u2(1), {v.op}, e.sourceRange.start());
    if (!sir::isIntegral(v.type)) unsupported(e.sourceRange.start(), "condition of this type");
    if (v.type.width == 1 && !sir::isSigned(v.type)) return v;
    return emit(Op::Truth, integral(sir::isFourState(v.type), false, 1), {v.op},
                e.sourceRange.start());
}

Val Lowerer::conditionalPredicate(const ast::ConditionalExpression& e) {
    if (const auto clauses = clausesOf(e.conditions); !clauses.empty())
        return lowerPredicate(clauses, "?:", e.opLoc);
    const Val v = lowerExpr(*e.conditions[0].expr);
    markCondition(v, "?:", e.opLoc);
    return v;
}

Val Lowerer::eventIsSet(const Val& event, bool set, slang::SourceLocation sl) {
    // An event used as a condition is 0 when it is null and 1 otherwise
    // (15.5.5.3).
    return emit(set ? Op::Ne : Op::Eq, sir::u2(1), {event.op, constant(event.type, 0).op}, sl);
}

const ast::Expression* Lowerer::keptValue(const ast::Expression& e) {
    const auto* cast = e.as_if<ast::ConversionExpression>();
    if (cast == nullptr) return &e;
    const auto& from = *cast->operand().type;
    const auto& to = *e.type;
    if (!from.isIntegral() || !to.isIntegral() || from.getBitWidth() != to.getBitWidth() ||
        (from.isFourState() && !to.isFourState()))
        return &e;
    return keptValue(cast->operand());
}

std::optional<sir::SlotRange> Lowerer::eventSlot(const ast::Expression& e) {
    const auto range = staticRange(e);
    if (!range) return std::nullopt;
    // A part of two states in a value of four (a member of a packed structure
    // or a union) reads x and z as 0, so that a change of its bits need not be
    // one of the expression (9.4.2).
    const auto* part = &e;
    while (keptValue(*part) != part)
        part = keptValue(*part);
    if (!part->type->isFourState() && sir::isFourState(design().slot(range->slot).type))
        return std::nullopt;
    return range;
}

std::optional<sir::SlotRange> Lowerer::staticRange(const ast::Expression& e) {
    // A named event is waited on, not watched for changes (SCHEDULER_SPEC.md 9.5).
    if (isNamedEvent(e) || hasConditionChecks(e)) return std::nullopt;
    // A cast that keeps every value, as that of a checker's typed formal can
    // be, has the changes of its operand.
    if (const auto* operand = keptValue(e); operand != &e) return staticRange(*operand);
    // A fixed signal: a static variable or net, or a part of one at a
    // constant position (an element, a bit, a part or a member), whose
    // bits a subscription watches (SCHEDULER_SPEC.md 9.5). Anything else,
    // a run-time index included, is an expression.
    if (recordOf(*e.type).has_value() || e.type->isUnpackedArray()) return std::nullopt;
    const ast::Expression* x = &e;
    for (;;) {
        if (x->kind == ast::ExpressionKind::ElementSelect) {
            const auto& es = x->as<ast::ElementSelectExpression>();
            if (!constInt(es.selector())) return std::nullopt;
            x = &es.value();
        } else if (x->kind == ast::ExpressionKind::RangeSelect) {
            const auto& rs = x->as<ast::RangeSelectExpression>();
            if (!constInt(rs.left()) || !constInt(rs.right())) return std::nullopt;
            x = &rs.value();
        } else if (x->kind == ast::ExpressionKind::MemberAccess) {
            // A member through a handle, a virtual interface or a class
            // handle, is chosen when the expression is evaluated (25.9,
            // 8.4): an expression, decided here before its place is
            // lowered, so that the question leaves no code and no write.
            x = &x->as<ast::MemberAccessExpression>().value();
            // A member of a tagged union is read after a check (11.9).
            if (x->type->isVirtualInterface() || x->type->isClass() || x->type->isTaggedUnion())
                return std::nullopt;
        } else {
            break;
        }
    }
    const ast::Symbol* sym = namedSymbol(*x);
    if (sym == nullptr || findFrameVar(*sym) || !inSlot(*sym)) return std::nullopt;
    // Its place, found as for a write: the meaning of the selects is the
    // same (SIR_SPEC.md 1).
    const Place p = placeOf(e, e.sourceRange.start());
    if (p.home != Place::Home::Slot || p.pos || (!p.indices.empty() && !p.elem))
        return std::nullopt;
    const sir::Slot& slot = design().slot(p.slot);
    switch (p.kind) {
        case Place::Kind::Slot:
            if (!slot.dims.empty()) return std::nullopt;
            break;
        case Place::Kind::Element: break;
        case Place::Kind::Bits:
            if (p.lsb < 0 || p.lsb + p.width > slot.type.width) return std::nullopt;
            break;
        default: return std::nullopt;
    }
    return rangeOf(p);
}

Operand Lowerer::triggeredEvent(const ast::Expression& e, slang::SourceLocation sl) {
    const auto before = static_cast<std::ptrdiff_t>(b_.reads.size());
    const Operand event = eventOperand(e, sl);
    // Through a `ref` port, the event that it is connected to.
    const auto* base = &e;
    for (;;) {
        if (const auto* part = refPart(*base)) base = part;
        const auto* element = base->as_if<ast::ElementSelectExpression>();
        if (element == nullptr) break;
        base = &element->value();
    }
    if (const auto* symbol = namedSymbol(*base); symbol != nullptr && inSlot(*symbol)) {
        const auto slot = slotOf(symbol->as<ast::ValueSymbol>(), sl);
        const auto own =
            std::ranges::remove_if(b_.reads.begin() + before, b_.reads.end(),
                                   [&](const auto& read) { return read.slot == slot; });
        b_.reads.erase(own.begin(), own.end());
    }
    return event;
}

Operand Lowerer::eventOperand(const ast::Expression& e, slang::SourceLocation sl) {
    // A sequence instance: the event of its end points (9.4.2.4).
    if (const auto* sequence = e.as_if<ast::AssertionInstanceExpression>())
        return Operand::slot(sequenceEvent(*sequence));
    // Keep compact slot operands for constant static selections. Anything
    // else is read as a value, as every other use of an event is.
    const auto loaded = [&] { return coerce(lowerExpr(e), {sir::TypeKind::Event, 0}, sl).op; };
    std::vector<std::int64_t> indices;
    std::vector<const ast::Expression*> selectors;
    const ast::Expression* base = &e;
    for (;;) {
        if (const auto* part = refPart(*base)) base = part;
        if (base->kind != ast::ExpressionKind::ElementSelect) break;
        const auto& es = base->as<ast::ElementSelectExpression>();
        const std::optional<std::int64_t> idx = constInt(es.selector());
        if (!idx) return loaded();
        indices.insert(indices.begin(), *idx);
        selectors.insert(selectors.begin(), &es.selector());
        base = &es.value();
    }
    const ast::Symbol* sym = namedSymbol(*base);
    if (sym == nullptr || findFrameVar(*sym) || !inSlot(*sym)) return loaded();
    const sir::SlotId s = slotOf(sym->as<ast::ValueSymbol>(), sl);
    const sir::Slot& slot = design().slot(s);
    if (indices.size() != slot.dims.size()) unsupported(sl, "event given by this expression");
    for (std::size_t d = 0; d < indices.size(); ++d) {
        const std::int64_t l = slot.dims[d].left;
        const std::int64_t r = slot.dims[d].right;
        if (indices[d] < std::min(l, r) || indices[d] > std::max(l, r)) return loaded();
    }
    Operand o = Operand::slot(s);
    if (!slot.dims.empty()) {
        o.firstElem = elementNumber(slot, indices);
        o.numElems = 1;
    }
    for (const auto* selector : selectors)
        observeRuntimeConstant(*selector);
    return o;
}

Val Lowerer::lowerTriggered(const ast::Expression& ev, Type rt, slang::SourceLocation sl) {
    // An implicit sensitivity (always_comb, always_latch, always @*, a
    // continuous assignment, and the functions that they may call) has the
    // triggers of the events that a variable holds (15.5.3). It has none of
    // an event that an argument or an object holds.
    const bool noted = b_.timingControls == 0 && b_.actions == 0 && b_.classReferenceDepth == 0;
    const bool waits = b_.implicitWaits != 0 && b_.timingControls == 0;
    const auto before = b_.reads.size();
    const Operand o = eventOperand(ev, sl);
    if (o.kind == Operand::Kind::Slot)
        noteRead({o.asSlot(), o.firstElem, o.numElems, 0, 0}, false, true);
    // Reading the event has noted the variables that it may come from. One
    // that a function declares is not in the sensitivity of who calls it
    // (9.2.2.2.1).
    bool variable = !noted;
    for (auto& read : std::span(b_.reads).subspan(before)) {
        const auto& slot = design_.slot(read.slot);
        if (slot.type.kind != sir::TypeKind::Event || (slot.subroutine != sir::kNone && !waits))
            continue;
        read.triggered = true;
        variable = true;
    }
    const bool implicit =
        !variable && (waits || (!b_.isSub && (proc().kind == sir::ProcessKind::Comb ||
                                              proc().kind == sir::ProcessKind::Latch ||
                                              proc().kind == sir::ProcessKind::CombAt ||
                                              proc().kind == sir::ProcessKind::Cont)));
    if (implicit)
        unsupported(sl, "triggered of an event that an argument or an object holds, under an "
                        "implicit sensitivity");
    if (b_.isSub && !variable) triggeredReaders_.insert(b_.sub);
    const Type event{sir::TypeKind::Event, 0};
    const Val h = o.kind == Operand::Kind::Slot ? emit(Op::Load, event, {o}, sl) : Val{o, event};
    return coerce(emit(Op::Builtin, sir::u2(1), {Operand::str("triggered"), h.op}, sl), rt, sl);
}

std::optional<std::uint64_t> Lowerer::delayTicks(const ast::Expression& e,
                                                 slang::SourceLocation sl) {
    // Nothing for a delay of 2^64 ticks or more, which takes the time past
    // the largest time (SCHEDULER_SPEC.md 8).
    const std::optional<slang::ConstantValue> cv = constantValue(e);
    if (!cv) unsupported(sl, "delay that is not a constant");
    return delayTicks(*cv, sl);
}

bool Lowerer::isDelay(const ast::TimingControl& t) {
    return t.kind == ast::TimingControlKind::Delay ||
           t.kind == ast::TimingControlKind::OneStepDelay;
}

std::optional<std::uint64_t> Lowerer::delayTicks(const ast::TimingControl& t,
                                                 slang::SourceLocation sl) {
    // A step is one unit of the precision of the whole design, and so one
    // tick, whatever the time scale of its place is (3.14.3).
    if (t.kind == ast::TimingControlKind::OneStepDelay) return 1;
    return delayTicks(t.as<ast::DelayControl>().expr, sl);
}

std::optional<std::uint64_t> Lowerer::delayTicks(const slang::ConstantValue& value,
                                                 slang::SourceLocation sl) {
    const auto* const cv = &value;
    if (cv->isInteger()) {
        // x or z: 0. Negative: read as an unsigned 64-bit time (9.4.1).
        const slang::SVInt& v = cv->integer();
        if (v.hasUnknown()) return 0;
        std::optional<std::uint64_t> n;
        if (v.isSigned() && v.isNegative())
            n = (v.getBitWidth() < 64 ? v.sext(64) : v.trunc(64)).as<std::uint64_t>();
        else if (v.getActiveBits() <= 64)
            n = v.as<std::uint64_t>();
        if (!n) return std::nullopt;
        return sir::delayTicks(*n, timeScale(), precision());
    }
    if (!cv->isReal() && !cv->isShortReal()) unsupported(sl, "this delay value");
    const double r = cv->isReal() ? double(cv->real()) : double(cv->shortReal());
    // NaN and the infinities convert to x (VALUE_SEMANTICS.md 7.4), and a
    // delay of x is 0.
    if (std::isnan(r) || std::isinf(r)) return 0;
    const sir::TimeScale ts = timeScale();
    if (r >= 0) return sir::delayTicksReal(r, ts, precision());
    // Negative: the steps of the precision as delayValue counts them at run
    // time, rounded half away from zero, their low 64 bits read as an
    // unsigned count (9.4.1), then scaled; 2^64 ticks or more is past the
    // largest time.
    double unitSteps = 1;
    for (int i = ts.precision; i < ts.unit; ++i)
        unitSteps *= 10;
    const double low = std::fmod(-std::round(r * unitSteps), 18446744073709551616.0);
    const std::uint64_t n = std::uint64_t{0} - static_cast<std::uint64_t>(low);
    return sir::delayTicks(n, sir::TimeScale{ts.precision, ts.precision}, precision());
}

std::optional<slang::ConstantValue> Lowerer::delayMember(const ast::Expression& e,
                                                         std::int32_t member) {
    const auto as = [](slang::ConstantValue value, const ast::Type& declared) {
        const auto& type = declared.getCanonicalType();
        if (type.isIntegral())
            return value.convertToInt(type.getBitWidth(), type.isSigned(), type.isFourState());
        if (!type.isFloating()) return value;
        return type.getBitWidth() == 64 ? value.convertToReal() : value.convertToShortReal();
    };
    switch (e.kind) {
        case ast::ExpressionKind::MinTypMax: {
            const auto& three = e.as<ast::MinTypMaxExpression>();
            const auto& one = member < 0 ? three.min() : member == 0 ? three.typ() : three.max();
            auto inner = delayMember(one, member);
            return inner ? inner : constantValue(one);
        }
        case ast::ExpressionKind::Conversion: {
            auto inner = delayMember(e.as<ast::ConversionExpression>().operand(), member);
            return inner ? std::optional(as(std::move(*inner), *e.type)) : std::nullopt;
        }
        case ast::ExpressionKind::NamedValue:
        case ast::ExpressionKind::HierarchicalValue: {
            const auto& symbol = e.as<ast::ValueExpressionBase>().symbol;
            const auto* initial = symbol.kind == ast::SymbolKind::Parameter ||
                                          symbol.kind == ast::SymbolKind::Specparam
                                      ? symbol.getInitializer()
                                      : nullptr;
            if (initial == nullptr) return std::nullopt;
            const auto* around = std::exchange(evalSymbol_, &symbol);
            auto inner = delayMember(*initial, member);  // With its conversion (6.20.2).
            evalSymbol_ = around;
            return inner && valueReplaced(symbol) ? std::nullopt : inner;
        }
        default: return std::nullopt;
    }
}

std::vector<sir::DelayChoice> Lowerer::delayChoices(std::span<const ast::Expression* const> delays,
                                                    const DelayTicks& ticks) {
    std::vector<sir::DelayChoice> made;
    bool any = false;
    for (const auto* delay : delays) {
        std::array<std::int64_t, 3> values{};
        for (std::size_t which = 0; delay != nullptr && which < values.size(); ++which) {
            auto value = delayMember(*delay, static_cast<std::int32_t>(which) - 1);
            any = any || value;
            if (!value) value = constantValue(*delay);
            if (!value || (!value->isInteger() && !value->isReal() && !value->isShortReal()))
                return {};
            const auto count = ticks(*value);
            if (!count) return {};
            values.at(which) = *count;
        }
        made.push_back({values[0], values[1], values[2]});
    }
    return any ? made : std::vector<sir::DelayChoice>{};
}

std::vector<sir::DelayChoice> Lowerer::delayChoices(const ast::TimingControl& delay,
                                                    const ast::Scope& place) {
    std::vector<const ast::Expression*> written;
    if (const auto* one = delay.as_if<ast::DelayControl>())
        written = {&one->expr};
    else if (const auto* three = delay.as_if<ast::Delay3Control>())
        for (const auto* e : {&three->expr1, three->expr2, three->expr3})
            if (e != nullptr) written.push_back(e);
    const auto* around = std::exchange(evalSymbol_, &place.asSymbol());
    const auto scale = std::exchange(b_.scale, timeScaleOf(place));
    auto made = delayChoices(written, [&](const slang::ConstantValue& value) {
        return signedTicks(delayTicks(value, delay.sourceRange.start()));
    });
    b_.scale = scale;
    evalSymbol_ = around;
    return made;
}

std::optional<std::int64_t> Lowerer::signedTicks(std::optional<std::uint64_t> ticks) {
    if (!ticks || *ticks > static_cast<std::uint64_t>(INT64_MAX)) return std::nullopt;
    return static_cast<std::int64_t>(*ticks);
}

Val Lowerer::delayConstant(std::optional<std::uint64_t> ticks) {
    // 2^64 for a delay past the largest time: a run-time error when it
    // runs (SIR_SPEC.md 1).
    if (!ticks) return constantWords(sir::u2(65), {0, 1}, {0, 0});
    return constant(sir::u2(64), *ticks);
}

Val Lowerer::delayValue(const ast::TimingControl& t, slang::SourceLocation sl) {
    if (const auto* delay = t.as_if<ast::DelayControl>()) return delayValue(delay->expr, sl);
    return delayConstant(delayTicks(t, sl));
}

Val Lowerer::delayValue(const ast::Expression& e, slang::SourceLocation sl) {
    if (constantValue(e)) {
        observeRuntimeConstant(e);
        return delayConstant(delayTicks(e, sl));
    }
    // The same conversion at run time (SCHEDULER_SPEC.md 1, 8): an integral
    // delay is a count of time units, so it only scales to ticks; a real
    // one is rounded to the precision, half away from zero as any real to
    // integer conversion (VALUE_SEMANTICS.md 1.5), and then scaled. A
    // negative delay is read as a 64-bit unsigned value, and x or z as 0
    // (wait.delay, 9.4.1). Nothing is cut off: the ticks are counted in as
    // many bits as they need, and 2^64 or more takes the time past the
    // largest time (SIR_SPEC.md 1).
    const auto pow10 = [](int n) {
        std::uint64_t f = 1;
        for (int i = 0; i < n; ++i)
            f *= 10;
        return f;
    };
    const sir::TimeScale ts = timeScale();
    const sir::Type t64 = sir::u4(64);
    Val v = lowerTimingExpr(e);
    int scale = ts.unit - precision();
    if (e.type->isFloating()) {
        const sir::Type real{sir::TypeKind::Real, 0};
        v = coerce(v, real, sl);
        v = emit(Op::Mul, real,
                 {v.op, realConstant(real, static_cast<double>(pow10(ts.unit - ts.precision))).op},
                 sl);
        // A real up to the largest one takes 1024 bits; a negative one is a
        // 64-bit unsigned value as above.
        const sir::Type wide = sir::u4(1088);
        const Val all = emit(Op::Rtoi, wide, {v.op}, sl);
        const Val low = coerce(emit(Op::Rtoi, t64, {v.op}, sl), wide, sl);
        const Val negative = compareValues(Op::Lt, v, realConstant(real, 0.0), sl);
        v = emit(Op::Select, wide, {negative.op, low.op, all.op}, sl);
        scale = ts.precision - precision();
    } else if (e.type->isIntegral()) {
        const std::uint32_t w = e.type->getBitWidth();
        v = coerce(v, w <= 64 ? t64 : sir::u4(w), sl);
    } else {
        unsupported(sl, "delay of this type");
    }
    if (scale == 0) return v;
    // pow10(scale) is below 2^64: 64 more bits hold the product.
    const sir::Type wt = sir::u4(v.type.width + 64);
    v = coerce(v, wt, sl);
    return emit(Op::Mul, wt, {v.op, constant(wt, pow10(scale)).op}, sl);
}

// --- Expressions -------------------------------------------------------------

void Lowerer::staticPrefixRead(const ast::Expression& e, sir::SlotId leaf, std::size_t firstRead) {
    if (b_.reads.size() == firstRead) return;
    const auto ranges = sensitivityOf(e, leaf);
    if (!ranges) return;
    b_.reads.resize(firstRead);
    for (const sir::SlotRange& r : *ranges)
        noteRead(r);
}

std::optional<std::vector<sir::SlotRange>> Lowerer::sensitivityOf(const ast::Expression& e,
                                                                  sir::SlotId first) {
    if (evalSymbol_ == nullptr) return std::nullopt;
    // Only @*, comb and latch take an implicit sensitivity; a function keeps
    // the prefix for its eventual comb caller (narrowRead), and @* does not
    // look into the bodies of functions (9.2.2.2.2).
    bool star = b_.implicitWaits != 0;
    if (!b_.isSub && !star) {
        const sir::ProcessKind kind = proc().kind;
        star = kind == sir::ProcessKind::CombAt;
        if (!star && kind != sir::ProcessKind::Comb && kind != sir::ProcessKind::Latch)
            return std::nullopt;
    }
    // The selects from the variable. An index that is not a constant ends
    // the static prefix at what it selects from (11.5.3); the members
    // selected outside that prefix say how far the first leaf of `e` is
    // from the prefix's first one, and all of them how far it is from the
    // variable's (SIR_SPEC.md 4.2).
    std::vector<const ast::Expression*> indices;
    const ast::Expression* prefix = nullptr;
    std::uint32_t members = 0, outside = 0;
    const ast::Expression* cur = &e;
    for (;;) {
        cur = &cur->unwrapImplicitConversions();
        if (cur->kind == ast::ExpressionKind::ElementSelect) {
            const auto& select = cur->as<ast::ElementSelectExpression>();
            if (select.value().type->getCanonicalType().kind !=
                ast::SymbolKind::FixedSizeUnpackedArrayType)
                return std::nullopt;
            indices.push_back(&select.selector());
            if (!constInt(select.selector())) {
                prefix = &select.value();
                outside = members;
            }
            cur = &select.value();
        } else if (isUnpackedMember(*cur)) {
            const auto& m = cur->as<ast::MemberAccessExpression>();
            if (m.member.kind != ast::SymbolKind::Field) return std::nullopt;
            members += leafOffset(theRecord(*m.value().type), m.member.as<ast::FieldSymbol>());
            cur = &m.value();
        } else {
            break;
        }
    }
    std::vector<sir::SlotRange> ranges;
    if (star) {
        // @*: the identifier, every leaf of the variable (9.4.2.2).
        const std::uint32_t leaves = leafCount(*cur->type);
        for (std::uint32_t k = 0; k < leaves; ++k)
            ranges.push_back({sir::SlotId{first.index() - members + k}, 0, 0, 0, 0});
        return ranges;
    }
    std::reverse(indices.begin(), indices.end());
    // Unpacked arrays are flattened in declaration order: the elements
    // that the first n indices, all constants, select in a slot.
    const auto elements =
        [&](const sir::Slot& slot,
            std::size_t n) -> std::optional<std::pair<std::uint32_t, std::uint32_t>> {
        std::uint64_t at = 0, count = sir::elementCount(slot);
        for (std::size_t d = 0; d < n; ++d) {
            const std::int64_t index = *constInt(*indices[d]);
            const std::int64_t left = slot.dims[d].left, right = slot.dims[d].right;
            const auto extent = static_cast<std::uint64_t>(std::abs(left - right) + 1);
            const std::int64_t offset = left <= right ? index - left : left - index;
            if (offset < 0 || static_cast<std::uint64_t>(offset) >= extent) return std::nullopt;
            count /= extent;
            at += static_cast<std::uint64_t>(offset) * count;
        }
        return std::pair{static_cast<std::uint32_t>(at), static_cast<std::uint32_t>(count)};
    };
    // The leaves from `base` on, `leaves` of them, with the elements that
    // the first `fixed` indices select in each.
    const auto under = [&](std::uint32_t base, std::uint32_t leaves, std::size_t fixed) {
        for (std::uint32_t k = 0; k < leaves; ++k) {
            const sir::SlotId id{base + k};
            const sir::Slot& slot = design_.slot(id);
            if (fixed > slot.dims.size()) return false;
            if (fixed == 0) {
                ranges.push_back({id, 0, 0, 0, 0});
                continue;
            }
            const auto range = elements(slot, fixed);
            if (!range) return false;
            ranges.push_back({id, range->first, range->second, 0, 0});
        }
        return true;
    };
    if (prefix == nullptr) {
        // A static path is its own prefix: the elements it selects, in each
        // leaf of `e`.
        if (indices.empty() || !under(first.index(), leafCount(*e.type), indices.size()))
            return std::nullopt;
        return ranges;
    }
    // The expansion of the prefix: every leaf under it, and of each the
    // elements that the constant indices in front select. With arr[i].f the
    // other members of arr's elements are read too, in their own slots.
    std::size_t fixed = 0;
    while (constInt(*indices[fixed]))
        ++fixed;
    if (!under(first.index() - outside, leafCount(*prefix->type), fixed)) return std::nullopt;
    return ranges;
}

bool Lowerer::throughTag(const ast::Expression& e) {
    for (const ast::Expression* x = &e;;) {
        if (const auto* element = x->as_if<ast::ElementSelectExpression>())
            x = &element->value();
        else if (const auto* range = x->as_if<ast::RangeSelectExpression>())
            x = &range->value();
        else if (const auto* member = x->as_if<ast::MemberAccessExpression>()) {
            x = &member->value();
            if (x->type->isTaggedUnion()) return true;
        } else
            return false;
    }
}

bool Lowerer::readsStaticPrefix(const ast::Expression& e, const ast::Expression& base) {
    if (evalSymbol_ == nullptr) return false;
    // A member of a tagged union is read with the tag (11.9).
    if (throughTag(e)) return false;
    // Only comb/latch consume longest-static-prefix reads. Keep function
    // reads precise for their eventual comb caller, independent of which
    // caller first caused the function to be lowered.
    if (!b_.isSub && proc().kind != sir::ProcessKind::Comb &&
        proc().kind != sir::ProcessKind::Latch)
        return false;
    if (sideEffects(e) || untrustedPath(e)) return false;
    ast::EvalContext pathContext(*evalSymbol_, ast::EvalFlags::SpecparamsAllowed);
    const ast::ValuePath parent(base, pathContext);
    // A dynamic ancestor ends the static prefix: mem[i][2] still reads
    // all of mem. An expression such as (a + b)[2] reads both whole operands.
    if (!parent.isFullyStatic() || parent.lsp == nullptr) return false;
    // Reading a modport expression can read several operands or compute
    // bits through carries. Only a connection that is itself a static
    // storage path lets the caller narrow the last underlying read.
    std::set<const ast::ValueSymbol*> indirect;
    for (const ast::ValueSymbol* root = parent.rootSymbol();
         root != nullptr && root->kind == ast::SymbolKind::ModportPort;) {
        if (!indirect.insert(root).second) return false;
        const auto* connection = root->as<ast::ModportPortSymbol>().getConnectionExpr();
        if (connection == nullptr || sideEffects(*connection) || untrustedPath(*connection))
            return false;
        const ast::ValuePath connected(*connection, pathContext);
        if (!connected.isFullyStatic() || connected.lsp == nullptr) return false;
        root = connected.rootSymbol();
    }
    return true;
}

void Lowerer::narrowRead(const ast::Expression& e, const ast::Expression& base,
                         std::size_t firstRead) {
    if (b_.reads.size() == firstRead || !readsStaticPrefix(e, base)) return;
    auto& read = b_.reads.back();
    ast::EvalContext pathContext(*evalSymbol_, ast::EvalFlags::SpecparamsAllowed);
    const ast::ValuePath parent(base, pathContext), selected(e, pathContext);
    if (!selected.isFullyStatic() || selected.lsp == nullptr) return;
    const auto [parentLo, parentHi] = parent.lspBounds;
    const auto [lo, hi] = selected.lspBounds;
    if (lo < parentLo || hi > parentHi) return;
    // For a static path, its last read is the value's storage. Its constant
    // selectors add no reads. Keep the unpacked element range and offset
    // within a previously selected packed parent.
    read.lsb += static_cast<std::uint32_t>(lo - parentLo);
    read.width = static_cast<std::uint32_t>(hi - lo + 1);
    read.twoState = !e.type->isFourState() && sir::isFourState(design_.slot(read.slot).type);
}

void Lowerer::zeroReplicationEffects(const ast::Expression& e) {
    if (e.kind != ast::ExpressionKind::Replication) return;
    const ast::Expression& operand = e.as<ast::ReplicationExpression>().concat();
    if (!sideEffects(operand)) return;
    // The operand is a concatenation; its operands of no bits are
    // replications by zero in turn.
    if (operand.kind == ast::ExpressionKind::Concatenation) {
        for (const ast::Expression* op : operand.as<ast::ConcatenationExpression>().operands())
            if (op->type->isVoid())
                zeroReplicationEffects(*op);
            else
                (void)lowerExpr(*op);
        return;
    }
    (void)lowerExpr(operand);
}

Val Lowerer::lowerExpr(const ast::Expression& e) {
    const auto value = lowerValue(e);
    // What a function for VPI has computed by here, in a block that each call
    // executes, is the value of this part of its expression too.
    if (parts_ != nullptr && b_.block == sir::kEntryBlock) (*parts_)[&e] = value;
    return value;
}

Val Lowerer::lowerValue(const ast::Expression& e) {
    const slang::SourceLocation sl = e.sourceRange.start();
    checkStack(sl);
    if (!substitutions_.empty())
        if (const auto it = substitutions_.find(&e); it != substitutions_.end()) return it->second;
    if (!heldValues_.empty())
        if (const auto it = heldValues_.find(&e); it != heldValues_.end())
            return emit(Op::Fload, it->second.second, {Operand::frame(it->second.first)}, sl);
    if (!capturedCasts_.empty())
        if (const auto it = capturedCasts_.find(&e); it != capturedCasts_.end()) {
            noteRead({it->second});
            return emit(Op::Load, design_.slot(it->second).type, {Operand::slot(it->second)}, sl);
        }
    if (sampleReads_ != nullptr && currentCast(e)) return currentValue(e);
    if (const auto terminal = interconnectTerminal(e)) return loadPlace(*terminal, sl);
    if (e.type->isAssociativeArray() && isPattern(e))
        return associativePattern(e, std::nullopt, {typeOf(*e.type, sl)}).front();
    if (auto property = classPlace(e, sl)) return loadPlace(*property, sl);
    // slang's constant, unless something in the expression is not pure.
    // The walks over the whole expression come last, only for a constant:
    // asked at every step of a long chain they would cost its square.
    const slang::ConstantValue* cv = e.getConstant();
    if (cv != nullptr && (e.type->isIntegral() || e.type->isFloating()) &&
        (cv->isInteger() || cv->isReal() || cv->isShortReal()) &&
        e.kind != ast::ExpressionKind::Assignment && e.kind != ast::ExpressionKind::Call &&
        !sideEffects(e) && !untrustedConstant(e) && !hasConditionChecks(e))
        return constantFrom(*cv, typeOf(*e.type, sl), sl);

    if (expressionCoverage_) {
        const auto sites = codeSites_.find(instance_);
        if (sites != codeSites_.end()) {
            const auto it = sites->second.logical.find(&e);
            if (it != sites->second.logical.end()) return lowerCoveredExpression(e, it->second);
        }
    }
    switch (e.kind) {
        case ast::ExpressionKind::ArbitrarySymbol: {
            if (const auto* vi = e.type->getCanonicalType().as_if<ast::VirtualInterfaceType>();
                vi && vi->isRealIface) {
                const auto found = instanceIds_.find(&vi->iface);
                if (found != instanceIds_.end())
                    return constant(interfaceType(*vi, sl),
                                    std::uint64_t{found->second.index()} + 1);
                if (!instancesDeclared_) {
                    auto value = constant(interfaceType(*vi, sl), 0);
                    laterInterfaces_.push_back({value.op.asConst(), &vi->iface, sl});
                    return value;
                }
            }
            unsupported(sl, "symbol used as a value");
        }
        case ast::ExpressionKind::NewCovergroup:
            return lowerCoverageNew(e.as<ast::NewCovergroupExpression>());
        case ast::ExpressionKind::NewClass: return lowerClassNew(e.as<ast::NewClassExpression>());
        case ast::ExpressionKind::CopyClass:
            return emit(Op::ObjectCopy, typeOf(*e.type, sl),
                        {lowerExpr(e.as<ast::CopyClassExpression>().sourceExpr()).op}, sl);
        case ast::ExpressionKind::NewArray: return lowerContainerValue(e);
        case ast::ExpressionKind::UnboundedLiteral:
            if (!queueLast_.empty()) return queueLast_.back();
            unsupported(sl, "unbounded literal outside a queue selector");
        case ast::ExpressionKind::MinTypMax:
            // slang chooses the branch for the whole compilation; only
            // that expression is evaluated, even when it is not constant.
            return lowerExpr(e.as<ast::MinTypMaxExpression>().selected());
        case ast::ExpressionKind::IntegerLiteral:
            return constantFrom(slang::ConstantValue(e.as<ast::IntegerLiteral>().getValue()),
                                typeOf(*e.type, sl), sl);
        case ast::ExpressionKind::UnbasedUnsizedIntegerLiteral:
            return constantFrom(
                slang::ConstantValue(e.as<ast::UnbasedUnsizedIntegerLiteral>().getValue()),
                typeOf(*e.type, sl), sl);
        case ast::ExpressionKind::TimeLiteral: {
            // A time literal is a realtime value scaled to the time unit of
            // its scope, not rounded to its precision (5.8); slang gives
            // that value. A delay rounds it (delayTicks, delayValue).
            const std::optional<slang::ConstantValue> cv = constantValue(e);
            if (!cv || !cv->isReal()) unsupported(sl, "expression 'TimeLiteral'");
            return constantFrom(*cv, typeOf(*e.type, sl), sl);
        }
        case ast::ExpressionKind::RealLiteral:
            return constantFrom(
                slang::ConstantValue(slang::real_t(e.as<ast::RealLiteral>().getValue())),
                typeOf(*e.type, sl), sl);
        case ast::ExpressionKind::NullLiteral: {
            // null: the handle 0 (VALUE_SEMANTICS.md 7.8; class handles
            // are P4).
            if (e.type->isClass()) return constant(typeOf(*e.type, sl), 0);
            if (!e.type->isNull() && !e.type->isCHandle()) unsupported(sl, "null of this type");
            return nullHandle();
        }
        case ast::ExpressionKind::StringLiteral:
            return constantFrom(e.as<ast::StringLiteral>().getIntValue(), typeOf(*e.type, sl), sl);
        case ast::ExpressionKind::NamedValue:
        case ast::ExpressionKind::HierarchicalValue: {
            const ast::Symbol& sym = e.as<ast::ValueExpressionBase>().symbol;
            if (b_.defaultReceiver && e.isThisHandle())
                return coerce(*b_.defaultReceiver, typeOf(*e.type, sl), sl);
            if (const auto id = boundSampleSlot(e)) {
                noteRead({*id});
                return emit(Op::Load, design_.slot(*id).type, {Operand::slot(*id)}, sl);
            }
            // A local variable of a concurrent assertion (16.10), or a value that
            // an instance of a procedural one keeps (16.14.6.1).
            if (const auto it = assertionLocals_.find(&sym); it != assertionLocals_.end()) {
                noteRead({it->second});
                return emit(Op::Load, design_.slot(it->second).type, {Operand::slot(it->second)},
                            sl);
            }
            // The item of an array method's with clause, bound by the method.
            if (const auto it = iterators_.find(&sym); it != iterators_.end()) {
                if (const auto* value = std::get_if<Val>(&it->second)) return *value;
                unsupported(sl, "unpacked array method item used as a whole value here");
            }
            if (sym.kind == ast::SymbolKind::Parameter)
                return constantOf(*e.type, sym.as<ast::ParameterSymbol>().getValue(), sl);
            // A specparam is a constant like a parameter (6.20.5).
            if (sym.kind == ast::SymbolKind::Specparam)
                return constantFrom(sym.as<ast::SpecparamSymbol>().getValue(), typeOf(*e.type, sl),
                                    sl);
            if (sym.kind == ast::SymbolKind::EnumValue)
                return constantFrom(sym.as<ast::EnumValueSymbol>().getValue(), typeOf(*e.type, sl),
                                    sl);
            if (sym.kind == ast::SymbolKind::ModportPort) {
                // A modport port reads what it connects to: a member of the
                // interface instance, or the expression of a modport
                // expression (25.5, 25.5.4).
                const ast::Expression* c = sym.as<ast::ModportPortSymbol>().getConnectionExpr();
                if (c == nullptr) unsupported(sl, "modport port with no connection");
                return coerce(lowerExpr(*c), typeOf(*e.type, sl), sl);
            }
            if (const auto* part = refPart(e))
                return coerce(lowerExpr(*part), typeOf(*e.type, sl), sl);
            if (recordOf(*e.type).has_value())
                unsupported(sl, "unpacked structure used as a whole here");
            if (const std::optional<sir::FrameVarId> f = findFrameVar(sym)) {
                const sir::FrameVar& fv = frameVar(*f);
                if (!fv.dims.empty()) unsupported(sl, "an unpacked array as a value");
                // A ref argument reads what it refers to (SIR_SPEC.md 8).
                if (fv.type.kind == sir::TypeKind::Ref)
                    return emit(Op::LoadRef, fv.target, {Operand::frame(*f)}, sl);
                const auto read = emit(Op::Fload, fv.type, {Operand::frame(*f)}, sl);
                return sir::isClass(fv.type) ? coerce(read, typeOf(*e.type, sl), sl) : read;
            }
            if (!isVariable(sym) && sym.kind != ast::SymbolKind::Net)
                unsupported(sl, "reference to a " + std::string(ast::toString(sym.kind)));
            if (!inSlot(sym))
                unsupported(sl, "automatic variable '" + std::string(sym.name) + "' here");
            const sir::SlotId s = slotOf(sym.as<ast::ValueSymbol>(), sl);
            if (!design().slot(s).dims.empty()) unsupported(sl, "an unpacked array as a value");
            noteRead({s, 0, 0, 0, 0});
            return emit(Op::Load, design().slot(s).type, {Operand::slot(s)}, sl);
        }
        case ast::ExpressionKind::ElementSelect: return lowerElementSelect(e);
        case ast::ExpressionKind::RangeSelect: return lowerRangeSelect(e);
        case ast::ExpressionKind::SimpleAssignmentPattern:
        case ast::ExpressionKind::StructuredAssignmentPattern:
        case ast::ExpressionKind::ReplicatedAssignmentPattern: {
            if (isDynamicContainer(*e.type)) return lowerContainerValue(e);
            // A pattern of a packed type is the concatenation of its
            // elements, the first one most significant (10.9).
            if (!e.type->isIntegral())
                unsupported(sl, kindWords("expression", ast::toString(e.kind)));
            std::vector<Operand> ops;
            std::uint32_t width = 0;
            bool four = false;
            for (const ast::Expression* el : patternElements(e)) {
                const Val v = lowerExpr(*el);
                if (!sir::isIntegral(v.type)) unsupported(sl, "an element of this type");
                ops.push_back(v.op);
                width += v.type.width;
                four = four || sir::isFourState(v.type);
            }
            if (ops.empty()) unsupported(sl, "an empty pattern");
            const Val c = emit(Op::Concat, integral(four, false, width), std::move(ops), sl);
            return coerce(c, typeOf(*e.type, sl), sl);
        }
        case ast::ExpressionKind::MemberAccess: {
            const auto& member = e.as<ast::MemberAccessExpression>();
            if (member.value().type->isVirtualInterface())
                return loadPlace(interfaceMember(member, sl), sl);
            if (const auto option = coverageOptionAccess(e))
                return lowerCoverageOption(*option, sl);
            // A value parameter of a class selected through a handle: its
            // value, as where it is named (8.5). Like a static property
            // (storageOf), the handle's effects happen and it is not
            // dereferenced, so a null handle selects the value too.
            if (member.member.kind == ast::SymbolKind::Parameter &&
                !member.member.as<ast::ParameterSymbol>().getType().isUnpackedArray()) {
                lowerExpr(member.value());
                return constantOf(*e.type, member.member.as<ast::ParameterSymbol>().getValue(), sl);
            }
            if (overlayAround(e) != nullptr) return lowerOverlaid(e, sl);
            if (isUnpackedMember(e)) {
                // A member of an unpacked structure: its own slot or frame
                // variable (SIR_SPEC.md 4.2).
                if (inLeaves(*e.type)) unsupported(sl, "unpacked structure used as a whole here");
                const std::optional<Storage> st = storageOf(e, sl);
                if (!st) unsupported(sl, "expression 'MemberAccess'");
                if (isArrayLeaf(*st)) unsupported(sl, "an unpacked array as a value");
                return coerce(loadStorage(*st, sl), typeOf(*e.type, sl), sl);
            }
            // A member of a packed structure or union: its bits, from the
            // field's offset (0 in a union).
            const auto& m = e.as<ast::MemberAccessExpression>();
            const ast::Type& vt = m.value().type->getCanonicalType();
            if (!vt.isIntegral() || m.member.kind != ast::SymbolKind::Field)
                unsupported(sl, "expression 'MemberAccess'");
            const auto firstRead = b_.reads.size();
            const Val v = lowerExpr(m.value());
            if (vt.isTaggedUnion())
                if (const auto tag = packedTag(v, vt.as<ast::PackedUnionType>(), sl))
                    checkTag(*tag, m.member.as<ast::FieldSymbol>(), sl);
            narrowRead(e, m.value(), firstRead);
            const std::uint32_t w = e.type->getBitWidth();
            const std::uint64_t lsb =
                vt.isPackedUnion() ? 0 : m.member.as<ast::FieldSymbol>().bitOffset;
            const Val r = emit(Op::Partsel, integral(sir::isFourState(v.type), false, w),
                               {v.op, constant(sir::u2(32), lsb).op}, sl);
            return coerce(r, typeOf(*e.type, sl), sl);
        }
        case ast::ExpressionKind::Inside: {
            const auto& in = e.as<ast::InsideExpression>();
            const Val v = lowerExpr(in.left());
            // The standard leaves the order of these open, and a case inside
            // item, which has one, takes the order of its case (12.5.4).
            for (const ast::Expression* m : in.rangeList())
                if (sideEffects(*m)) unsupported(sl, "set member with side effects");
            return coerce(lowerInside(v, in.rangeList(), sl), typeOf(*e.type, sl), sl);
        }
        case ast::ExpressionKind::Dist: {
            // In an assertion, `inside` without the weights (16.14.2).
            const auto& dist = e.as<ast::DistExpression>();
            std::vector<const ast::Expression*> values;
            for (const auto& item : dist.items())
                values.push_back(&item.value);
            return coerce(lowerInside(lowerExpr(dist.left()), values, sl), typeOf(*e.type, sl), sl);
        }
        case ast::ExpressionKind::Streaming:
            return lowerStream(e.as<ast::StreamingConcatenationExpression>(), sl);
        case ast::ExpressionKind::TaggedUnion:
            return lowerTagged(e.as<ast::TaggedUnionExpression>());
        case ast::ExpressionKind::UnaryOp: return lowerUnary(e);
        case ast::ExpressionKind::BinaryOp: return lowerBinary(e);
        case ast::ExpressionKind::ConditionalOp: {
            const auto& c = e.as<ast::ConditionalExpression>();
            if (isDynamicContainer(*e.type) || e.type->isAssociativeArray())
                return lowerContainerConditional(c, sl);
            if (isOverlay(*e.type)) return lowerOverlayConditional(c, sl);
            const Type resultType = typeOf(*e.type, sl);
            Val cond = conditionalPredicate(c);
            // An x or z condition merges integral sides bit by bit, and the
            // bits that differ are x (11.4.11): the result is 4-state when
            // the condition is, also where both sides have one 2-state type
            // that slang keeps as the type of the expression (an
            // enumeration).
            const bool merges = sir::isIntegral(resultType) && !sir::isFourState(resultType) &&
                                sir::isFourState(cond.type);
            const Type rt =
                merges ? integral(true, sir::isSigned(resultType), resultType.width) : resultType;
            // The type the expression gives: that of slang, or its 4-state
            // form when the sides merge.
            const Type shownType = merges ? rt : resultType;
            const auto branch = [&](const ast::Expression& expression) {
                return coerce(lowerExpr(expression), rt, sl);
            };
            if (cond.type.kind == sir::TypeKind::Event)
                cond = eventIsSet(cond, true, sl);
            else if (cond.type.width != 1 || sir::isSigned(cond.type))
                cond =
                    emit(Op::Truth, integral(sir::isFourState(cond.type), false, 1), {cond.op}, sl);
            if (branchCoverage_) hitConditional(c, cond);
            if (e.type->isNull()) {
                // null and null give null, whatever the condition (11.4.11):
                // a constant, which takes the type of any handle.
                if (sideEffects(c.left()) || sideEffects(c.right()))
                    unsupported(sl, "a null of ?: with side effects");
                return nullHandle();
            }
            // What stands for a left side that was skipped: the 0, the
            // empty string or the null handle of the result type. select
            // does not read it when the condition is 0.
            const auto skippedLeft = [&]() -> std::optional<Val> {
                if (sir::isIntegral(rt) || isReal(rt) || e.type->isClass()) return constant(rt, 0);
                if (rt.kind == sir::TypeKind::String) return stringConstant("");
                return std::nullopt;
            };
            const bool guarded =
                skippable(c.left()) || skippable(c.right()) || condX_ ||
                (branchCoverage_ &&
                 (containsConditional(c.left()) || containsConditional(c.right()))) ||
                (expressionCoverage_ &&
                 (containsCoveredExpression(c.left()) || containsCoveredExpression(c.right())));
            if (const std::optional<Val> skipped = guarded ? skippedLeft() : std::nullopt) {
                // Only the side a known condition picks is evaluated; both
                // when it is x or z (VALUE_SEMANTICS.md 3.9, 11.4.11). Each
                // side is lowered once, so that a chain of conditionals
                // stays linear: the left side unless the condition is 0, the
                // right side unless it is 1, and select picks or merges.
                const sir::BlockId evalLeft = newBlock();
                const sir::BlockId afterLeft = newBlock();
                const Val left = blockParam(afterLeft, rt);
                const Val isZero =
                    emit(Op::Ceq, sir::u2(1), {cond.op, constant(cond.type, 0).op}, sl);
                terminate(Op::BrIf,
                          {isZero.op, Operand::block(afterLeft, 1), skipped->op,
                           Operand::block(evalLeft)},
                          sl);
                setBlock(evalLeft);
                const Val l = branch(c.left());
                terminate(Op::Br, {Operand::block(afterLeft, 1), l.op}, sl);
                setBlock(afterLeft);
                const auto mergeRight = [&]() {
                    const Val r = branch(c.right());
                    return emit(Op::Select, rt, {cond.op, left.op, r.op}, sl);
                };
                // An integral literal can be merged directly. Reading it never needs a guard,
                // even when the true arm must avoid an invalid array access or a side effect.
                const auto rightKind = c.right().unwrapImplicitConversions().kind;
                if (sir::isIntegral(rt) &&
                    (rightKind == ast::ExpressionKind::IntegerLiteral ||
                     rightKind == ast::ExpressionKind::UnbasedUnsizedIntegerLiteral))
                    return coerce(mergeRight(), shownType, sl);
                const sir::BlockId evalRight = newBlock();
                const sir::BlockId join = newBlock();
                const Val result = blockParam(join, rt);
                const Val isOne =
                    emit(Op::Ceq, sir::u2(1), {cond.op, constant(cond.type, 1).op}, sl);
                terminate(Op::BrIf,
                          {isOne.op, Operand::block(join, 1), left.op, Operand::block(evalRight)},
                          sl);
                setBlock(evalRight);
                const Val merged = mergeRight();
                terminate(Op::Br, {Operand::block(join, 1), merged.op}, sl);
                setBlock(join);
                return coerce(result, shownType, sl);
            }
            if (guarded) {
                // The same for a result of a type that has no value to
                // stand for a skipped side: the sides are lowered again in
                // the block for an x or z condition.
                const sir::BlockId first = newBlock();
                const sir::BlockId notOne = newBlock();
                const sir::BlockId second = newBlock();
                const sir::BlockId both = newBlock();
                const sir::BlockId join = newBlock();
                const Val result = blockParam(join, rt);
                const Val isOne =
                    emit(Op::Ceq, sir::u2(1), {cond.op, constant(cond.type, 1).op}, sl);
                terminate(Op::BrIf, {isOne.op, Operand::block(first), Operand::block(notOne)}, sl);
                setBlock(notOne);
                const Val isZero =
                    emit(Op::Ceq, sir::u2(1), {cond.op, constant(cond.type, 0).op}, sl);
                terminate(Op::BrIf, {isZero.op, Operand::block(second), Operand::block(both)}, sl);
                setBlock(first);
                const Val l1 = branch(c.left());
                terminate(Op::Br, {Operand::block(join, 1), l1.op}, sl);
                setBlock(second);
                const Val r1 = branch(c.right());
                terminate(Op::Br, {Operand::block(join, 1), r1.op}, sl);
                setBlock(both);
                const Val l2 = branch(c.left());
                const Val r2 = branch(c.right());
                const Val merged = emit(Op::Select, rt, {cond.op, l2.op, r2.op}, sl);
                terminate(Op::Br, {Operand::block(join, 1), merged.op}, sl);
                setBlock(join);
                return coerce(result, shownType, sl);
            }
            const Val l = branch(c.left());
            const Val r = branch(c.right());
            return coerce(emit(Op::Select, rt, {cond.op, l.op, r.op}, sl), shownType, sl);
        }
        case ast::ExpressionKind::Concatenation: {
            if (isDynamicContainer(*e.type)) return lowerContainerValue(e);
            if (e.type->isString()) {
                // A string concatenation (11.4.12.2): every operand as a string.
                std::vector<Operand> ops;
                for (const ast::Expression* op : e.as<ast::ConcatenationExpression>().operands())
                    ops.push_back(coerce(lowerExpr(*op), Type{sir::TypeKind::String, 0}, sl).op);
                return emit(Op::Concat, Type{sir::TypeKind::String, 0}, std::move(ops), sl);
            }
            std::vector<Operand> ops;
            std::uint32_t width = 0;
            bool four = false;
            for (const ast::Expression* op : e.as<ast::ConcatenationExpression>().operands()) {
                if (op->type->isVoid()) {
                    // A replication by zero adds no bits, but its operand is
                    // evaluated once all the same (11.4.12.1).
                    zeroReplicationEffects(*op);
                    continue;
                }
                const Val v = lowerExpr(*op);
                ops.push_back(v.op);
                width += v.type.width;
                four = four || sir::isFourState(v.type);
            }
            if (width == 0) unsupported(sl, "a value of no bits");
            const Val v = emit(Op::Concat, integral(four, false, width), std::move(ops), sl);
            return coerce(v, typeOf(*e.type, sl), sl);
        }
        case ast::ExpressionKind::Replication: {
            const auto& r = e.as<ast::ReplicationExpression>();
            if (e.type->isString()) {
                // The count need not be constant (table 6-9).
                const Val n = lowerExpr(r.count());
                const Val v = coerce(lowerExpr(r.concat()), Type{sir::TypeKind::String, 0}, sl);
                return emit(Op::Repl, Type{sir::TypeKind::String, 0}, {n.op, v.op}, sl);
            }
            const std::optional<std::int64_t> n = constInt(r.count());
            if (!n || *n <= 0) unsupported(sl, "replication with this count");
            const Val v = lowerExpr(r.concat());
            const std::uint64_t width = static_cast<std::uint64_t>(*n) * v.type.width;
            if (width > UINT32_MAX) unsupported(sl, "a replication this wide");
            const Val count = constant(sir::u2(32), static_cast<std::uint64_t>(*n));
            const Val rv =
                emit(Op::Repl,
                     integral(sir::isFourState(v.type), false, static_cast<std::uint32_t>(width)),
                     {count.op, v.op}, sl);
            return coerce(rv, typeOf(*e.type, sl), sl);
        }
        case ast::ExpressionKind::Conversion: {
            const auto& c = e.as<ast::ConversionExpression>();
            if (changesOnlyBounds(e)) return lowerExpr(c.operand());
            if (isDynamicContainer(*e.type)) return lowerContainerValue(e);
            if (regroupsBits(e)) return castValue(e);
            const Type want = typeOf(*e.type, sl);
            if (c.operand().kind == ast::ExpressionKind::Streaming) {
                // A stream with dynamically sized data, or into a string
                // (VALUE_SEMANTICS.md 8).
                const auto& stream = c.operand().as<ast::StreamingConcatenationExpression>();
                if (dynamicStream(stream) || isString(want))
                    return streamValue(streamBits(stream, sl), want, sl);
            }
            if (isString(want) && c.operand().type->isIntegral() && !sideEffects(c.operand())) {
                // A constant integral value as a string, string literals and
                // their concatenations among them: its bytes without the
                // zero ones (VALUE_SEMANTICS.md 7.6), at any width.
                if (const std::optional<slang::ConstantValue> cv = constantValue(c.operand());
                    cv && cv->isInteger()) {
                    if (const std::optional<std::string> text = stringBytes(cv->integer())) {
                        observeRuntimeConstant(c.operand());
                        return stringConstant(*text);
                    }
                }
            }
            if (c.conversionKind == ast::ConversionKind::StreamingConcat) {
                // A stream is left-aligned in a wider target, zeros on the
                // right, then cast to the target's type (11.4.14).
                if (c.operand().kind != ast::ExpressionKind::Streaming || !sir::isIntegral(want))
                    unsupported(sl, "streaming into this target");
                Val st = lowerStream(c.operand().as<ast::StreamingConcatenationExpression>(), sl);
                if (st.type.width > want.width) unsupported(sl, "stream wider than its target");
                if (st.type.width < want.width) {
                    const Val zeros = constant(sir::u2(want.width - st.type.width), 0);
                    st = emit(Op::Concat, integral(sir::isFourState(st.type), false, want.width),
                              {st.op, zeros.op}, sl);
                }
                return coerce(st, want, sl);
            }
            const Val v = lowerExpr(c.operand());
            // An operand of a context-determined expression takes the type
            // of the expression (11.8.2); other conversions extend by the
            // operand's own sign (11.8.3).
            return c.conversionKind == ast::ConversionKind::Propagated ? propagate(v, want, sl)
                                                                       : coerce(v, want, sl);
        }
        case ast::ExpressionKind::Assignment:
            return lowerAssignment(e.as<ast::AssignmentExpression>());
        case ast::ExpressionKind::LValueReference:
            // The target of the assignment operator being lowered.
            if (b_.lvalueRefs.empty()) unsupported(sl, "expression 'LValueReference'");
            return coerce(b_.lvalueRefs.back(), typeOf(*e.type, sl), sl);
        case ast::ExpressionKind::Call: return lowerCallExpression(e, sl);
        default: unsupported(sl, kindWords("expression", ast::toString(e.kind)));
    }
}

// The calls of lowerExpr, in a function of its own. lowerExpr recurses once
// per level of a nested expression, and the locals of these many forms would
// otherwise be in every level's frame: with AddressSanitizer, which gives each
// local its own slot, that frame grew to about 49 KB, and expressions nested
// as deep as slang accepts no longer fit in the front's stack (RUNTIME_ABI.md 5).
[[gnu::noinline]] Val Lowerer::lowerCallExpression(const ast::Expression& e,
                                                   const slang::SourceLocation sl) {
    const auto& call = e.as<ast::CallExpression>();
    // An end point of a sequence (16.13.6), as its detector keeps it.
    if (const auto it = sequenceMethods_.find({&e, propertyClock_}); it != sequenceMethods_.end()) {
        noteRead({it->second});
        return coerce(
            emit(Op::Load, design_.slot(it->second).type, {Operand::slot(it->second)}, sl),
            typeOf(*e.type, sl), sl);
    }
    if (const auto container = lowerContainerMethod(call, sl)) return *container;
    if (const auto index = lowerIteratorIndex(call, sl)) return *index;
    const std::string name(call.getSubroutineName());
    if (!call.isSystemCall()) return lowerCall(call);
    if (auto foreign = lowerForeignCall(call, sl)) return *foreign;
    if (auto mode = lowerModeMethod(call, sl)) return *mode;
    if (auto random = lowerRandomize(call, sl)) return *random;
    if (name == "triggered" && call.arguments().size() == 1 && isNamedEvent(*call.arguments()[0]))
        return lowerTriggered(*call.arguments()[0], typeOf(*e.type, sl), sl);
    if ((name == "$signed" || name == "$unsigned") && call.arguments().size() == 1)
        return coerce(lowerExpr(*call.arguments()[0]), typeOf(*e.type, sl), sl);
    if (name == "$time" || name == "$stime") {
        // $time is in the caller's time unit (SYSTEM_TASKS.md 5.1):
        // the VM divides the tick count by 10^(unit - precision).
        // $stime is its low 32 bits.
        const Val d = constant(sir::u2(64), ticksPerUnit(name, sl));
        const Val t = emit(Op::Syscall, sir::u4(64), {Operand::str("$time"), d.op}, sl);
        return name == "$time" ? t : coerce(t, typeOf(*e.type, sl), sl);
    }
    if ((name == "$timeunit" || name == "$timeprecision") && call.arguments().size() <= 1) {
        // The exponent of the unit or precision of the caller's design
        // element, of the instance named, of the compilation unit for
        // $unit, or of the simulation for $root, which is the global
        // precision (SYSTEM_TASKS.md 5.2, 20.4.1).
        const auto ts = scaledElement(call, sl).scale;
        const int x = name == "$timeunit" ? ts.unit : ts.precision;
        return coerce(
            constant(sir::s2(32), static_cast<std::uint64_t>(static_cast<std::int64_t>(x))),
            typeOf(*e.type, sl), sl);
    }
    if (name == "$cast" && call.arguments().size() == 2)
        return call.arguments()[0]->type->isClass() ? lowerClassCast(call, false)
                                                    : lowerValueCast(call, false);
    if (!sampledFunction(call).empty()) return lowerSampled(call);
    const auto args = call.arguments();
    const Type real{sir::TypeKind::Real, 0};
    const auto arg = [&](std::size_t i, Type t) { return coerce(lowerExpr(*args[i]), t, sl); };
    const auto sys = [&](Type rt, std::vector<Operand> ops) {
        ops.insert(ops.begin(), Operand::str(name));
        return emit(Op::Syscall, rt, std::move(ops), sl);
    };
    const Type rt = typeOf(*e.type, sl);
    // Conversions (20.5): $itor and $rtoi are real and integer
    // conversions, but $rtoi truncates instead of rounding.
    if (name == "$itor" && args.size() == 1) return coerce(lowerExpr(*args[0]), rt, sl);
    if (name == "$rtoi" && args.size() == 1) return sys(rt, {arg(0, real).op});
    if (name == "$realtobits" && args.size() == 1) return sys(rt, {arg(0, real).op});
    if (name == "$bitstoreal" && args.size() == 1) return sys(rt, {arg(0, sir::u2(64)).op});
    if (name == "$shortrealtobits" && args.size() == 1)
        return sys(rt, {arg(0, Type{sir::TypeKind::ShortReal, 0}).op});
    if (name == "$bitstoshortreal" && args.size() == 1) return sys(rt, {arg(0, sir::u2(32)).op});
    if (name == "$realtime") {
        // In the caller's time unit, as a real (SYSTEM_TASKS.md 5.1).
        return sys(rt, {constant(sir::u2(64), ticksPerUnit(name, sl)).op});
    }
    if (name.starts_with("$coverage_"))
        return coerce(lowerCoverageFunction(name, args, sl), rt, sl);
    // The overall coverage (19.9; ASSERTION_COVERAGE_SPEC, "Results
    // of P5.5").
    if (name == "$get_coverage" && args.empty())
        return coerce(emit(Op::Syscall, real, {Operand::str("$coverage.overall")}, sl), rt, sl);
    if (among(name, kRealMath1) && args.size() == 1) return sys(rt, {arg(0, real).op});
    if (among(name, kRealMath2) && args.size() == 2)
        return sys(rt, {arg(0, real).op, arg(1, real).op});
    if (name == "$typename" && args.size() == 1)
        return coerce(stringConstant(typeName(*args[0]->type, sl)), rt, sl);
    if (name == "$clog2" && args.size() == 1) {
        const Val v = lowerExpr(*args[0]);
        if (!sir::isIntegral(v.type)) unsupported(sl, "$clog2 of this type");
        return sys(rt, {v.op});
    }
    if (name == "$bits" || name == "$isunbounded" || name == "$left" || name == "$right" ||
        name == "$low" || name == "$high" || name == "$increment" || name == "$size" ||
        name == "$dimensions" || name == "$unpacked_dimensions") {
        // The queries of 20.6 and 20.7 on a fixed type are constants
        // (SYSTEM_TASKS.md 8). Dynamic dimension queries use container.size.
        // The queried value is not evaluated; an explicit dimension
        // argument is a runtime expression even when its value folds.
        if (const std::optional<slang::ConstantValue> cv = runtimeConstantValue(e))
            return constantFrom(*cv, rt, sl);
        // A parameter of a package or of another instance, which slang does
        // not take for a constant expression (20.6.3).
        if (name == "$isunbounded" && ast::ValueExpressionBase::isKind(args[0]->kind))
            if (const auto* parameter =
                    args[0]->as<ast::ValueExpressionBase>().symbol.as_if<ast::ParameterSymbol>())
                return constant(rt, parameter->getValue().isUnbounded() ? 1 : 0);
        // $bits of an expression slang does not evaluate (a
        // hierarchical name) still comes from its fixed type alone;
        // the expression is not evaluated (20.6.2).
        const auto& c = e.as<ast::CallExpression>();
        if (name == "$bits" && c.arguments().size() == 1 && hasStaticBits(*c.arguments()[0]->type))
            return constant(rt, c.arguments()[0]->type->getBitstreamWidth());
        if (name == "$bits") {
            // Only the size is read; what else the expression does must not
            // happen.
            if (sideEffects(*args[0])) unsupported(sl, "$bits of an expression with side effects");
            return coerce(bitCount(*args[0]->type, bitOperand(*args[0], sl), sl), rt, sl);
        }
        if (name != "$bits" && name != "$isunbounded")
            return lowerArrayQuery(*args[0], args.size() == 2 ? args[1] : nullptr, name, rt, sl);
        unsupported(sl, "system function " + name + " on this argument");
    }
    if (name == "$inferred_disable") {
        // 16.14.7: the condition of the default disable iff, or false.
        const auto* condition = inferredDisable(e);
        if (condition == nullptr) return constant(rt, 0);
        return coerce(lowerCondition(*condition), rt, sl);
    }
    if (name == "$countbits" || name == "$countones" || name == "$onehot" || name == "$onehot0" ||
        name == "$isunknown") {
        // 20.9: $countbits counts the bits of the expression that
        // have one of the values of the control bits (the LSB of
        // each); the others are defined by it (SYSTEM_TASKS.md 8).
        if (args.empty()) unsupported(sl, "system function " + name);
        const bool sized = hasStaticBits(*args[0]->type);
        const Val v = sized ? bitstreamOf(*args[0], sl) : wholeBits(*args[0], sl);
        if (sized && !sir::isIntegral(v.type)) unsupported(sl, name + " of this type");
        std::vector<Operand> ops{Operand::str("$countbits"), v.op};
        const auto control = [&](std::uint64_t a, std::uint64_t b) {
            ops.push_back(constant(sir::u4(1), a, b).op);
        };
        if (name == "$countbits") {
            for (std::size_t i = 1; i < args.size(); ++i) {
                Val c = soughtExpr(*args[i]);
                if (!sir::isIntegral(c.type)) unsupported(sl, "control bit of this type");
                c = coerce(c, integral(sir::isFourState(c.type), false, c.type.width), sl);
                ops.push_back(coerce(c, sir::u4(1), sl).op);  // its LSB
            }
        } else if (name == "$isunknown") {
            control(0, 1);  // 'z
            control(1, 1);  // 'x
        } else {
            control(1, 0);  // '1
        }
        const Val n =
            sized ? emit(Op::Syscall, sir::s2(32), std::move(ops), sl) : countInUnits(v, ops, sl);
        if (name == "$countbits" || name == "$countones") return coerce(n, rt, sl);
        const Op cmp = name == "$onehot" ? Op::Eq : name == "$onehot0" ? Op::Le : Op::Ne;
        const Val k = constant(sir::s2(32), name == "$isunknown" ? 0 : 1);
        return coerce(emit(cmp, sir::u2(1), {n.op, k.op}, sl), rt, sl);
    }
    if (name == "$sscanf" || name == "$fscanf" || name == "$value$plusargs")
        return lowerScanCall(call, rt, sl);
    if (name == "$fopen" && !args.empty() && args.size() <= 2) {
        // An mcd, or an fd with a type (SYSTEM_TASKS.md 6.1); an
        // integral name or type is read as a string.
        std::vector<Operand> ops;
        ops.reserve(args.size());
        for (std::size_t i = 0; i < args.size(); ++i)
            ops.push_back(arg(i, Type{sir::TypeKind::String, 0}).op);
        return coerce(sys(sir::s2(32), std::move(ops)), rt, sl);
    }
    if (name == "$system" && args.size() <= 1) {
        // An integral command is read as a string (SYSTEM_TASKS.md 10.5).
        std::vector<Operand> ops;
        if (!args.empty()) ops.push_back(arg(0, Type{sir::TypeKind::String, 0}).op);
        return coerce(sys(sir::s2(32), std::move(ops)), rt, sl);
    }
    // File input (SYSTEM_TASKS.md 6.3, 6.4). An output argument goes
    // to a frame variable of its target's type, which the syscall
    // writes and front copies to the target (SIR_SPEC.md 8).
    const auto outTarget = [](const ast::Expression* t) {
        if (t->kind == ast::ExpressionKind::Assignment &&
            t->as<ast::AssignmentExpression>().isLValueArg())
            t = &t->as<ast::AssignmentExpression>().left();
        return t;
    };
    // Copies frame variable f to target t when the count n is above 0.
    const auto storeIfRead = [&](const TargetCapture& t, sir::FrameVarId f, const Val& n) {
        const Val read = emit(Op::Gt, sir::u2(1), {n.op, constant(sir::s2(32), 0).op}, sl);
        const sir::BlockId store = newBlock();
        const sir::BlockId next = newBlock();
        terminate(Op::BrIf, {read.op, Operand::block(store), Operand::block(next)}, sl);
        setBlock(store);
        storeTarget(t, emit(Op::Fload, frameVar(f).type, {Operand::frame(f)}, sl), sl);
        terminate(Op::Br, {Operand::block(next)}, sl);
        setBlock(next);
    };
    if ((name == "$fgets" || name == "$ferror") && args.size() == 2) {
        // $fgets(line, fd) assigns when it read something; $ferror(fd,
        // str) always, an empty text when there is no error. A
        // string or an integral target.
        const bool gets = name == "$fgets";
        const ast::Expression* t = outTarget(args[gets ? 0 : 1]);
        const ast::Type& tt = t->type->getCanonicalType();
        if (!tt.isString() && !tt.isIntegral())
            unsupported(sl, name + " into a target of this type");
        const sir::FrameVarId f = newFrameVar(typeOf(tt, sl));
        if (gets) {
            const auto target = captureTarget(*t, sl);
            const Val d = lowerDescriptor(*args[1], sl);
            const Val n = sys(sir::s2(32), {Operand::frame(f), d.op});
            storeIfRead(target, f, n);
            return coerce(n, rt, sl);
        }
        const Val d = lowerDescriptor(*args[0], sl);
        const Val n = sys(sir::s2(32), {d.op, Operand::frame(f)});
        lowerStore(*t, emit(Op::Fload, frameVar(f).type, {Operand::frame(f)}, sl), false, sl);
        return coerce(n, rt, sl);
    }
    if (name == "$fread" && args.size() >= 2 && args[0]->type->getCanonicalType().isIntegral()) {
        // Integral destinations ignore start/count (21.3.4.4), but
        // evaluate all arguments once, left to right. The preserved bits
        // and the result use the same selected target (SYSTEM_TASKS 6.3).
        const ast::Expression* t = outTarget(args[0]);
        const Type tt = typeOf(*t->type, sl);
        const sir::FrameVarId f = newFrameVar(tt);
        const auto target = captureTarget(*t, sl);
        emitVoid(Op::Fstore, {Operand::frame(f), coerce(loadTarget(target), tt, sl).op}, sl);
        const auto descriptor = lowerDescriptor(*args[1], sl);
        for (std::size_t i = 2; i < args.size(); ++i)
            if (args[i]->kind != ast::ExpressionKind::EmptyArgument) lowerExpr(*args[i]);
        const Val n = sys(sir::s2(32), {Operand::frame(f), descriptor.op});
        storeIfRead(target, f, n);
        return coerce(n, rt, sl);
    }
    if (name == "$fread" && args.size() >= 2 &&
        (recordOf(*args[0]->type).has_value() || isOverlay(*args[0]->type)))
        return lowerFreadRecord(call, rt, sl);
    if (name == "$fread" && args.size() >= 2) return lowerFreadMemory(call, rt, sl);
    if ((name == "$fgetc" || name == "$ftell" || name == "$feof" || name == "$rewind") &&
        args.size() == 1)
        return coerce(sys(sir::s2(32), {lowerDescriptor(*args[0], sl).op}), rt, sl);
    if (name == "$ungetc" && args.size() == 2) {
        const Val c = coerce(lowerExpr(*args[0]), sir::u2(8), sl);
        return coerce(sys(sir::s2(32), {c.op, lowerDescriptor(*args[1], sl).op}), rt, sl);
    }
    if (name == "$urandom" && args.size() <= 1) {
        // The next random number of the process's generator; a seed
        // starts it again first (SYSTEM_TASKS.md 13.3).
        std::vector<Operand> ops;
        if (!args.empty()) ops.push_back(coerce(lowerExpr(*args[0]), sir::u2(32), sl).op);
        return coerce(sys(sir::u2(32), std::move(ops)), rt, sl);
    }
    if (name == "$urandom_range" && (args.size() == 1 || args.size() == 2)) {
        const Val maxval = coerce(lowerExpr(*args[0]), sir::u2(32), sl);
        const Val minval = args.size() == 2 ? coerce(lowerExpr(*args[1]), sir::u2(32), sl)
                                            : constant(sir::u2(32), 0);
        return coerce(sys(sir::u2(32), {maxval.op, minval.op}), rt, sl);
    }
    if ((name == "$random" && args.size() <= 1) || (name.starts_with("$dist_") && !args.empty())) {
        // $random([seed]) and $dist_*(seed, arguments...): the seed
        // variable's low 32 bits, x and z as 0, go to a frame
        // variable that the syscall updates; the variable gets it
        // back, sign-extended, when it changed. $random alone uses
        // the Context's seed (SYSTEM_TASKS.md 12.3).
        // The arguments after the seed, as 32-bit integers.
        const auto call32 = [&](std::vector<Operand> ops) {
            for (std::size_t i = 1; i < args.size(); ++i)
                ops.push_back(coerce(lowerExpr(*args[i]), sir::s2(32), sl).op);
            return sys(sir::s2(32), std::move(ops));
        };
        if (args.empty()) return coerce(call32({}), rt, sl);
        // slang gives $random its seed converted to int.
        const ast::Expression* seed = &outTarget(args[0])->unwrapImplicitConversions();
        if (seed->kind != ast::ExpressionKind::NamedValue &&
            seed->kind != ast::ExpressionKind::HierarchicalValue &&
            seed->kind != ast::ExpressionKind::ElementSelect &&
            seed->kind != ast::ExpressionKind::RangeSelect &&
            seed->kind != ast::ExpressionKind::MemberAccess)
            error(sl, "the seed of " + name + " is to be a variable (20.14.1)");
        if (!seed->type->isIntegral() || seed->type->getBitWidth() < 32)
            unsupported(sl, name + " with a seed variable narrower than 32 bits");
        const sir::FrameVarId f = newFrameVar(sir::s2(32));
        const Val before = coerce(lowerExpr(*seed), sir::s2(32), sl);
        emitVoid(Op::Fstore, {Operand::frame(f), before.op}, sl);
        const Val r = call32({Operand::frame(f)});
        const Val after = emit(Op::Fload, sir::s2(32), {Operand::frame(f)}, sl);
        const Val changed = emit(Op::Ne, sir::u2(1), {after.op, before.op}, sl);
        const sir::BlockId store = newBlock();
        const sir::BlockId next = newBlock();
        terminate(Op::BrIf, {changed.op, Operand::block(store), Operand::block(next)}, sl);
        setBlock(store);
        lowerStore(*seed, coerce(after, typeOf(*seed->type, sl), sl), false, sl);
        terminate(Op::Br, {Operand::block(next)}, sl);
        setBlock(next);
        return coerce(r, rt, sl);
    }
    if (name == "$q_full") return coerce(lowerJobQueue(call, sl), rt, sl);
    if (name == "$fseek" && args.size() == 3) {
        const Val d = lowerDescriptor(*args[0], sl);
        const Val offset = coerce(lowerExpr(*args[1]), integral(true, true, 32), sl);
        const Val from = coerce(lowerExpr(*args[2]), integral(true, true, 32), sl);
        return coerce(sys(sir::s2(32), {d.op, offset.op, from.op}), rt, sl);
    }
    if (name == "$test$plusargs" && args.size() == 1) {
        // An integral argument is read as a string (21.6).
        const Val str = coerce(lowerExpr(*args[0]), Type{sir::TypeKind::String, 0}, sl);
        return coerce(sys(sir::u2(1), {str.op}), rt, sl);
    }
    if (std::optional<Val> v = lowerStringCall(call, sl)) return *v;
    if (std::optional<Val> v = lowerEnumCall(call, sl)) return *v;
    unsupported(sl, "system function " + name);
}

std::uint64_t Lowerer::ticksPerUnit(const std::string& name, slang::SourceLocation sl) {
    const int shift = timeScale().unit - precision();
    if (shift < 0 || shift > 19) unsupported(sl, name + " with this time unit");
    std::uint64_t ticks = 1;
    for (int i = 0; i < shift; ++i)
        ticks *= 10;
    return ticks;
}

Val Lowerer::lowerUnary(const ast::Expression& e, std::vector<Val>* terms) {
    const slang::SourceLocation sl = e.sourceRange.start();
    const auto& u = e.as<ast::UnaryExpression>();
    const Type rt = typeOf(*e.type, sl);
    switch (u.op) {
        case ast::UnaryOperator::Plus: {
            // An arithmetic operator: x or z in any bit makes every bit x
            // (VALUE_SEMANTICS.md 3.2), which adding 0 does.
            Val v = coerce(lowerExpr(u.operand()), rt, sl);
            if (!sir::isFourState(rt)) return v;
            return emit(Op::Add, rt, {v.op, constant(rt, 0).op}, sl);
        }
        case ast::UnaryOperator::Minus:
            return emit(Op::Neg, rt, {coerce(lowerExpr(u.operand()), rt, sl).op}, sl);
        case ast::UnaryOperator::BitwiseNot:
            return emit(Op::Not, rt, {coerce(lowerExpr(u.operand()), rt, sl).op}, sl);
        case ast::UnaryOperator::LogicalNot:
        case ast::UnaryOperator::BitwiseAnd:
        case ast::UnaryOperator::BitwiseOr:
        case ast::UnaryOperator::BitwiseXor:
        case ast::UnaryOperator::BitwiseNand:
        case ast::UnaryOperator::BitwiseNor:
        case ast::UnaryOperator::BitwiseXnor: {
            const Val v = logicalOperand(u.operand(), terms);
            if (u.op == ast::UnaryOperator::LogicalNot && v.type.kind == sir::TypeKind::Event)
                return coerce(eventIsSet(v, false, sl), rt, sl);
            if (u.op == ast::UnaryOperator::LogicalNot &&
                (isReal(v.type) || v.type.kind == sir::TypeKind::Chandle || sir::isClass(v.type)))
                return coerce(emit(Op::Lnot, sir::u2(1), {v.op}, sl), rt, sl);
            if (!sir::isIntegral(v.type)) unsupported(sl, "operand of this type");
            Op op = Op::Lnot;
            switch (u.op) {
                case ast::UnaryOperator::BitwiseAnd: op = Op::Rand; break;
                case ast::UnaryOperator::BitwiseOr: op = Op::Ror; break;
                case ast::UnaryOperator::BitwiseXor: op = Op::Rxor; break;
                case ast::UnaryOperator::BitwiseNand: op = Op::Rnand; break;
                case ast::UnaryOperator::BitwiseNor: op = Op::Rnor; break;
                case ast::UnaryOperator::BitwiseXnor: op = Op::Rxnor; break;
                default: break;
            }
            const Val r = emit(op, integral(sir::isFourState(v.type), false, 1), {v.op}, sl);
            return coerce(r, rt, sl);
        }
        case ast::UnaryOperator::Preincrement:
        case ast::UnaryOperator::Predecrement:
        case ast::UnaryOperator::Postincrement:
        case ast::UnaryOperator::Postdecrement: {
            const bool inc = u.op == ast::UnaryOperator::Preincrement ||
                             u.op == ast::UnaryOperator::Postincrement;
            const bool pre = u.op == ast::UnaryOperator::Preincrement ||
                             u.op == ast::UnaryOperator::Predecrement;
            // The operand is read and written as one place, its indices
            // evaluated once (11.4.1, 11.4.2); a real steps by 1.0.
            const Place p = placeOf(u.operand(), sl);
            allocateEntry(p, sl);
            const Val old = coerce(loadPlace(p, sl), rt, sl);
            const Val one = coerce(constant(sir::s2(32), 1), rt, sl);
            const Val n = emit(inc ? Op::Add : Op::Sub, rt, {old.op, one.op}, sl);
            storePlace(p, n, false, sl);
            return pre ? n : old;
        }
    }
    unsupported(sl, "unary operator");
}

Val Lowerer::compareValues(Op op, Val l, Val r, slang::SourceLocation sl) {
    // What table 11-1 leaves out, and slang lets through.
    if ((op == Op::Ceq || op == Op::Cne) && (isReal(l.type) || isReal(r.type)))
        error(sl, "=== and !== do not take a real operand (table 11-1)");
    if (op == Op::Weq || op == Op::Wne) {
        // On class handles, chandles and null they are == and != (11.4.6).
        const auto handle = [](Type t) {
            return sir::isClass(t) || t.kind == sir::TypeKind::Chandle;
        };
        if (handle(l.type) && handle(r.type))
            op = op == Op::Weq ? Op::Eq : Op::Ne;
        else if (!sir::isIntegral(l.type) || !sir::isIntegral(r.type))
            error(sl, "==? and !=? take integral operands only (table 11-1)");
    }
    if (l.type.kind == sir::TypeKind::Event || r.type.kind == sir::TypeKind::Event) {
        // Whether both refer to one event, or are null (15.5.5.3).
        const Type type{sir::TypeKind::Event, 0};
        if (op != Op::Eq && op != Op::Ne && op != Op::Ceq && op != Op::Cne)
            unsupported(sl, "this operator on an event");
        return emit(op == Op::Eq || op == Op::Ceq ? Op::Eq : Op::Ne, sir::u2(1),
                    {coerce(l, type, sl).op, coerce(r, type, sl).op}, sl);
    }
    if (l.type.kind == sir::TypeKind::VirtualInterface ||
        r.type.kind == sir::TypeKind::VirtualInterface) {
        const auto type = l.type.kind == sir::TypeKind::VirtualInterface ? l.type : r.type;
        if (op != Op::Eq && op != Op::Ne && op != Op::Ceq && op != Op::Cne)
            unsupported(sl, "this operator on a virtual interface");
        return emit(op == Op::Eq || op == Op::Ceq ? Op::Eq : Op::Ne, sir::u2(1),
                    {coerce(l, type, sl).op, coerce(r, type, sl).op}, sl);
    }
    if (sir::isClass(l.type) || sir::isClass(r.type)) {
        // Compare through the assignment-compatible view (11.4.5, 8.15, 8.26).
        // A null operand takes the other handle's type.
        auto type = sir::isClass(l.type) ? l.type : r.type;
        if (sir::isClass(l.type) && sir::isClass(r.type) &&
            derivesFrom(l.type.object, r.type.object))
            type = r.type;
        l = coerce(l, type, sl);
        r = coerce(r, type, sl);
        return emit(op, sir::u2(1), {l.op, r.op}, sl);
    }
    if (isString(l.type) || isString(r.type)) {
        // Strings compare by their characters (table 6-9). A string holds no
        // x or z, so === and !== mean == and != (VALUE_SEMANTICS.md 3.4).
        const Type st{sir::TypeKind::String, 0};
        l = coerce(l, st, sl);
        r = coerce(r, st, sl);
        const Op compare = op == Op::Ceq ? Op::Eq : op == Op::Cne ? Op::Ne : op;
        return emit(compare, sir::u2(1), {l.op, r.op}, sl);
    }
    if (l.type.kind == sir::TypeKind::Chandle || r.type.kind == sir::TypeKind::Chandle) {
        // Two chandles, or one and null, are equal when they are the same
        // handle; === and !== mean == and != (VALUE_SEMANTICS.md 7.8).
        // null takes the type of a covergroup's handle (19.3).
        if (l.type == sir::u2(64)) r = coerce(r, l.type, sl);
        if (r.type == sir::u2(64)) l = coerce(l, r.type, sl);
        if (l.type != r.type) unsupported(sl, "comparison of a chandle with this type");
        if (op != Op::Eq && op != Op::Ne && op != Op::Ceq && op != Op::Cne)
            unsupported(sl, "this operator on a chandle");
        const Op eq = op == Op::Eq || op == Op::Ceq ? Op::Eq : Op::Ne;
        return emit(eq, sir::u2(1), {l.op, r.op}, sl);
    }
    if (isReal(l.type) || isReal(r.type)) {
        // Compared as reals: real if either is, else shortreal (11.3.1).
        const bool shortOnly =
            l.type.kind != sir::TypeKind::Real && r.type.kind != sir::TypeKind::Real;
        const Type ct{shortOnly ? sir::TypeKind::ShortReal : sir::TypeKind::Real, 0};
        l = coerce(l, ct, sl);
        r = coerce(r, ct, sl);
        return emit(op, sir::u2(1), {l.op, r.op}, sl);
    }
    if (!sir::isIntegral(l.type) || !sir::isIntegral(r.type))
        unsupported(sl, "comparison of these types");
    const bool four = sir::isFourState(l.type) || sir::isFourState(r.type);
    const Type ct = integral(four, sir::isSigned(l.type) && sir::isSigned(r.type),
                             std::max(l.type.width, r.type.width));
    l = coerce(l, ct, sl);
    r = coerce(r, ct, sl);
    const bool twoStateResult = op == Op::Ceq || op == Op::Cne;
    return emit(op, integral(four && !twoStateResult, false, 1), {l.op, r.op}, sl);
}

Val Lowerer::bitOp(Op op, const Val& a, const Val& b, slang::SourceLocation sl) {
    // Two 1-bit values, four-state if either is.
    const Type t = integral(sir::isFourState(a.type) || sir::isFourState(b.type), false, 1);
    return emit(op, t, {coerce(a, t, sl).op, coerce(b, t, sl).op}, sl);
}

Val Lowerer::lowerInside(const Val& v, std::span<const ast::Expression* const> set,
                         slang::SourceLocation sl) {
    // The OR of the matches with every member of the set (11.4.13): 1 if
    // one is 1, else x if one is x (VALUE_SEMANTICS.md 3.10). Members are
    // evaluated in the order written.
    std::optional<Val> any;
    for (const ast::Expression* e : set) {
        const Val m = insideMatch(v, *e, sl);
        any = any ? bitOp(Op::Or, *any, m, sl) : m;
    }
    return any ? *any : constant(sir::u2(1), 0);
}

Val Lowerer::toleranceMatch(const Val& v, const ast::ValueRangeExpression& range,
                            slang::SourceLocation sl) {
    // [A +/- B] and [A +%- B] (11.4.13; VALUE_SEMANTICS.md 3.10): the bounds
    // are A minus and plus the tolerance in A's own type, not the type of
    // the set's comparison, swapped if needed. A real tolerance becomes an
    // integral one by truncation, not by rounding: $floor or $ceil leave a
    // whole number, which the conversion keeps. Only A has taken the type of
    // the comparison by now: the tolerance is self-determined.
    const Val a = lowerExpr(range.left().unwrapImplicitConversions());
    const Type real{sir::TypeKind::Real, 0};
    Val tolerance = lowerExpr(range.right());
    if (range.rangeKind == ast::ValueRangeKind::RelativeTolerance) {
        const Val product =
            emit(Op::Mul, real, {coerce(a, real, sl).op, coerce(tolerance, real, sl).op}, sl);
        tolerance = emit(Op::Div, real, {product.op, realConstant(real, 100.0).op}, sl);
    }
    if (isReal(tolerance.type) && sir::isIntegral(a.type)) {
        const Val wide = coerce(tolerance, real, sl);
        const Val down = emit(Op::Syscall, real, {Operand::str("$floor"), wide.op}, sl);
        const Val up = emit(Op::Syscall, real, {Operand::str("$ceil"), wide.op}, sl);
        const Val negative = compareValues(Op::Lt, wide, realConstant(real, 0.0), sl);
        tolerance = emit(Op::Select, real, {negative.op, up.op, down.op}, sl);
    }
    tolerance = coerce(tolerance, a.type, sl);
    const Val low = emit(Op::Sub, a.type, {a.op, tolerance.op}, sl);
    const Val high = emit(Op::Add, a.type, {a.op, tolerance.op}, sl);
    const Val swap = compareValues(Op::Gt, low, high, sl);
    const Val first = emit(Op::Select, a.type, {swap.op, high.op, low.op}, sl);
    const Val last = emit(Op::Select, a.type, {swap.op, low.op, high.op}, sl);
    // Only then at the type of the comparison, as a member is (11.8.2).
    const auto at = [&](const Val& bound) {
        return sir::isIntegral(v.type) && sir::isIntegral(bound.type) ? propagate(bound, v.type, sl)
                                                                      : bound;
    };
    return bitOp(Op::And, compareValues(Op::Ge, v, at(first), sl),
                 compareValues(Op::Le, v, at(last), sl), sl);
}

Val Lowerer::insideMatch(const Val& v, const ast::Expression& e, slang::SourceLocation sl) {
    if (e.kind == ast::ExpressionKind::ValueRange) {
        // [lo:hi] by >= and <=; a $ bound always holds (11.4.13).
        const auto& vr = e.as<ast::ValueRangeExpression>();
        if (vr.rangeKind != ast::ValueRangeKind::Simple) return toleranceMatch(v, vr, sl);
        std::optional<Val> in;
        const auto bound = [&](const ast::Expression& b, Op op) {
            if (b.unwrapImplicitConversions().kind == ast::ExpressionKind::UnboundedLiteral) return;
            const Val c = compareValues(op, v, lowerExpr(b), sl);
            in = in ? bitOp(Op::And, *in, c, sl) : c;
        };
        bound(vr.left(), Op::Ge);
        bound(vr.right(), Op::Le);
        return in ? *in : constant(sir::u2(1), 1);
    }
    if (isDynamicContainer(*e.type)) return containerMatch(v, lowerExpr(e), sl);
    if (e.type->getCanonicalType().isUnpackedArray()) {
        // Every element, down to single values (11.4.13).
        const std::optional<ArrayTarget> a = arrayTarget(e);
        if (!a) {
            std::vector<Val> members;
            aggregateValues(e, *e.type, members, sl);
            Val any = memberMatch(v, members.front(), sl);
            for (const Val& member : std::span(members).subspan(1))
                any = bitOp(Op::Or, any, memberMatch(v, member, sl), sl);
            return any;
        }
        return arrayMatch(v, baseOf(*a), a->indices, sl);
    }
    return memberMatch(v, soughtExpr(e), sl);
}

Val Lowerer::containerMatch(const Val& v, const Val& container, slang::SourceLocation sl) {
    // The OR of the matches with every element at the time of the operator,
    // as for an array of fixed size (11.4.13). An empty one matches nothing.
    const auto element = design_.types[container.type.detail.index()].value;
    const auto indexType = sir::u2(64);
    const auto count = emit(Op::ContainerSize, indexType, {container.op}, sl);
    const auto index = newFrameVar(indexType);
    emitVoid(Op::Fstore, {Operand::frame(index), constant(indexType, 0).op}, sl);
    const auto found = newFrameVar(sir::u4(1));
    emitVoid(Op::Fstore, {Operand::frame(found), constant(sir::u4(1), 0).op}, sl);
    const auto head = newBlock(), body = newBlock(), done = newBlock();
    jump(head, sl);
    setBlock(head);
    const auto current = emit(Op::Fload, indexType, {Operand::frame(index)}, sl);
    const auto more = emit(Op::Lt, sir::u2(1), {current.op, count.op}, sl);
    terminate(Op::BrIf, {more.op, Operand::block(body), Operand::block(done)}, sl);
    setBlock(body);
    auto read = entryAt(container, current, sl);
    read.insert(read.begin(), container.op);
    const auto cell = emit(Op::ContainerRead, element, std::move(read), sl);
    const auto so_far = emit(Op::Fload, sir::u4(1), {Operand::frame(found)}, sl);
    const auto match = bitOp(Op::Or, so_far, memberMatch(v, cell, sl), sl);
    emitVoid(Op::Fstore, {Operand::frame(found), coerce(match, sir::u4(1), sl).op}, sl);
    const auto next = emit(Op::Add, indexType, {current.op, constant(indexType, 1).op}, sl);
    emitVoid(Op::Fstore, {Operand::frame(index), next.op}, sl);
    jump(head, sl);
    setBlock(done);
    return emit(Op::Fload, sir::u4(1), {Operand::frame(found)}, sl);
}

Val Lowerer::memberMatch(const Val& v, Val m, slang::SourceLocation sl) {
    if (sir::isContainer(m.type)) return containerMatch(v, m, sl);
    // ==? for integral values, so that x and z in the member match any
    // bit; == for others (11.4.13). slang gives v the common type of the
    // set, the element types of its arrays counted (11.8.1); every member
    // is an operand of that type (11.8.2). slang converts a listed member,
    // not an element of an array, so an element takes the type here.
    const bool integralPair = sir::isIntegral(v.type) && sir::isIntegral(m.type);
    if (integralPair) m = propagate(m, v.type, sl);
    return compareValues(integralPair ? Op::Weq : Op::Eq, v, m, sl);
}

Val Lowerer::arrayMatch(const Val& v, const ArrayBase& s, std::vector<std::int64_t> indices,
                        slang::SourceLocation sl) {
    const std::vector<sir::ArrayDim>& dims = dimsOf(s);
    if (indices.size() == dims.size())
        return memberMatch(v, loadPlace(elementPlace(s, indices), sl), sl);
    const sir::ArrayDim d = dims[indices.size()];
    const std::int64_t step = d.left <= d.right ? 1 : -1;
    std::optional<Val> any;
    for (std::int64_t i = d.left;; i += step) {
        indices.push_back(i);
        const Val m = arrayMatch(v, s, indices, sl);
        indices.pop_back();
        any = any ? bitOp(Op::Or, *any, m, sl) : m;
        if (i == d.right) break;
    }
    return *any;
}

Val Lowerer::nullHandle() {
    sir::Constant c;
    c.type = Type{sir::TypeKind::Chandle, 0};
    c.aWords = {0};
    const auto id = static_cast<sir::ConstId>(design().constants.size());
    design().constants.push_back(std::move(c));
    return {Operand::constant(id), Type{sir::TypeKind::Chandle, 0}};
}

std::optional<bool> matchingTypes(const ast::Expression& a, const ast::Expression& b) {
    if (a.kind != ast::ExpressionKind::TypeReference || b.kind != a.kind) return std::nullopt;
    return a.as<ast::TypeReferenceExpression>().targetType.isMatching(
        b.as<ast::TypeReferenceExpression>().targetType);
}

Val Lowerer::lowerBinary(const ast::Expression& e, std::vector<Val>* terms) {
    const slang::SourceLocation sl = e.sourceRange.start();
    const auto& b = e.as<ast::BinaryExpression>();
    const Type rt = typeOf(*e.type, sl);
    using BO = ast::BinaryOperator;
    if (const auto same = matchingTypes(b.left(), b.right()))
        return constant(rt, *same == (b.op == BO::Equality || b.op == BO::CaseEquality) ? 1 : 0);
    const bool equality = b.op == BO::Equality || b.op == BO::Inequality ||
                          b.op == BO::CaseEquality || b.op == BO::CaseInequality;
    // The standard does not say when two of them are equal (SIR_SPEC.md 4.5).
    if (equality && (hasOverlay(*b.left().type) || hasOverlay(*b.right().type)))
        unsupported(sl, "comparison of a union");
    if (equality && isAggregate(*b.left().type)) return coerce(compareAggregates(b, sl), rt, sl);
    if (equality && ((isDynamicContainer(*b.left().type) && isDynamicContainer(*b.right().type)) ||
                     (b.left().type->isAssociativeArray() && b.right().type->isAssociativeArray())))
        return coerce(compareContainers(b, sl), rt, sl);
    const auto same = [&](Op op) {
        const Val l = coerce(lowerExpr(b.left()), rt, sl);
        const Val r = coerce(lowerExpr(b.right()), rt, sl);
        return emit(op, rt, {l.op, r.op}, sl);
    };
    // Comparisons: both sides in one type; a 1-bit result.
    const auto compare = [&](Op op) {
        const auto side = [&](const ast::Expression& e, std::size_t k) {
            return sir::seeksConstant(op, k) ? soughtExpr(e) : lowerExpr(e);
        };
        const Val l = side(b.left(), 0);
        const Val r = side(b.right(), 1);
        return coerce(compareValues(op, l, r, sl), rt, sl);
    };
    const auto logical = [&](Op op) {
        const auto ok = [](Type t) { return sir::isIntegral(t) || isReal(t); };
        if ((skippable(b.right()) || condX_ ||
             (branchCoverage_ && containsConditional(b.right())) ||
             (expressionCoverage_ && containsCoveredExpression(b.right()))) &&
            op != Op::Leqv) {
            // &&, || and -> do not evaluate the right side when the left
            // one decides (VALUE_SEMANTICS.md 3.1, 11.4.7): branches, so
            // that its side effects do not happen (SIR_SPEC.md 5.2).
            const Val l = logicalOperand(b.left(), terms);
            if (!ok(l.type)) unsupported(sl, "logical operator on these types");
            const Val t = emit(Op::Truth, integral(sir::isFourState(l.type), false, 1), {l.op}, sl);
            const std::uint64_t decider = op == Op::Lor ? 1 : 0;
            const std::uint64_t decided = op == Op::Land ? 0 : 1;
            const Val stop = emit(Op::Ceq, sir::u2(1), {t.op, constant(t.type, decider).op}, sl);
            const sir::BlockId right = newBlock();
            const sir::BlockId join = newBlock();
            const Val result = blockParam(join, sir::u4(1));
            const auto before = terms ? terms->size() : 0;
            const auto skip = terms ? newBlock() : join;
            const auto fixed = constant(sir::u4(1), decided);
            if (terms)
                terminate(Op::BrIf, {stop.op, Operand::block(skip), Operand::block(right)}, sl);
            else
                terminate(Op::BrIf,
                          {stop.op, Operand::block(join, 1), fixed.op, Operand::block(right)}, sl);
            setBlock(right);
            const Val r = logicalOperand(b.right(), terms);
            if (!ok(r.type)) unsupported(sl, "logical operator on these types");
            const bool four = sir::isFourState(t.type) || sir::isFourState(r.type);
            const Val v =
                coerce(emit(op, integral(four, false, 1), {t.op, r.op}, sl), sir::u4(1), sl);
            if (terms) {
                // A term defined in the right arm cannot reach the join on
                // the short-circuit edge. Carry it alongside the result and
                // supply zeros on that edge, which classification ignores.
                const auto target =
                    Operand::block(join, static_cast<std::uint32_t>(1 + terms->size() - before));
                std::vector<Operand> evaluated{target, v.op}, skipped{target, fixed.op};
                for (auto i = before; i < terms->size(); ++i) {
                    auto& term = (*terms)[i];
                    evaluated.push_back(term.op);
                    skipped.push_back(constant(term.type, 0).op);
                    term = blockParam(join, term.type);
                }
                terminate(Op::Br, std::move(evaluated), sl);
                setBlock(skip);
                terminate(Op::Br, std::move(skipped), sl);
            } else
                terminate(Op::Br, {Operand::block(join, 1), v.op}, sl);
            setBlock(join);
            return coerce(result, rt, sl);
        }
        const Val l = logicalOperand(b.left(), terms);
        const Val r = logicalOperand(b.right(), terms);
        if (!ok(l.type) || !ok(r.type)) unsupported(sl, "logical operator on these types");
        const bool four = sir::isFourState(l.type) || sir::isFourState(r.type);
        return coerce(emit(op, integral(four, false, 1), {l.op, r.op}, sl), rt, sl);
    };
    const auto shift = [&](Op op) {
        const Val l = coerce(lowerExpr(b.left()), rt, sl);
        const Val r = lowerExpr(b.right());
        if (!sir::isIntegral(r.type)) unsupported(sl, "shift amount of this type");
        return emit(op, rt, {l.op, r.op}, sl);
    };
    switch (b.op) {
        case BO::Add: return same(Op::Add);
        case BO::Subtract: return same(Op::Sub);
        case BO::Multiply: return same(Op::Mul);
        case BO::Divide: return same(Op::Div);
        case BO::Mod: return same(Op::Mod);
        case BO::BinaryAnd: return same(Op::And);
        case BO::BinaryOr: return same(Op::Or);
        case BO::BinaryXor: return same(Op::Xor);
        case BO::BinaryXnor: return same(Op::Xnor);
        case BO::Equality: return compare(Op::Eq);
        case BO::Inequality: return compare(Op::Ne);
        case BO::CaseEquality: return compare(Op::Ceq);
        case BO::CaseInequality: return compare(Op::Cne);
        case BO::GreaterThanEqual: return compare(Op::Ge);
        case BO::GreaterThan: return compare(Op::Gt);
        case BO::LessThanEqual: return compare(Op::Le);
        case BO::LessThan: return compare(Op::Lt);
        case BO::WildcardEquality: return compare(Op::Weq);
        case BO::WildcardInequality: return compare(Op::Wne);
        case BO::LogicalAnd: return logical(Op::Land);
        case BO::LogicalOr: return logical(Op::Lor);
        case BO::LogicalImplication: return logical(Op::Limp);
        case BO::LogicalEquivalence: return logical(Op::Leqv);
        case BO::LogicalShiftLeft:
        case BO::ArithmeticShiftLeft: return shift(Op::Shl);
        case BO::LogicalShiftRight: return shift(Op::Shr);
        case BO::ArithmeticShiftRight: return shift(Op::Ashr);
        case BO::Power: {
            const Val l = coerce(lowerExpr(b.left()), rt, sl);
            Val r = lowerExpr(b.right());
            if (isReal(rt)) r = coerce(r, rt, sl);  // a real power takes a real exponent
            if (!isReal(rt) && !sir::isIntegral(r.type)) unsupported(sl, "** with this exponent");
            return emit(Op::Pow, rt, {l.op, r.op}, sl);
        }
    }
    unsupported(sl, "binary operator");
}

}  // namespace kirimasim::front
