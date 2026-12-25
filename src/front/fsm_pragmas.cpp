// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "fsm_pragmas.h"

#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <system_error>

#include "slang/parsing/Token.h"
#include "slang/parsing/TokenKind.h"
#include "slang/syntax/AllSyntax.h"
#include "slang/syntax/SyntaxVisitor.h"

namespace kirimasim::front {

namespace {

namespace parsing = slang::parsing;
namespace syntax = slang::syntax;

/// The words of a comment: names, numbers and single characters.
class Words {
public:
    explicit Words(std::string_view comment) : rest_(comment.substr(2)) {
        if (comment.starts_with("/*")) rest_.remove_suffix(2);
        next();
    }
    std::string_view word() const { return word_; }
    std::string_view take() {
        const auto word = word_;
        next();
        return word;
    }
    bool take(std::string_view expected) {
        if (word_ != expected) return false;
        next();
        return true;
    }
    /// A name; the backslash of an escaped one is no part of it (5.6.1).
    std::string_view name() {
        if (word_.empty() || !(isName(word_[0]) || word_[0] == '\\') || isDigit(word_[0]))
            return {};
        const auto word = take();
        return word[0] == '\\' ? word.substr(1) : word;
    }
    std::optional<std::uint32_t> number() {
        std::uint32_t n = 0;
        const auto [at, error] = std::from_chars(word_.begin(), word_.end(), n);
        if (word_.empty() || error != std::errc{} || at != word_.end()) return {};
        next();
        return n;
    }

private:
    static bool isDigit(char c) { return c >= '0' && c <= '9'; }
    static bool isSpace(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
    static bool isName(char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
    }
    void next() {
        while (!rest_.empty() && isSpace(rest_[0]))
            rest_.remove_prefix(1);
        std::size_t n = rest_.empty() ? 0 : 1;
        if (n != 0 && (rest_[0] == '\\' || isName(rest_[0])))
            while (n < rest_.size() && (rest_[0] == '\\' ? !isSpace(rest_[n]) : isName(rest_[n])))
                ++n;
        word_ = rest_.substr(0, n);
        rest_.remove_prefix(n);
    }

    std::string_view rest_, word_;
};

/// The comments before a token, also those before a directive in front of it.
template <class Found> void eachComment(parsing::Token token, Found&& found) {
    auto offset = token.location();
    std::size_t length = 0;
    for (const auto& trivia : token.trivia())
        length += trivia.getRawText().size();
    for (const auto& trivia : token.trivia()) {
        using K = parsing::TriviaKind;
        const auto text = trivia.getRawText();
        if (trivia.kind == K::LineComment || trivia.kind == K::BlockComment)
            found(text, trivia.getExplicitLocation().value_or(offset - length));
        else if (trivia.kind == K::Directive || trivia.kind == K::SkippedSyntax)
            eachComment(trivia.syntax()->getFirstToken(), found);
        length -= text.size();
    }
}

class PragmaFinder : public syntax::SyntaxVisitor<PragmaFinder> {
public:
    FsmPragmas found;
    const syntax::SyntaxNode* root = nullptr;

    // slang's visitor calls this one instead of its own, which does nothing.
    // NOLINTNEXTLINE(bugprone-derived-method-shadowing-base-method)
    void visitToken(parsing::Token token) {
        eachComment(token, [&](std::string_view text, slang::SourceLocation at) {
            Words words(text);
            if (words.take("tool") && words.take("state_vector")) vector(words, at);
        });
    }
    void handle(const syntax::ModuleDeclarationSyntax& node) {
        if (&node == root) visitDefault(node);
    }
    void handle(const syntax::DataDeclarationSyntax& node) { signals(node, node.declarators); }
    void handle(const syntax::NetDeclarationSyntax& node) { signals(node, node.declarators); }
    void handle(const syntax::PortDeclarationSyntax& node) { signals(node, node.declarators); }
    void handle(const syntax::ImplicitAnsiPortSyntax& node) {
        const auto name = node.declarator->name;
        if (const auto e = enumeration(name); !e.empty())
            found.declarations.push_back({e, name.valueText(), {}});
        visitDefault(node);
    }
    void handle(const syntax::ParameterDeclarationSyntax& node) {
        if (!node.declarators.empty()) {
            if (const auto e = enumeration(node.declarators[0]->name); !e.empty())
                for (const auto* declarator : node.declarators)
                    found.states[e].push_back(declarator->name.valueText());
        }
        visitDefault(node);
    }

private:
    // tool state_vector signal [enum name], signal[n:n] name enum name, or
    // {signal, …} name enum name.
    void vector(Words& words, slang::SourceLocation at) {
        StateVectorPragma pragma;
        pragma.location = at;
        const auto parse = [&] {
            const bool whole = words.take("{");
            do {
                const auto name = words.name();
                if (name.empty()) return false;
                pragma.signals.push_back(name);
            } while (whole && words.take(","));
            if (whole && !words.take("}")) return false;
            if (!whole && words.take("[")) {
                const auto left = words.number();
                const bool colon = words.take(":");
                const auto right = words.number();
                if (!left || !colon || !right || !words.take("]")) return false;
                pragma.range = {*left, *right};
            }
            if (whole || pragma.range) {
                // The name of the vector and that of its states are needed.
                pragma.name = words.name();
                if (pragma.name.empty() || words.word() != "enum") return false;
            }
            if (words.take("enum")) {
                pragma.enumeration = words.name();
                if (pragma.enumeration.empty()) return false;
            }
            return words.word().empty();
        };
        pragma.malformed = !parse();
        found.vectors.push_back(std::move(pragma));
    }

    // The pragma stands after the range, so before the name (40.4.1, 40.4.4 to 40.4.6).
    static std::string_view enumeration(parsing::Token name) {
        std::string_view result;
        eachComment(name, [&](std::string_view text, slang::SourceLocation) {
            Words words(text);
            if (words.take("tool") && words.take("enum")) result = words.name();
        });
        return result;
    }
    template <class Node, class Declarators>
    void signals(const Node& node, const Declarators& declarators) {
        if (!declarators.empty()) {
            const auto first = declarators[0]->name;
            if (const auto e = enumeration(first); !e.empty())
                found.declarations.push_back({e, first.valueText(),
                                              declarators.size() > 1
                                                  ? declarators[1]->name.valueText()
                                                  : std::string_view{}});
        }
        visitDefault(node);
    }
};

}  // namespace

FsmPragmas findFsmPragmas(const syntax::SyntaxNode& definition) {
    PragmaFinder finder;
    finder.root = &definition;
    definition.visit(finder);
    return std::move(finder.found);
}

}  // namespace kirimasim::front
