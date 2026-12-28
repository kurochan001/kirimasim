// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Tests for the SIR data structures, the text writer and the verifier.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fuzz.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/verify.h"

namespace {

using namespace kirimasim::sir;

// Scalar types now default their descriptor to kNone. That initialization
// must remain nonthrowing, including constant objects with static lifetime.
static_assert(noexcept(Type{TypeKind::Real, 0}));
static_assert(noexcept(TypeId{kNone}));
static_assert(noexcept(TypeId{0}));

SourceLoc at(std::uint32_t line, std::uint32_t col = 1) { return {0, line, col}; }

Instr make(Op op, Type t, std::uint32_t r, std::vector<Operand> ops, std::uint32_t line) {
    return {op, t, TempId{r}, std::move(ops), at(line)};
}

Constant constU4(std::uint32_t w, std::uint64_t a, std::uint64_t b = 0) {
    return {u4(w), {a}, {b}};
}

/// The counter of SIR_SPEC.md section 9:
///   always @(posedge clk) if (!rst_n) q <= '0; else q <= q + 1;
Design counter() {
    Design d;
    d.sources = {"counter.sv"};
    d.instances = {{"top", "counter", kNone}};
    d.slots = {
        {"top.clk", u4(1), SlotKind::Var, {}, kObservable, InstanceId{0}, kNone, kNone, 0},
        {"top.rst_n", u4(1), SlotKind::Var, {}, kObservable, InstanceId{0}, kNone, kNone, 0},
        {"top.q", u4(8), SlotKind::Var, {}, kObservable, InstanceId{0}, kNone, kNone, 0},
    };
    d.names = {{"top.clk", SlotId{0}}, {"top.rst_n", SlotId{1}}, {"top.q", SlotId{2}}};
    d.constants = {constU4(8, 0), constU4(8, 1)};
    Process p;
    p.name = "ff_q";
    p.kind = ProcessKind::FfPlain;
    p.triggers = {{{SlotId{0}, 0, 0, 0, 0}, Edge::Pos}};
    p.writes = {{SlotId{2}, 0, 0, 0, 0}};
    p.loc = at(3);
    p.numTemps = 5;
    p.blocks.resize(3);
    p.blocks[0].instrs = {
        make(Op::Load, u4(1), 0, {Operand::slot(SlotId{1})}, 3),
        make(Op::Lnot, u4(1), 1, {Operand::temp(TempId{0})}, 3),
        make(Op::Truth, u4(1), 2, {Operand::temp(TempId{1})}, 3),
        make(Op::BrIf, voidType(), kNone,
             {Operand::temp(TempId{2}), Operand::block(BlockId{1}), Operand::block(BlockId{2})}, 3),
    };
    p.blocks[1].instrs = {
        make(Op::Nba, voidType(), kNone, {Operand::slot(SlotId{2}), Operand::constant(ConstId{0})},
             4),
        make(Op::Ret, voidType(), kNone, {}, 4),
    };
    p.blocks[2].instrs = {
        make(Op::Load, u4(8), 3, {Operand::slot(SlotId{2})}, 5),
        make(Op::Add, u4(8), 4, {Operand::temp(TempId{3}), Operand::constant(ConstId{1})}, 5),
        make(Op::Nba, voidType(), kNone, {Operand::slot(SlotId{2}), Operand::temp(TempId{4})}, 5),
        make(Op::Ret, voidType(), kNone, {}, 5),
    };
    d.processes.push_back(std::move(p));
    return d;
}

bool mentions(const std::vector<VerifyError>& errors, const std::string& text) {
    for (const auto& e : errors)
        if (e.message.find(text) != std::string::npos) return true;
    return false;
}

TEST(Sir, CounterVerifies) {
    const auto errors = verify(counter());
    for (const auto& e : errors)
        ADD_FAILURE() << e.where << ": " << e.message;
    EXPECT_TRUE(errors.empty());
}

TEST(Sir, NetResolverRequiresTopLevelContProcess) {
    Design d = counter();
    Process resolver;
    resolver.name = "top.$resolve";
    resolver.kind = ProcessKind::Cont;
    resolver.netResolver = true;
    resolver.blocks.resize(1);
    resolver.blocks[0].instrs = {make(Op::Ret, voidType(), kNone, {}, 1)};
    d.processes = {resolver};
    EXPECT_TRUE(verify(d).empty());

    d.processes[0].kind = ProcessKind::General;
    EXPECT_TRUE(mentions(verify(d), "a net resolver must be a top-level cont process"));
    d.processes[0].kind = ProcessKind::Cont;
    d.processes[0].parent = Owner::of(ProcessId{0});
    EXPECT_TRUE(mentions(verify(d), "a net resolver must be a top-level cont process"));
}

TEST(Sir, CounterText) {
    const std::string expected = R"(; sir format 0
precision 1ns
source 0 "counter.sv"
instance 0 "top" def="counter" parent=-
slot %s0 "top.clk" : i4<1> var inst=0 flags(observable)
slot %s1 "top.rst_n" : i4<1> var inst=0 flags(observable)
slot %s2 "top.q" : i4<8> var inst=0 flags(observable)

process @0 "ff_q" kind=ff-plain inst=0 trigger=posedge(%s0) writes=%s2 {  ; 0:3:1
bb0:
  %t0 = load i4<1> %s1  ; 0:3:1
  %t1 = lnot i4<1> %t0  ; 0:3:1
  %t2 = truth i4<1> %t1  ; 0:3:1
  br.if %t2, bb1, bb2  ; 0:3:1
bb1:
  nba %s2, const i4<8> 8'h00  ; 0:4:1
  ret  ; 0:4:1
bb2:
  %t3 = load i4<8> %s2  ; 0:5:1
  %t4 = add i4<8> %t3, const i4<8> 8'h01  ; 0:5:1
  nba %s2, %t4  ; 0:5:1
  ret  ; 0:5:1
}
)";
    EXPECT_EQ(toText(counter()), expected);

    Design original = counter();
    original.slots.front().offset = 24;
    original.constants.push_back({Type{TypeKind::Real}, {0x7ff8000000000037ULL}, {}, {}});
    original.constants.push_back({Type{TypeKind::Real}, {0x8000000000000000ULL}, {}, {}});
    original.constants.push_back(
        {u4(65), {std::numeric_limits<std::uint64_t>::max(), 0}, {0, 1}, {}});
    original.constants.push_back({Type{TypeKind::String}, {}, {}, std::string("\0f\xff\t\\\"", 6)});
    original.dumpScopes = {{"top", "top", DumpScopeKind::Module, kNone}};
    original.dumpVars = {{0, "q", "[7:0]", DumpType::Reg, 8, SlotId{2}}};

    auto verified = verifyDesign(std::move(original));
    if (!verified.verified) FAIL() << "fixture did not verify";
    const auto text = print1(*verified.verified);
    if (!text) FAIL() << "cannot serialize fixture";
    ASSERT_TRUE(text->starts_with("sir 1 design{"));
    EXPECT_TRUE(text->contains("\\x00f\\xff\\x09"));
    const auto parsed = parse1("// noncanonical whitespace\n " + *text + "// eof");
    if (!parsed.verified) FAIL() << "cannot read back fixture";
    EXPECT_TRUE(parsed.errors.empty());
    EXPECT_EQ(print1(*parsed.verified), text);
    const auto& first = verified.verified->design();
    const auto& second = parsed.verified->design();
    ASSERT_EQ(first.constants.size(), second.constants.size());
    for (std::size_t i = 0; i < first.constants.size(); ++i) {
        EXPECT_EQ(first.constants[i].type, second.constants[i].type);
        EXPECT_EQ(first.constants[i].aWords, second.constants[i].aWords);
        EXPECT_EQ(first.constants[i].bWords, second.constants[i].bWords);
        EXPECT_EQ(first.constants[i].bytes, second.constants[i].bytes);
    }
    EXPECT_EQ(second.slots.front().offset, 0U);
    ASSERT_EQ(second.dumpVars.size(), 1U);
    EXPECT_EQ(second.dumpVars.front().range, "[7:0]");
    EXPECT_EQ(second.dumpVars.front().slot, SlotId{2});

    const auto checkBadField = [&](std::string_view before, std::string_view change,
                                   std::string_view diagnostic) {
        std::string invalid = *text;
        const auto matching = invalid.find(before);
        ASSERT_NE(matching, std::string::npos);
        invalid.replace(matching, before.size(), change);
        const auto result = parse1(invalid);
        EXPECT_FALSE(result.verified);
        ASSERT_FALSE(result.errors.empty());
        EXPECT_TRUE(result.errors.front().message.contains(diagnostic))
            << result.errors.front().message;
    };
    checkBadField("sir 1", "sir 2", "expected sir 1");
    checkBadField("timePrecision=-9;", "", "missing record field");
    checkBadField("timePrecision=-9;", "timePrecision=-9;timePrecision=-8;",
                  "duplicate record field");
    checkBadField("timePrecision=-9;", "precision=-9;", "unknown record field");
    checkBadField("timePrecision=-9;", "timePrecision=3;", "time precision must be");
    checkBadField("numTemps=5;", "numTemps=4294967295;", "verifier limits");
    checkBadField("18446744073709551615", "18446744073709551616", "out-of-range integer");
    checkBadField("object=none;", "object=4294967295;", "reserved numeric ID");
    checkBadField("\\xff", "\\xgg", "expected two hex digits");
    checkBadField("readOnlyRef=false", "readOnlyRef=unknown", "expected boolean");
    checkBadField("operands=[slot{", "operands=[unknown{", "unexpected record tag");
    EXPECT_FALSE(parse1(*text + " trailing").verified);
    EXPECT_FALSE(parse1(std::string_view(*text).substr(0, text->size() - 2)).verified);

