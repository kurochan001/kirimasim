// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// The object model of VPI (IEEE 1800-2023 37; VPI_SPEC.md, "The object
// model"): what each construct of the elaborated design is, in rows that the
// kernel hands to an application without knowing the constructs.
#include "base_type.h"
#include "extern_methods.h"
#include "kirimasim/sir/module_path.h"
#include "library_cell.h"
#include "lowerer.h"
#include "slang/ast/ASTVisitor.h"
#include "slang/ast/Constraints.h"
#include "slang/ast/Patterns.h"
#include "slang/ast/expressions/AssignmentExpressions.h"
#include "slang/ast/expressions/CallExpression.h"
#include "slang/ast/expressions/ConversionExpression.h"
#include "slang/ast/expressions/LiteralExpressions.h"
#include "slang/ast/expressions/MiscExpressions.h"
#include "slang/ast/expressions/OperatorExpressions.h"
#include "slang/ast/expressions/SelectExpressions.h"
#include "slang/ast/statements/ConditionalStatements.h"
#include "slang/ast/statements/LoopStatements.h"
#include "slang/ast/statements/MiscStatements.h"
#include "slang/ast/symbols/BlockSymbols.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/CompilationUnitSymbols.h"
#include "slang/ast/symbols/InstanceSymbols.h"
#include "slang/ast/symbols/MemberSymbols.h"
#include "slang/ast/symbols/ParameterSymbols.h"
#include "slang/ast/symbols/PortSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/symbols/VariableSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/ast/types/NetType.h"
#include "slang/syntax/AllSyntax.h"
#include "slang/syntax/SyntaxPrinter.h"
#include "vpi_numbers.h"
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <utility>
namespace kirimasim::front {
namespace {
constexpr std::uint32_t kNoRow = UINT32_MAX;

struct OperatorForm {
    vpi::N number;
    std::string_view text;
    int binding;  ///< Table 11-2, the tightest the highest.
};
constexpr int kPrimary = 20, kUnary = 14, kRelation = 9, kCondition = 2, kImplication = 1;
OperatorForm formOf(ast::BinaryOperator op) {
    using B = ast::BinaryOperator;
    switch (op) {
        case B::Add: return {vpi::AddOp, "+", 11};
        case B::Subtract: return {vpi::SubOp, "-", 11};
        case B::Multiply: return {vpi::MultOp, "*", 12};
        case B::Divide: return {vpi::DivOp, "/", 12};
        case B::Mod: return {vpi::ModOp, "%", 12};
        case B::BinaryAnd: return {vpi::BitAndOp, "&", 7};
        case B::BinaryOr: return {vpi::BitOrOp, "|", 5};
        case B::BinaryXor: return {vpi::BitXorOp, "^", 6};
        case B::BinaryXnor: return {vpi::BitXNorOp, "~^", 6};
        case B::Equality: return {vpi::EqOp, "==", 8};
        case B::Inequality: return {vpi::NeqOp, "!=", 8};
        case B::CaseEquality: return {vpi::CaseEqOp, "===", 8};
        case B::CaseInequality: return {vpi::CaseNeqOp, "!==", 8};
        case B::GreaterThanEqual: return {vpi::GeOp, ">=", 9};
        case B::GreaterThan: return {vpi::GtOp, ">", 9};
        case B::LessThanEqual: return {vpi::LeOp, "<=", 9};
        case B::LessThan: return {vpi::LtOp, "<", 9};
        case B::WildcardEquality: return {vpi::WildEqOp, "==?", 8};
        case B::WildcardInequality: return {vpi::WildNeqOp, "!=?", 8};
        case B::LogicalAnd: return {vpi::LogAndOp, "&&", 4};
        case B::LogicalOr: return {vpi::LogOrOp, "||", 3};
        case B::LogicalImplication: return {vpi::ImplyOp, "->", kImplication};
        case B::LogicalEquivalence: return {vpi::IffOp, "<->", kImplication};
        case B::LogicalShiftLeft: return {vpi::LShiftOp, "<<", 10};
        case B::LogicalShiftRight: return {vpi::RShiftOp, ">>", 10};
        case B::ArithmeticShiftLeft: return {vpi::ArithLShiftOp, "<<<", 10};
        case B::ArithmeticShiftRight: return {vpi::ArithRShiftOp, ">>>", 10};
        case B::Power: return {vpi::PowerOp, "**", 13};
    }
    return {vpi::NullOp, "?", kPrimary};
}
OperatorForm formOf(ast::UnaryOperator op) {
    using U = ast::UnaryOperator;
    switch (op) {
        case U::Plus: return {vpi::PlusOp, "+", kUnary};
        case U::Minus: return {vpi::MinusOp, "-", kUnary};
        case U::BitwiseNot: return {vpi::BitNegOp, "~", kUnary};
        case U::BitwiseAnd: return {vpi::UnaryAndOp, "&", kUnary};
        case U::BitwiseOr: return {vpi::UnaryOrOp, "|", kUnary};
        case U::BitwiseXor: return {vpi::UnaryXorOp, "^", kUnary};
        case U::BitwiseNand: return {vpi::UnaryNandOp, "~&", kUnary};
        case U::BitwiseNor: return {vpi::UnaryNorOp, "~|", kUnary};
        case U::BitwiseXnor: return {vpi::UnaryXNorOp, "~^", kUnary};
        case U::LogicalNot: return {vpi::NotOp, "!", kUnary};
        case U::Preincrement: return {vpi::PreIncOp, "++", kUnary};
        case U::Predecrement: return {vpi::PreDecOp, "--", kUnary};
        case U::Postincrement: return {vpi::PostIncOp, "++", kUnary};
        case U::Postdecrement: return {vpi::PostDecOp, "--", kUnary};
    }
    return {vpi::NullOp, "?", kUnary};
}
struct PrimitiveForm {
    std::string_view name;
    vpi::N number;
    bool transistor;
};
constexpr PrimitiveForm primitiveForms[] = {
    {"and", vpi::AndPrim, false},          {"nand", vpi::NandPrim, false},
    {"nor", vpi::NorPrim, false},          {"or", vpi::OrPrim, false},
    {"xor", vpi::XorPrim, false},          {"xnor", vpi::XnorPrim, false},
    {"buf", vpi::BufPrim, false},          {"not", vpi::NotPrim, false},
    {"bufif0", vpi::Bufif0Prim, false},    {"bufif1", vpi::Bufif1Prim, false},
    {"notif0", vpi::Notif0Prim, false},    {"notif1", vpi::Notif1Prim, false},
    {"pullup", vpi::PullupPrim, false},    {"pulldown", vpi::PulldownPrim, false},
    {"nmos", vpi::NmosPrim, true},         {"pmos", vpi::PmosPrim, true},
    {"cmos", vpi::CmosPrim, true},         {"rnmos", vpi::RnmosPrim, true},
    {"rpmos", vpi::RpmosPrim, true},       {"rcmos", vpi::RcmosPrim, true},
    {"tran", vpi::TranPrim, true},         {"tranif0", vpi::Tranif0Prim, true},
    {"tranif1", vpi::Tranif1Prim, true},   {"rtran", vpi::RtranPrim, true},
    {"rtranif0", vpi::Rtranif0Prim, true}, {"rtranif1", vpi::Rtranif1Prim, true},
};
int strengthNumber(ast::DriveStrength strength) {
    switch (strength) {
        case ast::DriveStrength::Supply: return vpi::SupplyDrive;
        case ast::DriveStrength::Strong: return vpi::StrongDrive;
        case ast::DriveStrength::Pull: return vpi::PullDrive;
        case ast::DriveStrength::Weak: return vpi::WeakDrive;
        case ast::DriveStrength::HighZ: return vpi::HiZ;
    }
    return vpi::StrongDrive;
}
int qualifierNumber(ast::UniquePriorityCheck check) {
    switch (check) {
        case ast::UniquePriorityCheck::Unique:
        case ast::UniquePriorityCheck::Unique0: return vpi::UniqueQualifier;
        case ast::UniquePriorityCheck::Priority: return vpi::PriorityQualifier;
        case ast::UniquePriorityCheck::None: break;
    }
    return vpi::NoQualifier;
}
// The text of an expression as the source spells it, without white space.
std::string spelled(const slang::syntax::SyntaxNode& given) {
    const auto* inner = &given;
    while (const auto* e = inner->as_if<slang::syntax::ParenthesizedExpressionSyntax>())
        inner = e->expression;
    const auto& node = *inner;
    slang::syntax::SyntaxPrinter printer;
    printer.setIncludeTrivia(false).setIncludeComments(false).print(node);
    return printer.str();
}
// 37.59, detail 2, describes an expression as written: conversions that the
// language adds have no object.
const ast::Expression& written(const ast::Expression& e) {
    const auto* inner = &e;
    for (;;) {
        const auto* conversion = inner->as_if<ast::ConversionExpression>();
        // That of a stream to the type that it is assigned to is one (11.4.14).
        if (conversion == nullptr ||
            (!conversion->isImplicit() &&
             conversion->conversionKind != ast::ConversionKind::StreamingConcat))
            return *inner;
        inner = &conversion->operand();
    }
}
/// An actual argument as written: slang has that of an output as an assignment.
const ast::Expression& actual(const ast::Expression* argument) {
    const auto* out = argument->as_if<ast::AssignmentExpression>();
    // Between types there is a conversion.
    return out != nullptr && written(out->right()).kind == ast::ExpressionKind::EmptyArgument
               ? out->left()
               : *argument;
}
/// What a select chooses from. One that slang makes from a part-select has the
/// indices of the vector, whose bit or part it is.
const ast::Expression& chosenFrom(const ast::Expression& select, const ast::Expression& value) {
    const auto* inner = &written(value);
    while (select.syntax == nullptr && inner->kind == ast::ExpressionKind::RangeSelect &&
           inner->as<ast::RangeSelectExpression>().getSelectionKind() ==
               ast::RangeSelectionKind::Simple)
        inner = &written(inner->as<ast::RangeSelectExpression>().value());
    return *inner;
}
}  // namespace
std::int32_t literalKind(const ast::Expression& e) {
    using E = ast::ExpressionKind;
    using L = slang::LiteralBase;
    if (e.kind == E::UnbasedUnsizedIntegerLiteral) return vpi::BinaryConst;
    if (e.kind == E::RealLiteral) return vpi::RealConst;
    if (e.kind == E::TimeLiteral) return vpi::TimeConst;
    if (e.kind != E::IntegerLiteral) return 0;
    const auto* based =
        e.syntax ? e.syntax->as_if<slang::syntax::IntegerVectorExpressionSyntax>() : nullptr;
    switch (based ? based->base.numericFlags().base() : L::Decimal) {
        case L::Binary: return vpi::BinaryConst;
        case L::Octal: return vpi::OctConst;
        case L::Hex: return vpi::HexConst;
        case L::Decimal: break;
    }
    return vpi::DecConst;
}

class ObjectModel {
public:
    explicit ObjectModel(Lowerer& lowerer) : l_(lowerer), rows_(lowerer.design_.objectModel) {}
    void build(const ast::RootSymbol& root) {
        compilation_ = &root.getCompilation();
        for (const auto& given : root.getCompilation().getDPIExports())
            exports_.emplace(given.subroutine, &given);
        for (const auto* top : root.topInstances)
            (void)instance(*top, kNoRow);
        // 3.12.1 and 37.10: a compilation unit is a package that says so.
        for (const auto* unit : root.compilationUnits) {
            const auto row = declared(*unit, vpi::Package);
            number(row, vpi::Automatic, false);
            members(*unit, row);
        }
        for (const auto* package : root.getCompilation().getPackages())
            if (package->name != "std") {
                const auto row = declared(*package, vpi::Package);
                // 37.3.7: the default lifetime of what its routines declare.
                number(row, vpi::Automatic,
                       package->defaultLifetime == ast::VariableLifetime::Automatic);
                number(row, vpi::DefNetType, defaultNet(package->defaultNetType));
                members(*package, row);
            }
        // What a class names adds more classes.
        for (std::size_t made = 0, defined = 0;
             made < specializations_.size() || defined < definitions_.size();)
            if (made < specializations_.size()) {
                const auto [type, row] = specializations_[made++];
                specialization(*type, row);
            } else {
                const auto [symbol, row] = definitions_[defined++];
                classDefinition(*symbol, row);
            }
        for (const auto& [name, method] : methods_)
            finish(method);
        joinLabels();
        std::map<Source, std::vector<sir::ModelHome>> homes;
        for (const auto& [symbol, places] : l_.homes_)
            if (classAround(*symbol) != nullptr) {
                auto& all = homes[origin(*symbol)];
                all.insert(all.end(), places.begin(), places.end());
            }
        for (const auto& [row, source] : variables_)
            if (const auto known = homes.find(source); known != homes.end())
                execution(row).homes = known->second;
        l_.design_.modelExecutions.reserve(executions_.size());
        for (auto& [row, one] : executions_)
            l_.design_.modelExecutions.push_back(std::move(one));
        classes();
    }

    /// Only what the names of the members of structures need: the variables
    /// and the nets that have some, with their types.
    void structures(const ast::RootSymbol& root) {
        compilation_ = &root.getCompilation();
        for (const auto* top : root.topInstances)
            structures(top->body);
        for (const auto* package : root.getCompilation().getPackages())
            structures(*package);
    }

private:
    void structures(const ast::Scope& owner) {
        using K = ast::SymbolKind;
        for (const auto& member : owner.members())
            switch (member.kind) {
                case K::Instance: structures(member.as<ast::InstanceSymbol>().body); break;
                case K::InstanceArray:
                case K::GenerateBlockArray:
                case K::StatementBlock:
                case K::Subroutine: structures(member.as<ast::Scope>()); break;
                case K::GenerateBlock:
                    if (!member.as<ast::GenerateBlockSymbol>().isUninstantiated)
                        structures(member.as<ast::Scope>());
                    break;
                case K::Variable:
                    // One of a frame has no value by its name.
                    if (member.as<ast::VariableSymbol>().lifetime ==
                        ast::VariableLifetime::Automatic)
                        break;
                    [[fallthrough]];
                case K::Net:
                    if (hasMembers(member.as<ast::ValueSymbol>().getType()))
                        (void)declared(member, typeOfValue(member));
                    break;
                default: break;
            }
    }
    static bool hasMembers(const ast::Type& type) {
        const auto& shape = type.getCanonicalType();
        return shape.isArray() ? hasMembers(*shape.getArrayElementType())
                               : shape.isStruct() || shape.isUnion();
    }
    /// 39.3.1: what a label names is the assertion itself, and slang has a
    /// block there, which an argument of a control task stands for.
    void joinLabels() {
        std::map<Row, Row> meant;
        for (const auto& [row, symbol] : named_)
            if (const auto known = labels_.find(symbol); known != labels_.end()) {
                rows_[row].declared.clear();
                meant.emplace(row, known->second);
            }
        if (meant.empty()) return;
        for (auto& row : rows_)
            for (auto& link : row.links)
                for (auto& target : link.rows)
                    if (const auto known = meant.find(target); known != meant.end())
                        target = known->second;
    }

    using Row = std::uint32_t;
    Lowerer& l_;
    const ast::Compilation* compilation_ = nullptr;
    std::map<Row, sir::ModelExecution> executions_;
    sir::ModelExecution& execution(Row row) {
        auto& one = executions_[row];
        one.row = row;
        return one;
    }
    std::vector<sir::ModelObject>& rows_;
    // kirimasim: unordered-ok looked up only
    std::unordered_map<std::string, Row> declared_;
    // kirimasim: unordered-ok looked up only
    std::unordered_map<const ast::Symbol*, Row> symbols_;
    // kirimasim: unordered-ok looked up only
    std::unordered_map<const ast::Type*, Row> types_;
    /// Those of the class whose definition is being given that its type
    /// parameters leave open.
    // kirimasim: unordered-ok looked up only
    std::unordered_map<const ast::Type*, Row> openTypes_;
    /// The name of an interface port inside its module.
    // kirimasim: unordered-ok looked up only
    std::unordered_map<const ast::InterfacePortSymbol*, Row> references_;
    /// The parts of arrays of interfaces that ports take, by their elements.
    std::map<std::vector<const ast::Symbol*>, Row> partArrays_;
    /// The array types without a typedef: what an element and an index are,
    /// the kind of array, and its bounds.
    std::map<std::tuple<Row, Row, ast::SymbolKind, std::int32_t, std::int32_t>, Row> arrays_;
    /// The classes and their specializations, in the order of their rows.
    std::vector<std::pair<const ast::Symbol*, Row>> definitions_;
    std::vector<std::pair<const ast::ClassType*, Row>> specializations_;
    /// The class whose definition is being given, and the rows that its
    /// members have there. They have no values (37.31, detail 2).
    const ast::ClassType* definition_ = nullptr;
    // kirimasim: unordered-ok looked up only
    std::unordered_map<const ast::Symbol*, Row> defined_;
    /// A method of a class: its statements belong to the definition, as it is
    /// written once, and execute where any specialization of it does.
    using Source = std::pair<const slang::syntax::SyntaxNode*, int>;
    /// Which of the instructions of a source become those of a row.
    enum class Part : std::uint8_t { Statement, Scope, Call };
    struct Method {
        Row body = kNoRow;
        std::vector<std::tuple<Row, Source, Part>> parts;
        std::vector<std::pair<Row, const ast::SubroutineSymbol*>> made;  ///< By specializations.
    };
    /// The automatic variables of the methods, whose rows are the definition's too.
    std::vector<std::pair<Row, Source>> variables_;
    std::map<std::pair<Row, std::string_view>, Method> methods_;
    Method* method_ = nullptr;  ///< The one whose statements are being given.
    /// The scope and the procedure that are being given, for the names in the
    /// bounds of delays and for the clock that an assertion infers.
    const ast::Scope* place_ = nullptr;
    /// The expressions with a value in the one that is being made, and what
    /// the functions made for it have of them.
    struct Computed {
        Row row;
        const ast::Expression* e;
        const ast::Scope* place;
        const ast::Expression* queue;  ///< Whose last index a `$` in it is.
    };
    std::vector<Computed> computed_;
    const ast::Expression* queue_ = nullptr;
    /// The references of ref ports and arguments, and whether the actual
    /// object of a reference is being given.
    std::map<const ast::Symbol*, Row> ports_;
    bool through_ = false;
    /// The assertions by the blocks that slang makes of their labels, and the
    /// rows that arguments have for such blocks.
    std::map<const ast::Symbol*, Row> labels_;
    std::map<const ast::PrimitiveSymbol*, Row> udps_;  ///< The definitions of the primitives.
    std::set<std::pair<Row, const slang::syntax::SyntaxNode*>> attributed_;
    /// What an export declaration names (35.7).
    std::map<const ast::Symbol*, const ast::Compilation::DPIExport*> exports_;
    std::vector<std::pair<Row, const ast::Symbol*>> named_;
    /// The code points of the instance that is being given, if it has any.
    const Lowerer::CodeSites* sites_ = nullptr;
    std::map<const ast::Expression*, std::pair<sir::SubroutineId, sir::TempId>> parts_;
    Lowerer::Judgements judgements_;
    int depth_ = 0;
    const ast::ProceduralBlockSymbol* procedure_ = nullptr;
    /// The clock around a part of a property, and the formal arguments of the
    /// declaration that is being given.
    const ast::TimingControl* clock_ = nullptr;
    std::map<std::string_view, Row> formals_;
    std::map<const ast::AssertionExpr*, const slang::syntax::SyntaxNode*> behind_;
    /// The rows of the Boolean expressions of the assertion being given.
    std::map<const ast::Expression*, Row> tested_;
    static bool isAssertion(vpi::N type) {
        return type == vpi::Assert || type == vpi::Assume || type == vpi::Cover ||
               type == vpi::Restrict || type == vpi::ImmediateAssert ||
               type == vpi::ImmediateAssume || type == vpi::ImmediateCover;
    }

    Row make(vpi::N type, slang::SourceLocation at, Row scope) {
        sir::ModelObject row;
        row.type = type;
        row.scope = scope;
        row.location = l_.loc(at);
        rows_.push_back(std::move(row));
        return static_cast<Row>(rows_.size() - 1);
    }
    /// The row that stands for a declared object, one for each.
    Row declared(std::string path, vpi::N type, slang::SourceLocation at) {
        const auto [found, added] = declared_.try_emplace(std::move(path), kNoRow);
        if (added) {
            found->second = make(type, at, kNoRow);
            rows_[found->second].declared = found->first;
        }
        return found->second;
    }
    /// A block without a name adds nothing to the full names of what it
    /// declares, so two of them may give one name to two objects.
    static bool inUnnamedBlock(const ast::Symbol& symbol) {
        const auto* scope = symbol.getParentScope();
        return scope != nullptr && scope->asSymbol().kind == ast::SymbolKind::StatementBlock &&
               scope->asSymbol().name.empty();
    }
    Row declared(const ast::Symbol& symbol, vpi::N type) {
        auto& known =
            definition_ != nullptr && classAround(symbol) == definition_ ? defined_ : symbols_;
        const auto [found, added] = known.try_emplace(&symbol, kNoRow);
        if (!added) return found->second;
        const auto row = declare(symbol, type);
        known[&symbol] = row;
        if (const auto* constant = symbol.as_if<ast::EnumValueSymbol>()) enumerated(row, *constant);
        home(symbol, row);
        if (const auto* child = symbol.as_if<ast::InstanceSymbol>())
            attributes(row, child->getDefinition(), true);
        attributes(row, symbol, symbol.kind == ast::SymbolKind::Package);
        return row;
    }
    /// 37.83: the attributes that a construct has in the source, one row for
    /// each. `definition` is for those of the definition of an instance, of a
    /// port or of a parameter, which stand apart from the ones where the
    /// instance is.
    void attributes(Row row, const ast::Symbol& symbol, bool definition = false) {
        const auto given = compilation_->getAttributes(symbol);
        attributes(row, given, definition);
        // slang keeps none for a class or a clocking block.
        const auto* syntax = symbol.getSyntax();
        const auto* member =
            syntax != nullptr ? syntax->as_if<slang::syntax::MemberSyntax>() : nullptr;
        if (given.empty() && member != nullptr && symbol.getParentScope() != nullptr)
            attributes(row,
                       ast::AttributeSymbol::fromSyntax(member->attributes,
                                                        *symbol.getParentScope(), symbol),
                       definition);
    }
    void attributes(Row row, std::span<const ast::AttributeSymbol* const> given,
                    bool definition = false) {
        for (const auto* one : given) {
            const auto value = l_.attributeValue(*one);
            if (value == sir::kNone) continue;
            // slang gives those of a named block to its statement as well.
            if (!attributed_.emplace(row, one->getSyntax()).second) continue;
            const auto made = make(vpi::Attribute, one->location, kNoRow);
            rows_[made].name = one->name;
            rows_[made].value = value;
            number(made, vpi::DefAttribute, definition);
            definedAt(made, one->location);
            link(made, vpi::Parent, row);
            link(row, vpi::Attribute, made);
        }
    }
    /// The file and the line of a definition.
    void definedAt(Row row, slang::SourceLocation place) {
        const auto at = l_.loc(place);
        number(row, vpi::DefLineNo, at.line);
        if (at.file < l_.design_.sources.size())
            text(row, vpi::DefFile, l_.design_.sources[at.file]);
    }
    /// Where an automatic variable is while its scope is active (37.43).
    void home(const ast::Symbol& symbol, Row row) {
        const auto* variable = symbol.as_if<ast::VariableSymbol>();
        if (variable == nullptr || variable->kind == ast::SymbolKind::ClassProperty ||
            variable->lifetime != ast::VariableLifetime::Automatic)
            return;
        if (classAround(symbol) != nullptr) {
            const auto source = origin(symbol);
            if (definition_ == nullptr || source.first == nullptr) return;
            variables_.emplace_back(row, source);
        } else if (const auto known = l_.homes_.find(&symbol); known != l_.homes_.end())
            execution(row).homes = known->second;
        else
            return;
        number(row, vpi::Automatic, 1);
        number(row, vpi::AllocScheme, vpi::AutomaticScheme);
        if (rows_[row].scope == kNoRow) rows_[row].scope = holder(symbol);
    }
    /// Where a variable of a method is declared: by a declaration of its own, or
    /// by the function whose result it is.
    static Source origin(const ast::Symbol& symbol) {
        if (const auto* syntax = symbol.getSyntax()) return {syntax, -1};
        const auto* routine = symbol.getParentScope()->asSymbol().as_if<ast::SubroutineSymbol>();
        if (routine == nullptr || routine->returnValVar != &symbol) return {nullptr, -1};
        return {routine->getSyntax(), -2};
    }
    /// The class that something is in, at any depth.
    static const ast::ClassType* classAround(const ast::Symbol& symbol) {
        for (const auto* scope = symbol.getParentScope(); scope != nullptr;
             scope = scope->asSymbol().getParentScope()) {
            const auto& owner = scope->asSymbol();
            using K = ast::SymbolKind;
            if (const auto* type = owner.as_if<ast::ClassType>()) return type;
            if (owner.kind != K::Subroutine && owner.kind != K::MethodPrototype &&
                owner.kind != K::StatementBlock && owner.kind != K::ConstraintBlock)
                return nullptr;
        }
        return nullptr;
    }
    /// What a class declares: the specializations have one path, so only the
    /// definition is known by it, and a static property by its storage.
    Row classMember(const ast::Symbol& symbol, vpi::N type) {
        using K = ast::SymbolKind;
        const bool routine = symbol.kind == K::Subroutine;
        const bool parameter = symbol.kind == K::Parameter || symbol.kind == K::TypeParameter;
        const bool constraint = symbol.kind == K::ConstraintBlock;
        const auto path = memberPath(symbol);
        if (definition_ != nullptr && (routine || parameter || constraint) &&
            classAround(symbol) == definition_)
            return declared(path, type, symbol.location);
        const auto row = make(type, symbol.location, kNoRow);
        const auto* variable = symbol.as_if<ast::VariableSymbol>();
        const bool fixed =
            variable != nullptr && variable->lifetime == ast::VariableLifetime::Static;
        if (fixed && definition_ == nullptr)
            if (const auto slot = l_.slots_.find(&symbol); slot != l_.slots_.end())
                rows_[row].declared = sir::reflectedName(l_.design_, slot->second);
        // 37.33, detail 9: a property of an object has no full name.
        if (routine || parameter || fixed || constraint) text(row, vpi::FullName, path);
        return row;
    }
    /// The full name of what a class declares. In the definition it goes
    /// through the class as the source names it, without parameters.
    std::string memberPath(const ast::Symbol& symbol) {
        auto path = l_.foreignPath(symbol);
        if (definition_ == nullptr) return path;
        const auto around = l_.foreignPath(*definition_);
        const auto* generic = definition_->genericClass;
        if (path.starts_with(around))
            path = (generic != nullptr ? classPath(*generic) : classPath(*definition_)) +
                   path.substr(around.size());
        return path;
    }
    /// A declaration without a name, as a clocking block may have none (14.3).
    /// Its path is that of the scope around it, unlike the one of an element of
    /// an array or of a generate block (27.6), which have a name from elsewhere.
    static bool unnamed(const ast::Symbol& symbol) {
        const auto* around = symbol.getParentScope();
        return symbol.name.empty() && around != nullptr &&
               symbol.getHierarchicalPath() == around->asSymbol().getHierarchicalPath();
    }
    /// The shape of a variable that has no storage outside a call.
    void shaped(Row row, const ast::Type& shape) {
        if (!shape.isIntegral() && !shape.isFloating()) return;
        number(row, vpi::Size, shape.getBitWidth());
        number(row, vpi::Signed, shape.isSigned());
        const bool scalar = baseType(shape).isScalar();
        number(row, vpi::Scalar, scalar);
        number(row, vpi::Vector, shape.isIntegral() && !scalar);
    }
    Row declare(const ast::Symbol& symbol, vpi::N type) {
        auto row = kNoRow;
        const bool unit = symbol.kind == ast::SymbolKind::CompilationUnit;
        if (!unit && unnamed(symbol)) {
            row = make(type, symbol.location, kNoRow);
        } else if (inUnnamedBlock(symbol)) {
            row = make(type, symbol.location, kNoRow);
            // Its storage has a name of its own (SIR_SPEC.md 3.1).
            const auto slot = l_.slots_.find(&symbol);
            const auto structure = l_.structSlots_.find(&symbol);
            const auto* value = symbol.as_if<ast::ValueSymbol>();
            rows_[row].declared = slot != l_.slots_.end()
                                      ? sir::reflectedName(l_.design_, slot->second)
                                  : structure != l_.structSlots_.end() && value != nullptr &&
                                          inLeaves(value->getType())
                                      ? l_.objectName(*value, structure->second)
                                      : l_.foreignPath(symbol);
        } else if (classAround(symbol) != nullptr)
            row = classMember(symbol, type);
        else
            row = declared(l_.foreignPath(symbol), type, symbol.location);
        rows_[row].name = unit ? "$unit" : symbol.name;
        typed(row, symbol);
        // Reflection has the shape of what has storage outside a call.
        if (const auto* value = symbol.as_if<ast::ValueSymbol>();
            value != nullptr && !inSlot(symbol)) {
            shaped(row, value->getType());
        }
        return row;
    }
    void number(Row row, vpi::N property, std::int64_t value) {
        rows_[row].numbers.push_back({property, value});
    }
    void text(Row row, vpi::N property, std::string value) {
        rows_[row].texts.push_back({property, std::move(value)});
    }
    /// An arrow of the diagrams, by its label or, without one, by 0.
    void link(Row row, vpi::N relation, Row target) {
        if (target == kNoRow) return;
        auto& links = rows_[row].links;
        const auto found = std::ranges::find(links, relation, &sir::ModelLink::relation);
        if (found != links.end())
            found->rows.push_back(target);
        else
            links.push_back({relation, {target}, 0});
    }

