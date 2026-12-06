// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// P6 M6 step 3 (SIR_SPEC.md, "Gate delays"): the gate-delay rows that the
// front makes in a design that calls $sdf_annotate, the verifier's checks of
// them, and the kernel's table of each gate's delays.

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/front/front.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/module_path.h"
#include "kirimasim/sir/module_path.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/verified.h"

namespace {

namespace f = kirimasim::front;
namespace k = kirimasim::kernel;
namespace s = kirimasim::sir;

struct Source {
    std::filesystem::path directory;
    explicit Source(std::string_view text) {
        auto pattern =
            (std::filesystem::temp_directory_path() / "kirimasim-gate-delay-XXXXXX").string();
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
    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;
};

s::Design lowered(std::string_view text) {
    Source source(text);
    EXPECT_FALSE(source.directory.empty());
    const std::vector<std::string> args{(source.directory / "design.sv").string()};
    auto result = f::compile(args, {});
    EXPECT_TRUE(result.success) << result.diagnostics << result.verifyErrors;
    if (!result.verified) return {};
    return std::move(*result.verified).release();
}

// The gates of cg: b1 drives only an internal net, g1 the port y, t1 and
// m1 the bits of z, the unnamed not w, and u1 the UDP's v; the pull and the
// bidirectional switch take no delay, so they have no row; the tranif has
// a row and drives no port. The top's h passes cg's y up as y2, and z as
// the bits 2 and 1 of zz.
constexpr std::string_view kGates =
    "`timescale 1ns/1ps\n"
    "primitive uand(output o, input a, input b);\n"
    "  table 0 ? : 0; ? 0 : 0; 1 1 : 1; endtable\n"
    "endprimitive\n"
    "module cg(input a, b, en, output y, output [1:0] z, output w, v, inout p, q);\n"
    "  wire n1;\n"
    "  buf b1(n1, a);\n"
    "  and #(1, 2) g1(y, n1, b);\n"
    "  bufif1 #(3, 4, 5) t1(z[1], a, en);\n"
    "  nmos m1(z[0], b, en);\n"
    "  not (w, a);\n"
    "  uand u1(v, a, b);\n"
    "  pullup (p);\n"
    "  tran x1(p, q);\n"
    "  tranif1 #(6) x2(p, q, en);\n"
    "endmodule\n"
    "module ch(input a, b, en, output y2, output [3:0] zz);\n"
    "  cg i(.a(a), .b(b), .en(en), .y(y2), .z(zz[2:1]), .w(), .v(), .p(), .q());\n"
    "endmodule\n"
    "module top;\n"
    "  reg a = 0, b = 0, en = 0;\n"
    "  ch h(a, b, en, , );\n"
    "  initial if (0) $sdf_annotate(\"t.sdf\");\n"
    "endmodule\n";

const s::GateDelay* gateNamed(const s::Design& d, std::string_view name) {
    for (const auto& g : d.gateDelays)
        if (g.name == name) return &g;
    return nullptr;
}

TEST(GateDelayRows, TheFrontGivesEachGateATableAndItsPorts) {
    const auto d = lowered(kGates);
    ASSERT_EQ(d.gateDelays.size(), 7U);
    const auto* b1 = gateNamed(d, "top.h.i.b1");
    const auto* g1 = gateNamed(d, "top.h.i.g1");
    const auto* t1 = gateNamed(d, "top.h.i.t1");
    const auto* m1 = gateNamed(d, "top.h.i.m1");
    const auto* u1 = gateNamed(d, "top.h.i.u1");
    const auto* x2 = gateNamed(d, "top.h.i.x2");
    const auto* unnamed = gateNamed(d, "");
    ASSERT_NE(b1, nullptr);
    ASSERT_NE(g1, nullptr);
    ASSERT_NE(t1, nullptr);
    ASSERT_NE(m1, nullptr);
    ASSERT_NE(u1, nullptr);
    ASSERT_NE(x2, nullptr);
    ASSERT_NE(unnamed, nullptr);
    EXPECT_EQ(b1->primitive, "buf");
    EXPECT_EQ(unnamed->primitive, "not");
    EXPECT_EQ(u1->primitive, "uand");
    EXPECT_EQ(x2->primitive, "tranif1");
    // Written delays: the gate is delayed from the start.
    EXPECT_FALSE(b1->delayed);
    EXPECT_TRUE(g1->delayed);
    EXPECT_TRUE(t1->delayed);
    EXPECT_FALSE(m1->delayed);
    EXPECT_TRUE(x2->delayed);
    // The ports each drives, up through the connections of equal width.
    EXPECT_TRUE(b1->drives.empty());
    EXPECT_TRUE(x2->drives.empty());
    ASSERT_EQ(g1->drives.size(), 2U);
    EXPECT_EQ(g1->drives[0].port, "y");
    EXPECT_EQ(d.instance(g1->drives[0].instance).scopeName, "top.h.i");
    EXPECT_EQ(g1->drives[1].port, "y2");
    EXPECT_EQ(d.instance(g1->drives[1].instance).scopeName, "top.h");
    ASSERT_EQ(t1->drives.size(), 2U);
    EXPECT_EQ(t1->drives[0].port, "z");
    EXPECT_EQ(t1->drives[0].msb, 1);
    EXPECT_EQ(t1->drives[0].lsb, 1);
    EXPECT_EQ(t1->drives[1].port, "zz");  // z[1] is zz[2]
    EXPECT_EQ(d.instance(t1->drives[1].instance).scopeName, "top.h");
    EXPECT_EQ(t1->drives[1].msb, 2);
    EXPECT_EQ(t1->drives[1].lsb, 2);
    ASSERT_EQ(m1->drives.size(), 2U);
    EXPECT_EQ(m1->drives[0].msb, 0);
    EXPECT_EQ(m1->drives[1].msb, 1);
    EXPECT_EQ(m1->drives[1].lsb, 1);
    ASSERT_EQ(unnamed->drives.size(), 1U);
    EXPECT_EQ(unnamed->drives[0].port, "w");
    // Each table is a variable of the gate's instance, of three delays.
    for (const auto& g : d.gateDelays) {
        SCOPED_TRACE(g.name);
        const auto& table = d.slot(g.table);
        EXPECT_EQ(table.type, s::u2(3 * s::kGateDelayBits));
        EXPECT_EQ(table.instance, g.instance);
        EXPECT_EQ(d.instance(g.instance).scopeName, "top.h.i");
    }
    EXPECT_TRUE(s::verifyGateDelays(d).empty());
    const auto text = s::toText(d);
    EXPECT_NE(text.find("gate-delay !g"), std::string::npos) << text;
    EXPECT_NE(text.find("\"top.h.i.g1\" \"and\""), std::string::npos) << text;
    EXPECT_NE(text.find(" delayed drives=("), std::string::npos) << text;
}

TEST(GateDelayRows, ADesignWithoutTheCallHasNone) {
    std::string text(kGates);
    const std::string call = "  initial if (0) $sdf_annotate(\"t.sdf\");\n";
    text.erase(text.find(call), call.size());
    const auto d = lowered(text);
    EXPECT_TRUE(d.gateDelays.empty());
    for (const auto& slot : d.slots)
        EXPECT_EQ(slot.name.find(".$delays"), std::string::npos);
}

TEST(GateDelayRows, VerifierRefusesRowsThatDisagree) {
    for (unsigned mode = 0; mode < 9; ++mode) {
        SCOPED_TRACE(mode);
        auto d = lowered(kGates);
        ASSERT_EQ(d.gateDelays.size(), 7U);
        auto& g = d.gateDelays[1];
        switch (mode) {
            case 0: break;  // as lowered: valid
            case 1: g.primitive.clear(); break;
            case 2:
                g.instance = s::InstanceId{static_cast<std::uint32_t>(d.instances.size())};
                break;
            // The process is the gate's, and has one row.
            case 3: g.process = d.gateDelays[0].process; break;
            // The table is the gate's own, of three delays.
            case 4: g.table = d.gateDelays[0].table; break;
            case 5: d.slots[g.table.index()].type = s::u2(64); break;
            case 6: g.drives.push_back({g.instance, "", 0, 0}); break;
            case 7: g.loc = {}; break;
            // The process has a delayed write to take the table's delays.
            case 8:
                for (auto& block : d.processes[g.process.index()].blocks)
                    for (auto& in : block.instrs)
                        if (in.op == s::Op::DriveDelay || in.op == s::Op::StrengthDriveDelay ||
                            in.op == s::Op::StrengthEdgeDelay)
                            in.op = s::Op::Store;
                break;
            default: FAIL();
        }
        const auto errors = s::verifyGateDelays(d);
        EXPECT_EQ(errors.empty(), mode == 0);
    }
}

// The kernel's table: three delays of 65 bits, 2^64 for none.
struct Gates {
    k::Context ctx;
    k::SlotId table, other;
    Gates() {
        table = ctx.store().add(k::Domain::Two, 3 * k::kGateDelayBits, 1, k::Init::Zero);
        other = ctx.store().add(k::Domain::Two, 3 * k::kGateDelayBits, 1, k::Init::Zero);
    }
};

TEST(GateDelayTable, ConfigureTakesOnlyTablesOfThreeDelays) {
    {
        Gates g;
        const auto wrong =
            g.ctx.store().add(k::Domain::Four, 3 * k::kGateDelayBits, 1, k::Init::Zero);
        const std::array specs{k::GateDelaySpec{wrong, false}};
        EXPECT_FALSE(g.ctx.scheduler().configureGateDelays(specs));
        EXPECT_EQ(g.ctx.scheduler().gateCount(), 0U);
    }
    {
        Gates g;
        const auto narrow = g.ctx.store().add(k::Domain::Two, 64, 1, k::Init::Zero);
        const std::array specs{k::GateDelaySpec{narrow, false}};
        EXPECT_FALSE(g.ctx.scheduler().configureGateDelays(specs));
    }
    {
        Gates g;
        const std::array specs{k::GateDelaySpec{k::SlotId{99}, false}};
        EXPECT_FALSE(g.ctx.scheduler().configureGateDelays(specs));
    }
    {
        Gates g;
        const std::array specs{k::GateDelaySpec{g.table, false}, k::GateDelaySpec{g.other, true}};
        ASSERT_TRUE(g.ctx.scheduler().configureGateDelays(specs));
        EXPECT_EQ(g.ctx.scheduler().gateCount(), 2U);
        EXPECT_FALSE(g.ctx.scheduler().gateDelayed(0));
        EXPECT_TRUE(g.ctx.scheduler().gateDelayed(1));
        EXPECT_FALSE(g.ctx.scheduler().gateDelayed(2));
        // Once only.
        EXPECT_FALSE(g.ctx.scheduler().configureGateDelays(specs));
    }
}

TEST(GateDelayTable, WritesReadBackAndMakeTheGateDelayed) {
    Gates g;
    auto& sched = g.ctx.scheduler();
    const std::array specs{k::GateDelaySpec{g.table, false}, k::GateDelaySpec{g.other, false}};
    ASSERT_TRUE(sched.configureGateDelays(specs));
    const std::array<std::optional<std::uint64_t>, 3> zeros{0, 0, 0};
    EXPECT_EQ(sched.gateDelays(0), std::optional{zeros});
    const std::array<std::optional<std::uint64_t>, 3> written{UINT64_MAX, std::nullopt,
                                                              std::uint64_t{0x8000000000000001}};
    EXPECT_EQ(sched.writeGateDelays(0, written), k::StrengthError::None);
    EXPECT_TRUE(sched.gateDelayed(0));
    EXPECT_FALSE(sched.gateDelayed(1));
    EXPECT_EQ(sched.gateDelays(0), std::optional{written});
    // The other table is untouched, and an annotated 0 still counts.
    EXPECT_EQ(sched.gateDelays(1), std::optional{zeros});
    EXPECT_EQ(sched.writeGateDelays(1, zeros), k::StrengthError::None);
    EXPECT_TRUE(sched.gateDelayed(1));
    EXPECT_EQ(sched.writeGateDelays(2, zeros), k::StrengthError::InvalidTarget);
    EXPECT_FALSE(sched.gateDelays(2).has_value());
    // The words as the front lays them out: rise from bit 0, fall from 65,
    // turn-off from 130, and the top bit of each for none.
    const std::uint64_t* words = g.ctx.store().element(g.table, 0);
    EXPECT_EQ(words[0], UINT64_MAX);
    EXPECT_EQ(words[1], 0U);  // rise's flag at 64, fall's 0 below 128
    EXPECT_EQ(words[2], 6U);  // fall's flag at 129; turn-off's bit 0 at 130
    EXPECT_EQ(words[3], 2U);  // turn-off's bit 63 at 193; its flag at 194 clear
}

}  // namespace
