// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Embedded covergroups that extend one of a base class (IEEE 1800-2023
// 19.4.1). An object has one instance under the name, of the covergroup that
// its class declares or inherits. What depends on that covergroup, and not on
// the instance alone, is a virtual method that front makes for each class
// (lower_made_method.cpp): the construction, sample() and what the type has.

#include <algorithm>
#include <ranges>
#include <set>
#include <string_view>
#include <vector>

#include "kirimasim/sir/coverage_layout.h"
#include "lowerer.h"
#include "slang/ast/symbols/ClassSymbols.h"
#include "slang/ast/symbols/CoverSymbols.h"
#include "slang/ast/symbols/SubroutineSymbols.h"
#include "slang/ast/types/AllTypes.h"
#include "slang/syntax/AllSyntax.h"
#include "slang/syntax/SyntaxTree.h"
#include "slang/syntax/SyntaxVisitor.h"

namespace kirimasim::front {

using sir::Op;
using sir::Operand;

namespace {

/// The names of the covergroups that a class extends.
class ExtendedNames : public slang::syntax::SyntaxVisitor<ExtendedNames> {
public:
    explicit ExtendedNames(std::set<std::string_view>& names) : names_(names) {}
    void handle(const slang::syntax::CovergroupDeclarationSyntax& group) {
        if (group.extends) names_.insert(group.name.valueText());
    }

private:
    std::set<std::string_view>& names_;
};

/// The covergroup of a class property, or none.
const ast::CovergroupType* covergroupOf(const ast::ClassPropertySymbol& property) {
    return property.getType().getCanonicalType().as_if<ast::CovergroupType>();
}

}  // namespace

const ast::CovergroupType* Lowerer::coverageBase(const ast::CovergroupType& group) {
    const auto* base = group.getBaseGroup();
    return base ? base->as_if<ast::CovergroupType>() : nullptr;
}

bool Lowerer::extendsCoverage(const ast::CovergroupType& group, const ast::CovergroupType& base) {
    for (const auto* at = &group; at; at = coverageBase(*at))
        if (at == &base) return true;
    return false;
}

std::vector<Lowerer::CoverageMember> Lowerer::coverageItems(const ast::CovergroupType& group) {
    std::vector<CoverageMember> items;
    if (const auto* base = coverageBase(group)) {
        items = coverageItems(*base);
        std::erase_if(items, [](const CoverageMember& item) { return !item.counted; });
    }
    // slang's members have the items of the base that have a name, wrapped. A
    // point replaces a point and a cross a cross.
    for (const auto& symbol : group.getBody().members()) {
        if (symbol.kind != ast::SymbolKind::Coverpoint &&
            symbol.kind != ast::SymbolKind::CoverCross)
            continue;
        const auto inherited =
            symbol.name.empty()
                ? items.end()
                : std::ranges::find_if(items, [&](const CoverageMember& item) {
                      return item.symbol->kind == symbol.kind && item.symbol->name == symbol.name;
                  });
        if (inherited == items.end())
            items.push_back({&symbol});
        else
            inherited->symbol = &symbol;
    }
    // A cross of the base keeps the point it was declared with.
    for (std::size_t k = 0, n = items.size(); k < n; ++k)
        if (const auto* cross = items[k].symbol->as_if<ast::CoverCrossSymbol>())
            for (const ast::Symbol* point : cross->targets)
                if (std::ranges::find(items, point, &CoverageMember::symbol) == items.end())
                    items.push_back({point, false});
    return items;
}

std::vector<const ast::CoverageOptionSetter*>
Lowerer::coverageOptions(const ast::CovergroupType& group) {
    std::vector<const ast::CoverageOptionSetter*> options;
    if (const auto* base = coverageBase(group)) options = coverageOptions(*base);
    for (const auto& own : group.getBody().options) {
        std::erase_if(options, [&](const auto* option) {
            return option->isTypeOption() == own.isTypeOption() &&
                   option->getName() == own.getName();
        });
        options.push_back(&own);
    }
    return options;
}

bool Lowerer::coverageMayBeExtended(const ast::CovergroupType& group) {
    if (group.getParentScope()->asSymbol().kind != ast::SymbolKind::ClassType) return false;
    const auto* syntax = group.getSyntax();
    if (!syntax) return false;
    if (!extendedCoverage_) {
        extendedCoverage_.emplace();
        ExtendedNames names(*extendedCoverage_);
        for (const auto& tree : group.getParentScope()->getCompilation().getSyntaxTrees())
            tree->root().visit(names);
    }
    return extendedCoverage_->contains(
        syntax->as<slang::syntax::CovergroupDeclarationSyntax>().name.valueText());
}

const ast::ClassPropertySymbol*
Lowerer::extendedCovergroup(const ast::ClassPropertySymbol& property) {
    const auto* group = covergroupOf(property);
    if (!group || !coverageBase(*group)) return nullptr;
    const auto& owner = property.getParentScope()->asSymbol().as<ast::ClassType>();
    const auto* base =
        owner.getBaseClass()->getCanonicalType().as<ast::ClassType>().find(property.name);
    return base ? base->as_if<ast::ClassPropertySymbol>() : nullptr;
}

Val Lowerer::coverageObject(const ast::Expression& handle, slang::SourceLocation sl) {
    const auto place = classPlace(handle, sl);
    if (!place || place->home != Place::Home::Object || !place->receiver)
        unsupported(sl, "a handle of a derived covergroup that is not a class property");
    return *place->receiver;
}

Val Lowerer::dispatchCoverage(const CoverageOperation& operation, const Val& object,
                              std::vector<Operand> actuals, slang::SourceLocation sl) {
    auto at = std::ranges::find(coverageOperations_, operation);
    if (at == coverageOperations_.end()) at = coverageOperations_.insert(at, operation);
    const auto which = static_cast<std::uint32_t>(at - coverageOperations_.begin());
    return callMadeMethod({MadeMethod::Covergroup, which}, object, std::move(actuals), sl);
}

std::vector<Lowerer::MadeParameter> Lowerer::coverageParameters(const CoverageOperation& operation,
                                                                slang::SourceLocation sl) {
    using enum CoverageOperation::Kind;
    std::vector<MadeParameter> parameters;
    switch (operation.kind) {
        case New:
            // Those that the instance keeps by value (constructCoverage).
            for (const auto* formal : operation.group->getArguments())
                if (const auto type = typeOf(formal->getType(), sl);
                    sir::coverageNumber(type) && formal->direction != ast::ArgumentDirection::Ref)
                    parameters.push_back({formal->name, sir::Direction::Input, type});
            break;
        case Sample:
            for (const auto* formal : operation.method->getArguments())
                parameters.push_back(
                    {formal->name, sir::Direction::Input, typeOf(formal->getType(), sl)});
            break;
        case StoreTypeOption:
            parameters.push_back({"value", sir::Direction::Input,
                                  operation.member == "comment"
                                      ? sir::Type{sir::TypeKind::String, 0}
                                      : sir::s2(32)});
            break;
        default: break;
    }
    return parameters;
}

sir::Type Lowerer::coverageResult(const CoverageOperation& operation) {
    using enum CoverageOperation::Kind;
    switch (operation.kind) {
        case New: return sir::u2(64);
        case Percent: return sir::Type{sir::TypeKind::Real, 0};
        case Covered:
        case Defined: return sir::s2(32);
        case TypeOption:
            if (operation.member == "real_interval") return sir::Type{sir::TypeKind::Real, 0};
            return operation.member == "comment" ? sir::Type{sir::TypeKind::String, 0}
                                                 : sir::s2(32);
        default: return sir::voidType();
    }
}

Val Lowerer::lowerCoverageOperation(const CoverageOperation& operation, sir::ClassId owner,
                                    slang::SourceLocation sl) {
    using enum CoverageOperation::Kind;
    const auto result = coverageResult(operation);
    // The covergroup of the class: the nearest one upward under the name.
    const ast::ClassPropertySymbol* property = nullptr;
    for (const ast::Type* at = classTypes_[owner.index()]; at && !property;) {
        const auto& type = at->getCanonicalType().as<ast::ClassType>();
        for (const auto& candidate : type.membersOfType<ast::ClassPropertySymbol>())
            if (const auto* group = covergroupOf(candidate);
                group && extendsCoverage(*group, *operation.group))
                property = &candidate;
        at = type.getBaseClass();
    }
    if (!property) {
        // No object of this class has it: the class is a base of the one
        // that declares the covergroup, or another branch of the chain.
        if (result == sir::voidType()) return {{}, result};
        if (result.kind == sir::TypeKind::Real) return realConstant(result, 0);
        if (result.kind == sir::TypeKind::String) return stringConstant({});
        return constant(result, 0);
    }
    const auto& group = *covergroupOf(*property);
    std::vector<Val> given;
    const auto& parameters = design_.subroutine(b_.sub).params;
    for (std::size_t i = 1; i < parameters.size(); ++i)
        given.push_back({Operand::frame(parameters[i].frameVar), parameters[i].type});
    for (auto& value : given)
        value = emit(Op::Fload, value.type, {value.op}, sl);
    const auto ordinal = [&] {
        return constant(sir::u2(32), coverageItemOrdinal(*operation.group, operation.item, sl));
    };
    const auto declaration = [&] {
        return constant(
            sir::u2(32),
            coverageOrdinals_.try_emplace(&group, coverageOrdinals_.size()).first->second);
    };
    switch (operation.kind) {
        case New: {
            std::vector<Val> values;
            std::size_t next = 0;
            for (const auto* formal : operation.group->getArguments()) {
                const bool kept = sir::coverageNumber(typeOf(formal->getType(), sl)) &&
                                  formal->direction != ast::ArgumentDirection::Ref;
                values.push_back(kept ? given[next++] : Val{{}, sir::voidType()});
            }
            return constructCoverage(group, *operation.created, &values);
        }
        case Sample: {
            struct Restore {
                decltype(iterators_)& bindings;
                decltype(iterators_) saved;
                ~Restore() { bindings = std::move(saved); }
            } restore{iterators_, iterators_};
            bindSampleFormals(*operation.group, *operation.method, given, sl);
            const auto field = classFields_.at(property);
            const auto handle = emit(Op::ObjectRead, sir::u2(64),
                                     {Operand::classField(field), classReceiver(sl).op}, sl);
            const auto& layout =
                laysOutAtConstruction(group) ? coverageShape(group) : coverageLayout(group);
            lowerCoverageSample(group, layout, handle, sl);
            return {{}, result};
        }
        case Percent:
            return emit(Op::Syscall, result,
                        {Operand::str("$coverage.type_percent"), declaration().op, ordinal().op},
                        sl);
        case Covered:
        case Defined:
            return emit(Op::Syscall, result,
                        {Operand::str("$coverage.type_count"), declaration().op, ordinal().op,
                         constant(sir::u2(1), operation.kind == Defined).op},
                        sl);
        case TypeOption:
        case StoreTypeOption: break;
    }
    // The option of the item that the class's covergroup has in the place.
    CoverageOptionAccess access{.group = &group, .type = true, .member = operation.member};
    if (operation.item)
        access.item =
            coverageItems(group)[coverageItemOrdinal(*operation.group, operation.item, sl)].symbol;
    if (operation.kind == TypeOption && operation.member == "real_interval")
        return declaredTypeOption(access);
    const bool read = operation.kind == TypeOption;
    std::vector<Operand> ops{
        Operand::str(read ? "$coverage.type_option" : "$coverage.set_type_option"),
        declaration().op, ordinal().op, Operand::str(std::string(operation.member)),
        read ? declaredTypeOption(access).op : given[0].op};
    if (read) return emit(Op::Syscall, result, std::move(ops), sl);
    emitVoid(Op::Syscall, std::move(ops), sl);
    return {{}, result};
}

}  // namespace kirimasim::front
