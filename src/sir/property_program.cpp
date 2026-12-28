// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "kirimasim/sir/property_program.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>
#include <vector>

#include "kirimasim/sir/static_condition.h"
#include "kirimasim/sir/systasks.h"

namespace kirimasim::sir {

bool propertyMathOp(const Instr& in) {
    if (in.op == Op::Itor || in.op == Op::Rtoi || in.op == Op::Rconv) return true;
    if (in.op != Op::Syscall || in.operands.empty() ||
        in.operands.front().kind != Operand::Kind::Text)
        return false;
    const auto task = sysTask(in.operands.front().text);
    if (!task) return false;
    switch (task->kind) {
        case SysTaskKind::Rtoi:
        case SysTaskKind::RealToBits:
        case SysTaskKind::BitsToReal:
        case SysTaskKind::ShortRealToBits:
        case SysTaskKind::BitsToShortReal:
        case SysTaskKind::Clog2:
        case SysTaskKind::Math1:
        case SysTaskKind::Math2: return true;
        default: return false;
    }
}

bool propertyImport(const Instr& in) {
    constexpr std::size_t kArguments = 3;  // After the call, the C name and the signature.
    return in.op == Op::Syscall && in.type.kind != TypeKind::Void &&
           in.operands.size() >= kArguments && in.operands.front().kind == Operand::Kind::Text &&
           in.operands.front().text == "$dpi.call" &&
           std::all_of(in.operands.begin() + kArguments, in.operands.end(), [](const auto& arg) {
               return arg.kind == Operand::Kind::Temp || arg.kind == Operand::Kind::Const;
           });
}

bool isClockingInput(const Design& design, SlotId slot) {
    return std::ranges::any_of(design.clockingBlocks, [&](const ClockingBlock& block) {
        return std::ranges::any_of(block.inputs,
                                   [&](const ClockingInput& in) { return in.target == slot; });
    });
}

bool propertyContainerOp(const Instr& in) {
    return in.op == Op::ContainerSize || in.op == Op::ContainerRead || in.op == Op::AssocFind;
}

bool propertyContainerReads(const Subroutine& guard) {
    std::vector<TempId> values;
    for (const auto& block : guard.blocks)
        for (const auto& in : block.instrs)
            if (in.op == Op::Load && isContainer(in.type)) values.push_back(in.result);
    if (values.empty()) return false;
    for (const auto& block : guard.blocks)
        for (const auto& in : block.instrs)
            if (propertyContainerOp(in) &&
                (in.operands.empty() || in.operands.front().kind != Operand::Kind::Temp ||
                 !std::ranges::contains(values, in.operands.front().asTemp())))
                return false;
    return true;
}

// Part of a frame variable is written, and no slot; or the writes of one
// assignment begin or end, which matters only to who watches a slot.
bool writesFrame(const Instr& ins) {
    if (ins.op == Op::WritesBegin || ins.op == Op::WritesEnd) return true;
    return (ins.op == Op::StoreBits || ins.op == Op::StoreElem) && !ins.operands.empty() &&
           ins.operands.front().kind == Operand::Kind::Frame;
}

bool propertyFunction(const Design& design, SubroutineId root) {
    const auto valued = [](Type type) {
        return isIntegral(type) || type.kind == TypeKind::Real || type.kind == TypeKind::ShortReal;
    };
    // Inspect the transitive body, without expanding recursive calls.
    std::vector<SubroutineId> pending{root};
    std::vector<bool> seen(design.subroutines.size());
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        if (id.index() >= seen.size()) return false;
        if (seen[id.index()]) continue;
        seen[id.index()] = true;
        const auto& fn = design.subroutine(id);
        if (fn.kind != SubroutineKind::Function || !fn.automatic || fn.mayWait ||
            !valued(fn.returnType) || fn.classRole != ClassRole::None)
            return false;
        for (const auto& param : fn.params)
            if (param.dir != Direction::Input || !valued(param.type)) return false;
        for (const auto& var : fn.frame)
            if (!valued(var.type) || var.home != FrameHome::Ordinary) return false;
        for (const auto& block : fn.blocks) {
            for (const auto& ins : block.instrs) {
                if (ins.op == Op::Call) {
                    if (ins.operands.empty() ||
                        ins.operands.front().kind != Operand::Kind::Subroutine)
                        return false;
                    pending.push_back(ins.operands.front().asSubroutine());
                } else if ((ins.op == Op::Load && isContainer(ins.type)) || writesFrame(ins)) {
                    continue;
                } else if ((ins.op == Op::Load || ins.op == Op::LoadElem ||
                            propertyContainerOp(ins)) &&
                           !valued(ins.type)) {
                    return false;
                } else if (!propertyContainerOp(ins) && !propertyMathOp(ins) &&
                           !staticIntegralConditionOp(ins.op) && ins.op != Op::Fload &&
                           ins.op != Op::Fstore && ins.op != Op::CodeHit &&
                           ins.op != Op::CodeExpr && !countsBits(ins)) {
                    return false;
                }
            }
        }
    }
    return true;
}

