// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Typed, scalar first bridge of the approved specify contract §§1–8.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "kirimasim/sir/module_path.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/PortSymbols.h"
#include "slang/syntax/AllSyntax.h"

namespace kirimasim::front {
sir::SlotId Lowerer::modulePathDeclaration(const ast::ValueSymbol& value) {
    // A variable is never merged with another declaration: its own slot is
    // its identity.
    if (value.kind == ast::SymbolKind::Variable) return slots_.at(&value);
    // The declaration is the instance's own (SIR_SPEC.md 5, module-path
    // rows): a net of an interface instance that two modules name through
    // their ports has a view in each of them (25.4, 30.3).
    if (const auto found = modulePathDeclarations_.find({instance_, &value});
        found != modulePathDeclarations_.end())
        return found->second;
    const auto root = sir::physicalSlot(design_, slots_.at(&value));
    const auto names = design_.names.size();
    const auto view = newSlot(value, {"", &value.getType()}, value.location);
    design_.slot(view).viewOf = root;
    design_.slot(view).instance = instance_;
    design_.names.resize(names);
    const auto name = value.getHierarchicalPath();
    const std::hash<std::string> hash;
    for (; namesRead_ < design_.names.size(); ++namesRead_)
        namePlaces_.emplace(hash(design_.names[namesRead_].path), namesRead_);
    for (auto [at, end] = namePlaces_.equal_range(hash(name)); at != end; ++at)
        if (auto& entry = design_.names[at->second]; entry.path == name) entry.slot = view;
    slots_[&value] = view;
    modulePathDeclarations_.emplace(std::pair{instance_, &value}, view);
    return view;
}

sir::SubroutineId Lowerer::staticCondition(const ast::Expression& expression,
                                           slang::SourceLocation sl, ConditionUse use) {
    const bool input = use == ConditionUse::ClockingInput;
    const bool clocking = use != ConditionUse::Specify;
    const std::string name = input      ? "clocking input"
                             : clocking ? "clocking condition"
                                        : "specify condition";
    if (!expression.type->isIntegral())
        unsupported(sl, name + " other than a pure static integral expression");
    auto check = ast::makeVisitor([&](auto& visitor, const auto& node) {
        if constexpr (std::is_base_of_v<ast::Expression, std::remove_cvref_t<decltype(node)>>) {
            const ast::Expression& e = node;
            if (input && !e.type->isIntegral())
                unsupported(e.sourceRange.start(), "clocking source without static packed storage");
            if (clocking && !e.type->isIntegral())
                unsupported(e.sourceRange.start(), "nonintegral clocking condition operand");
            switch (e.kind) {
                case ast::ExpressionKind::HierarchicalValue:
                case ast::ExpressionKind::NamedValue: {
                    // A clocking block and the clock of a property read any
                    // static variable or net, also one of an enclosing or
                    // another instance (9.4.2.3, 14.5). A path condition is
                    // about the names of its own module (30.4.4.1).
                    const bool hierarchical = e.kind == ast::ExpressionKind::HierarchicalValue;
                    if (hierarchical && !clocking)
                        unsupported(e.sourceRange.start(), name + " expression of this form");
                    const auto& value = e.template as<ast::ValueExpressionBase>().symbol;
                    if (value.kind == ast::SymbolKind::Parameter ||
                        value.kind == ast::SymbolKind::Specparam ||
                        (clocking && value.kind == ast::SymbolKind::EnumValue))
                        break;
                    if ((value.kind != ast::SymbolKind::Variable &&
                         value.kind != ast::SymbolKind::Net) ||
                        !inSlot(value) || (!clocking && declaringInstance(value) != instance_) ||
                        !value.getType().isIntegral() || !slots_.contains(&value))
                        unsupported(e.sourceRange.start(),
                                    "nonlocal or nonintegral " + name + " binding");
                    const auto old = slots_.at(&value);
                    if (!hierarchical && declaringInstance(value) == instance_ &&
                        design_.slot(old).instance != instance_) {
                        // A collapsed input still has a local declaration. Preserve
                        // that read-only identity as a view of the same physical net.
                        static_cast<void>(modulePathDeclaration(value));
                    }
                    break;
                }
                case ast::ExpressionKind::ElementSelect:
                    if (!clocking &&
                        !constInt(e.template as<ast::ElementSelectExpression>().selector()))
                        unsupported(e.sourceRange.start(), "runtime selection in a " + name);
                    break;
                case ast::ExpressionKind::RangeSelect: {
                    const auto& range = e.template as<ast::RangeSelectExpression>();
                    if (!clocking && (!constInt(range.left()) || !constInt(range.right())))
                        unsupported(e.sourceRange.start(), "runtime selection in a " + name);
                    break;
                }
                case ast::ExpressionKind::Call:
                    if (clocking) unsupported(e.sourceRange.start(), "call in a " + name);
                    // The operands of 30.4.4.1 are terminals, local
                    // variables and nets, their selects, and constants: a
                    // call is none of them unless it is a system function
                    // call whose value is a constant (O12).
                    if (!constantValue(e))
                        error(e.sourceRange.start(),
                              "a function call is not an operand of a state-dependent path "
                              "condition (30.4.4.1)");
                    break;
                case ast::ExpressionKind::MemberAccess:
                    if (!clocking)
                        unsupported(e.sourceRange.start(),
                                    "specify condition expression of this form");
                    break;
                case ast::ExpressionKind::MinTypMax:
                case ast::ExpressionKind::IntegerLiteral:
                case ast::ExpressionKind::UnbasedUnsizedIntegerLiteral:
                case ast::ExpressionKind::Conversion:
                case ast::ExpressionKind::BinaryOp:
                case ast::ExpressionKind::ConditionalOp:
                case ast::ExpressionKind::Concatenation:
                case ast::ExpressionKind::Replication: break;
                case ast::ExpressionKind::UnaryOp: {
                    const auto op = e.template as<ast::UnaryExpression>().op;
                    if (op == ast::UnaryOperator::Preincrement ||
                        op == ast::UnaryOperator::Predecrement ||
                        op == ast::UnaryOperator::Postincrement ||
                        op == ast::UnaryOperator::Postdecrement)
                        unsupported(e.sourceRange.start(), "effectful " + name);
                    break;
                }
                default: unsupported(e.sourceRange.start(), name + " expression of this form");
            }
        }
        visitor.visitDefault(node);
    });
    expression.visit(check);
    sir::Subroutine condition;
    condition.name = design_.instance(instance_).scopeName + (clocking ? ".$clock" : ".$path") +
                     std::to_string(design_.subroutines.size());
    condition.kind =
        clocking ? sir::SubroutineKind::ClockingSource : sir::SubroutineKind::PathCondition;
    condition.instance = instance_;
    const auto result = input ? typeOf(*expression.type, sl) : sir::u4(1);
    condition.returnType = result;
    condition.loc = loc(sl);
    condition.blocks.resize(1);
    const auto id = sir::SubroutineId{static_cast<std::uint32_t>(design_.subroutines.size())};
    design_.subroutines.push_back(std::move(condition));
    Body saved = std::move(b_);
    b_ = Body{};
    b_.isSub = true;
    b_.sub = id;
    b_.scale = saved.scale;
    try {
        // An event iff tests the whole value (9.4.2). A specify
        // condition takes its least significant bit. A clocking input
        // keeps the complete typed value, including its X and Z bits.
        const auto value = coerce(use == ConditionUse::Clocking ? lowerCondition(expression)
                                                                : lowerExpr(expression),
                                  result, sl);
        terminate(sir::Op::Ret, {value.op}, sl);
    } catch (...) {
        b_ = std::move(saved);
        throw;
    }
    b_ = std::move(saved);
    return id;
}

void Lowerer::prescanModulePaths(const ast::InstanceSymbol& instance, sir::InstanceId id) {
    // Only public nets can collapse through ports. The owned functional
    // contribution is introduced later by resolveNets and never collapses.
    for (const auto& member : instance.body.members())
        if (member.kind == ast::SymbolKind::SpecifyBlock)
            specifyBlocks_.emplace_back(&member.as<ast::SpecifyBlockSymbol>(), id);
}

std::optional<Lowerer::TerminalKey> Lowerer::terminalKey(const ast::Expression& e) {
    const auto integer = [&](const ast::Expression& x) -> std::optional<std::int64_t> {
        const auto cv = constantValue(x);
        if (!cv || !cv->isInteger() || cv->integer().hasUnknown()) return std::nullopt;
        return cv->integer().as<std::int64_t>();
    };
    if (const auto* symbol = namedSymbol(e)) return TerminalKey{symbol, 0, 0, 0};
    if (e.kind == ast::ExpressionKind::ElementSelect) {
        const auto& select = e.as<ast::ElementSelectExpression>();
        const auto* symbol = namedSymbol(select.value());
        const auto index = integer(select.selector());
        if (symbol == nullptr || !index) return std::nullopt;
        return TerminalKey{symbol, *index, *index, 1};
    }
    if (e.kind == ast::ExpressionKind::RangeSelect) {
        const auto& select = e.as<ast::RangeSelectExpression>();
        const auto* symbol = namedSymbol(select.value());
        const auto left = integer(select.left()), right = integer(select.right());
        if (symbol == nullptr || !left || !right) return std::nullopt;
        const auto kind = select.getSelectionKind();
        return TerminalKey{symbol, *left, *right,
                           kind == ast::RangeSelectionKind::Simple      ? 2
                           : kind == ast::RangeSelectionKind::IndexedUp ? 3
                                                                        : 4};
    }
    return std::nullopt;
}

Lowerer::SpecifyTerminal Lowerer::specifyTerminal(const ast::Expression& expr,
                                                  std::string_view what, bool interfacePorts,
                                                  bool variables) {
    const auto at = expr.sourceRange.start();
    const std::string name{what};
    const auto key = terminalKey(expr);
    if (!key || (key->symbol->kind != ast::SymbolKind::Net &&
                 (!variables || key->symbol->kind != ast::SymbolKind::Variable)))
        unsupported(at, name + " other than a net or a constant select of one");
    const auto& net = key->symbol->as<ast::ValueSymbol>();
    const auto& type = net.getType();
    // A two-state variable's port carries its value as a four-state net.
    if (!type.isIntegral() ||
        (!type.isFourState() && key->symbol->kind != ast::SymbolKind::Variable))
        unsupported(at, name + " that is not a four-state integral net");
    // A member of an interface instance, named through a port of this
    // instance (`p.data`, with or without a modport; 25.4, 25.5).
    const ast::Expression* value = &expr;
    if (expr.kind == ast::ExpressionKind::ElementSelect)
        value = &expr.as<ast::ElementSelectExpression>().value();
    else if (expr.kind == ast::ExpressionKind::RangeSelect)
        value = &expr.as<ast::RangeSelectExpression>().value();
    const bool viaPort =
        interfacePorts &&
        ((value->kind == ast::ExpressionKind::HierarchicalValue &&
          value->as<ast::HierarchicalValueExpression>().ref.isViaIfacePort()) ||
         ((value->kind == ast::ExpressionKind::NamedValue ||
           value->kind == ast::ExpressionKind::HierarchicalValue) &&
          value->as<ast::ValueExpressionBase>().symbol.kind == ast::SymbolKind::ModportPort));
    if (!slots_.contains(&net) || (declaringInstance(net) != instance_ && !viaPort))
        unsupported(at, name + " outside its module");
    const auto declaration = modulePathDeclaration(net);
    const auto slot = sir::physicalSlot(design_, declaration);
    const auto width = static_cast<std::uint32_t>(type.getBitWidth());
    std::uint32_t lsb = 0, bits = width;
    if (key->kind != 0) {
        if (!type.isPredefinedInteger() && !type.isSimpleBitVector())
            unsupported(at, "select of a " + name + " that is not a simple vector");
        const auto range = type.getFixedRange();
        std::int64_t low = key->left, high = key->right;
        if (key->kind == 1) {
            high = low;
        } else if (key->kind == 3) {
            high = key->left + key->right - 1;
        } else if (key->kind == 4) {
            low = key->left - key->right + 1;
            high = key->left;
        }
        if (low > high) std::swap(low, high);
        if (low < INT32_MIN || high > INT32_MAX ||
            !range.containsPoint(static_cast<std::int32_t>(low)) ||
            !range.containsPoint(static_cast<std::int32_t>(high)))
            unsupported(at, "select of a " + name + " outside its range");
        const auto a = range.translateIndex(static_cast<std::int32_t>(low));
        const auto b = range.translateIndex(static_cast<std::int32_t>(high));
        lsb = static_cast<std::uint32_t>(std::min(a, b));
        bits = static_cast<std::uint32_t>(std::max(a, b) - std::min(a, b) + 1);
    }
    return {&net, sir::SlotRange{slot, 0, 1, lsb, bits}, declaration, viaPort};
}

sir::WrittenTerminal Lowerer::writtenTerminal(const ast::Expression& e, sir::SlotId declaration) {
    sir::WrittenTerminal written;
    const auto key = terminalKey(e);
    if (!key || declaration == sir::kNone) {
        written.select = sir::TerminalSelect::Expression;
        return written;
    }
    written.declaration = declaration;
    if (key->kind == 1) {
        written.select = sir::TerminalSelect::Bit;
        written.index = key->left;
    } else if (key->kind != 0) {
        written.select = sir::TerminalSelect::Part;
    }
    // P6 M6: the name and the declared indices of the bits, which SDF
    // names; kept only when the design calls $sdf_annotate.
    written.name = std::string(key->symbol->name);
    const auto bits = declaredBits(*key);
    written.msb = bits.first;
    written.lsb = bits.second;
    return written;
}

std::pair<std::int64_t, std::int64_t> Lowerer::declaredBits(const TerminalKey& key) {
    std::int64_t left = 0, right = 0;
    if (const auto* value = key.symbol->as_if<ast::ValueSymbol>();
        value != nullptr && value->getType().isIntegral()) {
        const auto range = value->getType().getFixedRange();
        left = range.left;
        right = range.right;
    }
    const bool down = left >= right;
    switch (key.kind) {
        case 0: return {left, right};
        case 1: return {key.left, key.left};
        case 2: return {key.left, key.right};
        case 3: {  // [base +: width]
            const auto last = key.left + key.right - 1;
            return down ? std::pair{last, key.left} : std::pair{key.left, last};
        }
        default: {  // [base -: width]
            const auto first = key.left - key.right + 1;
            return down ? std::pair{key.left, first} : std::pair{first, key.left};
        }
    }
}

std::vector<sir::ConditionNode> Lowerer::conditionTree(const ast::Expression& root) {
    using N = sir::ConditionNode;
    using K = sir::ConditionNodeKind;
    using O = sir::ConditionOperator;
    std::vector<N> nodes;
    const auto constantNode = [&](const slang::ConstantValue& cv) {
        if (!cv.isInteger()) return false;
        const auto& v = cv.integer();
        N n;
        n.kind = K::Constant;
        n.known = !v.hasUnknown();
        if (n.known) {
            if (v.getActiveBits() > 64) return false;
            n.value = v.as<std::uint64_t>().value_or(0);
        }
        nodes.push_back(std::move(n));
        return true;
    };
    std::function<bool(const ast::Expression&)> walk = [&](const ast::Expression& e) -> bool {
        switch (e.kind) {
            case ast::ExpressionKind::Conversion: {
                const auto& c = e.as<ast::ConversionExpression>();
                return c.isImplicit() && walk(c.operand());
            }
            case ast::ExpressionKind::IntegerLiteral:
            case ast::ExpressionKind::UnbasedUnsizedIntegerLiteral: {
                const auto cv = constantValue(e);
                return cv && constantNode(*cv);
            }
            case ast::ExpressionKind::NamedValue:
            case ast::ExpressionKind::ElementSelect:
            case ast::ExpressionKind::RangeSelect: {
                if (const auto* s = namedSymbol(e);
                    s != nullptr && s->kind == ast::SymbolKind::Parameter) {
                    const auto cv = constantValue(e);
                    return cv && constantNode(*cv);
                }
                const auto key = terminalKey(e);
                if (!key || (key->symbol->kind != ast::SymbolKind::Net &&
                             key->symbol->kind != ast::SymbolKind::Variable))
                    return false;
                N n;
                n.kind = K::Signal;
                n.name = std::string(key->symbol->name);
                n.select = key->kind == 0   ? sir::TerminalSelect::Whole
                           : key->kind == 1 ? sir::TerminalSelect::Bit
                                            : sir::TerminalSelect::Part;
                const auto bits = declaredBits(*key);
                n.msb = bits.first;
                n.lsb = bits.second;
                nodes.push_back(std::move(n));
                return true;
            }
            case ast::ExpressionKind::UnaryOp: {
                const auto& u = e.as<ast::UnaryExpression>();
                O op = O::None;
                switch (u.op) {
                    case ast::UnaryOperator::Plus: op = O::Plus; break;
                    case ast::UnaryOperator::Minus: op = O::Minus; break;
                    case ast::UnaryOperator::BitwiseNot: op = O::BitNot; break;
                    case ast::UnaryOperator::BitwiseAnd: op = O::And; break;
                    case ast::UnaryOperator::BitwiseOr: op = O::Or; break;
                    case ast::UnaryOperator::BitwiseXor: op = O::Xor; break;
                    case ast::UnaryOperator::BitwiseNand: op = O::Nand; break;
                    case ast::UnaryOperator::BitwiseNor: op = O::Nor; break;
                    case ast::UnaryOperator::BitwiseXnor: op = O::Xnor; break;
                    case ast::UnaryOperator::LogicalNot: op = O::LogicalNot; break;
                    default: return false;
                }
                nodes.push_back({K::Unary, op, 1, {}, sir::TerminalSelect::Whole, 0, 0, 0, true});
                return walk(u.operand());
            }
            case ast::ExpressionKind::BinaryOp: {
                const auto& b = e.as<ast::BinaryExpression>();
                O op = O::None;
                switch (b.op) {
                    case ast::BinaryOperator::Add: op = O::Plus; break;
                    case ast::BinaryOperator::Subtract: op = O::Minus; break;
                    case ast::BinaryOperator::Multiply: op = O::Multiply; break;
                    case ast::BinaryOperator::Divide: op = O::Divide; break;
                    case ast::BinaryOperator::Mod: op = O::Modulo; break;
                    case ast::BinaryOperator::BinaryAnd: op = O::And; break;
                    case ast::BinaryOperator::BinaryOr: op = O::Or; break;
                    case ast::BinaryOperator::BinaryXor: op = O::Xor; break;
                    case ast::BinaryOperator::BinaryXnor: op = O::Xnor; break;
                    case ast::BinaryOperator::Equality: op = O::Equal; break;
                    case ast::BinaryOperator::Inequality: op = O::NotEqual; break;
                    case ast::BinaryOperator::CaseEquality: op = O::CaseEqual; break;
                    case ast::BinaryOperator::CaseInequality: op = O::CaseNotEqual; break;
                    case ast::BinaryOperator::GreaterThanEqual: op = O::GreaterEqual; break;
                    case ast::BinaryOperator::GreaterThan: op = O::Greater; break;
                    case ast::BinaryOperator::LessThanEqual: op = O::LessEqual; break;
                    case ast::BinaryOperator::LessThan: op = O::Less; break;
                    case ast::BinaryOperator::LogicalAnd: op = O::LogicalAnd; break;
                    case ast::BinaryOperator::LogicalOr: op = O::LogicalOr; break;
                    case ast::BinaryOperator::LogicalShiftLeft: op = O::ShiftLeft; break;
                    case ast::BinaryOperator::LogicalShiftRight: op = O::ShiftRight; break;
                    default: return false;
                }
                nodes.push_back({K::Binary, op, 2, {}, sir::TerminalSelect::Whole, 0, 0, 0, true});
                return walk(b.left()) && walk(b.right());
            }
            case ast::ExpressionKind::ConditionalOp: {
                const auto& c = e.as<ast::ConditionalExpression>();
                if (c.conditions.size() != 1 || c.conditions[0].pattern != nullptr) return false;
                nodes.push_back(
                    {K::Conditional, O::None, 3, {}, sir::TerminalSelect::Whole, 0, 0, 0, true});
                return walk(*c.conditions[0].expr) && walk(c.left()) && walk(c.right());
            }
            case ast::ExpressionKind::Concatenation: {
                const auto& c = e.as<ast::ConcatenationExpression>();
                nodes.push_back({K::Concat,
                                 O::None,
                                 static_cast<std::uint32_t>(c.operands().size()),
                                 {},
                                 sir::TerminalSelect::Whole,
                                 0,
                                 0,
                                 0,
                                 true});
                for (const auto* operand : c.operands())
                    if (!walk(*operand)) return false;
                return true;
            }
            case ast::ExpressionKind::Replication: {
                const auto& r = e.as<ast::ReplicationExpression>();
                nodes.push_back(
                    {K::Replicate, O::None, 2, {}, sir::TerminalSelect::Whole, 0, 0, 0, true});
                return walk(r.count()) && walk(r.concat());
            }
            default: return false;
        }
    };
    if (!walk(root)) nodes.clear();
    return nodes;
}

std::uint64_t Lowerer::pulseLimitTicks(const slang::ConstantValue& value,
                                       slang::SourceLocation at) {
    std::optional<std::uint64_t> ticks;
    if (value.isInteger()) {
        const auto& v = value.integer();
        if (v.hasUnknown() || (v.isSigned() && v.isNegative())) return 0;
        if (v.getActiveBits() <= 64)
            ticks = sir::delayTicks(v.as<std::uint64_t>().value_or(0), timeScale(), precision());
    } else if (value.isReal() || value.isShortReal()) {
        const double r = value.isReal() ? double(value.real()) : double(value.shortReal());
        // NaN and the infinities are x (VALUE_SEMANTICS.md 7.4).
        if (std::isnan(r) || std::isinf(r) || r < 0) return 0;
        ticks = sir::delayTicksReal(r, timeScale(), precision());
    } else {
        unsupported(at, "PATHPULSE$ limit of this type");
    }
    if (!ticks) unsupported(at, "PATHPULSE$ limit past the largest time");
    return *ticks;
}

std::optional<std::uint64_t> Lowerer::pathDelayTicks(const slang::ConstantValue& value,
                                                     slang::SourceLocation at) {
    const bool negative = (value.isInteger() && value.integer().isSigned() &&
                           !value.integer().hasUnknown() && value.integer().isNegative()) ||
                          (value.isReal() && double(value.real()) < 0) ||
                          (value.isShortReal() && double(value.shortReal()) < 0);
    return negative ? std::optional<std::uint64_t>{0} : delayTicks(value, at);
}

Lowerer::PulseControls
Lowerer::pulseControls(std::span<const ast::SpecifyBlockSymbol* const> blocks) {
    PulseControls out;
    // The outputs of the path declarations so far, and the first input and
    // first output of each declaration (30.7.1, 30.7.4).
    std::set<const ast::Symbol*> pathOutputs;
    std::set<std::pair<const ast::Symbol*, const ast::Symbol*>> firstPairs;
    std::vector<std::pair<std::pair<const ast::Symbol*, const ast::Symbol*>, slang::SourceLocation>>
        named;
    for (const auto* block : blocks)
        for (const auto& member : block->members()) {
            if (member.kind == ast::SymbolKind::TimingPath) {
                const auto& path = member.as<ast::TimingPathSymbol>();
                const auto inputs = path.getInputs();
                const auto outputs = path.getOutputs();
                for (const auto* expr : outputs)
                    if (const auto* symbol = expr->getSymbolReference()) pathOutputs.insert(symbol);
                if (!inputs.empty() && !outputs.empty())
                    firstPairs.emplace(inputs.front()->getSymbolReference(),
                                       outputs.front()->getSymbolReference());
                continue;
            }
            if (member.kind == ast::SymbolKind::Specparam) {
                const auto& param = member.as<ast::SpecparamSymbol>();
                if (!param.isPathPulse) continue;
                try {
                    const auto reject =
                        pulseLimitTicks(param.getPulseRejectLimit(), param.location);
                    const auto error = pulseLimitTicks(param.getPulseErrorLimit(), param.location);
                    if (error < reject)
                        declarationError(param.location,
                                         "PATHPULSE$ with an error limit below its reject limit "
                                         "(IEEE 1800-2023 30.7)");
                    // The specparams of all specify blocks share the
                    // module's scope, where slang reports a second one of a
                    // name: each of these is declared once.
                    const bool all = param.name == "PATHPULSE$";
                    const auto* source = all ? nullptr : param.getPathSource();
                    const auto* destination = all ? nullptr : param.getPathDest();
                    if (all)
                        out.module = {reject, error};
                    else if (source == nullptr || destination == nullptr)
                        continue;  // slang reports it
                    // slang keeps only the value of the second limit.
                    std::vector<const ast::Expression*> limits(2, param.getInitializer());
                    if (const auto* second = param.getSyntax()
                                                 ->as<slang::syntax::SpecparamDeclaratorSyntax>()
                                                 .value2)
                        limits[1] = &ast::Expression::bind(
                            *second, ast::ASTContext(*block, ast::LookupLocation::before(param),
                                                     ast::ASTFlags::SpecparamInitializer));
                    if (auto three = delayChoices(limits,
                                                  [&](const slang::ConstantValue& value) {
                                                      return signedTicks(
                                                          pulseLimitTicks(value, param.location));
                                                  });
                        !three.empty())
                        out.choices.insert_or_assign({source, destination}, std::move(three));
                    if (all) continue;
                    out.paths.insert_or_assign({source, destination}, std::pair{reject, error});
                    named.push_back({{source, destination}, param.location});
                } catch (const Unsupported&) {
                    continue;  // Reported at its place.
                }
                continue;
            }
            if (member.kind != ast::SymbolKind::PulseStyle) continue;
            const auto& style = member.as<ast::PulseStyleSymbol>();
            const auto kind = style.pulseStyleKind;
            const bool cancelled = kind == ast::PulseStyleKind::ShowCancelled ||
                                   kind == ast::PulseStyleKind::NoShowCancelled;
            const bool on =
                kind == ast::PulseStyleKind::OnDetect || kind == ast::PulseStyleKind::ShowCancelled;
            const std::string keyword =
                kind == ast::PulseStyleKind::OnEvent         ? "pulsestyle_onevent"
                : kind == ast::PulseStyleKind::OnDetect      ? "pulsestyle_ondetect"
                : kind == ast::PulseStyleKind::ShowCancelled ? "showcancelled"
                                                             : "noshowcancelled";
            auto& declared = cancelled ? out.showCancelled : out.onDetect;
            for (const auto* terminal : style.getTerminals())
                try {
                    // 30.7.4.1, 30.7.4.2: an output may not appear in these
                    // declarations after a module path declaration names
                    // it. slang warns (invalid-pulsestyle); the standard
                    // calls it an error.
                    const auto* symbol = terminal->getSymbolReference();
                    if (symbol != nullptr && pathOutputs.contains(symbol))
                        declarationError(terminal->sourceRange.start(),
                                         keyword +
                                             " of an output after a module path declaration to "
                                             "it (IEEE 1800-2023 30.7.4)");
                    const bool variable =
                        symbol != nullptr && symbol->kind == ast::SymbolKind::Variable;
                    const auto found =
                        specifyTerminal(*terminal, "pulse style output", true, variable);
                    bool again = false;
                    for (std::uint32_t k = 0; k < found.bits.width; ++k)
                        again =
                            !declared.insert_or_assign({found.bits.slot, found.bits.lsb + k}, on)
                                 .second ||
                            again;
                    if (again)
                        warning(terminal->sourceRange.start(),
                                std::string("a second ") +
                                    (cancelled ? "showcancelled" : "pulse style") +
                                    " declaration for this output; this one applies "
                                    "[kirima-pulse-style-redeclared]");
                } catch (const Unsupported&) {
                    continue;  // Reported at its place.
                }
        }
    for (const auto& [key, at] : named)
        if (!firstPairs.contains(key))
            warning(at, "PATHPULSE$ names no module path declaration by its first input and first "
                        "output; ignored (IEEE 1800-2023 30.7.1) [kirima-pathpulse-ignored]");
    return out;
}

void Lowerer::prepareModulePaths() {
    const auto savedInstance = instance_;
    const auto savedScale = b_.scale;
    const auto savedEval = evalSymbol_;
    // P6 M2: the pulse controls of each instance, from all of its blocks.
    std::map<sir::InstanceId, std::vector<const ast::SpecifyBlockSymbol*>> blocksOf;
    for (const auto& [block, instance] : specifyBlocks_)
        blocksOf[instance].push_back(block);
    std::map<sir::InstanceId, PulseControls> controlsOf;
    for (const auto& [instance, blocks] : blocksOf) {
        instance_ = instance;
        b_.scale = timeScaleOf(instanceSyms_[instance.index()]->as<ast::InstanceSymbol>().body);
        evalSymbol_ = blocks.front();
        controlsOf.emplace(instance, pulseControls(blocks));
    }
    // P6 M7: the path declarations whose data source names a net.
    std::vector<std::pair<std::size_t, const ast::ValueSymbol*>> dataSources;
    // The checks of each instance, in the order of its first specify block:
    // the delays of negative timing checks belong to the instance (31.9.1).
    std::vector<std::vector<PendingTimingCheck>> checks;
    std::map<sir::InstanceId, std::size_t> checksOf;
    for (const auto& [block, instance] : specifyBlocks_) {
        instance_ = instance;
        const auto& cell = instanceSyms_[instance.index()]->as<ast::InstanceSymbol>();
        b_.scale = timeScaleOf(cell.body);
        evalSymbol_ = block;
        for (const auto& member : block->members()) {
            // Specparams and pulse styles: pulseControls.
            if (member.kind == ast::SymbolKind::Specparam ||
                member.kind == ast::SymbolKind::PulseStyle)
                continue;
            if (member.kind == ast::SymbolKind::SystemTimingCheck) {
                // With --timing-checks=off no check is evaluated and no
                // notifier written (31.9.4); its delayed signals are still
                // copies (lowerDelayedSignals) either way.
                if (timingChecks_) {
                    try {
                        auto row = lowerTimingCheck(member.as<ast::SystemTimingCheckSymbol>(),
                                                    instance, cell);
                        const auto [at, inserted] = checksOf.try_emplace(instance, checks.size());
                        if (inserted) checks.emplace_back();
                        checks[at->second].push_back(std::move(row));
                    } catch (const Unsupported&) {
                        continue;  // Reported at its place.
                    }
                }
                continue;
            }
            if (member.kind != ast::SymbolKind::TimingPath) {
                report(member.location, "specify block item of this kind");
                continue;
            }
            const auto& path = member.as<ast::TimingPathSymbol>();
            try {
                if (cell.getDefinition().definitionKind != ast::DefinitionKind::Module)
                    unsupported(path.location, "specify paths outside a module");
                const auto* condition = path.getConditionExpr();
                const auto enable = condition != nullptr    ? sir::ModulePathEnable::Condition
                                    : path.isStateDependent ? sir::ModulePathEnable::IfNone
                                                            : sir::ModulePathEnable::Always;
                // A conditional path may be edge-sensitive (30.4.4.3); an
                // ifnone path is a simple path (30.4.4.4, A.7.4). slang reports
                // one with a data source; this reports the others, which
                // 1800-2023 makes edge-sensitive paths too (Syntax 30-4).
                if (enable == sir::ModulePathEnable::IfNone &&
                    path.edgeIdentifier != ast::EdgeKind::None)
                    declarationError(path.location,
                                     "ifnone module path with an edge (IEEE 1800-2023 30.4.4.4)");
                // P6 M7: the terminals as written, for VPI.
                std::vector<sir::WrittenTerminal> writtenInputs, writtenOutputs;
                const auto terminal = [&](const ast::Expression& expr, bool output) {
                    // 30.4.2, A.7.3: a select in a terminal is a constant
                    // range expression. slang reports one that is not
                    // first (since ee345d42); this check stays behind it.
                    const auto constant = [&](const ast::Expression& x) {
                        return constantValue(x).has_value();
                    };
                    const ast::Expression* named = &expr;
                    if (expr.kind == ast::ExpressionKind::ElementSelect) {
                        const auto& select = expr.as<ast::ElementSelectExpression>();
                        named = &select.value();
                        if (!constant(select.selector()))
                            declarationError(select.selector().sourceRange.start(),
                                             "module path terminal with a select that is not "
                                             "constant (IEEE 1800-2023 30.4.2)");
                    } else if (expr.kind == ast::ExpressionKind::RangeSelect) {
                        const auto& select = expr.as<ast::RangeSelectExpression>();
                        named = &select.value();
                        for (const auto* bound : {&select.left(), &select.right()})
                            if (!constant(*bound))
                                declarationError(bound->sourceRange.start(),
                                                 "module path terminal with a select that is "
                                                 "not constant (IEEE 1800-2023 30.4.2)");
                    }
                    const auto* symbol = namedSymbol(*named);
                    // An output variable is delayed where its value leaves
                    // through its port (O12); a variable of an interface
                    // stays unsupported.
                    const bool variable =
                        output && symbol != nullptr && symbol->kind == ast::SymbolKind::Variable;
                    if (symbol == nullptr || (symbol->kind != ast::SymbolKind::Net && !variable))
                        unsupported(expr.sourceRange.start(),
                                    "specify terminal other than a scalar port net");
                    const auto found = specifyTerminal(expr, "specify terminal", true, variable);
                    if (variable && found.throughInterfacePort)
                        unsupported(expr.sourceRange.start(),
                                    "specify terminal other than a scalar port net");
                    // 30.4.2: a source is an input or inout port, a
                    // destination an output or inout port. slang checks the
                    // modport's direction; an interface port is inout.
                    const auto direction =
                        output ? ast::ArgumentDirection::Out : ast::ArgumentDirection::In;
                    bool port = found.throughInterfacePort;
                    auto written = writtenTerminal(expr, found.declaration);
                    written.direction = sir::TerminalDirection::InOut;
                    for (const auto* p : connectedPorts(cell.body)) {
                        // A variable leaves through a port that names it.
                        const auto* inner = p->getInternalExpr();
                        if (variable && inner != nullptr &&
                            inner->kind != ast::ExpressionKind::NamedValue)
                            continue;
                        if (port || portSymbol(*p) != symbol ||
                            (p->direction != direction &&
                             p->direction != ast::ArgumentDirection::InOut))
                            continue;
                        port = true;
                        written.direction = p->direction == ast::ArgumentDirection::InOut
                                                ? sir::TerminalDirection::InOut
                                            : output ? sir::TerminalDirection::Output
                                                     : sir::TerminalDirection::Input;
                    }
                    if (!port)
                        unsupported(
                            expr.sourceRange.start(),
                            "specify terminal without the required input/output net direction");
                    const auto& physical = design_.slot(found.bits.slot);
                    if (output && physical.kind != sir::SlotKind::Wire &&
                        physical.kind != sir::SlotKind::Tri && !variable)
                        unsupported(expr.sourceRange.start(),
                                    "specify destination other than wire or tri");
                    if (output && sir::elementCount(physical) != 1)
                        unsupported(expr.sourceRange.start(),
                                    "specify destination of an unpacked array");
                    (output ? writtenOutputs : writtenInputs).push_back(written);
                    return std::pair{found.bits, found.declaration};
                };
                std::vector<std::pair<sir::SlotRange, sir::SlotId>> inputs, outputs;
                for (const auto* expr : path.getInputs())
                    inputs.push_back(terminal(*expr, false));
                for (const auto* expr : path.getOutputs())
                    outputs.push_back(terminal(*expr, true));
                if (inputs.empty() || outputs.empty())
                    unsupported(path.location, "empty specify path");
                const bool full =
                    path.connectionKind == ast::TimingPathSymbol::ConnectionKind::Full;
                // 30.4.3: the destination of a parallel edge-sensitive path
                // is a scalar or a bit-select. slang accepts a wider one.
                if (!full && path.edgeIdentifier != ast::EdgeKind::None)
                    for (std::size_t i = 0; i < outputs.size(); ++i)
                        if (outputs[i].first.width != 1)
                            declarationError(path.getOutputs()[i]->sourceRange.start(),
                                             "parallel edge-sensitive module path to more than "
                                             "one bit (IEEE 1800-2023 30.4.3)");
                std::vector<std::optional<std::uint64_t>> selected;
                for (const auto* expr : path.getDelays()) {
                    const auto cv = constantValue(*expr);
                    if (!cv)
                        unsupported(expr->sourceRange.start(),
                                    "specify delay that is not a constant");
                    selected.push_back(pathDelayTicks(*cv, path.location));
                }
                const auto delays = sir::normalizeModulePathDelays(selected);
                if (!delays) unsupported(path.location, "specify path delay list size");
                auto edge = sir::Edge::Any;
                if (path.edgeIdentifier == ast::EdgeKind::PosEdge)
                    edge = sir::Edge::Pos;
                else if (path.edgeIdentifier == ast::EdgeKind::NegEdge)
                    edge = sir::Edge::Neg;
                else if (path.edgeIdentifier == ast::EdgeKind::BothEdges)
                    edge = sir::Edge::Both;  // posedge or negedge (30.4.3, 9.4.2)
                else if (path.edgeIdentifier != ast::EdgeKind::None)
                    unsupported(path.location, "specify path edge qualifier");
                // getEdgeSourceExpr and polarity are annotations. Do not
                // lower/evaluate them as the module's functional computation.
                const auto evaluator =
                    condition != nullptr
                        ? staticCondition(*condition, path.location, ConditionUse::Specify)
                        : sir::SubroutineId{sir::kNone};
                // P6 M2 (30.7.1, 30.7.2, O15): the PATHPULSE$ that names
                // this declaration by its first input and first output, then
                // the module's, then the options' percentages.
                const auto& controls = controlsOf.at(instance);
                auto limits = controls.module;
                if (const auto named =
                        controls.paths.find({path.getInputs().front()->getSymbolReference(),
                                             path.getOutputs().front()->getSymbolReference()});
                    named != controls.paths.end())
                    limits = named->second;
                std::pair<const ast::Symbol*, const ast::Symbol*> from{};
                if (const std::pair<const ast::Symbol*, const ast::Symbol*> ends{
                        path.getInputs().front()->getSymbolReference(),
                        path.getOutputs().front()->getSymbolReference()};
                    controls.paths.contains(ends))
                    from = ends;
                // The style and showcancelled setting of each destination,
                // alike on all of its bits; the options override them.
                const auto flag =
                    [&](const std::map<std::pair<sir::SlotId, std::uint32_t>, bool>& declared,
                        std::optional<bool> option, const sir::SlotRange& bits) {
                        if (option) return *option;
                        std::optional<bool> value;
                        for (std::uint32_t k = 0; k < bits.width; ++k) {
                            const auto at = declared.find({bits.slot, bits.lsb + k});
                            const bool v = at != declared.end() && at->second;
                            if (value && *value != v)
                                unsupported(path.location,
                                            "pulse style or showcancelled declared for part of a "
                                            "module path destination");
                            value = v;
                        }
                        return value.value_or(false);
                    };
                // P6 M7: the declaration as written, which its rows name.
                const auto polarity = [](ast::TimingPathSymbol::Polarity p) {
                    return p == ast::TimingPathSymbol::Polarity::Positive
                               ? sir::PathPolarity::Positive
                           : p == ast::TimingPathSymbol::Polarity::Negative
                               ? sir::PathPolarity::Negative
                               : sir::PathPolarity::Unknown;
                };
                sir::PathDeclaration declared;
                declared.instance = instance;
                declared.loc = loc(path.location);
                declared.connection =
                    full ? sir::ModulePathConnection::Full : sir::ModulePathConnection::Parallel;
                declared.enable = enable;
                declared.edge = edge;
                declared.polarity = polarity(path.polarity);
                declared.inputs = std::move(writtenInputs);
                declared.outputs = std::move(writtenOutputs);
                if (condition != nullptr) declared.condition = conditionTree(*condition);
                // The data source of an edge-sensitive path (30.4.3): a net
                // of the instance, named once every view of a declaration
                // is made (below), or an expression.
                if (const auto* source = path.getEdgeSourceExpr()) {
                    const ast::ValueSymbol* named = nullptr;
                    if (const auto key = terminalKey(*source);
                        key && key->symbol->kind == ast::SymbolKind::Net) {
                        const auto& net = key->symbol->as<ast::ValueSymbol>();
                        if (slots_.contains(&net) && declaringInstance(net) == instance_)
                            named = &net;
                    }
                    declared.data = writtenTerminal(
                        *source, named != nullptr ? slots_.at(named) : sir::SlotId{sir::kNone});
                    // Its direction is that of the port it names, if any
                    // (VPI_SPEC.md, "Module paths, timing checks and their
                    // delays"); a net that is no port has none.
                    for (const auto* p : connectedPorts(cell.body)) {
                        if (named == nullptr || portSymbol(*p) != named) continue;
                        switch (p->direction) {
                            case ast::ArgumentDirection::In:
                                declared.data->direction = sir::TerminalDirection::Input;
                                break;
                            case ast::ArgumentDirection::Out:
                                declared.data->direction = sir::TerminalDirection::Output;
                                break;
                            case ast::ArgumentDirection::InOut:
                                declared.data->direction = sir::TerminalDirection::InOut;
                                break;
                            default: break;
                        }
                    }
                    declared.dataPolarity = polarity(path.edgePolarity);
                    if (named != nullptr) dataSources.emplace_back(pathDeclarations_.size(), named);
                }
                declared.delays =
                    delayChoices(path.getDelays(), [&](const slang::ConstantValue& value) {
                        return signedTicks(pathDelayTicks(value, path.location));
                    });
                if (const auto three = controls.choices.find(from); three != controls.choices.end())
                    declared.limits = three->second;
                const auto declaration = static_cast<std::uint32_t>(pathDeclarations_.size());
                pathOf_.emplace(&path, declaration);
                pathDeclarations_.push_back(std::move(declared));
                std::vector<std::pair<bool, bool>> flags;
                flags.reserve(outputs.size());
                for (const auto& [destination, declaration] : outputs)
                    flags.emplace_back(
                        flag(controls.onDetect, pulses_.onDetect, destination),
                        flag(controls.showCancelled, pulses_.showCancelled, destination));
                for (std::size_t i = 0; i < inputs.size(); ++i)
                    for (std::size_t o = 0; o < outputs.size(); ++o) {
                        const auto& [source, sourceDeclaration] = inputs[i];
                        const auto& [destination, destinationDeclaration] = outputs[o];
                        sir::ModulePath row;
                        row.instance = instance;
                        row.source = source;
                        row.destination = destination;
                        row.sourceDeclaration = sourceDeclaration;
                        row.destinationDeclaration = destinationDeclaration;
                        row.connection = full ? sir::ModulePathConnection::Full
                                              : sir::ModulePathConnection::Parallel;
                        row.edge = edge;
                        row.delays = delays.value_or(sir::ModulePathDelays{});
                        row.loc = loc(path.location);
                        row.enable = enable;
                        row.condition = evaluator;
                        if (limits) {
                            row.pulseLimits = sir::ModulePathPulseLimits::Ticks;
                            row.pulseReject = limits->first;
                            row.pulseError = limits->second;
                        } else {
                            row.pulseReject = pulses_.reject;
                            row.pulseError = pulses_.error;
                        }
                        row.onDetect = flags[o].first;
                        row.showCancelled = flags[o].second;
                        row.declaration = declaration;
                        row.input = static_cast<std::uint32_t>(i);
                        row.output = static_cast<std::uint32_t>(o);
                        modulePaths_.push_back({row, &path});
                        // A variable keeps its procedural storage; its port's
                        // private net carries the strength (O12).
                        if (design_.slot(destination.slot).kind != sir::SlotKind::Var)
                            strengthNets_.try_emplace(destination.slot, row.loc);
                    }
            } catch (const Unsupported&) {
                continue;
            }
        }
    }
    for (auto& group : checks) {
        instance_ = group.front().row.instance;
        try {
            finishTimingChecks(group);
        } catch (const Unsupported&) {
            continue;  // Reported at its place.
        }
    }
    // A data source names its net by the slot that names it once every view
    // of a declaration is made: a later terminal or condition may have made
    // one (modulePathDeclaration).
    for (const auto& [declaration, net] : dataSources)
        pathDeclarations_[declaration].data->declaration = slots_.at(net);
    instance_ = savedInstance;
    b_.scale = savedScale;
    evalSymbol_ = savedEval;
    // An ifnone group is one pair of terminals as written (O12): the
    // declarations and the bits they name.
    std::map<std::tuple<sir::InstanceId, sir::SlotId, std::uint32_t, std::uint32_t, sir::SlotId,
                        std::uint32_t, std::uint32_t>,
             std::uint32_t>
        groups;
    for (auto& pending : modulePaths_) {
        auto& row = pending.row;
        if (row.enable == sir::ModulePathEnable::Always) continue;
        const auto key =
            std::tuple{row.instance,         row.sourceDeclaration,      row.source.lsb,
                       row.source.width,     row.destinationDeclaration, row.destination.lsb,
                       row.destination.width};
        const auto [at, inserted] =
            groups.try_emplace(key, static_cast<std::uint32_t>(groups.size()));
        (void)inserted;
        row.group = at->second;
    }
}

void Lowerer::checkModulePathDrivers() {
    // P6 M1 (UNSPECIFIED_BEHAVIOR.md O12): the drivers of a destination
    // inside its cell, in the module that declares the paths or its child
    // instances, drive a private net instead. A relay publishes that net's
    // resolved value, strengths and all, as one driver of the destination,
    // and the paths delay that driver. Drivers outside the cell stay on the
    // destination, undelayed. Deeper cells go first, so that a nested cell's
    // relay is a driver inside the cell around it.
    const auto depth = [&](sir::InstanceId id) {
        std::size_t n = 0;
        for (auto at = design_.instance(id).parent; at != sir::kNone;
             at = design_.instance(at).parent)
            ++n;
        return n;
    };
    std::map<std::tuple<std::size_t, std::uint32_t, std::uint32_t>, std::vector<std::size_t>>
        groups;
    for (std::size_t i = 0; i < modulePaths_.size(); ++i) {
        const auto& row = modulePaths_[i].row;
        const auto net = sir::physicalSlot(design_, row.destination.slot);
        groups[{SIZE_MAX - depth(row.instance), row.instance.index(), net.index()}].push_back(i);
    }
    // The drivers of each net in order. The loop below only moves a driver
    // to a private net, which no group names, and adds relays.
    std::map<sir::SlotId, std::vector<sir::ProcessId>> writersOf, devicesOf, relaysOf;
    for (std::uint32_t i = 0; i < design_.processes.size(); ++i) {
        const auto& process = design_.processes[i];
        if (process.kind == sir::ProcessKind::Override) continue;
        for (const auto& range : process.writes) {
            auto& ids = writersOf[sir::physicalSlot(design_, range.slot)];
            if (ids.empty() || ids.back() != sir::ProcessId{i}) ids.push_back(sir::ProcessId{i});
        }
    }
    for (const auto& [id, output] : mosOutputs_)
        devicesOf[output.target.slot].push_back(id);
    for (const auto& [id, relay] : pathRelays_)
        relaysOf[relay.target].push_back(id);
    for (const auto& [key, members] : groups) {
        const auto cell = sir::InstanceId{std::get<1>(key)};
        const auto net = sir::SlotId{std::get<2>(key)};
        const auto& first = modulePaths_[members.front()];
        const auto at = first.symbol->location;
        const auto where = first.row.loc;
        try {
            if (design_.slot(net).kind == sir::SlotKind::Var) {
                delayVariablePort(cell, net, members, at, where);
                continue;
            }
            // P6 M8 step 1 (O12): the destination may be joined to other
            // nets by identity edges, switches or aliases. The cell's
            // drivers of it are one driver of that network, delayed as one;
            // the network resolves it with the others.
            std::vector<sir::ProcessId> writers;
            for (const auto id : writersOf[net]) {
                const auto& process = design_.process(id);
                if (!sir::insideInstance(design_, process.instance, cell) ||
                    std::ranges::none_of(process.writes, [&](const auto& w) {
                        return sir::physicalSlot(design_, w.slot) == net;
                    }))
                    continue;
                if (process.kind != sir::ProcessKind::Cont ||
                    process.parent.kind != sir::Owner::Kind::None || netPorts_.contains(id))
                    unsupported(at, "specify destination with a port connection or procedure "
                                    "driving it inside its cell");
                writers.push_back(id);
            }
            std::vector<sir::ProcessId> devices, relays;
            for (const auto id : devicesOf[net])
                if (mosOutputs_.at(id).target.slot == net &&
                    sir::insideInstance(design_, design_.process(id).instance, cell))
                    devices.push_back(id);
            // A nested cell's relay is a driver inside this one.
            for (const auto id : relaysOf[net])
                if (pathRelays_.at(id).target == net &&
                    sir::insideInstance(design_, design_.process(id).instance, cell))
                    relays.push_back(id);
            // With no driver inside the cell, the paths have nothing to
            // delay; they stay out of the design.
            if (writers.empty() && devices.empty() && relays.empty()) {
                for (const auto i : members)
                    modulePaths_[i].row.functionalOwner = sir::kNone;
                continue;
            }
            sir::Slot inside;
            // Unique per cell and net: a nested cell can delay the same net.
            const auto suffix = std::to_string(net.index());
            inside.name = design_.instance(cell).scopeName + ".$cell" + suffix;
            inside.type = design_.slot(net).type;
            inside.kind = sir::SlotKind::Wire;
            inside.instance = cell;
            const auto privateNet = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
            design_.slots.push_back(std::move(inside));
            for (const auto id : writers) {
                auto& process = design_.process(id);
                for (auto& block : process.blocks)
                    for (auto& in : block.instrs)
                        if (sir::writesSlot(in.op) && !in.operands.empty() &&
                            in.operands[0].kind == sir::Operand::Kind::Slot &&
                            in.operands[0].asSlot() != sir::kNone &&
                            sir::physicalSlot(design_, in.operands[0].asSlot()) == net)
                            in.operands[0].id = privateNet.index();
                for (auto& w : process.writes)
                    if (sir::physicalSlot(design_, w.slot) == net) w.slot = privateNet;
            }
            for (const auto id : devices)
                mosOutputs_.at(id).target.slot = privateNet;
            for (const auto id : relays)
                pathRelays_.at(id).target = privateNet;
            sir::Process relay;
            relay.name = design_.instance(cell).scopeName + ".$relay" + suffix;
            relay.kind = sir::ProcessKind::Cont;
            relay.instance = cell;
            relay.loc = where;
            relay.blocks.resize(1);
            relay.strengthTriggers.push_back({privateNet, 0, 0, 0, 0});
            // One publication per bit, from the least significant; their
            // origins follow one another (finishStrengthNets).
            auto& code = relay.blocks[0].instrs;
            for (std::uint32_t bit = 0; bit < design_.slot(net).type.width; ++bit) {
                const auto value = sir::TempId{relay.numTemps++};
                code.push_back({sir::Op::StrengthLoad,
                                sir::strengthType(1),
                                value,
                                {sir::Operand::slot(privateNet, bit, 1)},
                                where});
                code.push_back(
                    {sir::Op::StrengthDrive,
                     sir::voidType(),
                     sir::kNone,
                     {sir::Operand::strengthOrigin(sir::kNone), sir::Operand::temp(value)},
                     where});
            }
            code.push_back({sir::Op::Ret, sir::voidType(), sir::kNone, {}, where});
            const auto id = sir::ProcessId{static_cast<std::uint32_t>(design_.processes.size())};
            design_.processes.push_back(std::move(relay));
            pathRelays_[id] = {privateNet, net, where};
            relaysOf[net].push_back(id);
            strengthNets_.try_emplace(privateNet, where);
            strengthNets_.try_emplace(net, where);
            for (const auto i : members) {
                auto& row = modulePaths_[i].row;
                row.functional = row.destination;
                row.functional.slot = privateNet;
                row.functionalOwner = id;
            }
        } catch (const Unsupported&) {
            continue;
        }
    }
}

void Lowerer::delayNets() {
    // P6 M1 (UNSPECIFIED_BEHAVIOR.md O13): a delay declared on a net applies
    // to each bit of its value after its drivers are resolved (28.16). The
    // drivers, wherever they are, drive a private net instead: continuous
    // assignments, ports, gates, devices and the relays of module paths, so
    // that a path's published value is one of them. A relay publishes that
    // net's resolved value, strengths and all, as the net's one driver, and
    // the kernel delays each bit of it (net-delay rows). A force stays on
    // the net (Override processes are not drivers). Each element of an array
    // of nets is a net with that delay (6.7.1).
    //
    // P6 M5 (proposal section 8, O16): a network of switches, alias and
    // inout connections is solved from undelayed values, so the net's place
    // in it is the private net too. The readers of the net see the delayed
    // value, and the network does not, nor a force on the net.
    for (const auto& [declared, symbol] : delayedNets_) {
        const auto net = sir::physicalSlot(design_, declared);
        const auto at = symbol->location;
        const auto where = loc(at);
        try {
            if (std::ranges::any_of(design_.netDelays,
                                    [&](const auto& row) { return row.net == net; }))
                continue;
            // The delay is a constant of the net's scope, at its time scale.
            const auto savedScale = b_.scale;
            const auto* savedSymbol = evalSymbol_;
            b_.scale = timeScaleOf(*symbol->getParentScope());
            evalSymbol_ = symbol;
            std::array<std::optional<std::uint64_t>, 3> delays{};
            try {
                delays = delayTicks3(*symbol->getDelay(), at);
            } catch (const Unsupported&) {
                b_.scale = savedScale;
                evalSymbol_ = savedSymbol;
                throw;
            }
            b_.scale = savedScale;
            evalSymbol_ = savedSymbol;
            // P6 M5 (28.16.2): the third delay of a trireg is its decay time,
            // given only with all three; the others delay its transitions to
            // 1 and 0, and the smaller its transitions to x.
            std::optional<std::uint64_t> decay;
            const bool trireg = design_.slot(net).kind == sir::SlotKind::Trireg;
            if (trireg) {
                const auto& control = *symbol->getDelay();
                if (control.kind == ast::TimingControlKind::Delay3 &&
                    control.as<ast::Delay3Control>().expr3 != nullptr) {
                    decay = delays[2];
                    if (!decay) unsupported(at, "a decay time past the largest time");
                }
                delays[2] = !delays[0]   ? delays[1]
                            : !delays[1] ? delays[0]
                                         : std::min(delays[0], delays[1]);
            }
            std::vector<sir::ProcessId> writers, devices, relays;
            for (std::uint32_t i = 0; i < design_.processes.size(); ++i) {
                const auto& process = design_.processes[i];
                if (process.kind == sir::ProcessKind::Override ||
                    std::ranges::none_of(process.writes, [&](const auto& w) {
                        return sir::physicalSlot(design_, w.slot) == net;
                    }))
                    continue;
                if (process.kind != sir::ProcessKind::Cont ||
                    process.parent.kind != sir::Owner::Kind::None)
                    unsupported(at, "net with a delay written by a procedure");
                writers.push_back(sir::ProcessId{i});
            }
            for (const auto& [id, output] : mosOutputs_)
                if (output.target.slot == net) devices.push_back(id);
            for (const auto& [id, relay] : pathRelays_)
                if (relay.target == net) relays.push_back(id);
            // With no driver and no join, the net has nothing to delay, but
            // a trireg holds its charge before the delay, where a force on
            // the net does not reach it (O16).
            const bool joined = std::ranges::any_of(passiveConnections_, [&](const auto& edge) {
                return edge.first.slot == net || edge.second.slot == net;
            });
            if (!trireg && writers.empty() && devices.empty() && relays.empty() && !joined)
                continue;
            sir::Slot inside;
            inside.name = design_.slot(net).name + ".$undelayed";
            inside.type = design_.slot(net).type;
            inside.dims = design_.slot(net).dims;
            inside.kind = design_.slot(net).kind;
            inside.instance = design_.slot(net).instance;
            // The charge is held before the delay: the net shows it after.
            inside.charge = design_.slot(net).charge;
            inside.decay = decay;
            const auto undelayed = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
            design_.slots.push_back(std::move(inside));
            for (const auto id : writers) {
                auto& process = design_.process(id);
                for (auto& block : process.blocks)
                    for (auto& in : block.instrs)
                        if (sir::writesSlot(in.op) && !in.operands.empty() &&
                            in.operands[0].kind == sir::Operand::Kind::Slot &&
                            in.operands[0].asSlot() != sir::kNone &&
                            sir::physicalSlot(design_, in.operands[0].asSlot()) == net)
                            in.operands[0].id = undelayed.index();
                for (auto& w : process.writes)
                    if (sir::physicalSlot(design_, w.slot) == net) w.slot = undelayed;
            }
            for (const auto id : devices)
                mosOutputs_.at(id).target.slot = undelayed;
            for (const auto id : relays)
                pathRelays_.at(id).target = undelayed;
            for (auto& edge : passiveConnections_)
                for (auto* end : {&edge.first, &edge.second})
                    if (end->slot == net) end->slot = undelayed;
            // The kinds its bits took where they are joined (Table 23-1,
            // connectPartialNetPorts) are the private net's.
            for (auto it = portBits_.lower_bound({net, 0, 0});
                 it != portBits_.end() && std::get<0>(it->first) == net;) {
                portBits_.emplace(NetBit{undelayed, std::get<1>(it->first), std::get<2>(it->first)},
                                  it->second);
                it = portBits_.erase(it);
            }
            sir::Process relay;
            relay.name = design_.slot(net).name + ".$netdelay";
            relay.kind = sir::ProcessKind::Cont;
            relay.instance = design_.slot(net).instance;
            relay.loc = where;
            relay.blocks.resize(1);
            relay.strengthTriggers.push_back({undelayed, 0, 0, 0, 0});
            // One publication per bit, from the least significant; their
            // origins follow one another (finishStrengthNets).
            auto& code = relay.blocks[0].instrs;
            const auto width = design_.slot(net).type.width;
            for (std::uint32_t bit = 0; bit < sir::elementCount(design_.slot(net)) * width; ++bit) {
                const auto value = sir::TempId{relay.numTemps++};
                auto source = sir::Operand::slot(undelayed, bit % width, 1);
                if (!design_.slot(net).dims.empty()) {
                    source.firstElem = bit / width;
                    source.numElems = 1;
                }
                code.push_back(
                    {sir::Op::StrengthLoad, sir::strengthType(1), value, {source}, where});
                code.push_back(
                    {sir::Op::StrengthDrive,
                     sir::voidType(),
                     sir::kNone,
                     {sir::Operand::strengthOrigin(sir::kNone), sir::Operand::temp(value)},
                     where});
            }
            code.push_back({sir::Op::Ret, sir::voidType(), sir::kNone, {}, where});
            const auto id = sir::ProcessId{static_cast<std::uint32_t>(design_.processes.size())};
            design_.processes.push_back(std::move(relay));
            pathRelays_[id] = {undelayed, net, where};
            strengthNets_.try_emplace(undelayed, where);
            strengthNets_.try_emplace(net, where);
            design_.netDelays.push_back({net, undelayed, sir::kNone, id, delays, where});
        } catch (const Unsupported&) {
            continue;
        }
    }
}

void Lowerer::finishNetDelays() {
    // A relay's origins follow one another from its first (finishStrengthNets).
    for (auto& row : design_.netDelays)
        for (std::uint32_t i = 0; i < design_.strengthOrigins.size(); ++i)
            if (design_.strengthOrigins[i].owner == row.relay) {
                row.origin = sir::StrengthOriginId{i};
                break;
            }
}

void Lowerer::delayVariablePort(sir::InstanceId cell, sir::SlotId variable,
                                const std::vector<std::size_t>& members, slang::SourceLocation at,
                                sir::SourceLoc where) {
    // P6 M1 (O12): an output variable keeps its procedural meaning, and the
    // paths delay it where its value leaves the cell. A relay reads the
    // variable bit by bit and publishes it with strong strength, as a port
    // connection from a variable drives (23.3.3), on a private net; the
    // port copies that net out instead of the variable. A port with nothing
    // connected has nothing to delay.
    const auto ports = outputVariablePorts_.find(variable);
    if (ports == outputVariablePorts_.end()) {
        for (const auto i : members)
            modulePaths_[i].row.functionalOwner = sir::kNone;
        return;
    }
    const auto type = design_.slot(variable).type;
    const auto netType = sir::isFourState(type) ? type : sir::otherDomain(type);
    sir::Slot outside;
    outside.name = design_.instance(cell).scopeName + ".$port" + std::to_string(variable.index());
    outside.type = netType;
    outside.kind = sir::SlotKind::Wire;
    outside.instance = cell;
    const auto privateNet = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
    design_.slots.push_back(std::move(outside));
    sir::Process relay;
    relay.name = design_.instance(cell).scopeName + ".$relay" + std::to_string(variable.index());
    relay.kind = sir::ProcessKind::Cont;
    relay.instance = cell;
    relay.loc = where;
    relay.blocks.resize(1);
    relay.triggers.push_back({{variable, 0, 0, 0, 0}, sir::Edge::Any});
    const auto strong = constant(sir::u2(3), 6).op;
    auto& code = relay.blocks[0].instrs;
    for (std::uint32_t bit = 0; bit < type.width; ++bit) {
        auto value = sir::TempId{relay.numTemps++};
        const auto bitType = sir::isFourState(type) ? sir::u4(1) : sir::u2(1);
        code.push_back(
            {sir::Op::Load, bitType, value, {sir::Operand::slot(variable, bit, 1)}, where});
        if (!sir::isFourState(type)) {
            const auto wide = sir::TempId{relay.numTemps++};
            code.push_back({sir::Op::To4, sir::u4(1), wide, {sir::Operand::temp(value)}, where});
            value = wide;
        }
        const auto made = sir::TempId{relay.numTemps++};
        code.push_back({sir::Op::StrengthMake,
                        sir::strengthType(1),
                        made,
                        {sir::Operand::temp(value), strong, strong},
                        where});
        code.push_back({sir::Op::StrengthDrive,
                        sir::voidType(),
                        sir::kNone,
                        {sir::Operand::strengthOrigin(sir::kNone), sir::Operand::temp(made)},
                        where});
    }
    code.push_back({sir::Op::Ret, sir::voidType(), sir::kNone, {}, where});
    const auto id = sir::ProcessId{static_cast<std::uint32_t>(design_.processes.size())};
    design_.processes.push_back(std::move(relay));
    // The port loads the private net in place of the variable. A two-state
    // variable's port was lowered to widen the variable into four states at
    // once (the Out connection of lowerPortConnections): the private net is
    // that widened value.
    for (const auto port : ports->second) {
        auto& process = design_.process(port);
        for (auto& block : process.blocks) {
            auto& code = block.instrs;
            for (std::size_t i = 0; i < code.size(); ++i) {
                auto& in = code[i];
                if (in.op != sir::Op::Load || in.operands.size() != 1 ||
                    in.operands[0].kind != sir::Operand::Kind::Slot ||
                    in.operands[0].asSlot() != variable)
                    continue;
                in.operands[0].id = privateNet.index();
                if (sir::isFourState(type)) continue;
                const auto& widen = code.at(i + 1);
                if (widen.op != sir::Op::To4 || widen.operands.size() != 1 ||
                    widen.operands[0].kind != sir::Operand::Kind::Temp ||
                    widen.operands[0].id != in.result.index())
                    unsupported(at, "this connection of a delayed two-state variable");
                in.result = widen.result;
                in.type = netType;
                code.erase(code.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            }
        }
        for (auto& trigger : process.triggers)
            if (trigger.range.slot == variable) trigger.range.slot = privateNet;
    }
    pathRelays_[id] = {variable, privateNet, where, true};
    strengthNets_.try_emplace(privateNet, where);
    for (const auto i : members) {
        auto& row = modulePaths_[i].row;
        row.functional = row.destination;
        row.functionalOwner = id;
    }
}

void Lowerer::finishModulePaths() {
    if (numErrors_ != 0) return;
    std::map<sir::ProcessId, std::uint32_t> firstOrigin;
    for (std::uint32_t i = 0; i < design_.strengthOrigins.size(); ++i)
        firstOrigin.try_emplace(design_.strengthOrigins[i].owner, i);
    const auto ends = [](const sir::ModulePath& row) {
        const auto range = [](const sir::SlotRange& r) {
            return std::tuple{r.slot, r.firstElem, r.numElems, r.lsb, r.width};
        };
        return std::tuple{row.instance, row.sourceDeclaration, row.destinationDeclaration,
                          range(row.source), range(row.destination)};
    };
    std::set<decltype(ends(std::declval<const sir::ModulePath&>()))> unconditional;
    for (const auto& pending : modulePaths_)
        if (pending.row.enable == sir::ModulePathEnable::Always &&
            pending.row.edge == sir::Edge::Any)
            unconditional.insert(ends(pending.row));
    for (auto& pending : modulePaths_) {
        auto row = pending.row;
        const auto at = pending.symbol->location;
        try {
            if (row.functionalOwner == sir::kNone) continue;
            // The relay's origins are one per bit of its private net, from
            // the least significant.
            if (const auto first = firstOrigin.find(row.functionalOwner);
                first != firstOrigin.end())
                row.origin = sir::StrengthOriginId{first->second + row.functional.lsb};
            if (row.origin == sir::kNone)
                unsupported(at, "specify destination without its original physical origin");
            // A path declared twice is two paths (O12). 30.4.4.4: the
            // paths that correspond to ifnone are conditional, simple or
            // edge-sensitive. An unconditional simple path beside it is
            // illegal; an unconditional edge-sensitive one does not turn it
            // off (O12).
            if (row.enable == sir::ModulePathEnable::IfNone && unconditional.contains(ends(row)))
                declarationError(at, "ifnone path with an unconditional simple path for the same "
                                     "input and output (IEEE 1800-2023 30.4.4.4)");
            design_.modulePaths.push_back(row);
        } catch (const Unsupported&) {
            continue;
        }
    }
}
}  // namespace kirimasim::front