    // Types (37.25, 37.26, 37.30).
    static vpi::N typespecNumber(const ast::Type& declared) {
        using K = ast::SymbolKind;
        const auto& type = declared.getCanonicalType();
        switch (type.kind) {
            case K::PredefinedIntegerType:
                switch (type.as<ast::PredefinedIntegerType>().integerKind) {
                    case ast::PredefinedIntegerType::ShortInt: return vpi::ShortIntTypespec;
                    case ast::PredefinedIntegerType::Int: return vpi::IntTypespec;
                    case ast::PredefinedIntegerType::LongInt: return vpi::LongIntTypespec;
                    case ast::PredefinedIntegerType::Byte: return vpi::ByteTypespec;
                    case ast::PredefinedIntegerType::Integer: return vpi::IntegerTypespec;
                    case ast::PredefinedIntegerType::Time: return vpi::TimeTypespec;
                }
                return vpi::Undefined;
            case K::ScalarType:
                return type.as<ast::ScalarType>().scalarKind == ast::ScalarType::Bit
                           ? vpi::BitTypespec
                           : vpi::LogicTypespec;
            case K::FloatingType:
                return type.as<ast::FloatingType>().floatKind == ast::FloatingType::ShortReal
                           ? vpi::ShortRealTypespec
                           : vpi::RealTypespec;
            case K::PackedArrayType: {
                // 37.25, detail 8: bits with any number of dimensions keep
                // their own type.
                const auto* element = &type;
                while (element->isPackedArray())
                    element = &element->getArrayElementType()->getCanonicalType();
                return element->kind == K::ScalarType ? typespecNumber(*element)
                                                      : vpi::N(vpi::PackedArrayTypespec);
            }
            case K::EnumType: return vpi::EnumTypespec;
            case K::PackedStructType:
            case K::UnpackedStructType: return vpi::StructTypespec;
            case K::PackedUnionType:
            case K::UnpackedUnionType: return vpi::UnionTypespec;
            case K::FixedSizeUnpackedArrayType:
            case K::DynamicArrayType:
            case K::QueueType:
            case K::AssociativeArrayType: return vpi::ArrayTypespec;
            case K::StringType: return vpi::StringTypespec;
            case K::CHandleType: return vpi::ChandleTypespec;
            case K::ClassType: return vpi::ClassTypespec;
            case K::VirtualInterfaceType: return vpi::InterfaceTypespec;
            case K::EventType: return vpi::EventTypespec;
            case K::VoidType: return vpi::VoidTypespec;
            case K::SequenceType: return vpi::SequenceTypespec;
            case K::PropertyType: return vpi::PropertyTypespec;
            default: return vpi::Undefined;
        }
    }
    /// The scope that declares something.
    Row holder(const ast::Symbol& symbol) {
        for (const auto* scope = symbol.getParentScope(); scope != nullptr;
             scope = scope->asSymbol().getParentScope()) {
            const auto& owner = scope->asSymbol();
            using K = ast::SymbolKind;
            if (definition_ != nullptr)
                if (const auto known = defined_.find(&owner); known != defined_.end())
                    return known->second;
            // One that no full name shows is known once its statement is.
            if (const auto known = symbols_.find(&owner); known != symbols_.end())
                return known->second;
            if (const auto* type = owner.as_if<ast::ClassType>()) return typespec(*type);
            if (owner.kind == K::Subroutine || owner.kind == K::GenerateBlock ||
                (owner.kind == K::StatementBlock && !owner.name.empty()))
                return declared(owner, scopeType(owner));
            if (const auto* body = owner.as_if<ast::InstanceBodySymbol>())
                return body->parentInstance != nullptr
                           ? declared(*body->parentInstance, scopeType(*body->parentInstance))
                           : kNoRow;
            if (owner.kind == K::Package || owner.kind == K::CompilationUnit)
                return declared(owner, vpi::Package);
        }
        return kNoRow;
    }
    /// The declarations that every scope can have (37.12).
    bool declares(const ast::Symbol& member, Row scope) {
        using K = ast::SymbolKind;
        switch (member.kind) {
            case K::Parameter: parameter(member.as<ast::ParameterSymbol>(), scope); return true;
            case K::TypeParameter:
                parameter(member.as<ast::TypeParameterSymbol>(), scope);
                return true;
            case K::TypeAlias: {
                const auto type = typespec(member.as<ast::Type>());
                if (type == kNoRow) return true;
                // 37.10, detail 1, and 37.25; the second has no label.
                link(scope, vpi::Typedef, type);
                link(scope, vpi::Typespec, type);
                return true;
            }
            case K::ClassType:
            case K::GenericClassDef: link(scope, 0, classRow(member)); return true;
            case K::NetType: nettype(member.as<ast::NetType>(), scope); return true;
            case K::Property:
            case K::Sequence:
            case K::LetDecl: {
                const auto row = within(member, scope,
                                        member.kind == K::LetDecl    ? vpi::LetDecl
                                        : member.kind == K::Property ? vpi::PropertyDecl
                                                                     : vpi::SequenceDecl);
                link(scope, 0, row);
                assertionItem(member, row);
                return true;
            }
            default: return false;
        }
    }
    /// 37.23: a nettype has the type of its nets and the function that
    /// resolves them, and may be another name of a nettype (6.6.7).
    void nettype(const ast::NetType& type, Row scope) {
        const auto row = within(type, scope, vpi::NettypeDecl);
        link(row, vpi::Typespec, typespec(type.getDataType()));
        if (const auto* with = type.getResolutionFunction())
            link(row, vpi::With, declared(*with, vpi::Function));
        if (const auto* target = type.getAliasTarget())
            link(row, vpi::NetTypedefAlias, declared(*target, vpi::NettypeDecl));
    }
    /// 37.12, detail 4: what a scope uses of the packages it imports from.
    void imports(const ast::Scope& owner, Row scope) {
        std::vector<const ast::Symbol*> used;
        for (const auto& item : owner.membersOfType<ast::ExplicitImportSymbol>())
            if (const auto* syntax = item.getSyntax();
                syntax != nullptr && owner.getCompilation().isReferenced(*syntax).first)
                used.push_back(item.importedSymbol());
        if (const auto* wildcard = owner.getWildcardImportData())
            for (const auto& [name, symbol] : wildcard->importedSymbols)
                used.push_back(symbol);
        std::erase(used, nullptr);
        std::ranges::sort(used, {}, &ast::Symbol::name);
        used.erase(std::ranges::unique(used).begin(), used.end());
        for (const auto* symbol : used) {
            using K = ast::SymbolKind;
            Row item = kNoRow;
            if (symbol->kind == K::Subroutine)
                item = declared(*symbol, scopeType(*symbol));
            else if (symbol->kind == K::LetDecl || symbol->kind == K::Sequence)
                item = declared(*symbol,
                                symbol->kind == K::LetDecl ? vpi::LetDecl : vpi::SequenceDecl);
            else if (symbol->kind == K::TypeParameter)
                item = declared(*symbol, vpi::TypeParameter);
            else if (symbol->isType())
                item = typespec(symbol->as<ast::Type>());
            else if (symbol->isValue())
                item = declared(*symbol, typeOfValue(*symbol));
            link(scope, vpi::Import, item);
        }
    }
    /// One dimension; without a range, an empty one (37.22).
    Row dimension(const ast::Type& type) {
        const auto row = make(vpi::Range, type.location, kNoRow);
        const bool fixed = type.hasFixedRange();
        const auto range = type.getFixedRange();
        number(row, vpi::Size, fixed ? range.fullWidth() : 0);
        if (fixed) {
            link(row, vpi::LeftRange, integer(range.left, type.location, kNoRow));
            link(row, vpi::RightRange, integer(range.right, type.location, kNoRow));
        }
        return row;
    }
    /// 37.25: the type of a constant of an enumeration is the one that lists
    /// it, with the name of the typedef that declares the enumeration. The row
    /// of the constant is known by now, as its type leads back to it.
    void enumerated(Row row, const ast::EnumValueSymbol& constant) {
        const ast::Type* type = &constant.getType();
        const auto* syntax = type->getSyntax();
        const auto* named = syntax != nullptr && syntax->parent != nullptr
                                ? syntax->parent->as_if<slang::syntax::TypedefDeclarationSyntax>()
                                : nullptr;
        if (const auto* scope = named != nullptr ? type->getParentScope() : nullptr)
            if (const auto* symbol = scope->find(named->name.valueText());
                symbol != nullptr && symbol->isType() &&
                &symbol->as<ast::Type>().getCanonicalType() == type)
                type = &symbol->as<ast::Type>();
        const auto list = typespec(*type);
        link(row, vpi::Typespec, list);
        link(row, 0, list);
    }
    /// The type parameter that a type names, by the alias that slang gives it.
    static const ast::TypeParameterSymbol* namedParameter(const ast::Type& type) {
        const auto* scope = type.isAlias() ? type.getParentScope() : nullptr;
        const auto* symbol = scope != nullptr ? scope->find(type.name) : nullptr;
        const auto* parameter =
            symbol != nullptr ? symbol->as_if<ast::TypeParameterSymbol>() : nullptr;
        return parameter != nullptr && &parameter->getTypeAlias() == &type ? parameter : nullptr;
    }
    /// 37.25, detail 11: in the definition of a class its type parameters have
    /// no types yet.
    bool unresolved(const ast::TypeParameterSymbol& parameter) const {
        return definition_ != nullptr && classAround(parameter) == definition_;
    }
    /// Whether a type is another name of one of them, which gives it the vpiType
    /// of what it names (37.25, detail 6).
    bool renamed(const ast::Type& type) const {
        const auto* parameter = namedParameter(type);
        if (parameter != nullptr && unresolved(*parameter)) return true;
        const auto* named = type.as_if<ast::TypeAliasType>();
        return named != nullptr && renamed(named->targetType.getType());
    }
    /// Whether one of them is in what a type is made of.
    bool unresolved(const ast::Type& type) const {
        if (definition_ == nullptr) return false;
        if (const auto* parameter = namedParameter(type))
            return unresolved(*parameter) || unresolved(parameter->targetType.getType());
        if (const auto* named = type.as_if<ast::TypeAliasType>())
            return unresolved(named->targetType.getType());
        if (const auto* keyed = type.as_if<ast::AssociativeArrayType>();
            keyed != nullptr && keyed->indexType != nullptr && unresolved(*keyed->indexType))
            return true;
        if (type.isArray()) return unresolved(*type.getArrayElementType());
        return (type.isStruct() || type.isUnion()) &&
               std::ranges::any_of(type.as<ast::Scope>().membersOfType<ast::FieldSymbol>(),
                                   [&](const auto& field) { return unresolved(field.getType()); });
    }
    /// The typespec of a type: one for each typedef, enumeration, structure
    /// and union, and one for all other types that are the same. One that a
    /// type parameter leaves open has another in the definition of the class.
    Row typespec(const ast::Type& type) {
        if (const auto* parameter = namedParameter(type))
            return unresolved(*parameter) ? declared(*parameter, vpi::TypeParameter)
                                          : typespec(parameter->targetType.getType());
        auto& types = unresolved(type) ? openTypes_ : types_;
        if (const auto known = types.find(&type); known != types.end()) return known->second;
        const auto kind = renamed(type) ? vpi::N(vpi::TypeParameter) : typespecNumber(type);
        if (kind == vpi::Undefined) return kNoRow;
        using K = ast::SymbolKind;
        const auto& shape = type.getCanonicalType();
        const bool array = shape.isPackedArray() || shape.isUnpackedArray();
        const auto element = array ? typespec(*shape.getArrayElementType()) : kNoRow;
        const auto* keyed = shape.as_if<ast::AssociativeArrayType>();
        const auto index =
            keyed != nullptr && keyed->indexType != nullptr ? typespec(*keyed->indexType) : kNoRow;
        const auto range = shape.getFixedRange();
        const std::tuple key{element, index, shape.kind, range.left, range.right};
        if (array && !type.isAlias())
            if (const auto same = arrays_.find(key); same != arrays_.end())
                return types[&type] = same->second;
        const auto row = make(kind, type.location, kNoRow);
        types.emplace(&type, row);
        if (array && !type.isAlias()) arrays_.emplace(key, row);
        rows_[row].scope = type.isAlias() || type.isEnum() || shape.isStruct() || shape.isUnion()
                               ? holder(type)
                               : kNoRow;
        if (shape.isIntegral()) number(row, vpi::Signed, shape.isSigned());
        // Details 1 and 6: the name of a typedef, and what it is another name
        // of. What a typedef itself describes has no name of its own.
        if (type.isAlias()) {
            rows_[row].name = type.name;
            const auto& target = type.as<ast::TypeAliasType>().targetType.getType();
            if (target.isAlias() ||
                (!array && !type.isEnum() && !shape.isStruct() && !shape.isUnion()))
                link(row, vpi::TypedefAlias, typespec(target));
        }
        if (const auto* target = shape.as_if<ast::ClassType>()) {
            classTypespec(row, *target);
            if (type.isAlias()) {
                const auto& named = type.as<ast::TypeAliasType>();
                assignedIn(row, named.targetType.getTypeSyntax(), *type.getParentScope(), *target);
            } else {
                rows_[row].name = specializedName(*target);
                symbols_[target] = row;
                specializations_.emplace_back(target, row);
                // One with parameters gives them in the order of the names.
                if (target->genericClass == nullptr)
                    if (const auto definition = classRow(*target); definition != kNoRow)
                        link(definition, vpi::ClassTypespec, row);
            }
        }
        if (array) {
            // Details 8 to 10.
            const bool packed = shape.isPackedArray();
            const auto level = [&](const ast::Type& at) {
                return packed ? at.isPackedArray() : at.isUnpackedArray();
            };
            for (const auto* at = &shape; level(*at);
                 at = &at->getArrayElementType()->getCanonicalType()) {
                const auto bounds = dimension(*at);
                link(row, 0, bounds);
                if (at != &shape) continue;
                for (const auto side : {vpi::LeftRange, vpi::RightRange})
                    if (const auto& links = rows_[bounds].links; !links.empty())
                        link(row, side, links[side == vpi::LeftRange ? 0 : 1].rows.front());
            }
            link(row, vpi::ElemTypespec, element);
            link(row, vpi::IndexTypespec, index);
            if (!packed)
                number(row, vpi::ArrayType,
                       shape.kind == K::DynamicArrayType ? vpi::DynamicArray
                       : shape.kind == K::QueueType      ? vpi::QueueArray
                       : keyed != nullptr                ? vpi::AssocArray
                                                         : vpi::StaticArray);
        }
        if (kind == vpi::BitTypespec || kind == vpi::LogicTypespec ||
            kind == vpi::PackedArrayTypespec)
            number(row, vpi::Vector, array);
        if (const auto* list = shape.as_if<ast::EnumType>()) {
            link(row, vpi::BaseTypespec, typespec(list->baseType));
            for (const auto& value : list->values())
                link(row, 0, declared(value, vpi::EnumConst));
        }
        if (shape.isStruct() || shape.isUnion()) {
            const auto* packed = shape.as_if<ast::PackedUnionType>();
            number(row, vpi::Packed, shape.isIntegral());
            number(row, vpi::Tagged, shape.isTaggedUnion());
            number(row, vpi::Soft, packed != nullptr && packed->isSoft);
            for (const auto& field : shape.as<ast::Scope>().membersOfType<ast::FieldSymbol>()) {
                const auto member = make(vpi::TypespecMember, field.location, rows_[row].scope);
                rows_[member].name = field.name;
                number(member, vpi::RandType,
                       field.randMode == ast::RandMode::Rand    ? vpi::Rand
                       : field.randMode == ast::RandMode::RandC ? vpi::RandC
                                                                : vpi::NotRand);
                link(member, vpi::Typespec, typespec(field.getType()));
                if (shape.isIntegral()) {
                    // Where a variable of the type has the member, from the LSB.
                    number(member, vpi::Offset, static_cast<std::int64_t>(field.bitOffset));
                    number(member, vpi::Size, field.getType().getBitWidth());
                    number(member, vpi::Signed, field.getType().isSigned());
                } else if (const auto width = overlaidBits(field.getType());
                           width != 0 && width <= INT32_MAX) {
                    // The same in a union that is not packed (SIR_SPEC.md 4.5).
                    const auto* element = &field.getType();
                    while (element->isUnpackedArray())
                        element = element->getArrayElementType();
                    number(member, vpi::Offset,
                           static_cast<std::int64_t>(overlaidStart(field, shape)));
                    number(member, vpi::Size, static_cast<std::int64_t>(width));
                    number(member, vpi::Signed, element->isSigned());
                }
                if (const auto* value = field.getInitializer())
                    link(member, vpi::Expr, expression(*value, rows_[row].scope));
                link(row, 0, member);
            }
        }
        if (const auto* view = shape.as_if<ast::VirtualInterfaceType>()) {
            number(row, vpi::IsModPort, view->modport != nullptr);
            text(row, vpi::DefName,
                 std::string(view->modport != nullptr ? view->modport->name
                                                      : view->iface.getDefinition().name));
            // 37.30, details 2 and 3.
            auto whole = row;
            if (view->modport != nullptr) {
                whole = make(vpi::InterfaceTypespec, type.location, kNoRow);
                rows_[whole].scope = rows_[row].scope;
                number(whole, vpi::IsModPort, 0);
                text(whole, vpi::DefName, std::string(view->iface.getDefinition().name));
                link(row, vpi::Parent, whole);
            }
            for (const auto* parameter : view->iface.body.getParameters()) {
                const auto* value = parameter->symbol.as_if<ast::ParameterSymbol>();
                const auto* assigned = parameter->symbol.as_if<ast::TypeParameterSymbol>();
                if (value != nullptr ? !value->isOverridden()
                                     : assigned == nullptr || !assigned->isOverridden())
                    continue;
                for (const auto given : {row, whole}) {
                    const auto assign = make(vpi::ParamAssign, type.location, given);
                    attributes(assign, parameter->symbol, true);
                    link(given, 0, assign);
                    link(assign, vpi::InterfaceTypespec, given);
                    if (value != nullptr) {
                        link(assign, vpi::Lhs, declared(*value, vpi::Parameter));
                        if (const auto* e = value->getInitializer(); e != nullptr && !e->bad())
                            link(assign, vpi::Rhs, expression(*e, rows_[row].scope));
                    } else {
                        link(assign, vpi::Lhs, declared(*assigned, vpi::TypeParameter));
                        link(assign, vpi::Rhs, typespec(assigned->targetType.getType()));
                    }
                    if (row == whole) break;
                }
            }
        }
        return row;
    }
    /// 37.24, detail 1: an interconnect net has the type of what it is
    /// connected to. An array has none, and its row says those of its
    /// elements, in order: of the ones that are connected, or, with packed
    /// dimensions, the one type that they all have.
    void connectedTypes(Row row, const Lowerer::InterconnectNet& net) {
        const bool array = net.packed != nullptr || net.symbol->getType().isUnpackedArray();
        if (net.packed != nullptr) {
            const auto& scope = *net.symbol->getParentScope();
            link(row, vpi::ElemTypespec, typespec(scope.getCompilation().getLogicType()));
            return;
        }
        for (const auto* type : net.types)
            if (type != nullptr)
                link(row, array ? vpi::ElemTypespec : vpi::Typespec, typespec(*type));
    }
    /// What the declaration of an object says of its type and its value.
    void typed(Row row, const ast::Symbol& symbol) {
        const auto* value = symbol.as_if<ast::ValueSymbol>();
        if (value == nullptr || symbol.kind == ast::SymbolKind::Genvar) return;
        if (const auto net = l_.interconnects_.find(&symbol); net != l_.interconnects_.end())
            return connectedTypes(row, net->second);
        if (symbol.kind != ast::SymbolKind::EnumValue)
            link(row, vpi::Typespec, declaredType(*value));
        if (const auto* constant = symbol.as_if<ast::EnumValueSymbol>()) {
            const auto& shape = value->getType();
            rows_[row].value = l_.constantFrom(constant->getValue(),
                                               l_.typeOf(shape, symbol.location), symbol.location)
                                   .op.asConst();
            number(row, vpi::Size, shape.getBitWidth());
        }
        if (const auto* view =
                value->getType().getCanonicalType().as_if<ast::VirtualInterfaceType>())
            number(row, vpi::IsModPort, view->modport != nullptr);
    }

