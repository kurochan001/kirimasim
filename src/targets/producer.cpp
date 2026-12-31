// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Statements and branch arms (code-1), toggles (code-2), logical terms (code-3) and FSMs (code-4),
// as the target table that kirimasim-unr reads (docs/notes/unr-targets-proposal.md). Everything
// outside the checked subset is refused, since a wrong condition could hide a reachable point.

#include "kirimasim/targets/targets.h"

#include <kirimasim/analysis/tables.h>
#include <slang/ast/ASTVisitor.h>
#include <slang/ast/Compilation.h>
#include <slang/ast/TimingControl.h>
#include <slang/ast/expressions/AssertionExpr.h>
#include <slang/ast/expressions/AssignmentExpressions.h>
#include <slang/ast/expressions/CallExpression.h>
#include <slang/ast/expressions/ConversionExpression.h>
#include <slang/ast/expressions/LiteralExpressions.h>
#include <slang/ast/expressions/MiscExpressions.h>
#include <slang/ast/expressions/OperatorExpressions.h>
#include <slang/ast/expressions/SelectExpressions.h>
#include <slang/ast/statements/ConditionalStatements.h>
#include <slang/ast/statements/MiscStatements.h>
#include <slang/ast/symbols/BlockSymbols.h>
#include <slang/ast/symbols/CompilationUnitSymbols.h>
#include <slang/ast/symbols/InstanceSymbols.h>
#include <slang/ast/symbols/MemberSymbols.h>
#include <slang/ast/symbols/ParameterSymbols.h>
#include <slang/ast/symbols/PortSymbols.h>
#include <slang/ast/symbols/VariableSymbols.h>
#include <slang/ast/types/AllTypes.h>
#include <slang/ast/types/NetType.h>
#include <slang/ast/types/Type.h>
#include <slang/diagnostics/Diagnostics.h>
#include <slang/diagnostics/LookupDiags.h>
#include <slang/syntax/SyntaxTree.h>
#include <slang/text/Json.h>
#include <slang/text/SourceManager.h>
#include <slang/util/VersionInfo.h>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace kirimasim::targets {
namespace {
using namespace slang;
using namespace slang::ast;
using std::string;
using std::string_view;

void require(bool ok, string_view reason) {
    if (!ok) throw std::runtime_error(string(reason));
}

// Compilation order, slang buffer ids and the coverage file list are
// independent. Index rows into our input list by the statement's buffer.
struct Inputs {
    std::span<const SourceFile> files;
    SourceManager source;
    std::map<BufferID, size_t> indices;

    explicit Inputs(std::span<const SourceFile> files) : files(files) {}

    bool multiple() const { return files.size() > 1; }

    string at(SourceLocation loc, string_view reason) const {
        if (!loc.valid() || !source.isFileLoc(loc)) return string(reason);
        string prefix;
        if (multiple() && indices.contains(loc.buffer()))
            prefix = string(files[indices.at(loc.buffer())].path) + ":";
        return prefix + std::to_string(source.getLineNumber(loc)) + ":" +
               std::to_string(source.getColumnNumber(loc)) + ": " + string(reason);
    }
};

template <class T> T needed(std::optional<T> value, string_view reason) {
    if (!value) throw std::runtime_error(string(reason));
    return *std::move(value);
}

void identifier(string_view name) {
    constexpr string_view first = "_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    require(!name.empty() && first.contains(name.front()) &&
                name.find_first_not_of(
                    "_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") ==
                    string_view::npos,
            "expected a simple identifier");
}

