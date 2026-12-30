// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// P6 M6 steps 4 and 5 (SIR_SPEC.md, "Load points"; IEEE 1800-2023 32.4.4):
// the load-point rows that the front makes in a design that calls
// $sdf_annotate, one for each bit or for each source of a bit, the
// verifier's checks of them, and the kernel's load points: a path row
// each, publishing its net's bit or a source's drivers on it, at once
// until written, and whose delays the load points inside it take until
// they are written themselves.

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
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
#include "kirimasim/sir/verify.h"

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

// A load port with a driver inside joins its net as a collapsed port does;
// with no driver inside, the port is a load point. A force on the net outside
// is supported in both (tests/cli/run_load_point_kind_tests.py checks values).
TEST(LoadPointRows, AForceOnTheNetOfALoadPortIsSupported) {
    for (const bool driven : {true, false}) {
        SCOPED_TRACE(driven);
        std::string text =
            "module kd(input a);\n" + std::string(driven ? "  assign a = 1'bz;\n" : "") +
            "endmodule\nmodule top;\n  wire n;\n  kd v(n);\n"
            "  initial force n = 1'b0;\n  initial $sdf_annotate(\"t.sdf\");\nendmodule\n";
        EXPECT_EQ(lowered(text).loadPoints.size(), driven ? 0U : 1U);
    }
}

// Two sources drive n through output ports, and the top a third driver:
// each bit of a load on n has a row for each source and one for the rest,
// each publishing its own drivers; inside, w.c's rows take w's of the same
// source. A net with one source keeps one row for its whole value.
constexpr std::string_view kSources =
    "`timescale 1ns/1ps\n"
    "module sd(input e, output y);\n  assign y = e ? 1'b1 : 1'bz;\nendmodule\n"
    "module ld(input a);\nendmodule\n"
    "module ln(input a);\n  ld c(a);\nendmodule\n"
    "module top;\n"
    "  reg e1 = 0, e2 = 0, r = 0;\n"
    "  wire n, o;\n"
    "  sd s1(e1, n);\n"
    "  sd s2(e2, n);\n"
    "  assign n = r ? 1'b0 : 1'bz;\n"
    "  sd s3(e1, o);\n"
    "  ln w(n);\n"
    "  ld u(o);\n"
    "  initial $sdf_annotate(\"t.sdf\");\n"
    "endmodule\n";

TEST(LoadPointRows, ABitOfANetWithSeveralSourcesHasARowForEach) {
    const auto d = lowered(kSources);
    // w.a and w.c.a three rows each, u.a one.
    ASSERT_EQ(d.loadPoints.size(), 7U);
    ASSERT_EQ(d.interconnectNets.size(), 2U);
    const auto rowsOf = [&](std::string_view scope) {
        std::vector<std::uint32_t> rows;
        for (std::uint32_t i = 0; i < d.loadPoints.size(); ++i)
            if (d.instances[d.loadPoints[i].instance.index()].scopeName == scope) rows.push_back(i);
        return rows;
    };
    const auto outer = rowsOf("top.w");
    const auto inner = rowsOf("top.w.c");
    const auto alone = rowsOf("top.u");
    ASSERT_EQ(outer.size(), 3U);
    ASSERT_EQ(inner.size(), 3U);
    ASSERT_EQ(alone.size(), 1U);
    const auto& net = d.interconnectNets[d.loadPoints[outer[0]].net];
    EXPECT_EQ(net.sources, 2U);
    std::vector<std::string> sources;
    std::set<s::StrengthOriginId> origins, drivers;
    for (std::size_t i = 0; i < 3; ++i) {
        const auto& row = d.loadPoints[outer[i]];
        EXPECT_EQ(row.load, d.loadPoints[outer[0]].load);
        EXPECT_EQ(row.parent, s::kNoLoadPoint);
        EXPECT_EQ(row.drivers.size(), 1U);
        drivers.insert(row.drivers.begin(), row.drivers.end());
        origins.insert(row.origin);
        sources.push_back(row.source == s::kRestSource
                              ? std::string("rest")
                              : d.instances[net.names[row.source].instance.index()].scopeName);
        // The rows inside take the delays of the same source.
        const auto& in = d.loadPoints[inner[i]];
        EXPECT_EQ(in.parent, outer[i]);
        EXPECT_EQ(in.source, row.source);
        EXPECT_EQ(in.drivers, row.drivers);
    }
    EXPECT_EQ(sources, (std::vector<std::string>{"top.s1", "top.s2", "rest"}));
    EXPECT_EQ(origins.size(), 3U);
    EXPECT_EQ(drivers.size(), 3U);
    const auto& ua = d.loadPoints[alone[0]];
    EXPECT_EQ(d.interconnectNets[ua.net].sources, 1U);
    EXPECT_EQ(ua.source, s::kWholeSource);
    EXPECT_TRUE(ua.drivers.empty());
    const auto text = s::toText(d);
    EXPECT_NE(text.find(" source=rest drivers=!d"), std::string::npos) << text;
    EXPECT_NE(text.find(" sources=2\n"), std::string::npos) << text;
    EXPECT_TRUE(s::verifyLoadPoints(d).empty());
}

