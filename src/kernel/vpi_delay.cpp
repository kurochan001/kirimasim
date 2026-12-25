// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// The delays of objects (VPI_SPEC.md, "Delays"; IEEE 1800-2023 38.10, 38.32).
// What an object's delays are is decided in delaySubject, for reading and for
// writing. The scheduler holds the delays in use; here are the three of a
// min:typ:max, those of the source and those that an application has given.
#include "kirimasim/kernel/context.h"
#include "vpi_internal.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

namespace kirimasim::kernel {
namespace {
using Members = Vpi::Impl::DelayMembers;
constexpr auto kPast = "a delay of 2^64 ticks or more has no VPI value";
constexpr Members alike(std::uint64_t value) noexcept { return {value, value, value}; }
constexpr unsigned counts(std::initializer_list<unsigned> numbers) noexcept {
    unsigned made = 0;
    for (const auto n : numbers)
        made |= 1U << n;
    return made;
}
/// What the delays given are for each transition: 30.5.1 for a path, and 28.16
/// for a primitive, whose two delays turn off with the smaller. Nothing for a
/// number of them that a path cannot have.
std::vector<Members> spread(Vpi::Impl::DelayTable table, std::span<const Members> given) {
    using Table = Vpi::Impl::DelayTable;
    if (given.empty()) return {};
    if (table == Table::Check) return {given.begin(), given.end()};
    std::vector<Members> made(table == Table::Path ? 12 : 3);
    for (std::size_t m = 0; m < 3; ++m) {
        if (table == Table::Path) {
            std::vector<std::uint64_t> values;
            for (const auto& one : given)
                values.push_back(one[m]);
            const auto all = modulePathDelays(values);
            if (!all) return {};
            for (std::size_t t = 0; t < made.size(); ++t)
                made[t][m] = (*all)[t].value_or(0);
            continue;
        }
        const auto rise = given[0][m], fall = given.size() > 1 ? given[1][m] : rise;
        made[0][m] = rise;
        made[1][m] = fall;
        made[2][m] = given.size() > 2 ? given[2][m] : std::min(rise, fall);
    }
    return made;
}
std::vector<Members> choices(std::span<const VpiDelayChoice> source) {
    std::vector<Members> made;
    for (const auto& one : source) {
        auto& members = made.emplace_back();
        for (std::size_t m = 0; m < 3; ++m)
            members[m] = static_cast<std::uint64_t>(one[m]);
    }
    return made;
}
}  // namespace

void Vpi::delays(const VpiDelays& source) { implementation().delaySource = source; }

std::vector<double> Vpi::Impl::writtenDelays(vpiHandle handle) {
    const auto written = modelRelation(handle, vpiDelay);
    if (!written || !*written) return {};
    auto terms = modelTargets(model[get(*written)->row], *written, vpiOperand);
    // Several delays are the operands of a list.
    if (vpi_get(vpiType, *written) != vpiOperation || vpi_get(vpiOpType, *written) != vpiListOp)
        terms.assign(1, *written);
    std::vector<double> made;
    for (const auto term : terms) {
        const auto value = read(term);
        if (errorPending || value.words.empty()) return {};
        const auto& word = value.words.front();
        if (value.type.real) made.push_back(std::bit_cast<double>(word.a));
        // 9.4.1: an unknown delay is zero, and a negative one is unsigned.
        else
            made.push_back(word.b != 0 ? 0.0 : static_cast<double>(word.a));
    }
    return made;
}

std::optional<Vpi::Impl::DelaySubject> Vpi::Impl::delaySubject(vpiHandle handle) {
    const auto* object = get(handle);
    if (!object) return std::nullopt;
    DelaySubject made;
    const int type = object->info.kind;
    made.unit = object->info.unit;
    const bool timing = object->timing != nullptr;
    if (timing && type == vpiModPath) {
        const auto& path = object->timing->object;
        made.table = DelayTable::Path;
        made.rows = path.rows;
        made.alike = true;  // The rows of one declaration.
        made.given = spread(made.table, choices(path.delays));
        made.limits = choices(path.pulses);
        made.counts = counts({1, 2, 3, 6, 12});
        made.wrongCount = "a module path takes 1, 2, 3, 6 or 12 delays";
        if (!runtime) {
            // The run makes the rows of paths after cbEndOfCompile.
            made.refused = "a module path's delays are given from the start of simulation";
        } else if (made.rows.empty()) {
            // A variable port is delayed at the outgoing connection. The
            // variable can have a driver even if there is no such transfer.
            const bool variable =
                !path.outputs.empty() && std::ranges::all_of(path.outputs, [&](const auto& term) {
                    const auto target = firstNamed.find(term.object);
                    return target != firstNamed.end() &&
                           !netType(objects[target->second]->info.kind);
                });
            made.refused =
                variable
                    ? "this module path delays nothing: no transfer from the variable output (O12)"
                    : "this module path delays nothing: no driver in its module (O12)";
        }
        return made;
    }
    if (timing && type == vpiTchk) {
        const auto& check = object->timing->object;
        made.table = DelayTable::Check;
        made.rows = check.rows;
        made.given = choices(check.delays);
        if (made.given.empty())
            for (unsigned i = 0; i < check.limitCount; ++i)
                made.given.push_back(alike(static_cast<std::uint64_t>(check.limits.at(i))));
        made.counts = counts({check.limitCount});
        made.wrongCount = check.limitCount == 1 ? "this timing check has one limit"
                                                : "this timing check has two limits";
        made.noPulses = "a timing check has no pulse limits";
        return made;
    }
    if ((timing && type == vpiInterModPath) || type == vpiPort || type == vpiPortBit) {
        // 37.13 and 37.37: what a value takes to go through an input port.
        made.table = DelayTable::Path;
        made.counts = counts({2, 3});
        made.wrongCount = timing ? "a path between modules takes 2 or 3 delays"
                                 : "an input port takes 2 or 3 delays";
        const Loads* loads = nullptr;
        if (timing) {
            loads = &object->timing->loads;
        } else {
            const auto bits = portBits(handle);
            if (!bits || vpi_get(vpiDirection, handle) == vpiOutput) {
                fail("an output port has no delay of its own");
                return std::nullopt;
            }
            made.unit = info(moduleOf(bits->row)).unit;
            auto& known = portLoads[{bits->row, bits->first, bits->width}];
            if (!known) findLoads(known.emplace(), *bits, nullptr);
            loads = &*known;
        }
        made.points = loads->points;
        // The run makes the rows after cbEndOfCompile.
        for (const auto point : made.points)
            made.rows.push_back(context.scheduler().loadPointPath(point).value_or(UINT32_MAX));
        made.fixed = loads->missing;
        if (!runtime && (timing || !loads->points.empty()))
            made.refused = timing ? "a path's delays are given from the start of simulation"
                                  : "a port's delays are given from the start of simulation";
        return made;
    }
    // 37.3.4: the delays that the source gives, where nothing can change them.
    const auto* owner = type == vpiContAssignBit ? get(object->parent) : object;
    const auto* source = owner ? modelOf(*owner) : nullptr;
    const bool primitive = primitiveType(type);
    if (!source || (type != vpiDelayControl && type != vpiContAssign && type != vpiContAssignBit &&
                    !primitive && !netType(type))) {
        fail("this object has no delays");
        return std::nullopt;
    }
    const auto whole = type == vpiContAssignBit ? object->parent : handle;
    const auto place = vpi_handle(primitive || netType(type) ? vpiModule : vpiInstance, handle);
    const auto scope = place ? info(place) : VpiObjectInfo{};
    made.unit = place ? scope.unit : precision;
    made.counts = type == vpiDelayControl ? counts({1}) : counts({1, 2, 3});
    made.wrongCount = "this object has no such number of delays";
    made.noPulses = "only paths and input ports have pulse limits";
    made.given = spread(DelayTable::Gate, choices(source->delays));
    if (primitive && source->gate != UINT32_MAX && runtime) {
        made.table = DelayTable::Gate;
        made.rows = {source->gate};
        return made;
    }
    made.fixed = !primitive ? "the delays of this object are those of the source"
                 : source->gate != UINT32_MAX
                     ? "a primitive's delays are written from the start of simulation"
                     : "this primitive has no delays that can be written: with --vpi-delays, one "
                       "that can take delays has them";
    if (!made.given.empty()) return made;
    // Rounded as the design rounds them, to the precision of the scope (3.14.1).
    std::vector<Members> values;
    for (const auto value : writtenDelays(whole)) {
        const auto ticks = std::round(static_cast<long double>(value) *
                                      std::pow(10.0L, made.unit - scope.precision)) *
                           std::pow(10.0L, scope.precision - precision);
        if (!(ticks < std::ldexp(1.0L, 64)) || ticks < 0) {
            fail(kPast);
            return std::nullopt;
        }
        values.push_back(alike(static_cast<std::uint64_t>(ticks)));
    }
    if (errorPending) return std::nullopt;
    if (values.empty()) values.push_back(alike(0));
    made.given = spread(DelayTable::Gate, values);
    return made;
}

std::uint64_t Vpi::Impl::delayWrites(DelayTable table, std::uint32_t row) const {
    const auto& scheduler = context.scheduler();
    switch (table) {
        case DelayTable::Path: return scheduler.modulePathWrites(row);
        case DelayTable::Gate: return scheduler.gateWrites(row);
        case DelayTable::Check: return scheduler.timingCheckWrites(row);
        case DelayTable::Source: break;
    }
    return 0;
}

std::optional<Vpi::Impl::DelayTimes> Vpi::Impl::delayTimes(const DelaySubject& subject,
                                                           std::uint32_t row, unsigned transition) {
    const auto& scheduler = context.scheduler();
    const auto writes = delayWrites(subject.table, row);
    const auto found = keptDelays.find({subject.table, row});
    // What an application gave stands until something else writes the row.
    const auto* kept = found != keptDelays.end() && found->second.writes == writes &&
                               transition < found->second.times.size()
                           ? &found->second.times[transition]
                           : nullptr;
    const auto source = [&](const std::vector<Members>& all, std::size_t at, std::uint64_t now) {
        return writes == 0 && at < all.size() ? all[at] : alike(now);
    };
    DelayTimes made;
    switch (subject.table) {
        case DelayTable::Source: made.delay = subject.given.at(transition); return made;
        case DelayTable::Check: {
            const auto now = scheduler.timingCheckLimits(row);
            made.delay = kept ? kept->delay
                              : source(subject.given, transition,
                                       static_cast<std::uint64_t>(
                                           now ? now->at(transition)
                                               : static_cast<std::int64_t>(subject.given.at(
                                                     transition)[delaySource.member])));
            return made;
        }
        case DelayTable::Gate: {
            const auto rows = scheduler.gateDelays(row);
            const auto now = rows ? rows->at(transition) : std::nullopt;
            if (!now) return std::nullopt;
            made.delay = kept ? kept->delay : source(subject.given, transition, *now);
            return made;
        }
        case DelayTable::Path: break;
    }
    const auto* path = scheduler.modulePathAt(row);
    const auto limits = scheduler.modulePathLimits(row);
    const auto delay = path ? path->delays[transition] : std::nullopt;
    if (!limits || !delay) return std::nullopt;
    made.delay = kept ? kept->delay : source(subject.given, transition, *delay);
    const auto limit = [&](bool percent, std::uint64_t now, const Members DelayTimes::* which,
                           std::size_t written) {
        if (!percent) return kept ? kept->*which : source(subject.limits, written, now);
        Members each;
        for (std::size_t m = 0; m < each.size(); ++m)
            each[m] = pulseLimitTicks(ModulePathPulseLimits::Percent, now, made.delay[m]);
        return each;
    };
    made.reject = limit(limits->rejectPercent[transition], limits->reject[transition],
                        &DelayTimes::reject, 0);
    made.error =
        limit(limits->errorPercent[transition], limits->error[transition], &DelayTimes::error, 1);
    return made;
}

bool Vpi::Impl::delayForm(const DelaySubject& subject, p_vpi_delay request) {
    const auto wrong = [&](const char* reason) {
        fail(reason);
        return false;
    };
    if (!request || !request->da) return wrong("VPI delays need a delay descriptor with its array");
    if (request->time_type == vpiSuppressTime)
        return wrong("vpiSuppressTime: a delay has no value to suppress");
    if (request->time_type != vpiSimTime && request->time_type != vpiScaledRealTime)
        return wrong("unsupported VPI delay time type");
    if (request->append_flag) return wrong("append_flag has no meaning in kirimasim (VPI_SPEC.md)");
    if (request->pulsere_flag && subject.noPulses) return wrong(subject.noPulses);
    const auto count = request->no_of_delays;
    if (count < 1 || count > 12 || ((subject.counts >> count) & 1U) == 0)
        return wrong(subject.wrongCount);
    return subject.refused ? wrong(subject.refused) : true;
}

// The values of Tables 38-2 and 38-4, for each delay: itself, and with
// pulsere_flag its reject and its error limit; each of them once, or with
// mtm_flag as its minimum, typical and maximum. Every check comes before a
// value is written, so a call that fails writes nothing.
void Vpi::Impl::getDelays(vpiHandle handle, p_vpi_delay request) {
    const auto subject = delaySubject(handle);
    if (!subject || !delayForm(*subject, request)) return;
    std::vector<std::uint64_t> values;
    const auto give = [&](const Members& members) {
        if (request->mtm_flag)
            values.insert(values.end(), members.begin(), members.end());
        else
            values.push_back(members[delaySource.member]);
    };
    for (unsigned t = 0; t < static_cast<unsigned>(request->no_of_delays); ++t) {
        std::optional<DelayTimes> all;
        // 32.4.4: a port without a delay of its own, or a bit of one, has none.
        if (subject->table == DelayTable::Path && (subject->rows.empty() || subject->fixed))
            all.emplace();
        if (subject->table == DelayTable::Source) all = delayTimes(*subject, 0, t);
        for (const auto row : subject->rows) {
            const auto one = delayTimes(*subject, row, t);
            if (!one) return fail(kPast);
            if (all && *all != *one)
                return fail(info(handle).kind == vpiInterModPath
                                ? "the bits of this path have different delays; a path between two "
                                  "bits of the ports has its own"
                                : "the bits of this port, or its sources, have different delays; a "
                                  "path between two bits of ports has its own");
            all = one;
            if (subject->alike) break;
        }
        give(all->delay);
        if (!request->pulsere_flag) continue;
        give(all->reject);
        give(all->error);
    }
    const bool simulated = request->time_type == vpiSimTime;
    const auto negative = [&](std::uint64_t value) {
        return subject->table == DelayTable::Check && static_cast<std::int64_t>(value) < 0;
    };
    if (simulated && std::ranges::any_of(values, negative))
        return fail("a negative limit has no vpiSimTime value");
    const double scale = std::pow(10.0, precision - subject->unit);
    for (std::size_t i = 0; i < values.size(); ++i) {
        auto& at = request->da[i];
        at.type = request->time_type;
        if (simulated) {
            at.high = static_cast<PLI_UINT32>(values[i] >> 32U);
            at.low = static_cast<PLI_UINT32>(values[i]);
        } else {
            at.real = negative(values[i])
                          ? -static_cast<double>(std::uint64_t{0} - values[i]) * scale
                          : static_cast<double>(values[i]) * scale;
        }
    }
}

std::optional<std::uint64_t> Vpi::Impl::delayGiven(const DelaySubject& subject,
                                                   const s_vpi_time& at, int type) {
    const bool limit = subject.table == DelayTable::Check;
    const auto past = [&] {
        fail(limit ? "a limit of 2^63 ticks or more has no time"
                   : "a delay of 2^64 ticks or more has no time");
        return std::nullopt;
    };
    const auto most = std::ldexp(1.0L, limit ? 63 : 64);
    if (type == vpiSimTime) {
        const auto ticks = (std::uint64_t{at.high} << 32U) | at.low;
        return static_cast<long double>(ticks) >= most ? past() : std::optional(ticks);
    }
    if (!std::isfinite(at.real) || (!limit && at.real < 0)) {
        fail(limit ? "a limit is a finite number" : "a delay is a finite number not below 0");
        return std::nullopt;
    }
    // A scaled value becomes ticks as a delay given to vpi_put_value does
    // (SCHEDULER_SPEC.md 1).
    const auto ticks =
        std::round(static_cast<long double>(at.real) * std::pow(10.0L, subject.unit - precision));
    if (std::fabs(ticks) >= most) return past();
    return limit ? static_cast<std::uint64_t>(static_cast<std::int64_t>(ticks))
                 : static_cast<std::uint64_t>(ticks);
}

// The new delays, spread to the transitions as a declaration with that many of
// them spreads them, with the limits given or, without pulsere_flag, those
// that each transition had (38.32). The design runs with the one of
// min:typ:max that --mintypmax selects.
void Vpi::Impl::putDelays(vpiHandle handle, p_vpi_delay request) {
    const auto subject = delaySubject(handle);
    if (!subject || !delayForm(*subject, request)) return;
    // VPI_SPEC.md, "Writes in the read-only part".
    if (context.scheduler().inPostponed()) return fail("VPI delay write in the read-only region");
    if (subject->fixed) return fail(subject->fixed);
    if (primitiveType(info(handle).kind) && request->no_of_delays == 1)
        return fail("a primitive takes 2 or 3 delays");
    const auto count = static_cast<std::size_t>(request->no_of_delays);
    std::vector<Members> delays, rejects, errors;
    const auto* at = request->da;
    const auto take = [&](std::vector<Members>& into) {
        auto& members = into.emplace_back();
        for (std::size_t m = 0; m < members.size(); ++m) {
            if (m != 0 && !request->mtm_flag) {
                members[m] = members[0];
                continue;
            }
            const auto ticks = delayGiven(*subject, *at++, request->time_type);
            if (!ticks) return false;
            members[m] = *ticks;
        }
        return true;
    };
    for (std::size_t i = 0; i < count; ++i) {
        if (!take(delays)) return;
        if (!request->pulsere_flag) continue;
        if (!take(rejects) || !take(errors)) return;
        for (std::size_t m = 0; m < 3; ++m)
            if (errors.back()[m] < rejects.back()[m])
                return fail("an error limit is below its reject limit");
    }
    const auto all = spread(subject->table, delays), reject = spread(subject->table, rejects),
               error = spread(subject->table, errors);
    if (all.empty()) return fail(subject->wrongCount);
    writeDelays(*subject, all, reject, error, request->mtm_flag != 0);
}

void Vpi::Impl::writeDelays(const DelaySubject& subject, std::span<const Members> all,
                            std::span<const Members> reject, std::span<const Members> error,
                            bool three) {
    auto& scheduler = context.scheduler();
    auto rows = subject.rows;
    auto points = subject.points;
    if (!points.empty()) {
        // 32.4.4: what is written to a load is written to the loads inside it.
        const auto below = scheduler.loadPointsBelow(points);
        points.insert(points.end(), below.begin(), below.end());
        rows.clear();
        for (const auto point : points)
            rows.push_back(scheduler.loadPointPath(point).value_or(UINT32_MAX));
    }
    std::vector<KeptDelays> kept(three ? rows.size() : 0);
    for (std::size_t r = 0; r < kept.size(); ++r)
        for (std::size_t t = 0; t < all.size(); ++t) {
            // The limits of each of the three stay without new ones.
            auto times =
                delayTimes(subject, rows[r], static_cast<unsigned>(t)).value_or(DelayTimes{});
            times.delay = all[t];
            if (!reject.empty()) times.reject = reject[t];
            if (!error.empty()) times.error = error[t];
            kept[r].times.push_back(times);
        }
    if (const auto* reason =
            subject.table == DelayTable::Path   ? writePathDelays(rows, points, all, reject, error)
            : subject.table == DelayTable::Gate ? writeGateDelays(rows.front(), all)
                                                : writeLimits(rows.front(), all))
        return fail(reason);
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const std::pair key{subject.table, rows[r]};
        if (three) {
            kept[r].writes = delayWrites(subject.table, rows[r]);
            keptDelays.insert_or_assign(key, std::move(kept[r]));
        } else
            keptDelays.erase(key);
    }
}