namespace {

using W = PropertyWord;

// The arguments of each word: 'k' a predicate or item, 'l' a local, 'c' a
// clock, 'n' a bound, '$' a bound that may be unbounded, 's' a sequence, 'p' a
// property, 'x' what may be at the top: a sequence, a property or a detector.
// `clk N x` is no node: it gives the nodes of x the clock N.
struct Shape {
    std::string_view name;
    W word;
    std::string_view args;
};
constexpr std::array kShapes{
    Shape{"b", W::B, "k"},
    Shape{"delay", W::Delay, "n$ss"},
    Shape{"rep", W::Rep, "n$s"},
    Shape{"goto", W::Goto, "n$k"},
    Shape{"ncons", W::Ncons, "n$k"},
    Shape{"and", W::And, "ss"},
    Shape{"or", W::Or, "ss"},
    Shape{"isect", W::Isect, "ss"},
    Shape{"within", W::Within, "ss"},
    Shape{"thru", W::Thru, "ks"},
    Shape{"first", W::First, "s"},
    Shape{"assign", W::Assign, "kl"},
    Shape{"call", W::Call, "k"},
    Shape{"scope", W::Scope, "lls"},
    Shape{"ends", W::Ends, "l"},
    Shape{"weak", W::Weak, "s"},
    Shape{"strong", W::Strong, "s"},
    Shape{"not", W::Not, "p"},
    Shape{"pand", W::Pand, "pp"},
    Shape{"por", W::Por, "pp"},
    Shape{"implies", W::Implies, "pp"},
    Shape{"iff", W::Iff, "pp"},
    Shape{"ovl", W::Ovl, "sp"},
    Shape{"novl", W::Novl, "sp"},
    Shape{"fol", W::Fol, "sp"},
    Shape{"nfol", W::Nfol, "sp"},
    Shape{"if", W::If, "kp"},
    Shape{"ifelse", W::IfElse, "kpp"},
    Shape{"next", W::Next, "np"},
    Shape{"snext", W::Snext, "np"},
    Shape{"always", W::Always, "n$p"},
    Shape{"salways", W::Salways, "nnp"},
    Shape{"event", W::Event, "nnp"},
    Shape{"sevent", W::Sevent, "n$p"},
    Shape{"until", W::Until, "pp"},
    Shape{"suntil", W::Suntil, "pp"},
    Shape{"untilw", W::Untilw, "pp"},
    Shape{"suntilw", W::Suntilw, "pp"},
    Shape{"accept", W::Accept, "kp"},
    Shape{"reject", W::Reject, "kp"},
    Shape{"aaccept", W::Aaccept, "kp"},
    Shape{"areject", W::Areject, "kp"},
    Shape{"prop", W::Prop, "np"},
    Shape{"rec", W::Rec, "n"},
    Shape{"detect", W::Detect, "llsx"},
    Shape{"detecton", W::Detect, "cllsx"},
};

// Deep enough for any program a design writes; bounds the recursion.
constexpr unsigned kMaxDepth = 256;

class Parser {
public:
    Parser(std::string_view text, std::uint32_t predicates, std::uint32_t locals,
           std::uint32_t clocks)
        : text_(text), predicates_(predicates), locals_(locals), clocks_(clocks) {}

