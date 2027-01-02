// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lowering of slang's elaborated design to SIR: modules, variables and
// procedures. Statements are in lower_stmt.cpp and expressions in
// lower_expr.cpp (lowerer.h).
//
// So far: top modules whose members are variables of integral types up to
// 64 bits (and fixed-size unpacked arrays of them) and initial, always,
// always_comb, always_latch and always_ff procedures. Everything else is
// reported as an unsupported construct (CLI.md 5), never silently dropped.

#include <algorithm>
#include <bit>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "driver_checks.h"
#include "elaborate.h"
#include "extern_methods.h"
#include "first_diagnostic.h"
#include "foreign.h"
#include "kirimasim/front/front.h"
#include "kirimasim/sir/strength.h"
#include "kirimasim/sir/timescale.h"
#include "kirimasim/sir/types.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/sir/verify.h"
#include "lowerer.h"
#include "query_checks.h"
#include "slang/analysis/AnalysisManager.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/statements/MiscStatements.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/CompilationUnitSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/ParameterSymbols.h"
#include "slang/ast/symbols/PortSymbols.h"
#include "slang/ast/symbols/SpecifySymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/ast/types/NetType.h"
#include "slang/driver/Driver.h"
#include "slang/numeric/Time.h"
#include "slang/parsing/LexerFacts.h"
#include "slang/syntax/AllSyntax.h"
#include "slang/syntax/SyntaxTree.h"
#include "virtual_methods.h"

