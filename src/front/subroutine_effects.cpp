// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "subroutine_effects.h"

#include <algorithm>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "extern_methods.h"
#include "first_diagnostic.h"
#include "randsequence.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/Compilation.h"
#include "slang/ast/SystemSubroutine.h"
#include "slang/ast/types/NetType.h"
#include "slang/text/SourceManager.h"
#include "virtual_methods.h"

namespace kirimasim::front {

namespace {

namespace ast = slang::ast;

// System tasks and functions that act beyond their result: output and files
// (21), the random generators (18.13, 20.14), and the control of the run, of
// assertions and of coverage (20.2, 20.10, 20.11, 20.13, 20.15).
// clang-format off
constexpr std::string_view actingSystemNames[] = {
    "$assertcontrol", "$assertfailoff", "$assertfailon", "$assertkill", "$assertnonvacuouson",
    "$assertoff", "$asserton", "$assertpassoff", "$assertpasson", "$assertvacuousoff",
    "$coverage_control", "$coverage_get", "$coverage_get_max", "$coverage_merge",
    "$coverage_save", "$display", "$displayb", "$displayh", "$displayo",
    "$dist_chi_square", "$dist_erlang", "$dist_exponential", "$dist_normal", "$dist_poisson",
    "$dist_t", "$dist_uniform", "$dumpall", "$dumpfile", "$dumpflush", "$dumplimit",
    "$dumpoff", "$dumpon", "$dumpports", "$dumpportsall", "$dumpportsflush", "$dumpportslimit",
    "$dumpportsoff", "$dumpportson", "$dumpvars", "$error", "$exit", "$fatal", "$fclose",
    "$fdisplay", "$fdisplayb", "$fdisplayh", "$fdisplayo", "$fflush", "$fgetc", "$fgets",
    "$finish", "$fmonitor", "$fmonitorb", "$fmonitorh", "$fmonitoro", "$fopen", "$fread",
    "$fscanf", "$fseek", "$fstrobe", "$fstrobeb", "$fstrobeh", "$fstrobeo", "$fwrite",
    "$fwriteb", "$fwriteh", "$fwriteo", "$info", "$load_coverage_db", "$monitor", "$monitorb",
    "$monitorh", "$monitoro", "$monitoroff", "$monitoron", "$printtimescale", "$q_add",
    "$q_initialize", "$q_remove", "$random", "$readmemb", "$readmemh", "$rewind",
    "$set_coverage_db_name", "$stop", "$strobe", "$strobeb", "$strobeh", "$strobeo", "$system",
    "$timeformat", "$ungetc", "$urandom", "$urandom_range", "$warning", "$write", "$writeb",
    "$writeh", "$writememb", "$writememh", "$writeo", "randomize"};
// clang-format on

// The constant system functions (11.2.1): timescale (20.4), conversion
// (20.5), data and array queries (20.6, 20.7), math (20.8), bit vectors
// (20.9) and $sformatf (21.3.3).
// clang-format off
constexpr std::string_view constantSystemNames[] = {
    "$acos", "$acosh", "$asin", "$asinh", "$atan", "$atan2", "$atanh", "$bits", "$bitstoreal",
    "$bitstoshortreal", "$ceil", "$clog2", "$cos", "$cosh", "$countbits", "$countones",
    "$dimensions", "$exp", "$floor", "$high", "$hypot", "$increment", "$isunbounded",
    "$isunknown", "$itor", "$left", "$ln", "$log10", "$low", "$onehot", "$onehot0", "$pow",
    "$realtobits", "$right", "$rtoi", "$sformatf", "$shortrealtobits", "$signed", "$sin",
    "$sinh", "$size", "$sqrt", "$tan", "$tanh", "$timeprecision", "$timeunit", "$typename",
    "$unpacked_dimensions", "$unsigned"};
// clang-format on

// Methods of the built-in classes (18.6, 18.13, 9.7, 15.3, 15.4) that
// change the generator, the process or the communication they act on.
// clang-format off
constexpr std::string_view actingBuiltInMethods[] = {
    "await", "get", "kill", "peek", "put", "randomize", "resume", "set_randstate", "srandom",
    "suspend", "try_get", "try_peek", "try_put"};
// clang-format on

bool listed(std::span<const std::string_view> names, std::string_view name) {
    return std::ranges::find(names, name) != names.end();
}

bool isThisVariable(const ast::Symbol& symbol) {
    const auto* variable = symbol.as_if<ast::VariableSymbol>();
    return variable != nullptr && variable->name == "this" &&
           variable->flags.has(ast::VariableFlags::CompilerGenerated);
}

bool isThisExpression(const ast::Expression& expression) {
    const auto* named = expression.as_if<ast::NamedValueExpression>();
    return named != nullptr && isThisVariable(named->symbol);
}

std::string named(std::string_view name) { return "'" + std::string(name) + "'"; }

/// The scan of one body, or of one expression outside any subroutine.
class BodyScan : public ast::ASTVisitor<BodyScan, ast::VisitFlags::AllGood> {
public:
    BodyScan(SubroutineEffects& effects, const ast::SubroutineSymbol* subroutine,
             std::set<const ast::SubroutineSymbol*>& pending)
        : effects_(effects), subroutine_(subroutine), pending_(pending) {}

