// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kirimasim::sir {

/// The words of a concurrent property program (SIR_SPEC, "A module-scope
/// concurrent property"). The first group names sequences, the rest
/// properties.
enum class PropertyWord : std::uint8_t {
    B,
    True,
    Delay,
    Rep,
    Goto,
    Ncons,
    And,
    Or,
    Isect,
    Within,
    Thru,
    First,
    Assign,
    Call,
    Scope,
    Ends,
    Weak,
    Strong,
    Not,
    Pand,
    Por,
    Implies,
    Iff,
    Ovl,
    Novl,
    Fol,
    Nfol,
    If,
    IfElse,
    Next,
    Snext,
    Always,
    Salways,
    Event,
    Sevent,
    Until,
    Suntil,
    Untilw,
    Suntilw,
    Accept,
    Reject,
    Detect,
};

inline constexpr std::uint64_t kPropertyUnbounded = UINT64_MAX;
/// The most local variables, with the end points of sequence methods, that
/// one property program names (SIR_SPEC, "A module-scope concurrent
/// property").
inline constexpr std::uint32_t kPropertyMaxLocals = 64;

/// One node; children are indices of earlier nodes, and the last node is the
/// root. `pred` is a predicate guard or item index; `lo` and `hi` are bounds
/// or local indices.
struct PropertyProgramNode {
    PropertyWord word = PropertyWord::True;
    std::uint32_t pred = 0;
    std::uint64_t lo = 0, hi = 0;
    std::uint32_t left = 0, right = 0;
};

struct PropertyProgram {
    std::vector<PropertyProgramNode> nodes;
    bool sequence = false;  ///< The root is a sequence: `cover sequence`.
};

/// The words of sequences, B to Ends.
bool isSequenceWord(PropertyWord);

/// Parses the program operand of `$assert.property` over `predicates` guards
/// and items and `locals` local variables: the timing words `now` and `next`
/// or a program text. On failure returns nullopt and sets `error`.
std::optional<PropertyProgram> parsePropertyProgram(std::string_view text, std::uint32_t predicates,
                                                    std::string* error = nullptr,
                                                    std::uint32_t locals = 0);

}  // namespace kirimasim::sir
