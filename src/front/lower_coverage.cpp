// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "lowerer.h"
#include "slang/ast/EvalContext.h"
#include "slang/ast/symbols/SubroutineSymbols.h"

#include <algorithm>
#include <unordered_set>

namespace kirimasim::front {
void Lowerer::automaticCoverageBins(CoveragePoint& point, const ast::CoverpointSymbol& symbol,
                                    std::uint32_t maximum) {
    constexpr std::uint32_t limit = 65536;
    const auto& type = symbol.getType().getCanonicalType();
    if (const auto* enumeration = type.as_if<ast::EnumType>()) {
        for (const auto& member : enumeration->values()) {
            const auto& value = member.getValue().integer();
            if (value.hasUnknown())
                unsupported(member.location, "automatic coverage of an enum with X or Z values");
            if (point.bins.size() == limit)
                unsupported(symbol.location, "too many automatic coverage bins");
            point.bins.push_back({{value, value}});
        }
        return;
    }
    const auto width = type.getBitWidth();
    const auto count = width < 32 ? std::min(maximum, std::uint32_t{1} << width) : maximum;
    if (!count || count > limit)
        unsupported(symbol.location, "automatic coverage bin count outside 1 to 65536");

    using slang::SVInt;
    SVInt maximumBits(width, 0, false);
    maximumBits.setAllOnes();
    // Divide 2**width without representing it in a source-width integer.
    // All but the final bin have floor(2**width / count) members.
    const auto bits = std::max<std::uint32_t>(32, width);
    const auto last = maximumBits.resize(bits);
    const SVInt divisor(bits, count, false), one(bits, 1, false);
    auto stride = last / divisor;
    if (exactlyEqual(last % divisor, divisor - one)) ++stride;
    stride = stride.resize(width);
    stride.setSigned(type.isSigned());
    const SVInt unit(width, 1, type.isSigned());
    auto low = type.isSigned() ? unit.shl(width - 1) : SVInt(width, 0, false);
    const auto high = low - unit;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto next = low + stride;
        point.bins.push_back({{low, i + 1 == count ? high : next - unit}});
        low = next;
    }
}