    std::optional<PropertyProgram> run(std::string* error) {
        PropertyProgram program;
        const auto root = node(program, 0);
        skip();
        const bool trailing = root && at_ != text_.size();
        if (trailing) fail("text after the program");
        if (!root || trailing) {
            if (error) *error = error_;
            return std::nullopt;
        }
        auto top = program.nodes.size() - 1;
        while (program.nodes[top].word == W::Detect)
            top = program.nodes[top].right;
        program.sequence = isSequenceWord(program.nodes[top].word);
        return program;
    }

private:
    void skip() {
        while (at_ < text_.size() &&
               (text_[at_] == ' ' || text_[at_] == '\n' || text_[at_] == '\t'))
            ++at_;
    }
    std::string_view atom() {
        skip();
        const auto start = at_;
        while (at_ < text_.size() && text_[at_] != ' ' && text_[at_] != '(' && text_[at_] != ')' &&
               text_[at_] != '\n' && text_[at_] != '\t')
            ++at_;
        return text_.substr(start, at_ - start);
    }
    std::nullopt_t fail(std::string message) {
        if (error_.empty()) error_ = std::move(message);
        return std::nullopt;
    }
    std::optional<std::uint64_t> number(bool unbounded) {
        const auto word = atom();
        if (unbounded && word == "$") return kPropertyUnbounded;
        std::uint64_t value = 0;
        const auto* begin = word.data();
        const auto* end = begin + word.size();
        const auto [ptr, ec] = std::from_chars(begin, end, value);
        if (word.empty() || ec != std::errc{} || ptr != end || value == kPropertyUnbounded)
            return fail("invalid bound in a property program");
        return value;
    }
    std::optional<std::uint32_t> clock() {
        const auto n = number(false);
        if (!n) return std::nullopt;
        if (*n >= clocks_) return fail("property program clock out of range");
        return static_cast<std::uint32_t>(*n);
    }
    bool close() {
        skip();
        if (at_ >= text_.size() || text_[at_] != ')') {
            fail("property program word needs ')'");
            return false;
        }
        ++at_;
        return true;
    }
    // Parses one node; returns its index, with `want` 's' or 'p' for its kind.
    std::optional<std::uint32_t> node(PropertyProgram& program, unsigned depth, char want = 0) {
        if (depth > kMaxDepth) return fail("property program nested too deeply");
        skip();
        PropertyProgramNode n;
        n.clock = clock_;
        if (at_ < text_.size() && text_[at_] != '(') {
            if (atom() != "true") return fail("unknown atom in a property program");
            n.word = W::True;
        } else {
            if (at_ >= text_.size()) return fail("property program ends early");
            ++at_;
            const auto name = atom();
            if (name == "clk") {
                const auto inner = clock();
                if (!inner) return std::nullopt;
                const auto outer = std::exchange(clock_, *inner);
                const auto child = node(program, depth + 1, want);
                clock_ = outer;
                return child && close() ? child : std::nullopt;
            }
            const auto* shape = static_cast<const Shape*>(nullptr);
            for (const auto& s : kShapes)
                if (s.name == name) shape = &s;
            if (!shape) return fail("unknown word in a property program");
            n.word = shape->word;
            bool firstChild = true, firstLocal = true;
            const auto args = shape->args;
            for (std::size_t i = 0; i < args.size(); ++i) {
                const char arg = args[i];
                if (arg == 'k') {
                    const auto k = number(false);
                    if (!k) return std::nullopt;
                    if (*k >= predicates_) return fail("property program predicate out of range");
                    n.pred = static_cast<std::uint32_t>(*k);
                } else if (arg == 'l') {
                    const auto v = number(false);
                    if (!v) return std::nullopt;
                    if (*v >= locals_) return fail("property program local out of range");
                    (firstLocal ? n.lo : n.hi) = *v;
                    firstLocal = false;
                } else if (arg == 'c') {
                    const auto reads = clock();
                    if (!reads) return std::nullopt;
                    n.clock = *reads;
                } else if (arg == 'n' && i + 1 < args.size() &&
                           (args[i + 1] == 'n' || args[i + 1] == '$')) {
                    // A range: lo, then hi ('$' allows unbounded).
                    const auto lo = number(false);
                    if (!lo) return std::nullopt;
                    const auto hi = number(args[++i] == '$');
                    if (!hi) return std::nullopt;
                    if (*lo > *hi) return fail("property program bounds out of order");
                    n.lo = *lo;
                    n.hi = *hi;
                } else if (arg == 'n') {
                    const auto v = number(false);
                    if (!v) return std::nullopt;
                    n.lo = n.hi = *v;
                } else {
                    if (n.word == W::Prop) {
                        if (std::ranges::contains(props_, n.lo, &Prop::number))
                            return fail("property program number used twice");
                        props_.push_back({n.lo, true, advance_});
                    }
                    const auto before = advance_;
                    if (arg == 'p') advance_ += advance(program, n);
                    const auto child = node(program, depth + 1, arg);
                    advance_ = before;
                    if (!child) return std::nullopt;
                    (firstChild ? n.left : n.right) = *child;
                    firstChild = false;
                    if (n.word == W::Prop)
                        std::ranges::find(props_, n.lo, &Prop::number)->open = false;
                }
            }
            if (n.word == W::Rec) {
                const auto of = std::ranges::find(props_, n.lo, &Prop::number);
                if (of == props_.end() || !of->open)
                    return fail("a recursive instance stands outside its property");
                if (advance_ == of->advance)
                    return fail("a recursive property needs an advance in time");
            }
            if (!close()) return std::nullopt;
        }
        if (want == 's' && !isSequenceWord(n.word))
            return fail("property program needs a sequence here");
        if (want == 'p' && (isSequenceWord(n.word) || n.word == W::Detect))
            return fail("property program needs a property here");
        if (n.word == W::Detect && want != 0 && want != 'x')
            return fail("a detector is only at the top of a property program");
        if (n.word == W::Scope && n.lo > n.hi) return fail("property program locals out of order");
        if ((n.word == W::Weak || n.word == W::Strong) && onlyEmpty(program, n.left))
            return fail("a sequence property must admit a nonempty match");
        if ((n.word == W::Ovl || n.word == W::Fol) && onlyEmpty(program, n.left))
            return fail("an overlapped antecedent must admit a nonempty match");
        if (program.nodes.size() >= UINT32_MAX - 1) return fail("property program too large");
        program.nodes.push_back(n);
        return static_cast<std::uint32_t>(program.nodes.size() - 1);
    }
    // The ticks from the beginning of a property to that of its operand that
    // comes next, at least (16.12.17, F.7).
    static std::uint64_t advance(const PropertyProgram& p, const PropertyProgramNode& n) {
        switch (n.word) {
            case W::Novl:
            case W::Nfol: return least(p, n.left);
            // The operand begins at the last tick of the match.
            case W::Ovl:
            case W::Fol: return less1(least(p, n.left));
            case W::Next:
            case W::Snext:
            case W::Always:
            case W::Salways:
            case W::Event:
            case W::Sevent: return std::min(n.lo, kManyTicks);
            default: return 0;
        }
    }
    // The ticks of the shortest match of a sequence, or fewer.
    static std::uint64_t least(const PropertyProgram& p, std::uint32_t i) {
        const auto& n = p.nodes[i];
        const auto l = [&] { return least(p, n.left); };
        const auto r = [&] { return least(p, n.right); };
        std::uint64_t ticks = 1;
        switch (n.word) {
            case W::Delay: ticks = less1(l() + r() + std::min(n.lo, kManyTicks)); break;
            case W::Rep: ticks = l() * std::min(n.lo, kManyTicks); break;
            case W::Goto:
            case W::Ncons: ticks = n.lo; break;
            case W::And:
            case W::Isect:
            case W::Within: ticks = std::max(l(), r()); break;
            case W::Or: ticks = std::min(l(), r()); break;
            case W::Thru:
            case W::First:
            case W::Scope: ticks = l(); break;
            default: break;
        }
        return std::min(ticks, kManyTicks);
    }
    static std::uint64_t less1(std::uint64_t n) { return n == 0 ? 0 : n - 1; }
    // Whether a sequence can match only empty, or not at all (16.12.22).
    static bool onlyEmpty(const PropertyProgram& p, std::uint32_t i) {
        const auto& n = p.nodes[i];
        switch (n.word) {
            case W::B:
            case W::True:
            case W::Assign:
            case W::Call: return false;
            case W::Scope: return onlyEmpty(p, n.left);
            case W::Rep: return n.hi == 0 || onlyEmpty(p, n.left);
            case W::Goto:
            case W::Ncons: return n.hi == 0;
            case W::Delay: return n.lo < 2 && onlyEmpty(p, n.left) && onlyEmpty(p, n.right);
            case W::Or:
            case W::And: return onlyEmpty(p, n.left) && onlyEmpty(p, n.right);
            case W::Isect: return onlyEmpty(p, n.left) || onlyEmpty(p, n.right);
            case W::Within: return onlyEmpty(p, n.right);
            case W::Thru: return onlyEmpty(p, n.left);
            case W::First: return onlyEmpty(p, n.left);
            default: return false;
        }
    }