// Rows of one bit are the whole net alone, or its sources apart, each with
// drivers of its own on a node no switch joins.
TEST(LoadPointRows, VerifierRefusesSourceRowsThatDisagree) {
    for (unsigned mode = 0; mode < 12; ++mode) {
        SCOPED_TRACE(mode);
        auto d = lowered(kSources);
        // w.a's rows come first, then u.a's, then w.c.a's (enclosing first).
        ASSERT_EQ(d.loadPoints.size(), 7U);
        ASSERT_EQ(d.loadPoints[4].parent, 0U);
        auto& p = d.loadPoints[1];
        switch (mode) {
            case 0: break;  // as lowered: valid
            case 1: p.source = d.loadPoints[0].source; break;
            case 2:
                p.source = s::kWholeSource;
                p.drivers.clear();
                break;
            case 3: p.drivers = d.loadPoints[0].drivers; break;
            case 4: p.drivers.push_back(d.loadPoints[3].origin); break;
            case 5: d.loadPoints[5].parent = 0; break;
            // Each source apart has drivers, and a bit at least two.
            case 6: p.drivers.clear(); break;
            case 7: {
                auto& u = d.loadPoints[3];
                const auto& names = d.interconnectNets[u.net].names;
                for (std::uint32_t k = 0; k < names.size(); ++k)
                    if (names[k].direction == s::TerminalDirection::Output) u.source = k;
                for (std::uint32_t o = 0; o < d.strengthOrigins.size(); ++o)
                    if (d.strengthOrigins[o].kind == s::StrengthOriginKind::Process &&
                        d.strengthOrigins[o].node != d.strengthOrigins[p.drivers[0].index()].node)
                        u.drivers.push_back(s::StrengthOriginId{o});
                ASSERT_FALSE(u.drivers.empty());
                break;
            }
            // Drivers of its net's bit, and a row for every load origin.
            case 8:
                for (std::uint32_t o = 0; o < d.strengthOrigins.size(); ++o)
                    if (d.strengthOrigins[o].kind == s::StrengthOriginKind::Process &&
                        d.strengthOrigins[o].node != d.strengthOrigins[p.drivers[0].index()].node)
                        p.drivers.push_back(s::StrengthOriginId{o});
                break;
            case 9: d.loadPoints.pop_back(); break;
            // A source is an output or inout port of the net, and a bit's
            // sources are distinct, the rows inside following them.
            case 10: {
                const auto& names = d.interconnectNets[p.net].names;
                for (std::uint32_t k = 0; k < names.size(); ++k)
                    if (names[k].instance == names[p.source].instance &&
                        names[k].direction == s::TerminalDirection::None)
                        p.source = d.loadPoints[5].source = k;
                ASSERT_EQ(names[p.source].direction, s::TerminalDirection::None);
                break;
            }
            case 11: p.source = d.loadPoints[5].source = d.loadPoints[0].source; break;
            default: FAIL();
        }
        const auto errors = s::verifyLoadPoints(d);
        EXPECT_EQ(errors.empty(), mode == 0);
    }
}