const Lowerer::CoverageLayout& Lowerer::coverageLayout(const ast::CovergroupType& group) {
    if (auto it = coverageLayouts_.find(&group); it != coverageLayouts_.end()) return it->second;
    if (!group.getArguments().empty() || group.getBaseGroup())
        unsupported(group.location, "covergroup constructor arguments or inheritance");
    // Options and bin values belong to the declaration even if its layout
    // is first needed while lowering a constructor in another scope.
    const auto integer = [&](const ast::Expression& expr) {
        ast::EvalContext context(group, ast::EvalFlags::SpecparamsAllowed);
        const auto value = expr.eval(context);
        if (!value.isInteger())
            unsupported(expr.sourceRange.start(), "nonconstant integral covergroup value");
        return value.integer();
    };
    const auto number = [&](const ast::Expression& expr) {
        const auto value = integer(expr);
        const auto n = value.as<std::uint64_t>();
        if (!n || (value.isSigned() && value.isNegative()))
            unsupported(expr.sourceRange.start(), "unknown or negative covergroup size or option");
        return *n;
    };
    CoverageLayout layout;
    layout.ordinal = static_cast<std::uint32_t>(coverageLayouts_.size());
    std::uint32_t groupMax = 64;
    const auto options = [&](CoveragePoint* point, auto list, std::uint32_t& autoMax) {
        for (const auto& opt : list) {
            const auto& e = opt.getExpression();
            const auto n = number(e.template as<ast::AssignmentExpression>().right());
            if (!opt.isTypeOption() && !point && opt.getName() == "per_instance" && n <= 1)
                continue;
            if (opt.isTypeOption() && !point && opt.getName() == "strobe" && n == 0) continue;
            if (opt.isTypeOption() && !point && opt.getName() == "merge_instances" && n <= 1) {
                layout.mergeInstances = n != 0;
                continue;
            }
            if (!opt.isTypeOption() && !point && opt.getName() == "get_inst_coverage" && n <= 1) {
                layout.individualQueries = n != 0;
                continue;
            }
            if (opt.isTypeOption() && point && opt.getName() == "weight" && layout.mergeInstances &&
                n > 0 && n <= UINT32_MAX) {
                point->typeWeight = static_cast<std::uint32_t>(n);
                continue;
            }
            if (!opt.isTypeOption() && !point && opt.getName() == "weight" && n &&
                n <= UINT32_MAX) {
                layout.weight = static_cast<std::uint32_t>(n);
                continue;
            }
            if (!opt.isTypeOption() && opt.getName() == "auto_bin_max" && n <= UINT32_MAX) {
                autoMax = static_cast<std::uint32_t>(n);
                continue;
            }
            if (opt.isTypeOption() || !point || n > UINT32_MAX)
                unsupported(e.sourceRange.start(), "this coverage option");
            if (opt.getName() == "weight")
                point->weight = static_cast<std::uint32_t>(n);
            else if (opt.getName() == "at_least" && n != 0)
                point->threshold = static_cast<std::uint32_t>(n);
            else
                unsupported(e.sourceRange.start(), "this coverpoint or cross option");
        }
    };
    options(nullptr, group.getBody().options, groupMax);
    for (const auto& symbol : group.getBody().members()) {
        CoveragePoint item;
        auto pointMax = groupMax;
        item.symbol = &symbol;
        if (symbol.kind == ast::SymbolKind::Coverpoint) {
            const auto& cp = symbol.as<ast::CoverpointSymbol>();
            item.expression = &cp.getCoverageExpr();
            item.guard = cp.getIffExpr();
            if (!cp.getType().isIntegral()) unsupported(cp.location, "nonintegral coverpoint");
            options(&item, cp.options, pointMax);
            for (const auto& bin : cp.membersOfType<ast::CoverageBinSymbol>()) {
                if (bin.binsKind != ast::CoverageBinSymbol::Bins || bin.isWildcard ||
                    bin.isDefault || bin.getWithExpr() || bin.getSetCoverageExpr() ||
                    bin.getIffExpr() || !bin.getTransList().empty() || bin.getValues().empty())
                    unsupported(bin.location, "this coverage bin form");
                std::vector<CoveragePoint::Range> ranges;
                std::vector<slang::SVInt> members;
                // kirimasim: unordered-ok Used only to test membership.
                std::unordered_set<slang::SVInt> unique;
                const auto* size = bin.getNumberOfBinsExpr();
                const auto bound = [&](const ast::Expression& e) {
                    auto value = integer(e);
                    if (value.hasUnknown())
                        unsupported(e.sourceRange.start(),
                                    "coverage bin with an X or Z definition");
                    return value;
                };
                for (const auto* entry : bin.getValues()) {
                    const auto* range = entry->as_if<ast::ValueRangeExpression>();
                    if (range && range->rangeKind != ast::ValueRangeKind::Simple)
                        unsupported(bin.location, "coverage tolerance range");
                    auto lo = bound(range ? range->left() : *entry);
                    auto hi = range ? bound(range->right()) : lo;
                    if (range && (lo.hasUnknown() || hi.hasUnknown() || bool(hi < lo)))
                        unsupported(bin.location, "empty or unknown coverage range");
                    if (!bin.isArray) {
                        ranges.emplace_back(std::move(lo), std::move(hi));
                        continue;
                    }
                    for (auto value = lo;; ++value) {
                        // An open array has one bin per distinct value. A fixed
                        // bin array partitions the declared list with duplicates.
                        if (size || unique.insert(value).second) {
                            if (members.size() >= 65536)
                                unsupported(bin.location, "large coverage bin array");
                            members.push_back(value);
                        }
                        if (exactlyEqual(value, hi)) break;
                    }
                }
                if (!bin.isArray) {
                    item.bins.push_back(std::move(ranges));
                } else if (!size) {
                    for (const auto& v : members)
                        item.bins.push_back({{v, v}});
                } else {
                    const auto count = number(*size);
                    if (count == 0 || count > members.size())
                        unsupported(bin.location, "empty fixed-size coverage bins");
                    const auto per = members.size() / count;
                    for (std::size_t i = 0; i < count; ++i) {
                        auto& values = item.bins.emplace_back();
                        const auto end = i + 1 == count ? members.size() : (i + 1) * per;
                        for (auto j = i * per; j < end; ++j)
                            values.emplace_back(members[j], members[j]);
                    }
                }
            }
            if (item.bins.empty()) automaticCoverageBins(item, cp, pointMax);
        } else if (symbol.kind == ast::SymbolKind::CoverCross) {
            const auto& cross = symbol.as<ast::CoverCrossSymbol>();
            if (cross.targets.size() != 2) unsupported(cross.location, "cross of this arity");
            for (const auto& body : cross.membersOfType<ast::CoverCrossBodySymbol>())
                for (const auto& bin : body.membersOfType<ast::CoverageBinSymbol>())
                    unsupported(bin.location, "explicit cross bins");
            const auto index = [&](const ast::Symbol* target) {
                auto it = std::find_if(layout.items.begin(), layout.items.end(),
                                       [&](const auto& pt) { return pt.symbol == target; });
                if (it == layout.items.end()) unsupported(cross.location, "forward cross target");
                return static_cast<std::uint32_t>(it - layout.items.begin());
            };
            item.left = index(cross.targets[0]);
            item.right = index(cross.targets[1]);
            options(&item, cross.options, pointMax);
            item.guard = cross.getIffExpr();
        } else
            continue;
        layout.items.push_back(std::move(item));
    }
    if (layout.items.empty()) unsupported(group.location, "empty covergroup");
    return coverageLayouts_.emplace(&group, std::move(layout)).first->second;
}