namespace kirimasim::front {

/// The exponent of a slang time value: 1ns is -9, 100ps is -10.
int exponentOf(const slang::TimeScaleValue& v) {
    const int magnitude = v.magnitude == slang::TimeScaleMagnitude::Hundred ? 2
                          : v.magnitude == slang::TimeScaleMagnitude::Ten   ? 1
                                                                            : 0;
    return -3 * static_cast<int>(v.unit) + magnitude;
}

sir::Edge edgeOf(ast::EdgeKind k) {
    switch (k) {
        case ast::EdgeKind::PosEdge: return sir::Edge::Pos;
        case ast::EdgeKind::NegEdge: return sir::Edge::Neg;
        case ast::EdgeKind::BothEdges: return sir::Edge::Both;
        case ast::EdgeKind::None: break;
    }
    return sir::Edge::Any;
}

namespace {

/// The global time precision: the smallest precision of all design
/// elements (3.14.3). An element without a timescale of its own takes the
/// default, which is --timescale if given and 1ns/1ns otherwise
/// (SCHEDULER_SPEC.md 1). slang has already reported a design that mixes
/// elements with and without one, unless --timescale filled the gaps.
int globalPrecision(const ast::Compilation& compilation) {
    const std::optional<slang::TimeScale> given = compilation.getDefaultTimeScale();
    const int fallback = given ? exponentOf(given->precision) : sir::TimeScale{}.precision;
    std::optional<int> result;
    const auto take = [&](const std::optional<slang::TimeScale>& ts) {
        const int e = ts ? exponentOf(ts->precision) : fallback;
        result = result ? std::min(*result, e) : e;
    };
    for (const ast::Symbol* sym : compilation.getDefinitions())
        if (sym->kind == ast::SymbolKind::Definition)
            take(sym->as<ast::DefinitionSymbol>().timeScale);
    for (const ast::PackageSymbol* pkg : compilation.getPackages())
        if (pkg != &compilation.getStdPackage()) take(pkg->timeScale);
    for (const ast::CompilationUnitSymbol* unit : compilation.getCompilationUnits())
        if (unit->timeScale) take(unit->timeScale);
    return result.value_or(fallback);
}

/// `name` as source text writes it: as it is when it is a simple identifier
/// (5.6) that is not a keyword of IEEE 1800-2023, escaped otherwise (5.6.1).
std::string sourceIdentifier(std::string_view name) {
    const auto start = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    bool simple = !name.empty() && start(name.front());
    for (const char c : name)
        simple = simple && (start(c) || (c >= '0' && c <= '9') || c == '$');
    const auto* keywords =
        slang::parsing::LexerFacts::getKeywordTable(slang::parsing::KeywordVersion::v1800_2023);
    if (simple && keywords != nullptr && keywords->find(name) == keywords->end())
        return std::string(name);
    return "\\" + std::string(name) + " ";
}

/// A value parameter of the top as the wrapper declares it, or nothing when
/// the wrapper cannot write its type or value (LIB_EXPORT_SPEC.md 2).
std::optional<TopParameter> topParameter(const ast::ParameterSymbol& symbol) {
    TopParameter p;
    p.name = std::string(symbol.name);
    p.spelling = sourceIdentifier(symbol.name);
    // 6.20.2: with no data type and no range, the type is the final value's.
    if (const auto* syntax = symbol.getDeclaredType()->getTypeSyntax();
        syntax != nullptr && syntax->kind == slang::syntax::SyntaxKind::ImplicitType) {
        const auto& implicit = syntax->as<slang::syntax::ImplicitTypeSyntax>();
        if (implicit.dimensions.empty()) {
            p.typeFrom = TopParameter::TypeFrom::Value;
            if (implicit.signing.valid()) p.signing = std::string(implicit.signing.rawText());
        }
    }
    const auto& type = symbol.getType();
    const auto& value = symbol.getValue();
    if (type.isIntegral() && value.isInteger()) {
        const auto& bits = value.integer();
        p.kind = TopParameter::Kind::Integral;
        p.width = static_cast<std::uint32_t>(type.getBitWidth());
        p.isSigned = type.isSigned();
        p.fourState = type.isFourState();
        if (bits.getBitWidth() != p.width) return std::nullopt;
        for (auto i = static_cast<std::int32_t>(p.width); i-- > 0;)
            p.value += bits[i].toChar();
        return p;
    }
    if (type.isFloating() && value.isReal()) {
        p.kind = TopParameter::Kind::Real;
        p.realBits = std::bit_cast<std::uint64_t>(double(value.real()));
        return p;
    }
    if (type.isFloating() && value.isShortReal()) {
        p.kind = TopParameter::Kind::ShortReal;
        p.realBits = std::bit_cast<std::uint32_t>(float(value.shortReal()));
        return p;
    }
    if (type.isString() && value.isString()) {
        p.kind = TopParameter::Kind::String;
        p.value = value.str();
        return p;
    }
    return std::nullopt;
}

/// The definition of a top-level instance, as the wrapper of lib-create
/// repeats it: its name, whether it has a time unit, and the parameters
/// that H may set (not the local ones).
TopModule topModule(const ast::InstanceSymbol& top) {
    TopModule m;
    m.spelling = sourceIdentifier(top.getDefinition().name);
    m.timeUnit = top.getDefinition().timeScale.has_value();
    for (const auto* base : top.body.getParameters()) {
        if (base->isLocalParam()) continue;
        std::optional<TopParameter> p;
        if (base->symbol.kind == ast::SymbolKind::Parameter)
            p = topParameter(base->symbol.as<ast::ParameterSymbol>());
        if (p)
            m.parameters.push_back(std::move(*p));
        else
            m.undeclared.emplace_back(base->symbol.name);
    }
    return m;
}

/// The charge strength of a trireg net on the scale of VALUE_SEMANTICS.md
/// 5.2: small 1, medium 2 (the default) and large 4 (6.6.4, 28.15.2).
std::uint8_t triregCharge(const ast::NetSymbol& n) {
    const auto charge = n.getChargeStrength();
    if (!charge) return 2;
    switch (*charge) {
        case ast::ChargeStrength::Small: return 1;
        case ast::ChargeStrength::Medium: return 2;
        case ast::ChargeStrength::Large: return 4;
    }
    return 2;
}

/// The strengths of a drive strength specification for 1 and for 0, from
/// 0 (highz) to 7 (supply); strong where none is given (10.3.4, table
/// 28-7).
std::pair<std::uint8_t, std::uint8_t>
driveLevels(std::pair<std::optional<ast::DriveStrength>, std::optional<ast::DriveStrength>> ds) {
    const auto level = [](std::optional<ast::DriveStrength> d) -> std::uint8_t {
        if (!d) return 6;
        switch (*d) {
            case ast::DriveStrength::Supply: return 7;
            case ast::DriveStrength::Strong: return 6;
            case ast::DriveStrength::Pull: return 5;
            case ast::DriveStrength::Weak: return 3;
            case ast::DriveStrength::HighZ: return 0;
        }
        return 6;
    };
    return {level(ds.second), level(ds.first)};  // slang gives (strength0, strength1)
}

/// Whether an expression names a net, or a part or element of one, or
/// holds one in a concatenation.
bool namesNet(const ast::Expression& e) {
    switch (e.kind) {
        case ast::ExpressionKind::NamedValue:
        case ast::ExpressionKind::HierarchicalValue: {
            const ast::Symbol* s = namedSymbol(e);
            return s != nullptr && s->kind == ast::SymbolKind::Net;
        }
        case ast::ExpressionKind::ElementSelect:
            return namesNet(e.as<ast::ElementSelectExpression>().value());
        case ast::ExpressionKind::RangeSelect:
            return namesNet(e.as<ast::RangeSelectExpression>().value());
        case ast::ExpressionKind::MemberAccess:
            return namesNet(e.as<ast::MemberAccessExpression>().value());
        case ast::ExpressionKind::Conversion:
            return namesNet(e.as<ast::ConversionExpression>().operand());
        case ast::ExpressionKind::Concatenation:
            for (const ast::Expression* op : e.as<ast::ConcatenationExpression>().operands())
                if (namesNet(*op)) return true;
            return false;
        default: return false;
    }
}

/// An identity port must not contain a value conversion (MOS/port contract 4).
/// Implicit representation-preserving wrappers are transparent; explicit
/// casts and width/sign/state changes remain directional assignments.
// A delay given with a net declaration assignment is the assignment's
// (10.3.3); one given without applies to the net's resolved value (28.16).
// That of a net of a user-defined nettype is its resolution's
// (resolveNettypeGroup).
bool netHasOwnDelay(const ast::NetSymbol& n) {
    return n.getDelay() != nullptr && n.getInitializer() == nullptr && !isNettypeNet(n);
}

bool sameIntegralType(const ast::Type& a, const ast::Type& b) {
    return a.isIntegral() && b.isIntegral() && a.getBitWidth() == b.getBitWidth() &&
           a.isSigned() == b.isSigned() && a.isFourState() == b.isFourState();
}
bool hasNetConversion(const ast::Expression& expression) {
    std::vector<const ast::Expression*> pending{&expression};
    while (!pending.empty()) {
        const auto* current = pending.back();
        pending.pop_back();
        switch (current->kind) {
            case ast::ExpressionKind::Conversion: {
                const auto& conversion = current->as<ast::ConversionExpression>();
                if (!conversion.isImplicit() ||
                    !sameIntegralType(*conversion.type, *conversion.operand().type))
                    return true;
                pending.push_back(&conversion.operand());
                break;
            }
            case ast::ExpressionKind::ElementSelect:
                pending.push_back(&current->as<ast::ElementSelectExpression>().value());
                break;
            case ast::ExpressionKind::RangeSelect:
                pending.push_back(&current->as<ast::RangeSelectExpression>().value());
                break;
            case ast::ExpressionKind::Concatenation: {
                const auto parts = current->as<ast::ConcatenationExpression>().operands();
                pending.insert(pending.end(), parts.begin(), parts.end());
                break;
            }
            default: break;
        }
    }
    return false;
}

}  // namespace

std::optional<sir::SlotKind> netKindOf(const ast::NetSymbol& n) {
    switch (n.netType.netKind) {
        case ast::NetType::Wire: return sir::SlotKind::Wire;
        case ast::NetType::Tri: return sir::SlotKind::Tri;
        case ast::NetType::WAnd: return sir::SlotKind::Wand;
        case ast::NetType::TriAnd: return sir::SlotKind::Triand;
        case ast::NetType::WOr: return sir::SlotKind::Wor;
        case ast::NetType::TriOr: return sir::SlotKind::Trior;
        case ast::NetType::Tri0: return sir::SlotKind::Tri0;
        case ast::NetType::Tri1: return sir::SlotKind::Tri1;
        case ast::NetType::Supply0: return sir::SlotKind::Supply0;
        case ast::NetType::Supply1: return sir::SlotKind::Supply1;
        case ast::NetType::UWire: return sir::SlotKind::Uwire;
        case ast::NetType::TriReg: return sir::SlotKind::Trireg;
        case ast::NetType::UserDefined: return sir::SlotKind::Nettype;
        default: return std::nullopt;
    }
}

/// The kind of the net that a port connection merges (table 23-1): the
/// internal or the external kind.
sir::SlotKind mergeNetKinds(sir::SlotKind internal, sir::SlotKind external) {
    using K = sir::SlotKind;
    const auto group = [](K k) {
        switch (k) {
            case K::Wire:
            case K::Tri: return 0;
            case K::Wand:
            case K::Triand: return 1;
            case K::Wor:
            case K::Trior: return 2;
            case K::Tri0: return 3;
            case K::Tri1: return 4;
            case K::Uwire: return 5;
            case K::Supply0: return 6;
            case K::Supply1: return 7;
            case K::Trireg: return 8;
            case K::Nettype:  // merged with one of its own nettype (shareNettype)
            case K::Var: break;
        }
        return 0;
    };
    // Rows internal, columns external, in the order of group(): E external,
    // I internal; e and i are the same with a warning of the table.
    static constexpr const char* kTable[] = {
        "EEEEEEEEE",  // wire, tri
        "IEeeeeEEe",  // wand, triand
        "IeEeeeEEe",  // wor, trior
        "IeeEeeEEI",  // tri0
        "IeeeEeEEI",  // tri1
        "IiiiiEEEi",  // uwire
        "IIIIIIEeI",  // supply0
        "IIIIIIeEI",  // supply1
        "IeeEEeEEE",  // trireg (P6 M5)
    };
    const char c = kTable[group(internal)][group(external)];
    return c == 'E' || c == 'e' ? external : internal;
}

/// The time unit and precision of the scope a procedure is in; 1ns/1ns
/// when nothing sets them (SCHEDULER_SPEC.md 1).
sir::TimeScale timeScaleOf(const ast::Scope& scope) {
    const std::optional<slang::TimeScale> ts = scope.getTimeScale();
    if (!ts) return {};
    return {exponentOf(ts->base), exponentOf(ts->precision)};
}

/// Whether a statement may wait (a timing control, wait, fork with join or
/// join_any). Unknown statements count as waiting. `dpi`: look into what C may
/// call. `suspends`: a call of process::suspend counts, as it may stop the
/// process that makes it (9.7).
struct WaitSearch {
    bool dpi = true;
    bool suspends = true;
};
bool mayWaitIn(const ast::Statement& s, std::vector<const ast::Symbol*>& seen, WaitSearch how) {
    switch (s.kind) {
        case ast::StatementKind::Empty:
        case ast::StatementKind::VariableDeclaration:
        case ast::StatementKind::Break:
        case ast::StatementKind::Continue:
        case ast::StatementKind::DisableFork:
        case ast::StatementKind::Disable:
        case ast::StatementKind::Return: return false;
        case ast::StatementKind::RandSequence: {
            // Its productions run in this thread (18.17). A code block may
            // hold a statement that generates a production around it.
            const auto& sequence = s.as<ast::RandSequenceStatement>();
            const ast::Symbol* start = sequence.firstProduction;
            if (start == nullptr || std::find(seen.begin(), seen.end(), start) != seen.end())
                return false;
            seen.push_back(start);
            return std::ranges::any_of(randSequenceBlocks(sequence), [&](const auto* block) {
                return mayWaitIn(*block, seen, how);
            });
        }
        case ast::StatementKind::RandCase:
            for (const auto& item : s.as<ast::RandCaseStatement>().items)
                if (mayWaitIn(*item.stmt, seen, how)) return true;
            return false;
        case ast::StatementKind::ExpressionStatement: {
            const ast::Expression& e = s.as<ast::ExpressionStatement>().expr;
            if (e.kind == ast::ExpressionKind::Assignment)
                return e.as<ast::AssignmentExpression>().timingControl != nullptr;
            if (e.kind != ast::ExpressionKind::Call) return false;
            // A function never waits; a task may if its body may (13.3).
            const auto& call = e.as<ast::CallExpression>();
            if (call.isSystemCall()) return false;
            const ast::SubroutineSymbol& sub = *std::get<0>(call.subroutine);
            if (sub.subroutineKind == ast::SubroutineKind::Function)
                return how.suspends && isProcessSuspend(sub);
            // Built-in tasks (process.await, semaphore.get and blocking mailbox
            // methods) can suspend even though slang supplies no SV body.
            if (sub.flags.has(ast::MethodFlags::DPIContext))
                return how.dpi && hasWaitingDpiExport(sub.getParentScope()->getCompilation());
            if (isVirtualMethod(sub) || sub.flags.has(ast::MethodFlags::BuiltIn)) return true;
            if (isBroadcast(sub)) return true;  // The join of its fork.
            const auto& body = definitionOf(sub);
            if (std::find(seen.begin(), seen.end(), &body) != seen.end()) return false;
            seen.push_back(&body);
            return mayWaitIn(body.getBody(), seen, {.dpi = how.dpi});
        }
        case ast::StatementKind::List:
            for (const ast::Statement* item : s.as<ast::StatementList>().list)
                if (mayWaitIn(*item, seen, how)) return true;
            return false;
        case ast::StatementKind::Block: {
            const auto& b = s.as<ast::BlockStatement>();
            if (b.blockKind != ast::StatementBlockKind::Sequential &&
                b.blockKind != ast::StatementBlockKind::JoinNone)
                return true;
            return b.blockKind == ast::StatementBlockKind::Sequential &&
                   mayWaitIn(b.body, seen, how);
        }
        case ast::StatementKind::Conditional: {
            const auto& c = s.as<ast::ConditionalStatement>();
            return mayWaitIn(c.ifTrue, seen, how) ||
                   (c.ifFalse != nullptr && mayWaitIn(*c.ifFalse, seen, how));
        }
        case ast::StatementKind::Case: {
            const auto& c = s.as<ast::CaseStatement>();
            for (const auto& g : c.items)
                if (mayWaitIn(*g.stmt, seen, how)) return true;
            return c.defaultCase != nullptr && mayWaitIn(*c.defaultCase, seen, how);
        }
        case ast::StatementKind::PatternCase: {
            const auto& c = s.as<ast::PatternCaseStatement>();
            for (const auto& g : c.items)
                if (mayWaitIn(*g.stmt, seen, how)) return true;
            return c.defaultCase != nullptr && mayWaitIn(*c.defaultCase, seen, how);
        }
        case ast::StatementKind::ForLoop:
            return mayWaitIn(s.as<ast::ForLoopStatement>().body, seen, how);
        case ast::StatementKind::ForeachLoop:
            return mayWaitIn(s.as<ast::ForeachLoopStatement>().body, seen, how);
        case ast::StatementKind::RepeatLoop:
            return mayWaitIn(s.as<ast::RepeatLoopStatement>().body, seen, how);
        case ast::StatementKind::WhileLoop:
            return mayWaitIn(s.as<ast::WhileLoopStatement>().body, seen, how);
        case ast::StatementKind::DoWhileLoop:
            return mayWaitIn(s.as<ast::DoWhileLoopStatement>().body, seen, how);
        case ast::StatementKind::ForeverLoop:
            return mayWaitIn(s.as<ast::ForeverLoopStatement>().body, seen, how);
        case ast::StatementKind::ImmediateAssertion: {
            // The action blocks of a simple assertion run here (16.3); the
            // action of a deferred one runs later, not in this thread (16.4).
            const auto& a = s.as<ast::ImmediateAssertionStatement>();
            if (a.isDeferred) return false;
            return (a.ifTrue != nullptr && mayWaitIn(*a.ifTrue, seen, how)) ||
                   (a.ifFalse != nullptr && mayWaitIn(*a.ifFalse, seen, how));
        }
        // A concurrent assertion is queued; its property and its actions run in
        // processes of their own (16.14.6).
        case ast::StatementKind::ConcurrentAssertion:
            return s.as<ast::ConcurrentAssertionStatement>().assertionKind ==
                   ast::AssertionKind::Expect;
        // Its static assertions start; the rest is there at all times (17.3).
        case ast::StatementKind::ProceduralChecker: return false;
        default: return true;
    }
}

bool hasWaitingDpiExport(ast::Compilation& compilation) {
    for (const auto& item : compilation.getDPIExports()) {
        const auto& sub = *item.subroutine;
        if (sub.subroutineKind != ast::SubroutineKind::Task) continue;
        std::vector<const ast::Symbol*> seen;
        // Look for actual SV waits without following another chain through C.
        if (mayWaitIn(sub.getBody(), seen, {.dpi = false})) return true;
    }
    return false;
}

bool mayWait(const ast::Statement& s, bool suspends) {
    std::vector<const ast::Symbol*> seen;
    return mayWaitIn(s, seen, {.suspends = suspends});
}

bool isNamedEvent(const ast::Expression& e) {
    return e.type->isEvent() || e.kind == ast::ExpressionKind::AssertionInstance;
}

const ast::Symbol* namedSymbol(const ast::Expression& e) {
    if (e.kind != ast::ExpressionKind::NamedValue &&
        e.kind != ast::ExpressionKind::HierarchicalValue)
        return nullptr;
    const ast::Symbol* s = &e.as<ast::ValueExpressionBase>().symbol;
    // A modport port that names a member of the interface instance is that
    // member (25.5).
    if (s->kind == ast::SymbolKind::ModportPort) {
        const ast::Symbol* internal = s->as<ast::ModportPortSymbol>().internalSymbol;
        if (internal != nullptr) return internal;
    }
    return s;
}

const ast::Expression* refConnection(const ast::Symbol& s) {
    if (s.kind != ast::SymbolKind::Variable) return nullptr;
    for (const auto* at = s.as<ast::VariableSymbol>().getFirstPortBackref(); at != nullptr;
         at = at->getNextBackreference()) {
        if (at->port->direction != ast::ArgumentDirection::Ref) continue;
        const auto* instance =
            at->port->getParentScope()->asSymbol().as<ast::InstanceBodySymbol>().parentInstance;
        const auto* connection =
            instance != nullptr ? instance->getPortConnection(*at->port) : nullptr;
        return connection != nullptr ? connection->getExpression() : nullptr;
    }
    return nullptr;
}

const ast::Expression* refPart(const ast::Expression& e) {
    // The connection can name the port of an instance around in turn.
    const ast::Expression* at = &e;
    for (const auto* symbol = namedSymbol(*at); symbol != nullptr; symbol = namedSymbol(*at)) {
        const auto* outer = refConnection(*symbol);
        if (outer == nullptr) return nullptr;
        at = outer;
    }
    return at == &e ? nullptr : at;
}

const ast::Symbol* ownSymbol(const ast::Expression& e) {
    const auto* member = e.as_if<ast::MemberAccessExpression>();
    if (member == nullptr) return namedSymbol(e);
    const auto* object = namedSymbol(member->value());
    if (object == nullptr || object->kind != ast::SymbolKind::Variable || object->name != "this" ||
        !object->as<ast::VariableSymbol>().flags.has(ast::VariableFlags::CompilerGenerated))
        return nullptr;
    return &member->member;
}

Record::Record(const ast::UnpackedUnionType& type) : type_(&type), fields_(type.fields) {
    // Four states also for a union of one member, as its tag too is
    // undefined at first (11.9).
    const auto width = std::max(1, std::bit_width(type.fields.size() - 1));
    tag_ = &type.getCompilation().getType(static_cast<slang::bitwidth_t>(width),
                                          ast::IntegralFlags::FourState);
}

std::vector<Record::Part> Record::parts() const {
    std::vector<Part> parts;
    parts.reserve(fields_.size() + 1);
    if (tag_ != nullptr) parts.push_back({nullptr, tag_});
    for (const auto* field : fields_)
        if (!field->getType().isVoid()) parts.push_back({field, &field->getType()});
    return parts;
}

std::optional<Record> recordOf(const ast::Type& t) {
    const ast::Type& c = t.getCanonicalType();
    if (const auto* structure = c.as_if<ast::UnpackedStructType>()) return Record(*structure);
    if (const auto* tagged = c.as_if<ast::UnpackedUnionType>(); tagged && tagged->isTagged)
        return Record(*tagged);
    return std::nullopt;
}

namespace {

const ast::Type& elementOfArrays(const ast::Type& t) {
    const ast::Type* c = &t.getCanonicalType();
    while (c->kind == ast::SymbolKind::FixedSizeUnpackedArrayType)
        c = &c->as<ast::FixedSizeUnpackedArrayType>().elementType.getCanonicalType();
    return *c;
}

}  // namespace

std::optional<Record> recordElement(const ast::Type& t) { return recordOf(elementOfArrays(t)); }

bool inLeaves(const ast::Type& t) {
    const ast::Type& element = elementOfArrays(t);
    return recordOf(element).has_value() || recordContainer(element).has_value();
}

Record theRecord(const ast::Type& t) {
    const ast::Type& c = elementOfArrays(t);
    if (const auto* tagged = c.as_if<ast::UnpackedUnionType>()) return Record(*tagged);
    return Record(c.as<ast::UnpackedStructType>());
}

bool hasEventLeaves(const ast::Type& t) {
    if (t.isEvent()) return true;
    if (t.isArray()) return hasEventLeaves(*t.getArrayElementType());
    if (const auto structure = recordOf(t))
        for (const auto& field : structure->parts())
            if (hasEventLeaves(field.getType())) return true;
    return false;
}

void structLeaves(const ast::Type& t, const std::string& prefix, std::vector<Leaf>& out,
                  const std::vector<sir::ArrayDim>& outer, bool initialized,
                  const slang::ConstantValue* value, ast::RandMode random) {
    std::vector<sir::ArrayDim> around = outer;
    std::vector<ContainerLevel> levels;
    if (const auto held = recordContainer(arrayElement(t, around), &levels)) {
        // One container for each leaf of the structure (SIR_SPEC.md 4.2),
        // whose elements have the defaults that the structure declares.
        const std::size_t first = out.size();
        structLeaves(held->type(), prefix, out, {}, false, nullptr, ast::RandMode::None);
        for (Leaf& leaf : std::span(out).subspan(first)) {
            leaf.preset = leaf.preset || leaf.filled;
            leaf.random = random;
            leaf.levels.insert(leaf.levels.begin(), levels.begin(), levels.end());
            leaf.dims.insert(leaf.dims.begin(), leaf.outside.begin(), leaf.outside.end());
            leaf.outside = around;
            leaf.filled = initialized;
        }
        return;
    }
    // An array of structures adds its dimensions to every leaf of the
    // structure (SIR_SPEC.md 4.2).
    if (!recordElement(t).has_value()) {
        const bool own = !initialized && hasMemberDefaults(t);  // of a union (7.3)
        out.push_back({.path = prefix,
                       .type = &t,
                       .dims = outer,
                       .initialized = initialized || own,
                       .value = initialized ? value : nullptr,
                       .own = own,
                       .random = random});
        return;
    }
    std::vector<sir::ArrayDim> dims = outer;
    const ast::Type* c = &t.getCanonicalType();
    while (c->kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        const auto& a = c->as<ast::FixedSizeUnpackedArrayType>();
        dims.push_back({a.range.left, a.range.right});
        c = &a.elementType.getCanonicalType();
        value = nullptr;
    }
    // Each leaf's value is its part of the structure's default value, as
    // UnpackedStructType::getDefaultValue composes it (7.2.2): an enclosing
    // member's initializer wins over the defaults inside it, and a member's
    // own initializer gives its folded constant.
    const auto parts = theRecord(*c).parts();
    // A tagged union's value has another shape: no leaf of it is known to be
    // one value.
    const bool known = value != nullptr && value->isUnpacked() && value->size() == parts.size();
    for (std::size_t k = 0; k < parts.size(); ++k) {
        const auto& f = parts[k];
        const ast::Expression* init = f.getInitializer();
        const slang::ConstantValue* member = nullptr;
        if (initialized)
            member = known ? &value->elements()[k] : nullptr;
        else if (init != nullptr && init->getConstant() != nullptr && !init->getConstant()->bad())
            member = init->getConstant();
        const auto declared = f.field != nullptr ? f.field->randMode : ast::RandMode::None;
        structLeaves(f.getType(), prefix + "." + std::string(f.name()), out, dims,
                     initialized || init != nullptr, member,
                     random == ast::RandMode::None ? random : declared);
    }
}

std::uint32_t leafCount(const ast::Type& t) {
    if (const auto held = recordContainer(elementOfArrays(t))) return leafCount(held->type());
    const auto st = recordElement(t);
    if (!st) return 1;
    std::uint32_t n = 0;
    for (const auto& f : st->parts())
        n += leafCount(f.getType());
    return n;
}

std::uint32_t leafOffset(const Record& st, const ast::FieldSymbol& f) {
    std::uint32_t n = 0;
    for (const auto& g : st.parts()) {
        if (g.field == &f) break;
        n += leafCount(g.getType());
    }
    return n;
}

bool inSlot(const ast::Symbol& s) {
    if (s.kind == ast::SymbolKind::Net) return true;
    if (!isVariable(s)) return false;
    return s.as<ast::VariableSymbol>().lifetime == ast::VariableLifetime::Static;
}

// --- Diagnostics and types ---------------------------------------------------

std::string Lowerer::kindWords(std::string_view category, std::string_view kind) {
    // slang's name of the kind of a construct, in the words of the
    // language where the name is not one a user writes.
    static constexpr std::pair<std::string_view, std::string_view> words[] = {
        {"Sequence", "sequence declaration"},
        {"Property", "property declaration"},
        {"Checker", "checker declaration"},
        {"CheckerInstance", "checker instance"},
        {"CovergroupType", "covergroup declaration"},
        {"ElabSystemTask", "elaboration system task"},
        {"ConcurrentAssertion", "concurrent assertion"},
        {"ProceduralChecker", "checker instance in a procedure"},
        {"RandSequence", "randsequence statement"},
        {"Dist", "dist expression"},
        {"TaggedUnion", "tagged union expression"},
        {"AssertionInstance", "sequence or property instance"},
        {"ClockingEvent", "clocking event expression"},
    };
    for (const auto& [name, text] : words)
        if (name == kind) return std::string(text);
    return std::string(category) + " '" + std::string(kind) + "'";
}

void Lowerer::unsupported(slang::SourceLocation sl, std::string_view what) {
    report(sl, what);
    throw Unsupported{};
}

void Lowerer::error(slang::SourceLocation sl, std::string_view what, slang::SourceLocation noteAt,
                    std::string_view note) {
    reportError(sl, what, noteAt, note);
    throw Unsupported{};
}

void Lowerer::declarationError(slang::SourceLocation sl, std::string_view what) {
    if (reported_.emplace(sl.buffer().getId(), sl.offset(), std::string(what)).second)
        reportError(sl, what);
    throw Unsupported{};
}

void Lowerer::reportError(slang::SourceLocation sl, std::string_view what,
                          slang::SourceLocation noteAt, std::string_view note) {
    ++numErrors_;
    rememberError(firstError_, sm_, sl, what);
    const auto line = [&](slang::SourceLocation at, std::string_view kind, std::string_view text) {
        if (at.valid())
            diags_ += diagnosticPlace(sm_, at) + ": ";
        else
            diags_ += "kirimasim: ";
        diags_ += kind;
        diags_ += text;
        diags_ += '\n';
    };
    line(sl, "error: ", what);
    if (noteAt.valid()) line(noteAt, "note: ", note);
}

void Lowerer::warning(slang::SourceLocation sl, std::string_view what) {
    if (std::find(warned_.begin(), warned_.end(), sl) != warned_.end()) return;
    warned_.push_back(sl);
    ++numWarnings_;
    if (sl.valid())
        diags_ += diagnosticPlace(sm_, sl) + ": ";
    else
        diags_ += "kirimasim: ";
    diags_ += "warning: ";
    diags_ += what;
    diags_ += '\n';
}

void Lowerer::report(slang::SourceLocation sl, std::string_view what, std::string_view name,
                     std::string_view note) {
    // One declaration of a parameterized class is met once for each
    // specialization: report each place and message once.
    if (!reported_.emplace(sl.buffer().getId(), sl.offset(), std::string(what)).second) return;
    ++numErrors_;
    rememberError(firstError_, sm_, sl, what, true);
    const std::string at =
        sl.valid() ? diagnosticPlace(sm_, sl) + ": " : std::string("kirimasim: ");
    diags_ += at;
    diags_ += "error: unsupported: ";
    diags_ += what;
    diags_ += " (not implemented yet)";
    if (!name.empty()) {
        diags_ += " [";
        diags_ += name;
        diags_ += ']';
    }
    diags_ += '\n';
    if (note.empty()) return;
    diags_ += at;
    diags_ += "note: ";
    diags_ += note;
    diags_ += '\n';
}

sir::SourceLoc Lowerer::loc(slang::SourceLocation sl) {
    if (!sl.valid()) return {};
    // Most of what is made after each other is written on one line.
    const auto onLine = [&](slang::SourceLocation at) -> sir::SourceLoc {
        return {line_.file, line_.number,
                static_cast<std::uint32_t>(at.offset() - line_.begin) + 1};
    };
    if (sl.buffer().getId() == line_.buffer && sl.offset() >= line_.begin &&
        sl.offset() < line_.end)
        return onLine(sl);
    // Text expanded from a macro, its arguments included, is placed at the
    // outermost invocation, in the file where that is written; included text
    // stays in its file. So every number of the table names a file buffer,
    // and the line and the column are of one place in it. `line gives what
    // follows it in the buffer another name, along with the line (22.12).
    sl = sm_.getFullyExpandedLoc(sl);
    const std::pair file{sl.buffer().getId(), sm_.getFileName(sl)};
    auto it = fileIds_.find(file);
    if (it == fileIds_.end()) {
        const auto id = static_cast<std::uint32_t>(design_.sources.size());
        design_.sources.emplace_back(file.second);
        it = fileIds_.emplace(file, id).first;
    }
    const auto text = sm_.getSourceText(sl.buffer());
    const auto offset = std::min<std::size_t>(sl.offset(), text.size());
    const auto before = text.substr(0, offset).find_last_of("\r\n");
    const auto after = text.find_first_of("\r\n", offset);
    line_ = {.buffer = sl.buffer().getId(),
             .begin = before == std::string_view::npos ? 0 : before + 1,
             .end = after == std::string_view::npos ? text.size() : after,
             .file = it->second,
             .number = static_cast<std::uint32_t>(sm_.getLineNumber(sl))};
    return onLine(sl);
}

sir::Type Lowerer::typeOf(const ast::Type& type, slang::SourceLocation sl) {
    const ast::Type& t = type.getCanonicalType();
    if (t.isCovergroup()) return sir::u2(64);
    if (t.isVirtualInterface()) return interfaceType(t, sl);
    if (t.isClass()) {
        // A built-in class (process, mailbox, semaphore) has no place in
        // the source: the report names the place that uses it.
        if (!supportedClass(t.as<ast::ClassType>())) unsupported(sl, "type '" + t.toString() + "'");
        return sir::classType(classOf(t, sl));
    }
    if (t.isAssociativeArray()) return associativeType(t, sl);
    if (isDynamicContainer(t)) return containerType(t, sl);
    if (t.isString()) return sir::Type{sir::TypeKind::String, 0};
    // A handle to a kernel event (SIR_SPEC.md 3.2.1).
    if (t.isEvent()) return sir::Type{sir::TypeKind::Event, 0};
    // Chandle tokens and null share their SIR type (VALUE_SEMANTICS.md 7.8).
    if (t.isCHandle() || t.isNull()) return sir::Type{sir::TypeKind::Chandle, 0};
    if (t.isFloating())
        return t.as<ast::FloatingType>().floatKind == ast::FloatingType::ShortReal
                   ? sir::Type{sir::TypeKind::ShortReal, 0}
                   : sir::Type{sir::TypeKind::Real, 0};  // real and realtime (6.12)
    if (isOverlay(t)) return overlayType(t, sl);
    if (!t.isIntegral()) unsupported(sl, "type '" + t.toString() + "'");
    const std::uint32_t w = t.getBitWidth();
    if (w == 0) unsupported(sl, "a value of no bits");
    if (t.isFourState()) return t.isSigned() ? sir::s4(w) : sir::u4(w);
    return t.isSigned() ? sir::s2(w) : sir::u2(w);
}

// --- Building blocks ---------------------------------------------------------

sir::BlockId Lowerer::newBlock() {
    blocks().emplace_back();
    return sir::BlockId{static_cast<std::uint32_t>(blocks().size() - 1)};
}

Val Lowerer::blockParam(sir::BlockId b, sir::Type t) {
    const sir::TempId p = newTemp();
    block(b).params.push_back({p, t});
    return {sir::Operand::temp(p), t};
}

Val Lowerer::emit(sir::Op op, sir::Type t, std::vector<sir::Operand> ops,
                  slang::SourceLocation sl) {
    const sir::TempId r = newTemp();
    block(b_.block).instrs.push_back({op, t, r, std::move(ops), loc(sl)});
    return {sir::Operand::temp(r), t};
}

void Lowerer::emitVoid(sir::Op op, std::vector<sir::Operand> ops, slang::SourceLocation sl,
                       sir::ErrorOrigin origin) {
    block(b_.block).instrs.push_back(
        {op, sir::voidType(), sir::kNone, std::move(ops), loc(sl), origin});
}

void Lowerer::emitInto(sir::BlockId b, sir::Op op, std::vector<sir::Operand> ops,
                       slang::SourceLocation sl) {
    block(b).instrs.push_back({op, sir::voidType(), sir::kNone, std::move(ops), loc(sl)});
}

void Lowerer::terminate(sir::Op op, std::vector<sir::Operand> ops, slang::SourceLocation sl) {
    emitVoid(op, std::move(ops), sl);
    b_.dead = true;
}

Val Lowerer::constant(sir::Type t, std::uint64_t a, std::uint64_t b) {
    // A wider type gets a and b as its low word, zero above.
    const std::size_t words = sir::isIntegral(t) ? sir::integralWords(t.width) : 1;
    std::vector<std::uint64_t> aw(words, 0);
    std::vector<std::uint64_t> bw(words, 0);
    aw[0] = a;
    bw[0] = b;
    return constantWords(t, std::move(aw), std::move(bw));
}

Val Lowerer::allXConstant(sir::Type t) {
    const std::size_t words = sir::integralWords(t.width);
    return constantWords(t, std::vector<std::uint64_t>(words, ~std::uint64_t{0}),
                         std::vector<std::uint64_t>(words, ~std::uint64_t{0}));
}

Val Lowerer::constantWords(sir::Type t, std::vector<std::uint64_t> a,
                           std::vector<std::uint64_t> b) {
    // The bits above the width are 0 (SIR_SPEC.md 6).
    const std::uint32_t top = sir::isIntegral(t) ? t.width % 64 : 0;
    if (top != 0) {
        a.back() &= (std::uint64_t{1} << top) - 1;
        b.back() &= (std::uint64_t{1} << top) - 1;
    }
    sir::Constant c;
    c.type = t;
    c.aWords = std::move(a);
    if (sir::isFourState(t)) c.bWords = std::move(b);
    const auto id = static_cast<sir::ConstId>(design_.constants.size());
    design_.constants.push_back(std::move(c));
    return {sir::Operand::constant(id), t};
}

// --- Variables ---------------------------------------------------------------

const ast::InstanceSymbolBase* instanceOfBody(const ast::Symbol& scope) {
    if (const auto* body = scope.as_if<ast::InstanceBodySymbol>()) return body->parentInstance;
    if (const auto* body = scope.as_if<ast::CheckerInstanceBodySymbol>())
        return body->parentInstance;
    return nullptr;
}

std::string Lowerer::scopeNameOf(const ast::Symbol& sym) const {
    // The scope a declaration or assignment is in, for %m and $error
    // (SYSTEM_TASKS.md 3.8): the instance, subroutine, named block or
    // generate block; unnamed blocks are not part of the hierarchy.
    for (const ast::Scope* sc = sym.getParentScope(); sc != nullptr;
         sc = sc->asSymbol().getParentScope()) {
        const ast::Symbol& s = sc->asSymbol();
        if (s.kind == ast::SymbolKind::StatementBlock && s.name.empty()) continue;
        if (instanceOfBody(s) != nullptr || s.kind == ast::SymbolKind::Package ||
            s.kind == ast::SymbolKind::CompilationUnit)
            break;
        return hierarchicalName(s);
    }
    return design_.instance(instance_).scopeName;
}

std::string Lowerer::scopeInside(const ast::Symbol* block) const {
    return block && !block->name.empty() ? b_.scope + "." + blockName(block->name) : b_.scope;
}

std::string Lowerer::blockName(std::string_view name) {
    // slang's paths write an escaped identifier with its backslash and the
    // space that ends it for instances, generate blocks and subroutines,
    // and bare for a named block of statements. A named block is written
    // as the others are (SYSTEM_TASKS.md 3.8).
    const auto letter = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    const bool plain = !name.empty() && letter(name[0]) && std::ranges::all_of(name, [&](char c) {
        return letter(c) || (c >= '0' && c <= '9') || c == '$';
    });
    return plain ? std::string(name) : "\\" + std::string(name) + " ";
}

std::string Lowerer::hierarchicalName(const ast::Symbol& s) {
    if (s.kind != ast::SymbolKind::StatementBlock) return s.getHierarchicalPath();
    // The named scope that holds the block: unnamed blocks are no part of
    // the hierarchy.
    std::string outer;
    for (const ast::Scope* sc = s.getParentScope(); sc != nullptr;
         sc = sc->asSymbol().getParentScope()) {
        const ast::Symbol& up = sc->asSymbol();
        if (up.kind == ast::SymbolKind::StatementBlock && up.name.empty()) continue;
        const auto* instance = instanceOfBody(up);
        outer = instance != nullptr ? instance->getHierarchicalPath() : hierarchicalName(up);
        break;
    }
    return outer + (outer.empty() ? "" : ".") + blockName(s.name);
}

sir::SlotId Lowerer::slotOf(const ast::ValueSymbol& v, slang::SourceLocation sl) {
    if (auto it = slots_.find(&v); it != slots_.end()) return it->second;
    if (refConnection(v) != nullptr)
        unsupported(sl, "this use of a ref port that is connected to a part of a variable");
    // A static variable of a subroutine belongs to it (SIR_SPEC.md 3.3),
    // whether the subroutine or a hierarchical name from outside it (13.3.1,
    // 23.6) is lowered first: the subroutine is lowered here, which makes
    // the variable when its body uses it.
    std::optional<sir::SubroutineId> owner;
    if (const ast::SubroutineSymbol* sub = declaringSubroutine(v);
        sub != nullptr && (!b_.isSub || b_.subSymbol != sub)) {
        owner = subroutineOf(*sub, sl);
        if (auto it = slots_.find(&v); it != slots_.end()) return it->second;
    }
    if (inLeaves(v.getType())) unsupported(sl, "unpacked structure used as a whole here");
    const sir::SlotId id = newSlot(v, {"", &v.getType()}, sl);
    if (owner) design_.slot(id).subroutine = *owner;
    slots_.emplace(&v, id);
    return id;
}

const ast::SubroutineSymbol* Lowerer::declaringSubroutine(const ast::Symbol& s) {
    for (const ast::Scope* sc = s.getParentScope(); sc != nullptr;
         sc = sc->asSymbol().getParentScope()) {
        const ast::Symbol& scope = sc->asSymbol();
        if (scope.kind == ast::SymbolKind::Subroutine) return &scope.as<ast::SubroutineSymbol>();
        if (instanceOfBody(scope) != nullptr) return nullptr;
    }
    return nullptr;
}

std::optional<sir::InstanceId> Lowerer::declaringInstance(const ast::Symbol& s) {
    if (const std::optional<sir::InstanceId> row = rowOf(s)) return row;
    for (const ast::Scope* sc = s.getParentScope(); sc != nullptr;
         sc = sc->asSymbol().getParentScope()) {
        const ast::InstanceSymbolBase* inst = instanceOfBody(sc->asSymbol());
        if (inst == nullptr) continue;
        if (const auto it = instanceIds_.find(inst); it != instanceIds_.end()) return it->second;
        return std::nullopt;
    }
    return std::nullopt;
}

sir::SlotId Lowerer::paramSlot(const ast::ParameterSymbol& p, slang::SourceLocation sl) {
    if (auto it = slots_.find(&p); it != slots_.end()) return it->second;
    if (auto it = structSlots_.find(&p); it != structSlots_.end()) return it->second;
    const bool record = recordElement(p.getType()).has_value();
    std::vector<sir::ArrayDim> dims;
    const ast::Type& et = arrayElement(p.getType(), dims);
    if (et.isUnpackedArray())
        unsupported(sl, "parameter of type '" + p.getType().toString() + "' at a run-time index");
    // Its scope: a package or compilation unit, or else the instance whose
    // body declares it.
    const sir::InstanceId saved = instance_;
    instance_ = declaringInstance(p).value_or(instance_);
    const sir::SlotId id = record ? structSlots(p, sl) : slotOf(p, sl);
    const std::uint32_t leaves = record ? leafCount(p.getType()) : 1;
    for (std::uint32_t k = 0; k < leaves; ++k)
        design_.slot(sir::SlotId{id.index() + k}).instance = instance_;
    // The elements in slot order: the rightmost dimension fastest (4.2).
    std::vector<const slang::ConstantValue*> values;
    const auto flatten = [&](const slang::ConstantValue& cv, auto& self) -> void {
        if (!cv.isUnpacked()) {
            values.push_back(&cv);
            return;
        }
        for (const slang::ConstantValue& e : cv.elements())
            self(e, self);
    };
    const auto held =
        record ? slang::ConstantValue() : storedConstant(p.getType(), p.getValue(), sl);
    if (!record) flatten(held, flatten);
    if (!record && values.size() != sir::elementCount(design_.slot(id))) {
        instance_ = saved;
        unsupported(sl, "the value of parameter '" + std::string(p.name) + "'");
    }
    // The stores are the declaration's.
    const slang::SourceLocation at = p.location;
    ensureStaticInit(p, at);
    Body body = std::move(b_);
    b_ = std::move(staticBody_[instance_]);
    const auto restore = [&] {
        staticBody_[instance_] = std::move(b_);
        b_ = std::move(body);
        instance_ = saved;
    };
    try {
        if (record) {
            Storage dst;
            dst.slot = id;
            Stores stores;
            assignConstantAggregate(dst, p.getType(), p.getValue(), stores, at);
            flushStores(stores, false, at);
        }
        const sir::Type t = design_.slot(id).type;
        for (std::size_t i = 0; i < values.size(); ++i) {
            sir::Operand o = sir::Operand::slot(id);
            o.firstElem = static_cast<std::uint32_t>(i);
            o.numElems = 1;
            emitVoid(sir::Op::Store, {o, constantFrom(*values[i], t, at).op}, at);
        }
        if (!record) noteWrite({id, 0, 0, 0, 0});
    } catch (const Unsupported&) {
        restore();
        throw;
    }
    restore();
    return id;
}

void Lowerer::declareFreeVariable(const ast::VariableSymbol& v) {
    const auto integral = [](const auto& self, const ast::Type& type) -> bool {
        if (const auto record = recordOf(type)) {
            if (type.isTaggedUnion()) return false;
            return std::ranges::all_of(
                record->fields(), [&](const auto* field) { return self(self, field->getType()); });
        }
        if (type.isUnpackedArray()) {
            const auto* element = type.getArrayElementType();
            return type.getCanonicalType().kind == ast::SymbolKind::FixedSizeUnpackedArrayType &&
                   self(self, *element);
        }
        return type.isIntegral() && !type.isEnum();
    };
    if (!integral(integral, v.getType()))
        unsupported(v.location, "a free variable of a checker of this type");
    freeVariables_.emplace_back(instance_, &v);
}

const ast::Expression* Lowerer::declaredInitializer(const ast::ValueSymbol& v) {
    if (const ast::Expression* init = v.getInitializer()) return init;
    if (v.kind == ast::SymbolKind::FormalArgument && v.getParentScope() != nullptr) {
        // An output argument of a checker is initialized as a variable is (17.2).
        const auto& scope = v.getParentScope()->asSymbol();
        if (const auto* body = scope.as_if<ast::CheckerInstanceBodySymbol>())
            for (const auto& connection : body->parentInstance->getPortConnections())
                if (&connection.formal == &v) return connection.getOutputInitialExpr();
    }
    if (v.kind != ast::SymbolKind::Variable) return nullptr;
    for (const auto* ref = v.getFirstPortBackref(); ref != nullptr;
         ref = ref->getNextBackreference())
        if (ref->port->direction == ast::ArgumentDirection::Out && ref->port->hasInitializer())
            return ref->port->getInitializer();
    return nullptr;
}

sir::SlotId Lowerer::structSlots(const ast::ValueSymbol& v, slang::SourceLocation sl) {
    // One slot per innermost member, in declaration order (SIR_SPEC.md 4.2).
    if (auto it = structSlots_.find(&v); it != structSlots_.end()) return it->second;
    if (refConnection(v) != nullptr)
        unsupported(sl, "this use of a ref port that is connected to a part of a variable");
    // The coverage runtime holds the options of a covergroup. A read or an
    // assignment of one member goes there (coverageOptionAccess); slots made
    // here would hold values that it never sees.
    if (isCoverageOptions(v))
        unsupported(sl, "'" + std::string(v.name) +
                            "' of a covergroup except to read or assign one member");
    std::vector<Leaf> leaves;
    structLeaves(v.getType(), "", leaves);
    // No leaves, no slots, and no slot number to give back.
    if (leaves.empty())
        unsupported(sl, "variable '" + std::string(v.name) + "' of a structure with no fields");
    const auto first = static_cast<sir::SlotId>(design_.slots.size());
    for (const Leaf& l : leaves)
        newSlot(v, l, sl, !l.given());
    structSlots_.emplace(&v, first);
    if (isNettypeNet(v))
        noteNettypeNet(v.as<ast::NetSymbol>(), first, static_cast<std::uint32_t>(leaves.size()));
    return first;
}

Lowerer::LeafStorage Lowerer::leafStorage(const Leaf& leaf, slang::SourceLocation sl) {
    // Any fixed-size member of a structure in a container belongs to each
    // element, not to an array of containers.
    if (!leaf.levels.empty()) return {wrapLevels(leaf.levels, leaf, sl), leaf.outside, sir::kNone};
    LeafStorage held{{}, leaf.dims, sir::kNone};
    const ast::Type& element = arrayElement(*leaf.type, held.dims);
    held.type = typeOf(element, sl);
    held.declType = memoryDeclType(element, held.dims, sl);
    return held;
}

sir::SlotId Lowerer::newSlot(const ast::ValueSymbol& v, const Leaf& leaf, slang::SourceLocation sl,
                             bool defaultEligible) {
    if (v.kind == ast::SymbolKind::ClassProperty) {
        for (const ast::Scope* scope = v.getParentScope(); scope != nullptr;
             scope = scope->asSymbol().getParentScope()) {
            if (scope->asSymbol().kind != ast::SymbolKind::ClassType) continue;
            const auto& classType = scope->asSymbol().as<ast::ClassType>();
            // A specialization has static properties of its own (8.25); the
            // generic declaration itself has none to give storage to.
            if (classType.isUninstantiated)
                unsupported(sl, "static property of a parameterized class");
        }
    }
    // A variable or net of a package or of a compilation unit ($unit,
    // 3.12.1) belongs to its row, one in the design (SIR_SPEC.md 3.3).
    const std::optional<sir::InstanceId> row = rowOf(v);
    sir::SlotKind kind = sir::SlotKind::Var;
    const ast::NetSymbol* delayed = nullptr;
    if (v.kind == ast::SymbolKind::Net) {
        const auto& n = v.as<ast::NetSymbol>();
        const std::optional<sir::SlotKind> k = netKindOf(n);
        if (!k) unsupported(sl, "net of kind '" + std::string(n.netType.name) + "'");
        delayed = delayOf(n);
        kind = *k;
    }
    const ast::Type& t = elementOfArrays(*leaf.type);
    if (t.isUnpackedArray() && !isDynamicContainer(t) && !t.isAssociativeArray())
        unsupported(sl, "variable of type '" + leaf.type->toString() + "'");
    // Static variables of unnamed blocks share a hierarchical path; the
    // second and later get "~2", "~3", ... (names are for diagnostics and
    // the text form, and must be unique; SIR_SPEC.md 3.1). A member of an
    // unpacked structure adds its path, ".x" (SIR_SPEC.md 4.2).
    sir::Slot s;
    s.name = v.getHierarchicalPath();
    if (row && v.getParentScope() == &instanceSyms_[row->index()]->as<ast::Scope>())
        s.name = design_.instance(*row).scopeName + "::" + std::string(v.name);
    s.name += leaf.path;
    if (const std::uint32_t n = ++slotNames_[s.name]; n > 1) s.name += "~" + std::to_string(n);
    LeafStorage held = leafStorage(leaf, sl);
    s.type = held.type;
    s.dims = std::move(held.dims);
    s.declType = held.declType;
    // A container is held by a variable (the SIR verifier holds it to that). An input port
    // of a queue or dynamic array type with no var keyword is a net to
    // slang (23.2.2.3); it has one source, its connection, and is kept as
    // the variable that "input var" declares.
    if (sir::isContainer(s.type)) kind = sir::SlotKind::Var;
    s.kind = kind;
    if (initValues_ && defaultEligible && kind == sir::SlotKind::Var && sir::isFourState(s.type) &&
        isVariable(v)) {
        const auto& variable = v.as<ast::VariableSymbol>();
        s.defaultInit =
            v.kind == ast::SymbolKind::FormalArgument
                ? v.as<ast::FormalArgumentSymbol>().direction == ast::ArgumentDirection::Out &&
                      declaredInitializer(variable) == nullptr
                : declaredInitializer(variable) == nullptr;
    }
    if (sir::elementCount(s) == 0 ||
        sir::elementCount(s) > std::numeric_limits<std::uint32_t>::max())
        unsupported(sl, "a fixed array beyond the SIR element-address range");
    s.instance = row.value_or(instance_);
    if (s.kind == sir::SlotKind::Trireg) s.charge = triregCharge(v.as<ast::NetSymbol>());
    // A variable or argument of the subroutine being lowered belongs to it.
    if (b_.isSub) {
        for (const ast::Scope* sc = v.getParentScope(); sc != nullptr;
             sc = sc->asSymbol().getParentScope()) {
            if (&sc->asSymbol() == b_.subSymbol) {
                // A guard's or watch's variables are those of the task that waits.
                // subSymbol is set here only when the waiter is a task, so its
                // frameOf names a subroutine.
                const sir::Subroutine& cur = design_.subroutine(b_.sub);
                s.subroutine =
                    sir::readsWaiterFrame(cur.kind) ? cur.frameOf.asSubroutine() : b_.sub;
                break;
            }
            if (instanceOfBody(sc->asSymbol()) != nullptr) break;
        }
    }
    const auto id = static_cast<sir::SlotId>(design_.slots.size());
    design_.names.push_back({s.name, id});
    const bool trireg = s.kind == sir::SlotKind::Trireg;
    design_.slots.push_back(std::move(s));
    if (delayed != nullptr) delayedNets_.push_back({id, delayed});
    if (isVariable(v) && v.as<ast::VariableSymbol>().flags.has(ast::VariableFlags::Const))
        constants_.insert(id);
    // P6 M5 (VALUE_SEMANTICS.md 5.7): a trireg holds its value, so it is a
    // strength net even with one driver or none.
    if (trireg) strengthNets_.try_emplace(id, loc(sl));
    // The leaves of a structure are one net (structSlots).
    if (kind == sir::SlotKind::Nettype && !recordElement(v.getType()).has_value())
        noteNettypeNet(v.as<ast::NetSymbol>(), id, 1);
    return id;
}

sir::FrameVarId Lowerer::frameVarOf(const ast::VariableSymbol& v, slang::SourceLocation sl) {
    if (auto it = b_.frameVars.find(&v); it != b_.frameVars.end()) return it->second;
    // A fixed-size unpacked array keeps its dimensions; its elements follow
    // in the frame (SIR_SPEC.md 7.4).
    std::vector<sir::ArrayDim> dims;
    const ast::Type& et = arrayElement(v.getType(), dims);
    if ((et.isUnpackedArray() && !isDynamicContainer(et) && !et.isAssociativeArray()) ||
        inLeaves(v.getType()))
        unsupported(sl, "automatic variable of type '" + v.getType().toString() + "'");
    LeafStorage held = leafStorage({"", &v.getType()}, sl);
    const auto id = static_cast<sir::FrameVarId>(frameVars().size());
    frameVars().push_back(
        {std::string(v.name), held.type, held.declType, std::move(held.dims), {}});
    b_.frameVars.emplace(&v, id);
    ownFrame(v, id);
    return id;
}

const ast::Type& arrayElement(const ast::Type& type, std::vector<sir::ArrayDim>& dims) {
    const ast::Type* t = &type.getCanonicalType();
    while (t->kind == ast::SymbolKind::FixedSizeUnpackedArrayType) {
        const auto& a = t->as<ast::FixedSizeUnpackedArrayType>();
        dims.push_back({a.range.left, a.range.right});
        t = &a.elementType.getCanonicalType();
    }
    return *t;
}

std::optional<sir::FrameVarId> Lowerer::findFrameVar(const ast::Symbol& s) const {
    if (auto it = b_.frameVars.find(&s); it != b_.frameVars.end()) return it->second;
    return std::nullopt;
}

sir::FrameVarId Lowerer::newFrameVar(sir::Type t) {
    const auto id = static_cast<sir::FrameVarId>(frameVars().size());
    frameVars().push_back({std::string(), t, sir::kNone});
    return id;
}

void Lowerer::noteWrite(const sir::SlotRange& logical) {
    const sir::SlotRange r = sir::physicalRange(design_, logical);
    const sir::Slot& s = design_.slot(r.slot);
    std::vector<sir::SlotRange>& writes =
        b_.throughHandle ? (b_.isSub ? subHandleWrites_[b_.sub] : handleWrites_[b_.proc])
        : b_.isSub       ? subWrites_[b_.sub]
                         : proc().writes;
    for (const sir::SlotRange& w : writes)
        if (sir::covers(s, w, r)) return;
    writes.push_back(r);
}

void Lowerer::noteRead(const sir::SlotRange& r, bool twoState, bool triggered) {
    if (b_.timingControls != 0) return;
    if (b_.actions == 0 && b_.classReferenceDepth == 0)
        b_.reads.push_back({{sir::physicalRange(design_, r),
                             twoState && sir::isFourState(design_.slot(r.slot).type), triggered},
                            b_.throughHandle});
}

void Lowerer::noteTags(const std::vector<NotedRead>& tags) {
    b_.reads.insert(b_.reads.end(), tags.begin(), tags.end());
}

bool Lowerer::wakesFor(const ReadRange& outer, const ReadRange& inner) const {
    return outer.slot == inner.slot && (inner.twoState || !outer.twoState) &&
           (outer.triggered || !inner.triggered) &&
           sir::covers(design_.slot(outer.slot), outer, inner);
}

std::vector<Lowerer::ReadRange> Lowerer::readsOf(const std::vector<NotedRead>& reads,
                                                 bool throughHandle) {
    std::vector<ReadRange> out;
    for (const NotedRead& r : reads)
        if (r.throughHandle == throughHandle) out.push_back(r);
    return out;
}

Val Lowerer::lowerTimingExpr(const ast::Expression& e) {
    const TimingReads timing(*this);
    return lowerExpr(e);
}

// --- Modules and procedures --------------------------------------------------

namespace {
/// The directives of Annex E that kirimasim does not apply (O16). slang
/// allows them only outside design elements, and keeps them as trivia
/// before the next token there: before a member of a compilation unit or
/// before its end.
std::vector<std::pair<slang::SourceLocation, std::string_view>>
ignoredDirectives(const ast::Compilation& compilation) {
    std::vector<std::pair<slang::SourceLocation, std::string_view>> found;
    const auto look = [&](slang::parsing::Token token) {
        for (const auto& trivia : token.trivia()) {
            if (trivia.kind != slang::parsing::TriviaKind::Directive) continue;
            const auto* directive = trivia.syntax();
            if (directive == nullptr) continue;
            using S = slang::syntax::SyntaxKind;
            const auto name = [&]() -> std::string_view {
                switch (directive->kind) {
                    case S::DefaultDecayTimeDirective: return "default_decay_time";
                    case S::DefaultTriregStrengthDirective: return "default_trireg_strength";
                    case S::DelayModeDistributedDirective: return "delay_mode_distributed";
                    case S::DelayModePathDirective: return "delay_mode_path";
                    case S::DelayModeUnitDirective: return "delay_mode_unit";
                    case S::DelayModeZeroDirective: return "delay_mode_zero";
                    default: return {};
                }
            }();
            if (!name.empty()) found.emplace_back(directive->sourceRange().start(), name);
        }
    };
    for (const auto& tree : compilation.getSyntaxTrees()) {
        if (tree->root().kind != slang::syntax::SyntaxKind::CompilationUnit) continue;
        const auto& unit = tree->root().as<slang::syntax::CompilationUnitSyntax>();
        for (const auto* member : unit.members)
            look(member->getFirstToken());
        look(unit.endOfFile);
    }
    return found;
}
}  // namespace

void Lowerer::lower(const ast::RootSymbol& root) {
    design_.timePrecision = precision_;
    const auto member = root.getCompilation().getOptions().minTypMax;
    design_.delayMember = member == ast::MinTypMax::Min   ? -1
                          : member == ast::MinTypMax::Max ? 1
                                                          : 0;
    root_ = &root;
    // P6 M5 (UNSPECIFIED_BEHAVIOR.md O16): Annex E is informative; its
    // directives are not applied.
    for (const auto& [at, name] : ignoredDirectives(root.getCompilation()))
        warning(at, "`" + std::string(name) + " is not applied; " +
                        (name.starts_with("delay_mode")
                             ? "a module has the delays that it declares"
                             : "a trireg takes its charge strength and decay time from its "
                               "declaration") +
                        " (IEEE 1800-2023 Annex E) [kirima-directive-ignored]");
    scanDisables(root);
    // Anonymous programs hold items that only programs use (24.6).
    for (const ast::CompilationUnitSymbol* unit : root.compilationUnits) {
        for (const ast::Symbol& m : unit->members()) {
            reportDpiImport(m);
        }
    }
    for (const ast::PackageSymbol* pkg : root.getCompilation().getPackages()) {
        for (const ast::Symbol& m : pkg->members()) {
            reportDpiImport(m);
        }
    }
    discoverClasses(root);
    if (numErrors_ != 0) return;
    declarePackages(root);
    if (std::ranges::contains(codeKinds_, std::string_view{"expression"}) && !numErrors_)
        beginCodeCoverage();
    collapseDelays(root);
    separateForcedPorts(root);
    for (const ast::InstanceSymbol* top : root.topInstances)
        declareInstance(*top, sir::kNone);
    settleNetKinds();
    instancesDeclared_ = true;
    resolveInterconnects(root);
    numberLaterInterfaces();
    if (!codeKinds_.empty() && !numErrors_) prepareCodeCoverage();
    bindInterfaceInstances();
    // Preserve the existing diagnostic walk when declarations already
    // failed; path preparation needs a complete eligible slot table.
    if (numErrors_ == 0) {
        prepareModulePaths();
        if (numErrors_ != 0) return;
    }
    std::vector<std::size_t> filledVirtualSlots;
    lowerClasses(filledVirtualSlots);
    for (const ast::InstanceSymbol* top : root.topInstances)
        lowerInstance(*top, top->body);
    lowerFreeVariables();
    lowerDpiExports(root);
    declareLateSpecializationStatics(filledVirtualSlots);
    resolveNettypes();
    // The static-init processes end here: the static variables of blocks
    // inside procedures add to them while the procedures are lowered.
    for (auto& [inst, body] : staticBody_) {
        Body saved = std::move(b_);
        b_ = std::move(body);
        // A compilation unit has no location of its own; its first
        // initializer's will do.
        slang::SourceLocation end = instanceSyms_[inst.index()]->location;
        if (!end.valid()) end = staticLoc_.at(inst);
        if (!b_.dead) terminate(sir::Op::Ret, {}, end);
        body = std::move(b_);
        b_ = std::move(saved);
    }
    checkStaticInitOrder();
    buildDumpTable();
    resolveAssertionSites();
    checkPropertyEvents();
    if (joinedWrites_) dropJoinedWrites();
    if (numErrors_ != 0) return;
    finishDesign();
    if (numErrors_ != 0) return;
    connectPartialNetPorts();
    checkModulePathDrivers();
    delayNets();
    if (numErrors_ != 0) return;
    prepareForeignNets();
    noteHighzDrivers();
    prepareStrengthNets();
    if (numErrors_ != 0) return;
    resolveNets();
    // Once every instruction names its slot: a gate that drives L and H has
    // its stores of the sides completed or removed there.
    checkClassExecutionSupport();
    if (numErrors_ != 0) return;
    finishStrengthNets();
    finishNetDelays();
    finishModulePaths();
    finishDrives();
    finishGateDelays();
    finishLoadPoints();
    finishDumpPorts();
    if (toggleCoverage_ && !numErrors_) bindToggleDeclarations();
    if (!numErrors_ && std::ranges::contains(codeKinds_, std::string_view{"fsm"}))
        bindFsmDeclarations();
    if (namesDefinitions_) listCoverageDefinitions();
}

std::string Lowerer::sourceText(slang::SourceRange r) const {
    const slang::SourceRange o = sm_.getFullyOriginalRange(r);
    if (o.start().buffer() != o.end().buffer() || o.end().offset() < o.start().offset()) return {};
    const std::string_view text = sm_.getSourceText(o.start().buffer());
    if (o.end().offset() > text.size()) return {};
    return std::string(text.substr(o.start().offset(), o.end().offset() - o.start().offset()));
}

void Lowerer::reportUnsupportedNet(sir::SourceLoc where, const std::string& reason) {
    ++numErrors_;
    if (!firstError_)
        firstError_ = InputError{
            reason, where.file < design_.sources.size() ? design_.sources[where.file] : "",
            where.line, where.column, true};
    diags_ += whereOf(where) + ": error: unsupported: " + reason + " (not implemented yet)\n";
}

std::string Lowerer::whereOf(const sir::SourceLoc& l) const {
    const std::string file = l.file < design_.sources.size() ? design_.sources[l.file] : "?";
    return file + ":" + std::to_string(l.line) + ":" + std::to_string(l.column);
}

std::string Lowerer::processName(const std::string& prefix, const std::string& kind) {
    const std::string key = prefix + "." + kind;
    return key + std::to_string(nameCounts_[key]++);
}

void Lowerer::dropProcesses(sir::ProcessId first) {
    design_.processes.resize(first.index());  // with any fork children
    combReads_.erase(first);
    combLocals_.erase(first);
    handleWrites_.erase(handleWrites_.lower_bound(first), handleWrites_.end());
    implicitLocations_.erase(implicitLocations_.lower_bound(first), implicitLocations_.end());
    optionReads_.erase(optionReads_.lower_bound(first), optionReads_.end());
    monitors_.erase(monitors_.lower_bound(first), monitors_.end());
    std::erase_if(containerSelections_, [&](const auto& entry) {
        return !entry.first.first && entry.first.second >= first.index();
    });
    strengths_.erase(strengths_.lower_bound(first), strengths_.end());
    netPorts_.erase(netPorts_.lower_bound(first), netPorts_.end());
    sides_.erase(sides_.lower_bound(first), sides_.end());
    std::erase_if(gateRows_, [&](const GateRow& row) { return row.process >= first; });
    // A static-init process made while lowering the dropped ones goes too.
    std::erase_if(staticInits_, [&](const auto& s) { return s.second >= first; });
    for (auto it = staticInit_.begin(); it != staticInit_.end();) {
        if (it->second >= first) {
            staticBody_.erase(it->first);
            staticLoc_.erase(it->first);
            it = staticInit_.erase(it);
        } else {
            ++it;
        }
    }
}

void Lowerer::finishDesign() {
    for (const auto& call : virtualCalls_) {
        Body body;
        body.isSub = call.owner.kind == sir::Owner::Kind::Subroutine;
        if (body.isSub)
            body.sub = call.owner.asSubroutine();
        else
            body.proc = call.owner.asProcess();
        for (const auto& type : design_.classes) {
            if (call.slot.index() >= type.virtualMethods.size()) continue;
            const auto target = type.virtualMethods[call.slot.index()];
            if (target == sir::kNone) continue;
            // Which of them runs is known only when it runs (8.20).
            callees_.add(body, target, true);
            if (call.reads) readCallees_.add(body, target, true);
        }
    }
    // Multiple calls and inherited virtual slots can name the same body.
    // Keep the first occurrence so that ranges enter the SIR in the same order.
    const auto uniqueTargets = [](auto& calls) {
        for (auto& [caller, targets] : calls) {
            std::set<sir::SubroutineId> seen;
            std::erase_if(targets, [&](auto target) { return !seen.insert(target).second; });
        }
    };
    for (auto* graph : {&callees_, &readCallees_})
        for (auto* calls : {&graph->all, &graph->direct, &graph->handle}) {
            uniqueTargets(calls->bySubroutine);
            uniqueTargets(calls->byProcess);
        }
    using Ranges = std::vector<sir::SlotRange>;
    using Reads = std::vector<ReadRange>;
    const auto readRange = []<class Range>(const Range& r) {
        if constexpr (std::is_same_v<Range, ReadRange>)
            return r;
        else
            return ReadRange{r};
    };
    const auto add = [&](auto& set, const auto& r) {
        for (const auto& w : set)
            if (wakesFor(readRange(w), readRange(r))) return;
        set.push_back(r);
    };
    // What each subroutine writes, with the functions it calls, and what it
    // reads, with the functions it calls outside assertion action blocks,
    // until nothing changes (recursion included). A task's body is no part
    // of its caller's, for what it writes (SIR_SPEC.md 3.4) or reads
    // (SCHEDULER_SPEC.md 6.3), nor is a deferred assertion's action, which
    // runs after the caller (16.4.1). A production of a randsequence is, as
    // the statement's code is where it stands.
    const auto later = [&](sir::SubroutineId c) {
        return (design_.subroutine(c).kind == sir::SubroutineKind::Task &&
                !productionIds_.contains(c)) ||
               actions_.contains(c);
    };
    using Summary = std::map<sir::SubroutineId, Ranges>;
    using ReadSummary = std::map<sir::SubroutineId, Reads>;
    Summary writes = subWrites_;
    ReadSummary reads = subReads_;
    // Only processes consume these summaries. A task body is a separate
    // process, and reads are needed only for inferred sensitivities. The
    // ranges go along `graph`; every call of `reach` counts for what is needed.
    const auto propagate = [&](const Calls& graph, const Calls& reach, auto& ranges,
                               bool forReads) {
        using List = typename std::remove_reference_t<decltype(ranges)>::mapped_type;
        using Range = typename List::value_type;
        std::set<sir::SubroutineId> needed;
        std::vector<sir::SubroutineId> pending;
        const auto enqueue = [&](std::span<const sir::SubroutineId> targets) {
            for (const auto target : targets)
                if ((forReads || !later(target)) && needed.insert(target).second)
                    pending.push_back(target);
        };
        for (const auto& [proc, targets] : reach.byProcess)
            if (!forReads || implicitLocations_.contains(proc)) enqueue(targets);
        while (!pending.empty()) {
            const auto sub = pending.back();
            pending.pop_back();
            if (const auto it = reach.bySubroutine.find(sub); it != reach.bySubroutine.end())
                enqueue(it->second);
        }

        // Each distinct range taking part gets a number, and each list keeps
        // the numbers of its ranges beside them; the propagation copies
        // ranges and makes none, so the numbers are fixed here. At a visit
        // the caller marks the numbers it holds. An offered range already
        // marked is one the caller holds, or one this visit found covered,
        // which the coverage test would reject too, as a range covers itself
        // and the caller's list only grows; it is skipped. Every other range
        // takes the coverage test. So each offer has the outcome and the
        // order it would have without the numbers, and the common case, a
        // range held already, costs one mark (P7 W4).
        using RangeKey = std::tuple<std::size_t, std::uint32_t, std::uint32_t, std::uint32_t,
                                    std::uint32_t, bool, bool>;
        std::map<RangeKey, std::uint32_t> numbers;
        List numbered;
        std::map<sir::SubroutineId, std::vector<std::uint32_t>> numbersOf;
        const auto numbersFor = [&](sir::SubroutineId sub) -> std::vector<std::uint32_t>& {
            auto [it, fresh] = numbersOf.try_emplace(sub);
            if (fresh)
                for (const auto& r : ranges[sub]) {
                    const auto read = readRange(r);
                    const RangeKey key{r.slot.index(), r.firstElem,   r.numElems,    r.lsb,
                                       r.width,        read.twoState, read.triggered};
                    const auto [at, added] =
                        numbers.try_emplace(key, static_cast<std::uint32_t>(numbered.size()));
                    if (added) numbered.push_back(r);
                    it->second.push_back(at->second);
                }
            return it->second;
        };
        struct Edge {
            const std::vector<std::uint32_t>& callee;
            std::size_t consumed = 0;
        };
        struct Caller {
            List& ranges;
            std::vector<std::uint32_t>& numbers;
            std::vector<Edge> edges;
        };
        std::vector<Caller> callers;
        for (const auto& [sub, targets] : graph.bySubroutine) {
            if (!needed.contains(sub)) continue;
            std::vector<Edge> edges;
            for (const auto target : targets)
                if (sub != target && needed.contains(target)) edges.push_back({numbersFor(target)});
            if (!edges.empty()) callers.push_back({ranges[sub], numbersFor(sub), std::move(edges)});
        }
        if (callers.empty()) return;
        std::vector<std::uint64_t> marks(numbered.size(), 0);
        std::uint64_t visit = 0;

        // Reuse one slot index across callers. The original vectors retain
        // their insertion order and the links are used only to test coverage.
        const auto noRange = std::numeric_limits<std::size_t>::max();
        std::vector<std::size_t> heads(design_.slots.size(), noRange);
        std::vector<std::size_t> links;
        // The slot shape stays fixed throughout propagation.
        std::vector<std::uint64_t> elementCounts;
        elementCounts.reserve(design_.slots.size());
        for (const auto& slot : design_.slots)
            elementCounts.push_back(sir::elementCount(slot));
        const auto indexRange = [&](sir::SlotId slot) {
            auto& head = heads[slot.index()];
            links.push_back(std::exchange(head, links.size()));
        };
        const auto addIndexed = [&](List& set, const Range& r) {
            const auto& slot = design_.slot(r.slot);
            const auto elements = elementCounts[r.slot.index()];
            for (auto i = heads[r.slot.index()]; i != noRange; i = links[i])
                if ((readRange(r).twoState || !readRange(set[i]).twoState) &&
                    (readRange(set[i]).triggered || !readRange(r).triggered) &&
                    sir::covers(elements, slot.type.width, set[i], r))
                    return false;
            indexRange(r.slot);
            set.push_back(r);
            return true;
        };
        // Visit edges in the same call order, even across a cycle, and
        // process each appended range once per edge.
        for (bool changed = true; changed;) {
            changed = false;
            for (auto& caller : callers) {
                if (std::ranges::none_of(caller.edges, [](const Edge& edge) {
                        return edge.consumed < edge.callee.size();
                    }))
                    continue;
                links.clear();
                ++visit;
                for (const auto& r : caller.ranges)
                    indexRange(r.slot);
                for (const auto n : caller.numbers)
                    marks[n] = visit;
                for (auto& edge : caller.edges)
                    while (edge.consumed < edge.callee.size()) {
                        const auto n = edge.callee[edge.consumed++];
                        if (marks[n] == visit) continue;
                        marks[n] = visit;
                        if (addIndexed(caller.ranges, numbered[n])) {
                            caller.numbers.push_back(n);
                            changed = true;
                        }
                    }
                for (const auto& r : caller.ranges)
                    heads[r.slot.index()] = noRange;
            }
        }
    };
    propagate(callees_.direct, callees_.all, writes, false);
    propagate(readCallees_.direct, readCallees_.all, reads, true);
    // What only a virtual interface leads to is kept apart: the variable is
    // one of any instance's (SIR_SPEC.md 3.4). It begins where a body names
    // a member through a handle or calls a subroutine through one.
    Summary handleWrites = subHandleWrites_;
    ReadSummary handleReads = subHandleReads_;
    for (const auto& [caller, called] : callees_.handle.bySubroutine)
        for (const sir::SubroutineId c : called)
            if (!later(c))
                for (const sir::SlotRange& r : writes[c])
                    add(handleWrites[caller], r);
    for (const auto& [caller, called] : readCallees_.handle.bySubroutine)
        for (const sir::SubroutineId c : called)
            for (const ReadRange& r : reads[c])
                add(handleReads[caller], r);
    if (!handleWrites.empty()) propagate(callees_.all, callees_.all, handleWrites, false);
    if (!handleReads.empty()) propagate(readCallees_.all, readCallees_.all, handleReads, true);
    // A process writes what the functions it calls write; always_comb and
    // always_latch are sensitive to what they read too (SCHEDULER_SPEC.md
    // 6.3, 6.4). A cont process takes them after its own writes are known as
    // what it drives (finishDrives).
    const auto callWrites = [&](sir::ProcessId p) -> Ranges& {
        return design_.process(p).kind == sir::ProcessKind::Cont ? callWrites_[p]
                                                                 : design_.process(p).writes;
    };
    const auto take = [&](const Calls& calls, Summary& from, const auto& into) {
        for (const auto& [p, called] : calls.byProcess)
            for (const sir::SubroutineId c : called)
                if (!later(c))
                    if (const auto it = from.find(c); it != from.end())
                        for (const sir::SlotRange& r : it->second)
                            add(into(p), r);
    };
    take(callees_.direct, writes, callWrites);
    const auto throughHandle = [&](sir::ProcessId p) -> Ranges& { return handleWrites_[p]; };
    take(callees_.handle, writes, throughHandle);
    take(callees_.all, handleWrites, throughHandle);
    std::map<sir::ProcessId, Reads> combHandleReads;
    const auto takeReads = [&](const Calls& calls, ReadSummary& from, auto& into) {
        for (const auto& [p, called] : calls.byProcess) {
            if (combReads_.count(p) == 0) continue;
            for (const sir::SubroutineId c : called)
                if (const auto it = from.find(c); it != from.end())
                    into[p].insert(into[p].end(), it->second.begin(), it->second.end());
        }
    };
    takeReads(readCallees_.direct, reads, combReads_);
    takeReads(readCallees_.handle, reads, combHandleReads);
    takeReads(readCallees_.all, handleReads, combHandleReads);
    std::map<sir::ProcessId, std::set<sir::SubroutineId>> implicitCallees;
    for (const auto& [id, at] : implicitLocations_) {
        static_cast<void>(at);
        std::vector<sir::SubroutineId> pending = readCallees_.all.byProcess[id];
        auto& called = implicitCallees[id];
        while (!pending.empty()) {
            const auto sub = pending.back();
            pending.pop_back();
            if (!called.insert(sub).second) continue;
            if (const auto nested = readCallees_.all.bySubroutine.find(sub);
                nested != readCallees_.all.bySubroutine.end())
                pending.insert(pending.end(), nested->second.begin(), nested->second.end());
        }
    }
    // A class handle, or a container of them: a reference to class objects,
    // which adds nothing to the implicit sensitivity of always_comb
    // (9.2.2.2.1; UNSPECIFIED_BEHAVIOR D4).
    const auto objectReference = [&](sir::Type type) {
        for (std::size_t depth = 0; depth <= design_.types.size(); ++depth) {
            if (sir::isClass(type)) return true;
            if (!sir::isContainer(type) || type.detail.index() >= design_.types.size())
                return false;
            type = design_.types[type.detail.index()].value;
        }
        return false;
    };
    // The implicit sensitivity: what the block reads, less what it writes
    // (9.2.2.2.1, SCHEDULER_SPEC.md 6.3).
    for (const auto& [p, procReads] : combReads_) {
        sir::Process& proc = design_.process(p);
        const bool comb =
            proc.kind == sir::ProcessKind::Comb || proc.kind == sir::ProcessKind::Latch;
        // Variables declared by this block or a called function, function
        // arguments, and what the block writes are not part of its
        // sensitivity. What it writes through a virtual interface counts
        // only for what is read through one, as a name gives one instance.
        const auto excluded = [&](const sir::SlotRange& r, bool throughHandle) {
            const sir::Slot& s = design_.slot(r.slot);
            const bool privateSubroutine =
                s.subroutine != sir::kNone &&
                (!sir::isContainer(s.type) || implicitCallees[p].contains(s.subroutine));
            bool skip = privateSubroutine || combLocals_[p].contains(r.slot);
            for (const sir::SlotRange& w : proc.writes)
                skip = skip || sir::covers(s, w, r);
            if (throughHandle)
                for (const sir::SlotRange& w : handleWrites_[p])
                    skip = skip || sir::covers(s, w, r);
            return skip;
        };
        // The expression of a part of two states has a change only when what
        // is read changes (7.2.1, 9.4.2).
        const auto subscribe = [&](const Reads& ranges, bool throughHandle) {
            for (const ReadRange& r : ranges) {
                if (comb && objectReference(design_.slot(r.slot).type)) continue;
                bool skip = excluded(r, throughHandle);
                for (const sir::Trigger& t : proc.triggers)
                    skip = skip || wakesFor({t.range, t.twoState, t.triggered}, r);
                if (!skip)
                    proc.triggers.push_back(
                        {.range = r, .twoState = comb && r.twoState, .triggered = r.triggered});
            }
        };
        subscribe(procReads, false);
        subscribe(combHandleReads[p], true);
        // A member read through a virtual interface, in the block or in a
        // function it calls, is an error where it would be part of the
        // sensitivity: components of a virtual interface cannot be in a
        // sensitivity list (25.9).
        if (!comb) continue;
        std::vector<const VirtualRead*> virtualReads;
        for (const VirtualRead& v : combVirtualReads_[p])
            virtualReads.push_back(&v);
        for (const sir::SubroutineId sub : implicitCallees[p])
            for (const VirtualRead& v : subVirtualReads_[sub])
                virtualReads.push_back(&v);
        for (const VirtualRead* v : virtualReads)
            if (std::ranges::any_of(v->slots, [&](sir::SlotId slot) {
                    return !excluded({slot, 0, 0, 0, 0}, true);
                }))
                virtualSensitivityError(
                    *v, proc.kind == sir::ProcessKind::Comb ? "always_comb" : "always_latch",
                    implicitLocations_[p]);
    }
    // The ranges that a process writes only through virtual interfaces join
    // its writes, with a note of which they are.
    for (auto& [p, ranges] : handleWrites_) {
        auto& known = callWrites(p);
        for (const sir::SlotRange& r : ranges) {
            const auto before = known.size();
            add(known, r);
            if (known.size() != before) design_.process(p).through.push_back(r);
        }
    }
    // Replace eligible handle-word triggers with typed whole-value bindings.
    // Other implicit heap forms retain their positioned diagnostic.
    for (const auto& [id, at] : implicitLocations_) {
        auto& process = design_.process(id);
        const auto& called = implicitCallees[id];
        const bool wildcard = process.kind == sir::ProcessKind::CombAt;
        const bool comb =
            process.kind == sir::ProcessKind::Comb || process.kind == sir::ProcessKind::Latch;
        bool heapRead = false;
        const bool refContainerCall = std::ranges::any_of(called, [&](const auto sub) {
            return std::ranges::any_of(design_.subroutine(sub).params, [](const auto& param) {
                return sir::isContainer(param.type) &&
                       (param.dir == sir::Direction::Ref || param.dir == sir::Direction::ConstRef);
            });
        });
        std::erase_if(process.triggers, [&](const auto& trigger) {
            if (trigger.watch != sir::kNone) return false;
            const auto& slot = design_.slot(trigger.range.slot);
            if (!sir::isContainer(slot.type)) return false;
            if (comb && called.contains(slot.subroutine)) return true;
            bool selected = containerSelections_[{false, id.index()}].contains(trigger.range.slot);
            if (comb)
                for (const auto sub : called)
                    selected = selected || containerSelections_[{true, sub.index()}].contains(
                                               trigger.range.slot);
            const auto element = design_.types[slot.type.detail.index()].value;
            if (!slot.dims.empty() || !sir::isIntegral(element) || refContainerCall ||
                (!wildcard && selected)) {
                heapRead = true;
                return true;
            }
            if (std::ranges::none_of(process.implicitContainers, [&](const auto& binding) {
                    return binding.slot == trigger.range.slot;
                }))
                process.implicitContainers.push_back({trigger.range.slot, slot.type.detail});
            return true;
        });
        // @* excludes ordinary function-body container reads (6.3).
        if (!wildcard && !comb) {
            for (const auto sub : called)
                for (auto* summary : {&reads, &handleReads})
                    for (const auto& read : (*summary)[sub]) {
                        const auto& slot = design_.slot(read.slot);
                        if (sir::isContainer(slot.type) && !called.contains(slot.subroutine))
                            heapRead = true;
                    }
        }
        if (heapRead) report(at, "implicit sensitivity to dynamic container values");
        // A function that reads `triggered` of an event that it is given.
        if (std::ranges::any_of(called,
                                [&](const auto sub) { return triggeredReaders_.contains(sub); }))
            report(at, "implicit sensitivity to named-event triggered values");
    }
    refuseOptionWaits(implicitCallees);
}

void Lowerer::finishDrives() {
    // What a cont process drives is what its own instructions write, once
    // resolveNets has moved them to the driver slots; what the functions it
    // calls write are procedural writes (6.5, SIR_SPEC.md 3.4).
    for (std::uint32_t i = 0; i < design_.processes.size(); ++i) {
        const sir::ProcessId p{i};
        sir::Process& proc = design_.process(p);
        if (proc.kind != sir::ProcessKind::Cont) continue;
        proc.drives = proc.writes;
        const auto it = callWrites_.find(p);
        if (it == callWrites_.end()) continue;
        for (const sir::SlotRange& r : it->second)
            if (std::ranges::none_of(proc.writes, [&](const sir::SlotRange& w) {
                    return sir::covers(design_.slot(r.slot), w, r);
                }))
                proc.writes.push_back(r);
        // What the process drives itself is no possible write.
        std::erase_if(proc.through, [&](const sir::SlotRange& r) {
            return std::ranges::any_of(proc.drives, [&](const sir::SlotRange& w) {
                return sir::covers(design_.slot(r.slot), w, r);
            });
        });
    }
}

std::map<sir::SlotId, Lowerer::NetWrites> Lowerer::netDrivers() const {
    // A continuous assignment, a net declaration assignment or a port. Two
    // drivers of a uwire never get here: slang's analysis rejects them
    // (6.6.2).
    std::map<sir::SlotId, NetWrites> drivers;
    for (std::uint32_t i = 0; i < design_.processes.size(); ++i) {
        const sir::ProcessId p{i};
        if (design_.process(p).kind != sir::ProcessKind::Cont) continue;
        for (const sir::SlotRange& w : design_.process(p).writes)
            if (const auto kind = design_.slot(w.slot).kind;
                kind != sir::SlotKind::Var && kind != sir::SlotKind::Nettype)
                drivers[w.slot].push_back({p, w});
    }
    return drivers;
}

bool Lowerer::resolvedNet(sir::SlotId net, const NetWrites& writes) const {
    // Where drivers write separate bits, each bit has the value of its one
    // driver either way.
    const sir::SlotKind kind = design_.slot(net).kind;
    if (kind == sir::SlotKind::Tri0 || kind == sir::SlotKind::Tri1 ||
        kind == sir::SlotKind::Supply0 || kind == sir::SlotKind::Supply1)
        return true;
    for (std::size_t i = 0; i < writes.size(); ++i)
        for (std::size_t j = i + 1; j < writes.size(); ++j)
            if (writes[i].first != writes[j].first &&
                sir::overlaps(design_.slot(net), writes[i].second, writes[j].second))
                return true;
    return false;
}

sir::SlotId Lowerer::gateSideSlot(sir::ProcessId process, sir::SlotId driver, std::string name) {
    // A three-state gate's sides go to a side slot of twice the width
    // (SIR_SPEC.md 3.5), which starts with no side driven.
    const auto side = sides_.find(process);
    if (side == sides_.end()) return sir::SlotId{sir::kNone};
    sir::Process& p = design_.process(process);
    sir::Slot ss;
    ss.name = std::move(name);
    ss.type = sir::u2(2 * design_.slot(driver).type.width);
    ss.instance = design_.slot(driver).instance;
    const auto sid = static_cast<sir::SlotId>(design_.slots.size());
    design_.slots.push_back(std::move(ss));
    auto fields = side->second;
    std::optional<sir::Instr> delayed;
    // Inputs can end in a non-entry block after short-circuit calls.
    for (std::size_t blockIndex = 0; blockIndex < p.blocks.size() && !delayed; ++blockIndex) {
        auto& candidates = p.blocks[blockIndex].instrs;
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            const auto& in = candidates[i];
            if (in.op != sir::Op::DriveDelay || in.operands[0].asSlot() != driver) continue;
            delayed = std::move(candidates[i]);
            candidates.erase(candidates.begin() + static_cast<std::ptrdiff_t>(i));
            if (blockIndex == fields.block.index() && i < fields.first) --fields.first;
            break;
        }
    }
    auto& instrs = p.blocks[fields.block.index()].instrs;
    if (delayed) {
        std::vector<sir::Instr> complete;
        complete.reserve(instrs.size());
        for (std::size_t i = 0; i < instrs.size(); ++i) {
            auto& in = instrs[i];
            if (i >= fields.first && i < fields.first + fields.count && in.op == sir::Op::Store) {
                in.operands[0].id = sid.index();
                const auto& o = in.operands[0];
                p.writes.push_back({sid, 0, 0, o.lsb, o.width});
                delayed->operands.push_back(o);
                delayed->operands.push_back(in.operands[1]);
            } else {
                complete.push_back(std::move(in));
            }
            // Every field is defined before the single registration.
            if (i + 1 == fields.first + fields.count) complete.push_back(std::move(*delayed));
        }
        instrs = std::move(complete);
    } else {
        for (std::size_t i = fields.first; i < fields.first + fields.count; ++i) {
            if (instrs[i].op != sir::Op::Store) continue;
            auto& o = instrs[i].operands[0];
            o.id = sid.index();
            p.writes.push_back({sid, 0, 0, o.lsb, o.width});
        }
    }
    sides_.erase(side);
    return sid;
}