// P6 M8 step 2 (the acceptance proposal's section 4): a constant select
// of a net, of the port's width, is a load point bit by bit, as a whole net
// is; sources on a select are names of the bit's net, joined to it by
// identity edges, and their rows publish their own drivers there. A select
// whose index is not constant stays a continuous assignment.
constexpr std::string_view kSelects =
    "`timescale 1ns/1ps\n"
    "module sd(input e, output y);\n  assign y = e ? 1'b1 : 1'bz;\nendmodule\n"
    "module ld(input a);\nendmodule\n"
    "module lv(input [1:0] a);\nendmodule\n"
    "module top;\n"
    "  reg e1 = 0, e2 = 0, r = 0;\n"
    "  reg [1:0] i = 0;\n"
    "  wire [3:0] n;\n"
    "  sd s1(e1, n[1]);\n"
    "  sd s2(e2, n[1]);\n"
    "  assign n[1] = r ? 1'b0 : 1'bz;\n"
    "  ld u(n[1]);\n"
    "  lv p(n[3:2]);\n"
    "  ld k(n[i]);\n"
    "  initial $sdf_annotate(\"t.sdf\");\n"
    "endmodule\n";

TEST(LoadPointRows, SelectsAreLoadPointsAndSourcesOnThemNamesOfTheirBit) {
    auto d = lowered(kSelects);
    std::vector<std::uint32_t> u, p, k;
    for (std::uint32_t i = 0; i < d.loadPoints.size(); ++i) {
        const auto& scope = d.instances[d.loadPoints[i].instance.index()].scopeName;
        (scope == "top.u" ? u : scope == "top.p" ? p : k).push_back(i);
    }
    ASSERT_EQ(u.size(), 3U);
    ASSERT_EQ(p.size(), 2U);
    EXPECT_TRUE(k.empty());
    const auto& net = d.interconnectNets[d.loadPoints[u[0]].net];
    EXPECT_EQ(net.sources, 2U);
    std::vector<std::string> sources;
    for (const auto i : u) {
        const auto& row = d.loadPoints[i];
        EXPECT_EQ(row.drivers.size(), 1U);
        sources.push_back(row.source == s::kRestSource
                              ? std::string("rest")
                              : d.instances[net.names[row.source].instance.index()].scopeName);
    }
    EXPECT_EQ(sources, (std::vector<std::string>{"top.s1", "top.s2", "rest"}));
    for (const auto i : p)
        EXPECT_EQ(d.loadPoints[i].source, s::kWholeSource);
    EXPECT_NE(d.loadPoints[p[0]].net, d.loadPoints[p[1]].net);
    ASSERT_TRUE(s::verifyLoadPoints(d).empty());

    // The sources' bits are joined to n[1] by identity edges: a switch
    // among them, or a node of another kind, leaves the drivers not apart.
    std::uint32_t root = UINT32_MAX;
    for (std::uint32_t n = 0; n < d.strengthNodes.size(); ++n)
        if (d.strengthNodes[n].target.slot == net.bit.slot &&
            d.strengthNodes[n].target.lsb == net.bit.lsb)
            root = n;
    ASSERT_NE(root, UINT32_MAX);
    const auto component = d.strengthNodes[root].component;
    std::vector<std::uint32_t> joined;
    for (std::uint32_t e = 0; e < d.strengthEdges.size(); ++e)
        if (d.strengthNodes[d.strengthEdges[e].first].component == component) {
            EXPECT_EQ(d.strengthEdges[e].kind, s::StrengthEdgeKind::Identity);
            joined.push_back(e);
        }
    ASSERT_FALSE(joined.empty());
    for (unsigned mode = 0; mode < 2; ++mode) {
        SCOPED_TRACE(mode);
        auto changed = d;
        auto& edge = changed.strengthEdges[joined[0]];
        if (mode == 0)
            edge.kind = s::StrengthEdgeKind::Tran;
        else
            changed.strengthNodes[edge.first == root ? edge.second : edge.first].kind =
                s::SlotKind::Wand;
        EXPECT_FALSE(s::verifyLoadPoints(changed).empty());
    }
    // A component holds every bit of a vector: a driver of another bit, in
    // n[1]'s component but joined to it by no edge, is no driver of its net.
    auto changed = d;
    auto node = changed.strengthNodes[root];
    node.target.lsb = 0;
    changed.strengthNodes.push_back(node);
    auto& row = changed.loadPoints[u[0]];
    auto origin = changed.strengthOrigins[row.drivers[0].index()];
    origin.node = static_cast<std::uint32_t>(changed.strengthNodes.size() - 1);
    changed.strengthOrigins.push_back(origin);
    row.drivers[0] =
        s::StrengthOriginId{static_cast<std::uint32_t>(changed.strengthOrigins.size() - 1)};
    EXPECT_EQ(changed.strengthNodes[origin.node].component, component);
    EXPECT_FALSE(s::verifyLoadPoints(changed).empty());
}