    Design large = counter();
    large.constants.push_back(
        {Type{TypeKind::String}, {}, {}, std::string(kMaxTextV1Bytes / 4, '\0')});
    auto largeVerified = verifyDesign(std::move(large));
    if (!largeVerified.verified) FAIL() << "large fixture did not verify";
    EXPECT_FALSE(print1(*largeVerified.verified));
    std::string refusal;
    EXPECT_FALSE(print1(*largeVerified.verified, &refusal));
    const auto identity = print1WithSourceOrdinals(*largeVerified.verified);
    if (!identity) FAIL() << "cannot serialize large coverage identity";
    EXPECT_GT(identity->size(), kMaxTextV1Bytes);
    EXPECT_TRUE(identity->contains("sources=[\"0\"];"));
    EXPECT_TRUE(identity->ends_with("}\n"));
    EXPECT_FALSE(parse1(*identity).verified);
    // The identity replaces the only source name, "counter.sv", with "0".
    const auto bytes =
        identity->size() + largeVerified.verified->design().sources.front().size() - 1;
    EXPECT_EQ(refusal, "its text of " + std::to_string(bytes) +
                           " bytes passes the limit of 268435456 bytes (CLI.md 2.3)");
}

TEST(Sir, Format1RoundTripsPastTheOldTextLimit) {
    Design d;
    d.instances = {{"top", "top", kNone}};
    for (char c = 'a'; c <= 'i'; ++c) {
        Slot slot;
        slot.name = std::string(std::size_t{8} << 20, c);
        slot.type = u2(8);
        slot.instance = InstanceId{0};
        d.slots.push_back(std::move(slot));
    }
    auto original = verifyDesign(std::move(d));
    if (!original.verified) FAIL() << "large fixture did not verify";
    std::string refusal = "previous refusal";
    const auto text = print1(*original.verified, &refusal);
    if (!text) FAIL() << refusal;
    EXPECT_TRUE(refusal.empty());
    EXPECT_GT(text->size(), std::size_t{64} << 20);
    EXPECT_LT(text->size(), kMaxTextV1Bytes);
    const auto parsed = parse1(*text);
    if (!parsed.verified) FAIL() << "cannot read back large fixture";
    EXPECT_TRUE(parsed.errors.empty());
    EXPECT_EQ(print1(*parsed.verified), text);
}

TEST(Sir, Format1ReportsListStorageInBytes) {
    // Empty names take only three bytes each in the text, but a string each in memory.
    constexpr std::size_t count = (std::size_t{256} << 20) / sizeof(std::string) + 1;
    Design d;
    d.sources.resize(count);
    auto original = verifyDesign(std::move(d));
    if (!original.verified) FAIL() << "source list fixture did not verify";
    std::string refusal;
    EXPECT_FALSE(print1(*original.verified, &refusal));
    EXPECT_EQ(refusal, "its lists take " + std::to_string(count * sizeof(std::string)) +
                           " bytes, over the limit of 268435456 bytes (SIR_SPEC, format 1)");
}

TEST(Sir, TextIsDeterministic) { EXPECT_EQ(toText(counter()), toText(counter())); }

Design scopedProcess() {
    Design d;
    d.sources = {"scoped.sv"};
    d.instances = {{"top", "top", kNone}};
    d.numScopes = 1;
    Process p;
    p.name = "top.initial0";
    p.loc = at(1);
    p.outermostScope = 0;
    p.blocks.resize(2);
    p.blocks[0].instrs = {
        make(Op::ScopeEnter, voidType(), kNone, {Operand::scope(0), Operand::block(BlockId{1})}, 1),
        make(Op::ScopeLeave, voidType(), kNone, {Operand::scope(0)}, 1),
        make(Op::Br, voidType(), kNone, {Operand::block(BlockId{1})}, 1),
    };
    p.blocks[1].instrs = {make(Op::Ret, voidType(), kNone, {}, 1)};
    d.processes.push_back(std::move(p));
    return d;
}

TEST(Sir, OutermostScopeAssociationIsNumericAndOptional) {
    Design d = scopedProcess();
    EXPECT_TRUE(verify(d).empty());
    ASSERT_TRUE(d.processes[0].outermostScope);
    EXPECT_EQ(d.processes[0].outermostScope, 0U);
    const std::string text = toText(d);
    d.processes[0].outermostScope.reset();
    EXPECT_TRUE(verify(d).empty());
    EXPECT_EQ(toText(d), text);  // The partial format-0 dump omits this metadata.
}

TEST(Sir, OutermostScopeAssociationNeedsAnOwnedValidScope) {
    Design d = scopedProcess();
    d.processes[0].outermostScope = 1;
    EXPECT_TRUE(mentions(verify(d), "outermost scope out of range"));
    d.numScopes = 2;
    EXPECT_TRUE(mentions(verify(d), "outermost scope has no entry in the process"));
    d.processes[0].outermostScope = 0;
    for (const auto kind : {ProcessKind::Cont, ProcessKind::StaticInit, ProcessKind::Override,
                            ProcessKind::Postponed}) {
        d.processes[0].kind = kind;
        EXPECT_TRUE(mentions(verify(d), "outermost scope needs a procedure or fork process"));
    }
}

TEST(Sir, ConstantText) {
    EXPECT_EQ(constantText(constU4(4, 0b1010)), "4'ha");
    // 4'b1x0z: bit 3 = 1, bit 2 = x, bit 1 = 0, bit 0 = z.
    EXPECT_EQ(constantText(constU4(4, 0b1100, 0b0101)), "4'b1x0z");
    EXPECT_EQ(constantText({u2(9), {0x1ff}, {}}), "9'h1ff");
}

TEST(Sir, MissingTerminator) {
    Design d = counter();
    d.processes[0].blocks[1].instrs.pop_back();
    EXPECT_TRUE(mentions(verify(d), "does not end with a terminator"));
}

TEST(Sir, TerminatorInTheMiddle) {
    Design d = counter();
    auto& instrs = d.processes[0].blocks[1].instrs;
    instrs.insert(instrs.begin(), make(Op::Ret, voidType(), kNone, {}, 4));
    EXPECT_TRUE(mentions(verify(d), "is not the last instruction"));
}

TEST(Sir, UnreachableBlock) {
    Design d = counter();
    d.processes[0].blocks.push_back({{}, {make(Op::Ret, voidType(), kNone, {}, 6)}});
    EXPECT_TRUE(mentions(verify(d), "unreachable"));
}

TEST(Sir, UseBeforeDefinition) {
    Design d = counter();
    // bb1 does not see %t3, which is defined in bb2.
    auto& instrs = d.processes[0].blocks[1].instrs;
    instrs[0] =
        make(Op::Nba, voidType(), kNone, {Operand::slot(SlotId{2}), Operand::temp(TempId{3})}, 4);
    EXPECT_TRUE(mentions(verify(d), "not defined before use"));
}

/// An initial process with these edges between its blocks, at most two from
/// each. Block b loads %tb and, if it branches, its condition %t(n + b).
Design graph(const std::vector<std::vector<std::uint32_t>>& edges) {
    Design d = counter();
    Process& p = d.processes[0];
    const auto n = static_cast<std::uint32_t>(edges.size());
    p.kind = ProcessKind::Initial;
    p.triggers.clear();
    p.writes.clear();
    p.numTemps = 2 * n;
    p.blocks.assign(n, {});
    for (std::uint32_t b = 0; b < n; ++b) {
        auto& instrs = p.blocks[b].instrs;
        instrs = {make(Op::Load, u4(1), b, {Operand::slot(SlotId{0})}, b + 1)};
        if (edges[b].empty()) {
            instrs.push_back(make(Op::Ret, voidType(), kNone, {}, b + 1));
        } else if (edges[b].size() == 1) {
            instrs.push_back(
                make(Op::Br, voidType(), kNone, {Operand::block(BlockId{edges[b][0]})}, b + 1));
        } else {
            instrs.push_back(make(Op::Truth, u4(1), n + b, {Operand::temp(TempId{b})}, b + 1));
            instrs.push_back(
                make(Op::BrIf, voidType(), kNone,
                     {Operand::temp(TempId{n + b}), Operand::block(BlockId{edges[b][0]}),
                      Operand::block(BlockId{edges[b][1]})},
                     b + 1));
        }
    }
    return d;
}

/// Adds to block `to` a use of the temporary that block `from` loads.
void use(Design& d, std::uint32_t from, std::uint32_t to) {
    Process& p = d.processes[0];
    const std::uint32_t result = p.numTemps++;
    auto& instrs = p.blocks[to].instrs;
    instrs.insert(instrs.begin() + 1,
                  make(Op::Lnot, u4(1), result, {Operand::temp(TempId{from})}, 9));
}

/// The successors of the blocks of some bodies.
std::vector<std::vector<std::vector<std::uint32_t>>> controlGraphs() {
    return {
        {{1, 2}, {3}, {3}, {}},                              // both ways meet
        {{1}, {2, 3}, {1}, {}},                              // a loop
        {{1}, {2, 4}, {3, 4}, {1}, {}},                      // a loop with two exits
        {{1, 2}, {2, 3}, {1, 3}, {}},                        // a loop entered at two places
        {{1}, {2, 6}, {3}, {4, 5}, {3}, {1}, {}},            // a loop in a loop
        {{4}, {3}, {1, 3}, {}, {2, 1}},                      // not in the order of the paths
        {{1, 5}, {2, 3}, {4}, {4, 6}, {1, 7}, {6}, {7}, {}}  // ways that meet at different depths
    };
}

