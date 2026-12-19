// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <set>
#include <vector>

#include "slang/ast/Statement.h"
#include "slang/ast/statements/MiscStatements.h"

/// slang stores the code blocks of productions under symbols, outside the
/// statement's children. These give them to what walks a body.
namespace kirimasim::front {

/// The code blocks in the text of a statement's own productions, each once,
/// as a check or a count of the text needs them.
std::vector<const slang::ast::Statement*>
randSequenceCode(const slang::ast::RandSequenceStatement& sequence);

/// The code blocks that a statement can reach from its first production, also
/// those of a grammar around it.
std::vector<const slang::ast::Statement*>
randSequenceBlocks(const slang::ast::RandSequenceStatement& sequence);

/// A handler of an AST visitor that goes through what a statement can reach.
struct VisitRandSequenceBlocks {
    template <typename Visitor>
    void operator()(Visitor& visitor, const slang::ast::RandSequenceStatement& sequence) {
        // A nested grammar may name an enclosing production, whose code holds
        // the nested grammar.
        if (!active.insert(&sequence).second) return;
        sequence.visitExprs(visitor);
        for (const auto* block : randSequenceBlocks(sequence))
            block->visit(visitor);
        active.erase(&sequence);
    }

private:
    std::set<const slang::ast::RandSequenceStatement*> active;
};

}  // namespace kirimasim::front