// P6 M8 step 2, found by the acceptance's netlist: a cell whose input is a
// load point on one bit of a vector and whose output drives another bit.
// That driver shares the vector's component, but is no source of the
// load's net, and its row publishes the source's drivers alone.
TEST(LoadPointRows, ADriverOfAnotherBitOfTheVectorIsNoneOfTheNets) {
    auto d = lowered("`timescale 1ns/1ps\n"
                     "module sp(input e, output y);\n  bufif1 g(y, 1'b1, e);\n"
                     "  specify\n    (e => y) = 1;\n  endspecify\nendmodule\n"
                     "module lb(input a, output y);\n  buf (y, a);\nendmodule\n"
                     "module top;\n"
                     "  reg e = 0;\n"
                     "  wire [3:0] n;\n"
                     "  sp s(e, n[2]);\n"
                     "  lb u(.a(n[2]), .y(n[3]));\n"
                     "  initial $sdf_annotate(\"t.sdf\");\n"
                     "endmodule\n");
    std::vector<std::uint32_t> u;
    for (std::uint32_t i = 0; i < d.loadPoints.size(); ++i)
        if (d.instances[d.loadPoints[i].instance.index()].scopeName == "top.u") u.push_back(i);
    ASSERT_EQ(u.size(), 1U);
    const auto& row = d.loadPoints[u[0]];
    EXPECT_EQ(d.interconnectNets[row.net].sources, 1U);
    EXPECT_EQ(row.source, s::kWholeSource);
    EXPECT_TRUE(row.drivers.empty());
    EXPECT_TRUE(s::verifyLoadPoints(d).empty());
}

// A load origin has no owner: the kernel drives it.
TEST(LoadPointRows, ALoadOriginHasNoOwner) {
    auto d = lowered(kSources);
    ASSERT_TRUE(s::verify(d).empty());
    auto& origin = d.strengthOrigins[d.loadPoints[0].origin.index()];
    ASSERT_EQ(origin.kind, s::StrengthOriginKind::Load);
    origin.owner = d.strengthOrigins[d.loadPoints[0].drivers[0].index()].owner;
    EXPECT_FALSE(s::verify(d).empty());
}