const char* Vpi::Impl::writePathDelays(std::span<const std::uint32_t> rows,
                                       std::span<const std::uint32_t> points,
                                       std::span<const Members> all,
                                       std::span<const Members> reject,
                                       std::span<const Members> error) {
    auto& scheduler = context.scheduler();
    const auto member = delaySource.member;
    ModulePathDelays delays;
    std::optional<ModulePathTransitionLimits> limits;
    if (!reject.empty()) limits.emplace();
    for (std::size_t t = 0; t < delays.size(); ++t) {
        delays[t] = all[t][member];
        if (!limits) continue;
        limits->reject[t] = reject[t][member];
        limits->error[t] = error[t][member];
    }
    auto failed = StrengthError::None;
    if (points.empty())
        failed = scheduler.writeModulePathDelays(rows, delays, limits ? &*limits : nullptr);
    // The limits that nobody has given to a port stay percentages.
    for (std::size_t i = 0; i < points.size() && failed == StrengthError::None; ++i) {
        const auto had = scheduler.modulePathLimits(rows[i]);
        if (!had) return "the port's rows refused the new delays";
        failed = scheduler.writeLoadPoint(points[i], delays, limits ? *limits : *had);
    }
    if (failed == StrengthError::InvalidValue)
        return "the limits of a delay of 2^64 ticks or more have no time to keep";
    return failed == StrengthError::None ? nullptr
                                         : "the module path's rows refused the new delays";
}