// SIR_SPEC.md 10, rule 4: the definition of a temporary comes before its uses
// on every path. The paths themselves say which uses these are: those that no
// path reaches without the block of the definition.
TEST(Sir, UsesFollowTheirDefinitionOnEveryPath) {
    const auto graphs = controlGraphs();
    for (std::size_t g = 0; g < graphs.size(); ++g) {
        const auto& edges = graphs[g];
        const Design plain = graph(edges);
        ASSERT_TRUE(verify(plain).empty()) << "graph " << g;
        const auto n = static_cast<std::uint32_t>(edges.size());
        for (std::uint32_t from = 0; from < n; ++from) {
            std::vector<bool> without(n);
            std::vector<std::uint32_t> work;
            if (from != 0) work.push_back(0), without[0] = true;
            while (!work.empty()) {
                const auto b = work.back();
                work.pop_back();
                for (const auto next : edges[b])
                    if (next != from && !without[next]) without[next] = true, work.push_back(next);
            }
            for (std::uint32_t to = 0; to < n; ++to) {
                if (to == from) continue;
                Design d = plain;
                use(d, from, to);
                EXPECT_EQ(mentions(verify(d), "not defined before use"), without[to])
                    << "graph " << g << ", from bb" << from << " to bb" << to;
            }
        }
    }
}

// The same rule: no wait is crossed from the definition to the use. Each
// block with one way out waits in turn, and the paths say again which uses
// are wrong.
TEST(Sir, UsesDoNotCrossAWait) {
    std::size_t crossing = 0, clean = 0;
    const auto graphs = controlGraphs();
    for (std::size_t g = 0; g < graphs.size(); ++g) {
        const auto& edges = graphs[g];
        const auto n = static_cast<std::uint32_t>(edges.size());
        for (std::uint32_t wait = 0; wait < n; ++wait) {
            if (edges[wait].size() != 1) continue;
            Design plain = graph(edges);
            plain.processes[0].blocks[wait].instrs.back() =
                make(Op::WaitDelay, voidType(), kNone,
                     {Operand::constant(ConstId{1}), Operand::block(BlockId{edges[wait][0]})}, 7);
            ASSERT_TRUE(verify(plain).empty()) << "graph " << g << ", wait in bb" << wait;
            for (std::uint32_t from = 0; from < n; ++from) {
                // A block and whether the wait was crossed on the way to it.
                std::vector<bool> seen(std::size_t{2} * n);
                std::vector<std::uint32_t> work;
                const auto leave = [&](std::uint32_t b, bool waited) {
                    for (const auto next : edges[b]) {
                        const auto state = 2 * next + (waited || b == wait ? 1U : 0U);
                        if (next != from && !seen[state]) seen[state] = true, work.push_back(state);
                    }
                };
                leave(from, false);
                while (!work.empty()) {
                    const auto state = work.back();
                    work.pop_back();
                    leave(state / 2, state % 2 == 1);
                }
                for (std::uint32_t to = 0; to < n; ++to) {
                    if (to == from) continue;
                    Design d = plain;
                    use(d, from, to);
                    const auto errors = verify(d);
                    if (mentions(errors, "not defined before use")) continue;
                    const bool wrong = seen[2 * to + 1];
                    EXPECT_EQ(mentions(errors, "is used after a wait"), wrong)
                        << "graph " << g << ", wait in bb" << wait << ", from bb" << from
                        << " to bb" << to;
                    ++(wrong ? crossing : clean);
                }
            }
        }
    }
    EXPECT_GT(crossing, 0U);
    EXPECT_GT(clean, 0U);
}

// The time for the rule grows with the size of the body, not with its square:
// a table of all pairs of these blocks alone would take about a gigabyte.
TEST(Sir, ABodyOfManyBlocksVerifies) {
    constexpr std::uint32_t kIfs = 30000;
    std::vector<std::vector<std::uint32_t>> edges;
    for (std::uint32_t k = 0; k < kIfs; ++k) {
        edges.push_back({3 * k + 1, 3 * k + 2});
        edges.push_back({3 * k + 3});
        edges.push_back({3 * k + 3});
    }
    edges.emplace_back();
    EXPECT_TRUE(verify(graph(edges)).empty());
}

TEST(Sir, TempDefinedTwice) {
    Design d = counter();
    d.processes[0].blocks[2].instrs[1].result = TempId{3};
    EXPECT_TRUE(mentions(verify(d), "defined twice"));
}

TEST(Sir, WaitInFlipFlop) {
    Design d = counter();
    auto& instrs = d.processes[0].blocks[1].instrs;
    instrs.back() = make(Op::WaitDelay, voidType(), kNone,
                         {Operand::constant(ConstId{1}), Operand::block(BlockId{2})}, 4);
    EXPECT_TRUE(mentions(verify(d), "wait.delay in a ff-plain process"));
}

TEST(Sir, WaitInInitialIsAllowed) {
    Design d = counter();
    d.processes[0].kind = ProcessKind::Initial;
    d.processes[0].triggers.clear();
    auto& instrs = d.processes[0].blocks[1].instrs;
    instrs.back() = make(Op::WaitDelay, voidType(), kNone,
                         {Operand::constant(ConstId{1}), Operand::block(BlockId{2})}, 4);
    EXPECT_TRUE(verify(d).empty());
}

TEST(Sir, AlwaysFfNeedsAnEventControl) {
    Design d = counter();
    d.processes[0].kind = ProcessKind::Ff;
    d.processes[0].triggers.clear();
    EXPECT_TRUE(mentions(verify(d), "exactly one event control"));
}

TEST(Sir, StoreTypeMismatch) {
    Design d = counter();
    // A 1-bit value stored into the 8-bit q.
    d.processes[0].blocks[2].instrs[2] =
        make(Op::Nba, voidType(), kNone, {Operand::slot(SlotId{2}), Operand::temp(TempId{0})}, 5);
    EXPECT_TRUE(mentions(verify(d), "does not fit"));
}

TEST(Sir, AddNeedsMatchingTypes) {
    Design d = counter();
    d.processes[0].blocks[2].instrs[1].type = u4(9);
    EXPECT_TRUE(mentions(verify(d), "same integral type"));
}

TEST(Sir, MatchMaskTakesTwoValuesAndAKind) {
    // VALUE_SEMANTICS.md 4.2: casez and casex matching gives i2<1>.
    Design d = counter();
    auto& instrs = d.processes[0].blocks[2].instrs;
    d.processes[0].numTemps = 6;
    const auto match = [](Type t, const char* kind) {
        return make(Op::MatchMask, t, 5,
                    {Operand::temp(TempId{3}), Operand::constant(ConstId{1}), Operand::str(kind)},
                    5);
    };
    instrs.insert(instrs.begin() + 1, match(u2(1), "casez"));
    EXPECT_TRUE(verify(d).empty());
    EXPECT_NE(toText(d).find("match.mask i2<1> %t3, const i4<8> 8'h01, \"casez\""),
              std::string::npos);
    instrs[1] = match(u2(1), "case");
    EXPECT_TRUE(mentions(verify(d), "casez or casex"));
    instrs[1] = match(u4(1), "casex");
    EXPECT_TRUE(mentions(verify(d), "result must be i2<1>"));
}

TEST(Sir, ReportDeferTakesTheTextsOf10_4) {
    // SIR_SPEC.md 5.2; the texts are those of SYSTEM_TASKS.md 10.4, and the
    // scope is a name (SIR_SPEC.md 2).
    Design d = counter();
    auto& instrs = d.processes[0].blocks[2].instrs;
    const auto report = [](const char* construct, const char* content, const char* scope) {
        return make(Op::ReportDefer, voidType(), kNone,
                    {Operand::str(construct), Operand::str(content), Operand::name(scope)}, 5);
    };
    instrs.insert(instrs.begin(), report("unique case", "no item matches", "top.blk"));
    EXPECT_TRUE(verify(d).empty());
    EXPECT_NE(toText(d).find("report.defer \"unique case\", \"no item matches\", name \"top.blk\""),
              std::string::npos);
    // A text, as in SIR saved before names, is still a scope.
    instrs[0].operands[2] = Operand::str("top.blk");
    EXPECT_TRUE(verify(d).empty());
    instrs[0] = report("unique case", "something else", "top.blk");
    EXPECT_TRUE(mentions(verify(d), "SYSTEM_TASKS.md 10.4"));
    instrs[0] = report("final case", "no item matches", "top.blk");
    EXPECT_TRUE(mentions(verify(d), "SYSTEM_TASKS.md 10.4"));
    instrs[0] = report("unique case", "no item matches", "");
    EXPECT_TRUE(mentions(verify(d), "a scope"));
}

TEST(Sir, SlotRangeOutOfBounds) {
    Design d = counter();
    d.processes[0].blocks[2].instrs[0] =
        make(Op::Load, u4(4), 3, {Operand::slot(SlotId{2}, 6, 4)}, 5);
    EXPECT_TRUE(mentions(verify(d), "slot range is invalid"));
}

TEST(Sir, PartOfASlotIsUnsigned) {
    Design d = counter();
    d.slots[2].type = s4(8);
    // Bits [3:0] of a signed slot read as unsigned (like a part-select).
    d.processes[0].blocks[2].instrs[0] =
        make(Op::Load, u4(4), 3, {Operand::slot(SlotId{2}, 0, 4)}, 5);
    d.processes[0].blocks[2].instrs[1] = make(Op::Zext, u4(8), 4, {Operand::temp(TempId{3})}, 5);
    const auto errors = verify(d);
    EXPECT_FALSE(mentions(errors, "load"));
}

TEST(Sir, ConstantHighBitsMustBeZero) {
    Design d = counter();
    d.constants[0] = constU4(8, 0x100);
    EXPECT_TRUE(mentions(verify(d), "bits above the width"));
}

TEST(Sir, MissingSourceLocation) {
    Design d = counter();
    d.processes[0].blocks[0].instrs[0].loc = {};
    EXPECT_TRUE(mentions(verify(d), "no source location"));
}