string digest(string_view text) {
    constexpr string_view hex = "0123456789abcdef";
    string result;
    for (auto byte : kirimasim::analysis::contentDigest(text)) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

// Share only the output. Each instance has its own symbol and driver sets.
struct Output {
    JsonWriter json;
    size_t count = 0;
};

// Conditions read the same pre-edge state as a cover property. Accept only
// pure expressions and nonblocking writes, including in sibling arms.
class Producer {
    const Inputs& inputsByFile;
    string_view clock;
    Measure measure;
    Options options;
    bool emitTargets = false;
    SourceLocation location;
    std::set<const Symbol*> ports;
    std::set<const Symbol*> writtenHere;
    std::map<const Symbol*, string> next;  // Values after the nonblocking updates of this edge.
    // P12 M5 subset: a single plain case on the register. Every write is a
    // known constant in one explicit item, or a hold. Arc order is numeric.
    struct Machine {
        std::set<uint64_t> states;
        std::set<uint64_t> written;
        std::set<std::pair<uint64_t, uint64_t>> arcs;
        std::optional<uint64_t> item;
        bool unsupported = false;
    };
    std::map<const Symbol*, Machine> machines;
    const Symbol* clockSymbol = nullptr;
    std::set<const Symbol*> signals;
    std::set<const Symbol*> inputs;
    std::set<const Symbol*> driven;
    using Symbols = std::set<const Symbol*>;
    using Sources =
        std::map<const Symbol*, Symbols>;  // The signals that each one is computed from.
    Sources sources;
    Symbols targets;   // Of the always_comb being read.
    Sources assigned;  // On this path of it. A target without an entry has its old value.
    std::map<string_view, string> defaults;
    Output& out;
    JsonWriter& json;
    string path;

    string qualified(string_view name) const {
        return path.empty() ? string(name) : path + "." + string(name);
    }

    void field(string_view key, string_view value) {
        json.writeProperty(key);
        json.writeValue(value);
    }

    void number(string_view key, uint64_t value) {
        json.writeProperty(key);
        json.writeValue(value);
    }

    struct Terms {
        string left;
        string right;
        string_view op;
    };

    string point(SourceLocation loc, string_view condition, string_view arm = {},
                 string_view parent = {}, size_t ordinal = 0, string_view reg = {},
                 const Terms* terms = nullptr, string_view initial = {}) {
        if (!emitTargets || (measure != Measure::Statements && reg.empty() && !terms)) return {};
        const auto& source = inputsByFile.source;
        require(loc.valid() && source.isFileLoc(loc), "statement has no file location");
        const auto line = source.getLineNumber(loc);
        const auto column = source.getColumnNumber(loc);
        const string place = std::to_string(line) + "_" + std::to_string(column);
        // A shared module has the same source location in every instance.
        // Number child labels in traversal order so long paths fit in an id.
        const string id = !path.empty() ? "c" + std::to_string(out.count)
                          : !reg.empty() || terms
                              ? (terms              ? "e"
                                 : !initial.empty() ? "f"
                                                    : "t") +
                                    place + "_" + std::to_string(ordinal)
                              : "s" + place + (arm.empty() ? "" : "_" + string(arm));
        require(condition.size() <= 1000, "target condition exceeds 1000 characters");
        json.startObject();
        field("id", id);
        field("kind", !initial.empty() ? "fsm"
                      : terms          ? "expression"
                      : !reg.empty()   ? "toggle"
                      : arm.empty()    ? "line"
                                       : "branch");
        if (!reg.empty()) field("signal", reg);
        if (!initial.empty()) field("initial", initial);
        if (terms) {
            field("left", terms->left);
            field("right", terms->right);
            field("operator", terms->op);
        }
        field("instance", path);
        if (inputsByFile.multiple()) {
            require(inputsByFile.indices.contains(loc.buffer()), "statement outside input files");
            number("source_index", inputsByFile.indices.at(loc.buffer()));
        }
        number("line", line);
        number("column", column);
        number("ordinal", ordinal);
        field("arm", arm);
        // An X-only or catch-all outcome is measured but has no binary target.
        if (!condition.empty()) field("condition", condition);
        if (!parent.empty()) field("parent", parent);
        json.endObject();
        ++out.count;
        return id;
    }

    // A named constant of this elaboration. UNR checks the parameter defaults
    // against the measured instance before using a parameterized table.
    static const ConstantValue* named(const Expression& expr) {
        if (expr.kind != ExpressionKind::NamedValue) return nullptr;
        const auto& symbol = expr.as<NamedValueExpression>().symbol;
        if (symbol.kind == SymbolKind::Parameter) return &symbol.as<ParameterSymbol>().getValue();
        return symbol.kind == SymbolKind::EnumValue ? &symbol.as<EnumValueSymbol>().getValue()
                                                    : nullptr;
    }

    static std::optional<SVInt> constant(const Expression& input) {
        const auto& expr = input.unwrapImplicitConversions();
        if (expr.kind == ExpressionKind::IntegerLiteral)
            return expr.as<IntegerLiteral>().getValue();
        if (const auto* value = named(expr); value && value->isInteger()) return value->integer();
        return std::nullopt;
    }

    // Whether this is a constant outside the table, where its width and sign do not matter.
    static bool known(const Expression& input) {
        const auto& expr = input.unwrapImplicitConversions();
        auto value = constant(expr);
        if (expr.kind == ExpressionKind::UnbasedUnsizedIntegerLiteral)
            value = expr.as<UnbasedUnsizedIntegerLiteral>().getValue();
        require(!value || !value->hasUnknown(), "expected a known constant");
        return value.has_value();
    }

    static string literal(const Expression& input) {
        const auto value = needed(constant(input), "expected an integer constant");
        constexpr string_view reason = "expected a known unsigned constant up to 64 bits";
        require(value.getBitWidth() <= 64 && !value.hasUnknown() && !value.isSigned(), reason);
        return std::to_string(value.getBitWidth()) + "'d" +
               std::to_string(needed(value.as<uint64_t>(), reason));
    }

    const Symbol* signal(const Expression& expr) const {
        require(expr.kind == ExpressionKind::NamedValue, "expected a named signal");
        const auto* symbol = &expr.as<NamedValueExpression>().symbol;
        require(signals.contains(symbol), "reference outside the top module");
        return symbol;
    }

    const Symbol* reference(const Expression& expr) const {
        const auto* symbol = signal(expr);
        require(!targets.contains(symbol) || assigned.contains(symbol),
                "always_comb reads a signal before it assigns it");
        return symbol;
    }

    // A constant index of a named vector. Outside the declared range it reads X.
    int32_t index(const Expression& vector, const Expression& selector) const {
        reference(vector);
        // Check that slang and the base type agree on the numbering of enum bits.
        const bool isEnum = vector.type->isEnum();
        const auto& type =
            isEnum ? vector.type->getCanonicalType().as<EnumType>().baseType.getCanonicalType()
                   : vector.type->getCanonicalType();
        require(!isEnum || type.getFixedRange() == vector.type->getFixedRange(),
                "enum bit range differs from its base type");
        constexpr string_view vectors = "expected a vector with constant indices";
        require(type.isPackedArray() && type.getArrayElementType()->isScalar(), vectors);
        const auto value = needed(constant(selector), vectors);
        constexpr string_view outside = "index outside the declared range";
        const auto bit = needed(value.hasUnknown() ? std::nullopt : value.as<int32_t>(), outside);
        require(bit >= 0 && type.getFixedRange().containsPoint(bit), outside);
        return bit;
    }

    // Keep the index as written, on the original declaration even in a child.
    string select(const ElementSelectExpression& expr) const {
        const auto bit = index(expr.value(), expr.selector());
        return qualified(reference(expr.value())->name) + "[" + std::to_string(bit) + "]";
    }

    string range(const RangeSelectExpression& expr) const {
        require(expr.getSelectionKind() == RangeSelectionKind::Simple, "expected a constant range");
        const auto left = index(expr.value(), expr.left());
        const auto right = index(expr.value(), expr.right());
        return qualified(reference(expr.value())->name) + "[" + std::to_string(left) + ":" +
               std::to_string(right) + "]";
    }

    static string_view reduction(UnaryOperator op) {
        switch (op) {
            case UnaryOperator::BitwiseAnd: return "&";
            case UnaryOperator::BitwiseOr: return "|";
            case UnaryOperator::BitwiseXor: return "^";
            case UnaryOperator::BitwiseNand: return "~&";
            case UnaryOperator::BitwiseNor: return "~|";
            case UnaryOperator::BitwiseXnor: return "~^";
            default: return {};
        }
    }

    static string_view comparison(BinaryOperator op) {
        switch (op) {
            case BinaryOperator::Equality: return " == ";
            case BinaryOperator::Inequality: return " != ";
            case BinaryOperator::LessThan: return " < ";
            case BinaryOperator::LessThanEqual: return " <= ";
            case BinaryOperator::GreaterThan: return " > ";
            case BinaryOperator::GreaterThanEqual: return " >= ";
            default: return {};
        }
    }

    static string_view bitwise(BinaryOperator op) {
        switch (op) {
            case BinaryOperator::BinaryAnd: return " & ";
            case BinaryOperator::BinaryOr: return " | ";
            case BinaryOperator::BinaryXor: return " ^ ";
            default: return {};
        }
    }

    // The width before the context widens it. slang widens a bitwise operator
    // itself, not only its operands, so its own type can hide a mismatch:
    // ~en == 2'd1 inverts two bits.
    static bitwidth_t width(const Expression& input) {
        const auto& expr = input.unwrapImplicitConversions();
        if (expr.kind == ExpressionKind::UnaryOp) {
            const auto& u = expr.as<UnaryExpression>();
            if (u.op == UnaryOperator::BitwiseNot) return width(u.operand());
        }
        if (expr.kind == ExpressionKind::BinaryOp) {
            const auto& b = expr.as<BinaryExpression>();
            if (!bitwise(b.op).empty()) return std::max(width(b.left()), width(b.right()));
        }
        return expr.type->getBitWidth();
    }

    // A number beside another value, as wide as that value. This is for '0 and
    // '1, and for a number of 32 bits, as one without a size has, if it fits.
    // The wider context must not widen an operator on the other side: ~en == 0
    // inverts 32 bits.
    static std::optional<string> sized(const Expression& input, const Expression& other) {
        const auto& expr = input.unwrapImplicitConversions();
        auto number = constant(expr);
        if (expr.kind == ExpressionKind::UnbasedUnsizedIntegerLiteral)
            number = expr.as<UnbasedUnsizedIntegerLiteral>().getValue();
        else if (number && number->getBitWidth() != 32)
            return std::nullopt;
        const auto size = width(other);
        if (!number || number->hasUnknown() || (number->isSigned() && number->isNegative()) ||
            number->getActiveBits() > size ||
            other.unwrapImplicitConversions().type->getBitWidth() != size)
            return std::nullopt;
        number->setSigned(false);
        return std::to_string(size) + "'d" +
               std::to_string(needed(number->as<uint64_t>(), "constant wider than 64 bits"));
    }

    string compare(const Expression& left, string_view op, const Expression& right) const {
        const auto first = sized(left, right);
        const auto second = sized(right, left);
        require(first || second || width(left) == width(right),
                "a comparison requires matching widths");
        return "(" + (first ? *first : expression(left)) + string(op) +
               (second ? *second : expression(right)) + ")";
    }

    string expression(const Expression& input) const {
        const auto& expr = input.unwrapImplicitConversions();
        using K = ExpressionKind;
        // A ?: in an if condition keeps its four-state merge there. It
        // contributes no decision monitor of its own. Avoid implicit widening.
        if (expr.kind == K::ConditionalOp && options.skipConditional) {
            const auto& c = expr.as<ConditionalExpression>();
            require(c.conditions.size() == 1 && !c.conditions.front().pattern,
                    "expected an ordinary ?:");
            require(width(c.left()) == width(c.right()) &&
                        width(c.left()) == expr.type->getBitWidth() && !expr.type->isSigned(),
                    "expected matching unsigned widths in a conditional expression");
            return "(" + expression(*c.conditions.front().expr) + " ? " + expression(c.left()) +
                   " : " + expression(c.right()) + ")";
        }
        if (expr.kind == K::IntegerLiteral || named(expr)) return literal(expr);
        if (expr.kind == K::NamedValue) {
            const auto* signal = reference(expr);
            require(signal != clockSymbol, "clock used as data");
            return qualified(signal->name);
        }
        if (expr.kind == K::ElementSelect) return select(expr.as<ElementSelectExpression>());
        if (expr.kind == K::RangeSelect) return range(expr.as<RangeSelectExpression>());
        if (expr.kind == K::UnaryOp) {
            const auto& u = expr.as<UnaryExpression>();
            if (u.op == UnaryOperator::LogicalNot) return "!(" + expression(u.operand()) + ")";
            if (u.op == UnaryOperator::BitwiseNot) {
                require(width(u.operand()) == expr.type->getBitWidth(),
                        "a bitwise operand would be widened");
                return "~(" + expression(u.operand()) + ")";
            }
            if (const auto op = reduction(u.op); !op.empty())
                return string(op) + "(" + expression(u.operand()) + ")";
        }
        if (expr.kind == K::BinaryOp) {
            const auto& b = expr.as<BinaryExpression>();
            if (const auto op = comparison(b.op); !op.empty())
                return compare(b.left(), op, b.right());
            if (b.op == BinaryOperator::LogicalAnd || b.op == BinaryOperator::LogicalOr)
                return "(" + expression(b.left()) +
                       (b.op == BinaryOperator::LogicalAnd ? " && " : " || ") +
                       expression(b.right()) + ")";
            if (const auto op = bitwise(b.op); !op.empty()) {
                require(width(b.left()) == width(b.right()) &&
                            width(b.left()) == expr.type->getBitWidth(),
                        "bitwise operators require matching widths without widening");
                return "(" + expression(b.left()) + string(op) + expression(b.right()) + ")";
            }
        }
        throw std::runtime_error("unsupported expression in always_ff");
    }

    // The operators that make no X from known values, unlike a division by zero.
    static bool total(BinaryOperator op) {
        using O = BinaryOperator;
        switch (op) {
            case O::Add:
            case O::Subtract:
            case O::Multiply:
            case O::BinaryAnd:
            case O::BinaryOr:
            case O::BinaryXor:
            case O::BinaryXnor:
            case O::Equality:
            case O::Inequality:
            case O::GreaterThanEqual:
            case O::GreaterThan:
            case O::LessThanEqual:
            case O::LessThan:
            case O::LogicalAnd:
            case O::LogicalOr:
            case O::LogicalShiftLeft:
            case O::LogicalShiftRight:
            case O::ArithmeticShiftLeft:
            case O::ArithmeticShiftRight: return true;
            default: return false;
        }
    }

    // Validate expressions that the table does not reproduce. Only sampled
    // properties can read history. They cannot write a design signal.
    enum class Use { Statement, Combinational, Property };

    void value(const Expression& input, Use use = Use::Statement) const {
        const auto& expr = input.unwrapImplicitConversions();
        using K = ExpressionKind;
        if (known(expr)) return;
        switch (expr.kind) {
            case K::NamedValue: expression(expr); return;
            case K::ElementSelect: select(expr.as<ElementSelectExpression>()); return;
            case K::RangeSelect: range(expr.as<RangeSelectExpression>()); return;
            case K::Conversion:
                require(expr.type->isIntegral(), "expected an integral cast");
                return value(expr.as<ConversionExpression>().operand(), use);
            case K::Concatenation:
                for (const auto* operand : expr.as<ConcatenationExpression>().operands())
                    value(*operand, use);
                return;
            case K::Replication:  // The count is a constant.
                return value(expr.as<ReplicationExpression>().concat(), use);
            case K::UnaryOp: {
                const auto& u = expr.as<UnaryExpression>();
                using O = UnaryOperator;
                require(u.op != O::Preincrement && u.op != O::Predecrement &&
                            u.op != O::Postincrement && u.op != O::Postdecrement,
                        "expected an operator without an effect");
                return value(u.operand(), use);
            }
            case K::BinaryOp: {
                const auto& b = expr.as<BinaryExpression>();
                require(total(b.op), "unsupported operator in an assignment");
                value(b.left(), use);
                return value(b.right(), use);
            }
            case K::Call: {
                const auto& call = expr.as<CallExpression>();
                const auto name = call.getSubroutineName();
                const auto args = call.arguments();
                require(use == Use::Property && call.isSystemCall() &&
                            (name == "$past" || name == "$rose" || name == "$fell" ||
                             name == "$stable" || name == "$changed" || name == "$sampled") &&
                            (args.size() == 1 ||
                             (name == "$past" && args.size() == 2 && known(*args[1]))),
                        "unsupported call or sampling clock");
                return value(*args[0], use);
            }
            case K::ConditionalOp: {
                // P12 can count both arms for an unknown selector. The enclosing
                // statement still has a clocked target. Validate every operand
                // for effects even when we emit no arm for the expression.
                require(use != Use::Statement || options.skipConditional,
                        "the simulator counts the arms of ?: in a statement (use "
                        "--skip-conditional to omit them)");
                const auto& c = expr.as<ConditionalExpression>();
                for (const auto& condition : c.conditions) {
                    require(!condition.pattern, "expected an ordinary ?:");
                    value(*condition.expr, use);
                }
                value(c.left(), use);
                return value(c.right(), use);
            }
            default: throw std::runtime_error("unsupported expression in an assignment");
        }
    }

    static void ordinary(const CaseStatement& branch) {
        require(branch.condition == CaseStatementCondition::Normal &&
                    branch.check == UniquePriorityCheck::None && !branch.items.empty(),
                "expected an ordinary case with explicit items");
    }

    static const Expression& ordinary(const ConditionalStatement& branch) {
        require(branch.conditions.size() == 1 && !branch.conditions[0].pattern &&
                    branch.check == UniquePriorityCheck::None,
                "expected an ordinary if");
        return *branch.conditions[0].expr;
    }

    static const Statement& plain(const BlockStatement& block) {
        require(block.blockKind == StatementBlockKind::Sequential && !block.blockSymbol,
                "expected an unnamed sequential block");
        return block.body;
    }

    void cases(const CaseStatement& branch, const string& guard, SourceLocation loc) {
        ordinary(branch);
        const auto& selector = branch.expr.unwrapImplicitConversions();
        const string name = expression(selector);
        Machine* machine = nullptr;
        if (measure == Measure::Fsm && selector.kind == ExpressionKind::NamedValue) {
            machine = &machines[signal(selector)];
            if (!machine->states.empty()) machine->unsupported = true;
        }
        std::set<string> values;
        string any;
        size_t index = 0;
        for (const auto& item : branch.items) {
            require(item.expressions.size() == 1, "expected one literal per case item");
            const auto& expr = item.expressions.front()->unwrapImplicitConversions();
            const auto number = sized(expr, selector);
            require(number || width(expr) == width(selector), "case item width mismatch");
            const auto value = number ? *number : literal(expr);
            require(values.insert(value).second, "duplicate case item");
            string match = "(" + name;
            match += measure == Measure::Fsm ? " === " : " == ";
            match += value;
            match += ')';
            if (!any.empty()) any += " || ";
            any += match;
            string condition = "(" + guard;
            condition += ") && ";
            condition += match;
            const auto id = point(loc, condition, std::to_string(index), "", index);
            if (machine) {
                machine->item = stateValue(expr, width(selector));
                if (machine->item)
                    machine->states.insert(*machine->item);
                else
                    machine->unsupported = true;
            }
            statement(*item.stmt, condition, id);
            if (machine) machine->item.reset();
            ++index;
        }
        // kirimasim records the no-match arm even without a written default.
        const auto fallback = "(" + guard + ") && !(" + any + ")";
        const auto id = point(loc, fallback, "default", "", index);
        if (branch.defaultCase) statement(*branch.defaultCase, fallback, id);
    }

    static std::optional<uint64_t> stateValue(const Expression& input, uint64_t bits) {
        const auto n = constant(input);
        if (!n || n->hasUnknown() || (n->isSigned() && n->isNegative()) ||
            n->getActiveBits() > bits)
            return std::nullopt;
        return n->as<uint64_t>();
    }

    void stateWrite(const Symbol* target, const AssignmentExpression& a, const string& guard) {
        if (ports.contains(target)) return;
        auto& machine = machines[target];
        const auto& rhs = a.right().unwrapImplicitConversions();
        const bool hold = rhs.kind == ExpressionKind::NamedValue &&
                          &rhs.as<NamedValueExpression>().symbol == target;
        if (!hold) {
            const auto dest = stateValue(rhs, width(a.left()));
            if (!machine.item || !dest) {
                machine.unsupported = true;
                return;
            }
            machine.written.insert(*dest);
            if (*machine.item != *dest) machine.arcs.emplace(*machine.item, *dest);
        }
        update(target, a, guard);
    }

    void fsm(const Symbol& target, const string& after) {
        const auto& machine = machines.at(&target);
        const auto& symbol = target.as<ValueSymbol>();
        const auto& type = symbol.getType();
        if (machine.unsupported || type.isEnum() || !symbol.getInitializer() ||
            machine.written.size() < 2 || !std::ranges::includes(machine.states, machine.written))
            return;
        const auto bits = type.getBitWidth();
        const auto start = stateValue(*symbol.getInitializer(), bits);
        if (!start || !machine.states.contains(*start)) return;
        const auto literal = [bits](uint64_t n) {
            return std::to_string(bits) + "'d" + std::to_string(n);
        };
        size_t ordinal = 0;
        const auto emit = [&](const string& arm, const string& condition = {}) {
            point(target.location, condition, arm, {}, ordinal++, target.name, nullptr,
                  literal(*start));
        };
        const auto arrives = [&](uint64_t n) { return "((" + after + ") == " + literal(n) + ")"; };
        const string q(target.name);
        for (const auto n : machine.states)
            emit("state@" + std::to_string(n),
                 "(" + q + " != " + literal(n) + ") && " + arrives(n));
        if (bits >= 64 || machine.states.size() < (uint64_t{1} << bits)) emit("state@other");
        emit("state@unknown");
        for (const auto& [from, to] : machine.arcs)
            emit("arc@" + std::to_string(from) + "-" + std::to_string(to),
                 "(" + q + " == " + literal(from) + ") && " + arrives(to));
        emit("arc@other");
    }

    // Capture just the low bits of a counter update. Addition and subtraction
    // preserve these bits if we size a fitting unsized constant to the register.
    string updateValue(const Expression& left, const Expression& right) const {
        if (const auto number = sized(right, left)) return *number;
        const auto& expr = right.unwrapImplicitConversions();
        if (expr.kind == ExpressionKind::BinaryOp) {
            const auto& b = expr.as<BinaryExpression>();
            if (b.op == BinaryOperator::Add || b.op == BinaryOperator::Subtract) {
                const auto operand = [&](const Expression& input) {
                    if (const auto number = sized(input, left)) return *number;
                    require(width(input) == width(left), "counter operand width mismatch");
                    return expression(input);
                };
                return "(" + operand(b.left()) + (b.op == BinaryOperator::Add ? " + " : " - ") +
                       operand(b.right()) + ")";
            }
        }
        require(width(expr) == width(left) && !expr.type->isSigned(),
                "expected an unsigned update of the register width");
        return expression(expr);
    }

    // Each RHS and guard reads the pre-edge state. The last enabled
    // nonblocking assignment in a process wins. A missing update holds.
    void update(const Symbol* target, const AssignmentExpression& a, const string& guard) {
        if (ports.contains(target)) return;
        const string rhs = updateValue(a.left(), a.right());
        auto& after = next.try_emplace(target, target->name).first->second;
        after = guard == "1'b1" ? rhs : "((" + guard + ") ? (" + rhs + ") : (" + after + "))";
        require(after.size() <= 1000, "register update exceeds the condition length limit");
    }

    void toggles(const Symbol& target, const string& after) {
        const auto width = target.as<ValueSymbol>().getType().getBitWidth();
        for (size_t i = 0; i < width; ++i) {
            const auto offset = std::to_string(i);
            // The simulator numbers by distance from the LSB even for [0:N].
            const auto bit = [&](string_view value) {
                return "(((" + string(value) + ") >> " + offset + ") & 1'b1)";
            };
            const auto before = bit(target.name);
            const auto now = bit(after);
            string rise = "!" + before;
            rise += " && ";
            rise += now;
            string fall = before;
            fall += " && !";
            fall += now;
            point(target.location, rise, "rise@" + offset, {}, 2 * i, target.name);
            point(target.location, fall, "fall@" + offset, {}, 2 * i + 1, target.name);
        }
    }

    // The measured terms of a single && or ||. A leading ! belongs to the
    // operator tree, not the term. A constant has no measured rows (P12 M4).
    bool dynamicTerm(const Expression& input) const {
        const auto& expr = input.unwrapImplicitConversions();
        if (!input.type->isFourState()) return false;
        if (const auto* u = expr.as_if<UnaryExpression>(); u && u->op == UnaryOperator::LogicalNot)
            return false;
        if (const auto* b = expr.as_if<BinaryExpression>();
            b && (b->op == BinaryOperator::LogicalAnd || b->op == BinaryOperator::LogicalOr))
            return false;
        bool dynamic = false;
        expr.visit(makeVisitor([&](auto&, const NamedValueExpression& named) {
            if (signals.contains(&named.symbol)) dynamic = true;
        }));
        return dynamic;
    }

    // Only expressions evaluated exactly once at each edge. Neither the
    // action of a conditional nor a combinational process has this property.
    void logical(const Expression& input, const string& guard) {
        if (measure != Measure::Expressions || guard != "1'b1") return;
        const auto* bin = input.unwrapImplicitConversions().as_if<BinaryExpression>();
        if (!bin) return;
        const bool both = bin->op == BinaryOperator::LogicalAnd;
        if ((!both && bin->op != BinaryOperator::LogicalOr) || !dynamicTerm(bin->left()) ||
            !dynamicTerm(bin->right()))
            return;
        const Terms terms{expression(bin->left()), expression(bin->right()), both ? "&&" : "||"};
        const string a = "(" + terms.left + ")";
        const string b = "(" + terms.right + ")";
        const string skip = both ? "!" + a : a;
        const string agree = both ? a + " && " + b : "!" + a + " && !" + b;
        const string masked = both ? a + " && !" + b : "!" + a + " && " + b;
        size_t ordinal = 0;
        const auto emit = [&](string_view arm, string_view condition) {
            point(bin->sourceRange.start(), condition, arm, {}, ordinal++, {}, &terms);
        };
        // A short-circuiting left term always decides. The right term can
        // be masked by an unknown left term, but only in four-state runs.
        emit("true@0", both ? agree : skip);
        emit("false@0", both ? skip : agree);
        emit("true-masked@0", both ? masked : "1'b0");
        emit("false-masked@0", both ? "1'b0" : masked);
        emit("unknown@0", {});
        emit("true@1", both ? agree : masked);
        emit("false@1", both ? masked : agree);
        emit("true-masked@1", both ? "" : "1'b0");
        emit("false-masked@1", both ? "1'b0" : "");
        emit("unknown@1", {});
        emit("skipped@1", skip);
    }

    void statement(const Statement& stmt, const string& guard, const string& parent) {
        using K = StatementKind;
        if (stmt.kind == K::List) {
            for (auto* child : stmt.as<StatementList>().list)
                statement(*child, guard, parent);
            return;
        }
        if (stmt.kind == K::Block)
            return statement(plain(stmt.as<BlockStatement>()), guard, parent);
        if (stmt.kind == K::Empty) return;
        auto loc = stmt.sourceRange.start();
        location = loc;
        point(loc, guard, "", parent);
        if (stmt.kind == K::ExpressionStatement) {
            const auto& expr = stmt.as<ExpressionStatement>().expr;
            require(expr.kind == ExpressionKind::Assignment, "expected a nonblocking assignment");
            const auto& a = expr.as<AssignmentExpression>();
            require(a.isNonBlocking() && !a.timingControl && !a.isCompound(),
                    "expected an undelayed nonblocking assignment");
            const auto* target = signal(a.left());
            require(!inputs.contains(target), "cannot assign an input");
            require(!driven.contains(target), "expected one driver of an assigned signal");
            writtenHere.insert(target);
            value(a.right());
            logical(a.right(), guard);
            if (measure == Measure::Toggles) update(target, a, guard);
            if (measure == Measure::Fsm) stateWrite(target, a, guard);
            return;
        }
        if (stmt.kind == K::Case) return cases(stmt.as<CaseStatement>(), guard, loc);
        require(stmt.kind == K::Conditional, "expected an if, case or nonblocking assignment");
        const auto& branch = stmt.as<ConditionalStatement>();
        const auto& predicate = ordinary(branch);
        logical(predicate, guard);
        string decision = expression(predicate);
        // A procedural if takes the else arm on X or Z. M5 counts the
        // settled update, so merging the two destinations on X is wrong.
        if (measure == Measure::Fsm) decision = "(!(!(" + decision + ")) === 1'b1)";
        const auto yes = "(" + guard + ") && (" + decision + ")";
        const auto no = "(" + guard + ") && !(" + decision + ")";
        const auto thenId = point(loc, yes, "true");
        const auto elseId = point(loc, no, "false", "", 1);
        statement(branch.ifTrue, yes, thenId);
        if (branch.ifFalse) statement(*branch.ifFalse, no, elseId);
    }

    void clockEvent(const TimingControl& timing) const {
        require(timing.kind == TimingControlKind::SignalEvent, "expected one clock event");
        const auto& event = timing.as<SignalEventControl>();
        require(event.edge == EdgeKind::PosEdge && !event.iffCondition &&
                    reference(event.expr) == clockSymbol,
                "expected posedge of the requested clock");
    }

    // Concurrent properties have no procedural code points (P12). Preserve
    // them in the DUT, including the assumptions the checker must inventory.
    // Only accept observers whose evaluation cannot write the design.
    void sampleTerm(const AssertionExpr& expr) const {
        constexpr string_view reason = "expected a single sample without repetition or match items";
        require(expr.kind == AssertionExprKind::Simple, reason);
        const auto& term = expr.as<SimpleAssertionExpr>();
        require(!term.repetition, reason);
        value(term.expr, options.withProperties ? Use::Property : Use::Statement);
    }

    void observer(const Statement& body) const {
        const auto& stmt =
            body.kind == StatementKind::Block ? body.as<BlockStatement>().body : body;
        require(stmt.kind == StatementKind::ConcurrentAssertion, "expected a concurrent property");
        const auto& prop = stmt.as<ConcurrentAssertionStatement>();
        const auto kind = prop.assertionKind;
        require(kind == AssertionKind::CoverProperty ||
                    (options.withProperties &&
                     (kind == AssertionKind::Assert || kind == AssertionKind::Assume)),
                "expected cover property (use --with-properties for assert and assume)");
        require(!prop.ifFalse && (!prop.ifTrue || prop.ifTrue->kind == StatementKind::Empty),
                "property actions are unsupported");
        require(prop.propertySpec.kind == AssertionExprKind::Clocking,
                "expected an explicit property clock");
        const auto& sampled = prop.propertySpec.as<ClockingAssertionExpr>();
        clockEvent(sampled.clocking);
        const auto* expr = &sampled.expr;
        if (options.withProperties && expr->kind == AssertionExprKind::DisableIff) {
            const auto& disabled = expr->as<DisableIffAssertionExpr>();
            value(disabled.condition, Use::Combinational);
            expr = &disabled.expr;
        }
        if (options.withProperties && expr->kind == AssertionExprKind::Binary) {
            const auto& binary = expr->as<BinaryAssertionExpr>();
            using O = BinaryAssertionOperator;
            require(binary.op == O::OverlappedImplication ||
                        binary.op == O::NonOverlappedImplication,
                    "expected |-> or |=> between single samples");
            sampleTerm(binary.left);
            sampleTerm(binary.right);
        } else
            sampleTerm(*expr);
    }

    void process(const ProceduralBlockSymbol& proc) {
        const auto& body = proc.getBody();
        location = body.sourceRange.start();
        if (proc.isFromAssertion) return observer(body);
        require(proc.procedureKind == ProceduralBlockKind::AlwaysFF &&
                    body.kind == StatementKind::Timed,
                "expected always_ff with one event");
        const auto& timed = body.as<TimedStatement>();
        clockEvent(timed.timing);
        statement(timed.stmt, "1'b1", "");
        // No register may get its next value from two processes.
        driven.insert(writtenHere.begin(), writtenHere.end());
        writtenHere.clear();
    }

    // The one driver of a signal that is a function of others.
    void drive(const Symbol* target) {
        require(!inputs.contains(target), "cannot assign an input");
        // An initializer on a variable is an extra writer. On a net it is
        // itself a continuous driver, registered below just like assign.
        require(driven.insert(target).second && (target->kind == SymbolKind::Net ||
                                                 !target->as<ValueSymbol>().getInitializer()),
                "expected one driver of an assigned signal");
    }

    // What a value depends on, through the values assigned before it on this path.
    void read(const Expression& expr, Symbols& from) const {
        expr.visit(makeVisitor([&](auto&, const NamedValueExpression& named) {
            const auto earlier = assigned.find(&named.symbol);
            if (earlier == assigned.end())
                from.insert(&named.symbol);
            else
                from.insert(earlier->second.begin(), earlier->second.end());
        }));
    }

    // Follow every path. A signal that one of them leaves unassigned is a latch.
    void combinational(const Statement& stmt, Symbols from) {
        using K = StatementKind;
        location = stmt.sourceRange.start();
        if (stmt.kind == K::Empty) return;
        if (stmt.kind == K::List) {
            for (auto* child : stmt.as<StatementList>().list)
                combinational(*child, from);
            return;
        }
        if (stmt.kind == K::Block)
            return combinational(plain(stmt.as<BlockStatement>()), std::move(from));
        if (stmt.kind == K::ExpressionStatement) {
            const auto& expr = stmt.as<ExpressionStatement>().expr;
            require(expr.kind == ExpressionKind::Assignment, "expected a blocking assignment");
            const auto& a = expr.as<AssignmentExpression>();
            require(a.isBlocking() && !a.timingControl && !a.isCompound(),
                    "expected an undelayed blocking assignment");
            value(a.right(), Use::Combinational);
            read(a.right(), from);
            assigned[signal(a.left())] = std::move(from);
            return;
        }
        const auto decide = [&](const Expression& expr) {
            value(expr, Use::Combinational);
            read(expr, from);
        };
        std::vector<const Statement*> arms;
        if (stmt.kind == K::Conditional) {
            const auto& branch = stmt.as<ConditionalStatement>();
            decide(ordinary(branch));
            arms = {&branch.ifTrue, branch.ifFalse};
        } else {
            require(stmt.kind == K::Case, "expected an if, case or blocking assignment");
            const auto& branch = stmt.as<CaseStatement>();
            ordinary(branch);
            decide(branch.expr);
            for (const auto& item : branch.items) {
                for (const auto* expr : item.expressions)
                    decide(*expr);
                arms.push_back(item.stmt);
            }
            arms.push_back(branch.defaultCase);  // X matches no item, whatever the items are.
        }
        const auto before = assigned;
        std::optional<Sources> after;  // Only what every arm has assigned.
        for (const auto* arm : arms) {
            assigned = before;
            if (arm) combinational(*arm, from);
            if (after)
                std::erase_if(*after,
                              [&](const auto& entry) { return !assigned.contains(entry.first); });
            else
                after = assigned;
            for (auto& [target, all] : *after)
                all.insert(assigned.at(target).begin(), assigned.at(target).end());
        }
        assigned = needed(std::move(after), "a decision without arms");
    }

    // kirimasim counts these statements each time a value changes, not once
    // per clock, so they have no target. The conditions can read the result.
    void combinational(const ProceduralBlockSymbol& proc) {
        const auto& body = proc.getBody();
        body.visit(makeVisitor(
            [&](auto&, const AssignmentExpression& a) { targets.insert(signal(a.left())); }));
        for (const auto* target : targets)
            drive(target);
        combinational(body, {});
        require(assigned.size() == targets.size(),
                "always_comb does not assign a signal on every path");
        sources.merge(assigned);
        targets.clear();
        assigned.clear();
    }

    // A checker can simplify a loop away while the simulator keeps its first
    // X: with a = b ^ b ^ en and b = a, it finds a == en.
    void acyclic() {
        while (!sources.empty()) {
            if (std::erase_if(sources, [&](const auto& entry) {
                    return std::ranges::none_of(entry.second,
                                                [&](auto* from) { return sources.contains(from); });
                }))
                continue;
            // Report the first signal that depends on a cycle in source
            // order, independent of the addresses of the elaborated symbols.
            for (const auto& [node, _] : sources)
                if (!location.valid() || node->location < location) location = node->location;
            throw std::runtime_error("signal depends on a combinational loop");
        }
    }

    // Net declaration assignments and explicit continuous assignments have
    // the same restrictions, including cycles that cross between the two.
    void continuousDriver(const Symbol* target) {
        if (target->kind == SymbolKind::Net) {
            const auto& net = target->as<NetSymbol>();
            const auto [strength0, strength1] = net.getDriveStrength();
            require(net.netType.netKind == NetType::Wire && !net.getDelay() && !strength0 &&
                        !strength1,
                    "expected a wire without delay or strength");
        }
        drive(target);
    }

    void continuous(const Symbol* target, const Expression& rhs) {
        continuousDriver(target);
        value(rhs, Use::Combinational);
        read(rhs, sources[target]);
    }

    // kirimasim measures nothing here, but the conditions can read the target.
    void assign(const ContinuousAssignSymbol& symbol) {
        const auto [strength0, strength1] = symbol.getDriveStrength();
        const auto& expr = symbol.getAssignment();
        require(!symbol.getDelay() && !strength0 && !strength1 &&
                    expr.kind == ExpressionKind::Assignment,
                "expected an assign without delay or strength");
        const auto& a = expr.as<AssignmentExpression>();
        continuous(signal(a.left()), a.right());
    }

    void declare(const Symbol& symbol) {
        using K = SymbolKind;
        // The corresponding procedure checks the body, including a cover label.
        if (symbol.kind == K::ProceduralBlock || symbol.kind == K::ContinuousAssign ||
            symbol.kind == K::StatementBlock)
            return;
        identifier(symbol.name);
        if (symbol.kind == K::Instance) {
            require((options.topOnly || options.withChildren) &&
                        symbol.as<InstanceSymbol>().isModule(),
                    "expected a module instance with --top-only or --with-children");
            return;
        }
        if (symbol.kind == K::Parameter) {
            const auto& param = symbol.as<ParameterSymbol>();
            if (param.isLocalParam()) return;
            const auto& value = param.getValue();
            require(!param.isOverridden() && !param.isImplicitString({}) && value.isInteger() &&
                        !value.integer().hasUnknown() && value.integer().getBitWidth() <= 64,
                    "expected an integral parameter with a known default up to 64 bits");
            const auto& bits = value.integer();
            auto& binary = defaults[symbol.name];
            for (auto i = bits.getBitWidth(); i > 0; --i)
                binary += static_cast<bool>(bits[static_cast<int32_t>(i - 1)]) ? '1' : '0';
            return;
        }
        if (symbol.kind == K::Port) {
            const auto& port = symbol.as<PortSymbol>();
            require(port.internalSymbol && port.internalSymbol->name == port.name &&
                        (port.direction == ArgumentDirection::In ||
                         port.direction == ArgumentDirection::Out),
                    "expected a simple input or output");
            ports.insert(port.internalSymbol);
            if (port.direction == ArgumentDirection::In) {
                inputs.insert(port.internalSymbol);
                if (port.name == clock) clockSymbol = port.internalSymbol;
            }
            return;
        }
        // The names of an enum, and types. The signals below are checked whatever the name of their
        // type.
        if (symbol.kind == K::TypeAlias ||
            (symbol.kind == K::TransparentMember &&
             symbol.as<TransparentMemberSymbol>().wrapped.kind == K::EnumValue))
            return;
        require(symbol.kind == K::Variable || symbol.kind == K::Net, "unsupported module member");
        const auto& signal = symbol.as<ValueSymbol>();
        const auto& type = signal.getType();
        // A replay can cast the bits to a named enum visible in the same
        // compilation unit. An anonymous or module-local type is not visible.
        if (type.isEnum() && inputs.contains(&symbol)) {
            require(symbol.name != clock && type.isAlias() && type.getParentScope() &&
                        type.getParentScope()->asSymbol().kind == K::CompilationUnit,
                    "expected an enum input with a compilation-unit typedef");
            identifier(type.name);
        }
        require((type.isScalar() || type.isPackedArray() || type.isEnum()) && type.isFourState() &&
                    !type.isSigned() && type.getBitWidth() <= 64,
                "expected unsigned four-state signals up to 64 bits");
        if (symbol.name == clock) require(type.isScalar(), "expected a scalar clock");
        if (symbol.kind == K::Variable && signal.getInitializer())
            require(known(*signal.getInitializer()), "expected a constant initial value");
        signals.insert(&symbol);
    }

    void declarations(const InstanceSymbol& instance) {
        for (const auto& member : instance.body.members()) {
            location = member.location;
            declare(member);
        }
        location = {};
    }

    // Each elaborated instance has its own symbols, drivers and clock.
    // Join its dependency graph at the ports so a cycle spanning modules
    // is caught by the same check as one inside the parent. Register writes
    // add no combinational edge. Never synthesize a free value for an output.
    void child(const InstanceSymbol& instance) {
        Producer nested(inputsByFile, clock, measure, options, out);
        if (options.withChildren) {
            nested.path = qualified(instance.name);
            require(nested.path.size() <= 1000, "instance path exceeds 1000 characters");
            nested.emitTargets = true;
        }
        try {
            nested.declarations(instance);
            nested.body(instance);
        } catch (const std::runtime_error&) {
            if (nested.location.valid()) location = nested.location;
            throw;
        }
        sources.merge(nested.sources);
        require(nested.sources.empty(), "ambiguous child instance");
        for (auto* member : instance.body.getPortList()) {
            require(member->kind == SymbolKind::Port, "expected a simple child port");
            const auto& port = member->as<PortSymbol>();
            const auto* binding = instance.getPortConnection(port);
            const auto* expr = binding ? binding->getExpression() : nullptr;
            const auto* inner = port.internalSymbol;
            require(expr && inner && nested.signals.contains(inner) && !port.hasInitializer(),
                    "expected a connected child port without a default");
            if (port.direction == ArgumentDirection::In) {
                const auto& input = expr->unwrapImplicitConversions();
                require(input.type->getBitWidth() == port.getType().getBitWidth(),
                        "child input width mismatch");
                if (inner == nested.clockSymbol)
                    require(clockSymbol && signal(input) == clockSymbol, "child clock mismatch");
                else
                    value(input, Use::Combinational);
                read(input, sources[inner]);
            } else {
                require(port.direction == ArgumentDirection::Out &&
                            expr->kind == ExpressionKind::Assignment &&
                            nested.driven.contains(inner),
                        "expected a driven child output");
                const auto& output = expr->as<AssignmentExpression>().left();
                require(output.type->getBitWidth() == port.getType().getBitWidth(),
                        "child output width mismatch");
                const auto* target = signal(output);
                continuousDriver(target);
                sources[target].insert(inner);
            }
        }
    }

    void body(const InstanceSymbol& instance) {
        for (const auto& member : instance.body.members()) {
            location = member.location;
            if (member.kind == SymbolKind::Instance)
                child(member.as<InstanceSymbol>());
            else if (member.kind == SymbolKind::ContinuousAssign)
                assign(member.as<ContinuousAssignSymbol>());
            else if (member.kind == SymbolKind::Net) {
                if (const auto* init = member.as<NetSymbol>().getInitializer())
                    continuous(&member, *init);
            }
        }
        const auto processes = instance.body.membersOfType<ProceduralBlockSymbol>();
        const auto isComb = [](const auto& p) {
            return p.procedureKind == ProceduralBlockKind::AlwaysComb;
        };
        for (const auto& proc : processes) {
            if (isComb(proc)) {
                location = proc.location;
                combinational(proc);
            }
        }
        location = {};
        for (const auto& proc : processes)
            if (!isComb(proc)) process(proc);
        location = {};
    }

public:
    Producer(const Inputs& files, string_view clock, Measure measure, Options options,
             Output& output)
        : inputsByFile(files), clock(clock), measure(measure), options(options), out(output),
          json(output.json) {}

    string generate(const InstanceSymbol& instance) try {
        declarations(instance);
        require(clockSymbol, "missing clock input");
        json.startObject();
        const bool multiple = inputsByFile.multiple();
        field("schema", multiple ? "kirimasim-unr.targets/2" : "kirimasim-unr.targets/1");
        json.writeProperty("generator");
        json.startObject();
        field("name", "unr-targets");
        string version = multiple               ? "0.5/multi-file/"
                         : options.withChildren ? "0.5/with-children/"
                                                : "0.4/";
        if (options.withProperties) version += "with-properties/";
        if (options.skipConditional) version += "skip-conditional/";
        if (options.topOnly) version += "top-only/";
        field("version", version + GENERATOR_HASH "/slang-pin-" SLANG_PIN "/" +
                             VersionInfo::getVersionString());
        json.endObject();
        if (!defaults.empty()) {
            json.writeProperty("default_parameters");
            json.startObject();
            for (const auto& [name, bits] : defaults)
                field(name, bits);
            json.endObject();
        }
        field("definitions", measure == Measure::Fsm           ? "code-4"
                             : measure == Measure::Expressions ? "code-3"
                             : measure == Measure::Toggles     ? "code-2"
                                                               : "code-1");
        field("top", instance.name);
        field("clock", clock);
        if (multiple) {
            field("compilation", options.singleUnit ? "single-unit" : "file-units");
            json.writeProperty("sources");
            json.startArray();
            for (const auto& file : inputsByFile.files) {
                json.startObject();
                field("path", file.path);
                field("sha256", digest(file.text));
                json.endObject();
            }
            json.endArray();
        } else {
            field("source_sha256", digest(inputsByFile.files.front().text));
        }
        json.writeProperty("targets");
        json.startArray();
        emitTargets = true;
        body(instance);
        acyclic();
        if (measure == Measure::Toggles || measure == Measure::Fsm) {
            // Declaration order is stable across builds and allocations.
            for (const auto& member : instance.body.members()) {
                if (auto it = next.find(&member); it != next.end()) {
                    location = member.location;
                    if (measure == Measure::Fsm)
                        fsm(member, it->second);
                    else
                        toggles(member, it->second);
                }
            }
            location = {};
            if (measure == Measure::Fsm)
                require(out.count, "no initialized state register with a supported case");
            require(out.count, "no internal registers updated by always_ff");
        }
        if (measure == Measure::Expressions)
            require(out.count, "no unconditional two-term && or || in always_ff");
        require(out.count, "no executable statements");
        json.endArray();
        json.endObject();
        return string(json.view()) + '\n';
    } catch (const std::runtime_error& error) {
        throw std::runtime_error(inputsByFile.at(location, error.what()));
    }
};
}  // namespace

