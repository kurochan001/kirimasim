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

std::int64_t Lowerer::timingLimit(const ast::Expression& expr, bool& negative) {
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
        // At most 63 active bits: the value fits.
        ticks =
            sir::delayTicks(magnitude.as<std::uint64_t>().value_or(0), timeScale(), precision());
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

    // A terminal: a net of the instance, whole or a constant select of a
    // one-dimensional packed vector (31.8), as module paths read theirs.
    const ast::ValueSymbol* net = nullptr;  // the net of the latest terminal
    const auto terminal = [&](const ast::Expression& expr) {
        const auto found = specifyTerminal(expr, "timing-check terminal");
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

    const auto limit = [&](const ast::Expression& expr, bool& negative) {
        return timingLimit(expr, negative);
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
    const auto asWritten = [&](std::size_t i) -> std::int64_t {
        const auto* a = arg(i);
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
    row.written = written;
    return pending;
}

void Lowerer::finishTimingChecks(std::vector<PendingTimingCheck>& checks) {
    if (negativeTimingChecks_) planNegativeTimingChecks(checks);
    for (auto& c : checks)
        design_.timingChecks.push_back(std::move(c.row));
}
}  // namespace kirimasim::front

namespace kirimasim::front {
namespace {
using SirKind = sir::TimingCheckKind;

/// The index in `limits` of the limit for data before the reference and of
/// the one for data after it, or -1 (31.3, 31.4, 31.9.1; O9): setup and
/// removal limits, and `$nochange`'s start offset, are before-limits; hold
/// and recovery limits, and the end offset, after-limits.
std::array<int, 2> limitRoles(SirKind kind) {
    switch (kind) {
        case SirKind::Setup:
        case SirKind::Removal: return {0, -1};
        case SirKind::Hold:
        case SirKind::Recovery: return {-1, 0};
        case SirKind::SetupHold:
        case SirKind::NoChange: return {0, 1};
        case SirKind::RecRem: return {1, 0};
        default: return {-1, -1};
    }
}

/// The name of a limit in a warning: its role in the check.
std::string limitName(SirKind kind, int index) {
    switch (kind) {
        case SirKind::SetupHold: return index == 0 ? "setup limit" : "hold limit";
        case SirKind::RecRem: return index == 0 ? "recovery limit" : "removal limit";
        case SirKind::NoChange: return index == 0 ? "start offset" : "end offset";
        default: return "limit";
    }
}
}  // namespace

void Lowerer::planNegativeTimingChecks(std::vector<PendingTimingCheck>& checks) {
    // 31.9.1, UNSPECIFIED_BEHAVIOR O14. Each bit of a terminal of $setuphold
    // or $recrem has one delay in the instance. A check with a negative
    // limit asks, for each reference bit r and data bit x, with B its limit
    // for data before the reference, A the one for data after it and one
    // tick p: d(r) - d(x) >= p - B and d(x) - d(r) >= p - A. The delays are
    // the least non-negative ones that meet every such constraint, the
    // longest paths of the constraint graph from 0.
    const auto combined = [](const PendingTimingCheck& c) {
        return c.row.kind == SirKind::SetupHold || c.row.kind == SirKind::RecRem;
    };
    const auto constraining = [&](const PendingTimingCheck& c) {
        return combined(c) && (c.row.limits[0] < 0 || c.row.limits[1] < 0);
    };
    const auto bitsOf = [](const ast::ValueSymbol* net, const sir::TimingCheckEvent& e) {
        std::vector<SignalBit> out;
        out.reserve(e.terminal.width);
        for (std::uint32_t i = 0; i < e.terminal.width; ++i)
            out.emplace_back(net, e.terminal.lsb + i);
        return out;
    };
    const auto limitAt = [](const PendingTimingCheck& c, int index) {
        return c.symbol->getArguments()[2 + static_cast<std::size_t>(index)]
            .expr->sourceRange.start();
    };
    // A window narrower than two ticks cannot report (31.9.1): such a check
    // adds no constraint and never reports.
    std::vector<bool> narrow(checks.size(), false);
    for (std::size_t i = 0; i < checks.size(); ++i) {
        auto& c = checks[i];
        if (!constraining(c)) continue;
        const auto roles = limitRoles(c.row.kind);
        const auto before = c.row.limits[static_cast<std::size_t>(roles[0])];
        const auto after = c.row.limits[static_cast<std::size_t>(roles[1])];
        std::int64_t width = 0;
        if (__builtin_add_overflow(before, after, &width) ? before < 0 : width < 2) {
            narrow[i] = true;
            c.row.limits = {0, 0};
        }
    }
    std::map<SignalBit, std::size_t> index;
    std::vector<SignalBit> bits;
    const auto variable = [&](const SignalBit& bit) {
        const auto [at, inserted] = index.try_emplace(bit, bits.size());
        if (inserted) bits.push_back(bit);
        return at->second;
    };
    struct Edge {
        std::size_t from, to;
        std::int64_t weight;  ///< d(to) >= d(from) + weight
        std::size_t check;
    };
    std::vector<std::int64_t> delay;
    for (;;) {
        std::vector<Edge> edges;
        for (std::size_t i = 0; i < checks.size(); ++i) {
            const auto& c = checks[i];
            if (narrow[i] || !constraining(c)) continue;
            const auto roles = limitRoles(c.row.kind);
            const auto before = c.row.limits[static_cast<std::size_t>(roles[0])];
            const auto after = c.row.limits[static_cast<std::size_t>(roles[1])];
            for (const auto& r : bitsOf(c.reference, c.row.reference))
                for (const auto& x : bitsOf(c.data, c.row.data)) {
                    const auto rv = variable(r), xv = variable(x);
                    std::int64_t toReference = 0, toData = 0;
                    if (__builtin_sub_overflow(1, before, &toReference) ||
                        __builtin_sub_overflow(1, after, &toData))
                        unsupported(c.symbol->location,
                                    "negative timing-check limit past the largest time");
                    edges.push_back({xv, rv, toReference, i});
                    edges.push_back({rv, xv, toData, i});
                }
        }
        // The joined bits: those that constraints connect.
        std::vector<std::size_t> parent(bits.size());
        for (std::size_t v = 0; v < parent.size(); ++v)
            parent[v] = v;
        const auto root = [&](std::size_t v) {
            while (parent[v] != v)
                v = parent[v] = parent[parent[v]];
            return v;
        };
        for (const auto& e : edges)
            parent[root(e.from)] = root(e.to);
        // Bellman-Ford: with no positive cycle, nothing changes after as
        // many rounds as there are bits.
        delay.assign(bits.size(), 0);
        std::vector<bool> unsolved(bits.size(), false);
        bool changed = true;
        for (std::size_t round = 0; changed && round <= bits.size(); ++round) {
            changed = false;
            for (const auto& e : edges) {
                std::int64_t candidate = 0;
                if (__builtin_add_overflow(delay[e.from], e.weight, &candidate))
                    unsupported(checks[e.check].symbol->location,
                                "negative timing-check limits whose delays pass the largest time");
                if (candidate <= delay[e.to]) continue;
                delay[e.to] = candidate;
                changed = true;
                if (round == bits.size()) unsolved[root(e.to)] = true;
            }
        }
        if (!changed) break;
        // No solution (31.9.1): in each set of joined checks that has none,
        // the most negative limit becomes 0, the first in source order on a
        // tie, and the delays are computed again.
        std::set<std::size_t> components;
        for (std::size_t v = 0; v < bits.size(); ++v)
            if (unsolved[v]) components.insert(root(v));
        for (const auto component : components) {
            std::optional<std::pair<std::size_t, int>> pick;
            std::int64_t lowest = 0;
            for (const auto& e : edges) {
                if (root(e.from) != component) continue;
                const auto& c = checks[e.check];
                for (int k = 0; k < 2; ++k) {
                    const auto value = c.row.limits[static_cast<std::size_t>(k)];
                    if (value >= 0) continue;
                    const std::pair<std::size_t, int> at{e.check, k};
                    if (!pick || value < lowest || (value == lowest && at < *pick)) {
                        pick = at;
                        lowest = value;
                    }
                }
            }
            if (!pick) continue;
            auto& c = checks[pick->first];
            c.row.limits[static_cast<std::size_t>(pick->second)] = 0;
            warning(limitAt(c, pick->second),
                    "negative limits of the timing checks of this instance have no delays that "
                    "meet them; " +
                        limitName(c.row.kind, pick->second) + " of " +
                        std::string(sir::timingCheckName(c.row.kind)) +
                        " used as 0 [kirima-negative-timing-limit]");
        }
    }
    const auto delayOf = [&](const SignalBit& bit) -> std::int64_t {
        const auto at = index.find(bit);
        return at == index.end() ? 0 : delay[at->second];
    };
    // The delayed signals: for each net with a delayed bit, in the order of
    // the checks, a private net whose bits repeat the original's after
    // their delays (31.9.1, O14).
    for (std::size_t v = 0; v < bits.size(); ++v) {
        const auto* net = bits[v].first;
        if (delay[v] == 0 || delayedSignals_.contains(net)) continue;
        const auto declaration = modulePathDeclaration(*net);
        const auto original = sir::physicalSlot(design_, declaration);
        // Copies: the slots below grow design_.slots.
        const auto name = design_.slot(declaration).name;
        const auto owner = design_.slot(declaration).instance;
        const auto where = checks.front().row.loc;
        const auto type = design_.slot(original).type;
        const auto width = type.width;
        if (width != static_cast<std::uint32_t>(net->getType().getBitWidth()))
            unsupported(net->location, "delayed signal of a net whose storage is wider");
        // A private variable for each delay: a change of the original at t
        // is a nonblocking update of it due at t + d, with no pulse
        // filtering (SCHEDULER_SPEC P6 M4).
        std::map<std::uint64_t, sir::SlotId> copies;
        for (std::uint32_t b = 0; b < width; ++b) {
            const auto d = static_cast<std::uint64_t>(delayOf({net, b}));
            if (d == 0 || copies.contains(d)) continue;
            sir::Slot copy;
            copy.name = name + ".$delayed" + std::to_string(copies.size());
            copy.type = type;
            copy.kind = sir::SlotKind::Var;
            copy.instance = owner;
            const auto id = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
            design_.slots.push_back(std::move(copy));
            copies.emplace(d, id);
            sir::Process process;
            process.name = name + ".$delay" + std::to_string(copies.size() - 1);
            process.kind = sir::ProcessKind::Comb;
            process.instance = owner;
            process.loc = where;
            process.triggers.push_back({{original, 0, 0, 0, 0}});
            process.writes.push_back({id, 0, 0, 0, 0});
            process.blocks.resize(1);
            auto& code = process.blocks[0].instrs;
            const auto value = sir::TempId{process.numTemps++};
            code.push_back({sir::Op::Load, type, value, {sir::Operand::slot(original)}, where});
            const auto amount = constantWords(sir::u2(64), {d}, {0});
            code.push_back({sir::Op::NbaDelay,
                            sir::voidType(),
                            sir::kNone,
                            {sir::Operand::slot(id), sir::Operand::temp(value), amount.op},
                            where});
            code.push_back({sir::Op::Ret, sir::voidType(), sir::kNone, {}, where});
            design_.processes.push_back(std::move(process));
        }
        // The delayed signal copies each bit from its variable, or from the
        // original when its delay is 0, as the copies of O7 do.
        sir::Slot signal;
        signal.name = name + ".$delayed";
        signal.type = type;
        signal.kind = sir::SlotKind::Wire;
        signal.instance = owner;
        const auto delayed = sir::SlotId{static_cast<std::uint32_t>(design_.slots.size())};
        design_.slots.push_back(std::move(signal));
        sir::Process copy;
        copy.name = name + ".$delayed";
        copy.kind = sir::ProcessKind::Cont;
        copy.instance = owner;
        copy.loc = where;
        copy.triggers.push_back({{original, 0, 0, 0, 0}});
        for (const auto& [d, id] : copies)
            copy.triggers.push_back({{id, 0, 0, 0, 0}});
        copy.writes.push_back({delayed, 0, 0, 0, 0});
        copy.drives.push_back({delayed, 0, 0, 0, 0});
        copy.blocks.resize(1);
        auto& code = copy.blocks[0].instrs;
        const auto sourceOf = [&](std::uint32_t b) {
            const auto d = static_cast<std::uint64_t>(delayOf({net, b}));
            return d == 0 ? original : copies.at(d);
        };
        std::vector<sir::Operand> parts;  // most significant first
        for (std::uint32_t high = width; high > 0;) {
            const auto from = sourceOf(high - 1);
            std::uint32_t low = high - 1;
            while (low > 0 && sourceOf(low - 1) == from)
                --low;
            const auto whole = sir::TempId{copy.numTemps++};
            code.push_back({sir::Op::Load, type, whole, {sir::Operand::slot(from)}, where});
            if (low == 0 && high == width) {
                parts.push_back(sir::Operand::temp(whole));
            } else {
                const auto part = sir::TempId{copy.numTemps++};
                const auto lsb = constant(sir::u2(32), low);
                code.push_back({sir::Op::Partsel,
                                sir::u4(high - low),
                                part,
                                {sir::Operand::temp(whole), lsb.op},
                                where});
                parts.push_back(sir::Operand::temp(part));
            }
            high = low;
        }
        auto value = parts.front();
        if (parts.size() > 1) {
            const auto joined = sir::TempId{copy.numTemps++};
            code.push_back({sir::Op::Concat, type, joined, parts, where});
            value = sir::Operand::temp(joined);
        }
        code.push_back({sir::Op::Store,
                        sir::voidType(),
                        sir::kNone,
                        {sir::Operand::slot(delayed), value},
                        where});
        code.push_back({sir::Op::Ret, sir::voidType(), sir::kNone, {}, where});
        design_.processes.push_back(std::move(copy));
        delayedSignals_.emplace(net, delayed);
    }
    // The checks on the delayed signals (31.9.1): every check but the skew
    // checks reads the delayed signal of a terminal with a delayed bit, and
    // its limits move with the delays. For a vector, each limit is the
    // smallest among its pairs of bits; a limit that a shift makes 0 or less
    // is 0, with a warning.
    for (std::size_t i = 0; i < checks.size(); ++i) {
        auto& c = checks[i];
        const auto kind = c.row.kind;
        // P6 M7 (VPI_SPEC.md, "Module paths, timing checks and their
        // delays"): the delays solved here hold only for the limits as they
        // are, so VPI cannot write the limits of a combined check or of a
        // check that reads a delayed signal.
        if (c.row.written && combined(c)) c.row.written->solved = true;
        if (narrow[i] || kind == SirKind::Skew || kind == SirKind::TimeSkew ||
            kind == SirKind::FullSkew)
            continue;
        const bool single = kind == SirKind::Width || kind == SirKind::Period;
        const auto move = [&](const ast::ValueSymbol* net, sir::TimingCheckEvent& e) {
            std::uint64_t smallest = UINT64_MAX;
            for (const auto& bit : bitsOf(net, e))
                smallest = std::min(smallest, static_cast<std::uint64_t>(delayOf(bit)));
            const auto at = delayedSignals_.find(net);
            if (at != delayedSignals_.end() &&
                std::ranges::any_of(bitsOf(net, e),
                                    [&](const SignalBit& bit) { return delayOf(bit) != 0; })) {
                e.terminal.slot = at->second;
                if (c.row.written) c.row.written->solved = true;
            }
            return smallest;
        };
        c.row.referenceDelay = move(c.reference, c.row.reference);
        if (single) {
            c.row.dataDelay = c.row.referenceDelay;
            continue;
        }
        c.row.dataDelay = move(c.data, c.row.data);
        const auto roles = limitRoles(kind);
        for (int role = 0; role < 2; ++role) {
            const auto k = roles[static_cast<std::size_t>(role)];
            if (k < 0) continue;
            auto& limit = c.row.limits[static_cast<std::size_t>(k)];
            std::optional<std::int64_t> smallest;
            bool shiftedLow = false;
            for (const auto& r : bitsOf(c.reference, c.row.reference))
                for (const auto& x : bitsOf(c.data, c.row.data)) {
                    // B + d(r) - d(x), or A - d(r) + d(x).
                    const auto shift =
                        role == 0 ? delayOf(r) - delayOf(x) : delayOf(x) - delayOf(r);
                    std::int64_t value = 0;
                    if (__builtin_add_overflow(limit, shift, &value))
                        unsupported(c.symbol->location,
                                    "timing-check limit past the largest time after its delays");
                    if (!smallest || value < *smallest) smallest = value;
                    shiftedLow = shiftedLow || (shift != 0 && value <= 0);
                }
            if (!smallest) continue;
            if (shiftedLow && *smallest <= 0) {
                limit = 0;
                warning(limitAt(c, k), "the delayed signals make the " + limitName(kind, k) +
                                           " of " + std::string(sir::timingCheckName(kind)) +
                                           " 0 or less; used as 0 [kirima-negative-timing-limit]");
            } else {
                limit = *smallest;
            }
        }
    }
}
}  // namespace kirimasim::front
