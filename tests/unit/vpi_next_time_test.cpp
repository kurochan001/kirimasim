// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#include "kirimasim/kernel/context.h"
#include "kirimasim/kernel/vpi.h"
#include <array>
#include <cstdio>
#include <gtest/gtest.h>
#include <limits>
#include <vector>

namespace {
namespace k = kirimasim::kernel;

TEST(VpiTimeQueue, LiveTimesAndCallbacksAcrossWheelAndHeap) {
    k::Context context;
    context.vpi().configure({"test"}, "test", -9);
    k::Vpi::Entry enter(context);
    context.vpi().beginRuntime();
    const auto delay = [](std::uint64_t ticks) {
        s_vpi_time time{};
        time.type = vpiSimTime;
        time.high = static_cast<PLI_UINT32>(ticks >> 32);
        time.low = static_cast<PLI_UINT32>(ticks);
        s_cb_data cb{};
        cb.reason = cbAfterDelay;
        cb.time = &time;
        cb.cb_rtn = [](p_cb_data) -> PLI_INT32 { return 0; };
        return vpi_register_cb(&cb);
    };
    constexpr std::uint64_t far = (std::uint64_t{1} << 34) + 9;
    EXPECT_NE(delay(far), nullptr);
    EXPECT_NE(delay(7), nullptr);
    auto removed = delay(7);
    ASSERT_NE(removed, nullptr);
    EXPECT_EQ(vpi_remove_cb(delay(8)), 1);
    auto times = vpi_iterate(vpiTimeQueue, nullptr);
    auto first = vpi_scan(times);
    ASSERT_NE(first, nullptr);
    auto again = vpi_scan(vpi_iterate(vpiTimeQueue, nullptr));
    EXPECT_EQ(vpi_compare_objects(first, again), 1);
    auto callbacks = vpi_iterate(vpiCallback, first);
    EXPECT_NE(vpi_scan(callbacks), nullptr);
    EXPECT_NE(vpi_scan(callbacks), nullptr);
    EXPECT_EQ(vpi_scan(callbacks), nullptr);
    ASSERT_EQ(vpi_remove_cb(removed), 1);
    callbacks = vpi_iterate(vpiCallback, first);
    EXPECT_NE(vpi_scan(callbacks), nullptr);
    EXPECT_EQ(vpi_scan(callbacks), nullptr);
    s_vpi_time result{};
    result.type = vpiSimTime;
    vpi_get_time(first, &result);
    EXPECT_EQ(result.low, 7U);
    auto second = vpi_scan(times);
    ASSERT_NE(second, nullptr);
    vpi_get_time(second, &result);
    EXPECT_EQ(result.low, 9U);
    EXPECT_EQ(result.high, 4U);
    EXPECT_EQ(vpi_scan(times), nullptr);
}
struct Capture {
    std::FILE* file = std::tmpfile();
    ~Capture() {
        if (file) std::fclose(file);
    }
};
struct State {
    unsigned calls = 0;
    std::vector<std::uint64_t> times;
    double real = 0;
    int format = 0;
};
PLI_INT32 record(p_cb_data data) {
    auto& state = *reinterpret_cast<State*>(data->user_data);
    ++state.calls;
    s_vpi_time now{};
    now.type = vpiSimTime;
    vpi_get_time(nullptr, &now);
    state.times.push_back((std::uint64_t{now.high} << 32) | now.low);
    if (data->time) {
        state.format = data->time->type;
        state.real = data->time->real;
        if (data->time->type == vpiSimTime) {
            EXPECT_EQ(data->time->high, now.high);
            EXPECT_EQ(data->time->low, now.low);
        }
    }
    return 0;
}
vpiHandle add(int reason, p_vpi_time time, State& state, vpiHandle object = nullptr) {
    s_cb_data data{};
    data.reason = reason;
    data.cb_rtn = &record;
    data.user_data = reinterpret_cast<char*>(&state);
    data.time = time;
    data.obj = object;
    return vpi_register_cb(&data);
}
void timer(std::uint32_t ticks, State& state) {
    s_vpi_time time{};
    time.type = vpiSimTime;
    time.low = ticks;
    ASSERT_NE(add(cbAfterDelay, &time, state), nullptr);
}

TEST(VpiNextTime, PayloadDoesNotDefineATimeOrRunAtRegistration) {
    const std::array payloads{0.0,
                              1.25,
                              -1.0,
                              1.0e300,
                              std::numeric_limits<double>::infinity(),
                              std::numeric_limits<double>::quiet_NaN()};
    for (const bool runtime : {false, true})
        for (const int format : {vpiSimTime, vpiScaledRealTime})
            for (const double payload : payloads) {
                SCOPED_TRACE(::testing::Message() << runtime << ' ' << format << ' ' << payload);
                Capture out;
                k::Context context({out.file, out.file});
                context.vpi().configure({"test"}, "test", -12);
                k::VpiObjectInfo info;
                info.kind = vpiModule;
                info.name = "top";
                info.unit = -9;
                info.precision = -12;
                const auto scope = context.vpi().object(info);
                State next, after;
                k::Vpi::Entry enter(context);
                if (runtime) context.vpi().beginRuntime();
                s_vpi_time time{};
                time.type = format;
                time.high = time.low = std::numeric_limits<std::uint32_t>::max();
                time.real = payload;
                ASSERT_NE(add(cbNextSimTime, &time, next, scope), nullptr);
                EXPECT_EQ(vpi_chk_error(nullptr), 0);
                EXPECT_EQ(next.calls, 0U);
                // Mutating the caller's descriptor must not change reporting.
                time.type = vpiSuppressTime;
                time.real = -17;
                if (!runtime) context.vpi().beginRuntime();
                timer(7001, after);
                EXPECT_EQ(context.scheduler().run(), k::EndReason::Quiescent);
                EXPECT_EQ(next.times, std::vector<std::uint64_t>{7001});
                EXPECT_EQ(next.calls, 1U);
                EXPECT_EQ(after.calls, 1U);
                EXPECT_EQ(next.format, format);
                if (format == vpiScaledRealTime) {
                    EXPECT_DOUBLE_EQ(next.real, 7.001);
                }
                EXPECT_EQ(context.scheduler().time(), 7001U);
            }
}

TEST(VpiNextTime, MissingSuppressedAndUnknownFormatsStillFail) {
    for (const bool runtime : {false, true}) {
        Capture out;
        k::Context context({out.file, out.file});
        context.vpi().configure({"test"}, "test", -9);
        if (runtime) context.vpi().beginRuntime();
        State state;
        k::Vpi::Entry enter(context);
        EXPECT_EQ(add(cbNextSimTime, nullptr, state), nullptr);
        EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
        for (const int format : {vpiSuppressTime, -1, 999}) {
            s_vpi_time time{};
            time.type = format;
            EXPECT_EQ(add(cbNextSimTime, &time, state), nullptr);
            EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
        }
        if (!runtime) context.vpi().beginRuntime();
        EXPECT_EQ(context.scheduler().run(), k::EndReason::Quiescent);
        EXPECT_EQ(context.scheduler().time(), 0U);
        EXPECT_EQ(state.calls, 0U);
    }
}

TEST(VpiNextTime, RealTimerReasonsStillValidateAndRoundTheirDelay) {
    for (const int reason : {cbAfterDelay, cbReadWriteSynch, cbReadOnlySynch}) {
        for (const double invalid : {-1.0, 1.0e300, std::numeric_limits<double>::infinity(),
                                     std::numeric_limits<double>::quiet_NaN()}) {
            Capture out;
            k::Context context({out.file, out.file});
            context.vpi().configure({"test"}, "test", -9);
            context.vpi().beginRuntime();
            State state;
            k::Vpi::Entry enter(context);
            s_vpi_time time{};
            time.type = vpiScaledRealTime;
            time.real = invalid;
            EXPECT_EQ(add(reason, &time, state), nullptr);
            EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
            EXPECT_EQ(context.scheduler().run(), k::EndReason::Error);
            EXPECT_EQ(state.calls, 0U);
        }
        Capture out;
        k::Context context({out.file, out.file});
        context.vpi().configure({"test"}, "test", -9);
        context.vpi().beginRuntime();
        State state;
        k::Vpi::Entry enter(context);
        s_vpi_time time{};
        time.type = vpiScaledRealTime;
        time.real = 1.5;
        ASSERT_NE(add(reason, &time, state), nullptr);
        EXPECT_EQ(context.scheduler().run(), k::EndReason::Quiescent);
        EXPECT_EQ(state.times, std::vector<std::uint64_t>{2});
    }
}

struct ReadOnly {
    State next;
    int format;
    unsigned registrations = 0;
};
PLI_INT32 fromReadOnly(p_cb_data data) {
    auto& state = *reinterpret_cast<ReadOnly*>(data->user_data);
    s_vpi_time time{};
    time.type = state.format;
    EXPECT_NE(add(cbNextSimTime, &time, state.next), nullptr);
    EXPECT_EQ(vpi_chk_error(nullptr), 0);
    ++state.registrations;
    // Actual same-slot timed requests remain forbidden in Postponed.
    time.type = vpiSimTime;
    for (const int reason : {cbAfterDelay, cbReadWriteSynch, cbReadOnlySynch}) {
        EXPECT_EQ(add(reason, &time, state.next), nullptr);
        EXPECT_EQ(vpi_chk_error(nullptr), vpiError);
    }
    return 0;
}
TEST(VpiNextTime, ReadOnlyRegistrationWaitsForTheNextActualSlot) {
    for (const int format : {vpiSimTime, vpiScaledRealTime}) {
        Capture out;
        k::Context context({out.file, out.file});
        context.vpi().configure({"test"}, "test", -9);
        context.vpi().beginRuntime();
        k::Vpi::Entry enter(context);
        ReadOnly state{{}, format};
        s_vpi_time time{};
        time.type = vpiSimTime;
        s_cb_data data{};
        data.reason = cbReadOnlySynch;
        data.cb_rtn = &fromReadOnly;
        data.time = &time;
        data.user_data = reinterpret_cast<char*>(&state);
        ASSERT_NE(vpi_register_cb(&data), nullptr);
        State after;
        timer(7, after);
        EXPECT_EQ(context.scheduler().run(), k::EndReason::Quiescent);
        EXPECT_EQ(state.registrations, 1U);
        EXPECT_EQ(state.next.times, std::vector<std::uint64_t>{7});
        EXPECT_EQ(state.next.calls, 1U);
        EXPECT_EQ(after.calls, 1U);
    }
}

TEST(VpiNextTime, CancellationAndQuiescenceNeverCreateATimeSlot) {
    for (const bool cancel : {false, true})
        for (const int format : {vpiSimTime, vpiScaledRealTime}) {
            Capture out;
            k::Context context({out.file, out.file});
            context.vpi().configure({"test"}, "test", -9);
            context.vpi().beginRuntime();
            k::Vpi::Entry enter(context);
            State state;
            s_vpi_time time{};
            time.type = format;
            time.high = time.low = 17;
            time.real = std::numeric_limits<double>::infinity();
            const auto token = add(cbNextSimTime, &time, state);
            ASSERT_NE(token, nullptr);
            if (cancel) {
                EXPECT_EQ(vpi_remove_cb(token), 1);
                EXPECT_EQ(vpi_remove_cb(token), 0);
            }
            EXPECT_EQ(context.scheduler().run(), k::EndReason::Quiescent);
            EXPECT_EQ(context.scheduler().time(), 0U);
            EXPECT_EQ(state.calls, 0U);
        }
}

// A canceled event is no longer an event and makes no time slot of its
// own (SCHEDULER_SPEC.md 3), whether it waits in the near queue (17) or
// the far one (100000), whether it is canceled before the run or by a
// callback at time 5, and whichever of the three ways cancels it. A live
// timer one tick after it must still run, after the queues are cleaned.
enum class Way { RemoveCallback, CancelEvent, Inertial };
struct Cancel {
    Way way = Way::RemoveCallback;
    vpiHandle handle = nullptr;
    vpiHandle object = nullptr;
    unsigned calls = 0;
};
void cancelNow(Cancel& c) {
    switch (c.way) {
        case Way::RemoveCallback: EXPECT_EQ(vpi_remove_cb(c.handle), 1); break;
        case Way::CancelEvent: vpi_put_value(c.handle, nullptr, nullptr, vpiCancelEvent); break;
        case Way::Inertial: {
            // An inertial write removes every pending write on the object.
            s_vpi_value value{};
            value.format = vpiIntVal;
            value.value.integer = 3;
            s_vpi_time time{};
            time.type = vpiSimTime;
            time.low = 1;
            vpi_put_value(c.object, &value, &time, vpiInertialDelay);
            break;
        }
    }
}
PLI_INT32 cancelFromCallback(p_cb_data data) {
    auto& c = *reinterpret_cast<Cancel*>(data->user_data);
    ++c.calls;
    cancelNow(c);
    return 0;
}

TEST(VpiNextTime, CanceledEventsNeverCreateATimeSlot) {
    for (const auto way : {Way::RemoveCallback, Way::CancelEvent, Way::Inertial})
        for (const std::uint32_t far : {17U, 100000U})
            for (const bool fromCallback : {false, true})
                for (const bool keep : {false, true}) {
                    SCOPED_TRACE(testing::Message()
                                 << "way " << static_cast<int>(way) << " far " << far
                                 << " callback " << fromCallback << " keep " << keep);
                    Capture out;
                    k::Context context({out.file, out.file});
                    context.vpi().configure({"test"}, "test", -9);
                    const auto slot = context.store().add(k::Domain::Four, 32, 1, k::Init::Zero);
                    k::VpiObjectInfo info;
                    info.name = "top.value";
                    info.scopeName = "top";
                    info.parentName = "top";
                    info.left = 31;
                    info.type = {32, true, true, false};
                    info.binding.isSlot = true;
                    info.binding.writable = true;
                    info.binding.slot = {slot, 0, 0, 32};
                    const auto object = context.vpi().object(std::move(info));
                    context.vpi().beginRuntime();
                    k::Vpi::Entry enter(context);
                    State canceled, kept;
                    Cancel c;
                    c.way = way;
                    c.object = object;
                    s_vpi_time time{};
                    time.type = vpiSimTime;
                    time.low = far;
                    if (way == Way::RemoveCallback) {
                        c.handle = add(cbAfterDelay, &time, canceled);
                    } else {
                        s_vpi_value value{};
                        value.format = vpiIntVal;
                        value.value.integer = 9;
                        c.handle = vpi_put_value(object, &value, &time,
                                                 vpiTransportDelay | vpiReturnEvent);
                    }
                    ASSERT_NE(c.handle, nullptr);
                    if (keep) timer(far + 1, kept);
                    if (fromCallback) {
                        s_vpi_time at{};
                        at.type = vpiSimTime;
                        at.low = 5;
                        s_cb_data data{};
                        data.reason = cbAfterDelay;
                        data.cb_rtn = &cancelFromCallback;
                        data.user_data = reinterpret_cast<char*>(&c);
                        data.time = &at;
                        ASSERT_NE(vpi_register_cb(&data), nullptr);
                    } else {
                        cancelNow(c);
                    }
                    EXPECT_EQ(context.scheduler().run(), k::EndReason::Quiescent);
                    const std::uint64_t canceledAt = fromCallback ? 5 : 0;
                    const std::uint64_t last =
                        keep ? far + 1 : canceledAt + (way == Way::Inertial ? 1 : 0);
                    EXPECT_EQ(context.scheduler().time(), last);
                    EXPECT_EQ(canceled.calls, 0U);
                    EXPECT_EQ(kept.calls, keep ? 1U : 0U);
                    EXPECT_EQ(c.calls, fromCallback ? 1U : 0U);
                    s_vpi_value value{};
                    value.format = vpiIntVal;
                    vpi_get_value(object, &value);
                    EXPECT_EQ(value.value.integer, way == Way::Inertial ? 3 : 0);
                }
}

// Cleaning the queues keeps a surviving timer in its place: a timer that
// waited in the far queue still runs before one scheduled later for the
// same time (SCHEDULER_SPEC.md: events of a region run in the order they
// were scheduled).
struct Order {
    std::vector<int> ran;
    vpiHandle removed = nullptr;
};
struct Tagged {
    Order* order = nullptr;
    int tag = 0;
};
vpiHandle tagged(std::uint32_t ticks, Tagged& t, PLI_INT32 (*routine)(p_cb_data)) {
    s_vpi_time time{};
    time.type = vpiSimTime;
    time.low = ticks;
    s_cb_data data{};
    data.reason = cbAfterDelay;
    data.cb_rtn = routine;
    data.user_data = reinterpret_cast<char*>(&t);
    data.time = &time;
    return vpi_register_cb(&data);
}
PLI_INT32 noteTag(p_cb_data data) {
    const auto& t = *reinterpret_cast<Tagged*>(data->user_data);
    t.order->ran.push_back(t.tag);
    return 0;
}
PLI_INT32 scheduleAndRemove(p_cb_data data) {
    auto& t = *reinterpret_cast<Tagged*>(data->user_data);
    // At 100: a second timer for 300, now near, then a cancellation.
    EXPECT_NE(tagged(200, t, &noteTag), nullptr);
    EXPECT_EQ(vpi_remove_cb(t.order->removed), 1);
    return 0;
}

TEST(VpiNextTime, CleaningKeepsTheOrderOfSurvivingTimers) {
    Capture out;
    k::Context context({out.file, out.file});
    context.vpi().configure({"test"}, "test", -9);
    context.vpi().beginRuntime();
    k::Vpi::Entry enter(context);
    Order order;
    Tagged first{&order, 1}, second{&order, 2}, gone{&order, 3};
    ASSERT_NE(tagged(300, first, &noteTag), nullptr);
    order.removed = tagged(1000, gone, &noteTag);
    ASSERT_NE(order.removed, nullptr);
    ASSERT_NE(tagged(100, second, &scheduleAndRemove), nullptr);
    EXPECT_EQ(context.scheduler().run(), k::EndReason::Quiescent);
    EXPECT_EQ(order.ran, (std::vector<int>{1, 2}));
    EXPECT_EQ(context.scheduler().time(), 300U);
}
}  // namespace
