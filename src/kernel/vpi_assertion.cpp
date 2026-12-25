// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

// The callbacks and controls of assertions (IEEE 1800-2023 clause 39;
// VPI_SPEC.md, "Callbacks and controls of assertions"). The scheduler tells
// what happens to the assertion sites and changes them; this file knows which
// site each handle is, and who asked for what.
#include <algorithm>
#include <ranges>

#include "kirimasim/kernel/context.h"
#include "kirimasim_vpi_user.h"
#include "vpi_internal.h"

namespace kirimasim::kernel {
namespace {
using Control = AssertionControl;
using What = AssertionEvent::Kind;

/// Each control with its operations and the reasons of its callbacks, for one
/// assertion and for the assertion system (39.4, 39.5, Table 20-8).
struct ControlRow {
    Control control;
    PLI_INT32 operation, reason;              ///< Of one assertion, or 0.
    PLI_INT32 systemOperation, systemReason;  ///< Of all of them.
};
constexpr ControlRow kControls[] = {
    {Control::Lock, vpiAssertionLock, cbAssertionLock, vpiAssertionSysLock, cbAssertionSysLock},
    {Control::Unlock, vpiAssertionUnlock, cbAssertionUnlock, vpiAssertionSysUnlock,
     cbAssertionSysUnlock},
    {Control::On, vpiAssertionEnable, cbAssertionEnable, vpiAssertionSysOn, cbAssertionSysOn},
    {Control::Off, vpiAssertionDisable, cbAssertionDisable, vpiAssertionSysOff, cbAssertionSysOff},
    // $assertkill with a list resets each assertion and disables it.
    {Control::Kill, 0, cbAssertionDisable, vpiAssertionSysKill, cbAssertionSysKill},
    {Control::PassOn, vpiAssertionEnablePassAction, cbAssertionEnablePassAction,
     vpiAssertionSysEnablePassAction, cbAssertionSysEnablePassAction},
    {Control::PassOff, vpiAssertionDisablePassAction, cbAssertionDisablePassAction,
     vpiAssertionSysDisablePassAction, cbAssertionSysDisablePassAction},
    {Control::FailOn, vpiAssertionEnableFailAction, cbAssertionEnableFailAction,
     vpiAssertionSysEnableFailAction, cbAssertionSysEnableFailAction},
    {Control::FailOff, vpiAssertionDisableFailAction, cbAssertionDisableFailAction,
     vpiAssertionSysDisableFailAction, cbAssertionSysDisableFailAction},
    {Control::NonvacuousOn, vpiAssertionEnableNonvacuousAction, cbAssertionEnableNonvacuousAction,
     vpiAssertionSysEnableNonvacuousAction, cbAssertionSysEnableNonvacuousAction},
    {Control::VacuousOff, vpiAssertionDisableVacuousAction, cbAssertionDisableVacuousAction,
     vpiAssertionSysDisableVacuousAction, cbAssertionSysDisableVacuousAction},
    {Control::Reset, vpiAssertionReset, cbAssertionReset, vpiAssertionSysReset,
     cbAssertionSysReset},
    {Control::End, 0, 0, vpiAssertionSysEnd, cbAssertionSysEnd},
};
const ControlRow* rowOf(Control control) {
    return std::ranges::find(kControls, control, &ControlRow::control);
}

/// What the scheduler has to tell of an assertion for a callback, or nothing
/// for a reason that no assertion has.
std::optional<std::uint8_t> watchFor(PLI_INT32 reason) {
    switch (reason) {
        case cbAssertionStart:
        case cbAssertionSuccess:
        case cbAssertionVacuousSuccess:
        case cbAssertionDisabledEvaluation:
        case cbAssertionKill: return kWatchEvents;
        case cbAssertionFailure: return kWatchEvents | kWatchFailures;
        case cbAssertionStepSuccess:
        case cbAssertionStepFailure: return kWatchEvents | kWatchSteps;
        case cbKirimasimAssertionAntecedent: return kWatchEvents | kWatchAntecedents;
        default: break;
    }
    if (reason != 0 && std::ranges::contains(kControls, reason, &ControlRow::reason))
        return kWatchEvents;
    return std::nullopt;
}
PLI_INT32 reasonOf(What kind) {
    switch (kind) {
        case What::Start: return cbAssertionStart;
        case What::Success: return cbAssertionSuccess;
        case What::VacuousSuccess: return cbAssertionVacuousSuccess;
        case What::Disabled: return cbAssertionDisabledEvaluation;
        case What::Failure: return cbAssertionFailure;
        case What::StepSuccess: return cbAssertionStepSuccess;
        case What::StepFailure: return cbAssertionStepFailure;
        case What::Kill: return cbAssertionKill;
        case What::Antecedent: return cbKirimasimAssertionAntecedent;
        case What::Control: break;
    }
    return 0;
}
bool stepReason(PLI_INT32 reason) {
    return reason == cbAssertionStepSuccess || reason == cbAssertionStepFailure;
}
s_vpi_time timeOf(std::uint64_t ticks) {
    return {vpiSimTime, static_cast<PLI_UINT32>(ticks >> 32), static_cast<PLI_UINT32>(ticks), 0};
}
}  // namespace

bool Vpi::Impl::assertionSystemReason(PLI_INT32 reason) noexcept {
    return reason == cbAssertionSysInitialized ||
           std::ranges::contains(kControls, reason, &ControlRow::systemReason);
}

void Vpi::Impl::tellAssertion(void* host, const AssertionEvent& event) {
    static_cast<Impl*>(host)->assertionEvent(event);
}

void Vpi::Impl::assertionEvent(const AssertionEvent& event) {
    if (assertionsEnded) return;
    if (event.site == UINT32_MAX) {
        const auto control = event.control;
        if (control == Control::Off || control == Control::Kill) assertionsOff = true;
        if (control == Control::On || control == Control::Reset) assertionsOff = false;
        // The assertion system is on before anything else is said of it.
        if (!assertionsReady && control != Control::End) return;
        action(rowOf(control)->systemReason);
        if (control == Control::End) endAssertions();
        return;
    }
    if (event.kind != What::Control) {
        assertionCallback(event, reasonOf(event.kind));
        return;
    }
    if (event.control == Control::Kill) assertionCallback(event, cbAssertionReset);
    assertionCallback(event, rowOf(event.control)->reason);
}

// Calls what was registered for one event of a site before the event, in the
// order of the registrations.
void Vpi::Impl::assertionCallback(const AssertionEvent& event, PLI_INT32 reason) {
    if (reason == 0 || event.site >= assertionCallbacks.size()) return;
    struct Telling {
        Impl& host;
        std::uint32_t site;
        Telling(Impl& h, std::uint32_t s) : host(h), site(s) { ++host.tellingAssertion; }
        Telling(const Telling&) = delete;
        Telling& operator=(const Telling&) = delete;
        ~Telling() {
            if (--host.tellingAssertion == 0) host.watchAssertion(site);
        }
    } telling(*this, event.site);
    const auto count = assertionCallbacks[event.site].size();
    for (std::size_t i = 0; i < count && !assertionsEnded; ++i) {
        auto& cb = *callbacks[assertionCallbacks[event.site][i]];
        const auto wanted = cb.data.reason;
        if (!cb.live || (wanted != reason && !(stepReason(wanted) && stepReason(reason)))) continue;
        if (!context.scheduler().vpiCallbackPoint(context.scheduler().executingRegion())) return;
        const auto& row = model[cb.assertion->row];
        const auto& predicates =
            std::ranges::find(row.asserts, event.site, &VpiModelAssertion::site)->predicates;
        std::vector<vpiHandle> matched;
        for (const auto predicate : event.predicates)
            if (predicate < predicates.size() && predicates[predicate] < model.size())
                matched.push_back(modelHandle(predicates[predicate]));
        // A failure that no expression explains is that of the whole: of the
        // property, or of the condition of an immediate assertion.
        const bool failed = reason == cbAssertionFailure || reason == cbAssertionStepFailure;
        if (failed && matched.empty())
            for (const auto& link : row.links)
                if (matched.empty() &&
                    (link.relation == vpiProperty || (link.relation == 0 && !link.rows.empty())))
                    matched.push_back(modelHandle(link.rows.front()));
        if (failed && matched.empty()) matched.push_back(cb.data.obj);
        s_kirimasim_antecedent_info antecedent{};
        s_vpi_attempt_info& info = antecedent.attempt;
        info.attemptStartTime = timeOf(event.start);
        s_vpi_assertion_step_info step{static_cast<PLI_INT32>(matched.size()), matched.data(),
                                       static_cast<PLI_INT32>(event.from),
                                       static_cast<PLI_INT32>(event.to)};
        antecedent.implication = static_cast<PLI_INT32>(event.from);
        if (stepReason(reason))
            info.detail.step = &step;
        else if (failed)
            info.detail.failExpr = matched.back();
        const bool attempt = event.kind != What::Control && event.kind != What::Kill;
        auto time = timeOf(event.time);
        const Entry entry(context);
        try {
            context.scheduler().raceEvent(RaceKind::Callback, cb.ordinal,
                                          static_cast<std::uint32_t>(reason),
                                          std::as_bytes(std::span(cb.target.name)));
            cb.assertion->routine(reason, &time, cb.data.obj, attempt ? &info : nullptr,
                                  cb.data.user_data);
        } catch (...) {
            runtimeFailure("exception from VPI callback", &cb.target);
        }
    }
}

// What the scheduler has to tell of a site. A callback that was removed leaves
// the list, but not while the list is walked.
void Vpi::Impl::watchAssertion(std::uint32_t site) {
    auto& registered = assertionCallbacks[site];
    if (tellingAssertion == 0)
        std::erase_if(registered, [&](std::uint32_t id) { return !callbacks[id]->live; });
    std::uint8_t what = 0;
    for (const auto id : registered)
        if (const auto& cb = *callbacks[id]; cb.live) what |= watchFor(cb.data.reason).value_or(0);
    context.scheduler().watchAssertion(site, what);
}

// 39.5.1: after the end no assertion has a callback any more.
void Vpi::Impl::endAssertions() {
    assertionsEnded = true;
    for (auto& cb : callbacks)
        if (cb->assertion || assertionSystemReason(cb->data.reason)) cb->live = false;
}

void Vpi::Impl::startAssertions() {
    // 39.4.1: the system is initialized, and on unless it was turned off.
    assertionsReady = true;
    action(cbAssertionSysInitialized);
    assertionsBegun = true;
    if (!assertionsOff && !assertionsEnded) action(cbAssertionSysOn);
}

void Vpi::Impl::finishAssertions() {
    if (assertionsEnded) return;
    action(cbAssertionSysEnd);
    endAssertions();
}

vpiHandle Vpi::Impl::registerAssertion(vpiHandle assertion, PLI_INT32 reason,
                                       vpi_assertion_callback_func* routine, PLI_BYTE8* userData) {
    if (!routine) {
        fail("invalid VPI callback registration");
        return nullptr;
    }
    const auto* object = get(assertion);
    if (!object) return nullptr;
    const auto row = object->row;
    const int type = row < model.size() ? model[row].type : 0;
    const bool instance = type == vpiPropertyInst || type == vpiSequenceInst;
    if (!instance && !assertionType(type)) {
        fail("an assertion callback needs an assertion");
        return nullptr;
    }
    const auto what = watchFor(reason);
    if (!what || (instance && reason != cbAssertionStart && reason != cbAssertionSuccess &&
                  reason != cbAssertionFailure)) {
        fail("unsupported reason of an assertion callback");
        return nullptr;
    }
    if (assertionsEnded) {
        fail("the assertion system has ended");
        return nullptr;
    }
    if (instance && model[row].asserts.empty()) {
        // One in a declaration never starts (39.4.2); one inside a property
        // has no attempts of its own here.
        auto scope = model[row].scope;
        while (scope < model.size() && model[scope].type != vpiPropertyDecl &&
               model[scope].type != vpiSequenceDecl)
            scope = model[scope].scope;
        if (scope >= model.size()) {
            fail("a callback on a property or sequence instance that is not the whole property "
                 "of an assertion is unsupported");
            return nullptr;
        }
    }
    if (callbacks.size() >= 0x80000000U) {
        context.scheduler().resourceLimit();
        return nullptr;
    }
    const auto id = static_cast<std::uint32_t>(callbacks.size());
    auto cb = std::make_unique<Callback>();
    cb->ordinal = id;
    cb->data.reason = reason;
    cb->data.obj = assertion;
    cb->data.user_data = userData;
    cb->target = info(assertion);
    cb->assertion = Callback::Assertion{.routine = routine, .row = row};
    callbacks.push_back(std::move(cb));
    for (const auto& [site, predicates] : model[row].asserts) {
        if (site >= assertionCallbacks.size()) assertionCallbacks.resize(std::size_t{site} + 1);
        assertionCallbacks[site].push_back(id);
        watchAssertion(site);
    }
    Object handle;
    handle.kind = Kind::Callback;
    handle.site = id;
    return callbacks[id]->handle = add(std::move(handle));
}

// The sites of the assertions in a scope and in the instances below it, or of
// all assertions (39.5.1).
std::vector<std::uint32_t> Vpi::Impl::assertionSites(vpiHandle scope) {
    if (!scope) return context.scheduler().assertionSitesOf(15);
    const auto place = get(scope)->row;
    std::vector<std::uint32_t> sites;
    for (std::uint32_t row = 0; row < model.size(); ++row) {
        if (!assertionType(model[row].type) || model[row].asserts.empty()) continue;
        auto at = model[row].scope;
        while (at != place && at < model.size())
            at = model[at].scope;
        if (at == place)
            for (const auto& assertion : model[row].asserts)
                sites.push_back(assertion.site);
    }
    std::ranges::sort(sites);
    return sites;
}

std::optional<PLI_INT32> Vpi::Impl::controlAssertion(PLI_INT32 operation, va_list& args) {
    auto& scheduler = context.scheduler();
    const auto* system = std::ranges::find(kControls, operation, &ControlRow::systemOperation);
    if (system != std::end(kControls)) {
        const auto scope = va_arg(args, vpiHandle);
        if (scope && !get(scope)) return 0;
        if (scope && (get(scope)->row >= model.size() || !scopeRow(model[get(scope)->row].type))) {
            fail("a control of the assertion system needs a scope or NULL");
            return 0;
        }
        const auto sites = assertionSites(scope);
        const bool end = system->control == Control::End;
        if (end || system->control == Control::Reset) dropAssertionCallbacks(sites, end);
        // The end of a scope is not that of the assertion system.
        return scheduler.controlAssertions(system->control, sites, !end || !scope) ? 1 : 0;
    }
    const auto* one = std::ranges::find(kControls, operation, &ControlRow::operation);
    const bool kill = operation == vpiAssertionKill;
    const bool step = operation == vpiAssertionEnableStep || operation == vpiAssertionDisableStep;
    if (operation == 0 || (one == std::end(kControls) && !kill && !step)) return std::nullopt;
    const auto assertion = va_arg(args, vpiHandle);
    const auto* object = get(assertion);
    if (!object) return 0;
    const auto row = object->row;
    if (row >= model.size() || !assertionType(model[row].type)) {
        fail("a control of an assertion needs an assertion statement");
        return 0;
    }
    if (!assertionsBegun) {
        fail("a control of an assertion before the assertion system is initialized");
        return 0;
    }
    std::vector<std::uint32_t> sites;
    for (const auto& known : model[row].asserts)
        sites.push_back(known.site);
    if (!kill && !step) return scheduler.controlAssertions(one->control, sites, false) ? 1 : 0;
    const auto module = moduleOf(row);
    const auto start = delay(va_arg(args, p_vpi_time), module ? info(module).unit : precision);
    if (!start) return 0;
    if (operation == vpiAssertionEnableStep && va_arg(args, PLI_INT32) != vpiAssertionClockSteps) {
        fail("the only step control is vpiAssertionClockSteps");
        return 0;
    }
    bool ok = true;
    for (const auto site : sites)
        if (kill)
            ok = scheduler.killAttempts(site, *start) && ok;
        else
            scheduler.tellSteps(site, *start, operation == vpiAssertionEnableStep);
    return ok ? 1 : 0;
}

// 39.5.1: a reset removes the callbacks on steps, and the end all of them.
void Vpi::Impl::dropAssertionCallbacks(std::span<const std::uint32_t> sites, bool all) {
    for (const auto site : sites) {
        if (site >= assertionCallbacks.size()) continue;
        for (const auto id : assertionCallbacks[site])
            if (auto& cb = *callbacks[id]; all || stepReason(cb.data.reason)) cb.live = false;
        watchAssertion(site);
    }
}
}  // namespace kirimasim::kernel