Val Lowerer::lowerCoverageNew(const ast::NewCovergroupExpression& e) {
    const auto& group = e.type->getCanonicalType().as<ast::CovergroupType>();
    const auto& layout = coverageLayout(group);
    std::vector<sir::Operand> args{sir::Operand::str("$coverage.new")};
    if (group.getParentScope()->asSymbol().kind == ast::SymbolKind::ClassType)
        args.push_back(classReceiver(e.sourceRange.start()).op);
    args.push_back(sir::Operand::str(group.getHierarchicalPath()));
    args.push_back(constant(sir::u2(32), layout.ordinal).op);
    args.push_back(constant(sir::u2(32), layout.weight).op);
    if (layout.mergeInstances)
        args.push_back(constant(sir::u2(32), layout.individualQueries ? 3 : 1).op);
    for (const auto& item : layout.items) {
        args.push_back(sir::Operand::str(std::string(item.symbol->name)));
        const auto source = loc(item.symbol->location);
        for (auto n :
             {source.file, source.line, source.column, static_cast<std::uint32_t>(item.bins.size()),
              item.threshold, item.weight, item.left, item.right})
            args.push_back(constant(sir::u2(32), n).op);
        if (layout.mergeInstances) args.push_back(constant(sir::u2(32), item.typeWeight).op);
    }
    const auto sl = e.sourceRange.start();
    const auto handle = emit(sir::Op::Syscall, sir::u2(64), std::move(args), sl);
    const auto* timing = group.getCoverageEvent();
    if (!timing) return handle;
    const auto* event = timing->as_if<ast::SignalEventControl>();
    if (!event || event->iffCondition ||
        (event->edge != ast::EdgeKind::PosEdge && event->edge != ast::EdgeKind::NegEdge))
        unsupported(group.location,
                    "covergroup event without a single unguarded posedge or negedge");
    const auto binding = [&](const ast::Expression& ex, bool bit, bool allowConstant) {
        const auto pos = ex.sourceRange.start();
        const auto type = typeOf(*ex.type, pos);
        if (!sir::isIntegral(type) || type.width > 64 || (bit && type.width != 1))
            unsupported(pos, "this clocked covergroup input width or type");
        if (allowConstant) {
            ast::EvalContext eval(group, ast::EvalFlags::SpecparamsAllowed);
            const auto value = ex.eval(eval);
            if (value.isInteger()) return constantFrom(value, type, pos).op;
        }
        const ast::Symbol* symbol = namedSymbol(ex);
        if (const auto* member = ex.as_if<ast::MemberAccessExpression>()) {
            const auto* object = namedSymbol(member->value());
            if (object && object->name == "this") symbol = &member->member;
        }
        if (symbol && symbol->kind == ast::SymbolKind::ClassProperty) {
            const auto found = classFields_.find(&symbol->as<ast::ClassPropertySymbol>());
            if (found != classFields_.end()) return sir::Operand::classField(found->second);
        }
        if (symbol && symbol->isValue() && symbol->getParentScope() &&
            symbol->getParentScope()->asSymbol().kind == ast::SymbolKind::InstanceBody) {
            const auto slot = slotOf(symbol->as<ast::ValueSymbol>(), pos);
            if (design_.slot(slot).dims.empty()) return sir::Operand::slot(slot);
        }
        unsupported(pos,
                    "clocked covergroup input without a direct static signal or receiver property");
    };
    std::vector<sir::Operand> watch{
        sir::Operand::str("$coverage.watch"), handle.op,
        sir::Operand::str(event->edge == ast::EdgeKind::PosEdge ? "posedge" : "negedge"),
        binding(event->expr, true, false)};
    for (const auto& item : layout.items) {
        watch.push_back(item.guard ? binding(*item.guard, true, true) : constant(sir::u2(1), 1).op);
        watch.push_back(item.expression ? binding(*item.expression, false, true)
                                        : constant(sir::u2(1), 0).op);
        watch.push_back(constant(sir::u2(32), item.bins.size()).op);
        for (const auto& bin : item.bins) {
            const auto type = typeOf(*item.expression->type, sl);
            watch.push_back(constant(sir::u2(32), bin.size()).op);
            for (const auto& [lo, hi] : bin) {
                watch.push_back(constantFrom(slang::ConstantValue(lo), type, sl).op);
                watch.push_back(constantFrom(slang::ConstantValue(hi), type, sl).op);
            }
        }
    }
    emitVoid(sir::Op::Syscall, std::move(watch), sl);
    return handle;
}