void Lowerer::resolveNets() {
    for (const auto& [net, writes] : netDrivers()) {
        // Only nets with bits that several drivers write, or with a driver
        // and their own pull or supply, are resolved (VALUE_SEMANTICS.md
        // 5.5).
        const sir::SlotKind kind = design_.slot(net).kind;
        const bool own = kind == sir::SlotKind::Tri0 || kind == sir::SlotKind::Tri1 ||
                         kind == sir::SlotKind::Supply0 || kind == sir::SlotKind::Supply1;
        const bool shared = !own && resolvedNet(net, writes);
        const bool metadata = strengthNets_.contains(net);
        if (!shared && !own && !metadata) continue;
        if (!shared && !own && metadata) newlyResolvedStrengthNets_.insert(net);
        std::vector<sir::ProcessId> ps;
        for (const auto& w : writes)
            if (std::find(ps.begin(), ps.end(), w.first) == ps.end()) ps.push_back(w.first);
        // Drivers that meet through a port between nets resolve on one net
        // with their own strengths (VALUE_SEMANTICS.md 5.3); that needs
        // the nets merged, not done yet.
        const auto through = std::find_if(ps.begin(), ps.end(),
                                          [&](sir::ProcessId p) { return netPorts_.contains(p); });
        if (through != ps.end() && (!metadata || shared || own)) {
            // The drivers of a net with a delay meet on its private net
            // (delayNets); the diagnostic names the net.
            auto name = design_.slot(net).name;
            for (const auto& row : design_.netDelays)
                if (row.undelayed == net) name = design_.slot(row.net).name;
            reportUnsupportedNet(design_.process(*through).loc,
                                 "drivers of the net '" + name + "' that meet through a port");
            continue;
        }
        const sir::SourceLoc where = design_.process(ps.front()).loc;
        if (!design_.slot(net).dims.empty()) {
            resolveArrayNet(net, writes, ps, where);
            continue;
        }
        const auto unknownSide = std::find_if(ps.begin(), ps.end(), [&](sir::ProcessId p) {
            const auto it = sides_.find(p);
            return it != sides_.end() && !it->second.known;
        });
        if (unknownSide != ps.end()) {
            reportUnsupportedNet(design_.process(*unknownSide).loc,
                                 "a three-state gate that drives this part of the net '" +
                                     design_.slot(net).name + "' with other drivers");
            continue;
        }
        const sir::Type type = design_.slot(net).type;
        const sir::InstanceId instance = design_.slot(net).instance;
        design_.slot(net).flags |= sir::kMultiDriver;

        // Each driver writes its own slot, which starts at z (SIR_SPEC.md
        // 3.5): the bits it does not write do not drive.
        std::vector<sir::SlotId> slots;
        std::vector<sir::SlotId> sideSlots;
        for (std::size_t k = 0; k < ps.size(); ++k) {
            sir::Slot d;
            d.name = design_.slot(net).name + ".$driver" + std::to_string(k);
            d.type = type;
            d.kind = sir::SlotKind::Wire;
            d.instance = instance;
            d.driverOf = net;
            const auto it = strengths_.find(ps[k]);
            if (it != strengths_.end()) std::tie(d.strength1, d.strength0) = it->second;
            const auto id = static_cast<sir::SlotId>(design_.slots.size());
            design_.slots.push_back(std::move(d));
            slots.push_back(id);
            sir::Process& p = design_.process(ps[k]);
            for (sir::BasicBlock& bb : p.blocks)
                for (sir::Instr& in : bb.instrs)
                    if (sir::writesSlot(in.op) && !in.operands.empty() &&
                        in.operands[0].kind == sir::Operand::Kind::Slot &&
                        in.operands[0].asSlot() != sir::kNone &&
                        sir::physicalSlot(design_, in.operands[0].asSlot()) == net)
                        in.operands[0].id = id.index();
            for (sir::SlotRange& w : p.writes)
                if (w.slot == net) w.slot = id;
            sideSlots.push_back(
                gateSideSlot(ps[k], id, design_.slot(net).name + ".$side" + std::to_string(k)));
            if (sideSlots.back() != sir::kNone && metadata && !shared && !own)
                addStrengthSideValidity(ps[k], id);
        }

        // The net's value is resolved again whenever a driver changes
        // (VALUE_SEMANTICS.md 5.6).
        sir::Process r;
        r.name = design_.slot(net).name + ".$resolve";
        r.kind = sir::ProcessKind::Cont;
        r.netResolver = true;
        r.instance = instance;
        r.loc = where;
        r.blocks.resize(1);
        std::vector<sir::Operand> ops{sir::Operand::str(std::string(sir::kindName(kind)))};
        for (std::size_t k = 0; k < slots.size(); ++k) {
            const sir::TempId t = sir::TempId{r.numTemps++};
            r.blocks[0].instrs.push_back(
                {sir::Op::Load, type, t, {sir::Operand::slot(slots[k])}, where});
            r.triggers.push_back({sir::SlotRange{slots[k], 0, 0, 0, 0}, sir::Edge::Any});
            ops.push_back(sir::Operand::temp(t));
            ops.push_back(constant(sir::u2(3), design_.slot(slots[k]).strength1).op);
            ops.push_back(constant(sir::u2(3), design_.slot(slots[k]).strength0).op);
            if (sideSlots[k] == sir::kNone) continue;
            const sir::TempId s = sir::TempId{r.numTemps++};
            r.blocks[0].instrs.push_back({sir::Op::Load,
                                          design_.slot(sideSlots[k]).type,
                                          s,
                                          {sir::Operand::slot(sideSlots[k])},
                                          where});
            r.triggers.push_back({sir::SlotRange{sideSlots[k], 0, 0, 0, 0}, sir::Edge::Any});
            ops.push_back(sir::Operand::temp(s));
        }
        const sir::TempId v = sir::TempId{r.numTemps++};
        r.blocks[0].instrs.push_back({sir::Op::Resolve, type, v, std::move(ops), where});
        r.blocks[0].instrs.push_back({sir::Op::Store,
                                      sir::voidType(),
                                      sir::kNone,
                                      {sir::Operand::slot(net), sir::Operand::temp(v)},
                                      where});
        r.blocks[0].instrs.push_back({sir::Op::Ret, sir::voidType(), sir::kNone, {}, where});
        r.writes.push_back({net, 0, 0, 0, 0});
        netResolvers_[net] = sir::ProcessId{static_cast<std::uint32_t>(design_.processes.size())};
        design_.processes.push_back(std::move(r));
    }
    // A three-state gate on a net that does not resolve writes L and H as
    // x alone (SIR_SPEC.md 3.5): its side computation goes.
    for (const auto& [proc, side] : sides_) {
        std::vector<sir::Instr>& instrs = design_.process(proc).blocks[side.block.index()].instrs;
        const auto at = instrs.begin() + static_cast<std::ptrdiff_t>(side.first);
        instrs.erase(at, at + static_cast<std::ptrdiff_t>(side.count));
    }
    sides_.clear();
}