    EffectSummary summary;

    void run() {
        for (const auto* formal : subroutine_->getArguments()) {
            const bool constRef = formal->direction == ast::ArgumentDirection::Ref &&
                                  formal->flags.has(ast::VariableFlags::Const);
            if (formal->direction == ast::ArgumentDirection::In || constRef) continue;
            const char* kind = formal->direction == ast::ArgumentDirection::Out     ? "output"
                               : formal->direction == ast::ArgumentDirection::InOut ? "inout"
                                                                                    : "ref";
            add(Effect::Argument, formal->location,
                std::string("has the ") + kind + " argument " + named(formal->name));
        }
        subroutine_->getBody().visit(*this);
        // A static local that some path reads before it assigns any of it, and
        // that is written, keeps its value from one call to the next (13.4.2).
        // A loop is taken to run: only what is certain is an error.
        for (const auto& [variable, at] : readFirst_)
            if (written_.contains(variable))
                add(Effect::State, at,
                    "keeps the static variable " + named(variable->name) +
                        " from one call to the next");
    }

    // Statements.

    void handle(const ast::VariableDeclStatement& statement) {
        // A static local's initializer runs once, not at each call (6.21).
        const auto& variable = statement.symbol;
        if (variable.lifetime == ast::VariableLifetime::Automatic)
            if (const auto* init = variable.getInitializer()) init->visit(*this);
    }

    void handle(const ast::BlockStatement& block) {
        if (block.blockKind == ast::StatementBlockKind::Sequential) {
            visitDefault(block);
            return;
        }
        add(Effect::Process, block.sourceRange.start(), "starts processes with fork");
        visitDefault(block);
    }

    void handle(const ast::ConditionalStatement& statement) {
        for (const auto& condition : statement.conditions) {
            condition.expr->visit(*this);
            if (condition.pattern) condition.pattern->visit(*this);
        }
        Branches branches(*this);
        branches.take(&statement.ifTrue);
        branches.take(statement.ifFalse);
    }

    void handle(const ast::CaseStatement& statement) {
        statement.expr.visit(*this);
        for (const auto& item : statement.items)
            for (const auto* expression : item.expressions)
                expression->visit(*this);
        Branches branches(*this);
        for (const auto& item : statement.items)
            branches.take(item.stmt);
        branches.take(statement.defaultCase);
    }

    void handle(const ast::PatternCaseStatement& statement) {
        statement.expr.visit(*this);
        Branches branches(*this);
        for (const auto& item : statement.items) {
            item.pattern->visit(*this);
            if (item.filter) item.filter->visit(*this);
            branches.take(item.stmt);
        }
        branches.take(statement.defaultCase);
    }

    void handle(const ast::RandCaseStatement& statement) {
        for (const auto& item : statement.items)
            item.expr->visit(*this);
        Branches branches(*this);
        for (const auto& item : statement.items)
            branches.take(item.stmt);
    }

    void handle(const ast::ForLoopStatement& loop) {
        for (const auto* init : loop.initializers)
            init->visit(*this);
        for (const auto* variable : loop.loopVars)
            if (const auto* init = variable->getInitializer()) init->visit(*this);
        if (loop.stopExpr) loop.stopExpr->visit(*this);
        loop.body.visit(*this);
        for (const auto* step : loop.steps)
            step->visit(*this);
    }

