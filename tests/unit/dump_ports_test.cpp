// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The extended VCD of $dumpports (1800-2023 21.7.3, 21.7.4; WAVEFORM.md 9):
// the states of bits, the date, the files of an embedded model, and the
// table of ports in SIR. tests/cli/run_dump_port_tests.py has the matrix.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/dump_ports.h"
#include "kirimasim/sir/design.h"
#include "kirimasim/sir/verify.h"

namespace {
namespace k = kirimasim::kernel;
namespace s = kirimasim::sir;
using Range = k::StrengthRange;

constexpr Range kZ{};
constexpr Range k0{-6, -6};
constexpr Range k1{6, 6};
constexpr Range kX{-6, 6};

std::string shown(k::PortState state) {
    return {state.state, static_cast<char>('0' + state.zero), static_cast<char>('0' + state.one)};
}

TEST(DumpPorts, StatesOfInputAndOutputPorts) {
    using enum k::PortDirection;
    EXPECT_EQ(shown(k::portState(Input, k0)), "D60");
    EXPECT_EQ(shown(k::portState(Input, {7, 7})), "U07");
    EXPECT_EQ(shown(k::portState(Input, {-5, 3})), "N53");
    EXPECT_EQ(shown(k::portState(Input, kZ)), "Z00");
    EXPECT_EQ(shown(k::portState(Output, {-6, -1})), "L60");
    EXPECT_EQ(shown(k::portState(Output, {3, 6})), "H06");
    EXPECT_EQ(shown(k::portState(Output, {-6, 0})), "X60");
    EXPECT_EQ(shown(k::portState(Output, kZ)), "T00");
}

TEST(DumpPorts, StatesOfInoutPorts) {
    const auto state = [](std::optional<Range> outside, std::optional<Range> inside, Range held,
                          k::NetKind kind = k::NetKind::Wire) {
        return shown(k::portState(outside, inside, held, kind));
    };
    // One side alone, whether the other has drivers or none.
    EXPECT_EQ(state(k0, std::nullopt, k0), "D60");
    EXPECT_EQ(state(k1, kZ, k1), "U06");
    EXPECT_EQ(state(kZ, k0, k0), "L60");
    EXPECT_EQ(state(std::nullopt, kX, kX), "X66");
    // No side with a value.
    EXPECT_EQ(state(kZ, kZ, kZ), "f00");
    EXPECT_EQ(state(kZ, std::nullopt, kZ), "Z00");
    EXPECT_EQ(state(std::nullopt, kZ, kZ), "T00");
    EXPECT_EQ(state(std::nullopt, std::nullopt, kZ), "F00");
    // A strong side against a weak one: 5 is strong and 4 is weak.
    EXPECT_EQ(state(Range{-5, -5}, Range{4, 4}, Range{-5, -5}), "d50");
    EXPECT_EQ(state(Range{5, 5}, Range{4, 4}, Range{5, 5}), "u05");
    EXPECT_EQ(state(Range{-4, -4}, Range{-5, -5}, Range{-5, -5}), "l50");
    EXPECT_EQ(state(Range{-4, -4}, Range{7, 7}, Range{7, 7}), "h07");
    // The same range of strength: every pair of values.
    EXPECT_EQ(state(k0, Range{-7, -7}, Range{-7, -7}), "070");
    EXPECT_EQ(state(Range{1, 1}, Range{4, 4}, Range{4, 4}), "104");
    EXPECT_EQ(state(k0, k1, kX), "A66");
    EXPECT_EQ(state(k0, kX, kX), "a66");
    EXPECT_EQ(state(k1, k0, kX), "B66");
    EXPECT_EQ(state(k1, kX, kX), "b66");
    EXPECT_EQ(state(kX, k0, kX), "C66");
    EXPECT_EQ(state(kX, k1, kX), "c66");
    EXPECT_EQ(state(kX, kX, kX), "?66");
    // The kind of the net decides what the sides give together.
    EXPECT_EQ(state(k0, k1, k0, k::NetKind::Wand), "A66");
    EXPECT_EQ(state(k0, k1, k1, k::NetKind::Wor), "A66");
    // What the sides do not give has no direction.
    EXPECT_EQ(state(std::nullopt, std::nullopt, Range{5, 5}), "105");
    EXPECT_EQ(state(kZ, kZ, Range{-2, -2}), "020");
    EXPECT_EQ(state(k1, std::nullopt, k0), "060");
    EXPECT_EQ(state(k1, k1, kX), "?66");
    EXPECT_EQ(state(k1, std::nullopt, kZ), "F00");
}

TEST(DumpPorts, TheDateHasItsWeekday) {
    EXPECT_EQ(k::portDumpDate("2026-12-25 08:09:10 UTC"), "Fri Dec 25 08:09:10 2026");
    EXPECT_EQ(k::portDumpDate("2024-02-29 23:59:59 UTC"), "Thu Feb 29 23:59:59 2024");
    EXPECT_EQ(k::portDumpDate("2000-03-01 00:00:00 UTC"), "Wed Mar 1 00:00:00 2000");
    EXPECT_EQ(k::portDumpDate("1900-01-01 00:00:00"), "Mon Jan 1 00:00:00 1900");
    for (const auto* other : {"", "today", "2026-13-01 00:00:00 UTC", "2026-1x-01 00:00:00 UTC"})
        EXPECT_EQ(k::portDumpDate(other), other);
}

struct CloseFile {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using File = std::unique_ptr<std::FILE, CloseFile>;

// The files of an embedded model carry its wrapper's name, whose parts are
// scopes around the model's (WAVEFORM.md 8). The three-state value of a
// variable has no strength.
TEST(DumpPorts, AnEmbeddedModelWritesFilesOfItsOwn) {
    const auto directory = std::filesystem::temp_directory_path();
    const auto asked = directory / "kirimasim_dump_ports_test.evcd";
    const auto written = directory / "kirimasim_dump_ports_test.tb.u1.evcd";
    std::filesystem::remove(asked);
    const File out{std::tmpfile()};
    const File err{std::tmpfile()};
    k::Context context{k::OutputDestinations{out.get(), err.get()}};
    const auto slot = context.store().add(k::Domain::Four, 4, 1, k::Init::X);
    const std::uint64_t value[] = {0b0101, 0b0011};
    ASSERT_TRUE(context.scheduler().write({slot}, value));
    k::DumpSetup setup;
    setup.version = "kirimasim test";
    setup.date = "2026-12-25 08:09:10 UTC";
    setup.timescale = "1 ns";
    setup.instance = "tb.u1";
    setup.scopes = {{"top", "tb.u1", k::DumpScopeKind::Module},
                    {"d", "tb.u1.d", k::DumpScopeKind::Module, 0}};
    context.dump().setup(std::move(setup));
    context.portDumps().setup({{1,
                                "p",
                                "[3:0]",
                                k::PortDirection::Input,
                                false,
                                false,
                                k::NetKind::Wire,
                                {{slot, 0, 0, 4}},
                                {}}});
    const std::uint32_t scopes[] = {1};
    ASSERT_EQ(context.portDumps().start(0, asked.string(), "$dumpports(d)", scopes),
              k::PortDumpCall::Done);
    context.portDumps().endSlot(0);
    context.portDumps().finish(7);
    EXPECT_FALSE(std::filesystem::exists(asked));
    std::stringstream text;
    text << std::ifstream(written).rdbuf();
    EXPECT_EQ(text.str(), "$date\n\tFri Dec 25 08:09:10 2026\n$end\n"
                          "$version\n\tkirimasim test\n\t$dumpports(d)\n$end\n"
                          "$timescale\n\t1 ns\n$end\n"
                          "$scope module tb $end\n$scope module u1 $end\n$scope module d $end\n"
                          "$var port [3:0] <0 p $end\n"
                          "$upscope $end\n$upscope $end\n$upscope $end\n$enddefinitions $end\n"
                          "#0\n$dumpports\npDUZN 6006 0606 <0\n$end\n$vcdclose #7 $end\n");
    std::filesystem::remove(written);
}

// What the verifier asks of the table of ports and of the call.
TEST(DumpPorts, TheVerifierChecksThePortsAndTheCall) {
    const auto design = [] {
        s::Design d;
        d.instances = {{"top", "top", s::kNone}};
        d.sources.emplace_back("t.sv");
        d.dumpScopes = {{"top", "top", s::DumpScopeKind::Module, s::kNone},
                        {"top.b", "b", s::DumpScopeKind::Begin, 0}};
        d.constants = {{s::u2(32), {0}, {}},
                       {s::u2(32), {1}, {}},
                       {s::u2(32), {2}, {}},
                       {s::u2(32), {s::kNone}, {}}};
        s::Slot net;
        net.name = "top.n";
        net.type = s::u4(4);
        net.instance = s::InstanceId{0};
        d.slots.push_back(net);
        s::DumpPort port;
        port.name = "p";
        port.at = {{s::SlotId{0}, 0, 1, 2, 2}};
        d.dumpPorts = {port};
        return d;
    };
    const auto errors = [](const s::Design& d) {
        std::string out;
        for (const auto& error : s::verify(d))
            out += error.where + ": " + error.message + '\n';
        return out;
    };
    EXPECT_EQ(errors(design()), "");
    const auto broken = [&](auto change) {
        auto d = design();
        change(d.dumpPorts[0], d);
        return errors(d);
    };
    const std::string scope = "dump port 0: its scope is no module of the dump table\n";
    EXPECT_EQ(broken([](auto& p, auto&) { p.scope = 2; }), scope);
    EXPECT_EQ(broken([](auto& p, auto&) { p.scope = 1; }), scope);
    EXPECT_EQ(broken([](auto& p, auto&) { p.name.clear(); }), "dump port 0: port has no name\n");
    EXPECT_EQ(broken([](auto& p, auto&) { p.direction = s::Direction::Ref; }),
              "dump port 0: port has no direction of the port dump table\n");
    const std::string bits = "dump port 0: its bits are not those of a slot\n";
    EXPECT_EQ(broken([](auto& p, auto&) { p.at.clear(); }), bits);
    EXPECT_EQ(broken([](auto& p, auto&) { p.at[0].slot = s::SlotId{1}; }), bits);
    EXPECT_EQ(broken([](auto& p, auto&) { p.at[0].width = 3; }), bits);
    EXPECT_EQ(broken([](auto& p, auto&) { p.at[0].firstElem = 1; }), bits);
    EXPECT_EQ(broken([](auto& p, auto&) { p.at[0].numElems = 0; }), bits);
    // Drivers belong to the bits of an inout port alone, in their order.
    const auto driven = [&](s::Direction direction, std::vector<s::DumpPortDriver> drivers) {
        return broken([&](auto& p, auto& d) {
                   d.strengthOrigins.resize(1);
                   p.direction = direction;
                   p.drivers = std::move(drivers);
               }).find("dump port 0: a driver is none of an inout port's bits in order") !=
               std::string::npos;
    };
    const s::StrengthOriginId origin{0};
    EXPECT_FALSE(driven(s::Direction::Inout, {{0, origin, true}, {1, origin, false}}));
    EXPECT_TRUE(driven(s::Direction::Input, {{0, origin, true}}));
    EXPECT_TRUE(driven(s::Direction::Inout, {{1, origin, true}, {0, origin, true}}));
    EXPECT_TRUE(driven(s::Direction::Inout, {{2, origin, true}}));
    EXPECT_TRUE(driven(s::Direction::Inout, {{0, s::StrengthOriginId{1}, true}}));
    EXPECT_EQ(broken([](auto& p, auto& d) {
                  d.dumpScopes.push_back({"top.m", "m", s::DumpScopeKind::Module, 0});
                  const auto later = p;
                  p.scope = 2;
                  d.dumpPorts.push_back(later);
              }),
              "dump port 1: ports must come in the order of their scopes\n");

    const auto call = [&](std::vector<s::Operand> operands) {
        auto d = design();
        s::Process p;
        p.name = "top.initial0";
        p.kind = s::ProcessKind::Initial;
        p.blocks.resize(1);
        const s::SourceLoc at{0, 1, 1};
        operands.insert(operands.begin(), s::Operand::str("$dumpports"));
        p.blocks[0].instrs = {{s::Op::Syscall, s::voidType(), s::kNone, std::move(operands), at},
                              {s::Op::Ret, s::voidType(), s::kNone, {}, at}};
        s::Constant name;
        name.type = {s::TypeKind::String, 0};
        name.bytes = "a.evcd";
        d.constants.push_back(name);
        d.processes.push_back(std::move(p));
        return errors(d);
    };
    const auto c = [](std::uint32_t id) { return s::Operand::constant(s::ConstId{id}); };
    const auto t = [](const char* text) { return s::Operand::str(text); };
    EXPECT_EQ(call({t("$dumpports"), c(4), t("scope"), c(0)}), "");
    EXPECT_EQ(call({t("$dumpports"), c(4), t("scope"), c(3)}), "");  // none of the table
    EXPECT_NE(call({t("$dumpports"), c(4)}).find("$dumpports names no scope"), std::string::npos);
    EXPECT_NE(call({t("$dumpports"), c(4), t("var"), c(0)}).find("invalid scope operands"),
              std::string::npos);
    for (const std::uint32_t row : {1U, 2U})  // a named block, and no row
        EXPECT_NE(call({t("$dumpports"), c(4), t("scope"), c(row)}).find("names no module"),
                  std::string::npos);
}
}  // namespace
