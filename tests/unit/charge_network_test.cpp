// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// P6 M5 (approved 2026-12-06, UNSPECIFIED_BEHAVIOR.md O16): trireg nodes in
// the kernel against valsem::resolveCharged, their decay, and the SIR rows
// the verifier refuses.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/front/front.h"
#include "kirimasim/kernel/context.h"
#include "kirimasim/sir/verify.h"
#include "kirimasim/valsem/passive.h"

namespace {
namespace k = kirimasim::kernel;
namespace v = kirimasim::valsem;
namespace s = kirimasim::sir;
namespace front = kirimasim::front;
using R = k::StrengthRange;
using E = k::StrengthError;

v::Logic logicOf(k::W4 w) {
    if (w.b == 0) return w.a != 0 ? v::Logic::One : v::Logic::Zero;
    return w.a != 0 ? v::Logic::X : v::Logic::Z;
}

struct Network {
    k::Context ctx;
    k::SlotId slot;
    std::vector<k::StrengthNodeSpec> nodes;
    Network(const std::vector<k::NetKind>& kinds, const std::vector<std::uint8_t>& charges,
            std::optional<std::uint64_t> decay = std::nullopt)
        : slot(ctx.store().add(k::Domain::Four, static_cast<std::uint32_t>(kinds.size()), 1,
                               k::Init::Z)) {
        EXPECT_EQ(ctx.scheduler().enableStrengths(slot, std::vector<R>(kinds.size())), E::None);
        for (std::uint32_t n = 0; n < kinds.size(); ++n)
            nodes.push_back({{slot, 0, n, 1},
                             kinds[n],
                             0,
                             charges[n],
                             kinds[n] == k::NetKind::Trireg ? decay : std::nullopt});
    }
    R read(std::uint32_t n) const {
        R value;
        EXPECT_EQ(ctx.strengths().read(nodes[n].at, {&value, 1}), E::None);
        return value;
    }
};

R toRange(v::Signal s) { return {static_cast<std::int8_t>(s.lo), static_cast<std::int8_t>(s.hi)}; }

// Random networks of wires, a wand, a uwire and triregs of every size,
// joined by switches on, off and uncertain, compared after the start and
// after each later change of one driver, with the stored values carried
// from one resolution to the next on both sides.
TEST(ChargeNetwork, RandomNetworksMatchTheReferenceThroughChanges) {
    std::mt19937 random(20261206);  // NOLINT(bugprone-random-generator-seed)
    const auto pick = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
    const std::vector<R> ranges{{0, 0},   {-6, -6}, {6, 6},  {-6, 6}, {-6, 0},  {0, 6},
                                {-3, -3}, {3, 3},   {-5, 5}, {0, 2},  {-7, -7}, {1, 4}};
    const std::vector<k::NetKind> choices{k::NetKind::Wire, k::NetKind::Trireg, k::NetKind::Trireg,
                                          k::NetKind::Wand, k::NetKind::Uwire};
    unsigned compared = 0;
    for (int round = 0; round < 400; ++round) {
        const auto count = static_cast<std::uint32_t>(1 + pick(5));
        std::vector<k::NetKind> kinds;
        std::vector<std::uint8_t> sizes;
        kinds.reserve(count);
        sizes.reserve(count);
        for (std::uint32_t n = 0; n < count; ++n) {
            kinds.push_back(choices[static_cast<std::size_t>(pick(5))]);
            sizes.push_back(kinds.back() == k::NetKind::Trireg
                                ? static_cast<std::uint8_t>(1U << pick(3))
                                : std::uint8_t{0});
        }
        // A uwire takes at most one driver in the nodes it may join (6.6.2),
        // so a network with one has one driver at most.
        const bool uwire = std::find(kinds.begin(), kinds.end(), k::NetKind::Uwire) != kinds.end();
        std::vector<k::StrengthOriginSpec> roots;
        for (std::uint32_t n = 0; n < count; ++n) {
            const int drivers = pick(3);
            for (int d = 0; d < drivers && (!uwire || roots.empty()); ++d)
                roots.push_back({n, ranges[static_cast<std::size_t>(pick(12))]});
        }
        std::vector<k::StrengthEdgeSpec> edges;
        const int edgeCount = count < 2 ? 0 : pick(static_cast<int>(count) + 1);
        for (int e = 0; e < edgeCount; ++e) {
            const auto first = static_cast<std::uint32_t>(pick(static_cast<int>(count)));
            auto second = static_cast<std::uint32_t>(pick(static_cast<int>(count)));
            if (second == first) second = (first + 1) % count;
            edges.push_back({first, second, static_cast<k::StrengthTransfer>(pick(3)),
                             static_cast<k::StrengthConduction>(pick(3))});
        }
        Network net(kinds, sizes);
        ASSERT_EQ(net.ctx.scheduler().configureStrengthDrivers(net.nodes, roots, edges), E::None);
        ASSERT_EQ(net.ctx.scheduler().startStrengthDrivers(), E::None);
        ASSERT_EQ(net.ctx.scheduler().run(), k::EndReason::Quiescent);

        std::vector<v::NetKind> referenceKinds;
        std::vector<v::Charge> charges;
        referenceKinds.reserve(count);
        charges.reserve(count);
        for (std::uint32_t n = 0; n < count; ++n) {
            referenceKinds.push_back(static_cast<v::NetKind>(kinds[n]));
            charges.push_back({sizes[n], v::Logic::X});
        }
        std::vector<v::PassiveEdge> referenceEdges;
        referenceEdges.reserve(edges.size());
        for (const auto& e : edges)
            referenceEdges.push_back({e.first, e.second,
                                      static_cast<v::StrengthTransfer>(e.transfer),
                                      static_cast<v::Conduction>(e.initial)});
        const std::vector<std::optional<v::Logic>> forced(count);
        for (int change = 0; change <= 6; ++change) {
            if (change > 0) {
                if (roots.empty()) break;
                const auto id = static_cast<std::uint32_t>(pick(static_cast<int>(roots.size())));
                roots[id].initial = ranges[static_cast<std::size_t>(pick(12))];
                ASSERT_EQ(net.ctx.scheduler().driveStrength(id, roots[id].initial), E::None);
                ASSERT_EQ(net.ctx.scheduler().run(), k::EndReason::Quiescent);
            }
            std::vector<v::PassiveRoot> referenceRoots;
            referenceRoots.reserve(roots.size());
            for (const auto& r : roots)
                referenceRoots.push_back({r.node, {r.initial.lo, r.initial.hi}});
            const auto expected =
                v::resolveCharged(referenceKinds, charges, referenceRoots, referenceEdges, forced);
            if (!expected.has_value()) FAIL() << "the reference refused round " << round;
            for (std::uint32_t n = 0; n < count; ++n) {
                EXPECT_EQ(net.read(n), toRange(expected->values[n]))
                    << "round " << round << " change " << change << " node " << n;
                const auto stored = net.ctx.strengthDrivers().stored(n);
                if (kinds[n] == k::NetKind::Trireg) {
                    if (!stored.has_value()) FAIL() << "no charge on node " << n;
                    EXPECT_EQ(logicOf(*stored), expected->stored[n]) << round << " " << n;
                    charges[n].stored = expected->stored[n];
                } else {
                    EXPECT_FALSE(stored.has_value());
                }
                ++compared;
            }
        }
    }
    EXPECT_GT(compared, 3000U);
}

// A process that drives one root at given times.
struct Script {
    k::ProcessId process{0};
    std::vector<std::pair<std::uint64_t, R>> drives;
    std::size_t next = 0;
    unsigned errors = 0;
    static kirima_status run(kirima_context* raw, void* frame) {
        auto& self = *static_cast<Script*>(frame);
        auto& scheduler = k::fromC(raw).scheduler();
        while (self.next < self.drives.size()) {
            const auto [at, range] = self.drives[self.next];
            if (scheduler.time() < at) {
                scheduler.waitDelay(self.process, at - scheduler.time());
                return static_cast<kirima_status>(k::Status::Waiting);
            }
            ++self.next;
            if (scheduler.driveStrength(0, range) != E::None) ++self.errors;
        }
        return static_cast<kirima_status>(k::Status::Done);
    }
};
struct Watch {
    k::Context* ctx = nullptr;
    std::vector<std::pair<std::uint64_t, R>> seen;
    static void record(void* raw, k::SlotBits, std::span<const R>,
                       std::span<const R> after) noexcept {
        auto& self = *static_cast<Watch*>(raw);
        try {
            self.seen.emplace_back(self.ctx->scheduler().time(), after[0]);
        } catch (...) {
            // No allocation exception can cross a native observer callback.
            std::terminate();
        }
    }
};

// 28.16.2.1: the decay starts when the driver turns off, a driver that
// turns on before it ends cancels it, and at its end the held value
// becomes x at the trireg's size.
TEST(ChargeNetwork, DecayStartsAtTurnOffIsCancelledByADriverAndEndsAtX) {
    Network net({k::NetKind::Trireg}, {4}, 10);
    const std::vector<k::StrengthOriginSpec> roots{{0, {6, 6}}};
    ASSERT_EQ(net.ctx.scheduler().configureStrengthDrivers(net.nodes, roots, {}), E::None);
    ASSERT_EQ(net.ctx.scheduler().startStrengthDrivers(), E::None);
    Watch watch{&net.ctx};
    ASSERT_EQ(net.ctx.strengths().subscribe(net.nodes[0].at, &Watch::record, &watch).error,
              E::None);
    Script script;
    // Off at 5, on again at 12 (before 15), off at 20, x at 30; 0 at 40,
    // off at 45, x at 55.
    script.drives = {{5, {0, 0}}, {12, {-6, -6}}, {20, {0, 0}}, {40, {-6, -6}}, {45, {0, 0}}};
    script.process = net.ctx.scheduler().addProcess(&Script::run, &script, k::Group::Active);
    net.ctx.scheduler().start(script.process);
    ASSERT_EQ(net.ctx.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(script.errors, 0U);
    const std::vector<std::pair<std::uint64_t, R>> expected{
        {0, {6, 6}},   {5, {4, 4}},    {12, {-6, -6}}, {20, {-4, -4}},
        {30, {-4, 4}}, {40, {-6, -6}}, {45, {-4, -4}}, {55, {-4, 4}}};
    EXPECT_EQ(watch.seen, expected);
    EXPECT_FALSE(net.ctx.strengthDrivers().decaying(0));
    const auto held = net.ctx.strengthDrivers().stored(0);
    if (!held.has_value()) FAIL() << "no charge on the trireg";
    EXPECT_EQ(logicOf(*held), v::Logic::X);
}

// The kernel refuses a trireg node without a size of 1, 2 or 4, and a
// charge or decay time on any other kind.
TEST(ChargeNetwork, InvalidChargesAreRefusedBeforeStart) {
    for (const auto& [kind, charge, decay] :
         std::vector<std::tuple<k::NetKind, std::uint8_t, std::optional<std::uint64_t>>>{
             {k::NetKind::Trireg, 0, std::nullopt},
             {k::NetKind::Trireg, 3, std::nullopt},
             {k::NetKind::Trireg, 8, 5},
             {k::NetKind::Wire, 2, std::nullopt},
             {k::NetKind::Wire, 0, 5}}) {
        Network net({kind}, {charge}, decay);
        net.nodes[0].decay = decay;
        EXPECT_EQ(net.ctx.scheduler().configureStrengthDrivers(net.nodes, {}, {}), E::InvalidValue);
    }
}

struct Source {
    std::filesystem::path directory;
    std::string file;
    explicit Source(std::string_view text) {
        auto pattern =
            (std::filesystem::temp_directory_path() / "kirimasim-charge-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) return;
        directory = pattern;
        const auto path = directory / "design.sv";
        std::ofstream stream(path);
        stream << text;
        stream.close();
        if (stream) file = path.string();
    }
    ~Source() {
        if (directory.empty()) return;
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }
};

bool mentions(const std::vector<s::VerifyError>& errors, std::string_view text) {
    return std::any_of(errors.begin(), errors.end(),
                       [&](const auto& e) { return e.message.find(text) != std::string::npos; });
}

// SIR_SPEC.md 3.5 (P6 M5): a trireg slot has a charge of 1, 2 or 4 and
// strength nodes of its kind; no other slot has a charge or a decay time.
TEST(ChargeSir, TriregRowsPrintAndMalformedOnesAreRefused) {
    const Source source("module top;\n  trireg (large) #(1, 2, 3) t;\n  wire w;\n"
                        "  bufif1 b (t, w, w);\n  assign w = 1'b1;\nendmodule\n");
    ASSERT_FALSE(source.file.empty());
    const auto result = front::compile(std::vector<std::string>{source.file});
    ASSERT_TRUE(result.success) << result.diagnostics;
    const auto& design = result.design();
    const auto trireg =
        std::find_if(design.slots.begin(), design.slots.end(),
                     [](const auto& slot) { return slot.name == "top.t.$undelayed"; });
    ASSERT_NE(trireg, design.slots.end());
    EXPECT_EQ(trireg->kind, s::SlotKind::Trireg);
    EXPECT_EQ(trireg->charge, 4);
    EXPECT_EQ(trireg->decay, std::optional<std::uint64_t>{3U});
    const auto id = static_cast<std::size_t>(trireg - design.slots.begin());
    const auto wire = static_cast<std::size_t>(
        std::find_if(design.slots.begin(), design.slots.end(),
                     [](const auto& slot) { return slot.name == "top.w"; }) -
        design.slots.begin());
    ASSERT_LT(wire, design.slots.size());
    const auto broken = [&](auto change) {
        auto copy = design;
        change(copy);
        return s::verify(copy);
    };
    constexpr std::string_view rule = "a trireg needs a charge of 1, 2 or 4";
    EXPECT_TRUE(mentions(broken([&](s::Design& d) { d.slots[id].charge = 0; }), rule));
    EXPECT_TRUE(mentions(broken([&](s::Design& d) { d.slots[id].charge = 3; }), rule));
    EXPECT_TRUE(mentions(broken([&](s::Design& d) { d.slots[wire].charge = 2; }), rule));
    EXPECT_TRUE(mentions(broken([&](s::Design& d) { d.slots[wire].decay = 5; }), rule));
    EXPECT_TRUE(mentions(broken([&](s::Design& d) {
                             for (auto& node : d.strengthNodes)
                                 if (node.kind == s::SlotKind::Trireg)
                                     node.kind = s::SlotKind::Wire;
                         }),
                         "a trireg node needs a trireg net bit"));
    EXPECT_TRUE(s::verify(design).empty());
}

// P6 M5 step 3: trireg bits joined by an alias and written by nothing start
// as x at their own sizes (6.7.1), not at strong.
TEST(ChargeSir, AliasJoinedTriregBitsStartAtTheirSizes) {
    const Source source(
        "module top;\n  trireg (large) x;\n  trireg [1:0] y;\n  alias x = y[0];\nendmodule\n");
    ASSERT_FALSE(source.file.empty());
    const auto result = front::compile(std::vector<std::string>{source.file});
    ASSERT_TRUE(result.success) << result.diagnostics;
    const auto& design = result.design();
    std::vector<std::pair<std::string, s::StrengthRange>> starts;
    starts.reserve(design.strengthNodes.size());
    for (const auto& node : design.strengthNodes)
        starts.emplace_back(design.slot(node.target.slot).name + "[" +
                                std::to_string(node.target.lsb) + "]",
                            node.initial);
    const std::vector<std::pair<std::string, s::StrengthRange>> expected{
        {"top.x[0]", {-4, 4}}, {"top.y[0]", {-2, 2}}, {"top.y[1]", {-2, 2}}};
    EXPECT_EQ(starts, expected);
}
}  // namespace
