// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The core of an embedded model (LIB_EXPORT_SPEC.md 4; SCHEDULER_SPEC.md,
// "Approved embedded time slot"), against direct runs of the same design.

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "kirimasim/embed/core.h"
#include "kirimasim/front/front.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/vm/vm.h"

namespace {
namespace e = kirimasim::embed;
namespace f = kirimasim::front;
namespace k = kirimasim::kernel;

struct Source {
    std::filesystem::path directory;
    std::string file;
    explicit Source(std::string_view text) {
        auto pattern = (std::filesystem::temp_directory_path() / "kirimasim-embed-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) return;
        directory = pattern;
        const auto path = directory / "design.sv";
        std::ofstream stream(path);
        stream << text;
        stream.close();
        if (stream) file = path.string();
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
    [[nodiscard]] std::string text() const {
        EXPECT_EQ(std::fflush(file), 0);
        EXPECT_EQ(std::fseek(file, 0, SEEK_SET), 0);
        std::string result;
        std::array<char, 512> buffer{};
        while (const auto count = std::fread(buffer.data(), 1, buffer.size(), file))
            result.append(buffer.data(), count);
        EXPECT_EQ(std::fseek(file, 0, SEEK_END), 0);
        return result;
    }
};

f::CompileResult compile(std::string_view text) {
    Source source(text);
    EXPECT_FALSE(source.file.empty());
    if (source.file.empty()) return {};
    return f::compile(std::vector<std::string>{source.file}, f::CompileOptions{});
}

/// The saved design (SIR text format 1) of `text`, as lib-create keeps it.
std::string saved(std::string_view text) {
    const auto compiled = compile(text);
    EXPECT_TRUE(compiled.success) << compiled.diagnostics << compiled.verifyErrors;
    if (!compiled.verified) return {};
    return kirimasim::sir::print1(*compiled.verified).value_or("");
}

/// A model with its own output, made from `text` with `ports`.
struct Embedded {
    Capture out;
    Capture err;
    std::unique_ptr<e::Instance> model;
    std::vector<e::Port> ports;
    Embedded(std::string_view text, std::vector<e::Port> list) : ports(std::move(list)) {
        std::string error;
        model = e::Instance::create(saved(text), ports, {0, out.file, err.file}, error);
        EXPECT_NE(model, nullptr) << error;
    }
};

/// A four-state value of up to 64 bits in kernel order.
std::array<std::uint64_t, 2> v4(std::uint64_t value) { return {value, 0}; }
constexpr std::array<std::uint64_t, 2> kX1{1, 1};
constexpr std::array<std::uint64_t, 2> kX4{0xF, 0xF};

/// One call; the outputs and the two groups come back.
struct Call {
    e::State state = e::State::Running;
    std::vector<std::uint64_t> outputs;
    std::uint32_t now = 0;
    std::uint32_t afterNba = 0;
};

Call call(e::Instance& model, std::uint64_t t, const std::vector<std::uint64_t>& inputs,
          std::size_t outputWords) {
    Call made;
    made.outputs.assign(outputWords, 0);
    std::array<std::uint32_t, 1> now{};
    std::array<std::uint32_t, 1> after{};
    made.state = model.eval(t, inputs, made.outputs, now, after);
    made.now = now[0];
    made.afterNba = after[0];
    return made;
}

std::vector<std::uint64_t> words(std::initializer_list<std::array<std::uint64_t, 2>> values) {
    std::vector<std::uint64_t> all;
    for (const auto& v : values)
        all.insert(all.end(), v.begin(), v.end());
    return all;
}

constexpr std::string_view kRegister = R"(
module top(input logic clk, input logic [3:0] d, input logic e,
           output logic [3:0] q, output logic [3:0] y, output logic z);
  always_ff @(posedge clk) q <= d;
  assign y = ~d;
  assign z = ^q ^ e;
endmodule
)";

std::vector<e::Port> registerPorts() {
    return {{"top.clk", false}, {"top.d", false}, {"top.e", false},
            {"top.q", true},    {"top.y", true},  {"top.z", true}};
}

TEST(EmbedCore, OutputsGoOutNowOrAfterNbaByWhenTheyLastChanged) {
    Embedded m(kRegister, registerPorts());
    ASSERT_NE(m.model, nullptr);
    EXPECT_EQ(m.model->inputCount(), 3U);
    EXPECT_EQ(m.model->outputCount(), 3U);
    // Time 0: y follows d at once; q and z stay x, so they do not go out.
    auto c = call(*m.model, 0, words({v4(0), v4(0), v4(0)}), 6);
    EXPECT_EQ(c.state, e::State::Running);
    EXPECT_EQ(c.now, 0b010U);
    EXPECT_EQ(c.afterNba, 0U);
    EXPECT_EQ(c.outputs, words({kX4, v4(0xF), kX1}));
    // A rising clock and a new d in one call: y changes before the NBA
    // region, q and z after it.
    c = call(*m.model, 10, words({v4(1), v4(0b0101), v4(0)}), 6);
    EXPECT_EQ(c.now, 0b010U);
    EXPECT_EQ(c.afterNba, 0b101U);
    EXPECT_EQ(c.outputs, words({v4(0b0101), v4(0b1010), v4(0)}));
    // A second call at the same time: z follows e combinationally, but it
    // went out after NBA in this time slot, so it stays in that group.
    c = call(*m.model, 10, words({v4(1), v4(0b0101), v4(1)}), 6);
    EXPECT_EQ(c.now, 0U);
    EXPECT_EQ(c.afterNba, 0b100U);
    EXPECT_EQ(c.outputs, words({v4(0b0101), v4(0b1010), v4(1)}));
    // A new time slot: the same change goes out at once.
    c = call(*m.model, 20, words({v4(0), v4(0b0101), v4(0)}), 6);
    EXPECT_EQ(c.now, 0b100U);
    EXPECT_EQ(c.afterNba, 0U);
    // Nothing changed: nothing goes out.
    c = call(*m.model, 20, words({v4(0), v4(0b0101), v4(0)}), 6);
    EXPECT_EQ(c.now | c.afterNba, 0U);
    EXPECT_EQ(m.model->finish(), e::State::Ended);
    EXPECT_EQ(m.err.text(), "");
}

/// The values at the end of each time of H equal those of a direct run that
/// drives the same inputs at the same times. The first call at a time may
/// move the clock; later calls at that time change only d and e, as a host
/// does when other processes change them in the same time slot (the direct
/// run lets the design run between the changes with #0).
TEST(EmbedCore, TheLastValuesOfEachTimeAreThoseOfADirectRun) {
    struct Step {
        std::uint64_t t;
        unsigned clk, d, e;
    };
    std::vector<Step> steps;
    std::uint32_t seed = 12345;
    const auto next = [&seed] {
        seed = seed * 1103515245U + 12345U;
        return seed >> 16;
    };
    for (std::uint64_t t = 0; t < 400; t += 10) {
        const auto calls = 1 + next() % 3;
        const auto clk = unsigned(next() % 2);
        for (std::uint32_t i = 0; i < calls; ++i)
            steps.push_back({t, clk, unsigned(next() % 16), unsigned(next() % 2)});
    }
    // The direct run: a testbench in place of H and W.
    std::string bench = std::string(kRegister) + R"(
module tb;
  logic clk, e; logic [3:0] d; wire [3:0] q, y; wire z;
  top dut(.*);
  initial begin
)";
    std::uint64_t at = 0;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const auto& s = steps[i];
        if (s.t != at) {
            bench += "    #" + std::to_string(s.t - at) + ";\n";
            at = s.t;
        } else if (i != 0) {
            bench += "    #0;\n";
        }
        bench += "    clk = " + std::to_string(s.clk) + "; d = " + std::to_string(s.d) +
                 "; e = " + std::to_string(s.e) + ";\n";
        bench += "    $strobe(\"%0t %b %b %b\", $time, q, y, z);\n";
    }
    bench += "  end\nendmodule\n";
    const auto direct = compile(bench);
    ASSERT_TRUE(direct.success) << direct.diagnostics;
    if (!direct.verified) FAIL() << "the direct design does not verify";
    Capture expected;
    k::Context context({expected.file, expected.file});
    const auto ran = kirimasim::vm::run(direct.verified.value(), context);
    ASSERT_EQ(ran.reason, k::EndReason::Quiescent) << ran.error;
    // The direct run prints once per strobe, all with the final values of
    // their time slot; the embedded model gives the same values after the
    // last call at each time.
    Embedded m(kRegister, registerPorts());
    ASSERT_NE(m.model, nullptr);
    std::string got;
    const auto bits = [](const std::vector<std::uint64_t>& o, std::size_t at, int width) {
        std::string text;
        for (int b = width - 1; b >= 0; --b) {
            const auto a = (o[at] >> b) & 1U;
            const auto x = (o[at + 1] >> b) & 1U;
            text += x ? (a ? 'x' : 'z') : (a ? '1' : '0');
        }
        return text;
    };
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const auto& s = steps[i];
        const auto c = call(*m.model, s.t, words({v4(s.clk), v4(s.d), v4(s.e)}), 6);
        ASSERT_EQ(c.state, e::State::Running);
        if (i + 1 < steps.size() && steps[i + 1].t == s.t) continue;
        std::size_t count = 0;
        for (const auto& other : steps)
            count += other.t == s.t ? 1 : 0;
        for (std::size_t n = 0; n < count; ++n)
            got += std::to_string(s.t) + " " + bits(c.outputs, 0, 4) + " " + bits(c.outputs, 2, 4) +
                   " " + bits(c.outputs, 4, 1) + "\n";
    }
    EXPECT_EQ(got, expected.text());
}