const char* Vpi::Impl::writeGateDelays(std::uint32_t gate, std::span<const Members> all) {
    std::array<std::optional<std::uint64_t>, 3> delays;
    for (std::size_t t = 0; t < delays.size(); ++t)
        delays[t] = all[t][delaySource.member];
    return context.scheduler().writeGateDelays(gate, delays) == StrengthError::None
               ? nullptr
               : "the primitive refused the new delays";
}

const char* Vpi::Impl::writeLimits(std::uint32_t check, std::span<const Members> all) {
    constexpr auto kSign = "a timing check's limit is not below 0, but the start offset of "
                           "$nochange and, with negative timing checks, the limits of $setuphold "
                           "and $recrem";
    constexpr auto kRefused = "the timing check refused the new limits";
    auto& scheduler = context.scheduler();
    if (!scheduler.timingCheckLimits(check)) return kRefused;
    std::array<std::int64_t, 2> limits{};
    for (std::size_t i = 0; i < all.size(); ++i) {
        for (const auto value : all[i])
            if (!scheduler.takesTimingLimit(check, static_cast<unsigned>(i),
                                            static_cast<std::int64_t>(value)))
                return kSign;
        limits.at(i) = static_cast<std::int64_t>(all[i][delaySource.member]);
    }
    switch (scheduler.writeTimingCheckLimits(check, limits, static_cast<unsigned>(all.size()))) {
        case StrengthError::None: return nullptr;
        case StrengthError::InvalidValue: return kSign;
        case StrengthError::ResourceLimit:
            return "the new limits give delayed signals past the largest time";
        default: return kRefused;
    }
}
}  // namespace kirimasim::kernel