    void handle(const ast::ReturnStatement& statement) {
        visitDefault(statement);
        assigned_.reset();
    }

    void handle(const ast::RandSequenceStatement& sequence) {
        visitDefault(sequence);
        for (const auto* code : randSequenceCode(sequence))
            code->visit(*this);
    }

    void handle(const ast::EventTriggerStatement& trigger) {
        add(Effect::Process, trigger.sourceRange.start(), "triggers an event");
        visitDefault(trigger);
    }

    // Expressions.

    void handle(const ast::NamedValueExpression& named) { read(named.symbol, named); }
    void handle(const ast::HierarchicalValueExpression& named) { read(named.symbol, named); }

    void handle(const ast::MemberAccessExpression& access) {
        if (access.value().type->isClass())
            if (const auto* property = access.member.as_if<ast::ClassPropertySymbol>())
                readProperty(*property, isThisExpression(access.value()), access);
        access.value().visit(*this);
    }

    void handle(const ast::AssignmentExpression& assignment) {
        if (assignment.isLValueArg()) {
            // An output or inout argument of a call (13.5).
            write(assignment.left());
            return;
        }
        assignment.right().visit(*this);
        if (assignment.isCompound()) assignment.left().visit(*this);
        if (assignment.isNonBlocking())
            add(Effect::Write, assignment.sourceRange.start(), "makes a nonblocking assignment");
        write(assignment.left());
    }

    void handle(const ast::UnaryExpression& unary) {
        using enum ast::UnaryOperator;
        const auto op = unary.op;
        if (op == Preincrement || op == Predecrement || op == Postincrement ||
            op == Postdecrement) {
            unary.operand().visit(*this);
            write(unary.operand());
            return;
        }
        visitDefault(unary);
    }

    void handle(const ast::NewClassExpression& created) {
        // The object is new: what its constructor does to it is not an effect.
        add(Effect::Unseen, created.sourceRange.start(), "creates an object");
        if (const auto* constructor = created.constructorCall()) {
            if (const auto* call = constructor->as_if<ast::CallExpression>();
                call != nullptr && !call->isSystemCall()) {
                arguments(*call, *std::get<0>(call->subroutine));
                inherit(*std::get<0>(call->subroutine), Relation::NewObject);
                return;
            }
            constructor->visit(*this);
        }
    }

    void handle(const ast::CallExpression& call) {
        if (call.isSystemCall()) {
            systemCall(call);
            return;
        }
        const auto& callee = definitionOf(*std::get<0>(call.subroutine));
        const auto at = call.sourceRange.start();
        if (callee.flags.has(ast::MethodFlags::DPIImport) &&
            !callee.flags.has(ast::MethodFlags::Pure))
            add(Effect::Import, at,
                "calls the imported function " + named(callee.name) + ", which is not pure");
        if (callee.flags.has(ast::MethodFlags::BuiltIn)) {
            if (callee.name == "rand_mode" || callee.name == "constraint_mode")
                add(Effect::ConstraintMode, at, "calls " + std::string(callee.name));
            else if (listed(actingBuiltInMethods, callee.name))
                add(callee.name == "randomize" || callee.name == "srandom" ||
                            callee.name == "set_randstate"
                        ? Effect::SystemTask
                        : Effect::Process,
                    at, "calls the built-in method " + named(callee.name));
        }
        if (isVirtualMethod(callee))
            add(Effect::Unseen, at, "calls the virtual method " + named(callee.name));
        const auto* object = call.thisClass();
        if (object != nullptr) object->visit(*this);
        arguments(call, callee);
        inherit(callee, object == nullptr || isThisExpression(*object) ? Relation::SameObject
                                                                       : Relation::OtherObject);
    }

private:
    enum class Relation { SameObject, OtherObject, NewObject };
    using Assigned = std::optional<std::set<const ast::VariableSymbol*>>;

    /// The branches of one statement, of which one runs.
    class Branches {
    public:
        explicit Branches(BodyScan& scan) : scan_(scan), before_(scan.assigned_) {}
        Branches(const Branches&) = delete;
        Branches& operator=(const Branches&) = delete;
        ~Branches() { scan_.assigned_ = std::move(after_); }