std::optional<Val> Lowerer::lowerCoverageMethod(const ast::CallExpression& call) {
    const auto& method = *std::get<0>(call.subroutine);
    const auto* scope = method.getParentScope();
    if (!scope) return {};
    const auto* part = &scope->asSymbol();
    const ast::Symbol* selected = nullptr;
    if (part->kind == ast::SymbolKind::Coverpoint || part->kind == ast::SymbolKind::CoverCross) {
        selected = part;
        part = &part->getParentScope()->asSymbol();
    }
    if (part->kind != ast::SymbolKind::CovergroupBody) return {};
    const auto& group = part->getParentScope()->asSymbol().as<ast::CovergroupType>();
    const auto& layout = coverageLayout(group);
    const auto sl = call.sourceRange.start();
    const auto name = call.getSubroutineName();
    const auto* recv = call.thisClass();
    if (selected && recv) recv = &recv->as<ast::MemberAccessExpression>().value();
    const bool typeQuery = name == "get_coverage";
    if (!recv && !typeQuery) unsupported(sl, "instance coverage method without a receiver");
    // A static method may be qualified by a null handle. Evaluate an explicit
    // receiver once, but select the type by declaration, even before construction.
    const auto instance = recv ? lowerExpr(*recv) : Val{};
    const auto handle = typeQuery ? constant(sir::u2(32), layout.ordinal) : instance;
    const auto args = call.arguments();
    const auto formals = method.getArguments();
    Val none{{}, sir::voidType()};
    if (name == "start" || name == "stop") {
        if (selected) unsupported(sl, "point-specific coverage start or stop");
        emitVoid(sir::Op::Syscall,
                 {sir::Operand::str("$coverage.enable"), handle.op,
                  constant(sir::u2(1), name == "start").op},
                 sl);
        return none;
    }
    if (typeQuery || name == "get_inst_coverage") {
        std::uint32_t ordinal = UINT32_MAX;
        if (selected) {
            const auto iter = std::find_if(layout.items.begin(), layout.items.end(),
                                           [&](const auto& p) { return p.symbol == selected; });
            if (iter == layout.items.end()) unsupported(sl, "unbound coverage point");
            if (typeQuery && !layout.mergeInstances && !iter->weight)
                unsupported(sl, "type query of a zero-weight coverage item");
            ordinal = static_cast<std::uint32_t>(iter - layout.items.begin());
        }
        const auto item = constant(sir::u2(32), ordinal);
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (args[i] == formals[i]->getDefaultValue()) continue;
            if (i >= 2) unsupported(sl, "extra coverage count argument");
            auto count =
                emit(sir::Op::Syscall, sir::s2(32),
                     {sir::Operand::str(typeQuery ? "$coverage.type_count" : "$coverage.count"),
                      handle.op, item.op, constant(sir::u2(1), i).op},
                     sl);
            lowerStore(*args[i], coerce(count, typeOf(*args[i]->type, sl), sl), false, sl);
        }
        return emit(sir::Op::Syscall, sir::Type{sir::TypeKind::Real},
                    {sir::Operand::str(typeQuery ? "$coverage.type_percent" : "$coverage.percent"),
                     handle.op, item.op},
                    sl);
    }
    if (name != "sample" || selected) unsupported(sl, "this coverage method");
    std::vector<Val> actuals;
    for (const auto* arg : args)
        actuals.push_back(lowerExpr(*arg));
    if (formals.size() != actuals.size()) unsupported(sl, "unbound coverage sample arguments");
    struct Restore {
        decltype(iterators_)& bindings;
        decltype(iterators_) saved;
        ~Restore() { bindings = std::move(saved); }
    } restore{iterators_, iterators_};
    // slang gives the method a copy of each lexical sample formal.
    // Coverpoint expressions and iff guards refer to the original symbol.
    for (std::size_t i = 0; i < actuals.size(); ++i) {
        const auto* formal = group.find(formals[i]->name);
        if (!formal || formal->kind != ast::SymbolKind::FormalArgument ||
            !formal->as<ast::FormalArgumentSymbol>().flags.has(
                ast::VariableFlags::CoverageSampleFormal) ||
            formals[i]->direction != ast::ArgumentDirection::In)
            unsupported(sl, "this covergroup sample formal");
        iterators_.insert_or_assign(formal, actuals[i]);
    }
    std::optional<Val> lexicalOwner;
    struct RestoreReceiver {
        const Val*& binding;
        const Val* previous;
        ~RestoreReceiver() { binding = previous; }
    } receiver{b_.defaultReceiver, b_.defaultReceiver};
    if (const auto* owner = group.getParentScope()->asSymbol().as_if<ast::ClassType>()) {
        lexicalOwner = emit(sir::Op::Syscall, sir::classType(classOf(*owner)),
                            {sir::Operand::str("$coverage.owner"), handle.op}, sl);
        b_.defaultReceiver = &*lexicalOwner;
    }
    const auto collect = newBlock();
    const auto done = newBlock();
    const auto active =
        emit(sir::Op::Syscall, sir::u2(1), {sir::Operand::str("$coverage.active"), handle.op}, sl);
    terminate(sir::Op::BrIf, {active.op, sir::Operand::block(collect), sir::Operand::block(done)},
              sl);
    setBlock(collect);
    std::vector<sir::Operand> ops{sir::Operand::str("$coverage.sample"), handle.op};
    for (const auto& item : layout.items) {
        const auto n = static_cast<std::uint32_t>(item.bins.size());
        ops.push_back(constant(sir::u2(32), n).op);
        const auto guard = item.guard ? coerce(lowerCondition(*item.guard), sir::u2(1), sl)
                                      : constant(sir::u2(1), 1);
        ops.push_back(guard.op);
        if (!item.expression) continue;
        std::vector<sir::Operand> matches;
        sir::BlockId join = sir::kNone;
        if (item.guard) {
            const auto eval = newBlock();
            join = newBlock();
            std::vector<sir::Operand> branch{guard.op, sir::Operand::block(eval),
                                             sir::Operand::block(join, n)};
            const auto miss = constant(sir::u2(1), 0).op;
            for (std::uint32_t i = 0; i < n; ++i) {
                branch.push_back(miss);
                ops.push_back(blockParam(join, sir::u2(1)).op);
            }
            terminate(sir::Op::BrIf, std::move(branch), sl);
            setBlock(eval);
            matches.push_back(sir::Operand::block(join, n));
        }
        const auto value = lowerExpr(*item.expression);
        for (const auto& bin : item.bins) {
            auto hit = constant(sir::u2(1), 0);
            for (const auto& [lo, hi] : bin) {
                const auto lower = constantFrom(slang::ConstantValue(lo), value.type, sl);
                const auto match =
                    exactlyEqual(lo, hi)
                        ? compareValues(sir::Op::Ceq, value, lower, sl)
                        : bitOp(sir::Op::And, compareValues(sir::Op::Ge, value, lower, sl),
                                compareValues(
                                    sir::Op::Le, value,
                                    constantFrom(slang::ConstantValue(hi), value.type, sl), sl),
                                sl);
                hit = bitOp(sir::Op::Or, hit, match, sl);
            }
            matches.push_back(coerce(hit, sir::u2(1), sl).op);
        }
        if (join != sir::kNone) {
            terminate(sir::Op::Br, std::move(matches), sl);
            setBlock(join);
        } else
            ops.insert(ops.end(), matches.begin(), matches.end());
    }
    emitVoid(sir::Op::Syscall, std::move(ops), sl);
    jump(done, sl);
    setBlock(done);
    return none;
}
}  // namespace kirimasim::front
