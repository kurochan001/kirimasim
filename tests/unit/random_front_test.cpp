// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The lowering of constrained randomization to SIR (SIR_SPEC.md 5.11;
// RANDOMIZE_SPEC.md): rand fields, constraint sets and their rows, the
// state values a block reads, inline and variable sets, and the
// front-made virtual methods around randomize().

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "kirimasim/front/front.h"
#include "kirimasim/sir/verify.h"

namespace {
namespace f = kirimasim::front;
namespace s = kirimasim::sir;
using Kind = s::ConstraintExpr::Kind;
using CO = s::ConstraintOp;

struct Source {
    std::filesystem::path directory;
    std::string file;
    explicit Source(std::string_view text) {
        auto pattern =
            (std::filesystem::temp_directory_path() / "kirimasim-random-front-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) return;
        directory = pattern;
        const auto path = directory / "design.sv";
        std::ofstream stream(path);
        stream << text;
        stream.close();
        if (stream) file = std::filesystem::relative(std::filesystem::canonical(path)).string();
    }
    ~Source() {
        if (!directory.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(directory, ignored);
        }
    }
};

f::CompileResult compile(std::string_view text) {
    Source source(text);
    EXPECT_FALSE(source.file.empty());
    if (source.file.empty()) return {};
    return f::compile(std::vector<std::string>{source.file}, f::CompileOptions{});
}

std::uint32_t classNamed(const s::Design& d, std::string_view name) {
    for (std::uint32_t i = 0; i < d.classes.size(); ++i)
        if (d.classes[i].name == name || d.classes[i].name.ends_with("::" + std::string(name)))
            return i;
    ADD_FAILURE() << "no class " << name;
    return 0;
}

std::uint32_t fieldNamed(const s::Design& d, std::uint32_t c, std::string_view name) {
    const auto& fields = d.classes[c].fields;
    for (std::uint32_t i = 0; i < fields.size(); ++i)
        if (fields[i].name == name) return i;
    ADD_FAILURE() << "no field " << name;
    return 0;
}

const s::ConstraintExpr& row(const s::Design& d, s::ConstraintExprId id) {
    return d.constraintExprs[id.index()];
}

// Every row a row reaches, itself included.
std::vector<const s::ConstraintExpr*> reached(const s::Design& d, s::ConstraintExprId id) {
    std::vector<const s::ConstraintExpr*> out;
    std::vector<s::ConstraintExprId> todo{id};
    while (!todo.empty()) {
        const auto at = todo.back();
        todo.pop_back();
        out.push_back(&row(d, at));
        for (const auto o : row(d, at).operands)
            todo.push_back(o);
    }
    return out;
}

bool reads(const s::Design& d, s::ConstraintExprId id, Kind kind,
           const std::vector<s::ClassFieldId>& path) {
    const auto rows = reached(d, id);
    return std::any_of(rows.begin(), rows.end(), [&](const s::ConstraintExpr* r) {
        return r->kind == kind && r->path == path;
    });
}

TEST(RandomFront, CountOnesInConstraintsExpandsToBitRows) {
    auto compiled = compile(R"(
class item;
  rand logic signed [63:0] value;
  constraint count { $countones(value) == 64; }
endclass
module top;
  item o = new;
  initial void'(o.randomize());
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& d = compiled.design();
    const auto c = classNamed(d, "item");
    const s::ClassFieldId field{s::ClassId{c}, fieldNamed(d, c, "value")};
    const auto set = d.classes[c].constraints;
    ASSERT_NE(set, s::kNone);
    const auto& items = d.constraintSets[set.index()].blocks[0].items;
    ASSERT_EQ(items.size(), 1U);
    EXPECT_TRUE(reads(d, items[0].expr, Kind::Random, {field}));

    std::vector<std::uint32_t> bits;
    std::size_t additions = 0;
    for (const auto* r : reached(d, items[0].expr)) {
        if (r->kind != Kind::Operation) continue;
        if (r->op == CO::Add) ++additions;
        if (r->op == CO::Extract && r->type.width == 1) {
            ASSERT_EQ(r->operands.size(), 1U);
            EXPECT_EQ(row(d, r->operands[0]).type.width, 64U);
            bits.push_back(r->index);
        }
    }
    EXPECT_EQ(additions, 63U);
    ASSERT_EQ(bits.size(), 64U);
    std::sort(bits.begin(), bits.end());
    for (std::uint32_t bit = 0; bit < 64; ++bit)
        EXPECT_EQ(bits[bit], bit);
}

TEST(RandomFront, ConstraintCallsKeepTheirUnsupportedDiagnostic) {
    const auto program = [](std::string_view call) {
        return "class item; rand bit a; constraint c { " + std::string(call) +
               " == 1; } endclass\n"
               "module top; item o = new; initial void'(o.randomize()); endmodule\n";
    };
    const auto unsupported = compile(program("$countbits(a, 1'b1)"));
    EXPECT_FALSE(unsupported.success);
    EXPECT_NE(unsupported.diagnostics.find("a call to $countbits in a constraint"),
              std::string::npos)
        << unsupported.diagnostics;
    const auto tooWide = compile(program("$countones({64'd0, a})"));
    EXPECT_FALSE(tooWide.success);
    EXPECT_NE(tooWide.diagnostics.find("an expression wider than 64 bits in a constraint"),
              std::string::npos)
        << tooWide.diagnostics;
}

// SIR_SPEC.md 5.11, "Values of more than 64 bits": the words of a value are
// rows, and none has more than 64 bits.
TEST(RandomFront, WideValuesBecomeTheirWords) {
    const auto compiled = compile(R"(
class item;
  rand bit [129:0] a, b;
  bit signed [99:0] low;
  constraint c { a < b; b == low; $countones({64'd0, a}) == 3; solve a before b; }
endclass
module top;
  item o = new;
  initial void'(o.randomize());
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& d = compiled.design();
    std::vector<std::pair<std::uint32_t, std::uint32_t>> words;
    for (const auto& r : d.constraintExprs) {
        EXPECT_LE(r.type.width, 64U);
        if (r.kind == Kind::Random || r.kind == Kind::Field)
            words.emplace_back(r.word, r.type.width);
    }
    std::ranges::sort(words);
    const auto [first, last] = std::ranges::unique(words);
    words.erase(first, last);
    EXPECT_EQ(words, (std::vector<std::pair<std::uint32_t, std::uint32_t>>{
                         {0, 64}, {1, 36}, {1, 64}, {2, 2}}));
    const auto c = classNamed(d, "item");
    const auto& set = d.constraintSets[d.classes[c].constraints.index()];
    // Each word of a before each one of b.
    ASSERT_EQ(set.blocks.size(), 1U);
    EXPECT_EQ(set.blocks[0].orders.size(), 9U);
}

TEST(RandomFront, ClassBlocksBecomeRowsOfRandomVariablesFieldsAndState) {
    auto compiled = compile(R"(
class item;
  rand bit [7:0] a;
  rand bit [7:0] b;
  int lim = 50;
  string tag = "small";
  constraint c1 { a < lim; b == a + 1; }
  constraint c2 { (tag == "small") -> a < 10; soft b > 3; soft b < 9; }
  constraint c3 { if (a[0]) b == 1; else b != 1; solve a before b; }
endclass
module top;
  item o = new;
  initial void'(o.randomize());
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& d = compiled.design();
    const auto c = classNamed(d, "item");
    const auto& cls = d.classes[c];
    ASSERT_NE(cls.constraints, s::kNone);
    const auto& set = d.constraintSets[cls.constraints.index()];
    const s::ClassFieldId a{s::ClassId{c}, fieldNamed(d, c, "a")};
    const s::ClassFieldId lim{s::ClassId{c}, fieldNamed(d, c, "lim")};
    EXPECT_TRUE(cls.fields[a.index].random);
    EXPECT_FALSE(cls.fields[lim.index].random);
    EXPECT_EQ(set.variables, (std::vector<std::uint32_t>{a.index, a.index + 1}));
    ASSERT_EQ(set.blocks.size(), 3U);
    EXPECT_EQ(set.blocks[0].name, "c1");
    EXPECT_EQ(cls.fields[set.randModeField].type, s::u2(2));
    EXPECT_EQ(cls.fields[set.constraintModeField].type, s::u2(3));
    // c1: a < lim reads the random a and the field lim, at 32 bits unsigned.
    ASSERT_EQ(set.blocks[0].items.size(), 2U);
    const auto first = set.blocks[0].items[0].expr;
    EXPECT_EQ(row(d, first).op, CO::Lt);
    EXPECT_EQ(d.constraintExprs[row(d, first).operands[0].index()].type, s::u2(32));
    EXPECT_TRUE(reads(d, first, Kind::Random, {a}));
    EXPECT_TRUE(reads(d, first, Kind::Field, {lim}));
    // c2: the string comparison is a state value in a hidden field, the
    // implication an Implies row; the soft items have rising priorities.
    ASSERT_EQ(set.blocks[1].items.size(), 3U);
    const auto implication = set.blocks[1].items[0].expr;
    EXPECT_EQ(row(d, implication).op, CO::Implies);
    const s::ClassFieldId state{s::ClassId{c}, fieldNamed(d, c, "$state0")};
    EXPECT_TRUE(reads(d, implication, Kind::Field, {state}));
    EXPECT_FALSE(set.blocks[1].items[0].soft);
    EXPECT_TRUE(set.blocks[1].items[1].soft);
    EXPECT_TRUE(set.blocks[1].items[2].soft);
    EXPECT_LT(set.blocks[1].items[1].priority, set.blocks[1].items[2].priority);
    // c3: if/else gives each branch its guard; solve before gives a pair of
    // the block, active only while the block is (18.9), and none of the set.
    ASSERT_EQ(set.blocks[2].items.size(), 2U);
    EXPECT_EQ(row(d, set.blocks[2].items[0].expr).op, CO::Implies);
    EXPECT_EQ(row(d, set.blocks[2].items[1].expr).op, CO::Implies);
    EXPECT_EQ(row(d, row(d, set.blocks[2].items[1].expr).operands[0]).op, CO::BoolNot);
    EXPECT_TRUE(set.orders.empty());
    EXPECT_TRUE(set.blocks[0].orders.empty());
    EXPECT_TRUE(set.blocks[1].orders.empty());
    ASSERT_EQ(set.blocks[2].orders.size(), 1U);
    EXPECT_EQ(row(d, set.blocks[2].orders[0].before).path, (std::vector<s::ClassFieldId>{a}));
}

TEST(RandomFront, RandHandlesGivePathsAndTheirObjectsHooks) {
    auto compiled = compile(R"(
class leaf;
  rand bit [3:0] q;
  function void pre_randomize(); endfunction
endclass
class item;
  rand bit [3:0] a;
  rand leaf h;
  leaf plain;
  constraint c { h.q != a; plain.q == 1 -> a == 2; }
  function void post_randomize(); endfunction
endclass
module top;
  item o = new;
  initial void'(o.randomize());
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& d = compiled.design();
    const auto c = classNamed(d, "item");
    const auto l = classNamed(d, "leaf");
    const auto& set = d.constraintSets[d.classes[c].constraints.index()];
    const s::ClassFieldId h{s::ClassId{c}, fieldNamed(d, c, "h")};
    const s::ClassFieldId q{s::ClassId{l}, fieldNamed(d, l, "q")};
    // h.q through the rand handle is a random variable; plain.q, through a
    // handle that is not rand, is a value of the state.
    EXPECT_TRUE(reads(d, set.blocks[0].items[0].expr, Kind::Random, {h, q}));
    const s::ClassFieldId state{s::ClassId{c}, fieldNamed(d, c, "$state0")};
    EXPECT_TRUE(reads(d, set.blocks[0].items[1].expr, Kind::Field, {state}));
    // Each class implements the hooks; item's calls its post_randomize,
    // leaf's its pre_randomize.
    std::vector<std::string> names;
    names.reserve(d.virtualSlots.size());
    for (const auto& slot : d.virtualSlots)
        names.push_back(slot.name);
    EXPECT_NE(std::find(names.begin(), names.end(), "$pre_randomize_all"), names.end());
    EXPECT_NE(std::find(names.begin(), names.end(), "$post_randomize_all"), names.end());
    const auto implementation = [&](std::uint32_t cls, std::string_view name) {
        for (std::uint32_t v = 0; v < d.virtualSlots.size(); ++v)
            if (d.virtualSlots[v].name == name && d.classes[cls].virtualMethods[v] != s::kNone)
                return d.classes[cls].virtualMethods[v];
        return s::SubroutineId{s::kNone};
    };
    EXPECT_NE(implementation(c, "$pre_randomize_all"), s::kNone);
    EXPECT_NE(implementation(l, "$pre_randomize_all"), s::kNone);
    const auto calls = [&](s::SubroutineId sub, s::Op op) {
        for (const auto& block : d.subroutine(sub).blocks)
            for (const auto& in : block.instrs)
                if (in.op == op) return true;
        return false;
    };
    EXPECT_TRUE(calls(implementation(c, "$post_randomize_all"), s::Op::ObjectCallDirect));
    EXPECT_TRUE(calls(implementation(l, "$pre_randomize_all"), s::Op::ObjectCallDirect));
    // item's pre hook calls the rand handle's, virtually.
    EXPECT_TRUE(calls(implementation(c, "$pre_randomize_all"), s::Op::ObjectCall));
}

TEST(RandomFront, InlineAndVariableSetsTakeTheCallersValuesAsOperands) {
    auto compiled = compile(R"(
class item;
  rand bit [7:0] a;
  int lim;
endclass
module top;
  item o = new;
  int x, y, lo = 2;
  initial begin
    void'(o.randomize() with { a > lo; a < lim; });
    void'(std::randomize(x, y) with { x < y; y < lo + 10; });
  end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& d = compiled.design();
    const auto c = classNamed(d, "item");
    const s::Instr* randomize = nullptr;
    const s::Instr* vars = nullptr;
    for (const auto& p : d.processes)
        for (const auto& block : p.blocks)
            for (const auto& in : block.instrs) {
                if (in.op == s::Op::Randomize) randomize = &in;
                if (in.op == s::Op::RandomizeVars) vars = &in;
            }
    ASSERT_NE(randomize, nullptr);
    ASSERT_NE(vars, nullptr);
    // The inline set: lo is the caller's, an extra operand; lim is the
    // object's, a field row through the bound object.
    const auto& inline_ = d.constraintSets[randomize->operands[0].id];
    EXPECT_EQ(inline_.owner, s::kNone);
    EXPECT_EQ(randomize->operands.size(), 3U);
    ASSERT_EQ(inline_.blocks.size(), 1U);
    ASSERT_EQ(inline_.blocks[0].items.size(), 2U);
    const s::ClassFieldId lim{s::ClassId{c}, fieldNamed(d, c, "lim")};
    EXPECT_TRUE(reads(d, inline_.blocks[0].items[1].expr, Kind::Field, {lim}));
    const auto args = reached(d, inline_.blocks[0].items[0].expr);
    EXPECT_TRUE(std::any_of(args.begin(), args.end(),
                            [](const s::ConstraintExpr* r) { return r->kind == Kind::Argument; }));
    // The variable set: two references, then lo + 10 as one operand.
    const auto& set = d.constraintSets[vars->operands[0].id];
    EXPECT_EQ(set.references, 2U);
    EXPECT_EQ(vars->operands.size(), 4U);
    const auto first = reached(d, set.blocks[0].items[0].expr);
    EXPECT_TRUE(std::any_of(first.begin(), first.end(), [](const s::ConstraintExpr* r) {
        return r->kind == Kind::Random && r->index == 1;
    }));

    // An external class property can be null. Both kinds of call snapshot
    // its presence separately from the value, preserving both sides of ||.
    auto guards = compile(R"(
class column; bit filled; endclass
class entry; rand bit flag; endclass
module top;
  column col;
  entry e = new;
  bit active;
  initial begin
    void'(e.randomize() with { if (col.filled || active) flag == 1; });
    void'(std::randomize(active) with { if (col.filled || active) active == 1; });
  end
endmodule
)");
    ASSERT_TRUE(guards.success) << guards.diagnostics << guards.verifyErrors;
    unsigned checked = 0, disjunctions = 0;
    for (const auto& r : guards.design().constraintExprs) {
        if (r.kind != Kind::Operation) continue;
        if (r.op == CO::CheckedState) {
            ASSERT_EQ(r.operands.size(), 2U);
            EXPECT_EQ(row(guards.design(), r.operands[1]).type, s::u2(1));
            ++checked;
        }
        if (r.op == CO::BoolOr) ++disjunctions;
    }
    EXPECT_EQ(checked, 2U);
    EXPECT_EQ(disjunctions, 2U);
}

TEST(RandomFront, InlineHandleNamesCompareTheImmediateBaseAfterPreRandomize) {
    auto compiled = compile(R"(
class item;
  rand bit [3:0] a;
  int plain;
  item moved;
  function void pre_randomize(); moved = this; endfunction
endclass
module top;
  item o, other;
  initial begin
    o = new;
    other = new;
    o.moved = other;
    void'(o.randomize() with {
      o.a == 4'd9;
      o.moved.a == 4'd9;
      o.plain == 1;
    });
  end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& d = compiled.design();
    const auto c = classNamed(d, "item");
    const s::ClassFieldId a{s::ClassId{c}, fieldNamed(d, c, "a")};
    const s::ClassFieldId plain{s::ClassId{c}, fieldNamed(d, c, "plain")};
    const s::Instr* randomize = nullptr;
    std::vector<std::size_t> equalities;
    std::size_t instruction = 0;
    bool preRandomize = false;
    for (const auto& p : d.processes) {
        for (const auto& block : p.blocks) {
            for (const auto& in : block.instrs) {
                if (in.op == s::Op::ObjectCall) preRandomize = true;
                if (in.op == s::Op::Eq) equalities.push_back(instruction);
                if (in.op == s::Op::Randomize) randomize = &in;
                ++instruction;
            }
        }
    }
    ASSERT_NE(randomize, nullptr);
    ASSERT_EQ(equalities.size(), 2U);
    EXPECT_TRUE(preRandomize);
    EXPECT_LT(equalities[0], equalities[1]);
    const auto randomizeInstruction =
        std::find_if(d.processes.begin(), d.processes.end(), [&](const s::Process& p) {
            return std::any_of(p.blocks.begin(), p.blocks.end(), [&](const s::BasicBlock& block) {
                return std::any_of(block.instrs.begin(), block.instrs.end(),
                                   [](const s::Instr& in) { return in.op == s::Op::Randomize; });
            });
        });
    ASSERT_NE(randomizeInstruction, d.processes.end());
    std::size_t randomizeIndex = 0;
    for (const auto& p : d.processes) {
        for (const auto& block : p.blocks) {
            for (const auto& in : block.instrs) {
                if (&p == &*randomizeInstruction && in.op == s::Op::Randomize) {
                    EXPECT_LT(equalities[1], randomizeIndex);
                }
                ++randomizeIndex;
            }
        }
    }

    const auto& set = d.constraintSets[randomize->operands[0].id];
    ASSERT_EQ(set.blocks.size(), 1U);
    ASSERT_EQ(set.blocks[0].items.size(), 3U);
    const auto conditional = [&](std::size_t item) -> const s::ConstraintExpr* {
        const auto& comparison = row(d, set.blocks[0].items[item].expr);
        EXPECT_EQ(comparison.op, CO::Eq);
        if (comparison.operands.empty()) return nullptr;
        const auto* value = &row(d, comparison.operands[0]);
        EXPECT_EQ(value->op, CO::Conditional);
        return value;
    };
    const auto* first = conditional(0);
    const auto* moved = conditional(1);
    const auto* field = conditional(2);
    ASSERT_NE(first, nullptr);
    ASSERT_NE(moved, nullptr);
    ASSERT_NE(field, nullptr);
    ASSERT_EQ(first->operands.size(), 3U);
    ASSERT_EQ(moved->operands.size(), 3U);
    ASSERT_EQ(field->operands.size(), 3U);
    EXPECT_EQ(row(d, first->operands[0]).kind, Kind::Argument);
    EXPECT_EQ(row(d, first->operands[0]).type, s::u2(1));
    EXPECT_EQ(row(d, moved->operands[0]).kind, Kind::Argument);
    EXPECT_EQ(row(d, moved->operands[0]).type, s::u2(1));
    EXPECT_EQ(row(d, field->operands[0]).kind, Kind::Argument);
    EXPECT_EQ(row(d, field->operands[0]).type, s::u2(1));
    // The two source occurrences of o share one flag; o.moved is a distinct
    // immediate base handle and is the one pre_randomize changes.
    EXPECT_EQ(row(d, first->operands[0]).index, row(d, field->operands[0]).index);
    EXPECT_NE(row(d, first->operands[0]).index, row(d, moved->operands[0]).index);
    EXPECT_TRUE(reads(d, set.blocks[0].items[0].expr, Kind::Random, {a}));
    EXPECT_TRUE(reads(d, set.blocks[0].items[1].expr, Kind::Random, {a}));
    EXPECT_TRUE(reads(d, set.blocks[0].items[2].expr, Kind::Field, {plain}));
    EXPECT_TRUE(reads(d, set.blocks[0].items[0].expr, Kind::Argument, {}));
}

TEST(RandomFront, OutOfSliceConstructsAreReportedOnlyWhereRandomizationIsReached) {
    auto unused = compile(R"(
class never;
  randc bit [16:0] k;
  rand real r;
  constraint f { k < get(); }
  function int get(); return 4; endfunction
endclass
module top;
  never n = new;
  initial $display("%0d", n.k);
endmodule
)");
    EXPECT_TRUE(unused.success) << unused.diagnostics;
    auto used = compile(R"(
class item;
  randc bit [16:0] k;
  rand bit [3:0] a;
  constraint f { a < 4 ** a; }
endclass
module top;
  item o = new;
  initial void'(o.randomize());
endmodule
)");
    EXPECT_FALSE(used.success);
    EXPECT_NE(used.diagnostics.find(":3:20: error: unsupported: randc variable outside the "
                                    "scalar sixteen-bit limit (not implemented yet) "
                                    "[kirima-constraint-unsupported]"),
              std::string::npos)
        << used.diagnostics;
    EXPECT_NE(used.diagnostics.find(":5:22: error: unsupported: this expression in a constraint"),
              std::string::npos)
        << used.diagnostics;
}

}  // namespace