        /// A branch, which may have no statement.
        void take(const ast::Statement* branch) {
            scan_.assigned_ = before_;
            if (branch != nullptr) branch->visit(scan_);
            if (!after_)
                after_ = std::move(scan_.assigned_);
            else if (scan_.assigned_)
                std::erase_if(*after_, [&](const auto* variable) {
                    return !scan_.assigned_->contains(variable);
                });
        }

    private:
        BodyScan& scan_;
        const Assigned before_;
        Assigned after_;
    };

    void add(Effect effect, slang::SourceLocation at, std::string what) {
        const auto name = subroutine_ != nullptr ? std::string(subroutine_->name) : std::string{};
        summary.add(effect, EffectSite{at, name, std::move(what)});
    }

    /// Whether the subroutine declares `symbol`: a formal, the return value,
    /// a local of the body, of one of its blocks or of a production of a
    /// randsequence in it, or an iterator.
    bool owns(const ast::Symbol& symbol) const {
        if (symbol.kind == ast::SymbolKind::Iterator || isThisVariable(symbol)) return true;
        for (const ast::Scope* scope = symbol.getParentScope(); scope != nullptr;) {
            const auto& owner = scope->asSymbol();
            if (&owner == subroutine_) return true;
            if (owner.kind != ast::SymbolKind::StatementBlock &&
                owner.kind != ast::SymbolKind::RandSeqProduction)
                return false;
            scope = owner.getParentScope();
        }
        return false;
    }

    /// The symbol as a local of static lifetime, or nothing.
    const ast::VariableSymbol* staticLocal(const ast::Symbol& symbol) const {
        if (symbol.kind != ast::SymbolKind::Variable || subroutine_ == nullptr ||
            &symbol == subroutine_->returnValVar || !owns(symbol))
            return nullptr;
        const auto& variable = symbol.as<ast::VariableSymbol>();
        return variable.lifetime == ast::VariableLifetime::Static ? &variable : nullptr;
    }

    static bool constant(const ast::Symbol& symbol) {
        const auto* variable = symbol.as_if<ast::VariableSymbol>();
        return variable != nullptr && variable->flags.has(ast::VariableFlags::Const);
    }

    static bool storage(const ast::Symbol& symbol) {
        switch (symbol.kind) {
            case ast::SymbolKind::Variable:
            case ast::SymbolKind::Net:
            case ast::SymbolKind::ClassProperty:
            case ast::SymbolKind::ModportPort:
            case ast::SymbolKind::ClockVar: return true;
            default: return false;
        }
    }

    void read(const ast::Symbol& symbol, const ast::Expression& at) {
        if (owns(symbol)) {
            if (const auto* variable = staticLocal(symbol); variable && assigned_ &&
                                                            !assigned_->contains(variable) &&
                                                            readOnce_.insert(variable).second)
                readFirst_.emplace_back(variable, at.sourceRange.start());
            return;
        }
        if (const auto* property = symbol.as_if<ast::ClassPropertySymbol>()) {
            readProperty(*property, true, at);
            return;
        }
        if (storage(symbol) && !constant(symbol))
            add(Effect::ReadOutside, at.sourceRange.start(), "reads " + named(symbol.name));
    }

    void readProperty(const ast::ClassPropertySymbol& property, bool ownObject,
                      const ast::Expression& at) {
        if (constant(property)) return;
        const bool member = ownObject && property.lifetime == ast::VariableLifetime::Automatic;
        add(member ? Effect::ReadThis : Effect::ReadOutside, at.sourceRange.start(),
            "reads " + named(property.name));
    }

    void writeSymbol(const ast::Symbol& symbol, bool ownObject, slang::SourceLocation at) {
        if (owns(symbol)) {
            if (const auto* variable = staticLocal(symbol)) {
                written_.insert(variable);
                if (assigned_) assigned_->insert(variable);
            }
            if (const auto* formal = symbol.as_if<ast::FormalArgumentSymbol>();
                formal && formal->direction == ast::ArgumentDirection::In)
                add(Effect::ChangesInput, at, "writes its argument " + named(symbol.name));
            return;
        }
        if (const auto* property = symbol.as_if<ast::ClassPropertySymbol>();
            property && ownObject && property->lifetime == ast::VariableLifetime::Automatic) {
            add(Effect::WriteThis, at, "writes " + named(symbol.name));
            return;
        }
        add(Effect::Write, at, "writes " + named(symbol.name));
    }