    // Expressions (37.58, 37.59).
    static vpi::N typeOfValue(const ast::Symbol& symbol) {
        using K = ast::SymbolKind;
        switch (symbol.kind) {
            case K::Net: return vpi::Net;
            case K::Parameter: return vpi::Parameter;
            case K::Specparam: return vpi::SpecParam;
            case K::EnumValue: return vpi::EnumConst;
            case K::Genvar: return vpi::GenVar;
            default: break;
        }
        const auto* value = symbol.as_if<ast::ValueSymbol>();
        return value != nullptr ? typeOfVariable(value->getType()) : vpi::N(vpi::Reg);
    }
    // 37.17: the class of a variable follows its data type.
    static vpi::N typeOfVariable(const ast::Type& declared) {
        using K = ast::SymbolKind;
        const auto& type = declared.getCanonicalType();
        switch (type.kind) {
            case K::PredefinedIntegerType:
                switch (type.as<ast::PredefinedIntegerType>().integerKind) {
                    case ast::PredefinedIntegerType::ShortInt: return vpi::ShortIntVar;
                    case ast::PredefinedIntegerType::Int: return vpi::IntVar;
                    case ast::PredefinedIntegerType::LongInt: return vpi::LongIntVar;
                    case ast::PredefinedIntegerType::Byte: return vpi::ByteVar;
                    case ast::PredefinedIntegerType::Integer: return vpi::IntegerVar;
                    case ast::PredefinedIntegerType::Time: return vpi::TimeVar;
                }
                return vpi::IntVar;
            case K::ScalarType:
                return type.as<ast::ScalarType>().scalarKind == ast::ScalarType::Bit ? vpi::BitVar
                                                                                     : vpi::Reg;
            case K::FloatingType:
                return type.as<ast::FloatingType>().floatKind == ast::FloatingType::ShortReal
                           ? vpi::ShortRealVar
                           : vpi::RealVar;
            case K::PackedArrayType: {
                const auto& element =
                    type.as<ast::PackedArrayType>().elementType.getCanonicalType();
                return element.kind == K::ScalarType ? typeOfVariable(element)
                                                     : vpi::N(vpi::PackedArrayVar);
            }
            case K::EnumType: return vpi::EnumVar;
            case K::PackedStructType:
            case K::UnpackedStructType: return vpi::StructVar;
            case K::PackedUnionType:
            case K::UnpackedUnionType: return vpi::UnionVar;
            case K::FixedSizeUnpackedArrayType: {
                const ast::Type* element = &type;
                while (element->isUnpackedArray())
                    element = &element->getArrayElementType()->getCanonicalType();
                return element->isEvent() ? vpi::NamedEventArray : vpi::RegArray;
            }
            case K::DynamicArrayType:
            case K::QueueType:
            case K::AssociativeArrayType: return vpi::RegArray;
            case K::StringType: return vpi::StringVar;
            case K::CHandleType: return vpi::ChandleVar;
            case K::ClassType: return vpi::ClassVar;
            case K::VirtualInterfaceType: return vpi::VirtualInterfaceVar;
            case K::EventType: return vpi::NamedEvent;
            default: return vpi::Reg;
        }
    }
    static const ast::Symbol* symbolOf(const ast::Expression& e) {
        if (const auto* value = e.as_if<ast::ValueExpressionBase>()) return &value->symbol;
        if (e.kind == ast::ExpressionKind::ArbitrarySymbol)
            return e.as<ast::ArbitrarySymbolExpression>().symbol.get();
        return nullptr;
    }
    /// The name of what a select chooses from, which slang gives no syntax: the
    /// scopes that led to it and its own.
    static std::string nameWritten(const ast::Expression& e) {
        const auto& symbol = *symbolOf(e);
        std::string out;
        const auto add = [&](std::string_view name) {
            if (!out.empty()) out += '.';
            out += name;
        };
        const auto take = [&](const ast::HierarchicalReference& way, const ast::Symbol* last) {
            for (const auto& step : way.path) {
                if (step.symbol.get() == last) break;
                if (const auto* index = std::get_if<std::int32_t>(&step.selector))
                    out += "[" + std::to_string(*index) + "]";
                else if (const auto* name = std::get_if<std::string_view>(&step.selector))
                    add(*name);
            }
        };
        // The symbol of a name that begins with a port is what the port joins.
        if (const auto* joined = e.as_if<ast::ArbitrarySymbolExpression>();
            joined != nullptr && joined->hierRef.isViaIfacePort()) {
            take(joined->hierRef, nullptr);
            return out;
        }
        if (const auto* value = e.as_if<ast::HierarchicalValueExpression>())
            take(value->ref, &symbol);
        if (symbol.kind == ast::SymbolKind::ClockVar) add(symbol.getParentScope()->asSymbol().name);
        add(symbol.name);
        return out;
    }
    std::string decompile(const ast::Expression& given, int least = 0) {
        const auto& e = written(given);
        using E = ast::ExpressionKind;
        const auto wrap = [&](const std::string& body, int binding) {
            return binding < least ? "(" + body + ")" : body;
        };
        const auto list = [&](std::span<const ast::Expression* const> items) {
            std::string out;
            for (const auto* item : items) {
                if (!out.empty()) out += ", ";
                out += decompile(actual(item));
            }
            return out;
        };
        switch (e.kind) {
            case E::BinaryOp: {
                const auto& op = e.as<ast::BinaryExpression>();
                const auto form = formOf(op.op);
                const bool right = form.binding == kImplication;
                return wrap(decompile(op.left(), form.binding + (right ? 1 : 0)) + " " +
                                std::string(form.text) + " " +
                                decompile(op.right(), form.binding + (right ? 0 : 1)),
                            form.binding);
            }
            case E::UnaryOp: {
                const auto& op = e.as<ast::UnaryExpression>();
                const auto form = formOf(op.op);
                const auto operand = decompile(op.operand(), kPrimary);
                const bool after = op.op == ast::UnaryOperator::Postincrement ||
                                   op.op == ast::UnaryOperator::Postdecrement;
                return wrap(after ? operand + std::string(form.text)
                                  : std::string(form.text) + operand,
                            form.binding);
            }
            case E::ConditionalOp: {
                const auto& op = e.as<ast::ConditionalExpression>();
                std::string condition;
                for (const auto& part : op.conditions) {
                    if (!condition.empty()) condition += " &&& ";
                    condition += decompile(*part.expr, kCondition + 1);
                }
                return wrap(condition + " ? " + decompile(op.left(), kCondition + 1) + " : " +
                                decompile(op.right(), kCondition),
                            kCondition);
            }
            case E::Concatenation:
                return "{" + list(e.as<ast::ConcatenationExpression>().operands()) + "}";
            case E::Replication: {
                const auto& op = e.as<ast::ReplicationExpression>();
                return "{" + decompile(op.count()) + decompile(op.concat()) + "}";
            }
            case E::ElementSelect: {
                const auto& select = e.as<ast::ElementSelectExpression>();
                return decompile(chosenFrom(e, select.value()), kPrimary) + "[" +
                       decompile(select.selector()) + "]";
            }
            case E::RangeSelect: {
                const auto& select = e.as<ast::RangeSelectExpression>();
                const auto kind = select.getSelectionKind();
                return decompile(chosenFrom(e, select.value()), kPrimary) + "[" +
                       decompile(select.left()) +
                       (kind == ast::RangeSelectionKind::Simple      ? ":"
                        : kind == ast::RangeSelectionKind::IndexedUp ? "+:"
                                                                     : "-:") +
                       decompile(select.right()) + "]";
            }
            case E::MemberAccess: {
                const auto& access = e.as<ast::MemberAccessExpression>();
                std::string name(access.member.name);
                // In h.randomize(x), slang finds x in a variable of its own.
                const auto* object = access.value().as_if<ast::NamedValueExpression>();
                const auto* variable =
                    object != nullptr ? object->symbol.as_if<ast::VariableSymbol>() : nullptr;
                if (variable != nullptr &&
                    variable->flags.has(ast::VariableFlags::CompilerGenerated))
                    return name;
                return decompile(access.value(), kPrimary) + "." + name;
            }
            case E::Call: {
                const auto& call = e.as<ast::CallExpression>();
                const auto [object, given] = appliedTo(call);
                std::string out = callName(call);
                if (object != nullptr)
                    out = decompile(*object, kPrimary) + "." + out;
                else if (out == "randomize" && !given.empty() &&
                         given.front()->kind == ast::ExpressionKind::Assignment)
                    out = "std::" + out;  // 18.12: its arguments are outputs.
                // 15.5.3, 16.13.6: these have no argument list.
                const bool bare =
                    object != nullptr && (out.ends_with(".triggered") || out.ends_with(".matched"));
                if (!bare) out += "(" + list(given) + ")";
                if (const auto* with = withOf(call)) out += " with (" + decompile(*with) + ")";
                return out;
            }
            case E::Assignment: {
                const auto& assign = e.as<ast::AssignmentExpression>();
                const auto form = assign.op ? std::string(formOf(*assign.op).text) : std::string{};
                return decompile(assign.left()) + " " + form +
                       (assign.isNonBlocking() ? "<=" : "=") + " " +
                       decompile(assignedValue(assign));
            }
            case E::Inside: {
                const auto& op = e.as<ast::InsideExpression>();
                return wrap(decompile(op.left(), kRelation) + " inside {" + list(op.rangeList()) +
                                "}",
                            kRelation);
            }
            case E::ValueRange: {
                const auto& range = e.as<ast::ValueRangeExpression>();
                const auto kind = range.rangeKind;
                return "[" + decompile(range.left()) +
                       (kind == ast::ValueRangeKind::AbsoluteTolerance   ? "+/-"
                        : kind == ast::ValueRangeKind::RelativeTolerance ? "+%-"
                                                                         : ":") +
                       decompile(range.right()) + "]";
            }
            case E::MinTypMax: {
                const auto& op = e.as<ast::MinTypMaxExpression>();
                return "(" + decompile(op.min()) + ":" + decompile(op.typ()) + ":" +
                       decompile(op.max()) + ")";
            }
            case E::EmptyArgument: return {};
            case E::Invalid:
                // One with a formal argument of a declaration.
                if (const auto* inner = e.as<ast::InvalidExpression>().child)
                    return decompile(*inner, least);
                break;
            default: break;
        }
        if (e.syntax != nullptr) return spelled(*e.syntax);
        if (symbolOf(e) != nullptr) return nameWritten(e);
        const auto value = l_.constInt(e);
        return value ? std::to_string(*value) : std::string{};
    }
    std::string decompile(const ast::TimingControl& timing) {
        using T = ast::TimingControlKind;
        std::string out;
        if (const auto* bad = timing.as_if<ast::InvalidTimingControl>())
            return bad->child != nullptr ? decompile(*bad->child) : out;
        if (const auto* list = timing.as_if<ast::EventListControl>()) {
            for (const auto* event : list->events)
                out += (out.empty() ? "" : " or ") + decompile(*event);
        } else if (timing.kind == T::SignalEvent) {
            const auto& event = timing.as<ast::SignalEventControl>();
            out = event.edge == ast::EdgeKind::NegEdge     ? "negedge "
                  : event.edge == ast::EdgeKind::PosEdge   ? "posedge "
                  : event.edge == ast::EdgeKind::BothEdges ? "edge "
                                                           : "";
            out += decompile(event.expr);
            if (event.iffCondition != nullptr) out += " iff " + decompile(*event.iffCondition);
        }
        return out;
    }
    static std::string callName(const ast::CallExpression& call) {
        std::string out(call.getSubroutineName());
        // The front end renames calls that a library overrides (foreign.cpp).
        if (out.starts_with('@')) out.front() = '$';
        return out;
    }
    /// The object that a method is applied to, and the arguments. slang keeps
    /// the object of a built-in method as its first argument.
    static std::pair<const ast::Expression*, std::span<const ast::Expression* const>>
    appliedTo(const ast::CallExpression& call) {
        auto given = call.arguments();
        if (call.thisClass() != nullptr || !call.isSystemCall() || given.empty() ||
            callName(call).starts_with('$'))
            return {call.thisClass(), given};
        // std::randomize has no object, and slang names none for that of `this`.
        const auto* random = std::get_if<ast::CallExpression::RandomizeCallInfo>(
            &std::get<1>(call.subroutine).extraInfo);
        if (callName(call) == "randomize" && (random == nullptr || random->thisVar == nullptr))
            return {nullptr, given};
        return {given.front(), given.subspan(1)};
    }
    /// The expression after `with` of an array method (7.12).
    static const ast::Expression* withOf(const ast::CallExpression& call) {
        return call.isSystemCall() ? std::get<1>(call.subroutine).getIteratorInfo().first : nullptr;
    }
    /// The right side as written: slang spells `a += b` as `a = a + b`.
    static const ast::Expression& assignedValue(const ast::AssignmentExpression& assign) {
        const auto* right = &assign.right();
        while (right->kind == ast::ExpressionKind::Conversion &&
               right->as<ast::ConversionExpression>().isImplicit())
            right = &right->as<ast::ConversionExpression>().operand();
        if (assign.op && right->kind == ast::ExpressionKind::BinaryOp)
            return right->as<ast::BinaryExpression>().right();
        return assign.right();
    }
    Row operation(vpi::N op, const ast::Expression* e, slang::SourceLocation at, Row scope,
                  std::span<const ast::Expression* const> operands) {
        const auto row = make(vpi::Operation, at, scope);
        number(row, vpi::OpType, op);
        if (e != nullptr) {
            if (e->type->isIntegral() || e->type->isFloating())
                number(row, vpi::Size, e->type->getBitWidth());
            text(row, vpi::Decompile, decompile(*e));
        }
        for (const auto* operand : operands)
            if (operand != nullptr) link(row, vpi::Operand, expression(*operand, scope));
        return row;
    }
    Row constant(vpi::N kind, sir::ConstId value, std::string spelling, slang::SourceLocation at,
                 Row scope) {
        const auto row = make(vpi::Constant, at, scope);
        number(row, vpi::ConstType, kind);
        text(row, vpi::Decompile, std::move(spelling));
        rows_[row].value = value;
        return row;
    }
    Row integer(std::int64_t value, slang::SourceLocation at, Row scope) {
        const auto row = constant(
            vpi::DecConst, l_.constant(sir::s2(32), static_cast<std::uint64_t>(value)).op.asConst(),
            std::to_string(value), at, scope);
        number(row, vpi::Size, 32);
        return row;
    }
    /// 37.16, 37.17, 37.19, 37.58 and 37.59: whether a select, and all it
    /// selects from, stays the same object during the run.
    bool constantSelect(const ast::Expression& given) {
        const auto& e = written(given);
        using E = ast::ExpressionKind;
        const auto fixed = [&](const ast::Expression& base) {
            return !base.type->isDynamicallySizedArray() && constantSelect(base);
        };
        switch (e.kind) {
            case E::NamedValue:
            case E::HierarchicalValue: {
                const auto* variable = symbolOf(e)->as_if<ast::VariableSymbol>();
                return variable == nullptr || variable->lifetime == ast::VariableLifetime::Static;
            }
            case E::ElementSelect: {
                const auto& select = e.as<ast::ElementSelectExpression>();
                return l_.constInt(select.selector()).has_value() && fixed(select.value());
            }
            case E::RangeSelect: {
                const auto& select = e.as<ast::RangeSelectExpression>();
                return l_.constInt(select.left()).has_value() &&
                       l_.constInt(select.right()).has_value() && fixed(select.value());
            }
            case E::MemberAccess:
                return !e.as<ast::MemberAccessExpression>().value().type->isClass() &&
                       fixed(e.as<ast::MemberAccessExpression>().value());
            default: return false;
        }
    }
    void selected(Row row, const ast::Expression& e) {
        number(row, vpi::ConstantSelect, constantSelect(e));
        if (e.type->isIntegral() || e.type->isFloating())
            number(row, vpi::Size, e.type->getBitWidth());
        // The source has no text for what a part of a ref port stands for.
        if (namedPort(e) == nullptr) text(row, vpi::Decompile, decompile(e));
        link(row, vpi::Typespec, typespec(*e.type));
    }
    /// An operation that converts or makes a value of a type (37.59, detail 5).
    Row converting(vpi::N op, const ast::Expression& e, slang::SourceLocation at, Row scope,
                   std::span<const ast::Expression* const> operands) {
        const auto row = operation(op, &e, at, scope, operands);
        link(row, vpi::Typespec, typespec(*e.type));
        return row;
    }
    /// An element of an array is a var select, with one index for each
    /// dimension and the array as its parent (37.19); a bit of a vector is a
    /// bit-select (37.58). An element of an array of nets is a net.
    Row linkedTo(Row row, vpi::N relation) const {
        const auto& links = rows_[row].links;
        const auto found = std::ranges::find(links, relation, &sir::ModelLink::relation);
        return found == links.end() ? kNoRow : found->rows.front();
    }
    /// 37.61: a part has the prefix of the whole.
    void inheritPrefix(Row row, Row whole) { link(row, vpi::Prefix, linkedTo(whole, vpi::Prefix)); }
    /// An index, in which `$` is the last one of a queue (7.10.1).
    Row indexOf(const ast::Expression& index, const ast::Expression& of, Row scope) {
        const auto* outer = std::exchange(queue_, isDynamicContainer(*of.type) ? &of : nullptr);
        const auto row = expression(index, scope);
        queue_ = outer;
        return row;
    }
    Row element(const ast::Expression& e, Row scope) {
        const auto& select = e.as<ast::ElementSelectExpression>();
        const auto at = e.sourceRange.start();
        const auto* base = &chosenFrom(e, select.value());
        std::vector<std::pair<const ast::Expression*, const ast::Expression*>> indices{
            {&select.selector(), base}};  // With what each is an index of.
        const bool word = base->type->isUnpackedArray();
        while (word && base->kind == ast::ExpressionKind::ElementSelect) {
            const auto& outer = base->as<ast::ElementSelectExpression>();
            if (!written(outer.value()).type->isUnpackedArray()) break;
            base = &written(outer.value());
            indices.emplace_back(&outer.selector(), base);
        }
        const auto parent = expression(*base, scope);
        if (parent == kNoRow) return kNoRow;
        std::string name = rows_[parent].name;
        bool constant = true;
        for (auto index = indices.rbegin(); index != indices.rend(); ++index) {
            const auto value = l_.constInt(*index->first);
            constant = constant && value;
            name += '[' + (value ? std::to_string(*value) : decompile(*index->first)) + ']';
        }
        if (word && constant && rows_[parent].type == vpi::Net) {
            const auto row = declared(
                rows_[parent].declared + name.substr(rows_[parent].name.size()), vpi::Net, at);
            if (rows_[row].links.empty()) link(row, vpi::Parent, parent);
            rows_[row].name = name;
            return row;
        }
        // 37.15, detail 4: what a ref port stands for is the element or the bit.
        if (through_ && constant && !rows_[parent].declared.empty()) {
            const auto row = declared(
                rows_[parent].declared + name.substr(rows_[parent].name.size()),
                word ? typeOfVariable(e.type->getCanonicalType()) : vpi::N(vpi::RegBit), at);
            if (rows_[row].links.empty()) link(row, vpi::Parent, parent);
            rows_[row].name = name;
            return row;
        }
        const auto row = make(!word                            ? vpi::BitSelect
                              : rows_[parent].type == vpi::Net ? vpi::Net
                                                               : vpi::VarSelect,
                              at, scope);
        link(row, vpi::Parent, parent);
        inheritPrefix(row, parent);
        for (const auto& [index, of] : indices)
            link(row, vpi::IndexR, indexOf(*index, *of, scope));
        rows_[row].name = std::move(name);
        selected(row, e);
        return row;
    }
    Row expression(const ast::Expression& given, Row scope) {
        const auto& e = written(given);
        if (const auto* let = expandedLet(e)) return letExpression(*let, e, scope);
        const auto row =
            plain(e, scope, e.kind == ast::ExpressionKind::Streaming ? &assigned(given) : &e);
        if (row != kNoRow) attributes(row, compilation_->getAttributes(e));
        return row;
    }
    /// A stream with the conversion around it: it has a value only in the type
    /// that it is assigned to (11.4.14).
    static const ast::Expression& assigned(const ast::Expression& given) {
        const auto* at = &given;
        while (const auto* conversion = at->as_if<ast::ConversionExpression>()) {
            if (conversion->operand().kind == ast::ExpressionKind::Streaming) break;
            at = &conversion->operand();
        }
        return *at;
    }
    /// The let that slang put this expression in place of (11.12).
    const ast::LetDeclSymbol* expandedLet(const ast::Expression& e) const {
        namespace S = slang::syntax;
        using K = S::SyntaxKind;
        const auto* syntax = e.syntax;
        if (syntax == nullptr || place_ == nullptr) return nullptr;
        const auto named = [&](const ast::Symbol* found) {
            return found != nullptr ? found->as_if<ast::LetDeclSymbol>() : nullptr;
        };
        if (const auto* from = syntax->parent != nullptr
                                   ? syntax->parent->as_if<S::LetDeclarationSyntax>()
                                   : nullptr) {
            // One with arguments keeps the syntax of the declaration.
            const auto name = from->identifier.valueText();
            const auto* let = named(ast::Lookup::unqualified(*place_, name));
            if (let != nullptr && let->exprSyntax == syntax) return let;
            const auto* owner = from->parent != nullptr
                                    ? from->parent->as_if<S::ModuleDeclarationSyntax>()
                                    : nullptr;
            const auto* package =
                owner != nullptr
                    ? place_->getCompilation().getPackage(owner->header->name.valueText())
                    : nullptr;
            let = package != nullptr ? named(package->find(name)) : nullptr;
            return let != nullptr && let->exprSyntax == syntax ? let : nullptr;
        }
        const auto* scoped = syntax->as_if<S::ScopedNameSyntax>();
        const auto* name =
            (scoped != nullptr && scoped->separator.kind == slang::parsing::TokenKind::DoubleColon
                 ? static_cast<const S::SyntaxNode*>(scoped->right)
                 : syntax)
                ->as_if<S::IdentifierNameSyntax>();
        using E = ast::ExpressionKind;
        if (name == nullptr || syntax->kind == K::EmptyIdentifierName || e.kind == E::Call ||
            e.kind == E::AssertionInstance || e.kind == E::Invalid)
            return nullptr;
        if (const auto* symbol = symbolOf(e);
            symbol != nullptr && symbol->name == name->identifier.valueText())
            return nullptr;
        ast::LookupResult result;
        ast::Lookup::name(syntax->as<S::NameSyntax>(),
                          ast::ASTContext(*place_, ast::LookupLocation::max),
                          ast::LookupFlags::None, result);
        return named(result.found);
    }
    /// 37.57. What a formal argument stands for is where the declaration
    /// names it. One that the declaration does not name leaves no trace, and
    /// there are no arguments then.
    Row letExpression(const ast::LetDeclSymbol& let, const ast::Expression& e, Row scope) {
        const auto row = make(vpi::LetExpr, e.sourceRange.start(), scope);
        link(row, 0, declared(let, vpi::LetDecl));
        const auto* place = std::exchange(place_, &static_cast<const ast::Scope&>(let));
        rows_[row].reads = plain(e, scope);
        place_ = place;
        if (e.type->isIntegral() || e.type->isFloating())
            number(row, vpi::Size, e.type->getBitWidth());
        std::map<std::string_view, const ast::Expression*> actuals;
        auto visitor = ast::makeVisitor([&](auto& v, const auto& node) {
            if constexpr (std::is_base_of_v<ast::Expression, std::decay_t<decltype(node)>>) {
                const auto* name =
                    node.syntax != nullptr
                        ? node.syntax->template as_if<slang::syntax::IdentifierNameSyntax>()
                        : nullptr;
                const slang::syntax::SyntaxNode* above = name;
                while (above != nullptr && above != let.exprSyntax)
                    above = above->parent;
                if (above != nullptr)
                    for (const auto* port : let.ports)
                        if (port->name == name->identifier.valueText())
                            actuals.try_emplace(port->name, &node);
            }
            v.visitDefault(node);
        });
        e.visit(visitor);
        if (actuals.size() != let.ports.size()) return row;
        for (const auto* port : let.ports) {
            const auto& actual = written(*actuals.at(port->name));
            if (port == let.ports.front()) rows_[row].location = l_.loc(actual.sourceRange.start());
            link(row, vpi::Argument, plain(actual, scope));
        }
        return row;
    }
    /// Whether an object of this type is an expression that computes its value
    /// (37.42, 37.59), and names no storage that has it.
    static bool computes(std::int32_t type) {
        return type == vpi::Operation || type == vpi::FuncCall || type == vpi::SysFuncCall ||
               type == vpi::MethodFuncCall || type == vpi::ContAssign;
    }
    /// A select whose index can change is an expression too: another index
    /// gives another value, and one that selects nothing gives that of 11.5.1.
    bool moves(Row row) const {
        const auto& at = rows_[row];
        const auto constant =
            std::ranges::find(at.numbers, vpi::N(vpi::ConstantSelect), &sir::ModelNumber::property);
        return constant != at.numbers.end() && constant->value == 0;
    }
    bool computed(Row row) const {
        for (; row != kNoRow; row = linkedTo(row, vpi::Parent)) {
            const auto type = rows_[row].type;
            if (computes(type) || moves(row)) return true;
            if (type != vpi::BitSelect && type != vpi::PartSelect &&
                type != vpi::IndexedPartSelect && type != vpi::VarSelect)
                return false;
        }
        return false;
    }
    /// The expression of a row, with the function that gives its value.
    Row plain(const ast::Expression& e, Row scope) { return plain(e, scope, &e); }
    Row plain(const ast::Expression& e, Row scope, const ast::Expression* value) {
        ++depth_;
        const auto row = structure(e, scope);
        --depth_;
        // 37.31, detail 2: what a class definition holds has no value.
        if (row != kNoRow && definition_ == nullptr && place_ != nullptr &&
            e.kind != ast::ExpressionKind::NamedValue)
            computed_.push_back(
                {row, value, place_, queue_ != nullptr && namesLast(e) ? queue_ : nullptr});
        if (depth_ == 0) giveValues();
        return row;
    }
    /// Gives the rows of an expression and of its parts their values. A part
    /// that the function of the whole computes on every call needs none of its
    /// own, unless the rest of the whole could be noticed.
    static bool valued(const ast::Type& type) {
        return type.isIntegral() || type.isFloating() || type.isString();
    }
    void giveValues() {
        // The whole comes after its parts.
        for (const auto& [row, e, place, queue] : std::views::reverse(computed_)) {
            for (const auto* part : {e, queue})
                if (part != nullptr && !judgements_.contains(part)) l_.judge(*part, judgements_);
            const auto known = judgements_.find(e);
            if (known == judgements_.end()) continue;
            auto judged = known->second;
            if (queue != nullptr) {
                const auto& from = judgements_.at(queue);
                judged.state = judged.state && from.state;
                judged.effects = judged.effects || from.effects;
                judged.harmless = false;
            }
            auto& at = rows_[row];
            at.effects = judged.effects;
            const bool last = queue != nullptr && e->kind == ast::ExpressionKind::UnboundedLiteral;
            if (!judged.state || !(computed(row) || last) || !(valued(*e->type) || last) ||
                at.evaluator != sir::kNone)
                continue;
            if (const auto part = parts_.find(e); part != parts_.end()) {
                std::tie(at.evaluator, at.temporary) = part->second;
                continue;
            }
            const auto instance = l_.instanceAround(*place);
            if (!instance) continue;
            Lowerer::Parts parts;
            at.evaluator =
                l_.stateFunction(*e, *place, *instance, judged.harmless ? &parts : nullptr, queue);
            if (at.evaluator == sir::kNone || parts.empty()) continue;
            // In the order of the rows, not of the table.
            for (const auto& other : computed_)
                if (const auto part = parts.find(other.e);
                    part != parts.end() && part->second.op.kind == sir::Operand::Kind::Temp &&
                    valued(*other.e->type) &&
                    part->second.type == l_.typeOf(*other.e->type, other.e->sourceRange.start()))
                    parts_.try_emplace(other.e, at.evaluator, part->second.op.asTemp());
        }
        computed_.clear();
        parts_.clear();
        judgements_.clear();
    }
    /// The port that gives a reference to a signal or a part of it.
    static const ast::Symbol* namedPort(const ast::Expression& e) {
        const auto* at = &e;
        for (;;) {
            if (const auto* element = at->as_if<ast::ElementSelectExpression>())
                at = &element->value();
            else if (const auto* part = at->as_if<ast::RangeSelectExpression>())
                at = &part->value();
            else if (const auto* member = at->as_if<ast::MemberAccessExpression>();
                     member != nullptr && !member->value().type->isClass() &&
                     !member->value().type->isVirtualInterface())
                at = &member->value();
            else
                break;
        }
        const auto* symbol = namedSymbol(*at);
        if (const auto* path = at->as_if<ast::HierarchicalValueExpression>();
            path && path->ref.isViaIfacePort() && symbol &&
            (symbol->as_if<ast::NetSymbol>() || symbol->as_if<ast::VariableSymbol>() ||
             symbol->as_if<ast::ModportPortSymbol>()))
            return path->ref.path.front().symbol->as_if<ast::InterfacePortSymbol>();
        return symbol != nullptr && refConnection(*symbol) != nullptr ? symbol : nullptr;
    }
    /// 37.15, detail 1: the name through an interface port belongs to
    /// the instance with the port. Its actual is in the interface.
    Row signalReference(const ast::InterfacePortSymbol& port, const ast::Expression& e, Row scope) {
        const auto known = references_.find(&port);
        const auto parent = known == references_.end() ? kNoRow : known->second;
        const auto row = make(vpi::RefObj, e.sourceRange.start(),
                              parent == kNoRow ? scope : rows_[parent].scope);
        rows_[row].name = nameWritten(e);
        number(row, vpi::Generic, vpi::Undefined);
        if (parent != kNoRow) {
            link(row, vpi::Parent, parent);
            text(row, vpi::FullName,
                 port.getParentScope()->asSymbol().getHierarchicalPath() + "." + rows_[row].name);
        }
        standsFor(row, e, place_);
        return row;
    }
    /// 37.15: a ref port, with what it is connected to as vpiActual.
    Row referencePort(const ast::Symbol& port) {
        if (const auto known = ports_.find(&port); known != ports_.end()) return known->second;
        const auto& instance =
            *port.getParentScope()->asSymbol().as<ast::InstanceBodySymbol>().parentInstance;
        const auto row = make(vpi::RefObj, port.location, declared(instance, scopeType(instance)));
        ports_.emplace(&port, row);
        rows_[row].name = port.name;
        number(row, vpi::Generic, vpi::Undefined);
        text(row, vpi::FullName, port.getHierarchicalPath());
        standsFor(row, *refConnection(port), instance.getParentScope());
        return row;
    }
    /// 37.15, detail 4: a part of a ref port is one too, and stands for that
    /// part of what the port stands for.
    Row referencePart(const ast::Expression& e, Row scope) {
        const auto* whole = e.kind == ast::ExpressionKind::ElementSelect
                                ? &e.as<ast::ElementSelectExpression>().value()
                            : e.kind == ast::ExpressionKind::RangeSelect
                                ? &e.as<ast::RangeSelectExpression>().value()
                                : &e.as<ast::MemberAccessExpression>().value();
        const auto parent = expression(*whole, scope);
        const auto row = make(vpi::RefObj, e.sourceRange.start(), scope);
        const auto written = decompile(e), before = decompile(*whole);
        const auto own = written.starts_with(before) ? written.substr(before.size()) : written;
        rows_[row].name = rows_[parent].name + own;
        const auto& texts = rows_[parent].texts;
        if (const auto path = std::ranges::find(texts, vpi::FullName, &sir::ModelText::property);
            path != texts.end() && constantSelect(e))
            text(row, vpi::FullName, std::string(path->value) + own);
        number(row, vpi::Generic, vpi::Undefined);
        link(row, vpi::Parent, parent);
        standsFor(row, e, place_);
        return row;
    }
    void standsFor(Row row, const ast::Expression& of, const ast::Scope* around) {
        const auto* place = std::exchange(place_, around);
        const bool through = std::exchange(through_, true);
        const auto stands = expression(of, rows_[row].scope);
        through_ = through;
        place_ = place;
        if (stands == kNoRow) return;
        link(row, vpi::Actual, stands);
        link(row, vpi::Typespec, typespec(*of.type));
    }
    Row structure(const ast::Expression& e, Row scope) {
        // An expression that names a ref port gives a reference; the actual
        // object that this stands for is asked for with through_.
        if (const auto* port = namedPort(e)) {
            if (!through_) {
                if (namedSymbol(e) == nullptr) return referencePart(e, scope);
                if (const auto* view = port->as_if<ast::InterfacePortSymbol>())
                    return signalReference(*view, e, scope);
                return referencePort(*port);
            }
            if (namedSymbol(e) != nullptr)
                if (const auto* actual = refConnection(*port)) return expression(*actual, scope);
        }
        const auto at = e.sourceRange.start();
        using E = ast::ExpressionKind;
        switch (e.kind) {
            case E::IntegerLiteral:
            case E::UnbasedUnsizedIntegerLiteral: {
                const auto value = e.kind == E::IntegerLiteral
                                       ? e.as<ast::IntegerLiteral>().getValue()
                                       : e.as<ast::UnbasedUnsizedIntegerLiteral>().getValue();
                const auto row = constant(
                    literalKind(e),
                    l_.constantFrom(slang::ConstantValue(value), l_.typeOf(*e.type, at), at)
                        .op.asConst(),
                    decompile(e), at, scope);
                number(row, vpi::Size, e.type->getBitWidth());
                return row;
            }
            case E::RealLiteral:
            case E::TimeLiteral: {
                const auto value = e.kind == E::RealLiteral ? e.as<ast::RealLiteral>().getValue()
                                                            : e.as<ast::TimeLiteral>().getValue();
                return constant(
                    literalKind(e),
                    l_.realConstant(sir::Type{sir::TypeKind::Real, 0}, value).op.asConst(),
                    decompile(e), at, scope);
            }
            case E::StringLiteral: {
                const auto text = e.as<ast::StringLiteral>().getValue();
                const auto row =
                    constant(vpi::StringConst, l_.stringConstant(std::string(text)).op.asConst(),
                             decompile(e), at, scope);
                number(row, vpi::Size, static_cast<std::int64_t>(text.size()) * 8);
                return row;
            }
            case E::NullLiteral: return constant(vpi::NullConst, sir::kNone, "null", at, scope);
            case E::UnboundedLiteral:
                return constant(vpi::UnboundedConst, sir::kNone, "$", at, scope);
            case E::NamedValue:
            case E::HierarchicalValue:
            case E::ArbitrarySymbol: {
                const auto* symbol = symbolOf(e);
                if (symbol == nullptr) return kNoRow;
                // An element of an array of interfaces has no name of its own.
                if (e.kind == E::ArbitrarySymbol &&
                    (!symbol->name.empty() || e.type->isVirtualInterface()))
                    return interfaceExpression(e, scope);
                if (symbol->name.empty()) return kNoRow;
                if (symbol->kind == ast::SymbolKind::FormalArgument)
                    if (const auto found = ports_.find(symbol); found != ports_.end())
                        return found->second;
                if (const auto* own = symbol->as_if<ast::LocalAssertionVarSymbol>();
                    own != nullptr && own->formalPort != nullptr)
                    return formal(symbol->name);
                // 25.5: a port of a modport stands for a member of the
                // interface, or for an expression of its members (25.5.4).
                if (const auto* port = symbol->as_if<ast::ModportPortSymbol>()) {
                    if (port->explicitConnection != nullptr)
                        return expression(*port->explicitConnection, scope);
                    if (port->internalSymbol != nullptr) symbol = port->internalSymbol;
                }
                const auto row = declared(*symbol, typeOfValue(*symbol));
                // 37.61, detail 1.
                if (const auto* signal = symbol->as_if<ast::ClockVarSymbol>();
                    signal != nullptr && linkedTo(row, vpi::Prefix) == kNoRow) {
                    const auto& block = signal->getParentScope()->asSymbol();
                    link(row, vpi::Prefix, declared(block, vpi::ClockingBlock));
                    text(row, vpi::Decompile, nameWritten(e));
                }
                return row;
            }
            case E::ElementSelect: return element(e, scope);
            case E::RangeSelect: {
                const auto& select = e.as<ast::RangeSelectExpression>();
                const auto kind = select.getSelectionKind();
                const bool simple = kind == ast::RangeSelectionKind::Simple;
                const auto row = make(simple ? vpi::PartSelect : vpi::IndexedPartSelect, at, scope);
                if (const auto whole = expression(chosenFrom(e, select.value()), scope);
                    whole != kNoRow) {
                    link(row, vpi::Parent, whole);
                    inheritPrefix(row, whole);
                }
                link(row, simple ? vpi::LeftRange : vpi::BaseExpr,
                     indexOf(select.left(), select.value(), scope));
                link(row, simple ? vpi::RightRange : vpi::WidthExpr,
                     indexOf(select.right(), select.value(), scope));
                if (!simple)
                    number(row, vpi::IndexedPartSelectType,
                           kind == ast::RangeSelectionKind::IndexedUp ? vpi::PosIndexed
                                                                      : vpi::NegIndexed);
                selected(row, e);
                return row;
            }
            case E::MemberAccess: {
                const auto& access = e.as<ast::MemberAccessExpression>();
                // `this.m` is the property m (8.11).
                if (const auto* from = symbolOf(access.value());
                    from != nullptr && from->name == "this")
                    return declared(access.member, typeOfValue(access.member));
                // An object of a class has no part in a static property (8.9).
                if (const auto* property = access.member.as_if<ast::ClassPropertySymbol>();
                    property != nullptr && property->lifetime == ast::VariableLifetime::Static)
                    return declared(access.member, typeOfValue(access.member));
                const auto base = expression(access.value(), scope);
                if (base == kNoRow) return kNoRow;
                // 37.61: what the variable stands for changes as the design runs.
                const auto& from = access.value().type->getCanonicalType();
                const bool prefixed = from.isClass() || from.isVirtualInterface();
                if (!prefixed && !rows_[base].declared.empty()) {
                    const auto row =
                        declared(rows_[base].declared + "." + std::string(access.member.name),
                                 rows_[base].type == vpi::Net ? vpi::N(vpi::Net)
                                                              : typeOfValue(access.member),
                                 at);
                    if (rows_[row].name.empty()) {
                        rows_[row].name = access.member.name;
                        link(row, vpi::Parent, base);
                        selected(row, e);
                    }
                    return row;
                }
                const auto row = make(typeOfValue(access.member), at, scope);
                link(row, vpi::Parent, base);
                if (prefixed)
                    link(row, vpi::Prefix, base);
                else
                    inheritPrefix(row, base);
                rows_[row].name = access.member.name;
                selected(row, e);
                return row;
            }
            case E::UnaryOp: {
                const auto& op = e.as<ast::UnaryExpression>();
                const ast::Expression* operands[]{&op.operand()};
                return operation(formOf(op.op).number, &e, at, scope, operands);
            }
            case E::BinaryOp: {
                const auto& op = e.as<ast::BinaryExpression>();
                const ast::Expression* operands[]{&op.left(), &op.right()};
                return operation(formOf(op.op).number, &e, at, scope, operands);
            }
            case E::ConditionalOp: {
                const auto& op = e.as<ast::ConditionalExpression>();
                const ast::Expression* operands[]{
                    op.conditions.empty() ? nullptr : &*op.conditions.front().expr, &op.left(),
                    &op.right()};
                return operation(vpi::ConditionOp, &e, at, scope, operands);
            }
            case E::Concatenation:
                return operation(vpi::ConcatOp, &e, at, scope,
                                 e.as<ast::ConcatenationExpression>().operands());
            case E::Replication: {
                // 37.59, detail 1: the multiplier, then the expressions inside.
                const auto& op = e.as<ast::ReplicationExpression>();
                std::vector<const ast::Expression*> operands{&op.count()};
                const auto& inner = written(op.concat());
                if (inner.kind == E::Concatenation)
                    for (const auto* part : inner.as<ast::ConcatenationExpression>().operands())
                        operands.push_back(part);
                else
                    operands.push_back(&inner);
                return operation(vpi::MultiConcatOp, &e, at, scope, operands);
            }
            case E::Streaming: {
                const auto& op = e.as<ast::StreamingConcatenationExpression>();
                std::vector<const ast::Expression*> operands;
                for (const auto& stream : op.streams())
                    operands.push_back(&*stream.operand);
                return operation(op.getSliceSize() == 0 ? vpi::StreamLROp : vpi::StreamRLOp, &e, at,
                                 scope, operands);
            }
            case E::Inside: {
                const auto& op = e.as<ast::InsideExpression>();
                std::vector<const ast::Expression*> operands{&op.left()};
                operands.insert(operands.end(), op.rangeList().begin(), op.rangeList().end());
                return operation(vpi::InsideOp, &e, at, scope, operands);
            }
            case E::MinTypMax: {
                const auto& op = e.as<ast::MinTypMaxExpression>();
                const ast::Expression* operands[]{&op.min(), &op.typ(), &op.max()};
                return operation(vpi::MinTypMaxOp, &e, at, scope, operands);
            }
            case E::ValueRange: {
                const auto& range = e.as<ast::ValueRangeExpression>();
                const auto row = make(vpi::Range, at, scope);
                link(row, vpi::LeftRange, expression(range.left(), scope));
                link(row, vpi::RightRange, expression(range.right(), scope));
                const auto low = l_.constInt(range.left()), high = l_.constInt(range.right());
                if (range.rangeKind == ast::ValueRangeKind::Simple && low && high)
                    number(row, vpi::Size, std::max<std::int64_t>(*high - *low + 1, 0));
                return row;
            }
            case E::Conversion: {
                const ast::Expression* operands[]{&e.as<ast::ConversionExpression>().operand()};
                return converting(vpi::CastOp, e, at, scope, operands);
            }
            case E::SimpleAssignmentPattern: {
                const auto elements = e.as<ast::SimpleAssignmentPatternExpression>().elements();
                // slang repeats the elements of '{n{...}} for a structure.
                using S = slang::syntax::SyntaxKind;
                const auto* syntax =
                    e.syntax != nullptr
                        ? e.syntax->as_if<slang::syntax::AssignmentPatternExpressionSyntax>()
                        : nullptr;
                if (syntax == nullptr || syntax->pattern->kind != S::ReplicatedAssignmentPattern)
                    return converting(vpi::AssignmentPatternOp, e, at, scope, elements);
                const auto& given =
                    syntax->pattern->as<slang::syntax::ReplicatedAssignmentPatternSyntax>();
                const auto once = given.items.size();
                const auto row = converting(vpi::MultiAssignmentPatternOp, e, at, scope, {});
                link(row, vpi::Operand,
                     integer(static_cast<std::int64_t>(elements.size() / once), at, scope));
                for (const auto* element : elements.first(once))
                    link(row, vpi::Operand, expression(*element, scope));
                return row;
            }
            case E::StructuredAssignmentPattern:
                return converting(vpi::AssignmentPatternOp, e, at, scope,
                                  e.as<ast::StructuredAssignmentPatternExpression>().elements());
            case E::ReplicatedAssignmentPattern: {
                const auto& op = e.as<ast::ReplicatedAssignmentPatternExpression>();
                std::vector<const ast::Expression*> operands{&op.count()};
                operands.insert(operands.end(), op.elements().begin(), op.elements().end());
                return converting(vpi::MultiAssignmentPatternOp, e, at, scope, operands);
            }
            case E::EmptyArgument: return operation(vpi::NullOp, nullptr, at, scope, {});
            case E::Dist: return distribution(e.as<ast::DistExpression>(), scope);
            case E::AssertionInstance: return used(e.as<ast::AssertionInstanceExpression>(), scope);
            case E::Invalid: {
                // A formal argument of a property, a sequence or a let has no
                // meaning in its declaration but its name.
                if (const auto* inner = e.as<ast::InvalidExpression>().child)
                    return expression(*inner, scope);
                const auto* name = e.syntax != nullptr
                                       ? e.syntax->as_if<slang::syntax::IdentifierNameSyntax>()
                                       : nullptr;
                return name != nullptr ? formal(name->identifier.valueText()) : kNoRow;
            }
            case E::Call: return call(e.as<ast::CallExpression>(), scope);
            case E::Assignment: return assignment(e.as<ast::AssignmentExpression>(), scope);
            default: return kNoRow;
        }
    }

