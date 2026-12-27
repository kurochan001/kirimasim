// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The timing checks of 31.3 and 31.4 as SIR rows (P6 M3, SIR_SPEC.md 5;
// the readings are UNSPECIFIED_BEHAVIOR.md O8 to O11). The rule of each
// check is the kernel's (timing_check.cpp); here each argument is read once,
// the same way in every instance.
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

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

std::optional<std::int64_t> Lowerer::timingLimit(const slang::ConstantValue& value,
                                                 bool& negative) {
    negative = false;
    std::optional<std::uint64_t> ticks;
    if (value.isInteger()) {
        const auto& v = value.integer();
        if (v.hasUnknown()) return 0;
        negative = v.isSigned() && v.isNegative();
        const auto magnitude = negative ? -v : v;
        if (magnitude.getActiveBits() > 63) return std::nullopt;
        // At most 63 active bits: the value fits.
        ticks =
            sir::delayTicks(magnitude.as<std::uint64_t>().value_or(0), timeScale(), precision());
    } else {
        const double r = value.isReal() ? double(value.real()) : double(value.shortReal());
        if (std::isnan(r) || std::isinf(r)) return 0;
        negative = r < 0;
        ticks = sir::delayTicksReal(std::fabs(r), timeScale(), precision());
    }
    if (!ticks || *ticks > static_cast<std::uint64_t>(INT64_MAX)) return std::nullopt;
    return static_cast<std::int64_t>(*ticks);
}