TEST(EmbedCore, ThePostponedRegionWaitsUntilTheHostsTimePasses) {
    Embedded m(R"(
module top(input logic [3:0] d, output logic [3:0] y);
  assign y = d;
  always @(d) $strobe("strobe %0t %b", $time, d);
  initial $display("initial");
  final $display("final %b", y);
endmodule
)",
               {{"top.d", false}, {"top.y", true}});
    ASSERT_NE(m.model, nullptr);
    EXPECT_EQ(call(*m.model, 0, words({v4(1)}), 2).state, e::State::Running);
    EXPECT_EQ(m.out.text(), "initial\n");
    EXPECT_EQ(call(*m.model, 0, words({v4(2)}), 2).state, e::State::Running);
    EXPECT_EQ(m.out.text(), "initial\n");
    EXPECT_EQ(call(*m.model, 5, words({v4(3)}), 2).state, e::State::Running);
    EXPECT_EQ(m.out.text(), "initial\nstrobe 0 0010\nstrobe 0 0010\n");
    EXPECT_EQ(m.model->finish(), e::State::Ended);
    EXPECT_EQ(m.out.text(), "initial\nstrobe 0 0010\nstrobe 0 0010\nstrobe 5 0011\nfinal 0011\n");
    EXPECT_EQ(m.model->finish(), e::State::Ended);
    EXPECT_EQ(call(*m.model, 6, words({v4(4)}), 2).state, e::State::Ended);
    EXPECT_EQ(m.out.text(), "initial\nstrobe 0 0010\nstrobe 0 0010\nstrobe 5 0011\nfinal 0011\n");
}