bool Lowerer::hasStaticReturnDefaults(const ast::Symbol& symbol) {
    if (symbol.kind != ast::SymbolKind::Subroutine) return false;
    const auto& sub = symbol.as<ast::SubroutineSymbol>();
    return sub.defaultLifetime == ast::VariableLifetime::Static &&
           hasMemberDefaults(sub.getReturnType());
}

void Lowerer::declarePackages(const ast::RootSymbol& root) {
    // The rows of the packages and compilation units with variables or
    // nets first, in source order: a package where it is declared, a
    // compilation unit at its first static storage, including class data.
    // Static return variables with member defaults also need an initializer.
    // Other subroutine-only scopes get their rows on first use (rowFor), but
    // every package and every compilation unit is an object of VPI (3.12.1,
    // 37.10). The units without storage come last, so that it changes no name.
    const auto holds = [&](const ast::Symbol& m) {
        if (m.kind == ast::SymbolKind::GenericClassDef)
            return hasGenericClassStatics(m.as<ast::GenericClassDefSymbol>());
        if (hasStaticReturnDefaults(m)) return true;
        return m.kind == ast::SymbolKind::Variable || m.kind == ast::SymbolKind::Net ||
               (m.kind == ast::SymbolKind::ClassType && hasClassStatics(m.as<ast::ClassType>()));
    };
    const auto holdsAny = [&](const ast::Scope& sc, const auto& self) -> bool {
        for (const ast::Symbol& m : sc.members())
            if (holds(m) || (m.kind == ast::SymbolKind::AnonymousProgram &&
                             self(m.as<ast::AnonymousProgramSymbol>(), self)))
                return true;
        return false;
    };
    std::vector<const ast::Symbol*> order;
    for (const ast::CompilationUnitSymbol* unit : root.compilationUnits) {
        for (const ast::Symbol& m : unit->members()) {
            if (m.kind == ast::SymbolKind::Package &&
                (foreignEnabled_ || holdsAny(m.as<ast::PackageSymbol>(), holdsAny)))
                order.push_back(&m);
            else if ((holds(m) || (m.kind == ast::SymbolKind::AnonymousProgram &&
                                   holdsAny(m.as<ast::AnonymousProgramSymbol>(), holdsAny))) &&
                     std::find(order.begin(), order.end(), unit) == order.end())
                order.push_back(unit);
        }
    }
    for (const ast::PackageSymbol* pkg : root.getCompilation().getPackages())
        if (std::find(order.begin(), order.end(), pkg) == order.end() && holdsAny(*pkg, holdsAny))
            order.push_back(pkg);
    if (foreignEnabled_)
        for (const ast::CompilationUnitSymbol* unit : root.compilationUnits)
            if (std::find(order.begin(), order.end(), unit) == order.end()) order.push_back(unit);
    for (const ast::Symbol* sym : order)
        rowFor(*sym);
    // Then their slots and static initializers, in the same order.
    for (const ast::Symbol* sym : order) {
        instance_ = scopeRows_.at(sym);
        declareScope(sym->as<ast::Scope>());
    }
    instance_ = sir::InstanceId{0};
}

sir::InstanceId Lowerer::rowFor(const ast::Symbol& scope) {
    if (const auto it = scopeRows_.find(&scope); it != scopeRows_.end()) return it->second;
    const bool unit = scope.kind == ast::SymbolKind::CompilationUnit;
    // Compilation units are per file; the second and later are $unit#2,
    // ... (SIR_SPEC.md 7.1).
    std::string name(scope.name);
    if (unit) name = ++units_ == 1 ? "$unit" : "$unit#" + std::to_string(units_);
    const auto id = static_cast<sir::InstanceId>(design_.instances.size());
    design_.instances.push_back(
        {name, name, sir::kNone, unit ? sir::InstanceKind::Unit : sir::InstanceKind::Package});
    instanceSyms_.push_back(&scope);
    scopeRows_[&scope] = id;
    return id;
}

std::string Lowerer::foreignPath(const ast::Symbol& symbol) {
    if (symbol.kind == ast::SymbolKind::CompilationUnit)
        return design_.instance(rowFor(symbol)).scopeName;
    // Packages and definitions are seen from every unit (3.12.1).
    const bool shared =
        symbol.kind == ast::SymbolKind::Package || instanceOfBody(symbol) != nullptr;
    const auto* scope = shared ? nullptr : packageOf(symbol);
    auto path = symbol.getHierarchicalPath();
    return scope != nullptr && scope->kind == ast::SymbolKind::CompilationUnit
               ? foreignPath(*scope) + "::" + path
               : path;
}
const ast::Symbol* Lowerer::packageOf(const ast::Symbol& s) {
    for (const ast::Scope* sc = s.getParentScope(); sc != nullptr;
         sc = sc->asSymbol().getParentScope()) {
        const ast::Symbol& owner = sc->asSymbol();
        if (instanceOfBody(owner) != nullptr) return nullptr;
        if (owner.kind == ast::SymbolKind::Package ||
            owner.kind == ast::SymbolKind::CompilationUnit)
            return &owner;
    }
    return nullptr;
}

std::optional<sir::InstanceId> Lowerer::rowOf(const ast::Symbol& s) {
    const ast::Symbol* scope = packageOf(s);
    if (scope == nullptr) return std::nullopt;
    return rowFor(*scope);
}

bool Lowerer::reportDpiImport(const ast::Symbol& s) {
    const auto* sub = s.as_if<ast::SubroutineSymbol>();
    if (!sub || !sub->flags.has(ast::MethodFlags::DPIImport)) return false;
    if (sub->flags.has(ast::MethodFlags::DPIContext)) foreignEnabled_ = true;
    if (!dpiSignature(*sub).empty()) return false;
    report(s.location, "DPI-C import '" + std::string(s.name) + "'");
    return true;
}

void Lowerer::preservePortSlots() {
    const auto mark = [&](sir::SlotId id) {
        design_.slot(id).flags |= sir::kObservable;
        design_.slot(sir::physicalSlot(design_, id)).flags |= sir::kObservable;
    };
    for (const auto* sym : instanceSyms_) {
        const auto* cell = sym->as_if<ast::InstanceSymbol>();
        if (!cell) continue;
        for (const auto* ps : connectedPorts(cell->body)) {
            const auto* internal = portSymbol(*ps);
            if (internal == nullptr) continue;
            if (const auto it = slots_.find(internal); it != slots_.end()) mark(it->second);
            if (const auto it = structSlots_.find(internal); it != structSlots_.end()) {
                const auto count = leafCount(internal->as<ast::ValueSymbol>().getType());
                for (std::uint32_t i = 0; i < count; ++i)
                    mark(sir::SlotId{it->second.index() + i});
            }
        }
    }
}

std::vector<TopPort> Lowerer::topPorts(const ast::RootSymbol& root) {
    std::vector<TopPort> ports;
    for (const auto* top : root.topInstances)
        for (const auto* port : top->body.getPortList()) {
            TopPort p;
            p.name = std::string(port->name);
            p.spelling = sourceIdentifier(port->name);
            p.loc = loc(port->location);
            if (const auto* ps = port->as_if<ast::PortSymbol>()) {
                switch (ps->direction) {
                    case ast::ArgumentDirection::In: p.direction = TopPort::Direction::In; break;
                    case ast::ArgumentDirection::Out: p.direction = TopPort::Direction::Out; break;
                    case ast::ArgumentDirection::InOut:
                        p.direction = TopPort::Direction::InOut;
                        break;
                    case ast::ArgumentDirection::Ref: p.direction = TopPort::Direction::Ref; break;
                }
                const auto& type = ps->getType();
                p.integral = type.isIntegral();
                p.width = p.integral ? static_cast<std::uint32_t>(type.getBitWidth()) : 0;
                p.fourState = type.isFourState();
                p.isSigned = type.isSigned();
                p.scalar = type.isScalar();
                if (const auto* internal = wholePortSymbol(*ps); internal != nullptr)
                    if (const auto it = slots_.find(internal); it != slots_.end())
                        p.slot = it->second;
            }
            ports.push_back(std::move(p));
        }
    return ports;
}

sir::InstanceId Lowerer::addInstance(const ast::InstanceSymbolBase& inst,
                                     std::string_view definition, sir::InstanceId parent,
                                     sir::InstanceKind kind) {
    const auto id = static_cast<sir::InstanceId>(design_.instances.size());
    design_.instances.push_back(
        {inst.getHierarchicalPath(), std::string(definition), parent, kind});
    instanceIds_[&inst] = id;
    instanceSyms_.push_back(&inst);
    return id;
}

void Lowerer::declareChecker(const ast::CheckerInstanceSymbol& inst, sir::InstanceId parent) {
    const sir::InstanceId saved = instance_;
    instance_ = addInstance(inst, inst.body.checker.name, parent, sir::InstanceKind::Checker);
    declareScope(inst.body);
    instance_ = saved;
}

void Lowerer::declareInstance(const ast::InstanceSymbol& inst, sir::InstanceId parent) {
    // Every instance comes here: at the top, in a module or a generate
    // block, and as an element of an instance array.
    const auto id = addInstance(inst, inst.getDefinition().name, parent,
                                inst.getDefinition().definitionKind == ast::DefinitionKind::Program
                                    ? sir::InstanceKind::Program
                                    : sir::InstanceKind::Module);
    prescanModulePaths(inst, id);
    mergePorts(inst);  // before the instance's own nets get slots
    const sir::InstanceId saved = instance_;
    instance_ = id;
    // Lowering a declaration can already emit a static initializer or
    // the body it calls. Know its probe indices before either happens.
    if (expressionCoverage_) {
        const auto& path = design_.instances[id.index()].scopeName;
        if (codeScopes_.empty() || codeSites_.contains(parent) ||
            std::ranges::contains(codeScopes_, path)) {
            const auto* savedEval = evalSymbol_;
            evalSymbol_ = &inst;
            collectCode(inst.body, path, codeSites_[id]);
            evalSymbol_ = savedEval;
        }
    }
    declareScope(inst.body);
    instance_ = saved;
}

void Lowerer::collapseDelays(const ast::RootSymbol& root) {
    // An inout port between whole nets of one type collapses them, and the
    // collapsed net takes the delay of the dominating net, the one whose kind
    // Table 23-1 gives (23.3.3.7; SIR_SPEC.md 3.5, "Delay of a collapsed net").
    // The nets meet in the order in which mergePorts merges them.
    struct Find : ast::ASTVisitor<Find, ast::VisitFlags::Symbols> {
        std::vector<const ast::InstanceSymbol*> instances;
        bool delays = false;
        void handle(const ast::NetSymbol& net) { delays = delays || netHasOwnDelay(net); }
        void handle(const ast::InstanceSymbol& instance) {
            instances.push_back(&instance);
            visitDefault(instance);
        }
        void handle(const ast::GenerateBlockSymbol& block) {
            if (!block.isUninstantiated) visitDefault(block);
        }
    } find;
    root.visit(find);
    if (!find.delays) return;
    struct Net {
        sir::SlotKind kind;
        const ast::NetSymbol* delay = nullptr;
    };
    std::vector<Net> nets;
    std::map<const ast::NetSymbol*, std::size_t> netOf;
    for (const auto* child : find.instances)
        for (const auto* conn : child->getPortConnections()) {
            const auto* port = conn->port.as_if<ast::PortSymbol>();
            const auto* ext = conn->getExpression();
            const auto* internal = port != nullptr ? wholePortSymbol(*port) : nullptr;
            if (internal == nullptr || port->direction != ast::ArgumentDirection::InOut ||
                ext == nullptr)
                continue;
            const auto* inner = internal->as_if<ast::NetSymbol>();
            const auto& actual = *outputPlace(ext);
            if (inner == nullptr || (actual.kind != ast::ExpressionKind::NamedValue &&
                                     actual.kind != ast::ExpressionKind::HierarchicalValue))
                continue;
            const auto* named = namedSymbol(actual);
            const auto* outer = named != nullptr ? named->as_if<ast::NetSymbol>() : nullptr;
            // The delay of a net declaration assignment is its assignment's.
            if (outer == nullptr || (inner->getDelay() != nullptr && !netHasOwnDelay(*inner)) ||
                !sameIntegralType(inner->getType(), outer->getType()))
                continue;
            const auto innerKind = netKindOf(*inner);
            const auto outerKind = netKindOf(*outer);
            if (!innerKind || !outerKind || netOf.contains(inner)) continue;
            const auto [at, first] = netOf.try_emplace(outer, nets.size());
            if (first) nets.push_back({*outerKind, netHasOwnDelay(*outer) ? outer : nullptr});
            auto& net = nets[at->second];
            const auto merged = mergeNetKinds(*innerKind, net.kind);
            if (merged != net.kind) net = {merged, netHasOwnDelay(*inner) ? inner : nullptr};
            netOf.emplace(inner, at->second);
        }
    for (const auto& [symbol, net] : netOf)
        collapsedDelays_.emplace(symbol, nets[net].delay);
}

const ast::NetSymbol* Lowerer::delayOf(const ast::NetSymbol& net) const {
    if (const auto known = collapsedDelays_.find(&net); known != collapsedDelays_.end())
        return known->second;
    return netHasOwnDelay(net) ? &net : nullptr;
}

void Lowerer::joinReference(const ast::PortSymbol& port, const ast::ValueSymbol& inner,
                            const ast::Expression& outer) {
    const auto sl = outer.sourceRange.start();
    if (portPart(port) != nullptr) unsupported(port.location, "ref port of a part of a variable");
    const auto* named = namedSymbol(outer);
    const auto* part = named == nullptr ? &outer : refPart(outer);
    if (part != nullptr) {
        for (const auto* at = part;;) {
            if (const auto* further = refPart(*at)) at = further;
            if (const auto* select = at->as_if<ast::ElementSelectExpression>()) {
                if (!constInt(select->selector()))
                    unsupported(sl, "ref port of an element that is chosen while the design runs");
                at = &select->value();
            } else if (const auto* member = at->as_if<ast::MemberAccessExpression>()) {
                at = &member->value();
            } else {
                break;
            }
        }
        // A member with a slot of its own shares it like a whole variable.
        if (isUnpackedMember(*part) && inner.getType().isSingular())
            if (const auto place = placeOf(*part, sl);
                place.kind == Place::Kind::Slot && place.home == Place::Home::Slot) {
                design_.names.push_back({inner.getHierarchicalPath(), place.slot});
                slots_.emplace(&inner, place.slot);
            }
        return;
    }
    const auto& variable = named->as<ast::ValueSymbol>();
    const auto path = inner.getHierarchicalPath();
    // Equivalent arrays may have other bounds (6.22.2), and an index counts
    // in those of its slot.
    std::vector<sir::ArrayDim> dims, own;
    arrayElement(variable.getType(), dims);
    arrayElement(inner.getType(), own);
    if (!std::ranges::equal(dims, own, [](sir::ArrayDim a, sir::ArrayDim b) {
            return a.left == b.left && a.right == b.right;
        }))
        unsupported(sl, "ref port of an array whose bounds are not those of its variable");
    if (inLeaves(inner.getType())) {
        const auto first = structSlots(variable, sl);
        std::vector<Leaf> leaves;
        structLeaves(inner.getType(), "", leaves);
        for (std::uint32_t k = 0; k < leaves.size(); ++k)
            design_.names.push_back({path + leaves[k].path, sir::SlotId{first.index() + k}});
        structSlots_.emplace(&inner, first);
        return;
    }
    const auto slot = slotOf(variable, sl);
    design_.names.push_back({path, slot});
    slots_.emplace(&inner, slot);
}