TEST(Sir, DuplicateSlotName) {
    Design d = counter();
    d.slots[1].name = "top.clk";
    EXPECT_TRUE(mentions(verify(d), "not unique"));
}

TEST(Sir, TimePrecision) {
    // The global time precision is printed as a unit and kept within
    // 1fs..100s (SCHEDULER_SPEC.md 1).
    Design d = counter();
    d.timePrecision = -11;
    EXPECT_TRUE(verify(d).empty());
    EXPECT_NE(toText(d).find("\nprecision 10ps\n"), std::string::npos);
    d.timePrecision = -16;
    EXPECT_TRUE(mentions(verify(d), "time precision"));
    d.timePrecision = 3;
    EXPECT_TRUE(mentions(verify(d), "time precision"));
}

TEST(Sir, DomainFollowsTheType) {
    // The domain is not stored; it follows from the declared type (SIR_SPEC.md 3.2).
    EXPECT_EQ(domainOf(u2(8)), Domain::Two);
    EXPECT_EQ(domainOf(s4(8)), Domain::Four);
    EXPECT_EQ(domainOf({TypeKind::ShortReal, 0}), Domain::Real);
    EXPECT_EQ(domainOf({TypeKind::String, 0}), Domain::Handle);
}

// ---- M3b: block parameters, frames, arrays, tables (SIR_SPEC.md 2888a21) ----

Constant constS2(std::uint32_t w, std::uint64_t a) { return {s2(w), {a}, {}, {}}; }

/// SIR_SPEC.md section 9, second example:
///   initial for (int i = 0; i < 3; i++) #5 q = i;
/// i is a frame variable because it lives across the wait.
Design loopWithWait() {
    Design d = counter();
    d.processes.clear();
    d.constants = {constS2(32, 0), constS2(32, 3), {u2(64), {5}, {}, {}}, constS2(32, 1)};
    Process p;
    p.name = "counter.initial0";
    p.kind = ProcessKind::Initial;
    p.writes = {{SlotId{2}, 0, 0, 0, 0}};
    p.frame = {{"i", s2(32), kNone}};
    p.loc = at(1);
    p.numTemps = 6;
    p.blocks.resize(5);
    p.blocks[0].instrs = {
        make(Op::Fstore, voidType(), kNone,
             {Operand::frame(FrameVarId{0}), Operand::constant(ConstId{0})}, 1),
        make(Op::Br, voidType(), kNone, {Operand::block(BlockId{1})}, 1),
    };
    p.blocks[1].instrs = {
        make(Op::Fload, s2(32), 0, {Operand::frame(FrameVarId{0})}, 1),
        make(Op::Lt, u2(1), 1, {Operand::temp(TempId{0}), Operand::constant(ConstId{1})}, 1),
        make(Op::BrIf, voidType(), kNone,
             {Operand::temp(TempId{1}), Operand::block(BlockId{2}), Operand::block(BlockId{4})}, 1),
    };
    p.blocks[2].instrs = {
        make(Op::WaitDelay, voidType(), kNone,
             {Operand::constant(ConstId{2}), Operand::block(BlockId{3})}, 1),
    };
    p.blocks[3].instrs = {
        make(Op::Fload, s2(32), 2, {Operand::frame(FrameVarId{0})}, 1),
        make(Op::Trunc, u2(8), 3, {Operand::temp(TempId{2})}, 1),
        make(Op::To4, u4(8), 4, {Operand::temp(TempId{3})}, 1),
        make(Op::Store, voidType(), kNone, {Operand::slot(SlotId{2}), Operand::temp(TempId{4})}, 1),
        make(Op::Add, s2(32), 5, {Operand::temp(TempId{2}), Operand::constant(ConstId{3})}, 1),
        make(Op::Fstore, voidType(), kNone,
             {Operand::frame(FrameVarId{0}), Operand::temp(TempId{5})}, 1),
        make(Op::Br, voidType(), kNone, {Operand::block(BlockId{1})}, 1),
    };
    p.blocks[4].instrs = {make(Op::Ret, voidType(), kNone, {}, 1)};
    d.processes.push_back(std::move(p));
    return d;
}

/// A loop without waits whose counter is a block parameter:
///   bb0: br bb1(0)   bb1(%t0): if (%t0 < 4) { br bb1(%t0 + 1) } else ret
Design loopWithParam() {
    Design d = counter();
    d.processes.clear();
    d.constants = {constS2(32, 0), constS2(32, 4), constS2(32, 1)};
    Process p;
    p.name = "counter.initial0";
    p.kind = ProcessKind::Initial;
    p.loc = at(1);
    p.numTemps = 3;
    p.blocks.resize(4);
    p.blocks[0].instrs = {
        make(Op::Br, voidType(), kNone,
             {Operand::block(BlockId{1}, 1), Operand::constant(ConstId{0})}, 1),
    };
    p.blocks[1].params = {{TempId{0}, s2(32)}};
    p.blocks[1].instrs = {
        make(Op::Lt, u2(1), 1, {Operand::temp(TempId{0}), Operand::constant(ConstId{1})}, 1),
        make(Op::BrIf, voidType(), kNone,
             {Operand::temp(TempId{1}), Operand::block(BlockId{2}), Operand::block(BlockId{3})}, 1),
    };
    p.blocks[2].instrs = {
        make(Op::Add, s2(32), 2, {Operand::temp(TempId{0}), Operand::constant(ConstId{2})}, 1),
        make(Op::Br, voidType(), kNone, {Operand::block(BlockId{1}, 1), Operand::temp(TempId{2})},
             1),
    };
    p.blocks[3].instrs = {make(Op::Ret, voidType(), kNone, {}, 1)};
    d.processes.push_back(std::move(p));
    return d;
}

void expectClean(const Design& d) {
    const auto errors = verify(d);
    for (const auto& e : errors)
        ADD_FAILURE() << e.where << ": " << e.message;
    EXPECT_TRUE(errors.empty());
}

TEST(Sir, LoopWithWaitVerifies) { expectClean(loopWithWait()); }

TEST(Sir, LoopWithParamVerifies) { expectClean(loopWithParam()); }