    /// The storage an lvalue writes; its indices and handles are read.
    void write(const ast::Expression& target) {
        switch (target.kind) {
            case ast::ExpressionKind::NamedValue:
            case ast::ExpressionKind::HierarchicalValue:
                writeSymbol(target.as<ast::ValueExpressionBase>().symbol, true,
                            target.sourceRange.start());
                return;
            case ast::ExpressionKind::ElementSelect: {
                const auto& select = target.as<ast::ElementSelectExpression>();
                select.selector().visit(*this);
                write(select.value());
                return;
            }
            case ast::ExpressionKind::RangeSelect: {
                const auto& select = target.as<ast::RangeSelectExpression>();
                select.left().visit(*this);
                select.right().visit(*this);
                write(select.value());
                return;
            }
            case ast::ExpressionKind::MemberAccess: {
                const auto& access = target.as<ast::MemberAccessExpression>();
                if (!access.value().type->isClass()) {
                    write(access.value());
                    return;
                }
                access.value().visit(*this);
                writeSymbol(access.member, isThisExpression(access.value()),
                            target.sourceRange.start());
                return;
            }
            case ast::ExpressionKind::Concatenation:
                for (const auto* operand : target.as<ast::ConcatenationExpression>().operands())
                    write(*operand);
                return;
            case ast::ExpressionKind::Streaming:
                for (const auto& stream :
                     target.as<ast::StreamingConcatenationExpression>().streams())
                    write(stream.withExpr ? *stream.withExpr : *stream.operand);
                return;
            case ast::ExpressionKind::Conversion:
                write(target.as<ast::ConversionExpression>().operand());
                return;
            default: target.visit(*this); return;
        }
    }

    void arguments(const ast::CallExpression& call, const ast::SubroutineSymbol& callee) {
        const auto formals = callee.getArguments();
        const auto actuals = call.arguments();
        for (std::size_t i = 0; i < actuals.size(); ++i) {
            const auto* formal = i < formals.size() ? formals[i] : nullptr;
            if (formal != nullptr && formal->direction == ast::ArgumentDirection::Ref &&
                !formal->flags.has(ast::VariableFlags::Const)) {
                actuals[i]->visit(*this);
                write(*actuals[i]);
            } else {
                actuals[i]->visit(*this);
            }
        }
    }

    void systemCall(const ast::CallExpression& call) {
        const auto& info = std::get<1>(call.subroutine);
        const auto name = call.getSubroutineName();
        const auto at = call.sourceRange.start();
        const auto args = call.arguments();
        if (name == "rand_mode" || name == "constraint_mode") {
            // With a value it sets the mode; without, it reads it (18.8, 18.9).
            if (args.size() > 1) add(Effect::ConstraintMode, at, "calls " + std::string(name));
        } else if (listed(actingSystemNames, name) || name.starts_with("$async$") ||
                   name.starts_with("$sync$")) {
            add(Effect::SystemTask, at, "calls " + std::string(name));
        }
        if (name.starts_with('$') && !listed(constantSystemNames, name))
            add(Effect::SystemFunction, at,
                "calls " + std::string(name) + ", which is not a constant system function");
        call.visitExprsNoArgs(*this);
        for (std::size_t i = 0; i < args.size(); ++i) {
            args[i]->visit(*this);
            if (info.subroutine->isArgByRef(i)) write(*args[i]);
        }
    }

    void inherit(const ast::SubroutineSymbol& callee, Relation relation) {
        const auto summaryOfCallee = effects_.summarise(callee, pending_);
        for (std::size_t i = 0; i < effectCount; ++i) {
            const auto& site = summaryOfCallee.sites[i];
            if (!site) continue;
            auto effect = static_cast<Effect>(i);
            // The callee's own arguments are written at the call, above.
            if (effect == Effect::Argument || effect == Effect::ChangesInput) continue;
            if (effect == Effect::WriteThis || effect == Effect::ReadThis) {
                if (relation == Relation::NewObject) continue;
                if (relation == Relation::OtherObject)
                    effect = effect == Effect::WriteThis ? Effect::Write : Effect::ReadOutside;
            }
            summary.add(effect, *site);
        }
    }

