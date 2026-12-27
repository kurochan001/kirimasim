// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "kirimasim/front/front.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/verify.h"
#include "kirimasim/vm/vm.h"
#include "verified_run.h"
namespace {
namespace f = kirimasim::front;
namespace s = kirimasim::sir;
namespace k = kirimasim::kernel;
struct Source {
    std::filesystem::path directory;
    std::string file;
    explicit Source(std::string_view text) {
        auto pattern =
            (std::filesystem::temp_directory_path() / "kirimasim-class-front-XXXXXX").string();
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
struct Capture {
    std::FILE* file = std::tmpfile();
    ~Capture() {
        if (file) std::fclose(file);
    }
    std::string text() const {
        EXPECT_EQ(std::fflush(file), 0);
        EXPECT_EQ(std::fseek(file, 0, SEEK_SET), 0);
        std::string result;
        std::array<char, 512> buffer{};
        while (const auto count = std::fread(buffer.data(), 1, buffer.size(), file))
            result.append(buffer.data(), count);
        return result;
    }
};
f::CompileResult compile(std::string_view text, bool initialValues = false) {
    Source source(text);
    EXPECT_FALSE(source.file.empty());
    if (source.file.empty()) return {};
    f::CompileOptions options;
    options.initValues = initialValues;
    return f::compile(std::vector<std::string>{source.file}, options);
}
unsigned slot(const s::Design& d, std::string_view suffix) {
    for (unsigned i = 0; i < d.slots.size(); ++i)
        if (d.slots[i].name.ends_with(suffix)) return i;
    ADD_FAILURE() << suffix;
    return 0;
}
TEST(ClassFront, CanonicalSpecializationsAndInterfacesSurviveDetachedSource) {
    auto compiled = compile(R"(
interface class Reader; pure virtual function int read_value(); endclass
class Box #(int W=32) implements Reader;
 bit[W-1:0] data;
 virtual function int read_value(); return W; endfunction
endclass
module top;
 typedef Box#(65) Alias;
 Box#(65) left; Alias same; Box#(129) wide; Reader view;
 initial begin left=new;same=left;wide=new;view=left;
 $display("%0d %0d",view.read_value(),wide.read_value());end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    ASSERT_EQ(compiled.design().classes.size(), 3U);
    const auto& d = compiled.design();
    EXPECT_EQ(d.slots[slot(d, "left")].type, d.slots[slot(d, "same")].type);
    EXPECT_NE(d.slots[slot(d, "left")].type, d.slots[slot(d, "wide")].type);
    unsigned interfaces = 0;
    for (unsigned i = 0; i < d.classes.size(); ++i)
        if (d.classes[i].interfaceClass) {
            ++interfaces;
            EXPECT_EQ(d.classes[i].constructor, s::kNone);
            for (const auto& sub : d.subroutines)
                EXPECT_NE(sub.classOwner, s::ClassId{i});
        }
    EXPECT_EQ(interfaces, 1U);
    Capture output;
    ASSERT_NE(output.file, nullptr);
    k::Context ctx({output.file, output.file});
    const auto result = kirimasim::test::runVerified(d, ctx);
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(output.text(), "65 129\n");
}
TEST(ClassFront, SourceSeedsAndCopyRetainObjectStateWithoutConstructorReplay) {
    auto compiled = compile(R"(
class Box;
 static int count=0;
 function new();count++;endfunction
endclass
module top;Box original,copied;
 initial begin original=new;original.srandom(123);copied=new original;
 $display("%0d",Box::count);end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    Capture output;
    ASSERT_NE(output.file, nullptr);
    k::Context ctx({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(output.text(), "1\n");
    const auto a = ctx.heap().objectInfo(
        {*ctx.store().element(k::SlotId{slot(compiled.design(), "original")}, 0), &ctx.heap()});
    const auto b = ctx.heap().objectInfo(
        {*ctx.store().element(k::SlotId{slot(compiled.design(), "copied")}, 0), &ctx.heap()});
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    EXPECT_EQ(a.value.randomState, 123U);
    EXPECT_EQ(b.value.randomState, a.value.randomState);
    EXPECT_NE(a.value.identity, b.value.identity);
}
// The option structures of a covergroup have no storage yet: each way to reach
// one is a diagnostic at the source, never a slot number past the last slot.
TEST(ClassFront, CovergroupOptionStructuresAreSourceDiagnostics) {
    // Two literals written next to each other would read as a missing comma.
    const std::vector<std::string> bodies = {
        "initial $display(\"%0d\",cg::type_option.weight);",
        "initial $display(\"%s\",cg::type_option.comment);",
        "int w;initial w=cg::type_option.goal;",
        "initial cg::type_option.weight=2;",
        "initial begin cg::type_option.goal=1;$finish;end",
        std::string("function automatic int f();return cg::type_option.weight;endfunction ") +
            "initial $display(\"%0d\",f());",
        "task automatic t();$display(\"%0d\",cg::type_option.weight);endtask initial t();",
        "initial fork $display(\"%0d\",cg::type_option.weight);join",
        "if(1) begin:g initial $display(\"%0d\",cg::type_option.weight);end",
        std::string(
            "class Box;function int f();return cg::type_option.weight;endfunction endclass ") +
            "Box b;initial begin b=new;$display(\"%0d\",b.f());end",
    };
    for (const auto& body : bodies) {
        const std::string source =
            std::string("module top;covergroup cg;endgroup ") + body + " endmodule";
        const auto compiled = compile(source.c_str());
        EXPECT_TRUE(compiled.success) << source << compiled.diagnostics << compiled.verifyErrors;
        EXPECT_TRUE(compiled.verifyErrors.empty()) << source << compiled.verifyErrors;
    }
    // A covergroup without a point has its type options too (19.11). The
    // coverage runtime holds them (19.7.1): whatever does not read or assign
    // one member is refused in every place and for every item that has them,
    // never a second copy that the runtime does not see.
    const auto replace = [](std::string text, std::string_view from, std::string_view to) {
        for (auto at = text.find(from); at != std::string::npos;
             at = text.find(from, at + to.size()))
            text.replace(at, from.size(), to);
        return text;
    };
    const std::string group =
        "covergroup cg; a:coverpoint x {bins b={1};} b:coverpoint x {bins b={1};} ab:cross a,b; "
        "endgroup ";
    const std::string shared =
        "int x,v; " + group +
        "cg h=new; function automatic void set(output int o);o=3;endfunction "
        "function automatic void change(ref int r);r=3;endfunction ";
    struct Place {
        const char* text;
        bool waits;  // Event controls are legal here (13.4).
    };
    const std::array<Place, 8> places = {{
        {"module top; @ initial begin # end endmodule", true},
        {"module top; @ if(1) begin:g initial begin # end end endmodule", true},
        {"module top; @ initial fork begin # end join endmodule", true},
        {"module top; @ task automatic t(); # endtask initial t(); endmodule", true},
        {"module top; @ function automatic void f(); # endfunction initial f(); endmodule", false},
        {"module top; @ function static void f(); # endfunction initial f(); endmodule", false},
        {"module top; @ class Box;function void f(); # endfunction endclass "
         "Box b;initial begin b=new;b.f();end endmodule",
         false},
        {"interface bus; @ initial begin # end endinterface module top; bus i(); endmodule", true},
    }};
    const std::array structures = {"cg::type_option", "h.type_option", "cg::a::type_option",
                                   "cg::ab::type_option"};
    const std::array uses = {
        "~.weight++;",
        "v=--~.weight;",
        "set(~.weight);",
        "change(~.weight);",
        "void'($sscanf(\"7\",\"%d\",~.weight));",
        "{v,~.weight}=64'd5;",
        "~.weight[2]=1;",
        "~.comment[0]=\"z\";",
        "$display(\"%p\",~);",
        "v=int'(~==~);",
        "@(~.weight);",
    };
    for (const auto& place : places) {
        for (const std::string structure : structures) {
            const auto design = [&](std::string_view use) {
                return replace(replace(replace(place.text, "@", shared), "#", use), "~", structure);
            };
            const std::string supported = design("v=~.weight;~.goal=90;~.comment=\"k\";");
            const auto control = compile(supported);
            EXPECT_TRUE(control.success) << supported << control.diagnostics;
            for (const std::string use : uses) {
                if (use.starts_with('@') && !place.waits) continue;
                const std::string source = design(use);
                const auto compiled = compile(source);
                EXPECT_FALSE(compiled.success) << source;
                EXPECT_TRUE(compiled.unsupported) << source << compiled.diagnostics;
                EXPECT_NE(compiled.diagnostics.find(
                              "'type_option' of a covergroup except to read or assign one member"),
                          std::string::npos)
                    << source << compiled.diagnostics;
                EXPECT_TRUE(compiled.verifyErrors.empty()) << source << compiled.verifyErrors;
            }
        }
    }
}
TEST(ClassFront, CoverageTypeOptionsAreReadAndAssignedByMemberOnly) {
    // The coverage runtime holds the type options (19.7.1), and only a read
    // and a plain assignment of one member reach it. Every other use is
    // refused: a variable of its own would hold values that it never sees.
    const std::string_view head =
        "module top;int x,y;covergroup cg;a:coverpoint x{bins b={1};}b:coverpoint y{bins b={1};}"
        "c:cross a,b;endgroup var type(@) s;"
        "function automatic int byRef(ref int v);return v;endfunction "
        "function automatic void setRef(ref int v);v=4;endfunction "
        "function automatic void setOut(output int v);v=4;endfunction "
        "function automatic void addInOut(inout int v);v=v+4;endfunction "
        "function automatic void whole(type(@) v);y=v.weight;endfunction ";
    const std::vector<std::string_view> owners = {"cg::type_option", "cg::a::type_option",
                                                  "cg::c::type_option"};
    const std::vector<std::string_view> containers = {
        "initial begin # end", "task automatic t();# endtask initial t();",
        "initial fork begin # end join", "if(1) begin:g initial begin # end end",
        "class Box;task run();# endtask endclass Box o;initial begin o=new;o.run();end"};
    const std::vector<std::string_view> accepted = {"y=@.weight;", "@.weight=4;", "y=@.weight[0];",
                                                    "$display(\"%s\",@.comment);", "y=s.weight;"};
    const std::vector<std::string_view> refused = {"@.weight++;",
                                                   "y=++@.weight;",
                                                   "@.weight+=3;",
                                                   "y=byRef(@.weight);",
                                                   "setRef(@.weight);",
                                                   "setOut(@.weight);",
                                                   "addInOut(@.weight);",
                                                   "void'($sscanf(\"7\",\"%d\",@.weight));",
                                                   "{x,y,@.weight}={32'd1,32'd2,32'd3};",
                                                   "@.weight[2]=1;",
                                                   "$display(\"%p\",@);",
                                                   "s=@;",
                                                   "@=s;",
                                                   "y=32'(s==@);",
                                                   "whole(@);",
                                                   "@(@.weight)y=1;"};
    const auto put = [](std::string text, char mark, std::string_view with) {
        // "@(" is an event control, not the mark.
        for (std::size_t at = 0; (at = text.find(mark, at)) != std::string::npos;) {
            if (mark == '@' && text.compare(at, 3, "@(@") == 0) {
                ++at;
                continue;
            }
            text.replace(at, 1, with);
            at += with.size();
        }
        return text;
    };
    for (const auto owner : owners)
        for (const auto container : containers) {
            const auto compiled = [&](std::string_view use) {
                const std::string body = put(std::string(container), '#', use);
                return compile(put(std::string(head) + body + " endmodule", '@', owner));
            };
            for (const auto use : accepted) {
                const auto result = compiled(use);
                EXPECT_TRUE(result.success) << owner << " | " << container << " | " << use << "\n"
                                            << result.diagnostics << result.verifyErrors;
            }
            for (const auto use : refused) {
                const auto result = compiled(use);
                EXPECT_FALSE(result.success) << owner << " | " << container << " | " << use;
                EXPECT_TRUE(result.unsupported)
                    << owner << " | " << container << " | " << use << "\n"
                    << result.diagnostics << result.verifyErrors;
                EXPECT_TRUE(result.verifyErrors.empty()) << result.verifyErrors;
            }
        }
}
TEST(ClassFront, WaitsForAChangeOfACoverageOptionAreRefused) {
    // Nothing tells a process that an option changed (19.7.1, 19.10), so a
    // read that a process waits on is refused, and one that happens at a time
    // of its own stays. A reference through the handle of a covergroup adds
    // nothing to always_comb, as for a class object (9.2.2.2.1).
    const std::string_view head =
        "module top;int x,w;reg c;covergroup cg;a:coverpoint x{bins b={1};}b:coverpoint x{bins "
        "b={1};}ab:cross a,b;endgroup cg h=new;function automatic int f();return ~;endfunction "
        "function automatic int g();return f();endfunction class M;function int m();return "
        "~;endfunction endclass M o=new;";
    enum class Of { Any, Type, Instance };
    struct Place {
        std::string_view text;
        Of of;
    };
    // slang lets no option of an instance into a continuous assignment, a
    // force or $monitor.
    const std::vector<Place> refused = {
        {"assign w=~;", Of::Type},
        {"wire [31:0] n=~;", Of::Type},
        {"sub u(~);endmodule module sub(input int p);", Of::Type},
        {"wire n;buf u(n,~[2]);", Of::Type},
        {"always_comb w=~;", Of::Type},
        {"always_comb w=g();", Of::Type},
        {"always_latch w=~;", Of::Type},
        {"if(1) begin:gen always_comb w=~;end", Of::Type},
        {"always @* w=~;", Of::Any},
        {"always @(~+1) w=1;", Of::Any},
        {"initial begin wait(~==4);end", Of::Any},
        {"initial begin wait(g()==4);end", Of::Any},
        {"initial begin wait(o.m()==4);end", Of::Any},
        {"initial fork begin wait(~==4);end join", Of::Any},
        {"task automatic t();wait(~==4);endtask initial t();", Of::Any},
        {"class W;task run();wait(~==4);endtask endclass W z=new;initial z.run();", Of::Any},
        {"initial begin @(~+1);end", Of::Any},
        {"initial begin @(posedge c or g());end", Of::Any},
        {"initial w=@(~+1) 1;", Of::Any},
        {"initial w<=@(~+1) 1;", Of::Any},
        {"covergroup k@(~+1);coverpoint x{bins b={0};}endgroup k z=new;", Of::Any},
        {"initial $monitor(\"%0d\",~);", Of::Type},
        {"initial assign w=~;", Of::Type},
        {"initial force w=~;", Of::Type}};
    const std::vector<Place> accepted = {{"initial w=~;", Of::Any},
                                         {"initial $strobe(\"%0d\",~);", Of::Type},
                                         {"always @(posedge c iff ~==4) w=1;", Of::Any},
                                         {"initial begin @(posedge c iff g()==4);end", Of::Any},
                                         {"always_ff @(posedge c) w<=~;", Of::Any},
                                         {"assign w=g();", Of::Any},
                                         {"always_comb w=~;", Of::Instance},
                                         {"always_comb w=g();", Of::Instance},
                                         {"always_latch w=~;", Of::Instance}};
    const std::vector<std::pair<std::string_view, Of>> reads = {
        {"cg::type_option.weight", Of::Type},    {"h.type_option.weight", Of::Type},
        {"cg::a::type_option.weight", Of::Type}, {"cg::ab::type_option.weight", Of::Type},
        {"h.option.weight", Of::Instance},       {"h.a.option.weight", Of::Instance}};
    for (const auto& [read, of] : reads) {
        const auto compiled = [&](const Place& place) {
            std::string text = std::string(head) + std::string(place.text) + " endmodule";
            for (auto at = text.find('~'); at != std::string::npos; at = text.find('~', at))
                text.replace(at, 1, read);
            return compile(text);
        };
        for (const auto& place : refused) {
            if (place.of != Of::Any && place.of != of) continue;
            const auto result = compiled(place);
            EXPECT_FALSE(result.success) << read << " | " << place.text;
            EXPECT_TRUE(result.unsupported) << read << " | " << place.text << "\n"
                                            << result.diagnostics << result.verifyErrors;
            EXPECT_NE(result.diagnostics.find("waiting for a change of '"), std::string::npos)
                << read << " | " << place.text << "\n"
                << result.diagnostics;
        }
        for (const auto& place : accepted) {
            if (place.of != Of::Any && place.of != of) continue;
            const auto result = compiled(place);
            EXPECT_TRUE(result.success) << read << " | " << place.text << "\n"
                                        << result.diagnostics << result.verifyErrors;
        }
    }
}
TEST(ClassFront, UnsupportedClassBoundariesAreSourceDiagnostics) {
    for (const auto* source :
         {"class Box;int data;endclass module top;Box a;int r;initial begin a=new;"
          "r<=@(a.data) 7;end endmodule",
          // Events in a dynamic container stay unsupported (15.5).
          "class Box;event e[$];endclass module top;Box a;initial a=new;endmodule"}) {
        const auto compiled = compile(source);
        EXPECT_FALSE(compiled.success) << source;
        EXPECT_TRUE(compiled.unsupported) << compiled.diagnostics << compiled.verifyErrors;
        EXPECT_TRUE(compiled.verifyErrors.empty()) << compiled.verifyErrors;
    }
    const auto initialized =
        compile("class Box;int data;endclass module top;Box a;initial a=new;endmodule", true);
    EXPECT_FALSE(initialized.success);
    EXPECT_TRUE(initialized.unsupported);
    EXPECT_TRUE(initialized.verifyErrors.empty());
}
TEST(ClassFront, ScalarPropertyAcceptsAnUpdate) {
    const auto update = compile(
        "class Box;int data;endclass module top;Box a;initial begin a=new;a.data<=3;end endmodule");
    ASSERT_TRUE(update.success) << update.diagnostics << update.verifyErrors;
    EXPECT_FALSE(update.unsupported);
    EXPECT_TRUE(update.verifyErrors.empty());
    k::Context ctx;
    const auto run = kirimasim::test::runVerified(update.design(), ctx);
    EXPECT_EQ(run.reason, k::EndReason::Quiescent) << run.error;
}
TEST(ClassFront, NullMethodChecksFollowArgumentEffectsAndPrecedeTheBody) {
    auto compiled = compile(R"(
class Box;
 static int effects=0;
 function void change(int n); effects+=100;endfunction
endclass
module top;Box object;
 function int step();Box::effects++;return 1;endfunction
 initial object.change(step());
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    Capture output;
    ASSERT_NE(output.file, nullptr);
    k::Context ctx({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
    EXPECT_EQ(result.reason, k::EndReason::Error);
    EXPECT_EQ(*ctx.store().element(k::SlotId{slot(compiled.design(), "effects")}, 0), 1U);
    EXPECT_NE(output.text().find("null class handle access"), std::string::npos);
    EXPECT_NE(output.text().find("design.sv:8: error:"), std::string::npos);
}
TEST(ClassFront, FailedTaskCastPreservesDestinationAndArgumentEffects) {
    auto compiled = compile(R"(
class Base; endclass
class Derived extends Base; endclass
module top;
 Derived saved,dest[2]; Base source;
 int selected=0,calls=0;
 function int index_value();calls++;return selected;endfunction
 function Base source_value();calls++;selected=1;return source;endfunction
 initial begin
  saved=new;dest[0]=saved;source=new;
  $cast(dest[index_value()],source_value());
  $display("continued");
 end
 final $display("%b %b %0d %0d",dest[0]==saved,dest[1]==null,calls,selected);
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    Capture output;
    ASSERT_NE(output.file, nullptr);
    k::Context ctx({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent);
    const auto text = output.text();
    EXPECT_NE(text.find("class $cast failed"), std::string::npos);
    EXPECT_NE(text.find("design.sv:11: error:"), std::string::npos);
    EXPECT_NE(text.find("1 1 2 1\n"), std::string::npos);
    EXPECT_NE(text.find("continued"), std::string::npos);
}

TEST(ClassFront, StaticOnlyCallsDoNotCreateObjectDescriptorsForUnusedFields) {
    for (const auto* source :
         {"class Box;event unused;static function int read_value();return 9;endfunction endclass "
          "module top;initial $display(\"%0d\",Box::read_value());endmodule",
          "class Box;event unused;endclass module top;function automatic Box never();return "
          "null;endfunction initial $display(\"%0d\",9);endmodule"}) {
        auto compiled = compile(source);
        ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
        EXPECT_TRUE(compiled.design().classes.empty());
        Capture output;
        ASSERT_NE(output.file, nullptr);
        k::Context ctx({output.file, output.file});
        ASSERT_EQ(kirimasim::test::runVerified(compiled.design(), ctx).reason,
                  k::EndReason::Quiescent);
        EXPECT_EQ(output.text(), "9\n");
    }
}
// SIR_SPEC 7.2 requires explicit normal scope exits, including return.
// Runtime call cleanup can hide a producer violation from output-only tests.
TEST(ClassFront, ReturnsCloseNamedScopesInTheProducedControlFlow) {
    auto compiled = compile(R"(
module top;
 function automatic int scoped(input bit stop);
  begin: region
   fork begin #1;$display("child");end join_none
   if(stop) disable region;
   return 7;
  end
  return 9;
 endfunction
 initial begin int n;n=scoped(0);#2;end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    ASSERT_GT(compiled.design().numScopes, 0U);
    bool checked = false;
    for (const auto& sub : compiled.design().subroutines) {
        if (!sub.name.ends_with("scoped")) continue;
        checked = true;
        std::vector<std::array<bool, 2>> seen(sub.blocks.size());
        std::vector<std::pair<unsigned, bool>> pending{{0, false}};
        unsigned returns = 0;
        while (!pending.empty()) {
            const auto [block, incoming] = pending.back();
            pending.pop_back();
            if (seen[block][incoming ? 1 : 0]) continue;
            seen[block][incoming ? 1 : 0] = true;
            bool active = incoming;
            for (const auto& instruction : sub.blocks[block].instrs) {
                if (instruction.op == s::Op::ScopeEnter) active = true;
                if (instruction.op == s::Op::ScopeLeave || instruction.op == s::Op::DisableScope)
                    active = false;
                if (instruction.op == s::Op::Ret) {
                    ++returns;
                    EXPECT_FALSE(active) << sub.name << " block " << block;
                }
                if (s::isTerminator(instruction.op))
                    for (const auto& operand : instruction.operands)
                        if (operand.kind == s::Operand::Kind::Block)
                            pending.emplace_back(operand.id, active);
            }
        }
        EXPECT_GE(returns, 1U);
    }
    EXPECT_TRUE(checked);
}
TEST(ClassFront, VMStillRejectsAtStarObjectObservationBeforeRuntimeStorage) {
    auto compiled =
        compile("class Box;int data;endclass module top;Box object;initial object=new;endmodule");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    auto design = compiled.design();
    ASSERT_FALSE(design.processes.empty());
    design.processes[0].kind = s::ProcessKind::CombAt;
    ASSERT_TRUE(s::verify(design).empty());
    k::Context ctx;
    const auto result = kirimasim::test::runVerified(design, ctx);
    EXPECT_EQ(result.reason, k::EndReason::Internal);
    EXPECT_NE(result.error.find("observation"), std::string::npos);
    EXPECT_EQ(ctx.store().size(), 0U);
    EXPECT_EQ(ctx.heap().objectStats().entries, 0U);
}
TEST(ClassFront, IndependentStaticClassCallsKeepOrdinarySensitivity) {
    auto compiled = compile(R"(
class Box;
 static int signal=0;
 int value=29;
 static function int inner();return signal;endfunction
 static function int outer();return inner();endfunction
endclass
module top;
 Box object;int observed;
 always_comb observed=Box::outer();
 initial begin object=new;#1;Box::signal=7;#1;
 $display("%0d %0d",object.value,observed);end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    Capture output;
    ASSERT_NE(output.file, nullptr);
    k::Context ctx({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(output.text(), "29 7\n");

    // 10.6.1-2, SCHEDULER_SPEC 14 (:issue: 229). The override observes the ordinary
    // signal, directly or through calls. Only the caller needs the object.
    for (const bool net : {false, true})
        for (const bool force : {false, true}) {
            if (net && !force) continue;
            for (const auto* rhs : {"Box::signal", "Box::outer(Box::signal)"}) {
                const auto source =
                    std::string("class Box; static int signal; int value=29;"
                                "static function int inner(int x); return x; endfunction "
                                "static function int outer(int x); return inner(x); endfunction "
                                "endclass module dut; ") +
                    (net ? "wire [7:0] target = 8'h11;" : "logic [7:0] target;") +
                    " endmodule module top; dut d(); Box obj; initial begin obj=new;"
                    "Box::signal=90; " +
                    (force ? "force" : "assign") + " d.target=" + rhs +
                    "; #1; $display(\"%h\",d.target); Box::signal=50;"
                    "#1; $display(\"%h\",d.target); " +
                    (force ? "release" : "deassign") +
                    " d.target; Box::signal=6; #1; $display(\"%h %0d\",d.target,obj.value);"
                    "end endmodule";
                SCOPED_TRACE(source);
                const auto design = compile(source);
                ASSERT_TRUE(design.success) << design.diagnostics << design.verifyErrors;
                Capture log;
                ASSERT_NE(log.file, nullptr);
                k::Context simulation({log.file, log.file});
                const auto run = kirimasim::test::runVerified(design.design(), simulation);
                ASSERT_EQ(run.reason, k::EndReason::Quiescent) << run.error;
                EXPECT_EQ(log.text(), net ? "5a\n32\n11 29\n" : "5a\n32\n32 29\n");
            }
        }
}
TEST(ClassFront, SelectedPropertyWritesKeepTheirSourceBoundaries) {
    for (const auto* statement :
         {"a.data[1]<=1;", "a.data[1]<=#1 1;", "a.data[1]<=@(go) 1;", "a.data[2:1]<=1;",
          "a.data[at]<=1;", "a.data[at+:2]<=1;", "a.pair.hi<=1;", "a.pair.hi[1]<=#1 1;"}) {
        const auto source =
            std::string("typedef struct packed {logic [3:0] hi;logic [3:0] lo;} pair_t;"
                        "class Box;int data;pair_t pair;endclass "
                        "module top;Box a;event go;int at=1;initial begin a=new;") +
            statement + "end endmodule";
        const auto compiled = compile(source);
        ASSERT_TRUE(compiled.success) << statement << compiled.diagnostics << compiled.verifyErrors;
        EXPECT_FALSE(compiled.unsupported) << statement;
        EXPECT_TRUE(compiled.diagnostics.empty()) << compiled.diagnostics;
        EXPECT_TRUE(compiled.verifyErrors.empty()) << compiled.verifyErrors;
    }
    const auto constant =
        compile("class Box;const logic [7:0] data;function new();data[1]=1;endfunction endclass "
                "module top;Box a;initial a=new;endmodule");
    EXPECT_FALSE(constant.success);
    EXPECT_TRUE(constant.unsupported) << constant.diagnostics << constant.verifyErrors;
    EXPECT_TRUE(constant.verifyErrors.empty()) << constant.verifyErrors;
}
TEST(ClassFront, ObjectObservationThroughOrdinaryCallsKeepsItsSourceBoundary) {
    // A direct dynamic member on this RHS is already illegal in the frontend.
    const auto direct = compile("class Box; int value; endclass module top; Box obj; int result;"
                                "initial begin obj=new; force result=obj.value; end endmodule");
    EXPECT_FALSE(direct.success);
    EXPECT_FALSE(direct.diagnostics.empty());
    EXPECT_TRUE(direct.verifyErrors.empty());
    // Waits in procedural code capture the fields they read (SCHEDULER_SPEC.md
    // 9.5, approved 2026-12-02); these observers choose their dependencies
    // statically and keep the boundary.
    for (const auto* observer :
         {"$monitor(\"%0d\",outer());", "result<=@(outer()) 7;", "result<=@(signal iff outer()) 7;",
          "force result=outer();", "assign result=outer();"}) {
        const auto source =
            std::string("class Box;int value=7;endclass module top;Box object;int result,signal;"
                        "function int inner();return object.value;endfunction "
                        "function int outer();if(signal)return outer();return inner();endfunction "
                        "initial begin object=new;") +
            observer + " end endmodule";
        const auto compiled = compile(source);
        EXPECT_FALSE(compiled.success) << observer;
        EXPECT_TRUE(compiled.unsupported) << compiled.diagnostics << compiled.verifyErrors;
        EXPECT_NE(compiled.diagnostics.find("dependency observation"), std::string::npos)
            << compiled.diagnostics;
        EXPECT_TRUE(compiled.verifyErrors.empty()) << compiled.verifyErrors;
    }
}
TEST(ClassFront, VMChecksObserverCallClosureBeforeAnyRuntimeStorage) {
    for (const auto* observer : {"$monitor(\"%0d\",middle());", "signal<=@(middle()) 7;",
                                 "signal<=@(signal iff middle()) 7;", "force scratch=middle();",
                                 "assign scratch=middle();"}) {
        const auto source =
            std::string("class Box;int value=7;endclass module top;Box object;int signal,scratch;"
                        "function int numeric();return signal;endfunction "
                        "function int object_value();return object.value;endfunction "
                        "function int middle();return numeric();endfunction "
                        "initial begin object=new;scratch=object_value();") +
            observer + " end endmodule";
        auto compiled = compile(source);
        ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
        auto design = compiled.design();
        s::SubroutineId numeric = s::kNone, property = s::kNone;
        for (std::size_t i = 0; i < design.subroutines.size(); ++i) {
            const auto& sub = design.subroutines[i];
            if (sub.name.ends_with(".numeric")) numeric = s::SubroutineId{static_cast<unsigned>(i)};
            if (sub.name.ends_with(".object_value"))
                property = s::SubroutineId{static_cast<unsigned>(i)};
        }
        ASSERT_NE(numeric, s::kNone);
        ASSERT_NE(property, s::kNone);
        unsigned changed = 0;
        for (auto& sub : design.subroutines)
            for (auto& block : sub.blocks)
                for (auto& in : block.instrs)
                    if (in.op == s::Op::Call && in.operands[0].asSubroutine() == numeric) {
                        in.operands[0] = s::Operand::subroutine(property);
                        ++changed;
                    }
        ASSERT_EQ(changed, 1U);
        ASSERT_TRUE(s::verify(design).empty());
        k::Context ctx;
        const auto result = kirimasim::test::runVerified(design, ctx);
        EXPECT_EQ(result.reason, k::EndReason::Internal) << observer;
        EXPECT_NE(result.error.find("observation"), std::string::npos) << result.error;
        EXPECT_EQ(ctx.store().size(), 0U);
        EXPECT_EQ(ctx.heap().stats().cells, 0U);
        EXPECT_EQ(ctx.heap().objectStats().entries, 0U);
        EXPECT_EQ(ctx.activations().stats().live, 0U);
    }
}
TEST(ClassFront, ExplicitClocksExecuteObjectBodiesWithVerifiedNumericTriggers) {
    for (const auto* keyword : {"always", "always_ff"}) {
        const auto source =
            std::string("class Box;int value=0;function void bump();value++;endfunction endclass "
                        "module top;Box object;bit clock=0;") +
            keyword +
            " @(posedge clock) object.bump();initial begin object=new;"
            "#1 clock=1;#1 clock=0;#1 clock=1;#1 "
            "$display(\"%0d\",object.value);end endmodule";
        auto compiled = compile(source);
        ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
        ASSERT_TRUE(s::verify(compiled.design()).empty());
        unsigned clocks = 0;
        for (const auto& process : compiled.design().processes)
            if (process.kind == s::ProcessKind::Ff || process.kind == s::ProcessKind::FfPlain) {
                ++clocks;
                ASSERT_EQ(process.triggers.size(), 1U);
                EXPECT_NE(process.triggers[0].range.slot, s::kNone);
                EXPECT_EQ(process.triggers[0].guard, s::kNone);
                EXPECT_EQ(process.triggers[0].watch, s::kNone);
            }
        EXPECT_EQ(clocks, 1U);
        Capture output;
        k::Context ctx({output.file, output.file});
        const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
        EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
        EXPECT_EQ(output.text(), "2\n");
    }
}
TEST(ClassFront, ClockedBodiesRetainReceiversAndVirtualDispatchAcrossAllocationPressure) {
    for (const auto* keyword : {"always", "always_ff"}) {
        const auto source =
            std::string("class Box;int value;virtual function int read_value();return -1;"
                        "endfunction endclass class Child extends Box;"
                        "function int read_value();repeat(300)begin automatic Box junk;"
                        "junk=new;end return value;endfunction endclass "
                        "module top;Box object;bit clock=0;int sampled,hits;"
                        "function automatic Box select_object();Box saved=object;"
                        "object=null;return saved;endfunction ") +
            keyword +
            " @(posedge clock)begin automatic Child child;child=new;child.value=29;"
            "object=child;sampled=select_object().read_value();hits++;end "
            "initial begin repeat(20)begin #1 clock=1;#1;"
            "if(sampled!=29)$fatal(1,\"receiver lost\");clock=0;end "
            "$display(\"%0d %0d\",sampled,hits);end endmodule";
        auto compiled = compile(source);
        ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
        Capture output;
        k::Context ctx({output.file, output.file});
        const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
        ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
        EXPECT_EQ(output.text(), "29 20\n");
        EXPECT_LT(ctx.heap().objectStats().live, 400U);
    }
}
TEST(ClassFront, ClockedObjectBodyDoesNotAuthorizeObjectDependentTriggerCallbacks) {
    for (const auto* keyword : {"always", "always_ff"})
        for (const auto* event : {"posedge clock iff middle()"}) {
            const auto source =
                std::string("class Box;int value=7;function void bump();value++;endfunction "
                            "endclass module top;Box object;bit clock=0,gate=1;int scratch;"
                            "function bit numeric();return gate;endfunction "
                            "function bit property_value();return object.value==7;endfunction "
                            "function bit middle();return numeric();endfunction ") +
                keyword + " @(" + event +
                ") object.bump();initial begin object=new;"
                "scratch=property_value();#1 clock=1;#1;end endmodule";
            auto compiled = compile(source);
            ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
            auto design = compiled.design();
            s::SubroutineId numeric = s::kNone, property = s::kNone;
            for (std::size_t i = 0; i < design.subroutines.size(); ++i) {
                const auto& sub = design.subroutines[i];
                if (sub.name.ends_with(".numeric"))
                    numeric = s::SubroutineId{static_cast<unsigned>(i)};
                if (sub.name.ends_with(".property_value"))
                    property = s::SubroutineId{static_cast<unsigned>(i)};
            }
            ASSERT_NE(numeric, s::kNone);
            ASSERT_NE(property, s::kNone);
            unsigned changed = 0;
            for (auto& sub : design.subroutines)
                for (auto& block : sub.blocks)
                    for (auto& in : block.instrs)
                        if (in.op == s::Op::Call && in.operands[0].asSubroutine() == numeric) {
                            in.operands[0] = s::Operand::subroutine(property);
                            ++changed;
                        }
            ASSERT_EQ(changed, 1U);
            ASSERT_TRUE(s::verify(design).empty());
            k::Context ctx;
            const auto result = kirimasim::test::runVerified(design, ctx);
            EXPECT_EQ(result.reason, k::EndReason::Internal) << event;
            EXPECT_NE(result.error.find("observation"), std::string::npos) << result.error;
            EXPECT_EQ(ctx.store().size(), 0U);
            EXPECT_EQ(ctx.heap().objectStats().entries, 0U);
            EXPECT_EQ(ctx.heap().stats().cells, 0U);
            EXPECT_EQ(ctx.activations().stats().live, 0U);
        }
}
TEST(ClassFront, ClockedNullPropertyAccessRetainsThePositionedRuntimeError) {
    for (const auto* keyword : {"always", "always_ff"}) {
        const auto source = std::string("class Box;int value=7;endclass module top;Box object;"
                                        "bit clock=0;int sampled;") +
                            keyword +
                            " @(posedge clock)sampled=object.value;"
                            "initial #1 clock=1;endmodule";
        auto compiled = compile(source);
        ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
        Capture output;
        k::Context ctx({output.file, output.file});
        const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
        EXPECT_EQ(result.reason, k::EndReason::Error) << result.error;
        EXPECT_NE(output.text().find("null"), std::string::npos) << output.text();
        EXPECT_EQ(ctx.heap().objectStats().live, 0U);
    }
}
TEST(ClassFront, ClockedObjectReadsCaptureOrdinaryNbaPayloadBeforeBodyMutation) {
    for (const auto* keyword : {"always", "always_ff"}) {
        const auto source =
            std::string("class Box;logic[128:0] data;endclass module top;Box object;"
                        "bit clock=0;logic[128:0] sampled;") +
            keyword +
            " @(posedge clock)begin object.data='z;sampled<=object.data;object.data='0;end "
            "initial begin object=new;#1 clock=1;#1;"
            "if(sampled!=='z || object.data!=='0)$fatal(1,\"payload not captured\");"
            "$display(\"captured\");end endmodule";
        auto compiled = compile(source);
        ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
        Capture output;
        k::Context ctx({output.file, output.file});
        const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
        EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
        EXPECT_EQ(output.text(), "captured\n");
    }
}
TEST(ClassFront, ImplicitClassBodiesObserveArgumentsAndStaticMethodsSeparately) {
    auto compiled = compile(R"(
class Box;
 static int hidden=11;
 int value=7;
 function int read_value(int n);return value+n+hidden;endfunction
 static function int read_hidden();return hidden;endfunction
endclass
module top;
 Box object=new;
 int input_value=1,arg_bias=2,observed,static_result;
 function int argument_value();return input_value+arg_bias;endfunction
 function int outer();return object.read_value(argument_value());endfunction
 always_comb observed=outer();
 always_comb static_result=Box::read_hidden();
 initial begin
 #1;$display("%0d",observed);
 Box::hidden=100;object.value=20;
 #1;$display("%0d %0d",observed,static_result);
 object=new;#1;$display("%0d",observed);
 arg_bias=3;#1;$display("%0d",observed);
 input_value=2;#1;$display("%0d",observed);
 end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    unsigned watched = 0;
    for (const auto& process : compiled.design().processes)
        if (process.kind == s::ProcessKind::Comb) {
            for (const auto& trigger : process.triggers) {
                const auto& name = compiled.design().slot(trigger.range.slot).name;
                EXPECT_TRUE(name.ends_with("input_value") || name.ends_with("arg_bias") ||
                            name.ends_with("hidden"))
                    << name;
                ++watched;
            }
        }
    EXPECT_EQ(watched, 3U);
    Capture output;
    k::Context ctx({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(output.text(), "21\n21 100\n21\n111\n112\n");
}
TEST(ClassFront, ImplicitVirtualCallsExcludeReceiverAndOverrideBodyReads) {
    auto compiled = compile(R"(
class Box;
 int value=7;
 virtual function int read_value(int n);return value+n;endfunction
endclass
class Child extends Box;
 static int extra=3;
 function new();value=29;endfunction
 function int read_value(int n);
 repeat(300)begin automatic Box junk;junk=new;end
 return value+n+extra;
 endfunction
endclass
module top;
 Box base=new;Child child=new;
 bit select_child=1;int input_value=1,observed,calls=0;
 function automatic Box receiver();calls++;return select_child?child:base;endfunction
 always_comb observed=receiver().read_value(input_value);
 initial begin
 #1;$display("%0d %0d",observed,calls);
 Child::extra=10;select_child=0;
 #1;$display("%0d %0d",observed,calls);
 input_value=2;#1;$display("%0d %0d",observed,calls);
 end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    for (const auto& process : compiled.design().processes)
        if (process.kind == s::ProcessKind::Comb) {
            ASSERT_EQ(process.triggers.size(), 1U);
            EXPECT_TRUE(compiled.design()
                            .slot(process.triggers[0].range.slot)
                            .name.ends_with("input_value"));
        }
    Capture output;
    k::Context ctx({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(output.text(), "33 1\n33 1\n9 2\n");
    EXPECT_LT(ctx.heap().objectStats().live, 305U);
}
TEST(ClassFront, ImplicitConstructionObservesActualsWithoutImportingConstructorReads) {
    auto compiled = compile(R"(
class Box;
 static int hidden=7;
 int value;
 function new(int n);value=n+hidden;endfunction
endclass
module top;
 Box object,saved;int input_value=1,hits=0;
 always_comb begin object=new(input_value);hits++;end
 initial begin
 #1;saved=object;$display("%0d %0d",object.value,hits);
 Box::hidden=20;#1;
 if(object!=saved)$fatal(1,"constructor body became sensitivity");
 $display("%0d %0d",object.value,hits);
 input_value=2;#1;
 if(object==saved)$fatal(1,"new did not allocate");
 $display("%0d %0d",object.value,hits);
 end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    Capture output;
    k::Context ctx({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(output.text(), "8 1\n8 1\n22 2\n");
}
TEST(ClassFront, ImplicitClassBodiesRetainUnsupportedObjectObserverBoundaries) {
    for (const auto* process : {"always @* observed=object.value;",
                                "function int read_object();return object.value;endfunction wire "
                                "driven=read_object();"}) {
        const auto source =
            std::string(
                "class Box;int value=7;function int read_value(Box n);return n.value;endfunction "
                "endclass module top;Box object=new,other=new;int observed;") +
            process + "endmodule";
        const auto compiled = compile(source);
        EXPECT_FALSE(compiled.success) << process;
        EXPECT_TRUE(compiled.unsupported) << compiled.diagnostics << compiled.verifyErrors;
        EXPECT_TRUE(compiled.verifyErrors.empty()) << compiled.verifyErrors;
    }
}
TEST(ClassFront, AlwaysCombClassReferencesAddNothing) {
    // A reference to a class object, the handle included, and a method call
    // of one add only what the call's arguments read (9.2.2.2.1;
    // SCHEDULER_SPEC.md 6.3; UNSPECIFIED_BEHAVIOR D4).
    for (const auto& [process, reads] :
         {std::pair{"always_comb observed=(object==null);", ""},
          std::pair{"always_comb observed=object.read_value(other);", ""},
          std::pair{"always_comb observed=object.read_value(other)+input_value;", "input_value"},
          std::pair{"always_latch if (object!=null) observed=input_value;", "input_value"}}) {
        const auto source =
            std::string(
                "class Box;int value=7;function int read_value(Box n);return n.value;endfunction "
                "endclass module top;Box object=new,other=new;int input_value,observed;") +
            process + "endmodule";
        const auto compiled = compile(source);
        ASSERT_TRUE(compiled.success) << process << compiled.diagnostics << compiled.verifyErrors;
        const auto& design = compiled.design();
        unsigned found = 0;
        for (const auto& p : design.processes)
            if (p.kind == s::ProcessKind::Comb || p.kind == s::ProcessKind::Latch) {
                ++found;
                std::string names;
                for (const auto& trigger : p.triggers)
                    names += design.slot(trigger.range.slot).name;
                const std::string expected = *reads ? std::string("top.") + reads : "";
                EXPECT_EQ(names, expected) << process;
            }
        EXPECT_EQ(found, 1U) << process;
    }
}
TEST(ClassFront, VMRejectsForgedImplicitClassHandleTriggersBeforeStorage) {
    auto compiled = compile(R"(
class Box;int value=7;endclass
module top;Box object=new;int input_value=1,observed;
always_comb observed=object.value+input_value;
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    auto design = compiled.design();
    unsigned changed = 0;
    for (auto& process : design.processes)
        if (process.kind == s::ProcessKind::Comb) {
            ASSERT_EQ(process.triggers.size(), 1U);
            process.triggers[0].range = {s::SlotId{slot(design, "object")}, 0, 0, 0, 0};
            ++changed;
        }
    ASSERT_EQ(changed, 1U);
    ASSERT_TRUE(s::verify(design).empty());
    k::Context ctx;
    const auto result = kirimasim::test::runVerified(design, ctx);
    EXPECT_EQ(result.reason, k::EndReason::Internal);
    EXPECT_NE(result.error.find("observation"), std::string::npos);
    EXPECT_EQ(ctx.store().size(), 0U);
    EXPECT_EQ(ctx.heap().objectStats().entries, 0U);
    EXPECT_EQ(ctx.activations().stats().live, 0U);
}
TEST(ClassFront, ImplicitNullMethodPreservesArgumentEffectsAndRuntimeError) {
    auto compiled = compile(R"(
class Box;function int read_value(int n);return n;endfunction endclass
module top;Box object;int input_value=1,observed,calls=0;
function int argument_value();calls++;return input_value;endfunction
always_comb observed=object.read_value(argument_value());
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    Capture output;
    k::Context ctx({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
    EXPECT_EQ(result.reason, k::EndReason::Error);
    EXPECT_EQ(*ctx.store().element(k::SlotId{slot(compiled.design(), "calls")}, 0), 1U);
    EXPECT_NE(output.text().find("null class handle access"), std::string::npos);
    EXPECT_NE(output.text().find("design.sv:5: error:"), std::string::npos);
}
TEST(ClassFront, PlainClassPropertyReadHasNoImplicitPropertySensitivity) {
    auto compiled =
        compile("class Box;int data;endclass module top;Box a;int v;initial a=new;always_comb "
                "v=a.data;endmodule");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    for (const auto& process : compiled.design().processes)
        if (process.kind == s::ProcessKind::Comb) {
            EXPECT_TRUE(process.triggers.empty());
        }
    k::Context ctx;
    const auto result = kirimasim::test::runVerified(compiled.design(), ctx);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(*ctx.store().element(k::SlotId{slot(compiled.design(), "v")}, 0), 0U);
    EXPECT_EQ(ctx.heap().objectStats().live, 1U);
}

// 19.5.1: a sized array of bins shares its values out one by one. Neighbours
// in a bin are one range again, so the design does not grow with the values.
TEST(ClassFront, SizedBinArraysHoldRangesAndNotSingleValues) {
    for (const std::string event : {"", " @(posedge clk)"}) {
        const auto length = [&](std::string_view values) {
            std::string source = "module top; bit clk; bit [15:0] v; covergroup cg";
            source += event;
            source += "; coverpoint v { bins page[8] = {[";
            source += values;
            source += "]}; ignore_bins odd = {301, 303}; } endgroup "
                      "cg h = new; initial h.sample(); endmodule";
            const auto compiled = compile(source);
            EXPECT_TRUE(compiled.success) << compiled.diagnostics;
            return compiled.success ? kirimasim::sir::toText(compiled.design()).size() : 0;
        };
        const auto few = length("256:319"), many = length("256:61439");
        EXPECT_GT(few, 0U);
        EXPECT_LT(many, few + 1000);
    }
}
}  // namespace
