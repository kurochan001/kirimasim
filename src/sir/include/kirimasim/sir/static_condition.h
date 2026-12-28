// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#pragma once

#include "kirimasim/sir/design.h"

namespace kirimasim::sir {
// Side-effect-free operations on static packed storage and integral values.
inline bool staticIntegralConditionOp(Op op) {
    switch (op) {
        case Op::Load:
        case Op::LoadElem:
        case Op::Neg:
        case Op::Add:
        case Op::Sub:
        case Op::Mul:
        case Op::Div:
        case Op::Mod:
        case Op::Pow:
        case Op::Lt:
        case Op::Le:
        case Op::Gt:
        case Op::Ge:
        case Op::Eq:
        case Op::Ne:
        case Op::Ceq:
        case Op::Cne:
        case Op::Weq:
        case Op::Wne:
        case Op::Lnot:
        case Op::Land:
        case Op::Lor:
        case Op::Limp:
        case Op::Leqv:
        case Op::Truth:
        case Op::And:
        case Op::Or:
        case Op::Xor:
        case Op::Xnor:
        case Op::Not:
        case Op::Rand:
        case Op::Rnand:
        case Op::Ror:
        case Op::Rnor:
        case Op::Rxor:
        case Op::Rxnor:
        case Op::Shl:
        case Op::Shr:
        case Op::Ashr:
        case Op::Select:
        case Op::Bitsel:
        case Op::Partsel:
        case Op::IdxPartsel:
        case Op::Concat:
        case Op::Repl:
        case Op::Zext:
        case Op::Sext:
        case Op::Trunc:
        case Op::To2:
        case Op::To4:
        case Op::CondX:
        case Op::Br:
        case Op::BrIf:
        case Op::Ret: return true;
        default: return false;
    }
}

/// $countbits, and the functions that 20.9 defines by it. It reads only its
/// operands, and its result is known.
inline bool countsBits(const Instr& in) {
    return in.op == Op::Syscall && !in.operands.empty() &&
           in.operands.front().kind == Operand::Kind::Text &&
           in.operands.front().text == "$countbits";
}

/// The simulation time, which an operand of a property has when it is
/// evaluated: a function is called then, and only its arguments are sampled
/// (16.5.1).
inline bool propertyTime(const Instr& in) {
    return in.op == Op::Syscall && !in.operands.empty() &&
           in.operands.front().kind == Operand::Kind::Text &&
           (in.operands.front().text == "$time" || in.operands.front().text == "$realtime");
}

/// A conversion of a real value, or a system function whose result depends on
/// its arguments alone (20.5, 20.8).
bool propertyMathOp(const Instr& in);

/// A call of an imported function that gives a value and takes only values:
/// one that `front` finds declared pure (16.6, 35.5.2).
bool propertyImport(const Instr& in);

/// An operation that asks a container for its size, an element or a key.
bool propertyContainerOp(const Instr& in);

/// Whether a predicate reads containers and only such as it loads itself. The
/// verifier also checks that every load belongs to its sampled inputs.
bool propertyContainerReads(const Subroutine& guard);

/// A function that a predicate calls: it computes from its inputs, which are
/// samples, and from static variables, which it reads as they are when it runs
/// (16.5.1, 16.6), also through calls to other such functions.
bool propertyFunction(const Design& design, SubroutineId root);

/// Whether the slot is a clockvar that a clocking block samples: a property
/// reads it as it is in Observed (16.5.1, 16.18).
bool isClockingInput(const Design& design, SlotId slot);
}  // namespace kirimasim::sir