TEST(EmbedCore, ATimeSlotIsSampledOnceAcrossItsCalls) {
    Embedded m(R"(
module top(input logic clk, input logic d, output logic q);
  always @(posedge clk) begin q = d; $display("sampled %b now %b", $sampled(d), d); end
endmodule
)",
               {{"top.clk", false}, {"top.d", false}, {"top.q", true}});
    ASSERT_NE(m.model, nullptr);
    call(*m.model, 0, words({v4(0), v4(0)}), 2);
    call(*m.model, 10, words({v4(0), v4(1)}), 2);
    const auto c = call(*m.model, 10, words({v4(1), v4(1)}), 2);
    EXPECT_EQ(c.now, 1U);
    EXPECT_EQ(m.out.text(), "sampled 0 now 1\n");
}

TEST(EmbedCore, AModelThatEndsItselfWaitsForTheHostsEnd) {
    // Rule 10: whatever ends M in a call, its final procedures run when the
    // host's end calls finish, as the top's do in a direct run, once; a host
    // that never ends normally never runs them. As in a direct run, the
    // Postponed region of the time slot in which M ended does not run.
    for (const std::string end : {"$finish;", "$stop;", "$fatal(1, \"boom\");"}) {
        Embedded m(R"(
module top(input logic d, output logic y);
  assign y = d;
  always @(d) if (d) )" +
                       end + R"(
  always @(d) $strobe("strobe %b", d);
  final $display("final");
endmodule
)",
                   {{"top.d", false}, {"top.y", true}});
        ASSERT_NE(m.model, nullptr) << end;
        EXPECT_EQ(call(*m.model, 0, words({v4(0)}), 2).state, e::State::Running) << end;
        EXPECT_NE(call(*m.model, 1, words({v4(1)}), 2).state, e::State::Running) << end;
        EXPECT_EQ(m.out.text(), "strobe 0\n") << end;
        EXPECT_EQ(call(*m.model, 2, words({v4(0)}), 2).state, e::State::Ended) << end;
        EXPECT_EQ(m.out.text(), "strobe 0\n") << end;
        EXPECT_EQ(m.model->finish(), e::State::Ended) << end;
        EXPECT_EQ(m.out.text(), "strobe 0\nfinal\n") << end;
        EXPECT_EQ(m.model->finish(), e::State::Ended) << end;
        EXPECT_EQ(m.out.text(), "strobe 0\nfinal\n") << end;
    }
}

