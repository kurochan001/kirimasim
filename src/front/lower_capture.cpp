// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Lexical storage ownership and immutable fork imports (SIR_SPEC 7/8;
// approved automatic-capture contract 1-4/6-8, IEEE 1800-2023 6.21/9.3.2).
#include "lowerer.h"

#include <algorithm>
#include <numeric>
#include <ranges>
#include <set>
#include <utility>

#include "slang/ast/ASTVisitor.h"

namespace kirimasim::front {

sir::ActivationInfo& Lowerer::activationInfo() {
    return b_.isSub ? design_.subroutine(b_.sub).activation : proc().activation;
}
void Lowerer::initLexical(bool automatic) {
    b_.lexical.push_back({0, automatic, automatic});
    b_.lexicalStack.push_back(0);
}
void Lowerer::ensureLexical() {
    if (!b_.lexical.empty()) return;
    if (b_.isSub && sir::readsWaiterFrame(design_.subroutine(b_.sub).kind)) return;
    initLexical(b_.isSub && design_.subroutine(b_.sub).automatic);
}
void Lowerer::pushLexical(bool automatic, std::optional<std::uint32_t> control,
                          slang::SourceLocation sl, const void* statement) {
    ensureLexical();
    if (b_.lexicalStack.empty()) return;
    const auto index = b_.lexical.size();
    b_.lexical.push_back(
        {b_.lexicalStack.back(), automatic, automatic, sir::kNone, control, {}, statement});
    b_.lexicalStack.push_back(index);
    b_.lexicalEdits.push_back({b_.block, block(b_.block).instrs.size(), index, true, loc(sl)});
}
void Lowerer::popLexical(slang::SourceLocation sl) {
    if (b_.lexicalStack.size() <= 1) return;
    if (const auto* statement = b_.lexical[b_.lexicalStack.back()].statement)
        placeStatement(statement, Mark::End);
    if (!b_.dead)
        b_.lexicalEdits.push_back(
            {b_.block, block(b_.block).instrs.size(), b_.lexicalStack.back(), false, loc(sl)});
    b_.lexicalStack.pop_back();
}
void Lowerer::ownFrame(const ast::VariableSymbol& symbol, sir::FrameVarId first,
                       std::uint32_t count) {
    if (symbol.flags.has(ast::VariableFlags::Const))
        for (std::uint32_t i = 0; i < count; ++i)
            b_.constants.insert(sir::FrameVarId{first.index() + i});
    ensureLexical();
    if (b_.lexicalStack.empty()) return;
    auto& lexical = b_.lexical[b_.lexicalStack.back()];
    lexical.automatic = lexical.automatic || symbol.lifetime == ast::VariableLifetime::Automatic;
    for (std::uint32_t i = 0; i < count; ++i) {
        const sir::FrameVarId field{first.index() + i};
        lexical.fields.push_back(field);
        auto& row = frameVar(field);
        if (lexical.scope != sir::kNone && row.type.kind != sir::TypeKind::Ref) {
            row.home = sir::FrameHome::Scoped;
            row.activationScope = lexical.scope;
            activationInfo().scopes[lexical.scope.index()].fields.push_back(field);
        }
    }
}
void Lowerer::promoteLexical() {
    ensureLexical();
    sir::ActivationScopeId parent = sir::kNone;
    for (const auto index : b_.lexicalStack) {
        auto& lexical = b_.lexical[index];
        if (!lexical.automatic) continue;
        if (lexical.scope == sir::kNone) {
            lexical.scope =
                sir::ActivationScopeId{static_cast<std::uint32_t>(activationInfo().scopes.size())};
            activationInfo().scopes.push_back({parent, {}});
            if (index == 0) activationInfo().root = lexical.scope;
            for (const auto field : lexical.fields) {
                auto& row = frameVar(field);
                if (row.type.kind == sir::TypeKind::Ref) continue;
                row.home = sir::FrameHome::Scoped;
                row.activationScope = lexical.scope;
                activationInfo().scopes[lexical.scope.index()].fields.push_back(field);
            }
        }
        parent = lexical.scope;
    }
    qualifyReferenceBindings();
}
void Lowerer::qualifyReferenceBindings() {
    // Formal qualifiers belong to the binding, not to inferred actual lifetime.
    // Restrict annotation here so bodies without an extended environment keep
    // their existing text form while source capture is introduced.
    const auto qualify = [&](const ast::Symbol& symbol, sir::FrameVarId field) {
        auto& row = frameVar(field);
        if (row.type.kind != sir::TypeKind::Ref || row.home == sir::FrameHome::Capture ||
            symbol.kind != ast::SymbolKind::FormalArgument)
            return;
        const auto& formal = symbol.as<ast::FormalArgumentSymbol>();
        row.readonly = formal.flags.has(ast::VariableFlags::Const);
        row.refStatic = formal.flags.has(ast::VariableFlags::RefStatic);
    };
    for (const auto& [symbol, field] : b_.frameVars)
        qualify(*symbol, field);
    // A ref structure's binding is one per leaf (SIR_SPEC.md 8).
    for (const auto& [symbol, first] : b_.structFrames) {
        if (symbol->kind != ast::SymbolKind::FormalArgument) continue;
        const auto& type = symbol->as<ast::FormalArgumentSymbol>().getType();
        // A container of structures has one binding per member container.
        const auto record = recordContainer(type);
        std::vector<Leaf> leaves;
        structLeaves(record ? record->type() : type, "", leaves);
        for (std::uint32_t k = 0; k < leaves.size(); ++k)
            qualify(*symbol, sir::FrameVarId{first.index() + k});
    }
}
void Lowerer::jumpOut(std::size_t depth, slang::SourceLocation sl) {
    for (const auto& block : std::views::reverse(b_.named)) {
        if (block.lexicalDepth < depth) break;
        triggerBlockEvent(block.sym, false, sl);
    }
    unwindLexical(depth, sl);
}

void Lowerer::unwindLexical(std::size_t depth, slang::SourceLocation sl) {
    for (std::size_t i = b_.lexicalStack.size(); i-- > depth;) {
        const auto index = b_.lexicalStack[i];
        if (const auto* statement = b_.lexical[index].statement)
            placeStatement(statement, Mark::End);
        if (index != 0)
            b_.lexicalEdits.push_back(
                {b_.block, block(b_.block).instrs.size(), index, false, loc(sl)});
        if (const auto control = b_.lexical[index].control)
            emitVoid(sir::Op::ScopeLeave, {sir::Operand::scope(*control)}, sl);
    }
}
void Lowerer::placeStatement(const void* statement, Mark mark) {
    if (!foreignEnabled_ || b_.dead) return;
    b_.places.push_back(
        {statement, mark, b_.block, block(b_.block).instrs.size(), b_.lexicalEdits.size()});
}
void Lowerer::beginDeclared() {
    const auto* scope = std::exchange(b_.beginning, nullptr);
    if (scope == nullptr) return;
    if (const auto* symbol = std::exchange(b_.beginningOf, nullptr))
        triggerBlockEvent(symbol, true, symbol->location);
    placeStatement(scope, Mark::Begin);
}
/// Ends the body of an always procedure whose event control is its triggers:
/// the process waits at it from the start and after each round.
void Lowerer::endFixedControl(const ast::Statement& control, slang::SourceLocation at) {
    if (lineCoverage_) hitFixedControl(control);
    if (foreignEnabled_)
        statementPlaces_[&control][Mark::Start].push_back(
            {sir::Owner::of(b_.proc), sir::kEntryBlock, sir::ModelPlace::kStart});
    placeStatement(&control);
    if (!b_.dead) terminate(sir::Op::Ret, {}, at);
}
void Lowerer::finishLexical() {
    const auto body = b_.isSub ? sir::Owner::of(b_.sub) : sir::Owner::of(b_.proc);
    // Nothing executes where a statement went on only for the next to begin.
    std::vector<sir::ModelPlace>* resumed = nullptr;
    const auto place = [&](const Body::Place& p, std::size_t at) {
        const sir::ModelPlace here{body, p.block, static_cast<std::uint32_t>(at)};
        auto& places = statementPlaces_[p.statement][p.mark];
        if (p.mark == Mark::Start || p.mark == Mark::Resume) {
            if (resumed != nullptr && resumed->back().block == here.block &&
                resumed->back().instr == here.instr)
                resumed->pop_back();
            resumed = p.mark == Mark::Resume ? &places : nullptr;
        }
        places.push_back(here);
    };
    if (foreignEnabled_ && !(b_.isSub && sir::readsWaiterFrame(design_.subroutine(b_.sub).kind)))
        for (const auto& [symbol, field] : b_.frameVars)
            if (frameVar(field).captureSource == sir::kNone)
                homes_[symbol].push_back({body, field});
    const auto before = [](const auto& a, const auto& b) {
        return std::pair{a.block.index(), a.position} < std::pair{b.block.index(), b.position};
    };
    std::ranges::stable_sort(b_.places, before);
    if (activationInfo().scopes.empty()) {
        for (const auto& p : b_.places)
            place(p, p.position);
        return;
    }
    // Edits refer to original instruction positions. Stable order preserves
    // empty scopes and interleaves automatic exits with named control exits.
    std::vector<std::size_t> order(b_.lexicalEdits.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, [&](std::size_t a, std::size_t b) {
        return before(b_.lexicalEdits[a], b_.lexicalEdits[b]);
    });
    std::size_t next = 0;
    std::size_t placed = 0;
    for (std::size_t i = 0; i < blocks().size(); ++i) {
        auto& original = blocks()[i].instrs;
        std::vector<sir::Instr> result;
        result.reserve(original.size());
        for (std::size_t at = 0; at <= original.size(); ++at) {
            // The statements here, but for those that began after an edit.
            const auto statements = [&](std::size_t edits) {
                for (; placed < b_.places.size() && b_.places[placed].block.index() == i &&
                       b_.places[placed].position == at && b_.places[placed].edits <= edits;
                     ++placed)
                    place(b_.places[placed], result.size());
            };
            while (next < order.size() && b_.lexicalEdits[order[next]].block.index() == i &&
                   b_.lexicalEdits[order[next]].position == at) {
                statements(order[next]);
                const auto& edit = b_.lexicalEdits[order[next++]];
                const auto scope = b_.lexical[edit.lexical].scope;
                if (scope == sir::kNone) continue;
                result.push_back({edit.enter ? sir::Op::ActivationEnter : sir::Op::ActivationLeave,
                                  sir::voidType(),
                                  sir::kNone,
                                  {sir::Operand::activation(scope)},
                                  edit.loc});
            }
            statements(b_.lexicalEdits.size());
            if (at < original.size()) result.push_back(std::move(original[at]));
        }
        original = std::move(result);
    }
}
void Lowerer::captureForkEnvironment(ForkCode code, sir::Process& child, Body& next, bool waits) {
    next.classReceiverSymbol = b_.classReceiverSymbol;
    next.procedure = b_.procedure;
    std::set<std::uint32_t> active;
    for (const auto index : b_.lexicalStack) {
        const auto scope = b_.lexical[index].scope;
        if (scope == sir::kNone) continue;
        active.insert(scope.index());
        child.activation.extents.push_back(scope);
    }
    child.activation.inheritCaptures =
        !activationInfo().extents.empty() || activationInfo().inheritCaptures;
    std::set<sir::FrameVarId> usedRefs;
    const auto reference = [&](const ast::ValueExpressionBase& e) {
        const ast::Symbol& symbol = e.symbol;
        const auto use = [&](sir::FrameVarId field) {
            if (frameVar(field).type.kind != sir::TypeKind::Ref) return;
            if (!waits && b_.borrowed.contains(field))
                unsupported(e.sourceRange.start(),
                            "automatic variable '" + std::string(symbol.name) +
                                "' around a randsequence production that generates itself, in a "
                                "process that the production does not wait for");
            usedRefs.insert(field);
        };
        if (const auto found = b_.frameVars.find(&symbol); found != b_.frameVars.end())
            use(found->second);
        // The references to an unpacked structure are one per leaf, those to
        // a container of structures one per member container (SIR_SPEC.md 8).
        if (const auto found = b_.structFrames.find(&symbol); found != b_.structFrames.end()) {
            const auto record = recordContainer(*e.type);
            const auto count = leafCount(record ? record->type() : *e.type);
            for (std::uint32_t k = 0; k < count; ++k)
                use(sir::FrameVarId{found->second.index() + k});
        }
    };
    auto visitor = ast::makeVisitor(
        VisitRandSequenceBlocks{}, [&](auto&, const ast::NamedValueExpression& e) { reference(e); },
        [&](auto&, const ast::HierarchicalValueExpression& e) { reference(e); });
    std::visit([&](const auto* one) { one->visit(visitor); }, code);
    std::vector<sir::FrameVarId> mapping(frameVars().size(), sir::FrameVarId{sir::kNone});
    for (std::uint32_t i = 0; i < frameVars().size(); ++i) {
        const auto& row = frameVars()[i];
        const sir::FrameVarId field{i};
        const bool eligible = row.type.kind == sir::TypeKind::Ref
                                  ? usedRefs.contains(field)
                                  : row.home == sir::FrameHome::Capture ||
                                        (row.home == sir::FrameHome::Scoped &&
                                         active.contains(row.activationScope.index()));
        if (!eligible) continue;
        auto capture = row;
        capture.defaultInit = false;
        capture.home = sir::FrameHome::Capture;
        capture.activationScope = sir::kNone;
        capture.captureSource = field;
        mapping[i] = sir::FrameVarId{static_cast<std::uint32_t>(child.frame.size())};
        if (b_.borrowed.contains(field)) next.borrowed.insert(mapping[i]);
        if (b_.constants.contains(field)) next.constants.insert(mapping[i]);
        child.frame.push_back(std::move(capture));
    }
    for (const auto& [symbol, field] : b_.frameVars)
        if (mapping[field.index()] != sir::kNone)
            next.frameVars.emplace(symbol, mapping[field.index()]);
    for (const auto& [symbol, first] : b_.structFrames)
        if (mapping[first.index()] != sir::kNone)
            next.structFrames.emplace(symbol, mapping[first.index()]);
}

}  // namespace kirimasim::front