    // Patterns (37.56).
    Row pattern(const ast::Pattern& p, Row scope) {
        using P = ast::PatternKind;
        const auto at = p.sourceRange.start();
        switch (p.kind) {
            case P::Invalid: return kNoRow;
            case P::Wildcard: return make(vpi::AnyPattern, at, scope);
            case P::Constant: return expression(p.as<ast::ConstantPattern>().expr, scope);
            case P::Variable: {
                const auto row = make(vpi::AnyPattern, at, scope);
                rows_[row].name = p.as<ast::VariablePattern>().variable.name;
                return row;
            }
            case P::Tagged: {
                const auto& tagged = p.as<ast::TaggedPattern>();
                const auto row = make(vpi::TaggedPattern, at, scope);
                rows_[row].name = tagged.member.name;
                link(row, vpi::Typespec, typespec(tagged.member.getType()));
                if (tagged.valuePattern != nullptr)
                    link(row, vpi::PatternR, pattern(*tagged.valuePattern, scope));
                return row;
            }
            case P::Structure: {
                const auto row = make(vpi::StructPattern, at, scope);
                for (const auto& field : p.as<ast::StructurePattern>().patterns)
                    link(row, vpi::PatternR, pattern(*field.pattern, scope));
                return row;
            }
        }
        return kNoRow;
    }

    // Calls (37.42).
    Row call(const ast::CallExpression& e, Row scope) {
        const bool task = e.getSubroutineKind() == ast::SubroutineKind::Task;
        // 37.42: a task that an interface has is no method.
        const auto [object, given] = appliedTo(e);
        const bool method = object != nullptr && !object->type->isVirtualInterface();
        const auto name = callName(e);
        const bool system = name.starts_with('$');
        const auto row = make(system   ? (task ? vpi::SysTaskCall : vpi::SysFuncCall)
                              : method ? (task ? vpi::MethodTaskCall : vpi::MethodFuncCall)
                                       : (task ? vpi::TaskCall : vpi::FuncCall),
                              e.sourceRange.start(), scope);
        text(row, vpi::Decompile, decompile(e));
        if (!task && (e.type->isIntegral() || e.type->isFloating()))
            number(row, vpi::Size, e.type->getBitWidth());
        if (!task && !method) number(row, vpi::FuncType, functionType(*e.type));
        // Each keeps its place, which a handle of the running call goes by.
        for (const auto* argument : given) {
            const auto written = expression(actual(argument), scope);
            link(row, vpi::Argument,
                 written != kNoRow
                     ? written
                     : operation(vpi::NullOp, argument, argument->sourceRange.start(), scope, {}));
        }
        if (object != nullptr) link(row, vpi::Prefix, expression(*object, scope));
        if (const auto* with = withOf(e)) link(row, vpi::With, expression(*with, scope));
        if (!e.isSystemCall()) {
            const auto& routine = *std::get<0>(e.subroutine);
            if (method) number(row, vpi::UserDefn, !routine.flags.has(ast::MethodFlags::BuiltIn));
            // A call that runs several definitions at once has no one routine;
            // the declaration in the interface leads to them (37.8).
            const auto all = definitionsOf(routine);
            const auto* called = all.size() == 1 ? all.front()
                                 : isBroadcast(routine) && place_ != nullptr
                                     ? definitionNamed(e, place_->asSymbol())
                                     : nullptr;
            if (called != nullptr) link(row, 0, declared(*called, scopeType(*called)));
        } else if (method)
            number(row, vpi::UserDefn, 0);
        // 37.42: a system call has a name; another call only its label.
        if (system) {
            rows_[row].name = name;
            number(row, vpi::UserDefn,
                   std::ranges::contains(l_.foreignRoutines_, name, &ForeignRoutine::name));
        }
        if (const auto site = l_.foreignSiteOf_.find(&e); site != l_.foreignSiteOf_.end())
            rows_[row].site = site->second;
        places(row, e, Part::Call);
        return row;
    }

    // Assertions (37.49 to 37.57, 37.73). slang keeps their expressions in a
    // tree of its own. It gives the bounds of delays and repeats as numbers;
    // the source has expressions there, which are rows as any other.

    /// Where an assertion is written (37.49), from its label to its end.
    void place(Row row, const slang::syntax::SyntaxNode* syntax) {
        if (syntax == nullptr) return;
        const auto range = syntax->sourceRange();
        const auto first = l_.loc(range.start()), last = l_.loc(range.end());
        number(row, vpi::StartLine, first.line);
        number(row, vpi::Column, first.column);
        number(row, vpi::EndLine, last.line);
        number(row, vpi::EndColumn, std::int64_t{last.column} - 1);
    }
    void strength(Row row, bool strong) {
        auto& numbers = rows_[row].numbers;
        std::erase_if(numbers, [](const auto& n) { return n.property == vpi::OpStrong; });
        number(row, vpi::OpStrong, strong);
    }
    /// Where an expression is written, without the parentheses around it. slang
    /// keeps the place of one with formal arguments apart from it.
    const slang::syntax::SyntaxNode* syntaxOf(const ast::AssertionExpr& e) const {
        namespace S = slang::syntax;
        const auto* syntax = e.syntax;
        if (syntax == nullptr)
            if (const auto found = behind_.find(&e); found != behind_.end()) syntax = found->second;
        while (syntax != nullptr) {
            const S::SyntaxNode* inner = nullptr;
            if (const auto* spec = syntax->as_if<S::PropertySpecSyntax>())
                inner = spec->expr;
            else if (const auto* simple = syntax->as_if<S::SimplePropertyExprSyntax>())
                inner = simple->expr;
            else if (const auto* group = syntax->as_if<S::ParenthesizedPropertyExprSyntax>();
                     group != nullptr && group->matchList == nullptr)
                inner = group->expr;
            else if (const auto* sequence = syntax->as_if<S::ParenthesizedSequenceExprSyntax>();
                     sequence != nullptr && sequence->matchList == nullptr &&
                     sequence->repetition == nullptr)
                inner = sequence->expr;
            if (inner == nullptr) break;
            syntax = inner;
        }
        return syntax;
    }
    /// The expression that slang keeps in one with formal arguments, which has
    /// no meaning of its own.
    const ast::AssertionExpr* behind(const ast::AssertionExpr& e) {
        const auto* bad = e.as_if<ast::InvalidAssertionExpr>();
        if (bad == nullptr || bad->child == nullptr) return nullptr;
        if (const auto* syntax = syntaxOf(e)) behind_.try_emplace(bad->child, syntax);
        return bad->child;
    }
    slang::SourceLocation startOf(const ast::AssertionExpr& e) const {
        const auto* syntax = syntaxOf(e);
        return syntax != nullptr ? syntax->sourceRange().start() : slang::SourceLocation{};
    }
    Row combined(vpi::N op, const ast::AssertionExpr& e, Row scope,
                 std::initializer_list<Row> operands, std::optional<bool> strong = {}) {
        const auto row = operation(op, nullptr, startOf(e), scope, {});
        for (const auto operand : operands)
            link(row, vpi::Operand, operand);
        if (strong) strength(row, *strong);
        return row;
    }
    /// What an expression names is one object, wherever it is named. An object
    /// for this place alone holds what only this place has.
    Row occurrence(Row row) {
        const auto type = rows_[row].type;
        if (rows_[row].declared.empty() && type != vpi::SeqFormalDecl &&
            type != vpi::PropFormalDecl)
            return row;
        auto here = rows_[row];
        if (!here.declared.empty())
            here.texts.push_back({vpi::FullName, std::exchange(here.declared, {})});
        here.reads = row;
        rows_.push_back(std::move(here));
        return static_cast<Row>(rows_.size() - 1);
    }
    /// One bound, as it is written, or else its value.
    Row bound(const slang::syntax::ExpressionSyntax* syntax, std::optional<std::uint32_t> value,
              slang::SourceLocation at, Row scope) {
        if (syntax != nullptr &&
            syntax->kind != slang::syntax::SyntaxKind::WildcardLiteralExpression)
            if (const auto row =
                    expression(ast::Expression::bind(
                                   *syntax, ast::ASTContext(*place_, ast::LookupLocation::max)),
                               scope);
                row != kNoRow)
                return row;
        return value ? integer(*value, at, scope)
                     : constant(vpi::UnboundedConst, sir::kNone, "$", at, scope);
    }
    /// The operands that bound a delay or a repeat (37.52, detail 2; 37.54,
    /// detail 3). `known` is false where a formal argument is a bound, which
    /// has no value.
    void bounds(Row row, const slang::syntax::SyntaxNode* syntax, const ast::SequenceRange& range,
                bool known, bool both, Row scope) {
        namespace S = slang::syntax;
        const auto at = syntax != nullptr ? syntax->sourceRange().start() : slang::SourceLocation{};
        const S::ExpressionSyntax *low = nullptr, *high = nullptr;
        if (syntax != nullptr) {
            if (const auto* bit = syntax->as_if<S::BitSelectSyntax>())
                low = bit->expr;
            else if (const auto* part = syntax->as_if<S::RangeSelectSyntax>()) {
                low = part->left;
                high = part->right;
            } else
                low = syntax->as_if<S::ExpressionSyntax>();
        }
        link(row, vpi::Operand, bound(low, range.min, at, scope));
        if (low != nullptr && high == nullptr) return;
        if (both || !known || range.max != range.min)
            link(row, vpi::Operand, bound(high, range.max, at, scope));
    }
    Row repeated(Row what, const ast::AssertionExpr& e, const ast::SequenceRepetition& times,
                 const slang::syntax::SequenceRepetitionSyntax* syntax, bool known, Row scope) {
        using T = ast::SequenceRepetition;
        const auto row = combined(times.kind == T::Consecutive      ? vpi::ConsecutiveRepeatOp
                                  : times.kind == T::Nonconsecutive ? vpi::RepeatOp
                                                                    : vpi::GotoRepeatOp,
                                  e, scope, {what}, false);
        bounds(row, syntax != nullptr ? syntax->selector : nullptr, times.range, known, false,
               scope);
        return row;
    }
    /// Whether a sequence has clocks of its own, outside its operands that
    /// are sequences themselves.
    static bool clocked(const ast::AssertionExpr& e) {
        if (const auto* bad = e.as_if<ast::InvalidAssertionExpr>())
            return bad->child != nullptr && clocked(*bad->child);
        if (const auto* parts = e.as_if<ast::SequenceConcatExpr>())
            return std::ranges::any_of(parts->elements,
                                       [](const auto& part) { return clocked(*part.sequence); });
        return e.kind == ast::AssertionExprKind::Clocking;
    }
    using Elements = std::span<const ast::SequenceConcatExpr::Element>;
    /// `a ##1 b ##2 c` is the delay of c after that of b after a. The delay
    /// before the first element counts unless it joins two clocks.
    Row delayed(const ast::SequenceConcatExpr& e, Elements elements, bool joined, bool known,
                Row scope) {
        const auto* at = syntaxOf(e);
        const auto* syntax =
            at != nullptr ? at->as_if<slang::syntax::DelayedSequenceExprSyntax>() : nullptr;
        auto left = kNoRow;
        for (const auto& element : elements) {
            const auto right = assertion(*element.sequence, scope, false, known);
            const bool first = left == kNoRow;
            if (first && (joined || !element.delayRange.start().valid())) {
                left = right;
                continue;
            }
            const auto row = first ? combined(vpi::UnaryCycleDelayOp, e, scope, {right}, false)
                                   : combined(vpi::CycleDelayOp, e, scope, {left, right}, false);
            const slang::syntax::SyntaxNode* written = nullptr;
            if (syntax != nullptr) {
                const auto place = static_cast<std::size_t>(&element - e.elements.data());
                const auto& part = *syntax->elements[place - (syntax->first != nullptr ? 1 : 0)];
                if (part.delayVal != nullptr)
                    written = part.delayVal;
                else
                    written = part.range;
            }
            bounds(row, written, element.delay, known, false, scope);
            left = row;
        }
        return left;
    }
    /// 37.56: the parts of a sequence, each with its clock.
    void clockedParts(const ast::AssertionExpr& e, Row whole, bool known, Row scope) {
        if (e.bad()) {
            if (const auto* inner = behind(e)) clockedParts(*inner, whole, false, scope);
            return;
        }
        if (const auto* timed = e.as_if<ast::ClockingAssertionExpr>()) {
            const auto* around = std::exchange(clock_, &timed->clocking);
            clockedParts(timed->expr, whole, known, scope);
            clock_ = around;
            return;
        }
        const auto part = [&](Row sequence) {
            const auto row = make(vpi::ClockedSeq, startOf(e), scope);
            if (clock_ != nullptr) link(row, vpi::ClockingEvent, condition(*clock_, scope));
            link(row, vpi::Expr, sequence);
            link(whole, 0, row);
        };
        const auto* parts = e.as_if<ast::SequenceConcatExpr>();
        if (parts == nullptr || !clocked(e)) {
            part(assertion(e, scope, false, known));
            return;
        }
        const Elements elements = parts->elements;
        std::size_t first = 0;
        const auto close = [&](std::size_t end) {
            if (first < end)
                part(delayed(*parts, elements.subspan(first, end - first), first != 0, known,
                             scope));
            first = end + 1;
        };
        for (std::size_t i = 0; i < elements.size(); ++i)
            if (clocked(*elements[i].sequence)) {
                close(i);
                clockedParts(*elements[i].sequence, whole, known, scope);
            }
        close(elements.size());
    }
    static std::optional<std::pair<vpi::N, bool>> strengthOf(ast::UnaryAssertionOperator op) {
        using U = ast::UnaryAssertionOperator;
        switch (op) {
            case U::Not: break;
            case U::NextTime: return std::pair{vpi::NexttimeOp, false};
            case U::SNextTime: return std::pair{vpi::NexttimeOp, true};
            case U::Always: return std::pair{vpi::AlwaysOp, false};
            case U::SAlways: return std::pair{vpi::AlwaysOp, true};
            case U::Eventually: return std::pair{vpi::EventuallyOp, false};
            case U::SEventually: return std::pair{vpi::EventuallyOp, true};
        }
        return std::nullopt;
    }
    Row binary(const ast::BinaryAssertionExpr& e, Row scope, bool property, bool known) {
        using B = ast::BinaryAssertionOperator;
        struct Form {
            vpi::N op;
            bool left, right;  ///< Whether an operand is a property.
            std::optional<bool> strong = {};
        };
        const auto form = [&]() -> Form {
            const std::optional<bool> sequence = property ? std::optional<bool>{} : false;
            switch (e.op) {
                case B::And: return {vpi::CompAndOp, property, property, sequence};
                case B::Or: return {vpi::CompOrOp, property, property, sequence};
                case B::Intersect: return {vpi::IntersectOp, false, false, false};
                case B::Throughout: return {vpi::ThroughoutOp, false, false, false};
                case B::Within: return {vpi::WithinOp, false, false, false};
                case B::Iff: return {vpi::IffOp, true, true};
                case B::Until: return {vpi::UntilOp, true, true, false};
                case B::SUntil: return {vpi::UntilOp, true, true, true};
                case B::UntilWith: return {vpi::UntilWithOp, true, true, false};
                case B::SUntilWith: return {vpi::UntilWithOp, true, true, true};
                case B::Implies: return {vpi::ImpliesOp, true, true};
                case B::OverlappedImplication: return {vpi::OverlapImplyOp, false, true};
                case B::NonOverlappedImplication: return {vpi::NonOverlapImplyOp, false, true};
                case B::OverlappedFollowedBy: return {vpi::OverlapFollowedByOp, false, true};
                case B::NonOverlappedFollowedBy: return {vpi::NonOverlapFollowedByOp, false, true};
            }
            return {vpi::NullOp, property, property};
        }();
        const auto left = assertion(e.left, scope, form.left, known);
        const auto right = assertion(e.right, scope, form.right, known);
        return combined(form.op, e, scope, {left, right}, form.strong);
    }
    /// A property expression, or a sequence where only one can be.
    Row assertion(const ast::AssertionExpr& e, Row scope, bool property, bool known = true) {
        using K = ast::AssertionExprKind;
        switch (e.kind) {
            case K::Invalid: {
                // What a formal argument of a declaration is part of.
                const auto* inner = behind(e);
                return inner != nullptr ? assertion(*inner, scope, property, false) : kNoRow;
            }
            case K::Simple: {
                const auto& simple = e.as<ast::SimpleAssertionExpr>();
                const auto row = tested(simple.expr, scope);
                if (!simple.repetition) return row;
                const auto* at = syntaxOf(e);
                const auto* syntax =
                    at != nullptr ? at->as_if<slang::syntax::SimpleSequenceExprSyntax>() : nullptr;
                return repeated(row, e, *simple.repetition,
                                syntax != nullptr ? syntax->repetition : nullptr, known, scope);
            }
            case K::SequenceConcat: {
                const auto& parts = e.as<ast::SequenceConcatExpr>();
                if (!clocked(e)) return delayed(parts, parts.elements, false, known, scope);
                const auto row = make(vpi::MulticlockSequenceExpr, startOf(e), scope);
                clockedParts(e, row, known, scope);
                return row;
            }
            case K::Clocking: {
                const auto& timed = e.as<ast::ClockingAssertionExpr>();
                if (!property) {
                    const auto row = make(vpi::MulticlockSequenceExpr, startOf(e), scope);
                    clockedParts(e, row, known, scope);
                    return row;
                }
                const auto row = make(vpi::ClockedProp, startOf(e), scope);
                link(row, vpi::ClockingEvent, condition(timed.clocking, scope));
                const auto* around = std::exchange(clock_, &timed.clocking);
                link(row, vpi::PropertyExpr, assertion(timed.expr, scope, true, known));
                clock_ = around;
                return row;
            }
            case K::SequenceWithMatch: {
                const auto& matched = e.as<ast::SequenceWithMatchExpr>();
                const auto row = withItems(assertion(matched.expr, scope, false, known),
                                           matched.matchItems, scope);
                if (!matched.repetition || row == kNoRow) return row;
                const auto* at = syntaxOf(e);
                const auto* syntax =
                    at != nullptr ? at->as_if<slang::syntax::ParenthesizedSequenceExprSyntax>()
                                  : nullptr;
                return repeated(row, e, *matched.repetition,
                                syntax != nullptr ? syntax->repetition : nullptr, known, scope);
            }
            case K::FirstMatch: {
                const auto& first = e.as<ast::FirstMatchAssertionExpr>();
                return combined(
                    vpi::FirstMatchOp, e, scope,
                    {withItems(assertion(first.seq, scope, false, known), first.matchItems, scope)},
                    false);
            }
            case K::Unary: {
                const auto& unary = e.as<ast::UnaryAssertionExpr>();
                const auto operand = assertion(unary.expr, scope, true, known);
                const auto form = strengthOf(unary.op);
                if (!form) return combined(vpi::NotOp, e, scope, {operand});
                const auto row = combined(form->first, e, scope, {operand}, form->second);
                const auto* at = syntaxOf(e);
                const auto* syntax = at != nullptr
                                         ? at->as_if<slang::syntax::UnarySelectPropertyExprSyntax>()
                                         : nullptr;
                const bool next = form->first == vpi::NexttimeOp;
                if (unary.range && !(next && known && unary.range->min == 1))
                    bounds(row, syntax != nullptr ? syntax->selector : nullptr, *unary.range, known,
                           !next, scope);
                return row;
            }
            case K::Binary: return binary(e.as<ast::BinaryAssertionExpr>(), scope, property, known);
            case K::StrongWeak: {
                const auto& said = e.as<ast::StrongWeakAssertionExpr>();
                const auto sequence = assertion(said.expr, scope, false, known);
                if (sequence == kNoRow) return kNoRow;
                const auto row = occurrence(sequence);
                strength(row, said.strength == ast::StrongWeakAssertionExpr::Strong);
                return row;
            }
            case K::Abort: {
                const auto& abort = e.as<ast::AbortAssertionExpr>();
                const bool accept = abort.action == ast::AbortAssertionExpr::Accept;
                return combined(accept ? (abort.isSync ? vpi::SyncAcceptOnOp : vpi::AcceptOnOp)
                                       : (abort.isSync ? vpi::SyncRejectOnOp : vpi::RejectOnOp),
                                e, scope,
                                {expression(abort.condition, scope),
                                 assertion(abort.expr, scope, true, known)});
            }
            case K::Conditional: {
                const auto& choice = e.as<ast::ConditionalAssertionExpr>();
                const auto row =
                    combined(choice.elseExpr != nullptr ? vpi::IfElseOp : vpi::IfOp, e, scope,
                             {expression(choice.condition, scope),
                              assertion(choice.ifExpr, scope, true, known)});
                if (choice.elseExpr != nullptr)
                    link(row, vpi::Operand, assertion(*choice.elseExpr, scope, true, known));
                return row;
            }
            case K::Case: {
                const auto& choice = e.as<ast::CaseAssertionExpr>();
                const auto row = make(vpi::CaseProperty, startOf(e), scope);
                link(row, vpi::ConditionR, expression(choice.expr, scope));
                const auto item = [&](std::span<const ast::Expression* const> values,
                                      const ast::AssertionExpr& body) {
                    const auto one = make(vpi::CasePropertyItem, startOf(body), scope);
                    for (const auto* value : values)
                        link(one, vpi::Expr, expression(*value, scope));
                    link(one, vpi::PropertyExpr, assertion(body, scope, true, known));
                    link(row, 0, one);
                };
                for (const auto& group : choice.items)
                    item(group.expressions, *group.body);
                if (choice.defaultCase != nullptr) item({}, *choice.defaultCase);
                return row;
            }
            case K::DisableIff:
                return assertion(e.as<ast::DisableIffAssertionExpr>().expr, scope, property, known);
        }
        return kNoRow;
    }
    /// What a match of a sequence assigns and calls (16.10, 16.11).
    Row withItems(Row sequence, std::span<const ast::Expression* const> items, Row scope) {
        if (items.empty() || sequence == kNoRow) return sequence;
        const auto row = occurrence(sequence);
        for (const auto* item : items)
            link(row, vpi::MatchItem, step(*item, scope));
        return row;
    }
    /// 37.52. The clock and the disable condition that begin a property.
    Row specification(const ast::AssertionExpr& given, Row scope) {
        const auto row = make(vpi::PropertySpec, startOf(given), scope);
        const auto* around = clock_;
        const auto* e = &given;
        bool known = true, timed = false, disabled = false;
        for (;;) {
            if (const auto* inner = behind(*e)) {
                e = inner;
                known = false;
            } else if (const auto* clocking = e->as_if<ast::ClockingAssertionExpr>();
                       clocking != nullptr && !timed && !disabled) {
                timed = true;
                clock_ = &clocking->clocking;
                link(row, vpi::ClockingEvent, condition(*clock_, scope));
                e = &clocking->expr;
            } else if (const auto* disable = e->as_if<ast::DisableIffAssertionExpr>();
                       disable != nullptr && !disabled) {
                disabled = true;
                link(row, vpi::DisableCondition, expression(disable->condition, scope));
                e = &disable->expr;
            } else
                break;
        }
        link(row, vpi::PropertyExpr, assertion(*e, scope, true, known));
        clock_ = around;
        return row;
    }
    /// 37.51, 37.54: a property or a sequence that is used.
    Row used(const ast::AssertionInstanceExpression& e, Row scope) {
        using K = ast::SymbolKind;
        if (e.symbol.kind == K::AssertionPort) return formal(e.symbol.name);
        const bool sequence = e.symbol.kind == K::Sequence;
        const auto row =
            make(sequence ? vpi::SequenceInst : vpi::PropertyInst, e.sourceRange.start(), scope);
        link(row, 0, declared(e.symbol, sequence ? vpi::SequenceDecl : vpi::PropertyDecl));
        for (const auto& [port, actual] : e.arguments)
            link(row, vpi::Argument, argument(actual, scope));
        place(row, e.syntax);
        if (sequence) strength(row, false);
        const auto* body = &e.body;
        if (const auto* timed = body->as_if<ast::ClockingAssertionExpr>()) body = &timed->expr;
        if (const auto* disable = body->as_if<ast::DisableIffAssertionExpr>();
            disable != nullptr && !sequence)
            link(row, vpi::DisableCondition, expression(disable->condition, scope));
        return row;
    }
    Row formal(std::string_view name) const {
        const auto found = formals_.find(name);
        return found == formals_.end() ? kNoRow : found->second;
    }
    /// 37.51, 37.53, 37.57: the declaration of a property, a sequence or a
    /// let, with its formal arguments in place of what an instance gives.
    void assertionItem(const ast::Symbol& symbol, Row row) {
        using K = ast::SymbolKind;
        const bool property = symbol.kind == K::Property, let = symbol.kind == K::LetDecl;
        const auto ports = property ? symbol.as<ast::PropertySymbol>().ports
                           : let    ? symbol.as<ast::LetDeclSymbol>().ports
                                    : symbol.as<ast::SequenceSymbol>().ports;
        const auto* instance = property ? &symbol.as<ast::PropertySymbol>().getDefaultInstance()
                               : let    ? nullptr
                                        : &symbol.as<ast::SequenceSymbol>().getDefaultInstance();
        const auto& scope = symbol.as<ast::Scope>();
        auto formals = std::exchange(formals_, {});
        const auto* place = std::exchange(place_, &scope);
        const auto* clock = std::exchange(clock_, nullptr);
        for (const auto* port : ports) {
            const auto item =
                make(property ? vpi::PropFormalDecl : vpi::SeqFormalDecl, port->location, row);
            rows_[item].name = port->name;
            number(item, vpi::Direction,
                   port->direction ? directionNumber(*port->direction) : vpi::N(vpi::NoDirection));
            const auto& type = port->declaredType.getType();
            if (type.getCanonicalType().kind != K::UntypedType && !type.isError())
                link(item, vpi::Typespec, typespec(type));
            if (const auto* initial = port->defaultValueSyntax) {
                ast::ASTContext context(scope, ast::LookupLocation::after(*port),
                                        ast::ASTFlags::AssertionDefaultArg);
                ast::AssertionInstanceExpression::ActualArg value;
                ast::AssertionInstanceExpression::checkAssertionArg(*initial, *port, context, value,
                                                                    false);
                link(item, vpi::Expr, argument(value, row));
            }
            link(row, 0, item);
            formals_.emplace(port->name, item);
        }
        if (instance != nullptr) {
            for (const auto* variable : instance->localVars)
                if (variable->formalPort == nullptr) link(row, 0, local(*variable, row));
            if (property)
                link(row, 0, specification(instance->body, row));
            else
                link(row, vpi::Expr, assertion(instance->body, row, false));
        } else
            // slang gives the expression of a let in place of an instance.
            link(row, vpi::Expr,
                 plain(written(ast::AssertionInstanceExpression::makeDefault(symbol)), row));
        formals_ = std::move(formals);
        place_ = place;
        clock_ = clock;
    }
    /// 37.50, and the expect statement (37.73).
    Row concurrent(const ast::ConcurrentAssertionStatement& s, Row scope) {
        using A = ast::AssertionKind;
        const auto kind = s.assertionKind;
        const auto type = kind == A::Assert     ? vpi::Assert
                          : kind == A::Assume   ? vpi::Assume
                          : kind == A::Restrict ? vpi::Restrict
                          : kind == A::Expect   ? vpi::ExpectStmt
                                                : vpi::Cover;
        const auto row = make(type, s.sourceRange.start(), scope);
        if (type != vpi::Restrict) {
            body(row, 0, s.ifTrue, scope);
            body(row, vpi::ElseStmt, s.ifFalse, scope);
        }
        if (type == vpi::ExpectStmt) {
            link(row, 0, specification(s.propertySpec, scope));
            return row;
        }
        place(row, s.syntax);
        tested_.clear();
        const auto* bare = s.propertySpec.as_if<ast::SimpleAssertionExpr>();
        const auto* instance = bare != nullptr && !bare->repetition
                                   ? bare->expr.as_if<ast::AssertionInstanceExpression>()
                                   : nullptr;
        link(row, vpi::PropertyR,
             instance != nullptr && instance->symbol.kind == ast::SymbolKind::Property
                 ? tested(bare->expr, scope)
                 : specification(s.propertySpec, scope));
        if (type == vpi::Cover) number(row, vpi::IsCoverSequence, kind == A::CoverSequence);
        asserts(row, &s.propertySpec, scope);
        if (const auto whole = wholeInstance(s.propertySpec); whole != kNoRow)
            rows_[whole].asserts = rows_[row].asserts;
        // Detail 1: the clock that the assertion has, written or not.
        const ast::TimingControl* event = nullptr;
        const ast::ClockingBlockSymbol* block = nullptr;
        const auto clocks = l_.leadingClocks(s.propertySpec);
        const auto* written = !clocks.empty() && clocks.front() ? &*clocks.front() : nullptr;
        if (written != nullptr) {
            event = &written->event();
            block = written->block;
            // `@(cb)` names the block for its event.
            if (const auto* signal = event->as_if<ast::SignalEventControl>();
                signal != nullptr && block == nullptr)
                if (const auto* named = signal->expr.getSymbolReference())
                    block = named->as_if<ast::ClockingBlockSymbol>();
        } else {
            if (procedure_ != nullptr) event = l_.inferredClock(procedure_);
            if (event == nullptr)
                if (const auto* usual = place_->getCompilation().getDefaultClocking(*place_)) {
                    block = &usual->as<ast::ClockingBlockSymbol>();
                    event = &block->getEvent();
                }
        }
        number(row, vpi::IsClockInferred, !written);
        if (event != nullptr) link(row, vpi::ClockingEvent, condition(*event, scope));
        if (block != nullptr) link(row, 0, declared(*block, vpi::ClockingBlock));
        return row;
    }
    /// A Boolean expression of an assertion, whose row an event of it names.
    Row tested(const ast::Expression& e, Row scope) {
        const auto row = expression(e, scope);
        tested_.emplace(&e, row);
        return row;
    }
    /// The sites that an assertion became, for 39.4 and 39.5. What the body of
    /// a named property tests has no row in its instance, and gets one here.
    void asserts(Row row, const void* statement, Row scope) {
        const auto found = l_.loweredAssertions_.find(statement);
        if (found == l_.loweredAssertions_.end()) return;
        for (const auto& [site, predicates] : found->second) {
            sir::ModelAssertion assertion{.site = site};
            for (const auto* e : predicates) {
                const auto known = tested_.find(e);
                assertion.predicates.push_back(e == nullptr             ? kNoRow
                                               : known != tested_.end() ? known->second
                                                                        : tested(*e, scope));
            }
            rows_[row].asserts.push_back(std::move(assertion));
        }
    }
    /// Where the statement of a row executes, for 38.36.1: a statement, or an
    /// assignment in the header of a loop by its expression or variable.
    /// For 37.43 and 37.44 also where a block begins and ends, and what calls.
    void places(Row row, const auto& part, Part what = Part::Statement) {
        if (method_ != nullptr)
            method_->parts.emplace_back(row, sourceOf(part), what);
        else if (const auto known = l_.statementPlaces_.find(&part);
                 known != l_.statementPlaces_.end())
            place(row, known->second, what);
    }
    void place(Row row, const Lowerer::Executions& known, Part what) {
        using Mark = Lowerer::Mark;
        auto& to = execution(row);
        const auto take = [&](std::vector<sir::ModelPlace>& places, Mark mark) {
            if (places.empty()) places = known[mark];
        };
        switch (what) {
            case Part::Statement:
                take(to.places, Mark::Start);
                take(to.resumes, Mark::Resume);
                if (!isBlock(rows_[row].type)) take(to.ends, Mark::End);
                break;
            case Part::Scope:
                take(to.begins, Mark::Begin);
                take(to.ends, Mark::End);
                break;
            case Part::Call: take(to.calls, Mark::Call); break;
        }
    }
    static bool isBlock(vpi::N type) {
        return type == vpi::Begin || type == vpi::NamedBegin || type == vpi::Fork ||
               type == vpi::NamedFork;
    }
    static Source sourceOf(const ast::Statement& s) { return {s.syntax, static_cast<int>(s.kind)}; }
    static Source sourceOf(const ast::Expression& e) { return {e.syntax, -1}; }
    static Source sourceOf(const ast::VariableSymbol& v) { return {v.getSyntax(), -1}; }
    static Source sourceOf(const ast::SubroutineSymbol& r) { return {r.getSyntax(), -1}; }
    static Source sourceOf(const ast::ProceduralBlockSymbol& p) { return {p.getSyntax(), -1}; }
    void finish(const Method& method) {
        std::map<Source, Lowerer::Executions> places;
        std::map<Source, std::vector<sir::ModelAssertion>> sites;  ///< Of immediate assertions.
        for (const auto& [row, symbol] : method.made) {
            const auto take = [&](const Source& source, const void* part) {
                if (const auto known = l_.statementPlaces_.find(part);
                    known != l_.statementPlaces_.end() && source.first != nullptr) {
                    auto& all = places[source].marks;
                    for (std::size_t mark = 0; mark < all.size(); ++mark) {
                        const auto& more = known->second.marks[mark];
                        all[mark].insert(all[mark].end(), more.begin(), more.end());
                    }
                }
            };
            const auto add = [&](const auto& part) { take(sourceOf(part), &part); };
            auto visitor = ast::makeVisitor([&](auto& v, const auto& node) {
                if constexpr (std::is_base_of_v<ast::Statement, std::decay_t<decltype(node)>>) {
                    add(node);
                    if (const auto known = l_.loweredAssertions_.find(&node);
                        known != l_.loweredAssertions_.end())
                        for (const auto& assertion : known->second)
                            sites[sourceOf(node)].push_back({.site = assertion.site});
                    if (const auto* loop = node.template as_if<ast::ForLoopStatement>()) {
                        for (const auto* e : loop->initializers)
                            add(*e);
                        for (const auto* variable : loop->loopVars)
                            add(*variable);
                        for (const auto* e : loop->steps)
                            add(*e);
                    }
                    v.visitDefault(node);
                } else if constexpr (std::is_base_of_v<ast::Expression,
                                                       std::decay_t<decltype(node)>>) {
                    if constexpr (std::is_same_v<ast::CallExpression, std::decay_t<decltype(node)>>)
                        add(node);
                    v.visitDefault(node);
                }
            });
            symbol->getBody().visit(visitor);
            take(sourceOf(*symbol), &symbol->getBody());  // Its unwritten begin.
            take(sourceOf(*symbol), symbol);
            link(row, 0, method.body);
        }
        for (const auto& [row, source, what] : method.parts) {
            if (const auto known = places.find(source); known != places.end())
                place(row, known->second, what);
            if (const auto known = sites.find(source);
                known != sites.end() && what == Part::Statement)
                rows_[row].asserts = known->second;
        }
    }
    /// The row of the instance that is the whole of a property.
    Row wholeInstance(const ast::AssertionExpr& property) const {
        const auto* e = &property;
        for (;;)
            if (const auto* timed = e->as_if<ast::ClockingAssertionExpr>())
                e = &timed->expr;
            else if (const auto* disable = e->as_if<ast::DisableIffAssertionExpr>())
                e = &disable->expr;
            else
                break;
        const auto* simple = e->as_if<ast::SimpleAssertionExpr>();
        if (simple == nullptr || simple->repetition ||
            simple->expr.kind != ast::ExpressionKind::AssertionInstance)
            return kNoRow;
        const auto found = tested_.find(&simple->expr);
        return found != tested_.end() ? found->second : kNoRow;
    }
    Row argument(const ast::AssertionInstanceExpression::ActualArg& actual, Row scope) {
        if (const auto* const* value = std::get_if<const ast::Expression*>(&actual))
            return *value != nullptr ? expression(**value, scope) : kNoRow;
        if (const auto* const* part = std::get_if<const ast::AssertionExpr*>(&actual))
            return assertion(**part, scope, true);
        return condition(*std::get<const ast::TimingControl*>(actual), scope);
    }