TEST(EmbedCore, EndsOfTheModelComeBackAsItsState) {
    Embedded finishes(R"(
module top(input logic d, output logic y);
  assign y = d;
  always @(d) if (d) $finish;
  final $display("final");
endmodule
)",
                      {{"top.d", false}, {"top.y", true}});
    ASSERT_NE(finishes.model, nullptr);
    EXPECT_EQ(call(*finishes.model, 0, words({v4(0)}), 2).state, e::State::Running);
    const auto c = call(*finishes.model, 3, words({v4(1)}), 2);
    EXPECT_EQ(c.state, e::State::Finish);
    EXPECT_EQ(call(*finishes.model, 4, words({v4(0)}), 2).state, e::State::Ended);
    EXPECT_EQ(finishes.model->finish(), e::State::Ended);
    EXPECT_EQ(finishes.out.text(), "final\n");

    Embedded fails(R"(
module top(input logic d, output logic y);
  assign y = d;
  always @(d) if (d) $fatal(1, "boom");
endmodule
)",
                   {{"top.d", false}, {"top.y", true}});
    ASSERT_NE(fails.model, nullptr);
    EXPECT_EQ(call(*fails.model, 0, words({v4(0)}), 2).state, e::State::Running);
    EXPECT_EQ(call(*fails.model, 1, words({v4(1)}), 2).state, e::State::Fatal);
    EXPECT_NE(fails.err.text().find("boom"), std::string::npos);
    EXPECT_EQ(call(*fails.model, 2, words({v4(0)}), 2).state, e::State::Ended);

    Embedded stops(R"(
module top(input logic d, output logic y);
  assign y = d;
  always @(d) if (d) $stop;
endmodule
)",
                   {{"top.d", false}, {"top.y", true}});
    ASSERT_NE(stops.model, nullptr);
    EXPECT_EQ(call(*stops.model, 0, words({v4(0)}), 2).state, e::State::Running);
    EXPECT_EQ(call(*stops.model, 1, words({v4(1)}), 2).state, e::State::Stop);
    EXPECT_EQ(call(*stops.model, 2, words({v4(0)}), 2).state, e::State::Ended);
}

TEST(EmbedCore, ACallThatDoesNotMatchTheModelEndsIt) {
    Embedded m(kRegister, registerPorts());
    ASSERT_NE(m.model, nullptr);
    EXPECT_EQ(call(*m.model, 5, words({v4(0), v4(0), v4(0)}), 6).state, e::State::Running);
    EXPECT_EQ(call(*m.model, 4, words({v4(0), v4(0), v4(0)}), 6).state, e::State::Fatal);
    EXPECT_NE(m.err.text().find("at time 4"), std::string::npos);
    EXPECT_EQ(call(*m.model, 6, words({v4(0), v4(0), v4(0)}), 6).state, e::State::Ended);
}

TEST(EmbedCore, APortMustBeAnIntegralSlotOfTheDesign) {
    std::string error;
    const std::vector<e::Port> ports{{"top.missing", true}};
    Capture out;
    const e::Options options{0, out.file, out.file};
    EXPECT_EQ(e::Instance::create(saved(kRegister), ports, options, error), nullptr);
    EXPECT_NE(error.find("top.missing"), std::string::npos);
    error.clear();
    EXPECT_EQ(e::Instance::create("not sir", {}, options, error), nullptr);
    EXPECT_FALSE(error.empty());
    error.clear();
    EXPECT_EQ(e::Instance::create(saved(kRegister), {}, {}, error), nullptr);
    EXPECT_NE(error.find("streams"), std::string::npos);
}