void Lowerer::mergePorts(const ast::InstanceSymbol& child) {
    // A port between whole nets of the same type is one net: the child's
    // net shares the parent's slot, whatever the direction (SIR_SPEC.md
    // 3.5, 23.3.3.7).
    // P6 M6 step 4 and P6 M8 step 2 (32.4.4; the SDF proposal's section 8,
    // the M8 proposal's section 4): in a design that calls $sdf_annotate, or
    // whose VPI applications write delays (--vpi-delays), the wire or tri net
    // of an input port, not an array, stays a net of its own, a load point,
    // when its connection is a whole net or a select of one, not a uwire; so
    // does an inout port's, when its connection is a whole net of its type
    // (32.4.4: input and inout ports are loads). A driver inside joins it to
    // the net outside again (connectPartialNetPorts, makeLoadPoints).
    const auto loadPoint = [&](const ast::PortSymbol& port, sir::SlotKind inner, sir::SlotId root,
                               bool arrays) {
        return (sdfAnnotate_ || vpiDelays_) &&
               (port.direction == ast::ArgumentDirection::In ||
                port.direction == ast::ArgumentDirection::InOut) &&
               !arrays && (inner == sir::SlotKind::Wire || inner == sir::SlotKind::Tri) &&
               design_.slot(root).kind != sir::SlotKind::Uwire;
    };
    for (const ast::PortConnection* conn : child.getPortConnections()) {
        if (conn->port.kind != ast::SymbolKind::Port) continue;
        const auto& ps = conn->port.as<ast::PortSymbol>();
        const ast::Expression* ext = conn->getExpression();
        const auto* internal = portSymbol(ps);
        if ((internal != nullptr && isInterconnect(*internal)) ||
            (ext != nullptr && namesInterconnect(*outputPlace(ext)))) {
            mergedPorts_.insert(conn);  // resolveInterconnects
            continue;
        }
        if (ps.direction == ast::ArgumentDirection::Ref) {
            mergedPorts_.insert(conn);  // no value goes through it
            if (ext == nullptr || internal == nullptr) continue;
            try {
                joinReference(ps, internal->as<ast::ValueSymbol>(), *ext);
            } catch (const Unsupported&) {
                continue;  // already reported
            }
            continue;
        }
        // A port of a part of a net stays a port of its own (lowerPorts).
        if (ext == nullptr || internal == nullptr || internal->kind != ast::SymbolKind::Net ||
            portPart(ps) != nullptr)
            continue;
        const auto& inner = internal->as<ast::NetSymbol>();
        const ast::Expression* outer = outputPlace(ext);
        if (isNettypeNet(inner)) {
            // Nets of matching nettypes are one net (23.3.3); lowerPorts
            // joins what is not two whole nets.
            const auto* named = namedSymbol(*outer);
            if (named == nullptr || !isNettypeNet(*named)) continue;
            try {
                if (shareNettype(inner, named->as<ast::NetSymbol>(), outer->sourceRange.start()))
                    mergedPorts_.insert(conn);
            } catch (const Unsupported&) {
                continue;  // already reported
            }
            continue;
        }
        if (outer->kind == ast::ExpressionKind::ElementSelect ||
            outer->kind == ast::ExpressionKind::RangeSelect) {
            // A select stays a port of its own (lowerPorts); its bits pair
            // with the port's in connectPartialNetPorts, which gives them to
            // makeLoadPoints, or joins them, or keeps the port's
            // continuous assignment when the select is not constant.
            const ast::Expression& base = outer->kind == ast::ExpressionKind::ElementSelect
                                              ? outer->as<ast::ElementSelectExpression>().value()
                                              : outer->as<ast::RangeSelectExpression>().value();
            const ast::Symbol* bs = base.kind == ast::ExpressionKind::NamedValue ||
                                            base.kind == ast::ExpressionKind::HierarchicalValue
                                        ? namedSymbol(base)
                                        : nullptr;
            const std::optional<sir::SlotKind> innerKind = netKindOf(inner);
            if (bs == nullptr || bs->kind != ast::SymbolKind::Net || !innerKind ||
                recordElement(bs->as<ast::NetSymbol>().getType()).has_value() ||
                inner.getDelay() != nullptr || delayOf(bs->as<ast::NetSymbol>()) != nullptr)
                continue;
            try {
                std::vector<sir::ArrayDim> dims;
                arrayElement(inner.getType(), dims);
                const sir::SlotId s = slotOf(bs->as<ast::ValueSymbol>(), base.sourceRange.start());
                if (ps.direction == ast::ArgumentDirection::In &&
                    loadPoint(ps, *innerKind, sir::physicalSlot(design_, s),
                              !dims.empty() || !design_.slot(s).dims.empty()))
                    loadPorts_.insert(conn);
            } catch (const Unsupported&) {
                continue;  // already reported
            }
            continue;
        }
        if (outer->kind != ast::ExpressionKind::NamedValue &&
            outer->kind != ast::ExpressionKind::HierarchicalValue)
            continue;
        const ast::Symbol* os = namedSymbol(*outer);
        if (os == nullptr || os->kind != ast::SymbolKind::Net) continue;
        // A net with a delay stays a net of its own at an input or output
        // port, a continuous assignment to it or from it (23.3.3, 28.16,
        // O13). An inout port collapses the two nets, whose delay
        // collapseDelays has found.
        const bool delayed = delayOf(os->as<ast::NetSymbol>()) != nullptr || netHasOwnDelay(inner);
        if (delayed && ps.direction != ast::ArgumentDirection::InOut) continue;
        const std::optional<sir::SlotKind> innerKind = netKindOf(inner);
        // The delay of a net declaration assignment is its assignment's.
        if (!innerKind || (inner.getDelay() != nullptr && !netHasOwnDelay(inner)) ||
            slots_.contains(&inner))
            continue;
        const slang::SourceLocation sl = outer->sourceRange.start();
        // The merged net takes the kind that dominates (table 23-1), of
        // which slang gives the warnings (-Wnet-inconsistent).
        const NetKind own{*innerKind, *innerKind == sir::SlotKind::Trireg ? triregCharge(inner)
                                                                          : std::uint8_t{0}};
        const auto merge = [&](sir::SlotId root) {
            auto& slot = design_.slot(root);
            const auto merged = mergeKinds(own, {slot.kind, slot.charge});
            slot.kind = merged.kind;
            slot.charge = merged.charge;
            if (merged.kind == sir::SlotKind::Trireg) strengthNets_.try_emplace(root, loc(sl));
            mergedSlots_.insert(root);
            meetKind(root, own);
        };
        const bool separate = separatePorts_.contains(conn);
        const bool gives = ps.direction == ast::ArgumentDirection::Out;
        try {
            if (recordElement(inner.getType()).has_value()) {
                // Each member of a structure is merged with its own.
                if (structSlots_.contains(&inner) ||
                    !inner.getType().isMatching(os->as<ast::NetSymbol>().getType()))
                    continue;
                const sir::SlotId first = structSlots(os->as<ast::ValueSymbol>(), sl);
                std::vector<Leaf> leaves;
                structLeaves(inner.getType(), "", leaves);
                if (separate) {
                    const auto inside = structSlots(inner, sl);
                    for (std::uint32_t k = 0; k < leaves.size(); ++k) {
                        const sir::SlotId member{inside.index() + k};
                        design_.slot(member).instance = instanceIds_.at(&child);
                        keepKind(sir::physicalSlot(design_, sir::SlotId{first.index() + k}), member,
                                 gives, loc(sl));
                    }
                    continue;
                }
                const auto path = inner.getHierarchicalPath();
                for (std::uint32_t k = 0; k < leaves.size(); ++k) {
                    const sir::SlotId member{first.index() + k};
                    merge(sir::physicalSlot(design_, member));
                    design_.names.push_back({path + leaves[k].path, member});
                }
                structSlots_.emplace(&inner, first);
                mergedPorts_.insert(conn);
                continue;
            }
            const sir::SlotId s = slotOf(os->as<ast::ValueSymbol>(), sl);
            const sir::SlotId root = sir::physicalSlot(design_, s);
            std::vector<sir::ArrayDim> dims;
            const ast::Type& leaf = arrayElement(inner.getType(), dims);
            const auto& actual = design_.slot(s);
            if (actual.type != typeOf(leaf, sl) || actual.dims.size() != dims.size()) continue;
            bool sameBounds = true;
            bool sameShape = true;
            for (std::size_t k = 0; k < dims.size(); ++k) {
                const auto& a = actual.dims[k];
                const auto& b = dims[k];
                sameBounds = sameBounds && a.left == b.left && a.right == b.right;
                const auto extent = [](sir::ArrayDim d) {
                    return static_cast<std::uint64_t>(std::max(d.left, d.right)) -
                           static_cast<std::uint64_t>(std::min(d.left, d.right));
                };
                sameShape = sameShape && extent(a) == extent(b);
            }
            if (!sameShape) continue;
            // Arrays with a delay stay joined (O16).
            if (delayed && (!dims.empty() || !actual.dims.empty())) continue;
            if (!delayed && !unloadedPorts_.contains(conn) &&
                loadPoint(ps, *innerKind, root, !dims.empty() || !actual.dims.empty())) {
                loadPorts_.insert(conn);
                continue;
            }
            if (separate) {
                const auto inside = slotOf(inner, sl);
                design_.slot(inside).instance = instanceIds_.at(&child);
                keepKind(root, inside, gives, loc(sl));
                continue;
            }
            merge(root);
            sir::SlotId view = s;
            if (!sameBounds) {
                view = newSlot(inner, {"", &inner.getType()}, sl);
                design_.slot(view).viewOf = root;
                design_.slot(view).instance = instanceIds_.at(&child);
            } else {
                design_.names.push_back({inner.getHierarchicalPath(), s});
            }
            slots_.emplace(&inner, view);
            mergedPorts_.insert(conn);
        } catch (const Unsupported&) {
            continue;  // already reported
        }
    }
    // A port that connects a net to a net, a whole one or a select of one,
    // with a uwire on either side, gets a warning when the two are not
    // merged into one net (23.3.3.6; SIR_SPEC.md 3.5).
    for (const ast::PortConnection* conn : child.getPortConnections()) {
        if (conn->port.kind != ast::SymbolKind::Port || mergedPorts_.contains(conn)) continue;
        const auto& ps = conn->port.as<ast::PortSymbol>();
        const ast::Expression* ext = conn->getExpression();
        const auto* internal = portSymbol(ps);
        if (ext == nullptr || internal == nullptr || internal->kind != ast::SymbolKind::Net)
            continue;
        const ast::Expression* outer = outputPlace(ext);
        while (outer->kind == ast::ExpressionKind::Conversion)
            outer = &outer->as<ast::ConversionExpression>().operand();
        if (outer->kind == ast::ExpressionKind::ElementSelect)
            outer = &outer->as<ast::ElementSelectExpression>().value();
        else if (outer->kind == ast::ExpressionKind::RangeSelect)
            outer = &outer->as<ast::RangeSelectExpression>().value();
        const ast::Symbol* os = outer->kind == ast::ExpressionKind::NamedValue ||
                                        outer->kind == ast::ExpressionKind::HierarchicalValue
                                    ? namedSymbol(*outer)
                                    : nullptr;
        if (os == nullptr || os->kind != ast::SymbolKind::Net) continue;
        const auto uwire = [](const ast::Symbol& net) {
            return net.as<ast::NetSymbol>().netType.netKind == ast::NetType::UWire;
        };
        if (uwire(*internal) || uwire(*os))
            warning(ext->sourceRange.start(),
                    "the nets of port '" + std::string(ps.name) +
                        "' are not merged into one net, and one is a uwire (IEEE 1800-2023 "
                        "23.3.3.6) [kirima-uwire-not-merged]");
    }
}

namespace {
/// The nets an alias member names: whole, selected, or among the parts of
/// a concatenation or of a pattern of lvalues (netLvalueParts).
void aliasMemberNets(const ast::Expression& e, std::vector<const ast::NetSymbol*>& nets) {
    if (const auto parts = netLvalueParts(e); !parts.empty()) {
        for (const ast::Expression* part : parts)
            aliasMemberNets(*part, nets);
        return;
    }
    switch (e.kind) {
        case ast::ExpressionKind::ElementSelect:
            aliasMemberNets(e.as<ast::ElementSelectExpression>().value(), nets);
            return;
        case ast::ExpressionKind::RangeSelect:
            aliasMemberNets(e.as<ast::RangeSelectExpression>().value(), nets);
            return;
        case ast::ExpressionKind::Conversion:
            aliasMemberNets(e.as<ast::ConversionExpression>().operand(), nets);
            return;
        default:
            if (const ast::Symbol* s = e.getSymbolReference();
                s != nullptr && s->kind == ast::SymbolKind::Net)
                nets.push_back(&s->as<ast::NetSymbol>());
    }
}
}  // namespace

void Lowerer::aliasNets(const ast::NetAliasSymbol& alias) {
    // The members of an alias are the same physical bits (10.11). Whole
    // nets of one type, kind and charge share the first one's slot, like
    // nets merged through a port (SIR_SPEC.md 3.5). Other members, parts,
    // concatenations and patterns of nets (netLvalueParts, A.8.5), arrays
    // of nets and nets that are already apart, are
    // joined bit by bit by identity edges, which
    // Lowerer::connectPartialNetPorts adds as it adds those of inout ports
    // (P6 M5, proposal section 6). slang rejects members of different net
    // types or sizes and a bit aliased to itself or twice.
    const slang::SourceLocation sl = alias.location;
    const std::span<const ast::Expression* const> refs = alias.getNetReferences();
    std::vector<const ast::NetSymbol*> named;
    if (std::ranges::any_of(refs, [](const auto* e) { return namesInterconnect(*e); }))
        return;  // resolveInterconnects
    try {
        if (aliasNettypes(alias)) return;
        std::vector<const ast::NetSymbol*> nets;
        std::optional<sir::SlotId> shared;
        bool whole = true;
        for (const ast::Expression* e : refs) {
            // A net with a delay keeps its own slot: its readers
            // see its delayed value, and the other members do not (O16).
            const ast::Symbol* s = namedSymbol(*e);
            if (s == nullptr || s->kind != ast::SymbolKind::Net ||
                isAggregate(s->as<ast::NetSymbol>().getType()) ||
                delayOf(s->as<ast::NetSymbol>()) != nullptr) {
                whole = false;
                break;
            }
            const auto& n = s->as<ast::NetSymbol>();
            if (const auto it = slots_.find(&n); it != slots_.end()) {
                if (shared && *shared != it->second) whole = false;
                shared = it->second;
            }
            nets.push_back(&n);
        }
        if (whole && !nets.empty()) {
            const sir::SlotId s = shared ? *shared : slotOf(*nets.front(), sl);
            const auto& slot = design_.slot(s);
            for (const ast::NetSymbol* n : nets)
                if (!slots_.contains(n) &&
                    (typeOf(n->getType(), sl) != slot.type || netKindOf(*n) != slot.kind ||
                     (slot.kind == sir::SlotKind::Trireg && triregCharge(*n) != slot.charge)))
                    whole = false;
            if (whole) {
                for (const ast::NetSymbol* n : nets) {
                    if (slots_.contains(n)) continue;
                    slots_.emplace(n, s);
                    design_.names.push_back({n->getHierarchicalPath(), s});
                }
                return;
            }
        }
        // Arrays of nets are joined element by element when they have one
        // shape (proposal section 6); how the elements of other shapes would
        // overlay is not set.
        const auto shapeOf = [](const ast::Expression& e) {
            std::vector<std::uint64_t> shape;
            const ast::Type* type = &e.type->getCanonicalType();
            while (type->isUnpackedArray()) {
                shape.push_back(type->getFixedRange().width());
                type = &type->getArrayElementType()->getCanonicalType();
            }
            if (!shape.empty()) shape.push_back(type->getBitstreamWidth());
            return shape;
        };
        const auto shape = shapeOf(*refs.front());
        if (std::ranges::any_of(refs, [&](const auto* e) {
                const auto other = shapeOf(*e);
                return (!shape.empty() || !other.empty()) && other != shape;
            })) {
            report(sl, "an alias of arrays of nets of different shapes");
            return;
        }
        std::vector<std::vector<sir::SlotRange>> members;
        for (const ast::Expression* e : refs) {
            named.clear();
            aliasMemberNets(*e, named);
            for (const ast::NetSymbol* n : named) {
                if (recordElement(n->getType()).has_value())
                    structSlots(*n, sl);
                else
                    slotOf(*n, sl);
            }
            auto bits = staticNetBits(*e);
            if (!bits) {
                report(sl, "an alias of a member that names no fixed bits of nets");
                return;
            }
            if (std::ranges::any_of(*bits, [&](const auto& at) {
                    return design_.slot(at.slot).kind == sir::SlotKind::Uwire;
                })) {
                report(sl, "an alias of parts of uwire nets");
                return;
            }
            if (!members.empty() && bits->size() != members.front().size())
                throw std::logic_error("slang checks that alias members have one size");
            members.push_back(std::move(*bits));
        }
        for (std::size_t m = 1; m < members.size(); ++m)
            for (std::size_t bit = 0; bit < members[m].size(); ++bit)
                aliasJoins_.push_back({members.front()[bit], members[m][bit], sl});
    } catch (const Unsupported&) {
        return;  // already reported
    }
}

bool Lowerer::hasClassStatics(const ast::ClassType& type) {
    checkStack(type.location);
    if (type.isUninstantiated) return false;
    for (const ast::Symbol& member : type.members()) {
        if (member.getParentScope() != &type) continue;
        if (member.kind == ast::SymbolKind::ClassProperty &&
            member.as<ast::ClassPropertySymbol>().lifetime == ast::VariableLifetime::Static)
            return true;
        if (member.kind == ast::SymbolKind::ClassType &&
            hasClassStatics(member.as<ast::ClassType>()))
            return true;
        if (member.kind == ast::SymbolKind::GenericClassDef &&
            hasGenericClassStatics(member.as<ast::GenericClassDefSymbol>()))
            return true;
    }
    return false;
}

bool Lowerer::hasGenericClassStatics(const ast::GenericClassDefSymbol& type) {
    checkStack(type.location);
    if (std::find(genericClassStatics_.begin(), genericClassStatics_.end(), &type) ==
        genericClassStatics_.end())
        genericClassStatics_.push_back(&type);
    // Snapshot before querying members, which may elaborate more types (slang
    // also returns a copy of the list). Only the Boolean result is used; hash
    // iteration never assigns SIR identities.
    std::vector<const ast::ClassType*> concrete;
    for (const ast::Type* specialization : type.specializations()) {
        const auto& canonical = specialization->getCanonicalType();
        if (canonical.kind == ast::SymbolKind::ClassType)
            concrete.push_back(&canonical.as<ast::ClassType>());
    }
    for (const auto* specialization : concrete)
        if (hasClassStatics(*specialization)) return true;
    return false;
}

void Lowerer::declareSpecializationStatics(const ast::GenericClassDefSymbol& generic) {
    // The specializations slang has made so far (a copy: declaring one can
    // make more), in the order of their names, so that no hash order shows.
    // A printed type can retain a generic parameter alias (for example T)
    // shared by multiple specializations. The hierarchical path expands the
    // actual arguments, as it does in the static slots' names.
    using SpecializationKey = std::pair<std::string, std::string>;
    std::vector<std::pair<SpecializationKey, const ast::ClassType*>> specializations;
    for (const ast::Type* specialization : generic.specializations()) {
        const auto& canonical = specialization->getCanonicalType();
        if (canonical.kind != ast::SymbolKind::ClassType) continue;
        const auto& type = canonical.as<ast::ClassType>();
        if (type.isUninstantiated || declaredClassStatics_.contains(&type)) continue;
        specializations.emplace_back(SpecializationKey{type.toString(), type.getHierarchicalPath()},
                                     &type);
    }
    std::stable_sort(specializations.begin(), specializations.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [name, type] : specializations) {
        if (!declaredClassStatics_.insert(type).second) continue;
        declareScope(*type);
    }
}

void Lowerer::declareLateSpecializationStatics(std::vector<std::size_t>& filled) {
    // Lowering can make specializations that were not there when their
    // generic class was declared: their statics are initialized after the
    // other static variables of that class's scope, until no more appear.
    for (;;) {
        lowerClasses(filled);
        const std::size_t before = declaredClassStatics_.size();
        for (std::size_t i = 0; i < genericClassStatics_.size(); ++i) {
            const auto* generic = genericClassStatics_[i];
            const auto row = genericRows_.find(generic);
            if (row == genericRows_.end()) continue;
            // Into the static-init of the row that declares the class.
            const auto savedInstance = instance_;
            instance_ = row->second;
            try {
                declareSpecializationStatics(*generic);
            } catch (const Unsupported&) {
                instance_ = savedInstance;  // Reported at its place.
                continue;
            }
            instance_ = savedInstance;
        }
        if (declaredClassStatics_.size() == before) break;
    }
}

void Lowerer::declareClassStatics(const ast::ClassType& type) {
    checkStack(type.location);
    if (type.genericClass != nullptr || type.isUninstantiated) return;
    if (!declaredClassStatics_.insert(&type).second) return;
    // Only the declaring class initializes a property. Inherited names keep
    // that same symbol/storage, and instance fields wait for construction.
    declareScope(type);
}

void Lowerer::declareScope(const ast::Scope& scope) {
    // Aliased nets first, so that they share one slot from the start.
    for (const ast::Symbol& member : scope.members())
        if (member.kind == ast::SymbolKind::NetAlias) aliasNets(member.as<ast::NetAliasSymbol>());
    for (const ast::Symbol& member : scope.members()) {
        switch (member.kind) {
            case ast::SymbolKind::ClockingBlock:
                try {
                    declareClocking(member.as<ast::ClockingBlockSymbol>());
                } catch (const Unsupported&) {
                    continue;  // The unsupported declaration was already diagnosed.
                }
                break;
            case ast::SymbolKind::ClassProperty:
                if (member.getParentScope() != &scope ||
                    member.as<ast::ClassPropertySymbol>().lifetime != ast::VariableLifetime::Static)
                    break;
                [[fallthrough]];
            case ast::SymbolKind::Variable:
            case ast::SymbolKind::FormalArgument:  // an output argument of a checker
            case ast::SymbolKind::Net: {
                const auto& v = member.as<ast::ValueSymbol>();
                if (isInterconnect(v)) {
                    interconnectNets_.push_back(
                        &v.as<ast::NetSymbol>());  // It has no storage (6.6.8).
                    break;
                }
                // A net has the defaults of its members alone, and only one
                // of a user-defined nettype has them (6.7.3).
                const bool net = member.kind == ast::SymbolKind::Net;
                const auto initialized = [&](const ast::ValueSymbol& value) {
                    if (net) return isNettypeNet(value) && hasMemberDefaults(value.getType());
                    return declaredInitializer(value) != nullptr ||
                           hasMemberDefaults(value.getType()) || isFreeVariable(value);
                };
                // A ref port that stands for an element or a member has no storage.
                if (refConnection(v) != nullptr && !slots_.contains(&v) &&
                    !structSlots_.contains(&v))
                    break;
                try {
                    if (isFreeVariable(v)) declareFreeVariable(v.as<ast::VariableSymbol>());
                    if (inLeaves(v.getType())) {
                        // One slot per member; the initial value or the
                        // members' defaults (7.2.2) in static-init.
                        const sir::SlotId first = structSlots(v, v.location);
                        if (initialized(v)) lowerStaticInit(v, first, v.location, net);
                        break;
                    }
                    const sir::SlotId s = slotOf(v, v.location);
                    // A net's initializer is a continuous assignment
                    // (10.3.1), lowered with the processes.
                    if (initialized(v)) lowerStaticInit(v, s, v.location, net);
                } catch (const Unsupported&) {
                    continue;  // already reported
                }
                break;
            }
            case ast::SymbolKind::Instance:
                declareInstance(member.as<ast::InstanceSymbol>(), instance_);
                break;
            case ast::SymbolKind::CheckerInstance:
                // One in a procedure is declared at its statement.
                if (const auto& inst = member.as<ast::CheckerInstanceSymbol>();
                    !inst.body.isProcedural)
                    declareChecker(inst, instance_);
                break;
            case ast::SymbolKind::Subroutine:
                // Reserve package/unit initialization before instances (7.1).
                // The body stays lazy; its return defaults fill this process
                // when the subroutine is lowered, before any caller can run.
                if (packageOf(member) != nullptr && hasStaticReturnDefaults(member))
                    ensureStaticInit(member, member.location);
                break;
            case ast::SymbolKind::ClassType:
                declareClassStatics(member.as<ast::ClassType>());
                break;
            case ast::SymbolKind::GenericClassDef: {
                // The specializations known now are initialized at the class's
                // declaration; later ones after the scope's other statics
                // (declareSpecializationStatics; UNSPECIFIED_BEHAVIOR J5).
                const auto& generic = member.as<ast::GenericClassDefSymbol>();
                if (hasGenericClassStatics(generic)) {
                    genericRows_.try_emplace(&generic, instance_);
                    ensureStaticInit(member, member.location);
                    declareSpecializationStatics(generic);
                }
                break;
            }
            case ast::SymbolKind::AnonymousProgram:
                declareScope(member.as<ast::AnonymousProgramSymbol>());
                break;
            case ast::SymbolKind::InstanceArray:
                forEachArrayElement<ast::InstanceSymbol>(
                    member.as<ast::InstanceArraySymbol>(),
                    [&](const ast::InstanceSymbol& i) { declareInstance(i, instance_); });
                forEachArrayElement<ast::CheckerInstanceSymbol>(
                    member.as<ast::InstanceArraySymbol>(),
                    [&](const ast::CheckerInstanceSymbol& i) {
                        if (!i.body.isProcedural) declareChecker(i, instance_);
                    });
                break;
            case ast::SymbolKind::GenerateBlock:
                if (!member.as<ast::GenerateBlockSymbol>().isUninstantiated)
                    declareScope(member.as<ast::GenerateBlockSymbol>());
                break;
            case ast::SymbolKind::GenerateBlockArray:
                for (const ast::GenerateBlockSymbol* g :
                     member.as<ast::GenerateBlockArraySymbol>().entries)
                    if (!g->isUninstantiated) declareScope(*g);
                break;
            default: break;
        }
    }
}

void Lowerer::lowerChecker(const ast::CheckerInstanceSymbol& inst) {
    // slang has put the actuals of the inputs in the place of the formals
    // (17.3, F.4.2). An output is assigned to its actual as if by a continuous
    // assignment, which runs with the statements of the checker (17.7.3).
    const std::string scope = design_.instance(instanceIds_.at(&inst)).scopeName;
    for (const auto& connection : inst.getPortConnections()) {
        const auto* formal = connection.formal.as_if<ast::FormalArgumentSymbol>();
        const auto* actual = std::get_if<const ast::Expression*>(&connection.actual);
        if (formal == nullptr || actual == nullptr || *actual == nullptr) continue;
        if (!slots_.contains(formal) && !structSlots_.contains(formal)) continue;  // reported
        const auto sl = (*actual)->sourceRange.start();
        const std::size_t before = design_.processes.size();
        lowerCont(scope + ".$port." + std::string(formal->name), sl, inst,
                  [&] { storeOutput(*formal, **actual, sl); });
        if (design_.processes.size() > before)
            design_.processes[before].instance = instanceIds_.at(&inst);
    }
    lowerInstance(inst, inst.body);
}

void Lowerer::lowerInstance(const ast::InstanceSymbolBase& inst, const ast::Scope& body) {
    const sir::InstanceId saved = instance_;
    instance_ = instanceIds_.at(&inst);
    // A copy: the first use of a package adds its row to the table while
    // the scope is lowered (rowFor).
    const std::string scope = design_.instance(instance_).scopeName;
    lowerScope(body, scope);
    instance_ = saved;
}