    // Events and delays (37.62, 37.65, 37.68, 37.69).
    Row condition(const ast::TimingControl& timing, Row scope) {
        using T = ast::TimingControlKind;
        // One of a formal argument.
        if (const auto* bad = timing.as_if<ast::InvalidTimingControl>())
            return bad->child != nullptr ? condition(*bad->child, scope) : kNoRow;
        if (timing.kind == T::SignalEvent) {
            const auto& event = timing.as<ast::SignalEventControl>();
            const auto at = event.sourceRange.start();
            auto row = kNoRow;
            if (event.edge == ast::EdgeKind::None)
                row = expression(event.expr, scope);
            else {
                const ast::Expression* operands[]{&event.expr};
                row = operation(event.edge == ast::EdgeKind::NegEdge ? vpi::NegedgeOp
                                                                     : vpi::PosedgeOp,
                                nullptr, at, scope, operands);
                ast::SignalEventControl bare(event.edge, event.expr, nullptr, event.sourceRange);
                text(row, vpi::Decompile, decompile(bare));
            }
            if (event.iffCondition == nullptr) return row;
            const auto guarded = operation(vpi::IffOp, nullptr, at, scope, {});
            text(guarded, vpi::Decompile, decompile(timing));
            link(guarded, vpi::Operand, row);
            link(guarded, vpi::Operand, expression(*event.iffCondition, scope));
            return guarded;
        }
        if (timing.kind == T::EventList) {
            const auto& list = timing.as<ast::EventListControl>();
            const auto row =
                operation(vpi::EventOrOp, nullptr, timing.sourceRange.start(), scope, {});
            text(row, vpi::Decompile, decompile(timing));
            for (const auto* event : list.events)
                link(row, vpi::Operand, condition(*event, scope));
            return row;
        }
        return kNoRow;
    }
    Row control(const ast::TimingControl& timing, Row scope) {
        using T = ast::TimingControlKind;
        const auto at = timing.sourceRange.start();
        switch (timing.kind) {
            case T::Delay:
            case T::OneStepDelay: {
                const auto row = make(vpi::DelayControl, at, scope);
                delayed(row, &timing, scope);
                return row;
            }
            case T::SignalEvent:
            case T::EventList:
            case T::ImplicitEvent: {
                const auto row = make(vpi::EventControl, at, scope);
                link(row, vpi::ConditionR, condition(timing, scope));
                return row;
            }
            case T::RepeatedEvent: {
                const auto& repeat = timing.as<ast::RepeatedEventControl>();
                const auto row = make(vpi::RepeatControl, at, scope);
                link(row, 0, expression(repeat.expr, scope));
                link(row, 0, control(repeat.event, scope));
                return row;
            }
            default: return kNoRow;
        }
    }

    // Statements (37.60 to 37.79).
    /// A variable that a loop or a block without a name declares: that is its
    /// scope, which its full name does not say.
    Row local(const ast::ValueSymbol& variable, Row scope) {
        const auto row = declared(variable, typeOfValue(variable));
        rows_[row].scope = scope;
        return row;
    }
    /// A scope that another one declares.
    Row within(const ast::Symbol& symbol, Row scope) {
        return within(symbol, scope, scopeType(symbol));
    }
    Row within(const ast::Symbol& symbol, Row scope, vpi::N type) {
        const auto row = declared(symbol, type);
        rows_[row].scope = scope;
        return row;
    }
    Row assignment(const ast::AssignmentExpression& e, Row scope) {
        const auto row = make(vpi::Assignment, e.sourceRange.start(), scope);
        number(row, vpi::OpType, e.op ? formOf(*e.op).number : vpi::N(vpi::AssignmentOp));
        number(row, vpi::Blocking, e.isBlocking());
        link(row, vpi::Lhs, expression(e.left(), scope));
        link(row, vpi::Rhs, expression(assignedValue(e), scope));
        if (e.timingControl != nullptr) link(row, 0, control(*e.timingControl, scope));
        return row;
    }
    void label(Row row, const ast::Statement& s) {
        if (row == kNoRow || s.syntax == nullptr ||
            !slang::syntax::StatementSyntax::isKind(s.syntax->kind))
            return;
        const auto* syntax = s.syntax->as<slang::syntax::StatementSyntax>().label;
        if (syntax != nullptr) rows_[row].name = syntax->name.valueText();
    }
    void each(const ast::Statement& s, Row scope, auto&& use) {
        if (s.kind == ast::StatementKind::List) {
            for (const auto* part : s.as<ast::StatementList>().list)
                each(*part, scope, use);
            return;
        }
        if (const auto row = statement(s, scope); row != kNoRow) use(row);
    }
    void body(Row row, vpi::N relation, const ast::Statement* s, Row scope) {
        if (s != nullptr) each(*s, scope, [&](Row part) { link(row, relation, part); });
    }
    Row statement(const ast::Statement& s, Row scope) {
        if (l_.omitAssertion(s)) return kNoRow;
        const auto row = statementRow(s, scope);
        if (s.kind != ast::StatementKind::Block) label(row, s);
        // A block that slang made has the row of the statement in it, which
        // knows its places already.
        if (row == kNoRow) return row;
        places(row, s);
        attributes(row, compilation_->getAttributes(s));
        if (const auto* only = s.as_if<ast::ExpressionStatement>())
            attributes(row, compilation_->getAttributes(only->expr));
        if (!Lowerer::countedStatement(s)) return row;
        rows_[row].coverable = true;
        if (sites_ == nullptr) return row;
        const auto find = [&](const auto& points, std::uint32_t& to) {
            if (const auto known = points.find(&s); known != points.end()) to = known->second;
        };
        find(sites_->lines, rows_[row].point);
        find(sites_->assertions, rows_[row].outcomes);
        return row;
    }
    Row statementRow(const ast::Statement& s, Row scope) {
        using S = ast::StatementKind;
        const auto at = s.sourceRange.start();
        switch (s.kind) {
            case S::Empty: return make(vpi::NullStmt, at, scope);
            case S::VariableDeclaration:
                variable(s.as<ast::VariableDeclStatement>().symbol, scope);
                return kNoRow;
            case S::Block: {
                const auto& block = s.as<ast::BlockStatement>();
                // slang makes a block for a label, and for a loop that
                // declares its variables; the source has none there.
                using K = slang::syntax::SyntaxKind;
                if (const auto* syntax =
                        block.blockSymbol != nullptr ? block.blockSymbol->getSyntax() : nullptr;
                    syntax != nullptr && syntax->kind != K::SequentialBlockStatement &&
                    syntax->kind != K::ParallelBlockStatement) {
                    auto inner = kNoRow;
                    each(block.body, scope, [&](Row part) { inner = part; });
                    // The label of an assertion is its name (39.3.1).
                    if (inner != kNoRow && isAssertion(rows_[inner].type) &&
                        classAround(*block.blockSymbol) == nullptr) {
                        rows_[inner].declared = l_.foreignPath(*block.blockSymbol);
                        labels_.emplace(block.blockSymbol, inner);
                    }
                    // 37.12, detail 2: a loop with variables of its own is a scope.
                    if (inner != kNoRow && !block.blockSymbol->empty())
                        places(inner, s, Part::Scope);
                    return inner;
                }
                const bool fork = block.blockKind != ast::StatementBlockKind::Sequential;
                // slang gives a block the range of its statements.
                const auto* written = s.syntax != nullptr
                                          ? s.syntax->as_if<slang::syntax::BlockStatementSyntax>()
                                          : nullptr;
                const auto start = written != nullptr ? written->begin.location() : at;
                const bool named = block.blockSymbol != nullptr && !block.blockSymbol->name.empty();
                const auto row =
                    named ? declared(*block.blockSymbol, fork ? vpi::NamedFork : vpi::NamedBegin)
                          : make(fork ? vpi::Fork : vpi::Begin, start, scope);
                if (block.blockSymbol != nullptr) symbols_.try_emplace(block.blockSymbol, row);
                rows_[row].scope = scope;
                if (fork)
                    number(row, vpi::JoinType,
                           block.blockKind == ast::StatementBlockKind::JoinAny    ? vpi::JoinAny
                           : block.blockKind == ast::StatementBlockKind::JoinNone ? vpi::JoinNone
                                                                                  : vpi::Join);
                // 37.12, detail 1: without a name, only a declaration in it
                // makes a block a scope; slang has a symbol for just those.
                if (block.blockSymbol != nullptr)
                    for (const auto& member : block.blockSymbol->members())
                        if (!declares(member, row) && !named)
                            if (const auto* variable = member.as_if<ast::VariableSymbol>())
                                link(row, 0, local(*variable, row));
                if (block.blockSymbol != nullptr) imports(*block.blockSymbol, row);
                const auto* around = place_;
                if (block.blockSymbol != nullptr) place_ = block.blockSymbol;
                body(row, 0, &block.body, block.blockSymbol != nullptr ? row : scope);
                place_ = around;
                if (block.blockSymbol != nullptr) places(row, s, Part::Scope);
                return row;
            }
            case S::ExpressionStatement: {
                const auto& e = written(s.as<ast::ExpressionStatement>().expr);
                if (e.kind == ast::ExpressionKind::UnaryOp) {
                    // i++ as a statement is an assignment to i (11.4.2).
                    const auto& op = e.as<ast::UnaryExpression>();
                    const auto row = make(vpi::Assignment, at, scope);
                    number(row, vpi::OpType, formOf(op.op).number);
                    number(row, vpi::Blocking, 1);
                    link(row, vpi::Lhs, expression(op.operand(), scope));
                    return row;
                }
                return expression(e, scope);
            }
            case S::Return: {
                const auto row = make(vpi::ReturnStmt, at, scope);
                if (const auto* e = s.as<ast::ReturnStatement>().expr)
                    link(row, vpi::ConditionR, expression(*e, scope));
                return row;
            }
            case S::Continue: return make(vpi::Continue, at, scope);
            case S::Break: return make(vpi::Break, at, scope);
            case S::Disable: {
                const auto row = make(vpi::Disable, at, scope);
                const auto* target = symbolOf(s.as<ast::DisableStatement>().target);
                if (target != nullptr) link(row, vpi::Expr, declared(*target, scopeType(*target)));
                return row;
            }
            case S::DisableFork: return make(vpi::DisableFork, at, scope);
            case S::Conditional: {
                const auto& branch = s.as<ast::ConditionalStatement>();
                const auto row = make(branch.ifFalse != nullptr ? vpi::IfElse : vpi::If, at, scope);
                number(row, vpi::Qualifier, qualifierNumber(branch.check));
                for (const auto& part : branch.conditions)
                    link(row, vpi::ConditionR, expression(*part.expr, scope));
                body(row, 0, &branch.ifTrue, scope);
                body(row, vpi::ElseStmt, branch.ifFalse, scope);
                return row;
            }
            case S::Case: {
                const auto& choice = s.as<ast::CaseStatement>();
                using C = ast::CaseStatementCondition;
                const auto row = make(vpi::Case, at, scope);
                number(row, vpi::CaseType,
                       choice.condition == C::WildcardXOrZ    ? vpi::CaseX
                       : choice.condition == C::WildcardJustZ ? vpi::CaseZ
                                                              : vpi::CaseExact);
                number(row, vpi::Qualifier,
                       qualifierNumber(choice.check) |
                           (choice.condition == C::Inside ? vpi::InsideQualifier : 0));
                link(row, vpi::ConditionR, expression(choice.expr, scope));
                for (const auto& group : choice.items) {
                    const auto item = make(vpi::CaseItem, group.stmt->sourceRange.start(), scope);
                    for (const auto* e : group.expressions)
                        link(item, 0, expression(*e, scope));
                    body(item, 0, group.stmt, scope);
                    link(row, 0, item);
                }
                if (choice.defaultCase != nullptr) {
                    const auto item =
                        make(vpi::CaseItem, choice.defaultCase->sourceRange.start(), scope);
                    body(item, 0, choice.defaultCase, scope);
                    link(row, 0, item);
                }
                return row;
            }
            case S::PatternCase: {
                const auto& choice = s.as<ast::PatternCaseStatement>();
                using C = ast::CaseStatementCondition;
                const auto row = make(vpi::Case, at, scope);
                number(row, vpi::CaseType,
                       choice.condition == C::WildcardXOrZ    ? vpi::CaseX
                       : choice.condition == C::WildcardJustZ ? vpi::CaseZ
                                                              : vpi::CaseExact);
                number(row, vpi::Qualifier, qualifierNumber(choice.check) | vpi::TaggedQualifier);
                link(row, vpi::ConditionR, expression(choice.expr, scope));
                for (const auto& group : choice.items) {
                    const auto item = make(vpi::CaseItem, group.stmt->sourceRange.start(), scope);
                    link(item, 0, pattern(*group.pattern, scope));
                    body(item, 0, group.stmt, scope);
                    link(row, 0, item);
                }
                if (choice.defaultCase != nullptr) {
                    const auto item =
                        make(vpi::CaseItem, choice.defaultCase->sourceRange.start(), scope);
                    body(item, 0, choice.defaultCase, scope);
                    link(row, 0, item);
                }
                return row;
            }
            case S::ForLoop: {
                const auto& loop = s.as<ast::ForLoopStatement>();
                const auto row = make(vpi::For, at, scope);
                number(row, vpi::LocalVarDecls, !loop.loopVars.empty());
                // 37.12, detail 2.
                const auto inside = loop.loopVars.empty() ? scope : row;
                for (const auto* variable : loop.loopVars) {
                    const auto first = make(vpi::Assignment, variable->location, inside);
                    places(first, *variable);
                    number(first, vpi::OpType, vpi::AssignmentOp);
                    number(first, vpi::Blocking, 1);
                    link(first, vpi::Lhs, local(*variable, inside));
                    if (const auto* e = variable->getInitializer())
                        link(first, vpi::Rhs, expression(*e, inside));
                    link(row, vpi::ForInitStmt, first);
                }
                for (const auto* variable : loop.loopVars)
                    link(row, 0, local(*variable, inside));
                const auto header = [&](const ast::Expression& e) {
                    const auto made = step(e, inside);
                    places(made, e);
                    return made;
                };
                for (const auto* e : loop.initializers)
                    link(row, vpi::ForInitStmt, header(*e));
                if (loop.stopExpr != nullptr)
                    link(row, vpi::ConditionR, expression(*loop.stopExpr, inside));
                for (const auto* e : loop.steps)
                    link(row, vpi::ForIncStmt, header(*e));
                body(row, 0, &loop.body, inside);
                return row;
            }
            case S::RepeatLoop: {
                const auto& loop = s.as<ast::RepeatLoopStatement>();
                const auto row = make(vpi::Repeat, at, scope);
                link(row, vpi::ConditionR, expression(loop.count, scope));
                body(row, 0, &loop.body, scope);
                return row;
            }
            case S::ForeachLoop: {
                const auto& loop = s.as<ast::ForeachLoopStatement>();
                const auto row = make(vpi::ForeachStmt, at, scope);
                loopHeader(row, loop.arrayRef, loop.loopDims, at, scope);
                body(row, 0, &loop.body, row);
                return row;
            }
            case S::WhileLoop: {
                const auto& loop = s.as<ast::WhileLoopStatement>();
                const auto row = make(vpi::While, at, scope);
                link(row, vpi::ConditionR, expression(loop.cond, scope));
                body(row, 0, &loop.body, scope);
                return row;
            }
            case S::DoWhileLoop: {
                const auto& loop = s.as<ast::DoWhileLoopStatement>();
                const auto row = make(vpi::DoWhile, at, scope);
                link(row, vpi::ConditionR, expression(loop.cond, scope));
                body(row, 0, &loop.body, scope);
                return row;
            }
            case S::ForeverLoop: {
                const auto row = make(vpi::Forever, at, scope);
                body(row, 0, &s.as<ast::ForeverLoopStatement>().body, scope);
                return row;
            }
            case S::Timed: {
                const auto& timed = s.as<ast::TimedStatement>();
                const auto row = control(timed.timing, scope);
                if (row != kNoRow) body(row, 0, &timed.stmt, scope);
                return row;
            }
            case S::Wait: {
                const auto& wait = s.as<ast::WaitStatement>();
                const auto row = make(vpi::Wait, at, scope);
                link(row, vpi::ConditionR, expression(wait.cond, scope));
                body(row, 0, &wait.stmt, scope);
                return row;
            }
            case S::WaitFork: return make(vpi::WaitFork, at, scope);
            case S::WaitOrder: {
                const auto& wait = s.as<ast::WaitOrderStatement>();
                const auto row = make(vpi::OrderedWait, at, scope);
                for (const auto* e : wait.events)
                    link(row, vpi::ConditionR, expression(*e, scope));
                body(row, 0, wait.ifTrue, scope);
                body(row, vpi::ElseStmt, wait.ifFalse, scope);
                return row;
            }
            case S::EventTrigger: {
                const auto& trigger = s.as<ast::EventTriggerStatement>();
                const auto row = make(vpi::EventStmt, at, scope);
                number(row, vpi::Blocking, !trigger.isNonBlocking);
                link(row, 0, expression(trigger.target, scope));
                return row;
            }
            case S::ProceduralAssign: {
                const auto& assign = s.as<ast::ProceduralAssignStatement>();
                const auto row = make(assign.isForce ? vpi::Force : vpi::AssignStmt, at, scope);
                if (const auto* e = assign.assignment.as_if<ast::AssignmentExpression>()) {
                    link(row, vpi::Lhs, expression(e->left(), scope));
                    link(row, vpi::Rhs, expression(e->right(), scope));
                }
                const auto process = l_.overrides_.find(&assign);
                if (process != l_.overrides_.end()) rows_[row].overrides = process->second;
                return row;
            }
            case S::ProceduralDeassign: {
                const auto& release = s.as<ast::ProceduralDeassignStatement>();
                const auto row = make(release.isRelease ? vpi::Release : vpi::Deassign, at, scope);
                link(row, vpi::Lhs, expression(release.lvalue, scope));
                return row;
            }
            case S::ImmediateAssertion: {
                const auto& check = s.as<ast::ImmediateAssertionStatement>();
                using A = ast::AssertionKind;
                const bool cover = check.assertionKind == A::CoverProperty ||
                                   check.assertionKind == A::CoverSequence;
                const auto row = make(check.assertionKind == A::Assume ? vpi::ImmediateAssume
                                      : cover                          ? vpi::ImmediateCover
                                                                       : vpi::ImmediateAssert,
                                      at, scope);
                place(row, s.syntax);
                number(row, vpi::IsDeferred, check.isDeferred);
                number(row, vpi::IsFinal, check.isFinal);
                link(row, 0, expression(check.cond, scope));
                asserts(row, &check, scope);
                body(row, 0, check.ifTrue, scope);
                body(row, vpi::ElseStmt, check.ifFalse, scope);
                return row;
            }
            case S::ConcurrentAssertion:
                return concurrent(s.as<ast::ConcurrentAssertionStatement>(), scope);
            default: return kNoRow;
        }
    }
    /// The initial assignment or the step of a for loop.
    Row step(const ast::Expression& given, Row scope) {
        const auto& e = written(given);
        if (e.kind != ast::ExpressionKind::UnaryOp) return expression(e, scope);
        const auto& op = e.as<ast::UnaryExpression>();
        const auto row = make(vpi::Assignment, e.sourceRange.start(), scope);
        number(row, vpi::OpType, formOf(op.op).number);
        number(row, vpi::Blocking, 1);
        link(row, vpi::Lhs, expression(op.operand(), scope));
        return row;
    }

