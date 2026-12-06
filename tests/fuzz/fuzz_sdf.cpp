// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The libFuzzer target of the SDF reader and annotator (P6 M6,
// docs/notes/p6-sdf-proposal.md section 3). Each input is the text of one
// SDF file. The kernel's reader reads it, and a file that reads is
// annotated against a small fixed design: the cell type cs below the top,
// with a path from a to y whose one row is a real row of a scheduler, a
// conditional path and an ifnone path to it, and the timing checks
// $setuphold(posedge clk, d) and $nochange(posedge clk &&& en == 0, d),
// real checks of the same scheduler on delay lines of their terminals, so
// that negative limits are taken and solved again (P6 M6 step 2b), and two
// gates with tables of the same scheduler, the and gate top.u.g1 that drives
// the port z and an unnamed buf, for DEVICE (step 3). A crash,
// a report of a sanitizer or a leak is a finding; errors and warnings are
// not.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/module_path.h"
#include "kirimasim/kernel/sdf.h"
#include "kirimasim/kernel/sdf_annotate.h"

namespace {

namespace kernel = kirimasim::kernel;
namespace sdf = kernel::sdf;

/// The design the files are matched with: top, and top.u of the cell
/// type cs (precision 1 ps, the global precision 1 fs), with the paths
/// (a => y), if (en == 1'b0) (a => y) and ifnone (a => y), all on row 0,
/// checks 0 and 1, gates 0 and 1, and the load points u.a, on the net of
/// n with the source u.y, and u.en inside it, on the net of m with the
/// sources u.y and u.z, apart: a row for each (P6 M6 step 5).
sdf::Design design() {
    sdf::Design d;
    d.precision = -15;
    d.pulseReject = 100;
    d.pulseError = 100;
    d.instances.push_back({"top", "top", UINT32_MAX, -12});
    d.instances.push_back({"top.u", "cs", 0, -12});
    sdf::DesignPath path;
    path.instance = 1;
    path.inputs.push_back({"a", 0, 0, false});
    path.outputs.push_back({"y", 0, 0, false});
    path.rows.push_back({0, 0, 0, 0, 0});
    d.paths.push_back(path);
    path.enable = sdf::PathEnable::Condition;
    sdf::DesignNode equal;
    equal.kind = sdf::NodeKind::Binary;
    equal.op = sdf::Operator::Equal;
    equal.operands = 2;
    sdf::DesignNode signal;
    signal.kind = sdf::NodeKind::Signal;
    signal.name = "en";
    sdf::DesignNode constant;
    constant.kind = sdf::NodeKind::Constant;
    path.condition = {equal, signal, constant};
    d.paths.push_back(path);
    path.enable = sdf::PathEnable::IfNone;
    path.condition.clear();
    d.paths.push_back(path);
    sdf::DesignCheck check;
    check.instance = 1;
    check.kind = kernel::TimingCheckKind::SetupHold;
    check.reference = {"clk", 0, 0, false};
    check.data = sdf::DesignTerminal{"d", 0, 0, false};
    check.referenceEdges = kernel::kTimingEdge01 | kernel::kTimingEdge0x | kernel::kTimingEdgeX1;
    check.referenceText = "posedge clk";
    check.dataText = "d";
    d.checks.push_back(check);
    check.order = 1;
    check.kind = kernel::TimingCheckKind::NoChange;
    check.referenceCondition = {equal, signal, constant};
    check.referenceConditioned = true;
    d.checks.push_back(check);
    sdf::DesignGate gate;
    gate.name = "top.u.g1";
    gate.primitive = "and";
    gate.instance = 1;
    gate.drives.push_back({1, "z", 0, 0});
    d.gates.push_back(gate);
    gate.name.clear();
    gate.primitive = "buf";
    gate.drives.clear();
    d.gates.push_back(gate);
    sdf::DesignNet net;
    net.names = {{0, "n", 0, sdf::NetName::Net},
                 {1, "a", 0, sdf::NetName::Input},
                 {1, "y", 0, sdf::NetName::Output}};
    net.sources = 1;
    d.nets.push_back(net);
    net.sources = 2;
    net.names = {{0, "m", 0, sdf::NetName::Net},
                 {1, "en", 0, sdf::NetName::Input},
                 {1, "y", 0, sdf::NetName::Output},
                 {1, "z", 0, sdf::NetName::InOut}};
    d.nets.push_back(net);
    d.loads.push_back({1, "a", 0, 0});
    d.loads.push_back({1, "en", 0, 1, 2});
    d.loads.push_back({1, "en", 0, 1, 3});
    return d;
}

/// A scheduler with one module path row from a to the strength-resolved
/// net y, and a row for each load point after it, each to a net of its
/// own, as the VM configures them.
bool configure(kernel::Context& ctx) {
    const auto a = ctx.store().add(kernel::Domain::Four, 1, 1, kernel::Init::Zero);
    const auto y = ctx.store().add(kernel::Domain::Four, 1, 1, kernel::Init::Zero);
    const kernel::StrengthRange strong0{-6, -6};
    // Nodes: y, then the nets inside u.a and u.en, each a component; y has
    // origins 0 and 4, the second for u.z, and u.en a row for each source.
    std::array<kernel::StrengthNodeSpec, 3> nodes{};
    std::array<kernel::StrengthOriginSpec, 5> origins{};
    for (std::uint32_t i = 0; i < 3; ++i) {
        const auto net =
            i == 0 ? y : ctx.store().add(kernel::Domain::Four, 1, 1, kernel::Init::Zero);
        if (ctx.scheduler().enableStrengths(net, {&strong0, 1}) != kernel::StrengthError::None)
            return false;
        nodes[i] = {{net, 0, 0, 1}, kernel::NetKind::Wire, i};
    }
    origins = {{{0, strong0}, {1, strong0}, {2, strong0}, {2, strong0}, {0, strong0}}};
    if (ctx.scheduler().configureStrengthDrivers(nodes, origins) != kernel::StrengthError::None)
        return false;
    std::array<kernel::ModulePathSpec, 4> paths{};
    for (std::uint32_t i = 0; i < 4; ++i) {
        paths[i] = {{a, 0, 0, 1}, i, kernel::ModulePathEdge::Any, {}};
        paths[i].delays.fill(i == 0 ? 1000 : 0);
    }
    if (ctx.scheduler().configureModulePaths(paths) != kernel::StrengthError::None) return false;
    static constexpr std::array<std::uint32_t, 1> fromY{0}, fromZ{4};
    const std::array<kernel::LoadPointSpec, 3> loads{
        {{1, kernel::kNoParentLoadPoint, 0}, {2, 0, 0, false, fromY}, {3, 0, 0, false, fromZ}}};
    if (!ctx.scheduler().configureLoadPoints(loads)) return false;
    // The checks read a as clk and y as d, each on its delay line, in one
    // group: the annotator writes their limits, and the kernel solves O14
    // again after the file.
    std::array<kernel::DelayLineSpec, 2> lines{};
    for (unsigned i = 0; i < 2; ++i) {
        lines[i].original = i == 0 ? a : y;
        lines[i].queue = ctx.store().add(kernel::Domain::Four, 1, 1, kernel::Init::Zero);
        lines[i].delays = ctx.store().add(kernel::Domain::Two, 64, 1, kernel::Init::Zero);
        lines[i].mask = ctx.store().add(kernel::Domain::Two, 1, 1, kernel::Init::Zero);
        lines[i].delayed = ctx.store().add(kernel::Domain::Four, 1, 1, kernel::Init::Zero);
    }
    std::array<kernel::TimingCheckSpec, 2> checks{};
    for (auto& check : checks) {
        check.reference = {{a, 0, 0, 1},
                           kernel::kTimingEdge01 | kernel::kTimingEdge0x | kernel::kTimingEdgeX1};
        check.data = {{y, 0, 0, 1}};
        check.referenceLine = 0;
        check.dataLine = 1;
        check.group = 0;
    }
    checks[0].kind = kernel::TimingCheckKind::SetupHold;
    checks[0].limits[0] = checks[0].limits[1] = 1000;
    checks[1].kind = kernel::TimingCheckKind::NoChange;
    if (!ctx.scheduler().configureTimingChecks(checks, {}, {}, lines)) return false;
    // The gates' tables; the second gate is written with a delay.
    std::array<kernel::GateDelaySpec, 2> gates{};
    for (auto& gate : gates)
        gate.table =
            ctx.store().add(kernel::Domain::Two, 3 * kernel::kGateDelayBits, 1, kernel::Init::Zero);
    gates[1].delayed = true;
    if (!ctx.scheduler().configureGateDelays(gates)) return false;
    if (ctx.scheduler().startNegativeTiming().error != kernel::NegativeTimingError::None)
        return false;
    return ctx.scheduler().startStrengthDrivers() == kernel::StrengthError::None;
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const auto read = sdf::read(std::string_view(reinterpret_cast<const char*>(data), size));
    if (!read.file) return 0;
    const sdf::Design model = design();
    kernel::Context ctx;
    if (!configure(ctx)) std::abort();
    sdf::Options options;
    for (const auto member : {sdf::Member::Minimum, sdf::Member::Maximum}) {
        if (sdf::readOptions("TOOL_CONTROL", "1.5:1:0.5", "FROM_MTM", member, options))
            std::abort();
        (void)sdf::annotate(model, 0, *read.file, options, ctx.scheduler());
    }
    return 0;
}
