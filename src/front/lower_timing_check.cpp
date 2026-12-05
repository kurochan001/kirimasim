// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The timing checks of 31.3 and 31.4 as SIR rows (P6 M3, SIR_SPEC.md 5;
// the readings are UNSPECIFIED_BEHAVIOR.md O8 to O11). The rule of each
// check is the kernel's (timing_check.cpp); here each argument is read once,
// the same way in every instance.
#include <cmath>
#include <optional>
#include <string>

#include "kirimasim/sir/module_path.h"
#include "kirimasim/sir/timescale.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/symbols/VariableSymbols.h"
#include "slang/syntax/SyntaxNode.h"

namespace kirimasim::front {
namespace {
using Kind = ast::SystemTimingCheckKind;

sir::TimingCheckKind sirKind(Kind kind) {
    switch (kind) {
        case Kind::Setup: return sir::TimingCheckKind::Setup;
        case Kind::Hold: return sir::TimingCheckKind::Hold;
        case Kind::SetupHold: return sir::TimingCheckKind::SetupHold;
        case Kind::Removal: return sir::TimingCheckKind::Removal;
        case Kind::Recovery: return sir::TimingCheckKind::Recovery;
        case Kind::RecRem: return sir::TimingCheckKind::RecRem;
        case Kind::Skew: return sir::TimingCheckKind::Skew;
        case Kind::TimeSkew: return sir::TimingCheckKind::TimeSkew;
        case Kind::FullSkew: return sir::TimingCheckKind::FullSkew;
        case Kind::Period: return sir::TimingCheckKind::Period;
        case Kind::Width: return sir::TimingCheckKind::Width;
        case Kind::NoChange: return sir::TimingCheckKind::NoChange;
        case Kind::Unknown: break;
    }
    return sir::TimingCheckKind::Setup;
}

/// One side of an edge descriptor of 31.5 as 0, 1 or 2 (x or z).
std::optional<int> descriptorValue(char c) {
    switch (c) {
        case '0': return 0;
        case '1': return 1;
        case 'x':
        case 'X':
        case 'z':
        case 'Z': return 2;
        default: return std::nullopt;
    }
}

// The values of a condition's least significant bit that enable an event,
// as the bits 0, 1, 2 (z) and 3 (x) (31.7, O9).
constexpr std::uint8_t kEnable0 = 1, kEnable1 = 2, kEnableZ = 4, kEnableX = 8;
}  // namespace

void Lowerer::lowerTimingCheck(const ast::SystemTimingCheckSymbol& check, sir::InstanceId instance,
                               const ast::InstanceSymbol& cell) {
    const auto sl = check.location;
    std::string name{ast::toString(check.timingCheckKind)};
    for (auto& c : name)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    name = "$" + name;
    if (cell.getDefinition().definitionKind != ast::DefinitionKind::Module)
        unsupported(sl, "timing checks outside a module");
    const auto args = check.getArguments();
    const auto arg = [&](std::size_t i) -> const ast::SystemTimingCheckSymbol::Arg* {
        return i < args.size() && args[i].expr != nullptr ? &args[i] : nullptr;
    };
    const auto kind = check.timingCheckKind;
    if (kind == Kind::Unknown) unsupported(sl, "timing check of this kind");
    const bool single = kind == Kind::Width || kind == Kind::Period;

    // A terminal: a net of the instance, whole or a constant select of a
    // one-dimensional packed vector (31.8). Its local declaration is kept
    // as module paths keep theirs.
    const auto terminal = [&](const ast::Expression& expr) {
        const auto at = expr.sourceRange.start();
        const auto key = terminalKey(expr);
        if (!key || key->symbol->kind != ast::SymbolKind::Net)
            unsupported(at, "timing-check terminal other than a net or a constant select of one");
        const auto& net = key->symbol->as<ast::NetSymbol>();
        const auto& type = net.getType();
        if (!type.isIntegral() || !type.isFourState())
            unsupported(at, "timing-check terminal that is not a four-state integral net");
        if (!slots_.contains(&net) || declaringInstance(net) != instance_)
            unsupported(at, "timing-check terminal outside its module");
        const auto declaration = modulePathDeclaration(net);
        const auto slot = sir::physicalSlot(design_, declaration);
        const auto width = static_cast<std::uint32_t>(type.getBitWidth());
        std::uint32_t lsb = 0, bits = width;
        if (key->kind != 0) {
            if (!type.isPredefinedInteger() && !type.isSimpleBitVector())
                unsupported(at, "select of a timing-check terminal that is not a simple vector");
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
            if (!range.containsPoint(static_cast<std::int32_t>(low)) ||
                !range.containsPoint(static_cast<std::int32_t>(high)))
                unsupported(at, "select of a timing-check terminal outside its range");
            const auto a = range.translateIndex(static_cast<std::int32_t>(low));
            const auto b = range.translateIndex(static_cast<std::int32_t>(high));
            lsb = static_cast<std::uint32_t>(std::min(a, b));
            bits = static_cast<std::uint32_t>(std::max(a, b) - std::min(a, b) + 1);
        }
        return std::pair{sir::SlotRange{slot, 0, 1, lsb, bits}, declaration};
    };

    // 6.10 declares implicit nets in no argument of a timing check but a
    // delayed signal (31.9.4). slang makes one for an undeclared name in an
    // event or a condition too, for other tools' sake; here that name is an
    // error, so that a misspelled name does not turn a check off unseen. An
    // implicit net that 6.10 does declare, at a gate's terminal for example,
    // has its declaring syntax outside every specify block, and stays legal.
    const auto madeHere = [](const ast::NetSymbol& net) {
        if (!net.isImplicit) return false;
        for (const auto* node = net.getSyntax(); node != nullptr; node = node->parent)
            if (node->kind == slang::syntax::SyntaxKind::SpecifyBlock) return true;
        return false;
    };
    const auto declared = [&](const ast::Expression& expr, std::string_view role) {
        const ast::NamedValueExpression* found = nullptr;
        auto visitor = ast::makeVisitor([&](auto&, const ast::NamedValueExpression& named) {
            if (found == nullptr && named.symbol.kind == ast::SymbolKind::Net &&
                madeHere(named.symbol.as<ast::NetSymbol>()))
                found = &named;
        });
        expr.visit(visitor);
        if (found != nullptr)
            declarationError(found->sourceRange.start(),
                             "undeclared name '" + std::string(found->symbol.name) + "' in " +
                                 std::string(role) +
                                 " of a timing check, where no implicit net is declared "
                                 "(IEEE 1800-2023 6.10)");
    };

    // A condition: the forms of 31.7, read on the least significant bit.
    // The plain form, `~`, `===` and `!==` enable on a known true
    // comparison; `==` and `!=` also on x or z (O9). The timestamp and
    // timecheck conditions of 31.9.2 are read the same way.
    const auto condition = [&](const ast::Expression& written) {
        declared(written, "a condition");
        const ast::Expression* expr = &written;
        std::uint8_t enable = kEnable1;
        const auto scalar = [&](const ast::Expression& x) -> std::optional<bool> {
            const auto cv = constantValue(x);
            if (!cv || !cv->isInteger() || cv->integer().hasUnknown()) return std::nullopt;
            const auto& v = cv->integer();
            if (v == slang::SVInt(v.getBitWidth(), 0, v.isSigned())) return false;
            if (v == slang::SVInt(v.getBitWidth(), 1, v.isSigned())) return true;
            return std::nullopt;
        };
        if (expr->kind == ast::ExpressionKind::UnaryOp &&
            expr->as<ast::UnaryExpression>().op == ast::UnaryOperator::BitwiseNot) {
            expr = &expr->as<ast::UnaryExpression>().operand();
            enable = kEnable0;
        } else if (expr->kind == ast::ExpressionKind::BinaryOp) {
            const auto& b = expr->as<ast::BinaryExpression>();
            const bool comparison = b.op == ast::BinaryOperator::Equality ||
                                    b.op == ast::BinaryOperator::Inequality ||
                                    b.op == ast::BinaryOperator::CaseEquality ||
                                    b.op == ast::BinaryOperator::CaseInequality;
            std::optional<bool> constant;
            const ast::Expression* operand = nullptr;
            if (comparison) {
                constant = scalar(b.right());
                operand = &b.left();
                if (!constant) {
                    constant = scalar(b.left());
                    operand = &b.right();
                }
                if (!constant) operand = nullptr;
            }
            if (operand != nullptr) {
                const std::uint8_t is = *constant ? kEnable1 : kEnable0;
                const std::uint8_t isNot = *constant ? kEnable0 : kEnable1;
                expr = operand;
                switch (b.op) {
                    case ast::BinaryOperator::Equality: enable = is | kEnableZ | kEnableX; break;
                    case ast::BinaryOperator::Inequality:
                        enable = isNot | kEnableZ | kEnableX;
                        break;
                    case ast::BinaryOperator::CaseEquality: enable = is; break;
                    default: enable = isNot; break;
                }
            }
        }
        return std::pair{modulePathCondition(*expr, written.sourceRange.start()), enable};
    };

    // An event: its terminal, edges (31.5) and condition (31.7).
    const auto event = [&](const ast::SystemTimingCheckSymbol::Arg& a) {
        sir::TimingCheckEvent e;
        declared(*a.expr, "an event");
        std::tie(e.terminal, e.declaration) = terminal(*a.expr);
        std::string text;
        switch (a.edge) {
            case ast::EdgeKind::None: break;
            case ast::EdgeKind::PosEdge:
                e.edges = sir::kTimingPosedge;
                text = "posedge ";
                break;
            case ast::EdgeKind::NegEdge:
                e.edges = sir::kTimingNegedge;
                text = "negedge ";
                break;
            case ast::EdgeKind::BothEdges:
                if (a.edgeDescriptors.empty()) {
                    e.edges = sir::kTimingPosedge | sir::kTimingNegedge;
                    text = "edge ";
                    break;
                }
                text = "edge [";
                for (std::size_t i = 0; i < a.edgeDescriptors.size(); ++i) {
                    const auto& d = a.edgeDescriptors[i];
                    const auto from = descriptorValue(d[0]), to = descriptorValue(d[1]);
                    if (!from || !to || *from == *to)
                        unsupported(a.expr->sourceRange.start(), "edge descriptor of this form");
                    if (*from == 0)
                        e.edges |= *to == 1 ? sir::kTimingEdge01 : sir::kTimingEdge0x;
                    else if (*from == 1)
                        e.edges |= *to == 0 ? sir::kTimingEdge10 : sir::kTimingEdge1x;
                    else
                        e.edges |= *to == 0 ? sir::kTimingEdgeX0 : sir::kTimingEdgeX1;
                    if (i != 0) text += ", ";
                    text += d[0];
                    text += d[1];
                }
                text += "] ";
                break;
        }
        e.text = text + sourceText(a.expr->sourceRange);
        if (a.condition != nullptr) std::tie(e.condition, e.enable) = condition(*a.condition);
        return e;
    };

    // A limit in global ticks after selection, scaling and rounding (30.5.1,
    // 3.14.1); `negative` says that the constant was below 0, and the
    // result is then its magnitude.
    const auto limit = [&](const ast::Expression& expr, bool& negative) -> std::int64_t {
        const auto at = expr.sourceRange.start();
        const auto cv = constantValue(expr);
        if (!cv) unsupported(at, "timing-check limit that is not a constant");
        negative = false;
        std::optional<std::uint64_t> ticks;
        if (cv->isInteger()) {
            const auto& v = cv->integer();
            if (v.hasUnknown()) return 0;
            negative = v.isSigned() && v.isNegative();
            const auto magnitude = negative ? -v : v;
            if (magnitude.getActiveBits() > 63)
                unsupported(at, "timing-check limit past the largest time");
            ticks = sir::delayTicks(*magnitude.as<std::uint64_t>(), timeScale(), precision());
        } else if (cv->isReal() || cv->isShortReal()) {
            const double r = cv->isReal() ? double(cv->real()) : double(cv->shortReal());
            if (std::isnan(r) || std::isinf(r)) return 0;
            negative = r < 0;
            ticks = sir::delayTicksReal(std::fabs(r), timeScale(), precision());
        } else {
            unsupported(at, "timing-check limit of this type");
        }
        if (!ticks || *ticks > static_cast<std::uint64_t>(INT64_MAX))
            unsupported(at, "timing-check limit past the largest time");
        return static_cast<std::int64_t>(*ticks);
    };
    // A limit whose table says non-negative: a negative one is 0, so the
    // check never reports (O11). slang warns on all but $setuphold and
    // $recrem, which warn here until negative timing checks (P6 M4).
    const auto nonNegative = [&](std::size_t i) -> std::int64_t {
        const auto* a = arg(i);
        if (a == nullptr) return 0;
        bool negative = false;
        const auto value = limit(*a->expr, negative);
        if (!negative) return value;
        if (kind == Kind::SetupHold || kind == Kind::RecRem)
            warning(a->expr->sourceRange.start(),
                    "negative limit of " + name +
                        " used as 0 until negative timing checks are supported "
                        "[kirima-negative-timing-limit]");
        return 0;
    };
    const auto flag = [&](std::size_t i) {
        const auto* a = arg(i);
        if (a == nullptr) return false;
        const auto cv = constantValue(*a->expr);
        if (!cv || !cv->isInteger() || cv->integer().hasUnknown())
            unsupported(a->expr->sourceRange.start(),
                        "flag of " + name + " that is not a known constant");
        return static_cast<bool>(cv->integer() != slang::SVInt(cv->integer().getBitWidth(), 0,
                                                               cv->integer().isSigned()));
    };

    sir::TimingCheck row;
    row.instance = instance;
    row.kind = sirKind(kind);
    row.loc = loc(sl);
    const auto* first = arg(0);
    const auto* second = single ? nullptr : arg(1);
    if (first == nullptr || (!single && second == nullptr))
        unsupported(sl, name + " without its events");
    if (kind == Kind::Setup) {
        row.data = event(*first);  // $setup(data, reference, limit) (31.3.1)
        row.reference = event(*second);
    } else {
        row.reference = event(*first);
        if (!single) row.data = event(*second);
    }
    std::size_t notifier = 3;
    switch (kind) {
        case Kind::Setup:
        case Kind::Hold:
        case Kind::Removal:
        case Kind::Recovery:
        case Kind::Skew: row.limits[0] = nonNegative(2); break;
        case Kind::SetupHold:
        case Kind::RecRem:
            row.limits[0] = nonNegative(2);
            row.limits[1] = nonNegative(3);
            notifier = 4;
            // The timestamp and timecheck conditions (31.9.2). Until P6 M4
            // the delayed signals stay copies, and the event that comes
            // first in each part is the one of the undelayed signals.
            if (const auto* a = arg(5))
                std::tie(row.timestampCondition, row.timestampEnable) = condition(*a->expr);
            if (const auto* a = arg(6))
                std::tie(row.timecheckCondition, row.timecheckEnable) = condition(*a->expr);
            break;
        case Kind::TimeSkew:
            row.limits[0] = nonNegative(2);
            row.eventBased = flag(4);
            row.remainActive = flag(5);
            break;
        case Kind::FullSkew:
            row.limits[0] = nonNegative(2);
            row.limits[1] = nonNegative(3);
            row.eventBased = flag(5);
            row.remainActive = flag(6);
            notifier = 4;
            break;
        case Kind::Period:
            row.limits[0] = nonNegative(1);
            notifier = 2;
            break;
        case Kind::Width:
            row.limits[0] = nonNegative(1);
            row.threshold = static_cast<std::uint64_t>(nonNegative(2));
            if ((row.reference.edges & sir::reversedTimingEdges(row.reference.edges)) != 0)
                unsupported(first->expr->sourceRange.start(),
                            "$width whose edge overlaps its opposite edge");
            break;
        case Kind::NoChange: {
            bool negative = false;
            const auto* start = arg(2);
            const auto* end = arg(3);
            if (start == nullptr || end == nullptr) unsupported(sl, "$nochange without offsets");
            const auto s = limit(*start->expr, negative);
            row.limits[0] = negative ? -s : s;
            const auto e = limit(*end->expr, negative);
            if (negative)
                unsupported(end->expr->sourceRange.start(), "negative $nochange end offset");
            row.limits[1] = e;
            notifier = 4;
            break;
        }
        case Kind::Unknown: break;
    }
    if (const auto* n = arg(notifier)) {
        const ast::Expression* expr = n->expr;
        if (expr->kind == ast::ExpressionKind::Assignment)
            expr = &expr->as<ast::AssignmentExpression>().left();
        const auto at = expr->sourceRange.start();
        const auto* symbol = namedSymbol(*expr);
        if (symbol == nullptr || symbol->kind != ast::SymbolKind::Variable ||
            !slots_.contains(&symbol->as<ast::ValueSymbol>()) ||
            declaringInstance(symbol->as<ast::ValueSymbol>()) != instance_)
            unsupported(at, "notifier other than a variable of the module");
        const auto& type = symbol->as<ast::VariableSymbol>().getType();
        if (!type.isIntegral() || type.getBitWidth() != 1)
            unsupported(at, "notifier wider than one bit");
        const auto slot = slots_.at(&symbol->as<ast::ValueSymbol>());
        if (design_.slot(slot).kind != sir::SlotKind::Var ||
            design_.slot(slot).viewOf != sir::kNone)
            unsupported(at, "notifier other than a static variable");
        row.notifier = {slot, 0, 1, 0, 1};
    }
    design_.timingChecks.push_back(std::move(row));
}
}  // namespace kirimasim::front
