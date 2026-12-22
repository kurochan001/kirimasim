// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// Member defaults in containers of unpacked structures (7.2.2; SIR_SPEC.md
// 4.2, 4.3): the rows the front makes for the member containers; and in a
// class property of one unpacked structure, which the object's construction
// sets (8.7).
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "kirimasim/front/front.h"

namespace {
namespace f = kirimasim::front;
namespace s = kirimasim::sir;

struct Source {
    std::filesystem::path directory;
    std::string file;
    explicit Source(std::string_view text) {
        auto pattern =
            (std::filesystem::temp_directory_path() / "kirimasim-struct-default-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) return;
        directory = pattern;
        const auto path = directory / "design.sv";
        std::ofstream stream(path);
        stream << text;
        stream.close();
        if (stream) file = std::filesystem::relative(std::filesystem::canonical(path)).string();
    }
    ~Source() {
        if (directory.empty()) return;
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }
};

f::CompileResult compile(std::string_view text) {
    const Source source(text);
    EXPECT_FALSE(source.file.empty());
    if (source.file.empty()) return {};
    return f::compile(std::vector<std::string>{source.file});
}

constexpr std::string_view kRecord = R"(
typedef enum bit [1:0] {RED, GREEN, BLUE} color_e;
class obj_c; endclass
typedef struct { int k = 7; bit [3:0] j; } inner_t;
typedef struct {
  bit [7:0] b = 8'd5;
  logic [3:0] l = 4'b1x0z;
  logic [3:0] u;
  int z = 0;
  color_e c = BLUE;
  inner_t i1;
  inner_t i2 = '{k: 9, j: 4'd3};
  obj_c h;
  string s;
  string e = "";
  real r = 1.5;
  shortreal f = 2.25;
} rec_t;
)";

// The element default of the row of the slot whose name ends in `suffix`.
const s::Constant* slotDefault(const s::Design& d, std::string_view suffix) {
    for (const auto& slot : d.slots)
        if (slot.name.ends_with(suffix)) {
            EXPECT_TRUE(s::isContainer(slot.type)) << slot.name;
            const auto preset = d.typeEntry(slot.type.detail).elementDefault;
            return preset == s::kNone ? nullptr : &d.constant(preset);
        }
    ADD_FAILURE() << "no slot " << suffix;
    return nullptr;
}

// A row holds a member's default only where it changes an element: unlike
// its type's own (Table 7-1), or of a four-state member, and then a constant
// of exactly the element type (SIR_SPEC.md 4.3). Two-state zeros, handles,
// "" and members without a default record none.
TEST(StructContainerDefault, RowsHoldTheDefaultsThatChangeAnElement) {
    const auto compiled =
        compile(std::string(kRecord) + "module top; rec_t q[$]; initial q.delete(); endmodule\n");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& d = compiled.design();
    const auto integral = [&](std::string_view member, s::Type type, std::uint64_t a,
                              std::uint64_t b) {
        const auto* c = slotDefault(d, member);
        ASSERT_NE(c, nullptr) << member;
        EXPECT_EQ(c->type, type) << member;
        EXPECT_EQ(c->aWords, std::vector<std::uint64_t>{a}) << member;
        EXPECT_EQ(c->bWords, s::isFourState(type) ? std::vector<std::uint64_t>{b}
                                                  : std::vector<std::uint64_t>{})
            << member;
    };
    integral("q.b", s::u2(8), 5, 0);
    integral("q.l", s::u4(4), 0b1100, 0b0101);  // 1x0z: a=1 for 1 and x, b=1 for x and z
    integral("q.c", s::u2(2), 2, 0);
    integral("q.i1.k", s::s2(32), 7, 0);
    integral("q.i2.k", s::s2(32), 9, 0);
    integral("q.i2.j", s::u2(4), 3, 0);
    for (const auto* none : {"q.u", "q.z", "q.i1.j", "q.h", "q.s", "q.e"})
        EXPECT_EQ(slotDefault(d, none), nullptr) << none;
    const auto* r = slotDefault(d, "q.r");
    ASSERT_NE(r, nullptr);
    EXPECT_EQ(r->type.kind, s::TypeKind::Real);
    EXPECT_EQ(r->aWords, std::vector<std::uint64_t>{std::bit_cast<std::uint64_t>(1.5)});
    const auto* f = slotDefault(d, "q.f");
    ASSERT_NE(f, nullptr);
    EXPECT_EQ(f->type.kind, s::TypeKind::ShortReal);
    EXPECT_EQ(f->aWords, std::vector<std::uint64_t>{std::bit_cast<std::uint32_t>(2.25F)});
}

