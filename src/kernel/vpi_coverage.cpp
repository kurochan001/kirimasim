// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Coverage through VPI (VPI_SPEC.md, "Coverage"; IEEE 1800-2023 40.5). What
// an object holds for coverage is decided in coveredBy; the points, their
// counts and the control of them are those of the coverage functions.
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/coverage_access.h"
#include "vpi_internal.h"
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdlib>
#include <utility>

namespace kirimasim::kernel {
/// What an object holds: how many statements, bits, states or assertions; how
/// many of them the run counts, and has covered; and how often in all.
struct Vpi::Impl::Covered {
    std::uint64_t all = 0, counted = 0, covered = 0, times = 0;
    const char* option;  ///< The kind of --code-coverage that counts them.
    void add(std::uint64_t n, bool hit) {
        ++counted;
        covered += hit ? 1U : 0U;
        times += n;
    }
};

namespace {
// 40.5.1 gives the types in the order of 40.3.1, and so the controls.
constexpr std::int32_t kFirstType = 20, kInstance = 10;
constexpr bool coverageType(PLI_INT32 n) noexcept {
    return n >= vpiAssertCoverage && n <= vpiToggleCoverage;
}
constexpr std::int32_t functionType(PLI_INT32 n) noexcept {
    return n - vpiAssertCoverage + kFirstType;
}
// The six points of an assertion are its attempts, successes, vacuous
// successes, failures, disabled and killed attempts.
constexpr std::uint32_t kSuccesses = 1, kFailures = 3;
std::optional<std::uint32_t> assertionPoint(PLI_INT32 property) noexcept {
    switch (property) {
        case vpiAssertAttemptCovered: return 0;
        case vpiAssertSuccessCovered: return 1;
        case vpiAssertVacuousSuccessCovered: return 2;
        case vpiAssertFailureCovered: return 3;
        case vpiAssertDisableCovered: return 4;
        case vpiAssertKillCovered: return 5;
        default: return std::nullopt;
    }
}
}  // namespace

void Vpi::coverage(const VpiCoverage& source) { implementation().coverageSource = source; }

void Vpi::Impl::coveredRow(std::uint32_t row, Covered& to) {
    const auto& source = model[row];
    if (!source.coverable) return;
    ++to.all;
    if (source.point == UINT32_MAX) return;
    const auto n = coverageSource.access(coverageSource.owner).times(source.point);
    to.add(n, n != 0);
}

/// A statement and those in it.
void Vpi::Impl::coveredStatements(std::uint32_t row, Covered& to) {
    std::vector<std::uint32_t> left{row};
    while (!left.empty()) {
        const auto at = left.back();
        left.pop_back();
        coveredRow(at, to);
        for (const auto& link : model[at].links)
            for (const auto next : link.rows)
                if ((statementType(model[next].type) || model[next].type == vpiCaseItem) &&
                    holderOf(next) == at)
                    left.push_back(next);
    }
}

std::optional<Vpi::Impl::Covered> Vpi::Impl::coveredBy(vpiHandle handle) {
    const auto at = info(handle);
    const auto row = get(handle)->row;
    auto& access = coverageSource.access(coverageSource.owner);
    access.sample();
    Covered made{.option = "assertion"};
    if (assertionType(at.kind) && row < model.size()) {
        made.all = 1;
        const auto first = model[row].outcomes;
        if (first == UINT32_MAX) return made;
        // Attempted, a success and never a failure. What does not match a
        // cover has not failed.
        const auto successes = access.times(first + kSuccesses);
        const bool cover = at.kind == vpiCover || at.kind == vpiImmediateCover;
        made.add(successes, successes != 0 && (cover || access.times(first + kFailures) == 0));
        return made;
    }
    if (at.kind == vpiFsm || at.kind == vpiFsmHandle) {
        made.option = "fsm";
        coveredRow(row, made);
        for (const auto& link : model[row].links)
            if (link.relation == vpiFsmStates)
                for (const auto state : link.rows)
                    coveredRow(state, made);
        return made;
    }
    if (statementType(at.kind) && row < model.size()) {
        made.option = "line";
        coveredStatements(row, made);
        return made;
    }
    const int kind = at.dimensions.empty() ? at.kind : elementType(at);
    // A name without a value now, as an automatic variable's, has its width in
    // the model.
    const auto width =
        at.type.width != 0
            ? at.type.width
            : static_cast<std::uint32_t>(modelNumber(*get(handle), vpiSize).value_or(0));
    if ((!netType(kind) && !variableType(kind) && kind != vpiRegBit && kind != vpiNetBit) ||
        kind == vpiRealVar || kind == vpiShortRealVar || width == 0 || at.type.real ||
        at.type.text || at.managed || at.structure)
        return std::nullopt;
    made.option = "toggle";
    made.all = width;
    for (const auto& [left, right] : at.dimensions)
        made.all *= static_cast<std::uint64_t>(std::abs(left - right)) + 1;
    // The bits of an array and those of an automatic variable are not counted.
    const auto first = at.binding.isSlot && at.dimensions.empty()
                           ? access.signal(at.binding.slot.slot, at.scopeName)
                           : std::nullopt;
    if (!first) return made;
    for (std::uint32_t i = 0; i < at.type.width; ++i) {
        const auto rises = *first + 2 * (at.binding.slot.lsb + i);
        const bool both = access.bothValues(rises);
        // Having had both values once more takes a rise or a fall, in turn.
        const auto n = std::max(access.times(rises), access.times(rises + 1));
        made.add(both ? std::max<std::uint64_t>(n, 1) : 0, both);
    }
    return made;
}

std::optional<PLI_INT32> Vpi::Impl::coverageNumber(vpiHandle handle, PLI_INT32 property) {
    const auto event = assertionPoint(property);
    const bool state =
        property == vpiCovered || property == vpiCoveredMax || property == vpiCoveredCount;
    if (!coverageType(property) && !state && !event) return std::nullopt;
    if (model.empty() || coverageSource.access == nullptr) {
        fail("this design has no coverage for VPI");
        return vpiUndefined;
    }
    const auto number = [&](std::uint64_t n) -> PLI_INT32 {
        if (n <= INT32_MAX) return static_cast<PLI_INT32>(n);
        fail("a coverage count beyond the integers of vpi_get");
        return vpiUndefined;
    };
    const auto notCounted = [&](std::string_view option) {
        fail("this coverage is not collected (--code-coverage=" + std::string(option) + ")");
        return vpiUndefined;
    };
    if (coverageType(property)) {
        auto& access = coverageSource.access(coverageSource.owner);
        const auto scope = coverageScope(handle);
        if (!scope) {
            fail("a coverage type is a property of an instance");
            return vpiUndefined;
        }
        return access.covered(functionType(property), kInstance, {*scope, {}});
    }
    if (event) {
        const auto row = get(handle)->row;
        if (!assertionType(info(handle).kind) || row >= model.size()) {
            fail("this coverage property needs an assertion");
            return vpiUndefined;
        }
        const auto first = model[row].outcomes;
        if (first == UINT32_MAX) return notCounted("assertion");
        return number(coverageSource.access(coverageSource.owner).times(first + *event));
    }
    const auto held = coveredBy(handle);
    if (!held) {
        fail("this object has no statements, bits, states or assertions to cover");
        return vpiUndefined;
    }
    if (property == vpiCoveredMax) return number(held->all);
    if (held->all != 0 && held->counted == 0) return notCounted(held->option);
    return number(property == vpiCovered ? held->covered : held->times);
}

std::optional<std::uint32_t> Vpi::Impl::coverageScope(vpiHandle handle) {
    const auto* object = get(handle);
    if (!object || (!instanceType(object->info.kind) && object->info.kind != vpiPackage) ||
        object->row >= model.size())
        return std::nullopt;
    return coverageSource.access(coverageSource.owner).scopeNamed(model[object->row].declared);
}

std::optional<PLI_INT32> Vpi::Impl::controlCoverage(PLI_INT32 operation, va_list& args) {
    if (operation < vpiCoverageStart || operation > vpiCoverageSave) return std::nullopt;
    const auto type = va_arg(args, PLI_INT32);
    if (!coverageType(type)) {
        fail("a control of coverage needs a coverage type");
        return 0;
    }
    if (model.empty() || coverageSource.access == nullptr) {
        fail("this design has no coverage for VPI");
        return 0;
    }
    auto& access = coverageSource.access(coverageSource.owner);
    const auto result = [&](std::int32_t given, const char* wrong) {
        if (given != CoverageAccess::kError) return given;
        fail(wrong);
        return 0;
    };
    if (operation == vpiCoverageSave || operation == vpiCoverageMerge) {
        const auto* name = va_arg(args, PLI_BYTE8*);
        const std::string_view file = name == nullptr ? std::string_view{} : name;
        return operation == vpiCoverageSave
                   ? result(access.save(functionType(type), file), "the coverage was not saved")
                   : result(access.merge(functionType(type), file),
                            "no coverage of this design was found under this name");
    }
    const auto handle = va_arg(args, vpiHandle);
    const auto* object = get(handle);
    if (!object) return 0;
    const auto control = operation - vpiCoverageStart;
    if (assertionType(object->info.kind) && object->row < model.size()) {
        if (type != vpiAssertCoverage) {
            fail("a control of an assertion is one of assertion coverage");
            return 0;
        }
        std::vector<std::uint32_t> points;
        if (const auto first = model[object->row].outcomes; first != UINT32_MAX)
            for (std::uint32_t i = 0; i < 6; ++i)
                points.push_back(first + i);
        return result(access.controlPoints(control, std::move(points)), "");
    }
    const auto scope = coverageScope(handle);
    if (!scope) {
        fail("a control of coverage needs an instance or an assertion");
        return 0;
    }
    return result(access.control(control, functionType(type), kInstance, {*scope, {}}), "");
}
}  // namespace kirimasim::kernel