void Lowerer::lowerScope(const ast::Scope& scope, const std::string& prefix) {
    for (const ast::Symbol& member : scope.members()) {
        switch (member.kind) {
            case ast::SymbolKind::LetDecl:
                // A use is the expression slang expands it to (11.12); the
                // declaration itself does nothing.
                break;
            case ast::SymbolKind::ClockingBlock:
                lowerClocking(member.as<ast::ClockingBlockSymbol>());
                break;
            case ast::SymbolKind::CovergroupType:
                try {
                    // A covergroup with arguments lays out its bins at each
                    // construction; its declaration has only its items.
                    const auto& group = member.as<ast::CovergroupType>();
                    (void)(laysOutAtConstruction(group) ? coverageShape(group)
                                                        : coverageLayout(group));
                } catch (const Unsupported&) {
                    continue;  // The unsupported covergroup declaration was already diagnosed.
                }
                break;
            case ast::SymbolKind::ClassType:
                // Static fields are declared and objects need construction;
                // its covergroups have rules that no construction decides.
                for (const auto& group :
                     member.as<ast::ClassType>().membersOfType<ast::CovergroupType>()) {
                    try {
                        checkCoverageDeclaration(group);
                    } catch (const Unsupported&) {
                        continue;  // already reported
                    }
                }
                break;
            case ast::SymbolKind::Variable:         // declareScope made the slot
            case ast::SymbolKind::GenericClassDef:  // specialization storage checked after binding
            case ast::SymbolKind::Parameter:        // constants, used where they are named
            case ast::SymbolKind::TypeParameter:
            case ast::SymbolKind::TypeAlias:
            case ast::SymbolKind::NetType:  // used where a net names it
            case ast::SymbolKind::ForwardingTypedef:
            case ast::SymbolKind::TransparentMember:  // an enum value made visible
            case ast::SymbolKind::Genvar:             // used up by elaboration
            case ast::SymbolKind::ExplicitImport:     // names resolved by slang
            case ast::SymbolKind::WildcardImport:
            case ast::SymbolKind::EmptyMember:
            case ast::SymbolKind::DefParam:          // slang applied the value (23.10)
            case ast::SymbolKind::Specparam:         // a constant, used where it is named (6.20.5)
            case ast::SymbolKind::ElabSystemTask:    // run by elaboration (20.10.1)
            case ast::SymbolKind::NetAlias:          // one slot (aliasNets)
            case ast::SymbolKind::Port:              // connected by the parent (lowerPorts)
            case ast::SymbolKind::InterfacePort:     // names through it reach the interface
            case ast::SymbolKind::Modport:           // a view of the interface's members (25.5)
            case ast::SymbolKind::AnonymousProgram:  // declarations retain their enclosing scope
            case ast::SymbolKind::StatementBlock:    // scopes inside procedures
            case ast::SymbolKind::FormalArgument:    // an output argument of a checker
            case ast::SymbolKind::AssertionPort:     // its input: the actual is in its place
            case ast::SymbolKind::Checker:           // a copy for each instance (17.3)
            case ast::SymbolKind::Sequence:          // expanded where instanced (16.8)
            case ast::SymbolKind::Property:          // expanded where instanced (16.12)
            case ast::SymbolKind::MethodPrototype: continue;  // defined by modules (25.7)
            case ast::SymbolKind::Subroutine:                 // lowered when first called
                reportDpiImport(member);
                continue;
            case ast::SymbolKind::Net: {
                const auto& n = member.as<ast::NetSymbol>();
                const ast::Expression* init = n.getInitializer();
                if (init != nullptr && isAggregate(n.getType()) &&
                    (structSlots_.contains(&n) || slots_.contains(&n))) {
                    lowerCont(
                        processName(prefix, "assign"), n.location, n,
                        [&] {
                            Storage dst;
                            dst.slot =
                                structSlots_.contains(&n) ? structSlots_.at(&n) : slots_.at(&n);
                            Stores stores;
                            SizeCheck sizes(*this, *init, n.location);
                            assignAggregate(dst, n.getType(), *init, stores, n.location);
                            sizes.whenFits(n.location,
                                           [&] { flushStores(stores, false, n.location); });
                        },
                        driveLevels(n.getDriveStrength()), n.getDelay());
                    continue;
                }
                const auto it = slots_.find(&n);
                if (init == nullptr || it == slots_.end()) continue;  // none, or reported
                const sir::SlotId s = it->second;
                // A net declaration assignment is a continuous assignment
                // to the net (10.3.1).
                lowerCont(
                    processName(prefix, "assign"), n.location, n,
                    [&] {
                        // The type first: lowering the value may add slots,
                        // which moves the table.
                        const sir::Type t = design_.slot(s).type;
                        const Val v = coerce(lowerExpr(*init), t, n.location);
                        storePlace(placeOfSlot(s), v, false, n.location);
                    },
                    // The delay of a net declaration assignment is that of
                    // the assignment alone (10.3.3).
                    driveLevels(n.getDriveStrength()), n.getDelay());
                continue;
            }
            case ast::SymbolKind::ContinuousAssign: {
                const auto& ca = member.as<ast::ContinuousAssignSymbol>();
                lowerCont(
                    processName(prefix, "assign"), ca.location, ca,
                    [&] {
                        const ast::Expression& e = ca.getAssignment();
                        if (e.kind != ast::ExpressionKind::Assignment)
                            unsupported(ca.location, "this continuous assignment");
                        lowerAssignment(e.as<ast::AssignmentExpression>());
                    },
                    driveLevels(ca.getDriveStrength()), ca.getDelay());
                continue;
            }
            case ast::SymbolKind::ProceduralBlock:
                // The procedure that instantiates a checker starts its static
                // assertions (lowerProceduralChecker).
                if (const auto& block = member.as<ast::ProceduralBlockSymbol>();
                    !block.isFromAssertion || !inProcedure(scope))
                    lowerProcedure(block, prefix);
                continue;
            case ast::SymbolKind::SpecifyBlock: {
                // Static paths were captured before ports and private
                // functional drivers were rewritten (prepareModulePaths).
                // The delayed signals of the timing checks are driven here.
                lowerDelayedSignals(member.as<ast::SpecifyBlockSymbol>(), prefix);
                continue;
            }
            case ast::SymbolKind::Instance: {
                const auto& child = member.as<ast::InstanceSymbol>();
                lowerPorts(child);
                lowerInstance(child, child.body);
                continue;
            }
            case ast::SymbolKind::CheckerInstance:
                if (const auto& inst = member.as<ast::CheckerInstanceSymbol>();
                    !inst.body.isProcedural)
                    lowerChecker(inst);
                continue;
            case ast::SymbolKind::InstanceArray:
                // Each element is an instance or a gate; slang gives each its
                // slice of the connections (23.3.3.5, 28.3.6).
                forEachArrayElement<ast::InstanceSymbol>(member.as<ast::InstanceArraySymbol>(),
                                                         [&](const ast::InstanceSymbol& i) {
                                                             lowerPorts(i);
                                                             lowerInstance(i, i.body);
                                                         });
                forEachArrayElement<ast::CheckerInstanceSymbol>(
                    member.as<ast::InstanceArraySymbol>(),
                    [&](const ast::CheckerInstanceSymbol& i) {
                        if (!i.body.isProcedural) lowerChecker(i);
                    });
                forEachArrayElement<ast::PrimitiveInstanceSymbol>(
                    member.as<ast::InstanceArraySymbol>(),
                    [&](const ast::PrimitiveInstanceSymbol& g) { lowerPrimitive(g, prefix); });
                continue;
            case ast::SymbolKind::PrimitiveInstance:
                lowerPrimitive(member.as<ast::PrimitiveInstanceSymbol>(), prefix);
                continue;
            case ast::SymbolKind::GenerateBlock: {
                const auto& g = member.as<ast::GenerateBlockSymbol>();
                if (!g.isUninstantiated) lowerScope(g, g.getHierarchicalPath());
                continue;
            }
            case ast::SymbolKind::GenerateBlockArray:
                for (const ast::GenerateBlockSymbol* g :
                     member.as<ast::GenerateBlockArraySymbol>().entries)
                    if (!g->isUninstantiated) lowerScope(*g, g->getHierarchicalPath());
                continue;
            case ast::SymbolKind::MultiPort:
                // slang connects each part of a multi-port, ".p({a, b})", as
                // a port of its own, to its own bits of the connection, so
                // the parent connects them as any other port (lowerPorts).
                continue;
            default:
                report(member.location, kindWords("module member", ast::toString(member.kind)));
        }
    }
}

void Lowerer::lowerPorts(const ast::InstanceSymbol& child) {
    // Each connection is an implicit continuous assignment (4.9.6): an
    // input from the parent's expression to the port's net or variable,
    // an output the other way (SIR_SPEC.md 3.5; folding is P3).
    const std::string scope = design_.instance(instanceIds_.at(&child)).scopeName;
    // slang divides the connection of a multi-port among its parts. That is
    // one continuous assignment (23.3.3), so a call that changes something
    // must not run again for each part that takes bits of its result.
    const bool divided = std::ranges::contains(child.body.getPortList(), ast::SymbolKind::MultiPort,
                                               &ast::Symbol::kind);
    std::map<const ast::CallExpression*, unsigned> calls;
    const auto repeatsCall = [&](const ast::Expression& e) {
        bool repeats = false;
        e.visit(ast::makeVisitor([&](auto& visitor, const ast::CallExpression& call) {
            if (expressionHasSideEffects(call, &effects_) && ++calls[&call] == 2) repeats = true;
            visitor.visitDefault(call);
        }));
        return repeats;
    };
    for (const ast::PortConnection* conn : child.getPortConnections()) {
        const ast::Symbol& port = conn->port;
        // An interface port connects no value; names through it reach the
        // interface instance directly (25.3).
        if (port.kind == ast::SymbolKind::InterfacePort) continue;
        if (port.kind != ast::SymbolKind::Port) {
            report(port.location, "port of kind '" + std::string(ast::toString(port.kind)) + "'");
            continue;
        }
        const auto& ps = port.as<ast::PortSymbol>();
        const ast::Expression* ext = conn->getExpression();
        if (const auto bits = interconnectPorts_.find(conn); bits != interconnectPorts_.end())
            lowerInterconnectPort(child, ps, *ext, bits->second);
        if (mergedPorts_.contains(conn)) continue;  // one net with the parent's (mergePorts)
        if (ext == nullptr) {
            // slang supplies defaults for omitted connections. A null
            // expression also represents an explicit .port(), which must
            // stay unconnected even when the port has a default (23.3.2.2).
            pullUnconnected(child, ps);
            continue;
        }
        if (divided && repeatsCall(*ext)) {
            report(ext->sourceRange.start(),
                   "a call that changes something in the connection of a port made of several "
                   "signals");
            continue;
        }
        try {
            if (joinNettypePort(ps, *ext)) continue;
        } catch (const Unsupported&) {
            continue;  // reported
        }
        // An inout port declared by a port expression, ".p(v[5:2])", joins
        // the bits it names to the connection's (23.2.2.1, 23.3.3), as an
        // inout port of a whole net does. slang gives each part of a
        // multi-port, ".p({a, b[1]})", a connection of its own, with the
        // bits of the connection from the right end.
        const ast::Expression* part = portPart(ps);
        if (ps.direction == ast::ArgumentDirection::InOut && part != nullptr) {
            netPortCandidates_.push_back({sir::ProcessId{sir::kNone}, sir::SlotId{sir::kNone},
                                          nullptr, outputPlace(ext), loc(ext->sourceRange.start()),
                                          &ps, part});
            continue;
        }
        // A port expression that selects a part of a vector, ".q(v[5:2])" or
        // "module m(v[5:2])", connects those bits alone (23.2.2.1). One of the
        // header can also name several signals, ".p({a, b})" (23.2.2.2).
        const bool several = part != nullptr && part->kind == ast::ExpressionKind::Concatenation;
        const ast::Symbol* internal = portSymbol(ps);
        if (!several && (internal == nullptr || !inSlot(*internal))) {
            report(ps.location, "port connected to an expression inside the module");
            continue;
        }
        // With a net of a user-defined nettype on one side alone, a port is a
        // continuous assignment (23.3.3).
        const auto* outerSymbol = outputPlace(ext)->getSymbolReference();
        const bool nettype = (internal != nullptr && isNettypeNet(*internal)) ||
                             (outerSymbol != nullptr && isNettypeNet(*outerSymbol));
        const slang::SourceLocation sl = ext->sourceRange.start();
        // A part of a multi-port has no name of its own.
        const std::string name =
            scope + ".$port." +
            std::string(ps.name.empty() && internal != nullptr ? internal->name : ps.name);
        const auto& connected = *outputPlace(ext);
        const auto converts = [&](const ast::Type& type) {
            return type.isIntegral() && connected.type->isIntegral() &&
                   (!sameIntegralType(type, *connected.type) || hasNetConversion(connected));
        };
        if (part != nullptr) {
            // Between nets it is joined by its bits where that shows, as a
            // port whose connection selects a part is.
            const std::size_t carrier = design_.processes.size();
            lowerPortExpression(child, ps, *part, *ext, name);
            if (!nettype && design_.processes.size() > carrier && namesNet(*part) &&
                namesNet(connected) && !converts(*part->type)) {
                const sir::ProcessId id{static_cast<std::uint32_t>(carrier)};
                netPorts_.insert(id);
                netPortCandidates_.push_back(
                    {id, sir::SlotId{sir::kNone}, nullptr, &connected, loc(sl), nullptr, part});
                netPortCandidates_.back().output = ps.direction == ast::ArgumentDirection::Out;
            }
            continue;
        }
        const auto it = slots_.find(internal);
        if (it == slots_.end()) {
            // A variable of an unpacked structure, or an array of them, has
            // a slot for each member and none of its own: the connection
            // assigns member by member, as the statement does (23.3.3).
            if (structSlots_.contains(internal)) lowerStructPort(child, ps, *ext, name);
            continue;  // otherwise its declaration was reported
        }
        const sir::SlotId s = it->second;
        // Eligible same-type net ports need physical strength identity.
        // Converting ports instead retain the strong directed carrier below
        // (4.9.6, approved MOS/port contract 4).
        const std::size_t before = design_.processes.size();
        const bool betweenNets =
            !nettype && internal->kind == ast::SymbolKind::Net &&
            namesNet(ps.direction != ast::ArgumentDirection::In ? *outputPlace(ext) : *ext);
        switch (ps.direction) {
            case ast::ArgumentDirection::In:
                lowerCont(name, sl, child, [&] {
                    if (!design_.slot(s).dims.empty()) {
                        Storage dst;
                        dst.slot = s;
                        Stores stores;
                        SizeCheck sizes(*this, *ext, sl);
                        assignAggregate(dst, internal->as<ast::ValueSymbol>().getType(), *ext,
                                        stores, sl);
                        sizes.whenFits(sl, [&] { flushStores(stores, false, sl); });
                        return;
                    }
                    const sir::Type t = design_.slot(s).type;  // before lowering adds slots
                    const Val v = coerce(lowerExpr(*ext), t, sl);
                    emitVoid(sir::Op::Store, {sir::Operand::slot(s), v.op}, sl);
                    noteWrite({s, 0, 0, 0, 0});
                });
                break;
            case ast::ArgumentDirection::Out:
                lowerCont(name, sl, child,
                          [&] { storeOutput(internal->as<ast::ValueSymbol>(), *ext, sl); });
                if (internal->kind == ast::SymbolKind::Variable && design_.slot(s).dims.empty() &&
                    design_.processes.size() == before + 1)
                    outputVariablePorts_[s].push_back(
                        sir::ProcessId{static_cast<std::uint32_t>(before)});
                break;
            case ast::ArgumentDirection::InOut:
                // A load point (mergePorts): carried in as an input port's
                // until makeLoadPoints makes it one, or a driver inside joins
                // it as any inout port (connectPartialNetPorts).
                if (loadPorts_.contains(conn)) {
                    lowerCont(name, sl, child, [&] {
                        const sir::Type t = design_.slot(s).type;
                        const Val v = coerce(lowerExpr(*outputPlace(ext)), t, sl);
                        emitVoid(sir::Op::Store, {sir::Operand::slot(s), v.op}, sl);
                        noteWrite({s, 0, 0, 0, 0});
                    });
                    break;
                }
                // Retained static net bits use identity without inventing
                // either direction of value assignment (MOS/port contract 4).
                // A net with a delay is joined by its private net (delayNets).
                if (internal->kind == ast::SymbolKind::Net)
                    netPortCandidates_.push_back({sir::ProcessId{sir::kNone}, s,
                                                  &internal->as<ast::NetSymbol>(), outputPlace(ext),
                                                  loc(sl), &ps});
                else
                    report(ps.location, "inout port");
                break;
            case ast::ArgumentDirection::Ref: report(ps.location, "ref port"); break;
        }
        setProgramOutputOwner(child, ps, before);
        if (betweenNets && !converts(internal->as<ast::ValueSymbol>().getType()) &&
            design_.processes.size() > before) {
            netPorts_.insert(static_cast<sir::ProcessId>(before));
            if (internal->as<ast::NetSymbol>().getDelay() == nullptr) {
                NetPortCandidate candidate{sir::ProcessId{static_cast<std::uint32_t>(before)}, s,
                                           &internal->as<ast::NetSymbol>(), outputPlace(ext),
                                           loc(sl)};
                if (loadPorts_.contains(conn)) {
                    candidate.load = &ps;
                    candidate.instance = instanceIds_.at(&child);
                }
                candidate.output = ps.direction == ast::ArgumentDirection::Out;
                netPortCandidates_.push_back(candidate);
            }
        }
    }
}

// The design drives an input connection, including propagation after an NBA
// before program initials run. A program drives its output in Reactive (4.9.6, 24.3.2).
void Lowerer::setProgramOutputOwner(const ast::InstanceSymbol& child, const ast::PortSymbol& port,
                                    std::size_t first) {
    if (port.direction != ast::ArgumentDirection::Out || first >= design_.processes.size()) return;
    const auto id = instanceIds_.at(&child);
    if (design_.instance(id).kind == sir::InstanceKind::Program)
        design_.processes[first].instance = id;
}

void Lowerer::lowerPortExpression(const ast::InstanceSymbol& child, const ast::PortSymbol& ps,
                                  const ast::Expression& inner, const ast::Expression& ext,
                                  const std::string& name) {
    const slang::SourceLocation sl = ext.sourceRange.start();
    if (inner.kind != ast::ExpressionKind::ElementSelect &&
        inner.kind != ast::ExpressionKind::RangeSelect &&
        inner.kind != ast::ExpressionKind::MemberAccess &&
        inner.kind != ast::ExpressionKind::Concatenation) {
        report(ps.location, "port expression of this form");
        return;
    }
    const std::size_t before = design_.processes.size();
    switch (ps.direction) {
        case ast::ArgumentDirection::In:
            lowerCont(name, sl, child, [&] {
                const Val v = coerce(lowerExpr(ext), typeOf(*inner.type, sl), sl);
                lowerStore(inner, v, false, sl);
            });
            break;
        case ast::ArgumentDirection::Out:
            lowerCont(name, sl, child, [&] {
                const ast::Expression& place = *outputPlace(&ext);
                lowerStore(place, coerce(lowerExpr(inner), typeOf(*place.type, sl), sl), false, sl);
            });
            break;
        case ast::ArgumentDirection::InOut:
            // lowerPorts joins inout port expressions bit by bit.
            throw std::logic_error("an inout port expression is joined by its bits");
        case ast::ArgumentDirection::Ref: report(ps.location, "ref port"); break;
    }
    setProgramOutputOwner(child, ps, before);
}

void Lowerer::storeOutput(const ast::ValueSymbol& inner, const ast::Expression& ext,
                          slang::SourceLocation sl) {
    const ast::Expression& place = *outputPlace(&ext);
    if (structSlots_.contains(&inner)) {
        Storage src;
        src.slot = structSlots(inner, sl);
        storeTarget(place, src, inner.getType(), sl);
        return;
    }
    const sir::SlotId s = slots_.at(&inner);
    if (!design_.slot(s).dims.empty()) {
        Storage src;
        src.slot = s;
        storeTarget(place, src, *place.type, sl);
        return;
    }
    Val v = emit(sir::Op::Load, design_.slot(s).type, {sir::Operand::slot(s)}, sl);
    noteRead({s, 0, 0, 0, 0});
    // A part of a multi-port is one of a concatenation, whose value is
    // unsigned (11.8.1): slang connects it so.
    if (const auto* given = outputValueType(ext);
        given != nullptr && given->isIntegral() && !given->isSigned() && sir::isSigned(v.type))
        v = coerce(v, sir::isFourState(v.type) ? sir::u4(v.type.width) : sir::u2(v.type.width), sl);
    // A module path delays the variable where it leaves through this port,
    // and the delayed value has four states (O12): it starts unknown (specify
    // contract 2). delayVariablePort loads it here.
    if (!sir::isFourState(v.type) && std::ranges::any_of(modulePaths_, [&](const auto& path) {
            return path.row.destination.slot == s;
        }))
        v = emit(sir::Op::To4, sir::otherDomain(v.type), {v.op}, sl);
    lowerStore(place, coerce(v, typeOf(*place.type, sl), sl), false, sl);
}

void Lowerer::lowerStructPort(const ast::InstanceSymbol& child, const ast::PortSymbol& ps,
                              const ast::Expression& ext, const std::string& name) {
    const slang::SourceLocation sl = ext.sourceRange.start();
    const auto& inner = portSymbol(ps)->as<ast::ValueSymbol>();
    const std::size_t before = design_.processes.size();
    switch (ps.direction) {
        case ast::ArgumentDirection::In:
            lowerCont(name, sl, child, [&] {
                Storage dst;
                dst.slot = structSlots(inner, sl);
                Stores stores;
                SizeCheck sizes(*this, ext, sl);
                assignAggregate(dst, inner.getType(), ext, stores, sl);
                sizes.whenFits(sl, [&] { flushStores(stores, false, sl); });
            });
            break;
        case ast::ArgumentDirection::Out:
            lowerCont(name, sl, child, [&] { storeOutput(inner, ext, sl); });
            break;
        case ast::ArgumentDirection::InOut:
            if (inner.kind != ast::SymbolKind::Net || isNettypeNet(inner))
                report(ps.location, "inout port");
            break;
        case ast::ArgumentDirection::Ref: report(ps.location, "ref port"); break;
    }
    setProgramOutputOwner(child, ps, before);
    // Between nets the bits are joined where that shows, as those of a
    // vector are (connectPartialNetPorts).
    if (inner.kind != ast::SymbolKind::Net || isNettypeNet(inner)) return;
    const auto& outer = *outputPlace(&ext);
    const bool inout = ps.direction == ast::ArgumentDirection::InOut;
    const bool carried = design_.processes.size() > before;
    if (!inout && (!carried || !namesNet(outer))) return;
    netPortCandidates_.push_back(
        {carried ? sir::ProcessId{static_cast<std::uint32_t>(before)} : sir::ProcessId{sir::kNone},
         structSlots(inner, sl), &inner.as<ast::NetSymbol>(), &outer, loc(sl),
         inout ? &ps : nullptr});
    netPortCandidates_.back().output = ps.direction == ast::ArgumentDirection::Out;
    if (carried) netPorts_.insert(static_cast<sir::ProcessId>(before));
}

void Lowerer::pullUnconnected(const ast::InstanceSymbol& child, const ast::PortSymbol& ps) {
    // slang records the directive in effect where the definition was
    // declared. Only input ports are pulled, by their declared direction.
    const ast::UnconnectedDrive drive = child.getDefinition().unconnectedDrive;
    if (drive == ast::UnconnectedDrive::None || ps.direction != ast::ArgumentDirection::In) return;
    const ast::Symbol* internal = portSymbol(ps);
    const ast::Expression* part = portPart(ps);
    if (internal == nullptr || !inSlot(*internal) ||
        (part != nullptr && !part->type->isIntegral())) {
        report(ps.location, "port expression left unconnected under `unconnected_drive");
        return;
    }
    if (internal->kind != ast::SymbolKind::Net) {
        // A pull is a driver with a strength, which a variable does not
        // have; 23.3.3.2 gives it the initial value of its type.
        warning(ps.location, "`unconnected_drive does not pull input port '" +
                                 std::string(ps.name) +
                                 "', a variable; it keeps the initial value of its type");
        return;
    }
    const auto it = slots_.find(internal);
    if (it == slots_.end()) return;  // its declaration was reported
    const sir::SlotId s = it->second;
    const sir::Type t = part != nullptr ? typeOf(*part->type, ps.location) : design_.slot(s).type;
    if (!sir::isIntegral(t)) {
        report(ps.location, "unpacked array port left unconnected under `unconnected_drive");
        return;
    }
    // A pullup or pulldown on every bit: 1 or 0 at pull strength (28.10).
    const std::uint64_t word = drive == ast::UnconnectedDrive::Pull1 ? ~std::uint64_t{0} : 0;
    const std::size_t words = sir::integralWords(t.width);
    const std::string scope = design_.instance(instanceIds_.at(&child)).scopeName;
    lowerCont(scope + ".$pull." + std::string(ps.name), ps.location, child,
              [&] {
                  const Val v = constantWords(t, std::vector<std::uint64_t>(words, word),
                                              std::vector<std::uint64_t>(words, 0));
                  if (part != nullptr) {
                      lowerStore(*part, v, false, ps.location);
                      return;
                  }
                  const bool array = !design_.slot(s).dims.empty();
                  const auto count = sir::elementCount(design_.slot(s));
                  for (std::uint32_t e = 0; e < count; ++e) {
                      auto target = sir::Operand::slot(s);
                      if (array) {
                          target.firstElem = e;
                          target.numElems = 1;
                      }
                      emitVoid(sir::Op::Store, {target, v.op}, ps.location);
                  }
                  noteWrite({s, 0, 0, 0, 0});
              },
              {5, 5});
}

std::string Lowerer::primitiveName(const ast::PrimitiveInstanceSymbol& g, const std::string& prefix,
                                   std::string_view kind) {
    if (g.name.empty() && g.arrayPath.empty()) return processName(prefix, std::string(kind));
    // slang names an element of an array of gates or UDPs by the array
    // alone; it gets its indices, as an element of an array of module
    // instances does (28.3.6), so that the names of its slots are its own.
    std::string name = g.getHierarchicalPath();
    slang::SmallVector<slang::ConstantRange> dims;
    g.getArrayDimensions(dims);
    for (std::size_t i = 0; i < g.arrayPath.size() && i < dims.size(); ++i)
        name +=
            "[" + std::to_string(static_cast<std::int32_t>(g.arrayPath[i]) + dims[i].lower()) + "]";
    return name;
}

void Lowerer::lowerPrimitive(const ast::PrimitiveInstanceSymbol& g, const std::string& prefix) {
    // A built-in gate or pull is a cont process that computes its outputs
    // from its inputs whenever one changes (VALUE_SEMANTICS.md 5.8,
    // SIR_SPEC.md 3.5, 7.1).
    const ast::PrimitiveSymbol& prim = g.primitiveType;
    const std::string kind(prim.name);
    gate_ = &g;
    if (!interconnectNets_.empty() &&
        std::ranges::any_of(g.getPortConnections(), [&](const auto* e) {
            const auto& net = *outputPlace(e);
            return namesInterconnect(net) && !interconnectTerminals_.contains({&g, &net});
        }))
        return;  // reported
    if (prim.primitiveKind == ast::PrimitiveSymbol::UserDefined) {
        lowerUdp(g, prefix);
        return;
    }
    static constexpr std::string_view kLogic[] = {"and", "nand", "or", "nor", "xor", "xnor"};
    static constexpr std::string_view kTri[] = {"bufif0", "bufif1", "notif0", "notif1"};
    const bool pull = kind == "pullup" || kind == "pulldown";
    const bool logic = std::find(std::begin(kLogic), std::end(kLogic), kind) != std::end(kLogic);
    const bool tri = std::find(std::begin(kTri), std::end(kTri), kind) != std::end(kTri);
    if (kind == "nmos" || kind == "pmos" || kind == "rnmos" || kind == "rpmos" || kind == "cmos" ||
        kind == "rcmos") {
        lowerMos(g, prefix);
        return;
    }
    if (kind == "tran" || kind == "rtran" || kind == "tranif0" || kind == "tranif1" ||
        kind == "rtranif0" || kind == "rtranif1") {
        lowerPassive(g, prefix);
        return;
    }
    if (!logic && !tri && !pull && kind != "buf" && kind != "not") {
        // Other device families need their own execution contracts.
        report(g.location, "switch '" + kind + "'");
        return;
    }
    const std::span<const ast::Expression* const> conns = g.getPortConnections();
    if (conns.empty()) return;  // slang reported the connections
    const auto ds = g.getDriveStrength();
    std::pair<std::uint8_t, std::uint8_t> strength = driveLevels(ds);
    if (pull) {
        // A pull drives pull strength unless one is given (28.10).
        if (!ds.second) strength.first = 5;
        if (!ds.first) strength.second = 5;
    }
    const std::string name = primitiveName(g, prefix, "gate");
    const slang::SourceLocation sl = g.location;
    const auto table = pull ? std::nullopt : gateTable(g, name, sl);
    const auto first = static_cast<sir::ProcessId>(design_.processes.size());
    std::optional<GateSide> side;
    lowerCont(
        name, sl, g,
        [&] {
            const sir::Type bit = sir::u4(1);
            const auto in = [&](std::size_t i) { return coerce(lowerExpr(*conns[i]), bit, sl); };
            const auto out = [&](std::size_t i, const Val& v) {
                const Place p = placeOf(*outputPlace(conns[i]), sl);
                storePlace(p, coerce(v, p.type, sl), false, sl);
                return p;
            };
            const auto op2 = [&](sir::Op op, const Val& a, const Val& b) {
                return emit(op, a.type, {a.op, b.op}, sl);
            };
            const auto inv = [&](const Val& a) { return emit(sir::Op::Not, a.type, {a.op}, sl); };
            // An input z reads as x (28.4, 28.5): z ^ 0 is x.
            const auto known = [&](const Val& a) { return op2(sir::Op::Xor, a, constant(bit, 0)); };
            if (pull) {
                out(0, constant(bit, kind == "pullup" ? 1 : 0));
                return;
            }
            if (logic) {
                // The bitwise operator over the inputs in order (28.4).
                const sir::Op op = kind == "and" || kind == "nand" ? sir::Op::And
                                   : kind == "or" || kind == "nor" ? sir::Op::Or
                                                                   : sir::Op::Xor;
                Val v = known(in(1));
                for (std::size_t i = 2; i < conns.size(); ++i)
                    v = op2(op, v, in(i));
                if (kind == "nand" || kind == "nor" || kind == "xnor") v = inv(v);
                out(0, v);
                return;
            }
            if (!tri) {
                // buf and not: the last terminal is the input, the others
                // outputs (28.5).
                const Val x = in(conns.size() - 1);
                const Val v = kind == "buf" ? known(x) : inv(x);
                for (std::size_t i = 0; i + 1 < conns.size(); ++i)
                    out(i, v);
                return;
            }
            // bufif0, bufif1, notif0, notif1 (28.6, table 28-5): the data
            // when the control enables, z when it disables, and L or H (x
            // with one side, VALUE_SEMANTICS.md 5.8) when it is x or z.
            const bool if1 = kind.back() == '1';
            const Val data = kind.starts_with("not") ? inv(in(1)) : known(in(1));
            const Val ctrl = in(2);
            const Val on =
                emit(sir::Op::Ceq, sir::u2(1), {ctrl.op, constant(bit, if1 ? 1 : 0).op}, sl);
            const Val off =
                emit(sir::Op::Ceq, sir::u2(1), {ctrl.op, constant(bit, if1 ? 0 : 1).op}, sl);
            const Val v = emit(sir::Op::Select, bit,
                               {on.op, data.op,
                                emit(sir::Op::Select, bit,
                                     {off.op, constant(bit, 0, 1).op, constant(bit, 1, 1).op}, sl)
                                    .op},
                               sl);
            const Place p = out(0, v);
            // The sides it drives, for the net's side slot when the net
            // resolves (SIR_SPEC.md 3.5): no 1 side for L, no 0 side for H.
            // resolveNets keeps these instructions or removes them.
            const bool net = p.kind == Place::Kind::Slot || p.kind == Place::Kind::Bits ||
                             (p.kind == Place::Kind::Element && p.home == Place::Home::Slot);
            if (!net || design_.slot(p.slot).kind == sir::SlotKind::Var) return;
            const std::uint32_t w = design_.slot(p.slot).type.width;
            const bool whole = p.kind != Place::Kind::Bits;
            const bool fixed = whole ? w == 1
                                     : !p.pos && p.width == 1 && p.lsb >= 0 &&
                                           p.lsb < static_cast<std::int64_t>(w);
            if (!fixed || (!p.indices.empty() && !p.elem)) {
                side = GateSide{0, 0, false};
                return;
            }
            const auto at = static_cast<std::uint32_t>(whole ? 0 : p.lsb);
            const std::size_t start = block(b_.block).instrs.size();
            const sir::Type flag = sir::u2(1);
            const Val unknown = inv(op2(sir::Op::Or, on, off));
            const auto is = [&](std::uint64_t value) {
                return emit(sir::Op::Ceq, flag, {data.op, constant(bit, value).op}, sl);
            };
            const Val one = inv(op2(sir::Op::And, unknown, is(0)));
            const Val zero = inv(op2(sir::Op::And, unknown, is(1)));
            emitVoid(sir::Op::Store, {sir::Operand::slot(sir::kNone, at, 1), one.op}, sl);
            emitVoid(sir::Op::Store, {sir::Operand::slot(sir::kNone, w + at, 1), zero.op}, sl);
            side = GateSide{start, block(b_.block).instrs.size() - start, true, b_.block};
        },
        strength, g.getDelay(), table);
    if (side && design_.processes.size() > first.index()) sides_[first] = *side;
    if (table && design_.processes.size() > first.index()) gateRows_.push_back({&g, first, *table});
}

