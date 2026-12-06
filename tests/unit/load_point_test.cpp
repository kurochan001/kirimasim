// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// P6 M6 step 4 (SIR_SPEC.md, "Load points"; IEEE 1800-2023 32.4.4): the
// load-point rows that the front makes in a design that calls
// $sdf_annotate, the verifier's checks of them, and the kernel's load
// points: a path row each, that publishes at once until written, and whose
// delays the load points inside it take until they are written themselves.

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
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
using R = k::StrengthRange;
using E = k::StrengthError;

struct Source {
    std::filesystem::path directory;
    explicit Source(std::string_view text) {
        auto pattern =
            (std::filesystem::temp_directory_path() / "kirimasim-load-point-XXXXXX").string();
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

// u's a is a load point, and w's a with c's a inside it; v's a has a driver
// inside, so it joins n; the output y and the variable connection of x are
// no load points; the vector port of b gives one row for each bit, by its
// declared index.
constexpr std::string_view kLoads =
    "`timescale 1ns/1ps\n"
    "module ld(input a);\nendmodule\n"
    "module ln(input a);\n  ld c(a);\nendmodule\n"
    "module lv(input [0:2] a, output y);\n  assign y = a[0];\nendmodule\n"
    "module kd(input a);\n  assign a = 1'bz;\nendmodule\n"
    "module top;\n"
    "  reg r = 0;\n"
    "  wire n = r;\n"
    "  wire [2:0] m = {3{r}};\n"
    "  wire y;\n"
    "  ld u(n);\n"
    "  ln w(n);\n"
    "  kd v(n);\n"
    "  ld x(r);\n"
    "  lv b(m, y);\n"
    "  initial $sdf_annotate(\"t.sdf\");\n"
    "endmodule\n";

TEST(LoadPointRows, TheFrontGivesEachInputBitBetweenNetsARow) {
    const auto d = lowered(kLoads);
    // u.a, w.a, b.a[2], b.a[1], b.a[0], then w.c.a inside w.a.
    ASSERT_EQ(d.loadPoints.size(), 6U);
    ASSERT_EQ(d.interconnectNets.size(), 4U);
    std::vector<std::string> names;
    names.reserve(d.loadPoints.size());
    for (const auto& point : d.loadPoints)
        names.push_back(d.instances[point.instance.index()].scopeName + "." + point.port + "[" +
                        std::to_string(point.index) + "]");
    EXPECT_EQ(names, (std::vector<std::string>{"top.u.a[0]", "top.w.a[0]", "top.b.a[2]",
                                               "top.b.a[1]", "top.b.a[0]", "top.w.c.a[0]"}));
    EXPECT_EQ(d.loadPoints[5].parent, 1U);
    for (std::size_t i = 0; i < 5; ++i)
        EXPECT_EQ(d.loadPoints[i].parent, s::kNoLoadPoint);
    // u, w and w.c load n; each bit of m is a net of its own.
    EXPECT_EQ(d.loadPoints[0].net, d.loadPoints[1].net);
    EXPECT_EQ(d.loadPoints[5].net, d.loadPoints[1].net);
    EXPECT_NE(d.loadPoints[2].net, d.loadPoints[3].net);
    // The net of n is named in the top, in the instances, and by their
    // ports; v's a joined it as a port collapsed.
    const auto& net = d.interconnectNets[d.loadPoints[0].net];
    const auto named = [&](std::string_view scope, std::string_view name,
                           s::TerminalDirection direction) {
        for (const auto& n : net.names)
            if (d.instances[n.instance.index()].scopeName == scope && n.name == name &&
                n.direction == direction)
                return true;
        return false;
    };
    EXPECT_TRUE(named("top", "n", s::TerminalDirection::None));
    EXPECT_TRUE(named("top.u", "a", s::TerminalDirection::Input));
    EXPECT_TRUE(named("top.w.c", "a", s::TerminalDirection::Input));
    EXPECT_TRUE(named("top.v", "a", s::TerminalDirection::Input));
    EXPECT_FALSE(named("top.x", "a", s::TerminalDirection::Input));
    const auto text = s::toText(d);
    EXPECT_NE(text.find("load-point !l5 inst="), std::string::npos) << text;
    EXPECT_NE(text.find(" parent=!l1 "), std::string::npos) << text;
    EXPECT_NE(text.find("interconnect-net !c0 "), std::string::npos) << text;
}

TEST(LoadPointRows, ADesignWithoutTheCallHasNone) {
    std::string text(kLoads);
    const std::string_view call = "  initial $sdf_annotate(\"t.sdf\");\n";
    text.erase(text.find(call), call.size());
    const auto d = lowered(text);
    EXPECT_TRUE(d.loadPoints.empty());
    EXPECT_TRUE(d.interconnectNets.empty());
}

// The slot that a name reaches: its own, or the one it is an alias of.
std::uint32_t slotOf(const s::Design& d, std::string_view path) {
    for (std::size_t i = 0; i < d.slots.size(); ++i)
        if (d.slots[i].name == path) return static_cast<std::uint32_t>(i);
    for (const auto& n : d.names)
        if (n.path == path) return n.slot.index();
    return UINT32_MAX;
}

// A uwire outside is no load point: the port stays collapsed into it, one
// net, as in a design without the call; a wire outside keeps the port apart.
TEST(LoadPointRows, AUwireOutsideKeepsThePortCollapsed) {
    for (const bool uwire : {true, false}) {
        SCOPED_TRACE(uwire);
        const auto d = lowered("module ld(input a);\nendmodule\nmodule top;\n  reg r = 0;\n  " +
                               std::string(uwire ? "uwire" : "wire") +
                               " nu;\n  assign nu = r;\n  ld y(nu);\n"
                               "  initial $sdf_annotate(\"t.sdf\");\nendmodule\n");
        const auto outside = slotOf(d, "top.nu");
        ASSERT_NE(outside, UINT32_MAX);
        EXPECT_EQ(slotOf(d, "top.y.a") == outside, uwire);
        EXPECT_EQ(d.loadPoints.size(), uwire ? 0U : 1U);
    }
}

// A load port with a driver inside joins its net as a collapsed port does,
// and a force on that net is not supported, as on one (lowerHeldTargets);
// with no driver inside, the port is a load point and the force is.
TEST(LoadPointRows, AForceOnAJoinedLoadPortsNetIsNotSupported) {
    for (const bool driven : {true, false}) {
        SCOPED_TRACE(driven);
        std::string text =
            "module kd(input a);\n" + std::string(driven ? "  assign a = 1'bz;\n" : "") +
            "endmodule\nmodule top;\n  wire n;\n  kd v(n);\n"
            "  initial force n = 1'b0;\n  initial $sdf_annotate(\"t.sdf\");\nendmodule\n";
        Source source(text);
        const std::vector<std::string> args{(source.directory / "design.sv").string()};
        const auto result = f::compile(args, {});
        EXPECT_EQ(result.success, !driven) << result.diagnostics;
        EXPECT_EQ(result.diagnostics.find("unsupported: assign or force of a net connected "
                                          "through a port") != std::string::npos,
                  driven)
            << result.diagnostics;
    }
}

TEST(LoadPointRows, VerifierRefusesRowsThatDisagree) {
    for (unsigned mode = 0; mode < 14; ++mode) {
        SCOPED_TRACE(mode);
        auto d = lowered(kLoads);
        ASSERT_EQ(d.loadPoints.size(), 6U);
        auto& p = d.loadPoints[5];
        switch (mode) {
            case 0: break;  // as lowered: valid
            case 1:
                p.instance = s::InstanceId{static_cast<std::uint32_t>(d.instances.size())};
                break;
            // The load is a bit of a wire or tri net of its own.
            case 2: p.load = d.loadPoints[0].load; break;
            case 3: p.load.width = 2; break;
            case 4: p.load = d.interconnectNets[p.net].bit; break;
            // On a net that names the port as an input.
            case 5: p.net = static_cast<std::uint32_t>(d.interconnectNets.size()); break;
            case 6: p.port = "b"; break;
            case 13:
                for (auto& name : d.interconnectNets[p.net].names)
                    if (name.instance == p.instance && name.name == p.port && name.index == p.index)
                        name.direction = s::TerminalDirection::Output;
                break;
            // The relay is a cont process that owns the origin.
            case 7: p.relay = d.loadPoints[0].relay; break;
            case 8: p.origin = d.loadPoints[0].origin; break;
            // The enclosing load point comes first, on the same net.
            case 9: p.parent = 5; break;
            case 10: p.parent = 2; break;
            // Limits of at most 100%, the error not below the reject.
            case 11: p.pulseReject = 101; break;
            case 12: p.pulseError = p.pulseReject - 1; break;
            default: FAIL();
        }
        const auto errors = s::verifyLoadPoints(d);
        EXPECT_EQ(errors.empty(), mode == 0);
    }
}

k::ModulePathDelays delay(std::uint64_t n) {
    k::ModulePathDelays d;
    d.fill(n);
    return d;
}

// Three nets q0..q2, each driven by one origin, and a path row for each:
// load point 0 encloses 1, which encloses 2.
struct Loads {
    k::Context ctx;
    k::SlotId a;
    std::array<k::SlotId, 3> q{};
    Loads() {
        a = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
        std::array<k::StrengthNodeSpec, 3> nodes{};
        std::array<k::StrengthOriginSpec, 3> origins{};
        const R zero{-6, -6};
        for (std::uint32_t i = 0; i < 3; ++i) {
            q[i] = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
            EXPECT_EQ(ctx.scheduler().enableStrengths(q[i], {&zero, 1}), E::None);
            nodes[i] = {{q[i], 0, 0, 1}};
            origins[i] = {i, zero};
        }
        EXPECT_EQ(ctx.scheduler().configureStrengthDrivers(nodes, origins), E::None);
    }
    std::vector<k::ModulePathSpec> paths() const {
        std::vector<k::ModulePathSpec> made;
        made.reserve(3);
        for (std::uint32_t i = 0; i < 3; ++i)
            made.push_back({{a, 0, 0, 1}, i, k::ModulePathEdge::Any, delay(0)});
        return made;
    }
    R read(unsigned i) const {
        R value;
        EXPECT_EQ(ctx.strengths().read({q[i], 0, 0, 1}, {&value, 1}), E::None);
        return value;
    }
    std::uint64_t delayOf(unsigned point) const {
        const auto order = ctx.scheduler().loadPointPath(point);
        EXPECT_TRUE(order.has_value());
        const auto* spec = order ? ctx.scheduler().modulePathAt(*order) : nullptr;
        EXPECT_NE(spec, nullptr);
        return spec != nullptr ? spec->delays[0].value_or(UINT64_MAX) : UINT64_MAX;
    }
};

constexpr std::array<k::LoadPointSpec, 3> kChain{{{0, k::kNoParentLoadPoint}, {1, 0}, {2, 1}}};

TEST(LoadPoints, ConfigureTakesOnlyUnconditionalRowsOfTheirOwnOrigins) {
    for (unsigned mode = 0; mode < 8; ++mode) {
        SCOPED_TRACE(mode);
        Loads l;
        auto paths = l.paths();
        auto points = std::vector<k::LoadPointSpec>(kChain.begin(), kChain.end());
        switch (mode) {
            case 0: break;  // valid
            case 1: points[2].path = 3; break;
            case 2: points[1].parent = 1; break;
            case 3: points[1].parent = 2; break;
            case 4: paths[1].origin = 0; break;
            case 5: paths[1].edge = k::ModulePathEdge::Pos; break;
            case 6: points[2].path = 1; break;
            // Another row of a load point's origin.
            case 7: paths.push_back({{l.a, 0, 0, 1}, 2, k::ModulePathEdge::Any, delay(0)}); break;
            default: FAIL();
        }
        // Not before the paths.
        EXPECT_FALSE(l.ctx.scheduler().configureLoadPoints(points));
        ASSERT_EQ(l.ctx.scheduler().configureModulePaths(paths), E::None);
        EXPECT_EQ(l.ctx.scheduler().configureLoadPoints(points), mode == 0);
        EXPECT_EQ(l.ctx.scheduler().loadPointCount(), mode == 0 ? 3U : 0U);
        // Once only.
        EXPECT_FALSE(l.ctx.scheduler().configureLoadPoints(points));
    }
}

TEST(LoadPoints, PublishAtOnceUntilWrittenThenAfterTheirDelays) {
    Loads l;
    auto& sched = l.ctx.scheduler();
    ASSERT_EQ(sched.configureModulePaths(l.paths()), E::None);
    ASSERT_TRUE(sched.configureLoadPoints(kChain));
    ASSERT_EQ(sched.startStrengthDrivers(), E::None);
    const R one{6, 6};
    EXPECT_FALSE(sched.loadPointDelayed(0));
    EXPECT_EQ(sched.driveStrength(0, one), E::None);
    // At once: the origin takes the value with nothing pending, as a
    // relay with no load point does, not after a delay of 0.
    ASSERT_TRUE(l.ctx.strengthDrivers().origin(0).has_value());
    const auto passed = l.ctx.strengthDrivers().origin(0).value_or(k::StrengthOriginState{});
    EXPECT_EQ(passed.committed, one);
    EXPECT_FALSE(passed.hasPending);
    ASSERT_EQ(sched.writeLoadPoint(0, delay(5), {}), E::None);
    EXPECT_TRUE(sched.loadPointDelayed(0));
    EXPECT_EQ(sched.driveStrength(1, one), E::None);
    ASSERT_TRUE(l.ctx.strengthDrivers().origin(1).has_value());
    // Inherited: after 5.
    EXPECT_TRUE(l.ctx.strengthDrivers().origin(1).value_or(k::StrengthOriginState{}).hasPending);
    EXPECT_EQ(sched.run(), k::EndReason::Quiescent);
    EXPECT_EQ(sched.time(), 5U);
    EXPECT_EQ(l.read(0), one);
    EXPECT_EQ(l.read(1), one);
    EXPECT_EQ(sched.writeLoadPoint(3, delay(1), {}), E::InvalidTarget);
}

TEST(LoadPoints, InsideOnesTakeTheDelaysUntilWrittenThemselves) {
    Loads l;
    auto& sched = l.ctx.scheduler();
    ASSERT_EQ(sched.configureModulePaths(l.paths()), E::None);
    ASSERT_TRUE(sched.configureLoadPoints(kChain));
    ASSERT_EQ(sched.writeLoadPoint(0, delay(9), {}), E::None);
    EXPECT_EQ(l.delayOf(1), 9U);
    EXPECT_EQ(l.delayOf(2), 9U);
    EXPECT_TRUE(sched.loadPointDelayed(2));
    // Written itself, the middle one keeps its delays when the outer one
    // is written again, and the inner one takes the middle one's.
    ASSERT_EQ(sched.writeLoadPoint(1, delay(2), {}), E::None);
    EXPECT_EQ(l.delayOf(2), 2U);
    ASSERT_EQ(sched.writeLoadPoint(0, delay(7), {}), E::None);
    EXPECT_EQ(l.delayOf(0), 7U);
    EXPECT_EQ(l.delayOf(1), 2U);
    EXPECT_EQ(l.delayOf(2), 2U);
    // The inner one written, the middle one's next delays stop at it.
    ASSERT_EQ(sched.writeLoadPoint(2, delay(4), {}), E::None);
    ASSERT_EQ(sched.writeLoadPoint(1, delay(3), {}), E::None);
    EXPECT_EQ(l.delayOf(2), 4U);
}

}  // namespace
