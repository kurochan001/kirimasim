// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "kirimasim/sir/module_path.h"
#include "kirimasim/sir/text.h"
#include "kirimasim/sir/text_v1.h"
#include "kirimasim/sir/verified.h"
#include "kirimasim/valsem/module_path.h"
#include "kirimasim/vm/vm.h"
#include "verified_run.h"

namespace {
namespace s = kirimasim::sir;
namespace k = kirimasim::kernel;
namespace v = kirimasim::valsem;
using O = s::Operand;
constexpr s::SourceLoc loc{0, 7, 3};
struct Model {
    s::Design d;
    Model() {
        d.sources = {"module_path.sv"};
        d.instances = {{"top", "top", s::kNone}};
        // P6 M1 (O12): the drivers inside the cell drive the private net
        // top.$cell1, and the relay @1 publishes it as the path's origin !d0.
        d.slots = {{"top.a", s::u4(1), s::SlotKind::Wire},
                   {"top.q", s::u4(1), s::SlotKind::Wire},
                   {"top.$cell1", s::u4(1), s::SlotKind::Wire},
                   {"top.$cell1.$driver0", s::u4(1), s::SlotKind::Wire}};
        d.slots[1].flags = s::kNeedsStrength;
        d.slots[2].flags = s::kNeedsStrength | s::kMultiDriver;
        d.slots[3].driverOf = s::SlotId{2};
        d.strengthNodes = {{{s::SlotId{1}, 0, 1, 0, 1}, s::SlotKind::Wire, 0, {-6, 6}, loc},
                           {{s::SlotId{2}, 0, 1, 0, 1}, s::SlotKind::Wire, 1, {-6, 6}, loc}};
        d.strengthOrigins = {{0, s::ProcessId{1}, {-6, 6}, s::StrengthOriginKind::Process, loc},
                             {1, s::ProcessId{3}, {-6, 6}, s::StrengthOriginKind::Process, loc}};
        d.constants = {{s::u2(3), {6}}, {s::u4(1), {1}, {0}}};
        d.processes.resize(4);
        for (unsigned p = 0; p < d.processes.size(); ++p) {
            auto& process = d.processes[p];
            process.name = "top.p" + std::to_string(p);
            process.kind = s::ProcessKind::Cont;
            process.loc = loc;
            process.blocks.resize(1);
        }
        auto& writer = d.processes[0];
        writer.writes = writer.drives = {{s::SlotId{3}}};
        writer.triggers = {{{s::SlotId{0}}, s::Edge::Any}};
        writer.numTemps = 1;
        writer.blocks[0].instrs = {
            {s::Op::Load, s::u4(1), s::TempId{0}, {O::slot(s::SlotId{0})}, loc},
            {s::Op::Store,
             s::voidType(),
             s::kNone,
             {O::slot(s::SlotId{3}), O::temp(s::TempId{0})},
             loc},
            {s::Op::Ret, s::voidType(), s::kNone, {}, loc}};
        auto& relay = d.processes[1];
        relay.strengthWrites = {s::StrengthOriginId{0}};
        relay.strengthTriggers = {{s::SlotId{2}}};
        relay.numTemps = 1;
        relay.blocks[0].instrs = {
            {s::Op::StrengthLoad,
             s::strengthType(1),
             s::TempId{0},
             {O::slot(s::SlotId{2}, 0, 1)},
             loc},
            {s::Op::StrengthDrive,
             s::voidType(),
             s::kNone,
             {O::strengthOrigin(s::StrengthOriginId{0}), O::temp(s::TempId{0})},
             loc},
            {s::Op::Ret, s::voidType(), s::kNone, {}, loc}};
        auto& publisher = d.processes[3];
        publisher.netResolver = true;
        publisher.strengthWrites = {s::StrengthOriginId{1}};
        publisher.triggers = {{{s::SlotId{3}}, s::Edge::Any}};
        publisher.numTemps = 2;
        publisher.blocks[0].instrs = {
            {s::Op::Load, s::u4(1), s::TempId{0}, {O::slot(s::SlotId{3})}, loc},
            {s::Op::StrengthMake,
             s::strengthType(1),
             s::TempId{1},
             {O::temp(s::TempId{0}), O::constant(s::ConstId{0}), O::constant(s::ConstId{0})},
             loc},
            {s::Op::StrengthDrive,
             s::voidType(),
             s::kNone,
             {O::strengthOrigin(s::StrengthOriginId{1}), O::temp(s::TempId{1})},
             loc},
            {s::Op::Ret, s::voidType(), s::kNone, {}, loc}};
        auto& source = d.processes[2];
        source.writes = source.drives = {{s::SlotId{0}}};
        source.blocks[0].instrs = {{s::Op::Store,
                                    s::voidType(),
                                    s::kNone,
                                    {O::slot(s::SlotId{0}), O::constant(s::ConstId{1})},
                                    loc},
                                   {s::Op::Ret, s::voidType(), s::kNone, {}, loc}};
        s::ModulePath path;
        path.source = {s::SlotId{0}, 0, 1, 0, 1};
        path.destination = {s::SlotId{1}, 0, 1, 0, 1};
        path.functional = {s::SlotId{2}, 0, 1, 0, 1};
        path.origin = s::StrengthOriginId{0};
        path.functionalOwner = s::ProcessId{1};
        path.delays.fill(7);
        path.loc = loc;
        d.modulePaths = {path};
    }
};
// P6 M1 (O13): the same relay publishes the drivers of top.q, resolved on
// the private net top.$cell1, through a net delay instead of a path.
s::Design netDelayModel() {
    Model m;
    m.d.modulePaths.clear();
    m.d.netDelays = {
        {s::SlotId{1}, s::SlotId{2}, s::StrengthOriginId{0}, s::ProcessId{1}, {5, 9, 11}, loc}};
    return std::move(m.d);
}
TEST(NetDelaySir, VerifiedRowPrintsAndDelaysThroughSharedKernel) {
    auto d = netDelayModel();
    for (const auto& error : s::verify(d))
        ADD_FAILURE() << error.where << ": " << error.message;
    ASSERT_TRUE(s::verify(d).empty());
    const auto text = s::toText(d);
    EXPECT_NE(text.find("net-delay !n0 net=%s1 undelayed=%s2 relay=@1 origin=!d0 delays=[5,9,11]"),
              std::string::npos);
    k::Context ctx;
    const auto result = kirimasim::test::runVerified(d, ctx);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    // From x to 1: the rise delay (28.16).
    EXPECT_EQ(ctx.scheduler().time(), 5U);
    EXPECT_EQ(ctx.store().element(k::SlotId{1}, 0)[0] & 1U, 1U);
    EXPECT_EQ(ctx.store().element(k::SlotId{1}, 0)[1] & 1U, 0U);
}
// P6 M5 (O16): a network joins the private net of a net with a delay,
// never the net that its readers see.
TEST(NetDelaySir, AStrengthEdgeOnTheNetItselfIsRejected) {
    auto d = netDelayModel();
    d.strengthEdges.push_back({0, 1, s::StrengthEdgeKind::Identity, s::kNone, false, loc});
    const auto errors = s::verify(d);
    EXPECT_TRUE(std::ranges::any_of(errors, [](const auto& error) {
        return error.message.find("net with a delay joined by a switch") != std::string::npos;
    }));
}
// Each element of an array of nets is a net with the delay (6.7.1).
TEST(NetDelaySir, AnArrayHasAPrivateNetOfItsShape) {
    auto d = netDelayModel();
    d.slots[1].dims = {{0, 0}};
    const auto rejected = [&] {
        return std::ranges::any_of(s::verify(d), [](const auto& error) {
            return error.message.find("net-delay private net does not match") != std::string::npos;
        });
    };
    EXPECT_TRUE(rejected());
    d.slots[2].dims = {{0, 0}};
    EXPECT_FALSE(rejected());
    d.slots[2].dims = {{1, 1}};
    EXPECT_TRUE(rejected());
}
TEST(NetDelaySir, MalformedRowsFailBeforeRuntimeAllocation) {
    for (unsigned mode = 0; mode < 12; ++mode) {
        SCOPED_TRACE(mode);
        auto d = netDelayModel();
        auto& row = d.netDelays[0];
        switch (mode) {
            case 0: row.net = s::SlotId{99}; break;
            case 1: d.slots[1].dims = {{0, 1}}; break;
            case 2: d.slots[1].flags = 0; break;
            case 3: d.netDelays.push_back(row); break;
            case 4: row.undelayed = row.net; break;
            case 5: row.undelayed = s::SlotId{0}; break;
            case 6: row.relay = s::ProcessId{9}; break;
            case 7: row.origin = s::StrengthOriginId{9}; break;
            // The origin of the private net, not of the net.
            case 8: row.origin = s::StrengthOriginId{1}; break;
            case 9: row.relay = s::ProcessId{3}; break;
            // A driver of the net beside the relay.
            case 10:
                d.strengthOrigins.push_back(
                    {0, s::ProcessId{3}, {-6, 6}, s::StrengthOriginKind::Process, loc});
                d.processes[3].strengthWrites.push_back(s::StrengthOriginId{2});
                break;
            // A strength edge on the net itself (P6 M5, O16).
            case 11:
                d.strengthEdges.push_back(
                    {0, 1, s::StrengthEdgeKind::Identity, s::kNone, false, loc});
                break;
            default: FAIL();
        }
        ASSERT_FALSE(s::verify(d).empty());
        const auto outcome = s::verifyDesign(std::move(d));
        EXPECT_FALSE(outcome.verified.has_value());
        EXPECT_FALSE(outcome.errors.empty());
    }
}
TEST(ModulePathSir, NormalizationMatchesIndependentEndpointReferenceIncludingOverflow) {
    constexpr std::array<std::uint64_t, 12> input{17, 5, 13, 7, 19, 11, 3, 23, 2, 29, 31, 37};
    for (unsigned n : {1, 2, 3, 6, 12}) {
        std::vector<std::optional<std::uint64_t>> values(input.begin(), input.begin() + n);
        const auto normalized = s::normalizeModulePathDelays(values);
        ASSERT_TRUE(normalized.has_value());
        EXPECT_EQ(normalized, k::modulePathDelays(std::span(input).first(n)));
    }
    const std::array<std::optional<std::uint64_t>, 6> values{17, std::nullopt, 13, 7, 19, 11};
    const auto normalized = s::normalizeModulePathDelays(values);
    ASSERT_TRUE(normalized.has_value());
    const auto d = normalized.value_or(s::ModulePathDelays{});
    EXPECT_EQ(d[6], 13U);
    EXPECT_EQ(d[8], 19U);
    EXPECT_FALSE(d[9].has_value());  // latest possible endpoint out of X overflows
    EXPECT_EQ(d[11], 7U);
    EXPECT_FALSE(s::normalizeModulePathDelays({}));
}
TEST(ModulePathSir, VerifiedRowsPrintDeterministicallyAndExecuteThroughSharedKernel) {
    Model m;
    for (const auto& error : s::verify(m.d))
        ADD_FAILURE() << error.where << ": " << error.message;
    ASSERT_TRUE(s::verify(m.d).empty());
    const auto text = s::toText(m.d);
    EXPECT_NE(text.find("module-path !p0"), std::string::npos);
    EXPECT_NE(text.find("origin=!d0 edge=any delays=[7,7,7,7,7,7,7,7,7,7,7,7]"), std::string::npos);
    EXPECT_EQ(text, s::toText(m.d));
    k::Context ctx;
    const auto result = kirimasim::test::runVerified(m.d, ctx);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(ctx.scheduler().time(), 7U);
    // The relay's origin on top.q, and the writer's on the private net.
    ASSERT_EQ(ctx.strengthDrivers().originCount(), 2U);
    const auto state = ctx.strengthDrivers().origin(0);
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state.value_or(k::StrengthOriginState{}).committed, (k::StrengthRange{6, 6}));
    EXPECT_EQ(ctx.store().element(k::SlotId{1}, 0)[0] & 1U, 1U);
    EXPECT_EQ(ctx.store().element(k::SlotId{1}, 0)[1] & 1U, 0U);
}
TEST(ModulePathSir, DestinationJoinedByAnEdgeVerifiesAndPublishesThroughTheNetwork) {
    // P6 M8 step 1 (O12): an identity edge, as a port connected to a
    // select makes, joins top.q to top.w. The path's origin is one driver
    // of that network, and its publication at 7 reaches top.w.
    Model m;
    m.d.slots.push_back({"top.w", s::u4(1), s::SlotKind::Wire});
    m.d.slots.back().flags = s::kNeedsStrength;
    m.d.strengthNodes.push_back({{s::SlotId{4}, 0, 1, 0, 1}, s::SlotKind::Wire, 0, {-6, 6}, loc});
    m.d.strengthEdges.push_back({0, 2, s::StrengthEdgeKind::Identity, s::kNone, false, loc});
    for (const auto& error : s::verify(m.d))
        ADD_FAILURE() << error.where << ": " << error.message;
    k::Context ctx;
    const auto result = kirimasim::test::runVerified(m.d, ctx);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(ctx.scheduler().time(), 7U);
    for (const auto slot : {k::SlotId{1}, k::SlotId{4}}) {
        EXPECT_EQ(ctx.store().element(slot, 0)[0] & 1U, 1U);
        EXPECT_EQ(ctx.store().element(slot, 0)[1] & 1U, 0U);
    }
}
TEST(ModulePathSir, MalformedOwnershipAndBindingsFailBeforeAllocatingRuntimeSlots) {
    for (unsigned mode = 0; mode < 23; ++mode) {
        Model m;
        auto& p = m.d.modulePaths[0];
        switch (mode) {
            case 0: p.source.slot = s::SlotId{99}; break;
            case 1: p.source.width = 0; break;
            case 2: p.source.numElems = 0; break;
            case 3: p.source.firstElem = 1; break;
            case 4: p.source.lsb = 1; break;
            case 5: m.d.slots[0].kind = s::SlotKind::Var; break;
            case 6: m.d.slots[0].type = s::u2(1); break;
            case 7: p.destination.slot = s::SlotId{0}; break;
            case 8: p.functional.slot = s::SlotId{1}; break;
            case 9: p.origin = s::StrengthOriginId{9}; break;
            case 10: p.functionalOwner = s::ProcessId{9}; break;
            case 11: p.functionalOwner = s::ProcessId{2}; break;
            case 12: p.instance = s::InstanceId{9}; break;
            // `edge` (Both) is legal on a path (30.4.3); a value outside the
            // enumeration is not.
            case 13: p.edge = static_cast<s::Edge>(4); break;
            case 14: p.loc = {}; break;
            // A path declared twice is two paths (O12); a connection
            // outside the enumeration is malformed.
            case 15: p.connection = static_cast<s::ModulePathConnection>(9); break;
            case 16: m.d.strengthOrigins.push_back(m.d.strengthOrigins[0]); break;
            case 17: m.d.strengthEdges.push_back({0, 0, s::StrengthEdgeKind::Identity}); break;
            case 18: m.d.processes[1].writes = {{s::SlotId{0}}}; break;
            case 19:
                m.d.processes[1].blocks[0].instrs[0].operands[0] = O::slot(s::SlotId{0});
                break;
            case 20: m.d.processes[0].writes.clear(); break;
            case 21:
                m.d.strengthNodes.clear();
                m.d.strengthOrigins.clear();
                break;
            case 22: m.d.processes[1].blocks[0].instrs[1].op = s::Op::StrengthDriveDelay; break;
            default: FAIL() << "unknown malformed row";
        }
        SCOPED_TRACE(mode);
        ASSERT_FALSE(s::verify(m.d).empty());
        // The gate keeps this Design from any run (docs/notes/verified-design.md).
        const auto outcome = s::verifyDesign(std::move(m.d));
        EXPECT_FALSE(outcome.verified.has_value());
        EXPECT_FALSE(outcome.errors.empty());
    }
}
bool hasError(const s::Design& d, const std::string& message) {
    for (const auto& error : s::verify(d))
        if (error.message == message) return true;
    return false;
}
// Each driver of the private net outside the cell is an error of its own, by
// the slot that it writes or by the origin that it owns.
TEST(ModulePathSir, DriversOfThePrivateNetOutsideItsCellFail) {
    const auto count = [](const s::Design& d) {
        return std::ranges::count_if(s::verify(d), [](const auto& error) {
            return error.message == "module-path private net driven from outside its cell";
        });
    };
    Model m;
    m.d.instances.push_back({"other", "other", s::kNone});
    EXPECT_EQ(count(m.d), 0);
    auto owner = m.d;
    owner.processes[3].instance = s::InstanceId{1};
    EXPECT_EQ(count(owner), 1);
    auto writer = m.d;
    writer.processes[2].instance = s::InstanceId{1};
    writer.processes[2].writes.push_back({s::SlotId{2}});
    EXPECT_EQ(count(writer), 1);
    writer.processes[3].instance = s::InstanceId{1};
    EXPECT_EQ(count(writer), 2);
}
TEST(ModulePathSir, DestinationOfAnotherNetKindFailsWithOrWithoutEdges) {
    // P6 M8 step 1 keeps M1's rule (O12): the destination is a wire or tri
    // net, whether or not an edge joins it to another net.
    for (const auto kind : {s::SlotKind::Wand, s::SlotKind::Wor, s::SlotKind::Uwire}) {
        for (const bool joined : {false, true}) {
            Model m;
            m.d.slots[1].kind = kind;
            m.d.strengthNodes[0].kind = kind;
            if (joined) {
                m.d.slots.push_back({"top.w", s::u4(1), s::SlotKind::Wire});
                m.d.slots.back().flags = s::kNeedsStrength;
                m.d.strengthNodes.push_back(
                    {{s::SlotId{4}, 0, 1, 0, 1}, s::SlotKind::Wire, 0, {-6, 6}, loc});
                m.d.strengthEdges.push_back(
                    {0, 2, s::StrengthEdgeKind::Identity, s::kNone, false, loc});
            }
            SCOPED_TRACE(static_cast<int>(kind));
            SCOPED_TRACE(joined);
            EXPECT_TRUE(
                hasError(m.d, "module-path destination must be a public wire, tri or variable"));
        }
    }
}
TEST(ModulePathSir, PulseControlFieldsPrintVerifyAndRun) {
    // P6 M2 (docs/notes/p6-pulse-control-proposal.md section 7): the fields
    // print only when they are not the default.
    Model m;
    auto& p = m.d.modulePaths[0];
    EXPECT_EQ(s::toText(m.d).find(" pulse="), std::string::npos);
    p.pulseReject = 50;
    ASSERT_TRUE(s::verify(m.d).empty());
    EXPECT_NE(s::toText(m.d).find("delays=[7,7,7,7,7,7,7,7,7,7,7,7] pulse=(50%,100%)"),
              std::string::npos);
    p.pulseLimits = s::ModulePathPulseLimits::Ticks;
    p.pulseReject = 2;
    p.pulseError = 500;
    p.onDetect = p.showCancelled = true;
    ASSERT_TRUE(s::verify(m.d).empty());
    EXPECT_NE(s::toText(m.d).find(" pulse=(2,500) on-detect showcancelled"), std::string::npos);
    // The single change of the source passes whatever the limits.
    k::Context ctx;
    const auto result = kirimasim::test::runVerified(m.d, ctx);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    EXPECT_EQ(ctx.scheduler().time(), 7U);
    EXPECT_EQ(ctx.store().element(k::SlotId{1}, 0)[0] & 1U, 1U);
}
TEST(ModulePathSir, MalformedPulseLimitsAndDisagreeingFlagsFail) {
    const std::string order = "module-path pulse limits out of order or past 100%";
    for (unsigned mode = 0; mode < 6; ++mode) {
        SCOPED_TRACE(mode);
        Model m;
        auto& p = m.d.modulePaths[0];
        std::string message = order;
        switch (mode) {
            case 0:
                p.pulseLimits = static_cast<s::ModulePathPulseLimits>(9);
                message = "invalid module-path pulse limits";
                break;
            case 1:
                p.pulseReject = 60;
                p.pulseError = 40;
                break;
            case 2: p.pulseError = 101; break;
            case 3:
                p.pulseLimits = s::ModulePathPulseLimits::Ticks;
                p.pulseReject = 5;
                p.pulseError = 2;
                break;
            // A path declared twice is two rows to one bit (O12): they share
            // its style and its showcancelled setting (O15).
            case 4:
                m.d.modulePaths.push_back(p);
                m.d.modulePaths.back().showCancelled = true;
                message = "module paths to one destination bit disagree on its pulse style or "
                          "showcancelled setting";
                break;
            case 5:
                m.d.modulePaths.push_back(p);
                m.d.modulePaths.back().onDetect = true;
                message = "module paths to one destination bit disagree on its pulse style or "
                          "showcancelled setting";
                break;
            default: FAIL() << "unknown malformed limits";
        }
        EXPECT_TRUE(hasError(m.d, message));
        EXPECT_FALSE(s::verifyDesign(std::move(m.d)).verified.has_value());
    }
    // Tick limits may pass 100, and rows declared twice that agree verify.
    Model m;
    m.d.modulePaths[0].pulseLimits = s::ModulePathPulseLimits::Ticks;
    m.d.modulePaths[0].pulseReject = m.d.modulePaths[0].pulseError = 1000;
    m.d.modulePaths.push_back(m.d.modulePaths[0]);
    for (const auto& error : s::verify(m.d))
        ADD_FAILURE() << error.where << ": " << error.message;
}
// P6 M7 (SIR_SPEC.md 6): with reflection on, each row names its path
// declaration, which names the ports as written.
Model reflected() {
    Model m;
    m.d.foreignReflection = true;
    auto& p = m.d.modulePaths[0];
    p.sourceDeclaration = s::SlotId{0};
    p.destinationDeclaration = s::SlotId{1};
    p.declaration = 0;
    s::PathDeclaration declared;
    declared.loc = loc;
    declared.inputs = {{s::SlotId{0}, s::TerminalSelect::Whole, 0, s::TerminalDirection::Input}};
    declared.outputs = {{s::SlotId{1}, s::TerminalSelect::Whole, 0, s::TerminalDirection::Output}};
    m.d.pathDeclarations = {declared};
    return m;
}
TEST(ModulePathSir, PathDeclarationsPrintVerifyAndSurviveFormat1) {
    auto m = reflected();
    for (const auto& error : s::verify(m.d))
        ADD_FAILURE() << error.where << ": " << error.message;
    const auto text = s::toText(m.d);
    EXPECT_NE(text.find("path-declaration !q0 inst=0"), std::string::npos);
    EXPECT_NE(text.find(" declaration=!q0"), std::string::npos);
    const auto verified = s::verifyDesign(m.d);
    if (!verified.verified) FAIL() << "the declaration does not verify";
    const auto saved = s::print1(*verified.verified);
    if (!saved) FAIL() << "cannot save the declaration";
    const auto read = s::parse1(*saved);
    if (!read.verified) FAIL() << "cannot read the declaration back";
    const auto& design = read.verified->design();
    ASSERT_EQ(design.pathDeclarations.size(), 1U);
    EXPECT_EQ(design.pathDeclarations[0].inputs, m.d.pathDeclarations[0].inputs);
    EXPECT_EQ(design.pathDeclarations[0].outputs, m.d.pathDeclarations[0].outputs);
    EXPECT_EQ(design.modulePaths[0].declaration, 0U);
    EXPECT_EQ(s::print1(*read.verified), saved);
    // Without reflection a format-1 document has neither field.
    const auto plain = s::verifyDesign(Model{}.d);
    if (!plain.verified) FAIL() << "the model does not verify";
    const auto plainText = s::print1(*plain.verified);
    if (!plainText) FAIL() << "cannot save the model";
    EXPECT_EQ(plainText->find("pathDeclaration"), std::string::npos);
}
TEST(ModulePathSir, MalformedPathDeclarationsFail) {
    const auto input = s::TerminalDirection::Input;
    const auto output = s::TerminalDirection::Output;
    for (unsigned mode = 0; mode < 13; ++mode) {
        SCOPED_TRACE(mode);
        auto m = reflected();
        auto& p = m.d.modulePaths[0];
        auto& declared = m.d.pathDeclarations[0];
        std::string message;
        switch (mode) {
            case 0:
                m.d.foreignReflection = false;
                message = "path declaration rows without reflection";
                break;
            case 1:
                p.declaration = UINT32_MAX;
                message = "module-path declaration row with reflection, and only then";
                break;
            case 2:
                p.declaration = 5;
                message = "module-path declaration row out of range";
                break;
            case 3:
                declared.connection = s::ModulePathConnection::Full;
                message = "module-path row disagrees with its declaration row";
                break;
            // The row's destination is not among the declaration's outputs.
            case 4:
                declared.outputs = {{s::SlotId{0}, s::TerminalSelect::Whole, 0, output}};
                message = "module-path row disagrees with its declaration row";
                break;
            // 30.4.2: sources are input or inout ports, destinations output
            // or inout ports, and neither is an expression.
            case 5:
                declared.inputs[0].direction = output;
                message = "invalid path declaration input";
                break;
            case 6:
                declared.outputs[0].direction = input;
                message = "invalid path declaration output";
                break;
            case 7:
                declared.inputs[0] = {s::kNone, s::TerminalSelect::Expression, 0, input};
                message = "invalid path declaration input";
                break;
            case 8:
                declared.inputs[0].declaration = s::SlotId{99};
                message = "invalid path declaration input";
                break;
            // 30.4.3: a data source belongs to an edge-sensitive path, and a
            // data polarity to a data source.
            case 9:
                declared.data = s::WrittenTerminal{s::SlotId{0}};
                message = "invalid path declaration data source";
                break;
            case 10:
                declared.dataPolarity = s::PathPolarity::Positive;
                message = "data polarity without a data source";
                break;
            case 11:
                declared.inputs.clear();
                message = "path declaration needs inputs and outputs";
                break;
            // A data source has its port's direction; an expression none.
            case 12:
                p.edge = declared.edge = s::Edge::Pos;
                declared.data =
                    s::WrittenTerminal{s::kNone, s::TerminalSelect::Expression, 0, input};
                message = "invalid path declaration data source";
                break;
            default: FAIL() << "unknown malformed declaration";
        }
        EXPECT_TRUE(hasError(m.d, message));
        EXPECT_FALSE(s::verifyDesign(std::move(m.d)).verified.has_value());
    }
    // An edge-sensitive path's data source: a net with or without a port's
    // direction, or an expression without one.
    for (const auto& data : {s::WrittenTerminal{s::SlotId{0}, s::TerminalSelect::Whole, 0, input},
                             s::WrittenTerminal{s::SlotId{0}},
                             s::WrittenTerminal{s::kNone, s::TerminalSelect::Expression}}) {
        auto m = reflected();
        m.d.modulePaths[0].edge = m.d.pathDeclarations[0].edge = s::Edge::Pos;
        m.d.pathDeclarations[0].data = data;
        m.d.pathDeclarations[0].dataPolarity = s::PathPolarity::Negative;
        for (const auto& error : s::verify(m.d))
            ADD_FAILURE() << error.where << ": " << error.message;
    }
}
void withCondition(Model& model, unsigned logic = 1) {
    auto& d = model.d;
    d.constants.push_back({s::u4(1), {logic & 1U}, {logic >> 1}});
    s::Subroutine condition;
    condition.name = "top.$path";
    condition.kind = s::SubroutineKind::PathCondition;
    condition.returnType = s::u4(1);
    condition.loc = loc;
    condition.blocks.resize(1);
    condition.blocks[0].instrs = {
        {s::Op::Ret, s::voidType(), s::kNone, {O::constant(s::ConstId{2})}, loc}};
    d.subroutines.push_back(std::move(condition));
    auto& path = d.modulePaths[0];
    path.enable = s::ModulePathEnable::Condition;
    path.condition = s::SubroutineId{0};
    path.group = 17;
    path.sourceDeclaration = path.source.slot;
    path.destinationDeclaration = path.destination.slot;
    path.delays.fill(9);
    auto fallback = path;
    fallback.enable = s::ModulePathEnable::IfNone;
    fallback.condition = s::kNone;
    fallback.delays.fill(3);
    d.modulePaths.push_back(fallback);
}
TEST(ModulePathSirConditions, FourStateEvaluatorsPrintAndExecuteWithDetachedOwnerAfterRun) {
    for (unsigned logic = 0; logic < 4; ++logic) {
        Model model;
        withCondition(model, logic);
        for (const auto& error : s::verify(model.d))
            ADD_FAILURE() << error.where << ": " << error.message;
        ASSERT_TRUE(s::verify(model.d).empty());
        const auto text = s::toText(model.d);
        EXPECT_NE(text.find("path-condition"), std::string::npos);
        EXPECT_NE(text.find("group=17 condition=@0"), std::string::npos);
        EXPECT_NE(text.find("group=17 ifnone"), std::string::npos);
        EXPECT_EQ(text, s::toText(model.d));
        k::Context context;
        const auto result = kirimasim::test::runVerified(model.d, context);
        EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
        EXPECT_EQ(context.scheduler().time(), logic == 0 ? 3U : 9U);
        EXPECT_EQ(context.store().element(k::SlotId{1}, 0)[0] & 1U, 1U);
        // Interpreter storage has gone away, while Context still owns paths.
        EXPECT_EQ(context.scheduler().driveStrength(0, {-6, -6}), k::StrengthError::InvalidValue);
        const auto origin = context.strengthDrivers().origin(0);
        ASSERT_TRUE(origin.has_value());
        EXPECT_EQ(origin.value_or(k::StrengthOriginState{}).committed, (k::StrengthRange{6, 6}));
    }
}
TEST(ModulePathSirConditions, MalformedEvaluatorAndGroupMetadataFailsBeforeRuntimeAllocation) {
    for (unsigned mode = 0; mode < 33; ++mode) {
        SCOPED_TRACE(mode);
        Model model;
        withCondition(model);
        auto& d = model.d;
        auto& path = d.modulePaths[0];
        auto& condition = d.subroutines[0];
        switch (mode) {
            case 0: path.enable = static_cast<s::ModulePathEnable>(99); break;
            case 1: path.condition = s::SubroutineId{9}; break;
            case 2: condition.kind = s::SubroutineKind::Function; break;
            case 3: condition.instance = s::InstanceId{9}; break;
            case 4: condition.returnType = s::u2(1); break;
            case 5: condition.automatic = true; break;
            case 6: condition.frame.push_back({"bad", s::u4(1)}); break;
            case 7: condition.params.push_back({"bad", s::Direction::Input, s::u4(1)}); break;
            case 8: condition.frameOf = s::Owner::of(s::ProcessId{0}); break;
            case 9: condition.mayWait = true; break;
            case 10:
                condition.blocks[0].instrs.insert(
                    condition.blocks[0].instrs.begin(),
                    {s::Op::Store,
                     s::voidType(),
                     s::kNone,
                     {O::slot(s::SlotId{0}), O::constant(s::ConstId{2})},
                     loc});
                break;
            case 11:
                condition.blocks[0].instrs.insert(
                    condition.blocks[0].instrs.begin(),
                    {s::Op::Syscall, s::voidType(), s::kNone, {O::str("$display")}, loc});
                break;
            case 12: condition.blocks[0].instrs[0].operands[0] = O::frame(s::FrameVarId{0}); break;
            case 13: path.group = UINT32_MAX; break;
            // A conditional path may be edge-sensitive (30.4.4.3); the
            // fallback may not (30.4.4.4).
            case 14: d.modulePaths[1].edge = s::Edge::Pos; break;
            case 15: d.modulePaths[1].group = 18; break;
            case 16: d.modulePaths[1].condition = s::SubroutineId{0}; break;
            case 17: d.modulePaths[1].sourceDeclaration = s::kNone; break;
            case 18: {
                auto unconditional = path;
                unconditional.enable = s::ModulePathEnable::Always;
                unconditional.condition = s::kNone;
                unconditional.group = UINT32_MAX;
                d.modulePaths.push_back(unconditional);
                break;
            }
            case 19: condition.classRole = s::ClassRole::StaticMethod; break;
            case 20: condition.activation.scopes.push_back({}); break;
            case 21:
                condition.blocks[0].instrs = {
                    {s::Op::Br, s::voidType(), s::kNone, {O::block(s::BlockId{0})}, loc}};
                break;
            case 22:
            case 23:
            case 24: {
                auto slot = s::SlotId{3};
                if (mode != 22) {
                    slot = s::SlotId{0};
                    if (mode == 23)
                        d.slots[0].instance = s::InstanceId{9};
                    else
                        d.slots[0].subroutine = s::SubroutineId{0};
                }
                condition.numTemps = 1;
                condition.blocks[0].instrs = {
                    {s::Op::Load, s::u4(1), s::TempId{0}, {O::slot(slot)}, loc},
                    {s::Op::Ret, s::voidType(), s::kNone, {O::temp(s::TempId{0})}, loc}};
                break;
            }
            case 25: d.constants[2].type = {s::TypeKind::Real, 0}; break;
            case 26: {
                auto& writer = d.processes[0];
                writer.numTemps = 2;
                writer.blocks[0].instrs.insert(writer.blocks[0].instrs.begin(),
                                               {s::Op::Call,
                                                s::u4(1),
                                                s::TempId{1},
                                                {O::subroutine(s::SubroutineId{0})},
                                                loc});
                break;
            }
            case 27:
                condition.numTemps = 1;
                condition.blocks[0].instrs = {
                    {s::Op::Bitsel,
                     s::u4(1),
                     s::TempId{0},
                     {O::constant(s::ConstId{2}), O::temp(s::TempId{0})},
                     loc},
                    {s::Op::Ret, s::voidType(), s::kNone, {O::temp(s::TempId{0})}, loc}};
                break;
            case 28:
                d.slots.push_back({"top.alias", s::u4(1), s::SlotKind::Wire});
                d.slots.back().viewOf = s::SlotId{3};
                condition.numTemps = 1;
                condition.blocks[0].instrs = {
                    {s::Op::Load, s::u4(1), s::TempId{0}, {O::slot(s::SlotId{4})}, loc},
                    {s::Op::Ret, s::voidType(), s::kNone, {O::temp(s::TempId{0})}, loc}};
                break;
            case 29:
                d.modulePaths.clear();
                d.strengthNodes.clear();
                d.strengthOrigins.clear();
                d.processes.clear();
                d.slots.clear();
                condition.frame.push_back({"bad", s::u4(1)});
                break;
            case 30: path.sourceDeclaration = s::kNone; break;
            case 31: path.sourceDeclaration = s::SlotId{9}; break;
            case 32: path.destinationDeclaration = path.source.slot; break;
            default: FAIL();
        }
        ASSERT_FALSE(s::verify(d).empty());
        // The gate keeps this Design from any run (docs/notes/verified-design.md).
        const auto outcome = s::verifyDesign(std::move(d));
        EXPECT_FALSE(outcome.verified.has_value());
        EXPECT_FALSE(outcome.errors.empty());
    }
}
TEST(ModulePathSirConditions, ScalarLocalNetViewReadsTheSamePhysicalPublicStorage) {
    Model model;
    withCondition(model);
    auto& d = model.d;
    d.slots.push_back({"top.alias", s::u4(1), s::SlotKind::Wire});
    d.slots.back().viewOf = s::SlotId{0};
    auto& condition = d.subroutines[0];
    condition.numTemps = 1;
    condition.blocks[0].instrs = {
        {s::Op::Load, s::u4(1), s::TempId{0}, {O::slot(s::SlotId{4})}, loc},
        {s::Op::Ret, s::voidType(), s::kNone, {O::temp(s::TempId{0})}, loc}};
    ASSERT_TRUE(s::verify(d).empty());
    k::Context context;
    const auto result = kirimasim::test::runVerified(d, context);
    EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
    // The view takes no storage of its own: a, q, the private net and its
    // driver are the four slots.
    EXPECT_EQ(context.store().size(), 4U);
    EXPECT_EQ(context.scheduler().time(), 9U);
}
TEST(ModulePathSirConditions, DeclarationAliasesRemainDistinctThroughVmConfiguration) {
    for (bool aliasDestination : {false, true}) {
        Model model;
        withCondition(model);
        auto& d = model.d;
        d.slots.push_back({"top.alias", s::u4(1), s::SlotKind::Wire});
        d.slots.back().viewOf = aliasDestination ? s::SlotId{1} : s::SlotId{0};
        d.constants.push_back({s::u4(1), {0}, {0}});
        auto condition = d.subroutines[0];
        condition.name = "top.$other";
        condition.blocks[0].instrs[0].operands[0] = O::constant(s::ConstId{3});
        d.subroutines.push_back(std::move(condition));
        d.modulePaths[1].delays.fill(3);
        auto second = d.modulePaths[0];
        second.condition = s::SubroutineId{1};
        second.group = 18;
        second.delays.fill(11);
        if (aliasDestination)
            second.destinationDeclaration = s::SlotId{4};
        else
            second.sourceDeclaration = s::SlotId{4};
        auto otherFallback = second;
        otherFallback.enable = s::ModulePathEnable::IfNone;
        otherFallback.condition = s::kNone;
        otherFallback.delays.fill(7);
        d.modulePaths.push_back(second);
        d.modulePaths.push_back(otherFallback);
        for (const auto& error : s::verify(d))
            ADD_FAILURE() << error.where << ": " << error.message;
        ASSERT_TRUE(s::verify(d).empty());
        k::Context context;
        const auto result = kirimasim::test::runVerified(d, context);
        EXPECT_EQ(result.reason, k::EndReason::Quiescent) << result.error;
        EXPECT_EQ(context.scheduler().time(), 7U);
    }
}
}  // namespace