    std::string_view text_;
    std::uint32_t predicates_, locals_, clocks_;
    std::uint32_t clock_ = 0;  ///< Of the node being parsed.
    struct Prop {
        std::uint64_t number = 0;
        bool open = false;  ///< The node being parsed is inside it.
        std::uint64_t advance = 0;
    };
    std::vector<Prop> props_;
    std::uint64_t advance_ = 0;  ///< Ticks before the node being parsed, at least.
    static constexpr std::uint64_t kManyTicks = 1U << 20;
    std::size_t at_ = 0;
    std::string error_;
};

}  // namespace

PropertyOperands propertyOperands(std::span<const Operand> operands) {
    using K = Operand::Kind;
    const auto is = [&](std::size_t i, K kind) {
        return i < operands.size() && operands[i].kind == kind;
    };
    PropertyOperands at;
    while (is(at.locals, K::Subroutine))
        ++at.locals;
    at.site = at.locals;
    const auto future = [&](std::size_t i) {
        return is(i, K::Text) && operands[i].text == "future";
    };
    // The slot of a clock has its event after it.
    while (is(at.site, K::Slot) && (future(at.site + 1) || !is(at.site + 1, K::Text)))
        ++at.site;
    at.clocks = at.site + (is(at.site, K::Const) ? 1 : 0);
    at.future = at.clocks;
    while (at.future < operands.size() && !future(at.future))
        ++at.future;
    return at;
}

bool isSequenceWord(PropertyWord word) { return word <= PropertyWord::Ends; }

std::optional<PropertyProgram> parsePropertyProgram(std::string_view text, std::uint32_t predicates,
                                                    std::string* error, std::uint32_t locals,
                                                    std::uint32_t clocks) {
    // The timing words of the first form: a chain of overlapped implications
    // over the predicates in order, or one nonoverlapped implication.
    if (text == "now" || text == "next") {
        if (predicates == 0 || (text == "next" && predicates != 2)) {
            if (error) *error = "invalid concurrent property timing";
            return std::nullopt;
        }
        PropertyProgram program;
        const auto add = [&](PropertyProgramNode n) {
            program.nodes.push_back(n);
            return static_cast<std::uint32_t>(program.nodes.size() - 1);
        };
        auto tail = add({W::B, predicates - 1});
        tail = add({.word = W::Weak, .left = tail});
        for (auto i = predicates - 1; i-- > 0;) {
            const auto antecedent = add({W::B, i});
            tail =
                add({.word = text == "next" ? W::Novl : W::Ovl, .left = antecedent, .right = tail});
        }
        return program;
    }
    return Parser(text, predicates, locals, clocks).run(error);
}

}  // namespace kirimasim::sir