    SubroutineEffects& effects_;
    const ast::SubroutineSymbol* subroutine_;
    std::set<const ast::SubroutineSymbol*>& pending_;
    /// The static locals that every path to this point has assigned, or
    /// nothing where no path comes by.
    Assigned assigned_{std::in_place};
    /// The static locals that some path reads before it assigns them, in the
    /// order of the body.
    std::vector<std::pair<const ast::VariableSymbol*, slang::SourceLocation>> readFirst_;
    std::set<const ast::VariableSymbol*> readOnce_;
    std::set<const ast::VariableSymbol*> written_;
};

}  // namespace

EffectSummary SubroutineEffects::summarise(const ast::SubroutineSymbol& subroutine,
                                           std::set<const ast::SubroutineSymbol*>& pending) {
    if (const auto found = done_.find(&subroutine); found != done_.end()) return found->second;
    if (active_.contains(&subroutine)) {
        // A cycle: the caller that started it gathers these effects.
        pending.insert(&subroutine);
        return {};
    }
    active_.insert(&subroutine);
    std::set<const ast::SubroutineSymbol*> inner;
    BodyScan scan(*this, &subroutine, inner);
    scan.run();
    active_.erase(&subroutine);
    inner.erase(&subroutine);
    if (inner.empty()) done_.emplace(&subroutine, scan.summary);
    pending.insert(inner.begin(), inner.end());
    return scan.summary;
}

const EffectSummary& SubroutineEffects::of(const ast::SubroutineSymbol& subroutine) {
    // What a module does for the interface (25.7).
    const auto& body = definitionOf(subroutine);
    std::set<const ast::SubroutineSymbol*> pending;
    (void)summarise(body, pending);
    return done_.at(&body);
}

bool SubroutineEffects::mayWrite(const ast::Expression& expression) {
    std::set<const ast::SubroutineSymbol*> pending;
    BodyScan scan(*this, nullptr, pending);
    expression.visit(scan);
    const auto& found = scan.summary;
    // A system function that is not a constant one may be a foreign one.
    return forbiddenEffect(found, false, false) != nullptr || found[Effect::Unseen] ||
           found[Effect::SystemFunction];
}

const EffectSite* forbiddenEffect(const EffectSummary& summary, bool coverage, bool resolution) {
    for (std::size_t i = 0; i < effectCount; ++i) {
        const auto effect = static_cast<Effect>(i);
        const bool clause19_5 = effect == Effect::ReadOutside || effect == Effect::ReadThis ||
                                effect == Effect::SystemFunction;
        if (clause19_5 && !coverage) continue;
        if (effect == Effect::ChangesInput && !resolution) continue;
        if (effect == Effect::Unseen) continue;
        if (const auto& site = summary.sites[i]; site.has_value()) return &site.value();
    }
    return nullptr;
}

namespace {

/// The callers of 6.6.7, 16.6, 17.8 and 18.5.11.
class EffectCallers : public ast::ASTVisitor<EffectCallers, ast::VisitFlags::AllGood> {
public:
    struct Report {
        std::string message;
        slang::SourceLocation noteAt;
        std::string note;
    };
    std::map<slang::SourceLocation, Report> reports;

    void handle(const ast::NetType& nettype) {
        if (const auto* resolve = nettype.getResolutionFunction())
            if (const auto* site = forbiddenEffect(effects_.of(*resolve), false, true))
                record(nettype.location,
                       "the resolution function " + named(resolve->name) + " of nettype " +
                           named(nettype.name),
                       "6.6.7", *site, false);
        visitDefault(nettype);
    }

    void handle(const ast::ConcurrentAssertionStatement& statement) {
        // The property, not the action blocks, which are procedural (16.14.1).
        within(Context::Assertion, [&] { statement.propertySpec.visit(*this); });
        if (statement.ifTrue) statement.ifTrue->visit(*this);
        if (statement.ifFalse) statement.ifFalse->visit(*this);
    }