Lowerer::PendingTimingCheck Lowerer::lowerTimingCheck(const ast::SystemTimingCheckSymbol& check,
                                                      sir::InstanceId instance,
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

    // A terminal: a net or a variable of the instance, whole or a constant
    // select of a one-dimensional packed vector (31.8), as module paths read
    // theirs.
    const ast::ValueSymbol* net = nullptr;  // the signal of the latest terminal
    const auto terminal = [&](const ast::Expression& expr) {
        const auto found = specifyTerminal(expr, "timing-check terminal", false, true);
        net = found.symbol;
        return std::pair{found.bits, found.declaration};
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
        return std::pair{staticCondition(*expr, written.sourceRange.start(), ConditionUse::Specify),
                         enable};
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

    const auto limit = [&](const ast::Expression& expr, bool& negative) {
        const auto at = expr.sourceRange.start();
        const auto cv = constantValue(expr);
        if (!cv) unsupported(at, "timing-check limit that is not a constant");
        if (!cv->isInteger() && !cv->isReal() && !cv->isShortReal())
            unsupported(at, "timing-check limit of this type");
        const auto ticks = timingLimit(*cv, negative);
        if (!ticks) unsupported(at, "timing-check limit past the largest time");
        return *ticks;
    };
    // A limit whose table says non-negative: a negative one is 0, so the
    // check never reports (O11). slang warns on all but $setuphold and
    // $recrem, which warn here when --negative-timing-checks is off; with it
    // on, theirs keep their sign (31.9; planNegativeTimingChecks).
    const auto nonNegative = [&](std::size_t i) -> std::int64_t {
        const auto* a = arg(i);
        if (a == nullptr) return 0;
        bool negative = false;
        const auto value = limit(*a->expr, negative);
        if (!negative) return value;
        if (kind == Kind::SetupHold || kind == Kind::RecRem) {
            if (negativeTimingChecks_) return -value;
            warning(a->expr->sourceRange.start(),
                    "negative limit of " + name +
                        " used as 0; --negative-timing-checks=on uses it "
                        "[kirima-negative-timing-limit]");
        }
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

    PendingTimingCheck pending;
    pending.symbol = &check;
    auto& row = pending.row;
    row.instance = instance;
    row.kind = sirKind(kind);
    row.loc = loc(sl);
    const auto* first = arg(0);
    const auto* second = single ? nullptr : arg(1);
    if (first == nullptr || (!single && second == nullptr))
        unsupported(sl, name + " without its events");
    // P6 M7: the terminals and limits as written, for VPI.
    sir::WrittenTimingCheck written;
    // P6 M6: the conditions as written, which SDF matches (section 7 of its
    // proposal); buildForeignReflection drops them without $sdf_annotate.
    const auto tree = [&](const ast::SystemTimingCheckSymbol::Arg* a) {
        return a != nullptr && a->condition != nullptr ? conditionTree(*a->condition)
                                                       : std::vector<sir::ConditionNode>{};
    };
    if (kind == Kind::Setup) {
        written.dataCondition = tree(first);
        written.referenceCondition = tree(second);
    } else {
        written.referenceCondition = tree(first);
        if (!single) written.dataCondition = tree(second);
    }
    if (kind == Kind::Setup) {
        row.data = event(*first);  // $setup(data, reference, limit) (31.3.1)
        pending.data = net;
        written.data = writtenTerminal(*first->expr, row.data.declaration);
        row.reference = event(*second);
        pending.reference = net;
        written.reference = writtenTerminal(*second->expr, row.reference.declaration);
    } else {
        row.reference = event(*first);
        pending.reference = net;
        written.reference = writtenTerminal(*first->expr, row.reference.declaration);
        if (!single) {
            row.data = event(*second);
            pending.data = net;
            written.data = writtenTerminal(*second->expr, row.data.declaration);
        }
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
            // The timestamp and timecheck conditions (31.9.2): in each part
            // they enable the event that comes first and the one that comes
            // second, of the delayed signals when there are delays.
            if (const auto* a = arg(5)) {
                std::tie(row.timestampCondition, row.timestampEnable) = condition(*a->expr);
                written.timestampCondition = conditionTree(*a->expr);
            }
            if (const auto* a = arg(6)) {
                std::tie(row.timecheckCondition, row.timecheckEnable) = condition(*a->expr);
                written.timecheckCondition = conditionTree(*a->expr);
            }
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
        written.notifier = sir::WrittenTerminal{slot};
    }
    // The limits in the order of the arguments, as written: before O11
    // makes a negative one 0 and O14 adjusts them (VPI_SPEC.md, P6 M7).
    std::vector<const ast::Expression*> limits;
    const auto asWritten = [&](std::size_t i) -> std::int64_t {
        const auto* a = arg(i);
        limits.push_back(a != nullptr ? a->expr : nullptr);
        if (a == nullptr) return 0;
        bool negative = false;
        const auto value = limit(*a->expr, negative);
        return negative ? -value : value;
    };
    switch (kind) {
        case Kind::Period:
        case Kind::Width: written.limits = {asWritten(1), 0}; break;
        case Kind::SetupHold:
        case Kind::RecRem:
        case Kind::FullSkew:
        case Kind::NoChange: written.limits = {asWritten(2), asWritten(3)}; break;
        default: written.limits = {asWritten(2), 0}; break;
    }
    written.choices = delayChoices(limits, [&](const slang::ConstantValue& value) {
        bool negative = false;
        const auto ticks = timingLimit(value, negative);
        return ticks && negative ? std::optional(-*ticks) : ticks;
    });
    row.written = written;
    return pending;
}

void Lowerer::finishTimingChecks(std::vector<PendingTimingCheck>& checks) {
    if (negativeTimingChecks_) planNegativeTimingChecks(checks);
    for (auto& c : checks) {
        checkOf_.emplace(c.symbol, static_cast<std::uint32_t>(design_.timingChecks.size()));
        design_.timingChecks.push_back(std::move(c.row));
    }
}
}  // namespace kirimasim::front

namespace kirimasim::front {
namespace {
using SirKind = sir::TimingCheckKind;

bool skewKind(SirKind kind) {
    return kind == SirKind::Skew || kind == SirKind::TimeSkew || kind == SirKind::FullSkew;
}
}  // namespace

void Lowerer::planNegativeTimingChecks(std::vector<PendingTimingCheck>& checks) {
    // 31.9.1, UNSPECIFIED_BEHAVIOR O14, P6 M6 step 2b. The kernel solves the
    // delays of the bits of the terminals of $setuphold and $recrem from the
    // limits as written, at the start of the run and after each write of
    // limits (kernel::solveNegativeTiming). Here, each net that a
    // $setuphold or $recrem of the instance names gets a delay line whose
    // delays and mask the kernel writes, and every check but the skew
    // checks names the lines of its terminals' nets.
    const auto combined = [](const PendingTimingCheck& c) {
        return c.row.kind == SirKind::SetupHold || c.row.kind == SirKind::RecRem;
    };
    if (std::ranges::none_of(checks, combined)) return;
    // The limits follow the terminals: one for $width and $period, two for
    // the others (31.3, 31.4).
    const auto limitAt = [](const PendingTimingCheck& c, std::size_t index) {
        const bool single = c.row.kind == SirKind::Width || c.row.kind == SirKind::Period;
        return c.symbol->getArguments()[(single ? 1 : 2) + index].expr->sourceRange.start();
    };
    for (const auto& c : checks) {
        if (!combined(c)) continue;
        for (const auto* net : {c.reference, c.data}) {
            if (net == nullptr || delayedSignals_.contains(net)) continue;
            const auto declaration = modulePathDeclaration(*net);
            const auto original = sir::physicalSlot(design_, declaration);
            // Copies: the slots below grow design_.slots.
            const auto name = design_.slot(declaration).name;
            const auto owner = design_.slot(declaration).instance;
            const auto where = c.row.loc;
            // A line holds four states, those of a net on it, also when
            // its original is a two-state variable.
            const auto read = design_.slot(original).type;
            const auto width = read.width;
            const auto type = sir::isFourState(read) ? read : sir::u4(width);
            if (width != static_cast<std::uint32_t>(net->getType().getBitWidth()))
                unsupported(net->location, "delayed signal of a net whose storage is wider");
            const auto slot = [&](const std::string& suffix, sir::Type t, sir::SlotKind kind) {
                sir::Slot s;
                s.name = name + suffix;
                s.type = t;
                s.kind = kind;
                s.instance = owner;
                design_.slots.push_back(std::move(s));
                return sir::SlotId{static_cast<std::uint32_t>(design_.slots.size() - 1)};
            };
            sir::DelayLine line;
            line.instance = owner;
            line.original = original;
            line.queue = slot(".$queue", type, sir::SlotKind::Var);
            line.delays = slot(".$delays", sir::u2(64 * width), sir::SlotKind::Var);
            line.mask = slot(".$mask", sir::u2(width), sir::SlotKind::Var);
            line.delayed = slot(".$delayed", type, sir::SlotKind::Wire);
            line.loc = where;
            const auto load = [&](sir::Process& p, sir::SlotId from, sir::Type t) {
                const auto value = sir::TempId{p.numTemps++};
                p.blocks.back().instrs.push_back(
                    {sir::Op::Load, t, value, {sir::Operand::slot(from)}, where});
                return value;
            };
            const auto signal = [&](sir::Process& p) {
                const auto value = load(p, original, read);
                if (sir::isFourState(read)) return value;
                const auto wide = sir::TempId{p.numTemps++};
                p.blocks.back().instrs.push_back(
                    {sir::Op::To4, type, wide, {sir::Operand::temp(value)}, where});
                return wide;
            };
            const auto bit = [&](sir::Process& p, sir::TempId whole, sir::Type t,
                                 std::uint32_t lsb) {
                const auto part = sir::TempId{p.numTemps++};
                const auto at = constant(sir::u2(32), lsb);
                p.blocks.back().instrs.push_back(
                    {sir::Op::Partsel, t, part, {sir::Operand::temp(whole), at.op}, where});
                return part;
            };
            // The delay: with a delay on some bit, each change of the
            // original is a nonblocking update of each bit of the queue due
            // after that bit's delay, with no pulse filtering (SCHEDULER_SPEC
            // P6 M4).
            sir::Process delay;
            delay.name = name + ".$delay";
            delay.kind = sir::ProcessKind::Comb;
            delay.instance = owner;
            delay.loc = where;
            delay.triggers.push_back({{original, 0, 0, 0, 0}});
            delay.writes.push_back({line.queue, 0, 0, 0, 0});
            delay.blocks.resize(1);
            {
                const auto mask = load(delay, line.mask, sir::u2(width));
                const auto any = sir::TempId{delay.numTemps++};
                delay.blocks[0].instrs.push_back(
                    {sir::Op::Ror, sir::u2(1), any, {sir::Operand::temp(mask)}, where});
                delay.blocks[0].instrs.push_back(
                    {sir::Op::BrIf,
                     sir::voidType(),
                     sir::kNone,
                     {sir::Operand::temp(any), sir::Operand::block(sir::BlockId{1}),
                      sir::Operand::block(sir::BlockId{2})},
                     where});
                delay.blocks.resize(2);
                const auto value = signal(delay);
                const auto delays = load(delay, line.delays, sir::u2(64 * width));
                for (std::uint32_t b = 0; b < width; ++b) {
                    const auto v = width == 1 ? value : bit(delay, value, sir::u4(1), b);
                    const auto d = width == 1 ? delays : bit(delay, delays, sir::u2(64), 64 * b);
                    delay.blocks.back().instrs.push_back(
                        {sir::Op::NbaDelay,
                         sir::voidType(),
                         sir::kNone,
                         {sir::Operand::slot(line.queue, b, width == 1 ? 0 : 1),
                          sir::Operand::temp(v), sir::Operand::temp(d)},
                         where});
                }
                delay.blocks.back().instrs.push_back(
                    {sir::Op::Ret, sir::voidType(), sir::kNone, {}, where});
                delay.blocks.resize(3);
                delay.blocks.back().instrs.push_back(
                    {sir::Op::Ret, sir::voidType(), sir::kNone, {}, where});
            }
            design_.processes.push_back(std::move(delay));
            // The delayed signal takes each bit from the queue where its
            // delay is not 0, and from the original, as the copies of O7,
            // where it is.
            sir::Process copy;
            copy.name = name + ".$delayed";
            copy.kind = sir::ProcessKind::Cont;
            copy.instance = owner;
            copy.loc = where;
            copy.triggers.push_back({{original, 0, 0, 0, 0}});
            copy.triggers.push_back({{line.queue, 0, 0, 0, 0}});
            copy.triggers.push_back({{line.mask, 0, 0, 0, 0}});
            copy.writes.push_back({line.delayed, 0, 0, 0, 0});
            copy.drives.push_back({line.delayed, 0, 0, 0, 0});
            copy.blocks.resize(1);
            {
                const auto mask = load(copy, line.mask, sir::u2(width));
                const auto queue = load(copy, line.queue, type);
                const auto value = signal(copy);
                sir::Operand out;
                if (width == 1) {
                    const auto picked = sir::TempId{copy.numTemps++};
                    copy.blocks[0].instrs.push_back(
                        {sir::Op::Select,
                         type,
                         picked,
                         {sir::Operand::temp(mask), sir::Operand::temp(queue),
                          sir::Operand::temp(value)},
                         where});
                    out = sir::Operand::temp(picked);
                } else {
                    std::vector<sir::Operand> parts;  // most significant first
                    for (std::uint32_t b = width; b-- > 0;) {
                        const auto m = bit(copy, mask, sir::u2(1), b);
                        const auto q = bit(copy, queue, sir::u4(1), b);
                        const auto o = bit(copy, value, sir::u4(1), b);
                        const auto picked = sir::TempId{copy.numTemps++};
                        copy.blocks[0].instrs.push_back(
                            {sir::Op::Select,
                             sir::u4(1),
                             picked,
                             {sir::Operand::temp(m), sir::Operand::temp(q), sir::Operand::temp(o)},
                             where});
                        parts.push_back(sir::Operand::temp(picked));
                    }
                    const auto joined = sir::TempId{copy.numTemps++};
                    copy.blocks[0].instrs.push_back({sir::Op::Concat, type, joined, parts, where});
                    out = sir::Operand::temp(joined);
                }
                copy.blocks[0].instrs.push_back({sir::Op::Store,
                                                 sir::voidType(),
                                                 sir::kNone,
                                                 {sir::Operand::slot(line.delayed), out},
                                                 where});
                copy.blocks[0].instrs.push_back(
                    {sir::Op::Ret, sir::voidType(), sir::kNone, {}, where});
            }
            design_.processes.push_back(std::move(copy));
            delayedSignals_.emplace(net, static_cast<std::uint32_t>(design_.delayLines.size()));
            design_.delayLines.push_back(line);
        }
    }
    // Every check but the skew checks names the lines of its terminals'
    // nets, and the positions of its limits, where O14's warnings point.
    for (auto& c : checks) {
        if (skewKind(c.row.kind)) continue;
        const auto lineOf = [&](const ast::ValueSymbol* net) {
            const auto at = net == nullptr ? delayedSignals_.end() : delayedSignals_.find(net);
            return at == delayedSignals_.end() ? UINT32_MAX : at->second;
        };
        c.row.referenceLine = lineOf(c.reference);
        if (c.row.kind != SirKind::Width && c.row.kind != SirKind::Period)
            c.row.dataLine = lineOf(c.data);
        if (c.row.referenceLine == UINT32_MAX && c.row.dataLine == UINT32_MAX) continue;
        const std::size_t count = combined(c) || c.row.kind == SirKind::NoChange ? 2 : 1;
        for (std::size_t k = 0; k < count; ++k)
            c.row.limitLocs.push_back(loc(limitAt(c, k)));
    }
}
}  // namespace kirimasim::front