void Lowerer::lowerPassive(const ast::PrimitiveInstanceSymbol& g, const std::string& prefix) {
    const std::string kind(g.primitiveType.name);
    static constexpr std::pair<std::string_view, sir::StrengthEdgeKind> kinds[]{
        {"tran", sir::StrengthEdgeKind::Tran},
        {"rtran", sir::StrengthEdgeKind::Rtran},
        {"tranif0", sir::StrengthEdgeKind::Tranif0},
        {"tranif1", sir::StrengthEdgeKind::Tranif1},
        {"rtranif0", sir::StrengthEdgeKind::Rtranif0},
        {"rtranif1", sir::StrengthEdgeKind::Rtranif1}};
    const auto found =
        std::ranges::find_if(kinds, [&](const auto& item) { return item.first == kind; });
    if (found == std::end(kinds)) throw std::logic_error("missing passive device kind");
    const auto edgeKind = found->second;
    const bool conditional = sir::conditionalStrengthEdge(edgeKind);
    const auto conns = g.getPortConnections();
    if (conns.size() != (conditional ? 3U : 2U)) return;  // slang checks terminal counts.
    const auto sl = g.location;
    const auto first = sir::ProcessId{static_cast<std::uint32_t>(design_.processes.size())};
    PassiveConnection connection;
    connection.kind = edgeKind;
    connection.loc = loc(sl);
    connection.owner = conditional ? first : sir::ProcessId{sir::kNone};
    const auto name = primitiveName(g, prefix, "switch");
    // tran and rtran take no delay (28.8).
    try {
        std::optional<bool> onAt;
        if (conditional)
            onAt = edgeKind == sir::StrengthEdgeKind::Tranif1 ||
                   edgeKind == sir::StrengthEdgeKind::Rtranif1;
        if (joinNettypeSwitch(g, name, onAt)) return;
    } catch (const Unsupported&) {
        return;  // reported
    }
    const auto table = conditional ? gateTable(g, name, sl) : std::nullopt;
    connection.delayed = g.getDelay() != nullptr || table.has_value();
    lowerCont(name, sl, g, [&] {
        const auto terminal = [&](const ast::Expression& expr) {
            Place at = placeOf(*outputPlace(&expr), sl);
            while (at.kind == Place::Kind::Concat && at.base.size() == 1) {
                Place next = at.base[0];
                at = std::move(next);
            }
            // 28.8 takes a scalar net or a bit-select as a terminal of a
            // bidirectional switch. slang gives each instance of an array its
            // own bit of a vector (28.3.6). P6 M5, proposal section 7.
            if (at.type.width != 1)
                error(sl, "a terminal of a bidirectional switch is one bit unless the switch is "
                          "an array of instances (28.8, 28.3.6)");
            const bool fixed = at.home == Place::Home::Slot && at.type.width == 1 &&
                               (at.kind == Place::Kind::Slot || at.kind == Place::Kind::Element ||
                                at.kind == Place::Kind::Bits) &&
                               !at.pos && (at.indices.empty() || at.elem.has_value());
            if (!fixed || design_.slot(at.slot).kind == sir::SlotKind::Var ||
                !sir::isFourState(at.type))
                unsupported(sl, "a non-static or non-four-state passive terminal");
            auto range = sir::physicalRange(design_, rangeOf(at));
            if (range.lsb >= design_.slot(range.slot).type.width ||
                (at.kind == Place::Kind::Bits &&
                 (at.lsb < 0 ||
                  at.lsb + at.width >
                      (at.windowWidth == 0 ? design_.slot(at.slot).type.width : at.windowWidth))))
                unsupported(sl, "an out-of-range passive terminal");
            range.firstElem = at.elem.value_or(0);
            range.numElems = range.width = 1;
            return range;
        };
        connection.first = terminal(*conns[0]);
        connection.second = terminal(*conns[1]);
        if (!conditional) {
            if (connection.delayed) unsupported(sl, "a delay on an unconditional passive switch");
            return;
        }
        std::vector<sir::Operand> args{sir::Operand::strengthEdge(sir::kNone),
                                       coerce(lowerExpr(*conns[2]), sir::u4(1), sl).op};
        if (table) {
            // The turn-on and turn-off delays (28.16).
            const auto values = tableDelays(*table, sl);
            args.push_back(values[0].op);
            args.push_back(values[1].op);
        } else if (const auto* delay = g.getDelay()) {
            const auto values = delaysOf(*delay, sl);
            args.push_back(values[0].op);
            args.push_back(values[1].op);
        }
        emitVoid(connection.delayed ? sir::Op::StrengthEdgeDelay : sir::Op::StrengthEdge,
                 std::move(args), sl);
    });
    if (design_.processes.size() <= first.index()) return;
    // Static endpoint normalization leaves no executing process for an always-on edge.
    if (!conditional) dropProcesses(first);
    if (table) gateRows_.push_back({&g, first, *table});
    strengthNets_.try_emplace(connection.first.slot, connection.loc);
    strengthNets_.try_emplace(connection.second.slot, connection.loc);
    passiveConnections_.push_back(connection);
}

void Lowerer::lowerMos(const ast::PrimitiveInstanceSymbol& g, const std::string& prefix) {
    const auto conns = g.getPortConnections();
    const auto sl = g.location;
    const std::string kind(g.primitiveType.name);
    const bool parallel = kind == "cmos" || kind == "rcmos";
    if (conns.size() != (parallel ? 4U : 3U)) return;  // slang diagnoses terminal counts.
    const auto name = primitiveName(g, prefix, "mos");
    const auto table = gateTable(g, name, sl);
    const auto first = sir::ProcessId{static_cast<std::uint32_t>(design_.processes.size())};
    Place output, data;
    bool structural = false;
    std::vector<sir::SlotId> controlSlots, indexSlots;
    std::optional<sir::SlotId> dataSlot, positionSlot;
    std::optional<std::array<Val, 3>> delays;
    std::vector<sir::SlotId> delaySlots;
    const auto hidden = [&](sir::Type type, const std::string& suffix) {
        const auto id = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
        design_.slots.push_back({name + ".$" + suffix, type});
        design_.slot(id).instance = instance_;
        return id;
    };
    lowerCont(name + ".$capture", sl, g, [&] {
        output = placeOf(*outputPlace(conns[0]), sl);
        while (output.kind == Place::Kind::Concat && output.base.size() == 1) {
            Place next = output.base[0];
            output = std::move(next);
        }
        const bool fixed =
            output.home == Place::Home::Slot && output.type.width == 1 &&
            (output.kind == Place::Kind::Slot || output.kind == Place::Kind::Element ||
             output.kind == Place::Kind::Bits) &&
            !output.pos && (output.indices.empty() || output.elem.has_value());
        if (!fixed || design_.slot(output.slot).kind == sir::SlotKind::Var ||
            !sir::isFourState(output.type))
            unsupported(sl, "a non-static or non-four-state MOS output");
        const auto outRange = rangeOf(output);
        if (outRange.lsb >= design_.slot(output.slot).type.width ||
            (output.kind == Place::Kind::Bits &&
             (output.lsb < 0 || output.lsb + output.width >
                                    (output.windowWidth == 0 ? design_.slot(output.slot).type.width
                                                             : output.windowWidth))))
            unsupported(sl, "an out-of-range MOS output");
        const ast::Expression* input = conns[1];
        while (input->kind == ast::ExpressionKind::Conversion &&
               input->as<ast::ConversionExpression>().isImplicit())
            input = &input->as<ast::ConversionExpression>().operand();
        const ast::Expression* root = input;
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
        structural = symbol != nullptr && symbol->kind == ast::SymbolKind::Net;
        const auto capture = [&](const Val& value, const std::string& suffix) {
            const auto id = hidden(value.type, suffix);
            storePlace(placeOfSlot(id), value, false, sl);
            return id;
        };
        if (structural) {
            data = placeOf(*input, sl);
            if (data.home != Place::Home::Slot || !sir::isFourState(data.type))
                unsupported(sl, "MOS strength from this net domain");
            for (std::size_t i = 0; i < data.indices.size(); ++i)
                indexSlots.push_back(capture({data.indices[i], operandType(data.indices[i])},
                                             "index" + std::to_string(i)));
            const auto position =
                data.kind == Place::Kind::Bits
                    ? (data.pos ? *data.pos
                                : constant(sir::s2(64), static_cast<std::uint64_t>(data.lsb)))
                    : constant(sir::s2(64), 0);
            positionSlot = capture(position, "position");
        } else
            dataSlot = capture(coerce(lowerExpr(*conns[1]), sir::u4(1), sl), "data");
        for (std::size_t i = 2; i < conns.size(); ++i)
            controlSlots.push_back(capture(coerce(lowerExpr(*conns[i]), sir::u4(1), sl),
                                           "control" + std::to_string(i - 2)));
        if (!table && g.getDelay() != nullptr) {
            delays = delaysOf(*g.getDelay(), sl);
            for (unsigned i = 0; i < 3; ++i)
                delaySlots.push_back(capture((*delays)[i], "delay" + std::to_string(i)));
        }
    });
    if (design_.processes.size() <= first.index()) return;
    sir::Process device;
    device.name = name;
    device.kind = sir::ProcessKind::Cont;
    device.instance = instance_;
    device.loc = loc(sl);
    device.blocks.resize(1);
    const auto emit = [&](sir::Op op, sir::Type type, std::vector<sir::Operand> ops) {
        const auto temp = sir::TempId{device.numTemps++};
        device.blocks[0].instrs.push_back({op, type, temp, std::move(ops), device.loc});
        return sir::Operand::temp(temp);
    };
    const auto load = [&](sir::SlotId slot) {
        device.triggers.push_back({{slot}, sir::Edge::Any});
        return emit(sir::Op::Load, design_.slot(slot).type, {sir::Operand::slot(slot)});
    };
    sir::Operand signal;
    if (structural) {
        auto target = sir::Operand::slot(data.slot, data.windowLsb, data.windowWidth);
        std::vector<sir::Operand> ops{target};
        for (const auto slot : indexSlots)
            ops.push_back(load(slot));
        ops.push_back(load(*positionSlot));
        signal = emit(sir::Op::StrengthLoad, sir::strengthType(1), std::move(ops));
        const auto physical = sir::physicalSlot(design_, data.slot);
        strengthNets_.try_emplace(physical, device.loc);
        device.strengthTriggers.push_back(sir::physicalRange(design_, rangeOf(data)));
    } else {
        if (!dataSlot) throw std::logic_error("missing MOS expression carrier");
        signal = emit(sir::Op::StrengthMake, sir::strengthType(1),
                      {load(*dataSlot), constant(sir::u2(3), 6).op, constant(sir::u2(3), 6).op});
    }
    std::vector<sir::Operand> args{sir::Operand::str(kind), signal};
    for (const auto slot : controlSlots)
        args.push_back(load(slot));
    const auto result = emit(sir::Op::StrengthMos, sir::strengthType(1), std::move(args));
    std::vector<sir::Operand> propagation{sir::Operand::strengthOrigin(sir::kNone), result};
    for (const auto slot : delaySlots)
        propagation.push_back(load(slot));
    if (table) {
        // The gate table (P6 M6 step 3), read without waking the switch.
        const sir::Type whole = design_.slot(*table).type;
        const auto all = emit(sir::Op::Load, whole, {sir::Operand::slot(*table)});
        for (std::uint32_t k = 0; k < 3; ++k)
            propagation.push_back(
                emit(sir::Op::Partsel, sir::u2(sir::kGateDelayBits),
                     {all, constant(sir::u2(32), std::uint64_t{k} * sir::kGateDelayBits).op}));
    }
    device.blocks[0].instrs.push_back(
        {propagation.size() == 2 ? sir::Op::StrengthDrive : sir::Op::StrengthDriveDelay,
         sir::voidType(), sir::kNone, std::move(propagation), device.loc});
    device.blocks[0].instrs.push_back({sir::Op::Ret, sir::voidType(), sir::kNone, {}, device.loc});
    auto target = sir::physicalRange(design_, rangeOf(output));
    target.firstElem = output.elem.value_or(0);
    target.numElems = 1;
    target.width = 1;
    const auto id = sir::ProcessId{static_cast<std::uint32_t>(design_.processes.size())};
    strengthNets_.try_emplace(target.slot, device.loc);
    mosOutputs_[id] = {target, device.loc};
    design_.processes.push_back(std::move(device));
    if (table) gateRows_.push_back({&g, id, *table});
}

sir::TypeId Lowerer::memoryDeclType(const ast::Type& element,
                                    const std::vector<sir::ArrayDim>& dims,
                                    slang::SourceLocation sl) {
    const auto& t = element.getCanonicalType();
    if (dims.empty() || !t.isEnum()) return sir::kNone;
    return enumRow(t.as<ast::EnumType>(), sl);
}

sir::TypeId Lowerer::enumRow(const ast::EnumType& et, slang::SourceLocation sl) {
    // The items in declaration order, each with its value of the base type
    // (the SIR verifier holds it to that).
    if (const auto it = enumRows_.find(&et); it != enumRows_.end()) return it->second;
    sir::TypeEntry t;
    t.kind = sir::TypeEntryKind::Enum;
    t.name = et.toString();
    t.value = typeOf(et, sl);
    for (const ast::EnumValueSymbol& item : et.values())
        t.items.push_back(
            {std::string(item.name), constantFrom(item.getValue(), t.value, sl).op.asConst()});
    const auto id = static_cast<sir::TypeId>(design_.types.size());
    design_.types.push_back(std::move(t));
    enumRows_.emplace(&et, id);
    return id;
}

sir::TypeId Lowerer::udpTable(const ast::PrimitiveSymbol& prim, slang::SourceLocation sl) {
    // The type-table row of a UDP's table (the SIR verifier holds it to that), in slang's
    // form of the rows.
    if (const auto it = udpTables_.find(&prim); it != udpTables_.end()) return it->second;
    sir::TypeEntry t;
    t.kind = sir::TypeEntryKind::Udp;
    t.name = std::string(prim.name);
    if (prim.ports.size() <= 1 || prim.ports.size() - 1 > std::numeric_limits<std::uint32_t>::max())
        unsupported(sl, "a UDP input count outside the SIR range");
    t.inputs = static_cast<std::uint32_t>(prim.ports.size() - 1);
    t.sequential = prim.isSequential;
    for (const ast::PrimitiveSymbol::TableEntry& e : prim.table)
        t.rows.push_back({std::string(e.inputs), e.state, e.output});
    if (prim.initVal != nullptr && prim.initVal->isInteger()) {
        // The initial statement (29.7): 0, 1 or x.
        const slang::SVInt& v = prim.initVal->integer();
        t.initial = v.hasUnknown() ? 'x' : (v.isOdd() ? '1' : '0');
    }
    const auto id = static_cast<sir::TypeId>(design_.types.size());
    design_.types.push_back(std::move(t));
    udpTables_.emplace(&prim, id);
    return id;
}

void Lowerer::lowerUdp(const ast::PrimitiveInstanceSymbol& g, const std::string& prefix) {
    // A UDP instance is a cont process (SIR_SPEC.md 3.5, 5.5). A sequential
    // one keeps its state and the inputs it last saw in slots of its own,
    // <instance>.$state and <instance>.$prev; the state starts at the
    // initial value before time 0 (VALUE_SEMANTICS.md 5.9). With a delay,
    // <instance>.$started says whether the output has the initial value
    // yet: only the changes after it take the delay (29.7).
    const ast::PrimitiveSymbol& prim = g.primitiveType;
    // slang leaves an empty connection out of the list and only warns
    // (-Wudp-port-empty); a wrong count it reports as an error, and then
    // nothing is lowered. So a short list is an unconnected port.
    const std::span<const ast::Expression* const> conns = g.getPortConnections();
    if (conns.size() != prim.ports.size()) {
        report(g.location, "a UDP instance with an unconnected port");
        return;
    }
    const slang::SourceLocation sl = g.location;
    const std::string name = primitiveName(g, prefix, "udp");
    sir::TypeId table{0};
    try {
        table = udpTable(prim, sl);
    } catch (const Unsupported&) {
        return;
    }
    const std::uint32_t n = design_.typeEntry(table).inputs;
    sir::SlotId state = sir::kNone;
    sir::SlotId prev = sir::kNone;
    sir::SlotId started = sir::kNone;
    if (prim.isSequential) {
        const auto slot = [&](const std::string& suffix, sir::Type t) {
            sir::Slot s;
            s.name = name + suffix;
            s.type = t;
            s.instance = instance_;
            const auto id = static_cast<sir::SlotId>(design_.slots.size());
            design_.names.push_back({s.name, id});
            design_.slots.push_back(std::move(s));
            return id;
        };
        state = slot(".$state", sir::u4(1));
        prev = slot(".$prev", sir::u4(n));
        const char init = design_.typeEntry(table).initial;
        if (init != 'x') {
            ensureStaticInit(g, sl);
            Body saved = std::move(b_);
            b_ = std::move(staticBody_[instance_]);
            emitVoid(sir::Op::Store,
                     {sir::Operand::slot(state), constant(sir::u4(1), init == '1' ? 1 : 0).op}, sl);
            noteWrite({state, 0, 0, 0, 0});
            staticBody_[instance_] = std::move(b_);
            b_ = std::move(saved);
            if (g.getDelay() != nullptr) started = slot(".$started", sir::u2(1));
        }
    }
    const auto delayTable = gateTable(g, name, sl);
    const auto first = static_cast<sir::ProcessId>(design_.processes.size());
    lowerCont(
        name, sl, g,
        [&] {
            const sir::Type bit = sir::u4(1);
            if (started != sir::kNone) {
                // The first time it runs, the instance puts the initial
                // value on its output without the delay (29.7).
                const Val done = emit(sir::Op::Load, sir::u2(1), {sir::Operand::slot(started)}, sl);
                const sir::BlockId first = newBlock();
                const sir::BlockId rest = newBlock();
                terminate(sir::Op::BrIf,
                          {done.op, sir::Operand::block(rest), sir::Operand::block(first)}, sl);
                setBlock(first);
                const Val init = emit(sir::Op::Load, bit, {sir::Operand::slot(state)}, sl);
                const Place p = placeOf(*outputPlace(conns[0]), sl);
                const auto delays = std::exchange(b_.delays, std::nullopt);
                storePlace(p, coerce(init, p.type, sl), false, sl);
                b_.delays = delays;
                emitVoid(sir::Op::Store, {sir::Operand::slot(started), constant(sir::u2(1), 1).op},
                         sl);
                noteWrite({started, 0, 0, 0, 0});
                terminate(sir::Op::Br, {sir::Operand::block(rest)}, sl);
                setBlock(rest);
            }
            std::vector<Val> in;
            in.reserve(n);
            for (std::uint32_t i = 0; i < n; ++i)
                in.push_back(coerce(lowerExpr(*conns[1 + i]), bit, sl));
            Val out;
            if (!prim.isSequential) {
                std::vector<sir::Operand> ops{sir::Operand::typeRow(table)};
                for (const Val& v : in)
                    ops.push_back(v.op);
                out = emit(sir::Op::Udp, bit, std::move(ops), sl);
            } else {
                // Its own slots are not part of what wakes it.
                std::vector<sir::Operand> ops{
                    sir::Operand::typeRow(table),
                    emit(sir::Op::Load, bit, {sir::Operand::slot(state)}, sl).op};
                for (std::uint32_t i = 0; i < n; ++i)
                    ops.push_back(
                        emit(sir::Op::Load, bit, {sir::Operand::slot(prev, i, 1)}, sl).op);
                for (const Val& v : in)
                    ops.push_back(v.op);
                out = emit(sir::Op::UdpSeq, bit, std::move(ops), sl);
                emitVoid(sir::Op::Store, {sir::Operand::slot(state), out.op}, sl);
                std::vector<sir::Operand> all;
                for (std::uint32_t i = n; i-- > 0;)
                    all.push_back(in[i].op);
                const Val now =
                    n == 1 ? in[0] : emit(sir::Op::Concat, sir::u4(n), std::move(all), sl);
                emitVoid(sir::Op::Store, {sir::Operand::slot(prev), now.op}, sl);
                noteWrite({state, 0, 0, 0, 0});
                noteWrite({prev, 0, 0, 0, 0});
            }
            const Place p = placeOf(*outputPlace(conns[0]), sl);
            storePlace(p, coerce(out, p.type, sl), false, sl);
        },
        driveLevels(g.getDriveStrength()), g.getDelay(), delayTable);
    if (delayTable && design_.processes.size() > first.index())
        gateRows_.push_back({&g, first, *delayTable});
    if (foreignEnabled_ && prim.isSequential && (!g.name.empty() || !g.arrayPath.empty()) &&
        design_.processes.size() > first.index()) {
        sir::ForeignObject row;
        row.name = name;
        row.scope = scopeNameOf(g);
        row.leafName = name.starts_with(row.scope + ".") ? name.substr(row.scope.size() + 1)
                                                         : std::string(g.name);
        row.location = loc(sl);
        row.scale = timeScaleOf(*g.getParentScope());
        row.udp = sir::ForeignUdp{first, state, {}};
        foreignUdps_.push_back(std::move(row));
    }
}

std::array<Val, 3> Lowerer::delaysOf(const ast::TimingControl& t, slang::SourceLocation sl) {
    const auto d = delayTicks3(t, sl);
    return {delayConstant(d[0]), delayConstant(d[1]), delayConstant(d[2])};
}

std::array<std::optional<std::uint64_t>, 3> Lowerer::delayTicks3(const ast::TimingControl& t,
                                                                 slang::SourceLocation sl) {
    // The rise, fall and turn-off delays of a delay3 (28.16): one value is
    // all three, and with two the turn-off delay is the smaller. Nothing is
    // a delay past the largest time, larger than any other.
    std::array<std::optional<std::uint64_t>, 3> d{0, 0, 0};
    const auto smaller = [](std::optional<std::uint64_t> a, std::optional<std::uint64_t> b) {
        return !a ? b : !b ? a : std::min(a, b);
    };
    if (isDelay(t)) {
        d[0] = d[1] = d[2] = delayTicks(t, sl);
    } else if (t.kind == ast::TimingControlKind::Delay3) {
        const auto& d3 = t.as<ast::Delay3Control>();
        d[0] = delayTicks(d3.expr1, sl);
        d[1] = d3.expr2 != nullptr ? delayTicks(*d3.expr2, sl) : d[0];
        d[2] = d3.expr3 != nullptr ? delayTicks(*d3.expr3, sl) : smaller(d[0], d[1]);
    } else {
        unsupported(sl, "this delay");
    }
    return d;
}

void Lowerer::lowerCont(const std::string& name, slang::SourceLocation sl,
                        const ast::Symbol& evalAt, slang::function_ref<void()> body,
                        std::pair<std::uint8_t, std::uint8_t> strength,
                        const ast::TimingControl* delay, std::optional<sir::SlotId> table) {
    sir::Process p;
    p.name = name;
    p.kind = sir::ProcessKind::Cont;
    p.instance = instance_;
    p.loc = loc(sl);
    p.blocks.resize(1);
    const auto first = static_cast<sir::ProcessId>(design_.processes.size());
    design_.processes.push_back(std::move(p));
    b_ = Body{};
    b_.proc = first;
    b_.scale = timeScaleOf(*evalAt.getParentScope());
    b_.scope = scopeNameOf(evalAt);
    evalSymbol_ = &evalAt;
    try {
        // A delay makes the writes drive.delay (SIR_SPEC.md 5.4), and so
        // does a gate table (P6 M6 step 3).
        if (table)
            b_.delays = tableDelays(*table, sl);
        else if (delay != nullptr)
            b_.delays = delaysOf(*delay, sl);
        body();
        if (!b_.dead) terminate(sir::Op::Ret, {}, sl);
    } catch (const Unsupported&) {
        dropProcesses(first);
        return;
    }
    if (strength != std::pair<std::uint8_t, std::uint8_t>{6, 6}) strengths_[first] = strength;
    if (foreignEnabled_ && delay != nullptr) delayedAssigns_.emplace(&evalAt, first);
    // Evaluated again whenever an operand of the right-hand side changes
    // (10.3.2).
    triggerOnReads(sl);
}