    void handle(const ast::RandSequenceStatement& sequence) {
        visitDefault(sequence);
        for (const auto* code : randSequenceCode(sequence))
            code->visit(*this);
    }

    void handle(const ast::SequenceWithMatchExpr& sequence) {
        sequence.expr.visit(*this);
        // The subroutine calls of match items may act (16.11).
        within(Context::None, [&] {
            for (const auto* item : sequence.matchItems)
                item->visit(*this);
        });
    }

    void handle(const ast::FirstMatchAssertionExpr& sequence) {
        sequence.seq.visit(*this);
        within(Context::None, [&] {
            for (const auto* item : sequence.matchItems)
                item->visit(*this);
        });
    }

    void handle(const ast::ConstraintBlockSymbol& block) {
        within(Context::Constraint, [&] { block.getConstraints().visit(*this); });
    }

    void handle(const ast::AssignmentExpression& assignment) {
        // The right side of an assignment to a checker variable (17.8).
        const auto* target = assignment.left().getSymbolReference();
        const bool checkerVariable =
            target != nullptr && target->kind == ast::SymbolKind::Variable &&
            target->getParentScope() != nullptr &&
            target->getParentScope()->asSymbol().kind == ast::SymbolKind::CheckerInstanceBody;
        assignment.left().visit(*this);
        if (checkerVariable)
            within(Context::Checker, [&] { assignment.right().visit(*this); });
        else
            assignment.right().visit(*this);
    }

    void handle(const ast::CallExpression& call) {
        if (call.isSystemCall()) {
            const auto& info = std::get<1>(call.subroutine);
            if (info.extraInfo.index() == 2) {
                // The inline constraints of randomize (18.7).
                if (const auto* object = call.thisClass()) object->visit(*this);
                for (const auto* arg : call.arguments())
                    arg->visit(*this);
                if (const auto* inline_ = std::get<2>(info.extraInfo).inlineConstraints)
                    within(Context::Constraint, [&] { inline_->visit(*this); });
                return;
            }
            visitDefault(call);
            return;
        }
        if (context_ != Context::None) {
            const auto& callee = *std::get<0>(call.subroutine);
            if (const auto* site = forbiddenEffect(effects_.of(callee), false, false)) {
                const auto [where, clause] = contextName();
                record(call.sourceRange.start(),
                       "function " + named(callee.name) + " is called in " + where, clause, *site,
                       true);
            }
        }
        visitDefault(call);
    }

private:
    enum class Context { None, Assertion, Checker, Constraint };

    template <typename F> void within(Context context, F&& f) {
        const auto saved = std::exchange(context_, context);
        std::forward<F>(f)();
        context_ = saved;
    }

    std::pair<std::string, std::string> contextName() const {
        switch (context_) {
            case Context::Assertion: return {"a concurrent assertion", "16.6"};
            case Context::Checker: return {"an assignment to a checker variable", "17.8"};
            case Context::Constraint: return {"a constraint", "18.5.11"};
            default: return {"", ""};
        }
    }

    void record(slang::SourceLocation at, const std::string& subject, const std::string& clause,
                const EffectSite& site, bool called) {
        Report report;
        report.message =
            subject + (called ? " but " : " ") + site.what + " (IEEE 1800-2023 " + clause + ")";
        report.noteAt = site.at;
        report.note = named(site.subroutine) + " " + site.what;
        reports.try_emplace(at, std::move(report));
    }

    SubroutineEffects effects_;
    Context context_ = Context::None;
};

}  // namespace

QueryCheckResult checkSubroutineEffects(ast::Compilation& compilation) {
    EffectCallers callers;
    compilation.getRoot().visit(callers);
    QueryCheckResult result;
    const auto& sourceManager = *compilation.getSourceManager();
    for (const auto& [at, report] : callers.reports) {
        ++result.numErrors;
        rememberError(result.firstError, sourceManager, at, report.message);
        result.diagnostics +=
            diagnosticPlace(sourceManager, at) + ": error: " + report.message + "\n";
        if (report.noteAt.valid())
            result.diagnostics +=
                diagnosticPlace(sourceManager, report.noteAt) + ": note: " + report.note + "\n";
    }
    return result;
}

}  // namespace kirimasim::front