TEST(Sir, LoopText) {
    const std::string text = toText(loopWithWait());
    EXPECT_NE(text.find("process @0 \"counter.initial0\" kind=initial inst=0 writes=%s2 {"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("  frame %f0 \"i\" : s2<32>\n"), std::string::npos) << text;
    EXPECT_NE(text.find("  fstore %f0, const s2<32> 32'h00000000"), std::string::npos) << text;
    EXPECT_NE(text.find("  wait.delay const i2<64> 64'h0000000000000005, bb3"), std::string::npos)
        << text;

    const std::string params = toText(loopWithParam());
    EXPECT_NE(params.find("  br bb1(const s2<32> 32'h00000000)"), std::string::npos) << params;
    EXPECT_NE(params.find("bb1(%t0: s2<32>):\n"), std::string::npos) << params;
    EXPECT_NE(params.find("  br bb1(%t2)"), std::string::npos) << params;
}

TEST(Sir, TempUsedAfterAWait) {
    Design d = loopWithWait();
    // Use %t0 (read before the wait) after the wait instead of reading again.
    d.processes[0].blocks[3].instrs[1] = make(Op::Trunc, u2(8), 3, {Operand::temp(TempId{0})}, 1);
    EXPECT_TRUE(mentions(verify(d), "temp %t0 is used after a wait"));
}

TEST(Sir, BlockArgumentCount) {
    Design d = loopWithParam();
    d.processes[0].blocks[2].instrs[1] =
        make(Op::Br, voidType(), kNone, {Operand::block(BlockId{1})}, 1);
    EXPECT_TRUE(mentions(verify(d), "bb1 takes 1 arguments"));
}

TEST(Sir, BlockArgumentType) {
    Design d = loopWithParam();
    d.constants[0] = {u2(32), {0}, {}, {}};
    EXPECT_TRUE(mentions(verify(d), "argument 0 of bb1 has the wrong type"));
}

TEST(Sir, EntryBlockHasNoParameters) {
    Design d = loopWithParam();
    d.processes[0].blocks[0].params = {{TempId{2}, s2(32)}};
    EXPECT_TRUE(mentions(verify(d), "entry block has parameters"));
}

TEST(Sir, BlockAfterAWaitTakesNoArguments) {
    Design d = loopWithWait();
    d.processes[0].blocks[3].params = {{TempId{0}, s2(32)}};
    d.processes[0].blocks[1].instrs[0] =
        make(Op::Fload, s2(32), 1, {Operand::frame(FrameVarId{0})}, 1);
    EXPECT_TRUE(mentions(verify(d), "the block after a wait takes no arguments"));
}

TEST(Sir, FrameVariableOutOfRange) {
    Design d = loopWithWait();
    d.processes[0].blocks[0].instrs[0] =
        make(Op::Fstore, voidType(), kNone,
             {Operand::frame(FrameVarId{1}), Operand::constant(ConstId{0})}, 1);
    EXPECT_TRUE(mentions(verify(d), "frame variable out of range"));
}

TEST(Sir, WriteOutsideTheWriteSet) {
    Design d = loopWithWait();
    d.processes[0].writes.clear();
    EXPECT_TRUE(mentions(verify(d), "outside the write set"));
}

TEST(Sir, AlwaysCombWritesAreExclusive) {
    // Rule 6: an always_comb writes q, and so does the ff-plain process.
    Design d = counter();
    Process c;
    c.name = "comb_q";
    c.kind = ProcessKind::Comb;
    c.writes = {{SlotId{2}, 0, 0, 4, 4}};
    c.loc = at(7);
    c.blocks.resize(1);
    c.blocks[0].instrs = {
        make(Op::Store, voidType(), kNone,
             {Operand::slot(SlotId{2}, 4, 4), Operand::constant(ConstId{2})}, 7),
        make(Op::Ret, voidType(), kNone, {}, 7),
    };
    d.constants.push_back({u4(4), {0}, {0}, {}});
    d.processes.push_back(std::move(c));
    EXPECT_TRUE(mentions(verify(d), "also writes"));
    // Disjoint bits are fine.
    d.processes[0].writes = {{SlotId{2}, 0, 0, 0, 4}};
    d.processes[0].blocks[1].instrs[0] =
        make(Op::Nba, voidType(), kNone,
             {Operand::slot(SlotId{2}, 0, 4), Operand::constant(ConstId{2})}, 4);
    d.processes[0].blocks[2].instrs[2] =
        make(Op::Nba, voidType(), kNone,
             {Operand::slot(SlotId{2}, 0, 4), Operand::constant(ConstId{2})}, 5);
    expectClean(d);
}

TEST(Sir, TwoContinuousAssignmentsToAVariable) {
    Design d = counter();
    d.processes.clear();
    for (int i = 0; i < 2; ++i) {
        Process c;
        c.name = "assign" + std::to_string(i);
        c.kind = ProcessKind::Cont;
        c.writes = {{SlotId{2}, 0, 0, 0, 0}};
        c.drives = c.writes;
        c.loc = at(8);
        c.blocks.resize(1);
        c.blocks[0].instrs = {
            make(Op::Store, voidType(), kNone,
                 {Operand::slot(SlotId{2}), Operand::constant(ConstId{1})}, 8),
            make(Op::Ret, voidType(), kNone, {}, 8),
        };
        d.processes.push_back(std::move(c));
    }
    EXPECT_TRUE(mentions(verify(d), "also writes"));
    d.slots[2].kind = SlotKind::Wire;  // nets may have several drivers
    expectClean(d);
}

TEST(Sir, WritesOfFunctionsContinuousAssignmentsCall) {
    // Two continuous assignments drive slots 0 and 1, and a function each
    // calls writes slot 2: a procedural write of each, no clash (6.5,
    // SIR_SPEC.md 3.4). Driving slot 2 too would be one.
    Design d = counter();
    d.processes.clear();
    for (std::uint32_t i = 0; i < 2; ++i) {
        Process c;
        c.name = "assign" + std::to_string(i);
        c.kind = ProcessKind::Cont;
        c.writes = {{SlotId{i}, 0, 0, 0, 0}, {SlotId{2}, 0, 0, 0, 0}};
        c.drives = {{SlotId{i}, 0, 0, 0, 0}};
        c.loc = at(8);
        c.blocks.resize(1);
        c.blocks[0].instrs = {make(Op::Ret, voidType(), kNone, {}, 8)};
        d.processes.push_back(std::move(c));
    }
    expectClean(d);
    d.processes[1].drives.push_back({SlotId{2}, 0, 0, 0, 0});
    expectClean(d);  // one continuous assignment and procedural writes
    d.processes[0].drives.push_back({SlotId{2}, 0, 0, 0, 0});
    EXPECT_TRUE(mentions(verify(d), "also writes"));
}

TEST(Sir, OnlyContinuousAssignmentsDriveWhatTheyWrite) {
    Design d = counter();
    d.processes[0].drives = {{SlotId{2}, 0, 0, 0, 0}};
    EXPECT_TRUE(mentions(verify(d), "only a cont process drives"));
    d.processes[0].kind = ProcessKind::Cont;
    d.processes[0].triggers.clear();
    d.processes[0].drives = {{SlotId{0}, 0, 0, 0, 0}};
    EXPECT_TRUE(mentions(verify(d), "drives a range it does not write"));
}

TEST(Sir, WritesThroughVirtualInterfacesAreNoConflict) {
    // always_comb writes slot 2 through a virtual interface, and another
    // process writes it: each run writes one instance's variable (25.9,
    // SIR_SPEC.md 3.4), so rule 6 leaves the range out.
    Design d = counter();
    d.processes.clear();
    for (const ProcessKind kind : {ProcessKind::Comb, ProcessKind::Initial}) {
        Process p;
        p.name = kind == ProcessKind::Comb ? "comb" : "initial";
        p.kind = kind;
        p.writes = {{SlotId{2}, 0, 0, 0, 0}};
        p.loc = at(8);
        p.blocks.resize(1);
        p.blocks[0].instrs = {make(Op::Ret, voidType(), kNone, {}, 8)};
        d.processes.push_back(std::move(p));
    }
    EXPECT_TRUE(mentions(verify(d), "also writes"));
    for (Process& p : d.processes) {
        p.through = p.writes;
        expectClean(d);
        EXPECT_NE(toText(d).find(" through=%s2"), std::string::npos);
        p.through.clear();
    }
    // Another range of the same slot is a certain write still.
    d.processes[0].writes.push_back({SlotId{2}, 0, 0, 0, 1});
    d.processes[0].through = {{SlotId{2}, 0, 0, 0, 0}};
    EXPECT_TRUE(mentions(verify(d), "also writes"));
    d.processes[0].writes.pop_back();
    d.processes[0].through = {{SlotId{0}, 0, 0, 0, 0}};
    EXPECT_TRUE(mentions(verify(d), "writes through an interface a range it does not write"));
}

/// Rule 6 as it was first checked: every pair of processes, and every pair
/// of their writes. The reference for the sweep the verifier does instead.
std::vector<std::string> conflictsByPairs(const Design& d) {
    const auto overlap = [](std::uint32_t a, std::uint32_t na, std::uint32_t b, std::uint32_t nb) {
        return na == 0 || nb == 0 || (a < b + nb && b < a + na);
    };
    const auto exclusive = [](ProcessKind k) {
        return k == ProcessKind::Comb || k == ProcessKind::Latch || k == ProcessKind::Ff;
    };
    const auto unchecked = [](ProcessKind k) {
        return k == ProcessKind::StaticInit || k == ProcessKind::Override;
    };
    const auto& ps = d.processes;
    std::vector<std::string> out;
    for (std::size_t i = 0; i < ps.size(); ++i) {
        for (std::size_t j = i + 1; j < ps.size(); ++j) {
            for (const SlotRange& a : ps[i].writes) {
                for (const SlotRange& b : ps[j].writes) {
                    if (a.slot != b.slot || a.slot.index() >= d.slots.size() ||
                        !overlap(a.firstElem, a.numElems, b.firstElem, b.numElems) ||
                        !overlap(a.lsb, a.width, b.lsb, b.width))
                        continue;
                    const Slot& s = d.slot(a.slot);
                    if (unchecked(ps[i].kind) || unchecked(ps[j].kind) || s.subroutine != kNone)
                        continue;
                    // A cont process writes as a continuous assignment only
                    // what it drives (SIR_SPEC.md 3.4).
                    const bool bothCont =
                        ps[i].kind == ProcessKind::Cont && ps[j].kind == ProcessKind::Cont &&
                        std::ranges::find(ps[i].drives, a) != ps[i].drives.end() &&
                        std::ranges::find(ps[j].drives, b) != ps[j].drives.end();
                    if (exclusive(ps[i].kind) || exclusive(ps[j].kind) ||
                        s.kind == SlotKind::Uwire || (bothCont && s.kind == SlotKind::Var))
                        out.push_back("process @" + std::to_string(j) + " " + ps[j].name +
                                      ": writes %s" + std::to_string(a.slot.index()) + " (" +
                                      s.name + "), which process @" + std::to_string(i) +
                                      " also writes");
                }
            }
        }
    }
    return out;
}

std::vector<std::string> conflictsOf(const std::vector<VerifyError>& errors) {
    std::vector<std::string> out;
    for (const VerifyError& e : errors)
        if (e.message.find("also writes") != std::string::npos)
            out.push_back(e.where + ": " + e.message);
    return out;
}

/// A process of the kind that writes the ranges; its body only returns.
Process writer(const std::string& name, ProcessKind kind, std::vector<SlotRange> writes) {
    Process p;
    p.name = name;
    p.kind = kind;
    p.writes = std::move(writes);
    p.loc = at(1);
    p.blocks.resize(1);
    p.blocks[0].instrs = {make(Op::Ret, voidType(), kNone, {}, 1)};
    return p;
}

TEST(Sir, WriteConflictsAreThoseOfEveryPair) {
    // Rule 6 on random designs: every kind of process, writes of the whole
    // slot or of its parts in either dimension, the kinds of slot that the
    // rule tells apart, a static subroutine's variable and a slot past the
    // table. The same errors as the check of every pair, in the same order.
    const ProcessKind kinds[] = {
        ProcessKind::Cont,       ProcessKind::Comb,     ProcessKind::Latch,
        ProcessKind::CombAt,     ProcessKind::Ff,       ProcessKind::FfPlain,
        ProcessKind::Initial,    ProcessKind::Final,    ProcessKind::General,
        ProcessKind::StaticInit, ProcessKind::Override, ProcessKind::Postponed,
    };
    const std::uint64_t seed = kirimasim::test::fuzzSeed(0x72756c6536ULL);
    SCOPED_TRACE(kirimasim::test::fuzzSetting(seed));
    std::mt19937_64 rng{seed};
    const auto pick = [&](std::uint64_t n) { return static_cast<std::uint32_t>(rng() % n); };
    const std::uint64_t rounds = 400 * kirimasim::test::fuzzScale();
    std::size_t found = 0;
    for (std::uint64_t round = 0; round < rounds; ++round) {
        Design d = counter();
        d.slots = {
            {"top.v", u4(8), SlotKind::Var, {{0, 3}}, 0, InstanceId{0}, kNone, kNone, 0},
            {"top.w", u4(8), SlotKind::Wire, {{0, 3}}, 0, InstanceId{0}, kNone, kNone, 0},
            {"top.u", u4(8), SlotKind::Uwire, {{0, 3}}, 0, InstanceId{0}, kNone, kNone, 0},
            {"top.f.x",
             u4(8),
             SlotKind::Var,
             {{0, 3}},
             0,
             InstanceId{0},
             SubroutineId{0},
             kNone,
             0},
        };
        d.processes.clear();
        const std::uint32_t n = 2 + pick(12);
        for (std::uint32_t i = 0; i < n; ++i) {
            std::vector<SlotRange> writes;
            for (std::uint32_t k = pick(5); k > 0; --k)
                writes.push_back({SlotId{pick(5)}, pick(4), pick(4), pick(8), pick(5)});
            d.processes.push_back(
                writer("p" + std::to_string(i), kinds[pick(std::size(kinds))], std::move(writes)));
            // A cont process drives some of what it writes; the rest is
            // what the functions it calls write.
            Process& p = d.processes.back();
            if (p.kind == ProcessKind::Cont)
                for (const SlotRange& w : p.writes)
                    if (pick(3) != 0) p.drives.push_back(w);
        }
        const std::vector<std::string> got = conflictsOf(verify(d));
        EXPECT_EQ(got, conflictsByPairs(d)) << "round " << round;
        found += got.size();
    }
    EXPECT_GT(found, 1000U);  // the rounds do find conflicts
}

TEST(Sir, ManyWritersOfOneSlot) {
    // 20000 always_ff each write one bit of q, and 20000 more one element
    // of mem: no conflict. Then one more writes a bit of q and an element
    // of mem that are taken: one error each, naming the first writer.
    constexpr std::uint32_t kN = 20000;
    Design d = counter();
    d.slots = {
        {"top.q", u4(kN), SlotKind::Var, {}, 0, InstanceId{0}, kNone, kNone, 0},
        {"top.mem", u4(8), SlotKind::Var, {{0, kN - 1}}, 0, InstanceId{0}, kNone, kNone, 0},
    };
    d.processes.clear();
    for (std::uint32_t i = 0; i < kN; ++i)
        d.processes.push_back(
            writer("q" + std::to_string(i), ProcessKind::Ff, {{SlotId{0}, 0, 0, i, 1}}));
    for (std::uint32_t i = 0; i < kN; ++i)
        d.processes.push_back(
            writer("m" + std::to_string(i), ProcessKind::Ff, {{SlotId{1}, i, 1, 0, 0}}));
    EXPECT_TRUE(conflictsOf(verify(d)).empty());
    d.processes.push_back(writer("both", ProcessKind::FfPlain,
                                 {{SlotId{0}, 0, 0, 1234, 1}, {SlotId{1}, 4321, 1, 2, 3}}));
    const std::vector<std::string> want = {
        "process @40000 both: writes %s0 (top.q), which process @1234 also writes",
        "process @40000 both: writes %s1 (top.mem), which process @24321 also writes",
    };
    EXPECT_EQ(conflictsOf(verify(d)), want);
}

/// mem is logic [7:0] mem [0:3]; the process reads mem[i] and writes it back.
Design memory() {
    Design d = counter();
    d.processes.clear();
    d.slots.push_back(
        {"top.mem", u4(8), SlotKind::Var, {{0, 3}}, 0, InstanceId{0}, kNone, kNone, 0});
    d.constants.push_back(constS2(32, 2));  // #2
    Process p;
    p.name = "rw";
    p.kind = ProcessKind::Initial;
    p.writes = {{SlotId{3}, 0, 0, 0, 0}};
    p.loc = at(9);
    p.numTemps = 1;
    p.blocks.resize(1);
    p.blocks[0].instrs = {
        make(Op::LoadElem, u4(8), 0, {Operand::slot(SlotId{3}), Operand::constant(ConstId{2})}, 9),
        make(Op::StoreElem, voidType(), kNone,
             {Operand::slot(SlotId{3}), Operand::constant(ConstId{2}), Operand::temp(TempId{0})},
             9),
        make(Op::Ret, voidType(), kNone, {}, 9),
    };
    d.processes.push_back(std::move(p));
    return d;
}

TEST(Sir, ArrayElementsVerify) {
    expectClean(memory());
    EXPECT_NE(toText(memory()).find("slot %s3 \"top.mem\" : i4<8> [0:3] var inst=0\n"),
              std::string::npos);
}

TEST(Sir, OneIndexPerDimension) {
    Design d = memory();
    d.processes[0].blocks[0].instrs[0] = make(
        Op::LoadElem, u4(8), 0,
        {Operand::slot(SlotId{3}), Operand::constant(ConstId{2}), Operand::constant(ConstId{2})},
        9);
    EXPECT_TRUE(mentions(verify(d), "one index per dimension"));
}

TEST(Sir, WholeArrayIsNotAValue) {
    Design d = memory();
    d.processes[0].blocks[0].instrs[0] = make(Op::Load, u4(8), 0, {Operand::slot(SlotId{3})}, 9);
    EXPECT_TRUE(mentions(verify(d), "result type differs"));
    // One element with a constant index is a value.
    Operand one = Operand::slot(SlotId{3});
    one.firstElem = 2;
    one.numElems = 1;
    d.processes[0].blocks[0].instrs[0] = make(Op::Load, u4(8), 0, {one}, 9);
    expectClean(d);
    EXPECT_NE(toText(d).find("load i4<8> %s3{2}"), std::string::npos);
}

TEST(Sir, ElementRangeOutOfBounds) {
    Design d = memory();
    Operand bad = Operand::slot(SlotId{3});
    bad.firstElem = 3;
    bad.numElems = 2;
    d.processes[0].blocks[0].instrs[0] = make(Op::Load, u4(8), 0, {bad}, 9);
    EXPECT_TRUE(mentions(verify(d), "slot range is invalid"));
}

/// A function f(input logic [7:0] a) returning a + 1, and a task that may
/// wait; the process calls both.
Design calls() {
    Design d = counter();
    d.processes.clear();
    Subroutine f;
    f.name = "top.f";
    f.kind = SubroutineKind::Function;
    f.automatic = true;
    f.returnType = u4(8);
    f.frame = {{"a", u4(8), kNone}};
    f.params = {{"a", Direction::Input, u4(8), kNone, FrameVarId{0}}};
    f.loc = at(10);
    f.numTemps = 2;
    f.blocks.resize(1);
    f.blocks[0].instrs = {
        make(Op::Fload, u4(8), 0, {Operand::frame(FrameVarId{0})}, 10),
        make(Op::Add, u4(8), 1, {Operand::temp(TempId{0}), Operand::constant(ConstId{1})}, 10),
        make(Op::Ret, voidType(), kNone, {Operand::temp(TempId{1})}, 10),
    };
    Subroutine t;
    t.name = "top.t";
    t.kind = SubroutineKind::Task;
    t.automatic = true;
    t.mayWait = true;
    t.returnType = voidType();
    t.loc = at(11);
    t.blocks.resize(2);
    d.constants.push_back({u2(64), {1}, {}, {}});  // #2
    t.blocks[0].instrs = {
        make(Op::WaitDelay, voidType(), kNone,
             {Operand::constant(ConstId{2}), Operand::block(BlockId{1})}, 11),
    };
    t.blocks[1].instrs = {make(Op::Ret, voidType(), kNone, {}, 11)};
    d.subroutines = {std::move(f), std::move(t)};
    Process p;
    p.name = "caller";
    p.kind = ProcessKind::Initial;
    p.writes = {{SlotId{2}, 0, 0, 0, 0}};
    p.loc = at(12);
    p.numTemps = 1;
    p.blocks.resize(2);
    p.blocks[0].instrs = {
        make(Op::Call, u4(8), 0,
             {Operand::subroutine(SubroutineId{0}), Operand::constant(ConstId{0})}, 12),
        make(Op::Store, voidType(), kNone, {Operand::slot(SlotId{2}), Operand::temp(TempId{0})},
             12),
        make(Op::CallTask, voidType(), kNone,
             {Operand::subroutine(SubroutineId{1}), Operand::block(BlockId{1})}, 12),
    };
    p.blocks[1].instrs = {make(Op::Ret, voidType(), kNone, {}, 12)};
    d.processes.push_back(std::move(p));
    return d;
}

TEST(Sir, Format1ReportsTheFirstOversizedBody) {
    for (const bool processFirst : {true, false}) {
        auto d = calls();
        if (processFirst) d.processes.front().numTemps = 1048577;
        d.subroutines[1].numTemps = 1048578;
        auto original = verifyDesign(std::move(d));
        if (!original.verified) FAIL() << "body fixture did not verify";
        std::string refusal;
        EXPECT_FALSE(print1(*original.verified, &refusal));
        const std::string body =
            processFirst ? "process @0 has 1048577" : "subroutine @1 has 1048578";
        EXPECT_EQ(refusal, body + " temps and 2 blocks; a body may have at most 1048576 temps and "
                                  "16384 blocks (SIR_SPEC, format 1)");
    }
}

TEST(Sir, CallsVerify) {
    expectClean(calls());
    const std::string text = toText(calls());
    EXPECT_NE(text.find("subroutine @0 \"top.f\" function automatic inst=0 ret=i4<8> {"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("  param input \"a\" : i4<8> -> %f0\n"), std::string::npos) << text;
    EXPECT_NE(text.find("  call.task @1, bb1"), std::string::npos) << text;
}

TEST(Sir, CallArgumentType) {
    Design d = calls();
    d.processes[0].blocks[0].instrs[0] =
        make(Op::Call, u4(8), 0,
             {Operand::subroutine(SubroutineId{0}), Operand::constant(ConstId{2})}, 12);
    EXPECT_TRUE(mentions(verify(d), "argument 'a' has the wrong type"));
    d.processes[0].blocks[0].instrs[0] = make(
        Op::Call, u4(8), 0, {Operand::subroutine(SubroutineId{0}), Operand::slot(SlotId{2})}, 12);
    EXPECT_TRUE(mentions(verify(d), "argument 'a' must be a value"));
}

TEST(Sir, WaitingTaskNeedsCallTask) {
    Design d = calls();
    d.processes[0].blocks[0].instrs[2] =
        make(Op::Call, voidType(), kNone, {Operand::subroutine(SubroutineId{1})}, 12);
    d.processes[0].blocks[0].instrs.push_back(
        make(Op::Br, voidType(), kNone, {Operand::block(BlockId{1})}, 12));
    EXPECT_TRUE(mentions(verify(d), "called with call.task"));
}

TEST(Sir, CallTaskInAlwaysComb) {
    Design d = calls();
    d.processes[0].kind = ProcessKind::Comb;
    EXPECT_TRUE(mentions(verify(d), "call.task in a comb process"));
}

TEST(Sir, WaitInAFunction) {
    Design d = calls();
    d.subroutines[1].kind = SubroutineKind::Function;
    d.subroutines[1].mayWait = false;
    d.processes[0].blocks[0].instrs[2] =
        make(Op::Br, voidType(), kNone, {Operand::block(BlockId{1})}, 12);
    EXPECT_TRUE(mentions(verify(d), "wait.delay in a function"));
}

TEST(Sir, ReturnValueType) {
    Design d = calls();
    d.subroutines[0].blocks[0].instrs[2] =
        make(Op::Ret, voidType(), kNone, {Operand::constant(ConstId{2})}, 10);
    EXPECT_TRUE(mentions(verify(d), "needs a value of the return type"));
}

TEST(Sir, IffGuardBelongsToTheWaiter) {
    // @(posedge clk iff en): the guard reads the waiting process's frame.
    Design d = calls();
    Subroutine g;
    g.name = "caller.iff0";
    g.kind = SubroutineKind::Guard;
    g.returnType = u4(1);
    g.frameOf = {Owner::Kind::Process, 0};
    g.loc = at(13);
    g.numTemps = 1;
    g.blocks.resize(1);
    g.blocks[0].instrs = {
        make(Op::Load, u4(1), 0, {Operand::slot(SlotId{1})}, 13),
        make(Op::Ret, voidType(), kNone, {Operand::temp(TempId{0})}, 13),
    };
    d.subroutines.push_back(std::move(g));
    d.processes[0].blocks[0].instrs[2] =
        make(Op::WaitEvent, voidType(), kNone,
             {Operand::event(SlotId{0}, Edge::Pos), Operand::subroutine(SubroutineId{2}),
              Operand::block(BlockId{1})},
             12);
    expectClean(d);
    EXPECT_NE(toText(d).find("wait.event posedge %s0 iff @2, bb1"), std::string::npos);
    d.subroutines[2].frameOf = {Owner::Kind::Subroutine, 1};
    EXPECT_TRUE(mentions(verify(d), "reads another frame"));
}

TEST(Sir, StructureRowsOfTheTypeTable) {
    // The text of a packed structure (fields with their bits), an unpacked
    // one (members, a member's own row) and an array of it (SIR_SPEC.md
    // 4.3, 9).
    Design d = counter();
    TypeEntry p;
    p.kind = TypeEntryKind::PackedStruct;
    p.name = "p_t";
    p.value = u4(8);
    p.fields = {{"a", 4, 4, kNone}, {"b", 0, 4, kNone}};
    TypeEntry u;
    u.kind = TypeEntryKind::UnpackedStruct;
    u.name = "u_t";
    u.fields = {{"x", 0, 0, kNone}, {"y", 0, 0, TypeId{0}}};
    TypeEntry a;
    a.kind = TypeEntryKind::Array;
    a.name = "u_t$[0:1]";
    a.element = TypeId{1};
    a.dims = {{0, 1}};
    d.types = {p, u, a};
    expectClean(d);
    const std::string text = toText(d);
    EXPECT_NE(text.find("type !0 struct.packed \"p_t\" : i4<8> { \"a\" [7:4], \"b\" [3:0] }"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("type !1 struct \"u_t\" { \"x\", \"y\" !0 }"), std::string::npos) << text;
    EXPECT_NE(text.find("type !2 array \"u_t$[0:1]\" elem=!1 [0:1]"), std::string::npos) << text;

    TypeEntry e;
    e.kind = TypeEntryKind::Enum;
    e.value = d.constants[0].type;
    e.items = {{"zero", ConstId{0}}};
    TypeEntry packedUnion = p;
    packedUnion.kind = TypeEntryKind::PackedUnion;
    packedUnion.fields = {{"lo", 0, 4, kNone}};
    TypeEntry udp;
    udp.kind = TypeEntryKind::Udp;
    udp.inputs = 1;
    udp.rows = {{"0", 0, '0'}};
    TypeEntry dynamic;
    dynamic.kind = TypeEntryKind::DynArray;
    dynamic.value = u4(8);
    TypeEntry queue = dynamic;
    queue.kind = TypeEntryKind::Queue;
    queue.maxElements = 4;
    d.types.insert(d.types.end(), {e, packedUnion, udp, dynamic, queue});
    expectClean(d);

    // SIR_SPEC 4.3: every tagged row must be fully representable by its own fields.
    for (std::size_t i = 0; i < d.types.size(); ++i) {
        const auto kind = d.types[i].kind;
        SCOPED_TRACE(kindName(kind));
        const bool container = kind == TypeEntryKind::DynArray || kind == TypeEntryKind::Queue;
        const char* foreign = container ? "unrelated aggregate data" : "another kind of row";
        const auto reject = [&](auto member, const auto& value, const char* message) {
            auto broken = d;
            broken.types[i].*member = value;
            EXPECT_TRUE(mentions(verify(broken), message)) << message;
        };
        if (kind != TypeEntryKind::Udp) {
            reject(&TypeEntry::inputs, 1U, foreign);
            reject(&TypeEntry::sequential, true, foreign);
            reject(&TypeEntry::initial, '0', foreign);
            reject(&TypeEntry::rows, udp.rows, foreign);
        }
        if (kind != TypeEntryKind::Array) {
            reject(&TypeEntry::dims, a.dims, foreign);
            reject(&TypeEntry::element, a.element, foreign);
        }
        if (kind != TypeEntryKind::Enum) reject(&TypeEntry::items, e.items, foreign);
        if (kind != TypeEntryKind::PackedStruct && kind != TypeEntryKind::PackedUnion &&
            kind != TypeEntryKind::UnpackedStruct)
            reject(&TypeEntry::fields, p.fields, foreign);
        if (kind != TypeEntryKind::Queue)
            reject(&TypeEntry::maxElements, 1U, "only a queue descriptor has a capacity");
        if (!container && kind != TypeEntryKind::Assoc)
            reject(&TypeEntry::elementDefault, ConstId{0},
                   "only a container descriptor has an element default");
        if (kind == TypeEntryKind::Array || kind == TypeEntryKind::Udp ||
            kind == TypeEntryKind::UnpackedStruct)
            reject(&TypeEntry::value, u2(8), "rows have no value type");
    }
    d.types.back() = {};
    d.types.back().kind = static_cast<TypeEntryKind>(255);
    EXPECT_TRUE(mentions(verify(d), "unknown type table kind"));
}

TEST(Sir, WatchItemBelongsToTheWaiter) {
    // @(posedge (clk & rst_n) iff rst_n): a watch, the item on the
    // expression, and its guard read the waiting process's frame
    // (SIR_SPEC.md 7.2).
    Design d = calls();
    for (const SubroutineKind kind : {SubroutineKind::Watch, SubroutineKind::Guard}) {
        Subroutine w;
        w.name = kind == SubroutineKind::Watch ? "caller.event0" : "caller.iff1";
        w.kind = kind;
        w.returnType = u4(1);
        w.frameOf = {Owner::Kind::Process, 0};
        w.loc = at(13);
        w.numTemps = 1;
        w.blocks.resize(1);
        w.blocks[0].instrs = {
            make(Op::Load, u4(1), 0, {Operand::slot(SlotId{1})}, 13),
            make(Op::Ret, voidType(), kNone, {Operand::temp(TempId{0})}, 13),
        };
        d.subroutines.push_back(std::move(w));
    }
    Operand item = Operand::subroutine(SubroutineId{2});
    item.edge = Edge::Pos;
    d.processes[0].blocks[0].instrs[2] =
        make(Op::WaitEvent, voidType(), kNone,
             {item, Operand::subroutine(SubroutineId{3}), Operand::block(BlockId{1})}, 12);
    expectClean(d);
    EXPECT_NE(toText(d).find("wait.event posedge @2 iff @3, bb1"), std::string::npos);
    EXPECT_NE(toText(d).find("\"caller.event0\" watch"), std::string::npos);

    Design bad = d;
    bad.subroutines[2].returnType = voidType();
    EXPECT_TRUE(mentions(verify(bad), "a watch returns an integral value"));
    // Only the items of a property give a real (SIR_SPEC.md 5.12).
    bad.subroutines[2].returnType = {TypeKind::Real, 0};
    EXPECT_TRUE(mentions(verify(bad), "an event expression has no real value"));
    bad = d;
    bad.subroutines[2].frameOf = {Owner::Kind::Subroutine, 1};
    EXPECT_TRUE(mentions(verify(bad), "watch @2 reads another frame"));
    bad = d;  // a guard is no item
    bad.processes[0].blocks[0].instrs[2] =
        make(Op::WaitEvent, voidType(), kNone,
             {Operand::subroutine(SubroutineId{3}), Operand::block(BlockId{1})}, 12);
    EXPECT_TRUE(mentions(verify(bad), "events must be slot ranges or watches"));
    bad = d;
    bad.processes[0].blocks[0].instrs[0] =
        make(Op::Call, u4(1), 0, {Operand::subroutine(SubroutineId{2})}, 12);
    EXPECT_TRUE(mentions(verify(bad), "a watch is not called"));
}

TEST(Sir, TriggerIffGuardBelongsToTheProcess) {
    // always @(posedge clk iff rst_n): the trigger's guard reads the
    // process's frame.
    Design d = counter();
    Subroutine g;
    g.name = "ff_q.iff0";
    g.kind = SubroutineKind::Guard;
    g.returnType = u4(1);
    g.frameOf = {Owner::Kind::Process, 0};
    g.loc = at(3);
    g.numTemps = 1;
    g.blocks.resize(1);
    g.blocks[0].instrs = {
        make(Op::Load, u4(1), 0, {Operand::slot(SlotId{1})}, 3),
        make(Op::Ret, voidType(), kNone, {Operand::temp(TempId{0})}, 3),
    };
    d.subroutines.push_back(std::move(g));
    d.processes[0].triggers[0].guard = SubroutineId{0};
    Process other = d.processes[0];
    other.name = "ff_r";
    other.triggers.clear();
    d.processes.push_back(std::move(other));
    expectClean(d);
    EXPECT_NE(toText(d).find("trigger=posedge(%s0) iff @0 writes=%s2"), std::string::npos);
    d.subroutines[0].frameOf = {Owner::Kind::Process, 1};
    EXPECT_TRUE(mentions(verify(d), "trigger iff @0 reads another frame"));
    d.subroutines[0].frameOf = {Owner::Kind::Process, 0};
    d.subroutines[0].kind = SubroutineKind::Function;
    EXPECT_TRUE(mentions(verify(d), "trigger iff @0 is not a guard"));
    d.processes[0].triggers[0].guard = SubroutineId{9};
    EXPECT_TRUE(mentions(verify(d), "trigger iff @9 is not a guard"));
}

TEST(Sir, StaticSubroutineSlotsAreNotExclusive) {
    // Rule 6 leaves out a static subroutine's variables and arguments: two
    // always_comb calling the same static function both copy into its
    // argument (SIR_SPEC.md 10).
    Design d = calls();
    d.processes.clear();
    const auto arg = static_cast<SlotId>(d.slots.size());
    d.slots.push_back(
        {"top.f.x", u4(8), SlotKind::Var, {}, 0, InstanceId{0}, SubroutineId{0}, kNone, 0});
    d.names.push_back({"top.f.x", arg});
    for (int i = 0; i < 2; ++i) {
        Process c;
        c.name = "comb" + std::to_string(i);
        c.kind = ProcessKind::Comb;
        c.writes = {{arg, 0, 0, 0, 0}};
        c.loc = at(13);
        c.blocks.resize(1);
        c.blocks[0].instrs = {
            make(Op::Store, voidType(), kNone,
                 {Operand::slot(SlotId{arg}), Operand::constant(ConstId{1})}, 13),
            make(Op::Ret, voidType(), kNone, {}, 13),
        };
        d.processes.push_back(std::move(c));
    }
    expectClean(d);
    d.slot(arg).subroutine = kNone;  // a variable of the module
    EXPECT_TRUE(mentions(verify(d), "also writes"));
}

TEST(Sir, ForkChildrenBelongToTheParent) {
    Design d = calls();
    Process child;
    child.name = "caller.fork0";
    child.kind = ProcessKind::General;
    child.parent = {Owner::Kind::Process, 0};
    child.loc = at(14);
    child.blocks.resize(1);
    child.blocks[0].instrs = {make(Op::Ret, voidType(), kNone, {}, 14)};
    d.processes.push_back(std::move(child));
    d.processes[0].blocks[0].instrs[2] = make(
        Op::Fork, voidType(), kNone,
        {Operand::process(ProcessId{1}), Operand::str("join"), Operand::block(BlockId{1})}, 12);
    expectClean(d);
    d.processes[1].parent = {Owner::Kind::Process, 1};
    EXPECT_TRUE(mentions(verify(d), "has another parent"));
}

TEST(Sir, ForkJoinNoneIsNotAWait) {
    Design d = calls();
    Process child;
    child.name = "f.fork0";
    child.kind = ProcessKind::General;
    child.parent = {Owner::Kind::Subroutine, 0};
    child.loc = at(14);
    child.blocks.resize(1);
    child.blocks[0].instrs = {make(Op::Ret, voidType(), kNone, {}, 14)};
    d.processes.push_back(std::move(child));
    // A function may fork join_none (13.4.4), but not join.
    auto& fb = d.subroutines[0].blocks;
    fb.resize(2);
    fb[1].instrs = {fb[0].instrs[2]};
    fb[0].instrs[2] = make(
        Op::Fork, voidType(), kNone,
        {Operand::process(ProcessId{1}), Operand::str("join_none"), Operand::block(BlockId{1})},
        10);
    expectClean(d);
    fb[0].instrs[2].operands[1].text = "join";
    EXPECT_TRUE(mentions(verify(d), "fork in a function"));
    fb[0].instrs[2].operands[1].text = "join_any";
    EXPECT_TRUE(mentions(verify(d), "fork in a function"));
}

TEST(Sir, MonitorOfAnAutomaticVariable) {
    Design d = loopWithWait();
    d.processes[0].blocks[3].instrs.insert(
        d.processes[0].blocks[3].instrs.begin(),
        make(Op::Syscall, voidType(), kNone,
             {Operand::str("$monitor"), Operand::frame(FrameVarId{0})}, 1));
    EXPECT_TRUE(mentions(verify(d), "may not refer to an automatic variable"));
}

TEST(Sir, EnumItemsHaveTheBaseType) {
    Design d = counter();
    d.constants.push_back({u2(2), {0}, {}, {}});  // #2
    d.constants.push_back({u2(2), {1}, {}, {}});  // #3
    TypeEntry e;
    e.kind = TypeEntryKind::Enum;
    e.name = "state_t";
    e.value = u2(2);
    e.items = {{"IDLE", ConstId{2}}, {"RUN", ConstId{3}}};
    d.types.push_back(e);
    expectClean(d);
    EXPECT_NE(toText(d).find("type !0 enum \"state_t\" : i2<2> { \"IDLE\" = 2'h0, \"RUN\" = "
                             "2'h1 }"),
              std::string::npos);
    d.types[0].items[1].value = ConstId{0};  // an i4<8> constant
    EXPECT_TRUE(mentions(verify(d), "does not have the base type"));
}

TEST(Sir, PackedFieldsInsideTheVector) {
    Design d = counter();
    TypeEntry t;
    t.kind = TypeEntryKind::PackedStruct;
    t.name = "pair_t";
    t.value = u4(8);
    t.fields = {{"hi", 4, 4, kNone}, {"lo", 0, 4, kNone}};
    d.types.push_back(t);
    expectClean(d);
    d.types[0].fields[0].width = 5;
    EXPECT_TRUE(mentions(verify(d), "outside the vector"));
}

TEST(Sir, ConcatWidth) {
    Design d = counter();
    d.processes[0].numTemps = 6;
    auto& instrs = d.processes[0].blocks[2].instrs;
    // {q, q} is 16 bits wide, not 8.
    instrs.insert(
        instrs.begin() + 1,
        make(Op::Concat, u4(16), 5, {Operand::temp(TempId{3}), Operand::temp(TempId{3})}, 5));
    expectClean(d);
    instrs[1].type = u4(8);
    EXPECT_TRUE(mentions(verify(d), "as wide as the operands together"));
}

TEST(Sir, RealAndStringConstants) {
    EXPECT_EQ(constantText({{TypeKind::Real, 0}, {0x3ff8000000000000ULL}, {}, {}}), "1.5");
    EXPECT_EQ(constantText({{TypeKind::ShortReal, 0}, {0x3e800000ULL}, {}, {}}), "0.25");
    EXPECT_EQ(constantText({{TypeKind::String, 0}, {}, {}, "a\"b\x01"}), "\"a\\\"b\\x01\"");
    Design d = counter();
    d.constants.push_back({{TypeKind::Real, 0}, {0, 1}, {}, {}});
    EXPECT_TRUE(mentions(verify(d), "exactly one word"));
}

// A real, a string and the like have no bits, so two ranges of one element
// are the same data (#391).
TEST(Sir, ValuesWithoutBitsOverlapByElement) {
    for (const Type type : {Type{TypeKind::Real, 0}, Type{TypeKind::ShortReal, 0},
                            Type{TypeKind::String, 0}, Type{TypeKind::Chandle, 0}, u2(1), u4(70)}) {
        Slot slot;
        slot.type = type;
        slot.dims = {{0, 3}};
        const auto range = [](std::uint32_t first, std::uint32_t count) {
            return SlotRange{SlotId{2}, first, count, 0, 0};
        };
        EXPECT_TRUE(overlaps(slot, range(1, 1), range(1, 1))) << toString(type);
        EXPECT_TRUE(overlaps(slot, range(0, 0), range(3, 1))) << toString(type);
        EXPECT_TRUE(overlaps(slot, range(0, 3), range(2, 2))) << toString(type);
        EXPECT_FALSE(overlaps(slot, range(1, 1), range(2, 1))) << toString(type);
    }
}

TEST(Sir, ProgramInstanceKindAndVerifier) {
    Design d = counter();
    d.instances[0].kind = InstanceKind::Program;
    d.processes[0].kind = ProcessKind::Initial;
    d.processes[0].triggers.clear();
    EXPECT_TRUE(verify(d).empty());
    EXPECT_NE(toText(d).find("parent=- program\n"), std::string::npos);
    d.instances[0].kind = static_cast<InstanceKind>(255);
    const auto errors = verify(d);
    EXPECT_FALSE(errors.empty());
}

}  // namespace
