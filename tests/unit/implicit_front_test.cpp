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
#include "kirimasim/sir/verify.h"
#include "kirimasim/vm/vm.h"
#include "verified_run.h"

namespace {
namespace f = kirimasim::front;
namespace s = kirimasim::sir;
namespace k = kirimasim::kernel;
struct Source {
    std::filesystem::path directory;
    explicit Source(std::string_view text) {
        auto pattern =
            (std::filesystem::temp_directory_path() / "kirimasim-implicit-front-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) return;
        directory = pattern;
        std::ofstream stream(directory / "design.sv");
        stream << text;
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
    EXPECT_FALSE(source.directory.empty());
    if (source.directory.empty()) return {};
    return f::compile(std::vector<std::string>{(source.directory / "design.sv").string()});
}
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
        while (const auto size = std::fread(buffer.data(), 1, buffer.size(), file))
            result.append(buffer.data(), size);
        return result;
    }
};

TEST(ImplicitFront, WildcardFunctionBodiesKeepOnlyActualArgumentTriggers) {
    auto compiled = compile(R"(
module top;
int q[$];int input_value=0,observed=-99;
function int inner(input int n);return q.size()+n;endfunction
function int outer(input int n);return inner(n);endfunction
always @* observed=outer(input_value);
initial begin #1;q.push_back(7);#1;$display("%0d",observed);
input_value=1;#1;$display("%0d",observed);q.push_back(9);#1;$display("%0d",observed);
input_value=2;#1;$display("%0d",observed);end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    bool found = false;
    for (const auto& process : compiled.design().processes) {
        if (process.kind != s::ProcessKind::CombAt) continue;
        found = true;
        ASSERT_EQ(process.triggers.size(), 1U);
        const auto& trigger = process.triggers.front();
        ASSERT_NE(trigger.range.slot, s::kNone);
        EXPECT_TRUE(compiled.design().slot(trigger.range.slot).name.ends_with("input_value"));
        EXPECT_EQ(trigger.guard, s::kNone);
        EXPECT_EQ(trigger.watch, s::kNone);
    }
    EXPECT_TRUE(found);
    Capture output;
    ASSERT_NE(output.file, nullptr);
    k::Context context({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(output.text(), "-99\n2\n2\n4\n");
}

TEST(ImplicitFront, TypedContainerBindingsKeepStaticClosureAndOrdinaryInputsSeparate) {
    auto compiled = compile(R"(
module top;
logic[64:0] q[$];int input_value=0,observed;
function int inner();return q.size();endfunction
function int outer();return inner()+inner();endfunction
always_comb observed=outer()+q.size()+input_value;
initial begin #1;q.push_back(1);#1;input_value=2;#1;$display("%0d",observed);end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    ASSERT_TRUE(s::verify(compiled.design()).empty());
    bool found = false;
    for (const auto& process : compiled.design().processes) {
        if (process.kind != s::ProcessKind::Comb) continue;
        found = true;
        ASSERT_EQ(process.implicitContainers.size(), 1U);
        EXPECT_TRUE(
            compiled.design().slot(process.implicitContainers[0].slot).name.ends_with(".q"));
        ASSERT_EQ(process.triggers.size(), 1U);
        EXPECT_TRUE(
            compiled.design().slot(process.triggers[0].range.slot).name.ends_with("input_value"));
    }
    EXPECT_TRUE(found);
    Capture output;
    ASSERT_NE(output.file, nullptr);
    k::Context context({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(output.text(), "5\n");
}

TEST(ImplicitFront, CalledPrivateContainersAndWrittenContainersDoNotBecomeObservers) {
    auto compiled = compile(R"(
module top;
int observed;logic[31:0] q[$];
function int private_read();logic[31:0] local_q[$];local_q.push_back(1);return local_q[0];endfunction
always_comb begin q='{1,2};observed=q.size()+private_read();end
initial begin #1;$display("%0d",observed);end
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    for (const auto& process : compiled.design().processes)
        if (process.kind == s::ProcessKind::Comb) {
            EXPECT_TRUE(process.implicitContainers.empty());
            EXPECT_TRUE(process.triggers.empty());
        }
    Capture output;
    ASSERT_NE(output.file, nullptr);
    k::Context context({output.file, output.file});
    const auto result = kirimasim::test::runVerified(compiled.design(), context);
    ASSERT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(output.text(), "3\n");
}

TEST(ImplicitFront, AFunctionThatReadsTriggeredOfItsArgumentIsDiagnosed) {
    for (const auto source :
         {"module top;event pulse;bit observed;"
          "function bit sample(input event value);return value.triggered;endfunction "
          "always_comb observed=sample(pulse);endmodule",
          "module top;event pulse;bit observed;"
          "function bit sample(input event value);return value.triggered;endfunction "
          "always @* observed=sample(pulse);endmodule"}) {
        auto compiled = compile(source);
        EXPECT_FALSE(compiled.success);
        EXPECT_NE(compiled.diagnostics.find("implicit sensitivity to named-event triggered values"),
                  std::string::npos)
            << compiled.diagnostics;
    }
}

TEST(ImplicitFront, TriggeredStatesAreInTheSensitivity) {
    // A read of the variable alone, and one of its state, which counts for
    // both; @* does not look into the function (9.2.2.2.2).
    auto compiled = compile(R"(
module top;
event a, b[2]; int k; bit x[6]; wire w = (a == b[0]) && a.triggered;
function bit seen(); return a.triggered; endfunction
function bit both(); return a == b[0] || seen(); endfunction
always_comb x[0] = (a == b[0]) && a.triggered;
always_latch x[1] = b[1].triggered;
always @* x[2] = b[1].triggered;
always_comb x[3] = b[k].triggered || seen();
always @* x[4] = seen();
always_comb x[5] = both();
endmodule
)");
    ASSERT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    std::vector<std::string> found;
    for (const auto& process : compiled.design().processes) {
        if (process.kind == s::ProcessKind::StaticInit) continue;
        std::string text;
        for (const auto& t : process.triggers)
            text += compiled.design().slot(t.range.slot).name + "[" +
                    std::to_string(t.range.firstElem) + "+" + std::to_string(t.range.numElems) +
                    (t.triggered ? "]!" : "]");
        found.push_back(text);
    }
    std::ranges::sort(found);
    const std::vector<std::string> expected{"",
                                            "top.a[0+0]top.b[0+1]top.a[0+0]!",
                                            "top.a[0+0]top.b[0+1]top.a[0+0]!",
                                            "top.a[0+0]top.b[0+1]top.a[0+0]!",
                                            "top.b[0+0]!",
                                            "top.b[1+1]!",
                                            "top.k[0+0]top.b[0+0]!top.a[0+0]!"};
    EXPECT_EQ(found, expected);
}

TEST(ImplicitFront, ActualImplicitContainerReadsRemainDiagnosed) {
    for (const auto statement :
         {"always @* observed=q.size();", "always @* observed=read_argument(q);",
          "always_comb observed=read_global();", "always_latch observed=read_global();",
          "assign observed=read_global();"}) {
        const std::string declaration = std::string_view(statement).starts_with("assign")
                                            ? "wire [31:0] observed;"
                                            : "int observed;";
        auto compiled =
            compile("module top;int q[$];" + declaration +
                    "function int read_global();return q.size();endfunction "
                    "function int read_argument(input int a[$]);return a.size();endfunction " +
                    statement + "endmodule");
        if (std::string_view(statement).starts_with("assign")) {
            EXPECT_FALSE(compiled.success) << statement;
            EXPECT_NE(compiled.diagnostics.find("implicit sensitivity to dynamic container values"),
                      std::string::npos)
                << compiled.diagnostics;
        } else {
            // Separately approved migration, 2026-11-06; source forms and
            // the called-container-body continuous boundary are preserved.
            ASSERT_TRUE(compiled.success)
                << statement << compiled.diagnostics << compiled.verifyErrors;
            bool found = false;
            for (const auto& process : compiled.design().processes) {
                if (process.kind != s::ProcessKind::CombAt &&
                    process.kind != s::ProcessKind::Comb && process.kind != s::ProcessKind::Latch)
                    continue;
                found = true;
                ASSERT_EQ(process.implicitContainers.size(), 1U);
                const auto& binding = process.implicitContainers.front();
                const auto& slot = compiled.design().slot(binding.slot);
                EXPECT_TRUE(s::isContainer(slot.type));
                EXPECT_EQ(binding.type, slot.type.detail);
                EXPECT_TRUE(process.triggers.empty());
            }
            EXPECT_TRUE(found);
        }
    }
}

TEST(ImplicitFront, ContinuousAssignmentReportsContainersReadThroughVirtualInterfaces) {
    // 25.9, SCHEDULER_SPEC.md 6.3: the container of any instance may be the
    // one that a function reads through a handle, in its own body or in a
    // function of the interface.
    for (const auto* body : {"return x.q[0];", "return x.first();"}) {
        const auto compiled =
            compile(std::string("interface bus;int q[$];function int first();return q[0];"
                                "endfunction endinterface module top;bus b();"
                                "virtual bus x=b;wire [31:0] observed;function int read();") +
                    body + "endfunction assign observed=read();endmodule");
        EXPECT_FALSE(compiled.success) << body;
        EXPECT_NE(compiled.diagnostics.find("implicit sensitivity to dynamic container values"),
                  std::string::npos)
            << body << compiled.diagnostics;
    }
}

TEST(ImplicitFront, GuardsThatWriteThroughVirtualInterfacesAreReported) {
    // SCHEDULER_SPEC.md 9.5: the kernel evaluates a guard in the middle of a
    // write, so the guard may not write itself, whichever instance it is.
    for (const auto* body : {"x.v=1;return 1;", "return x.set();"})
        for (const auto* wait : {"wait(ask());", "@(posedge go iff ask());", "@(ask());"}) {
            const auto compiled =
                compile(std::string("interface bus;int v;function bit set();v=1;return 1;"
                                    "endfunction endinterface module top;bus b();"
                                    "virtual bus x=b;bit go;function bit ask();") +
                        body + "endfunction initial begin " + wait + "end endmodule");
            EXPECT_FALSE(compiled.success) << body << wait;
            EXPECT_NE(compiled.diagnostics.find("that writes a variable or net"), std::string::npos)
                << body << wait << compiled.diagnostics;
        }
}

TEST(ImplicitFront, WildcardObjectObservationBoundaryIsPreserved) {
    auto compiled = compile(R"(
class Box;int value;endclass
module top;
Box object=new;int input_value=0,observed;
function int sample(input int n);return object.value+n;endfunction
always @* observed=sample(input_value);
endmodule
)");
    EXPECT_FALSE(compiled.success);
    EXPECT_NE(compiled.diagnostics.find("dependency observation"), std::string::npos)
        << compiled.diagnostics;
}
}  // namespace