/// The whole of a file, or empty when it is not there.
std::string fileText(const std::filesystem::path& path) {
    std::ifstream stream(path);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

/// A design whose top dumps everything into `file`.
std::string dumping(const std::filesystem::path& file, std::string_view more = {}) {
    return R"(
module top(input logic d, output logic y);
  assign y = d;
  initial begin $dumpfile(")" +
           file.string() + R"("); $dumpvars; end
)" + std::string(more) +
           "\nendmodule\n";
}

TEST(EmbedCore, EachInstanceDumpsToAFileOfItsOwn) {
    // WAVEFORM.md 8: the file of each instance carries its wrapper's name,
    // whose components are the scopes around the top; the date is the time
    // the model was made.
    const Source dir("");
    ASSERT_FALSE(dir.directory.empty());
    const auto text = saved(dumping(dir.directory / "d.vcd"));
    const std::vector<e::Port> ports{{"top.d", false}, {"top.y", true}};
    const std::array<std::string, 2> scopes{"tb.u1", "tb.g[0].\\u.1 "};
    std::array<std::unique_ptr<e::Instance>, 2> models;
    Capture out;
    for (std::size_t i = 0; i < models.size(); ++i) {
        std::string error;
        e::Options options{0, out.file, out.file};
        options.scope = scopes[i];
        models[i] = e::Instance::create(text, ports, options, error);
        ASSERT_NE(models[i], nullptr) << error;
    }
    for (std::uint64_t t = 0; t < 3; ++t)
        for (auto& model : models)
            EXPECT_EQ(call(*model, t, words({v4(t % 2)}), 2).state, e::State::Running);
    for (auto& model : models)
        EXPECT_EQ(model->finish(), e::State::Ended);
    EXPECT_FALSE(std::filesystem::exists(dir.directory / "d.vcd"));
    const auto first = fileText(dir.directory / "d.tb.u1.vcd");
    const auto second = fileText(dir.directory / "d.tb.g[0].%5Cu.1%20.vcd");
    EXPECT_NE(first.find("$scope module tb $end\n$scope module u1 $end\n$var wire 1 ! d $end"),
              std::string::npos)
        << first;
    EXPECT_NE(second.find("$scope module tb $end\n$scope module g[0] $end\n"
                          "$scope module \\u.1  $end\n$var wire 1 ! d $end"),
              std::string::npos)
        << second;
    for (const auto& dump : {first, second}) {
        const auto date = dump.substr(0, dump.find("\n$end"));
        EXPECT_EQ(date.size(), std::string("$date\n\t2026-12-07 00:00:00 UTC").size()) << dump;
        EXPECT_TRUE(date.ends_with(" UTC")) << dump;
        EXPECT_NE(dump.find("#1\n1!\n1\"\n#2\n0!\n0\"\n"), std::string::npos) << dump;
        // Every scope around the top is closed before the definitions end.
        const auto count = [&](std::string_view word) {
            std::size_t n = 0;
            for (auto at = dump.find(word); at != std::string::npos; at = dump.find(word, at + 1))
                ++n;
            return n;
        };
        EXPECT_EQ(count("$scope "), count("$upscope "));
    }
}

TEST(EmbedCore, AModelThatEndsItselfHasWrittenItsDump) {
    // WAVEFORM.md 8: a host may end without final procedures after M ends
    // itself, so the dump holds what M wrote before that call.
    const Source dir("");
    ASSERT_FALSE(dir.directory.empty());
    Embedded m(dumping(dir.directory / "d.vcd", "  always @(d) if (d) $stop;"),
               {{"top.d", false}, {"top.y", true}});
    ASSERT_NE(m.model, nullptr);
    EXPECT_EQ(call(*m.model, 0, words({v4(0)}), 2).state, e::State::Running);
    EXPECT_EQ(call(*m.model, 1, words({v4(1)}), 2).state, e::State::Stop);
    const auto written = fileText(dir.directory / "d.vcd");
    EXPECT_NE(written.find("$enddefinitions $end\n#0\n$dumpvars\n0!\n0\"\n$end\n"),
              std::string::npos)
        << written;
    EXPECT_EQ(m.model->finish(), e::State::Ended);
    EXPECT_NE(fileText(dir.directory / "d.vcd").find("#1\n1!\n"), std::string::npos);
}

}  // namespace