Table generate(string_view top, string_view clock, string_view text, Measure measure,
               Options options) {
    const SourceFile file{"", text};
    return generateFiles(top, clock, std::span(&file, 1), measure, options);
}

Table generateFiles(string_view top, string_view clock, std::span<const SourceFile> files,
                    Measure measure, Options options) try {
    require(!files.empty(), "missing DUT");
    Inputs design(files);
    require(!design.multiple() || options.topOnly, "multiple files require --top-only");
    require(!options.singleUnit || design.multiple(), "--single-unit requires multiple files");
    require(!options.skipConditional || measure == Measure::Statements,
            "--skip-conditional applies only to line and branch targets");
    require(!options.topOnly || measure == Measure::Statements,
            "--top-only applies only to line and branch targets");
    require(!options.withChildren || (!options.topOnly && measure == Measure::Statements),
            "--with-children requires line and branch targets without --top-only");
    identifier(top);
    identifier(clock);
    std::set<string_view> paths;
    std::vector<SourceBuffer> buffers;
    for (const auto& [path, text] : files) {
        if (design.multiple()) {
            require(!path.empty() && !path.contains('\0'), "expected a file name");
            require(paths.insert(path).second, "duplicate DUT file: " + string(path));
        }
        const auto buffer = design.source.assignText(text);
        design.indices.emplace(buffer.id, buffers.size());
        buffers.push_back(buffer);
        if (const auto pos = text.find_first_of(string_view("`\0\\", 3)); pos != string_view::npos)
            return {{},
                    design.at(SourceLocation(buffer.id, pos),
                              "directives, macros, NUL and escaped identifiers are unsupported")};
    }
    Compilation compilation;
    if (options.singleUnit)
        compilation.addSyntaxTree(syntax::SyntaxTree::fromBuffers(buffers, design.source));
    else
        for (const auto& buffer : buffers)
            compilation.addSyntaxTree(syntax::SyntaxTree::fromBuffer(buffer, design.source));
    const auto& root = compilation.getRoot();
    const auto& diagnostics = compilation.getAllDiagnostics();
    // slang can resolve duplicate definitions after a warning. A target
    // table must never pick one of two competing sources.
    for (const auto& diag : diagnostics) {
        if (diag.code == diag::DuplicateDefinition || diag.code == diag::Redefinition ||
            diag.code == diag::RedefinitionDifferentType)
            return {{}, design.at(diag.location, "ambiguous definition")};
    }
    if (compilation.hasIssuedErrors() || compilation.hasFatalErrors()) {
        for (const auto& diag : diagnostics)
            if (diag.isError() && diag.location.valid())
                return {{}, design.at(diag.location, "slang rejected the DUT")};
        return {{}, "slang rejected the DUT"};
    }
    require(root.topInstances.size() == 1 && root.topInstances[0]->name == top,
            "expected exactly the requested top");
    Output output;
    return {Producer(design, clock, measure, options, output).generate(*root.topInstances[0]), {}};
} catch (const std::exception& error) {
    return {{}, error.what()};
}

}  // namespace kirimasim::targets