void Lowerer::lowerDelayedSignals(const ast::SpecifyBlockSymbol& block, const std::string& prefix) {
    // 31.9.4: without negative limits, and with the checks off, the delayed
    // reference and data signals are copies of the originals. The copy is a
    // continuous assignment with no delay and strong strength
    // (UNSPECIFIED_BEHAVIOR O7), made once for each pair: 31.9.1 gives a
    // signal one delayed signal, which several checks may name. With
    // negative timing checks, an original with a delayed bit is read from
    // its delayed signal (planNegativeTimingChecks), so the copy repeats it
    // after its delays (O14).
    for (const auto& member : block.members()) {
        if (member.kind != ast::SymbolKind::SystemTimingCheck) continue;
        const auto& check = member.as<ast::SystemTimingCheckSymbol>();
        if (check.timingCheckKind != ast::SystemTimingCheckKind::SetupHold &&
            check.timingCheckKind != ast::SystemTimingCheckKind::RecRem)
            continue;
        // The delayed reference and data are the 8th and 9th arguments, of
        // the 1st and 2nd (31.3.3, 31.4.3).
        const auto args = check.getArguments();
        for (std::size_t i = 7; i < 9 && i < args.size(); ++i) {
            const ast::Expression* delayed = args[i].expr;
            const ast::Expression* original = args[i - 7].expr;
            if (delayed == nullptr || original == nullptr) continue;  // M4 makes these
            // slang binds the delayed signal as an output argument.
            if (delayed->kind == ast::ExpressionKind::Assignment)
                delayed = &delayed->as<ast::AssignmentExpression>().left();
            const auto sl = delayed->sourceRange.start();
            try {
                const auto to = terminalKey(*delayed), from = terminalKey(*original);
                if (!to || !from)
                    unsupported(sl, "delayed timing-check signal other than a signal or a "
                                    "constant select of one");
                if (to->symbol->kind != ast::SymbolKind::Net)
                    unsupported(sl, "delayed timing-check signal that is not a net");
                const auto [at, inserted] = delayedCopies_.try_emplace(*to, *from);
                if (!inserted) {
                    if (at->second != *from)
                        unsupported(sl, "delayed timing-check signal named for two signals");
                    continue;  // the copy of this pair is made
                }
                const auto signal = delayedSignals_.find(&from->symbol->as<ast::ValueSymbol>());
                lowerCont(processName(prefix, "assign"), sl, check, [&] {
                    const Place target = placeOf(*delayed, sl);
                    const sir::Type t = typeOf(*delayed->type, sl);
                    if (signal == delayedSignals_.end()) {
                        storePlace(target, coerce(lowerExpr(*original), t, sl), false, sl);
                        return;
                    }
                    // A net on a delay line (P6 M6 step 2b): its delayed
                    // signal while some bit has a delay, else the original,
                    // as without negative timing checks (O7).
                    const auto line = design_.delayLines[signal->second];
                    const auto bits =
                        specifyTerminal(*original, "timing-check terminal", false, true).bits;
                    const auto& type = design_.slot(line.delayed).type;
                    const Val mask = emit(sir::Op::Load, design_.slot(line.mask).type,
                                          {sir::Operand::slot(line.mask)}, sl);
                    noteRead({line.mask, 0, 0, 0, 0});
                    const Val any = emit(sir::Op::Ror, sir::u2(1), {mask.op}, sl);
                    Val value = emit(sir::Op::Load, type, {sir::Operand::slot(line.delayed)}, sl);
                    noteRead({line.delayed, 0, 0, 0, 0});
                    if (bits.width != type.width)
                        value = emit(sir::Op::Partsel, sir::u4(bits.width),
                                     {value.op, constant(sir::u2(32), bits.lsb).op}, sl);
                    const Val from = coerce(value, t, sl);
                    const Val plain = coerce(lowerExpr(*original), t, sl);
                    storePlace(target, emit(sir::Op::Select, t, {any.op, from.op, plain.op}, sl),
                               false, sl);
                });
            } catch (const Unsupported&) {
                continue;  // reported
            }
        }
    }
}

void Lowerer::clockingNetDriver(const ast::ClockingBlockSymbol& block,
                                const ast::Expression& target, sir::SlotId implicit,
                                std::uint32_t width, slang::SourceLocation sl) {
    lowerCont(
        block.getHierarchicalPath() + ".$drive", sl, block,
        [&] {
            const Val value =
                emit(sir::Op::Load, sir::u4(width), {sir::Operand::slot(implicit)}, sl);
            noteRead({implicit, 0, 0, 0, 0});
            const Place p = placeOf(target, sl);
            storePlace(p, coerce(value, p.type, sl), false, sl);
        },
        {6, 6}, nullptr);
}

void Lowerer::triggerOnReads(slang::SourceLocation sl) {
    implicitLocations_[b_.proc] = sl;
    // A member read through a virtual interface cannot be in the implicit
    // event expression of @* (25.9, 9.4.2.2).
    if (proc().kind == sir::ProcessKind::CombAt)
        for (const VirtualRead& v : b_.virtualReads)
            virtualSensitivityError(v, "always @*", sl);
    for (ReadRange r : b_.reads) {
        // @* is sensitive to each identifier, unlike the longest static
        // prefix used by always_comb and always_latch (9.4.2.2).
        if (proc().kind == sir::ProcessKind::CombAt) r = {{r.slot, 0, 0, 0, 0}, false, r.triggered};
        const sir::Slot& s = design_.slot(r.slot);
        if (s.subroutine != sir::kNone && !sir::isContainer(s.type)) continue;
        bool dup = false;
        for (const sir::Trigger& t : proc().triggers)
            dup = dup || (sir::covers(s, t.range, r) && (t.triggered || !r.triggered));
        if (!dup) proc().triggers.push_back({.range = r, .triggered = r.triggered});
    }
}

void Lowerer::ensureStaticInit(const ast::Symbol& at, slang::SourceLocation sl) {
    // Every static initializer of an instance goes, in declaration order,
    // into one process that runs before all others (6.8, SIR_SPEC.md 7.1).
    if (staticInit_.find(instance_) == staticInit_.end()) {
        sir::Process p;
        // <instance>.$static; <package>::$static and $unit::$static (SIR_SPEC.md 7.1).
        p.name = design_.instance(instance_).scopeName +
                 ((design_.instance(instance_).kind == sir::InstanceKind::Module ||
                   design_.instance(instance_).kind == sir::InstanceKind::Program)
                      ? ".$static"
                      : "::$static");
        p.kind = sir::ProcessKind::StaticInit;
        p.instance = instance_;
        p.loc = loc(sl);
        p.blocks.resize(1);
        const auto id = static_cast<sir::ProcessId>(design_.processes.size());
        design_.processes.push_back(std::move(p));
        staticInit_[instance_] = id;
        staticLoc_[instance_] = sl;
        Body body;
        body.proc = id;
        body.scale = timeScaleOf(*at.getParentScope());
        staticBody_[instance_] = std::move(body);
    }
}

void Lowerer::checkStaticInitOrder() {
    // Static-init processes run in the order of their numbers, and each
    // runs its stores in order (SIR_SPEC.md 7.1): packages and compilation
    // units first, then the instances.
    std::map<const ast::Symbol*, std::pair<sir::ProcessId, std::size_t>> when;
    for (std::size_t i = 0; i < staticInits_.size(); ++i)
        when.try_emplace(staticInits_[i].first, staticInits_[i].second, i);
    const auto instanceOf = [&](const ast::Symbol& s) -> std::optional<sir::InstanceId> {
        for (const auto* m : {&slots_, &structSlots_})
            if (const auto it = m->find(&s); it != m->end())
                return design_.slot(it->second).instance;
        return std::nullopt;
    };
    for (std::size_t i = 0; i < staticInits_.size(); ++i) {
        const ast::VariableSymbol& v = *staticInits_[i].first;
        const ast::Expression* init = declaredInitializer(v);
        const std::optional<sir::InstanceId> own = instanceOf(v);
        if (init == nullptr || !own) continue;
        const std::pair<sir::ProcessId, std::size_t> mine{staticInits_[i].second, i};
        // Only the variables the expression names count, not those read
        // inside the functions it calls (P1).
        std::vector<const ast::Symbol*> early;
        const auto read = [&](const ast::Symbol& s) {
            if (!isVariable(s) || &s == &v || !inSlot(s)) return;
            const std::optional<sir::InstanceId> inst = instanceOf(s);
            if (!inst) return;
            // Another instance's variable: the standard sets no order
            // between instances. Any other: when its own is set later.
            const bool other = *inst != *own && sir::inHierarchy(design_.instance(*inst).kind);
            const auto it = when.find(&s);
            if ((other || (it != when.end() && it->second > mine)) &&
                std::find(early.begin(), early.end(), &s) == early.end())
                early.push_back(&s);
        };
        auto visitor = ast::makeVisitor(
            [&](auto&, const ast::NamedValueExpression& e) { read(e.symbol); },
            [&](auto&, const ast::HierarchicalValueExpression& e) { read(e.symbol); });
        init->visit(visitor);
        if (early.empty()) continue;
        std::string names;
        for (std::size_t k = 0; k < early.size(); ++k)
            names += (k == 0                  ? ""
                      : k + 1 == early.size() ? " and "
                                              : ", ") +
                     std::string("'") + early[k]->getHierarchicalPath() + "'";
        warning(init->sourceRange.start(),
                "the initial value of '" + std::string(v.name) + "' reads " + names + ", whose " +
                    (early.size() == 1 ? "initial value" : "initial values") +
                    " may not be set yet");
    }
}

void Lowerer::lowerStaticInit(const ast::ValueSymbol& v, sir::SlotId slot, slang::SourceLocation sl,
                              bool membersOnly) {
    ensureStaticInit(v, sl);
    Body saved = std::move(b_);
    b_ = std::move(staticBody_[instance_]);
    b_.scope = scopeNameOf(v);
    const ast::Symbol* savedEval = evalSymbol_;
    evalSymbol_ = &v;
    const auto restore = [&] {
        staticBody_[instance_] = std::move(b_);
        b_ = std::move(saved);
        evalSymbol_ = savedEval;
    };
    try {
        if (isFreeVariable(v) && declaredInitializer(v) == nullptr) {
            randomInitial(v.as<ast::VariableSymbol>(), sl);
        } else if (inLeaves(v.getType()) || membersOnly || declaredInitializer(v) == nullptr) {
            // The initializer, or else the members' defaults (7.2.2, 7.3).
            Stores stores;
            Storage dst;
            dst.slot = slot;
            if (const ast::Expression* init = membersOnly ? nullptr : declaredInitializer(v))
                assignAggregate(dst, v.getType(), *init, stores, sl);
            else
                memberDefaults(dst, v.getType(), stores, sl);
            flushStores(stores, false, sl);
        } else if (!design_.slot(slot).dims.empty()) {
            Stores stores;
            assignArray(slot, {}, *declaredInitializer(v), stores, sl);  // element by element
            flushStores(stores, false, sl);
        } else {
            const sir::Type t = design_.slot(slot).type;
            const Val val = copyValue(lowerExpr(*declaredInitializer(v)), t, sl);
            emitVoid(sir::Op::Store, {sir::Operand::slot(slot), val.op}, sl);
            noteWrite({slot, 0, 0, 0, 0});
        }
    } catch (const Unsupported&) {
        restore();
        throw;
    }
    // In the order of the stores: a subroutine lowered while this initial
    // value is (slotOf) puts its static variables' stores first.
    if (!membersOnly)
        staticInits_.emplace_back(&v.as<ast::VariableSymbol>(), staticInit_.at(instance_));
    restore();
}

void Lowerer::lowerProcedure(const ast::ProceduralBlockSymbol& pb, const std::string& prefix) {
    const ast::Statement& bodyStmt = pb.getBody();
    if (pb.isFromAssertion && omitAssertion(*moduleAssertion(bodyStmt))) {
        ++design_.omittedConcurrentAssertions;
        return;
    }
    // A deferred assertion that no procedure holds is in an always_comb
    // (16.4.3). slang gives it an always, as it does a concurrent one.
    const bool deferred = pb.isFromAssertion &&
                          moduleAssertion(bodyStmt)->kind == ast::StatementKind::ImmediateAssertion;
    const auto kind = deferred ? ast::ProceduralBlockKind::AlwaysComb : pb.procedureKind;
    const std::string kindName(ast::toString(kind));
    std::string lower = kindName;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "alwayscomb") lower = "always_comb";
    if (lower == "alwayslatch") lower = "always_latch";
    if (lower == "alwaysff") lower = "always_ff";

    sir::Process p;
    p.name = processName(prefix, lower);
    p.instance = instance_;
    // That of a checker is as if it stood where the checker is instantiated
    // (17.3), not among the statements of the checker.
    if (deferred)
        while (design_.instance(p.instance).kind == sir::InstanceKind::Checker)
            p.instance = design_.instance(p.instance).parent;
    p.loc = loc(pb.location);
    p.blocks.resize(1);
    const auto first = static_cast<sir::ProcessId>(design_.processes.size());
    design_.processes.push_back(std::move(p));
    b_ = Body{};
    b_.proc = first;
    b_.procedure = &pb;
    b_.scale = timeScaleOf(*pb.getParentScope());
    b_.scope = prefix;
    b_.fromAssertion = pb.isFromAssertion;
    evalSymbol_ = &pb;

    associateOutermostScope(bodyStmt);
    SampleReads sampled;
    struct RestoreReads {
        const SampleReads*& context;
        const SampleReads* saved;
        ~RestoreReads() { context = saved; }
    } restoreReads{sampleReads_, sampleReads_};
    try {
        if (design_.instance(instance_).kind == sir::InstanceKind::Checker &&
            kind == ast::ProceduralBlockKind::AlwaysFF) {
            bindCheckerReads(bodyStmt, sampled);
            sampleReads_ = &sampled;
        }
        switch (kind) {
            case ast::ProceduralBlockKind::Initial:
                proc().kind = sir::ProcessKind::Initial;
                lowerStatement(bodyStmt);
                if (!b_.dead) terminate(sir::Op::Ret, {}, pb.location);
                break;
            case ast::ProceduralBlockKind::AlwaysComb:
            case ast::ProceduralBlockKind::AlwaysLatch: {
                proc().kind = kind == ast::ProceduralBlockKind::AlwaysComb
                                  ? sir::ProcessKind::Comb
                                  : sir::ProcessKind::Latch;
                lowerStatement(bodyStmt);
                if (!b_.dead) terminate(sir::Op::Ret, {}, pb.location);
                // The sensitivity is made once every call is known
                // (finishDesign). A read through a virtual interface adds
                // nothing to it: it is left out or an error.
                combReads_[b_.proc] = readsOf(b_.reads, false);
                combVirtualReads_[b_.proc] = b_.virtualReads;
                combLocals_[b_.proc] = b_.locals;
                implicitLocations_[b_.proc] = pb.location;
                break;
            }
            case ast::ProceduralBlockKind::Always:
            case ast::ProceduralBlockKind::AlwaysFF: {
                if (b_.fromAssertion && lowerConcurrentModule(bodyStmt)) break;
                const bool ff = kind == ast::ProceduralBlockKind::AlwaysFF;
                // A leading event control on fixed signals followed by a
                // statement that never waits: ff-plain (or ff), with the
                // event control as the trigger (SIR_SPEC.md 7.1).
                std::vector<sir::Trigger> triggers;
                const ast::Statement* inner = nullptr;
                const ast::TimedStatement* controlled = nullptr;
                std::vector<const ast::SignalEventControl*> items;
                bool instrumentedFixed = false;
                if (bodyStmt.kind == ast::StatementKind::Timed) {
                    const auto& ts = bodyStmt.as<ast::TimedStatement>();
                    items = eventTerms(ts.timing);
                    // always_ff has the one event control: its process cannot
                    // stop elsewhere, not even by process::suspend.
                    bool fixed = !items.empty() && !mayWait(ts.stmt, !ff);
                    if (fixed) controlled = &ts;
                    bool instrumentedEvents = false;
                    for (const auto* item : items) {
                        if (!fixed) break;
                        const auto& se = *item;
                        std::optional<sir::SlotRange> r = eventSlot(se.expr);
                        if (!r && hasConditionChecks(se.expr)) {
                            // Probe the old fixed-signal shape without emitting
                            // checks. Observable selectors run in the actual
                            // event watch, at arming and reevaluation time.
                            struct RestoreFlag {
                                bool& flag;
                                bool saved;
                                ~RestoreFlag() { flag = saved; }
                            } restore{condX_, condX_};
                            condX_ = false;
                            r = eventSlot(se.expr);
                            instrumentedEvents = instrumentedEvents || r.has_value();
                        }
                        if (!r) {
                            fixed = false;
                            break;
                        }
                        triggers.push_back({*r, edgeOf(se.edge)});
                    }
                    if (fixed && !instrumentedEvents) {
                        inner = &ts.stmt;
                        // The iff guards, made once the triggers are known
                        // to be fixed (SIR_SPEC.md 7.2).
                        for (std::size_t k = 0; k < items.size(); ++k)
                            if (const ast::Expression* c = items[k]->iffCondition; c != nullptr)
                                triggers[k].guard = guardOf(*c, "iff", c->sourceRange.start());
                    } else if (fixed) {
                        // The debug form keeps the accepted fixed-event shape,
                        // but its observable event expressions need a wait
                        // loop instead of permanently fixed subscriptions.
                        instrumentedFixed = true;
                    }
                }
                if (inner != nullptr) {
                    proc().kind = ff ? sir::ProcessKind::Ff : sir::ProcessKind::FfPlain;
                    proc().triggers = std::move(triggers);
                    lowerStatement(*inner);
                    endFixedControl(bodyStmt, pb.location);
                    break;
                }
                // Keep the ff restrictions while sharing the ordinary event
                // expression producer and its kernel monitor (7.1, 7.2).
                if (ff && controlled != nullptr) {
                    proc().kind = sir::ProcessKind::Ff;
                    for (const auto* item : items) {
                        const auto& event = *item;
                        const auto source = signalOperand(event.expr, item->sourceRange.start());
                        sir::Trigger trigger;
                        trigger.edge = edgeOf(event.edge);
                        if (source.kind == sir::Operand::Kind::Slot)
                            trigger.range = {source.asSlot(), source.firstElem, source.numElems,
                                             source.lsb, source.width};
                        else {
                            trigger.range.slot = sir::kNone;
                            trigger.watch = source.asSubroutine();
                        }
                        if (event.iffCondition)
                            trigger.guard = guardOf(*event.iffCondition, "iff",
                                                    event.iffCondition->sourceRange.start());
                        proc().triggers.push_back(trigger);
                    }
                    lowerStatement(controlled->stmt);
                    endFixedControl(bodyStmt, pb.location);
                    break;
                }
                const bool implicit = bodyStmt.kind == ast::StatementKind::Timed &&
                                      bodyStmt.as<ast::TimedStatement>().timing.kind ==
                                          ast::TimingControlKind::ImplicitEvent &&
                                      !mayWait(bodyStmt.as<ast::TimedStatement>().stmt, !ff);
                if (ff && !implicit)
                    unsupported(pb.location, "always_ff without a single event control");
                if (implicit) {
                    // always @* with a statement that never waits: comb-at,
                    // sensitive to what the statement reads (SIR_SPEC.md
                    // 7.1, SCHEDULER_SPEC.md 9.2): not what it only writes,
                    // and not what the functions it calls read inside. @* is
                    // the one event control of an always_ff too (9.2.2.4).
                    proc().kind = sir::ProcessKind::CombAt;
                    lowerStatement(bodyStmt.as<ast::TimedStatement>().stmt);
                    endFixedControl(bodyStmt, pb.location);
                    triggerOnReads(pb.location);
                    break;
                }
                // Any other always: a general process that loops forever,
                // also one that never waits (9.2.2.1; CLI.md 2.1).
                proc().kind = sir::ProcessKind::General;
                // Instrumented formerly fixed subscriptions must arm before
                // startup events, just like the ff / ff-plain representation.
                // Keep the entry as the wait itself, with no executable prefix.
                // always @* with a statement that may wait is the same.
                const bool armed =
                    instrumentedFixed || (bodyStmt.kind == ast::StatementKind::Timed &&
                                          bodyStmt.as<ast::TimedStatement>().timing.kind ==
                                              ast::TimingControlKind::ImplicitEvent);
                proc().armBeforeStart = armed;
                const sir::BlockId loop = armed ? sir::kEntryBlock : newBlock();
                if (!armed) terminate(sir::Op::Br, {sir::Operand::block(loop)}, pb.location);
                setBlock(loop);
                lowerStatement(bodyStmt);
                if (armed && lineCoverage_) hitFixedControl(bodyStmt);
                // One that reads nothing waits for no event, and never wakes.
                proc().armBeforeStart =
                    armed && proc().blocks[0].instrs.front().op == sir::Op::WaitEvent;
                if (!b_.dead) terminate(sir::Op::Br, {sir::Operand::block(loop)}, pb.location);
                break;
            }
            case ast::ProceduralBlockKind::Final:
                // Runs once when the simulation ends; it cannot wait (9.2.3).
                proc().kind = sir::ProcessKind::Final;
                lowerStatement(bodyStmt);
                if (!b_.dead) terminate(sir::Op::Ret, {}, pb.location);
                break;
        }
        if (foreignEnabled_)
            statementPlaces_[&pb][Mark::Begin].push_back(
                {sir::Owner::of(b_.proc), sir::kEntryBlock, 0});
        finishLexical();
    } catch (const Unsupported&) {
        dropProcesses(first);
    }
}

CompileResult compile(std::span<const std::string> args, const CompileOptions& options) {
    return compileWithStartup(args, options, {});
}

CompileResult compileWithStartup(std::span<const std::string> args, CompileOptions options,
                                 const ForeignStartup& startup,
                                 const std::function<void(ast::Compilation&)>& visit) {
    CompileResult result;
    slang::driver::Driver driver;
    driver.diagEngine.addClient(std::make_shared<ResultDiagnosticClient>(result.firstError));
    if (!setUpDriver(driver, args)) {
        result.numErrors = driver.diagEngine.getNumErrors();
        result.numWarnings = driver.diagEngine.getNumWarnings();
        return result;
    }

    driver.diagEngine.removeClient(driver.textDiagClient);
    auto client = std::make_shared<TextDiagnostics>();
    driver.diagEngine.addClient(client);

    if (!driver.parseAllSources()) {
        result.numErrors = driver.diagEngine.getNumErrors();
        result.diagnostics = client->getString();
        return result;
    }
    std::string configError;
    if (!chooseConfigTop(driver, configError, result.firstError)) {
        result.numErrors = driver.diagEngine.getNumErrors() + 1;
        result.diagnostics = client->getString() + configError;
        return result;
    }
    if (startup) {
        const auto exports = discoverDpiExports(*driver.createCompilation());
        if (!startup(exports, options)) return result;
    }
    std::unique_ptr<ast::Compilation> compilation = driver.createCompilation();
    std::string foreignError;
    auto routines = options.foreignRoutines;
    std::vector<ForeignRoutine> expanded;
    if (options.unresolvedTasks) {
        expanded = withUnresolvedTasks(*compilation, routines);
        routines = expanded;
    }
    if (!registerForeign(*compilation, routines, foreignError)) {
        result.firstError.emplace(InputError{foreignError});
        result.diagnostics = "kirimasim: error: " + foreignError + "\n";
        result.numErrors = 1;
        return result;
    }
    const auto optionErrors =
        checkInputOptions(driver, *compilation, result.diagnostics, result.firstError);
    driver.reportCompilation(*compilation, /* quiet */ true);
    // slang's analysis checks the writers and drivers of variables and nets
    // (SCHEDULER_SPEC.md 6.4, 12), here as for `kirimasim parse`.
    auto analysis = driver.runAnalysis(*compilation);
    result.numErrors = driver.diagEngine.getNumErrors() + optionErrors;
    result.numWarnings = driver.diagEngine.getNumWarnings();
    result.diagnostics += client->getString();
    if (result.numErrors != 0) return result;

    const auto drivers = checkExecutableDrivers(*compilation, *analysis, driver.diagEngine);
    if (!result.firstError) result.firstError = drivers.firstError;
    result.numErrors += drivers.numErrors;
    result.diagnostics += drivers.diagnostics;
    if (result.numErrors != 0) {
        result.unsupported = true;
        return result;
    }

    const auto queries = checkElaboratedDeclarations(*compilation);
    if (!result.firstError) result.firstError = queries.firstError;
    result.numErrors += queries.numErrors;
    result.diagnostics += queries.diagnostics;
    if (result.numErrors != 0) return result;
    if (visit) visit(*compilation);

    Lowerer lowerer(*compilation->getSourceManager(), *analysis, globalPrecision(*compilation),
                    options, compatibilityExtensions(driver));
    lowerer.setForeignRoutines(routines, options.foreignEnabled);
    try {
        lowerer.lower(compilation->getRoot());
        if (options.preservePorts && !lowerer.numErrors()) lowerer.preservePortSlots();
        result.topPorts = lowerer.topPorts(compilation->getRoot());
        for (const auto* top : compilation->getRoot().topInstances) {
            result.tops.emplace_back(top->name);
            result.topModules.push_back(topModule(*top));
        }
    } catch (const Unsupported&) {
        // Declaration discovery can stop before any procedure owns a catch.
        // The diagnostic is already recorded, including a low-stack stop.
        result.firstError = lowerer.firstError();
        result.diagnostics += lowerer.diagnostics();
        result.numWarnings += lowerer.numWarnings();
        result.numErrors += lowerer.numErrors();
        result.unsupported = true;
        return result;
    }
    result.firstError = lowerer.firstError();
    result.diagnostics += lowerer.diagnostics();
    result.numWarnings += lowerer.numWarnings();
    if (lowerer.numErrors() != 0) {
        result.numErrors += lowerer.numErrors();
        result.unsupported = true;
        return result;
    }
    lowerer.buildForeignReflection();
    // Reflection alone, as for what UVM reads and writes by name, needs no rows.
    if (options.foreignEnabled || options.dpiLibrary)
        lowerer.buildObjectModel(compilation->getRoot());
    else if (options.hdlAccess)
        lowerer.buildStructureTypes(compilation->getRoot());
    // The one gate of SIR (docs/notes/verified-design.md): the verifier,
    // activation scopes and pattern layouts, reported as before.
    auto design = lowerer.takeDesign();
    design.condXInstrumentation = options.condX;
    design.initValuesInstrumentation = options.initValues;
    auto outcome = sir::verifyDesign(std::move(design));
    for (const sir::VerifyError& e : outcome.errors) {
        if (!result.firstError)
            result.firstError.emplace(InputError{"SIR verifier: " + e.where + ": " + e.message});
        result.verifyErrors +=
            "kirimasim: internal error: SIR verifier: " + e.where + ": " + e.message + "\n";
    }
    result.verified = std::move(outcome.verified);
    result.success = result.verified.has_value();
    return result;
}

const sir::Design& CompileResult::design() const {
    if (!verified.has_value())
        throw std::logic_error("CompileResult::design() without a successful compile");
    return verified->design();
}

namespace {
/// What stands for the port's value in the assignment that slang makes of
/// an output connection, or null when `e` is not one.
const ast::Expression* outputValue(const ast::Expression& e) {
    if (e.kind != ast::ExpressionKind::Assignment) return nullptr;
    const ast::Expression* r = &e.as<ast::AssignmentExpression>().right();
    while (r->kind == ast::ExpressionKind::Conversion)
        r = &r->as<ast::ConversionExpression>().operand();
    return r->kind == ast::ExpressionKind::EmptyArgument ? r : nullptr;
}
}  // namespace

const ast::Expression* outputPlace(const ast::Expression* e) {
    return outputValue(*e) != nullptr ? &e->as<ast::AssignmentExpression>().left() : e;
}

const ast::Type* outputValueType(const ast::Expression& e) {
    const ast::Expression* value = outputValue(e);
    return value != nullptr ? value->type.get() : nullptr;
}

const ast::Symbol* selectedSymbol(const ast::Expression& e) {
    const auto* at = &e;
    while (true) {
        if (const auto* element = at->as_if<ast::ElementSelectExpression>())
            at = &element->value();
        else if (const auto* range = at->as_if<ast::RangeSelectExpression>())
            at = &range->value();
        else if (const auto* member = at->as_if<ast::MemberAccessExpression>())
            at = &member->value();
        else
            return namedSymbol(*at);
    }
}

const ast::Symbol* portSymbol(const ast::PortSymbol& port) {
    // Of a port declared in the header with an expression, "output .p(v[5:2])"
    // (23.2.2.2), slang gives the expression alone.
    if (port.internalSymbol != nullptr) return port.internalSymbol;
    const auto* e = port.getInternalExpr();
    return e != nullptr ? selectedSymbol(*e) : nullptr;
}

const ast::Expression* portPart(const ast::PortSymbol& port) {
    const auto* e = port.getInternalExpr();
    return e == nullptr || e->kind == ast::ExpressionKind::NamedValue ? nullptr : e;
}

const ast::Symbol* wholePortSymbol(const ast::PortSymbol& port) {
    return portPart(port) == nullptr ? portSymbol(port) : nullptr;
}

std::vector<const ast::PortSymbol*> connectedPorts(const ast::InstanceBodySymbol& body) {
    std::vector<const ast::PortSymbol*> ports;
    for (const ast::Symbol* port : body.getPortList())
        if (port->kind == ast::SymbolKind::Port)
            ports.push_back(&port->as<ast::PortSymbol>());
        else if (port->kind == ast::SymbolKind::MultiPort)
            ports.insert(ports.end(), port->as<ast::MultiPortSymbol>().ports.begin(),
                         port->as<ast::MultiPortSymbol>().ports.end());
    return ports;
}

}  // namespace kirimasim::front