// Every place that makes a member container's type makes the same row, so
// rows are interned by the default's value (SIR_SPEC.md 4.3): module and
// automatic variables, class properties, ref formals of functions and of
// virtual methods (their slots too), %p, and the queues of a locator.
TEST(StructContainerDefault, EveryPlaceMakesTheSameRows) {
    const auto compiled = compile(std::string(kRecord) + R"(
class holder;
  rec_t p[$];
  virtual function void take(ref rec_t v[$]); v.delete(); endfunction
endclass
class derived extends holder;
  virtual function void take(ref rec_t v[$]); v.delete(); endfunction
endclass
module top;
  rec_t m[$], found[$];
  function automatic void clear(ref rec_t r[$]); r.delete(); endfunction
  task automatic run(); rec_t a[$]; a = m; endtask
  initial begin
    holder h;
    derived g;
    g = new;
    h = g;
    h.p = m;
    h.take(m);
    clear(m);
    run();
    found = m.find(x) with (x.b == 5);
    $display("%p", m);
  end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& d = compiled.design();
    // One queue row for each member of the structure, with or without its
    // default, and none of a member's element type that differs only in it.
    const auto rows = [&](s::Type value) {
        return std::ranges::count_if(d.types, [&](const s::TypeEntry& t) {
            return t.kind == s::TypeEntryKind::Queue && t.value == value && t.maxElements == 0;
        });
    };
    EXPECT_EQ(rows(s::u2(8)), 1);
    EXPECT_EQ(rows(s::u4(4)), 2);   // l with its default, u without one
    EXPECT_EQ(rows(s::u2(4)), 2);   // i2.j with its default, i1.j without one
    EXPECT_EQ(rows(s::s2(32)), 3);  // z without a default, i1.k and i2.k with theirs
}

// Defaults on a container member and unsupported array members still
// diagnose. A string default belongs to the innermost row (SIR_SPEC 4.3).
TEST(StructContainerDefault, DefaultsOutsideTheFirstSliceAreDiagnostics) {
    struct Case {
        const char* members;
        const char* message;
    };
    for (const auto& c : {
             Case{"int v[$] = '{1, 2};", "with a default of a container member"},
             Case{"int v[$] = '{};", "with a default of a container member"},
             Case{"real v[2][2] = '{'{1, 2}, '{3, 4}};", "with array members"},
         }) {
        for (const auto* container : {"[$]", "[]", "[int]"}) {
            const std::string text = std::string("typedef struct { int a = 1; ") + c.members +
                                     " } rec_t;\nmodule top; rec_t q" + container +
                                     "; initial $display(\"%0d\", q.size()); endmodule\n";
            const auto compiled = compile(text);
            EXPECT_FALSE(compiled.success) << text;
            EXPECT_TRUE(compiled.unsupported) << text << compiled.diagnostics;
            EXPECT_NE(compiled.diagnostics.find(std::string("container of unpacked structures ") +
                                                c.message),
                      std::string::npos)
                << text << compiled.diagnostics;
            EXPECT_TRUE(compiled.verifyErrors.empty()) << compiled.verifyErrors;
        }
    }
    // 7.2.2, 7.4.5 Table 7-1. Preserve the nonempty member initializer.
    for (const auto* container : {"[$]", "[]", "[int]"}) {
        const std::string text =
            std::string("typedef struct { int a = 1; string s = \"abc\"; } rec_t;\n") +
            "module top; rec_t q" + container +
            "; initial $display(\"%0d\", q.size()); endmodule\n";
        const auto compiled = compile(text);
        ASSERT_TRUE(compiled.success) << text << compiled.diagnostics << compiled.verifyErrors;
        const auto& design = compiled.design();
        const auto row = std::ranges::find_if(design.types, [](const s::TypeEntry& entry) {
            return entry.value.kind == s::TypeKind::String && entry.elementDefault != s::kNone;
        });
        ASSERT_NE(row, design.types.end());
        EXPECT_EQ(design.constant(row->elementDefault).bytes, "abc");
    }
    // 7.2.2, 7.4 and SIR_SPEC 4.3. The historical input now has a
    // constant element default on the member container's row.
    for (const auto* container : {"[$]", "[]", "[int]"}) {
        const std::string text =
            std::string("typedef struct { int a = 1; int v[2] = '{1, 2}; } rec_t;\n") +
            "module top; rec_t q" + container +
            "; initial $display(\"%0d\", q.size()); endmodule\n";
        const auto compiled = compile(text);
        ASSERT_TRUE(compiled.success) << text << compiled.diagnostics << compiled.verifyErrors;
        const auto& design = compiled.design();
        const auto row = std::ranges::find_if(design.types, [](const s::TypeEntry& entry) {
            return entry.value == s::u2(64) && entry.elementDefault != s::kNone;
        });
        ASSERT_NE(row, design.types.end());
        const auto& bits = design.constant(row->elementDefault).aWords;
        ASSERT_EQ(bits.size(), 1U);
        EXPECT_EQ(bits[0], 0x0000000100000002ULL);
    }
    // Each dimension retains declaration order in the single cell (5.8).
    for (const auto* container : {"[$]", "[]", "[int]"}) {
        const std::string text =
            std::string(
                "typedef struct { int a = 1; int v[2][2] = '{'{1, 2}, '{3, 4}}; } rec_t;\n") +
            "module top; rec_t q" + container +
            "; initial $display(\"%0d\", q.size()); endmodule\n";
        const auto compiled = compile(text);
        ASSERT_TRUE(compiled.success) << text << compiled.diagnostics << compiled.verifyErrors;
        const auto& design = compiled.design();
        const auto row = std::ranges::find_if(design.types, [](const s::TypeEntry& entry) {
            return entry.value == s::u2(128) && entry.elementDefault != s::kNone;
        });
        ASSERT_NE(row, design.types.end());
        const auto& bits = design.constant(row->elementDefault).aWords;
        ASSERT_EQ(bits.size(), 2U);
        EXPECT_EQ(bits[0], 0x0000000300000004ULL);
        EXPECT_EQ(bits[1], 0x0000000100000002ULL);
    }
    const auto lowered =
        compile("typedef struct { int a = 1; string s = \"\"; int v[$]; } rec_t;\n"
                "module top; rec_t q[$]; initial $display(\"%0d\", q.size()); endmodule\n");
    EXPECT_TRUE(lowered.success) << lowered.diagnostics << lowered.verifyErrors;
}

// A class property of one structure has a field per leaf (SIR_SPEC.md 4.2).
// The leaves that a member default gives are the fields with an initializer,
// and the constructor's own stage sets each of them once, before its body
// (8.7); the others keep their type's default (Table 7-1).
TEST(StructContainerDefault, ClassPropertyLeavesWithADefaultAreSetByConstruction) {
    const auto compiled = compile(std::string(kRecord) + R"(
class holder; rec_t p; endclass
module top; holder o; initial o = new; endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    const auto& d = compiled.design();
    const auto holder =
        std::ranges::find(d.classes, std::string("holder"), &s::ClassDescriptor::name);
    ASSERT_NE(holder, d.classes.end());
    const auto id = static_cast<std::uint32_t>(holder - d.classes.begin());
    ASSERT_NE(holder->constructor, s::kNone);
    std::vector<int> inits(holder->fields.size(), 0);
    for (const auto& block : d.subroutine(holder->constructor).blocks)
        for (const auto& in : block.instrs)
            if (in.op == s::Op::ObjectInit && !in.operands.empty() &&
                in.operands[0].kind == s::Operand::Kind::ClassField && in.operands[0].id == id &&
                in.operands[0].member < inits.size())
                ++inits[in.operands[0].member];
    const std::vector<std::string> given = {"p.b",    "p.l",    "p.z", "p.c", "p.i1.k",
                                            "p.i2.k", "p.i2.j", "p.e", "p.r", "p.f"};
    const std::vector<std::string> none = {"p.u", "p.i1.j", "p.h", "p.s"};
    ASSERT_EQ(holder->fields.size(), given.size() + none.size());
    for (std::size_t k = 0; k < holder->fields.size(); ++k) {
        const auto& field = holder->fields[k];
        const bool defaulted = std::ranges::find(given, field.name) != given.end();
        EXPECT_TRUE(defaulted || std::ranges::find(none, field.name) != none.end()) << field.name;
        EXPECT_EQ(field.hasInitializer, defaulted) << field.name;
        EXPECT_EQ(inits[k], defaulted ? 1 : 0) << field.name;
    }
}

// An instance constant without an initializer (8.19) takes the defaults
// too, and its constructor may set a member that has none. A member that a
// default sets is already set when the body runs, so a body that writes it
// is unsupported, with a diagnostic, not a design the verifier refuses.
TEST(StructContainerDefault, ConstClassPropertyWritesInTheConstructor) {
    const auto design = [](const char* body) {
        return std::string(kRecord) + "class holder;\n  const rec_t p;\n" + body +
               "\nendclass\nmodule top; holder o; initial o = new; endmodule\n";
    };
    const auto none = compile(design("function new(); p.u = 4'b0110; endfunction"));
    EXPECT_TRUE(none.success) << none.diagnostics << none.verifyErrors;
    EXPECT_TRUE(compile(design("")).success);
    for (const auto* body :
         {"function new(); p.b = 8'd1; endfunction", "function new(); p.i2.k = 1; endfunction",
          "function new(); rec_t v; p = v; endfunction"}) {
        const auto compiled = compile(design(body));
        EXPECT_FALSE(compiled.success) << body;
        EXPECT_TRUE(compiled.unsupported) << body << compiled.diagnostics;
        EXPECT_NE(compiled.diagnostics.find(
                      "constructor write to a const class property member with a default"),
                  std::string::npos)
            << body << compiled.diagnostics;
        EXPECT_TRUE(compiled.verifyErrors.empty()) << body << compiled.verifyErrors;
    }
}

// An array of structures as a property, and a structure with an array
// member, have a field per leaf too, with the dimensions in front of the
// leaf's own (SIR_SPEC.md 4.2). A member default gives each element.
TEST(StructContainerDefault, ClassPropertyArraysOfStructuresHaveAnArrayPerLeaf) {
    struct Case {
        const char* text;
        std::vector<std::size_t> dims;  // Of the leaves a and v.
    };
    for (const auto& c :
         {Case{"typedef struct { int a = 1; int v; } rec_t;\nclass holder; rec_t p[2]; endclass\n",
               {1, 1}},
          Case{"typedef struct { int a = 1; int v[2]; } rec_t;\nclass holder; rec_t p; endclass\n",
               {0, 1}},
          Case{"typedef struct { int a = 1; int v[2]; } rec_t;\n"
               "class holder; rec_t p[3]; endclass\n",
               {1, 2}}}) {
        const auto compiled =
            compile(std::string(c.text) + "module top; holder o; initial o = new; endmodule\n");
        ASSERT_TRUE(compiled.success) << c.text << compiled.diagnostics << compiled.verifyErrors;
        const auto& d = compiled.design();
        const auto holder =
            std::ranges::find(d.classes, std::string("holder"), &s::ClassDescriptor::name);
        ASSERT_NE(holder, d.classes.end());
        ASSERT_EQ(holder->fields.size(), 2U) << c.text;
        EXPECT_EQ(holder->fields[0].name, "p.a");
        EXPECT_EQ(holder->fields[1].name, "p.v");
        for (std::size_t k = 0; k < 2; ++k)
            EXPECT_EQ(holder->fields[k].dims.size(), c.dims[k]) << c.text << k;
        EXPECT_TRUE(holder->fields[0].hasInitializer) << c.text;
        EXPECT_FALSE(holder->fields[1].hasInitializer) << c.text;
    }
}

}  // namespace