    // Scopes and what they hold (37.5, 37.10 to 37.12, 37.35, 37.47, 37.63).
    static vpi::N scopeType(const ast::Symbol& symbol) {
        using K = ast::SymbolKind;
        switch (symbol.kind) {
            case K::Subroutine:
                return symbol.as<ast::SubroutineSymbol>().subroutineKind ==
                               ast::SubroutineKind::Task
                           ? vpi::Task
                           : vpi::Function;
            case K::StatementBlock:
                return symbol.as<ast::StatementBlockSymbol>().blockKind ==
                               ast::StatementBlockKind::Sequential
                           ? vpi::NamedBegin
                           : vpi::NamedFork;
            case K::GenerateBlock: return vpi::GenScope;
            case K::Package: return vpi::Package;
            case K::Instance:
                switch (symbol.as<ast::InstanceSymbol>().getDefinition().definitionKind) {
                    case ast::DefinitionKind::Interface: return vpi::Interface;
                    case ast::DefinitionKind::Program: return vpi::Program;
                    case ast::DefinitionKind::Module: break;
                }
                return vpi::Module;
            default: return vpi::Module;
        }
    }
    void continuous(
        Row target, const ast::Type& type, const ast::Expression& value, slang::SourceLocation at,
        std::pair<std::optional<ast::DriveStrength>, std::optional<ast::DriveStrength>> strength,
        const ast::TimingControl* delay, bool declaration, Row scope, const ast::Symbol& source,
        const ast::Expression* left) {
        const auto row = make(vpi::ContAssign, at, scope);
        assigned(row, strength, delay, scope);
        number(row, vpi::NetDeclAssign, declaration);
        link(row, vpi::Lhs, target);
        ++depth_;
        const auto right = expression(value, scope);
        --depth_;
        link(row, vpi::Rhs, right);
        // 37.47: its value is what it drives. Without a delay that is the
        // right side, in the type of the left one.
        if (delay != nullptr) {
            const auto instance = l_.instanceAround(*place_);
            if (instance && valued(type))
                rows_[row].evaluator = l_.drivenFunction(source, left, *place_, *instance);
        } else if (&written(value) == &value && right != kNoRow)
            rows_[row].reads = right;
        else
            computed_.push_back({row, &value, place_, nullptr});
        if (depth_ == 0) giveValues();
        const auto width = type.isIntegral() ? type.getBitWidth() : 0;
        if (width != 0) {
            const auto bit = make(vpi::ContAssignBit, at, scope);
            number(bit, vpi::Size, 1);
            link(bit, vpi::Parent, row);
            link(row, vpi::Bit, bit);
            rows_[row].links.back().copies = width;
            number(row, vpi::Size, width);
        }
        link(scope, 0, row);
    }
    void assigned(
        Row row,
        std::pair<std::optional<ast::DriveStrength>, std::optional<ast::DriveStrength>> strength,
        const ast::TimingControl* delay, Row scope) {
        number(row, vpi::Strength0,
               strength.first ? strengthNumber(*strength.first) : vpi::N(vpi::StrongDrive));
        number(row, vpi::Strength1,
               strength.second ? strengthNumber(*strength.second) : vpi::N(vpi::StrongDrive));
        delayed(row, delay, scope);
    }
    void delayed(Row row, const ast::TimingControl* delay, Row scope) {
        if (delay == nullptr) return;
        const auto at = delay->sourceRange.start();
        if (const auto* one = delay->as_if<ast::DelayControl>()) {
            const std::array given{&one->expr};
            delays(row, given, at, scope);
        } else if (const auto* three = delay->as_if<ast::Delay3Control>()) {
            const std::array given{&three->expr1, three->expr2, three->expr3};
            delays(row, given, at, scope);
        } else if (delay->kind == ast::TimingControlKind::OneStepDelay) {
            // `1step` is a delay without a number of time units (3.14.3).
            link(row, vpi::DelayR, constant(vpi::OneStepConst, sir::kNone, "1step", at, scope));
            return;
        } else
            return;
        if (place_ != nullptr) rows_[row].delays = l_.delayChoices(*delay, *place_);
    }
    /// One delay is its expression, and several are a list of them (37.3.4).
    void delays(Row row, std::span<const ast::Expression* const> given, slang::SourceLocation at,
                Row scope) {
        std::vector<const ast::Expression*> all;
        std::ranges::copy_if(given, std::back_inserter(all),
                             [](const auto* e) { return e != nullptr; });
        if (all.empty()) return;
        link(row, vpi::DelayR,
             all.size() == 1 ? expression(*all.front(), scope)
                             : operation(vpi::ListOp, nullptr, at, scope, all));
    }
    /// 37.39: the expressions that a module path was given. The kernel has its
    /// other properties, and its terms in the same order.
    void modulePath(const ast::TimingPathSymbol& path, Row scope) {
        const auto known = l_.pathOf_.find(&path);
        if (known == l_.pathOf_.end()) return;
        const auto row = make(vpi::ModPath, path.location, scope);
        l_.design_.pathDeclarations.at(known->second).object = row;
        delays(row, path.getDelays(), path.location, scope);
        if (const auto* tested = path.getConditionExpr())
            link(row, vpi::ConditionR, expression(*tested, scope));
        const auto terms = [&](vpi::N relation, std::span<const ast::Expression* const> given) {
            for (const auto* e : given)
                link(row, relation, timingTerm(vpi::PathTerm, *e, nullptr, scope));
        };
        terms(vpi::ModPathIn, path.getInputs());
        terms(vpi::ModPathOut, path.getOutputs());
        if (const auto* data = path.getEdgeSourceExpr()) terms(vpi::ModDataPathIn, {&data, 1});
    }
    /// 37.40: the arguments of a timing check, its events as terms (detail 2).
    void timingCheck(const ast::SystemTimingCheckSymbol& check, Row scope) {
        const auto known = l_.checkOf_.find(&check);
        if (known == l_.checkOf_.end()) return;
        auto& design = l_.design_.timingChecks.at(known->second);
        if (!design.written) return;
        const auto row = make(vpi::Tchk, check.location, scope);
        design.written->object = row;
        const bool single = design.kind == sir::TimingCheckKind::Width ||
                            design.kind == sir::TimingCheckKind::Period;
        const std::size_t events = single ? 1 : 2;
        const std::size_t reference = design.kind == sir::TimingCheckKind::Setup ? 1 : 0;
        const auto arguments = check.getArguments();
        std::vector<const ast::Expression*> limits;
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            const auto* e = arguments[i].expr;
            if (e == nullptr) continue;
            if (const auto* target = e->as_if<ast::AssignmentExpression>()) e = &target->left();
            if (i < events) {
                const auto term = timingTerm(vpi::TchkTerm, *e, arguments[i].condition, scope);
                link(row, i == reference ? vpi::TchkRefTerm : vpi::TchkDataTerm, term);
                link(row, vpi::Expr, term);
                continue;
            }
            link(row, vpi::Expr, expression(*e, scope));
            if (i < events + sir::timingCheckLimits(design.kind)) limits.push_back(e);
        }
        delays(row, limits, check.location, scope);
    }
    Row timingTerm(vpi::N type, const ast::Expression& e, const ast::Expression* tested,
                   Row scope) {
        const auto term = make(type, e.sourceRange.start(), scope);
        link(term, vpi::Expr, expression(e, scope));
        if (tested != nullptr) link(term, vpi::ConditionR, expression(*tested, scope));
        return term;
    }
    /// 37.36: the definition of a user-defined primitive, one for all instances.
    Row primitiveDefinition(const ast::PrimitiveSymbol& symbol) {
        if (const auto known = udps_.find(&symbol); known != udps_.end()) return known->second;
        const auto row = make(vpi::UdpDefn, symbol.location, kNoRow);
        udps_.emplace(&symbol, row);
        text(row, vpi::DefName, std::string(symbol.name));
        number(row, vpi::Size, static_cast<std::int64_t>(symbol.ports.size()) - 1);
        number(row, vpi::PrimType, symbol.isSequential ? vpi::SeqPrim : vpi::CombPrim);
        number(row, vpi::Protected, 0);
        const auto part = [&](vpi::N type, slang::SourceLocation at) {
            const auto made = make(type, at, row);
            link(row, 0, made);
            link(made, 0, row);
            return made;
        };
        for (const auto* port : symbol.ports) {
            const auto made = part(vpi::IODecl, port->location);
            rows_[made].name = port->name;
            number(made, vpi::Direction,
                   port->direction == ast::PrimitivePortDirection::In ? vpi::Input : vpi::Output);
            shaped(made, port->getType());
        }
        const auto& body = symbol.getSyntax()->as<slang::syntax::UdpDeclarationSyntax>().body;
        for (const auto* entry : body->entries) {
            const auto made = part(vpi::TableEntry, entry->getFirstToken().location());
            const auto [symbols, written] = tableEntry(*entry);
            number(made, vpi::Size, symbols);
            text(made, vpi::Decompile, written);
        }
        if (body->initialStmt != nullptr) {
            const auto& given = *body->initialStmt;
            const auto at = given.getFirstToken().location();
            const auto made = part(vpi::Initial, at);
            const auto set = make(vpi::Assignment, given.name.location(), made);
            number(set, vpi::OpType, vpi::AssignmentOp);
            number(set, vpi::Blocking, 1);
            const auto& output = *symbol.ports.front();
            const auto target = make(typeOfVariable(output.getType()), output.location, row);
            rows_[target].name = output.name;
            shaped(target, output.getType());
            link(set, vpi::Lhs, target);
            const ast::ASTContext context(symbol, ast::LookupLocation::max);
            link(set, vpi::Rhs, expression(ast::Expression::bind(*given.value, context), made));
            link(made, 0, set);
        }
        return row;
    }
    /// How many symbols a row of a table has, and the row as the source writes
    /// it, with a blank between two symbols. An edge is one symbol (29.3.6).
    static std::pair<int, std::string> tableEntry(const slang::syntax::UdpEntrySyntax& entry) {
        std::pair<int, std::string> made;
        const auto add = [&](std::string_view written, int symbols) {
            made.first += symbols;
            if (!made.second.empty()) made.second += ' ';
            made.second += written;
        };
        const auto field = [&](const slang::syntax::UdpFieldBaseSyntax* given) {
            if (given == nullptr) return;
            if (const auto* edge = given->as_if<slang::syntax::UdpEdgeFieldSyntax>()) {
                const std::string before(edge->first.rawText());
                add("(" + before + std::string(edge->second.rawText()) + ")", 1);
            } else
                // Symbols without a blank between them can be one token.
                for (const char c :
                     given->as<slang::syntax::UdpSimpleFieldSyntax>().field.rawText())
                    add({&c, 1}, 1);
        };
        for (const auto* input : entry.inputs)
            field(input);
        add(":", 0);
        if (entry.current != nullptr) {
            field(entry.current);
            add(":", 0);
        }
        field(entry.next);
        return made;
    }
    /// `element` is the full name that slang does not give to an element of an
    /// array of primitives.
    Row primitive(const ast::PrimitiveInstanceSymbol& symbol, Row scope, std::string element = {}) {
        const auto& definition = symbol.primitiveType;
        const bool user = definition.primitiveKind == ast::PrimitiveSymbol::UserDefined;
        const auto* form = std::ranges::find(primitiveForms, definition.name, &PrimitiveForm::name);
        const auto type = user                                                   ? vpi::Udp
                          : form != std::end(primitiveForms) && form->transistor ? vpi::Switch
                                                                                 : vpi::Gate;
        const bool member = !element.empty();
        const auto path = member ? std::move(element) : symbol.getHierarchicalPath();
        // 28.3.4 and 29.8: an instance of a primitive needs no name, and has then
        // no path of its own.
        const bool named = member || !symbol.name.empty();
        const auto row =
            named ? declared(path, type, symbol.location) : make(type, symbol.location, scope);
        if (member) {
            number(row, vpi::ArrayMember, 1);
            number(row, vpi::Array, 1);
        }
        rows_[row].scope = scope;
        if (named) rows_[row].name = path.substr(path.rfind('.') + 1);
        number(row, vpi::PrimType,
               user ? (definition.isSequential ? vpi::SeqPrim : vpi::CombPrim)
               : form != std::end(primitiveForms) ? form->number
                                                  : 0);
        text(row, vpi::DefName, std::string(definition.name));
        assigned(row, symbol.getDriveStrength(), symbol.getDelay(), scope);
        if (const auto known = l_.gateOf_.find(&symbol); known != l_.gateOf_.end())
            l_.design_.gateDelays.at(known->second).object = row;
        const auto terminals = symbol.getPortConnections();
        using P = ast::PrimitiveSymbol;
        int inputs = 0;
        for (std::size_t i = 0; i < terminals.size(); ++i) {
            const bool last = i + 1 == terminals.size();
            auto direction = i == 0 ? vpi::Output : vpi::Input;
            if (definition.primitiveKind == P::NOutput)
                direction = last ? vpi::Input : vpi::Output;
            else if (definition.primitiveKind == P::BiDiSwitch)
                direction = i < 2 ? vpi::Inout : vpi::Input;
            else if (definition.primitiveKind == P::Fixed && i < definition.ports.size())
                direction = definition.ports[i]->direction == ast::PrimitivePortDirection::In
                                ? vpi::Input
                            : definition.ports[i]->direction == ast::PrimitivePortDirection::InOut
                                ? vpi::Inout
                                : vpi::Output;
            if (direction == vpi::Input) ++inputs;
            const auto terminal = make(vpi::PrimTerm, symbol.location, scope);
            number(terminal, vpi::TermIndex, static_cast<std::int64_t>(i));
            number(terminal, vpi::Direction, direction);
            number(terminal, vpi::Size, 1);
            const auto e = expression(*connected(terminals[i]), scope);
            link(terminal, 0, e);
            rows_[terminal].reads = e;
            link(terminal, 0, row);
            link(row, 0, terminal);
        }
        number(row, vpi::Size, inputs);
        if (user) {
            link(row, 0, primitiveDefinition(definition));
            attributes(row, definition, true);
        }
        attributes(row, symbol);
        return row;
    }
    /// The elements of an array with their indices, from the left bound; slang
    /// has them from the lower.
    static std::vector<std::pair<std::int32_t, const ast::Symbol*>>
    fromLeft(const slang::ConstantRange& range, std::span<const ast::Symbol* const> elements) {
        std::vector<std::pair<std::int32_t, const ast::Symbol*>> found;
        for (const auto* element : elements)
            found.emplace_back(range.lower() + static_cast<std::int32_t>(found.size()), element);
        if (range.left > range.right) std::ranges::reverse(found);
        return found;
    }
    /// The size and the ranges of an array of instances.
    void arrayBounds(Row row, std::span<const slang::ConstantRange> ranges, std::size_t size,
                     slang::SourceLocation at, Row scope) {
        number(row, vpi::Size, static_cast<std::int64_t>(size));
        for (const auto& range : ranges) {
            const auto bounds = make(vpi::Range, at, scope);
            link(bounds, vpi::LeftRange, integer(range.left, at, scope));
            link(bounds, vpi::RightRange, integer(range.right, at, scope));
            number(bounds, vpi::Size, range.width());
            link(row, 0, bounds);
        }
        link(row, vpi::LeftRange, integer(ranges.front().left, at, scope));
        link(row, vpi::RightRange, integer(ranges.front().right, at, scope));
    }
    // 37.11: an array holds its elements, and each element its index.
    void instanceArray(const ast::InstanceArraySymbol& array, Row scope) {
        std::vector<const ast::Symbol*> elements;
        std::vector<slang::ConstantRange> ranges;
        std::vector<std::vector<std::int32_t>> indices;
        const auto collect = [&](const auto& self, const ast::InstanceArraySymbol& level,
                                 std::size_t depth, const std::vector<std::int32_t>& at) -> void {
            if (ranges.size() == depth) ranges.push_back(level.range);
            for (const auto& [last, element] : fromLeft(level.range, level.elements)) {
                auto index = at;
                index.push_back(last);
                if (const auto* inner = element->as_if<ast::InstanceArraySymbol>())
                    self(self, *inner, depth + 1, index);
                else {
                    elements.push_back(element);
                    indices.push_back(std::move(index));
                }
            }
        };
        collect(collect, array, 0, {});
        if (elements.empty()) return;
        const auto& first = *elements.front();
        const auto path = array.getHierarchicalPath();
        auto type = vpi::ModuleArray;
        if (const auto* gate = first.as_if<ast::PrimitiveInstanceSymbol>()) {
            const auto* form =
                std::ranges::find(primitiveForms, gate->primitiveType.name, &PrimitiveForm::name);
            type = gate->primitiveType.primitiveKind == ast::PrimitiveSymbol::UserDefined
                       ? vpi::UdpArray
                   : form != std::end(primitiveForms) && form->transistor ? vpi::SwitchArray
                                                                          : vpi::GateArray;
        } else if (first.kind == ast::SymbolKind::Instance) {
            const auto kind = scopeType(first);
            type = kind == vpi::Interface ? vpi::InterfaceArray
                   : kind == vpi::Program ? vpi::ProgramArray
                                          : vpi::ModuleArray;
        } else
            return;
        const auto row = declared(path, type, array.location);
        rows_[row].scope = scope;
        rows_[row].name = array.name;
        arrayBounds(row, ranges, elements.size(), array.location, scope);
        // Detail 1: the connections in the source, which are to the array.
        const auto list = operation(vpi::ListOp, nullptr, array.location, scope, {});
        std::vector<std::vector<const ast::Expression*>> joined;
        for (const auto* element : elements) {
            std::size_t place = 0;
            const auto add = [&](const ast::Expression* e) {
                if (joined.size() == place) joined.emplace_back();
                joined[place++].push_back(e);
            };
            if (const auto* gate = element->as_if<ast::PrimitiveInstanceSymbol>())
                std::ranges::for_each(gate->getPortConnections(), add);
            else
                for (const auto* port : element->as<ast::InstanceSymbol>().getPortConnections())
                    add(port->getExpression());
        }
        for (const auto& connection : joined)
            if (const auto e = given(connection, scope); e != kNoRow) link(list, vpi::Operand, e);
        link(row, vpi::Expr, list);
        for (std::size_t i = 0; i < elements.size(); ++i) {
            const auto* gate = elements[i]->as_if<ast::PrimitiveInstanceSymbol>();
            std::string name = path;
            for (const auto index : indices[i])
                name += "[" + std::to_string(index) + "]";
            const auto element =
                gate != nullptr ? primitive(*gate, scope, name) : instance(*elements[i], scope);
            if (element == kNoRow) continue;
            if (gate == nullptr) number(element, vpi::ArrayMember, 1);
            // 38.20: the index nearest to the element comes first.
            for (auto index = indices[i].rbegin(); index != indices[i].rend(); ++index)
                link(element, vpi::IndexR, integer(*index, array.location, scope));
            link(element, 0, row);
            link(row, 0, element);
            // 37.35: the delay is that of each primitive.
            if (i == 0 && gate != nullptr) {
                const auto& links = rows_[element].links;
                if (const auto delay =
                        std::ranges::find(links, vpi::DelayR, &sir::ModelLink::relation);
                    delay != links.end())
                    link(row, vpi::DelayR, delay->rows.front());
            }
        }
        if (const auto* one = first.as_if<ast::InstanceSymbol>()) assignedParameters(row, *one);
        link(scope, 0, row);
    }
    // Ports and the declarations inside that they lead to (37.13 to 37.15).
    static vpi::N directionNumber(ast::ArgumentDirection direction) {
        switch (direction) {
            case ast::ArgumentDirection::In: return vpi::Input;
            case ast::ArgumentDirection::Out: return vpi::Output;
            case ast::ArgumentDirection::InOut: return vpi::Inout;
            case ast::ArgumentDirection::Ref: return vpi::Ref;
        }
        return vpi::Undefined;
    }
    /// 37.13: the declaration of a port or an argument. Its shape is that of
    /// the object it declares (detail 4).
    void declaration(Row owner, const ast::Symbol& inner, ast::ArgumentDirection direction) {
        const auto row = make(vpi::IODecl, inner.location, owner);
        rows_[row].name = inner.name;
        if (const auto* value = inner.as_if<ast::ValueSymbol>())
            link(row, vpi::Typespec, typespec(value->getType()));
        if (refConnection(inner) != nullptr) {
            const auto reference = referencePort(inner);
            link(reference, 0, row);
            link(row, vpi::Expr, reference);
        } else if (direction == ast::ArgumentDirection::Ref) {
            // 37.15: what a reference stands for differs from call to call.
            const auto reference = make(vpi::RefObj, inner.location, owner);
            ports_.emplace(&inner, reference);
            rows_[reference].name = inner.name;
            number(reference, vpi::Generic, vpi::Undefined);
            link(reference, vpi::Typespec, linkedTo(row, vpi::Typespec));
            text(reference, vpi::FullName, l_.foreignPath(inner));
            link(reference, 0, row);
            link(row, vpi::Expr, reference);
            // In a frame it is a variable (37.43).
            declared(inner, typeOfValue(inner));
        } else
            link(row, vpi::Expr, declared(inner, typeOfValue(inner)));
        // 37.13, detail 3 concerns the expression of the declaration.
        // An argument passed by reference has a ref object here.
        const auto expr = linkedTo(row, vpi::Expr);
        const bool virt = expr != kNoRow && rows_[expr].type == vpi::VirtualInterfaceVar;
        number(row, vpi::Direction, virt ? vpi::Undefined : directionNumber(direction));
        link(owner, 0, row);
    }
    /// 37.29: an interface or a modport where a virtual interface can be. The
    /// name of a port of the module stands for what the port joins. slang tells
    /// in the type which modport the name chooses.
    Row interfaceExpression(const ast::Expression& e, Row scope) {
        const auto& path = e.as<ast::ArbitrarySymbolExpression>().hierRef.path;
        const auto* port =
            path.empty() ? nullptr : path.front().symbol->as_if<ast::InterfacePortSymbol>();
        const auto* symbol = symbolOf(e);
        const auto* view = e.type->as_if<ast::VirtualInterfaceType>();
        const auto* chosen = view != nullptr ? view->modport : nullptr;
        if (port == nullptr) {
            if (chosen != nullptr) return modportOf(*chosen);
            const auto row =
                declared(*symbol, symbol->kind == ast::SymbolKind::Modport ? vpi::N(vpi::Modport)
                                                                           : scopeType(*symbol));
            // The label of an assertion that may only follow.
            if (symbol->kind == ast::SymbolKind::StatementBlock) named_.emplace_back(row, symbol);
            return row;
        }
        if (path.size() == 1)
            if (const auto known = references_.find(port); known != references_.end())
                return known->second;
        return reference(decompile(e), port->isGeneric, symbol, chosen, e.sourceRange.start(),
                         scope);
    }
    Row modportOf(const ast::ModportSymbol& symbol) {
        const auto row = declared(symbol, vpi::Modport);
        rows_[row].scope = holder(symbol);
        return row;
    }
    static std::int32_t indexIn(const ast::InstanceArraySymbol& array, const ast::Symbol& element) {
        const auto at = std::ranges::find(array.elements, &element);
        return array.range.lower() + static_cast<std::int32_t>(at - array.elements.begin());
    }
    /// The elements of an array of interfaces, from the lower index of the
    /// declared array that has them, which is returned. slang gives every port
    /// that takes one a copy of the array, with the port's own range.
    static const ast::InstanceArraySymbol*
    declaredArray(const ast::InstanceArraySymbol& array,
                  std::vector<const ast::Symbol*>& elements) {
        for (const auto* element : array.elements) {
            std::vector<const ast::Symbol*> inner;
            if (const auto* row = element->as_if<ast::InstanceArraySymbol>())
                element = declaredArray(*row, inner);
            if (element == nullptr || element->getParentScope() == nullptr) return nullptr;
            elements.push_back(element);
        }
        if (elements.empty()) return nullptr;
        const auto* declared =
            elements.front()->getParentScope()->asSymbol().as_if<ast::InstanceArraySymbol>();
        if (declared == nullptr) return nullptr;
        if (indexIn(*declared, *elements.front()) > indexIn(*declared, *elements.back()))
            std::ranges::reverse(elements);
        return declared;
    }
    /// The array of interfaces that a port takes (37.11, 37.15): the one that
    /// is declared, or an array of its own for a part of it.
    Row interfaceArray(const ast::InstanceArraySymbol& array) {
        std::vector<const ast::Symbol*> elements;
        const auto* whole = declaredArray(array, elements);
        if (whole == nullptr) return declared(array, vpi::InterfaceArray);
        const bool all = elements.size() == whole->elements.size();
        // The indices of a row of an array of more dimensions, and the array.
        std::string chosen;
        const auto* outermost = whole;
        while (const auto* around =
                   outermost->getParentScope()->asSymbol().as_if<ast::InstanceArraySymbol>()) {
            chosen.insert(0, "[" + std::to_string(indexIn(*around, *outermost)) + "]");
            outermost = around;
        }
        if (all && whole == outermost) return declared(*whole, vpi::InterfaceArray);
        const auto [known, added] = partArrays_.try_emplace(elements, kNoRow);
        if (!added) return known->second;
        const auto first = indexIn(*whole, *elements.front());
        const auto last = indexIn(*whole, *elements.back());
        const bool up = whole->range.left <= whole->range.right;
        std::vector<slang::ConstantRange> ranges{up ? slang::ConstantRange{first, last}
                                                    : slang::ConstantRange{last, first}};
        if (!all)
            chosen += "[" + std::to_string(ranges.front().left) + ":" +
                      std::to_string(ranges.front().right) + "]";
        const auto scope = holder(*outermost);
        const auto row = make(vpi::InterfaceArray, whole->location, scope);
        known->second = row;
        rows_[row].name = std::string(outermost->name) + chosen;
        text(row, vpi::FullName, outermost->getHierarchicalPath() + chosen);
        std::vector<Row> instances;
        const auto collect = [&](const auto& self, const slang::ConstantRange& range,
                                 std::span<const ast::Symbol* const> some,
                                 std::size_t depth) -> void {
            if (ranges.size() == depth) ranges.push_back(range);
            for (const auto& [index, element] : fromLeft(range, some)) {
                if (const auto* inner = element->as_if<ast::InstanceArraySymbol>())
                    self(self, inner->range, inner->elements, depth + 1);
                else
                    instances.push_back(declared(*element, scopeType(*element)));
            }
        };
        collect(collect, ranges.front(), elements, 0);
        arrayBounds(row, ranges, instances.size(), whole->location, scope);
        for (const auto one : instances)
            link(row, 0, one);
        return row;
    }
    Row reference(std::string name, const ast::InterfacePortSymbol& port, slang::SourceLocation at,
                  Row scope) {
        const auto [instance, modport] = port.getConnection();
        return reference(std::move(name), port.isGeneric, instance, modport, at, scope);
    }
    /// 37.15: a name that stands for an interface or one of its modports.
    Row reference(std::string name, bool generic, const ast::Symbol* instance,
                  const ast::ModportSymbol* modport, slang::SourceLocation at, Row scope) {
        const auto row = make(vpi::RefObj, at, scope);
        rows_[row].name = std::move(name);
        number(row, vpi::Generic, generic);
        if (instance == nullptr) return row;
        const auto* array = instance->as_if<ast::InstanceArraySymbol>();
        const auto actual =
            array != nullptr ? interfaceArray(*array) : declared(*instance, scopeType(*instance));
        // Detail 6. There is no array of modports: the actual object of a port
        // that takes the modports of an array is the array.
        if (modport == nullptr || array != nullptr) {
            const auto* one = instance;
            while (const auto* around = one->as_if<ast::InstanceArraySymbol>()) {
                if (around->elements.empty()) break;
                one = around->elements.front();
            }
            if (modport != nullptr)
                text(row, vpi::DefName, std::string(modport->name));
            else if (one->kind == ast::SymbolKind::Instance)
                text(row, vpi::DefName,
                     std::string(one->as<ast::InstanceSymbol>().getDefinition().name));
            link(row, vpi::Actual, actual);
            return row;
        }
        const auto view = declared(*modport, vpi::Modport);
        rows_[view].scope = actual;
        text(row, vpi::DefName, std::string(modport->name));
        link(row, vpi::Actual, view);
        return row;
    }
    /// What a port joins inside: its declared object, or the expression of
    /// `.name(expression)`.
    Row inside(const ast::PortSymbol& port, Row scope) {
        // A port expression can choose a part of the signal (23.2.2.1).
        if (const auto* e = port.getInternalExpr()) return expression(*e, scope);
        if (port.internalSymbol != nullptr && refConnection(*port.internalSymbol) != nullptr)
            return referencePort(*port.internalSymbol);
        return port.internalSymbol != nullptr
                   ? declared(*port.internalSymbol, typeOfValue(*port.internalSymbol))
                   : kNoRow;
    }
    static bool explicitName(const ast::Symbol& port) {
        using S = slang::syntax::SyntaxKind;
        const auto* syntax = port.getSyntax();
        // slang gives a port of a non-ANSI header the syntax behind its name.
        if (syntax != nullptr && syntax->parent != nullptr &&
            (syntax->kind == S::PortReference || syntax->kind == S::PortConcatenation))
            syntax = syntax->parent;
        return syntax != nullptr &&
               (syntax->kind == S::ExplicitAnsiPort || syntax->kind == S::ExplicitNonAnsiPort);
    }
    /// What slang connects to a port: an output as an assignment to its
    /// target.
    static const ast::Expression* connected(const ast::Expression* e) {
        const auto* out = e != nullptr ? e->as_if<ast::AssignmentExpression>() : nullptr;
        return out != nullptr ? &out->left() : e;
    }
    /// A connection as the source gives it. slang divides one among the
    /// instances of an array and among the signals behind one port; the parts
    /// that it selects have no syntax of their own. One instance of an array
    /// has only its own part.
    Row given(std::span<const ast::Expression* const> parts, Row scope, bool element = false) {
        std::vector<const ast::Expression*> pieces;
        const auto collect = [&](const auto& self, const ast::Expression& e) -> void {
            if (e.syntax == nullptr && !element) {
                if (const auto* one = e.as_if<ast::ElementSelectExpression>())
                    return self(self, one->value());
                if (const auto* some = e.as_if<ast::RangeSelectExpression>())
                    return self(self, some->value());
                if (const auto* several = e.as_if<ast::ConcatenationExpression>()) {
                    for (const auto* operand : several->operands())
                        self(self, *operand);
                    return;
                }
            }
            if (pieces.empty() || e.syntax == nullptr || pieces.back()->syntax != e.syntax)
                pieces.push_back(&e);
        };
        for (const auto* part : parts)
            if (part != nullptr) collect(collect, *connected(part));
        if (pieces.empty()) return kNoRow;
        if (pieces.size() == 1) return expression(*pieces.front(), scope);
        const auto at = pieces.front()->sourceRange.start();
        const auto row = operation(vpi::ConcatOp, nullptr, at, scope, pieces);
        std::int64_t width = 0;
        std::string written;
        for (const auto* piece : pieces) {
            width += piece->type->getBitWidth();
            written += (written.empty() ? "{" : ", ") + decompile(*piece);
        }
        number(row, vpi::Size, width);
        text(row, vpi::Decompile, written + "}");
        return row;
    }
    void ports(Row row, const ast::InstanceSymbol& symbol) {
        const auto* written = symbol.getSyntax();
        const auto* syntax =
            written != nullptr && written->kind == slang::syntax::SyntaxKind::HierarchicalInstance
                ? &written->as<slang::syntax::HierarchicalInstanceSyntax>()
                : nullptr;
        using S = slang::syntax::SyntaxKind;
        const bool named = syntax != nullptr && !syntax->connections.empty() &&
                           (syntax->connections[0]->kind == S::NamedPortConnection ||
                            syntax->connections[0]->kind == S::WildcardPortConnection);
        // kirimasim: unordered-ok looked up only
        std::unordered_map<const ast::Symbol*, const ast::PortConnection*> connections;
        for (const auto* connection : symbol.getPortConnections())
            connections.emplace(&connection->port, connection);
        std::set<const ast::Symbol*> inner;
        const auto declare = [&](const ast::Symbol* object, ast::ArgumentDirection direction) {
            if (object != nullptr && inner.insert(object).second)
                declaration(row, *object, direction);
        };
        std::int64_t index = 0;
        for (const auto* member : symbol.body.getPortList()) {
            const auto port = make(vpi::Port, member->location, row);
            link(row, 0, port);
            rows_[port].name = member->name;
            number(port, vpi::PortIndex, index++);
            if (explicitName(*member)) number(port, vpi::ExplicitName, 1);
            const auto found = connections.find(member);
            const auto* connection = found != connections.end() ? found->second : nullptr;
            const auto* outer = connection != nullptr ? connection->getExpression() : nullptr;
            // Without a list of declarations, those of what the port joins.
            const auto* joined = member->as_if<ast::PortSymbol>();
            const bool separate =
                joined != nullptr && !joined->isAnsiPort && joined->internalSymbol != nullptr;
            attributes(port, separate ? *joined->internalSymbol : *member, true);
            if (connection != nullptr) attributes(port, compilation_->getAttributes(*connection));
            // slang keeps none for a connection to nothing.
            if (outer == nullptr && named)
                for (const auto* one : syntax->connections)
                    if (const auto* given = one->as_if<slang::syntax::NamedPortConnectionSyntax>();
                        given != nullptr && given->name.valueText() == member->name)
                        attributes(port, ast::AttributeSymbol::fromSyntax(
                                             given->attributes, *symbol.getParentScope(), symbol));
            if (const auto* one = member->as_if<ast::PortSymbol>();
                one != nullptr && !one->isNullPort)
                link(port, vpi::Typespec, typespec(one->getType()));
            if (const auto* view = member->as_if<ast::InterfacePortSymbol>()) {
                number(port, vpi::PortType,
                       view->modport.empty() ? vpi::InterfacePort : vpi::ModportPort);
                number(port, vpi::Direction, vpi::Undefined);
                const auto low = reference(std::string(view->name), *view, view->location, row);
                text(low, vpi::FullName, view->getHierarchicalPath());
                link(low, 0, port);
                link(port, vpi::LowConn, low);
                references_.emplace(view, low);
                // 37.13, details 2 and 3.
                const auto inner = make(vpi::IODecl, view->location, row);
                rows_[inner].name = view->name;
                number(inner, vpi::Direction, vpi::Undefined);
                link(inner, vpi::Expr, low);
                link(low, 0, inner);
                link(row, 0, inner);
                if (connection == nullptr) continue;
                if (named) number(port, vpi::ConnByName, 1);
                const auto at = outer != nullptr ? outer->sourceRange.start() : symbol.location;
                // The interface port of the instance around is a reference itself.
                const auto* named =
                    outer != nullptr ? outer->as_if<ast::ArbitrarySymbolExpression>() : nullptr;
                const auto known =
                    named != nullptr && named->hierRef.path.size() == 1
                        ? references_.find(
                              named->hierRef.path.front().symbol->as_if<ast::InterfacePortSymbol>())
                        : references_.end();
                if (known != references_.end()) {
                    link(port, vpi::HighConn, known->second);
                    continue;
                }
                link(port, vpi::HighConn,
                     reference(outer != nullptr ? decompile(*outer) : std::string(view->name),
                               *view, at, rows_[row].scope));
                continue;
            }
            // Reflection has the direction and the size of an ordinary port.
            std::int64_t width = 0;
            const ast::Expression* omitted = nullptr;
            std::vector<const ast::Expression*> outers{outer};
            if (const auto* several = member->as_if<ast::MultiPortSymbol>()) {
                // 23.2.2.1: several names behind one port.
                number(port, vpi::Direction, directionNumber(several->direction));
                width = several->getType().getBitWidth();
                number(port, vpi::Size, width);
                number(port, vpi::Scalar, width == 1);
                number(port, vpi::Vector, width != 1);
                const auto joined = operation(vpi::ConcatOp, nullptr, several->location, row, {});
                number(joined, vpi::Size, width);
                std::string names;
                for (const auto* part : several->ports) {
                    const auto own = connections.find(part);
                    outers.push_back(own != connections.end() ? own->second->getExpression()
                                                              : nullptr);
                    const auto signal = inside(*part, row);
                    link(joined, vpi::Operand, signal);
                    if (signal == kNoRow) continue;
                    const auto& texts = rows_[signal].texts;
                    const auto select =
                        std::ranges::find(texts, vpi::Decompile, &sir::ModelText::property);
                    names += (names.empty() ? "{" : ", ") +
                             (select == texts.end() ? rows_[signal].name : select->value);
                    declare(portSymbol(*part), part->direction);
                }
                text(joined, vpi::Decompile, names + "}");
                link(port, vpi::LowConn, joined);
            } else {
                const auto& one = member->as<ast::PortSymbol>();
                omitted = one.getInitializer();
                if (one.isNullPort)
                    number(port, vpi::Size, 0);
                else {
                    width = one.getType().isIntegral() ? one.getType().getBitWidth() : 0;
                    const auto low = inside(one, row);
                    link(port, vpi::LowConn, low);
                    if (low != kNoRow && rows_[low].type == vpi::RefObj) link(low, 0, port);
                    // Reflection has the directions in which a value goes.
                    if (one.direction == ast::ArgumentDirection::Ref)
                        number(port, vpi::Direction, vpi::Ref);
                    declare(portSymbol(one), one.direction);
                }
            }
            if (width > 1) {
                const auto bit = make(vpi::PortBit, member->location, row);
                number(bit, vpi::Size, 1);
                number(bit, vpi::Scalar, 1);
                number(bit, vpi::Vector, 0);
                link(bit, vpi::Parent, port);
                link(port, vpi::Bit, bit);
                rows_[port].links.back().copies = static_cast<std::uint32_t>(width);
            }
            // 37.14, detail 10: a default is no connection.
            if (outer != nullptr && outer == omitted) continue;
            const auto high = given(outers, rows_[row].scope, !symbol.arrayPath.empty());
            if (high == kNoRow) continue;
            if (named) number(port, vpi::ConnByName, 1);
            link(port, vpi::HighConn, high);
        }
    }
    // Parameters (37.28).
    /// The bounds of the type of a parameter or a function, if it has some.
    void bounds(Row row, Row type) {
        if (type == kNoRow) return;
        for (const auto side : {vpi::LeftRange, vpi::RightRange}) {
            const auto& links = rows_[type].links;
            const auto found = std::ranges::find(links, side, &sir::ModelLink::relation);
            if (found != links.end()) link(row, side, sir::ModelLink(*found).rows.front());
        }
    }
    static bool implicitType(const slang::syntax::SyntaxNode* syntax) {
        return syntax != nullptr && syntax->kind == slang::syntax::SyntaxKind::ImplicitType &&
               syntax->as<slang::syntax::ImplicitTypeSyntax>().dimensions.empty();
    }
    void parameter(const ast::ParameterSymbol& symbol, Row scope) {
        const auto row = declared(symbol, vpi::Parameter);
        link(scope, 0, row);
        const auto& type = *symbol.getDeclaredType();
        // Detail 5: only a range that the declaration has.
        const bool open = implicitType(type.getTypeSyntax());
        if (!open) bounds(row, typespec(symbol.getType()));
        const auto* initial = defaultValue(symbol);
        if (initial != nullptr && !initial->bad())
            link(row, vpi::Expr, expression(*initial, scope));
    }
    /// 37.28, detail 3: the default is what the declaration says.
    static const ast::Expression* defaultValue(const ast::ParameterSymbol& symbol) {
        const bool open = implicitType(symbol.getDeclaredType()->getTypeSyntax());
        const auto* initial = symbol.getInitializer();
        const auto* written =
            symbol.defaultValSyntax != nullptr
                ? symbol.defaultValSyntax->as_if<slang::syntax::DeclaratorSyntax>()
                : nullptr;
        if (symbol.isOverridden() && written != nullptr) {
            initial = nullptr;
            if (written->initializer != nullptr) {
                const auto& syntax = *written->initializer->expr;
                const ast::ASTContext context(*symbol.getParentScope(),
                                              ast::LookupLocation::before(symbol));
                initial = open ? &ast::Expression::bind(syntax, context)
                               : &ast::Expression::bindRValue(symbol.getType(), syntax,
                                                              written->initializer->equals.range(),
                                                              context);
            }
        }
        return initial;
    }
    void parameter(const ast::TypeParameterSymbol& symbol, Row scope) {
        const auto row = declared(symbol, vpi::TypeParameter);
        rows_[row].scope = scope;
        link(scope, 0, row);
        number(row, vpi::LocalParam, symbol.isLocalParam());
        const auto type = typespec(symbol.targetType.getType());
        link(row, vpi::Typespec, type);
        const auto* written = symbol.defaultValSyntax != nullptr
                                  ? symbol.defaultValSyntax->as_if<slang::syntax::DataTypeSyntax>()
                                  : nullptr;
        if (written == nullptr) return;
        link(row, vpi::Expr,
             symbol.isOverridden()
                 ? typespec(symbol.getParentScope()->getCompilation().getType(
                       *written, ast::ASTContext(*symbol.getParentScope(),
                                                 ast::LookupLocation::before(symbol))))
                 : type);
    }
    /// The parameters that an instantiation gives values to.
    void assignedParameters(Row row, const ast::InstanceSymbol& symbol) {
        const auto* syntax = symbol.getSyntax();
        using S = slang::syntax::SyntaxKind;
        if (syntax == nullptr || syntax->kind != S::HierarchicalInstance ||
            syntax->parent == nullptr || syntax->parent->kind != S::HierarchyInstantiation)
            return;
        const auto* list =
            syntax->parent->as<slang::syntax::HierarchyInstantiationSyntax>().parameters;
        if (list == nullptr) return;
        const auto parameters = symbol.body.getParameters();
        std::size_t next = 0;
        for (const auto* given : list->parameters) {
            const auto* named = given->as_if<slang::syntax::NamedParamAssignmentSyntax>();
            const ast::ParameterSymbolBase* target = nullptr;
            if (named != nullptr) {
                if (named->expr == nullptr) continue;
                const auto found =
                    std::ranges::find_if(parameters, [&](const ast::ParameterSymbolBase* p) {
                        return p->symbol.name == named->name.valueText();
                    });
                if (found != parameters.end()) target = *found;
            } else {
                while (next < parameters.size() && parameters[next]->isLocalParam())
                    ++next;
                if (next < parameters.size()) target = parameters[next++];
            }
            if (target == nullptr) continue;
            const auto assign = make(vpi::ParamAssign, given->getFirstToken().location(), row);
            number(assign, vpi::ConnByName, named != nullptr);
            attributes(assign, target->symbol, true);
            link(row, 0, assign);
            if (const auto* type = target->symbol.as_if<ast::TypeParameterSymbol>()) {
                link(assign, vpi::Lhs, declared(*type, vpi::TypeParameter));
                link(assign, vpi::Rhs, typespec(type->targetType.getType()));
                continue;
            }
            const auto& value = target->symbol.as<ast::ParameterSymbol>();
            link(assign, vpi::Lhs, declared(value, vpi::Parameter));
            if (const auto* e = value.getInitializer(); e != nullptr && !e->bad())
                link(assign, vpi::Rhs, expression(*e, rows_[row].scope));
        }
    }
    void specparam(const ast::SpecparamSymbol& symbol, Row scope) {
        const auto row = within(symbol, scope, vpi::SpecParam);
        const auto& value = symbol.getValue();
        const auto& type = symbol.getType();
        if (value.isInteger() || value.isReal())
            rows_[row].value =
                l_.constantFrom(value, l_.typeOf(type, symbol.location), symbol.location)
                    .op.asConst();
        number(row, vpi::ConstType, value.isReal() ? vpi::RealConst : vpi::BinaryConst);
        link(scope, 0, row);
    }
    void defparam(const ast::DefParamSymbol& symbol, Row scope) {
        const auto* target = symbol.getTarget();
        if (target == nullptr) return;
        const auto row = make(vpi::DefParam, symbol.location, scope);
        link(row, vpi::Lhs, declared(*target, vpi::Parameter));
        link(row, vpi::Rhs, expression(symbol.getInitializer(), scope));
        link(scope, 0, row);
    }
    /// vpiFuncType of a function that gives a type, and of a call of it (37.41, 37.42).
    static int functionType(const ast::Type& type) {
        const auto& shape = type.getCanonicalType();
        const auto* whole = shape.as_if<ast::PredefinedIntegerType>();
        using I = ast::PredefinedIntegerType;
        return shape.isFloating()                                  ? vpi::RealFunc
               : whole != nullptr && whole->integerKind == I::Time ? vpi::TimeFunc
               : whole != nullptr &&
                       (whole->integerKind == I::Integer || whole->integerKind == I::Int)
                   ? vpi::IntFunc
               : !shape.isIntegral() ? vpi::OtherFunc
               : shape.isSigned()    ? vpi::SizedSignedFunc
                                     : vpi::SizedFunc;
    }
    /// What a function gives (37.41).
    void result(Row row, const ast::SubroutineSymbol& routine) {
        if (routine.subroutineKind == ast::SubroutineKind::Task) return;
        const auto& type = routine.getReturnType();
        const auto& shape = type.getCanonicalType();
        number(row, vpi::FuncType, functionType(type));
        number(row, vpi::Signed, shape.isIntegral() ? shape.isSigned() : shape.isFloating());
        if (shape.isIntegral() || shape.isVoid())
            number(row, vpi::Size, shape.isVoid() ? 0 : shape.getBitWidth());
        bounds(row, typespec(type));
        if (routine.returnValVar != nullptr)
            link(row, vpi::Return,
                 declared(*routine.returnValVar, typeOfVariable(routine.returnValVar->getType())));
        else if (!shape.isVoid()) {
            // Details 1 to 3: that of an import, which has no frame here.
            const auto given = make(typeOfVariable(type), routine.location, row);
            rows_[given].name = routine.name;
            text(given, vpi::FullName, l_.foreignPath(routine) + "." + std::string(routine.name));
            link(given, vpi::Typespec, typespec(type));
            shaped(given, type);
            link(row, vpi::Return, given);
        }
    }
    /// What the declarations of the foreign language interface say of a routine
    /// (37.41, details 6 to 10; 35.5.4, 35.7).
    void linkage(Row row, const ast::SubroutineSymbol& routine) {
        const auto tell = [&](vpi::N access, std::string_view version, std::string_view name) {
            number(row, vpi::AccessType, access);
            number(row, vpi::DPICStr, version == "DPI" ? vpi::DPI : vpi::DPIC);
            text(row, vpi::DPICIdentifier, std::string(name));
        };
        if (routine.flags.has(ast::MethodFlags::DPIImport)) {
            const auto& given = routine.getSyntax()->as<slang::syntax::DPIImportSyntax>();
            const auto name = given.c_identifier.valueText();
            tell(vpi::DPIImportAcc, given.specString.valueText(),
                 name.empty() ? routine.name : name);
            number(row, vpi::DPIPure, routine.flags.has(ast::MethodFlags::Pure));
            number(row, vpi::DPIContext, routine.flags.has(ast::MethodFlags::DPIContext));
        }
        if (const auto given = exports_.find(&routine); given != exports_.end())
            tell(vpi::DPIExportAcc, given->second->syntax->specString.valueText(),
                 given->second->cIdentifier);
    }
    /// 37.17: a variable, with the value that its declaration gives.
    void variable(const ast::VariableSymbol& symbol, Row scope) {
        const auto row = declared(symbol, typeOfVariable(symbol.getType()));
        if (symbol.flags.has(ast::VariableFlags::Const)) number(row, vpi::ConstantVariable, 1);
        if (const auto* initial = symbol.getInitializer())
            link(row, vpi::Expr, expression(*initial, scope));
    }
    /// 37.16: what a net was declared to be. The kernel knows the usual
    /// values, those of a wire without more.
    void net(const ast::NetSymbol& symbol, Row scope) {
        const auto* initial = symbol.getInitializer();
        const auto type = netNumber(symbol.netType.netKind);
        const auto charge = symbol.getChargeStrength();
        const auto strength = symbol.getDriveStrength();
        using Hint = ast::NetSymbol::ExpansionHint;
        const auto row = declared(symbol, vpi::Net);
        if (type != vpi::Wire) number(row, vpi::NetType, type);
        // No arrow leads there; the kernel tells such a net from a part of it.
        if (type == vpi::NettypeNet)
            link(row, vpi::NettypeDecl, declared(symbol.netType, vpi::NettypeDecl));
        if (symbol.isImplicit) {
            number(row, vpi::ImplicitDecl, 1);
            number(row, vpi::LineNo, 0);
        }
        if (symbol.expansionHint == Hint::Scalared) number(row, vpi::ExplicitScalared, 1);
        if (symbol.expansionHint == Hint::Vectored) number(row, vpi::ExplicitVectored, 1);
        if (type == vpi::TriReg)
            number(row, vpi::ChargeStrength,
                   charge == ast::ChargeStrength::Small   ? vpi::SmallCharge
                   : charge == ast::ChargeStrength::Large ? vpi::LargeCharge
                                                          : vpi::MediumCharge);
        delayed(row, symbol.getDelay(), scope);
        if (initial == nullptr) return;
        number(row, vpi::NetDeclAssign, 1);
        number(row, vpi::Strength0,
               strength.first ? strengthNumber(*strength.first) : vpi::N(vpi::StrongDrive));
        number(row, vpi::Strength1,
               strength.second ? strengthNumber(*strength.second) : vpi::N(vpi::StrongDrive));
        // 10.3.1: a net declaration may assign to its net.
        continuous(row, symbol.getType(), *initial, symbol.location, strength, symbol.getDelay(),
                   true, scope, symbol, nullptr);
    }
    static vpi::N netNumber(ast::NetType::NetKind kind) {
        using K = ast::NetType;
        switch (kind) {
            case K::WAnd: return vpi::Wand;
            case K::WOr: return vpi::Wor;
            case K::Tri: return vpi::Tri;
            case K::TriAnd: return vpi::TriAnd;
            case K::TriOr: return vpi::TriOr;
            case K::Tri0: return vpi::Tri0;
            case K::Tri1: return vpi::Tri1;
            case K::TriReg: return vpi::TriReg;
            case K::Supply0: return vpi::Supply0;
            case K::Supply1: return vpi::Supply1;
            case K::UWire: return vpi::Uwire;
            case K::Interconnect: return vpi::Interconnect;
            case K::UserDefined: return vpi::NettypeNet;
            case K::Wire:
            case K::Unknown: break;
        }
        return vpi::Wire;
    }
    Row instance(const ast::Symbol& symbol, Row scope) {
        const auto* child = symbol.as_if<ast::InstanceSymbol>();
        if (child == nullptr) return kNoRow;
        const auto row = declared(symbol, scopeType(symbol));
        rows_[row].scope = scope;
        definition(row, *child);
        assignedParameters(row, *child);
        ports(row, *child);
        defaults(row, child->body);
        const auto id = l_.instanceAround(child->body);
        const auto sites = id ? l_.codeSites_.find(*id) : l_.codeSites_.end();
        const auto* around =
            std::exchange(sites_, sites != l_.codeSites_.end() ? &sites->second : nullptr);
        members(child->body, row);
        sites_ = around;
        if (id) machines(row, child->body, *id);
        return row;
    }
    /// 40.5.2: the state machines of an instance, which are those of its coverage.
    void machines(Row row, const ast::InstanceBodySymbol& body, sir::InstanceId instance) {
        const auto* around = std::exchange(place_, &body);
        for (const auto& machine : l_.stateMachines(instance)) {
            if (!machine.reason.empty()) continue;
            const auto fsm = make(vpi::Fsm, machine.place, row);
            rows_[fsm].name = machine.name;
            text(fsm, vpi::FullName, rows_[row].declared + "." + machine.name);
            link(row, 0, fsm);
            link(fsm, vpi::FsmStateExpression,
                 stateExpression(machine, body.getCompilation(), row));
            for (std::size_t i = 0; i < machine.fsm.states.size(); ++i) {
                const auto state = make(vpi::FsmHandle, machine.place, row);
                rows_[state].value = machine.fsm.states[i];
                rows_[state].coverable = true;
                if (machine.point != UINT32_MAX)
                    rows_[state].point = machine.point + static_cast<std::uint32_t>(i);
                link(fsm, vpi::FsmStates, state);
            }
        }
        place_ = around;
    }
    /// What holds the state of a machine, as the source would write it.
    Row stateExpression(const Lowerer::StateMachine& machine, ast::Compilation& compilation,
                        Row scope) {
        const slang::SourceRange at(machine.place, machine.place);
        const auto bound = [&](std::int32_t n) -> const ast::Expression& {
            return *compilation.emplace<ast::IntegerLiteral>(
                compilation, compilation.getIntType(),
                slang::SVInt(32, static_cast<std::uint64_t>(static_cast<std::int64_t>(n)), true),
                true, at);
        };
        const auto vector = [&](slang::bitwidth_t width, bool four) -> const ast::Type& {
            return compilation.getType(width, four ? ast::IntegralFlags::FourState
                                                   : ast::IntegralFlags::TwoState);
        };
        std::vector<ast::Expression*> parts;
        slang::bitwidth_t width = 0;
        bool four = false;
        for (const auto* one : machine.registers) {
            ast::Expression* e = compilation.emplace<ast::NamedValueExpression>(*one, at);
            const bool known = one->getType().isFourState();
            if (machine.range) {
                const auto element =
                    one->getType().getBitWidth() / one->getType().getFixedRange().width();
                e = compilation.emplace<ast::RangeSelectExpression>(
                    ast::RangeSelectionKind::Simple,
                    vector(static_cast<slang::bitwidth_t>(machine.range->width() * element), known),
                    *e, bound(machine.range->left), bound(machine.range->right), at);
            }
            width += e->type->getBitWidth();
            four = four || known;
            parts.push_back(e);
        }
        if (parts.size() == 1) return expression(*parts.front(), scope);
        return expression(*compilation.emplace<ast::ConcatenationExpression>(
                              vector(width, four),
                              compilation.copyFrom(std::span<ast::Expression* const>(parts)), at),
                          scope);
    }
    void definition(Row row, const ast::InstanceSymbol& symbol) {
        definedAt(row, symbol.getDefinition().location);
        const auto& cell = symbol.getDefinition();
        // 22.8 and 22.9: the directives that were in force where it begins.
        number(row, vpi::DefNetType, defaultNet(cell.defaultNetType));
        using Drive = ast::UnconnectedDrive;
        number(row, vpi::UnconnDrive,
               cell.unconnectedDrive == Drive::Pull0   ? vpi::Pull0
               : cell.unconnectedDrive == Drive::Pull1 ? vpi::Pull1
                                                       : vpi::HighZ);
        // Annex E is not applied (O16), and an encrypted source not read.
        number(row, vpi::DefDelayMode, vpi::DelayModeNone);
        number(row, vpi::Protected, 0);
        // 33.7: the cell, its library and the configuration that chose it.
        text(row, vpi::Library, libraryOf(cell));
        text(row, vpi::Cell, std::string(cell.name));
        if (const auto* given = symbol.resolvedConfig)
            text(row, vpi::Config, libraryCell(given->useConfig));
    }
    static vpi::N defaultNet(const ast::NetType& type) {
        return type.netKind == ast::NetType::Unknown ? vpi::None : netNumber(type.netKind);
    }
    /// The clocking blocks and the condition that an instance uses where the
    /// source names none (14.12, 14.14, 16.15).
    void defaults(Row row, const ast::InstanceBodySymbol& body) {
        const auto& compilation = body.getCompilation();
        if (const auto* block = compilation.getDefaultClocking(body))
            link(row, vpi::DefaultClocking, declared(*block, vpi::ClockingBlock));
        if (const auto* disable = compilation.getDefaultDisable(body))
            link(row, vpi::DefaultDisableIff, expression(*disable, row));
        for (const ast::Scope* at = &body; at != nullptr;
             at = at->asSymbol().getHierarchicalParent())
            for (const auto& block : at->membersOfType<ast::ClockingBlockSymbol>())
                if (block.isGlobal) {
                    link(row, vpi::GlobalClocking, declared(block, vpi::ClockingBlock));
                    return;
                }
    }
    /// 37.48.
    void clocking(const ast::ClockingBlockSymbol& symbol, Row scope) {
        const auto row = within(symbol, scope, vpi::ClockingBlock);
        link(scope, 0, row);
        link(row, vpi::ClockingEvent, control(symbol.getEvent(), scope));
        skews(row, symbol.getDefaultInputSkew(), symbol.getDefaultOutputSkew(), scope);
        for (const auto& member : symbol.members()) {
            if (const auto* signal = member.as_if<ast::ClockVarSymbol>()) {
                const auto item = make(vpi::ClockingIODecl, signal->location, row);
                rows_[item].name = signal->name;
                number(item, vpi::Direction, directionNumber(signal->direction));
                skews(item, signal->inputSkew, signal->outputSkew, scope);
                if (const auto* joined = signal->getInitializer())
                    link(item, vpi::Expr, expression(*joined, scope));
                link(row, 0, item);
            } else
                (void)declares(member, row);
        }
    }
    void skews(Row row, const ast::ClockingSkew& input, const ast::ClockingSkew& output,
               Row scope) {
        const auto edge = [](ast::EdgeKind kind) {
            return kind == ast::EdgeKind::PosEdge     ? vpi::Posedge
                   : kind == ast::EdgeKind::NegEdge   ? vpi::Negedge
                   : kind == ast::EdgeKind::BothEdges ? vpi::AnyEdge
                                                      : vpi::NoEdge;
        };
        if (input.delay != nullptr) link(row, vpi::InputSkew, control(*input.delay, scope));
        if (output.delay != nullptr) link(row, vpi::OutputSkew, control(*output.delay, scope));
        number(row, vpi::InputEdge, edge(input.edge));
        number(row, vpi::OutputEdge, edge(output.edge));
    }
    /// 37.7, 37.13.
    void modport(const ast::ModportSymbol& symbol, Row scope) {
        const auto row = within(symbol, scope, vpi::Modport);
        for (const auto& port : symbol.membersOfType<ast::ModportPortSymbol>()) {
            const auto item = make(vpi::IODecl, port.location, row);
            rows_[item].name = port.name;
            number(item, vpi::Direction, directionNumber(port.direction));
            link(item, vpi::Typespec, typespec(port.getType()));
            if (port.explicitConnection != nullptr)
                link(item, vpi::Expr, expression(*port.explicitConnection, scope));
            else if (port.internalSymbol != nullptr)
                link(item, vpi::Expr,
                     declared(*port.internalSymbol, typeOfValue(*port.internalSymbol)));
            link(row, 0, item);
        }
        link(scope, 0, row);
    }
    /// 37.8: what an interface declares of a task or function that modules
    /// define, with every definition (detail 1).
    void interfaceRoutine(const ast::MethodPrototypeSymbol& prototype, Row scope) {
        const auto* method = prototype.getSubroutine();
        if (method == nullptr || !isExternMethod(*method)) return;
        const auto row = make(vpi::InterfaceTfDecl, prototype.location, scope);
        number(row, vpi::AccessType, isBroadcast(*method) ? vpi::ForkJoinAcc : vpi::ExternAcc);
        for (const auto* definition : definitionsOf(*method))
            link(row, 0, declared(*definition, scopeType(*definition)));
        link(scope, 0, row);
    }
    /// 37.76: one statement for each name but the last, which is its other side.
    void alias(const ast::NetAliasSymbol& symbol, Row scope) {
        const auto nets = symbol.getNetReferences();
        for (std::size_t i = 0; i + 1 < nets.size(); ++i) {
            const auto row = make(vpi::AliasStmt, symbol.location, scope);
            link(row, vpi::Lhs, expression(*nets[i], scope));
            link(row, vpi::Rhs, expression(*nets.back(), scope));
            link(scope, 0, row);
        }
    }
    // Generates (37.85).
    void generateBlock(const ast::GenerateBlockSymbol& block, Row scope) {
        const auto row = within(block, scope);
        number(row, vpi::ArrayMember, 0);
        number(row, vpi::Array, 0);
        number(row, vpi::ImplicitDecl, block.isUnnamed);
        members(block, row);
    }
    void generateArray(const ast::GenerateBlockArraySymbol& array, Row scope) {
        const auto row = within(array, scope, vpi::GenScopeArray);
        if (rows_[row].name.empty()) rows_[row].name = array.getExternalName();
        const auto variable = generateVariable(array, scope);
        link(row, 0, variable);
        std::int64_t size = 0;
        for (const auto* block : array.entries) {
            if (block->isUninstantiated) continue;
            ++size;
            const auto element = within(*block, scope);
            number(element, vpi::ArrayMember, 1);
            number(element, vpi::Array, 1);
            number(element, vpi::ImplicitDecl, array.isUnnamed);
            link(element, 0, row);
            if (const auto* index = block->getArrayIndex())
                if (const auto value = index->as<std::int32_t>())
                    link(element, vpi::IndexR, integer(*value, block->location, scope));
            members(*block, element);
        }
        number(row, vpi::Size, size);
        if (variable != kNoRow) link(variable, 0, row);
    }
    /// The genvar of a loop: one that a declaration gives, which several loops
    /// can share, or that of the loop alone (27.4).
    Row generateVariable(const ast::GenerateBlockArraySymbol& array, Row scope) {
        const auto* syntax = array.getSyntax();
        if (syntax == nullptr || syntax->kind != slang::syntax::SyntaxKind::LoopGenerate)
            return kNoRow;
        const auto name = syntax->as<slang::syntax::LoopGenerateSyntax>().identifier.valueText();
        for (const ast::Scope* at = &array; at != nullptr; at = at->asSymbol().getParentScope()) {
            const auto* found = at->find(name);
            if (found == nullptr || found->kind != ast::SymbolKind::Genvar) continue;
            const auto [known, added] = symbols_.try_emplace(found, kNoRow);
            if (!added) return known->second;
            const auto row = make(vpi::GenVar, found->location, scope);
            symbols_[found] = row;
            rows_[row].name = name;
            const auto* owner = at == &array ? array.getParentScope() : at;
            const auto around = owner->asSymbol().getHierarchicalPath();
            text(row, vpi::FullName, around + "." + std::string(name));
            return row;
        }
        return kNoRow;
    }
    // Classes (37.31, 37.32, 37.34, 37.38).
    /// The definition of a class, one for all its specializations; none of a
    /// class that the language has built in.
    /// A class in one with parameters has one definition as well.
    std::string classPath(const ast::Symbol& symbol) {
        const auto* around = classAround(symbol);
        return around != nullptr && around->genericClass != nullptr
                   ? classPath(*around->genericClass) + "::" + std::string(symbol.name)
                   : l_.foreignPath(symbol);
    }
    Row classRow(const ast::Symbol& symbol) {
        if (const auto* type = symbol.as_if<ast::ClassType>();
            type != nullptr && type->genericClass != nullptr)
            return classRow(*type->genericClass);
        if (symbol.getSyntax() == nullptr) return kNoRow;
        const auto rows = rows_.size();
        const auto row = declared(classPath(symbol), vpi::ClassDefn, symbol.location);
        if (rows_.size() != rows) {
            rows_[row].name = symbol.name;
            definitions_.emplace_back(&symbol, row);
            attributes(row, symbol);
            // A class holds it by its definition, not by a specialization.
            const auto* around = classAround(symbol);
            const auto scope = around != nullptr ? classRow(*around) : holder(symbol);
            rows_[row].scope = scope;
        }
        return row;
    }
    void classTypespec(Row row, const ast::ClassType& type) {
        const auto definition = classRow(type);
        number(row, vpi::ClassKind,
               definition != kNoRow       ? vpi::UserDefinedClass
               : type.name == "mailbox"   ? vpi::MailboxClass
               : type.name == "semaphore" ? vpi::SemaphoreClass
               : type.name == "process"   ? vpi::ProcessClass
                                          : vpi::Undefined);
        number(row, vpi::Automatic, 1);
        link(row, vpi::ClassDefn, definition);
    }
    /// The type that a type parameter has, also when another parameter gives it.
    static const ast::Type& valueOf(const ast::TypeParameterSymbol& symbol) {
        const auto& type = symbol.targetType.getType();
        const auto* parameter = namedParameter(type);
        return parameter != nullptr ? valueOf(*parameter) : type;
    }
    /// 37.32, detail 4.
    static std::string specializedName(const ast::ClassType& type) {
        std::string name(type.name);
        for (const auto* symbol : type.genericParameters) {
            const auto* value = symbol->as_if<ast::ParameterSymbol>();
            const auto* given = symbol->as_if<ast::TypeParameterSymbol>();
            name += symbol == type.genericParameters.front() ? "#(" : ",";
            name += value != nullptr   ? value->getValue().toString()
                    : given != nullptr ? valueOf(*given).toString()
                                       : std::string{};
        }
        return type.genericParameters.empty() ? name : name + ")";
    }
    /// The type that a declaration gives. 37.32, detail 1: a class in the
    /// definition of a class is what the source says there, and elsewhere the
    /// specialization, also when a typedef names it.
    Row declaredType(const ast::ValueSymbol& symbol) {
        const auto& type = symbol.getType();
        const auto* parameter = namedParameter(type);
        if (!type.isClass() || (parameter != nullptr && unresolved(*parameter)))
            return typespec(type);
        if (definition_ == nullptr || classAround(symbol) != definition_)
            return typespec(type.getCanonicalType());
        return classAsWritten(type, symbol.getDeclaredType()->getTypeSyntax(),
                              *symbol.getParentScope());
    }
    Row classAsWritten(const ast::Type& type, const slang::syntax::SyntaxNode* syntax,
                       const ast::Scope& scope) {
        if (const auto* named = type.as_if<ast::TypeAliasType>();
            named != nullptr && named->getSyntax() != nullptr)
            return classAsWritten(named->targetType.getType(), named->targetType.getTypeSyntax(),
                                  *named->getParentScope());
        const auto& target = type.getCanonicalType().as<ast::ClassType>();
        // One object is both when the class has no parameters.
        if (target.genericClass == nullptr) return typespec(target);
        const auto at = syntax != nullptr ? syntax->getFirstToken().location() : target.location;
        const auto row = make(vpi::ClassTypespec, at, defined_.at(definition_));
        rows_[row].name = target.name;
        classTypespec(row, target);
        assignedIn(row, syntax, scope, target);
        return row;
    }
    /// 37.32, detail 3: what the source gives the parameters of a class, or
    /// else their defaults.
    void assignedIn(Row row, const slang::syntax::SyntaxNode* syntax, const ast::Scope& scope,
                    const ast::ClassType& target) {
        namespace X = slang::syntax;
        if (const auto* named = syntax != nullptr ? syntax->as_if<X::NamedTypeSyntax>() : nullptr)
            syntax = named->name;
        while (syntax != nullptr && syntax->kind == X::SyntaxKind::ScopedName)
            syntax = syntax->as<X::ScopedNameSyntax>().right;
        const auto* name = syntax != nullptr ? syntax->as_if<X::ClassNameSyntax>() : nullptr;
        std::size_t place = 0;
        for (const auto* symbol : target.genericParameters) {
            const auto* type = symbol->as_if<ast::TypeParameterSymbol>();
            const auto* value = symbol->as_if<ast::ParameterSymbol>();
            if (type != nullptr ? type->isLocalParam() : value == nullptr || value->isLocalParam())
                continue;
            const X::ExpressionSyntax* given = nullptr;
            bool byName = false;
            if (name != nullptr) {
                std::size_t at = 0;
                for (const auto* one : name->parameters->parameters) {
                    if (const auto* pair = one->as_if<X::NamedParamAssignmentSyntax>()) {
                        byName = true;
                        if (pair->name.valueText() == symbol->name) given = pair->expr;
                    } else if (at++ == place)
                        given = one->as<X::OrderedParamAssignmentSyntax>().expr;
                }
            }
            ++place;
            // A mailbox without a type has no parameter to give (15.4.9).
            if (given == nullptr && target.getSyntax() == nullptr) continue;
            const auto assign = assignedParameter(row, *symbol, byName);
            if (type != nullptr) {
                link(assign, vpi::Rhs, typespec(type->targetType.getType()));
                continue;
            }
            const auto* e = given != nullptr
                                ? &ast::Expression::bind(
                                      *given, ast::ASTContext(scope, ast::LookupLocation::max))
                                : defaultValue(*value);
            if (e != nullptr && !e->bad()) link(assign, vpi::Rhs, expression(*e, rows_[row].scope));
        }
    }
    Row assignedParameter(Row row, const ast::Symbol& symbol, bool byName) {
        const auto assign = make(vpi::ParamAssign, symbol.location, row);
        number(assign, vpi::ConnByName, byName);
        attributes(assign, symbol, true);
        link(row, 0, assign);
        link(assign, vpi::ClassTypespec, row);
        link(assign, vpi::Lhs,
             declared(symbol, symbol.kind == ast::SymbolKind::Parameter ? vpi::Parameter
                                                                        : vpi::TypeParameter));
        return assign;
    }
    /// Which fields and constraint blocks of the objects of a class its rows
    /// are (37.33).
    void classes() {
        const auto rowOf = [&](const ast::Symbol& member) {
            const auto known = symbols_.find(&member);
            return known == symbols_.end() ? kNoRow : known->second;
        };
        std::map<std::uint32_t, std::vector<sir::ModelMember>> constraints;
        for (const auto* type : l_.classTypes_)
            for (const auto& member : type->members())
                if (const auto* block = member.as_if<ast::ConstraintBlockSymbol>())
                    // The mode of one that overrides another is that one's (18.9).
                    if (const auto mode = l_.constraintBlocks_.find(&firstDeclaration(*block));
                        mode != l_.constraintBlocks_.end() && rowOf(*block) != kNoRow)
                        constraints[mode->second.first.index()].push_back(
                            {rowOf(*block), mode->second.second});
        for (std::uint32_t id = 0; id < l_.classTypes_.size(); ++id) {
            const auto* type = l_.classTypes_[id];
            const auto known = types_.find(type);
            if (known == types_.end()) continue;
            sir::ModelClass one{sir::ClassId{id}, known->second, {}, {}};
            for (const auto& member : type->members()) {
                const auto* property = member.as_if<ast::ClassPropertySymbol>();
                const auto row = property != nullptr ? rowOf(member) : kNoRow;
                const auto field = l_.classFields_.find(property);
                // An unpacked structure has a field for each member instead.
                if (row == kNoRow || field == l_.classFields_.end() ||
                    inLeaves(property->getType()))
                    continue;
                one.fields.emplace_back(row, field->second.index);
            }
            // A mailbox has its messages in a queue that the source does not
            // name, which those of an unpacked structure have for each member.
            if (const auto* element = mailboxElement(*type);
                element != nullptr && l_.design_.classes[id].fields.size() == 1) {
                const auto queue = make(vpi::RegArray, type->location, known->second);
                const auto shape = make(vpi::ArrayTypespec, type->location, kNoRow);
                number(queue, vpi::Automatic, 1);
                number(shape, vpi::ArrayType, vpi::QueueArray);
                link(shape, vpi::ElemTypespec, typespec(*element));
                link(queue, vpi::Typespec, shape);
                link(known->second, vpi::Messages, queue);
                one.fields.emplace_back(queue, 0);
            }
            if (const auto held = constraints.find(id); held != constraints.end())
                one.constraints = held->second;
            l_.design_.modelClasses.push_back(std::move(one));
        }
    }
    static const ast::ClassType* baseOf(const ast::ClassType& type) {
        const auto* base = type.getBaseClass();
        return base != nullptr ? base->getCanonicalType().as_if<ast::ClassType>() : nullptr;
    }
    /// 37.32: a class with all its parameters known.
    void specialization(const ast::ClassType& type, Row row) {
        if (const auto* base = baseOf(type)) link(row, vpi::Extends, typespec(*base));
        if (type.getSyntax() == nullptr) return;
        for (const auto* symbol : type.genericParameters) {
            const auto assign = assignedParameter(row, *symbol, false);
            const auto* given = symbol->as_if<ast::TypeParameterSymbol>();
            link(assign, vpi::Rhs,
                 given != nullptr ? typespec(given->targetType.getType())
                                  : declared(*symbol, vpi::Parameter));
        }
        classMembers(type, row);
    }
    /// 37.31: a class as the source defines it. One with parameters is
    /// described by its default specialization, or by one that the design has.
    void classDefinition(const ast::Symbol& symbol, Row row) {
        const auto* type = symbol.as_if<ast::ClassType>();
        if (type != nullptr)
            (void)typespec(*type);
        else {
            const auto& generic = symbol.as<ast::GenericClassDefSymbol>();
            std::map<std::string, const ast::ClassType*> all;
            for (const auto* one : generic.specializations())
                if (const auto* made = one->as_if<ast::ClassType>())
                    all.emplace(specializedName(*made), made);
            for (const auto& [name, made] : all)
                link(row, vpi::ClassTypespec, typespec(*made));
            const auto* usual = generic.getDefaultSpecialization(*generic.getParentScope());
            type = usual != nullptr ? usual->as_if<ast::ClassType>() : nullptr;
            if (type == nullptr)
                type = all.empty() ? generic.getInvalidSpecialization().as_if<ast::ClassType>()
                                   : all.begin()->second;
            if (type == nullptr) return;
        }
        definition_ = type;
        defined_.clear();
        openTypes_.clear();
        defined_.emplace(type, row);
        number(row, vpi::Virtual, type->isAbstract);
        number(row, vpi::Automatic, 1);
        const auto& syntax = type->getSyntax()->as<slang::syntax::ClassDeclarationSyntax>();
        if (const auto* base = baseOf(*type); base != nullptr && syntax.extendsClause != nullptr) {
            const auto extends =
                make(vpi::Extends, syntax.extendsClause->getFirstToken().location(), row);
            link(row, 0, extends);
            link(extends, vpi::ClassTypespec,
                 classAsWritten(*base, syntax.extendsClause->baseName, *type));
            // Detail 6.
            const auto* made = type->getBaseConstructorCall();
            if (const auto* object =
                    made != nullptr ? made->as_if<ast::NewClassExpression>() : nullptr)
                made = object->constructorCall();
            if (const auto* call = made != nullptr ? made->as_if<ast::CallExpression>() : nullptr)
                for (const auto* argument : call->arguments())
                    link(extends, vpi::Argument, expression(*argument, row));
            if (const auto from = classRow(*base); from != kNoRow)
                link(from, vpi::DerivedClasses, row);
        }
        classMembers(*type, row);
        definition_ = nullptr;
    }
    static vpi::N visibilityNumber(ast::Visibility visibility) {
        return visibility == ast::Visibility::Local       ? vpi::LocalVis
               : visibility == ast::Visibility::Protected ? vpi::ProtectedVis
                                                          : vpi::PublicVis;
    }
    void classMembers(const ast::ClassType& type, Row scope) {
        using K = ast::SymbolKind;
        for (const auto& item : type.members()) {
            switch (item.kind) {
                case K::ClassProperty: property(item.as<ast::ClassPropertySymbol>(), scope); break;
                case K::Subroutine: method(item.as<ast::SubroutineSymbol>(), scope, false); break;
                case K::MethodPrototype:
                    if (const auto& prototype = item.as<ast::MethodPrototypeSymbol>();
                        const auto* made = prototype.getSubroutine())
                        method(*made, scope, !prototype.flags.has(ast::MethodFlags::Pure));
                    break;
                case K::ConstraintBlock:
                    constraint(item.as<ast::ConstraintBlockSymbol>(), scope);
                    break;
                case K::Parameter:
                case K::TypeParameter: {
                    (void)declares(item, scope);
                    const auto* value = item.as_if<ast::ParameterSymbol>();
                    const auto row =
                        declared(item, value != nullptr ? vpi::Parameter : vpi::TypeParameter);
                    rows_[row].scope = scope;
                    if (value == nullptr) break;
                    number(row, vpi::LocalParam, value->isLocalParam());
                    if (definition_ == nullptr) valued(row, *value);
                    break;
                }
                case K::TypeAlias: {
                    const auto& named = item.as<ast::TypeAliasType>();
                    const auto* target = named.getCanonicalType().as_if<ast::ClassType>();
                    if (definition_ == nullptr || target == nullptr) {
                        (void)declares(item, scope);
                        break;
                    }
                    const auto row = classAsWritten(named, nullptr, type);
                    link(scope, vpi::Typedef,
                         target->genericClass != nullptr ? row : typespec(named));
                    if (target->genericClass != nullptr) rows_[row].name = named.name;
                    break;
                }
                // 37.32 gives a specialization no classes of its own.
                case K::ClassType:
                case K::GenericClassDef:
                    if (definition_ == nullptr) {
                        // Yet each of them has its own of a class inside.
                        if (const auto* inner = item.as_if<ast::ClassType>())
                            (void)typespec(*inner);
                        break;
                    }
                    (void)declares(item, scope);
                    link(scope, vpi::InternalScope, classRow(item));
                    break;
                default: (void)declares(item, scope); break;
            }
        }
    }
    void valued(Row row, const ast::ParameterSymbol& symbol) {
        const auto& value = symbol.getValue();
        const auto& type = symbol.getType();
        if (type.isIntegral() || type.isFloating() || type.isString())
            rows_[row].value =
                l_.constantFrom(value, l_.typeOf(type, symbol.location), symbol.location)
                    .op.asConst();
    }
    void property(const ast::ClassPropertySymbol& symbol, Row scope) {
        if (symbol.flags.has(ast::VariableFlags::CompilerGenerated)) return;
        const auto& type = symbol.getType();
        const auto row = within(symbol, scope, typeOfVariable(type));
        const bool fixed = symbol.lifetime == ast::VariableLifetime::Static;
        number(row, vpi::Visibility, visibilityNumber(symbol.visibility));
        number(row, vpi::RandType,
               symbol.randMode == ast::RandMode::Rand    ? vpi::Rand
               : symbol.randMode == ast::RandMode::RandC ? vpi::RandC
                                                         : vpi::NotRand);
        number(row, vpi::Automatic, !fixed);
        if (symbol.flags.has(ast::VariableFlags::Const)) number(row, vpi::ConstantVariable, 1);
        if (const auto* initial = symbol.getInitializer())
            link(row, vpi::Expr, expression(*initial, scope));
        link(scope, 0, row);
        // 37.32, detail 11.
        elements(row, type.getCanonicalType(), scope,
                 [&](Row element) { link(scope, vpi::VirtualInterfaceVar, element); });
    }
    /// The virtual interfaces of a variable: itself or its elements.
    void elements(Row row, const ast::Type& type, Row scope, auto&& use) {
        if (type.isVirtualInterface()) return use(row);
        const auto* array = type.as_if<ast::FixedSizeUnpackedArrayType>();
        if (array == nullptr) return;
        const auto* leaf = &type;
        while (leaf->kind == ast::SymbolKind::FixedSizeUnpackedArrayType)
            leaf = &leaf->getArrayElementType()->getCanonicalType();
        if (!leaf->isVirtualInterface()) return;
        const auto& inner = array->elementType.getCanonicalType();
        const int step = array->range.left <= array->range.right ? 1 : -1;
        for (auto i = array->range.left;; i += step) {
            const auto element =
                make(typeOfVariable(inner), l_.sm_.getFullyExpandedLoc(type.location), scope);
            rows_[element].location = rows_[row].location;
            rows_[element].name = rows_[row].name + "[" + std::to_string(i) + "]";
            link(element, vpi::Parent, row);
            link(element, vpi::IndexR, integer(i, slang::SourceLocation(), scope));
            link(element, vpi::Typespec, typespec(array->elementType));
            elements(element, inner, scope, use);
            if (i == array->range.right) break;
        }
    }
    void method(const ast::SubroutineSymbol& symbol, Row scope, bool outside) {
        // Detail 1: not those that the class has without a declaration.
        if (symbol.getSyntax() == nullptr || symbol.flags.has(ast::MethodFlags::BuiltIn)) return;
        const auto row = within(symbol, scope);
        number(row, vpi::Method, 1);
        number(row, vpi::Visibility, visibilityNumber(symbol.visibility));
        number(row, vpi::Virtual, symbol.isVirtual());
        number(row, vpi::Automatic, 1);
        number(row, vpi::AccessType, outside ? vpi::ExternAcc : 0);
        link(scope, vpi::Methods, row);
        link(scope, vpi::InternalScope, row);
        link(scope, 0, row);
        if (!symbol.flags.has(ast::MethodFlags::Constructor)) result(row, symbol);
        for (const auto* argument : symbol.getArguments())
            declaration(row, *argument, argument->direction);
        if (symbol.flags.has(ast::MethodFlags::Pure | ast::MethodFlags::DPIImport)) return;
        const auto* type = classAround(symbol);
        const auto definition = type != nullptr ? classRow(*type) : kNoRow;
        if (definition == kNoRow) return;
        auto& known = methods_[{definition, symbol.name}];
        if (definition_ == nullptr) {
            known.made.emplace_back(row, &symbol);
            return;
        }
        const auto* around = std::exchange(place_, &symbol);
        method_ = &known;
        places(row, symbol, Part::Scope);
        known.body = routineBody(symbol, row);
        link(row, 0, known.body);
        method_ = nullptr;
        place_ = around;
    }
    static std::size_t statementsIn(const ast::Statement& s) {
        if (s.kind == ast::StatementKind::VariableDeclaration) return 0;
        const auto* parts = s.as_if<ast::StatementList>();
        if (parts == nullptr) return 1;
        std::size_t count = 0;
        for (const auto* part : parts->list)
            count += statementsIn(*part);
        return count;
    }
    /// What a routine declares, and its statement. 37.12, detail 5: several
    /// make an unnamed begin. Its row comes before theirs, as it executes first.
    Row routineBody(const ast::SubroutineSymbol& routine, Row row) {
        for (const auto& item : routine.members())
            (void)declares(item, row);
        imports(routine, row);
        const bool several = statementsIn(routine.getBody()) > 1;
        auto made = several ? make(vpi::Begin, routine.location, row) : kNoRow;
        if (several && method_ != nullptr)
            method_->parts.emplace_back(made, sourceOf(routine), Part::Statement);
        else if (several)
            places(made, routine.getBody());
        each(routine.getBody(), row, [&](Row part) {
            if (several)
                link(made, 0, part);
            else
                made = part;
        });
        return made;
    }
    void constraint(const ast::ConstraintBlockSymbol& symbol, Row scope) {
        const auto row = within(symbol, scope, vpi::Constraint);
        using F = ast::ConstraintBlockFlags;
        number(row, vpi::Virtual, symbol.flags.has(F::Pure));
        number(row, vpi::Automatic, !symbol.flags.has(F::Static));
        number(row, vpi::AllocScheme, vpi::OtherScheme);
        number(row, vpi::AccessType,
               !symbol.flags.has(F::Pure) && symbol.flags.has(F::Extern | F::ExplicitExtern)
                   ? vpi::ExternAcc
                   : 0);
        link(scope, 0, row);
        constraints(row, vpi::ConstraintItem, symbol.getConstraints(), scope);
    }
    void constraints(Row row, vpi::N relation, const ast::Constraint& given, Row scope) {
        if (const auto* list = given.as_if<ast::ConstraintList>())
            for (const auto* one : list->list)
                constraints(row, relation, *one, scope);
        else
            link(row, relation, constraintRow(given, scope));
    }
    Row constraintRow(const ast::Constraint& given, Row scope) {
        const auto at = given.syntax != nullptr ? given.syntax->getFirstToken().location()
                                                : slang::SourceLocation();
        using C = ast::ConstraintKind;
        switch (given.kind) {
            case C::Expression: {
                const auto& item = given.as<ast::ExpressionConstraint>();
                const auto* weighted = item.expr.as_if<ast::DistExpression>();
                const auto row = weighted != nullptr ? distribution(*weighted, scope)
                                                     : expression(item.expr, scope);
                if (row != kNoRow && item.isSoft) number(row, vpi::Soft, 1);
                return row;
            }
            case C::Implication: {
                const auto& item = given.as<ast::ImplicationConstraint>();
                const auto row = make(vpi::Implication, at, scope);
                link(row, vpi::ConditionR, expression(item.predicate, scope));
                constraints(row, vpi::ConstraintExpr, item.body, scope);
                return row;
            }
            case C::Conditional: {
                const auto& item = given.as<ast::ConditionalConstraint>();
                const auto row =
                    make(item.elseBody != nullptr ? vpi::ConstrIfElse : vpi::ConstrIf, at, scope);
                link(row, vpi::ConditionR, expression(item.predicate, scope));
                constraints(row, vpi::ConstraintExpr, item.ifBody, scope);
                if (item.elseBody != nullptr)
                    constraints(row, vpi::ElseConst, *item.elseBody, scope);
                return row;
            }
            case C::Foreach: {
                const auto& loop = given.as<ast::ForeachConstraint>();
                const auto row = make(vpi::ConstrForEach, at, scope);
                loopHeader(row, loop.arrayRef, loop.loopDims, at, scope);
                constraints(row, vpi::ConstraintExpr, loop.body, row);
                return row;
            }
            case C::DisableSoft: {
                const auto row = make(vpi::SoftDisable, at, scope);
                link(row, vpi::Expr,
                     expression(given.as<ast::DisableSoftConstraint>().target, scope));
                return row;
            }
            case C::SolveBefore: {
                const auto& order = given.as<ast::SolveBeforeConstraint>();
                const auto row = make(vpi::ConstraintOrdering, at, scope);
                for (const auto* e : order.solve)
                    link(row, vpi::SolveBefore, expression(*e, scope));
                for (const auto* e : order.after)
                    link(row, vpi::SolveAfter, expression(*e, scope));
                return row;
            }
            // Clause 37 has no object for a uniqueness constraint.
            default: return kNoRow;
        }
    }
    Row distribution(const ast::DistExpression& e, Row scope) {
        const auto at = e.sourceRange.start();
        const auto row = make(vpi::Distribution, at, scope);
        link(row, vpi::Expr, expression(e.left(), scope));
        const auto item = [&](const ast::Expression* value,
                              const ast::DistExpression::DistWeight* weight) {
            const auto start = value != nullptr ? value->sourceRange.start() : at;
            const auto one = make(vpi::DistItem, start, scope);
            link(row, 0, one);
            link(one, vpi::Distribution, row);
            if (value != nullptr) link(one, vpi::ValueRange, expression(*value, scope));
            // 18.5.3: without a weight it is := 1.
            const bool each =
                weight == nullptr || weight->kind == ast::DistExpression::DistWeight::PerValue;
            number(one, vpi::DistType, each ? vpi::EqualDist : vpi::DivDist);
            link(one, vpi::Weight,
                 weight != nullptr ? expression(*weight->expr, scope) : integer(1, start, scope));
        };
        for (const auto& one : e.items())
            item(&one.value, one.weight ? &*one.weight : nullptr);
        if (const auto* rest = e.defaultWeight()) item(nullptr, rest);
        return row;
    }
    /// The array of a foreach and its variables, a skipped one as no operand.
    void loopHeader(Row row, const ast::Expression& array,
                    std::span<const ast::ForeachLoopStatement::LoopDim> dims,
                    slang::SourceLocation at, Row scope) {
        link(row, 0, expression(array, scope));
        for (const auto& dim : dims)
            link(row, vpi::LoopVars,
                 dim.loopVar != nullptr ? local(*dim.loopVar, row)
                                        : operation(vpi::NullOp, nullptr, at, scope, {}));
    }
    void members(const ast::Scope& owner, Row scope) {
        using K = ast::SymbolKind;
        const auto* around = std::exchange(place_, &owner);
        imports(owner, scope);
        for (const auto& member : owner.members()) {
            switch (member.kind) {
                case K::Instance: (void)instance(member, scope); break;
                case K::InstanceArray:
                    instanceArray(member.as<ast::InstanceArraySymbol>(), scope);
                    break;
                case K::PrimitiveInstance:
                    link(scope, 0, primitive(member.as<ast::PrimitiveInstanceSymbol>(), scope));
                    break;
                case K::GenerateBlock:
                    if (const auto& block = member.as<ast::GenerateBlockSymbol>();
                        !block.isUninstantiated)
                        generateBlock(block, scope);
                    break;
                case K::GenerateBlockArray:
                    generateArray(member.as<ast::GenerateBlockArraySymbol>(), scope);
                    break;
                case K::ClockingBlock:
                    clocking(member.as<ast::ClockingBlockSymbol>(), scope);
                    break;
                case K::Modport: modport(member.as<ast::ModportSymbol>(), scope); break;
                case K::NetAlias: alias(member.as<ast::NetAliasSymbol>(), scope); break;
                case K::Specparam: specparam(member.as<ast::SpecparamSymbol>(), scope); break;
                case K::SpecifyBlock:
                    for (const auto& one :
                         member.as<ast::Scope>().membersOfType<ast::SpecparamSymbol>())
                        specparam(one, scope);
                    for (const auto& path :
                         member.as<ast::Scope>().membersOfType<ast::TimingPathSymbol>())
                        modulePath(path, scope);
                    for (const auto& check :
                         member.as<ast::Scope>().membersOfType<ast::SystemTimingCheckSymbol>())
                        timingCheck(check, scope);
                    break;
                case K::Net: net(member.as<ast::NetSymbol>(), scope); break;
                case K::DefParam: defparam(member.as<ast::DefParamSymbol>(), scope); break;
                case K::Variable: variable(member.as<ast::VariableSymbol>(), scope); break;
                case K::ContinuousAssign: {
                    const auto& assign = member.as<ast::ContinuousAssignSymbol>();
                    if (const auto* e = assign.getAssignment().as_if<ast::AssignmentExpression>())
                        continuous(expression(e->left(), scope), *e->left().type, e->right(),
                                   assign.location, assign.getDriveStrength(), assign.getDelay(),
                                   false, scope, assign, &e->left());
                    break;
                }
                case K::ProceduralBlock: {
                    const auto& block = member.as<ast::ProceduralBlockSymbol>();
                    if (block.isFromAssertion) {
                        // An assertion of a module has no process there, so
                        // that none executes it as a statement.
                        each(block.getBody(), scope, [&](Row row) {
                            rows_[row].coverable = false;
                            attributes(row, block);
                        });
                        break;
                    }
                    using P = ast::ProceduralBlockKind;
                    const auto kind = block.procedureKind;
                    const auto row = make(kind == P::Initial ? vpi::Initial
                                          : kind == P::Final ? vpi::Final
                                                             : vpi::Always,
                                          block.location, scope);
                    if (kind != P::Initial && kind != P::Final)
                        number(row, vpi::AlwaysType,
                               kind == P::AlwaysComb    ? vpi::AlwaysComb
                               : kind == P::AlwaysFF    ? vpi::AlwaysFF
                               : kind == P::AlwaysLatch ? vpi::AlwaysLatch
                                                        : vpi::Always);
                    places(row, block, Part::Scope);
                    attributes(row, block);
                    procedure_ = &block;
                    body(row, 0, &block.getBody(), scope);
                    procedure_ = nullptr;
                    link(scope, 0, row);
                    break;
                }
                case K::Subroutine: {
                    const auto& routine = member.as<ast::SubroutineSymbol>();
                    if (routine.name.empty()) break;
                    const auto row = within(routine, scope);
                    places(row, routine, Part::Scope);
                    linkage(row, routine);
                    result(row, routine);
                    for (const auto* argument : routine.getArguments())
                        declaration(row, *argument, argument->direction);
                    if (routine.flags.has(ast::MethodFlags::DPIImport)) break;
                    if (const auto body = routineBody(routine, row); body != kNoRow)
                        link(row, 0, body);
                    break;
                }
                case K::MethodPrototype:
                    interfaceRoutine(member.as<ast::MethodPrototypeSymbol>(), scope);
                    break;
                default: (void)declares(member, scope); break;
            }
        }
        place_ = around;
    }
};
void Lowerer::buildObjectModel(const ast::RootSymbol& root) {
    if (foreignEnabled_) ObjectModel(*this).build(root);
}
void Lowerer::buildStructureTypes(const ast::RootSymbol& root) {
    if (foreignEnabled_) ObjectModel(*this).structures(root);
}
}  // namespace kirimasim::front