TEST(LoadPointRows, VerifierRefusesRowsThatDisagree) {
    for (unsigned mode = 0; mode < 16; ++mode) {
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
            // A load origin of its own on the bit; the whole net, with no
            // drivers apart, or a source port of it.
            case 7: p.drivers.push_back(s::StrengthOriginId{0}); break;
            case 8: p.origin = d.loadPoints[0].origin; break;
            case 14: p.source = 0; break;
            case 15:
                d.strengthOrigins[p.origin.index()].kind = s::StrengthOriginKind::Process;
                break;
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

// Three nets q0..q2, each driven by one origin, a path row for each, and
// a net q3 they publish, driven by origin 3: load point 0 encloses 1,
// which encloses 2.
struct Loads {
    k::Context ctx;
    k::SlotId a;
    std::array<k::SlotId, 4> q{};
    Loads() {
        a = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
        std::array<k::StrengthNodeSpec, 4> nodes{};
        std::array<k::StrengthOriginSpec, 4> origins{};
        const R zero{-6, -6};
        for (std::uint32_t i = 0; i < 4; ++i) {
            q[i] = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Zero);
            EXPECT_EQ(ctx.scheduler().enableStrengths(q[i], {&zero, 1}), E::None);
            nodes[i] = {{q[i], 0, 0, 1}, k::NetKind::Wire, i};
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

constexpr std::array<k::LoadPointSpec, 3> kChain{
    {{0, k::kNoParentLoadPoint, 3}, {1, 0, 3}, {2, 1, 3}}};
constexpr std::array<std::uint32_t, 2> kTwo{0, 3};

TEST(LoadPoints, ConfigureTakesOnlyUnconditionalRowsOfTheirOwnOrigins) {
    for (unsigned mode = 0; mode < 13; ++mode) {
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
            // It publishes a node there is, not its own, and only drivers
            // of that node, apart from the whole.
            case 8: points[0].root = 4; break;
            case 9: points[1].root = 1; break;
            case 10: points[0].drivers = {&kTwo[1], 1}; break;
            case 11:
                points[0].whole = false;
                points[0].drivers = kTwo;
                break;
            case 12:
                points[0].whole = false;
                points[0].drivers = {&kTwo[1], 1};
                break;
            default: FAIL();
        }
        // Not before the paths.
        EXPECT_FALSE(l.ctx.scheduler().configureLoadPoints(points));
        ASSERT_EQ(l.ctx.scheduler().configureModulePaths(paths), E::None);
        const bool valid = mode == 0 || mode == 12;
        EXPECT_EQ(l.ctx.scheduler().configureLoadPoints(points), valid);
        EXPECT_EQ(l.ctx.scheduler().loadPointCount(), valid ? 3U : 0U);
        // Once only.
        EXPECT_FALSE(l.ctx.scheduler().configureLoadPoints(points));
    }
}

TEST(LoadPoints, PublishAtOnceUntilWrittenThenAfterTheirDelays) {
    const R one{6, 6};
    for (const bool written : {false, true}) {
        SCOPED_TRACE(written);
        Loads l;
        auto& sched = l.ctx.scheduler();
        ASSERT_EQ(sched.configureModulePaths(l.paths()), E::None);
        ASSERT_TRUE(sched.configureLoadPoints(kChain));
        ASSERT_EQ(sched.startStrengthDrivers(), E::None);
        EXPECT_FALSE(sched.loadPointDelayed(0));
        if (written) {
            ASSERT_EQ(sched.writeLoadPoint(0, delay(5), {}), E::None);
            EXPECT_TRUE(sched.loadPointDelayed(0));
        }
        EXPECT_EQ(sched.driveStrength(3, one), E::None);
        EXPECT_EQ(sched.run(), k::EndReason::Quiescent);
        // At once, as a net joined to the port: the loads take the value
        // with nothing pending, not after a delay of 0; written, the outer
        // one after 5, the ones inside, not written, at once.
        EXPECT_EQ(sched.time(), written ? 5U : 0U);
        for (unsigned i = 0; i < 3; ++i) {
            EXPECT_EQ(l.read(i), one) << i;
            EXPECT_FALSE(
                l.ctx.strengthDrivers().origin(i).value_or(k::StrengthOriginState{}).hasPending);
        }
        EXPECT_EQ(sched.writeLoadPoint(3, delay(1), {}), E::InvalidTarget);
    }
}

// Each load point lists the ones just inside it, and a write changes the
// one written alone: SDF annotation writes those inside it as well, each
// from its own values (32.4.4, 32.5; sdf_annotate's writeLoads).
TEST(LoadPoints, InsideOnesAreListedAndEachWriteChangesOneAlone) {
    Loads l;
    auto& sched = l.ctx.scheduler();
    ASSERT_EQ(sched.configureModulePaths(l.paths()), E::None);
    ASSERT_TRUE(sched.configureLoadPoints(kChain));
    const auto inside = [&](std::uint32_t point) {
        const auto span = sched.loadPointsInside(point);
        return std::vector<std::uint32_t>(span.begin(), span.end());
    };
    EXPECT_EQ(inside(0), std::vector<std::uint32_t>{1});
    EXPECT_EQ(inside(1), std::vector<std::uint32_t>{2});
    EXPECT_TRUE(inside(2).empty());
    EXPECT_TRUE(inside(3).empty());
    ASSERT_EQ(sched.writeLoadPoint(0, delay(9), {}), E::None);
    EXPECT_EQ(l.delayOf(0), 9U);
    EXPECT_EQ(l.delayOf(1), 0U);
    EXPECT_EQ(l.delayOf(2), 0U);
    EXPECT_TRUE(sched.loadPointDelayed(0));
    EXPECT_FALSE(sched.loadPointDelayed(1));
    EXPECT_FALSE(sched.loadPointDelayed(2));
    ASSERT_EQ(sched.writeLoadPoint(2, delay(4), {}), E::None);
    EXPECT_EQ(l.delayOf(1), 0U);
    EXPECT_EQ(l.delayOf(2), 4U);
    EXPECT_TRUE(sched.loadPointDelayed(2));
    ASSERT_EQ(sched.writeLoadPoint(1, delay(3), {}), E::None);
    EXPECT_EQ(l.delayOf(0), 9U);
    EXPECT_EQ(l.delayOf(1), 3U);
    EXPECT_EQ(l.delayOf(2), 4U);
}

// Two rows on q0 publish the drivers of q3 apart, origins 3 and 4: each
// takes its own delay, so q0 ends with both, where the whole value would
// have reached it at once by one delay.
TEST(LoadPoints, RowsOfSourcesPublishTheirOwnDriversAfterTheirOwnDelays) {
    k::Context ctx;
    const auto load = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
    const auto net = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
    const R z{};
    auto& sched = ctx.scheduler();
    ASSERT_EQ(sched.enableStrengths(load, {&z, 1}), E::None);
    ASSERT_EQ(sched.enableStrengths(net, {&z, 1}), E::None);
    const std::array<k::StrengthNodeSpec, 2> nodes{
        {{{load, 0, 0, 1}, k::NetKind::Wire, 0}, {{net, 0, 0, 1}, k::NetKind::Wire, 1}}};
    const std::array<k::StrengthOriginSpec, 5> origins{{{0, z}, {0, z}, {1, z}, {1, z}, {1, z}}};
    ASSERT_EQ(sched.configureStrengthDrivers(nodes, origins), E::None);
    const std::vector<k::ModulePathSpec> paths{
        {{net, 0, 0, 1}, 0, k::ModulePathEdge::Any, delay(0)},
        {{net, 0, 0, 1}, 1, k::ModulePathEdge::Any, delay(0)}};
    ASSERT_EQ(sched.configureModulePaths(paths), E::None);
    const std::array<std::uint32_t, 1> first{3}, second{4};
    const std::array<k::LoadPointSpec, 2> rows{{{0, k::kNoParentLoadPoint, 1, false, first},
                                                {1, k::kNoParentLoadPoint, 1, false, second}}};
    ASSERT_TRUE(sched.configureLoadPoints(rows));
    ASSERT_EQ(sched.startStrengthDrivers(), E::None);
    ASSERT_EQ(sched.writeLoadPoint(0, delay(2), {}), E::None);
    ASSERT_EQ(sched.writeLoadPoint(1, delay(5), {}), E::None);
    const R one{6, 6}, zero{-6, -6};
    EXPECT_EQ(sched.driveStrength(3, one), E::None);
    EXPECT_EQ(sched.driveStrength(4, zero), E::None);
    // Origin 2, behind no row, adds nothing to either.
    EXPECT_EQ(sched.run(), k::EndReason::Quiescent);
    EXPECT_EQ(sched.time(), 5U);
    const auto state = [&](std::uint32_t o) {
        return ctx.strengthDrivers().origin(o).value_or(k::StrengthOriginState{}).committed;
    };
    EXPECT_EQ(state(0), one);
    EXPECT_EQ(state(1), zero);
    R value;
    ASSERT_EQ(ctx.strengths().read({load, 0, 0, 1}, {&value, 1}), E::None);
    EXPECT_EQ(value, (R{-6, 6}));
    ASSERT_EQ(ctx.strengths().read({net, 0, 0, 1}, {&value, 1}), E::None);
    EXPECT_EQ(value, (R{-6, 6}));
}

// P6 M8 step 2: a driver on a node joined to the net's node by an identity
// edge (a port on a select) is a driver of the same net, and a row may
// publish it. A switch in the component, or a node of another kind, makes
// the drivers not apart, and rows apart are refused; a whole row is not.
TEST(LoadPoints, RowsOfSourcesReachDriversJoinedByIdentityEdgesOnly) {
    // Mode 4: the side node shares the net's component with no edge, as
    // another bit of a vector does: its origin is no driver of the net.
    for (unsigned mode = 0; mode < 5; ++mode) {
        SCOPED_TRACE(mode);
        k::Context ctx;
        const auto load = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
        const auto net = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
        const auto side = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
        const R z{};
        auto& sched = ctx.scheduler();
        for (const auto slot : {load, net, side})
            ASSERT_EQ(sched.enableStrengths(slot, {&z, 1}), E::None);
        const std::array<k::StrengthNodeSpec, 3> nodes{
            {{{load, 0, 0, 1}, k::NetKind::Wire, 0},
             {{net, 0, 0, 1}, k::NetKind::Wire, 1},
             {{side, 0, 0, 1}, mode == 2 ? k::NetKind::Wand : k::NetKind::Wire, 1}}};
        const std::array<k::StrengthOriginSpec, 4> origins{{{0, z}, {0, z}, {1, z}, {2, z}}};
        const k::StrengthEdgeSpec edge{1, 2,
                                       mode == 1 || mode == 3 ? k::StrengthTransfer::Nonresistive
                                                              : k::StrengthTransfer::Identity};
        ASSERT_EQ(sched.configureStrengthDrivers(nodes, origins,
                                                 mode == 4 ? std::span<const k::StrengthEdgeSpec>{}
                                                           : std::span{&edge, 1}),
                  E::None);
        const std::vector<k::ModulePathSpec> paths{
            {{net, 0, 0, 1}, 0, k::ModulePathEdge::Any, delay(0)},
            {{net, 0, 0, 1}, 1, k::ModulePathEdge::Any, delay(0)}};
        ASSERT_EQ(sched.configureModulePaths(paths), E::None);
        const std::array<std::uint32_t, 1> first{2}, second{3};
        const std::array<k::LoadPointSpec, 2> apart{{{0, k::kNoParentLoadPoint, 1, false, first},
                                                     {1, k::kNoParentLoadPoint, 1, false, second}}};
        const std::array<k::LoadPointSpec, 1> whole{{{0, k::kNoParentLoadPoint, 1}}};
        if (mode == 3) {
            EXPECT_TRUE(sched.configureLoadPoints(whole));
            continue;
        }
        EXPECT_EQ(sched.configureLoadPoints(apart), mode == 0);
        if (mode != 0) continue;
        ASSERT_EQ(sched.startStrengthDrivers(), E::None);
        ASSERT_EQ(sched.writeLoadPoint(0, delay(2), {}), E::None);
        ASSERT_EQ(sched.writeLoadPoint(1, delay(5), {}), E::None);
        const R one{6, 6}, zero{-6, -6};
        EXPECT_EQ(sched.driveStrength(2, one), E::None);
        EXPECT_EQ(sched.driveStrength(3, zero), E::None);
        EXPECT_EQ(sched.run(), k::EndReason::Quiescent);
        EXPECT_EQ(sched.time(), 5U);
        const auto state = [&](std::uint32_t o) {
            return ctx.strengthDrivers().origin(o).value_or(k::StrengthOriginState{}).committed;
        };
        EXPECT_EQ(state(0), one);
        EXPECT_EQ(state(1), zero);
        R value;
        ASSERT_EQ(ctx.strengths().read({load, 0, 0, 1}, {&value, 1}), E::None);
        EXPECT_EQ(value, (R{-6, 6}));
    }
}

// A deposit on the net reaches every row as it is, at once until written.
TEST(LoadPoints, ADepositOnTheNetReachesEveryRow) {
    k::Context ctx;
    const auto load = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
    const auto net = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
    const R z{};
    auto& sched = ctx.scheduler();
    ASSERT_EQ(sched.enableStrengths(load, {&z, 1}), E::None);
    ASSERT_EQ(sched.enableStrengths(net, {&z, 1}), E::None);
    const std::array<k::StrengthNodeSpec, 2> nodes{
        {{{load, 0, 0, 1}, k::NetKind::Wire, 0}, {{net, 0, 0, 1}, k::NetKind::Wire, 1}}};
    const std::array<k::StrengthOriginSpec, 4> origins{{{0, z}, {0, z}, {1, z}, {1, z}}};
    ASSERT_EQ(sched.configureStrengthDrivers(nodes, origins), E::None);
    const std::vector<k::ModulePathSpec> paths{
        {{net, 0, 0, 1}, 0, k::ModulePathEdge::Any, delay(0)},
        {{net, 0, 0, 1}, 1, k::ModulePathEdge::Any, delay(0)}};
    ASSERT_EQ(sched.configureModulePaths(paths), E::None);
    const std::array<std::uint32_t, 1> first{2}, second{3};
    const std::array<k::LoadPointSpec, 2> rows{{{0, k::kNoParentLoadPoint, 1, false, first},
                                                {1, k::kNoParentLoadPoint, 1, false, second}}};
    ASSERT_TRUE(sched.configureLoadPoints(rows));
    ASSERT_EQ(sched.startStrengthDrivers(), E::None);
    const std::array<k::W4, 1> one{{{1U, 0U}}};
    ASSERT_EQ(sched.writeNet({net, 0, 0, 1}, one, k::NetWriteKind::Deposit).error, E::None);
    const R strong{6, 6};
    for (const std::uint32_t o : {0U, 1U}) {
        const auto state = ctx.strengthDrivers().origin(o).value_or(k::StrengthOriginState{});
        EXPECT_EQ(state.committed, strong) << o;
        EXPECT_FALSE(state.hasPending) << o;
    }
}

// A force on the net reaches every row as it is, through each one's delay.
TEST(LoadPoints, AForceOnTheNetReachesEveryRow) {
    k::Context ctx;
    const auto load = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
    const auto net = ctx.store().add(k::Domain::Four, 1, 1, k::Init::Z);
    const R z{};
    auto& sched = ctx.scheduler();
    ASSERT_EQ(sched.enableStrengths(load, {&z, 1}), E::None);
    ASSERT_EQ(sched.enableStrengths(net, {&z, 1}), E::None);
    const std::array<k::StrengthNodeSpec, 2> nodes{
        {{{load, 0, 0, 1}, k::NetKind::Wire, 0}, {{net, 0, 0, 1}, k::NetKind::Wire, 1}}};
    const std::array<k::StrengthOriginSpec, 4> origins{{{0, z}, {0, z}, {1, z}, {1, z}}};
    ASSERT_EQ(sched.configureStrengthDrivers(nodes, origins), E::None);
    const std::vector<k::ModulePathSpec> paths{
        {{net, 0, 0, 1}, 0, k::ModulePathEdge::Any, delay(0)},
        {{net, 0, 0, 1}, 1, k::ModulePathEdge::Any, delay(0)}};
    ASSERT_EQ(sched.configureModulePaths(paths), E::None);
    const std::array<std::uint32_t, 1> first{2}, second{3};
    const std::array<k::LoadPointSpec, 2> rows{{{0, k::kNoParentLoadPoint, 1, false, first},
                                                {1, k::kNoParentLoadPoint, 1, false, second}}};
    ASSERT_TRUE(sched.configureLoadPoints(rows));
    ASSERT_EQ(sched.startStrengthDrivers(), E::None);
    ASSERT_EQ(sched.writeLoadPoint(1, delay(4), {}), E::None);
    const k::StrengthForceUpdate force{1, std::optional<k::W4>{{1U, 0U}}};
    ASSERT_EQ(sched.setStrengthForces({&force, 1}).error, E::None);
    EXPECT_EQ(sched.run(), k::EndReason::Quiescent);
    EXPECT_EQ(sched.time(), 4U);
    const R one{6, 6};
    for (const std::uint32_t o : {0U, 1U})
        EXPECT_EQ(ctx.strengthDrivers().origin(o).value_or(k::StrengthOriginState{}).committed, one)
            << o;

    // A force on the first load point reaches both the next point
    // and the one inside it, without changing the net outside them.
    Loads l;
    auto& nested = l.ctx.scheduler();
    ASSERT_EQ(nested.configureModulePaths(l.paths()), E::None);
    ASSERT_TRUE(nested.configureLoadPoints(kChain));
    ASSERT_EQ(nested.startStrengthDrivers(), E::None);
    ASSERT_EQ(nested.writeLoadPoint(2, delay(5), {}), E::None);
    const k::StrengthForceUpdate held{0, std::optional<k::W4>{{1U, 0U}}};
    ASSERT_EQ(nested.setStrengthForces({&held, 1}).error, E::None);
    // The innermost delay starts with the force, before the next evaluation.
    ASSERT_TRUE(l.ctx.strengthDrivers().origin(2).value_or(k::StrengthOriginState{}).hasPending);
    EXPECT_EQ(nested.run(), k::EndReason::Quiescent);
    EXPECT_EQ(nested.time(), 5U);
    for (unsigned i = 0; i < 3; ++i)
        EXPECT_EQ(l.read(i), one) << i;
    const R zero{-6, -6};
    EXPECT_EQ(l.read(3), zero);
}

}  // namespace
